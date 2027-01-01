/* GitHub, through the user's own `gh`. */
#include "badger/forge.h"

#include "command_internal.h"

#include "badger/assert.h"
#include "badger/fmt.h"
#include "badger/memory.h"
#include "badger/process.h"
#include "badger/str.h"
#include "badger/text.h"
#include "badger/utf8.h"

#define TB_GITHUB_HOST "github.com"

/* How long gh may take for a question, and to make a repository and push to it, in
 * milliseconds. */
#define TB_GITHUB_TIMEOUT 30000u
#define TB_GITHUB_PUSH_TIMEOUT 600000u

/* The most characters that GitHub takes in a repository's description. */
#define TB_GITHUB_DESCRIPTION_LIMIT 350

/* What gh exits with where nobody is signed in (`gh help exit-codes`). */
#define TB_GITHUB_SIGNED_OUT 4

static bool tb_github_run(const char *directory, const char *const *arguments, size_t count,
                          uint32_t timeout, tb_process_outcome *outcome)
{
    return tb_project_command_run("gh", directory, arguments, count, NULL, 0, timeout, outcome);
}

/* Asks GitHub who is signed in: the answer's headers, a blank line, and the name. */
static bool tb_github_ask_user(tb_process_outcome *outcome)
{
    const char *const arguments[] = {"api",  "--hostname", TB_GITHUB_HOST, "--include",
                                     "--jq", ".login",     "user"};
    return tb_github_run(NULL, arguments, sizeof(arguments) / sizeof(arguments[0]),
                         TB_GITHUB_TIMEOUT, outcome);
}

static tb_text tb_github_output(const tb_process_outcome *outcome)
{
    return outcome->output != NULL ? tb_text_make(outcome->output, outcome->output_length)
                                   : tb_text_make("", 0);
}

/* The permissions of the user's token, which one header lists. False when there is no
 * such header, as for a token that is given its permissions another way. */
static bool tb_github_scopes(const tb_process_outcome *outcome, tb_text *scopes)
{
    static const char header[] = "x-oauth-scopes:";
    tb_text_splitter lines = tb_text_split(tb_github_output(outcome), TB_TEXT("\n"));
    tb_text line = {0};

    while (tb_text_split_next(&lines, &line))
    {
        const size_t length = sizeof(header) - 1;
        if (line.length >= length && tb_text_equal_ascii_case(tb_text_make(line.bytes, length),
                                                              tb_text_make(header, length)))
        {
            *scopes = tb_text_make(line.bytes + length, line.length - length);
            return true;
        }
    }
    return false;
}

/* Whether the list of permissions holds `workflow`. */
static bool tb_github_has_workflow(tb_text scopes)
{
    tb_text_splitter parts = tb_text_split(scopes, TB_TEXT(","));
    tb_text part = {0};

    while (tb_text_split_next(&parts, &part))
    {
        if (tb_text_equal(tb_text_trim(part, TB_TEXT(" \t\r")), TB_TEXT("workflow")))
        {
            return true;
        }
    }
    return false;
}

/* Whether gh pushes with the user's SSH key, which needs no permission of the token. */
static bool tb_github_pushes_by_ssh(void)
{
    const char *const arguments[] = {"config", "get", "git_protocol", "--host", TB_GITHUB_HOST};
    tb_process_outcome outcome = TB_PROCESS_OUTCOME_INIT;
    char protocol[16] = {0};

    const bool ssh = tb_github_run(NULL, arguments, sizeof(arguments) / sizeof(arguments[0]),
                                   TB_GITHUB_TIMEOUT, &outcome) &&
                     tb_project_command_first_line(&outcome, protocol, sizeof(protocol)) &&
                     tb_str_equal(protocol, "ssh");
    tb_process_outcome_release(&outcome);
    return ssh;
}

/* What gh wrote to standard error, or how it ended. */
static void tb_github_reason(const tb_process_outcome *outcome, char *buffer, size_t capacity)
{
    if (!tb_project_command_one_line(outcome, buffer, capacity))
    {
        (void)tb_fmt_buffer(buffer, capacity, "%s", tb_process_status_name(outcome->status));
    }
}

static bool tb_github_ready(void *context, bool workflows, char *message, size_t capacity)
{
    tb_process_outcome outcome = TB_PROCESS_OUTCOME_INIT;
    char said[TB_FORGE_MESSAGE_CAPACITY] = {0};
    tb_text scopes = {0};

    (void)context;
    TB_ASSERT(message != NULL && capacity > 0);
    message[0] = '\0';
    bool ready = tb_github_ask_user(&outcome);
    if (outcome.status == TB_PROCESS_NOT_FOUND)
    {
        (void)tb_fmt_buffer(message, capacity,
                            "gh, GitHub's command line, was not found. Install it from "
                            "https://cli.github.com, then run `gh auth login`.");
    }
    else if (!ready)
    {
        tb_github_reason(&outcome, said, sizeof(said));
        if (outcome.exit_code == TB_GITHUB_SIGNED_OUT ||
            tb_str_find(said, 0, TB_STR_END, "HTTP 401") != TB_STR_NOT_FOUND)
        {
            (void)tb_fmt_buffer(message, capacity,
                                "gh is not signed in to GitHub. Run `gh auth login`.");
        }
        else
        {
            (void)tb_fmt_buffer(message, capacity, "GitHub could not be asked: %s", said);
        }
    }
    else if (workflows && tb_github_scopes(&outcome, &scopes) && !tb_github_has_workflow(scopes) &&
             !tb_github_pushes_by_ssh())
    {
        (void)tb_fmt_buffer(message, capacity,
                            "gh may not push a workflow yet. Run `gh auth refresh --hostname "
                            "github.com --scopes workflow`.");
        ready = false;
    }
    tb_process_outcome_release(&outcome);
    return ready;
}

static bool tb_github_user(void *context, char *buffer, size_t capacity)
{
    tb_process_outcome outcome = TB_PROCESS_OUTCOME_INIT;
    bool known = false;

    (void)context;
    TB_ASSERT(buffer != NULL && capacity > 0);
    buffer[0] = '\0';
    if (tb_github_ask_user(&outcome))
    {
        /* The last line that says anything. */
        tb_text_splitter lines = tb_text_split(tb_github_output(&outcome), TB_TEXT("\n"));
        tb_text line = {0};
        tb_text last = {0};
        while (tb_text_split_next(&lines, &line))
        {
            line = tb_text_trim(line, TB_TEXT(" \t\r"));
            last = line.length > 0 ? line : last;
        }
        known = last.length > 0 && last.length < capacity;
        if (known)
        {
            (void)tb_fmt_buffer(buffer, capacity, "%.*s", (int)last.length, last.bytes);
        }
    }
    tb_process_outcome_release(&outcome);
    return known;
}

/* A description cut to what GitHub takes, which refuses a repository with a longer one. */
static void tb_github_description(const char *text, char *buffer, size_t capacity)
{
    size_t length = tb_str_length(text);
    size_t limit = 0;

    if (tb_utf8_offset(text, length, TB_GITHUB_DESCRIPTION_LIMIT, &limit) && limit < length)
    {
        length = limit;
    }
    (void)tb_fmt_buffer(buffer, capacity, "%.*s", (int)length, text);
}

static bool tb_github_create(void *context, const tb_forge_repository *repository, char *url,
                             size_t url_capacity, char *message, size_t capacity)
{
    const char *arguments[12] = {"repo", "create",   NULL,     NULL,    "--source",
                                 ".",    "--remote", "origin", "--push"};
    size_t count = 9;
    tb_process_outcome outcome = TB_PROCESS_OUTCOME_INIT;
    char said[TB_FORGE_MESSAGE_CAPACITY] = {0};
    char description[TB_GITHUB_DESCRIPTION_LIMIT * TB_UTF8_MAX_BYTES + 1] = {0};

    (void)context;
    TB_ASSERT(repository != NULL && repository->directory != NULL && repository->path != NULL);
    TB_ASSERT(url != NULL && url_capacity > 0 && message != NULL && capacity > 0);
    url[0] = '\0';
    message[0] = '\0';
    arguments[2] = repository->path;
    arguments[3] = repository->is_public ? "--public" : "--private";
    if (repository->description != NULL)
    {
        tb_github_description(repository->description, description, sizeof(description));
        arguments[count] = "--description";
        arguments[count + 1] = description;
        count += 2;
    }
    const bool created =
        tb_github_run(repository->directory, arguments, count, TB_GITHUB_PUSH_TIMEOUT, &outcome);
    /* gh says where the repository is as soon as it is made, before it pushes. */
    if (!tb_project_command_first_line(&outcome, url, url_capacity) ||
        !tb_str_starts_with(url, "https://"))
    {
        url[0] = '\0';
    }
    if (!created)
    {
        tb_github_reason(&outcome, said, sizeof(said));
        (void)tb_fmt_buffer(message, capacity, "gh repo create failed: %s", said);
    }
    tb_process_outcome_release(&outcome);
    return created;
}

static void tb_github_command(void *context, const tb_forge_repository *repository, char *buffer,
                              size_t capacity)
{
    (void)context;
    TB_ASSERT(repository != NULL && repository->path != NULL && buffer != NULL);
    (void)tb_fmt_buffer(buffer, capacity, "gh repo create %s %s --source . --push",
                        repository->path, repository->is_public ? "--public" : "--private");
}

static bool tb_github_release(void *context, const tb_forge_release *release, char *url,
                              size_t url_capacity, char *message, size_t capacity)
{
    /* All but the files: gh makes a draft, gives it the files, and then publishes it. */
    const char *const begins[] = {"release", "create",       release->tag,
                                  "--title", release->title, "--verify-tag"};
    const size_t begin_count = sizeof(begins) / sizeof(begins[0]);
    tb_process_outcome outcome = TB_PROCESS_OUTCOME_INIT;
    char said[TB_FORGE_MESSAGE_CAPACITY] = {0};
    size_t count = 0;

    (void)context;
    TB_ASSERT(release->directory != NULL && release->tag != NULL && release->title != NULL);
    TB_ASSERT(url != NULL && url_capacity > 0 && message != NULL && capacity > 0);
    url[0] = '\0';
    message[0] = '\0';
    /* Three more at most: the notes and their file, and that it is a prerelease. */
    const char **const arguments =
        (const char **)tb_calloc(begin_count + 3 + release->file_count, sizeof(*arguments));
    for (size_t index = 0; index < begin_count; index++)
    {
        arguments[count++] = begins[index];
    }
    if (release->notes_file != NULL)
    {
        arguments[count++] = "--notes-file";
        arguments[count++] = release->notes_file;
    }
    else
    {
        arguments[count++] = "--generate-notes";
    }
    if (release->is_prerelease)
    {
        arguments[count++] = "--prerelease";
    }
    for (size_t index = 0; index < release->file_count; index++)
    {
        arguments[count++] = release->files[index];
    }
    const bool made =
        tb_github_run(release->directory, arguments, count, TB_GITHUB_PUSH_TIMEOUT, &outcome);
    if (made)
    {
        (void)tb_project_command_first_line(&outcome, url, url_capacity);
    }
    else if (outcome.status == TB_PROCESS_NOT_FOUND)
    {
        (void)tb_fmt_buffer(message, capacity,
                            "gh, GitHub's command line, was not found. Install it from "
                            "https://cli.github.com.");
    }
    else
    {
        tb_github_reason(&outcome, said, sizeof(said));
        (void)tb_fmt_buffer(message, capacity, "gh release create failed: %s", said);
    }
    tb_process_outcome_release(&outcome);
    tb_free(arguments);
    return made;
}

static const tb_forge tb_github = {.name = "github",
                                   .label = "GitHub",
                                   .host = TB_GITHUB_HOST,
                                   .version = 2,
                                   .ready = tb_github_ready,
                                   .user = tb_github_user,
                                   .create = tb_github_create,
                                   .command = tb_github_command,
                                   .release = tb_github_release};

const tb_forge *tb_forge_github(void)
{
    return &tb_github;
}
