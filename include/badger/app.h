/** @file app.h
 * @brief Applications: a profile for each kind of program, and one runner
 * that opens what a profile needs and runs it.
 *
 * @code
 * static bool build(tb_app *app, void *user)
 * {
 *     tb_widget root = tb_gui_root(tb_app_gui(app));
 *     tb_widget hello = tb_label(root, &(tb_label_desc){.text = "Hello"});
 *     tb_grid(hello, NULL);
 *     return true;
 * }
 *
 * int main(int count, char **values)
 * {
 *     return tb_app_run(&(tb_app_desc){.name = "Hello",
 *                                      .profile = tb_app_profile_desktop(),
 *                                      .callbacks = {.start = build},
 *                                      .argument_count = count,
 *                                      .arguments = values},
 *                       NULL);
 * }
 * @endcode
 *
 * The module has the two layers of every API (AGENTS.md, principle 10).
 *
 * **The primitive layer** is plain data and what reads it: a profile
 * (#tb_app_profile), the engine's six (tb_app_profile_desktop() and its
 * peers), a registry of them (#tb_app_profiles), and whether a platform
 * runs one (tb_app_profile_status()). A profile decides nothing and opens
 * nothing. A program that structures itself, with its own loop and its own
 * windows, reads a profile for its defaults, or ignores profiles
 * altogether: everything the runner opens is made by public functions of
 * the modules beneath it (badger/window.h, badger/renderer.h,
 * badger/gui.h, badger/game_loop.h, badger/terminal.h, badger/screen.h).
 *
 * **The productivity layer** is the runner, tb_app_run(), and the
 * application it runs (#tb_app). It is built from those primitives and
 * nothing else, and does unasked what a finished program of the profile's
 * kind is expected to do. Every default is a field of the profile, which an
 * application copies and changes, a field of the description
 * (#tb_app_desc), or a setting. The runner hands the application every
 * primitive it opened (tb_app_window(), tb_app_renderer(), tb_app_gui(),
 * tb_app_loop(), tb_app_audio(), tb_app_jobs(), tb_app_screen() and the
 * rest), so that a caller drops down for one thing without giving up the
 * others.
 *
 * **The runner is three calls.** tb_app_run() is tb_app_open(), a loop of
 * tb_app_step() and tb_app_close(), and nothing more: a program that owns
 * its loop calls the three itself and keeps everything else.
 *
 * **Every default is replaced by itself** (the escape hatches). Each is a
 * field of #tb_app_desc, borrowed, with NULL or false for the runner's own:
 *
 * - **The loop**: tb_app_open(), tb_app_step() and tb_app_close() in place
 *   of tb_app_run().
 * - **The frame's timing**: `clock`, `tick_rate`, `max_frame_seconds`,
 *   `no_pacing`, `prompt_events`, and `tick_seconds` for a front without a window.
 * - **The input and the gamepads**: `input` or `no_input`, `gamepads` or
 *   `no_gamepads`.
 * - **Where resources are read from**: `vfs`, or `archive`.
 * - **The frame's drawing**: the `render` callback, with
 *   tb_app_begin_frame(), tb_app_draw_scene(), tb_app_draw_gui() and
 *   tb_app_end_frame() for the steps it keeps.
 * - **The allocator**: `allocator`.
 * - **Sound**: `audio` or `no_audio`.
 * - **The system's clipboard**: `no_clipboard`.
 * - **Stopping when the system asks**: `no_shutdown`.
 * - **The job scheduler**: `jobs` or `no_jobs`.
 * - **The renderer following `graphics.renderer`**: `no_renderer_switch`.
 * - **The command line's settings**: `no_arguments`.
 * - **Failures written to standard error**, and shown in a box where that is
 *   discarded: the `report` callback, or `no_message_box` for the box alone.
 *
 * **A module rides an application** without the application calling it:
 * tb_app_attach() gives the runner a module's own `frame`, `event`,
 * `draw_over_gui` and `stop`, which it calls in a documented order beside
 * the application's, as a game's menus, a console or an overlay needs.
 *
 * **Profiles.** A profile is a named set of defaults for one kind of
 * program:
 *
 * - **`desktop`**, a window: resizable; no design size, so a unit is a
 *   logical pixel; the pointer first.
 * - **`game`**, a window: borderless fullscreen; a design of 1920 by 1080,
 *   expanded; a gamepad or the keys first.
 * - **`web`**, a window in a browser: a design of 1280 by 720, expanded;
 *   the pointer first. A stub.
 * - **`mobile`**, a window on a phone: fullscreen; a design of 390 by 844
 *   points, not pixels, its width kept; portrait alone; touch first. A
 *   stub.
 * - **`console`**, no front: arguments, streams and an exit code.
 * - **`console_gui`**, a terminal's screen: cells; the keys first.
 *
 * Every profile with a window is dark until an application or its user
 * says otherwise.
 *
 * **Stubs.** No platform runs `web` or `mobile` yet. Their profiles are
 * real, and so is their policy, which is tested; running one is a "not
 * implemented" failure that tb_app_open() reports and returns, and
 * tb_app_profile_status() says beforehand. A stub may be **simulated**
 * (#tb_app_desc::simulate): run in a desktop window of its design's shape,
 * with its policy, so that its layout is made before its platform is.
 *
 * **The design resolution and orientation.** The profile's policy
 * (badger/viewport.h) says what design resolution the application is made
 * for and how it is fitted to a frame; its orientations say which shapes
 * of frame the design turns to (tb_viewport_policy_oriented()). The
 * primitive has no opinion; the profile is one.
 *
 * See docs/applications.md.
 *
 * @par Threading
 * Profiles and their registry: a profile is immutable, and reading one is
 * thread-safe; a registry is externally synchronized. The runner and the
 * application are stage-owned: tb_app_open(), tb_app_step() and
 * tb_app_close() are called on one thread, which for a window is the
 * window system's thread, and every function that takes a #tb_app is
 * called on that thread, but tb_app_post() and tb_app_wake(), which are
 * thread-safe.
 */
#ifndef TB_APP_H
#define TB_APP_H

#include "badger/allocator.h"
#include "badger/api.h"
#include "badger/engine_settings.h"
#include "badger/font_catalog.h"
#include "badger/game_loop.h"
#include "badger/gui.h"
#include "badger/renderer.h"
#include "badger/screen.h"
#include "badger/settings.h"
#include "badger/terminal.h"
#include "badger/viewport.h"
#include "badger/window.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

struct tb_audio;
struct tb_audio_options;
struct tb_jobs;
struct tb_save_games;
struct tb_save_games_options;
struct tb_vfs;
struct tb_vfs_archive;

/* ---------------------------------------------------------------------------
 * The primitive layer: profiles.
 * ------------------------------------------------------------------------- */

/** @brief Where a program of a profile meets its user. */
typedef enum tb_app_front
{
    TB_APP_FRONT_NONE,     /**< Nowhere but its streams: a command-line program, a daemon. */
    TB_APP_FRONT_WINDOW,   /**< A window, with a renderer, a GUI and a loop. */
    TB_APP_FRONT_TERMINAL, /**< A terminal's screen of cells: a console GUI. */
    TB_APP_FRONT_COUNT     /**< The number of fronts. */
} tb_app_front;

/** @brief Where a profile's programs run. */
typedef enum tb_app_host
{
    TB_APP_HOST_DESKTOP, /**< A desktop: Windows, macOS, Linux. */
    TB_APP_HOST_BROWSER, /**< A web browser's page. Not implemented. */
    TB_APP_HOST_MOBILE,  /**< A phone or a tablet. Not implemented. */
    TB_APP_HOST_COUNT    /**< The number of hosts. */
} tb_app_host;

/** @brief What a profile's interface expects in its user's hands first. */
typedef enum tb_app_input_kind
{
    TB_APP_INPUT_POINTER, /**< A mouse, then the keyboard: a desktop tool. */
    /** A gamepad or the keyboard alone, moving a focus: a game's menus. */
    TB_APP_INPUT_FOCUS,
    TB_APP_INPUT_TOUCH, /**< Fingers on the screen. */
    TB_APP_INPUT_KEYS,  /**< The keyboard, in a terminal. */
    TB_APP_INPUT_COUNT  /**< The number of inputs. */
} tb_app_input_kind;

/**
 * @brief What runs a front: the functions that open what a front needs,
 * step it and close it. Opaque. The engine has one for each #tb_app_front
 * (tb_app_front_window(), tb_app_front_terminal(), tb_app_front_none()),
 * each in a source of its own, and a profile names its own
 * (#tb_app_profile::driver): a program linked statically carries the
 * fronts its profiles name, and no other, so that a console program on the
 * runner holds no window, no renderer and no GUI.
 */
typedef struct tb_app_front_functions tb_app_front_functions;

/** @brief What runs a window: settings, a window, a renderer, a GUI, a
 * loop and sound.
 * @return A table with static storage duration; never NULL.
 * @par Threading Thread-safe. */
TB_API const tb_app_front_functions *tb_app_front_window(void);
/** @brief What runs a terminal's screen of cells.
 * @return A table with static storage duration; never NULL.
 * @par Threading Thread-safe. */
TB_API const tb_app_front_functions *tb_app_front_terminal(void);
/** @brief What runs a program with no front: its `main`, or its `tick`.
 * @return A table with static storage duration; never NULL.
 * @par Threading Thread-safe. */
TB_API const tb_app_front_functions *tb_app_front_none(void);

/**
 * @brief A profile: the defaults of one kind of program. Plain data, which
 * an application copies and changes to make its own:
 *
 * @code
 * tb_app_profile mine = *tb_app_profile_game();
 * mine.window_mode = TB_WINDOW_MODE_WINDOWED;
 * mine.policy.design_width = 1280;
 * mine.policy.design_height = 720;
 * @endcode
 */
typedef struct tb_app_profile
{
    const char *name;    /**< Unique in a registry: "desktop". Required. */
    const char *title;   /**< For a list of profiles: "Desktop application". */
    const char *summary; /**< A sentence on what it is for. */
    uint32_t version;    /**< Its own, for a file that names it. */
    tb_app_front front;  /**< Where its programs meet their users. */
    /** What runs `front`: tb_app_front_window(), tb_app_front_terminal() or
     * tb_app_front_none(), the one of its front. Required to run it; a copy
     * of an engine's profile has it already. */
    const tb_app_front_functions *driver;
    tb_app_host host; /**< Where its programs run. */
    /** For a window: the mode it opens in, which the player's settings
     * change after. */
    tb_window_mode window_mode;
    /** For a window: its windowed size, in logical units; 0 for the
     * settings' own. */
    uint32_t window_width;
    uint32_t window_height; /**< See `window_width`. */
    /** For a window: the design resolution and how it is fitted to a frame
     * (badger/viewport.h). */
    tb_viewport_policy policy;
    /** For a window: the #tb_orientation bits the design turns to; 0 is
     * #TB_ORIENTATION_ANY. */
    uint32_t orientations;
    tb_app_input_kind input; /**< What its interface expects first. */
    /** For a window: the look its GUI is drawn by, by name
     * (tb_gui_set_look()); NULL for #TB_GUI_DEFAULT_LOOK. */
    const char *look;
    tb_gui_appearance appearance; /**< For a window: light or dark. */
} tb_app_profile;

/** @brief The engine's profile of a desktop GUI application.
 * @return A profile with static storage duration; never NULL.
 * @par Threading Thread-safe. */
TB_API const tb_app_profile *tb_app_profile_desktop(void);
/** @brief The engine's profile of a video game.
 * @return A profile with static storage duration; never NULL.
 * @par Threading Thread-safe. */
TB_API const tb_app_profile *tb_app_profile_game(void);
/** @brief The engine's profile of a GUI in a browser: a stub.
 * @return A profile with static storage duration; never NULL.
 * @par Threading Thread-safe. */
TB_API const tb_app_profile *tb_app_profile_web(void);
/** @brief The engine's profile of a GUI on a phone or a tablet: a stub.
 * Its design is in points, 390 by 844, not in the screen's pixels, so that
 * a control's size in units is its size under a finger and the screen's
 * density is the viewport's scale.
 * @return A profile with static storage duration; never NULL.
 * @par Threading Thread-safe. */
TB_API const tb_app_profile *tb_app_profile_mobile(void);
/** @brief The engine's profile of a command-line program or a daemon.
 * @return A profile with static storage duration; never NULL.
 * @par Threading Thread-safe. */
TB_API const tb_app_profile *tb_app_profile_console(void);
/** @brief The engine's profile of a console GUI.
 * @return A profile with static storage duration; never NULL.
 * @par Threading Thread-safe. */
TB_API const tb_app_profile *tb_app_profile_console_gui(void);

/** @brief Whether a platform runs a profile's programs. */
typedef enum tb_app_profile_state
{
    TB_APP_PROFILE_IMPLEMENTED,    /**< It runs here. */
    TB_APP_PROFILE_NOT_IMPLEMENTED /**< It is a stub: nothing runs it yet. */
} tb_app_profile_state;

/**
 * @brief Whether this platform runs a profile's programs: those of a
 * desktop host, on the desktops the engine supports. A profile of a browser
 * or of a mobile device is a stub on every platform today.
 * @param profile Required.
 * @param[out] why Optional; receives, for a stub, a sentence that names
 * the profile and says what to do instead, terminated; empty otherwise.
 * @param capacity Bytes of `why`.
 * @return #TB_APP_PROFILE_IMPLEMENTED, or #TB_APP_PROFILE_NOT_IMPLEMENTED for
 * a stub.
 * @par Threading Thread-safe.
 */
TB_API tb_app_profile_state tb_app_profile_status(const tb_app_profile *profile, char *why,
                                                  size_t capacity);

/** @brief A front's name.
 * @param front Any value.
 * @return "none", "window" or "terminal", with static storage duration and
 * never NULL; "unknown" for another value.
 * @par Threading Thread-safe. */
TB_API const char *tb_app_front_name(tb_app_front front);

/** @brief A registry of profiles. Created by tb_app_profiles_create();
 * owned by the caller; released by tb_app_profiles_destroy(). */
typedef struct tb_app_profiles tb_app_profiles;

/**
 * @brief Make a registry that holds the engine's six profiles, in the
 * order of the table above.
 * @return The registry, the caller's, released by tb_app_profiles_destroy();
 * never NULL.
 * @par Errors Running out of memory ends the process.
 * @par Threading Thread-safe; each call makes its own.
 */
TB_API tb_app_profiles *tb_app_profiles_create(void);

/** @brief Release a registry. The profiles added to it are borrowed and
 * are not released.
 * @param profiles The registry; NULL is ignored.
 * @par Threading Externally synchronized. */
TB_API void tb_app_profiles_destroy(tb_app_profiles *profiles);

/**
 * @brief Add a profile, so that it is found by its name: a project's own,
 * or a native module's.
 * @param profiles Required.
 * @param profile Required, with a name; borrowed for the registry's life.
 * @return false when another of its name is registered.
 * @par Threading Externally synchronized.
 */
TB_API bool tb_app_profiles_add(tb_app_profiles *profiles, const tb_app_profile *profile);

/**
 * @brief Remove a profile by its name: what a native module does when it is
 * unloaded. The engine's own may be removed too.
 * @param profiles Required. @param name Required.
 * @return false when none has the name.
 * @par Threading Externally synchronized.
 */
TB_API bool tb_app_profiles_remove(tb_app_profiles *profiles, const char *name);

/** @brief A registered profile, by name.
 * @param profiles Required. @param name Required.
 * @return The profile as it was added: the engine's static one, or the
 * caller's, borrowed while it is registered; NULL when none has the name.
 * @par Threading Externally synchronized. */
TB_API const tb_app_profile *tb_app_profiles_find(const tb_app_profiles *profiles,
                                                  const char *name);

/** @brief How many profiles are registered.
 * @param profiles Required. @return The count.
 * @par Threading Externally synchronized. */
TB_API size_t tb_app_profiles_count(const tb_app_profiles *profiles);

/** @brief A registered profile, by index, in the order registered.
 * @param profiles Required. @param index From 0.
 * @return The profile, as tb_app_profiles_find() gives it; NULL past the
 * end. @par Threading Externally synchronized. */
TB_API const tb_app_profile *tb_app_profiles_at(const tb_app_profiles *profiles, size_t index);

/* ---------------------------------------------------------------------------
 * The productivity layer: the runner.
 * ------------------------------------------------------------------------- */

/** @brief An application being run. Made by tb_app_open() and released by
 * tb_app_close(), or both by tb_app_run(); its callbacks are given it. */
typedef struct tb_app tb_app;

/** @brief What tb_app_run() returns for a profile that nothing runs yet. */
#define TB_APP_EXIT_NOT_IMPLEMENTED 3

/** @brief What the runner came to: what could not be opened, or what went
 * wrong while the application ran. */
typedef enum tb_app_result
{
    TB_APP_OK, /**< Done. */
    /** The description cannot be run: its profile names no driver, or one
     * of another front; or an argument gives a setting a value it
     * refuses. */
    TB_APP_INVALID,
    TB_APP_NOT_IMPLEMENTED, /**< No platform runs the profile yet: a stub. */
    TB_APP_NO_WINDOW,       /**< The window system or the window could not be opened. */
    TB_APP_NO_RENDERER,     /**< No renderer could be made for the window. */
    TB_APP_NO_TERMINAL,     /**< The terminal or its screen could not be opened. */
    /** The description's sound options ask for a device, and there is none. */
    TB_APP_NO_SOUND,
    TB_APP_START_REFUSED, /**< The application's `start` returned false. */
    /** While running: the graphics device was lost, and could not be
     * recovered. The run ends. */
    TB_APP_DEVICE_LOST,
    /** While running: the terminal could not be read or written. The run
     * ends. */
    TB_APP_TERMINAL_FAILED,
    /** While running: the renderer could not be switched to the backend
     * `graphics.renderer` names. The run goes on, on the backend it had. */
    TB_APP_SWITCH_REFUSED,
    /** The requests to stop could not be heard (badger/shutdown.h). The
     * run goes on, and the system ends it as it would any program. */
    TB_APP_NO_SHUTDOWN,
    /** The saved games the description asks for could not be opened: their
     * format is not registered, or their directory cannot be made. */
    TB_APP_NO_SAVES
} tb_app_result;

/** @brief Name a result, for a log or a message: "no window".
 * @param result Any value; one that is no result is "unknown result".
 * @return A string with static storage duration; never NULL.
 * @par Threading Thread-safe. */
TB_API const char *tb_app_result_name(tb_app_result result);

/** @brief Bytes of a report's message, its NUL included. */
#define TB_APP_MESSAGE_CAPACITY 320

/** @brief What the runner reports: a failure, why, and the exit status it
 * stands for. Zero-initialized, it reports nothing. */
typedef struct tb_app_report
{
    tb_app_result result; /**< What failed; #TB_APP_OK when nothing did. */
    /** The exit status the failure gives the run: 1, or
     * #TB_APP_EXIT_NOT_IMPLEMENTED; 0 for a failure the run goes on from. */
    int status;
    /** What could not be done and why, in UTF-8, NUL-terminated: "no
     * renderer: D3D12 is unavailable"; "" when nothing failed. */
    char message[TB_APP_MESSAGE_CAPACITY];
} tb_app_report;

/**
 * @brief What the runner calls. Each is optional, and each is given
 * `user`. Which are called depends on the profile's front.
 */
typedef struct tb_app_callbacks
{
    /** Every front: once everything is open, before the first step. A
     * window's GUI is built here (tb_app_gui()). False stops the run with
     * #TB_APP_START_REFUSED. */
    bool (*start)(tb_app *app, void *user);
    /** A window: one fixed step of the simulation, `engine.tick_rate` of
     * them a second. A terminal, and a program with no front and no
     * `main`: once every `tick_seconds`, a timer. */
    void (*tick)(tb_app *app, const tb_game_time *time, void *user);
    /** A window: once a frame, before the GUI's update and before anything
     * is drawn. */
    void (*frame)(tb_app *app, const tb_game_time *time, void *user);
    /** A window: between the renderer's begin and end, before the GUI is
     * drawn over it: meshes and the canvas. Called by
     * tb_app_draw_scene(). */
    void (*draw)(tb_app *app, const tb_game_time *time, void *user);
    /** A window: draw the frame, in place of the runner, which calls
     * tb_app_draw_frame() without it. A replacement calls the steps it
     * keeps, in the order it wants: tb_app_begin_frame(),
     * tb_app_draw_scene(), tb_app_draw_gui() and tb_app_end_frame(); or
     * none of them, and draws with tb_app_renderer() itself. */
    void (*render)(tb_app *app, const tb_game_time *time, void *user);
    /** A window: an event, after the GUI was fed it. True takes it, so
     * that the loop does not act on it. */
    bool (*event)(tb_app *app, const tb_window_event *event, void *user);
    /** A window: the player asked to close it, or the system asked the
     * program to stop. False keeps it open; NULL closes it. */
    bool (*closing)(tb_app *app, void *user);
    /** A window: a gamepad came or went, after the loop gave it to a
     * player or took it from one (#tb_game_loop_callbacks::gamepad). */
    void (*gamepad)(tb_app *app, const tb_game_gamepad_event *event, void *user);
    /** A terminal: an event, after the runner resized its screen for one
     * that says the terminal's size changed. */
    void (*terminal_event)(tb_app *app, const tb_terminal_event *event, void *user);
    /** A terminal: draw the screen, before each flush. */
    void (*terminal_draw)(tb_app *app, tb_screen *screen, void *user);
    /** No front: the program. Its return is the run's status. With it,
     * `tick` is not called: the program is its `main`. */
    int (*main)(tb_app *app, int count, char **values, void *user);
    /** Every front: before anything is closed, when start was called and
     * returned true. */
    void (*stop)(tb_app *app, void *user);
    /** Every front: a failure, as it happens: one that ends the run, or
     * one the run goes on from (#TB_APP_SWITCH_REFUSED). The report is
     * borrowed for the call, and the application is given as far as it is
     * open: for a failure to open, only tb_app_name() and
     * tb_app_profile_of() are asked of it. NULL writes "<name>: error:
     * <message>" to standard error, and "<name>: warning: <message>" for a
     * failure the run goes on from, and no box is shown with one of the
     * caller's (`no_message_box`). tb_app_open() and tb_app_close() give
     * the same report to their callers. */
    void (*report)(tb_app *app, const tb_app_report *report, void *user);
    void *user; /**< Given to each. */
} tb_app_callbacks;

/**
 * @brief An application to run. Zero-initialize, then set what differs.
 *
 * Every pointer is borrowed until tb_app_close() returns, the strings
 * included. The structure itself is copied by tb_app_open().
 */
typedef struct tb_app_desc
{
    /** Its name: its window's title, and what begins each line the runner
     * writes. Required. */
    const char *name;
    /** Its version, "1.2.0"; NULL for none. With one, tb_app_run() answers a
     * command line of `--version` alone with the name and the version, and opens
     * nothing. */
    const char *version;
    /** Its profile; required. Copied: an application changes a copy of a
     * profile to change a default. */
    const tb_app_profile *profile;
    tb_app_callbacks callbacks; /**< What the runner calls. */
    /** A design resolution in place of the profile's, in units; 0 by 0
     * for the profile's. */
    uint32_t design_width;
    uint32_t design_height; /**< See `design_width`. */
    /** The #tb_orientation bits permitted, in place of the profile's; 0
     * for the profile's. */
    uint32_t orientations;
    /** A look in place of the profile's, by name; NULL for the profile's. */
    const char *look;
    /** Run a profile no platform runs yet in a desktop window of its
     * design's shape, with its policy. Nothing else is simulated: no
     * touch, no browser. */
    bool simulate;
    /** A window: stop after this many frames; a terminal: after this many
     * draws; no front: after this many ticks; 0 to run until asked to
     * stop. For tests. */
    uint64_t frames;
    /** A window: the graphics backend, by `graphics.renderer`'s names, set
     * as a command line would, and refused as one would be where it names
     * none; NULL for the settings' own. "null" draws
     * nothing and opens the sound offline, so that nothing is heard: for
     * tests. */
    const char *renderer;
    /** A window: settings of the caller's, with the engine's in `engine`;
     * NULL for the runner's own. The profile's defaults are set at the
     * default file's layer where that layer says nothing, so that a
     * player's file and a command line come before them. */
    tb_settings *settings;
    const tb_engine_settings *engine; /**< With `settings`; required with it. */
    /** A terminal: one of the caller's, a virtual one in tests; NULL for
     * the process's own. Left open. */
    tb_terminal *terminal;
    /** The command line: how many arguments, the program's name first. */
    int argument_count;
    /** The command line's arguments. No front: given to `main`. A window:
     * each `--NAME=VALUE` that names a setting sets it at the command
     * line's layer, as a player starts a game with `--renderer=vulkan` or
     * `--display.window_mode=windowed`; `--renderer` and `--frames` stand
     * for `graphics.renderer` and `developer.frame_count`. A value its
     * setting refuses fails the open with #TB_APP_INVALID. Every other
     * argument is the application's own. */
    char **arguments;
    /** A window: set no setting from the arguments. */
    bool no_arguments;

    /** Every front: the clock the run is timed by: a test's, or a replay's,
     * that runs faster than real time; NULL for the platform's. With one,
     * the runner waits only through it: tb_app_wake() does not end a wait
     * of a clock that is not the platform's. */
    const tb_game_clock *clock;
    /** A window: ticks a second, in place of the `engine.tick_rate`
     * setting; 0 for the setting's. */
    uint32_t tick_rate;
    /** A window: the most seconds a frame counts for, in place of the
     * `engine.max_frame_time` setting; 0 for the setting's. */
    double max_frame_seconds;
    /** A window: never wait between frames, whatever `display.frame_limit`
     * says: for a program that paces its own loop of tb_app_step(). */
    bool no_pacing;
    /** A window: take its events as they come, between frames too
     * (#tb_game_loop_options::prompt_events), so that a key is answered
     * without waiting for a frame. */
    bool prompt_events;
    /** A terminal, and no front: seconds from one `tick` to the next; 0
     * for 1. A tick that comes late is not made up for: the next is a
     * whole period after it. */
    double tick_seconds;

    /** A window: an input of the caller's, which the loop feeds and ticks
     * in place of one of its own (#tb_game_loop_options::input); NULL for
     * the loop's own, with the engine's `ui` actions. */
    tb_input *input;
    /** A window: no input at all; tb_app_input() is NULL, and no gamepad
     * walks the GUI. */
    bool no_input;
    /** A window: gamepads of the caller's, which the loop polls in place
     * of the platform's; NULL for the platform's. */
    tb_gamepad_system *gamepads;
    bool no_gamepads; /**< A window: no gamepads; tb_app_gamepads() is NULL. */

    /** A VFS of the caller's, in place of the runner's own: a window's
     * shader libraries (`Shaders/<backend>.tbsl`) and its sounds are read
     * through it, and tb_app_vfs() hands it out for the application's
     * layouts, themes and whatever else it loads. NULL for the runner's
     * own, of a window alone: the executable's directory, or a macOS
     * bundle's `Resources`, mounted at the root. */
    struct tb_vfs *vfs;
    /** A window: files the program carries inside it (badger/vfs.h), which
     * the runner mounts at the root of its own VFS, over the executable's
     * directory: a program with its shader libraries and its data here runs
     * with no file beside it. Borrowed until tb_app_close(). NULL for none,
     * and required to be NULL with `vfs`, whose caller mounts what it
     * wishes. One that cannot be read ends the start, #TB_APP_INVALID. */
    const struct tb_vfs_archive *archive;
    /** An allocator, given to everything the runner makes that takes one:
     * the application itself, its VFS, its font catalog, its settings'
     * path and what is posted to it. Copied; NULL for the heap. */
    const tb_allocator *allocator;

    /** A window: how the sound is opened (tb_audio_open()), in place of
     * the runner's own options: the default device, the engine's settings
     * for its volumes, the runner's scheduler for its music, and files
     * read through tb_app_vfs(). With renderer "null" the sound is opened
     * offline whatever these say. Borrowed for tb_app_open(). */
    const struct tb_audio_options *audio;
    bool no_audio; /**< A window: open no sound; tb_app_audio() is NULL. */
    /** A window: open the game's saved games (tb_save_games_open(),
     * badger/save.h) with these options, and hand them out by
     * tb_app_saves(); NULL, the default, for none: a game's format must be
     * registered before its saves can be opened, which only the game can
     * do. Where the options name no directory and no application, the saves
     * are the application's own, under its name; where they name no
     * scheduler, saves begun in the background run on the runner's.
     * Borrowed for tb_app_open(), but for what tb_save_games_open() says it
     * keeps: the registry, and a storage's context. */
    const struct tb_save_games_options *saves;
    /** A window: leave the GUI its own clipboard, in place of the
     * system's (tb_gui_use_system_clipboard()). */
    bool no_clipboard;
    /** Every front: do not ask to be told of requests to stop
     * (badger/shutdown.h): an interrupt ends the process where it stands,
     * as it does without the runner, unless the application holds the
     * interface itself. A program that is its `main` is never asked for:
     * the runner has no step between which to follow a request. */
    bool no_shutdown;
    /** Every front: a scheduler of the caller's (badger/jobs.h), handed
     * out by tb_app_jobs() and given to the sound for its music, in place
     * of one the runner makes: at tb_app_open() for a window, and at the
     * first tb_app_jobs() for the other fronts. */
    struct tb_jobs *jobs;
    /** Every front: no scheduler; tb_app_jobs() is NULL, and music is
     * decoded in the frame. */
    bool no_jobs;
    /** A window: keep the renderer on the backend it was opened with,
     * whatever `graphics.renderer` comes to say. */
    bool no_renderer_switch;
    /** A window: begin with the graphics preset for the device's GPU
     * (tb_graphics_preset_for_device()), until the player chooses. For a game
     * that is heavy to draw: a preset holds a rate below most displays', which
     * a tool or a light game has no use for, so it is asked for. */
    bool device_preset;
    /** A window: never show a box for a failure that ends the run. Without it,
     * and with no `report` callback and no `frames`, one is shown once
     * everything is closed, where nothing can read standard output or error
     * (tb_message_box_tell_failure()), and waits for its user. */
    bool no_message_box;
} tb_app_desc;

/**
 * @brief Open an application: what its profile's front needs, and what a
 * finished program of its kind has, then call its `start`. The first of
 * the three calls tb_app_run() is made of, for a program that owns its
 * loop:
 *
 * @code
 * tb_app *app = NULL;
 * tb_app_report report = {0};
 * if (tb_app_open(&desc, &app, &report) != TB_APP_OK)
 * {
 *     return report.status;
 * }
 * while (tb_app_step(app))
 * {
 *     ...whatever else the program does between steps...
 * }
 * return tb_app_close(app, NULL);
 * @endcode
 *
 * - **A window.** The settings, with the profile's defaults; the window
 *   system and a window in the profile's mode; the VFS; a renderer; the
 *   font catalog; a GUI in the profile's look and appearance, with the
 *   system's clipboard; a job scheduler; the sound, which follows the
 *   settings' volumes; the saved games, when the description asks for
 *   them; and a game loop, with its input and its gamepads.
 * - **A terminal.** The terminal, raw, and a screen of its size.
 * - **None.** Nothing.
 *
 * On every front the runner asks to be told of requests to stop
 * (tb_shutdown_acquire()), and follows them at each step. A program that
 * is its `main` is the exception: its whole run is one step, so an
 * interrupt ends it as it would without the runner, unless its `main`
 * holds the interface itself.
 *
 * A profile that nothing runs yet (tb_app_profile_status()) is refused,
 * unless `simulate` is set, with #TB_APP_NOT_IMPLEMENTED and a message
 * that names the interface, the function, the profile and what to do
 * instead.
 *
 * @param desc Required, with a name and a profile. Copied; what it points
 * to is borrowed until tb_app_close() returns.
 * @param[out] app Required; the application on #TB_APP_OK, for
 * tb_app_step() and tb_app_close(); NULL otherwise, with everything that
 * was opened closed again.
 * @param[out] report Optional; what failed and why, and the exit status a
 * program should end with; #TB_APP_OK and "" on success.
 * @return #TB_APP_OK; #TB_APP_INVALID for a profile without the driver of
 * its front, and for an argument that gives a setting a value it refuses;
 * #TB_APP_NOT_IMPLEMENTED for a stub; #TB_APP_NO_WINDOW,
 * #TB_APP_NO_RENDERER, #TB_APP_NO_TERMINAL, #TB_APP_NO_SOUND or
 * #TB_APP_NO_SAVES for what could not be opened; #TB_APP_START_REFUSED when
 * `start` returned false.
 * Every failure is also given to the `report` callback, or written to
 * standard error without one.
 * @par Threading Stage-owned: for a window, the thread that calls it is
 * the window system's, the process's main thread, and tb_app_step() and
 * tb_app_close() are called on it too.
 */
TB_API tb_app_result tb_app_open(const tb_app_desc *desc, tb_app **app, tb_app_report *report);

/**
 * @brief Run one step of an application, and say whether it goes on.
 *
 * - **A window:** one frame, tb_game_loop_step() of its loop: the window's
 *   events, fed to the GUI and given to `event`; the gamepads; the settings
 *   that changed, the renderer's backend among them; the ticks that are
 *   due; `frame`; the GUI's and the sound's update; the frame's drawing;
 *   and the wait the frame limit asks for.
 * - **A terminal:** `terminal_draw` and a flush; then a wait for an event,
 *   for the next tick or for tb_app_wake(), whichever is first; then
 *   `terminal_event` for an event, and `tick` when one is due.
 * - **None:** `main`, once, after which the run is over; or, without one,
 *   a wait for the next tick or for tb_app_wake(), then `tick` when it is
 *   due. Without a `main` and without a `tick` there is nothing to do, and
 *   the run is over.
 *
 * On every front the step runs what tb_app_post() queued, and follows a
 * request to stop: a window is asked to close, through `closing`, as when
 * its player closes it; a terminal's and a frontless program's run ends,
 * with the status it has.
 *
 * @param app Required; open.
 * @return Whether the application goes on: false once it quit
 * (tb_app_quit()), was closed, was asked to stop, ran its frames, or
 * failed, after which only tb_app_close() is called.
 * @par Threading Stage-owned: the thread of tb_app_open().
 */
TB_API bool tb_app_step(tb_app *app);

/**
 * @brief Close an application: call the `stop` of what is attached to it,
 * the last attached first, then its own `stop`; close the sound and the
 * saved games; finish the jobs of the runner's own scheduler and run what
 * was posted and not yet run; then close everything else tb_app_open()
 * opened, put a terminal back as it was, and release the application.
 * @param app The application, or NULL to do nothing and return 0. Not
 * valid afterwards, nor is anything it handed out.
 * @param[out] report Optional; the failure that ended the run
 * (#TB_APP_DEVICE_LOST, #TB_APP_TERMINAL_FAILED), or #TB_APP_OK and "".
 * @return The exit status: the one given to tb_app_quit(), or `main`'s; 0
 * when the application ran and was closed; 1 when it failed.
 * @par Threading Stage-owned: the thread of tb_app_open().
 */
TB_API int tb_app_close(tb_app *app, tb_app_report *report);

/**
 * @brief Run an application: tb_app_open(), tb_app_step() until it says
 * to stop, and tb_app_close(); exactly those, and nothing else.
 * @param desc Required, with a name and a profile.
 * @param[out] report Optional; what failed and why: what could not be
 * opened, or what ended the run; #TB_APP_OK and "" when nothing did.
 * @return The exit status: the one given to tb_app_quit(), or `main`'s; 0
 * when the application ran and was closed; 1 when something it needs could
 * not be opened, `start` returned false, or the run failed;
 * #TB_APP_EXIT_NOT_IMPLEMENTED for a stub.
 * @par Threading Stage-owned: for a window, the thread that calls it is
 * the window system's, the process's main thread.
 */
TB_API int tb_app_run(const tb_app_desc *desc, tb_app_report *report);

/* ---------------------------------------------------------------------------
 * What the runner opened: every primitive beneath it.
 * ------------------------------------------------------------------------- */

/**
 * @brief The application's profile, with the description's changes: the
 * runner's copy.
 * @param app Required; open.
 * @return The application's copy, valid until tb_app_close(); never NULL.
 * @par Threading Stage-owned.
 */
TB_API const tb_app_profile *tb_app_profile_of(const tb_app *app);

/**
 * @brief The application's name.
 * @param app Required; open.
 * @return The description's `name`, borrowed as the description is, until
 * tb_app_close() returns; never NULL.
 * @par Threading Stage-owned.
 */
TB_API const char *tb_app_name(const tb_app *app);

/**
 * @brief Its window.
 * @param app Required; open.
 * @return The runner's, closed by tb_app_close(); NULL without a window.
 * @par Threading Stage-owned.
 */
TB_API tb_window *tb_app_window(tb_app *app);

/**
 * @brief Its window system.
 * @param app Required; open.
 * @return The runner's, closed by tb_app_close(); NULL without a window.
 * @par Threading Stage-owned.
 */
TB_API tb_window_system *tb_app_window_system(tb_app *app);

/**
 * @brief Its renderer.
 * @param app Required; open.
 * @return The runner's, destroyed by tb_app_close(); NULL without a window.
 * @par Threading Stage-owned.
 */
TB_API tb_renderer *tb_app_renderer(tb_app *app);

/**
 * @brief Its GUI.
 * @param app Required; open.
 * @return The runner's, destroyed by tb_app_close(); NULL without a window,
 * and in a build of the engine that carries no fonts.
 * @par Threading Stage-owned.
 */
TB_API tb_gui *tb_app_gui(tb_app *app);

/**
 * @brief Its game loop.
 * @param app Required; open.
 * @return The runner's, destroyed by tb_app_close(); NULL without a window.
 * @par Threading Stage-owned.
 */
TB_API tb_game_loop *tb_app_loop(tb_app *app);

/**
 * @brief Its input.
 * @param app Required; open.
 * @return The description's, borrowed, or the loop's own, valid until
 * tb_app_close(); NULL without a window, and with `no_input`.
 * @par Threading Stage-owned.
 */
TB_API tb_input *tb_app_input(tb_app *app);

/**
 * @brief Its gamepads.
 * @param app Required; open.
 * @return The description's, borrowed, or the platform's that the loop
 * opened, valid until tb_app_close(); NULL without a window, with
 * `no_gamepads`, and where the platform has none.
 * @par Threading Stage-owned.
 */
TB_API tb_gamepad_system *tb_app_gamepads(tb_app *app);

/**
 * @brief Its settings.
 * @param app Required; open.
 * @return The description's, borrowed, or the runner's own, valid until
 * tb_app_close(); NULL without a window.
 * @par Threading Stage-owned.
 */
TB_API tb_settings *tb_app_settings(tb_app *app);

/**
 * @brief The engine's settings, by field.
 * @param app Required; open.
 * @return The description's, borrowed, or the runner's own, valid until
 * tb_app_close(); NULL without a window.
 * @par Threading Stage-owned.
 */
TB_API const tb_engine_settings *tb_app_engine_settings(const tb_app *app);

/**
 * @brief Its font catalog.
 * @param app Required; open.
 * @return The runner's, destroyed by tb_app_close(); NULL without a window.
 * @par Threading Stage-owned.
 */
TB_API tb_font_catalog *tb_app_fonts(tb_app *app);

/**
 * @brief Its terminal.
 * @param app Required; open.
 * @return The description's, borrowed, or the process's own that the runner
 * opened and closes; NULL but for a terminal's front.
 * @par Threading Stage-owned.
 */
TB_API tb_terminal *tb_app_terminal(tb_app *app);

/**
 * @brief Its screen.
 * @param app Required; open.
 * @return The runner's, destroyed by tb_app_close(); NULL but for a
 * terminal's front.
 * @par Threading Stage-owned.
 */
TB_API tb_screen *tb_app_screen(tb_app *app);

/**
 * @brief Where the application's resources are read from: the
 * description's VFS, or the runner's own of a window, with the
 * executable's directory (a macOS bundle's `Resources`) mounted at its
 * root. An application mounts its own sources on it (badger/vfs.h), and
 * reads its layouts and themes through it (tb_gui_load_file()).
 * @return The VFS; NULL for a terminal's front or none, unless the
 * description gave one. The runner's own lasts until tb_app_close().
 * @param app Required; open.
 * @par Threading Stage-owned.
 */
TB_API struct tb_vfs *tb_app_vfs(tb_app *app);

/**
 * @brief The application's sound (badger/audio.h): tb_audio_play() and
 * tb_audio_play_music() on it are heard, at the settings' volumes. The
 * runner updates it each frame, tells it the window's focus, holds it
 * while the loop is paused, and closes it.
 * @return The facade; NULL without a window, and with `no_audio`. The
 * runner's, valid until tb_app_close(), and not closed by the caller.
 * @param app Required; open.
 * @par Threading Stage-owned.
 */
TB_API struct tb_audio *tb_app_audio(tb_app *app);

/**
 * @brief The application's job scheduler (badger/jobs.h), for work off the
 * application's thread; a job gives its result back with tb_app_post().
 * For a terminal's front and none, the first call starts it.
 * @return The scheduler: the description's, or the runner's own, which
 * tb_app_close() destroys once its jobs have finished; NULL with
 * `no_jobs`.
 * @param app Required; open.
 * @par Threading Stage-owned.
 */
TB_API struct tb_jobs *tb_app_jobs(tb_app *app);

/**
 * @brief The application's saved games (badger/save.h), opened when the
 * description asked for them (#tb_app_desc::saves).
 * @return The saves; NULL without a window, and when the description
 * asked for none. The runner's, valid until tb_app_close(), which finishes
 * the writes under way and closes them; not closed by the caller.
 * @param app Required; open.
 * @par Threading Stage-owned.
 */
TB_API struct tb_save_games *tb_app_saves(tb_app *app);

/**
 * @brief The allocator the runner allocates with: the description's, or
 * the heap.
 * @param app Required; open.
 * @return The runner's copy, valid until tb_app_close(); never NULL.
 * @par Threading Stage-owned.
 */
TB_API const tb_allocator *tb_app_allocator(const tb_app *app);

/**
 * @brief The last failure the runner met, as its `report` callback was
 * told: one the run went on from, or the one that ends it.
 * @param app Required; open.
 * @param[out] report Required; #TB_APP_OK and "" when nothing has failed.
 * @par Threading Stage-owned.
 */
TB_API void tb_app_last_report(const tb_app *app, tb_app_report *report);

/* ---------------------------------------------------------------------------
 * Work from other threads.
 * ------------------------------------------------------------------------- */

/** @brief A function posted to an application: called once, on the
 * application's thread, with what was posted with it. */
typedef void tb_app_post_function(tb_app *app, void *user);

/**
 * @brief Have a function called on the application's thread, at its next
 * step: how a job's result reaches the GUI. The functions are called in
 * the order posted, and a wait the application is in is ended
 * (tb_app_wake()). A function posted after the last step is called by
 * tb_app_close(), after `stop`, while what the runner opened is still
 * open.
 * @param app Required; open: the caller sees to it that the application
 * is not closed during the call, as it is for a job of tb_app_jobs().
 * @param function Required. @param user Given to it; borrowed until the
 * function has been called.
 * @par Errors Running out of memory ends the process.
 * @par Threading Thread-safe.
 */
TB_API void tb_app_post(tb_app *app, tb_app_post_function *function, void *user);

/**
 * @brief End the wait an application's step is in, or the next it would
 * begin: a terminal's wait for an event, a frontless program's wait for
 * its tick. The step returns, having called no `tick` that is not due. A
 * window does not wait for events, and wakes its window system all the
 * same (tb_window_system_wake()).
 * @param app Required; open, as for tb_app_post().
 * @par Threading Thread-safe.
 */
TB_API void tb_app_wake(tb_app *app);

/* ---------------------------------------------------------------------------
 * Attachments: a module that rides an application.
 * ------------------------------------------------------------------------- */

/**
 * @brief What a module that rides an application is called with: a game's
 * menus, a console, an overlay. Each function is optional, and each is
 * given `user`. Zero-initialize, then set what the module has.
 *
 * **The order.** Attachments are called in the order they were attached,
 * and before the application's own callback of the same kind:
 *
 * - `frame`: once a frame, after the settings that changed were applied
 *   and before the application's `frame`, so before the GUI's update and
 *   the drawing.
 * - `event`: for each window event, before the GUI is fed it and before
 *   the application's `event`. The first that returns true takes the
 *   event: no later attachment, nor the GUI, nor the application, nor the
 *   loop acts on it. The loop's input has seen it already.
 * - `draw_over_gui`: in tb_app_draw_gui(), after the GUI is drawn, and
 *   where there is no GUI: what a later attachment draws is over what an
 *   earlier one drew. A `render` callback that leaves the GUI's step out
 *   leaves these out with it.
 * - `stop`: when the application is closed, or its `start` refused, before
 *   the application's own `stop`, the last attached first, while
 *   everything the runner opened is still open. Called once; an
 *   attachment detached before then is not told.
 *
 * `frame`, `event` and `draw_over_gui` are a window's; `stop` is called on
 * every front.
 */
typedef struct tb_app_attachment
{
    /** A window: once a frame, before the application's `frame`. */
    void (*frame)(tb_app *app, const tb_game_time *time, void *user);
    /** A window: an event, before the GUI and the application. True takes
     * it from them, and from the loop. */
    bool (*event)(tb_app *app, const tb_window_event *event, void *user);
    /** A window: draw over the GUI, in a frame begun. */
    void (*draw_over_gui)(tb_app *app, void *user);
    /** Every front: the application is stopping. */
    void (*stop)(tb_app *app, void *user);
    void *user; /**< Given to each. */
} tb_app_attachment;

/** @brief An attachment of an application, for tb_app_detach(). Its `id`
 * is never 0 for one that was made: a zeroed one names none. */
typedef struct tb_app_attached
{
    uint64_t id; /**< Which attachment; private. */
} tb_app_attached;

/**
 * @brief Attach a module to an application: from now on its functions are
 * called beside the application's own, in the order #tb_app_attachment
 * says, without the application calling the module itself. The
 * productivity layer of composing a program from modules; its counterpart
 * is the application's own callbacks (#tb_app_callbacks), from which a
 * program calls a module by hand.
 *
 * An attachment made while the runner is calling its attachments is not
 * called in that call: it is first called in the next.
 * @param app Required; open.
 * @param attachment Required; copied. What `user` points to is borrowed
 * until the attachment's `stop` returns, or it is detached.
 * @return Its handle, for tb_app_detach(); never a zeroed one.
 * @par Errors Running out of memory ends the process.
 * @par Threading Stage-owned.
 */
TB_API tb_app_attached tb_app_attach(tb_app *app, const tb_app_attachment *attachment);

/**
 * @brief Detach a module: none of its functions is called again, its
 * `stop` included. It may be called from one of the attachment's own
 * functions, and from another's.
 * @param app Required; open. @param attached A handle of tb_app_attach().
 * @return false, with nothing changed, for a handle that names no
 * attachment of the application: a zeroed one, or one detached or stopped
 * already.
 * @par Threading Stage-owned.
 */
TB_API bool tb_app_detach(tb_app *app, tb_app_attached attached);

/* ---------------------------------------------------------------------------
 * The frame, a step at a time: what the `render` callback is made of.
 * ------------------------------------------------------------------------- */

/**
 * @brief Draw a frame as the runner does without a `render` callback:
 * tb_app_begin_frame(), tb_app_draw_scene(), tb_app_draw_gui() and
 * tb_app_end_frame().
 * @param app Required; with a window. @param time The frame's, as `render`
 * was given it; required.
 * @par Threading Stage-owned: from the `render` callback.
 */
TB_API void tb_app_draw_frame(tb_app *app, const tb_game_time *time);

/**
 * @brief Begin the renderer's frame (tb_renderer_begin_frame()) from the
 * application's camera, over its clear color. A device that was lost is
 * recovered, or the run is ended with #TB_APP_DEVICE_LOST.
 * @param app Required; with a window.
 * @return false when no frame can be drawn now: the window shows nothing,
 * or the device was lost. Nothing is then drawn, and
 * tb_app_end_frame() is not called.
 * @par Threading Stage-owned: from the `render` callback.
 */
TB_API bool tb_app_begin_frame(tb_app *app);

/**
 * @brief Draw the application's scene: call its `draw` callback, if it has
 * one.
 * @param app Required; with a window, in a frame begun.
 * @param time The frame's; required.
 * @par Threading Stage-owned: from the `render` callback.
 */
TB_API void tb_app_draw_scene(tb_app *app, const tb_game_time *time);

/**
 * @brief Draw the GUI over what the frame holds (tb_gui_draw()), give
 * the window the cursor the GUI asks for, and then call the
 * `draw_over_gui` of what is attached to the application
 * (tb_app_attach()). Without a GUI, only the last.
 * @param app Required; with a window, in a frame begun.
 * @par Threading Stage-owned: from the `render` callback.
 */
TB_API void tb_app_draw_gui(tb_app *app);

/**
 * @brief End the renderer's frame and present it
 * (tb_renderer_end_frame()). A device that was lost is recovered, or the
 * run is ended with #TB_APP_DEVICE_LOST.
 * @param app Required; with a window, in a frame begun.
 * @par Threading Stage-owned: from the `render` callback.
 */
TB_API void tb_app_end_frame(tb_app *app);

/* ---------------------------------------------------------------------------
 * What an application sets.
 * ------------------------------------------------------------------------- */

/**
 * @brief The camera the 3D scene is drawn from, from the next frame on. An
 * application begins with a perspective camera at the origin.
 * @param app Required; open, with a window.
 * @param camera Required; copied.
 * @par Threading Stage-owned.
 */
TB_API void tb_app_set_camera(tb_app *app, const tb_camera *camera);

/** @brief The color behind everything in the viewport, from the next frame
 * on: a color of the scene, which the renderer's output transform changes
 * as it changes the sky (tb_renderer_display_clear() gives the one that
 * shows as a color wanted). An application begins with its look's window
 * color, shown on the screen exactly as the GUI's colors are.
 * @param app Required; open. @param color Red, green, blue and alpha, each
 * from 0 to 1.
 * @par Threading Stage-owned. */
TB_API void tb_app_set_clear(tb_app *app, tb_vec4 color);

/**
 * @brief Stop the run after the step being run: tb_app_step() returns
 * false, and tb_app_close() returns `status`.
 * @param app Required; open. @param status The process's exit status: 0
 * for success.
 * @par Threading Stage-owned.
 */
TB_API void tb_app_quit(tb_app *app, int status);

/**
 * @brief Draw the GUI by a look, in an appearance, from now on, and keep
 * the choice in the `interface.look` and `interface.appearance` settings,
 * as a player's.
 * @param app Required; open.
 * @param name A look registered with the GUI (tb_gui_register_look()).
 * @param appearance Light or dark.
 * @return false, with nothing changed, without a GUI or for a look it does
 * not have.
 * @par Threading Stage-owned.
 */
TB_API bool tb_app_set_look(tb_app *app, const char *name, tb_gui_appearance appearance);

/** @brief Switch between the light and the dark appearance, keeping the
 * look: the toggle. @param app Required; open.
 * @return The appearance it now has.
 * @par Threading Stage-owned. */
TB_API tb_gui_appearance tb_app_toggle_appearance(tb_app *app);

#endif
