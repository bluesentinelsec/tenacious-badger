/* Version-control backends: a registry of tables, git run as a child
 * process, and none. */
#include "badger/vcs.h"

#include "command_internal.h"

#include "badger/assert.h"
#include "badger/environment.h"
#include "badger/fatal.h"
#include "badger/file.h"
#include "badger/fmt.h"
#include "badger/memory.h"
#include "badger/process.h"
#include "badger/size.h"
#include "badger/str.h"

#include <string.h>

/* Elements of an array. */
#define TB_VCS_COUNT_OF(array) (sizeof(array) / sizeof((array)[0]))

/* How long git may take for any one thing asked of it, in milliseconds. */
#define TB_VCS_GIT_TIMEOUT 30000u

/* How long a fetch, or an export of a whole tree, may take: a package may be
 * large and a network slow. */
#define TB_VCS_GIT_FETCH_TIMEOUT 600000u

struct tb_vcs_registry
{
    tb_vcs_backend *backends;
    size_t count;
    size_t capacity;
};

/* -------------------------------------------------------------------------
 * git.
 * ------------------------------------------------------------------------- */

/* Runs git with `arguments` in `directory`, keeping its output, with the
 * process's environment, or `environment` when it is not NULL. */
static bool tb_vcs_git_run_with(const char *directory, const char *const *arguments, size_t count,
                                const char *const *environment, size_t environment_count,
                                uint32_t timeout, tb_process_outcome *outcome)
{
    return tb_project_command_run("git", directory, arguments, count, environment,
                                  environment_count, timeout, outcome);
}

/* Runs git with `arguments` in `directory`, keeping its output. */
static bool tb_vcs_git_run(const char *directory, const char *const *arguments, size_t count,
                           tb_process_outcome *outcome)
{
    return tb_vcs_git_run_with(directory, arguments, count, NULL, 0, TB_VCS_GIT_TIMEOUT, outcome);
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
                        tb_project_command_first_line(&outcome, answer, sizeof(answer)) &&
                        tb_str_equal(answer, "true");
    tb_process_outcome_release(&outcome);
    return inside;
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
        if (!tb_project_command_one_line(&outcome, said, sizeof(said)))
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
                       tb_project_command_first_line(&outcome, buffer, capacity);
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

/* -------------------------------------------------------------------------
 * git: what fetching a package needs.
 * ------------------------------------------------------------------------- */

/* Bytes of a path or an argument made of one. */
#define TB_VCS_PATH_CAPACITY 4200

/* Says that `what` failed, with what git wrote, or how it ended. */
static void tb_vcs_git_failed(const tb_process_outcome *outcome, const char *what, char *message,
                              size_t capacity)
{
    char said[TB_VCS_MESSAGE_CAPACITY] = {0};

    if (outcome->status == TB_PROCESS_NOT_FOUND)
    {
        (void)tb_fmt_buffer(message, capacity, "git %s failed: git is not installed", what);
        return;
    }
    if (!tb_project_command_one_line(outcome, said, sizeof(said)))
    {
        (void)tb_fmt_buffer(said, sizeof(said), "%s", tb_process_status_name(outcome->status));
    }
    (void)tb_fmt_buffer(message, capacity, "git %s failed: %s", what, said);
}

static bool tb_vcs_git_commit_all(void *context, const char *path, const char *text, char *message,
                                  size_t capacity)
{
    const char *const add[] = {"add", "--all"};
    const char *const commit[] = {"commit", "--quiet", "--message", text};
    tb_process_outcome outcome = TB_PROCESS_OUTCOME_INIT;

    (void)context;
    TB_ASSERT(path != NULL && text != NULL && message != NULL);
    if (!tb_vcs_git_run(path, add, 2, &outcome))
    {
        tb_vcs_git_failed(&outcome, "add", message, capacity);
        tb_process_outcome_release(&outcome);
        return false;
    }
    tb_process_outcome_release(&outcome);
    /* A commit may run hooks and ask for a signature. */
    const bool committed =
        tb_vcs_git_run_with(path, commit, 4, NULL, 0, TB_VCS_GIT_FETCH_TIMEOUT, &outcome);
    if (!committed)
    {
        tb_vcs_git_failed(&outcome, "commit", message, capacity);
    }
    tb_process_outcome_release(&outcome);
    return committed;
}

/* -------------------------------------------------------------------------
 * git: what releasing a project needs.
 * ------------------------------------------------------------------------- */

/* The first line git answers with, or nothing where it answers nothing or fails. */
static void tb_vcs_git_answer(const char *path, const char *const *arguments, size_t count,
                              char *buffer, size_t capacity)
{
    tb_process_outcome outcome = TB_PROCESS_OUTCOME_INIT;

    if (!tb_vcs_git_run(path, arguments, count, &outcome) ||
        !tb_project_command_first_line(&outcome, buffer, capacity))
    {
        buffer[0] = '\0';
    }
    tb_process_outcome_release(&outcome);
}

static bool tb_vcs_git_describe(void *context, const char *path, tb_vcs_repository *repository,
                                char *message, size_t capacity)
{
    /* Two characters say how a file differs, and a space comes before its path. */
    static const size_t before_path = 3;
    static const char *const status[] = {"status", "--porcelain", "--untracked-files=normal"};
    static const char *const prefix[] = {"rev-parse", "--show-prefix"};
    static const char *const branch[] = {"symbolic-ref", "--quiet", "--short", "HEAD"};
    static const char *const remote[] = {"remote", "get-url", "origin"};
    tb_process_outcome outcome = TB_PROCESS_OUTCOME_INIT;
    char line[TB_VCS_NAME_CAPACITY] = {0};

    (void)context;
    TB_ASSERT(path != NULL && repository != NULL && message != NULL);
    *repository = TB_LITERAL(tb_vcs_repository){0};
    if (!tb_vcs_git_run(path, status, TB_VCS_COUNT_OF(status), &outcome))
    {
        tb_vcs_git_failed(&outcome, "status", message, capacity);
        tb_process_outcome_release(&outcome);
        return false;
    }
    if (outcome.output_length > 0)
    {
        /* One whose path is too long to hold is still a change. */
        const bool held = tb_project_command_first_line(&outcome, line, sizeof(line)) &&
                          tb_str_length(line) > before_path;
        (void)tb_fmt_buffer(repository->changed, sizeof(repository->changed), "%s",
                            held ? line + before_path : "a file");
    }
    tb_process_outcome_release(&outcome);
    tb_vcs_git_answer(path, prefix, TB_VCS_COUNT_OF(prefix), line, sizeof(line));
    repository->is_root = line[0] == '\0';
    tb_vcs_git_answer(path, branch, TB_VCS_COUNT_OF(branch), repository->branch,
                      sizeof(repository->branch));
    tb_vcs_git_answer(path, remote, TB_VCS_COUNT_OF(remote), repository->remote,
                      sizeof(repository->remote));
    return true;
}

static bool tb_vcs_git_push_tag(void *context, const char *path, const char *branch,
                                const char *tag, const char *text, char *message, size_t capacity)
{
    const char *const make[] = {"tag", "--annotate", "--message", text, tag};
    const char *const forget[] = {"tag", "--delete", tag};
    tb_process_outcome outcome = TB_PROCESS_OUTCOME_INIT;

    (void)context;
    TB_ASSERT(path != NULL && branch != NULL && tag != NULL && text != NULL && message != NULL);
    /* A tag may ask for a signature. */
    if (!tb_vcs_git_run_with(path, make, TB_VCS_COUNT_OF(make), NULL, 0, TB_VCS_GIT_FETCH_TIMEOUT,
                             &outcome))
    {
        tb_vcs_git_failed(&outcome, "tag", message, capacity);
        tb_process_outcome_release(&outcome);
        return false;
    }
    tb_process_outcome_release(&outcome);
    char *const branch_ref = tb_str_cat(NULL, "refs/heads/", branch);
    char *const tag_ref = tb_str_cat(NULL, "refs/tags/", tag);
    const char *const push[] = {"push", "--quiet", "--atomic", "origin", branch_ref, tag_ref};
    const bool pushed = tb_vcs_git_run_with(path, push, TB_VCS_COUNT_OF(push), NULL, 0,
                                            TB_VCS_GIT_FETCH_TIMEOUT, &outcome);
    if (!pushed)
    {
        tb_process_outcome forgotten = TB_PROCESS_OUTCOME_INIT;
        tb_vcs_git_failed(&outcome, "push", message, capacity);
        (void)tb_vcs_git_run(path, forget, TB_VCS_COUNT_OF(forget), &forgotten);
        tb_process_outcome_release(&forgotten);
    }
    tb_process_outcome_release(&outcome);
    tb_str_free(NULL, tag_ref);
    tb_str_free(NULL, branch_ref);
    return pushed;
}

/* A line of `git ls-remote --tags`: its commit, and its tag without
 * `refs/tags/`, each terminated in place. False for a line of another shape. */
static bool tb_vcs_tag_line(char *line, char **commit, char **tag)
{
    static const char prefix[] = "refs/tags/";
    const size_t tab = tb_str_find_char(line, 0, TB_STR_END, '\t');

    if (tab == TB_STR_NOT_FOUND || !tb_str_starts_with(line + tab + 1, prefix))
    {
        return false;
    }
    line[tab] = '\0';
    *commit = line;
    *tag = line + tab + 1 + (sizeof(prefix) - 1);
    return true;
}

/* Visits the tag held back, if any, and forgets it. */
static void tb_vcs_tag_flush(tb_vcs_tag_visitor *visit, void *visit_context, char **tag,
                             char **commit)
{
    if (*tag != NULL)
    {
        visit(visit_context, *tag, *commit);
    }
    *tag = NULL;
    *commit = NULL;
}

static bool tb_vcs_git_list_tags(void *context, const char *url, tb_vcs_tag_visitor *visit,
                                 void *visit_context, char *message, size_t capacity)
{
    const char *const arguments[] = {"ls-remote", "--tags", url};
    tb_process_outcome outcome = TB_PROCESS_OUTCOME_INIT;
    char *held_tag = NULL;
    char *held_commit = NULL;
    size_t begin = 0;

    (void)context;
    TB_ASSERT(url != NULL && visit != NULL && message != NULL);
    if (!tb_vcs_git_run_with(NULL, arguments, 3, NULL, 0, TB_VCS_GIT_FETCH_TIMEOUT, &outcome))
    {
        tb_vcs_git_failed(&outcome, "ls-remote", message, capacity);
        tb_process_outcome_release(&outcome);
        return false;
    }
    /* An annotated tag is listed twice, the second time peeled to its
     * commit with `^{}` after its name: a tag is held back until the line
     * after it says whether it is. */
    while (outcome.output != NULL && begin < outcome.output_length)
    {
        /* Lines before are ended in place, so the next is looked for in bytes. */
        const char *const found =
            (const char *)memchr(outcome.output + begin, '\n', outcome.output_length - begin);
        const size_t end = found != NULL ? (size_t)(found - outcome.output) : outcome.output_length;
        char *commit = NULL;
        char *tag = NULL;

        outcome.output[end] = '\0';
        if (end > begin && outcome.output[end - 1] == '\r')
        {
            outcome.output[end - 1] = '\0';
        }
        if (tb_vcs_tag_line(outcome.output + begin, &commit, &tag))
        {
            const size_t length = tb_str_length(tag);
            if (length > 3 && tb_str_ends_with(tag, "^{}"))
            {
                tag[length - 3] = '\0';
                if (held_tag != NULL && tb_str_equal(held_tag, tag))
                {
                    held_commit = commit;
                }
                tb_vcs_tag_flush(visit, visit_context, &held_tag, &held_commit);
            }
            else
            {
                tb_vcs_tag_flush(visit, visit_context, &held_tag, &held_commit);
                held_tag = tag;
                held_commit = commit;
            }
        }
        begin = end + 1;
    }
    tb_vcs_tag_flush(visit, visit_context, &held_tag, &held_commit);
    tb_process_outcome_release(&outcome);
    return true;
}

/* Whether the bare repository `store` holds `commit`. */
static bool tb_vcs_git_has_commit(const char *git_directory, const char *commit)
{
    char object[TB_VCS_PATH_CAPACITY] = {0};
    const char *const arguments[] = {git_directory, "cat-file", "-e", object};
    tb_process_outcome outcome = TB_PROCESS_OUTCOME_INIT;

    (void)tb_fmt_buffer(object, sizeof(object), "%s^{commit}", commit);
    const bool found = tb_vcs_git_run(NULL, arguments, 4, &outcome);
    tb_process_outcome_release(&outcome);
    return found;
}

/* Makes `store` a bare repository when it is not one yet. */
static bool tb_vcs_git_make_store(const char *store, char *message, size_t capacity)
{
    const char *const arguments[] = {"init", "--bare", "--quiet", store};
    tb_process_outcome outcome = TB_PROCESS_OUTCOME_INIT;
    char head[TB_VCS_PATH_CAPACITY] = {0};
    tb_fs_info info = TB_ZERO;

    (void)tb_fmt_buffer(head, sizeof(head), "%s/HEAD", store);
    if (tb_fs_query(tb_path_from_string(head), &info) == TB_FS_OK)
    {
        return true;
    }
    const bool made = tb_vcs_git_run(NULL, arguments, 4, &outcome);
    if (!made)
    {
        tb_vcs_git_failed(&outcome, "init", message, capacity);
    }
    tb_process_outcome_release(&outcome);
    return made;
}

static bool tb_vcs_git_fetch_commit(void *context, const char *url, const char *store,
                                    const char *commit, char *message, size_t capacity)
{
    char git_directory[TB_VCS_PATH_CAPACITY] = {0};
    char hooks[TB_VCS_PATH_CAPACITY] = {0};
    char reference[TB_VCS_PATH_CAPACITY] = {0};
    tb_process_outcome outcome = TB_PROCESS_OUTCOME_INIT;

    (void)context;
    TB_ASSERT(url != NULL && store != NULL && commit != NULL && message != NULL);
    (void)tb_fmt_buffer(git_directory, sizeof(git_directory), "--git-dir=%s", store);
    if (!tb_vcs_git_make_store(store, message, capacity))
    {
        return false;
    }
    if (tb_vcs_git_has_commit(git_directory, commit))
    {
        return true;
    }
    /* The store's own hooks are the samples `git init` writes, none of which
     * runs: pointing hooksPath at them keeps a hook the developer set for
     * every repository from running on a package's fetch. */
    (void)tb_fmt_buffer(hooks, sizeof(hooks), "core.hooksPath=%s/hooks", store);
    const char *const fetch[] = {"-c",        hooks,       git_directory, "fetch", "--quiet",
                                 "--no-tags", "--depth=1", url,           commit};
    if (!tb_vcs_git_run_with(NULL, fetch, TB_VCS_COUNT_OF(fetch), NULL, 0, TB_VCS_GIT_FETCH_TIMEOUT,
                             &outcome))
    {
        tb_vcs_git_failed(&outcome, "fetch", message, capacity);
        tb_process_outcome_release(&outcome);
        return false;
    }
    tb_process_outcome_release(&outcome);
    if (!tb_vcs_git_has_commit(git_directory, commit))
    {
        (void)tb_fmt_buffer(message, capacity, "git fetch of %s from %s gave no such commit",
                            commit, url);
        return false;
    }
    /* A reference keeps the commit from being collected as unreachable. */
    (void)tb_fmt_buffer(reference, sizeof(reference), "refs/badger/%s", commit);
    const char *const keep[] = {git_directory, "update-ref", reference, commit};
    const bool kept = tb_vcs_git_run(NULL, keep, TB_VCS_COUNT_OF(keep), &outcome);
    if (!kept)
    {
        tb_vcs_git_failed(&outcome, "update-ref", message, capacity);
    }
    tb_process_outcome_release(&outcome);
    return kept;
}

static bool tb_vcs_git_read_file(void *context, const char *store, const char *commit,
                                 const char *path, char **text, size_t *length, bool *missing,
                                 char *message, size_t capacity)
{
    char git_directory[TB_VCS_PATH_CAPACITY] = {0};
    char object[TB_VCS_PATH_CAPACITY] = {0};
    tb_process_outcome outcome = TB_PROCESS_OUTCOME_INIT;
    const char *const list[] = {git_directory, "ls-tree", "--full-tree", commit, "--", path};

    (void)context;
    TB_ASSERT(store != NULL && commit != NULL && path != NULL && text != NULL && length != NULL &&
              missing != NULL && message != NULL);
    *missing = false;
    (void)tb_fmt_buffer(git_directory, sizeof(git_directory), "--git-dir=%s", store);
    /* ls-tree tells a file that is not there from a failure, in any language. */
    if (!tb_vcs_git_run(NULL, list, TB_VCS_COUNT_OF(list), &outcome))
    {
        tb_vcs_git_failed(&outcome, "ls-tree", message, capacity);
        tb_process_outcome_release(&outcome);
        return false;
    }
    if (outcome.output_length == 0)
    {
        *missing = true;
        (void)tb_fmt_buffer(message, capacity, "%s has no file %s", commit, path);
        tb_process_outcome_release(&outcome);
        return false;
    }
    tb_process_outcome_release(&outcome);
    (void)tb_fmt_buffer(object, sizeof(object), "%s:%s", commit, path);
    const char *const show[] = {git_directory, "cat-file", "blob", object};
    if (!tb_vcs_git_run(NULL, show, TB_VCS_COUNT_OF(show), &outcome))
    {
        tb_vcs_git_failed(&outcome, "cat-file", message, capacity);
        tb_process_outcome_release(&outcome);
        return false;
    }
    char *const copy = (char *)tb_malloc(outcome.output_length + 1u);
    if (outcome.output_length > 0)
    {
        memcpy(copy, outcome.output, outcome.output_length);
    }
    copy[outcome.output_length] = '\0';
    *text = copy;
    *length = outcome.output_length;
    tb_process_outcome_release(&outcome);
    return true;
}

/* The process's environment, as "NAME=VALUE", with one more variable. */
typedef struct tb_vcs_environment
{
    char **entries;
    size_t count;
    size_t capacity;
    const char *skip; /* A name left out, as it is given again. */
} tb_vcs_environment;

static void tb_vcs_environment_push(tb_vcs_environment *environment, char *entry)
{
    if (environment->count == environment->capacity)
    {
        size_t capacity = 0;
        if (!tb_size_grow(environment->capacity, environment->count + 1u, sizeof(char *),
                          &capacity))
        {
            /* coverage-off: more variables than memory holds */
            tb_fatal("vcs: an environment of more variables than memory holds");
            /* coverage-on */
        }
        environment->entries =
            (char **)tb_realloc_array(environment->entries, capacity, sizeof(char *));
        environment->capacity = capacity;
    }
    environment->entries[environment->count] = entry;
    environment->count++;
}

static bool tb_vcs_environment_visit(const char *name, const char *value, void *context)
{
    tb_vcs_environment *const environment = (tb_vcs_environment *)context;

    if (!tb_str_equal(name, environment->skip))
    {
        tb_vcs_environment_push(environment, tb_fmt_string(NULL, "%s=%s", name, value));
    }
    return true;
}

static void tb_vcs_environment_release(tb_vcs_environment *environment)
{
    for (size_t index = 0; index < environment->count; index++)
    {
        tb_str_free(NULL, environment->entries[index]);
    }
    tb_free(environment->entries);
    *environment = TB_LITERAL(tb_vcs_environment){0};
}

/* Visits each executable file of `listing`, what `git ls-tree -r -z` wrote:
 * records `<mode> <type> <object>\t<path>`, each ended by a zero byte. */
static void tb_vcs_visit_executables(const tb_process_outcome *listing,
                                     tb_vcs_path_visitor *executable, void *visit_context)
{
    size_t begin = 0;

    while (listing->output != NULL && begin < listing->output_length)
    {
        const char *const record = listing->output + begin;
        const size_t length = tb_str_length(record);
        const size_t tab = tb_str_find_char(record, 0, length, '\t');

        if (tab != TB_STR_NOT_FOUND && tb_str_starts_with(record, "100755 "))
        {
            executable(visit_context, record + tab + 1);
        }
        begin += length + 1u;
    }
}

static bool tb_vcs_git_export_tree(void *context, const char *store, const char *commit,
                                   const char *directory, tb_vcs_path_visitor *executable,
                                   void *visit_context, char *message, size_t capacity)
{
    char git_directory[TB_VCS_PATH_CAPACITY] = {0};
    char work_tree[TB_VCS_PATH_CAPACITY] = {0};
    char index_path[TB_VCS_PATH_CAPACITY] = {0};
    tb_vcs_environment environment = {.skip = "GIT_INDEX_FILE"};
    tb_process_outcome outcome = TB_PROCESS_OUTCOME_INIT;
    tb_file index_file = {0};
    bool exported = false;
    const char *const checkout[] = {"-c",
                                    "core.autocrlf=false",
                                    "-c",
                                    "core.symlinks=false",
                                    git_directory,
                                    work_tree,
                                    "checkout-index",
                                    "--all",
                                    "--force"};

    (void)context;
    TB_ASSERT(store != NULL && commit != NULL && directory != NULL && executable != NULL &&
              message != NULL);
    (void)tb_fmt_buffer(git_directory, sizeof(git_directory), "--git-dir=%s", store);
    (void)tb_fmt_buffer(work_tree, sizeof(work_tree), "--work-tree=%s", directory);
    /* An index of its own, named uniquely beside the store's files, so that
     * exports of one store at once do not share the store's index. git makes
     * the file; an empty one it would refuse. */
    if (tb_fs_temp_file(tb_path_from_string(store), index_path, sizeof(index_path), &index_file) !=
        TB_FS_OK)
    {
        (void)tb_fmt_buffer(message, capacity, "could not make an index file in %s", store);
        return false;
    }
    (void)tb_file_close(&index_file);
    (void)tb_fs_remove(tb_path_from_string(index_path));
    (void)tb_environment_visit(tb_vcs_environment_visit, &environment);
    tb_vcs_environment_push(&environment, tb_fmt_string(NULL, "GIT_INDEX_FILE=%s", index_path));

    const char *const list[] = {git_directory, "ls-tree", "-r", "-z", "--full-tree", commit};
    const char *const read_tree[] = {git_directory, "read-tree", commit};
    if (!tb_vcs_git_run_with(NULL, read_tree, TB_VCS_COUNT_OF(read_tree),
                             (const char *const *)environment.entries, environment.count,
                             TB_VCS_GIT_TIMEOUT, &outcome))
    {
        tb_vcs_git_failed(&outcome, "read-tree", message, capacity);
        goto cleanup;
    }
    tb_process_outcome_release(&outcome);
    if (!tb_vcs_git_run_with(NULL, checkout, TB_VCS_COUNT_OF(checkout),
                             (const char *const *)environment.entries, environment.count,
                             TB_VCS_GIT_FETCH_TIMEOUT, &outcome))
    {
        tb_vcs_git_failed(&outcome, "checkout-index", message, capacity);
        goto cleanup;
    }
    tb_process_outcome_release(&outcome);
    if (!tb_vcs_git_run(NULL, list, TB_VCS_COUNT_OF(list), &outcome))
    {
        tb_vcs_git_failed(&outcome, "ls-tree", message, capacity);
        goto cleanup;
    }
    tb_vcs_visit_executables(&outcome, executable, visit_context);
    exported = true;
cleanup:
    tb_process_outcome_release(&outcome);
    tb_vcs_environment_release(&environment);
    (void)tb_fs_remove(tb_path_from_string(index_path));
    return exported;
}

static const tb_vcs_backend tb_vcs_git_backend = {
    .name = "git",
    .summary = "git",
    .metadata_directory = ".git",
    .ignore_file = ".gitignore",
    .attributes_file = ".gitattributes",
    .version = 4,
    .available = tb_vcs_git_available,
    .install_hint = "Install git from https://git-scm.com, or choose --vcs none.",
    .inside_repository = tb_vcs_git_inside,
    .create_repository = tb_vcs_git_create,
    .user_name = tb_vcs_git_user_name,
    .user_handle = tb_vcs_git_user_handle,
    .list_tags = tb_vcs_git_list_tags,
    .fetch_commit = tb_vcs_git_fetch_commit,
    .read_file = tb_vcs_git_read_file,
    .export_tree = tb_vcs_git_export_tree,
    .commit_all = tb_vcs_git_commit_all,
    .describe = tb_vcs_git_describe,
    .push_tag = tb_vcs_git_push_tag,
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
    tb_vcs_registry *const registry = (tb_vcs_registry *)tb_calloc(1, sizeof(*registry));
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
        registry->backends = (tb_vcs_backend *)tb_realloc_array(registry->backends, capacity,
                                                                sizeof(tb_vcs_backend));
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
