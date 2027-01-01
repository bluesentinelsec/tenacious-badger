/* What holds in a part from a time on: keys, time signatures, clefs and
 * transpositions, for the whole part or for one staff; and the pitch that
 * sounds beside the one that is written. */
#include "badger/arena.h"
#include "badger/fmt.h"
#include "badger/musicxml.h"
#include "badger/test.h"

#include <stdint.h>

#define TEXT_CAPACITY ((size_t)16384)
#define ONE_PART                                                                                   \
    "<score-partwise version=\"4.0\"><part-list><score-part id=\"P1\"><part-name>A</part-name>"    \
    "</score-part></part-list><part id=\"P1\"><measure number=\"1\">"
#define END_PART "</measure></part></score-partwise>"
#define NEXT_MEASURE "</measure><measure number=\"2\">"
#define ATTRIBUTES(what) "<attributes>" what "</attributes>"
#define NOTE(letter, alter, octave, length, staff)                                                 \
    "<note><pitch><step>" letter "</step><alter>" alter "</alter><octave>" octave                  \
    "</octave></pitch><duration>" length "</duration><staff>" staff "</staff></note>"
#define TIME(beats, type) "<time><beats>" beats "</beats><beat-type>" type "</beat-type></time>"

static const tb_musicxml_score *read_music(const char *music, tb_arena *arena,
                                           tb_musicxml_error *error)
{
    static char text[TEXT_CAPACITY];
    const tb_musicxml_score *score = NULL;
    const size_t length = tb_fmt_buffer(text, sizeof(text), "%s%s%s", ONE_PART, music, END_PART);
    (void)tb_musicxml_read(text, length, NULL, arena, &score, error);
    return score;
}

static const tb_musicxml_score *read_score(const char *music, tb_arena *arena)
{
    tb_musicxml_error error = TB_ZERO;
    const tb_musicxml_score *const score = read_music(music, arena, &error);
    TB_TEST_CONTEXT("%zu:%zu %s \"%s\"", error.line, error.column, error.reason, error.value);
    TB_TEST_REQUIRE(score != NULL);
    return score;
}

static tb_fraction quarters(int64_t numerator, int64_t denominator)
{
    tb_fraction fraction = TB_FRACTION_ZERO;
    TB_TEST_REQUIRE(tb_fraction_make(numerator, denominator, &fraction));
    return fraction;
}

static void expect_fraction(tb_fraction actual, int64_t numerator, int64_t denominator)
{
    TB_TEST_EXPECT_INT(actual.numerator, ==, numerator);
    TB_TEST_EXPECT_INT(actual.denominator, ==, denominator);
}

/* Hold a key to what it alters, from C to B. */
static void expect_alters(const tb_musicxml_key *key, const int *alters)
{
    for (size_t letter = 0; letter < 7; letter++)
    {
        TB_TEST_CONTEXT("letter %zu", letter);
        expect_fraction(key->alters[letter], alters[letter], 1);
    }
}

TB_TEST(musicxml_attributes, reads_keys_of_the_circle_of_fifths)
{
    typedef struct fifths_case
    {
        int fifths;
        int alters[7]; /* C D E F G A B. */
    } fifths_case;
    static const fifths_case rows[] = {
        {0, {0, 0, 0, 0, 0, 0, 0}},        {1, {0, 0, 0, 1, 0, 0, 0}},
        {2, {1, 0, 0, 1, 0, 0, 0}},        {7, {1, 1, 1, 1, 1, 1, 1}},
        {8, {1, 1, 1, 2, 1, 1, 1}},        {-1, {0, 0, 0, 0, 0, 0, -1}},
        {-3, {0, 0, -1, 0, 0, -1, -1}},    {-7, {-1, -1, -1, -1, -1, -1, -1}},
        {-8, {-1, -1, -1, -1, -1, -1, -2}}};
    tb_arena *const arena = tb_arena_create(0);
    for (size_t index = 0; index < TB_TEST_COUNT_OF(rows); index++)
    {
        char music[256] = {0};
        size_t count = 0;
        const tb_musicxml_key *key = NULL;
        (void)tb_fmt_buffer(music, sizeof(music),
                            ATTRIBUTES("<key><fifths>%d</fifths><mode>minor</mode></key>"),
                            rows[index].fifths);
        TB_TEST_CONTEXT("%d fifths", rows[index].fifths);
        key = tb_musicxml_keys(read_score(music, arena), 0, &count);
        TB_TEST_REQUIRE_UINT(count, ==, 1);
        TB_TEST_EXPECT(key->is_traditional);
        TB_TEST_EXPECT_INT(key->fifths, ==, rows[index].fifths);
        TB_TEST_EXPECT(tb_text_equal(key->mode, TB_TEXT("minor")));
        TB_TEST_EXPECT_UINT(key->place.staff, ==, 0);
        expect_alters(key, rows[index].alters);
    }
    tb_arena_destroy(arena);
}

TB_TEST(musicxml_attributes, reads_keys_of_their_own)
{
    static const char music[] = ATTRIBUTES(
        "<key number=\"2\"><key-step>E</key-step><key-alter>-1.5</key-alter><key-accidental>"
        "three-quarters-flat</key-accidental><key-step>F</key-step><key-alter>1</key-alter></key>");
    tb_arena *const arena = tb_arena_create(0);
    size_t count = 0;
    const tb_musicxml_key *const key = tb_musicxml_keys(read_score(music, arena), 0, &count);
    TB_TEST_REQUIRE_UINT(count, ==, 1);
    TB_TEST_EXPECT(!key->is_traditional);
    TB_TEST_EXPECT_UINT(key->place.staff, ==, 2);
    TB_TEST_EXPECT_UINT(key->mode.length, ==, 0);
    expect_fraction(key->alters[2], -3, 2);
    expect_fraction(key->alters[3], 1, 1);
    expect_fraction(key->alters[0], 0, 1);
    tb_arena_destroy(arena);
}

TB_TEST(musicxml_attributes, reads_time_signatures)
{
    typedef struct time_case
    {
        const char *text;
        uint32_t beats;
        uint32_t beat_type;
        uint32_t fraction_count;
        int64_t numerator;
        int64_t denominator;
    } time_case;
    static const time_case rows[] = {
        {TIME("4", "4"), 4, 4, 1, 4, 1},
        {TIME("6", "8"), 6, 8, 1, 3, 1},
        {TIME(" 3 + 2+2 ", "8"), 7, 8, 1, 7, 2},
        {"<time><beats>2</beats><beat-type>4</beat-type><beats>3</beats><beat-type>8</beat-type>"
         "</time>",
         2, 4, 2, 7, 2},
        {TIME("5", "3"), 5, 3, 1, 20, 3},
        {"<time><beats>3</beats><beat-type>4</beat-type><interchangeable><beats>6</beats>"
         "<beat-type>8</beat-type></interchangeable></time>",
         3, 4, 1, 3, 1},
        {"<time><senza-misura/></time>", 0, 0, 0, 0, 1},
    };
    tb_arena *const arena = tb_arena_create(0);
    for (size_t index = 0; index < TB_TEST_COUNT_OF(rows); index++)
    {
        char music[512] = {0};
        size_t count = 0;
        const tb_musicxml_time *time = NULL;
        (void)tb_fmt_buffer(music, sizeof(music), "<attributes>%s</attributes>", rows[index].text);
        TB_TEST_CONTEXT("%s", rows[index].text);
        time = tb_musicxml_times(read_score(music, arena), 0, &count);
        TB_TEST_REQUIRE_UINT(count, ==, 1);
        TB_TEST_EXPECT(time->is_senza_misura == (rows[index].fraction_count == 0));
        TB_TEST_EXPECT_UINT(time->beats, ==, rows[index].beats);
        TB_TEST_EXPECT_UINT(time->beat_type, ==, rows[index].beat_type);
        TB_TEST_EXPECT_UINT(time->fraction_count, ==, rows[index].fraction_count);
        expect_fraction(time->length, rows[index].numerator, rows[index].denominator);
    }
    tb_arena_destroy(arena);
}

/* A measure without music is as long as its signature says; one with music is as long as that. */
TB_TEST(musicxml_attributes, gives_empty_measures_the_length_of_their_signature)
{
    static const char music[] = ATTRIBUTES(TIME("3", "4")) NOTE("C", "0", "4", "1", "1")
        NEXT_MEASURE NEXT_MEASURE ATTRIBUTES(TIME("2", "4"))
            NEXT_MEASURE NOTE("C", "0", "4", "5", "1");
    static const int64_t lengths[] = {1, 3, 2, 5};
    tb_arena *const arena = tb_arena_create(0);
    const tb_musicxml_score *const score = read_score(music, arena);
    TB_TEST_REQUIRE_UINT(tb_musicxml_measure_count(score), ==, 4);
    for (size_t index = 0; index < TB_TEST_COUNT_OF(lengths); index++)
    {
        tb_musicxml_measure measure = TB_ZERO;
        tb_musicxml_measure_at(score, 0, index, &measure);
        TB_TEST_CONTEXT("measure %zu", index);
        expect_fraction(measure.length, lengths[index], 1);
    }
    tb_arena_destroy(arena);
}

TB_TEST(musicxml_attributes, reads_clefs)
{
    static const char music[] = ATTRIBUTES(
        "<clef><sign>G</sign><line>2</line><clef-octave-change>-1</clef-octave-change></clef>"
        "<clef number=\"2\"><sign>F</sign></clef>"
        "<clef additional=\"yes\"><sign>C</sign></clef>"
        "<clef number=\"3\"><sign>C</sign></clef><clef number=\"4\"><sign>G</sign></clef>"
        "<clef number=\"5\"><sign>percussion</sign></clef>");
    static const int32_t lines[] = {2, 4, 3, 2, 0};
    tb_arena *const arena = tb_arena_create(0);
    size_t count = 0;
    const tb_musicxml_clef *const clefs = tb_musicxml_clefs(read_score(music, arena), 0, &count);
    TB_TEST_REQUIRE_UINT(count, ==, TB_TEST_COUNT_OF(lines));
    for (size_t index = 0; index < count; index++)
    {
        TB_TEST_EXPECT_UINT(clefs[index].place.staff, ==, index + 1);
        TB_TEST_EXPECT_INT(clefs[index].line, ==, lines[index]);
    }
    TB_TEST_EXPECT_INT(clefs[0].octave_change, ==, -1);
    TB_TEST_EXPECT(tb_text_equal(clefs[4].sign, TB_TEXT("percussion")));
    tb_arena_destroy(arena);
}

/* A change holds for its staff from its time on, wherever in the file it is written. */
TB_TEST(musicxml_attributes, finds_what_holds_at_a_time)
{
    static const char music[] = ATTRIBUTES("<key><fifths>1</fifths></key>") NOTE("C", "0", "4", "4",
                                                                                 "1")
        ATTRIBUTES("<key number=\"1\"><fifths>4</fifths></key>") "<backup><duration>2</duration></"
                                                                 "backup>" ATTRIBUTES(
                                                                     "<key "
                                                                     "number=\"2\"><fifths>2</"
                                                                     "fifths></key>")
                                                                     NOTE("C", "0", "3", "2", "2")
                                                                         NEXT_MEASURE NOTE("C", "0",
                                                                                           "4", "4",
                                                                                           "1");
    tb_arena *const arena = tb_arena_create(0);
    const tb_musicxml_score *const score = read_score(music, arena);
    size_t count = 0;
    const tb_musicxml_key *const keys = tb_musicxml_keys(score, 0, &count);
    TB_TEST_REQUIRE_UINT(count, ==, 3);
    expect_fraction(keys[1].place.onset, 2, 1);
    TB_TEST_EXPECT_INT(keys[1].fifths, ==, 2);
    expect_fraction(keys[2].place.onset, 4, 1);
    TB_TEST_EXPECT_UINT(keys[2].place.measure, ==, 0);
    TB_TEST_EXPECT(tb_musicxml_key_at(score, 0, 1, quarters(-1, 1)) == NULL);
    TB_TEST_EXPECT(tb_musicxml_key_at(score, 0, 1, quarters(0, 1)) == &keys[0]);
    TB_TEST_EXPECT(tb_musicxml_key_at(score, 0, 1, quarters(3, 1)) == &keys[0]);
    TB_TEST_EXPECT(tb_musicxml_key_at(score, 0, 2, quarters(3, 1)) == &keys[1]);
    TB_TEST_EXPECT(tb_musicxml_key_at(score, 0, 1, quarters(9, 1)) == &keys[2]);
    TB_TEST_EXPECT(tb_musicxml_key_at(score, 0, 2, quarters(9, 1)) == &keys[1]);
    TB_TEST_EXPECT(tb_musicxml_time_at(score, 0, 1, quarters(9, 1)) == NULL);
    TB_TEST_EXPECT(tb_musicxml_clef_at(score, 0, 1, quarters(9, 1)) == NULL);
    TB_TEST_EXPECT(tb_musicxml_transposition_at(score, 0, 1, quarters(9, 1)) == NULL);
    TB_TEST_EXPECT(tb_musicxml_times(score, 0, &count) == NULL && count == 0);
    TB_TEST_EXPECT(tb_musicxml_clefs(score, 0, &count) == NULL && count == 0);
    TB_TEST_EXPECT(tb_musicxml_transpositions(score, 0, &count) == NULL && count == 0);
    tb_arena_destroy(arena);
}

TB_TEST(musicxml_attributes, knows_what_sounds)
{
    typedef struct pitch_case
    {
        const char *transpose;
        const char *step;
        const char *alter;
        const char *octave;
        int64_t sounding;
        int64_t sounding_below;
        char concert_step;
        int64_t concert_octave;
        int64_t concert_alter;
        int64_t alter_below;
    } pitch_case;
    static const pitch_case rows[] = {
        {"", "C", "0", "4", 60, 1, 'C', 4, 0, 1},
        {"", "B", "1", "3", 60, 1, 'B', 3, 1, 1},
        {"", "A", "-0.5", "4", 137, 2, 'A', 4, -1, 2},
        {"", "C", "-2", "0", 10, 1, 'C', 0, -2, 1},
        /* A trumpet and a clarinet in B flat, with and without the letters. */
        {"<diatonic>-1</diatonic><chromatic>-2</chromatic>", "D", "0", "5", 72, 1, 'C', 5, 0, 1},
        {"<chromatic>-2</chromatic>", "C", "0", "4", 58, 1, 'B', 3, -1, 1},
        {"<chromatic>-2</chromatic>", "F", "1", "4", 64, 1, 'E', 4, 0, 1},
        /* An alto and a tenor saxophone. */
        {"<diatonic>-5</diatonic><chromatic>-9</chromatic>", "A", "0", "4", 60, 1, 'C', 4, 0, 1},
        {"<diatonic>-1</diatonic><chromatic>-2</chromatic><octave-change>-1</octave-change>", "D",
         "0", "5", 60, 1, 'C', 4, 0, 1},
        /* A horn, a clarinet in A, and a double bass. */
        {"<diatonic>-4</diatonic><chromatic>-7</chromatic>", "G", "0", "4", 60, 1, 'C', 4, 0, 1},
        {"<chromatic>-3</chromatic>", "C", "0", "4", 57, 1, 'A', 3, 0, 1},
        {"<diatonic>0</diatonic><chromatic>0</chromatic><octave-change>-1</octave-change>", "C",
         "0", "3", 36, 1, 'C', 2, 0, 1},
        /* Up: a clarinet in E flat; and below octave 0, where no pitch is written. */
        {"<diatonic>2</diatonic><chromatic>3</chromatic>", "A", "0", "4", 72, 1, 'C', 5, 0, 1},
        {"<chromatic>-14</chromatic>", "C", "0", "0", -2, 1, 'B', -2, -1, 1},
    };
    tb_arena *const arena = tb_arena_create(0);
    for (size_t index = 0; index < TB_TEST_COUNT_OF(rows); index++)
    {
        const pitch_case *const row = &rows[index];
        char music[512] = {0};
        size_t count = 0;
        const tb_musicxml_score *score = NULL;
        const tb_musicxml_note *note = NULL;
        tb_musicxml_pitch pitch = TB_ZERO;
        (void)tb_fmt_buffer(
            music, sizeof(music),
            "<attributes>%s%s%s</attributes><note><pitch><step>%s</step><alter>%s</alter>"
            "<octave>%s</octave></pitch><duration>1</duration></note>",
            row->transpose[0] != '\0' ? "<transpose>" : "", row->transpose,
            row->transpose[0] != '\0' ? "</transpose>" : "", row->step, row->alter, row->octave);
        TB_TEST_CONTEXT("row %zu: %s%s%s of %s", index, row->step, row->alter, row->octave,
                        row->transpose);
        score = read_score(music, arena);
        note = tb_musicxml_notes(score, 0, &count);
        TB_TEST_REQUIRE_UINT(count, ==, 1);
        expect_fraction(note->sounding, row->sounding, row->sounding_below);
        TB_TEST_REQUIRE(tb_musicxml_concert_pitch(
            note, tb_musicxml_transposition_at(score, 0, 1, note->onset), &pitch));
        TB_TEST_EXPECT_INT(pitch.step, ==, row->concert_step);
        TB_TEST_EXPECT_INT(pitch.octave, ==, row->concert_octave);
        expect_fraction(pitch.alter, row->concert_alter, row->alter_below);
    }
    tb_arena_destroy(arena);
}

/* A part may change its instrument, and each of its staves may have one of its own. */
TB_TEST(musicxml_attributes, transposes_from_a_change_on)
{
    static const char music[] =
        NOTE("C", "0", "4", "1", "1") ATTRIBUTES("<transpose><chromatic>-2</chromatic></transpose>")
            NOTE("C", "0", "4", "1", "1") NOTE("C", "0", "4", "1", "2")
                ATTRIBUTES("<transpose number=\"2\"><chromatic>3</chromatic><double above=\"yes\"/>"
                           "</transpose>") NOTE("C", "0", "4", "1", "1")
                    NOTE("C", "0", "4", "1", "2") "<note><rest/><duration>1</duration></note>";
    static const int64_t sounding[] = {60, 58, 58, 58, 63, 0};
    tb_arena *const arena = tb_arena_create(0);
    const tb_musicxml_score *const score = read_score(music, arena);
    size_t count = 0;
    const tb_musicxml_note *const notes = tb_musicxml_notes(score, 0, &count);
    TB_TEST_REQUIRE_UINT(count, ==, TB_TEST_COUNT_OF(sounding));
    for (size_t index = 0; index < count; index++)
    {
        TB_TEST_CONTEXT("note %zu", index);
        expect_fraction(notes[index].sounding, sounding[index], 1);
    }
    TB_TEST_EXPECT_INT(tb_musicxml_transpositions(score, 0, &count)[1].doubling, ==, 1);
    TB_TEST_EXPECT_INT(tb_musicxml_transpositions(score, 0, &count)[0].doubling, ==, 0);
    tb_arena_destroy(arena);
}

TB_TEST(musicxml_attributes, tells_what_is_wrong)
{
    typedef struct attribute_case
    {
        const char *music;
        tb_musicxml_result result;
        tb_musicxml_fault fault;
        const char *element;
        const char *attribute;
        const char *value;
    } attribute_case;
    static const attribute_case rows[] = {
        {TIME("x", "4"), TB_MUSICXML_UNSUPPORTED, TB_MUSICXML_FAULT_VALUE, "beats", "", "x"},
        {TIME("", "4"), TB_MUSICXML_UNSUPPORTED, TB_MUSICXML_FAULT_VALUE, "beats", "", ""},
        {TIME("3+", "4"), TB_MUSICXML_UNSUPPORTED, TB_MUSICXML_FAULT_VALUE, "beats", "", "3+"},
        {TIME("+3", "4"), TB_MUSICXML_UNSUPPORTED, TB_MUSICXML_FAULT_VALUE, "beats", "", "+3"},
        {TIME("2.5", "4"), TB_MUSICXML_UNSUPPORTED, TB_MUSICXML_FAULT_VALUE, "beats", "", "2.5"},
        {TIME("4", "0"), TB_MUSICXML_UNSUPPORTED, TB_MUSICXML_FAULT_VALUE, "beat-type", "", "0"},
        {TIME("4", "2+2"), TB_MUSICXML_UNSUPPORTED, TB_MUSICXML_FAULT_VALUE, "beat-type", "",
         "2+2"},
        {TIME("4294967296", "4"), TB_MUSICXML_TOO_LARGE, TB_MUSICXML_FAULT_RANGE, "beats", "",
         "4294967296"},
        {TIME("99999999999999999999999999", "4"), TB_MUSICXML_TOO_LARGE, TB_MUSICXML_FAULT_RANGE,
         "beats", "", "99999999999999999999999999"},
        {"<key><fifths>2147483648</fifths></key>", TB_MUSICXML_TOO_LARGE, TB_MUSICXML_FAULT_RANGE,
         "fifths", "", "2147483648"},
        {"<key number=\"65\"><fifths>1</fifths></key>", TB_MUSICXML_TOO_LARGE,
         TB_MUSICXML_FAULT_RANGE, "key", "number", "65"},
        {"<key><key-step>C</key-step><key-alter>99999999999999999999</key-alter></key>",
         TB_MUSICXML_TOO_LARGE, TB_MUSICXML_FAULT_RANGE, "key-alter", "", "99999999999999999999"},
        {"<clef><sign>G</sign><clef-octave-change>-2147483648</clef-octave-change></clef>",
         TB_MUSICXML_TOO_LARGE, TB_MUSICXML_FAULT_RANGE, "clef-octave-change", "", "-2147483648"},
        {"<transpose><chromatic>9223372036854775807</chromatic></transpose>", TB_MUSICXML_TOO_LARGE,
         TB_MUSICXML_FAULT_RANGE, "note", "", ""},
        {"<transpose><diatonic>2147483648</diatonic><chromatic>1</chromatic></transpose>",
         TB_MUSICXML_TOO_LARGE, TB_MUSICXML_FAULT_RANGE, "diatonic", "", "2147483648"},
    };
    tb_arena *const arena = tb_arena_create(0);
    for (size_t index = 0; index < TB_TEST_COUNT_OF(rows); index++)
    {
        char music[1024] = {0};
        tb_musicxml_error error = TB_ZERO;
        (void)tb_fmt_buffer(music, sizeof(music), "<attributes>%s</attributes>%s",
                            rows[index].music, NOTE("C", "0", "4", "1", "1"));
        TB_TEST_CONTEXT("%s", rows[index].music);
        TB_TEST_EXPECT(read_music(music, arena, &error) == NULL);
        TB_TEST_EXPECT_UINT(error.result, ==, rows[index].result);
        TB_TEST_EXPECT_STRING(tb_musicxml_fault_name(error.fault), ==,
                              tb_musicxml_fault_name(rows[index].fault));
        TB_TEST_EXPECT_STRING(error.element, ==, rows[index].element);
        TB_TEST_EXPECT_STRING(error.attribute, ==, rows[index].attribute);
        TB_TEST_EXPECT_STRING(error.value, ==, rows[index].value);
    }
    tb_arena_destroy(arena);
}
