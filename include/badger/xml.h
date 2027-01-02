/** @file xml.h
 * @brief XML 1.0 (fifth edition): a reader that reports markup as it parses, a
 * document built from it in an arena, and a writer.
 *
 * MusicXML and many formats that tools exchange are XML. Two ways in,
 * and one way out:
 *
 * - **A reader** (the primitive) walks a UTF-8 text and reports each tag,
 *   text, comment and instruction as an event. It never copies the text.
 * - **A document** (tb_xml_parse(), built from the reader) takes the bytes of
 *   a file, in UTF-8 or UTF-16, and holds them as nodes in an arena of the
 *   caller's, with references decoded. It does not borrow the bytes.
 * - **A writer** (tb_xml_writer_create()) writes elements to a stream, compact
 *   or indented, and can write a whole document. What it writes, both read.
 *
 * @code
 * const tb_xml_document *document = NULL;
 * tb_xml_error error = TB_ZERO;
 *
 * if (tb_xml_parse(bytes, length, NULL, arena, &document, &error) == TB_XML_OK)
 * {
 *     const tb_xml_node title = tb_xml_child(document, tb_xml_root(document), TB_TEXT("title"));
 *     show(tb_xml_text(document, title)); // empty when there is no title
 * }
 * @endcode
 *
 * **The text is untrusted.** Parsing never recurses; nesting, attributes and
 * length have limits. Nothing a text names is ever fetched or opened: a
 * DOCTYPE is reported, and its external subset is not read. A DOCTYPE with a
 * subset of its own is unsupported, so no entity can be declared, and none
 * can expand without end. The references are the five XML predefines and
 * those to characters.
 *
 * **Well-formed, or refused.** What XML 1.0 does not allow is an error, which
 * says what is wrong, at which line and column, and what it is about.
 *
 * **Names are as written.** Namespaces are not resolved: `xlink:href` is a
 * name with a colon in it.
 *
 * **Running out of memory is a result**, TB_XML_NO_MEMORY, and never ends the
 * process.
 *
 * @par Threading
 * A reader and a writer are externally synchronized. A document is immutable once parsed:
 * its accessors are thread-safe, for as long as its arena is neither reset
 * nor destroyed. Separate parses share nothing.
 */
#ifndef TB_XML_H
#define TB_XML_H

#include "badger/allocator.h"
#include "badger/api.h"
#include "badger/arena.h"
#include "badger/stream.h"
#include "badger/text.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** @brief Why reading or writing failed. */
typedef enum tb_xml_result
{
    TB_XML_OK,                  /**< Success. */
    TB_XML_INVALID,             /**< An argument is malformed, such as an unknown flag. */
    TB_XML_NO_MEMORY,           /**< The allocator or the arena gave no more memory. */
    TB_XML_TOO_LARGE,           /**< The text is longer than the limit. */
    TB_XML_TOO_DEEP,            /**< Elements nest deeper than the limit. */
    TB_XML_TOO_MANY_ATTRIBUTES, /**< An element has more attributes than the limit. */
    TB_XML_BAD_ENCODING,        /**< The bytes are not text in the encoding they claim. */
    TB_XML_TRUNCATED,           /**< The text ends before the document does. */
    TB_XML_MALFORMED,           /**< The text is not XML; the error says where and why. */
    TB_XML_UNSUPPORTED,         /**< The text may be XML, of a kind that is not read here. */
    TB_XML_OUTPUT_FAILED        /**< A writer's stream refused what it was given. */
} tb_xml_result;

/** @brief What a document keeps beside elements and their text. None by default. */
typedef enum tb_xml_flags
{
    /** Keep text that is only white space between elements, as indentation is.
     * An element's only content is kept whatever it is. */
    TB_XML_KEEP_SPACE = 1,
    /** Keep comments and processing instructions. Without it, the text on
     * either side of one is one text. */
    TB_XML_KEEP_COMMENTS = 2
} tb_xml_flags;

/** @brief Nesting allowed when the options give none. */
#define TB_XML_DEFAULT_MAX_DEPTH ((size_t)256)
/** @brief Text allowed when the options give no limit: 256 MiB. */
#define TB_XML_DEFAULT_MAX_LENGTH ((size_t)256 << 20)
/** @brief Attributes of one element allowed when the options give no limit. */
#define TB_XML_DEFAULT_MAX_ATTRIBUTES ((size_t)256)

/** @brief How to read. Zero-initialize for the default limits. */
typedef struct tb_xml_options
{
    unsigned flags;        /**< A combination of tb_xml_flags; a reader ignores them. */
    size_t max_depth;      /**< Elements open at once; 0 for the default. */
    size_t max_length;     /**< Bytes of text as UTF-8, below 4 GiB; 0 for the default. */
    size_t max_attributes; /**< Attributes of one element; 0 for the default. */
} tb_xml_options;

/** @brief Room for the name an error is about, with its terminator. */
#define TB_XML_ERROR_NAME_SIZE 64

/** @brief Where reading failed, and why. */
typedef struct tb_xml_error
{
    tb_xml_result result; /**< What failed; OK when nothing has. */
    size_t offset;        /**< Byte offset in the text as UTF-8. */
    size_t line;          /**< Line, from 1. */
    size_t column;        /**< Byte in the line, from 1. */
    const char *reason;   /**< A short phrase in lower case; static; "" when nothing failed. */
    /** The element, attribute, entity or encoding the reason is about, cut to
     * fit at a whole character; "" when it is about none. */
    char name[TB_XML_ERROR_NAME_SIZE];
} tb_xml_error;

/**
 * @brief The line and the column of a place in a text.
 *
 * A line ends with a line feed, a carriage return, or the two together. A byte
 * order mark is no part of the first line. It reads the text up to the place;
 * tb_xml_locate() finds a place of a document faster.
 * @param text Any text.
 * @param offset Byte offset; one past the end is taken as the end.
 * @param[out] line Required; the line, from 1.
 * @param[out] column Required; the byte in the line, from 1.
 */
TB_API void tb_xml_locate_in(tb_text text, size_t offset, size_t *line, size_t *column);

/**
 * @brief Whether a text is a name as XML has them: what an element may be called.
 * @param text Any text in UTF-8.
 * @return false for the empty text, and for one that begins with a digit, `-` or `.`.
 */
TB_API bool tb_xml_is_name(tb_text text);

/**
 * @brief Whether a text is a name token (`NMTOKEN`): a name, or one that begins as no name may.
 * @param text Any text in UTF-8.
 * @return false for the empty text.
 */
TB_API bool tb_xml_is_name_token(tb_text text);

/* -------------------------------------------------------------------------
 * Encodings.
 * ------------------------------------------------------------------------- */

/** @brief An encoding a document may be in. */
typedef enum tb_xml_encoding
{
    TB_XML_UTF8,    /**< UTF-8, with a byte order mark or without. */
    TB_XML_UTF16LE, /**< UTF-16, the low byte first. */
    TB_XML_UTF16BE  /**< UTF-16, the high byte first. */
} tb_xml_encoding;

/**
 * @brief Make UTF-8 of a file's bytes, as a reader takes it.
 *
 * The encoding is told by a byte order mark or, without one, by how `<` is
 * written. That the XML declaration agrees is for tb_xml_parse() to check.
 * @param bytes The file; NULL only at length zero. Not kept.
 * @param length Its bytes.
 * @param max_length The most bytes of UTF-8 to make; 0 for #TB_XML_DEFAULT_MAX_LENGTH.
 * @param arena Required; where the text is made.
 * @param[out] text Required; the text, without a byte order mark, the arena's, valid until it is
 * reset or destroyed; empty on failure.
 * @param[out] encoding Optional; what the bytes were in.
 * @param[out] error Optional; where and why it failed.
 * @return OK; BAD_ENCODING for bytes that are not text in their encoding; UNSUPPORTED for UTF-32,
 * and for bytes that are not UTF-8 and whose declaration names an encoding that is not read;
 * TOO_LARGE or NO_MEMORY.
 */
TB_API tb_xml_result tb_xml_decode(const void *bytes, size_t length, size_t max_length,
                                   tb_arena *arena, tb_text *text, tb_xml_encoding *encoding,
                                   tb_xml_error *error);

/* -------------------------------------------------------------------------
 * The reader.
 * ------------------------------------------------------------------------- */

/** @brief What the reader found next. */
typedef enum tb_xml_event
{
    TB_XML_EVENT_DECLARATION,   /**< `<?xml version="1.0"?>`; what it says is its attributes. */
    TB_XML_EVENT_DOCTYPE,       /**< `<!DOCTYPE name ...>`; its identifiers are attributes named
                                     `public` and `system`. */
    TB_XML_EVENT_START_ELEMENT, /**< `<name ...>`, and the first of two events for `<name/>`. */
    TB_XML_EVENT_END_ELEMENT,   /**< `</name>`, and the second event for `<name/>`. */
    TB_XML_EVENT_TEXT,          /**< Text between tags, white space included. */
    TB_XML_EVENT_CDATA,         /**< The text of `<![CDATA[...]]>`. */
    TB_XML_EVENT_COMMENT,       /**< The text of `<!--...-->`. */
    TB_XML_EVENT_INSTRUCTION,   /**< `<?name text?>`. */
    TB_XML_EVENT_END            /**< The document is complete; every later call says so again. */
} tb_xml_event;

/** @brief An attribute as written. */
typedef struct tb_xml_attribute
{
    tb_text name;  /**< Its name. */
    tb_text value; /**< What is between the quotes, references and all. */
    bool escaped;  /**< tb_xml_unescape() would change the value. */
} tb_xml_attribute;

/** @brief One event. Its texts point into the reader's text. */
typedef struct tb_xml_token
{
    tb_xml_event event; /**< What was found. */
    tb_text name;       /**< The element, the DOCTYPE or the instruction; else empty. */
    tb_text text;       /**< Of a text, a CDATA section, a comment or an instruction, as written. */
    bool escaped;       /**< tb_xml_unescape() would change `text`. */
    /** In the order written, no name twice; the reader's, valid until its next event. */
    const tb_xml_attribute *attributes;
    size_t attribute_count; /**< How many. */
    size_t offset;          /**< Byte offset of the event in the text. */
} tb_xml_token;

/** @brief A reader of one text. Opaque. */
typedef struct tb_xml_reader tb_xml_reader;

/**
 * @brief Create a reader of a UTF-8 text. tb_xml_parse() is its counterpart for a whole file.
 * @param text Borrowed; must stay valid while the reader is used. It may begin with a byte order
 * mark. For bytes in another encoding, see tb_xml_decode().
 * @param options Limits, or NULL for the default ones.
 * @param allocator Where its memory comes from, or NULL for the heap.
 * @param[out] reader Required; the reader, which the caller releases with
 * tb_xml_reader_destroy(); NULL on failure.
 * @return OK or NO_MEMORY. Bad options, a text over the limit and a text that is not UTF-8 are
 * reported by the first tb_xml_reader_next().
 */
TB_API tb_xml_result tb_xml_reader_create(tb_text text, const tb_xml_options *options,
                                          const tb_allocator *allocator, tb_xml_reader **reader);

/** @brief Release a reader. @param reader A reader, or NULL to do nothing. */
TB_API void tb_xml_reader_destroy(tb_xml_reader *reader);

/**
 * @brief Read the next event.
 * @param reader Required.
 * @param[out] token Required; the event on success, unchanged on failure.
 * @return OK, or why not. A failure is kept: every later call returns it, and
 * tb_xml_reader_error() says where.
 */
TB_API tb_xml_result tb_xml_reader_next(tb_xml_reader *reader, tb_xml_token *token);

/**
 * @brief Where and why the reader failed.
 * @param reader Required.
 * @param[out] error Required; result OK and reason "" when nothing has failed.
 */
TB_API void tb_xml_reader_error(const tb_xml_reader *reader, tb_xml_error *error);

/** @brief What a text from the reader is, which decides how its white space reads. */
typedef enum tb_xml_text_kind
{
    TB_XML_CONTENT,        /**< Text between tags: references decode, line ends become `\n`. */
    TB_XML_LITERAL,        /**< CDATA, comments, instructions: only line ends change. */
    TB_XML_ATTRIBUTE_VALUE /**< As content, and each tab or line end becomes a space. */
} tb_xml_text_kind;

/**
 * @brief Decode a text from the reader: its references, and its line ends as XML has them.
 * @param text A token's text or an attribute's value, as the reader gave it; any other text is a
 * contract violation.
 * @param kind What the text is.
 * @param[out] output Room for `text.length` bytes: decoding never lengthens. It may be where the
 * text itself is.
 * @return Bytes written.
 */
TB_API size_t tb_xml_unescape(tb_text text, tb_xml_text_kind kind, char *output);

/* -------------------------------------------------------------------------
 * Documents.
 * ------------------------------------------------------------------------- */

/** @brief A parsed document. Opaque; it lives in the arena it was parsed into. */
typedef struct tb_xml_document tb_xml_document;

/**
 * @brief A node of a document: a handle, by value.
 *
 * Nodes are numbered from 1 in the order they begin in the text, so a number
 * names the same node in every parse of the same bytes with the same flags.
 */
typedef uint32_t tb_xml_node;

/** @brief No node. As a parent, the document itself, whose children are the root element and what
 * is beside it. */
#define TB_XML_NO_NODE ((tb_xml_node)0)

/** @brief What a node is. */
typedef enum tb_xml_kind
{
    TB_XML_ELEMENT,    /**< An element. */
    TB_XML_TEXT,       /**< Text, CDATA included. */
    TB_XML_COMMENT,    /**< A comment. */
    TB_XML_INSTRUCTION /**< A processing instruction. */
} tb_xml_kind;

/**
 * @brief Parse a whole file into a document.
 * @param bytes The file, in UTF-8 or UTF-16; NULL only at length zero. Not kept.
 * @param length Its bytes.
 * @param options What to keep and how much to allow, or NULL for the defaults.
 * @param arena Required; where the document lives, until the arena is reset or destroyed.
 * @param[out] document Required; the document, the arena's, valid until the arena is reset or
 * destroyed; NULL on failure.
 * @param[out] error Optional; where and why parsing failed.
 * @return OK, or why not. On failure the arena may hold part of a document,
 * which a rewind to a mark taken before the call releases.
 */
TB_API tb_xml_result tb_xml_parse(const void *bytes, size_t length, const tb_xml_options *options,
                                  tb_arena *arena, const tb_xml_document **document,
                                  tb_xml_error *error);

/** @brief The root element. @param document Required. @return The root, which every
 * document has: the document's, valid until its arena is reset or destroyed. */
TB_API tb_xml_node tb_xml_root(const tb_xml_document *document);

/** @brief How many nodes a document has. @param document Required.
 * @return The count, which is also the last node. */
TB_API size_t tb_xml_node_count(const tb_xml_document *document);

/** @brief What encoding the file was in. @param document Required. @return The encoding. */
TB_API tb_xml_encoding tb_xml_encoding_of(const tb_xml_document *document);

/** @brief What a DOCTYPE says. */
typedef struct tb_xml_doctype
{
    tb_text name;      /**< The element it is for. */
    tb_text public_id; /**< Its public identifier, or empty. */
    tb_text system_id; /**< Its system identifier, or empty. */
} tb_xml_doctype;

/**
 * @brief The document's DOCTYPE.
 * @param document Required.
 * @param[out] doctype Required; texts of the document's; unchanged when there is none.
 * @return false when there is none.
 */
TB_API bool tb_xml_doctype_of(const tb_xml_document *document, tb_xml_doctype *doctype);

/**
 * @brief What a node is.
 * @param document Required.
 * @param node A node of the document; anything else is a contract violation.
 * @return Its kind.
 */
TB_API tb_xml_kind tb_xml_kind_of(const tb_xml_document *document, tb_xml_node node);

/**
 * @brief The name of an element, or the target of an instruction.
 * @param document Required.
 * @param node A node of the document, or #TB_XML_NO_NODE.
 * @return The name, the document's; empty for any other node and for none.
 */
TB_API tb_text tb_xml_name(const tb_xml_document *document, tb_xml_node node);

/**
 * @brief The text of a node, decoded.
 *
 * An element's is that of its one text, as `C` is of `<step>C</step>`. An
 * element that holds anything else has none: walk its children.
 * @param document Required.
 * @param node A node of the document, or #TB_XML_NO_NODE.
 * @return The text, the document's; empty when there is none.
 */
TB_API tb_text tb_xml_text(const tb_xml_document *document, tb_xml_node node);

/**
 * @brief The node that holds a node.
 * @param document Required.
 * @param node A node of the document; anything else is a contract violation.
 * @return The element, the document's, valid until its arena is reset or destroyed;
 * #TB_XML_NO_NODE for the root and for a node beside it.
 */
TB_API tb_xml_node tb_xml_parent(const tb_xml_document *document, tb_xml_node node);

/**
 * @brief The first node in a node.
 * @param document Required.
 * @param node A node of the document, or #TB_XML_NO_NODE for the first of the document.
 * @return The node, the document's, valid until its arena is reset or destroyed;
 * #TB_XML_NO_NODE when it holds none.
 */
TB_API tb_xml_node tb_xml_first(const tb_xml_document *document, tb_xml_node node);

/**
 * @brief The node after a node, in the same element.
 * @param document Required.
 * @param node A node of the document; anything else is a contract violation.
 * @return The node, the document's, valid until its arena is reset or destroyed;
 * #TB_XML_NO_NODE after the last.
 */
TB_API tb_xml_node tb_xml_next(const tb_xml_document *document, tb_xml_node node);

/**
 * @brief The first element of a name in a node.
 * @param document Required.
 * @param node A node of the document, or #TB_XML_NO_NODE, which has no such element.
 * @param name The name, or the empty text for an element of any name.
 * @return The element, the document's, valid until its arena is reset or destroyed;
 * #TB_XML_NO_NODE when there is none.
 */
TB_API tb_xml_node tb_xml_child(const tb_xml_document *document, tb_xml_node node, tb_text name);

/**
 * @brief The next element of a name after a node, in the same element.
 * @param document Required.
 * @param node A node of the document; anything else is a contract violation.
 * @param name The name, or the empty text for an element of any name.
 * @return The element, the document's, valid until its arena is reset or destroyed;
 * #TB_XML_NO_NODE when there is none.
 */
TB_API tb_xml_node tb_xml_next_named(const tb_xml_document *document, tb_xml_node node,
                                     tb_text name);

/**
 * @brief How many attributes a node has.
 * @param document Required.
 * @param node A node of the document; anything else is a contract violation.
 * @return The count; 0 for anything but an element.
 */
TB_API size_t tb_xml_attribute_count(const tb_xml_document *document, tb_xml_node node);

/**
 * @brief An attribute by position, in the order written.
 * @param document Required.
 * @param node An element of the document; anything else is a contract violation.
 * @param index Below tb_xml_attribute_count(); anything else is a contract violation.
 * @param[out] name Required; its name, the document's.
 * @param[out] value Required; its value, decoded, the document's.
 */
TB_API void tb_xml_attribute_at(const tb_xml_document *document, tb_xml_node node, size_t index,
                                tb_text *name, tb_text *value);

/**
 * @brief Find an attribute by name.
 * @param document Required.
 * @param node A node of the document; anything else is a contract violation.
 * @param name The name.
 * @param[out] value Required; its value, decoded, the document's; unchanged when there is none.
 * @return false when the node has no such attribute.
 */
TB_API bool tb_xml_find_attribute(const tb_xml_document *document, tb_xml_node node, tb_text name,
                                  tb_text *value);

/**
 * @brief Where a node begins in the text, for a caller that reports what is wrong with it.
 * @param document Required.
 * @param node A node of the document; anything else is a contract violation.
 * @param[out] line Required; the line, from 1.
 * @param[out] column Required; the byte in the line, from 1.
 * @return The byte offset in the text as UTF-8.
 */
TB_API size_t tb_xml_locate(const tb_xml_document *document, tb_xml_node node, size_t *line,
                            size_t *column);

/* -------------------------------------------------------------------------
 * Writing.
 * ------------------------------------------------------------------------- */

/** @brief How a writer lays out its text. */
typedef enum tb_xml_style
{
    TB_XML_COMPACT, /**< Nothing that is not asked for: the fewest bytes, and the exact content. */
    /** An element per line, indented two spaces a level, for people to read and to compare. An
     * element whose text comes before its elements is left on its line; one whose text comes after
     * has space added before it, so a text with elements in it is written compact. */
    TB_XML_INDENTED
} tb_xml_style;

/** @brief A writer of one document to a stream. Opaque. */
typedef struct tb_xml_writer tb_xml_writer;

/**
 * @brief Create a writer of one document, in UTF-8.
 *
 * It holds the text in a buffer of its own, and passes it to the sink when
 * that fills and at tb_xml_writer_finish().
 *
 * @code
 * tb_xml_write_declaration(writer);
 * tb_xml_write_begin(writer, TB_TEXT("note"));
 * tb_xml_write_attribute(writer, TB_TEXT("default-x"), TB_TEXT("80"));
 * tb_xml_write_element(writer, TB_TEXT("duration"), TB_TEXT("4"));
 * tb_xml_write_end(writer);
 * result = tb_xml_writer_finish(writer);
 * @endcode
 *
 * **The first failure is kept.** Every later call does nothing and returns
 * it, and so does the finish, so a program may check only that. What fails is
 * what it is given: a name that is none, a character that XML does not hold,
 * a sink that refuses. Calls in an order that makes no document (an end with
 * nothing open, text or a second element beside the root) are a contract
 * violation.
 * @param sink Required open stream that can write; borrowed, and must stay open until the writer
 * is destroyed.
 * @param style How to lay out the text.
 * @param allocator Where the writer's memory comes from, copied; NULL for the heap.
 * @param[out] writer Required; the writer, the caller's to release with tb_xml_writer_destroy();
 * NULL on failure.
 * @return OK, or NO_MEMORY.
 */
TB_API tb_xml_result tb_xml_writer_create(tb_stream *sink, tb_xml_style style,
                                          const tb_allocator *allocator, tb_xml_writer **writer);

/** @brief Release a writer, without writing what it holds. @param writer A writer, or NULL. */
TB_API void tb_xml_writer_destroy(tb_xml_writer *writer);

/** @brief Write `<?xml version="1.0" encoding="UTF-8"?>`. @param writer Required; nothing is
 * written yet. @return OK, or the failure kept. */
TB_API tb_xml_result tb_xml_write_declaration(tb_xml_writer *writer);

/**
 * @brief Write a DOCTYPE. @param writer Required; before the root element, and once.
 * @param doctype Required; its name, and its system identifier where it has a public one.
 * @return OK; INVALID for a name that is none, and for identifiers XML does not allow.
 */
TB_API tb_xml_result tb_xml_write_doctype(tb_xml_writer *writer, const tb_xml_doctype *doctype);

/** @brief Begin an element. @param writer Required. @param name Its name, as tb_xml_is_name() has
 * it. @return OK; INVALID for another; NO_MEMORY; or the failure kept. */
TB_API tb_xml_result tb_xml_write_begin(tb_xml_writer *writer, tb_text name);

/**
 * @brief Write an attribute of the element just begun, before anything that it holds.
 * @param writer Required. @param name A name. @param value Any text, which is escaped.
 * @return OK; INVALID for a name that is none or that the element has already, and for a value
 * that XML cannot hold; NO_MEMORY; or the failure kept.
 */
TB_API tb_xml_result tb_xml_write_attribute(tb_xml_writer *writer, tb_text name, tb_text value);

/** @brief Write text inside the innermost element, escaped; empty text is nothing.
 * @param writer Required. @param text UTF-8. @return OK; INVALID for text that is not UTF-8 or has
 * a character that XML cannot hold, as most control characters are; or the failure kept. */
TB_API tb_xml_result tb_xml_write_text(tb_xml_writer *writer, tb_text text);

/** @brief End the innermost element. @param writer Required. @return OK, or the failure kept. */
TB_API tb_xml_result tb_xml_write_end(tb_xml_writer *writer);

/** @brief Write a whole element that holds only text, as `<step>C</step>` does.
 * @param writer Required. @param name Its name. @param text Its text; `<step/>` for none.
 * @return As tb_xml_write_begin() and tb_xml_write_text(). */
TB_API tb_xml_result tb_xml_write_element(tb_xml_writer *writer, tb_text name, tb_text text);

/** @brief Write a comment. @param writer Required. @param text Its text.
 * @return OK; INVALID for what a comment cannot hold: `--`, a `-` at its end, a carriage return,
 * and what no text can; or the failure kept. */
TB_API tb_xml_result tb_xml_write_comment(tb_xml_writer *writer, tb_text text);

/**
 * @brief Write a processing instruction. @param writer Required.
 * @param target A name, other than `xml`. @param text What it says, or empty.
 * @return OK; INVALID for a target that is none, and for text with `?>` or a carriage return in it
 * or white space before it; or the failure kept.
 */
TB_API tb_xml_result tb_xml_write_instruction(tb_xml_writer *writer, tb_text target, tb_text text);

/**
 * @brief Write a node of a document, and everything inside it, without recursion.
 *
 * Text that stands between elements is never given space, whatever the style.
 * @param writer Required; where the node may come: text, inside an element.
 * @param document Required. @param node A node of it, or #TB_XML_NO_NODE for the root element and
 * what is beside it.
 * @return OK, or a failure.
 */
TB_API tb_xml_result tb_xml_write_node(tb_xml_writer *writer, const tb_xml_document *document,
                                       tb_xml_node node);

/**
 * @brief Write a whole document: a declaration, its DOCTYPE and its nodes.
 *
 * Read again, it is the same document: each node with its name, its
 * attributes in their order, and its text.
 * @param writer Required; nothing is written yet. @param document Required.
 * @return OK, or a failure. The document is not finished: tb_xml_writer_finish() does that.
 */
TB_API tb_xml_result tb_xml_write_document(tb_xml_writer *writer, const tb_xml_document *document);

/**
 * @brief Finish the document, and pass the rest of it to the sink. In the
 * indented style it ends with a line break.
 * @param writer Required; unless it has failed, its root element must be written and ended.
 * @return OK; OUTPUT_FAILED when the sink refused any of it; or the failure kept.
 */
TB_API tb_xml_result tb_xml_writer_finish(tb_xml_writer *writer);

/**
 * @brief Name a result, for a log or a message: "malformed data", "too deep".
 * @param result Any value; one that is no result is named "unknown result".
 * @return A string with static storage duration; never NULL.
 */
TB_API const char *tb_xml_result_name(tb_xml_result result);

#endif
