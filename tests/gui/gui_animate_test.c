/* Animation in the retained GUI: a widget's opacity, shift and scale, which
 * its commands and the mouse follow and its place does not; properties
 * animated by the seconds an update is given, the same at any frame rate;
 * animations replaced, stopped, repeated and run in sequence; the fades,
 * slides and screen transitions made of them; and styles whose colors ease
 * between states. */
#include "badger/test.h"
#include "gui_fixture.h"

#include "badger/memory.h"

#include <math.h>
#include <stddef.h>
#include <stdint.h>

static tb_widget box_in(tb_widget parent, float width, float height, int32_t row, int32_t column)
{
    const tb_widget box = gui_box(parent, width, height);

    TB_TEST_REQUIRE(tb_grid(
        box,
        &(tb_grid_options){.row = row, .column = column, .sticky = TB_STICKY_N | TB_STICKY_W}));
    return box;
}

/* The command a box draws: the fill of its rectangle, the `index`th of the
 * frame. */
static tb_ui_command command_at(const gui_fixture *fixture, size_t index)
{
    size_t count = 0;
    const tb_ui_command *const commands = tb_gui_commands(fixture->gui, &count);

    TB_TEST_REQUIRE_UINT(index, <, count);
    return commands[index];
}

static void expect_rect(tb_canvas_rect rect, float x, float y, float width, float height)
{
    TB_TEST_EXPECT_FLOAT_NEAR(rect.x, x, 1e-3);
    TB_TEST_EXPECT_FLOAT_NEAR(rect.y, y, 1e-3);
    TB_TEST_EXPECT_FLOAT_NEAR(rect.width, width, 1e-3);
    TB_TEST_EXPECT_FLOAT_NEAR(rect.height, height, 1e-3);
}

/* Run updates of `step` seconds until `seconds` have passed. */
static void run_for(gui_fixture *fixture, double seconds, double step)
{
    const int32_t steps = (int32_t)floor(seconds / step + 0.5);

    for (int32_t index = 0; index < steps; index++)
    {
        tb_gui_update(fixture->gui, step);
    }
}

static float number_of(tb_widget widget, const char *name)
{
    tb_gui_value value = {0};

    TB_TEST_REQUIRE(tb_widget_get(widget, name, &value));
    TB_TEST_REQUIRE_UINT(value.type, ==, TB_GUI_TYPE_FLOAT);
    return value.number;
}

typedef struct ended
{
    int32_t finished;
    int32_t stopped;
    tb_widget widget;
    bool destroy; /* destroy the widget from the callback */
} ended;

static void on_done(tb_widget widget, bool finished, void *user)
{
    ended *const record = user;

    record->widget = widget;
    if (finished)
    {
        record->finished++;
    }
    else
    {
        record->stopped++;
    }
    if (record->destroy)
    {
        tb_widget_destroy(widget);
    }
}

/* ---------------------------------------------------------------------------
 * Opacity, shift and scale.
 * ------------------------------------------------------------------------- */

/* A widget is drawn as it is laid out until it is told otherwise, and its
 * three numbers are properties by name as well. */
TB_TEST(gui_animate, a_widget_has_an_opacity_a_shift_and_a_scale)
{
    gui_fixture fixture = {0};
    tb_gui_value value = {0};

    gui_fixture_open(&fixture, 1.0f);
    const tb_widget box = box_in(tb_gui_root(fixture.gui), 40.0f, 20.0f, 0, 0);
    TB_TEST_EXPECT_FLOAT(tb_widget_opacity(box), ==, 1.0f);
    TB_TEST_EXPECT_FLOAT(tb_widget_scale(box), ==, 1.0f);
    TB_TEST_EXPECT_FLOAT(tb_widget_shift(box).x, ==, 0.0f);

    TB_TEST_EXPECT(tb_widget_set_opacity(box, 0.25f));
    TB_TEST_EXPECT(tb_widget_set_shift(box, (tb_vec2){3.0f, -4.0f}));
    TB_TEST_EXPECT(tb_widget_set_scale(box, 1.5f));
    TB_TEST_EXPECT_FLOAT(number_of(box, "opacity"), ==, 0.25f);
    TB_TEST_EXPECT_FLOAT(number_of(box, "scale"), ==, 1.5f);
    TB_TEST_REQUIRE(tb_widget_get(box, "shift", &value));
    TB_TEST_EXPECT_FLOAT(value.vec2.x, ==, 3.0f);
    TB_TEST_EXPECT_FLOAT(value.vec2.y, ==, -4.0f);

    /* By name, and kept within what makes sense. */
    value = tb_gui_float(7.0f);
    TB_TEST_EXPECT(tb_widget_set(box, "opacity", &value));
    TB_TEST_EXPECT_FLOAT(tb_widget_opacity(box), ==, 1.0f);
    TB_TEST_EXPECT(tb_widget_set_opacity(box, -1.0f));
    TB_TEST_EXPECT_FLOAT(tb_widget_opacity(box), ==, 0.0f);
    value = tb_gui_float(0.0f);
    TB_TEST_EXPECT(!tb_widget_set(box, "scale", &value));
    TB_TEST_EXPECT(!tb_widget_set_scale(box, -2.0f));
    TB_TEST_EXPECT_FLOAT(tb_widget_scale(box), ==, 1.5f);
    value = tb_gui_vec2((tb_vec2){9.0f, 8.0f});
    TB_TEST_EXPECT(tb_widget_set(box, "shift", &value));
    TB_TEST_EXPECT_FLOAT(tb_widget_shift(box).x, ==, 9.0f);

    /* A widget that is gone has none to set, and reads as one untouched. */
    tb_widget_destroy(box);
    TB_TEST_EXPECT(!tb_widget_set_opacity(box, 0.5f));
    TB_TEST_EXPECT(!tb_widget_set_shift(box, (tb_vec2){1.0f, 1.0f}));
    TB_TEST_EXPECT(!tb_widget_set_scale(box, 2.0f));
    TB_TEST_EXPECT_FLOAT(tb_widget_opacity(box), ==, 1.0f);
    TB_TEST_EXPECT_FLOAT(tb_widget_scale(box), ==, 1.0f);
    TB_TEST_EXPECT_FLOAT(tb_widget_shift(box).y, ==, 0.0f);
    gui_fixture_close(&fixture);
}

/* What a widget draws is moved, sized about its middle and faded, with
 * what the widgets in it draw; its place in its grid, and the widget
 * beside it, are as they were. */
TB_TEST(gui_animate, a_widget_and_what_is_in_it_are_drawn_moved_sized_and_faded)
{
    gui_fixture fixture = {0};

    gui_fixture_open(&fixture, 1.0f);
    const tb_widget root = tb_gui_root(fixture.gui);
    const tb_widget outer = box_in(root, 100.0f, 60.0f, 0, 0);
    const tb_widget inner = box_in(outer, 20.0f, 10.0f, 0, 0);
    const tb_widget beside = box_in(root, 30.0f, 30.0f, 0, 1);
    gui_update(&fixture);
    expect_rect(command_at(&fixture, 0).rect, 0.0f, 0.0f, 100.0f, 60.0f);
    expect_rect(command_at(&fixture, 1).rect, 0.0f, 0.0f, 20.0f, 10.0f);
    expect_rect(command_at(&fixture, 2).rect, 100.0f, 0.0f, 30.0f, 30.0f);

    TB_TEST_REQUIRE(tb_widget_set_shift(outer, (tb_vec2){10.0f, 5.0f}));
    TB_TEST_REQUIRE(tb_widget_set_opacity(outer, 0.5f));
    gui_update(&fixture);
    expect_rect(command_at(&fixture, 0).rect, 10.0f, 5.0f, 100.0f, 60.0f);
    expect_rect(command_at(&fixture, 1).rect, 10.0f, 5.0f, 20.0f, 10.0f);
    TB_TEST_EXPECT_FLOAT_NEAR(command_at(&fixture, 0).color.w, 0.5f, 1e-4);
    TB_TEST_EXPECT_FLOAT_NEAR(command_at(&fixture, 1).color.w, 0.5f, 1e-4);
    /* Layout did not move, nor did what is beside it. */
    expect_rect(tb_widget_rect(outer), 0.0f, 0.0f, 100.0f, 60.0f);
    expect_rect(command_at(&fixture, 2).rect, 100.0f, 0.0f, 30.0f, 30.0f);
    TB_TEST_EXPECT_FLOAT(command_at(&fixture, 2).color.w, ==, 1.0f);

    /* Twice the size about its middle, (50, 30): its corner goes to
     * (-50, -30). A widget in it that fades too is fainter still. */
    TB_TEST_REQUIRE(tb_widget_set_shift(outer, (tb_vec2){0}));
    TB_TEST_REQUIRE(tb_widget_set_scale(outer, 2.0f));
    TB_TEST_REQUIRE(tb_widget_set_opacity(inner, 0.5f));
    gui_update(&fixture);
    expect_rect(command_at(&fixture, 0).rect, -50.0f, -30.0f, 200.0f, 120.0f);
    expect_rect(command_at(&fixture, 1).rect, -50.0f, -30.0f, 40.0f, 20.0f);
    TB_TEST_EXPECT_FLOAT_NEAR(command_at(&fixture, 1).color.w, 0.25f, 1e-4);

    /* Put back, everything is drawn as laid out. */
    TB_TEST_REQUIRE(tb_widget_set_scale(outer, 1.0f));
    TB_TEST_REQUIRE(tb_widget_set_opacity(outer, 1.0f));
    TB_TEST_REQUIRE(tb_widget_set_opacity(inner, 1.0f));
    gui_update(&fixture);
    expect_rect(command_at(&fixture, 1).rect, 0.0f, 0.0f, 20.0f, 10.0f);
    TB_TEST_EXPECT_FLOAT(command_at(&fixture, 1).color.w, ==, 1.0f);
    (void)beside;
    gui_fixture_close(&fixture);
}

/* A widget moved is still seen only through the widgets it is in: slid
 * past its scroll frame's edge, it is cut off there. */
TB_TEST(gui_animate, a_widget_moved_is_still_clipped_by_what_it_is_in)
{
    gui_fixture fixture = {0};

    gui_fixture_open(&fixture, 1.0f);
    const tb_widget frame = tb_scrollframe(
        tb_gui_root(fixture.gui), &(tb_scrollframe_desc){.width = 100.0f, .height = 80.0f});
    TB_TEST_REQUIRE(tb_grid(frame, NULL));
    const tb_widget box = box_in(frame, 40.0f, 20.0f, 0, 0);
    gui_update(&fixture);
    const tb_canvas_rect seen = command_at(&fixture, 0).clip;
    expect_rect(seen, 0.0f, 0.0f, 40.0f, 20.0f);

    TB_TEST_REQUIRE(tb_widget_set_shift(box, (tb_vec2){80.0f, 70.0f}));
    gui_update(&fixture);
    const tb_ui_command moved = command_at(&fixture, 0);
    expect_rect(moved.rect, 80.0f, 70.0f, 40.0f, 20.0f);
    /* Seen through the frame's 100 by 80: 20 by 10 of it are left. */
    expect_rect(moved.clip, 80.0f, 70.0f, 20.0f, 10.0f);
    gui_fixture_close(&fixture);
}

/* The mouse finds a widget where it is drawn, and the events it is given
 * hold the mouse where the widget's layout has it. */
TB_TEST(gui_animate, the_mouse_finds_a_widget_where_it_is_drawn)
{
    gui_fixture fixture = {0};
    gui_log log = {0};
    tb_gui_stats stats = {0};

    gui_fixture_open(&fixture, 1.0f);
    const tb_widget box = box_in(tb_gui_root(fixture.gui), 40.0f, 20.0f, 0, 0);
    gui_record_all(box, &log);
    TB_TEST_REQUIRE(tb_widget_set_shift(box, (tb_vec2){200.0f, 100.0f}));
    gui_update(&fixture);

    /* Where it was laid out, there is nothing now. */
    gui_move(&fixture, 10.0f, 10.0f);
    tb_gui_stats_of(fixture.gui, &stats);
    TB_TEST_EXPECT(!tb_widget_equal(stats.hovered, box));
    gui_move(&fixture, 210.0f, 110.0f);
    tb_gui_stats_of(fixture.gui, &stats);
    TB_TEST_EXPECT(tb_widget_equal(stats.hovered, box));
    gui_press(&fixture, TB_MOUSE_BUTTON_LEFT);
    gui_release(&fixture, TB_MOUSE_BUTTON_LEFT);
    TB_TEST_EXPECT_UINT(gui_log_count(&log, TB_GUI_EVENT_PRESS, box), ==, 1);
    TB_TEST_EXPECT_UINT(gui_log_count(&log, TB_GUI_EVENT_CLICK, box), ==, 1);
    /* A point of the GUI, as the widget sees it. */
    const tb_vec2 seen = tb_widget_point(box, (tb_vec2){210.0f, 110.0f});
    TB_TEST_EXPECT_FLOAT_NEAR(seen.x, 10.0f, 1e-3);
    TB_TEST_EXPECT_FLOAT_NEAR(seen.y, 10.0f, 1e-3);

    /* Twice its size about its middle, it reaches from (-20, -10) to
     * (60, 30), and a point near its new corner is one near its old. */
    TB_TEST_REQUIRE(tb_widget_set_shift(box, (tb_vec2){0}));
    TB_TEST_REQUIRE(tb_widget_set_scale(box, 2.0f));
    gui_update(&fixture);
    gui_move(&fixture, 58.0f, 28.0f);
    tb_gui_stats_of(fixture.gui, &stats);
    TB_TEST_EXPECT(tb_widget_equal(stats.hovered, box));
    const tb_vec2 corner = tb_widget_point(box, (tb_vec2){58.0f, 28.0f});
    TB_TEST_EXPECT_FLOAT_NEAR(corner.x, 39.0f, 1e-3);
    TB_TEST_EXPECT_FLOAT_NEAR(corner.y, 19.0f, 1e-3);
    gui_move(&fixture, 70.0f, 28.0f);
    tb_gui_stats_of(fixture.gui, &stats);
    TB_TEST_EXPECT(!tb_widget_equal(stats.hovered, box));
    /* With nothing drawn otherwise, a point is itself. */
    TB_TEST_REQUIRE(tb_widget_set_scale(box, 1.0f));
    TB_TEST_EXPECT_FLOAT(tb_widget_point(box, (tb_vec2){5.0f, 6.0f}).x, ==, 5.0f);
    TB_TEST_EXPECT_FLOAT(tb_widget_point(TB_WIDGET_NONE, (tb_vec2){5.0f, 6.0f}).y, ==, 6.0f);
    gui_fixture_close(&fixture);
}

/* ---------------------------------------------------------------------------
 * Animations.
 * ------------------------------------------------------------------------- */

/* A property goes from where it is to its end over its time, is at its end
 * exactly when the time is up, and its callback hears it once. */
TB_TEST(gui_animate, a_property_goes_to_its_end_over_its_time)
{
    gui_fixture fixture = {0};
    ended record = {0};

    gui_fixture_open(&fixture, 1.0f);
    const tb_widget box = box_in(tb_gui_root(fixture.gui), 40.0f, 20.0f, 0, 0);
    const tb_animation fade =
        tb_widget_animate(box, &(tb_animation_desc){.property = "opacity",
                                                    .to = tb_gui_float(0.0f),
                                                    .duration = 1.0,
                                                    .ease = TB_GUI_EASE_LINEAR,
                                                    .done = on_done,
                                                    .user = &record});
    TB_TEST_EXPECT(tb_animation_running(fade));
    TB_TEST_EXPECT_UINT(tb_gui_animation_count(fixture.gui), ==, 1);
    run_for(&fixture, 0.25, 1.0 / 60.0);
    TB_TEST_EXPECT_FLOAT_NEAR(tb_widget_opacity(box), 0.75f, 1e-3);
    TB_TEST_EXPECT_FLOAT_NEAR(command_at(&fixture, 0).color.w, 0.75f, 1e-3);
    run_for(&fixture, 0.5, 1.0 / 60.0);
    TB_TEST_EXPECT_FLOAT_NEAR(tb_widget_opacity(box), 0.25f, 1e-3);
    TB_TEST_EXPECT_INT(record.finished, ==, 0);
    run_for(&fixture, 0.25, 1.0 / 60.0);
    gui_update(&fixture);
    TB_TEST_EXPECT_FLOAT(tb_widget_opacity(box), ==, 0.0f);
    TB_TEST_EXPECT(!tb_animation_running(fade));
    TB_TEST_EXPECT_UINT(tb_gui_animation_count(fixture.gui), ==, 0);
    TB_TEST_EXPECT_INT(record.finished, ==, 1);
    TB_TEST_EXPECT_INT(record.stopped, ==, 0);
    TB_TEST_EXPECT(tb_widget_equal(record.widget, box));
    /* It has ended: it is not stopped again. */
    TB_TEST_EXPECT(!tb_animation_stop(fade, true));
    TB_TEST_EXPECT(!tb_animation_running(TB_ANIMATION_NONE));
    gui_fixture_close(&fixture);
}

/* An animation takes its time whatever the frame rate: at half its time it
 * is as far along at 144, 60 and 30 frames a second and in uneven frames,
 * and one long frame ends it at its end. */
TB_TEST(gui_animate, an_animation_takes_the_same_time_at_any_frame_rate)
{
    static const double steps[] = {1.0 / 144.0, 1.0 / 60.0, 1.0 / 30.0, 0.05};
    float halfway[TB_TEST_COUNT_OF(steps)] = {0};

    for (size_t index = 0; index < TB_TEST_COUNT_OF(steps); index++)
    {
        gui_fixture fixture = {0};

        gui_fixture_open(&fixture, 1.0f);
        const tb_widget box = box_in(tb_gui_root(fixture.gui), 40.0f, 20.0f, 0, 0);
        (void)tb_widget_animate(box,
                                &(tb_animation_desc){.property = "shift",
                                                     .to = tb_gui_vec2((tb_vec2){200.0f, 0.0f}),
                                                     .duration = 0.6,
                                                     .ease = TB_GUI_EASE_IN_OUT});
        double passed = 0.0;
        while (passed + steps[index] <= 0.3 + 1e-9)
        {
            tb_gui_update(fixture.gui, steps[index]);
            passed += steps[index];
        }
        /* The rest of the way to 0.3 seconds, in one more frame. */
        tb_gui_update(fixture.gui, 0.3 - passed);
        halfway[index] = tb_widget_shift(box).x;
        tb_gui_update(fixture.gui, 5.0);
        TB_TEST_EXPECT_FLOAT(tb_widget_shift(box).x, ==, 200.0f);
        TB_TEST_EXPECT_UINT(tb_gui_animation_count(fixture.gui), ==, 0);
        gui_fixture_close(&fixture);
    }
    for (size_t index = 0; index < TB_TEST_COUNT_OF(steps); index++)
    {
        TB_TEST_CONTEXT("frames of %f seconds", steps[index]);
        TB_TEST_EXPECT_FLOAT_NEAR(halfway[index], 100.0f, 0.05);
    }
}

/* It waits out its delay, and starts from where the property is then,
 * unless it was told where to start. */
TB_TEST(gui_animate, an_animation_waits_its_delay_and_starts_where_the_property_is)
{
    gui_fixture fixture = {0};

    gui_fixture_open(&fixture, 1.0f);
    const tb_widget box = box_in(tb_gui_root(fixture.gui), 40.0f, 20.0f, 0, 0);
    TB_TEST_REQUIRE(tb_widget_set_opacity(box, 0.8f));
    (void)tb_widget_animate(box, &(tb_animation_desc){.property = "opacity",
                                                      .to = tb_gui_float(0.0f),
                                                      .duration = 1.0,
                                                      .delay = 0.5,
                                                      .ease = TB_GUI_EASE_LINEAR});
    run_for(&fixture, 0.25, 0.05);
    TB_TEST_EXPECT_FLOAT(tb_widget_opacity(box), ==, 0.8f);
    /* Changed while it waits: that is where it starts. */
    TB_TEST_REQUIRE(tb_widget_set_opacity(box, 0.4f));
    run_for(&fixture, 0.75, 0.05);
    TB_TEST_EXPECT_FLOAT_NEAR(tb_widget_opacity(box), 0.2f, 1e-3);
    run_for(&fixture, 0.6, 0.05);
    TB_TEST_EXPECT_FLOAT(tb_widget_opacity(box), ==, 0.0f);

    /* Told where to start, it starts there. */
    (void)tb_widget_animate(box, &(tb_animation_desc){.property = "scale",
                                                      .from = tb_gui_float(3.0f),
                                                      .has_from = true,
                                                      .to = tb_gui_float(1.0f),
                                                      .duration = 1.0,
                                                      .ease = TB_GUI_EASE_LINEAR});
    run_for(&fixture, 0.5, 0.05);
    TB_TEST_EXPECT_FLOAT_NEAR(tb_widget_scale(box), 2.0f, 1e-3);
    gui_fixture_close(&fixture);
}

/* A number, two numbers and a color of a kind's own animate; a property of
 * another type, one the widget has not, or an end of another type than the
 * property's, is refused. */
TB_TEST(gui_animate, numbers_and_colors_animate_and_other_properties_are_refused)
{
    gui_fixture fixture = {0};
    tb_gui_value value = {0};

    gui_fixture_open(&fixture, 1.0f);
    const tb_widget root = tb_gui_root(fixture.gui);
    const tb_widget bar =
        tb_progressbar(root, &(tb_progressbar_desc){.maximum = 100.0f, .length = 100.0f});
    const tb_widget picture = tb_image_widget(root, &(tb_image_widget_desc){0});
    const tb_widget box = box_in(root, 10.0f, 10.0f, 1, 0);
    TB_TEST_REQUIRE(tb_grid(bar, NULL));

    TB_TEST_EXPECT(tb_animation_running(
        tb_widget_animate(bar, &(tb_animation_desc){.property = "value",
                                                    .to = tb_gui_float(80.0f),
                                                    .duration = 1.0,
                                                    .ease = TB_GUI_EASE_LINEAR})));
    TB_TEST_EXPECT(tb_animation_running(tb_widget_animate(
        picture, &(tb_animation_desc){.property = "tint",
                                      .from = tb_gui_color((tb_vec4){1.0f, 1.0f, 1.0f, 1.0f}),
                                      .has_from = true,
                                      .to = tb_gui_color((tb_vec4){0.0f, 0.5f, 1.0f, 0.0f}),
                                      .duration = 1.0,
                                      .ease = TB_GUI_EASE_LINEAR})));
    /* A property that changes a size lays its widget out as it goes. */
    TB_TEST_EXPECT(tb_animation_running(
        tb_widget_animate(box, &(tb_animation_desc){.property = "size",
                                                    .to = tb_gui_vec2((tb_vec2){50.0f, 30.0f}),
                                                    .duration = 1.0,
                                                    .ease = TB_GUI_EASE_LINEAR})));
    run_for(&fixture, 0.5, 0.05);
    TB_TEST_EXPECT_FLOAT_NEAR(number_of(bar, "value"), 40.0f, 1e-2);
    TB_TEST_REQUIRE(tb_widget_get(picture, "tint", &value));
    TB_TEST_EXPECT_FLOAT_NEAR(value.color.x, 0.5f, 1e-3);
    TB_TEST_EXPECT_FLOAT_NEAR(value.color.y, 0.75f, 1e-3);
    TB_TEST_EXPECT_FLOAT_NEAR(value.color.w, 0.5f, 1e-3);
    gui_update(&fixture);
    TB_TEST_EXPECT_FLOAT_NEAR(tb_widget_rect(box).width, 32.0f, 1.0);

    TB_TEST_EXPECT(!tb_animation_running(tb_widget_animate(
        box, &(tb_animation_desc){.property = "no_such", .to = tb_gui_float(1.0f)})));
    TB_TEST_EXPECT(!tb_animation_running(tb_widget_animate(
        box, &(tb_animation_desc){.property = "visible", .to = tb_gui_bool(false)})));
    TB_TEST_EXPECT(!tb_animation_running(tb_widget_animate(
        box, &(tb_animation_desc){.property = "opacity", .to = tb_gui_vec2((tb_vec2){0})})));
    TB_TEST_EXPECT(
        !tb_animation_running(tb_widget_animate(box, &(tb_animation_desc){.property = "opacity",
                                                                          .to = tb_gui_float(0.0f),
                                                                          .from = tb_gui_bool(true),
                                                                          .has_from = true})));
    TB_TEST_EXPECT(!tb_animation_running(tb_widget_animate(
        box,
        &(tb_animation_desc){.property = "opacity", .to = tb_gui_float(0.0f), .duration = -1.0})));
    TB_TEST_EXPECT(!tb_animation_running(tb_widget_animate(
        TB_WIDGET_NONE, &(tb_animation_desc){.property = "opacity", .to = tb_gui_float(0.0f)})));
    TB_TEST_EXPECT_UINT(tb_gui_animation_count(fixture.gui), ==, 3);
    gui_fixture_close(&fixture);
}

/* A second animation of a property takes over from the first where the
 * property is, and the first hears that it did not finish. */
TB_TEST(gui_animate, an_animation_of_a_property_replaces_the_one_before)
{
    gui_fixture fixture = {0};
    ended first = {0};
    ended second = {0};

    gui_fixture_open(&fixture, 1.0f);
    const tb_widget box = box_in(tb_gui_root(fixture.gui), 40.0f, 20.0f, 0, 0);
    const tb_animation out = tb_widget_animate(box, &(tb_animation_desc){.property = "opacity",
                                                                         .to = tb_gui_float(0.0f),
                                                                         .duration = 1.0,
                                                                         .ease = TB_GUI_EASE_LINEAR,
                                                                         .done = on_done,
                                                                         .user = &first});
    /* Another property's goes on beside it. */
    const tb_animation grow = tb_widget_animate(
        box, &(tb_animation_desc){.property = "scale", .to = tb_gui_float(2.0f), .duration = 1.0});
    run_for(&fixture, 0.5, 0.05);
    const tb_animation in = tb_widget_animate(box, &(tb_animation_desc){.property = "opacity",
                                                                        .to = tb_gui_float(1.0f),
                                                                        .duration = 1.0,
                                                                        .ease = TB_GUI_EASE_LINEAR,
                                                                        .done = on_done,
                                                                        .user = &second});
    TB_TEST_EXPECT(!tb_animation_running(out));
    TB_TEST_EXPECT(tb_animation_running(in));
    TB_TEST_EXPECT(tb_animation_running(grow));
    TB_TEST_EXPECT_INT(first.stopped, ==, 1);
    TB_TEST_EXPECT_INT(first.finished, ==, 0);
    TB_TEST_EXPECT_UINT(tb_gui_animation_count(fixture.gui), ==, 2);
    run_for(&fixture, 0.5, 0.05);
    TB_TEST_EXPECT_FLOAT_NEAR(tb_widget_opacity(box), 0.75f, 1e-3);
    run_for(&fixture, 0.6, 0.05);
    TB_TEST_EXPECT_FLOAT(tb_widget_opacity(box), ==, 1.0f);
    TB_TEST_EXPECT_INT(second.finished, ==, 1);
    gui_fixture_close(&fixture);
}

/* Animations run one after another, each waiting for the one it names; one
 * that names an animation that has ended starts at once. */
TB_TEST(gui_animate, animations_run_in_sequence)
{
    gui_fixture fixture = {0};

    gui_fixture_open(&fixture, 1.0f);
    const tb_widget box = box_in(tb_gui_root(fixture.gui), 40.0f, 20.0f, 0, 0);
    const tb_widget other = box_in(tb_gui_root(fixture.gui), 40.0f, 20.0f, 1, 0);
    const tb_animation slide =
        tb_widget_animate(box, &(tb_animation_desc){.property = "shift",
                                                    .to = tb_gui_vec2((tb_vec2){100.0f, 0.0f}),
                                                    .duration = 0.5,
                                                    .ease = TB_GUI_EASE_LINEAR});
    const tb_animation fade =
        tb_widget_animate(box, &(tb_animation_desc){.property = "opacity",
                                                    .to = tb_gui_float(0.0f),
                                                    .duration = 0.5,
                                                    .delay = 0.25,
                                                    .ease = TB_GUI_EASE_LINEAR,
                                                    .after = slide});
    const tb_animation last =
        tb_widget_animate(other, &(tb_animation_desc){.property = "scale",
                                                      .to = tb_gui_float(2.0f),
                                                      .duration = 0.5,
                                                      .ease = TB_GUI_EASE_LINEAR,
                                                      .after = fade});
    run_for(&fixture, 0.5, 0.05);
    gui_update(&fixture);
    TB_TEST_EXPECT(!tb_animation_running(slide));
    TB_TEST_EXPECT_FLOAT(tb_widget_shift(box).x, ==, 100.0f);
    TB_TEST_EXPECT_FLOAT(tb_widget_opacity(box), ==, 1.0f);
    /* The fade waits its own delay after the slide. */
    run_for(&fixture, 0.25, 0.05);
    TB_TEST_EXPECT_FLOAT_NEAR(tb_widget_opacity(box), 1.0f, 0.05);
    run_for(&fixture, 0.25, 0.05);
    TB_TEST_EXPECT_FLOAT_NEAR(tb_widget_opacity(box), 0.5f, 0.07);
    TB_TEST_EXPECT_FLOAT(tb_widget_scale(other), ==, 1.0f);
    run_for(&fixture, 1.0, 0.05);
    TB_TEST_EXPECT_FLOAT(tb_widget_opacity(box), ==, 0.0f);
    TB_TEST_EXPECT_FLOAT(tb_widget_scale(other), ==, 2.0f);
    TB_TEST_EXPECT(!tb_animation_running(last));

    /* After one that has ended: now. */
    (void)tb_widget_animate(other, &(tb_animation_desc){.property = "scale",
                                                        .to = tb_gui_float(1.0f),
                                                        .duration = 0.5,
                                                        .ease = TB_GUI_EASE_LINEAR,
                                                        .after = slide});
    run_for(&fixture, 0.25, 0.05);
    TB_TEST_EXPECT_FLOAT_NEAR(tb_widget_scale(other), 1.5f, 1e-3);
    gui_fixture_close(&fixture);
}

/* An animation runs again as often as it is told, there and back when it
 * is a yoyo, and for ever when its repeat is -1, until it is stopped. */
TB_TEST(gui_animate, an_animation_repeats_there_and_back)
{
    gui_fixture fixture = {0};
    ended record = {0};

    gui_fixture_open(&fixture, 1.0f);
    const tb_widget box = box_in(tb_gui_root(fixture.gui), 40.0f, 20.0f, 0, 0);
    const tb_widget pulse = box_in(tb_gui_root(fixture.gui), 40.0f, 20.0f, 1, 0);
    (void)tb_widget_animate(box, &(tb_animation_desc){.property = "opacity",
                                                      .to = tb_gui_float(0.0f),
                                                      .duration = 1.0,
                                                      .ease = TB_GUI_EASE_LINEAR,
                                                      .repeat = 2,
                                                      .yoyo = true,
                                                      .done = on_done,
                                                      .user = &record});
    const tb_animation forever =
        tb_widget_animate(pulse, &(tb_animation_desc){.property = "scale",
                                                      .to = tb_gui_float(2.0f),
                                                      .duration = 1.0,
                                                      .ease = TB_GUI_EASE_LINEAR,
                                                      .repeat = -1});
    run_for(&fixture, 0.75, 0.05);
    TB_TEST_EXPECT_FLOAT_NEAR(tb_widget_opacity(box), 0.25f, 1e-3);
    /* The second run goes back. */
    run_for(&fixture, 0.5, 0.05);
    TB_TEST_EXPECT_FLOAT_NEAR(tb_widget_opacity(box), 0.25f, 1e-3);
    run_for(&fixture, 0.5, 0.05);
    TB_TEST_EXPECT_FLOAT_NEAR(tb_widget_opacity(box), 0.75f, 1e-3);
    /* The third goes out again, and is the last. */
    run_for(&fixture, 0.75, 0.05);
    TB_TEST_EXPECT_FLOAT_NEAR(tb_widget_opacity(box), 0.5f, 1e-3);
    TB_TEST_EXPECT_INT(record.finished, ==, 0);
    run_for(&fixture, 0.6, 0.05);
    TB_TEST_EXPECT_FLOAT(tb_widget_opacity(box), ==, 0.0f);
    TB_TEST_EXPECT_INT(record.finished, ==, 1);

    /* The one that never ends starts each run over, 3.1 seconds in. */
    TB_TEST_EXPECT(tb_animation_running(forever));
    TB_TEST_EXPECT_FLOAT_NEAR(tb_widget_scale(pulse), 1.1f, 1e-2);
    /* A frame of many runs is as far into the last of them. */
    tb_gui_update(fixture.gui, 10.4);
    TB_TEST_EXPECT_FLOAT_NEAR(tb_widget_scale(pulse), 1.5f, 1e-2);
    TB_TEST_EXPECT(tb_animation_stop(forever, false));
    TB_TEST_EXPECT_UINT(tb_gui_animation_count(fixture.gui), ==, 0);
    gui_fixture_close(&fixture);
}

/* Stopped, an animation leaves its property where it is, or sets it to its
 * end, as it is told; a widget's are stopped together. */
TB_TEST(gui_animate, animations_are_stopped_where_they_are_or_at_their_ends)
{
    gui_fixture fixture = {0};
    ended record = {0};

    gui_fixture_open(&fixture, 1.0f);
    const tb_widget box = box_in(tb_gui_root(fixture.gui), 40.0f, 20.0f, 0, 0);
    tb_animation fade = tb_widget_animate(box, &(tb_animation_desc){.property = "opacity",
                                                                    .to = tb_gui_float(0.0f),
                                                                    .duration = 1.0,
                                                                    .ease = TB_GUI_EASE_LINEAR,
                                                                    .done = on_done,
                                                                    .user = &record});
    run_for(&fixture, 0.5, 0.05);
    TB_TEST_EXPECT(tb_animation_stop(fade, false));
    TB_TEST_EXPECT_FLOAT_NEAR(tb_widget_opacity(box), 0.5f, 1e-3);
    TB_TEST_EXPECT_INT(record.stopped, ==, 1);
    run_for(&fixture, 1.0, 0.05);
    TB_TEST_EXPECT_FLOAT_NEAR(tb_widget_opacity(box), 0.5f, 1e-3);

    fade = tb_widget_animate(box, &(tb_animation_desc){.property = "opacity",
                                                       .to = tb_gui_float(0.0f),
                                                       .duration = 1.0,
                                                       .delay = 5.0,
                                                       .done = on_done,
                                                       .user = &record});
    TB_TEST_EXPECT(tb_animation_stop(fade, true));
    TB_TEST_EXPECT_FLOAT(tb_widget_opacity(box), ==, 0.0f);
    TB_TEST_EXPECT_INT(record.finished, ==, 1);

    (void)tb_widget_fade(box, 1.0f, 1.0);
    (void)tb_widget_slide_in(box, (tb_vec2){50.0f, 0.0f}, 1.0);
    (void)tb_widget_animate(
        box, &(tb_animation_desc){.property = "scale", .to = tb_gui_float(2.0f), .duration = 1.0});
    TB_TEST_EXPECT_UINT(tb_widget_stop_animations(box, true), ==, 3);
    TB_TEST_EXPECT_FLOAT(tb_widget_opacity(box), ==, 1.0f);
    TB_TEST_EXPECT_FLOAT(tb_widget_shift(box).x, ==, 0.0f);
    TB_TEST_EXPECT_FLOAT(tb_widget_scale(box), ==, 2.0f);
    TB_TEST_EXPECT_UINT(tb_widget_stop_animations(box, true), ==, 0);
    TB_TEST_EXPECT_UINT(tb_widget_stop_animations(TB_WIDGET_NONE, true), ==, 0);
    gui_fixture_close(&fixture);
}

/* A widget destroyed takes its animations with it, unheard; and a callback
 * may destroy its widget, or start the next animation. */
TB_TEST(gui_animate, a_widget_destroyed_takes_its_animations_with_it)
{
    gui_fixture fixture = {0};
    ended record = {0};
    ended destroys = {.destroy = true};

    gui_fixture_open(&fixture, 1.0f);
    const tb_widget box = box_in(tb_gui_root(fixture.gui), 40.0f, 20.0f, 0, 0);
    const tb_widget other = box_in(tb_gui_root(fixture.gui), 40.0f, 20.0f, 1, 0);
    (void)tb_widget_animate(box, &(tb_animation_desc){.property = "opacity",
                                                      .to = tb_gui_float(0.0f),
                                                      .duration = 1.0,
                                                      .done = on_done,
                                                      .user = &record});
    (void)tb_widget_animate(other, &(tb_animation_desc){.property = "opacity",
                                                        .to = tb_gui_float(0.0f),
                                                        .duration = 0.2,
                                                        .done = on_done,
                                                        .user = &destroys});
    /* A second of the widget's that its callback destroys. */
    (void)tb_widget_animate(
        other,
        &(tb_animation_desc){.property = "scale", .to = tb_gui_float(2.0f), .duration = 5.0});
    run_for(&fixture, 0.1, 0.05);
    tb_widget_destroy(box);
    run_for(&fixture, 0.5, 0.05);
    TB_TEST_EXPECT_INT(record.finished + record.stopped, ==, 0);
    TB_TEST_EXPECT_INT(destroys.finished, ==, 1);
    TB_TEST_EXPECT(!tb_widget_alive(other));
    TB_TEST_EXPECT_UINT(tb_gui_animation_count(fixture.gui), ==, 0);
    /* Nothing is counted as drawn otherwise any more. */
    const tb_widget fresh = box_in(tb_gui_root(fixture.gui), 40.0f, 20.0f, 0, 0);
    gui_update(&fixture);
    expect_rect(command_at(&fixture, 0).rect, 0.0f, 0.0f, 40.0f, 20.0f);
    (void)fresh;
    gui_fixture_close(&fixture);
}

/* Many animations at once, more than the GUI first has room for, each end
 * at their ends; and animations that run allocate nothing as they go. */
TB_TEST(gui_animate, many_animations_run_at_once_and_allocate_nothing_as_they_go)
{
    gui_fixture fixture = {0};
    tb_widget boxes[40] = {0};

    gui_fixture_open(&fixture, 1.0f);
    for (int32_t index = 0; index < 40; index++)
    {
        boxes[index] = box_in(tb_gui_root(fixture.gui), 10.0f, 10.0f, index / 10, index % 10);
        (void)tb_widget_animate(boxes[index],
                                &(tb_animation_desc){.property = "opacity",
                                                     .to = tb_gui_float(0.0f),
                                                     .duration = 1.0 + 0.01 * (double)index});
        (void)tb_widget_animate(boxes[index],
                                &(tb_animation_desc){.property = "shift",
                                                     .to = tb_gui_vec2((tb_vec2){5.0f, 5.0f}),
                                                     .duration = 1.0});
    }
    TB_TEST_EXPECT_UINT(tb_gui_animation_count(fixture.gui), ==, 80);
    run_for(&fixture, 0.2, 0.05);
    const size_t made = tb_memory_allocations_made();
    run_for(&fixture, 0.6, 0.05);
    TB_TEST_EXPECT_UINT(tb_memory_allocations_made() - made, ==, 0);
    run_for(&fixture, 1.0, 0.05);
    TB_TEST_EXPECT_UINT(tb_gui_animation_count(fixture.gui), ==, 0);
    for (int32_t index = 0; index < 40; index++)
    {
        TB_TEST_EXPECT_FLOAT(tb_widget_opacity(boxes[index]), ==, 0.0f);
        TB_TEST_EXPECT_FLOAT(tb_widget_shift(boxes[index]).x, ==, 5.0f);
    }
    gui_fixture_close(&fixture);
}

/* Every curve starts at 0 and ends at 1; the plain ones never go back; the
 * pop and the spring pass their end on the way; and a curve that is not
 * known is a straight line. */
TB_TEST(gui_animate, every_ease_starts_at_nothing_and_ends_at_all)
{
    for (int32_t ease = 0; ease < (int32_t)TB_GUI_EASE_COUNT; ease++)
    {
        float before = 0.0f;
        float most = 0.0f;
        bool went_back = false;

        TB_TEST_CONTEXT("ease %d", ease);
        TB_TEST_EXPECT_FLOAT(tb_gui_ease_at((tb_gui_ease)ease, 0.0f), ==, 0.0f);
        TB_TEST_EXPECT_FLOAT(tb_gui_ease_at((tb_gui_ease)ease, 1.0f), ==, 1.0f);
        TB_TEST_EXPECT_FLOAT(tb_gui_ease_at((tb_gui_ease)ease, -3.0f), ==, 0.0f);
        TB_TEST_EXPECT_FLOAT(tb_gui_ease_at((tb_gui_ease)ease, 9.0f), ==, 1.0f);
        for (int32_t step = 1; step <= 100; step++)
        {
            const float at = tb_gui_ease_at((tb_gui_ease)ease, (float)step / 100.0f);
            went_back = went_back || at < before - 1e-5f;
            most = fmaxf(most, at);
            before = at;
        }
        const bool plain = ease == (int32_t)TB_GUI_EASE_OUT ||
                           ease == (int32_t)TB_GUI_EASE_LINEAR || ease == (int32_t)TB_GUI_EASE_IN ||
                           ease == (int32_t)TB_GUI_EASE_IN_OUT;
        if (plain)
        {
            TB_TEST_EXPECT(!went_back);
            TB_TEST_EXPECT_FLOAT(most, <=, 1.0f);
        }
        if (ease == (int32_t)TB_GUI_EASE_OUT_BACK || ease == (int32_t)TB_GUI_EASE_OUT_ELASTIC)
        {
            TB_TEST_EXPECT_FLOAT(most, >, 1.0f);
        }
    }
    /* An interface answers fast and settles; what leaves starts slowly. */
    TB_TEST_EXPECT_FLOAT(tb_gui_ease_at(TB_GUI_EASE_OUT, 0.5f), >, 0.5f);
    TB_TEST_EXPECT_FLOAT(tb_gui_ease_at(TB_GUI_EASE_IN, 0.5f), <, 0.5f);
    TB_TEST_EXPECT_FLOAT_NEAR(tb_gui_ease_at(TB_GUI_EASE_IN_OUT, 0.5f), 0.5f, 1e-5);
    TB_TEST_EXPECT_FLOAT(tb_gui_ease_at(TB_GUI_EASE_LINEAR, 0.3f), ==, 0.3f);
    TB_TEST_EXPECT_FLOAT(tb_gui_ease_at(TB_GUI_EASE_COUNT, 0.3f), ==, 0.3f);
    TB_TEST_EXPECT_FLOAT(tb_gui_ease_at(TB_GUI_EASE_OUT_BOUNCE, 0.99f), <=, 1.0f);
}

/* ---------------------------------------------------------------------------
 * Screens that give way.
 * ------------------------------------------------------------------------- */

static tb_widget screen_in(tb_widget root, bool visible)
{
    const tb_widget screen = tb_frame(root, &(tb_frame_desc){0});
    const tb_widget button = tb_button(screen, &(tb_button_desc){.text = "Play"});

    TB_TEST_REQUIRE(tb_grid(screen, &(tb_grid_options){.sticky = TB_STICKY_NSEW}));
    TB_TEST_REQUIRE(tb_grid(button, NULL));
    tb_widget_set_visible(screen, visible);
    return screen;
}

/* One screen goes as another comes, in each way: the one that comes is
 * shown at once and ends as laid out; the one that goes is hidden when it
 * has gone, as it was before; and the focus goes with them. */
TB_TEST(gui_animate, one_screen_gives_way_to_another)
{
    for (int32_t how = 0; how < (int32_t)TB_GUI_TRANSITION_COUNT; how++)
    {
        gui_fixture fixture = {0};
        tb_gui_stats stats = {0};

        TB_TEST_CONTEXT("transition %d", how);
        gui_fixture_open(&fixture, 1.0f);
        const tb_widget root = tb_gui_root(fixture.gui);
        TB_TEST_REQUIRE(tb_grid_row_configure(root, 0, &(tb_grid_track){.weight = 1.0f}));
        TB_TEST_REQUIRE(tb_grid_column_configure(root, 0, &(tb_grid_track){.weight = 1.0f}));
        const tb_widget menu = screen_in(root, true);
        const tb_widget options = screen_in(root, false);
        gui_update(&fixture);
        TB_TEST_REQUIRE(tb_widget_focus(tb_widget_first_child(menu)));

        const tb_animation last =
            tb_gui_transition_between(menu, options, (tb_gui_transition)how, 0.4);
        TB_TEST_EXPECT(tb_animation_running(last));
        TB_TEST_EXPECT(tb_widget_visible(options));
        TB_TEST_EXPECT(tb_widget_visible(menu));
        run_for(&fixture, 0.2, 0.05);
        /* On the way, at least one of them is not as laid out. */
        const bool moving = tb_widget_opacity(menu) < 1.0f || tb_widget_opacity(options) < 1.0f ||
                            tb_widget_shift(menu).x != 0.0f || tb_widget_shift(menu).y != 0.0f;
        TB_TEST_EXPECT(moving);
        run_for(&fixture, 0.3, 0.05);
        TB_TEST_EXPECT(!tb_animation_running(last));
        TB_TEST_EXPECT(!tb_widget_visible(menu));
        TB_TEST_EXPECT(tb_widget_visible(options));
        TB_TEST_EXPECT_FLOAT(tb_widget_opacity(options), ==, 1.0f);
        TB_TEST_EXPECT_FLOAT(tb_widget_scale(options), ==, 1.0f);
        TB_TEST_EXPECT_FLOAT(tb_widget_shift(options).x, ==, 0.0f);
        TB_TEST_EXPECT_FLOAT(tb_widget_shift(options).y, ==, 0.0f);
        /* The one that went is as it was, for the next time. */
        TB_TEST_EXPECT_FLOAT(tb_widget_opacity(menu), ==, 1.0f);
        TB_TEST_EXPECT_FLOAT(tb_widget_shift(menu).x, ==, 0.0f);
        TB_TEST_EXPECT_UINT(tb_gui_animation_count(fixture.gui), ==, 0);
        tb_gui_stats_of(fixture.gui, &stats);
        TB_TEST_EXPECT(tb_widget_equal(stats.focus, tb_widget_first_child(options)));
        gui_fixture_close(&fixture);
    }
}

/* A screen comes in alone, or goes out alone; and nothing to nothing is
 * nothing. */
TB_TEST(gui_animate, a_screen_comes_or_goes_alone)
{
    gui_fixture fixture = {0};

    gui_fixture_open(&fixture, 1.0f);
    const tb_widget root = tb_gui_root(fixture.gui);
    const tb_widget screen = screen_in(root, false);
    gui_update(&fixture);
    TB_TEST_EXPECT(tb_animation_running(
        tb_gui_transition_between(TB_WIDGET_NONE, screen, TB_GUI_TRANSITION_ZOOM, 0.0)));
    TB_TEST_EXPECT(tb_widget_visible(screen));
    TB_TEST_EXPECT_FLOAT(tb_widget_opacity(screen), ==, 0.0f);
    run_for(&fixture, 0.3, 0.05);
    TB_TEST_EXPECT_FLOAT(tb_widget_opacity(screen), ==, 1.0f);
    TB_TEST_EXPECT_FLOAT(tb_widget_scale(screen), ==, 1.0f);

    TB_TEST_EXPECT(tb_animation_running(
        tb_gui_transition_between(screen, TB_WIDGET_NONE, TB_GUI_TRANSITION_UP, 0.2)));
    run_for(&fixture, 0.3, 0.05);
    TB_TEST_EXPECT(!tb_widget_visible(screen));
    /* To itself, a screen only goes; and nothing to nothing is nothing. */
    TB_TEST_EXPECT(!tb_animation_running(
        tb_gui_transition_between(TB_WIDGET_NONE, TB_WIDGET_NONE, TB_GUI_TRANSITION_FADE, 0.2)));
    /* A transition stopped on its way leaves the screen shown. */
    tb_widget_set_visible(screen, true);
    const tb_animation going =
        tb_gui_transition_between(screen, TB_WIDGET_NONE, TB_GUI_TRANSITION_FADE, 0.2);
    run_for(&fixture, 0.1, 0.05);
    TB_TEST_EXPECT(tb_animation_stop(going, false));
    TB_TEST_EXPECT(tb_widget_visible(screen));
    gui_fixture_close(&fixture);
}

/* What an animation could not move is refused at once: a fade to an opacity
 * that is not a number, a slide from a place that is not finite, and a
 * transition of a time that is none change nothing and return no animation,
 * where they used to start one that never moved, or show a screen at no
 * opacity (#721). */
TB_TEST(gui_animate, what_cannot_be_animated_changes_nothing)
{
    gui_fixture fixture = {0};

    gui_fixture_open(&fixture, 1.0f);
    const tb_widget root = tb_gui_root(fixture.gui);
    const tb_widget screen = screen_in(root, false);
    const tb_widget other = screen_in(root, true);
    gui_update(&fixture);
    TB_TEST_EXPECT(!tb_animation_running(tb_widget_fade(other, NAN, 0.2)));
    TB_TEST_EXPECT(
        !tb_animation_running(tb_widget_slide_in(other, (tb_vec2){INFINITY, 0.0f}, 0.2)));
    TB_TEST_EXPECT(!tb_animation_running(tb_widget_slide_in(other, (tb_vec2){0.0f, NAN}, 0.2)));
    TB_TEST_EXPECT_UINT(tb_gui_animation_count(fixture.gui), ==, 0);
    for (int how = 0; how < (int)TB_GUI_TRANSITION_COUNT; how++)
    {
        TB_TEST_CONTEXT("transition %d", how);
        TB_TEST_EXPECT(!tb_animation_running(
            tb_gui_transition_between(other, screen, (tb_gui_transition)how, -1.0)));
        TB_TEST_EXPECT(!tb_animation_running(
            tb_gui_transition_between(other, screen, (tb_gui_transition)how, (double)NAN)));
        TB_TEST_EXPECT(!tb_widget_visible(screen));
        TB_TEST_EXPECT(tb_widget_visible(other));
        TB_TEST_EXPECT_FLOAT(tb_widget_opacity(screen), ==, 1.0f);
        TB_TEST_EXPECT_UINT(tb_gui_animation_count(fixture.gui), ==, 0);
    }
    gui_fixture_close(&fixture);
}

/* ---------------------------------------------------------------------------
 * Styles that ease.
 * ------------------------------------------------------------------------- */

static const tb_vec4 at_rest = {0.0f, 0.0f, 1.0f, 1.0f};
static const tb_vec4 under_mouse = {1.0f, 0.0f, 0.0f, 1.0f};

static tb_theme *easing_theme(float seconds)
{
    tb_theme *const theme = tb_theme_create();

    TB_TEST_REQUIRE(tb_theme_set_color(theme, "Button", "background", 0, at_rest));
    TB_TEST_REQUIRE(
        tb_theme_set_color(theme, "Button", "background", TB_WIDGET_HOVERED, under_mouse));
    if (seconds > 0.0f)
    {
        TB_TEST_REQUIRE(tb_theme_set_number(theme, "Button", "transition", 0, seconds));
    }
    return theme;
}

/* The red of the first rectangle a frame draws: a button's ground. */
static float ground_red(const gui_fixture *fixture)
{
    size_t count = 0;
    const tb_ui_command *const commands = tb_gui_commands(fixture->gui, &count);

    for (size_t index = 0; index < count; index++)
    {
        if (commands[index].type == TB_UI_COMMAND_RECT)
        {
            return commands[index].color.x;
        }
    }
    TB_TEST_REQUIRE(false);
    return 0.0f;
}

/* A style with a transition eases its colors to those of the widget's next
 * state, and back from where it got to when the change is undone on the
 * way; asked for outside drawing, the style is the state's own. */
TB_TEST(gui_animate, a_styles_colors_ease_to_those_of_the_next_state)
{
    gui_fixture fixture = {0};
    tb_theme *const theme = easing_theme(1.0f);

    gui_fixture_open(&fixture, 1.0f);
    tb_gui_set_style_theme(fixture.gui, theme);
    const tb_widget button = tb_button(tb_gui_root(fixture.gui), &(tb_button_desc){.text = "Go"});
    TB_TEST_REQUIRE(tb_grid(button, NULL));
    gui_update(&fixture);
    TB_TEST_EXPECT_FLOAT(ground_red(&fixture), ==, 0.0f);
    TB_TEST_EXPECT_FLOAT(tb_style_of(button)->transition, ==, 1.0f);

    gui_move(&fixture, 5.0f, 5.0f);
    /* What it is in this state is known at once; what is drawn eases. */
    TB_TEST_EXPECT_FLOAT(tb_style_of(button)->background.x, ==, 1.0f);
    run_for(&fixture, 0.5, 0.05);
    TB_TEST_EXPECT_FLOAT_NEAR(ground_red(&fixture), 0.5f, 0.07);
    /* The mouse leaves half way: it goes back from there, in half the
     * time. */
    gui_move(&fixture, 500.0f, 500.0f);
    TB_TEST_EXPECT_FLOAT_NEAR(ground_red(&fixture), 0.5f, 0.1);
    run_for(&fixture, 0.25, 0.05);
    TB_TEST_EXPECT_FLOAT_NEAR(ground_red(&fixture), 0.25f, 0.1);
    run_for(&fixture, 0.35, 0.05);
    TB_TEST_EXPECT_FLOAT(ground_red(&fixture), ==, 0.0f);
    /* And all the way, in its whole time. */
    gui_move(&fixture, 5.0f, 5.0f);
    run_for(&fixture, 1.1, 0.05);
    TB_TEST_EXPECT_FLOAT(ground_red(&fixture), ==, 1.0f);
    gui_fixture_close(&fixture);
    tb_theme_destroy(theme);
}

/* A style without a transition is the state's at once, as it always was. */
TB_TEST(gui_animate, a_style_without_a_transition_changes_at_once)
{
    gui_fixture fixture = {0};
    tb_theme *const theme = easing_theme(0.0f);

    gui_fixture_open(&fixture, 1.0f);
    tb_gui_set_style_theme(fixture.gui, theme);
    const tb_widget button = tb_button(tb_gui_root(fixture.gui), &(tb_button_desc){.text = "Go"});
    TB_TEST_REQUIRE(tb_grid(button, NULL));
    gui_update(&fixture);
    gui_move(&fixture, 5.0f, 5.0f);
    TB_TEST_EXPECT_FLOAT(ground_red(&fixture), ==, 1.0f);
    gui_move(&fixture, 500.0f, 500.0f);
    TB_TEST_EXPECT_FLOAT(ground_red(&fixture), ==, 0.0f);
    TB_TEST_EXPECT(tb_style_shown(TB_WIDGET_NONE, 0) == NULL);
    gui_fixture_close(&fixture);
    tb_theme_destroy(theme);
}

/* The engine's own looks ease their controls; the classic look does not. */
TB_TEST(gui_animate, the_engines_looks_ease_and_the_classic_look_does_not)
{
    gui_fixture fixture = {0};

    gui_fixture_open(&fixture, 1.0f);
    const tb_widget button = tb_button(tb_gui_root(fixture.gui), &(tb_button_desc){.text = "Go"});
    TB_TEST_REQUIRE(tb_grid(button, NULL));
    TB_TEST_REQUIRE(tb_gui_set_look(fixture.gui, "badger", TB_GUI_APPEARANCE_DARK));
    gui_update(&fixture);
    TB_TEST_EXPECT_FLOAT(tb_style_of(button)->transition, >, 0.0f);
    TB_TEST_REQUIRE(tb_gui_set_look(fixture.gui, "solarized", TB_GUI_APPEARANCE_LIGHT));
    gui_update(&fixture);
    TB_TEST_EXPECT_FLOAT(tb_style_of(button)->transition, >, 0.0f);
    TB_TEST_REQUIRE(tb_gui_set_look(fixture.gui, "classic", TB_GUI_APPEARANCE_DARK));
    gui_update(&fixture);
    TB_TEST_EXPECT_FLOAT(tb_style_of(button)->transition, ==, 0.0f);
    gui_fixture_close(&fixture);
}
