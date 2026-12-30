/* Navigation by the ui actions: a gamepad's d-pad, stick and face buttons
 * move and press the focus through the input's ticks, a held direction
 * repeats after a delay, the keyboard is not taken twice, the keyboard's
 * keys follow the player's rebinds of the ui context, the confirm swap
 * turns Accept and Back around, the right stick scrolls, and nothing acts
 * while the input listens for a key to bind. */
#include "badger/input.h"

#include "badger/test.h"
#include "gui_fixture.h"

/* The input's tick: 64 a second, a length that sums exactly. */
#define TICK (1.0 / 64.0)

#define PAD TB_INPUT_DEVICE_GAMEPAD(0)

typedef struct actions_case
{
    gui_fixture fixture;
    tb_input *input;
    tb_input_player *player;
    tb_input_context ui;
    tb_widget column[3];
    size_t presses[3];
} actions_case;

static void on_press(const tb_gui_event *event, void *user)
{
    size_t *const count = (size_t *)user;
    (void)event;
    (*count)++;
}

static tb_widget focused(const actions_case *made)
{
    tb_gui_stats stats = {0};
    tb_gui_stats_of(made->fixture.gui, &stats);
    return stats.focus;
}

/* Three buttons in a column, the first focused, and the GUI following the
 * ui actions of an input's only player, whose pad is device PAD. */
static void open_case_with(actions_case *made, double delay, double interval)
{
    gui_fixture_open(&made->fixture, 1.0f);
    const tb_widget form = tb_frame(tb_gui_root(made->fixture.gui), NULL);
    TB_TEST_REQUIRE(tb_grid(form, NULL));
    for (int32_t row = 0; row < 3; row++)
    {
        made->column[row] = tb_button(form, TB_TEMPORARY(tb_button_desc, .text = "item"));
        TB_TEST_REQUIRE(tb_grid(made->column[row], TB_TEMPORARY(tb_grid_options, .row = row)));
        TB_TEST_REQUIRE(
            tb_bind(made->column[row], TB_GUI_EVENT_COMMAND, on_press, &made->presses[row]));
    }
    made->input = tb_input_create(NULL);
    TB_TEST_REQUIRE_INT(tb_input_load_ui(made->input, NULL), ==, TB_INPUT_FILE_OK);
    made->ui = tb_input_find_context(made->input, TB_INPUT_UI_CONTEXT);
    made->player = tb_input_player_at(made->input, 0);
    tb_input_add_context(made->player, made->ui, 0);
    tb_input_assign_device(made->input, PAD, 0);
    tb_gui_use_input(made->fixture.gui,
                     TB_TEMPORARY(tb_gui_input_desc, .player = made->player, .repeat_delay = delay,
                                  .repeat_interval = interval));
    gui_update(&made->fixture);
    TB_TEST_REQUIRE(tb_widget_focus(made->column[0]));
    gui_update(&made->fixture);
}

static void open_case(actions_case *made)
{
    open_case_with(made, 0.0, 0.0);
}

static void close_case(actions_case *made)
{
    gui_fixture_close(&made->fixture);
    tb_input_destroy(made->input);
}

/* Ticks of the input, each followed by an update of the GUI, as frames
 * follow ticks. */
static void run(actions_case *made, size_t ticks)
{
    for (size_t index = 0; index < ticks; index++)
    {
        tb_input_tick(made->input, TICK);
        gui_update(&made->fixture);
    }
}

static void pad_key(actions_case *made, tb_input_key key, bool down)
{
    tb_input_feed_key(made->input, PAD, key,
                      TB_LITERAL(tb_input_value){down ? 1.0f : 0.0f, 0.0f, 0.0f});
}

/* A pad's button pressed for one tick and let go. */
static void pad_tap(actions_case *made, tb_input_key key)
{
    pad_key(made, key, true);
    run(made, 1);
    pad_key(made, key, false);
    run(made, 1);
}

TB_TEST(gui_actions, a_gamepads_ui_actions_move_and_press_the_focus)
{
    actions_case made = TB_ZERO;
    open_case(&made);

    pad_tap(&made, TB_INPUT_KEY_GAMEPAD_DPAD_DOWN);
    TB_TEST_EXPECT(tb_widget_equal(focused(&made), made.column[1]));
    /* The stick pushed past its threshold is a direction too. */
    tb_input_feed_key(made.input, PAD, TB_INPUT_KEY_GAMEPAD_LEFT_STICK_Y,
                      TB_LITERAL(tb_input_value){-0.9f, 0.0f, 0.0f});
    run(&made, 1);
    tb_input_feed_key(made.input, PAD, TB_INPUT_KEY_GAMEPAD_LEFT_STICK_Y,
                      TB_LITERAL(tb_input_value){0});
    run(&made, 1);
    TB_TEST_EXPECT(tb_widget_equal(focused(&made), made.column[2]));
    pad_tap(&made, TB_INPUT_KEY_GAMEPAD_FACE_SOUTH);
    TB_TEST_EXPECT_UINT(made.presses[2], ==, 1);
    /* Accept is pressed once however long the button is held. */
    pad_key(&made, TB_INPUT_KEY_GAMEPAD_FACE_SOUTH, true);
    run(&made, 90);
    pad_key(&made, TB_INPUT_KEY_GAMEPAD_FACE_SOUTH, false);
    run(&made, 1);
    TB_TEST_EXPECT_UINT(made.presses[2], ==, 2);
    TB_TEST_EXPECT(tb_gui_focus_visible(made.fixture.gui));
    close_case(&made);
}

TB_TEST(gui_actions, a_direction_held_repeats_after_a_delay)
{
    actions_case made = TB_ZERO;
    /* A quarter of a second before it repeats, and an eighth between. */
    open_case_with(&made, 0.25, 0.125);
    const tb_widget form = tb_widget_parent(made.column[0]);
    TB_TEST_REQUIRE(tb_widget_set(
        form, "focus_wrap",
        TB_TEMPORARY(tb_gui_value, TB_GUI_TYPE_FLAGS, {.flags = TB_GUI_WRAP_VERTICAL})));
    gui_update(&made.fixture);

    /* Held for 15 ticks, short of the delay: one move. */
    pad_key(&made, TB_INPUT_KEY_GAMEPAD_DPAD_DOWN, true);
    run(&made, 15);
    TB_TEST_EXPECT(tb_widget_equal(focused(&made), made.column[1]));
    /* At 16 ticks it repeats, and every 8 after: by 31, two more moves, to
     * the last and around the column to the first; at 32, one more. */
    run(&made, 16);
    TB_TEST_EXPECT(tb_widget_equal(focused(&made), made.column[0]));
    run(&made, 1);
    TB_TEST_EXPECT(tb_widget_equal(focused(&made), made.column[1]));
    pad_key(&made, TB_INPUT_KEY_GAMEPAD_DPAD_DOWN, false);
    run(&made, 1);
    /* Let go and pressed again, it moves at once. */
    pad_tap(&made, TB_INPUT_KEY_GAMEPAD_DPAD_DOWN);
    TB_TEST_EXPECT(tb_widget_equal(focused(&made), made.column[2]));
    close_case(&made);
}

TB_TEST(gui_actions, the_keyboard_moves_the_focus_once_not_twice)
{
    actions_case made = TB_ZERO;
    open_case(&made);

    /* The key reaches the GUI as a window event, and the input as one too,
     * as the game loop gives it to both: the action is not taken again. */
    const tb_window_event down = {.type = TB_WINDOW_EVENT_KEY_DOWN, .key = TB_KEY_DOWN};
    const tb_window_event up = {.type = TB_WINDOW_EVENT_KEY_UP, .key = TB_KEY_DOWN};
    (void)tb_input_feed_window_event(made.input, &down);
    tb_gui_feed_event(made.fixture.gui, &down);
    run(&made, 1);
    (void)tb_input_feed_window_event(made.input, &up);
    tb_gui_feed_event(made.fixture.gui, &up);
    run(&made, 1);
    TB_TEST_EXPECT(tb_widget_equal(focused(&made), made.column[1]));
    close_case(&made);
}

/* The mapping of the ui context from a key to an action. */
static size_t mapping_of(const actions_case *made, const char *action, tb_input_key key)
{
    const tb_input_action wanted = tb_input_find_action(made->input, action);
    const size_t count = tb_input_context_mapping_count(made->input, made->ui);
    size_t found = count;
    for (size_t index = 0; index < count && found == count; index++)
    {
        tb_input_mapping_info info = TB_ZERO;
        tb_input_context_mapping_at(made->input, made->ui, index, &info);
        if (info.action.id == wanted.id && info.key == key)
        {
            found = index;
        }
    }
    TB_TEST_REQUIRE_UINT(found, <, count);
    return found;
}

TB_TEST(gui_actions, the_keyboards_keys_follow_the_players_rebinds)
{
    actions_case made = TB_ZERO;
    open_case(&made);

    tb_input_rebind(made.player, made.ui, mapping_of(&made, "ui_down", TB_INPUT_KEY_DOWN),
                    TB_INPUT_KEY_S);
    gui_update(&made.fixture);
    TB_TEST_EXPECT(tb_gui_key_action(made.fixture.gui, TB_KEY_S, 0) == TB_GUI_NAV_DOWN);
    TB_TEST_EXPECT(tb_gui_key_action(made.fixture.gui, TB_KEY_DOWN, 0) == TB_GUI_NAV_NONE);
    gui_key(&made.fixture, TB_KEY_S, 0);
    TB_TEST_EXPECT(tb_widget_equal(focused(&made), made.column[1]));
    /* Tab and the keys with modifiers stay as the GUI maps them. */
    TB_TEST_EXPECT(tb_gui_key_action(made.fixture.gui, TB_KEY_TAB, 0) == TB_GUI_NAV_NEXT);
    /* Stopping maps the keys as before. */
    tb_gui_use_input(made.fixture.gui, NULL);
    TB_TEST_EXPECT(tb_gui_key_action(made.fixture.gui, TB_KEY_S, 0) == TB_GUI_NAV_NONE);
    TB_TEST_EXPECT(tb_gui_key_action(made.fixture.gui, TB_KEY_DOWN, 0) == TB_GUI_NAV_DOWN);
    TB_TEST_EXPECT(tb_gui_key_action(made.fixture.gui, TB_KEY_ESCAPE, 0) == TB_GUI_NAV_BACK);
    close_case(&made);
}

TB_TEST(gui_actions, swapping_the_face_buttons_accepts_with_east)
{
    actions_case made = TB_ZERO;
    open_case(&made);
    size_t backs = 0;
    TB_TEST_REQUIRE(tb_bind(tb_gui_root(made.fixture.gui), TB_GUI_EVENT_BACK, on_press, &backs));

    tb_input_context_swap_keys(made.input, made.ui, TB_INPUT_KEY_GAMEPAD_FACE_SOUTH,
                               TB_INPUT_KEY_GAMEPAD_FACE_EAST);
    pad_tap(&made, TB_INPUT_KEY_GAMEPAD_FACE_EAST);
    TB_TEST_EXPECT_UINT(made.presses[0], ==, 1);
    TB_TEST_EXPECT_UINT(backs, ==, 0);
    pad_tap(&made, TB_INPUT_KEY_GAMEPAD_FACE_SOUTH);
    TB_TEST_EXPECT_UINT(backs, ==, 1);
    TB_TEST_EXPECT_UINT(made.presses[0], ==, 1);
    close_case(&made);
}

TB_TEST(gui_actions, nothing_acts_while_the_input_listens_for_a_key)
{
    actions_case made = TB_ZERO;
    open_case(&made);

    tb_input_listen(made.input, TB_TEMPORARY(tb_input_listen_desc, .player = made.player));
    gui_key(&made.fixture, TB_KEY_ENTER, 0);
    pad_tap(&made, TB_INPUT_KEY_GAMEPAD_DPAD_DOWN);
    TB_TEST_EXPECT_UINT(made.presses[0], ==, 0);
    TB_TEST_EXPECT(tb_widget_equal(focused(&made), made.column[0]));
    TB_TEST_EXPECT_INT(tb_input_listen_result(made.input, NULL), ==, TB_INPUT_LISTEN_CAPTURED);
    /* After, the GUI takes them again. */
    pad_tap(&made, TB_INPUT_KEY_GAMEPAD_DPAD_DOWN);
    TB_TEST_EXPECT(tb_widget_equal(focused(&made), made.column[1]));
    close_case(&made);
}

static void on_wheel(const tb_gui_event *event, void *user)
{
    float *const notches = (float *)user;
    *notches += event->wheel.y;
}

TB_TEST(gui_actions, the_right_stick_scrolls_the_widget_with_the_focus)
{
    actions_case made = TB_ZERO;
    open_case(&made);
    float notches = 0.0f;
    TB_TEST_REQUIRE(tb_bind(made.column[0], TB_GUI_EVENT_WHEEL, on_wheel, &notches));

    /* A second of the stick held all the way up scrolls up by the rate's
     * notches, given at each update. */
    tb_input_feed_key(made.input, PAD, TB_INPUT_KEY_GAMEPAD_RIGHT_STICK_Y,
                      TB_LITERAL(tb_input_value){1.0f, 0.0f, 0.0f});
    run(&made, 64);
    TB_TEST_EXPECT_FLOAT_NEAR(notches, TB_GUI_SCROLL_NOTCHES_PER_SECOND, 0.2);
    /* Pushed down, it scrolls the other way. */
    tb_input_feed_key(made.input, PAD, TB_INPUT_KEY_GAMEPAD_RIGHT_STICK_Y,
                      TB_LITERAL(tb_input_value){-1.0f, 0.0f, 0.0f});
    run(&made, 128);
    TB_TEST_EXPECT(notches < 0.0f);
    close_case(&made);
}
