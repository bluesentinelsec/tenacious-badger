/** @file completion.h
 * @brief Completion: the word at a cursor, candidates for it from sources a
 * program registers, matched and ranked, chosen among, and put in place of
 * the word in an edit buffer.
 *
 * A completion is the object a line editor, a REPL or a GUI's text field
 * keeps for Tab. It knows nothing of terminals or widgets: what it gives a
 * front end is candidates in order, the one selected, and a layout of
 * columns and pages to draw them in.
 *
 * @code
 * static void commands(tb_completion *completion, const tb_completion_request *request, void *user)
 * {
 *     (void)tb_completion_add(completion, &(tb_completion_candidate){
 *         .text = TB_TEXT("help"), .description = TB_TEXT("Say what can be typed.")});
 * }
 *
 * tb_completion *completion = NULL;
 * tb_completion_create(NULL, &completion);
 * (void)tb_completion_add_source(completion, &(tb_completion_source){
 *     .name = "commands", .function = commands});
 * const tb_text text = tb_edit_buffer_text(buffer);
 * if (tb_completion_begin(completion, text, tb_edit_buffer_cursor(buffer)) > 0)
 * {
 *     (void)tb_completion_accept(completion, buffer);
 * }
 * @endcode
 *
 * **The word.** tb_completion_begin() finds the word before the cursor with
 * the options' word function: by default the text since the last space,
 * tab or line feed, which suits commands and paths;
 * tb_completion_word_identifier() takes letters, digits, marks and '_'; a
 * program gives its own for a language. A source may widen what is
 * replaced with tb_completion_set_start().
 *
 * **Sources.** A source is a function that adds candidates for a request:
 * the text, the cursor and the word. Every registered source is asked, in
 * the order registered; a source may add candidates that do not match the
 * word, and they are filtered out. A candidate has the text that replaces
 * the word, and may have a display text for a list, a description, and a
 * tag that says what kind it is ("method", "file"). A candidate whose text
 * another gave already is dropped.
 *
 * **Matching and ranking.** The options say how loosely a candidate may
 * match the word: by prefix, by prefix ignoring case, or as a subsequence
 * (the word's characters in order, with others between: "pst" matches
 * "puts_string"). Case is ignored by Unicode's simple case folding, as
 * regular expressions ignore it. The candidates are ranked by how they
 * matched, the closest first: the word itself, then those that begin with
 * it, then those that begin with it ignoring case, then subsequences; among
 * subsequences, a run of the word's characters together, or one at the
 * start of a word of the candidate, ranks higher, and one that begins later
 * lower. Within a rank they are in the order of their text's bytes, or in
 * the order the sources gave them when the options say to keep it.
 *
 * **Choosing.** A front end selects among the candidates, or takes the only
 * one; tb_completion_accept() replaces the word with it, as one step of the
 * buffer's undo, and ends the completion; tb_completion_cancel() ends it
 * and leaves the buffer as it is. A word typed further narrows the
 * candidates with tb_completion_update(), without asking the sources again.
 *
 * **Layers.** These are primitives. The `complete` and
 * `possible-completions` actions of badger/edit_actions.h are the
 * productivity layer of Tab, and badger/line_editor.h draws their list.
 *
 * **Ownership.** A completion copies every candidate a source adds, and
 * every view it gives is of its copy, valid until it next begins, updates,
 * is cancelled or is destroyed.
 *
 * @par Threading
 * Externally synchronized: the caller serializes every call that names the
 * same completion. The word functions are thread-safe.
 */
#ifndef TB_COMPLETION_H
#define TB_COMPLETION_H

#include "badger/allocator.h"
#include "badger/api.h"
#include "badger/edit_buffer.h"
#include "badger/text.h"

#include <stdbool.h>
#include <stddef.h>

/** @brief A completion. Made by tb_completion_create(); owned by the caller;
 * destroyed by tb_completion_destroy(). */
typedef struct tb_completion tb_completion;

/** @brief As an index: no candidate. */
#define TB_COMPLETION_NONE SIZE_MAX

/** @brief A candidate, as a source adds it and as a completion gives it. */
typedef struct tb_completion_candidate
{
    tb_text text;        /**< What replaces the word; UTF-8, not empty. */
    tb_text display;     /**< What a list shows; empty for `text`. */
    tb_text description; /**< A short sentence for a list; may be empty. */
    tb_text tag;         /**< What kind it is, as "method" or "file"; may be empty. */
} tb_completion_candidate;

/** @brief How loosely a candidate may match the word. */
typedef enum tb_completion_matching
{
    TB_COMPLETION_PREFIX,               /**< It begins with the word. */
    TB_COMPLETION_PREFIX_IGNORING_CASE, /**< It begins with the word, case folded. */
    TB_COMPLETION_SUBSEQUENCE           /**< The word's characters are in it in order, case
                                           folded. */
} tb_completion_matching;

/** @brief How a candidate matched, the closest first: its rank. */
typedef enum tb_completion_kind
{
    TB_COMPLETION_EXACT,                /**< It is the word. */
    TB_COMPLETION_STARTS,               /**< It begins with the word. */
    TB_COMPLETION_STARTS_IGNORING_CASE, /**< It begins with the word, case folded. */
    TB_COMPLETION_SCATTERED             /**< The word's characters are in it in order. */
} tb_completion_kind;

/** @brief What a source is asked: the text, the cursor and the word. */
typedef struct tb_completion_request
{
    tb_text text;  /**< The whole text; borrowed for the call. */
    size_t cursor; /**< Where the cursor is: the word's end. */
    size_t start;  /**< Where the word starts. */
    tb_text word;  /**< The word: `text` from `start` to `cursor`. */
} tb_completion_request;

/**
 * @brief Find where the word before a cursor starts.
 * @param text The text; borrowed for the call.
 * @param cursor The word's end: at most the text's length, at a code point's boundary.
 * @param user As the options gave it.
 * @return The word's start: at most `cursor`, at a code point's boundary.
 */
typedef size_t tb_completion_word_function(tb_text text, size_t cursor, void *user);

/**
 * @brief Add candidates for a request, with tb_completion_add().
 * @param completion The completion asking; for tb_completion_add() and
 * tb_completion_set_start() only.
 * @param request What is asked; valid for the call.
 * @param user As the source was registered with.
 */
typedef void tb_completion_source_function(tb_completion *completion,
                                           const tb_completion_request *request, void *user);

/** @brief A source of candidates. */
typedef struct tb_completion_source
{
    /** Its name: lower-case letters, digits and '-'; copied. */
    const char *name;
    /** What it offers, a sentence for a help screen; NULL for none. Copied. */
    const char *description;
    tb_completion_source_function *function; /**< What adds its candidates; required. */
    void *user;                              /**< Given to `function`; borrowed. */
} tb_completion_source;

/** @brief What registering a source came to. */
typedef enum tb_completion_result
{
    TB_COMPLETION_OK,          /**< Registered; one of the same name is replaced. */
    TB_COMPLETION_INVALID_NAME /**< Its name is empty, or not lower-case letters, digits and
                                  '-'. */
} tb_completion_result;

/** @brief How to make a completion. Zero-initialize; every zero is a sound
 * choice. */
typedef struct tb_completion_options
{
    /** Where the completion gets its memory; NULL for the heap. Copied. */
    const tb_allocator *allocator;
    /** How loosely a candidate may match: by prefix when zero. */
    tb_completion_matching matching;
    /** What finds the word; NULL for tb_completion_word_spaced(). */
    tb_completion_word_function *word;
    void *word_user; /**< Given to `word`. */
    /** Within a rank, keep the order the sources gave, rather than sort by text. */
    bool keep_order;
} tb_completion_options;

/** @brief Where each candidate goes in a list of columns, a page at a
 * time: columns down, then across, as `ls` lists them. */
typedef struct tb_completion_layout
{
    size_t columns;      /**< Columns on a page; at least 1. */
    size_t rows;         /**< Rows on this page. */
    size_t column_width; /**< Cells of a column: the widest display text and 2 cells apart. */
    size_t per_page;     /**< Candidates a full page holds. */
    size_t pages;        /**< Pages; at least 1. */
    size_t page;         /**< This page, from 0. */
    size_t first;        /**< The index of this page's first candidate. */
    size_t count;        /**< Candidates on this page. */
} tb_completion_layout;

/**
 * @brief Find the word as a shell does: since the last space, tab or line
 * feed. The default word function.
 * @param text The text; borrowed for the call.
 * @param cursor At most the length, at a code point's boundary.
 * @param user Not used.
 * @return The word's start.
 * @par Threading Thread-safe.
 */
TB_API size_t tb_completion_word_spaced(tb_text text, size_t cursor, void *user);

/**
 * @brief Find the word as an identifier: letters, marks, numbers and
 * connector punctuation such as '_', as Unicode's `\w` has them.
 * @param text The text; borrowed for the call.
 * @param cursor At most the length, at a code point's boundary.
 * @param user Not used.
 * @return The word's start.
 * @par Threading Thread-safe.
 */
TB_API size_t tb_completion_word_identifier(tb_text text, size_t cursor, void *user);

/**
 * @brief Make a completion with no sources.
 * @param options NULL for all zero. Copied.
 * @param[out] completion Required: the completion, the caller's to destroy with
 * tb_completion_destroy(). Never NULL.
 * @par Errors Running out of memory ends the process.
 * @par Threading Thread-safe; each call makes its own completion.
 */
TB_API void tb_completion_create(const tb_completion_options *options, tb_completion **completion);

/**
 * @brief Destroy a completion, its sources and its candidates.
 * @param completion NULL is accepted and does nothing.
 */
TB_API void tb_completion_destroy(tb_completion *completion);

/**
 * @brief Register a source, or replace the one of the same name.
 * @param completion Required.
 * @param source Required: its name and description copied, its function and user kept.
 * @return #TB_COMPLETION_OK; #TB_COMPLETION_INVALID_NAME, with nothing changed.
 */
TB_API tb_completion_result tb_completion_add_source(tb_completion *completion,
                                                     const tb_completion_source *source);

/**
 * @brief Unregister a source.
 * @param completion Required.
 * @param name Its name; required.
 * @return true when it was registered.
 */
TB_API bool tb_completion_remove_source(tb_completion *completion, const char *name);

/**
 * @brief How many sources are registered.
 * @param completion Required.
 * @return The count.
 */
TB_API size_t tb_completion_source_count(const tb_completion *completion);

/**
 * @brief A source, in the order registered: for a help screen.
 * @param completion Required.
 * @param index Less than tb_completion_source_count().
 * @return The completion's copy, valid until a source is next registered or unregistered.
 * Never NULL.
 */
TB_API const tb_completion_source *tb_completion_source_at(const tb_completion *completion,
                                                           size_t index);

/**
 * @brief Begin completing: find the word before the cursor, ask every
 * source for candidates, and match and rank them. Whatever was begun before
 * is ended.
 * @param completion Required; not inside a source's call.
 * @param text The text; UTF-8, borrowed for the call.
 * @param cursor At most the length, at a code point's boundary.
 * @return How many candidates match.
 */
TB_API size_t tb_completion_begin(tb_completion *completion, tb_text text, size_t cursor);

/**
 * @brief Add a candidate, from a source.
 * @param completion Required: the one asking the source, during its call.
 * @param candidate Required: its texts copied.
 * @return true when it was added; false when its text is empty or a text of it is not UTF-8.
 */
TB_API bool tb_completion_add(tb_completion *completion, const tb_completion_candidate *candidate);

/**
 * @brief Say, from a source, that the candidates replace the text from an
 * earlier start: more than the word.
 * @param completion Required: the one asking the source, during its call.
 * @param start At most the word's start, at a code point's boundary.
 */
TB_API void tb_completion_set_start(tb_completion *completion, size_t start);

/**
 * @brief Match the candidates the sources gave against the word as typed
 * further, without asking the sources again.
 * @param completion Required; begun.
 * @param text The text now; UTF-8, borrowed for the call.
 * @param cursor The cursor now, at a code point's boundary.
 * @return How many candidates match; 0 when the cursor is before the word's start, or the
 * text before the word is not what it was.
 */
TB_API size_t tb_completion_update(tb_completion *completion, tb_text text, size_t cursor);

/**
 * @brief End completing, leaving any text as it is: candidates and the
 * selection are let go.
 * @param completion Required.
 */
TB_API void tb_completion_cancel(tb_completion *completion);

/**
 * @brief Whether completing is begun: begun, and not accepted or cancelled
 * since.
 * @param completion Required.
 * @return true while it is.
 */
TB_API bool tb_completion_is_active(const tb_completion *completion);

/**
 * @brief How many candidates match the word.
 * @param completion Required.
 * @return The count; 0 when not begun.
 */
TB_API size_t tb_completion_count(const tb_completion *completion);

/**
 * @brief How many candidates the sources gave, matching or not, duplicates
 * dropped.
 * @param completion Required.
 * @return The count; 0 when not begun.
 */
TB_API size_t tb_completion_total(const tb_completion *completion);

/**
 * @brief A matching candidate, in rank order.
 * @param completion Required.
 * @param index Less than tb_completion_count().
 * @return The completion's copy, its texts views of it; valid until it next begins, updates,
 * is cancelled or is destroyed. Its display is never empty: `text` when the source gave none.
 * Never NULL.
 */
TB_API const tb_completion_candidate *tb_completion_at(const tb_completion *completion,
                                                       size_t index);

/**
 * @brief How a matching candidate matched.
 * @param completion Required.
 * @param index Less than tb_completion_count().
 * @return Its kind.
 */
TB_API tb_completion_kind tb_completion_kind_at(const tb_completion *completion, size_t index);

/**
 * @brief Where the text the candidates replace starts.
 * @param completion Required; begun.
 * @return A byte offset of the text.
 */
TB_API size_t tb_completion_start(const tb_completion *completion);

/**
 * @brief The word the candidates are matched against.
 * @param completion Required.
 * @return A view of the completion's copy, valid as tb_completion_at()'s are; empty when not
 * begun.
 */
TB_API tb_text tb_completion_word(const tb_completion *completion);

/**
 * @brief The longest text every matching candidate's text begins with, at
 * a code point's boundary: as far as a shell's Tab types.
 * @param completion Required.
 * @return A view of the completion's copy, valid as tb_completion_at()'s are; empty when
 * nothing matches.
 */
TB_API tb_text tb_completion_common(const tb_completion *completion);

/**
 * @brief The selected candidate.
 * @param completion Required.
 * @return Its index; #TB_COMPLETION_NONE when none is.
 */
TB_API size_t tb_completion_selected(const tb_completion *completion);

/**
 * @brief Select a candidate, or none.
 * @param completion Required.
 * @param index Less than tb_completion_count(), or #TB_COMPLETION_NONE.
 */
TB_API void tb_completion_select(tb_completion *completion, size_t index);

/**
 * @brief Select the next candidate: the first when none is, round from the
 * last to the first.
 * @param completion Required.
 * @return The index selected; #TB_COMPLETION_NONE when nothing matches.
 */
TB_API size_t tb_completion_select_next(tb_completion *completion);

/**
 * @brief Select the candidate before: the last when none is, round from the
 * first to the last.
 * @param completion Required.
 * @return The index selected; #TB_COMPLETION_NONE when nothing matches.
 */
TB_API size_t tb_completion_select_previous(tb_completion *completion);

/**
 * @brief Put the selected candidate, or the only one, in place of the word
 * in a buffer, as one step of its undo, with the cursor after it, and end
 * completing.
 * @param completion Required; begun.
 * @param buffer Required: the buffer whose text it began with, with the word still where it
 * was.
 * @return true when the word was replaced; false, with nothing changed, when none is selected
 * and more than one matches, when nothing matches, or when the buffer no longer holds the word
 * where it was.
 */
TB_API bool tb_completion_accept(tb_completion *completion, tb_edit_buffer *buffer);

/**
 * @brief Put the text every matching candidate begins with in place of the
 * word, when it is longer than the word, and match again against it.
 * @param completion Required; begun.
 * @param buffer Required, as for tb_completion_accept().
 * @return true when the word grew; false, with nothing changed, when the common text is no
 * longer than the word, or the buffer no longer holds the word where it was.
 */
TB_API bool tb_completion_insert_common(tb_completion *completion, tb_edit_buffer *buffer);

/**
 * @brief Lay the matching candidates out in columns as wide as their
 * widest display text, down then across, a page at a time.
 * @param completion Required.
 * @param width Cells across; at least 1.
 * @param max_rows The most rows a page has; 0 for one page of every candidate.
 * @param page Which page, from 0; one past the last is the last.
 * @param descriptions Lay them out one a row, leaving room after each display
 * text for its description.
 * @param[out] layout Required.
 */
TB_API void tb_completion_layout_of(const tb_completion *completion, size_t width, size_t max_rows,
                                    size_t page, bool descriptions, tb_completion_layout *layout);

/**
 * @brief The candidate at a row and a column of a page.
 * @param layout Required: from tb_completion_layout_of().
 * @param row Less than the layout's `rows`.
 * @param column Less than the layout's `columns`.
 * @return Its index; #TB_COMPLETION_NONE where the last column ends early.
 * @par Threading Thread-safe.
 */
TB_API size_t tb_completion_layout_item(const tb_completion_layout *layout, size_t row,
                                        size_t column);

/** @brief Name a result, for a log: "invalid name".
 * @param result Any value; one that is no result is named "unknown result".
 * @return A string with static storage duration; never NULL.
 * @par Threading Thread-safe. */
TB_API const char *tb_completion_result_name(tb_completion_result result);

#endif
