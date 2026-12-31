/* Keystrokes from a window's keys and text (badger/window_keys.h). */
#include "badger/window_keys.h"

#include "badger/assert.h"
#include "badger/utf8.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* The keys with a name of their own, and their keystrokes. */
typedef struct tb_window_keys_name
{
    tb_key key;
    tb_keystroke_key named;
} tb_window_keys_name;

static const tb_window_keys_name tb_window_keys_names[] = {
    {TB_KEY_ENTER, TB_KEYSTROKE_ENTER},
    {TB_KEY_TAB, TB_KEYSTROKE_TAB},
    {TB_KEY_BACKSPACE, TB_KEYSTROKE_BACKSPACE},
    {TB_KEY_ESCAPE, TB_KEYSTROKE_ESCAPE},
    {TB_KEY_UP, TB_KEYSTROKE_UP},
    {TB_KEY_DOWN, TB_KEYSTROKE_DOWN},
    {TB_KEY_LEFT, TB_KEYSTROKE_LEFT},
    {TB_KEY_RIGHT, TB_KEYSTROKE_RIGHT},
    {TB_KEY_HOME, TB_KEYSTROKE_HOME},
    {TB_KEY_END, TB_KEYSTROKE_END},
    {TB_KEY_PAGE_UP, TB_KEYSTROKE_PAGE_UP},
    {TB_KEY_PAGE_DOWN, TB_KEYSTROKE_PAGE_DOWN},
    {TB_KEY_INSERT, TB_KEYSTROKE_INSERT},
    {TB_KEY_DELETE, TB_KEYSTROKE_DELETE},
};

/* The keystroke of a key with a name of its own; false for any other. */
static bool tb_window_keys_named(tb_key key, tb_keystroke_key *named)
{
    if (key >= TB_KEY_F1 && key <= TB_KEY_F12)
    {
        *named = (tb_keystroke_key)(TB_KEYSTROKE_F1 + (int)(key - TB_KEY_F1));
        return true;
    }
    for (size_t index = 0; index < sizeof(tb_window_keys_names) / sizeof(tb_window_keys_names[0]);
         index++)
    {
        if (tb_window_keys_names[index].key == key)
        {
            *named = tb_window_keys_names[index].named;
            return true;
        }
    }
    return false;
}

/* The character a key types on an American layout, before Shift: what a
 * keystroke with Control, Alt or Super names it by. 0 for a key of none. */
static uint32_t tb_window_keys_character(tb_key key)
{
    if (key >= TB_KEY_A && key <= TB_KEY_Z)
    {
        return (uint32_t)'a' + (uint32_t)(key - TB_KEY_A);
    }
    if (key >= TB_KEY_0 && key <= TB_KEY_9)
    {
        return (uint32_t)'0' + (uint32_t)(key - TB_KEY_0);
    }
    if (key == TB_KEY_SPACE)
    {
        return (uint32_t)' ';
    }
    if (key == TB_KEY_GRAVE)
    {
        return (uint32_t)'`';
    }
    return 0;
}

/* A window's modifiers as a keystroke's, Shift among them. */
static uint32_t tb_window_keys_modifiers(uint32_t modifiers)
{
    uint32_t keystroke = 0;
    if ((modifiers & TB_MODIFIER_SHIFT) != 0)
    {
        keystroke |= TB_KEYSTROKE_SHIFT;
    }
    if ((modifiers & TB_MODIFIER_ALT) != 0)
    {
        keystroke |= TB_KEYSTROKE_ALT;
    }
    if ((modifiers & TB_MODIFIER_CONTROL) != 0)
    {
        keystroke |= TB_KEYSTROKE_CONTROL;
    }
    if ((modifiers & TB_MODIFIER_SUPER) != 0)
    {
        keystroke |= TB_KEYSTROKE_SUPER;
    }
    return keystroke;
}

bool tb_window_keys_down(tb_window_keys *keys, tb_key key, uint32_t modifiers,
                         tb_keystroke *keystroke)
{
    TB_ASSERT(keys != NULL && keystroke != NULL);
    *keystroke = TB_LITERAL(tb_keystroke) TB_ZERO;
    keys->skip_text = false;
    keys->text_modifiers = 0;

    tb_keystroke_key named = TB_KEYSTROKE_CHARACTER;
    if (tb_window_keys_named(key, &named))
    {
        *keystroke = TB_LITERAL(tb_keystroke){named, 0, tb_window_keys_modifiers(modifiers)};
        return true;
    }

    const bool control = (modifiers & TB_MODIFIER_CONTROL) != 0;
    const bool alt = (modifiers & TB_MODIFIER_ALT) != 0 && !keys->alt_types;
    const bool super = (modifiers & TB_MODIFIER_SUPER) != 0;
    const bool alt_graph = control && (modifiers & TB_MODIFIER_ALT) != 0 && !super;
    const uint32_t character = tb_window_keys_character(key);
    if (character == 0 || alt_graph || !(control || alt || super))
    {
        /* Its text says what it is. Alt as Meta goes with it, so that a
         * punctuation key the system types is `M-<`. */
        if (alt && !control && !super)
        {
            keys->text_modifiers = TB_KEYSTROKE_ALT;
        }
        return false;
    }

    uint32_t scalar = character;
    const bool shift = (modifiers & TB_MODIFIER_SHIFT) != 0;
    if (shift && !control && scalar >= 'a' && scalar <= 'z')
    {
        scalar = scalar - (uint32_t)'a' + (uint32_t)'A';
    }
    uint32_t held = tb_window_keys_modifiers(modifiers) & ~(uint32_t)TB_KEYSTROKE_SHIFT;
    if (keys->alt_types)
    {
        held &= ~(uint32_t)TB_KEYSTROKE_ALT;
    }
    *keystroke = TB_LITERAL(tb_keystroke){TB_KEYSTROKE_CHARACTER, scalar, held};
    keys->skip_text = true;
    return true;
}

size_t tb_window_keys_text(tb_window_keys *keys, tb_text text, tb_keystroke *keystrokes,
                           size_t capacity)
{
    TB_ASSERT(keys != NULL && (keystrokes != NULL || capacity == 0));
    const bool skip = keys->skip_text;
    const uint32_t modifiers = keys->text_modifiers;
    keys->skip_text = false;
    keys->text_modifiers = 0;
    if (skip)
    {
        return 0;
    }
    size_t count = 0;
    size_t offset = 0;
    while (offset < text.length && count < capacity)
    {
        uint32_t scalar = 0;
        size_t next = 0;
        if (!tb_utf8_decode(text.bytes, text.length, offset, &scalar, &next))
        {
            offset++;
            continue;
        }
        keystrokes[count] = TB_LITERAL(tb_keystroke){TB_KEYSTROKE_CHARACTER, scalar, modifiers};
        count++;
        offset = next;
    }
    return count;
}

size_t tb_window_keys_feed(tb_window_keys *keys, const tb_window_event *event,
                           tb_keystroke *keystrokes, size_t capacity)
{
    TB_ASSERT(keys != NULL && event != NULL && (keystrokes != NULL || capacity == 0));
    if (event->type == TB_WINDOW_EVENT_KEY_DOWN)
    {
        tb_keystroke keystroke = TB_ZERO;
        if (!tb_window_keys_down(keys, event->key, event->modifiers, &keystroke) || capacity == 0)
        {
            return 0;
        }
        keystrokes[0] = keystroke;
        return 1;
    }
    if (event->type == TB_WINDOW_EVENT_TEXT_INPUT)
    {
        return tb_window_keys_text(keys, tb_text_from_cstr(event->text), keystrokes, capacity);
    }
    if (event->type == TB_WINDOW_EVENT_FOCUS_LOST)
    {
        keys->skip_text = false;
        keys->text_modifiers = 0;
    }
    return 0;
}
