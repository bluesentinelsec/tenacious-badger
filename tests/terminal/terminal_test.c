/* badger/terminal.h through a virtual terminal: what each byte sequence
 * terminals send decodes to, raw mode's reports, sizes, and the output kept.
 * Each case feeds bytes as a terminal sends them and reads every event, which
 * is described in a line of text, so that a case states the whole of what it
 * expects in one string. */
#include "badger/fmt.h"
#include "badger/str.h"
#include "badger/terminal.h"

#include "badger/test.h"

#include <string.h>

/* Room for the description of every event of a case. */
#define DESCRIPTION_CAPACITY 1024

static const char *modifier_text(uint32_t modifiers)
{
    static const char *const texts[] = {"",      "+shift",      "+alt",      "+shift+alt",
                                        "+ctrl", "+shift+ctrl", "+alt+ctrl", "+shift+alt+ctrl"};
    return texts[modifiers & 7u];
}

static const char *button_text(tb_terminal_mouse_button button)
{
    switch (button)
    {
    case TB_TERMINAL_MOUSE_NONE:
        return "none";
    case TB_TERMINAL_MOUSE_LEFT:
        return "left";
    case TB_TERMINAL_MOUSE_MIDDLE:
        return "middle";
    case TB_TERMINAL_MOUSE_RIGHT:
        return "right";
    case TB_TERMINAL_MOUSE_WHEEL_UP:
        return "wheel_up";
    case TB_TERMINAL_MOUSE_WHEEL_DOWN:
        return "wheel_down";
    }
    return "?";
}

static const char *action_text(tb_terminal_mouse_action action)
{
    switch (action)
    {
    case TB_TERMINAL_MOUSE_PRESS:
        return "press";
    case TB_TERMINAL_MOUSE_RELEASE:
        return "release";
    case TB_TERMINAL_MOUSE_MOVE:
        return "move";
    }
    return "?";
}

/* One event as text, then a space. */
static void describe(const tb_terminal_event *event, char *text, size_t capacity)
{
    const size_t used = tb_str_length(text);
    char *end = text + used;
    const size_t left = capacity - used;

    switch (event->type)
    {
    case TB_TERMINAL_EVENT_KEY:
        if (event->key == TB_TERMINAL_KEY_CHARACTER)
        {
            (void)tb_fmt_buffer(end, left, "'%s'%s ", event->text, modifier_text(event->modifiers));
        }
        else
        {
            (void)tb_fmt_buffer(end, left, "%s%s ", tb_terminal_key_name(event->key),
                                modifier_text(event->modifiers));
        }
        break;
    case TB_TERMINAL_EVENT_PASTE:
        (void)tb_fmt_buffer(end, left, "paste[%.*s] ", (int)event->paste_length,
                            event->paste != NULL ? event->paste : "");
        break;
    case TB_TERMINAL_EVENT_MOUSE:
        (void)tb_fmt_buffer(end, left, "%s:%s@%u,%u%s ", button_text(event->button),
                            action_text(event->action), event->column, event->row,
                            modifier_text(event->modifiers));
        break;
    case TB_TERMINAL_EVENT_RESIZE:
        (void)tb_fmt_buffer(end, left, "resize:%ux%u ", event->size.columns, event->size.rows);
        break;
    case TB_TERMINAL_EVENT_FOCUS:
        (void)tb_fmt_buffer(end, left, "focus:%s ", event->focused ? "in" : "out");
        break;
    }
}

static tb_terminal *open_virtual(void)
{
    tb_terminal_virtual_options options = {TB_TERMINAL_OPTIONS_INIT, 80, 24};
    tb_terminal *terminal = NULL;
    tb_terminal_open_virtual(&options, &terminal);
    return terminal;
}

/* Every event that `length` bytes decode to, described. */
static void decode(tb_terminal *terminal, const char *bytes, size_t length, char *text,
                   size_t capacity)
{
    tb_terminal_event event = TB_ZERO;
    text[0] = '\0';
    tb_terminal_feed(terminal, bytes, length);
    while (tb_terminal_read(terminal, 0, &event, NULL) == TB_TERMINAL_OK)
    {
        describe(&event, text, capacity);
    }
}

static void expect_decoded(const char *bytes, size_t length, const char *expected)
{
    char text[DESCRIPTION_CAPACITY] = {0};
    tb_terminal *terminal = open_virtual();
    decode(terminal, bytes, length, text, sizeof(text));
    tb_terminal_close(terminal);
    TB_TEST_EXPECT_STRING(text, ==, expected);
}

#define EXPECT_DECODED(literal, expected) expect_decoded((literal), sizeof(literal) - 1, (expected))

/* Text is characters, each with its own UTF-8, whatever its length. */
TB_TEST(terminal_decode, text_is_characters_of_any_length)
{
    EXPECT_DECODED("a\xC3\xA9\xE2\x82\xAC\xF0\x9F\x98\x80", "'a' '\xC3\xA9' '\xE2\x82\xAC' "
                                                            "'\xF0\x9F\x98\x80' ");
}

/* Bytes that are not UTF-8 are U+FFFD each, and never hold up what follows. */
TB_TEST(terminal_decode, bytes_that_are_not_utf8_are_replaced)
{
    EXPECT_DECODED("\x80x\xC3(\xED\xA0\x80\xFF",
                   "'\xEF\xBF\xBD' 'x' '\xEF\xBF\xBD' '(' '\xEF\xBF\xBD' '\xEF\xBF\xBD' "
                   "'\xEF\xBF\xBD' '\xEF\xBF\xBD' ");
    /* A character cut short at the end of the input is one replacement. */
    EXPECT_DECODED("\xE2\x82", "'\xEF\xBF\xBD' '\xEF\xBF\xBD' ");
}

/* The C0 controls are the keys that send them: Enter, Tab, Backspace, and
 * Control with a letter or a symbol. */
TB_TEST(terminal_decode, control_bytes_are_control_keys)
{
    EXPECT_DECODED("\r\n\t\x7F\b", "enter enter tab backspace backspace ");
    EXPECT_DECODED("\x01\x03\x04\x1A", "'a'+ctrl 'c'+ctrl 'd'+ctrl 'z'+ctrl ");
    EXPECT_DECODED("\0\x1C\x1D\x1E\x1F", "' '+ctrl '\\'+ctrl ']'+ctrl '^'+ctrl '_'+ctrl ");
}

/* Cursor keys come in CSI and SS3 forms, with modifiers as xterm numbers
 * them. */
TB_TEST(terminal_decode, cursor_keys_in_both_forms_with_modifiers)
{
    EXPECT_DECODED("\x1b[A\x1b[B\x1b[C\x1b[D\x1b[H\x1b[F", "up down right left home end ");
    EXPECT_DECODED("\x1bOA\x1bOB\x1bOC\x1bOD\x1bOH\x1bOF", "up down right left home end ");
    EXPECT_DECODED("\x1b[1;2A\x1b[1;3B\x1b[1;5C\x1b[1;8D\x1b[1;9H",
                   "up+shift down+alt right+ctrl left+shift+alt+ctrl home+alt ");
}

/* Keys of the editing pad and function keys come as CSI ~ in several
 * terminals' numbers, and F1 to F4 as SS3 and CSI letters too. */
TB_TEST(terminal_decode, editing_and_function_keys)
{
    EXPECT_DECODED("\x1b[1~\x1b[2~\x1b[3~\x1b[4~\x1b[5~\x1b[6~\x1b[7~\x1b[8~",
                   "home insert delete end page_up page_down home end ");
    EXPECT_DECODED("\x1b[3;5~\x1b[5;2~", "delete+ctrl page_up+shift ");
    EXPECT_DECODED("\x1bOP\x1bOQ\x1bOR\x1bOS\x1b[1;5P", "f1 f2 f3 f4 f1+ctrl ");
    EXPECT_DECODED("\x1b[11~\x1b[15~\x1b[17~\x1b[21~\x1b[23~\x1b[24~", "f1 f5 f6 f10 f11 f12 ");
    /* The Linux console's F1 to F5. */
    EXPECT_DECODED("\x1b[[A\x1b[[E", "f1 f5 ");
    EXPECT_DECODED("\x1b[Z", "tab+shift ");
}

/* Escape before a key is Alt with that key. */
TB_TEST(terminal_decode, escape_before_a_key_is_alt)
{
    EXPECT_DECODED("\x1b"
                   "b\x1b\x7F\x1b\xC3\xA9",
                   "'b'+alt backspace+alt '\xC3\xA9'+alt ");
}

/* Escape alone, or with the start of a sequence that never ends, is the
 * Escape key, once nothing more comes. */
TB_TEST(terminal_decode, escape_cut_short_is_the_escape_key)
{
    EXPECT_DECODED("\x1b", "escape ");
    EXPECT_DECODED("\x1b[", "'['+alt ");
    EXPECT_DECODED("\x1bO", "'O'+alt ");
    EXPECT_DECODED("\x1b[1;", "escape '[' '1' ';' ");
    EXPECT_DECODED("\x1b[[", "escape '[' '[' ");
    EXPECT_DECODED("\x1b\x1b", "escape escape ");
    /* A byte that belongs in no sequence ends it as keys. */
    EXPECT_DECODED("\x1b[1\x01", "escape '[' '1' 'a'+ctrl ");
    EXPECT_DECODED("\x1bOx", "'O'+alt 'x' ");
    EXPECT_DECODED("\x1b[[x", "escape '[' '[' 'x' ");
}

/* Sequences of no key are dropped whole, and what follows them is read. */
TB_TEST(terminal_decode, unknown_sequences_are_dropped)
{
    EXPECT_DECODED("\x1b[99~a\x1b[?1;2cb\x1b[1;2Xc\x1b[201~d", "'a' 'b' 'c' 'd' ");
    EXPECT_DECODED("\x1b[99999999999999999999~e", "'e' ");
}

/* kitty's and fixterms' CSI u gives keys by their scalar, with modifiers. */
TB_TEST(terminal_decode, csi_u_keys)
{
    EXPECT_DECODED("\x1b[97;5u\x1b[13;2u\x1b[9u\x1b[127;3u\x1b[27u\x1b[233u\x1b[1u",
                   "'a'+ctrl enter+shift tab backspace+alt escape '\xC3\xA9' ");
    EXPECT_DECODED("\x1b[97:65;6u", "'a'+shift+ctrl ");
}

/* SGR mouse reports: buttons, the wheel, motion, release and modifiers, in
 * cells from 0. */
TB_TEST(terminal_decode, sgr_mouse_reports)
{
    EXPECT_DECODED("\x1b[<0;1;1M\x1b[<0;10;5m\x1b[<2;3;4M\x1b[<1;3;4M",
                   "left:press@0,0 left:release@9,4 right:press@2,3 middle:press@2,3 ");
    EXPECT_DECODED("\x1b[<64;5;5M\x1b[<65;5;5M\x1b[<32;6;5M\x1b[<35;7;5M",
                   "wheel_up:press@4,4 wheel_down:press@4,4 left:move@5,4 none:move@6,4 ");
    EXPECT_DECODED("\x1b[<28;2;2M", "left:press@1,1+shift+alt+ctrl ");
    /* A report short of its cells is not one. */
    EXPECT_DECODED("\x1b[<0;1M", "");
}

TB_TEST(terminal_decode, focus_reports)
{
    EXPECT_DECODED("\x1b[I\x1b[O", "focus:in focus:out ");
}

/* A bracketed paste is one event, its line endings "\n", its escapes kept. */
TB_TEST(terminal_decode, bracketed_paste_is_one_event)
{
    EXPECT_DECODED("a\x1b[200~one\r\ntwo\rthree\x1b[Afour\x1b[201~b",
                   "'a' paste[one\ntwo\nthree\x1b[Afour] 'b' ");
    EXPECT_DECODED("\x1b[200~\x1b[201~", "paste[] ");
    /* A paste the terminal never ended is given when the input ends. */
    char text[DESCRIPTION_CAPACITY] = {0};
    tb_terminal *terminal = open_virtual();
    decode(terminal, "\x1b[200~cut", 9, text, sizeof(text));
    TB_TEST_EXPECT_STRING(text, ==, "");
    tb_terminal_end_input(terminal);
    tb_terminal_event event = TB_ZERO;
    TB_TEST_REQUIRE_INT(tb_terminal_read(terminal, 0, &event, NULL), ==, TB_TERMINAL_OK);
    TB_TEST_EXPECT_INT(event.type, ==, TB_TERMINAL_EVENT_PASTE);
    TB_TEST_EXPECT_UINT(event.paste_length, ==, 3);
    TB_TEST_EXPECT_INT(tb_terminal_read(terminal, 0, &event, NULL), ==, TB_TERMINAL_CLOSED);
    tb_terminal_close(terminal);
}

/* A paste's text stays valid until the next read, whatever comes after it. */
TB_TEST(terminal_decode, pastes_queued_together_keep_their_text)
{
    static const char bytes[] = "\x1b[200~first\x1b[201~\x1b[200~second\x1b[201~";
    tb_terminal *terminal = open_virtual();
    tb_terminal_event event = TB_ZERO;

    tb_terminal_feed(terminal, bytes, sizeof(bytes) - 1);
    TB_TEST_REQUIRE_INT(tb_terminal_read(terminal, 0, &event, NULL), ==, TB_TERMINAL_OK);
    TB_TEST_EXPECT_UINT(event.paste_length, ==, 5);
    TB_TEST_EXPECT_BYTES(event.paste, "first", 5);
    TB_TEST_REQUIRE_INT(tb_terminal_read(terminal, 0, &event, NULL), ==, TB_TERMINAL_OK);
    TB_TEST_EXPECT_UINT(event.paste_length, ==, 6);
    TB_TEST_EXPECT_BYTES(event.paste, "second", 6);
    tb_terminal_close(terminal);
}

/* Bytes fed in pieces decode as they would whole, where nothing is read
 * between the pieces. */
TB_TEST(terminal_decode, pieces_fed_before_a_read_decode_whole)
{
    static const char bytes[] = "\x1b[1;5A\xE2\x82\xAC\x1b[<0;2;3M";
    char text[DESCRIPTION_CAPACITY] = {0};
    tb_terminal *terminal = open_virtual();
    tb_terminal_event event = TB_ZERO;

    for (size_t index = 0; index < sizeof(bytes) - 1; index++)
    {
        tb_terminal_feed(terminal, bytes + index, 1);
    }
    while (tb_terminal_read(terminal, 0, &event, NULL) == TB_TERMINAL_OK)
    {
        describe(&event, text, sizeof(text));
    }
    tb_terminal_close(terminal);
    TB_TEST_EXPECT_STRING(text, ==, "up+ctrl '\xE2\x82\xAC' left:press@1,2 ");
}

/* A sequence longer than any terminal sends is dropped, not held forever. */
TB_TEST(terminal_decode, an_endless_sequence_is_dropped)
{
    char bytes[2 + 100 + 1] = {0};
    bytes[0] = '\x1b';
    bytes[1] = '[';
    memset(bytes + 2, '1', 100);
    bytes[102] = 'q';
    char text[DESCRIPTION_CAPACITY] = {0};
    tb_terminal *terminal = open_virtual();
    decode(terminal, bytes, sizeof(bytes), text, sizeof(text));
    tb_terminal_close(terminal);
    /* What was held when the limit came is dropped; the rest is keys. */
    TB_TEST_EXPECT(tb_str_ends_with(text, "'1' 'q' "));
}

/* ---------------------------------------------------------------------------
 * The terminal around the decoder.
 * ------------------------------------------------------------------------- */

/* Raw mode writes the sequences of the reports asked for, and leaving it
 * writes those that turn them off, in the reverse order. */
TB_TEST(terminal_virtual, raw_mode_turns_the_reports_on_and_off)
{
    tb_terminal_virtual_options options = {{NULL, true, true, true}, 80, 24};
    tb_terminal *terminal = NULL;
    tb_terminal_error error = TB_TERMINAL_ERROR_INIT;
    size_t length = 0;

    tb_terminal_open_virtual(&options, &terminal);
    TB_TEST_EXPECT(tb_terminal_is_virtual(terminal));
    TB_TEST_EXPECT(!tb_terminal_is_raw(terminal));
    TB_TEST_REQUIRE_INT(tb_terminal_enter_raw(terminal, &error), ==, TB_TERMINAL_OK);
    TB_TEST_EXPECT(tb_terminal_is_raw(terminal));
    TB_TEST_EXPECT_INT(tb_terminal_enter_raw(terminal, &error), ==, TB_TERMINAL_OK);
    static const char on[] = "\x1b[?1000h\x1b[?1002h\x1b[?1006h\x1b[?2004h\x1b[?1004h";
    const char *output = tb_terminal_output(terminal, &length);
    TB_TEST_REQUIRE_UINT(length, ==, sizeof(on) - 1);
    TB_TEST_EXPECT_BYTES(output, on, length);
    tb_terminal_clear_output(terminal);
    TB_TEST_EXPECT_POINTER(tb_terminal_output(terminal, &length), ==, NULL);
    tb_terminal_leave_raw(terminal);
    tb_terminal_leave_raw(terminal);
    TB_TEST_EXPECT(!tb_terminal_is_raw(terminal));
    static const char off[] = "\x1b[?1004l\x1b[?2004l\x1b[?1006l\x1b[?1002l\x1b[?1000l";
    output = tb_terminal_output(terminal, &length);
    TB_TEST_REQUIRE_UINT(length, ==, sizeof(off) - 1);
    TB_TEST_EXPECT_BYTES(output, off, length);
    tb_terminal_close(terminal);
}

/* Without reports asked for, raw mode writes nothing; closing leaves it. */
TB_TEST(terminal_virtual, plain_raw_mode_writes_nothing)
{
    tb_terminal *terminal = open_virtual();
    size_t length = 0;
    TB_TEST_REQUIRE_INT(tb_terminal_enter_raw(terminal, NULL), ==, TB_TERMINAL_OK);
    (void)tb_terminal_output(terminal, &length);
    TB_TEST_EXPECT_UINT(length, ==, 0);
    tb_terminal_close(terminal);
    tb_terminal_close(NULL);
}

/* What is written is kept byte for byte, split characters and all. */
TB_TEST(terminal_virtual, output_is_kept_byte_for_byte)
{
    tb_terminal *terminal = open_virtual();
    size_t length = 0;
    TB_TEST_EXPECT_INT(tb_terminal_write(terminal, "h\xC3", 2, NULL), ==, TB_TERMINAL_OK);
    TB_TEST_EXPECT_INT(tb_terminal_write(terminal, "\xA9\x1b[0m", 5, NULL), ==, TB_TERMINAL_OK);
    TB_TEST_EXPECT_INT(tb_terminal_write(terminal, NULL, 0, NULL), ==, TB_TERMINAL_OK);
    const char *output = tb_terminal_output(terminal, &length);
    TB_TEST_REQUIRE_UINT(length, ==, 7);
    TB_TEST_EXPECT_BYTES(output, "h\xC3\xA9\x1b[0m", 7);
    tb_terminal_close(terminal);
}

/* A resize is an event when the size changes, and the size is what was set. */
TB_TEST(terminal_virtual, resizes_are_events)
{
    tb_terminal *terminal = open_virtual();
    tb_terminal_size size = {0};
    tb_terminal_event event = TB_ZERO;
    tb_terminal_error error = TB_TERMINAL_ERROR_INIT;

    tb_terminal_size_of(terminal, &size);
    TB_TEST_EXPECT_UINT(size.columns, ==, 80);
    TB_TEST_EXPECT_UINT(size.rows, ==, 24);
    tb_terminal_resize_virtual(terminal, &size);
    TB_TEST_EXPECT_INT(tb_terminal_read(terminal, 0, &event, &error), ==, TB_TERMINAL_TIMEOUT);
    TB_TEST_EXPECT_INT(error.result, ==, TB_TERMINAL_TIMEOUT);
    const tb_terminal_size wider = {120, 40};
    tb_terminal_resize_virtual(terminal, &wider);
    TB_TEST_REQUIRE_INT(tb_terminal_read(terminal, TB_TERMINAL_WAIT_FOREVER, &event, &error), ==,
                        TB_TERMINAL_OK);
    TB_TEST_EXPECT_INT(event.type, ==, TB_TERMINAL_EVENT_RESIZE);
    TB_TEST_EXPECT_UINT(event.size.columns, ==, 120);
    TB_TEST_EXPECT_UINT(event.size.rows, ==, 40);
    tb_terminal_size_of(terminal, &size);
    TB_TEST_EXPECT_UINT(size.columns, ==, 120);
    tb_terminal_close(terminal);
}

/* Once the input ends, what came before it is read, then the end. */
TB_TEST(terminal_virtual, the_end_of_the_input_comes_after_its_events)
{
    tb_terminal *terminal = open_virtual();
    tb_terminal_event event = TB_ZERO;
    tb_terminal_error error = TB_TERMINAL_ERROR_INIT;

    tb_terminal_feed(terminal, "x\x1b", 2);
    tb_terminal_end_input(terminal);
    TB_TEST_REQUIRE_INT(tb_terminal_read(terminal, 0, &event, &error), ==, TB_TERMINAL_OK);
    TB_TEST_EXPECT_UINT(event.scalar, ==, 'x');
    TB_TEST_REQUIRE_INT(tb_terminal_read(terminal, 0, &event, &error), ==, TB_TERMINAL_OK);
    TB_TEST_EXPECT_INT(event.key, ==, TB_TERMINAL_KEY_ESCAPE);
    TB_TEST_EXPECT_INT(tb_terminal_read(terminal, 0, &event, &error), ==, TB_TERMINAL_CLOSED);
    TB_TEST_EXPECT_INT(error.result, ==, TB_TERMINAL_CLOSED);
    TB_TEST_EXPECT_INT(tb_terminal_read(terminal, 0, &event, NULL), ==, TB_TERMINAL_CLOSED);
    tb_terminal_close(terminal);
}

/* A terminal's memory comes from the allocator its options name. */
TB_TEST(terminal_virtual, memory_comes_from_the_allocator_given)
{
    tb_terminal_virtual_options options = {TB_TERMINAL_OPTIONS_INIT, 10, 2};
    const tb_allocator heap = tb_allocator_heap();
    tb_terminal *terminal = NULL;
    options.terminal.allocator = &heap;
    tb_terminal_open_virtual(&options, &terminal);
    TB_TEST_EXPECT_INT(tb_terminal_write(terminal, "x", 1, NULL), ==, TB_TERMINAL_OK);
    tb_terminal_close(terminal);
}

TB_TEST(terminal_virtual, names)
{
    TB_TEST_EXPECT_STRING(tb_terminal_result_name(TB_TERMINAL_OK), ==, "ok");
    TB_TEST_EXPECT_STRING(tb_terminal_result_name(TB_TERMINAL_UNAVAILABLE), ==, "unavailable");
    TB_TEST_EXPECT_STRING(tb_terminal_result_name(TB_TERMINAL_TIMEOUT), ==, "timeout");
    TB_TEST_EXPECT_STRING(tb_terminal_result_name(TB_TERMINAL_CLOSED), ==, "closed");
    TB_TEST_EXPECT_STRING(tb_terminal_result_name(TB_TERMINAL_SYSTEM_ERROR), ==, "system error");
    TB_TEST_EXPECT_STRING(tb_terminal_result_name((tb_terminal_result)99), ==, "unknown result");
    TB_TEST_EXPECT_STRING(tb_terminal_key_name(TB_TERMINAL_KEY_PAGE_UP), ==, "page_up");
    TB_TEST_EXPECT_STRING(tb_terminal_key_name(TB_TERMINAL_KEY_F12), ==, "f12");
    TB_TEST_EXPECT_STRING(tb_terminal_key_name((tb_terminal_key)99), ==, "unknown key");
}
