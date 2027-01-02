/* Pieces as JSON: written and read back the same, and refused with the place that is wrong. */
#include "badger/sequence.h"

#include "badger/test.h"

#include "badger/fmt.h"
#include "badger/language.h"
#include "badger/str.h"

#include <string.h>

static const char whole_piece[] =
    "{\"format\": \"badger-sequence\", \"version\": 1,\n"
    " \"tempos\": [{\"at\": 0, \"quarters_per_minute\": 92.5},"
    " {\"at\": \"7/2\", \"quarters_per_minute\": 140}],\n"
    " \"meters\": [{\"at\": 0, \"beats\": 7, \"unit\": 8}],\n"
    " \"swings\": [{\"at\": 0, \"pair\": 1, \"share\": \"2/3\"}],\n"
    " \"order\": [{\"from\": 0, \"to\": 4}, {\"from\": 2, \"to\": 8}],\n"
    " \"end\": 16,\n"
    " \"tracks\": [{\"name\": \"lead\",\n"
    "  \"notes\": [{\"at\": \"1/3\", \"length\": \"1/3\", \"note\": 64.5, \"velocity\": 0.7},"
    " {\"at\": 1, \"length\": 2, \"note\": 40, \"velocity\": 1, \"articulation\": \"mute\"}],\n"
    "  \"changes\": [{\"at\": 0, \"kind\": \"instrument\", \"instrument\": 2},"
    " {\"at\": 1, \"length\": 2, \"kind\": \"parameter\", \"parameter\": \"amp.gain\","
    " \"from\": -3, \"value\": 6},"
    " {\"at\": 2, \"kind\": \"sustain\", \"value\": 1}]}]}";

static tb_sequence_result load(const char *text, tb_sequence **piece, tb_sound_file_error *error)
{
    return tb_sequence_load(text, tb_str_length(text), NULL, piece, error);
}

TB_TEST(sequence_file, a_piece_is_read_as_it_is_written)
{
    tb_sequence *piece = NULL;
    tb_sound_file_error error = TB_ZERO;
    TB_TEST_REQUIRE(load(whole_piece, &piece, &error) == TB_SEQUENCE_OK);
    TB_TEST_EXPECT_UINT(tb_sequence_tempo_count(piece), ==, 2);
    TB_TEST_EXPECT(tb_sequence_tempo_at(piece, 0).quarters_per_minute == 92.5);
    TB_TEST_EXPECT_INT(tb_sequence_tempo_at(piece, 1).at.numerator, ==, 7);
    TB_TEST_EXPECT_UINT(tb_sequence_meter_at(piece, 0).beats, ==, 7);
    TB_TEST_EXPECT_UINT(tb_sequence_order_count(piece), ==, 2);
    TB_TEST_EXPECT_INT(tb_sequence_end(piece).numerator, ==, 16);
    TB_TEST_REQUIRE(tb_sequence_note_count(piece, 0) == 2);
    TB_TEST_EXPECT_FLOAT(tb_sequence_note_at(piece, 0, 0).note, ==, 64.5f);
    TB_TEST_EXPECT_INT(tb_sequence_note_at(piece, 0, 0).at.denominator, ==, 3);
    TB_TEST_EXPECT_INT(tb_sequence_note_at(piece, 0, 1).articulation, ==, TB_ARTICULATION_MUTE);
    TB_TEST_REQUIRE(tb_sequence_change_count(piece, 0) == 3);
    TB_TEST_EXPECT_UINT(tb_sequence_change_at(piece, 0, 0).index, ==, 2);
    TB_TEST_EXPECT_FLOAT(tb_sequence_change_at(piece, 0, 1).from, ==, -3.0f);
    TB_TEST_EXPECT_STRING(tb_sequence_parameter_name(piece, 0, 0), ==, "amp.gain");
    tb_sequence_destroy(piece);
}

TB_TEST(sequence_file, what_is_written_reads_back_the_same)
{
    tb_sequence *piece = NULL;
    tb_sequence *again = NULL;
    tb_stream first = TB_ZERO;
    tb_stream second = TB_ZERO;
    size_t first_length = 0;
    size_t second_length = 0;
    TB_TEST_REQUIRE(load(whole_piece, &piece, NULL) == TB_SEQUENCE_OK);
    tb_stream_open_buffer(NULL, &first);
    tb_stream_open_buffer(NULL, &second);
    TB_TEST_EXPECT_INT(tb_sequence_save(piece, &first), ==, TB_SEQUENCE_OK);
    const char *const text = (const char *)tb_stream_buffer_bytes(&first, &first_length);
    TB_TEST_REQUIRE(tb_sequence_load(text, first_length, NULL, &again, NULL) == TB_SEQUENCE_OK);
    TB_TEST_EXPECT_INT(tb_sequence_save(again, &second), ==, TB_SEQUENCE_OK);
    const void *const copy = tb_stream_buffer_bytes(&second, &second_length);
    TB_TEST_REQUIRE(first_length == second_length);
    TB_TEST_EXPECT_BYTES(copy, text, first_length);
    TB_TEST_EXPECT_FLOAT(tb_sequence_change_at(again, 0, 1).from, ==, -3.0f);
    tb_stream_close(&first);
    tb_stream_close(&second);
    tb_sequence_destroy(piece);
    tb_sequence_destroy(again);
}

typedef struct wrong_piece
{
    const char *text; /* After the format and version. */
    const char *where;
} wrong_piece;

TB_TEST(sequence_file, what_is_wrong_is_refused_with_its_place)
{
    static const wrong_piece pieces[] = {
        {"\"tempo\": []", ""},
        {"\"tempos\": 3", "tempos"},
        {"\"tempos\": [{\"at\": 0}]", "tempos[0]"},
        {"\"tempos\": [{\"at\": 0, \"quarters_per_minute\": 0}]", "tempos[0].quarters_per_minute"},
        {"\"tempos\": [{\"at\": -1, \"quarters_per_minute\": 60}]", "tempos[0].at"},
        {"\"meters\": [{\"at\": 0, \"beats\": 4, \"unit\": 3}]", "meters[0]"},
        {"\"meters\": [{\"at\": 0, \"beats\": 1.5, \"unit\": 4}]", "meters[0].beats"},
        {"\"swings\": [{\"at\": 0, \"pair\": 1, \"share\": 1}]", "swings[0]"},
        {"\"order\": {}", "order"},
        {"\"order\": [{\"from\": 2, \"to\": 2}]", "order"},
        {"\"order\": [{\"from\": 2, \"until\": 2}]", "order[0].until"},
        {"\"end\": \"1/0\"", "end"},
        {"\"end\": \"/2\"", "end"},
        {"\"end\": \"1/2/3\"", "end"},
        {"\"end\": \"1234567890123456789\"", "end"},
        {"\"end\": 1.5", "end"},
        {"\"tracks\": [3]", "tracks[0]"},
        {"\"tracks\": [{}]", "tracks[0]"},
        {"\"tracks\": [{\"name\": \"a\", \"volume\": 1}]", "tracks[0]"},
        {"\"tracks\": [{\"name\": \"a\", \"notes\": [1]}]", "tracks[0].notes[0]"},
        {"\"tracks\": [{\"name\": \"a\", \"notes\": [{\"at\": 0, \"length\": 0, \"note\": 1,"
         " \"velocity\": 1}]}]",
         "tracks[0].notes[0]"},
        {"\"tracks\": [{\"name\": \"a\", \"notes\": [{\"at\": 0, \"length\": 1, \"note\": 1,"
         " \"velocity\": 1, \"articulation\": \"loud\"}]}]",
         "tracks[0].notes[0]"},
        {"\"tracks\": [{\"name\": \"a\", \"notes\": [{\"at\": 0, \"length\": 1, \"note\": 1,"
         " \"velocity\": 1, \"articulation\": 4}]}]",
         "tracks[0].notes[0].articulation"},
        {"\"tracks\": [{\"name\": \"a\", \"changes\": [{\"at\": 0, \"kind\": \"wah\"}]}]",
         "tracks[0].changes[0]"},
        {"\"tracks\": [{\"name\": \"a\", \"changes\": [{\"at\": 0, \"kind\": \"parameter\"}]}]",
         "tracks[0].changes[0]"},
        {"\"tracks\": [{\"name\": \"a\", \"changes\": [{\"at\": 0, \"kind\": \"parameter\","
         " \"parameter\": \"\"}]}]",
         "tracks[0].changes[0]"},
        {"\"tracks\": [{\"name\": \"a\", \"changes\": [{\"at\": 0, \"length\": 1,"
         " \"kind\": \"sustain\"}]}]",
         "tracks[0].changes[0]"},
    };
    for (size_t index = 0; index < TB_TEST_COUNT_OF(pieces); index++)
    {
        char text[512] = {0};
        tb_sequence *piece = NULL;
        tb_sound_file_error error = TB_ZERO;
        (void)tb_fmt_buffer(text, sizeof(text),
                            "{\"format\": \"badger-sequence\", \"version\": 1, %s}",
                            pieces[index].text);
        TB_TEST_CONTEXT("%s: %s", pieces[index].text, error.message);
        TB_TEST_EXPECT_INT(load(text, &piece, &error), ==, TB_SEQUENCE_MALFORMED);
        TB_TEST_EXPECT_POINTER(piece, ==, NULL);
        TB_TEST_EXPECT_STRING(error.where, ==, pieces[index].where);
        TB_TEST_EXPECT(error.line == 1 && error.column > 1 && error.message[0] != '\0');
    }
}

TB_TEST(sequence_file, a_newer_file_and_a_time_too_long_say_so)
{
    tb_sequence *piece = NULL;
    TB_TEST_EXPECT_INT(load("{\"format\": \"badger-sequence\", \"version\": 2}", &piece, NULL), ==,
                       TB_SEQUENCE_UNSUPPORTED);
    TB_TEST_EXPECT_INT(
        load("{\"format\": \"badger-sequence\", \"version\": 1, \"tracks\": [{\"name\": \"a\","
             " \"notes\": [{\"at\": \"1/999999999999999989\", \"length\":"
             " \"1/999999999999999967\", \"note\": 1, \"velocity\": 1}]}]}",
             &piece, NULL),
        ==, TB_SEQUENCE_TOO_LARGE);
    TB_TEST_EXPECT_INT(load("{}", &piece, NULL), ==, TB_SEQUENCE_MALFORMED);
    TB_TEST_EXPECT_INT(load("", &piece, NULL), ==, TB_SEQUENCE_MALFORMED);
}

/* Whatever is done to a file, it is read or refused, and no more. */
TB_TEST(sequence_file, a_damaged_file_is_read_or_refused)
{
    char text[sizeof(whole_piece)] = {0};
    for (size_t index = 0; index + 1 < sizeof(whole_piece); index++)
    {
        static const char damage[] = {'0', '"', '}', ',', '-', '\0'};
        for (size_t kind = 0; kind < sizeof(damage); kind++)
        {
            tb_sequence *piece = NULL;
            memcpy(text, whole_piece, sizeof(text));
            text[index] = damage[kind];
            const tb_sequence_result result =
                tb_sequence_load(text, sizeof(text) - 1, NULL, &piece, NULL);
            TB_TEST_EXPECT((result == TB_SEQUENCE_OK) == (piece != NULL));
            tb_sequence_destroy(piece);
        }
    }
}
