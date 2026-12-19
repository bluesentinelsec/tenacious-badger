/** @file line_editor.h
 * @brief A line editor, as readline is: a prompt, a line edited with Emacs's
 * keys, a history to recall and search, and completion.
 *
 * A command-line program asks for a line, and gets it once the user presses
 * Enter. While the user types, the editor moves over whole characters as the
 * user sees them, wide ones and those with combining marks included (see
 * badger/cells.h), and scrolls a line longer than the terminal sideways.
 *
 * @code
 * tb_line_editor *editor = NULL;
 * tb_line_editor_create(NULL, &editor);
 * (void)tb_line_editor_load_history(editor, history_path);
 * for (;;)
 * {
 *     const char *line = NULL;
 *     size_t length = 0;
 *     const tb_line_result result =
 *         tb_line_editor_read(editor, terminal, "> ", &line, &length, NULL);
 *     if (result == TB_LINE_INTERRUPTED)
 *     {
 *         continue;
 *     }
 *     if (result != TB_LINE_OK)
 *     {
 *         break;
 *     }
 *     tb_line_editor_add_history(editor, line);
 *     ...
 * }
 * (void)tb_line_editor_save_history(editor, history_path);
 * tb_line_editor_destroy(editor);
 * @endcode
 *
 * **Keys.**
 * | Keys | What they do |
 * | --- | --- |
 * | Left, Ctrl+B; Right, Ctrl+F | Move a character |
 * | Alt+B, Ctrl+Left; Alt+F, Ctrl+Right | Move a word |
 * | Home, Ctrl+A; End, Ctrl+E | Move to the start or the end |
 * | Backspace, Ctrl+H; Delete | Delete the character before or under the cursor |
 * | Ctrl+D | Delete the character under the cursor; on an empty line, end the input |
 * | Ctrl+K; Ctrl+U | Cut to the end; cut to the start |
 * | Ctrl+W; Alt+Backspace; Alt+D | Cut the word before, back to a space; back to a word's start;
 * the word after | | Ctrl+Y | Paste what was cut last; cuts in a row are cut together | | Ctrl+T |
 * Swap the characters before and under the cursor | | Up, Ctrl+P; Down, Ctrl+N | Recall the history
 * | | Ctrl+R | Search the history as you type; Ctrl+R again for an older match, Enter to take it,
 * Escape or Ctrl+G to cancel | | Tab | Complete; a second Tab lists what is possible | | Ctrl+L |
 * Clear the screen | | Ctrl+C | Abandon the line: #TB_LINE_INTERRUPTED | | Enter | Take the line |
 *
 * A word is letters and digits; for Ctrl+W, anything but spaces. A paste,
 * where the terminal has bracketed paste on, is inserted as text, its control
 * characters and line endings as spaces.
 *
 * **Without a terminal.** A program whose input is a pipe or a file reads its
 * lines with tb_line_editor_read_plain(), from standard input or a reader of
 * its own, with no prompt and no editing.
 *
 * @par Threading
 * Externally synchronized: the caller serializes every call that names the
 * same editor. Different editors are independent.
 */
#ifndef TB_LINE_EDITOR_H
#define TB_LINE_EDITOR_H

#include "badger/allocator.h"
#include "badger/api.h"
#include "badger/file.h"
#include "badger/terminal.h"

#include <stdbool.h>
#include <stddef.h>

/** @brief A line editor. Created by tb_line_editor_create(); owned by the
 * caller; destroyed by tb_line_editor_destroy(). */
typedef struct tb_line_editor tb_line_editor;

/** @brief What a completion offers, filled in by the completion function. */
typedef struct tb_line_completions tb_line_completions;

/**
 * @brief Offer the completions of a line, on Tab.
 *
 * The function adds each candidate with tb_line_completions_add(). A
 * candidate replaces the text from where tb_line_completions_replace_from()
 * says, the start of the word before the cursor unless it says otherwise, up
 * to the cursor. A candidate that completes a whole word ends in a space,
 * when the caller wants one typed after it.
 *
 * @param context The context the options gave.
 * @param line The line, UTF-8, terminated; valid for the call.
 * @param length Bytes of `line`.
 * @param cursor Where the cursor is, in bytes.
 * @param completions Where to add candidates; valid for the call.
 */
typedef void tb_line_completion_function(void *context, const char *line, size_t length,
                                         size_t cursor, tb_line_completions *completions);

/**
 * @brief Read input for tb_line_editor_read_plain(): up to `capacity` bytes,
 * waiting for at least one.
 * @param context The context given with it.
 * @param bytes Where to put them.
 * @param capacity Bytes `bytes` holds; at least 1.
 * @param[out] length Bytes read; 0 at the end of the input.
 * @return false when the input could not be read.
 */
typedef bool tb_line_reader(void *context, char *bytes, size_t capacity, size_t *length);

/** @brief How to make a line editor. Zero-initialize; every zero is a sound
 * choice. */
typedef struct tb_line_editor_options
{
    /** Where the editor gets its memory; NULL for the heap. Copied. */
    const tb_allocator *allocator;
    /** The most lines the history holds; the oldest goes first. 0 for 1000. */
    size_t history_capacity;
    /** What Tab calls; NULL for no completion. */
    tb_line_completion_function *complete;
    void *complete_context; /**< Passed to `complete`. */
} tb_line_editor_options;

/** @brief What reading a line came to. */
typedef enum tb_line_result
{
    TB_LINE_OK,          /**< The user pressed Enter: the line is the one given. */
    TB_LINE_INTERRUPTED, /**< The user pressed Ctrl+C: the line is abandoned. */
    TB_LINE_END,         /**< The input has ended: Ctrl+D on an empty line, or no more. */
    TB_LINE_SYSTEM_ERROR /**< The terminal or the input failed; the error says how. */
} tb_line_result;

/**
 * @brief Make a line editor, with an empty history.
 * @param options NULL for all zero.
 * @param[out] editor Required; the editor, the caller's to destroy with tb_line_editor_destroy().
 * Never NULL.
 * @par Errors Running out of memory ends the process.
 * @par Threading Thread-safe; each call makes its own editor.
 */
TB_API void tb_line_editor_create(const tb_line_editor_options *options, tb_line_editor **editor);

/**
 * @brief Destroy a line editor, its history and its last line.
 * @param editor NULL is accepted and does nothing.
 */
TB_API void tb_line_editor_destroy(tb_line_editor *editor);

/**
 * @brief Read a line from a terminal, edited as the file's comment says.
 *
 * The terminal is put in raw mode for the read and given back as it was. The
 * prompt is written at the start of the line the cursor is on, and the line
 * after it; once the line is taken, or abandoned, the cursor goes to the
 * start of the next line.
 *
 * @param editor Required.
 * @param terminal Required: a terminal of the system, or a virtual one.
 * @param prompt UTF-8, terminated; NULL for none. It may hold SGR sequences
 * (`ESC [ ... m`), which take no cells.
 * @param[out] line Required: the line, UTF-8, terminated, on TB_LINE_OK;
 * owned by the editor, valid until its next read or its destruction. NULL
 * otherwise.
 * @param[out] length Required: bytes of the line; 0 otherwise.
 * @param[out] error Optional; says why on TB_LINE_SYSTEM_ERROR.
 * @return TB_LINE_OK; TB_LINE_INTERRUPTED on Ctrl+C; TB_LINE_END once the input has ended; or
 * TB_LINE_SYSTEM_ERROR when the terminal could not be put in raw mode, read or written.
 */
TB_API tb_line_result tb_line_editor_read(tb_line_editor *editor, tb_terminal *terminal,
                                          const char *prompt, const char **line, size_t *length,
                                          tb_terminal_error *error);

/**
 * @brief Read a line plainly: the bytes up to a line feed, without it or a
 * carriage return before it.
 *
 * The editor keeps what a read gave after the line, for the next line.
 *
 * @param editor Required.
 * @param reader What reads the input; NULL for the process's standard input.
 * @param context Passed to `reader`.
 * @param[out] line As for tb_line_editor_read(). The last line of an input
 * that does not end in a line feed is a line.
 * @param[out] length As for tb_line_editor_read().
 * @return TB_LINE_OK; TB_LINE_END once the input has ended; or
 * TB_LINE_SYSTEM_ERROR when the reader failed.
 */
TB_API tb_line_result tb_line_editor_read_plain(tb_line_editor *editor, tb_line_reader *reader,
                                                void *context, const char **line, size_t *length);

/**
 * @brief Add a line to the end of the history, unless it is empty or the
 * same as the last.
 * @param editor Required.
 * @param line Required: UTF-8, terminated. Copied; a line feed or carriage
 * return in it ends it.
 */
TB_API void tb_line_editor_add_history(tb_line_editor *editor, const char *line);

/**
 * @brief The lines in the history.
 * @param editor Required.
 * @return The count, 0 to the history's capacity.
 */
TB_API size_t tb_line_editor_history_count(const tb_line_editor *editor);

/**
 * @brief A line of the history, the oldest first.
 * @param editor Required.
 * @param index Less than tb_line_editor_history_count().
 * @return The line, UTF-8, terminated; owned by the editor, valid until the history changes. Never
 * NULL.
 */
TB_API const char *tb_line_editor_history_line(const tb_line_editor *editor, size_t index);

/**
 * @brief Forget every line of the history.
 * @param editor Required.
 */
TB_API void tb_line_editor_clear_history(tb_line_editor *editor);

/**
 * @brief Add the lines of a file to the history, as tb_line_editor_add_history()
 * adds them: a line each, the oldest first, in UTF-8.
 * @param editor Required.
 * @param path The file, UTF-8, terminated; required.
 * @return #TB_FS_OK; #TB_FS_NOT_FOUND for no file, which a first run has;
 * or why it could not be read.
 */
TB_API tb_fs_result tb_line_editor_load_history(tb_line_editor *editor, const char *path);

/**
 * @brief Write the history to a file, a line each, the oldest first,
 * replacing the file whole, so that a reader never sees half of it.
 * @param editor Required.
 * @param path The file, UTF-8, terminated; required. Its directory must exist.
 * @return #TB_FS_OK, or why it could not be written.
 */
TB_API tb_fs_result tb_line_editor_save_history(const tb_line_editor *editor, const char *path);

/**
 * @brief Offer a candidate, from a completion function.
 * @param completions Required: the function's.
 * @param candidate Required: UTF-8, terminated. Copied.
 */
TB_API void tb_line_completions_add(tb_line_completions *completions, const char *candidate);

/**
 * @brief Say where the text the candidates replace starts.
 * @param completions Required: the function's.
 * @param start A byte offset of the line, at most the cursor's, at the start
 * of a character.
 */
TB_API void tb_line_completions_replace_from(tb_line_completions *completions, size_t start);

/** @brief Name a result, for a log: "interrupted".
 * @param result Any value; one that is no result is named "unknown result".
 * @return A string with static storage duration; never NULL.
 * @par Threading Thread-safe. */
TB_API const char *tb_line_result_name(tb_line_result result);

#endif
