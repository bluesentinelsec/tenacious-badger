/* The shell: the home screen, the pause menu and the options from layout
 * files, commands by name, and the questions asked before exiting. */
#include "host_shell.h"

#include "host_context.h"
#include "host_home.h"

#include "badger/assert.h"
#include "badger/canvas.h"
#include "badger/fmt.h"
#include "badger/memory.h"
#include "badger/options_menu.h"
#include "badger/ui.h"
#include "badger/version.h"

#include <math.h>

/* The size the screens are laid out at, in units. */
#define TB_HOST_SHELL_WIDTH 1920.0f
#define TB_HOST_SHELL_HEIGHT 1080.0f

/* Where the version goes, under the home screen. */
#define TB_HOST_VERSION_PATH "bar/version"
/* The pause menu's return to the home screen. */
#define TB_HOST_RETURN_HOME_PATH "panel/return_home"

/* Where the hints of the controls go, under the home screen. */
#define TB_HOST_HINTS_PATH "bar/hints"

/* Bytes of the exit question's text. */
#define TB_HOST_EXIT_TEXT_CAPACITY 256

/* Bytes of the version's text. */
#define TB_HOST_VERSION_CAPACITY 96

/* The canvas layer of the shell: over a scene's own GUI, at the default. */
#define TB_HOST_SHELL_LAYER 400
/* The shade over a scene under the shell's menus: under the shell, over a
 * scene's GUI. */
#define TB_HOST_SHELL_SHADE_LAYER (TB_HOST_SHELL_LAYER - 1)

static const char *const tb_host_screen_names[TB_HOST_SCREEN_COUNT] = {"none", "home", "pause",
                                                                       "options"};

/* The screens built from files. */
static const struct
{
    tb_host_screen screen;
    const char *path;
} tb_host_screen_files[] = {
    {TB_HOST_SCREEN_HOME, TB_HOST_HOME_PATH},
    {TB_HOST_SCREEN_PAUSE, TB_HOST_PAUSE_PATH},
    {TB_HOST_SCREEN_OPTIONS, TB_HOST_OPTIONS_PATH},
};

#define TB_HOST_SCREEN_FILES (sizeof(tb_host_screen_files) / sizeof(tb_host_screen_files[0]))

/* What a watch of a screen's file is told of a reload: which screen. */
typedef struct tb_host_screen_watch
{
    tb_host_shell *shell;
    tb_host_screen screen;
} tb_host_screen_watch;

struct tb_host_shell
{
    tb_host_shell_options options;
    tb_gui *gui;
    tb_ui_fonts fonts;
    tb_theme *sizes; /* The theme file's, nearer than the look. */
    tb_host_screen screen;
    tb_host_screen options_from; /* Where the options go back to. */
    tb_widget screens[TB_HOST_SCREEN_COUNT];
    tb_host_screen_watch watches[TB_HOST_SCREEN_FILES];
    tb_host_home *home;
    tb_options_menu *menu;
    bool asking; /* The exit question is shown. */
    char version[TB_HOST_VERSION_CAPACITY];
};

static void tb_host_shell_trace(const tb_host_shell *shell, const char *what)
{
    if (shell->options.trace)
    {
        (void)tb_fmt_print("%s: shell: %s\n", shell->options.name, what);
    }
}

const char *tb_host_screen_name(tb_host_screen screen)
{
    if (screen >= TB_HOST_SCREEN_COUNT)
    {
        return "";
    }
    return tb_host_screen_names[screen];
}

void tb_host_shell_show(tb_host_shell *shell, tb_host_screen screen)
{
    const bool changed = screen != shell->screen;

    if (screen == TB_HOST_SCREEN_OPTIONS && shell->screen != TB_HOST_SCREEN_OPTIONS)
    {
        shell->options_from = shell->screen;
    }
    shell->screen = screen;
    for (size_t index = 0; index < TB_HOST_SCREEN_COUNT; index++)
    {
        if (tb_widget_alive(shell->screens[index]))
        {
            tb_widget_set_visible(shell->screens[index], index == (size_t)screen);
        }
    }
    if (screen == TB_HOST_SCREEN_NONE)
    {
        tb_gui_close_popups(shell->gui);
        tb_gui_clear_focus(shell->gui);
    }
    else if (screen == TB_HOST_SCREEN_HOME && shell->home != NULL)
    {
        tb_host_home_focus(shell->home);
    }
    else
    {
        (void)tb_widget_focus_default(shell->screens[screen]);
    }
    if (changed)
    {
        char line[64] = {0};
        (void)tb_fmt_buffer(line, sizeof(line), "screen %s", tb_host_screen_name(screen));
        tb_host_shell_trace(shell, line);
    }
}

tb_host_screen tb_host_shell_screen(const tb_host_shell *shell)
{
    return shell->screen;
}

/* ---------------------------------------------------------------------------
 * Questions.
 * ------------------------------------------------------------------------- */

static void tb_host_shell_on_exit_answer(tb_message_result result, void *user)
{
    tb_host_shell *const shell = (tb_host_shell *)user;

    shell->asking = false;
    if (result == TB_MESSAGE_RESULT_YES)
    {
        tb_host_shell_trace(shell, "exit confirmed");
        shell->options.callbacks.exit(shell->options.callbacks.user);
        return;
    }
    tb_host_shell_trace(shell, "exit declined");
    if (shell->screen != TB_HOST_SCREEN_NONE)
    {
        (void)tb_widget_focus_default(shell->screens[shell->screen]);
    }
}

void tb_host_shell_ask_exit(tb_host_shell *shell)
{
    if (shell->asking)
    {
        return;
    }
    shell->asking = true;
    tb_host_shell_trace(shell, "exit asked");
    char text[TB_HOST_EXIT_TEXT_CAPACITY] = {0};
    (void)tb_fmt_buffer(text, sizeof(text),
                        shell->options.alone ? "%s closes." : "Every demo stops, and %s closes.",
                        shell->options.title != NULL ? shell->options.title : shell->options.name);
    (void)tb_gui_message_box(shell->gui, "Exit to desktop?", text, TB_MESSAGE_YES_NO,
                             tb_host_shell_on_exit_answer, shell);
}

static void tb_host_shell_on_said(tb_message_result result, void *user)
{
    tb_host_shell *const shell = (tb_host_shell *)user;

    (void)result;
    if (shell->screen != TB_HOST_SCREEN_NONE)
    {
        (void)tb_widget_focus_default(shell->screens[shell->screen]);
    }
}

void tb_host_shell_say(tb_host_shell *shell, const char *title, const char *text)
{
    (void)tb_gui_message_box(shell->gui, title, text, TB_MESSAGE_OK, tb_host_shell_on_said, shell);
}

/* ---------------------------------------------------------------------------
 * Commands, by the names the files give them, and Back.
 * ------------------------------------------------------------------------- */

static void tb_host_shell_resume(tb_host_shell *shell)
{
    tb_host_shell_trace(shell, "resume");
    shell->options.callbacks.resume(shell->options.callbacks.user);
}

/* Back, from a screen: home asks whether to exit; the pause menu resumes;
 * the options ask whether to keep changes, then go back. */
static void tb_host_shell_back(tb_host_shell *shell)
{
    switch (shell->screen)
    {
    case TB_HOST_SCREEN_HOME:
        tb_host_shell_ask_exit(shell);
        return;
    case TB_HOST_SCREEN_PAUSE:
        tb_host_shell_resume(shell);
        return;
    case TB_HOST_SCREEN_OPTIONS:
        tb_options_menu_back(shell->menu);
        return;
    case TB_HOST_SCREEN_NONE:
    case TB_HOST_SCREEN_COUNT:
        break;
    }
}

static void tb_host_shell_on_back_event(const tb_gui_event *event, void *user)
{
    tb_gui_accept_event(event);
    tb_host_shell_back((tb_host_shell *)user);
}

static void tb_host_shell_on_back(const tb_gui_event *event, void *user)
{
    (void)event;
    tb_host_shell_back((tb_host_shell *)user);
}

static void tb_host_shell_on_resume(const tb_gui_event *event, void *user)
{
    (void)event;
    tb_host_shell_resume((tb_host_shell *)user);
}

static void tb_host_shell_on_options(const tb_gui_event *event, void *user)
{
    (void)event;
    tb_host_shell_show((tb_host_shell *)user, TB_HOST_SCREEN_OPTIONS);
}

static void tb_host_shell_on_return_home(const tb_gui_event *event, void *user)
{
    tb_host_shell *const shell = (tb_host_shell *)user;

    (void)event;
    tb_host_shell_trace(shell, "return home");
    shell->options.callbacks.return_home(shell->options.callbacks.user);
}

static void tb_host_shell_on_exit(const tb_gui_event *event, void *user)
{
    (void)event;
    tb_host_shell_ask_exit((tb_host_shell *)user);
}

static void tb_host_shell_on_toggle_view(const tb_gui_event *event, void *user)
{
    tb_host_shell *const shell = (tb_host_shell *)user;

    (void)event;
    tb_host_home_toggle_view(shell->home);
    tb_host_shell_trace(shell, tb_host_home_listing(shell->home) ? "view list" : "view rows");
}

/* Control+Tab and Control+Shift+Tab, which a gamepad's shoulders give
 * too, switch the home screen's view. */
static void tb_host_shell_on_home_key(const tb_gui_event *event, void *user)
{
    if (event->key != TB_KEY_TAB || (event->modifiers & TB_MODIFIER_CONTROL) == 0)
    {
        return;
    }
    tb_gui_accept_event(event);
    tb_host_shell_on_toggle_view(event, user);
}

static void tb_host_shell_options_closed(void *user)
{
    tb_host_shell *const shell = (tb_host_shell *)user;

    tb_host_shell_show(shell, shell->options_from);
}

static void tb_host_shell_options_trace(void *user, const char *what)
{
    tb_host_shell_trace((const tb_host_shell *)user, what);
}

static void tb_host_shell_chosen(void *user, const tb_host_entry *entry)
{
    tb_host_shell *const shell = (tb_host_shell *)user;
    char line[160] = {0};

    (void)tb_fmt_buffer(line, sizeof(line), "open %s", entry->name);
    tb_host_shell_trace(shell, line);
    shell->options.callbacks.play(shell->options.callbacks.user, entry);
}

static void tb_host_shell_register_commands(tb_host_shell *shell)
{
    static const struct
    {
        const char *name;
        tb_gui_callback *callback;
    } commands[] = {
        {"resume", tb_host_shell_on_resume},
        {"options", tb_host_shell_on_options},
        {"return_home", tb_host_shell_on_return_home},
        {"exit", tb_host_shell_on_exit},
        {"back", tb_host_shell_on_back},
        {"toggle_view", tb_host_shell_on_toggle_view},
    };

    for (size_t index = 0; index < sizeof(commands) / sizeof(commands[0]); index++)
    {
        (void)tb_gui_register_command(shell->gui, commands[index].name, commands[index].callback,
                                      shell);
    }
}

/* ---------------------------------------------------------------------------
 * Loading the files.
 * ------------------------------------------------------------------------- */

/* What code gives a screen built from its file. */
static void tb_host_shell_prepare(tb_host_shell *shell, tb_host_screen screen, tb_widget widget)
{
    shell->screens[screen] = widget;
    tb_widget_set_visible(widget, screen == shell->screen);
    if (screen == TB_HOST_SCREEN_OPTIONS)
    {
        if (shell->menu != NULL)
        {
            tb_options_menu_set_screen(shell->menu, widget);
        }
        return;
    }
    (void)tb_bind(widget, TB_GUI_EVENT_BACK, tb_host_shell_on_back_event, shell);
    const tb_widget version = tb_widget_find(widget, TB_HOST_VERSION_PATH);
    if (tb_widget_alive(version))
    {
        (void)tb_widget_set_text(version, shell->version);
    }
    if (screen == TB_HOST_SCREEN_PAUSE && shell->options.alone)
    {
        const tb_widget home = tb_widget_find(widget, TB_HOST_RETURN_HOME_PATH);
        if (tb_widget_alive(home))
        {
            tb_widget_set_visible(home, false);
        }
    }
    if (screen == TB_HOST_SCREEN_HOME)
    {
        (void)tb_bind(widget, TB_GUI_EVENT_KEY, tb_host_shell_on_home_key, shell);
    }
    if (screen == TB_HOST_SCREEN_HOME && shell->home != NULL)
    {
        tb_host_home_set_screen(shell->home, widget);
    }
}

static void tb_host_shell_on_reload(tb_widget widget, const tb_gui_file_error *error, void *user)
{
    const tb_host_screen_watch *const watch = (const tb_host_screen_watch *)user;

    if (error != NULL)
    {
        (void)tb_fmt_print_error("%s: %s\n", watch->shell->options.name, error->message);
        return;
    }
    tb_host_shell_prepare(watch->shell, watch->screen, widget);
    if (watch->screen == watch->shell->screen)
    {
        (void)tb_widget_focus_default(widget);
    }
}

static bool tb_host_shell_load(tb_host_shell *shell, char error[TB_HOST_SHELL_ERROR_CAPACITY])
{
    const tb_widget root = tb_gui_root(shell->gui);
    tb_gui_file_error failed = TB_ZERO;

    if (tb_theme_load_file(shell->sizes, shell->options.content, TB_HOST_THEME_PATH, &failed) !=
        TB_GUI_FILE_OK)
    {
        (void)tb_fmt_buffer(error, TB_HOST_SHELL_ERROR_CAPACITY, "%s", failed.message);
        return false;
    }
    (void)tb_widget_set_style_theme(root, shell->sizes);
    for (size_t index = 0; index < TB_HOST_SCREEN_FILES; index++)
    {
        const tb_host_screen screen = tb_host_screen_files[index].screen;
        const char *const path = tb_host_screen_files[index].path;
        tb_widget made = TB_WIDGET_NONE;
        if (tb_gui_load_file(root, shell->options.content, path, &made, &failed) != TB_GUI_FILE_OK)
        {
            (void)tb_fmt_buffer(error, TB_HOST_SHELL_ERROR_CAPACITY, "%s", failed.message);
            return false;
        }
        tb_host_shell_prepare(shell, screen, made);
        shell->watches[index] = (tb_host_screen_watch){shell, screen};
        if (shell->options.watch)
        {
            (void)tb_gui_watch(made, shell->options.content, path,
                               TB_TEMPORARY(tb_gui_watch_options,
                                            .callback = tb_host_shell_on_reload,
                                            .user = &shell->watches[index]));
        }
    }
    return true;
}

/* ---------------------------------------------------------------------------
 * The shell.
 * ------------------------------------------------------------------------- */

/* The options menu, whose commands the options' file names, before the
 * file is loaded. */
static void tb_host_shell_make_options(tb_host_shell *shell)
{
    const tb_host_shell_options *const options = &shell->options;
    const tb_options_menu_desc menu = {.settings = options->settings,
                                       .engine = options->engine,
                                       .renderer = options->renderer,
                                       .adapter = options->adapter,
                                       .shader_files = options->shader_files,
                                       .player_path = options->player_path,
                                       .displays = options->displays,
                                       .display_count = options->display_count,
                                       .closed = tb_host_shell_options_closed,
                                       .trace = tb_host_shell_options_trace,
                                       .user = shell};

    shell->menu = tb_options_menu_create(shell->gui, &menu);
}

static void tb_host_shell_make_home(tb_host_shell *shell)
{
    const tb_host_shell_options *const options = &shell->options;

    const tb_host_home_desc home = {.screen = shell->screens[TB_HOST_SCREEN_HOME],
                                    .entries = options->entries,
                                    .count = options->entry_count,
                                    .categories = options->categories,
                                    .category_count = options->category_count,
                                    .renderer = options->renderer,
                                    .files = options->content,
                                    .chosen = tb_host_shell_chosen,
                                    .user = shell};

    shell->home = tb_host_home_create(&home);
}

tb_host_shell *tb_host_shell_create(const tb_host_shell_options *options,
                                    char error[TB_HOST_SHELL_ERROR_CAPACITY])
{
    tb_host_shell *const shell = (tb_host_shell *)tb_calloc(1, sizeof(*shell));
    tb_ui_theme palette = tb_ui_theme_dark();

    error[0] = '\0';
    shell->options = *options;
    shell->screen = TB_HOST_SCREEN_HOME;
    shell->options_from = TB_HOST_SCREEN_HOME;
    (void)tb_fmt_buffer(shell->version, sizeof(shell->version), "Tenacious Badger %s",
                        TB_VERSION_STRING);
    if (!tb_ui_fonts_open(options->catalog, NULL, &shell->fonts))
    {
        (void)tb_fmt_buffer(error, TB_HOST_SHELL_ERROR_CAPACITY,
                            "this build of the engine carries no fonts");
        tb_host_shell_destroy(shell, NULL);
        return NULL;
    }
    tb_ui_theme_set_fonts(&palette, &shell->fonts);
    shell->gui =
        tb_gui_create(TB_TEMPORARY(tb_gui_options, .theme = &palette, .catalog = options->catalog,
                                   .layer = TB_HOST_SHELL_LAYER));
    tb_gui_set_settings(shell->gui, options->settings);
    /* Drawn by the look the player chose, as every plugin's GUI is, so the
     * studio looks the same wherever it is. */
    (void)tb_gui_follow_look_settings(shell->gui, options->engine);
    /* Copy and Paste in the shell's text reach other programs where the
     * host has a window; the GUI's own clipboard stands in where it has
     * none, or where the system's cannot be used. */
    tb_gui_use_system_clipboard(shell->gui, options->window_system);
    tb_host_shell_register_commands(shell);
    tb_host_home_register(shell->gui);
    tb_host_shell_make_options(shell);
    shell->sizes = tb_theme_create();
    const tb_widget root = tb_gui_root(shell->gui);
    (void)tb_grid_column_configure(root, 0, TB_TEMPORARY(tb_grid_track, .weight = 1.0f));
    (void)tb_grid_row_configure(root, 0, TB_TEMPORARY(tb_grid_track, .weight = 1.0f));
    if (!tb_host_shell_load(shell, error))
    {
        tb_host_shell_destroy(shell, NULL);
        return NULL;
    }
    tb_host_shell_make_home(shell);
    tb_host_shell_show(shell, TB_HOST_SCREEN_HOME);
    return shell;
}

void tb_host_shell_destroy(tb_host_shell *shell, tb_renderer *renderer)
{
    if (shell == NULL)
    {
        return;
    }
    tb_options_menu_destroy(shell->menu);
    tb_host_home_destroy(shell->home);
    if (renderer != NULL && shell->gui != NULL)
    {
        tb_gui_forget_fonts(shell->gui, renderer);
        for (size_t font = 0; font < TB_UI_FONT_COUNT; font++)
        {
            if (shell->fonts.fonts[font] != NULL)
            {
                tb_canvas_forget_font(renderer, shell->fonts.fonts[font]);
            }
        }
    }
    tb_gui_destroy(shell->gui);
    tb_theme_destroy(shell->sizes);
    tb_ui_fonts_close(&shell->fonts);
    tb_free(shell);
}

bool tb_host_shell_event(tb_host_shell *shell, const tb_window_event *event)
{
    const tb_window_event_type type = event->type;

    if (shell->screen == TB_HOST_SCREEN_NONE)
    {
        return false;
    }
    tb_gui_feed_event(shell->gui, event);
    return type == TB_WINDOW_EVENT_KEY_DOWN || type == TB_WINDOW_EVENT_KEY_UP ||
           type == TB_WINDOW_EVENT_TEXT_INPUT || type == TB_WINDOW_EVENT_MOUSE_BUTTON_DOWN ||
           type == TB_WINDOW_EVENT_MOUSE_BUTTON_UP || type == TB_WINDOW_EVENT_MOUSE_WHEEL ||
           type == TB_WINDOW_EVENT_MOUSE_MOVED;
}

void tb_host_shell_navigate(tb_host_shell *shell, tb_gui_nav action)
{
    if (shell->screen == TB_HOST_SCREEN_NONE)
    {
        return;
    }
    tb_gui_feed_navigation(shell->gui, action);
}

void tb_host_shell_update(tb_host_shell *shell, const tb_viewport *viewport, double delta_seconds)
{
    /* The screens were designed at 1920 by 1080 units: they are scaled to
     * fit that within the viewport, then by the player's interface scale
     * and text size. */
    const float fit =
        fminf(viewport->size.x / TB_HOST_SHELL_WIDTH, viewport->size.y / TB_HOST_SHELL_HEIGHT);

    if (fit > 0.0f)
    {
        const tb_engine_settings *const engine = shell->options.engine;
        const float interface_scale = (float)tb_setting_number(engine->user_interface.scale);
        tb_gui_set_text_scale(shell->gui, tb_host_text_scale(engine));
        tb_gui_set_scale(shell->gui, fit * interface_scale);
    }
    (void)tb_gui_follow_look_settings(shell->gui, shell->options.engine);
    tb_gui_set_viewport(shell->gui, viewport);
    tb_host_home_update(shell->home, delta_seconds);
    tb_gui_update(shell->gui, delta_seconds);
    tb_options_menu_update(shell->menu);
}

/* Whether the screen shown is over a scene: the pause menu, or the options
 * opened from it. */
static bool tb_host_shell_over_scene(const tb_host_shell *shell)
{
    if (shell->screen == TB_HOST_SCREEN_PAUSE)
    {
        return true;
    }
    return shell->screen == TB_HOST_SCREEN_OPTIONS && shell->options_from == TB_HOST_SCREEN_PAUSE;
}

void tb_host_shell_draw(tb_host_shell *shell, tb_renderer *renderer)
{
    if (shell->screen == TB_HOST_SCREEN_NONE)
    {
        return;
    }
    /* A scene under a menu is dimmed by the look's shadow, as a sheet dims
     * the window it is over, so that the menu reads over a tool's own
     * panels as well as over a game. */
    if (tb_host_shell_over_scene(shell))
    {
        const tb_viewport viewport = tb_renderer_viewport(renderer);
        const tb_canvas_view whole = tb_canvas_view_viewport(&viewport);
        tb_canvas_set_view(renderer, &whole);
        tb_canvas_set_layer(renderer, TB_HOST_SHELL_SHADE_LAYER);
        tb_canvas_fill_rect(renderer,
                            (tb_canvas_rect){0.0f, 0.0f, viewport.size.x, viewport.size.y},
                            tb_host_shell_color(shell, TB_UI_COLOR_SHADOW));
    }
    tb_gui_draw(shell->gui, renderer);
}

tb_vec4 tb_host_shell_color(const tb_host_shell *shell, tb_ui_color color)
{
    TB_ASSERT((size_t)color < TB_UI_COLOR_COUNT);
    return tb_gui_theme(shell->gui)->colors[color];
}

tb_cursor tb_host_shell_cursor(const tb_host_shell *shell)
{
    return tb_gui_cursor(shell->gui);
}

tb_gui *tb_host_shell_gui(tb_host_shell *shell)
{
    return shell->gui;
}

void tb_host_shell_set_hints(tb_host_shell *shell, const char *hints)
{
    const tb_widget label = tb_widget_find(shell->screens[TB_HOST_SCREEN_HOME], TB_HOST_HINTS_PATH);

    if (tb_widget_alive(label) && !tb_text_equal(tb_widget_text(label), tb_text_from_cstr(hints)))
    {
        (void)tb_widget_set_text(label, hints);
    }
}

const tb_host_rows *tb_host_shell_rows(const tb_host_shell *shell)
{
    return tb_host_home_rows(shell->home);
}
