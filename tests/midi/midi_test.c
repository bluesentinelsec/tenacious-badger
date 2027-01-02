/* MIDI 1.0 messages, from bytes and to them. */
#include "badger/midi.h"

#include "badger/test.h"

#include "badger/language.h"

#include <string.h>

typedef struct heard_messages
{
    tb_midi_message messages[32];
    size_t count;
} heard_messages;

/* Feed bytes, each at a time one later, and keep the messages. */
static heard_messages parse(tb_midi_parser *parser, const uint8_t *bytes, size_t length)
{
    heard_messages heard = TB_ZERO;
    for (size_t index = 0; index < length; index++)
    {
        if (tb_midi_parser_take(parser, bytes[index], 100 + index, &heard.messages[heard.count]) &&
            heard.count < 31)
        {
            heard.count++;
        }
    }
    return heard;
}

TB_TEST(midi, every_message_is_written_and_read_back)
{
    static const uint8_t own[] = {0x7D, 1, 2, 3};
    static const tb_midi_message messages[] = {
        {.kind = TB_MIDI_NOTE_OFF, .channel = 3, .number = 60, .value = 64},
        {.kind = TB_MIDI_NOTE_ON, .channel = 15, .number = 127, .value = 1},
        {.kind = TB_MIDI_KEY_PRESSURE, .channel = 1, .number = 5, .value = 100},
        {.kind = TB_MIDI_CONTROL, .channel = 2, .number = 74, .value = 127},
        {.kind = TB_MIDI_PROGRAM, .channel = 9, .number = 33},
        {.kind = TB_MIDI_CHANNEL_PRESSURE, .channel = 4, .value = 77},
        {.kind = TB_MIDI_BEND, .channel = 5, .value = 16383},
        {.kind = TB_MIDI_SYSTEM_EXCLUSIVE, .bytes = own, .length = sizeof(own)},
        {.kind = TB_MIDI_TIME_CODE, .value = 0x35},
        {.kind = TB_MIDI_SONG_POSITION, .value = 9000},
        {.kind = TB_MIDI_SONG_SELECT, .number = 7},
        {.kind = TB_MIDI_TUNE_REQUEST},
        {.kind = TB_MIDI_CLOCK},
        {.kind = TB_MIDI_START},
        {.kind = TB_MIDI_CONTINUE},
        {.kind = TB_MIDI_STOP},
        {.kind = TB_MIDI_ACTIVE_SENSING},
        {.kind = TB_MIDI_RESET},
    };
    TB_TEST_EXPECT_UINT(TB_TEST_COUNT_OF(messages), ==, (size_t)TB_MIDI_RESET + 1);
    for (size_t index = 0; index < TB_TEST_COUNT_OF(messages); index++)
    {
        uint8_t bytes[16] = {0};
        tb_midi_parser parser = TB_ZERO;
        const tb_midi_message *const sent = &messages[index];
        const size_t length = tb_midi_encode(sent, bytes, sizeof(bytes));
        const heard_messages heard = parse(&parser, bytes, length);
        TB_TEST_CONTEXT("%s", tb_midi_kind_name(sent->kind));
        TB_TEST_REQUIRE(heard.count == 1);
        TB_TEST_EXPECT_INT(heard.messages[0].kind, ==, sent->kind);
        TB_TEST_EXPECT_UINT(heard.messages[0].channel, ==, sent->channel);
        TB_TEST_EXPECT_UINT(heard.messages[0].number, ==, sent->number);
        TB_TEST_EXPECT_UINT(heard.messages[0].value, ==, sent->value);
        TB_TEST_EXPECT_UINT(heard.messages[0].time, ==, 100);
        TB_TEST_REQUIRE(heard.messages[0].length == sent->length);
        TB_TEST_EXPECT(sent->length == 0 ||
                       memcmp(heard.messages[0].bytes, sent->bytes, sent->length) == 0);
        TB_TEST_EXPECT_UINT(tb_midi_encode(sent, bytes, length - 1), ==, 0);
    }
    TB_TEST_EXPECT_STRING(tb_midi_kind_name((tb_midi_kind)99), ==, "unknown");
}

TB_TEST(midi, a_first_byte_need_not_be_sent_again)
{
    static const uint8_t bytes[] = {0x91, 60, 100, 62, 90, 0xF8, 64, 0xFE, 80, 0x81, 60, 0};
    tb_midi_parser parser = TB_ZERO;
    const heard_messages heard = parse(&parser, bytes, sizeof(bytes));
    TB_TEST_REQUIRE(heard.count == 6);
    TB_TEST_EXPECT_UINT(heard.messages[1].number, ==, 62);
    TB_TEST_EXPECT_UINT(heard.messages[1].channel, ==, 1);
    TB_TEST_EXPECT_UINT(heard.messages[1].time, ==, 103);
    TB_TEST_EXPECT_INT(heard.messages[2].kind, ==, TB_MIDI_CLOCK);
    /* What keeps time comes between the bytes of a note, and the note is still whole. */
    TB_TEST_EXPECT_INT(heard.messages[3].kind, ==, TB_MIDI_ACTIVE_SENSING);
    TB_TEST_EXPECT_UINT(heard.messages[4].number, ==, 64);
    TB_TEST_EXPECT_UINT(heard.messages[4].value, ==, 80);
    TB_TEST_EXPECT_INT(heard.messages[5].kind, ==, TB_MIDI_NOTE_OFF);
}

TB_TEST(midi, what_is_cut_short_or_unknown_is_left_out)
{
    /* Data of nothing; half a note; a byte that means nothing; a song position, after which data
     * is of nothing; a maker's message cut short; and then a note. */
    static const uint8_t bytes[] = {1, 2, 0x90, 60,   0xF4, 5,    6,  0xF2, 1,
                                    2, 3, 4,    0xF0, 1,    0x90, 61, 100,  0xF7};
    tb_midi_parser parser = TB_ZERO;
    const heard_messages heard = parse(&parser, bytes, sizeof(bytes));
    TB_TEST_REQUIRE(heard.count == 2);
    TB_TEST_EXPECT_INT(heard.messages[0].kind, ==, TB_MIDI_SONG_POSITION);
    TB_TEST_EXPECT_UINT(heard.messages[1].number, ==, 61);
}

TB_TEST(midi, a_makers_message_that_is_too_long_is_left_out)
{
    tb_midi_parser parser = TB_ZERO;
    tb_midi_message message = TB_ZERO;
    for (size_t pass = 0; pass < 2; pass++)
    {
        const size_t length = TB_MIDI_MOST_EXCLUSIVE + pass;
        bool is_heard = false;
        (void)tb_midi_parser_take(&parser, 0xF0, 0, &message);
        for (size_t index = 0; index < length; index++)
        {
            is_heard = is_heard || tb_midi_parser_take(&parser, 1, 0, &message);
        }
        TB_TEST_EXPECT(!is_heard);
        TB_TEST_EXPECT((tb_midi_parser_take(&parser, 0xF7, 0, &message)) == (pass == 0));
    }
}

TB_TEST(midi, any_bytes_are_taken)
{
    uint32_t state = 7;
    tb_midi_parser parser = TB_ZERO;
    size_t count = 0;
    for (size_t index = 0; index < 200000; index++)
    {
        tb_midi_message message = TB_ZERO;
        state = state * 1664525u + 1013904223u;
        if (tb_midi_parser_take(&parser, (uint8_t)(state >> 17), index, &message))
        {
            TB_TEST_EXPECT(message.channel < 16 && message.number < 128 && message.value < 16384);
            count++;
        }
    }
    TB_TEST_EXPECT(count > 1000);
}

TB_TEST(midi, a_reset_is_a_new_beginning)
{
    static const uint8_t bytes[] = {0x90, 60, 0xFF, 100, 61, 100, 0x90, 62, 100};
    tb_midi_parser parser = TB_ZERO;
    const heard_messages heard = parse(&parser, bytes, sizeof(bytes));
    TB_TEST_REQUIRE(heard.count == 2);
    TB_TEST_EXPECT_INT(heard.messages[0].kind, ==, TB_MIDI_RESET);
    TB_TEST_EXPECT_UINT(heard.messages[1].number, ==, 62);
}
