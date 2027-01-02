/* A score as it is performed: what each thing that a musician reads becomes in the notes and the
 * changes that instruments are given. */
#include "badger/score.h"

#include "badger/arena.h"
#include "badger/file.h"
#include "badger/fmt.h"
#include "badger/instrument_catalog.h"
#include "badger/language.h"
#include "badger/str.h"
#include "badger/test.h"

#include <math.h>

#define TEXT_CAPACITY ((size_t)16384)
#define NEAR 0.011
#define PIANO                                                                                      \
    "<score-instrument id=\"I1\"><instrument-name>Piano</instrument-name></score-instrument>"
#define FLUTE                                                                                      \
    "<score-instrument id=\"I1\"><instrument-name>Flute</instrument-name></score-instrument>"
/* Divisions of 8 a quarter, so that a length of 1 is a 32nd. */
#define BEGIN                                                                                      \
    "<attributes><divisions>8</divisions><key><fifths>1</fifths></key>"                            \
    "<time><beats>4</beats><beat-type>4</beat-type></time></attributes>"
#define PITCH(step, octave) "<pitch><step>" step "</step><octave>" octave "</octave></pitch>"
#define NOTE(step, length, type, rest)                                                             \
    "<note>" PITCH(step, "4") "<duration>" length "</duration><voice>1</voice><type>" type         \
                              "</type>" rest "</note>"
#define SIGNS(signs) "<notations>" signs "</notations>"
#define QUARTER(step, signs) NOTE(step, "8", "quarter", SIGNS(signs))
#define GRACE(step) "<note><grace/>" PITCH(step, "4") "<voice>1</voice><type>eighth</type></note>"
#define DYNAMICS(name)                                                                             \
    "<direction><direction-type><dynamics><" name "/></dynamics></direction-type></direction>"
#define WEDGE(type)                                                                                \
    "<direction><direction-type><wedge type=\"" type "\"/></direction-type></direction>"
#define PEDAL(type)                                                                                \
    "<direction><direction-type><pedal type=\"" type "\"/></direction-type></direction>"

typedef struct fixture
{
    tb_arena *arena;
    const tb_musicxml_score *score;
    tb_sequence *piece;
} fixture;

static const tb_musicxml_score *read_score(tb_arena *arena, const char *instruments,
                                           const char *music)
{
    static char text[TEXT_CAPACITY];
    tb_musicxml_error error = TB_ZERO;
    const tb_musicxml_score *score = NULL;
    const size_t length =
        tb_fmt_buffer(text, sizeof(text),
                      "<score-partwise version=\"4.0\"><part-list><score-part id=\"P1\"><part-name>"
                      "Part</part-name>%s</score-part></part-list><part id=\"P1\">"
                      "<measure number=\"1\">%s</measure></part></score-partwise>",
                      instruments, music);
    (void)tb_musicxml_read(text, length, NULL, arena, &score, &error);
    TB_TEST_CONTEXT("%zu:%zu %s: %s, not %s", error.line, error.column, error.element, error.reason,
                    error.value);
    TB_TEST_REQUIRE(score != NULL);
    return score;
}

static fixture perform_with(const char *instruments, const char *music,
                            const tb_score_options *options)
{
    fixture made = TB_ZERO;
    tb_musicxml_error error = TB_ZERO;
    made.arena = tb_arena_create(0);
    made.score = read_score(made.arena, instruments, music);
    TB_TEST_REQUIRE_UINT(tb_score_perform(made.score, options, NULL, &made.piece, &error), ==,
                         TB_MUSICXML_OK);
    TB_TEST_EXPECT_STRING(error.reason != NULL ? error.reason : "", ==, "");
    return made;
}

/* Perform music for a flute, in G major. */
#define PERFORM(music) perform_with(FLUTE, BEGIN music, NULL)

static void end(fixture *made)
{
    tb_sequence_destroy(made->piece);
    tb_arena_destroy(made->arena);
}

static size_t say_time(char *text, size_t room, tb_fraction time)
{
    return time.denominator == 1 ? tb_fmt_buffer(text, room, "%lld", (long long)time.numerator)
                                 : tb_fmt_buffer(text, room, "%lld/%lld", (long long)time.numerator,
                                                 (long long)time.denominator);
}

/* The notes of the first track, each `key@when+length`, and its articulation after it unless it is
 * the usual. */
static void expect_notes(const fixture *made, const char *expected)
{
    char actual[2048] = {0};
    size_t at = 0;
    for (size_t index = 0; index < tb_sequence_note_count(made->piece, 0); index++)
    {
        const tb_sequence_note note = tb_sequence_note_at(made->piece, 0, index);
        at += tb_fmt_buffer(actual + at, sizeof(actual) - at, "%s%g@", index > 0 ? " " : "",
                            (double)note.note);
        at += say_time(actual + at, sizeof(actual) - at, note.at);
        at += tb_fmt_buffer(actual + at, sizeof(actual) - at, "+");
        at += say_time(actual + at, sizeof(actual) - at, note.length);
        if (note.articulation != TB_ARTICULATION_NORMAL)
        {
            at += tb_fmt_buffer(actual + at, sizeof(actual) - at, ":%s",
                                tb_articulation_name(note.articulation));
        }
    }
    TB_TEST_EXPECT_STRING(actual, ==, expected);
}

/* The changes of a kind in the first track, each `value@when`, or `from>value@when+length`. */
static void expect_changes(const fixture *made, tb_music_event_kind kind, const char *expected)
{
    char actual[1024] = {0};
    size_t at = 0;
    for (size_t index = 0; index < tb_sequence_change_count(made->piece, 0); index++)
    {
        const tb_sequence_change change = tb_sequence_change_at(made->piece, 0, index);
        if (change.kind != kind)
        {
            continue;
        }
        at += tb_fmt_buffer(actual + at, sizeof(actual) - at, "%s", at > 0 ? " " : "");
        if (change.length.numerator > 0)
        {
            at += tb_fmt_buffer(actual + at, sizeof(actual) - at, "%g>", (double)change.from);
        }
        at += tb_fmt_buffer(actual + at, sizeof(actual) - at, "%g@",
                            kind == TB_MUSIC_INSTRUMENT ? (double)change.index
                                                        : (double)change.value);
        at += say_time(actual + at, sizeof(actual) - at, change.at);
        if (change.length.numerator > 0)
        {
            at += tb_fmt_buffer(actual + at, sizeof(actual) - at, "+");
            at += say_time(actual + at, sizeof(actual) - at, change.length);
        }
    }
    TB_TEST_EXPECT_STRING(actual, ==, expected);
}

static void expect_velocities(const fixture *made, const double *expected, size_t count)
{
    TB_TEST_REQUIRE_UINT(tb_sequence_note_count(made->piece, 0), ==, count);
    for (size_t index = 0; index < count; index++)
    {
        TB_TEST_CONTEXT("note %zu", index);
        TB_TEST_EXPECT_FLOAT_NEAR((double)tb_sequence_note_at(made->piece, 0, index).velocity,
                                  expected[index], NEAR);
    }
}

/* ---------------------------------------------------------------------------
 * Notes and time.
 * ------------------------------------------------------------------------- */

TB_TEST(score, notes_are_played_as_they_sound)
{
    fixture made = perform_with(
        FLUTE,
        "<attributes><divisions>8</divisions><transpose><chromatic>-2</chromatic></transpose>"
        "</attributes>" NOTE(
            "C", "8", "quarter",
            "") "<note><rest/><duration>8</duration></note>"
                "<note>" PITCH(
                    "E", "4") "<duration>8</duration><tie type=\"start\"/></note>"
                              "<note>" PITCH(
                                  "E", "4") "<duration>8</duration><tie type=\"stop\"/></note>",
        NULL);
    /* A part for an instrument in B flat; and two tied notes are one. */
    expect_notes(&made, "58@0+1 62@2+2");
    TB_TEST_EXPECT_STRING(tb_sequence_track_name(made.piece, 0), ==, "Part");
    TB_TEST_EXPECT_FLOAT(tb_fraction_to_double(tb_sequence_end(made.piece)), ==, 4.0);
    end(&made);
}

TB_TEST(score, a_repeat_is_played_out)
{
    fixture made = PERFORM(DYNAMICS("p") QUARTER("C", "") DYNAMICS("f") QUARTER(
        "D", "") "<barline><repeat direction=\"backward\"/></barline>");
    const double velocities[] = {0.39, 0.76, 0.39, 0.76};
    expect_notes(&made, "60@0+1 62@1+1 60@2+1 62@3+1");
    /* Each time at the loudness that is written there. */
    expect_velocities(&made, velocities, TB_TEST_COUNT_OF(velocities));
    end(&made);
}

TB_TEST(score, tempos_and_time_signatures_are_the_scores)
{
    fixture made = perform_with(
        FLUTE,
        "<attributes><divisions>8</divisions><time><beats>3</beats><beat-type>4</beat-type></time>"
        "</attributes><sound tempo=\"90\"/>" QUARTER("C", "")
            QUARTER("D", "") "<sound tempo=\"60\"/>" QUARTER("E", ""),
        NULL);
    TB_TEST_REQUIRE_UINT(tb_sequence_tempo_count(made.piece), ==, 2);
    TB_TEST_EXPECT_FLOAT(tb_sequence_tempo_at(made.piece, 0).quarters_per_minute, ==, 90.0);
    TB_TEST_EXPECT_FLOAT(tb_sequence_tempo_at(made.piece, 1).quarters_per_minute, ==, 60.0);
    TB_TEST_REQUIRE_UINT(tb_sequence_meter_count(made.piece), ==, 1);
    TB_TEST_EXPECT_UINT(tb_sequence_meter_at(made.piece, 0).beats, ==, 3);
    end(&made);
}

TB_TEST(score, a_fermata_doubles_its_note)
{
    const char *const music = BEGIN QUARTER("C", "") QUARTER("D", "<fermata/>") QUARTER("E", "");
    fixture made = perform_with(FLUTE, music, NULL);
    TB_TEST_REQUIRE_UINT(tb_sequence_tempo_count(made.piece), ==, 3);
    TB_TEST_EXPECT_FLOAT(tb_sequence_tempo_at(made.piece, 1).quarters_per_minute, ==, 60.0);
    TB_TEST_EXPECT_FLOAT(tb_fraction_to_double(tb_sequence_tempo_at(made.piece, 1).at), ==, 1.0);
    TB_TEST_EXPECT_FLOAT(tb_sequence_tempo_at(made.piece, 2).quarters_per_minute, ==, 120.0);
    TB_TEST_EXPECT_FLOAT(tb_fraction_to_double(tb_sequence_tempo_at(made.piece, 2).at), ==, 2.0);
    end(&made);
    made = perform_with(FLUTE, music, TB_TEMPORARY(tb_score_options, .no_fermatas = true));
    TB_TEST_EXPECT_UINT(tb_sequence_tempo_count(made.piece), ==, 1);
    end(&made);
}

/* ---------------------------------------------------------------------------
 * How loud.
 * ------------------------------------------------------------------------- */

TB_TEST(score, a_dynamic_holds_until_the_next)
{
    fixture made = PERFORM(QUARTER("C", "") DYNAMICS("pp") QUARTER("D", "") QUARTER("E", "")
                               DYNAMICS("ff") QUARTER("F", ""));
    const double velocities[] = {0.63, 0.26, 0.26, 0.88};
    expect_velocities(&made, velocities, TB_TEST_COUNT_OF(velocities));
    end(&made);
}

TB_TEST(score, a_hairpin_goes_to_what_follows_it)
{
    fixture made = PERFORM(DYNAMICS("p") WEDGE("crescendo") QUARTER("C", "") QUARTER("D", "")
                               WEDGE("stop") DYNAMICS("f") QUARTER("E", ""));
    const double velocities[] = {0.39, 0.575, 0.76};
    expect_velocities(&made, velocities, TB_TEST_COUNT_OF(velocities));
    end(&made);
    /* To a step less where nothing says; and one that is never ended is none. */
    made = PERFORM(DYNAMICS("f") WEDGE("diminuendo") QUARTER("C", "") QUARTER("D", "") WEDGE("stop")
                       QUARTER("E", "") WEDGE("crescendo") QUARTER("F", ""));
    const double fewer[] = {0.76, 0.684, 0.608, 0.608};
    expect_velocities(&made, fewer, TB_TEST_COUNT_OF(fewer));
    end(&made);
}

TB_TEST(score, a_sudden_accent_is_of_its_note_alone)
{
    fixture made = PERFORM(DYNAMICS("p") QUARTER("C", "") DYNAMICS("sfz") QUARTER("D", "") QUARTER(
        "E", "<dynamics><f/></dynamics>") QUARTER("F", "<articulations><accent/></articulations>"));
    const double velocities[] = {0.39, 0.88, 0.76, 0.468};
    expect_velocities(&made, velocities, TB_TEST_COUNT_OF(velocities));
    end(&made);
    made = PERFORM(DYNAMICS("mf") DYNAMICS("fp") QUARTER("C", "") QUARTER("D", ""));
    const double falling[] = {0.76, 0.39};
    expect_velocities(&made, falling, TB_TEST_COUNT_OF(falling));
    end(&made);
}

TB_TEST(score, what_a_file_says_to_a_player_comes_first)
{
    const char *const music =
        BEGIN "<direction><direction-type><dynamics><p/></dynamics></direction-type>"
              "<sound dynamics=\"100\"/></direction>" QUARTER(
                  "C", "") "<note dynamics=\"50\">" PITCH("D", "4") "<duration>8</duration></note>";
    fixture made = perform_with(FLUTE, music, NULL);
    const double velocities[] = {0.709, 0.354};
    expect_velocities(&made, velocities, TB_TEST_COUNT_OF(velocities));
    end(&made);
    made = perform_with(FLUTE, music, TB_TEMPORARY(tb_score_options, .no_dynamics = true));
    const double even[] = {0.63, 0.63};
    expect_velocities(&made, even, TB_TEST_COUNT_OF(even));
    end(&made);
}

/* ---------------------------------------------------------------------------
 * How a note is struck and left.
 * ------------------------------------------------------------------------- */

TB_TEST(score, articulations_shorten_notes)
{
    const char *const music = BEGIN QUARTER("C", "<articulations><staccato/></articulations>")
        QUARTER("D", "<articulations><staccatissimo/></articulations>")
            QUARTER("E", "<articulations><detached-legato/></articulations>")
                QUARTER("F", "<articulations><tenuto/></articulations>");
    fixture made = perform_with(FLUTE, music, NULL);
    expect_notes(&made, "60@0+1/2 62@1+1/4 64@2+3/4 65@3+1");
    end(&made);
    made = perform_with(FLUTE, music, TB_TEMPORARY(tb_score_options, .no_articulations = true));
    expect_notes(&made, "60@0+1 62@1+1 64@2+1 65@3+1");
    end(&made);
}

#define SLURRED                                                                                    \
    BEGIN QUARTER("C", "<slur type=\"start\"/>") QUARTER("D", "")                                  \
        QUARTER("E", "<slur type=\"stop\"/>") QUARTER("F", "")

TB_TEST(score, slurred_notes_are_joined)
{
    fixture made = perform_with(FLUTE, SLURRED, NULL);
    expect_notes(&made, "60@0+65/64 62@1+65/64:legato 64@2+1:legato 65@3+1");
    end(&made);
    /* Each note of a piano is struck, and they only meet. */
    made = perform_with(PIANO, SLURRED, NULL);
    expect_notes(&made, "60@0+65/64 62@1+65/64 64@2+1 65@3+1");
    end(&made);
}

TB_TEST(score, a_guitarists_hands_are_heard)
{
    fixture made = PERFORM(
        QUARTER("C", "<technical><hammer-on type=\"start\">H</hammer-on></technical>")
            QUARTER("D", "<technical><hammer-on type=\"stop\"/></technical><slide type=\"start\"/>")
                QUARTER("F", "<slide type=\"stop\"/>")
                    QUARTER("G", "<technical><harmonic/></technical>"));
    expect_notes(&made, "60@0+65/64 62@1+65/64:legato 65@2+1:slide 67@3+1:harmonic");
    end(&made);
    made = PERFORM(NOTE("C", "8", "quarter", "<notehead>x</notehead>")
                       NOTE("D", "8", "quarter", "<notehead parentheses=\"yes\">normal</notehead>")
                           QUARTER("E", "<technical><stopped/></technical>"));
    const double velocities[] = {0.63, 0.315, 0.63};
    expect_notes(&made, "60@0+1:mute 62@1+1:ghost 64@2+1:mute");
    expect_velocities(&made, velocities, TB_TEST_COUNT_OF(velocities));
    end(&made);
}

TB_TEST(score, bends_bend)
{
    fixture made =
        PERFORM(QUARTER("C", "<technical><bend><bend-alter>2</bend-alter></bend></technical>")
                    QUARTER("D", "<technical><bend><bend-alter>1</bend-alter><pre-bend/></bend>"
                                 "<bend><bend-alter>-1</bend-alter><release/></bend></technical>"));
    /* Up in the first half and back with the next note; and one struck bent, and let down. */
    expect_changes(&made, TB_MUSIC_BEND, "0>2@0+1/2 0@1 1@1 1>0@3/2+1/4 0@2");
    end(&made);
    made = PERFORM(QUARTER("C", "<articulations><scoop/></articulations>")
                       QUARTER("D", "<articulations><falloff/></articulations>"));
    expect_changes(&made, TB_MUSIC_BEND, "-1>0@0+1/4 0>-4@3/2+1/2 0@2");
    end(&made);
}

/* ---------------------------------------------------------------------------
 * What is not written out.
 * ------------------------------------------------------------------------- */

#define ORNAMENT(name) "<ornaments><" name "/></ornaments>"

TB_TEST(score, ornaments_are_notes_of_the_key)
{
    /* In G major, where F is sharp. */
    fixture made = PERFORM(NOTE("E", "4", "eighth", SIGNS(ORNAMENT("trill-mark"))));
    expect_notes(&made, "64@0+1/8 66@1/8+1/8 64@1/4+1/8 66@3/8+1/8");
    end(&made);
    made = PERFORM(QUARTER("C", ORNAMENT("mordent")) QUARTER("E", ORNAMENT("inverted-mordent")));
    expect_notes(&made, "60@0+1/8 59@1/8+1/8 60@1/4+3/4 64@1+1/8 66@9/8+1/8 64@5/4+3/4");
    end(&made);
    made = PERFORM(QUARTER("E", ORNAMENT("turn")) QUARTER("B", ORNAMENT("delayed-inverted-turn")));
    expect_notes(&made, "66@0+1/8 64@1/8+1/8 62@1/4+1/8 64@3/8+5/8 "
                        "71@1+1/2 69@3/2+1/8 71@13/8+1/8 72@7/4+1/8 71@15/8+1/8");
    end(&made);
    made = perform_with(FLUTE, BEGIN QUARTER("C", ORNAMENT("turn")),
                        TB_TEMPORARY(tb_score_options, .no_ornaments = true));
    expect_notes(&made, "60@0+1");
    end(&made);
}

TB_TEST(score, tremolos_beat_as_their_strokes_say)
{
    fixture made = PERFORM(NOTE(
        "C", "4", "eighth", SIGNS("<ornaments><tremolo type=\"single\">1</tremolo></ornaments>")));
    expect_notes(&made, "60@0+1/4 60@1/4+1/4");
    end(&made);
    made = PERFORM(NOTE("C", "4", "quarter",
                        SIGNS("<ornaments><tremolo type=\"start\">2</tremolo></ornaments>"))
                       NOTE("E", "4", "quarter",
                            SIGNS("<ornaments><tremolo type=\"stop\">2</tremolo></ornaments>")));
    expect_notes(&made, "60@0+1/4 64@1/4+1/4 60@1/2+1/4 64@3/4+1/4");
    end(&made);
}

#define CHORD(step, rest)                                                                          \
    "<note><chord/>" PITCH(step, "4") "<duration>8</duration><voice>1</voice>" rest "</note>"

TB_TEST(score, a_spread_chord_is_played_from_its_lowest_note)
{
    fixture made = PERFORM(QUARTER("C", "<arpeggiate/>") CHORD("E", SIGNS("<arpeggiate/>"))
                               CHORD("G", SIGNS("<arpeggiate/>")));
    expect_notes(&made, "60@0+1 64@1/24+23/24 67@1/12+11/12");
    end(&made);
    made = PERFORM(QUARTER("C", "<arpeggiate direction=\"down\"/>")
                       CHORD("E", SIGNS("<arpeggiate direction=\"down\"/>")));
    expect_notes(&made, "60@1/24+23/24 64@0+1");
    end(&made);
}

TB_TEST(score, grace_notes_come_just_before_the_beat)
{
    fixture made = PERFORM(QUARTER("C", "") GRACE("D") GRACE("E") QUARTER("F", ""));
    expect_notes(&made, "60@0+1 62@3/4+1/8 64@7/8+1/8 65@1+1");
    end(&made);
    /* There is nothing before the beginning: then they are on the beat, and the note waits. */
    made = PERFORM(GRACE("D") GRACE("E") QUARTER("F", ""));
    expect_notes(&made, "62@0+1/8 64@1/8+1/8 65@1/4+3/4");
    end(&made);
}

TB_TEST(score, the_pedal_goes_down_and_up)
{
    const char *const music =
        BEGIN PEDAL("start") QUARTER("C", "") PEDAL("change") QUARTER("D", "") PEDAL("stop");
    fixture made = perform_with(PIANO, music, NULL);
    expect_changes(&made, TB_MUSIC_SUSTAIN, "1@0 0@1 1@1 0@2");
    end(&made);
    made = perform_with(PIANO, music, TB_TEMPORARY(tb_score_options, .no_pedal = true));
    expect_changes(&made, TB_MUSIC_SUSTAIN, "");
    end(&made);
}

/* ---------------------------------------------------------------------------
 * Instruments.
 * ------------------------------------------------------------------------- */

#define INSTRUMENT(id, name, rest)                                                                 \
    "<score-instrument id=\"" id "\"><instrument-name>" name "</instrument-name>" rest             \
    "</score-instrument>"
#define MIDI(id, rest) "<midi-instrument id=\"" id "\">" rest "</midi-instrument>"
#define DRUM(step, octave, instrument)                                                             \
    "<note><unpitched><display-step>" step "</display-step><display-octave>" octave                \
    "</display-octave></unpitched><duration>8</duration>" instrument "</note>"

TB_TEST(score, drums_are_keys_of_the_kit)
{
    fixture made = perform_with(INSTRUMENT("I1", "Cowbell", "") INSTRUMENT("I2", "Snare Drum", "")
                                    MIDI("I1", "<midi-unpitched>57</midi-unpitched>"),
                                BEGIN DRUM("C", "5", "<instrument id=\"I1\"/>")
                                    DRUM("C", "5", "<instrument id=\"I2\"/>"),
                                NULL);
    /* As the file says, and else as it is called. */
    expect_notes(&made, "56@0+1 38@1+1");
    TB_TEST_EXPECT(tb_score_is_kit(made.score, 0));
    end(&made);
    /* And else as drummers' staves are written. */
    made = perform_with("", BEGIN DRUM("F", "4", "") DRUM("G", "5", "") DRUM("B", "2", ""), NULL);
    expect_notes(&made, "36@0+1 42@1+1 38@2+1");
    end(&made);
}

static void expect_instrument(const char *instruments, const char *expected)
{
    tb_arena *const arena = tb_arena_create(0);
    const tb_musicxml_score *const score = read_score(arena, instruments, BEGIN QUARTER("C", ""));
    size_t index = 0;
    TB_TEST_CONTEXT("%s", instruments);
    TB_TEST_EXPECT_STRING(tb_score_instrument(score, 0, 0), ==, expected);
    TB_TEST_EXPECT(tb_instrument_catalog_find(expected, &index));
    tb_arena_destroy(arena);
}

TB_TEST(score, a_part_has_the_instrument_it_asks_for)
{
    expect_instrument("", "piano");
    expect_instrument(INSTRUMENT("I1", "x", ""), "piano");
    expect_instrument(INSTRUMENT("I1", "Bass Clarinet", ""), "snes-flute");
    expect_instrument(INSTRUMENT("I1", "5-str. Electric Bass", ""), "bass-guitar");
    expect_instrument(INSTRUMENT("I1", "Piano",
                                 "<instrument-sound>wind.reed.saxophone.alto"
                                 "</instrument-sound>")
                          MIDI("I1", "<midi-program>1</midi-program>"),
                      "fusion-lead");
    expect_instrument(INSTRUMENT("I1", "Piano", "") MIDI("I1", "<midi-program>27</midi-program>"),
                      "jazz-guitar");
    expect_instrument(INSTRUMENT("I1", "Kit", "") MIDI("I1", "<midi-channel>10</midi-channel>"),
                      "jazz-drums");
}

TB_TEST(score, every_program_has_an_instrument_of_the_catalog)
{
    for (uint32_t program = 0; program <= 128; program++)
    {
        size_t index = 0;
        TB_TEST_CONTEXT("%u", (unsigned)program);
        TB_TEST_EXPECT(
            tb_instrument_catalog_find(tb_instrument_catalog_of_program(program), &index));
    }
}

#define DOUBLER                                                                                    \
    INSTRUMENT("I1", "Flute", "")                                                                  \
    INSTRUMENT("I2", "Alto Sax", "") MIDI("I1", "<volume>50</volume><pan>-90</pan>")
#define DOUBLED                                                                                    \
    BEGIN NOTE("C", "8", "quarter", "") "<note>" PITCH(                                            \
        "D", "4") "<duration>8</duration><instrument "                                             \
                  "id=\"I2\"/></note><note>" PITCH("E", "4") "<duration>8</"                       \
                                                             "duration><instrument "               \
                                                             "id=\"I2\"/></"                       \
                                                             "note><note>" PITCH(                  \
                                                                 "F", "4") "<"                     \
                                                                           "d"                     \
                                                                           "u"                     \
                                                                           "r"                     \
                                                                           "a"                     \
                                                                           "t"                     \
                                                                           "i"                     \
                                                                           "o"                     \
                                                                           "n"                     \
                                                                           ">"                     \
                                                                           "8"                     \
                                                                           "<"                     \
                                                                           "/"                     \
                                                                           "d"                     \
                                                                           "u"                     \
                                                                           "r"                     \
                                                                           "a"                     \
                                                                           "t"                     \
                                                                           "i"                     \
                                                                           "o"                     \
                                                                           "n"                     \
                                                                           ">"                     \
                                                                           "<"                     \
                                                                           "i"                     \
                                                                           "n"                     \
                                                                           "s"                     \
                                                                           "t"                     \
                                                                           "r"                     \
                                                                           "u"                     \
                                                                           "m"                     \
                                                                           "e"                     \
                                                                           "n"                     \
                                                                           "t"                     \
                                                                           " "                     \
                                                                           "i"                     \
                                                                           "d"                     \
                                                                           "="                     \
                                                                           "\"I1\"/></note>"

static const char *choose_lead(void *user, const tb_musicxml_score *score, size_t part,
                               size_t instrument, const char *usual)
{
    size_t *const asked = (size_t *)user;
    (void)score;
    (void)part;
    (*asked)++;
    return instrument == 0 ? "nes-lead" : usual;
}

static const char *choose_nothing(void *user, const tb_musicxml_score *score, size_t part,
                                  size_t instrument, const char *usual)
{
    (void)user;
    (void)score;
    (void)part;
    (void)instrument;
    (void)usual;
    return "no such thing";
}

/* How loud each side of a band is for a while. */
static void listen(tb_band *band, double *left, double *right)
{
    float sound[2 * 480] = {0};
    *left = 0.0;
    *right = 0.0;
    for (size_t block = 0; block < 150; block++)
    {
        tb_band_render(band, sound, 480, 2);
        for (size_t frame = 0; frame < 480; frame++)
        {
            *left += fabs((double)sound[2 * frame]);
            *right += fabs((double)sound[2 * frame + 1]);
        }
    }
}

TB_TEST(score, a_band_is_made_for_a_score_and_plays_it)
{
    fixture made = perform_with(DOUBLER, DOUBLED, NULL);
    tb_band *band = NULL;
    size_t asked = 0;
    double left = 0.0;
    double right = 0.0;
    expect_changes(&made, TB_MUSIC_INSTRUMENT, "1@1 0@3");
    TB_TEST_REQUIRE_UINT(tb_band_create(NULL, &band), ==, TB_BAND_OK);
    TB_TEST_REQUIRE_UINT(tb_score_add_parts(band, made.score, NULL, NULL), ==, TB_BAND_OK);
    TB_TEST_EXPECT_UINT(tb_band_part_count(band), ==, 1);
    TB_TEST_EXPECT_STRING(tb_band_part_name(band, 0), ==, "Part");
    TB_TEST_EXPECT_POINTER(tb_band_instrument(band, 0, 1), !=, NULL);
    TB_TEST_REQUIRE_UINT(tb_band_play(band, made.piece), ==, TB_BAND_OK);
    listen(band, &left, &right);
    TB_TEST_EXPECT(left > 1.0);
    TB_TEST_EXPECT(right < left / 100.0);
    /* It is for a band with no parts. */
    TB_TEST_EXPECT_UINT(tb_score_add_parts(band, made.score, NULL, NULL), ==, TB_BAND_INVALID);
    tb_band_destroy(band);

    /* The same score, by another choice of instruments. */
    TB_TEST_REQUIRE_UINT(tb_band_create(NULL, &band), ==, TB_BAND_OK);
    TB_TEST_REQUIRE_UINT(tb_score_add_parts(band, made.score, choose_lead, &asked), ==, TB_BAND_OK);
    TB_TEST_EXPECT_UINT(asked, ==, 2);
    TB_TEST_REQUIRE_UINT(tb_band_play(band, made.piece), ==, TB_BAND_OK);
    listen(band, &left, &right);
    TB_TEST_EXPECT(left > 1.0);
    tb_band_destroy(band);

    TB_TEST_REQUIRE_UINT(tb_band_create(NULL, &band), ==, TB_BAND_OK);
    TB_TEST_EXPECT_UINT(tb_score_add_parts(band, made.score, choose_nothing, NULL), ==,
                        TB_BAND_NOT_FOUND);
    tb_band_destroy(band);
    end(&made);
}

/* A score that cannot be played says why, and makes no piece. */
TB_TEST(score, a_score_whose_repeats_lead_nowhere_is_refused)
{
    tb_arena *const arena = tb_arena_create(0);
    tb_musicxml_error error = TB_ZERO;
    tb_sequence *piece = NULL;
    const tb_musicxml_score *const score =
        read_score(arena, FLUTE, BEGIN QUARTER("C", "") "<sound dalsegno=\"nowhere\"/>");
    TB_TEST_EXPECT_UINT(tb_score_perform(score, NULL, NULL, &piece, &error), ==,
                        TB_MUSICXML_INVALID);
    TB_TEST_EXPECT_POINTER(piece, ==, NULL);
    TB_TEST_EXPECT_UINT(error.fault, ==, TB_MUSICXML_FAULT_REPEAT);
    tb_arena_destroy(arena);
}

/* A score goes to a file in one call, each part to another beside it where that is asked for, and
 * one that cannot be played makes none. */
TB_TEST(score, a_score_is_rendered_to_a_file)
{
    tb_arena *const arena = tb_arena_create(0);
    const tb_band_export_options stems = {
        .format = TB_SOUND_FORMAT_S16, .channels = 2, .most_tail = 0.5, .with_stems = true};
    const tb_score_export_options options = {.rate = 22050, .file = &stems};
    const tb_score_export_options wrong = {.rate = 1};
    const tb_score_export_options unknown = {.choose = choose_nothing};
    tb_band_export_report report = TB_ZERO;
    char directory[512] = {0};
    char path[600] = {0};
    const tb_musicxml_score *score = read_score(
        arena, FLUTE, BEGIN QUARTER("C", "") QUARTER("D", "") QUARTER("E", "") QUARTER("F", ""));
    TB_TEST_REQUIRE_UINT(
        tb_fs_temp_directory(TB_LITERAL(tb_path_view){NULL, 0}, directory, sizeof(directory)), ==,
        TB_FS_OK);
    (void)tb_fmt_buffer(path, sizeof(path), "%s/tune.wav", directory);
    TB_TEST_REQUIRE_UINT(tb_score_export(score, path, &options, &report), ==, TB_BAND_EXPORT_OK);
    TB_TEST_EXPECT_UINT(report.files, ==, 3);
    TB_TEST_EXPECT_FLOAT_NEAR(report.seconds, 2.0 + report.tail, 0.01);
    TB_TEST_EXPECT(report.peak > 0.01f);
    TB_TEST_EXPECT_UINT(tb_fs_remove(tb_path_from_string(path)), ==, TB_FS_OK);
    (void)tb_fmt_buffer(path, sizeof(path), "%s/tune-1-Part.wav", directory);
    TB_TEST_EXPECT_UINT(tb_fs_remove(tb_path_from_string(path)), ==, TB_FS_OK);
    (void)tb_fmt_buffer(path, sizeof(path), "%s/tune-room.wav", directory);
    TB_TEST_EXPECT_UINT(tb_fs_remove(tb_path_from_string(path)), ==, TB_FS_OK);

    TB_TEST_EXPECT_UINT(tb_score_export(score, path, &wrong, &report), ==, TB_BAND_EXPORT_INVALID);
    TB_TEST_EXPECT_UINT(tb_score_export(score, path, &unknown, &report), ==,
                        TB_BAND_EXPORT_INVALID);
    TB_TEST_EXPECT_STRING(report.message, ==, "no band could be made for the score: not found");
    score = read_score(arena, FLUTE, BEGIN QUARTER("C", "") "<sound dalsegno=\"nowhere\"/>");
    TB_TEST_EXPECT_UINT(tb_score_export(score, path, NULL, NULL), ==, TB_BAND_EXPORT_INVALID);
    TB_TEST_EXPECT_UINT(tb_fs_remove(tb_path_from_string(directory)), ==, TB_FS_OK);
    tb_arena_destroy(arena);
}
