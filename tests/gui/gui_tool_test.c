/* What a tool's panels stand on: timers called from the update, what is
 * painted and laid out over a surface's scene, a menu item renamed, a
 * table's rows copied, and a tree filled an item at a time. */
#include "gui_fixture.h"

#include "badger/fmt.h"
#include "badger/renderer.h"

#include "badger/test.h"

#include <math.h>

/* ---------------------------------------------------------------------------
 * Timers.
 * ------------------------------------------------------------------------- */

typedef struct ticker
{
    size_t calls;
    double waited;      /* what the last call was told */
    tb_gui_timer own;   /* cancelled by its own call, when it is one */
    tb_widget doomed;   /* destroyed by the call, when alive */
    bool makes_another; /* the call makes a timer of 0 seconds */
    size_t later_calls; /* calls of the timer it made */
} ticker;

static void tick_later(tb_gui *gui, double seconds, void *user)
{
    ticker *const state = (ticker *)user;

    (void)gui;
    (void)seconds;
    state->later_calls++;
}

static void tick(tb_gui *gui, double seconds, void *user)
{
    ticker *const state = (ticker *)user;

    state->calls++;
    state->waited = seconds;
    if (tb_gui_timer_running(state->own))
    {
        (void)tb_gui_timer_cancel(state->own);
    }
    if (tb_widget_alive(state->doomed))
    {
        tb_widget_destroy(state->doomed);
    }
    if (state->makes_another)
    {
        state->makes_another = false;
        (void)tb_gui_after(gui, 0.0, tick_later, state);
    }
}

/* A timer made with tb_gui_after() is called once, in the first update
 * after its time has passed, and told how long it waited. */
TB_TEST(gui_tool, a_timer_is_called_once_after_its_time)
{
    gui_fixture fixture = {0};
    gui_fixture_open(&fixture, 1.0f);
    ticker state = {0};
    const tb_gui_timer timer = tb_gui_after(fixture.gui, 0.04, tick, &state);

    TB_TEST_EXPECT(tb_gui_timer_running(timer));
    TB_TEST_EXPECT_UINT(tb_gui_timer_count(fixture.gui), ==, 1);
    /* Two sixtieths of a second are less than its time. */
    gui_update(&fixture);
    gui_update(&fixture);
    TB_TEST_EXPECT_UINT(state.calls, ==, 0);
    gui_update(&fixture);
    TB_TEST_EXPECT_UINT(state.calls, ==, 1);
    TB_TEST_EXPECT_FLOAT_NEAR((float)state.waited, 3.0f / 60.0f, 1e-5f);
    TB_TEST_EXPECT(!tb_gui_timer_running(timer));
    TB_TEST_EXPECT_UINT(tb_gui_timer_count(fixture.gui), ==, 0);
    gui_update(&fixture);
    TB_TEST_EXPECT_UINT(state.calls, ==, 1);
    /* Its handle is stale, and cancels nothing. */
    TB_TEST_EXPECT(!tb_gui_timer_cancel(timer));
    TB_TEST_EXPECT(!tb_gui_timer_running(TB_GUI_TIMER_NONE));
    gui_fixture_close(&fixture);
}

/* A timer made with tb_gui_every() is called each time its seconds have
 * passed, every update with 0, until it is cancelled; and a GUI at rest
 * with timers allocates nothing. */
TB_TEST(gui_tool, a_timer_repeats_until_it_is_cancelled)
{
    gui_fixture fixture = {0};
    gui_fixture_open(&fixture, 1.0f);
    ticker each = {0};
    ticker slow = {0};
    tb_gui_stats stats = {0};
    const tb_gui_timer every = tb_gui_every(fixture.gui, 0.0, tick, &each);
    const tb_gui_timer second = tb_gui_every(fixture.gui, 0.03, tick, &slow);

    for (int frame = 0; frame < 6; frame++)
    {
        gui_update(&fixture);
    }
    TB_TEST_EXPECT_UINT(each.calls, ==, 6);
    /* Two sixtieths pass 0.03 seconds: every other update. */
    TB_TEST_EXPECT_UINT(slow.calls, ==, 3);
    tb_gui_stats_of(fixture.gui, &stats);
    TB_TEST_EXPECT_UINT(stats.allocations, ==, 0);
    /* A long frame calls it once, not once for each period in it. */
    tb_gui_update(fixture.gui, 1.0);
    TB_TEST_EXPECT_UINT(slow.calls, ==, 4);
    TB_TEST_EXPECT(tb_gui_timer_cancel(every));
    TB_TEST_EXPECT(tb_gui_timer_cancel(second));
    gui_update(&fixture);
    TB_TEST_EXPECT_UINT(each.calls, ==, 7);
    TB_TEST_EXPECT_UINT(tb_gui_timer_count(fixture.gui), ==, 0);
    gui_fixture_close(&fixture);
}

/* What a timer's function may do: cancel its own timer, destroy a widget,
 * and make a timer, which waits for the next update. */
TB_TEST(gui_tool, a_timer_may_cancel_itself_destroy_widgets_and_make_timers)
{
    gui_fixture fixture = {0};
    gui_fixture_open(&fixture, 1.0f);
    const tb_widget box = gui_box(tb_gui_root(fixture.gui), 40.0f, 20.0f);
    ticker state = {.doomed = box, .makes_another = true};

    TB_TEST_REQUIRE(tb_grid(box, NULL));
    state.own = tb_gui_every(fixture.gui, 0.0, tick, &state);
    gui_update(&fixture);
    TB_TEST_EXPECT_UINT(state.calls, ==, 1);
    TB_TEST_EXPECT(!tb_widget_alive(box));
    TB_TEST_EXPECT(!tb_gui_timer_running(state.own));
    /* The timer it made was not called in the update that made it. */
    TB_TEST_EXPECT_UINT(state.later_calls, ==, 0);
    gui_update(&fixture);
    TB_TEST_EXPECT_UINT(state.calls, ==, 1);
    TB_TEST_EXPECT_UINT(state.later_calls, ==, 1);
    /* More timers than the first slots hold are kept. */
    ticker many = {0};
    for (int index = 0; index < 20; index++)
    {
        (void)tb_gui_after(fixture.gui, 0.0, tick, &many);
    }
    gui_update(&fixture);
    TB_TEST_EXPECT_UINT(many.calls, ==, 20);
    gui_fixture_close(&fixture);
}

/* ---------------------------------------------------------------------------
 * Over a surface.
 * ------------------------------------------------------------------------- */

typedef struct overlay_paint
{
    size_t calls;
    tb_canvas_rect rect;
    tb_canvas_rect clip;
} overlay_paint;

static void paint_over(tb_widget surface, tb_gui_paint *paint, void *user)
{
    overlay_paint *const seen = (overlay_paint *)user;

    (void)surface;
    seen->calls++;
    seen->rect = tb_gui_paint_rect(paint);
    seen->clip = tb_gui_paint_clip(paint);
    tb_gui_paint_line(paint, TB_LITERAL(tb_vec2){seen->rect.x, seen->rect.y},
                      TB_LITERAL(tb_vec2){seen->rect.x + 50.0f, seen->rect.y + 50.0f}, 2.0f,
                      TB_LITERAL(tb_vec4){1.0f, 0.0f, 0.0f, 1.0f});
}

/* A surface in the right of the frame, beside a box 200 units wide. */
static tb_widget open_surface(gui_fixture *fixture, const tb_surface_desc *desc)
{
    const tb_widget root = tb_gui_root(fixture->gui);
    const tb_widget side = gui_box(root, 200.0f, 10.0f);
    const tb_widget surface = tb_surface(root, desc);

    (void)tb_grid_column_configure(root, 1, TB_TEMPORARY(tb_grid_track, .weight = 1.0f));
    (void)tb_grid_row_configure(root, 0, TB_TEMPORARY(tb_grid_track, .weight = 1.0f));
    (void)tb_grid(side, TB_TEMPORARY(tb_grid_options, .sticky = TB_STICKY_NS));
    (void)tb_grid(surface, TB_TEMPORARY(tb_grid_options, .column = 1, .sticky = TB_STICKY_NSEW));
    gui_update(fixture);
    return surface;
}

/* A surface's draw function paints over the scene each update, clipped to
 * the surface, and what it paints takes no mouse: the surface does. */
TB_TEST(gui_tool, a_surface_paints_over_its_scene)
{
    gui_fixture fixture = {0};
    gui_fixture_open(&fixture, 1.0f);
    overlay_paint seen = {0};
    tb_gui_stats before = {0};
    tb_gui_stats after = {0};
    const tb_widget surface = open_surface(&fixture, NULL);
    const tb_canvas_rect rect = tb_widget_rect(surface);

    tb_gui_stats_of(fixture.gui, &before);
    TB_TEST_EXPECT(tb_surface_set_draw(surface, paint_over, &seen));
    gui_update(&fixture);
    tb_gui_stats_of(fixture.gui, &after);
    TB_TEST_EXPECT_UINT(seen.calls, ==, 1);
    TB_TEST_EXPECT_FLOAT(seen.rect.x, ==, rect.x);
    TB_TEST_EXPECT_FLOAT(seen.rect.width, ==, rect.width);
    TB_TEST_EXPECT_FLOAT(seen.clip.x, ==, rect.x);
    TB_TEST_EXPECT_UINT(after.commands, >, before.commands);
    /* The line painted is under the mouse, and the surface is what it
     * finds. */
    gui_move(&fixture, rect.x + 25.0f, rect.y + 25.0f);
    tb_gui_stats_of(fixture.gui, &after);
    TB_TEST_EXPECT(tb_widget_equal(after.hovered, surface));
    /* Given when it is made, too; and taken away. */
    const tb_widget other = tb_surface(
        tb_gui_root(fixture.gui), TB_TEMPORARY(tb_surface_desc, .draw = paint_over, .user = &seen));
    TB_TEST_REQUIRE(tb_grid(other, TB_TEMPORARY(tb_grid_options, .row = 1, .column = 1)));
    gui_update(&fixture);
    TB_TEST_EXPECT_UINT(seen.calls, ==, 3);
    TB_TEST_EXPECT(tb_surface_set_draw(other, NULL, NULL));
    TB_TEST_EXPECT(tb_surface_set_draw(surface, NULL, NULL));
    gui_update(&fixture);
    TB_TEST_EXPECT_UINT(seen.calls, ==, 3);
    TB_TEST_EXPECT(!tb_surface_set_draw(tb_gui_root(fixture.gui), paint_over, &seen));
    gui_fixture_close(&fixture);
}

/* tb_surface_place() is the inverse of tb_surface_point() and
 * tb_camera_ray(): a point of the scene is placed where the ray through
 * that place passes it. */
TB_TEST(gui_tool, a_point_of_the_scene_has_a_place_over_a_surface)
{
    gui_fixture fixture = {0};
    gui_fixture_open(&fixture, 1.0f);
    const tb_widget surface = open_surface(&fixture, NULL);
    const tb_canvas_rect rect = tb_widget_rect(surface);
    tb_camera camera = tb_camera_perspective(0.9f);
    const tb_vec3 points[] = {{0.0f, 0.0f, 0.0f}, {3.0f, 1.0f, -2.0f}, {-4.0f, 0.5f, 2.5f}};
    tb_vec2 place = {0};

    TB_TEST_REQUIRE(tb_camera_look_at(&camera, TB_LITERAL(tb_vec3){6.0f, 9.0f, 14.0f},
                                      TB_LITERAL(tb_vec3){0.0f, 0.0f, 0.0f}));
    /* What the camera looks at is in the middle. */
    TB_TEST_REQUIRE(tb_surface_place(surface, &camera, points[0], &place));
    TB_TEST_EXPECT_FLOAT_NEAR(place.x, rect.x + rect.width * 0.5f, 1e-2f);
    TB_TEST_EXPECT_FLOAT_NEAR(place.y, rect.y + rect.height * 0.5f, 1e-2f);
    for (size_t index = 0; index < sizeof(points) / sizeof(points[0]); index++)
    {
        TB_TEST_REQUIRE(tb_surface_place(surface, &camera, points[index], &place));
        const tb_ray ray = tb_camera_ray(&camera, tb_surface_aspect(surface), 0.0f,
                                         tb_surface_point(surface, place));
        /* The point of the ray nearest the point of the scene is the point. */
        const tb_vec3 to = tb_vec3_sub(points[index], ray.origin);
        const tb_vec3 nearest = tb_ray_at(ray, tb_vec3_dot(to, ray.direction));
        TB_TEST_EXPECT_FLOAT_NEAR(tb_vec3_length(tb_vec3_sub(nearest, points[index])), 0.0f, 1e-3f);
    }
    /* A point behind the camera has no place; nor has one through a widget
     * that is no surface. */
    TB_TEST_EXPECT(
        !tb_surface_place(surface, &camera, TB_LITERAL(tb_vec3){12.0f, 18.0f, 28.0f}, &place));
    TB_TEST_EXPECT_FLOAT(place.x, ==, 0.0f);
    TB_TEST_EXPECT(!tb_surface_place(tb_gui_root(fixture.gui), &camera, points[0], &place));
    gui_fixture_close(&fixture);
}

/* Widgets are laid out over a surface in its overlay: one takes the mouse,
 * and everywhere else the surface under the overlay does, its presses, its
 * wheel and what is dropped on it. */
TB_TEST(gui_tool, widgets_over_a_surface_leave_the_rest_of_it_the_mouse)
{
    gui_fixture fixture = {0};
    gui_fixture_open(&fixture, 1.0f);
    gui_log log = TB_ZERO;
    tb_gui_stats stats = {0};
    const tb_widget surface = open_surface(&fixture, NULL);
    const tb_widget overlay = tb_surface_overlay(surface);
    const tb_widget button = tb_button(overlay, TB_TEMPORARY(tb_button_desc, .text = "Frame"));
    const tb_widget label = tb_label(overlay, TB_TEMPORARY(tb_label_desc, .text = "60 fps"));

    TB_TEST_REQUIRE(tb_widget_alive(overlay));
    TB_TEST_EXPECT(tb_widget_equal(tb_surface_overlay(surface), overlay));
    TB_TEST_EXPECT(!tb_widget_alive(tb_surface_overlay(tb_gui_root(fixture.gui))));
    /* The button in the top left, the label in the bottom left, and an
     * empty row and column between them and the other edges. */
    TB_TEST_REQUIRE(
        tb_grid(button, TB_TEMPORARY(tb_grid_options, .sticky = TB_STICKY_N | TB_STICKY_W)));
    TB_TEST_REQUIRE(tb_grid(
        label, TB_TEMPORARY(tb_grid_options, .row = 2, .sticky = TB_STICKY_S | TB_STICKY_W)));
    TB_TEST_REQUIRE(tb_grid_row_configure(overlay, 1, TB_TEMPORARY(tb_grid_track, .weight = 1.0f)));
    TB_TEST_REQUIRE(
        tb_grid_column_configure(overlay, 1, TB_TEMPORARY(tb_grid_track, .weight = 1.0f)));
    gui_record_all(surface, &log);
    gui_record_all(button, &log);
    gui_update(&fixture);
    const tb_canvas_rect rect = tb_widget_rect(surface);
    const tb_canvas_rect over = tb_widget_rect(overlay);
    const tb_canvas_rect pressed = tb_widget_rect(button);

    /* The overlay fills the surface, and its widgets are a little in. */
    TB_TEST_EXPECT_FLOAT(over.width, ==, rect.width);
    TB_TEST_EXPECT_FLOAT(over.height, ==, rect.height);
    TB_TEST_EXPECT_FLOAT(pressed.x, >, rect.x);
    TB_TEST_EXPECT_FLOAT(tb_widget_rect(label).y, >, rect.y + rect.height * 0.5f);
    /* A click on the button is the button's. */
    gui_click(&fixture, gui_middle(pressed));
    TB_TEST_EXPECT_UINT(gui_log_count(&log, TB_GUI_EVENT_COMMAND, button), ==, 1);
    TB_TEST_EXPECT_UINT(gui_log_count(&log, TB_GUI_EVENT_PRESS, surface), ==, 0);
    /* A press where the overlay holds nothing is the surface's. */
    gui_move(&fixture, rect.x + rect.width * 0.5f, rect.y + rect.height * 0.5f);
    tb_gui_stats_of(fixture.gui, &stats);
    TB_TEST_EXPECT(tb_widget_equal(stats.hovered, surface));
    gui_press(&fixture, TB_MOUSE_BUTTON_LEFT);
    gui_release(&fixture, TB_MOUSE_BUTTON_LEFT);
    TB_TEST_EXPECT_UINT(gui_log_count(&log, TB_GUI_EVENT_PRESS, surface), ==, 1);
    gui_wheel(&fixture, 1.0f);
    TB_TEST_EXPECT_UINT(gui_log_count(&log, TB_GUI_EVENT_WHEEL, surface), ==, 1);
    /* What is dragged from the button is dropped on the surface. */
    TB_TEST_REQUIRE(
        tb_drag_source(button, TB_TEMPORARY(tb_gui_drag_desc, .type = "thing", .text = "Thing")));
    gui_move(&fixture, pressed.x + 4.0f, pressed.y + 4.0f);
    gui_press(&fixture, TB_MOUSE_BUTTON_LEFT);
    gui_move(&fixture, rect.x + rect.width * 0.5f, rect.y + rect.height * 0.5f);
    gui_move(&fixture, rect.x + rect.width * 0.5f + 4.0f, rect.y + rect.height * 0.5f);
    gui_release(&fixture, TB_MOUSE_BUTTON_LEFT);
    TB_TEST_EXPECT_UINT(gui_log_count(&log, TB_GUI_EVENT_DROP, surface), ==, 1);
    gui_fixture_close(&fixture);
}

/* ---------------------------------------------------------------------------
 * A menu item renamed.
 * ------------------------------------------------------------------------- */

/* An item's label is set again, with its mnemonic, as "Undo" names the
 * step it would take back. */
TB_TEST(gui_tool, a_menu_item_is_given_another_label)
{
    gui_fixture fixture = {0};
    gui_fixture_open(&fixture, 1.0f);
    const tb_widget menu = tb_menu(tb_gui_root(fixture.gui));
    const size_t undo = tb_menu_add(menu, TB_TEMPORARY(tb_menu_item_desc, .label = "&Undo"));
    const size_t line =
        tb_menu_add(menu, TB_TEMPORARY(tb_menu_item_desc, .kind = TB_MENU_ITEM_SEPARATOR));

    TB_TEST_EXPECT(tb_text_equal(tb_menu_item_label(menu, undo), TB_TEXT("Undo")));
    TB_TEST_EXPECT(tb_menu_set_item_label(menu, undo, "&Undo Move Crate"));
    TB_TEST_EXPECT(tb_text_equal(tb_menu_item_label(menu, undo), TB_TEXT("Undo Move Crate")));
    /* It is laid out again at its new width. */
    TB_TEST_REQUIRE(tb_menu_popup(menu, TB_LITERAL(tb_vec2){10.0f, 10.0f}));
    gui_update(&fixture);
    const float wide = tb_widget_rect(menu).width;
    TB_TEST_EXPECT(tb_menu_set_item_label(menu, undo, "&Undo"));
    gui_update(&fixture);
    TB_TEST_EXPECT_FLOAT(tb_widget_rect(menu).width, <, wide);
    TB_TEST_EXPECT(!tb_menu_set_item_label(menu, line, "Line"));
    TB_TEST_EXPECT(!tb_menu_set_item_label(menu, 9, "None"));
    TB_TEST_EXPECT_UINT(tb_menu_item_label(menu, 9).length, ==, 0);
    TB_TEST_EXPECT(!tb_menu_set_item_label(tb_gui_root(fixture.gui), 0, "None"));
    gui_fixture_close(&fixture);
}

/* ---------------------------------------------------------------------------
 * A table's rows copied.
 * ------------------------------------------------------------------------- */

static size_t lines_count(void *user)
{
    (void)user;
    return 50;
}

static tb_text lines_cell(void *user, size_t row, size_t column, char *buffer, size_t capacity)
{
    (void)user;
    return tb_text_make(buffer,
                        tb_fmt_buffer(buffer, capacity, column == 0 ? "line %zu" : "%zu", row));
}

/* The rows chosen are copied as lines, their cells between tabs, in the
 * order the table shows them, by tb_table_view_copy_rows() and by Control+C. */
TB_TEST(gui_tool, a_tables_chosen_rows_are_copied)
{
    gui_fixture fixture = {0};
    gui_fixture_open(&fixture, 1.0f);
    const tb_widget table =
        tb_table_view(tb_gui_root(fixture.gui),
                      TB_TEMPORARY(tb_table_view_desc,
                                   .source = {.row_count = lines_count, .cell_text = lines_cell},
                                   .selectmode = TB_LISTBOX_EXTENDED, .height = 8));

    TB_TEST_REQUIRE(tb_grid(table, NULL));
    (void)tb_table_view_add_column(table,
                                   TB_TEMPORARY(tb_table_view_column_desc, .heading = "Line"));
    (void)tb_table_view_add_column(table,
                                   TB_TEMPORARY(tb_table_view_column_desc, .heading = "Number"));
    gui_update(&fixture);
    /* Nothing chosen copies nothing, and leaves the clipboard alone. */
    tb_gui_set_clipboard(fixture.gui, TB_TEXT("before"));
    TB_TEST_EXPECT_UINT(tb_table_view_copy_rows(table), ==, 0);
    TB_TEST_EXPECT(tb_text_equal(tb_gui_clipboard(fixture.gui), TB_TEXT("before")));
    /* Chosen out of order, copied in the table's. */
    TB_TEST_REQUIRE(tb_table_view_select(table, 7, true));
    TB_TEST_REQUIRE(tb_table_view_select(table, 2, true));
    TB_TEST_EXPECT_UINT(tb_table_view_copy_rows(table), ==, 2);
    TB_TEST_EXPECT(tb_text_equal(tb_gui_clipboard(fixture.gui), TB_TEXT("line 2\t2\nline 7\t7\n")));
    /* Sorted the other way, they are copied the other way; by the key. */
    TB_TEST_REQUIRE(tb_table_view_sort(table, 1, true));
    TB_TEST_REQUIRE(tb_widget_focus(table));
    gui_key(&fixture, TB_KEY_C, TB_MODIFIER_CONTROL);
    TB_TEST_EXPECT(tb_text_equal(tb_gui_clipboard(fixture.gui), TB_TEXT("line 7\t7\nline 2\t2\n")));
    TB_TEST_EXPECT_UINT(tb_table_view_copy_rows(tb_gui_root(fixture.gui)), ==, 0);
    gui_fixture_close(&fixture);
}

/* ---------------------------------------------------------------------------
 * A tree filled an item at a time.
 * ------------------------------------------------------------------------- */

/* Ten thousand items added at the end of one parent are in the order they
 * were added, each linked to the last without a walk along the others. */
TB_TEST(gui_tool, a_tree_takes_ten_thousand_items_at_its_end)
{
    enum
    {
        MANY = 10000
    };
    gui_fixture fixture = {0};
    gui_fixture_open(&fixture, 1.0f);
    const tb_widget tree =
        tb_treeview(tb_gui_root(fixture.gui), TB_TEMPORARY(tb_treeview_desc, .height = 10));
    char name[32] = {0};
    tb_tree_item first = TB_TREE_ROOT;
    tb_tree_item last = TB_TREE_ROOT;
    tb_gui_stats stats = {0};

    TB_TEST_REQUIRE(tb_grid(tree, NULL));
    for (size_t index = 0; index < MANY; index++)
    {
        (void)tb_fmt_buffer(name, sizeof(name), "Item %zu", index);
        last = tb_treeview_insert(tree, TB_TREE_ROOT, SIZE_MAX,
                                  TB_TEMPORARY(tb_tree_item_desc, .text = name));
        first = index == 0 ? last : first;
    }
    gui_update(&fixture);
    TB_TEST_EXPECT_UINT(tb_treeview_index(tree, last), ==, MANY - 1);
    TB_TEST_EXPECT(tb_treeview_first_child(tree, TB_TREE_ROOT) == first);
    TB_TEST_EXPECT(tb_treeview_next_sibling(tree, last) == TB_TREE_ROOT);
    TB_TEST_EXPECT(tb_text_equal(tb_treeview_text(tree, last), TB_TEXT("Item 9999")));
    /* One in the middle, and one before the first, still go where asked. */
    const tb_tree_item middle = tb_treeview_insert(
        tree, TB_TREE_ROOT, 5, TB_TEMPORARY(tb_tree_item_desc, .text = "Middle"));
    const tb_tree_item front =
        tb_treeview_insert(tree, TB_TREE_ROOT, 0, TB_TEMPORARY(tb_tree_item_desc, .text = "Front"));
    TB_TEST_EXPECT_UINT(tb_treeview_index(tree, front), ==, 0);
    TB_TEST_EXPECT_UINT(tb_treeview_index(tree, middle), ==, 6);
    /* It draws the rows in view, and no more for being long. */
    gui_update(&fixture);
    tb_gui_stats_of(fixture.gui, &stats);
    TB_TEST_EXPECT_UINT(stats.commands, <, 80);
    gui_update(&fixture);
    tb_gui_stats_of(fixture.gui, &stats);
    TB_TEST_EXPECT_UINT(stats.allocations, ==, 0);
    gui_fixture_close(&fixture);
}

/* ---------------------------------------------------------------------------
 * The keyboard in a tool.
 * ------------------------------------------------------------------------- */

typedef struct tool_keys
{
    int deleted;
    int framed;
    bool takes_tab;
    int tabs;
} tool_keys;

static void on_delete(const tb_gui_event *event, void *user)
{
    tool_keys *const keys = (tool_keys *)user;

    (void)event;
    keys->deleted++;
}

static void on_frame(const tb_gui_event *event, void *user)
{
    tool_keys *const keys = (tool_keys *)user;

    (void)event;
    keys->framed++;
}

static void on_entry_key(const tb_gui_event *event, void *user)
{
    tool_keys *const keys = (tool_keys *)user;

    if (event->key == TB_KEY_TAB && keys->takes_tab)
    {
        keys->tabs++;
        tb_gui_accept_event(event);
    }
}

/* A menu bar whose Edit menu deletes with Del and frames with F, over a
 * widget the case makes. */
static tb_widget open_tool_menus(gui_fixture *fixture, tool_keys *keys)
{
    const tb_widget root = tb_gui_root(fixture->gui);
    const tb_widget bar = tb_menubar(root);
    const tb_widget edit = tb_menu(bar);

    (void)tb_menu_add(edit, TB_TEMPORARY(tb_menu_item_desc, .label = "&Delete",
                                         .accelerator = "Del", .command = on_delete, .user = keys));
    (void)tb_menu_add(edit, TB_TEMPORARY(tb_menu_item_desc, .label = "&Frame", .accelerator = "F",
                                         .command = on_frame, .user = keys));
    (void)tb_menubar_add(bar, "&Edit", edit);
    (void)tb_grid(bar, TB_TEMPORARY(tb_grid_options, .sticky = TB_STICKY_EW));
    return root;
}

/* A surface, a canvas or a list with the focus is not typed in: a key
 * without a chord that it does not use is a menu's accelerator. A field
 * keeps such keys, and so does a tree while an item is renamed in it. */
TB_TEST(gui_tool, a_widget_that_is_not_typed_in_leaves_plain_keys_to_the_menus)
{
    gui_fixture fixture = {0};
    gui_fixture_open(&fixture, 1.0f);
    tool_keys keys = {0};
    const tb_widget root = open_tool_menus(&fixture, &keys);
    const tb_widget surface =
        tb_surface(root, TB_TEMPORARY(tb_surface_desc, .width = 80.0f, .height = 40.0f));
    const tb_widget canvas = tb_canvas_widget(
        root, TB_TEMPORARY(tb_canvas_widget_desc, .width = 80.0f, .height = 40.0f));
    const tb_widget entry =
        tb_entry(root, TB_TEMPORARY(tb_entry_desc, .text = "name", .width = 10));
    const tb_widget tree =
        tb_treeview(root, TB_TEMPORARY(tb_treeview_desc, .height = 3, .editable = true));
    const tb_tree_item item = tb_treeview_insert(tree, TB_TREE_ROOT, SIZE_MAX,
                                                 TB_TEMPORARY(tb_tree_item_desc, .text = "Crate"));
    const tb_widget widgets[] = {surface, canvas, entry, tree};

    for (size_t index = 0; index < sizeof(widgets) / sizeof(widgets[0]); index++)
    {
        TB_TEST_REQUIRE(
            tb_grid(widgets[index], TB_TEMPORARY(tb_grid_options, .row = (int32_t)index + 1)));
    }
    gui_update(&fixture);
    /* In the scene and in a canvas, Del and F are the menu's. */
    gui_click(&fixture, gui_middle(tb_widget_rect(surface)));
    gui_key(&fixture, TB_KEY_DELETE, 0);
    gui_key(&fixture, TB_KEY_F, 0);
    TB_TEST_EXPECT_INT(keys.deleted, ==, 1);
    TB_TEST_EXPECT_INT(keys.framed, ==, 1);
    gui_click(&fixture, gui_middle(tb_widget_rect(canvas)));
    gui_key(&fixture, TB_KEY_DELETE, 0);
    TB_TEST_EXPECT_INT(keys.deleted, ==, 2);
    /* In a field, they are the field's. */
    gui_click(&fixture, gui_middle(tb_widget_rect(entry)));
    gui_key(&fixture, TB_KEY_HOME, 0);
    gui_key(&fixture, TB_KEY_DELETE, 0);
    gui_key(&fixture, TB_KEY_F, 0);
    TB_TEST_EXPECT_INT(keys.deleted, ==, 2);
    TB_TEST_EXPECT_INT(keys.framed, ==, 1);
    /* In a tree, they are the menu's, until an item is renamed. */
    TB_TEST_REQUIRE(tb_widget_focus(tree));
    TB_TEST_REQUIRE(tb_treeview_set_focus_item(tree, item));
    gui_update(&fixture);
    gui_key(&fixture, TB_KEY_DELETE, 0);
    gui_key(&fixture, TB_KEY_F, 0);
    TB_TEST_EXPECT_INT(keys.deleted, ==, 3);
    TB_TEST_EXPECT_INT(keys.framed, ==, 2);
    TB_TEST_REQUIRE(tb_treeview_edit(tree, item));
    gui_update(&fixture);
    gui_key(&fixture, TB_KEY_F, 0);
    gui_key(&fixture, TB_KEY_DELETE, 0);
    TB_TEST_EXPECT_INT(keys.deleted, ==, 3);
    TB_TEST_EXPECT_INT(keys.framed, ==, 2);
    gui_fixture_close(&fixture);
}

/* Tab is offered to the bindings of the widget with the focus before it
 * moves the focus: a command line that completes a word with it keeps the
 * focus, and one that does not use it lets it go. */
TB_TEST(gui_tool, a_binding_may_use_tab_before_it_moves_the_focus)
{
    gui_fixture fixture = {0};
    gui_fixture_open(&fixture, 1.0f);
    tool_keys keys = {.takes_tab = true};
    tb_gui_stats stats = {0};
    const tb_widget root = tb_gui_root(fixture.gui);
    const tb_widget line = tb_entry(root, TB_TEMPORARY(tb_entry_desc, .width = 10));
    const tb_widget other = tb_entry(root, TB_TEMPORARY(tb_entry_desc, .width = 10));

    TB_TEST_REQUIRE(tb_grid(line, NULL));
    TB_TEST_REQUIRE(tb_grid(other, TB_TEMPORARY(tb_grid_options, .row = 1)));
    TB_TEST_REQUIRE(tb_bind(line, TB_GUI_EVENT_KEY, on_entry_key, &keys));
    gui_update(&fixture);
    TB_TEST_REQUIRE(tb_widget_focus(line));
    gui_update(&fixture);
    gui_key(&fixture, TB_KEY_TAB, 0);
    tb_gui_stats_of(fixture.gui, &stats);
    TB_TEST_EXPECT_INT(keys.tabs, ==, 1);
    TB_TEST_EXPECT(tb_widget_equal(stats.focus, line));
    /* Not used, it moves the focus as it always did. */
    keys.takes_tab = false;
    gui_key(&fixture, TB_KEY_TAB, 0);
    tb_gui_stats_of(fixture.gui, &stats);
    TB_TEST_EXPECT_INT(keys.tabs, ==, 1);
    TB_TEST_EXPECT(tb_widget_equal(stats.focus, other));
    gui_fixture_close(&fixture);
}
