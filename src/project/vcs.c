/* Version-control backends: a registry of tables, git run as a child
 * process, and none. */
#include "badger/vcs.h"

#include "badger/assert.h"
#include "badger/fmt.h"
#include "badger/memory.h"
#include "badger/process.h"
#include "badger/size.h"
#include "badger/str.h"

/* How long git may take for any one thing asked of it, in milliseconds. */
#define TB_VCS_GIT_TIMEOUT 30000u

struct tb_vcs_registry
{
    tb_vcs_backend *backends;
    size_t count;
    size_t capacity;
};

/* -------------------------------------------------------------------------
 * git.
 * ------------------------------------------------------------------------- */

/* Runs git with `arguments` in `directory`, keeping its output. */
static bool tb_vcs_git_run(const char *directory, const char *const *arguments, size_t count,
                           tb_process_outcome *outcome)
{
    tb_process_command command = TB_PROCESS_COMMAND_INIT;

    command.program = "git";
    command.arguments = arguments;
    command.argument_count = count;
    command.directory = directory;
    command.input = TB_PROCESS_PIPE_NULL;
    command.output = TB_PROCESS_PIPE_CAPTURE;
    command.error = TB_PROCESS_PIPE_CAPTURE;
    command.timeout_milliseconds = TB_VCS_GIT_TIMEOUT;
    return tb_process_run(&command, outcome) == TB_PROCESS_EXITED && outcome->exit_code == 0;
}

/* The first line of what git wrote, into `buffer`; false when it is empty. */
static bool tb_vcs_first_line(const tb_process_outcome *outcome, char *buffer, size_t capacity)
{
    size_t length = 0;

    if (outcome->output == NULL)
    {
        return false;
    }
    length = tb_str_find_any(outcome->output, 0, TB_STR_END, "\r\n");
    if (length == TB_STR_NOT_FOUND)
    {
        length = outcome->output_length;
    }
    if (length == 0 || length >= capacity)
    {
        return false;
    }
    (void)tb_fmt_buffer(buffer, capacity, "%.*s", (int)length, outcome->output);
    return true;
}

static bool tb_vcs_git_available(void *context)
{
    const char *const arguments[] = {"--version"};
    tb_process_outcome outcome = TB_PROCESS_OUTCOME_INIT;

    (void)context;
    const bool found = tb_vcs_git_run(NULL, arguments, 1, &outcome);
    tb_process_outcome_release(&outcome);
    return found;
}

static bool tb_vcs_git_inside(void *context, const char *path)
{
    const char *const arguments[] = {"rev-parse", "--is-inside-work-tree"};
    tb_process_outcome outcome = TB_PROCESS_OUTCOME_INIT;
    char answer[16] = {0};

    (void)context;
    TB_ASSERT(path != NULL);
    const bool inside = tb_vcs_git_run(path, arguments, 2, &outcome) &&
                        tb_vcs_first_line(&outcome, answer, sizeof(answer)) &&
                        tb_str_equal(answer, "true");
    tb_process_outcome_release(&outcome);
    return inside;
}

/* What git wrote to standard error, on one line for a message: each run of
 * line breaks a "; ", and none at either end. False when it wrote nothing. */
static bool tb_vcs_one_line(const tb_process_outcome *outcome, char *buffer, size_t capacity)
{
    static const char breaks[] = "\r\n";
    size_t used = 0;
    size_t begin = 0;

    if (outcome->error == NULL || capacity == 0)
    {
        return false;
    }
    buffer[0] = '\0';
    while (begin < outcome->error_length)
    {
        begin += tb_str_span(outcome->error, begin, outcome->error_length, breaks);
        if (begin >= outcome->error_length)
        {
            break;
        }
        size_t end = tb_str_find_any(outcome->error, begin, outcome->error_length, breaks);
        if (end == TB_STR_NOT_FOUND)
        {
            end = outcome->error_length;
        }
        used += tb_fmt_buffer(buffer + used, capacity - used, "%s%.*s", used > 0 ? "; " : "",
                              (int)(end - begin), outcome->error + begin);
        if (used >= capacity)
        {
            /* Cut short, and terminated, by the buffer. */
            break;
        }
        begin = end;
    }
    return buffer[0] != '\0';
}

static bool tb_vcs_git_create(void *context, const char *path, char *message, size_t capacity)
{
    const char *const arguments[] = {"init", "--quiet"};
    tb_process_outcome outcome = TB_PROCESS_OUTCOME_INIT;
    char said[TB_VCS_MESSAGE_CAPACITY] = {0};

    (void)context;
    TB_ASSERT(path != NULL && message != NULL);
    const bool created = tb_vcs_git_run(path, arguments, 2, &outcome);
    if (!created)
    {
        if (!tb_vcs_one_line(&outcome, said, sizeof(said)))
        {
            (void)tb_fmt_buffer(said, sizeof(said), "%s", tb_process_status_name(outcome.status));
        }
        (void)tb_fmt_buffer(message, capacity, "git init failed: %s", said);
    }
    tb_process_outcome_release(&outcome);
    return created;
}

/* git's setting `key`, as `git config --get` gives it. */
static bool tb_vcs_git_setting(const char *key, char *buffer, size_t capacity)
{
    const char *const arguments[] = {"config", "--get", key};
    tb_process_outcome outcome = TB_PROCESS_OUTCOME_INIT;

    const bool found = tb_vcs_git_run(NULL, arguments, 3, &outcome) &&
                       tb_vcs_first_line(&outcome, buffer, capacity);
    tb_process_outcome_release(&outcome);
    return found;
}

static bool tb_vcs_git_user_name(void *context, char *buffer, size_t capacity)
{
    (void)context;
    return tb_vcs_git_setting("user.name", buffer, capacity);
}

static bool tb_vcs_git_user_handle(void *context, char *buffer, size_t capacity)
{
    (void)context;
    return tb_vcs_git_setting("github.user", buffer, capacity);
}

static const tb_vcs_backend tb_vcs_git_backend = {
    .name = "git",
    .summary = "git",
    .metadata_directory = ".git",
    .ignore_file = ".gitignore",
    .version = 1,
    .available = tb_vcs_git_available,
    .install_hint = "Install git from https://git-scm.com, or choose --vcs none.",
    .inside_repository = tb_vcs_git_inside,
    .create_repository = tb_vcs_git_create,
    .user_name = tb_vcs_git_user_name,
    .user_handle = tb_vcs_git_user_handle,
};

const tb_vcs_backend *tb_vcs_git(void)
{
    return &tb_vcs_git_backend;
}

/* -------------------------------------------------------------------------
 * none.
 * ------------------------------------------------------------------------- */

static bool tb_vcs_none_available(void *context)
{
    (void)context;
    return true;
}

static bool tb_vcs_none_inside(void *context, const char *path)
{
    (void)context;
    (void)path;
    return false;
}

static bool tb_vcs_none_create(void *context, const char *path, char *message, size_t capacity)
{
    (void)context;
    (void)path;
    (void)message;
    (void)capacity;
    return true;
}

static const tb_vcs_backend tb_vcs_none_backend = {
    .name = "none",
    .summary = "none (no repository)",
    .version = 1,
    .available = tb_vcs_none_available,
    .inside_repository = tb_vcs_none_inside,
    .create_repository = tb_vcs_none_create,
};

const tb_vcs_backend *tb_vcs_none(void)
{
    return &tb_vcs_none_backend;
}

/* -------------------------------------------------------------------------
 * The registry.
 * ------------------------------------------------------------------------- */

tb_vcs_registry *tb_vcs_registry_create(void)
{
    tb_vcs_registry *const registry = tb_calloc(1, sizeof(*registry));
    tb_vcs_register(registry, tb_vcs_git());
    tb_vcs_register(registry, tb_vcs_none());
    return registry;
}

void tb_vcs_registry_destroy(tb_vcs_registry *registry)
{
    if (registry == NULL)
    {
        return;
    }
    tb_free(registry->backends);
    tb_free(registry);
}

void tb_vcs_register(tb_vcs_registry *registry, const tb_vcs_backend *backend)
{
    TB_ASSERT(registry != NULL && backend != NULL && backend->name != NULL);
    TB_ASSERT(backend->available != NULL && backend->inside_repository != NULL &&
              backend->create_repository != NULL);
    for (size_t index = 0; index < registry->count; index++)
    {
        if (tb_str_equal(registry->backends[index].name, backend->name))
        {
            registry->backends[index] = *backend;
            return;
        }
    }
    if (registry->count == registry->capacity)
    {
        size_t capacity = 0;
        if (!tb_size_grow(registry->capacity, registry->count + 1u, sizeof(tb_vcs_backend),
                          &capacity))
        {
            /* coverage-off: more backends than memory holds */
            TB_ASSERT(false);
            return;
            /* coverage-on */
        }
        registry->backends = tb_realloc_array(registry->backends, capacity, sizeof(tb_vcs_backend));
        registry->capacity = capacity;
    }
    registry->backends[registry->count] = *backend;
    registry->count++;
}

const tb_vcs_backend *tb_vcs_find(const tb_vcs_registry *registry, const char *name)
{
    TB_ASSERT(registry != NULL && name != NULL);
    for (size_t index = 0; index < registry->count; index++)
    {
        if (tb_str_equal(registry->backends[index].name, name))
        {
            return &registry->backends[index];
        }
    }
    return NULL;
}

size_t tb_vcs_count(const tb_vcs_registry *registry)
{
    TB_ASSERT(registry != NULL);
    return registry->count;
}

const tb_vcs_backend *tb_vcs_at(const tb_vcs_registry *registry, size_t index)
{
    TB_ASSERT(registry != NULL && index < registry->count);
    return &registry->backends[index];
}
