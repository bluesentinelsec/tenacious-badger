#define _POSIX_C_SOURCE 200809L
/* Another program run and waited for, on Linux and macOS: found on PATH by
 * hand, so that neither the current directory nor a relative entry is ever
 * searched; started with posix_spawn, given exactly its three standard
 * streams; its captured streams read with poll while it runs. Also the
 * working directory, and whether standard input is a terminal. */
#include "process_spawn.h"

#include "badger/assert.h"
#include "badger/process.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

extern char **environ;

/* Bytes read from a captured stream at a time. */
#define TB_POSIX_READ_CHUNK 4096u

/* How often a child with a time limit and nothing to read is looked at, in
 * milliseconds. */
#define TB_POSIX_WAIT_STEP 5

/* A shell's exit code for a child ended by a signal: this plus the signal. */
#define TB_POSIX_SIGNAL_BASE 128

#define TB_POSIX_NANOSECONDS_PER_MILLISECOND 1000000
#define TB_POSIX_MILLISECONDS_PER_SECOND 1000

/* -------------------------------------------------------------------------
 * The working directory, and the terminal.
 * ------------------------------------------------------------------------- */

size_t tb_process_current_directory(char *buffer, size_t capacity)
{
    size_t size = 256;
    char *path = NULL;
    size_t length = 0;

    TB_ASSERT(buffer != NULL || capacity == 0);
    for (;;)
    {
        char *const grown = (char *)realloc(path, size);
        if (grown == NULL)
        {
            /* coverage-off: allocation fails only when the system is out of memory */
            free(path);
            return 0;
            /* coverage-on */
        }
        path = grown;
        if (getcwd(path, size) != NULL)
        {
            break;
        }
        if (errno != ERANGE || size > SIZE_MAX / 2u)
        {
            free(path);
            return 0;
        }
        size *= 2u;
    }
    length = strlen(path);
    if (length < capacity)
    {
        memcpy(buffer, path, length + 1u);
    }
    free(path);
    return length;
}

bool tb_process_set_current_directory(const char *path)
{
    TB_ASSERT(path != NULL);
    return chdir(path) == 0;
}

bool tb_process_input_is_terminal(void)
{
    return isatty(STDIN_FILENO) == 1;
}

bool tb_process_output_is_terminal(void)
{
    return isatty(STDOUT_FILENO) == 1;
}

bool tb_process_error_is_terminal(void)
{
    return isatty(STDERR_FILENO) == 1;
}

bool tb_process_is_discarded(tb_process_stream stream)
{
    const int file = stream == TB_PROCESS_ERROR ? STDERR_FILENO : STDOUT_FILENO;
    struct stat written = {0};
    struct stat null_device = {0};

    if (fstat(file, &written) != 0)
    {
        return errno == EBADF;
    }
    return S_ISCHR(written.st_mode) && stat("/dev/null", &null_device) == 0 &&
           written.st_rdev == null_device.st_rdev;
}

/* A terminal of Linux or macOS shows escape sequences as it is. */
bool tb_process_enable_escapes(tb_process_stream stream)
{
    const int file = stream == TB_PROCESS_ERROR ? STDERR_FILENO : STDOUT_FILENO;
    return isatty(file) == 1;
}

/* -------------------------------------------------------------------------
 * Finding the program.
 * ------------------------------------------------------------------------- */

static bool tb_posix_is_program(const char *path)
{
    struct stat status = {0};
    return stat(path, &status) == 0 && S_ISREG(status.st_mode) && access(path, X_OK) == 0;
}

/* The program's path, from malloc: as given when it names a directory, or
 * the first match in PATH's absolute directories; NULL when there is none. */
static char *tb_posix_find_program(const char *name)
{
    const char *const path = getenv("PATH");
    const size_t name_length = strlen(name);

    if (strchr(name, '/') != NULL)
    {
        if (!tb_posix_is_program(name))
        {
            return NULL;
        }
        char *const copy = (char *)malloc(name_length + 1u);
        if (copy != NULL)
        {
            memcpy(copy, name, name_length + 1u);
        }
        return copy;
    }
    if (path == NULL || name_length == 0)
    {
        return NULL;
    }
    for (const char *entry = path; *entry != '\0';)
    {
        const char *const end = strchr(entry, ':');
        const size_t length = end != NULL ? (size_t)(end - entry) : strlen(entry);
        /* An empty or relative entry names the current directory, which is
         * never searched. */
        if (length > 0 && entry[0] == '/')
        {
            char *const candidate = (char *)malloc(length + name_length + 2u);
            if (candidate == NULL)
            {
                /* coverage-off: allocation fails only when the system is out of memory */
                return NULL;
                /* coverage-on */
            }
            memcpy(candidate, entry, length);
            candidate[length] = '/';
            memcpy(candidate + length + 1u, name, name_length + 1u);
            if (tb_posix_is_program(candidate))
            {
                return candidate;
            }
            free(candidate);
        }
        entry = end != NULL ? end + 1 : entry + length;
    }
    return NULL;
}

/* -------------------------------------------------------------------------
 * Captured streams.
 * ------------------------------------------------------------------------- */

typedef struct tb_posix_capture
{
    int read;
    int write;
    char *bytes;
    size_t length;
    size_t capacity;
} tb_posix_capture;

static void tb_posix_close(int *descriptor)
{
    if (*descriptor >= 0)
    {
        (void)close(*descriptor);
    }
    *descriptor = -1;
}

static bool tb_posix_open_capture(tb_posix_capture *capture)
{
    int ends[2] = {-1, -1};

    if (pipe(ends) != 0)
    {
        /* coverage-off: a pipe fails only when the process is out of descriptors */
        return false;
        /* coverage-on */
    }
    /* Neither end leaks into this child, or any other, by inheritance: the
     * child gets its end by a dup2 action, which clears the flag. */
    (void)fcntl(ends[0], F_SETFD, FD_CLOEXEC);
    (void)fcntl(ends[1], F_SETFD, FD_CLOEXEC);
    capture->read = ends[0];
    capture->write = ends[1];
    return true;
}

/* Reads what is there; false at the end of the stream, or on an error. */
static bool tb_posix_read_capture(tb_posix_capture *capture, bool *failed)
{
    char chunk[TB_POSIX_READ_CHUNK];
    ssize_t count = 0;

    do
    {
        count = read(capture->read, chunk, sizeof(chunk));
    } while (count < 0 && errno == EINTR);
    if (count <= 0)
    {
        *failed = *failed || count < 0;
        return false;
    }
    if (capture->length + (size_t)count + 1u > capture->capacity)
    {
        size_t capacity = capture->capacity == 0 ? TB_POSIX_READ_CHUNK : capture->capacity;
        while (capacity < capture->length + (size_t)count + 1u)
        {
            capacity *= 2u;
        }
        char *const grown = (char *)realloc(capture->bytes, capacity);
        if (grown == NULL)
        {
            /* coverage-off: allocation fails only when the system is out of memory */
            *failed = true;
            return false;
            /* coverage-on */
        }
        capture->bytes = grown;
        capture->capacity = capacity;
    }
    memcpy(capture->bytes + capture->length, chunk, (size_t)count);
    capture->length += (size_t)count;
    return true;
}

/* -------------------------------------------------------------------------
 * Time.
 * ------------------------------------------------------------------------- */

static int64_t tb_posix_now_milliseconds(void)
{
    struct timespec now = {0};
    (void)clock_gettime(CLOCK_MONOTONIC, &now);
    return (int64_t)now.tv_sec * TB_POSIX_MILLISECONDS_PER_SECOND +
           (int64_t)(now.tv_nsec / TB_POSIX_NANOSECONDS_PER_MILLISECOND);
}

/* Milliseconds left before the deadline, for poll: -1 for no deadline, 0
 * once it has passed. */
static int tb_posix_remaining(int64_t deadline)
{
    int64_t left = 0;

    if (deadline < 0)
    {
        return -1;
    }
    left = deadline - tb_posix_now_milliseconds();
    if (left <= 0)
    {
        return 0;
    }
    return left > INT32_MAX ? INT32_MAX : (int)left;
}

/* -------------------------------------------------------------------------
 * The run.
 * ------------------------------------------------------------------------- */

/* Reads the captured streams until both end or the deadline passes. Returns
 * false at the deadline. */
static bool tb_posix_drain(tb_posix_capture *captures, int64_t deadline, bool *failed)
{
    for (;;)
    {
        struct pollfd watched[2] = {{0}};
        size_t which[2] = {0, 0};
        nfds_t count = 0;
        for (size_t index = 1; index < 3; index++)
        {
            if (captures[index].read >= 0)
            {
                watched[count].fd = captures[index].read;
                watched[count].events = POLLIN;
                which[count] = index;
                count++;
            }
        }
        if (count == 0)
        {
            return true;
        }
        const int remaining = tb_posix_remaining(deadline);
        if (remaining == 0)
        {
            return false;
        }
        const int ready = poll(watched, count, remaining);
        if (ready < 0 && errno != EINTR)
        {
            *failed = true;
            return true;
        }
        for (nfds_t slot = 0; ready > 0 && slot < count; slot++)
        {
            if (watched[slot].revents == 0)
            {
                continue;
            }
            tb_posix_capture *const capture = &captures[which[slot]];
            if (!tb_posix_read_capture(capture, failed))
            {
                tb_posix_close(&capture->read);
            }
        }
    }
}

/* Waits for the child to end, before the deadline; ends it after. */
static tb_process_status tb_posix_reap(pid_t child, int64_t deadline, int *exit_code)
{
    int status = 0;
    pid_t waited = 0;

    for (;;)
    {
        const int remaining = tb_posix_remaining(deadline);
        waited = waitpid(child, &status, remaining < 0 ? 0 : WNOHANG);
        if (waited == child)
        {
            break;
        }
        if (waited < 0 && errno != EINTR)
        {
            return TB_PROCESS_WAIT_FAILED;
        }
        if (waited == 0 && remaining == 0)
        {
            (void)kill(child, SIGKILL);
            do
            {
                waited = waitpid(child, &status, 0);
            } while (waited < 0 && errno == EINTR);
            return TB_PROCESS_TIMED_OUT;
        }
        if (waited == 0)
        {
            (void)poll(NULL, 0, TB_POSIX_WAIT_STEP);
        }
    }
    if (WIFEXITED(status))
    {
        *exit_code = WEXITSTATUS(status);
    }
    else if (WIFSIGNALED(status))
    {
        *exit_code = TB_POSIX_SIGNAL_BASE + WTERMSIG(status);
    }
    return TB_PROCESS_EXITED;
}

/* Joins the child's stream `descriptor` to what `pipe` says. */
static bool tb_posix_join_stream(posix_spawn_file_actions_t *actions, int descriptor,
                                 tb_process_pipe pipe, tb_posix_capture *capture)
{
    if (pipe == TB_PROCESS_PIPE_CAPTURE)
    {
        return tb_posix_open_capture(capture) &&
               posix_spawn_file_actions_adddup2(actions, capture->write, descriptor) == 0;
    }
    if (pipe == TB_PROCESS_PIPE_NULL)
    {
        return posix_spawn_file_actions_addopen(actions, descriptor, "/dev/null",
                                                descriptor == STDIN_FILENO ? O_RDONLY : O_WRONLY,
                                                0) == 0;
    }
    return tb_posix_spawn_inherit(actions, descriptor);
}

/* argv or envp for posix_spawn: `first`, if any, then `count` texts, then
 * NULL; from malloc. */
static char **tb_posix_vector(const char *first, const char *const *texts, size_t count)
{
    const size_t extra = first != NULL ? 2u : 1u;
    char **vector = NULL;
    size_t at = 0;

    if (count > SIZE_MAX / sizeof(char *) - extra)
    {
        return NULL;
    }
    vector = (char **)calloc(count + extra, sizeof(char *));
    if (vector == NULL)
    {
        /* coverage-off: allocation fails only when the system is out of memory */
        return NULL;
        /* coverage-on */
    }
    if (first != NULL)
    {
        /* posix_spawn takes char *const[]; it does not change the texts. */
        vector[at] = (char *)(uintptr_t)first;
        at++;
    }
    for (size_t index = 0; index < count; index++)
    {
        vector[at] = (char *)(uintptr_t)texts[index];
        at++;
    }
    return vector;
}

/* Hands what was captured to the outcome. */
static bool tb_posix_take_captures(tb_posix_capture *captures, const tb_process_pipe *pipes,
                                   tb_process_outcome *outcome)
{
    for (size_t index = 1; index < 3; index++)
    {
        tb_posix_capture *const capture = &captures[index];
        if (pipes[index] != TB_PROCESS_PIPE_CAPTURE)
        {
            continue;
        }
        if (capture->bytes == NULL)
        {
            capture->bytes = (char *)malloc(1);
            if (capture->bytes == NULL)
            {
                /* coverage-off: allocation fails only when the system is out of memory */
                return false;
                /* coverage-on */
            }
        }
        capture->bytes[capture->length] = '\0';
        if (index == 1)
        {
            outcome->output = capture->bytes;
            outcome->output_length = capture->length;
        }
        else
        {
            outcome->error = capture->bytes;
            outcome->error_length = capture->length;
        }
        capture->bytes = NULL;
    }
    return true;
}

/* Spawns the child, with its streams, directory and environment. */
static tb_process_status tb_posix_spawn(const tb_process_command *command, const char *path,
                                        tb_posix_capture *captures, pid_t *child)
{
    const tb_process_pipe pipes[] = {command->input, command->output, command->error};
    posix_spawn_file_actions_t actions = {0};
    posix_spawnattr_t attributes = {0};
    char **arguments = NULL;
    char **environment = NULL;
    tb_process_status status = TB_PROCESS_START_FAILED;
    bool prepared = true;

    if (posix_spawn_file_actions_init(&actions) != 0)
    {
        /* coverage-off: only a system out of memory fails here */
        return TB_PROCESS_START_FAILED;
        /* coverage-on */
    }
    if (posix_spawnattr_init(&attributes) != 0)
    {
        /* coverage-off: as above */
        (void)posix_spawn_file_actions_destroy(&actions);
        return TB_PROCESS_START_FAILED;
        /* coverage-on */
    }
    for (int descriptor = 0; prepared && descriptor < 3; descriptor++)
    {
        prepared =
            tb_posix_join_stream(&actions, descriptor, pipes[descriptor], &captures[descriptor]);
    }
    if (prepared && command->directory != NULL)
    {
        prepared = tb_posix_spawn_change_directory(&actions, command->directory);
    }
    prepared = prepared && tb_posix_spawn_close_others(&attributes, &actions);
    arguments = tb_posix_vector(command->program, command->arguments, command->argument_count);
    if (command->environment != NULL)
    {
        environment = tb_posix_vector(NULL, command->environment, command->environment_count);
    }
    if (prepared && arguments != NULL && (command->environment == NULL || environment != NULL))
    {
        const int spawned = posix_spawn(child, path, &actions, &attributes, arguments,
                                        environment != NULL ? environment : environ);
        status = spawned == 0 ? TB_PROCESS_EXITED : TB_PROCESS_START_FAILED;
    }
    free(arguments);
    free(environment);
    (void)posix_spawnattr_destroy(&attributes);
    (void)posix_spawn_file_actions_destroy(&actions);
    return status;
}

tb_process_status tb_process_run(const tb_process_command *command, tb_process_outcome *outcome)
{
    bool drained = false;
    tb_posix_capture captures[3] = {
        {-1, -1, NULL, 0, 0}, {-1, -1, NULL, 0, 0}, {-1, -1, NULL, 0, 0}};
    const tb_process_outcome empty = TB_PROCESS_OUTCOME_INIT;
    char *path = NULL;
    pid_t child = 0;
    bool failed = false;
    tb_process_status status = TB_PROCESS_EXITED;

    TB_ASSERT(command != NULL && command->program != NULL && outcome != NULL);
    const tb_process_pipe pipes[] = {command->input, command->output, command->error};
    const int64_t deadline =
        command->timeout_milliseconds == 0
            ? -1
            : tb_posix_now_milliseconds() + (int64_t)command->timeout_milliseconds;
    TB_ASSERT(command->input != TB_PROCESS_PIPE_CAPTURE);
    TB_ASSERT(command->arguments != NULL || command->argument_count == 0);
    TB_ASSERT(command->environment != NULL || command->environment_count == 0);
    *outcome = empty;
    path = tb_posix_find_program(command->program);
    if (path == NULL)
    {
        status = TB_PROCESS_NOT_FOUND;
        goto cleanup;
    }
    status = tb_posix_spawn(command, path, captures, &child);
    /* The child holds its own ends now; the parent's would keep the pipes
     * open after the child ends. */
    for (size_t index = 0; index < 3; index++)
    {
        tb_posix_close(&captures[index].write);
    }
    if (status != TB_PROCESS_EXITED)
    {
        goto cleanup;
    }
    drained = tb_posix_drain(captures, deadline, &failed);
    if (!drained)
    {
        (void)kill(child, SIGKILL);
    }
    status = tb_posix_reap(child, deadline, &outcome->exit_code);
    if (!drained)
    {
        status = TB_PROCESS_TIMED_OUT;
    }
    if (status == TB_PROCESS_EXITED && failed)
    {
        status = TB_PROCESS_WAIT_FAILED;
    }
    if (!tb_posix_take_captures(captures, pipes, outcome) && status == TB_PROCESS_EXITED)
    {
        /* coverage-off: as tb_posix_take_captures() */
        status = TB_PROCESS_WAIT_FAILED;
        /* coverage-on */
    }
cleanup:
    for (size_t index = 0; index < 3; index++)
    {
        tb_posix_close(&captures[index].read);
        tb_posix_close(&captures[index].write);
        free(captures[index].bytes);
    }
    free(path);
    outcome->status = status;
    return status;
}
