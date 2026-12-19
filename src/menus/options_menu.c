/* An options menu over the engine's settings: Apply, Revert, Defaults and
 * Back for a screen whose widgets a layout file binds to the settings, the
 * graphics device switched at once, and what code fills in. */
#include "badger/options_menu.h"

#include "menus_text.h"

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
    bool pending_shown; /* The status line says changes wait. */
};

/* The engine's own text, in English. */
static const tb_options_menu_strings tb_options_default_strings = {
    .pending = "Changes not applied",
    .keep_title = "Keep your changes?",
    .keep_text = "Some options were changed and not applied.",
    .not_applied_title = "Not applied",
    .not_applied_text = "A value was out of its range, and kept as it was.",
    .unavailable_title = "Renderer unavailable",
    .switch_to = "Switch to {backend}",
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
    tb_rhi_device_info info = {0};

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
                        &(tb_menus_place){"{backend}", tb_rhi_backend_name(next)}, 1);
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
        const tb_fs_result saved =
            tb_settings_save_file(menu->desc.settings, (tb_path_view){path, tb_str_length(path)});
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
    tb_options_menu *const menu = user;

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
    (void)tb_options_menu_apply(user);
}

static void tb_options_on_revert(const tb_gui_event *event, void *user)
{
    (void)event;
    tb_options_menu_revert(user);
}

static void tb_options_on_defaults(const tb_gui_event *event, void *user)
{
    (void)event;
    tb_options_menu_restore_defaults(user);
}

static void tb_options_on_switch(const tb_gui_event *event, void *user)
{
    (void)event;
    (void)tb_options_menu_switch_renderer(user);
}

static void tb_options_on_back(const tb_gui_event *event, void *user)
{
    (void)event;
    tb_options_menu_back(user);
}

static void tb_options_on_back_event(const tb_gui_event *event, void *user)
{
    tb_gui_accept_event(event);
    tb_options_menu_back(user);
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
    (void)tb_widget_set(list, "values",
                        &(tb_gui_value){TB_GUI_TYPE_TEXT, {.text = tb_text_make(names, used)}});
}

void tb_options_menu_set_screen(tb_options_menu *menu, tb_widget screen)
{
    (void)tb_unbind(menu->desc.screen, TB_GUI_EVENT_BACK, tb_options_on_back_event, menu);
    menu->desc.screen = screen;
    (void)tb_bind(screen, TB_GUI_EVENT_BACK, tb_options_on_back_event, menu);
    tb_options_name_displays(menu);
    tb_options_show_switch(menu);
    menu->pending_shown = false;
}

void tb_options_menu_set_strings(tb_options_menu *menu, const tb_options_menu_strings *strings)
{
    const tb_options_menu_strings *const own = &tb_options_default_strings;
    const tb_options_menu_strings given = strings != NULL ? *strings : *own;
    const tb_widget status = tb_widget_find(menu->desc.screen, TB_OPTIONS_STATUS_PATH);

    menu->strings = (tb_options_menu_strings){
        .pending = tb_options_text_or(given.pending, own->pending),
        .keep_title = tb_options_text_or(given.keep_title, own->keep_title),
        .keep_text = tb_options_text_or(given.keep_text, own->keep_text),
        .not_applied_title = tb_options_text_or(given.not_applied_title, own->not_applied_title),
        .not_applied_text = tb_options_text_or(given.not_applied_text, own->not_applied_text),
        .unavailable_title = tb_options_text_or(given.unavailable_title, own->unavailable_title),
        .switch_to = tb_options_text_or(given.switch_to, own->switch_to),
    };
    /* The status line is written again, in the new text, at the next update. */
    menu->pending_shown = false;
    if (tb_widget_alive(status))
    {
        (void)tb_widget_set_text(status, "");
    }
}

tb_options_menu *tb_options_menu_create(tb_gui *gui, const tb_options_menu_desc *desc)
{
    tb_options_menu *const menu = tb_calloc(1, sizeof(*menu));

    menu->gui = gui;
    menu->desc = *desc;
    menu->desc.screen = TB_WIDGET_NONE;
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
    tb_free(menu);
}

void tb_options_menu_update(tb_options_menu *menu)
{
    const bool pending = tb_gui_settings_pending(menu->gui);
    const tb_widget status = tb_widget_find(menu->desc.screen, TB_OPTIONS_STATUS_PATH);

    tb_options_show_switch(menu);
    if (pending == menu->pending_shown || !tb_widget_alive(status))
    {
        return;
    }
    (void)tb_widget_set_text(status, pending ? menu->strings.pending : "");
    menu->pending_shown = pending;
}
