/* The kinds an application's windows are made of: separators, labeled
 * frames, switches, segmented controls, surfaces, and the bars: what they
 * measure, how the mouse and the keys use them, their variables, and what
 * they draw. */
#include "badger/test.h"
#include "gui_fixture.h"

#include "badger/renderer.h"

/* Times a command was called, and the last event's kind. */
typedef struct calls
{
    int count;
    tb_gui_event_kind kind;
} calls;

static void count_call(const tb_gui_event *event, void *user)
{
    calls *const record = user;

    record->count++;
    record->kind = event->kind;
}

static void place(gui_fixture *fixture, tb_widget widget, int32_t row, uint32_t sticky)
{
    TB_TEST_REQUIRE(tb_grid(widget, &(tb_grid_options){.row = row, .sticky = sticky}));
    gui_update(fixture);
}

/* How many of the GUI's draw commands are of a widget. */
static size_t commands_of(const gui_fixture *fixture)
{
    size_t count = 0;

    (void)tb_gui_commands(fixture->gui, &count);
    return count;
}

/* A separator wants only its thickness, and runs the length of its cell. */
TB_TEST(gui_controls, a_separator_is_a_line_along_its_cell)
{
    gui_fixture fixture = {0};
    gui_fixture_open(&fixture, 1.0f);
    const tb_widget root = tb_gui_root(fixture.gui);
    const tb_widget across = tb_separator(root, NULL);
    const tb_widget down =
        tb_separator(root, &(tb_separator_desc){.orient = TB_GUI_ORIENT_VERTICAL});
    tb_gui_value orient = {0};

    TB_TEST_REQUIRE(tb_grid_column_configure(root, 0, &(tb_grid_track){.weight = 1.0f}));
    TB_TEST_REQUIRE(tb_grid_row_configure(root, 1, &(tb_grid_track){.weight = 1.0f}));
    place(&fixture, across, 0, TB_STICKY_EW);
    place(&fixture, down, 1, TB_STICKY_NS);
    TB_TEST_EXPECT_FLOAT(tb_widget_natural_size(across).x, ==, 0.0f);
    TB_TEST_EXPECT(tb_widget_natural_size(across).y > 0.0f);
    TB_TEST_EXPECT(tb_widget_natural_size(down).x > 0.0f);
    TB_TEST_EXPECT_FLOAT(tb_widget_natural_size(down).y, ==, 0.0f);
    TB_TEST_EXPECT_FLOAT(tb_widget_rect(across).width, ==, GUI_WIDTH);
    TB_TEST_EXPECT(tb_widget_rect(down).height > 100.0f);
    TB_TEST_REQUIRE(tb_widget_get(down, "orient", &orient));
    TB_TEST_EXPECT_INT(orient.integer, ==, TB_GUI_ORIENT_VERTICAL);
    TB_TEST_EXPECT(tb_widget_class_of(across) == tb_separator_class());
    TB_TEST_EXPECT(tb_gui_find_class(fixture.gui, "separator") == tb_separator_class());
    gui_fixture_close(&fixture);
}

/* A labeled frame's children are below its title and inside its box, and
 * it is at least as wide as its title. */
TB_TEST(gui_controls, a_labeled_frame_holds_its_children_under_its_title)
{
    gui_fixture fixture = {0};
    gui_fixture_open(&fixture, 1.0f);
    const tb_widget root = tb_gui_root(fixture.gui);
    const tb_widget titled =
        tb_labelframe(root, &(tb_labelframe_desc){.text = "A title wider than its box"});
    const tb_widget plain = tb_labelframe(root, NULL);
    const tb_widget in_titled = gui_box(titled, 20.0f, 10.0f);
    const tb_widget in_plain = gui_box(plain, 20.0f, 10.0f);

    place(&fixture, titled, 0, TB_STICKY_W);
    place(&fixture, plain, 1, TB_STICKY_W);
    place(&fixture, in_titled, 0, 0);
    place(&fixture, in_plain, 0, 0);
    const tb_canvas_rect with_title = tb_widget_rect(titled);
    const tb_canvas_rect without = tb_widget_rect(plain);
    const float above_titled = tb_widget_rect(in_titled).y - with_title.y;
    const float above_plain = tb_widget_rect(in_plain).y - without.y;

    /* The title takes room above the box, and widens it. */
    TB_TEST_EXPECT(above_titled > above_plain);
    TB_TEST_EXPECT(with_title.width > without.width);
    TB_TEST_EXPECT(with_title.height > without.height);
    TB_TEST_EXPECT(tb_widget_rect(in_plain).x > without.x);
    TB_TEST_EXPECT(tb_text_equal(tb_widget_text(titled), TB_TEXT("A title wider than its box")));
    /* A negative padding is refused. */
    TB_TEST_EXPECT(
        !tb_widget_set(plain, "padding", &(tb_gui_value){TB_GUI_TYPE_FLOAT, {.number = -1.0f}}));
    TB_TEST_EXPECT(tb_gui_find_class(fixture.gui, "labelframe") == tb_labelframe_class());
    gui_fixture_close(&fixture);
}

/* A switch is a check button by another look: a click, Space and invoking
 * turn it, and it sets its variable by its values. */
TB_TEST(gui_controls, a_switch_turns_its_variable_as_a_check_button_does)
{
    gui_fixture fixture = {0};
    gui_fixture_open(&fixture, 1.0f);
    const tb_widget root = tb_gui_root(fixture.gui);
    const tb_var appearance = tb_var_string(fixture.gui, "light");
    calls command = {0};
    const tb_widget toggle = tb_switch(root, &(tb_switch_desc){.text = "Dark",
                                                               .variable = appearance,
                                                               .on_value = "dark",
                                                               .off_value = "light",
                                                               .command = count_call,
                                                               .user = &command});
    const tb_widget check = tb_checkbutton(root, &(tb_checkbutton_desc){.text = "Dark"});
    tb_gui_value selected = {0};

    place(&fixture, toggle, 0, TB_STICKY_W);
    place(&fixture, check, 1, TB_STICKY_W);
    /* Its track is longer than a check button's box. */
    TB_TEST_EXPECT(tb_widget_natural_size(toggle).x > tb_widget_natural_size(check).x);
    gui_click(&fixture, gui_middle(tb_widget_rect(toggle)));
    TB_TEST_EXPECT(tb_text_equal(tb_var_get_text(appearance), TB_TEXT("dark")));
    TB_TEST_EXPECT_INT(command.count, ==, 1);
    TB_TEST_EXPECT_UINT(command.kind, ==, TB_GUI_EVENT_CHANGED);
    TB_TEST_REQUIRE(tb_widget_focus(toggle));
    gui_key(&fixture, TB_KEY_SPACE, 0);
    TB_TEST_EXPECT(tb_text_equal(tb_var_get_text(appearance), TB_TEXT("light")));
    TB_TEST_REQUIRE(tb_widget_invoke(toggle));
    gui_update(&fixture);
    TB_TEST_REQUIRE(tb_widget_get(toggle, "selected", &selected));
    TB_TEST_EXPECT(selected.boolean);
    /* A program that sets the variable turns it without a command. */
    TB_TEST_REQUIRE(tb_var_set_text(appearance, "light"));
    gui_update(&fixture);
    TB_TEST_REQUIRE(tb_widget_get(toggle, "selected", &selected));
    TB_TEST_EXPECT(!selected.boolean);
    TB_TEST_EXPECT_INT(command.count, ==, 3);
    TB_TEST_EXPECT(tb_gui_find_class(fixture.gui, "switch") == tb_switch_class());
    gui_fixture_close(&fixture);
}

/* A segmented control's segments are of one width; a press chooses the one
 * under the mouse, and the arrows, Home and End the ones beside. */
TB_TEST(gui_controls, a_segmented_control_chooses_one_of_its_values)
{
    gui_fixture fixture = {0};
    gui_fixture_open(&fixture, 1.0f);
    const tb_widget root = tb_gui_root(fixture.gui);
    calls command = {0};
    const tb_widget control = tb_segmented(root, &(tb_segmented_desc){.values = "Day\nWeek\nMonth",
                                                                      .current = 1,
                                                                      .command = count_call,
                                                                      .user = &command});

    place(&fixture, control, 0, TB_STICKY_W);
    const tb_canvas_rect rect = tb_widget_rect(control);
    const float third = rect.width / 3.0f;

    TB_TEST_EXPECT_UINT(tb_segmented_current(control), ==, 1);
    gui_click(&fixture, (tb_vec2){rect.x + third * 2.5f, rect.y + rect.height * 0.5f});
    TB_TEST_EXPECT_UINT(tb_segmented_current(control), ==, 2);
    TB_TEST_EXPECT_INT(command.count, ==, 1);
    TB_TEST_EXPECT_UINT(command.kind, ==, TB_GUI_EVENT_CHANGED);
    /* A press on the segment chosen changes nothing. */
    gui_click(&fixture, (tb_vec2){rect.x + third * 2.5f, rect.y + rect.height * 0.5f});
    TB_TEST_EXPECT_INT(command.count, ==, 1);
    TB_TEST_REQUIRE(tb_widget_focus(control));
    gui_key(&fixture, TB_KEY_LEFT, 0);
    TB_TEST_EXPECT_UINT(tb_segmented_current(control), ==, 1);
    gui_key(&fixture, TB_KEY_HOME, 0);
    TB_TEST_EXPECT_UINT(tb_segmented_current(control), ==, 0);
    /* Past the first, the choice stays. */
    gui_key(&fixture, TB_KEY_LEFT, 0);
    TB_TEST_EXPECT_UINT(tb_segmented_current(control), ==, 0);
    gui_key(&fixture, TB_KEY_END, 0);
    TB_TEST_EXPECT_UINT(tb_segmented_current(control), ==, 2);
    TB_TEST_EXPECT_INT(command.count, ==, 4);
    /* A program chooses without a command, and not past the segments. */
    TB_TEST_EXPECT(tb_segmented_select(control, 0));
    TB_TEST_EXPECT(!tb_segmented_select(control, 3));
    TB_TEST_EXPECT_UINT(tb_segmented_current(control), ==, 0);
    TB_TEST_EXPECT_INT(command.count, ==, 4);
    TB_TEST_EXPECT_UINT(tb_segmented_current(root), ==, SIZE_MAX);
    gui_fixture_close(&fixture);
}

/* A text variable holds the chosen segment's text, any other its index. */
TB_TEST(gui_controls, a_segmented_control_follows_its_variable)
{
    gui_fixture fixture = {0};
    gui_fixture_open(&fixture, 1.0f);
    const tb_widget root = tb_gui_root(fixture.gui);
    const tb_var named = tb_var_string(fixture.gui, "Week");
    const tb_var numbered = tb_var_int(fixture.gui, 2);
    const tb_widget by_name =
        tb_segmented(root, &(tb_segmented_desc){.values = "Day\nWeek\nMonth", .variable = named});
    const tb_widget by_index = tb_segmented(
        root, &(tb_segmented_desc){.values = "Day\nWeek\nMonth", .variable = numbered});

    place(&fixture, by_name, 0, TB_STICKY_W);
    place(&fixture, by_index, 1, TB_STICKY_W);
    TB_TEST_EXPECT_UINT(tb_segmented_current(by_name), ==, 1);
    TB_TEST_EXPECT_UINT(tb_segmented_current(by_index), ==, 2);
    const tb_canvas_rect rect = tb_widget_rect(by_name);
    gui_click(&fixture, (tb_vec2){rect.x + 2.0f, rect.y + rect.height * 0.5f});
    TB_TEST_EXPECT(tb_text_equal(tb_var_get_text(named), TB_TEXT("Day")));
    TB_TEST_REQUIRE(tb_var_set_int(numbered, 0));
    TB_TEST_EXPECT_UINT(tb_segmented_current(by_index), ==, 0);
    /* A value that is none of its segments' chooses none. */
    TB_TEST_REQUIRE(tb_var_set_text(named, "Year"));
    TB_TEST_EXPECT_UINT(tb_segmented_current(by_name), ==, SIZE_MAX);
    gui_fixture_close(&fixture);
}

/* A surface is as large as its cell, draws no ground of its own, and turns
 * points of the GUI into points of its picture. */
TB_TEST(gui_controls, a_surface_maps_the_gui_to_its_picture)
{
    gui_fixture fixture = {0};
    gui_fixture_open(&fixture, 1.0f);
    const tb_widget root = tb_gui_root(fixture.gui);
    const tb_widget side = gui_box(root, 200.0f, 10.0f);
    const tb_widget surface = tb_surface(root, NULL);

    TB_TEST_REQUIRE(tb_grid_column_configure(root, 1, &(tb_grid_track){.weight = 1.0f}));
    TB_TEST_REQUIRE(tb_grid_row_configure(root, 0, &(tb_grid_track){.weight = 1.0f}));
    TB_TEST_REQUIRE(tb_grid(side, &(tb_grid_options){.sticky = TB_STICKY_NS}));
    TB_TEST_REQUIRE(tb_grid(surface, &(tb_grid_options){.column = 1, .sticky = TB_STICKY_NSEW}));
    gui_update(&fixture);
    const tb_canvas_rect rect = tb_widget_rect(surface);
    tb_vec2 point = tb_surface_point(surface, (tb_vec2){rect.x, rect.y});

    TB_TEST_EXPECT_FLOAT(rect.x, ==, 200.0f);
    TB_TEST_EXPECT_FLOAT(rect.width, ==, GUI_WIDTH - 200.0f);
    TB_TEST_EXPECT_FLOAT(rect.height, ==, GUI_HEIGHT);
    TB_TEST_EXPECT_FLOAT_NEAR(tb_surface_aspect(surface), 600.0f / 600.0f, 1e-5f);
    /* Its top left is the picture's (-1, 1), its middle (0, 0), and its
     * bottom right (1, -1). */
    TB_TEST_EXPECT_FLOAT_NEAR(point.x, -1.0f, 1e-5f);
    TB_TEST_EXPECT_FLOAT_NEAR(point.y, 1.0f, 1e-5f);
    point = tb_surface_point(surface, gui_middle(rect));
    TB_TEST_EXPECT_FLOAT_NEAR(point.x, 0.0f, 1e-5f);
    TB_TEST_EXPECT_FLOAT_NEAR(point.y, 0.0f, 1e-5f);
    point = tb_surface_point(surface, (tb_vec2){rect.x + rect.width, rect.y + rect.height});
    TB_TEST_EXPECT_FLOAT_NEAR(point.x, 1.0f, 1e-5f);
    TB_TEST_EXPECT_FLOAT_NEAR(point.y, -1.0f, 1e-5f);
    /* It takes the mouse, and the focus on a click, for its bindings. */
    gui_click(&fixture, gui_middle(rect));
    TB_TEST_EXPECT(tb_gui_wants_mouse(fixture.gui));
    TB_TEST_EXPECT((tb_widget_state(surface) & TB_WIDGET_FOCUSED) != 0);
    /* One of no size is the whole picture's middle, of a square. */
    TB_TEST_EXPECT_FLOAT(tb_surface_aspect(tb_surface(root, NULL)), ==, 1.0f);
    TB_TEST_EXPECT(tb_gui_find_class(fixture.gui, "surface") == tb_surface_class());
    gui_fixture_close(&fixture);
}

/* Tool bars and status bars are frames with a ground, of their classes. */
TB_TEST(gui_controls, bars_are_frames_of_their_style_classes)
{
    gui_fixture fixture = {0};
    gui_fixture_open(&fixture, 1.0f);
    const tb_widget root = tb_gui_root(fixture.gui);
    const tb_widget tools = tb_toolbar(root);
    const tb_widget status = tb_statusbar(root);
    tb_gui_value background = {0};

    place(&fixture, tools, 0, TB_STICKY_EW);
    place(&fixture, status, 1, TB_STICKY_EW);
    TB_TEST_EXPECT(tb_widget_class_of(tools) == tb_frame_class());
    TB_TEST_EXPECT(tb_text_equal(tb_widget_style(tools), TB_TEXT("Toolbar.Frame")));
    TB_TEST_EXPECT(tb_text_equal(tb_widget_style(status), TB_TEXT("Statusbar.Frame")));
    TB_TEST_REQUIRE(tb_widget_get(tools, "background", &background));
    TB_TEST_EXPECT(background.boolean);
    /* Their grounds are drawn: a bar with nothing in it still has padding. */
    TB_TEST_EXPECT(tb_widget_rect(tools).height > 0.0f);
    TB_TEST_EXPECT(commands_of(&fixture) >= 2);
    gui_fixture_close(&fixture);
}

/* Every new kind draws by a style every theme gives: nothing is drawn by
 * values no theme has. */
TB_TEST(gui_controls, the_default_theme_styles_every_new_kind)
{
    gui_fixture fixture = {0};
    gui_fixture_open(&fixture, 1.0f);
    const tb_widget root = tb_gui_root(fixture.gui);
    const tb_widget toggle = tb_switch(root, NULL);
    const tb_widget control = tb_segmented(root, &(tb_segmented_desc){.values = "A\nB"});
    const tb_widget group = tb_labelframe(root, &(tb_labelframe_desc){.text = "Group"});
    const tb_widget line = tb_separator(root, NULL);
    const tb_widget surface = tb_surface(root, NULL);

    TB_TEST_EXPECT(tb_style_of(toggle)->background.w > 0.0f);
    TB_TEST_EXPECT(tb_style_of(control)->background.w > 0.0f);
    TB_TEST_EXPECT(tb_style_of(control)->padding.left > 0.0f);
    TB_TEST_EXPECT(tb_style_of(group)->border_width > 0.0f);
    TB_TEST_EXPECT(tb_style_of(line)->background.w > 0.0f);
    TB_TEST_EXPECT(tb_style_of(surface)->border_width > 0.0f);
    /* A surface has no ground, which would cover its scene. */
    TB_TEST_EXPECT_FLOAT(tb_style_of(surface)->background.w, ==, 0.0f);
    TB_TEST_REQUIRE(tb_style_find(tb_style_of(control), "selected_background") != NULL);
    TB_TEST_REQUIRE(tb_style_find(tb_style_of(group), "label_color") != NULL);
    gui_fixture_close(&fixture);
}
