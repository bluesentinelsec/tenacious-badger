/* Checking: every value of a document against the field it is the value
 * of, filling in what the file leaves out, and reporting every fault found
 * rather than the first. */
#include "data_internal.h"

#include "badger/assert.h"
#include "badger/memory.h"
#include "badger/str.h"
#include "badger/vfs.h"

#include <math.h>
#include <string.h>

/* Bytes of a JSON path in a diagnostic at most; longer ones are cut short. */
#define TB_DATA_PATH_CAPACITY 512u

void tb_data_report(tb_data_check *check, tb_data_severity severity, const tb_data_node *node,
                    const char *key, const char *reason, const char *detail)
{
    char path[TB_DATA_PATH_CAPACITY] = {0};
    size_t line = 0;
    size_t column = 0;
    const tb_data_document *const document = check->document;

    if (severity == TB_DATA_ERROR)
    {
        check->errors++;
    }
    if (check->diagnostics == NULL)
    {
        return;
    }
    const size_t used = tb_data_node_path(node, path, sizeof(path));
    if (key != NULL && used + 1 < sizeof(path))
    {
        /* A member the object does not have: its path is the object's and its key. */
        const size_t length = tb_str_length(key);
        const size_t room = sizeof(path) - used - 2;
        const size_t taken = length < room ? length : room;
        path[used] = '.';
        memcpy(path + used + 1, key, taken);
        path[used + 1 + taken] = '\0';
    }
    (void)tb_data_node_locate(node, &line, &column);
    tb_data_report_plain(check->diagnostics, severity, document->file_name, line, column, path,
                         reason, detail);
}

void tb_data_check_error(tb_data_check *check, const tb_data_node *node, const char *reason,
                         const char *detail)
{
    TB_ASSERT(check != NULL && node != NULL && reason != NULL);
    TB_ASSERT(node->document == check->document);
    tb_data_report(check, TB_DATA_ERROR, node, NULL, reason, detail);
}

void tb_data_check_warning(tb_data_check *check, const tb_data_node *node, const char *reason,
                           const char *detail)
{
    TB_ASSERT(check != NULL && node != NULL && reason != NULL);
    TB_ASSERT(node->document == check->document);
    tb_data_report(check, TB_DATA_WARNING, node, NULL, reason, detail);
}

void tb_data_diagnostics_add(tb_data_diagnostics *diagnostics, tb_data_severity severity,
                             const char *file_name, const char *reason, const char *detail)
{
    TB_ASSERT(reason != NULL);
    tb_data_report_plain(diagnostics, severity, file_name, 0, 0, "", reason, detail);
}

void tb_data_diagnostics_add_at(tb_data_diagnostics *diagnostics, tb_data_severity severity,
                                const tb_data_node *node, const char *reason, const char *detail)
{
    tb_data_check check = {0};

    TB_ASSERT(node != NULL && reason != NULL);
    check = TB_LITERAL(tb_data_check){.registry = node->document->registry,
                                      .document = node->document,
                                      .diagnostics = diagnostics};
    tb_data_report(&check, severity, node, NULL, reason, detail);
}

const tb_data_registry *tb_data_check_registry(const tb_data_check *check)
{
    TB_ASSERT(check != NULL);
    return check->registry;
}

tb_data_stage tb_data_check_stage(const tb_data_check *check)
{
    TB_ASSERT(check != NULL);
    return check->stage;
}

static void tb_data_error(tb_data_check *check, const tb_data_node *node, const char *reason,
                          const char *detail)
{
    tb_data_report(check, TB_DATA_ERROR, node, NULL, reason, detail);
}

/* ---------------------------------------------------------------------------
 * Values of each kind.
 * ------------------------------------------------------------------------- */

static void tb_data_check_range(tb_data_check *check, const tb_data_node *node,
                                const tb_data_field_info *info, double value)
{
    if ((info->flags & TB_DATA_FIELD_MINIMUM) != 0)
    {
        if (value < info->minimum)
        {
            tb_data_error(check, node, "a number below the minimum", NULL);
            return;
        }
        if ((info->flags & TB_DATA_FIELD_EXCLUSIVE_MINIMUM) != 0 && value == info->minimum)
        {
            tb_data_error(check, node, "a number that must be above the minimum", NULL);
            return;
        }
    }
    if ((info->flags & TB_DATA_FIELD_MAXIMUM) != 0 && value > info->maximum)
    {
        tb_data_error(check, node, "a number above the maximum", NULL);
    }
}

static const char *tb_data_vector_reason(size_t length)
{
    switch (length)
    {
    case 2:
        return "expected an array of 2 numbers";
    case 3:
        return "expected an array of 3 numbers";
    default:
        return "expected an array of 4 numbers";
    }
}

static void tb_data_check_vector(tb_data_check *check, tb_data_node *node,
                                 const tb_data_field_info *info, size_t length)
{
    if (node->shape != TB_DATA_ARRAY || node->count != length)
    {
        tb_data_error(check, node, tb_data_vector_reason(length), NULL);
        return;
    }
    for (size_t index = 0; index < length; index++)
    {
        const tb_data_node *const item = node->items[index];
        if (item->shape != TB_DATA_NUMBER || !isfinite(item->number))
        {
            tb_data_error(check, item, "expected a number", NULL);
            continue;
        }
        if (info->kind == TB_DATA_KIND_COLOR && item->number < 0.0)
        {
            tb_data_error(check, item, "a color below 0", NULL);
            continue;
        }
        tb_data_check_range(check, item, info, item->number);
    }
}

static void tb_data_check_enum(tb_data_check *check, const tb_data_node *node,
                               const tb_data_field_info *info)
{
    if (node->shape != TB_DATA_STRING)
    {
        tb_data_error(check, node, "expected a string", NULL);
        return;
    }
    for (size_t index = 0; index < info->choice_count; index++)
    {
        if (tb_str_equal(info->choices[index], node->text))
        {
            return;
        }
    }
    tb_data_error(check, node, "not one of the choices", node->text);
}

/* A VFS path as files name resources: `/Game/Sprites/ship.png`, each
 * component one the VFS takes. */
static bool tb_data_valid_vfs_path(const char *path, size_t length)
{
    size_t component = 1;

    if (length < 2 || path[0] != '/')
    {
        return false;
    }
    for (size_t index = 1; index <= length; index++)
    {
        if (index == length || path[index] == '/')
        {
            const size_t size = index - component;
            if (size == 0 || (size == 1 && path[component] == '.') ||
                (size == 2 && path[component] == '.' && path[component + 1] == '.'))
            {
                return false;
            }
            component = index + 1;
            continue;
        }
        if (path[index] == '\\' || path[index] == ':' || path[index] == '\0')
        {
            return false;
        }
    }
    return true;
}

static void tb_data_check_reference(tb_data_check *check, const tb_data_node *node,
                                    tb_data_kind kind)
{
    static const char scene_suffix[] = ".scene.json";
    tb_vfs_info info = TB_ZERO;

    if (node->shape != TB_DATA_STRING)
    {
        tb_data_error(check, node, "expected a string", NULL);
        return;
    }
    if (node->length == 0)
    {
        return;
    }
    if (!tb_data_valid_vfs_path(node->text, node->length))
    {
        tb_data_error(check, node, "expected a VFS path such as /Game/name", node->text);
        return;
    }
    if (kind == TB_DATA_KIND_SCENE && !tb_str_ends_with(node->text, scene_suffix))
    {
        tb_data_error(check, node, "a scene's path ends in .scene.json", node->text);
        return;
    }
    if (check->vfs != NULL &&
        tb_vfs_query(check->vfs, node->text + 1, node->length - 1, &info) != TB_VFS_OK)
    {
        tb_data_error(check, node, "no such file", node->text);
        return;
    }
    if (check->vfs != NULL && info.kind != TB_VFS_FILE)
    {
        tb_data_error(check, node, "not a file", node->text);
    }
}

bool tb_data_valid_actor_path(const char *text)
{
    char id[80] = {0};
    size_t begin = 0;
    const size_t length = tb_str_length(text);

    for (;;)
    {
        const size_t end = tb_data_find_char(text, begin, length, '/');
        const size_t size = end - begin;
        if (size == 0 || size >= sizeof(id))
        {
            return false;
        }
        memcpy(id, text + begin, size);
        id[size] = '\0';
        if (!tb_data_is_id(id))
        {
            return false;
        }
        if (end == length)
        {
            return true;
        }
        begin = end + 1;
    }
}

static void tb_data_check_actor(tb_data_check *check, const tb_data_node *node)
{
    if (node->shape != TB_DATA_STRING)
    {
        tb_data_error(check, node, "expected a string", NULL);
        return;
    }
    if (node->length > 0 &&
        (tb_str_length(node->text) != node->length || !tb_data_valid_actor_path(node->text)))
    {
        tb_data_error(check, node, "expected an actor's path of IDs", node->text);
    }
}

/* Whether a value of a field that may be required holds nothing. */
static bool tb_data_empty(const tb_data_node *node)
{
    switch (node->shape)
    {
    case TB_DATA_STRING:
        return node->length == 0;
    case TB_DATA_ARRAY:
    case TB_DATA_OBJECT:
        return node->count == 0;
    case TB_DATA_NULL:
        return true;
    case TB_DATA_BOOL:
    case TB_DATA_NUMBER:
        break;
    }
    return false;
}

static void tb_data_check_requirement(tb_data_check *check, const tb_data_node *node,
                                      const tb_data_field *field)
{
    const tb_data_requirement requirement = field->info.requirement;

    if (requirement == TB_DATA_OPTIONAL || !tb_data_empty(node))
    {
        return;
    }
    if (requirement == TB_DATA_REQUIRED_TO_EXPORT && check->stage == TB_DATA_STAGE_RUN)
    {
        return;
    }
    tb_data_report(check, check->stage == TB_DATA_STAGE_EDIT ? TB_DATA_WARNING : TB_DATA_ERROR,
                   node, NULL,
                   requirement == TB_DATA_REQUIRED ? "missing required value"
                                                   : "missing value required to export",
                   NULL);
}

/* A component's key, `light` or `light#rim`, split into its type's name. */
static bool tb_data_component_key(const char *key, char *type, size_t capacity)
{
    const size_t length = tb_str_length(key);
    const size_t hash = tb_data_find_char(key, 0, length, '#');

    if (hash == 0 || hash >= capacity)
    {
        return false;
    }
    memcpy(type, key, hash);
    type[hash] = '\0';
    if (!tb_data_valid_type_name(type))
    {
        return false;
    }
    return hash == length || tb_data_is_id(key + hash + 1);
}

static void tb_data_check_components(tb_data_check *check, tb_data_node *node)
{
    char name[TB_DATA_MOST_NAME] = {0};

    if (node->shape != TB_DATA_OBJECT)
    {
        tb_data_error(check, node, "expected an object", NULL);
        return;
    }
    for (size_t index = 0; index < node->count; index++)
    {
        tb_data_node *const member = node->items[index];
        const tb_data_type *type = NULL;

        if (!tb_data_component_key(node->keys[index], name, sizeof(name)))
        {
            tb_data_error(check, member, "expected a component's type, or type#name",
                          node->keys[index]);
            continue;
        }
        type = tb_data_find_type(check->registry, name);
        if (type == NULL)
        {
            /* Kept as written, and written back unchanged. */
            member->field = NULL;
            member->type = NULL;
            tb_data_report(check, TB_DATA_WARNING, member, NULL,
                           "a component type not registered; kept as written", name);
            continue;
        }
        if (type->info.role != TB_DATA_ROLE_COMPONENT)
        {
            tb_data_error(check, member, "not a component type", name);
            continue;
        }
        if (member->shape != TB_DATA_OBJECT)
        {
            tb_data_error(check, member, "expected an object", NULL);
            continue;
        }
        tb_data_check_struct(check, member, type);
    }
}

static void tb_data_check_container(tb_data_check *check, tb_data_node *node,
                                    const tb_data_field *field)
{
    const tb_data_type *type = NULL;

    switch (field->info.kind)
    {
    case TB_DATA_KIND_LIST:
        if (node->shape != TB_DATA_ARRAY)
        {
            tb_data_error(check, node, "expected an array", NULL);
            return;
        }
        for (size_t index = 0; index < node->count; index++)
        {
            tb_data_check_value(check, node->items[index], field->element);
        }
        return;
    case TB_DATA_KIND_MAP:
        if (node->shape != TB_DATA_OBJECT)
        {
            tb_data_error(check, node, "expected an object", NULL);
            return;
        }
        for (size_t index = 0; index < node->count; index++)
        {
            if ((field->info.flags & TB_DATA_FIELD_ID_KEYS) != 0 &&
                !tb_data_is_id(node->keys[index]))
            {
                tb_data_error(check, node->items[index], "a key that is not an ID",
                              node->keys[index]);
            }
            tb_data_check_value(check, node->items[index], field->element);
        }
        return;
    case TB_DATA_KIND_STRUCT:
        if (node->shape != TB_DATA_OBJECT)
        {
            tb_data_error(check, node, "expected an object", NULL);
            return;
        }
        type = tb_data_find_type(check->registry, field->info.type);
        if (type == NULL)
        {
            tb_data_error(check, node, "a type not registered", field->info.type);
            return;
        }
        if (type->info.role != TB_DATA_ROLE_STRUCT)
        {
            tb_data_error(check, node, "not a struct type", field->info.type);
            return;
        }
        tb_data_check_struct(check, node, type);
        return;
    case TB_DATA_KIND_COMPONENTS:
        tb_data_check_components(check, node);
        return;
    case TB_DATA_KIND_BOOL:
    case TB_DATA_KIND_INT:
    case TB_DATA_KIND_FLOAT:
    case TB_DATA_KIND_STRING:
    case TB_DATA_KIND_ENUM:
    case TB_DATA_KIND_VEC2:
    case TB_DATA_KIND_VEC3:
    case TB_DATA_KIND_VEC4:
    case TB_DATA_KIND_COLOR:
    case TB_DATA_KIND_RESOURCE:
    case TB_DATA_KIND_SCENE:
    case TB_DATA_KIND_ACTOR:
    case TB_DATA_KIND_ANY:
        break;
    }
}

void tb_data_check_value(tb_data_check *check, tb_data_node *node, const tb_data_field *field)
{
    const tb_data_field_info *const info = &field->info;

    node->field = field;
    node->type = NULL;
    switch (info->kind)
    {
    case TB_DATA_KIND_BOOL:
        if (node->shape != TB_DATA_BOOL)
        {
            tb_data_error(check, node, "expected true or false", NULL);
        }
        break;
    case TB_DATA_KIND_INT:
        if (node->shape != TB_DATA_NUMBER || !node->integral)
        {
            tb_data_error(check, node, "expected an integer", NULL);
            break;
        }
        tb_data_check_range(check, node, info, (double)node->integer);
        break;
    case TB_DATA_KIND_FLOAT:
        if (node->shape != TB_DATA_NUMBER || !isfinite(node->number))
        {
            tb_data_error(check, node, "expected a number", NULL);
            break;
        }
        tb_data_check_range(check, node, info, node->number);
        break;
    case TB_DATA_KIND_STRING:
        if (node->shape != TB_DATA_STRING)
        {
            tb_data_error(check, node, "expected a string", NULL);
        }
        break;
    case TB_DATA_KIND_ENUM:
        tb_data_check_enum(check, node, info);
        break;
    case TB_DATA_KIND_VEC2:
        tb_data_check_vector(check, node, info, 2);
        break;
    case TB_DATA_KIND_VEC3:
        tb_data_check_vector(check, node, info, 3);
        break;
    case TB_DATA_KIND_VEC4:
    case TB_DATA_KIND_COLOR:
        tb_data_check_vector(check, node, info, 4);
        break;
    case TB_DATA_KIND_RESOURCE:
    case TB_DATA_KIND_SCENE:
        tb_data_check_reference(check, node, info->kind);
        break;
    case TB_DATA_KIND_ACTOR:
        tb_data_check_actor(check, node);
        break;
    case TB_DATA_KIND_LIST:
    case TB_DATA_KIND_MAP:
    case TB_DATA_KIND_STRUCT:
    case TB_DATA_KIND_COMPONENTS:
        if (check->depth >= TB_DATA_MOST_DEPTH)
        {
            tb_data_error(check, node, "nested too deep", NULL);
            break;
        }
        check->depth++;
        tb_data_check_container(check, node, field);
        check->depth--;
        break;
    case TB_DATA_KIND_ANY:
        break;
    }
    tb_data_check_requirement(check, node, field);
}

static const tb_data_field *tb_data_field_named(const tb_data_type *type, const char *name)
{
    for (size_t index = 0; index < type->field_count; index++)
    {
        if (tb_str_equal(type->fields[index]->info.name, name))
        {
            return type->fields[index];
        }
    }
    return NULL;
}

void tb_data_check_struct(tb_data_check *check, tb_data_node *object, const tb_data_type *type)
{
    TB_ASSERT(object->shape == TB_DATA_OBJECT);
    object->type = type;
    for (size_t index = 0; index < object->count; index++)
    {
        if (tb_data_field_named(type, object->keys[index]) == NULL)
        {
            tb_data_error(check, object->items[index], "unknown key", object->keys[index]);
        }
    }
    for (size_t index = 0; index < type->field_count; index++)
    {
        const tb_data_field *const field = type->fields[index];
        tb_data_node *member = tb_data_get(object, field->info.name);
        if (member == NULL)
        {
            member = tb_data_put(object, field->info.name);
            if (field->default_value != NULL)
            {
                tb_data_node *const copy =
                    tb_data_node_copy(check->document, object, field->default_value);
                tb_data_move(copy, member);
            }
            else
            {
                tb_data_set_object(member);
            }
            member->defaulted = true;
        }
        tb_data_check_value(check, member, field);
    }
    if (type->info.check != NULL)
    {
        type->info.check(check, object, type->info.check_context);
    }
}

void tb_data_check_as(tb_data_check *check, tb_data_node *object, const tb_data_type *type)
{
    TB_ASSERT(check != NULL && object != NULL && type != NULL);
    TB_ASSERT(object->document == check->document);
    if (object->shape != TB_DATA_OBJECT)
    {
        tb_data_error(check, object, "expected an object", NULL);
        return;
    }
    if (check->depth >= TB_DATA_MOST_DEPTH)
    {
        tb_data_error(check, object, "nested too deep", NULL);
        return;
    }
    check->depth++;
    tb_data_check_struct(check, object, type);
    check->depth--;
}

/* ---------------------------------------------------------------------------
 * Loading.
 * ------------------------------------------------------------------------- */

static tb_data_check tb_data_check_make(tb_data_document *document,
                                        const tb_data_load_options *options,
                                        tb_data_diagnostics *diagnostics)
{
    return TB_LITERAL(tb_data_check){.registry = document->registry,
                                     .document = document,
                                     .stage = options->stage,
                                     .vfs = options->vfs,
                                     .diagnostics = diagnostics};
}

/* The root type of a document's format. */
static const tb_data_type *tb_data_root_type(tb_data_check *check)
{
    const tb_data_format *const format =
        tb_data_find_format(check->registry, check->document->format);
    const tb_data_type *type = NULL;

    TB_ASSERT(format != NULL);
    type = tb_data_find_type(check->registry, format->info.root_type);
    if (type == NULL || type->info.role != TB_DATA_ROLE_STRUCT)
    {
        tb_data_error(check, check->document->root, "the format's root type is not registered",
                      format->info.root_type);
        return NULL;
    }
    return type;
}

/* The format and version of a file, taken out of its root; false when the
 * file cannot be checked further. */
static bool tb_data_read_header(tb_data_check *check, const tb_data_load_options *options,
                                const tb_data_format **format)
{
    tb_data_document *const document = check->document;
    tb_data_node *const root = document->root;
    const tb_data_node *name = NULL;
    const tb_data_node *version = NULL;

    if (root->shape != TB_DATA_OBJECT)
    {
        tb_data_error(check, root, "expected an object", NULL);
        return false;
    }
    name = tb_data_get(root, "format");
    version = tb_data_get(root, "version");
    if (name == NULL)
    {
        tb_data_report(check, TB_DATA_ERROR, root, "format", "missing format", NULL);
        return false;
    }
    if (name->shape != TB_DATA_STRING)
    {
        tb_data_error(check, name, "expected a string", NULL);
        return false;
    }
    *format = tb_data_find_format(check->registry, name->text);
    if (*format == NULL)
    {
        tb_data_error(check, name, "a format not registered", name->text);
        return false;
    }
    if (options->format != NULL && !tb_str_equal(options->format, name->text))
    {
        tb_data_error(check, name, "not the format expected", options->format);
        return false;
    }
    if (version == NULL)
    {
        tb_data_report(check, TB_DATA_ERROR, root, "version", "missing version", NULL);
        return false;
    }
    if (version->shape != TB_DATA_NUMBER || !version->integral || version->integer < 1)
    {
        tb_data_error(check, version, "expected a version, an integer from 1", NULL);
        return false;
    }
    if (version->integer > (*format)->info.version)
    {
        tb_data_error(check, version, "a version newer than this engine reads", NULL);
        return false;
    }
    document->format = tb_data_copy_text(document, name->text, name->length);
    document->file_version = version->integer;
    (void)tb_data_remove(root, "format");
    (void)tb_data_remove(root, "version");
    return true;
}

static bool tb_data_migrate(tb_data_check *check, const tb_data_format *format)
{
    tb_data_document *const document = check->document;

    for (int64_t version = document->file_version; version < format->info.version; version++)
    {
        const tb_data_migration *migration = NULL;
        for (size_t index = 0; index < format->migration_count; index++)
        {
            if (format->migrations[index].from == version)
            {
                migration = &format->migrations[index];
            }
        }
        if (migration == NULL)
        {
            tb_data_error(check, document->root, "no migration from the file's version", NULL);
            return false;
        }
        migration->function(check, document->root, migration->context);
        if (check->errors > 0)
        {
            return false;
        }
    }
    return true;
}

tb_data_result tb_data_load(const tb_data_registry *registry, const char *text, size_t length,
                            const tb_data_load_options *options, tb_data_document **document,
                            tb_data_diagnostics *diagnostics)
{
    const tb_data_load_options defaults = {0};
    const tb_data_load_options *const chosen = options != NULL ? options : &defaults;
    const tb_json_options json_options = {.max_depth = TB_DATA_MOST_DEPTH,
                                          .max_length = TB_DATA_MOST_BYTES};
    tb_arena *arena = NULL;
    const tb_json_value *json = NULL;
    tb_json_error json_error = TB_ZERO;
    tb_json_result parsed = TB_JSON_OK;
    tb_data_document *made = NULL;
    tb_data_check check = {0};
    const tb_data_format *format = NULL;
    const tb_data_type *root_type = NULL;
    tb_data_result result = TB_DATA_OK;

    TB_ASSERT(registry != NULL && document != NULL);
    TB_ASSERT(text != NULL || length == 0);
    *document = NULL;
    if (length > TB_DATA_MOST_BYTES)
    {
        tb_data_report_plain(diagnostics, TB_DATA_ERROR, chosen->file_name, 0, 0, "",
                             "a file too large to read", NULL);
        return TB_DATA_TOO_LARGE;
    }
    arena = tb_arena_create(0);
    parsed = tb_json_parse(text, length, &json_options, arena, &json, &json_error);
    if (parsed != TB_JSON_OK)
    {
        tb_data_report_plain(diagnostics, TB_DATA_ERROR, chosen->file_name, json_error.line,
                             json_error.column, "", json_error.reason, NULL);
        result = parsed == TB_JSON_TOO_DEEP || parsed == TB_JSON_TOO_LARGE ? TB_DATA_TOO_LARGE
                                                                           : TB_DATA_MALFORMED;
        goto cleanup;
    }
    made = tb_data_document_new(&registry->blocks, registry);
    made->text = tb_data_copy_text(made, text, length);
    made->text_length = length;
    if (chosen->file_name != NULL)
    {
        made->file_name =
            tb_data_copy_text(made, chosen->file_name, tb_str_length(chosen->file_name));
    }
    made->root = tb_data_node_from_json(made, json);
    check = tb_data_check_make(made, chosen, diagnostics);
    if (!tb_data_read_header(&check, chosen, &format) || !tb_data_migrate(&check, format))
    {
        result = TB_DATA_INVALID;
        goto cleanup;
    }
    root_type = tb_data_root_type(&check);
    if (root_type != NULL)
    {
        tb_data_check_struct(&check, made->root, root_type);
    }
    result = check.errors > 0 ? TB_DATA_INVALID : TB_DATA_OK;

cleanup:
    tb_arena_destroy(arena);
    if (result == TB_DATA_OK || (result == TB_DATA_INVALID && chosen->keep_on_error &&
                                 made != NULL && made->format != NULL))
    {
        *document = made;
    }
    else
    {
        tb_data_document_destroy(made);
    }
    return result;
}

tb_data_result tb_data_check_document(tb_data_document *document,
                                      const tb_data_load_options *options,
                                      tb_data_diagnostics *diagnostics)
{
    const tb_data_load_options defaults = {0};
    tb_data_check check = {0};
    const tb_data_type *root_type = NULL;

    TB_ASSERT(document != NULL && document->registry != NULL);
    check = tb_data_check_make(document, options != NULL ? options : &defaults, diagnostics);
    root_type = tb_data_root_type(&check);
    if (root_type != NULL)
    {
        if (document->root->shape != TB_DATA_OBJECT)
        {
            tb_data_set_object(document->root);
        }
        tb_data_check_struct(&check, document->root, root_type);
    }
    return check.errors > 0 ? TB_DATA_INVALID : TB_DATA_OK;
}

tb_data_result tb_data_document_create(const tb_data_registry *registry, const char *format_name,
                                       tb_data_document **document)
{
    const tb_data_format *format = NULL;
    tb_data_document *made = NULL;
    const tb_data_load_options options = {.stage = TB_DATA_STAGE_EDIT};

    TB_ASSERT(registry != NULL && format_name != NULL && document != NULL);
    *document = NULL;
    format = tb_data_find_format(registry, format_name);
    if (format == NULL)
    {
        return TB_DATA_NOT_FOUND;
    }
    if (tb_data_find_type(registry, format->info.root_type) == NULL)
    {
        return TB_DATA_INVALID;
    }
    made = tb_data_document_new(&registry->blocks, registry);
    made->format = tb_data_copy_text(made, format->info.name, tb_str_length(format->info.name));
    made->file_version = format->info.version;
    tb_data_set_object(made->root);
    /* A new document's missing values are the editor's to fill: no diagnostics. */
    (void)tb_data_check_document(made, &options, NULL);
    *document = made;
    return TB_DATA_OK;
}

tb_data_result tb_data_load_file(const tb_data_registry *registry, struct tb_vfs *vfs,
                                 const char *path, const tb_data_load_options *options,
                                 tb_data_document **document, tb_data_diagnostics *diagnostics)
{
    tb_data_load_options chosen = {0};
    tb_stream stream = {0};
    uint64_t size = 0;
    tb_vfs_result opened = TB_VFS_OK;
    char *text = NULL;
    tb_data_result result = TB_DATA_OK;

    TB_ASSERT(registry != NULL && vfs != NULL && path != NULL && document != NULL);
    *document = NULL;
    if (options != NULL)
    {
        chosen = *options;
    }
    if (chosen.file_name == NULL)
    {
        chosen.file_name = path;
    }
    opened = tb_vfs_open(vfs, path, tb_str_length(path), &registry->blocks.allocator, &stream);
    if (opened == TB_VFS_NOT_FOUND || opened == TB_VFS_NOT_A_FILE || opened == TB_VFS_INVALID)
    {
        tb_data_report_plain(diagnostics, TB_DATA_ERROR, chosen.file_name, 0, 0, "", "no such file",
                             NULL);
        return TB_DATA_NOT_FOUND;
    }
    if (opened != TB_VFS_OK)
    {
        tb_data_report_plain(diagnostics, TB_DATA_ERROR, chosen.file_name, 0, 0, "",
                             tb_vfs_result_name(opened), NULL);
        return TB_DATA_INPUT_FAILED;
    }
    if (tb_stream_size(&stream, &size) != TB_STREAM_OK)
    {
        tb_data_report_plain(diagnostics, TB_DATA_ERROR, chosen.file_name, 0, 0, "",
                             "the file's size could not be read", NULL);
        result = TB_DATA_INPUT_FAILED;
        goto cleanup;
    }
    if (size > TB_DATA_MOST_BYTES)
    {
        tb_data_report_plain(diagnostics, TB_DATA_ERROR, chosen.file_name, 0, 0, "",
                             "a file too large to read", NULL);
        result = TB_DATA_TOO_LARGE;
        goto cleanup;
    }
    text = (char *)tb_blocks_alloc(&registry->blocks, (size_t)size + 1);
    if (tb_stream_read_exact(&stream, text, (size_t)size) != TB_STREAM_OK)
    {
        tb_data_report_plain(diagnostics, TB_DATA_ERROR, chosen.file_name, 0, 0, "",
                             "the file could not be read", NULL);
        result = TB_DATA_INPUT_FAILED;
        goto cleanup;
    }
    result = tb_data_load(registry, text, (size_t)size, &chosen, document, diagnostics);

cleanup:
    tb_blocks_free(&registry->blocks, text);
    (void)tb_stream_close(&stream);
    return result;
}
