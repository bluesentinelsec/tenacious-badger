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
 *                                      .arguments = values});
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
 * application copies and changes, or a setting. The runner hands the
 * application every primitive it opened (tb_app_window(),
 * tb_app_renderer(), tb_app_gui(), tb_app_loop(), tb_app_screen() and the
 * rest), so that a caller drops down for one thing without giving up the
 * others.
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
 * implemented" failure that tb_app_run() reports and returns, and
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
 * application are stage-owned: tb_app_run() runs on the thread that calls
 * it, which for a window is the window system's thread, and every function
 * that takes a #tb_app is called on that thread, from the runner's
 * callbacks.
 */
#ifndef TB_APP_H
#define TB_APP_H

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
typedef enum tb_app_input
{
    TB_APP_INPUT_POINTER, /**< A mouse, then the keyboard: a desktop tool. */
    /** A gamepad or the keyboard alone, moving a focus: a game's menus. */
    TB_APP_INPUT_FOCUS,
    TB_APP_INPUT_TOUCH, /**< Fingers on the screen. */
    TB_APP_INPUT_KEYS,  /**< The keyboard, in a terminal. */
    TB_APP_INPUT_COUNT  /**< The number of inputs. */
} tb_app_input;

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
    tb_app_host host;    /**< Where its programs run. */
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
    tb_app_input input; /**< What its interface expects first. */
    /** For a window: the look its GUI is drawn by, by name
     * (tb_gui_set_look()); NULL for #TB_GUI_DEFAULT_LOOK. */
    const char *look;
    tb_gui_appearance appearance; /**< For a window: light or dark. */
} tb_app_profile;

/** @brief The engine's profile of a desktop GUI application. Static.
 * @par Threading Thread-safe. */
TB_API const tb_app_profile *tb_app_profile_desktop(void);
/** @brief The engine's profile of a video game. Static.
 * @par Threading Thread-safe. */
TB_API const tb_app_profile *tb_app_profile_game(void);
/** @brief The engine's profile of a GUI in a browser: a stub. Static.
 * @par Threading Thread-safe. */
TB_API const tb_app_profile *tb_app_profile_web(void);
/** @brief The engine's profile of a GUI on a phone or a tablet: a stub.
 * Its design is in points, 390 by 844, not in the screen's pixels, so that
 * a control's size in units is its size under a finger and the screen's
 * density is the viewport's scale. Static. @par Threading Thread-safe. */
TB_API const tb_app_profile *tb_app_profile_mobile(void);
/** @brief The engine's profile of a command-line program or a daemon.
 * Static. @par Threading Thread-safe. */
TB_API const tb_app_profile *tb_app_profile_console(void);
/** @brief The engine's profile of a console GUI. Static.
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
 * @par Threading Thread-safe.
 */
TB_API tb_app_profile_state tb_app_profile_status(const tb_app_profile *profile, char *why,
                                                  size_t capacity);

/** @brief A front's name: "none", "window" or "terminal"; "unknown" for
 * another value. @par Threading Thread-safe. */
TB_API const char *tb_app_front_name(tb_app_front front);

/** @brief A registry of profiles. Created by tb_app_profiles_create();
 * owned by the caller; released by tb_app_profiles_destroy(). */
typedef struct tb_app_profiles tb_app_profiles;

/**
 * @brief Make a registry that holds the engine's six profiles, in the
 * order of the table above.
 * @return The registry; never NULL.
 * @par Threading Thread-safe; each call makes its own.
 */
TB_API tb_app_profiles *tb_app_profiles_create(void);

/** @brief Release a registry. NULL is ignored.
 * @par Threading Externally synchronized. */
TB_API void tb_app_profiles_destroy(tb_app_profiles *profiles);

/**
 * @brief Add a profile, so that it is found by its name: a project's own,
 * or a native module's.
 * @param profile Required, with a name; borrowed for the registry's life.
 * @return false when another of its name is registered.
 * @par Threading Externally synchronized.
 */
TB_API bool tb_app_profiles_add(tb_app_profiles *profiles, const tb_app_profile *profile);

/**
 * @brief Remove a profile by its name: what a native module does when it is
 * unloaded. The engine's own may be removed too.
 * @return false when none has the name.
 * @par Threading Externally synchronized.
 */
TB_API bool tb_app_profiles_remove(tb_app_profiles *profiles, const char *name);

/** @brief A registered profile, by name. @param name Required.
 * @return NULL when none has it. @par Threading Externally synchronized. */
TB_API const tb_app_profile *tb_app_profiles_find(const tb_app_profiles *profiles,
                                                  const char *name);

/** @brief How many profiles are registered.
 * @par Threading Externally synchronized. */
TB_API size_t tb_app_profiles_count(const tb_app_profiles *profiles);

/** @brief A registered profile, by index, in the order registered.
 * @return NULL past the end. @par Threading Externally synchronized. */
TB_API const tb_app_profile *tb_app_profiles_at(const tb_app_profiles *profiles, size_t index);

/* ---------------------------------------------------------------------------
 * The productivity layer: the runner.
 * ------------------------------------------------------------------------- */

/** @brief An application being run. Made and released by tb_app_run(); its
 * callbacks are given it. */
typedef struct tb_app tb_app;

/** @brief What tb_app_run() returns for a profile that nothing runs yet. */
#define TB_APP_EXIT_NOT_IMPLEMENTED 3

/**
 * @brief What the runner calls. Each is optional, and each is given
 * `user`. Which are called depends on the profile's front.
 */
typedef struct tb_app_callbacks
{
    /** A window or a terminal: once everything is open, before the first
     * frame. A window's GUI is built here (tb_app_gui()). False stops the
     * run with a failure. */
    bool (*start)(tb_app *app, void *user);
    /** A window: one fixed step of the simulation. */
    void (*tick)(tb_app *app, const tb_game_time *time, void *user);
    /** A window: once a frame, before the GUI's update and before anything
     * is drawn. */
    void (*frame)(tb_app *app, const tb_game_time *time, void *user);
    /** A window: between the renderer's begin and end, before the GUI is
     * drawn over it: meshes and the canvas. */
    void (*draw)(tb_app *app, const tb_game_time *time, void *user);
    /** A window: an event, after the GUI was fed it. True takes it, so
     * that the loop does not act on it. */
    bool (*event)(tb_app *app, const tb_window_event *event, void *user);
    /** A window: the player asked to close it. False keeps it open; NULL
     * closes it. */
    bool (*closing)(tb_app *app, void *user);
    /** A terminal: an event, after the runner resized its screen for one
     * that says the terminal's size changed. */
    void (*terminal_event)(tb_app *app, const tb_terminal_event *event, void *user);
    /** A terminal: draw the screen, before each flush. */
    void (*terminal_draw)(tb_app *app, tb_screen *screen, void *user);
    /** No front: the program. Its return is tb_app_run()'s. */
    int (*main)(tb_app *app, int count, char **values, void *user);
    /** Every front: before anything is closed, when start was called and
     * returned true. */
    void (*stop)(tb_app *app, void *user);
    void *user; /**< Given to each. */
} tb_app_callbacks;

/** @brief An application to run. Zero-initialize, then set what differs. */
typedef struct tb_app_desc
{
    /** Its name: its window's title, and what begins each line the runner
     * writes. Required. */
    const char *name;
    /** Its profile; NULL for tb_app_profile_desktop(). Copied: an
     * application changes a copy of a profile to change a default. */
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
    /** A window or a terminal: stop after this many frames, or events of a
     * terminal; 0 to run until asked to stop. For tests. */
    uint64_t frames;
    /** A window: the graphics backend, by `graphics.renderer`'s names, set
     * as a command line would; NULL for the settings' own. "null" draws
     * nothing, for tests. */
    const char *renderer;
    /** A window: settings of the caller's, with the engine's in `engine`;
     * NULL for the runner's own. The profile's defaults are set at the
     * default file's layer where that layer says nothing, so that a
     * player's file and a command line come before them. Borrowed. */
    tb_settings *settings;
    const tb_engine_settings *engine; /**< With `settings`; required with it. */
    /** A terminal: one of the caller's, a virtual one in tests; NULL for
     * the process's own. Borrowed, and left open. */
    tb_terminal *terminal;
    int argument_count; /**< For `main`: how many arguments. */
    char **arguments;   /**< For `main`: the arguments. */
} tb_app_desc;

/**
 * @brief Run an application: open what its profile's front needs, call it,
 * close everything, and return.
 *
 * - **A window.** The settings, with the profile's defaults; the window
 *   system and a window in the profile's mode; a renderer; the font
 *   catalog; a GUI in the profile's look and appearance; and a game loop,
 *   with its input and its gamepads. Each frame the runner fits the design
 *   to the frame by the display policy, turned to the frame's orientation
 *   where the application permits it; draws the GUI by the look and the
 *   appearance the `interface.look` and `interface.appearance` settings
 *   name; calls `frame`; updates the GUI; begins the frame, calls `draw`,
 *   draws the GUI over it, and ends the frame. Window events are fed to the
 *   GUI, then given to `event`. The GUI is walked by a gamepad through the
 *   loop's `ui` actions. Escape is the application's: the runner never
 *   quits by it.
 * - **A terminal.** The terminal, raw, and a screen of its size. The
 *   runner calls `terminal_draw` and flushes, then waits for an event,
 *   resizes the screen for a resize, and calls `terminal_event`, until
 *   tb_app_quit() or the terminal's input ends. The terminal is put back
 *   as it was on every way out.
 * - **None.** `main` is called with the arguments, and its return is
 *   returned.
 *
 * A profile that nothing runs yet (tb_app_profile_status()) is refused,
 * unless `simulate` is set: the runner writes the interface, the function,
 * the profile and what to do instead to standard error, and returns
 * #TB_APP_EXIT_NOT_IMPLEMENTED.
 *
 * @param desc Required, with a name.
 * @return The status given to tb_app_quit(), or `main`'s; 0 when the
 * application ran and was closed; 1 when something it needs could not be
 * opened, which standard error says, or `start` returned false;
 * #TB_APP_EXIT_NOT_IMPLEMENTED for a stub.
 * @par Threading Stage-owned: for a window, the thread that calls it is
 * the window system's, the process's main thread.
 */
TB_API int tb_app_run(const tb_app_desc *desc);

/** @brief The application's profile, with the description's changes: the
 * runner's copy. @par Threading Stage-owned. */
TB_API const tb_app_profile *tb_app_profile_of(const tb_app *app);

/** @brief The application's name. @par Threading Stage-owned. */
TB_API const char *tb_app_name(const tb_app *app);

/** @brief Its window; NULL without one. @par Threading Stage-owned. */
TB_API tb_window *tb_app_window(tb_app *app);

/** @brief Its window system; NULL without a window.
 * @par Threading Stage-owned. */
TB_API tb_window_system *tb_app_window_system(tb_app *app);

/** @brief Its renderer; NULL without a window. @par Threading Stage-owned. */
TB_API tb_renderer *tb_app_renderer(tb_app *app);

/** @brief Its GUI; NULL without a window, and in a build of the engine
 * that carries no fonts. @par Threading Stage-owned. */
TB_API tb_gui *tb_app_gui(tb_app *app);

/** @brief Its game loop; NULL without a window. @par Threading Stage-owned. */
TB_API tb_game_loop *tb_app_loop(tb_app *app);

/** @brief Its settings; NULL without a window. @par Threading Stage-owned. */
TB_API tb_settings *tb_app_settings(tb_app *app);

/** @brief The engine's settings, by field; NULL without a window.
 * @par Threading Stage-owned. */
TB_API const tb_engine_settings *tb_app_engine_settings(const tb_app *app);

/** @brief Its font catalog; NULL without a window.
 * @par Threading Stage-owned. */
TB_API tb_font_catalog *tb_app_fonts(tb_app *app);

/** @brief Its terminal; NULL but for a terminal's front.
 * @par Threading Stage-owned. */
TB_API tb_terminal *tb_app_terminal(tb_app *app);

/** @brief Its screen; NULL but for a terminal's front.
 * @par Threading Stage-owned. */
TB_API tb_screen *tb_app_screen(tb_app *app);

/**
 * @brief The camera the 3D scene is drawn from, from the next frame on. An
 * application begins with a perspective camera at the origin.
 * @param camera Required; copied.
 * @par Threading Stage-owned.
 */
TB_API void tb_app_set_camera(tb_app *app, const tb_camera *camera);

/** @brief The color behind everything in the viewport, from the next frame
 * on. An application begins with its look's window color.
 * @par Threading Stage-owned. */
TB_API void tb_app_set_clear(tb_app *app, tb_vec4 color);

/**
 * @brief Stop the run after the frame, or the event, being handled:
 * tb_app_run() closes everything and returns `status`.
 * @par Threading Stage-owned.
 */
TB_API void tb_app_quit(tb_app *app, int status);

/**
 * @brief Draw the GUI by a look, in an appearance, from now on, and keep
 * the choice in the `interface.look` and `interface.appearance` settings,
 * as a player's.
 * @param name A look registered with the GUI (tb_gui_register_look()).
 * @return false, with nothing changed, without a GUI or for a look it does
 * not have.
 * @par Threading Stage-owned.
 */
TB_API bool tb_app_set_look(tb_app *app, const char *name, tb_gui_appearance appearance);

/** @brief Switch between the light and the dark appearance, keeping the
 * look: the toggle. @return The appearance it now has.
 * @par Threading Stage-owned. */
TB_API tb_gui_appearance tb_app_toggle_appearance(tb_app *app);

#endif
