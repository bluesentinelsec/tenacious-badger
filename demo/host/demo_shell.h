/* The shell around every scene: the home screen, the pause menu, the
 * options, and the questions asked before exiting, built with the engine's
 * retained GUI from layout files in the host's content. The screens are
 * JSON files read through a VFS (Content/UI/), their buttons connected to
 * commands by name; the options are the engine's options menu
 * (options_menu.h) over the engine's settings. Layouts are designed at 1920
 * by 1080 units and scaled to fit the viewport, then by the interface
 * scale and the text size.
 *
 * The shell says what the player chose through its callbacks; the host
 * acts on them, through the director.
 *
 * Threading: stage-owned; the host calls everything on the thread that runs
 * the game loop, which renders. */
#ifndef DEMO_SHELL_H
#define DEMO_SHELL_H

#include "demo.h"
#include "demo_rows.h"

#include "badger/gui.h"
#include "badger/viewport.h"

#include <stdbool.h>
#include <stddef.h>

/* The host's layout files, by their paths in its content. */
#define DEMO_HOME_PATH "Content/UI/home.json"
#define DEMO_PAUSE_PATH "Content/UI/pause.json"
#define DEMO_OPTIONS_PATH "Content/UI/options_menu.json"
#define DEMO_THEME_PATH "Content/UI/demo.theme.json"

/* Bytes of the message of a failure to make the shell. */
#define DEMO_SHELL_ERROR_CAPACITY 512

/* What shows. */
typedef enum demo_screen
{
    DEMO_SCREEN_NONE,    /* Nothing: the scene plays, or a fade covers all. */
    DEMO_SCREEN_HOME,    /* The home screen: every demo. */
    DEMO_SCREEN_PAUSE,   /* The pause menu over a scene. */
    DEMO_SCREEN_OPTIONS, /* The options, from the home screen or the pause menu. */
    DEMO_SCREEN_COUNT
} demo_screen;

/* What the player chose, for the host to do. */
typedef struct demo_shell_callbacks
{
    void (*play)(void *user, const demo_entry *entry); /* Play a demo. */
    void (*resume)(void *user);                        /* Back to the scene. */
    void (*return_home)(void *user);                   /* Leave the scene for home. */
    void (*exit)(void *user);                          /* Exit to the desktop: confirmed. */
    void *user;
} demo_shell_callbacks;

/* What the shell is made with. Each pointer is borrowed, and outlives it. */
typedef struct demo_shell_options
{
    tb_vfs *content;                /* Required: where its files are read. */
    const tb_font_catalog *catalog; /* Required: its fonts. */
    tb_settings *settings;          /* Required: what the options edit. */
    const tb_engine_settings *engine;
    tb_renderer *renderer; /* Optional: draws, and is switched by the options. */
    tb_rhi_adapter_preference adapter;
    tb_vfs *shader_files;    /* Where the shader libraries are, for a switch. */
    const char *player_path; /* Saved by Apply; NULL saves nothing. */
    tb_theme *theme;         /* The look; NULL for the GUI's default. */
    const tb_display *displays;
    size_t display_count;
    const demo_entry *entries; /* The demos, in the order shown. */
    size_t entry_count;
    const char *const *categories; /* The top-level categories, in order. */
    size_t category_count;
    demo_shell_callbacks callbacks;
    bool watch; /* Load the files again as they change. */
    bool trace; /* Write each screen and choice to standard output. */
} demo_shell_options;

typedef struct demo_shell demo_shell;

/* Make the shell, showing the home screen. NULL, with why in `error`, when
 * the engine carries no fonts or a file is missing or wrong. */
demo_shell *demo_shell_create(const demo_shell_options *options,
                              char error[DEMO_SHELL_ERROR_CAPACITY]);

/* Release it, outside a frame; `renderer` forgets its fonts, NULL when it
 * never drew. NULL is ignored. */
void demo_shell_destroy(demo_shell *shell, tb_renderer *renderer);

/* Show a screen, its default widget focused. */
void demo_shell_show(demo_shell *shell, demo_screen screen);
demo_screen demo_shell_screen(const demo_shell *shell);

/* Ask whether to exit to the desktop; Yes calls `exit`. */
void demo_shell_ask_exit(demo_shell *shell);

/* Say a message in a dialog, as a scene that could not be loaded. */
void demo_shell_say(demo_shell *shell, const char *title, const char *text);

/* Give it a window event, while a screen shows. True when it took it. */
bool demo_shell_event(demo_shell *shell, const tb_window_event *event);

/* Give it a navigation action, while a screen shows. */
void demo_shell_navigate(demo_shell *shell, tb_gui_nav action);

/* Lay it out in the viewport, and handle the input given since. */
void demo_shell_update(demo_shell *shell, const tb_viewport *viewport, double delta_seconds);

/* Draw the screen shown, between the renderer's begin and end. */
void demo_shell_draw(demo_shell *shell, tb_renderer *renderer);

tb_cursor demo_shell_cursor(const demo_shell *shell);
tb_gui *demo_shell_gui(demo_shell *shell);

const char *demo_screen_name(demo_screen screen);

/* Show the controls' hints at the home screen's foot, as the player's
 * device names them. */
void demo_shell_set_hints(demo_shell *shell, const char *hints);

/* The home screen's rows, for tests. */
const demo_rows *demo_shell_rows(const demo_shell *shell);

#endif
