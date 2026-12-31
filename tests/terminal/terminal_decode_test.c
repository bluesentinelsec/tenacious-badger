/* The decoder of src/terminal, fed a byte at a time as a slow terminal
 * sends: an event comes exactly when its last byte does, and bytes that
 * start a sequence wait, until more come or they are flushed. */
#include "terminal/terminal_decode.h"

#include "badger/test.h"

typedef struct collected
{
    tb_terminal_event events[8];
    size_t count;
} collected;

static void collect(void *context, const tb_terminal_event *event)
{
    collected *into = (collected *)context;
    if (into->count < TB_TEST_COUNT_OF(into->events))
    {
        into->events[into->count] = *event;
        into->events[into->count].paste = NULL;
    }
    into->count++;
}

/* Each byte of a sequence but its last waits; the last gives the event. */
TB_TEST(terminal_decoder, an_event_comes_with_its_last_byte)
{
    static const char bytes[] = "\x1b[1;5D";
    tb_terminal_decoder decoder = TB_ZERO;
    collected got = TB_ZERO;

    tb_terminal_decoder_init(&decoder, NULL);
    for (size_t index = 0; index + 1 < sizeof(bytes) - 1; index++)
    {
        tb_terminal_decoder_feed(&decoder, bytes + index, 1, collect, &got);
        TB_TEST_EXPECT_UINT(got.count, ==, 0);
        TB_TEST_EXPECT(tb_terminal_decoder_waiting(&decoder));
    }
    tb_terminal_decoder_feed(&decoder, bytes + sizeof(bytes) - 2, 1, collect, &got);
    TB_TEST_EXPECT(!tb_terminal_decoder_waiting(&decoder));
    TB_TEST_REQUIRE_UINT(got.count, ==, 1);
    TB_TEST_EXPECT_INT(got.events[0].key, ==, TB_TERMINAL_KEY_LEFT);
    TB_TEST_EXPECT_UINT(got.events[0].modifiers, ==, TB_TERMINAL_MODIFIER_CONTROL);
    tb_terminal_decoder_release(&decoder);
}

/* A flush makes keys of what waits; with nothing waiting it does nothing. */
TB_TEST(terminal_decoder, a_flush_gives_what_waits_as_keys)
{
    tb_terminal_decoder decoder = TB_ZERO;
    collected got = TB_ZERO;

    tb_terminal_decoder_init(&decoder, NULL);
    tb_terminal_decoder_flush(&decoder, collect, &got);
    TB_TEST_EXPECT_UINT(got.count, ==, 0);
    tb_terminal_decoder_feed(&decoder, "\x1b", 1, collect, &got);
    TB_TEST_EXPECT_UINT(got.count, ==, 0);
    tb_terminal_decoder_flush(&decoder, collect, &got);
    TB_TEST_REQUIRE_UINT(got.count, ==, 1);
    TB_TEST_EXPECT_INT(got.events[0].key, ==, TB_TERMINAL_KEY_ESCAPE);
    TB_TEST_EXPECT(!tb_terminal_decoder_waiting(&decoder));
    tb_terminal_decoder_release(&decoder);
}

/* A paste does not wait to be flushed: it is not a sequence cut short, and
 * ends only with its end, or with the input. Bytes after its end, in the same
 * feed, are keys again. */
TB_TEST(terminal_decoder, a_paste_ends_with_its_end_or_the_input)
{
    tb_terminal_decoder decoder = TB_ZERO;
    collected got = TB_ZERO;

    tb_terminal_decoder_init(&decoder, NULL);
    tb_terminal_decoder_feed(&decoder, "\x1b[200~ab", 8, collect, &got);
    TB_TEST_EXPECT(!tb_terminal_decoder_waiting(&decoder));
    tb_terminal_decoder_flush(&decoder, collect, &got);
    TB_TEST_EXPECT_UINT(got.count, ==, 0);
    tb_terminal_decoder_feed(&decoder, "\x1b[201~x", 7, collect, &got);
    TB_TEST_REQUIRE_UINT(got.count, ==, 2);
    TB_TEST_EXPECT_INT(got.events[0].type, ==, TB_TERMINAL_EVENT_PASTE);
    TB_TEST_EXPECT_UINT(got.events[0].paste_length, ==, 2);
    TB_TEST_EXPECT_UINT(got.events[1].scalar, ==, 'x');
    tb_terminal_decoder_feed(&decoder, "\x1b[200~c", 7, collect, &got);
    tb_terminal_decoder_finish(&decoder, collect, &got);
    TB_TEST_REQUIRE_UINT(got.count, ==, 3);
    TB_TEST_EXPECT_UINT(got.events[2].paste_length, ==, 1);
    tb_terminal_decoder_release(&decoder);
}
