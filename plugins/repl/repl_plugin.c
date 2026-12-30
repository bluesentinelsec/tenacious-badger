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
#include "badger/dependencies.h"
#include "badger/fmt.h"
#include "badger/gui.h"
#include "badger/host.h"
#include "badger/memory.h"
#include "badger/process.h"
#include "badger/ruby_repl_view.h"
#include "badger/settings.h"

#include <stdbool.h>
#include <stddef.h>

/* Bytes enough for a path. */
#define REPL_PLUGIN_PATH_CAPACITY 4096
/* The history's file under badger's home: the terminal REPL's. */
#define REPL_PLUGIN_HISTORY_FILE "repl_history"
/* The space around the view, in units. */
#define REPL_PLUGIN_MARGIN 12.0f

typedef struct repl_plugin
{
    tb_gui *gui; /* The host's kind: the studio's look, fonts and scale. */
    tb_ruby_repl_view *view;
    /* The REPL's `exit` was seen, and the host asked to return home. */
    bool returned;
} repl_plugin;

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

static bool repl_plugin_create(tb_host_context *context, void **state)
{
    repl_plugin *const plugin = (repl_plugin *)tb_calloc(1, sizeof(*plugin));
    char directory[REPL_PLUGIN_PATH_CAPACITY] = {0};
    char history[REPL_PLUGIN_PATH_CAPACITY] = {0};

    *state = plugin;
    plugin->gui = tb_host_context_create_gui(context);
    if (plugin->gui == NULL)
    {
        return false;
    }
    tb_ruby_repl_view_options options = TB_ZERO;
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
    (void)tb_grid_row_configure(root, 0, TB_TEMPORARY(tb_grid_track, .weight = 1.0f));
    (void)tb_grid_column_configure(root, 0, TB_TEMPORARY(tb_grid_track, .weight = 1.0f));
    (void)tb_grid(tb_ruby_repl_view_widget(plugin->view),
                  TB_TEMPORARY(tb_grid_options, .sticky = TB_STICKY_NSEW,
                               .padx = {REPL_PLUGIN_MARGIN, REPL_PLUGIN_MARGIN},
                               .pady = {REPL_PLUGIN_MARGIN, REPL_PLUGIN_MARGIN}));
    (void)tb_widget_focus(tb_ruby_repl_view_input(plugin->view));
    return true;
}

/* A tool's window: no design size, so that its units are logical pixels
 * over the whole window. Behind it is the look's window color, which the
 * host's GUI clears with. */
static void repl_plugin_enter(tb_host_context *context, void *state)
{
    (void)state;
    tb_host_context_set_whole_window(context, true);
}

static bool repl_plugin_event(tb_host_context *context, void *state, const tb_window_event *event)
{
    repl_plugin *const plugin = (repl_plugin *)state;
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
    repl_plugin *const plugin = (repl_plugin *)state;
    int status = 0;

    tb_host_context_draw_gui(context, plugin->gui, time);
    if (!plugin->returned && tb_ruby_repl_view_ended(plugin->view, &status))
    {
        plugin->returned = true;
        tb_host_context_return_home(context);
    }
}

static void repl_plugin_destroy(tb_host_context *context, void *state)
{
    repl_plugin *const plugin = (repl_plugin *)state;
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
    tb_host_context_destroy_gui(context, plugin->gui);
    tb_free(plugin);
}

static const tb_host_scene repl_plugin_scene = {.create = repl_plugin_create,
                                                .enter = repl_plugin_enter,
                                                .draw = repl_plugin_draw,
                                                .event = repl_plugin_event,
                                                .destroy = repl_plugin_destroy};

/* The plugin's descriptor, which badger's registry lists. */
TB_EXTERN_C const tb_host_plugin badger_plugin_repl = {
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
