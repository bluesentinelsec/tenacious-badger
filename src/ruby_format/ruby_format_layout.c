/* The Ruby formatter's layout (docs/ruby-format.md): the source's tokens,
 * strings and comments, laid out again with the spacing, indentation, line
 * breaks and blank lines of the project's Ruby style. Only the text between
 * tokens changes, apart from three rewrites that keep the program: a block's
 * braces become do and end, a statement's semicolon becomes a line break,
 * and then and a loop's do before a line break go. */
#include "ruby_format_internal.h"

#include "badger/array.h"
#include "badger/memory.h"
#include "badger/str.h"

#include <mruby.h>
#include <mruby/compile.h>

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

/* Spaces in one level of indentation. */
#define TB_RF_INDENT_WIDTH 2
#define TB_RF_NONE SIZE_MAX

/* ---------------------------------------------------------------------------
 * Items: what the layout places. A token is one, and so is a whole string or
 * regular expression, with what it interpolates, a here document's body, a
 * comment, an embedded document, and the data after __END__.
 * ------------------------------------------------------------------------- */

typedef enum tb_rf_item_type
{
    TB_RF_ITEM_TOKEN,
    TB_RF_ITEM_LITERAL,
    TB_RF_ITEM_HEREDOC_BODY,
    TB_RF_ITEM_COMMENT,
    TB_RF_ITEM_EMBEDDED_DOCUMENT,
    TB_RF_ITEM_DATA,
} tb_rf_item_type;

/* What the layout makes of an item beyond its kind. */
enum
{
    TB_RF_ROLE_PARAMETERS_OPEN = 1 << 0,  /* the | that opens a block's parameters */
    TB_RF_ROLE_PARAMETERS_CLOSE = 1 << 1, /* the | that closes them, or an empty || */
    TB_RF_ROLE_CONVERTED = 1 << 2,        /* a block's brace written as do or end */
};

typedef struct tb_rf_item
{
    tb_rf_item_type type;
    int kind;
    const tb_rf_token *token;
    size_t begin;
    size_t end;
    uint32_t line;
    /* A newline token, which ends a statement, came before it. */
    bool terminated;
    unsigned roles;
    /* The bracket that closes or opens this one; for a closing |, the block's opener. */
    size_t partner;
    /* What is written in place of the source's text, or NULL. */
    const char *text;
} tb_rf_item;

static bool tb_rf_is_paren_open(int kind)
{
    return kind == '(' || kind == MRB_TOKEN_LPAREN || kind == MRB_TOKEN_LPAREN_ARG;
}

static bool tb_rf_is_bracket_open(int kind)
{
    return kind == '[' || kind == MRB_TOKEN_LBRACK;
}

static bool tb_rf_is_brace_open(int kind)
{
    return kind == '{' || kind == MRB_TOKEN_LBRACE || kind == MRB_TOKEN_LBRACE_ARG ||
           kind == MRB_TOKEN_LAMBEG;
}

/* A brace that opens a block, as do would. */
static bool tb_rf_is_block_brace(int kind)
{
    return kind == '{' || kind == MRB_TOKEN_LBRACE_ARG || kind == MRB_TOKEN_LAMBEG;
}

static bool tb_rf_is_block_do(int kind)
{
    return kind == MRB_TOKEN_DO || kind == MRB_TOKEN_DO_BLOCK || kind == MRB_TOKEN_DO_LAMBDA;
}

bool tb_rf_is_literal_begin(int kind)
{
    return kind == MRB_TOKEN_STRING_BEG || kind == MRB_TOKEN_XSTRING_BEG ||
           kind == MRB_TOKEN_REGEXP_BEG || kind == MRB_TOKEN_WORDS_BEG ||
           kind == MRB_TOKEN_SYMBOLS_BEG;
}

static bool tb_rf_is_literal_end(int kind)
{
    return kind == MRB_TOKEN_STRING || kind == MRB_TOKEN_XSTRING || kind == MRB_TOKEN_REGEXP;
}

bool tb_rf_is_heredoc_part(int kind)
{
    return kind == MRB_TOKEN_HD_STRING_PART || kind == MRB_TOKEN_HD_STRING_MID ||
           kind == MRB_TOKEN_HD_STRING_DVAR || kind == MRB_TOKEN_HD_LITERAL_DELIM ||
           kind == MRB_TOKEN_HEREDOC_END;
}

/* What a literal's tokens are inside: its text, or the code of an
 * interpolation, with the braces open in that code. */
typedef struct tb_rf_literal_level
{
    bool interpolation;
    size_t braces;
} tb_rf_literal_level;

size_t tb_rf_literal_end(const tb_rf_token *tokens, size_t count, size_t first, bool *ends)
{
    tb_array *levels = TB_ARRAY_CREATE(NULL, tb_rf_literal_level);
    size_t end = count;
    for (size_t index = first; index < count; index++)
    {
        int kind = tokens[index].kind;
        size_t depth = tb_array_length(levels);
        tb_rf_literal_level *top =
            depth == 0 ? NULL : TB_ARRAY_AT(levels, tb_rf_literal_level, depth - 1);
        bool in_code = top == NULL || top->interpolation;
        if (in_code && tb_rf_is_literal_begin(kind))
        {
            tb_rf_literal_level text = {false, 0};
            tb_array_push(levels, &text);
            continue;
        }
        if (top == NULL)
        {
            /* The first token is no literal's beginning: it is all of one. */
            end = index + 1;
            break;
        }
        if (top->interpolation)
        {
            if (tb_rf_is_brace_open(kind))
            {
                top->braces++;
            }
            else if (kind == '}' && top->braces > 0)
            {
                top->braces--;
            }
            else if (kind == '}')
            {
                tb_array_pop(levels, NULL);
            }
            continue;
        }
        if (kind == MRB_TOKEN_STRING_DVAR)
        {
            /* The variable of #@name, which no brace closes. */
            index++;
            continue;
        }
        if (kind == MRB_TOKEN_STRING_PART)
        {
            tb_rf_literal_level code = {true, 0};
            tb_array_push(levels, &code);
            continue;
        }
        if (tb_rf_is_literal_end(kind))
        {
            if (ends != NULL)
            {
                ends[index] = true;
            }
            tb_array_pop(levels, NULL);
            if (tb_array_length(levels) == 0)
            {
                end = index + 1;
                break;
            }
        }
    }
    tb_array_destroy(levels);
    return end;
}

/* The index after a here document's body that begins at first. */
size_t tb_rf_heredoc_end(const tb_rf_token *tokens, size_t count, size_t first)
{
    for (size_t index = first; index < count; index++)
    {
        if (tokens[index].kind == MRB_TOKEN_HEREDOC_END)
        {
            return index + 1;
        }
    }
    return count;
}

static tb_rf_item_type tb_rf_type_of_token(int kind)
{
    switch (kind)
    {
    case MRB_TOKEN_COMMENT:
        return TB_RF_ITEM_COMMENT;
    case MRB_TOKEN_EMBEDDED_DOCUMENT:
        return TB_RF_ITEM_EMBEDDED_DOCUMENT;
    case MRB_TOKEN_DATA:
        return TB_RF_ITEM_DATA;
    default:
        return TB_RF_ITEM_TOKEN;
    }
}

static void tb_rf_build_items(const tb_rf_source *source, tb_array *items)
{
    const tb_rf_token *tokens = TB_ARRAY_DATA(source->tokens, tb_rf_token);
    size_t count = tb_array_length(source->tokens);
    bool terminated = false;
    size_t index = 0;
    while (index < count)
    {
        const tb_rf_token *token = &tokens[index];
        if (token->kind == '\n')
        {
            terminated = true;
            index++;
            continue;
        }
        tb_rf_item item = TB_ZERO;
        item.kind = token->kind;
        item.token = token;
        item.begin = token->begin;
        item.partner = TB_RF_NONE;
        size_t next = index + 1;
        if (tb_rf_is_literal_begin(token->kind))
        {
            item.type = TB_RF_ITEM_LITERAL;
            next = tb_rf_literal_end(tokens, count, index, NULL);
        }
        else if (tb_rf_is_heredoc_part(token->kind))
        {
            item.type = TB_RF_ITEM_HEREDOC_BODY;
            next = tb_rf_heredoc_end(tokens, count, index);
        }
        else
        {
            item.type = tb_rf_type_of_token(token->kind);
        }
        item.end = tokens[next - 1].end;
        if (item.type == TB_RF_ITEM_HEREDOC_BODY)
        {
            /* The body ends with its terminator's line, less the newline. */
            if (item.end > item.begin && source->text[item.end - 1] == '\n')
            {
                item.end--;
            }
        }
        else
        {
            /* A here document's body ends no statement: the newline before it
             * ends the one before it, for the item after it. */
            item.terminated = terminated;
            terminated = false;
        }
        if (item.type == TB_RF_ITEM_DATA)
        {
            item.end = source->length;
        }
        item.line = tb_rf_line_of(source, item.begin);
        tb_array_push(items, &item);
        index = next;
    }
}

/* Pairs each bracket with the one that closes it. */
static void tb_rf_match_brackets(tb_rf_item *items, size_t count, tb_array *stack)
{
    tb_array_clear(stack);
    for (size_t index = 0; index < count; index++)
    {
        int kind = items[index].kind;
        if (items[index].type != TB_RF_ITEM_TOKEN)
        {
            continue;
        }
        if (tb_rf_is_paren_open(kind) || tb_rf_is_bracket_open(kind) || tb_rf_is_brace_open(kind))
        {
            tb_array_push(stack, &index);
            continue;
        }
        if (kind != ')' && kind != ']' && kind != '}')
        {
            continue;
        }
        if (tb_array_length(stack) == 0)
        {
            continue;
        }
        size_t open = 0;
        tb_array_pop(stack, &open);
        items[open].partner = index;
        items[index].partner = open;
    }
}

/* Marks the | that open and close each block's parameters. */
static void tb_rf_mark_parameters(tb_rf_item *items, size_t count)
{
    for (size_t index = 0; index + 1 < count; index++)
    {
        int kind = items[index].kind;
        if (!tb_rf_is_block_do(kind) && !tb_rf_is_block_brace(kind))
        {
            continue;
        }
        tb_rf_item *first = &items[index + 1];
        if (first->kind == MRB_TOKEN_OROP)
        {
            first->roles |= TB_RF_ROLE_PARAMETERS_OPEN | TB_RF_ROLE_PARAMETERS_CLOSE;
            first->partner = index;
            continue;
        }
        if (first->kind != '|')
        {
            continue;
        }
        first->roles |= TB_RF_ROLE_PARAMETERS_OPEN;
        size_t at = index + 2;
        while (at < count && items[at].kind != '|')
        {
            /* Step over what a default value brackets. */
            bool opens = items[at].partner != TB_RF_NONE && items[at].partner > at;
            at = opens ? items[at].partner + 1 : at + 1;
        }
        if (at < count)
        {
            items[at].roles |= TB_RF_ROLE_PARAMETERS_CLOSE;
            items[at].partner = index;
        }
    }
}

/* Whether do, in place of a block's brace, would be read as the brace is:
 * as the lexer would read it there, not as a loop's or a command's do. */
static bool tb_rf_brace_reads_as_do(const tb_rf_item *items, size_t index)
{
    const tb_rf_token *token = items[index].token;
    if (token->kind == MRB_TOKEN_LAMBEG)
    {
        return true;
    }
    if (token->kind != '{')
    {
        return false;
    }
    if (index > 0 && (items[index - 1].kind == MRB_TOKEN_BEGIN_BLOCK ||
                      items[index - 1].kind == MRB_TOKEN_END_BLOCK))
    {
        return false;
    }
    if (token->in_condition)
    {
        return false;
    }
    return !(token->in_command_arguments && token->state_before != EXPR_CMDARG);
}

/* Whether a line from first to last holds the start of a here document,
 * whose body must follow the line it starts on. */
static bool tb_rf_lines_hold_heredoc(const bool *heredoc_lines, uint32_t first, uint32_t last)
{
    for (uint32_t line = first; line <= last; line++)
    {
        if (heredoc_lines[line])
        {
            return true;
        }
    }
    return false;
}

/* Writes as do and end each block's braces that do and end would not
 * change: never a block inside one that keeps its braces. */
static void tb_rf_convert_braces(tb_rf_item *items, size_t count, const bool *heredoc_lines)
{
    size_t kept_open = 0;
    for (size_t index = 0; index < count; index++)
    {
        tb_rf_item *item = &items[index];
        if (item->type != TB_RF_ITEM_TOKEN)
        {
            continue;
        }
        if (item->kind == '}' && item->partner != TB_RF_NONE)
        {
            const tb_rf_item *open = &items[item->partner];
            bool kept_block = tb_rf_is_block_brace(open->kind);
            if (kept_block && kept_open > 0)
            {
                kept_open--;
            }
            continue;
        }
        if (!tb_rf_is_block_brace(item->kind) || item->partner == TB_RF_NONE)
        {
            continue;
        }
        tb_rf_item *close = &items[item->partner];
        bool convert = kept_open == 0 && tb_rf_brace_reads_as_do(items, index) &&
                       !tb_rf_lines_hold_heredoc(heredoc_lines, item->line, close->line);
        if (!convert)
        {
            kept_open++;
            continue;
        }
        item->kind = item->token->kind == MRB_TOKEN_LAMBEG ? MRB_TOKEN_DO_LAMBDA : MRB_TOKEN_DO;
        item->text = "do";
        item->roles |= TB_RF_ROLE_CONVERTED;
        close->kind = MRB_TOKEN_END;
        close->text = "end";
        close->roles |= TB_RF_ROLE_CONVERTED;
    }
}

/* ---------------------------------------------------------------------------
 * Frames: what is open where a line begins, which sets its indentation.
 * ------------------------------------------------------------------------- */

typedef enum tb_rf_frame_type
{
    TB_RF_FRAME_KEYWORD, /* closed by end */
    TB_RF_FRAME_PAREN,
    TB_RF_FRAME_BRACKET,
    TB_RF_FRAME_BRACE,
} tb_rf_frame_type;

typedef struct tb_rf_frame
{
    tb_rf_frame_type type;
    int kind;
    /* The indentation of the line it opened on, in levels. */
    size_t indent;
    /* The statement it opened in. */
    size_t serial;
    /* A def's name and parameters are still being read. */
    bool def_header;
    size_t def_item;
} tb_rf_frame;

static bool tb_rf_opens_keyword_frame(int kind)
{
    switch (kind)
    {
    case MRB_TOKEN_CLASS:
    case MRB_TOKEN_MODULE:
    case MRB_TOKEN_DEF:
    case MRB_TOKEN_BEGIN:
    case MRB_TOKEN_IF:
    case MRB_TOKEN_UNLESS:
    case MRB_TOKEN_WHILE:
    case MRB_TOKEN_UNTIL:
    case MRB_TOKEN_FOR:
    case MRB_TOKEN_CASE:
    case MRB_TOKEN_DO:
    case MRB_TOKEN_DO_BLOCK:
    case MRB_TOKEN_DO_LAMBDA:
        return true;
    default:
        return false;
    }
}

static bool tb_rf_is_definition(int kind)
{
    return kind == MRB_TOKEN_DEF || kind == MRB_TOKEN_CLASS || kind == MRB_TOKEN_MODULE;
}

static bool tb_rf_is_closer(int kind)
{
    return kind == MRB_TOKEN_END || kind == '}' || kind == ')' || kind == ']';
}

/* ---------------------------------------------------------------------------
 * Output lines, for the blank-line rules.
 * ------------------------------------------------------------------------- */

typedef enum tb_rf_line_kind
{
    TB_RF_LINE_CODE,
    TB_RF_LINE_COMMENT,
    TB_RF_LINE_BLANK,
    TB_RF_LINE_VERBATIM,
} tb_rf_line_kind;

typedef struct tb_rf_line
{
    size_t start;
    tb_rf_line_kind kind;
    /* The fewest frames open on it, and whether more are open at its end. */
    size_t least_depth;
    bool opens_body;
    /* Its last code is the end of a method, class or module. */
    bool ends_definition;
} tb_rf_line;

typedef struct tb_rf_layout_state
{
    const tb_rf_source *source;
    tb_rf_level level;
    tb_rf_item *items;
    size_t count;
    const bool *heredoc_lines;
    tb_array *text;   /* char */
    tb_array *frames; /* tb_rf_frame */
    tb_array *lines;  /* tb_rf_line */
    bool line_open;
    size_t line_indent;
    size_t serial;
    bool at_statement_start;
    bool pending_break;
    bool in_parameters;
    size_t previous;      /* the last item placed */
    size_t previous_code; /* the last token or literal placed on the line */
} tb_rf_layout_state;

static tb_rf_frame *tb_rf_top(const tb_rf_layout_state *state)
{
    size_t depth = tb_array_length(state->frames);
    return depth == 0 ? NULL : TB_ARRAY_AT(state->frames, tb_rf_frame, depth - 1);
}

static tb_rf_line *tb_rf_last_line(const tb_rf_layout_state *state)
{
    size_t count = tb_array_length(state->lines);
    return count == 0 ? NULL : TB_ARRAY_AT(state->lines, tb_rf_line, count - 1);
}

static void tb_rf_append(tb_rf_layout_state *state, const char *bytes, size_t length)
{
    if (length > 0)
    {
        tb_array_append(state->text, bytes, length);
    }
}

static void tb_rf_append_char(tb_rf_layout_state *state, char character)
{
    tb_array_push(state->text, &character);
}

static void tb_rf_begin_line(tb_rf_layout_state *state, tb_rf_line_kind kind)
{
    tb_rf_line line = {0};
    line.start = tb_array_length(state->text);
    line.kind = kind;
    line.least_depth = tb_array_length(state->frames);
    tb_array_push(state->lines, &line);
}

/* Counts each line that verbatim text appended, from offset on. */
static void tb_rf_count_verbatim_lines(tb_rf_layout_state *state, size_t from)
{
    const char *text = TB_ARRAY_DATA(state->text, char);
    size_t length = tb_array_length(state->text);
    for (size_t offset = from; offset < length; offset++)
    {
        if (text[offset] == '\n')
        {
            tb_rf_line line = {0};
            line.start = offset + 1;
            line.kind = TB_RF_LINE_VERBATIM;
            line.least_depth = tb_array_length(state->frames);
            tb_array_push(state->lines, &line);
        }
    }
}

static void tb_rf_end_line(tb_rf_layout_state *state)
{
    tb_rf_line *line = tb_rf_last_line(state);
    if (line != NULL)
    {
        line->opens_body = line->opens_body || tb_array_length(state->frames) > line->least_depth;
    }
    tb_rf_append_char(state, '\n');
    state->line_open = false;
}

static void tb_rf_append_blank_line(tb_rf_layout_state *state)
{
    tb_rf_begin_line(state, TB_RF_LINE_BLANK);
    tb_rf_append_char(state, '\n');
}

/* Puts a blank line before output line `at`. */
static void tb_rf_insert_blank_line(tb_rf_layout_state *state, size_t at)
{
    tb_rf_line *line = TB_ARRAY_AT(state->lines, tb_rf_line, at);
    size_t offset = line->start;
    char newline = '\n';
    tb_array_insert(state->text, offset, &newline);
    size_t count = tb_array_length(state->lines);
    for (size_t index = at; index < count; index++)
    {
        TB_ARRAY_AT(state->lines, tb_rf_line, index)->start++;
    }
    tb_rf_line blank = {0};
    blank.start = offset;
    blank.kind = TB_RF_LINE_BLANK;
    tb_array_insert(state->lines, at, &blank);
}

static void tb_rf_statement_boundary(tb_rf_layout_state *state)
{
    state->serial++;
    state->at_statement_start = true;
    tb_rf_frame *top = tb_rf_top(state);
    if (top != NULL && top->def_header)
    {
        top->def_header = false;
    }
}

/* ---------------------------------------------------------------------------
 * Indentation.
 * ------------------------------------------------------------------------- */

static tb_rf_frame_type tb_rf_frame_type_closed_by(int kind)
{
    switch (kind)
    {
    case ')':
        return TB_RF_FRAME_PAREN;
    case ']':
        return TB_RF_FRAME_BRACKET;
    case '}':
        return TB_RF_FRAME_BRACE;
    default:
        return TB_RF_FRAME_KEYWORD;
    }
}

/* The depth, counted from 1, of the open frame a closer closes; 0 for none. */
static size_t tb_rf_frame_closed(const tb_rf_layout_state *state, int kind)
{
    tb_rf_frame_type type = tb_rf_frame_type_closed_by(kind);
    size_t depth = tb_array_length(state->frames);
    while (depth > 0)
    {
        if (TB_ARRAY_AT(state->frames, tb_rf_frame, depth - 1)->type == type)
        {
            return depth;
        }
        depth--;
    }
    return 0;
}

/* A keyword that continues its frame at the frame's own indentation. */
static bool tb_rf_is_middle(const tb_rf_layout_state *state, int kind)
{
    switch (kind)
    {
    case MRB_TOKEN_ELSE:
    case MRB_TOKEN_ELSIF:
    case MRB_TOKEN_ENSURE:
    case MRB_TOKEN_RESCUE:
    case MRB_TOKEN_WHEN:
    case MRB_TOKEN_THEN:
        return true;
    case MRB_TOKEN_IN: {
        const tb_rf_frame *top = tb_rf_top(state);
        return top != NULL && top->kind == MRB_TOKEN_CASE;
    }
    default:
        return false;
    }
}

static size_t tb_rf_indent_of(const tb_rf_layout_state *state, const tb_rf_item *item)
{
    const tb_rf_frame *top = tb_rf_top(state);
    bool code = item->type == TB_RF_ITEM_TOKEN || item->type == TB_RF_ITEM_LITERAL;
    if (code && tb_rf_is_closer(item->kind))
    {
        size_t depth = tb_rf_frame_closed(state, item->kind);
        if (depth > 0)
        {
            return TB_ARRAY_AT(state->frames, tb_rf_frame, depth - 1)->indent;
        }
    }
    if (code && top != NULL && top->type == TB_RF_FRAME_KEYWORD &&
        tb_rf_is_middle(state, item->kind))
    {
        return top->indent;
    }
    size_t indent = top == NULL ? 0 : top->indent + 1;
    /* A line that goes on with a statement begun on a line before. */
    bool opened_in_statement = top != NULL && top->serial == state->serial;
    if (code && !state->at_statement_start && !opened_in_statement)
    {
        indent++;
    }
    return indent;
}

/* ---------------------------------------------------------------------------
 * Spacing between two items on a line.
 * ------------------------------------------------------------------------- */

/* Nothing follows these on their line before the next item. */
static bool tb_rf_glues_after(const tb_rf_item *item)
{
    if ((item->roles & TB_RF_ROLE_PARAMETERS_OPEN) != 0 &&
        (item->roles & TB_RF_ROLE_PARAMETERS_CLOSE) == 0)
    {
        return true;
    }
    switch (item->kind)
    {
    case '(':
    case '[':
    case '.':
    case '!':
    case '~':
    case MRB_TOKEN_LPAREN:
    case MRB_TOKEN_LPAREN_ARG:
    case MRB_TOKEN_LBRACK:
    case MRB_TOKEN_ANDDOT:
    case MRB_TOKEN_COLON2:
    case MRB_TOKEN_COLON3:
    case MRB_TOKEN_UMINUS:
    case MRB_TOKEN_UMINUS_NUM:
    case MRB_TOKEN_UPLUS:
    case MRB_TOKEN_STAR:
    case MRB_TOKEN_DSTAR:
    case MRB_TOKEN_AMPER:
    case MRB_TOKEN_SYMBEG:
    case MRB_TOKEN_DOT2:
    case MRB_TOKEN_DOT3:
    case MRB_TOKEN_BDOT2:
    case MRB_TOKEN_BDOT3:
        return true;
    default:
        return false;
    }
}

/* Nothing comes between these and the item before them. */
static bool tb_rf_glues_before(const tb_rf_item *item)
{
    if ((item->roles & TB_RF_ROLE_PARAMETERS_CLOSE) != 0 &&
        (item->roles & TB_RF_ROLE_PARAMETERS_OPEN) == 0)
    {
        return true;
    }
    if (item->type != TB_RF_ITEM_TOKEN)
    {
        return false;
    }
    switch (item->kind)
    {
    case ',':
    case ';':
    case ')':
    case ']':
    case '(':
    case '[':
    case '.':
    case MRB_TOKEN_ANDDOT:
    case MRB_TOKEN_COLON2:
    case MRB_TOKEN_LABEL_TAG:
    case MRB_TOKEN_DOT2:
    case MRB_TOKEN_DOT3:
        return true;
    default:
        return false;
    }
}

/* Whether two operators written together would be read as one, as `*` and
 * `=` are read as `*=`. */
static bool tb_rf_would_fuse(const char *text, const tb_rf_item *left, const tb_rf_item *right)
{
    static const char *const operators[] = {
        "*=", "**", "&=", "&&", "&.", "!=", "!~", "-=", "+=", "<=", "<<",
        ">=", ">>", "==", "=~", "=>", "|=", "||", "^=", "%=", "/=", "::"};
    if (left->type != TB_RF_ITEM_TOKEN || left->kind == MRB_TOKEN_SYMBEG || left->text != NULL ||
        right->text != NULL)
    {
        return false;
    }
    char pair[2] = {text[left->end - 1], text[right->begin]};
    for (size_t index = 0; index < sizeof(operators) / sizeof(operators[0]); index++)
    {
        if (pair[0] == operators[index][0] && pair[1] == operators[index][1])
        {
            return true;
        }
    }
    return false;
}

static bool tb_rf_space_between(const char *text, const tb_rf_item *left, const tb_rf_item *right)
{
    if (right->type == TB_RF_ITEM_COMMENT)
    {
        return true;
    }
    if (right->kind == '}' && right->type == TB_RF_ITEM_TOKEN && tb_rf_is_brace_open(left->kind) &&
        left->type == TB_RF_ITEM_TOKEN)
    {
        return false;
    }
    if (tb_rf_would_fuse(text, left, right))
    {
        return true;
    }
    if (tb_rf_glues_after(left) || tb_rf_glues_before(right))
    {
        return false;
    }
    if (left->kind == MRB_TOKEN_LAMBDA && tb_rf_is_paren_open(right->kind))
    {
        return false;
    }
    return true;
}

/* ---------------------------------------------------------------------------
 * Placing items.
 * ------------------------------------------------------------------------- */

static bool tb_rf_full(const tb_rf_layout_state *state, const tb_rf_item *item)
{
    return state->level == TB_RF_LEVEL_FULL && !state->heredoc_lines[item->line];
}

/* Whether the text between two items is only what the layout rewrites:
 * spaces, tabs, newlines and a backslash that continues a line. */
static bool tb_rf_gap_is_layout(const char *text, size_t begin, size_t end, size_t *newlines,
                                bool *continued)
{
    *newlines = 0;
    *continued = false;
    for (size_t offset = begin; offset < end; offset++)
    {
        char character = text[offset];
        if (character == '\n')
        {
            (*newlines)++;
            continue;
        }
        if (character == ' ' || character == '\t' || character == '\f' || character == '\v' ||
            character == '\r')
        {
            continue;
        }
        if (character == '\\' && offset + 1 < end && text[offset + 1] == '\n')
        {
            *continued = true;
            continue;
        }
        return false;
    }
    return true;
}

static void tb_rf_append_item_text(tb_rf_layout_state *state, const tb_rf_item *item)
{
    if (item->text != NULL)
    {
        tb_rf_append(state, item->text, tb_str_length(item->text));
        return;
    }
    size_t end = item->end;
    if (item->type == TB_RF_ITEM_COMMENT)
    {
        while (end > item->begin &&
               (state->source->text[end - 1] == ' ' || state->source->text[end - 1] == '\t' ||
                state->source->text[end - 1] == '\r'))
        {
            end--;
        }
    }
    tb_rf_append(state, state->source->text + item->begin, end - item->begin);
}

static void tb_rf_append_indent(tb_rf_layout_state *state, size_t indent)
{
    for (size_t space = 0; space < indent * TB_RF_INDENT_WIDTH; space++)
    {
        tb_rf_append_char(state, ' ');
    }
    state->line_indent = indent;
}

/* Whether an item starts a method, class or module definition. */
static bool tb_rf_starts_definition(const tb_rf_layout_state *state, const tb_rf_item *item)
{
    return item->type == TB_RF_ITEM_TOKEN && tb_rf_is_definition(item->kind) &&
           state->at_statement_start;
}

/* The blank lines to put before an item that begins a line, by the rules;
 * may put one before the comments above a definition instead. */
static size_t tb_rf_blank_lines_before(tb_rf_layout_state *state, const tb_rf_item *item,
                                       size_t newlines)
{
    if (state->level == TB_RF_LEVEL_KEEP_LINES)
    {
        return newlines > 0 ? newlines - 1 : 0;
    }
    size_t blanks = newlines >= 2 ? 1 : 0;
    const tb_rf_line *last = tb_rf_last_line(state);
    bool code = item->type == TB_RF_ITEM_TOKEN || item->type == TB_RF_ITEM_LITERAL;
    bool closes = code && (tb_rf_is_closer(item->kind) || tb_rf_is_middle(state, item->kind));
    if (last == NULL || closes || last->opens_body)
    {
        return 0;
    }
    if (last->ends_definition)
    {
        return 1;
    }
    if (blanks > 0 || !tb_rf_starts_definition(state, item))
    {
        return blanks;
    }
    /* A definition: the blank line goes above the comments directly over it. */
    size_t at = tb_array_length(state->lines);
    while (at > 0 && TB_ARRAY_AT(state->lines, tb_rf_line, at - 1)->kind == TB_RF_LINE_COMMENT)
    {
        at--;
    }
    if (at == 0)
    {
        return 0;
    }
    const tb_rf_line *above = TB_ARRAY_AT(state->lines, tb_rf_line, at - 1);
    if (above->kind == TB_RF_LINE_BLANK || above->opens_body)
    {
        return 0;
    }
    if (at == tb_array_length(state->lines))
    {
        return 1;
    }
    tb_rf_insert_blank_line(state, at);
    return 0;
}

/* Whether a line break must come before an item. */
static bool tb_rf_breaks_before(const tb_rf_layout_state *state, const tb_rf_item *item)
{
    if (!tb_rf_full(state, item) || item->type != TB_RF_ITEM_TOKEN)
    {
        return false;
    }
    if ((item->roles & TB_RF_ROLE_CONVERTED) != 0)
    {
        return item->kind == MRB_TOKEN_END;
    }
    return item->kind == MRB_TOKEN_END || tb_rf_is_middle(state, item->kind);
}

/* Starts the line an item begins, with its blank lines and indentation. */
static void tb_rf_start_line(tb_rf_layout_state *state, const tb_rf_item *item, size_t newlines,
                             bool continued)
{
    if (state->line_open)
    {
        if (continued)
        {
            tb_rf_append(state, " \\", 2);
        }
        tb_rf_end_line(state);
    }
    if (state->previous != TB_RF_NONE)
    {
        size_t blanks = tb_rf_blank_lines_before(state, item, newlines);
        for (size_t blank = 0; blank < blanks; blank++)
        {
            tb_rf_append_blank_line(state);
        }
    }
    tb_rf_line_kind kind = item->type == TB_RF_ITEM_COMMENT ? TB_RF_LINE_COMMENT : TB_RF_LINE_CODE;
    tb_rf_begin_line(state, kind);
    tb_rf_append_indent(state, tb_rf_indent_of(state, item));
    /* else, rescue and their kin begin a body, as an opener's line does. */
    if (kind == TB_RF_LINE_CODE && tb_rf_is_middle(state, item->kind))
    {
        tb_rf_last_line(state)->opens_body = true;
    }
    state->line_open = true;
    state->previous_code = TB_RF_NONE;
}

static void tb_rf_push_frame(tb_rf_layout_state *state, tb_rf_frame_type type, int kind,
                             size_t item_index)
{
    tb_rf_frame frame = TB_ZERO;
    frame.type = type;
    frame.kind = kind;
    frame.indent = state->line_indent;
    frame.serial = state->serial;
    frame.def_header = kind == MRB_TOKEN_DEF;
    frame.def_item = item_index;
    tb_array_push(state->frames, &frame);
}

static void tb_rf_pop_to(tb_rf_layout_state *state, size_t depth)
{
    tb_rf_line *line = tb_rf_last_line(state);
    tb_rf_frame closed = TB_ZERO;
    while (tb_array_length(state->frames) >= depth)
    {
        tb_array_pop(state->frames, &closed);
    }
    if (line != NULL)
    {
        if (tb_array_length(state->frames) < line->least_depth)
        {
            line->least_depth = tb_array_length(state->frames);
        }
        line->ends_definition = tb_rf_is_definition(closed.kind);
    }
}

/* The last item of a def's name: `name`, or `self.name`. */
static size_t tb_rf_def_name_end(const tb_rf_layout_state *state, size_t def_item)
{
    size_t after = def_item + 2;
    if (after + 1 < state->count &&
        (state->items[after].kind == '.' || state->items[after].kind == MRB_TOKEN_COLON2))
    {
        return after + 1;
    }
    return def_item + 1;
}

/* Whether an = ends a def's header: def name = value, which has no end. */
static bool tb_rf_ends_endless_def(const tb_rf_layout_state *state, const tb_rf_frame *top)
{
    if (top == NULL || top->kind != MRB_TOKEN_DEF || !top->def_header ||
        state->previous_code == TB_RF_NONE)
    {
        return false;
    }
    size_t name_end = tb_rf_def_name_end(state, top->def_item);
    size_t before = state->previous_code;
    if (before == name_end)
    {
        return true;
    }
    const tb_rf_item *closing = &state->items[before];
    return closing->kind == ')' && closing->partner == name_end + 1;
}

/* Updates the frames for a token or literal just placed. */
static void tb_rf_track_frames(tb_rf_layout_state *state, size_t index)
{
    const tb_rf_item *item = &state->items[index];
    int kind = item->kind;
    tb_rf_line *line = tb_rf_last_line(state);
    if (line != NULL)
    {
        line->ends_definition = false;
    }
    if (item->type != TB_RF_ITEM_TOKEN)
    {
        return;
    }
    if (tb_rf_is_closer(kind))
    {
        size_t depth = tb_rf_frame_closed(state, kind);
        if (depth > 0)
        {
            tb_rf_pop_to(state, depth);
        }
        return;
    }
    if (kind == '=' && tb_rf_ends_endless_def(state, tb_rf_top(state)))
    {
        tb_rf_pop_to(state, tb_array_length(state->frames));
        return;
    }
    if (tb_rf_opens_keyword_frame(kind))
    {
        tb_rf_push_frame(state, TB_RF_FRAME_KEYWORD, kind, index);
    }
    else if (tb_rf_is_paren_open(kind))
    {
        tb_rf_push_frame(state, TB_RF_FRAME_PAREN, kind, index);
    }
    else if (tb_rf_is_bracket_open(kind))
    {
        tb_rf_push_frame(state, TB_RF_FRAME_BRACKET, kind, index);
    }
    else if (tb_rf_is_brace_open(kind))
    {
        tb_rf_push_frame(state, TB_RF_FRAME_BRACE, kind, index);
    }
}

/* Whether a block opened by this item begins its body after it: a block
 * with no parameters, or the | that closes them. */
static bool tb_rf_ends_block_header(const tb_rf_layout_state *state, size_t index)
{
    const tb_rf_item *item = &state->items[index];
    if ((item->roles & TB_RF_ROLE_PARAMETERS_CLOSE) != 0)
    {
        return true;
    }
    if (!tb_rf_is_block_do(item->kind) && !tb_rf_is_block_brace(item->kind))
    {
        return false;
    }
    bool parameters_follow = index + 1 < state->count &&
                             (state->items[index + 1].roles & TB_RF_ROLE_PARAMETERS_OPEN) != 0;
    return !parameters_follow;
}

/* What a token just placed starts after it: a statement, a line. */
static void tb_rf_after_token(tb_rf_layout_state *state, size_t index)
{
    const tb_rf_item *item = &state->items[index];
    if ((item->roles & TB_RF_ROLE_PARAMETERS_OPEN) != 0)
    {
        state->in_parameters = (item->roles & TB_RF_ROLE_PARAMETERS_CLOSE) == 0;
    }
    else if ((item->roles & TB_RF_ROLE_PARAMETERS_CLOSE) != 0)
    {
        state->in_parameters = false;
    }
    if (tb_rf_ends_block_header(state, index))
    {
        tb_rf_statement_boundary(state);
        /* A do's body goes on lines of its own; a kept brace's stays put. */
        int opener = item->kind;
        if ((item->roles & TB_RF_ROLE_PARAMETERS_CLOSE) != 0 && item->partner != TB_RF_NONE)
        {
            opener = state->items[item->partner].kind;
        }
        if (tb_rf_is_block_do(opener) && tb_rf_full(state, item))
        {
            state->pending_break = true;
        }
        return;
    }
    switch (item->kind)
    {
    case MRB_TOKEN_BEGIN:
    case MRB_TOKEN_ELSE:
    case MRB_TOKEN_ENSURE:
        tb_rf_statement_boundary(state);
        state->pending_break = state->pending_break || tb_rf_full(state, item);
        break;
    case ';':
    case MRB_TOKEN_THEN:
    case MRB_TOKEN_DO_COND:
        tb_rf_statement_boundary(state);
        break;
    default:
        break;
    }
}

/* Whether a semicolon, then, or a loop's do is dropped for a line break. */
static bool tb_rf_drops(const tb_rf_layout_state *state, const tb_rf_item *item)
{
    if (!tb_rf_full(state, item) || item->type != TB_RF_ITEM_TOKEN)
    {
        return false;
    }
    if (item->kind == MRB_TOKEN_THEN || item->kind == MRB_TOKEN_DO_COND)
    {
        return true;
    }
    if (item->kind != ';' || state->in_parameters)
    {
        return false;
    }
    const tb_rf_frame *top = tb_rf_top(state);
    return top == NULL || top->type == TB_RF_FRAME_KEYWORD;
}

/* Places one item. Returns false for text between items that the layout
 * does not know. */
static bool tb_rf_place(tb_rf_layout_state *state, size_t index)
{
    const tb_rf_item *item = &state->items[index];
    const char *text = state->source->text;
    size_t gap_begin = state->previous == TB_RF_NONE ? 0 : state->items[state->previous].end;
    size_t newlines = 0;
    bool continued = false;
    if (!tb_rf_gap_is_layout(text, gap_begin, item->begin, &newlines, &continued))
    {
        return false;
    }
    if (item->terminated)
    {
        tb_rf_statement_boundary(state);
    }
    if (item->type == TB_RF_ITEM_HEREDOC_BODY)
    {
        /* Its lines are text of a string, written as they are. */
        if (state->line_open)
        {
            tb_rf_end_line(state);
        }
        size_t from = tb_array_length(state->text);
        tb_rf_begin_line(state, TB_RF_LINE_VERBATIM);
        tb_rf_append(state, text + item->begin, item->end - item->begin);
        tb_rf_count_verbatim_lines(state, from);
        state->line_open = true;
        state->previous = index;
        return true;
    }
    if (item->type == TB_RF_ITEM_COMMENT && state->line_open && newlines == 0)
    {
        tb_rf_append_char(state, ' ');
        tb_rf_append_item_text(state, item);
        state->previous = index;
        return true;
    }
    if (tb_rf_drops(state, item))
    {
        tb_rf_statement_boundary(state);
        state->pending_break = true;
        state->previous = index;
        return true;
    }
    if (item->type == TB_RF_ITEM_EMBEDDED_DOCUMENT || item->type == TB_RF_ITEM_DATA)
    {
        /* Written from the first column, as Ruby reads them. */
        if (state->line_open)
        {
            tb_rf_end_line(state);
        }
        size_t blanks =
            state->previous == TB_RF_NONE ? 0 : tb_rf_blank_lines_before(state, item, newlines);
        for (size_t blank = 0; blank < blanks; blank++)
        {
            tb_rf_append_blank_line(state);
        }
        size_t from = tb_array_length(state->text);
        tb_rf_begin_line(state, TB_RF_LINE_VERBATIM);
        tb_rf_append(state, text + item->begin, item->end - item->begin);
        tb_rf_count_verbatim_lines(state, from);
        state->line_open = item->type == TB_RF_ITEM_EMBEDDED_DOCUMENT;
        state->previous = index;
        return true;
    }
    bool code = item->type != TB_RF_ITEM_COMMENT;
    bool new_line = !state->line_open || newlines > 0 || state->pending_break ||
                    tb_rf_breaks_before(state, item);
    if (new_line)
    {
        tb_rf_start_line(state, item, newlines, continued);
    }
    else if (state->previous_code != TB_RF_NONE &&
             tb_rf_space_between(text, &state->items[state->previous_code], item))
    {
        tb_rf_append_char(state, ' ');
    }
    tb_rf_append_item_text(state, item);
    state->previous = index;
    if (!code)
    {
        return true;
    }
    state->pending_break = false;
    /* The frames read the code before this item: an endless def's = follows
     * its name or its parameters. */
    tb_rf_track_frames(state, index);
    state->previous_code = index;
    state->at_statement_start = false;
    tb_rf_after_token(state, index);
    return true;
}

bool tb_rf_layout(const tb_rf_source *source, tb_rf_level level, tb_array *text)
{
    bool laid_out = true;
    tb_array *items = TB_ARRAY_CREATE(NULL, tb_rf_item);
    tb_array *stack = TB_ARRAY_CREATE(NULL, size_t);
    size_t line_count = tb_array_length(source->line_starts);
    bool *heredoc_lines = (bool *)tb_calloc(line_count + 2, sizeof(bool));
    tb_rf_build_items(source, items);
    tb_rf_item *data = TB_ARRAY_DATA(items, tb_rf_item);
    size_t count = tb_array_length(items);
    for (size_t index = 0; index < count; index++)
    {
        if (data[index].kind == MRB_TOKEN_HEREDOC_BEG)
        {
            heredoc_lines[data[index].line] = true;
        }
    }
    tb_rf_match_brackets(data, count, stack);
    tb_rf_mark_parameters(data, count);
    if (level == TB_RF_LEVEL_FULL)
    {
        tb_rf_convert_braces(data, count, heredoc_lines);
    }

    tb_rf_layout_state state = {0};
    state.source = source;
    state.level = level;
    state.items = data;
    state.count = count;
    state.heredoc_lines = heredoc_lines;
    state.text = text;
    state.frames = TB_ARRAY_CREATE(NULL, tb_rf_frame);
    state.lines = TB_ARRAY_CREATE(NULL, tb_rf_line);
    state.at_statement_start = true;
    state.previous = TB_RF_NONE;
    state.previous_code = TB_RF_NONE;
    bool reached_data = false;
    for (size_t index = 0; index < count && laid_out; index++)
    {
        laid_out = tb_rf_place(&state, index);
        reached_data = reached_data || data[index].type == TB_RF_ITEM_DATA;
    }
    if (laid_out && !reached_data)
    {
        size_t tail = count == 0 ? 0 : data[count - 1].end;
        size_t newlines = 0;
        bool continued = false;
        laid_out = tb_rf_gap_is_layout(source->text, tail, source->length, &newlines, &continued);
        if (state.line_open)
        {
            tb_rf_end_line(&state);
        }
    }
    tb_array_destroy(state.frames);
    tb_array_destroy(state.lines);
    tb_free(heredoc_lines);
    tb_array_destroy(stack);
    tb_array_destroy(items);
    return laid_out;
}
