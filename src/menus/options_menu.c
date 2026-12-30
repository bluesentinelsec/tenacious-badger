/* An options menu over the engine's settings: Apply, Revert, Defaults and
 * Back for a screen whose widgets a layout file binds to the settings, the
 * graphics device switched at once, and what code fills in. */
#include "badger/options_menu.h"

#include "menus_text.h"
#include "options_graphics.h"

#include "badger/fmt.h"
#include "badger/fs.h"
#include "badger/memory.h"
#include "badger/rhi.h"
#include "badger/str.h"
#include "badger/text.h"

#include <string.h>

/* Where the screen's widgets are, under it. */
#define TB_OPTIONS_MONITOR_PATH "panel/tabs/display/monitor"
#define TB_OPTIONS_SWITCH_PATH "panel/tabs/graphics/switch_renderer"
#define TB_OPTIONS_STATUS_PATH "panel/bar/status"
#define TB_OPTIONS_BINDINGS_PATH "panel/tabs/controls/bindings"
#define TB_OPTIONS_BINDINGS_HEADING_PATH "panel/tabs/controls/bindings_heading"

/* No row of the bindings listens for a key. */
#define TB_OPTIONS_NOT_LISTENING SIZE_MAX

/* Units around a row of the bindings: between its label and its key, and
 * above and below it. */
#define TB_OPTIONS_BINDING_GAP 16.0f
#define TB_OPTIONS_BINDING_SPACING 3.0f

/* Bytes of what the menu traces of a binding. */
#define TB_OPTIONS_TRACE_CAPACITY 160

/* The commands a screen's buttons name. */
#define TB_OPTIONS_COMMAND_COUNT 5

/* Bytes of the displays' list, of a line of it, and of the switch's text. */
#define TB_OPTIONS_DISPLAYS_CAPACITY 2048
#define TB_OPTIONS_LINE_CAPACITY 192
#define TB_OPTIONS_SWITCH_CAPACITY 64

struct tb_options_menu
{
    tb_gui *gui;
    tb_options_menu_desc desc;
    tb_options_menu_strings strings; /* Each the game's, or the engine's own. */
    /* The commands the menu registered, which it unregisters: one of a name
     * the GUI had already is another's. */
    bool registered[TB_OPTIONS_COMMAND_COUNT];
    bool pending_shown;                  /* The status line says changes wait. */
    struct tb_options_binding *bindings; /* The rows of the Controls tab's bindings. */
    size_t binding_count;
    size_t listening; /* The row that listens for a key, or none. */
    tb_options_graphics graphics;
};

/* A row of the bindings: a mapping of a context, and the button that shows
 * its key. */
typedef struct tb_options_binding
{
    tb_options_menu *menu;
    tb_input_context context;
    size_t mapping;
    tb_widget button;
} tb_options_binding;

/* The engine's own text, in English. */
static const tb_options_menu_strings tb_options_default_strings = {
    .pending = "Changes not applied",
    .keep_title = "Keep your changes?",
    .keep_text = "Some options were changed and not applied.",
    .not_applied_title = "Not applied",
    .not_applied_text = "A value was out of its range, and kept as it was.",
    .unavailable_title = "Renderer unavailable",
    .switch_to = "Switch to {backend}",
    .press_a_key = "Press a key...",
    .unbound = "Unbound",
    .reset_bindings = "Reset bindings",
};

static const char *tb_options_text_or(const char *given, const char *fallback)
{
    return given != NULL ? given : fallback;
}

const char *tb_options_menu_layout(size_t *length)
{
    if (length != NULL)
    {
        *length = tb_menus_layout_options_length;
    }
    return tb_menus_layout_options;
}

static void tb_options_trace(const tb_options_menu *menu, const char *what)
{
    if (menu->desc.trace != NULL)
    {
        menu->desc.trace(menu->desc.user, what);
    }
}

static void tb_options_on_message(tb_message_result result, void *user)
{
    (void)result;
    (void)user;
}

/* ---------------------------------------------------------------------------
 * The renderer's backend.
 * ------------------------------------------------------------------------- */

/* The backend after the renderer's in this build; null for none, or no
 * renderer that presents. */
static tb_rhi_backend tb_options_next_backend(const tb_options_menu *menu)
{
    tb_rhi_device_info info = TB_ZERO;

    if (menu->desc.renderer == NULL)
    {
        return TB_RHI_BACKEND_NULL;
    }
    /* coverage-off: switching needs a renderer that presents, which the engine's headless
     * tests have not; badger's tests switch in a window */
    tb_rhi_device_info_of(tb_renderer_device(menu->desc.renderer), &info);
    if (info.backend == TB_RHI_BACKEND_NULL)
    {
        return TB_RHI_BACKEND_NULL;
    }
    for (unsigned step = 1; step < TB_RHI_BACKEND_COUNT; step++)
    {
        const tb_rhi_backend next =
            (tb_rhi_backend)(((unsigned)info.backend + step) % TB_RHI_BACKEND_COUNT);
        if (next != TB_RHI_BACKEND_NULL && next != TB_RHI_BACKEND_AUTOMATIC &&
            tb_rhi_backend_implemented(next))
        {
            return next;
        }
    }
    return TB_RHI_BACKEND_NULL;
    /* coverage-on */
}

/* The switch says which backend it moves to, and hides without one. */
static void tb_options_show_switch(const tb_options_menu *menu)
{
    const tb_widget button = tb_widget_find(menu->desc.screen, TB_OPTIONS_SWITCH_PATH);
    const tb_rhi_backend next = tb_options_next_backend(menu);
    char text[TB_OPTIONS_SWITCH_CAPACITY] = {0};

    if (!tb_widget_alive(button))
    {
        return;
    }
    tb_widget_set_visible(button, next != TB_RHI_BACKEND_NULL);
    if (next == TB_RHI_BACKEND_NULL)
    {
        return;
    }
    /* coverage-off: switching needs a renderer that presents, which the engine's headless
     * tests have not; badger's tests switch in a window */
    (void)tb_menus_fill(text, sizeof(text), menu->strings.switch_to,
                        TB_TEMPORARY(tb_menus_place, "{backend}", tb_rhi_backend_name(next)), 1);
    if (!tb_text_equal(tb_widget_text(button), tb_text_from_cstr(text)))
    {
        (void)tb_widget_set_text(button, text);
    }
    /* coverage-on */
}

bool tb_options_menu_switch_renderer(tb_options_menu *menu)
{
    tb_rhi_device_options options = {.adapter = menu->desc.adapter};
    tb_rhi_error error = TB_RHI_ERROR_INIT;
    char what[TB_OPTIONS_SWITCH_CAPACITY] = {0};

    tb_engine_settings_device_options(menu->desc.engine, &options);
    options.backend = tb_options_next_backend(menu);
    if (options.backend == TB_RHI_BACKEND_NULL)
    {
        return false;
    }
    /* coverage-off: switching needs a renderer that presents, which the engine's headless
     * tests have not; badger's tests switch in a window */
    if (tb_renderer_switch_device(menu->desc.renderer, &options, menu->desc.shader_files, &error) !=
        TB_RHI_OK)
    {
        (void)tb_gui_message_box(menu->gui, menu->strings.unavailable_title, error.message,
                                 TB_MESSAGE_OK, tb_options_on_message, menu);
        return false;
    }
    (void)tb_setting_set_choice(menu->desc.engine->graphics.renderer, (size_t)options.backend);
    (void)tb_fmt_buffer(what, sizeof(what), "renderer switched to %s",
                        tb_rhi_backend_name(options.backend));
    tb_options_trace(menu, what);
    tb_options_show_switch(menu);
    return true;
    /* coverage-on */
}

/* ---------------------------------------------------------------------------
 * Apply, Revert, Defaults, and Back.
 * ------------------------------------------------------------------------- */

bool tb_options_menu_apply(tb_options_menu *menu)
{
    const bool applied = tb_gui_apply_settings(menu->gui);
    const char *const path = menu->desc.player_path;

    tb_options_trace(menu, "options applied");
    if (path != NULL)
    {
        const tb_fs_result saved = tb_settings_save_file(
            menu->desc.settings, TB_LITERAL(tb_path_view){path, tb_str_length(path)});
        /* coverage-off: only a file system that refuses the player's own
         * directory fails to save */
        if (saved != TB_FS_OK)
        {
            (void)tb_fmt_print_error("the settings could not be saved to %s: %s\n", path,
                                     tb_fs_result_name(saved));
            tb_options_trace(menu, "options not saved");
        }
        /* coverage-on */
    }
    /* coverage-off: a variable bound to a setting refuses what the setting
     * would, so only a setting whose range changed after binding refuses */
    if (!applied)
    {
        (void)tb_gui_message_box(menu->gui, menu->strings.not_applied_title,
                                 menu->strings.not_applied_text, TB_MESSAGE_OK,
                                 tb_options_on_message, menu);
    }
    /* coverage-on */
    return applied;
}

void tb_options_menu_revert(tb_options_menu *menu)
{
    tb_gui_revert_settings(menu->gui);
    tb_options_trace(menu, "options reverted");
}

void tb_options_menu_restore_defaults(tb_options_menu *menu)
{
    tb_gui_restore_default_settings(menu->gui);
    tb_options_trace(menu, "options set to their defaults");
}

static void tb_options_close(tb_options_menu *menu)
{
    if (menu->desc.closed != NULL)
    {
        menu->desc.closed(menu->desc.user);
    }
}

static void tb_options_on_keep(tb_message_result result, void *user)
{
    tb_options_menu *const menu = (tb_options_menu *)user;

    if (result == TB_MESSAGE_RESULT_CANCEL)
    {
        (void)tb_widget_focus_default(menu->desc.screen);
        return;
    }
    if (result == TB_MESSAGE_RESULT_YES)
    {
        (void)tb_options_menu_apply(menu);
    }
    else
    {
        tb_options_menu_revert(menu);
    }
    tb_options_close(menu);
}

void tb_options_menu_back(tb_options_menu *menu)
{
    if (tb_gui_settings_pending(menu->gui))
    {
        (void)tb_gui_message_box(menu->gui, menu->strings.keep_title, menu->strings.keep_text,
                                 TB_MESSAGE_YES_NO_CANCEL, tb_options_on_keep, menu);
        return;
    }
    tb_options_close(menu);
}

/* ---------------------------------------------------------------------------
 * Commands, by the names the layout file gives them.
 * ------------------------------------------------------------------------- */

static void tb_options_on_apply(const tb_gui_event *event, void *user)
{
    (void)event;
    (void)tb_options_menu_apply((tb_options_menu *)user);
}

static void tb_options_on_revert(const tb_gui_event *event, void *user)
{
    (void)event;
    tb_options_menu_revert((tb_options_menu *)user);
}

static void tb_options_on_defaults(const tb_gui_event *event, void *user)
{
    (void)event;
    tb_options_menu_restore_defaults((tb_options_menu *)user);
}

static void tb_options_on_switch(const tb_gui_event *event, void *user)
{
    (void)event;
    (void)tb_options_menu_switch_renderer((tb_options_menu *)user);
}

static void tb_options_on_back(const tb_gui_event *event, void *user)
{
    (void)event;
    tb_options_menu_back((tb_options_menu *)user);
}

static void tb_options_on_back_event(const tb_gui_event *event, void *user)
{
    tb_gui_accept_event(event);
    tb_options_menu_back((tb_options_menu *)user);
}

static const struct
{
    const char *name;
    tb_gui_callback *callback;
} tb_options_commands[TB_OPTIONS_COMMAND_COUNT] = {
    {"apply_options", tb_options_on_apply},      {"revert_options", tb_options_on_revert},
    {"default_options", tb_options_on_defaults}, {"switch_renderer", tb_options_on_switch},
    {"back_options", tb_options_on_back},
};

/* ---------------------------------------------------------------------------
 * The screen.
 * ------------------------------------------------------------------------- */

/* The displays' names, for the monitor's list: as the system names each, or
 * by its number, the primary marked. */
static void tb_options_name_displays(const tb_options_menu *menu)
{
    const tb_widget list = tb_widget_find(menu->desc.screen, TB_OPTIONS_MONITOR_PATH);
    char names[TB_OPTIONS_DISPLAYS_CAPACITY] = {0};
    size_t used = 0;

    if (!tb_widget_alive(list) || menu->desc.display_count == 0)
    {
        return;
    }
    for (size_t index = 0; index < menu->desc.display_count; index++)
    {
        const tb_display *const display = &menu->desc.displays[index];
        const char *const name = display->name[0] != '\0' ? display->name : "Display";
        char line[TB_OPTIONS_LINE_CAPACITY] = {0};
        (void)tb_fmt_buffer(line, sizeof(line), "%s%zu: %s%s", index > 0 ? "\n" : "", index + 1,
                            name, display->primary ? " (primary)" : "");
        const size_t length = tb_str_length(line);
        if (used + length >= sizeof(names))
        {
            break;
        }
        memcpy(names + used, line, length);
        used += length;
    }
    (void)tb_widget_set(
        list, "values",
        TB_TEMPORARY(tb_gui_value, TB_GUI_TYPE_TEXT, {.text = tb_text_make(names, used)}));
}

/* ---------------------------------------------------------------------------
 * Bindings: the Controls tab's rows, and the key a row listens for.
 * ------------------------------------------------------------------------- */

static tb_input_player *tb_options_player(const tb_options_menu *menu)
{
    return tb_input_player_at(menu->desc.input, menu->desc.binding_player);
}

/* Stop a row's listening, when one listens. */
static void tb_options_stop_listening(tb_options_menu *menu)
{
    if (menu->listening == TB_OPTIONS_NOT_LISTENING)
    {
        return;
    }
    tb_input_stop_listening(menu->desc.input);
    menu->listening = TB_OPTIONS_NOT_LISTENING;
}

/* Write each row's key: as the player has it bound, for the family of
 * gamepad; or that it listens; or that it has none. */
static void tb_options_label_bindings(const tb_options_menu *menu)
{
    for (size_t index = 0; index < menu->binding_count; index++)
    {
        const tb_options_binding *const row = &menu->bindings[index];
        const tb_input_key key =
            tb_input_binding_key(tb_options_player(menu), row->context, row->mapping);
        tb_input_prompt prompt = {0};
        const char *text = menu->strings.unbound;
        tb_input_key_prompt(key, menu->desc.gamepad_family, &prompt);
        if (index == menu->listening)
        {
            text = menu->strings.press_a_key;
        }
        else if (key != TB_INPUT_KEY_NONE)
        {
            text = prompt.label;
        }
        if (tb_widget_alive(row->button) &&
            !tb_text_equal(tb_widget_text(row->button), tb_text_from_cstr(text)))
        {
            (void)tb_widget_set_text(row->button, text);
        }
    }
}

/* The kinds of device a mapping's key is of, which a new key for it must be
 * of too: a keyboard's row is not given a gamepad's button. */
static uint32_t tb_options_binding_classes(const tb_options_menu *menu,
                                           const tb_options_binding *row)
{
    tb_input_mapping_info info = TB_ZERO;

    tb_input_context_mapping_at(menu->desc.input, row->context, row->mapping, &info);
    const uint32_t classes = tb_input_key_class_of(info.key);
    if ((classes & TB_INPUT_CLASS_GAMEPAD) != 0)
    {
        return TB_INPUT_CLASS_GAMEPAD;
    }
    if ((classes & TB_INPUT_CLASS_KEYBOARD_MOUSE) != 0)
    {
        return TB_INPUT_CLASS_KEYBOARD_MOUSE;
    }
    return classes;
}

static void tb_options_on_binding(const tb_gui_event *event, void *user)
{
    const tb_options_binding *const row = (const tb_options_binding *)user;
    tb_options_menu *const menu = row->menu;
    tb_input_mapping_info info = TB_ZERO;

    (void)event;
    if (menu->listening != TB_OPTIONS_NOT_LISTENING)
    {
        return;
    }
    tb_input_context_mapping_at(menu->desc.input, row->context, row->mapping, &info);
    menu->listening = (size_t)(row - menu->bindings);
    tb_input_listen(menu->desc.input,
                    TB_TEMPORARY(tb_input_listen_desc, .player = tb_options_player(menu),
                                 .classes = tb_options_binding_classes(menu, row),
                                 .type = tb_input_action_type(menu->desc.input, info.action)));
    tb_options_label_bindings(menu);
}

static void tb_options_rebound(const tb_options_menu *menu)
{
    if (menu->desc.rebound != NULL)
    {
        menu->desc.rebound(menu->desc.user);
    }
}

static void tb_options_on_reset_bindings(const tb_gui_event *event, void *user)
{
    tb_options_menu *const menu = (tb_options_menu *)user;

    (void)event;
    tb_options_stop_listening(menu);
    tb_input_reset_bindings(tb_options_player(menu));
    tb_options_label_bindings(menu);
    tb_options_trace(menu, "bindings reset");
    tb_options_rebound(menu);
}

/* Bind the row that listened to the key it was given. A mapping of the
 * context that had the key takes the row's old one, so that none is left
 * without a key. */
static void tb_options_bind_captured(tb_options_menu *menu, const tb_options_binding *row,
                                     tb_input_key key)
{
    tb_input_player *const player = tb_options_player(menu);
    const tb_input_key old = tb_input_binding_key(player, row->context, row->mapping);
    tb_input_mapping_info info = TB_ZERO;
    tb_input_prompt prompt = {0};
    char what[TB_OPTIONS_TRACE_CAPACITY] = {0};
    size_t other = 0;

    const size_t conflicts =
        tb_input_find_conflicts(player, row->context, row->mapping, key, &other, 1);
    tb_input_rebind(player, row->context, row->mapping, key);
    if (conflicts > 0)
    {
        tb_input_rebind(player, row->context, other, old);
    }
    tb_input_context_mapping_at(menu->desc.input, row->context, row->mapping, &info);
    tb_input_key_prompt(key, menu->desc.gamepad_family, &prompt);
    (void)tb_fmt_buffer(what, sizeof(what), "bound %s to %s",
                        tb_input_action_name(menu->desc.input, info.action), prompt.label);
    tb_options_trace(menu, what);
    tb_options_rebound(menu);
}

/* Take what the row that listens was given: a key, which is bound; or a
 * cancel, which keeps the key it had. */
static void tb_options_follow_listening(tb_options_menu *menu)
{
    tb_input_capture capture = TB_ZERO;

    if (menu->listening == TB_OPTIONS_NOT_LISTENING)
    {
        return;
    }
    const tb_input_listen_state state = tb_input_listen_result(menu->desc.input, &capture);
    if (state == TB_INPUT_LISTEN_WAITING)
    {
        return;
    }
    if (state == TB_INPUT_LISTEN_CAPTURED)
    {
        tb_options_bind_captured(menu, &menu->bindings[menu->listening], capture.key);
    }
    tb_options_stop_listening(menu);
    tb_options_label_bindings(menu);
}

/* Whether a context's mappings are listed: one of those the game named, or
 * with none named any but the engine's `ui`. */
static bool tb_options_lists_context(const tb_options_menu *menu, tb_input_context context)
{
    const char *const name = tb_input_context_name(menu->desc.input, context);

    if (menu->desc.binding_contexts == NULL)
    {
        return !tb_str_equal(name, TB_INPUT_UI_CONTEXT);
    }
    for (size_t index = 0; index < menu->desc.binding_context_count; index++)
    {
        if (tb_str_equal(name, menu->desc.binding_contexts[index]))
        {
            return true;
        }
    }
    return false;
}

/* How many mappings the bindings list. */
static size_t tb_options_count_bindings(const tb_options_menu *menu)
{
    size_t count = 0;

    for (size_t index = 0; index < tb_input_context_count(menu->desc.input); index++)
    {
        const tb_input_context context = tb_input_context_at(menu->desc.input, index);
        if (tb_options_lists_context(menu, context))
        {
            count += tb_input_context_mapping_count(menu->desc.input, context);
        }
    }
    return count;
}

/* Make a row of the bindings: the action's name, and a button with its
 * key. */
static void tb_options_add_binding(tb_options_menu *menu, tb_widget frame, tb_input_context context,
                                   size_t mapping)
{
    tb_options_binding *const row = &menu->bindings[menu->binding_count];
    tb_input_mapping_info info = TB_ZERO;
    const int32_t at = (int32_t)menu->binding_count;
    const tb_vec2 spacing = {TB_OPTIONS_BINDING_SPACING, TB_OPTIONS_BINDING_SPACING};

    tb_input_context_mapping_at(menu->desc.input, context, mapping, &info);
    const tb_widget label =
        tb_label(frame, TB_TEMPORARY(tb_label_desc,
                                     .text = tb_input_action_name(menu->desc.input, info.action)));
    (void)tb_grid(label, TB_TEMPORARY(tb_grid_options, .row = at, .sticky = TB_STICKY_W,
                                      .padx = {0.0f, TB_OPTIONS_BINDING_GAP}, .pady = spacing));
    *row = TB_LITERAL(tb_options_binding){.menu = menu, .context = context, .mapping = mapping};
    row->button = tb_button(
        frame, TB_TEMPORARY(tb_button_desc, .command = tb_options_on_binding, .user = row));
    (void)tb_grid(row->button, TB_TEMPORARY(tb_grid_options, .row = at, .column = 1,
                                            .sticky = TB_STICKY_W, .pady = spacing));
    menu->binding_count++;
}

/* Fill the Controls tab's bindings: a row for each mapping listed, and the
 * button that puts them back; with no input, or nothing to list, the
 * bindings and their heading are hidden. */
static void tb_options_build_bindings(tb_options_menu *menu)
{
    const tb_widget frame = tb_widget_find(menu->desc.screen, TB_OPTIONS_BINDINGS_PATH);
    const tb_widget heading = tb_widget_find(menu->desc.screen, TB_OPTIONS_BINDINGS_HEADING_PATH);
    const size_t count = menu->desc.input != NULL ? tb_options_count_bindings(menu) : 0;

    tb_options_stop_listening(menu);
    tb_free(menu->bindings);
    menu->bindings = NULL;
    menu->binding_count = 0;
    if (tb_widget_alive(heading))
    {
        tb_widget_set_visible(heading, count > 0);
    }
    if (!tb_widget_alive(frame))
    {
        return;
    }
    tb_widget child = tb_widget_first_child(frame);
    while (tb_widget_alive(child))
    {
        const tb_widget next = tb_widget_next_sibling(child);
        tb_widget_destroy(child);
        child = next;
    }
    tb_widget_set_visible(frame, count > 0);
    if (count == 0)
    {
        return;
    }
    menu->bindings = (tb_options_binding *)tb_calloc(count, sizeof(*menu->bindings));
    for (size_t index = 0; index < tb_input_context_count(menu->desc.input); index++)
    {
        const tb_input_context context = tb_input_context_at(menu->desc.input, index);
        if (!tb_options_lists_context(menu, context))
        {
            continue;
        }
        const size_t mappings = tb_input_context_mapping_count(menu->desc.input, context);
        for (size_t mapping = 0; mapping < mappings; mapping++)
        {
            tb_options_add_binding(menu, frame, context, mapping);
        }
    }
    const tb_widget reset =
        tb_button(frame, TB_TEMPORARY(tb_button_desc, .text = menu->strings.reset_bindings,
                                      .command = tb_options_on_reset_bindings, .user = menu));
    tb_widget_set_name(reset, "reset_bindings");
    (void)tb_grid(reset,
                  TB_TEMPORARY(tb_grid_options, .row = (int32_t)count, .column = 1,
                               .sticky = TB_STICKY_W, .pady = {TB_OPTIONS_BINDING_GAP, 0.0f}));
    tb_options_label_bindings(menu);
}

void tb_options_menu_show_bindings(tb_options_menu *menu, tb_gamepad_family family)
{
    menu->desc.gamepad_family = family;
    tb_options_stop_listening(menu);
    tb_options_label_bindings(menu);
}

void tb_options_menu_set_screen(tb_options_menu *menu, tb_widget screen)
{
    (void)tb_unbind(menu->desc.screen, TB_GUI_EVENT_BACK, tb_options_on_back_event, menu);
    menu->desc.screen = screen;
    (void)tb_bind(screen, TB_GUI_EVENT_BACK, tb_options_on_back_event, menu);
    tb_options_name_displays(menu);
    tb_options_show_switch(menu);
    size_t preset_count = menu->desc.preset_count;
    const tb_graphics_preset *const presets =
        menu->desc.presets != NULL ? menu->desc.presets : tb_graphics_presets(&preset_count);
    tb_options_graphics_open(&menu->graphics, menu->gui, screen,
                             TB_TEMPORARY(tb_options_graphics_desc, .engine = menu->desc.engine,
                                          .renderer = menu->desc.renderer, .presets = presets,
                                          .preset_count = preset_count,
                                          .displays = menu->desc.displays,
                                          .display_count = menu->desc.display_count));
    tb_options_build_bindings(menu);
    menu->pending_shown = false;
}

void tb_options_menu_set_strings(tb_options_menu *menu, const tb_options_menu_strings *strings)
{
    const tb_options_menu_strings *const own = &tb_options_default_strings;
    const tb_options_menu_strings given = strings != NULL ? *strings : *own;
    const tb_widget status = tb_widget_find(menu->desc.screen, TB_OPTIONS_STATUS_PATH);

    menu->strings = TB_LITERAL(tb_options_menu_strings){
        .pending = tb_options_text_or(given.pending, own->pending),
        .keep_title = tb_options_text_or(given.keep_title, own->keep_title),
        .keep_text = tb_options_text_or(given.keep_text, own->keep_text),
        .not_applied_title = tb_options_text_or(given.not_applied_title, own->not_applied_title),
        .not_applied_text = tb_options_text_or(given.not_applied_text, own->not_applied_text),
        .unavailable_title = tb_options_text_or(given.unavailable_title, own->unavailable_title),
        .switch_to = tb_options_text_or(given.switch_to, own->switch_to),
        .press_a_key = tb_options_text_or(given.press_a_key, own->press_a_key),
        .unbound = tb_options_text_or(given.unbound, own->unbound),
        .reset_bindings = tb_options_text_or(given.reset_bindings, own->reset_bindings),
    };
    tb_options_build_bindings(menu);
    /* The status line is written again, in the new text, at the next update. */
    menu->pending_shown = false;
    if (tb_widget_alive(status))
    {
        (void)tb_widget_set_text(status, "");
    }
}

tb_options_menu *tb_options_menu_create(tb_gui *gui, const tb_options_menu_desc *desc)
{
    tb_options_menu *const menu = (tb_options_menu *)tb_calloc(1, sizeof(*menu));

    menu->gui = gui;
    menu->desc = *desc;
    menu->desc.screen = TB_WIDGET_NONE;
    menu->listening = TB_OPTIONS_NOT_LISTENING;
    tb_options_menu_set_strings(menu, desc->strings);
    for (size_t index = 0; index < TB_OPTIONS_COMMAND_COUNT; index++)
    {
        menu->registered[index] = tb_gui_register_command(
            gui, tb_options_commands[index].name, tb_options_commands[index].callback, menu);
    }
    tb_options_menu_set_screen(menu, desc->screen);
    return menu;
}

void tb_options_menu_destroy(tb_options_menu *menu)
{
    if (menu == NULL)
    {
        return;
    }
    for (size_t index = 0; index < TB_OPTIONS_COMMAND_COUNT; index++)
    {
        if (menu->registered[index])
        {
            (void)tb_gui_unregister_command(menu->gui, tb_options_commands[index].name);
        }
    }
    (void)tb_unbind(menu->desc.screen, TB_GUI_EVENT_BACK, tb_options_on_back_event, menu);
    tb_options_stop_listening(menu);
    tb_options_graphics_close(&menu->graphics);
    tb_free(menu->bindings);
    tb_free(menu);
}

void tb_options_menu_update(tb_options_menu *menu)
{
    const bool pending = tb_gui_settings_pending(menu->gui);
    const tb_widget status = tb_widget_find(menu->desc.screen, TB_OPTIONS_STATUS_PATH);

    tb_options_follow_listening(menu);
    tb_options_show_switch(menu);
    tb_options_graphics_update(&menu->graphics);
    if (pending == menu->pending_shown || !tb_widget_alive(status))
    {
        return;
    }
    (void)tb_widget_set_text(status, pending ? menu->strings.pending : "");
    menu->pending_shown = pending;
}
