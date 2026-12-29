/* The C a shader is written as, before it is text: values, each made by one
 * line, variables that lines assign, and blocks. What nothing uses is left out
 * as it is printed, so that a writer need not know what will be used, and what
 * is the same for every quad is put before the loop over them. */
#ifndef TB_SHADER_C_TEXT_H
#define TB_SHADER_C_TEXT_H

#include "badger/allocator.h"
#include "badger/array.h"

#include <stdbool.h>
#include <stdint.h>

/* No value. */
#define TB_C_NONE UINT32_MAX
/* The most values one line uses. */
#define TB_C_USES 16

typedef struct tb_c_text
{
    tb_allocator *allocator;
    tb_array *values; /* c_value */
    tb_array *lines;  /* c_line */
    tb_array *blocks; /* uint32_t: the open blocks' first lines */
} tb_c_text;

/* What a line of the text says: an expression in C and the values it names. */
typedef struct tb_c_expression
{
    const char *text;
    uint32_t uses[TB_C_USES];
    uint32_t use_count;
} tb_c_expression;

void tb_c_text_init(tb_c_text *text, tb_allocator *allocator);

/* A value of 32 bits, the same in every lane. */
uint32_t tb_c_literal(tb_c_text *text, uint32_t bits);
/* A value the C calls by a name of its own, such as an input; `uniform` when it
 * is the same for every quad. */
uint32_t tb_c_named(tb_c_text *text, const char *name, bool uniform);
/* The value of an expression that has no effect. */
uint32_t tb_c_define(tb_c_text *text, const tb_c_expression *expression);
/* The value of a call of a function, of `count` values. */
uint32_t tb_c_call(tb_c_text *text, const char *function, const uint32_t *operands, uint32_t count);
/* The four values of a call that gives a tb_lanes4. */
void tb_c_call4(tb_c_text *text, const char *function, const uint32_t *operands, uint32_t count,
                uint32_t values[4]);

/* A variable that starts as zeros, or an array of `length` of them where it is
 * not 0. */
uint32_t tb_c_variable(tb_c_text *text, uint32_t length);
/* Assign a variable, or do to an array what `expression`, a statement, does. */
void tb_c_assign(tb_c_text *text, uint32_t variable, const tb_c_expression *expression);
/* A statement that is always kept. */
void tb_c_statement(tb_c_text *text, const tb_c_expression *expression);

/* Begin a block that runs where a C condition holds. One that is `optional` may
 * run where it does not, which a short one does. */
void tb_c_open_if(tb_c_text *text, const tb_c_expression *condition, bool optional);
void tb_c_open_loop(tb_c_text *text);
/* Leave the innermost open loop where a C condition holds. */
void tb_c_break_if(tb_c_text *text, const tb_c_expression *condition);
void tb_c_close(tb_c_text *text);

/* What the C calls a value. */
const char *tb_c_name(const tb_c_text *text, uint32_t value);
/* Whether a value is the same for every quad and lane of a call. */
bool tb_c_is_uniform(const tb_c_text *text, uint32_t value);
/* Whether a value is a literal, and which. */
bool tb_c_is_literal(const tb_c_text *text, uint32_t value, uint32_t *bits);

/* The lines before the loop over quads, and those inside it, as text. */
void tb_c_print(tb_c_text *text, tb_array *before, tb_array *inside);

#endif
