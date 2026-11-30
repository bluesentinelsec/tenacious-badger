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
