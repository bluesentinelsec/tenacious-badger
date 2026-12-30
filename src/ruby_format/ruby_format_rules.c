/* The Ruby formatter's style rules (docs/ruby-format.md): what AGENTS.md's
 * "Ruby style" rules out and a layout cannot fix, found in the tokens of a
 * formatted source, each by the name docs/ruby-format.md gives it. */
#include "ruby_format_internal.h"

#include "badger/array.h"
#include "badger/fmt.h"
#include "badger/memory.h"
#include "badger/str.h"

#include <mruby.h>
#include <mruby/compile.h>

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

typedef struct tb_rf_rules
{
    const tb_rf_source *source;
    const tb_rf_token *tokens;
    size_t count;
    const char *file;
    tb_array *diagnostics;
    tb_array *messages;
} tb_rf_rules;

static void tb_rf_report(tb_rf_rules *rules, size_t offset, const char *rule, const char *message)
{
    tb_ruby_format_diagnostic diagnostic = {0};
    diagnostic.file = rules->file;
    diagnostic.line = tb_rf_line_of(rules->source, offset);
    diagnostic.column = tb_rf_column_of(rules->source, offset);
    diagnostic.rule = rule;
    char *owned = tb_str_dup(NULL, message);
    tb_array_push(rules->messages, &owned);
    diagnostic.message = owned;
    tb_array_push(rules->diagnostics, &diagnostic);
}

static bool tb_rf_text_is(const tb_rf_rules *rules, const tb_rf_token *token, const char *text)
{
    size_t length = tb_str_length(text);
    return token->end - token->begin == length &&
           memcmp(rules->source->text + token->begin, text, length) == 0;
}

static bool tb_rf_text_starts(const tb_rf_rules *rules, const tb_rf_token *token, char character)
{
    return token->end > token->begin && rules->source->text[token->begin] == character;
}

static bool tb_rf_is_code(int kind)
{
    return kind != '\n' && kind != MRB_TOKEN_COMMENT && kind != MRB_TOKEN_EMBEDDED_DOCUMENT &&
           kind != MRB_TOKEN_DATA;
}

/* The next token of code after index, or count. */
static size_t tb_rf_next_code(const tb_rf_rules *rules, size_t index)
{
    size_t next = index + 1;
    while (next < rules->count && !tb_rf_is_code(rules->tokens[next].kind))
    {
        next++;
    }
    return next;
}

/* The next token after index if it is on the same line, or count. */
static size_t tb_rf_next_on_line(const tb_rf_rules *rules, size_t index)
{
    size_t next = index + 1;
    if (next >= rules->count || rules->tokens[next].kind == '\n')
    {
        return rules->count;
    }
    if (tb_rf_line_of(rules->source, rules->tokens[next].begin) !=
        tb_rf_line_of(rules->source, rules->tokens[index].end))
    {
        return rules->count;
    }
    return next;
}

/* ---------------------------------------------------------------------------
 * Rules of one token.
 * ------------------------------------------------------------------------- */

static const char *const tb_rf_metaprogramming[] = {
    "send",
    "public_send",
    "__send__",
    "method_missing",
    "respond_to_missing?",
    "define_method",
    "instance_variable_get",
    "instance_variable_set",
    "instance_eval",
    "instance_exec",
    "class_eval",
    "class_exec",
    "module_eval",
    "module_exec",
    "eval",
    "binding",
    "refine",
    "using",
};

static void tb_rf_check_keyword(tb_rf_rules *rules, const tb_rf_token *token)
{
    switch (token->kind)
    {
    case MRB_TOKEN_UNLESS:
        tb_rf_report(rules, token->begin, "unless",
                     "no unless: write if with the condition the other way");
        break;
    case MRB_TOKEN_UNTIL:
        tb_rf_report(rules, token->begin, "until",
                     "no until: write while with the condition the other way");
        break;
    case MRB_TOKEN_MODIFIER_UNLESS:
        tb_rf_report(rules, token->begin, "unless",
                     "no unless: write if with the condition the other way");
        tb_rf_report(rules, token->begin, "modifier",
                     "no unless modifier: write the if on its own line");
        break;
    case MRB_TOKEN_MODIFIER_UNTIL:
        tb_rf_report(rules, token->begin, "until",
                     "no until: write while with the condition the other way");
        tb_rf_report(rules, token->begin, "modifier",
                     "no until modifier: write the while on its own line");
        break;
    case MRB_TOKEN_MODIFIER_IF:
        tb_rf_report(rules, token->begin, "modifier",
                     "no if modifier: write the if on its own line");
        break;
    case MRB_TOKEN_MODIFIER_WHILE:
        tb_rf_report(rules, token->begin, "modifier",
                     "no while modifier: write the while on its own line");
        break;
    case MRB_TOKEN_MODIFIER_RESCUE:
        tb_rf_report(rules, token->begin, "modifier",
                     "no rescue modifier: write begin, rescue SpecificError => error and end");
        break;
    case MRB_TOKEN_AND:
    case MRB_TOKEN_OR:
    case MRB_TOKEN_NOT:
        tb_rf_report(rules, token->begin, "word-operator",
                     "use &&, || and ! in place of and, or and not");
        break;
    default:
        break;
    }
}

static void tb_rf_check_operator(tb_rf_rules *rules, size_t index)
{
    const tb_rf_token *token = &rules->tokens[index];
    switch (token->kind)
    {
    case '?':
        tb_rf_report(rules, token->begin, "ternary",
                     "no ternary operator: write if, elsif and else");
        break;
    case MRB_TOKEN_ANDDOT:
        tb_rf_report(rules, token->begin, "safe-navigation", "no &.: compare with nil");
        break;
    case MRB_TOKEN_LAMBDA:
        tb_rf_report(rules, token->begin, "stabby-lambda", "no ->: write lambda do |name| ... end");
        break;
    case MRB_TOKEN_NUMPARAM:
        tb_rf_report(rules, token->begin, "numbered-parameter",
                     "name a block's parameter: do |name|, not _1 or it");
        break;
    case MRB_TOKEN_OP_ASGN:
        if (tb_rf_text_is(rules, token, "||=") || tb_rf_text_is(rules, token, "&&="))
        {
            tb_rf_report(rules, token->begin, "or-assign", "no ||= or &&=: write the if");
        }
        break;
    case '{':
    case MRB_TOKEN_LBRACE_ARG:
    case MRB_TOKEN_LAMBEG:
        tb_rf_report(rules, token->begin, "brace-block", "no { } block: write do |name| ... end");
        break;
    case ';':
        tb_rf_report(rules, token->begin, "semicolon", "one statement a line");
        break;
    case MRB_TOKEN_AMPER: {
        size_t next = index + 1;
        bool symbol = next < rules->count && rules->tokens[next].kind == MRB_TOKEN_SYMBEG;
        bool method = next < rules->count && tb_rf_text_is(rules, &rules->tokens[next], "method");
        if (symbol || method)
        {
            tb_rf_report(rules, token->begin, "symbol-block",
                         "no &:symbol or &method(...): write a block");
        }
        break;
    }
    case MRB_TOKEN_WORDS_BEG:
    case MRB_TOKEN_SYMBOLS_BEG:
    case MRB_TOKEN_STRING_BEG:
    case MRB_TOKEN_XSTRING_BEG:
    case MRB_TOKEN_REGEXP_BEG:
    case MRB_TOKEN_SYMBEG:
        if (tb_rf_text_starts(rules, token, '%'))
        {
            tb_rf_report(rules, token->begin, "percent-literal",
                         "no percent literals: write the Array or the String");
        }
        break;
    default:
        break;
    }
}

static void tb_rf_check_name(tb_rf_rules *rules, size_t index)
{
    const tb_rf_token *token = &rules->tokens[index];
    if (token->kind != MRB_TOKEN_IDENTIFIER && token->kind != MRB_TOKEN_FID)
    {
        return;
    }
    bool symbol = index > 0 && rules->tokens[index - 1].kind == MRB_TOKEN_SYMBEG;
    bool label = index + 1 < rules->count && rules->tokens[index + 1].kind == MRB_TOKEN_LABEL_TAG;
    if (symbol || label)
    {
        return;
    }
    size_t count = sizeof(tb_rf_metaprogramming) / sizeof(tb_rf_metaprogramming[0]);
    for (size_t word = 0; word < count; word++)
    {
        if (tb_rf_text_is(rules, token, tb_rf_metaprogramming[word]))
        {
            char *message =
                tb_fmt_string(NULL, "no %s: write what it would do", tb_rf_metaprogramming[word]);
            tb_rf_report(rules, token->begin, "metaprogramming", message);
            tb_str_free(NULL, message);
            return;
        }
    }
    bool after_dot = index > 0 && (rules->tokens[index - 1].kind == '.' ||
                                   rules->tokens[index - 1].kind == MRB_TOKEN_ANDDOT);
    if (!after_dot && tb_rf_text_is(rules, token, "it") && token->state_after != EXPR_END)
    {
        tb_rf_report(rules, token->begin, "numbered-parameter",
                     "name a block's parameter: do |name|, not _1 or it");
    }
}

/* Whether a token begins an argument of a call written without parentheses. */
bool tb_rf_begins_argument(int kind)
{
    switch (kind)
    {
    case MRB_TOKEN_IDENTIFIER:
    case MRB_TOKEN_FID:
    case MRB_TOKEN_CONSTANT:
    case MRB_TOKEN_IVAR:
    case MRB_TOKEN_GVAR:
    case MRB_TOKEN_CVAR:
    case MRB_TOKEN_INTEGER:
    case MRB_TOKEN_FLOAT:
    case MRB_TOKEN_CHAR:
    case MRB_TOKEN_STRING:
    case MRB_TOKEN_STRING_BEG:
    case MRB_TOKEN_XSTRING_BEG:
    case MRB_TOKEN_REGEXP_BEG:
    case MRB_TOKEN_WORDS_BEG:
    case MRB_TOKEN_SYMBOLS_BEG:
    case MRB_TOKEN_SYMBEG:
    case MRB_TOKEN_HEREDOC_BEG:
    case MRB_TOKEN_LBRACK:
    case MRB_TOKEN_LPAREN_ARG:
    case MRB_TOKEN_UMINUS:
    case MRB_TOKEN_UMINUS_NUM:
    case MRB_TOKEN_STAR:
    case MRB_TOKEN_DSTAR:
    case MRB_TOKEN_AMPER:
    case MRB_TOKEN_LAMBDA:
    case MRB_TOKEN_NIL:
    case MRB_TOKEN_TRUE:
    case MRB_TOKEN_FALSE:
    case MRB_TOKEN_SELF:
    case MRB_TOKEN_COLON3:
    case MRB_TOKEN_NUMPARAM:
    case '!':
        return true;
    default:
        return false;
    }
}

static void tb_rf_check_call(tb_rf_rules *rules, size_t index)
{
    const tb_rf_token *token = &rules->tokens[index];
    if (token->kind != MRB_TOKEN_IDENTIFIER && token->kind != MRB_TOKEN_FID)
    {
        return;
    }
    if (token->state_after != EXPR_ARG && token->state_after != EXPR_CMDARG)
    {
        return;
    }
    if (index > 0)
    {
        int before = rules->tokens[index - 1].kind;
        if (before == MRB_TOKEN_DEF || before == MRB_TOKEN_SYMBEG || before == MRB_TOKEN_ALIAS ||
            before == MRB_TOKEN_UNDEF)
        {
            return;
        }
        /* def self.name: the def rule's to report. */
        if (before == '.' && index > 2 && rules->tokens[index - 3].kind == MRB_TOKEN_DEF)
        {
            return;
        }
    }
    size_t next = tb_rf_next_on_line(rules, index);
    if (next < rules->count && tb_rf_begins_argument(rules->tokens[next].kind))
    {
        size_t length = token->end - token->begin;
        char *message = tb_fmt_string(NULL, "parentheses around the arguments of %.*s", (int)length,
                                      rules->source->text + token->begin);
        tb_rf_report(rules, token->begin, "call-parentheses", message);
        tb_str_free(NULL, message);
    }
}

/* def name a, b: parameters without parentheses; def name = value: no end. */
static void tb_rf_check_def(tb_rf_rules *rules, size_t index)
{
    size_t name = tb_rf_next_code(rules, index);
    if (name >= rules->count)
    {
        return;
    }
    size_t after = tb_rf_next_code(rules, name);
    bool qualified = after < rules->count && (rules->tokens[after].kind == '.' ||
                                              rules->tokens[after].kind == MRB_TOKEN_COLON2);
    if (qualified)
    {
        name = tb_rf_next_code(rules, after);
    }
    size_t next = tb_rf_next_on_line(rules, name);
    if (next >= rules->count)
    {
        return;
    }
    const tb_rf_token *following = &rules->tokens[next];
    if (following->kind == '=')
    {
        tb_rf_report(rules, rules->tokens[index].begin, "endless-def",
                     "no endless def: write def ... end");
        return;
    }
    if (following->kind == '(')
    {
        size_t depth = 0;
        size_t at = next;
        for (; at < rules->count; at++)
        {
            int kind = rules->tokens[at].kind;
            if (kind == '(' || kind == MRB_TOKEN_LPAREN || kind == MRB_TOKEN_LPAREN_ARG)
            {
                depth++;
            }
            else if (kind == ')')
            {
                depth--;
                if (depth == 0)
                {
                    break;
                }
            }
        }
        size_t closing_next = at < rules->count ? tb_rf_next_on_line(rules, at) : rules->count;
        if (closing_next < rules->count && rules->tokens[closing_next].kind == '=')
        {
            tb_rf_report(rules, rules->tokens[index].begin, "endless-def",
                         "no endless def: write def ... end");
        }
        return;
    }
    if (following->kind == ';' || following->kind == MRB_TOKEN_COMMENT)
    {
        return;
    }
    tb_rf_report(rules, rules->tokens[index].begin, "def-parentheses",
                 "parentheses around a def's parameters");
}

/* rescue SpecificError => error, and nothing else. */
static void tb_rf_check_rescue(tb_rf_rules *rules, size_t index)
{
    size_t at = tb_rf_next_on_line(rules, index);
    bool named = false;
    while (at < rules->count && rules->tokens[at].kind == MRB_TOKEN_CONSTANT)
    {
        named = true;
        at = tb_rf_next_on_line(rules, at);
        if (at < rules->count && rules->tokens[at].kind == MRB_TOKEN_COLON2)
        {
            at = tb_rf_next_on_line(rules, at);
            continue;
        }
        if (at < rules->count && rules->tokens[at].kind == ',')
        {
            at = tb_rf_next_on_line(rules, at);
            continue;
        }
        break;
    }
    bool kept = false;
    if (named && at < rules->count && rules->tokens[at].kind == MRB_TOKEN_ASSOC)
    {
        size_t variable = tb_rf_next_on_line(rules, at);
        if (variable < rules->count && rules->tokens[variable].kind == MRB_TOKEN_IDENTIFIER)
        {
            size_t rest = tb_rf_next_on_line(rules, variable);
            kept = rest >= rules->count || rules->tokens[rest].kind == MRB_TOKEN_COMMENT ||
                   rules->tokens[rest].kind == MRB_TOKEN_THEN;
        }
    }
    if (!kept)
    {
        tb_rf_report(rules, rules->tokens[index].begin, "rescue",
                     "rescue a named class into a name: rescue Error => error");
    }
}

/* ---------------------------------------------------------------------------
 * Rules of strings: double quotes, and plain names in interpolation.
 * ------------------------------------------------------------------------- */

/* Checks one interpolation, from the token after its #{ to its }; returns
 * the index of the }. */
static size_t tb_rf_check_interpolation(tb_rf_rules *rules, size_t first)
{
    size_t depth = 0;
    size_t at = first;
    for (; at < rules->count; at++)
    {
        int kind = rules->tokens[at].kind;
        if (kind == '{' || kind == MRB_TOKEN_LBRACE || kind == MRB_TOKEN_LBRACE_ARG ||
            kind == MRB_TOKEN_LAMBEG)
        {
            depth++;
        }
        else if (kind == '}')
        {
            if (depth == 0)
            {
                break;
            }
            depth--;
        }
    }
    bool plain = at == first + 1 && (rules->tokens[first].kind == MRB_TOKEN_IVAR ||
                                     (rules->tokens[first].kind == MRB_TOKEN_IDENTIFIER &&
                                      !tb_rf_text_starts(rules, &rules->tokens[first], '_')));
    if (!plain)
    {
        tb_rf_report(rules, rules->tokens[first - 1].end - 2, "interpolation",
                     "interpolate only a plain name");
    }
    return at;
}

/* ---------------------------------------------------------------------------
 * Rules of statements: one assignment a statement.
 * ------------------------------------------------------------------------- */

static bool tb_rf_opens(int kind)
{
    switch (kind)
    {
    case '(':
    case '[':
    case '{':
    case MRB_TOKEN_LPAREN:
    case MRB_TOKEN_LPAREN_ARG:
    case MRB_TOKEN_LBRACK:
    case MRB_TOKEN_LBRACE:
    case MRB_TOKEN_LBRACE_ARG:
    case MRB_TOKEN_LAMBEG:
        return true;
    default:
        return false;
    }
}

static void tb_rf_check_assignments(tb_rf_rules *rules)
{
    size_t depth = 0;
    size_t statement_depth = 0;
    bool comma = false;
    bool reported = false;
    bool in_parameters = false;
    bool after_block_opener = false;
    for (size_t index = 0; index < rules->count; index++)
    {
        const tb_rf_token *token = &rules->tokens[index];
        int kind = token->kind;
        if (kind == '|' && (after_block_opener || in_parameters))
        {
            in_parameters = !in_parameters;
            after_block_opener = false;
            continue;
        }
        after_block_opener = kind == MRB_TOKEN_DO || kind == MRB_TOKEN_DO_BLOCK || kind == '{' ||
                             kind == MRB_TOKEN_LBRACE_ARG;
        if (in_parameters)
        {
            continue;
        }
        if (tb_rf_opens(kind))
        {
            depth++;
        }
        else if ((kind == ')' || kind == ']' || kind == '}') && depth > 0)
        {
            depth--;
        }
        bool boundary = kind == '\n' || kind == ';' || after_block_opener ||
                        kind == MRB_TOKEN_DEF || kind == MRB_TOKEN_THEN || kind == MRB_TOKEN_ELSE ||
                        kind == MRB_TOKEN_BEGIN;
        if (boundary)
        {
            statement_depth = depth;
            comma = false;
            reported = kind == MRB_TOKEN_DEF;
            continue;
        }
        if (depth != statement_depth || reported)
        {
            continue;
        }
        if (kind == ',')
        {
            comma = true;
        }
        else if ((kind == '=' || kind == MRB_TOKEN_OP_ASGN) && comma)
        {
            tb_rf_report(rules, token->begin, "multiple-assignment", "one assignment a statement");
            reported = true;
        }
        else if (kind == MRB_TOKEN_WHEN || kind == MRB_TOKEN_RESCUE || kind == MRB_TOKEN_IN)
        {
            reported = true;
        }
    }
}

/* ---------------------------------------------------------------------------
 * Rules of the file: one class, named after the file.
 * ------------------------------------------------------------------------- */

/* The last part of the constant path that begins at index, `Turret` of
 * `Enemy::Turret`; its token index, or count. */
static size_t tb_rf_class_name(const tb_rf_rules *rules, size_t index)
{
    size_t name = rules->count;
    size_t at = index;
    while (at < rules->count && rules->tokens[at].kind == MRB_TOKEN_CONSTANT)
    {
        name = at;
        if (at + 2 < rules->count && rules->tokens[at + 1].kind == MRB_TOKEN_COLON2)
        {
            at += 2;
            continue;
        }
        break;
    }
    return name;
}

/* Whether a name in CamelCase is the stem in snake_case: `ShipYard`, `ship_yard`. */
static bool tb_rf_snake_case_equal(const char *camel, size_t camel_length, const char *stem,
                                   size_t stem_length)
{
    size_t at = 0;
    for (size_t index = 0; index < camel_length; index++)
    {
        char character = camel[index];
        bool upper = character >= 'A' && character <= 'Z';
        if (upper && index > 0)
        {
            if (at >= stem_length || stem[at] != '_')
            {
                return false;
            }
            at++;
        }
        char lower = upper ? (char)(character - 'A' + 'a') : character;
        if (at >= stem_length || stem[at] != lower)
        {
            return false;
        }
        at++;
    }
    return at == stem_length;
}

static void tb_rf_file_stem(const char *file, const char **stem, size_t *length)
{
    size_t total = tb_str_length(file);
    size_t begin = 0;
    for (size_t index = 0; index < total; index++)
    {
        if (file[index] == '/' || file[index] == '\\')
        {
            begin = index + 1;
        }
    }
    size_t end = total;
    for (size_t index = total; index > begin; index--)
    {
        if (file[index - 1] == '.')
        {
            end = index - 1;
            break;
        }
    }
    *stem = file + begin;
    *length = end - begin;
}

static void tb_rf_check_file(tb_rf_rules *rules)
{
    size_t classes = 0;
    size_t modules = 0;
    size_t class_name = rules->count;
    size_t module_name = rules->count;
    size_t second_class = rules->count;
    for (size_t index = 0; index + 1 < rules->count; index++)
    {
        int kind = rules->tokens[index].kind;
        if (kind != MRB_TOKEN_CLASS && kind != MRB_TOKEN_MODULE)
        {
            continue;
        }
        size_t name = tb_rf_class_name(rules, index + 1);
        if (name >= rules->count)
        {
            continue;
        }
        if (kind == MRB_TOKEN_CLASS)
        {
            classes++;
            if (classes == 1)
            {
                class_name = name;
            }
            else if (classes == 2)
            {
                second_class = index;
            }
        }
        else
        {
            modules++;
            module_name = name;
        }
    }
    if (classes > 1)
    {
        tb_rf_report(rules, rules->tokens[second_class].begin, "one-class", "one class a file");
        return;
    }
    if (rules->file[0] == '\0')
    {
        return;
    }
    size_t named = classes == 1 ? class_name : (modules == 1 ? module_name : rules->count);
    if (named >= rules->count)
    {
        return;
    }
    const tb_rf_token *token = &rules->tokens[named];
    const char *stem = NULL;
    size_t stem_length = 0;
    tb_rf_file_stem(rules->file, &stem, &stem_length);
    const char *name = rules->source->text + token->begin;
    size_t length = token->end - token->begin;
    if (!tb_rf_snake_case_equal(name, length, stem, stem_length))
    {
        char *message =
            tb_fmt_string(NULL, "%.*s belongs in a file named after it", (int)length, name);
        tb_rf_report(rules, token->begin, "file-name", message);
        tb_str_free(NULL, message);
    }
}

void tb_rf_check_rules(const tb_rf_source *source, const char *file, tb_array *diagnostics,
                       tb_array *messages)
{
    tb_rf_rules rules = {0};
    rules.source = source;
    rules.tokens = TB_ARRAY_DATA(source->tokens, tb_rf_token);
    rules.count = tb_array_length(source->tokens);
    rules.file = file;
    rules.diagnostics = diagnostics;
    rules.messages = messages;
    /* Which tokens end a literal: the others of their kind are whole
     * single-quoted strings. */
    bool *ends = (bool *)tb_calloc(rules.count + 1, sizeof(bool));
    for (size_t index = 0; index < rules.count; index++)
    {
        int kind = rules.tokens[index].kind;
        if (kind == MRB_TOKEN_STRING_BEG || kind == MRB_TOKEN_XSTRING_BEG ||
            kind == MRB_TOKEN_REGEXP_BEG || kind == MRB_TOKEN_WORDS_BEG ||
            kind == MRB_TOKEN_SYMBOLS_BEG)
        {
            (void)tb_rf_literal_end(rules.tokens, rules.count, index, ends);
        }
    }
    for (size_t index = 0; index < rules.count; index++)
    {
        const tb_rf_token *token = &rules.tokens[index];
        int kind = token->kind;
        if (kind == MRB_TOKEN_STRING && !ends[index] && tb_rf_text_starts(&rules, token, '\''))
        {
            tb_rf_report(&rules, token->begin, "single-quote", "write strings in double quotes");
        }
        if (kind == MRB_TOKEN_STRING_PART || kind == MRB_TOKEN_HD_STRING_PART)
        {
            (void)tb_rf_check_interpolation(&rules, index + 1);
        }
        if (kind == MRB_TOKEN_STRING_DVAR || kind == MRB_TOKEN_HD_STRING_DVAR)
        {
            tb_rf_report(&rules, token->end - 1, "interpolation",
                         "interpolate with braces: #{name}");
        }
        tb_rf_check_keyword(&rules, token);
        tb_rf_check_operator(&rules, index);
        tb_rf_check_name(&rules, index);
        tb_rf_check_call(&rules, index);
        if (kind == MRB_TOKEN_DEF)
        {
            tb_rf_check_def(&rules, index);
        }
        if (kind == MRB_TOKEN_RESCUE)
        {
            tb_rf_check_rescue(&rules, index);
        }
    }
    tb_free(ends);
    tb_rf_check_assignments(&rules);
    tb_rf_check_file(&rules);
}
