/* A tree view that edits: items moved to other parents and places, by a
 * program and by dragging, with a command that may refuse; an item renamed
 * in place, with a command that may refuse the new text; items with colors
 * of their own; a tree of ten thousand items that draws what is seen; and
 * a list box's items in colors of their own. */
#include "gui_fixture.h"
#include "tb_test.h"

#include "badger/fmt.h"
#include "badger/memory.h"
#include "badger/str.h"
#include "badger/ui.h"

typedef struct edit_case
{
    gui_fixture fixture;
    tb_widget tree;
    tb_tree_item world;
    tb_tree_item lights;
    tb_tree_item sun;
    tb_tree_item lamp;
    tb_tree_item meshes;
    tb_tree_item crate;
    float row;
    /* What the commands were told, and what they answer. */
    int renames;
    char renamed_to[32];
    tb_tree_item renamed;
    bool refuse_empty;
    bool destroy_on_rename;        /* the command destroys the tree */
    tb_tree_item delete_on_rename; /* the command deletes this item, unless the root */
    int moves;
    tb_tree_move moved;
    bool refuse_moves;
} edit_case;

static void on_rename(const tb_gui_event *event, void *user)
{
    edit_case *const made = user;

    TB_TEST_EXPECT_UINT(event->kind, ==, TB_GUI_EVENT_CHANGED);
    made->renames++;
    made->renamed = tb_treeview_editing(event->widget);
    (void)tb_fmt_buffer(made->renamed_to, sizeof(made->renamed_to), "%s", event->text);
    if (made->refuse_empty && event->text[0] == '\0')
    {
        tb_gui_refuse_edit(event->widget);
    }
    if (made->delete_on_rename != TB_TREE_ROOT)
    {
        TB_TEST_EXPECT(tb_treeview_delete(event->widget, made->delete_on_rename));
    }
    if (made->destroy_on_rename)
    {
        tb_widget_destroy(event->widget);
    }
}

static void on_move(const tb_gui_event *event, void *user)
{
    edit_case *const made = user;

    made->moves++;
    TB_TEST_EXPECT(tb_treeview_pending_move(event->widget, &made->moved));
    if (made->refuse_moves)
    {
        tb_treeview_refuse_move(event->widget);
    }
}

static tb_tree_item insert(edit_case *made, tb_tree_item parent, const char *text, bool open)
{
    const tb_tree_item item = tb_treeview_insert(made->tree, parent, SIZE_MAX,
                                                 &(tb_tree_item_desc){.text = text, .open = open});
    TB_TEST_REQUIRE_UINT(item, !=, TB_TREE_ROOT);
    return item;
}

/* World (open) > Lights (open) > Sun, Lamp; Meshes (closed) > Crate: five
 * rows under a heading. */
static void open_tree(edit_case *made, bool editable, bool reorderable)
{
    gui_fixture_open(&made->fixture, 1.0f);
    made->tree =
        tb_treeview(tb_gui_root(made->fixture.gui), &(tb_treeview_desc){.heading = "Name",
                                                                        .user = made,
                                                                        .editable = editable,
                                                                        .reorderable = reorderable,
                                                                        .edit_command = on_rename,
                                                                        .move_command = on_move});
    TB_TEST_REQUIRE(tb_grid(made->tree, NULL));
    made->world = insert(made, TB_TREE_ROOT, "World", true);
    made->lights = insert(made, made->world, "Lights", true);
    made->sun = insert(made, made->lights, "Sun", false);
    made->lamp = insert(made, made->lights, "Lamp", false);
    made->meshes = insert(made, made->world, "Meshes", false);
    made->crate = insert(made, made->meshes, "Crate", false);
    gui_update(&made->fixture);
    made->row = (tb_widget_natural_size(made->tree).y - 2.0f) / 6.0f;
}

/* A point on a row, a part of the way down it: 0.5 is its middle. */
static tb_vec2 row_point(const edit_case *made, size_t row, float down)
{
    const tb_canvas_rect rect = tb_widget_rect(made->tree);
    return (tb_vec2){rect.x + 150.0f, rect.y + 1.0f + made->row * ((float)row + 1.0f + down)};
}

/* Press on a row, move to a point, and let go there. */
static void drag_row(edit_case *made, size_t row, tb_vec2 to)
{
    const tb_vec2 from = row_point(made, row, 0.5f);

    gui_move(&made->fixture, from.x, from.y);
    gui_press(&made->fixture, TB_MOUSE_BUTTON_LEFT);
    /* Far enough aside to be a drag, wherever it is then taken. */
    gui_move(&made->fixture, from.x + 30.0f, from.y);
    gui_move(&made->fixture, to.x, to.y - 1.0f);
    gui_move(&made->fixture, to.x, to.y);
    gui_release(&made->fixture, TB_MOUSE_BUTTON_LEFT);
    gui_update(&made->fixture);
}

static size_t command_count(const edit_case *made)
{
    size_t count = 0;

    (void)tb_gui_commands(made->fixture.gui, &count);
    return count;
}

/* Whether a ring is drawn around a row: the mark of an item dragged that
 * would go into the row's item. */
static bool ring_at(const edit_case *made, size_t row)
{
    const float top = tb_widget_rect(made->tree).y + 1.0f + made->row * ((float)row + 1.0f);
    size_t count = 0;
    const tb_ui_command *const commands = tb_gui_commands(made->fixture.gui, &count);

    for (size_t index = 0; index < count; index++)
    {
        const float distance = commands[index].rect.y - top;
        if (commands[index].type == TB_UI_COMMAND_OUTLINE && distance > -0.5f && distance < 0.5f &&
            commands[index].rect.height < made->row * 1.5f)
        {
            return true;
        }
    }
    return false;
}

static const tb_ui_command *text_command(const gui_fixture *fixture, const char *text)
{
    size_t count = 0;
    const tb_ui_command *const commands = tb_gui_commands(fixture->gui, &count);

    for (size_t index = 0; index < count; index++)
    {
        if (commands[index].type == TB_UI_COMMAND_TEXT &&
            tb_text_equal(commands[index].text, tb_text_from_cstr(text)))
        {
            return &commands[index];
        }
    }
    return NULL;
}

/* ---------------------------------------------------------------------------
 * Moving.
 * ------------------------------------------------------------------------- */

/* An item is moved with what is in it, to another parent or another place,
 * and keeps its id and its text; a move into itself is refused. */
TB_TEST(gui_treeview_edit, a_program_moves_items_to_other_parents_and_places)
{
    edit_case made = {0};

    open_tree(&made, false, false);
    TB_TEST_EXPECT_UINT(tb_treeview_index(made.tree, made.lamp), ==, 1);
    TB_TEST_EXPECT_UINT(tb_treeview_index(made.tree, made.world), ==, 0);
    TB_TEST_EXPECT_UINT(tb_treeview_index(made.tree, TB_TREE_ROOT), ==, SIZE_MAX);
    TB_TEST_EXPECT_UINT(tb_treeview_index(made.tree, 99), ==, SIZE_MAX);

    /* Into another parent, before its children. */
    TB_TEST_REQUIRE(tb_treeview_move(made.tree, made.sun, made.meshes, 0));
    TB_TEST_EXPECT_UINT(tb_treeview_parent(made.tree, made.sun), ==, made.meshes);
    TB_TEST_EXPECT_UINT(tb_treeview_first_child(made.tree, made.meshes), ==, made.sun);
    TB_TEST_EXPECT_UINT(tb_treeview_next_sibling(made.tree, made.sun), ==, made.crate);
    TB_TEST_EXPECT_UINT(tb_treeview_first_child(made.tree, made.lights), ==, made.lamp);
    TB_TEST_EXPECT(tb_text_equal(tb_treeview_text(made.tree, made.sun), TB_TEXT("Sun")));

    /* Among its siblings: the index counts them without the item. */
    TB_TEST_REQUIRE(tb_treeview_move(made.tree, made.lights, made.world, SIZE_MAX));
    TB_TEST_EXPECT_UINT(tb_treeview_first_child(made.tree, made.world), ==, made.meshes);
    TB_TEST_EXPECT_UINT(tb_treeview_index(made.tree, made.lights), ==, 1);
    TB_TEST_REQUIRE(tb_treeview_move(made.tree, made.lights, made.world, 0));
    TB_TEST_EXPECT_UINT(tb_treeview_index(made.tree, made.lights), ==, 0);
    /* With what is in it, to the top. */
    TB_TEST_REQUIRE(tb_treeview_move(made.tree, made.meshes, TB_TREE_ROOT, 0));
    TB_TEST_EXPECT_UINT(tb_treeview_parent(made.tree, made.meshes), ==, TB_TREE_ROOT);
    TB_TEST_EXPECT_UINT(tb_treeview_parent(made.tree, made.crate), ==, made.meshes);
    TB_TEST_EXPECT_UINT(tb_treeview_index(made.tree, made.world), ==, 1);

    /* Not into itself, nor into what is in it; not the root, nor an item
     * or a parent that is not there. */
    TB_TEST_EXPECT(!tb_treeview_move(made.tree, made.world, made.world, 0));
    TB_TEST_EXPECT(!tb_treeview_move(made.tree, made.world, made.lamp, 0));
    TB_TEST_EXPECT(!tb_treeview_move(made.tree, TB_TREE_ROOT, made.world, 0));
    TB_TEST_EXPECT(!tb_treeview_move(made.tree, 99, made.world, 0));
    TB_TEST_EXPECT(!tb_treeview_move(made.tree, made.lamp, 99, 0));
    TB_TEST_EXPECT(!tb_treeview_move(tb_gui_root(made.fixture.gui), made.lamp, made.world, 0));
    TB_TEST_EXPECT_UINT(tb_treeview_parent(made.tree, made.lamp), ==, made.lights);
    gui_fixture_close(&made.fixture);
}

/* In a tree that is reorderable, an item dragged onto another goes into
 * it, and one dragged to a row's edge goes before or after its item; the
 * move command is told, and the item is where it was dropped. */
TB_TEST(gui_treeview_edit, items_are_dragged_to_another_parent_or_place)
{
    edit_case made = {0};

    open_tree(&made, false, true);
    /* Sun onto Meshes: into it, which opens it. */
    const tb_vec2 from = row_point(&made, 2, 0.5f);
    const tb_vec2 onto = row_point(&made, 4, 0.5f);
    gui_move(&made.fixture, from.x, from.y);
    gui_press(&made.fixture, TB_MOUSE_BUTTON_LEFT);
    gui_move(&made.fixture, onto.x, onto.y - 1.0f);
    const tb_gui_drag *const dragged = tb_gui_dragging(made.fixture.gui);
    TB_TEST_REQUIRE(dragged != NULL);
    TB_TEST_EXPECT_STRING(dragged->type, ==, TB_TREEVIEW_DRAG_TYPE);
    TB_TEST_EXPECT_STRING(dragged->text, ==, "Sun");
    TB_TEST_EXPECT_UINT(dragged->size, ==, sizeof(tb_tree_item));
    /* Where it would land is marked while it is over the tree. */
    gui_move(&made.fixture, onto.x, onto.y);
    gui_update(&made.fixture);
    TB_TEST_EXPECT(ring_at(&made, 4));
    gui_release(&made.fixture, TB_MOUSE_BUTTON_LEFT);
    gui_update(&made.fixture);
    TB_TEST_EXPECT(!ring_at(&made, 4));
    TB_TEST_EXPECT_INT(made.moves, ==, 1);
    TB_TEST_EXPECT_UINT(made.moved.item, ==, made.sun);
    TB_TEST_EXPECT_UINT(made.moved.parent, ==, made.meshes);
    TB_TEST_EXPECT_UINT(made.moved.index, ==, SIZE_MAX);
    TB_TEST_EXPECT_UINT(tb_treeview_parent(made.tree, made.sun), ==, made.meshes);
    TB_TEST_EXPECT_UINT(tb_treeview_index(made.tree, made.sun), ==, 1);
    TB_TEST_EXPECT(tb_treeview_is_open(made.tree, made.meshes));
    TB_TEST_EXPECT_UINT(tb_treeview_focus_item(made.tree), ==, made.sun);
    TB_TEST_EXPECT(tb_gui_dragging(made.fixture.gui) == NULL);
    /* Outside a move command, no move is pending. */
    tb_tree_move none = {.item = 7};
    TB_TEST_EXPECT(!tb_treeview_pending_move(made.tree, &none));
    TB_TEST_EXPECT_UINT(none.item, ==, TB_TREE_ROOT);

    /* The rows are World, Lights, Lamp, Meshes, Crate, Sun. Sun to the top
     * edge of Lights: before it, among World's children. */
    drag_row(&made, 5, row_point(&made, 1, 0.1f));
    TB_TEST_EXPECT_INT(made.moves, ==, 2);
    TB_TEST_EXPECT_UINT(tb_treeview_parent(made.tree, made.sun), ==, made.world);
    TB_TEST_EXPECT_UINT(tb_treeview_index(made.tree, made.sun), ==, 0);
    /* World, Sun, Lights, Lamp, Meshes, Crate. Sun to the bottom edge of
     * Meshes: after it. */
    drag_row(&made, 1, row_point(&made, 4, 0.9f));
    TB_TEST_EXPECT_UINT(tb_treeview_parent(made.tree, made.sun), ==, made.world);
    TB_TEST_EXPECT_UINT(tb_treeview_index(made.tree, made.sun), ==, 2);
    TB_TEST_EXPECT_UINT(made.moved.index, ==, 2);
    /* World, Lights, Lamp, Meshes, Crate, Sun, in a tree of eight rows'
     * height. Under the last row: the end of the top. */
    const tb_gui_value taller = tb_gui_int(8);
    TB_TEST_REQUIRE(tb_widget_set(made.tree, "height", &taller));
    gui_update(&made.fixture);
    drag_row(&made, 2, row_point(&made, 6, 0.5f));
    TB_TEST_EXPECT_UINT(tb_treeview_parent(made.tree, made.lamp), ==, TB_TREE_ROOT);
    TB_TEST_EXPECT_UINT(tb_treeview_index(made.tree, made.lamp), ==, 1);
    TB_TEST_EXPECT_INT(made.moves, ==, 4);
    gui_fixture_close(&made.fixture);
}

/* An item is not dragged into itself or what is in it, a move the command
 * refuses is not made, and a tree that is not reorderable drags nothing. */
TB_TEST(gui_treeview_edit, a_move_into_itself_or_refused_is_not_made)
{
    edit_case made = {0};

    open_tree(&made, false, true);
    /* World onto Lamp, which is in it; and Lights onto itself. */
    drag_row(&made, 0, row_point(&made, 3, 0.5f));
    drag_row(&made, 1, row_point(&made, 1, 0.6f));
    TB_TEST_EXPECT_INT(made.moves, ==, 0);
    TB_TEST_EXPECT_UINT(tb_treeview_parent(made.tree, made.world), ==, TB_TREE_ROOT);
    TB_TEST_EXPECT_UINT(tb_treeview_parent(made.tree, made.lights), ==, made.world);
    /* The mark is gone once the drag ends. */
    const size_t at_rest = command_count(&made);
    gui_move(&made.fixture, 700.0f, 500.0f);
    gui_update(&made.fixture);
    TB_TEST_EXPECT_UINT(command_count(&made), <=, at_rest);

    /* Refused by the move command: told, and left where it was. */
    made.refuse_moves = true;
    drag_row(&made, 2, row_point(&made, 4, 0.5f));
    TB_TEST_EXPECT_INT(made.moves, ==, 1);
    TB_TEST_EXPECT_UINT(made.moved.parent, ==, made.meshes);
    TB_TEST_EXPECT_UINT(tb_treeview_parent(made.tree, made.sun), ==, made.lights);
    TB_TEST_EXPECT(!tb_treeview_is_open(made.tree, made.meshes));
    /* Refusing outside a move command refuses nothing later. */
    made.refuse_moves = false;
    tb_treeview_refuse_move(made.tree);
    drag_row(&made, 2, row_point(&made, 4, 0.5f));
    TB_TEST_EXPECT_UINT(tb_treeview_parent(made.tree, made.sun), ==, made.meshes);

    /* Dragged off the tree, the item stays; and a tree that is not
     * reorderable begins no drag. */
    drag_row(&made, 1, (tb_vec2){700.0f, 500.0f});
    TB_TEST_EXPECT_UINT(tb_treeview_parent(made.tree, made.lights), ==, made.world);
    const tb_gui_value off = tb_gui_bool(false);
    TB_TEST_REQUIRE(tb_widget_set(made.tree, "reorderable", &off));
    const tb_vec2 from = row_point(&made, 1, 0.5f);
    gui_move(&made.fixture, from.x, from.y);
    gui_press(&made.fixture, TB_MOUSE_BUTTON_LEFT);
    gui_move(&made.fixture, from.x, from.y + made.row * 2.0f);
    TB_TEST_EXPECT(tb_gui_dragging(made.fixture.gui) == NULL);
    gui_release(&made.fixture, TB_MOUSE_BUTTON_LEFT);
    gui_fixture_close(&made.fixture);
}

/* ---------------------------------------------------------------------------
 * Renaming.
 * ------------------------------------------------------------------------- */

/* F2 puts a field over the focus item's text in a tree that is editable.
 * Enter gives the new text to the edit command and then to the item; a
 * command that refuses keeps the editor open; Escape leaves the item as it
 * was. */
TB_TEST(gui_treeview_edit, an_item_is_renamed_in_place_and_the_command_may_refuse)
{
    edit_case made = {0};

    open_tree(&made, true, false);
    made.refuse_empty = true;
    gui_click(&made.fixture, row_point(&made, 2, 0.5f));
    TB_TEST_EXPECT_UINT(tb_treeview_editing(made.tree), ==, TB_TREE_ROOT);
    gui_key(&made.fixture, TB_KEY_F2, 0);
    TB_TEST_REQUIRE_UINT(tb_treeview_editing(made.tree), ==, made.sun);
    /* Its text is selected: what is typed takes its place. The arrows are
     * the field's while it is open. */
    gui_type(&made.fixture, "Star");
    gui_key(&made.fixture, TB_KEY_DOWN, 0);
    TB_TEST_EXPECT_UINT(tb_treeview_focus_item(made.tree), ==, made.sun);
    /* The field is drawn in the row, with what was typed. */
    gui_update(&made.fixture);
    TB_TEST_EXPECT_POINTER(text_command(&made.fixture, "Star"), !=, NULL);
    TB_TEST_EXPECT_POINTER(text_command(&made.fixture, "Sun"), ==, NULL);
    gui_key(&made.fixture, TB_KEY_ENTER, 0);
    TB_TEST_EXPECT_UINT(tb_treeview_editing(made.tree), ==, TB_TREE_ROOT);
    TB_TEST_EXPECT(tb_text_equal(tb_treeview_text(made.tree, made.sun), TB_TEXT("Star")));
    TB_TEST_EXPECT_INT(made.renames, ==, 1);
    TB_TEST_EXPECT_UINT(made.renamed, ==, made.sun);
    TB_TEST_EXPECT_STRING(made.renamed_to, ==, "Star");

    /* An empty name is refused: the editor stays. */
    gui_key(&made.fixture, TB_KEY_F2, 0);
    gui_key(&made.fixture, TB_KEY_A, TB_MODIFIER_CONTROL);
    gui_key(&made.fixture, TB_KEY_BACKSPACE, 0);
    gui_key(&made.fixture, TB_KEY_ENTER, 0);
    TB_TEST_EXPECT_UINT(tb_treeview_editing(made.tree), ==, made.sun);
    TB_TEST_EXPECT_INT(made.renames, ==, 2);
    TB_TEST_EXPECT(!tb_treeview_end_edit(made.tree, true));
    TB_TEST_EXPECT(tb_text_equal(tb_treeview_text(made.tree, made.sun), TB_TEXT("Star")));
    /* Escape gives it up, and the command is not asked. */
    gui_key(&made.fixture, TB_KEY_ESCAPE, 0);
    TB_TEST_EXPECT_UINT(tb_treeview_editing(made.tree), ==, TB_TREE_ROOT);
    TB_TEST_EXPECT_INT(made.renames, ==, 3);
    TB_TEST_EXPECT(tb_text_equal(tb_treeview_text(made.tree, made.sun), TB_TEXT("Star")));

    /* A press on another row, and the focus leaving, take the text as
     * Enter does. */
    TB_TEST_REQUIRE(tb_treeview_edit(made.tree, made.lamp));
    gui_type(&made.fixture, "Torch");
    gui_click(&made.fixture, row_point(&made, 0, 0.5f));
    TB_TEST_EXPECT_UINT(tb_treeview_editing(made.tree), ==, TB_TREE_ROOT);
    TB_TEST_EXPECT(tb_text_equal(tb_treeview_text(made.tree, made.lamp), TB_TEXT("Torch")));
    TB_TEST_EXPECT(tb_treeview_selected(made.tree, made.world));
    TB_TEST_REQUIRE(tb_treeview_edit(made.tree, made.lamp));
    gui_type(&made.fixture, "Lantern");
    tb_gui_clear_focus(made.fixture.gui);
    gui_update(&made.fixture);
    TB_TEST_EXPECT(tb_text_equal(tb_treeview_text(made.tree, made.lamp), TB_TEXT("Lantern")));

    /* An item in a closed item is opened to, and one deleted while it is
     * renamed is renamed no more. */
    TB_TEST_REQUIRE(tb_treeview_edit(made.tree, made.crate));
    TB_TEST_EXPECT(tb_treeview_is_open(made.tree, made.meshes));
    TB_TEST_REQUIRE(tb_treeview_delete(made.tree, made.crate));
    TB_TEST_EXPECT_UINT(tb_treeview_editing(made.tree), ==, TB_TREE_ROOT);
    TB_TEST_EXPECT(tb_treeview_end_edit(made.tree, true));
    TB_TEST_EXPECT(!tb_treeview_edit(made.tree, made.crate));
    TB_TEST_EXPECT(!tb_treeview_edit(made.tree, TB_TREE_ROOT));
    TB_TEST_EXPECT(!tb_treeview_edit(tb_gui_root(made.fixture.gui), made.sun));
    TB_TEST_EXPECT_UINT(tb_treeview_editing(tb_gui_root(made.fixture.gui)), ==, TB_TREE_ROOT);
    gui_fixture_close(&made.fixture);
}

/* tb_treeview_edit() ends the rename under way first, which runs the edit
 * command, and the command may do anything. It used to go on with the tree
 * it had looked up before: a tree the command destroyed was written to
 * after its memory was released, and an item the command deleted became
 * the item being renamed, with true returned. */
TB_TEST(gui_treeview_edit, a_rename_begun_over_one_whose_command_destroys_the_tree_is_refused)
{
    edit_case made = {0};

    open_tree(&made, true, false);
    TB_TEST_REQUIRE(tb_treeview_edit(made.tree, made.sun));
    made.destroy_on_rename = true;
    TB_TEST_EXPECT(!tb_treeview_edit(made.tree, made.lamp));
    TB_TEST_EXPECT_INT(made.renames, ==, 1);
    TB_TEST_EXPECT(!tb_widget_alive(made.tree));
    TB_TEST_EXPECT_UINT(tb_treeview_editing(made.tree), ==, TB_TREE_ROOT);
    gui_update(&made.fixture);
    gui_fixture_close(&made.fixture);
}

TB_TEST(gui_treeview_edit, a_rename_begun_over_one_whose_command_deletes_the_item_is_refused)
{
    edit_case made = {0};

    open_tree(&made, true, false);
    TB_TEST_REQUIRE(tb_treeview_edit(made.tree, made.sun));
    gui_type(&made.fixture, "Star");
    made.delete_on_rename = made.lamp;
    TB_TEST_EXPECT(!tb_treeview_edit(made.tree, made.lamp));
    TB_TEST_EXPECT_INT(made.renames, ==, 1);
    /* The rename that was under way was taken; no other began. */
    TB_TEST_EXPECT(tb_text_equal(tb_treeview_text(made.tree, made.sun), TB_TEXT("Star")));
    TB_TEST_EXPECT_UINT(tb_treeview_editing(made.tree), ==, TB_TREE_ROOT);
    TB_TEST_EXPECT(!tb_treeview_exists(made.tree, made.lamp));
    TB_TEST_EXPECT_UINT(tb_treeview_focus_item(made.tree), !=, made.lamp);
    gui_update(&made.fixture);
    gui_fixture_close(&made.fixture);
}

/* The mouse places the caret in the item being renamed; and F2 renames
 * nothing in a tree that is not editable, though a program may. */
TB_TEST(gui_treeview_edit, the_mouse_edits_the_name_and_f2_needs_an_editable_tree)
{
    edit_case made = {0};
    size_t caret = 9;
    size_t anchor = 9;

    open_tree(&made, false, false);
    gui_click(&made.fixture, row_point(&made, 1, 0.5f));
    gui_key(&made.fixture, TB_KEY_F2, 0);
    TB_TEST_EXPECT_UINT(tb_treeview_editing(made.tree), ==, TB_TREE_ROOT);
    TB_TEST_REQUIRE(tb_treeview_edit(made.tree, made.lights));
    /* Later, so that the next click is not the second of a double click. */
    tb_gui_update(made.fixture.gui, 2.0);
    TB_TEST_REQUIRE(tb_widget_selection(made.tree, &caret, &anchor));
    TB_TEST_EXPECT_UINT(caret > anchor ? caret - anchor : anchor - caret, ==, 6);
    /* A click past its text puts the caret at its end; a drag back from
     * there selects; a double click selects the word. */
    const tb_vec2 past = row_point(&made, 1, 0.5f);
    gui_click(&made.fixture, past);
    TB_TEST_REQUIRE(tb_widget_selection(made.tree, &caret, &anchor));
    TB_TEST_EXPECT_UINT(caret, ==, 6);
    TB_TEST_EXPECT_UINT(anchor, ==, 6);
    TB_TEST_EXPECT_UINT(tb_treeview_editing(made.tree), ==, made.lights);
    /* Later, so that the press is not the second of a double click. */
    tb_gui_update(made.fixture.gui, 2.0);
    gui_move(&made.fixture, past.x, past.y);
    gui_press(&made.fixture, TB_MOUSE_BUTTON_LEFT);
    gui_move(&made.fixture, tb_widget_rect(made.tree).x + 2.0f, past.y);
    gui_release(&made.fixture, TB_MOUSE_BUTTON_LEFT);
    TB_TEST_REQUIRE(tb_widget_selection(made.tree, &caret, &anchor));
    TB_TEST_EXPECT_UINT(caret, ==, 0);
    TB_TEST_EXPECT_UINT(anchor, ==, 6);
    const tb_vec2 word = {tb_widget_rect(made.tree).x + 1.0f +
                              tb_gui_theme(made.fixture.gui)->indent + made.row + 8.0f,
                          past.y};
    gui_click(&made.fixture, word);
    gui_click(&made.fixture, word);
    TB_TEST_REQUIRE(tb_widget_selection(made.tree, &caret, &anchor));
    TB_TEST_EXPECT_UINT(caret > anchor ? caret - anchor : anchor - caret, ==, 6);
    /* The double click renamed, and did not close the item. */
    TB_TEST_EXPECT(tb_treeview_is_open(made.tree, made.lights));
    gui_type(&made.fixture, "Lamps");
    gui_key(&made.fixture, TB_KEY_ENTER, 0);
    TB_TEST_EXPECT(tb_text_equal(tb_treeview_text(made.tree, made.lights), TB_TEXT("Lamps")));
    gui_fixture_close(&made.fixture);
}

/* ---------------------------------------------------------------------------
 * Colors, and many items.
 * ------------------------------------------------------------------------- */

/* An item's own color is its text's, and a list box's item's likewise. */
TB_TEST(gui_treeview_edit, an_item_of_a_tree_or_a_list_has_a_color_of_its_own)
{
    edit_case made = {0};
    const tb_vec4 red = {0.9f, 0.2f, 0.1f, 1.0f};
    tb_vec4 read = {0};

    open_tree(&made, false, false);
    const tb_widget list = tb_listbox(
        tb_gui_root(made.fixture.gui),
        &(tb_listbox_desc){.items = (const char *[]){"info", "warning", "error"}, .item_count = 3});
    TB_TEST_REQUIRE(tb_grid(list, &(tb_grid_options){.column = 1}));
    TB_TEST_REQUIRE(tb_treeview_set_item_color(made.tree, made.lamp, &red));
    TB_TEST_REQUIRE(tb_listbox_set_item_color(list, 2, &red));
    gui_update(&made.fixture);
    const tb_ui_command *const lamp = text_command(&made.fixture, "Lamp");
    const tb_ui_command *const sun = text_command(&made.fixture, "Sun");
    const tb_ui_command *const error = text_command(&made.fixture, "error");
    const tb_ui_command *const info = text_command(&made.fixture, "info");
    TB_TEST_REQUIRE(lamp != NULL && sun != NULL && error != NULL && info != NULL);
    const float plain = sun->color.x;
    TB_TEST_EXPECT_FLOAT_NEAR(lamp->color.x, 0.9f, 1e-3);
    TB_TEST_EXPECT_FLOAT_NEAR(error->color.y, 0.2f, 1e-3);
    TB_TEST_EXPECT(sun->color.x != lamp->color.x || sun->color.y != lamp->color.y);
    TB_TEST_EXPECT(info->color.x != error->color.x || info->color.y != error->color.y);
    TB_TEST_EXPECT(tb_listbox_item_color(list, 2, &read));
    TB_TEST_EXPECT_FLOAT_NEAR(read.x, 0.9f, 1e-3);
    TB_TEST_EXPECT(!tb_listbox_item_color(list, 0, &read));
    TB_TEST_EXPECT(!tb_listbox_item_color(list, 3, &read));

    /* The style's color again. */
    TB_TEST_REQUIRE(tb_treeview_set_item_color(made.tree, made.lamp, NULL));
    TB_TEST_REQUIRE(tb_listbox_set_item_color(list, 2, NULL));
    gui_update(&made.fixture);
    TB_TEST_REQUIRE(text_command(&made.fixture, "Lamp") != NULL);
    TB_TEST_EXPECT_FLOAT_NEAR(text_command(&made.fixture, "Lamp")->color.x, plain, 1e-3);
    TB_TEST_EXPECT(!tb_listbox_item_color(list, 2, &read));
    TB_TEST_EXPECT(!tb_treeview_set_item_color(made.tree, TB_TREE_ROOT, &red));
    TB_TEST_EXPECT(!tb_treeview_set_item_color(made.tree, 99, &red));
    TB_TEST_EXPECT(!tb_treeview_set_item_image(made.tree, TB_TREE_ROOT, NULL));
    TB_TEST_EXPECT(tb_treeview_set_item_image(made.tree, made.lamp, NULL));
    TB_TEST_EXPECT(!tb_listbox_set_item_color(list, 3, &red));
    TB_TEST_EXPECT(!tb_listbox_set_item_color(made.tree, 0, &red));
    gui_fixture_close(&made.fixture);
}

/* A tree of ten thousand items draws the rows seen, allocates nothing at
 * rest or scrolled, and has its rows again after one of them moves. */
TB_TEST(gui_treeview_edit, ten_thousand_items_cost_what_the_window_does)
{
    gui_fixture fixture = {0};
    tb_gui_stats stats = {0};
    char text[32] = {0};
    tb_tree_item first = TB_TREE_ROOT;
    tb_tree_item last = TB_TREE_ROOT;

    gui_fixture_open(&fixture, 1.0f);
    const tb_widget tree =
        tb_treeview(tb_gui_root(fixture.gui),
                    &(tb_treeview_desc){.height = 12, .heading = "Scene", .reorderable = true});
    TB_TEST_REQUIRE(tb_grid(tree, NULL));
    for (size_t group = 0; group < 100; group++)
    {
        (void)tb_fmt_buffer(text, sizeof(text), "Group %zu", group);
        const tb_tree_item parent = tb_treeview_insert(
            tree, TB_TREE_ROOT, SIZE_MAX, &(tb_tree_item_desc){.text = text, .open = true});
        first = first == TB_TREE_ROOT ? parent : first;
        for (size_t item = 0; item < 99; item++)
        {
            (void)tb_fmt_buffer(text, sizeof(text), "Actor %zu", group * 99 + item);
            last = tb_treeview_insert(tree, parent, SIZE_MAX, &(tb_tree_item_desc){.text = text});
        }
    }
    gui_update(&fixture);
    tb_gui_stats_of(fixture.gui, &stats);
    TB_TEST_EXPECT_UINT(stats.widgets, ==, 2);
    TB_TEST_EXPECT_UINT(stats.commands, <, 60);
    for (int32_t frame = 0; frame < 8; frame++)
    {
        const tb_gui_value offset = tb_gui_float((float)frame * 700.0f);
        const size_t made = tb_memory_allocations_made();

        TB_TEST_REQUIRE(tb_widget_set(tree, "offset", &offset));
        gui_update(&fixture);
        if (frame > 1)
        {
            TB_TEST_EXPECT_UINT(tb_memory_allocations_made() - made, ==, 0);
        }
    }
    /* The last actor, moved to the top: it is the first row. */
    TB_TEST_REQUIRE(tb_treeview_move(tree, last, TB_TREE_ROOT, 0));
    const tb_gui_value top = tb_gui_float(0.0f);
    TB_TEST_REQUIRE(tb_widget_set(tree, "offset", &top));
    gui_update(&fixture);
    const tb_canvas_rect rect = tb_widget_rect(tree);
    const float row = (tb_widget_natural_size(tree).y - 2.0f) / 13.0f;
    TB_TEST_EXPECT_UINT(tb_treeview_identify_row(tree, rect.y + 1.0f + row * 1.5f), ==, last);
    TB_TEST_EXPECT_UINT(tb_treeview_identify_row(tree, rect.y + 1.0f + row * 2.5f), ==, first);
    gui_fixture_close(&fixture);
}
