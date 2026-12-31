/* Schemas: a format and every registered type written as JSON Schema
 * (2020-12), for editors and for checking files by hand. What JSON Schema has
 * no word for is written in keywords of the engine's own, `x-badger-*`. */
#include "data_internal.h"

#include "badger/assert.h"
#include "badger/str.h"

#include <string.h>

typedef struct tb_data_schema_writer
{
    const tb_data_registry *registry;
    tb_json_writer *writer;
    tb_json_result result; /* the first failure; OK while there is none */
} tb_data_schema_writer;

static void tb_data_schema_take(tb_data_schema_writer *schema, tb_json_result result)
{
    if (schema->result == TB_JSON_OK)
    {
        schema->result = result;
    }
}

static void tb_data_schema_key(tb_data_schema_writer *schema, const char *key)
{
    tb_data_schema_take(schema, tb_json_write_key(schema->writer, key, tb_str_length(key)));
}

static void tb_data_schema_string(tb_data_schema_writer *schema, const char *key, const char *value)
{
    tb_data_schema_key(schema, key);
    tb_data_schema_take(schema, tb_json_write_string(schema->writer, value, tb_str_length(value)));
}

static void tb_data_schema_number(tb_data_schema_writer *schema, const char *key, double value)
{
    tb_data_schema_key(schema, key);
    tb_data_schema_take(schema, tb_json_write_double(schema->writer, value));
}

static void tb_data_schema_integer(tb_data_schema_writer *schema, const char *key, int64_t value)
{
    tb_data_schema_key(schema, key);
    tb_data_schema_take(schema, tb_json_write_int64(schema->writer, value));
}

static void tb_data_schema_begin(tb_data_schema_writer *schema, const char *key)
{
    if (key != NULL)
    {
        tb_data_schema_key(schema, key);
    }
    tb_data_schema_take(schema, tb_json_write_begin_object(schema->writer));
}

static void tb_data_schema_end(tb_data_schema_writer *schema)
{
    tb_data_schema_take(schema, tb_json_write_end_object(schema->writer));
}

static void tb_data_schema_ref(tb_data_schema_writer *schema, const char *type)
{
    char reference[TB_DATA_MOST_NAME + 16] = {0};
    const size_t length = tb_str_length(type);

    memcpy(reference, "#/$defs/", 8);
    memcpy(reference + 8, type, length < TB_DATA_MOST_NAME ? length : TB_DATA_MOST_NAME - 1);
    tb_data_schema_string(schema, "$ref", reference);
}

/* An array of numbers, of a length. */
static void tb_data_schema_vector(tb_data_schema_writer *schema, const tb_data_field_info *info,
                                  int64_t length)
{
    tb_data_schema_string(schema, "type", "array");
    tb_data_schema_begin(schema, "items");
    tb_data_schema_string(schema, "type", "number");
    if ((info->flags & TB_DATA_FIELD_MINIMUM) != 0)
    {
        tb_data_schema_number(
            schema,
            (info->flags & TB_DATA_FIELD_EXCLUSIVE_MINIMUM) != 0 ? "exclusiveMinimum" : "minimum",
            info->minimum);
    }
    else if (info->kind == TB_DATA_KIND_COLOR)
    {
        tb_data_schema_number(schema, "minimum", 0.0);
    }
    if ((info->flags & TB_DATA_FIELD_MAXIMUM) != 0)
    {
        tb_data_schema_number(schema, "maximum", info->maximum);
    }
    tb_data_schema_end(schema);
    tb_data_schema_integer(schema, "minItems", length);
    tb_data_schema_integer(schema, "maxItems", length);
}

static void tb_data_schema_range(tb_data_schema_writer *schema, const tb_data_field_info *info)
{
    if ((info->flags & TB_DATA_FIELD_MINIMUM) != 0)
    {
        tb_data_schema_number(
            schema,
            (info->flags & TB_DATA_FIELD_EXCLUSIVE_MINIMUM) != 0 ? "exclusiveMinimum" : "minimum",
            info->minimum);
    }
    if ((info->flags & TB_DATA_FIELD_MAXIMUM) != 0)
    {
        tb_data_schema_number(schema, "maximum", info->maximum);
    }
}

/* A regular expression's text for a type's name: `.` is the only character
 * of a name that means something else in one. */
static void tb_data_schema_pattern(const char *name, char *pattern, size_t capacity)
{
    size_t used = 0;
    const char *const suffix = "(#[A-Za-z0-9_-]{1,64})?$";
    const size_t suffix_length = tb_str_length(suffix);

    pattern[used] = '^';
    used++;
    for (size_t index = 0; name[index] != '\0' && used + 2 + suffix_length < capacity; index++)
    {
        if (name[index] == '.')
        {
            pattern[used] = '\\';
            used++;
        }
        pattern[used] = name[index];
        used++;
    }
    memcpy(pattern + used, suffix, suffix_length + 1);
}

static void tb_data_schema_components(tb_data_schema_writer *schema)
{
    char pattern[2 * TB_DATA_MOST_NAME + 32] = {0};

    tb_data_schema_string(schema, "type", "object");
    tb_data_schema_begin(schema, "patternProperties");
    for (size_t index = 0; index < schema->registry->type_count; index++)
    {
        const tb_data_type *const type = schema->registry->types[index];
        if (type->info.role != TB_DATA_ROLE_COMPONENT)
        {
            continue;
        }
        tb_data_schema_pattern(type->info.name, pattern, sizeof(pattern));
        tb_data_schema_begin(schema, pattern);
        tb_data_schema_ref(schema, type->info.name);
        tb_data_schema_end(schema);
    }
    tb_data_schema_end(schema);
    /* A component not registered is kept, not refused. */
    tb_data_schema_begin(schema, "additionalProperties");
    tb_data_schema_string(schema, "type", "object");
    tb_data_schema_end(schema);
}

/* What a value of a kind is, without a field's description around it. */
static void tb_data_schema_kind(tb_data_schema_writer *schema, const tb_data_field *field)
{
    const tb_data_field_info *const info = &field->info;

    switch (info->kind)
    {
    case TB_DATA_KIND_BOOL:
        tb_data_schema_string(schema, "type", "boolean");
        return;
    case TB_DATA_KIND_INT:
        tb_data_schema_string(schema, "type", "integer");
        tb_data_schema_range(schema, info);
        return;
    case TB_DATA_KIND_FLOAT:
        tb_data_schema_string(schema, "type", "number");
        tb_data_schema_range(schema, info);
        return;
    case TB_DATA_KIND_STRING:
        tb_data_schema_string(schema, "type", "string");
        return;
    case TB_DATA_KIND_ENUM:
        tb_data_schema_key(schema, "enum");
        tb_data_schema_take(schema, tb_json_write_begin_array(schema->writer));
        for (size_t index = 0; index < info->choice_count; index++)
        {
            tb_data_schema_take(schema, tb_json_write_string(schema->writer, info->choices[index],
                                                             tb_str_length(info->choices[index])));
        }
        tb_data_schema_take(schema, tb_json_write_end_array(schema->writer));
        return;
    case TB_DATA_KIND_VEC2:
        tb_data_schema_vector(schema, info, 2);
        return;
    case TB_DATA_KIND_VEC3:
        tb_data_schema_vector(schema, info, 3);
        return;
    case TB_DATA_KIND_VEC4:
    case TB_DATA_KIND_COLOR:
        tb_data_schema_vector(schema, info, 4);
        return;
    case TB_DATA_KIND_RESOURCE:
    case TB_DATA_KIND_SCENE:
        tb_data_schema_string(schema, "type", "string");
        tb_data_schema_string(schema, "pattern",
                              info->kind == TB_DATA_KIND_SCENE ? "^(|/.+\\.scene\\.json)$"
                                                               : "^(|/.+)$");
        if (info->resource != NULL)
        {
            tb_data_schema_string(schema, "x-badger-resource", info->resource);
        }
        return;
    case TB_DATA_KIND_ACTOR:
        tb_data_schema_string(schema, "type", "string");
        tb_data_schema_string(schema, "pattern", "^(|[A-Za-z0-9_-]{1,64}(/[A-Za-z0-9_-]{1,64})*)$");
        return;
    case TB_DATA_KIND_LIST:
        tb_data_schema_string(schema, "type", "array");
        tb_data_schema_begin(schema, "items");
        tb_data_schema_kind(schema, field->element);
        tb_data_schema_end(schema);
        return;
    case TB_DATA_KIND_MAP:
        tb_data_schema_string(schema, "type", "object");
        if ((info->flags & TB_DATA_FIELD_ID_KEYS) != 0)
        {
            tb_data_schema_begin(schema, "propertyNames");
            tb_data_schema_string(schema, "pattern", "^[A-Za-z0-9_-]{1,64}$");
            tb_data_schema_end(schema);
        }
        tb_data_schema_begin(schema, "additionalProperties");
        tb_data_schema_kind(schema, field->element);
        tb_data_schema_end(schema);
        return;
    case TB_DATA_KIND_STRUCT:
        tb_data_schema_ref(schema, info->type);
        return;
    case TB_DATA_KIND_COMPONENTS:
        tb_data_schema_components(schema);
        return;
    case TB_DATA_KIND_ANY:
        return;
    }
}

static void tb_data_schema_field(tb_data_schema_writer *schema, const tb_data_field *field)
{
    const tb_data_field_info *const info = &field->info;

    tb_data_schema_begin(schema, info->name);
    if (info->doc != NULL)
    {
        tb_data_schema_string(schema, "description", info->doc);
    }
    tb_data_schema_kind(schema, field);
    if (field->default_value != NULL)
    {
        tb_data_schema_key(schema, "default");
        if (tb_data_write_node(schema->writer, field->default_value) != TB_DATA_OK)
        {
            tb_data_schema_take(schema, TB_JSON_OUTPUT_FAILED);
        }
    }
    tb_data_schema_string(schema, "x-badger-kind", tb_data_kind_name(info->kind));
    if (info->requirement != TB_DATA_OPTIONAL)
    {
        tb_data_schema_string(schema, "x-badger-required",
                              info->requirement == TB_DATA_REQUIRED ? "run" : "export");
    }
    tb_data_schema_end(schema);
}

static void tb_data_schema_type(tb_data_schema_writer *schema, const tb_data_type *type)
{
    tb_data_schema_begin(schema, type->info.name);
    tb_data_schema_string(schema, "type", "object");
    tb_data_schema_string(schema, "title", type->info.name);
    if (type->info.doc != NULL)
    {
        tb_data_schema_string(schema, "description", type->info.doc);
    }
    tb_data_schema_string(schema, "x-badger-role",
                          type->info.role == TB_DATA_ROLE_COMPONENT ? "component" : "struct");
    tb_data_schema_string(schema, "x-badger-origin", type->info.origin);
    if (type->info.order_field != NULL)
    {
        tb_data_schema_string(schema, "x-badger-order-field", type->info.order_field);
    }
    tb_data_schema_begin(schema, "properties");
    for (size_t index = 0; index < type->field_count; index++)
    {
        tb_data_schema_field(schema, type->fields[index]);
    }
    tb_data_schema_end(schema);
    tb_data_schema_key(schema, "additionalProperties");
    tb_data_schema_take(schema, tb_json_write_bool(schema->writer, false));
    tb_data_schema_end(schema);
}

tb_data_result tb_data_write_schema(const tb_data_registry *registry, const char *name,
                                    tb_stream *sink)
{
    const tb_data_format *format = NULL;
    const tb_data_type *root = NULL;
    tb_data_schema_writer schema = {0};
    char id[TB_DATA_MOST_NAME + 32] = {0};

    TB_ASSERT(registry != NULL && name != NULL && sink != NULL);
    format = tb_data_find_format(registry, name);
    if (format == NULL)
    {
        return TB_DATA_NOT_FOUND;
    }
    root = tb_data_find_type(registry, format->info.root_type);
    schema = TB_LITERAL(tb_data_schema_writer){
        .registry = registry,
        .writer = tb_json_writer_create(sink, TB_JSON_INDENTED, &registry->blocks.allocator)};
    {
        const size_t length = tb_str_length(format->info.name);
        const size_t taken = length < TB_DATA_MOST_NAME ? length : TB_DATA_MOST_NAME;
        memcpy(id, format->info.name, taken);
        memcpy(id + taken, ".schema.json", sizeof(".schema.json"));
    }
    tb_data_schema_begin(&schema, NULL);
    tb_data_schema_string(&schema, "$schema", "https://json-schema.org/draft/2020-12/schema");
    tb_data_schema_string(&schema, "$id", id);
    tb_data_schema_string(&schema, "title", format->info.name);
    if (format->info.doc != NULL)
    {
        tb_data_schema_string(&schema, "description", format->info.doc);
    }
    tb_data_schema_string(&schema, "type", "object");
    tb_data_schema_integer(&schema, "x-badger-version", format->info.version);
    tb_data_schema_begin(&schema, "properties");
    tb_data_schema_begin(&schema, "format");
    tb_data_schema_string(&schema, "const", format->info.name);
    tb_data_schema_end(&schema);
    tb_data_schema_begin(&schema, "version");
    tb_data_schema_string(&schema, "type", "integer");
    tb_data_schema_integer(&schema, "minimum", 1);
    tb_data_schema_integer(&schema, "maximum", format->info.version);
    tb_data_schema_end(&schema);
    for (size_t index = 0; root != NULL && index < root->field_count; index++)
    {
        tb_data_schema_field(&schema, root->fields[index]);
    }
    tb_data_schema_end(&schema);
    tb_data_schema_key(&schema, "required");
    tb_data_schema_take(&schema, tb_json_write_begin_array(schema.writer));
    tb_data_schema_take(&schema, tb_json_write_string(schema.writer, "format", 6));
    tb_data_schema_take(&schema, tb_json_write_string(schema.writer, "version", 7));
    tb_data_schema_take(&schema, tb_json_write_end_array(schema.writer));
    tb_data_schema_key(&schema, "additionalProperties");
    tb_data_schema_take(&schema, tb_json_write_bool(schema.writer, false));
    tb_data_schema_begin(&schema, "$defs");
    for (size_t index = 0; index < registry->type_count; index++)
    {
        tb_data_schema_type(&schema, registry->types[index]);
    }
    tb_data_schema_end(&schema);
    tb_data_schema_end(&schema);
    tb_data_schema_take(&schema, tb_json_writer_finish(schema.writer));
    tb_json_writer_destroy(schema.writer);
    return schema.result == TB_JSON_OK ? TB_DATA_OK : TB_DATA_OUTPUT_FAILED;
}
