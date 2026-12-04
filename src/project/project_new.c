/* A new project: its values with their defaults and rules, where it goes,
 * and its files, written beside the destination and moved into place. The
 * rules' messages are the ones docs/badger-new.md shows a user. */
#include "badger/project_new.h"

#include "badger/assert.h"
#include "badger/data.h"
#include "badger/file.h"
#include "badger/fmt.h"
#include "badger/fs.h"
#include "badger/license.h"
#include "badger/memory.h"
#include "badger/naming.h"
#include "badger/path.h"
#include "badger/project.h"
#include "badger/semver.h"
#include "badger/str.h"
#include "badger/stream.h"

/* Bytes enough for a path the plan makes. */
#define TB_PROJECT_PATH_CAPACITY 4096

/* Bytes enough for a value the plan derives. */
#define TB_PROJECT_VALUE_CAPACITY 1024

/* The defaults that depend on nothing. */
#define TB_PROJECT_DEFAULT_NAME "My Tool"
#define TB_PROJECT_DEFAULT_TYPE "tool"
#define TB_PROJECT_DEFAULT_VERSION "0.1.0"
#define TB_PROJECT_DEFAULT_DESCRIPTION "A command-line tool made with badger."
#define TB_PROJECT_DEFAULT_PUBLISHER "Unknown Publisher"
#define TB_PROJECT_DEFAULT_LICENSE "MIT"
#define TB_PROJECT_UNKNOWN_HANDLE "unknown"

/* The features a tool is given: a console, and nothing else. */
#define TB_PROJECT_TOOL_FEATURE "console"

struct tb_project_plan
{
    char *working_directory;
    const tb_vcs_registry *vcs;
    int year;
    char *given[TB_PROJECT_FIELD_COUNT];
    char *current[TB_PROJECT_FIELD_COUNT];
    /* What the version-control systems know of the user, asked once. */
    bool asked_user;
    char user_name[TB_PROJECT_VALUE_CAPACITY];
    char user_handle[TB_PROJECT_VALUE_CAPACITY];
    /* Whether --no-scaffold left the examples out. */
    bool no_examples;
    /* The text tb_project_plan_file_text() last made. */
    char *file_text;
};

static const struct
{
    const char *flag;
    const char *label;
} tb_project_fields[TB_PROJECT_FIELD_COUNT] = {
    {"--name", "Name"},           {"--type", "Type"},
    {"--version", "Version"},     {"--description", "Description"},
    {"--publisher", "Publisher"}, {"--license", "License"},
    {"--binary", "Binary"},       {"--copyright", "Copyright"},
    {"--id", "Identifier"},       {"--module", "Module path"},
    {"--directory", "Directory"}, {"--vcs", "Version control"},
};

const char *tb_project_field_flag(tb_project_field field)
{
    TB_ASSERT(field < TB_PROJECT_FIELD_COUNT);
    return tb_project_fields[field].flag;
}

const char *tb_project_field_label(tb_project_field field)
{
    TB_ASSERT(field < TB_PROJECT_FIELD_COUNT);
    return tb_project_fields[field].label;
}

bool tb_project_field_asked(tb_project_field field)
{
    TB_ASSERT(field < TB_PROJECT_FIELD_COUNT);
    return field <= TB_PROJECT_FIELD_LICENSE;
}

const char *tb_project_type_summary(const char *type)
{
    if (tb_str_equal(type, "tool"))
    {
        return "a command-line program";
    }
    return "a project type to come";
}

/* -------------------------------------------------------------------------
 * The plan.
 * ------------------------------------------------------------------------- */

tb_project_plan *tb_project_plan_create(const tb_project_plan_options *options)
{
    tb_project_plan *const plan = tb_calloc(1, sizeof(*plan));

    TB_ASSERT(options != NULL && options->working_directory != NULL && options->vcs != NULL);
    plan->working_directory = tb_str_dup(NULL, options->working_directory);
    plan->vcs = options->vcs;
    plan->year = options->year;
    return plan;
}

void tb_project_plan_destroy(tb_project_plan *plan)
{
    if (plan == NULL)
    {
        return;
    }
    for (size_t index = 0; index < TB_PROJECT_FIELD_COUNT; index++)
    {
        tb_str_free(NULL, plan->given[index]);
        tb_str_free(NULL, plan->current[index]);
    }
    tb_str_free(NULL, plan->working_directory);
    tb_str_free(NULL, plan->file_text);
    tb_free(plan);
}

bool tb_project_plan_given(const tb_project_plan *plan, tb_project_field field)
{
    TB_ASSERT(plan != NULL);
    return field < TB_PROJECT_FIELD_COUNT && plan->given[field] != NULL;
}

/* Asks the version-control systems, in order, for the user's name and
 * handle, once. */
static void tb_project_ask_user(tb_project_plan *plan)
{
    if (plan->asked_user)
    {
        return;
    }
    plan->asked_user = true;
    for (size_t index = 0; index < tb_vcs_count(plan->vcs); index++)
    {
        const tb_vcs_backend *const backend = tb_vcs_at(plan->vcs, index);
        if (plan->user_name[0] == '\0' && backend->user_name != NULL &&
            !backend->user_name(backend->context, plan->user_name, sizeof(plan->user_name)))
        {
            plan->user_name[0] = '\0';
        }
        if (plan->user_handle[0] == '\0' && backend->user_handle != NULL &&
            !backend->user_handle(backend->context, plan->user_handle, sizeof(plan->user_handle)))
        {
            plan->user_handle[0] = '\0';
        }
    }
}

/* Keeps `text` as a field's current value, and returns it. The same value
 * keeps its storage, so that a value read twice in one expression stays
 * valid while nothing it is derived from changes. */
static const char *tb_project_keep(tb_project_plan *plan, tb_project_field field, const char *text)
{
    if (plan->current[field] != NULL && tb_str_equal(plan->current[field], text))
    {
        return plan->current[field];
    }
    char *const copy = tb_str_dup(NULL, text);
    tb_str_free(NULL, plan->current[field]);
    plan->current[field] = copy;
    return copy;
}

/* The last component of a path, as written. */
static void tb_project_last_component(const char *path, char *buffer, size_t capacity)
{
    tb_path_parts parts = {0};
    const tb_path_view view = {path, tb_str_length(path)};

    buffer[0] = '\0';
    if (tb_path_parse(tb_fs_native_style(), view, &parts) == TB_PATH_OK)
    {
        (void)tb_fmt_buffer(buffer, capacity, "%.*s", (int)parts.name.length, parts.name.data);
    }
}

/* The destination as an absolute, normal path. */
static bool tb_project_destination(tb_project_plan *plan, char *buffer, size_t capacity)
{
    const char *const directory = tb_project_plan_get(plan, TB_PROJECT_FIELD_DIRECTORY);
    const tb_path_view base = {plan->working_directory, tb_str_length(plan->working_directory)};
    const tb_path_view relative = {directory, tb_str_length(directory)};
    tb_path_parts parts = {0};
    char joined[TB_PROJECT_PATH_CAPACITY] = {0};
    size_t needed = 0;

    if (tb_path_parse(tb_fs_native_style(), relative, &parts) != TB_PATH_OK)
    {
        return false;
    }
    if (parts.absolute)
    {
        return tb_path_normalize(tb_fs_native_style(), relative, buffer, capacity, &needed) ==
               TB_PATH_OK;
    }
    if (tb_path_join(tb_fs_native_style(), base, relative, joined, sizeof(joined), &needed) !=
        TB_PATH_OK)
    {
        return false;
    }
    return tb_path_normalize(tb_fs_native_style(), (tb_path_view){joined, tb_str_length(joined)},
                             buffer, capacity, &needed) == TB_PATH_OK;
}

/* The default name: the directory's, when one is given, or "My Tool". */
static const char *tb_project_default_name(tb_project_plan *plan)
{
    char destination[TB_PROJECT_PATH_CAPACITY] = {0};
    char last[TB_PROJECT_VALUE_CAPACITY] = {0};
    char display[TB_PROJECT_VALUE_CAPACITY] = {0};

    if (plan->given[TB_PROJECT_FIELD_DIRECTORY] == NULL ||
        !tb_project_destination(plan, destination, sizeof(destination)))
    {
        return tb_project_keep(plan, TB_PROJECT_FIELD_NAME, TB_PROJECT_DEFAULT_NAME);
    }
    tb_project_last_component(destination, last, sizeof(last));
    if (!tb_name_display_from_directory(last, display, sizeof(display)))
    {
        return tb_project_keep(plan, TB_PROJECT_FIELD_NAME, TB_PROJECT_DEFAULT_NAME);
    }
    return tb_project_keep(plan, TB_PROJECT_FIELD_NAME, display);
}

/* The handle for an identifier and a module path. */
static void tb_project_handle(tb_project_plan *plan, char *buffer, size_t capacity)
{
    tb_project_ask_user(plan);
    if (plan->user_handle[0] != '\0' &&
        tb_name_handle_from(plan->user_handle, buffer, capacity) == TB_NAME_OK)
    {
        return;
    }
    if (tb_name_handle_from(tb_project_plan_get(plan, TB_PROJECT_FIELD_PUBLISHER), buffer,
                            capacity) != TB_NAME_OK)
    {
        (void)tb_fmt_buffer(buffer, capacity, "%s", TB_PROJECT_UNKNOWN_HANDLE);
    }
}

static const char *tb_project_default_vcs(tb_project_plan *plan);

static const char *tb_project_default(tb_project_plan *plan, tb_project_field field)
{
    char value[TB_PROJECT_VALUE_CAPACITY] = {0};
    char handle[TB_PROJECT_VALUE_CAPACITY] = {0};

    switch (field)
    {
    case TB_PROJECT_FIELD_NAME:
        return tb_project_default_name(plan);
    case TB_PROJECT_FIELD_TYPE:
        return tb_project_keep(plan, field, TB_PROJECT_DEFAULT_TYPE);
    case TB_PROJECT_FIELD_VERSION:
        return tb_project_keep(plan, field, TB_PROJECT_DEFAULT_VERSION);
    case TB_PROJECT_FIELD_DESCRIPTION:
        return tb_project_keep(plan, field, TB_PROJECT_DEFAULT_DESCRIPTION);
    case TB_PROJECT_FIELD_PUBLISHER:
        tb_project_ask_user(plan);
        return tb_project_keep(plan, field,
                               plan->user_name[0] != '\0' ? plan->user_name
                                                          : TB_PROJECT_DEFAULT_PUBLISHER);
    case TB_PROJECT_FIELD_LICENSE:
        return tb_project_keep(plan, field, TB_PROJECT_DEFAULT_LICENSE);
    case TB_PROJECT_FIELD_BINARY:
        /* Written whatever its rules say; tb_project_plan_check() says it. */
        (void)tb_name_binary_from(tb_project_plan_get(plan, TB_PROJECT_FIELD_NAME), value,
                                  sizeof(value));
        return tb_project_keep(plan, field, value);
    case TB_PROJECT_FIELD_COPYRIGHT:
        (void)tb_fmt_buffer(value, sizeof(value), "Copyright %d %s", plan->year,
                            tb_project_plan_get(plan, TB_PROJECT_FIELD_PUBLISHER));
        return tb_project_keep(plan, field, value);
    case TB_PROJECT_FIELD_ID:
        tb_project_handle(plan, handle, sizeof(handle));
        (void)tb_name_identifier(handle, tb_project_plan_get(plan, TB_PROJECT_FIELD_BINARY), value,
                                 sizeof(value));
        return tb_project_keep(plan, field, value);
    case TB_PROJECT_FIELD_MODULE:
        tb_project_handle(plan, handle, sizeof(handle));
        (void)tb_name_module(handle, tb_project_plan_get(plan, TB_PROJECT_FIELD_BINARY), value,
                             sizeof(value));
        return tb_project_keep(plan, field, value);
    case TB_PROJECT_FIELD_DIRECTORY:
        (void)tb_fmt_buffer(value, sizeof(value), "./%s",
                            tb_project_plan_get(plan, TB_PROJECT_FIELD_BINARY));
        return tb_project_keep(plan, field, value);
    case TB_PROJECT_FIELD_VCS:
        return tb_project_default_vcs(plan);
    case TB_PROJECT_FIELD_COUNT:
        break;
    }
    return "";
}

const char *tb_project_plan_get(tb_project_plan *plan, tb_project_field field)
{
    TB_ASSERT(plan != NULL && field < TB_PROJECT_FIELD_COUNT);
    if (plan->given[field] != NULL)
    {
        return plan->given[field];
    }
    return tb_project_default(plan, field);
}

/* -------------------------------------------------------------------------
 * The destination.
 * ------------------------------------------------------------------------- */

/* What a directory holds, for whether a project can be made in it. */
typedef struct tb_project_contents
{
    bool exists;
    bool is_directory;
    size_t entries;
    bool has_project;
    /* The backend whose own directory is the only entry, or NULL. */
    const tb_vcs_backend *repository;
} tb_project_contents;

static tb_project_contents tb_project_look(tb_project_plan *plan, const char *path)
{
    tb_project_contents contents = {0};
    tb_fs_info info = {0};
    tb_directory directory = {0};
    char name[TB_PROJECT_PATH_CAPACITY] = {0};
    char only[TB_PROJECT_PATH_CAPACITY] = {0};
    size_t required = 0;
    const tb_path_view view = {path, tb_str_length(path)};

    if (tb_fs_query(view, &info) != TB_FS_OK)
    {
        return contents;
    }
    contents.exists = true;
    contents.is_directory = info.kind == TB_FS_DIRECTORY;
    if (!contents.is_directory || tb_directory_open(view, &directory) != TB_FS_OK)
    {
        return contents;
    }
    while (tb_directory_next(&directory, name, sizeof(name), &required) != TB_FS_END)
    {
        contents.entries++;
        contents.has_project = contents.has_project || tb_str_equal(name, TB_PROJECT_FILE_NAME);
        (void)tb_fmt_buffer(only, sizeof(only), "%s", name);
    }
    (void)tb_directory_close(&directory);
    for (size_t index = 0; contents.entries == 1 && index < tb_vcs_count(plan->vcs); index++)
    {
        const tb_vcs_backend *const backend = tb_vcs_at(plan->vcs, index);
        if (backend->metadata_directory != NULL && tb_str_equal(only, backend->metadata_directory))
        {
            contents.repository = backend;
        }
    }
    return contents;
}

bool tb_project_plan_check_destination(tb_project_plan *plan, char *message, size_t capacity)
{
    char destination[TB_PROJECT_PATH_CAPACITY] = {0};
    char directory[TB_PROJECT_PATH_CAPACITY] = {0};

    TB_ASSERT(plan != NULL && message != NULL);
    /* A copy: finding the destination reads the field again, which
     * replaces the value it returned. */
    (void)tb_fmt_buffer(directory, sizeof(directory), "%s",
                        tb_project_plan_get(plan, TB_PROJECT_FIELD_DIRECTORY));
    if (!tb_project_destination(plan, destination, sizeof(destination)))
    {
        (void)tb_fmt_buffer(message, capacity, "\"%s\" is not a path.", directory);
        return false;
    }
    const tb_project_contents contents = tb_project_look(plan, destination);
    if (!contents.exists)
    {
        return true;
    }
    if (!contents.is_directory)
    {
        (void)tb_fmt_buffer(message, capacity,
                            "%s already exists and is not a directory.\n"
                            "  Choose another place with --directory, or another name with "
                            "--name.",
                            directory);
        return false;
    }
    if (contents.has_project)
    {
        const bool here = tb_str_equal(directory, ".") || tb_str_equal(directory, "./");
        (void)tb_fmt_buffer(message, capacity, "%s is already a badger project (%s).",
                            here ? "this directory" : directory, TB_PROJECT_FILE_NAME);
        return false;
    }
    if (contents.entries == 0 || contents.repository != NULL)
    {
        return true;
    }
    (void)tb_fmt_buffer(message, capacity,
                        "%s already exists and is not empty.\n"
                        "  Choose another place with --directory, or another name with --name.",
                        directory);
    return false;
}

bool tb_project_plan_reuses_repository(tb_project_plan *plan)
{
    char destination[TB_PROJECT_PATH_CAPACITY] = {0};

    TB_ASSERT(plan != NULL);
    if (!tb_project_destination(plan, destination, sizeof(destination)))
    {
        return false;
    }
    return tb_project_look(plan, destination).repository != NULL;
}

/* The nearest directory that exists at or above `path`, into `buffer`. */
static bool tb_project_existing_ancestor(const char *path, char *buffer, size_t capacity)
{
    tb_fs_info info = {0};
    size_t needed = 0;

    (void)tb_fmt_buffer(buffer, capacity, "%s", path);
    for (;;)
    {
        if (tb_fs_query((tb_path_view){buffer, tb_str_length(buffer)}, &info) == TB_FS_OK)
        {
            return info.kind == TB_FS_DIRECTORY;
        }
        char parent[TB_PROJECT_PATH_CAPACITY] = {0};
        if (tb_path_parent(tb_fs_native_style(), (tb_path_view){buffer, tb_str_length(buffer)},
                           parent, sizeof(parent), &needed) != TB_PATH_OK ||
            tb_str_equal(parent, buffer) || parent[0] == '\0')
        {
            return false;
        }
        (void)tb_fmt_buffer(buffer, capacity, "%s", parent);
    }
}

/* What the default version control does about a repository, and why. */
static tb_project_repository tb_project_default_repository(tb_project_plan *plan)
{
    const tb_vcs_backend *const git = tb_vcs_find(plan->vcs, "git");
    char destination[TB_PROJECT_PATH_CAPACITY] = {0};
    char existing[TB_PROJECT_PATH_CAPACITY] = {0};

    if (git == NULL || !git->available(git->context))
    {
        return TB_PROJECT_REPOSITORY_UNAVAILABLE;
    }
    if (!tb_project_destination(plan, destination, sizeof(destination)))
    {
        /* Not a path: writing refuses it, and makes nothing. */
        return TB_PROJECT_REPOSITORY_NONE;
    }
    if (tb_project_look(plan, destination).repository == git)
    {
        return TB_PROJECT_REPOSITORY_REUSED;
    }
    /* Inside a repository already, as Cargo does, the project makes none. */
    if (tb_project_existing_ancestor(destination, existing, sizeof(existing)) &&
        git->inside_repository(git->context, existing))
    {
        return TB_PROJECT_REPOSITORY_INSIDE;
    }
    return TB_PROJECT_REPOSITORY_MADE;
}

static const char *tb_project_default_vcs(tb_project_plan *plan)
{
    const tb_project_repository repository = tb_project_default_repository(plan);
    const bool git =
        repository == TB_PROJECT_REPOSITORY_MADE || repository == TB_PROJECT_REPOSITORY_REUSED;
    return tb_project_keep(plan, TB_PROJECT_FIELD_VCS, git ? "git" : "none");
}

bool tb_project_plan_makes_repository(tb_project_plan *plan)
{
    TB_ASSERT(plan != NULL);
    return !tb_str_equal(tb_project_plan_get(plan, TB_PROJECT_FIELD_VCS), "none") &&
           !tb_project_plan_reuses_repository(plan);
}

tb_project_repository tb_project_plan_repository(tb_project_plan *plan, char *message,
                                                 size_t capacity)
{
    TB_ASSERT(plan != NULL && message != NULL && capacity > 0);
    message[0] = '\0';
    if (tb_project_plan_given(plan, TB_PROJECT_FIELD_VCS))
    {
        if (tb_project_plan_makes_repository(plan))
        {
            return TB_PROJECT_REPOSITORY_MADE;
        }
        if (tb_project_plan_reuses_repository(plan))
        {
            return TB_PROJECT_REPOSITORY_REUSED;
        }
        return TB_PROJECT_REPOSITORY_NONE;
    }
    const tb_project_repository repository = tb_project_default_repository(plan);
    if (repository == TB_PROJECT_REPOSITORY_UNAVAILABLE)
    {
        const tb_vcs_backend *const git = tb_vcs_find(plan->vcs, "git");
        const char *const hint = git != NULL && git->install_hint != NULL ? git->install_hint : "";
        (void)tb_fmt_buffer(message, capacity,
                            "git was not found, so the project has no repository. Once git is "
                            "installed, run `git init` in the project. %s",
                            hint);
    }
    else if (repository == TB_PROJECT_REPOSITORY_INSIDE)
    {
        (void)tb_fmt_buffer(message, capacity,
                            "No git repository is made: the project is inside one already.");
    }
    return repository;
}

/* -------------------------------------------------------------------------
 * The rules.
 * ------------------------------------------------------------------------- */

/* Whether text is one line: no control characters. */
static bool tb_project_one_line(const char *text)
{
    for (size_t index = 0; text[index] != '\0'; index++)
    {
        if ((unsigned char)text[index] < 0x20u || text[index] == 0x7F)
        {
            return false;
        }
    }
    return true;
}

static bool tb_project_check_text(const char *what, const char *value, char *message,
                                  size_t capacity)
{
    if (value[0] == '\0')
    {
        (void)tb_fmt_buffer(message, capacity, "A %s can't be empty.", what);
        return false;
    }
    if (!tb_project_one_line(value))
    {
        (void)tb_fmt_buffer(message, capacity, "A %s must be one line.", what);
        return false;
    }
    return true;
}

/* What a binary derived from `name` breaks, said of the name. */
static bool tb_project_check_name(const char *name, bool binary_given, char *message,
                                  size_t capacity)
{
    char binary[TB_NAME_CAPACITY] = {0};
    char suggestion[TB_NAME_CAPACITY] = {0};

    if (!tb_project_check_text("name", name, message, capacity))
    {
        return false;
    }
    if (binary_given)
    {
        return true;
    }
    const tb_name_result result = tb_name_binary_from(name, binary, sizeof(binary));
    const bool suggested = tb_name_suggest(name, suggestion, sizeof(suggestion));
    switch (result)
    {
    case TB_NAME_OK:
        return true;
    case TB_NAME_NOT_LETTER_FIRST:
        (void)tb_fmt_buffer(message, capacity, "A name must start with a letter.%s%s%s",
                            suggested ? " Try \"" : "", suggested ? suggestion : "",
                            suggested ? "\"." : "");
        return false;
    case TB_NAME_RESERVED_BY_WINDOWS:
    case TB_NAME_RESERVED_BY_BADGER:
        (void)tb_fmt_buffer(
            message, capacity, "\"%s\" is reserved by %s and can't be a program's name.%s%s%s",
            name, result == TB_NAME_RESERVED_BY_WINDOWS ? "Windows" : "badger",
            suggested ? " Try \"" : "", suggested ? suggestion : "", suggested ? "\"." : "");
        return false;
    case TB_NAME_EMPTY:
    case TB_NAME_INVALID_CHARACTER:
    case TB_NAME_HYPHEN_AT_END:
    case TB_NAME_DOUBLE_HYPHEN:
    case TB_NAME_TOO_LONG:
    case TB_NAME_NOT_REVERSE_DNS:
    case TB_NAME_NOT_FETCHABLE:
    case TB_NAME_BAD_ELEMENT:
    case TB_NAME_NOT_LOWERCASE:
    case TB_NAME_NO_ROOM:
        break;
    }
    (void)tb_fmt_buffer(message, capacity,
                        "A name needs a letter that can be part of a program's name.");
    return false;
}

/* A version near one refused: "1.0" gives "1.0.0"; "v1.2.3" gives "1.2.3". */
static void tb_project_version_example(const char *value, char *buffer, size_t capacity)
{
    const char *const text = value[0] == 'v' || value[0] == 'V' ? value + 1 : value;
    const char *const endings[] = {"", ".0", ".0.0"};

    for (size_t index = 0; index < sizeof(endings) / sizeof(endings[0]); index++)
    {
        (void)tb_fmt_buffer(buffer, capacity, "%s%s", text, endings[index]);
        if (tb_semver_is_valid(buffer))
        {
            return;
        }
    }
    (void)tb_fmt_buffer(buffer, capacity, "%s", TB_PROJECT_DEFAULT_VERSION);
}

static bool tb_project_check_version(const char *value, char *message, size_t capacity)
{
    char example[TB_PROJECT_VALUE_CAPACITY] = {0};

    if (tb_semver_is_valid(value))
    {
        return true;
    }
    tb_project_version_example(value, example, sizeof(example));
    (void)tb_fmt_buffer(message, capacity,
                        "\"%s\" is not a semantic version. Use MAJOR.MINOR.PATCH, such as %s.",
                        value, example);
    return false;
}

static bool tb_project_check_license(const char *value, char *message, size_t capacity)
{
    const char *suggestions[TB_LICENSE_SUGGESTION_LIMIT] = {NULL};
    char guess[TB_PROJECT_VALUE_CAPACITY] = {0};

    const tb_license_result result = tb_license_check(value);
    if (result == TB_LICENSE_OK)
    {
        return true;
    }
    if (result == TB_LICENSE_EXPRESSION)
    {
        (void)tb_fmt_buffer(message, capacity,
                            "\"%s\" is not an SPDX license expression: join identifiers with "
                            "OR or AND.",
                            value);
        return false;
    }
    const size_t count = tb_license_suggest(value, suggestions, TB_LICENSE_SUGGESTION_LIMIT);
    if (count == 0)
    {
        (void)tb_fmt_buffer(guess, sizeof(guess), " Use one such as MIT or Apache-2.0.");
    }
    else if (count == 1)
    {
        (void)tb_fmt_buffer(guess, sizeof(guess), " Did you mean %s?", suggestions[0]);
    }
    else
    {
        size_t length = tb_fmt_buffer(guess, sizeof(guess), " Did you mean ");
        for (size_t index = 0; index < count && length < sizeof(guess); index++)
        {
            const char *const joiner = index == 0 ? "" : index + 1 == count ? " or " : ", ";
            length += tb_fmt_buffer(guess + length, sizeof(guess) - length, "%s%s", joiner,
                                    suggestions[index]);
        }
        if (length < sizeof(guess))
        {
            (void)tb_fmt_buffer(guess + length, sizeof(guess) - length, "?");
        }
    }
    (void)tb_fmt_buffer(message, capacity,
                        "\"%s\" is not an SPDX license identifier.%s\n"
                        "  Use \"%s\" if the code is not open source.",
                        value, guess, TB_LICENSE_PROPRIETARY);
    return false;
}

static bool tb_project_check_vcs(tb_project_plan *plan, const char *value, char *message,
                                 size_t capacity)
{
    const tb_vcs_backend *const backend = tb_vcs_find(plan->vcs, value);

    if (backend == NULL)
    {
        (void)tb_fmt_buffer(message, capacity,
                            "\"%s\" is not a version-control system badger knows. Use git or "
                            "none.",
                            value);
        return false;
    }
    if (!backend->available(backend->context))
    {
        (void)tb_fmt_buffer(message, capacity, "%s was not found. %s", backend->name,
                            backend->install_hint != NULL ? backend->install_hint : "");
        return false;
    }
    return true;
}

/* A name rule's reason, said of a value: "it must start with a letter". */
static bool tb_project_check_named(const char *what, tb_name_result result, const char *value,
                                   char *message, size_t capacity)
{
    if (result == TB_NAME_OK)
    {
        return true;
    }
    (void)tb_fmt_buffer(message, capacity, "\"%s\" can't be %s: it %s.", value, what,
                        tb_name_result_name(result));
    return false;
}

static bool tb_project_check_value(tb_project_plan *plan, tb_project_field field, const char *value,
                                   char *message, size_t capacity)
{
    switch (field)
    {
    case TB_PROJECT_FIELD_NAME:
        return tb_project_check_name(value, plan->given[TB_PROJECT_FIELD_BINARY] != NULL, message,
                                     capacity);
    case TB_PROJECT_FIELD_TYPE:
        if (tb_str_equal(value, "tool"))
        {
            return true;
        }
        (void)tb_fmt_buffer(message, capacity,
                            "\"%s\" is not a type badger can make yet. Use tool.", value);
        return false;
    case TB_PROJECT_FIELD_VERSION:
        return tb_project_check_version(value, message, capacity);
    case TB_PROJECT_FIELD_DESCRIPTION:
        return tb_project_check_text("description", value, message, capacity);
    case TB_PROJECT_FIELD_PUBLISHER:
        return tb_project_check_text("publisher", value, message, capacity);
    case TB_PROJECT_FIELD_LICENSE:
        return tb_project_check_license(value, message, capacity);
    case TB_PROJECT_FIELD_BINARY:
        return tb_project_check_named("a program's name", tb_name_check_binary(value), value,
                                      message, capacity);
    case TB_PROJECT_FIELD_COPYRIGHT:
        return tb_project_check_text("copyright line", value, message, capacity);
    case TB_PROJECT_FIELD_ID:
        return tb_project_check_named("an identifier", tb_name_check_identifier(value), value,
                                      message, capacity);
    case TB_PROJECT_FIELD_MODULE:
        return tb_project_check_named("a module path", tb_name_check_module(value), value, message,
                                      capacity);
    case TB_PROJECT_FIELD_DIRECTORY:
        return tb_project_check_text("directory", value, message, capacity);
    case TB_PROJECT_FIELD_VCS:
        return tb_project_check_vcs(plan, value, message, capacity);
    case TB_PROJECT_FIELD_COUNT:
        break;
    }
    return false;
}

bool tb_project_plan_set(tb_project_plan *plan, tb_project_field field, const char *value,
                         char *message, size_t capacity)
{
    TB_ASSERT(plan != NULL && field < TB_PROJECT_FIELD_COUNT && value != NULL);
    TB_ASSERT(message != NULL && capacity > 0);
    message[0] = '\0';
    if (!tb_project_check_value(plan, field, value, message, capacity))
    {
        return false;
    }
    tb_str_free(NULL, plan->given[field]);
    plan->given[field] = tb_str_dup(NULL, value);
    return true;
}

bool tb_project_plan_check(tb_project_plan *plan, tb_project_field field, char *message,
                           size_t capacity)
{
    TB_ASSERT(plan != NULL && field < TB_PROJECT_FIELD_COUNT && message != NULL);
    message[0] = '\0';
    /* A copy: checking may derive other fields, which replaces this one's. */
    char *const value = tb_str_dup(NULL, tb_project_plan_get(plan, field));
    const bool kept = tb_project_check_value(plan, field, value, message, capacity);
    tb_str_free(NULL, value);
    return kept;
}

/* -------------------------------------------------------------------------
 * The files.
 * ------------------------------------------------------------------------- */

/* Makes a file's text, from malloc. */
typedef char *tb_project_text_function(tb_project_plan *plan);

/* What a template is given: the project's names and words, made safe for
 * where they go. Each is from malloc. */
typedef struct tb_project_words
{
    char *name;        /* For a comment: as the user gave it. */
    char *binary;      /* For a Ruby string. */
    char *description; /* For a Ruby string. */
    char *version;     /* For a Ruby string. */
    char namespace_constant[TB_NAME_CAPACITY];
} tb_project_words;

/* Text for a Ruby string in double quotes: backslashes, quotes and `#`
 * escaped, so that nothing in it is interpolated. */
static char *tb_project_ruby_string(const char *text)
{
    char *result = tb_str_dup(NULL, "");
    for (size_t index = 0; text[index] != '\0'; index++)
    {
        const char c = text[index];
        const char *const escape = c == '\\' ? "\\\\" : c == '"' ? "\\\"" : c == '#' ? "\\#" : NULL;
        char single[2] = {c, '\0'};
        char *const next = tb_str_cat(NULL, result, escape != NULL ? escape : single);
        tb_str_free(NULL, result);
        result = next;
    }
    return result;
}

static tb_project_words tb_project_words_make(tb_project_plan *plan)
{
    tb_project_words words = {0};
    words.name = tb_str_dup(NULL, tb_project_plan_get(plan, TB_PROJECT_FIELD_NAME));
    words.binary = tb_project_ruby_string(tb_project_plan_get(plan, TB_PROJECT_FIELD_BINARY));
    words.description =
        tb_project_ruby_string(tb_project_plan_get(plan, TB_PROJECT_FIELD_DESCRIPTION));
    words.version = tb_project_ruby_string(tb_project_plan_get(plan, TB_PROJECT_FIELD_VERSION));
    /* The binary was checked before anything is written, so this is too. */
    (void)tb_name_namespace(tb_project_plan_get(plan, TB_PROJECT_FIELD_BINARY),
                            words.namespace_constant, sizeof(words.namespace_constant));
    return words;
}

static void tb_project_words_release(tb_project_words *words)
{
    tb_str_free(NULL, words->name);
    tb_str_free(NULL, words->binary);
    tb_str_free(NULL, words->description);
    tb_str_free(NULL, words->version);
}

/* main.rb: the entry point. It creates the private command line, opens the
 * console log, and asks the greeter for the words, or greets by itself when
 * --no-scaffold left the greeter out. */
static char *tb_project_main_rb(tb_project_plan *plan)
{
    const bool examples = tb_project_plan_examples(plan);
    tb_project_words words = tb_project_words_make(plan);
    char spoken[TB_PROJECT_VALUE_CAPACITY] = {0};
    if (examples)
    {
        (void)tb_fmt_buffer(spoken, sizeof(spoken), "%s::Greeting.greet(name)",
                            words.namespace_constant);
    }
    else
    {
        (void)tb_fmt_buffer(spoken, sizeof(spoken), "\"Hello, #{name}!\"");
    }
    char *const text =
        tb_fmt_string(NULL,
                      "# %s: the entry point. It wires the command line, the console log and\n"
                      "# the greeter. It holds no rule of its own.\n"
                      "require(\"internal/cli/app\")\n"
                      "require(\"lib/console\")\n"
                      "%s"
                      "\n"
                      "def main(args)\n"
                      "  app = %s::Internal::Cli::App.new\n"
                      "  values = app.run(args)\n"
                      "  logger = %s::Console.logger(values[:verbose])\n"
                      "  name = values[:name]\n"
                      "  text = %s\n"
                      "  logger.info(text)\n"
                      "  if values[:verbose]\n"
                      "    logger.debug(\"greeted #{name}\")\n"
                      "  end\n"
                      "end\n",
                      words.name, examples ? "require(\"lib/greeting\")\n" : "",
                      words.namespace_constant, words.namespace_constant, spoken);
    tb_project_words_release(&words);
    return text;
}

/* internal/cli/app.rb: the command line, private to this project. It reads
 * arguments and returns them. It does not greet, and it does not log. */
static char *tb_project_app_rb(tb_project_plan *plan)
{
    tb_project_words words = tb_project_words_make(plan);
    char *const text = tb_fmt_string(
        NULL,
        "module %s\n"
        "  module Internal\n"
        "    module Cli\n"
        "      # The command line. Add an argument with program.argument, or an option\n"
        "      # with program.option. --verbose asks the console log for debug.\n"
        "      class App\n"
        "        def run(args)\n"
        "          program = Badger::Cli.program(\"%s\", version: \"%s\", description: \"%s\")\n"
        "          program.argument(:name, doc: \"Who to greet.\")\n"
        "          program.option(:verbose, :flag, short: \"v\", doc: \"Log at debug.\")\n"
        "          return program.parse(args)\n"
        "        end\n"
        "      end\n"
        "    end\n"
        "  end\n"
        "end\n",
        words.namespace_constant, words.binary, words.version, words.description);
    tb_project_words_release(&words);
    return text;
}

static char *tb_project_app_test_rb(tb_project_plan *plan)
{
    tb_project_words words = tb_project_words_make(plan);
    char *const text = tb_fmt_string(NULL,
                                     "module %s\n"
                                     "  module Internal\n"
                                     "    module Cli\n"
                                     "      class AppTest < Badger::Test\n"
                                     "        def test_without_a_name_it_says_how_to_use_it\n"
                                     "          result = run_main([])\n"
                                     "          assert_equal(2, result.exit_code)\n"
                                     "          assert_includes(result.stderr, \"usage: %s\")\n"
                                     "        end\n"
                                     "\n"
                                     "        def test_it_says_its_version\n"
                                     "          result = run_main([\"--version\"])\n"
                                     "          assert_equal(0, result.exit_code)\n"
                                     "          assert_includes(result.stdout, \"%s\")\n"
                                     "        end\n"
                                     "\n"
                                     "        def test_it_greets_a_name\n"
                                     "          result = run_main([\"Seattle\"])\n"
                                     "          assert_equal(0, result.exit_code)\n"
                                     "          assert_equal(\"\", result.stdout)\n"
                                     "        end\n"
                                     "\n"
                                     "        def test_it_logs_at_debug_when_asked\n"
                                     "          result = run_main([\"--verbose\", \"Seattle\"])\n"
                                     "          assert_equal(0, result.exit_code)\n"
                                     "          assert_equal(\"\", result.stdout)\n"
                                     "        end\n"
                                     "      end\n"
                                     "    end\n"
                                     "  end\n"
                                     "end\n",
                                     words.namespace_constant, words.binary, words.version);
    tb_project_words_release(&words);
    return text;
}

/* lib/console/configuration.rb: a caller's level, format and handler.
 * A nil field keeps the default. A shared library will take one from the
 * project that requires it. */
static char *tb_project_console_configuration_rb(tb_project_plan *plan)
{
    tb_project_words words = tb_project_words_make(plan);
    char *const text =
        tb_fmt_string(NULL,
                      "module %s\n"
                      "  module Console\n"
                      "    # A console log's level, format and handler. Leave a field nil and\n"
                      "    # the default is used. A shared library takes one from its caller.\n"
                      "    class Configuration\n"
                      "      def initialize(level: nil, format: nil, handler: nil)\n"
                      "        @level = level\n"
                      "        @format = format\n"
                      "        @handler = handler\n"
                      "      end\n"
                      "\n"
                      "      def level\n"
                      "        return @level\n"
                      "      end\n"
                      "\n"
                      "      def format\n"
                      "        return @format\n"
                      "      end\n"
                      "\n"
                      "      def handler\n"
                      "        return @handler\n"
                      "      end\n"
                      "    end\n"
                      "  end\n"
                      "end\n",
                      words.namespace_constant);
    tb_project_words_release(&words);
    return text;
}

/* lib/console.rb: the application's console log, on Badger::Log. */
static char *tb_project_console_rb(tb_project_plan *plan)
{
    tb_project_words words = tb_project_words_make(plan);
    char *const text =
        tb_fmt_string(NULL,
                      "require(\"lib/console/configuration\")\n"
                      "\n"
                      "module %s\n"
                      "  # The console log. Pass a Configuration to choose the level, the format\n"
                      "  # or the handler. With none, debug, info and warning go to standard\n"
                      "  # output, and error goes to standard error. Verbose lowers the level\n"
                      "  # to debug.\n"
                      "  module Console\n"
                      "    def self.logger(verbose, configuration: nil)\n"
                      "      level = :info\n"
                      "      format = \"[{level}] {message}\"\n"
                      "      handler = nil\n"
                      "      if verbose\n"
                      "        level = :debug\n"
                      "      end\n"
                      "      if configuration != nil\n"
                      "        if configuration.level != nil\n"
                      "          level = configuration.level\n"
                      "        end\n"
                      "        if configuration.format != nil\n"
                      "          format = configuration.format\n"
                      "        end\n"
                      "        if configuration.handler != nil\n"
                      "          handler = configuration.handler\n"
                      "        end\n"
                      "      end\n"
                      "      log = Badger::Log.get(\"%s\")\n"
                      "      log.propagate = false\n"
                      "      log.level = level\n"
                      "      if log.handler_count == 0\n"
                      "        if handler == nil\n"
                      "          handler = Badger::Log::Handler.console\n"
                      "        end\n"
                      "        handler.format = format\n"
                      "        log.add_handler(handler)\n"
                      "      end\n"
                      "      return log\n"
                      "    end\n"
                      "  end\n"
                      "end\n",
                      words.namespace_constant, words.binary);
    tb_project_words_release(&words);
    return text;
}

static char *tb_project_console_test_rb(tb_project_plan *plan)
{
    tb_project_words words = tb_project_words_make(plan);
    char *const text =
        tb_fmt_string(NULL,
                      "require(\"lib/console\")\n"
                      "\n"
                      "module %s\n"
                      "  class ConsoleTest < Badger::Test\n"
                      "    def test_verbose_logs_at_debug\n"
                      "      log = %s::Console.logger(true)\n"
                      "      assert_equal(:debug, log.level)\n"
                      "    end\n"
                      "\n"
                      "    def test_a_configuration_chooses_the_level\n"
                      "      configuration = %s::Console::Configuration.new(level: :warning)\n"
                      "      log = %s::Console.logger(true, configuration: configuration)\n"
                      "      assert_equal(:warning, log.level)\n"
                      "    end\n"
                      "  end\n"
                      "end\n",
                      words.namespace_constant, words.namespace_constant, words.namespace_constant,
                      words.namespace_constant);
    tb_project_words_release(&words);
    return text;
}

static char *tb_project_greeting_rb(tb_project_plan *plan)
{
    tb_project_words words = tb_project_words_make(plan);
    char *const text =
        tb_fmt_string(NULL,
                      "module %s\n"
                      "  # Greets a name. This is the tool's own work, and the part another\n"
                      "  # project can require. Delete it when the tool does something else.\n"
                      "  module Greeting\n"
                      "    # The greeting for name.\n"
                      "    def self.greet(name)\n"
                      "      return \"Hello, #{name}!\"\n"
                      "    end\n"
                      "  end\n"
                      "end\n",
                      words.namespace_constant);
    tb_project_words_release(&words);
    return text;
}

static char *tb_project_greeting_test_rb(tb_project_plan *plan)
{
    tb_project_words words = tb_project_words_make(plan);
    char *const text =
        tb_fmt_string(NULL,
                      "require(\"lib/greeting\")\n"
                      "\n"
                      "module %s\n"
                      "  class GreetingTest < Badger::Test\n"
                      "    def test_greets_a_name\n"
                      "      assert_equal(\"Hello, Seattle!\", %s::Greeting.greet(\"Seattle\"))\n"
                      "    end\n"
                      "  end\n"
                      "end\n",
                      words.namespace_constant, words.namespace_constant);
    tb_project_words_release(&words);
    return text;
}

static char *tb_project_ignore(tb_project_plan *plan)
{
    (void)plan;
    return tb_str_dup(NULL, "# badger's own, at the project's root: its working files, and the\n"
                            "# builds and packages it writes.\n"
                            "/.badger/\n"
                            "/out/\n"
                            "\n"
                            "# What operating systems leave in a folder.\n"
                            ".DS_Store\n"
                            "Thumbs.db\n"
                            "\n"
                            "# Editors' swap and backup files.\n"
                            "*.swp\n"
                            "*.swo\n"
                            "*~\n");
}

static char *tb_project_readme(tb_project_plan *plan)
{
    return tb_fmt_string(NULL,
                         "# %s\n"
                         "\n"
                         "%s\n"
                         "\n"
                         "A command-line tool made with badger.\n"
                         "\n"
                         "## Run it\n"
                         "\n"
                         "```\n"
                         "badger run --args Seattle\n"
                         "```\n"
                         "\n"
                         "## Test it\n"
                         "\n"
                         "```\n"
                         "badger test\n"
                         "```\n"
                         "\n"
                         "## Ship it\n"
                         "\n"
                         "```\n"
                         "badger build\n"
                         "```\n"
                         "\n"
                         "One native program that needs nothing installed, in `out/dist`, "
                         "with its archive. `--data archive` puts the data beside it, and "
                         "`--obfuscate` obfuscates it; `badger build --help` says more.\n"
                         "\n"
                         "## Where things are\n"
                         "\n"
                         "- `main.rb`: the one entry point, `main(args)`. It wires the command\n"
                         "  line, the console log and the greeter.\n"
                         "- `lib/`: the public code, which other projects may require.\n"
                         "  `lib/console.rb` is the console log. `lib/greeting.rb` is this\n"
                         "  tool's own work; delete it when the tool does something else.\n"
                         "- `internal/`: code only this project may require. `internal/cli/`\n"
                         "  is the command line.\n"
                         "- `data/`: files the tool reads with `Badger::Data.read`, by "
                         "their names under it; they ship with it.\n"
                         "- `*_test.rb`: tests, beside the code they test.\n"
                         "- `.badger/`: badger's own files, such as the package key; never "
                         "committed.\n"
                         "\n"
                         "%s. Licensed under %s.\n",
                         tb_project_plan_get(plan, TB_PROJECT_FIELD_NAME),
                         tb_project_plan_get(plan, TB_PROJECT_FIELD_DESCRIPTION),
                         tb_project_plan_get(plan, TB_PROJECT_FIELD_COPYRIGHT),
                         tb_project_plan_get(plan, TB_PROJECT_FIELD_LICENSE));
}

/* A file of the layout of decision 0011, and what makes it. The manifest,
 * first, is the data model's. */
typedef struct tb_project_file
{
    const char *name;
    bool example; /* Left out with --no-scaffold. */
    tb_project_text_function *make;
} tb_project_file;

static const tb_project_file tb_project_layout[] = {
    {TB_PROJECT_FILE_NAME, false, NULL},
    {"README.md", false, tb_project_readme},
    {NULL, false, tb_project_ignore}, /* The ignore file, named by the version control. */
    {"main.rb", false, tb_project_main_rb},
    {"internal/cli/app.rb", false, tb_project_app_rb},
    {"internal/cli/app_test.rb", false, tb_project_app_test_rb},
    {"lib/console.rb", false, tb_project_console_rb},
    {"lib/console/configuration.rb", false, tb_project_console_configuration_rb},
    {"lib/console_test.rb", false, tb_project_console_test_rb},
    {"lib/greeting.rb", true, tb_project_greeting_rb},
    {"lib/greeting_test.rb", true, tb_project_greeting_test_rb},
};

/* A layout file's name: its own, or the ignore file's. */
static const char *tb_project_file_name(tb_project_plan *plan, const tb_project_file *file)
{
    if (file->name != NULL)
    {
        return file->name;
    }
    const tb_vcs_backend *const backend =
        tb_vcs_find(plan->vcs, tb_project_plan_get(plan, TB_PROJECT_FIELD_VCS));
    return backend != NULL && backend->ignore_file != NULL ? backend->ignore_file : ".gitignore";
}

void tb_project_plan_set_examples(tb_project_plan *plan, bool examples)
{
    TB_ASSERT(plan != NULL);
    plan->no_examples = !examples;
}

bool tb_project_plan_examples(const tb_project_plan *plan)
{
    TB_ASSERT(plan != NULL);
    return !plan->no_examples;
}

size_t tb_project_plan_files(tb_project_plan *plan, const char **names, size_t capacity)
{
    size_t count = 0;

    TB_ASSERT(names != NULL || capacity == 0);
    for (size_t index = 0; index < sizeof(tb_project_layout) / sizeof(tb_project_layout[0]);
         index++)
    {
        const tb_project_file *const file = &tb_project_layout[index];
        if (file->example && !tb_project_plan_examples(plan))
        {
            continue;
        }
        if (count < capacity)
        {
            names[count] = tb_project_file_name(plan, file);
        }
        count++;
    }
    return count < capacity ? count : capacity;
}

const char *tb_project_plan_file_text(tb_project_plan *plan, const char *name)
{
    TB_ASSERT(plan != NULL && name != NULL);
    for (size_t index = 0; index < sizeof(tb_project_layout) / sizeof(tb_project_layout[0]);
         index++)
    {
        const tb_project_file *const file = &tb_project_layout[index];
        if (file->make == NULL || !tb_str_equal(tb_project_file_name(plan, file), name))
        {
            continue;
        }
        tb_str_free(NULL, plan->file_text);
        plan->file_text = file->make(plan);
        return plan->file_text;
    }
    return NULL;
}

/* Sets a string at a dotted path of the manifest. */
static void tb_project_set_string(tb_data_node *root, const char *path, const char *value)
{
    tb_data_node *const node = tb_data_find(root, path);
    TB_ASSERT(node != NULL);
    tb_data_set_string(node, value, tb_str_length(value));
}

/* The manifest, written in full by the data model. */
static bool tb_project_manifest(tb_project_plan *plan, char **text, size_t *length)
{
    tb_data_registry *const registry = tb_data_registry_create();
    tb_data_document *document = NULL;
    tb_stream stream = {0};
    bool written = false;

    if (tb_data_register_engine(registry) != TB_DATA_OK ||
        tb_data_document_create(registry, "badger-project", &document) != TB_DATA_OK)
    {
        /* coverage-off: the engine's own types always register */
        goto cleanup;
        /* coverage-on */
    }
    tb_data_node *const root = tb_data_root(document);
    tb_project_set_string(root, "type", tb_project_plan_get(plan, TB_PROJECT_FIELD_TYPE));
    tb_project_set_string(root, "name", tb_project_plan_get(plan, TB_PROJECT_FIELD_NAME));
    tb_project_set_string(root, "binary", tb_project_plan_get(plan, TB_PROJECT_FIELD_BINARY));
    tb_project_set_string(root, "project_version",
                          tb_project_plan_get(plan, TB_PROJECT_FIELD_VERSION));
    tb_project_set_string(root, "description",
                          tb_project_plan_get(plan, TB_PROJECT_FIELD_DESCRIPTION));
    tb_project_set_string(root, "publisher", tb_project_plan_get(plan, TB_PROJECT_FIELD_PUBLISHER));
    tb_project_set_string(root, "copyright", tb_project_plan_get(plan, TB_PROJECT_FIELD_COPYRIGHT));
    tb_project_set_string(root, "license", tb_project_plan_get(plan, TB_PROJECT_FIELD_LICENSE));
    tb_project_set_string(root, "id", tb_project_plan_get(plan, TB_PROJECT_FIELD_ID));
    tb_project_set_string(root, "module", tb_project_plan_get(plan, TB_PROJECT_FIELD_MODULE));
    tb_data_node *const features = tb_data_get(root, "features");
    TB_ASSERT(features != NULL);
    tb_data_set_array(features);
    tb_data_set_string(tb_data_append(features), TB_PROJECT_TOOL_FEATURE,
                       tb_str_length(TB_PROJECT_TOOL_FEATURE));
    /* A tool mounts no content. */
    tb_data_set_array(tb_data_find(root, "content.mounts"));
    if (tb_data_check_document(document, NULL, NULL) != TB_DATA_OK)
    {
        /* coverage-off: every value was checked by its rule before */
        goto cleanup;
        /* coverage-on */
    }
    tb_stream_open_buffer(NULL, &stream);
    if (tb_data_save(document, &stream) == TB_DATA_OK)
    {
        size_t size = 0;
        const unsigned char *const bytes = tb_stream_buffer_bytes(&stream, &size);
        /* The buffer holds the bytes alone, with no terminator after them. */
        *text = tb_fmt_string(NULL, "%.*s", (int)size, (const char *)bytes);
        *length = size;
        written = true;
    }
    (void)tb_stream_close(&stream);
cleanup:
    tb_data_document_destroy(document);
    tb_data_registry_destroy(registry);
    return written;
}

/* Writes `text` to `name` under `root`, making its directory. */
static bool tb_project_write_file(const char *root, const char *name, const char *text,
                                  size_t length)
{
    char path[TB_PROJECT_PATH_CAPACITY] = {0};
    char parent[TB_PROJECT_PATH_CAPACITY] = {0};
    size_t needed = 0;

    if (tb_path_join(tb_fs_native_style(), (tb_path_view){root, tb_str_length(root)},
                     (tb_path_view){name, tb_str_length(name)}, path, sizeof(path),
                     &needed) != TB_PATH_OK ||
        tb_path_parent(tb_fs_native_style(), (tb_path_view){path, tb_str_length(path)}, parent,
                       sizeof(parent), &needed) != TB_PATH_OK)
    {
        return false;
    }
    if (tb_fs_make_directories((tb_path_view){parent, tb_str_length(parent)}) != TB_FS_OK)
    {
        return false;
    }
    return tb_fs_write_file((tb_path_view){path, tb_str_length(path)}, text, length) == TB_FS_OK;
}

/* Removes a directory and everything in it. */
static void tb_project_remove_tree(const char *path)
{
    tb_directory directory = {0};
    char name[TB_PROJECT_PATH_CAPACITY] = {0};
    size_t required = 0;
    const tb_path_view view = {path, tb_str_length(path)};
    tb_fs_info info = {0};

    if (tb_fs_query(view, &info) != TB_FS_OK)
    {
        return;
    }
    if (info.kind == TB_FS_DIRECTORY && tb_directory_open(view, &directory) == TB_FS_OK)
    {
        tb_fs_result result = TB_FS_OK;
        while ((result = tb_directory_next(&directory, name, sizeof(name), &required)) != TB_FS_END)
        {
            char child[TB_PROJECT_PATH_CAPACITY] = {0};
            size_t needed = 0;
            if (result == TB_FS_OK &&
                tb_path_join(tb_fs_native_style(), view, (tb_path_view){name, tb_str_length(name)},
                             child, sizeof(child), &needed) == TB_PATH_OK)
            {
                tb_project_remove_tree(child);
            }
            if (result != TB_FS_OK && result != TB_FS_INVALID)
            {
                break;
            }
        }
        (void)tb_directory_close(&directory);
    }
    (void)tb_fs_remove(view);
}

/* Removes the backend's own directory from `root`, as a failed repository
 * may leave it half made. */
static void tb_project_remove_repository(const tb_vcs_backend *backend, const char *root)
{
    char metadata[TB_PROJECT_PATH_CAPACITY] = {0};
    size_t needed = 0;

    if (backend->metadata_directory == NULL)
    {
        return;
    }
    if (tb_path_join(
            tb_fs_native_style(), (tb_path_view){root, tb_str_length(root)},
            (tb_path_view){backend->metadata_directory, tb_str_length(backend->metadata_directory)},
            metadata, sizeof(metadata), &needed) == TB_PATH_OK)
    {
        tb_project_remove_tree(metadata);
    }
}

/* Writes every file of the plan under `root`. */
static bool tb_project_write_files(tb_project_plan *plan, const char *root)
{
    char *manifest = NULL;
    size_t manifest_length = 0;
    bool written = tb_project_manifest(plan, &manifest, &manifest_length) &&
                   tb_project_write_file(root, TB_PROJECT_FILE_NAME, manifest, manifest_length);

    tb_str_free(NULL, manifest);
    for (size_t index = 0;
         written && index < sizeof(tb_project_layout) / sizeof(tb_project_layout[0]); index++)
    {
        const tb_project_file *const file = &tb_project_layout[index];
        if (file->make == NULL || (file->example && !tb_project_plan_examples(plan)))
        {
            continue;
        }
        char *const text = file->make(plan);
        written = tb_project_write_file(root, tb_project_file_name(plan, file), text,
                                        tb_str_length(text));
        tb_str_free(NULL, text);
    }
    return written;
}

/* Moves everything in `from` into `to`, an existing directory. */
static bool tb_project_move_entries(const char *from, const char *to)
{
    tb_directory directory = {0};
    char name[TB_PROJECT_PATH_CAPACITY] = {0};
    size_t required = 0;
    bool moved = true;

    if (tb_directory_open((tb_path_view){from, tb_str_length(from)}, &directory) != TB_FS_OK)
    {
        return false;
    }
    while (moved && tb_directory_next(&directory, name, sizeof(name), &required) == TB_FS_OK)
    {
        char source[TB_PROJECT_PATH_CAPACITY] = {0};
        char target[TB_PROJECT_PATH_CAPACITY] = {0};
        size_t needed = 0;
        const tb_path_view leaf = {name, tb_str_length(name)};
        moved = tb_path_join(tb_fs_native_style(), (tb_path_view){from, tb_str_length(from)}, leaf,
                             source, sizeof(source), &needed) == TB_PATH_OK &&
                tb_path_join(tb_fs_native_style(), (tb_path_view){to, tb_str_length(to)}, leaf,
                             target, sizeof(target), &needed) == TB_PATH_OK &&
                tb_fs_rename((tb_path_view){source, tb_str_length(source)},
                             (tb_path_view){target, tb_str_length(target)}) == TB_FS_OK;
    }
    (void)tb_directory_close(&directory);
    return moved;
}

/* Every field and the destination, checked; the first failure's message. */
static bool tb_project_check_all(tb_project_plan *plan, char *message, size_t capacity)
{
    char reason[TB_PROJECT_MESSAGE_CAPACITY] = {0};

    for (size_t index = 0; index < TB_PROJECT_FIELD_COUNT; index++)
    {
        const tb_project_field field = (tb_project_field)index;
        if (!tb_project_plan_check(plan, field, reason, sizeof(reason)))
        {
            (void)tb_fmt_buffer(message, capacity, "%s %s", tb_project_field_flag(field), reason);
            return false;
        }
    }
    return true;
}

tb_project_write_result tb_project_plan_write(tb_project_plan *plan, char *message, size_t capacity)
{
    char destination[TB_PROJECT_PATH_CAPACITY] = {0};
    char parent[TB_PROJECT_PATH_CAPACITY] = {0};
    char temporary[TB_PROJECT_PATH_CAPACITY] = {0};
    size_t needed = 0;
    bool unversioned = false;
    tb_project_write_result result = TB_PROJECT_WRITE_FAILED;

    TB_ASSERT(plan != NULL && message != NULL && capacity > 0);
    message[0] = '\0';
    if (!tb_project_check_all(plan, message, capacity))
    {
        return TB_PROJECT_WRITE_INVALID;
    }
    if (!tb_project_plan_check_destination(plan, message, capacity))
    {
        return TB_PROJECT_WRITE_TAKEN;
    }
    const bool make_repository = tb_project_plan_makes_repository(plan);
    const tb_vcs_backend *const backend =
        tb_vcs_find(plan->vcs, tb_project_plan_get(plan, TB_PROJECT_FIELD_VCS));
    if (!tb_project_destination(plan, destination, sizeof(destination)) ||
        tb_path_parent(tb_fs_native_style(),
                       (tb_path_view){destination, tb_str_length(destination)}, parent,
                       sizeof(parent), &needed) != TB_PATH_OK)
    {
        (void)tb_fmt_buffer(message, capacity, "%s is not a path.",
                            tb_project_plan_get(plan, TB_PROJECT_FIELD_DIRECTORY));
        return TB_PROJECT_WRITE_INVALID;
    }
    const bool exists = tb_project_look(plan, destination).exists;
    if (tb_fs_make_directories((tb_path_view){parent, tb_str_length(parent)}) != TB_FS_OK ||
        tb_fs_temp_directory((tb_path_view){parent, tb_str_length(parent)}, temporary,
                             sizeof(temporary)) != TB_FS_OK)
    {
        (void)tb_fmt_buffer(message, capacity, "could not make a directory beside %s.",
                            tb_project_plan_get(plan, TB_PROJECT_FIELD_DIRECTORY));
        return TB_PROJECT_WRITE_FAILED;
    }
    if (!tb_project_write_files(plan, temporary))
    {
        (void)tb_fmt_buffer(message, capacity, "could not write the project's files.");
        goto cleanup;
    }
    if (make_repository && backend != NULL &&
        !backend->create_repository(backend->context, temporary, message, capacity))
    {
        /* The project stands without its repository, and keeps nothing a
         * failed one left behind. */
        tb_project_remove_repository(backend, temporary);
        unversioned = true;
    }
    const bool moved =
        exists ? tb_project_move_entries(temporary, destination)
               : tb_fs_rename((tb_path_view){temporary, tb_str_length(temporary)},
                              (tb_path_view){destination, tb_str_length(destination)}) == TB_FS_OK;
    if (!moved)
    {
        (void)tb_fmt_buffer(message, capacity, "could not move the project into %s.",
                            tb_project_plan_get(plan, TB_PROJECT_FIELD_DIRECTORY));
        goto cleanup;
    }
    result = unversioned ? TB_PROJECT_WRITE_UNVERSIONED : TB_PROJECT_WRITE_OK;
cleanup:
    tb_project_remove_tree(temporary);
    return result;
}
