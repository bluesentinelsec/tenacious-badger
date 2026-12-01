/* The Ruby formatter's parts (badger/ruby_format.h): what the parser read,
 * the layout made from it, and the style rules checked on it. */
#ifndef TB_RUBY_FORMAT_INTERNAL_H
#define TB_RUBY_FORMAT_INTERNAL_H

#include "badger/array.h"
#include "badger/ruby_format.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* One token, comment or embedded document, as the parser's token hook
 * reported it: a kind of mruby/compile.h's enum mrb_token_kind, or a
 * character. Keywords read as names (`:end`, `def class`) are names here. */
typedef struct tb_rf_token
{
    int kind;
    size_t begin;
    size_t end;
    uint8_t state_before;
    uint8_t state_after;
    bool in_condition;
    bool in_command_arguments;
} tb_rf_token;

/* A source and everything the parser read of it. The text is borrowed. */
typedef struct tb_rf_source
{
    const char *text;
    size_t length;
    tb_array *tokens;      /* tb_rf_token, in the order of the source */
    tb_array *line_starts; /* size_t: the offset of each line's first byte */
} tb_rf_source;

/* How much the layout may change. */
typedef enum tb_rf_level
{
    /* Every rule of docs/ruby-format.md. */
    TB_RF_LEVEL_FULL,
    /* Spacing and indentation only: every line stays the line it was, for a
     * program whose meaning depends on its lines, as __LINE__ does. */
    TB_RF_LEVEL_KEEP_LINES,
} tb_rf_level;

/* The line of an offset of the source, from 1. */
uint32_t tb_rf_line_of(const tb_rf_source *source, size_t offset);

/* The column of an offset of the source, from 1. */
uint32_t tb_rf_column_of(const tb_rf_source *source, size_t offset);

/* The index after the last token of the string, regular expression or
 * other literal whose first token is at first, and the literals it
 * interpolates. Sets ends[i], when ends is not NULL, for each token that ends
 * one of those literals. */
size_t tb_rf_literal_end(const tb_rf_token *tokens, size_t count, size_t first, bool *ends);

/* Whether a token kind begins a string, command string, regular expression
 * or word list: a literal of more than one token. */
bool tb_rf_is_literal_begin(int kind);

/* Whether a token kind is part of a here document's body. */
bool tb_rf_is_heredoc_part(int kind);

/* The index after a here document's body whose first token is at first. */
size_t tb_rf_heredoc_end(const tb_rf_token *tokens, size_t count, size_t first);

/* Whether a token kind begins an argument of a call written without
 * parentheses, as the lexer reads it after the call's name. */
bool tb_rf_begins_argument(int kind);

/* The rewrites (docs/ruby-format.md, "What it rewrites"), in the order the
 * formatter tries them. Each writes the one spelling the project's style
 * chooses in place of another that Ruby allows. */
typedef enum tb_rf_rewrite
{
    TB_RF_REWRITE_STRINGS,               /* double quotes, needless escapes, ?a, %q, %Q, :"name" */
    TB_RF_REWRITE_WORDS,                 /* %w[a b] as ["a", "b"] */
    TB_RF_REWRITE_NUMBERS,               /* 0X1F as 0x1f, 017 as 0o17 */
    TB_RF_REWRITE_HASH_LABELS,           /* :name => value as name: value */
    TB_RF_REWRITE_TRAILING_COMMAS,       /* [1, 2,] as [1, 2] */
    TB_RF_REWRITE_ENDLESS_DEFS,          /* def name = value as def name, value, end */
    TB_RF_REWRITE_CALLS,                 /* parentheses around arguments and parameters */
    TB_RF_REWRITE_RESCUE,                /* rescue => error as rescue StandardError => error */
    TB_RF_REWRITE_OPERATOR_ASSIGN,       /* x += 1 as x = x + 1 */
    TB_RF_REWRITE_NOT,                   /* not x as !x */
    TB_RF_REWRITE_AND_OR,                /* and, or as &&, || */
    TB_RF_REWRITE_TERNARY,               /* x = c ? a : b as an if */
    TB_RF_REWRITE_MODIFIERS,             /* x if c as an if */
    TB_RF_REWRITE_CONDITION_PARENTHESES, /* if (c) as if c */
    TB_RF_REWRITE_UNLESS,                /* unless c as if !c, until c as while !c */
    TB_RF_REWRITE_COUNT,
} tb_rf_rewrite;

/* One edit of a source: the bytes from begin to end replaced by text, which
 * is on the engine's heap and owned by the edit. */
typedef struct tb_rf_edit
{
    size_t begin;
    size_t end;
    char *text;
    size_t length;
} tb_rf_edit;

/* Appends to edits (tb_rf_edit) the edits of one rewrite of a parsed
 * source, in the order of the source, none overlapping another. */
void tb_rf_find_edits(const tb_rf_source *source, tb_rf_rewrite rewrite, tb_array *edits);

/* Releases each edit's text, and empties the array. */
void tb_rf_clear_edits(tb_array *edits);

/* Fills result, a char array the caller made, with text after the edits
 * whose chosen[i] is true; edits are in order and do not overlap. */
void tb_rf_apply_edits(const char *text, size_t length, const tb_rf_edit *edits, size_t count,
                       const bool *chosen, tb_array *result);

/* Lays the source out at a level. Returns false when the source holds text
 * between its tokens that the layout does not know, which it would lose;
 * otherwise fills text, a char array that the caller made, with the result. */
bool tb_rf_layout(const tb_rf_source *source, tb_rf_level level, tb_array *text);

/* Appends to diagnostics (tb_ruby_format_diagnostic) the style faults of a
 * formatted source. Each message is on the engine's heap, and is appended to
 * messages (char *) too, for the caller to release; each file is `file`,
 * which the caller keeps for the diagnostics' life. */
void tb_rf_check_rules(const tb_rf_source *source, const char *file, tb_array *diagnostics,
                       tb_array *messages);

/* Whether two sources compile to the same program, apart from what their
 * debug information says of lines. False when either does not compile. */
bool tb_rf_same_program(const char *left, size_t left_length, const char *right,
                        size_t right_length);

#endif
