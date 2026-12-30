/* The text editor demo's syntax highlighters: see text_highlight.h. */
#include "text_highlight.h"

#include "badger/str.h"

#include <string.h>

/* Tokens being written: those that end after `emit_from`, up to a count. */
typedef struct text_scan
{
    const char *text;
    size_t to;
    size_t emit_from;
    text_token *tokens;
    size_t capacity;
    size_t count;
} text_scan;

static void text_emit(text_scan *scan, size_t begin, size_t end, text_token_kind kind)
{
    const size_t cut = end < scan->to ? end : scan->to;

    if (cut <= scan->emit_from || cut <= begin || scan->count == scan->capacity)
    {
        return;
    }
    scan->tokens[scan->count] = TB_LITERAL(text_token){.begin = begin, .end = cut, .kind = kind};
    scan->count++;
}

static bool text_is_digit(char byte)
{
    return byte >= '0' && byte <= '9';
}

static bool text_is_name_start(char byte)
{
    return (byte >= 'a' && byte <= 'z') || (byte >= 'A' && byte <= 'Z') || byte == '_';
}

static bool text_is_name(char byte)
{
    return text_is_name_start(byte) || text_is_digit(byte);
}

/* Whether a word is one of a list's. */
static bool text_word_in(const char *word, size_t length, const char *const *list, size_t count)
{
    for (size_t index = 0; index < count; index++)
    {
        if (tb_str_length(list[index]) == length && memcmp(list[index], word, length) == 0)
        {
            return true;
        }
    }
    return false;
}

/* The end of a string or a character begun at `at`, by its quote: after
 * the closing quote, or at the line's end when it has none. */
static size_t text_quoted_end(const char *text, size_t at, size_t to)
{
    const char quote = text[at];
    size_t end = at + 1;

    while (end < to && text[end] != '\n')
    {
        if (text[end] == '\\' && end + 1 < to && text[end + 1] != '\n')
        {
            end += 2;
            continue;
        }
        if (text[end] == quote)
        {
            return end + 1;
        }
        end++;
    }
    return end;
}

/* The end of a number begun at `at`: its digits, letters and points, and
 * a sign after an exponent's letter. */
static size_t text_number_end(const char *text, size_t at, size_t to)
{
    size_t end = at;

    while (end < to)
    {
        const char byte = text[end];
        const bool exponent = (byte == '+' || byte == '-') && end > at &&
                              (text[end - 1] == 'e' || text[end - 1] == 'E' ||
                               text[end - 1] == 'p' || text[end - 1] == 'P');
        if (!text_is_name(byte) && byte != '.' && !exponent)
        {
            break;
        }
        end++;
    }
    return end;
}

/* ---------------------------------------------------------------------------
 * C.
 * ------------------------------------------------------------------------- */

static const char *const text_c_keywords[] = {
    "auto",     "break",     "case",           "const",        "continue", "default",  "do",
    "else",     "enum",      "extern",         "for",          "goto",     "if",       "inline",
    "register", "restrict",  "return",         "sizeof",       "static",   "struct",   "switch",
    "typedef",  "union",     "volatile",       "while",        "_Alignas", "_Alignof", "_Atomic",
    "_Generic", "_Noreturn", "_Static_assert", "_Thread_local"};

static const char *const text_c_types[] = {"void",  "char",     "short",  "int",      "long",
                                           "float", "double",   "signed", "unsigned", "bool",
                                           "_Bool", "_Complex", "FILE"};

static const char *const text_c_literals[] = {"true", "false", "NULL"};

#define TEXT_COUNT_OF(array) (sizeof(array) / sizeof((array)[0]))

/* The end of a block comment that is open at `at`: after its close, or
 * `to` when it is still open there, which `closed` says. */
static size_t text_c_comment_end(const char *text, size_t at, size_t to, bool *closed)
{
    for (size_t end = at; end + 1 < to; end++)
    {
        if (text[end] == '*' && text[end + 1] == '/')
        {
            *closed = true;
            return end + 2;
        }
    }
    *closed = false;
    return to;
}

/* A word of C: a keyword, a type, a literal, or a name of no color. */
static void text_c_word(text_scan *scan, size_t begin, size_t end)
{
    const char *const word = scan->text + begin;
    const size_t length = end - begin;

    if (text_word_in(word, length, text_c_keywords, TEXT_COUNT_OF(text_c_keywords)))
    {
        text_emit(scan, begin, end, TEXT_TOKEN_KEYWORD);
    }
    else if (text_word_in(word, length, text_c_types, TEXT_COUNT_OF(text_c_types)) ||
             (length > 2 && word[length - 2] == '_' && word[length - 1] == 't'))
    {
        text_emit(scan, begin, end, TEXT_TOKEN_TYPE);
    }
    else if (text_word_in(word, length, text_c_literals, TEXT_COUNT_OF(text_c_literals)))
    {
        text_emit(scan, begin, end, TEXT_TOKEN_LITERAL);
    }
}

/* A directive, from its `#`: the `#` and its word, and an include's file
 * in angle brackets as a string. Returns where scanning goes on. */
static size_t text_c_directive(text_scan *scan, size_t at)
{
    const char *const text = scan->text;
    size_t end = at + 1;

    while (end < scan->to && (text[end] == ' ' || text[end] == '\t'))
    {
        end++;
    }
    const size_t word = end;
    while (end < scan->to && text_is_name(text[end]))
    {
        end++;
    }
    text_emit(scan, at, end, TEXT_TOKEN_PREPROCESSOR);
    if (end - word != 7 || memcmp(text + word, "include", 7) != 0)
    {
        return end;
    }
    size_t file = end;
    while (file < scan->to && (text[file] == ' ' || text[file] == '\t'))
    {
        file++;
    }
    if (file < scan->to && text[file] == '<')
    {
        size_t close = file + 1;
        while (close < scan->to && text[close] != '>' && text[close] != '\n')
        {
            close++;
        }
        close = close < scan->to && text[close] == '>' ? close + 1 : close;
        text_emit(scan, file, close, TEXT_TOKEN_STRING);
        return close;
    }
    return end;
}

static void text_scan_c(text_scan *scan, size_t from, text_scan_state *state)
{
    const char *const text = scan->text;
    const size_t to = scan->to;
    size_t at = from;
    bool line_start = true; /* nothing but spaces since the line began */

    if (state->in_comment)
    {
        bool closed = false;
        const size_t end = text_c_comment_end(text, at, to, &closed);
        text_emit(scan, at, end, TEXT_TOKEN_COMMENT);
        state->in_comment = !closed;
        at = end;
        line_start = false;
    }
    while (at < to)
    {
        const char byte = text[at];
        const char next = at + 1 < to ? text[at + 1] : '\0';

        if (byte == '\n')
        {
            line_start = true;
            at++;
        }
        else if (byte == ' ' || byte == '\t' || byte == '\r')
        {
            at++;
        }
        else if (byte == '/' && next == '/')
        {
            size_t end = at;
            while (end < to && text[end] != '\n')
            {
                end++;
            }
            text_emit(scan, at, end, TEXT_TOKEN_COMMENT);
            at = end;
        }
        else if (byte == '/' && next == '*')
        {
            bool closed = false;
            const size_t end = text_c_comment_end(text, at + 2, to, &closed);
            text_emit(scan, at, end, TEXT_TOKEN_COMMENT);
            state->in_comment = !closed;
            at = end;
            line_start = false;
        }
        else if (byte == '"' || byte == '\'')
        {
            const size_t end = text_quoted_end(text, at, to);
            text_emit(scan, at, end, TEXT_TOKEN_STRING);
            at = end;
            line_start = false;
        }
        else if (byte == '#' && line_start)
        {
            at = text_c_directive(scan, at);
            line_start = false;
        }
        else if (text_is_digit(byte) || (byte == '.' && text_is_digit(next)))
        {
            const size_t end = text_number_end(text, at, to);
            text_emit(scan, at, end, TEXT_TOKEN_NUMBER);
            at = end;
            line_start = false;
        }
        else if (text_is_name_start(byte))
        {
            size_t end = at;
            while (end < to && text_is_name(text[end]))
            {
                end++;
            }
            text_c_word(scan, at, end);
            at = end;
            line_start = false;
        }
        else
        {
            at++;
            line_start = false;
        }
    }
}

/* ---------------------------------------------------------------------------
 * JSON.
 * ------------------------------------------------------------------------- */

static void text_scan_json(text_scan *scan, size_t from, size_t length)
{
    static const char *const literals[] = {"true", "false", "null"};
    const char *const text = scan->text;
    const size_t to = scan->to;
    size_t at = from;

    while (at < to)
    {
        const char byte = text[at];

        if (byte == '"')
        {
            const size_t end = text_quoted_end(text, at, to);
            /* A string followed by a colon is a key: looked for past `to`,
             * since the colon may be out of view. */
            size_t after = end;
            while (after < length && (text[after] == ' ' || text[after] == '\t'))
            {
                after++;
            }
            const bool key = after < length && text[after] == ':';
            text_emit(scan, at, end, key ? TEXT_TOKEN_KEY : TEXT_TOKEN_STRING);
            at = end;
        }
        else if (text_is_digit(byte) || (byte == '-' && at + 1 < to && text_is_digit(text[at + 1])))
        {
            const size_t end = text_number_end(text, at + 1, to);
            text_emit(scan, at, end, TEXT_TOKEN_NUMBER);
            at = end;
        }
        else if (text_is_name_start(byte))
        {
            size_t end = at;
            while (end < to && text_is_name(text[end]))
            {
                end++;
            }
            if (text_word_in(text + at, end - at, literals, TEXT_COUNT_OF(literals)))
            {
                text_emit(scan, at, end, TEXT_TOKEN_LITERAL);
            }
            at = end;
        }
        else
        {
            at++;
        }
    }
}

size_t text_highlight_scan(text_language language, const char *text, size_t length, size_t from,
                           size_t to, size_t emit_from, text_scan_state *state, text_token *tokens,
                           size_t capacity)
{
    text_scan scan = {.text = text,
                      .to = to < length ? to : length,
                      .emit_from = emit_from,
                      .tokens = tokens,
                      .capacity = capacity};

    if (from >= scan.to)
    {
        return 0;
    }
    switch (language)
    {
    case TEXT_LANGUAGE_C:
        text_scan_c(&scan, from, state);
        break;
    case TEXT_LANGUAGE_JSON:
        text_scan_json(&scan, from, length);
        break;
    case TEXT_LANGUAGE_PLAIN:
    case TEXT_LANGUAGE_COUNT:
        break;
    }
    return scan.count;
}

size_t text_highlight_range(text_language language, const char *text, size_t length, size_t begin,
                            size_t end, text_highlight_cache *cache, text_token *tokens,
                            size_t capacity)
{
    size_t line = begin < length ? begin : length;

    while (line > 0 && text[line - 1] != '\n')
    {
        line--;
    }
    if (!cache->valid || cache->offset > line)
    {
        *cache = TB_LITERAL(text_highlight_cache){.valid = true};
    }
    /* From the line kept to the line asked about, for the state alone. */
    (void)text_highlight_scan(language, text, length, cache->offset, line, line, &cache->state,
                              NULL, 0);
    cache->offset = line;
    text_scan_state state = cache->state;
    return text_highlight_scan(language, text, length, line, end, begin, &state, tokens, capacity);
}
