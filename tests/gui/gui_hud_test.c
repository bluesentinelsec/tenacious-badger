/* What a game's interface needs beyond a tool's: arcs, and the radial
 * indicator drawn with them; toasts that come and go by themselves;
 * something picked up and put down without a mouse, with a picture of it;
 * a tooltip that is a card of widgets, filled for the widget it is shown
 * for; and animations of one property run one after another. */
#include "badger/test.h"
#include "gui_fixture.h"

#include "badger/memory.h"
#include "badger/str.h"

#include <math.h>
#include <string.h>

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

/* The lines drawn in a color, and where the first and the last of them are. */
typedef struct lines
{
    size_t count;
    tb_vec2 first;
    tb_vec2 last;
} lines;

static lines lines_of(const gui_fixture *fixture, tb_vec4 color)
{
    size_t count = 0;
    lines found = {0};
    const tb_ui_command *const commands = tb_gui_commands(fixture->gui, &count);

    for (size_t index = 0; index < count; index++)
    {
        const tb_ui_command *const command = &commands[index];
        if (command->type != TB_UI_COMMAND_LINE || fabsf(command->color.x - color.x) > 1e-4f ||
            fabsf(command->color.y - color.y) > 1e-4f)
        {
            continue;
        }
        if (found.count == 0)
        {
            found.first = command->from;
        }
        found.last = command->to;
        found.count++;
    }
    return found;
}

/* ---------------------------------------------------------------------------
 * Arcs.
 * ------------------------------------------------------------------------- */

static const tb_vec4 red = {1.0f, 0.0f, 0.0f, 1.0f};
static const tb_vec4 green = {0.0f, 1.0f, 0.0f, 1.0f};

/* A quarter turn from the top, and an arc that cannot be seen. */
static void draw_arcs(tb_widget widget, tb_gui_paint *paint, void *user)
{
    const tb_canvas_rect rect = tb_widget_rect(widget);
    const tb_vec2 center = {rect.x + 100.0f, rect.y + 100.0f};

    (void)user;
    tb_gui_paint_arc(paint, center, 50.0f, 0.0f, 0.25f, 4.0f, red);
    tb_gui_paint_arc(paint, (tb_vec2){rect.x - 500.0f, rect.y}, 20.0f, 0.0f, 1.0f, 4.0f, green);
    tb_gui_paint_arc(paint, center, 50.0f, 0.5f, 0.5f, 4.0f, green);
    tb_gui_paint_arc(paint, center, 0.0f, 0.0f, 1.0f, 4.0f, green);
}

/* An arc turns clockwise from the top, as a clock's hand does, so that a
 * cooldown reads as time: a quarter turn runs from twelve o'clock to three.
 * One that cannot be seen, or has no sweep or no radius, draws nothing. */
TB_TEST(gui_hud, an_arc_turns_clockwise_from_the_top)
{
    gui_fixture fixture = {0};

    gui_fixture_open(&fixture, 1.0f);
    const tb_widget canvas = tb_canvas_widget(
        tb_gui_root(fixture.gui),
        &(tb_canvas_widget_desc){.width = 200.0f, .height = 200.0f, .draw = draw_arcs});
    TB_TEST_REQUIRE(tb_grid(canvas, &(tb_grid_options){.sticky = TB_STICKY_N | TB_STICKY_W}));
    gui_update(&fixture);

    const tb_canvas_rect rect = tb_widget_rect(canvas);
    const lines drawn = lines_of(&fixture, red);
    TB_TEST_EXPECT_UINT(drawn.count, >=, 6);
    TB_TEST_EXPECT_FLOAT_NEAR(drawn.first.x, rect.x + 100.0f, 1e-3);
    TB_TEST_EXPECT_FLOAT_NEAR(drawn.first.y, rect.y + 50.0f, 1e-3);
    TB_TEST_EXPECT_FLOAT_NEAR(drawn.last.x, rect.x + 150.0f, 1e-3);
    TB_TEST_EXPECT_FLOAT_NEAR(drawn.last.y, rect.y + 100.0f, 1e-3);
    TB_TEST_EXPECT_UINT(lines_of(&fixture, green).count, ==, 0);
    gui_fixture_close(&fixture);
}

/* ---------------------------------------------------------------------------
 * Radial indicators.
 * ------------------------------------------------------------------------- */

/* A radial indicator is a ring: its trough all the way round, and its fill
 * as far as its value is to its maximum. Empty, it draws its trough alone;
 * a value past its maximum fills it and no more. */
TB_TEST(gui_hud, a_radial_indicator_fills_as_far_as_its_value)
{
    gui_fixture fixture = {0};

    gui_fixture_open(&fixture, 1.0f);
    const tb_widget radial = tb_radial(
        tb_gui_root(fixture.gui), &(tb_radial_desc){.maximum = 8.0f, .value = 0.0f, .size = 80.0f});
    TB_TEST_REQUIRE(tb_grid(radial, NULL));
    gui_update(&fixture);
    TB_TEST_EXPECT_FLOAT_NEAR(tb_widget_rect(radial).width, 80.0f, 1e-3);
    TB_TEST_EXPECT_FLOAT_NEAR(tb_widget_rect(radial).height, 80.0f, 1e-3);
    const size_t trough = count_of(&fixture, TB_UI_COMMAND_LINE);
    TB_TEST_EXPECT_UINT(trough, >, 0);

    const tb_gui_value half = tb_gui_float(4.0f);
    TB_TEST_REQUIRE(tb_widget_set(radial, "value", &half));
    gui_update(&fixture);
    const size_t at_half = count_of(&fixture, TB_UI_COMMAND_LINE) - trough;
    TB_TEST_EXPECT_UINT(at_half, >, 0);
    TB_TEST_EXPECT_UINT(at_half, <, trough);

    const tb_gui_value over = tb_gui_float(100.0f);
    TB_TEST_REQUIRE(tb_widget_set(radial, "value", &over));
    gui_update(&fixture);
    TB_TEST_EXPECT_UINT(count_of(&fixture, TB_UI_COMMAND_LINE) - trough, ==, trough);
    gui_fixture_close(&fixture);
}

/* A radial indicator that drains shows what is left of a cooldown: the part
 * of the ring not yet swept, which ends at the top. One that fills begins
 * there. */
TB_TEST(gui_hud, a_radial_indicator_that_drains_ends_at_the_top)
{
    gui_fixture fixture = {0};

    gui_fixture_open(&fixture, 1.0f);
    const tb_widget root = tb_gui_root(fixture.gui);
    const tb_widget fills = tb_radial(root, &(tb_radial_desc){.value = 0.25f, .size = 100.0f});
    const tb_widget drains =
        tb_radial(root, &(tb_radial_desc){.value = 0.25f, .size = 100.0f, .drains = true});
    tb_theme *const theme = tb_theme_create();
    TB_TEST_REQUIRE(tb_theme_set_color(theme, "Radial", "fill_color", 0, red));
    tb_gui_set_style_theme(fixture.gui, theme);
    TB_TEST_REQUIRE(tb_grid(fills, &(tb_grid_options){.column = 0}));
    gui_update(&fixture);
    const tb_canvas_rect rect = tb_widget_rect(fills);
    const lines filled = lines_of(&fixture, red);
    /* From the top, round to three o'clock. */
    TB_TEST_EXPECT_FLOAT_NEAR(filled.first.x, rect.x + 50.0f, 1e-2);
    TB_TEST_EXPECT(filled.last.x > rect.x + 80.0f);
    TB_TEST_EXPECT_FLOAT_NEAR(filled.last.y, rect.y + 50.0f, 1e-2);

    tb_grid_forget(fills);
    TB_TEST_REQUIRE(tb_grid(drains, &(tb_grid_options){.column = 0}));
    gui_update(&fixture);
    const tb_canvas_rect place = tb_widget_rect(drains);
    const lines left = lines_of(&fixture, red);
    /* From nine o'clock, round to the top. */
    TB_TEST_EXPECT(left.first.x < place.x + 20.0f);
    TB_TEST_EXPECT_FLOAT_NEAR(left.first.y, place.y + 50.0f, 1e-2);
    TB_TEST_EXPECT_FLOAT_NEAR(left.last.x, place.x + 50.0f, 1e-2);
    TB_TEST_EXPECT(left.last.y < place.y + 20.0f);
    tb_gui_set_style_theme(fixture.gui, NULL);
    tb_theme_destroy(theme);
    gui_fixture_close(&fixture);
}

/* A radial indicator shows a variable, as a progress bar does, holds what
 * is gridded in it inside its ring, and never takes the mouse: an ability's
 * button under it is still clicked. */
TB_TEST(gui_hud, a_radial_indicator_shows_a_variable_and_lets_the_mouse_through)
{
    gui_fixture fixture = {0};
    gui_log log = {0};

    gui_fixture_open(&fixture, 1.0f);
    const tb_widget root = tb_gui_root(fixture.gui);
    const tb_var left = tb_var_float(fixture.gui, 2.0);
    const tb_widget under = gui_box(root, 60.0f, 60.0f);
    const tb_widget radial = tb_radial(
        root,
        &(tb_radial_desc){.variable = left, .maximum = 4.0f, .size = 60.0f, .thickness = 6.0f});
    const tb_widget inside = gui_box(radial, 10.0f, 10.0f);
    tb_gui_value value = {0};

    TB_TEST_REQUIRE(tb_grid(under, NULL));
    TB_TEST_REQUIRE(tb_grid(radial, NULL));
    TB_TEST_REQUIRE(tb_grid(inside, NULL));
    gui_record_all(under, &log);
    gui_update(&fixture);
    TB_TEST_REQUIRE(tb_widget_get(radial, "value", &value));
    TB_TEST_EXPECT_FLOAT_NEAR(value.number, 2.0f, 1e-5);
    TB_TEST_REQUIRE(tb_var_set_float(left, 3.0));
    TB_TEST_REQUIRE(tb_widget_get(radial, "value", &value));
    TB_TEST_EXPECT_FLOAT_NEAR(value.number, 3.0f, 1e-5);

    const tb_canvas_rect ring = tb_widget_rect(radial);
    const tb_canvas_rect held = tb_widget_rect(inside);
    TB_TEST_EXPECT(held.x >= ring.x + 6.0f - 1e-3f);
    TB_TEST_EXPECT(held.x + held.width <= ring.x + ring.width - 6.0f + 1e-3f);
    TB_TEST_EXPECT_FLOAT_NEAR(held.x + held.width * 0.5f, ring.x + ring.width * 0.5f, 0.5);

    gui_click(&fixture, (tb_vec2){ring.x + 3.0f, ring.y + ring.height * 0.5f});
    TB_TEST_EXPECT_UINT(gui_log_count(&log, TB_GUI_EVENT_CLICK, under), ==, 1);
    gui_fixture_close(&fixture);
}

/* ---------------------------------------------------------------------------
 * Toasts.
 * ------------------------------------------------------------------------- */

static void run(gui_fixture *fixture, double seconds, double step)
{
    for (double passed = 0.0; passed < seconds; passed += step)
    {
        tb_gui_update(fixture->gui, step);
    }
}

static float opacity_of(tb_widget widget)
{
    tb_gui_value value = {0};

    TB_TEST_REQUIRE(tb_widget_get(widget, "opacity", &value));
    return value.number;
}

/* A toast comes in, stays as long as its place says, goes, and is
 * destroyed: nothing of it is left, and no animation runs. */
TB_TEST(gui_hud, a_toast_comes_stays_and_goes_by_itself)
{
    gui_fixture fixture = {0};

    gui_fixture_open(&fixture, 1.0f);
    const tb_widget toasts =
        tb_toasts(tb_gui_root(fixture.gui), &(tb_toasts_desc){.seconds = 1.0, .width = 200.0f});
    TB_TEST_REQUIRE(tb_grid(toasts, &(tb_grid_options){.sticky = TB_STICKY_N | TB_STICKY_E}));
    TB_TEST_EXPECT_UINT(tb_toasts_count(toasts), ==, 0);

    const tb_widget toast = tb_toast(toasts, "Quest updated");
    TB_TEST_REQUIRE(tb_widget_alive(toast));
    TB_TEST_EXPECT_UINT(tb_toasts_count(toasts), ==, 1);
    TB_TEST_EXPECT_FLOAT_NEAR(opacity_of(toast), 0.0f, 1e-5);
    run(&fixture, 0.1, 1.0 / 60.0);
    TB_TEST_EXPECT(opacity_of(toast) > 0.0f && opacity_of(toast) < 1.0f);
    run(&fixture, 0.5, 1.0 / 60.0);
    TB_TEST_EXPECT_FLOAT_NEAR(opacity_of(toast), 1.0f, 1e-5);
    TB_TEST_EXPECT(tb_widget_rect(toast).width > 0.0f);
    /* It has stayed its second, and is on its way out. */
    run(&fixture, 0.8, 1.0 / 60.0);
    TB_TEST_REQUIRE(tb_widget_alive(toast));
    TB_TEST_EXPECT(opacity_of(toast) < 1.0f);
    run(&fixture, 0.5, 1.0 / 60.0);
    TB_TEST_EXPECT(!tb_widget_alive(toast));
    TB_TEST_EXPECT_UINT(tb_toasts_count(toasts), ==, 0);
    /* A widget of the application's in the place is no toast, and is not
     * counted as one. */
    const tb_widget other = tb_label(toasts, &(tb_label_desc){.text = "Mine"});
    TB_TEST_EXPECT_UINT(tb_toasts_count(toasts), ==, 0);
    tb_widget_destroy(other);
    TB_TEST_EXPECT_UINT(tb_gui_animation_count(fixture.gui), ==, 0);
    gui_fixture_close(&fixture);
}

/* Toasts stack one under another in the order they came, and with as many
 * as their place holds the oldest goes to make room. They go the same at
 * 30 frames a second as at 144. */
TB_TEST(gui_hud, toasts_stack_and_the_oldest_makes_room)
{
    static const double rates[] = {30.0, 144.0};

    for (size_t rate = 0; rate < sizeof(rates) / sizeof(rates[0]); rate++)
    {
        gui_fixture fixture = {0};
        gui_fixture_open(&fixture, 1.0f);
        const tb_widget toasts =
            tb_toasts(tb_gui_root(fixture.gui), &(tb_toasts_desc){.seconds = 2.0, .most = 2});
        TB_TEST_REQUIRE(tb_grid(toasts, &(tb_grid_options){.sticky = TB_STICKY_N | TB_STICKY_E}));

        const tb_widget first = tb_toast(toasts, "One");
        const tb_widget second = tb_toast(toasts, "Two");
        run(&fixture, 0.5, 1.0 / rates[rate]);
        TB_TEST_EXPECT(tb_widget_rect(second).y >=
                       tb_widget_rect(first).y + tb_widget_rect(first).height);
        const tb_widget third = tb_toast(toasts, "Three");
        TB_TEST_EXPECT_UINT(tb_toasts_count(toasts), ==, 3);
        run(&fixture, 0.5, 1.0 / rates[rate]);
        /* The first went early for the third; the second stays its time. */
        TB_TEST_EXPECT(!tb_widget_alive(first));
        TB_TEST_EXPECT(tb_widget_alive(second));
        TB_TEST_EXPECT(tb_widget_alive(third));
        TB_TEST_EXPECT_FLOAT_NEAR(opacity_of(second), 1.0f, 1e-5);
        /* A place that is never empty stays as small as what it shows: a
         * toast takes the row the one before it left. */
        for (int more = 0; more < 12; more++)
        {
            (void)tb_toast(toasts, "Another");
            run(&fixture, 1.0, 1.0 / rates[rate]);
            TB_TEST_EXPECT_UINT(tb_toasts_count(toasts), <=, 3);
        }
        for (tb_widget toast = tb_widget_first_child(toasts); tb_widget_alive(toast);
             toast = tb_widget_next_sibling(toast))
        {
            tb_grid_options placed = {0};
            TB_TEST_REQUIRE(tb_grid_info(toast, &placed));
            TB_TEST_EXPECT_INT(placed.row, <, 4);
        }
        run(&fixture, 4.0, 1.0 / rates[rate]);
        TB_TEST_EXPECT_UINT(tb_toasts_count(toasts), ==, 0);
        gui_fixture_close(&fixture);
    }
}

/* A toast is sent away before its time, and never takes the mouse: what is
 * behind it is still clicked. */
TB_TEST(gui_hud, a_toast_is_dismissed_and_lets_the_mouse_through)
{
    gui_fixture fixture = {0};
    gui_log log = {0};

    gui_fixture_open(&fixture, 1.0f);
    const tb_widget root = tb_gui_root(fixture.gui);
    const tb_widget under = gui_box(root, 400.0f, 300.0f);
    const tb_widget toasts = tb_toasts(root, NULL);
    TB_TEST_REQUIRE(tb_grid(under, NULL));
    TB_TEST_REQUIRE(tb_grid(toasts, NULL));
    gui_record_all(under, &log);
    const tb_widget toast = tb_toast(toasts, "Found: Heron Feather");
    run(&fixture, 0.5, 1.0 / 60.0);

    gui_click(&fixture, gui_middle(tb_widget_rect(toast)));
    TB_TEST_EXPECT_UINT(gui_log_count(&log, TB_GUI_EVENT_CLICK, under), ==, 1);
    TB_TEST_EXPECT(!tb_gui_wants_mouse(fixture.gui) || tb_widget_alive(under));

    TB_TEST_EXPECT(tb_toast_dismiss(toast));
    run(&fixture, 0.5, 1.0 / 60.0);
    TB_TEST_EXPECT(!tb_widget_alive(toast));
    TB_TEST_EXPECT(!tb_toast_dismiss(toast));
    TB_TEST_EXPECT(!tb_toast_dismiss(under));
    TB_TEST_EXPECT(!tb_widget_alive(tb_toast(under, "No place for toasts")));
    gui_fixture_close(&fixture);
}

/* A place for toasts with none in it allocates nothing, frame after frame,
 * and neither does a radial indicator whose value changes every frame, as a
 * cooldown's does. */
TB_TEST(gui_hud, a_heads_up_display_at_rest_allocates_nothing)
{
    gui_fixture fixture = {0};

    gui_fixture_open(&fixture, 1.0f);
    const tb_widget root = tb_gui_root(fixture.gui);
    const tb_var left = tb_var_float(fixture.gui, 0.0);
    const tb_widget radial = tb_radial(root, &(tb_radial_desc){.variable = left, .drains = true});
    const tb_widget toasts = tb_toasts(root, NULL);
    TB_TEST_REQUIRE(tb_grid(radial, NULL));
    TB_TEST_REQUIRE(tb_grid(toasts, &(tb_grid_options){.column = 1}));
    (void)tb_toast(toasts, "Warm up");
    run(&fixture, 5.0, 1.0 / 30.0);
    TB_TEST_EXPECT_UINT(tb_toasts_count(toasts), ==, 0);

    for (int frame = 0; frame < 30; frame++)
    {
        TB_TEST_REQUIRE(tb_var_set_float(left, (double)frame / 30.0));
        const size_t made = tb_memory_allocations_made();
        gui_update(&fixture);
        TB_TEST_EXPECT_UINT(tb_memory_allocations_made() - made, ==, 0);
    }
    gui_fixture_close(&fixture);
}

/* ---------------------------------------------------------------------------
 * Animations of one property, one after another.
 * ------------------------------------------------------------------------- */

/* An animation that waits for another of the same property replaces
 * nothing until its turn: a fade in and a fade out, made together, are both
 * run, in order. */
TB_TEST(gui_hud, an_animation_that_waits_does_not_replace_the_one_it_waits_for)
{
    gui_fixture fixture = {0};

    gui_fixture_open(&fixture, 1.0f);
    const tb_widget box = gui_box(tb_gui_root(fixture.gui), 50.0f, 50.0f);
    TB_TEST_REQUIRE(tb_grid(box, NULL));
    TB_TEST_REQUIRE(tb_widget_set_opacity(box, 0.0f));
    const tb_animation in = tb_widget_animate(
        box,
        &(tb_animation_desc){.property = "opacity", .to = tb_gui_float(1.0f), .duration = 0.2});
    const tb_animation out = tb_widget_animate(box, &(tb_animation_desc){.property = "opacity",
                                                                         .to = tb_gui_float(0.0f),
                                                                         .duration = 0.2,
                                                                         .delay = 0.3,
                                                                         .after = in});
    TB_TEST_EXPECT(tb_animation_running(in));
    TB_TEST_EXPECT(tb_animation_running(out));
    run(&fixture, 0.3, 1.0 / 60.0);
    TB_TEST_EXPECT(!tb_animation_running(in));
    TB_TEST_EXPECT(tb_animation_running(out));
    TB_TEST_EXPECT_FLOAT_NEAR(opacity_of(box), 1.0f, 1e-5);
    run(&fixture, 0.6, 1.0 / 60.0);
    TB_TEST_EXPECT(!tb_animation_running(out));
    TB_TEST_EXPECT_FLOAT_NEAR(opacity_of(box), 0.0f, 1e-5);
    gui_fixture_close(&fixture);
}

/* A widget hidden, then shown and given the focus in one breath, takes it:
 * a conversation's choices are shown when its line is read, and the first
 * has the focus at once. */
TB_TEST(gui_hud, a_widget_made_visible_takes_the_focus_at_once)
{
    gui_fixture fixture = {0};

    gui_fixture_open(&fixture, 1.0f);
    const tb_widget root = tb_gui_root(fixture.gui);
    const tb_widget shown = gui_box_of(root, gui_focus_box_class(), 40.0f, 40.0f);
    const tb_widget hidden = gui_box_of(root, gui_focus_box_class(), 40.0f, 40.0f);
    tb_gui_stats stats = {0};

    TB_TEST_REQUIRE(tb_grid(shown, NULL));
    TB_TEST_REQUIRE(tb_grid(hidden, &(tb_grid_options){.column = 1}));
    tb_widget_set_visible(hidden, false);
    gui_update(&fixture);
    TB_TEST_REQUIRE(tb_widget_focus(shown));
    TB_TEST_EXPECT(!tb_widget_focus(hidden));
    tb_widget_set_visible(hidden, true);
    TB_TEST_EXPECT(tb_widget_focus(hidden));
    tb_gui_stats_of(fixture.gui, &stats);
    TB_TEST_EXPECT(tb_widget_equal(stats.focus, hidden));
    TB_TEST_EXPECT(!tb_widget_focus(TB_WIDGET_NONE));
    gui_fixture_close(&fixture);
}

/* ---------------------------------------------------------------------------
 * Carrying: drag and drop without a mouse.
 * ------------------------------------------------------------------------- */

/* Three slots in a row, each taking the focus. */
typedef struct row
{
    gui_fixture fixture;
    tb_widget slots[3];
    int dropped_on; /* the slot a drop was taken by; -1 for none */
    int number;     /* what was dropped */
    bool refuse;    /* the last slot takes nothing */
    int ended;
    bool took;
    int pictures;
    tb_canvas_rect pictured;
} row;

static void row_drop(const tb_gui_event *event, void *user)
{
    row *const made = user;

    for (int slot = 0; slot < 3; slot++)
    {
        if (!tb_widget_equal(event->widget, made->slots[slot]))
        {
            continue;
        }
        if (slot == 2 && made->refuse)
        {
            return;
        }
        TB_TEST_REQUIRE(event->drag != NULL && event->drag->size == sizeof(made->number));
        memcpy(&made->number, event->drag->data, sizeof(made->number));
        made->dropped_on = slot;
        tb_gui_accept_event(event);
    }
}

static void row_end(const tb_gui_event *event, void *user)
{
    row *const made = user;

    made->ended++;
    made->took = event->dropped;
}

static void row_picture(tb_gui_paint *paint, tb_canvas_rect rect, const tb_gui_drag *drag,
                        void *user)
{
    row *const made = user;

    made->pictures++;
    made->pictured = rect;
    TB_TEST_EXPECT_STRING(drag->type, ==, "item");
    tb_gui_paint_fill(paint, rect, 4.0f, red);
}

static void open_row(row *made)
{
    *made = (row){.dropped_on = -1};
    gui_fixture_open(&made->fixture, 1.0f);
    const tb_widget root = tb_gui_root(made->fixture.gui);
    for (int slot = 0; slot < 3; slot++)
    {
        made->slots[slot] = gui_box_of(root, gui_focus_box_class(), 60.0f, 60.0f);
        TB_TEST_REQUIRE(tb_grid(made->slots[slot], &(tb_grid_options){.column = slot}));
        TB_TEST_REQUIRE(tb_bind(made->slots[slot], TB_GUI_EVENT_DROP, row_drop, made));
        TB_TEST_REQUIRE(tb_bind(made->slots[slot], TB_GUI_EVENT_DRAG_END, row_end, made));
    }
    gui_update(&made->fixture);
}

static bool row_carry(row *made, int from)
{
    const int number = 41;

    return tb_widget_carry(made->slots[from], &(tb_gui_drag_desc){.type = "item",
                                                                  .data = &number,
                                                                  .size = sizeof(number),
                                                                  .text = "Tonic",
                                                                  .picture = row_picture,
                                                                  .picture_size = {32.0f, 32.0f},
                                                                  .user = made});
}

/* What is picked up is over the widget with the focus: it follows the focus
 * as the directions move it, each widget told as under a mouse, and Accept
 * puts it down on the one it is over. */
TB_TEST(gui_carry, what_is_carried_follows_the_focus_and_accept_puts_it_down)
{
    row made = {0};
    gui_log logs[3] = {0};

    open_row(&made);
    for (int slot = 0; slot < 3; slot++)
    {
        gui_record_all(made.slots[slot], &logs[slot]);
    }
    TB_TEST_REQUIRE(tb_widget_focus(made.slots[0]));
    TB_TEST_REQUIRE(row_carry(&made, 0));
    const tb_gui_drag *const drag = tb_gui_dragging(made.fixture.gui);
    TB_TEST_REQUIRE(drag != NULL);
    TB_TEST_EXPECT(drag->carried);
    TB_TEST_EXPECT(tb_widget_equal(drag->source, made.slots[0]));
    TB_TEST_EXPECT_UINT(gui_log_count(&logs[0], TB_GUI_EVENT_DRAG_ENTER, made.slots[0]), ==, 1);
    /* A second thing is not picked up while one is carried. */
    TB_TEST_EXPECT(!row_carry(&made, 1));

    tb_gui_feed_navigation(made.fixture.gui, TB_GUI_NAV_RIGHT);
    gui_update(&made.fixture);
    TB_TEST_EXPECT_UINT(gui_log_count(&logs[0], TB_GUI_EVENT_DRAG_LEAVE, made.slots[0]), ==, 1);
    TB_TEST_EXPECT_UINT(gui_log_count(&logs[1], TB_GUI_EVENT_DRAG_ENTER, made.slots[1]), ==, 1);
    TB_TEST_EXPECT_UINT(gui_log_count(&logs[1], TB_GUI_EVENT_DRAG_MOTION, made.slots[1]), ==, 1);
    /* The mouse moving elsewhere takes nothing from the keys. */
    gui_move(&made.fixture, 10.0f, 10.0f);
    gui_update(&made.fixture);
    TB_TEST_EXPECT_UINT(gui_log_count(&logs[0], TB_GUI_EVENT_DRAG_ENTER, made.slots[0]), ==, 1);

    tb_gui_feed_navigation(made.fixture.gui, TB_GUI_NAV_ACCEPT);
    gui_update(&made.fixture);
    TB_TEST_EXPECT_INT(made.dropped_on, ==, 1);
    TB_TEST_EXPECT_INT(made.number, ==, 41);
    TB_TEST_EXPECT_INT(made.ended, ==, 1);
    TB_TEST_EXPECT(made.took);
    TB_TEST_EXPECT(tb_gui_dragging(made.fixture.gui) == NULL);
    /* The Accept that put it down was the drag's: no key reached the slot. */
    TB_TEST_EXPECT_UINT(gui_log_count(&logs[1], TB_GUI_EVENT_KEY, made.slots[1]), ==, 0);
    TB_TEST_EXPECT_UINT(gui_log_count(&logs[1], TB_GUI_EVENT_DRAG_LEAVE, made.slots[1]), ==, 1);
    gui_fixture_close(&made.fixture);
}

/* A slot that takes nothing is told of the drop and its source that it was
 * not taken, so that a game says no where the player can see; and Back
 * lets go of what is carried, with nothing dropped anywhere. */
TB_TEST(gui_carry, a_drop_refused_and_back_both_end_with_nothing_taken)
{
    row made = {0};

    open_row(&made);
    made.refuse = true;
    TB_TEST_REQUIRE(tb_widget_focus(made.slots[2]));
    TB_TEST_REQUIRE(row_carry(&made, 0));
    tb_gui_feed_navigation(made.fixture.gui, TB_GUI_NAV_ACCEPT);
    gui_update(&made.fixture);
    TB_TEST_EXPECT_INT(made.dropped_on, ==, -1);
    TB_TEST_EXPECT_INT(made.ended, ==, 1);
    TB_TEST_EXPECT(!made.took);
    TB_TEST_EXPECT(tb_gui_dragging(made.fixture.gui) == NULL);

    TB_TEST_REQUIRE(row_carry(&made, 0));
    tb_gui_feed_navigation(made.fixture.gui, TB_GUI_NAV_LEFT);
    tb_gui_feed_navigation(made.fixture.gui, TB_GUI_NAV_BACK);
    gui_update(&made.fixture);
    TB_TEST_EXPECT_INT(made.dropped_on, ==, -1);
    TB_TEST_EXPECT_INT(made.ended, ==, 2);
    TB_TEST_EXPECT(!made.took);
    TB_TEST_EXPECT(tb_gui_dragging(made.fixture.gui) == NULL);
    /* A stale source carries nothing. */
    TB_TEST_EXPECT(!tb_widget_carry(TB_WIDGET_NONE, &(tb_gui_drag_desc){.type = "item"}));
    gui_fixture_close(&made.fixture);
}

/* What is dragged is drawn as its picture, the size it asked for: beside
 * the mouse when the mouse drags it, and by the widget it is over when the
 * keys carry it. */
TB_TEST(gui_carry, what_is_dragged_is_drawn_as_its_picture)
{
    row made = {0};
    const int number = 3;

    open_row(&made);
    TB_TEST_REQUIRE(tb_widget_focus(made.slots[1]));
    TB_TEST_REQUIRE(row_carry(&made, 0));
    gui_update(&made.fixture);
    TB_TEST_EXPECT_INT(made.pictures, ==, 1);
    const tb_vec2 middle = gui_middle(tb_widget_rect(made.slots[1]));
    TB_TEST_EXPECT_FLOAT_NEAR(made.pictured.width, 32.0f, 1e-4);
    TB_TEST_EXPECT_FLOAT_NEAR(made.pictured.height, 32.0f, 1e-4);
    TB_TEST_EXPECT(made.pictured.x >= middle.x && made.pictured.x <= middle.x + 40.0f);
    TB_TEST_EXPECT(made.pictured.y >= middle.y && made.pictured.y <= middle.y + 40.0f);
    tb_gui_cancel_drag(made.fixture.gui);

    /* By the mouse, from a drag source. */
    TB_TEST_REQUIRE(
        tb_drag_source(made.slots[0], &(tb_gui_drag_desc){.type = "item",
                                                          .data = &number,
                                                          .size = sizeof(number),
                                                          .picture = row_picture,
                                                          .picture_size = {24.0f, 20.0f},
                                                          .user = &made}));
    const tb_vec2 from = gui_middle(tb_widget_rect(made.slots[0]));
    gui_move(&made.fixture, from.x, from.y);
    gui_press(&made.fixture, TB_MOUSE_BUTTON_LEFT);
    gui_move(&made.fixture, from.x + 100.0f, from.y + 20.0f);
    made.pictures = 0;
    gui_update(&made.fixture);
    TB_TEST_REQUIRE(tb_gui_dragging(made.fixture.gui) != NULL);
    TB_TEST_EXPECT(!tb_gui_dragging(made.fixture.gui)->carried);
    TB_TEST_EXPECT_INT(made.pictures, ==, 1);
    TB_TEST_EXPECT_FLOAT_NEAR(made.pictured.width, 24.0f, 1e-4);
    TB_TEST_EXPECT_FLOAT_NEAR(made.pictured.height, 20.0f, 1e-4);
    TB_TEST_EXPECT(made.pictured.x > from.x + 100.0f && made.pictured.x < from.x + 140.0f);
    gui_release(&made.fixture, TB_MOUSE_BUTTON_LEFT);
    gui_update(&made.fixture);
    gui_fixture_close(&made.fixture);
}

/* ---------------------------------------------------------------------------
 * A tooltip that is a card.
 * ------------------------------------------------------------------------- */

/* A card's label says which slot it is shown for. */
typedef struct card
{
    tb_widget label;
    tb_widget slots[2];
    int filled;
} card;

static void fill_card(const tb_gui_event *event, void *user)
{
    card *const shown = user;

    shown->filled++;
    (void)tb_widget_set_text(shown->label, tb_widget_equal(event->target, shown->slots[0])
                                               ? "Reedcutter\nWeapon"
                                               : "Felt Cap\nHelm");
}

/* Whether a widget's text is this. */
static bool says(tb_widget widget, const char *text)
{
    tb_gui_value value = {0};

    TB_TEST_REQUIRE(tb_widget_get(widget, "text", &value));
    return value.text.length == tb_str_length(text) &&
           memcmp(value.text.bytes, text, value.text.length) == 0;
}

/* A tooltip with widgets gridded in it is a card: it is shown with no text
 * of its own, filled by its command for the widget it is shown for, moved
 * at once to the next widget it is also the tooltip of, and never takes
 * the mouse. */
TB_TEST(gui_card, a_tooltip_of_widgets_is_filled_for_the_widget_it_is_shown_for)
{
    gui_fixture fixture = {0};
    card shown = {0};
    gui_log log = {0};

    gui_fixture_open(&fixture, 1.0f);
    const tb_widget root = tb_gui_root(fixture.gui);
    const tb_widget bag = tb_frame(root, NULL);
    TB_TEST_REQUIRE(tb_grid(bag, &(tb_grid_options){.sticky = TB_STICKY_N | TB_STICKY_W}));
    for (int slot = 0; slot < 2; slot++)
    {
        shown.slots[slot] = gui_box(bag, 60.0f, 60.0f);
        TB_TEST_REQUIRE(tb_grid(shown.slots[slot], &(tb_grid_options){.column = slot}));
    }
    const tb_widget tip =
        tb_tooltip(bag, &(tb_tooltip_desc){.delay = 0.1f, .command = fill_card, .user = &shown});
    shown.label = tb_label(tip, &(tb_label_desc){.text = ""});
    TB_TEST_REQUIRE(tb_grid(shown.label, NULL));
    gui_record_all(shown.slots[0], &log);
    gui_update(&fixture);

    const tb_vec2 first = gui_middle(tb_widget_rect(shown.slots[0]));
    gui_move(&fixture, first.x, first.y);
    for (int frame = 0; frame < 12; frame++)
    {
        gui_update(&fixture);
    }
    TB_TEST_REQUIRE(tb_widget_is_popup(tip));
    TB_TEST_EXPECT_INT(shown.filled, ==, 1);
    TB_TEST_EXPECT(says(shown.label, "Reedcutter\nWeapon"));
    const tb_canvas_rect place = tb_widget_rect(tip);
    const tb_canvas_rect label = tb_widget_rect(shown.label);
    /* Two lines, held inside the card. */
    TB_TEST_EXPECT(label.height > 20.0f);
    TB_TEST_EXPECT(label.x >= place.x && label.y >= place.y);
    TB_TEST_EXPECT(label.x + label.width <= place.x + place.width + 1e-3f);
    TB_TEST_EXPECT(label.y + label.height <= place.y + place.height + 1e-3f);

    /* On to the next slot: the card says what that one has, with no wait. */
    const tb_vec2 second = gui_middle(tb_widget_rect(shown.slots[1]));
    gui_move(&fixture, second.x, second.y);
    gui_update(&fixture);
    TB_TEST_EXPECT(tb_widget_is_popup(tip));
    TB_TEST_EXPECT_INT(shown.filled, ==, 2);
    TB_TEST_EXPECT(says(shown.label, "Felt Cap\nHelm"));
    TB_TEST_EXPECT(tb_widget_rect(tip).x > place.x);

    /* A click where the card is drawn is the slot's. */
    gui_move(&fixture, first.x, first.y);
    gui_update(&fixture);
    const tb_canvas_rect over = tb_widget_rect(tip);
    TB_TEST_EXPECT(over.x < first.x + 30.0f);
    gui_press(&fixture, TB_MOUSE_BUTTON_LEFT);
    gui_release(&fixture, TB_MOUSE_BUTTON_LEFT);
    gui_update(&fixture);
    TB_TEST_EXPECT_UINT(gui_log_count(&log, TB_GUI_EVENT_CLICK, shown.slots[0]), ==, 1);
    TB_TEST_EXPECT(!tb_widget_is_popup(tip));
    gui_fixture_close(&fixture);
}

/* A card under a line of text of the tooltip's own is placed below that
 * line, and the tooltip is wide enough for both. */
TB_TEST(gui_card, a_card_is_placed_under_its_tooltip_s_text)
{
    gui_fixture fixture = {0};

    gui_fixture_open(&fixture, 1.0f);
    const tb_widget box = gui_box(tb_gui_root(fixture.gui), 60.0f, 60.0f);
    TB_TEST_REQUIRE(tb_grid(box, &(tb_grid_options){.sticky = TB_STICKY_N | TB_STICKY_W}));
    const tb_widget tip =
        tb_tooltip(box, &(tb_tooltip_desc){.text = "Heron Spear", .delay = 0.05f});
    const tb_widget body = gui_box(tip, 180.0f, 40.0f);
    TB_TEST_REQUIRE(tb_grid(body, NULL));
    const tb_vec2 middle = gui_middle(tb_widget_rect(box));
    gui_move(&fixture, middle.x, middle.y);
    for (int frame = 0; frame < 8; frame++)
    {
        gui_update(&fixture);
    }
    TB_TEST_REQUIRE(tb_widget_is_popup(tip));
    const tb_canvas_rect place = tb_widget_rect(tip);
    const tb_canvas_rect held = tb_widget_rect(body);
    TB_TEST_EXPECT(place.width >= 180.0f);
    /* Room above the card for a line of text. */
    TB_TEST_EXPECT(held.y >= place.y + 12.0f);
    TB_TEST_EXPECT(held.y + held.height <= place.y + place.height + 1e-3f);
    gui_fixture_close(&fixture);
}
