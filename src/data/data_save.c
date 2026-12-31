/* Writing a document: deterministic, and complete.
 *
 * A struct's fields are written in the order its type declares, each one,
 * its default when the document lacks it; maps by key, or by their type's
 * order field and then key; values no field describes as they were read.
 * The same document is the same bytes. */
#include "data_internal.h"

#include "badger/assert.h"
#include "badger/memory.h"
#include "badger/str.h"

#include <math.h>

/* Nesting written at most: what any file that loads can hold, and more. */
#define TB_DATA_SAVE_DEPTH (2u * TB_DATA_MOST_DEPTH)

typedef struct tb_data_saver
{
    const tb_data_registry *registry;
    const tb_blocks *blocks; /* the document's: where what saving allocates comes from */
    tb_json_writer *writer;
    tb_data_result result; /* the first failure; OK while there is none */
    size_t depth;
} tb_data_saver;

static void tb_data_saver_take(tb_data_saver *saver, tb_json_result result)
{
    if (saver->result != TB_DATA_OK || result == TB_JSON_OK)
    {
        return;
    }
    saver->result = result == TB_JSON_OUTPUT_FAILED ? TB_DATA_OUTPUT_FAILED : TB_DATA_INVALID;
}

/* Each write is made only while nothing has failed, so that a failure in a
 * value leaves no call the writer would take for misuse. */
static void tb_data_write_begin_object(tb_data_saver *saver)
{
    if (saver->result == TB_DATA_OK)
    {
        tb_data_saver_take(saver, tb_json_write_begin_object(saver->writer));
    }
}

static void tb_data_write_end_object(tb_data_saver *saver)
{
    if (saver->result == TB_DATA_OK)
    {
        tb_data_saver_take(saver, tb_json_write_end_object(saver->writer));
    }
}

static void tb_data_write_begin_array(tb_data_saver *saver)
{
    if (saver->result == TB_DATA_OK)
    {
        tb_data_saver_take(saver, tb_json_write_begin_array(saver->writer));
    }
}

static void tb_data_write_end_array(tb_data_saver *saver)
{
    if (saver->result == TB_DATA_OK)
    {
        tb_data_saver_take(saver, tb_json_write_end_array(saver->writer));
    }
}

static void tb_data_write_int(tb_data_saver *saver, int64_t value)
{
    if (saver->result == TB_DATA_OK)
    {
        tb_data_saver_take(saver, tb_json_write_int64(saver->writer, value));
    }
}

static void tb_data_write_double(tb_data_saver *saver, double value)
{
    if (saver->result == TB_DATA_OK)
    {
        tb_data_saver_take(saver, tb_json_write_double(saver->writer, value));
    }
}

static void tb_data_write_text(tb_data_saver *saver, const char *text, size_t length,
                               bool is_number)
{
    if (saver->result != TB_DATA_OK)
    {
        return;
    }
    if (is_number)
    {
        tb_data_saver_take(saver, tb_json_write_number_text(saver->writer, text, length));
        return;
    }
    tb_data_saver_take(saver, tb_json_write_string(saver->writer, text, length));
}

static void tb_data_write_scalar(tb_data_saver *saver, const tb_data_node *node)
{
    if (saver->result != TB_DATA_OK)
    {
        return;
    }
    if (node->shape == TB_DATA_NULL)
    {
        tb_data_saver_take(saver, tb_json_write_null(saver->writer));
        return;
    }
    tb_data_saver_take(saver, tb_json_write_bool(saver->writer, node->boolean));
}

static void tb_data_save_value(tb_data_saver *saver, const tb_data_node *node,
                               const tb_data_field *field);
static void tb_data_save_members(tb_data_saver *saver, const tb_data_node *object,
                                 const tb_data_type *type);

static bool tb_data_kind_is_vector(tb_data_kind kind)
{
    return kind == TB_DATA_KIND_VEC2 || kind == TB_DATA_KIND_VEC3 || kind == TB_DATA_KIND_VEC4 ||
           kind == TB_DATA_KIND_COLOR;
}

static void tb_data_save_key(tb_data_saver *saver, const char *key)
{
    if (saver->result == TB_DATA_OK)
    {
        tb_data_saver_take(saver, tb_json_write_key(saver->writer, key, tb_str_length(key)));
    }
}

/* A number: a float field's in its fewest digits, an integer field's
 * exactly, and any other as it was read. */
static void tb_data_save_number(tb_data_saver *saver, const tb_data_node *node, bool as_float,
                                bool as_integer)
{
    if (as_integer && node->integral)
    {
        tb_data_write_int(saver, node->integer);
        return;
    }
    if (as_float || node->text == NULL)
    {
        if (!as_float && node->integral)
        {
            tb_data_write_int(saver, node->integer);
            return;
        }
        tb_data_write_double(saver, node->number);
        return;
    }
    tb_data_write_text(saver, node->text, node->length, true);
}

/* A struct type's object with none of its values: every field's default. */
static void tb_data_save_defaults(tb_data_saver *saver, const tb_data_type *type)
{
    tb_data_write_begin_object(saver);
    tb_data_save_members(saver, NULL, type);
    tb_data_write_end_object(saver);
}

static const tb_data_type *tb_data_struct_of(const tb_data_saver *saver, const tb_data_field *field)
{
    if (field == NULL || field->info.kind != TB_DATA_KIND_STRUCT)
    {
        return NULL;
    }
    return tb_data_find_type(saver->registry, field->info.type);
}

/* An object as a map: members by key, or by the order field of their type. */
static void tb_data_save_map(tb_data_saver *saver, const tb_data_node *object,
                             const tb_data_field *element)
{
    const tb_data_type *const type = tb_data_struct_of(saver, element);
    const char *const order_field = type != NULL ? type->info.order_field : NULL;
    size_t *order = NULL;

    tb_data_write_begin_object(saver);
    if (object->count > 0)
    {
        order = (size_t *)tb_blocks_alloc(saver->blocks, object->count * sizeof(size_t));
        tb_data_sorted_members(object, order_field, order);
        for (size_t index = 0; index < object->count; index++)
        {
            tb_data_save_key(saver, object->keys[order[index]]);
            tb_data_save_value(saver, object->items[order[index]], element);
        }
        tb_blocks_free(saver->blocks, order);
    }
    tb_data_write_end_object(saver);
}

/* A value no field describes, as it was read, numbers in their own text. */
static void tb_data_save_raw(tb_data_saver *saver, const tb_data_node *node)
{
    switch (node->shape)
    {
    case TB_DATA_NULL:
        tb_data_write_scalar(saver, node);
        return;
    case TB_DATA_BOOL:
        tb_data_write_scalar(saver, node);
        return;
    case TB_DATA_NUMBER:
        tb_data_save_number(saver, node, false, false);
        return;
    case TB_DATA_STRING:
        tb_data_write_text(saver, node->text, node->length, false);
        return;
    case TB_DATA_ARRAY:
        tb_data_write_begin_array(saver);
        for (size_t index = 0; index < node->count; index++)
        {
            tb_data_save_value(saver, node->items[index], NULL);
        }
        tb_data_write_end_array(saver);
        return;
    case TB_DATA_OBJECT:
        tb_data_write_begin_object(saver);
        for (size_t index = 0; index < node->count; index++)
        {
            tb_data_save_key(saver, node->keys[index]);
            tb_data_save_value(saver, node->items[index], NULL);
        }
        tb_data_write_end_object(saver);
        return;
    }
}

static void tb_data_save_described(tb_data_saver *saver, const tb_data_node *node,
                                   const tb_data_field *field)
{
    const tb_data_kind kind = field->info.kind;

    if (node->shape == TB_DATA_NUMBER)
    {
        tb_data_save_number(saver, node, kind == TB_DATA_KIND_FLOAT, kind == TB_DATA_KIND_INT);
        return;
    }
    if (node->shape == TB_DATA_ARRAY && tb_data_kind_is_vector(kind))
    {
        tb_data_write_begin_array(saver);
        for (size_t index = 0; index < node->count; index++)
        {
            const tb_data_node *const item = node->items[index];
            if (item->shape == TB_DATA_NUMBER)
            {
                tb_data_save_number(saver, item, true, false);
            }
            else
            {
                tb_data_save_raw(saver, item);
            }
        }
        tb_data_write_end_array(saver);
        return;
    }
    if (node->shape == TB_DATA_ARRAY && kind == TB_DATA_KIND_LIST)
    {
        tb_data_write_begin_array(saver);
        for (size_t index = 0; index < node->count; index++)
        {
            tb_data_save_value(saver, node->items[index], field->element);
        }
        tb_data_write_end_array(saver);
        return;
    }
    if (node->shape == TB_DATA_OBJECT && kind == TB_DATA_KIND_MAP)
    {
        tb_data_save_map(saver, node, field->element);
        return;
    }
    if (node->shape == TB_DATA_OBJECT && kind == TB_DATA_KIND_COMPONENTS)
    {
        tb_data_save_map(saver, node, NULL);
        return;
    }
    tb_data_save_raw(saver, node);
}

static void tb_data_save_value(tb_data_saver *saver, const tb_data_node *node,
                               const tb_data_field *field)
{
    if (saver->result != TB_DATA_OK)
    {
        return;
    }
    if (saver->depth >= TB_DATA_SAVE_DEPTH)
    {
        saver->result = TB_DATA_TOO_LARGE;
        return;
    }
    saver->depth++;
    if (node->shape == TB_DATA_OBJECT && node->type != NULL)
    {
        tb_data_write_begin_object(saver);
        tb_data_save_members(saver, node, node->type);
        tb_data_write_end_object(saver);
    }
    else if (field != NULL)
    {
        tb_data_save_described(saver, node, field);
    }
    else
    {
        tb_data_save_raw(saver, node);
    }
    saver->depth--;
}

static bool tb_data_is_field(const tb_data_type *type, const char *key)
{
    for (size_t index = 0; index < type->field_count; index++)
    {
        if (tb_str_equal(type->fields[index]->info.name, key))
        {
            return true;
        }
    }
    return false;
}

/* A struct's members: every field in order, then any key it does not
 * describe, by key, rather than drop it. `object` is NULL for defaults. */
static void tb_data_save_members(tb_data_saver *saver, const tb_data_node *object,
                                 const tb_data_type *type)
{
    size_t *order = NULL;

    if (saver->depth >= TB_DATA_SAVE_DEPTH)
    {
        saver->result = TB_DATA_TOO_LARGE;
        return;
    }
    saver->depth++;
    for (size_t index = 0; index < type->field_count && saver->result == TB_DATA_OK; index++)
    {
        const tb_data_field *const field = type->fields[index];
        const tb_data_node *const member =
            object != NULL ? tb_data_get(object, field->info.name) : NULL;
        tb_data_save_key(saver, field->info.name);
        if (member != NULL)
        {
            tb_data_save_value(saver, member, field);
        }
        else if (field->default_value != NULL)
        {
            tb_data_save_value(saver, field->default_value, field);
        }
        else
        {
            const tb_data_type *const inner = tb_data_struct_of(saver, field);
            if (inner != NULL)
            {
                tb_data_save_defaults(saver, inner);
            }
            else
            {
                tb_data_write_begin_object(saver);
                tb_data_write_end_object(saver);
            }
        }
    }
    if (object != NULL && object->count > 0)
    {
        order = (size_t *)tb_blocks_alloc(saver->blocks, object->count * sizeof(size_t));
        tb_data_sorted_members(object, NULL, order);
        for (size_t index = 0; index < object->count && saver->result == TB_DATA_OK; index++)
        {
            const size_t at = order[index];
            if (!tb_data_is_field(type, object->keys[at]))
            {
                tb_data_save_key(saver, object->keys[at]);
                tb_data_save_value(saver, object->items[at], NULL);
            }
        }
        tb_blocks_free(saver->blocks, order);
    }
    saver->depth--;
}

tb_data_result tb_data_save(const tb_data_document *document, tb_stream *sink)
{
    const tb_data_format *format = NULL;
    const tb_data_type *root_type = NULL;
    tb_data_saver saver = {0};
    tb_json_result finished = TB_JSON_OK;

    TB_ASSERT(document != NULL && document->registry != NULL && sink != NULL);
    format = tb_data_find_format(document->registry, document->format);
    TB_ASSERT(format != NULL);
    root_type = document->root->type != NULL
                    ? document->root->type
                    : tb_data_find_type(document->registry, format->info.root_type);
    saver = TB_LITERAL(tb_data_saver){
        .registry = document->registry,
        .blocks = &document->blocks,
        .writer = tb_json_writer_create(sink, TB_JSON_INDENTED, &document->blocks.allocator)};
    tb_data_saver_take(&saver, tb_json_write_begin_object(saver.writer));
    tb_data_save_key(&saver, "format");
    tb_data_saver_take(&saver, tb_json_write_string(saver.writer, format->info.name,
                                                    tb_str_length(format->info.name)));
    tb_data_save_key(&saver, "version");
    tb_data_saver_take(&saver, tb_json_write_int64(saver.writer, format->info.version));
    if (root_type != NULL)
    {
        tb_data_save_members(&saver, document->root, root_type);
    }
    else
    {
        for (size_t index = 0; index < document->root->count; index++)
        {
            tb_data_save_key(&saver, document->root->keys[index]);
            tb_data_save_value(&saver, document->root->items[index], NULL);
        }
    }
    if (saver.result != TB_DATA_OK)
    {
        /* The document is cut short: what was written stays unfinished. */
        tb_json_writer_destroy(saver.writer);
        return saver.result;
    }
    tb_data_saver_take(&saver, tb_json_write_end_object(saver.writer));
    finished = tb_json_writer_finish(saver.writer);
    tb_data_saver_take(&saver, finished);
    tb_json_writer_destroy(saver.writer);
    return saver.result;
}

tb_data_result tb_data_write_node(tb_json_writer *writer, const tb_data_node *node)
{
    tb_data_saver saver = {.writer = writer};

    tb_data_save_value(&saver, node, NULL);
    return saver.result;
}
