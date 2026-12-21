/** @file line_history.h
 * @brief A line history: the lines a user entered, to recall and to search,
 * as a shell's or a REPL's.
 *
 * A history holds copies of the lines added to it, the oldest first, each
 * with a time the caller gives. It is apart from any line being edited: an
 * entry is a copy, and recalling one copies it again (see
 * badger/edit_actions.h). Not to be confused with badger/history.h, a tool's
 * undo.
 *
 * @code
 * tb_line_history *history = NULL;
 * tb_line_history_create(NULL, &history);
 * (void)tb_line_history_load_file(history, path, NULL);
 * (void)tb_line_history_add(history, TB_TEXT("puts(1 + 1)"), seconds_now);
 * size_t offset = 0;
 * const size_t found = tb_line_history_find(history, TB_TEXT("puts"),
 *     tb_line_history_count(history), TB_LINE_HISTORY_OLDER, TB_LINE_HISTORY_SUBSTRING, &offset);
 * (void)tb_line_history_save_file(history, path);
 * tb_line_history_destroy(history);
 * @endcode
 *
 * **What is kept.** An empty line and a line the same as the newest are
 * not added, unless the options say to keep them. A line may hold line
 * feeds: a REPL's entry is often several lines. Beyond the capacity the
 * oldest goes, in constant time.
 *
 * **Searching.** tb_line_history_find() finds the nearest entry, older or
 * newer, that holds a text or begins with it. A #tb_line_search is the
 * incremental search of Ctrl+R: the query grows a character at a time and
 * the match follows it; each step can be taken back exactly.
 *
 * **Persistence.** tb_line_history_encode() and tb_line_history_decode()
 * turn the history into text and back: an entry a line, the oldest first,
 * with a backslash written `\\`, a line feed `\n` and a carriage return
 * `\r`, so that an entry of several lines is one line of the file. Times are
 * not written. tb_line_history_save_file() and tb_line_history_load_file()
 * are the same over a file, written whole or not at all.
 *
 * **Layers.** These are primitives, and the line editor's history is one
 * (badger/line_editor.h). The two file functions are its productivity
 * layer, over the encoding.
 *
 * @par Threading
 * Externally synchronized: the caller serializes every call that names the
 * same history, or the same search. A search only reads its history.
 */
#ifndef TB_LINE_HISTORY_H
#define TB_LINE_HISTORY_H

#include "badger/allocator.h"
#include "badger/api.h"
#include "badger/fs.h"
#include "badger/text.h"
#include "badger/text_builder.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** @brief A line history. Made by tb_line_history_create(); owned by the
 * caller; destroyed by tb_line_history_destroy(). */
typedef struct tb_line_history tb_line_history;

/** @brief An incremental search of a history. Made by
 * tb_line_search_create(); owned by the caller; destroyed by
 * tb_line_search_destroy(). */
typedef struct tb_line_search tb_line_search;

/** @brief As an index: no entry. */
#define TB_LINE_HISTORY_NONE SIZE_MAX

/** @brief How to make a history. Zero-initialize; every zero is a sound
 * choice. */
typedef struct tb_line_history_options
{
    /** Where the history gets its memory; NULL for the heap. Copied. */
    const tb_allocator *allocator;
    /** The most entries it holds; 0 for 1000. */
    size_t capacity;
    /** Add empty lines too. */
    bool keep_empty;
    /** Add a line the same as the newest too. */
    bool keep_duplicates;
} tb_line_history_options;

/** @brief What adding a line came to. */
typedef enum tb_line_history_result
{
    TB_LINE_HISTORY_ADDED,       /**< It is the newest entry. */
    TB_LINE_HISTORY_EMPTY,       /**< It was empty, and not added. */
    TB_LINE_HISTORY_DUPLICATE,   /**< It is the same as the newest, and was not added. */
    TB_LINE_HISTORY_INVALID_UTF8 /**< It is not UTF-8, and was not added. */
} tb_line_history_result;

/** @brief An entry. */
typedef struct tb_line_history_entry
{
    tb_text text;  /**< Its line; a view of the history's copy. */
    uint64_t time; /**< As it was added with; 0 when none was given. */
} tb_line_history_entry;

/** @brief Which way a search goes. */
typedef enum tb_line_history_direction
{
    TB_LINE_HISTORY_OLDER, /**< Toward the oldest. */
    TB_LINE_HISTORY_NEWER  /**< Toward the newest. */
} tb_line_history_direction;

/** @brief What an entry must do with a query to match it. */
typedef enum tb_line_history_matching
{
    TB_LINE_HISTORY_SUBSTRING, /**< Hold it anywhere. */
    TB_LINE_HISTORY_PREFIX     /**< Begin with it. */
} tb_line_history_matching;

/**
 * @brief Make an empty history.
 * @param options NULL for all zero. Copied.
 * @param[out] history Required: the history, the caller's to destroy with
 * tb_line_history_destroy(). Never NULL.
 * @par Errors Running out of memory ends the process.
 * @par Threading Thread-safe; each call makes its own history.
 */
TB_API void tb_line_history_create(const tb_line_history_options *options,
                                   tb_line_history **history);

/**
 * @brief Destroy a history and its entries.
 * @param history NULL is accepted and does nothing. Every entry it gave is
 * invalid after.
 */
TB_API void tb_line_history_destroy(tb_line_history *history);

/**
 * @brief Add a line as the newest entry, letting the oldest go when the
 * history is full.
 * @param history Required.
 * @param text UTF-8; borrowed for the call and copied.
 * @param time Any value the caller keeps with it, such as seconds since an epoch; 0 for none.
 * @return #TB_LINE_HISTORY_ADDED; #TB_LINE_HISTORY_EMPTY, #TB_LINE_HISTORY_DUPLICATE or
 * #TB_LINE_HISTORY_INVALID_UTF8, with nothing added.
 */
TB_API tb_line_history_result tb_line_history_add(tb_line_history *history, tb_text text,
                                                  uint64_t time);

/**
 * @brief How many entries the history holds.
 * @param history Required.
 * @return From 0 to its capacity.
 */
TB_API size_t tb_line_history_count(const tb_line_history *history);

/**
 * @brief The most entries the history holds.
 * @param history Required.
 * @return As the options gave it, or 1000.
 */
TB_API size_t tb_line_history_capacity(const tb_line_history *history);

/**
 * @brief An entry.
 * @param history Required.
 * @param index 0 for the oldest; less than tb_line_history_count().
 * @return The entry; its text a view of the history's copy, valid until the history is next
 * added to, cleared or destroyed.
 */
TB_API tb_line_history_entry tb_line_history_at(const tb_line_history *history, size_t index);

/**
 * @brief Forget every entry.
 * @param history Required.
 */
TB_API void tb_line_history_clear(tb_line_history *history);

/**
 * @brief Find the nearest entry that matches a query, from a position,
 * one way.
 *
 * Toward the oldest, the entries before `from` are looked at, the newest of
 * them first: `from` is the count to look at every one. Toward the newest,
 * the entries from `from` on are, the oldest first: 0 for every one. An
 * empty query matches every entry, at 0.
 *
 * @param history Required.
 * @param query What to find; UTF-8, borrowed for the call.
 * @param from As said; at most the count.
 * @param direction Which way.
 * @param matching Whether the query may be anywhere, or only at the start.
 * @param[out] offset Optional: where in the entry the query is, on success.
 * @return The entry's index; #TB_LINE_HISTORY_NONE when none matches.
 */
TB_API size_t tb_line_history_find(const tb_line_history *history, tb_text query, size_t from,
                                   tb_line_history_direction direction,
                                   tb_line_history_matching matching, size_t *offset);

/**
 * @brief Write the history as text, an entry a line, as the file's comment
 * says.
 * @param history Required.
 * @param output Required: initialized; the text is added to its end.
 */
TB_API void tb_line_history_encode(const tb_line_history *history, tb_text_builder *output);

/**
 * @brief Add the entries of a text that tb_line_history_encode() wrote, the
 * oldest first, as tb_line_history_add() adds them, with no time.
 *
 * A line may end in "\r\n". An escape it does not know is kept as it is.
 *
 * @param history Required.
 * @param text The text; borrowed for the call.
 * @param[out] refused Optional: how many lines were not UTF-8, and were not
 * added. An empty line or a repeated one is not counted.
 * @return How many entries were added.
 */
TB_API size_t tb_line_history_decode(tb_line_history *history, tb_text text, size_t *refused);

/**
 * @brief Add the entries of a file, as tb_line_history_decode() adds them:
 * the productivity layer over it.
 * @param history Required.
 * @param path The file, UTF-8, terminated; required.
 * @param[out] refused Optional, as for tb_line_history_decode().
 * @return #TB_FS_OK; #TB_FS_NOT_FOUND for no file, which a first run has; or why it could not be
 * read, with nothing added.
 */
TB_API tb_fs_result tb_line_history_load_file(tb_line_history *history, const char *path,
                                              size_t *refused);

/**
 * @brief Write the history to a file, as tb_line_history_encode() writes
 * it, replacing the file whole, so that a reader never sees half of it: the
 * productivity layer over the encoding.
 * @param history Required.
 * @param path The file, UTF-8, terminated; required. Its directory must exist.
 * @return #TB_FS_OK, or why it could not be written.
 */
TB_API tb_fs_result tb_line_history_save_file(const tb_line_history *history, const char *path);

/** @brief Name a result, for a log: "duplicate".
 * @param result Any value; one that is no result is named "unknown result".
 * @return A string with static storage duration; never NULL.
 * @par Threading Thread-safe. */
TB_API const char *tb_line_history_result_name(tb_line_history_result result);

/**
 * @brief Make an incremental search, with an empty query.
 * @param allocator Where it gets its memory; NULL for the heap. Copied.
 * @param[out] search Required: the search, the caller's to destroy with
 * tb_line_search_destroy(). Never NULL.
 * @par Errors Running out of memory ends the process.
 * @par Threading Thread-safe; each call makes its own search.
 */
TB_API void tb_line_search_create(const tb_allocator *allocator, tb_line_search **search);

/**
 * @brief Destroy a search.
 * @param search NULL is accepted and does nothing.
 */
TB_API void tb_line_search_destroy(tb_line_search *search);

/**
 * @brief Start a search again: an empty query, no match, and the next
 * search from the newest entry (toward the oldest) or the oldest (toward
 * the newest).
 * @param search Required.
 * @param history Required: the history it searches until it starts again.
 * Its entries must not change while it is searched.
 * @param direction Which way it goes.
 */
TB_API void tb_line_search_start(tb_line_search *search, const tb_line_history *history,
                                 tb_line_history_direction direction);

/**
 * @brief Add text to the query, and find it: in the entry matched now, or
 * else the nearest after it the search's way.
 * @param search Required; started.
 * @param history Required: the one it started with.
 * @param text UTF-8; borrowed for the call and copied.
 * @return true when the query matches an entry; false when it does not, and the match stays
 * the one before.
 */
TB_API bool tb_line_search_type(tb_line_search *search, const tb_line_history *history,
                                tb_text text);

/**
 * @brief Find the next match of the same query, past the one matched now,
 * one way; the search goes that way from then on.
 * @param search Required; started.
 * @param history Required: the one it started with.
 * @param direction Which way.
 * @return true when another entry matches; false when none does, or the query is empty, and
 * the match stays.
 */
TB_API bool tb_line_search_again(tb_line_search *search, const tb_line_history *history,
                                 tb_line_history_direction direction);

/**
 * @brief Take back the last step, tb_line_search_type() or
 * tb_line_search_again(): the query, the match and the way as they were
 * before it.
 * @param search Required; started.
 * @return true when a step was taken back; false when there was none.
 */
TB_API bool tb_line_search_erase(tb_line_search *search);

/**
 * @brief What is searched for.
 * @param search Required.
 * @return A view of the search's copy, valid until its next call that changes it.
 */
TB_API tb_text tb_line_search_query(const tb_line_search *search);

/**
 * @brief The entry matched now: the last one a step found.
 * @param search Required.
 * @return Its index; #TB_LINE_HISTORY_NONE when nothing has matched.
 */
TB_API size_t tb_line_search_index(const tb_line_search *search);

/**
 * @brief Where the query is in the entry matched now.
 * @param search Required.
 * @return A byte offset of the entry; 0 when nothing has matched.
 */
TB_API size_t tb_line_search_offset(const tb_line_search *search);

/**
 * @brief Whether the last step found nothing, as "failed reverse-i-search"
 * says.
 * @param search Required.
 * @return true when the query is not empty and its last step matched no entry.
 */
TB_API bool tb_line_search_failed(const tb_line_search *search);

/**
 * @brief Which way the search goes.
 * @param search Required.
 * @return As started, or as tb_line_search_again() last turned it.
 */
TB_API tb_line_history_direction tb_line_search_direction(const tb_line_search *search);

#endif
