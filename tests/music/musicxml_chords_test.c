/* Chord symbols: what each is made of without reading the letters that are
 * printed, the tones it comes to, and when it holds. */
#include "badger/arena.h"
#include "badger/fmt.h"
#include "badger/musicxml.h"
#include "badger/test.h"

#include <stdint.h>

#define TEXT_CAPACITY ((size_t)32768)
#define NOTE(length)                                                                               \
    "<note><pitch><step>C</step><octave>4</octave></pitch><duration>" length "</duration></note>"
#define ROOT(letter) "<root><root-step>" letter "</root-step></root>"
#define KIND(kind) "<kind>" kind "</kind>"
#define CHORD(letter, kind) "<harmony>" ROOT(letter) KIND(kind) "</harmony>"
#define DEGREE(value, alter, type)                                                                 \
    "<degree><degree-value>" value "</degree-value><degree-alter>" alter                           \
    "</degree-alter><degree-type>" type "</degree-type></degree>"

static const tb_musicxml_score *read_music(const char *music, tb_arena *arena,
                                           tb_musicxml_error *error)
{
    static char text[TEXT_CAPACITY];
    const tb_musicxml_score *score = NULL;
    const size_t length = tb_fmt_buffer(
        text, sizeof(text),
        "<score-partwise version=\"4.0\"><part-list><score-part id=\"P1\"><part-name>A</part-name>"
        "</score-part></part-list><part id=\"P1\"><measure number=\"1\">%s</measure></part>"
        "</score-partwise>",
        music);
    (void)tb_musicxml_read(text, length, NULL, arena, &score, error);
    return score;
}

static const tb_musicxml_score *read_score(const char *music, tb_arena *arena)
{
    tb_musicxml_error error = TB_ZERO;
    const tb_musicxml_score *const score = read_music(music, arena, &error);
    TB_TEST_CONTEXT("%zu:%zu %s %s", error.line, error.column, error.element, error.reason);
    TB_TEST_REQUIRE(score != NULL);
    return score;
}

static void expect_time(tb_fraction actual, int64_t numerator, int64_t denominator)
{
    TB_TEST_EXPECT_INT(actual.numerator, ==, numerator);
    TB_TEST_EXPECT_INT(actual.denominator, ==, denominator);
}

/* Hold a chord's tones to a list: `1=0 3=4 5=7`. */
static void expect_tones(const tb_musicxml_chord *chord, const char *expected)
{
    char actual[256] = {0};
    size_t length = 0;
    for (size_t index = 0; index < chord->tone_count; index++)
    {
        const tb_musicxml_tone *const tone = &chord->tones[index];
        length += tb_fmt_buffer(actual + length, sizeof(actual) - length, "%s%u=%lld",
                                index > 0 ? " " : "", (unsigned)tone->degree,
                                (long long)tone->semitones.numerator);
        TB_TEST_EXPECT_INT(tone->semitones.denominator, ==, 1);
    }
    TB_TEST_EXPECT_STRING(actual, ==, expected);
}

/* Dm7 | G7(b9) | Cmaj9, and then G7/B: each part of them told apart. */
TB_TEST(musicxml_chords, tells_a_chord_apart)
{
    static const char music[] = CHORD("D", "minor-seventh") NOTE("4") "<harmony>" ROOT(
        "G") "<kind text=\"7\">dominant</kind>" DEGREE("9", "-1", "add") "</harmony>" NOTE("4")
        CHORD("C", "major-ninth")
            NOTE("2") "<harmony><root><root-step>B</root-step>"
                      "<root-alter>-1</root-alter></root>" KIND(
                          "dominant") "<inversion>1</inversion><bass>"
                                      "<bass-step>F</bass-step><bass-alter>1</bass-alter></bass></"
                                      "harmony>" NOTE("2");
    tb_arena *const arena = tb_arena_create(0);
    size_t count = 0;
    const tb_musicxml_chord *const chords = tb_musicxml_chords(read_score(music, arena), 0, &count);
    TB_TEST_REQUIRE_UINT(count, ==, 4);
    TB_TEST_EXPECT_INT(chords[0].root_step, ==, 'D');
    TB_TEST_EXPECT_UINT(chords[0].kind, ==, TB_MUSICXML_CHORD_MINOR_SEVENTH);
    TB_TEST_EXPECT_INT(chords[0].bass_step, ==, 0);
    TB_TEST_EXPECT_INT(chords[0].inversion, ==, -1);
    TB_TEST_EXPECT(chords[0].degrees == NULL && chords[0].degree_count == 0);
    expect_time(chords[0].root_alter, 0, 1);
    expect_time(chords[0].place.onset, 0, 1);
    expect_time(chords[0].length, 4, 1);
    expect_tones(&chords[0], "1=0 3=3 5=7 7=10");
    TB_TEST_EXPECT_INT(chords[1].root_step, ==, 'G');
    TB_TEST_EXPECT_UINT(chords[1].kind, ==, TB_MUSICXML_CHORD_DOMINANT);
    TB_TEST_EXPECT(tb_text_equal(chords[1].kind_text, TB_TEXT("7")));
    TB_TEST_REQUIRE_UINT(chords[1].degree_count, ==, 1);
    TB_TEST_EXPECT_UINT(chords[1].degrees[0].value, ==, 9);
    TB_TEST_EXPECT_UINT(chords[1].degrees[0].change, ==, TB_MUSICXML_DEGREE_ADD);
    expect_time(chords[1].degrees[0].alter, -1, 1);
    expect_time(chords[1].place.onset, 4, 1);
    expect_tones(&chords[1], "1=0 3=4 5=7 7=10 9=13");
    expect_tones(&chords[2], "1=0 3=4 5=7 7=11 9=14");
    expect_time(chords[2].length, 2, 1);
    expect_time(chords[3].root_alter, -1, 1);
    TB_TEST_EXPECT_INT(chords[3].inversion, ==, 1);
    TB_TEST_EXPECT_INT(chords[3].bass_step, ==, 'F');
    expect_time(chords[3].bass_alter, 1, 1);
    expect_time(chords[3].length, 2, 1);
    tb_arena_destroy(arena);
}

TB_TEST(musicxml_chords, knows_the_tones_of_each_kind)
{
    typedef struct kind_case
    {
        const char *name;
        const char *tones;
    } kind_case;
    /* In the order of the enumeration. */
    static const kind_case rows[] = {
        {"major", "1=0 3=4 5=7"},
        {"minor", "1=0 3=3 5=7"},
        {"augmented", "1=0 3=4 5=8"},
        {"diminished", "1=0 3=3 5=6"},
        {"dominant", "1=0 3=4 5=7 7=10"},
        {"major-seventh", "1=0 3=4 5=7 7=11"},
        {"minor-seventh", "1=0 3=3 5=7 7=10"},
        {"diminished-seventh", "1=0 3=3 5=6 7=9"},
        {"augmented-seventh", "1=0 3=4 5=8 7=10"},
        {"half-diminished", "1=0 3=3 5=6 7=10"},
        {"major-minor", "1=0 3=3 5=7 7=11"},
        {"major-sixth", "1=0 3=4 5=7 6=9"},
        {"minor-sixth", "1=0 3=3 5=7 6=9"},
        {"dominant-ninth", "1=0 3=4 5=7 7=10 9=14"},
        {"major-ninth", "1=0 3=4 5=7 7=11 9=14"},
        {"minor-ninth", "1=0 3=3 5=7 7=10 9=14"},
        {"dominant-11th", "1=0 3=4 5=7 7=10 9=14 11=17"},
        {"major-11th", "1=0 3=4 5=7 7=11 9=14 11=17"},
        {"minor-11th", "1=0 3=3 5=7 7=10 9=14 11=17"},
        {"dominant-13th", "1=0 3=4 5=7 7=10 9=14 11=17 13=21"},
        {"major-13th", "1=0 3=4 5=7 7=11 9=14 11=17 13=21"},
        {"minor-13th", "1=0 3=3 5=7 7=10 9=14 11=17 13=21"},
        {"suspended-second", "1=0 2=2 5=7"},
        {"suspended-fourth", "1=0 4=5 5=7"},
        {"Neapolitan", ""},
        {"Italian", ""},
        {"French", ""},
        {"German", ""},
        {"pedal", ""},
        {"power", "1=0 5=7"},
        {"Tristan", ""},
        {"other", "1=0"},
        {"none", ""},
    };
    tb_arena *const arena = tb_arena_create(0);
    TB_TEST_REQUIRE_UINT(TB_TEST_COUNT_OF(rows), ==, TB_MUSICXML_CHORD_NONE + 1);
    for (size_t index = 0; index < TB_TEST_COUNT_OF(rows); index++)
    {
        char music[256] = {0};
        size_t count = 0;
        const tb_musicxml_chord *chord = NULL;
        (void)tb_fmt_buffer(music, sizeof(music), "<harmony>%s<kind>%s</kind></harmony>", ROOT("C"),
                            rows[index].name);
        TB_TEST_CONTEXT("%s", rows[index].name);
        chord = tb_musicxml_chords(read_score(music, arena), 0, &count);
        TB_TEST_REQUIRE_UINT(count, ==, 1);
        TB_TEST_EXPECT_UINT(chord->kind, ==, index);
        TB_TEST_EXPECT_STRING(tb_musicxml_chord_kind_name(chord->kind), ==, rows[index].name);
        expect_tones(chord, rows[index].tones);
    }
    TB_TEST_EXPECT_STRING(
        tb_musicxml_chord_kind_name((tb_musicxml_chord_kind)(TB_MUSICXML_CHORD_NONE + 1)), ==,
        "unknown kind");
    tb_arena_destroy(arena);
}

TB_TEST(musicxml_chords, changes_tones_by_degrees)
{
    typedef struct degree_case
    {
        const char *chord;
        const char *tones;
    } degree_case;
    static const degree_case rows[] = {
        /* C7(b5), C(add9), C7(no3), C7(#11): added, by what a dominant chord would have. */
        {KIND("dominant") DEGREE("5", "-1", "alter"), "1=0 3=4 5=6 7=10"},
        {KIND("major") DEGREE("9", "0", "add"), "1=0 3=4 5=7 9=14"},
        {KIND("dominant") DEGREE("3", "0", "subtract"), "1=0 5=7 7=10"},
        {KIND("dominant") DEGREE("11", "1", "add"), "1=0 3=4 5=7 7=10 11=18"},
        {KIND("minor") DEGREE("7", "0", "add"), "1=0 3=3 5=7 7=10"},
        {KIND("minor") DEGREE("7", "1", "add"), "1=0 3=3 5=7 7=11"},
        /* C6/9, and C9sus4 as programs write it. */
        {KIND("major-sixth") DEGREE("9", "0", "add"), "1=0 3=4 5=7 6=9 9=14"},
        {KIND("suspended-fourth") DEGREE("9", "0", "add") DEGREE("7", "0", "add"),
         "1=0 4=5 5=7 7=10 9=14"},
        /* An alteration is from the kind's own: a diminished chord's fifth is 6 already. */
        {KIND("diminished") DEGREE("5", "1", "alter"), "1=0 3=3 5=7"},
        /* What the kind lacks and is altered is added. */
        {KIND("dominant") DEGREE("9", "-1", "alter"), "1=0 3=4 5=7 7=10 9=13"},
        /* C7alt: both fifths, and both ninths. */
        {KIND("dominant") DEGREE("5", "-1", "alter") DEGREE("5", "1", "alter")
             DEGREE("9", "-1", "alter") DEGREE("9", "1", "alter"),
         "1=0 3=4 5=6 5=8 7=10 9=13 9=15"},
        {KIND("dominant-ninth") DEGREE("9", "-1", "alter") DEGREE("9", "1", "add"),
         "1=0 3=4 5=7 7=10 9=13 9=15"},
        /* Leaving out what is not there changes nothing. */
        {KIND("major") DEGREE("7", "0", "subtract"), "1=0 3=4 5=7"},
        /* One that is made of its degrees alone, and one that is no chord. */
        {KIND("other") DEGREE("4", "0", "add") DEGREE("7", "0", "add"), "1=0 4=5 7=10"},
        {KIND("none") DEGREE("4", "0", "add"), ""},
    };
    tb_arena *const arena = tb_arena_create(0);
    for (size_t index = 0; index < TB_TEST_COUNT_OF(rows); index++)
    {
        char music[1024] = {0};
        size_t count = 0;
        (void)tb_fmt_buffer(music, sizeof(music), "<harmony>%s%s</harmony>%s", ROOT("C"),
                            rows[index].chord, CHORD("C", "major"));
        TB_TEST_CONTEXT("%s", rows[index].chord);
        expect_tones(tb_musicxml_chords(read_score(music, arena), 0, &count), rows[index].tones);
        /* The next chord's tones are its own. */
        expect_tones(&tb_musicxml_chords(read_score(music, arena), 0, &count)[1], "1=0 3=4 5=7");
    }
    tb_arena_destroy(arena);
}

/* Several in a measure, with and without notes of their own, by offset and out of order. */
TB_TEST(musicxml_chords, places_chords_in_time)
{
    static const char music[] =
        "<attributes><divisions>2</divisions></attributes>" CHORD("C", "major") "<harmony>" ROOT(
            "D") KIND("minor") "<offset>3</offset></harmony>" NOTE("8") "<harmony>" ROOT("E")
            KIND("minor") "<offset>-4</offset><staff>2</staff></harmony>" CHORD("F", "major")
                NOTE("2");
    static const char letters[] = "CDEF";
    static const int64_t onsets[][2] = {{0, 1}, {3, 2}, {2, 1}, {4, 1}};
    static const int64_t lengths[][2] = {{3, 2}, {1, 2}, {2, 1}, {1, 1}};
    tb_arena *const arena = tb_arena_create(0);
    const tb_musicxml_score *const score = read_score(music, arena);
    size_t count = 0;
    const tb_musicxml_chord *const chords = tb_musicxml_chords(score, 0, &count);
    TB_TEST_REQUIRE_UINT(count, ==, 4);
    for (size_t index = 0; index < count; index++)
    {
        TB_TEST_CONTEXT("chord %zu", index);
        TB_TEST_EXPECT_INT(chords[index].root_step, ==, letters[index]);
        expect_time(chords[index].place.onset, onsets[index][0], onsets[index][1]);
        expect_time(chords[index].length, lengths[index][0], lengths[index][1]);
        TB_TEST_EXPECT_UINT(chords[index].place.staff, ==, index == 2 ? 2 : 0);
        TB_TEST_EXPECT(
            tb_text_equal(tb_xml_name(tb_musicxml_document(score), chords[index].place.node),
                          TB_TEXT("harmony")));
    }
    for (int64_t half = 0; half < 12; half++)
    {
        static const size_t held[] = {0, 0, 0, 1, 2, 2, 2, 2, 3, 3, 3, 3};
        tb_fraction time = TB_FRACTION_ZERO;
        TB_TEST_REQUIRE(tb_fraction_make(half, 2, &time));
        TB_TEST_CONTEXT("half %lld", (long long)half);
        TB_TEST_EXPECT(tb_musicxml_chord_at(score, 0, time) == &chords[held[half]]);
    }
    {
        const tb_fraction before = {-1, 1};
        TB_TEST_EXPECT(tb_musicxml_chord_at(score, 0, before) == NULL);
    }
    tb_arena_destroy(arena);
}

/* A polychord is a stack, and another reading of a chord does not take its place. */
TB_TEST(musicxml_chords, keeps_stacks_and_alternates)
{
    static const char music[] = "<harmony>" ROOT("D") KIND("major") ROOT("C")
        KIND("dominant") "</harmony><harmony type=\"alternate\">" ROOT("A")
            KIND("minor") "</harmony>" NOTE("4");
    tb_arena *const arena = tb_arena_create(0);
    const tb_musicxml_score *const score = read_score(music, arena);
    const tb_fraction one = {1, 1};
    size_t count = 0;
    const tb_musicxml_chord *const chords = tb_musicxml_chords(score, 0, &count);
    TB_TEST_REQUIRE_UINT(count, ==, 3);
    for (size_t index = 0; index < count; index++)
    {
        static const char letters[] = "DCA";
        static const uint32_t stacks[] = {0, 1, 0};
        TB_TEST_CONTEXT("chord %zu", index);
        TB_TEST_EXPECT_INT(chords[index].root_step, ==, letters[index]);
        TB_TEST_EXPECT_UINT(chords[index].stack, ==, stacks[index]);
        TB_TEST_EXPECT(chords[index].is_alternate == (index == 2));
        expect_time(chords[index].length, 4, 1);
    }
    TB_TEST_EXPECT(tb_musicxml_chord_at(score, 0, one) == &chords[0]);
    tb_arena_destroy(arena);
}

TB_TEST(musicxml_chords, reads_numerals_and_functions)
{
    static const char music[] =
        "<harmony><numeral><numeral-root>2</numeral-root><numeral-alter>-1</numeral-alter>"
        "</numeral>" KIND("major") "</harmony><harmony><function>V</function>" KIND(
            "dominant") "</harmony>";
    tb_arena *const arena = tb_arena_create(0);
    const tb_musicxml_score *const score = read_score(music, arena);
    size_t count = 0;
    const tb_musicxml_chord *const chords = tb_musicxml_chords(score, 0, &count);
    TB_TEST_REQUIRE_UINT(count, ==, 2);
    TB_TEST_EXPECT_UINT(chords[0].numeral, ==, 2);
    TB_TEST_EXPECT_INT(chords[0].root_step, ==, 0);
    expect_time(chords[0].root_alter, -1, 1);
    TB_TEST_EXPECT(tb_text_equal(chords[1].function, TB_TEXT("V")));
    TB_TEST_EXPECT_UINT(chords[1].numeral, ==, 0);
    expect_time(chords[1].length, 0, 1);
    tb_arena_destroy(arena);
}

TB_TEST(musicxml_chords, has_none_where_there_are_none)
{
    tb_arena *const arena = tb_arena_create(0);
    const tb_musicxml_score *const score = read_score(NOTE("1"), arena);
    const tb_fraction zero = TB_FRACTION_ZERO;
    size_t count = 9;
    TB_TEST_EXPECT(tb_musicxml_chords(score, 0, &count) == NULL);
    TB_TEST_EXPECT_UINT(count, ==, 0);
    TB_TEST_EXPECT(tb_musicxml_chord_at(score, 0, zero) == NULL);
    tb_arena_destroy(arena);
}

/* An alto saxophone's A7 is a C7, and a trumpet's F#m is an Em. */
TB_TEST(musicxml_chords, spells_roots_as_they_sound)
{
    typedef struct letter_case
    {
        const char *transpose;
        char step;
        int64_t alter;
        char sounding_step;
        int64_t sounding_alter;
    } letter_case;
    static const letter_case rows[] = {
        {"<diatonic>-5</diatonic><chromatic>-9</chromatic>", 'A', 0, 'C', 0},
        {"<diatonic>-1</diatonic><chromatic>-2</chromatic>", 'F', 1, 'E', 0},
        {"<diatonic>-1</diatonic><chromatic>-2</chromatic>", 'C', 0, 'B', -1},
    };
    tb_arena *const arena = tb_arena_create(0);
    for (size_t index = 0; index < TB_TEST_COUNT_OF(rows); index++)
    {
        const tb_fraction zero = TB_FRACTION_ZERO;
        char music[256] = {0};
        tb_fraction alter = TB_FRACTION_ZERO;
        tb_musicxml_pitch pitch = TB_ZERO;
        const tb_musicxml_score *score = NULL;
        alter.numerator = rows[index].alter;
        (void)tb_fmt_buffer(music, sizeof(music),
                            "<attributes><transpose>%s</transpose></attributes>",
                            rows[index].transpose);
        TB_TEST_CONTEXT("row %zu", index);
        score = read_score(music, arena);
        TB_TEST_REQUIRE(tb_musicxml_concert_letter(
            rows[index].step, alter, tb_musicxml_transposition_at(score, 0, 1, zero), &pitch));
        TB_TEST_EXPECT_INT(pitch.step, ==, rows[index].sounding_step);
        expect_time(pitch.alter, rows[index].sounding_alter, 1);
        TB_TEST_REQUIRE(tb_musicxml_concert_letter(rows[index].step, alter, NULL, &pitch));
        TB_TEST_EXPECT_INT(pitch.step, ==, rows[index].step);
    }
    tb_arena_destroy(arena);
}

TB_TEST(musicxml_chords, tells_what_is_beyond_it)
{
    static const char *const rows[][2] = {
        {ROOT("C") KIND("major") DEGREE("4294967295", "0", "add"), "degree-value"},
        {ROOT("C") KIND("major") DEGREE("9", "99999999999999999999", "add"), "degree-alter"},
        {ROOT("C") KIND("major") DEGREE("9", "9223372036854775807", "add"), "root"},
        {ROOT("C") KIND("major") "<inversion>2147483648</inversion>", "inversion"},
        {ROOT("C") KIND("major") "<offset>99999999999999999999</offset>", "offset"},
        {ROOT("C") KIND("major") "<staff>65</staff>", "staff"},
        {"<root><root-step>C</root-step><root-alter>99999999999999999999</root-alter></root>" KIND(
             "major"),
         "root-alter"},
    };
    static char many[TEXT_CAPACITY / 2];
    tb_arena *const arena = tb_arena_create(0);
    size_t length = 0;
    size_t count = 0;
    tb_musicxml_error error = TB_ZERO;
    for (size_t index = 0; index < TB_TEST_COUNT_OF(rows); index++)
    {
        char music[1024] = {0};
        (void)tb_fmt_buffer(music, sizeof(music), "<harmony>%s</harmony>", rows[index][0]);
        TB_TEST_CONTEXT("%s", rows[index][0]);
        TB_TEST_EXPECT(read_music(music, arena, &error) == NULL);
        TB_TEST_EXPECT_UINT(error.result, ==, TB_MUSICXML_TOO_LARGE);
        TB_TEST_EXPECT_UINT(error.fault, ==, TB_MUSICXML_FAULT_RANGE);
        TB_TEST_EXPECT_STRING(error.element, ==, rows[index][1]);
    }
    /* As many degrees as a chord may have, and then one more. */
    length = tb_fmt_buffer(many, sizeof(many), "<harmony>%s", ROOT("C") KIND("major"));
    for (size_t index = 0; index < TB_MUSICXML_MOST_DEGREES; index++)
    {
        length +=
            tb_fmt_buffer(many + length, sizeof(many) - length, "%s", DEGREE("9", "0", "add"));
    }
    (void)tb_fmt_buffer(many + length, sizeof(many) - length, "</harmony>");
    TB_TEST_EXPECT_UINT(tb_musicxml_chords(read_score(many, arena), 0, &count)->tone_count, ==,
                        TB_MUSICXML_MOST_DEGREES + 3);
    (void)tb_fmt_buffer(many + length, sizeof(many) - length, "%s</harmony>",
                        DEGREE("9", "0", "add"));
    TB_TEST_EXPECT(read_music(many, arena, &error) == NULL);
    TB_TEST_EXPECT_UINT(error.fault, ==, TB_MUSICXML_FAULT_RANGE);
    tb_arena_destroy(arena);
}

/* A barre of F over six strings, drawn from the third fret of a guitar on. */
TB_TEST(musicxml_chords, tells_how_a_chord_is_fingered)
{
    static const char music[] = "<harmony>" ROOT("G") KIND("major") ROOT("C")
        KIND("minor") "<frame "
                      "unplayed=\"x\"><frame-strings>6</frame-strings><frame-frets>5</frame-frets>"
                      "<first-fret>3</first-fret><frame-note><string>6</string><fret>3</fret>"
                      "<fingering>1</fingering><barre type=\"start\"/></frame-note><frame-note>"
                      "<string>1</string><fret>3</fret><barre "
                      "type=\"stop\"/></frame-note></frame></harmony>"
                      "<harmony>" ROOT("E")
                          KIND("minor") "<frame><frame-strings>6</frame-strings>"
                                        "<frame-frets>4</frame-frets><frame-note><string>5</"
                                        "string><fret>0</fret></frame-note>"
                                        "</frame></harmony>" CHORD("A", "minor");
    tb_arena *const arena = tb_arena_create(0);
    size_t count = 0;
    const tb_musicxml_chord *const chords = tb_musicxml_chords(read_score(music, arena), 0, &count);
    const tb_musicxml_diagram *diagram = NULL;
    TB_TEST_REQUIRE_UINT(count, ==, 4);
    diagram = chords[0].diagram;
    TB_TEST_REQUIRE(diagram != NULL && chords[2].diagram != NULL);
    TB_TEST_EXPECT(chords[1].diagram == diagram && chords[3].diagram == NULL);
    TB_TEST_EXPECT_UINT(diagram->strings, ==, 6);
    TB_TEST_EXPECT_UINT(diagram->frets, ==, 5);
    TB_TEST_EXPECT_UINT(diagram->first_fret, ==, 3);
    TB_TEST_EXPECT(tb_text_equal(diagram->unplayed, TB_TEXT("x")));
    TB_TEST_REQUIRE_UINT(diagram->note_count, ==, 2);
    TB_TEST_EXPECT_UINT(diagram->notes[0].string, ==, 6);
    TB_TEST_EXPECT_UINT(diagram->notes[0].fret, ==, 3);
    TB_TEST_EXPECT(tb_text_equal(diagram->notes[0].finger, TB_TEXT("1")));
    TB_TEST_EXPECT_UINT(diagram->notes[0].barre, ==, TB_MUSICXML_END_START);
    TB_TEST_EXPECT_UINT(diagram->notes[1].finger.length, ==, 0);
    TB_TEST_EXPECT_UINT(diagram->notes[1].barre, ==, TB_MUSICXML_END_STOP);
    diagram = chords[2].diagram;
    TB_TEST_EXPECT_UINT(diagram->first_fret, ==, 1);
    TB_TEST_REQUIRE_UINT(diagram->note_count, ==, 1);
    TB_TEST_EXPECT_UINT(diagram->notes[0].string, ==, 5);
    TB_TEST_EXPECT_UINT(diagram->notes[0].fret, ==, 0);
    TB_TEST_EXPECT_UINT(diagram->notes[0].barre, ==, TB_MUSICXML_END_NONE);
    tb_arena_destroy(arena);
}

/* Each number of a diagram may be beyond what can be held, and the error says where. */
TB_TEST(musicxml_chords, refuses_a_diagram_beyond_measure)
{
    static const char *const names[] = {"frame-strings", "frame-frets", "first-fret", "fret"};
    for (size_t index = 0; index < TB_TEST_COUNT_OF(names); index++)
    {
        char music[1024] = {0};
        tb_arena *const arena = tb_arena_create(0);
        tb_musicxml_error error = TB_ZERO;
        (void)tb_fmt_buffer(music, sizeof(music),
                            "<harmony>" ROOT("G")
                                KIND("major") "<frame><frame-strings>%s</frame-strings>"
                                              "<frame-frets>%s</frame-frets><first-fret>%s</"
                                              "first-fret><frame-note><string>1</string>"
                                              "<fret>%s</fret></frame-note></frame></harmony>",
                            index == 0 ? "99999999999" : "6", index == 1 ? "99999999999" : "4",
                            index == 2 ? "99999999999" : "2", index == 3 ? "99999999999" : "3");
        TB_TEST_CONTEXT("%s", names[index]);
        TB_TEST_EXPECT(read_music(music, arena, &error) == NULL);
        TB_TEST_EXPECT_STRING(error.element, ==, names[index]);
        tb_arena_destroy(arena);
    }
}
