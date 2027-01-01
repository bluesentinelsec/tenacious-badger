/* What joins notes: ties to the note that goes on sounding, and slurs and
 * tuplets from their first note to their last, whatever order the file has
 * their ends in, and when it lacks one of them. */
#include "badger/arena.h"
#include "badger/fmt.h"
#include "badger/musicxml.h"
#include "badger/test.h"

#define TEXT_CAPACITY ((size_t)65536)
#define NONE TB_MUSICXML_NO_NOTE
#define BACKUP(length) "<backup><duration>" length "</duration></backup>"
/* A note of one letter in octave 4, lasting a number of quarters, in a voice, with notations. */
#define NOTE(letter, length, voice, notations)                                                     \
    "<note><pitch><step>" letter "</step><octave>4</octave></pitch><duration>" length              \
    "</duration><voice>" voice "</voice><notations>" notations "</notations></note>"
#define TIED(type) "<tied type=\"" type "\"/>"
#define SLUR(number, type) "<slur number=\"" number "\" type=\"" type "\"/>"
#define TUPLET(number, type) "<tuplet number=\"" number "\" type=\"" type "\"/>"

static const tb_musicxml_score *read_score(const char *music, tb_arena *arena)
{
    static char text[TEXT_CAPACITY];
    const tb_musicxml_score *score = NULL;
    tb_musicxml_error error = TB_ZERO;
    const size_t length = tb_fmt_buffer(
        text, sizeof(text),
        "<score-partwise version=\"4.0\"><part-list><score-part id=\"P1\"><part-name>A</part-name>"
        "</score-part></part-list><part id=\"P1\"><measure number=\"1\">%s</measure></part>"
        "</score-partwise>",
        music);
    const tb_musicxml_result result = tb_musicxml_read(text, length, NULL, arena, &score, &error);
    TB_TEST_CONTEXT("%zu:%zu %s %s", error.line, error.column, error.element, error.reason);
    TB_TEST_REQUIRE_UINT(result, ==, TB_MUSICXML_OK);
    return score;
}

/* Hold each note's tie to the position it goes to, and the way back to the same. */
static void expect_ties(const tb_musicxml_score *score, const size_t *expected, size_t count)
{
    size_t note_count = 0;
    const tb_musicxml_note *const notes = tb_musicxml_notes(score, 0, &note_count);
    size_t ties = 0;
    size_t back = 0;
    TB_TEST_REQUIRE_UINT(note_count, ==, count);
    for (size_t index = 0; index < count; index++)
    {
        TB_TEST_CONTEXT("note %zu", index);
        TB_TEST_EXPECT_UINT(notes[index].tied_to, ==, expected[index]);
        if (notes[index].tied_to != NONE)
        {
            TB_TEST_EXPECT_UINT(notes[notes[index].tied_to].tied_from, ==, index);
            ties++;
        }
        back += notes[index].tied_from != NONE ? 1 : 0;
    }
    TB_TEST_EXPECT_UINT(ties, ==, back);
}

static void expect_span(const tb_musicxml_span *span, size_t first, size_t last, uint32_t number)
{
    TB_TEST_EXPECT_UINT(span->first_note, ==, first);
    TB_TEST_EXPECT_UINT(span->last_note, ==, last);
    TB_TEST_EXPECT_UINT(span->number, ==, number);
    TB_TEST_EXPECT(span->node != TB_XML_NO_NODE);
}

/* One sound over three notes, by the element for sound and by the one for what is drawn. */
TB_TEST(musicxml_spans, ties_notes_into_one_sound)
{
    static const char music[] = NOTE("C", "1", "1", TIED("start")) NOTE(
        "C", "2", "1",
        TIED("stop") TIED(
            "start")) "<note><pitch><step>C</step><octave>4</octave></pitch><duration>4</duration>"
                      "<tie type=\"stop\"/></note>" NOTE("C", "1", "1", "");
    static const size_t ties[] = {1, 2, NONE, NONE};
    tb_arena *const arena = tb_arena_create(0);
    const tb_musicxml_score *const score = read_score(music, arena);
    tb_fraction length = TB_FRACTION_ZERO;
    expect_ties(score, ties, TB_TEST_COUNT_OF(ties));
    TB_TEST_EXPECT(tb_musicxml_tied_length(score, 0, 0, &length));
    TB_TEST_EXPECT(length.numerator == 7 && length.denominator == 1);
    TB_TEST_EXPECT(tb_musicxml_tied_length(score, 0, 1, &length));
    TB_TEST_EXPECT(length.numerator == 6 && length.denominator == 1);
    TB_TEST_EXPECT(tb_musicxml_tied_length(score, 0, 3, &length));
    TB_TEST_EXPECT(length.numerator == 1 && length.denominator == 1);
    tb_arena_destroy(arena);
}

/* Each note of a chord is tied to its own sound, in whatever order the next chord is written. */
TB_TEST(musicxml_spans, ties_the_notes_of_chords)
{
#define CHORD_NOTE(letter, type)                                                                   \
    "<note><chord/><pitch><step>" letter "</step><octave>4</octave></pitch><duration>1</duration>" \
    "<tie type=\"" type "\"/></note>"
    static const char music[] =
        NOTE("C", "1", "1", TIED("start")) CHORD_NOTE("E", "start") CHORD_NOTE("G", "start")
            NOTE("G", "1", "1", TIED("stop")) CHORD_NOTE("C", "stop") CHORD_NOTE("F", "stop");
#undef CHORD_NOTE
    static const size_t ties[] = {4, NONE, 3, NONE, NONE, NONE};
    tb_arena *const arena = tb_arena_create(0);
    const tb_musicxml_score *const score = read_score(music, arena);
    size_t count = 0;
    expect_ties(score, ties, TB_TEST_COUNT_OF(ties));
    /* A tie that finds no end still says that it began, and one that finds no beginning that it
     * ended. */
    TB_TEST_EXPECT(tb_musicxml_notes(score, 0, &count)[1].begins_tie);
    TB_TEST_EXPECT(tb_musicxml_notes(score, 0, &count)[5].ends_tie);
    tb_arena_destroy(arena);
}

/* The tie stays in its voice where it can, goes to another where it must, and may change the
 * letter. */
TB_TEST(musicxml_spans, ties_across_voices_and_letters)
{
    static const char music[] =
        NOTE("C", "1", "1", TIED("start")) NOTE("C", "1", "1", TIED("stop")) NOTE(
            "G", "1", "1",
            TIED("start")) "<note><pitch><step>A</step><alter>1</alter><octave>4"
                           "</octave></pitch><duration>1</duration><tie "
                           "type=\"start\"/></note>" BACKUP("4") NOTE("C", "1", "2", TIED("start"))
                               NOTE("C", "1", "2", TIED("stop")) NOTE("D", "1", "2", "") NOTE(
                                   "G", "1", "2",
                                   TIED(
                                       "stop")) "<note><pitch><step>B</step><alter>-1</"
                                                "alter><octave>4</octave></pitch>"
                                                "<duration>1</duration><tie type=\"stop\"/></note>";
    /* In time: C C, C C, G D, A# G, Bb. */
    static const size_t ties[] = {2, 3, NONE, NONE, 7, NONE, 8, NONE, NONE};
    tb_arena *const arena = tb_arena_create(0);
    expect_ties(read_score(music, arena), ties, TB_TEST_COUNT_OF(ties));
    tb_arena_destroy(arena);
}

/* A grace note is tied to the note it leads to, and a rest or a later note is never tied to. */
TB_TEST(musicxml_spans, ties_grace_notes_and_nothing_further)
{
    static const char music[] =
        "<note><grace/><pitch><step>C</step><octave>4</octave></pitch><tie "
        "type=\"start\"/></note>" NOTE(
            "C", "1", "1",
            TIED("stop")
                TIED("start")) "<note><rest/><duration>1</duration></note>" NOTE("C", "1", "1",
                                                                                 TIED("stop"));
    static const size_t ties[] = {1, NONE, NONE, NONE};
    tb_arena *const arena = tb_arena_create(0);
    expect_ties(read_score(music, arena), ties, TB_TEST_COUNT_OF(ties));
    tb_arena_destroy(arena);
}

/* The notes of a broken chord are each held into the whole one, and sound until its end. */
TB_TEST(musicxml_spans, ties_a_broken_chord_into_the_whole)
{
    static const char music[] = NOTE("C", "1", "1", TIED("start"))
        NOTE("E", "1", "1", TIED("start")) NOTE("G", "1", "1", TIED("start"))
            NOTE("C", "4", "1",
                 TIED("stop")) "<note><chord/><pitch><step>E</step><octave>4</octave></"
                               "pitch><duration>4</duration>"
                               "<tie "
                               "type=\"stop\"/></note><note><chord/><pitch><step>G</"
                               "step><octave>4</octave>"
                               "</pitch><duration>4</duration><tie type=\"stop\"/></note>";
    static const size_t ties[] = {3, 4, 5, NONE, NONE, NONE};
    tb_arena *const arena = tb_arena_create(0);
    const tb_musicxml_score *const score = read_score(music, arena);
    tb_fraction length = TB_FRACTION_ZERO;
    expect_ties(score, ties, TB_TEST_COUNT_OF(ties));
    TB_TEST_EXPECT(tb_musicxml_tied_length(score, 0, 0, &length));
    TB_TEST_EXPECT(length.numerator == 7 && length.denominator == 1);
    TB_TEST_EXPECT(tb_musicxml_tied_length(score, 0, 2, &length));
    TB_TEST_EXPECT(length.numerator == 5 && length.denominator == 1);
    tb_arena_destroy(arena);
}

/* A tie is not held past its own sound struck again, nor further than the next measure. */
TB_TEST(musicxml_spans, holds_no_tie_too_far)
{
#define NEXT "</measure><measure number=\"2\">"
    static const char *const rows[] = {
        NOTE("C", "1", "1", TIED("start")) NOTE("D", "1", "1", "") NOTE("C", "1", "1", "")
            NOTE("C", "1", "1", TIED("stop")),
        NOTE("C", "1", "1", TIED("start")) NEXT NOTE("D", "1", "1", "") NEXT NOTE("D", "1", "1", "")
            NOTE("C", "1", "1", TIED("stop"))};
#undef NEXT
    static const size_t ties[] = {NONE, NONE, NONE, NONE};
    tb_arena *const arena = tb_arena_create(0);
    for (size_t index = 0; index < TB_TEST_COUNT_OF(rows); index++)
    {
        TB_TEST_CONTEXT("row %zu", index);
        expect_ties(read_score(rows[index], arena), ties, TB_TEST_COUNT_OF(ties));
    }
    tb_arena_destroy(arena);
}

TB_TEST(musicxml_spans, joins_slurs)
{
    static const char music[] = NOTE("C", "1", "1", SLUR("1", "start"))
        NOTE("D", "1", "1", SLUR("2", "start") SLUR("1", "stop") SLUR("1", "start"))
            NOTE("E", "1", "1", SLUR("2", "stop") SLUR("1", "continue"))
                NOTE("F", "1", "1", "<slur type=\"stop\"/>");
    tb_arena *const arena = tb_arena_create(0);
    size_t count = 0;
    const tb_musicxml_span *const slurs = tb_musicxml_slurs(read_score(music, arena), 0, &count);
    TB_TEST_REQUIRE_UINT(count, ==, 3);
    expect_span(&slurs[0], 0, 1, 1);
    expect_span(&slurs[1], 1, 2, 2);
    expect_span(&slurs[2], 1, 3, 1);
    tb_arena_destroy(arena);
}

/* A note that ends a slur and begins the next of its number may say so in either order. */
TB_TEST(musicxml_spans, ends_a_slur_before_it_begins_the_next)
{
    static const char music[] = NOTE("C", "1", "1", SLUR("1", "start"))
        NOTE("D", "1", "1", SLUR("1", "start") SLUR("1", "stop"))
            NOTE("E", "1", "1", SLUR("1", "stop"));
    tb_arena *const arena = tb_arena_create(0);
    size_t count = 0;
    const tb_musicxml_span *const slurs = tb_musicxml_slurs(read_score(music, arena), 0, &count);
    TB_TEST_REQUIRE_UINT(count, ==, 2);
    expect_span(&slurs[0], 0, 1, 1);
    expect_span(&slurs[1], 1, 2, 1);
    tb_arena_destroy(arena);
}

/* The end is in the voice written first, and the beginning in the one written after it. */
TB_TEST(musicxml_spans, joins_a_slur_whose_end_is_written_first)
{
    static const char music[] = NOTE("C", "1", "1", "") NOTE("D", "1", "1", SLUR("1", "stop"))
        BACKUP("2") NOTE("E", "1", "2", SLUR("1", "start")) NOTE("F", "1", "2", "");
    tb_arena *const arena = tb_arena_create(0);
    size_t count = 0;
    const tb_musicxml_span *const slurs = tb_musicxml_slurs(read_score(music, arena), 0, &count);
    TB_TEST_REQUIRE_UINT(count, ==, 1);
    expect_span(&slurs[0], 1, 2, 1);
    tb_arena_destroy(arena);
}

TB_TEST(musicxml_spans, keeps_slurs_that_lack_an_end)
{
    static const char music[] =
        NOTE("C", "1", "1", SLUR("3", "stop")) NOTE("D", "1", "1", SLUR("16", "start"));
    tb_arena *const arena = tb_arena_create(0);
    const tb_musicxml_score *const score = read_score(music, arena);
    size_t count = 0;
    const tb_musicxml_span *const slurs = tb_musicxml_slurs(score, 0, &count);
    TB_TEST_REQUIRE_UINT(count, ==, 2);
    expect_span(&slurs[0], NONE, 0, 3);
    expect_span(&slurs[1], 1, NONE, 16);
    TB_TEST_EXPECT(tb_musicxml_tuplets(score, 0, &count) == NULL && count == 0);
    tb_arena_destroy(arena);
}

/* Two voices have triplets at once, both of number 1, and one has another within it. */
TB_TEST(musicxml_spans, joins_tuplets_in_their_voices)
{
    static const char music[] =
        NOTE("C", "1", "1", TUPLET("1", "start")) NOTE("D", "1", "1", TUPLET("2", "start"))
            NOTE("E", "1", "1", TUPLET("2", "stop")) NOTE("F", "1", "1", TUPLET("1", "stop"))
                BACKUP("4") NOTE("G", "1", "2", TUPLET("1", "start")) NOTE("A", "1", "2", "")
                    NOTE("B", "1", "2", TUPLET("1", "stop"));
    tb_arena *const arena = tb_arena_create(0);
    size_t count = 0;
    const tb_musicxml_span *const tuplets =
        tb_musicxml_tuplets(read_score(music, arena), 0, &count);
    /* In time: C G, D A, E B, F. */
    TB_TEST_REQUIRE_UINT(count, ==, 3);
    expect_span(&tuplets[0], 0, 6, 1);
    expect_span(&tuplets[1], 1, 5, 1);
    expect_span(&tuplets[2], 2, 4, 2);
    tb_arena_destroy(arena);
}

/* More open at once than any score has: the oldest lacks its end, and all are kept. */
TB_TEST(musicxml_spans, bears_slurs_that_are_never_ended)
{
    static char music[TEXT_CAPACITY / 2];
    tb_arena *const arena = tb_arena_create(0);
    size_t length = 0;
    size_t count = 0;
    const tb_musicxml_span *slurs = NULL;
    for (size_t index = 0; index < 40; index++)
    {
        length += tb_fmt_buffer(music + length, sizeof(music) - length, "%s",
                                NOTE("C", "1", "1", SLUR("1", "start")));
    }
    (void)tb_fmt_buffer(music + length, sizeof(music) - length, "%s",
                        NOTE("C", "1", "1", SLUR("1", "stop")));
    slurs = tb_musicxml_slurs(read_score(music, arena), 0, &count);
    TB_TEST_REQUIRE_UINT(count, ==, 40);
    for (size_t index = 0; index < count; index++)
    {
        expect_span(&slurs[index], index, index == 39 ? 40 : NONE, 1);
    }
    tb_arena_destroy(arena);
}
