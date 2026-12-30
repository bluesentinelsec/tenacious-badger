/* A recording in a file is how a bug report replays, and how a test of a
 * game's rules is kept. A file that replays other actions than were
 * recorded, or one that was cut short or made for another game and is
 * replayed anyway, is worse than none: these cases record, save, load and
 * replay to the same actions, and check that every damaged or mismatched
 * file is refused with its reason. */
#include "badger/input.h"

#include "badger/checksum.h"
#include "badger/memory.h"
#include "badger/stream.h"

#include "badger/test.h"

#include <string.h>

#define TICK (1.0 / 60.0)

enum
{
    TICKS = 240
};

/* What a game reads of its input in a tick. */
typedef struct seen
{
    bool jumped;
    bool held;
    float move;
} seen;

static tb_input *make_input(size_t players)
{
    static const tb_input_key jump[] = {TB_INPUT_KEY_SPACE, TB_INPUT_KEY_GAMEPAD_FACE_SOUTH};
    static const tb_input_key left[] = {TB_INPUT_KEY_LEFT};
    static const tb_input_key right[] = {TB_INPUT_KEY_RIGHT, TB_INPUT_KEY_GAMEPAD_LEFT_STICK_X};
    tb_input *const input =
        tb_input_create(TB_TEMPORARY(tb_input_options, .player_count = players));

    tb_input_map_action(input, "jump", jump, 2);
    tb_input_map_axis(input, "move", left, 1, right, 2);
    tb_input_assign_device(input, TB_INPUT_DEVICE_GAMEPAD(0), 0);
    return input;
}

static seen see(tb_input *input)
{
    const seen now = {.jumped = tb_input_pressed(input, 0, "jump"),
                      .held = tb_input_down(input, 0, "jump"),
                      .move = tb_input_value_of(input, 0, "move").x};

    return now;
}

/* A player's hands for a tick: keys, a button and a stick, by the tick's
 * number alone. */
static void play(tb_input *input, size_t tick)
{
    const tb_input_value down = {1.0f, 0.0f, 0.0f};
    const tb_input_value up = {0.0f, 0.0f, 0.0f};

    if (tick % 37 == 5)
    {
        tb_input_feed_key(input, TB_INPUT_DEVICE_KEYBOARD, TB_INPUT_KEY_SPACE, down);
    }
    if (tick % 37 == 9)
    {
        tb_input_feed_key(input, TB_INPUT_DEVICE_KEYBOARD, TB_INPUT_KEY_SPACE, up);
    }
    if (tick % 50 == 10)
    {
        tb_input_feed_key(input, TB_INPUT_DEVICE_KEYBOARD, TB_INPUT_KEY_RIGHT, down);
    }
    if (tick % 50 == 30)
    {
        tb_input_feed_key(input, TB_INPUT_DEVICE_KEYBOARD, TB_INPUT_KEY_RIGHT, up);
        tb_input_feed_key(input, TB_INPUT_DEVICE_KEYBOARD, TB_INPUT_KEY_LEFT, down);
    }
    if (tick % 50 == 45)
    {
        tb_input_feed_key(input, TB_INPUT_DEVICE_KEYBOARD, TB_INPUT_KEY_LEFT, up);
    }
    if (tick % 11 == 0)
    {
        /* A tap within one tick, which must not be lost. */
        tb_input_feed_key(input, TB_INPUT_DEVICE_GAMEPAD(0), TB_INPUT_KEY_GAMEPAD_FACE_SOUTH, down);
        tb_input_feed_key(input, TB_INPUT_DEVICE_GAMEPAD(0), TB_INPUT_KEY_GAMEPAD_FACE_SOUTH, up);
    }
    if (tick >= 100 && tick < 140)
    {
        tb_input_feed_key(input, TB_INPUT_DEVICE_GAMEPAD(0), TB_INPUT_KEY_GAMEPAD_LEFT_STICK_X,
                          TB_LITERAL(tb_input_value){(float)(tick - 100) / 40.0f, 0.0f, 0.0f});
    }
    if (tick == 140)
    {
        tb_input_feed_key(input, TB_INPUT_DEVICE_GAMEPAD(0), TB_INPUT_KEY_GAMEPAD_LEFT_STICK_X, up);
    }
}

/* Record TICKS ticks of play into a recording, and what was seen. */
static tb_input_recording *record(seen *saw)
{
    tb_input *const input = make_input(1);
    tb_input_recording *const recording = tb_input_recording_create();

    tb_input_record(input, recording);
    for (size_t tick = 0; tick < TICKS; tick++)
    {
        play(input, tick);
        tb_input_tick(input, TICK);
        saw[tick] = see(input);
    }
    tb_input_record(input, NULL);
    tb_input_destroy(input);
    return recording;
}

/* A recording's file, in memory the caller frees. */
static uint8_t *save(const tb_input_recording *recording, size_t *length)
{
    tb_stream stream = {0};

    tb_stream_open_buffer(NULL, &stream);
    TB_TEST_REQUIRE_UINT(tb_input_recording_save(recording, &stream), ==, TB_INPUT_RECORDING_OK);
    const unsigned char *const bytes = tb_stream_buffer_bytes(&stream, length);
    uint8_t *const copy = (uint8_t *)tb_malloc(*length);
    memcpy(copy, bytes, *length);
    (void)tb_stream_close(&stream);
    return copy;
}

static tb_input_recording_result load(const uint8_t *bytes, size_t length,
                                      tb_input_recording **recording)
{
    tb_stream stream = {0};

    tb_stream_open_memory(bytes, length, NULL, &stream);
    const tb_input_recording_result result = tb_input_recording_load(&stream, recording);
    (void)tb_stream_close(&stream);
    return result;
}

/* Record, save, load, replay: the same actions, tick for tick. */
TB_TEST(input_recording, a_saved_recording_replays_to_the_same_actions)
{
    static seen saw[TICKS];
    tb_input_recording *const recording = record(saw);
    tb_input_recording *loaded = NULL;
    tb_input_recording_info info = {0};
    size_t length = 0;
    size_t jumps = 0;

    uint8_t *const bytes = save(recording, &length);
    TB_TEST_REQUIRE_UINT(load(bytes, length, &loaded), ==, TB_INPUT_RECORDING_OK);
    tb_input_recording_info_of(loaded, &info);
    TB_TEST_EXPECT_UINT(info.tick_count, ==, TICKS);
    TB_TEST_EXPECT_UINT(info.player_count, ==, 1);
    TB_TEST_EXPECT_FLOAT(info.tick_seconds, ==, TICK);
    TB_TEST_EXPECT_UINT(tb_input_recording_tick_count(loaded), ==, TICKS);

    tb_input *const replayed = make_input(1);
    TB_TEST_EXPECT_HEX(info.definitions, ==, tb_input_fingerprint(replayed));
    TB_TEST_REQUIRE_UINT(tb_input_recording_check(loaded, replayed, TICK), ==,
                         TB_INPUT_RECORDING_OK);
    for (size_t tick = 0; tick < TICKS; tick++)
    {
        tb_input_replay_tick(replayed, loaded, tick);
        const seen now = see(replayed);

        TB_TEST_CONTEXT("tick %zu", tick);
        TB_TEST_EXPECT(now.jumped == saw[tick].jumped);
        TB_TEST_EXPECT(now.held == saw[tick].held);
        TB_TEST_EXPECT_FLOAT(now.move, ==, saw[tick].move);
        jumps += now.jumped ? 1u : 0u;
    }
    /* The play did something to replay: taps, holds, and the stick's ramp. */
    TB_TEST_EXPECT_UINT(jumps, >, 20);

    /* A recording writes the same bytes each time, and what was loaded
     * writes them again. */
    size_t again_length = 0;
    uint8_t *const again = save(loaded, &again_length);
    TB_TEST_REQUIRE_UINT(again_length, ==, length);
    TB_TEST_EXPECT_BYTES(again, bytes, length);
    tb_free(again);
    tb_free(bytes);
    tb_input_destroy(replayed);
    tb_input_recording_destroy(loaded);
    tb_input_recording_destroy(recording);
}

/* The file's layout is fixed, whatever machine wrote it: its first bytes,
 * its size by its counts, and the fingerprint of a known input. */
TB_TEST(input_recording, the_file_is_the_same_on_every_machine)
{
    tb_input *const input = make_input(1);
    tb_input_recording *const recording = tb_input_recording_create();
    size_t length = 0;

    tb_input_record(input, recording);
    tb_input_feed_key(input, TB_INPUT_DEVICE_KEYBOARD, TB_INPUT_KEY_SPACE,
                      TB_LITERAL(tb_input_value){1.0f, 0.0f, 0.0f});
    tb_input_tick(input, 0.25);
    tb_input_tick(input, 0.25);
    tb_input_record(input, NULL);
    uint8_t *const bytes = save(recording, &length);
    /* A header of 44 bytes, two ticks of 39, one key of 15, a checksum of 4. */
    TB_TEST_REQUIRE_UINT(length, ==, 44 + 2 * 39 + 15 + 4);
    TB_TEST_EXPECT_BYTES(bytes, "TBIR\x01\x00\x00\x00\x01\x00\x00\x00", 12);
    /* The ticks' length, 0.25, as a double's bits from the lowest byte. */
    TB_TEST_EXPECT_BYTES(bytes + 20, "\x00\x00\x00\x00\x00\x00\xd0\x3f", 8);
    TB_TEST_EXPECT_BYTES(bytes + 28, "\x02\x00\x00\x00\x00\x00\x00\x00", 8);
    TB_TEST_EXPECT_BYTES(bytes + 36, "\x01\x00\x00\x00\x00\x00\x00\x00", 8);
    TB_TEST_EXPECT_HEX(tb_input_fingerprint(input), ==, 0xC73DD51C8F76DF79u);
    tb_free(bytes);
    tb_input_recording_destroy(recording);
    tb_input_destroy(input);
}

/* Write a number into a file's bytes, lowest byte first. */
static void poke(uint8_t *bytes, size_t offset, uint64_t value, size_t size)
{
    for (size_t index = 0; index < size; index++)
    {
        bytes[offset + index] = (uint8_t)(value >> (index * 8u));
    }
}

/* Make a changed file's checksum right again, so that only what it holds
 * can refuse it. */
static void seal(uint8_t *bytes, size_t length)
{
    poke(bytes, length - 4, tb_crc32(bytes, length - 4), 4);
}

/* A file cut short at any length, changed anywhere, of another version, or
 * not a recording at all is refused, with the reason, and gives nothing. */
TB_TEST(input_recording, a_damaged_file_is_refused_with_its_reason)
{
    static seen saw[TICKS];
    tb_input_recording *const recording = record(saw);
    tb_input_recording *loaded = (tb_input_recording *)saw;
    size_t length = 0;
    uint8_t *const bytes = save(recording, &length);
    uint8_t *const changed = (uint8_t *)tb_malloc(length);

    /* Cut short: in the header, after it, in the ticks, and by one byte. */
    const size_t cuts[] = {0, 3, 43, 44, 45, length / 2, length - 5, length - 1};
    for (size_t index = 0; index < TB_TEST_COUNT_OF(cuts); index++)
    {
        TB_TEST_CONTEXT("cut at %zu of %zu", cuts[index], length);
        loaded = (tb_input_recording *)saw;
        TB_TEST_EXPECT_UINT(load(bytes, cuts[index], &loaded), ==, TB_INPUT_RECORDING_TRUNCATED);
        TB_TEST_EXPECT_POINTER(loaded, ==, NULL);
    }

    /* Not a recording. */
    memcpy(changed, bytes, length);
    changed[0] = 'X';
    TB_TEST_EXPECT_UINT(load(changed, length, &loaded), ==, TB_INPUT_RECORDING_INVALID);
    TB_TEST_EXPECT_POINTER(loaded, ==, NULL);

    /* A version from the future, even with its checksum right. */
    memcpy(changed, bytes, length);
    poke(changed, 4, 2, 4);
    seal(changed, length);
    TB_TEST_EXPECT_UINT(load(changed, length, &loaded), ==, TB_INPUT_RECORDING_UNSUPPORTED);
    TB_TEST_EXPECT_POINTER(loaded, ==, NULL);

    /* One bit changed, anywhere: the checksum catches it. */
    const size_t flips[] = {8, 12, 20, 50, length / 2, length - 6, length - 1};
    for (size_t index = 0; index < TB_TEST_COUNT_OF(flips); index++)
    {
        TB_TEST_CONTEXT("a bit of byte %zu", flips[index]);
        memcpy(changed, bytes, length);
        changed[flips[index]] ^= 0x10u;
        TB_TEST_EXPECT_UINT(load(changed, length, &loaded), ==, TB_INPUT_RECORDING_CORRUPT);
        TB_TEST_EXPECT_POINTER(loaded, ==, NULL);
    }

    /* Counts no file holds, and counts that ask for more than is there. */
    memcpy(changed, bytes, length);
    poke(changed, 28, (uint64_t)1 << 40, 8);
    TB_TEST_EXPECT_UINT(load(changed, length, &loaded), ==, TB_INPUT_RECORDING_TOO_LARGE);
    memcpy(changed, bytes, length);
    poke(changed, 28, TICKS + 1, 8);
    TB_TEST_EXPECT_UINT(load(changed, length, &loaded), ==, TB_INPUT_RECORDING_TRUNCATED);

    /* Sealed again, what it holds still refuses it: more players than an
     * input has, a key that is none, a player the recording has not, and
     * ticks whose keys do not add up. */
    memcpy(changed, bytes, length);
    poke(changed, 8, 200, 4);
    seal(changed, length);
    TB_TEST_EXPECT_UINT(load(changed, length, &loaded), ==, TB_INPUT_RECORDING_CORRUPT);
    const size_t first_key = 44 + (size_t)TICKS * 39;
    memcpy(changed, bytes, length);
    poke(changed, first_key + 1, 0xffff, 2);
    seal(changed, length);
    TB_TEST_EXPECT_UINT(load(changed, length, &loaded), ==, TB_INPUT_RECORDING_CORRUPT);
    memcpy(changed, bytes, length);
    poke(changed, first_key, 5, 1);
    seal(changed, length);
    TB_TEST_EXPECT_UINT(load(changed, length, &loaded), ==, TB_INPUT_RECORDING_CORRUPT);
    memcpy(changed, bytes, length);
    poke(changed, 44 + 35, 9999, 4);
    seal(changed, length);
    TB_TEST_EXPECT_UINT(load(changed, length, &loaded), ==, TB_INPUT_RECORDING_CORRUPT);
    TB_TEST_EXPECT_POINTER(loaded, ==, NULL);

    /* The file itself still loads. */
    TB_TEST_EXPECT_UINT(load(bytes, length, &loaded), ==, TB_INPUT_RECORDING_OK);
    tb_input_recording_destroy(loaded);

    /* A stream that cannot be written to. */
    tb_stream closed = {0};
    tb_stream_open_memory(bytes, length, NULL, &closed);
    TB_TEST_EXPECT_UINT(tb_input_recording_save(recording, &closed), ==,
                        TB_INPUT_RECORDING_OUTPUT_FAILED);
    (void)tb_stream_close(&closed);

    TB_TEST_EXPECT_STRING(tb_input_recording_result_name(TB_INPUT_RECORDING_OK), ==, "ok");
    TB_TEST_EXPECT_STRING(tb_input_recording_result_name(TB_INPUT_RECORDING_TRUNCATED), ==,
                          "truncated");
    TB_TEST_EXPECT_STRING(tb_input_recording_result_name(TB_INPUT_RECORDING_UNSUPPORTED), ==,
                          "unsupported version");
    TB_TEST_EXPECT_STRING(tb_input_recording_result_name(TB_INPUT_RECORDING_TICK_DIFFERS), ==,
                          "tick differs");
    TB_TEST_EXPECT_STRING(tb_input_recording_result_name((tb_input_recording_result)99), ==,
                          "unknown result");
    tb_free(changed);
    tb_free(bytes);
    tb_input_recording_destroy(recording);
}

/* A recording made for another configuration is refused before it is
 * replayed: other players, other definitions or bindings, another tick. */
TB_TEST(input_recording, a_recording_made_for_another_input_is_refused)
{
    static seen saw[TICKS];
    static const tb_input_key keys[] = {TB_INPUT_KEY_E};
    tb_input_recording *const recording = record(saw);
    tb_input *const same = make_input(1);
    tb_input *const two_players = make_input(2);
    tb_input *const more_actions = make_input(1);
    tb_input *const rebound = make_input(1);

    TB_TEST_EXPECT_UINT(tb_input_recording_check(recording, same, 0.0), ==, TB_INPUT_RECORDING_OK);
    TB_TEST_EXPECT_UINT(tb_input_recording_check(recording, same, TICK), ==, TB_INPUT_RECORDING_OK);
    TB_TEST_EXPECT_UINT(tb_input_recording_check(recording, same, 1.0 / 30.0), ==,
                        TB_INPUT_RECORDING_TICK_DIFFERS);
    TB_TEST_EXPECT_UINT(tb_input_recording_check(recording, two_players, TICK), ==,
                        TB_INPUT_RECORDING_PLAYERS_DIFFER);
    tb_input_map_action(more_actions, "use", keys, 1);
    TB_TEST_EXPECT_UINT(tb_input_recording_check(recording, more_actions, TICK), ==,
                        TB_INPUT_RECORDING_DEFINITIONS_DIFFER);
    tb_input_rebind(tb_input_player_at(rebound, 0),
                    tb_input_find_context(rebound, TB_INPUT_DEFAULT_CONTEXT), 0, TB_INPUT_KEY_W);
    TB_TEST_EXPECT_UINT(tb_input_recording_check(recording, rebound, TICK), ==,
                        TB_INPUT_RECORDING_DEFINITIONS_DIFFER);
    tb_input_reset_bindings(tb_input_player_at(rebound, 0));
    TB_TEST_EXPECT_UINT(tb_input_recording_check(recording, rebound, TICK), ==,
                        TB_INPUT_RECORDING_OK);

    /* Ticks of differing lengths have no one length to ask about; and a
     * recording nothing was recorded into was made for no input. */
    tb_input_recording *const uneven = tb_input_recording_create();
    tb_input_recording_info info = {.tick_seconds = 5.0};
    TB_TEST_EXPECT_UINT(tb_input_recording_check(uneven, same, 0.0), ==,
                        TB_INPUT_RECORDING_PLAYERS_DIFFER);
    tb_input_record(same, uneven);
    tb_input_tick(same, 0.01);
    tb_input_tick(same, 0.02);
    tb_input_record(same, NULL);
    tb_input_recording_info_of(uneven, &info);
    TB_TEST_EXPECT_FLOAT(info.tick_seconds, ==, 0.0);
    TB_TEST_EXPECT_UINT(tb_input_recording_check(uneven, same, 0.0), ==, TB_INPUT_RECORDING_OK);
    TB_TEST_EXPECT_UINT(tb_input_recording_check(uneven, same, 0.01), ==,
                        TB_INPUT_RECORDING_TICK_DIFFERS);

    /* An empty recording saves and loads as one. */
    tb_input_recording *const empty = tb_input_recording_create();
    tb_input_recording *loaded = NULL;
    size_t length = 0;
    uint8_t *const bytes = save(empty, &length);
    TB_TEST_EXPECT_UINT(length, ==, 48);
    TB_TEST_REQUIRE_UINT(load(bytes, length, &loaded), ==, TB_INPUT_RECORDING_OK);
    TB_TEST_EXPECT_UINT(tb_input_recording_tick_count(loaded), ==, 0);
    tb_free(bytes);
    tb_input_recording_destroy(loaded);
    tb_input_recording_destroy(empty);
    tb_input_recording_destroy(uneven);
    tb_input_destroy(rebound);
    tb_input_destroy(more_actions);
    tb_input_destroy(two_players);
    tb_input_destroy(same);
    tb_input_recording_destroy(recording);
}
