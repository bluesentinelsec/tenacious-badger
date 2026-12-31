/* badger/window_keys.h: a window's key events and text made into the
 * keystrokes a keymap takes, each press once, so that a GUI is driven by the
 * same keymaps and edit actions as a terminal. Fed events as each system
 * sends them: a key down, then the text it typed, if any. */
#include "badger/str.h"
#include "badger/text_builder.h"
#include "badger/window_keys.h"

#include "badger/test.h"

#include <string.h>

/* What a run of events gave, written as keymap.h writes keystrokes. */
typedef struct pressed
{
    tb_keystroke keys[64];
    size_t count;
} pressed;

static void key_down(tb_window_keys *keys, pressed *out, tb_key key, uint32_t modifiers)
{
    tb_window_event event = TB_ZERO;
    event.type = TB_WINDOW_EVENT_KEY_DOWN;
    event.key = key;
    event.modifiers = modifiers;
    out->count += tb_window_keys_feed(keys, &event, out->keys + out->count,
                                      sizeof(out->keys) / sizeof(out->keys[0]) - out->count);
}

static void typed(tb_window_keys *keys, pressed *out, const char *text)
{
    tb_window_event event = TB_ZERO;
    event.type = TB_WINDOW_EVENT_TEXT_INPUT;
    const size_t length = tb_str_length(text);
    TB_TEST_REQUIRE(length < sizeof(event.text));
    memcpy(event.text, text, length + 1u);
    out->count += tb_window_keys_feed(keys, &event, out->keys + out->count,
                                      sizeof(out->keys) / sizeof(out->keys[0]) - out->count);
}

static void expect_keys(const pressed *out, const char *expected)
{
    tb_text_builder text = TB_TEXT_BUILDER_INIT;
    tb_keystroke_format(out->keys, out->count, &text);
    TB_TEST_EXPECT_STRING(tb_text_builder_text(&text).bytes, ==, expected);
    tb_text_builder_release(&text);
}

TB_TEST(window_keys, typed_text_is_characters_once_each)
{
    /* A letter, shifted or not, is a key down with no keystroke, then its
     * text: the character, with the case the layout gave it. */
    tb_window_keys keys = TB_WINDOW_KEYS_INIT;
    pressed out = TB_ZERO;
    key_down(&keys, &out, TB_KEY_H, 0);
    typed(&keys, &out, "h");
    key_down(&keys, &out, TB_KEY_I, TB_MODIFIER_SHIFT);
    typed(&keys, &out, "I");
    key_down(&keys, &out, TB_KEY_UNKNOWN, TB_MODIFIER_SHIFT);
    typed(&keys, &out, "<");
    key_down(&keys, &out, TB_KEY_SPACE, 0);
    typed(&keys, &out, " ");
    /* A dead key's accent and its letter come as one character. */
    typed(&keys, &out, "é");
    expect_keys(&out, "h I < Space é");
}

TB_TEST(window_keys, named_keys_keep_every_modifier)
{
    tb_window_keys keys = TB_WINDOW_KEYS_INIT;
    pressed out = TB_ZERO;
    key_down(&keys, &out, TB_KEY_ENTER, 0);
    key_down(&keys, &out, TB_KEY_ENTER, TB_MODIFIER_SHIFT);
    key_down(&keys, &out, TB_KEY_ENTER, TB_MODIFIER_ALT);
    key_down(&keys, &out, TB_KEY_LEFT, TB_MODIFIER_CONTROL);
    key_down(&keys, &out, TB_KEY_BACKSPACE, TB_MODIFIER_ALT);
    key_down(&keys, &out, TB_KEY_TAB, 0);
    key_down(&keys, &out, TB_KEY_F12, 0);
    key_down(&keys, &out, TB_KEY_DELETE, TB_MODIFIER_SUPER);
    expect_keys(&out, "Enter S-Enter M-Enter C-Left M-Backspace Tab F12 s-Delete");
    /* A modifier alone is no keystroke. */
    pressed alone = TB_ZERO;
    key_down(&keys, &alone, TB_KEY_LEFT_SHIFT, TB_MODIFIER_SHIFT);
    key_down(&keys, &alone, TB_KEY_LEFT_CONTROL, TB_MODIFIER_CONTROL);
    TB_TEST_EXPECT_UINT(alone.count, ==, 0);
}

TB_TEST(window_keys, control_alt_and_super_with_a_character)
{
    /* Control lower-cases a letter, as a terminal sends it; Alt as Meta
     * keeps Shift's case; and what the system typed for the press, as a Mac
     * types "ƒ" for Option+F, is not typed too. */
    tb_window_keys keys = TB_WINDOW_KEYS_INIT;
    pressed out = TB_ZERO;
    key_down(&keys, &out, TB_KEY_A, TB_MODIFIER_CONTROL);
    key_down(&keys, &out, TB_KEY_A, TB_MODIFIER_CONTROL | TB_MODIFIER_SHIFT);
    key_down(&keys, &out, TB_KEY_F, TB_MODIFIER_ALT);
    typed(&keys, &out, "ƒ");
    key_down(&keys, &out, TB_KEY_F, TB_MODIFIER_ALT | TB_MODIFIER_SHIFT);
    typed(&keys, &out, "Ï");
    key_down(&keys, &out, TB_KEY_V, TB_MODIFIER_SUPER);
    key_down(&keys, &out, TB_KEY_SPACE, TB_MODIFIER_CONTROL);
    key_down(&keys, &out, TB_KEY_3, TB_MODIFIER_ALT);
    expect_keys(&out, "C-a C-a M-f M-F s-v C-Space M-3");
    /* The skip is for that press alone: the next key's text is typed. */
    key_down(&keys, &out, TB_KEY_X, 0);
    typed(&keys, &out, "x");
    TB_TEST_EXPECT_UINT(out.keys[out.count - 1u].scalar, ==, 'x');
}

TB_TEST(window_keys, alt_graph_types_its_character)
{
    /* Control with Alt is AltGr, which types "@" on a German keyboard: the
     * text, and no keystroke of the key. */
    tb_window_keys keys = TB_WINDOW_KEYS_INIT;
    pressed out = TB_ZERO;
    key_down(&keys, &out, TB_KEY_Q, TB_MODIFIER_CONTROL | TB_MODIFIER_ALT);
    typed(&keys, &out, "@");
    expect_keys(&out, "@");
}

TB_TEST(window_keys, alt_as_meta_goes_with_a_punctuation_keys_text)
{
    /* A key #tb_key does not name, with Alt as Meta: X11 and Wayland type
     * "<" for Alt+Shift+comma, which is M-<, the start of the entry. */
    tb_window_keys keys = TB_WINDOW_KEYS_INIT;
    pressed out = TB_ZERO;
    key_down(&keys, &out, TB_KEY_UNKNOWN, TB_MODIFIER_ALT | TB_MODIFIER_SHIFT);
    typed(&keys, &out, "<");
    typed(&keys, &out, "a");
    expect_keys(&out, "M-< a");
}

TB_TEST(window_keys, alt_that_types_is_no_meta)
{
    /* With `alt_types`, Option+F types "ƒ", as a Mac's text fields do, and
     * Alt is a modifier only of a key with a name of its own. */
    tb_window_keys keys = TB_WINDOW_KEYS_INIT;
    keys.alt_types = true;
    pressed out = TB_ZERO;
    key_down(&keys, &out, TB_KEY_F, TB_MODIFIER_ALT);
    typed(&keys, &out, "ƒ");
    key_down(&keys, &out, TB_KEY_BACKSPACE, TB_MODIFIER_ALT);
    key_down(&keys, &out, TB_KEY_X, TB_MODIFIER_ALT | TB_MODIFIER_CONTROL | TB_MODIFIER_SUPER);
    expect_keys(&out, "ƒ M-Backspace C-s-x");
}

TB_TEST(window_keys, text_beyond_the_capacity_and_lost_focus)
{
    tb_window_keys keys = TB_WINDOW_KEYS_INIT;
    tb_keystroke two[2] = TB_ZERO;
    TB_TEST_EXPECT_UINT(tb_window_keys_text(&keys, TB_TEXT("abc"), two, 2), ==, 2);
    TB_TEST_EXPECT_UINT(two[1].scalar, ==, 'b');
    /* A byte that begins no character is skipped. */
    TB_TEST_EXPECT_UINT(tb_window_keys_text(&keys,
                                            TB_TEXT("\xff"
                                                    "d"),
                                            two, 2),
                        ==, 1);
    TB_TEST_EXPECT_UINT(two[0].scalar, ==, 'd');
    /* A press that was a keystroke, then the focus lost before its text:
     * the next window's text is typed. */
    tb_keystroke one = TB_ZERO;
    TB_TEST_REQUIRE(tb_window_keys_down(&keys, TB_KEY_K, TB_MODIFIER_CONTROL, &one));
    tb_window_event lost = TB_ZERO;
    lost.type = TB_WINDOW_EVENT_FOCUS_LOST;
    TB_TEST_EXPECT_UINT(tb_window_keys_feed(&keys, &lost, two, 2), ==, 0);
    TB_TEST_EXPECT_UINT(tb_window_keys_text(&keys, TB_TEXT("k"), two, 2), ==, 1);
    /* Other events give nothing. */
    tb_window_event moved = TB_ZERO;
    moved.type = TB_WINDOW_EVENT_MOUSE_MOVED;
    TB_TEST_EXPECT_UINT(tb_window_keys_feed(&keys, &moved, two, 2), ==, 0);
}
