/* The icon grid: the items of a data source in cells that wrap to the
 * grid's width, only those in view drawn; items chosen by the mouse and by
 * the arrows in both directions; items activated; an item dragged out with
 * what its source says it carries; pictures and tints; and a tree's item's
 * picture. */
#include "badger/test.h"
#include "gui_fixture.h"

#include "badger/canvas.h"
#include "badger/fmt.h"
#include "badger/memory.h"
#include "badger/str.h"
#include "badger/ui.h"
#include "badger/window.h"

#include <string.h>

/* A source of numbered assets. */
typedef struct shelf
{
    size_t count;
    size_t asked;        /* labels asked for */
    size_t dragged;      /* the item last dragged out, as its drag carries it */
    const tb_image *art; /* every item's picture, or NULL */
    bool tinted;
} shelf;

typedef struct icon_case
{
    gui_fixture fixture;
    shelf assets;
    tb_widget grid;
    tb_widget bin; /* a box beside the grid, to drop on */
    int changes;
    int activations;
    int drops;
    size_t dropped;
} icon_case;

static size_t shelf_count(void *user)
{
    const shelf *const assets = (const shelf *)user;
    return assets->count;
}

static tb_text shelf_label(void *user, size_t index, char *buffer, size_t capacity)
{
    shelf *const assets = (shelf *)user;

    assets->asked++;
    return tb_text_make(buffer, tb_fmt_buffer(buffer, capacity, "Asset %zu", index));
}

static const tb_image *shelf_image(void *user, size_t index)
{
    const shelf *const assets = (const shelf *)user;

    (void)index;
    return assets->art;
}

static bool shelf_tint(void *user, size_t index, tb_vec4 *tint)
{
    const shelf *const assets = (const shelf *)user;

    if (!assets->tinted || index != 1)
    {
        return false;
    }
    *tint = TB_LITERAL(tb_vec4){1.0f, 0.5f, 0.25f, 1.0f};
    return true;
}

/* Every item but the first is dragged out, as an "asset" that carries its
 * number. */
static bool shelf_drag(void *user, size_t index, tb_gui_drag_desc *desc)
{
    shelf *const assets = (shelf *)user;

    if (index == 0)
    {
        return false;
    }
    assets->dragged = index;
    *desc = TB_LITERAL(tb_gui_drag_desc){.type = "asset",
                                         .data = &assets->dragged,
                                         .size = sizeof(assets->dragged),
                                         .text = "Asset"};
    return true;
}

static void count_change(const tb_gui_event *event, void *user)
{
    icon_case *const made = (icon_case *)user;

    TB_TEST_EXPECT_UINT(event->kind, ==, TB_GUI_EVENT_COMMAND);
    made->changes++;
}

static void count_activation(const tb_gui_event *event, void *user)
{
    icon_case *const made = (icon_case *)user;

    (void)event;
    made->activations++;
}

static void take_drop(const tb_gui_event *event, void *user)
{
    icon_case *const made = (icon_case *)user;

    if (event->drag != NULL && tb_str_equal(event->drag->type, "asset") &&
        event->drag->size == sizeof(made->dropped))
    {
        made->drops++;
        memcpy(&made->dropped, event->drag->data, sizeof(made->dropped));
        tb_gui_accept_event(event);
    }
}

/* A grid 300 units across and 200 down, of cells 96 units each way: three
 * across, and two lines and a little in view; with a box beside it. */
static void open_grid(icon_case *made, tb_listbox_selectmode mode, size_t count, bool drags)
{
    gui_fixture_open(&made->fixture, 1.0f);
    made->assets = TB_LITERAL(shelf){.count = count};
    made->grid = tb_iconview(tb_gui_root(made->fixture.gui),
                             TB_TEMPORARY(tb_iconview_desc,
                                          .source = {.user = &made->assets,
                                                     .count = shelf_count,
                                                     .label = shelf_label,
                                                     .image = shelf_image,
                                                     .tint = shelf_tint,
                                                     .drag = drags ? shelf_drag : NULL},
                                          .selectmode = mode, .width = 300.0f, .height = 200.0f,
                                          .command = count_change,
                                          .activate_command = count_activation, .user = made));
    TB_TEST_REQUIRE(tb_grid(made->grid, NULL));
    made->bin = gui_box(tb_gui_root(made->fixture.gui), 100.0f, 100.0f);
    TB_TEST_REQUIRE(tb_grid(made->bin, TB_TEMPORARY(tb_grid_options, .column = 1)));
    TB_TEST_REQUIRE(tb_bind(made->bin, TB_GUI_EVENT_DROP, take_drop, made));
    gui_update(&made->fixture);
}

static tb_vec2 item_point(const icon_case *made, size_t index)
{
    return gui_middle(tb_iconview_item_rect(made->grid, index));
}

static void click_item(icon_case *made, size_t index, tb_mouse_button button, uint32_t modifiers)
{
    const tb_vec2 at = item_point(made, index);
    tb_window_event down =
        gui_mouse_event(&made->fixture, TB_WINDOW_EVENT_MOUSE_BUTTON_DOWN, at.x, at.y);
    tb_window_event up =
        gui_mouse_event(&made->fixture, TB_WINDOW_EVENT_MOUSE_BUTTON_UP, at.x, at.y);

    down.button = button;
    down.modifiers = modifiers;
    up.button = button;
    gui_move(&made->fixture, at.x, at.y);
    tb_gui_feed_event(made->fixture.gui, &down);
    tb_gui_feed_event(made->fixture.gui, &up);
    gui_update(&made->fixture);
}

static float offset_of(const icon_case *made)
{
    tb_gui_value offset = TB_ZERO;

    TB_TEST_REQUIRE(tb_widget_get(made->grid, "offset", &offset));
    return offset.number;
}

/* ---------------------------------------------------------------------------
 * Cells.
 * ------------------------------------------------------------------------- */

/* The cells wrap to the grid's width, and a hundred thousand items are no
 * widget each: the source is asked for the cells in view, and an update at
 * rest allocates nothing. */
TB_TEST(gui_iconview, cells_wrap_to_the_width_and_those_in_view_are_drawn)
{
    icon_case made = TB_ZERO;
    tb_gui_stats stats = {0};

    open_grid(&made, TB_LISTBOX_BROWSE, 100000, false);
    TB_TEST_EXPECT_UINT(tb_iconview_size(made.grid), ==, 100000);
    TB_TEST_EXPECT_UINT(tb_iconview_columns(made.grid), ==, 3);
    const tb_canvas_rect rect = tb_widget_rect(made.grid);
    const tb_canvas_rect fifth = tb_iconview_item_rect(made.grid, 4);
    TB_TEST_EXPECT_FLOAT_NEAR(fifth.x, rect.x + 1.0f + 96.0f, 1e-3);
    TB_TEST_EXPECT_FLOAT_NEAR(fifth.y, rect.y + 1.0f + 96.0f, 1e-3);
    TB_TEST_EXPECT_FLOAT_NEAR(fifth.width, 96.0f, 1e-3);
    TB_TEST_EXPECT_UINT(tb_iconview_item_at(made.grid, gui_middle(fifth)), ==, 4);
    /* Outside the grid, and under its bar, there is no item. */
    TB_TEST_EXPECT_UINT(
        tb_iconview_item_at(made.grid, TB_LITERAL(tb_vec2){rect.x - 5.0f, rect.y + 5.0f}), ==,
        SIZE_MAX);
    TB_TEST_EXPECT_FLOAT_NEAR(tb_iconview_item_rect(made.grid, 100000).width, 0.0f, 1e-3);

    tb_gui_stats_of(made.fixture.gui, &stats);
    TB_TEST_EXPECT_UINT(stats.widgets, ==, 3);
    TB_TEST_EXPECT_UINT(stats.commands, <, 30);
    made.assets.asked = 0;
    gui_update(&made.fixture);
    /* Three lines of three are in view, the third in part. */
    TB_TEST_EXPECT_UINT(made.assets.asked, ==, 9);
    TB_TEST_REQUIRE(tb_iconview_see(made.grid, 50000));
    made.assets.asked = 0;
    gui_update(&made.fixture);
    TB_TEST_EXPECT_UINT(made.assets.asked, <=, 12);
    TB_TEST_EXPECT_UINT(tb_iconview_item_at(made.grid, item_point(&made, 50000)), ==, 50000);
    for (int32_t frame = 0; frame < 6; frame++)
    {
        const tb_gui_value offset = tb_gui_float((float)frame * 4000.0f);
        const size_t allocated = tb_memory_allocations_made();

        TB_TEST_REQUIRE(tb_widget_set(made.grid, "offset", &offset));
        gui_update(&made.fixture);
        if (frame > 1)
        {
            TB_TEST_EXPECT_UINT(tb_memory_allocations_made() - allocated, ==, 0);
        }
    }

    /* Wider, more cells fit across; of cells half as wide, twice as many. */
    const tb_gui_value wider = tb_gui_float(400.0f);
    const tb_gui_value narrow = tb_gui_float(48.0f);
    TB_TEST_REQUIRE(tb_widget_set(made.grid, "width", &wider));
    gui_update(&made.fixture);
    TB_TEST_EXPECT_UINT(tb_iconview_columns(made.grid), ==, 4);
    TB_TEST_REQUIRE(tb_widget_set(made.grid, "cell_width", &narrow));
    gui_update(&made.fixture);
    TB_TEST_EXPECT_UINT(tb_iconview_columns(made.grid), ==, 8);
    gui_fixture_close(&made.fixture);
}

/* ---------------------------------------------------------------------------
 * Choosing.
 * ------------------------------------------------------------------------- */

/* The arrows move in both directions, a line at a time up and down; Home,
 * End and the pages as in a list; Enter and a double click activate. */
TB_TEST(gui_iconview, the_arrows_move_both_ways_and_enter_activates)
{
    icon_case made = TB_ZERO;

    open_grid(&made, TB_LISTBOX_BROWSE, 10, false);
    click_item(&made, 0, TB_MOUSE_BUTTON_LEFT, 0);
    TB_TEST_EXPECT_UINT(tb_iconview_active(made.grid), ==, 0);
    TB_TEST_EXPECT(tb_iconview_selected(made.grid, 0));
    TB_TEST_EXPECT_INT(made.changes, ==, 1);
    gui_key(&made.fixture, TB_KEY_RIGHT, 0);
    TB_TEST_EXPECT_UINT(tb_iconview_active(made.grid), ==, 1);
    gui_key(&made.fixture, TB_KEY_DOWN, 0);
    TB_TEST_EXPECT_UINT(tb_iconview_active(made.grid), ==, 4);
    TB_TEST_EXPECT(tb_iconview_selected(made.grid, 4));
    TB_TEST_EXPECT(!tb_iconview_selected(made.grid, 0));
    gui_key(&made.fixture, TB_KEY_LEFT, 0);
    TB_TEST_EXPECT_UINT(tb_iconview_active(made.grid), ==, 3);
    gui_key(&made.fixture, TB_KEY_UP, 0);
    TB_TEST_EXPECT_UINT(tb_iconview_active(made.grid), ==, 0);
    /* Up from the first line, and Down from the last, stay. */
    gui_key(&made.fixture, TB_KEY_UP, 0);
    TB_TEST_EXPECT_UINT(tb_iconview_active(made.grid), ==, 0);
    gui_key(&made.fixture, TB_KEY_END, 0);
    TB_TEST_EXPECT_UINT(tb_iconview_active(made.grid), ==, 9);
    gui_key(&made.fixture, TB_KEY_DOWN, 0);
    TB_TEST_EXPECT_UINT(tb_iconview_active(made.grid), ==, 9);
    /* The grid scrolled to its last line. */
    TB_TEST_EXPECT(offset_of(&made) > 96.0f);
    gui_key(&made.fixture, TB_KEY_PAGE_UP, 0);
    TB_TEST_EXPECT_UINT(tb_iconview_active(made.grid), ==, 3);
    gui_key(&made.fixture, TB_KEY_HOME, 0);
    TB_TEST_EXPECT_UINT(tb_iconview_active(made.grid), ==, 0);
    TB_TEST_EXPECT_FLOAT_NEAR(offset_of(&made), 0.0f, 1e-3);
    gui_key(&made.fixture, TB_KEY_PAGE_DOWN, 0);
    TB_TEST_EXPECT_UINT(tb_iconview_active(made.grid), ==, 6);

    gui_key(&made.fixture, TB_KEY_ENTER, 0);
    TB_TEST_EXPECT_INT(made.activations, ==, 1);
    const tb_vec2 second = item_point(&made, 7);
    gui_click(&made.fixture, second);
    gui_click(&made.fixture, second);
    TB_TEST_EXPECT_INT(made.activations, ==, 2);
    TB_TEST_EXPECT_UINT(tb_iconview_active(made.grid), ==, 7);

    /* The wheel scrolls it, and its bar is paged and dragged. */
    const tb_canvas_rect rect = tb_widget_rect(made.grid);
    gui_move(&made.fixture, rect.x + 20.0f, rect.y + 20.0f);
    gui_wheel(&made.fixture, 10.0f);
    TB_TEST_EXPECT_FLOAT_NEAR(offset_of(&made), 0.0f, 1e-3);
    gui_wheel(&made.fixture, -1.0f);
    TB_TEST_EXPECT_FLOAT_NEAR(offset_of(&made), 48.0f, 1e-3);
    gui_click(&made.fixture,
              TB_LITERAL(tb_vec2){rect.x + rect.width - 4.0f, rect.y + rect.height - 6.0f});
    TB_TEST_EXPECT(offset_of(&made) > 48.0f);
    gui_move(&made.fixture, rect.x + rect.width - 4.0f, rect.y + rect.height - 8.0f);
    gui_press(&made.fixture, TB_MOUSE_BUTTON_LEFT);
    gui_move(&made.fixture, rect.x + rect.width - 4.0f, rect.y - 50.0f);
    gui_release(&made.fixture, TB_MOUSE_BUTTON_LEFT);
    TB_TEST_EXPECT_FLOAT_NEAR(offset_of(&made), 0.0f, 1e-3);
    gui_fixture_close(&made.fixture);
}

/* Items are chosen as a list box's are: a range with Shift, one turned on
 * or off with Control, all with Control+A; and a browse grid follows the
 * mouse dragged. */
TB_TEST(gui_iconview, items_are_chosen_in_a_list_box_s_modes)
{
    icon_case made = TB_ZERO;
    size_t chosen[12] = {0};

    open_grid(&made, TB_LISTBOX_EXTENDED, 10, false);
    click_item(&made, 1, TB_MOUSE_BUTTON_LEFT, 0);
    click_item(&made, 4, TB_MOUSE_BUTTON_LEFT, TB_MODIFIER_SHIFT);
    TB_TEST_REQUIRE_UINT(tb_iconview_selection(made.grid, chosen, 12), ==, 4);
    TB_TEST_EXPECT_UINT(chosen[0], ==, 1);
    TB_TEST_EXPECT_UINT(chosen[3], ==, 4);
    click_item(&made, 0, TB_MOUSE_BUTTON_LEFT, TB_MODIFIER_CONTROL);
    click_item(&made, 2, TB_MOUSE_BUTTON_LEFT, TB_MODIFIER_CONTROL);
    TB_TEST_EXPECT_UINT(tb_iconview_selection(made.grid, chosen, 12), ==, 4);
    TB_TEST_EXPECT(tb_iconview_selected(made.grid, 0));
    TB_TEST_EXPECT(!tb_iconview_selected(made.grid, 2));
    gui_key(&made.fixture, TB_KEY_A, TB_MODIFIER_CONTROL);
    TB_TEST_EXPECT_UINT(tb_iconview_selection(made.grid, chosen, 12), ==, 10);
    /* The right button leaves the items chosen as they are, over one of
     * them; over another, it chooses that one. */
    click_item(&made, 3, TB_MOUSE_BUTTON_RIGHT, 0);
    TB_TEST_EXPECT_UINT(tb_iconview_selection(made.grid, chosen, 12), ==, 10);
    tb_iconview_clear_selection(made.grid);
    click_item(&made, 3, TB_MOUSE_BUTTON_RIGHT, 0);
    TB_TEST_EXPECT_UINT(tb_iconview_selection(made.grid, chosen, 12), ==, 1);
    /* Shift and an arrow extend; Control moves alone; Space turns. */
    click_item(&made, 0, TB_MOUSE_BUTTON_LEFT, 0);
    gui_key(&made.fixture, TB_KEY_DOWN, TB_MODIFIER_SHIFT);
    TB_TEST_EXPECT_UINT(tb_iconview_selection(made.grid, chosen, 12), ==, 4);
    gui_key(&made.fixture, TB_KEY_RIGHT, TB_MODIFIER_CONTROL);
    TB_TEST_EXPECT_UINT(tb_iconview_active(made.grid), ==, 4);
    TB_TEST_EXPECT_UINT(tb_iconview_selection(made.grid, chosen, 12), ==, 4);
    gui_key(&made.fixture, TB_KEY_SPACE, 0);
    TB_TEST_EXPECT(tb_iconview_selected(made.grid, 4));

    /* A program chooses without the command. */
    const int before = made.changes;
    TB_TEST_EXPECT(tb_iconview_select(made.grid, 9, true));
    TB_TEST_EXPECT(tb_iconview_select(made.grid, 9, false));
    TB_TEST_EXPECT(!tb_iconview_select(made.grid, 10, true));
    TB_TEST_EXPECT(tb_iconview_activate(made.grid, 8));
    TB_TEST_EXPECT(!tb_iconview_activate(made.grid, 10));
    TB_TEST_EXPECT(!tb_iconview_see(made.grid, 10));
    TB_TEST_EXPECT_INT(made.changes, ==, before);

    /* A browse grid chooses one, which follows the mouse dragged. */
    const tb_gui_value browse = tb_gui_enum(TB_LISTBOX_BROWSE);
    TB_TEST_REQUIRE(tb_widget_set(made.grid, "selectmode", &browse));
    TB_TEST_REQUIRE(tb_iconview_see(made.grid, 0));
    gui_update(&made.fixture);
    const tb_vec2 from = item_point(&made, 0);
    const tb_vec2 to = item_point(&made, 5);
    gui_move(&made.fixture, from.x, from.y);
    gui_press(&made.fixture, TB_MOUSE_BUTTON_LEFT);
    gui_move(&made.fixture, to.x, to.y);
    gui_release(&made.fixture, TB_MOUSE_BUTTON_LEFT);
    TB_TEST_EXPECT_UINT(tb_iconview_selection(made.grid, chosen, 12), ==, 1);
    TB_TEST_EXPECT_UINT(chosen[0], ==, 5);
    TB_TEST_EXPECT(tb_iconview_select(made.grid, 2, true));
    TB_TEST_EXPECT_UINT(tb_iconview_selection(made.grid, chosen, 12), ==, 1);
    gui_fixture_close(&made.fixture);
}

/* ---------------------------------------------------------------------------
 * Dragging out.
 * ------------------------------------------------------------------------- */

/* A press that moves drags an item out with what its source says it
 * carries; several chosen stay chosen while one of them is dragged, and one
 * of them pressed and let go unmoved is chosen alone. */
TB_TEST(gui_iconview, an_item_is_dragged_out_with_what_its_source_gives)
{
    icon_case made = TB_ZERO;
    size_t chosen[12] = {0};

    open_grid(&made, TB_LISTBOX_EXTENDED, 10, true);
    const tb_vec2 from = item_point(&made, 4);
    const tb_vec2 bin = gui_middle(tb_widget_rect(made.bin));
    gui_move(&made.fixture, from.x, from.y);
    gui_press(&made.fixture, TB_MOUSE_BUTTON_LEFT);
    /* Too short to be a drag. */
    gui_move(&made.fixture, from.x + TB_GUI_DRAG_DISTANCE * 0.5f, from.y);
    TB_TEST_EXPECT(tb_gui_dragging(made.fixture.gui) == NULL);
    gui_move(&made.fixture, from.x + TB_GUI_DRAG_DISTANCE * 3.0f, from.y);
    const tb_gui_drag *const dragged = tb_gui_dragging(made.fixture.gui);
    TB_TEST_REQUIRE(dragged != NULL);
    TB_TEST_EXPECT_STRING(dragged->type, ==, "asset");
    TB_TEST_EXPECT(tb_widget_equal(dragged->source, made.grid));
    gui_move(&made.fixture, bin.x, bin.y);
    gui_release(&made.fixture, TB_MOUSE_BUTTON_LEFT);
    gui_update(&made.fixture);
    TB_TEST_EXPECT_INT(made.drops, ==, 1);
    TB_TEST_EXPECT_UINT(made.dropped, ==, 4);
    TB_TEST_EXPECT(tb_gui_dragging(made.fixture.gui) == NULL);

    /* Three chosen; one of them dragged out: all three are chosen still. */
    click_item(&made, 1, TB_MOUSE_BUTTON_LEFT, 0);
    click_item(&made, 3, TB_MOUSE_BUTTON_LEFT, TB_MODIFIER_SHIFT);
    const tb_vec2 middle = item_point(&made, 2);
    gui_move(&made.fixture, middle.x, middle.y);
    gui_press(&made.fixture, TB_MOUSE_BUTTON_LEFT);
    TB_TEST_EXPECT_UINT(tb_iconview_selection(made.grid, chosen, 12), ==, 3);
    gui_move(&made.fixture, middle.x + 20.0f, middle.y);
    TB_TEST_REQUIRE(tb_gui_dragging(made.fixture.gui) != NULL);
    gui_move(&made.fixture, bin.x, bin.y);
    gui_release(&made.fixture, TB_MOUSE_BUTTON_LEFT);
    gui_update(&made.fixture);
    TB_TEST_EXPECT_INT(made.drops, ==, 2);
    TB_TEST_EXPECT_UINT(made.dropped, ==, 2);
    TB_TEST_EXPECT_UINT(tb_iconview_selection(made.grid, chosen, 12), ==, 3);
    /* Pressed and let go unmoved, it is chosen alone. */
    click_item(&made, 2, TB_MOUSE_BUTTON_LEFT, 0);
    TB_TEST_EXPECT_UINT(tb_iconview_selection(made.grid, chosen, 12), ==, 1);
    TB_TEST_EXPECT_UINT(chosen[0], ==, 2);

    /* An item its source does not drag stays; a press moved over it chooses
     * nothing else. */
    const tb_vec2 first = item_point(&made, 0);
    gui_move(&made.fixture, first.x, first.y);
    gui_press(&made.fixture, TB_MOUSE_BUTTON_LEFT);
    gui_move(&made.fixture, first.x + 30.0f, first.y);
    TB_TEST_EXPECT(tb_gui_dragging(made.fixture.gui) == NULL);
    gui_release(&made.fixture, TB_MOUSE_BUTTON_LEFT);
    TB_TEST_EXPECT_INT(made.drops, ==, 2);
    gui_fixture_close(&made.fixture);
}

/* ---------------------------------------------------------------------------
 * The source, properties, and other kinds.
 * ------------------------------------------------------------------------- */

TB_TEST(gui_iconview, the_source_is_asked_again_and_other_widgets_are_refused)
{
    icon_case made = TB_ZERO;
    tb_gui_value value = TB_ZERO;
    size_t chosen[4] = {0};

    open_grid(&made, TB_LISTBOX_MULTIPLE, 10, false);
    TB_TEST_EXPECT_POINTER(tb_gui_find_class(made.fixture.gui, "iconview"), ==,
                           tb_iconview_class());
    click_item(&made, 1, TB_MOUSE_BUTTON_LEFT, 0);
    click_item(&made, 2, TB_MOUSE_BUTTON_LEFT, 0);
    TB_TEST_EXPECT_UINT(tb_iconview_selection(made.grid, chosen, 4), ==, 2);
    click_item(&made, 1, TB_MOUSE_BUTTON_LEFT, 0);
    TB_TEST_EXPECT_UINT(tb_iconview_selection(made.grid, chosen, 4), ==, 1);
    /* The arrows of a multiple grid move its active item alone. */
    gui_key(&made.fixture, TB_KEY_RIGHT, 0);
    TB_TEST_EXPECT_UINT(tb_iconview_active(made.grid), ==, 2);
    TB_TEST_EXPECT_UINT(tb_iconview_selection(made.grid, chosen, 4), ==, 1);

    /* Fewer items: those past the end are chosen no more, and the grid of
     * two has no need of a bar. */
    made.assets.count = 2;
    TB_TEST_REQUIRE(tb_iconview_refresh(made.grid));
    gui_update(&made.fixture);
    TB_TEST_EXPECT_UINT(tb_iconview_size(made.grid), ==, 2);
    TB_TEST_EXPECT_UINT(tb_iconview_selection(made.grid, chosen, 4), ==, 0);
    TB_TEST_EXPECT_UINT(tb_iconview_active(made.grid), ==, SIZE_MAX);
    gui_key(&made.fixture, TB_KEY_END, 0);
    TB_TEST_EXPECT_UINT(tb_iconview_active(made.grid), ==, 1);
    TB_TEST_REQUIRE(tb_iconview_set_source(made.grid, NULL));
    TB_TEST_EXPECT_UINT(tb_iconview_size(made.grid), ==, 0);
    gui_key(&made.fixture, TB_KEY_DOWN, 0);
    TB_TEST_EXPECT_UINT(tb_iconview_active(made.grid), ==, SIZE_MAX);

    /* Its sizes are properties that are not negative. */
    const tb_gui_value size = tb_gui_float(64.0f);
    const tb_gui_value negative = tb_gui_float(-1.0f);
    static const char *const sizes[] = {"cell_width", "cell_height", "width", "height", "offset"};
    for (size_t index = 0; index < 5; index++)
    {
        TB_TEST_CONTEXT("%s", sizes[index]);
        TB_TEST_EXPECT(!tb_widget_set(made.grid, sizes[index], &negative));
        TB_TEST_EXPECT(tb_widget_set(made.grid, sizes[index], &size));
        TB_TEST_REQUIRE(tb_widget_get(made.grid, sizes[index], &value));
        /* The offset is kept within what there is to scroll: nothing. */
        TB_TEST_EXPECT_FLOAT_NEAR(value.number, index < 4 ? 64.0f : 0.0f, 1e-3);
    }
    gui_update(&made.fixture);
    /* A grid made with nothing has its sizes of four cells by three. */
    const tb_widget bare = tb_iconview(tb_gui_root(made.fixture.gui), NULL);
    TB_TEST_REQUIRE(tb_grid(bare, TB_TEMPORARY(tb_grid_options, .row = 1)));
    gui_update(&made.fixture);
    TB_TEST_EXPECT(tb_widget_natural_size(bare).x > 96.0f * 4.0f);
    TB_TEST_EXPECT(tb_widget_natural_size(bare).y > 96.0f * 3.0f);
    TB_TEST_EXPECT_UINT(tb_iconview_columns(bare), ==, 4);

    const tb_widget other = made.bin;
    TB_TEST_EXPECT(!tb_iconview_set_source(other, NULL));
    TB_TEST_EXPECT(!tb_iconview_refresh(TB_WIDGET_NONE));
    TB_TEST_EXPECT_UINT(tb_iconview_size(other), ==, 0);
    TB_TEST_EXPECT_UINT(tb_iconview_columns(other), ==, 1);
    TB_TEST_EXPECT(!tb_iconview_select(other, 0, true));
    tb_iconview_clear_selection(other);
    TB_TEST_EXPECT(!tb_iconview_selected(other, 0));
    TB_TEST_EXPECT_UINT(tb_iconview_selection(other, NULL, 0), ==, 0);
    TB_TEST_EXPECT_UINT(tb_iconview_active(other), ==, SIZE_MAX);
    TB_TEST_EXPECT(!tb_iconview_activate(other, 0));
    TB_TEST_EXPECT(!tb_iconview_see(other, 0));
    TB_TEST_EXPECT_UINT(tb_iconview_item_at(other, TB_LITERAL(tb_vec2){0}), ==, SIZE_MAX);
    TB_TEST_EXPECT_FLOAT_NEAR(tb_iconview_item_rect(other, 0).width, 0.0f, 1e-3);
    gui_fixture_close(&made.fixture);
}

/* ---------------------------------------------------------------------------
 * Pictures.
 * ------------------------------------------------------------------------- */

/* An item's picture is drawn whole in its cell over its label, tinted where
 * the source says; and a tree's item's picture before its text. */
TB_TEST(gui_iconview, pictures_are_drawn_fitted_and_tinted)
{
    icon_case made = TB_ZERO;
    tb_window_system *system = NULL;
    tb_window *window = NULL;
    tb_renderer *renderer = NULL;
    tb_rhi_error error = TB_RHI_ERROR_INIT;
    tb_renderer_options options = {0};
    uint8_t pixels[4 * 4 * 2] = {0};
    size_t count = 0;
    size_t pictures = 0;
    size_t tinted = 0;
    bool in_tree = false;

    if (tb_window_system_open(NULL, &system, NULL) != TB_WINDOW_OK)
    {
        TB_TEST_SKIP("no windowing here");
    }
    TB_TEST_REQUIRE_UINT(
        tb_window_create(system,
                         TB_TEMPORARY(tb_window_options, .title = "gui", .width = 400,
                                      .height = 300, .fixed_size = true),
                         &window, NULL),
        ==, TB_WINDOW_OK);
    options.window = window;
    options.device = TB_LITERAL(tb_rhi_device_options){.backend = TB_RHI_BACKEND_NULL};
    TB_TEST_REQUIRE_UINT(tb_renderer_create(&options, &renderer, &error), ==, TB_RHI_OK);
    tb_image *const picture = tb_image_create(
        renderer, TB_TEMPORARY(tb_image_desc, .width = 4, .height = 2), pixels, sizeof(pixels));
    TB_TEST_REQUIRE_POINTER(picture, !=, NULL);

    open_grid(&made, TB_LISTBOX_BROWSE, 3, false);
    made.assets.art = picture;
    made.assets.tinted = true;
    const tb_widget tree = tb_treeview(tb_gui_root(made.fixture.gui), NULL);
    TB_TEST_REQUIRE(tb_grid(tree, TB_TEMPORARY(tb_grid_options, .row = 1)));
    const tb_tree_item item = tb_treeview_insert(tree, TB_TREE_ROOT, SIZE_MAX,
                                                 TB_TEMPORARY(tb_tree_item_desc, .text = "Mesh"));
    TB_TEST_REQUIRE(tb_treeview_set_item_image(tree, item, picture));
    gui_update(&made.fixture);
    const tb_ui_command *const commands = tb_gui_commands(made.fixture.gui, &count);
    const tb_canvas_rect cell = tb_iconview_item_rect(made.grid, 0);
    const tb_canvas_rect tree_rect = tb_widget_rect(tree);
    for (size_t index = 0; index < count; index++)
    {
        const tb_ui_command *const command = &commands[index];
        if (command->type != TB_UI_COMMAND_IMAGE)
        {
            continue;
        }
        TB_TEST_EXPECT_POINTER(command->image, ==, picture);
        /* Twice as wide as tall, as the picture is. */
        TB_TEST_EXPECT_FLOAT_NEAR(command->rect.width, command->rect.height * 2.0f, 0.01);
        if (command->rect.y >= tree_rect.y)
        {
            in_tree = true;
            continue;
        }
        pictures++;
        tinted += command->color.y < 0.9f ? 1u : 0u;
        TB_TEST_EXPECT(command->rect.width <= cell.width);
    }
    TB_TEST_EXPECT_UINT(pictures, ==, 3);
    TB_TEST_EXPECT_UINT(tinted, ==, 1);
    TB_TEST_EXPECT(in_tree);

    gui_fixture_close(&made.fixture);
    tb_image_destroy(renderer, picture);
    tb_renderer_destroy(renderer);
    tb_window_destroy(window);
    tb_window_system_close(system);
}
