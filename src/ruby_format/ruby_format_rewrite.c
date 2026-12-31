/* The Ruby formatter's rewrites (docs/ruby-format.md, "What it rewrites"):
 * where Ruby allows several spellings of one thing, each rewrite finds the
 * spellings the project's style does not write, in the tokens of a parsed
 * source, and the edits that write the one it does. Finding an edit is not
 * keeping it: ruby_format.c keeps only the edits whose result compiles to
 * the same program. */
#include "ruby_format_internal.h"

#include "badger/array.h"
#include "badger/assert.h"
#include "badger/memory.h"
#include "badger/str.h"

#include <mruby.h>
#include <mruby/compile.h>

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define TB_RF_NONE SIZE_MAX

/* ---------------------------------------------------------------------------
 * Units: what the rewrites read. A token is one, and so is a whole literal
 * with what it interpolates, a here document's body, a comment, and a
 * newline that ends a statement.
 * ------------------------------------------------------------------------- */

typedef enum tb_rf_unit_type
{
    TB_RF_UNIT_TOKEN,
    TB_RF_UNIT_LITERAL,
    TB_RF_UNIT_NEWLINE,
    TB_RF_UNIT_COMMENT,
    TB_RF_UNIT_HEREDOC,
    TB_RF_UNIT_VERBATIM, /* an embedded document, or the data after __END__ */
} tb_rf_unit_type;

typedef struct tb_rf_unit
{
    tb_rf_unit_type type;
    int kind;     /* its first token's */
    size_t token; /* its first token */
    size_t tokens;
    size_t begin;
    size_t end;
    /* The brackets and keyword bodies open around it. An opener and its
     * closer are at the depth outside them; what is between, one deeper. */
    size_t depth;
    /* The bracket, or keyword and end, that pairs with it. */
    size_t partner;
    /* A | around a block's parameters, or the ) after a def's. */
    bool parameters;
} tb_rf_unit;

typedef struct tb_rf_rewriter
{
    const char *text;
    const tb_rf_token *tokens;
    size_t token_count;
    tb_rf_unit *units;
    size_t count;
    tb_array *edits; /* tb_rf_edit */
} tb_rf_rewriter;

static bool tb_rf_is_code(const tb_rf_unit *unit)
{
    return unit->type == TB_RF_UNIT_TOKEN || unit->type == TB_RF_UNIT_LITERAL;
}

static void tb_rf_build_units(tb_rf_rewriter *rewriter, tb_array *units)
{
    const tb_rf_token *tokens = rewriter->tokens;
    size_t count = rewriter->token_count;
    size_t index = 0;
    while (index < count)
    {
        int kind = tokens[index].kind;
        tb_rf_unit unit = TB_ZERO;
        unit.kind = kind;
        unit.token = index;
        unit.begin = tokens[index].begin;
        unit.partner = TB_RF_NONE;
        size_t next = index + 1;
        if (kind == '\n')
        {
            unit.type = TB_RF_UNIT_NEWLINE;
        }
        else if (tb_rf_is_literal_begin(kind))
        {
            unit.type = TB_RF_UNIT_LITERAL;
            next = tb_rf_literal_end(tokens, count, index, NULL);
        }
        else if (tb_rf_is_heredoc_part(kind))
        {
            unit.type = TB_RF_UNIT_HEREDOC;
            next = tb_rf_heredoc_end(tokens, count, index);
        }
        else if (kind == MRB_TOKEN_COMMENT)
        {
            unit.type = TB_RF_UNIT_COMMENT;
        }
        else if (kind == MRB_TOKEN_EMBEDDED_DOCUMENT || kind == MRB_TOKEN_DATA)
        {
            unit.type = TB_RF_UNIT_VERBATIM;
        }
        unit.tokens = next - index;
        unit.end = tokens[next - 1].end;
        tb_array_push(units, &unit);
        index = next;
    }
}

/* ---------------------------------------------------------------------------
 * Structure: which brackets and keyword bodies pair, and how deep each unit is.
 * ------------------------------------------------------------------------- */

typedef enum tb_rf_frame_kind
{
    TB_RF_FRAME_NONE,
    TB_RF_FRAME_PAREN,
    TB_RF_FRAME_BRACKET,
    TB_RF_FRAME_BRACE,
    TB_RF_FRAME_KEYWORD,
} tb_rf_frame_kind;

static tb_rf_frame_kind tb_rf_frame_opened(int kind)
{
    switch (kind)
    {
    case '(':
    case MRB_TOKEN_LPAREN:
    case MRB_TOKEN_LPAREN_ARG:
        return TB_RF_FRAME_PAREN;
    case '[':
    case MRB_TOKEN_LBRACK:
        return TB_RF_FRAME_BRACKET;
    case '{':
    case MRB_TOKEN_LBRACE:
    case MRB_TOKEN_LBRACE_ARG:
    case MRB_TOKEN_LAMBEG:
        return TB_RF_FRAME_BRACE;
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
        return TB_RF_FRAME_KEYWORD;
    default:
        return TB_RF_FRAME_NONE;
    }
}

static tb_rf_frame_kind tb_rf_frame_closed(int kind)
{
    switch (kind)
    {
    case ')':
        return TB_RF_FRAME_PAREN;
    case ']':
        return TB_RF_FRAME_BRACKET;
    case '}':
        return TB_RF_FRAME_BRACE;
    case MRB_TOKEN_END:
        return TB_RF_FRAME_KEYWORD;
    default:
        return TB_RF_FRAME_NONE;
    }
}

/* The code unit before index, or TB_RF_NONE. */
static size_t tb_rf_previous_code(const tb_rf_rewriter *rewriter, size_t index)
{
    size_t at = index;
    while (at > 0)
    {
        at--;
        if (tb_rf_is_code(&rewriter->units[at]))
        {
            return at;
        }
    }
    return TB_RF_NONE;
}

/* The code unit after index, or count. */
static size_t tb_rf_next_code(const tb_rf_rewriter *rewriter, size_t index)
{
    size_t at = index + 1;
    while (at < rewriter->count && !tb_rf_is_code(&rewriter->units[at]))
    {
        at++;
    }
    return at;
}

/* The last unit of a def's name: `name`, or `self.name`. */
static size_t tb_rf_def_name(const tb_rf_rewriter *rewriter, size_t def)
{
    size_t name = def + 1;
    if (name + 2 < rewriter->count && (rewriter->units[name + 1].kind == '.' ||
                                       rewriter->units[name + 1].kind == MRB_TOKEN_COLON2))
    {
        return name + 2;
    }
    return name;
}

/* Whether an = ends the header of the def whose frame is open: the def has
 * no end (def name = value). */
static bool tb_rf_ends_endless_def(const tb_rf_rewriter *rewriter, size_t def, size_t equals)
{
    size_t name = tb_rf_def_name(rewriter, def);
    size_t before = tb_rf_previous_code(rewriter, equals);
    if (before == name)
    {
        return true;
    }
    const tb_rf_unit *closing = &rewriter->units[before];
    return closing->kind == ')' && closing->partner == name + 1;
}

static void tb_rf_match(tb_rf_rewriter *rewriter)
{
    tb_array *stack = TB_ARRAY_CREATE(NULL, size_t);
    for (size_t index = 0; index < rewriter->count; index++)
    {
        tb_rf_unit *unit = &rewriter->units[index];
        size_t depth = tb_array_length(stack);
        unit->depth = depth;
        if (unit->type != TB_RF_UNIT_TOKEN)
        {
            continue;
        }
        tb_rf_frame_kind closes = tb_rf_frame_closed(unit->kind);
        if (closes != TB_RF_FRAME_NONE)
        {
            /* The nearest open frame of its kind; any opened inside it and
             * left open are closed with it. */
            size_t at = depth;
            while (at > 0)
            {
                size_t open = *TB_ARRAY_AT(stack, size_t, at - 1);
                if (tb_rf_frame_opened(rewriter->units[open].kind) == closes)
                {
                    break;
                }
                at--;
            }
            if (at == 0)
            {
                continue;
            }
            size_t open = *TB_ARRAY_AT(stack, size_t, at - 1);
            rewriter->units[open].partner = index;
            unit->partner = open;
            unit->depth = at - 1;
            while (tb_array_length(stack) >= at)
            {
                tb_array_pop(stack, NULL);
            }
            continue;
        }
        if (unit->kind == '=' && depth > 0)
        {
            size_t open = *TB_ARRAY_AT(stack, size_t, depth - 1);
            if (rewriter->units[open].kind == MRB_TOKEN_DEF &&
                tb_rf_ends_endless_def(rewriter, open, index))
            {
                tb_array_pop(stack, NULL);
                unit->depth = depth - 1;
                continue;
            }
        }
        if (tb_rf_frame_opened(unit->kind) != TB_RF_FRAME_NONE)
        {
            tb_array_push(stack, &index);
        }
    }
    tb_array_destroy(stack);
}

static bool tb_rf_opens_block(int kind)
{
    return kind == '{' || kind == MRB_TOKEN_LBRACE_ARG || kind == MRB_TOKEN_LAMBEG ||
           kind == MRB_TOKEN_DO || kind == MRB_TOKEN_DO_BLOCK || kind == MRB_TOKEN_DO_LAMBDA;
}

/* Marks the | that open and close each block's parameters, and the ) that
 * closes a def's: the lexer reads no newline after them, so they end the
 * statement a body begins after. */
static void tb_rf_mark_parameters(tb_rf_rewriter *rewriter)
{
    for (size_t index = 0; index + 1 < rewriter->count; index++)
    {
        if (rewriter->units[index].kind == MRB_TOKEN_DEF)
        {
            size_t open = tb_rf_def_name(rewriter, index) + 1;
            if (open < rewriter->count &&
                tb_rf_frame_opened(rewriter->units[open].kind) == TB_RF_FRAME_PAREN &&
                rewriter->units[open].partner != TB_RF_NONE)
            {
                rewriter->units[rewriter->units[open].partner].parameters = true;
            }
            continue;
        }
        if (!tb_rf_opens_block(rewriter->units[index].kind))
        {
            continue;
        }
        tb_rf_unit *first = &rewriter->units[index + 1];
        if (first->kind == MRB_TOKEN_OROP)
        {
            first->parameters = true;
            continue;
        }
        if (first->kind != '|')
        {
            continue;
        }
        first->parameters = true;
        for (size_t at = index + 2; at < rewriter->count; at++)
        {
            if (rewriter->units[at].kind == '|' && rewriter->units[at].depth == first->depth)
            {
                rewriter->units[at].parameters = true;
                break;
            }
        }
    }
}

/* ---------------------------------------------------------------------------
 * Segments: the statement or expression around a unit.
 * ------------------------------------------------------------------------- */

/* What ends a segment, besides a newline, and a closer of what holds it. */
enum
{
    TB_RF_STOP_STATEMENT = 1 << 0, /* ;, then, else, elsif, when, in, rescue, ensure, a loop's do */
    TB_RF_STOP_MODIFIERS = 1 << 1, /* if, unless, while, until and rescue modifiers */
    TB_RF_STOP_WORDS = 1 << 2,     /* and, or */
    TB_RF_STOP_COMMAND_BLOCK = 1 << 3, /* the do of a command's block */
};

static bool tb_rf_is_modifier(int kind)
{
    return kind == MRB_TOKEN_MODIFIER_IF || kind == MRB_TOKEN_MODIFIER_UNLESS ||
           kind == MRB_TOKEN_MODIFIER_WHILE || kind == MRB_TOKEN_MODIFIER_UNTIL ||
           kind == MRB_TOKEN_MODIFIER_RESCUE;
}

static bool tb_rf_ends_statement(int kind)
{
    switch (kind)
    {
    case ';':
    case MRB_TOKEN_THEN:
    case MRB_TOKEN_ELSE:
    case MRB_TOKEN_ELSIF:
    case MRB_TOKEN_WHEN:
    case MRB_TOKEN_IN:
    case MRB_TOKEN_RESCUE:
    case MRB_TOKEN_ENSURE:
    case MRB_TOKEN_DO_COND:
        return true;
    default:
        return false;
    }
}

static bool tb_rf_stops(const tb_rf_unit *unit, unsigned stops)
{
    if (unit->type == TB_RF_UNIT_NEWLINE || unit->type == TB_RF_UNIT_VERBATIM)
    {
        return true;
    }
    if (unit->type != TB_RF_UNIT_TOKEN)
    {
        return false;
    }
    int kind = unit->kind;
    if ((stops & TB_RF_STOP_STATEMENT) != 0 && tb_rf_ends_statement(kind))
    {
        return true;
    }
    if ((stops & TB_RF_STOP_MODIFIERS) != 0 && tb_rf_is_modifier(kind))
    {
        return true;
    }
    if ((stops & TB_RF_STOP_WORDS) != 0 && (kind == MRB_TOKEN_AND || kind == MRB_TOKEN_OR))
    {
        return true;
    }
    return (stops & TB_RF_STOP_COMMAND_BLOCK) != 0 && kind == MRB_TOKEN_DO_BLOCK;
}

/* The unit after the segment that begins at first, at first's depth: the
 * first unit that stops it, or that closes what holds it. */
static size_t tb_rf_segment_end(const tb_rf_rewriter *rewriter, size_t first, unsigned stops)
{
    size_t depth = rewriter->units[first].depth;
    for (size_t at = first; at < rewriter->count; at++)
    {
        const tb_rf_unit *unit = &rewriter->units[at];
        if (unit->depth < depth)
        {
            return at;
        }
        if (unit->depth == depth && tb_rf_stops(unit, stops))
        {
            return at;
        }
    }
    return rewriter->count;
}

/* Whether a segment begins after this unit, at its depth. */
static bool tb_rf_begins_after(const tb_rf_unit *unit, bool expression)
{
    if (unit->type == TB_RF_UNIT_NEWLINE || unit->type == TB_RF_UNIT_VERBATIM || unit->parameters)
    {
        return true;
    }
    if (unit->type != TB_RF_UNIT_TOKEN)
    {
        return false;
    }
    if (tb_rf_ends_statement(unit->kind))
    {
        return true;
    }
    return expression && tb_rf_is_modifier(unit->kind);
}

/* The first code unit of the statement, or with expression of the
 * expression a modifier takes, that holds index, at its depth. */
static size_t tb_rf_segment_start(const tb_rf_rewriter *rewriter, size_t index, bool expression)
{
    size_t depth = rewriter->units[index].depth;
    size_t at = index;
    while (at > 0)
    {
        const tb_rf_unit *before = &rewriter->units[at - 1];
        if (before->depth < depth ||
            (before->depth == depth && tb_rf_begins_after(before, expression)))
        {
            break;
        }
        at--;
    }
    while (at < index && !tb_rf_is_code(&rewriter->units[at]))
    {
        at++;
    }
    return at;
}

/* The last code unit from first up to end, or TB_RF_NONE. */
static size_t tb_rf_last_code(const tb_rf_rewriter *rewriter, size_t first, size_t end)
{
    size_t at = end;
    while (at > first)
    {
        at--;
        if (tb_rf_is_code(&rewriter->units[at]))
        {
            return at;
        }
    }
    return TB_RF_NONE;
}

/* Whether any unit from first up to end, at any depth, is of a type. */
static bool tb_rf_holds_type(const tb_rf_rewriter *rewriter, size_t first, size_t end,
                             tb_rf_unit_type type)
{
    for (size_t at = first; at < end; at++)
    {
        if (rewriter->units[at].type == type)
        {
            return true;
        }
    }
    return false;
}

/* Whether the units from first up to end start or hold a here document,
 * whose body follows the line it starts on: text moved across lines would
 * move away from it. */
static bool tb_rf_holds_heredoc(const tb_rf_rewriter *rewriter, size_t first, size_t end)
{
    for (size_t at = first; at < end && at < rewriter->count; at++)
    {
        const tb_rf_unit *unit = &rewriter->units[at];
        if (unit->type == TB_RF_UNIT_HEREDOC || unit->kind == MRB_TOKEN_HEREDOC_BEG)
        {
            return true;
        }
    }
    return false;
}

/* Whether a unit at depth, from first up to end, is of a kind. */
static bool tb_rf_holds_kind(const tb_rf_rewriter *rewriter, size_t first, size_t end, size_t depth,
                             int kind)
{
    for (size_t at = first; at < end; at++)
    {
        const tb_rf_unit *unit = &rewriter->units[at];
        if (unit->depth == depth && unit->type == TB_RF_UNIT_TOKEN && unit->kind == kind)
        {
            return true;
        }
    }
    return false;
}

/* Whether the bytes between two offsets are spaces and tabs only. */
static bool tb_rf_blank_between(const char *text, size_t begin, size_t end)
{
    for (size_t at = begin; at < end; at++)
    {
        if (text[at] != ' ' && text[at] != '\t')
        {
            return false;
        }
    }
    return true;
}

static bool tb_rf_unit_text_is(const tb_rf_rewriter *rewriter, const tb_rf_unit *unit,
                               const char *text)
{
    size_t length = tb_str_length(text);
    return unit->end - unit->begin == length &&
           memcmp(rewriter->text + unit->begin, text, length) == 0;
}

/* ---------------------------------------------------------------------------
 * Edits.
 * ------------------------------------------------------------------------- */

static void tb_rf_put(tb_array *out, const char *text)
{
    size_t length = tb_str_length(text);
    if (length > 0)
    {
        tb_array_append(out, text, length);
    }
}

static void tb_rf_put_range(tb_array *out, const char *text, size_t begin, size_t end)
{
    if (end > begin)
    {
        tb_array_append(out, text + begin, end - begin);
    }
}

static void tb_rf_put_char(tb_array *out, char character)
{
    tb_array_push(out, &character);
}

/* Adds an edit of the bytes from begin to end, unless its text is theirs. */
static void tb_rf_add_edit(tb_rf_rewriter *rewriter, size_t begin, size_t end, const tb_array *out)
{
    size_t length = tb_array_length(out);
    const char *text = TB_ARRAY_DATA(out, char);
    if (length == end - begin && (length == 0 || memcmp(text, rewriter->text + begin, length) == 0))
    {
        return;
    }
    size_t count = tb_array_length(rewriter->edits);
    if (count > 0)
    {
        const tb_rf_edit *last = TB_ARRAY_AT(rewriter->edits, tb_rf_edit, count - 1);
        /* Edits overlap where one rewrite is inside another; the inner one
         * is found again once the outer is kept. */
        if (begin < last->end || (begin == last->end && begin == end && last->begin == last->end))
        {
            return;
        }
    }
    tb_rf_edit edit = {0};
    edit.begin = begin;
    edit.end = end;
    edit.length = length;
    edit.text = (char *)tb_malloc(length + 1);
    if (length > 0)
    {
        memcpy(edit.text, text, length);
    }
    edit.text[length] = '\0';
    tb_array_push(rewriter->edits, &edit);
}

/* Adds an edit whose text is one string. */
static void tb_rf_add_edit_text(tb_rf_rewriter *rewriter, size_t begin, size_t end,
                                const char *text)
{
    tb_array *out = TB_ARRAY_CREATE(NULL, char);
    tb_rf_put(out, text);
    tb_rf_add_edit(rewriter, begin, end, out);
    tb_array_destroy(out);
}

void tb_rf_clear_edits(tb_array *edits)
{
    size_t count = tb_array_length(edits);
    for (size_t index = 0; index < count; index++)
    {
        tb_free(TB_ARRAY_AT(edits, tb_rf_edit, index)->text);
    }
    tb_array_clear(edits);
}

void tb_rf_apply_edits(const char *text, size_t length, const tb_rf_edit *edits, size_t count,
                       const bool *chosen, tb_array *result)
{
    tb_array_clear(result);
    size_t at = 0;
    for (size_t index = 0; index < count; index++)
    {
        if (!chosen[index])
        {
            continue;
        }
        tb_rf_put_range(result, text, at, edits[index].begin);
        if (edits[index].length > 0)
        {
            tb_array_append(result, edits[index].text, edits[index].length);
        }
        at = edits[index].end;
    }
    tb_rf_put_range(result, text, at, length);
}

/* ---------------------------------------------------------------------------
 * Strings: one quote, double, and no needless escape.
 * ------------------------------------------------------------------------- */

/* Writes a string's value as the text of a double-quoted string. With
 * escape_controls, a newline, tab or carriage return is written as its escape. */
static void tb_rf_put_quoted(tb_array *out, const char *value, size_t length, bool escape_controls)
{
    for (size_t at = 0; at < length; at++)
    {
        char character = value[at];
        char next = at + 1 < length ? value[at + 1] : '\0';
        if (character == '"' || character == '\\')
        {
            tb_rf_put_char(out, '\\');
            tb_rf_put_char(out, character);
        }
        else if (character == '#' && (next == '{' || next == '$' || next == '@'))
        {
            tb_rf_put(out, "\\#");
        }
        else if (escape_controls && character == '\n')
        {
            tb_rf_put(out, "\\n");
        }
        else if (escape_controls && character == '\t')
        {
            tb_rf_put(out, "\\t");
        }
        else if (escape_controls && character == '\r')
        {
            tb_rf_put(out, "\\r");
        }
        else
        {
            tb_rf_put_char(out, character);
        }
    }
}

/* The closing delimiter of a percent literal whose opening one is given. */
static char tb_rf_closing_delimiter(char opening)
{
    switch (opening)
    {
    case '(':
        return ')';
    case '[':
        return ']';
    case '{':
        return '}';
    case '<':
        return '>';
    default:
        return opening;
    }
}

/* The value of text read as single-quoted text, or a %q's, whose
 * delimiters are opening and closing: a backslash escapes only a backslash
 * and the delimiters. */
static void tb_rf_single_quoted_value(const char *text, size_t length, char opening, char closing,
                                      tb_array *value)
{
    for (size_t at = 0; at < length; at++)
    {
        char character = text[at];
        if (character == '\\' && at + 1 < length)
        {
            char next = text[at + 1];
            if (next == '\\' || next == opening || next == closing)
            {
                tb_rf_put_char(value, next);
                at++;
                continue;
            }
        }
        tb_rf_put_char(value, character);
    }
}

/* 'text' and %q(text) as "text". */
static void tb_rf_rewrite_single_quoted(tb_rf_rewriter *rewriter, const tb_rf_unit *unit)
{
    const char *text = rewriter->text + unit->begin;
    size_t length = unit->end - unit->begin;
    size_t open_length = 1;
    char opening = '\'';
    if (length >= 3 && text[0] == '%' && text[1] == 'q')
    {
        open_length = 3;
        opening = text[2];
    }
    else if (length < 2 || text[0] != '\'')
    {
        return;
    }
    char closing = tb_rf_closing_delimiter(opening);
    tb_array *value = TB_ARRAY_CREATE(NULL, char);
    tb_array *out = TB_ARRAY_CREATE(NULL, char);
    tb_rf_single_quoted_value(text + open_length, length - open_length - 1, opening, closing,
                              value);
    tb_rf_put_char(out, '"');
    tb_rf_put_quoted(out, TB_ARRAY_DATA(value, char), tb_array_length(value), false);
    tb_rf_put_char(out, '"');
    tb_rf_add_edit(rewriter, unit->begin, unit->end, out);
    tb_array_destroy(out);
    tb_array_destroy(value);
}

/* ?a as "a": a character literal's text is a double-quoted string's. */
static void tb_rf_rewrite_character(tb_rf_rewriter *rewriter, const tb_rf_unit *unit)
{
    const char *text = rewriter->text + unit->begin;
    size_t length = unit->end - unit->begin;
    if (length < 2 || text[0] != '?')
    {
        return;
    }
    tb_array *out = TB_ARRAY_CREATE(NULL, char);
    tb_rf_put_char(out, '"');
    if (length == 2 && (text[1] == '"' || text[1] == '#'))
    {
        tb_rf_put_char(out, '\\');
    }
    tb_rf_put_range(out, rewriter->text, unit->begin + 1, unit->end);
    tb_rf_put_char(out, '"');
    tb_rf_add_edit(rewriter, unit->begin, unit->end, out);
    tb_array_destroy(out);
}

static bool tb_rf_is_hex_digit(char character)
{
    return (character >= '0' && character <= '9') || (character >= 'a' && character <= 'f') ||
           (character >= 'A' && character <= 'F');
}

static char tb_rf_lower(char character)
{
    if (character >= 'A' && character <= 'Z')
    {
        return (char)(character - 'A' + 'a');
    }
    return character;
}

/* Whether a backslash before this character in a double-quoted string does
 * nothing: punctuation that needs no escape there. Before is the character
 * before the backslash: after a #, the backslash of {, @ or $ is what keeps
 * the # from interpolating. */
static bool tb_rf_escape_is_needless(char before, char character, char after)
{
    if (character == '"' || character == '\\')
    {
        return false;
    }
    if (before == '#' && (character == '{' || character == '@' || character == '$'))
    {
        return false;
    }
    if (character == '#')
    {
        return after != '{' && after != '$' && after != '@';
    }
    return (character >= '!' && character <= '/') || (character >= ':' && character <= '@') ||
           (character >= '[' && character <= '`') || (character >= '{' && character <= '~');
}

/* Writes the text of a double-quoted string with no needless backslash and
 * lowercase hexadecimal escapes. With delimiter, the text was a %Q's, whose
 * delimiters lose their backslash and whose " gains one. */
static void tb_rf_put_double_quoted_text(tb_array *out, const char *text, size_t length,
                                         char opening, char closing, bool percent)
{
    for (size_t at = 0; at < length; at++)
    {
        char character = text[at];
        if (percent && character == '"')
        {
            tb_rf_put(out, "\\\"");
            continue;
        }
        if (character != '\\' || at + 1 >= length)
        {
            tb_rf_put_char(out, character);
            continue;
        }
        char next = text[at + 1];
        char after = at + 2 < length ? text[at + 2] : '\0';
        if (percent && (next == opening || next == closing) && next != '"')
        {
            tb_rf_put_char(out, next);
            at++;
            continue;
        }
        char before = at > 0 ? text[at - 1] : '\0';
        if (tb_rf_escape_is_needless(before, next, after))
        {
            tb_rf_put_char(out, next);
            at++;
            continue;
        }
        tb_rf_put_char(out, '\\');
        tb_rf_put_char(out, next);
        at++;
        if (next == 'x' || next == 'u')
        {
            /* \xhh, \uhhhh and \u{h...}: their digits in lowercase. */
            while (at + 1 < length && (tb_rf_is_hex_digit(text[at + 1]) || text[at + 1] == '{' ||
                                       (next == 'u' && text[at + 1] == ' ')))
            {
                at++;
                tb_rf_put_char(out, tb_rf_lower(text[at]));
                if (text[at] == '{')
                {
                    while (at + 1 < length && text[at + 1] != '}')
                    {
                        at++;
                        tb_rf_put_char(out, tb_rf_lower(text[at]));
                    }
                }
            }
        }
    }
}

/* Calls back for each token of a literal's own text, not of what it
 * interpolates, from its first token after the one that begins it. */
typedef void tb_rf_text_visit(tb_rf_rewriter *rewriter, size_t token, void *data);

static void tb_rf_visit_literal_text(tb_rf_rewriter *rewriter, const tb_rf_unit *unit,
                                     tb_rf_text_visit *visit, void *data)
{
    const tb_rf_token *tokens = rewriter->tokens;
    size_t end = unit->token + unit->tokens;
    size_t at = unit->token + 1;
    while (at < end)
    {
        int kind = tokens[at].kind;
        visit(rewriter, at, data);
        at++;
        if (kind == MRB_TOKEN_STRING_DVAR)
        {
            /* The variable of #@name, which no brace closes. */
            at++;
            continue;
        }
        if (kind != MRB_TOKEN_STRING_PART)
        {
            continue;
        }
        /* The code of an interpolation, to its closing brace. */
        size_t braces = 0;
        while (at < end)
        {
            int inner = tokens[at].kind;
            if (tb_rf_is_literal_begin(inner))
            {
                at = tb_rf_literal_end(tokens, rewriter->token_count, at, NULL);
                continue;
            }
            at++;
            if (inner == '{' || inner == MRB_TOKEN_LBRACE || inner == MRB_TOKEN_LBRACE_ARG ||
                inner == MRB_TOKEN_LAMBEG)
            {
                braces++;
            }
            else if (inner == '}' && braces == 0)
            {
                break;
            }
            else if (inner == '}')
            {
                braces--;
            }
        }
    }
}

/* What rewriting a double-quoted literal's text needs. */
typedef struct tb_rf_quoted_rewrite
{
    tb_array *out;
    size_t copied; /* the offset up to which the source is written */
    size_t end;    /* the literal's end */
    char opening;
    char closing;
    bool percent;
} tb_rf_quoted_rewrite;

static void tb_rf_rewrite_text_token(tb_rf_rewriter *rewriter, size_t token, void *data)
{
    tb_rf_quoted_rewrite *quoted = (tb_rf_quoted_rewrite *)data;
    const tb_rf_token *text_token = &rewriter->tokens[token];
    size_t begin = text_token->begin;
    size_t end = text_token->end;
    int kind = text_token->kind;
    if (kind == MRB_TOKEN_STRING_PART && end - begin >= 2)
    {
        end -= 2; /* #{ */
    }
    else if (kind == MRB_TOKEN_STRING_DVAR && end - begin >= 1)
    {
        end -= 1; /* the # of #@name */
    }
    bool last = text_token->end == quoted->end;
    if (last && kind == MRB_TOKEN_STRING && end > begin)
    {
        end -= 1; /* the closing quote */
    }
    if (kind != MRB_TOKEN_STRING_PART && kind != MRB_TOKEN_STRING_DVAR &&
        kind != MRB_TOKEN_STRING_MID && kind != MRB_TOKEN_STRING)
    {
        return;
    }
    tb_rf_put_range(quoted->out, rewriter->text, quoted->copied, begin);
    tb_rf_put_double_quoted_text(quoted->out, rewriter->text + begin, end - begin, quoted->opening,
                                 quoted->closing, quoted->percent);
    quoted->copied = end;
    if (last && quoted->percent)
    {
        tb_rf_put_char(quoted->out, '"');
        quoted->copied = quoted->end;
    }
}

/* "text" with no needless escape, and %Q(text) and %(text) as "text". */
static void tb_rf_rewrite_double_quoted(tb_rf_rewriter *rewriter, const tb_rf_unit *unit)
{
    const tb_rf_token *first = &rewriter->tokens[unit->token];
    const char *opener = rewriter->text + first->begin;
    size_t opener_length = first->end - first->begin;
    tb_rf_quoted_rewrite quoted = {0};
    quoted.end = unit->end;
    if (opener_length == 1 && opener[0] == '"')
    {
        quoted.opening = '"';
        quoted.closing = '"';
    }
    else if ((opener_length == 3 && opener[0] == '%' && opener[1] == 'Q') ||
             (opener_length == 2 && opener[0] == '%' &&
              tb_rf_closing_delimiter(opener[1]) != opener[1]))
    {
        quoted.percent = true;
        quoted.opening = opener[opener_length - 1];
        quoted.closing = tb_rf_closing_delimiter(quoted.opening);
    }
    else
    {
        return;
    }
    quoted.out = TB_ARRAY_CREATE(NULL, char);
    tb_rf_put_char(quoted.out, '"');
    quoted.copied = first->end;
    tb_rf_visit_literal_text(rewriter, unit, tb_rf_rewrite_text_token, &quoted);
    tb_rf_put_range(quoted.out, rewriter->text, quoted.copied, unit->end);
    tb_rf_add_edit(rewriter, unit->begin, unit->end, quoted.out);
    tb_array_destroy(quoted.out);
}

/* Whether text is a name a symbol is written with bare: `:name`. */
static bool tb_rf_is_plain_symbol(const char *text, size_t length)
{
    if (length == 0)
    {
        return false;
    }
    for (size_t at = 0; at < length; at++)
    {
        char character = text[at];
        bool letter = (character >= 'a' && character <= 'z') ||
                      (character >= 'A' && character <= 'Z') || character == '_';
        bool digit = character >= '0' && character <= '9';
        bool suffix = at + 1 == length && at > 0 && (character == '?' || character == '!');
        if (!(letter || (digit && at > 0) || suffix))
        {
            return false;
        }
    }
    return true;
}

/* :"name" as :name. */
static void tb_rf_rewrite_quoted_symbol(tb_rf_rewriter *rewriter, size_t index)
{
    const tb_rf_unit *colon = &rewriter->units[index];
    if (index + 1 >= rewriter->count)
    {
        return;
    }
    const tb_rf_unit *literal = &rewriter->units[index + 1];
    if (literal->type != TB_RF_UNIT_LITERAL || literal->begin != colon->end ||
        literal->tokens != 2 || rewriter->text[literal->begin] != '"')
    {
        return;
    }
    const tb_rf_token *string = &rewriter->tokens[literal->token + 1];
    if (string->kind != MRB_TOKEN_STRING || string->end - string->begin < 2)
    {
        return;
    }
    const char *name = rewriter->text + string->begin;
    size_t length = string->end - string->begin - 1;
    if (!tb_rf_is_plain_symbol(name, length))
    {
        return;
    }
    tb_array *out = TB_ARRAY_CREATE(NULL, char);
    tb_rf_put_char(out, ':');
    tb_rf_put_range(out, rewriter->text, string->begin, string->begin + length);
    tb_rf_add_edit(rewriter, colon->begin, literal->end, out);
    tb_array_destroy(out);
}

static void tb_rf_rewrite_strings(tb_rf_rewriter *rewriter)
{
    for (size_t index = 0; index < rewriter->count; index++)
    {
        const tb_rf_unit *unit = &rewriter->units[index];
        if (unit->type == TB_RF_UNIT_TOKEN && unit->kind == MRB_TOKEN_STRING)
        {
            tb_rf_rewrite_single_quoted(rewriter, unit);
        }
        else if (unit->type == TB_RF_UNIT_TOKEN && unit->kind == MRB_TOKEN_CHAR)
        {
            tb_rf_rewrite_character(rewriter, unit);
        }
        else if (unit->type == TB_RF_UNIT_TOKEN && unit->kind == MRB_TOKEN_SYMBEG)
        {
            tb_rf_rewrite_quoted_symbol(rewriter, index);
        }
        else if (unit->type == TB_RF_UNIT_LITERAL && unit->kind == MRB_TOKEN_STRING_BEG)
        {
            bool symbol = index > 0 && rewriter->units[index - 1].kind == MRB_TOKEN_SYMBEG &&
                          rewriter->units[index - 1].end == unit->begin;
            if (!symbol)
            {
                tb_rf_rewrite_double_quoted(rewriter, unit);
            }
        }
    }
}

/* ---------------------------------------------------------------------------
 * Word lists: %w[a b] as ["a", "b"].
 * ------------------------------------------------------------------------- */

static bool tb_rf_is_space(char character)
{
    return character == ' ' || character == '\t' || character == '\n' || character == '\r' ||
           character == '\f' || character == '\v';
}

static void tb_rf_rewrite_word_list(tb_rf_rewriter *rewriter, const tb_rf_unit *unit)
{
    const char *text = rewriter->text;
    const tb_rf_token *first = &rewriter->tokens[unit->token];
    if (first->end - first->begin != 3 || text[first->begin] != '%' ||
        text[first->begin + 1] != 'w')
    {
        return;
    }
    char opening = text[first->begin + 2];
    char closing = tb_rf_closing_delimiter(opening);
    size_t begin = first->end;
    size_t end = unit->end - 1;
    bool lines = false;
    for (size_t at = begin; at < end; at++)
    {
        lines = lines || text[at] == '\n';
    }
    tb_array *out = TB_ARRAY_CREATE(NULL, char);
    tb_array *word = TB_ARRAY_CREATE(NULL, char);
    size_t words = 0;
    tb_rf_put_char(out, '[');
    size_t at = begin;
    while (at < end)
    {
        if (tb_rf_is_space(text[at]))
        {
            at++;
            continue;
        }
        tb_array_clear(word);
        while (at < end && !tb_rf_is_space(text[at]))
        {
            char character = text[at];
            if (character == '\\' && at + 1 < end)
            {
                char next = text[at + 1];
                if (tb_rf_is_space(next) || next == '\\' || next == opening || next == closing)
                {
                    tb_rf_put_char(word, next);
                    at += 2;
                    continue;
                }
            }
            tb_rf_put_char(word, character);
            at++;
        }
        tb_rf_put(out, words == 0 ? (lines ? "\n" : "") : (lines ? ",\n" : ", "));
        tb_rf_put_char(out, '"');
        tb_rf_put_quoted(out, TB_ARRAY_DATA(word, char), tb_array_length(word), true);
        tb_rf_put_char(out, '"');
        words++;
    }
    tb_rf_put(out, lines && words > 0 ? "\n]" : "]");
    tb_rf_add_edit(rewriter, unit->begin, unit->end, out);
    tb_array_destroy(word);
    tb_array_destroy(out);
}

static void tb_rf_rewrite_words(tb_rf_rewriter *rewriter)
{
    for (size_t index = 0; index < rewriter->count; index++)
    {
        const tb_rf_unit *unit = &rewriter->units[index];
        if (unit->type == TB_RF_UNIT_LITERAL && unit->kind == MRB_TOKEN_WORDS_BEG)
        {
            tb_rf_rewrite_word_list(rewriter, unit);
        }
    }
}

/* ---------------------------------------------------------------------------
 * Numbers: lowercase letters, an octal's 0o, and no 0d.
 * ------------------------------------------------------------------------- */

static void tb_rf_rewrite_numbers(tb_rf_rewriter *rewriter)
{
    for (size_t index = 0; index < rewriter->count; index++)
    {
        const tb_rf_unit *unit = &rewriter->units[index];
        if (unit->type != TB_RF_UNIT_TOKEN ||
            (unit->kind != MRB_TOKEN_INTEGER && unit->kind != MRB_TOKEN_FLOAT))
        {
            continue;
        }
        const char *text = rewriter->text + unit->begin;
        size_t length = unit->end - unit->begin;
        tb_array *out = TB_ARRAY_CREATE(NULL, char);
        size_t at = 0;
        bool prefixed = length >= 2 && text[0] == '0';
        if (prefixed && (text[1] == 'd' || text[1] == 'D'))
        {
            at = 2;
        }
        else if (prefixed && text[1] >= '0' && text[1] <= '7')
        {
            tb_rf_put(out, "0o");
            at = 1;
        }
        for (; at < length; at++)
        {
            tb_rf_put_char(out, tb_rf_lower(text[at]));
        }
        tb_rf_add_edit(rewriter, unit->begin, unit->end, out);
        tb_array_destroy(out);
    }
}

/* ---------------------------------------------------------------------------
 * Hashes: a symbol key written as a label.
 * ------------------------------------------------------------------------- */

static void tb_rf_rewrite_hash_labels(tb_rf_rewriter *rewriter)
{
    for (size_t index = 0; index + 2 < rewriter->count; index++)
    {
        const tb_rf_unit *colon = &rewriter->units[index];
        const tb_rf_unit *name = &rewriter->units[index + 1];
        if (colon->type != TB_RF_UNIT_TOKEN || colon->kind != MRB_TOKEN_SYMBEG ||
            name->type != TB_RF_UNIT_TOKEN || name->begin != colon->end)
        {
            continue;
        }
        if (name->kind != MRB_TOKEN_IDENTIFIER && name->kind != MRB_TOKEN_CONSTANT)
        {
            continue;
        }
        const tb_rf_unit *arrow = &rewriter->units[index + 2];
        if (arrow->type != TB_RF_UNIT_TOKEN || arrow->kind != MRB_TOKEN_ASSOC ||
            !tb_rf_blank_between(rewriter->text, name->end, arrow->begin))
        {
            continue;
        }
        if (!tb_rf_is_plain_symbol(rewriter->text + name->begin, name->end - name->begin))
        {
            continue;
        }
        tb_array *out = TB_ARRAY_CREATE(NULL, char);
        tb_rf_put_range(out, rewriter->text, name->begin, name->end);
        tb_rf_put_char(out, ':');
        tb_rf_add_edit(rewriter, colon->begin, arrow->end, out);
        tb_array_destroy(out);
    }
}

/* ---------------------------------------------------------------------------
 * Trailing commas: none before the closing bracket of a list.
 * ------------------------------------------------------------------------- */

static void tb_rf_rewrite_trailing_commas(tb_rf_rewriter *rewriter)
{
    for (size_t index = 0; index < rewriter->count; index++)
    {
        const tb_rf_unit *comma = &rewriter->units[index];
        if (comma->type != TB_RF_UNIT_TOKEN || comma->kind != ',')
        {
            continue;
        }
        size_t next = tb_rf_next_code(rewriter, index);
        if (next >= rewriter->count || rewriter->units[next].partner == TB_RF_NONE)
        {
            continue;
        }
        const tb_rf_unit *closer = &rewriter->units[next];
        int opener = rewriter->units[closer->partner].kind;
        bool list = (closer->kind == ']' && (opener == '[' || opener == MRB_TOKEN_LBRACK)) ||
                    (closer->kind == '}' && opener == MRB_TOKEN_LBRACE) ||
                    (closer->kind == ')' && opener == '(');
        size_t before = tb_rf_previous_code(rewriter, closer->partner);
        bool lambda = before != TB_RF_NONE && rewriter->units[before].kind == MRB_TOKEN_LAMBDA;
        if (list && !lambda)
        {
            tb_rf_add_edit_text(rewriter, comma->begin, comma->end, "");
        }
    }
}

/* ---------------------------------------------------------------------------
 * Calls: parentheses around every call's arguments and every def's
 * parameters, none around nothing, and . before a method's name.
 * ------------------------------------------------------------------------- */

/* The first argument of a call written without parentheses whose name is
 * the unit at index, or TB_RF_NONE when it is not one. */
static size_t tb_rf_command_argument(const tb_rf_rewriter *rewriter, size_t index)
{
    const tb_rf_unit *name = &rewriter->units[index];
    if (name->type != TB_RF_UNIT_TOKEN || index + 1 >= rewriter->count)
    {
        return TB_RF_NONE;
    }
    if (name->kind == MRB_TOKEN_IDENTIFIER || name->kind == MRB_TOKEN_FID)
    {
        uint8_t state = rewriter->tokens[name->token].state_after;
        if (state != EXPR_ARG && state != EXPR_CMDARG)
        {
            return TB_RF_NONE;
        }
    }
    else if (name->kind != MRB_TOKEN_SUPER && name->kind != MRB_TOKEN_YIELD)
    {
        return TB_RF_NONE;
    }
    size_t before = tb_rf_previous_code(rewriter, index);
    if (before != TB_RF_NONE)
    {
        int kind = rewriter->units[before].kind;
        if (kind == MRB_TOKEN_DEF || kind == MRB_TOKEN_SYMBEG || kind == MRB_TOKEN_ALIAS ||
            kind == MRB_TOKEN_UNDEF)
        {
            return TB_RF_NONE;
        }
        /* def self.name: its parameters are the def's. */
        size_t receiver = before == TB_RF_NONE ? TB_RF_NONE : tb_rf_previous_code(rewriter, before);
        size_t def = receiver == TB_RF_NONE ? TB_RF_NONE : tb_rf_previous_code(rewriter, receiver);
        if (kind == '.' && def != TB_RF_NONE && rewriter->units[def].kind == MRB_TOKEN_DEF)
        {
            return TB_RF_NONE;
        }
    }
    const tb_rf_unit *argument = &rewriter->units[index + 1];
    if (!tb_rf_is_code(argument) || argument->begin == name->end ||
        !tb_rf_blank_between(rewriter->text, name->end, argument->begin))
    {
        return TB_RF_NONE;
    }
    if (!tb_rf_begins_argument(rewriter->tokens[argument->token].kind))
    {
        return TB_RF_NONE;
    }
    return index + 1;
}

/* name arguments as name(arguments). */
static void tb_rf_rewrite_command(tb_rf_rewriter *rewriter, size_t index)
{
    size_t first = tb_rf_command_argument(rewriter, index);
    if (first == TB_RF_NONE)
    {
        return;
    }
    unsigned stops =
        TB_RF_STOP_STATEMENT | TB_RF_STOP_MODIFIERS | TB_RF_STOP_WORDS | TB_RF_STOP_COMMAND_BLOCK;
    size_t end = tb_rf_segment_end(rewriter, first, stops);
    size_t last = tb_rf_last_code(rewriter, first, end);
    if (last == TB_RF_NONE || last < first)
    {
        return;
    }
    const tb_rf_unit *name = &rewriter->units[index];
    tb_array *out = TB_ARRAY_CREATE(NULL, char);
    tb_rf_put_char(out, '(');
    tb_rf_put_range(out, rewriter->text, rewriter->units[first].begin, rewriter->units[last].end);
    tb_rf_put_char(out, ')');
    tb_rf_add_edit(rewriter, name->end, rewriter->units[last].end, out);
    tb_array_destroy(out);
}

/* def name a, b as def name(a, b), and def name() as def name. */
static void tb_rf_rewrite_def(tb_rf_rewriter *rewriter, size_t index)
{
    size_t name = tb_rf_def_name(rewriter, index);
    if (name + 1 >= rewriter->count)
    {
        return;
    }
    const tb_rf_unit *name_unit = &rewriter->units[name];
    const tb_rf_unit *next = &rewriter->units[name + 1];
    if (tb_rf_frame_opened(next->kind) == TB_RF_FRAME_PAREN && next->partner == name + 2 &&
        next->begin == name_unit->end)
    {
        /* The header must end there: the lexer reads no newline after a
         * def's parentheses, so the next unit is on a line of its own. */
        size_t after = name + 3;
        size_t close_end = rewriter->units[name + 2].end;
        bool ends = after >= rewriter->count || rewriter->units[after].type == TB_RF_UNIT_NEWLINE ||
                    rewriter->units[after].type == TB_RF_UNIT_COMMENT ||
                    rewriter->units[after].kind == ';' ||
                    memchr(rewriter->text + close_end, '\n',
                           rewriter->units[after].begin - close_end) != NULL;
        if (ends)
        {
            tb_rf_add_edit_text(rewriter, next->begin, rewriter->units[name + 2].end, "");
        }
        return;
    }
    if (!tb_rf_is_code(next) || tb_rf_frame_opened(next->kind) == TB_RF_FRAME_PAREN ||
        next->kind == '=' || next->kind == ';' || next->begin == name_unit->end ||
        !tb_rf_blank_between(rewriter->text, name_unit->end, next->begin))
    {
        return;
    }
    size_t end = tb_rf_segment_end(rewriter, name + 1, TB_RF_STOP_STATEMENT);
    size_t last = tb_rf_last_code(rewriter, name + 1, end);
    if (last == TB_RF_NONE)
    {
        return;
    }
    tb_array *out = TB_ARRAY_CREATE(NULL, char);
    tb_rf_put_char(out, '(');
    tb_rf_put_range(out, rewriter->text, next->begin, rewriter->units[last].end);
    tb_rf_put_char(out, ')');
    tb_rf_add_edit(rewriter, name_unit->end, rewriter->units[last].end, out);
    tb_array_destroy(out);
}

/* receiver.name() as receiver.name. */
static void tb_rf_rewrite_empty_arguments(tb_rf_rewriter *rewriter, size_t index)
{
    const tb_rf_unit *name = &rewriter->units[index];
    if (index == 0 || index + 2 >= rewriter->count)
    {
        return;
    }
    int before = rewriter->units[index - 1].kind;
    if (before != '.' && before != MRB_TOKEN_ANDDOT)
    {
        return;
    }
    if (name->kind != MRB_TOKEN_IDENTIFIER && name->kind != MRB_TOKEN_FID &&
        name->kind != MRB_TOKEN_CONSTANT)
    {
        return;
    }
    const tb_rf_unit *open = &rewriter->units[index + 1];
    if (open->kind != '(' || open->begin != name->end || open->partner != index + 2)
    {
        return;
    }
    /* Without its parentheses, what follows on the line would be read as
     * its argument. */
    size_t after = index + 3;
    if (after < rewriter->count && tb_rf_is_code(&rewriter->units[after]) &&
        rewriter->units[after].begin > rewriter->units[index + 2].end &&
        tb_rf_blank_between(rewriter->text, rewriter->units[index + 2].end,
                            rewriter->units[after].begin) &&
        tb_rf_begins_argument(rewriter->tokens[rewriter->units[after].token].kind))
    {
        return;
    }
    tb_rf_add_edit_text(rewriter, open->begin, rewriter->units[index + 2].end, "");
}

/* def name(parameters) = value as def name(parameters), value, end. */
static void tb_rf_rewrite_endless_def(tb_rf_rewriter *rewriter, size_t index)
{
    const tb_rf_unit *def = &rewriter->units[index];
    if (def->partner != TB_RF_NONE)
    {
        return;
    }
    size_t name = tb_rf_def_name(rewriter, index);
    size_t header_end = name;
    size_t equals = tb_rf_next_code(rewriter, name);
    if (equals < rewriter->count &&
        tb_rf_frame_opened(rewriter->units[equals].kind) == TB_RF_FRAME_PAREN &&
        rewriter->units[equals].partner != TB_RF_NONE)
    {
        header_end = rewriter->units[equals].partner;
        equals = tb_rf_next_code(rewriter, header_end);
    }
    if (equals >= rewriter->count || rewriter->units[equals].kind != '=')
    {
        return;
    }
    size_t first = tb_rf_next_code(rewriter, equals);
    if (first >= rewriter->count)
    {
        return;
    }
    unsigned stops = TB_RF_STOP_STATEMENT | TB_RF_STOP_MODIFIERS | TB_RF_STOP_WORDS;
    size_t end = tb_rf_segment_end(rewriter, first, stops);
    size_t last = tb_rf_last_code(rewriter, first, end);
    if (last == TB_RF_NONE || tb_rf_holds_heredoc(rewriter, index, end) ||
        tb_rf_holds_type(rewriter, equals, last, TB_RF_UNIT_COMMENT) ||
        (end < rewriter->count && rewriter->units[end].kind == MRB_TOKEN_MODIFIER_RESCUE))
    {
        return;
    }
    tb_array *out = TB_ARRAY_CREATE(NULL, char);
    tb_rf_put_char(out, '\n');
    tb_rf_put_range(out, rewriter->text, rewriter->units[first].begin, rewriter->units[last].end);
    tb_rf_put(out, "\nend");
    tb_rf_add_edit(rewriter, rewriter->units[header_end].end, rewriter->units[last].end, out);
    tb_array_destroy(out);
}

static void tb_rf_rewrite_endless_defs(tb_rf_rewriter *rewriter)
{
    for (size_t index = 0; index < rewriter->count; index++)
    {
        const tb_rf_unit *unit = &rewriter->units[index];
        if (unit->type == TB_RF_UNIT_TOKEN && unit->kind == MRB_TOKEN_DEF)
        {
            tb_rf_rewrite_endless_def(rewriter, index);
        }
    }
}

static void tb_rf_rewrite_calls(tb_rf_rewriter *rewriter)
{
    for (size_t index = 0; index < rewriter->count; index++)
    {
        const tb_rf_unit *unit = &rewriter->units[index];
        if (unit->type != TB_RF_UNIT_TOKEN)
        {
            continue;
        }
        if (unit->kind == MRB_TOKEN_DEF)
        {
            tb_rf_rewrite_def(rewriter, index);
            continue;
        }
        if (unit->kind == MRB_TOKEN_COLON2 && index + 1 < rewriter->count)
        {
            /* Foo::name and Foo::Name(...) call methods: Foo.name. */
            const tb_rf_unit *next = &rewriter->units[index + 1];
            bool method = next->kind == MRB_TOKEN_IDENTIFIER || next->kind == MRB_TOKEN_FID ||
                          (next->kind == MRB_TOKEN_CONSTANT && index + 2 < rewriter->count &&
                           rewriter->units[index + 2].kind == '(' &&
                           rewriter->units[index + 2].begin == next->end);
            if (method && next->begin == unit->end)
            {
                tb_rf_add_edit_text(rewriter, unit->begin, unit->end, ".");
            }
            continue;
        }
        if (unit->kind == '.' && index + 1 < rewriter->count &&
            rewriter->units[index + 1].kind == '(' && rewriter->units[index + 1].begin == unit->end)
        {
            /* proc.(x) as proc.call(x). */
            tb_rf_add_edit_text(rewriter, unit->end, unit->end, "call");
            continue;
        }
        tb_rf_rewrite_empty_arguments(rewriter, index);
        tb_rf_rewrite_command(rewriter, index);
    }
}

/* ---------------------------------------------------------------------------
 * rescue: the class it rescues, named.
 * ------------------------------------------------------------------------- */

static void tb_rf_rewrite_rescue(tb_rf_rewriter *rewriter)
{
    for (size_t index = 0; index + 1 < rewriter->count; index++)
    {
        const tb_rf_unit *unit = &rewriter->units[index];
        if (unit->type != TB_RF_UNIT_TOKEN || unit->kind != MRB_TOKEN_RESCUE)
        {
            continue;
        }
        const tb_rf_unit *next = &rewriter->units[index + 1];
        bool bare = next->type == TB_RF_UNIT_NEWLINE || next->type == TB_RF_UNIT_COMMENT ||
                    next->kind == MRB_TOKEN_ASSOC || next->kind == MRB_TOKEN_THEN ||
                    next->kind == ';';
        if (bare)
        {
            tb_rf_add_edit_text(rewriter, unit->end, unit->end, " StandardError");
        }
    }
}

/* ---------------------------------------------------------------------------
 * Operators: x += 1 as x = x + 1; not, and, or as !, &&, ||.
 * ------------------------------------------------------------------------- */

static bool tb_rf_is_variable(int kind)
{
    return kind == MRB_TOKEN_IDENTIFIER || kind == MRB_TOKEN_IVAR || kind == MRB_TOKEN_GVAR ||
           kind == MRB_TOKEN_CVAR;
}

/* Whether the code from first to last needs no parentheses as an operand:
 * names, literals, calls with parentheses and indexing, written together. */
static bool tb_rf_is_operand(const tb_rf_rewriter *rewriter, size_t first, size_t last)
{
    size_t depth = rewriter->units[first].depth;
    size_t previous = TB_RF_NONE;
    for (size_t at = first; at <= last; at++)
    {
        const tb_rf_unit *unit = &rewriter->units[at];
        if (unit->depth > depth)
        {
            continue;
        }
        if (!tb_rf_is_code(unit))
        {
            return false;
        }
        if (previous != TB_RF_NONE && unit->begin != rewriter->units[previous].end)
        {
            return false;
        }
        previous = at;
        if (unit->type == TB_RF_UNIT_LITERAL)
        {
            continue;
        }
        switch (unit->kind)
        {
        case MRB_TOKEN_IDENTIFIER:
        case MRB_TOKEN_FID:
        case MRB_TOKEN_CONSTANT:
        case MRB_TOKEN_IVAR:
        case MRB_TOKEN_GVAR:
        case MRB_TOKEN_CVAR:
        case MRB_TOKEN_INTEGER:
        case MRB_TOKEN_FLOAT:
        case MRB_TOKEN_STRING:
        case MRB_TOKEN_NIL:
        case MRB_TOKEN_TRUE:
        case MRB_TOKEN_FALSE:
        case MRB_TOKEN_SELF:
        case '.':
        case MRB_TOKEN_COLON2:
        case '(':
        case ')':
        case '[':
        case ']':
            break;
        default:
            return false;
        }
    }
    return true;
}

/* Whether the code from first to last is one name or literal, which ! takes
 * without parentheses. */
static bool tb_rf_is_single(const tb_rf_rewriter *rewriter, size_t first, size_t last)
{
    if (first != last)
    {
        return false;
    }
    switch (rewriter->units[first].kind)
    {
    case MRB_TOKEN_IDENTIFIER:
    case MRB_TOKEN_FID:
    case MRB_TOKEN_CONSTANT:
    case MRB_TOKEN_IVAR:
    case MRB_TOKEN_GVAR:
    case MRB_TOKEN_CVAR:
    case MRB_TOKEN_NIL:
    case MRB_TOKEN_TRUE:
    case MRB_TOKEN_FALSE:
    case MRB_TOKEN_SELF:
        return rewriter->units[first].type == TB_RF_UNIT_TOKEN;
    default:
        return false;
    }
}

/* Writes the code from first to last negated: !name, or !(code). */
static void tb_rf_put_negated(const tb_rf_rewriter *rewriter, tb_array *out, size_t first,
                              size_t last)
{
    size_t begin = rewriter->units[first].begin;
    size_t end = rewriter->units[last].end;
    bool grouped = tb_rf_frame_opened(rewriter->units[first].kind) == TB_RF_FRAME_PAREN &&
                   rewriter->units[first].partner == last;
    if (grouped || tb_rf_is_single(rewriter, first, last))
    {
        tb_rf_put_char(out, '!');
        tb_rf_put_range(out, rewriter->text, begin, end);
        return;
    }
    tb_rf_put(out, "!(");
    tb_rf_put_range(out, rewriter->text, begin, end);
    tb_rf_put_char(out, ')');
}

static void tb_rf_rewrite_operator_assign(tb_rf_rewriter *rewriter)
{
    for (size_t index = 1; index + 1 < rewriter->count; index++)
    {
        const tb_rf_unit *operator_unit = &rewriter->units[index];
        if (operator_unit->type != TB_RF_UNIT_TOKEN || operator_unit->kind != MRB_TOKEN_OP_ASGN ||
            tb_rf_unit_text_is(rewriter, operator_unit, "||=") ||
            tb_rf_unit_text_is(rewriter, operator_unit, "&&="))
        {
            continue;
        }
        const tb_rf_unit *variable = &rewriter->units[index - 1];
        if (variable->type != TB_RF_UNIT_TOKEN || !tb_rf_is_variable(variable->kind))
        {
            continue;
        }
        size_t before = tb_rf_previous_code(rewriter, index - 1);
        if (before != TB_RF_NONE)
        {
            int kind = rewriter->units[before].kind;
            if (kind == '.' || kind == MRB_TOKEN_ANDDOT || kind == MRB_TOKEN_COLON2 ||
                kind == MRB_TOKEN_COLON3 || kind == ',' || kind == MRB_TOKEN_STAR)
            {
                continue;
            }
        }
        size_t first = tb_rf_next_code(rewriter, index);
        if (first >= rewriter->count || first != index + 1)
        {
            continue;
        }
        unsigned stops = TB_RF_STOP_STATEMENT | TB_RF_STOP_MODIFIERS | TB_RF_STOP_WORDS;
        size_t end = tb_rf_segment_end(rewriter, first, stops);
        size_t last = tb_rf_last_code(rewriter, first, end);
        if (last == TB_RF_NONE)
        {
            continue;
        }
        tb_array *out = TB_ARRAY_CREATE(NULL, char);
        tb_rf_put_range(out, rewriter->text, variable->begin, variable->end);
        tb_rf_put(out, " = ");
        tb_rf_put_range(out, rewriter->text, variable->begin, variable->end);
        tb_rf_put_char(out, ' ');
        tb_rf_put_range(out, rewriter->text, operator_unit->begin, operator_unit->end - 1);
        tb_rf_put_char(out, ' ');
        bool operand = tb_rf_is_operand(rewriter, first, last);
        tb_rf_put(out, operand ? "" : "(");
        tb_rf_put_range(out, rewriter->text, rewriter->units[first].begin,
                        rewriter->units[last].end);
        tb_rf_put(out, operand ? "" : ")");
        tb_rf_add_edit(rewriter, variable->begin, rewriter->units[last].end, out);
        tb_array_destroy(out);
    }
}

static void tb_rf_rewrite_not(tb_rf_rewriter *rewriter)
{
    for (size_t index = 0; index + 1 < rewriter->count; index++)
    {
        const tb_rf_unit *unit = &rewriter->units[index];
        if (unit->type != TB_RF_UNIT_TOKEN || unit->kind != MRB_TOKEN_NOT)
        {
            continue;
        }
        size_t first = index + 1;
        if (!tb_rf_is_code(&rewriter->units[first]))
        {
            continue;
        }
        unsigned stops = TB_RF_STOP_STATEMENT | TB_RF_STOP_MODIFIERS | TB_RF_STOP_WORDS;
        size_t end = tb_rf_segment_end(rewriter, first, stops);
        size_t last = tb_rf_last_code(rewriter, first, end);
        if (last == TB_RF_NONE)
        {
            continue;
        }
        tb_array *out = TB_ARRAY_CREATE(NULL, char);
        tb_rf_put_negated(rewriter, out, first, last);
        tb_rf_add_edit(rewriter, unit->begin, rewriter->units[last].end, out);
        tb_array_destroy(out);
    }
}

/* Whether && or || would bind an operand otherwise than and or or did: it
 * holds an operator of lower precedence than theirs, a keyword's body, or a
 * call without parentheses. */
static bool tb_rf_needs_grouping(const tb_rf_rewriter *rewriter, size_t first, size_t last,
                                 bool and_operator)
{
    size_t depth = rewriter->units[first].depth;
    for (size_t at = first; at <= last; at++)
    {
        const tb_rf_unit *unit = &rewriter->units[at];
        if (unit->depth != depth || unit->type != TB_RF_UNIT_TOKEN)
        {
            continue;
        }
        switch (unit->kind)
        {
        case '=':
        case '?':
        case MRB_TOKEN_OP_ASGN:
        case MRB_TOKEN_NOT:
        case MRB_TOKEN_DOT2:
        case MRB_TOKEN_DOT3:
        case MRB_TOKEN_BDOT2:
        case MRB_TOKEN_BDOT3:
        case MRB_TOKEN_MODIFIER_RESCUE:
        case MRB_TOKEN_RETURN:
        case MRB_TOKEN_BREAK:
        case MRB_TOKEN_NEXT:
        case MRB_TOKEN_REDO:
        case MRB_TOKEN_RETRY:
        case MRB_TOKEN_OTHER:
            return true;
        case MRB_TOKEN_OROP:
            return true;
        case MRB_TOKEN_ANDOP:
            if (and_operator)
            {
                return true;
            }
            break;
        default:
            if (tb_rf_frame_opened(unit->kind) == TB_RF_FRAME_KEYWORD && unit->kind != MRB_TOKEN_DO)
            {
                return true;
            }
            if (tb_rf_command_argument(rewriter, at) != TB_RF_NONE)
            {
                return true;
            }
            break;
        }
    }
    return false;
}

static void tb_rf_put_operand(const tb_rf_rewriter *rewriter, tb_array *out, size_t first,
                              size_t last, bool grouped)
{
    tb_rf_put(out, grouped ? "(" : "");
    tb_rf_put_range(out, rewriter->text, rewriter->units[first].begin, rewriter->units[last].end);
    tb_rf_put(out, grouped ? ")" : "");
}

/* One chain of and and or, from its first operand: a and b or c. */
static void tb_rf_rewrite_chain(tb_rf_rewriter *rewriter, size_t start)
{
    size_t depth = rewriter->units[start].depth;
    size_t end = tb_rf_segment_end(rewriter, start, TB_RF_STOP_STATEMENT | TB_RF_STOP_MODIFIERS);
    tb_array *out = TB_ARRAY_CREATE(NULL, char);
    tb_array *left = TB_ARRAY_CREATE(NULL, char);
    size_t operand = start;
    size_t word = TB_RF_NONE; /* the and or or before the operand */
    bool left_simple = true;  /* the left is one operand, not a chain */
    bool left_is_or = false;
    size_t last = TB_RF_NONE;
    for (size_t at = start; at <= end; at++)
    {
        bool is_word =
            at < end && rewriter->units[at].depth == depth &&
            rewriter->units[at].type == TB_RF_UNIT_TOKEN &&
            (rewriter->units[at].kind == MRB_TOKEN_AND || rewriter->units[at].kind == MRB_TOKEN_OR);
        if (at < end && !is_word)
        {
            continue;
        }
        size_t operand_last = tb_rf_last_code(rewriter, operand, at);
        if (operand_last == TB_RF_NONE || operand_last < operand)
        {
            goto cleanup;
        }
        if (word == TB_RF_NONE)
        {
            tb_rf_put_range(left, rewriter->text, rewriter->units[operand].begin,
                            rewriter->units[operand_last].end);
        }
        else
        {
            const tb_rf_unit *word_unit = &rewriter->units[word];
            bool and_operator = word_unit->kind == MRB_TOKEN_AND;
            tb_array_clear(out);
            bool group_left = left_simple
                                  ? tb_rf_needs_grouping(rewriter, start, last, and_operator)
                                  : (and_operator && left_is_or);
            tb_rf_put(out, group_left ? "(" : "");
            tb_array_append(out, tb_array_data(left), tb_array_length(left));
            tb_rf_put(out, group_left ? ")" : "");
            tb_rf_put_range(out, rewriter->text, rewriter->units[last].end, word_unit->begin);
            tb_rf_put(out, and_operator ? "&&" : "||");
            tb_rf_put_range(out, rewriter->text, word_unit->end, rewriter->units[operand].begin);
            tb_rf_put_operand(rewriter, out, operand, operand_last,
                              tb_rf_needs_grouping(rewriter, operand, operand_last, and_operator));
            tb_array_clear(left);
            tb_array_append(left, tb_array_data(out), tb_array_length(out));
            left_simple = false;
            left_is_or = !and_operator;
        }
        last = operand_last;
        if (at >= end)
        {
            break;
        }
        word = at;
        operand = tb_rf_next_code(rewriter, at);
        if (operand >= end)
        {
            goto cleanup;
        }
    }
    if (!left_simple)
    {
        tb_rf_add_edit(rewriter, rewriter->units[start].begin, rewriter->units[last].end, left);
    }

cleanup:
    tb_array_destroy(left);
    tb_array_destroy(out);
}

static void tb_rf_rewrite_and_or(tb_rf_rewriter *rewriter)
{
    size_t covered = 0;
    for (size_t index = 0; index < rewriter->count; index++)
    {
        const tb_rf_unit *unit = &rewriter->units[index];
        if (unit->type != TB_RF_UNIT_TOKEN ||
            (unit->kind != MRB_TOKEN_AND && unit->kind != MRB_TOKEN_OR) || unit->begin < covered)
        {
            continue;
        }
        size_t start = tb_rf_segment_start(rewriter, index, true);
        if (start == index)
        {
            continue;
        }
        size_t edits = tb_array_length(rewriter->edits);
        tb_rf_rewrite_chain(rewriter, start);
        if (tb_array_length(rewriter->edits) > edits)
        {
            covered = TB_ARRAY_AT(rewriter->edits, tb_rf_edit, edits)->end;
        }
    }
}

/* ---------------------------------------------------------------------------
 * Conditionals: ternaries, modifiers, unless and until written as if and while.
 * ------------------------------------------------------------------------- */

/* Whether a unit, at the depth of what follows it, ends one statement so
 * that another begins after it, as a body begins. */
static bool tb_rf_statement_begins_after(const tb_rf_rewriter *rewriter, size_t start)
{
    size_t before = start;
    while (before > 0 && rewriter->units[before - 1].type == TB_RF_UNIT_COMMENT)
    {
        before--;
    }
    if (before == 0)
    {
        return true;
    }
    const tb_rf_unit *unit = &rewriter->units[before - 1];
    if (unit->type == TB_RF_UNIT_NEWLINE || unit->parameters)
    {
        return true;
    }
    switch (unit->kind)
    {
    case ';':
    case MRB_TOKEN_THEN:
    case MRB_TOKEN_ELSE:
    case MRB_TOKEN_ENSURE:
    case MRB_TOKEN_BEGIN:
    case MRB_TOKEN_DO:
    case MRB_TOKEN_DO_BLOCK:
    case MRB_TOKEN_DO_LAMBDA:
    case '{':
    case MRB_TOKEN_LBRACE_ARG:
    case MRB_TOKEN_LAMBEG:
        return true;
    default:
        return false;
    }
}

/* The : of the ternary whose ? is at index, at its depth, or TB_RF_NONE. */
static size_t tb_rf_ternary_colon(const tb_rf_rewriter *rewriter, size_t question, size_t end)
{
    size_t depth = rewriter->units[question].depth;
    size_t open = 1;
    for (size_t at = question + 1; at < end; at++)
    {
        const tb_rf_unit *unit = &rewriter->units[at];
        if (unit->depth != depth || unit->type != TB_RF_UNIT_TOKEN)
        {
            continue;
        }
        if (unit->kind == '?')
        {
            open++;
        }
        else if (unit->kind == ':')
        {
            open--;
            if (open == 0)
            {
                return at;
            }
        }
    }
    return TB_RF_NONE;
}

/* The first ? at depth from first up to end, or TB_RF_NONE. */
static size_t tb_rf_find_question(const tb_rf_rewriter *rewriter, size_t first, size_t end,
                                  size_t depth)
{
    for (size_t at = first; at < end; at++)
    {
        const tb_rf_unit *unit = &rewriter->units[at];
        if (unit->depth == depth && unit->type == TB_RF_UNIT_TOKEN && unit->kind == '?')
        {
            return at;
        }
    }
    return TB_RF_NONE;
}

/* Whether a condition from first up to end holds what a ternary's
 * condition cannot be read apart from: an assignment, a word operator. */
static bool tb_rf_condition_is_plain(const tb_rf_rewriter *rewriter, size_t first, size_t end,
                                     size_t depth)
{
    static const int ruled_out[] = {
        '=',           MRB_TOKEN_OP_ASGN,         MRB_TOKEN_AND,  MRB_TOKEN_OR,
        MRB_TOKEN_NOT, MRB_TOKEN_MODIFIER_RESCUE, MRB_TOKEN_OTHER};
    for (size_t index = 0; index < sizeof(ruled_out) / sizeof(ruled_out[0]); index++)
    {
        if (tb_rf_holds_kind(rewriter, first, end, depth, ruled_out[index]))
        {
            return false;
        }
    }
    return first < end;
}

static void tb_rf_put_units(const tb_rf_rewriter *rewriter, tb_array *out, size_t first, size_t end)
{
    size_t last = tb_rf_last_code(rewriter, first, end);
    size_t begin_code = first;
    while (begin_code < end && !tb_rf_is_code(&rewriter->units[begin_code]))
    {
        begin_code++;
    }
    if (last == TB_RF_NONE || begin_code >= end)
    {
        return;
    }
    tb_rf_put_range(out, rewriter->text, rewriter->units[begin_code].begin,
                    rewriter->units[last].end);
}

/* x = c ? a : b, return c ? a : b and c ? a : b, as statements, written as
 * an if, its branches each assigning or returning. */
static void tb_rf_rewrite_ternary(tb_rf_rewriter *rewriter, size_t question)
{
    size_t depth = rewriter->units[question].depth;
    size_t start = tb_rf_segment_start(rewriter, question, false);
    if (!tb_rf_statement_begins_after(rewriter, start))
    {
        return;
    }
    size_t end = tb_rf_segment_end(rewriter, start, TB_RF_STOP_STATEMENT);
    size_t last = tb_rf_last_code(rewriter, start, end);
    if (last == TB_RF_NONE || tb_rf_holds_heredoc(rewriter, start, end) ||
        tb_rf_holds_type(rewriter, start, last, TB_RF_UNIT_COMMENT))
    {
        return;
    }
    for (size_t at = start; at < end; at++)
    {
        const tb_rf_unit *unit = &rewriter->units[at];
        if (unit->depth == depth && unit->type == TB_RF_UNIT_TOKEN &&
            (tb_rf_is_modifier(unit->kind) || unit->kind == MRB_TOKEN_AND ||
             unit->kind == MRB_TOKEN_OR))
        {
            return;
        }
    }
    /* What each branch does with its value. */
    size_t condition = start;
    size_t prefix_end = start;
    const tb_rf_unit *first = &rewriter->units[start];
    size_t after_first = tb_rf_next_code(rewriter, start);
    if (first->type == TB_RF_UNIT_TOKEN && tb_rf_is_variable(first->kind) && after_first < end &&
        rewriter->units[after_first].kind == '=')
    {
        condition = tb_rf_next_code(rewriter, after_first);
        prefix_end = after_first + 1;
    }
    else if (first->kind == MRB_TOKEN_RETURN)
    {
        condition = after_first;
        prefix_end = start + 1;
    }
    if (condition >= question)
    {
        return;
    }
    tb_array *prefix = TB_ARRAY_CREATE(NULL, char);
    if (prefix_end > start)
    {
        tb_rf_put_range(prefix, rewriter->text, first->begin, rewriter->units[prefix_end - 1].end);
        tb_rf_put_char(prefix, ' ');
    }
    tb_array *out = TB_ARRAY_CREATE(NULL, char);
    const char *keyword = "if ";
    while (true)
    {
        size_t colon = tb_rf_ternary_colon(rewriter, question, end);
        if (colon == TB_RF_NONE ||
            !tb_rf_condition_is_plain(rewriter, condition, question, depth) ||
            tb_rf_next_code(rewriter, colon) >= end)
        {
            break;
        }
        tb_rf_put(out, keyword);
        tb_rf_put_units(rewriter, out, condition, question);
        tb_rf_put_char(out, '\n');
        tb_array_append(out, tb_array_data(prefix), tb_array_length(prefix));
        tb_rf_put_units(rewriter, out, question + 1, colon);
        tb_rf_put_char(out, '\n');
        /* c ? a : d ? b : e: the else is another ternary, an elsif. */
        size_t next_condition = tb_rf_next_code(rewriter, colon);
        size_t next_question = tb_rf_find_question(rewriter, next_condition, end, depth);
        if (next_question != TB_RF_NONE &&
            tb_rf_ternary_colon(rewriter, next_question, end) != TB_RF_NONE)
        {
            keyword = "elsif ";
            condition = next_condition;
            question = next_question;
            continue;
        }
        tb_rf_put(out, "else\n");
        tb_array_append(out, tb_array_data(prefix), tb_array_length(prefix));
        tb_rf_put_units(rewriter, out, next_condition, end);
        tb_rf_put(out, "\nend");
        tb_rf_add_edit(rewriter, first->begin, rewriter->units[last].end, out);
        break;
    }
    tb_array_destroy(out);
    tb_array_destroy(prefix);
}

static void tb_rf_rewrite_ternaries(tb_rf_rewriter *rewriter)
{
    for (size_t index = 0; index < rewriter->count; index++)
    {
        const tb_rf_unit *unit = &rewriter->units[index];
        if (unit->type == TB_RF_UNIT_TOKEN && unit->kind == '?')
        {
            tb_rf_rewrite_ternary(rewriter, index);
        }
    }
}

static const char *tb_rf_modifier_keyword(int kind)
{
    switch (kind)
    {
    case MRB_TOKEN_MODIFIER_IF:
        return "if ";
    case MRB_TOKEN_MODIFIER_UNLESS:
        return "unless ";
    case MRB_TOKEN_MODIFIER_WHILE:
        return "while ";
    case MRB_TOKEN_MODIFIER_UNTIL:
        return "until ";
    default:
        return NULL;
    }
}

/* body if condition as if condition, body, end: the last modifier of a
 * statement, which holds the others. */
static void tb_rf_rewrite_modifier(tb_rf_rewriter *rewriter, size_t modifier)
{
    const tb_rf_unit *unit = &rewriter->units[modifier];
    const char *keyword = tb_rf_modifier_keyword(unit->kind);
    if (keyword == NULL)
    {
        return;
    }
    size_t depth = unit->depth;
    size_t start = tb_rf_segment_start(rewriter, modifier, false);
    size_t end = tb_rf_segment_end(rewriter, start, TB_RF_STOP_STATEMENT);
    for (size_t at = modifier + 1; at < end; at++)
    {
        const tb_rf_unit *later = &rewriter->units[at];
        if (later->depth == depth && later->type == TB_RF_UNIT_TOKEN &&
            tb_rf_is_modifier(later->kind))
        {
            return;
        }
    }
    if (tb_rf_holds_kind(rewriter, start, modifier, depth, MRB_TOKEN_MODIFIER_RESCUE) ||
        tb_rf_holds_heredoc(rewriter, start, end))
    {
        return;
    }
    size_t body_last = tb_rf_last_code(rewriter, start, modifier);
    size_t condition = tb_rf_next_code(rewriter, modifier);
    size_t last = tb_rf_last_code(rewriter, modifier, end);
    if (body_last == TB_RF_NONE || start >= modifier || condition >= end || last == TB_RF_NONE ||
        last < condition)
    {
        return;
    }
    /* begin ... end while c runs its body first in Ruby: it stays as it is. */
    const tb_rf_unit *first = &rewriter->units[start];
    if (first->kind == MRB_TOKEN_BEGIN && first->partner == body_last)
    {
        return;
    }
    tb_array *out = TB_ARRAY_CREATE(NULL, char);
    tb_rf_put(out, keyword);
    tb_rf_put_range(out, rewriter->text, rewriter->units[condition].begin,
                    rewriter->units[last].end);
    tb_rf_put_char(out, '\n');
    tb_rf_put_range(out, rewriter->text, first->begin, rewriter->units[body_last].end);
    tb_rf_put(out, "\nend");
    tb_rf_add_edit(rewriter, first->begin, rewriter->units[last].end, out);
    tb_array_destroy(out);
}

static void tb_rf_rewrite_modifiers(tb_rf_rewriter *rewriter)
{
    for (size_t index = 0; index < rewriter->count; index++)
    {
        const tb_rf_unit *unit = &rewriter->units[index];
        if (unit->type == TB_RF_UNIT_TOKEN && tb_rf_is_modifier(unit->kind))
        {
            tb_rf_rewrite_modifier(rewriter, index);
        }
    }
}

static bool tb_rf_takes_condition(int kind)
{
    return kind == MRB_TOKEN_IF || kind == MRB_TOKEN_UNLESS || kind == MRB_TOKEN_WHILE ||
           kind == MRB_TOKEN_UNTIL || kind == MRB_TOKEN_ELSIF;
}

/* if (c) as if c: a condition is not written in parentheses, unless it is
 * an assignment. */
static void tb_rf_rewrite_condition_parentheses(tb_rf_rewriter *rewriter)
{
    for (size_t index = 0; index + 1 < rewriter->count; index++)
    {
        const tb_rf_unit *keyword = &rewriter->units[index];
        if (keyword->type != TB_RF_UNIT_TOKEN || !tb_rf_takes_condition(keyword->kind))
        {
            continue;
        }
        size_t open = index + 1;
        const tb_rf_unit *open_unit = &rewriter->units[open];
        if (open_unit->kind != MRB_TOKEN_LPAREN && open_unit->kind != '(')
        {
            continue;
        }
        size_t close = open_unit->partner;
        if (close == TB_RF_NONE)
        {
            continue;
        }
        size_t end = tb_rf_segment_end(rewriter, open, TB_RF_STOP_STATEMENT);
        if (tb_rf_last_code(rewriter, open, end) != close)
        {
            continue;
        }
        size_t inside = open_unit->depth + 1;
        bool kept = tb_rf_holds_kind(rewriter, open + 1, close, inside, '=') ||
                    tb_rf_holds_kind(rewriter, open + 1, close, inside, MRB_TOKEN_OP_ASGN) ||
                    tb_rf_holds_kind(rewriter, open + 1, close, inside, ';');
        for (size_t at = open + 1; at < close && !kept; at++)
        {
            kept = rewriter->units[at].depth == inside &&
                   rewriter->units[at].type == TB_RF_UNIT_NEWLINE;
        }
        if (kept || tb_rf_next_code(rewriter, open) >= close)
        {
            continue;
        }
        tb_array *out = TB_ARRAY_CREATE(NULL, char);
        if (open_unit->begin == keyword->end)
        {
            tb_rf_put_char(out, ' ');
        }
        tb_rf_put_range(out, rewriter->text, open_unit->end, rewriter->units[close].begin);
        tb_rf_add_edit(rewriter, open_unit->begin, rewriter->units[close].end, out);
        tb_array_destroy(out);
    }
}

/* unless c as if !c, and until c as while !c; unless !c as if c. */
static void tb_rf_rewrite_unless(tb_rf_rewriter *rewriter)
{
    for (size_t index = 0; index + 1 < rewriter->count; index++)
    {
        const tb_rf_unit *keyword = &rewriter->units[index];
        if (keyword->type != TB_RF_UNIT_TOKEN ||
            (keyword->kind != MRB_TOKEN_UNLESS && keyword->kind != MRB_TOKEN_UNTIL))
        {
            continue;
        }
        size_t first = index + 1;
        if (!tb_rf_is_code(&rewriter->units[first]))
        {
            continue;
        }
        size_t end = tb_rf_segment_end(rewriter, first, TB_RF_STOP_STATEMENT);
        size_t last = tb_rf_last_code(rewriter, first, end);
        if (last == TB_RF_NONE)
        {
            continue;
        }
        tb_array *out = TB_ARRAY_CREATE(NULL, char);
        tb_rf_put(out, keyword->kind == MRB_TOKEN_UNLESS ? "if " : "while ");
        const tb_rf_unit *first_unit = &rewriter->units[first];
        bool negated = first_unit->kind == '!' && first + 1 <= last &&
                       (tb_rf_is_single(rewriter, first + 1, last) ||
                        rewriter->units[first + 1].partner == last);
        if (negated)
        {
            tb_rf_put_range(out, rewriter->text, rewriter->units[first + 1].begin,
                            rewriter->units[last].end);
        }
        else
        {
            tb_rf_put_negated(rewriter, out, first, last);
        }
        tb_rf_add_edit(rewriter, keyword->begin, rewriter->units[last].end, out);
        tb_array_destroy(out);
    }
}

/* ---------------------------------------------------------------------------
 * The rewrites.
 * ------------------------------------------------------------------------- */

typedef void tb_rf_rewrite_function(tb_rf_rewriter *rewriter);

static tb_rf_rewrite_function *const tb_rf_rewrites[TB_RF_REWRITE_COUNT] = {
    TB_ENTRY(TB_RF_REWRITE_STRINGS, tb_rf_rewrite_strings),
    TB_ENTRY(TB_RF_REWRITE_WORDS, tb_rf_rewrite_words),
    TB_ENTRY(TB_RF_REWRITE_NUMBERS, tb_rf_rewrite_numbers),
    TB_ENTRY(TB_RF_REWRITE_HASH_LABELS, tb_rf_rewrite_hash_labels),
    TB_ENTRY(TB_RF_REWRITE_TRAILING_COMMAS, tb_rf_rewrite_trailing_commas),
    TB_ENTRY(TB_RF_REWRITE_ENDLESS_DEFS, tb_rf_rewrite_endless_defs),
    TB_ENTRY(TB_RF_REWRITE_CALLS, tb_rf_rewrite_calls),
    TB_ENTRY(TB_RF_REWRITE_RESCUE, tb_rf_rewrite_rescue),
    TB_ENTRY(TB_RF_REWRITE_OPERATOR_ASSIGN, tb_rf_rewrite_operator_assign),
    TB_ENTRY(TB_RF_REWRITE_NOT, tb_rf_rewrite_not),
    TB_ENTRY(TB_RF_REWRITE_AND_OR, tb_rf_rewrite_and_or),
    TB_ENTRY(TB_RF_REWRITE_TERNARY, tb_rf_rewrite_ternaries),
    TB_ENTRY(TB_RF_REWRITE_MODIFIERS, tb_rf_rewrite_modifiers),
    TB_ENTRY(TB_RF_REWRITE_CONDITION_PARENTHESES, tb_rf_rewrite_condition_parentheses),
    TB_ENTRY(TB_RF_REWRITE_UNLESS, tb_rf_rewrite_unless),
};

void tb_rf_find_edits(const tb_rf_source *source, tb_rf_rewrite rewrite, tb_array *edits)
{
    TB_ASSERT(rewrite < TB_RF_REWRITE_COUNT);
    tb_rf_rewriter rewriter = {0};
    rewriter.text = source->text;
    rewriter.tokens = TB_ARRAY_DATA(source->tokens, tb_rf_token);
    rewriter.token_count = tb_array_length(source->tokens);
    rewriter.edits = edits;
    tb_array *units = TB_ARRAY_CREATE(NULL, tb_rf_unit);
    tb_rf_build_units(&rewriter, units);
    rewriter.units = TB_ARRAY_DATA(units, tb_rf_unit);
    rewriter.count = tb_array_length(units);
    tb_rf_match(&rewriter);
    tb_rf_mark_parameters(&rewriter);
    tb_rf_rewrites[rewrite](&rewriter);
    tb_array_destroy(units);
}
