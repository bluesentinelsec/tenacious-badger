/* Standard MIDI Files: read, written, read back the same, and refused when they are damaged. */
#include "badger/midi_file.h"

#include "badger/test.h"

#include "badger/language.h"

#include <math.h>
#include <string.h>

/* Format 1, 96 ticks in a quarter: a tempo track, and one that has a piano and a drum. */
static const uint8_t
    small_file[] =
        {
            'M', 'T',  'h',  'd', 0,    0,    0,    6,   0,  1,    0,    2,    0,
            96,  'M',  'T',  'r', 'k',  0,    0,    0,   19, 0,    0xFF, 0x58, 4,
            3,   2,    24,   8,                     /* 3/4 */
            0,   0xFF, 0x51, 3,   0x07, 0xA1, 0x20, /* 120 quarters a minute */
            0,   0xFF, 0x2F, 0,   'X',  'X',  'X',  'X', 0,  0,    0,    2,    1,
            2, /* A chunk of another program's */
            'M', 'T',  'r',  'k', 0,    0,    0,    51,  0,  0xFF, 0x03, 4,    'K',
            'e', 'y',  0xE9,                       /* Its name, in Latin-1 */
            0,   0xC0, 5,                          /* An instrument */
            0,   0x90, 60,   127, 32,   64,   127, /* A third of a quarter later, with no first byte
                                                    */
            0,   0x99, 36,   64,                   /* A drum */
            0,   0x89, 36,   0,                    /* that is let go at once */
            32,  0x90, 60,   0,   0,    0xB0, 74,   127, 32, 0xE0, 0,    0x60, /* The wheel, half
                                                                                  way up */
            0,   0xF0, 2,    1,   0xF7, 0,    0x80, 64,  0,  0,    0xFF, 0x2F, 0,
};

static tb_sequence_result read_bytes(const void *bytes, size_t length, tb_sequence **piece,
                                     tb_sound_file_error *error)
{
    return tb_midi_file_read(bytes, length, NULL, piece, error);
}

TB_TEST(midi_file, a_file_becomes_a_sequence)
{
    tb_sequence *piece = NULL;
    tb_sound_file_error error = TB_ZERO;
    const tb_sequence_result result = read_bytes(small_file, sizeof(small_file), &piece, &error);
    TB_TEST_CONTEXT("%s", error.message);
    TB_TEST_REQUIRE(result == TB_SEQUENCE_OK);
    TB_TEST_EXPECT(fabs(tb_sequence_tempo_at(piece, 0).quarters_per_minute - 120.0) < 1e-9);
    TB_TEST_EXPECT_UINT(tb_sequence_meter_at(piece, 0).beats, ==, 3);
    TB_TEST_REQUIRE(tb_sequence_track_count(piece) == 2);
    TB_TEST_EXPECT_STRING(tb_sequence_track_name(piece, 0), ==, "Key\xC3\xA9");
    TB_TEST_REQUIRE(tb_sequence_note_count(piece, 0) == 2);
    const tb_sequence_note first = tb_sequence_note_at(piece, 0, 0);
    TB_TEST_EXPECT_FLOAT(first.note, ==, 60.0f);
    TB_TEST_EXPECT_FLOAT(first.velocity, ==, 1.0f);
    TB_TEST_EXPECT(first.length.numerator == 2 && first.length.denominator == 3);
    const tb_sequence_note second = tb_sequence_note_at(piece, 0, 1);
    TB_TEST_EXPECT(second.at.numerator == 1 && second.at.denominator == 3);
    TB_TEST_REQUIRE(tb_sequence_change_count(piece, 0) == 3);
    TB_TEST_EXPECT_UINT(tb_sequence_change_at(piece, 0, 0).index, ==, 5);
    TB_TEST_EXPECT_STRING(tb_sequence_parameter_name(piece, 0, 0), ==, "cc74");
    TB_TEST_EXPECT_FLOAT(tb_sequence_change_at(piece, 0, 1).value, ==, 1.0f);
    TB_TEST_EXPECT_FLOAT(tb_sequence_change_at(piece, 0, 2).value, ==, 1.0f);
    /* A drum that is let go as it is struck still has a length. */
    TB_TEST_REQUIRE(tb_sequence_note_count(piece, 1) == 1);
    TB_TEST_EXPECT_INT(tb_sequence_note_at(piece, 1, 0).length.denominator, ==, 96);
    TB_TEST_EXPECT_UINT(tb_sequence_change_at(piece, 1, 0).index, ==, TB_MIDI_FILE_DRUMS);
    tb_sequence_destroy(piece);
}

static tb_sequence *read_back(const tb_sequence *piece, size_t *lost)
{
    tb_sequence *again = NULL;
    tb_stream stream = TB_ZERO;
    tb_sound_file_error error = TB_ZERO;
    size_t length = 0;
    tb_stream_open_buffer(NULL, &stream);
    TB_TEST_EXPECT_INT(tb_midi_file_write(piece, &stream, lost), ==, TB_SEQUENCE_OK);
    const void *const bytes = tb_stream_buffer_bytes(&stream, &length);
    TB_TEST_EXPECT_INT(read_bytes(bytes, length, &again, &error), ==, TB_SEQUENCE_OK);
    TB_TEST_CONTEXT("%s", error.message);
    tb_stream_close(&stream);
    return again;
}

/* A note of a track that is the same as another, wherever it is among them. */
static bool has_note(const tb_sequence *piece, size_t track, const tb_sequence_note *note)
{
    for (size_t index = 0; index < tb_sequence_note_count(piece, track); index++)
    {
        const tb_sequence_note one = tb_sequence_note_at(piece, track, index);
        if (tb_fraction_compare(one.at, note->at) == 0 &&
            tb_fraction_compare(one.length, note->length) == 0 && one.note == note->note &&
            fabsf(one.velocity - note->velocity) < 0.005f)
        {
            return true;
        }
    }
    return false;
}

TB_TEST(midi_file, what_is_written_reads_back_the_same)
{
    tb_sequence *const piece = tb_sequence_create(NULL);
    size_t lost = 9;
    uint32_t number = 0;
    (void)tb_sequence_add_track(piece, "lead", NULL);
    (void)tb_sequence_add_track(piece, "drums", NULL);
    (void)tb_sequence_set_tempo(piece, tb_sequence_time(0, 1), 90.0);
    (void)tb_sequence_set_tempo(piece, tb_sequence_time(5, 1), 200.0);
    (void)tb_sequence_set_meter(piece, tb_sequence_time(0, 1), 5, 8);
    (void)tb_sequence_set_meter(piece, tb_sequence_time(5, 2), 4, 4);
    for (int64_t index = 0; index < 40; index++)
    {
        /* Sixteenths, triplets, and sevenths: each where it is, exactly. */
        static const int64_t parts[] = {4, 3, 7};
        const int64_t part = parts[index % 3];
        const tb_sequence_note note = {.at = tb_sequence_time(index, part),
                                       .length = tb_sequence_time(1, part),
                                       .note = (float)(40 + index),
                                       .velocity = (float)(index + 1) / 41.0f};
        (void)tb_sequence_add_note(piece, 0, &note);
    }
    const tb_sequence_note kick = {.at = tb_sequence_time(1, 1),
                                   .length = tb_sequence_time(1, 2),
                                   .note = 36.0f,
                                   .velocity = 1.0f};
    (void)tb_sequence_add_note(piece, 1, &kick);
    (void)tb_sequence_parameter(piece, 0, "cc74", &number);
    const tb_fraction zero = TB_FRACTION_ZERO;
    const tb_fraction two = tb_sequence_time(2, 1);
    const tb_sequence_change lead[] = {
        {.at = zero, .length = zero, .kind = TB_MUSIC_INSTRUMENT, .index = 30},
        {.at = two, .length = zero, .kind = TB_MUSIC_BEND, .value = -7.0f},
        {.at = two, .length = zero, .kind = TB_MUSIC_SUSTAIN, .value = 1.0f},
        {.at = two, .length = zero, .kind = TB_MUSIC_MODULATION, .value = 1.0f},
        {.at = two, .length = zero, .kind = TB_MUSIC_EXPRESSION, .value = 0.0f},
        {.at = two, .length = zero, .kind = TB_MUSIC_PRESSURE, .value = 1.0f},
        {.at = two, .length = zero, .kind = TB_MUSIC_PARAMETER, .index = number, .value = 1.0f},
    };
    const tb_sequence_change kit = {
        .at = zero, .length = zero, .kind = TB_MUSIC_INSTRUMENT, .index = TB_MIDI_FILE_DRUMS + 8};
    for (size_t index = 0; index < TB_TEST_COUNT_OF(lead); index++)
    {
        TB_TEST_EXPECT_INT(tb_sequence_add_change(piece, 0, &lead[index]), ==, TB_SEQUENCE_OK);
    }
    (void)tb_sequence_add_change(piece, 1, &kit);
    tb_sequence *const again = read_back(piece, &lost);
    TB_TEST_REQUIRE(again != NULL);
    TB_TEST_EXPECT_UINT(lost, ==, 0);
    TB_TEST_REQUIRE(tb_sequence_track_count(again) == 2);
    TB_TEST_EXPECT_STRING(tb_sequence_track_name(again, 1), ==, "drums");
    for (size_t track = 0; track < 2; track++)
    {
        TB_TEST_EXPECT_UINT(tb_sequence_note_count(again, track), ==,
                            tb_sequence_note_count(piece, track));
        for (size_t index = 0; index < tb_sequence_note_count(piece, track); index++)
        {
            const tb_sequence_note note = tb_sequence_note_at(piece, track, index);
            TB_TEST_CONTEXT("track %zu, note %zu", track, index);
            TB_TEST_EXPECT(has_note(again, track, &note));
        }
    }
    TB_TEST_REQUIRE(tb_sequence_change_count(again, 0) == TB_TEST_COUNT_OF(lead));
    for (size_t index = 0; index < TB_TEST_COUNT_OF(lead); index++)
    {
        bool is_there = false;
        for (size_t at = 0; at < tb_sequence_change_count(again, 0); at++)
        {
            const tb_sequence_change one = tb_sequence_change_at(again, 0, at);
            is_there =
                is_there || (one.kind == lead[index].kind && one.index == lead[index].index &&
                             tb_fraction_compare(one.at, lead[index].at) == 0 &&
                             fabsf(one.value - lead[index].value) < 0.001f);
        }
        TB_TEST_CONTEXT("change %zu", index);
        TB_TEST_EXPECT(is_there);
    }
    TB_TEST_REQUIRE(tb_sequence_tempo_count(again) == 2);
    TB_TEST_EXPECT(fabs(tb_sequence_tempo_at(again, 0).quarters_per_minute - 90.0) < 0.001);
    TB_TEST_EXPECT_INT(tb_sequence_tempo_at(again, 1).at.numerator, ==, 5);
    TB_TEST_REQUIRE(tb_sequence_meter_count(again) == 2);
    TB_TEST_EXPECT_UINT(tb_sequence_meter_at(again, 0).unit, ==, 8);
    TB_TEST_EXPECT_INT(tb_sequence_meter_at(again, 1).at.numerator, ==, 5);
    TB_TEST_EXPECT_INT(tb_fraction_compare(tb_sequence_end(again), tb_sequence_end(piece)), ==, 0);
    tb_sequence_destroy(piece);
    tb_sequence_destroy(again);
}

TB_TEST(midi_file, a_piece_is_written_as_it_is_performed_and_what_is_lost_is_counted)
{
    tb_sequence *const piece = tb_sequence_create(NULL);
    size_t lost = 0;
    uint32_t number = 0;
    const tb_sequence_span order[] = {
        {.from = tb_sequence_time(0, 1), .to = tb_sequence_time(2, 1)},
        {.from = tb_sequence_time(0, 1), .to = tb_sequence_time(2, 1)},
    };
    tb_sequence_note note = {.at = tb_sequence_time(1, 2),
                             .length = tb_sequence_time(1, 2),
                             .note = 60.5f,
                             .velocity = 1.0f,
                             .articulation = TB_ARTICULATION_MUTE};
    (void)tb_sequence_add_track(piece, "one", NULL);
    (void)tb_sequence_add_note(piece, 0, &note);
    (void)tb_sequence_parameter(piece, 0, "amp.gain", &number);
    const tb_sequence_change change = {.at = tb_sequence_time(0, 1),
                                       .length = TB_FRACTION_ZERO,
                                       .kind = TB_MUSIC_PARAMETER,
                                       .index = number};
    (void)tb_sequence_add_change(piece, 0, &change);
    (void)tb_sequence_set_order(piece, order, 2);
    (void)tb_sequence_set_swing(piece, tb_sequence_time(0, 1), tb_sequence_time(1, 1),
                                tb_sequence_time(2, 3));
    tb_sequence *const again = read_back(piece, &lost);
    TB_TEST_REQUIRE(again != NULL);
    /* Twice: half a semitone, a mute and a parameter. */
    TB_TEST_EXPECT_UINT(lost, ==, 6);
    TB_TEST_REQUIRE(tb_sequence_note_count(again, 0) == 2);
    TB_TEST_EXPECT_INT(
        tb_fraction_compare(tb_sequence_note_at(again, 0, 0).at, tb_sequence_time(2, 3)), ==, 0);
    TB_TEST_EXPECT_INT(
        tb_fraction_compare(tb_sequence_note_at(again, 0, 1).at, tb_sequence_time(8, 3)), ==, 0);
    TB_TEST_EXPECT_INT(tb_sequence_end(again).numerator, ==, 4);
    tb_sequence_destroy(piece);
    tb_sequence_destroy(again);
}

typedef struct wrong_file
{
    size_t at; /* A byte that is changed, */
    uint8_t to;
    size_t length; /* and how much of the file there is; 0 for all. */
    tb_sequence_result result;
} wrong_file;

TB_TEST(midi_file, what_is_wrong_is_refused)
{
    static const wrong_file files[] = {
        {0, 'X', 0, TB_SEQUENCE_MALFORMED},  {7, 5, 0, TB_SEQUENCE_MALFORMED},
        {9, 2, 0, TB_SEQUENCE_UNSUPPORTED},  {9, 3, 0, TB_SEQUENCE_MALFORMED},
        {13, 0, 0, TB_SEQUENCE_MALFORMED},   {12, 0x80, 0, TB_SEQUENCE_MALFORMED},
        {18, 1, 0, TB_SEQUENCE_MALFORMED},   {0, 'M', 14, TB_SEQUENCE_MALFORMED},
        {0, 'M', 10, TB_SEQUENCE_MALFORMED}, {0, 'M', 0, TB_SEQUENCE_OK},
        {25, 127, 0, TB_SEQUENCE_MALFORMED},
    };
    uint8_t bytes[sizeof(small_file)] = {0};
    for (size_t index = 0; index < TB_TEST_COUNT_OF(files); index++)
    {
        tb_sequence *piece = NULL;
        tb_sound_file_error error = TB_ZERO;
        memcpy(bytes, small_file, sizeof(bytes));
        bytes[files[index].at] = files[index].to;
        const size_t length = files[index].length > 0 ? files[index].length : sizeof(bytes);
        const tb_sequence_result result = read_bytes(bytes, length, &piece, &error);
        TB_TEST_CONTEXT("file %zu: %s", index, error.message);
        TB_TEST_EXPECT_INT(result, ==, files[index].result);
        TB_TEST_EXPECT((piece != NULL) == (result == TB_SEQUENCE_OK));
        TB_TEST_EXPECT((error.message[0] == '\0') == (result == TB_SEQUENCE_OK));
        tb_sequence_destroy(piece);
    }
}

/* Whatever its bytes, a file is read or refused. Of the sanitizers' tests. */
TB_TEST(midi_file, damaged_files_are_read_or_refused)
{
    uint8_t bytes[sizeof(small_file)] = {0};
    uint32_t state = 3;
    for (size_t turn = 0; turn < 20000; turn++)
    {
        tb_sequence *piece = NULL;
        memcpy(bytes, small_file, sizeof(bytes));
        for (size_t change = 0; change <= turn % 4; change++)
        {
            state = state * 1664525u + 1013904223u;
            bytes[(state >> 8) % sizeof(bytes)] = (uint8_t)(state >> 24);
        }
        const size_t length = turn % 3 == 0 ? (state >> 4) % sizeof(bytes) : sizeof(bytes);
        const tb_sequence_result result = read_bytes(bytes, length, &piece, NULL);
        TB_TEST_EXPECT((piece != NULL) == (result == TB_SEQUENCE_OK));
        tb_sequence_destroy(piece);
    }
}

/* Time in frames of a second, as films have it. */
TB_TEST(midi_file, time_in_seconds_is_kept)
{
    uint8_t bytes[sizeof(small_file)] = {0};
    tb_sequence *piece = NULL;
    memcpy(bytes, small_file, sizeof(bytes));
    bytes[12] = (uint8_t)(256 - 25);
    bytes[13] = 40; /* A thousandth of a second. */
    TB_TEST_REQUIRE(read_bytes(bytes, sizeof(bytes), &piece, NULL) == TB_SEQUENCE_OK);
    /* 32 thousandths of a second, of which a quarter is 500. */
    const tb_fraction at = tb_sequence_note_at(piece, 0, 1).at;
    TB_TEST_EXPECT(at.numerator == 8 && at.denominator == 125);
    TB_TEST_EXPECT(tb_sequence_tempo_at(piece, 0).quarters_per_minute == 120.0);
    tb_sequence_destroy(piece);
}
