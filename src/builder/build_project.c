/* The manifest, as `badger build` reads it (build_internal.h): loaded as it
 * is checked to run, then held to what shipping needs: a tool, a binary
 * that is a program's name, a semantic version, and features this badger
 * knows. Each fault is a diagnostic of decision 0010's shape. */
#include "build_internal.h"

#include "badger/data.h"
#include "badger/memory.h"
#include "badger/naming.h"
#include "badger/project.h"
#include "badger/semver.h"
#include "badger/str.h"

#include <stdbool.h>
#include <stddef.h>

/* Bytes of a binary's name derived from the project's name, at most. */
#define TB_BUILD_BINARY_CAPACITY 128

/* A string of the manifest, copied; NULL for one that is absent or empty. */
static char *tb_build_manifest_string(tb_data_node *root, const char *path)
{
    const tb_data_node *node = tb_data_find(root, path);
    if (node == NULL)
    {
        return NULL;
    }
    const char *text = tb_data_string(node, NULL);
    return text[0] == '\0' ? NULL : tb_str_dup(NULL, text);
}

/* Says each error of the manifest's load. */
static void tb_build_say_manifest(const tb_build_session *session,
                                  const tb_data_diagnostics *diagnostics)
{
    for (size_t index = 0; index < tb_data_diagnostics_count(diagnostics); index++)
    {
        tb_data_diagnostic diagnostic = TB_ZERO;
        tb_data_diagnostics_at(diagnostics, index, &diagnostic);
        if (diagnostic.severity == TB_DATA_ERROR)
        {
            tb_build_error(session, "%s [manifest]\n", diagnostic.message);
        }
    }
}

/* A file the manifest names, by its path from the project's directory, which is
 * what /Game stands for; NULL for none. */
static char *tb_build_manifest_file(tb_data_node *root, const char *path)
{
    static const char game[] = "/Game/";
    char *const named = tb_build_manifest_string(root, path);
    if (named == NULL || !tb_str_starts_with(named, game))
    {
        return named;
    }
    char *const file = tb_str_dup(NULL, named + sizeof(game) - 1);
    tb_str_free(NULL, named);
    return file;
}

bool tb_build_is_library(const tb_build_project *project)
{
    return tb_str_equal(project->type, "library");
}

char *tb_build_product_name(const tb_build_project *project)
{
    const tb_build_host_info *const host = tb_build_host();
    return tb_build_is_library(project)
               ? tb_fmt_string(NULL, "%s%s%s", host->library_prefix, project->binary,
                               host->library_suffix)
               : tb_fmt_string(NULL, "%s%s", project->binary, host->executable_suffix);
}

/* Checks that this build is for a project of a type in a language; false, said. */
static bool tb_build_check_kind(const tb_build_session *session, const char *type,
                                const char *language)
{
    const bool built =
        session->native && (tb_str_equal(type, "app") || tb_str_equal(type, "library"));
    const bool compiled = tb_str_equal(language, "c") || tb_str_equal(language, "cpp");

    if (session->native ? !compiled : !tb_str_equal(language, "ruby"))
    {
        tb_build_error(session,
                       "project.json:1:1: error: %s a project whose language is \"%s\" is not "
                       "implemented [language]\n",
                       session->native ? "building" : "shipping", language);
        return false;
    }
    if (!built && !tb_str_equal(type, "tool"))
    {
        tb_build_error(
            session, "project.json:1:1: error: a project of type \"%s\" is not %s [tool-type]\n",
            type,
            session->native ? "an app, a tool or a library, which are all that badger builds yet"
                            : "a tool, which is all badger build ships in Ruby yet: set \"type\": "
                              "\"tool\"");
        return false;
    }
    return true;
}

/* Reads what the build needs from a loaded manifest; false, said. */
static bool tb_build_read_manifest(tb_build_session *session, tb_project *loaded)
{
    tb_build_project *project = &session->project;
    tb_data_node *root = tb_data_root(tb_project_document(loaded));
    if (!session->releases &&
        !tb_build_check_kind(session, tb_project_type(loaded), tb_project_language(loaded)))
    {
        return false;
    }
    project->cpp = tb_str_equal(tb_project_language(loaded), "cpp");
    project->name = tb_build_manifest_string(root, "name");
    project->binary = tb_build_manifest_string(root, "binary");
    project->version = tb_build_manifest_string(root, "project_version");
    project->description = tb_build_manifest_string(root, "description");
    project->publisher = tb_build_manifest_string(root, "publisher");
    project->copyright = tb_build_manifest_string(root, "copyright");
    project->license = tb_build_manifest_string(root, "license");
    project->id = tb_build_manifest_string(root, "id");
    project->module = tb_build_manifest_string(root, "module");
    project->type = tb_str_dup(NULL, tb_project_type(loaded));
    project->engine = tb_build_manifest_string(root, "engine");
    project->homepage = tb_build_manifest_string(root, "homepage");
    project->macos_bundle_id = tb_build_manifest_string(root, "platforms.macos.bundle_id");
    project->macos_category = tb_build_manifest_string(root, "platforms.macos.category");
    project->linux_summary = tb_build_manifest_string(root, "platforms.linux.summary");
    project->linux_metadata_license =
        tb_build_manifest_string(root, "platforms.linux.metadata_license");
    project->icon = tb_build_manifest_file(root, "icon");
    tb_data_node *const categories = tb_data_find(root, "platforms.linux.categories");
    for (size_t index = 0; categories != NULL && index < tb_data_count(categories); index++)
    {
        tb_build_strings_push(&project->linux_categories,
                              tb_data_string(tb_data_at(categories, index), NULL));
    }
    for (size_t index = 0; index < tb_project_feature_count(loaded); index++)
    {
        tb_build_strings_push(&project->features, tb_project_feature(loaded, index));
    }
    tb_build_strings_sort(&project->features);
    tb_data_node *const directories = tb_data_find(root, "build.directories");
    for (size_t index = 0; directories != NULL && index < tb_data_count(directories); index++)
    {
        tb_build_strings_push(&project->directories,
                              tb_data_string(tb_data_at(directories, index), NULL));
    }
    const char *data = tb_data_string(tb_data_find(root, "build.data"), NULL);
    project->data = tb_str_equal(data, "archive") ? TB_BUILD_DATA_ARCHIVE : TB_BUILD_DATA_EMBED;
    const tb_data_node *obfuscate = tb_data_find(root, "build.obfuscate");
    project->obfuscate = obfuscate != NULL && tb_data_bool(obfuscate);
    return true;
}

/* Whether a name is a directory's beneath the project, as badger_project() reads one: parts
 * between single slashes, none of them `.` or `..`, and nothing that CMake reads otherwise. */
static bool tb_build_is_directory_name(const char *name)
{
    size_t start = 0;
    if (tb_str_find_any(name, 0, TB_STR_END, "\\:;=") != TB_STR_NOT_FOUND)
    {
        return false;
    }
    for (size_t index = 0;; index++)
    {
        if (name[index] != '/' && name[index] != '\0')
        {
            continue;
        }
        const size_t length = index - start;
        if (length == 0 || (length == 1 && name[start] == '.') ||
            (length == 2 && name[start] == '.' && name[start + 1] == '.'))
        {
            return false;
        }
        if (name[index] == '\0')
        {
            return true;
        }
        start = index + 1;
    }
}

/* The directory that a manifest names unless it says otherwise, which a project may not have
 * yet. */
#define TB_BUILD_DATA_DIRECTORY "data"

/* Checks the directories whose files the program carries, which are there to be read.
 * False, said. */
static bool tb_build_check_directories(const tb_build_session *session)
{
    const tb_build_strings *const directories = &session->project.directories;
    bool good = true;

    for (size_t index = 0; index < directories->count; index++)
    {
        const char *const name = directories->items[index];
        if (!tb_build_is_directory_name(name))
        {
            tb_build_error(session,
                           "project.json:1:1: error: \"directories\" under \"build\" names "
                           "directories of the project, such as \"data\" or \"art/levels\", and "
                           "\"%s\" is none [data]\n",
                           name);
            good = false;
            continue;
        }
        char *const path = tb_build_join(session->directory, name);
        if (!tb_build_is_directory(path) && !tb_str_equal(name, TB_BUILD_DATA_DIRECTORY))
        {
            tb_build_error(session,
                           "project.json:1:1: error: the project has no directory %s, which "
                           "\"directories\" under \"build\" names: make it, or take it out "
                           "[data]\n",
                           name);
            good = false;
        }
        tb_str_free(NULL, path);
    }
    return good;
}

/* Checks what shipping needs of the manifest; false, said. */
static bool tb_build_check_manifest(tb_build_session *session)
{
    tb_build_project *project = &session->project;
    bool good = true;
    if (project->binary == NULL && project->name != NULL)
    {
        char derived[TB_BUILD_BINARY_CAPACITY] = {0};
        if (tb_name_binary_for(project->name, project->type, derived, sizeof(derived)))
        {
            project->binary = tb_str_dup(NULL, derived);
        }
    }
    if (project->binary == NULL || tb_name_check_binary(project->binary) != TB_NAME_OK)
    {
        tb_build_error(session,
                       "project.json:1:1: error: \"binary\" is not a program's name: use ASCII "
                       "letters, digits and single hyphens, beginning with a letter, such as "
                       "Weather-Report [manifest]\n");
        good = false;
    }
    if (project->version == NULL || !tb_semver_is_valid(project->version))
    {
        tb_build_error(session,
                       "project.json:1:1: error: \"project_version\" is not a semantic version: "
                       "use MAJOR.MINOR.PATCH, such as 0.1.0 [manifest]\n");
        good = false;
    }
    const char *culprit = NULL;
    if (tb_script_features_check((const char *const *)project->features.items,
                                 project->features.count, &culprit) == TB_SCRIPT_INVALID)
    {
        tb_build_error(session,
                       "project.json:1:1: error: \"features\" names \"%s\", which is no feature "
                       "this badger knows, or one whose requirement it does not declare "
                       "[feature]\n",
                       culprit == NULL ? "" : culprit);
        good = false;
    }
    return good;
}

bool tb_build_load_project(tb_build_session *session)
{
    tb_project_options project_options = TB_ZERO;
    tb_data_registry *registry = tb_data_registry_create(NULL);
    tb_data_diagnostics *diagnostics = tb_data_diagnostics_create();
    tb_project *loaded = NULL;
    bool good = false;
    if (tb_data_register_engine(registry) != TB_DATA_OK)
    {
        /* coverage-off: the engine's own types always register */
        tb_build_error(session, "badger build: error: the engine's types did not register\n");
        goto done;
        /* coverage-on */
    }
    project_options =
        TB_LITERAL(tb_project_options){.stage = TB_DATA_STAGE_RUN, .development = true};
    if (tb_project_load(registry, session->directory, &project_options, &loaded, diagnostics) !=
        TB_PROJECT_OK)
    {
        tb_build_say_manifest(session, diagnostics);
        goto done;
    }
    good = tb_build_read_manifest(session, loaded) && tb_build_check_manifest(session) &&
           (!session->native || tb_build_check_directories(session));
done:
    tb_project_destroy(loaded);
    tb_data_diagnostics_destroy(diagnostics);
    tb_data_registry_destroy(registry);
    return good;
}

void tb_build_project_release(tb_build_project *project)
{
    char **owned[] = {&project->name,
                      &project->binary,
                      &project->version,
                      &project->description,
                      &project->publisher,
                      &project->copyright,
                      &project->license,
                      &project->id,
                      &project->module,
                      &project->icon,
                      &project->type,
                      &project->engine,
                      &project->homepage,
                      &project->macos_bundle_id,
                      &project->macos_category,
                      &project->linux_summary,
                      &project->linux_metadata_license};
    for (size_t index = 0; index < sizeof(owned) / sizeof(owned[0]); index++)
    {
        tb_str_free(NULL, *owned[index]);
    }
    tb_build_strings_release(&project->features);
    tb_build_strings_release(&project->directories);
    tb_build_strings_release(&project->linux_categories);
    *project = TB_LITERAL(tb_build_project){0};
}
