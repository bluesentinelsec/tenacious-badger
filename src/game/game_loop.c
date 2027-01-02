/* The game loop: events, settings, fixed ticks, a frame, and pacing, in
 * that order, once a frame.
 *
 * Simulated time owed to the simulation is the accumulator: each frame adds
 * the real time that passed, scaled and clamped, and each tick takes one
 * tick's length from it. What is left over is how far the frame stands
 * between two ticks. It counts nanoseconds times the tick rate, in which a
 * tick is exactly a billion: a tick of a sixtieth of a second is no whole
 * number of nanoseconds, and rounding it would gain or lose a tick now and
 * then.
 *
 * While the system holds the thread in a loop of its own, as Windows does
 * while the player drags the window, reading events does not return until
 * the drag ends. The window system calls the loop's refresh from inside it,
 * and the refresh runs the frames the drag would otherwise stop: the events
 * queued, settings, ticks, the frame, and pacing, as a step does.
 *
 * The input is ticked once before each of the game's ticks, and on a clock
 * of its own, unscaled, while the game is paused, so that its menus go on.
 * Gamepads are read once a frame, after the window's events. */
#include "badger/game_loop.h"

#include "badger/assert.h"
#include "badger/fmt.h"
#include "badger/memory.h"
#include "badger/platform.h"
#include "badger/str.h"

#define TB_NANOSECONDS_PER_SECOND 1000000000.0

/* A tick, in the accumulator's units of nanoseconds times the tick rate. */
#define TB_GAME_LOOP_TICK UINT64_C(1000000000)

/* What is left of a wait to the platform, in nanoseconds: a window system may wake a little late.
 */
#define TB_GAME_LOOP_EXACT_WAIT UINT64_C(2000000)

/* Where the system has no dialog, asking to quit a second time within this
 * long confirms it. */
#define TB_GAME_LOOP_CONFIRM_NANOSECONDS UINT64_C(3000000000)

#define TB_GAME_LOOP_QUIT_TITLE "Quit?"
#define TB_GAME_LOOP_QUIT_MESSAGE "Unsaved progress may be lost."

/* A gamepad's slot as the loop knows it: real, as the gamepads read it,
 * or fake, as tb_game_loop_inject_gamepad() gave it. */
typedef struct tb_game_pad
{
    bool connected;
    bool injected; /* Fake: the slot's real pad, if any, is passed over. */
    tb_gamepad_state state;
    tb_gamepad_info info;
} tb_game_pad;

/* What the loop keeps of a player and their pads. */
typedef struct tb_game_seat
{
    /* The player's pad went, and no pad has come to them since: the next
     * that comes is theirs before a player's who never had one. */
    bool lost;
    uint64_t lost_order; /* When, among the players who lost one. */
    tb_gamepad_info pad; /* The pad that went, to know it again. */
    /* The game is paused for the player, whose pad went while they played
     * with it, until they press something. */
    bool awaited;
} tb_game_seat;

struct tb_game_loop
{
    tb_window_system *system;
    tb_window *window;
    const tb_engine_settings *settings;
    tb_game_loop_callbacks callbacks;
    tb_game_clock clock;
    const char *quit_title;
    const char *quit_message;
    tb_window_options window_options; /* As the settings last described the window. */
    tb_window_backend backend;        /* The window system's; automatic without one. */
    bool fullscreen_shortcut;         /* Alt+Enter switches to fullscreen and back. */
    /* The window's size when the shortcut last took it out of windowed
     * mode, which it returns to while the size settings stay at the
     * versions kept. */
    bool windowed_remembered;
    uint32_t windowed_width;
    uint32_t windowed_height;
    uint64_t width_version;
    uint64_t height_version;
    tb_game_time time;
    bool started;
    uint64_t last_frame;  /* When the last frame began. */
    uint64_t accumulator; /* Simulated time not yet ticked, in nanoseconds times the tick rate. */
    uint64_t deadline;    /* When the next frame may begin, when frames are limited. */
    uint64_t quit_asked;  /* When quitting was last asked without a dialog; 0 for never. */
    bool paused_by_game;
    bool quitting;
    /* Running a frame's settings, ticks, and callbacks, or a refresh: a
     * refresh that comes then runs no frame of its own. */
    bool busy;
    tb_input *input; /* NULL without one. */
    bool owns_input;
    tb_gamepad_system *gamepads; /* NULL without them. */
    bool owns_gamepads;
    tb_game_pad pads[TB_GAMEPAD_SLOT_COUNT];
    tb_game_seat seats[TB_INPUT_MAX_PLAYERS]; /* By player. */
    uint64_t losses;                          /* Pads lost so far, to order the seats' by. */
    /* Input time owed while paused, in the accumulator's units. */
    uint64_t input_accumulator;
    const tb_input_recording *replay; /* NULL when not replaying. */
    size_t replay_next;
    uint32_t tick_rate;       /* The game's own; 0 for the setting's. */
    double max_frame_seconds; /* The game's own; 0 for the setting's. */
    bool pacing;              /* The loop waits out the frame limit. */
    bool prompt;              /* And takes events while it does. */
    bool controls_applied;    /* The settings below have been applied once. */
    uint64_t vibration_version;
    uint64_t confirm_version;
};

static uint64_t tb_game_platform_now(void *context)
{
    (void)context;
    return tb_platform_clock_nanoseconds();
}

static void tb_game_platform_wait_until(void *context, uint64_t nanoseconds)
{
    (void)context;
    tb_platform_wait_until(nanoseconds);
}

static uint64_t tb_game_now(const tb_game_loop *loop)
{
    return loop->clock.now(loop->clock.context);
}

static void tb_game_loop_refresh(void *context);

/* The input the loop makes: one player, the engine's ui actions on its
 * stack, and the controls settings followed. */
static tb_input *tb_game_loop_make_input(const tb_engine_settings *settings)
{
    tb_input *const input = tb_input_create(NULL);
    tb_input_file_error error = TB_ZERO;

    const tb_input_file_result loaded = tb_input_load_ui(input, &error);
    TB_ASSERT_MSG(loaded == TB_INPUT_FILE_OK, "the engine's ui definitions load");
    (void)loaded;
    const tb_input_context ui = tb_input_find_context(input, TB_INPUT_UI_CONTEXT);
    for (size_t index = 0; index < tb_input_player_count(input); index++)
    {
        tb_input_add_context(tb_input_player_at(input, index), ui, TB_GAME_LOOP_UI_PRIORITY);
    }
    tb_input_follow_settings(input, settings);
    return input;
}

/* The platform's gamepads, for a loop with a window. Where there are none,
 * the game plays on without them, and says why once. */
static tb_gamepad_system *tb_game_loop_open_gamepads(void)
{
    tb_gamepad_system *gamepads = NULL;
    tb_gamepad_error error = TB_GAMEPAD_ERROR_INIT;

    if (tb_gamepad_system_open(&gamepads, &error) != TB_GAMEPAD_OK)
    {
        (void)tb_fmt_print_error("game loop: no gamepads: %s\n", error.message);
        return NULL;
    }
    return gamepads;
}

static void tb_game_loop_attach_input(tb_game_loop *loop, const tb_game_loop_options *options)
{
    if (!options->disable_input)
    {
        loop->input = options->input;
        if (loop->input == NULL)
        {
            loop->input = tb_game_loop_make_input(loop->settings);
            loop->owns_input = true;
        }
    }
    if (options->disable_gamepads)
    {
        return;
    }
    loop->gamepads = options->gamepads;
    if (loop->gamepads == NULL && loop->window != NULL)
    {
        loop->gamepads = tb_game_loop_open_gamepads();
        loop->owns_gamepads = loop->gamepads != NULL;
    }
}

tb_game_loop *tb_game_loop_create(const tb_game_loop_options *options)
{
    tb_game_loop *loop = NULL;

    TB_ASSERT(options != NULL);
    TB_ASSERT_MSG(options->settings != NULL, "a game loop has the engine's settings");
    TB_ASSERT_MSG((options->system == NULL) == (options->window == NULL),
                  "a game loop has both a window system and a window, or neither");
    loop = (tb_game_loop *)tb_calloc(1, sizeof(tb_game_loop));
    loop->system = options->system;
    loop->window = options->window;
    loop->settings = options->settings;
    loop->callbacks = options->callbacks;
    loop->quit_title = options->quit_title != NULL ? options->quit_title : TB_GAME_LOOP_QUIT_TITLE;
    loop->quit_message =
        options->quit_message != NULL ? options->quit_message : TB_GAME_LOOP_QUIT_MESSAGE;
    if (options->clock != NULL)
    {
        TB_ASSERT(options->clock->now != NULL && options->clock->wait_until != NULL);
        loop->clock = *options->clock;
    }
    else
    {
        loop->clock = TB_LITERAL(tb_game_clock){.now = tb_game_platform_now,
                                                .wait_until = tb_game_platform_wait_until};
    }
    tb_engine_settings_window_options(loop->settings, NULL, &loop->window_options);
    loop->backend =
        loop->system != NULL ? tb_window_system_backend(loop->system) : TB_WINDOW_BACKEND_AUTOMATIC;
    loop->fullscreen_shortcut = !options->disable_fullscreen_shortcut;
    TB_ASSERT_MSG(options->max_frame_seconds >= 0.0, "a frame's longest time is not negative");
    loop->tick_rate = options->tick_rate;
    loop->max_frame_seconds = options->max_frame_seconds;
    loop->pacing = !options->disable_pacing;
    /* The window system waits in real time, which a clock of the caller's need not keep. */
    loop->prompt = options->prompt_events && options->clock == NULL && options->system != NULL;
    loop->time.focused = true;
    loop->time.visible = true;
    if (loop->window != NULL)
    {
        tb_window_state state = TB_ZERO;
        tb_window_state_of(loop->window, &state);
        loop->time.focused = state.focused;
        loop->time.visible = !state.minimized;
        tb_window_system_set_refresh(loop->system, tb_game_loop_refresh, loop);
    }
    tb_game_loop_attach_input(loop, options);
    return loop;
}

void tb_game_loop_destroy(tb_game_loop *loop)
{
    if (loop == NULL)
    {
        return;
    }
    if (loop->system != NULL)
    {
        tb_window_system_set_refresh(loop->system, NULL, NULL);
    }
    if (loop->owns_gamepads)
    {
        tb_gamepad_system_close(loop->gamepads);
    }
    if (loop->owns_input)
    {
        tb_input_destroy(loop->input);
    }
    tb_free(loop);
}

tb_input *tb_game_loop_input(tb_game_loop *loop)
{
    TB_ASSERT(loop != NULL);
    return loop->input;
}

tb_gamepad_system *tb_game_loop_gamepads(tb_game_loop *loop)
{
    TB_ASSERT(loop != NULL);
    return loop->gamepads;
}

/* ---------------------------------------------------------------------------
 * Gamepads.
 * ------------------------------------------------------------------------- */

/* Which players have a pad, other than the pad of a slot. */
static void tb_game_loop_players_with_pads(const tb_game_loop *loop, size_t but_slot, bool *has_pad)
{
    const size_t count = tb_input_player_count(loop->input);

    for (size_t player = 0; player < TB_INPUT_MAX_PLAYERS; player++)
    {
        has_pad[player] = false;
    }
    for (size_t slot = 0; slot < TB_GAMEPAD_SLOT_COUNT; slot++)
    {
        const size_t owner = tb_input_device_player(loop->input, TB_INPUT_DEVICE_GAMEPAD(slot));
        if (slot != but_slot && loop->pads[slot].connected && owner < count)
        {
            has_pad[owner] = true;
        }
    }
}

/* Whether a pad is the one a player lost: the same device, by what the
 * system says of it. Two pads of one make cannot be told apart where the
 * system gives no more than a kind, as XInput does. */
static bool tb_game_loop_same_pad(const tb_gamepad_info *lost, const tb_gamepad_info *come)
{
    return lost->vendor == come->vendor && lost->product == come->product &&
           tb_str_equal(lost->guid, come->guid) && tb_str_equal(lost->name, come->name);
}

/* The player who lost a pad and is to have this one: of those who have had
 * none since, the one whose pad it is, else the one who has waited longest.
 * TB_INPUT_NO_PLAYER when nobody waits. */
static size_t tb_game_loop_player_who_lost(const tb_game_loop *loop, const bool *has_pad,
                                           const tb_gamepad_info *info)
{
    const size_t count = tb_input_player_count(loop->input);
    size_t chosen = TB_INPUT_NO_PLAYER;
    bool chosen_same = false;

    for (size_t player = 0; player < count && player < TB_INPUT_MAX_PLAYERS; player++)
    {
        const tb_game_seat *const seat = &loop->seats[player];
        const bool same = tb_game_loop_same_pad(&seat->pad, info);
        bool better = false;
        if (!seat->lost || has_pad[player])
        {
            continue;
        }
        if (chosen == TB_INPUT_NO_PLAYER)
        {
            better = true;
        }
        else if (same != chosen_same)
        {
            better = same;
        }
        else
        {
            better = seat->lost_order < loop->seats[chosen].lost_order;
        }
        if (better)
        {
            chosen = player;
            chosen_same = same;
        }
    }
    return chosen;
}

/* The player a pad plugged in goes to: a player who lost one, before any
 * other; with one player, that player; else the first player that has no
 * pad. `*returned` says whether it went back to a player who had lost
 * one. */
static size_t tb_game_loop_player_for_pad(const tb_game_loop *loop, size_t slot,
                                          const tb_gamepad_info *info, bool *returned)
{
    const size_t count = tb_input_player_count(loop->input);
    bool has_pad[TB_INPUT_MAX_PLAYERS] = {0};
    size_t player = TB_INPUT_NO_PLAYER;

    tb_game_loop_players_with_pads(loop, slot, has_pad);
    player = tb_game_loop_player_who_lost(loop, has_pad, info);
    *returned = player != TB_INPUT_NO_PLAYER;
    if (*returned)
    {
        return player;
    }
    if (count == 1)
    {
        return 0;
    }
    for (player = 0; player < count; player++)
    {
        if (!has_pad[player])
        {
            return player;
        }
    }
    return TB_INPUT_NO_PLAYER;
}

/* Tell the game of a pad that came or went. */
static void tb_game_loop_tell(tb_game_loop *loop, const tb_game_gamepad_event *event)
{
    if (loop->callbacks.gamepad != NULL)
    {
        loop->callbacks.gamepad(loop->callbacks.context, event);
    }
}

/* Give the input a slot's state, unless a recording is replaying. */
static void tb_game_loop_feed_pad(tb_game_loop *loop, size_t slot)
{
    if (loop->input != NULL && loop->replay == NULL)
    {
        tb_input_feed_gamepad(loop->input, TB_INPUT_DEVICE_GAMEPAD(slot), &loop->pads[slot].state);
    }
}

/* A pad that comes is given to a player, and the game is told. */
static void tb_game_loop_plug(tb_game_loop *loop, size_t slot, const tb_gamepad_info *info)
{
    tb_game_pad *const pad = &loop->pads[slot];
    tb_game_gamepad_event event = {
        .type = TB_GAMEPAD_EVENT_CONNECTED, .slot = slot, .player = TB_INPUT_NO_PLAYER};

    pad->connected = true;
    pad->info = info != NULL ? *info : TB_LITERAL(tb_gamepad_info) TB_ZERO;
    event.info = pad->info;
    if (loop->input != NULL)
    {
        event.player = tb_game_loop_player_for_pad(loop, slot, &pad->info, &event.returned);
        tb_input_assign_device(loop->input, TB_INPUT_DEVICE_GAMEPAD(slot), event.player);
    }
    if (event.player < TB_INPUT_MAX_PLAYERS)
    {
        loop->seats[event.player].lost = false;
    }
    tb_game_loop_tell(loop, &event);
}

/* What a pad that goes leaves its player: a seat to come back to if they
 * have no other pad, and, if they were playing with this one, a game that
 * waits for them. */
static void tb_game_loop_lose(tb_game_loop *loop, size_t slot, tb_game_gamepad_event *event)
{
    const tb_input_device device = TB_INPUT_DEVICE_GAMEPAD(slot);
    bool has_pad[TB_INPUT_MAX_PLAYERS] = {0};
    tb_game_seat *seat = NULL;

    event->player = tb_input_device_player(loop->input, device);
    if (event->player >= tb_input_player_count(loop->input) ||
        event->player >= TB_INPUT_MAX_PLAYERS)
    {
        event->player = TB_INPUT_NO_PLAYER;
        return;
    }
    seat = &loop->seats[event->player];
    event->in_use =
        tb_input_player_last_device(tb_input_player_at(loop->input, event->player)) == device;
    tb_game_loop_players_with_pads(loop, slot, has_pad);
    if (!has_pad[event->player])
    {
        loop->losses++;
        seat->lost = true;
        seat->lost_order = loop->losses;
        seat->pad = event->info;
    }
    if (event->in_use)
    {
        seat->awaited = true;
    }
}

/* A pad unplugged releases everything it held, for its player, and then
 * belongs to nobody until a pad comes into its slot again; and the game is
 * told. */
static void tb_game_loop_unplug(tb_game_loop *loop, size_t slot)
{
    tb_game_pad *const pad = &loop->pads[slot];
    tb_game_gamepad_event event = {.type = TB_GAMEPAD_EVENT_DISCONNECTED,
                                   .slot = slot,
                                   .info = pad->info,
                                   .player = TB_INPUT_NO_PLAYER};

    if (loop->input != NULL)
    {
        tb_game_loop_lose(loop, slot, &event);
    }
    pad->state = TB_LITERAL(tb_gamepad_state){0};
    tb_game_loop_feed_pad(loop, slot);
    *pad = TB_LITERAL(tb_game_pad){0};
    if (loop->input != NULL)
    {
        tb_input_assign_device(loop->input, TB_INPUT_DEVICE_GAMEPAD(slot), TB_INPUT_NO_PLAYER);
    }
    tb_game_loop_tell(loop, &event);
}

/* Whether the loop pauses for players whose pads went. A recording replays
 * what was played, whatever the pads on the desk do now. */
static bool tb_game_loop_awaits(const tb_game_loop *loop)
{
    return loop->input != NULL && loop->replay == NULL &&
           tb_setting_boolean(loop->settings->gameplay.pause_when_gamepad_disconnects);
}

bool tb_game_loop_awaiting_player(const tb_game_loop *loop, size_t player)
{
    TB_ASSERT(loop != NULL);
    return player < TB_INPUT_MAX_PLAYERS && loop->seats[player].awaited &&
           tb_game_loop_awaits(loop);
}

void tb_game_loop_set_awaiting_player(tb_game_loop *loop, size_t player, bool awaiting)
{
    TB_ASSERT(loop != NULL);
    TB_ASSERT_MSG(loop->input != NULL, "a loop with an input");
    TB_ASSERT_MSG(player < tb_input_player_count(loop->input), "a player of the loop's input");
    loop->seats[player].awaited = awaiting;
}

static bool tb_game_loop_awaiting_any(const tb_game_loop *loop)
{
    for (size_t player = 0; player < TB_INPUT_MAX_PLAYERS; player++)
    {
        if (tb_game_loop_awaiting_player(loop, player))
        {
            return true;
        }
    }
    return false;
}

/* A player the loop waits for is back when a pad of theirs has a button
 * down: the pad that came back, or another. A pad that only comes is not
 * enough, since it may not be in their hands yet. */
static void tb_game_loop_welcome_back(tb_game_loop *loop)
{
    if (loop->input == NULL)
    {
        return;
    }
    for (size_t slot = 0; slot < TB_GAMEPAD_SLOT_COUNT; slot++)
    {
        const size_t owner = tb_input_device_player(loop->input, TB_INPUT_DEVICE_GAMEPAD(slot));
        if (owner < TB_INPUT_MAX_PLAYERS && loop->pads[slot].connected &&
            loop->pads[slot].state.buttons != 0)
        {
            loop->seats[owner].awaited = false;
        }
    }
}

/* A key of the keyboard brings back the player the keyboard is, if the
 * loop waits for them. */
static void tb_game_loop_welcome_keyboard(tb_game_loop *loop)
{
    size_t owner = TB_INPUT_NO_PLAYER;

    if (loop->input == NULL)
    {
        return;
    }
    owner = tb_input_device_player(loop->input, TB_INPUT_DEVICE_KEYBOARD);
    if (owner < TB_INPUT_MAX_PLAYERS)
    {
        loop->seats[owner].awaited = false;
    }
}

void tb_game_loop_inject_gamepad(tb_game_loop *loop, size_t slot, const tb_gamepad_state *state,
                                 const tb_gamepad_info *info)
{
    TB_ASSERT(loop != NULL);
    TB_ASSERT(state != NULL);
    TB_ASSERT_MSG(slot < TB_GAMEPAD_SLOT_COUNT, "a gamepad's slot");
    tb_game_pad *const pad = &loop->pads[slot];
    if (!state->connected)
    {
        if (pad->connected)
        {
            tb_game_loop_unplug(loop, slot);
        }
        return;
    }
    if (!pad->connected || !pad->injected)
    {
        tb_game_loop_plug(loop, slot, info);
    }
    pad->injected = true;
    pad->state = *state;
    tb_game_loop_feed_pad(loop, slot);
    tb_game_loop_welcome_back(loop);
}

void tb_game_loop_gamepad_info(const tb_game_loop *loop, size_t slot, tb_gamepad_info *info)
{
    TB_ASSERT(loop != NULL);
    TB_ASSERT(info != NULL);
    TB_ASSERT_MSG(slot < TB_GAMEPAD_SLOT_COUNT, "a gamepad's slot");
    *info = loop->pads[slot].info;
}

/* Poll the gamepads: pads plugged in and unplugged, then every real pad's
 * state, to the input. */
static void tb_game_loop_read_gamepads(tb_game_loop *loop)
{
    tb_gamepad_event event = TB_ZERO;

    if (loop->gamepads == NULL)
    {
        return;
    }
    tb_gamepad_system_poll(loop->gamepads);
    while (tb_gamepad_system_next_event(loop->gamepads, &event))
    {
        if (loop->pads[event.slot].injected)
        {
            continue;
        }
        if (event.type == TB_GAMEPAD_EVENT_CONNECTED)
        {
            tb_game_loop_plug(loop, event.slot, &event.info);
        }
        else if (loop->pads[event.slot].connected)
        {
            tb_game_loop_unplug(loop, event.slot);
        }
    }
    for (size_t slot = 0; slot < TB_GAMEPAD_SLOT_COUNT; slot++)
    {
        tb_game_pad *const pad = &loop->pads[slot];
        if (pad->connected && !pad->injected)
        {
            tb_gamepad_get_state(loop->gamepads, slot, &pad->state);
            tb_game_loop_feed_pad(loop, slot);
        }
    }
    tb_game_loop_welcome_back(loop);
}

/* ---------------------------------------------------------------------------
 * Prompts.
 * ------------------------------------------------------------------------- */

/* The slot of a gamepad's device, or TB_GAMEPAD_SLOT_COUNT for another. */
static size_t tb_game_loop_slot_of(tb_input_device device)
{
    if (device < TB_INPUT_DEVICE_GAMEPAD(0) ||
        device >= TB_INPUT_DEVICE_GAMEPAD(TB_GAMEPAD_SLOT_COUNT))
    {
        return TB_GAMEPAD_SLOT_COUNT;
    }
    return (size_t)(device - TB_INPUT_DEVICE_GAMEPAD(0));
}

/* The device a player's prompts are for: the one used last; before any,
 * the keyboard when it is the player's, else the player's first pad. */
static tb_input_device tb_game_loop_prompt_device(const tb_game_loop *loop,
                                                  const tb_input_player *player)
{
    const size_t index = tb_input_player_index(player);
    const tb_input_device last = tb_input_player_last_device(player);

    if (last != TB_INPUT_DEVICE_NONE)
    {
        return last;
    }
    if (tb_input_device_player(loop->input, TB_INPUT_DEVICE_KEYBOARD) == index)
    {
        return TB_INPUT_DEVICE_KEYBOARD;
    }
    for (size_t slot = 0; slot < TB_GAMEPAD_SLOT_COUNT; slot++)
    {
        if (loop->pads[slot].connected &&
            tb_input_device_player(loop->input, TB_INPUT_DEVICE_GAMEPAD(slot)) == index)
        {
            return TB_INPUT_DEVICE_GAMEPAD(slot);
        }
    }
    return TB_INPUT_DEVICE_KEYBOARD;
}

bool tb_game_loop_action_prompt(const tb_game_loop *loop, size_t player, tb_input_context context,
                                tb_input_action action, tb_input_window_prompt *prompt)
{
    TB_ASSERT(loop != NULL);
    TB_ASSERT(prompt != NULL);
    *prompt = TB_LITERAL(tb_input_window_prompt){.glyph = ""};
    if (loop->input == NULL)
    {
        return false;
    }
    const tb_input_player *const who = tb_input_player_at(loop->input, player);
    const size_t slot = tb_game_loop_slot_of(tb_game_loop_prompt_device(loop, who));
    const bool gamepad = slot < TB_GAMEPAD_SLOT_COUNT;
    const tb_gamepad_family family =
        gamepad ? loop->pads[slot].info.family : TB_GAMEPAD_FAMILY_GENERIC;
    tb_input_key key = tb_input_find_binding(
        who, context, action, gamepad ? TB_INPUT_CLASS_GAMEPAD : TB_INPUT_CLASS_KEYBOARD_MOUSE);
    if (key == TB_INPUT_KEY_NONE)
    {
        key = tb_input_find_binding(who, context, action, 0);
    }
    tb_input_key_prompt_for_window(loop->system, key, family, prompt);
    return key != TB_INPUT_KEY_NONE;
}

/* ---------------------------------------------------------------------------
 * Replaying.
 * ------------------------------------------------------------------------- */

void tb_game_loop_replay(tb_game_loop *loop, const tb_input_recording *recording)
{
    TB_ASSERT(loop != NULL);
    TB_ASSERT_MSG(recording == NULL || loop->input != NULL, "a loop with an input replays");
    loop->replay = recording;
    loop->replay_next = 0;
    if (recording != NULL && tb_input_recording_tick_count(recording) == 0)
    {
        loop->replay = NULL;
    }
}

bool tb_game_loop_replaying(const tb_game_loop *loop)
{
    TB_ASSERT(loop != NULL);
    return loop->replay != NULL;
}

/* One tick of the input: the next recorded one while replaying, else what
 * was gathered since the last. */
static void tb_game_loop_tick_input(tb_game_loop *loop, double seconds)
{
    if (loop->input == NULL)
    {
        return;
    }
    if (loop->replay == NULL)
    {
        tb_input_tick(loop->input, seconds);
        return;
    }
    tb_input_replay_tick(loop->input, loop->replay, loop->replay_next);
    loop->replay_next++;
    if (loop->replay_next >= tb_input_recording_tick_count(loop->replay))
    {
        loop->replay = NULL;
    }
}

/* ---------------------------------------------------------------------------
 * Quitting.
 * ------------------------------------------------------------------------- */

void tb_game_loop_quit(tb_game_loop *loop)
{
    TB_ASSERT(loop != NULL);
    loop->quitting = true;
}

bool tb_game_loop_quitting(const tb_game_loop *loop)
{
    TB_ASSERT(loop != NULL);
    return loop->quitting;
}

/* Without a dialog, the player confirms by asking again soon. */
static bool tb_game_loop_asked_twice(tb_game_loop *loop)
{
    const uint64_t now = tb_game_now(loop);

    if (loop->quit_asked != 0 && now - loop->quit_asked <= TB_GAME_LOOP_CONFIRM_NANOSECONDS)
    {
        return true;
    }
    loop->quit_asked = now != 0 ? now : 1;
    (void)tb_fmt_print_error("%s %s Ask again within 3 seconds to quit.\n", loop->quit_title,
                             loop->quit_message);
    return false;
}

static void tb_game_loop_request_quit(tb_game_loop *loop, tb_game_quit_reason reason)
{
    bool confirmed = false;

    if (tb_setting_boolean(loop->settings->developer.quit_without_asking))
    {
        loop->quitting = true;
        return;
    }
    if (loop->callbacks.confirm_quit != NULL)
    {
        loop->quitting = loop->callbacks.confirm_quit(loop->callbacks.context, reason);
    }
    else if (loop->window != NULL &&
             tb_window_confirm(loop->window, loop->quit_title, loop->quit_message, &confirmed) ==
                 TB_WINDOW_OK)
    {
        loop->quitting = confirmed;
    }
    else
    {
        loop->quitting = tb_game_loop_asked_twice(loop);
    }
    /* The question took time the game should not count. */
    loop->last_frame = tb_game_now(loop);
}

/* ---------------------------------------------------------------------------
 * Fullscreen and back.
 * ------------------------------------------------------------------------- */

bool tb_game_loop_is_fullscreen_shortcut(tb_window_backend backend, const tb_window_event *event)
{
    uint32_t held = 0;

    TB_ASSERT(event != NULL);
    held = event->modifiers &
           (TB_MODIFIER_SHIFT | TB_MODIFIER_CONTROL | TB_MODIFIER_ALT | TB_MODIFIER_SUPER);
    if (event->type != TB_WINDOW_EVENT_KEY_DOWN || event->repeat)
    {
        return false;
    }
    if (backend == TB_WINDOW_BACKEND_COCOA)
    {
        return event->key == TB_KEY_F && held == (TB_MODIFIER_CONTROL | TB_MODIFIER_SUPER);
    }
    return event->key == TB_KEY_ENTER && held == TB_MODIFIER_ALT;
}

/* Switch `display.window_mode` between windowed and borderless, at the
 * runtime layer, which the settings apply before the next frame. Leaving a
 * window, remember its size, which the event's state has. */
static void tb_game_loop_toggle_fullscreen(tb_game_loop *loop, const tb_window_event *event)
{
    const tb_engine_settings *const settings = loop->settings;
    tb_setting *const mode = settings->display.window_mode;

    if (tb_setting_choice(mode) != (size_t)TB_WINDOW_MODE_WINDOWED)
    {
        (void)tb_setting_set_choice(mode, (size_t)TB_WINDOW_MODE_WINDOWED);
        return;
    }
    if (event->state.mode == TB_WINDOW_MODE_WINDOWED && event->state.width > 0 &&
        event->state.height > 0)
    {
        loop->windowed_remembered = true;
        loop->windowed_width = event->state.width;
        loop->windowed_height = event->state.height;
        loop->width_version = tb_setting_version(settings->display.window_width);
        loop->height_version = tb_setting_version(settings->display.window_height);
    }
    (void)tb_setting_set_choice(mode, (size_t)TB_WINDOW_MODE_BORDERLESS);
}

/* A windowed window takes the size it had when the shortcut took it out of
 * a window, unless the size settings changed since, which forgets it. */
static void tb_game_loop_recall_windowed_size(tb_game_loop *loop, tb_window_options *options)
{
    const tb_engine_settings *const settings = loop->settings;

    if (!loop->windowed_remembered)
    {
        return;
    }
    if (tb_setting_version(settings->display.window_width) != loop->width_version ||
        tb_setting_version(settings->display.window_height) != loop->height_version)
    {
        loop->windowed_remembered = false;
        return;
    }
    if (options->mode == TB_WINDOW_MODE_WINDOWED)
    {
        options->width = loop->windowed_width;
        options->height = loop->windowed_height;
    }
}

/* ---------------------------------------------------------------------------
 * Events.
 * ------------------------------------------------------------------------- */

void tb_game_loop_inject(tb_game_loop *loop, const tb_window_event *event)
{
    TB_ASSERT(loop != NULL);
    TB_ASSERT(event != NULL);
    if (loop->input != NULL && loop->replay == NULL)
    {
        (void)tb_input_feed_window_event(loop->input, event);
    }
    switch (event->type)
    {
    case TB_WINDOW_EVENT_FOCUS_GAINED:
        loop->time.focused = true;
        if (loop->gamepads != NULL)
        {
            tb_gamepad_system_set_focus(loop->gamepads, true);
        }
        break;
    case TB_WINDOW_EVENT_FOCUS_LOST:
        loop->time.focused = false;
        if (loop->gamepads != NULL)
        {
            tb_gamepad_system_set_focus(loop->gamepads, false);
        }
        break;
    case TB_WINDOW_EVENT_MINIMIZED:
        loop->time.visible = false;
        break;
    case TB_WINDOW_EVENT_RESTORED:
        loop->time.visible = true;
        break;
    case TB_WINDOW_EVENT_KEY_DOWN:
        if (!event->repeat)
        {
            tb_game_loop_welcome_keyboard(loop);
        }
        break;
    case TB_WINDOW_EVENT_CLOSE_REQUESTED:
    case TB_WINDOW_EVENT_RESIZED:
    case TB_WINDOW_EVENT_SCALE_CHANGED:
    case TB_WINDOW_EVENT_KEY_UP:
    case TB_WINDOW_EVENT_DISPLAYS_CHANGED:
    case TB_WINDOW_EVENT_WAKE:
    case TB_WINDOW_EVENT_MOUSE_BUTTON_DOWN:
    case TB_WINDOW_EVENT_MOUSE_BUTTON_UP:
    case TB_WINDOW_EVENT_MOUSE_MOVED:
    case TB_WINDOW_EVENT_MOUSE_RELATIVE_MOTION:
    case TB_WINDOW_EVENT_MOUSE_WHEEL:
    case TB_WINDOW_EVENT_MOUSE_ENTERED:
    case TB_WINDOW_EVENT_MOUSE_LEFT:
    case TB_WINDOW_EVENT_TEXT_INPUT:
        break;
    }
    if (loop->callbacks.event != NULL && loop->callbacks.event(loop->callbacks.context, event))
    {
        return;
    }
    if (event->type == TB_WINDOW_EVENT_CLOSE_REQUESTED)
    {
        tb_game_loop_request_quit(loop, TB_GAME_QUIT_CLOSE_REQUESTED);
    }
    else if (loop->fullscreen_shortcut && tb_game_loop_is_fullscreen_shortcut(loop->backend, event))
    {
        tb_game_loop_toggle_fullscreen(loop, event);
    }
    else if (event->type == TB_WINDOW_EVENT_KEY_DOWN && event->key == TB_KEY_ESCAPE &&
             !event->repeat)
    {
        tb_game_loop_request_quit(loop, TB_GAME_QUIT_ESCAPE);
    }
}

static void tb_game_loop_read_events(tb_game_loop *loop)
{
    tb_window_event event = TB_ZERO;

    if (loop->system == NULL)
    {
        return;
    }
    while (!loop->quitting && tb_window_system_poll(loop->system, &event))
    {
        tb_game_loop_inject(loop, &event);
    }
}

/* The controls settings the input does not follow itself: rumble's
 * strength, and which face button accepts in the ui context. */
static void tb_game_loop_apply_controls(tb_game_loop *loop)
{
    const tb_engine_settings *const settings = loop->settings;
    const uint64_t vibration = tb_setting_version(settings->controls.gamepad_vibration);
    const uint64_t confirm = tb_setting_version(settings->controls.gamepad_confirm_button);

    if (loop->gamepads != NULL && (!loop->controls_applied || vibration != loop->vibration_version))
    {
        tb_gamepad_system_set_vibration(
            loop->gamepads, (float)tb_setting_number(settings->controls.gamepad_vibration));
    }
    if (loop->input != NULL && (!loop->controls_applied || confirm != loop->confirm_version))
    {
        const tb_input_context ui = tb_input_find_context(loop->input, TB_INPUT_UI_CONTEXT);
        const bool east = tb_setting_choice(settings->controls.gamepad_confirm_button) == 1;
        if (ui.id != 0)
        {
            tb_input_context_swap_keys(loop->input, ui,
                                       east ? TB_INPUT_KEY_GAMEPAD_FACE_SOUTH : TB_INPUT_KEY_NONE,
                                       east ? TB_INPUT_KEY_GAMEPAD_FACE_EAST : TB_INPUT_KEY_NONE);
        }
    }
    loop->controls_applied = true;
    loop->vibration_version = vibration;
    loop->confirm_version = confirm;
}

/* ---------------------------------------------------------------------------
 * Settings.
 * ------------------------------------------------------------------------- */

static bool tb_game_window_options_equal(const tb_window_options *left,
                                         const tb_window_options *right)
{
    return left->mode == right->mode && left->display == right->display &&
           left->width == right->width && left->height == right->height &&
           left->fullscreen_width == right->fullscreen_width &&
           left->fullscreen_height == right->fullscreen_height &&
           left->refresh_rate == right->refresh_rate && left->fixed_size == right->fixed_size &&
           left->min_width == right->min_width && left->min_height == right->min_height &&
           left->aspect_width == right->aspect_width && left->aspect_height == right->aspect_height;
}

/* Configure the window when the display settings changed since the last
 * frame. A configuration the system refuses leaves the window as it was. */
static void tb_game_loop_apply_settings(tb_game_loop *loop)
{
    tb_window_options options = {0};

    tb_game_loop_apply_controls(loop);
    tb_engine_settings_window_options(loop->settings, NULL, &options);
    tb_game_loop_recall_windowed_size(loop, &options);
    if (tb_game_window_options_equal(&options, &loop->window_options))
    {
        return;
    }
    loop->window_options = options;
    if (loop->window != NULL)
    {
        (void)tb_window_configure(loop->window, &options, NULL);
    }
}

/* ---------------------------------------------------------------------------
 * Frames.
 * ------------------------------------------------------------------------- */

bool tb_game_loop_paused(const tb_game_loop *loop)
{
    TB_ASSERT(loop != NULL);
    return loop->paused_by_game ||
           (!loop->time.focused &&
            tb_setting_boolean(loop->settings->gameplay.pause_when_unfocused)) ||
           tb_game_loop_awaiting_any(loop);
}

void tb_game_loop_set_paused(tb_game_loop *loop, bool paused)
{
    TB_ASSERT(loop != NULL);
    loop->paused_by_game = paused;
}

bool tb_game_loop_pause_requested(const tb_game_loop *loop)
{
    TB_ASSERT(loop != NULL);
    return loop->paused_by_game;
}

bool tb_game_loop_focused(const tb_game_loop *loop)
{
    TB_ASSERT(loop != NULL);
    return loop->time.focused;
}

static uint64_t tb_game_loop_seconds(double seconds)
{
    return (uint64_t)(seconds * TB_NANOSECONDS_PER_SECOND + 0.5);
}

/* Run the ticks the time that passed is owed, and say how far the frame
 * stands toward the next. */
static void tb_game_loop_tick(tb_game_loop *loop, uint64_t elapsed)
{
    const tb_engine_settings *const settings = loop->settings;
    const uint64_t rate = loop->tick_rate > 0
                              ? (uint64_t)loop->tick_rate
                              : (uint64_t)tb_setting_integer(settings->engine.tick_rate);

    loop->time.tick_seconds = 1.0 / (double)rate;
    loop->time.paused = tb_game_loop_paused(loop);
    if (!loop->time.paused)
    {
        const double scale = tb_setting_number(settings->developer.time_scale);
        loop->accumulator += (uint64_t)((double)elapsed * scale + 0.5) * rate;
    }
    while (loop->accumulator >= TB_GAME_LOOP_TICK && !loop->time.paused)
    {
        tb_game_loop_tick_input(loop, loop->time.tick_seconds);
        if (loop->callbacks.tick != NULL)
        {
            loop->callbacks.tick(loop->callbacks.context, &loop->time);
        }
        loop->time.tick++;
        loop->time.seconds += loop->time.tick_seconds;
        loop->accumulator -= TB_GAME_LOOP_TICK;
    }
    /* A paused game's input goes on in real time, for its menus. */
    if (loop->time.paused)
    {
        loop->input_accumulator += elapsed * rate;
        while (loop->input_accumulator >= TB_GAME_LOOP_TICK)
        {
            tb_game_loop_tick_input(loop, loop->time.tick_seconds);
            loop->input_accumulator -= TB_GAME_LOOP_TICK;
        }
    }
    else
    {
        loop->input_accumulator = 0;
    }
    /* A paused game keeps what it owed, so a frame stands where it stood. */
    loop->time.alpha = (double)(loop->accumulator % TB_GAME_LOOP_TICK) / (double)TB_GAME_LOOP_TICK;
}

/* Take events as they come until shortly before the deadline: the system's wait is not exact. */
static void tb_game_loop_attend(tb_game_loop *loop)
{
    uint64_t now = tb_game_now(loop);
    while (!loop->quitting && now + TB_GAME_LOOP_EXACT_WAIT < loop->deadline)
    {
        tb_window_system_wait(loop->system, loop->deadline - TB_GAME_LOOP_EXACT_WAIT - now);
        tb_game_loop_read_events(loop);
        now = tb_game_now(loop);
    }
}

/* Wait until the next frame may begin, as the frame limit says: the
 * background limit while the window has no focus or is not seen. */
static void tb_game_loop_pace(tb_game_loop *loop)
{
    const tb_engine_settings *const settings = loop->settings;
    const bool foreground = loop->time.focused && loop->time.visible;
    const int64_t limit = tb_setting_integer(foreground ? settings->display.frame_limit
                                                        : settings->display.background_frame_limit);
    const uint64_t now = tb_game_now(loop);
    uint64_t period = 0;

    if (limit <= 0 || !loop->pacing)
    {
        loop->deadline = now;
        return;
    }
    period = tb_game_loop_seconds(1.0 / (double)limit);
    loop->deadline += period;
    /* A frame that ran late by more than a period starts the count again,
     * rather than running frames back to back to catch up. */
    if (loop->deadline + period < now)
    {
        loop->deadline = now;
        return;
    }
    if (loop->prompt)
    {
        tb_game_loop_attend(loop);
    }
    if (loop->deadline > now && !loop->quitting)
    {
        loop->clock.wait_until(loop->clock.context, loop->deadline);
    }
}

/* Time is counted from the first frame. */
static void tb_game_loop_start(tb_game_loop *loop)
{
    if (loop->started)
    {
        return;
    }
    loop->started = true;
    loop->last_frame = tb_game_now(loop);
    loop->deadline = loop->last_frame;
}

/* Before the step reads its input. */
static void tb_game_loop_begin(const tb_game_loop *loop)
{
    if (loop->callbacks.begin != NULL)
    {
        loop->callbacks.begin(loop->callbacks.context);
    }
}

/* A frame's work after its events: settings, the ticks due, and the frame. */
static void tb_game_loop_run_frame(tb_game_loop *loop)
{
    const uint64_t longest = tb_game_loop_seconds(
        loop->max_frame_seconds > 0.0 ? loop->max_frame_seconds
                                      : tb_setting_number(loop->settings->engine.max_frame_time));
    uint64_t now = 0;
    uint64_t elapsed = 0;
    int64_t frame_count = 0;

    loop->busy = true;
    tb_game_loop_apply_settings(loop);
    now = tb_game_now(loop);
    elapsed = now - loop->last_frame;
    elapsed = elapsed < longest ? elapsed : longest;
    loop->last_frame = now;
    loop->time.frame_seconds = (double)elapsed / TB_NANOSECONDS_PER_SECOND;
    tb_game_loop_tick(loop, elapsed);
    if (loop->callbacks.frame != NULL)
    {
        loop->callbacks.frame(loop->callbacks.context, &loop->time);
    }
    loop->time.frame++;
    frame_count = tb_setting_integer(loop->settings->developer.frame_count);
    if (frame_count > 0 && loop->time.frame >= (uint64_t)frame_count)
    {
        loop->quitting = true;
    }
    loop->busy = false;
}

bool tb_game_loop_step(tb_game_loop *loop)
{
    TB_ASSERT(loop != NULL);
    if (loop->quitting)
    {
        return false;
    }
    tb_game_loop_start(loop);
    tb_game_loop_begin(loop);
    tb_game_loop_read_events(loop);
    if (loop->quitting)
    {
        return false;
    }
    tb_game_loop_read_gamepads(loop);
    tb_game_loop_run_frame(loop);
    if (loop->quitting)
    {
        return false;
    }
    tb_game_loop_pace(loop);
    return true;
}

/* The window system's refresh, from inside a loop the system holds the
 * thread in: a frame as a step runs it, of the events the system queued.
 * One that comes during a frame's work, as a window configured by the
 * settings may send, runs none. */
static void tb_game_loop_refresh(void *context)
{
    tb_game_loop *const loop = (tb_game_loop *)context;

    if (loop->busy || loop->quitting)
    {
        return;
    }
    tb_game_loop_start(loop);
    loop->busy = true;
    tb_game_loop_begin(loop);
    tb_game_loop_read_events(loop);
    tb_game_loop_read_gamepads(loop);
    loop->busy = false;
    if (loop->quitting)
    {
        return;
    }
    tb_game_loop_run_frame(loop);
    if (loop->quitting)
    {
        return;
    }
    tb_game_loop_pace(loop);
}

void tb_game_loop_run(tb_game_loop *loop)
{
    TB_ASSERT(loop != NULL);
    while (tb_game_loop_step(loop))
    {
    }
}
