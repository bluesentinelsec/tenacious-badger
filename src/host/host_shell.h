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
#ifndef TB_HOST_SHELL_H
#define TB_HOST_SHELL_H

#include "badger/host.h"
#include "host_rows.h"

#include "badger/gui.h"
#include "badger/viewport.h"

#include <stdbool.h>
#include <stddef.h>

/* The host's layout files, by their paths in its content. */
#define TB_HOST_HOME_PATH "Content/UI/home.json"
#define TB_HOST_PAUSE_PATH "Content/UI/pause.json"
#define TB_HOST_OPTIONS_PATH "Content/UI/options_menu.json"
#define TB_HOST_THEME_PATH "Content/UI/host.theme.json"

/* Bytes of the message of a failure to make the shell. */
#define TB_HOST_SHELL_ERROR_CAPACITY 512

/* What shows. */
typedef enum tb_host_screen
{
    TB_HOST_SCREEN_NONE,    /* Nothing: the scene plays, or a fade covers all. */
    TB_HOST_SCREEN_HOME,    /* The home screen: every demo. */
    TB_HOST_SCREEN_PAUSE,   /* The pause menu over a scene. */
    TB_HOST_SCREEN_OPTIONS, /* The options, from the home screen or the pause menu. */
    TB_HOST_SCREEN_COUNT
} tb_host_screen;

/* What the player chose, for the host to do. */
typedef struct tb_host_shell_callbacks
{
    void (*play)(void *user, const tb_host_entry *entry); /* Play a demo. */
    void (*resume)(void *user);                           /* Back to the scene. */
    void (*return_home)(void *user);                      /* Leave the scene for home. */
    void (*exit)(void *user);                             /* Exit to the desktop: confirmed. */
    void *user;
} tb_host_shell_callbacks;

/* What the shell is made with. Each pointer is borrowed, and outlives it. */
typedef struct tb_host_shell_options
{
    const char *name;  /* Required: the host's, for its messages and the exit question. */
    const char *title; /* What the exit question calls it; NULL for `name`. */
    tb_vfs *content;   /* Required: where its files are read. */
    const tb_font_catalog *catalog; /* Required: its fonts. */
    tb_settings *settings;          /* Required: what the options edit. */
    const tb_engine_settings *engine;
    tb_renderer *renderer; /* Optional: draws, and is switched by the options. */
    /* Optional: the window system whose clipboard the shell's text copies
     * to and pastes from; it outlives the shell. NULL, as a host with no
     * window has, for the GUI's own clipboard. */
    tb_window_system *window_system;
    tb_rhi_adapter_preference adapter;
    tb_vfs *shader_files;    /* Where the shader libraries are, for a switch. */
    const char *player_path; /* Saved by Apply; NULL saves nothing. */
    const tb_display *displays;
    size_t display_count;
    const tb_host_entry *entries; /* The demos, in the order shown. */
    size_t entry_count;
    bool alone;                    /* One scene is the program: no home screen to return to. */
    const char *const *categories; /* The top-level categories, in order. */
    size_t category_count;
    tb_host_shell_callbacks callbacks;
    bool watch; /* Load the files again as they change. */
    bool trace; /* Write each screen and choice to standard output. */
} tb_host_shell_options;

typedef struct tb_host_shell tb_host_shell;

/* Make the shell, showing the home screen. NULL, with why in `error`, when
 * the engine carries no fonts or a file is missing or wrong. */
tb_host_shell *tb_host_shell_create(const tb_host_shell_options *options,
                                    char error[TB_HOST_SHELL_ERROR_CAPACITY]);

/* Release it, outside a frame; `renderer` forgets its fonts, NULL when it
 * never drew. NULL is ignored. */
void tb_host_shell_destroy(tb_host_shell *shell, tb_renderer *renderer);

/* Show a screen, its default widget focused. */
void tb_host_shell_show(tb_host_shell *shell, tb_host_screen screen);
tb_host_screen tb_host_shell_screen(const tb_host_shell *shell);

/* Ask whether to exit to the desktop; Yes calls `exit`. */
void tb_host_shell_ask_exit(tb_host_shell *shell);

/* Say a message in a dialog, as a scene that could not be loaded. */
void tb_host_shell_say(tb_host_shell *shell, const char *title, const char *text);

/* Give it a window event, while a screen shows. True when it took it. */
bool tb_host_shell_event(tb_host_shell *shell, const tb_window_event *event);

/* Give it a navigation action, while a screen shows. */
void tb_host_shell_navigate(tb_host_shell *shell, tb_gui_nav action);

/* Lay it out in the viewport, and handle the input given since. */
void tb_host_shell_update(tb_host_shell *shell, const tb_viewport *viewport, double delta_seconds);

/* Draw the screen shown, between the renderer's begin and end. */
void tb_host_shell_draw(tb_host_shell *shell, tb_renderer *renderer);

/* A color of the look the shell is drawn by, as the player chose it: what
 * the host clears behind the home screen and draws its progress in. */
tb_vec4 tb_host_shell_color(const tb_host_shell *shell, tb_ui_color color);

tb_cursor tb_host_shell_cursor(const tb_host_shell *shell);
tb_gui *tb_host_shell_gui(tb_host_shell *shell);

const char *tb_host_screen_name(tb_host_screen screen);

/* Show the controls' hints at the home screen's foot, as the player's
 * device names them. */
void tb_host_shell_set_hints(tb_host_shell *shell, const char *hints);

/* The home screen's rows, for tests. */
const tb_host_rows *tb_host_shell_rows(const tb_host_shell *shell);

#endif
