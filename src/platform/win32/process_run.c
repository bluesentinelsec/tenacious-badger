/* Another program run and waited for, on Windows: found on PATH by hand, so
 * that the current directory is never searched; started with CreateProcessW
 * and a command line quoted for CommandLineToArgvW; given exactly its three
 * standard handles, through a handle list; its captured streams read by a
 * thread each while it runs. Also the working directory, and whether
 * standard input is a console. */
#include "process_run.h"

#include "badger/assert.h"
#include "badger/process.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/* The most characters a command line may hold, its terminator included. */
#define TB_WIN32_COMMAND_LINE_LIMIT 32767u

/* The most characters any text made here may hold: more than any command
 * line or environment block. */
#define TB_WIN32_BUILDER_LIMIT ((size_t)1 << 20)

/* Bytes read from a captured stream at a time. */
#define TB_WIN32_READ_CHUNK 4096u

/* How long to wait for a reader once the child has ended, in milliseconds:
 * longer only when a grandchild still holds the stream open. */
#define TB_WIN32_READER_GRACE 2000u

/* The code a child is ended with when it runs past its time. */
#define TB_WIN32_TIMED_OUT_CODE 1u

/* -------------------------------------------------------------------------
 * Text.
 * ------------------------------------------------------------------------- */

/* UTF-16 from UTF-8, from malloc; NULL when the text is not UTF-8 or memory
 * runs out. */
static WCHAR *tb_win32_wide(const char *text)
{
    const int needed = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text, -1, NULL, 0);
    WCHAR *wide = NULL;

    if (needed <= 0)
    {
        return NULL;
    }
    wide = (WCHAR *)malloc((size_t)needed * sizeof(WCHAR));
    if (wide == NULL)
    {
        /* coverage-off: allocation fails only when the system is out of memory */
        return NULL;
        /* coverage-on */
    }
    (void)MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text, -1, wide, needed);
    return wide;
}

/* A growing UTF-16 string. */
typedef struct tb_win32_builder
{
    WCHAR *text;
    size_t length;
    size_t capacity;
    bool failed;
} tb_win32_builder;

static void tb_win32_put(tb_win32_builder *builder, WCHAR character)
{
    if (builder->failed)
    {
        return;
    }
    if (builder->length + 1 >= builder->capacity)
    {
        const size_t capacity = builder->capacity == 0 ? 256u : builder->capacity * 2u;
        WCHAR *const grown = (WCHAR *)(capacity <= TB_WIN32_BUILDER_LIMIT
                                           ? realloc(builder->text, capacity * sizeof(WCHAR))
                                           : NULL);
        if (grown == NULL)
        {
            /* Longer than any command line or environment the engine
             * makes, or out of memory. */
            free(builder->text);
            builder->text = NULL;
            builder->failed = true;
            return;
        }
        builder->text = grown;
        builder->capacity = capacity;
    }
    builder->text[builder->length] = character;
    builder->length++;
    builder->text[builder->length] = L'\0';
}

static void tb_win32_put_text(tb_win32_builder *builder, const WCHAR *text)
{
    for (size_t index = 0; text[index] != L'\0'; index++)
    {
        tb_win32_put(builder, text[index]);
    }
}

/* Whether an argument must be quoted to come back as it is. */
static bool tb_win32_needs_quotes(const WCHAR *argument)
{
    if (argument[0] == L'\0')
    {
        return true;
    }
    return wcspbrk(argument, L" \t\n\v\"") != NULL;
}

/* One argument, as the C runtime's rules read it back. */
static void tb_win32_put_argument(tb_win32_builder *builder, const WCHAR *argument)
{
    size_t backslashes = 0;

    if (!tb_win32_needs_quotes(argument))
    {
        tb_win32_put_text(builder, argument);
        return;
    }
    tb_win32_put(builder, L'"');
    for (size_t index = 0;; index++)
    {
        const WCHAR character = argument[index];
        if (character == L'\\')
        {
            backslashes++;
            continue;
        }
        if (character == L'\0' || character == L'"')
        {
            /* Backslashes before a quote are doubled, and the quote escaped;
             * before the closing quote they are only doubled. */
            const size_t written = character == L'"' ? backslashes * 2u + 1u : backslashes * 2u;
            for (size_t count = 0; count < written; count++)
            {
                tb_win32_put(builder, L'\\');
            }
            if (character == L'\0')
            {
                break;
            }
            tb_win32_put(builder, L'"');
            backslashes = 0;
            continue;
        }
        for (size_t count = 0; count < backslashes; count++)
        {
            tb_win32_put(builder, L'\\');
        }
        backslashes = 0;
        tb_win32_put(builder, character);
    }
    tb_win32_put(builder, L'"');
}

WCHAR *tb_win32_command_line(const WCHAR *program, const WCHAR *const *arguments, size_t count)
{
    tb_win32_builder builder = {0};

    /* The program's name is read by simpler rules: up to the closing quote,
     * with no escapes. A path holds no quote, so quotes alone keep it whole. */
    tb_win32_put(&builder, L'"');
    tb_win32_put_text(&builder, program);
    tb_win32_put(&builder, L'"');
    for (size_t index = 0; index < count; index++)
    {
        tb_win32_put(&builder, L' ');
        tb_win32_put_argument(&builder, arguments[index]);
    }
    if (builder.failed || builder.length >= TB_WIN32_COMMAND_LINE_LIMIT)
    {
        free(builder.text);
        return NULL;
    }
    return builder.text;
}

/* -------------------------------------------------------------------------
 * The working directory, and the console.
 * ------------------------------------------------------------------------- */

size_t tb_process_current_directory(char *buffer, size_t capacity)
{
    const DWORD needed = GetCurrentDirectoryW(0, NULL);
    WCHAR *wide = NULL;
    size_t length = 0;

    TB_ASSERT(buffer != NULL || capacity == 0);
    if (needed == 0)
    {
        /* coverage-off: the directory can always be read while it exists */
        return 0;
        /* coverage-on */
    }
    wide = (WCHAR *)malloc((size_t)needed * sizeof(WCHAR));
    if (wide == NULL)
    {
        /* coverage-off: allocation fails only when the system is out of memory */
        return 0;
        /* coverage-on */
    }
    const DWORD written = GetCurrentDirectoryW(needed, wide);
    if (written == 0 || written >= needed)
    {
        /* coverage-off: another thread changed it between the two calls */
        free(wide);
        return 0;
        /* coverage-on */
    }
    const int bytes = WideCharToMultiByte(CP_UTF8, 0, wide, -1, NULL, 0, NULL, NULL);
    if (bytes > 0)
    {
        length = (size_t)bytes - 1u;
        if (length < capacity)
        {
            (void)WideCharToMultiByte(CP_UTF8, 0, wide, -1, buffer, bytes, NULL, NULL);
        }
    }
    free(wide);
    return length;
}

bool tb_process_set_current_directory(const char *path)
{
    WCHAR *wide = NULL;
    bool changed = false;

    TB_ASSERT(path != NULL);
    wide = tb_win32_wide(path);
    if (wide == NULL)
    {
        return false;
    }
    changed = SetCurrentDirectoryW(wide) != 0;
    free(wide);
    return changed;
}

/* Whether a standard handle is a console. NUL is a character device too,
 * but has no console mode. */
static bool tb_win32_is_console(DWORD which)
{
    const HANDLE handle = GetStdHandle(which);
    DWORD mode = 0;

    if (handle == NULL || handle == INVALID_HANDLE_VALUE || GetFileType(handle) != FILE_TYPE_CHAR)
    {
        return false;
    }
    return GetConsoleMode(handle, &mode) != 0;
}

bool tb_process_input_is_terminal(void)
{
    return tb_win32_is_console(STD_INPUT_HANDLE);
}

bool tb_process_output_is_terminal(void)
{
    return tb_win32_is_console(STD_OUTPUT_HANDLE);
}

bool tb_process_error_is_terminal(void)
{
    return tb_win32_is_console(STD_ERROR_HANDLE);
}

/* A character device is a console, which has a console mode, or NUL. */
bool tb_process_is_discarded(tb_process_stream stream)
{
    const DWORD which = stream == TB_PROCESS_ERROR ? STD_ERROR_HANDLE : STD_OUTPUT_HANDLE;
    const HANDLE handle = GetStdHandle(which);
    DWORD type = FILE_TYPE_UNKNOWN;

    if (handle == NULL || handle == INVALID_HANDLE_VALUE)
    {
        return true;
    }
    type = GetFileType(handle);
    return type == FILE_TYPE_UNKNOWN || (type == FILE_TYPE_CHAR && !tb_win32_is_console(which));
}

bool tb_win32_enable_escapes_with(HANDLE handle, tb_win32_get_console_mode *get,
                                  tb_win32_set_console_mode *set)
{
    DWORD mode = 0;

    if (handle == NULL || handle == INVALID_HANDLE_VALUE || !get(handle, &mode))
    {
        return false;
    }
    if ((mode & ENABLE_VIRTUAL_TERMINAL_PROCESSING) != 0)
    {
        return true;
    }
    /* Virtual-terminal processing works only with processed output. */
    return set(handle, mode | ENABLE_PROCESSED_OUTPUT | ENABLE_VIRTUAL_TERMINAL_PROCESSING) != 0;
}

bool tb_process_enable_escapes(tb_process_stream stream)
{
    const DWORD which = stream == TB_PROCESS_ERROR ? STD_ERROR_HANDLE : STD_OUTPUT_HANDLE;

    if (!tb_win32_is_console(which))
    {
        return false;
    }
    return tb_win32_enable_escapes_with(GetStdHandle(which), GetConsoleMode, SetConsoleMode);
}

/* -------------------------------------------------------------------------
 * Finding the program.
 * ------------------------------------------------------------------------- */

static bool tb_win32_is_file(const WCHAR *path)
{
    const DWORD attributes = GetFileAttributesW(path);
    return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

/* `directory\name`, with ".exe" when the name has no extension; NULL when
 * memory runs out. */
static WCHAR *tb_win32_candidate(const WCHAR *directory, size_t directory_length, const WCHAR *name)
{
    tb_win32_builder builder = {0};
    const WCHAR *const dot = wcsrchr(name, L'.');

    for (size_t index = 0; index < directory_length; index++)
    {
        tb_win32_put(&builder, directory[index]);
    }
    if (directory_length > 0 && directory[directory_length - 1] != L'\\' &&
        directory[directory_length - 1] != L'/')
    {
        tb_win32_put(&builder, L'\\');
    }
    tb_win32_put_text(&builder, name);
    if (dot == NULL)
    {
        tb_win32_put_text(&builder, L".exe");
    }
    if (builder.failed)
    {
        /* coverage-off: allocation fails only when the system is out of memory */
        return NULL;
        /* coverage-on */
    }
    return builder.text;
}

/* The program's path, from malloc: as given when it names a directory, or
 * the first match in PATH's directories; NULL when there is none. */
static WCHAR *tb_win32_find_program(const WCHAR *name)
{
    WCHAR *path = NULL;
    WCHAR *found = NULL;
    DWORD needed = 0;

    if (wcspbrk(name, L"\\/:") != NULL)
    {
        if (!tb_win32_is_file(name))
        {
            return NULL;
        }
        tb_win32_builder copy = {0};
        tb_win32_put_text(&copy, name);
        return copy.text;
    }
    needed = GetEnvironmentVariableW(L"PATH", NULL, 0);
    if (needed == 0)
    {
        return NULL;
    }
    path = (WCHAR *)malloc((size_t)needed * sizeof(WCHAR));
    if (path == NULL || GetEnvironmentVariableW(L"PATH", path, needed) >= needed)
    {
        /* coverage-off: out of memory, or PATH changed between the calls */
        free(path);
        return NULL;
        /* coverage-on */
    }
    for (const WCHAR *entry = path; found == NULL && *entry != L'\0';)
    {
        const WCHAR *const end = wcschr(entry, L';');
        const size_t length = end != NULL ? (size_t)(end - entry) : wcslen(entry);
        /* An empty entry would be the current directory, which is never
         * searched. */
        if (length > 0)
        {
            WCHAR *const candidate = tb_win32_candidate(entry, length, name);
            if (candidate != NULL && tb_win32_is_file(candidate))
            {
                found = candidate;
            }
            else
            {
                free(candidate);
            }
        }
        entry = end != NULL ? end + 1 : entry + length;
    }
    free(path);
    return found;
}

/* -------------------------------------------------------------------------
 * The environment.
 * ------------------------------------------------------------------------- */

static int tb_win32_compare_names(const WCHAR *a, const WCHAR *b)
{
    const WCHAR *const a_end = wcschr(a, L'=');
    const WCHAR *const b_end = wcschr(b, L'=');
    const int a_length = (int)(a_end != NULL ? a_end - a : (ptrdiff_t)wcslen(a));
    const int b_length = (int)(b_end != NULL ? b_end - b : (ptrdiff_t)wcslen(b));
    return CompareStringOrdinal(a, a_length, b, b_length, TRUE) - CSTR_EQUAL;
}

/* Sorts entries by name, by insertion: an environment holds few. */
static void tb_win32_sort_names(WCHAR **entries, size_t count)
{
    for (size_t index = 1; index < count; index++)
    {
        WCHAR *const entry = entries[index];
        size_t at = index;
        while (at > 0 && tb_win32_compare_names(entries[at - 1], entry) > 0)
        {
            entries[at] = entries[at - 1];
            at--;
        }
        entries[at] = entry;
    }
}

/* An environment block from "NAME=VALUE" entries, sorted by name without
 * regard to case, as CreateProcessW asks; from malloc, NULL on failure. */
static WCHAR *tb_win32_environment(const char *const *entries, size_t count)
{
    WCHAR **wide = (WCHAR **)calloc(count > 0 ? count : 1u, sizeof(*wide));
    tb_win32_builder builder = {0};
    bool converted = wide != NULL;

    for (size_t index = 0; converted && index < count; index++)
    {
        wide[index] = tb_win32_wide(entries[index]);
        converted = wide[index] != NULL;
    }
    if (converted)
    {
        tb_win32_sort_names(wide, count);
        for (size_t index = 0; index < count; index++)
        {
            tb_win32_put_text(&builder, wide[index]);
            tb_win32_put(&builder, L'\0');
        }
        /* The block ends with an empty entry; an empty block is two NULs. */
        tb_win32_put(&builder, L'\0');
        if (count == 0)
        {
            tb_win32_put(&builder, L'\0');
        }
    }
    for (size_t index = 0; wide != NULL && index < count; index++)
    {
        free(wide[index]);
    }
    free(wide);
    if (!converted || builder.failed)
    {
        free(builder.text);
        return NULL;
    }
    return builder.text;
}

/* -------------------------------------------------------------------------
 * The child's standard handles.
 * ------------------------------------------------------------------------- */

/* A captured stream: the pipe's end the parent reads, what was read, and
 * the thread that reads it. */
typedef struct tb_win32_capture
{
    HANDLE read;
    HANDLE thread;
    char *bytes;
    size_t length;
    size_t capacity;
    bool failed;
} tb_win32_capture;

/* The three handles a child is given, each inheritable and its own, so that
 * the handle list names each once. */
typedef struct tb_win32_streams
{
    HANDLE handles[3];
    tb_win32_capture captures[3];
} tb_win32_streams;

static HANDLE tb_win32_inheritable_copy(HANDLE handle)
{
    HANDLE copy = NULL;
    if (!DuplicateHandle(GetCurrentProcess(), handle, GetCurrentProcess(), &copy, 0, TRUE,
                         DUPLICATE_SAME_ACCESS))
    {
        return NULL;
    }
    return copy;
}

static HANDLE tb_win32_null_device(bool for_reading)
{
    SECURITY_ATTRIBUTES security = {sizeof(security), NULL, TRUE};
    const HANDLE device =
        CreateFileW(L"NUL", for_reading ? GENERIC_READ : GENERIC_WRITE,
                    FILE_SHARE_READ | FILE_SHARE_WRITE, &security, OPEN_EXISTING, 0, NULL);
    return device == INVALID_HANDLE_VALUE ? NULL : device;
}

/* The handle for stream `index` (0 input, 1 output, 2 error), as `pipe`
 * says. False when it could not be made. */
static bool tb_win32_open_stream(tb_win32_streams *streams, size_t index, tb_process_pipe pipe)
{
    static const DWORD standard[] = {STD_INPUT_HANDLE, STD_OUTPUT_HANDLE, STD_ERROR_HANDLE};
    SECURITY_ATTRIBUTES security = {sizeof(security), NULL, TRUE};

    if (pipe == TB_PROCESS_PIPE_CAPTURE)
    {
        HANDLE read = NULL;
        HANDLE write = NULL;
        if (!CreatePipe(&read, &write, &security, 0))
        {
            /* coverage-off: a pipe fails only when the system is out of handles */
            return false;
            /* coverage-on */
        }
        /* The parent's end stays its own. */
        (void)SetHandleInformation(read, HANDLE_FLAG_INHERIT, 0);
        streams->captures[index].read = read;
        streams->handles[index] = write;
        return true;
    }
    if (pipe == TB_PROCESS_PIPE_INHERIT)
    {
        const HANDLE own = GetStdHandle(standard[index]);
        if (own != NULL && own != INVALID_HANDLE_VALUE)
        {
            streams->handles[index] = tb_win32_inheritable_copy(own);
            if (streams->handles[index] != NULL)
            {
                return true;
            }
        }
        /* A process with no such stream, as a GUI one, gives the child none. */
    }
    streams->handles[index] = tb_win32_null_device(index == 0);
    return streams->handles[index] != NULL;
}

static void tb_win32_close(HANDLE *handle)
{
    if (*handle != NULL && *handle != INVALID_HANDLE_VALUE)
    {
        (void)CloseHandle(*handle);
    }
    *handle = NULL;
}

static DWORD WINAPI tb_win32_read_capture(LPVOID parameter)
{
    tb_win32_capture *const capture = (tb_win32_capture *)parameter;
    char chunk[TB_WIN32_READ_CHUNK];

    for (;;)
    {
        DWORD read = 0;
        if (!ReadFile(capture->read, chunk, (DWORD)sizeof(chunk), &read, NULL) || read == 0)
        {
            /* The child, and every process that shares its end, closed it. */
            return 0;
        }
        if (capture->length + read + 1u > capture->capacity)
        {
            size_t capacity = capture->capacity == 0 ? TB_WIN32_READ_CHUNK : capture->capacity;
            while (capacity < capture->length + read + 1u)
            {
                capacity *= 2u;
            }
            char *const grown = (char *)realloc(capture->bytes, capacity);
            if (grown == NULL)
            {
                /* coverage-off: allocation fails only when the system is out of memory */
                capture->failed = true;
                return 1;
                /* coverage-on */
            }
            capture->bytes = grown;
            capture->capacity = capacity;
        }
        memcpy(capture->bytes + capture->length, chunk, read);
        capture->length += read;
    }
}

/* -------------------------------------------------------------------------
 * The run.
 * ------------------------------------------------------------------------- */

/* Starts the child with the three handles and no others. */
static tb_process_status tb_win32_start(const WCHAR *program, WCHAR *command_line,
                                        WCHAR *environment, const WCHAR *directory,
                                        tb_win32_streams *streams, PROCESS_INFORMATION *process)
{
    STARTUPINFOEXW startup = {0};
    SIZE_T size = 0;
    LPPROC_THREAD_ATTRIBUTE_LIST list = NULL;
    tb_process_status status = TB_PROCESS_START_FAILED;

    (void)InitializeProcThreadAttributeList(NULL, 1, 0, &size);
    list = (LPPROC_THREAD_ATTRIBUTE_LIST)malloc(size);
    if (list == NULL || !InitializeProcThreadAttributeList(list, 1, 0, &size))
    {
        /* coverage-off: only a system out of memory fails here */
        free(list);
        return TB_PROCESS_START_FAILED;
        /* coverage-on */
    }
    if (UpdateProcThreadAttribute(list, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, streams->handles,
                                  sizeof(streams->handles), NULL, NULL))
    {
        startup.StartupInfo.cb = sizeof(startup);
        startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
        startup.StartupInfo.hStdInput = streams->handles[0];
        startup.StartupInfo.hStdOutput = streams->handles[1];
        startup.StartupInfo.hStdError = streams->handles[2];
        startup.lpAttributeList = list;
        if (CreateProcessW(program, command_line, NULL, NULL, TRUE,
                           EXTENDED_STARTUPINFO_PRESENT | CREATE_UNICODE_ENVIRONMENT, environment,
                           directory, &startup.StartupInfo, process))
        {
            status = TB_PROCESS_EXITED;
        }
    }
    DeleteProcThreadAttributeList(list);
    free(list);
    return status;
}

/* Waits for the child, ending it when it runs past its time. */
static tb_process_status tb_win32_wait(const PROCESS_INFORMATION *process, uint32_t timeout,
                                       int *exit_code)
{
    const DWORD waited = WaitForSingleObject(process->hProcess, timeout == 0 ? INFINITE : timeout);
    DWORD code = 0;

    if (waited == WAIT_TIMEOUT)
    {
        (void)TerminateProcess(process->hProcess, TB_WIN32_TIMED_OUT_CODE);
        (void)WaitForSingleObject(process->hProcess, INFINITE);
        return TB_PROCESS_TIMED_OUT;
    }
    if (waited != WAIT_OBJECT_0 || !GetExitCodeProcess(process->hProcess, &code))
    {
        /* coverage-off: waiting on a process of our own fails only when the
         * system does */
        return TB_PROCESS_WAIT_FAILED;
        /* coverage-on */
    }
    *exit_code = (int)code;
    return TB_PROCESS_EXITED;
}

/* Starts a reader for each captured stream. */
static bool tb_win32_start_readers(tb_win32_streams *streams)
{
    for (size_t index = 1; index < 3; index++)
    {
        tb_win32_capture *const capture = &streams->captures[index];
        if (capture->read == NULL)
        {
            continue;
        }
        capture->thread = CreateThread(NULL, 0, tb_win32_read_capture, capture, 0, NULL);
        if (capture->thread == NULL)
        {
            /* coverage-off: a thread fails to start only when the system is
             * out of resources */
            return false;
            /* coverage-on */
        }
    }
    return true;
}

/* Waits for the readers, gives up on any a grandchild keeps reading, and
 * hands what they read to the outcome. False when one failed. */
static bool tb_win32_finish_readers(tb_win32_streams *streams, tb_process_outcome *outcome)
{
    bool complete = true;

    for (size_t index = 1; index < 3; index++)
    {
        tb_win32_capture *const capture = &streams->captures[index];
        char **const text = index == 1 ? &outcome->output : &outcome->error;
        size_t *const length = index == 1 ? &outcome->output_length : &outcome->error_length;
        if (capture->read == NULL)
        {
            continue;
        }
        if (capture->thread != NULL &&
            WaitForSingleObject(capture->thread, TB_WIN32_READER_GRACE) == WAIT_TIMEOUT)
        {
            (void)CancelSynchronousIo(capture->thread);
            (void)WaitForSingleObject(capture->thread, INFINITE);
        }
        tb_win32_close(&capture->thread);
        complete = complete && !capture->failed;
        if (capture->bytes == NULL)
        {
            capture->bytes = (char *)malloc(1);
            if (capture->bytes == NULL)
            {
                /* coverage-off: allocation fails only when the system is out of memory */
                complete = false;
                continue;
                /* coverage-on */
            }
        }
        capture->bytes[capture->length] = '\0';
        *text = capture->bytes;
        *length = capture->length;
        capture->bytes = NULL;
    }
    return complete;
}

static void tb_win32_release_streams(tb_win32_streams *streams)
{
    for (size_t index = 0; index < 3; index++)
    {
        tb_win32_close(&streams->handles[index]);
        tb_win32_close(&streams->captures[index].read);
        tb_win32_close(&streams->captures[index].thread);
        free(streams->captures[index].bytes);
        streams->captures[index].bytes = NULL;
    }
}

/* The converted parts of a command, each from malloc. */
typedef struct tb_win32_command
{
    WCHAR *program;
    WCHAR **arguments;
    size_t argument_count;
    WCHAR *command_line;
    WCHAR *directory;
    WCHAR *environment;
} tb_win32_command;

static void tb_win32_command_release(tb_win32_command *converted)
{
    for (size_t index = 0; converted->arguments != NULL && index < converted->argument_count;
         index++)
    {
        free(converted->arguments[index]);
    }
    free(converted->arguments);
    free(converted->program);
    free(converted->command_line);
    free(converted->directory);
    free(converted->environment);
}

/* Converts the command, and finds its program. */
static tb_process_status tb_win32_convert(const tb_process_command *command,
                                          tb_win32_command *converted)
{
    WCHAR *const name = tb_win32_wide(command->program);

    if (name == NULL)
    {
        return TB_PROCESS_NOT_FOUND;
    }
    converted->program = tb_win32_find_program(name);
    free(name);
    if (converted->program == NULL)
    {
        return TB_PROCESS_NOT_FOUND;
    }
    converted->arguments = (WCHAR **)calloc(
        command->argument_count > 0 ? command->argument_count : 1u, sizeof(WCHAR *));
    if (converted->arguments == NULL)
    {
        /* coverage-off: allocation fails only when the system is out of memory */
        return TB_PROCESS_START_FAILED;
        /* coverage-on */
    }
    converted->argument_count = command->argument_count;
    for (size_t index = 0; index < command->argument_count; index++)
    {
        converted->arguments[index] = tb_win32_wide(command->arguments[index]);
        if (converted->arguments[index] == NULL)
        {
            return TB_PROCESS_START_FAILED;
        }
    }
    converted->command_line = tb_win32_command_line(
        converted->program, (const WCHAR *const *)converted->arguments, converted->argument_count);
    if (converted->command_line == NULL)
    {
        return TB_PROCESS_START_FAILED;
    }
    if (command->directory != NULL)
    {
        converted->directory = tb_win32_wide(command->directory);
        if (converted->directory == NULL)
        {
            return TB_PROCESS_START_FAILED;
        }
    }
    if (command->environment != NULL)
    {
        converted->environment =
            tb_win32_environment(command->environment, command->environment_count);
        if (converted->environment == NULL)
        {
            return TB_PROCESS_START_FAILED;
        }
    }
    return TB_PROCESS_EXITED;
}

tb_process_status tb_process_run(const tb_process_command *command, tb_process_outcome *outcome)
{
    tb_win32_command converted = {0};
    tb_win32_streams streams = {0};
    PROCESS_INFORMATION process = {0};
    tb_process_status status = TB_PROCESS_EXITED;

    TB_ASSERT(command != NULL && command->program != NULL && outcome != NULL);
    const tb_process_pipe pipes[] = {command->input, command->output, command->error};
    TB_ASSERT(command->input != TB_PROCESS_PIPE_CAPTURE);
    TB_ASSERT(command->arguments != NULL || command->argument_count == 0);
    TB_ASSERT(command->environment != NULL || command->environment_count == 0);
    *outcome = TB_LITERAL(tb_process_outcome) TB_PROCESS_OUTCOME_INIT;
    status = tb_win32_convert(command, &converted);
    for (size_t index = 0; status == TB_PROCESS_EXITED && index < 3; index++)
    {
        if (!tb_win32_open_stream(&streams, index, pipes[index]))
        {
            /* coverage-off: only a system out of handles fails here */
            status = TB_PROCESS_START_FAILED;
            /* coverage-on */
        }
    }
    if (status == TB_PROCESS_EXITED)
    {
        status = tb_win32_start(converted.program, converted.command_line, converted.environment,
                                converted.directory, &streams, &process);
    }
    /* The child holds its own copies now; the parent's would keep a pipe
     * open after the child ends. */
    for (size_t index = 0; index < 3; index++)
    {
        tb_win32_close(&streams.handles[index]);
    }
    if (status == TB_PROCESS_EXITED)
    {
        if (!tb_win32_start_readers(&streams))
        {
            /* coverage-off: as tb_win32_start_readers() */
            (void)TerminateProcess(process.hProcess, TB_WIN32_TIMED_OUT_CODE);
            /* coverage-on */
        }
        status = tb_win32_wait(&process, command->timeout_milliseconds, &outcome->exit_code);
        if (!tb_win32_finish_readers(&streams, outcome) && status == TB_PROCESS_EXITED)
        {
            /* coverage-off: as tb_win32_read_capture() */
            status = TB_PROCESS_WAIT_FAILED;
            /* coverage-on */
        }
        tb_win32_close(&process.hThread);
        tb_win32_close(&process.hProcess);
    }
    tb_win32_release_streams(&streams);
    tb_win32_command_release(&converted);
    outcome->status = status;
    return status;
}
