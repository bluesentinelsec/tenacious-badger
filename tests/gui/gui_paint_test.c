/* What a canvas widget, and a kind of a game's own, paints beyond boxes and
 * text: circles, polylines and curves, left out when they cannot be seen;
 * and a view, through which content with coordinates of its own is drawn
 * zoomed and panned, clipped to the widget, with the points of the GUI
 * found in it and a zoom that keeps what is under the mouse there. */
#include "badger/test.h"
#include "gui_fixture.h"

#include <math.h>
#include <stddef.h>
#include <stdint.h>

/* What a test's canvas paints: chosen by the case, through the widget's
 * user pointer. */
typedef struct painting
{
    int32_t what;
    tb_paint_view view;
    bool viewed;
    tb_canvas_rect bounds; /* the view's, as the paint said */
} painting;

enum
{
    PAINT_CIRCLES,
    PAINT_POLYLINE,
    PAINT_CURVES,
    PAINT_VIEWED
};

static const tb_vec4 ink = {1.0f, 1.0f, 1.0f, 1.0f};

static void paint_it(tb_widget widget, tb_gui_paint *paint, void *user)
{
    painting *const how = (painting *)user;
    const tb_canvas_rect rect = tb_gui_paint_rect(paint);

    (void)widget;
    if (how->viewed)
    {
        tb_gui_paint_set_view(paint, &how->view);
    }
    how->bounds = tb_gui_paint_view_bounds(paint);
    switch (how->what)
    {
    case PAINT_CIRCLES:
        tb_gui_paint_circle(paint, TB_LITERAL(tb_vec2){rect.x + 50.0f, rect.y + 40.0f}, 6.0f, ink);
        /* Wholly outside the widget: not drawn. */
        tb_gui_paint_circle(paint, TB_LITERAL(tb_vec2){rect.x - 50.0f, rect.y + 40.0f}, 6.0f, ink);
        tb_gui_paint_circle(paint, TB_LITERAL(tb_vec2){rect.x + 50.0f, rect.y + 900.0f}, 6.0f, ink);
        break;
    case PAINT_POLYLINE: {
        const tb_vec2 points[] = {{rect.x + 10.0f, rect.y + 10.0f},
                                  {rect.x + 90.0f, rect.y + 10.0f},
                                  {rect.x + 90.0f, rect.y + 60.0f},
                                  /* From here on, outside. */
                                  {rect.x + 900.0f, rect.y + 60.0f},
                                  {rect.x + 900.0f, rect.y + 10.0f},
                                  {rect.x + 990.0f, rect.y + 10.0f}};
        tb_gui_paint_polyline(paint, points, 6, 2.0f, ink);
        tb_gui_paint_polyline(paint, points, 1, 2.0f, ink);
        tb_gui_paint_polyline(paint, NULL, 0, 2.0f, ink);
        break;
    }
    case PAINT_CURVES:
        /* A short curve, a long one, and one outside. */
        tb_gui_paint_curve(paint, TB_LITERAL(tb_vec2){rect.x + 10.0f, rect.y + 10.0f},
                           TB_LITERAL(tb_vec2){rect.x + 14.0f, rect.y + 10.0f},
                           TB_LITERAL(tb_vec2){rect.x + 16.0f, rect.y + 14.0f},
                           TB_LITERAL(tb_vec2){rect.x + 20.0f, rect.y + 14.0f}, 2.0f, ink);
        tb_gui_paint_curve(paint, TB_LITERAL(tb_vec2){rect.x + 10.0f, rect.y + 30.0f},
                           TB_LITERAL(tb_vec2){rect.x + 150.0f, rect.y + 30.0f},
                           TB_LITERAL(tb_vec2){rect.x + 150.0f, rect.y + 150.0f},
                           TB_LITERAL(tb_vec2){rect.x + 290.0f, rect.y + 150.0f}, 2.0f, ink);
        tb_gui_paint_curve(paint, TB_LITERAL(tb_vec2){rect.x + 10.0f, rect.y + 900.0f},
                           TB_LITERAL(tb_vec2){rect.x + 150.0f, rect.y + 900.0f},
                           TB_LITERAL(tb_vec2){rect.x + 150.0f, rect.y + 950.0f},
                           TB_LITERAL(tb_vec2){rect.x + 290.0f, rect.y + 950.0f}, 2.0f, ink);
        break;
    case PAINT_VIEWED: {
        const tb_gui_text_block label = {.text = TB_TEXT("Node"), .anchor = TB_GUI_ANCHOR_NW};
        tb_gui_paint_fill(paint, TB_LITERAL(tb_canvas_rect){110.0f, 60.0f, 40.0f, 20.0f}, 4.0f,
                          ink);
        tb_gui_paint_outline(paint, TB_LITERAL(tb_canvas_rect){110.0f, 60.0f, 40.0f, 20.0f}, 4.0f,
                             1.0f, ink);
        tb_gui_paint_line(paint, TB_LITERAL(tb_vec2){100.0f, 50.0f},
                          TB_LITERAL(tb_vec2){150.0f, 80.0f}, 3.0f, ink);
        tb_gui_paint_circle(paint, TB_LITERAL(tb_vec2){150.0f, 70.0f}, 5.0f, ink);
        tb_gui_paint_text(paint, &label, TB_LITERAL(tb_canvas_rect){110.0f, 60.0f, 40.0f, 20.0f},
                          ink);
        /* Back in units of the GUI. */
        tb_gui_paint_set_view(paint, NULL);
        tb_gui_paint_fill(
            paint, TB_LITERAL(tb_canvas_rect){rect.x + 1.0f, rect.y + 2.0f, 3.0f, 4.0f}, 0.0f, ink);
        break;
    }
    default:
        break;
    }
}

static tb_widget canvas_of(gui_fixture *fixture, painting *how)
{
    const tb_widget canvas = tb_canvas_widget(
        tb_gui_root(fixture->gui), TB_TEMPORARY(tb_canvas_widget_desc, .width = 300.0f,
                                                .height = 200.0f, .draw = paint_it, .user = how));

    TB_TEST_REQUIRE(
        tb_grid(canvas, TB_TEMPORARY(tb_grid_options, .sticky = TB_STICKY_N | TB_STICKY_W,
                                     .padx = {40.0f, 0.0f}, .pady = {30.0f, 0.0f})));
    gui_update(fixture);
    return canvas;
}

static size_t count_of(const gui_fixture *fixture, tb_ui_command_type type)
{
    size_t count = 0;
    size_t found = 0;
    const tb_ui_command *const commands = tb_gui_commands(fixture->gui, &count);

    for (size_t index = 0; index < count; index++)
    {
        found += commands[index].type == type ? 1u : 0u;
    }
    return found;
}

static tb_ui_command first_of(const gui_fixture *fixture, tb_ui_command_type type)
{
    size_t count = 0;
    const tb_ui_command *const commands = tb_gui_commands(fixture->gui, &count);

    for (size_t index = 0; index < count; index++)
    {
        if (commands[index].type == type)
        {
            return commands[index];
        }
    }
    TB_TEST_REQUIRE(false);
    return TB_LITERAL(tb_ui_command) TB_ZERO;
}

/* A circle is drawn where it is, and not at all outside the widget. */
TB_TEST(gui_paint, a_circle_is_painted_where_it_can_be_seen)
{
    gui_fixture fixture = {0};
    painting how = {.what = PAINT_CIRCLES};

    gui_fixture_open(&fixture, 1.0f);
    const tb_widget canvas = canvas_of(&fixture, &how);
    TB_TEST_EXPECT_UINT(count_of(&fixture, TB_UI_COMMAND_CIRCLE), ==, 1);
    const tb_ui_command circle = first_of(&fixture, TB_UI_COMMAND_CIRCLE);
    TB_TEST_EXPECT_FLOAT_NEAR(circle.radius, 6.0f, 1e-4);
    TB_TEST_EXPECT_FLOAT_NEAR(circle.rect.x + circle.rect.width * 0.5f,
                              tb_widget_rect(canvas).x + 50.0f, 1e-3);
    TB_TEST_EXPECT_FLOAT_NEAR(circle.rect.y + circle.rect.height * 0.5f,
                              tb_widget_rect(canvas).y + 40.0f, 1e-3);
    gui_fixture_close(&fixture);
}

/* A polyline is a line from each point to the next, less those that
 * cannot be seen; one point, or none, is no line. */
TB_TEST(gui_paint, a_polyline_is_its_segments_that_can_be_seen)
{
    gui_fixture fixture = {0};
    painting how = {.what = PAINT_POLYLINE};

    gui_fixture_open(&fixture, 1.0f);
    const tb_widget canvas = canvas_of(&fixture, &how);
    /* Two inside, one that leaves the widget, and two beyond it. */
    TB_TEST_EXPECT_UINT(count_of(&fixture, TB_UI_COMMAND_LINE), ==, 3);
    const tb_ui_command line = first_of(&fixture, TB_UI_COMMAND_LINE);
    TB_TEST_EXPECT_FLOAT_NEAR(line.from.x, tb_widget_rect(canvas).x + 10.0f, 1e-3);
    TB_TEST_EXPECT_FLOAT_NEAR(line.to.x, tb_widget_rect(canvas).x + 90.0f, 1e-3);
    TB_TEST_EXPECT_FLOAT_NEAR(line.thickness, 2.0f, 1e-4);
    gui_fixture_close(&fixture);
}

/* A curve is lines from its start to its end, more of them the longer it
 * is on the display, and none when it is outside the widget. */
TB_TEST(gui_paint, a_curve_is_lines_as_many_as_its_length_asks)
{
    size_t at_one = 0;

    for (int32_t pass = 0; pass < 2; pass++)
    {
        gui_fixture fixture = {0};
        painting how = {.what = PAINT_CURVES};
        size_t count = 0;

        gui_fixture_open(&fixture, pass == 0 ? 1.0f : 2.0f);
        const tb_widget canvas = canvas_of(&fixture, &how);
        const tb_canvas_rect rect = tb_widget_rect(canvas);
        const tb_ui_command *const commands = tb_gui_commands(fixture.gui, &count);
        const size_t lines = count_of(&fixture, TB_UI_COMMAND_LINE);
        /* The short one is four lines at least; the long one many more;
         * the third none. */
        TB_TEST_EXPECT_UINT(lines, >, 4 + 20);
        TB_TEST_EXPECT_UINT(lines, <=, 64 + 64);
        if (pass == 0)
        {
            at_one = lines;
        }
        else
        {
            /* At twice the pixels a unit, the same curve is longer. */
            TB_TEST_EXPECT_UINT(lines, >, at_one);
        }
        /* The first starts where the short curve starts; each goes on from
         * the one before; the last of the long curve ends at its end. */
        size_t seen = 0;
        tb_vec2 before = {0};
        tb_vec2 last = {0};
        for (size_t index = 0; index < count; index++)
        {
            if (commands[index].type != TB_UI_COMMAND_LINE)
            {
                continue;
            }
            if (seen == 0)
            {
                TB_TEST_EXPECT_FLOAT_NEAR(commands[index].from.x, rect.x + 10.0f, 1e-3);
                TB_TEST_EXPECT_FLOAT_NEAR(commands[index].from.y, rect.y + 10.0f, 1e-3);
            }
            else if (fabsf(commands[index].from.x - before.x) > 1e-3f)
            {
                /* The second curve begins. */
                TB_TEST_EXPECT_FLOAT_NEAR(before.x, rect.x + 20.0f, 1e-3);
                TB_TEST_EXPECT_FLOAT_NEAR(commands[index].from.y, rect.y + 30.0f, 1e-3);
            }
            before = commands[index].to;
            last = commands[index].to;
            seen++;
        }
        TB_TEST_EXPECT_FLOAT_NEAR(last.x, rect.x + 290.0f, 1e-3);
        TB_TEST_EXPECT_FLOAT_NEAR(last.y, rect.y + 150.0f, 1e-3);
        gui_fixture_close(&fixture);
    }
}

/* In a view, what is painted is placed and sized by it: rectangles, their
 * corners, line widths, circles and text; it is still clipped to the
 * widget; and without the view, painting is in units of the GUI again. */
TB_TEST(gui_paint, a_view_places_and_sizes_what_is_painted)
{
    gui_fixture fixture = {0};
    painting how = {.what = PAINT_VIEWED, .view = {{100.0f, 50.0f}, 2.0f}, .viewed = true};
    size_t count = 0;

    gui_fixture_open(&fixture, 1.0f);
    const tb_widget canvas = canvas_of(&fixture, &how);
    const tb_canvas_rect rect = tb_widget_rect(canvas);
    const tb_ui_command *const commands = tb_gui_commands(fixture.gui, &count);
    TB_TEST_REQUIRE_UINT(count, ==, 6);

    /* The content's (110, 60) is 10 by 10 from the origin: 20 by 20 units
     * from the widget's corner, twice the size. */
    TB_TEST_EXPECT_UINT(commands[0].type, ==, TB_UI_COMMAND_RECT);
    TB_TEST_EXPECT_FLOAT_NEAR(commands[0].rect.x, rect.x + 20.0f, 1e-3);
    TB_TEST_EXPECT_FLOAT_NEAR(commands[0].rect.y, rect.y + 20.0f, 1e-3);
    TB_TEST_EXPECT_FLOAT_NEAR(commands[0].rect.width, 80.0f, 1e-3);
    TB_TEST_EXPECT_FLOAT_NEAR(commands[0].rect.height, 40.0f, 1e-3);
    TB_TEST_EXPECT_FLOAT_NEAR(commands[0].radius, 8.0f, 1e-3);
    TB_TEST_EXPECT_UINT(commands[1].type, ==, TB_UI_COMMAND_OUTLINE);
    TB_TEST_EXPECT_FLOAT_NEAR(commands[1].thickness, 2.0f, 1e-3);
    TB_TEST_EXPECT_UINT(commands[2].type, ==, TB_UI_COMMAND_LINE);
    TB_TEST_EXPECT_FLOAT_NEAR(commands[2].from.x, rect.x, 1e-3);
    TB_TEST_EXPECT_FLOAT_NEAR(commands[2].to.x, rect.x + 100.0f, 1e-3);
    TB_TEST_EXPECT_FLOAT_NEAR(commands[2].to.y, rect.y + 60.0f, 1e-3);
    TB_TEST_EXPECT_FLOAT_NEAR(commands[2].thickness, 6.0f, 1e-3);
    TB_TEST_EXPECT_UINT(commands[3].type, ==, TB_UI_COMMAND_CIRCLE);
    TB_TEST_EXPECT_FLOAT_NEAR(commands[3].radius, 10.0f, 1e-3);
    TB_TEST_EXPECT_UINT(commands[4].type, ==, TB_UI_COMMAND_TEXT);
    TB_TEST_EXPECT_FLOAT_NEAR(commands[4].font_size, GUI_FONT_SIZE * 2.0f, 1e-3);
    TB_TEST_EXPECT_FLOAT_NEAR(commands[4].rect.x, rect.x + 20.0f, 1e-3);
    /* Clipped to the widget, as ever. */
    for (size_t index = 0; index < 4; index++)
    {
        TB_TEST_EXPECT_FLOAT_NEAR(commands[index].clip.x, rect.x, 1e-3);
        TB_TEST_EXPECT_FLOAT_NEAR(commands[index].clip.width, rect.width, 1e-3);
    }
    /* After the view, units of the GUI. */
    TB_TEST_EXPECT_FLOAT_NEAR(commands[5].rect.x, rect.x + 1.0f, 1e-3);
    TB_TEST_EXPECT_FLOAT_NEAR(commands[5].rect.width, 3.0f, 1e-3);

    /* What the view shows of the content: from its origin, half the
     * widget's size at a zoom of 2. */
    TB_TEST_EXPECT_FLOAT_NEAR(how.bounds.x, 100.0f, 1e-3);
    TB_TEST_EXPECT_FLOAT_NEAR(how.bounds.y, 50.0f, 1e-3);
    TB_TEST_EXPECT_FLOAT_NEAR(how.bounds.width, 150.0f, 1e-3);
    TB_TEST_EXPECT_FLOAT_NEAR(how.bounds.height, 100.0f, 1e-3);
    /* Without a view, the paint's bounds are the widget's clip; and a zoom
     * that is not more than 0 is 1. */
    how.viewed = false;
    gui_update(&fixture);
    TB_TEST_EXPECT_FLOAT_NEAR(how.bounds.x, rect.x, 1e-3);
    TB_TEST_EXPECT_FLOAT_NEAR(how.bounds.width, rect.width, 1e-3);
    how.viewed = true;
    how.view = TB_LITERAL(tb_paint_view){{0.0f, 0.0f}, 0.0f};
    gui_update(&fixture);
    TB_TEST_EXPECT_FLOAT_NEAR(how.bounds.width, rect.width, 1e-3);
    gui_fixture_close(&fixture);
}

/* A point of the GUI is found in a view's content and back; and a zoom
 * about a point keeps what is under the point there, within its limits. */
TB_TEST(gui_paint, a_views_points_and_a_zoom_about_one)
{
    const tb_canvas_rect rect = {40.0f, 30.0f, 300.0f, 200.0f};
    tb_paint_view view = {{100.0f, 50.0f}, 2.0f};
    const tb_vec2 mouse = {140.0f, 90.0f};

    const tb_vec2 held = tb_paint_view_point(&view, rect, mouse);
    TB_TEST_EXPECT_FLOAT_NEAR(held.x, 150.0f, 1e-4);
    TB_TEST_EXPECT_FLOAT_NEAR(held.y, 80.0f, 1e-4);
    const tb_vec2 back = tb_paint_view_place(&view, rect, held);
    TB_TEST_EXPECT_FLOAT_NEAR(back.x, mouse.x, 1e-4);
    TB_TEST_EXPECT_FLOAT_NEAR(back.y, mouse.y, 1e-4);

    tb_paint_view_zoom_about(&view, rect, mouse, 1.5f, 0.25f, 8.0f);
    TB_TEST_EXPECT_FLOAT_NEAR(view.zoom, 3.0f, 1e-4);
    const tb_vec2 still = tb_paint_view_point(&view, rect, mouse);
    TB_TEST_EXPECT_FLOAT_NEAR(still.x, held.x, 1e-3);
    TB_TEST_EXPECT_FLOAT_NEAR(still.y, held.y, 1e-3);
    /* Past its limits it stops, and the point still holds. */
    tb_paint_view_zoom_about(&view, rect, mouse, 100.0f, 0.25f, 8.0f);
    TB_TEST_EXPECT_FLOAT_NEAR(view.zoom, 8.0f, 1e-4);
    tb_paint_view_zoom_about(&view, rect, mouse, 0.0001f, 0.25f, 8.0f);
    TB_TEST_EXPECT_FLOAT_NEAR(view.zoom, 0.25f, 1e-4);
    const tb_vec2 far_out = tb_paint_view_point(&view, rect, mouse);
    TB_TEST_EXPECT_FLOAT_NEAR(far_out.x, held.x, 1e-2);
    /* A view of no zoom is one of 1. */
    view = TB_LITERAL(tb_paint_view){{10.0f, 10.0f}, 0.0f};
    TB_TEST_EXPECT_FLOAT_NEAR(tb_paint_view_point(&view, rect, mouse).x, 110.0f, 1e-4);
    TB_TEST_EXPECT_FLOAT_NEAR(
        tb_paint_view_place(&view, rect, TB_LITERAL(tb_vec2){110.0f, 70.0f}).x, 140.0f, 1e-4);
}
