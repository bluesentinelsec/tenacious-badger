/* Dragging and dropping: a drag begun by hand from a widget that holds the
 * mouse, and by a drag source once the mouse has moved; the widgets it
 * passes over told as it enters, moves and leaves; what is dropped given
 * to the widget under the mouse and its ancestors until one takes it; the
 * source told how it ended; and a drag ended by Escape, by its source
 * going, and by the window losing the focus. */
#include "badger/test.h"
#include "gui_fixture.h"

#include "badger/str.h"

#include <string.h>

/* What a drop target was given. */
typedef struct drops
{
    int count;
    int number; /* the dragged bytes, read as an int */
    char type[16];
    bool accept; /* take what is dropped */
    tb_widget source;
} drops;

static void take_drop(const tb_gui_event *event, void *user)
{
    drops *const record = user;

    record->count++;
    TB_TEST_REQUIRE(event->drag != NULL);
    record->source = event->drag->source;
    memcpy(record->type, event->drag->type, tb_str_length(event->drag->type) + 1);
    if (event->drag->size == sizeof(record->number))
    {
        memcpy(&record->number, event->drag->data, sizeof(record->number));
    }
    if (record->accept)
    {
        tb_gui_accept_event(event);
    }
}

/* How a drag ended, as its source was told. */
typedef struct endings
{
    int count;
    bool dropped;
} endings;

static void take_end(const tb_gui_event *event, void *user)
{
    endings *const record = user;

    record->count++;
    record->dropped = event->dropped;
}

/* Begin a drag of a number from the widget pressed, at its press. */
static void drag_on_press(const tb_gui_event *event, void *user)
{
    const int number = 7;

    (void)user;
    TB_TEST_EXPECT(tb_widget_drag(event->widget, &(tb_gui_drag_desc){.type = "number",
                                                                     .data = &number,
                                                                     .size = sizeof(number),
                                                                     .text = "Seven"}));
}

/* Two boxes side by side, and a third in a frame, each in its cell. */
typedef struct board
{
    gui_fixture fixture;
    tb_widget from;
    tb_widget to;
    tb_widget holder;
    tb_widget inner;
} board;

static void open_board(board *made)
{
    gui_fixture_open(&made->fixture, 1.0f);
    const tb_widget root = tb_gui_root(made->fixture.gui);

    made->from = gui_box(root, 100.0f, 100.0f);
    made->to = gui_box(root, 100.0f, 100.0f);
    made->holder = tb_frame(root, &(tb_frame_desc){.padding = 10.0f, .background = true});
    made->inner = gui_box(made->holder, 80.0f, 80.0f);
    TB_TEST_REQUIRE(tb_grid(made->from, &(tb_grid_options){.column = 0}));
    TB_TEST_REQUIRE(tb_grid(made->to, &(tb_grid_options){.column = 1}));
    TB_TEST_REQUIRE(tb_grid(made->holder, &(tb_grid_options){.column = 2}));
    TB_TEST_REQUIRE(tb_grid(made->inner, NULL));
    gui_update(&made->fixture);
}

static void move_to(board *made, tb_widget widget)
{
    const tb_vec2 middle = gui_middle(tb_widget_rect(widget));

    gui_move(&made->fixture, middle.x, middle.y);
    gui_update(&made->fixture);
}

/* A drag begun at a press carries its bytes to the widget the button comes
 * up over, which is entered, moved over and left as the mouse goes. */
TB_TEST(gui_drag, what_is_dragged_is_dropped_on_the_widget_under_the_mouse)
{
    board made = {0};
    drops taken = {.accept = true};
    endings ended = {0};
    gui_log to_log = {0};
    gui_log from_log = {0};

    open_board(&made);
    TB_TEST_REQUIRE(tb_bind(made.from, TB_GUI_EVENT_PRESS, drag_on_press, NULL));
    TB_TEST_REQUIRE(tb_bind(made.from, TB_GUI_EVENT_DRAG_END, take_end, &ended));
    TB_TEST_REQUIRE(tb_bind(made.to, TB_GUI_EVENT_DROP, take_drop, &taken));
    gui_record_all(made.to, &to_log);
    gui_record_all(made.from, &from_log);
    TB_TEST_EXPECT(tb_gui_dragging(made.fixture.gui) == NULL);

    move_to(&made, made.from);
    gui_press(&made.fixture, TB_MOUSE_BUTTON_LEFT);
    gui_update(&made.fixture);
    const tb_gui_drag *const drag = tb_gui_dragging(made.fixture.gui);
    TB_TEST_REQUIRE(drag != NULL);
    TB_TEST_EXPECT_STRING(drag->type, ==, "number");
    TB_TEST_EXPECT_STRING(drag->text, ==, "Seven");
    TB_TEST_EXPECT(tb_widget_equal(drag->source, made.from));
    /* It begins over its own source. */
    TB_TEST_EXPECT_UINT(gui_log_count(&from_log, TB_GUI_EVENT_DRAG_ENTER, made.from), ==, 1);

    move_to(&made, made.to);
    TB_TEST_EXPECT_UINT(gui_log_count(&from_log, TB_GUI_EVENT_DRAG_LEAVE, made.from), ==, 1);
    TB_TEST_EXPECT_UINT(gui_log_count(&to_log, TB_GUI_EVENT_DRAG_ENTER, made.to), ==, 1);
    TB_TEST_EXPECT_UINT(gui_log_count(&to_log, TB_GUI_EVENT_DRAG_MOTION, made.to), ==, 1);
    /* The source still holds the mouse: the target is not entered as by a
     * mouse that is free. */
    TB_TEST_EXPECT_UINT(gui_log_count(&to_log, TB_GUI_EVENT_ENTER, made.to), ==, 0);

    gui_release(&made.fixture, TB_MOUSE_BUTTON_LEFT);
    gui_update(&made.fixture);
    TB_TEST_EXPECT_INT(taken.count, ==, 1);
    TB_TEST_EXPECT_INT(taken.number, ==, 7);
    TB_TEST_EXPECT_STRING(taken.type, ==, "number");
    TB_TEST_EXPECT(tb_widget_equal(taken.source, made.from));
    TB_TEST_EXPECT_UINT(gui_log_count(&to_log, TB_GUI_EVENT_DRAG_LEAVE, made.to), ==, 1);
    TB_TEST_EXPECT_INT(ended.count, ==, 1);
    TB_TEST_EXPECT(ended.dropped);
    TB_TEST_EXPECT(tb_gui_dragging(made.fixture.gui) == NULL);
    /* The release that dropped is no click of the source. */
    TB_TEST_EXPECT_UINT(gui_log_count(&from_log, TB_GUI_EVENT_CLICK, made.from), ==, 0);
    TB_TEST_EXPECT_UINT(gui_log_count(&from_log, TB_GUI_EVENT_RELEASE, made.from), ==, 1);
    gui_fixture_close(&made.fixture);
}

/* A drop is given to the widget under the mouse, then to its ancestors,
 * until one takes it; one that none takes ends the drag not dropped. */
TB_TEST(gui_drag, a_drop_goes_up_the_tree_until_it_is_taken)
{
    board made = {0};
    drops inner = {0};
    drops holder = {.accept = true};
    endings ended = {0};

    open_board(&made);
    TB_TEST_REQUIRE(tb_bind(made.from, TB_GUI_EVENT_PRESS, drag_on_press, NULL));
    TB_TEST_REQUIRE(tb_bind(made.from, TB_GUI_EVENT_DRAG_END, take_end, &ended));
    TB_TEST_REQUIRE(tb_bind(made.inner, TB_GUI_EVENT_DROP, take_drop, &inner));
    TB_TEST_REQUIRE(tb_bind(made.holder, TB_GUI_EVENT_DROP, take_drop, &holder));

    move_to(&made, made.from);
    gui_press(&made.fixture, TB_MOUSE_BUTTON_LEFT);
    move_to(&made, made.inner);
    gui_release(&made.fixture, TB_MOUSE_BUTTON_LEFT);
    gui_update(&made.fixture);
    /* The box saw it and let it go on; the frame took it. */
    TB_TEST_EXPECT_INT(inner.count, ==, 1);
    TB_TEST_EXPECT_INT(holder.count, ==, 1);
    TB_TEST_EXPECT(ended.dropped);

    /* Over a widget that does not take it, nothing is dropped. */
    move_to(&made, made.from);
    gui_press(&made.fixture, TB_MOUSE_BUTTON_LEFT);
    move_to(&made, made.to);
    gui_release(&made.fixture, TB_MOUSE_BUTTON_LEFT);
    gui_update(&made.fixture);
    TB_TEST_EXPECT_INT(ended.count, ==, 2);
    TB_TEST_EXPECT(!ended.dropped);
    gui_fixture_close(&made.fixture);
}

/* A drag source begins its drag once the mouse has moved from its press;
 * a press and a release in place is still a click. */
TB_TEST(gui_drag, a_drag_source_begins_once_the_mouse_has_moved)
{
    board made = {0};
    drops taken = {.accept = true};
    gui_log from_log = {0};
    const int number = 42;

    open_board(&made);
    TB_TEST_REQUIRE(tb_drag_source(made.from, &(tb_gui_drag_desc){.type = "number",
                                                                  .data = &number,
                                                                  .size = sizeof(number),
                                                                  .text = "Forty-two"}));
    TB_TEST_REQUIRE(tb_bind(made.to, TB_GUI_EVENT_DROP, take_drop, &taken));
    gui_record_all(made.from, &from_log);
    const tb_vec2 start = gui_middle(tb_widget_rect(made.from));

    /* A click. */
    gui_click(&made.fixture, start);
    TB_TEST_EXPECT_UINT(gui_log_count(&from_log, TB_GUI_EVENT_CLICK, made.from), ==, 1);
    TB_TEST_EXPECT(tb_gui_dragging(made.fixture.gui) == NULL);

    /* A press, and a move too short to be a drag. */
    gui_press(&made.fixture, TB_MOUSE_BUTTON_LEFT);
    gui_move(&made.fixture, start.x + TB_GUI_DRAG_DISTANCE * 0.5f, start.y);
    gui_update(&made.fixture);
    TB_TEST_EXPECT(tb_gui_dragging(made.fixture.gui) == NULL);
    /* Far enough: the drag is of what the source was given. */
    gui_move(&made.fixture, start.x + TB_GUI_DRAG_DISTANCE * 2.0f, start.y);
    gui_update(&made.fixture);
    TB_TEST_REQUIRE(tb_gui_dragging(made.fixture.gui) != NULL);
    TB_TEST_EXPECT_STRING(tb_gui_dragging(made.fixture.gui)->text, ==, "Forty-two");
    /* What is dragged is drawn beside the mouse. */
    size_t dragging = 0;
    size_t resting = 0;
    (void)tb_gui_commands(made.fixture.gui, &dragging);
    move_to(&made, made.to);
    gui_release(&made.fixture, TB_MOUSE_BUTTON_LEFT);
    gui_update(&made.fixture);
    (void)tb_gui_commands(made.fixture.gui, &resting);
    TB_TEST_EXPECT(dragging > resting);
    TB_TEST_EXPECT_INT(taken.count, ==, 1);
    TB_TEST_EXPECT_INT(taken.number, ==, 42);

    /* No longer a source: a press moved begins nothing. */
    TB_TEST_REQUIRE(tb_drag_source(made.from, NULL));
    move_to(&made, made.from);
    gui_press(&made.fixture, TB_MOUSE_BUTTON_LEFT);
    move_to(&made, made.to);
    TB_TEST_EXPECT(tb_gui_dragging(made.fixture.gui) == NULL);
    gui_release(&made.fixture, TB_MOUSE_BUTTON_LEFT);
    gui_update(&made.fixture);
    TB_TEST_EXPECT(!tb_drag_source(TB_WIDGET_NONE, NULL));
    gui_fixture_close(&made.fixture);
}

/* Escape, the window losing the focus, a cancel, and the source destroyed
 * each end a drag with nothing dropped. */
TB_TEST(gui_drag, a_drag_is_ended_without_a_drop)
{
    board made = {0};
    drops taken = {.accept = true};
    endings ended = {0};
    tb_window_event lost = {.type = TB_WINDOW_EVENT_FOCUS_LOST};

    open_board(&made);
    TB_TEST_REQUIRE(tb_bind(made.from, TB_GUI_EVENT_PRESS, drag_on_press, NULL));
    TB_TEST_REQUIRE(tb_bind(made.from, TB_GUI_EVENT_DRAG_END, take_end, &ended));
    TB_TEST_REQUIRE(tb_bind(made.to, TB_GUI_EVENT_DROP, take_drop, &taken));

    /* Escape. */
    move_to(&made, made.from);
    gui_press(&made.fixture, TB_MOUSE_BUTTON_LEFT);
    move_to(&made, made.to);
    gui_key(&made.fixture, TB_KEY_ESCAPE, 0);
    TB_TEST_EXPECT(tb_gui_dragging(made.fixture.gui) == NULL);
    TB_TEST_EXPECT_INT(ended.count, ==, 1);
    TB_TEST_EXPECT(!ended.dropped);
    gui_release(&made.fixture, TB_MOUSE_BUTTON_LEFT);
    gui_update(&made.fixture);
    TB_TEST_EXPECT_INT(taken.count, ==, 0);

    /* The focus lost. */
    move_to(&made, made.from);
    gui_press(&made.fixture, TB_MOUSE_BUTTON_LEFT);
    move_to(&made, made.to);
    tb_gui_feed_event(made.fixture.gui, &lost);
    gui_update(&made.fixture);
    TB_TEST_EXPECT(tb_gui_dragging(made.fixture.gui) == NULL);
    TB_TEST_EXPECT_INT(ended.count, ==, 2);

    /* Cancelled by hand. */
    move_to(&made, made.from);
    gui_press(&made.fixture, TB_MOUSE_BUTTON_LEFT);
    gui_update(&made.fixture);
    TB_TEST_REQUIRE(tb_gui_dragging(made.fixture.gui) != NULL);
    tb_gui_cancel_drag(made.fixture.gui);
    TB_TEST_EXPECT_INT(ended.count, ==, 3);
    gui_release(&made.fixture, TB_MOUSE_BUTTON_LEFT);
    gui_update(&made.fixture);

    /* The source destroyed: nothing is left to tell. */
    move_to(&made, made.from);
    gui_press(&made.fixture, TB_MOUSE_BUTTON_LEFT);
    gui_update(&made.fixture);
    TB_TEST_REQUIRE(tb_gui_dragging(made.fixture.gui) != NULL);
    tb_widget_destroy(made.from);
    gui_update(&made.fixture);
    TB_TEST_EXPECT(tb_gui_dragging(made.fixture.gui) == NULL);
    TB_TEST_EXPECT_INT(ended.count, ==, 3);
    TB_TEST_EXPECT_INT(taken.count, ==, 0);
    gui_fixture_close(&made.fixture);
}

/* Only a widget that holds the mouse begins a drag, and only one at a time. */
TB_TEST(gui_drag, only_the_widget_that_holds_the_mouse_drags)
{
    board made = {0};
    const tb_gui_drag_desc desc = {.type = "thing"};

    open_board(&made);
    TB_TEST_EXPECT(!tb_widget_drag(made.from, &desc));
    TB_TEST_EXPECT(!tb_widget_drag(TB_WIDGET_NONE, &desc));
    move_to(&made, made.from);
    gui_press(&made.fixture, TB_MOUSE_BUTTON_LEFT);
    gui_update(&made.fixture);
    TB_TEST_EXPECT(!tb_widget_drag(made.to, &desc));
    TB_TEST_EXPECT(tb_widget_drag(made.from, &desc));
    TB_TEST_EXPECT(!tb_widget_drag(made.from, &desc));
    /* A drag without text or bytes carries its type alone. */
    TB_TEST_EXPECT_STRING(tb_gui_dragging(made.fixture.gui)->text, ==, "");
    TB_TEST_EXPECT_UINT(tb_gui_dragging(made.fixture.gui)->size, ==, 0);
    gui_release(&made.fixture, TB_MOUSE_BUTTON_LEFT);
    gui_update(&made.fixture);
    gui_fixture_close(&made.fixture);
}
