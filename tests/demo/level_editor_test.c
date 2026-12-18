/* The level editor's interface, built in a GUI without a window or a
 * renderer and driven by the events a user would make: an actor added,
 * chosen, renamed, dragged into another, a property edited, each undone
 * and redone; a handle dragged; the timeline scrubbed; the console
 * filtered; an asset dragged in; a level and a workspace saved and read. */
#include "level_editor_internal.h"

#include "level_file.h"

#include "../gui/gui_fixture.h"
#include "badger/file.h"
#include "badger/fs.h"

#include "tb_test.h"

#include <math.h>
#include <string.h>

/* The frame the editor is tested in, in units: a display it has room on. */
#define EDITOR_WIDTH 1600u
#define EDITOR_HEIGHT 1000u

typedef struct editor_case
{
    gui_fixture fixture;
    level_editor *editor;
    const level_editor_widgets *widgets;
    level_world *world;
} editor_case;

/* An editor with the sample level, laid out and updated. */
static void open_editor(editor_case *made, const char *level_path)
{
    *made = (editor_case){0};
    gui_fixture_open(&made->fixture, 1.0f);
    gui_resize(&made->fixture, EDITOR_WIDTH, EDITOR_HEIGHT, 1.0f);
    made->editor = level_editor_create(&(level_editor_desc){
        .gui = made->fixture.gui, .level_path = level_path, .generated_assets = 1000});
    made->widgets = level_editor_widgets_of(made->editor);
    made->world = level_editor_world(made->editor);
    gui_update(&made->fixture);
    gui_update(&made->fixture);
}

static void close_editor(editor_case *made)
{
    level_editor_destroy(made->editor);
    gui_fixture_close(&made->fixture);
}

/* The item of a tree with a text, anywhere in it; the root for none. */
static tb_tree_item find_item(tb_widget tree, tb_tree_item parent, const char *text)
{
    for (tb_tree_item item = tb_treeview_first_child(tree, parent); item != TB_TREE_ROOT;
         item = tb_treeview_next_sibling(tree, item))
    {
        if (tb_text_equal(tb_treeview_text(tree, item), tb_text_from_cstr(text)))
        {
            return item;
        }
        const tb_tree_item inside = find_item(tree, item, text);
        if (inside != TB_TREE_ROOT)
        {
            return inside;
        }
    }
    return TB_TREE_ROOT;
}

/* How many items a tree's item has in it, at every depth. */
static size_t count_items(tb_widget tree, tb_tree_item parent)
{
    size_t count = 0;

    for (tb_tree_item item = tb_treeview_first_child(tree, parent); item != TB_TREE_ROOT;
         item = tb_treeview_next_sibling(tree, item))
    {
        count += 1u + count_items(tree, item);
    }
    return count;
}

/* The middle of an item's row in a tree, scrolled to; the tree's own
 * column. */
static tb_vec2 row_middle(editor_case *made, tb_widget tree, tb_tree_item item)
{
    (void)tb_treeview_see(tree, item);
    gui_update(&made->fixture);
    const tb_canvas_rect rect = tb_widget_rect(tree);
    float first = -1.0f;
    float last = -1.0f;

    for (float y = rect.y; y < rect.y + rect.height; y += 1.0f)
    {
        if (tb_treeview_identify_row(tree, y) == item)
        {
            first = first < 0.0f ? y : first;
            last = y;
        }
    }
    TB_TEST_REQUIRE(first >= 0.0f);
    return (tb_vec2){rect.x + 70.0f, (first + last) * 0.5f};
}

static const level_actor *actor_named(editor_case *made, const char *name)
{
    for (size_t index = 0; index < made->world->actor_count; index++)
    {
        if (tb_str_equal(made->world->actors[index].name, name))
        {
            return &made->world->actors[index];
        }
    }
    return NULL;
}

/* Drag with the left button from one place to another, in a few moves. */
static void drag(editor_case *made, tb_vec2 from, tb_vec2 to)
{
    gui_move(&made->fixture, from.x, from.y);
    gui_press(&made->fixture, TB_MOUSE_BUTTON_LEFT);
    for (int step = 1; step <= 6; step++)
    {
        const float part = (float)step / 6.0f;
        gui_move(&made->fixture, from.x + (to.x - from.x) * part, from.y + (to.y - from.y) * part);
    }
    gui_release(&made->fixture, TB_MOUSE_BUTTON_LEFT);
    gui_update(&made->fixture);
}

/* The editor opens as an editor is arranged: the scene in the middle, the
 * hierarchy at its left, the inspector at its right, and the assets, the
 * console, the timeline and the profiler under it; every actor of the
 * level is in the hierarchy; and an update at rest allocates nothing. */
TB_TEST(level_editor, the_editor_opens_with_every_panel_docked)
{
    editor_case made = {0};
    tb_gui_stats stats = {0};
    tb_dock_panel_info info = {0};

    open_editor(&made, NULL);
    const tb_widget dock = made.widgets->dock;
    TB_TEST_EXPECT_UINT(tb_dock_panel_count(dock), ==, LEVEL_PANEL_COUNT);
    for (size_t panel = 0; panel < LEVEL_PANEL_COUNT; panel++)
    {
        TB_TEST_EXPECT(tb_dock_panel_find(dock, level_panel_id((level_panel)panel), &info));
    }
    const tb_canvas_rect scene = tb_widget_rect(made.widgets->surface);
    const tb_canvas_rect hierarchy = tb_widget_rect(made.widgets->hierarchy);
    const tb_canvas_rect inspector = tb_widget_rect(made.widgets->inspector);
    const tb_canvas_rect assets = tb_widget_rect(made.widgets->asset_grid);
    TB_TEST_EXPECT_FLOAT(scene.width, >, 600.0f);
    TB_TEST_EXPECT_FLOAT(scene.height, >, 400.0f);
    TB_TEST_EXPECT_FLOAT(hierarchy.x + hierarchy.width, <=, scene.x + 1.0f);
    TB_TEST_EXPECT_FLOAT(inspector.x, >=, scene.x + scene.width - 1.0f);
    TB_TEST_EXPECT_FLOAT(assets.y, >=, scene.y + scene.height - 1.0f);
    TB_TEST_EXPECT_FLOAT(assets.x, >=, scene.x - 1.0f);
    /* The gizmo is over the scene, in its top right corner. */
    const tb_canvas_rect gizmo = tb_widget_rect(made.widgets->gizmo);
    TB_TEST_EXPECT_FLOAT(gizmo.x, >, scene.x + scene.width * 0.5f);
    TB_TEST_EXPECT_FLOAT(gizmo.y, <, scene.y + scene.height * 0.5f);
    /* The level's twelve actors, at the top of the hierarchy. */
    TB_TEST_EXPECT_UINT(count_items(made.widgets->hierarchy, TB_TREE_ROOT), ==, 12);
    TB_TEST_EXPECT(find_item(made.widgets->hierarchy, TB_TREE_ROOT, "Player") != TB_TREE_ROOT);
    TB_TEST_EXPECT(find_item(made.widgets->hierarchy, TB_TREE_ROOT, "Crate 3") != TB_TREE_ROOT);
    TB_TEST_EXPECT(tb_text_equal(tb_widget_text(made.widgets->inspector_title),
                                 TB_TEXT("Nothing selected")));
    TB_TEST_EXPECT(tb_text_equal(tb_widget_text(made.widgets->status), TB_TEXT("Ready.")));
    TB_TEST_EXPECT(!level_editor_modified(made.editor));
    /* Nothing is to be undone, and the menu says so. */
    TB_TEST_EXPECT(tb_text_equal(
        tb_menu_item_label(made.widgets->edit_menu, made.widgets->undo_item), TB_TEXT("Undo")));
    /* At rest: the thumbnails in view have been drawn, and nothing moves. */
    for (int frame = 0; frame < 30; frame++)
    {
        gui_update(&made.fixture);
    }
    tb_gui_stats_of(made.fixture.gui, &stats);
    TB_TEST_EXPECT_UINT(stats.allocations, ==, 0);
    close_editor(&made);
}
