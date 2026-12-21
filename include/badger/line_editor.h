/** @file line_editor.h
 * @brief A line editor, as readline is: a prompt, an entry edited with
 * Emacs's keys, a history to recall and search, and completion, on a
 * terminal.
 *
 * A command-line program asks for an entry, and gets it once the user
 * presses Enter. While the user types, the editor moves over whole
 * characters as the user sees them, wide ones and those with combining
 * marks included (see badger/cells.h), and scrolls a line longer than the
 * terminal sideways. With `multiline`, an entry may have several lines,
 * drawn a row each, as a REPL's unfinished expression is.
 *
 * @code
 * tb_line_editor *editor = NULL;
 * tb_line_editor_create(NULL, &editor);
 * tb_line_history *history = tb_line_editor_history(editor);
 * (void)tb_line_history_load_file(history, history_path, NULL);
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
 *     ...
 * }
 * (void)tb_line_history_save_file(history, history_path);
 * tb_line_editor_destroy(editor);
 * @endcode
 *
 * **Made of primitives.** The editor is the terminal's productivity layer
 * over the editing primitives: an edit buffer (badger/edit_buffer.h), a line
 * history (badger/line_history.h), a completion (badger/completion.h) and a
 * keymap (badger/keymap.h), joined by an edit context
 * (badger/edit_actions.h), and drawn with VT sequences (badger/vt.h). Each
 * is reached through the editor, and each but the buffer may be the
 * caller's own instead, given in the options:
 *
 * - **Keys** are Emacs's, as badger/edit_actions.h lists them. Rebind one
 *   with tb_keymap_bind_text() on tb_line_editor_keymap(), or give a keymap
 *   of your own.
 * - **The history** keeps each entry taken, unless the options say not to.
 *   Load and save it with tb_line_history_load_file() and
 *   tb_line_history_save_file().
 * - **Completion** has no source until one is added with
 *   tb_completion_add_source() on tb_line_editor_completion(); then Tab
 *   completes the word before the cursor.
 * - **Colors** come from the buffer's highlighter
 *   (tb_edit_buffer_set_highlighter()), each style it names drawn as the
 *   options' table of styles says.
 *
 * A paste, where the terminal has bracketed paste on, is inserted as text,
 * as tb_edit_context_paste() inserts it.
 *
 * **Without a terminal.** A program whose input is a pipe or a file reads its
 * lines with tb_line_editor_read_plain(), from standard input or a reader of
 * its own, with no prompt and no editing.
 *
 * @par Threading
 * Externally synchronized: the caller serializes every call that names the
 * same editor, or any of its primitives. Different editors are independent.
 */
#ifndef TB_LINE_EDITOR_H
#define TB_LINE_EDITOR_H

#include "badger/allocator.h"
#include "badger/api.h"
#include "badger/completion.h"
#include "badger/edit_actions.h"
#include "badger/edit_buffer.h"
#include "badger/keymap.h"
#include "badger/line_history.h"
#include "badger/screen.h"
#include "badger/terminal.h"

#include <stdbool.h>
#include <stddef.h>

/** @brief A line editor. Created by tb_line_editor_create(); owned by the
 * caller; destroyed by tb_line_editor_destroy(). */
typedef struct tb_line_editor tb_line_editor;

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
    /** A history of the caller's to recall and keep entries in; NULL for the
     * editor's own. Borrowed: it outlives the editor. */
    tb_line_history *history;
    /** With no history given, the most entries the editor's own holds; 0 for 1000. */
    size_t history_capacity;
    /** Leave adding entries to the history to the caller. By default each
     * entry taken is added, with no time. */
    bool manual_history;
    /** A completion of the caller's for Tab; NULL for the editor's own,
     * which matches by prefix and has no source. Borrowed. */
    tb_completion *completion;
    /** A keymap of the caller's, whose actions act on an edit context, as
     * the standard ones do; NULL for the editor's own, with Emacs's keys.
     * Borrowed. */
    const tb_keymap *keymap;
    /** Edit entries of several lines, as tb_edit_context_options says. */
    bool multiline;
    /** With `multiline`, whether Enter takes the entry; NULL for always. */
    tb_edit_complete_function *is_complete;
    void *is_complete_user; /**< Given to `is_complete`. */
    /** What the rows after an entry's first begin with, such as "... ":
     * UTF-8, terminated, copied; NULL for nothing. It may hold SGR sequences. */
    const char *continuation_prompt;
    /** How each style the buffer's highlighter names is drawn, indexed by
     * it; text in no range, and a style past the table, are drawn in the
     * terminal's default. NULL for no colors. Borrowed: it outlives the editor. */
    const tb_screen_style *styles;
    size_t style_count; /**< Styles in `styles`. */
    /** The colors the terminal shows; 0, automatic, reads the environment. */
    tb_screen_colors colors;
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
 * @brief Destroy a line editor: its buffer, and its own history, completion
 * and keymap. Those the options gave are the caller's, and are left.
 * @param editor NULL is accepted and does nothing.
 */
TB_API void tb_line_editor_destroy(tb_line_editor *editor);

/**
 * @brief Read an entry from a terminal, edited as the file's comment says.
 *
 * The terminal is put in raw mode for the read and given back as it was. The
 * prompt is written at the start of the row the cursor is on, and the entry
 * after it; once the entry is taken, or abandoned, the cursor goes to the
 * start of the row after its last. The whole entry is drawn again, in one
 * write, after each key.
 *
 * @param editor Required.
 * @param terminal Required: a terminal of the system, or a virtual one.
 * @param prompt UTF-8, terminated; NULL for none. It may hold SGR sequences
 * (`ESC [ ... m`), which take no cells.
 * @param[out] line Required: the entry, UTF-8, terminated, on TB_LINE_OK:
 * the buffer's text, owned by the editor, valid until the buffer next
 * changes, its next read or its destruction. NULL otherwise.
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
 * @brief The buffer the editor edits: its text is the entry being read, and
 * after a read, the entry it gave.
 * @param editor Required.
 * @return The editor's buffer, borrowed until the editor is destroyed. Never NULL.
 */
TB_API tb_edit_buffer *tb_line_editor_buffer(const tb_line_editor *editor);

/**
 * @brief The history the editor recalls.
 * @param editor Required.
 * @return The history the options gave, or the editor's own, borrowed until the editor is
 * destroyed. Never NULL.
 */
TB_API tb_line_history *tb_line_editor_history(const tb_line_editor *editor);

/**
 * @brief The completion Tab uses: add sources to it.
 * @param editor Required.
 * @return The completion the options gave, or the editor's own, borrowed until the editor is
 * destroyed. Never NULL.
 */
TB_API tb_completion *tb_line_editor_completion(const tb_line_editor *editor);

/**
 * @brief The editor's own keymap, to rebind its keys while it runs.
 * @param editor Required.
 * @return The editor's own keymap, borrowed until the editor is destroyed; NULL when the
 * options gave one, which is the caller's.
 */
TB_API tb_keymap *tb_line_editor_keymap(const tb_line_editor *editor);

/**
 * @brief The edit context the keys act on: for a custom action's caller,
 * or to read what a search shows.
 * @param editor Required.
 * @return The editor's context, borrowed until the editor is destroyed. Never NULL.
 */
TB_API tb_edit_context *tb_line_editor_context(const tb_line_editor *editor);

/**
 * @brief The keystroke of a terminal's key event: its key, its scalar and
 * its modifiers, Shift dropped from a character, whose case says it.
 * @param event Required.
 * @param[out] key Required: the keystroke when the event is a key; zero otherwise.
 * @return true for a key event; false for any other.
 * @par Threading Thread-safe.
 */
TB_API bool tb_keystroke_from_terminal(const tb_terminal_event *event, tb_keystroke *key);

/** @brief Name a result, for a log: "interrupted".
 * @param result Any value; one that is no result is named "unknown result".
 * @return A string with static storage duration; never NULL.
 * @par Threading Thread-safe. */
TB_API const char *tb_line_result_name(tb_line_result result);

#endif
