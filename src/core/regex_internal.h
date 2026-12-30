/* What the parts of regular expressions (badger/regex.h) share:
 *
 * - regex_parse.c reads a pattern into a tree of nodes, refusing what is not
 *   supported, with the place and the reason;
 * - regex_compile.c turns the tree into a program for a Pike VM, and works
 *   out what lets a search skip ahead;
 * - regex_vm.c runs a program over a text, every thread in step, one
 *   character at a time;
 * - regex.c is the public interface over them.
 *
 * Private to the engine. */
#ifndef TB_CORE_REGEX_INTERNAL_H
#define TB_CORE_REGEX_INTERNAL_H

#include "badger/regex.h"
#include "unicode_data.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* The greatest code point, and a value no code point has. */
#define TB_REGEX_MAX_CODE_POINT UINT32_C(0x10FFFF)
#define TB_REGEX_NO_CODE_POINT UINT32_MAX
/* A repetition with no greatest count. */
#define TB_REGEX_UNBOUNDED_COUNT UINT32_MAX

/* The alignment of every array the regex modules allocate, whatever its
 * elements: enough for a size, a 64-bit integer or a pointer. */
typedef union tb_regex_aligned {
    size_t size;
    uint64_t wide;
    void *pointer;
} tb_regex_aligned;

#define TB_REGEX_ALIGNMENT TB_ALIGN_OF(tb_regex_aligned)

/* ---------------------------------------------------------------------------
 * A growing array, from the allocator of the compile.
 * ------------------------------------------------------------------------- */

typedef struct tb_regex_vector
{
    void *data;
    size_t length;
    size_t capacity;
    size_t element_size;
} tb_regex_vector;

/* Room for one more element, which is returned zeroed; the length grows by
 * one. Fails fast. */
void *tb_regex_vector_push(const tb_allocator *allocator, tb_regex_vector *vector);
void tb_regex_vector_release(const tb_allocator *allocator, tb_regex_vector *vector);

/* ---------------------------------------------------------------------------
 * The tree a pattern is read into.
 * ------------------------------------------------------------------------- */

typedef enum tb_regex_node_kind
{
    TB_REGEX_NODE_EMPTY,           /* Matches the empty text. */
    TB_REGEX_NODE_CHAR,            /* `value`: one code point. */
    TB_REGEX_NODE_CLASS,           /* `value`: a class of tb_regex_parsed. */
    TB_REGEX_NODE_ANY,             /* Any code point. */
    TB_REGEX_NODE_ANY_BUT_NEWLINE, /* Any code point but '\n'. */
    TB_REGEX_NODE_CONCAT,          /* Its children in turn. */
    TB_REGEX_NODE_ALTERNATE,       /* One of its children, the first preferred. */
    TB_REGEX_NODE_REPEAT,          /* Its one child, `minimum` to `maximum` times. */
    TB_REGEX_NODE_CAPTURE,         /* Its one child; `value`: the group. */
    TB_REGEX_NODE_ASSERT,          /* `value`: a tb_regex_assertion. */
    TB_REGEX_NODE_LOOK             /* Its one child ahead; `value`: 1 when negative. */
} tb_regex_node_kind;

typedef enum tb_regex_assertion
{
    TB_REGEX_ASSERT_TEXT_START,
    TB_REGEX_ASSERT_TEXT_END,
    TB_REGEX_ASSERT_LINE_START,
    TB_REGEX_ASSERT_LINE_END,
    TB_REGEX_ASSERT_WORD_BOUNDARY,
    TB_REGEX_ASSERT_NOT_WORD_BOUNDARY,
    TB_REGEX_ASSERT_UNICODE_WORD_BOUNDARY,
    TB_REGEX_ASSERT_NOT_UNICODE_WORD_BOUNDARY
} tb_regex_assertion;

typedef struct tb_regex_node
{
    tb_regex_node_kind kind;
    uint32_t value;
    uint32_t minimum;
    uint32_t maximum; /* TB_REGEX_UNBOUNDED_COUNT for none. */
    bool greedy;
    uint32_t first_child; /* In tb_regex_parsed.children. */
    uint32_t child_count;
    size_t offset; /* Where in the pattern, for errors. */
    size_t length;
} tb_regex_node;

/* A class: its ranges in tb_regex_parsed.ranges, sorted and apart. */
typedef struct tb_regex_class_ranges
{
    uint32_t first_range;
    uint32_t range_count;
} tb_regex_class_ranges;

/* A group's name, as an offset and a length in the pattern. */
typedef struct tb_regex_name_span
{
    size_t offset;
    size_t length;
} tb_regex_name_span;

/* What reading a pattern made. Every vector is from the compile's
 * allocator. */
typedef struct tb_regex_parsed
{
    tb_regex_vector nodes;    /* tb_regex_node */
    tb_regex_vector children; /* uint32_t: node indexes */
    tb_regex_vector ranges;   /* tb_unicode_range */
    tb_regex_vector classes;  /* tb_regex_class_ranges */
    tb_regex_vector names;    /* tb_regex_name_span, one for each group from 1 */
    uint32_t root;
    size_t group_count;  /* Groups, the whole match included. */
    size_t look_count;   /* Lookaheads. */
    uint32_t word_class; /* The class of Unicode's \w, for \b under (?u). */
} tb_regex_parsed;

/* Reads a pattern. On failure, fills `error` and returns its result; the
 * vectors are to be released either way. */
tb_regex_result tb_regex_parse(const tb_allocator *allocator, tb_text pattern, uint32_t flags,
                               tb_regex_parsed *parsed, tb_regex_error *error);
void tb_regex_parsed_release(const tb_allocator *allocator, tb_regex_parsed *parsed);

/* Fills an error: its result, where, and a message formatted as printf. */
tb_regex_result tb_regex_fail(tb_regex_error *error, tb_regex_result result, size_t offset,
                              size_t length, const char *format, ...);

/* ---------------------------------------------------------------------------
 * The program.
 * ------------------------------------------------------------------------- */

typedef enum tb_regex_op
{
    TB_REGEX_OP_CHAR,            /* x: a code point. */
    TB_REGEX_OP_CLASS,           /* x: a class. */
    TB_REGEX_OP_ANY,             /* Any code point. */
    TB_REGEX_OP_ANY_BUT_NEWLINE, /* Any code point but '\n'. */
    TB_REGEX_OP_SPLIT,           /* Go on at x, and with less priority at y. */
    TB_REGEX_OP_JUMP,            /* Go on at x. */
    TB_REGEX_OP_SAVE,            /* Keep the position in slot x. */
    TB_REGEX_OP_ASSERT,          /* Go on if assertion x holds. */
    TB_REGEX_OP_LOOK,            /* Go on if lookahead x matches, or for a negative one does not. */
    TB_REGEX_OP_MATCH            /* A match. */
} tb_regex_op;

typedef struct tb_regex_instruction
{
    uint32_t op;
    uint32_t x;
    uint32_t y;
} tb_regex_instruction;

/* A class of the program: its ranges in tb_regex.ranges, and the ASCII
 * code points it holds as a bitmap, so that ASCII is tested at once. */
typedef struct tb_regex_class
{
    uint32_t first_range;
    uint32_t range_count;
    uint32_t ascii[4];
} tb_regex_class;

/* A lookahead: where its program begins, and whether it must not match. */
typedef struct tb_regex_look
{
    uint32_t start;
    bool negative;
} tb_regex_look;

struct tb_regex
{
    tb_allocator allocator;
    char *pattern;
    size_t pattern_length;
    tb_regex_instruction *program;
    size_t program_length;
    tb_regex_class *classes;
    size_t class_count;
    tb_unicode_range *ranges;
    size_t range_count;
    tb_regex_look *looks;
    size_t look_count;
    size_t group_count;
    tb_regex_name_span *names; /* group_count entries; entry 0 is empty. */
    uint32_t word_class;

    /* What lets a search skip ahead (regex_compile.c). */
    bool anchored; /* Every match begins at the start of the text. */
    bool literal;  /* The pattern is `prefix`, and nothing else. */
    char *prefix;  /* Bytes every match begins with, or NULL. */
    size_t prefix_length;
    bool first_bytes_known; /* Every match begins with a byte of `first_bytes`. */
    size_t first_byte_count;
    unsigned char first_byte; /* The one byte, when there is one. */
    bool first_bytes[256];
};

/* Compiles a tree into `regex`, whose allocator and pattern are set. */
tb_regex_result tb_regex_compile_program(const tb_regex_parsed *parsed, size_t limit,
                                         tb_regex *regex, tb_regex_error *error);

/* Whether a class of the program holds a code point. */
bool tb_regex_class_contains(const tb_regex *regex, uint32_t class_index, uint32_t code_point);

/* Whether `position` falls inside a well-formed character of `input`, which
 * no match may begin or end at. A position after an invalid byte is not. */
bool tb_regex_inside_character(tb_text input, size_t position);

/* The pattern a matcher was made for (regex_vm.c). */
const tb_regex *tb_regex_matcher_regex(const tb_regex_matcher *matcher);

/* Decodes the character at `position`, before `length`: returns its code
 * point and sets its width, or returns TB_REGEX_NO_CODE_POINT with a width
 * of 1 for a byte that begins no well-formed sequence. */
uint32_t tb_regex_decode(const unsigned char *bytes, size_t length, size_t position, size_t *width);

#endif
