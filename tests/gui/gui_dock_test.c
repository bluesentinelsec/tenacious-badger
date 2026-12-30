/* The dock: panels placed by the program, on sides, as tabs and floating;
 * rearranged by the mouse on each mark a drag may be dropped on, among a
 * group's tabs, and to float; floating groups moved, resized, raised and
 * docked again; sashes dragged; panels closed and shown where they were;
 * the tabs walked by the keys; and a dock at rest, which allocates nothing.
 * Workspace files are in gui_dock_file_test.c. */
#include "badger/test.h"
#include "gui_fixture.h"

#include "badger/memory.h"
#include "badger/stream.h"

#include <math.h>
#include <stddef.h>
#include <stdint.h>

/* The marks a drag is dropped on: how far a group's side marks are from
 * its middle, and the dock's own from its edges, to their middles. */
#define MARK_STEP 40.0f
#define EDGE_MARK 27.0f

typedef struct dock_case
{
    gui_fixture fixture;
    tb_widget dock;
    int commands; /* times its user changed the arrangement */
} dock_case;

static void count_command(const tb_gui_event *event, void *user)
{
    dock_case *const made = (dock_case *)user;

    (void)event;
    made->commands++;
}

/* A dock over the whole GUI, 800 by 600 units. */
static void open_dock(dock_case *made)
{
    *made = TB_LITERAL(dock_case) TB_ZERO;
    gui_fixture_open(&made->fixture, 1.0f);
    const tb_widget root = tb_gui_root(made->fixture.gui);
    TB_TEST_REQUIRE(tb_grid_row_configure(root, 0, TB_TEMPORARY(tb_grid_track, .weight = 1.0f)));
    TB_TEST_REQUIRE(tb_grid_column_configure(root, 0, TB_TEMPORARY(tb_grid_track, .weight = 1.0f)));
    made->dock = tb_dock(root, TB_TEMPORARY(tb_dock_desc, .command = count_command, .user = made));
    TB_TEST_REQUIRE(tb_grid(made->dock, TB_TEMPORARY(tb_grid_options, .sticky = TB_STICKY_NSEW)));
    gui_update(&made->fixture);
}

static void close_dock(dock_case *made)
{
    gui_fixture_close(&made->fixture);
}

static tb_widget add_panel(dock_case *made, const char *id, const char *beside, tb_dock_side side,
                           float share)
{
    const tb_widget panel = gui_box(made->dock, 20.0f, 20.0f);

    TB_TEST_REQUIRE(tb_dock_add(made->dock, panel,
                                TB_TEMPORARY(tb_dock_panel_desc, .id = id, .closable = true,
                                             .beside = beside, .side = side, .share = share)));
    gui_update(&made->fixture);
    return panel;
}

static tb_dock_panel_info info_of(dock_case *made, const char *id)
{
    tb_dock_panel_info info = {0};

    gui_update(&made->fixture);
    TB_TEST_REQUIRE(tb_dock_panel_find(made->dock, id, &info));
    return info;
}

/* Scene in the middle, an outliner at the left, an inspector at the right,
 * and a console under the scene. */
static void four_panels(dock_case *made)
{
    (void)add_panel(made, "scene", NULL, TB_DOCK_TAB, 0.0f);
    (void)add_panel(made, "outliner", NULL, TB_DOCK_LEFT, 0.25f);
    (void)add_panel(made, "inspector", NULL, TB_DOCK_RIGHT, 0.25f);
    (void)add_panel(made, "console", "scene", TB_DOCK_BOTTOM, 0.3f);
}

/* Drag from a point to another, in steps, and let go there. */
static void drag_to(dock_case *made, tb_vec2 from, tb_vec2 to)
{
    gui_move(&made->fixture, from.x, from.y);
    gui_press(&made->fixture, TB_MOUSE_BUTTON_LEFT);
    for (int step = 1; step <= 4; step++)
    {
        const float part = (float)step / 4.0f;
        gui_move(&made->fixture, from.x + (to.x - from.x) * part, from.y + (to.y - from.y) * part);
    }
    gui_release(&made->fixture, TB_MOUSE_BUTTON_LEFT);
    gui_update(&made->fixture);
}

/* A mark of a group: its middle for tabs, beside it for a side. */
static tb_vec2 mark_of(tb_canvas_rect rect, tb_dock_side side)
{
    tb_vec2 middle = gui_middle(rect);

    middle.x += side == TB_DOCK_RIGHT ? MARK_STEP : (side == TB_DOCK_LEFT ? -MARK_STEP : 0.0f);
    middle.y += side == TB_DOCK_BOTTOM ? MARK_STEP : (side == TB_DOCK_TOP ? -MARK_STEP : 0.0f);
    return middle;
}

static void expect_near(float actual, float expected)
{
    TB_TEST_EXPECT_FLOAT_NEAR(actual, expected, 1.5);
}

/* ---------------------------------------------------------------------------
 * Placed by the program.
 * ------------------------------------------------------------------------- */

/* The first panel fills the dock, under its tab; a dock with none is as
 * small as it is asked to be. */
TB_TEST(gui_dock, the_first_panel_fills_the_dock_under_its_tab)
{
    dock_case made = TB_ZERO;

    open_dock(&made);
    TB_TEST_EXPECT_UINT(tb_dock_panel_count(made.dock), ==, 0);
    const tb_widget scene = add_panel(&made, "scene", NULL, TB_DOCK_TAB, 0.0f);
    const tb_dock_panel_info info = info_of(&made, "scene");

    TB_TEST_EXPECT_UINT(tb_dock_panel_count(made.dock), ==, 1);
    TB_TEST_EXPECT_STRING(info.id, ==, "scene");
    TB_TEST_EXPECT_STRING(info.title, ==, "scene");
    TB_TEST_EXPECT(tb_widget_equal(info.widget, scene));
    TB_TEST_EXPECT_UINT(info.state, ==, TB_DOCK_PANEL_DOCKED);
    TB_TEST_EXPECT(info.selected);
    TB_TEST_EXPECT_UINT(info.tab, ==, 0);
    expect_near(info.rect.x, 0.0f);
    expect_near(info.rect.width, GUI_WIDTH);
    expect_near(info.rect.height, GUI_HEIGHT);
    /* The panel is under the tabs, and as wide as its group. */
    const tb_canvas_rect panel = tb_widget_rect(scene);
    expect_near(panel.y, info.tab_rect.y + info.tab_rect.height);
    expect_near(panel.width, GUI_WIDTH);
    expect_near(panel.y + panel.height, GUI_HEIGHT);
    TB_TEST_EXPECT(info.tab_rect.width > 0.0f);
    TB_TEST_EXPECT(info.close_rect.width > 0.0f);
    TB_TEST_EXPECT(tb_widget_class_of(made.dock) == tb_dock_class());
    close_dock(&made);
}

/* Panels put on sides split the dock, or a panel's group, by their shares. */
TB_TEST(gui_dock, panels_put_on_sides_split_the_room_by_their_shares)
{
    dock_case made = TB_ZERO;

    open_dock(&made);
    four_panels(&made);
    const tb_dock_panel_info scene = info_of(&made, "scene");
    const tb_dock_panel_info outliner = info_of(&made, "outliner");
    const tb_dock_panel_info inspector = info_of(&made, "inspector");
    const tb_dock_panel_info console = info_of(&made, "console");
    const float sash = scene.rect.x - (outliner.rect.x + outliner.rect.width);

    TB_TEST_EXPECT(sash > 0.0f);
    /* The inspector a quarter of the dock; the outliner, which had a
     * quarter before it came, a quarter of what the inspector left. */
    const float left = (GUI_WIDTH - sash) * 0.75f;
    expect_near(outliner.rect.x, 0.0f);
    expect_near(outliner.rect.width, (left - sash) * 0.25f);
    expect_near(outliner.rect.height, GUI_HEIGHT);
    expect_near(inspector.rect.x + inspector.rect.width, GUI_WIDTH);
    expect_near(inspector.rect.width, (GUI_WIDTH - sash) * 0.25f);
    /* The console under the scene, three tenths of their column. */
    expect_near(console.rect.x, scene.rect.x);
    expect_near(console.rect.width, scene.rect.width);
    expect_near(console.rect.y + console.rect.height, GUI_HEIGHT);
    expect_near(console.rect.height, (GUI_HEIGHT - sash) * 0.3f);
    expect_near(scene.rect.y, 0.0f);
    expect_near(console.rect.y - (scene.rect.y + scene.rect.height), sash);
    /* Each in a group of its own. */
    TB_TEST_EXPECT_UINT(scene.group, !=, outliner.group);
    TB_TEST_EXPECT_UINT(scene.group, !=, console.group);
    close_dock(&made);
}

/* A panel put among another's tabs shares its group, and is the one shown. */
TB_TEST(gui_dock, a_panel_put_among_tabs_is_shown_and_hides_the_others)
{
    dock_case made = TB_ZERO;

    open_dock(&made);
    four_panels(&made);
    const tb_widget assets = add_panel(&made, "assets", "console", TB_DOCK_TAB, 0.0f);
    tb_dock_panel_info console = info_of(&made, "console");
    tb_dock_panel_info shown = info_of(&made, "assets");

    TB_TEST_EXPECT_UINT(shown.group, ==, console.group);
    TB_TEST_EXPECT_UINT(shown.tab, ==, 1);
    TB_TEST_EXPECT(shown.selected);
    TB_TEST_EXPECT(!console.selected);
    TB_TEST_EXPECT(tb_widget_visible(assets));
    TB_TEST_EXPECT(!tb_widget_visible(console.widget));
    /* Its tab is right of the console's. */
    expect_near(shown.tab_rect.x, console.tab_rect.x + console.tab_rect.width);

    TB_TEST_EXPECT(tb_dock_select(made.dock, "console"));
    console = info_of(&made, "console");
    shown = info_of(&made, "assets");
    TB_TEST_EXPECT(console.selected);
    TB_TEST_EXPECT(tb_widget_visible(console.widget));
    TB_TEST_EXPECT(!tb_widget_visible(assets));
    /* A panel with no place named joins the group with the most room. */
    (void)add_panel(&made, "notes", NULL, TB_DOCK_TAB, 0.0f);
    TB_TEST_EXPECT_UINT(info_of(&made, "notes").group, ==, info_of(&made, "scene").group);
    /* Placed among tabs it is in already, it is chosen. */
    TB_TEST_EXPECT(tb_dock_place(made.dock, "scene", "notes", TB_DOCK_TAB, 0.0f));
    TB_TEST_EXPECT(info_of(&made, "scene").selected);
    TB_TEST_EXPECT(tb_dock_set_title(made.dock, "notes", "Notes for the level"));
    TB_TEST_EXPECT_STRING(info_of(&made, "notes").title, ==, "Notes for the level");
    /* Selecting by the program is no change of the user's. */
    TB_TEST_EXPECT_INT(made.commands, ==, 0);
    close_dock(&made);
}

/* What cannot be placed is refused, and nothing changes. */
TB_TEST(gui_dock, what_cannot_be_placed_is_refused)
{
    dock_case made = TB_ZERO;
    tb_dock_panel_info info = {0};

    open_dock(&made);
    four_panels(&made);
    const uint64_t revision = tb_dock_revision(made.dock);
    const tb_widget stray = gui_box(tb_gui_root(made.fixture.gui), 5.0f, 5.0f);
    const tb_widget child = gui_box(made.dock, 5.0f, 5.0f);

    /* Not its child; no id; an id taken; a panel already. */
    TB_TEST_EXPECT(!tb_dock_add(made.dock, stray, TB_TEMPORARY(tb_dock_panel_desc, .id = "stray")));
    TB_TEST_EXPECT(!tb_dock_add(made.dock, child, TB_TEMPORARY(tb_dock_panel_desc, .id = "")));
    TB_TEST_EXPECT(
        !tb_dock_add(made.dock, child, TB_TEMPORARY(tb_dock_panel_desc, .id = "two\nlines")));
    TB_TEST_EXPECT(!tb_dock_add(made.dock, child, TB_TEMPORARY(tb_dock_panel_desc, .id = "scene")));
    TB_TEST_EXPECT(!tb_dock_add(made.dock, info_of(&made, "scene").widget,
                                TB_TEMPORARY(tb_dock_panel_desc, .id = "again")));
    /* Beside a panel there is not, and a share that is no number: it is
     * left no panel. */
    TB_TEST_EXPECT(!tb_dock_add(
        made.dock, child, TB_TEMPORARY(tb_dock_panel_desc, .id = "new", .beside = "nothing")));
    TB_TEST_EXPECT(!tb_dock_add(made.dock, child,
                                TB_TEMPORARY(tb_dock_panel_desc, .id = "new", .share = NAN)));
    TB_TEST_EXPECT(!tb_dock_panel_find(made.dock, "new", &info));
    TB_TEST_EXPECT_UINT(tb_dock_panel_count(made.dock), ==, 4);

    TB_TEST_EXPECT(!tb_dock_place(made.dock, "nothing", NULL, TB_DOCK_LEFT, 0.0f));
    TB_TEST_EXPECT(!tb_dock_place(made.dock, "scene", "scene", TB_DOCK_LEFT, 0.0f));
    TB_TEST_EXPECT(!tb_dock_place(made.dock, "scene", "console", (tb_dock_side)99, 0.0f));
    TB_TEST_EXPECT(!tb_dock_place(made.dock, "scene", "console", TB_DOCK_LEFT, -1.0f));
    TB_TEST_EXPECT(
        !tb_dock_float(made.dock, "scene", TB_LITERAL(tb_canvas_rect){NAN, 0.0f, 1.0f, 1.0f}));
    TB_TEST_EXPECT(!tb_dock_float(made.dock, "nothing", TB_LITERAL(tb_canvas_rect){0}));
    /* Beside a closed panel, and on a side of a floating group. */
    TB_TEST_EXPECT(tb_dock_close(made.dock, "console"));
    TB_TEST_EXPECT(!tb_dock_place(made.dock, "scene", "console", TB_DOCK_LEFT, 0.0f));
    TB_TEST_EXPECT(!tb_dock_select(made.dock, "console"));
    TB_TEST_EXPECT(tb_dock_float(made.dock, "inspector", TB_LITERAL(tb_canvas_rect){0}));
    TB_TEST_EXPECT(!tb_dock_place(made.dock, "scene", "inspector", TB_DOCK_LEFT, 0.0f));
    TB_TEST_EXPECT(revision < tb_dock_revision(made.dock));

    TB_TEST_EXPECT(!tb_dock_close(made.dock, "nothing"));
    TB_TEST_EXPECT(!tb_dock_show(made.dock, "nothing"));
    TB_TEST_EXPECT(!tb_dock_select(made.dock, "nothing"));
    TB_TEST_EXPECT(!tb_dock_remove(made.dock, "nothing"));
    TB_TEST_EXPECT(!tb_dock_set_title(made.dock, "nothing", "x"));
    TB_TEST_EXPECT(!tb_dock_panel_at(made.dock, 99, &info));
    /* Another kind of widget is no dock. */
    TB_TEST_EXPECT(!tb_dock_add(child, child, TB_TEMPORARY(tb_dock_panel_desc, .id = "x")));
    TB_TEST_EXPECT(!tb_dock_place(child, "scene", NULL, TB_DOCK_LEFT, 0.0f));
    TB_TEST_EXPECT(!tb_dock_float(child, "scene", TB_LITERAL(tb_canvas_rect){0}));
    TB_TEST_EXPECT(!tb_dock_close(child, "scene"));
    TB_TEST_EXPECT(!tb_dock_show(child, "scene"));
    TB_TEST_EXPECT(!tb_dock_select(child, "scene"));
    TB_TEST_EXPECT(!tb_dock_remove(child, "scene"));
    TB_TEST_EXPECT(!tb_dock_set_title(child, "scene", "x"));
    TB_TEST_EXPECT(!tb_dock_panel_find(child, "scene", &info));
    TB_TEST_EXPECT_UINT(tb_dock_panel_count(child), ==, 0);
    TB_TEST_EXPECT_UINT(tb_dock_revision(child), ==, 0);
    close_dock(&made);
}

/* A panel floats in a group of its own, in front, kept inside the dock and
 * large enough to use. */
TB_TEST(gui_dock, a_panel_floats_inside_the_dock)
{
    dock_case made = TB_ZERO;

    open_dock(&made);
    four_panels(&made);
    TB_TEST_EXPECT(tb_dock_float(made.dock, "console",
                                 TB_LITERAL(tb_canvas_rect){100.0f, 80.0f, 300.0f, 200.0f}));
    tb_dock_panel_info console = info_of(&made, "console");
    TB_TEST_EXPECT_UINT(console.state, ==, TB_DOCK_PANEL_FLOATING);
    expect_near(console.rect.x, 100.0f);
    expect_near(console.rect.y, 80.0f);
    expect_near(console.rect.width, 300.0f);
    expect_near(console.rect.height, 200.0f);
    /* The scene has the room the console left. */
    expect_near(info_of(&made, "scene").rect.height, GUI_HEIGHT);
    /* The panel is inside its group's band, under its tabs. */
    const tb_canvas_rect panel = tb_widget_rect(console.widget);
    TB_TEST_EXPECT(panel.x > console.rect.x && panel.y > console.tab_rect.y);
    TB_TEST_EXPECT(panel.x + panel.width < console.rect.x + console.rect.width);
    TB_TEST_EXPECT(panel.y + panel.height < console.rect.y + console.rect.height);

    /* Past the dock's edge, it is moved in; larger than the dock, it is
     * the dock's size; smaller than it can be used, it is made so. */
    TB_TEST_EXPECT(tb_dock_float(made.dock, "console",
                                 TB_LITERAL(tb_canvas_rect){700.0f, 550.0f, 300.0f, 200.0f}));
    console = info_of(&made, "console");
    expect_near(console.rect.x + console.rect.width, GUI_WIDTH);
    expect_near(console.rect.y + console.rect.height, GUI_HEIGHT);
    TB_TEST_EXPECT(tb_dock_float(made.dock, "console",
                                 TB_LITERAL(tb_canvas_rect){-50.0f, -50.0f, 5000.0f, 5000.0f}));
    console = info_of(&made, "console");
    expect_near(console.rect.x, 0.0f);
    expect_near(console.rect.width, GUI_WIDTH);
    expect_near(console.rect.height, GUI_HEIGHT);
    TB_TEST_EXPECT(
        tb_dock_float(made.dock, "console", TB_LITERAL(tb_canvas_rect){10.0f, 10.0f, 1.0f, 1.0f}));
    console = info_of(&made, "console");
    TB_TEST_EXPECT(console.rect.width >= 80.0f);
    TB_TEST_EXPECT(console.rect.height > 40.0f);
    /* With no size given, the dock chooses, each a step from the last. */
    TB_TEST_EXPECT(tb_dock_place(made.dock, "inspector", NULL, TB_DOCK_FLOAT, 0.0f));
    const tb_dock_panel_info inspector = info_of(&made, "inspector");
    TB_TEST_EXPECT_UINT(inspector.state, ==, TB_DOCK_PANEL_FLOATING);
    TB_TEST_EXPECT(inspector.rect.width > 200.0f);
    TB_TEST_EXPECT(inspector.rect.x > console.rect.x);
    TB_TEST_EXPECT_UINT(inspector.group, !=, console.group);
    close_dock(&made);
}

/* A panel closed is hidden and shown again where it was: in its group, if
 * that is still there; floating as it was; or else in the largest group. */
TB_TEST(gui_dock, a_panel_closed_is_shown_again_where_it_was)
{
    dock_case made = TB_ZERO;

    open_dock(&made);
    four_panels(&made);
    (void)add_panel(&made, "assets", "console", TB_DOCK_TAB, 0.0f);
    (void)add_panel(&made, "log", "console", TB_DOCK_TAB, 0.0f);
    /* The middle tab of three. */
    TB_TEST_EXPECT(tb_dock_close(made.dock, "assets"));
    tb_dock_panel_info assets = info_of(&made, "assets");
    TB_TEST_EXPECT_UINT(assets.state, ==, TB_DOCK_PANEL_CLOSED);
    TB_TEST_EXPECT(!tb_widget_visible(assets.widget));
    TB_TEST_EXPECT_UINT(assets.group, ==, SIZE_MAX);
    TB_TEST_EXPECT(tb_dock_close(made.dock, "assets"));
    TB_TEST_EXPECT_UINT(info_of(&made, "log").tab, ==, 1);
    TB_TEST_EXPECT(tb_dock_show(made.dock, "assets"));
    assets = info_of(&made, "assets");
    TB_TEST_EXPECT_UINT(assets.group, ==, info_of(&made, "console").group);
    TB_TEST_EXPECT_UINT(assets.tab, ==, 1);
    TB_TEST_EXPECT(assets.selected);
    /* Shown when it is shown already, it is chosen. */
    TB_TEST_EXPECT(tb_dock_select(made.dock, "log"));
    TB_TEST_EXPECT(tb_dock_show(made.dock, "assets"));
    TB_TEST_EXPECT(info_of(&made, "assets").selected);

    /* The last panel of a group: the group goes, and its room with it; the
     * panel comes back in the largest group. */
    TB_TEST_EXPECT(tb_dock_close(made.dock, "outliner"));
    expect_near(info_of(&made, "scene").rect.x, 0.0f);
    TB_TEST_EXPECT(tb_dock_show(made.dock, "outliner"));
    TB_TEST_EXPECT_UINT(info_of(&made, "outliner").group, ==, info_of(&made, "scene").group);

    /* A floating panel floats again, where it was. */
    TB_TEST_EXPECT(tb_dock_float(made.dock, "inspector",
                                 TB_LITERAL(tb_canvas_rect){120.0f, 90.0f, 280.0f, 220.0f}));
    TB_TEST_EXPECT(tb_dock_close(made.dock, "inspector"));
    TB_TEST_EXPECT(tb_dock_show(made.dock, "inspector"));
    const tb_dock_panel_info inspector = info_of(&made, "inspector");
    TB_TEST_EXPECT_UINT(inspector.state, ==, TB_DOCK_PANEL_FLOATING);
    expect_near(inspector.rect.x, 120.0f);
    expect_near(inspector.rect.width, 280.0f);
    close_dock(&made);
}

/* A panel removed is the dock's no more, and one destroyed is forgotten;
 * the widgets of a dock destroyed go with it. */
TB_TEST(gui_dock, panels_removed_and_destroyed_are_forgotten)
{
    dock_case made = TB_ZERO;
    tb_dock_panel_info info = {0};

    open_dock(&made);
    four_panels(&made);
    const tb_widget console = info_of(&made, "console").widget;
    const tb_widget outliner = info_of(&made, "outliner").widget;

    TB_TEST_EXPECT(tb_dock_remove(made.dock, "console"));
    TB_TEST_EXPECT(tb_widget_alive(console));
    TB_TEST_EXPECT(!tb_widget_visible(console));
    TB_TEST_EXPECT_UINT(tb_dock_panel_count(made.dock), ==, 3);
    TB_TEST_EXPECT(!tb_dock_panel_find(made.dock, "console", &info));
    expect_near(info_of(&made, "scene").rect.height, GUI_HEIGHT);
    /* Its id is free, and it may be a panel again. */
    TB_TEST_EXPECT(
        tb_dock_add(made.dock, console, TB_TEMPORARY(tb_dock_panel_desc, .id = "console")));
    TB_TEST_EXPECT(tb_widget_visible(console));

    tb_widget_destroy(outliner);
    gui_update(&made.fixture);
    TB_TEST_EXPECT_UINT(tb_dock_panel_count(made.dock), ==, 3);
    TB_TEST_EXPECT(!tb_dock_panel_find(made.dock, "outliner", &info));
    expect_near(info_of(&made, "scene").rect.x, 0.0f);
    /* The panels in the order they were added, the closed ones counted. */
    TB_TEST_EXPECT(tb_dock_close(made.dock, "inspector"));
    TB_TEST_EXPECT(tb_dock_panel_at(made.dock, 0, &info));
    TB_TEST_EXPECT_STRING(info.id, ==, "scene");
    TB_TEST_EXPECT(tb_dock_panel_at(made.dock, 1, &info));
    TB_TEST_EXPECT_STRING(info.id, ==, "inspector");
    TB_TEST_EXPECT_UINT(info.state, ==, TB_DOCK_PANEL_CLOSED);
    TB_TEST_EXPECT(!tb_dock_panel_at(made.dock, 3, &info));

    const tb_widget scene = info_of(&made, "scene").widget;
    tb_widget_destroy(made.dock);
    gui_update(&made.fixture);
    TB_TEST_EXPECT(!tb_widget_alive(scene));
    tb_gui_stats stats = {0};
    tb_gui_stats_of(made.fixture.gui, &stats);
    TB_TEST_EXPECT_UINT(stats.widgets, ==, 1);
    close_dock(&made);
}

/* ---------------------------------------------------------------------------
 * Tabs, by the mouse and the keys.
 * ------------------------------------------------------------------------- */

/* A press on a tab chooses it, and the dock's command is told; a click on
 * its close mark closes it. */
TB_TEST(gui_dock, a_tab_is_chosen_and_closed_by_the_mouse)
{
    dock_case made = TB_ZERO;

    open_dock(&made);
    (void)add_panel(&made, "scene", NULL, TB_DOCK_TAB, 0.0f);
    (void)add_panel(&made, "game", "scene", TB_DOCK_TAB, 0.0f);
    TB_TEST_EXPECT(info_of(&made, "game").selected);

    gui_click(&made.fixture, TB_LITERAL(tb_vec2){info_of(&made, "scene").tab_rect.x + 6.0f,
                                                 gui_middle(info_of(&made, "scene").tab_rect).y});
    TB_TEST_EXPECT(info_of(&made, "scene").selected);
    TB_TEST_EXPECT_INT(made.commands, ==, 1);
    /* The tab shown, pressed again, changes nothing. */
    gui_click(&made.fixture, TB_LITERAL(tb_vec2){info_of(&made, "scene").tab_rect.x + 6.0f,
                                                 gui_middle(info_of(&made, "scene").tab_rect).y});
    TB_TEST_EXPECT_INT(made.commands, ==, 1);

    /* A press on the mark let go elsewhere closes nothing. */
    const tb_vec2 mark = gui_middle(info_of(&made, "game").close_rect);
    gui_move(&made.fixture, mark.x, mark.y);
    gui_press(&made.fixture, TB_MOUSE_BUTTON_LEFT);
    gui_move(&made.fixture, mark.x, mark.y + 200.0f);
    gui_release(&made.fixture, TB_MOUSE_BUTTON_LEFT);
    TB_TEST_EXPECT_UINT(info_of(&made, "game").state, ==, TB_DOCK_PANEL_DOCKED);
    TB_TEST_EXPECT(info_of(&made, "scene").selected);
    gui_click(&made.fixture, mark);
    TB_TEST_EXPECT_UINT(info_of(&made, "game").state, ==, TB_DOCK_PANEL_CLOSED);
    TB_TEST_EXPECT_INT(made.commands, ==, 2);
    /* Another button on a tab does nothing. */
    gui_move(&made.fixture, info_of(&made, "scene").tab_rect.x + 6.0f, 6.0f);
    gui_press(&made.fixture, TB_MOUSE_BUTTON_RIGHT);
    gui_release(&made.fixture, TB_MOUSE_BUTTON_RIGHT);
    TB_TEST_EXPECT_INT(made.commands, ==, 2);
    close_dock(&made);
}

/* Control+Tab from a widget in a panel goes around its group's tabs, and
 * the focus goes to the tabs, where the arrows go on. */
TB_TEST(gui_dock, the_keys_go_around_a_groups_tabs)
{
    dock_case made = TB_ZERO;

    open_dock(&made);
    const tb_widget scene = tb_frame(made.dock, TB_TEMPORARY_ZERO(tb_frame_desc));
    const tb_widget field = gui_box_of(scene, gui_focus_box_class(), 30.0f, 20.0f);
    TB_TEST_REQUIRE(tb_grid(field, NULL));
    TB_TEST_REQUIRE(tb_dock_add(made.dock, scene, TB_TEMPORARY(tb_dock_panel_desc, .id = "scene")));
    (void)add_panel(&made, "game", "scene", TB_DOCK_TAB, 0.0f);
    (void)add_panel(&made, "notes", "scene", TB_DOCK_TAB, 0.0f);
    TB_TEST_EXPECT(tb_dock_select(made.dock, "scene"));
    gui_update(&made.fixture);
    TB_TEST_REQUIRE(tb_widget_focus(field));

    gui_key(&made.fixture, TB_KEY_TAB, TB_MODIFIER_CONTROL);
    TB_TEST_EXPECT(info_of(&made, "game").selected);
    TB_TEST_EXPECT_INT(made.commands, ==, 1);
    tb_gui_stats stats = {0};
    tb_gui_stats_of(made.fixture.gui, &stats);
    TB_TEST_EXPECT(tb_widget_alive(stats.focus) && !tb_widget_equal(stats.focus, field));
    /* On the tabs: the arrows, and Control with Tab and the page keys. */
    gui_key(&made.fixture, TB_KEY_RIGHT, 0);
    TB_TEST_EXPECT(info_of(&made, "notes").selected);
    gui_key(&made.fixture, TB_KEY_RIGHT, 0);
    TB_TEST_EXPECT(info_of(&made, "scene").selected);
    gui_key(&made.fixture, TB_KEY_LEFT, 0);
    TB_TEST_EXPECT(info_of(&made, "notes").selected);
    gui_key(&made.fixture, TB_KEY_TAB, TB_MODIFIER_CONTROL | TB_MODIFIER_SHIFT);
    TB_TEST_EXPECT(info_of(&made, "game").selected);
    gui_key(&made.fixture, TB_KEY_PAGE_DOWN, TB_MODIFIER_CONTROL);
    TB_TEST_EXPECT(info_of(&made, "notes").selected);
    gui_key(&made.fixture, TB_KEY_PAGE_UP, TB_MODIFIER_CONTROL);
    TB_TEST_EXPECT(info_of(&made, "game").selected);
    /* Another key is not the tabs'. */
    gui_key(&made.fixture, TB_KEY_A, 0);
    TB_TEST_EXPECT(info_of(&made, "game").selected);
    TB_TEST_EXPECT_INT(made.commands, ==, 7);
    close_dock(&made);
}

/* ---------------------------------------------------------------------------
 * Dragged by the mouse.
 * ------------------------------------------------------------------------- */

/* A tab dragged onto another group's middle mark joins its tabs. */
TB_TEST(gui_dock, a_tab_dropped_on_a_groups_middle_joins_its_tabs)
{
    dock_case made = TB_ZERO;

    open_dock(&made);
    four_panels(&made);
    drag_to(&made, gui_middle(info_of(&made, "console").tab_rect),
            mark_of(info_of(&made, "inspector").rect, TB_DOCK_TAB));
    const tb_dock_panel_info console = info_of(&made, "console");
    const tb_dock_panel_info inspector = info_of(&made, "inspector");

    TB_TEST_EXPECT_UINT(console.group, ==, inspector.group);
    TB_TEST_EXPECT_UINT(console.tab, ==, 1);
    TB_TEST_EXPECT(console.selected);
    TB_TEST_EXPECT_INT(made.commands, ==, 1);
    /* The group it left is gone, and the scene has its room. */
    expect_near(info_of(&made, "scene").rect.height, GUI_HEIGHT);
    TB_TEST_EXPECT(tb_gui_dragging(made.fixture.gui) == NULL);
    close_dock(&made);
}

/* A tab dropped on a mark beside a group's middle splits that group on
 * that side, half and half. */
TB_TEST(gui_dock, a_tab_dropped_beside_a_groups_middle_splits_it)
{
    static const tb_dock_side sides[] = {TB_DOCK_LEFT, TB_DOCK_RIGHT, TB_DOCK_TOP, TB_DOCK_BOTTOM};

    for (size_t index = 0; index < TB_TEST_COUNT_OF(sides); index++)
    {
        dock_case made = TB_ZERO;

        TB_TEST_CONTEXT("side %zu", index);
        open_dock(&made);
        four_panels(&made);
        const tb_canvas_rect before = info_of(&made, "scene").rect;
        drag_to(&made, gui_middle(info_of(&made, "inspector").tab_rect),
                mark_of(before, sides[index]));
        const tb_canvas_rect scene = info_of(&made, "scene").rect;
        const tb_canvas_rect inspector = info_of(&made, "inspector").rect;

        TB_TEST_EXPECT_UINT(info_of(&made, "inspector").group, !=, info_of(&made, "scene").group);
        switch (sides[index])
        {
        case TB_DOCK_LEFT:
            TB_TEST_EXPECT(inspector.x < scene.x);
            expect_near(inspector.y, scene.y);
            TB_TEST_EXPECT_FLOAT_NEAR(inspector.width, scene.width, 2.0);
            break;
        case TB_DOCK_RIGHT:
            TB_TEST_EXPECT(inspector.x > scene.x);
            TB_TEST_EXPECT_FLOAT_NEAR(inspector.width, scene.width, 2.0);
            break;
        case TB_DOCK_TOP:
            TB_TEST_EXPECT(inspector.y < scene.y);
            expect_near(inspector.x, scene.x);
            TB_TEST_EXPECT_FLOAT_NEAR(inspector.height, scene.height, 2.0);
            break;
        case TB_DOCK_BOTTOM:
            TB_TEST_EXPECT(inspector.y > scene.y);
            TB_TEST_EXPECT_FLOAT_NEAR(inspector.height, scene.height, 2.0);
            break;
        case TB_DOCK_TAB:
        case TB_DOCK_FLOAT:
            break;
        }
        TB_TEST_EXPECT_INT(made.commands, ==, 1);
        close_dock(&made);
    }
}

/* A tab dropped on a mark at the dock's edge takes that whole side. */
TB_TEST(gui_dock, a_tab_dropped_on_the_docks_edge_takes_that_side)
{
    dock_case made = TB_ZERO;

    open_dock(&made);
    four_panels(&made);
    drag_to(&made, gui_middle(info_of(&made, "console").tab_rect),
            TB_LITERAL(tb_vec2){GUI_WIDTH * 0.5f, GUI_HEIGHT - EDGE_MARK});
    tb_canvas_rect console = info_of(&made, "console").rect;
    expect_near(console.x, 0.0f);
    expect_near(console.width, GUI_WIDTH);
    expect_near(console.y + console.height, GUI_HEIGHT);
    TB_TEST_EXPECT_FLOAT_NEAR(console.height, GUI_HEIGHT * 0.25f, 6.0);

    drag_to(&made, gui_middle(info_of(&made, "console").tab_rect),
            TB_LITERAL(tb_vec2){EDGE_MARK, GUI_HEIGHT * 0.5f});
    console = info_of(&made, "console").rect;
    expect_near(console.x, 0.0f);
    expect_near(console.height, GUI_HEIGHT);
    TB_TEST_EXPECT_FLOAT_NEAR(console.width, GUI_WIDTH * 0.25f, 6.0);
    drag_to(&made, gui_middle(info_of(&made, "console").tab_rect),
            TB_LITERAL(tb_vec2){GUI_WIDTH - EDGE_MARK, GUI_HEIGHT * 0.5f});
    console = info_of(&made, "console").rect;
    expect_near(console.x + console.width, GUI_WIDTH);
    expect_near(console.height, GUI_HEIGHT);
    drag_to(&made, gui_middle(info_of(&made, "console").tab_rect),
            TB_LITERAL(tb_vec2){GUI_WIDTH * 0.5f, EDGE_MARK});
    console = info_of(&made, "console").rect;
    expect_near(console.y, 0.0f);
    expect_near(console.width, GUI_WIDTH);
    TB_TEST_EXPECT_INT(made.commands, ==, 4);
    close_dock(&made);
}

/* A tab dropped among a group's tabs goes where it is dropped: in its own
 * group it changes places, and in another it joins before the tab it is
 * dropped on. */
TB_TEST(gui_dock, a_tab_dropped_among_tabs_goes_where_it_is_dropped)
{
    dock_case made = TB_ZERO;

    open_dock(&made);
    (void)add_panel(&made, "one", NULL, TB_DOCK_TAB, 0.0f);
    (void)add_panel(&made, "two", "one", TB_DOCK_TAB, 0.0f);
    (void)add_panel(&made, "three", "one", TB_DOCK_TAB, 0.0f);
    (void)add_panel(&made, "other", NULL, TB_DOCK_RIGHT, 0.35f);

    /* The first, to the end of its own tabs. */
    tb_canvas_rect last = info_of(&made, "three").tab_rect;
    drag_to(&made, gui_middle(info_of(&made, "one").tab_rect),
            TB_LITERAL(tb_vec2){last.x + last.width - 2.0f, gui_middle(last).y});
    TB_TEST_EXPECT_UINT(info_of(&made, "two").tab, ==, 0);
    TB_TEST_EXPECT_UINT(info_of(&made, "three").tab, ==, 1);
    TB_TEST_EXPECT_UINT(info_of(&made, "one").tab, ==, 2);
    TB_TEST_EXPECT(info_of(&made, "one").selected);
    /* The last, to the front. */
    const tb_canvas_rect first = info_of(&made, "two").tab_rect;
    drag_to(&made, gui_middle(info_of(&made, "one").tab_rect),
            TB_LITERAL(tb_vec2){first.x + 2.0f, gui_middle(first).y});
    TB_TEST_EXPECT_UINT(info_of(&made, "one").tab, ==, 0);
    TB_TEST_EXPECT_UINT(info_of(&made, "two").tab, ==, 1);
    /* Into another group, before its tab; then after it, in the strip
     * beside the tabs. */
    const tb_canvas_rect other = info_of(&made, "other").tab_rect;
    drag_to(&made, gui_middle(info_of(&made, "three").tab_rect),
            TB_LITERAL(tb_vec2){other.x + 2.0f, gui_middle(other).y});
    TB_TEST_EXPECT_UINT(info_of(&made, "three").group, ==, info_of(&made, "other").group);
    TB_TEST_EXPECT_UINT(info_of(&made, "three").tab, ==, 0);
    TB_TEST_EXPECT_UINT(info_of(&made, "other").tab, ==, 1);
    last = info_of(&made, "other").tab_rect;
    drag_to(&made, gui_middle(info_of(&made, "two").tab_rect),
            TB_LITERAL(tb_vec2){last.x + last.width + 30.0f, gui_middle(last).y});
    TB_TEST_EXPECT_UINT(info_of(&made, "two").group, ==, info_of(&made, "other").group);
    TB_TEST_EXPECT_UINT(info_of(&made, "two").tab, ==, 2);
    /* Four drops, and two tabs chosen by the press that began dragging
     * them, which were not the ones shown. */
    TB_TEST_EXPECT_INT(made.commands, ==, 6);
    close_dock(&made);
}

/* A tab dropped on no mark floats where it is dropped; a floating group is
 * moved by its strip, raised by a press, and docked by a drop on a mark. */
TB_TEST(gui_dock, a_tab_dropped_elsewhere_floats_and_a_floating_group_docks_again)
{
    dock_case made = TB_ZERO;

    open_dock(&made);
    four_panels(&made);
    drag_to(&made, gui_middle(info_of(&made, "console").tab_rect),
            TB_LITERAL(tb_vec2){300.0f, 120.0f});
    tb_dock_panel_info console = info_of(&made, "console");
    TB_TEST_EXPECT_UINT(console.state, ==, TB_DOCK_PANEL_FLOATING);
    /* Its tabs are under the mouse. */
    TB_TEST_EXPECT(console.rect.x < 300.0f && console.rect.x + console.rect.width > 300.0f);
    TB_TEST_EXPECT(console.rect.y < 120.0f && console.rect.y + 40.0f > 120.0f);
    expect_near(info_of(&made, "scene").rect.height, GUI_HEIGHT);

    /* Moved by its tab, since it has one panel: it follows the mouse. */
    const tb_canvas_rect before = console.rect;
    drag_to(&made, gui_middle(console.tab_rect),
            TB_LITERAL(tb_vec2){gui_middle(console.tab_rect).x - 150.0f,
                                gui_middle(console.tab_rect).y + 220.0f});
    console = info_of(&made, "console");
    TB_TEST_EXPECT_UINT(console.state, ==, TB_DOCK_PANEL_FLOATING);
    expect_near(console.rect.x, before.x - 150.0f);
    expect_near(console.rect.y, before.y + 220.0f);
    expect_near(console.rect.width, before.width);

    /* A second floating group, in front; a press on the first raises it. */
    TB_TEST_EXPECT(tb_dock_float(made.dock, "inspector",
                                 TB_LITERAL(tb_canvas_rect){200.0f, 300.0f, 300.0f, 200.0f}));
    gui_update(&made.fixture);
    /* A point both cover: the one in front has the mouse. */
    const tb_vec2 shared = {300.0f, 460.0f};
    gui_move(&made.fixture, shared.x, shared.y);
    tb_gui_stats stats = {0};
    tb_gui_stats_of(made.fixture.gui, &stats);
    TB_TEST_EXPECT(tb_widget_equal(stats.hovered, info_of(&made, "inspector").widget));
    /* The console's tab is left of the other group, and so is seen. */
    gui_click(&made.fixture, TB_LITERAL(tb_vec2){info_of(&made, "console").tab_rect.x + 6.0f,
                                                 gui_middle(info_of(&made, "console").tab_rect).y});
    gui_move(&made.fixture, shared.x, shared.y);
    tb_gui_stats_of(made.fixture.gui, &stats);
    TB_TEST_EXPECT(tb_widget_equal(stats.hovered, info_of(&made, "console").widget));

    /* Dropped on the scene's right mark, it docks there. */
    TB_TEST_EXPECT(tb_dock_place(made.dock, "inspector", NULL, TB_DOCK_RIGHT, 0.25f));
    const tb_canvas_rect scene = info_of(&made, "scene").rect;
    drag_to(&made, gui_middle(info_of(&made, "console").tab_rect), mark_of(scene, TB_DOCK_RIGHT));
    console = info_of(&made, "console");
    TB_TEST_EXPECT_UINT(console.state, ==, TB_DOCK_PANEL_DOCKED);
    TB_TEST_EXPECT(console.rect.x > info_of(&made, "scene").rect.x);
    close_dock(&made);
}

/* The strip beside a group's tabs stands for the whole group: dragged, it
 * carries every panel of it. */
TB_TEST(gui_dock, the_strip_beside_the_tabs_drags_the_whole_group)
{
    dock_case made = TB_ZERO;

    open_dock(&made);
    /* Two columns, each wide enough for three tabs and some strip beside
     * them. */
    (void)add_panel(&made, "scene", NULL, TB_DOCK_TAB, 0.0f);
    (void)add_panel(&made, "inspector", NULL, TB_DOCK_RIGHT, 0.5f);
    (void)add_panel(&made, "console", "scene", TB_DOCK_BOTTOM, 0.4f);
    (void)add_panel(&made, "assets", "console", TB_DOCK_TAB, 0.0f);
    const tb_dock_panel_info assets = info_of(&made, "assets");
    const tb_vec2 strip = {assets.rect.x + assets.rect.width - 8.0f, gui_middle(assets.tab_rect).y};

    /* Over the scene: the two change places. */
    TB_TEST_EXPECT(info_of(&made, "console").rect.y > info_of(&made, "scene").rect.y);
    drag_to(&made, strip, mark_of(info_of(&made, "scene").rect, TB_DOCK_TOP));
    TB_TEST_EXPECT_UINT(info_of(&made, "console").group, ==, info_of(&made, "assets").group);
    TB_TEST_EXPECT_UINT(info_of(&made, "console").tab, ==, 0);
    TB_TEST_EXPECT_UINT(info_of(&made, "assets").tab, ==, 1);
    expect_near(info_of(&made, "console").rect.y, 0.0f);
    TB_TEST_EXPECT(info_of(&made, "console").rect.y < info_of(&made, "scene").rect.y);
    /* Onto another group's middle: both join its tabs, in their order. */
    const tb_dock_panel_info moved = info_of(&made, "assets");
    drag_to(
        &made,
        TB_LITERAL(tb_vec2){moved.rect.x + moved.rect.width - 8.0f, gui_middle(moved.tab_rect).y},
        mark_of(info_of(&made, "inspector").rect, TB_DOCK_TAB));
    TB_TEST_EXPECT_UINT(info_of(&made, "console").group, ==, info_of(&made, "inspector").group);
    TB_TEST_EXPECT_UINT(info_of(&made, "console").tab, ==, 1);
    TB_TEST_EXPECT_UINT(info_of(&made, "assets").tab, ==, 2);
    expect_near(info_of(&made, "scene").rect.height, GUI_HEIGHT);
    /* Dropped on no mark, the whole group floats. */
    const tb_dock_panel_info last = info_of(&made, "assets");
    drag_to(&made,
            TB_LITERAL(tb_vec2){last.rect.x + last.rect.width - 8.0f, gui_middle(last.tab_rect).y},
            TB_LITERAL(tb_vec2){150.0f, 450.0f});
    TB_TEST_EXPECT_UINT(info_of(&made, "inspector").state, ==, TB_DOCK_PANEL_FLOATING);
    TB_TEST_EXPECT_UINT(info_of(&made, "assets").group, ==, info_of(&made, "inspector").group);
    expect_near(info_of(&made, "scene").rect.width, GUI_WIDTH);
    /* A floating group dragged by its strip follows the mouse whole. */
    const tb_dock_panel_info floating = info_of(&made, "assets");
    const tb_vec2 held = {floating.rect.x + floating.rect.width - 12.0f,
                          gui_middle(floating.tab_rect).y};
    drag_to(&made, held, TB_LITERAL(tb_vec2){held.x + 50.0f, held.y - 40.0f});
    expect_near(info_of(&made, "assets").rect.x, floating.rect.x + 50.0f);
    expect_near(info_of(&made, "assets").rect.y, floating.rect.y - 40.0f);
    TB_TEST_EXPECT_UINT(info_of(&made, "console").group, ==, info_of(&made, "assets").group);
    close_dock(&made);
}

/* A tab of several, dropped on a side mark of its own group, splits the
 * group; a group dragged whole has no marks of its own to land on, and
 * floats. */
TB_TEST(gui_dock, a_drop_on_its_own_group_splits_it_or_does_nothing)
{
    dock_case made = TB_ZERO;

    open_dock(&made);
    (void)add_panel(&made, "scene", NULL, TB_DOCK_TAB, 0.0f);
    (void)add_panel(&made, "game", "scene", TB_DOCK_TAB, 0.0f);
    const tb_canvas_rect whole = info_of(&made, "scene").rect;

    drag_to(&made, gui_middle(info_of(&made, "game").tab_rect), mark_of(whole, TB_DOCK_RIGHT));
    TB_TEST_EXPECT_UINT(info_of(&made, "game").state, ==, TB_DOCK_PANEL_DOCKED);
    TB_TEST_EXPECT_UINT(info_of(&made, "game").group, !=, info_of(&made, "scene").group);
    TB_TEST_EXPECT(info_of(&made, "game").rect.x > info_of(&made, "scene").rect.x);
    /* A group of one panel, dragged over its own marks, floats. */
    const tb_canvas_rect game = info_of(&made, "game").rect;
    drag_to(&made, gui_middle(info_of(&made, "game").tab_rect), mark_of(game, TB_DOCK_LEFT));
    TB_TEST_EXPECT_UINT(info_of(&made, "game").state, ==, TB_DOCK_PANEL_FLOATING);
    close_dock(&made);
}

/* Escape gives a drag up: nothing moves, and a floating group dragged goes
 * back where it was. */
TB_TEST(gui_dock, escape_gives_a_drag_up)
{
    dock_case made = TB_ZERO;

    open_dock(&made);
    four_panels(&made);
    const tb_canvas_rect before = info_of(&made, "console").rect;
    const tb_vec2 tab = gui_middle(info_of(&made, "console").tab_rect);
    const tb_vec2 mark = mark_of(info_of(&made, "inspector").rect, TB_DOCK_TAB);

    gui_move(&made.fixture, tab.x, tab.y);
    gui_press(&made.fixture, TB_MOUSE_BUTTON_LEFT);
    gui_move(&made.fixture, mark.x, mark.y);
    TB_TEST_EXPECT(tb_gui_dragging(made.fixture.gui) != NULL);
    TB_TEST_EXPECT_STRING(tb_gui_dragging(made.fixture.gui)->type, ==, TB_DOCK_DRAG_TYPE);
    /* While it is dragged, the marks and the preview are drawn. */
    tb_gui_stats stats = {0};
    tb_gui_stats_of(made.fixture.gui, &stats);
    const size_t dragging = stats.commands;
    gui_key(&made.fixture, TB_KEY_ESCAPE, 0);
    TB_TEST_EXPECT(tb_gui_dragging(made.fixture.gui) == NULL);
    gui_release(&made.fixture, TB_MOUSE_BUTTON_LEFT);
    gui_update(&made.fixture);
    tb_gui_stats_of(made.fixture.gui, &stats);
    TB_TEST_EXPECT_UINT(stats.commands, <, dragging);
    TB_TEST_EXPECT_UINT(info_of(&made, "console").group, !=, info_of(&made, "inspector").group);
    expect_near(info_of(&made, "console").rect.y, before.y);
    TB_TEST_EXPECT_INT(made.commands, ==, 0);

    /* A floating group moved, then given up. */
    TB_TEST_EXPECT(tb_dock_float(made.dock, "console",
                                 TB_LITERAL(tb_canvas_rect){100.0f, 100.0f, 300.0f, 200.0f}));
    const tb_vec2 floating = gui_middle(info_of(&made, "console").tab_rect);
    gui_move(&made.fixture, floating.x, floating.y);
    gui_press(&made.fixture, TB_MOUSE_BUTTON_LEFT);
    gui_move(&made.fixture, floating.x + 200.0f, floating.y + 100.0f);
    expect_near(info_of(&made, "console").rect.x, 300.0f);
    gui_key(&made.fixture, TB_KEY_ESCAPE, 0);
    gui_release(&made.fixture, TB_MOUSE_BUTTON_LEFT);
    expect_near(info_of(&made, "console").rect.x, 100.0f);
    expect_near(info_of(&made, "console").rect.y, 100.0f);
    TB_TEST_EXPECT_INT(made.commands, ==, 0);
    /* A press that does not move far is no drag. */
    gui_move(&made.fixture, floating.x, floating.y);
    gui_press(&made.fixture, TB_MOUSE_BUTTON_LEFT);
    gui_move(&made.fixture, floating.x + 1.0f, floating.y + 1.0f);
    TB_TEST_EXPECT(tb_gui_dragging(made.fixture.gui) == NULL);
    gui_release(&made.fixture, TB_MOUSE_BUTTON_LEFT);
    expect_near(info_of(&made, "console").rect.x, 100.0f);
    close_dock(&made);
}

/* The program changes the dock while its user drags: the panel dragged is
 * closed, or removed, or a workspace is loaded. The drag carries nothing
 * any more, and letting go changes nothing else. */
TB_TEST(gui_dock, a_drag_whose_panel_goes_carries_nothing)
{
    dock_case made = TB_ZERO;

    open_dock(&made);
    four_panels(&made);
    const tb_vec2 tab = gui_middle(info_of(&made, "console").tab_rect);
    const tb_vec2 mark = mark_of(info_of(&made, "inspector").rect, TB_DOCK_TAB);

    /* Closed while it is dragged: its group goes with it. */
    gui_move(&made.fixture, tab.x, tab.y);
    gui_press(&made.fixture, TB_MOUSE_BUTTON_LEFT);
    gui_move(&made.fixture, mark.x, mark.y);
    TB_TEST_EXPECT(tb_gui_dragging(made.fixture.gui) != NULL);
    TB_TEST_REQUIRE(tb_dock_close(made.dock, "console"));
    gui_update(&made.fixture);
    gui_move(&made.fixture, mark.x + 2.0f, mark.y);
    gui_release(&made.fixture, TB_MOUSE_BUTTON_LEFT);
    gui_update(&made.fixture);
    TB_TEST_EXPECT_UINT(info_of(&made, "console").state, ==, TB_DOCK_PANEL_CLOSED);
    TB_TEST_EXPECT_UINT(tb_dock_panel_count(made.dock), ==, 4);
    TB_TEST_EXPECT_INT(made.commands, ==, 0);

    /* Removed while one of two tabs is dragged: the other stays put. */
    (void)add_panel(&made, "notes", "scene", TB_DOCK_TAB, 0.0f);
    const tb_vec2 notes = gui_middle(info_of(&made, "notes").tab_rect);
    gui_move(&made.fixture, notes.x, notes.y);
    gui_press(&made.fixture, TB_MOUSE_BUTTON_LEFT);
    gui_move(&made.fixture, mark.x, mark.y);
    TB_TEST_REQUIRE(tb_dock_remove(made.dock, "notes"));
    gui_update(&made.fixture);
    gui_release(&made.fixture, TB_MOUSE_BUTTON_LEFT);
    gui_update(&made.fixture);
    TB_TEST_EXPECT_UINT(info_of(&made, "scene").group, !=, info_of(&made, "inspector").group);
    TB_TEST_EXPECT_UINT(tb_dock_panel_count(made.dock), ==, 4);

    /* A floating group resized as the dock is arranged anew. */
    TB_TEST_REQUIRE(tb_dock_float(made.dock, "inspector",
                                  TB_LITERAL(tb_canvas_rect){100.0f, 100.0f, 300.0f, 200.0f}));
    TB_TEST_REQUIRE(tb_dock_set_default(made.dock));
    const tb_canvas_rect floating = info_of(&made, "inspector").rect;
    gui_move(&made.fixture, floating.x + floating.width - 2.0f, floating.y + 100.0f);
    gui_press(&made.fixture, TB_MOUSE_BUTTON_LEFT);
    gui_move(&made.fixture, floating.x + floating.width + 40.0f, floating.y + 100.0f);
    TB_TEST_REQUIRE(tb_dock_reset(made.dock));
    gui_update(&made.fixture);
    gui_move(&made.fixture, floating.x + floating.width + 80.0f, floating.y + 100.0f);
    gui_release(&made.fixture, TB_MOUSE_BUTTON_LEFT);
    gui_update(&made.fixture);
    TB_TEST_EXPECT_FLOAT_NEAR(info_of(&made, "inspector").rect.width, 300.0f, 1.5);
    close_dock(&made);
}

/* A floating group is resized by its edges and corners, the other edges
 * staying, and never smaller than it can be used at. */
TB_TEST(gui_dock, a_floating_group_is_resized_by_its_edges)
{
    dock_case made = TB_ZERO;

    open_dock(&made);
    (void)add_panel(&made, "scene", NULL, TB_DOCK_TAB, 0.0f);
    (void)add_panel(&made, "tool", NULL, TB_DOCK_FLOAT, 0.0f);
    TB_TEST_EXPECT(tb_dock_float(made.dock, "tool",
                                 TB_LITERAL(tb_canvas_rect){200.0f, 150.0f, 300.0f, 200.0f}));
    tb_canvas_rect rect = info_of(&made, "tool").rect;

    /* The right edge, and the bottom. */
    drag_to(&made, TB_LITERAL(tb_vec2){rect.x + rect.width - 2.0f, rect.y + 100.0f},
            TB_LITERAL(tb_vec2){rect.x + rect.width + 58.0f, rect.y + 100.0f});
    rect = info_of(&made, "tool").rect;
    expect_near(rect.x, 200.0f);
    expect_near(rect.width, 360.0f);
    expect_near(rect.height, 200.0f);
    drag_to(&made, TB_LITERAL(tb_vec2){rect.x + 150.0f, rect.y + rect.height - 2.0f},
            TB_LITERAL(tb_vec2){rect.x + 150.0f, rect.y + rect.height + 38.0f});
    rect = info_of(&made, "tool").rect;
    expect_near(rect.height, 240.0f);
    expect_near(rect.y, 150.0f);
    /* The top left corner: both edges, the bottom right staying. */
    drag_to(&made, TB_LITERAL(tb_vec2){rect.x + 2.0f, rect.y + 2.0f},
            TB_LITERAL(tb_vec2){rect.x - 48.0f, rect.y - 28.0f});
    rect = info_of(&made, "tool").rect;
    expect_near(rect.x, 150.0f);
    expect_near(rect.y, 120.0f);
    expect_near(rect.x + rect.width, 560.0f);
    expect_near(rect.y + rect.height, 390.0f);
    /* The left edge and the top alone. */
    drag_to(&made, TB_LITERAL(tb_vec2){rect.x + 2.0f, rect.y + 120.0f},
            TB_LITERAL(tb_vec2){rect.x + 32.0f, rect.y + 120.0f});
    rect = info_of(&made, "tool").rect;
    expect_near(rect.x, 180.0f);
    expect_near(rect.x + rect.width, 560.0f);
    drag_to(&made, TB_LITERAL(tb_vec2){rect.x + 150.0f, rect.y + 2.0f},
            TB_LITERAL(tb_vec2){rect.x + 150.0f, rect.y + 22.0f});
    rect = info_of(&made, "tool").rect;
    expect_near(rect.y, 140.0f);
    expect_near(rect.y + rect.height, 390.0f);
    /* The other corners turn the cursor as they are crossed. */
    gui_move(&made.fixture, rect.x + rect.width - 2.0f, rect.y + 2.0f);
    TB_TEST_EXPECT_UINT(tb_gui_cursor(made.fixture.gui), ==, TB_CURSOR_RESIZE_DIAGONAL_UP);
    gui_move(&made.fixture, rect.x + rect.width - 2.0f, rect.y + rect.height - 2.0f);
    TB_TEST_EXPECT_UINT(tb_gui_cursor(made.fixture.gui), ==, TB_CURSOR_RESIZE_DIAGONAL_DOWN);
    gui_move(&made.fixture, rect.x + 2.0f, rect.y + 100.0f);
    TB_TEST_EXPECT_UINT(tb_gui_cursor(made.fixture.gui), ==, TB_CURSOR_RESIZE_HORIZONTAL);
    gui_move(&made.fixture, rect.x + 150.0f, rect.y + rect.height - 2.0f);
    TB_TEST_EXPECT_UINT(tb_gui_cursor(made.fixture.gui), ==, TB_CURSOR_RESIZE_VERTICAL);
    /* Pushed past its far edge, it is as small as it may be, and no smaller. */
    drag_to(&made, TB_LITERAL(tb_vec2){rect.x + rect.width - 2.0f, rect.y + rect.height - 2.0f},
            TB_LITERAL(tb_vec2){rect.x - 300.0f, rect.y - 300.0f});
    rect = info_of(&made, "tool").rect;
    TB_TEST_EXPECT(rect.width >= 80.0f && rect.width < 120.0f);
    TB_TEST_EXPECT(rect.height > 40.0f && rect.height < 120.0f);
    expect_near(rect.x, 180.0f);
    TB_TEST_EXPECT_INT(made.commands, ==, 6);
    close_dock(&made);
}

/* A sash dragged shares its two sides' room out again, each kept its least. */
TB_TEST(gui_dock, a_sash_dragged_shares_the_room_out_again)
{
    dock_case made = TB_ZERO;

    open_dock(&made);
    four_panels(&made);
    const tb_canvas_rect outliner = info_of(&made, "outliner").rect;
    const tb_canvas_rect scene = info_of(&made, "scene").rect;
    const float sash = scene.x - (outliner.x + outliner.width);
    const tb_vec2 grip = {outliner.x + outliner.width + sash * 0.5f, 300.0f};

    gui_move(&made.fixture, grip.x, grip.y);
    TB_TEST_EXPECT_UINT(tb_gui_cursor(made.fixture.gui), ==, TB_CURSOR_RESIZE_HORIZONTAL);
    drag_to(&made, grip, TB_LITERAL(tb_vec2){grip.x + 100.0f, grip.y});
    expect_near(info_of(&made, "outliner").rect.width, outliner.width + 100.0f);
    expect_near(info_of(&made, "scene").rect.x, scene.x + 100.0f);
    /* The inspector, across the other sash, is where it was. */
    expect_near(info_of(&made, "inspector").rect.x + info_of(&made, "inspector").rect.width,
                GUI_WIDTH);
    TB_TEST_EXPECT_INT(made.commands, ==, 1);

    /* Far past the left edge: the outliner keeps its least width. */
    const tb_canvas_rect moved = info_of(&made, "outliner").rect;
    drag_to(&made, TB_LITERAL(tb_vec2){moved.x + moved.width + sash * 0.5f, 300.0f},
            TB_LITERAL(tb_vec2){-500.0f, 300.0f});
    TB_TEST_EXPECT(info_of(&made, "outliner").rect.width >= 79.0f);
    TB_TEST_EXPECT(info_of(&made, "outliner").rect.width < 120.0f);
    /* The sash between the scene and the console goes up and down. */
    const tb_canvas_rect upper = info_of(&made, "scene").rect;
    const tb_vec2 across = {gui_middle(upper).x, upper.y + upper.height + sash * 0.5f};
    gui_move(&made.fixture, across.x, across.y);
    TB_TEST_EXPECT_UINT(tb_gui_cursor(made.fixture.gui), ==, TB_CURSOR_RESIZE_VERTICAL);
    drag_to(&made, across, TB_LITERAL(tb_vec2){across.x, across.y - 100.0f});
    expect_near(info_of(&made, "scene").rect.height, upper.height - 100.0f);
    /* Off the sash, the cursor is the arrow again. */
    gui_move(&made.fixture, gui_middle(info_of(&made, "scene").rect).x,
             gui_middle(info_of(&made, "scene").rect).y);
    TB_TEST_EXPECT_UINT(tb_gui_cursor(made.fixture.gui), ==, TB_CURSOR_ARROW);
    close_dock(&made);
}

/* In a dock too small for its panels' leasts, they share what there is. */
TB_TEST(gui_dock, a_small_dock_shares_out_what_room_there_is)
{
    dock_case made = TB_ZERO;

    open_dock(&made);
    four_panels(&made);
    const float shared = info_of(&made, "outliner").rect.width;
    gui_resize(&made.fixture, 120, 60, 1.0f);
    gui_update(&made.fixture);
    const tb_canvas_rect outliner = info_of(&made, "outliner").rect;
    const tb_canvas_rect inspector = info_of(&made, "inspector").rect;

    TB_TEST_EXPECT(outliner.width > 0.0f && inspector.width > 0.0f);
    TB_TEST_EXPECT(outliner.x + outliner.width <= inspector.x);
    TB_TEST_EXPECT(inspector.x + inspector.width <= 120.5f);
    /* And grown again, they have their shares. */
    gui_resize(&made.fixture, (uint32_t)GUI_WIDTH, (uint32_t)GUI_HEIGHT, 1.0f);
    gui_update(&made.fixture);
    expect_near(info_of(&made, "outliner").rect.width, shared);
    /* It measures what its panels need at least, or what it is asked. */
    TB_TEST_EXPECT(tb_widget_natural_size(made.dock).x > 240.0f);
    const tb_gui_value width = tb_gui_float(640.0f);
    const tb_gui_value height = tb_gui_float(360.0f);
    const tb_gui_value negative = tb_gui_float(-1.0f);
    tb_gui_value read = TB_ZERO;
    TB_TEST_EXPECT(tb_widget_set(made.dock, "width", &width));
    TB_TEST_EXPECT(tb_widget_set(made.dock, "height", &height));
    TB_TEST_EXPECT(!tb_widget_set(made.dock, "width", &negative));
    TB_TEST_EXPECT(!tb_widget_set(made.dock, "height", &negative));
    gui_update(&made.fixture);
    expect_near(tb_widget_natural_size(made.dock).x, 640.0f);
    expect_near(tb_widget_natural_size(made.dock).y, 360.0f);
    TB_TEST_EXPECT(tb_widget_get(made.dock, "width", &read));
    expect_near(read.number, 640.0f);
    TB_TEST_EXPECT(tb_widget_get(made.dock, "height", &read));
    expect_near(read.number, 360.0f);
    close_dock(&made);
}

/* ---------------------------------------------------------------------------
 * Drawn, and at rest.
 * ------------------------------------------------------------------------- */

/* The dock is a kind as any other: registered by its name, made without
 * its constructor, and written to a layout file while it has no panels,
 * which a layout file cannot hold: a workspace file holds where they are. */
TB_TEST(gui_dock, a_dock_is_a_registered_kind_and_its_panels_are_no_layout_files)
{
    dock_case made = TB_ZERO;
    tb_gui_file_error error = TB_ZERO;
    tb_stream sink = {0};

    open_dock(&made);
    TB_TEST_EXPECT(tb_gui_find_class(made.fixture.gui, "dock") == tb_dock_class());
    const tb_widget plain = tb_widget_create(tb_gui_root(made.fixture.gui), tb_dock_class());
    TB_TEST_REQUIRE(tb_grid(plain, TB_TEMPORARY(tb_grid_options, .row = 1)));
    gui_update(&made.fixture);
    TB_TEST_EXPECT_UINT(tb_dock_panel_count(plain), ==, 0);
    tb_stream_open_buffer(NULL, &sink);
    TB_TEST_EXPECT_UINT(tb_gui_save(plain, &sink, &error), ==, TB_GUI_FILE_OK);
    (void)tb_stream_close(&sink);
    /* Made so, it takes panels as one made by tb_dock() does. */
    const tb_widget panel = gui_box(plain, 10.0f, 10.0f);
    TB_TEST_EXPECT(tb_dock_add(plain, panel, TB_TEMPORARY(tb_dock_panel_desc, .id = "only")));
    gui_update(&made.fixture);
    TB_TEST_EXPECT(tb_widget_visible(panel));
    tb_stream_open_buffer(NULL, &sink);
    TB_TEST_EXPECT_UINT(tb_gui_save(plain, &sink, &error), ==, TB_GUI_FILE_INVALID);
    (void)tb_stream_close(&sink);
    /* A press on a dock where no group is does nothing, and a key from a
     * child that is no panel is not the dock's. */
    TB_TEST_REQUIRE(tb_dock_close(plain, "only"));
    const tb_widget loose = gui_box_of(plain, gui_focus_box_class(), 10.0f, 10.0f);
    TB_TEST_REQUIRE(tb_grid(loose, NULL));
    gui_update(&made.fixture);
    gui_click(&made.fixture,
              TB_LITERAL(tb_vec2){tb_widget_rect(plain).x + 1.0f,
                                  tb_widget_rect(plain).y + tb_widget_rect(plain).height});
    TB_TEST_REQUIRE(tb_widget_focus(loose));
    gui_key(&made.fixture, TB_KEY_TAB, TB_MODIFIER_CONTROL);
    TB_TEST_EXPECT_UINT(tb_dock_panel_count(plain), ==, 1);
    TB_TEST_EXPECT_INT(made.commands, ==, 0);
    close_dock(&made);
}

/* A dock draws its groups' tabs and its sashes in every look, and a dock
 * at rest allocates nothing, the mouse over it included. */
TB_TEST(gui_dock, a_dock_is_drawn_in_every_look_and_allocates_nothing_at_rest)
{
    dock_case made = TB_ZERO;
    tb_gui_stats stats = {0};

    open_dock(&made);
    four_panels(&made);
    (void)add_panel(&made, "assets", "console", TB_DOCK_TAB, 0.0f);
    TB_TEST_EXPECT(tb_dock_float(made.dock, "assets", TB_LITERAL(tb_canvas_rect){0}));
    for (size_t look = 0; look < tb_gui_look_count(made.fixture.gui); look++)
    {
        TB_TEST_REQUIRE(tb_gui_set_look(made.fixture.gui,
                                        tb_gui_look_at(made.fixture.gui, look)->name,
                                        TB_GUI_APPEARANCE_DARK));
        gui_update(&made.fixture);
        tb_gui_stats_of(made.fixture.gui, &stats);
        /* Five panels' tabs with their text and close marks, the panels'
         * boxes, the sashes, and the floating group's band. */
        TB_TEST_EXPECT_UINT(stats.commands, >, 30);
    }
    for (int pass = 0; pass < 2; pass++)
    {
        const size_t made_before = tb_memory_allocations_made();

        for (float x = 10.0f; x < GUI_WIDTH; x += 37.0f)
        {
            gui_move(&made.fixture, x, x * 0.7f);
        }
        if (pass == 1)
        {
            TB_TEST_EXPECT_UINT(tb_memory_allocations_made() - made_before, ==, 0);
        }
    }
    tb_gui_stats_of(made.fixture.gui, &stats);
    const size_t layouts = stats.layouts;
    for (int frame = 0; frame < 10; frame++)
    {
        gui_update(&made.fixture);
        tb_gui_stats_of(made.fixture.gui, &stats);
        TB_TEST_EXPECT_UINT(stats.allocations, ==, 0);
    }
    TB_TEST_EXPECT_UINT(stats.layouts, ==, layouts);
    close_dock(&made);
}

/* A dock of many panels is laid out when it changes, and not again: a tab
 * chosen is one layout. */
TB_TEST(gui_dock, a_dock_of_many_panels_keeps_its_layout)
{
    dock_case made = TB_ZERO;
    char id[16] = {0};
    tb_gui_stats stats = {0};

    open_dock(&made);
    for (int index = 0; index < 30; index++)
    {
        const tb_dock_side side = (tb_dock_side)(index % 5);
        id[0] = (char)('a' + index / 10);
        id[1] = (char)('0' + index % 10);
        (void)add_panel(&made, id, index > 0 && side != TB_DOCK_TAB ? "a0" : NULL, side, 0.3f);
    }
    (void)add_panel(&made, "last", "a0", TB_DOCK_TAB, 0.0f);
    TB_TEST_EXPECT_UINT(tb_dock_panel_count(made.dock), ==, 31);
    gui_update(&made.fixture);
    tb_gui_stats_of(made.fixture.gui, &stats);
    const size_t layouts = stats.layouts;
    gui_update(&made.fixture);
    tb_gui_stats_of(made.fixture.gui, &stats);
    TB_TEST_EXPECT_UINT(stats.layouts, ==, layouts);
    TB_TEST_EXPECT(tb_dock_select(made.dock, "a0"));
    gui_update(&made.fixture);
    tb_gui_stats_of(made.fixture.gui, &stats);
    TB_TEST_EXPECT_UINT(stats.layouts, ==, layouts + 1);
    close_dock(&made);
}
