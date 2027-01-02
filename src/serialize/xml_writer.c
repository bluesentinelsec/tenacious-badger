/* The XML writer: elements to a stream, through a buffer, with the structure and every text checked
 * before any of it is written. Writing a document walks it by its own links. */
#include "xml_internal.h"

#include "badger/assert.h"
#include "badger/language.h"
#include "badger/utf8.h"

#include <string.h>

#define WRITER_BUFFER ((size_t)4096)
#define INDENT_WIDTH ((size_t)2)
#define FIRST_LEVELS ((size_t)16)
#define FIRST_NAMES ((size_t)256)

/* An element that is open. */
typedef struct xml_level
{
    size_t name; /* Where in the names. */
    size_t name_length;
    bool has_markup; /* Something but text is in it. */
    bool is_mixed;   /* Text is in it, so that no space may be added. */
} xml_level;

struct tb_xml_writer
{
    tb_allocator allocator;
    tb_stream sink;
    tb_xml_style style;
    tb_xml_result failure;
    xml_level *levels;
    size_t depth;
    size_t level_capacity;
    /* The names of the open elements, and after them those of the attributes of the tag that is
     * open, each with a NUL after it. */
    char *names;
    size_t name_bytes;
    size_t name_capacity;
    bool is_begun;    /* Something is written. */
    bool is_tag_open; /* `<name` is written, and its `>` is not. */
    bool has_doctype;
    bool has_root;
    bool is_finished;
    size_t used;
    char buffer[WRITER_BUFFER];
};

/* ---------------------------------------------------------------------------
 * Output.
 * ------------------------------------------------------------------------- */

static void flush(tb_xml_writer *writer)
{
    if (writer->failure == TB_XML_OK && writer->used > 0 &&
        tb_stream_write_all(&writer->sink, writer->buffer, writer->used) != TB_STREAM_OK)
    {
        writer->failure = TB_XML_OUTPUT_FAILED;
    }
    writer->used = 0;
}

static void put(tb_xml_writer *writer, tb_text text)
{
    while (text.length > 0 && writer->failure == TB_XML_OK)
    {
        const size_t room = WRITER_BUFFER - writer->used;
        const size_t piece = text.length < room ? text.length : room;
        memcpy(writer->buffer + writer->used, text.bytes, piece);
        writer->used += piece;
        text = tb_text_sub(text, piece, text.length);
        if (writer->used == WRITER_BUFFER)
        {
            flush(writer);
        }
    }
}

/* Write what must not be read as markup, and what a reader would not give back as it is: each as a
 * reference. In an attribute that is any white space but a space too. */
static void put_escaped(tb_xml_writer *writer, tb_text text, bool is_attribute)
{
    size_t from = 0;
    for (size_t at = 0; at < text.length; at++)
    {
        tb_text reference = TB_ZERO;
        switch (text.bytes[at])
        {
        case '&':
            reference = TB_TEXT("&amp;");
            break;
        case '<':
            reference = TB_TEXT("&lt;");
            break;
        case '>':
            reference = TB_TEXT("&gt;");
            break;
        case '\r':
            reference = TB_TEXT("&#13;");
            break;
        case '"':
            reference = is_attribute ? TB_TEXT("&quot;") : reference;
            break;
        case '\t':
            reference = is_attribute ? TB_TEXT("&#9;") : reference;
            break;
        case '\n':
            reference = is_attribute ? TB_TEXT("&#10;") : reference;
            break;
        default:
            break;
        }
        if (reference.length > 0)
        {
            put(writer, tb_text_sub(text, from, at));
            put(writer, reference);
            from = at + 1;
        }
    }
    put(writer, tb_text_sub(text, from, text.length));
}

/* A line break, and the indentation of a depth. */
static void put_line(tb_xml_writer *writer, size_t depth)
{
    static const char spaces[] = "                                ";
    size_t indent = depth * INDENT_WIDTH;
    put(writer, TB_TEXT("\n"));
    while (indent > 0)
    {
        const size_t piece = indent < sizeof(spaces) - 1 ? indent : sizeof(spaces) - 1;
        put(writer, tb_text_make(spaces, piece));
        indent -= piece;
    }
}

/* ---------------------------------------------------------------------------
 * What can be written.
 * ------------------------------------------------------------------------- */

static bool is_writable(tb_text text)
{
    size_t wrong = 0;
    if (!tb_utf8_validate(text.bytes, text.length, &wrong))
    {
        return false;
    }
    for (size_t at = 0; at < text.length; at++)
    {
        if (tb_xml_is_forbidden_at(text, at))
        {
            return false;
        }
    }
    return true;
}

static bool has(tb_text text, tb_text other)
{
    return tb_text_find(text, 0, text.length, other) != TB_TEXT_NOT_FOUND;
}

/* Whether text may stand in a comment or an instruction, where nothing can be escaped. */
static bool is_plain(tb_text text)
{
    return is_writable(text) && !has(text, TB_TEXT("\r"));
}

static tb_xml_result refuse(tb_xml_writer *writer, tb_xml_result why)
{
    writer->failure = why;
    return why;
}

/* ---------------------------------------------------------------------------
 * Structure.
 * ------------------------------------------------------------------------- */

static xml_level *innermost(tb_xml_writer *writer)
{
    return writer->depth == 0 ? NULL : &writer->levels[writer->depth - 1];
}

/* Whether a call goes on: nothing has failed, and the document is not finished. */
static bool goes_on(const tb_xml_writer *writer)
{
    TB_ASSERT(writer != NULL);
    TB_ASSERT_MSG(!writer->is_finished, "the document is finished");
    return writer->failure == TB_XML_OK;
}

static void close_tag(tb_xml_writer *writer)
{
    const xml_level *const level = innermost(writer);
    if (writer->is_tag_open && level != NULL)
    {
        put(writer, TB_TEXT(">"));
        writer->is_tag_open = false;
        /* The attributes' names are done with. */
        writer->name_bytes = level->name + level->name_length + 1;
    }
}

/* What comes before markup: the end of the tag that holds it, and a line of its own. */
static void begin_markup(tb_xml_writer *writer)
{
    xml_level *const level = innermost(writer);
    close_tag(writer);
    if (writer->style == TB_XML_INDENTED && writer->is_begun && (level == NULL || !level->is_mixed))
    {
        put_line(writer, writer->depth);
    }
    if (level != NULL)
    {
        level->has_markup = true;
    }
    writer->is_begun = true;
}

/* Room for more in an array of the writer's. False where there is no memory for it. */
static bool reserve(tb_xml_writer *writer, void **items, size_t *capacity, size_t needed,
                    size_t first, size_t size, size_t alignment)
{
    size_t room = *capacity == 0 ? first : *capacity;
    void *grown = NULL;
    while (room < needed)
    {
        if (room > SIZE_MAX / 2 / size)
        {
            return false;
        }
        room *= 2;
    }
    if (room == *capacity)
    {
        return true;
    }
    grown = tb_allocator_try_realloc(&writer->allocator, *items, *capacity * size, room * size,
                                     alignment);
    if (grown == NULL)
    {
        return false;
    }
    *items = grown;
    *capacity = room;
    return true;
}

static bool keep_name(tb_xml_writer *writer, tb_text name)
{
    void *names = writer->names;
    const bool is_kept =
        reserve(writer, &names, &writer->name_capacity, writer->name_bytes + name.length + 1,
                FIRST_NAMES, 1, TB_ALIGN_OF(char));
    writer->names = (char *)names;
    if (is_kept)
    {
        memcpy(writer->names + writer->name_bytes, name.bytes, name.length);
        writer->names[writer->name_bytes + name.length] = '\0';
        writer->name_bytes += name.length + 1;
    }
    return is_kept;
}

static bool open_level(tb_xml_writer *writer, tb_text name)
{
    void *levels = writer->levels;
    const size_t start = writer->name_bytes;
    const bool is_open = reserve(writer, &levels, &writer->level_capacity, writer->depth + 1,
                                 FIRST_LEVELS, sizeof(xml_level), TB_ALIGN_OF(xml_level));
    writer->levels = (xml_level *)levels;
    if (!is_open || !keep_name(writer, name))
    {
        return false;
    }
    writer->levels[writer->depth] =
        TB_LITERAL(xml_level){.name = start, .name_length = name.length};
    writer->depth++;
    return true;
}

/* Whether the tag that is open has an attribute. */
static bool has_attribute(const tb_xml_writer *writer, tb_text name)
{
    const xml_level *const level = &writer->levels[writer->depth - 1];
    size_t at = level->name + level->name_length + 1;
    while (at < writer->name_bytes)
    {
        const tb_text other = tb_text_from_cstr(writer->names + at);
        if (tb_text_equal(other, name))
        {
            return true;
        }
        at += other.length + 1;
    }
    return false;
}

/* ---------------------------------------------------------------------------
 * The interface.
 * ------------------------------------------------------------------------- */

tb_xml_result tb_xml_writer_create(tb_stream *sink, tb_xml_style style,
                                   const tb_allocator *allocator, tb_xml_writer **writer)
{
    const tb_allocator memory = tb_allocator_resolve(allocator);
    TB_ASSERT(writer != NULL && sink != NULL && sink->functions != NULL);
    TB_ASSERT_MSG(sink->functions->write_bytes != NULL, "the sink cannot be written");
    TB_ASSERT_MSG(style == TB_XML_COMPACT || style == TB_XML_INDENTED, "unknown style");
    *writer = (tb_xml_writer *)tb_allocator_try_calloc(&memory, 1, sizeof(**writer),
                                                       TB_ALIGN_OF(tb_xml_writer));
    if (*writer == NULL)
    {
        return TB_XML_NO_MEMORY;
    }
    (*writer)->allocator = memory;
    (*writer)->sink = *sink;
    (*writer)->style = style;
    return TB_XML_OK;
}

void tb_xml_writer_destroy(tb_xml_writer *writer)
{
    if (writer != NULL)
    {
        const tb_allocator memory = writer->allocator;
        tb_allocator_free(&memory, writer->levels, writer->level_capacity * sizeof(xml_level),
                          TB_ALIGN_OF(xml_level));
        tb_allocator_free(&memory, writer->names, writer->name_capacity, TB_ALIGN_OF(char));
        tb_allocator_free(&memory, writer, sizeof(*writer), TB_ALIGN_OF(tb_xml_writer));
    }
}

tb_xml_result tb_xml_write_declaration(tb_xml_writer *writer)
{
    if (goes_on(writer))
    {
        TB_ASSERT_MSG(!writer->is_begun, "a declaration comes before everything");
        begin_markup(writer);
        put(writer, TB_TEXT("<?xml version=\"1.0\" encoding=\"UTF-8\"?>"));
    }
    return writer->failure;
}

/* Write an identifier in the quotes that it does not have. */
static void put_identifier(tb_xml_writer *writer, tb_text identifier)
{
    const tb_text quote = has(identifier, TB_TEXT("\"")) ? TB_TEXT("'") : TB_TEXT("\"");
    put(writer, TB_TEXT(" "));
    put(writer, quote);
    put(writer, identifier);
    put(writer, quote);
}

static bool is_doctype(const tb_xml_doctype *doctype)
{
    const tb_text system = doctype->system_id;
    for (size_t at = 0; at < doctype->public_id.length; at++)
    {
        if (!tb_xml_is_public_character(doctype->public_id.bytes[at]))
        {
            return false;
        }
    }
    return tb_xml_is_name(doctype->name) && is_plain(system) &&
           !(has(system, TB_TEXT("\"")) && has(system, TB_TEXT("'"))) &&
           (system.length > 0 || doctype->public_id.length == 0);
}

tb_xml_result tb_xml_write_doctype(tb_xml_writer *writer, const tb_xml_doctype *doctype)
{
    TB_ASSERT(doctype != NULL);
    if (!goes_on(writer))
    {
        return writer->failure;
    }
    TB_ASSERT_MSG(!writer->has_root && !writer->has_doctype && writer->depth == 0,
                  "a doctype comes once, before the root element");
    if (!is_doctype(doctype))
    {
        return refuse(writer, TB_XML_INVALID);
    }
    begin_markup(writer);
    writer->has_doctype = true;
    put(writer, TB_TEXT("<!DOCTYPE "));
    put(writer, doctype->name);
    if (doctype->public_id.length > 0)
    {
        put(writer, TB_TEXT(" PUBLIC"));
        put_identifier(writer, doctype->public_id);
    }
    else if (doctype->system_id.length > 0)
    {
        put(writer, TB_TEXT(" SYSTEM"));
    }
    if (doctype->system_id.length > 0)
    {
        put_identifier(writer, doctype->system_id);
    }
    put(writer, TB_TEXT(">"));
    return writer->failure;
}

tb_xml_result tb_xml_write_begin(tb_xml_writer *writer, tb_text name)
{
    if (!goes_on(writer))
    {
        return writer->failure;
    }
    TB_ASSERT_MSG(writer->depth > 0 || !writer->has_root, "a document has one root element");
    if (!tb_xml_is_name(name))
    {
        return refuse(writer, TB_XML_INVALID);
    }
    begin_markup(writer);
    if (!open_level(writer, name))
    {
        return refuse(writer, TB_XML_NO_MEMORY);
    }
    writer->has_root = true;
    writer->is_tag_open = true;
    put(writer, TB_TEXT("<"));
    put(writer, name);
    return writer->failure;
}

tb_xml_result tb_xml_write_attribute(tb_xml_writer *writer, tb_text name, tb_text value)
{
    if (!goes_on(writer))
    {
        return writer->failure;
    }
    TB_ASSERT_MSG(writer->is_tag_open, "an attribute comes right after its element's beginning");
    if (!tb_xml_is_name(name) || !is_writable(value) || has_attribute(writer, name))
    {
        return refuse(writer, TB_XML_INVALID);
    }
    if (!keep_name(writer, name))
    {
        return refuse(writer, TB_XML_NO_MEMORY);
    }
    put(writer, TB_TEXT(" "));
    put(writer, name);
    put(writer, TB_TEXT("=\""));
    put_escaped(writer, value, true);
    put(writer, TB_TEXT("\""));
    return writer->failure;
}

tb_xml_result tb_xml_write_text(tb_xml_writer *writer, tb_text text)
{
    if (!goes_on(writer) || text.length == 0)
    {
        return writer->failure;
    }
    TB_ASSERT_MSG(writer->depth > 0, "text is inside an element");
    if (!is_writable(text))
    {
        return refuse(writer, TB_XML_INVALID);
    }
    close_tag(writer);
    innermost(writer)->is_mixed = true;
    put_escaped(writer, text, false);
    return writer->failure;
}

tb_xml_result tb_xml_write_end(tb_xml_writer *writer)
{
    if (!goes_on(writer))
    {
        return writer->failure;
    }
    TB_ASSERT_MSG(writer->depth > 0, "no element is open");
    const xml_level level = *innermost(writer);
    writer->depth--;
    if (writer->is_tag_open)
    {
        put(writer, TB_TEXT("/>"));
        writer->is_tag_open = false;
    }
    else
    {
        if (writer->style == TB_XML_INDENTED && level.has_markup && !level.is_mixed)
        {
            put_line(writer, writer->depth);
        }
        put(writer, TB_TEXT("</"));
        put(writer, tb_text_make(writer->names + level.name, level.name_length));
        put(writer, TB_TEXT(">"));
    }
    writer->name_bytes = level.name;
    return writer->failure;
}

tb_xml_result tb_xml_write_element(tb_xml_writer *writer, tb_text name, tb_text text)
{
    (void)tb_xml_write_begin(writer, name);
    (void)tb_xml_write_text(writer, text);
    return tb_xml_write_end(writer);
}

tb_xml_result tb_xml_write_comment(tb_xml_writer *writer, tb_text text)
{
    if (!goes_on(writer))
    {
        return writer->failure;
    }
    if (!is_plain(text) || has(text, TB_TEXT("--")) || tb_text_ends_with(text, TB_TEXT("-")))
    {
        return refuse(writer, TB_XML_INVALID);
    }
    begin_markup(writer);
    put(writer, TB_TEXT("<!--"));
    put(writer, text);
    put(writer, TB_TEXT("-->"));
    return writer->failure;
}

tb_xml_result tb_xml_write_instruction(tb_xml_writer *writer, tb_text target, tb_text text)
{
    if (!goes_on(writer))
    {
        return writer->failure;
    }
    if (!tb_xml_is_name(target) || tb_text_equal_ascii_case(target, TB_TEXT("xml")) ||
        !is_plain(text) || has(text, TB_TEXT("?>")) ||
        (text.length > 0 && tb_xml_is_blank(tb_text_sub(text, 0, 1))))
    {
        return refuse(writer, TB_XML_INVALID);
    }
    begin_markup(writer);
    put(writer, TB_TEXT("<?"));
    put(writer, target);
    put(writer, text.length > 0 ? TB_TEXT(" ") : TB_TEXT(""));
    put(writer, text);
    put(writer, TB_TEXT("?>"));
    return writer->failure;
}

/* ---------------------------------------------------------------------------
 * Documents.
 * ------------------------------------------------------------------------- */

static void begin_node(tb_xml_writer *writer, const tb_xml_document *document, tb_xml_node node)
{
    const size_t count = tb_xml_attribute_count(document, node);
    (void)tb_xml_write_begin(writer, tb_xml_name(document, node));
    for (size_t index = 0; index < count; index++)
    {
        tb_text name = TB_ZERO;
        tb_text value = TB_ZERO;
        tb_xml_attribute_at(document, node, index, &name, &value);
        (void)tb_xml_write_attribute(writer, name, value);
    }
    /* Text after the first element is known of before it. */
    for (tb_xml_node child = tb_xml_first(document, node);
         child != TB_XML_NO_NODE && writer->failure == TB_XML_OK;
         child = tb_xml_next(document, child))
    {
        if (tb_xml_kind_of(document, child) == TB_XML_TEXT)
        {
            innermost(writer)->is_mixed = true;
            break;
        }
    }
}

/* Write a node, and for an element only its beginning. */
static void enter_node(tb_xml_writer *writer, const tb_xml_document *document, tb_xml_node node)
{
    switch (tb_xml_kind_of(document, node))
    {
    case TB_XML_ELEMENT:
        begin_node(writer, document, node);
        break;
    case TB_XML_TEXT:
        (void)tb_xml_write_text(writer, tb_xml_text(document, node));
        break;
    case TB_XML_COMMENT:
        (void)tb_xml_write_comment(writer, tb_xml_text(document, node));
        break;
    case TB_XML_INSTRUCTION:
        (void)tb_xml_write_instruction(writer, tb_xml_name(document, node),
                                       tb_xml_text(document, node));
        break;
    }
}

tb_xml_result tb_xml_write_node(tb_xml_writer *writer, const tb_xml_document *document,
                                tb_xml_node node)
{
    TB_ASSERT(document != NULL);
    tb_xml_node now = node == TB_XML_NO_NODE ? tb_xml_first(document, node) : node;
    while (now != TB_XML_NO_NODE && goes_on(writer))
    {
        const tb_xml_node child = tb_xml_first(document, now);
        enter_node(writer, document, now);
        if (child != TB_XML_NO_NODE)
        {
            now = child;
            continue;
        }
        /* Up through the elements that this is the last of, to the next beside one. */
        while (now != TB_XML_NO_NODE)
        {
            if (tb_xml_kind_of(document, now) == TB_XML_ELEMENT)
            {
                (void)tb_xml_write_end(writer);
            }
            if (now == node)
            {
                return writer->failure;
            }
            const tb_xml_node next = tb_xml_next(document, now);
            if (next != TB_XML_NO_NODE)
            {
                now = next;
                break;
            }
            now = tb_xml_parent(document, now);
        }
    }
    return writer->failure;
}

tb_xml_result tb_xml_write_document(tb_xml_writer *writer, const tb_xml_document *document)
{
    tb_xml_doctype doctype = TB_ZERO;
    TB_ASSERT(document != NULL);
    (void)tb_xml_write_declaration(writer);
    if (tb_xml_doctype_of(document, &doctype))
    {
        (void)tb_xml_write_doctype(writer, &doctype);
    }
    return tb_xml_write_node(writer, document, TB_XML_NO_NODE);
}

tb_xml_result tb_xml_writer_finish(tb_xml_writer *writer)
{
    if (goes_on(writer))
    {
        TB_ASSERT_MSG(writer->has_root && writer->depth == 0, "the document is not complete");
        if (writer->style == TB_XML_INDENTED)
        {
            put(writer, TB_TEXT("\n"));
        }
        flush(writer);
        writer->is_finished = writer->failure == TB_XML_OK;
    }
    return writer->failure;
}
