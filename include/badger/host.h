/** @file host.h
 * @brief The host: an application that shows the scenes registered with it
 * on a home screen, plays the one the player chooses, and gives every scene
 * the same shell of pause, options, return home and exit, with fades
 * between them. The studio, `badger`, is a host whose scenes are the demos;
 * see docs/demo.md.
 *
 * A host application is a table of entries and a main:
 *
 * @code
 * TB_EXTERN const tb_host_scene spinning_shapes_scene;
 *
 * static const tb_host_entry entries[] = {
 *     {.name = "spinning_shapes", .title = "Spinning Shapes",
 *      .category = "3D Rendering/Lighting", .scene = &spinning_shapes_scene},
 * };
 * static const char *const categories[] = {"3D Rendering"};
 *
 * int main(int count, char **values)
 * {
 *     const tb_host_program program = {
 *         .name = "badger", .content_directory = "Demo",
 *         .entries = entries, .entry_count = 1,
 *         .categories = categories, .category_count = 1};
 *     return tb_host_main(&program, count, values);
 * }
 * @endcode
 *
 * **A game** is a host of one scene, with no home screen and no commands:
 * tb_host_play() gives a scene the same shell, and starts in it. With the
 * files it needs inside it (badger/vfs.h, #tb_vfs_archive) and the runtime
 * linked statically, it is one executable.
 *
 * **Scenes and their lifecycle.** A host scene is a table of functions,
 * tb_host_scene, which the host calls in this order, as Unreal calls a
 * world's actors and Godot a scene tree's nodes:
 *
 *   create -> load* -> enter -> (tick* update draw)* -> leave -> destroy
 *
 * with pause and resume around a pause, resize when the frame's size
 * changes, and settings_changed when a setting does. `create` makes the
 * scene's state, quickly; `load`, behind the black of the fade, is called
 * once a frame until it says it is done, so that a long load keeps the
 * window answering and shows its progress; `enter` is BeginPlay and
 * _ready: the scene is about to be seen. `tick` runs at the fixed rate of
 * the simulation, `update` once a frame before drawing, and `draw` between
 * the renderer's begin and end, for the scene's meshes and its canvas.
 * `leave` is EndPlay, after the fade back to black; `destroy` releases the
 * state. Only `draw` is required, unless the scene is a developer scene of
 * the host's kit (badger/host_kit.h), which names its kit scene in `kit` and
 * no function. A host scene is not a scene of actors (badger/scene.h): it
 * is what the host runs, which may load one.
 *
 * **Native plugins.** A plugin is one tool of the studio, done well, that
 * takes files in neutral formats and writes them (decision 0042). A native
 * plugin is written in C, as a static library linked into the host's
 * program, and described by a #tb_host_plugin: its name, its version, the
 * ABI it was built for, what it reads and writes, and its scene, whose
 * lifecycle is any scene's. The host lists them in the home screen's
 * Plugins row, after the program's categories, and `studio --plugin NAME`
 * opens one by itself. A plugin is a thin shell over a runtime API, which a
 * program without the host uses the same: the Ruby REPL's plugin is
 * badger/ruby_repl_view.h in the host's window. Native code is replaced by
 * building the host again; what is replaced while the host runs is Ruby.
 *
 * **What a scene must not do.** A scene creates no window and runs no game
 * loop of its own: the host has them. It removes what it adds to the
 * renderer (lights, the sky) by `destroy`, and stops the voices it plays.
 *
 * **Time.** A scene's simulated time stands still while it is paused: no
 * ticks, and `seconds` does not move; frames go on, with `paused` set.
 *
 * @par Threading
 * Stage-owned. tb_host_main() and tb_host_run() run on the main thread,
 * which owns the window. The host calls every function of a scene, and a
 * scene calls every function of its context, on that thread, which runs
 * the game loop and renders. A scene may run work on jobs of its own, and
 * waits for them by `leave`. tb_host_settings_add() is externally
 * synchronized, as the settings registry is.
 */
#ifndef TB_HOST_H
#define TB_HOST_H

#include "badger/api.h"
#include "badger/command.h"
#include "badger/engine_settings.h"
#include "badger/font_catalog.h"
#include "badger/gamepad.h"
#include "badger/gui.h"
#include "badger/mixer.h"
#include "badger/renderer.h"
#include "badger/runtime.h"
#include "badger/settings.h"
#include "badger/vfs.h"
#include "badger/window.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** @brief What the host gives a scene: the renderer, the window, the
 * settings, the mixer, the gamepads, the scene's files, and a way back.
 * The host's; valid from the scene's create to its destroy. */
typedef struct tb_host_context tb_host_context;

/** @brief Where a scene's tick or frame stands in time. */
typedef struct tb_host_time
{
    uint64_t frame;       /**< Frames the scene has drawn before this one. */
    uint64_t tick;        /**< Ticks the scene has run before this one. */
    double tick_seconds;  /**< The length of a tick: 1 over engine.tick_rate. */
    double frame_seconds; /**< Real time since the last frame. */
    /** The scene's simulated time since it entered: ticks run times their
     * length; still while it is paused. */
    double seconds;
    /** For a frame: how far from the last tick toward the next, 0 to 1. */
    double alpha;
    bool paused; /**< The host's pause menu is over the scene. */
} tb_host_time;

/** @brief What a load step says. */
typedef enum tb_host_load
{
    TB_HOST_LOAD_DONE,  /**< Loaded: the scene enters. */
    TB_HOST_LOAD_MORE,  /**< Call again next frame. */
    TB_HOST_LOAD_FAILED /**< It cannot be loaded: the host returns home and says why. */
} tb_host_load;

/** @brief What changed, for a scene's settings_changed: bits. */
typedef enum tb_host_change
{
    TB_HOST_CHANGE_SETTINGS = 1u << 0, /**< A setting's value. */
    TB_HOST_CHANGE_RENDERER = 1u << 1  /**< The renderer moved to another backend. */
} tb_host_change;

struct tb_host_kit_scene;

/** @brief A scene: the functions the host calls. Each but draw is optional,
 * NULL for none. */
typedef struct tb_host_scene
{
    /** A developer scene drawn with the host's kit (badger/host_kit.h):
     * the host runs it with the kit's functions, and every function below
     * is ignored. NULL for a scene of its own functions. */
    const struct tb_host_kit_scene *kit;
    /** Make the scene's state: false when it cannot be, with the reason
     * logged. `state` is the scene's, given to every function after. */
    bool (*create)(tb_host_context *context, void **state);
    /** One step of loading, behind the black; `progress`, 0 to 1, is shown. */
    tb_host_load (*load)(tb_host_context *context, void *state, float *progress);
    /** The scene is about to be seen. */
    void (*enter)(tb_host_context *context, void *state);
    /** A tick of the simulation, while the scene is not paused. */
    void (*tick)(tb_host_context *context, void *state, const tb_host_time *time);
    /** Once a frame, before drawing, paused or not. */
    void (*update)(tb_host_context *context, void *state, const tb_host_time *time);
    /** Draw, between the renderer's begin and end. Required without a kit. */
    void (*draw)(tb_host_context *context, void *state, const tb_host_time *time);
    /** A window event, while the scene plays: true to take it. Escape, a
     * gamepad's Start, and the loss of the focus pause, and go to the host. */
    bool (*event)(tb_host_context *context, void *state, const tb_window_event *event);
    /** The host's pause menu opened over the scene. */
    void (*pause)(tb_host_context *context, void *state);
    /** The pause menu closed. */
    void (*resume)(tb_host_context *context, void *state);
    /** The frame's size in pixels changed. */
    void (*resize)(tb_host_context *context, void *state, uint32_t width, uint32_t height);
    /** Settings changed: tb_host_change bits. */
    void (*settings_changed)(tb_host_context *context, void *state, uint32_t changes);
    /** After the fade back to black. */
    void (*leave)(tb_host_context *context, void *state);
    /** Release the state, which may be NULL, or half made by a failed
     * create or load. */
    void (*destroy)(tb_host_context *context, void *state);
} tb_host_scene;

/** @brief A scene as it is registered with the host: for the studio, the
 * arguments of a demo's badger_demo_add(). */
typedef struct tb_host_entry
{
    const char *name;        /**< A word, unique: "spinning_shapes". */
    const char *title;       /**< "Spinning Shapes". */
    const char *category;    /**< Nested by '/': "3D Rendering/Lighting". */
    const char *description; /**< A sentence or two. */
    /** The backends it draws with, by graphics.renderer's names, separated
     * by spaces; "" for all. */
    const char *backends;
    const tb_host_scene *scene; /**< Required. */
    /** Its files where they are in the source tree, which a developer build
     * mounts over their copy beside the executable, so that a file an
     * author saves is read again; NULL in a release build, or for none. */
    const char *source_files;
    /** A tool, as a plugin is: it goes on when the window loses focus, where
     * a game is paused (gameplay.pause_when_unfocused). */
    bool tool;
} tb_host_entry;

/** @brief The category of the home screen's row of plugins, after every
 * category of the program's. */
#define TB_HOST_PLUGIN_CATEGORY "Plugins"

/**
 * @brief A native plugin of the host: one tool of the studio, written in C
 * and linked into the host's program as a static library.
 *
 * A plugin defines one, constant, with `abi` set to #TB_ABI_VERSION where it
 * is compiled, and the program lists it in tb_host_program::plugins; the
 * studio's build does so for every directory of plugins/ (docs/plugins.md).
 * The host refuses to run with a plugin of another ABI, a plugin missing a
 * required field, or two plugins or a plugin and an entry of one name, and
 * says which.
 *
 * Its scene is a host scene like any other, with the same lifecycle; the
 * host shows it in the row #TB_HOST_PLUGIN_CATEGORY names, and opens it from
 * there, or by itself with `studio --plugin NAME`. It is the productivity
 * layer's shell over a runtime API, which is its primitive: a plugin holds
 * no logic the runtime lacks.
 */
typedef struct tb_host_plugin
{
    /** Required: #TB_ABI_VERSION, as the plugin was compiled. */
    uint32_t abi;
    const char *name;        /**< Required: a word, unique among the program's scenes: "repl". */
    const char *title;       /**< Required: "Ruby REPL". */
    const char *version;     /**< Required: its semantic version, "0.1.0". */
    const char *description; /**< A sentence or two; NULL for none. */
    /** What it takes, as files or input, in neutral formats: "Ruby scripts
     * (.rb)"; NULL for nothing. */
    const char *reads;
    /** What it writes, in neutral formats; NULL for nothing. */
    const char *writes;
    const tb_host_scene *scene; /**< Required: what the host runs. */
} tb_host_plugin;

/** @brief What the host's command line asked of the scenes: what a
 * developer's scene reads, such as one that draws an inspector over itself. */
typedef struct tb_host_launch
{
    /** The interface's zoom over the display's scale, from --ui-scale: 1 is
     * 100%. */
    float ui_scale;
    bool inspector;    /**< --inspector: a scene's inspector starts shown. */
    bool cpu_skinning; /**< --cpu-skinning: the renderer skins meshes on the CPU. */
    /** The host is capturing the scene's card: it draws what it shows, and
     * none of a developer's overlays, such as the frame time. */
    bool card;
} tb_host_launch;

/** @brief The renderer, for meshes, lights and the canvas.
 * @param context Required. @return Never NULL while a scene runs. */
TB_API tb_renderer *tb_host_context_renderer(tb_host_context *context);

/** @brief The window. @param context Required.
 * @return The window, the host's: borrowed, valid as long as the context. NULL where the host has
 * none, as a test has none. */
TB_API tb_window *tb_host_context_window(tb_host_context *context);

/** @brief The window's system. @param context Required.
 * @return The window's system, the host's: borrowed, valid as long as the context. NULL where the
 * host has none. */
TB_API tb_window_system *tb_host_context_window_system(tb_host_context *context);

/** @brief The settings registry. @param context Required.
 * @return The registry the host runs with, the program's (tb_host_options::settings, which is
 * required): borrowed, valid as long as the context. Never NULL. */
TB_API tb_settings *tb_host_context_settings(tb_host_context *context);

/** @brief The engine's settings, by field. @param context Required.
 * @return The settings, the program's (tb_host_options::engine): borrowed, valid as long as the
 * context. Never NULL. */
TB_API const tb_engine_settings *tb_host_context_engine_settings(tb_host_context *context);

/**
 * @brief The mixer the host plays to the audio device, opened at the first
 * call. Its voices are silent where the machine has no output, or the host
 * was told --no-audio. A scene stops its voices by destroy.
 * @param context Required.
 * @return The mixer, the host's and the same for every scene: borrowed, valid as long as the
 * context. Never NULL.
 */
TB_API tb_mixer *tb_host_context_mixer(tb_host_context *context);

/**
 * @brief Give the host a clip of the mixer to destroy once no voice plays
 * it: what a scene does with its clips by destroy, as a voice it stopped may
 * still be fading.
 * @param context Required. @param clip The host's from now on; NULL is
 * ignored.
 */
TB_API void tb_host_context_release_clip(tb_host_context *context, tb_mixer_clip *clip);

/** @brief The gamepads, polled by the host once a frame.
 * @param context Required.
 * @return The gamepad system, the host's: borrowed, valid as long as the context. NULL without
 * them. */
TB_API tb_gamepad_system *tb_host_context_gamepads(tb_host_context *context);

/** @brief The fonts of the engine's catalog. @param context Required.
 * @return The catalog, the host's: borrowed, valid as long as the context. NULL where the host has
 * none. */
TB_API const tb_font_catalog *tb_host_context_fonts(tb_host_context *context);

/** @brief The scene's files: the directory its entry registered, mounted at
 * the root, and in a developer build its `source_files` over it.
 * @param context Required. @return Never NULL while a scene runs; empty for
 * a scene with no files. */
TB_API tb_vfs *tb_host_context_files(tb_host_context *context);

/** @brief The scene's entry, as registered. @param context Required.
 * @return The entry, the program's, in the table it gave the host: borrowed, valid as long as the
 * context. NULL between scenes. */
TB_API const tb_host_entry *tb_host_context_entry(tb_host_context *context);

/** @brief What the host's command line asked of the scenes.
 * @param context Required.
 * @return What was asked, the context's own copy: valid as long as the context. Never NULL. */
TB_API const tb_host_launch *tb_host_context_launch(tb_host_context *context);

/** @brief The host's name, which its messages begin with: "badger".
 * @param context Required.
 * @return The name, the program's string (tb_host_options::name): borrowed, valid as long as the
 * context. Never NULL. */
TB_API const char *tb_host_context_name(const tb_host_context *context);

/** @brief The camera the frame is drawn from; a perspective one until set.
 * @param context Required. @param camera Required; copied. */
TB_API void tb_host_context_set_camera(tb_host_context *context, const tb_camera *camera);

/** @brief The color behind everything; dark gray until set.
 * @param context Required. @param color Linear RGBA. */
TB_API void tb_host_context_set_clear(tb_host_context *context, tb_vec4 color);

/**
 * @brief Lay the scene out as a tool is, in logical pixels over the whole
 * window, with no design size, whatever the display policy says; or as the
 * policy says, as every scene begins.
 * @param context Required. @param whole Whether to.
 */
TB_API void tb_host_context_set_whole_window(tb_host_context *context, bool whole);

/**
 * @brief Write a line to standard output, after "<host>: <scene>: ", such
 * as "badger: lighting: ".
 * @param context Required. @param format A tb_fmt format, required. @param ...
 * Its arguments.
 */
TB_API void tb_host_context_log(tb_host_context *context, const char *format, ...);

/** @brief Go back to the home screen, after this frame: the host fades out.
 * A scene the host runs by itself (tb_host_options::direct) ends, and the
 * host exits. @param context Required. */
TB_API void tb_host_context_return_home(tb_host_context *context);

/**
 * @brief A GUI made as the host makes its own, so that a plugin looks like
 * the studio it runs in: drawn in the engine's embedded fonts, by the look
 * and the appearance the player chose (`interface.look`,
 * `interface.appearance`: Badger, Solarized or Classic, light or dark), at
 * the interface's scale and text size, with the system's clipboard where
 * the host has a window, its variables bound to the host's settings by
 * name, behind it the look's window color as the GUI's colors are shown
 * (tb_renderer_display_clear()). Its draw (tb_host_context_draw_gui())
 * keeps it so as the player changes any of them.
 *
 * This is the productivity layer of a plugin's GUI. Its primitive layer is
 * tb_gui_create() with tb_host_context_fonts(), tb_ui_fonts_open() and
 * tb_gui_follow_look_settings(), which a scene uses instead to draw a GUI
 * its own way. A GUI made here is an ordinary one: a scene adds widgets to
 * tb_gui_root(), feeds it events with tb_gui_feed_event(), and may set a
 * look or a theme of its own on it.
 *
 * @param context Required.
 * @return The GUI, the scene's, which it gives back with
 * tb_host_context_destroy_gui() by its destroy. NULL, having logged why,
 * where the build of the engine carries no fonts.
 * @par Threading Stage-owned: the host's thread, from a scene's lifecycle
 * functions.
 */
TB_API tb_gui *tb_host_context_create_gui(tb_host_context *context);

/**
 * @brief Lay out and draw a GUI made by tb_host_context_create_gui() over
 * the scene's viewport: what a plugin's draw does. It follows the player's
 * look, appearance, interface scale and text size first; clears behind the
 * scene in the look's window color, as tb_renderer_display_clear() gives
 * it; runs the GUI's update; draws it; and
 * gives the window the GUI's cursor, or the arrow while the pause menu is
 * over the scene.
 *
 * A scene that wants another clear color sets it after the call
 * (tb_host_context_set_clear()). Its primitive layer is
 * tb_gui_follow_look_settings(), tb_gui_set_viewport(), tb_gui_update()
 * and tb_gui_draw().
 *
 * @param context Required.
 * @param gui Required; one tb_host_context_create_gui() made.
 * @param time Required; the frame's, as the scene's draw is given it.
 * @par Threading Stage-owned: the host's thread, from a scene's draw.
 */
TB_API void tb_host_context_draw_gui(tb_host_context *context, tb_gui *gui,
                                     const tb_host_time *time);

/**
 * @brief Destroy a GUI made by tb_host_context_create_gui(), and let its
 * fonts go from the renderer: what a scene does by its destroy. The host
 * closes the fonts its GUIs share once the last is destroyed.
 * @param context Required.
 * @param gui Optional; NULL does nothing. Invalid after the call, with its
 * widgets.
 * @par Threading Stage-owned: the host's thread, from a scene's lifecycle
 * functions.
 */
TB_API void tb_host_context_destroy_gui(tb_host_context *context, tb_gui *gui);

/** @brief The host's own settings, in the `demo` family: how it moves
 * between its home screen and its scenes. Filled by tb_host_settings_add();
 * the handles are the registry's. */
typedef struct tb_host_settings
{
    tb_setting *fade_seconds; /**< demo.fade_seconds: each fade's length, 0 to 5; 0 cuts. */
    tb_setting *fade_easing;  /**< demo.fade_easing: linear, smooth or cubic. */
} tb_host_settings;

/**
 * @brief Add the `demo` family and its settings to a registry.
 * @param settings Required: the registry, which has no `demo` family yet.
 * @param host Required: filled with the settings' handles.
 * @par Errors Exhaustion calls the memory failure handler and ends the process.
 */
TB_API void tb_host_settings_add(tb_settings *settings, tb_host_settings *host);

/** @brief A check of the graphics device the host makes once, at the first
 * pause of a scene, once nothing fades: the paused frame drawn, the device
 * changed, the frame drawn again, and the two compared
 * (tb_renderer_check_device()), as the engine's play tests ask. A frame
 * that differs, or a change that fails, ends the run with EXIT_FAILURE. */
typedef struct tb_host_pause_check
{
    bool enabled;                     /**< Make the check. */
    tb_renderer_device_change change; /**< The change made. */
    /** With #TB_RENDERER_DEVICE_SWITCH, the backend switched to and back
     * from, by `graphics.renderer`'s names: "opengl". */
    const char *renderer;
} tb_host_pause_check;

/** @brief How the host runs: what tb_host_main() makes of the command line,
 * for a host with a command line of its own. Each pointer is borrowed for
 * the run. */
typedef struct tb_host_options
{
    /** Required: the host's name, its window's title, and what its messages
     * begin with: "badger". */
    const char *name;
    const char *title;                /**< The window's title; NULL for `name`. */
    tb_settings *settings;            /**< Required: the registry. */
    const tb_engine_settings *engine; /**< Required: the engine's settings in it. */
    const tb_host_settings *host;     /**< Required: the host's settings in it. */
    const char *player_path;          /**< The player's settings file; NULL saves none. */
    const tb_host_entry *entries;     /**< The scenes; NULL at count zero. */
    size_t entry_count;               /**< Number of `entries`. */
    /** The top-level categories, a row of the home screen each, in order;
     * every entry's category begins with one of them. */
    const char *const *categories;
    size_t category_count; /**< Number of `categories`. */
    /** The directory beside the executable that holds the host's
     * content (`Content/UI/`), each entry's files (`Demos/<name>/`) and the
     * cards (`Cards/<name>.png`): "Demo". In a macOS application bundle,
     * whose executable is in `Contents/MacOS`, it is found in
     * `Contents/Resources`, as the shader libraries are. Required without
     * `archive`; NULL for none beside it. */
    const char *content_directory;
    /** What the program carries inside it (badger/vfs.h), or NULL: the
     * host's content (`Content/UI/`), the shader libraries (`Shaders/`),
     * and, at its root, the files of every entry. It is read over what is
     * beside the executable, and under `source_content`. Borrowed for the
     * call. */
    const tb_vfs_archive *archive;
    /** In a developer build, directories mounted over the content, the
     * last highest, so that the host's files load again as an author saves
     * them: the source tree's. NULL at count zero. */
    const char *const *source_content;
    size_t source_content_count; /**< Number of `source_content`. */
    const char *start;           /**< A scene to play at once, by name; NULL for home. */
    /** Play `start` at once, with no home screen before it and no fade, and
     * exit when it ends: a scene run by itself, as a game, a test or a
     * card's capture runs it. Its pause menu has no return to home. */
    bool direct;
    /** Run on a clock of one tick a frame, whatever the time, so that frame N
     * shows the scene at the same simulated time on every run: what a
     * card's capture asks, with `direct`. */
    bool fixed_clock;
    /** A test's actions, one a frame once nothing fades, joined by commas:
     * up, down, left, right, accept, back, next, previous, tab_next,
     * tab_previous, page_up, page_down, menu, or wait. During a scripted run
     * the host takes its navigation only from the script. NULL for none. */
    const char *navigate;
    /** With developer.frame_count, save the last frame as this file: BMP
     * when its name ends in .bmp, PNG otherwise. NULL for none. */
    const char *capture;
    bool developer;        /**< Read the source content, and watch it. */
    bool software;         /**< Ask for a software adapter. */
    bool validation;       /**< Turn on the graphics API's validation. */
    bool audio;            /**< Open the audio device when a scene asks. */
    bool trace;            /**< Write each screen, scene and choice to standard output. */
    tb_host_launch launch; /**< What the command line asked of the scenes. */
    /** Told of each failure that ends the run, after it is written to standard
     * error: what failed and why, borrowed for the call; NULL for none. */
    void (*failed)(const char *message, void *user);
    void *failed_user;               /**< Given to `failed`. */
    tb_host_pause_check pause_check; /**< A check of the device at the first pause; or none. */
    /** Leave the settings as they are defined, where they would begin as the preset
     * for the device's GPU (tb_graphics_preset_for_device()). */
    bool no_device_preset;
} tb_host_options;

/**
 * @brief Open a window as the settings describe it, a renderer on it, the
 * shell and the game loop, and run until the player exits, or
 * developer.frame_count frames have run.
 * @param options Required, with each field it calls required (`name`, `settings`, `engine`,
 * `host`, and `content_directory` or `archive`), which are asserted.
 * @return The process's exit status: EXIT_SUCCESS; TB_CLI_EXIT_USAGE for a
 * `start` no entry has, a `direct` run without one, or a `navigate` that is
 * not a script of actions; EXIT_FAILURE when there is no window or renderer,
 * the shell's files are missing, the archive cannot be read, a capture cannot be written, or a
 * scene run `direct` could not be shown. Each failure is written to standard error.
 */
TB_API int tb_host_run(const tb_host_options *options);

/** @brief A host application: what tb_host_main() runs. Each pointer is
 * borrowed for the call. */
typedef struct tb_host_program
{
    /** Required: the program's name, for its help, its window's title, its
     * messages, and the directory of the player's settings file in the
     * user's configuration directory: "badger". */
    const char *name;
    /** Paragraphs for its help; NULL for none. */
    const char *description;
    const tb_host_entry *entries;  /**< The scenes; NULL at count zero. */
    size_t entry_count;            /**< Number of `entries`. */
    const char *const *categories; /**< As tb_host_options::categories. */
    size_t category_count;         /**< Number of `categories`. */
    const char *content_directory; /**< Required: as tb_host_options::content_directory. */
    /** As tb_host_options::source_content; read only in a developer build. */
    const char *const *source_content;
    size_t source_content_count; /**< Number of `source_content`. */
    /** A developer build: the engine's developer settings, and the source
     * content read and watched. */
    bool developer;
    /** The program's own commands, registered after the host's (`studio`,
     * `demos`, `help` and `version`), whose names they must not take; NULL
     * at count zero. Each is borrowed for the call. */
    const tb_command *commands;
    size_t command_count; /**< Number of `commands`. */
    /** The native plugins linked into the program: each a plugin's own
     * descriptor, borrowed for the call; NULL at count zero. */
    const tb_host_plugin *const *plugins;
    size_t plugin_count; /**< Number of `plugins`. */
} tb_host_program;

/**
 * @brief A host application's main: run the command its command line names
 * (badger/command.h), as `NAME <command> <arguments>...`.
 *
 * The host's commands are:
 * - `studio`, the default: read the settings (the engine's, the host's, its
 *   defaults, then the player's file, then the command line's), and run
 *   (tb_host_run()). Its options are `[--demo NAME] [--plugin NAME] [--set NAME=VALUE]...
 *   [--renderer NAME] [--frames COUNT] [--navigate ACTIONS] [--capture FILE]
 *   [--card] [--trace] [--no-audio] [--settings-file FILE] [--software]
 *   [--validation] [--inspector] [--cpu-skinning] [--ui-scale PERCENT]
 *   [--log-file FILE]`; docs/demo.md says what each does. `--card` captures
 *   a scene's card: the scene by itself, with no home screen, fades or
 *   overlays, in a window of 640 by 360, on a clock of one tick a frame,
 *   without the player's file. `--plugin` opens a plugin by itself, with no
 *   home screen, and exits when it ends. A command line that begins with an option
 *   other than `--help` or `--version` is the studio's.
 * - `demos`: list the scenes.
 * - `plugins`: list the native plugins, with their versions and what they
 *   read and write.
 * - `new`, and `init`, the same command: create a project
 *   (badger/project_new.h), as docs/badger-new.md specifies.
 * - `run`: run the tool project in the current directory (badger/tool.h),
 *   everything after `--args` its program's arguments, and exit with its
 *   code.
 * - `test`: run the tests of the tool project in the current directory.
 * - `doc`: show the documentation of the project there.
 * - `format`, and `fmt`, the same command: format the project's Ruby.
 * - `build`, and `package` and `dist`, the same command: ship the tool
 *   project there as one native program.
 * - `selftest`: check that this program is whole, its runtime and its
 *   content.
 * - `repl`: evaluate Ruby as it is typed; with `--gui`, in the plugin named
 *   `repl`, by itself, as `studio --plugin repl`.
 * - `help` and `version`, and the program's own `commands`.
 *
 * Its own options, before any command, are `-C DIR`, `--quiet`,
 * `--verbose`, `--color auto|always|never` and `--log-file FILE`.
 *
 * It catches crashes (tb_crash_catch()) and writes their dumps.
 * @param program Required.
 * @param count The number of `values`, as main() has it; at least 1.
 * @param values The arguments, as main() has them, the program's name first; required on every
 * platform, borrowed for the call, and never written. On Linux and macOS they are the arguments
 * used. On Windows the arguments are read again from the system's wide command line instead, as
 * SDL_main does, because main() is given them there in the ANSI code page, where a name outside
 * it arrives as question marks, and not in UTF-8 (tb_process_get_arguments()).
 * @return The process's exit status: the command's; as tb_host_run()'s for
 * the studio; EXIT_FAILURE for a plugin refused, which standard error
 * names; TB_CLI_EXIT_USAGE for a wrong command line; and EXIT_SUCCESS
 * for help, the version and the list.
 */
TB_API int tb_host_main(const tb_host_program *program, int count, char **values);

/** @brief A game: what tb_host_play() runs. Each pointer is borrowed for the
 * call. */
typedef struct tb_host_game
{
    /** Required: the game's name in lower case, for its help, its messages,
     * and the directory of the player's settings file in the user's
     * configuration directory: "foundry". */
    const char *name;
    const char *title;           /**< Its window's title: "Foundry"; NULL for `name`. */
    const char *description;     /**< Paragraphs for its help; NULL for none. */
    const char *version;         /**< What `--version` says; NULL for the engine's. */
    const tb_host_scene *scene;  /**< Required: what it plays. */
    const tb_vfs_archive *files; /**< As tb_host_options::archive; NULL for none. */
    /** As tb_host_options::content_directory; required without `files`. */
    const char *content_directory;
    /** A developer build: the engine's developer settings. */
    bool developer;
    /** Never show a box for a failure: a player started from a desktop finds
     * it in `log.txt` alone. */
    bool no_message_box;
} tb_host_game;

/**
 * @brief A game's main: play one scene, with the shell every host scene has
 * (pause, options, exit), and no home screen and no commands.
 *
 * It is a productivity layer over tb_host_run(), as tb_host_main() is: it
 * reads the settings (the engine's, the host's, its defaults, then the
 * player's file, then the command line's), begins with the graphics preset
 * for the player's GPU, and runs until the player exits or the scene ends.
 * It uses nothing of the toolchain, so a game linked with the static library
 * holds neither the studio's commands nor Ruby.
 *
 * Its options are `[--set NAME=VALUE]... [--renderer NAME] [--frames COUNT]
 * [--capture FILE] [--navigate ACTIONS] [--settings-file FILE] [--no-audio]
 * [--software] [--log-file FILE] [--selftest]`, which mean what the
 * studio's do (tb_host_main()); `--selftest` checks, with no window, that the
 * game carries the files it needs, and exits.
 *
 * What it writes, its log and its failures, goes to standard output and
 * error; where both are discarded (tb_process_is_discarded()), as for a game
 * started from a desktop, to `log.txt` beside the player's settings file,
 * and the failure that ended it is shown in a box (badger/message_box.h) that
 * names that file, unless #tb_host_game::no_message_box is set or an option
 * makes it a test's run: `--frames`, `--navigate`, `--selftest`,
 * `--log-file`.
 *
 * It catches crashes (tb_crash_catch()) and writes their dumps.
 * @param game Required.
 * @param count The number of `values`, as main() has it; at least 1.
 * @param values As tb_host_main()'s.
 * @return The process's exit status: as tb_host_run()'s;
 * TB_CLI_EXIT_USAGE for a wrong command line; EXIT_SUCCESS for help and the
 * version. Each failure is written to standard error.
 * @par Threading Stage-owned: called on the main thread, once at a time.
 */
TB_API int tb_host_play(const tb_host_game *game, int count, char **values);

#endif
