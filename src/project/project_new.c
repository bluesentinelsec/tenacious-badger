/* A new project: its values with their defaults and rules, and where it goes:
 * its files are written beside the destination and moved into place. The
 * rules' messages are the ones docs/badger-new.md shows a user. */
#include "project_new_internal.h"

#include "badger/assert.h"
#include "badger/engine_version.h"
#include "badger/fmt.h"
#include "badger/fs.h"
#include "badger/license.h"
#include "badger/memory.h"
#include "badger/naming.h"
#include "badger/path.h"
#include "badger/project.h"
#include "badger/semver.h"
#include "badger/str.h"

/* Bytes enough for a path the plan makes. */
#define TB_PROJECT_PATH_CAPACITY 4096

/* The defaults that depend on nothing. */
#define TB_PROJECT_DEFAULT_VERSION "0.1.0"
#define TB_PROJECT_DEFAULT_PUBLISHER "Unknown Publisher"
#define TB_PROJECT_DEFAULT_LICENSE "MIT"
#define TB_PROJECT_UNKNOWN_HANDLE "unknown"

/* The types that a project may have and badger makes none of yet. */
static const char *const tb_project_types_to_come[] = {"plugin"};

static const struct
{
    const char *flag;
    const char *label;
} tb_project_fields[TB_PROJECT_FIELD_COUNT] = {
    {"--name", "Name"},
    {"--type", "Type"},
    {"--language", "Language"},
    {"--version", "Version"},
    {"--description", "Description"},
    {"--publisher", "Publisher"},
    {"--license", "License"},
    {"--binary", "Binary"},
    {"--copyright", "Copyright"},
    {"--id", "Identifier"},
    {"--module", "Module path"},
    {"--directory", "Directory"},
    {"--vcs", "Version control"},
    {"--github", "GitHub"},
    {"--ci", "CI"},
    {"--engine", "Engine"},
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
    if (tb_str_equal(type, "app"))
    {
        return "a game or a multi-media application";
    }
    if (tb_str_equal(type, "library"))
    {
        return "a shared library";
    }
    return "a project type to come";
}

/* -------------------------------------------------------------------------
 * The plan.
 * ------------------------------------------------------------------------- */

tb_project_plan *tb_project_plan_create(const tb_project_plan_options *options)
{
    tb_project_plan *const plan = (tb_project_plan *)tb_calloc(1, sizeof(*plan));

    TB_ASSERT(options != NULL && options->working_directory != NULL && options->vcs != NULL);
    plan->working_directory = tb_str_dup(NULL, options->working_directory);
    plan->vcs = options->vcs;
    plan->forge = options->forge != NULL ? options->forge : tb_forge_github();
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
    for (size_t index = 0; index < TB_PROJECT_MOST_FILES; index++)
    {
        tb_str_free(NULL, plan->file_names[index]);
    }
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
    tb_path_parts parts = TB_ZERO;
    const tb_path_view view = {path, tb_str_length(path)};

    buffer[0] = '\0';
    if (tb_path_parse(tb_fs_native_style(), view, &parts) == TB_PATH_OK)
    {
        (void)tb_fmt_buffer(buffer, capacity, "%.*s", (int)parts.name.length, parts.name.data);
    }
}

bool tb_project_destination(tb_project_plan *plan, char *buffer, size_t capacity)
{
    const char *const directory = tb_project_plan_get(plan, TB_PROJECT_FIELD_DIRECTORY);
    const tb_path_view base = {plan->working_directory, tb_str_length(plan->working_directory)};
    const tb_path_view relative = {directory, tb_str_length(directory)};
    tb_path_parts parts = TB_ZERO;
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
    return tb_path_normalize(tb_fs_native_style(),
                             TB_LITERAL(tb_path_view){joined, tb_str_length(joined)}, buffer,
                             capacity, &needed) == TB_PATH_OK;
}

/* The default name: the directory's, when one is given, or its kind's. */
static const char *tb_project_default_name(tb_project_plan *plan)
{
    char destination[TB_PROJECT_PATH_CAPACITY] = {0};
    char last[TB_PROJECT_VALUE_CAPACITY] = {0};
    char display[TB_PROJECT_VALUE_CAPACITY] = {0};

    if (plan->given[TB_PROJECT_FIELD_DIRECTORY] == NULL ||
        !tb_project_destination(plan, destination, sizeof(destination)))
    {
        return tb_project_keep(plan, TB_PROJECT_FIELD_NAME, tb_project_plan_kind(plan)->name);
    }
    tb_project_last_component(destination, last, sizeof(last));
    if (!tb_name_display_from_directory(last, display, sizeof(display)))
    {
        return tb_project_keep(plan, TB_PROJECT_FIELD_NAME, tb_project_plan_kind(plan)->name);
    }
    return tb_project_keep(plan, TB_PROJECT_FIELD_NAME, display);
}

/* The handle for an identifier and a module path. */
static void tb_project_handle(tb_project_plan *plan, char *buffer, size_t capacity)
{
    if (tb_project_plan_uses_forge(plan) &&
        tb_name_handle_from(tb_project_plan_forge_user(plan), buffer, capacity) == TB_NAME_OK)
    {
        return;
    }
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

const tb_project_kind *tb_project_plan_kind(tb_project_plan *plan)
{
    /* What was given is of a kind there is: tb_project_check_type() and _language(). */
    return tb_project_kind_find(plan->given[TB_PROJECT_FIELD_TYPE],
                                plan->given[TB_PROJECT_FIELD_LANGUAGE]);
}

/* Whether it is of the language that badger itself runs. */
static bool tb_project_plan_in_ruby(tb_project_plan *plan)
{
    return tb_str_equal(tb_project_plan_kind(plan)->language, "ruby");
}

static const char *tb_project_default(tb_project_plan *plan, tb_project_field field)
{
    char value[TB_PROJECT_VALUE_CAPACITY] = {0};
    char handle[TB_PROJECT_VALUE_CAPACITY] = {0};

    switch (field)
    {
    case TB_PROJECT_FIELD_NAME:
        return tb_project_default_name(plan);
    case TB_PROJECT_FIELD_TYPE:
        return tb_project_keep(plan, field, tb_project_plan_kind(plan)->type);
    case TB_PROJECT_FIELD_LANGUAGE:
        return tb_project_keep(plan, field, tb_project_plan_kind(plan)->language);
    case TB_PROJECT_FIELD_VERSION:
        return tb_project_keep(plan, field, TB_PROJECT_DEFAULT_VERSION);
    case TB_PROJECT_FIELD_DESCRIPTION:
        return tb_project_keep(plan, field, tb_project_plan_kind(plan)->description);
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
    case TB_PROJECT_FIELD_GITHUB:
    case TB_PROJECT_FIELD_CI:
        return tb_project_keep(plan, field, "none");
    case TB_PROJECT_FIELD_ENGINE:
        return tb_project_keep(plan, field,
                               tb_project_plan_in_ruby(plan) ? "" : TB_ENGINE_VERSION_NEWEST);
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
    /* It could not be opened, or listing it failed: what it holds is not
     * known. */
    bool unreadable;
    size_t entries;
    bool has_project;
    /* The backend whose own directory is the only entry, or NULL. */
    const tb_vcs_backend *repository;
} tb_project_contents;

static tb_project_contents tb_project_look(tb_project_plan *plan, const char *path)
{
    tb_project_contents contents = {0};
    tb_fs_info info = TB_ZERO;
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
    if (!contents.is_directory)
    {
        return contents;
    }
    if (tb_directory_open(view, &directory) != TB_FS_OK)
    {
        contents.unreadable = true;
        return contents;
    }
    for (;;)
    {
        const tb_fs_result next = tb_directory_next(&directory, name, sizeof(name), &required);
        if (next == TB_FS_END)
        {
            break;
        }
        if (next == TB_FS_INVALID)
        {
            /* An entry whose name is not Unicode: an entry all the same, and
             * none of a project's or a repository's. */
            contents.entries++;
            only[0] = '\0';
            continue;
        }
        if (next != TB_FS_OK)
        {
            contents.unreadable = true;
            break;
        }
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
    if (contents.unreadable)
    {
        (void)tb_fmt_buffer(message, capacity,
                            "%s cannot be read, so whether it is empty is not known.\n"
                            "  Choose another place with --directory, or another name with "
                            "--name.",
                            directory);
        return false;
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
    tb_fs_info info = TB_ZERO;
    size_t needed = 0;

    (void)tb_fmt_buffer(buffer, capacity, "%s", path);
    for (;;)
    {
        if (tb_fs_query(TB_LITERAL(tb_path_view){buffer, tb_str_length(buffer)}, &info) == TB_FS_OK)
        {
            return info.kind == TB_FS_DIRECTORY;
        }
        char parent[TB_PROJECT_PATH_CAPACITY] = {0};
        if (tb_path_parent(tb_fs_native_style(),
                           TB_LITERAL(tb_path_view){buffer, tb_str_length(buffer)}, parent,
                           sizeof(parent), &needed) != TB_PATH_OK ||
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

static bool tb_project_among(const char *value, const char *const *list, size_t count)
{
    for (size_t index = 0; index < count; index++)
    {
        if (tb_str_equal(list[index], value))
        {
            return true;
        }
    }
    return false;
}

/* A type of project, with the language given, if one was. */
static bool tb_project_check_type(const tb_project_plan *plan, const char *value, char *message,
                                  size_t capacity)
{
    const size_t to_come = sizeof(tb_project_types_to_come) / sizeof(tb_project_types_to_come[0]);

    if (tb_project_kind_find(value, plan->given[TB_PROJECT_FIELD_LANGUAGE]) != NULL)
    {
        return true;
    }
    if (tb_project_kind_find(value, NULL) != NULL)
    {
        (void)tb_fmt_buffer(message, capacity,
                            "%s in Ruby is not implemented yet. Use tool, or --language c or cpp.",
                            tb_str_equal(value, "app") ? "An app" : "A library");
    }
    else if (tb_project_among(value, tb_project_types_to_come, to_come))
    {
        (void)tb_fmt_buffer(message, capacity,
                            "\"%s\" is not implemented yet. Use app, tool or library.", value);
    }
    else
    {
        (void)tb_fmt_buffer(message, capacity,
                            "\"%s\" is not a type of project. Use app, tool or library.", value);
    }
    return false;
}

/* A language of a project, with the type given, if one was. */
static bool tb_project_check_language(const tb_project_plan *plan, const char *value, char *message,
                                      size_t capacity)
{
    if (tb_project_kind_find(plan->given[TB_PROJECT_FIELD_TYPE], value) != NULL)
    {
        return true;
    }
    if (tb_project_kind_find(NULL, value) != NULL)
    {
        (void)tb_fmt_buffer(
            message, capacity, "%s in Ruby is not implemented yet. Use c or cpp, or --type tool.",
            tb_str_equal(plan->given[TB_PROJECT_FIELD_TYPE], "app") ? "An app" : "A library");
    }
    else
    {
        (void)tb_fmt_buffer(
            message, capacity,
            "\"%s\" is not a language of badger's. Use c or cpp, or ruby for a tool.", value);
    }
    return false;
}

/* Whether the project goes on GitHub, which needs a repository of its own to push. */
static bool tb_project_check_github(tb_project_plan *plan, const char *value, char *message,
                                    size_t capacity)
{
    char why[TB_PROJECT_MESSAGE_CAPACITY] = {0};
    char path[TB_PROJECT_VALUE_CAPACITY] = {0};

    if (tb_str_equal(value, "none"))
    {
        return true;
    }
    if (!tb_str_equal(value, "private") && !tb_str_equal(value, "public"))
    {
        (void)tb_fmt_buffer(message, capacity,
                            "\"%s\" does not say who may see it. Use private or public.", value);
        return false;
    }
    switch (tb_project_plan_repository(plan, why, sizeof(why)))
    {
    case TB_PROJECT_REPOSITORY_NONE:
        (void)tb_fmt_buffer(message, capacity,
                            "\"%s\" needs a git repository to push, and --vcs none makes none.",
                            value);
        return false;
    case TB_PROJECT_REPOSITORY_UNAVAILABLE:
        (void)tb_fmt_buffer(message, capacity, "\"%s\" needs git: %s", value, why);
        return false;
    case TB_PROJECT_REPOSITORY_INSIDE:
        (void)tb_fmt_buffer(message, capacity,
                            "\"%s\" needs a repository of the project's own, and the project is "
                            "inside one already. Use --vcs git to make its own.",
                            value);
        return false;
    case TB_PROJECT_REPOSITORY_MADE:
    case TB_PROJECT_REPOSITORY_REUSED:
        break;
    }
    if (tb_project_plan_given(plan, TB_PROJECT_FIELD_MODULE) &&
        !tb_project_plan_forge_path(plan, path, sizeof(path)))
    {
        (void)tb_fmt_buffer(message, capacity,
                            "\"%s\" needs a --module of %s/OWNER/NAME, which says where it goes.",
                            value, plan->forge->host);
        return false;
    }
    return true;
}

/* What checks the project after each push. */
static bool tb_project_check_ci(tb_project_plan *plan, const char *value, char *message,
                                size_t capacity)
{
    if (tb_str_equal(value, "none"))
    {
        return true;
    }
    if (!tb_str_equal(value, "github"))
    {
        (void)tb_fmt_buffer(message, capacity,
                            "\"%s\" is not a CI service badger knows. Use github.", value);
        return false;
    }
    if (tb_project_plan_in_ruby(plan))
    {
        (void)tb_fmt_buffer(message, capacity,
                            "A workflow for a project in Ruby is not implemented yet.");
        return false;
    }
    return true;
}

/* The engine that the project is built with. */
static bool tb_project_check_engine(tb_project_plan *plan, const char *value, char *message,
                                    size_t capacity)
{
    if (tb_project_plan_in_ruby(plan))
    {
        if (value[0] == '\0')
        {
            return true;
        }
        (void)tb_fmt_buffer(message, capacity,
                            "A project in Ruby is run and shipped by the badger you have, and "
                            "names no engine.");
        return false;
    }
    const tb_engine_version kind = tb_engine_version_read(value);
    if (kind != TB_ENGINE_VERSION_NONE && kind != TB_ENGINE_VERSION_DIRECTORY)
    {
        return true;
    }
    (void)tb_fmt_buffer(message, capacity,
                        "\"%s\" is not a version of badger. Use latest, or a release such as "
                        "0.14.0.\n"
                        "  A copy of badger on this computer is given to badger build, with its "
                        "own --engine.",
                        value);
    return false;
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
        return tb_project_check_type(plan, value, message, capacity);
    case TB_PROJECT_FIELD_LANGUAGE:
        return tb_project_check_language(plan, value, message, capacity);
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
    case TB_PROJECT_FIELD_GITHUB:
        return tb_project_check_github(plan, value, message, capacity);
    case TB_PROJECT_FIELD_CI:
        return tb_project_check_ci(plan, value, message, capacity);
    case TB_PROJECT_FIELD_ENGINE:
        return tb_project_check_engine(plan, value, message, capacity);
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
    if (field == TB_PROJECT_FIELD_LANGUAGE && tb_str_equal(value, "c++"))
    {
        value = "cpp"; /* What a manifest calls it. */
    }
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

/* -------------------------------------------------------------------------
 * Writing.
 * ------------------------------------------------------------------------- */

/* Removes a directory and everything in it. */
static void tb_project_remove_tree(const char *path)
{
    tb_directory directory = {0};
    char name[TB_PROJECT_PATH_CAPACITY] = {0};
    size_t required = 0;
    const tb_path_view view = {path, tb_str_length(path)};
    tb_fs_info info = TB_ZERO;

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
                tb_path_join(tb_fs_native_style(), view,
                             TB_LITERAL(tb_path_view){name, tb_str_length(name)}, child,
                             sizeof(child), &needed) == TB_PATH_OK)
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
    if (tb_path_join(tb_fs_native_style(), TB_LITERAL(tb_path_view){root, tb_str_length(root)},
                     TB_LITERAL(tb_path_view){backend->metadata_directory,
                                              tb_str_length(backend->metadata_directory)},
                     metadata, sizeof(metadata), &needed) == TB_PATH_OK)
    {
        tb_project_remove_tree(metadata);
    }
}

/* Moves everything in `from` into `to`, an existing directory. */
static bool tb_project_move_entries(const char *from, const char *to)
{
    tb_directory directory = {0};
    char name[TB_PROJECT_PATH_CAPACITY] = {0};
    size_t required = 0;
    bool moved = true;

    if (tb_directory_open(TB_LITERAL(tb_path_view){from, tb_str_length(from)}, &directory) !=
        TB_FS_OK)
    {
        return false;
    }
    while (moved && tb_directory_next(&directory, name, sizeof(name), &required) == TB_FS_OK)
    {
        char source[TB_PROJECT_PATH_CAPACITY] = {0};
        char target[TB_PROJECT_PATH_CAPACITY] = {0};
        size_t needed = 0;
        const tb_path_view leaf = {name, tb_str_length(name)};
        moved =
            tb_path_join(tb_fs_native_style(), TB_LITERAL(tb_path_view){from, tb_str_length(from)},
                         leaf, source, sizeof(source), &needed) == TB_PATH_OK &&
            tb_path_join(tb_fs_native_style(), TB_LITERAL(tb_path_view){to, tb_str_length(to)},
                         leaf, target, sizeof(target), &needed) == TB_PATH_OK &&
            tb_fs_rename(TB_LITERAL(tb_path_view){source, tb_str_length(source)},
                         TB_LITERAL(tb_path_view){target, tb_str_length(target)}) == TB_FS_OK;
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
    bool moved = false;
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
                       TB_LITERAL(tb_path_view){destination, tb_str_length(destination)}, parent,
                       sizeof(parent), &needed) != TB_PATH_OK)
    {
        (void)tb_fmt_buffer(message, capacity, "%s is not a path.",
                            tb_project_plan_get(plan, TB_PROJECT_FIELD_DIRECTORY));
        return TB_PROJECT_WRITE_INVALID;
    }
    const bool exists = tb_project_look(plan, destination).exists;
    if (tb_fs_make_directories(TB_LITERAL(tb_path_view){parent, tb_str_length(parent)}) !=
            TB_FS_OK ||
        tb_fs_temp_directory(TB_LITERAL(tb_path_view){parent, tb_str_length(parent)}, temporary,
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
    moved = exists
                ? tb_project_move_entries(temporary, destination)
                : tb_fs_rename(TB_LITERAL(tb_path_view){temporary, tb_str_length(temporary)},
                               TB_LITERAL(tb_path_view){destination, tb_str_length(destination)}) ==
                      TB_FS_OK;
    if (!moved)
    {
        (void)tb_fmt_buffer(message, capacity, "could not move the project into %s.",
                            tb_project_plan_get(plan, TB_PROJECT_FIELD_DIRECTORY));
        goto cleanup;
    }
    result = unversioned ? TB_PROJECT_WRITE_UNVERSIONED : TB_PROJECT_WRITE_OK;
    plan->written_in = backend != NULL && !unversioned ? backend->name : NULL;
cleanup:
    tb_project_remove_tree(temporary);
    return result;
}
