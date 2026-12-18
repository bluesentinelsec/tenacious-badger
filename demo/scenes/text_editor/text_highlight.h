/* The text editor demo's syntax highlighters, without its GUI: the tokens
 * of C and of JSON in a range of a text, for a text box's highlighter to
 * color. A text box asks for the rows in view; C's block comments run
 * across lines, so the state at a line's start is kept from one asking to
 * the next, and worked out from there. */
#ifndef TEXT_HIGHLIGHT_H
#define TEXT_HIGHLIGHT_H

#include "text_document.h"

#include <stdbool.h>
#include <stddef.h>

/* What a token is, for the color it is drawn in. */
typedef enum text_token_kind
{
    TEXT_TOKEN_COMMENT,
    TEXT_TOKEN_STRING, /* a string, a character, an include's file */
    TEXT_TOKEN_NUMBER,
    TEXT_TOKEN_KEYWORD,      /* if, return, struct */
    TEXT_TOKEN_TYPE,         /* int, size_t, and every name that ends in _t */
    TEXT_TOKEN_PREPROCESSOR, /* #include, #define */
    TEXT_TOKEN_KEY,          /* a JSON object's key */
    TEXT_TOKEN_LITERAL,      /* true, false, null */
    TEXT_TOKEN_COUNT
} text_token_kind;

typedef struct text_token
{
    size_t begin;
    size_t end; /* the byte after its last */
    text_token_kind kind;
} text_token;

/* What a line begins in. */
typedef struct text_scan_state
{
    bool in_comment; /* inside a block comment begun on a line before */
} text_scan_state;

/* The tokens of text[from, to), which begins in `state`: `from` is the
 * start of a line. Those that end after `emit_from` are written, in order,
 * cut at `to`; `state` is left as the text at `to` has it. Returns how many
 * were written, of at most `capacity`; scanning goes on past that, for the
 * state. A language with no tokens writes none. */
size_t text_highlight_scan(text_language language, const char *text, size_t length, size_t from,
                           size_t to, size_t emit_from, text_scan_state *state, text_token *tokens,
                           size_t capacity);

/* The state at the start of a line, kept between askings: the line last
 * asked about, and what it began in. Zero is none kept. An edit before the
 * line makes it wrong: the owner zeroes it when its text changes. */
typedef struct text_highlight_cache
{
    bool valid;
    size_t offset; /* the start of a line */
    text_scan_state state;
} text_highlight_cache;

/* The tokens in text[begin, end), wherever that is in the text: the state
 * at its first line is taken from the cache when the cache is of a line at
 * or before it, and from the text's start otherwise, then kept. */
size_t text_highlight_range(text_language language, const char *text, size_t length, size_t begin,
                            size_t end, text_highlight_cache *cache, text_token *tokens,
                            size_t capacity);

#endif
