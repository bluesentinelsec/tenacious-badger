/* The Ruby REPL plugin: Ruby evaluated as it is typed, in the studio's
 * window. It is badger/ruby_repl_view.h in a host scene, and holds nothing
 * else: a transcript over an input, entries run on a thread
 * of their own, Ctrl+C to stop one, Tab to complete, Ctrl+R to search the
 * history, and Escape to pause when nothing of the REPL's wants it.
 *
 * It reads the scripts of the directory the studio was started in, which
 * `require` finds by their paths, and keeps the history `badger repl`
 * keeps, in repl_history under badger's home. It writes nothing else.
 * `exit` returns home, or ends the studio when the plugin was opened by
 * itself (`badger repl --gui`). */
#include "badger/canvas.h"
#include "badger/dependencies.h"
#include "badger/fmt.h"
#include "badger/gui.h"
#include "badger/host.h"
#include "badger/memory.h"
#include "badger/process.h"
#include "badger/ruby_repl_view.h"
#include "badger/settings.h"
#include "badger/str.h"
#include "badger/ui.h"

#include <stdbool.h>
#include <stddef.h>

/* Bytes enough for a path. */
#define REPL_PLUGIN_PATH_CAPACITY 4096
/* The history's file under badger's home: the terminal REPL's. */
#define REPL_PLUGIN_HISTORY_FILE "repl_history"
/* Bytes enough for a look's name. */
#define REPL_PLUGIN_LOOK_CAPACITY 64
/* The space around the view, in units. */
#define REPL_PLUGIN_MARGIN 12.0f

typedef struct repl_plugin
{
    tb_ui_fonts fonts;
    tb_gui *gui;
    tb_ruby_repl_view *view;
    /* The REPL's `exit` was seen, and the host asked to return home. */
    bool returned;
} repl_plugin;

/* Draw the GUI by the look and the appearance the player chose, as an
 * application of the runner is: a choice made in the options while the
 * REPL is open is followed at once. */
static void repl_plugin_follow_look(tb_host_context *context, repl_plugin *plugin)
{
    const tb_engine_settings *const engine = tb_host_context_engine_settings(context);
    const tb_gui_appearance appearance =
        tb_setting_choice(engine->user_interface.appearance) == (size_t)TB_GUI_APPEARANCE_DARK
            ? TB_GUI_APPEARANCE_DARK
            : TB_GUI_APPEARANCE_LIGHT;
    const tb_gui_look *const current = tb_gui_look_of(plugin->gui);
    char name[REPL_PLUGIN_LOOK_CAPACITY] = {0};

    (void)tb_setting_text(engine->user_interface.look, name, sizeof(name));
    if (current != NULL && tb_str_equal(current->name, name) &&
        tb_gui_appearance_of(plugin->gui) == appearance)
    {
        return;
    }
    /* A look this GUI does not have is the engine's own. */
    if (!tb_gui_set_look(plugin->gui, name, appearance))
    {
        (void)tb_gui_set_look(plugin->gui, TB_GUI_DEFAULT_LOOK, appearance);
    }
}

/* The history's path, under badger's home; false for none, as in a run that
 * is a test or a capture, which reads and keeps nothing. */
static bool repl_plugin_history_path(tb_host_context *context, char *path, size_t capacity)
{
    const tb_engine_settings *const engine = tb_host_context_engine_settings(context);
    char home[REPL_PLUGIN_PATH_CAPACITY] = {0};
    const bool counted = tb_setting_integer(engine->developer.frame_count) > 0;

    if (counted || tb_host_context_launch(context)->card)
    {
        return false;
    }
    if (tb_dependencies_home(home, sizeof(home)) != TB_DEPENDENCIES_OK)
    {
        return false;
    }
    const size_t written = tb_fmt_buffer(path, capacity, "%s/%s", home, REPL_PLUGIN_HISTORY_FILE);
    return written > 0 && written < capacity;
}

/* The GUI the view is a widget of, in the engine's fonts, at the
 * interface's scale. False where the host has no fonts. */
static bool repl_plugin_open_gui(tb_host_context *context, repl_plugin *plugin)
{
    const tb_font_catalog *const catalog = tb_host_context_fonts(context);
    tb_ui_theme palette = tb_ui_theme_dark();

    if (catalog == NULL || !tb_ui_fonts_open(catalog, NULL, &plugin->fonts))
    {
        tb_host_context_log(context,
                            "this build of the engine carries no fonts, so the REPL has no window");
        return false;
    }
    tb_ui_theme_set_fonts(&palette, &plugin->fonts);
    plugin->gui = tb_gui_create(&(tb_gui_options){
        .theme = &palette, .catalog = catalog, .scale = tb_host_context_launch(context)->ui_scale});
    tb_window_system *const system = tb_host_context_window_system(context);
    if (system != NULL)
    {
        tb_gui_use_system_clipboard(plugin->gui, system);
    }
    repl_plugin_follow_look(context, plugin);
    return true;
}

static bool repl_plugin_create(tb_host_context *context, void **state)
{
    repl_plugin *const plugin = tb_calloc(1, sizeof(*plugin));
    char directory[REPL_PLUGIN_PATH_CAPACITY] = {0};
    char history[REPL_PLUGIN_PATH_CAPACITY] = {0};

    *state = plugin;
    if (!repl_plugin_open_gui(context, plugin))
    {
        return false;
    }
    tb_ruby_repl_view_options options = {0};
    const size_t length = tb_process_current_directory(directory, sizeof(directory));
    if (length > 0 && length < sizeof(directory))
    {
        options.repl.directory = directory;
    }
    if (repl_plugin_history_path(context, history, sizeof(history)))
    {
        options.repl.history_path = history;
    }
    const tb_widget root = tb_gui_root(plugin->gui);
    const tb_script_result made = tb_ruby_repl_view_create(root, &options, &plugin->view);
    if (made != TB_SCRIPT_OK)
    {
        tb_host_context_log(context, "the REPL could not be made (%s)",
                            tb_script_result_name(made));
        return false;
    }
    (void)tb_grid_row_configure(root, 0, &(tb_grid_track){.weight = 1.0f});
    (void)tb_grid_column_configure(root, 0, &(tb_grid_track){.weight = 1.0f});
    (void)tb_grid(tb_ruby_repl_view_widget(plugin->view),
                  &(tb_grid_options){.sticky = TB_STICKY_NSEW,
                                     .padx = {REPL_PLUGIN_MARGIN, REPL_PLUGIN_MARGIN},
                                     .pady = {REPL_PLUGIN_MARGIN, REPL_PLUGIN_MARGIN}});
    (void)tb_widget_focus(tb_ruby_repl_view_input(plugin->view));
    return true;
}

/* A tool's window: no design size, so that its units are logical pixels
 * over the whole window, behind it the look's window color. */
static void repl_plugin_enter(tb_host_context *context, void *state)
{
    repl_plugin *const plugin = state;

    tb_host_context_set_whole_window(context, true);
    tb_host_context_set_clear(context, tb_gui_theme(plugin->gui)->colors[TB_UI_COLOR_WINDOW]);
}

static bool repl_plugin_event(tb_host_context *context, void *state, const tb_window_event *event)
{
    repl_plugin *const plugin = state;
    const tb_window_event_type type = event->type;

    (void)context;
    /* Escape is the REPL's while it ends a completion or a search, and the
     * host's otherwise, which pauses. */
    const bool escape = type == TB_WINDOW_EVENT_KEY_DOWN && event->key == TB_KEY_ESCAPE;
    if (escape && !tb_ruby_repl_view_wants_escape(plugin->view))
    {
        return false;
    }
    tb_gui_feed_event(plugin->gui, event);
    return type == TB_WINDOW_EVENT_KEY_DOWN || type == TB_WINDOW_EVENT_TEXT_INPUT ||
           type == TB_WINDOW_EVENT_MOUSE_BUTTON_DOWN || type == TB_WINDOW_EVENT_MOUSE_WHEEL;
}

static void repl_plugin_draw(tb_host_context *context, void *state, const tb_host_time *time)
{
    repl_plugin *const plugin = state;
    tb_renderer *const renderer = tb_host_context_renderer(context);
    tb_window *const window = tb_host_context_window(context);
    int status = 0;

    repl_plugin_follow_look(context, plugin);
    tb_host_context_set_clear(context, tb_gui_theme(plugin->gui)->colors[TB_UI_COLOR_WINDOW]);
    const tb_viewport viewport = tb_renderer_viewport(renderer);
    tb_gui_set_viewport(plugin->gui, &viewport);
    tb_gui_update(plugin->gui, time->frame_seconds);
    tb_gui_draw(plugin->gui, renderer);
    if (window != NULL)
    {
        tb_window_set_cursor(window, time->paused ? TB_CURSOR_ARROW : tb_gui_cursor(plugin->gui));
    }
    if (!plugin->returned && tb_ruby_repl_view_ended(plugin->view, &status))
    {
        plugin->returned = true;
        tb_host_context_return_home(context);
    }
}

static void repl_plugin_destroy(tb_host_context *context, void *state)
{
    repl_plugin *const plugin = state;
    tb_renderer *const renderer = tb_host_context_renderer(context);
    tb_window *const window = tb_host_context_window(context);

    if (plugin == NULL)
    {
        return;
    }
    if (window != NULL)
    {
        tb_window_set_cursor(window, TB_CURSOR_ARROW);
    }
    /* The view first: its thread stops before the GUI it draws in goes. */
    tb_ruby_repl_view_destroy(plugin->view);
    if (plugin->gui != NULL)
    {
        tb_gui_forget_fonts(plugin->gui, renderer);
    }
    tb_gui_destroy(plugin->gui);
    for (size_t font = 0; font < TB_UI_FONT_COUNT; font++)
    {
        if (plugin->fonts.fonts[font] != NULL)
        {
            tb_canvas_forget_font(renderer, plugin->fonts.fonts[font]);
        }
    }
    tb_ui_fonts_close(&plugin->fonts);
    tb_free(plugin);
}

static const tb_host_scene repl_plugin_scene = {.create = repl_plugin_create,
                                                .enter = repl_plugin_enter,
                                                .draw = repl_plugin_draw,
                                                .event = repl_plugin_event,
                                                .destroy = repl_plugin_destroy};

/* The plugin's descriptor, which badger's registry lists. */
const tb_host_plugin badger_plugin_repl = {
    .abi = TB_ABI_VERSION,
    .name = "repl",
    .title = "Ruby REPL",
    .version = "0.1.0",
    .description = "Ruby evaluated as it is typed, as irb does: each entry's value after =>, its "
                   "locals kept for the next, Tab to complete, Ctrl+R to search the history, and "
                   "Ctrl+C to stop an entry that runs.",
    .reads = "Ruby scripts (.rb) of the current directory, by require",
    .writes = "its history, repl_history under badger's home",
    .scene = &repl_plugin_scene,
};
