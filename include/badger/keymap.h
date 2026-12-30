/** @file keymap.h
 * @brief Keystrokes and keymaps: keys as values, sequences of them bound to
 * named actions, and the resolving of keys as they come.
 *
 * A **keystroke** is a key pressed with its modifiers, whatever sent it: a
 * terminal, a window or a test. A **keymap** binds sequences of up to
 * #TB_KEYMAP_SEQUENCE_MAX keystrokes, such as `C-x C-s`, to **actions**: a
 * name, a description and a function. Keys are fed to a keymap one at a
 * time, with a #tb_keymap_state that holds a sequence begun but not
 * finished; a key that completes a binding names its action, a key that
 * begins one waits, and a key that does neither is given back.
 *
 * @code
 * tb_keymap *keymap = NULL;
 * tb_keymap_create(NULL, &keymap);
 * (void)tb_keymap_define(keymap, &(tb_keymap_action){
 *     .name = "save", .description = "Save the file.", .function = save});
 * (void)tb_keymap_bind_text(keymap, "C-x C-s", "save", NULL);
 *
 * tb_keymap_state state = TB_KEYMAP_STATE_INIT;
 * tb_keymap_match match = {0};
 * if (tb_keymap_feed(keymap, &state, &keystroke, &match) == TB_KEYMAP_BOUND)
 * {
 *     tb_keymap_invoke(&match, editor);
 * }
 * @endcode
 *
 * **The text of keys.** A keystroke is written as its modifiers, each
 * followed by '-', then its key: `C-` Control, `M-` Alt (Meta), `S-` Shift
 * and `s-` Super (Command or the Windows key), in any order, then one
 * character or one of the names `Enter`, `Tab`, `Backspace`, `Escape`,
 * `Space`, `Up`, `Down`, `Left`, `Right`, `Home`, `End`, `PageUp`,
 * `PageDown`, `Insert`, `Delete` and `F1` to `F12`. A sequence is keystrokes
 * apart by spaces: `C-x C-s`, `M-Backspace`, `C-Left`. A character is a
 * key as typed, so Shift is never written with one: `A`, not `S-a`, and a
 * character with Control is the letter in lower case, as terminals send
 * it.
 *
 * **Conflicts.** A key that begins a binding cannot also be one, or a
 * keymap could not tell, when the key came, whether to act or to wait:
 * binding `C-x` while `C-x C-s` is bound, or the reverse, is refused with
 * #TB_KEYMAP_CONFLICT, which names the binding in the way. A sequence bound
 * already is rebound: its new action replaces the old.
 *
 * **Changes while it runs.** Actions are defined, replaced and undefined,
 * and sequences bound and unbound, at any time; a state that is part way
 * through a sequence goes on against the keymap as it is when the next key
 * comes. That is how a program's keys are rebound, and an action's code
 * reloaded, while it runs.
 *
 * **Discovery.** A keymap lists its actions and its bindings, so that a
 * help screen, or "what can I press?", is built from them;
 * tb_keymap_write_help() writes one.
 *
 * **Layers.** These are primitives. badger/edit_actions.h defines the
 * standard actions of a line editor and binds Emacs's keys to them, and
 * badger/line_editor.h uses that keymap in a terminal.
 *
 * @par Threading
 * Externally synchronized: the caller serializes every call that names the
 * same keymap, and those that change it with any that read it. A
 * #tb_keymap_state belongs to the thread that feeds it. The keystroke
 * functions are thread-safe.
 */
#ifndef TB_KEYMAP_H
#define TB_KEYMAP_H

#include "badger/allocator.h"
#include "badger/api.h"
#include "badger/language.h"
#include "badger/text.h"
#include "badger/text_builder.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** @brief The most keystrokes a bound sequence has. */
#define TB_KEYMAP_SEQUENCE_MAX 4u

/** @brief Which key, of a keystroke. */
typedef enum tb_keystroke_key
{
    /** A character: the keystroke's `scalar`. */
    TB_KEYSTROKE_CHARACTER,
    TB_KEYSTROKE_ENTER,     /**< Enter or Return. */
    TB_KEYSTROKE_TAB,       /**< Tab. */
    TB_KEYSTROKE_BACKSPACE, /**< Backspace. */
    TB_KEYSTROKE_ESCAPE,    /**< Escape. */
    TB_KEYSTROKE_UP,        /**< The up arrow. */
    TB_KEYSTROKE_DOWN,      /**< The down arrow. */
    TB_KEYSTROKE_LEFT,      /**< The left arrow. */
    TB_KEYSTROKE_RIGHT,     /**< The right arrow. */
    TB_KEYSTROKE_HOME,      /**< Home. */
    TB_KEYSTROKE_END,       /**< End. */
    TB_KEYSTROKE_PAGE_UP,   /**< Page Up. */
    TB_KEYSTROKE_PAGE_DOWN, /**< Page Down. */
    TB_KEYSTROKE_INSERT,    /**< Insert. */
    TB_KEYSTROKE_DELETE,    /**< Delete, forward. */
    TB_KEYSTROKE_F1,        /**< F1; F2 to F12 follow in order. */
    TB_KEYSTROKE_F2,        /**< F2. */
    TB_KEYSTROKE_F3,        /**< F3. */
    TB_KEYSTROKE_F4,        /**< F4. */
    TB_KEYSTROKE_F5,        /**< F5. */
    TB_KEYSTROKE_F6,        /**< F6. */
    TB_KEYSTROKE_F7,        /**< F7. */
    TB_KEYSTROKE_F8,        /**< F8. */
    TB_KEYSTROKE_F9,        /**< F9. */
    TB_KEYSTROKE_F10,       /**< F10. */
    TB_KEYSTROKE_F11,       /**< F11. */
    TB_KEYSTROKE_F12        /**< F12. */
} tb_keystroke_key;

/** @brief Modifier keys held, as bits of a keystroke's `modifiers`. */
typedef enum tb_keystroke_modifier
{
    TB_KEYSTROKE_SHIFT = 1u << 0,   /**< Shift: never with a character, which is typed shifted. */
    TB_KEYSTROKE_ALT = 1u << 1,     /**< Alt, or Meta. */
    TB_KEYSTROKE_CONTROL = 1u << 2, /**< Control. */
    TB_KEYSTROKE_SUPER = 1u << 3    /**< Super: Command on a Mac, the Windows key elsewhere. */
} tb_keystroke_modifier;

/** @brief A key pressed with its modifiers. Compare two with
 * tb_keystroke_equal(), which knows which members count. */
typedef struct tb_keystroke
{
    tb_keystroke_key key; /**< Which key. */
    /** For #TB_KEYSTROKE_CHARACTER: the Unicode scalar, lower case for a
     * letter with Control. 0 for other keys. */
    uint32_t scalar;
    uint32_t modifiers; /**< #tb_keystroke_modifier bits. */
} tb_keystroke;

/** @brief A keystroke of a character, as an expression: `TB_KEYSTROKE_CHAR('a', 0)`. */
#define TB_KEYSTROKE_CHAR(scalar, modifiers)                                                       \
    (TB_LITERAL(tb_keystroke){TB_KEYSTROKE_CHARACTER, (uint32_t)(scalar), (uint32_t)(modifiers)})

/** @brief A keystroke of a named key, as an expression: `TB_KEYSTROKE_KEY(TB_KEYSTROKE_UP, 0)`. */
#define TB_KEYSTROKE_KEY(key, modifiers) (TB_LITERAL(tb_keystroke){(key), 0, (uint32_t)(modifiers)})

/** @brief A keymap. Made by tb_keymap_create(); owned by the caller;
 * destroyed by tb_keymap_destroy(). */
typedef struct tb_keymap tb_keymap;

/**
 * @brief What an action does.
 * @param target What the keys were fed for, as tb_keymap_invoke() was given
 * it: an editor, a widget, a game.
 * @param keys The sequence that invoked it; valid for the call.
 * @param count How many keystrokes it has.
 * @param user As the action was defined with.
 */
typedef void tb_keymap_function(void *target, const tb_keystroke *keys, size_t count, void *user);

/** @brief An action: what a binding names. */
typedef struct tb_keymap_action
{
    /** Its name: lower-case letters, digits and '-', as "forward-word";
     * copied when defined. */
    const char *name;
    /** What it does, a sentence for a help screen; NULL for none. Copied
     * when defined. */
    const char *description;
    tb_keymap_function *function; /**< What it does; required. */
    void *user;                   /**< Given to `function`; borrowed. */
} tb_keymap_action;

/** @brief What a keymap function came to. */
typedef enum tb_keymap_result
{
    TB_KEYMAP_OK,             /**< Done. */
    TB_KEYMAP_INVALID_NAME,   /**< An action's name is empty, or not lower-case letters, digits
                                 and '-'. */
    TB_KEYMAP_UNKNOWN_ACTION, /**< No action of that name is defined. */
    TB_KEYMAP_INVALID_KEYS,   /**< A sequence is empty, longer than #TB_KEYMAP_SEQUENCE_MAX, or
                                 its text could not be read. */
    TB_KEYMAP_CONFLICT        /**< A binding begins the sequence, or the sequence begins one. */
} tb_keymap_result;

/** @brief What a function that binds says of why it did not. */
typedef struct tb_keymap_error
{
    tb_keymap_result result; /**< As the function returned. */
    /** For #TB_KEYMAP_INVALID_KEYS from text: the byte the text goes wrong at. */
    size_t offset;
    /** For #TB_KEYMAP_CONFLICT: the binding in the way. */
    tb_keystroke conflict[TB_KEYMAP_SEQUENCE_MAX];
    size_t conflict_count; /**< Keystrokes of `conflict`. */
} tb_keymap_error;

/** @brief A binding, as a keymap lists it. */
typedef struct tb_keymap_binding
{
    tb_keystroke keys[TB_KEYMAP_SEQUENCE_MAX]; /**< Its sequence. */
    size_t count;                              /**< Keystrokes of `keys`. */
    const tb_keymap_action *action;            /**< What it names; the keymap's. */
} tb_keymap_binding;

/** @brief A sequence fed so far. Zero-initialize with
 * #TB_KEYMAP_STATE_INIT. A value: one for each stream of keys. */
typedef struct tb_keymap_state
{
    tb_keystroke keys[TB_KEYMAP_SEQUENCE_MAX]; /**< The keystrokes that wait. */
    size_t count;                              /**< How many wait; 0 when none. */
} tb_keymap_state;

/** @brief A state with nothing waiting. */
#define TB_KEYMAP_STATE_INIT {{{TB_KEYSTROKE_CHARACTER, 0, 0}}, 0}

/** @brief What a key fed to a keymap came to. */
typedef enum tb_keymap_outcome
{
    TB_KEYMAP_PENDING, /**< It begins a binding, or continues one: more keys are awaited. */
    TB_KEYMAP_BOUND,   /**< It completes a binding: the match names the action. */
    TB_KEYMAP_UNBOUND  /**< It is bound to nothing, nor begins anything bound: the match holds
                          the keys, for the caller to type or to refuse. */
} tb_keymap_outcome;

/** @brief What tb_keymap_feed() found. */
typedef struct tb_keymap_match
{
    tb_keymap_outcome outcome; /**< As returned. */
    /** For #TB_KEYMAP_BOUND: the action, the keymap's, valid until it next
     * changes. NULL otherwise. */
    const tb_keymap_action *action;
    tb_keystroke keys[TB_KEYMAP_SEQUENCE_MAX]; /**< The keys it was, when not pending. */
    size_t count;                              /**< Keystrokes of `keys`. */
} tb_keymap_match;

/** @brief How to make a keymap. Zero-initialize; every zero is a sound
 * choice. */
typedef struct tb_keymap_options
{
    /** Where the keymap gets its memory; NULL for the heap. Copied. */
    const tb_allocator *allocator;
} tb_keymap_options;

/**
 * @brief Whether two keystrokes are the same key: the same key, the same
 * modifiers, and for a character the same scalar. Shift with a character
 * is not counted, since the character says it.
 * @param left Required. @param right Required.
 * @return true when they are the same.
 * @par Threading Thread-safe.
 */
TB_API bool tb_keystroke_equal(const tb_keystroke *left, const tb_keystroke *right);

/**
 * @brief Read a sequence of keystrokes from its text, as the file's comment
 * writes them: "C-x C-s".
 * @param text The text; UTF-8, borrowed for the call.
 * @param[out] keys Where to put them; required unless `capacity` is 0.
 * @param capacity How many `keys` holds.
 * @param[out] count Required: how many were read; 0 on failure.
 * @param[out] error_offset Optional: on failure, the byte the text goes wrong at.
 * @return true when the whole text is keystrokes, at least one and at most `capacity`; false
 * for an unknown name or modifier, a modifier with no key, Shift with a character, an empty
 * text, or more keystrokes than `capacity`.
 * @par Threading Thread-safe.
 */
TB_API bool tb_keystroke_parse(tb_text text, tb_keystroke *keys, size_t capacity, size_t *count,
                               size_t *error_offset);

/**
 * @brief Write a sequence of keystrokes as text, as tb_keystroke_parse()
 * reads it: "C-x C-s".
 * @param keys The keystrokes; required unless `count` is 0.
 * @param count How many.
 * @param output Required: initialized; the text is added to its end.
 * @par Threading Thread-safe.
 */
TB_API void tb_keystroke_format(const tb_keystroke *keys, size_t count, tb_text_builder *output);

/**
 * @brief Make an empty keymap: no actions, no bindings.
 * @param options NULL for all zero. Copied.
 * @param[out] keymap Required: the keymap, the caller's to destroy with
 * tb_keymap_destroy(). Never NULL.
 * @par Errors Running out of memory ends the process.
 * @par Threading Thread-safe; each call makes its own keymap.
 */
TB_API void tb_keymap_create(const tb_keymap_options *options, tb_keymap **keymap);

/**
 * @brief Destroy a keymap, its actions and its bindings.
 * @param keymap NULL is accepted and does nothing.
 */
TB_API void tb_keymap_destroy(tb_keymap *keymap);

/**
 * @brief Define an action, or replace the one of the same name, whose
 * bindings then name the new one.
 * @param keymap Required.
 * @param action Required: its name and description copied, its function and user kept.
 * @return #TB_KEYMAP_OK; #TB_KEYMAP_INVALID_NAME, with nothing changed.
 */
TB_API tb_keymap_result tb_keymap_define(tb_keymap *keymap, const tb_keymap_action *action);

/**
 * @brief Undefine an action, and unbind every sequence bound to it.
 * @param keymap Required.
 * @param name The action's name; required.
 * @return true when it was defined.
 */
TB_API bool tb_keymap_undefine(tb_keymap *keymap, const char *name);

/**
 * @brief Find an action by name.
 * @param keymap Required.
 * @param name Required.
 * @return The keymap's action, valid until the keymap next changes; NULL when none is
 * defined.
 */
TB_API const tb_keymap_action *tb_keymap_find(const tb_keymap *keymap, const char *name);

/**
 * @brief How many actions are defined.
 * @param keymap Required.
 * @return The count.
 */
TB_API size_t tb_keymap_action_count(const tb_keymap *keymap);

/**
 * @brief An action, in the order they were first defined.
 * @param keymap Required.
 * @param index Less than tb_keymap_action_count().
 * @return The keymap's action, valid until the keymap next changes. Never NULL.
 */
TB_API const tb_keymap_action *tb_keymap_action_at(const tb_keymap *keymap, size_t index);

/**
 * @brief Bind a sequence to an action, or rebind it.
 * @param keymap Required.
 * @param keys The sequence; required. Copied.
 * @param count From 1 to #TB_KEYMAP_SEQUENCE_MAX.
 * @param action The name of a defined action; required.
 * @param[out] error Optional: why it was not bound.
 * @return #TB_KEYMAP_OK; #TB_KEYMAP_INVALID_KEYS, #TB_KEYMAP_UNKNOWN_ACTION or
 * #TB_KEYMAP_CONFLICT, with nothing changed.
 */
TB_API tb_keymap_result tb_keymap_bind(tb_keymap *keymap, const tb_keystroke *keys, size_t count,
                                       const char *action, tb_keymap_error *error);

/**
 * @brief Bind a sequence written as text: tb_keystroke_parse() and
 * tb_keymap_bind() in one call.
 * @param keymap Required.
 * @param keys The sequence's text, terminated; required: "C-x C-s".
 * @param action The name of a defined action; required.
 * @param[out] error Optional: why it was not bound, and for text that could
 * not be read, where.
 * @return As tb_keymap_bind() returns; #TB_KEYMAP_INVALID_KEYS for text that could not be read.
 */
TB_API tb_keymap_result tb_keymap_bind_text(tb_keymap *keymap, const char *keys, const char *action,
                                            tb_keymap_error *error);

/**
 * @brief Unbind a sequence.
 * @param keymap Required.
 * @param keys The sequence; required.
 * @param count Keystrokes of `keys`.
 * @return true when it was bound.
 */
TB_API bool tb_keymap_unbind(tb_keymap *keymap, const tb_keystroke *keys, size_t count);

/**
 * @brief How many sequences are bound.
 * @param keymap Required.
 * @return The count.
 */
TB_API size_t tb_keymap_binding_count(const tb_keymap *keymap);

/**
 * @brief A binding, in the order the sequences were first bound.
 * @param keymap Required.
 * @param index Less than tb_keymap_binding_count().
 * @param[out] binding Required: the binding; its action the keymap's, valid until the keymap
 * next changes.
 */
TB_API void tb_keymap_binding_at(const tb_keymap *keymap, size_t index, tb_keymap_binding *binding);

/**
 * @brief The action a whole sequence is bound to.
 * @param keymap Required.
 * @param keys The sequence; required unless `count` is 0.
 * @param count Keystrokes of `keys`.
 * @return The keymap's action, valid until the keymap next changes; NULL when the sequence is
 * not bound.
 */
TB_API const tb_keymap_action *tb_keymap_lookup(const tb_keymap *keymap, const tb_keystroke *keys,
                                                size_t count);

/**
 * @brief Feed a key: resolve it, with what the state holds, against the
 * keymap as it is now.
 *
 * On #TB_KEYMAP_PENDING the state keeps the keys; on anything else it is
 * emptied, and the match holds them.
 *
 * @param keymap Required.
 * @param state Required: the stream's.
 * @param key Required: the key that came.
 * @param[out] match Required: what it came to.
 * @return As said in #tb_keymap_outcome.
 */
TB_API tb_keymap_outcome tb_keymap_feed(const tb_keymap *keymap, tb_keymap_state *state,
                                        const tb_keystroke *key, tb_keymap_match *match);

/**
 * @brief Call the action a match found.
 * @param match Required: from tb_keymap_feed(), #TB_KEYMAP_BOUND, with its keymap unchanged
 * since.
 * @param target Given to the action's function.
 */
TB_API void tb_keymap_invoke(const tb_keymap_match *match, void *target);

/**
 * @brief Write a help listing: for each action that is bound, the
 * sequences bound to it, its name and its description, a line each, in the
 * order the actions were defined. The productivity layer over
 * tb_keymap_action_at() and tb_keymap_binding_at().
 * @param keymap Required.
 * @param output Required: initialized; the text is added to its end.
 */
TB_API void tb_keymap_write_help(const tb_keymap *keymap, tb_text_builder *output);

/** @brief Name a result, for a log: "conflict".
 * @param result Any value; one that is no result is named "unknown result".
 * @return A string with static storage duration; never NULL.
 * @par Threading Thread-safe. */
TB_API const char *tb_keymap_result_name(tb_keymap_result result);

#endif
