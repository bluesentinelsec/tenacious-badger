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

#include "badger/test.h"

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
    *made = TB_LITERAL(editor_case) TB_ZERO;
    gui_fixture_open(&made->fixture, 1.0f);
    gui_resize(&made->fixture, EDITOR_WIDTH, EDITOR_HEIGHT, 1.0f);
    made->editor =
        level_editor_create(TB_TEMPORARY(level_editor_desc, .gui = made->fixture.gui,
                                         .level_path = level_path, .generated_assets = 1000));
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
    return TB_LITERAL(tb_vec2){rect.x + 70.0f, (first + last) * 0.5f};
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
    editor_case made = TB_ZERO;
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
    TB_TEST_EXPECT(
        tb_text_equal(tb_widget_text(made.widgets->inspector_title), TB_TEXT("Nothing selected")));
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

/* The text of an item of the Edit menu. */
static tb_text edit_label(const editor_case *made, size_t item)
{
    return tb_menu_item_label(made->widgets->edit_menu, item);
}

/* Bring a panel's tab to the front, and lay it out. */
static void show_panel(editor_case *made, level_panel panel)
{
    TB_TEST_REQUIRE(tb_dock_select(made->widgets->dock, level_panel_id(panel)));
    gui_update(&made->fixture);
    gui_update(&made->fixture);
}

/* Type a command in the console's command line, and run it with Enter. */
static void type_command(editor_case *made, const char *command)
{
    gui_click(&made->fixture, gui_middle(tb_widget_rect(made->widgets->console_entry)));
    gui_type(&made->fixture, command);
    gui_key(&made->fixture, TB_KEY_ENTER, 0);
    gui_update(&made->fixture);
}

/* An actor is added from the console's command line, chosen in the
 * hierarchy, renamed in place and deleted with the keyboard; each is a
 * step, named in the Edit menu, undone and redone by its accelerator; and
 * the hierarchy and the inspector show the level after each. */
TB_TEST(level_editor, an_actor_is_added_chosen_renamed_and_deleted_and_each_is_undone)
{
    editor_case made = TB_ZERO;

    open_editor(&made, NULL);
    const tb_widget tree = made.widgets->hierarchy;
    show_panel(&made, LEVEL_PANEL_CONSOLE);
    type_command(&made, "add crate");
    TB_TEST_EXPECT_UINT(made.world->actor_count, ==, 13);
    const level_actor *const crate = actor_named(&made, "Crate 4");
    TB_TEST_REQUIRE(crate != NULL);
    const uint32_t crate_id = crate->id;
    /* What was added is chosen, in the level, the tree and the inspector. */
    TB_TEST_EXPECT_UINT(level_editor_primary(made.editor), ==, crate_id);
    const tb_tree_item added = find_item(tree, TB_TREE_ROOT, "Crate 4");
    TB_TEST_REQUIRE(added != TB_TREE_ROOT);
    TB_TEST_EXPECT(tb_treeview_selected(tree, added));
    TB_TEST_EXPECT(tb_text_equal(tb_widget_text(made.widgets->inspector_title), TB_TEXT("Crate")));
    TB_TEST_EXPECT(level_editor_modified(made.editor));
    TB_TEST_EXPECT(tb_text_equal(tb_widget_text(made.widgets->title),
                                 TB_TEXT("Untitled level \xe2\x80\xa2 Modified")));
    TB_TEST_EXPECT(
        tb_text_equal(edit_label(&made, made.widgets->undo_item), TB_TEXT("Undo Add Crate")));
    TB_TEST_EXPECT(tb_text_equal(edit_label(&made, made.widgets->redo_item), TB_TEXT("Redo")));

    /* A click on another row chooses it. */
    const tb_tree_item enemy_item = find_item(tree, TB_TREE_ROOT, "Enemy 2");
    const uint32_t enemy_id = actor_named(&made, "Enemy 2")->id;
    gui_click(&made.fixture, row_middle(&made, tree, enemy_item));
    gui_update(&made.fixture);
    TB_TEST_EXPECT_UINT(level_editor_primary(made.editor), ==, enemy_id);
    TB_TEST_EXPECT(tb_text_equal(tb_widget_text(made.widgets->inspector_title), TB_TEXT("Enemy")));
    TB_TEST_EXPECT_UINT(tb_inspector_row_count(made.widgets->inspector), ==, 9);

    /* F2 renames it in place: its name is selected, and typing replaces it. */
    gui_key(&made.fixture, TB_KEY_F2, 0);
    TB_TEST_EXPECT(tb_treeview_editing(tree) == enemy_item);
    gui_type(&made.fixture, "Guard");
    gui_key(&made.fixture, TB_KEY_ENTER, 0);
    gui_update(&made.fixture);
    TB_TEST_EXPECT(tb_treeview_editing(tree) == TB_TREE_ROOT);
    TB_TEST_EXPECT_STRING(level_find_actor(made.world, enemy_id)->name, ==, "Guard");
    TB_TEST_EXPECT(
        tb_text_equal(edit_label(&made, made.widgets->undo_item), TB_TEXT("Undo Rename Enemy 2")));
    /* Control+Z takes the rename back, and the tree shows the level. */
    gui_key(&made.fixture, TB_KEY_Z, TB_MODIFIER_CONTROL);
    gui_update(&made.fixture);
    TB_TEST_EXPECT_STRING(level_find_actor(made.world, enemy_id)->name, ==, "Enemy 2");
    TB_TEST_EXPECT(tb_text_equal(tb_treeview_text(tree, enemy_item), TB_TEXT("Enemy 2")));
    TB_TEST_EXPECT(
        tb_text_equal(edit_label(&made, made.widgets->redo_item), TB_TEXT("Redo Rename Enemy 2")));
    gui_key(&made.fixture, TB_KEY_Y, TB_MODIFIER_CONTROL);
    gui_update(&made.fixture);
    TB_TEST_EXPECT(tb_text_equal(tb_treeview_text(tree, enemy_item), TB_TEXT("Guard")));
    /* A name of nothing is refused, and the field stays to be typed in. */
    gui_key(&made.fixture, TB_KEY_F2, 0);
    gui_key(&made.fixture, TB_KEY_BACKSPACE, 0);
    gui_key(&made.fixture, TB_KEY_ENTER, 0);
    TB_TEST_EXPECT(tb_treeview_editing(tree) == enemy_item);
    gui_key(&made.fixture, TB_KEY_ESCAPE, 0);
    TB_TEST_EXPECT(tb_treeview_editing(tree) == TB_TREE_ROOT);
    TB_TEST_EXPECT_STRING(level_find_actor(made.world, enemy_id)->name, ==, "Guard");

    /* Control+D copies it, and the copy is chosen. */
    gui_key(&made.fixture, TB_KEY_D, TB_MODIFIER_CONTROL);
    gui_update(&made.fixture);
    TB_TEST_EXPECT_UINT(made.world->actor_count, ==, 14);
    TB_TEST_REQUIRE(actor_named(&made, "Guard copy") != NULL);
    TB_TEST_EXPECT_UINT(level_editor_primary(made.editor), ==,
                        actor_named(&made, "Guard copy")->id);
    TB_TEST_EXPECT(find_item(tree, TB_TREE_ROOT, "Guard copy") != TB_TREE_ROOT);
    /* Delete removes what is chosen; its row goes. */
    gui_key(&made.fixture, TB_KEY_DELETE, 0);
    gui_update(&made.fixture);
    TB_TEST_EXPECT_UINT(made.world->actor_count, ==, 13);
    TB_TEST_EXPECT(find_item(tree, TB_TREE_ROOT, "Guard copy") == TB_TREE_ROOT);
    TB_TEST_EXPECT_UINT(level_editor_primary(made.editor), ==, 0);
    TB_TEST_EXPECT(
        tb_text_equal(tb_widget_text(made.widgets->inspector_title), TB_TEXT("Nothing selected")));
    TB_TEST_EXPECT_UINT(tb_inspector_row_count(made.widgets->inspector), ==, 0);
    /* Taken back, it is in the tree again. */
    gui_key(&made.fixture, TB_KEY_Z, TB_MODIFIER_CONTROL);
    gui_update(&made.fixture);
    TB_TEST_EXPECT(find_item(tree, TB_TREE_ROOT, "Guard copy") != TB_TREE_ROOT);
    TB_TEST_EXPECT_UINT(count_items(tree, TB_TREE_ROOT), ==, 14);
    /* Every step taken back, the level is as it was saved. */
    for (int step = 0; step < 4; step++)
    {
        gui_key(&made.fixture, TB_KEY_Z, TB_MODIFIER_CONTROL);
    }
    gui_update(&made.fixture);
    TB_TEST_EXPECT_UINT(made.world->actor_count, ==, 12);
    TB_TEST_EXPECT_UINT(count_items(tree, TB_TREE_ROOT), ==, 12);
    TB_TEST_EXPECT(!level_editor_modified(made.editor));
    TB_TEST_EXPECT(tb_text_equal(tb_widget_text(made.widgets->title), TB_TEXT("Untitled level")));
    close_editor(&made);
}

/* An actor dragged onto another in the hierarchy is in it: the level is
 * changed, as a step, and the tree shows the level. A search shows the
 * actors whose names hold it. */
TB_TEST(level_editor, an_actor_is_dragged_into_another_in_the_hierarchy)
{
    editor_case made = TB_ZERO;

    open_editor(&made, NULL);
    const tb_widget tree = made.widgets->hierarchy;
    TB_TEST_REQUIRE(level_editor_run(made.editor, "add group"));
    gui_update(&made.fixture);
    gui_update(&made.fixture);
    const uint32_t group = actor_named(&made, "Group 1")->id;
    const uint32_t crate = actor_named(&made, "Crate 1")->id;
    const tb_tree_item group_item = find_item(tree, TB_TREE_ROOT, "Group 1");
    const tb_tree_item crate_item = find_item(tree, TB_TREE_ROOT, "Crate 1");
    TB_TEST_REQUIRE(group_item != TB_TREE_ROOT && crate_item != TB_TREE_ROOT);

    const tb_vec2 from = row_middle(&made, tree, crate_item);
    const tb_vec2 into = row_middle(&made, tree, group_item);
    drag(&made, from, into);
    gui_update(&made.fixture);
    TB_TEST_EXPECT_UINT(level_find_actor(made.world, crate)->parent, ==, group);
    TB_TEST_EXPECT(tb_treeview_parent(tree, find_item(tree, TB_TREE_ROOT, "Crate 1")) ==
                   find_item(tree, TB_TREE_ROOT, "Group 1"));
    TB_TEST_EXPECT(tb_text_equal(edit_label(&made, made.widgets->undo_item),
                                 TB_TEXT("Undo Move Crate 1 into Group 1")));
    TB_TEST_EXPECT_UINT(count_items(tree, TB_TREE_ROOT), ==, 13);
    /* Taken back, it is at the top again, where it was. */
    gui_key(&made.fixture, TB_KEY_Z, TB_MODIFIER_CONTROL);
    gui_update(&made.fixture);
    TB_TEST_EXPECT_UINT(level_find_actor(made.world, crate)->parent, ==, 0);
    TB_TEST_EXPECT(tb_treeview_parent(tree, find_item(tree, TB_TREE_ROOT, "Crate 1")) ==
                   TB_TREE_ROOT);
    gui_key(&made.fixture, TB_KEY_Y, TB_MODIFIER_CONTROL);
    gui_update(&made.fixture);
    TB_TEST_EXPECT_UINT(level_find_actor(made.world, crate)->parent, ==, group);

    /* The group cannot be put in what is in it: nothing moves. */
    const size_t steps = tb_history_undo_count(level_editor_edit(made.editor)->history);
    drag(&made, row_middle(&made, tree, find_item(tree, TB_TREE_ROOT, "Group 1")),
         row_middle(&made, tree, find_item(tree, TB_TREE_ROOT, "Crate 1")));
    gui_update(&made.fixture);
    TB_TEST_EXPECT_UINT(level_find_actor(made.world, group)->parent, ==, 0);
    TB_TEST_EXPECT_UINT(tb_history_undo_count(level_editor_edit(made.editor)->history), ==, steps);

    /* Group, from the menu's accelerator: what is chosen goes in a new
     * group, as one step. */
    const uint32_t two[] = {actor_named(&made, "Pickup 1")->id, actor_named(&made, "Pickup 2")->id};
    editor_select_many(made.editor, two, 2);
    gui_update(&made.fixture);
    TB_TEST_EXPECT(tb_treeview_selected(tree, find_item(tree, TB_TREE_ROOT, "Pickup 1")));
    TB_TEST_EXPECT(tb_treeview_selected(tree, find_item(tree, TB_TREE_ROOT, "Pickup 2")));
    gui_key(&made.fixture, TB_KEY_G, TB_MODIFIER_CONTROL);
    gui_update(&made.fixture);
    const level_actor *const second = actor_named(&made, "Group 2");
    TB_TEST_REQUIRE(second != NULL);
    TB_TEST_EXPECT_UINT(level_find_actor(made.world, two[0])->parent, ==, second->id);
    TB_TEST_EXPECT_UINT(level_find_actor(made.world, two[1])->parent, ==, second->id);
    TB_TEST_EXPECT(
        tb_text_equal(edit_label(&made, made.widgets->undo_item), TB_TEXT("Undo Group")));
    gui_key(&made.fixture, TB_KEY_Z, TB_MODIFIER_CONTROL);
    gui_update(&made.fixture);
    TB_TEST_EXPECT(actor_named(&made, "Group 2") == NULL);
    TB_TEST_EXPECT_UINT(level_find_actor(made.world, two[0])->parent, ==, 0);

    /* A search shows the pickups, and the group that holds a crate when
     * the crate is searched for. */
    gui_click(&made.fixture, gui_middle(tb_widget_rect(made.widgets->hierarchy_search)));
    gui_type(&made.fixture, "pick");
    gui_update(&made.fixture);
    gui_update(&made.fixture);
    TB_TEST_EXPECT_UINT(count_items(tree, TB_TREE_ROOT), ==, 4);
    gui_key(&made.fixture, TB_KEY_A, TB_MODIFIER_CONTROL);
    gui_type(&made.fixture, "crate 1");
    gui_update(&made.fixture);
    gui_update(&made.fixture);
    TB_TEST_EXPECT_UINT(count_items(tree, TB_TREE_ROOT), ==, 2);
    TB_TEST_EXPECT(find_item(tree, TB_TREE_ROOT, "Group 1") != TB_TREE_ROOT);
    gui_key(&made.fixture, TB_KEY_A, TB_MODIFIER_CONTROL);
    gui_key(&made.fixture, TB_KEY_BACKSPACE, 0);
    gui_update(&made.fixture);
    gui_update(&made.fixture);
    TB_TEST_EXPECT_UINT(count_items(tree, TB_TREE_ROOT), ==, 13);
    close_editor(&made);
}

/* The inspector shows the chosen actor's fields, by its kind; a field
 * typed in is the actor's, and a step that is taken back. */
TB_TEST(level_editor, a_property_is_edited_in_the_inspector_and_undone)
{
    editor_case made = TB_ZERO;

    open_editor(&made, NULL);
    const tb_widget inspector = made.widgets->inspector;
    const uint32_t enemy = actor_named(&made, "Enemy 1")->id;
    level_editor_select(made.editor, enemy);
    gui_update(&made.fixture);
    gui_update(&made.fixture);
    /* The six fields every actor has, and an enemy's three. */
    TB_TEST_EXPECT_UINT(tb_inspector_row_count(inspector), ==, 9);
    TB_TEST_EXPECT(tb_widget_class_of(tb_inspector_editor(inspector, 0)) == tb_entry_class());
    TB_TEST_EXPECT(tb_widget_class_of(tb_inspector_editor(inspector, 2)) == tb_vector_class());
    TB_TEST_EXPECT(tb_widget_class_of(tb_inspector_editor(inspector, 5)) == tb_colorbutton_class());
    TB_TEST_EXPECT(tb_widget_class_of(tb_inspector_editor(inspector, 8)) == tb_combobox_class());

    /* Speed, typed over. */
    const tb_canvas_rect speed = tb_widget_rect(tb_inspector_editor(inspector, 6));
    const float before = level_find_actor(made.world, enemy)->speed;
    gui_click(&made.fixture, TB_LITERAL(tb_vec2){speed.x + 14.0f, speed.y + speed.height * 0.5f});
    gui_key(&made.fixture, TB_KEY_A, TB_MODIFIER_CONTROL);
    gui_type(&made.fixture, "5");
    gui_key(&made.fixture, TB_KEY_ENTER, 0);
    gui_update(&made.fixture);
    TB_TEST_EXPECT_FLOAT(level_find_actor(made.world, enemy)->speed, ==, 5.0f);
    TB_TEST_EXPECT(
        tb_text_equal(edit_label(&made, made.widgets->undo_item), TB_TEXT("Undo Speed")));
    /* While the focus is in a field, Control+Z is the field's own: the
     * level's Undo is reached once the focus has left it, as a click in
     * the scene takes it. */
    tb_gui_clear_focus(made.fixture.gui);
    gui_key(&made.fixture, TB_KEY_Z, TB_MODIFIER_CONTROL);
    gui_update(&made.fixture);
    TB_TEST_EXPECT_FLOAT(level_find_actor(made.world, enemy)->speed, ==, before);
    gui_key(&made.fixture, TB_KEY_Y, TB_MODIFIER_CONTROL);
    gui_update(&made.fixture);
    TB_TEST_EXPECT_FLOAT(level_find_actor(made.world, enemy)->speed, ==, 5.0f);

    /* Hidden, by its check: the hierarchy lists it again. */
    const uint64_t version = made.world->actors_version;
    const tb_canvas_rect hidden = tb_widget_rect(tb_inspector_editor(inspector, 1));
    gui_click(&made.fixture,
              TB_LITERAL(tb_vec2){hidden.x + 10.0f, hidden.y + hidden.height * 0.5f});
    gui_update(&made.fixture);
    TB_TEST_EXPECT(level_find_actor(made.world, enemy)->hidden);
    TB_TEST_EXPECT(made.world->actors_version > version);
    tb_gui_clear_focus(made.fixture.gui);
    gui_key(&made.fixture, TB_KEY_Z, TB_MODIFIER_CONTROL);
    gui_update(&made.fixture);
    TB_TEST_EXPECT(!level_find_actor(made.world, enemy)->hidden);

    /* Its name, which the hierarchy shows when it is taken. */
    const tb_canvas_rect name = tb_widget_rect(tb_inspector_editor(inspector, 0));
    gui_click(&made.fixture, TB_LITERAL(tb_vec2){name.x + 14.0f, name.y + name.height * 0.5f});
    gui_key(&made.fixture, TB_KEY_A, TB_MODIFIER_CONTROL);
    gui_type(&made.fixture, "Sentry");
    gui_key(&made.fixture, TB_KEY_ENTER, 0);
    gui_update(&made.fixture);
    gui_update(&made.fixture);
    TB_TEST_EXPECT_STRING(level_find_actor(made.world, enemy)->name, ==, "Sentry");
    TB_TEST_EXPECT(find_item(made.widgets->hierarchy, TB_TREE_ROOT, "Sentry") != TB_TREE_ROOT);

    /* Another kind has other fields: a pickup its value, a group none. */
    level_editor_select(made.editor, actor_named(&made, "Pickup 1")->id);
    gui_update(&made.fixture);
    TB_TEST_EXPECT_UINT(tb_inspector_row_count(inspector), ==, 7);
    TB_TEST_EXPECT(tb_text_equal(tb_widget_text(made.widgets->inspector_title), TB_TEXT("Pickup")));
    TB_TEST_REQUIRE(level_editor_run(made.editor, "add group"));
    gui_update(&made.fixture);
    TB_TEST_EXPECT_UINT(tb_inspector_row_count(inspector), ==, 6);
    /* What the level changes without the inspector is read again. */
    level_editor_select(made.editor, enemy);
    gui_update(&made.fixture);
    level_find_actor(made.world, enemy)->sight = 3.0f;
    gui_update(&made.fixture);
    tb_gui_value shown = TB_ZERO;
    TB_TEST_REQUIRE(tb_widget_get(tb_inspector_editor(inspector, 7), "value", &shown));
    TB_TEST_EXPECT_FLOAT(shown.number, ==, 3.0f);
    close_editor(&made);
}

/* A click in the scene chooses the actor under it; a handle dragged moves
 * it along the handle's axis, and nowhere else; and the move is a step. */
TB_TEST(level_editor, a_handle_over_the_scene_moves_the_actor_along_its_axis)
{
    editor_case made = TB_ZERO;
    tb_vec2 middle = {0};
    tb_vec2 tip = {0};

    open_editor(&made, NULL);
    const tb_widget surface = made.widgets->surface;
    const tb_camera camera = level_editor_scene_of(made.editor, 0.0f).camera;
    const uint32_t crate = actor_named(&made, "Crate 3")->id;
    const level_actor placed = *level_find_actor(made.world, crate);
    const tb_vec3 center = level_actor_center(made.world, &placed);
    const float length = made.editor->distance * EDITOR_HANDLE_LENGTH;

    /* A click on it chooses it, and its handles are over it. */
    TB_TEST_REQUIRE(tb_surface_place(surface, &camera, center, &middle));
    gui_click(&made.fixture, middle);
    gui_update(&made.fixture);
    TB_TEST_EXPECT_UINT(level_editor_primary(made.editor), ==, crate);
    /* The X handle, taken near its tip and dragged its own length on. */
    TB_TEST_REQUIRE(tb_surface_place(
        surface, &camera, tb_vec3_add(center, TB_LITERAL(tb_vec3){length, 0.0f, 0.0f}), &tip));
    tb_vec2 taken = {0};
    tb_vec2 let_go = {0};
    TB_TEST_REQUIRE(tb_surface_place(
        surface, &camera, tb_vec3_add(center, TB_LITERAL(tb_vec3){length * 0.85f, 0.0f, 0.0f}),
        &taken));
    TB_TEST_REQUIRE(tb_surface_place(
        surface, &camera, tb_vec3_add(center, TB_LITERAL(tb_vec3){length * 1.85f, 0.0f, 0.0f}),
        &let_go));
    TB_TEST_EXPECT_FLOAT(hypotf(tip.x - middle.x, tip.y - middle.y), >, 20.0f);
    gui_move(&made.fixture, taken.x, taken.y);
    TB_TEST_EXPECT_UINT(made.editor->hot, ==, EDITOR_HANDLE_X);
    drag(&made, taken, let_go);
    const level_actor *moved = level_find_actor(made.world, crate);
    TB_TEST_EXPECT_FLOAT_NEAR(moved->x, placed.x + length, 0.05f);
    TB_TEST_EXPECT_FLOAT(moved->z, ==, placed.z);
    TB_TEST_EXPECT_FLOAT(moved->lift, ==, 0.0f);
    TB_TEST_EXPECT(
        tb_text_equal(edit_label(&made, made.widgets->undo_item), TB_TEXT("Undo Move Crate 3")));
    gui_key(&made.fixture, TB_KEY_Z, TB_MODIFIER_CONTROL);
    gui_update(&made.fixture);
    moved = level_find_actor(made.world, crate);
    TB_TEST_EXPECT_FLOAT(moved->x, ==, placed.x);

    /* The Y handle lifts it off the ground. */
    TB_TEST_REQUIRE(tb_surface_place(
        surface, &camera, tb_vec3_add(center, TB_LITERAL(tb_vec3){0.0f, length * 0.85f, 0.0f}),
        &taken));
    TB_TEST_REQUIRE(tb_surface_place(
        surface, &camera, tb_vec3_add(center, TB_LITERAL(tb_vec3){0.0f, length * 1.85f, 0.0f}),
        &let_go));
    drag(&made, taken, let_go);
    moved = level_find_actor(made.world, crate);
    TB_TEST_EXPECT_FLOAT_NEAR(moved->lift, length, 0.05f);
    TB_TEST_EXPECT_FLOAT(moved->x, ==, placed.x);
    TB_TEST_EXPECT(
        tb_text_equal(edit_label(&made, made.widgets->undo_item), TB_TEXT("Undo Lift Crate 3")));
    gui_key(&made.fixture, TB_KEY_Z, TB_MODIFIER_CONTROL);
    gui_update(&made.fixture);

    /* Dragged by its middle, it follows the mouse over the ground. */
    drag(&made, middle, TB_LITERAL(tb_vec2){middle.x - 120.0f, middle.y - 40.0f});
    moved = level_find_actor(made.world, crate);
    TB_TEST_EXPECT(moved->x != placed.x && moved->z != placed.z);
    TB_TEST_EXPECT_FLOAT(moved->lift, ==, 0.0f);
    gui_key(&made.fixture, TB_KEY_Z, TB_MODIFIER_CONTROL);
    gui_update(&made.fixture);
    TB_TEST_EXPECT_FLOAT(level_find_actor(made.world, crate)->z, ==, placed.z);
    /* A click on the ground chooses nothing. */
    const tb_canvas_rect scene = tb_widget_rect(surface);
    gui_click(&made.fixture, TB_LITERAL(tb_vec2){scene.x + 30.0f, scene.y + scene.height * 0.5f});
    gui_update(&made.fixture);
    TB_TEST_EXPECT_UINT(level_editor_primary(made.editor), ==, 0);
    /* The gizmo, over the scene, takes its own clicks: its Y looks down. */
    const tb_canvas_rect gizmo = tb_widget_rect(made.widgets->gizmo);
    const tb_vec3 seen =
        tb_mat4_transform_direction(tb_camera_view(&camera), TB_LITERAL(tb_vec3){0.0f, 1.0f, 0.0f});
    const float reach = gizmo.width * 0.5f - 9.0f - 2.0f;
    gui_click(&made.fixture, TB_LITERAL(tb_vec2){gizmo.x + gizmo.width * 0.5f + seen.x * reach,
                                                 gizmo.y + gizmo.height * 0.5f - seen.y * reach});
    TB_TEST_EXPECT_FLOAT(made.editor->pitch, >, 1.4f);
    close_editor(&made);
}

/* The timeline: a click in its ruler shows that time, and the actors where
 * their keys put them; a key dragged is at another time, as a step; and
 * the mouse is mapped exactly at another zoom. */
TB_TEST(level_editor, the_timeline_is_scrubbed_and_a_key_dragged)
{
    editor_case made = TB_ZERO;

    open_editor(&made, NULL);
    const uint32_t crate = actor_named(&made, "Crate 3")->id;
    level_edit *const edit = level_editor_edit(made.editor);
    level_timeline *const timeline = level_editor_timeline(made.editor);
    level_editor_select(made.editor, crate);
    const uint32_t first = level_edit_set_key(edit, crate, 0.0f, 0.0f, 0.0f);
    const uint32_t second = level_edit_set_key(edit, crate, 2.0f, 10.0f, 0.0f);
    TB_TEST_REQUIRE(first != 0 && second != 0);
    show_panel(&made, LEVEL_PANEL_TIMELINE);
    const tb_widget canvas = made.widgets->timeline;
    const tb_canvas_rect rect = tb_widget_rect(canvas);
    TB_TEST_REQUIRE(rect.width > 400.0f && rect.height > 80.0f);
    /* The chosen actor's track, and its X and Z under it. */
    TB_TEST_EXPECT_UINT(made.editor->track_count, ==, 3);

    /* A click in the ruler at one second. */
    gui_click(&made.fixture,
              TB_LITERAL(tb_vec2){level_timeline_x(timeline, rect, 1.0f), rect.y + 8.0f});
    gui_update(&made.fixture);
    TB_TEST_EXPECT_FLOAT_NEAR(made.world->time, 1.0f, 0.01f);
    TB_TEST_EXPECT_FLOAT_NEAR(level_find_actor(made.world, crate)->x, 5.0f, 0.06f);
    /* Dragged along the ruler, the time follows the mouse. */
    drag(&made, TB_LITERAL(tb_vec2){level_timeline_x(timeline, rect, 0.5f), rect.y + 8.0f},
         TB_LITERAL(tb_vec2){level_timeline_x(timeline, rect, 1.5f), rect.y + 8.0f});
    TB_TEST_EXPECT_FLOAT_NEAR(made.world->time, 1.5f, 0.01f);
    TB_TEST_EXPECT_FLOAT_NEAR(level_find_actor(made.world, crate)->x, 7.5f, 0.06f);
    TB_TEST_EXPECT(
        tb_text_equal(tb_widget_text(made.widgets->timeline_time), TB_TEXT("1.50 s of 4.00 s")));

    /* The key at two seconds, dragged to three: chosen, moved, a step. */
    const float row = level_timeline_row_y(timeline, rect, 0) + timeline->row * 0.5f;
    drag(&made, TB_LITERAL(tb_vec2){level_timeline_x(timeline, rect, 2.0f), row},
         TB_LITERAL(tb_vec2){level_timeline_x(timeline, rect, 3.0f), row});
    TB_TEST_EXPECT_UINT(level_editor_key(made.editor), ==, second);
    TB_TEST_EXPECT_FLOAT_NEAR(level_find_key(made.world, second)->time, 3.0f, 0.011f);
    TB_TEST_EXPECT(
        tb_text_equal(edit_label(&made, made.widgets->undo_item), TB_TEXT("Undo Move Key")));
    /* The time shown did not move, and the actor is where the keys now
     * put it. */
    TB_TEST_EXPECT_FLOAT_NEAR(made.world->time, 1.5f, 0.01f);
    TB_TEST_EXPECT_FLOAT_NEAR(level_find_actor(made.world, crate)->x, 5.0f, 0.1f);
    gui_key(&made.fixture, TB_KEY_Z, TB_MODIFIER_CONTROL);
    gui_update(&made.fixture);
    TB_TEST_EXPECT_FLOAT(level_find_key(made.world, second)->time, ==, 2.0f);

    /* The wheel zooms about the mouse: the time under it stays, and a
     * click after it is at the time the ruler shows there. */
    const float under = level_timeline_x(timeline, rect, 1.0f);
    gui_move(&made.fixture, under, row);
    gui_wheel(&made.fixture, 4.0f);
    TB_TEST_EXPECT_FLOAT(timeline->view.zoom, >, 1.9f);
    TB_TEST_EXPECT_FLOAT_NEAR(level_timeline_time(timeline, rect, under), 1.0f, 2e-3f);
    gui_click(&made.fixture,
              TB_LITERAL(tb_vec2){level_timeline_x(timeline, rect, 1.25f), rect.y + 8.0f});
    gui_update(&made.fixture);
    TB_TEST_EXPECT_FLOAT_NEAR(made.world->time, 1.25f, 0.005f);

    /* The fold mark folds the X and Z tracks away. */
    gui_click(&made.fixture, TB_LITERAL(tb_vec2){rect.x + 10.0f, row});
    gui_update(&made.fixture);
    TB_TEST_EXPECT_UINT(made.editor->track_count, ==, 1);
    /* Delete, with a key chosen in the timeline, deletes the key and not
     * the actor. */
    gui_click(&made.fixture, TB_LITERAL(tb_vec2){level_timeline_x(timeline, rect, 2.0f), row});
    TB_TEST_EXPECT_UINT(level_editor_key(made.editor), ==, second);
    gui_key(&made.fixture, TB_KEY_DELETE, 0);
    gui_update(&made.fixture);
    TB_TEST_EXPECT_UINT(made.world->key_count, ==, 1);
    TB_TEST_EXPECT(level_find_actor(made.world, crate) != NULL);
    TB_TEST_EXPECT_UINT(level_editor_key(made.editor), ==, 0);
    gui_key(&made.fixture, TB_KEY_Z, TB_MODIFIER_CONTROL);
    gui_update(&made.fixture);
    TB_TEST_EXPECT_UINT(made.world->key_count, ==, 2);

    /* Play moves the time on with each update, and the actor with it. */
    gui_click(&made.fixture,
              TB_LITERAL(tb_vec2){level_timeline_x(timeline, rect, 0.0f), rect.y + 8.0f});
    gui_click(&made.fixture, gui_middle(tb_widget_rect(made.widgets->timeline_play)));
    TB_TEST_EXPECT(made.editor->animating);
    for (int frame = 0; frame < 30; frame++)
    {
        gui_update(&made.fixture);
    }
    TB_TEST_EXPECT_FLOAT(made.world->time, >, 0.45f);
    TB_TEST_EXPECT_FLOAT(level_find_actor(made.world, crate)->x, >, 2.0f);
    TB_TEST_EXPECT(tb_text_equal(tb_widget_text(made.widgets->timeline_play), TB_TEXT("Pause")));
    gui_click(&made.fixture, gui_middle(tb_widget_rect(made.widgets->timeline_play)));
    TB_TEST_EXPECT(!made.editor->animating);
    close_editor(&made);
}

/* The console: lines of each severity, shown by the checks and the search;
 * a command line that completes and recalls; rows copied; and a hundred
 * thousand lines that cost what the window shows of them. */
TB_TEST(level_editor, the_console_is_filtered_searched_and_typed_in)
{
    editor_case made = TB_ZERO;
    tb_gui_stats stats = {0};

    open_editor(&made, NULL);
    const level_console *const console = level_editor_console(made.editor);
    const tb_widget table = made.widgets->console_table;
    show_panel(&made, LEVEL_PANEL_CONSOLE);
    TB_TEST_REQUIRE(level_editor_run(made.editor, "log 500"));
    gui_update(&made.fixture);
    TB_TEST_EXPECT_UINT(console->line_count, >, 500);
    TB_TEST_EXPECT_UINT(tb_table_view_row_count(table), ==, console->line_count);
    /* Without information, the rest. */
    gui_click(&made.fixture,
              gui_middle(tb_widget_rect(made.widgets->console_filters[LEVEL_LOG_INFO])));
    gui_update(&made.fixture);
    gui_update(&made.fixture);
    TB_TEST_EXPECT_UINT(tb_table_view_row_count(table), ==,
                        console->line_count - console->counts[LEVEL_LOG_INFO]);
    /* Searched: the errors are the lines that speak of a shader. */
    gui_click(&made.fixture, gui_middle(tb_widget_rect(made.widgets->console_search)));
    gui_type(&made.fixture, "SHADER");
    gui_update(&made.fixture);
    gui_update(&made.fixture);
    TB_TEST_EXPECT_UINT(tb_table_view_row_count(table), ==, console->counts[LEVEL_LOG_ERROR]);
    TB_TEST_EXPECT_UINT(console->counts[LEVEL_LOG_ERROR], ==, 5);
    /* Rows chosen are copied as lines. */
    TB_TEST_REQUIRE(tb_table_view_select(table, tb_table_view_row_at(table, 0), true));
    TB_TEST_EXPECT_UINT(tb_table_view_copy_rows(table), ==, 1);
    const tb_text copied = tb_gui_clipboard(made.fixture.gui);
    TB_TEST_REQUIRE(copied.length > 30);
    TB_TEST_EXPECT(memcmp(copied.bytes + copied.length - 5, "(97)\n", 5) == 0);
    tb_table_view_clear_selection(table);
    gui_key(&made.fixture, TB_KEY_A, TB_MODIFIER_CONTROL);
    gui_key(&made.fixture, TB_KEY_BACKSPACE, 0);
    gui_click(&made.fixture,
              gui_middle(tb_widget_rect(made.widgets->console_filters[LEVEL_LOG_INFO])));
    gui_update(&made.fixture);
    gui_update(&made.fixture);
    TB_TEST_EXPECT_UINT(tb_table_view_row_count(table), ==, console->line_count);

    /* The command line: Tab completes a name begun, Enter runs it, and Up
     * recalls it. */
    gui_click(&made.fixture, gui_middle(tb_widget_rect(made.widgets->console_entry)));
    gui_type(&made.fixture, "he");
    gui_key(&made.fixture, TB_KEY_TAB, 0);
    TB_TEST_EXPECT(tb_text_equal(tb_var_get_text(made.editor->console_command), TB_TEXT("help")));
    /* The focus stayed in the command line: Tab was its own. */
    tb_gui_stats_of(made.fixture.gui, &stats);
    TB_TEST_EXPECT(tb_widget_equal(stats.focus, made.widgets->console_entry));
    const size_t before = console->line_count;
    gui_key(&made.fixture, TB_KEY_ENTER, 0);
    gui_update(&made.fixture);
    TB_TEST_EXPECT_UINT(console->line_count, >, before + 10);
    TB_TEST_EXPECT_UINT(tb_var_get_text(made.editor->console_command).length, ==, 0);
    gui_key(&made.fixture, TB_KEY_UP, 0);
    TB_TEST_EXPECT(tb_text_equal(tb_var_get_text(made.editor->console_command), TB_TEXT("help")));
    gui_key(&made.fixture, TB_KEY_UP, 0);
    TB_TEST_EXPECT(
        tb_text_equal(tb_var_get_text(made.editor->console_command), TB_TEXT("log 500")));
    gui_key(&made.fixture, TB_KEY_DOWN, 0);
    gui_key(&made.fixture, TB_KEY_DOWN, 0);
    TB_TEST_EXPECT_UINT(tb_var_get_text(made.editor->console_command).length, ==, 0);
    /* Two names begin with "d": each Tab is the next. */
    gui_type(&made.fixture, "d");
    gui_key(&made.fixture, TB_KEY_TAB, 0);
    TB_TEST_EXPECT(tb_text_equal(tb_var_get_text(made.editor->console_command), TB_TEXT("delete")));
    gui_key(&made.fixture, TB_KEY_TAB, 0);
    TB_TEST_EXPECT(
        tb_text_equal(tb_var_get_text(made.editor->console_command), TB_TEXT("duplicate")));
    gui_key(&made.fixture, TB_KEY_A, TB_MODIFIER_CONTROL);
    gui_key(&made.fixture, TB_KEY_BACKSPACE, 0);
    /* A command that is none is an error in the log. */
    type_command(&made, "fly");
    TB_TEST_EXPECT_UINT(console->lines[console->line_count - 1u].severity, ==, LEVEL_LOG_ERROR);

    /* A hundred thousand lines: no widget each, and a frame draws what is
     * in view. */
    tb_gui_stats_of(made.fixture.gui, &stats);
    const size_t widgets = stats.widgets;
    TB_TEST_REQUIRE(level_editor_run(made.editor, "log 100000"));
    gui_update(&made.fixture);
    gui_update(&made.fixture);
    TB_TEST_EXPECT_UINT(console->line_count, >, 100000);
    TB_TEST_EXPECT_UINT(tb_table_view_row_count(table), ==, console->line_count);
    tb_gui_stats_of(made.fixture.gui, &stats);
    TB_TEST_EXPECT_UINT(stats.widgets, ==, widgets);
    TB_TEST_EXPECT_UINT(stats.commands, <, 3000);
    TB_TEST_REQUIRE(level_editor_run(made.editor, "clear"));
    gui_update(&made.fixture);
    TB_TEST_EXPECT_UINT(tb_table_view_row_count(table), ==, 0);
    close_editor(&made);
}

/* The assets: thumbnails are drawn a few an update, for the items in view,
 * while the GUI goes on and nothing is laid out again; an actor dragged
 * from the grid into the scene is added where it lands; and a material
 * dropped on an actor colors it. */
TB_TEST(level_editor, an_asset_is_dragged_into_the_scene)
{
    editor_case made = TB_ZERO;
    tb_gui_stats before = {0};
    tb_gui_stats after = {0};
    tb_vec2 place = {0};

    gui_fixture_open(&made.fixture, 1.0f);
    gui_resize(&made.fixture, EDITOR_WIDTH, EDITOR_HEIGHT, 1.0f);
    made.editor = level_editor_create(TB_TEMPORARY(level_editor_desc, .gui = made.fixture.gui));
    made.widgets = level_editor_widgets_of(made.editor);
    made.world = level_editor_world(made.editor);
    const level_assets *const assets = level_editor_assets(made.editor);
    const tb_widget grid = made.widgets->asset_grid;

    /* The first update asks for the thumbnails in view; each update after
     * draws two, and lays nothing out. */
    gui_update(&made.fixture);
    gui_update(&made.fixture);
    const size_t wanted = assets->wanted_count + assets->ready;
    TB_TEST_EXPECT_UINT(wanted, >, 6);
    TB_TEST_EXPECT_UINT(wanted, <, 100);
    TB_TEST_EXPECT_UINT(assets->ready, <=, 4);
    tb_gui_stats_of(made.fixture.gui, &before);
    const size_t ready = assets->ready;
    for (int frame = 0; frame < 3; frame++)
    {
        gui_update(&made.fixture);
    }
    tb_gui_stats_of(made.fixture.gui, &after);
    TB_TEST_EXPECT_UINT(assets->ready, ==, ready + 6);
    TB_TEST_EXPECT_UINT(after.layouts, ==, before.layouts);
    for (int frame = 0; frame < 60; frame++)
    {
        gui_update(&made.fixture);
    }
    /* All that were in view, and none of the thousand that were not. */
    TB_TEST_EXPECT_UINT(assets->wanted_count, ==, 0);
    TB_TEST_EXPECT_UINT(assets->ready, ==, wanted);
    TB_TEST_EXPECT_UINT(assets->count, >, 1000);

    /* The Enemy, dragged to the middle of the scene. */
    const tb_canvas_rect scene = tb_widget_rect(made.widgets->surface);
    const tb_canvas_rect enemy = tb_iconview_item_rect(grid, 1);
    drag(&made, gui_middle(enemy), gui_middle(scene));
    TB_TEST_EXPECT_UINT(level_count_of(made.world, LEVEL_ENEMY), ==, 4);
    const level_actor *const added = actor_named(&made, "Enemy 4");
    TB_TEST_REQUIRE(added != NULL);
    TB_TEST_EXPECT_UINT(level_editor_primary(made.editor), ==, added->id);
    TB_TEST_EXPECT_FLOAT_NEAR(added->x, 0.0f, 0.6f);
    TB_TEST_EXPECT_FLOAT_NEAR(added->z, 0.0f, 0.6f);
    TB_TEST_EXPECT(
        tb_text_equal(tb_menu_item_label(made.widgets->edit_menu, made.widgets->undo_item),
                      TB_TEXT("Undo Add Enemy")));

    /* The search finds Gold among a thousand; dropped on a crate, it is
     * the crate's color, as a step. */
    gui_click(&made.fixture, gui_middle(tb_widget_rect(made.widgets->asset_search)));
    gui_type(&made.fixture, "gold");
    gui_update(&made.fixture);
    gui_update(&made.fixture);
    TB_TEST_REQUIRE(assets->shown_count == 1);
    const tb_vec4 gold = assets->assets[assets->shown[0]].color;
    const uint32_t crate = actor_named(&made, "Crate 3")->id;
    const tb_vec4 wood = level_find_actor(made.world, crate)->color;
    const tb_camera camera = level_editor_scene_of(made.editor, 0.0f).camera;
    TB_TEST_REQUIRE(tb_surface_place(
        made.widgets->surface, &camera,
        level_actor_center(made.world, level_find_actor(made.world, crate)), &place));
    drag(&made, gui_middle(tb_iconview_item_rect(grid, 0)), place);
    TB_TEST_EXPECT_FLOAT(level_find_actor(made.world, crate)->color.x, ==, gold.x);
    TB_TEST_EXPECT_FLOAT(level_find_actor(made.world, crate)->color.z, ==, gold.z);
    TB_TEST_EXPECT_UINT(level_editor_primary(made.editor), ==, crate);
    gui_key(&made.fixture, TB_KEY_Z, TB_MODIFIER_CONTROL);
    gui_update(&made.fixture);
    TB_TEST_EXPECT_FLOAT(level_find_actor(made.world, crate)->color.x, ==, wood.x);
    /* The item chosen is previewed. */
    gui_click(&made.fixture, gui_middle(tb_iconview_item_rect(grid, 0)));
    gui_update(&made.fixture);
    TB_TEST_EXPECT(tb_text_equal(tb_widget_text(made.editor->asset_name.widget), TB_TEXT("Gold")));

    /* A folder shows what is in it. */
    (void)tb_var_set_text(made.editor->asset_search, "");
    gui_click(&made.fixture,
              row_middle(&made, made.widgets->asset_folders,
                         find_item(made.widgets->asset_folders, TB_TREE_ROOT, "Actors")));
    gui_update(&made.fixture);
    TB_TEST_EXPECT_UINT(assets->shown_count, ==, LEVEL_KIND_COUNT);
    TB_TEST_EXPECT_UINT(tb_iconview_size(grid), ==, LEVEL_KIND_COUNT);
    gui_click(&made.fixture,
              row_middle(&made, made.widgets->asset_folders,
                         find_item(made.widgets->asset_folders, TB_TREE_ROOT, "Generated")));
    gui_update(&made.fixture);
    TB_TEST_EXPECT_UINT(assets->shown_count, ==, 1000);
    close_editor(&made);
}

/* What a file dialog would answer: the path given as `user`. */
static bool choose_other(void *user, bool saving, char *path, size_t capacity)
{
    (void)saving;
    (void)tb_fmt_buffer(path, capacity, "%s", (const char *)user);
    return true;
}

static bool file_exists(const char *path)
{
    tb_fs_info info = TB_ZERO;

    return tb_fs_query(TB_LITERAL(tb_path_view){path, tb_str_length(path)}, &info) == TB_FS_OK;
}

/* A level is saved, a new one begun, and the saved one opened again; the
 * modified mark follows; and the workspace is saved and read. */
TB_TEST(level_editor, a_level_and_a_workspace_are_saved_and_read)
{
    editor_case made = TB_ZERO;
    char directory[512] = {0};
    char path[600] = {0};
    char other[600] = {0};
    tb_gui_file_error error = TB_ZERO;
    tb_stream first = {0};
    tb_stream second = {0};
    tb_stream third = {0};
    size_t first_length = 0;
    size_t second_length = 0;
    size_t third_length = 0;

    TB_TEST_REQUIRE_UINT(
        tb_fs_temp_directory(TB_LITERAL(tb_path_view){0}, directory, sizeof(directory)), ==,
        TB_FS_OK);
    (void)tb_fmt_buffer(path, sizeof(path), "%s/first.json", directory);
    (void)tb_fmt_buffer(other, sizeof(other), "%s/other.json", directory);
    open_editor(&made, path);
    const tb_widget tree = made.widgets->hierarchy;
    TB_TEST_EXPECT(tb_text_equal(tb_widget_text(made.widgets->title), TB_TEXT("first.json")));
    TB_TEST_REQUIRE(level_editor_run(made.editor, "add crate"));
    gui_update(&made.fixture);
    TB_TEST_EXPECT(tb_text_equal(tb_widget_text(made.widgets->title),
                                 TB_TEXT("first.json \xe2\x80\xa2 Modified")));
    /* Control+S saves it: it is no longer modified. */
    gui_key(&made.fixture, TB_KEY_S, TB_MODIFIER_CONTROL);
    gui_update(&made.fixture);
    TB_TEST_EXPECT(file_exists(path));
    TB_TEST_EXPECT(!level_editor_modified(made.editor));
    TB_TEST_EXPECT(tb_text_equal(tb_widget_text(made.widgets->title), TB_TEXT("first.json")));
    /* A step after it, and a step back to it. */
    TB_TEST_REQUIRE(level_editor_run(made.editor, "add enemy"));
    TB_TEST_EXPECT(level_editor_modified(made.editor));
    level_editor_undo(made.editor);
    TB_TEST_EXPECT(!level_editor_modified(made.editor));

    /* A new level has nothing in it, and nothing to take back. */
    TB_TEST_REQUIRE(level_editor_new(made.editor));
    gui_update(&made.fixture);
    TB_TEST_EXPECT_UINT(made.world->actor_count, ==, 0);
    TB_TEST_EXPECT_UINT(count_items(tree, TB_TREE_ROOT), ==, 0);
    TB_TEST_EXPECT_UINT(tb_history_undo_count(level_editor_edit(made.editor)->history), ==, 0);
    TB_TEST_EXPECT_FLOAT(level_height_at(made.world, 3.0f, 3.0f), ==, 0.0f);
    /* Control+O opens the one saved. */
    gui_key(&made.fixture, TB_KEY_O, TB_MODIFIER_CONTROL);
    gui_update(&made.fixture);
    TB_TEST_EXPECT_UINT(made.world->actor_count, ==, 13);
    TB_TEST_EXPECT_UINT(count_items(tree, TB_TREE_ROOT), ==, 13);
    TB_TEST_EXPECT(find_item(tree, TB_TREE_ROOT, "Crate 4") != TB_TREE_ROOT);
    TB_TEST_EXPECT(level_height_at(made.world, 3.0f, 3.0f) != 0.0f);
    TB_TEST_EXPECT(!level_editor_modified(made.editor));
    /* The sample level, from the File menu's command. */
    TB_TEST_REQUIRE(level_editor_run(made.editor, "new"));
    gui_update(&made.fixture);
    TB_TEST_EXPECT_UINT(count_items(tree, TB_TREE_ROOT), ==, 0);

    /* The workspace: saved, a panel moved, and read back as it was. */
    const tb_widget dock = made.widgets->dock;
    tb_stream_open_buffer(NULL, &first);
    TB_TEST_REQUIRE_UINT(tb_dock_save(dock, &first, &error), ==, TB_GUI_FILE_OK);
    const char *const first_text = (const char *)tb_stream_buffer_bytes(&first, &first_length);
    TB_TEST_REQUIRE(tb_dock_place(dock, "console", "scene", TB_DOCK_RIGHT, 0.3f));
    gui_update(&made.fixture);
    tb_stream_open_buffer(NULL, &second);
    TB_TEST_REQUIRE_UINT(tb_dock_save(dock, &second, &error), ==, TB_GUI_FILE_OK);
    const char *const second_text = (const char *)tb_stream_buffer_bytes(&second, &second_length);
    TB_TEST_EXPECT(first_length != second_length ||
                   memcmp(first_text, second_text, first_length) != 0);
    TB_TEST_REQUIRE_UINT(tb_dock_load(dock, first_text, first_length, NULL, &error), ==,
                         TB_GUI_FILE_OK);
    gui_update(&made.fixture);
    tb_stream_open_buffer(NULL, &third);
    TB_TEST_REQUIRE_UINT(tb_dock_save(dock, &third, &error), ==, TB_GUI_FILE_OK);
    const char *const third_text = (const char *)tb_stream_buffer_bytes(&third, &third_length);
    TB_TEST_EXPECT_UINT(third_length, ==, first_length);
    TB_TEST_EXPECT(memcmp(first_text, third_text, first_length) == 0);
    (void)tb_stream_close(&first);
    (void)tb_stream_close(&second);
    (void)tb_stream_close(&third);
    close_editor(&made);

    /* An editor with nowhere to keep a level says so; one with a dialog
     * saves where the dialog answers. */
    open_editor(&made, NULL);
    TB_TEST_EXPECT(!level_editor_save(made.editor));
    TB_TEST_EXPECT(!level_editor_open(made.editor));
    close_editor(&made);
    made = TB_LITERAL(editor_case) TB_ZERO;
    gui_fixture_open(&made.fixture, 1.0f);
    made.editor = level_editor_create(TB_TEMPORARY(level_editor_desc, .gui = made.fixture.gui,
                                                   .choose_path = choose_other, .user = other));
    TB_TEST_EXPECT(level_editor_save(made.editor));
    TB_TEST_EXPECT(file_exists(other));
    TB_TEST_EXPECT(level_editor_open(made.editor));
    close_editor(&made);
    TB_TEST_EXPECT_UINT(tb_fs_remove(TB_LITERAL(tb_path_view){path, tb_str_length(path)}), ==,
                        TB_FS_OK);
    TB_TEST_EXPECT_UINT(tb_fs_remove(TB_LITERAL(tb_path_view){other, tb_str_length(other)}), ==,
                        TB_FS_OK);
    TB_TEST_EXPECT_UINT(tb_fs_remove(TB_LITERAL(tb_path_view){directory, tb_str_length(directory)}),
                        ==, TB_FS_OK);
}

/* The level is played from the tool bar: the keys move the player, and
 * nothing is edited or taken back meanwhile. */
TB_TEST(level_editor, the_level_is_played_and_stopped)
{
    editor_case made = TB_ZERO;

    open_editor(&made, NULL);
    const uint32_t player = level_first_of(made.world, LEVEL_PLAYER)->id;
    const float placed = level_find_actor(made.world, player)->x;
    TB_TEST_REQUIRE(level_editor_run(made.editor, "add crate"));
    gui_click(&made.fixture, gui_middle(tb_widget_rect(made.widgets->play)));
    TB_TEST_EXPECT(made.world->playing);
    TB_TEST_EXPECT(tb_text_equal(tb_widget_text(made.widgets->play), TB_TEXT("Stop")));
    /* Its keys are the editor's, not the GUI's. */
    TB_TEST_EXPECT(level_editor_feed_key(made.editor, TB_KEY_D, true, false));
    TB_TEST_EXPECT(!level_editor_feed_key(made.editor, TB_KEY_Q, true, false));
    for (int frame = 0; frame < 20; frame++)
    {
        gui_update(&made.fixture);
    }
    TB_TEST_EXPECT(level_find_actor(made.world, player)->x != placed);
    /* Nothing is edited meanwhile. */
    const size_t actors = made.world->actor_count;
    level_editor_undo(made.editor);
    level_editor_delete(made.editor);
    (void)level_editor_run(made.editor, "add enemy");
    TB_TEST_EXPECT_UINT(made.world->actor_count, ==, actors);
    /* F5 stops it: every actor is back where it was placed. */
    TB_TEST_EXPECT(level_editor_feed_key(made.editor, TB_KEY_F5, true, false));
    TB_TEST_EXPECT(!made.world->playing);
    TB_TEST_EXPECT_FLOAT(level_find_actor(made.world, player)->x, ==, placed);
    TB_TEST_EXPECT(!level_editor_feed_key(made.editor, TB_KEY_D, true, false));
    close_editor(&made);
}

/* Ten thousand actors: the hierarchy lists them all, draws the rows in
 * view, and is brought into step with one that changed by a handful of
 * allocations, not ten thousand. */
TB_TEST(level_editor, ten_thousand_actors_are_listed_and_edited)
{
    editor_case made = TB_ZERO;
    tb_gui_stats stats = {0};
    size_t regions = 0;
    size_t resting = SIZE_MAX;

    open_editor(&made, NULL);
    const tb_widget tree = made.widgets->hierarchy;
    level_edit *const edit = level_editor_edit(made.editor);
    TB_TEST_REQUIRE(level_editor_run(made.editor, "generate 10000"));
    gui_update(&made.fixture);
    gui_update(&made.fixture);
    TB_TEST_EXPECT_UINT(made.world->actor_count, ==, 10416);
    TB_TEST_EXPECT_UINT(count_items(tree, TB_TREE_ROOT), ==, 10416);
    for (tb_tree_item item = tb_treeview_first_child(tree, TB_TREE_ROOT); item != TB_TREE_ROOT;
         item = tb_treeview_next_sibling(tree, item))
    {
        regions++;
    }
    TB_TEST_EXPECT_UINT(regions, ==, 16);
    /* At rest it allocates nothing, and draws no more for being long. */
    for (int frame = 0; frame < 6; frame++)
    {
        gui_update(&made.fixture);
        tb_gui_stats_of(made.fixture.gui, &stats);
        resting = stats.allocations < resting ? stats.allocations : resting;
    }
    TB_TEST_EXPECT_UINT(resting, ==, 0);
    TB_TEST_EXPECT_UINT(stats.commands, <, 3000);

    /* One renamed: its item's text, and nothing rebuilt. */
    const uint32_t one = made.world->actors[5000].id;
    TB_TEST_REQUIRE(level_edit_rename(edit, one, "Renamed", 7));
    size_t made_before = tb_memory_allocations_made();
    gui_update(&made.fixture);
    TB_TEST_EXPECT_UINT(tb_memory_allocations_made() - made_before, <, 64);
    const tb_tree_item renamed = find_item(tree, TB_TREE_ROOT, "Renamed");
    TB_TEST_REQUIRE(renamed != TB_TREE_ROOT);
    /* One moved to the top: its item moved, the same item. */
    TB_TEST_EXPECT_UINT(level_edit_reparent(edit, &one, 1, 0, 0), ==, 1);
    made_before = tb_memory_allocations_made();
    gui_update(&made.fixture);
    TB_TEST_EXPECT_UINT(tb_memory_allocations_made() - made_before, <, 64);
    TB_TEST_EXPECT(tb_treeview_first_child(tree, TB_TREE_ROOT) == renamed);
    TB_TEST_EXPECT_UINT(count_items(tree, TB_TREE_ROOT), ==, 10416);

    /* All chosen and deleted is one step, and comes back whole. */
    uint32_t *const ids = (uint32_t *)tb_calloc(made.world->actor_count, sizeof(*ids));
    for (size_t index = 0; index < made.world->actor_count; index++)
    {
        ids[index] = made.world->actors[index].id;
    }
    editor_select_many(made.editor, ids, made.world->actor_count);
    tb_free(ids);
    level_editor_delete(made.editor);
    TB_TEST_EXPECT_UINT(made.world->actor_count, ==, 0);
    gui_update(&made.fixture);
    TB_TEST_EXPECT_UINT(count_items(tree, TB_TREE_ROOT), ==, 0);
    level_editor_undo(made.editor);
    TB_TEST_EXPECT_UINT(made.world->actor_count, ==, 10416);
    gui_update(&made.fixture);
    TB_TEST_EXPECT_UINT(count_items(tree, TB_TREE_ROOT), ==, 10416);
    TB_TEST_EXPECT(find_item(tree, TB_TREE_ROOT, "Renamed") != TB_TREE_ROOT);
    close_editor(&made);
}
