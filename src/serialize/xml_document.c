/* A document: its text once, decoded in place, and nodes and attributes that
 * say where in it their names and values are. They are kept in blocks, so that
 * a number finds its node at once and nothing is moved as the document grows. */
#include "xml_internal.h"

#include "badger/assert.h"

#include <string.h>

#define TB_XML_BLOCK_SHIFT 10
#define TB_XML_BLOCK_COUNT ((size_t)1 << TB_XML_BLOCK_SHIFT)
#define TB_XML_BLOCK_MASK (TB_XML_BLOCK_COUNT - 1)

/* Where a text is in the document's. */
typedef struct tb_xml_range
{
    uint32_t offset;
    uint32_t length;
} tb_xml_range;

typedef struct tb_xml_item
{
    tb_xml_range name;
    /* An element's first attribute and how many; any other node's text. */
    tb_xml_range value;
    uint32_t parent;
    uint32_t first;
    uint32_t next; /* While an element is open, the last node in it. */
    uint32_t source;
    tb_xml_kind kind;
} tb_xml_item;

typedef struct tb_xml_pair
{
    tb_xml_range name;
    tb_xml_range value;
} tb_xml_pair;

struct tb_xml_document
{
    char *text;
    size_t length;
    uint32_t **lines; /* Where each line begins. */
    size_t line_count;
    tb_xml_item **items;
    size_t item_count;
    tb_xml_pair **pairs;
    size_t pair_count;
    tb_xml_node first;
    tb_xml_node root;
    tb_xml_encoding encoding;
    bool has_doctype;
    tb_xml_doctype doctype;
};

/* What is known only while a document is built. */
typedef struct tb_xml_builder
{
    tb_arena *arena;
    tb_xml_document *document;
    unsigned flags;
    tb_xml_node open;   /* The element open, or none. */
    tb_xml_node last;   /* The last node beside the root. */
    bool last_is_space; /* The newest node is text that may turn out to be indentation. */
} tb_xml_builder;

static tb_xml_item *tb_xml_item_at(const tb_xml_document *document, tb_xml_node node)
{
    TB_ASSERT(document != NULL && node != TB_XML_NO_NODE && node <= document->item_count);
    return &document->items[(node - 1) >> TB_XML_BLOCK_SHIFT][(node - 1) & TB_XML_BLOCK_MASK];
}

static tb_xml_pair *tb_xml_pair_at(const tb_xml_document *document, size_t index)
{
    return &document->pairs[index >> TB_XML_BLOCK_SHIFT][index & TB_XML_BLOCK_MASK];
}

static tb_text tb_xml_part(const tb_xml_document *document, tb_xml_range range)
{
    return tb_text_make(document->text + range.offset, range.length);
}

static tb_xml_range tb_xml_range_of(const tb_xml_document *document, tb_text part)
{
    tb_xml_range range = TB_ZERO;
    if (part.length > 0)
    {
        range.offset = (uint32_t)(part.bytes - document->text);
        range.length = (uint32_t)part.length;
    }
    return range;
}

/* -------------------------------------------------------------------------
 * Building.
 * ------------------------------------------------------------------------- */

/* Decode a text where it is. */
static tb_xml_range tb_xml_settle(tb_xml_document *document, tb_text part, tb_xml_text_kind kind,
                                  bool escaped)
{
    tb_xml_range range = tb_xml_range_of(document, part);
    if (escaped)
    {
        range.length = (uint32_t)tb_xml_unescape(part, kind, document->text + range.offset);
    }
    return range;
}

/* A table of blocks that has room for `most` of what they hold; no block is made yet. */
static void *tb_xml_new_table(tb_arena *arena, size_t most)
{
    return tb_arena_try_calloc(arena, (most >> TB_XML_BLOCK_SHIFT) + 1, sizeof(void *),
                               TB_ALIGN_OF(void *));
}

static bool tb_xml_add_line(tb_xml_builder *builder, size_t start)
{
    tb_xml_document *const document = builder->document;
    const size_t block = document->line_count >> TB_XML_BLOCK_SHIFT;
    if (document->lines[block] == NULL)
    {
        document->lines[block] = (uint32_t *)tb_arena_try_alloc(
            builder->arena, TB_XML_BLOCK_COUNT * sizeof(uint32_t), TB_ALIGN_OF(uint32_t));
        if (document->lines[block] == NULL)
        {
            return false;
        }
    }
    document->lines[block][document->line_count & TB_XML_BLOCK_MASK] = (uint32_t)start;
    document->line_count++;
    return true;
}

/* Whether one of the eight bytes of a word is a byte. */
static bool tb_xml_word_has(uint64_t word, char byte)
{
    static const uint64_t ones = 0x0101010101010101ull;
    const uint64_t zeros = word ^ (ones * (unsigned char)byte);
    return ((zeros - ones) & ~zeros & (ones << 7)) != 0;
}

/* The next line feed or carriage return from a place on, or the end of the text. */
static size_t tb_xml_find_line_end(const tb_xml_document *document, size_t at)
{
    uint64_t word = 0;
    while (document->length - at >= sizeof(word))
    {
        memcpy(&word, document->text + at, sizeof(word));
        if (tb_xml_word_has(word, '\n') || tb_xml_word_has(word, '\r'))
        {
            break;
        }
        at += sizeof(word);
    }
    while (at < document->length && document->text[at] != '\n' && document->text[at] != '\r')
    {
        at++;
    }
    return at;
}

/* Make the tables, and find where the lines begin before decoding moves anything. */
static tb_xml_result tb_xml_survey(tb_xml_builder *builder)
{
    tb_xml_document *const document = builder->document;
    /* The shortest element is four bytes, and may have one byte of text before
     * it. The shortest attribute is five. A line may be one byte. */
    document->items = (tb_xml_item **)tb_xml_new_table(builder->arena, document->length / 2);
    document->pairs = (tb_xml_pair **)tb_xml_new_table(builder->arena, document->length / 5);
    document->lines = (uint32_t **)tb_xml_new_table(builder->arena, document->length + 1);
    if (document->items == NULL || document->pairs == NULL || document->lines == NULL ||
        !tb_xml_add_line(builder, 0))
    {
        return TB_XML_NO_MEMORY;
    }
    for (size_t index = tb_xml_find_line_end(document, 0); index < document->length;
         index = tb_xml_find_line_end(document, index + 1))
    {
        const char byte = document->text[index];
        /* A carriage return before a line feed is one line end with it. */
        if (byte == '\r' && index + 1 < document->length && document->text[index + 1] == '\n')
        {
            continue;
        }
        if (!tb_xml_add_line(builder, index + 1))
        {
            return TB_XML_NO_MEMORY;
        }
    }
    return TB_XML_OK;
}

static size_t tb_xml_line_start(const tb_xml_document *document, size_t line)
{
    return document->lines[line >> TB_XML_BLOCK_SHIFT][line & TB_XML_BLOCK_MASK];
}

static void tb_xml_find_line(const tb_xml_document *document, size_t offset, size_t *line,
                             size_t *column)
{
    size_t low = 0;
    size_t high = document->line_count;
    while (high - low > 1)
    {
        const size_t middle = low + (high - low) / 2;
        if (tb_xml_line_start(document, middle) <= offset)
        {
            low = middle;
        }
        else
        {
            high = middle;
        }
    }
    *line = low + 1;
    *column = offset - tb_xml_line_start(document, low) + 1;
}

/* The link that holds the last node of the element open, or of the document. */
static tb_xml_node *tb_xml_last_of(tb_xml_builder *builder)
{
    return builder->open == TB_XML_NO_NODE
               ? &builder->last
               : &tb_xml_item_at(builder->document, builder->open)->next;
}

static tb_xml_node *tb_xml_first_of(tb_xml_builder *builder)
{
    return builder->open == TB_XML_NO_NODE
               ? &builder->document->first
               : &tb_xml_item_at(builder->document, builder->open)->first;
}

/* Take back the newest node, when it is white space that something else follows. */
static void tb_xml_drop_space(tb_xml_builder *builder)
{
    tb_xml_node *const first = tb_xml_first_of(builder);
    if (builder->last_is_space && *first == *tb_xml_last_of(builder))
    {
        TB_ASSERT(*first == builder->document->item_count);
        builder->document->item_count--;
        *first = TB_XML_NO_NODE;
        *tb_xml_last_of(builder) = TB_XML_NO_NODE;
    }
    builder->last_is_space = false;
}

/* Add a node after the last of the element open; NULL when there is no memory. */
static tb_xml_item *tb_xml_add(tb_xml_builder *builder, tb_xml_kind kind, size_t source)
{
    tb_xml_document *const document = builder->document;
    const size_t block = document->item_count >> TB_XML_BLOCK_SHIFT;
    tb_xml_item *item = NULL;
    tb_xml_node *last = NULL;
    tb_xml_node node = TB_XML_NO_NODE;
    if (document->items[block] == NULL)
    {
        document->items[block] = (tb_xml_item *)tb_arena_try_alloc(
            builder->arena, TB_XML_BLOCK_COUNT * sizeof(tb_xml_item), TB_ALIGN_OF(tb_xml_item));
        if (document->items[block] == NULL)
        {
            return NULL;
        }
    }
    node = (tb_xml_node)++document->item_count;
    item = tb_xml_item_at(document, node);
    memset(item, 0, sizeof(*item));
    item->kind = kind;
    item->parent = builder->open;
    item->source = (uint32_t)source;
    last = tb_xml_last_of(builder);
    if (*last == TB_XML_NO_NODE)
    {
        *tb_xml_first_of(builder) = node;
    }
    else
    {
        tb_xml_item_at(document, *last)->next = node;
    }
    *last = node;
    return item;
}

static tb_xml_result tb_xml_add_pairs(tb_xml_builder *builder, tb_xml_item *item,
                                      const tb_xml_token *token)
{
    tb_xml_document *const document = builder->document;
    item->value.offset = (uint32_t)document->pair_count;
    item->value.length = (uint32_t)token->attribute_count;
    for (size_t index = 0; index < token->attribute_count; index++)
    {
        const tb_xml_attribute *const attribute = &token->attributes[index];
        const size_t block = document->pair_count >> TB_XML_BLOCK_SHIFT;
        tb_xml_pair *pair = NULL;
        if (document->pairs[block] == NULL)
        {
            document->pairs[block] = (tb_xml_pair *)tb_arena_try_alloc(
                builder->arena, TB_XML_BLOCK_COUNT * sizeof(tb_xml_pair), TB_ALIGN_OF(tb_xml_pair));
            if (document->pairs[block] == NULL)
            {
                return TB_XML_NO_MEMORY;
            }
        }
        pair = tb_xml_pair_at(document, document->pair_count++);
        pair->name = tb_xml_range_of(document, attribute->name);
        pair->value =
            tb_xml_settle(document, attribute->value, TB_XML_ATTRIBUTE_VALUE, attribute->escaped);
    }
    return TB_XML_OK;
}

static tb_xml_result tb_xml_build_start(tb_xml_builder *builder, const tb_xml_token *token)
{
    tb_xml_item *item = NULL;
    tb_xml_result result = TB_XML_OK;
    tb_xml_drop_space(builder);
    item = tb_xml_add(builder, TB_XML_ELEMENT, token->offset);
    if (item == NULL)
    {
        return TB_XML_NO_MEMORY;
    }
    item->name = tb_xml_range_of(builder->document, token->name);
    result = tb_xml_add_pairs(builder, item, token);
    if (builder->open == TB_XML_NO_NODE)
    {
        builder->document->root = (tb_xml_node)builder->document->item_count;
    }
    builder->open = (tb_xml_node)builder->document->item_count;
    return result;
}

static void tb_xml_build_end(tb_xml_builder *builder)
{
    tb_xml_item *const item = tb_xml_item_at(builder->document, builder->open);
    item->next = TB_XML_NO_NODE;
    builder->open = item->parent;
    builder->last_is_space = false;
}

/* Put a text after the one before it, when only what is not kept was between them. */
static void tb_xml_join(tb_xml_document *document, tb_xml_item *item, tb_xml_range added)
{
    if (added.length > 0)
    {
        if (item->value.length == 0)
        {
            item->value.offset = added.offset;
        }
        memmove(document->text + item->value.offset + item->value.length,
                document->text + added.offset, added.length);
        item->value.length += added.length;
    }
}

/* Whether an element begins where a text ends. */
static bool tb_xml_leads_to_element(const tb_xml_document *document, const tb_xml_token *token)
{
    const size_t end = token->offset + token->text.length;
    return end + 1 < document->length && document->text[end] == '<' &&
           document->text[end + 1] != '/' && document->text[end + 1] != '!' &&
           document->text[end + 1] != '?';
}

static tb_xml_result tb_xml_build_text(tb_xml_builder *builder, const tb_xml_token *token)
{
    tb_xml_document *const document = builder->document;
    const bool section = token->event == TB_XML_EVENT_CDATA;
    const bool space =
        (builder->flags & TB_XML_KEEP_SPACE) == 0 && !section && tb_xml_is_blank(token->text);
    const tb_xml_node last = *tb_xml_last_of(builder);
    tb_xml_item *item = last == TB_XML_NO_NODE ? NULL : tb_xml_item_at(document, last);
    const tb_xml_range text = tb_xml_settle(
        document, token->text, section ? TB_XML_LITERAL : TB_XML_CONTENT, token->escaped);
    if (item != NULL && item->kind == TB_XML_TEXT)
    {
        tb_xml_join(document, item, text);
        builder->last_is_space = builder->last_is_space && space;
        return TB_XML_OK;
    }
    if (space && (item != NULL || tb_xml_leads_to_element(document, token)))
    {
        return TB_XML_OK;
    }
    item = tb_xml_add(builder, TB_XML_TEXT, token->offset);
    if (item == NULL)
    {
        return TB_XML_NO_MEMORY;
    }
    item->value = text;
    builder->last_is_space = space;
    return TB_XML_OK;
}

static tb_xml_result tb_xml_build_note(tb_xml_builder *builder, const tb_xml_token *token)
{
    const bool comment = token->event == TB_XML_EVENT_COMMENT;
    tb_xml_item *item = NULL;
    if ((builder->flags & TB_XML_KEEP_COMMENTS) == 0)
    {
        return TB_XML_OK;
    }
    tb_xml_drop_space(builder);
    item = tb_xml_add(builder, comment ? TB_XML_COMMENT : TB_XML_INSTRUCTION, token->offset);
    if (item == NULL)
    {
        return TB_XML_NO_MEMORY;
    }
    item->name = tb_xml_range_of(builder->document, token->name);
    item->value = tb_xml_settle(builder->document, token->text, TB_XML_LITERAL, token->escaped);
    return TB_XML_OK;
}

static void tb_xml_build_doctype(tb_xml_builder *builder, const tb_xml_token *token)
{
    tb_xml_doctype *const doctype = &builder->document->doctype;
    builder->document->has_doctype = true;
    doctype->name = token->name;
    for (size_t index = 0; index < token->attribute_count; index++)
    {
        const tb_xml_attribute *const attribute = &token->attributes[index];
        if (tb_text_equal(attribute->name, TB_TEXT("public")))
        {
            doctype->public_id = attribute->value;
        }
        else
        {
            doctype->system_id = attribute->value;
        }
    }
}

/* The encoding a declaration names must be the one the file is in. */
static bool tb_xml_agrees(const tb_xml_document *document, const tb_xml_token *token,
                          tb_text *encoding)
{
    for (size_t index = 0; index < token->attribute_count; index++)
    {
        if (tb_text_equal(token->attributes[index].name, TB_TEXT("encoding")))
        {
            *encoding = token->attributes[index].value;
            return tb_text_equal_ascii_case(*encoding, TB_TEXT("UTF-8")) ==
                   (document->encoding == TB_XML_UTF8);
        }
    }
    return true;
}

static tb_xml_result tb_xml_build_event(tb_xml_builder *builder, const tb_xml_token *token)
{
    switch (token->event)
    {
    case TB_XML_EVENT_DOCTYPE:
        tb_xml_build_doctype(builder, token);
        return TB_XML_OK;
    case TB_XML_EVENT_START_ELEMENT:
        return tb_xml_build_start(builder, token);
    case TB_XML_EVENT_END_ELEMENT:
        tb_xml_build_end(builder);
        return TB_XML_OK;
    case TB_XML_EVENT_TEXT:
    case TB_XML_EVENT_CDATA:
        return tb_xml_build_text(builder, token);
    case TB_XML_EVENT_COMMENT:
    case TB_XML_EVENT_INSTRUCTION:
        return tb_xml_build_note(builder, token);
    case TB_XML_EVENT_DECLARATION:
    case TB_XML_EVENT_END:
        break;
    }
    return TB_XML_OK;
}

/* Read the whole text into the document. */
static tb_xml_result tb_xml_build(tb_xml_builder *builder, const tb_xml_options *options,
                                  tb_xml_error *error)
{
    tb_xml_document *const document = builder->document;
    const tb_text text = tb_text_make(document->text, document->length);
    const tb_text nothing = TB_ZERO;
    tb_xml_reader *reader = NULL;
    tb_xml_token token = TB_ZERO;
    tb_xml_result result = tb_xml_reader_create(text, options, NULL, &reader);
    if (result != TB_XML_OK)
    {
        tb_xml_describe(error, result, text, 0, "out of memory", nothing);
        return result;
    }
    do
    {
        tb_text encoding = TB_ZERO;
        result = tb_xml_read_event(reader, &token);
        if (result != TB_XML_OK)
        {
            tb_xml_reader_error(reader, error);
            break;
        }
        if (token.event == TB_XML_EVENT_DECLARATION && !tb_xml_agrees(document, &token, &encoding))
        {
            result = TB_XML_BAD_ENCODING;
            tb_xml_describe(error, result, text, (size_t)(encoding.bytes - text.bytes),
                            "the file is not in the encoding it says", encoding);
            break;
        }
        result = tb_xml_build_event(builder, &token);
        if (result != TB_XML_OK)
        {
            tb_xml_describe(error, result, text, token.offset, "out of memory", nothing);
            break;
        }
    } while (token.event != TB_XML_EVENT_END);
    tb_xml_reader_destroy(reader);
    if (result != TB_XML_OK)
    {
        /* Decoding in place may have moved line ends, so the text no longer tells its lines. */
        tb_xml_find_line(document, error->offset, &error->line, &error->column);
    }
    return result;
}

tb_xml_result tb_xml_parse(const void *bytes, size_t length, const tb_xml_options *options,
                           tb_arena *arena, const tb_xml_document **document, tb_xml_error *error)
{
    tb_xml_error failure = TB_ZERO;
    tb_xml_builder builder = TB_ZERO;
    tb_xml_encoding encoding = TB_XML_UTF8;
    tb_text text = TB_ZERO;
    const tb_text nothing = TB_ZERO;
    tb_xml_result result = TB_XML_OK;
    TB_ASSERT(arena != NULL && document != NULL);
    *document = NULL;
    failure.reason = "";
    /* Places in the text are kept in 32 bits. */
    if (options != NULL && options->max_length >= UINT32_MAX)
    {
        result = TB_XML_INVALID;
        tb_xml_describe(&failure, result, nothing, 0, "options that are not known or too large",
                        nothing);
        goto done;
    }
    result = tb_xml_decode(bytes, length, options != NULL ? options->max_length : 0, arena, &text,
                           &encoding, &failure);
    if (result != TB_XML_OK)
    {
        goto done;
    }
    builder.arena = arena;
    builder.flags = options != NULL ? options->flags : 0;
    builder.document = (tb_xml_document *)tb_arena_try_calloc(arena, 1, sizeof(*builder.document),
                                                              TB_ALIGN_OF(tb_xml_document));
    if (builder.document != NULL)
    {
        /* The text was made in the arena for this document alone. */
        builder.document->text = (char *)(uintptr_t)text.bytes;
        builder.document->length = text.length;
        builder.document->encoding = encoding;
    }
    if (builder.document == NULL || tb_xml_survey(&builder) != TB_XML_OK)
    {
        result = TB_XML_NO_MEMORY;
        tb_xml_describe(&failure, result, nothing, 0, "out of memory", nothing);
        goto done;
    }
    result = tb_xml_build(&builder, options, &failure);
    if (result == TB_XML_OK)
    {
        *document = builder.document;
    }
done:
    if (error != NULL)
    {
        *error = failure;
    }
    return result;
}

/* -------------------------------------------------------------------------
 * Reading a document.
 * ------------------------------------------------------------------------- */

tb_xml_node tb_xml_root(const tb_xml_document *document)
{
    TB_ASSERT(document != NULL);
    return document->root;
}

size_t tb_xml_node_count(const tb_xml_document *document)
{
    TB_ASSERT(document != NULL);
    return document->item_count;
}

tb_xml_encoding tb_xml_encoding_of(const tb_xml_document *document)
{
    TB_ASSERT(document != NULL);
    return document->encoding;
}

bool tb_xml_doctype_of(const tb_xml_document *document, tb_xml_doctype *doctype)
{
    TB_ASSERT(document != NULL && doctype != NULL);
    if (document->has_doctype)
    {
        *doctype = document->doctype;
    }
    return document->has_doctype;
}

tb_xml_kind tb_xml_kind_of(const tb_xml_document *document, tb_xml_node node)
{
    return tb_xml_item_at(document, node)->kind;
}

tb_text tb_xml_name(const tb_xml_document *document, tb_xml_node node)
{
    const tb_text nothing = TB_ZERO;
    return node == TB_XML_NO_NODE ? nothing
                                  : tb_xml_part(document, tb_xml_item_at(document, node)->name);
}

tb_text tb_xml_text(const tb_xml_document *document, tb_xml_node node)
{
    const tb_text nothing = TB_ZERO;
    const tb_xml_item *item = NULL;
    if (node == TB_XML_NO_NODE)
    {
        return nothing;
    }
    item = tb_xml_item_at(document, node);
    if (item->kind == TB_XML_ELEMENT)
    {
        if (item->first == TB_XML_NO_NODE)
        {
            return nothing;
        }
        item = tb_xml_item_at(document, item->first);
        if (item->kind != TB_XML_TEXT || item->next != TB_XML_NO_NODE)
        {
            return nothing;
        }
    }
    return tb_xml_part(document, item->value);
}

tb_xml_node tb_xml_parent(const tb_xml_document *document, tb_xml_node node)
{
    return tb_xml_item_at(document, node)->parent;
}

tb_xml_node tb_xml_first(const tb_xml_document *document, tb_xml_node node)
{
    TB_ASSERT(document != NULL);
    return node == TB_XML_NO_NODE ? document->first : tb_xml_item_at(document, node)->first;
}

tb_xml_node tb_xml_next(const tb_xml_document *document, tb_xml_node node)
{
    return tb_xml_item_at(document, node)->next;
}

/* The first element of a name among a node and those after it. */
static tb_xml_node tb_xml_seek(const tb_xml_document *document, tb_xml_node node, tb_text name)
{
    while (node != TB_XML_NO_NODE)
    {
        const tb_xml_item *const item = tb_xml_item_at(document, node);
        if (item->kind == TB_XML_ELEMENT &&
            (name.length == 0 || tb_text_equal(tb_xml_part(document, item->name), name)))
        {
            break;
        }
        node = item->next;
    }
    return node;
}

tb_xml_node tb_xml_child(const tb_xml_document *document, tb_xml_node node, tb_text name)
{
    TB_ASSERT(document != NULL);
    return node == TB_XML_NO_NODE
               ? TB_XML_NO_NODE
               : tb_xml_seek(document, tb_xml_item_at(document, node)->first, name);
}

tb_xml_node tb_xml_next_named(const tb_xml_document *document, tb_xml_node node, tb_text name)
{
    return tb_xml_seek(document, tb_xml_item_at(document, node)->next, name);
}

size_t tb_xml_attribute_count(const tb_xml_document *document, tb_xml_node node)
{
    const tb_xml_item *const item = tb_xml_item_at(document, node);
    return item->kind == TB_XML_ELEMENT ? item->value.length : 0;
}

void tb_xml_attribute_at(const tb_xml_document *document, tb_xml_node node, size_t index,
                         tb_text *name, tb_text *value)
{
    const tb_xml_item *const item = tb_xml_item_at(document, node);
    const tb_xml_pair *pair = NULL;
    TB_ASSERT(item->kind == TB_XML_ELEMENT && index < item->value.length);
    TB_ASSERT(name != NULL && value != NULL);
    pair = tb_xml_pair_at(document, item->value.offset + index);
    *name = tb_xml_part(document, pair->name);
    *value = tb_xml_part(document, pair->value);
}

bool tb_xml_find_attribute(const tb_xml_document *document, tb_xml_node node, tb_text name,
                           tb_text *value)
{
    const size_t count = tb_xml_attribute_count(document, node);
    TB_ASSERT(value != NULL);
    for (size_t index = 0; index < count; index++)
    {
        tb_text found = TB_ZERO;
        tb_text held = TB_ZERO;
        tb_xml_attribute_at(document, node, index, &found, &held);
        if (tb_text_equal(found, name))
        {
            *value = held;
            return true;
        }
    }
    return false;
}

size_t tb_xml_locate(const tb_xml_document *document, tb_xml_node node, size_t *line,
                     size_t *column)
{
    const size_t offset = tb_xml_item_at(document, node)->source;
    TB_ASSERT(line != NULL && column != NULL);
    tb_xml_find_line(document, offset, line, column);
    return offset;
}
