/* Marks: where the music goes, how fast, and what is drawn over the staff,
 * each at its time and with what it says. */
#include "badger/arena.h"
#include "badger/fmt.h"
#include "badger/musicxml.h"
#include "badger/test.h"

#include <stdint.h>

#define TEXT_CAPACITY ((size_t)16384)
#define NOTE(length)                                                                               \
    "<note><pitch><step>C</step><octave>4</octave></pitch><duration>" length "</duration></note>"
#define NEXT "</measure><measure number=\"2\">"
#define DIRECTION(type) "<direction><direction-type>" type "</direction-type></direction>"
#define STYLE(style) "<attributes><measure-style>" style "</measure-style></attributes>"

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

/* Read the marks of a part, of which there must be as many as are expected. */
static const tb_musicxml_mark *read_marks(const char *music, size_t expected, tb_arena *arena)
{
    tb_musicxml_error error = TB_ZERO;
    const tb_musicxml_score *const score = read_music(music, arena, &error);
    const tb_musicxml_mark *marks = NULL;
    size_t count = 0;
    TB_TEST_CONTEXT("%zu:%zu %s %s", error.line, error.column, error.element, error.reason);
    TB_TEST_REQUIRE(score != NULL);
    marks = tb_musicxml_marks(score, 0, &count);
    TB_TEST_REQUIRE_UINT(count, ==, expected);
    return marks;
}

static void expect_fraction(tb_fraction actual, int64_t numerator, int64_t denominator)
{
    TB_TEST_EXPECT_INT(actual.numerator, ==, numerator);
    TB_TEST_EXPECT_INT(actual.denominator, ==, denominator);
}

static void expect_mark(const tb_musicxml_mark *mark, tb_musicxml_mark_kind kind, int64_t onset)
{
    TB_TEST_EXPECT_STRING(tb_musicxml_mark_kind_name(mark->kind), ==,
                          tb_musicxml_mark_kind_name(kind));
    expect_fraction(mark->place.onset, onset, 1);
}

static void expect_text(tb_text actual, const char *expected)
{
    TB_TEST_EXPECT(tb_text_equal(actual, tb_text_from_cstr(expected)));
}

/* A barline at the left is at the start of its measure and one at the right at its end, wherever
 * the file has them. One that does not say is at the right. */
TB_TEST(musicxml_marks, reads_repeats_and_endings)
{
    static const char music[] =
        "<barline location=\"left\"><repeat direction=\"forward\"/></barline>" NOTE("4") NEXT
        "<barline location=\"left\"><ending number=\"1, 2\" "
        "type=\"start\">1.-2.</ending></barline>" NOTE(
            "4") "<barline><ending number=\"1, 2\" type=\"stop\"/><repeat direction=\"backward\" "
                 "times=\"3\" after-jump=\"yes\"/></barline>" NEXT
                 "<barline location=\"left\"><ending number=\" \" type=\"start\"/></barline>" NOTE(
                     "4") "<barline location=\"right\"><fermata/><ending number=\"\" "
                          "type=\"discontinue\"/>"
                          "<repeat direction=\"backward\"/></barline>";
    tb_arena *const arena = tb_arena_create(0);
    const tb_musicxml_mark *const marks = read_marks(music, 8, arena);
    expect_mark(&marks[0], TB_MUSICXML_MARK_REPEAT_START, 0);
    expect_mark(&marks[1], TB_MUSICXML_MARK_ENDING_START, 4);
    expect_text(marks[1].text, "1.-2.");
    expect_text(marks[1].times, "1, 2");
    expect_mark(&marks[2], TB_MUSICXML_MARK_ENDING_END, 8);
    TB_TEST_EXPECT_UINT(marks[2].place.measure, ==, 1);
    expect_mark(&marks[3], TB_MUSICXML_MARK_REPEAT_END, 8);
    TB_TEST_EXPECT_UINT(marks[3].count, ==, 3);
    TB_TEST_EXPECT(marks[3].after_jump);
    expect_mark(&marks[4], TB_MUSICXML_MARK_ENDING_START, 8);
    expect_text(marks[4].times, "");
    expect_mark(&marks[5], TB_MUSICXML_MARK_FERMATA, 12);
    expect_mark(&marks[6], TB_MUSICXML_MARK_ENDING_END, 12);
    expect_mark(&marks[7], TB_MUSICXML_MARK_REPEAT_END, 12);
    TB_TEST_EXPECT_UINT(marks[7].count, ==, 2);
    TB_TEST_EXPECT(!marks[7].after_jump);
    tb_arena_destroy(arena);
}

/* What is played and what is printed are two things, and a sign that is both is there once. */
TB_TEST(musicxml_marks, reads_jumps_and_their_signs)
{
    static const char music[] =
        "<direction><direction-type><segno/></direction-type><sound "
        "segno=\"s1\"/></direction>" NOTE("1") DIRECTION("<coda/>") DIRECTION("<segno/>")
            NOTE("1") "<sound tocoda=\"c1\" time-only=\"2, 3\"/><sound fine=\"yes\"/>" NOTE(
                "1") "<direction><direction-type><words>D.S. al Coda</words></direction-type>"
                     "<sound dalsegno=\"s1\"/></direction><sound dacapo=\"yes\"/>"
                     "<sound dacapo=\"no\" forward-repeat=\"no\" fine=\"no\"/>" NEXT
                     "<barline location=\"left\" coda=\"c1\"><coda/></barline>"
                     "<sound forward-repeat=\"yes\"/>" NOTE("1");
    tb_arena *const arena = tb_arena_create(0);
    const tb_musicxml_mark *const marks = read_marks(music, 10, arena);
    expect_mark(&marks[0], TB_MUSICXML_MARK_SEGNO, 0);
    expect_text(marks[0].text, "s1");
    expect_mark(&marks[1], TB_MUSICXML_MARK_CODA, 1);
    expect_text(marks[1].text, "");
    expect_mark(&marks[2], TB_MUSICXML_MARK_SEGNO, 1);
    expect_mark(&marks[3], TB_MUSICXML_MARK_TO_CODA, 2);
    expect_text(marks[3].text, "c1");
    expect_text(marks[3].times, "2, 3");
    expect_mark(&marks[4], TB_MUSICXML_MARK_FINE, 2);
    expect_mark(&marks[5], TB_MUSICXML_MARK_WORDS, 3);
    expect_text(marks[5].text, "D.S. al Coda");
    expect_mark(&marks[6], TB_MUSICXML_MARK_DAL_SEGNO, 3);
    expect_text(marks[6].text, "s1");
    expect_mark(&marks[7], TB_MUSICXML_MARK_DA_CAPO, 3);
    expect_mark(&marks[8], TB_MUSICXML_MARK_CODA, 3);
    expect_text(marks[8].text, "c1");
    TB_TEST_EXPECT_UINT(marks[8].place.measure, ==, 1);
    expect_mark(&marks[9], TB_MUSICXML_MARK_REPEAT_START, 3);
    tb_arena_destroy(arena);
}

TB_TEST(musicxml_marks, reads_tempo_and_swing)
{
    static const char music[] =
        "<sound tempo=\"132.5\"><swing><first>2</first><second>1</second></swing></sound>"
        "<sound><swing><first>3</first><second>1</second><swing-type>16th</swing-type>"
        "<swing-style>funk</swing-style></swing></sound>"
        "<sound><swing><straight/></swing></sound>" DIRECTION(
            "<metronome><beat-unit>quarter</beat-unit><beat-unit-dot/><per-minute>80</per-minute>"
            "</metronome>") DIRECTION("<metronome><beat-unit>half</beat-unit><per-minute>ca. 96"
                                      "</per-minute></metronome>")
            DIRECTION("<metronome><beat-unit>eighth</beat-unit><beat-unit>quarter</beat-unit>"
                      "</metronome>") NOTE("4");
    tb_arena *const arena = tb_arena_create(0);
    const tb_musicxml_mark *const marks = read_marks(music, 7, arena);
    expect_mark(&marks[0], TB_MUSICXML_MARK_TEMPO, 0);
    expect_fraction(marks[0].tempo, 265, 2);
    expect_mark(&marks[1], TB_MUSICXML_MARK_SWING, 0);
    TB_TEST_EXPECT_UINT(marks[1].swing_first, ==, 2);
    TB_TEST_EXPECT_UINT(marks[1].swing_second, ==, 1);
    TB_TEST_EXPECT_UINT(marks[1].beat, ==, TB_MUSICXML_TYPE_EIGHTH);
    TB_TEST_EXPECT_UINT(marks[2].swing_first, ==, 3);
    TB_TEST_EXPECT_UINT(marks[2].beat, ==, TB_MUSICXML_TYPE_16TH);
    expect_text(marks[2].text, "funk");
    TB_TEST_EXPECT_UINT(marks[3].swing_first, ==, 1);
    TB_TEST_EXPECT_UINT(marks[3].swing_second, ==, 1);
    /* A dotted quarter at 80 is 120 quarter notes a minute. */
    expect_mark(&marks[4], TB_MUSICXML_MARK_METRONOME, 0);
    expect_fraction(marks[4].tempo, 120, 1);
    TB_TEST_EXPECT_UINT(marks[4].beat, ==, TB_MUSICXML_TYPE_QUARTER);
    TB_TEST_EXPECT_UINT(marks[4].beat_dots, ==, 1);
    expect_text(marks[4].text, "80");
    /* What is no number is given as it is printed. */
    expect_fraction(marks[5].tempo, 0, 1);
    expect_text(marks[5].text, "ca. 96");
    expect_fraction(marks[6].tempo, 0, 1);
    expect_text(marks[6].text, "");
    tb_arena_destroy(arena);
}

TB_TEST(musicxml_marks, reads_what_is_drawn_over_a_staff)
{
    static const char music[] = STYLE("<multiple-rest>8</multiple-rest>") DIRECTION(
        "<rehearsal>A</rehearsal>") DIRECTION("<words>Medium</words><words> Swing </words>")
        NOTE("1") STYLE("<measure-repeat type=\"start\">2</measure-repeat>") NOTE("1")
            STYLE("<measure-repeat type=\"stop\"/>") STYLE("<beat-repeat type=\"start\"/>")
                NOTE("1")
                    STYLE("<beat-repeat type=\"stop\"/>") "<attributes><measure-style "
                                                          "number=\"2\"><slash type=\"start\" "
                                                          "use-stems=\"yes\"/></measure-style></"
                                                          "attributes>" NOTE("1")
                                                              STYLE("<slash type=\"stop\"/>");
    static const struct
    {
        tb_musicxml_mark_kind kind;
        int64_t onset;
        uint32_t count;
        const char *text;
    } rows[] = {{TB_MUSICXML_MARK_MULTIPLE_REST, 0, 8, ""},
                {TB_MUSICXML_MARK_REHEARSAL, 0, 0, "A"},
                {TB_MUSICXML_MARK_WORDS, 0, 0, "Medium"},
                {TB_MUSICXML_MARK_WORDS, 0, 0, "Swing"},
                {TB_MUSICXML_MARK_MEASURE_REPEAT_START, 1, 2, ""},
                {TB_MUSICXML_MARK_MEASURE_REPEAT_END, 2, 0, ""},
                {TB_MUSICXML_MARK_BEAT_REPEAT_START, 2, 0, ""},
                {TB_MUSICXML_MARK_BEAT_REPEAT_END, 3, 0, ""},
                {TB_MUSICXML_MARK_SLASHES_START, 3, 0, ""},
                {TB_MUSICXML_MARK_SLASHES_END, 4, 0, ""}};
    tb_arena *const arena = tb_arena_create(0);
    const tb_musicxml_mark *const marks = read_marks(music, TB_TEST_COUNT_OF(rows), arena);
    for (size_t index = 0; index < TB_TEST_COUNT_OF(rows); index++)
    {
        TB_TEST_CONTEXT("mark %zu", index);
        expect_mark(&marks[index], rows[index].kind, rows[index].onset);
        TB_TEST_EXPECT_UINT(marks[index].count, ==, rows[index].count);
        expect_text(marks[index].text, rows[index].text);
        TB_TEST_EXPECT(marks[index].has_stems ==
                       (rows[index].kind == TB_MUSICXML_MARK_SLASHES_START));
        TB_TEST_EXPECT_UINT(marks[index].place.staff, ==,
                            rows[index].kind == TB_MUSICXML_MARK_SLASHES_START ? 2 : 0);
    }
    tb_arena_destroy(arena);
}

/* An offset moves what is drawn. It moves the sound when it says so, and a sound may have its
 * own. */
TB_TEST(musicxml_marks, places_marks_by_their_offsets)
{
    static const char music[] = "<attributes><divisions>2</divisions></attributes>" NOTE(
        "4") "<direction><direction-type><words>a</words></direction-type><offset>-2</offset>"
             "<staff>2</staff><sound tempo=\"60\"/></direction>"
             "<direction><direction-type><words>b</words></direction-type><offset sound=\"yes\">-4"
             "</offset><sound tempo=\"61\"/></direction>"
             "<direction><direction-type><words>c</words></direction-type>"
             "<sound tempo=\"62\"><offset>2</offset></sound></direction>" NOTE("4");
    tb_arena *const arena = tb_arena_create(0);
    const tb_musicxml_mark *const marks = read_marks(music, 6, arena);
    expect_mark(&marks[0], TB_MUSICXML_MARK_WORDS, 0);
    expect_text(marks[0].text, "b");
    expect_mark(&marks[1], TB_MUSICXML_MARK_TEMPO, 0);
    expect_mark(&marks[2], TB_MUSICXML_MARK_WORDS, 1);
    TB_TEST_EXPECT_UINT(marks[2].place.staff, ==, 2);
    expect_mark(&marks[3], TB_MUSICXML_MARK_TEMPO, 2);
    expect_fraction(marks[3].tempo, 60, 1);
    TB_TEST_EXPECT_UINT(marks[3].place.staff, ==, 2);
    expect_mark(&marks[4], TB_MUSICXML_MARK_WORDS, 2);
    expect_mark(&marks[5], TB_MUSICXML_MARK_TEMPO, 3);
    tb_arena_destroy(arena);
}

/* Hairpins, pedals and lines have two ends, each a mark, which a number pairs. */
TB_TEST(musicxml_marks, reads_dynamics_and_lines)
{
    static const char music[] =
        DIRECTION("<dynamics><mf/><other-dynamics> dolce </other-dynamics>"
                  "</dynamics>") "<sound dynamics=\"98.5\"/>" DIRECTION("<wedge type=\"crescendo\" "
                                                                        "number=\"2\"/>")
            DIRECTION("<pedal type=\"start\"/>") NOTE("1") DIRECTION("<pedal type=\"change\"/>")
                DIRECTION("<octave-shift type=\"down\"/>") DIRECTION("<dashes type=\"start\"/>")
                    NOTE("1") DIRECTION("<wedge type=\"stop\" number=\"2\"/>")
                        DIRECTION("<octave-shift type=\"stop\" size=\"15\"/>")
                            DIRECTION("<bracket type=\"stop\" line-end=\"down\"/>")
                                DIRECTION("<eyeglasses/>")
                                    DIRECTION("<other-direction>Solo</other-direction>");
    static const struct
    {
        tb_musicxml_mark_kind kind;
        int64_t onset;
        const char *name;
        const char *text;
        tb_musicxml_end end;
        uint32_t number;
        uint32_t count;
    } rows[] = {
        {TB_MUSICXML_MARK_DYNAMICS, 0, "mf", "mf", TB_MUSICXML_END_NONE, 0, 0},
        {TB_MUSICXML_MARK_DYNAMICS, 0, "other-dynamics", "dolce", TB_MUSICXML_END_NONE, 0, 0},
        {TB_MUSICXML_MARK_LOUDNESS, 0, "sound", "", TB_MUSICXML_END_NONE, 0, 0},
        {TB_MUSICXML_MARK_WEDGE, 0, "wedge", "crescendo", TB_MUSICXML_END_START, 2, 0},
        {TB_MUSICXML_MARK_PEDAL, 0, "pedal", "start", TB_MUSICXML_END_START, 1, 0},
        {TB_MUSICXML_MARK_PEDAL, 1, "pedal", "change", TB_MUSICXML_END_CONTINUE, 1, 0},
        {TB_MUSICXML_MARK_OCTAVE_SHIFT, 1, "octave-shift", "down", TB_MUSICXML_END_START, 1, 8},
        {TB_MUSICXML_MARK_DASHES, 1, "dashes", "", TB_MUSICXML_END_START, 1, 0},
        {TB_MUSICXML_MARK_WEDGE, 2, "wedge", "stop", TB_MUSICXML_END_STOP, 2, 0},
        {TB_MUSICXML_MARK_OCTAVE_SHIFT, 2, "octave-shift", "stop", TB_MUSICXML_END_STOP, 1, 15},
        {TB_MUSICXML_MARK_BRACKET, 2, "bracket", "", TB_MUSICXML_END_STOP, 1, 0},
        {TB_MUSICXML_MARK_OTHER, 2, "eyeglasses", "", TB_MUSICXML_END_NONE, 1, 0},
        {TB_MUSICXML_MARK_OTHER, 2, "other-direction", "Solo", TB_MUSICXML_END_NONE, 1, 0},
    };
    tb_arena *const arena = tb_arena_create(0);
    const tb_musicxml_mark *const marks = read_marks(music, TB_TEST_COUNT_OF(rows), arena);
    for (size_t index = 0; index < TB_TEST_COUNT_OF(rows); index++)
    {
        TB_TEST_CONTEXT("mark %zu", index);
        expect_mark(&marks[index], rows[index].kind, rows[index].onset);
        expect_text(marks[index].name, rows[index].name);
        expect_text(marks[index].text, rows[index].text);
        TB_TEST_EXPECT_UINT(marks[index].end, ==, rows[index].end);
        TB_TEST_EXPECT_UINT(marks[index].number, ==, rows[index].number);
        TB_TEST_EXPECT_UINT(marks[index].count, ==, rows[index].count);
    }
    expect_fraction(marks[2].loudness, 197, 2);
    tb_arena_destroy(arena);
}

/* What has no kind of its own is given by its name, and what it has inside by its node. */
TB_TEST(musicxml_marks, tells_each_thing_that_is_drawn)
{
    static const struct
    {
        const char *name;
        const char *element;
        const char *text;
    } rows[] = {
        {"symbol", "<symbol>noteheadBlack</symbol>", "noteheadBlack"},
        {"harp-pedals",
         "<harp-pedals><pedal-tuning><pedal-step>D</pedal-step><pedal-alter>-1</pedal-alter></"
         "pedal-tuning></harp-pedals>",
         ""},
        {"damp", "<damp/>", ""},
        {"damp-all", "<damp-all/>", ""},
        {"eyeglasses", "<eyeglasses/>", ""},
        {"string-mute", "<string-mute type=\"on\"/>", ""},
        {"scordatura",
         "<scordatura><accord "
         "string=\"4\"><tuning-step>D</tuning-step><tuning-octave>3</tuning-octave></accord></"
         "scordatura>",
         ""},
        {"image", "<image source=\"a.png\" type=\"image/png\"/>", ""},
        {"principal-voice",
         "<principal-voice type=\"start\" symbol=\"none\">Theme</principal-voice>", "Theme"},
        {"percussion", "<percussion><timpani/></percussion>", ""},
        {"accordion-registration",
         "<accordion-registration><accordion-high/></accordion-registration>", ""},
        {"staff-divide", "<staff-divide type=\"down\"/>", ""},
        {"other-direction", "<other-direction>Solo</other-direction>", "Solo"},
    };
    for (size_t index = 0; index < TB_TEST_COUNT_OF(rows); index++)
    {
        char music[1024] = {0};
        tb_arena *const arena = tb_arena_create(0);
        const tb_musicxml_mark *marks = NULL;
        (void)tb_fmt_buffer(music, sizeof(music), DIRECTION("%s"), rows[index].element);
        TB_TEST_CONTEXT("%s", rows[index].name);
        marks = read_marks(music, 1, arena);
        expect_mark(&marks[0], TB_MUSICXML_MARK_OTHER, 0);
        expect_text(marks[0].name, rows[index].name);
        expect_text(marks[0].text, rows[index].text);
        tb_arena_destroy(arena);
    }
}

/* A beat of two notes tied has no number that one note could carry, and is given as printed. */
TB_TEST(musicxml_marks, tells_no_tempo_of_a_beat_of_tied_notes)
{
    tb_arena *const arena = tb_arena_create(0);
    const tb_musicxml_mark *const marks =
        read_marks(DIRECTION("<metronome><beat-unit>quarter</beat-unit><beat-unit-tied><beat-unit>"
                             "eighth</beat-unit></beat-unit-tied><per-minute>80</per-minute>"
                             "</metronome>"),
                   1, arena);
    expect_mark(&marks[0], TB_MUSICXML_MARK_METRONOME, 0);
    expect_text(marks[0].text, "80");
    expect_fraction(marks[0].tempo, 0, 1);
    tb_arena_destroy(arena);
}

/* What the schema allows and no number here can hold is an error, and names the attribute. */
TB_TEST(musicxml_marks, refuses_numbers_beyond_measure)
{
    static const char *const music[] = {
        DIRECTION("<octave-shift type=\"up\" size=\"4294967296\"/>"),
        "<sound dynamics=\"99999999999999999999999\"/>"};
    static const char *const names[] = {"size", "dynamics"};
    for (size_t index = 0; index < TB_TEST_COUNT_OF(music); index++)
    {
        tb_arena *const arena = tb_arena_create(0);
        tb_musicxml_error error = TB_ZERO;
        TB_TEST_CONTEXT("%s", names[index]);
        TB_TEST_EXPECT(read_music(music[index], arena, &error) == NULL);
        TB_TEST_EXPECT_STRING(error.attribute, ==, names[index]);
        tb_arena_destroy(arena);
    }
}

TB_TEST(musicxml_marks, knows_the_times_that_something_is_for)
{
    static const struct
    {
        const char *times;
        uint32_t time;
        bool is_for;
    } rows[] = {{"", 1, true},
                {"", 9, true},
                {"2", 1, false},
                {"2", 2, true},
                {"1,2", 2, true},
                {"1, 12", 12, true},
                {"1, 12", 2, false},
                {"1, 12", 0, false},
                {"4294967296", 0, false},
                {"99999999999999999999999", 7, false}};
    for (size_t index = 0; index < TB_TEST_COUNT_OF(rows); index++)
    {
        const tb_text times = tb_text_from_cstr(rows[index].times);
        TB_TEST_CONTEXT("%s for %u", rows[index].times, (unsigned)rows[index].time);
        TB_TEST_EXPECT(tb_musicxml_is_for(times, rows[index].time) == rows[index].is_for);
    }
}

TB_TEST(musicxml_marks, names_each_kind)
{
    for (int kind = 0; kind <= TB_MUSICXML_MARK_OTHER; kind++)
    {
        const char *const name = tb_musicxml_mark_kind_name((tb_musicxml_mark_kind)kind);
        TB_TEST_CONTEXT("kind %d", kind);
        TB_TEST_EXPECT(!tb_text_equal(tb_text_from_cstr(name), TB_TEXT("unknown kind")));
    }
    TB_TEST_EXPECT_STRING(
        tb_musicxml_mark_kind_name((tb_musicxml_mark_kind)(TB_MUSICXML_MARK_OTHER + 1)), ==,
        "unknown kind");
    TB_TEST_EXPECT_STRING(tb_musicxml_mark_kind_name(TB_MUSICXML_MARK_DAL_SEGNO), ==, "dal segno");
}

TB_TEST(musicxml_marks, reads_fermatas_and_heads_of_notes)
{
    static const char music[] =
        "<note><pitch><step>C</step><octave>4</octave></pitch><duration>1</duration>"
        "<notehead>slash</notehead><notations><fermata/></notations></note>"
        "<note><rest/><duration>1</duration><notehead>normal</notehead></note>";
    tb_arena *const arena = tb_arena_create(0);
    tb_musicxml_error error = TB_ZERO;
    size_t count = 0;
    const tb_musicxml_score *const score = read_music(music, arena, &error);
    const tb_musicxml_note *notes = NULL;
    TB_TEST_REQUIRE(score != NULL);
    notes = tb_musicxml_notes(score, 0, &count);
    TB_TEST_REQUIRE_UINT(count, ==, 2);
    TB_TEST_EXPECT(notes[0].has_fermata && !notes[1].has_fermata);
    expect_text(notes[0].notehead, "slash");
    expect_text(notes[1].notehead, "");
    TB_TEST_EXPECT(tb_musicxml_marks(score, 0, &count) == NULL);
    TB_TEST_EXPECT_UINT(count, ==, 0);
    tb_arena_destroy(arena);
}

TB_TEST(musicxml_marks, tells_what_is_beyond_it)
{
    static const char *const rows[][3] = {
        {"<sound tempo=\"99999999999999999999\"/>", "sound", "tempo"},
        {"<sound tempo=\"1\"><offset>99999999999999999999</offset></sound>", "offset", ""},
        {"<barline><repeat direction=\"backward\" times=\"4294967296\"/></barline>", "repeat",
         "times"},
        {"<attributes><measure-style number=\"65\"><slash type=\"start\"/></measure-style>"
         "</attributes>",
         "measure-style", "number"},
        {STYLE("<multiple-rest>4294967296</multiple-rest>"), "multiple-rest", ""},
        {"<sound><swing><first>4294967296</first><second>1</second></swing></sound>", "first", ""},
        {"<direction><direction-type><words>a</words></direction-type><staff>65</staff>"
         "</direction>",
         "staff", ""},
    };
    tb_arena *const arena = tb_arena_create(0);
    for (size_t index = 0; index < TB_TEST_COUNT_OF(rows); index++)
    {
        tb_musicxml_error error = TB_ZERO;
        TB_TEST_CONTEXT("%s", rows[index][0]);
        TB_TEST_EXPECT(read_music(rows[index][0], arena, &error) == NULL);
        TB_TEST_EXPECT_UINT(error.fault, ==, TB_MUSICXML_FAULT_RANGE);
        TB_TEST_EXPECT_STRING(error.element, ==, rows[index][1]);
        TB_TEST_EXPECT_STRING(error.attribute, ==, rows[index][2]);
    }
    tb_arena_destroy(arena);
}
