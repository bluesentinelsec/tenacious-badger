/* What sounds when a score is played: which notes are struck, in which order,
 * when in seconds, and for how long. */
#include "badger/arena.h"
#include "badger/fmt.h"
#include "badger/musicxml.h"
#include "badger/test.h"

#include "test_allocator.h"

#include <stdint.h>

#define TEXT_CAPACITY ((size_t)32768)
#define TOLERANCE 1e-9
#define PITCH(step) "<pitch><step>" step "</step><octave>4</octave></pitch>"
#define NOTE(step, length) "<note>" PITCH(step) "<duration>" length "</duration></note>"
#define TYPED(step, length, type)                                                                  \
    "<note>" PITCH(step) "<duration>" length "</duration><type>" type "</type></note>"
#define TIED(step, length, ties)                                                                   \
    "<note>" PITCH(step) "<duration>" length "</duration>" ties "</note>"
#define START "<tie type=\"start\"/>"
#define STOP "<tie type=\"stop\"/>"
#define REPEAT "<barline><repeat direction=\"backward\"/></barline>"
#define NEXT "</measure><measure number=\"2\">"
#define DIVISIONS(count) "<attributes><divisions>" count "</divisions></attributes>"
#define SWING(first, second)                                                                       \
    "<sound><swing><first>" first "</first><second>" second "</second></swing></sound>"

static const tb_musicxml_score *read_score(const char *music, tb_arena *arena)
{
    static char text[TEXT_CAPACITY];
    tb_musicxml_error error = TB_ZERO;
    const tb_musicxml_score *score = NULL;
    const size_t length = tb_fmt_buffer(
        text, sizeof(text),
        "<score-partwise version=\"4.0\"><part-list><score-part id=\"P1\"><part-name>A</part-name>"
        "</score-part><score-part id=\"P2\"><part-name>B</part-name></score-part></part-list>"
        "<part id=\"P1\"><measure number=\"1\">%s</measure></part></score-partwise>",
        music);
    (void)tb_musicxml_read(text, length, NULL, arena, &score, &error);
    TB_TEST_CONTEXT("%zu:%zu %s %s", error.line, error.column, error.element, error.reason);
    TB_TEST_REQUIRE(score != NULL);
    return score;
}

static void play(const char *music, const tb_musicxml_playing *playing, tb_arena *arena,
                 tb_musicxml_playback *playback)
{
    tb_musicxml_error error = TB_ZERO;
    TB_TEST_REQUIRE_UINT(
        tb_musicxml_play(read_score(music, arena), playing, NULL, arena, playback, &error), ==,
        TB_MUSICXML_OK);
    TB_TEST_EXPECT_STRING(error.reason, ==, "");
}

/* Hold what is played to a list of `letter@when+length`, in quarter notes, the letters those of
 * the first part: `C@0+1 D@1+2/3`. */
static void expect_events(const char *music, const tb_musicxml_playing *playing,
                          const char *expected)
{
    char actual[512] = {0};
    size_t length = 0;
    tb_arena *const arena = tb_arena_create(0);
    tb_musicxml_playback playback = TB_ZERO;
    const tb_musicxml_score *const score = read_score(music, arena);
    size_t count = 0;
    const tb_musicxml_note *const notes = tb_musicxml_notes(score, 0, &count);
    TB_TEST_REQUIRE_UINT(tb_musicxml_play(score, playing, NULL, arena, &playback, NULL), ==,
                         TB_MUSICXML_OK);
    for (size_t index = 0; index < playback.event_count; index++)
    {
        const tb_musicxml_event *const event = &playback.events[index];
        TB_TEST_REQUIRE_UINT(event->note, <, count);
        length += tb_fmt_buffer(actual + length, sizeof(actual) - length, "%s%c@%lld",
                                index > 0 ? " " : "", notes[event->note].step,
                                (long long)event->played.numerator);
        if (event->played.denominator != 1)
        {
            length += tb_fmt_buffer(actual + length, sizeof(actual) - length, "/%lld",
                                    (long long)event->played.denominator);
        }
        length += tb_fmt_buffer(actual + length, sizeof(actual) - length, "+%lld",
                                (long long)event->quarters.numerator);
        if (event->quarters.denominator != 1)
        {
            length += tb_fmt_buffer(actual + length, sizeof(actual) - length, "/%lld",
                                    (long long)event->quarters.denominator);
        }
    }
    TB_TEST_EXPECT_STRING(actual, ==, expected);
    tb_arena_destroy(arena);
}

TB_TEST(musicxml_playback, plays_notes_in_the_order_of_the_music)
{
    /* Rests and cues are silent, a chord is struck together, and a repeat is struck again. */
    expect_events(
        NOTE("C", "1") "<note><chord/>" PITCH(
            "E") "<duration>1</duration></note>"
                 "<note><rest/><duration>1</duration></"
                 "note><note><cue/>" PITCH("G") "<duration>1</duration></note><note><grace/"
                                                ">" PITCH("F") "</note>" NOTE("A", "1") REPEAT,
        NULL, "C@0+1 E@0+1 F@3+0 A@3+1 C@4+1 E@4+1 F@7+0 A@7+1");
}

/* Those that end a measure are played with it: once before each repeat, and at the very end. */
TB_TEST(musicxml_playback, plays_grace_notes_that_end_a_measure)
{
    expect_events(NOTE("C", "1") "<note><grace/>" PITCH("D") "</note>" REPEAT NEXT NOTE(
                      "E", "1") "<note><grace/>" PITCH("F") "</note>",
                  NULL, "C@0+1 D@1+0 C@1+1 D@2+0 E@2+1 F@3+0");
}

TB_TEST(musicxml_playback, holds_what_is_tied)
{
    expect_events(TIED("C", "1", START) TIED("C", "2", STOP START) TIED("C", "1", STOP), NULL,
                  "C@0+4");
    /* Without its other end, a tie holds nothing. */
    expect_events(TIED("C", "1", START) NOTE("D", "1"), NULL, "C@0+1 D@1+1");
    expect_events(TIED("C", "1", STOP) NOTE("D", "1"), NULL, "C@0+1 D@1+1");
}

/* What is tied into a second ending was left open before the repeat went back. */
TB_TEST(musicxml_playback, holds_ties_over_repeats)
{
    static const char endings[] = NOTE("C", "1") TIED("D", "1", START) NEXT
        "<barline location=\"left\"><ending number=\"1\" type=\"start\"/></barline>" TIED(
            "D", "1",
            STOP) "<barline><ending number=\"1\" type=\"stop\"/><repeat "
                  "direction=\"backward\"/></barline>" NEXT
                  "<barline location=\"left\"><ending number=\"2\" type=\"start\"/></barline>" TIED(
                      "D", "2", STOP) "<barline><ending number=\"2\" type=\"stop\"/></barline>";
    /* The repeat begins at a note that is tied to: it is struck when the music comes back. */
    static const char into[] =
        TIED("C", "1", START) NEXT "<barline location=\"left\"><repeat direction=\"forward\"/>"
                                   "</barline>" TIED("C", "1", STOP) REPEAT;
    expect_events(endings, NULL, "C@0+1 D@1+2 C@3+1 D@4+3");
    expect_events(into, NULL, "C@0+2 C@2+1");
    /* A note that is tied to itself over the repeat sounds on. */
    expect_events(TIED("C", "1", STOP START) REPEAT, NULL, "C@0+2");
}

/* A verse may have notes of its own, and a tie that only one time has. */
TB_TEST(musicxml_playback, plays_what_is_for_a_time_that_time)
{
    expect_events("<note time-only=\"1\">" PITCH(
                      "C") "<duration>1</duration></note>"
                           "<backup><duration>1</duration></backup><note time-only=\"2\">" PITCH(
                               "D") "<duration>1</duration></note>" REPEAT,
                  NULL, "C@0+1 D@1+1");
    expect_events(TIED("C", "1", "<tie type=\"start\" time-only=\"2\"/>") TIED("C", "1", STOP)
                      REPEAT,
                  NULL, "C@0+1 C@1+1 C@2+2");
    expect_events(TIED("C", "1", START) TIED("C", "1", "<tie type=\"stop\" time-only=\"1\"/>")
                      REPEAT,
                  NULL, "C@0+2 C@2+1 C@3+1");
}

/* The off-beat is two thirds into the beat, whatever lasts from there or until there. */
TB_TEST(musicxml_playback, swings_what_is_on_the_off_beat)
{
    static const tb_musicxml_playing straight = {0.0, true};
    static const char eighths[] = DIVISIONS("2") SWING("2", "1") TYPED("C", "1", "eighth")
        TYPED("D", "1", "eighth") TYPED("E", "1", "eighth") TYPED("F", "1", "eighth");
    static const char synco[] = DIVISIONS("2") SWING("2", "1") TYPED("C", "1", "eighth")
        TYPED("D", "2", "quarter") TYPED("E", "1", "eighth");
    expect_events(eighths, NULL, "C@0+2/3 D@2/3+1/3 E@1+2/3 F@5/3+1/3");
    expect_events(eighths, &straight, "C@0+1/2 D@1/2+1/2 E@1+1/2 F@3/2+1/2");
    expect_events(synco, NULL, "C@0+2/3 D@2/3+1 E@5/3+1/3");
    /* Sixteenths are left alone, and so is a triplet. */
    expect_events(DIVISIONS("4") SWING("3", "1") TYPED("C", "2", "eighth") TYPED("D", "1", "16th")
                      TYPED("E", "1", "16th"),
                  NULL, "C@0+3/4 D@1/2+1/4 E@3/4+1/4");
    expect_events(DIVISIONS("2") SWING("1", "1") TYPED("C", "1", "eighth")
                      TYPED("D", "1", "eighth"),
                  NULL, "C@0+1/2 D@1/2+1/2");
}

/* A pickup's beats are counted from its end, and a measure that ends off the beat ends there. */
TB_TEST(musicxml_playback, swings_measures_that_are_not_whole)
{
    expect_events("<attributes><divisions>2</divisions><time><beats>4</beats><beat-type>4"
                  "</beat-type></time></attributes>" SWING("2", "1") TYPED("C", "1", "eighth")
                      NEXT TYPED("D", "1", "eighth") TYPED("E", "1", "eighth"),
                  NULL, "C@1/6+1/3 D@1/2+2/3 E@7/6+1/3");
    expect_events("<attributes><divisions>2</divisions><time><beats>3</beats><beat-type>8"
                  "</beat-type></time></attributes>" SWING("2", "1") TYPED("C", "1", "eighth")
                      TYPED("D", "2", "quarter"),
                  NULL, "C@0+2/3 D@2/3+5/6");
}

TB_TEST(musicxml_playback, keeps_time_by_the_tempo)
{
    /* Sixty for two quarters, a hundred and twenty for two, and again. */
    static const char music[] =
        "<sound tempo=\"60\"/>" NOTE("C", "2") "<sound tempo=\"120\"/>" NOTE("D", "2") REPEAT;
    static const double struck[] = {0.0, 2.0, 3.0, 5.0};
    static const double held[] = {2.0, 1.0, 2.0, 1.0};
    tb_arena *const arena = tb_arena_create(0);
    tb_musicxml_playback playback = TB_ZERO;
    play(music, NULL, arena, &playback);
    TB_TEST_EXPECT_UINT(playback.tempo_count, ==, 4);
    TB_TEST_REQUIRE_UINT(playback.event_count, ==, 4);
    TB_TEST_EXPECT_FLOAT_NEAR(playback.duration, 6.0, TOLERANCE);
    for (size_t index = 0; index < playback.event_count; index++)
    {
        const tb_musicxml_event *const event = &playback.events[index];
        TB_TEST_CONTEXT("event %zu", index);
        TB_TEST_EXPECT_FLOAT_NEAR(event->seconds, struck[index], TOLERANCE);
        TB_TEST_EXPECT_FLOAT_NEAR(event->duration, held[index], TOLERANCE);
        TB_TEST_EXPECT_UINT(event->time, ==, index < 2 ? 1 : 2);
        TB_TEST_EXPECT_UINT(tb_musicxml_find_event(&playback, struck[index]), ==, index);
        TB_TEST_EXPECT_FLOAT_NEAR(tb_musicxml_played_at(&playback, struck[index]),
                                  (double)index * 2.0, TOLERANCE);
    }
    TB_TEST_EXPECT_UINT(tb_musicxml_find_event(&playback, 5.5), ==, 4);
    TB_TEST_EXPECT_UINT(tb_musicxml_find_event(&playback, -1.0), ==, 0);
    TB_TEST_EXPECT_FLOAT_NEAR(tb_musicxml_played_at(&playback, 1.0), 1.0, TOLERANCE);
    {
        const tb_fraction at = {3, 1};
        TB_TEST_EXPECT_FLOAT_NEAR(tb_musicxml_seconds_at(&playback, at), 2.5, TOLERANCE);
    }
    tb_arena_destroy(arena);
}

TB_TEST(musicxml_playback, finds_the_tempo_a_score_means)
{
#define METRONOME(number)                                                                          \
    "<direction><direction-type><metronome><beat-unit>half</beat-unit><per-minute>" number         \
    "</per-minute></metronome></direction-type></direction>"
    static const tb_musicxml_playing slow = {90.5, false};
    static const struct
    {
        const char *music;
        const tb_musicxml_playing *playing;
        int64_t numerator;
        int64_t denominator;
    } rows[] = {
        {NOTE("C", "1"), NULL, 120, 1},
        {NOTE("C", "1"), &slow, 181, 2},
        {METRONOME("50") NOTE("C", "1"), &slow, 100, 1},
        {METRONOME("50") "<sound tempo=\"104\"/>" NOTE("C", "1"), NULL, 104, 1},
        {"<sound tempo=\"104\"/>" METRONOME("50") NOTE("C", "1"), NULL, 104, 1},
        {METRONOME("ca. 50") "<sound tempo=\"0\"/>" NOTE("C", "1"), NULL, 120, 1},
        {"<sound tempo=\"100\"/><sound tempo=\"80\" time-only=\"2\"/>" NOTE("C", "1"), NULL, 100,
         1},
    };
    for (size_t index = 0; index < TB_TEST_COUNT_OF(rows); index++)
    {
        tb_arena *const arena = tb_arena_create(0);
        tb_musicxml_playback playback = TB_ZERO;
        TB_TEST_CONTEXT("row %zu", index);
        play(rows[index].music, rows[index].playing, arena, &playback);
        TB_TEST_REQUIRE_UINT(playback.tempo_count, ==, 1);
        TB_TEST_EXPECT_INT(playback.tempos[0].tempo.numerator, ==, rows[index].numerator);
        TB_TEST_EXPECT_INT(playback.tempos[0].tempo.denominator, ==, rows[index].denominator);
        tb_arena_destroy(arena);
    }
}

TB_TEST(musicxml_playback, plays_nothing_of_an_empty_score)
{
    tb_arena *const arena = tb_arena_create(0);
    tb_musicxml_playback playback = TB_ZERO;
    play("", NULL, arena, &playback);
    TB_TEST_EXPECT(playback.events == NULL);
    TB_TEST_EXPECT_UINT(playback.event_count, ==, 0);
    TB_TEST_EXPECT_UINT(playback.tempo_count, ==, 1);
    TB_TEST_EXPECT_FLOAT_NEAR(playback.duration, 0.0, TOLERANCE);
    tb_arena_destroy(arena);
}

TB_TEST(musicxml_playback, tells_why_a_score_cannot_be_played)
{
    tb_arena *const arena = tb_arena_create(0);
    tb_musicxml_playback playback = TB_ZERO;
    tb_musicxml_error error = TB_ZERO;
    TB_TEST_EXPECT_UINT(
        tb_musicxml_play(read_score(NOTE("C", "1") "<sound dalsegno=\"1\"/>", arena), NULL, NULL,
                         arena, &playback, &error),
        ==, TB_MUSICXML_INVALID);
    TB_TEST_EXPECT_UINT(error.fault, ==, TB_MUSICXML_FAULT_REPEAT);
    TB_TEST_EXPECT(playback.tempos == NULL && playback.order.passages == NULL);
    TB_TEST_EXPECT_UINT(
        tb_musicxml_play(
            read_score(
                NOTE("C", "1") NOTE("C", "1") NOTE("C", "1") NOTE("C", "1") NOTE(
                    "C",
                    "1") "<barline><repeat direction=\"backward\" times=\"1000000\"/></barline>",
                arena),
            NULL, NULL, arena, &playback, &error),
        ==, TB_MUSICXML_TOO_LARGE);
    TB_TEST_EXPECT_UINT(error.fault, ==, TB_MUSICXML_FAULT_LIMIT);
    tb_arena_destroy(arena);
}

/* What is borrowed is given back, whichever request is refused. */
TB_TEST(musicxml_playback, reports_running_out_of_memory)
{
    tb_arena *const arena = tb_arena_create(0);
    const tb_musicxml_score *const score =
        read_score("<sound tempo=\"90\"/>" NOTE("C", "1") REPEAT, arena);
    tb_test_allocator tracker = TB_ZERO;
    const tb_allocator allocator = tb_test_allocator_start(&tracker);
    tb_musicxml_result result = TB_MUSICXML_NO_MEMORY;
    size_t successes = 0;
    for (; result == TB_MUSICXML_NO_MEMORY && successes < 100; successes++)
    {
        tb_musicxml_playback playback = TB_ZERO;
        tb_musicxml_error error = TB_ZERO;
        tb_test_allocator_fail_after(&tracker, successes);
        result = tb_musicxml_play(score, NULL, &allocator, arena, &playback, &error);
        TB_TEST_EXPECT(result == TB_MUSICXML_OK || error.fault == TB_MUSICXML_FAULT_MEMORY);
        TB_TEST_EXPECT((result == TB_MUSICXML_OK) == (playback.event_count == 2));
        TB_TEST_EXPECT_UINT(tracker.live_block_count, ==, 0);
        TB_TEST_EXPECT_UINT(tracker.violation_count, ==, 0);
    }
    TB_TEST_EXPECT_UINT(result, ==, TB_MUSICXML_OK);
    /* Five for the order, and five for what is played in it. */
    TB_TEST_EXPECT_UINT(successes, ==, 11);
    tb_arena_destroy(arena);
}
