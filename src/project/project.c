/* A project's boot path: project.json read and checked, its content
 * mounted, its defaults of settings layered under the player's, the scene
 * it starts in, and the check an export makes of it and its scenes. */
#include "badger/project.h"

#include "badger/assert.h"
#include "badger/fmt.h"
#include "badger/fs.h"
#include "badger/memory.h"
#include "badger/path.h"
#include "badger/settings.h"
#include "badger/str.h"
#include "badger/vfs.h"

#include <inttypes.h>
#include <string.h>

/* Bytes of a project file read at most. */
#define TB_PROJECT_MOST_BYTES ((size_t)16 << 20)
/* Scene files an export check follows at most, against a cycle of instances. */
#define TB_PROJECT_MOST_SCENES ((size_t)4096)

struct tb_project
{
    const tb_data_registry *registry;
    tb_data_document *document;
    char *directory;
    char *file_name;
    bool development;
};

const char *tb_project_result_name(tb_project_result result)
{
    switch (result)
    {
    case TB_PROJECT_OK:
        return "ok";
    case TB_PROJECT_INVALID:
        return "invalid argument";
    case TB_PROJECT_NOT_FOUND:
        return "not found";
    case TB_PROJECT_INPUT_FAILED:
        return "input failed";
    case TB_PROJECT_MOUNT_FAILED:
        return "mount failed";
    }
    return "unknown result";
}

/* A directory's path joined with a name relative to it, normalized. */
static char *tb_project_join(const char *directory, const char *name)
{
    const tb_path_view first = {directory, tb_str_length(directory)};
    const tb_path_view second = {name, tb_str_length(name)};
    tb_path_result result = TB_PATH_OK;
    char *joined = tb_path_join_new(NULL, tb_fs_native_style(), first, second, &result);
    char *normal = NULL;

    if (joined == NULL)
    {
        return NULL;
    }
    normal =
        tb_path_normalize_new(NULL, tb_fs_native_style(),
                              TB_LITERAL(tb_path_view){joined, tb_str_length(joined)}, &result);
    tb_str_free(NULL, joined);
    return normal;
}

static bool tb_project_absolute(const char *directory)
{
    tb_path_parts parts = TB_ZERO;
    const tb_path_view view = {directory, tb_str_length(directory)};

    return tb_path_parse(tb_fs_native_style(), view, &parts) == TB_PATH_OK && parts.absolute;
}

tb_project_result tb_project_load(const tb_data_registry *registry, const char *directory,
                                  const tb_project_options *options, tb_project **project,
                                  tb_data_diagnostics *diagnostics)
{
    const tb_project_options defaults = TB_ZERO;
    const tb_project_options *const chosen = options != NULL ? options : &defaults;
    tb_fs_buffer text = {0};
    char *path = NULL;
    tb_fs_result read = TB_FS_OK;
    tb_data_document *document = NULL;
    tb_data_result loaded = TB_DATA_OK;
    tb_project_result result = TB_PROJECT_OK;

    TB_ASSERT(registry != NULL && directory != NULL && project != NULL);
    *project = NULL;
    if (!tb_project_absolute(directory))
    {
        tb_data_diagnostics_add(diagnostics, TB_DATA_ERROR, directory,
                                "a project's directory is an absolute path", NULL);
        return TB_PROJECT_NOT_FOUND;
    }
    path = tb_project_join(directory, TB_PROJECT_FILE_NAME);
    if (path == NULL)
    {
        tb_data_diagnostics_add(diagnostics, TB_DATA_ERROR, directory, "not a directory's path",
                                NULL);
        return TB_PROJECT_NOT_FOUND;
    }
    read = tb_fs_read_file(TB_LITERAL(tb_path_view){path, tb_str_length(path)}, NULL,
                           TB_PROJECT_MOST_BYTES, &text);
    if (read != TB_FS_OK)
    {
        tb_data_diagnostics_add(diagnostics, TB_DATA_ERROR, path,
                                read == TB_FS_NOT_FOUND ? "no project file"
                                                        : "the file could not be read",
                                read == TB_FS_NOT_FOUND ? NULL : tb_fs_result_name(read));
        result = read == TB_FS_NOT_FOUND ? TB_PROJECT_NOT_FOUND : TB_PROJECT_INPUT_FAILED;
        goto cleanup;
    }
    loaded = tb_data_load(registry, (const char *)text.data, text.length,
                          TB_TEMPORARY(tb_data_load_options, .file_name = path,
                                       .format = "badger-project", .stage = chosen->stage),
                          &document, diagnostics);
    if (loaded != TB_DATA_OK)
    {
        result = loaded == TB_DATA_TOO_LARGE ? TB_PROJECT_INPUT_FAILED : TB_PROJECT_INVALID;
        goto cleanup;
    }
    *project = (tb_project *)tb_calloc(1, sizeof(tb_project));
    **project = TB_LITERAL(tb_project){.registry = registry,
                                       .document = document,
                                       .directory = tb_str_dup(NULL, directory),
                                       .file_name = path,
                                       .development = chosen->development};
    path = NULL;
    document = NULL;
cleanup:
    tb_data_document_destroy(document);
    tb_str_free(NULL, path);
    tb_fs_buffer_free(&text);
    return result;
}

void tb_project_destroy(tb_project *project)
{
    if (project == NULL)
    {
        return;
    }
    tb_data_document_destroy(project->document);
    tb_str_free(NULL, project->directory);
    tb_str_free(NULL, project->file_name);
    tb_free(project);
}

tb_data_document *tb_project_document(tb_project *project)
{
    TB_ASSERT(project != NULL);
    return project->document;
}

static tb_data_node *tb_project_value(const tb_project *project, const char *path)
{
    tb_data_node *const value = tb_data_find(tb_data_root(project->document), path);
    TB_ASSERT(value != NULL);
    return value;
}

const char *tb_project_id(const tb_project *project)
{
    TB_ASSERT(project != NULL);
    return tb_data_string(tb_project_value(project, "id"), NULL);
}

const char *tb_project_name(const tb_project *project)
{
    TB_ASSERT(project != NULL);
    return tb_data_string(tb_project_value(project, "name"), NULL);
}

const char *tb_project_type(const tb_project *project)
{
    TB_ASSERT(project != NULL);
    return tb_data_string(tb_project_value(project, "type"), NULL);
}

const char *tb_project_language(const tb_project *project)
{
    TB_ASSERT(project != NULL);
    return tb_data_string(tb_project_value(project, "language"), NULL);
}

bool tb_project_is_application(const tb_project *project)
{
    TB_ASSERT(project != NULL);
    return tb_str_equal(tb_project_type(project), "app");
}

size_t tb_project_feature_count(const tb_project *project)
{
    TB_ASSERT(project != NULL);
    return tb_data_count(tb_project_value(project, "features"));
}

const char *tb_project_feature(const tb_project *project, size_t index)
{
    TB_ASSERT(project != NULL && index < tb_project_feature_count(project));
    return tb_data_string(tb_data_at(tb_project_value(project, "features"), index), NULL);
}

const char *tb_project_start_scene(const tb_project *project)
{
    const char *initial = NULL;
    const tb_data_node *state = NULL;

    TB_ASSERT(project != NULL);
    initial = tb_data_string(tb_project_value(project, "flow.initial"), NULL);
    if (initial[0] != '\0')
    {
        state = tb_data_get(tb_project_value(project, "flow.states"), initial);
        if (state != NULL)
        {
            return tb_data_string(tb_data_get(state, "scene"), NULL);
        }
    }
    return tb_data_string(tb_project_value(project, "startup.scene"), NULL);
}

/* ---------------------------------------------------------------------------
 * Mounting.
 * ------------------------------------------------------------------------- */

static bool tb_project_mount_one(const tb_project *project, struct tb_vfs *vfs,
                                 const tb_data_node *mount, const char *path_key,
                                 const uint8_t *key, bool package, tb_data_diagnostics *diagnostics)
{
    size_t point_length = 0;
    const char *const point = tb_data_string(tb_data_get(mount, "point"), &point_length);
    const char *const name = tb_data_string(tb_data_get(mount, path_key), NULL);
    const int64_t priority = tb_data_int(tb_data_get(mount, "priority"));
    char *const path = tb_project_join(project->directory, name);
    tb_vfs_result mounted = TB_VFS_INVALID;

    if (path != NULL && priority >= INT32_MIN && priority <= INT32_MAX)
    {
        mounted =
            package ? tb_vfs_mount_archive_file(vfs, point, point_length, path, key, (int)priority)
                    : tb_vfs_mount_directory(vfs, point, point_length, path, (int)priority);
    }
    tb_str_free(NULL, path);
    if (mounted != TB_VFS_OK)
    {
        tb_data_diagnostics_add_at(diagnostics, TB_DATA_ERROR, tb_data_get(mount, path_key),
                                   "cannot be mounted", tb_vfs_result_name(mounted));
        return false;
    }
    return true;
}

tb_project_result tb_project_mount(const tb_project *project, struct tb_vfs *vfs,
                                   const uint8_t *key, tb_data_diagnostics *diagnostics)
{
    bool package = false;
    const tb_data_node *mounts = NULL;

    TB_ASSERT(project != NULL && vfs != NULL);
    package = !project->development;
    mounts = tb_project_value(project, package ? "content.packages" : "content.mounts");
    for (size_t index = 0; index < tb_data_count(mounts); index++)
    {
        if (!tb_project_mount_one(project, vfs, tb_data_at(mounts, index),
                                  package ? "path" : "directory", key, package, diagnostics))
        {
            return TB_PROJECT_MOUNT_FAILED;
        }
    }
    return TB_PROJECT_OK;
}

/* ---------------------------------------------------------------------------
 * Settings.
 * ------------------------------------------------------------------------- */

/* A value of a project file as a setting reads text: false when it is of no
 * shape a setting takes. */
static bool tb_project_setting_text(const tb_data_node *value, char *buffer, size_t capacity)
{
    switch (tb_data_node_shape(value))
    {
    case TB_DATA_BOOL:
        (void)tb_fmt_buffer(buffer, capacity, "%s", tb_data_bool(value) ? "true" : "false");
        return true;
    case TB_DATA_NUMBER:
        if (tb_data_float(value) == (double)tb_data_int(value))
        {
            (void)tb_fmt_buffer(buffer, capacity, "%" PRId64, tb_data_int(value));
            return true;
        }
        (void)tb_fmt_buffer(buffer, capacity, "%.17g", tb_data_float(value));
        return true;
    case TB_DATA_STRING: {
        size_t length = 0;
        const char *const text = tb_data_string(value, &length);
        if (length >= capacity)
        {
            return false;
        }
        memcpy(buffer, text, length + 1);
        return true;
    }
    case TB_DATA_NULL:
    case TB_DATA_ARRAY:
    case TB_DATA_OBJECT:
        break;
    }
    return false;
}

static bool tb_project_apply_layer(const tb_data_node *values, struct tb_settings *settings,
                                   tb_data_diagnostics *diagnostics)
{
    char text[1024] = {0};
    bool applied = true;

    for (size_t index = 0; index < tb_data_count(values); index++)
    {
        const tb_data_node *const value = tb_data_at(values, index);
        tb_setting *const setting = tb_settings_find(settings, tb_data_key_at(values, index));
        tb_setting_result parsed = TB_SETTING_OK;
        tb_setting_error refused = TB_SETTING_ERROR_INIT;
        if (setting == NULL)
        {
            tb_data_diagnostics_add_at(diagnostics, TB_DATA_ERROR, value, "no such setting",
                                       tb_data_key_at(values, index));
            applied = false;
            continue;
        }
        if (!tb_project_setting_text(value, text, sizeof(text)))
        {
            tb_data_diagnostics_add_at(diagnostics, TB_DATA_ERROR, value,
                                       "expected a boolean, a number or a string", NULL);
            applied = false;
            continue;
        }
        parsed = tb_setting_parse(setting, TB_SETTING_LAYER_DEFAULT_FILE, text, tb_str_length(text),
                                  &refused);
        if (parsed != TB_SETTING_OK)
        {
            tb_data_diagnostics_add_at(diagnostics, TB_DATA_ERROR, value,
                                       "a value the setting refuses", refused.message);
            applied = false;
        }
    }
    return applied;
}

tb_project_result tb_project_apply_settings(const tb_project *project, struct tb_settings *settings,
                                            tb_data_diagnostics *diagnostics)
{
    bool applied = true;

    TB_ASSERT(project != NULL && settings != NULL);
    applied = tb_project_apply_layer(tb_project_value(project, "settings.defaults"), settings,
                                     diagnostics);
    applied = tb_project_apply_layer(tb_project_value(project, project->development
                                                                   ? "settings.development"
                                                                   : "settings.release"),
                                     settings, diagnostics) &&
              applied;
    return applied ? TB_PROJECT_OK : TB_PROJECT_INVALID;
}

/* ---------------------------------------------------------------------------
 * The export's check.
 * ------------------------------------------------------------------------- */

/* Scene paths to check, each once. */
typedef struct tb_project_scenes
{
    char **paths;
    size_t count;
    size_t capacity;
} tb_project_scenes;

static void tb_project_add_scene(tb_project_scenes *scenes, const char *path)
{
    if (path[0] == '\0' || scenes->count == TB_PROJECT_MOST_SCENES)
    {
        return;
    }
    for (size_t index = 0; index < scenes->count; index++)
    {
        if (tb_str_equal(scenes->paths[index], path))
        {
            return;
        }
    }
    if (scenes->count == scenes->capacity)
    {
        scenes->capacity = scenes->capacity == 0 ? 16 : scenes->capacity * 2;
        scenes->paths = (char **)tb_realloc_array(scenes->paths, scenes->capacity, sizeof(char *));
    }
    scenes->paths[scenes->count] = tb_str_dup(NULL, path);
    scenes->count++;
}

/* Every scene a document names, by any field of kind scene. */
static void tb_project_named_scenes(tb_data_node *root, tb_project_scenes *scenes)
{
    tb_data_node **stack = NULL;
    size_t count = 0;
    size_t capacity = 64;
    tb_data_field_info field = {0};

    stack = (tb_data_node **)tb_malloc(capacity * sizeof(*stack));
    stack[count] = root;
    count++;
    while (count > 0)
    {
        count--;
        tb_data_node *const node = stack[count];
        if (tb_data_node_field(node, &field) && field.kind == TB_DATA_KIND_SCENE &&
            tb_data_node_shape(node) == TB_DATA_STRING)
        {
            tb_project_add_scene(scenes, tb_data_string(node, NULL));
        }
        for (size_t index = 0; index < tb_data_count(node); index++)
        {
            if (count == capacity)
            {
                capacity *= 2;
                stack = (tb_data_node **)tb_realloc_array(stack, capacity, sizeof(*stack));
            }
            stack[count] = tb_data_at(node, index);
            count++;
        }
    }
    tb_free(stack);
}

tb_project_result tb_project_check(tb_project *project, struct tb_vfs *vfs, tb_data_stage stage,
                                   tb_data_diagnostics *diagnostics)
{
    const tb_data_load_options options = {.stage = stage, .vfs = vfs};
    tb_project_scenes scenes = {0};
    bool valid = true;

    TB_ASSERT(project != NULL && vfs != NULL);
    valid = tb_data_check_document(project->document, &options, diagnostics) == TB_DATA_OK;
    tb_project_named_scenes(tb_data_root(project->document), &scenes);
    /* Each scene checked may name more; the list grows as it is walked. */
    for (size_t index = 0; index < scenes.count; index++)
    {
        tb_data_document *scene = NULL;
        const tb_data_load_options scene_options = {
            .file_name = scenes.paths[index], .format = "badger-scene", .stage = stage, .vfs = vfs};
        const tb_data_result loaded = tb_data_load_file(
            project->registry, vfs, scenes.paths[index] + 1, &scene_options, &scene, diagnostics);
        if (loaded != TB_DATA_OK)
        {
            valid = false;
            continue;
        }
        tb_project_named_scenes(tb_data_root(scene), &scenes);
        tb_data_document_destroy(scene);
    }
    for (size_t index = 0; index < scenes.count; index++)
    {
        tb_str_free(NULL, scenes.paths[index]);
    }
    tb_free(scenes.paths);
    return valid ? TB_PROJECT_OK : TB_PROJECT_INVALID;
}
