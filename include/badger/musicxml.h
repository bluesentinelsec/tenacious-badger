/** @file musicxml.h
 * @brief MusicXML 4.0: whether a score is what the format's schema allows, and
 * what is wrong with one that is not.
 *
 * MusicXML is how notation programs exchange scores. tb_musicxml_validate()
 * holds a document that badger/xml.h parsed to the W3C's schema of version
 * 4.0: every element, its place and how often it comes, every attribute, and
 * every value.
 *
 * @code
 * tb_musicxml_error error = TB_ZERO;
 *
 * if (tb_musicxml_validate(document, NULL, &error) != TB_MUSICXML_OK)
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
 * the process.
 *
 * @par Threading
 * Every function here is thread-safe. Nothing is kept between calls.
 */
#ifndef TB_MUSICXML_H
#define TB_MUSICXML_H

#include "badger/allocator.h"
#include "badger/api.h"
#include "badger/xml.h"

#include <stddef.h>

/** @brief Whether a score can be used. */
typedef enum tb_musicxml_result
{
    TB_MUSICXML_OK,         /**< Success. */
    TB_MUSICXML_NO_MEMORY,  /**< The allocator gave no more memory. */
    TB_MUSICXML_INVALID,    /**< The document is not a MusicXML 4.0 score. */
    TB_MUSICXML_UNSUPPORTED /**< It may be a right one, and asks for what is not supported here. */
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
    TB_MUSICXML_FAULT_INSTANCE_TYPE       /**< `xsi:type` or `xsi:nil` is used. */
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
 * their order, then the IDs.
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
