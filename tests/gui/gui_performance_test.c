/* What keeps the retained GUI fast, checked by what it does and never by a
 * clock: a change lays out only the widgets it can move; scrolling moves
 * widgets without measuring them; what is laid out a piece at a time is
 * where a layout of everything would put it; a list and a scroll frame of
 * many thousands draw what is seen; a GUI at rest allocates nothing; and
 * widgets made and destroyed, or changed for a long time, leave memory as
 * it was. The times themselves are the benchmark's (`tb_bench gui`). */
#include "badger/test.h"
#include "gui_fixture.h"

#include "badger/fmt.h"
#include "badger/memory.h"
#include "badger/rng.h"

#include <math.h>
#include <stddef.h>
#include <stdint.h>

/* ---------------------------------------------------------------------------
 * A kind that counts how often it is measured.
 * ------------------------------------------------------------------------- */

typedef struct counted_data
{
    tb_vec2 size;
} counted_data;

static size_t counted_measures = 0;

static tb_vec2 counted_measure(tb_widget widget, const void *data)
{
    const counted_data *const counted = (const counted_data *)data;

    (void)widget;
    counted_measures++;
    return counted->size;
}

static void counted_draw(tb_widget widget, const void *data, tb_gui_paint *paint)
{
    (void)widget;
    (void)data;
    tb_gui_paint_fill(paint, tb_gui_paint_rect(paint), 0.0f,
                      TB_LITERAL(tb_vec4){1.0f, 1.0f, 1.0f, 1.0f});
}

static const tb_gui_property counted_properties[] = {
    {.name = "size",
     .type = TB_GUI_TYPE_VEC2,
     .offset = offsetof(counted_data, size),
     .flags = TB_GUI_PROPERTY_LAYOUT},
};

static const tb_widget_class counted_kind = {.name = "counted",
                                             .data_size = sizeof(counted_data),
                                             .properties = counted_properties,
                                             .property_count = 1,
                                             .mouse_filter = TB_GUI_MOUSE_STOP,
                                             .measure = counted_measure,
                                             .draw = counted_draw};

static tb_widget counted_box(tb_widget parent, float width, float height, int32_t row,
                             int32_t column)
{
    const tb_widget box = tb_widget_create(parent, &counted_kind);
    const tb_gui_value size = tb_gui_vec2(TB_LITERAL(tb_vec2){width, height});

    TB_TEST_REQUIRE(tb_widget_set(box, "size", &size));
    TB_TEST_REQUIRE(tb_grid(box, TB_TEMPORARY(tb_grid_options, .row = row, .column = column)));
    return box;
}

static void resize_box(tb_widget box, float width, float height)
{
    const tb_gui_value size = tb_gui_vec2(TB_LITERAL(tb_vec2){width, height});

    TB_TEST_REQUIRE(tb_widget_set(box, "size", &size));
}

static tb_gui_stats stats_of(const gui_fixture *fixture)
{
    tb_gui_stats stats = {0};

    tb_gui_stats_of(fixture->gui, &stats);
    return stats;
}

static tb_widget weighted_cell(tb_widget parent, int32_t row, int32_t column)
{
    const tb_widget frame = tb_frame(parent, TB_TEMPORARY(tb_frame_desc, .padding = 3.0f));

    TB_TEST_REQUIRE(tb_grid(frame, TB_TEMPORARY(tb_grid_options, .row = row, .column = column)));
    return frame;
}

/* ---------------------------------------------------------------------------
 * Layout that is kept.
 * ------------------------------------------------------------------------- */

/* A widget that changes is measured again, with the widgets around it left
 * as they were: a change costs its own widget and its ancestors, not the
 * whole tree. */
TB_TEST(gui_performance, a_change_measures_the_widget_it_touches_and_no_other)
{
    gui_fixture fixture = {0};
    tb_widget boxes[40] = TB_ZERO;

    gui_fixture_open(&fixture, 1.0f);
    const tb_widget root = tb_gui_root(fixture.gui);
    const tb_widget left = weighted_cell(root, 0, 0);
    const tb_widget right = weighted_cell(root, 0, 1);
    for (int32_t index = 0; index < 40; index++)
    {
        boxes[index] = counted_box(index < 20 ? left : right, 20.0f, 10.0f, index % 20, 0);
    }
    gui_update(&fixture);
    counted_measures = 0;
    /* Nothing changed: nothing is measured. */
    gui_update(&fixture);
    TB_TEST_EXPECT_UINT(counted_measures, ==, 0);

    resize_box(boxes[3], 44.0f, 10.0f);
    gui_update(&fixture);
    TB_TEST_EXPECT_UINT(counted_measures, ==, 1);
    /* It is laid out all the same: its column is as wide as it is now, and
     * the frame beside it has moved over. */
    TB_TEST_EXPECT_FLOAT_NEAR(tb_widget_rect(boxes[3]).width, 44.0f, 1e-3);
    TB_TEST_EXPECT_FLOAT_NEAR(tb_widget_rect(left).width, 50.0f, 1e-3);
    TB_TEST_EXPECT_FLOAT_NEAR(tb_widget_rect(right).x, 50.0f, 1e-3);
    TB_TEST_EXPECT_FLOAT_NEAR(tb_widget_rect(boxes[25]).x, 53.0f, 1e-3);

    /* A change to every widget, a scale, measures them all. */
    counted_measures = 0;
    tb_gui_set_scale(fixture.gui, 2.0f);
    gui_update(&fixture);
    TB_TEST_EXPECT_UINT(counted_measures, ==, 40);
    gui_fixture_close(&fixture);
}

/* Scrolling measures nothing and moves every widget by as much, the
 * widgets inside widgets too, onto the pixels a layout would put them on. */
TB_TEST(gui_performance, scrolling_moves_widgets_without_measuring_them)
{
    gui_fixture fixture = {0};
    tb_widget boxes[60] = TB_ZERO;
    tb_canvas_rect before[60] = TB_ZERO;

    gui_fixture_open(&fixture, 1.5f);
    const tb_widget frame =
        tb_scrollframe(tb_gui_root(fixture.gui),
                       TB_TEMPORARY(tb_scrollframe_desc, .width = 200.0f, .height = 120.0f));
    TB_TEST_REQUIRE(tb_grid(frame, NULL));
    for (int32_t index = 0; index < 60; index++)
    {
        /* Each in a frame of its own, so that a widget inside a moved
         * widget is checked; its odd size leaves it between pixels. */
        const tb_widget cell = weighted_cell(frame, index, 0);
        boxes[index] = counted_box(cell, 31.0f, 7.0f, 0, 0);
    }
    gui_update(&fixture);
    for (size_t index = 0; index < 60; index++)
    {
        before[index] = tb_widget_rect(boxes[index]);
    }
    counted_measures = 0;
    const size_t layouts = stats_of(&fixture).layouts;
    TB_TEST_REQUIRE(tb_widget_scroll_to(frame, TB_LITERAL(tb_vec2){0.0f, 100.0f}));
    gui_update(&fixture);
    TB_TEST_EXPECT_UINT(counted_measures, ==, 0);
    TB_TEST_EXPECT_UINT(stats_of(&fixture).layouts, ==, layouts + 1);
    for (size_t index = 0; index < 60; index++)
    {
        const tb_canvas_rect now = tb_widget_rect(boxes[index]);

        TB_TEST_CONTEXT("box %zu", index);
        TB_TEST_EXPECT_FLOAT_NEAR(now.y, before[index].y - 100.0f, 1e-3);
        TB_TEST_EXPECT_FLOAT_NEAR(now.x, before[index].x, 1e-3);
        /* The same size above the frame's top as below it. */
        TB_TEST_EXPECT_FLOAT_NEAR(now.width, before[index].width, 1e-3);
        TB_TEST_EXPECT_FLOAT_NEAR(now.height, before[index].height, 1e-3);
    }
    gui_fixture_close(&fixture);
}

typedef struct placed
{
    tb_widget widget;
    tb_canvas_rect rect;
} placed;

#define TREE_WIDGETS ((size_t)96)

static size_t record_rects(placed *all, size_t count)
{
    size_t alive = 0;

    for (size_t index = 0; index < count; index++)
    {
        if (tb_widget_alive(all[index].widget))
        {
            all[index].rect = tb_widget_rect(all[index].widget);
            alive++;
        }
    }
    return alive;
}

/* Whatever is changed, a piece at a time, every widget is where a layout
 * of the whole tree puts it: sizes, cells, padding, visibility, tracks,
 * scrolling, and widgets made and destroyed, in an order of a fixed
 * pseudo-random sequence. */
TB_TEST(gui_performance, widgets_laid_out_piece_by_piece_are_where_a_whole_layout_puts_them)
{
    gui_fixture fixture = {0};
    placed all[TREE_WIDGETS] = TB_ZERO;
    tb_widget containers[12] = TB_ZERO;
    tb_rng rng = {0};
    size_t count = 0;

    gui_fixture_open(&fixture, 1.5f);
    tb_rng_seed(&rng, 20261217u);
    const tb_widget root = tb_gui_root(fixture.gui);
    const tb_widget scroller =
        tb_scrollframe(root, TB_TEMPORARY(tb_scrollframe_desc, .width = 260.0f, .height = 180.0f));
    TB_TEST_REQUIRE(tb_grid(scroller, TB_TEMPORARY(tb_grid_options, .row = 0, .column = 2)));
    /* The root shares its room out, and its cells fill theirs, so that a
     * cell is given another rectangle when the one beside it changes. */
    for (size_t track = 0; track < 2; track++)
    {
        TB_TEST_REQUIRE(
            tb_grid_column_configure(root, track, TB_TEMPORARY(tb_grid_track, .weight = 1.0f)));
    }
    for (size_t track = 0; track < 6; track++)
    {
        TB_TEST_REQUIRE(
            tb_grid_row_configure(root, track, TB_TEMPORARY(tb_grid_track, .weight = 1.0f)));
    }
    for (int32_t index = 0; index < 12; index++)
    {
        containers[index] = weighted_cell(index < 6 ? root : scroller, index % 6, index % 2);
        TB_TEST_REQUIRE(tb_grid(containers[index],
                                TB_TEMPORARY(tb_grid_options, .row = index % 6, .column = index % 2,
                                             .sticky = TB_STICKY_NSEW)));
        TB_TEST_REQUIRE(tb_grid_column_configure(containers[index], (size_t)(index % 3),
                                                 TB_TEMPORARY(tb_grid_track, .weight = 1.0f)));
    }
    for (int32_t index = 0; index < 72; index++)
    {
        all[count].widget = counted_box(containers[index % 12], 12.0f + (float)(index % 7),
                                        8.0f + (float)(index % 5), index / 12, index % 3);
        count++;
    }
    for (int32_t index = 0; index < 12; index++)
    {
        all[count].widget = containers[index];
        count++;
    }
    gui_update(&fixture);

    for (int32_t step = 0; step < 300; step++)
    {
        const size_t pick = (size_t)tb_rng_between(&rng, 0, 71);
        const tb_widget widget = all[pick].widget;
        const int32_t what = (int32_t)tb_rng_between(&rng, 0, 7);

        TB_TEST_CONTEXT("step %d: change %d to widget %zu", step, what, pick);
        if (!tb_widget_alive(widget))
        {
            continue;
        }
        switch (what)
        {
        case 0:
            resize_box(widget, (float)tb_rng_between(&rng, 4, 60),
                       (float)tb_rng_between(&rng, 4, 30));
            break;
        case 1:
            (void)tb_grid(widget,
                          TB_TEMPORARY(tb_grid_options, .row = (int32_t)tb_rng_between(&rng, 0, 6),
                                       .column = (int32_t)tb_rng_between(&rng, 0, 3),
                                       .sticky = (uint32_t)tb_rng_between(&rng, 0, 15),
                                       .padx = {(float)tb_rng_between(&rng, 0, 4), 1.0f},
                                       .ipady = (float)tb_rng_between(&rng, 0, 3)));
            break;
        case 2:
            tb_widget_set_visible(widget, tb_rng_between(&rng, 0, 2) != 0);
            break;
        case 3:
            tb_grid_forget(widget);
            break;
        case 4:
            (void)tb_grid_column_configure(
                tb_widget_parent(widget), (size_t)tb_rng_between(&rng, 0, 3),
                TB_TEMPORARY(tb_grid_track, .weight = (float)tb_rng_between(&rng, 0, 2),
                             .minsize = (float)tb_rng_between(&rng, 0, 40)));
            break;
        case 5:
            (void)tb_widget_scroll_to(scroller,
                                      TB_LITERAL(tb_vec2){(float)tb_rng_between(&rng, 0, 80),
                                                          (float)tb_rng_between(&rng, 0, 300)});
            break;
        case 6:
            tb_widget_destroy(widget);
            break;
        default:
            if (count < TREE_WIDGETS)
            {
                all[count].widget =
                    counted_box(tb_widget_parent(widget), (float)tb_rng_between(&rng, 4, 40), 9.0f,
                                (int32_t)tb_rng_between(&rng, 0, 6), 1);
                count++;
            }
            break;
        }
        gui_update(&fixture);
        const size_t alive = record_rects(all, count);

        /* The same tree laid out whole: every widget at another scale,
         * then back. */
        tb_gui_set_scale(fixture.gui, 2.0f);
        gui_update(&fixture);
        tb_gui_set_scale(fixture.gui, 1.0f);
        gui_update(&fixture);
        size_t same = 0;
        for (size_t index = 0; index < count; index++)
        {
            if (!tb_widget_alive(all[index].widget))
            {
                continue;
            }
            const tb_canvas_rect whole = tb_widget_rect(all[index].widget);
            const tb_canvas_rect piece = all[index].rect;
            /* To a hundredth of a pixel: a length is the difference of two
             * edges, which units hold to a hair. */
            if (fabsf(whole.x - piece.x) < 0.005f && fabsf(whole.y - piece.y) < 0.005f &&
                fabsf(whole.width - piece.width) < 0.005f &&
                fabsf(whole.height - piece.height) < 0.005f)
            {
                same++;
            }
        }
        TB_TEST_REQUIRE_UINT(same, ==, alive);
    }
    gui_fixture_close(&fixture);
}

/* A kind whose size depends on what the GUI cannot see, here a number of
 * the test's own, is laid out again when it asks to be, and not before. */
static float outside_width = 20.0f;

static tb_vec2 outside_measure(tb_widget widget, const void *data)
{
    (void)widget;
    (void)data;
    return TB_LITERAL(tb_vec2){outside_width, 10.0f};
}

TB_TEST(gui_performance, a_kind_asks_to_be_laid_out_when_what_it_measures_changes)
{
    static const tb_widget_class outside_kind = {.name = "outside", .measure = outside_measure};
    gui_fixture fixture = {0};

    gui_fixture_open(&fixture, 1.0f);
    outside_width = 20.0f;
    const tb_widget widget = tb_widget_create(tb_gui_root(fixture.gui), &outside_kind);
    TB_TEST_REQUIRE(tb_grid(widget, NULL));
    const tb_widget beside = counted_box(tb_gui_root(fixture.gui), 10.0f, 10.0f, 0, 1);
    gui_update(&fixture);
    TB_TEST_EXPECT_FLOAT_NEAR(tb_widget_rect(widget).width, 20.0f, 1e-3);

    outside_width = 60.0f;
    gui_update(&fixture);
    TB_TEST_EXPECT_FLOAT_NEAR(tb_widget_rect(widget).width, 20.0f, 1e-3);
    TB_TEST_EXPECT(tb_widget_request_layout(widget));
    gui_update(&fixture);
    TB_TEST_EXPECT_FLOAT_NEAR(tb_widget_rect(widget).width, 60.0f, 1e-3);
    TB_TEST_EXPECT_FLOAT_NEAR(tb_widget_natural_size(widget).x, 60.0f, 1e-3);
    TB_TEST_EXPECT_FLOAT_NEAR(tb_widget_rect(beside).x, 60.0f, 1e-3);

    tb_widget_destroy(widget);
    TB_TEST_EXPECT(!tb_widget_request_layout(widget));
    gui_fixture_close(&fixture);
}

/* A widget squeezed and then given room again, by a change to the widget
 * beside it alone, shares its room out from what its grid wants, not from
 * the sizes the squeeze left its tracks with. */
TB_TEST(gui_performance, a_widget_given_room_again_shares_it_out_from_what_its_grid_wants)
{
    gui_fixture fixture = {0};

    gui_fixture_open(&fixture, 1.0f);
    const tb_widget root = tb_gui_root(fixture.gui);
    const tb_widget cell = tb_frame(root, TB_TEMPORARY_ZERO(tb_frame_desc));
    TB_TEST_REQUIRE(tb_grid(cell, TB_TEMPORARY(tb_grid_options, .sticky = TB_STICKY_EW)));
    TB_TEST_REQUIRE(tb_grid_column_configure(root, 0, TB_TEMPORARY(tb_grid_track, .weight = 1.0f)));
    TB_TEST_REQUIRE(tb_grid_column_configure(
        cell, 0, TB_TEMPORARY(tb_grid_track, .weight = 1.0f, .minsize = 95.0f)));
    TB_TEST_REQUIRE(tb_grid_column_configure(cell, 1, TB_TEMPORARY(tb_grid_track, .weight = 1.0f)));
    (void)counted_box(cell, 100.0f, 10.0f, 0, 0);
    const tb_widget second = counted_box(cell, 100.0f, 10.0f, 0, 1);
    TB_TEST_REQUIRE(
        tb_grid(second, TB_TEMPORARY(tb_grid_options, .column = 1, .sticky = TB_STICKY_W)));
    /* The widget beside it leaves it 100 of the 800 units, half of what
     * its two columns want: the first stops at its least size. */
    const tb_widget beside = counted_box(root, 700.0f, 10.0f, 0, 1);
    gui_update(&fixture);
    TB_TEST_EXPECT_FLOAT_NEAR(tb_widget_rect(cell).width, 100.0f, 1e-3);
    TB_TEST_EXPECT_FLOAT_NEAR(tb_widget_rect(second).x, 95.0f, 1e-3);

    /* Then 300: each column its 100 and half of what is over. */
    resize_box(beside, 500.0f, 10.0f);
    gui_update(&fixture);
    TB_TEST_EXPECT_FLOAT_NEAR(tb_widget_rect(cell).width, 300.0f, 1e-3);
    TB_TEST_EXPECT_FLOAT_NEAR(tb_widget_rect(second).x, 150.0f, 1e-3);
    gui_fixture_close(&fixture);
}

/* A widget taken out of its grid is drawn no more, nor is anything in it;
 * put back, it is drawn again, without a layout of the whole tree. */
TB_TEST(gui_performance, a_widget_out_of_its_grid_is_left_undrawn_with_what_is_in_it)
{
    gui_fixture fixture = {0};

    gui_fixture_open(&fixture, 1.0f);
    const tb_widget cell = weighted_cell(tb_gui_root(fixture.gui), 0, 0);
    const tb_widget inner = weighted_cell(cell, 0, 0);
    (void)counted_box(inner, 20.0f, 10.0f, 0, 0);
    (void)counted_box(inner, 20.0f, 10.0f, 1, 0);
    (void)counted_box(tb_gui_root(fixture.gui), 20.0f, 10.0f, 1, 0);
    gui_update(&fixture);
    TB_TEST_EXPECT_UINT(stats_of(&fixture).commands, ==, 3);

    tb_grid_forget(cell);
    gui_update(&fixture);
    TB_TEST_EXPECT_UINT(stats_of(&fixture).commands, ==, 1);
    TB_TEST_REQUIRE(tb_grid(cell, NULL));
    gui_update(&fixture);
    TB_TEST_EXPECT_UINT(stats_of(&fixture).commands, ==, 3);

    tb_widget_set_visible(inner, false);
    gui_update(&fixture);
    TB_TEST_EXPECT_UINT(stats_of(&fixture).commands, ==, 1);
    tb_widget_set_visible(inner, true);
    gui_update(&fixture);
    TB_TEST_EXPECT_UINT(stats_of(&fixture).commands, ==, 3);
    gui_fixture_close(&fixture);
}

/* ---------------------------------------------------------------------------
 * Many items, few drawn.
 * ------------------------------------------------------------------------- */

/* A list of a hundred thousand items is no widget for each, and draws the
 * rows of its window wherever it is scrolled to. */
TB_TEST(gui_performance, a_list_of_a_hundred_thousand_items_draws_its_window)
{
    gui_fixture fixture = {0};
    char text[32] = {0};

    gui_fixture_open(&fixture, 1.0f);
    const tb_widget list =
        tb_listbox(tb_gui_root(fixture.gui), TB_TEMPORARY(tb_listbox_desc, .height = 12));
    TB_TEST_REQUIRE(tb_grid(list, NULL));
    for (size_t index = 0; index < 100000; index++)
    {
        (void)tb_fmt_buffer(text, sizeof(text), "Record %zu", index);
        (void)tb_listbox_insert(list, SIZE_MAX, text);
    }
    gui_update(&fixture);
    TB_TEST_EXPECT_UINT(tb_listbox_size(list), ==, 100000);
    TB_TEST_EXPECT_UINT(stats_of(&fixture).widgets, <=, 4);
    const size_t at_top = stats_of(&fixture).commands;
    TB_TEST_EXPECT_UINT(at_top, <, 40);
    TB_TEST_REQUIRE(tb_listbox_see(list, 77777));
    gui_update(&fixture);
    TB_TEST_EXPECT_UINT(stats_of(&fixture).commands, <, 40);
    TB_TEST_EXPECT_UINT(stats_of(&fixture).commands, >=, 12);
    gui_fixture_close(&fixture);
}

/* Ten thousand widgets behind a scroll frame are laid out, and only those
 * seen are drawn. */
TB_TEST(gui_performance, widgets_behind_a_scroll_frame_are_not_drawn)
{
    gui_fixture fixture = {0};

    gui_fixture_open(&fixture, 1.0f);
    const tb_widget frame =
        tb_scrollframe(tb_gui_root(fixture.gui),
                       TB_TEMPORARY(tb_scrollframe_desc, .width = 300.0f, .height = 200.0f));
    TB_TEST_REQUIRE(tb_grid(frame, NULL));
    for (int32_t index = 0; index < 10000; index++)
    {
        (void)counted_box(frame, 20.0f, 10.0f, index / 10, index % 10);
    }
    gui_update(&fixture);
    TB_TEST_EXPECT_UINT(stats_of(&fixture).widgets, >=, 10001);
    /* Twenty rows of ten fit, with the frame's own bar. */
    TB_TEST_EXPECT_UINT(stats_of(&fixture).commands, <, 260);
    TB_TEST_REQUIRE(tb_widget_scroll_to(frame, TB_LITERAL(tb_vec2){0.0f, 5000.0f}));
    gui_update(&fixture);
    TB_TEST_EXPECT_UINT(stats_of(&fixture).commands, <, 260);
    TB_TEST_EXPECT_UINT(stats_of(&fixture).commands, >=, 200);
    gui_fixture_close(&fixture);
}

/* ---------------------------------------------------------------------------
 * Memory.
 * ------------------------------------------------------------------------- */

static void build_form(gui_fixture *fixture)
{
    const tb_widget root = tb_gui_root(fixture->gui);

    for (int32_t row = 0; row < 8; row++)
    {
        TB_TEST_REQUIRE(tb_grid(tb_label(root, TB_TEMPORARY(tb_label_desc, .text = "A setting")),
                                TB_TEMPORARY(tb_grid_options, .row = row)));
        TB_TEST_REQUIRE(
            tb_grid(tb_entry(root, TB_TEMPORARY(tb_entry_desc, .text = "value", .width = 12)),
                    TB_TEMPORARY(tb_grid_options, .row = row, .column = 1)));
        TB_TEST_REQUIRE(
            tb_grid(tb_checkbutton(root, TB_TEMPORARY(tb_checkbutton_desc, .text = "On")),
                    TB_TEMPORARY(tb_grid_options, .row = row, .column = 2)));
        TB_TEST_REQUIRE(tb_grid(tb_button(root, TB_TEMPORARY(tb_button_desc, .text = "Reset")),
                                TB_TEMPORARY(tb_grid_options, .row = row, .column = 3)));
    }
}

/* A GUI at rest allocates nothing, frame after frame, and says so in its
 * statistics, with the time its update took. */
TB_TEST(gui_performance, a_gui_at_rest_allocates_nothing)
{
    gui_fixture fixture = {0};

    gui_fixture_open(&fixture, 1.0f);
    build_form(&fixture);
    gui_update(&fixture);
    gui_update(&fixture);
    for (int32_t frame = 0; frame < 20; frame++)
    {
        const size_t made = tb_memory_allocations_made();

        gui_update(&fixture);
        TB_TEST_EXPECT_UINT(tb_memory_allocations_made() - made, ==, 0);
        TB_TEST_EXPECT_UINT(stats_of(&fixture).allocations, ==, 0);
    }
    TB_TEST_EXPECT_UINT(stats_of(&fixture).update_nanoseconds, >, 0);
    TB_TEST_EXPECT_UINT(stats_of(&fixture).paint_nanoseconds, <=,
                        stats_of(&fixture).update_nanoseconds);
    gui_fixture_close(&fixture);
}

/* The mouse moving over widgets it has been over allocates nothing either:
 * a widget's style in each state is worked out once. */
TB_TEST(gui_performance, the_mouse_over_widgets_seen_before_allocates_nothing)
{
    gui_fixture fixture = {0};

    gui_fixture_open(&fixture, 1.0f);
    build_form(&fixture);
    gui_update(&fixture);
    for (int32_t pass = 0; pass < 2; pass++)
    {
        const size_t made = tb_memory_allocations_made();

        for (float y = 5.0f; y < 300.0f; y += 9.0f)
        {
            gui_move(&fixture, y * 1.3f, y);
        }
        if (pass == 1)
        {
            TB_TEST_EXPECT_UINT(tb_memory_allocations_made() - made, ==, 0);
        }
    }
    gui_fixture_close(&fixture);
}

/* Widgets made, drawn and destroyed over and over leave as many blocks
 * allocated as the first round did, and every handle stale. */
TB_TEST(gui_performance, widgets_made_and_destroyed_leave_memory_as_it_was)
{
    gui_fixture fixture = {0};
    size_t after_first = 0;
    tb_widget last = TB_WIDGET_NONE;

    gui_fixture_open(&fixture, 1.0f);
    for (int32_t round = 0; round < 30; round++)
    {
        const tb_widget panel =
            tb_frame(tb_gui_root(fixture.gui), TB_TEMPORARY_ZERO(tb_frame_desc));

        TB_TEST_REQUIRE(tb_grid(panel, NULL));
        for (int32_t index = 0; index < 200; index++)
        {
            last = tb_button(panel, TB_TEMPORARY(tb_button_desc, .text = "Unit"));
            TB_TEST_REQUIRE(tb_grid(
                last, TB_TEMPORARY(tb_grid_options, .row = index / 20, .column = index % 20)));
        }
        gui_update(&fixture);
        gui_move(&fixture, 30.0f + (float)round, 20.0f);
        tb_widget_destroy(panel);
        gui_update(&fixture);
        TB_TEST_EXPECT(!tb_widget_alive(last));
        TB_TEST_EXPECT_UINT(stats_of(&fixture).widgets, ==, 1);
        if (round == 0)
        {
            after_first = tb_memory_allocation_count();
        }
    }
    TB_TEST_EXPECT_UINT(tb_memory_allocation_count(), ==, after_first);
    gui_fixture_close(&fixture);
}

/* A GUI changed every frame for a long time, its texts, its sizes, its
 * scrolling and the mouse, holds the memory it held after its first
 * frames. */
TB_TEST(gui_performance, a_long_run_holds_the_memory_it_started_with)
{
    gui_fixture fixture = {0};
    tb_widget labels[20] = TB_ZERO;
    char text[32] = {0};
    size_t warm = 0;

    gui_fixture_open(&fixture, 1.0f);
    const tb_widget frame =
        tb_scrollframe(tb_gui_root(fixture.gui),
                       TB_TEMPORARY(tb_scrollframe_desc, .width = 300.0f, .height = 200.0f));
    TB_TEST_REQUIRE(tb_grid(frame, NULL));
    for (int32_t index = 0; index < 20; index++)
    {
        labels[index] = tb_label(frame, TB_TEMPORARY(tb_label_desc, .text = "Unit"));
        TB_TEST_REQUIRE(tb_grid(labels[index], TB_TEMPORARY(tb_grid_options, .row = index)));
        (void)counted_box(frame, 30.0f, 30.0f, index, 1);
    }
    for (size_t step = 0; step < 3000; step++)
    {
        (void)tb_fmt_buffer(text, sizeof(text), "Unit %zu", step % 500);
        TB_TEST_REQUIRE(tb_widget_set_text(labels[step % 20], text));
        (void)tb_widget_scroll_to(frame, TB_LITERAL(tb_vec2){0.0f, (float)(step % 400)});
        gui_move(&fixture, (float)(step % 290), (float)(step % 190));
        if (step == 600)
        {
            /* Every text and every place has been met once by now. */
            warm = tb_memory_allocation_count();
        }
    }
    TB_TEST_EXPECT_UINT(tb_memory_allocation_count(), ==, warm);
    gui_fixture_close(&fixture);
}

/* ---------------------------------------------------------------------------
 * Text measured once.
 * ------------------------------------------------------------------------- */

/* Text is measured once for all that decides its size, and measured again
 * when any of it differs: the text, the width it wraps at, and the scale. */
TB_TEST(gui_performance, text_measured_again_is_as_large_as_it_was)
{
    gui_fixture fixture = {0};

    gui_fixture_open(&fixture, 1.0f);
    const tb_gui_text_block words = {.text = TB_TEXT("The quick brown fox jumps")};
    const tb_gui_text_block fewer = {.text = TB_TEXT("The quick brown fox")};
    const tb_gui_text_block wrapped = {.text = TB_TEXT("The quick brown fox jumps"),
                                       .wrap_length = 60.0f};
    const tb_vec2 first = tb_gui_measure_text(fixture.gui, &words);
    const tb_vec2 again = tb_gui_measure_text(fixture.gui, &words);

    TB_TEST_EXPECT_FLOAT(first.x, >, 0.0f);
    TB_TEST_EXPECT_FLOAT(again.x, ==, first.x);
    TB_TEST_EXPECT_FLOAT(again.y, ==, first.y);
    TB_TEST_EXPECT_FLOAT(tb_gui_measure_text(fixture.gui, &fewer).x, <, first.x);
    TB_TEST_EXPECT_FLOAT(tb_gui_measure_text(fixture.gui, &wrapped).y, >, first.y);
    TB_TEST_EXPECT_FLOAT(tb_gui_measure_text(fixture.gui, &wrapped).x, <=, 60.0f);
    /* At another scale it is measured at the display's pixels again. */
    gui_resize(&fixture, (uint32_t)(GUI_WIDTH * 1.5f), (uint32_t)(GUI_HEIGHT * 1.5f), 1.5f);
    gui_update(&fixture);
    const tb_vec2 scaled = tb_gui_measure_text(fixture.gui, &words);
    TB_TEST_EXPECT_FLOAT_NEAR(scaled.x, first.x, 1.0);
    gui_resize(&fixture, (uint32_t)GUI_WIDTH, (uint32_t)GUI_HEIGHT, 1.0f);
    gui_update(&fixture);
    TB_TEST_EXPECT_FLOAT(tb_gui_measure_text(fixture.gui, &words).x, ==, first.x);
    gui_fixture_close(&fixture);
}
