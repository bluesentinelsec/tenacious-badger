/* The home screen's rows of cards, without a window: demos grouped by the
 * first part of their category and sorted; the focus moved along a row and
 * between rows, each row keeping its card; the rows scrolled so the focused
 * card is seen, eased over time whatever the frame rate; the focused card
 * growing and the last one shrinking back; and a point finding its card. */
#include "demo_cards.h"
#include "demo_rows.h"

#include "tb_test.h"

static const demo_scene rows_test_scene = {0};

/* Out of order, as a build may register them. */
static const demo_entry rows_test_entries[] = {
    {.name = "shapes",
     .title = "Shapes",
     .category = "Rendering/Lighting",
     .scene = &rows_test_scene},
    {.name = "tone", .title = "Tone", .category = "audio", .scene = &rows_test_scene},
    {.name = "a1", .title = "Alpha", .category = "Rendering/Basics", .scene = &rows_test_scene},
    {.name = "a2", .title = "Bravo", .category = "Rendering", .scene = &rows_test_scene},
    {.name = "a3", .title = "Charlie", .category = "Rendering/Sky", .scene = &rows_test_scene},
    {.name = "a4", .title = "Delta", .category = "Rendering/Sky", .scene = &rows_test_scene},
    {.name = "a5", .title = "Echo", .category = "Rendering/Sky", .scene = &rows_test_scene},
};

/* Three cards and a half across, two rows down. */
static const demo_rows_layout rows_test_layout = {.card_width = 100.0f,
                                                  .card_height = 50.0f,
                                                  .card_gap = 10.0f,
                                                  .row_height = 80.0f,
                                                  .margin = 20.0f,
                                                  .width = 400.0f,
                                                  .height = 160.0f};

static void open_rows(demo_rows *rows)
{
    demo_rows_build(rows, rows_test_entries, TB_TEST_COUNT_OF(rows_test_entries));
    demo_rows_set_layout(rows, &rows_test_layout);
}

/* Rows by the first part of the category, ignoring case; cards by title. */
TB_TEST(demo_rows, demos_are_grouped_by_category)
{
    demo_rows rows = {0};
    open_rows(&rows);

    TB_TEST_REQUIRE_UINT(rows.row_count, ==, 2);
    TB_TEST_EXPECT_STRING(rows.rows[0].title, ==, "audio");
    TB_TEST_EXPECT_STRING(rows.rows[1].title, ==, "Rendering");
    TB_TEST_EXPECT_UINT(rows.rows[1].count, ==, 6);
    TB_TEST_EXPECT_STRING(demo_rows_entry(&rows, 1, 0)->title, ==, "Alpha");
    TB_TEST_EXPECT_STRING(demo_rows_entry(&rows, 1, 5)->title, ==, "Shapes");
    TB_TEST_EXPECT_POINTER(demo_rows_entry(&rows, 1, 6), ==, NULL);
    TB_TEST_EXPECT_POINTER(demo_rows_entry(&rows, 2, 0), ==, NULL);
    TB_TEST_EXPECT_STRING(demo_rows_focused(&rows)->name, ==, "tone");

    demo_rows empty = {0};
    demo_rows_build(&empty, rows_test_entries, 0);
    TB_TEST_EXPECT_POINTER(demo_rows_focused(&empty), ==, NULL);
    TB_TEST_EXPECT(!demo_rows_move(&empty, 1, 0));
}

/* Along a row and between rows; each row keeps its card; at an edge the
 * focus does not move, so that the GUI moves it out of the rows. */
TB_TEST(demo_rows, the_focus_moves_and_rows_remember)
{
    demo_rows rows = {0};
    open_rows(&rows);

    TB_TEST_EXPECT(!demo_rows_move(&rows, -1, 0));
    TB_TEST_EXPECT(!demo_rows_move(&rows, 0, -1));
    TB_TEST_EXPECT(!demo_rows_move(&rows, 0, 1));
    TB_TEST_EXPECT(!demo_rows_move(&rows, 0, 0));
    TB_TEST_REQUIRE(demo_rows_move(&rows, 1, 0));
    TB_TEST_REQUIRE(demo_rows_move(&rows, 0, 1));
    TB_TEST_REQUIRE(demo_rows_move(&rows, 0, 1));
    TB_TEST_EXPECT_STRING(demo_rows_focused(&rows)->title, ==, "Charlie");
    TB_TEST_EXPECT(!demo_rows_move(&rows, 1, 0));
    TB_TEST_REQUIRE(demo_rows_move(&rows, -1, 0));
    TB_TEST_REQUIRE(demo_rows_move(&rows, 1, 0));
    TB_TEST_EXPECT_STRING(demo_rows_focused(&rows)->title, ==, "Charlie");
    TB_TEST_EXPECT(!demo_rows_focus(&rows, 1, 9));
    TB_TEST_EXPECT(!demo_rows_focus(&rows, 5, 0));
    TB_TEST_REQUIRE(demo_rows_focus(&rows, 1, 5));
    TB_TEST_EXPECT(!demo_rows_move(&rows, 0, 1));
}

/* A card past the right edge scrolls its row so that it is seen, with a
 * margin; scrolling eases there, and as far in one long frame as in many
 * short ones. */
TB_TEST(demo_rows, rows_scroll_to_the_focus)
{
    demo_rows rows = {0};
    open_rows(&rows);

    TB_TEST_REQUIRE(demo_rows_focus(&rows, 1, 4));
    /* Its right, 20 + 4 * 110 + 100 + 20 = 580, against 400 across. */
    TB_TEST_EXPECT_FLOAT(rows.rows[1].scroll_target, ==, 180.0f);
    demo_rows_advance(&rows, 1.0 / 60.0);
    TB_TEST_EXPECT_FLOAT(rows.rows[1].scroll, >, 0.0f);
    TB_TEST_EXPECT_FLOAT(rows.rows[1].scroll, <, 180.0f);
    demo_rows_advance(&rows, 2.0);
    TB_TEST_EXPECT_FLOAT(rows.rows[1].scroll, ==, 180.0f);
    /* Back to the first card: the row scrolls back to its start. */
    TB_TEST_REQUIRE(demo_rows_focus(&rows, 1, 0));
    TB_TEST_EXPECT_FLOAT(rows.rows[1].scroll_target, ==, 0.0f);

    demo_rows other = {0};
    open_rows(&other);
    TB_TEST_REQUIRE(demo_rows_focus(&other, 1, 4));
    for (int frame = 0; frame < 30; frame++)
    {
        demo_rows_advance(&other, 1.0 / 120.0);
    }
    demo_rows third = {0};
    open_rows(&third);
    TB_TEST_REQUIRE(demo_rows_focus(&third, 1, 4));
    demo_rows_advance(&third, 0.25);
    TB_TEST_EXPECT_FLOAT_NEAR(other.rows[1].scroll, third.rows[1].scroll, 0.01f);
    demo_rows_advance(&third, 0.0);
    demo_rows_advance(&third, -1.0);

    /* The rows scroll down to a row below what is seen. */
    demo_rows_layout short_layout = rows_test_layout;
    short_layout.height = 60.0f;
    demo_rows_set_layout(&rows, &short_layout);
    TB_TEST_EXPECT_FLOAT(rows.scroll_target, ==, 100.0f);
    TB_TEST_REQUIRE(demo_rows_focus(&rows, 0, 0));
    TB_TEST_EXPECT_FLOAT(rows.scroll_target, ==, 0.0f);
}

/* The focused card grows about its middle, the one before shrinks back,
 * and a point finds the card under it. */
TB_TEST(demo_rows, the_focused_card_grows)
{
    demo_rows rows = {0};
    open_rows(&rows);

    demo_rows_advance(&rows, 2.0);
    const demo_card_place grown = demo_rows_card(&rows, 0, 0);
    TB_TEST_EXPECT_FLOAT(grown.scale, ==, DEMO_ROWS_FOCUS_SCALE);
    TB_TEST_EXPECT_FLOAT_NEAR(grown.x + grown.width * 0.5f, 20.0f + 50.0f, 1e-4f);
    TB_TEST_REQUIRE(demo_rows_move(&rows, 1, 0));
    const demo_card_place leaving = demo_rows_card(&rows, 0, 0);
    TB_TEST_EXPECT_FLOAT(leaving.scale, ==, DEMO_ROWS_FOCUS_SCALE);
    TB_TEST_EXPECT_FLOAT(demo_rows_card(&rows, 1, 0).scale, ==, 1.0f);
    demo_rows_advance(&rows, 2.0);
    TB_TEST_EXPECT_FLOAT(demo_rows_card(&rows, 0, 0).scale, ==, 1.0f);
    TB_TEST_EXPECT_FLOAT(demo_rows_card(&rows, 1, 0).scale, ==, DEMO_ROWS_FOCUS_SCALE);
    TB_TEST_EXPECT_FLOAT(demo_rows_card(&rows, 9, 0).scale, ==, 0.0f);

    size_t row = 0;
    size_t column = 0;
    /* The second row's second card: x from 130 to 230, y from 110 to 160. */
    TB_TEST_REQUIRE(demo_rows_hit(&rows, 150.0f, 130.0f, &row, &column));
    TB_TEST_EXPECT_UINT(row, ==, 1);
    TB_TEST_EXPECT_UINT(column, ==, 1);
    TB_TEST_EXPECT(!demo_rows_hit(&rows, 5.0f, 5.0f, &row, &column));
}

/* A category's color is its first part's, whatever follows. */
TB_TEST(demo_rows, a_category_has_a_color)
{
    const tb_vec4 lighting = demo_card_color("Rendering/Lighting");
    const tb_vec4 sky = demo_card_color("Rendering/Sky");
    const tb_vec4 audio = demo_card_color("Audio");

    TB_TEST_EXPECT_FLOAT(lighting.x, ==, sky.x);
    TB_TEST_EXPECT_FLOAT(lighting.y, ==, sky.y);
    TB_TEST_EXPECT_FLOAT(lighting.z, ==, sky.z);
    TB_TEST_EXPECT(lighting.x != audio.x || lighting.y != audio.y || lighting.z != audio.z);
    TB_TEST_EXPECT_FLOAT(audio.w, ==, 1.0f);
}
