/* The game loop's input: the loop makes an input with the engine's ui
 * actions, or takes the game's, or none; gives it the window's events and
 * the gamepads' states; ticks it once before each of the game's ticks, so
 * that a tap is seen once at any frame rate, and on while the game is
 * paused; replays a recording of it to the same actions; assigns pads to
 * players as they come, tells the game of each, gives a pad that comes back
 * to the player who lost it, and waits for a player whose pad went;
 * releases keys when the focus goes; swaps Accept and
 * Back as `controls.gamepad.confirm_button` says, live; and shows prompts
 * for the device a player used last.
 *
 * Every case runs without a window, on a clock that moves only by frames. */
#include "badger/game_loop.h"
#include "badger/memory.h"
#include "badger/settings.h"
#include "badger/str.h"

#include "badger/test.h"

#define MILLISECOND UINT64_C(1000000)

/* The most ticks a case remembers. */
#define MOST_TICKS 512u

/* The most pads a case is told of. */
#define MOST_PAD_EVENTS 32u

typedef struct game
{
    uint64_t now;
    uint64_t frame_cost;
    tb_game_loop *loop;
    tb_input_action jump; /* A gameplay action the case defines, or none. */
    uint64_t ticks;
    uint64_t jumps;                /* Ticks in which jump triggered. */
    bool jumped[MOST_TICKS];       /* By tick: jump triggered. */
    uint64_t input_ticks_seen;     /* The input's ticks when the game last ticked. */
    bool input_ticked_before_game; /* Every game tick came right after an input tick. */
    /* The pads the loop told the game of, and whose the last was when it
     * was told. */
    tb_game_gamepad_event pad_events[MOST_PAD_EVENTS];
    size_t pad_event_count;
    size_t pad_owner_when_told;
} game;

static uint64_t fake_now(void *context)
{
    const game *const state = (const game *)context;
    return state->now;
}

static void fake_wait_until(void *context, uint64_t nanoseconds)
{
    game *const state = (game *)context;
    if (nanoseconds > state->now)
    {
        state->now = nanoseconds;
    }
}

static void on_tick(void *context, const tb_game_time *time)
{
    game *const state = (game *)context;
    tb_input *const input = tb_game_loop_input(state->loop);
    const uint64_t ticked = tb_input_tick_count(input);

    if (ticked != state->input_ticks_seen + 1 && state->ticks > 0)
    {
        state->input_ticked_before_game = false;
    }
    state->input_ticks_seen = ticked;
    if (state->jump.id != 0 && tb_input_action_triggered(tb_input_player_at(input, 0), state->jump))
    {
        state->jumps++;
        if (time->tick < MOST_TICKS)
        {
            state->jumped[time->tick] = true;
        }
    }
    state->ticks++;
}

static void on_frame(void *context, const tb_game_time *time)
{
    game *const state = (game *)context;
    (void)time;
    state->now += state->frame_cost;
}

static void on_gamepad(void *context, const tb_game_gamepad_event *event)
{
    game *const state = (game *)context;

    TB_TEST_REQUIRE_UINT(state->pad_event_count, <, MOST_PAD_EVENTS);
    state->pad_events[state->pad_event_count] = *event;
    state->pad_event_count++;
    state->pad_owner_when_told = tb_input_device_player(tb_game_loop_input(state->loop),
                                                        TB_INPUT_DEVICE_GAMEPAD(event->slot));
}

typedef struct fixture
{
    tb_settings *settings;
    tb_engine_settings *engine;
    tb_game_clock clock;
    tb_game_loop *loop;
} fixture;

static fixture make_loop_with(game *state, const char *values, const tb_game_loop_options *extra)
{
    fixture made = {0};
    tb_game_loop_options options = extra != NULL ? *extra : TB_LITERAL(tb_game_loop_options){0};

    made.settings = tb_settings_create();
    made.engine = (tb_engine_settings *)tb_calloc(1, sizeof(tb_engine_settings));
    tb_engine_settings_add(
        made.settings, TB_TEMPORARY(tb_engine_settings_options, .developer = true), made.engine);
    if (values != NULL)
    {
        TB_TEST_REQUIRE_UINT(tb_settings_load_text(made.settings, TB_SETTING_LAYER_COMMAND_LINE,
                                                   values, tb_str_length(values), NULL, NULL),
                             ==, 0);
    }
    made.clock =
        TB_LITERAL(tb_game_clock){.now = fake_now, .wait_until = fake_wait_until, .context = state};
    options.settings = made.engine;
    options.clock = &made.clock;
    options.callbacks = TB_LITERAL(tb_game_loop_callbacks){
        .tick = on_tick, .frame = on_frame, .gamepad = on_gamepad, .context = state};
    state->input_ticked_before_game = true;
    made.loop = tb_game_loop_create(&options);
    state->loop = made.loop;
    return made;
}

static fixture make_loop(game *state, const char *values)
{
    return make_loop_with(state, values, NULL);
}

static void release_loop(fixture *made)
{
    tb_game_loop_destroy(made->loop);
    tb_settings_destroy(made->settings);
    tb_free(made->engine);
}

static void step(fixture *made, size_t frames)
{
    for (size_t index = 0; index < frames; index++)
    {
        (void)tb_game_loop_step(made->loop);
    }
}

static void key(fixture *made, tb_key which, bool down)
{
    const tb_window_event event = {.type = down ? TB_WINDOW_EVENT_KEY_DOWN : TB_WINDOW_EVENT_KEY_UP,
                                   .key = which};
    tb_game_loop_inject(made->loop, &event);
}

/* A gameplay context of the case's own above ui: jump on Space, pressed. */
static void add_gameplay(game *state, tb_input *input)
{
    static const tb_input_trigger pressed = {.type = TB_INPUT_TRIGGER_PRESSED};
    state->jump = tb_input_create_action(
        input, TB_TEMPORARY(tb_input_action_desc, .name = "jump", .type = TB_INPUT_VALUE_BOOL));
    const tb_input_context gameplay = tb_input_create_context(input, "gameplay");
    tb_input_context_map(input, gameplay,
                         TB_TEMPORARY(tb_input_mapping_desc, .action = state->jump,
                                      .key = TB_INPUT_KEY_SPACE, .triggers = &pressed,
                                      .trigger_count = 1));
    tb_input_add_context(tb_input_player_at(input, 0), gameplay, 10);
}

static tb_gamepad_state pad_state(uint32_t buttons)
{
    return TB_LITERAL(tb_gamepad_state){.connected = true, .buttons = buttons};
}

/* ---------------------------------------------------------------------------
 * The input the loop owns.
 * ------------------------------------------------------------------------- */

TB_TEST(game_loop_input, the_loop_makes_an_input_with_the_ui_context_on_its_stack)
{
    game state = {.frame_cost = 10 * MILLISECOND};
    fixture made = make_loop(&state, NULL);
    tb_input *const input = tb_game_loop_input(made.loop);

    TB_TEST_REQUIRE(input != NULL);
    TB_TEST_EXPECT_UINT(tb_input_player_count(input), ==, 1);
    const tb_input_context ui = tb_input_find_context(input, TB_INPUT_UI_CONTEXT);
    TB_TEST_REQUIRE(ui.id != 0);
    TB_TEST_EXPECT(tb_input_has_context(tb_input_player_at(input, 0), ui));
    TB_TEST_EXPECT(tb_input_find_action(input, "ui_accept").id != 0);
    TB_TEST_EXPECT(tb_input_find_action(input, "ui_scroll").id != 0);
    /* Without a window it opens no gamepads. */
    TB_TEST_EXPECT(tb_game_loop_gamepads(made.loop) == NULL);
    release_loop(&made);
}

/* The engine's ui definitions are a badger-input file, given as text for a
 * game that starts its own from them; made once, their names are taken. */
TB_TEST(game_loop_input, the_ui_definitions_are_a_file_of_their_own)
{
    size_t length = 0;
    const char *const text = tb_input_ui_definitions(&length);
    tb_input *const input = tb_input_create(NULL);

    TB_TEST_REQUIRE_UINT(length, >, 0);
    TB_TEST_EXPECT(text[0] == '{');
    TB_TEST_EXPECT(text[length] == '\0');
    TB_TEST_EXPECT_INT(tb_input_load(input, text, length, "ui.json", NULL), ==, TB_INPUT_FILE_OK);
    TB_TEST_EXPECT(tb_input_find_context(input, TB_INPUT_UI_CONTEXT).id != 0);
    TB_TEST_EXPECT_INT(tb_input_load_ui(input, NULL), ==, TB_INPUT_FILE_INVALID);
    tb_input_destroy(input);
}

TB_TEST(game_loop_input, a_tool_may_have_no_input_or_give_its_own)
{
    game state = {.frame_cost = 10 * MILLISECOND};
    fixture none =
        make_loop_with(&state, NULL, TB_TEMPORARY(tb_game_loop_options, .disable_input = true));
    TB_TEST_EXPECT(tb_game_loop_input(none.loop) == NULL);
    /* Prompts without an input are of no key. */
    tb_input_window_prompt prompt = TB_ZERO;
    TB_TEST_EXPECT(!tb_game_loop_action_prompt(none.loop, 0, TB_INPUT_CONTEXT_NONE,
                                               TB_INPUT_ACTION_NONE, &prompt));
    release_loop(&none);

    tb_input *const own = tb_input_create(TB_TEMPORARY(tb_input_options, .player_count = 2));
    game other = {.frame_cost = 10 * MILLISECOND};
    fixture given = make_loop_with(&other, NULL, TB_TEMPORARY(tb_game_loop_options, .input = own));
    TB_TEST_EXPECT(tb_game_loop_input(given.loop) == own);
    /* The game's own input is its own: the loop adds nothing to it. */
    TB_TEST_EXPECT_UINT(tb_input_context_count(own), ==, 0);
    release_loop(&given);
    tb_input_destroy(own);
}

TB_TEST(game_loop_input, input_ticks_once_before_each_of_the_games_ticks)
{
    game state = {.frame_cost = 7 * MILLISECOND};
    fixture made = make_loop(&state, "engine.tick_rate = 60\n");

    step(&made, 200);
    TB_TEST_EXPECT_UINT(state.ticks, >, 60);
    TB_TEST_EXPECT(state.input_ticked_before_game);
    TB_TEST_EXPECT_UINT(tb_input_tick_count(tb_game_loop_input(made.loop)), ==, state.ticks);
    release_loop(&made);
}

/* A key pressed and released within one frame, at a frame rate above the
 * tick rate and below it, triggers jump in exactly one tick. */
TB_TEST(game_loop_input, a_tap_between_ticks_is_seen_once_at_any_frame_rate)
{
    const uint64_t costs[] = {2 * MILLISECOND, 40 * MILLISECOND};

    for (size_t index = 0; index < sizeof(costs) / sizeof(costs[0]); index++)
    {
        game state = {.frame_cost = costs[index]};
        fixture made = make_loop(&state, "engine.tick_rate = 60\n");
        add_gameplay(&state, tb_game_loop_input(made.loop));
        step(&made, 3);
        key(&made, TB_KEY_SPACE, true);
        key(&made, TB_KEY_SPACE, false);
        step(&made, 20);
        TB_TEST_EXPECT_UINT(state.jumps, ==, 1);
        release_loop(&made);
    }
}

TB_TEST(game_loop_input, a_paused_games_input_goes_on_for_its_menus)
{
    game state = {.frame_cost = 25 * MILLISECOND};
    fixture made = make_loop(&state, "engine.tick_rate = 40\n");
    tb_input *const input = tb_game_loop_input(made.loop);
    const tb_input_action accept = tb_input_find_action(input, "ui_accept");
    size_t accepted = 0;

    tb_game_loop_set_paused(made.loop, true);
    step(&made, 2);
    const uint64_t game_ticks = state.ticks;
    const uint64_t before = tb_input_tick_count(input);
    key(&made, TB_KEY_ENTER, true);
    step(&made, 1);
    accepted += tb_input_action_triggered(tb_input_player_at(input, 0), accept) ? 1u : 0u;
    key(&made, TB_KEY_ENTER, false);
    step(&made, 40);
    /* A second of frames: forty ticks of input, none of the game. */
    TB_TEST_EXPECT_UINT(tb_input_tick_count(input) - before, ==, 41);
    TB_TEST_EXPECT_UINT(state.ticks, ==, game_ticks);
    TB_TEST_EXPECT_UINT(accepted, ==, 1);
    release_loop(&made);
}

TB_TEST(game_loop_input, losing_the_focus_releases_the_keys_held)
{
    game state = {.frame_cost = 20 * MILLISECOND};
    fixture made = make_loop(&state, "gameplay.pause_when_unfocused = false\n");
    tb_input *const input = tb_game_loop_input(made.loop);
    const tb_input_player *const player = tb_input_player_at(input, 0);

    key(&made, TB_KEY_DOWN, true);
    step(&made, 2);
    TB_TEST_EXPECT_FLOAT_NEAR(tb_input_key_value(player, TB_INPUT_KEY_DOWN).x, 1.0, 0.0);
    tb_game_loop_inject(made.loop,
                        TB_TEMPORARY(tb_window_event, .type = TB_WINDOW_EVENT_FOCUS_LOST));
    step(&made, 2);
    TB_TEST_EXPECT_FLOAT_NEAR(tb_input_key_value(player, TB_INPUT_KEY_DOWN).x, 0.0, 0.0);
    release_loop(&made);
}

/* ---------------------------------------------------------------------------
 * Recording and replaying.
 * ------------------------------------------------------------------------- */

TB_TEST(game_loop_input, a_recording_replays_to_the_same_actions)
{
    game first = {.frame_cost = 9 * MILLISECOND};
    fixture recorded = make_loop(&first, "engine.tick_rate = 60\n");
    tb_input_recording *const recording = tb_input_recording_create();
    add_gameplay(&first, tb_game_loop_input(recorded.loop));
    tb_input_record(tb_game_loop_input(recorded.loop), recording);
    for (size_t round = 0; round < 5; round++)
    {
        step(&recorded, 3 + round);
        key(&recorded, TB_KEY_SPACE, true);
        step(&recorded, 1);
        key(&recorded, TB_KEY_SPACE, false);
    }
    step(&recorded, 10);
    tb_input_record(tb_game_loop_input(recorded.loop), NULL);
    TB_TEST_REQUIRE_UINT(first.ticks, <, MOST_TICKS);
    TB_TEST_EXPECT_UINT(first.jumps, ==, 5);

    /* Replayed at another frame rate, with keys pressed meanwhile that the
     * input does not see, the same ticks jump. */
    game second = {.frame_cost = 23 * MILLISECOND};
    fixture replayed = make_loop(&second, "engine.tick_rate = 60\n");
    add_gameplay(&second, tb_game_loop_input(replayed.loop));
    tb_game_loop_replay(replayed.loop, recording);
    TB_TEST_EXPECT(tb_game_loop_replaying(replayed.loop));
    size_t frames = 0;
    while (tb_game_loop_replaying(replayed.loop) && frames < 1000)
    {
        key(&replayed, TB_KEY_SPACE, (frames % 2) == 0);
        step(&replayed, 1);
        frames++;
    }
    TB_TEST_EXPECT(!tb_game_loop_replaying(replayed.loop));
    TB_TEST_EXPECT_UINT(second.ticks, >=, first.ticks);
    TB_TEST_EXPECT_UINT(second.jumps, ==, first.jumps);
    for (size_t tick = 0; tick < first.ticks; tick++)
    {
        TB_TEST_EXPECT(first.jumped[tick] == second.jumped[tick]);
    }
    release_loop(&replayed);
    release_loop(&recorded);
    tb_input_recording_destroy(recording);
}

/* ---------------------------------------------------------------------------
 * Gamepads.
 * ------------------------------------------------------------------------- */

TB_TEST(game_loop_input, with_one_player_every_pad_is_player_zeros)
{
    /* A tick a frame. */
    game state = {.frame_cost = 10 * MILLISECOND};
    fixture made = make_loop(&state, "engine.tick_rate = 100\n");
    tb_input *const input = tb_game_loop_input(made.loop);

    const tb_gamepad_state plugged = pad_state(0);
    tb_game_loop_inject_gamepad(made.loop, 0, &plugged, NULL);
    tb_game_loop_inject_gamepad(made.loop, 3, &plugged, NULL);
    TB_TEST_EXPECT_UINT(tb_input_device_player(input, TB_INPUT_DEVICE_GAMEPAD(0)), ==, 0);
    TB_TEST_EXPECT_UINT(tb_input_device_player(input, TB_INPUT_DEVICE_GAMEPAD(3)), ==, 0);
    TB_TEST_EXPECT_UINT(tb_input_device_player(input, TB_INPUT_DEVICE_KEYBOARD), ==, 0);
    /* Either pad's south accepts, once, and the action says a pad's button
     * drove it. */
    const tb_input_action accept = tb_input_find_action(input, "ui_accept");
    const tb_gamepad_state south = pad_state(1u << TB_GAMEPAD_BUTTON_SOUTH);
    size_t triggered = 0;
    uint32_t classes = 0;
    tb_game_loop_inject_gamepad(made.loop, 3, &south, NULL);
    for (size_t frame = 0; frame < 4; frame++)
    {
        tb_input_action_status status = TB_ZERO;
        step(&made, 1);
        tb_input_get_action_status(tb_input_player_at(input, 0), accept, &status);
        if (status.state == TB_INPUT_STATE_TRIGGERED)
        {
            triggered++;
            classes |= status.classes;
        }
    }
    TB_TEST_EXPECT_UINT(triggered, ==, 1);
    TB_TEST_EXPECT_UINT(classes, ==, TB_INPUT_CLASS_GAMEPAD_BUTTONS);
    release_loop(&made);
}

TB_TEST(game_loop_input, pads_go_to_the_first_player_without_one_as_they_come)
{
    tb_input *const own = tb_input_create(TB_TEMPORARY(tb_input_options, .player_count = 3));
    game state = {.frame_cost = 10 * MILLISECOND};
    fixture made = make_loop_with(&state, NULL, TB_TEMPORARY(tb_game_loop_options, .input = own));
    const tb_gamepad_state plugged = pad_state(0);
    const tb_gamepad_state unplugged = {0};

    tb_game_loop_inject_gamepad(made.loop, 0, &plugged, NULL);
    tb_game_loop_inject_gamepad(made.loop, 1, &plugged, NULL);
    TB_TEST_EXPECT_UINT(tb_input_device_player(own, TB_INPUT_DEVICE_GAMEPAD(0)), ==, 0);
    TB_TEST_EXPECT_UINT(tb_input_device_player(own, TB_INPUT_DEVICE_GAMEPAD(1)), ==, 1);
    /* Player 0's pad unplugged, a pad plugged into another slot is player
     * 0's, the first without one. */
    tb_game_loop_inject_gamepad(made.loop, 0, &unplugged, NULL);
    TB_TEST_EXPECT_UINT(tb_input_device_player(own, TB_INPUT_DEVICE_GAMEPAD(0)), ==,
                        TB_INPUT_NO_PLAYER);
    tb_game_loop_inject_gamepad(made.loop, 4, &plugged, NULL);
    TB_TEST_EXPECT_UINT(tb_input_device_player(own, TB_INPUT_DEVICE_GAMEPAD(4)), ==, 0);
    tb_game_loop_inject_gamepad(made.loop, 2, &plugged, NULL);
    TB_TEST_EXPECT_UINT(tb_input_device_player(own, TB_INPUT_DEVICE_GAMEPAD(2)), ==, 2);
    /* With every player holding one, another pad is nobody's. */
    tb_game_loop_inject_gamepad(made.loop, 5, &plugged, NULL);
    TB_TEST_EXPECT_UINT(tb_input_device_player(own, TB_INPUT_DEVICE_GAMEPAD(5)), ==,
                        TB_INPUT_NO_PLAYER);
    /* A game reassigns a pad, and the loop leaves it so as states come. */
    tb_input_assign_device(own, TB_INPUT_DEVICE_GAMEPAD(5), 1);
    tb_game_loop_inject_gamepad(made.loop, 5, &plugged, NULL);
    step(&made, 2);
    TB_TEST_EXPECT_UINT(tb_input_device_player(own, TB_INPUT_DEVICE_GAMEPAD(5)), ==, 1);
    release_loop(&made);
    tb_input_destroy(own);
}

TB_TEST(game_loop_input, a_pad_unplugged_releases_what_it_held)
{
    game state = {.frame_cost = 10 * MILLISECOND};
    fixture made = make_loop(&state, NULL);
    tb_input *const input = tb_game_loop_input(made.loop);
    const tb_input_player *const player = tb_input_player_at(input, 0);

    const tb_gamepad_state held = pad_state(1u << TB_GAMEPAD_BUTTON_DPAD_UP);
    tb_game_loop_inject_gamepad(made.loop, 1, &held, NULL);
    step(&made, 3);
    TB_TEST_EXPECT_FLOAT_NEAR(tb_input_key_value(player, TB_INPUT_KEY_GAMEPAD_DPAD_UP).x, 1.0, 0.0);
    const tb_gamepad_state gone = {0};
    tb_game_loop_inject_gamepad(made.loop, 1, &gone, NULL);
    step(&made, 3);
    TB_TEST_EXPECT_FLOAT_NEAR(tb_input_key_value(player, TB_INPUT_KEY_GAMEPAD_DPAD_UP).x, 0.0, 0.0);
    tb_gamepad_info info = TB_ZERO;
    tb_game_loop_gamepad_info(made.loop, 1, &info);
    TB_TEST_EXPECT(info.name[0] == '\0');
    release_loop(&made);
}

/* ---------------------------------------------------------------------------
 * Pads that come and go: what the game is told, and what the loop does
 * unasked.
 * ------------------------------------------------------------------------- */

static tb_gamepad_info pad_info(const char *name, uint16_t product, uint64_t id)
{
    tb_gamepad_info info = {.vendor = 0x045e, .product = product, .id = id};

    TB_TEST_REQUIRE_UINT(tb_str_length(name), <, sizeof(info.name));
    for (size_t index = 0; name[index] != '\0'; index++)
    {
        info.name[index] = name[index];
    }
    return info;
}

static const tb_game_gamepad_event *last_pad_event(const game *state)
{
    TB_TEST_REQUIRE_UINT(state->pad_event_count, >, 0);
    return &state->pad_events[state->pad_event_count - 1u];
}

/* The game hears of every pad that comes and goes, fake or real, once the
 * loop has given it to a player or taken it away: which pad, in which slot,
 * and whose. A pad that went is said as what it was, which its slot no
 * longer says. */
TB_TEST(game_loop_input, the_game_is_told_of_pads_that_come_and_go)
{
    game state = {.frame_cost = 10 * MILLISECOND};
    fixture made = make_loop(&state, NULL);
    tb_input *const input = tb_game_loop_input(made.loop);
    const tb_gamepad_info info = pad_info("Pad A", 0x0b12, 7);
    const tb_gamepad_state plugged = pad_state(0);
    const tb_gamepad_state unplugged = {0};
    const tb_game_gamepad_event *event = NULL;

    tb_game_loop_inject_gamepad(made.loop, 2, &plugged, &info);
    TB_TEST_REQUIRE_UINT(state.pad_event_count, ==, 1);
    event = last_pad_event(&state);
    TB_TEST_EXPECT_INT(event->type, ==, TB_GAMEPAD_EVENT_CONNECTED);
    TB_TEST_EXPECT_UINT(event->slot, ==, 2);
    TB_TEST_EXPECT_UINT(event->player, ==, 0);
    TB_TEST_EXPECT_STRING(event->info.name, ==, "Pad A");
    TB_TEST_EXPECT_UINT(event->info.id, ==, 7);
    TB_TEST_EXPECT(!event->returned);
    TB_TEST_EXPECT(!event->in_use);
    /* The game was told after the pad was the player's. */
    TB_TEST_EXPECT_UINT(state.pad_owner_when_told, ==, 0);

    /* A state of a pad that stays is no event. */
    tb_game_loop_inject_gamepad(made.loop, 2, &plugged, &info);
    step(&made, 2);
    TB_TEST_EXPECT_UINT(state.pad_event_count, ==, 1);

    tb_game_loop_inject_gamepad(made.loop, 2, &unplugged, NULL);
    TB_TEST_REQUIRE_UINT(state.pad_event_count, ==, 2);
    event = last_pad_event(&state);
    TB_TEST_EXPECT_INT(event->type, ==, TB_GAMEPAD_EVENT_DISCONNECTED);
    TB_TEST_EXPECT_UINT(event->slot, ==, 2);
    TB_TEST_EXPECT_UINT(event->player, ==, 0);
    TB_TEST_EXPECT_STRING(event->info.name, ==, "Pad A");
    /* Nothing was pressed on it: the player was not playing with it. */
    TB_TEST_EXPECT(!event->in_use);
    TB_TEST_EXPECT(!tb_game_loop_paused(made.loop));
    TB_TEST_EXPECT_UINT(state.pad_owner_when_told, ==, TB_INPUT_NO_PLAYER);
    TB_TEST_EXPECT_UINT(tb_input_device_player(input, TB_INPUT_DEVICE_GAMEPAD(2)), ==,
                        TB_INPUT_NO_PLAYER);
    release_loop(&made);
}

/* A player whose pad went, and who has had none since, is given the next
 * pad that comes before a player who never had one, whatever their
 * numbers; and of two who wait, the one whose pad it is, else the one who
 * has waited longest. */
TB_TEST(game_loop_input, a_pad_that_comes_back_goes_back_to_its_player)
{
    tb_input *const own = tb_input_create(TB_TEMPORARY(tb_input_options, .player_count = 4));
    game state = {.frame_cost = 10 * MILLISECOND};
    fixture made = make_loop_with(&state, NULL, TB_TEMPORARY(tb_game_loop_options, .input = own));
    const tb_gamepad_info first = pad_info("First", 0x0001, 1);
    const tb_gamepad_info second = pad_info("Second", 0x0002, 2);
    const tb_gamepad_info third = pad_info("Third", 0x0003, 3);
    tb_gamepad_info back = second;
    const tb_gamepad_info stranger = pad_info("Stranger", 0x0009, 9);
    const tb_gamepad_state plugged = pad_state(0);
    const tb_gamepad_state unplugged = {0};

    tb_game_loop_inject_gamepad(made.loop, 0, &plugged, &first);
    tb_game_loop_inject_gamepad(made.loop, 1, &plugged, &second);
    tb_game_loop_inject_gamepad(made.loop, 2, &plugged, &third);
    TB_TEST_EXPECT_UINT(tb_input_device_player(own, TB_INPUT_DEVICE_GAMEPAD(2)), ==, 2);

    /* Players 2, then 1, lose their pads. The second pad comes back, into
     * another slot and as another connection: it is player 1's, though
     * player 2 has waited longer and player 3 never had one. */
    tb_game_loop_inject_gamepad(made.loop, 2, &unplugged, NULL);
    tb_game_loop_inject_gamepad(made.loop, 1, &unplugged, NULL);
    back.id = 12;
    tb_game_loop_inject_gamepad(made.loop, 6, &plugged, &back);
    TB_TEST_EXPECT_UINT(tb_input_device_player(own, TB_INPUT_DEVICE_GAMEPAD(6)), ==, 1);
    TB_TEST_EXPECT(last_pad_event(&state)->returned);
    TB_TEST_EXPECT_UINT(last_pad_event(&state)->player, ==, 1);

    /* A pad nobody had is player 2's, who waits, before player 3's. */
    tb_game_loop_inject_gamepad(made.loop, 7, &plugged, &stranger);
    TB_TEST_EXPECT_UINT(tb_input_device_player(own, TB_INPUT_DEVICE_GAMEPAD(7)), ==, 2);
    TB_TEST_EXPECT(last_pad_event(&state)->returned);

    /* Nobody waits now: the next is the first player's without one. */
    tb_game_loop_inject_gamepad(made.loop, 3, &plugged, &stranger);
    TB_TEST_EXPECT_UINT(tb_input_device_player(own, TB_INPUT_DEVICE_GAMEPAD(3)), ==, 3);
    TB_TEST_EXPECT(!last_pad_event(&state)->returned);

    /* Of two who wait for pads that are not this one, the longest. */
    tb_game_loop_inject_gamepad(made.loop, 0, &unplugged, NULL);
    tb_game_loop_inject_gamepad(made.loop, 3, &unplugged, NULL);
    tb_game_loop_inject_gamepad(made.loop, 4, &plugged, &third);
    TB_TEST_EXPECT_UINT(tb_input_device_player(own, TB_INPUT_DEVICE_GAMEPAD(4)), ==, 0);

    /* A player with two pads who loses one waits for none: the game gives
     * player 2 a second, which goes, and the next pad is player 3's, who
     * waits still, and not player 2's. */
    tb_input_assign_device(own, TB_INPUT_DEVICE_GAMEPAD(6), 2);
    tb_game_loop_inject_gamepad(made.loop, 6, &unplugged, NULL);
    TB_TEST_EXPECT_UINT(last_pad_event(&state)->player, ==, 2);
    tb_game_loop_inject_gamepad(made.loop, 5, &plugged, &third);
    TB_TEST_EXPECT_UINT(tb_input_device_player(own, TB_INPUT_DEVICE_GAMEPAD(5)), ==, 3);
    TB_TEST_EXPECT(last_pad_event(&state)->returned);
    release_loop(&made);
    tb_input_destroy(own);
}

/* The pad in a player's hands going pauses the game, as consoles require:
 * no tick runs until the player presses a button of a pad of theirs. The
 * pad coming back is not enough, since it may not be in their hands yet. */
TB_TEST(game_loop_input, the_game_waits_for_a_player_whose_pad_went)
{
    game state = {.frame_cost = 10 * MILLISECOND};
    fixture made = make_loop(&state, "engine.tick_rate = 100\n");
    const tb_gamepad_state south = pad_state(1u << TB_GAMEPAD_BUTTON_SOUTH);
    const tb_gamepad_state idle = pad_state(0);
    const tb_gamepad_state unplugged = {0};
    uint64_t ticks = 0;

    tb_game_loop_inject_gamepad(made.loop, 0, &south, NULL);
    tb_game_loop_inject_gamepad(made.loop, 0, &idle, NULL);
    step(&made, 3);
    TB_TEST_EXPECT_UINT(state.ticks, >, 0);
    TB_TEST_EXPECT(!tb_game_loop_awaiting_player(made.loop, 0));

    tb_game_loop_inject_gamepad(made.loop, 0, &unplugged, NULL);
    TB_TEST_EXPECT(last_pad_event(&state)->in_use);
    TB_TEST_EXPECT(tb_game_loop_awaiting_player(made.loop, 0));
    TB_TEST_EXPECT(tb_game_loop_paused(made.loop));
    ticks = state.ticks;
    step(&made, 3);
    TB_TEST_EXPECT_UINT(state.ticks, ==, ticks);

    /* It comes back, in another slot: the game still waits. */
    tb_game_loop_inject_gamepad(made.loop, 4, &idle, NULL);
    step(&made, 2);
    TB_TEST_EXPECT(tb_game_loop_awaiting_player(made.loop, 0));
    TB_TEST_EXPECT_UINT(state.ticks, ==, ticks);

    tb_game_loop_inject_gamepad(made.loop, 4, &south, NULL);
    TB_TEST_EXPECT(!tb_game_loop_awaiting_player(made.loop, 0));
    TB_TEST_EXPECT(!tb_game_loop_paused(made.loop));
    step(&made, 2);
    TB_TEST_EXPECT_UINT(state.ticks, >, ticks);
    /* No other player is ever awaited, nor one the input does not have. */
    TB_TEST_EXPECT(!tb_game_loop_awaiting_player(made.loop, 1));
    TB_TEST_EXPECT(!tb_game_loop_awaiting_player(made.loop, TB_INPUT_NO_PLAYER));
    release_loop(&made);
}

/* A player who takes up the keyboard is back too, when it is theirs; and a
 * pad that goes while the player plays with the keyboard pauses nothing. */
TB_TEST(game_loop_input, a_key_brings_back_the_player_the_keyboard_is)
{
    game state = {.frame_cost = 10 * MILLISECOND};
    fixture made = make_loop(&state, "engine.tick_rate = 100\n");
    const tb_gamepad_state south = pad_state(1u << TB_GAMEPAD_BUTTON_SOUTH);
    const tb_gamepad_state unplugged = {0};

    tb_game_loop_inject_gamepad(made.loop, 0, &south, NULL);
    tb_game_loop_inject_gamepad(made.loop, 0, &unplugged, NULL);
    TB_TEST_EXPECT(tb_game_loop_paused(made.loop));
    key(&made, TB_KEY_SPACE, true);
    TB_TEST_EXPECT(!tb_game_loop_paused(made.loop));
    key(&made, TB_KEY_SPACE, false);

    /* The keyboard was used last: the pad going is not the player's loss. */
    tb_game_loop_inject_gamepad(made.loop, 0, &south, NULL);
    key(&made, TB_KEY_SPACE, true);
    tb_game_loop_inject_gamepad(made.loop, 0, &unplugged, NULL);
    TB_TEST_EXPECT(!last_pad_event(&state)->in_use);
    TB_TEST_EXPECT(!tb_game_loop_paused(made.loop));
    release_loop(&made);
}

/* The wait is the loop's default, and the game's to change: off by its
 * setting, at any time; let go for a player who left, so that the others
 * play on; and asked for, for a reason of the game's own. */
TB_TEST(game_loop_input, a_game_decides_whether_to_wait_for_a_player)
{
    game state = {.frame_cost = 10 * MILLISECOND};
    fixture made = make_loop(&state, "gameplay.pause_when_gamepad_disconnects = false\n");
    const tb_gamepad_state south = pad_state(1u << TB_GAMEPAD_BUTTON_SOUTH);
    const tb_gamepad_state unplugged = {0};

    tb_game_loop_inject_gamepad(made.loop, 0, &south, NULL);
    tb_game_loop_inject_gamepad(made.loop, 0, &unplugged, NULL);
    /* The game is told the pad was in use, and decides for itself. */
    TB_TEST_EXPECT(last_pad_event(&state)->in_use);
    TB_TEST_EXPECT(!tb_game_loop_awaiting_player(made.loop, 0));
    TB_TEST_EXPECT(!tb_game_loop_paused(made.loop));

    /* Turned on while the player is away, the wait begins. */
    (void)tb_setting_set_boolean(made.engine->gameplay.pause_when_gamepad_disconnects, true);
    TB_TEST_EXPECT(tb_game_loop_awaiting_player(made.loop, 0));
    tb_game_loop_set_awaiting_player(made.loop, 0, false);
    TB_TEST_EXPECT(!tb_game_loop_paused(made.loop));
    tb_game_loop_set_awaiting_player(made.loop, 0, true);
    TB_TEST_EXPECT(tb_game_loop_paused(made.loop));
    tb_game_loop_set_awaiting_player(made.loop, 0, false);
    release_loop(&made);
}

/* ---------------------------------------------------------------------------
 * The confirm button, and prompts.
 * ------------------------------------------------------------------------- */

/* Ticks in which an action triggered, over some frames after a pad's
 * button is pressed and let go. */
static size_t press_pad(fixture *made, tb_gamepad_button button, tb_input_action action)
{
    tb_input *const input = tb_game_loop_input(made->loop);
    const tb_gamepad_state down = pad_state(1u << button);
    const tb_gamepad_state up = pad_state(0);
    size_t triggered = 0;

    tb_game_loop_inject_gamepad(made->loop, 0, &down, NULL);
    for (size_t frame = 0; frame < 4; frame++)
    {
        step(made, 1);
        triggered += tb_input_action_triggered(tb_input_player_at(input, 0), action) ? 1u : 0u;
    }
    tb_game_loop_inject_gamepad(made->loop, 0, &up, NULL);
    step(made, 2);
    return triggered;
}

TB_TEST(game_loop_input, the_confirm_button_setting_swaps_accept_and_back_live)
{
    game state = {.frame_cost = 20 * MILLISECOND};
    fixture made = make_loop(&state, "engine.tick_rate = 50\n");
    tb_input *const input = tb_game_loop_input(made.loop);
    const tb_input_action accept = tb_input_find_action(input, "ui_accept");
    const tb_input_action back = tb_input_find_action(input, "ui_back");

    step(&made, 1);
    TB_TEST_EXPECT_UINT(press_pad(&made, TB_GAMEPAD_BUTTON_SOUTH, accept), ==, 1);
    TB_TEST_EXPECT_UINT(press_pad(&made, TB_GAMEPAD_BUTTON_EAST, back), ==, 1);
    /* Nintendo's way, set in an options menu: east accepts. */
    TB_TEST_REQUIRE_INT(tb_setting_set_choice(made.engine->controls.gamepad_confirm_button, 1), ==,
                        TB_SETTING_OK);
    step(&made, 1);
    TB_TEST_EXPECT_UINT(press_pad(&made, TB_GAMEPAD_BUTTON_EAST, accept), ==, 1);
    TB_TEST_EXPECT_UINT(press_pad(&made, TB_GAMEPAD_BUTTON_SOUTH, back), ==, 1);
    TB_TEST_EXPECT_UINT(press_pad(&made, TB_GAMEPAD_BUTTON_SOUTH, accept), ==, 0);
    /* The keyboard is as it was. */
    tb_input_key first = TB_INPUT_KEY_NONE;
    tb_input_key second = TB_INPUT_KEY_NONE;
    tb_input_context_swapped_keys(input, tb_input_find_context(input, TB_INPUT_UI_CONTEXT), &first,
                                  &second);
    TB_TEST_EXPECT_INT(first, ==, TB_INPUT_KEY_GAMEPAD_FACE_SOUTH);
    TB_TEST_EXPECT_INT(second, ==, TB_INPUT_KEY_GAMEPAD_FACE_EAST);
    /* And back. */
    TB_TEST_REQUIRE_INT(tb_setting_set_choice(made.engine->controls.gamepad_confirm_button, 0), ==,
                        TB_SETTING_OK);
    step(&made, 1);
    TB_TEST_EXPECT_UINT(press_pad(&made, TB_GAMEPAD_BUTTON_SOUTH, accept), ==, 1);
    release_loop(&made);
}

TB_TEST(game_loop_input, prompts_follow_the_device_a_player_used_last)
{
    game state = {.frame_cost = 20 * MILLISECOND};
    fixture made = make_loop(&state, NULL);
    tb_input *const input = tb_game_loop_input(made.loop);
    const tb_input_context ui = tb_input_find_context(input, TB_INPUT_UI_CONTEXT);
    const tb_input_action accept = tb_input_find_action(input, "ui_accept");
    tb_input_window_prompt prompt = TB_ZERO;

    /* Before anything is pressed, the keyboard's. */
    TB_TEST_EXPECT(tb_game_loop_action_prompt(made.loop, 0, ui, accept, &prompt));
    TB_TEST_EXPECT_STRING(prompt.glyph, ==, "keyboard/enter");
    /* A DualSense used: its Cross. */
    tb_gamepad_info info = {.family = TB_GAMEPAD_FAMILY_PLAYSTATION};
    const tb_gamepad_state down = pad_state(1u << TB_GAMEPAD_BUTTON_SOUTH);
    tb_game_loop_inject_gamepad(made.loop, 2, &down, &info);
    step(&made, 2);
    TB_TEST_EXPECT(tb_game_loop_action_prompt(made.loop, 0, ui, accept, &prompt));
    TB_TEST_EXPECT_STRING(prompt.label, ==, "Cross");
    TB_TEST_EXPECT_STRING(prompt.glyph, ==, "playstation/cross");
    /* The keyboard used again: Enter. */
    key(&made, TB_KEY_A, true);
    step(&made, 2);
    TB_TEST_EXPECT(tb_game_loop_action_prompt(made.loop, 0, ui, accept, &prompt));
    TB_TEST_EXPECT_STRING(prompt.glyph, ==, "keyboard/enter");
    release_loop(&made);
}
