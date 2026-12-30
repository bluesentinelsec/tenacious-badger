#include "shader_c_text.h"

#include "badger/assert.h"
#include "badger/fmt.h"
#include "badger/str.h"

#include <string.h>

/* The most lines of an optional block that run without asking. */
#define SHORT_BLOCK 12

typedef struct c_value
{
    const char *name;
    uint32_t owner; /* the value whose line makes it; itself but for a part of four */
    uint32_t bits;
    uint32_t length; /* of an array */
    bool literal;
    bool uniform;
    bool variable;
    bool live;
} c_value;

typedef enum c_line_kind
{
    LINE_DEFINE,
    LINE_DEFINE4,
    LINE_ASSIGN,
    LINE_STATEMENT,
    LINE_IF,
    LINE_LOOP,
    LINE_BREAK,
    LINE_CLOSE
} c_line_kind;

typedef struct c_line
{
    c_line_kind kind;
    tb_c_expression expression;
    uint32_t value; /* what it makes or assigns */
    uint32_t match; /* IF, LOOP: its CLOSE; CLOSE, BREAK: the block's first line */
    bool optional;  /* IF */
    bool live;
} c_line;

void tb_c_text_init(tb_c_text *text, tb_allocator *allocator)
{
    text->allocator = allocator;
    text->values = TB_ARRAY_CREATE(allocator, c_value);
    text->lines = TB_ARRAY_CREATE(allocator, c_line);
    text->blocks = TB_ARRAY_CREATE(allocator, uint32_t);
}

static c_value *value_at(const tb_c_text *text, uint32_t value)
{
    return TB_ARRAY_AT(text->values, c_value, value);
}

static c_line *line_at(const tb_c_text *text, uint32_t line)
{
    return TB_ARRAY_AT(text->lines, c_line, line);
}

static uint32_t add_value(tb_c_text *text, const c_value *value)
{
    const uint32_t index = (uint32_t)tb_array_length(text->values);

    (void)tb_array_push(text->values, value);
    return index;
}

static uint32_t add_line(tb_c_text *text, const c_line *line)
{
    const uint32_t index = (uint32_t)tb_array_length(text->lines);

    (void)tb_array_push(text->lines, line);
    return index;
}

const char *tb_c_name(const tb_c_text *text, uint32_t value)
{
    return value_at(text, value)->name;
}

bool tb_c_is_uniform(const tb_c_text *text, uint32_t value)
{
    return value_at(text, value)->uniform;
}

bool tb_c_is_literal(const tb_c_text *text, uint32_t value, uint32_t *bits)
{
    *bits = value_at(text, value)->bits;
    return value_at(text, value)->literal;
}

uint32_t tb_c_literal(tb_c_text *text, uint32_t bits)
{
    const c_value made = {.name = tb_fmt_string(text->allocator, "tb_lanes_bits(0x%xu)", bits),
                          .owner = TB_C_NONE,
                          .bits = bits,
                          .literal = true,
                          .uniform = true};

    return add_value(text, &made);
}

uint32_t tb_c_named(tb_c_text *text, const char *name, bool uniform)
{
    const c_value made = {.name = name, .owner = TB_C_NONE, .uniform = uniform};

    return add_value(text, &made);
}

static bool all_uniform(const tb_c_text *text, const tb_c_expression *expression)
{
    for (uint32_t index = 0; index < expression->use_count; index++)
    {
        if (!value_at(text, expression->uses[index])->uniform)
        {
            return false;
        }
    }
    return true;
}

static uint32_t define(tb_c_text *text, c_line_kind kind, const tb_c_expression *expression)
{
    const uint32_t index = (uint32_t)tb_array_length(text->values);
    const c_value made = {.name = tb_fmt_string(text->allocator, "v%u", index),
                          .owner = index,
                          .uniform = all_uniform(text, expression)};
    const c_line line = {.kind = kind, .expression = *expression, .value = index};

    (void)add_value(text, &made);
    (void)add_line(text, &line);
    return index;
}

uint32_t tb_c_define(tb_c_text *text, const tb_c_expression *expression)
{
    return define(text, LINE_DEFINE, expression);
}

/* `function(a, b, c)`. */
static tb_c_expression call_of(tb_c_text *text, const char *function, const uint32_t *operands,
                               uint32_t count)
{
    tb_c_expression expression = {.use_count = count};
    const char *arguments = "";

    TB_ASSERT(count <= TB_C_USES);
    for (uint32_t index = 0; index < count; index++)
    {
        expression.uses[index] = operands[index];
        arguments = tb_fmt_string(text->allocator, "%s%s%s", arguments, index > 0 ? ", " : "",
                                  tb_c_name(text, operands[index]));
    }
    expression.text = tb_fmt_string(text->allocator, "%s(%s)", function, arguments);
    return expression;
}

uint32_t tb_c_call(tb_c_text *text, const char *function, const uint32_t *operands, uint32_t count)
{
    const tb_c_expression expression = call_of(text, function, operands, count);

    return define(text, LINE_DEFINE, &expression);
}

void tb_c_call4(tb_c_text *text, const char *function, const uint32_t *operands, uint32_t count,
                uint32_t values[4])
{
    const tb_c_expression expression = call_of(text, function, operands, count);
    const uint32_t whole = define(text, LINE_DEFINE4, &expression);
    const c_value of = *value_at(text, whole);

    for (uint32_t part = 0; part < 4; part++)
    {
        const c_value made = {.name = tb_fmt_string(text->allocator, "%s.part[%u]", of.name, part),
                              .owner = whole,
                              .uniform = of.uniform};
        values[part] = add_value(text, &made);
    }
}

uint32_t tb_c_variable(tb_c_text *text, uint32_t length)
{
    const uint32_t index = (uint32_t)tb_array_length(text->values);
    const c_value made = {.name = tb_fmt_string(text->allocator, "x%u", index),
                          .owner = index,
                          .length = length,
                          .variable = true};

    return add_value(text, &made);
}

void tb_c_assign(tb_c_text *text, uint32_t variable, const tb_c_expression *expression)
{
    const c_line line = {.kind = LINE_ASSIGN, .expression = *expression, .value = variable};

    TB_ASSERT(value_at(text, variable)->variable);
    (void)add_line(text, &line);
}

void tb_c_statement(tb_c_text *text, const tb_c_expression *expression)
{
    const c_line line = {.kind = LINE_STATEMENT, .expression = *expression, .value = TB_C_NONE};

    (void)add_line(text, &line);
}

static void open_block(tb_c_text *text, const c_line *line)
{
    const uint32_t index = add_line(text, line);

    (void)tb_array_push(text->blocks, &index);
}

void tb_c_open_if(tb_c_text *text, const tb_c_expression *condition, bool optional)
{
    const c_line line = {
        .kind = LINE_IF, .expression = *condition, .value = TB_C_NONE, .optional = optional};

    open_block(text, &line);
}

void tb_c_open_loop(tb_c_text *text)
{
    const c_line line = {.kind = LINE_LOOP, .value = TB_C_NONE};

    open_block(text, &line);
}

void tb_c_break_if(tb_c_text *text, const tb_c_expression *condition)
{
    c_line line = {.kind = LINE_BREAK, .expression = *condition, .value = TB_C_NONE};
    size_t depth = tb_array_length(text->blocks);

    do
    {
        TB_ASSERT(depth > 0);
        depth--;
        line.match = *TB_ARRAY_AT(text->blocks, uint32_t, depth);
    } while (line_at(text, line.match)->kind != LINE_LOOP);
    (void)add_line(text, &line);
}

void tb_c_close(tb_c_text *text)
{
    uint32_t first = 0;

    tb_array_pop(text->blocks, &first);
    const c_line line = {.kind = LINE_CLOSE, .value = TB_C_NONE, .match = first};
    /* The lines move as one is added. */
    const uint32_t last = add_line(text, &line);
    line_at(text, first)->match = last;
}

/* ---------------------------------------------------------------------------
 * What is used.
 * ------------------------------------------------------------------------- */

static void keep(const tb_c_text *text, c_line *line, bool *changed)
{
    if (line->live)
    {
        return;
    }
    line->live = true;
    *changed = true;
    for (uint32_t index = 0; index < line->expression.use_count; index++)
    {
        const uint32_t owner = value_at(text, line->expression.uses[index])->owner;
        if (owner != TB_C_NONE)
        {
            value_at(text, owner)->live = true;
        }
    }
}

/* Keep each block that holds a line that is kept. */
static void keep_blocks_around(const tb_c_text *text, uint32_t index, const uint32_t *parents,
                               bool *changed)
{
    for (uint32_t block = parents[index]; block != TB_C_NONE; block = parents[block])
    {
        keep(text, line_at(text, block), changed);
        line_at(text, line_at(text, block)->match)->live = true;
    }
}

/* From the last line to the first, until nothing more is found: a loop's lines
 * use what later lines of it assign. */
static void find_live(const tb_c_text *text, const uint32_t *parents)
{
    const uint32_t count = (uint32_t)tb_array_length(text->lines);
    bool changed = true;

    while (changed)
    {
        changed = false;
        for (uint32_t index = count; index-- > 0;)
        {
            c_line *const line = line_at(text, index);
            bool wanted = line->kind == LINE_STATEMENT;
            if (line->value != TB_C_NONE)
            {
                wanted = value_at(text, line->value)->live;
            }
            if (line->kind == LINE_BREAK)
            {
                wanted = line_at(text, line->match)->live;
            }
            if (wanted && !line->live)
            {
                keep(text, line, &changed);
                keep_blocks_around(text, index, parents, &changed);
            }
        }
    }
}

/* The block each line is in. */
static uint32_t *find_parents(const tb_c_text *text)
{
    const uint32_t count = (uint32_t)tb_array_length(text->lines);
    uint32_t *const parents = (uint32_t *)tb_allocator_calloc(
        text->allocator, count + 1u, sizeof(uint32_t), TB_ALIGN_OF(uint32_t));
    uint32_t block = TB_C_NONE;

    for (uint32_t index = 0; index < count; index++)
    {
        const c_line_kind kind = line_at(text, index)->kind;
        if (kind == LINE_CLOSE)
        {
            block = parents[line_at(text, index)->match];
        }
        parents[index] = block;
        if (kind == LINE_IF || kind == LINE_LOOP)
        {
            block = index;
        }
    }
    return parents;
}

/* ---------------------------------------------------------------------------
 * Printing.
 * ------------------------------------------------------------------------- */

static void print(tb_array *out, uint32_t depth, const char *line)
{
    for (uint32_t index = 0; index < depth; index++)
    {
        tb_array_append(out, "    ", 4);
    }
    tb_array_append(out, line, tb_str_length(line));
    tb_array_append(out, "\n", 1);
}

/* Whether an optional block is short enough to run whether or not a lane needs
 * it, which costs less than a branch foretold wrongly. */
static bool is_short(const tb_c_text *text, uint32_t first)
{
    const c_line *const open = line_at(text, first);
    uint32_t kept = 0;

    if (!open->optional)
    {
        return false;
    }
    for (uint32_t index = first + 1; index < open->match; index++)
    {
        const c_line *const line = line_at(text, index);
        if (line->live && line->kind != LINE_DEFINE && line->kind != LINE_ASSIGN)
        {
            return false;
        }
        const bool hoisted = line->kind == LINE_DEFINE && value_at(text, line->value)->uniform;
        kept += line->live && !hoisted ? 1u : 0u;
    }
    return kept <= SHORT_BLOCK;
}

static void print_variables(const tb_c_text *text, tb_array *inside)
{
    for (uint32_t index = 0; index < tb_array_length(text->values); index++)
    {
        const c_value *const value = value_at(text, index);
        if (!value->variable || !value->live)
        {
            continue;
        }
        print(inside, 2,
              value->length == 0
                  ? tb_fmt_string(text->allocator, "tb_lanes %s = tb_lanes_bits(0u);", value->name)
                  : tb_fmt_string(text->allocator, "tb_lanes %s[%u] = {0};", value->name,
                                  value->length));
    }
}

/* A line that makes or assigns a value, or does something. */
static void print_plain(const tb_c_text *text, const c_line *line, uint32_t depth, tb_array *out)
{
    const char *const says = line->expression.text;
    const c_value *const value = line->value == TB_C_NONE ? NULL : value_at(text, line->value);

    if (value == NULL)
    {
        print(out, depth, tb_fmt_string(text->allocator, "%s;", says));
        return;
    }
    if (line->kind == LINE_DEFINE || line->kind == LINE_DEFINE4)
    {
        print(out, depth,
              tb_fmt_string(text->allocator, "const %s %s = %s;",
                            line->kind == LINE_DEFINE ? "tb_lanes" : "tb_lanes4", value->name,
                            says));
        return;
    }
    if (line->kind == LINE_ASSIGN && value->length == 0)
    {
        print(out, depth, tb_fmt_string(text->allocator, "%s = %s;", value->name, says));
        return;
    }
    print(out, depth, tb_fmt_string(text->allocator, "%s;", says));
}

static void print_condition(tb_array *out, uint32_t depth, const char *what, const char *body)
{
    print(out, depth, what);
    print(out, depth, "{");
    if (body != NULL)
    {
        print(out, depth + 1u, body);
        print(out, depth, "}");
    }
}

void tb_c_print(tb_c_text *text, tb_array *before, tb_array *inside)
{
    uint32_t depth = 2;

    TB_ASSERT(tb_array_length(text->blocks) == 0);
    find_live(text, find_parents(text));
    print_variables(text, inside);
    for (uint32_t index = 0; index < tb_array_length(text->lines); index++)
    {
        const c_line *const line = line_at(text, index);
        const char *const says = line->expression.text;
        if (!line->live)
        {
            continue;
        }
        switch (line->kind)
        {
        case LINE_DEFINE:
        case LINE_DEFINE4:
            if (value_at(text, line->value)->uniform)
            {
                print_plain(text, line, 1, before);
                break;
            }
            print_plain(text, line, depth, inside);
            break;
        case LINE_ASSIGN:
        case LINE_STATEMENT:
            print_plain(text, line, depth, inside);
            break;
        case LINE_IF:
            if (!is_short(text, index))
            {
                print_condition(inside, depth, tb_fmt_string(text->allocator, "if (%s)", says),
                                NULL);
                depth++;
            }
            break;
        case LINE_LOOP:
            print_condition(inside, depth, "for (;;)", NULL);
            depth++;
            break;
        case LINE_BREAK:
            print_condition(inside, depth, tb_fmt_string(text->allocator, "if (%s)", says),
                            "break;");
            break;
        case LINE_CLOSE:
            if (!is_short(text, line->match))
            {
                depth--;
                print(inside, depth, "}");
            }
            break;
        }
    }
}
