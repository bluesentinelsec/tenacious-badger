/** @file edit_actions.h
 * @brief The standard actions of a line editor, and Emacs's keys for them:
 * an edit buffer, a line history and a completion driven by keys, for any
 * front end to draw.
 *
 * An **edit context** joins an edit buffer (badger/edit_buffer.h), and
 * optionally a line history (badger/line_history.h) and a completion
 * (badger/completion.h), and keeps what editing needs between keys: where
 * the history is being recalled, the line typed before it was, an
 * incremental search, and whether the last Tab completed anything.
 * tb_edit_actions_define() defines the standard actions in a keymap
 * (badger/keymap.h), each of which acts on a context, and
 * tb_edit_actions_bind_emacs() binds Emacs's keys to them.
 *
 * @code
 * tb_edit_context *context = NULL;
 * tb_edit_context_create(&(tb_edit_context_options){
 *     .buffer = buffer, .history = history, .completion = completion}, &context);
 * tb_keymap *keymap = NULL;
 * tb_keymap_create(NULL, &keymap);
 * tb_edit_actions_bind_emacs(keymap);
 *
 * tb_keymap_state state = TB_KEYMAP_STATE_INIT;
 * for (;;)
 * {
 *     const tb_keystroke key = next_key();
 *     const tb_edit_signal signal = tb_edit_context_key(context, keymap, &state, &key);
 *     if (signal == TB_EDIT_SIGNAL_ACCEPT)
 *     {
 *         run(tb_edit_buffer_text(buffer));
 *         (void)tb_line_history_add(history, tb_edit_buffer_text(buffer), 0);
 *         tb_edit_context_reset(context);
 *     }
 *     draw(context);
 * }
 * @endcode
 *
 * **Keys.** A key bound in the keymap runs its action. A key bound to
 * nothing types its character when it is one with neither Control, Alt nor
 * Super, in place of what is under the cursor in overwrite mode; any other
 * rings the bell. tb_keymap_write_help() lists what is bound.
 *
 * The actions, each with its keys; a semicolon parts the keys of one action from
 * the next's:
 *
 * - `forward-char`, `backward-char` (C-f, Right; C-b, Left): move a character.
 * - `forward-word`, `backward-word` (M-f, C-Right; M-b, C-Left): move a word.
 * - `beginning-of-line`, `end-of-line` (C-a, Home; C-e, End): move to the line's start or end.
 * - `beginning-of-buffer`, `end-of-buffer` (M-<, C-Home; M->, C-End): move to the text's start
 *   or end.
 * - `previous-line`, `next-line` (C-p, Up; C-n, Down): move a line; from the first or the last,
 *   recall the history.
 * - `previous-history`, `next-history` (M-p; M-n): recall the older or the newer entry.
 * - `backward-delete-char`, `delete-char` (Backspace, C-h; Delete): delete a character.
 * - `delete-char-or-end` (C-d): delete the character under the cursor; with no text, end the
 *   input.
 * - `kill-line`, `backward-kill-line` (C-k; C-u): kill to the line's end or start.
 * - `kill-word`, `backward-kill-word` (M-d; M-Backspace): kill a word forward or back.
 * - `unix-word-rubout` (C-w): kill back to a space.
 * - `yank`, `yank-pop` (C-y; M-y): paste the newest kill; replace it with an older one.
 * - `transpose-chars` (C-t): swap the characters before and under the cursor.
 * - `undo`, `redo` (C-_, C-x C-u; M-_): take an edit back; make it again.
 * - `overwrite-mode` (Insert): type over the text, or into it.
 * - `complete` (Tab): complete the word; a second Tab that completes nothing lists the
 *   candidates.
 * - `possible-completions` (M-?): list the candidates.
 * - `menu-complete`, `menu-complete-backward` ((unbound)): put each candidate in turn in place
 *   of the word.
 * - `reverse-search-history`, `forward-search-history` (C-r; C-s): search the history as the
 *   query is typed.
 * - `accept-line` (Enter): take the entry, or with an incomplete one, begin a new line.
 * - `newline` (M-Enter): begin a new line.
 * - `abort` (C-g): end a completion or a search, and ring.
 * - `clear-screen` (C-l): clear the screen.
 * - `interrupt` (C-c): abandon the entry.
 *
 * **Searching.** While a search is on, a character typed adds to its
 * query, Backspace takes its last step back, the search keys find the next
 * match, and Escape or `abort` ends it with the text as it was; any other
 * key takes the match into the buffer, its cursor where the query was, and
 * then does what it does. The buffer is not changed until then:
 * tb_edit_context_shown() gives what a front end draws meanwhile.
 *
 * **The history.** Recalling an entry copies it into the buffer, as one
 * step of undo. The text typed before the first recall is kept, and given
 * back past the newest entry. Changes to a recalled entry are not kept once
 * another is recalled.
 *
 * **Several lines.** With `multiline`, `accept-line` asks the options'
 * `is_complete` whether the text is a whole entry, as a REPL asks whether
 * an expression is finished, and begins a new line when it is not; Up and
 * Down move between the lines before they recall the history; and a paste
 * keeps its line breaks. Without it, a line break pasted is a space, and
 * `newline` rings.
 *
 * **Signals.** An action does not draw, write or end anything: it raises a
 * #tb_edit_signal, which tb_edit_context_key() returns, for the front end to
 * act on: take the entry, ring, list the candidates, clear the screen.
 *
 * **Layers.** This is the productivity layer of the editing primitives, and
 * every action is a call or a few to them. badger/line_editor.h is a
 * terminal's front end over it; a GUI's draws the same context.
 *
 * @par Threading
 * Externally synchronized: the caller serializes every call that names the
 * same context, its buffer, its history or its completion.
 */
#ifndef TB_EDIT_ACTIONS_H
#define TB_EDIT_ACTIONS_H

#include "badger/allocator.h"
#include "badger/api.h"
#include "badger/completion.h"
#include "badger/edit_buffer.h"
#include "badger/keymap.h"
#include "badger/line_history.h"
#include "badger/text.h"

#include <stdbool.h>
#include <stddef.h>

/** @brief An edit context. Made by tb_edit_context_create(); owned by the
 * caller; destroyed by tb_edit_context_destroy(). */
typedef struct tb_edit_context tb_edit_context;

/** @brief What a key asks of the front end. */
typedef enum tb_edit_signal
{
    TB_EDIT_SIGNAL_NONE,            /**< It was done: draw what changed. */
    TB_EDIT_SIGNAL_PENDING,         /**< It begins a sequence of keys: wait for the next. */
    TB_EDIT_SIGNAL_ACCEPT,          /**< The entry is taken: the buffer holds it. */
    TB_EDIT_SIGNAL_INTERRUPT,       /**< The entry is abandoned, as Ctrl+C does. */
    TB_EDIT_SIGNAL_END,             /**< The input is ended, as Ctrl+D with no text does. */
    TB_EDIT_SIGNAL_BELL,            /**< Nothing could be done: ring, or flash. */
    TB_EDIT_SIGNAL_CLEAR_SCREEN,    /**< Clear the screen, then draw. */
    TB_EDIT_SIGNAL_LIST_COMPLETIONS /**< Show the completion's candidates, then draw. */
} tb_edit_signal;

/**
 * @brief Say whether a text is a whole entry, for `accept-line` with
 * several lines: whether a REPL's expression is finished.
 * @param text The buffer's text; borrowed for the call.
 * @param user As the options gave it.
 * @return true to take it; false to begin a new line.
 */
typedef bool tb_edit_complete_function(tb_text text, void *user);

/** @brief How to make an edit context. */
typedef struct tb_edit_context_options
{
    /** Where the context gets its memory; NULL for the heap. Copied. */
    const tb_allocator *allocator;
    /** The buffer edited; required, borrowed: it outlives the context. */
    tb_edit_buffer *buffer;
    /** The history recalled and searched; NULL for none. Borrowed. */
    tb_line_history *history;
    /** The completion Tab uses; NULL for none. Borrowed. */
    tb_completion *completion;
    /** Edit an entry of several lines, as the file's comment says. */
    bool multiline;
    /** With `multiline`, whether Enter takes the entry; NULL for always. */
    tb_edit_complete_function *is_complete;
    void *is_complete_user; /**< Given to `is_complete`. */
} tb_edit_context_options;

/**
 * @brief Make an edit context over a buffer, recalling the newest entry
 * first.
 * @param options Required: its buffer given. Copied.
 * @param[out] context Required: the context, the caller's to destroy with
 * tb_edit_context_destroy(). Never NULL.
 * @par Errors Running out of memory ends the process.
 * @par Threading Thread-safe; each call makes its own context.
 */
TB_API void tb_edit_context_create(const tb_edit_context_options *options,
                                   tb_edit_context **context);

/**
 * @brief Destroy a context. Its buffer, history and completion are the
 * caller's, and are left.
 * @param context NULL is accepted and does nothing.
 */
TB_API void tb_edit_context_destroy(tb_edit_context *context);

/**
 * @brief Begin a new entry: the buffer emptied and its undo forgotten, the
 * history's recall and any search or completion ended.
 * @param context Required.
 */
TB_API void tb_edit_context_reset(tb_edit_context *context);

/**
 * @brief Handle a key: feed it to a keymap and run the action it completes,
 * or type it, or handle it as a search's, as the file's comment says.
 * @param context Required.
 * @param keymap Required: one whose actions are the standard ones, or act on a context.
 * @param state Required: the stream's, as tb_keymap_feed() takes it.
 * @param key Required.
 * @return What the front end is to do.
 */
TB_API tb_edit_signal tb_edit_context_key(tb_edit_context *context, const tb_keymap *keymap,
                                          tb_keymap_state *state, const tb_keystroke *key);

/**
 * @brief Insert pasted text at the cursor, as one step of undo: line breaks
 * kept with `multiline` and spaces without it, other control characters
 * spaces, and bytes that are not UTF-8 U+FFFD. A search under way first
 * takes its match into the buffer, as a key it does not use does.
 * @param context Required.
 * @param text The paste; borrowed for the call.
 * @return #TB_EDIT_SIGNAL_NONE; #TB_EDIT_SIGNAL_BELL when the buffer would be too long, with
 * nothing inserted.
 */
TB_API tb_edit_signal tb_edit_context_paste(tb_edit_context *context, tb_text text);

/**
 * @brief Raise a signal, from an action: what tb_edit_context_key() is to
 * return. A custom action that takes the entry raises
 * #TB_EDIT_SIGNAL_ACCEPT.
 * @param context Required.
 * @param signal What to raise; a later one in the same key replaces it.
 */
TB_API void tb_edit_context_signal(tb_edit_context *context, tb_edit_signal signal);

/**
 * @brief The buffer a context edits: for a custom action, which is given
 * the context.
 * @param context Required.
 * @return The buffer the options gave, borrowed. Never NULL.
 */
TB_API tb_edit_buffer *tb_edit_context_buffer(const tb_edit_context *context);

/**
 * @brief What a front end draws: the buffer and its cursor, or while a
 * search has a match, the matching entry and where the query is in it.
 * @param context Required.
 * @param[out] text Required: a view, of the buffer or the history, valid until the next call
 * that changes either.
 * @param[out] cursor Required: a byte offset of `text`.
 */
TB_API void tb_edit_context_shown(const tb_edit_context *context, tb_text *text, size_t *cursor);

/**
 * @brief The search under way.
 * @param context Required.
 * @return The context's search, borrowed until the context is destroyed, while one is on;
 * NULL when none is.
 */
TB_API const tb_line_search *tb_edit_context_search(const tb_edit_context *context);

/**
 * @brief Which entry of the history is recalled.
 * @param context Required.
 * @return Its index; the history's count while the new entry is edited, and 0 with no history.
 */
TB_API size_t tb_edit_context_history_index(const tb_edit_context *context);

/**
 * @brief Whether typing replaces what is under the cursor.
 * @param context Required.
 * @return true in overwrite mode.
 */
TB_API bool tb_edit_context_is_overwriting(const tb_edit_context *context);

/**
 * @brief Define every standard action in a keymap, each acting on the
 * #tb_edit_context it is invoked with; an action of the same name is
 * replaced.
 * @param keymap Required.
 * @par Threading Externally synchronized with the keymap's other calls.
 */
TB_API void tb_edit_actions_define(tb_keymap *keymap);

/**
 * @brief Define the standard actions, and bind Emacs's keys to them as the
 * file's table says, rebinding those keys.
 * @param keymap Required; with no binding that conflicts with one of these.
 * @par Threading Externally synchronized with the keymap's other calls.
 */
TB_API void tb_edit_actions_bind_emacs(tb_keymap *keymap);

/** @brief Name a signal, for a log: "list completions".
 * @param signal Any value; one that is no signal is named "unknown signal".
 * @return A string with static storage duration; never NULL.
 * @par Threading Thread-safe. */
TB_API const char *tb_edit_signal_name(tb_edit_signal signal);

#endif
