/** @file musicxml.h
 * @brief MusicXML 4.0: scores read from files, strictly, and what is wrong
 * with one that is not what the format allows.
 *
 * MusicXML is how notation programs exchange scores. Two ways in:
 *
 * - **A score** (tb_musicxml_read()) takes the bytes of a `.musicxml`, `.xml`
 *   or `.mxl` file, and gives its parts, its measures and what it says of
 *   itself. Nothing is lost: each has its element in the XML document beneath.
 * - **A check** (tb_musicxml_validate(), the primitive the other stands on)
 *   holds a document that badger/xml.h parsed to the W3C's schema of version
 *   4.0: every element, its place and how often it comes, every attribute, and
 *   every value.
 *
 * @code
 * const tb_musicxml_score *score = NULL;
 * tb_musicxml_error error = TB_ZERO;
 *
 * if (tb_musicxml_read(bytes, length, NULL, arena, &score, &error) != TB_MUSICXML_OK)
 * {
 *     tb_fmt_print_error("%zu:%zu: %s: %s; expected %s\n", error.line, error.column,
 *                        error.element, error.reason, error.expected);
 * }
 * @endcode
 *
 * **Invalid is not unsupported.** A score the schema refuses is
 * TB_MUSICXML_INVALID. One that is or may be right and asks for what this
 * module lacks, as a later version of the format does, is
 * TB_MUSICXML_UNSUPPORTED, and the error names the feature.
 *
 * **Running out of memory is a result**, TB_MUSICXML_NO_MEMORY, and never ends
 * the process, but for what badger/zip.h takes to open an `.mxl` file.
 *
 * @par Threading
 * A score is immutable once read: its accessors are thread-safe, for as long
 * as its arena is neither reset nor destroyed. Every other function here is
 * thread-safe, and nothing is kept between calls.
 */
#ifndef TB_MUSICXML_H
#define TB_MUSICXML_H

#include "badger/allocator.h"
#include "badger/api.h"
#include "badger/arena.h"
#include "badger/text.h"
#include "badger/xml.h"

#include <stdbool.h>
#include <stddef.h>

/** @brief Whether a score can be used. */
typedef enum tb_musicxml_result
{
    TB_MUSICXML_OK,          /**< Success. */
    TB_MUSICXML_NO_MEMORY,   /**< The allocator gave no more memory. */
    TB_MUSICXML_INVALID,     /**< The document is not a MusicXML 4.0 score. */
    TB_MUSICXML_UNSUPPORTED, /**< It may be a right one, and asks for what is not supported here. */
    TB_MUSICXML_TOO_LARGE    /**< It is longer, or nests deeper, than the limit. */
} tb_musicxml_result;

/** @brief What is wrong: a code to act on, where tb_musicxml_error::reason is words to show. */
typedef enum tb_musicxml_fault
{
    TB_MUSICXML_FAULT_NONE,               /**< Nothing is. */
    TB_MUSICXML_FAULT_MEMORY,             /**< There was no more memory. */
    TB_MUSICXML_FAULT_ROOT,               /**< The root element is not a score's. */
    TB_MUSICXML_FAULT_VERSION,            /**< The score is of a version that is not known. */
    TB_MUSICXML_FAULT_NAMESPACE,          /**< A name is in a namespace it may not be in. */
    TB_MUSICXML_FAULT_UNKNOWN_ELEMENT,    /**< The format has no such element. */
    TB_MUSICXML_FAULT_UNEXPECTED_ELEMENT, /**< The element may not be there. */
    TB_MUSICXML_FAULT_MISSING_ELEMENT,    /**< An element ends before one it must hold. */
    TB_MUSICXML_FAULT_UNEXPECTED_TEXT,    /**< Text is where only elements may be. */
    TB_MUSICXML_FAULT_UNKNOWN_ATTRIBUTE,  /**< The element has no such attribute. */
    TB_MUSICXML_FAULT_MISSING_ATTRIBUTE,  /**< An attribute the element must have is not there. */
    TB_MUSICXML_FAULT_VALUE,              /**< A text or an attribute's value is not one allowed. */
    TB_MUSICXML_FAULT_DUPLICATE_ID,       /**< Two elements have one ID. */
    TB_MUSICXML_FAULT_UNKNOWN_ID,         /**< A reference is to an ID no element has. */
    TB_MUSICXML_FAULT_DIVIDED_VALUE,      /**< A comment that was kept divides a value. */
    TB_MUSICXML_FAULT_INSTANCE_TYPE,      /**< `xsi:type` or `xsi:nil` is used. */
    TB_MUSICXML_FAULT_ENCODING,           /**< The file is not text in an encoding that is read. */
    TB_MUSICXML_FAULT_MARKUP,             /**< The file is not XML, or XML of a kind not read. */
    TB_MUSICXML_FAULT_TRUNCATED,          /**< The file ends before the score does. */
    TB_MUSICXML_FAULT_LIMIT,              /**< The file is longer or nests deeper than the limit. */
    TB_MUSICXML_FAULT_ARCHIVE,            /**< The `.mxl` file is a damaged archive. */
    TB_MUSICXML_FAULT_CONTAINER,      /**< The `.mxl` file does not say which file is its score. */
    TB_MUSICXML_FAULT_PART_REFERENCE, /**< A part refers to what is no part of the part list. */
    TB_MUSICXML_FAULT_DUPLICATE_PART, /**< A part comes twice where it may come once. */
    TB_MUSICXML_FAULT_PART_LENGTH     /**< Parts do not have the same measures. */
} tb_musicxml_fault;

/** @brief Room for a name or a value in an error, with its terminator. */
#define TB_MUSICXML_ERROR_NAME_SIZE 64
/** @brief Room for what was expected in an error, with its terminator. */
#define TB_MUSICXML_ERROR_EXPECTED_SIZE 256

/**
 * @brief What is wrong with a score, and where.
 *
 * Every text ends in a NUL, is cut to fit at a whole character, and is "" when
 * the error has none.
 */
typedef struct tb_musicxml_error
{
    tb_musicxml_result result; /**< What the call returned. */
    tb_musicxml_fault fault;   /**< What is wrong. */
    size_t offset;             /**< Byte offset of the element in the text as UTF-8. */
    size_t line;               /**< Its line, from 1. */
    size_t column;             /**< The byte in the line, from 1. */
    const char *reason;        /**< A short phrase in lower case; static. */
    char element[TB_MUSICXML_ERROR_NAME_SIZE];      /**< The element that is wrong. */
    char attribute[TB_MUSICXML_ERROR_NAME_SIZE];    /**< The attribute that is. */
    char value[TB_MUSICXML_ERROR_NAME_SIZE];        /**< The value that is. */
    char part[TB_MUSICXML_ERROR_NAME_SIZE];         /**< The ID of the part it is in. */
    char measure[TB_MUSICXML_ERROR_NAME_SIZE];      /**< The number of the measure it is in. */
    char expected[TB_MUSICXML_ERROR_EXPECTED_SIZE]; /**< What may be there instead. */
} tb_musicxml_error;

/**
 * @brief Hold a document to the schema of MusicXML 4.0.
 *
 * Scores by part and by measure (`score-partwise`, `score-timewise`) of every
 * version from 1.0 to 4.0 are held to the schema of 4.0, which was made to
 * accept the earlier ones. The first thing wrong is reported: the elements in
 * their order, then the IDs. tb_musicxml_read() is its counterpart for a whole file.
 * @param document Required; best parsed without #TB_XML_KEEP_COMMENTS, since a value that a kept
 * comment divides is unsupported. Not changed and not kept.
 * @param allocator Where memory for the score's IDs comes from until the call returns, or NULL
 * for the heap.
 * @param[out] error Optional; what is wrong; result OK and reason "" when nothing is.
 * @return OK, INVALID, UNSUPPORTED or NO_MEMORY.
 */
TB_API tb_musicxml_result tb_musicxml_validate(const tb_xml_document *document,
                                               const tb_allocator *allocator,
                                               tb_musicxml_error *error);

/* -------------------------------------------------------------------------
 * Scores.
 * ------------------------------------------------------------------------- */

/** @brief How to read a score. Zero-initialize for the defaults. */
typedef struct tb_musicxml_options
{
    /** The most bytes of the score as UTF-8, and of the file in an `.mxl`; 0 for
     * #TB_XML_DEFAULT_MAX_LENGTH. */
    size_t max_length;
    /** Where memory comes from that is given back before the call returns; NULL for the heap. */
    const tb_allocator *allocator;
} tb_musicxml_options;

/** @brief A score. Opaque and immutable; it lives in the arena it was read into. */
typedef struct tb_musicxml_score tb_musicxml_score;

/** @brief What a score says of itself. Each text is the score's, and empty when it says nothing. */
typedef struct tb_musicxml_info
{
    tb_text version;         /**< Of MusicXML: `4.0`. A score that gives none is of `1.0`. */
    bool is_timewise;        /**< The file has measures that hold parts, and not the reverse. */
    tb_text title;           /**< The movement's title, or the work's when it has none. */
    tb_text work_title;      /**< The title of the whole work. */
    tb_text work_number;     /**< Its number, as `Op. 9`. */
    tb_text movement_title;  /**< The title of this movement, or of the song. */
    tb_text movement_number; /**< Its number. */
    tb_text composer;        /**< The first creator who is a `composer`. */
    tb_text lyricist;        /**< The first who is a `lyricist` or a `poet`. */
    tb_text arranger;        /**< The first who is an `arranger`. */
    tb_text rights;          /**< The first statement of copyright. */
    tb_text software;        /**< The first program named as having written the file. */
    tb_text encoding_date;   /**< When it was written: `2027-01-31`. */
} tb_musicxml_info;

/** @brief A part: what one player reads. Its texts are the score's. */
typedef struct tb_musicxml_part
{
    tb_text id;           /**< Its ID, which no other part has. */
    tb_text name;         /**< Its name: `Piano`. */
    tb_text abbreviation; /**< What later systems call it: `Pno.`; empty when it has none. */
    size_t measure_count; /**< The score's count; 0 for a part that is listed and has no music. */
    tb_xml_node node;     /**< Its `score-part` element. */
} tb_musicxml_part;

/** @brief A measure of a part. */
typedef struct tb_musicxml_measure
{
    tb_text number;   /**< As printed, which need be no number: `12`, `X1`. The score's. */
    bool is_implicit; /**< Its number is not counted nor shown, as a pickup's is not. */
    tb_xml_node node; /**< The element that holds its music: `measure`, or `part` in a timewise
                           score. */
} tb_musicxml_measure;

/**
 * @brief Read a score from a file's bytes.
 *
 * The file is XML, in UTF-8 or UTF-16, or an archive (`.mxl`) whose container names the score:
 * its bytes say which. The score is held to the schema, as tb_musicxml_validate() does, and then
 * to what the schema cannot say: that each part is in the part list, and comes once.
 * @param bytes The file; NULL only at length zero. Not kept.
 * @param length Its bytes.
 * @param options Limits, or NULL for the defaults.
 * @param arena Required; where the score lives, until the arena is reset or destroyed.
 * @param[out] score Required; the score, the arena's, valid until the arena is reset or
 * destroyed; NULL on failure.
 * @param[out] error Optional; what is wrong; result OK and reason "" when nothing is. In an
 * `.mxl` file, places are those of the file inside it.
 * @return OK, INVALID, UNSUPPORTED, TOO_LARGE or NO_MEMORY. On failure the arena is as it was.
 */
TB_API tb_musicxml_result tb_musicxml_read(const void *bytes, size_t length,
                                           const tb_musicxml_options *options, tb_arena *arena,
                                           const tb_musicxml_score **score,
                                           tb_musicxml_error *error);

/** @brief The XML a score was read from, which holds all the file says. @param score Required.
 * @return The document, the score's, valid until its arena is reset or destroyed; never NULL. */
TB_API const tb_xml_document *tb_musicxml_document(const tb_musicxml_score *score);

/** @brief What a score says of itself. @param score Required.
 * @return The score's, valid until its arena is reset or destroyed; never NULL. */
TB_API const tb_musicxml_info *tb_musicxml_info_of(const tb_musicxml_score *score);

/** @brief How many parts a score lists. @param score Required. @return The count, 1 or more. */
TB_API size_t tb_musicxml_part_count(const tb_musicxml_score *score);

/**
 * @brief A part by position, in the order of the part list.
 * @param score Required.
 * @param index Below tb_musicxml_part_count(); anything else is a contract violation.
 * @param[out] part Required; the part, its texts the score's.
 */
TB_API void tb_musicxml_part_at(const tb_musicxml_score *score, size_t index,
                                tb_musicxml_part *part);

/**
 * @brief Find a part by its ID.
 * @param score Required.
 * @param id The ID: `P1`.
 * @param[out] index Required; its position, unchanged when there is none.
 * @return false when no part has the ID.
 */
TB_API bool tb_musicxml_find_part(const tb_musicxml_score *score, tb_text id, size_t *index);

/** @brief How many measures a score has, which each part with music has too.
 * @param score Required. @return The count. */
TB_API size_t tb_musicxml_measure_count(const tb_musicxml_score *score);

/**
 * @brief A measure of a part, found at once whatever its position.
 * @param score Required.
 * @param part Below tb_musicxml_part_count(); anything else is a contract violation.
 * @param index From 0, below the part's `measure_count`; anything else is a contract violation.
 * It is a position in the file, and not the number that is printed.
 * @param[out] measure Required; the measure, its number the score's.
 */
TB_API void tb_musicxml_measure_at(const tb_musicxml_score *score, size_t part, size_t index,
                                   tb_musicxml_measure *measure);

/**
 * @brief Name a result, for a log or a message: "invalid score", "unsupported".
 * @param result Any value; one that is no result is named "unknown result".
 * @return A string with static storage duration; never NULL.
 */
TB_API const char *tb_musicxml_result_name(tb_musicxml_result result);

/**
 * @brief Name a fault, for a log or a file: "unknown-element". A name never changes its meaning.
 * @param fault Any value; one that is no fault is named "unknown fault".
 * @return A string with static storage duration; never NULL.
 */
TB_API const char *tb_musicxml_fault_name(tb_musicxml_fault fault);

#endif
