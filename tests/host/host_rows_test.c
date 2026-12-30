/* The home screen's rows of cards, without a window: demos grouped by the
 * first part of their category and sorted; the focus moved along a row and
 * between rows, each row keeping its card; the rows scrolled so the focused
 * card is seen, eased over time whatever the frame rate; the focused card
 * growing and the last one shrinking back; and a point finding its card. */
#include "host/host_cards.h"
#include "host/host_rows.h"

#include "badger/test.h"

static const tb_host_scene rows_test_scene = {0};

/* Out of order, as a build may register them. */
static const tb_host_entry rows_test_entries[] = {
    {.name = "shapes",
     .title = "Shapes",
     .category = "Rendering/Lighting",
     .scene = &rows_test_scene},
    {.name = "tone", .title = "Tone", .category = "Audio", .scene = &rows_test_scene},
    {.name = "stray", .title = "Stray", .category = "Elsewhere/Far", .scene = &rows_test_scene},
    {.name = "a1", .title = "Alpha", .category = "Rendering/Basics", .scene = &rows_test_scene},
    {.name = "a2", .title = "Bravo", .category = "Rendering", .scene = &rows_test_scene},
    {.name = "a3", .title = "Charlie", .category = "Rendering/Sky", .scene = &rows_test_scene},
    {.name = "a4", .title = "Delta", .category = "Rendering/Sky", .scene = &rows_test_scene},
    {.name = "a5", .title = "echo", .category = "Rendering/Sky", .scene = &rows_test_scene},
};

/* The top-level categories, in the order of their rows: one without a
 * demo, which has no row. */
static const char *const rows_test_categories[] = {"Audio", "Empty", "Rendering"};

/* Three cards and a half across, two rows down. */
static const tb_host_rows_layout rows_test_layout = {.card_width = 100.0f,
                                                     .card_height = 50.0f,
                                                     .card_gap = 10.0f,
                                                     .row_height = 80.0f,
                                                     .card_top = 30.0f,
                                                     .margin = 20.0f,
                                                     .width = 400.0f,
                                                     .height = 160.0f};

static void open_rows(tb_host_rows *rows)
{
    tb_host_rows_build(rows, rows_test_entries, TB_TEST_COUNT_OF(rows_test_entries),
                       rows_test_categories, TB_TEST_COUNT_OF(rows_test_categories));
    tb_host_rows_set_layout(rows, &rows_test_layout);
}

/* A row for each top-level category with demos, in the list's order;
 * cards by title, ignoring case; a demo of no listed category left out. */
TB_TEST(host_rows, demos_are_grouped_by_category)
{
    tb_host_rows rows = {0};
    open_rows(&rows);

    TB_TEST_REQUIRE_UINT(rows.row_count, ==, 2);
    TB_TEST_EXPECT_STRING(rows.rows[0].title, ==, "Audio");
    TB_TEST_EXPECT_STRING(rows.rows[1].title, ==, "Rendering");
    TB_TEST_EXPECT_UINT(rows.rows[1].count, ==, 6);
    TB_TEST_EXPECT_STRING(tb_host_rows_entry(&rows, 1, 0)->title, ==, "Alpha");
    TB_TEST_EXPECT_STRING(tb_host_rows_entry(&rows, 1, 4)->title, ==, "echo");
    TB_TEST_EXPECT_STRING(tb_host_rows_entry(&rows, 1, 5)->title, ==, "Shapes");
    TB_TEST_EXPECT_UINT(rows.entry_count, ==, 7);
    TB_TEST_EXPECT_POINTER(tb_host_rows_entry(&rows, 1, 6), ==, NULL);
    TB_TEST_EXPECT_POINTER(tb_host_rows_entry(&rows, 2, 0), ==, NULL);
    TB_TEST_EXPECT_STRING(tb_host_rows_focused(&rows)->name, ==, "tone");

    tb_host_rows empty = {0};
    tb_host_rows_build(&empty, rows_test_entries, 0, rows_test_categories,
                       TB_TEST_COUNT_OF(rows_test_categories));
    TB_TEST_EXPECT_POINTER(tb_host_rows_focused(&empty), ==, NULL);
    TB_TEST_EXPECT(!tb_host_rows_move(&empty, 1, 0));
}

/* Along a row and between rows; each row keeps its card; at an edge the
 * focus does not move, so that the GUI moves it out of the rows. */
TB_TEST(host_rows, the_focus_moves_and_rows_remember)
{
    tb_host_rows rows = {0};
    open_rows(&rows);

    TB_TEST_EXPECT(!tb_host_rows_move(&rows, -1, 0));
    TB_TEST_EXPECT(!tb_host_rows_move(&rows, 0, -1));
    TB_TEST_EXPECT(!tb_host_rows_move(&rows, 0, 1));
    TB_TEST_EXPECT(!tb_host_rows_move(&rows, 0, 0));
    TB_TEST_REQUIRE(tb_host_rows_move(&rows, 1, 0));
    TB_TEST_REQUIRE(tb_host_rows_move(&rows, 0, 1));
    TB_TEST_REQUIRE(tb_host_rows_move(&rows, 0, 1));
    TB_TEST_EXPECT_STRING(tb_host_rows_focused(&rows)->title, ==, "Charlie");
    TB_TEST_EXPECT(!tb_host_rows_move(&rows, 1, 0));
    TB_TEST_REQUIRE(tb_host_rows_move(&rows, -1, 0));
    TB_TEST_REQUIRE(tb_host_rows_move(&rows, 1, 0));
    TB_TEST_EXPECT_STRING(tb_host_rows_focused(&rows)->title, ==, "Charlie");
    TB_TEST_EXPECT(!tb_host_rows_focus(&rows, 1, 9));
    TB_TEST_EXPECT(!tb_host_rows_focus(&rows, 5, 0));
    TB_TEST_REQUIRE(tb_host_rows_focus(&rows, 1, 5));
    TB_TEST_EXPECT(!tb_host_rows_move(&rows, 0, 1));
}

/* A card past the right edge scrolls its row so that it is seen, with a
 * margin; scrolling eases there, and as far in one long frame as in many
 * short ones. */
TB_TEST(host_rows, rows_scroll_to_the_focus)
{
    tb_host_rows rows = {0};
    open_rows(&rows);

    TB_TEST_REQUIRE(tb_host_rows_focus(&rows, 1, 4));
    /* Its right, 20 + 4 * 110 + 100 + 20 = 580, against 400 across. */
    TB_TEST_EXPECT_FLOAT(rows.rows[1].scroll_target, ==, 180.0f);
    tb_host_rows_advance(&rows, 1.0 / 60.0);
    TB_TEST_EXPECT_FLOAT(rows.rows[1].scroll, >, 0.0f);
    TB_TEST_EXPECT_FLOAT(rows.rows[1].scroll, <, 180.0f);
    tb_host_rows_advance(&rows, 2.0);
    TB_TEST_EXPECT_FLOAT(rows.rows[1].scroll, ==, 180.0f);
    /* Back to the first card: the row scrolls back to its start. */
    TB_TEST_REQUIRE(tb_host_rows_focus(&rows, 1, 0));
    TB_TEST_EXPECT_FLOAT(rows.rows[1].scroll_target, ==, 0.0f);

    tb_host_rows other = {0};
    open_rows(&other);
    TB_TEST_REQUIRE(tb_host_rows_focus(&other, 1, 4));
    for (int frame = 0; frame < 30; frame++)
    {
        tb_host_rows_advance(&other, 1.0 / 120.0);
    }
    tb_host_rows third = {0};
    open_rows(&third);
    TB_TEST_REQUIRE(tb_host_rows_focus(&third, 1, 4));
    tb_host_rows_advance(&third, 0.25);
    TB_TEST_EXPECT_FLOAT_NEAR(other.rows[1].scroll, third.rows[1].scroll, 0.01f);
    tb_host_rows_advance(&third, 0.0);
    tb_host_rows_advance(&third, -1.0);

    /* With every row seen, the rows stay put. Shorter, they scroll the
     * focused row near the top, a third of the row above it peeking in:
     * 80 less 24; and never past their end, 160 less 100. */
    TB_TEST_EXPECT_FLOAT(rows.scroll_target, ==, 0.0f);
    tb_host_rows_layout short_layout = rows_test_layout;
    short_layout.height = 100.0f;
    tb_host_rows_set_layout(&rows, &short_layout);
    TB_TEST_EXPECT_FLOAT_NEAR(rows.scroll_target, 56.0f, 1e-4f);
    short_layout.height = 20.0f;
    short_layout.row_height = 40.0f;
    tb_host_rows_set_layout(&rows, &short_layout);
    TB_TEST_EXPECT_FLOAT_NEAR(rows.scroll_target, 28.0f, 1e-4f);
    short_layout.height = 100.0f;
    short_layout.row_height = 80.0f;
    tb_host_rows_set_layout(&rows, &short_layout);
    TB_TEST_REQUIRE(tb_host_rows_focus(&rows, 0, 0));
    TB_TEST_EXPECT_FLOAT(rows.scroll_target, ==, 0.0f);
}

/* The focused card grows about its middle, the one before shrinks back,
 * and a point finds the card under it. */
TB_TEST(host_rows, the_focused_card_grows)
{
    tb_host_rows rows = {0};
    open_rows(&rows);

    tb_host_rows_advance(&rows, 2.0);
    const tb_host_card_place grown = tb_host_rows_card(&rows, 0, 0);
    TB_TEST_EXPECT_FLOAT(grown.scale, ==, TB_HOST_ROWS_FOCUS_SCALE);
    TB_TEST_EXPECT_FLOAT_NEAR(grown.x + grown.width * 0.5f, 20.0f + 50.0f, 1e-4f);
    TB_TEST_REQUIRE(tb_host_rows_move(&rows, 1, 0));
    const tb_host_card_place leaving = tb_host_rows_card(&rows, 0, 0);
    TB_TEST_EXPECT_FLOAT(leaving.scale, ==, TB_HOST_ROWS_FOCUS_SCALE);
    TB_TEST_EXPECT_FLOAT(tb_host_rows_card(&rows, 1, 0).scale, ==, 1.0f);
    tb_host_rows_advance(&rows, 2.0);
    TB_TEST_EXPECT_FLOAT(tb_host_rows_card(&rows, 0, 0).scale, ==, 1.0f);
    TB_TEST_EXPECT_FLOAT(tb_host_rows_card(&rows, 1, 0).scale, ==, TB_HOST_ROWS_FOCUS_SCALE);
    TB_TEST_EXPECT_FLOAT(tb_host_rows_card(&rows, 9, 0).scale, ==, 0.0f);

    size_t row = 0;
    size_t column = 0;
    /* The second row's second card: x from 130 to 230, y from 110 to 160. */
    TB_TEST_REQUIRE(tb_host_rows_hit(&rows, 150.0f, 130.0f, &row, &column));
    TB_TEST_EXPECT_UINT(row, ==, 1);
    TB_TEST_EXPECT_UINT(column, ==, 1);
    TB_TEST_EXPECT(!tb_host_rows_hit(&rows, 5.0f, 5.0f, &row, &column));
}

/* A category is placed by its first part; each place has a color of its
 * own, opaque, every hue of the circle reached. */
TB_TEST(host_rows, a_category_has_a_place_and_a_color)
{
    TB_TEST_EXPECT_UINT(tb_host_rows_category("Rendering/Sky", rows_test_categories, 3), ==, 2);
    TB_TEST_EXPECT_UINT(tb_host_rows_category("Audio", rows_test_categories, 3), ==, 0);
    TB_TEST_EXPECT_UINT(tb_host_rows_category("Nowhere", rows_test_categories, 3), ==, 3);
    for (size_t place = 0; place < 12; place++)
    {
        const tb_vec4 color = tb_host_card_color(place);
        const tb_vec4 next = tb_host_card_color(place + 1);
        TB_TEST_EXPECT(color.x != next.x || color.y != next.y || color.z != next.z);
        TB_TEST_EXPECT_FLOAT(color.w, ==, 1.0f);
    }
}
