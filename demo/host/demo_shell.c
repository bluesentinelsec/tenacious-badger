/* The shell: the home screen, the pause menu and the options from layout
 * files, commands by name, and the questions asked before exiting. */
#include "demo_shell.h"

#include "demo_home.h"

#include "badger/assert.h"
#include "badger/canvas.h"
#include "badger/fmt.h"
#include "badger/memory.h"
#include "badger/options_menu.h"
#include "badger/ui.h"
#include "badger/version.h"

#include <math.h>

/* The size the screens are laid out at, in units. */
#define DEMO_SHELL_WIDTH 1920.0f
#define DEMO_SHELL_HEIGHT 1080.0f

/* Where the version goes, under the home screen. */
#define DEMO_VERSION_PATH "bar/version"

/* Where the hints of the controls go, under the home screen. */
#define DEMO_HINTS_PATH "bar/hints"

/* Bytes of the version's text. */
#define DEMO_VERSION_CAPACITY 96

/* The canvas layer of the shell: over a scene's own GUI, at the default. */
#define DEMO_SHELL_LAYER 400

static const char *const demo_screen_names[DEMO_SCREEN_COUNT] = {"none", "home", "pause",
                                                                 "options"};

/* The screens built from files. */
static const struct
{
    demo_screen screen;
    const char *path;
} demo_screen_files[] = {
    {DEMO_SCREEN_HOME, DEMO_HOME_PATH},
    {DEMO_SCREEN_PAUSE, DEMO_PAUSE_PATH},
    {DEMO_SCREEN_OPTIONS, DEMO_OPTIONS_PATH},
};

#define DEMO_SCREEN_FILES (sizeof(demo_screen_files) / sizeof(demo_screen_files[0]))

/* What a watch of a screen's file is told of a reload: which screen. */
typedef struct demo_screen_watch
{
    demo_shell *shell;
    demo_screen screen;
} demo_screen_watch;

struct demo_shell
{
    demo_shell_options options;
    tb_gui *gui;
    tb_ui_fonts fonts;
    tb_theme *sizes; /* The theme file's, nearer than the look. */
    demo_screen screen;
    demo_screen options_from; /* Where the options go back to. */
    tb_widget screens[DEMO_SCREEN_COUNT];
    demo_screen_watch watches[DEMO_SCREEN_FILES];
    demo_home *home;
    tb_options_menu *menu;
    bool asking; /* The exit question is shown. */
    char version[DEMO_VERSION_CAPACITY];
};

static void demo_shell_trace(const demo_shell *shell, const char *what)
{
    if (shell->options.trace)
    {
        (void)tb_fmt_print("badger-demo: shell: %s\n", what);
    }
}

const char *demo_screen_name(demo_screen screen)
{
    if (screen >= DEMO_SCREEN_COUNT)
    {
        return "";
    }
    return demo_screen_names[screen];
}

void demo_shell_show(demo_shell *shell, demo_screen screen)
{
    const bool changed = screen != shell->screen;

    if (screen == DEMO_SCREEN_OPTIONS && shell->screen != DEMO_SCREEN_OPTIONS)
    {
        shell->options_from = shell->screen;
    }
    shell->screen = screen;
    for (size_t index = 0; index < DEMO_SCREEN_COUNT; index++)
    {
        if (tb_widget_alive(shell->screens[index]))
        {
            tb_widget_set_visible(shell->screens[index], index == (size_t)screen);
        }
    }
    if (screen == DEMO_SCREEN_NONE)
    {
        tb_gui_close_popups(shell->gui);
        tb_gui_clear_focus(shell->gui);
    }
    else if (screen == DEMO_SCREEN_HOME && shell->home != NULL)
    {
        demo_home_focus(shell->home);
    }
    else
    {
        (void)tb_widget_focus_default(shell->screens[screen]);
    }
    if (changed)
    {
        char line[64] = {0};
        (void)tb_fmt_buffer(line, sizeof(line), "screen %s", demo_screen_name(screen));
        demo_shell_trace(shell, line);
    }
}

demo_screen demo_shell_screen(const demo_shell *shell)
{
    return shell->screen;
}

/* ---------------------------------------------------------------------------
 * Questions.
 * ------------------------------------------------------------------------- */

static void demo_shell_on_exit_answer(tb_message_result result, void *user)
{
    demo_shell *const shell = user;

    shell->asking = false;
    if (result == TB_MESSAGE_RESULT_YES)
    {
        demo_shell_trace(shell, "exit confirmed");
        shell->options.callbacks.exit(shell->options.callbacks.user);
        return;
    }
    demo_shell_trace(shell, "exit declined");
    if (shell->screen != DEMO_SCREEN_NONE)
    {
        (void)tb_widget_focus_default(shell->screens[shell->screen]);
    }
}

void demo_shell_ask_exit(demo_shell *shell)
{
    if (shell->asking)
    {
        return;
    }
    shell->asking = true;
    demo_shell_trace(shell, "exit asked");
    (void)tb_gui_message_box(shell->gui, "Exit to desktop?",
                             "Every demo stops, and badger-demo closes.", TB_MESSAGE_YES_NO,
                             demo_shell_on_exit_answer, shell);
}

static void demo_shell_on_said(tb_message_result result, void *user)
{
    demo_shell *const shell = user;

    (void)result;
    if (shell->screen != DEMO_SCREEN_NONE)
    {
        (void)tb_widget_focus_default(shell->screens[shell->screen]);
    }
}

void demo_shell_say(demo_shell *shell, const char *title, const char *text)
{
    (void)tb_gui_message_box(shell->gui, title, text, TB_MESSAGE_OK, demo_shell_on_said, shell);
}

/* ---------------------------------------------------------------------------
 * Commands, by the names the files give them, and Back.
 * ------------------------------------------------------------------------- */

static void demo_shell_resume(demo_shell *shell)
{
    demo_shell_trace(shell, "resume");
    shell->options.callbacks.resume(shell->options.callbacks.user);
}

/* Back, from a screen: home asks whether to exit; the pause menu resumes;
 * the options ask whether to keep changes, then go back. */
static void demo_shell_back(demo_shell *shell)
{
    switch (shell->screen)
    {
    case DEMO_SCREEN_HOME:
        demo_shell_ask_exit(shell);
        return;
    case DEMO_SCREEN_PAUSE:
        demo_shell_resume(shell);
        return;
    case DEMO_SCREEN_OPTIONS:
        tb_options_menu_back(shell->menu);
        return;
    case DEMO_SCREEN_NONE:
    case DEMO_SCREEN_COUNT:
        break;
    }
}

static void demo_shell_on_back_event(const tb_gui_event *event, void *user)
{
    tb_gui_accept_event(event);
    demo_shell_back(user);
}

static void demo_shell_on_back(const tb_gui_event *event, void *user)
{
    (void)event;
    demo_shell_back(user);
}

static void demo_shell_on_resume(const tb_gui_event *event, void *user)
{
    (void)event;
    demo_shell_resume(user);
}

static void demo_shell_on_options(const tb_gui_event *event, void *user)
{
    (void)event;
    demo_shell_show(user, DEMO_SCREEN_OPTIONS);
}

static void demo_shell_on_return_home(const tb_gui_event *event, void *user)
{
    demo_shell *const shell = user;

    (void)event;
    demo_shell_trace(shell, "return home");
    shell->options.callbacks.return_home(shell->options.callbacks.user);
}

static void demo_shell_on_exit(const tb_gui_event *event, void *user)
{
    (void)event;
    demo_shell_ask_exit(user);
}

static void demo_shell_on_toggle_view(const tb_gui_event *event, void *user)
{
    demo_shell *const shell = user;

    (void)event;
    demo_home_toggle_view(shell->home);
    demo_shell_trace(shell, demo_home_listing(shell->home) ? "view list" : "view rows");
}

/* Control+Tab and Control+Shift+Tab, which a gamepad's shoulders give
 * too, switch the home screen's view. */
static void demo_shell_on_home_key(const tb_gui_event *event, void *user)
{
    if (event->key != TB_KEY_TAB || (event->modifiers & TB_MODIFIER_CONTROL) == 0)
    {
        return;
    }
    tb_gui_accept_event(event);
    demo_shell_on_toggle_view(event, user);
}

static void demo_shell_options_closed(void *user)
{
    demo_shell *const shell = user;

    demo_shell_show(shell, shell->options_from);
}

static void demo_shell_options_trace(void *user, const char *what)
{
    demo_shell_trace(user, what);
}

static void demo_shell_chosen(void *user, const demo_entry *entry)
{
    demo_shell *const shell = user;
    char line[160] = {0};

    (void)tb_fmt_buffer(line, sizeof(line), "open %s", entry->name);
    demo_shell_trace(shell, line);
    shell->options.callbacks.play(shell->options.callbacks.user, entry);
}

static void demo_shell_register_commands(demo_shell *shell)
{
    static const struct
    {
        const char *name;
        tb_gui_callback *callback;
    } commands[] = {
        {"resume", demo_shell_on_resume},
        {"options", demo_shell_on_options},
        {"return_home", demo_shell_on_return_home},
        {"exit", demo_shell_on_exit},
        {"back", demo_shell_on_back},
        {"toggle_view", demo_shell_on_toggle_view},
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
static void demo_shell_prepare(demo_shell *shell, demo_screen screen, tb_widget widget)
{
    shell->screens[screen] = widget;
    tb_widget_set_visible(widget, screen == shell->screen);
    if (screen == DEMO_SCREEN_OPTIONS)
    {
        if (shell->menu != NULL)
        {
            tb_options_menu_set_screen(shell->menu, widget);
        }
        return;
    }
    (void)tb_bind(widget, TB_GUI_EVENT_BACK, demo_shell_on_back_event, shell);
    const tb_widget version = tb_widget_find(widget, DEMO_VERSION_PATH);
    if (tb_widget_alive(version))
    {
        (void)tb_widget_set_text(version, shell->version);
    }
    if (screen == DEMO_SCREEN_HOME)
    {
        (void)tb_bind(widget, TB_GUI_EVENT_KEY, demo_shell_on_home_key, shell);
    }
    if (screen == DEMO_SCREEN_HOME && shell->home != NULL)
    {
        demo_home_set_screen(shell->home, widget);
    }
}

static void demo_shell_on_reload(tb_widget widget, const tb_gui_file_error *error, void *user)
{
    const demo_screen_watch *const watch = user;

    if (error != NULL)
    {
        (void)tb_fmt_print_error("badger-demo: %s\n", error->message);
        return;
    }
    demo_shell_prepare(watch->shell, watch->screen, widget);
    if (watch->screen == watch->shell->screen)
    {
        (void)tb_widget_focus_default(widget);
    }
}

static bool demo_shell_load(demo_shell *shell, char error[DEMO_SHELL_ERROR_CAPACITY])
{
    const tb_widget root = tb_gui_root(shell->gui);
    tb_gui_file_error failed = {0};

    if (tb_theme_load_file(shell->sizes, shell->options.content, DEMO_THEME_PATH, &failed) !=
        TB_GUI_FILE_OK)
    {
        (void)tb_fmt_buffer(error, DEMO_SHELL_ERROR_CAPACITY, "%s", failed.message);
        return false;
    }
    (void)tb_widget_set_style_theme(root, shell->sizes);
    for (size_t index = 0; index < DEMO_SCREEN_FILES; index++)
    {
        const demo_screen screen = demo_screen_files[index].screen;
        const char *const path = demo_screen_files[index].path;
        tb_widget made = TB_WIDGET_NONE;
        if (tb_gui_load_file(root, shell->options.content, path, &made, &failed) != TB_GUI_FILE_OK)
        {
            (void)tb_fmt_buffer(error, DEMO_SHELL_ERROR_CAPACITY, "%s", failed.message);
            return false;
        }
        demo_shell_prepare(shell, screen, made);
        shell->watches[index] = (demo_screen_watch){shell, screen};
        if (shell->options.watch)
        {
            (void)tb_gui_watch(made, shell->options.content, path,
                               &(tb_gui_watch_options){.callback = demo_shell_on_reload,
                                                       .user = &shell->watches[index]});
        }
    }
    return true;
}

/* ---------------------------------------------------------------------------
 * The shell.
 * ------------------------------------------------------------------------- */

/* The options menu, whose commands the options' file names, before the
 * file is loaded. */
static void demo_shell_make_options(demo_shell *shell)
{
    const demo_shell_options *const options = &shell->options;
    const tb_options_menu_desc menu = {.settings = options->settings,
                                       .engine = options->engine,
                                       .renderer = options->renderer,
                                       .adapter = options->adapter,
                                       .shader_files = options->shader_files,
                                       .player_path = options->player_path,
                                       .displays = options->displays,
                                       .display_count = options->display_count,
                                       .closed = demo_shell_options_closed,
                                       .trace = demo_shell_options_trace,
                                       .user = shell};

    shell->menu = tb_options_menu_create(shell->gui, &menu);
}

static void demo_shell_make_home(demo_shell *shell)
{
    const demo_shell_options *const options = &shell->options;

    const demo_home_desc home = {.screen = shell->screens[DEMO_SCREEN_HOME],
                                 .entries = options->entries,
                                 .count = options->entry_count,
                                 .categories = options->categories,
                                 .category_count = options->category_count,
                                 .renderer = options->renderer,
                                 .files = options->content,
                                 .chosen = demo_shell_chosen,
                                 .user = shell};

    shell->home = demo_home_create(&home);
}

demo_shell *demo_shell_create(const demo_shell_options *options,
                              char error[DEMO_SHELL_ERROR_CAPACITY])
{
    demo_shell *const shell = tb_calloc(1, sizeof(*shell));
    tb_ui_theme palette = tb_ui_theme_dark();

    error[0] = '\0';
    shell->options = *options;
    shell->screen = DEMO_SCREEN_HOME;
    shell->options_from = DEMO_SCREEN_HOME;
    (void)tb_fmt_buffer(shell->version, sizeof(shell->version), "Tenacious Badger %s",
                        TB_VERSION_STRING);
    if (!tb_ui_fonts_open(options->catalog, NULL, &shell->fonts))
    {
        (void)tb_fmt_buffer(error, DEMO_SHELL_ERROR_CAPACITY,
                            "this build of the engine carries no fonts");
        demo_shell_destroy(shell, NULL);
        return NULL;
    }
    tb_ui_theme_set_fonts(&palette, &shell->fonts);
    shell->gui = tb_gui_create(&(tb_gui_options){.theme = &palette,
                                                 .catalog = options->catalog,
                                                 .style_theme = options->theme,
                                                 .layer = DEMO_SHELL_LAYER});
    tb_gui_set_settings(shell->gui, options->settings);
    demo_shell_register_commands(shell);
    demo_home_register(shell->gui);
    demo_shell_make_options(shell);
    shell->sizes = tb_theme_create();
    const tb_widget root = tb_gui_root(shell->gui);
    (void)tb_grid_column_configure(root, 0, &(tb_grid_track){.weight = 1.0f});
    (void)tb_grid_row_configure(root, 0, &(tb_grid_track){.weight = 1.0f});
    if (!demo_shell_load(shell, error))
    {
        demo_shell_destroy(shell, NULL);
        return NULL;
    }
    demo_shell_make_home(shell);
    demo_shell_show(shell, DEMO_SCREEN_HOME);
    return shell;
}

void demo_shell_destroy(demo_shell *shell, tb_renderer *renderer)
{
    if (shell == NULL)
    {
        return;
    }
    tb_options_menu_destroy(shell->menu);
    demo_home_destroy(shell->home);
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

bool demo_shell_event(demo_shell *shell, const tb_window_event *event)
{
    const tb_window_event_type type = event->type;

    if (shell->screen == DEMO_SCREEN_NONE)
    {
        return false;
    }
    tb_gui_feed_event(shell->gui, event);
    return type == TB_WINDOW_EVENT_KEY_DOWN || type == TB_WINDOW_EVENT_KEY_UP ||
           type == TB_WINDOW_EVENT_TEXT_INPUT || type == TB_WINDOW_EVENT_MOUSE_BUTTON_DOWN ||
           type == TB_WINDOW_EVENT_MOUSE_BUTTON_UP || type == TB_WINDOW_EVENT_MOUSE_WHEEL ||
           type == TB_WINDOW_EVENT_MOUSE_MOVED;
}

void demo_shell_navigate(demo_shell *shell, tb_gui_nav action)
{
    if (shell->screen == DEMO_SCREEN_NONE)
    {
        return;
    }
    tb_gui_feed_navigation(shell->gui, action);
}

void demo_shell_update(demo_shell *shell, const tb_viewport *viewport, double delta_seconds)
{
    /* The screens were designed at 1920 by 1080 units: they are scaled to
     * fit that within the viewport, then by the player's interface scale
     * and text size. */
    const float fit =
        fminf(viewport->size.x / DEMO_SHELL_WIDTH, viewport->size.y / DEMO_SHELL_HEIGHT);

    if (fit > 0.0f)
    {
        const tb_engine_settings *const engine = shell->options.engine;
        const float interface_scale = (float)tb_setting_number(engine->user_interface.scale);
        /* The settings register standard, large and largest in this order. */
        static const float text_factors[] = {1.0f, 1.25f, 1.5f};
        const size_t text_size = tb_setting_choice(engine->accessibility.text_size);
        TB_ASSERT(text_size < sizeof(text_factors) / sizeof(text_factors[0]));
        tb_gui_set_text_scale(shell->gui, text_factors[text_size]);
        tb_gui_set_scale(shell->gui, fit * interface_scale);
    }
    tb_gui_set_viewport(shell->gui, viewport);
    demo_home_update(shell->home, delta_seconds);
    tb_gui_update(shell->gui, delta_seconds);
    tb_options_menu_update(shell->menu);
}

void demo_shell_draw(demo_shell *shell, tb_renderer *renderer)
{
    if (shell->screen == DEMO_SCREEN_NONE)
    {
        return;
    }
    tb_gui_draw(shell->gui, renderer);
}

tb_cursor demo_shell_cursor(const demo_shell *shell)
{
    return tb_gui_cursor(shell->gui);
}

tb_gui *demo_shell_gui(demo_shell *shell)
{
    return shell->gui;
}

void demo_shell_set_hints(demo_shell *shell, const char *hints)
{
    const tb_widget label = tb_widget_find(shell->screens[DEMO_SCREEN_HOME], DEMO_HINTS_PATH);

    if (tb_widget_alive(label) && !tb_text_equal(tb_widget_text(label), tb_text_from_cstr(hints)))
    {
        (void)tb_widget_set_text(label, hints);
    }
}

const demo_rows *demo_shell_rows(const demo_shell *shell)
{
    return demo_home_rows(shell->home);
}
