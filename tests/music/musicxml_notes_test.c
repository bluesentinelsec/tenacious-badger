/* The notes of a score: what is written and how long it lasts, kept apart; the
 * cursor that chords, voices and staves are placed by; exact time; and finding
 * a note or a measure by its time. */
#include "badger/arena.h"
#include "badger/fmt.h"
#include "badger/musicxml.h"
#include "badger/test.h"

#include <stdint.h>

#define TEXT_CAPACITY ((size_t)16384)
#define ONE_PART                                                                                   \
    "<score-partwise version=\"4.0\"><part-list><score-part id=\"P1\"><part-name>A</part-name>"    \
    "</score-part></part-list><part id=\"P1\">"
#define END_PART "</part></score-partwise>"
#define DIVISIONS(count) "<attributes><divisions>" count "</divisions></attributes>"
/* A note of a letter in the fourth octave, with what comes before its pitch and after its length.
 */
#define NOTE(before, letter, length, after)                                                        \
    "<note>" before "<pitch><step>" letter "</step><octave>4</octave></pitch><duration>" length    \
    "</duration>" after "</note>"
#define BACKUP(length) "<backup><duration>" length "</duration></backup>"
#define FORWARD(length) "<forward><duration>" length "</duration></forward>"

static tb_musicxml_result read_text(const char *text, tb_arena *arena,
                                    const tb_musicxml_score **score, tb_musicxml_error *error)
{
    return tb_musicxml_read(text, tb_text_from_cstr(text).length, NULL, arena, score, error);
}

static const tb_musicxml_score *read_score(const char *text, tb_arena *arena)
{
    const tb_musicxml_score *score = NULL;
    tb_musicxml_error error = TB_ZERO;
    const tb_musicxml_result result = read_text(text, arena, &score, &error);
    TB_TEST_CONTEXT("%zu:%zu %s", error.line, error.column, error.reason);
    TB_TEST_REQUIRE_UINT(result, ==, TB_MUSICXML_OK);
    return score;
}

static tb_fraction quarters(int64_t numerator, int64_t denominator)
{
    tb_fraction fraction = TB_FRACTION_ZERO;
    TB_TEST_REQUIRE(tb_fraction_make(numerator, denominator, &fraction));
    return fraction;
}

static void expect_time(tb_fraction actual, int64_t numerator, int64_t denominator)
{
    TB_TEST_EXPECT_INT(actual.numerator, ==, numerator);
    TB_TEST_EXPECT_INT(actual.denominator, ==, denominator);
}

/* Hold notes to a list, one to a line of text: the letter (`-` for a rest), onset and length. */
static void expect_notes(const tb_musicxml_score *score, size_t part, const char *expected)
{
    char actual[1024] = {0};
    size_t length = 0;
    size_t count = 0;
    const tb_musicxml_note *const notes = tb_musicxml_notes(score, part, &count);
    for (size_t index = 0; index < count; index++)
    {
        const tb_musicxml_note *const note = &notes[index];
        length += tb_fmt_buffer(
            actual + length, sizeof(actual) - length, "%s%c %lld/%lld %lld/%lld",
            index > 0 ? ", " : "", note->kind == TB_MUSICXML_REST ? '-' : note->step,
            (long long)note->onset.numerator, (long long)note->onset.denominator,
            (long long)note->duration.numerator, (long long)note->duration.denominator);
    }
    TB_TEST_EXPECT_STRING(actual, ==, expected);
}

TB_TEST(musicxml_notes, says_all_that_is_written)
{
    static const char text[] = ONE_PART "<measure number=\"1\">" DIVISIONS(
        "6") "<note><pitch><step>F</step><alter>1</alter>"
             "<octave>5</octave></pitch><duration>2</duration><voice>2</voice><type>eighth</"
             "type><dot/>"
             "<dot/><accidental>sharp</accidental><time-modification><actual-notes>3</actual-notes>"
             "<normal-notes>2</normal-notes></time-modification><stem>up</stem><staff>2</staff>"
             "<beam number=\"1\">begin</beam></note>"
             "<note><unpitched><display-step>E</display-step><display-octave>4</display-octave>"
             "</unpitched><duration>6</duration></note>"
             "<note><rest measure=\"yes\"/><duration>12</duration></note>"
             "<note><cue/><pitch><step>B</step><alter>-1.5</alter><octave>0</octave></pitch>"
             "<duration>6</duration></note></measure>" END_PART;
    tb_arena *const arena = tb_arena_create(0);
    const tb_musicxml_score *const score = read_score(text, arena);
    size_t count = 0;
    const tb_musicxml_note *const notes = tb_musicxml_notes(score, 0, &count);
    TB_TEST_REQUIRE_UINT(count, ==, 4);
    TB_TEST_EXPECT_UINT(notes[0].kind, ==, TB_MUSICXML_PITCHED);
    TB_TEST_EXPECT_INT(notes[0].step, ==, 'F');
    TB_TEST_EXPECT_INT(notes[0].octave, ==, 5);
    expect_time(notes[0].alter, 1, 1);
    expect_time(notes[0].duration, 1, 3);
    TB_TEST_EXPECT(tb_text_equal(notes[0].voice, TB_TEXT("2")));
    TB_TEST_EXPECT_UINT(notes[0].staff, ==, 2);
    TB_TEST_EXPECT_UINT(notes[0].type, ==, TB_MUSICXML_TYPE_EIGHTH);
    TB_TEST_EXPECT_UINT(notes[0].dots, ==, 2);
    TB_TEST_EXPECT_UINT(notes[0].actual_notes, ==, 3);
    TB_TEST_EXPECT_UINT(notes[0].normal_notes, ==, 2);
    TB_TEST_EXPECT(tb_text_equal(notes[0].accidental, TB_TEXT("sharp")));
    TB_TEST_EXPECT(!notes[0].is_cue && !notes[0].is_chord && !notes[0].is_grace);
    TB_TEST_EXPECT(
        tb_text_equal(tb_xml_name(tb_musicxml_document(score), notes[0].node), TB_TEXT("note")));
    /* What a file leaves out. */
    TB_TEST_EXPECT_UINT(notes[1].kind, ==, TB_MUSICXML_UNPITCHED);
    TB_TEST_EXPECT_INT(notes[1].step, ==, 'E');
    TB_TEST_EXPECT_INT(notes[1].octave, ==, 4);
    TB_TEST_EXPECT(tb_text_equal(notes[1].voice, TB_TEXT("1")));
    TB_TEST_EXPECT_UINT(notes[1].staff, ==, 1);
    TB_TEST_EXPECT_UINT(notes[1].type, ==, TB_MUSICXML_TYPE_NONE);
    TB_TEST_EXPECT_UINT(notes[1].actual_notes, ==, 1);
    TB_TEST_EXPECT_UINT(notes[1].accidental.length, ==, 0);
    expect_time(notes[1].alter, 0, 1);
    TB_TEST_EXPECT_UINT(notes[2].kind, ==, TB_MUSICXML_REST);
    TB_TEST_EXPECT(notes[2].is_measure_rest);
    TB_TEST_EXPECT_INT(notes[2].step, ==, 0);
    TB_TEST_EXPECT(notes[3].is_cue);
    expect_time(notes[3].alter, -3, 2);
    TB_TEST_EXPECT_INT(notes[3].octave, ==, 0);
    tb_arena_destroy(arena);
}

/* A chord's notes begin with its first, and the next note after the first's length. */
TB_TEST(musicxml_notes, places_chords)
{
    static const char text[] = ONE_PART "<measure number=\"1\">" DIVISIONS("2")
        NOTE("", "C", "4", "") NOTE("<chord/>", "E", "4", "") NOTE("<chord/>", "G", "2", "")
            NOTE("", "D", "2", "") "</measure>" END_PART;
    tb_arena *const arena = tb_arena_create(0);
    const tb_musicxml_score *const score = read_score(text, arena);
    size_t count = 0;
    expect_notes(score, 0, "C 0/1 2/1, E 0/1 2/1, G 0/1 1/1, D 2/1 1/1");
    TB_TEST_EXPECT(!tb_musicxml_notes(score, 0, &count)[0].is_chord);
    TB_TEST_EXPECT(tb_musicxml_notes(score, 0, &count)[2].is_chord);
    tb_arena_destroy(arena);
}

/* Voices are written one after another and sound together, each with rhythms of its own. */
TB_TEST(musicxml_notes, puts_voices_in_the_order_of_time)
{
    static const char text[] = ONE_PART "<measure number=\"1\">" DIVISIONS("6") NOTE(
        "", "C", "12", "<voice>1</voice>") NOTE("", "D", "12", "<voice>1</voice>") BACKUP("24")
        FORWARD("6") NOTE("", "E", "2", "<voice>2</voice>") NOTE("", "F", "2", "<voice>2</voice>")
            NOTE("", "G", "2", "<voice>2</voice>") "</measure>"
                                                   "<measure number=\"2\">" NOTE(
                                                       "", "A", "24",
                                                       "<voice>1</voice>") "</measure>" END_PART;
    tb_arena *const arena = tb_arena_create(0);
    const tb_musicxml_score *const score = read_score(text, arena);
    tb_musicxml_measure measure = TB_ZERO;
    size_t count = 0;
    expect_notes(score, 0, "C 0/1 2/1, E 1/1 1/3, F 4/3 1/3, G 5/3 1/3, D 2/1 2/1, A 4/1 4/1");
    tb_musicxml_measure_at(score, 0, 1, &measure);
    TB_TEST_EXPECT_UINT(measure.first_note, ==, 5);
    TB_TEST_EXPECT_UINT(measure.note_count, ==, 1);
    expect_time(measure.start, 4, 1);
    expect_time(measure.length, 4, 1);
    expect_time(tb_musicxml_notes(score, 0, &count)[5].offset, 0, 1);
    TB_TEST_EXPECT_UINT(tb_musicxml_notes(score, 0, &count)[5].measure, ==, 1);
    tb_arena_destroy(arena);
}

/* Grace notes take no time, and stay before the note they lead to. */
TB_TEST(musicxml_notes, gives_grace_notes_no_time)
{
    static const char text[] = ONE_PART "<measure number=\"1\">" NOTE(
        "", "C", "1",
        "") "<note><grace slash=\"yes\"/><pitch><step>D</step><octave>4</octave></pitch></note>"
            "<note><grace/><chord/><pitch><step>F</step><octave>4</octave></pitch></note>" NOTE(
                "", "E", "1", "") BACKUP("2") NOTE("", "G", "2", "") "</measure>" END_PART;
    tb_arena *const arena = tb_arena_create(0);
    const tb_musicxml_score *const score = read_score(text, arena);
    size_t count = 0;
    expect_notes(score, 0, "C 0/1 1/1, G 0/1 2/1, D 1/1 0/1, F 1/1 0/1, E 1/1 1/1");
    TB_TEST_EXPECT(tb_musicxml_notes(score, 0, &count)[2].is_grace);
    tb_arena_destroy(arena);
}

/* Divisions last until the part changes them, in a measure as well as between two. */
TB_TEST(musicxml_notes, counts_in_the_divisions_of_the_moment)
{
    static const char text[] =
        ONE_PART "<measure number=\"1\">" NOTE("", "C", "1", "") DIVISIONS("7")
            NOTE("", "D", "4", "") "</measure><measure number=\"2\">" NOTE("", "E", "3", "")
                DIVISIONS("2.5") NOTE("", "F", "5", "") "</measure>" END_PART;
    tb_arena *const arena = tb_arena_create(0);
    expect_notes(read_score(text, arena), 0, "C 0/1 1/1, D 1/1 4/7, E 11/7 3/7, F 2/1 2/1");
    tb_arena_destroy(arena);
}

/* A measure is as long as its longest part, and the parts stay together after it. */
TB_TEST(musicxml_notes, keeps_parts_together)
{
    static const char text[] =
        "<score-partwise><part-list><score-part id=\"A\"><part-name/></score-part>"
        "<score-part id=\"B\"><part-name/></score-part></part-list><part id=\"A\">"
        "<measure number=\"0\">" NOTE("", "C", "1", "") "</measure><measure number=\"1\">" NOTE(
            "", "D", "1",
            "") "</measure><measure number=\"2\"/><measure number=\"3\">" NOTE("", "E", "1",
                                                                               "") "</measure></"
                                                                                   "part><part "
                                                                                   "id=\"B\"><"
                                                                                   "measure "
                                                                                   "number=\"0\"/>"
                                                                                   "<measure "
                                                                                   "number="
                                                                                   "\"1\">" FORWARD(
                                                                                       "3") "</"
                                                                                            "measur"
                                                                                            "e><"
                                                                                            "measur"
                                                                                            "e "
                                                                                            "number"
                                                                                            "=\"2\""
                                                                                            "/>"
                                                                                            "<measu"
                                                                                            "re "
                                                                                            "number"
                                                                                            "=\"3\""
                                                                                            ">" NOTE(
                                                                                                "",
                                                                                                "F",
                                                                                                "2",
                                                                                                "") "</measure></part></score-partwise>";
    tb_arena *const arena = tb_arena_create(0);
    const tb_musicxml_score *const score = read_score(text, arena);
    static const int64_t starts[] = {0, 1, 4, 4};
    static const int64_t lengths[] = {1, 3, 0, 2};
    expect_notes(score, 0, "C 0/1 1/1, D 1/1 1/1, E 4/1 1/1");
    expect_notes(score, 1, "F 4/1 2/1");
    for (size_t part = 0; part < 2; part++)
    {
        for (size_t index = 0; index < TB_TEST_COUNT_OF(starts); index++)
        {
            tb_musicxml_measure measure = TB_ZERO;
            tb_musicxml_measure_at(score, part, index, &measure);
            expect_time(measure.start, starts[index], 1);
            expect_time(measure.length, lengths[index], 1);
        }
    }
    tb_arena_destroy(arena);
}

TB_TEST(musicxml_notes, reads_timewise_scores)
{
    static const char text[] =
        "<score-timewise><part-list><score-part id=\"A\"><part-name/></score-part>"
        "<score-part id=\"B\"><part-name/></score-part></part-list><measure number=\"1\">"
        "<part id=\"A\">" DIVISIONS("2") NOTE("", "C", "2", "") "</part><part id=\"B\">" NOTE(
            "", "D", "2", "") "</part></measure><measure number=\"2\"><part "
                              "id=\"B\">" NOTE("", "E", "1", "") "</part><part "
                                                                 "id=\"A\">" NOTE("", "F", "1",
                                                                                  "") "</"
                                                                                      "part><"
                                                                                      "/measu"
                                                                                      "re></"
                                                                                      "score-"
                                                                                      "timewi"
                                                                                      "se>";
    tb_arena *const arena = tb_arena_create(0);
    const tb_musicxml_score *const score = read_score(text, arena);
    /* Divisions are of a part, and not of the file. */
    expect_notes(score, 0, "C 0/1 1/1, F 2/1 1/2");
    expect_notes(score, 1, "D 0/1 2/1, E 2/1 1/1");
    tb_arena_destroy(arena);
}

TB_TEST(musicxml_notes, has_none_where_there_is_no_music)
{
    static const char text[] =
        "<score-partwise><part-list><score-part id=\"A\"><part-name/></score-part>"
        "<score-part id=\"B\"><part-name/></score-part></part-list><part id=\"B\">"
        "<measure number=\"1\"/></part></score-partwise>";
    tb_arena *const arena = tb_arena_create(0);
    const tb_musicxml_score *const score = read_score(text, arena);
    size_t index = 7;
    for (size_t part = 0; part < 2; part++)
    {
        size_t count = 9;
        TB_TEST_EXPECT(tb_musicxml_notes(score, part, &count) == NULL);
        TB_TEST_EXPECT_UINT(count, ==, 0);
        TB_TEST_EXPECT_UINT(tb_musicxml_find_note(score, part, quarters(0, 1)), ==, 0);
    }
    TB_TEST_EXPECT(!tb_musicxml_find_measure(score, quarters(0, 1), &index));
    TB_TEST_EXPECT_UINT(index, ==, 7);
    tb_arena_destroy(arena);
}

TB_TEST(musicxml_notes, finds_notes_and_measures_by_time)
{
    static const char text[] =
        ONE_PART "<measure number=\"1\">" NOTE("", "C", "1", "") NOTE("<chord/>", "E", "1", "")
            NOTE("", "D", "1", "") "</measure><measure number=\"2\"/><measure number=\"3\">" NOTE(
                "", "F", "2", "") "</measure>" END_PART;
    tb_arena *const arena = tb_arena_create(0);
    const tb_musicxml_score *const score = read_score(text, arena);
    size_t index = 9;
    TB_TEST_EXPECT_UINT(tb_musicxml_find_note(score, 0, quarters(-1, 1)), ==, 0);
    TB_TEST_EXPECT_UINT(tb_musicxml_find_note(score, 0, quarters(0, 1)), ==, 0);
    TB_TEST_EXPECT_UINT(tb_musicxml_find_note(score, 0, quarters(1, 3)), ==, 2);
    TB_TEST_EXPECT_UINT(tb_musicxml_find_note(score, 0, quarters(2, 1)), ==, 3);
    TB_TEST_EXPECT_UINT(tb_musicxml_find_note(score, 0, quarters(5, 2)), ==, 4);
    TB_TEST_EXPECT(!tb_musicxml_find_measure(score, quarters(-1, 9), &index));
    TB_TEST_EXPECT(!tb_musicxml_find_measure(score, quarters(4, 1), &index));
    TB_TEST_EXPECT_UINT(index, ==, 9);
    TB_TEST_EXPECT(tb_musicxml_find_measure(score, quarters(7, 4), &index) && index == 0);
    /* No time is in an empty measure. */
    TB_TEST_EXPECT(tb_musicxml_find_measure(score, quarters(2, 1), &index) && index == 2);
    TB_TEST_EXPECT(tb_musicxml_find_measure(score, quarters(39, 10), &index) && index == 2);
    tb_arena_destroy(arena);
}

TB_TEST(musicxml_notes, tells_what_is_wrong_with_time)
{
    typedef struct time_case
    {
        const char *music;
        tb_musicxml_result result;
        tb_musicxml_fault fault;
        const char *element;
        const char *value;
    } time_case;
    static const time_case rows[] = {
        {NOTE("<chord/>", "C", "1", ""), TB_MUSICXML_INVALID, TB_MUSICXML_FAULT_CHORD, "note", ""},
        {"<note><rest/><duration>1</duration></note>" NOTE("<chord/>", "C", "1", ""),
         TB_MUSICXML_INVALID, TB_MUSICXML_FAULT_CHORD, "note", ""},
        {NOTE("", "C", "1", "") "<note><chord/><rest/><duration>1</duration></note>",
         TB_MUSICXML_INVALID, TB_MUSICXML_FAULT_CHORD, "note", ""},
        {NOTE("", "C", "1", "") FORWARD("1") NOTE("<chord/>", "E", "1", ""), TB_MUSICXML_INVALID,
         TB_MUSICXML_FAULT_CHORD, "note", ""},
        {"<note><grace/><pitch><step>D</step><octave>4</octave></pitch></note>" NOTE("<chord/>",
                                                                                     "E", "1", ""),
         TB_MUSICXML_INVALID, TB_MUSICXML_FAULT_CHORD, "note", ""},
        {NOTE("", "C", "1", "") BACKUP("1.5"), TB_MUSICXML_INVALID, TB_MUSICXML_FAULT_POSITION,
         "duration", "1.5"},
        {NOTE("", "C", "1",
              "<time-modification><actual-notes>0</actual-notes><normal-notes>2</normal-notes>"
              "</time-modification>"),
         TB_MUSICXML_INVALID, TB_MUSICXML_FAULT_VALUE, "actual-notes", "0"},
        {NOTE("", "C", "1",
              "<time-modification><actual-notes>3</actual-notes><normal-notes>0</normal-notes>"
              "</time-modification>"),
         TB_MUSICXML_INVALID, TB_MUSICXML_FAULT_VALUE, "normal-notes", "0"},
        {NOTE("", "C", "99999999999999999999", ""), TB_MUSICXML_TOO_LARGE, TB_MUSICXML_FAULT_RANGE,
         "duration", "99999999999999999999"},
        {NOTE("", "C", "1", "<staff>4294967296</staff>"), TB_MUSICXML_TOO_LARGE,
         TB_MUSICXML_FAULT_RANGE, "staff", "4294967296"},
        {NOTE("", "C", "9223372036854775807", "") NOTE("", "C", "1", ""), TB_MUSICXML_TOO_LARGE,
         TB_MUSICXML_FAULT_RANGE, "note", ""},
        {FORWARD("9223372036854775807") FORWARD("1"), TB_MUSICXML_TOO_LARGE,
         TB_MUSICXML_FAULT_RANGE, "duration", "1"},
        {DIVISIONS("9223372036854775807") FORWARD("9223372036854775806") DIVISIONS("2") BACKUP("1"),
         TB_MUSICXML_TOO_LARGE, TB_MUSICXML_FAULT_RANGE, "duration", "1"},
        {DIVISIONS("0.1") NOTE("", "C", "9223372036854775807", ""), TB_MUSICXML_TOO_LARGE,
         TB_MUSICXML_FAULT_RANGE, "duration", "9223372036854775807"},
        {DIVISIONS("0.00000000000000000001"), TB_MUSICXML_TOO_LARGE, TB_MUSICXML_FAULT_RANGE,
         "divisions", "0.00000000000000000001"},
        {FORWARD("9223372036854775807") "</measure><measure number=\"2\">" FORWARD("1"),
         TB_MUSICXML_TOO_LARGE, TB_MUSICXML_FAULT_RANGE, "score-partwise", ""},
    };
    tb_arena *const arena = tb_arena_create(0);
    for (size_t index = 0; index < TB_TEST_COUNT_OF(rows); index++)
    {
        static char text[TEXT_CAPACITY];
        const tb_musicxml_score *score = NULL;
        tb_musicxml_error error = TB_ZERO;
        (void)tb_fmt_buffer(text, sizeof(text), "%s<measure number=\"1\">%s</measure>%s", ONE_PART,
                            rows[index].music, END_PART);
        TB_TEST_CONTEXT("%s", rows[index].music);
        TB_TEST_EXPECT_UINT(read_text(text, arena, &score, &error), ==, rows[index].result);
        TB_TEST_EXPECT(score == NULL);
        TB_TEST_EXPECT_STRING(tb_musicxml_fault_name(error.fault), ==,
                              tb_musicxml_fault_name(rows[index].fault));
        TB_TEST_EXPECT_STRING(error.element, ==, rows[index].element);
        TB_TEST_EXPECT_STRING(error.value, ==, rows[index].value);
        TB_TEST_EXPECT(error.reason[0] != '\0');
    }
    tb_arena_destroy(arena);
}

TB_TEST(musicxml_notes, knows_how_long_a_written_note_is)
{
    tb_fraction length = quarters(1, 9);
    TB_TEST_EXPECT(!tb_musicxml_written_length(TB_MUSICXML_TYPE_NONE, 0, &length));
    TB_TEST_EXPECT(!tb_musicxml_written_length(TB_MUSICXML_TYPE_QUARTER, 54, &length));
    TB_TEST_EXPECT(!tb_musicxml_written_length(TB_MUSICXML_TYPE_QUARTER, UINT32_MAX, &length));
    TB_TEST_EXPECT(!tb_musicxml_written_length((tb_musicxml_note_type)(TB_MUSICXML_TYPE_MAXIMA + 1),
                                               0, &length));
    expect_time(length, 1, 9);
    TB_TEST_EXPECT(tb_musicxml_written_length(TB_MUSICXML_TYPE_QUARTER, 0, &length));
    expect_time(length, 1, 1);
    TB_TEST_EXPECT(tb_musicxml_written_length(TB_MUSICXML_TYPE_HALF, 1, &length));
    expect_time(length, 3, 1);
    TB_TEST_EXPECT(tb_musicxml_written_length(TB_MUSICXML_TYPE_EIGHTH, 2, &length));
    expect_time(length, 7, 8);
    TB_TEST_EXPECT(tb_musicxml_written_length(TB_MUSICXML_TYPE_1024TH, 0, &length));
    expect_time(length, 1, 256);
    TB_TEST_EXPECT(tb_musicxml_written_length(TB_MUSICXML_TYPE_MAXIMA, 0, &length));
    expect_time(length, 32, 1);
    TB_TEST_EXPECT(tb_musicxml_written_length(TB_MUSICXML_TYPE_1024TH, 53, &length));
    TB_TEST_EXPECT(tb_musicxml_written_length(TB_MUSICXML_TYPE_MAXIMA, 53, &length));
}

/* Each type's name in a file is the type of its length. */
TB_TEST(musicxml_notes, reads_every_type)
{
    static const char *const names[] = {"1024th", "512th", "256th",  "128th",   "64th",
                                        "32nd",   "16th",  "eighth", "quarter", "half",
                                        "whole",  "breve", "long",   "maxima"};
    tb_arena *const arena = tb_arena_create(0);
    for (size_t index = 0; index < TB_TEST_COUNT_OF(names); index++)
    {
        static char text[TEXT_CAPACITY];
        size_t count = 0;
        tb_fraction length = TB_FRACTION_ZERO;
        const tb_musicxml_note *note = NULL;
        (void)tb_fmt_buffer(text, sizeof(text),
                            "%s<measure number=\"1\"><note><rest/><duration>1</duration><type>%s"
                            "</type></note></measure>%s",
                            ONE_PART, names[index], END_PART);
        note = tb_musicxml_notes(read_score(text, arena), 0, &count);
        TB_TEST_CONTEXT("%s", names[index]);
        TB_TEST_REQUIRE_UINT(count, ==, 1);
        TB_TEST_EXPECT(tb_musicxml_written_length(note->type, 0, &length));
        TB_TEST_EXPECT(
            tb_fraction_compare(length, quarters((int64_t)(UINT64_C(1) << index), 256)) == 0);
    }
    tb_arena_destroy(arena);
}
