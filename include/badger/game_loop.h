/** @file game_loop.h
 * @brief The game loop: a simulation that ticks at a fixed rate, frames
 * that render between ticks as fast as the settings allow, pausing, settings
 * applied as they change, and quitting as players expect.
 *
 * @code
 * static void tick(void *context, const tb_game_time *time)   { simulate(time->tick_seconds); }
 * static void frame(void *context, const tb_game_time *time)  { render(time->alpha); }
 *
 * tb_game_loop *const loop = tb_game_loop_create(&(tb_game_loop_options){
 *     .system = system, .window = window, .settings = &engine,
 *     .callbacks = {.tick = tick, .frame = frame}});
 * tb_game_loop_run(loop);
 * tb_game_loop_destroy(loop);
 * @endcode
 *
 * **Ticks and frames.** The simulation advances in ticks of a fixed length,
 * `engine.tick_rate` of them a second, so that it behaves the same whatever
 * the frame rate: the same input gives the same game. Frames come as fast as
 * `display.frame_limit` allows, and each renders the state between the last
 * two ticks, `alpha` of the way from one to the next, so that motion is
 * smooth at any frame rate. This is Unity's `FixedUpdate` and `Update`, and
 * Godot's `_physics_process` and `_process`.
 *
 * **Long frames.** A frame counts for at most `engine.max_frame_time`
 * seconds: after a stall, a breakpoint, or a dragged window, the game
 * carries on from where it was rather than racing through the ticks it
 * missed.
 *
 * **Pausing.** A paused game ticks no more and its simulated time stands
 * still, while frames go on: an options menu draws over a frozen world. The
 * game pauses itself with tb_game_loop_set_paused(), and the loop pauses it
 * while the window does not have the focus, when
 * `gameplay.pause_when_unfocused` says to. tb_game_loop_paused() says
 * whether it is paused, and tb_game_loop_pause_requested() and
 * tb_game_loop_focused() say why. `developer.time_scale` slows or
 * speeds simulated time.
 *
 * **Settings at any time.** Before each frame the loop looks for changed
 * settings and applies them: the frame limits and tick rate at once, and
 * the window's mode, display, and size through tb_window_configure().
 *
 * **Quitting.** The window's close button, Alt+F4 or Command+Q, and Escape
 * ask to quit. With `developer.quit_without_asking`, on in developer builds,
 * the loop quits at once. Otherwise it asks the player whether to quit,
 * warning that unsaved progress may be lost: through the game's
 * `confirm_quit` callback when it has one, else in the system's dialog. Where
 * the system has none, as on Linux, the player confirms by asking again
 * within three seconds. A game that handles Escape itself, to open its pause
 * menu, takes the key in its `event` callback.
 *
 * **Fullscreen.** Alt+Enter, or Control+Command+F on a Mac, switches the
 * window between windowed and borderless: the loop sets `display.window_mode`
 * at the runtime layer, so the switch is applied as any change of the
 * setting is and an options menu shows it, but the loop never saves it. Back
 * in a window, the window has the size it had before, for the rest of the
 * session, unless the windowed size settings changed meanwhile. A game takes
 * the keys in its `event` callback, or turns the shortcut off with
 * `disable_fullscreen_shortcut`.
 *
 * **Live resizing.** While the player drags the window's border or title
 * bar, Windows and macOS hold the thread in a loop of their own, and reading
 * events does not return until the drag ends. The loop sets itself as the
 * window system's refresh (tb_window_system_set_refresh()), and runs frames
 * from inside the system's loop as from tb_game_loop_step(): the events
 * queued, settings, the ticks due, the frame at the window's new size, and
 * pacing. The loop is the window system's refresh while it exists.
 *
 * **Timing of the game's own.** The clock, the tick rate, the longest frame
 * and the pacing are each replaced by a field of #tb_game_loop_options
 * (`clock`, `tick_rate`, `max_frame_seconds`, `disable_pacing`), one at a
 * time: a test counts ticks exactly on a clock of its own, and a program
 * that steps the loop from a loop of its own waits where it likes.
 *
 * **Without a window.** A loop may have no window: a dedicated server, a
 * replay, or a test. It runs the same, with no events but those given to
 * tb_game_loop_inject().
 *
 * **Input.** The loop owns the game's input (`badger/input.h`) unless told
 * not to: it makes one, with the engine's `ui` actions on every player's
 * stack (tb_input_load_ui()), or takes the game's. It gives the input every
 * window event, before the game's `event` callback sees it, reads the
 * gamepads once a frame and gives the input their states, and ticks the
 * input once before each of the game's ticks, so that the game reads the
 * actions of that tick, the same at any frame rate, and a recording of
 * them replays the same (tb_game_loop_replay()). While the game is paused
 * the input goes on ticking at the tick rate, in real time, so that menus
 * over a frozen world still have their actions.
 *
 * **Gamepads.** The loop opens the platform's gamepads when it has a window,
 * or takes the game's gamepad system, and does with pads what a finished
 * game is expected to, so that a game need not, while the gamepad system
 * (`badger/gamepad.h`) stays there for a game that wants to do it all
 * itself (`gamepads`, `disable_gamepads`):
 *
 * - **A pad that comes is a player's.** Player 0 has the keyboard and the
 *   mouse and the first pad; a pad plugged in later goes to the first
 *   player without one, and with a single player every pad is player 0's.
 * - **A pad that comes back goes back.** A player whose pad went, and who
 *   has had none since, is given the next pad that comes before any player
 *   who never had one: the same pad first, when two players wait.
 * - **The game pauses when the pad in a player's hands goes**, as consoles
 *   require and players expect, while `gameplay.pause_when_gamepad_disconnects`
 *   is on: tb_game_loop_paused() until that player presses a button of a
 *   pad of theirs, or a key of the keyboard if it is theirs
 *   (tb_game_loop_awaiting_player()).
 * - **The game is told** of every pad that comes and goes, after the
 *   above, by its `gamepad` callback, and does otherwise there: a game
 *   reassigns a pad with tb_input_assign_device() and
 *   #TB_INPUT_DEVICE_GAMEPAD(), and the loop keeps it so.
 *
 * The window losing the focus releases every key held and stops every
 * pad's rumble. `controls.gamepad.vibration` scales rumble, and
 * `controls.gamepad.confirm_button` swaps south and east in the `ui`
 * context, both as they change.
 *
 * @par Threading
 * Stage-owned: every function is called on the thread that runs the loop,
 * the window system's thread, including from the loop's callbacks, which
 * the loop calls on that thread too, from inside the system's own loop
 * while the player drags the window.
 */
#ifndef TB_GAME_LOOP_H
#define TB_GAME_LOOP_H

#include "badger/api.h"
#include "badger/engine_settings.h"
#include "badger/gamepad.h"
#include "badger/input.h"
#include "badger/window.h"

#include <stdbool.h>
#include <stdint.h>

/** @brief A game loop. Created by tb_game_loop_create(); owned by the caller;
 * released by tb_game_loop_destroy(). */
typedef struct tb_game_loop tb_game_loop;

/** @brief Where a tick or a frame stands in time. */
typedef struct tb_game_time
{
    uint64_t frame;       /**< Frames begun before this one. */
    uint64_t tick;        /**< Ticks run before this one. */
    double tick_seconds;  /**< The length of a tick: 1 over `engine.tick_rate`. */
    double frame_seconds; /**< Real time since the last frame, at most `engine.max_frame_time`. */
    /** For a frame: how far simulated time is from the last tick toward the
     * next, from 0 to 1, for rendering between them. */
    double alpha;
    double seconds; /**< Simulated time: ticks run, times their length. */
    bool paused;    /**< The game is paused: no ticks run. */
    bool focused;   /**< The window has the focus; always, without a window. */
    bool visible;   /**< Some of the window is seen: it is not minimized. */
} tb_game_time;

/** @brief Why the loop was asked to quit. */
typedef enum tb_game_quit_reason
{
    TB_GAME_QUIT_CLOSE_REQUESTED, /**< The window's close button, Alt+F4, Command+Q. */
    TB_GAME_QUIT_ESCAPE           /**< The Escape key. */
} tb_game_quit_reason;

/**
 * @brief A pad that came or went, as the loop tells the game once it has
 * done with the pad what it does unasked: given it to a player, or taken it
 * from one and paused. The game does otherwise from its `gamepad` callback.
 */
typedef struct tb_game_gamepad_event
{
    tb_gamepad_event_type type; /**< Whether the pad came or went. */
    size_t slot;                /**< Its slot, below #TB_GAMEPAD_SLOT_COUNT. */
    tb_gamepad_info info;       /**< What the pad is; for one that went, what it was. */
    /** The player the loop gave the pad to, or the player whose pad went;
     * #TB_INPUT_NO_PLAYER for a pad that is nobody's, and without an
     * input. */
    size_t player;
    /** For a pad that came: its player had lost a pad and had none since,
     * so it came back to them before any player who never had one. */
    bool returned;
    /** For a pad that went: its player was playing with it, having given
     * their last key from it. The loop is paused for that player if
     * `gameplay.pause_when_gamepad_disconnects` says so
     * (tb_game_loop_awaiting_player()). */
    bool in_use;
} tb_game_gamepad_event;

/** @brief What the loop calls. Each is optional. */
typedef struct tb_game_loop_callbacks
{
    /** A step begins, and has read no input yet: what waits here keeps the
     * frame's input fresh. tb_renderer_wait_for_input() is made for it. */
    void (*begin)(void *context);
    /** One fixed step of the simulation. */
    void (*tick)(void *context, const tb_game_time *time);
    /** One frame: render, and run what is not simulation, such as menus. */
    void (*frame)(void *context, const tb_game_time *time);
    /** An event from the window, before the loop acts on it; return true to
     * take it, so that the loop does not: Escape to open a pause menu, for
     * one. */
    bool (*event)(void *context, const tb_window_event *event);
    /** Ask the player whether to quit; return true to quit. NULL for the
     * system's dialog. */
    bool (*confirm_quit)(void *context, tb_game_quit_reason reason);
    /** A pad came or went, real or given to tb_game_loop_inject_gamepad(),
     * and the loop has done its part: say so on screen, give the pad to
     * another player with tb_input_assign_device(), or let a player who
     * will not return go with tb_game_loop_set_awaiting_player(). */
    void (*gamepad)(void *context, const tb_game_gamepad_event *event);
    void *context; /**< Passed to each. */
} tb_game_loop_callbacks;

/** @brief A clock, for a loop that runs on a time of its own: a test or a
 * replay that runs faster than real time. */
typedef struct tb_game_clock
{
    /** The time now, in nanoseconds, never decreasing. */
    uint64_t (*now)(void *context);
    /** Wait until `now` reaches a time. */
    void (*wait_until)(void *context, uint64_t nanoseconds);
    void *context; /**< Passed to each. */
} tb_game_clock;

/** @brief How a game loop is set up. */
typedef struct tb_game_loop_options
{
    /** The window system; NULL for a loop without a window. */
    tb_window_system *system;
    /** The window, of `system`; NULL for a loop without a window. */
    tb_window *window;
    /** The engine's settings, which the loop reads and applies; required. */
    const tb_engine_settings *settings;
    tb_game_loop_callbacks callbacks; /**< What the loop calls. */
    /** The quit dialog's question and warning; NULL for "Quit?" and "Unsaved
     * progress may be lost." */
    const char *quit_title;
    const char *quit_message; /**< See `quit_title`. */
    /** The clock; NULL for the platform's, tb_platform_clock_nanoseconds()
     * and tb_platform_wait_until(). */
    const tb_game_clock *clock;
    /** Leave Alt+Enter, or Control+Command+F on a Mac, alone: the loop does
     * not switch the window to fullscreen and back. */
    bool disable_fullscreen_shortcut;
    /** The game's input, which the loop feeds and ticks; borrowed, and it
     * must outlive the loop. NULL for one the loop makes, of one player,
     * with the engine's `ui` actions on its stack at priority 0, following
     * the `controls.*` settings. */
    tb_input *input;
    /** No input at all: the loop feeds and ticks none, as for a tool that
     * reads the window's events itself. */
    bool disable_input;
    /** The game's gamepads, which the loop polls once a frame, so that the
     * game does not; borrowed, and they must outlive the loop. NULL for the
     * platform's, which the loop opens when it has a window. */
    tb_gamepad_system *gamepads;
    /** No gamepads but those given to tb_game_loop_inject_gamepad(). */
    bool disable_gamepads;
    /** Ticks a second, in place of the `engine.tick_rate` setting, which
     * then changes nothing; 0 for the setting's. */
    uint32_t tick_rate;
    /** The most seconds a frame counts for, in place of the
     * `engine.max_frame_time` setting; 0 for the setting's. Not negative. */
    double max_frame_seconds;
    /** Never wait between frames, whatever `display.frame_limit` and
     * `display.background_frame_limit` say: for a caller that paces its own
     * loop of tb_game_loop_step(). */
    bool disable_pacing;
    /** Take the window's events as they come, while the loop waits out the frame limit as well, and
     * not only as a step begins: for a program whose keys make sound, or are answered by anything
     * sooner than the next frame. `event` is then called between frames too, and frames come no
     * oftener. Without effect where the loop does not wait: with no window, no pacing or a clock of
     * the caller's, and while the renderer waits for the display, which `display.vsync` off ends.
     */
    bool prompt_events;
} tb_game_loop_options;

/** @brief The priority of the `ui` context on the stacks of the players of
 * an input the loop makes: a game's gameplay context goes above it while
 * playing, and a menu raises `ui` above that while it shows. */
#define TB_GAME_LOOP_UI_PRIORITY 0

/**
 * @brief Create a game loop, which has run no frame yet. With a window, the
 * loop is its window system's refresh, replacing any set before, until it
 * is destroyed.
 * @param options How; required. The window system, window, and settings must
 * outlive the loop.
 * @return The loop; never NULL.
 * @par Errors Exhaustion calls the memory failure handler and ends the process.
 */
TB_API tb_game_loop *tb_game_loop_create(const tb_game_loop_options *options);

/** @brief Destroy a game loop, leaving its window system without a refresh.
 * @param loop The loop; NULL is ignored. */
TB_API void tb_game_loop_destroy(tb_game_loop *loop);

/**
 * @brief Run frames until the game quits, or `developer.frame_count` frames
 * have run.
 * @param loop Required non-null.
 */
TB_API void tb_game_loop_run(tb_game_loop *loop);

/**
 * @brief Run one frame: read events, apply changed settings, run the ticks
 * that are due, run the frame, then wait out the frame limit.
 * @param loop Required non-null.
 * @return Whether the game goes on: false once it quits.
 */
TB_API bool tb_game_loop_step(tb_game_loop *loop);

/**
 * @brief Quit after the current frame, without asking: what a menu's Quit
 * button does once the player confirmed.
 * @param loop Required non-null.
 */
TB_API void tb_game_loop_quit(tb_game_loop *loop);

/** @brief Whether the game quits: tb_game_loop_step() has returned false, or
 * will. @param loop Required non-null. */
TB_API bool tb_game_loop_quitting(const tb_game_loop *loop);

/**
 * @brief Pause or resume the game, as its menu does.
 *
 * A game the loop paused because the window lost the focus stays paused
 * until the focus returns, whatever this says.
 *
 * @param loop Required non-null.
 * @param paused Whether the game is paused.
 */
TB_API void tb_game_loop_set_paused(tb_game_loop *loop, bool paused);

/** @brief Whether the game is paused, for any of the loop's three reasons:
 * the game asked (tb_game_loop_pause_requested()), the window lost the
 * focus while `gameplay.pause_when_unfocused` is on
 * (tb_game_loop_focused()), or a player is awaited
 * (tb_game_loop_awaiting_player()).
 * @param loop Required non-null. */
TB_API bool tb_game_loop_paused(const tb_game_loop *loop);

/**
 * @brief Whether the game itself asked for the pause, with
 * tb_game_loop_set_paused(): what a pause menu shows itself for. A loop
 * paused only because its window lost the focus, or because a player is
 * awaited, has not been asked, and a menu that opened for it would stay
 * open when the focus came back.
 * @param loop Required non-null.
 * @return What tb_game_loop_set_paused() was last given; false before it
 * was called.
 */
TB_API bool tb_game_loop_pause_requested(const tb_game_loop *loop);

/**
 * @brief Whether the loop's window has the focus, as its events last said:
 * what #tb_game_time::focused is in a tick or a frame, at any time.
 * @param loop Required non-null.
 * @return Whether it has; always true for a loop without a window that was
 * given no event to say otherwise.
 */
TB_API bool tb_game_loop_focused(const tb_game_loop *loop);

/**
 * @brief Handle an event as if the window system had sent it: for replays,
 * and for tests.
 * @param loop Required non-null.
 * @param event The event; required. Its window may be NULL.
 */
TB_API void tb_game_loop_inject(tb_game_loop *loop, const tb_window_event *event);

/**
 * @brief The input the loop feeds and ticks: the game's, or the one the loop
 * made; owned by the loop or the game as it was given, for as long as the
 * loop lasts.
 * @param loop Required non-null.
 * @return The input; NULL with `disable_input`.
 */
TB_API tb_input *tb_game_loop_input(tb_game_loop *loop);

/**
 * @brief The gamepads the loop polls: the game's, or the platform's that the
 * loop opened, for as long as the loop lasts.
 * @param loop Required non-null.
 * @return The gamepad system; NULL without one: with `disable_gamepads`,
 * without a window, or where the platform has no gamepads.
 */
TB_API tb_gamepad_system *tb_game_loop_gamepads(tb_game_loop *loop);

/**
 * @brief Give a slot a pad's state as if the gamepads had read it: a fake
 * pad, for tests and demonstrations. A state that is connected in a slot
 * with no pad plugs one in, assigned as a pad plugged in is; one that is
 * not unplugs it. The state holds until the next one; the slot's real pad,
 * if any, is passed over while a fake one is in it. Given to the input at
 * once.
 * @param loop Required non-null.
 * @param slot Below #TB_GAMEPAD_SLOT_COUNT.
 * @param state Required; its axes finite.
 * @param info What the pad is, for prompts, when it is plugged in; NULL for
 * a generic pad.
 */
TB_API void tb_game_loop_inject_gamepad(tb_game_loop *loop, size_t slot,
                                        const tb_gamepad_state *state, const tb_gamepad_info *info);

/**
 * @brief What a slot's pad is, real or fake: its family, for prompts.
 * @param loop Required non-null. @param slot Below #TB_GAMEPAD_SLOT_COUNT.
 * @param[out] info Receives it, all zero for an empty slot; required.
 */
TB_API void tb_game_loop_gamepad_info(const tb_game_loop *loop, size_t slot, tb_gamepad_info *info);

/**
 * @brief Whether the loop is paused for a player whose pad went: the pad
 * they were playing with was unplugged, or its battery died, and they have
 * pressed nothing since. What a game shows "Reconnect your controller"
 * for. It ends when the player presses a button of any pad that is theirs,
 * the one that came back among them, or a key of the keyboard if the
 * keyboard is theirs; a pad that comes back is not enough, so that the game
 * does not go on before the player has it in hand.
 * @param loop Required non-null.
 * @param player A player of the loop's input; any other is awaited never.
 * @return Whether the player is awaited. Always false while
 * `gameplay.pause_when_gamepad_disconnects` is off, while a recording
 * replays, and without an input.
 */
TB_API bool tb_game_loop_awaiting_player(const tb_game_loop *loop, size_t player);

/**
 * @brief Await a player, or stop awaiting one: what a game does for a
 * player who left, so that the others play on, or to pause for a player
 * for a reason of its own. The loop sets it itself when the pad a player
 * was using goes.
 * @param loop Required non-null.
 * @param player Below tb_input_player_count() of the loop's input, which
 * the loop must have.
 * @param awaiting Whether the loop waits for the player.
 */
TB_API void tb_game_loop_set_awaiting_player(tb_game_loop *loop, size_t player, bool awaiting);

/**
 * @brief How to show the key a player presses for an action, for a hint bar
 * ("[A] Accept  [B] Back"): the key bound in a context to the action, of
 * the keyboard and mouse or of a gamepad as the player last used one, with
 * the pad's family's label and glyph, and the keyboard's label in the
 * active layout (tb_input_key_prompt_for_window()). A player who has used
 * nothing yet is shown the keyboard's, or the pad's when the keyboard is
 * another player's.
 * @param loop Required non-null.
 * @param player Below tb_input_player_count() of the loop's input.
 * @param context A context of the loop's input.
 * @param action An action of the loop's input.
 * @param[out] prompt Receives it; an empty label and glyph when no key is
 * bound; required.
 * @return Whether a key is bound; false without an input.
 */
TB_API bool tb_game_loop_action_prompt(const tb_game_loop *loop, size_t player,
                                       tb_input_context context, tb_input_action action,
                                       tb_input_window_prompt *prompt);

/**
 * @brief Replay a recording of the input (tb_input_record()) tick by tick,
 * one recorded tick for each of the loop's input ticks, in place of what the
 * window and the gamepads give, which the input does not see until the
 * recording ends. A game started in the state the recorded one was in
 * plays the same. The game's `event` callback and the loop still see the
 * window's events.
 * @param loop Required non-null; with an input.
 * @param recording Borrowed until it has been replayed or this is called
 * again; NULL to stop.
 */
TB_API void tb_game_loop_replay(tb_game_loop *loop, const tb_input_recording *recording);

/** @brief Whether the loop is replaying a recording, which has ticks left.
 * @param loop Required non-null. */
TB_API bool tb_game_loop_replaying(const tb_game_loop *loop);

/**
 * @brief Whether an event is the key that switches between windowed and
 * fullscreen where a window system is: Control+Command+F on macOS, where
 * Command is #TB_MODIFIER_SUPER, and Alt+Enter everywhere else.
 *
 * The key pressed, not repeated, with exactly those modifiers.
 *
 * @param backend The window system's backend; automatic for a loop without
 * a window, which takes Alt+Enter.
 * @param event The event; required.
 * @return Whether it is the shortcut.
 * @par Threading Thread-safe.
 */
TB_API bool tb_game_loop_is_fullscreen_shortcut(tb_window_backend backend,
                                                const tb_window_event *event);

#endif
