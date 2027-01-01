/* What a note is played on and how: the instruments of a part, tremolos, and
 * the accidental that holds where none is printed. */
#include "badger/arena.h"
#include "badger/fmt.h"
#include "badger/musicxml.h"
#include "badger/test.h"

#include <stdint.h>

#define TEXT_CAPACITY ((size_t)16384)
#define REST "<note><rest/><duration>1</duration></note>"
#define DRUM(id) "<note><unpitched/><duration>1</duration><instrument id=\"" id "\"/></note>"

static tb_musicxml_result read_part(const char *instruments, const char *measures, tb_arena *arena,
                                    const tb_musicxml_score **score, tb_musicxml_error *error)
{
    static char text[TEXT_CAPACITY];
    const size_t length = tb_fmt_buffer(
        text, sizeof(text),
        "<score-partwise version=\"4.0\"><part-list><score-part id=\"P1\"><part-name>A</part-name>"
        "%s</score-part><score-part id=\"P2\"><part-name>B</part-name><score-instrument id=\"X\">"
        "<instrument-name>Other</instrument-name></score-instrument></score-part></part-list>"
        "<part id=\"P1\"><measure number=\"1\">%s</measure></part></score-partwise>",
        instruments, measures);
    return tb_musicxml_read(text, length, NULL, arena, score, error);
}

static const tb_musicxml_score *read_score(const char *instruments, const char *measures,
                                           tb_arena *arena)
{
    const tb_musicxml_score *score = NULL;
    tb_musicxml_error error = TB_ZERO;
    (void)read_part(instruments, measures, arena, &score, &error);
    TB_TEST_CONTEXT("%zu:%zu %s %s", error.line, error.column, error.element, error.reason);
    TB_TEST_REQUIRE(score != NULL);
    return score;
}

static const char drums[] =
    "<score-instrument id=\"S\"><instrument-name>Snare</instrument-name><instrument-sound>"
    "drum.snare-drum</instrument-sound></score-instrument><score-instrument id=\"K\">"
    "<instrument-name>Kick</instrument-name></score-instrument>"
    "<midi-instrument id=\"K\"><midi-channel>10</midi-channel><midi-bank>129</midi-bank>"
    "<midi-program>1</midi-program><midi-unpitched>37</midi-unpitched><volume>78.5</volume>"
    "<pan>-30</pan></midi-instrument><midi-instrument id=\"X\"><midi-channel>3</midi-channel>"
    "</midi-instrument>";

TB_TEST(musicxml_instruments, tells_those_of_a_part_and_which_a_note_is_for)
{
    const tb_fraction volume = {157, 2};
    const tb_fraction pan = {-30, 1};
    const tb_fraction full = {100, 1};
    tb_arena *const arena = tb_arena_create(0);
    const tb_musicxml_score *const score = read_score(drums, DRUM("K") DRUM("S") REST, arena);
    size_t count = 0;
    const tb_musicxml_instrument *const instruments = tb_musicxml_instruments(score, 0, &count);
    TB_TEST_REQUIRE_UINT(count, ==, 2);
    TB_TEST_EXPECT(tb_text_equal(instruments[0].id, TB_TEXT("S")));
    TB_TEST_EXPECT(tb_text_equal(instruments[0].name, TB_TEXT("Snare")));
    TB_TEST_EXPECT(tb_text_equal(instruments[0].sound, TB_TEXT("drum.snare-drum")));
    TB_TEST_EXPECT_UINT(instruments[0].midi_channel, ==, 0);
    TB_TEST_EXPECT_INT(tb_fraction_compare(instruments[0].volume, full), ==, 0);
    TB_TEST_EXPECT_UINT(instruments[1].sound.length, ==, 0);
    TB_TEST_EXPECT_UINT(instruments[1].midi_channel, ==, 10);
    TB_TEST_EXPECT_UINT(instruments[1].midi_bank, ==, 129);
    TB_TEST_EXPECT_UINT(instruments[1].midi_program, ==, 1);
    TB_TEST_EXPECT_UINT(instruments[1].midi_unpitched, ==, 37);
    TB_TEST_EXPECT_INT(tb_fraction_compare(instruments[1].volume, volume), ==, 0);
    TB_TEST_EXPECT_INT(tb_fraction_compare(instruments[1].pan, pan), ==, 0);
    {
        const tb_musicxml_note *const notes = tb_musicxml_notes(score, 0, &count);
        TB_TEST_REQUIRE_UINT(count, ==, 3);
        TB_TEST_EXPECT_UINT(notes[0].instrument, ==, 1);
        TB_TEST_EXPECT_UINT(notes[1].instrument, ==, 0);
        /* With two to choose from, one that does not say is for neither. */
        TB_TEST_EXPECT_UINT(notes[2].instrument, ==, TB_MUSICXML_NO_INSTRUMENT);
    }
    tb_arena_destroy(arena);
}

TB_TEST(musicxml_instruments, takes_the_only_one_for_every_note)
{
    tb_arena *const arena = tb_arena_create(0);
    size_t count = 0;
    const tb_musicxml_score *score = read_score(
        "<score-instrument id=\"S\"><instrument-name>Flute</instrument-name></score-instrument>",
        REST, arena);
    TB_TEST_EXPECT_UINT(tb_musicxml_notes(score, 0, &count)[0].instrument, ==, 0);
    score = read_score("", REST, arena);
    TB_TEST_EXPECT_UINT(tb_musicxml_notes(score, 0, &count)[0].instrument, ==,
                        TB_MUSICXML_NO_INSTRUMENT);
    TB_TEST_EXPECT(tb_musicxml_instruments(score, 0, &count) == NULL);
    TB_TEST_EXPECT_UINT(count, ==, 0);
    tb_arena_destroy(arena);
}

/* X is an ID of the file, of another part's instrument. */
TB_TEST(musicxml_instruments, refuses_one_that_is_not_of_the_part)
{
    tb_arena *const arena = tb_arena_create(0);
    const tb_musicxml_score *score = NULL;
    tb_musicxml_error error = TB_ZERO;
    TB_TEST_EXPECT_UINT(read_part(drums, DRUM("X"), arena, &score, &error), ==,
                        TB_MUSICXML_INVALID);
    TB_TEST_EXPECT_UINT(error.fault, ==, TB_MUSICXML_FAULT_INSTRUMENT_REFERENCE);
    TB_TEST_EXPECT_STRING(error.element, ==, "instrument");
    TB_TEST_EXPECT_STRING(error.attribute, ==, "id");
    TB_TEST_EXPECT_STRING(error.value, ==, "X");
    TB_TEST_EXPECT_STRING(tb_musicxml_fault_name(error.fault), ==, "instrument reference");
    tb_arena_destroy(arena);
}

TB_TEST(musicxml_instruments, tells_how_a_note_is_repeated)
{
#define TREMOLO(attributes, marks)                                                                 \
    "<note><rest/><duration>1</duration><notations><ornaments><tremolo" attributes ">" marks       \
    "</tremolo></ornaments></notations></note>"
    static const struct
    {
        tb_musicxml_tremolo tremolo;
        uint32_t marks;
    } expected[] = {
        {TB_MUSICXML_TREMOLO_SINGLE, 3},     {TB_MUSICXML_TREMOLO_SINGLE, 1},
        {TB_MUSICXML_TREMOLO_START, 2},      {TB_MUSICXML_TREMOLO_STOP, 2},
        {TB_MUSICXML_TREMOLO_UNMEASURED, 0}, {TB_MUSICXML_TREMOLO_NONE, 0},
    };
    tb_arena *const arena = tb_arena_create(0);
    size_t count = 0;
    const tb_musicxml_note *const notes = tb_musicxml_notes(
        read_score("",
                   TREMOLO("", "3") TREMOLO(" type=\"single\"", " 1 ")
                       TREMOLO(" type=\"start\"", "2") TREMOLO(" type=\"stop\"", "2")
                           TREMOLO(" type=\"unmeasured\"", "0") REST,
                   arena),
        0, &count);
    TB_TEST_REQUIRE_UINT(count, ==, TB_TEST_COUNT_OF(expected));
    for (size_t index = 0; index < count; index++)
    {
        TB_TEST_CONTEXT("note %zu", index);
        TB_TEST_EXPECT_UINT(notes[index].tremolo, ==, expected[index].tremolo);
        TB_TEST_EXPECT_UINT(notes[index].tremolo_marks, ==, expected[index].marks);
    }
    tb_arena_destroy(arena);
}

#define KEY(fifths) "<attributes><key><fifths>" fifths "</fifths></key></attributes>"
#define NEXT "</measure><measure number=\"2\">"
#define SOUND(step, alter, octave, more)                                                           \
    "<note><pitch><step>" step "</step><alter>" alter "</alter><octave>" octave                    \
    "</octave></pitch><duration>1</duration>" more "</note>"

TB_TEST(musicxml_instruments, tells_the_accidental_in_force)
{
    static const struct
    {
        const char *music;
        size_t note;
        int64_t alter;
    } rows[] = {
        /* The key's, until another is written for that line, and not for another octave. */
        {KEY("1") SOUND("F", "1", "4", ""), 0, 1},
        {KEY("1") SOUND("F", "0", "4", "") SOUND("F", "0", "4", ""), 1, 0},
        {KEY("1") SOUND("F", "0", "4", "") SOUND("F", "1", "5", ""), 1, 1},
        {SOUND("F", "1", "4", "") SOUND("G", "0", "4", "") SOUND("F", "0", "4", ""), 2, 1},
        {SOUND("F", "1", "4", "<staff>1</staff>") SOUND("F", "0", "4", "<staff>2</staff>"), 1, 0},
        /* Until the measure ends, or the key changes. */
        {KEY("-1") SOUND("B", "0", "4", "") NEXT SOUND("B", "-1", "4", ""), 1, -1},
        {SOUND("F", "1", "4", "") KEY("-5") SOUND("B", "-1", "4", ""), 1, -1},
        {SOUND("F", "1", "4", "") KEY("-5") SOUND("F", "0", "4", ""), 1, 0},
        /* A tie takes its accidental over the bar line for itself alone. */
        {SOUND("F", "1", "4", "<tie type=\"start\"/>")
             NEXT SOUND("F", "1", "4", "<tie type=\"stop\"/><tie type=\"start\"/>")
                 SOUND("F", "1", "4", "<tie type=\"stop\"/>") SOUND("F", "1", "4", ""),
         3, 0},
        {SOUND("F", "1", "4", "<tie type=\"start\"/>") SOUND("F", "1", "4", "<tie type=\"stop\"/>")
             SOUND("F", "1", "4", ""),
         2, 1},
        {KEY("3") REST, 0, 0},
    };
    for (size_t index = 0; index < TB_TEST_COUNT_OF(rows); index++)
    {
        tb_arena *const arena = tb_arena_create(0);
        const tb_fraction expected = {rows[index].alter, 1};
        const tb_fraction found = tb_musicxml_alter_in_force(
            read_score("", rows[index].music, arena), 0, rows[index].note);
        TB_TEST_CONTEXT("row %zu", index);
        TB_TEST_EXPECT_INT(tb_fraction_compare(found, expected), ==, 0);
        tb_arena_destroy(arena);
    }
}
