/** @file window_keys.h
 * @brief Keystrokes from a window: its key events and the text it types
 * made into the #tb_keystroke values a keymap takes, as
 * tb_keystroke_from_terminal() makes them of a terminal's keys, so that a
 * GUI's line editor, a GUI REPL and a terminal's are driven by the same
 * keymaps and edit actions (badger/edit_actions.h).
 *
 * A window reports a press twice: a key event that names the key where it
 * is on the keyboard, with the modifiers held, and the text the system
 * makes of it by the layout, dead keys included. Neither alone is a
 * keystroke: the key does not say which character a layout types, and the
 * text does not say that Control or Alt was held. A #tb_window_keys takes
 * both, in the order they come, and gives each press once:
 *
 * - **A key with a name of its own** (Enter, Tab, Backspace, Escape, the
 *   arrows, Home, End, Page Up and Down, Insert, Delete, F1 to F12) is that
 *   keystroke, with every modifier held: `S-Enter`, `C-Left`, `M-Backspace`.
 * - **A letter, a digit, Space or the grave key with Control, Alt or Super**
 *   is that character with those modifiers: `C-a`, `M-f`, `s-v`. A letter is
 *   lower case with Control, as a terminal sends it, and upper case with
 *   Shift otherwise: `M-F`. The text the system makes of the same press,
 *   such as "ƒ" for Option+F on a Mac, is then not typed too.
 * - **Any other press is its text**: a character keystroke for each
 *   character typed, with no modifier. Shift is in the character.
 *
 * **Alt, or Option on a Mac, is Meta** by default, as in a terminal set to
 * use it so and in Emacs: Option+F is `M-f` and not "ƒ". With
 * `alt_types` it types what the system makes of it instead, and only Alt
 * with a key of a name of its own is a keystroke. A punctuation key with
 * Alt as Meta is its text with Alt: `M-<` where the system types "<" for
 * it, as X11 and Wayland do.
 *
 * **Control with Alt is AltGr** on Windows, and on Linux where a layout
 * says so: a character key with both, and without Super, types its text,
 * such as "@" on a German keyboard, and is no keystroke.
 *
 * **What a window cannot say.** #tb_key names the keys of letters, digits
 * and few others: Control with a punctuation key, such as `C-_` and `C-/`,
 * comes from no window as a keystroke, and a keymap for a window binds
 * such an action to another key as well (`C-x C-u` is undo too).
 *
 * @code
 * tb_window_keys keys = TB_WINDOW_KEYS_INIT;
 * tb_keystroke pressed[TB_WINDOW_KEYS_MOST] = {0};
 * while (tb_window_system_poll(system, &event))
 * {
 *     const size_t count = tb_window_keys_feed(&keys, &event, pressed, TB_WINDOW_KEYS_MOST);
 *     for (size_t index = 0; index < count; index++)
 *     {
 *         (void)tb_edit_context_key(context, keymap, &state, &pressed[index]);
 *     }
 * }
 * @endcode
 *
 * **Layers.** A primitive, as tb_keystroke_from_terminal() is: it reports
 * keystrokes and acts on nothing. Its productivity counterpart is a widget
 * that edits by a keymap and takes its keys through it: the Ruby REPL's
 * view (badger/ruby_repl_view.h).
 *
 * @par Threading
 * A #tb_window_keys is a value of one stream of events, used by one thread
 * at a time; the functions are otherwise thread-safe.
 */
#ifndef TB_WINDOW_KEYS_H
#define TB_WINDOW_KEYS_H

#include "badger/api.h"
#include "badger/keymap.h"
#include "badger/text.h"
#include "badger/window.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** @brief The most keystrokes one window event gives: the characters of a
 * text event, which holds at most #TB_WINDOW_TEXT_CAPACITY bytes. */
#define TB_WINDOW_KEYS_MOST TB_WINDOW_TEXT_CAPACITY

/** @brief What one stream of a window's events has shown of the press under
 * way, and how Alt is taken. Zero-initialize with #TB_WINDOW_KEYS_INIT,
 * then set `alt_types` when Alt is to type. */
typedef struct tb_window_keys
{
    /** Alt, Option on a Mac, types the characters the system makes of it,
     * and is Meta only with a key of a name of its own. false makes it Meta. */
    bool alt_types;
    /** The text of the last key down is not typed: that key was a keystroke. */
    bool skip_text;
    /** The modifiers of the last key down that was not a keystroke, given
     * to its text when Alt is Meta: what makes `M-<` of a punctuation key. */
    uint32_t text_modifiers;
} tb_window_keys;

/** @brief Keys with nothing under way, and Alt as Meta. */
#define TB_WINDOW_KEYS_INIT {false, false, 0u}

/**
 * @brief The keystroke of a key that went down, or repeats, as the file's
 * comment says.
 * @param keys Required: the stream's.
 * @param key The key, as a window or a GUI's #TB_GUI_EVENT_KEY names it.
 * @param modifiers The #tb_modifier bits held.
 * @param[out] keystroke Required: the keystroke when there is one; zero otherwise.
 * @return true when the press is a keystroke; false when its text is to come, or it is a
 * modifier alone or a key no keystroke names.
 */
TB_API bool tb_window_keys_down(tb_window_keys *keys, tb_key key, uint32_t modifiers,
                                tb_keystroke *keystroke);

/**
 * @brief The keystrokes of text a window typed: one character each, with no
 * modifier, unless the key that typed it was a keystroke already.
 * @param keys Required: the stream's.
 * @param text UTF-8, as a window's #TB_WINDOW_EVENT_TEXT_INPUT or a GUI's
 * #TB_GUI_EVENT_TEXT holds it; borrowed for the call. A byte that begins no
 * character is skipped.
 * @param[out] keystrokes Required unless `capacity` is 0.
 * @param capacity How many `keystrokes` holds; characters past it are dropped.
 * @return How many were written.
 */
TB_API size_t tb_window_keys_text(tb_window_keys *keys, tb_text text, tb_keystroke *keystrokes,
                                  size_t capacity);

/**
 * @brief The keystrokes of a window event: tb_window_keys_down() for a key
 * down, tb_window_keys_text() for text, and none for any other; the loss of
 * the focus forgets the press under way.
 * @param keys Required: the stream's.
 * @param event Required.
 * @param[out] keystrokes Required unless `capacity` is 0;
 * #TB_WINDOW_KEYS_MOST always holds them.
 * @param capacity How many `keystrokes` holds.
 * @return How many were written.
 */
TB_API size_t tb_window_keys_feed(tb_window_keys *keys, const tb_window_event *event,
                                  tb_keystroke *keystrokes, size_t capacity);

#endif
