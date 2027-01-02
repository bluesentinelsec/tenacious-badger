/* Groups of parts: nested, overlapping, and with an end or a beginning missing. */
#include "badger/arena.h"
#include "badger/fmt.h"
#include "badger/musicxml.h"
#include "badger/test.h"

#define TEXT_CAPACITY ((size_t)8192)
#define PART(id) "<score-part id=\"" id "\"><part-name>" id "</part-name></score-part>"
#define MUSIC(id) "<part id=\"" id "\"><measure number=\"1\"/></part>"

/* Read a score of the parts A, B and C, in the list given. */
static const tb_musicxml_group *read_groups(const char *list, size_t expected, tb_arena *arena)
{
    static char text[TEXT_CAPACITY];
    const tb_musicxml_score *score = NULL;
    const tb_musicxml_group *groups = NULL;
    tb_musicxml_error error = TB_ZERO;
    size_t count = 0;
    const size_t length =
        tb_fmt_buffer(text, sizeof(text),
                      "<score-partwise version=\"4.0\"><part-list>%s</part-list>" MUSIC("A")
                          MUSIC("B") MUSIC("C") "</score-partwise>",
                      list);
    (void)tb_musicxml_read(text, length, NULL, arena, &score, &error);
    TB_TEST_CONTEXT("%zu:%zu %s %s", error.line, error.column, error.element, error.reason);
    TB_TEST_REQUIRE(score != NULL);
    groups = tb_musicxml_groups(score, &count);
    TB_TEST_REQUIRE_UINT(count, ==, expected);
    return groups;
}

static void expect_parts(const tb_musicxml_group *group, size_t first, size_t count)
{
    TB_TEST_EXPECT_UINT(group->first_part, ==, first);
    TB_TEST_EXPECT_UINT(group->part_count, ==, count);
}

TB_TEST(musicxml_groups, tells_a_group_within_a_group)
{
    tb_arena *const arena = tb_arena_create(0);
    const tb_musicxml_group *const groups = read_groups(
        "<part-group type=\"start\"><group-name>Winds</group-name><group-abbreviation>Wd."
        "</group-abbreviation><group-symbol>bracket</group-symbol>"
        "<group-barline>yes</group-barline><group-time/></part-group>" PART(
            "A") "<part-group type=\"start\" number=\"2\"><group-symbol>square</group-symbol>"
                 "<group-barline>Mensurstrich</group-barline></part-group>" PART("B") PART(
                     "C") "<part-group type=\"stop\" number=\"2\"/><part-group type=\"stop\"/>",
        2, arena);
    expect_parts(&groups[0], 0, 3);
    TB_TEST_EXPECT(tb_text_equal(groups[0].name, TB_TEXT("Winds")));
    TB_TEST_EXPECT(tb_text_equal(groups[0].abbreviation, TB_TEXT("Wd.")));
    TB_TEST_EXPECT_UINT(groups[0].symbol, ==, TB_MUSICXML_GROUP_BRACKET);
    TB_TEST_EXPECT_UINT(groups[0].barline, ==, TB_MUSICXML_GROUP_BARLINE_COMMON);
    TB_TEST_EXPECT(groups[0].has_common_time);
    expect_parts(&groups[1], 1, 2);
    TB_TEST_EXPECT_UINT(groups[1].name.length, ==, 0);
    TB_TEST_EXPECT_UINT(groups[1].symbol, ==, TB_MUSICXML_GROUP_SQUARE);
    TB_TEST_EXPECT_UINT(groups[1].barline, ==, TB_MUSICXML_GROUP_BARLINE_BETWEEN);
    TB_TEST_EXPECT(!groups[1].has_common_time);
    tb_arena_destroy(arena);
}

/* A number may be used again once its group has ended, and groups need not be nested. */
TB_TEST(musicxml_groups, tells_groups_apart_by_their_numbers)
{
    tb_arena *const arena = tb_arena_create(0);
    const tb_musicxml_group *const groups = read_groups(
        "<part-group type=\"start\" number=\"1\"/>" PART(
            "A") "<part-group type=\"start\" number=\"2\"/>" PART("B") "<part-group type=\"stop\" "
                                                                       "number=\"1\"/>"
                                                                       "<part-group type=\"start\" "
                                                                       "number=\"1\"/>" PART(
                                                                           "C") "<part-group "
                                                                                "type=\"stop\" "
                                                                                "number=\"1\"/>"
                                                                                "<part-group "
                                                                                "type=\"stop\" "
                                                                                "number=\"2\"/>",
        3, arena);
    expect_parts(&groups[0], 0, 2);
    expect_parts(&groups[1], 1, 2);
    expect_parts(&groups[2], 2, 1);
    TB_TEST_EXPECT_UINT(groups[0].symbol, ==, TB_MUSICXML_GROUP_NONE);
    TB_TEST_EXPECT_UINT(groups[0].barline, ==, TB_MUSICXML_GROUP_BARLINE_APART);
    tb_arena_destroy(arena);
}

TB_TEST(musicxml_groups, lets_an_end_be_missing)
{
    tb_arena *const arena = tb_arena_create(0);
    const tb_musicxml_group *const groups = read_groups(
        PART("A") "<part-group type=\"stop\" number=\"5\"/><part-group type=\"start\"/>" PART("B")
            PART("C"),
        1, arena);
    expect_parts(&groups[0], 1, 2);
    TB_TEST_EXPECT(read_groups(PART("A") PART("B") PART("C"), 0, arena) == NULL);
    tb_arena_destroy(arena);
}
