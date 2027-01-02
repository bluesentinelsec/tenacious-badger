/* The order a score is played in: repeats, endings and jumps, as a reader
 * follows them, and what is said of those that lead nowhere. */
#include "badger/arena.h"
#include "badger/fmt.h"
#include "badger/musicxml.h"
#include "badger/test.h"

#include "test_allocator.h"

#include <stdint.h>
#include <string.h>

#define TEXT_CAPACITY ((size_t)32768)
#define ORDER_CAPACITY ((size_t)1024)
#define NOTE(length)                                                                               \
    "<note><pitch><step>C</step><octave>4</octave></pitch><duration>" length "</duration></note>"

typedef struct text_buffer
{
    char bytes[TEXT_CAPACITY];
    size_t length;
} text_buffer;

static void append(text_buffer *buffer, const char *text)
{
    buffer->length += tb_fmt_buffer(buffer->bytes + buffer->length,
                                    sizeof(buffer->bytes) - buffer->length, "%s", text);
}

static tb_text number_of(const char **form)
{
    const char *const from = *form;
    while ((**form >= '0' && **form <= '9') || **form == '+')
    {
        (*form)++;
    }
    return tb_text_make(from, (size_t)(*form - from));
}

/* Write an ending's start, its times between `+`. */
static void append_ending(text_buffer *left, tb_text times)
{
    append(left, "<barline location=\"left\"><ending type=\"start\" number=\"");
    for (size_t index = 0; index < times.length; index++)
    {
        const char byte[2] = {times.bytes[index] == '+' ? ',' : times.bytes[index], '\0'};
        append(left, byte);
    }
    append(left, "\"/></barline>");
}

/* Write a measure of one quarter note from its form, up to a space or the end:
 *   |  a repeat begins   :  a repeat ends, and may have its times after it
 *   ;  a repeat ends that is played after a jump too
 *   [  an ending begins, with its times   ]  it ends
 *   S  segno   C  coda   T  to coda   D  da capo   L  dal segno   F  fine
 *   .  nothing */
static void append_measure(text_buffer *score, const char **form)
{
    static text_buffer left;
    static text_buffer right;
    static text_buffer barline;
    memset(&left, 0, sizeof(left));
    memset(&right, 0, sizeof(right));
    memset(&barline, 0, sizeof(barline));
    while (**form != ' ' && **form != '\0')
    {
        const char sign = **form;
        (*form)++;
        switch (sign)
        {
        case '|':
            append(&left, "<barline location=\"left\"><repeat direction=\"forward\"/></barline>");
            break;
        case ':':
        case ';': {
            char repeat[128] = {0};
            const tb_text times = number_of(form);
            (void)tb_fmt_buffer(repeat, sizeof(repeat),
                                "<barline><repeat direction=\"backward\" times=\"%.*s\"%s/>"
                                "</barline>",
                                times.length > 0 ? (int)times.length : 1,
                                times.length > 0 ? times.bytes : "2",
                                sign == ';' ? " after-jump=\"yes\"" : "");
            append(&barline, repeat);
            break;
        }
        case '[':
            append_ending(&left, number_of(form));
            break;
        case ']':
            append(&barline, "<barline><ending type=\"stop\" number=\"1\"/></barline>");
            break;
        case 'S':
            append(&left, "<sound segno=\"s\"/>");
            break;
        case 'C':
            append(&left, "<sound coda=\"c\"/>");
            break;
        case 'T':
            append(&right, "<sound tocoda=\"c\"/>");
            break;
        case 'D':
            append(&right, "<sound dacapo=\"yes\"/>");
            break;
        case 'L':
            append(&right, "<sound dalsegno=\"s\"/>");
            break;
        case 'F':
            append(&right, "<sound fine=\"yes\"/>");
            break;
        default:
            break;
        }
    }
    append(score, left.bytes);
    append(score, NOTE("1"));
    append(score, right.bytes);
    append(score, barline.bytes);
}

static const tb_musicxml_score *read_parts(const char *parts, tb_arena *arena)
{
    static char text[TEXT_CAPACITY * 2];
    tb_musicxml_error error = TB_ZERO;
    const tb_musicxml_score *score = NULL;
    const size_t length = tb_fmt_buffer(
        text, sizeof(text),
        "<score-partwise version=\"4.0\"><part-list><score-part id=\"P1\"><part-name>A</part-name>"
        "</score-part><score-part id=\"P2\"><part-name>B</part-name></score-part></part-list>"
        "%s</score-partwise>",
        parts);
    (void)tb_musicxml_read(text, length, NULL, arena, &score, &error);
    TB_TEST_CONTEXT("%zu:%zu %s %s", error.line, error.column, error.element, error.reason);
    TB_TEST_REQUIRE(score != NULL);
    return score;
}

/* Read a score whose first part has a form, a measure between each two spaces. */
static const tb_musicxml_score *read_form(const char *form, tb_arena *arena)
{
    static text_buffer score;
    memset(&score, 0, sizeof(score));
    append(&score, "<part id=\"P1\">");
    for (int number = 1; *form != '\0'; number++)
    {
        char measure[32] = {0};
        (void)tb_fmt_buffer(measure, sizeof(measure), "<measure number=\"%d\">", number);
        append(&score, measure);
        append_measure(&score, &form);
        append(&score, "</measure>");
        form += *form == ' ' ? 1 : 0;
    }
    append(&score, "</part>");
    return read_parts(score.bytes, arena);
}

static const tb_musicxml_score *read_measures(const char *measures, tb_arena *arena)
{
    static text_buffer score;
    memset(&score, 0, sizeof(score));
    append(&score, "<part id=\"P1\"><measure number=\"1\">");
    append(&score, measures);
    append(&score, "</measure></part>");
    return read_parts(score.bytes, arena);
}

/* Write the numbers of the measures that an order plays, each a quarter note long. */
static void describe(const tb_musicxml_order *order, char *output, size_t size)
{
    size_t length = 0;
    int64_t played = 0;
    output[0] = '\0';
    for (size_t index = 0; index < order->passage_count; index++)
    {
        const tb_musicxml_passage *const passage = &order->passages[index];
        TB_TEST_EXPECT_INT(passage->played.numerator, ==, played);
        TB_TEST_EXPECT(passage->time >= 1);
        for (int64_t at = passage->start.numerator; at < passage->end.numerator; at++)
        {
            length += tb_fmt_buffer(output + length, size - length, "%s%lld", length > 0 ? " " : "",
                                    (long long)(at + 1));
            played++;
        }
    }
    TB_TEST_EXPECT_INT(order->length.numerator, ==, played);
}

TB_TEST(musicxml_order, follows_each_form)
{
    static const struct
    {
        const char *form;
        const char *order;
    } rows[] = {
        {". . .", "1 2 3"},
        /* A repeat with no start goes to the beginning, or to the end of the last one. */
        {". : .", "1 2 1 2 3"},
        {". : . : .", "1 2 1 2 3 4 3 4 5"},
        {". | : .", "1 2 3 2 3 4"},
        {"|: |: .", "1 1 2 2 3"},
        {":5 .", "1 1 1 1 1 2"},
        {":1 .", "1 2"},
        {":0 .", "1 2"},
        /* A start that nothing ends does nothing. */
        {". |", "1 2"},
        /* Repeats within repeats. */
        {"| | : : .", "1 2 3 2 3 4 1 2 3 2 3 4 5"},
        {". | :5 . . . :3 .", "1 2 3 2 3 2 3 2 3 2 3 4 5 6 7 4 5 6 7 4 5 6 7 8"},
        /* First and second endings, and a first one with no bracket over the second. */
        {". [1]: [2] .", "1 2 1 3 4"},
        {". [1]: .", "1 2 1 3"},
        {". [1+2]: [3]", "1 2 1 2 1 3"},
        {". [1+2]: .", "1 2 1 2 1 3"},
        {"| [1]: [2] | [1]: [2]", "1 2 1 3 4 5 4 6"},
        {"[1]: [2]", "1 2"},
        {"| [1]: [2]: .", "1 2 1 3 4"},
        /* Endings that share their music between them. */
        {". [1]: [2 . ]: [3+5+7 . . ]: [4+6]: [8] .",
         "1 2 1 3 4 5 1 6 7 8 9 1 10 1 6 7 8 9 1 10 1 6 7 8 9 1 11 12"},
        /* Endings whose numbers the file does not know, then a repeat that begins in an ending. */
        {". []: [] . |: | [1]: [2|] : .", "1 2 1 3 4 5 5 6 7 6 8 9 8 9 10"},
        /* Repeats within endings. */
        {". [1 |: ]: [2|: ] .", "1 2 3 3 4 1 5 5 6 7"},
        /* The music between an ending and the repeat is played each time. */
        {"| [1] : [2] .", "1 2 3 1 3 4 5"},
        /* D.C. al Fine, with its repeats played once, and a fine nobody has gone back for. */
        {". F . D", "1 2 3 4 1 2"},
        {". F . .", "1 2 3 4"},
        {"|: |:F |: D", "1 1 2 2 3 3 4 1 2"},
        {"|; D", "1 1 2 1 1 2"},
        {"| [1]: [2] D", "1 2 1 3 4 1 3 4"},
        /* D.S. al Coda. */
        {". S . T . L C .", "1 2 3 4 5 6 2 3 4 7 8"},
        {"S | [1]: [2]L", "1 2 3 2 4 1 2 4"},
        /* A da capo at the end of a repeat waits for its last time. */
        {"| :D .", "1 2 1 2 1 2 3"},
        /* What the coda repeats has not been played before. */
        {"S T L C|:", "1 2 3 1 2 4 4"},
        /* An ending kept for the da capo. */
        {". [1]D [2]", "1 2 1 3"},
    };
    tb_arena *const arena = tb_arena_create(0);
    for (size_t index = 0; index < TB_TEST_COUNT_OF(rows); index++)
    {
        char actual[ORDER_CAPACITY] = {0};
        tb_musicxml_order order = TB_ZERO;
        tb_musicxml_error error = TB_ZERO;
        const tb_musicxml_score *const score = read_form(rows[index].form, arena);
        TB_TEST_CONTEXT("%s", rows[index].form);
        TB_TEST_REQUIRE_UINT(tb_musicxml_unfold(score, NULL, arena, &order, &error), ==,
                             TB_MUSICXML_OK);
        TB_TEST_EXPECT_STRING(error.reason, ==, "");
        describe(&order, actual, sizeof(actual));
        TB_TEST_EXPECT_STRING(actual, ==, rows[index].order);
    }
    tb_arena_destroy(arena);
}

/* Each passage says which time its music is played, which is the verse that is sung to it. */
TB_TEST(musicxml_order, tells_the_times_of_passages)
{
    static const int64_t expected[][4] = {
        /* start, end, played, time */
        {0, 2, 0, 1}, {0, 1, 2, 2}, {2, 4, 3, 1}, {0, 1, 5, 3}, {2, 4, 6, 2},
    };
    tb_arena *const arena = tb_arena_create(0);
    tb_musicxml_order order = TB_ZERO;
    TB_TEST_REQUIRE_UINT(
        tb_musicxml_unfold(read_form(". [1]: [2] D", arena), NULL, arena, &order, NULL), ==,
        TB_MUSICXML_OK);
    TB_TEST_REQUIRE_UINT(order.passage_count, ==, TB_TEST_COUNT_OF(expected));
    for (size_t index = 0; index < order.passage_count; index++)
    {
        const tb_musicxml_passage *const passage = &order.passages[index];
        TB_TEST_CONTEXT("passage %zu", index);
        TB_TEST_EXPECT_INT(passage->start.numerator, ==, expected[index][0]);
        TB_TEST_EXPECT_INT(passage->end.numerator, ==, expected[index][1]);
        TB_TEST_EXPECT_INT(passage->played.numerator, ==, expected[index][2]);
        TB_TEST_EXPECT_UINT(passage->time, ==, (size_t)expected[index][3]);
    }
    TB_TEST_EXPECT_INT(order.length.numerator, ==, 8);
    tb_arena_destroy(arena);
}

TB_TEST(musicxml_order, finds_what_is_played_at_a_time)
{
    static const struct
    {
        tb_fraction played;
        size_t passage;
        tb_fraction written;
    } rows[] = {
        {{0, 1}, 0, {0, 1}}, {{5, 3}, 0, {5, 3}}, {{2, 1}, 1, {0, 1}},
        {{5, 2}, 1, {1, 2}}, {{3, 1}, 2, {2, 1}},
    };
    const tb_fraction before = {-1, 2};
    const tb_fraction after = {4, 1};
    tb_arena *const arena = tb_arena_create(0);
    tb_musicxml_order order = TB_ZERO;
    tb_fraction written = {7, 1};
    TB_TEST_EXPECT(tb_musicxml_passage_at(&order, rows[0].played, &written) == NULL);
    TB_TEST_REQUIRE_UINT(
        tb_musicxml_unfold(read_form(". [1]: [2]", arena), NULL, arena, &order, NULL), ==,
        TB_MUSICXML_OK);
    TB_TEST_EXPECT(tb_musicxml_passage_at(&order, before, &written) == NULL);
    TB_TEST_EXPECT(tb_musicxml_passage_at(&order, after, &written) == NULL);
    TB_TEST_EXPECT_INT(written.numerator, ==, 7);
    for (size_t index = 0; index < TB_TEST_COUNT_OF(rows); index++)
    {
        TB_TEST_CONTEXT("row %zu", index);
        TB_TEST_EXPECT(tb_musicxml_passage_at(&order, rows[index].played, &written) ==
                       &order.passages[rows[index].passage]);
        TB_TEST_EXPECT_INT(tb_fraction_compare(written, rows[index].written), ==, 0);
    }
    TB_TEST_EXPECT(tb_musicxml_passage_at(&order, rows[0].played, NULL) == order.passages);
    tb_arena_destroy(arena);
}

/* Marks may be anywhere in a measure, be drawn and not named, or say which times they are for. */
TB_TEST(musicxml_order, follows_marks_within_measures)
{
    static const struct
    {
        const char *measure;
        const char *order;
    } rows[] = {
        {NOTE("1") "<barline location=\"middle\"><repeat direction=\"forward\"/></barline>" NOTE(
             "2") "<barline location=\"middle\"><repeat direction=\"backward\"/></barline>" NOTE("1"),
         "1 2 3 2 3 4"},
        /* A coda sign stands beside `To Coda` as well as at the coda. */
        {"<direction><direction-type><segno/></direction-type></direction>" NOTE(
             "1") "<direction><direction-type><coda/></direction-type><direction-type><words>To"
                  "</words></direction-type><sound tocoda=\"x\"/></direction>" NOTE(
                      "1") "<sound dalsegno=\"y\"/>"
                           "<direction><direction-type><coda/></direction-type></direction>" NOTE(
                               "1"),
         "1 2 1 3"},
        /* Gone back to twice, and then on to the coda the third time. */
        {"<sound segno=\"1\"/>" NOTE("1") "<sound tocoda=\"1\" time-only=\"3\"/>" NOTE(
             "1") "<sound dalsegno=\"1\" time-only=\"1,2\"/><sound coda=\"1\"/>" NOTE("1"),
         "1 2 1 2 1 3"},
        {NOTE("1") "<sound fine=\"yes\" time-only=\"2\"/>" NOTE(
             "1") "<barline><repeat direction=\"backward\"/></barline>",
         "1 2 1"},
        /* Two signs of one name: the last before, and the first after. */
        {"<sound segno=\"1\"/>" NOTE("1") "<sound segno=\"1\"/><sound coda=\"1\"/>" NOTE(
             "1") "<sound tocoda=\"1\"/>" NOTE("1") "<sound dalsegno=\"1\"/>" NOTE("1") "<sound "
                                                                                        "coda="
                                                                                        "\"1\"/"
                                                                                        ">" NOTE(
                                                                                            "1") "<"
                                                                                                 "s"
                                                                                                 "o"
                                                                                                 "u"
                                                                                                 "n"
                                                                                                 "d"
                                                                                                 " "
                                                                                                 "c"
                                                                                                 "o"
                                                                                                 "d"
                                                                                                 "a"
                                                                                                 "="
                                                                                                 "\"1\"/>",
         "1 2 3 2 5"},
        /* An offset that is out of the score is at its edge. */
        {"<sound segno=\"1\"><offset>-9</offset></sound>" NOTE(
             "1") "<sound dalsegno=\"1\"><offset>9</offset></sound>" NOTE("1"),
         "1 2 1 2"},
    };
    tb_arena *const arena = tb_arena_create(0);
    for (size_t index = 0; index < TB_TEST_COUNT_OF(rows); index++)
    {
        char actual[ORDER_CAPACITY] = {0};
        tb_musicxml_order order = TB_ZERO;
        TB_TEST_CONTEXT("row %zu", index);
        TB_TEST_REQUIRE_UINT(tb_musicxml_unfold(read_measures(rows[index].measure, arena), NULL,
                                                arena, &order, NULL),
                             ==, TB_MUSICXML_OK);
        describe(&order, actual, sizeof(actual));
        TB_TEST_EXPECT_STRING(actual, ==, rows[index].order);
    }
    tb_arena_destroy(arena);
}

/* Every part of a score draws its barlines, and one may have the jumps of all. */
TB_TEST(musicxml_order, takes_the_marks_of_all_parts_once)
{
    static const char parts[] = "<part id=\"P1\"><measure number=\"1\">" NOTE(
        "1") "<barline><repeat direction=\"backward\"/></barline></measure>"
             "<measure number=\"2\">" NOTE("1") "</measure></part>"
                                                "<part id=\"P2\"><measure number=\"1\">" NOTE(
                                                    "1") "<barline><repeat direction="
                                                         "\"backward\" times=\"3\"/></barline>"
                                                         "</measure><measure number=\"2\">" NOTE(
                                                             "1") "<sound dacapo=\"yes\"/>"
                                                                  "</measure></part>";
    char actual[ORDER_CAPACITY] = {0};
    tb_arena *const arena = tb_arena_create(0);
    tb_musicxml_order order = TB_ZERO;
    TB_TEST_REQUIRE_UINT(tb_musicxml_unfold(read_parts(parts, arena), NULL, arena, &order, NULL),
                         ==, TB_MUSICXML_OK);
    describe(&order, actual, sizeof(actual));
    TB_TEST_EXPECT_STRING(actual, ==, "1 1 1 2 1 2");
    tb_arena_destroy(arena);
}

TB_TEST(musicxml_order, plays_nothing_of_an_empty_score)
{
    tb_arena *const arena = tb_arena_create(0);
    tb_musicxml_order order = TB_ZERO;
    TB_TEST_EXPECT_UINT(tb_musicxml_unfold(read_measures("<sound dacapo=\"yes\"/>", arena), NULL,
                                           arena, &order, NULL),
                        ==, TB_MUSICXML_OK);
    TB_TEST_EXPECT(order.passages == NULL);
    TB_TEST_EXPECT_UINT(order.passage_count, ==, 0);
    TB_TEST_EXPECT_INT(order.length.numerator, ==, 0);
    tb_arena_destroy(arena);
}

/* Each is read all the same: only the order is refused. */
TB_TEST(musicxml_order, tells_what_leads_nowhere)
{
    static const struct
    {
        const char *form;
        tb_musicxml_result result;
        tb_musicxml_fault fault;
        const char *element;
        const char *measure;
    } rows[] = {
        {". [1 .", TB_MUSICXML_INVALID, TB_MUSICXML_FAULT_REPEAT, "ending", "2"},
        {". ] .", TB_MUSICXML_INVALID, TB_MUSICXML_FAULT_REPEAT, "ending", "2"},
        {"[1] . ]", TB_MUSICXML_INVALID, TB_MUSICXML_FAULT_REPEAT, "ending", "3"},
        {"[1 . [2]", TB_MUSICXML_INVALID, TB_MUSICXML_FAULT_REPEAT, "ending", "3"},
        {". . L", TB_MUSICXML_INVALID, TB_MUSICXML_FAULT_REPEAT, "sound", "3"},
        {"T . .", TB_MUSICXML_INVALID, TB_MUSICXML_FAULT_REPEAT, "sound", "1"},
        {":4294967295", TB_MUSICXML_TOO_LARGE, TB_MUSICXML_FAULT_LIMIT, "score-partwise", ""},
        {"| | | | :99 :99 :99 :99", TB_MUSICXML_TOO_LARGE, TB_MUSICXML_FAULT_LIMIT,
         "score-partwise", ""},
    };
    tb_arena *const arena = tb_arena_create(0);
    for (size_t index = 0; index < TB_TEST_COUNT_OF(rows); index++)
    {
        tb_musicxml_order order = TB_ZERO;
        tb_musicxml_error error = TB_ZERO;
        const tb_musicxml_score *const score = read_form(rows[index].form, arena);
        TB_TEST_CONTEXT("%s", rows[index].form);
        TB_TEST_EXPECT_UINT(tb_musicxml_unfold(score, NULL, arena, &order, &error), ==,
                            rows[index].result);
        TB_TEST_EXPECT_UINT(error.result, ==, rows[index].result);
        TB_TEST_EXPECT_UINT(error.fault, ==, rows[index].fault);
        TB_TEST_EXPECT_STRING(error.element, ==, rows[index].element);
        TB_TEST_EXPECT_STRING(error.measure, ==, rows[index].measure);
        TB_TEST_EXPECT(order.passages == NULL && order.passage_count == 0);
    }
    TB_TEST_EXPECT_STRING(tb_musicxml_fault_name(TB_MUSICXML_FAULT_REPEAT), ==, "repeat");
    tb_arena_destroy(arena);
}

/* What is borrowed is given back, whichever request is refused. */
TB_TEST(musicxml_order, reports_running_out_of_memory)
{
    static const size_t enough = 5;
    static unsigned char room[TB_ARENA_MINIMUM_SIZE * 2];
    tb_arena *const arena = tb_arena_create(0);
    tb_arena *const small = tb_arena_create_fixed(room, sizeof(room));
    const tb_musicxml_score *const score = read_form("| [1]: [2] D", arena);
    tb_test_allocator tracker = TB_ZERO;
    const tb_allocator allocator = tb_test_allocator_start(&tracker);
    for (size_t successes = 0; successes <= enough; successes++)
    {
        tb_musicxml_order order = TB_ZERO;
        tb_musicxml_error error = TB_ZERO;
        TB_TEST_CONTEXT("%zu requests", successes);
        tb_test_allocator_fail_after(&tracker, successes);
        TB_TEST_EXPECT_UINT(tb_musicxml_unfold(score, &allocator, arena, &order, &error), ==,
                            successes < enough ? TB_MUSICXML_NO_MEMORY : TB_MUSICXML_OK);
        TB_TEST_EXPECT_UINT(error.fault, ==,
                            successes < enough ? TB_MUSICXML_FAULT_MEMORY : TB_MUSICXML_FAULT_NONE);
        TB_TEST_EXPECT_UINT(tracker.live_block_count, ==, 0);
        TB_TEST_EXPECT_UINT(tracker.violation_count, ==, 0);
    }
    {
        tb_musicxml_order order = TB_ZERO;
        (void)tb_arena_try_alloc(small, tb_arena_remaining(small), 1);
        TB_TEST_EXPECT_UINT(tb_musicxml_unfold(score, NULL, small, &order, NULL), ==,
                            TB_MUSICXML_NO_MEMORY);
        TB_TEST_EXPECT(order.passages == NULL);
    }
    tb_arena_destroy(small);
    tb_arena_destroy(arena);
}
