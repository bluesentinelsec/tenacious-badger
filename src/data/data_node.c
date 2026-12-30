/* Documents and their nodes: a mutable tree of JSON values in an arena, with
 * each node's parent, its place in the text, and what the check found it is. */
#include "data_internal.h"

#include "badger/assert.h"
#include "badger/fatal.h"
#include "badger/fmt.h"
#include "badger/memory.h"
#include "badger/size.h"
#include "badger/sort.h"
#include "badger/str.h"

#include <math.h>
#include <string.h>

/* Bytes of each chunk of a document's arena. */
#define TB_DATA_ARENA_CHUNK ((size_t)64 << 10)

tb_data_document *tb_data_document_new(const tb_blocks *blocks, const tb_data_registry *registry)
{
    tb_data_document *const document =
        (tb_data_document *)tb_blocks_calloc(blocks, 1, sizeof(tb_data_document));
    document->blocks = *blocks;
    document->registry = registry;
    document->arena = tb_arena_create(TB_DATA_ARENA_CHUNK);
    document->root = tb_data_node_new(document, NULL);
    return document;
}

void tb_data_document_destroy(tb_data_document *document)
{
    if (document == NULL)
    {
        return;
    }
    tb_arena_destroy(document->arena);
    const tb_blocks blocks = document->blocks;
    tb_blocks_free(&blocks, document);
}

tb_data_node *tb_data_node_new(tb_data_document *document, tb_data_node *parent)
{
    tb_data_node *const node = TB_ARENA_NEW(document->arena, tb_data_node);
    node->document = document;
    node->parent = parent;
    node->shape = TB_DATA_NULL;
    return node;
}

char *tb_data_copy_text(tb_data_document *document, const char *text, size_t length)
{
    size_t size = 0;
    char *copy = NULL;

    TB_ASSERT(text != NULL || length == 0);
    if (!tb_size_add(length, 1, &size))
    {
        tb_fatal_message("data: a text too long to copy");
    }
    copy = (char *)tb_arena_alloc(document->arena, size, 1);
    if (length > 0)
    {
        memcpy(copy, text, length);
    }
    copy[length] = '\0';
    return copy;
}

const char *tb_data_document_format(const tb_data_document *document)
{
    TB_ASSERT(document != NULL);
    return document->format != NULL ? document->format : "";
}

int64_t tb_data_document_file_version(const tb_data_document *document)
{
    TB_ASSERT(document != NULL);
    return document->file_version;
}

tb_data_node *tb_data_root(tb_data_document *document)
{
    TB_ASSERT(document != NULL);
    return document->root;
}

/* ---------------------------------------------------------------------------
 * Changing a node's shape, and its members.
 * ------------------------------------------------------------------------- */

/* What a node held before, other than its place and what describes it. */
static void tb_data_node_empty(tb_data_node *node)
{
    node->shape = TB_DATA_NULL;
    node->boolean = false;
    node->integral = false;
    node->number = 0.0;
    node->integer = 0;
    node->text = NULL;
    node->length = 0;
    node->items = NULL;
    node->keys = NULL;
    node->count = 0;
    node->capacity = 0;
    node->defaulted = false;
}

/* Room for one more item, and for a key in an object. */
static void tb_data_node_grow(tb_data_node *node)
{
    size_t capacity = 0;
    tb_data_node **items = NULL;
    char **keys = NULL;

    if (node->count < node->capacity)
    {
        return;
    }
    if (!tb_size_grow(node->capacity, node->count + 1, sizeof(tb_data_node *), &capacity))
    {
        tb_fatal_message("data: an array or object too large to grow");
    }
    items = (tb_data_node **)tb_arena_calloc(node->document->arena, capacity,
                                             sizeof(tb_data_node *), TB_ALIGN_OF(tb_data_node *));
    if (node->count > 0)
    {
        memcpy(items, node->items, node->count * sizeof(tb_data_node *));
    }
    node->items = items;
    if (node->shape == TB_DATA_OBJECT)
    {
        keys = (char **)tb_arena_calloc(node->document->arena, capacity, sizeof(char *),
                                        TB_ALIGN_OF(char *));
        if (node->count > 0)
        {
            memcpy(keys, node->keys, node->count * sizeof(char *));
        }
        node->keys = keys;
    }
    node->capacity = capacity;
}

void tb_data_set_null(tb_data_node *node)
{
    TB_ASSERT(node != NULL);
    tb_data_node_empty(node);
}

void tb_data_set_bool(tb_data_node *node, bool value)
{
    TB_ASSERT(node != NULL);
    tb_data_node_empty(node);
    node->shape = TB_DATA_BOOL;
    node->boolean = value;
}

void tb_data_set_int(tb_data_node *node, int64_t value)
{
    TB_ASSERT(node != NULL);
    tb_data_node_empty(node);
    node->shape = TB_DATA_NUMBER;
    node->integral = true;
    node->integer = value;
    node->number = (double)value;
}

void tb_data_set_float(tb_data_node *node, double value)
{
    TB_ASSERT(node != NULL);
    tb_data_node_empty(node);
    node->shape = TB_DATA_NUMBER;
    node->number = value;
    /* A whole number in range reads as an integer too. */
    if (isfinite(value) && value == floor(value) && fabs(value) < 9007199254740992.0)
    {
        node->integral = true;
        node->integer = (int64_t)value;
    }
}

void tb_data_set_string(tb_data_node *node, const char *text, size_t length)
{
    TB_ASSERT(node != NULL);
    TB_ASSERT(text != NULL || length == 0);
    tb_data_node_empty(node);
    node->shape = TB_DATA_STRING;
    node->text = tb_data_copy_text(node->document, text, length);
    node->length = length;
}

void tb_data_set_array(tb_data_node *node)
{
    TB_ASSERT(node != NULL);
    tb_data_node_empty(node);
    node->shape = TB_DATA_ARRAY;
}

void tb_data_set_object(tb_data_node *node)
{
    TB_ASSERT(node != NULL);
    tb_data_node_empty(node);
    node->shape = TB_DATA_OBJECT;
}

void tb_data_set_floats(tb_data_node *node, const double *values, size_t count)
{
    TB_ASSERT(node != NULL);
    TB_ASSERT(values != NULL || count == 0);
    tb_data_set_array(node);
    for (size_t index = 0; index < count; index++)
    {
        tb_data_set_float(tb_data_append(node), values[index]);
    }
}

tb_data_node *tb_data_append(tb_data_node *node)
{
    tb_data_node *item = NULL;

    TB_ASSERT(node != NULL && node->shape == TB_DATA_ARRAY);
    tb_data_node_grow(node);
    item = tb_data_node_new(node->document, node);
    node->items[node->count] = item;
    node->count++;
    return item;
}

static size_t tb_data_index_of_key(const tb_data_node *node, const char *key)
{
    for (size_t index = 0; index < node->count; index++)
    {
        if (tb_str_equal(node->keys[index], key))
        {
            return index;
        }
    }
    return node->count;
}

/* A member added at the end, with no check that the key is new. */
static tb_data_node *tb_data_add_member(tb_data_node *node, const char *key, size_t key_length)
{
    tb_data_node *member = NULL;

    tb_data_node_grow(node);
    member = tb_data_node_new(node->document, node);
    node->keys[node->count] = tb_data_copy_text(node->document, key, key_length);
    node->items[node->count] = member;
    node->count++;
    return member;
}

tb_data_node *tb_data_put(tb_data_node *node, const char *key)
{
    size_t index = 0;

    TB_ASSERT(node != NULL && node->shape == TB_DATA_OBJECT && key != NULL);
    index = tb_data_index_of_key(node, key);
    if (index < node->count)
    {
        return node->items[index];
    }
    return tb_data_add_member(node, key, tb_str_length(key));
}

tb_data_node *tb_data_get(const tb_data_node *node, const char *key)
{
    size_t index = 0;

    TB_ASSERT(node != NULL && key != NULL);
    if (node->shape != TB_DATA_OBJECT)
    {
        return NULL;
    }
    index = tb_data_index_of_key(node, key);
    return index < node->count ? node->items[index] : NULL;
}

void tb_data_remove_at(tb_data_node *node, size_t index)
{
    TB_ASSERT(node != NULL);
    TB_ASSERT(node->shape == TB_DATA_ARRAY || node->shape == TB_DATA_OBJECT);
    TB_ASSERT(index < node->count);
    for (size_t next = index + 1; next < node->count; next++)
    {
        node->items[next - 1] = node->items[next];
        if (node->shape == TB_DATA_OBJECT)
        {
            node->keys[next - 1] = node->keys[next];
        }
    }
    node->count--;
}

bool tb_data_remove(tb_data_node *node, const char *key)
{
    size_t index = 0;

    TB_ASSERT(node != NULL && key != NULL);
    if (node->shape != TB_DATA_OBJECT)
    {
        return false;
    }
    index = tb_data_index_of_key(node, key);
    if (index == node->count)
    {
        return false;
    }
    tb_data_remove_at(node, index);
    return true;
}

bool tb_data_rename(tb_data_node *node, const char *from, const char *to)
{
    size_t index = 0;

    TB_ASSERT(node != NULL && from != NULL && to != NULL);
    if (node->shape != TB_DATA_OBJECT || tb_data_index_of_key(node, to) < node->count)
    {
        return false;
    }
    index = tb_data_index_of_key(node, from);
    if (index == node->count)
    {
        return false;
    }
    node->keys[index] = tb_data_copy_text(node->document, to, tb_str_length(to));
    return true;
}

void tb_data_move(tb_data_node *from, tb_data_node *to)
{
    TB_ASSERT(from != NULL && to != NULL && from->document == to->document);
    TB_ASSERT(from != to);
    tb_data_node *const parent = to->parent;
    *to = *from;
    to->parent = parent;
    to->field = NULL;
    to->type = NULL;
    for (size_t index = 0; index < to->count; index++)
    {
        to->items[index]->parent = to;
    }
    tb_data_node_empty(from);
    from->field = NULL;
    from->type = NULL;
}

/* ---------------------------------------------------------------------------
 * Reading.
 * ------------------------------------------------------------------------- */

tb_data_shape tb_data_node_shape(const tb_data_node *node)
{
    TB_ASSERT(node != NULL);
    return node->shape;
}

bool tb_data_node_field(const tb_data_node *node, tb_data_field_info *info)
{
    TB_ASSERT(node != NULL);
    if (node->field == NULL)
    {
        return false;
    }
    if (info != NULL)
    {
        *info = node->field->info;
    }
    return true;
}

const tb_data_type *tb_data_node_type(const tb_data_node *node)
{
    TB_ASSERT(node != NULL);
    return node->type;
}

bool tb_data_node_defaulted(const tb_data_node *node)
{
    TB_ASSERT(node != NULL);
    return node->defaulted;
}

bool tb_data_bool(const tb_data_node *node)
{
    TB_ASSERT(node != NULL);
    return node->shape == TB_DATA_BOOL && node->boolean;
}

int64_t tb_data_int(const tb_data_node *node)
{
    TB_ASSERT(node != NULL);
    if (node->shape != TB_DATA_NUMBER)
    {
        return 0;
    }
    if (node->integral)
    {
        return node->integer;
    }
    /* Outside the range of an integer, the nearest end of it. */
    if (!(node->number > -9223372036854775808.0))
    {
        return isnan(node->number) ? 0 : INT64_MIN;
    }
    if (node->number >= 9223372036854775808.0)
    {
        return INT64_MAX;
    }
    return (int64_t)node->number;
}

double tb_data_float(const tb_data_node *node)
{
    TB_ASSERT(node != NULL);
    return node->shape == TB_DATA_NUMBER ? node->number : 0.0;
}

const char *tb_data_string(const tb_data_node *node, size_t *length)
{
    TB_ASSERT(node != NULL);
    if (node->shape != TB_DATA_STRING)
    {
        if (length != NULL)
        {
            *length = 0;
        }
        return "";
    }
    if (length != NULL)
    {
        *length = node->length;
    }
    return node->text;
}

bool tb_data_floats(const tb_data_node *node, double *values, size_t count)
{
    TB_ASSERT(node != NULL);
    TB_ASSERT(values != NULL || count == 0);
    if (node->shape != TB_DATA_ARRAY || node->count != count)
    {
        return false;
    }
    for (size_t index = 0; index < count; index++)
    {
        if (node->items[index]->shape != TB_DATA_NUMBER)
        {
            return false;
        }
    }
    for (size_t index = 0; index < count; index++)
    {
        values[index] = node->items[index]->number;
    }
    return true;
}

size_t tb_data_count(const tb_data_node *node)
{
    TB_ASSERT(node != NULL);
    return node->shape == TB_DATA_ARRAY || node->shape == TB_DATA_OBJECT ? node->count : 0;
}

tb_data_node *tb_data_at(const tb_data_node *node, size_t index)
{
    TB_ASSERT(node != NULL);
    TB_ASSERT(node->shape == TB_DATA_ARRAY || node->shape == TB_DATA_OBJECT);
    TB_ASSERT(index < node->count);
    return node->items[index];
}

const char *tb_data_key_at(const tb_data_node *node, size_t index)
{
    TB_ASSERT(node != NULL && node->shape == TB_DATA_OBJECT);
    TB_ASSERT(index < node->count);
    return node->keys[index];
}

size_t tb_data_find_char(const char *text, size_t begin, size_t length, char character)
{
    for (size_t index = begin; index < length; index++)
    {
        if (text[index] == character)
        {
            return index;
        }
    }
    return length;
}

/* A step of a path, `0` to `99999999`, as an index; false for any other text. */
static bool tb_data_step_index(const char *step, size_t length, size_t *index)
{
    size_t value = 0;

    if (length == 0 || length > 8)
    {
        return false;
    }
    for (size_t at = 0; at < length; at++)
    {
        if (step[at] < '0' || step[at] > '9')
        {
            return false;
        }
        value = value * 10 + (size_t)(step[at] - '0');
    }
    *index = value;
    return true;
}

tb_data_node *tb_data_find(tb_data_node *node, const char *path)
{
    tb_data_node *at = node;
    size_t begin = 0;
    char step[TB_DATA_MOST_NAME] = {0};

    TB_ASSERT(node != NULL && path != NULL);
    if (path[0] == '\0')
    {
        return node;
    }
    for (;;)
    {
        const size_t length = tb_str_length(path);
        const size_t end = tb_data_find_char(path, begin, length, '.');
        const size_t step_length = end - begin;
        size_t index = 0;

        if (step_length >= sizeof(step))
        {
            return NULL;
        }
        memcpy(step, path + begin, step_length);
        step[step_length] = '\0';
        if (at->shape == TB_DATA_OBJECT)
        {
            at = tb_data_get(at, step);
        }
        else if (at->shape == TB_DATA_ARRAY && tb_data_step_index(step, step_length, &index) &&
                 index < at->count)
        {
            at = at->items[index];
        }
        else
        {
            at = NULL;
        }
        if (at == NULL || end == length)
        {
            return at;
        }
        begin = end + 1;
    }
}

/* ---------------------------------------------------------------------------
 * Copies, and nodes from JSON.
 * ------------------------------------------------------------------------- */

/* The scalar part of a node: everything but its items, parent and document. */
static void tb_data_copy_scalar(tb_data_node *node, const tb_data_node *source)
{
    node->shape = source->shape;
    node->field = source->field;
    node->type = source->type;
    node->offset = source->offset;
    node->located = source->located && source->document == node->document;
    node->defaulted = source->defaulted;
    node->boolean = source->boolean;
    node->integral = source->integral;
    node->number = source->number;
    node->integer = source->integer;
    if (source->text != NULL)
    {
        node->text = tb_data_copy_text(node->document, source->text, source->length);
        node->length = source->length;
    }
}

tb_data_node *tb_data_node_copy(tb_data_document *document, tb_data_node *parent,
                                const tb_data_node *source)
{
    /* Each node copied is put on a stack, and its items are copied when it
     * comes off: the copy's depth is not the C stack's. */
    tb_data_node *const top = tb_data_node_new(document, parent);
    const tb_data_node **sources = NULL;
    tb_data_node **copies = NULL;
    size_t count = 0;
    size_t capacity = 0;

    tb_data_copy_scalar(top, source);
    capacity = 16;
    sources =
        (const tb_data_node **)tb_blocks_alloc(&document->blocks, capacity * sizeof(*sources));
    copies = (tb_data_node **)tb_blocks_alloc(&document->blocks, capacity * sizeof(*copies));
    sources[0] = source;
    copies[0] = top;
    count = 1;
    while (count > 0)
    {
        count--;
        const tb_data_node *const from = sources[count];
        tb_data_node *const to = copies[count];
        for (size_t index = 0; index < from->count; index++)
        {
            tb_data_node *item = NULL;
            if (from->shape == TB_DATA_OBJECT)
            {
                item = tb_data_add_member(to, from->keys[index], tb_str_length(from->keys[index]));
            }
            else
            {
                item = tb_data_append(to);
            }
            tb_data_copy_scalar(item, from->items[index]);
            if (count == capacity)
            {
                capacity *= 2;
                sources = (const tb_data_node **)tb_blocks_realloc_array(
                    &document->blocks, sources, capacity, sizeof(*sources));
                copies = (tb_data_node **)tb_blocks_realloc_array(&document->blocks, copies,
                                                                  capacity, sizeof(*copies));
            }
            sources[count] = from->items[index];
            copies[count] = item;
            count++;
        }
    }
    tb_blocks_free(&document->blocks, sources);
    tb_blocks_free(&document->blocks, copies);
    return top;
}

void tb_data_set_copy(tb_data_node *node, const tb_data_node *source)
{
    tb_data_node *copy = NULL;

    TB_ASSERT(node != NULL && source != NULL && node != source);
    copy = tb_data_node_copy(node->document, node->parent, source);
    tb_data_move(copy, node);
}

static void tb_data_scalar_from_json(tb_data_document *document, tb_data_node *node,
                                     const tb_json_value *json)
{
    size_t length = 0;
    const char *text = NULL;

    node->offset = tb_json_offset_of(json);
    node->located = true;
    switch (tb_json_type_of(json))
    {
    case TB_JSON_NULL:
        node->shape = TB_DATA_NULL;
        break;
    case TB_JSON_BOOL:
        node->shape = TB_DATA_BOOL;
        (void)tb_json_as_bool(json, &node->boolean);
        break;
    case TB_JSON_NUMBER:
        node->shape = TB_DATA_NUMBER;
        text = tb_json_as_text(json, &length);
        node->text = tb_data_copy_text(document, text, length);
        node->length = length;
        node->integral = tb_json_as_int64(json, &node->integer);
        if (!tb_json_as_double(json, &node->number))
        {
            /* Beyond a double's range: infinite, which the check refuses. */
            node->number = text[0] == '-' ? -HUGE_VAL : HUGE_VAL;
        }
        break;
    case TB_JSON_STRING:
        node->shape = TB_DATA_STRING;
        text = tb_json_as_text(json, &length);
        node->text = tb_data_copy_text(document, text, length);
        node->length = length;
        break;
    case TB_JSON_ARRAY:
        node->shape = TB_DATA_ARRAY;
        break;
    case TB_JSON_OBJECT:
        node->shape = TB_DATA_OBJECT;
        break;
    }
}

tb_data_node *tb_data_node_from_json(tb_data_document *document, const tb_json_value *json)
{
    tb_data_node *const top = tb_data_node_new(document, NULL);
    const tb_json_value **sources = NULL;
    tb_data_node **nodes = NULL;
    size_t count = 0;
    size_t capacity = 16;

    tb_data_scalar_from_json(document, top, json);
    sources =
        (const tb_json_value **)tb_blocks_alloc(&document->blocks, capacity * sizeof(*sources));
    nodes = (tb_data_node **)tb_blocks_alloc(&document->blocks, capacity * sizeof(*nodes));
    sources[0] = json;
    nodes[0] = top;
    count = 1;
    while (count > 0)
    {
        count--;
        const tb_json_value *const from = sources[count];
        tb_data_node *const to = nodes[count];
        const size_t items = tb_json_count(from);
        for (size_t index = 0; index < items; index++)
        {
            const tb_json_value *value = NULL;
            tb_data_node *item = NULL;
            if (to->shape == TB_DATA_OBJECT)
            {
                const char *key = NULL;
                size_t key_length = 0;
                value = tb_json_member_at(from, index, &key, &key_length);
                item = tb_data_add_member(to, key, key_length);
            }
            else
            {
                value = tb_json_at(from, index);
                item = tb_data_append(to);
            }
            tb_data_scalar_from_json(document, item, value);
            if (count == capacity)
            {
                capacity *= 2;
                sources = (const tb_json_value **)tb_blocks_realloc_array(
                    &document->blocks, sources, capacity, sizeof(*sources));
                nodes = (tb_data_node **)tb_blocks_realloc_array(&document->blocks, nodes, capacity,
                                                                 sizeof(*nodes));
            }
            sources[count] = value;
            nodes[count] = item;
            count++;
        }
    }
    tb_blocks_free(&document->blocks, sources);
    tb_blocks_free(&document->blocks, nodes);
    return top;
}

/* ---------------------------------------------------------------------------
 * Where a node is: its line and column, and its JSON path.
 * ------------------------------------------------------------------------- */

bool tb_data_node_locate(const tb_data_node *node, size_t *line, size_t *column)
{
    const tb_data_document *const document = node->document;
    size_t line_start = 0;

    *line = 0;
    *column = 0;
    /* A value the file left out is where the object that lacks it is. */
    while (!node->located && node->parent != NULL)
    {
        node = node->parent;
    }
    if (!node->located || document->text == NULL || node->offset > document->text_length)
    {
        return false;
    }
    *line = 1;
    for (size_t index = 0; index < node->offset; index++)
    {
        if (document->text[index] == '\n')
        {
            (*line)++;
            line_start = index + 1;
        }
    }
    *column = node->offset - line_start + 1;
    return true;
}

/* A key written after a dot when it is a plain word, else in brackets and quotes. */
static bool tb_data_plain_key(const char *key)
{
    if (key[0] == '\0')
    {
        return false;
    }
    for (size_t index = 0; key[index] != '\0'; index++)
    {
        const char c = key[index];
        const bool word = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                          (c >= '0' && c <= '9') || c == '_' || c == '-';
        if (!word)
        {
            return false;
        }
    }
    return true;
}

/* Text added to a buffer, cut short at its end; `used` counts all of it. */
static void tb_data_path_append(char *buffer, size_t capacity, size_t *used, const char *text,
                                size_t length)
{
    for (size_t index = 0; index < length; index++)
    {
        if (*used + 1 < capacity)
        {
            buffer[*used] = text[index];
            buffer[*used + 1] = '\0';
        }
        (*used)++;
    }
}

static void tb_data_path_step(char *buffer, size_t capacity, size_t *used,
                              const tb_data_node *parent, const tb_data_node *child)
{
    size_t index = 0;
    char number[32] = {0};

    while (index < parent->count && parent->items[index] != child)
    {
        index++;
    }
    if (index == parent->count)
    {
        /* A node taken out of its parent: say so rather than name another. */
        tb_data_path_append(buffer, capacity, used, "[?]", 3);
        return;
    }
    if (parent->shape == TB_DATA_ARRAY)
    {
        const size_t length = tb_fmt_buffer(number, sizeof(number), "[%zu]", index);
        tb_data_path_append(buffer, capacity, used, number, length);
        return;
    }
    const char *const key = parent->keys[index];
    if (tb_data_plain_key(key))
    {
        tb_data_path_append(buffer, capacity, used, ".", 1);
        tb_data_path_append(buffer, capacity, used, key, tb_str_length(key));
        return;
    }
    tb_data_path_append(buffer, capacity, used, "[\"", 2);
    for (size_t at = 0; key[at] != '\0'; at++)
    {
        if (key[at] == '"' || key[at] == '\\')
        {
            tb_data_path_append(buffer, capacity, used, "\\", 1);
        }
        tb_data_path_append(buffer, capacity, used, &key[at], 1);
    }
    tb_data_path_append(buffer, capacity, used, "\"]", 2);
}

size_t tb_data_node_path(const tb_data_node *node, char *buffer, size_t capacity)
{
    const tb_data_node **chain = NULL;
    size_t depth = 0;
    size_t used = 0;

    TB_ASSERT(node != NULL && buffer != NULL && capacity > 0);
    buffer[0] = '\0';
    for (const tb_data_node *at = node; at->parent != NULL; at = at->parent)
    {
        depth++;
    }
    chain = (const tb_data_node **)tb_blocks_alloc(&node->document->blocks,
                                                   (depth + 1) * sizeof(*chain));
    {
        size_t index = depth;
        for (const tb_data_node *at = node; at != NULL; at = at->parent)
        {
            chain[index] = at;
            if (index == 0)
            {
                break;
            }
            index--;
        }
    }
    tb_data_path_append(buffer, capacity, &used, "$", 1);
    for (size_t index = 1; index <= depth; index++)
    {
        tb_data_path_step(buffer, capacity, &used, chain[index - 1], chain[index]);
    }
    tb_blocks_free(&node->document->blocks, chain);
    return used;
}

/* ---------------------------------------------------------------------------
 * Members in order.
 * ------------------------------------------------------------------------- */

typedef struct tb_data_order_context
{
    const tb_data_node *object;
    const char *order_field;
} tb_data_order_context;

/* A member's order: its order field when it has an integer one, else 0. */
static int64_t tb_data_member_order(const tb_data_order_context *context, size_t index)
{
    const tb_data_node *order = NULL;

    if (context->order_field == NULL)
    {
        return 0;
    }
    order = tb_data_get(context->object->items[index], context->order_field);
    return order != NULL && order->shape == TB_DATA_NUMBER ? tb_data_int(order) : 0;
}

static int tb_data_compare_members(const void *left, const void *right, void *context)
{
    const tb_data_order_context *const order = (const tb_data_order_context *)context;
    const size_t left_index = *(const size_t *)left;
    const size_t right_index = *(const size_t *)right;
    const int64_t left_order = tb_data_member_order(order, left_index);
    const int64_t right_order = tb_data_member_order(order, right_index);

    if (left_order != right_order)
    {
        return left_order < right_order ? -1 : 1;
    }
    return tb_str_compare(order->object->keys[left_index], order->object->keys[right_index]);
}

void tb_data_sorted_members(const tb_data_node *object, const char *order_field, size_t *order)
{
    tb_data_order_context context = {.object = object, .order_field = order_field};

    for (size_t index = 0; index < object->count; index++)
    {
        order[index] = index;
    }
    tb_sort(order, object->count, sizeof(size_t), tb_data_compare_members, &context);
}
