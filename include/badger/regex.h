/**
 * @file regex.h
 * @brief Regular expressions over UTF-8 text, matched in time linear in the
 * text, whatever the pattern.
 *
 * A pattern is compiled once into a #tb_regex, which never changes and is
 * shared by any number of threads. Each thread matches with a
 * #tb_regex_matcher of its own, which holds the state a match works in, so
 * that matching allocates nothing once the matcher is warm. A match is
 * reported as spans: byte offsets into the text the caller gave, always at
 * the start of a character, which tb_regex_span_text() turns into views
 * (`tb_text`) without copying.
 *
 * ```c
 * tb_regex *regex = NULL;
 * tb_regex_error error = TB_REGEX_ERROR_INIT;
 *
 * if (tb_regex_compile(NULL, TB_TEXT("(?<key>\\w+)\\s*=\\s*(?<value>\\d+)"), NULL, &regex,
 *                      &error) != TB_REGEX_OK)
 * {
 *     tb_fmt_print_error("at byte %zu: %s\n", error.offset, error.message);
 *     return;
 * }
 * tb_regex_matcher *matcher = tb_regex_matcher_create(NULL, regex);
 * tb_regex_span groups[3] = {0};
 *
 * if (tb_regex_find(matcher, line, 0, groups, 3))
 * {
 *     const tb_text key = tb_regex_span_text(line, groups[1]);
 *     ...
 * }
 * tb_regex_matcher_destroy(matcher);
 * tb_regex_destroy(regex);
 * ```
 *
 * **What a pattern may hold.** The syntax is the common core of Perl, PCRE,
 * RE2 and Rust: literals, `.`, classes (`[a-z]`, `[^...]`, `[[:alpha:]]`),
 * `\d \w \s \D \W \S`, `\p{...}` and `\P{...}`, alternation, greedy and lazy
 * repetition (`* + ? {n} {n,} {n,m}`, each with `?` for lazy), anchors
 * (`^ $ \A \z \b \B`), capturing, non-capturing and named groups
 * (`(...)`, `(?:...)`, `(?<name>...)`, `(?P<name>...)`), lookahead
 * (`(?=...)`, `(?!...)`) whose length is bounded, and flags (`(?i)`,
 * `(?m)`, `(?s)`, `(?u)`, and `(?i:...)` for a part). docs/regex.md has the
 * whole syntax.
 *
 * **What is refused**, when the pattern is compiled, with the offset where
 * it is and the reason: backreferences, lookbehind, recursion, subroutine
 * calls, conditionals, atomic groups and possessive repetition, all of which
 * would need a matcher that can take time exponential in the text; and a
 * lookahead that can match text of unbounded length.
 *
 * **What a match is.** The leftmost match, and of those that begin there, the
 * one Perl would find: alternatives are tried in order, and greedy repetition
 * prefers more, lazy repetition fewer ("leftmost-first"). The engine does not
 * backtrack: it follows every way through the pattern at once, a character at
 * a time (a Pike VM), so a match costs time in proportion to the length of the
 * text times the size of the pattern, and never more.
 *
 * **Unicode.** The engine reads the text a character (a scalar value) at a
 * time and never splits one. `.` and classes match a whole character. A byte
 * that is not part of well-formed UTF-8 matches nothing, not even `.` or a
 * negated class, so a match never holds one: a match is always well-formed
 * UTF-8, at character boundaries. `\d \w \s \b` are ASCII's unless the
 * #TB_REGEX_UNICODE_CLASSES flag, or `(?u)`, makes them Unicode's. `\p{...}`
 * knows the general categories and a set of scripts (docs/regex.md).
 * #TB_REGEX_IGNORE_CASE matches by Unicode's simple case folding.
 *
 * **Layers.** The primitive layer is a regex, a matcher, and
 * tb_regex_find(): one search, from an offset, with the groups the caller
 * asks for. The productivity layer is built from it alone: an iterator over
 * every match (tb_regex_iterate()), with the rule for empty matches done for
 * the caller; replacement with `$1` and `${name}` (tb_regex_replace());
 * and tb_regex_search(), which needs no matcher. A caller drops to
 * tb_regex_find() for anything the productivity layer does not do.
 *
 * **Threading.** A #tb_regex is thread-safe: any number of threads match
 * with it at once, each with its own matcher. A #tb_regex_matcher, and an
 * iterator over one, are for one thread at a time (externally
 * synchronized). Compiling and destroying are for one thread.
 *
 * **Memory.** Compiling allocates from the allocator given, and fails fast
 * when it is out of memory, as the engine's allocations do. A matcher
 * allocates when it is made, and again only when it is first asked for more
 * groups than before; matching then allocates nothing.
 */
#ifndef TB_REGEX_H
#define TB_REGEX_H

#include "badger/allocator.h"
#include "badger/api.h"
#include "badger/text.h"
#include "badger/text_builder.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* ---------------------------------------------------------------------------
 * Compiling.
 * ------------------------------------------------------------------------- */

/** @brief A compiled pattern: immutable, and shared by threads. A handle the
 * caller owns, made by tb_regex_compile() and released by tb_regex_destroy(). */
typedef struct tb_regex tb_regex;

/** @brief Flags of a pattern, given in #tb_regex_options or written in the
 * pattern itself as `(?i)`, `(?m)`, `(?s)` and `(?u)`. */
typedef enum tb_regex_flag
{
    /** `(?i)`: letters match whatever their case, by Unicode's simple case
     * folding: `k` matches `K` and KELVIN SIGN, `σ` matches `Σ` and `ς`. */
    TB_REGEX_IGNORE_CASE = 1u << 0,
    /** `(?m)`: `^` and `$` match at the start and end of every line as well
     * as of the text. A line ends before `\n`. */
    TB_REGEX_MULTILINE = 1u << 1,
    /** `(?s)`: `.` matches `\n` too. */
    TB_REGEX_DOT_ALL = 1u << 2,
    /** `(?u)`: `\d`, `\w`, `\s`, `\b` and `\B` are Unicode's: `\d` is
     * `\p{Nd}`, `\w` is `[\p{L}\p{M}\p{Nd}\p{Pc}]`, `\s` is White_Space.
     * Without it they are ASCII's: `[0-9]`, `[0-9A-Za-z_]` and
     * `[\t\n\v\f\r ]`. */
    TB_REGEX_UNICODE_CLASSES = 1u << 3
} tb_regex_flag;

/** @brief The most instructions a compiled pattern may have, unless its
 * options say otherwise: 65,536. A pattern such as `(a{1000}){1000}` is
 * refused with #TB_REGEX_TOO_LARGE rather than compiled into a million. */
#define TB_REGEX_PROGRAM_LIMIT_DEFAULT ((size_t)1 << 16)

/** @brief The most instructions any options may allow: 16,777,216. */
#define TB_REGEX_PROGRAM_LIMIT_MAXIMUM ((size_t)1 << 24)

/** @brief The largest count a repetition may give, as in `{1000}`. */
#define TB_REGEX_REPEAT_LIMIT 1000

/** @brief How deeply groups and classes may nest. */
#define TB_REGEX_NESTING_LIMIT 250

/** @brief The most groups a pattern may have, the whole match not counted. */
#define TB_REGEX_GROUP_LIMIT 1000

/** @brief The most characters a lookahead may look at. */
#define TB_REGEX_LOOKAHEAD_LIMIT 256

/** @brief How a pattern is compiled. Zero-initialized, it asks for no flags
 * and the default limit. */
typedef struct tb_regex_options
{
    /** #tb_regex_flag values, or-ed together. */
    uint32_t flags;
    /** The most instructions the compiled pattern may have, or 0 for
     * #TB_REGEX_PROGRAM_LIMIT_DEFAULT; at most #TB_REGEX_PROGRAM_LIMIT_MAXIMUM.
     * It bounds both the memory of the pattern and the time a character of
     * text may take. */
    size_t program_limit;
} tb_regex_options;

/** @brief What compiling a pattern, or a replacement, came to. */
typedef enum tb_regex_result
{
    TB_REGEX_OK,     /**< Compiled. */
    TB_REGEX_SYNTAX, /**< Malformed: an unclosed group or class, a repetition of nothing, an unknown
                        escape. */
    TB_REGEX_UNSUPPORTED, /**< Well-formed, and refused on purpose: a backreference, lookbehind,
                             recursion, a conditional, an atomic group, possessive repetition. */
    TB_REGEX_UNBOUNDED,   /**< A lookahead that can match text of unbounded length, or longer than
                             #TB_REGEX_LOOKAHEAD_LIMIT. */
    TB_REGEX_UNKNOWN_PROPERTY, /**< A `\p{...}` or a `[[:...:]]` whose name is not known. */
    TB_REGEX_DUPLICATE_NAME,   /**< Two groups of one name. */
    TB_REGEX_UNKNOWN_GROUP,    /**< A replacement names a group the pattern does not have. */
    TB_REGEX_TOO_LARGE, /**< Past a limit: the program, a repetition's count, nesting, or groups. */
    TB_REGEX_INVALID_UTF8,   /**< The pattern, or a replacement, is not well-formed UTF-8. */
    TB_REGEX_INVALID_OPTIONS /**< Options that cannot be: an unknown flag, or a limit above the
                                maximum. */
} tb_regex_result;

/** @brief The bytes a #tb_regex_error message holds, its terminator
 * included. */
#define TB_REGEX_MESSAGE_CAPACITY 192

/** @brief Where a pattern, or a replacement, was refused, and why. */
typedef struct tb_regex_error
{
    tb_regex_result result; /**< As the function returned; #TB_REGEX_OK before a failure. */
    /** The byte offset in the pattern (or the replacement) where what was
     * refused begins; 0 for a refusal of the whole, such as its options. */
    size_t offset;
    /** The bytes of what was refused, from `offset`: `\1` is 2. */
    size_t length;
    /** What is wrong and what to write instead, in UTF-8, terminated:
     * "backreferences are not supported: they need a backtracking matcher,
     * which can take time exponential in the text". */
    char message[TB_REGEX_MESSAGE_CAPACITY];
} tb_regex_error;

/** @brief An error before a call. */
#define TB_REGEX_ERROR_INIT {TB_REGEX_OK, 0, 0, {0}}

/**
 * @brief Compile a pattern.
 *
 * A primitive. Its productivity counterpart for one search is
 * tb_regex_search(), which still takes a compiled pattern.
 * @param allocator What the compiled pattern is allocated from, and its
 * temporary work too, or NULL for the engine's heap. It must outlive the
 * pattern.
 * @param pattern The pattern, UTF-8; borrowed for the call, and copied.
 * @param options The flags and the limit, or NULL for none and the default.
 * @param[out] regex Required. On success, the compiled pattern, which the
 * caller owns and releases with tb_regex_destroy(); NULL on failure.
 * @param[out] error May be NULL. On failure, the result, where in the
 * pattern, and a message that says why and what to write instead; left alone
 * on success.
 * @return #TB_REGEX_OK, or why the pattern was refused.
 * @par Errors Every refusal is reported here, with its place; nothing is
 * refused later, when matching. Running out of memory ends the process, as
 * the engine's allocations do.
 * @par Threading Thread-safe: compiling touches nothing shared.
 */
TB_API tb_regex_result tb_regex_compile(const tb_allocator *allocator, tb_text pattern,
                                        const tb_regex_options *options, tb_regex **regex,
                                        tb_regex_error *error);

/**
 * @brief Release a compiled pattern.
 * @param regex May be NULL, which does nothing. No matcher made from it may
 * be used afterwards; destroy them first.
 * @par Threading Externally synchronized: call it when no thread uses the
 * pattern or a matcher made for it.
 */
TB_API void tb_regex_destroy(tb_regex *regex);

/**
 * @brief The groups of a pattern, the whole match, group 0, included: `a(b)(c)`
 * has 3.
 * @param regex Required.
 * @return At least 1.
 * @par Threading Thread-safe.
 */
TB_API size_t tb_regex_group_count(const tb_regex *regex);

/** @brief What tb_regex_group_index() returns for a name no group has. */
#define TB_REGEX_NO_GROUP SIZE_MAX

/**
 * @brief The number of the group of a name.
 * @param regex Required.
 * @param name The name, as written between `<` and `>`.
 * @return The group's number, from 1, or #TB_REGEX_NO_GROUP.
 * @par Threading Thread-safe.
 */
TB_API size_t tb_regex_group_index(const tb_regex *regex, tb_text name);

/**
 * @brief The name of a group.
 * @param regex Required.
 * @param group A group's number, below tb_regex_group_count().
 * @return The name, borrowed from the pattern for as long as it lives; the
 * empty text for a group with no name, and for group 0.
 * @par Threading Thread-safe.
 */
TB_API tb_text tb_regex_group_name(const tb_regex *regex, size_t group);

/**
 * @brief The text a pattern was compiled from.
 * @param regex Required.
 * @return A view of the pattern's own copy, borrowed for as long as it lives.
 * @par Threading Thread-safe.
 */
TB_API tb_text tb_regex_pattern(const tb_regex *regex);

/**
 * @brief The name of a result, as written in the header: "TB_REGEX_SYNTAX".
 * @param result Any value.
 * @return A static string, never NULL; "TB_REGEX_UNKNOWN_RESULT" for a value
 * that is none.
 * @par Threading Thread-safe.
 */
TB_API const char *tb_regex_result_name(tb_regex_result result);

/* ---------------------------------------------------------------------------
 * Matching: the primitive layer.
 * ------------------------------------------------------------------------- */

/** @brief The state one thread matches in: a handle the caller owns, made
 * for one compiled pattern by tb_regex_matcher_create(). */
typedef struct tb_regex_matcher tb_regex_matcher;

/** @brief Where a group matched, as byte offsets into the text: from
 * `begin` up to, not including, `end`. A group that took no part in the
 * match has both at #TB_REGEX_NO_MATCH. */
typedef struct tb_regex_span
{
    size_t begin; /**< The offset of the first byte, at a character's start. */
    size_t end;   /**< The offset after the last byte, at a character's start or the end. */
} tb_regex_span;

/** @brief The offsets of a group that took no part in a match. */
#define TB_REGEX_NO_MATCH SIZE_MAX

/**
 * @brief Make the state for matching one pattern on one thread.
 * @param allocator What the matcher is allocated from, or NULL for the
 * engine's heap. It must outlive the matcher.
 * @param regex Required. It must outlive the matcher.
 * @return The matcher; never NULL. The caller owns it and releases it with
 * tb_regex_matcher_destroy().
 * @par Errors Running out of memory ends the process.
 * @par Threading Thread-safe, as for the pattern; the matcher is for one
 * thread at a time.
 */
TB_API tb_regex_matcher *tb_regex_matcher_create(const tb_allocator *allocator,
                                                 const tb_regex *regex);

/**
 * @brief Release a matcher.
 * @param matcher May be NULL, which does nothing.
 * @par Threading Externally synchronized.
 */
TB_API void tb_regex_matcher_destroy(tb_regex_matcher *matcher);

/**
 * @brief Find the leftmost match at or after an offset.
 *
 * A primitive: one search, which reports what it found. The productivity
 * layer's tb_regex_iterate() goes over every match, and tb_regex_search()
 * needs no matcher.
 *
 * Assertions see the whole text: `^`, `\b` and a lookahead look before
 * `start` and to the end, so a search from an offset finds what a search
 * from the start would find there.
 * @param matcher Required.
 * @param input The text; it may hold any bytes, and only well-formed UTF-8
 * is ever matched.
 * @param start Where to begin, at most `input.length`, at the start of a
 * character (not a UTF-8 continuation byte).
 * @param[out] groups Where the groups go, or NULL when `group_count` is 0.
 * Group 0 is the whole match; a group past those the pattern has, or one
 * that took no part, is set to #TB_REGEX_NO_MATCH. Left alone when nothing
 * is found.
 * @param group_count The spans `groups` holds. Asking for fewer groups is
 * faster; 0 asks only whether there is a match, and is fastest.
 * @return Whether a match was found.
 * @par Errors None: every pattern was checked when compiled, and any text is
 * searched. A `start` past the end, or inside a character, violates the
 * contract.
 * @par Threading Externally synchronized: one thread at a time per matcher.
 * Allocates only when asked for more groups than this matcher has been
 * before.
 */
TB_API bool tb_regex_find(tb_regex_matcher *matcher, tb_text input, size_t start,
                          tb_regex_span *groups, size_t group_count);

/**
 * @brief Whether a group took part in a match.
 * @param span A span from a match.
 * @return False for #TB_REGEX_NO_MATCH.
 * @par Threading Thread-safe.
 */
TB_API bool tb_regex_span_found(tb_regex_span span);

/**
 * @brief The text of a span, as a view into the input, without copying.
 * @param input The text the match was made in.
 * @param span A span of a match in it.
 * @return A view, borrowed from `input`; the empty text with no bytes for a
 * group that took no part.
 * @par Threading Thread-safe.
 */
TB_API tb_text tb_regex_span_text(tb_text input, tb_regex_span span);

/* ---------------------------------------------------------------------------
 * The productivity layer.
 * ------------------------------------------------------------------------- */

/** @brief An iteration over every match of a text, made by
 * tb_regex_iterate(). A value; its fields are its own. */
typedef struct tb_regex_iterator
{
    tb_regex_matcher *matcher; /**< Borrowed. */
    tb_text input;             /**< Borrowed. */
    size_t position;           /**< Where the next search begins. */
    size_t previous_end;       /**< Where the last match ended, or #TB_REGEX_NO_MATCH. */
    bool finished;             /**< Whether the end has been reached. */
} tb_regex_iterator;

/**
 * @brief Begin going over every match of a text, in order and apart.
 *
 * The productivity layer over tb_regex_find(). Its rule for empty matches is
 * Go's: after a match, the next search begins where it ended; an empty match
 * where the previous match ended is passed over, and after an empty match the
 * next search begins a character later. `\w*` in "ab cd" gives "ab" and
 * "cd": the empty matches at 2 and 5 abut them. `x*` in "ab" gives the empty
 * text at 0, 1 and 2. An empty match never splits a character.
 * @param matcher Required; borrowed while the iterator is used.
 * @param input The text; borrowed while the iterator is used.
 * @return The iterator, before the first match.
 * @par Threading Externally synchronized, with the matcher.
 */
TB_API tb_regex_iterator tb_regex_iterate(tb_regex_matcher *matcher, tb_text input);

/**
 * @brief The next match.
 * @param iterator Required.
 * @param[out] groups As for tb_regex_find(): NULL when `group_count` is 0.
 * @param group_count As for tb_regex_find(); at least 1 to learn where the
 * match is.
 * @return Whether there was another match; false from then on.
 * @par Threading Externally synchronized.
 */
TB_API bool tb_regex_next(tb_regex_iterator *iterator, tb_regex_span *groups, size_t group_count);

/**
 * @brief Append a text to a builder with its matches replaced.
 *
 * The productivity layer over tb_regex_iterate(). In the replacement, `$1`
 * to `$9` and `${12}` are a group's text, `${name}` a named group's, and `$$`
 * is `$`. A group that took no part gives nothing. The replacement is checked
 * whole before anything is appended.
 * @param output Required: the builder the result is appended to.
 * @param matcher Required.
 * @param input The text.
 * @param replacement What each match is replaced with.
 * @param limit The most matches to replace, or #TB_TEXT_ALL.
 * @param[out] count May be NULL; how many matches were replaced.
 * @param[out] error May be NULL. On failure, why the replacement was refused,
 * and where in it.
 * @return #TB_REGEX_OK; #TB_REGEX_SYNTAX for a `$` that begins no reference,
 * #TB_REGEX_UNKNOWN_GROUP for a group the pattern does not have, and
 * #TB_REGEX_INVALID_UTF8. On failure nothing is appended.
 * @par Threading Externally synchronized, with the matcher and the builder.
 */
TB_API tb_regex_result tb_regex_replace(tb_text_builder *output, tb_regex_matcher *matcher,
                                        tb_text input, tb_text replacement, size_t limit,
                                        size_t *count, tb_regex_error *error);

/**
 * @brief Find the leftmost match, without a matcher of the caller's.
 *
 * The productivity layer over tb_regex_find(): it makes a matcher from the
 * engine's heap, searches from the start, and releases it. A caller that
 * searches often makes a matcher once instead.
 * @param regex Required.
 * @param input The text.
 * @param[out] groups As for tb_regex_find().
 * @param group_count As for tb_regex_find().
 * @return Whether a match was found.
 * @par Errors Running out of memory ends the process.
 * @par Threading Thread-safe: any number of threads search with one pattern.
 */
TB_API bool tb_regex_search(const tb_regex *regex, tb_text input, tb_regex_span *groups,
                            size_t group_count);

#endif
