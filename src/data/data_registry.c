/* The type registry: types and their fields, formats and their migrations.
 *
 * Every string a registration gives is copied. A type keeps its strings, its
 * fields and its fields' defaults in a document of its own, so a type that
 * is removed, as a script's are when it reloads, takes all of it away. */
#include "data_internal.h"

#include "badger/assert.h"
#include "badger/memory.h"
#include "badger/random.h"
#include "badger/size.h"
#include "badger/str.h"
#include "badger/utf8.h"

#include <math.h>
#include <string.h>

/* Bytes of an ID at most. */
#define TB_DATA_MOST_ID 64u

tb_data_registry *tb_data_registry_create(const tb_allocator *allocator)
{
    const tb_blocks blocks = tb_blocks_make(allocator);
    tb_data_registry *const registry =
        (tb_data_registry *)tb_blocks_calloc(&blocks, 1, sizeof(tb_data_registry));

    registry->blocks = blocks;
    return registry;
}

const tb_blocks *tb_data_registry_blocks(const tb_data_registry *registry)
{
    return &registry->blocks;
}

static void tb_data_type_destroy(tb_data_type *type)
{
    const tb_blocks *const blocks = &type->registry->blocks;

    tb_blocks_free(blocks, type->fields);
    tb_data_document_destroy(type->defaults);
    tb_blocks_free(blocks, type);
}

static void tb_data_format_destroy(const tb_blocks *blocks, tb_data_format *format)
{
    tb_blocks_free(blocks, format->name);
    tb_blocks_free(blocks, format->root_type);
    tb_blocks_free(blocks, format->doc);
    tb_blocks_free(blocks, format->migrations);
    tb_blocks_free(blocks, format);
}

void tb_data_registry_destroy(tb_data_registry *registry)
{
    if (registry == NULL)
    {
        return;
    }
    for (size_t index = 0; index < registry->type_count; index++)
    {
        tb_data_type_destroy(registry->types[index]);
    }
    for (size_t index = 0; index < registry->format_count; index++)
    {
        tb_data_format_destroy(&registry->blocks, registry->formats[index]);
    }
    tb_blocks_free(&registry->blocks, registry->types);
    tb_blocks_free(&registry->blocks, registry->formats);
    /* The registry is itself a block of its memory: a copy outlives it. */
    const tb_blocks blocks = registry->blocks;
    tb_blocks_free(&blocks, registry);
}

tb_data_result tb_data_register_engine(tb_data_registry *registry)
{
    tb_data_result result = TB_DATA_OK;

    TB_ASSERT(registry != NULL);
    result = tb_data_register_components(registry);
    if (result != TB_DATA_OK)
    {
        return result;
    }
    result = tb_data_register_project(registry);
    if (result != TB_DATA_OK)
    {
        return result;
    }
    return tb_data_register_scene(registry);
}

/* ---------------------------------------------------------------------------
 * Names.
 * ------------------------------------------------------------------------- */

static bool tb_data_is_letter(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

static bool tb_data_is_digit(char c)
{
    return c >= '0' && c <= '9';
}

bool tb_data_valid_type_name(const char *name)
{
    size_t length = 0;

    if (name == NULL || !tb_data_is_letter(name[0]))
    {
        return false;
    }
    length = tb_str_length(name);
    if (length >= TB_DATA_MOST_NAME)
    {
        return false;
    }
    for (size_t index = 0; index < length; index++)
    {
        const char c = name[index];
        if (!tb_data_is_letter(c) && !tb_data_is_digit(c) && c != '_' && c != '.' && c != ':')
        {
            return false;
        }
    }
    return true;
}

bool tb_data_valid_field_name(const char *name)
{
    size_t length = 0;

    if (name == NULL || name[0] < 'a' || name[0] > 'z')
    {
        return false;
    }
    length = tb_str_length(name);
    if (length >= TB_DATA_MOST_NAME)
    {
        return false;
    }
    for (size_t index = 0; index < length; index++)
    {
        const char c = name[index];
        if ((c < 'a' || c > 'z') && !tb_data_is_digit(c) && c != '_')
        {
            return false;
        }
    }
    return true;
}

bool tb_data_is_id(const char *text)
{
    size_t length = 0;

    TB_ASSERT(text != NULL);
    length = tb_str_length(text);
    if (length == 0 || length > TB_DATA_MOST_ID)
    {
        return false;
    }
    for (size_t index = 0; index < length; index++)
    {
        const char c = text[index];
        if (!tb_data_is_letter(c) && !tb_data_is_digit(c) && c != '_' && c != '-')
        {
            return false;
        }
    }
    return true;
}

bool tb_data_make_id(char buffer[TB_DATA_ID_LENGTH + 1])
{
    /* Crockford's base 32: no i, l, o or u, which are read for others. */
    static const char alphabet[] = "0123456789abcdefghjkmnpqrstvwxyz";
    unsigned char bytes[TB_DATA_ID_LENGTH] = {0};

    TB_ASSERT(buffer != NULL);
    if (!tb_random_bytes(bytes, sizeof(bytes)))
    {
        return false;
    }
    for (size_t index = 0; index < TB_DATA_ID_LENGTH; index++)
    {
        buffer[index] = alphabet[bytes[index] & 31u];
    }
    buffer[TB_DATA_ID_LENGTH] = '\0';
    return true;
}

const char *tb_data_kind_name(tb_data_kind kind)
{
    switch (kind)
    {
    case TB_DATA_KIND_BOOL:
        return "bool";
    case TB_DATA_KIND_INT:
        return "int";
    case TB_DATA_KIND_FLOAT:
        return "float";
    case TB_DATA_KIND_STRING:
        return "string";
    case TB_DATA_KIND_ENUM:
        return "enum";
    case TB_DATA_KIND_VEC2:
        return "vec2";
    case TB_DATA_KIND_VEC3:
        return "vec3";
    case TB_DATA_KIND_VEC4:
        return "vec4";
    case TB_DATA_KIND_COLOR:
        return "color";
    case TB_DATA_KIND_RESOURCE:
        return "resource";
    case TB_DATA_KIND_SCENE:
        return "scene";
    case TB_DATA_KIND_ACTOR:
        return "actor";
    case TB_DATA_KIND_LIST:
        return "list";
    case TB_DATA_KIND_MAP:
        return "map";
    case TB_DATA_KIND_STRUCT:
        return "struct";
    case TB_DATA_KIND_COMPONENTS:
        return "components";
    case TB_DATA_KIND_ANY:
        return "any";
    }
    return "unknown";
}

const char *tb_data_result_name(tb_data_result result)
{
    switch (result)
    {
    case TB_DATA_OK:
        return "ok";
    case TB_DATA_INVALID:
        return "invalid argument";
    case TB_DATA_DUPLICATE:
        return "already registered";
    case TB_DATA_NOT_FOUND:
        return "not found";
    case TB_DATA_MALFORMED:
        return "malformed data";
    case TB_DATA_TOO_LARGE:
        return "too large";
    case TB_DATA_INPUT_FAILED:
        return "input failed";
    case TB_DATA_OUTPUT_FAILED:
        return "output failed";
    }
    return "unknown result";
}

/* An optional text that schemas and files can hold: NULL or UTF-8. */
static bool tb_data_valid_text(const char *text)
{
    size_t error = 0;

    return text == NULL || tb_utf8_validate(text, tb_str_length(text), &error);
}

/* ---------------------------------------------------------------------------
 * Types.
 * ------------------------------------------------------------------------- */

/* Where a type of the name is, or would be, among the registry's. */
static size_t tb_data_type_slot(const tb_data_registry *registry, const char *name, bool *found)
{
    size_t low = 0;
    size_t high = registry->type_count;

    *found = false;
    while (low < high)
    {
        const size_t middle = low + (high - low) / 2;
        const int order = tb_str_compare(registry->types[middle]->info.name, name);
        if (order == 0)
        {
            *found = true;
            return middle;
        }
        if (order < 0)
        {
            low = middle + 1;
        }
        else
        {
            high = middle;
        }
    }
    return low;
}

const tb_data_type *tb_data_find_type(const tb_data_registry *registry, const char *name)
{
    bool found = false;
    size_t slot = 0;

    TB_ASSERT(registry != NULL && name != NULL);
    slot = tb_data_type_slot(registry, name, &found);
    return found ? registry->types[slot] : NULL;
}

size_t tb_data_type_count(const tb_data_registry *registry)
{
    TB_ASSERT(registry != NULL);
    return registry->type_count;
}

const tb_data_type *tb_data_type_at(const tb_data_registry *registry, size_t index)
{
    TB_ASSERT(registry != NULL && index < registry->type_count);
    return registry->types[index];
}

void tb_data_type_describe(const tb_data_type *type, tb_data_type_info *info)
{
    TB_ASSERT(type != NULL && info != NULL);
    *info = type->info;
}

size_t tb_data_field_count(const tb_data_type *type)
{
    TB_ASSERT(type != NULL);
    return type->field_count;
}

void tb_data_field_describe(const tb_data_type *type, size_t index, tb_data_field_info *info)
{
    TB_ASSERT(type != NULL && info != NULL && index < type->field_count);
    *info = type->fields[index]->info;
}

/* A copy of an optional string in a type's arena; NULL stays NULL. */
static const char *tb_data_type_copy(tb_data_type *type, const char *text)
{
    if (text == NULL)
    {
        return NULL;
    }
    return tb_data_copy_text(type->defaults, text, tb_str_length(text));
}

tb_data_result tb_data_define_type(tb_data_registry *registry, const tb_data_type_info *info,
                                   tb_data_type **type)
{
    bool found = false;
    size_t slot = 0;
    tb_data_type *made = NULL;

    TB_ASSERT(registry != NULL && info != NULL);
    if (!tb_data_valid_type_name(info->name) ||
        (info->role != TB_DATA_ROLE_STRUCT && info->role != TB_DATA_ROLE_COMPONENT) ||
        (info->order_field != NULL && !tb_data_valid_field_name(info->order_field)) ||
        !tb_data_valid_text(info->doc) || !tb_data_valid_text(info->origin))
    {
        return TB_DATA_INVALID;
    }
    slot = tb_data_type_slot(registry, info->name, &found);
    if (found)
    {
        return TB_DATA_DUPLICATE;
    }
    made = (tb_data_type *)tb_blocks_calloc(&registry->blocks, 1, sizeof(tb_data_type));
    made->registry = registry;
    made->defaults = tb_data_document_new(&registry->blocks, NULL);
    made->info = TB_LITERAL(tb_data_type_info){
        .name = tb_data_type_copy(made, info->name),
        .role = info->role,
        .doc = tb_data_type_copy(made, info->doc),
        .origin = tb_data_type_copy(made, info->origin != NULL ? info->origin : "engine"),
        .order_field = tb_data_type_copy(made, info->order_field),
        .check = info->check,
        .check_context = info->check_context,
    };
    if (registry->type_count == registry->type_capacity)
    {
        size_t capacity = 0;
        if (!tb_size_grow(registry->type_capacity, registry->type_count + 1, sizeof(tb_data_type *),
                          &capacity))
        {
            tb_data_type_destroy(made);
            return TB_DATA_TOO_LARGE;
        }
        registry->types = (tb_data_type **)tb_blocks_realloc_array(
            &registry->blocks, registry->types, capacity, sizeof(tb_data_type *));
        registry->type_capacity = capacity;
    }
    memmove(registry->types + slot + 1, registry->types + slot,
            (registry->type_count - slot) * sizeof(tb_data_type *));
    registry->types[slot] = made;
    registry->type_count++;
    if (type != NULL)
    {
        *type = made;
    }
    return TB_DATA_OK;
}

tb_data_result tb_data_remove_type(tb_data_registry *registry, const char *name)
{
    bool found = false;
    size_t slot = 0;

    TB_ASSERT(registry != NULL && name != NULL);
    slot = tb_data_type_slot(registry, name, &found);
    if (!found)
    {
        return TB_DATA_NOT_FOUND;
    }
    tb_data_type_destroy(registry->types[slot]);
    memmove(registry->types + slot, registry->types + slot + 1,
            (registry->type_count - slot - 1) * sizeof(tb_data_type *));
    registry->type_count--;
    return TB_DATA_OK;
}

/* ---------------------------------------------------------------------------
 * Fields: what each kind allows, and defaults.
 * ------------------------------------------------------------------------- */

static size_t tb_data_vector_length(tb_data_kind kind)
{
    switch (kind)
    {
    case TB_DATA_KIND_VEC2:
        return 2;
    case TB_DATA_KIND_VEC3:
        return 3;
    case TB_DATA_KIND_VEC4:
    case TB_DATA_KIND_COLOR:
        return 4;
    case TB_DATA_KIND_BOOL:
    case TB_DATA_KIND_INT:
    case TB_DATA_KIND_FLOAT:
    case TB_DATA_KIND_STRING:
    case TB_DATA_KIND_ENUM:
    case TB_DATA_KIND_RESOURCE:
    case TB_DATA_KIND_SCENE:
    case TB_DATA_KIND_ACTOR:
    case TB_DATA_KIND_LIST:
    case TB_DATA_KIND_MAP:
    case TB_DATA_KIND_STRUCT:
    case TB_DATA_KIND_COMPONENTS:
    case TB_DATA_KIND_ANY:
        break;
    }
    return 0;
}

static bool tb_data_kind_in_range(tb_data_kind kind)
{
    return kind >= TB_DATA_KIND_BOOL && kind <= TB_DATA_KIND_ANY;
}

static bool tb_data_kind_has_numbers(tb_data_kind kind)
{
    return kind == TB_DATA_KIND_INT || kind == TB_DATA_KIND_FLOAT ||
           tb_data_vector_length(kind) > 0;
}

/* Kinds whose value may be empty, and so may be required. */
static bool tb_data_kind_can_be_empty(tb_data_kind kind)
{
    return kind == TB_DATA_KIND_STRING || kind == TB_DATA_KIND_RESOURCE ||
           kind == TB_DATA_KIND_SCENE || kind == TB_DATA_KIND_ACTOR || kind == TB_DATA_KIND_LIST ||
           kind == TB_DATA_KIND_MAP || kind == TB_DATA_KIND_COMPONENTS;
}

static bool tb_data_in_range(const tb_data_field_info *info, double value)
{
    if (!isfinite(value))
    {
        return false;
    }
    if ((info->flags & TB_DATA_FIELD_MINIMUM) != 0)
    {
        if (value < info->minimum)
        {
            return false;
        }
        if ((info->flags & TB_DATA_FIELD_EXCLUSIVE_MINIMUM) != 0 && value == info->minimum)
        {
            return false;
        }
    }
    return (info->flags & TB_DATA_FIELD_MAXIMUM) == 0 || value <= info->maximum;
}

/* Whether a value is of a scalar or vector kind, in the field's range and choices. */
static bool tb_data_default_fits(const tb_data_field_info *info, const tb_data_node *value)
{
    const size_t vector = tb_data_vector_length(info->kind);

    if (vector > 0)
    {
        if (value->shape != TB_DATA_ARRAY || value->count != vector)
        {
            return false;
        }
        for (size_t index = 0; index < vector; index++)
        {
            if (value->items[index]->shape != TB_DATA_NUMBER ||
                !tb_data_in_range(info, value->items[index]->number))
            {
                return false;
            }
        }
        return true;
    }
    switch (info->kind)
    {
    case TB_DATA_KIND_BOOL:
        return value->shape == TB_DATA_BOOL;
    case TB_DATA_KIND_INT:
        return value->shape == TB_DATA_NUMBER && value->integral &&
               tb_data_in_range(info, (double)value->integer);
    case TB_DATA_KIND_FLOAT:
        return value->shape == TB_DATA_NUMBER && tb_data_in_range(info, value->number);
    case TB_DATA_KIND_ENUM:
        if (value->shape != TB_DATA_STRING)
        {
            return false;
        }
        for (size_t index = 0; index < info->choice_count; index++)
        {
            if (tb_str_equal(info->choices[index], value->text))
            {
                return true;
            }
        }
        return false;
    case TB_DATA_KIND_STRING:
    case TB_DATA_KIND_RESOURCE:
    case TB_DATA_KIND_SCENE:
    case TB_DATA_KIND_ACTOR:
        return value->shape == TB_DATA_STRING;
    case TB_DATA_KIND_LIST:
        return value->shape == TB_DATA_ARRAY;
    case TB_DATA_KIND_MAP:
    case TB_DATA_KIND_STRUCT:
    case TB_DATA_KIND_COMPONENTS:
        return value->shape == TB_DATA_OBJECT;
    case TB_DATA_KIND_ANY:
        return true;
    case TB_DATA_KIND_VEC2:
    case TB_DATA_KIND_VEC3:
    case TB_DATA_KIND_VEC4:
    case TB_DATA_KIND_COLOR:
        break;
    }
    return false;
}

/* The kind's own default: NULL for a struct, whose default is its fields'. */
static tb_data_node *tb_data_kind_default(tb_data_type *type, const tb_data_field_info *info)
{
    tb_data_node *const value = tb_data_node_new(type->defaults, NULL);
    const size_t vector = tb_data_vector_length(info->kind);

    if (vector > 0)
    {
        const double white[4] = {1.0, 1.0, 1.0, 1.0};
        const double zeros[4] = {0.0, 0.0, 0.0, 0.0};
        tb_data_set_floats(value, info->kind == TB_DATA_KIND_COLOR ? white : zeros, vector);
        return value;
    }
    switch (info->kind)
    {
    case TB_DATA_KIND_BOOL:
        tb_data_set_bool(value, false);
        break;
    case TB_DATA_KIND_INT:
        tb_data_set_int(value, 0);
        break;
    case TB_DATA_KIND_FLOAT:
        tb_data_set_float(value, 0.0);
        break;
    case TB_DATA_KIND_ENUM:
        tb_data_set_string(value, info->choices[0], tb_str_length(info->choices[0]));
        break;
    case TB_DATA_KIND_STRING:
    case TB_DATA_KIND_RESOURCE:
    case TB_DATA_KIND_SCENE:
    case TB_DATA_KIND_ACTOR:
        tb_data_set_string(value, "", 0);
        break;
    case TB_DATA_KIND_LIST:
        tb_data_set_array(value);
        break;
    case TB_DATA_KIND_MAP:
    case TB_DATA_KIND_COMPONENTS:
        tb_data_set_object(value);
        break;
    case TB_DATA_KIND_STRUCT:
        return NULL;
    case TB_DATA_KIND_ANY:
    case TB_DATA_KIND_VEC2:
    case TB_DATA_KIND_VEC3:
    case TB_DATA_KIND_VEC4:
    case TB_DATA_KIND_COLOR:
        break;
    }
    return value;
}

/* A default's JSON as nodes of the type's; NULL when it is not JSON. */
static tb_data_node *tb_data_parse_default(tb_data_type *type, const char *json)
{
    tb_arena *const arena = tb_arena_create(0);
    const tb_json_value *root = NULL;
    tb_data_node *value = NULL;

    if (tb_json_parse(json, tb_str_length(json), NULL, arena, &root, NULL) == TB_JSON_OK)
    {
        value = tb_data_node_from_json(type->defaults, root);
        value->located = false;
    }
    tb_arena_destroy(arena);
    return value;
}

/* Whether a field's description holds together, before anything is copied. */
static bool tb_data_field_valid(const tb_data_field_info *info)
{
    const bool container = info->kind == TB_DATA_KIND_LIST || info->kind == TB_DATA_KIND_MAP;
    const tb_data_kind described = container ? info->element_kind : info->kind;
    const bool ranged = (info->flags & (TB_DATA_FIELD_MINIMUM | TB_DATA_FIELD_MAXIMUM)) != 0;
    const unsigned known = TB_DATA_FIELD_MINIMUM | TB_DATA_FIELD_MAXIMUM |
                           TB_DATA_FIELD_EXCLUSIVE_MINIMUM | TB_DATA_FIELD_ID_KEYS;

    if (!tb_data_valid_field_name(info->name) || !tb_data_kind_in_range(info->kind) ||
        (info->flags & ~known) != 0 || !tb_data_valid_text(info->doc) ||
        !tb_data_valid_text(info->resource))
    {
        return false;
    }
    if (container &&
        (!tb_data_kind_in_range(info->element_kind) || info->element_kind == TB_DATA_KIND_LIST ||
         info->element_kind == TB_DATA_KIND_MAP || info->element_kind == TB_DATA_KIND_COMPONENTS))
    {
        return false;
    }
    if (info->requirement != TB_DATA_OPTIONAL &&
        (!tb_data_kind_can_be_empty(info->kind) ||
         (info->requirement != TB_DATA_REQUIRED &&
          info->requirement != TB_DATA_REQUIRED_TO_EXPORT)))
    {
        return false;
    }
    if (ranged && !tb_data_kind_has_numbers(described))
    {
        return false;
    }
    if ((info->flags & TB_DATA_FIELD_ID_KEYS) != 0 && info->kind != TB_DATA_KIND_MAP)
    {
        return false;
    }
    if (ranged && (!isfinite(info->minimum) || !isfinite(info->maximum)))
    {
        return false;
    }
    if (described == TB_DATA_KIND_ENUM)
    {
        if (info->choices == NULL || info->choice_count == 0)
        {
            return false;
        }
        for (size_t index = 0; index < info->choice_count; index++)
        {
            if (info->choices[index] == NULL || !tb_data_valid_text(info->choices[index]))
            {
                return false;
            }
        }
    }
    return described != TB_DATA_KIND_STRUCT || tb_data_valid_type_name(info->type);
}

/* The field's info with every string copied into the type's arena. */
static tb_data_field_info tb_data_field_copy(tb_data_type *type, const tb_data_field_info *info)
{
    tb_data_field_info copy = *info;
    const bool container = info->kind == TB_DATA_KIND_LIST || info->kind == TB_DATA_KIND_MAP;
    const tb_data_kind described = container ? info->element_kind : info->kind;

    copy.name = tb_data_type_copy(type, info->name);
    copy.doc = tb_data_type_copy(type, info->doc);
    copy.default_json = tb_data_type_copy(type, info->default_json);
    copy.type = described == TB_DATA_KIND_STRUCT ? tb_data_type_copy(type, info->type) : NULL;
    copy.resource = tb_data_type_copy(type, info->resource);
    if (described == TB_DATA_KIND_ENUM)
    {
        const char **choices =
            TB_ARENA_NEW_ARRAY(type->defaults->arena, const char *, info->choice_count);
        for (size_t index = 0; index < info->choice_count; index++)
        {
            choices[index] = tb_data_type_copy(type, info->choices[index]);
        }
        copy.choices = choices;
    }
    else
    {
        copy.choices = NULL;
        copy.choice_count = 0;
    }
    if (!container)
    {
        copy.element_kind = TB_DATA_KIND_BOOL;
    }
    return copy;
}

tb_data_result tb_data_add_field(tb_data_type *type, const tb_data_field_info *info)
{
    tb_data_field *field = NULL;
    tb_data_node *value = NULL;
    bool container = false;

    TB_ASSERT(type != NULL && info != NULL);
    if (!tb_data_field_valid(info))
    {
        return TB_DATA_INVALID;
    }
    for (size_t index = 0; index < type->field_count; index++)
    {
        if (tb_str_equal(type->fields[index]->info.name, info->name))
        {
            return TB_DATA_DUPLICATE;
        }
    }
    container = info->kind == TB_DATA_KIND_LIST || info->kind == TB_DATA_KIND_MAP;
    if (info->default_json != NULL)
    {
        value = tb_data_parse_default(type, info->default_json);
        if (value == NULL)
        {
            return TB_DATA_INVALID;
        }
        if (!container && !tb_data_default_fits(info, value))
        {
            return TB_DATA_INVALID;
        }
        if (container &&
            !tb_data_default_fits(TB_TEMPORARY(tb_data_field_info, .kind = info->kind), value))
        {
            return TB_DATA_INVALID;
        }
    }
    field = TB_ARENA_NEW(type->defaults->arena, tb_data_field);
    field->info = tb_data_field_copy(type, info);
    field->default_value = value != NULL ? value : tb_data_kind_default(type, &field->info);
    if (container)
    {
        tb_data_field *const element = TB_ARENA_NEW(type->defaults->arena, tb_data_field);
        element->info = field->info;
        element->info.kind = info->element_kind;
        element->info.requirement = TB_DATA_OPTIONAL;
        element->info.default_json = NULL;
        element->info.flags = field->info.flags & ~(unsigned)TB_DATA_FIELD_ID_KEYS;
        element->default_value = tb_data_kind_default(type, &element->info);
        field->element = element;
    }
    if (type->field_count == type->field_capacity)
    {
        size_t capacity = 0;
        if (!tb_size_grow(type->field_capacity, type->field_count + 1, sizeof(tb_data_field *),
                          &capacity))
        {
            return TB_DATA_TOO_LARGE;
        }
        type->fields = (tb_data_field **)tb_blocks_realloc_array(
            &type->registry->blocks, type->fields, capacity, sizeof(tb_data_field *));
        type->field_capacity = capacity;
    }
    type->fields[type->field_count] = field;
    type->field_count++;
    return TB_DATA_OK;
}

/* ---------------------------------------------------------------------------
 * Formats and migrations.
 * ------------------------------------------------------------------------- */

/* The registry's format of a name, to change; NULL when there is none. */
static tb_data_format *tb_data_format_named(const tb_data_registry *registry, const char *name)
{
    for (size_t index = 0; index < registry->format_count; index++)
    {
        if (tb_str_equal(registry->formats[index]->info.name, name))
        {
            return registry->formats[index];
        }
    }
    return NULL;
}

const tb_data_format *tb_data_find_format(const tb_data_registry *registry, const char *name)
{
    return tb_data_format_named(registry, name);
}

tb_data_result tb_data_define_format(tb_data_registry *registry, const tb_data_format_info *info)
{
    tb_data_format *format = NULL;

    TB_ASSERT(registry != NULL && info != NULL);
    if (info->name == NULL || info->name[0] == '\0' || info->version < 1 ||
        !tb_data_valid_type_name(info->root_type) || !tb_data_valid_text(info->name) ||
        !tb_data_valid_text(info->doc))
    {
        return TB_DATA_INVALID;
    }
    if (tb_data_find_format(registry, info->name) != NULL)
    {
        return TB_DATA_DUPLICATE;
    }
    if (registry->format_count == registry->format_capacity)
    {
        size_t capacity = 0;
        if (!tb_size_grow(registry->format_capacity, registry->format_count + 1,
                          sizeof(tb_data_format *), &capacity))
        {
            return TB_DATA_TOO_LARGE;
        }
        registry->formats = (tb_data_format **)tb_blocks_realloc_array(
            &registry->blocks, registry->formats, capacity, sizeof(tb_data_format *));
        registry->format_capacity = capacity;
    }
    format = (tb_data_format *)tb_blocks_calloc(&registry->blocks, 1, sizeof(tb_data_format));
    format->name = tb_blocks_copy_string(&registry->blocks, info->name);
    format->root_type = tb_blocks_copy_string(&registry->blocks, info->root_type);
    format->doc = info->doc != NULL ? tb_blocks_copy_string(&registry->blocks, info->doc) : NULL;
    format->info = TB_LITERAL(tb_data_format_info){
        .name = format->name,
        .version = info->version,
        .root_type = format->root_type,
        .doc = format->doc,
    };
    registry->formats[registry->format_count] = format;
    registry->format_count++;
    return TB_DATA_OK;
}

tb_data_result tb_data_add_migration(tb_data_registry *registry, const char *name, int64_t from,
                                     tb_data_migration_function *function, void *context)
{
    tb_data_format *format = NULL;

    TB_ASSERT(registry != NULL && name != NULL && function != NULL);
    format = tb_data_format_named(registry, name);
    if (format == NULL)
    {
        return TB_DATA_NOT_FOUND;
    }
    if (from < 1 || from >= format->info.version)
    {
        return TB_DATA_INVALID;
    }
    for (size_t index = 0; index < format->migration_count; index++)
    {
        if (format->migrations[index].from == from)
        {
            return TB_DATA_DUPLICATE;
        }
    }
    format->migrations = (tb_data_migration *)tb_blocks_realloc_array(
        &registry->blocks, format->migrations, format->migration_count + 1,
        sizeof(tb_data_migration));
    format->migrations[format->migration_count] =
        TB_LITERAL(tb_data_migration){.from = from, .function = function, .context = context};
    format->migration_count++;
    return TB_DATA_OK;
}

tb_data_result tb_data_remove_format(tb_data_registry *registry, const char *name)
{
    size_t found = 0;

    TB_ASSERT(registry != NULL && name != NULL);
    while (found < registry->format_count &&
           !tb_str_equal(registry->formats[found]->info.name, name))
    {
        found++;
    }
    if (found == registry->format_count)
    {
        return TB_DATA_NOT_FOUND;
    }
    tb_data_format_destroy(&registry->blocks, registry->formats[found]);
    /* The others keep the order they were registered in. */
    for (size_t index = found; index + 1 < registry->format_count; index++)
    {
        registry->formats[index] = registry->formats[index + 1];
    }
    registry->format_count--;
    return TB_DATA_OK;
}

tb_data_result tb_data_define_table(tb_data_registry *registry, const tb_data_type_info *info,
                                    const tb_data_field_info *fields, size_t count)
{
    tb_data_type *type = NULL;
    tb_data_result result = tb_data_define_type(registry, info, &type);

    for (size_t index = 0; index < count && result == TB_DATA_OK; index++)
    {
        result = tb_data_add_field(type, &fields[index]);
    }
    /* A table of the engine's that does not register is a bug in the table. */
    TB_ASSERT(result == TB_DATA_OK || result == TB_DATA_DUPLICATE);
    return result;
}
