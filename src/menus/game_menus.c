/* A game's menus: the screens built from layout files, their commands by
 * name, the items and the text a game replaces, the pause that follows the
 * loop, the prompt for a gamepad that went, the fades between screens, and
 * the sounds of moving and choosing. */
#include "game_menus_internal.h"

#include "menus_text.h"

#include "badger/assert.h"
#include "badger/fmt.h"
#include "badger/memory.h"
#include "badger/str.h"
#include "badger/text.h"

#include <stdarg.h>

/* Where a screen's widgets are, under it. */
#define TB_MENUS_ITEMS_PATH "panel/items"
#define TB_MENUS_PROMPT_TEXT_PATH "panel/text"

/* The engine's `ui` actions the menus follow. */
#define TB_MENUS_ACTION_MENU "ui_menu"
#define TB_MENUS_ACTION_ACCEPT "ui_accept"

/* Where a game's own item goes when it says nowhere: above the way out. */
#define TB_MENUS_DEFAULT_ORDER 45

/* Bytes of a line the menus trace, and of a player's number. */
#define TB_MENUS_TRACE_CAPACITY 256
#define TB_MENUS_NUMBER_CAPACITY 24

static const char *const tb_menus_result_names[] = {
    TB_ENTRY(TB_GAME_MENUS_OK, "ok"),
    TB_ENTRY(TB_GAME_MENUS_INVALID, "invalid argument"),
    TB_ENTRY(TB_GAME_MENUS_LAYOUT_FAILED, "layout failed"),
    TB_ENTRY(TB_GAME_MENUS_UNAVAILABLE, "unavailable"),
    TB_ENTRY(TB_GAME_MENUS_BUSY, "busy"),
};

static const char *const tb_menus_screen_names[TB_GAME_MENUS_SCREEN_COUNT] = {
    TB_ENTRY(TB_GAME_MENUS_NONE, "none"),           TB_ENTRY(TB_GAME_MENUS_MAIN, "main"),
    TB_ENTRY(TB_GAME_MENUS_PAUSE, "pause"),         TB_ENTRY(TB_GAME_MENUS_OPTIONS, "options"),
    TB_ENTRY(TB_GAME_MENUS_LOAD, "load"),           TB_ENTRY(TB_GAME_MENUS_SAVE, "save"),
    TB_ENTRY(TB_GAME_MENUS_RECONNECT, "reconnect"),
};

/* The engine's own text, in English. The entries from
 * TB_GAME_MENUS_TEXT_SAVE_RESULT on are tb_save_result_name()'s. */
static const char *const tb_menus_default_strings[TB_GAME_MENUS_TEXT_SAVE_RESULT] = {
    TB_ENTRY(TB_GAME_MENUS_TEXT_TITLE, "Main menu"),
    TB_ENTRY(TB_GAME_MENUS_TEXT_NEW_GAME, "New game"),
    TB_ENTRY(TB_GAME_MENUS_TEXT_CONTINUE, "Continue"),
    TB_ENTRY(TB_GAME_MENUS_TEXT_LOAD, "Load game"),
    TB_ENTRY(TB_GAME_MENUS_TEXT_OPTIONS, "Options"),
    TB_ENTRY(TB_GAME_MENUS_TEXT_QUIT, "Quit"),
    TB_ENTRY(TB_GAME_MENUS_TEXT_PAUSED, "Paused"),
    TB_ENTRY(TB_GAME_MENUS_TEXT_RESUME, "Resume"),
    TB_ENTRY(TB_GAME_MENUS_TEXT_SAVE, "Save game"),
    TB_ENTRY(TB_GAME_MENUS_TEXT_RETURN_TO_TITLE, "Return to title"),
    TB_ENTRY(TB_GAME_MENUS_TEXT_QUIT_TO_DESKTOP, "Quit to desktop"),
    TB_ENTRY(TB_GAME_MENUS_TEXT_LOAD_TITLE, "Load game"),
    TB_ENTRY(TB_GAME_MENUS_TEXT_SAVE_TITLE, "Save game"),
    TB_ENTRY(TB_GAME_MENUS_TEXT_NO_SAVES, "No saved games"),
    TB_ENTRY(TB_GAME_MENUS_TEXT_BACK, "Back"),
    TB_ENTRY(TB_GAME_MENUS_TEXT_EMPTY_SLOT, "Empty"),
    TB_ENTRY(TB_GAME_MENUS_TEXT_DAMAGED, "damaged"),
    TB_ENTRY(TB_GAME_MENUS_TEXT_NEWER, "from a newer version"),
    TB_ENTRY(TB_GAME_MENUS_TEXT_FROM_BACKUP, "from the backup"),
    TB_ENTRY(TB_GAME_MENUS_TEXT_QUIT_QUESTION, "Quit?"),
    TB_ENTRY(TB_GAME_MENUS_TEXT_QUIT_WARNING, "Unsaved progress will be lost."),
    TB_ENTRY(TB_GAME_MENUS_TEXT_TITLE_QUESTION, "Return to title?"),
    TB_ENTRY(TB_GAME_MENUS_TEXT_TITLE_WARNING, "Unsaved progress will be lost."),
    TB_ENTRY(TB_GAME_MENUS_TEXT_OVERWRITE_QUESTION, "Overwrite this save?"),
    TB_ENTRY(TB_GAME_MENUS_TEXT_OVERWRITE_WARNING, "The save in this slot will be replaced."),
    TB_ENTRY(TB_GAME_MENUS_TEXT_LOAD_FAILED, "The save could not be loaded"),
    TB_ENTRY(TB_GAME_MENUS_TEXT_SAVE_FAILED, "The game could not be saved"),
    TB_ENTRY(TB_GAME_MENUS_TEXT_BACKUP_QUESTION, "Load the save before it?"),
    TB_ENTRY(TB_GAME_MENUS_TEXT_RECONNECT_TITLE, "Controller disconnected"),
    TB_ENTRY(TB_GAME_MENUS_TEXT_RECONNECT,
             "Player {player}: reconnect your controller, then press {button}."),
    TB_ENTRY(TB_GAME_MENUS_TEXT_RECONNECT_ANY,
             "Player {player}: reconnect your controller, then press a button."),
    TB_ENTRY(TB_GAME_MENUS_TEXT_DEFAULTS, "Defaults"),
    TB_ENTRY(TB_GAME_MENUS_TEXT_REVERT, "Revert"),
    TB_ENTRY(TB_GAME_MENUS_TEXT_APPLY, "Apply"),
    TB_ENTRY(TB_GAME_MENUS_TEXT_OPTIONS_PENDING, "Changes not applied"),
    TB_ENTRY(TB_GAME_MENUS_TEXT_OPTIONS_KEEP_QUESTION, "Keep your changes?"),
    TB_ENTRY(TB_GAME_MENUS_TEXT_OPTIONS_KEEP_WARNING, "Some options were changed and not applied."),
    TB_ENTRY(TB_GAME_MENUS_TEXT_OPTIONS_NOT_APPLIED, "Not applied"),
    TB_ENTRY(TB_GAME_MENUS_TEXT_OPTIONS_NOT_APPLIED_WARNING,
             "A value was out of its range, and kept as it was."),
    TB_ENTRY(TB_GAME_MENUS_TEXT_OPTIONS_RENDERER_UNAVAILABLE, "Renderer unavailable"),
    TB_ENTRY(TB_GAME_MENUS_TEXT_OPTIONS_SWITCH_TO, "Switch to {backend}"),
    TB_ENTRY(TB_GAME_MENUS_TEXT_OPTIONS_PRESS_A_KEY, "Press a key..."),
    TB_ENTRY(TB_GAME_MENUS_TEXT_OPTIONS_UNBOUND, "Unbound"),
    TB_ENTRY(TB_GAME_MENUS_TEXT_OPTIONS_RESET_BINDINGS, "Reset bindings"),
};

/* An item of a menu: its screen, its widget's name under the items, its
 * text, and its place among them. */
typedef struct tb_menus_item_info
{
    tb_game_menus_screen screen;
    const char *name;
    tb_game_menus_string text;
    int32_t order;
} tb_menus_item_info;

static const tb_menus_item_info tb_menus_items[TB_GAME_MENUS_ITEM_COUNT] = {
    TB_ENTRY(TB_GAME_MENUS_ITEM_NEW_GAME,
             {TB_GAME_MENUS_MAIN, "new_game", TB_GAME_MENUS_TEXT_NEW_GAME, 10}),
    TB_ENTRY(TB_GAME_MENUS_ITEM_CONTINUE,
             {TB_GAME_MENUS_MAIN, "continue", TB_GAME_MENUS_TEXT_CONTINUE, 20}),
    TB_ENTRY(TB_GAME_MENUS_ITEM_LOAD, {TB_GAME_MENUS_MAIN, "load", TB_GAME_MENUS_TEXT_LOAD, 30}),
    TB_ENTRY(TB_GAME_MENUS_ITEM_OPTIONS,
             {TB_GAME_MENUS_MAIN, "options", TB_GAME_MENUS_TEXT_OPTIONS, 40}),
    TB_ENTRY(TB_GAME_MENUS_ITEM_QUIT, {TB_GAME_MENUS_MAIN, "quit", TB_GAME_MENUS_TEXT_QUIT, 50}),
    TB_ENTRY(TB_GAME_MENUS_ITEM_RESUME,
             {TB_GAME_MENUS_PAUSE, "resume", TB_GAME_MENUS_TEXT_RESUME, 10}),
    TB_ENTRY(TB_GAME_MENUS_ITEM_PAUSE_OPTIONS,
             {TB_GAME_MENUS_PAUSE, "options", TB_GAME_MENUS_TEXT_OPTIONS, 20}),
    TB_ENTRY(TB_GAME_MENUS_ITEM_SAVE, {TB_GAME_MENUS_PAUSE, "save", TB_GAME_MENUS_TEXT_SAVE, 30}),
    TB_ENTRY(TB_GAME_MENUS_ITEM_RETURN_TO_TITLE,
             {TB_GAME_MENUS_PAUSE, "return_to_title", TB_GAME_MENUS_TEXT_RETURN_TO_TITLE, 40}),
    TB_ENTRY(TB_GAME_MENUS_ITEM_PAUSE_QUIT,
             {TB_GAME_MENUS_PAUSE, "quit", TB_GAME_MENUS_TEXT_QUIT_TO_DESKTOP, 50}),
};

/* The widgets whose text is a string of the table, by their paths. */
static const struct
{
    tb_game_menus_screen screen;
    const char *path;
    tb_game_menus_string text;
} tb_menus_labels[] = {
    {TB_GAME_MENUS_MAIN, "panel/title", TB_GAME_MENUS_TEXT_TITLE},
    {TB_GAME_MENUS_PAUSE, "panel/title", TB_GAME_MENUS_TEXT_PAUSED},
    {TB_GAME_MENUS_OPTIONS, "panel/title", TB_GAME_MENUS_TEXT_OPTIONS},
    {TB_GAME_MENUS_OPTIONS, "panel/bar/defaults", TB_GAME_MENUS_TEXT_DEFAULTS},
    {TB_GAME_MENUS_OPTIONS, "panel/bar/revert", TB_GAME_MENUS_TEXT_REVERT},
    {TB_GAME_MENUS_OPTIONS, "panel/bar/apply", TB_GAME_MENUS_TEXT_APPLY},
    {TB_GAME_MENUS_OPTIONS, "panel/bar/back", TB_GAME_MENUS_TEXT_BACK},
    {TB_GAME_MENUS_LOAD, "panel/title", TB_GAME_MENUS_TEXT_LOAD_TITLE},
    {TB_GAME_MENUS_LOAD, "panel/empty", TB_GAME_MENUS_TEXT_NO_SAVES},
    {TB_GAME_MENUS_LOAD, "panel/back", TB_GAME_MENUS_TEXT_BACK},
    {TB_GAME_MENUS_SAVE, "panel/title", TB_GAME_MENUS_TEXT_SAVE_TITLE},
    {TB_GAME_MENUS_SAVE, "panel/empty", TB_GAME_MENUS_TEXT_NO_SAVES},
    {TB_GAME_MENUS_SAVE, "panel/back", TB_GAME_MENUS_TEXT_BACK},
    {TB_GAME_MENUS_RECONNECT, "panel/title", TB_GAME_MENUS_TEXT_RECONNECT_TITLE},
};

static const char *const tb_menus_command_names[TB_MENUS_COMMAND_COUNT] = {
    TB_ENTRY(TB_MENUS_COMMAND_NEW_GAME, "menu_new_game"),
    TB_ENTRY(TB_MENUS_COMMAND_CONTINUE, "menu_continue"),
    TB_ENTRY(TB_MENUS_COMMAND_LOAD, "menu_load"),
    TB_ENTRY(TB_MENUS_COMMAND_OPTIONS, "menu_options"),
    TB_ENTRY(TB_MENUS_COMMAND_QUIT, "menu_quit"),
    TB_ENTRY(TB_MENUS_COMMAND_RESUME, "menu_resume"),
    TB_ENTRY(TB_MENUS_COMMAND_SAVE, "menu_save"),
    TB_ENTRY(TB_MENUS_COMMAND_RETURN_TO_TITLE, "menu_return_to_title"),
    TB_ENTRY(TB_MENUS_COMMAND_BACK, "menu_back"),
};

/* ---------------------------------------------------------------------------
 * Names and text.
 * ------------------------------------------------------------------------- */

const char *tb_game_menus_result_name(tb_game_menus_result result)
{
    const size_t count = sizeof(tb_menus_result_names) / sizeof(tb_menus_result_names[0]);

    if ((size_t)result >= count)
    {
        return "unknown result";
    }
    return tb_menus_result_names[result];
}

const char *tb_game_menus_screen_name(tb_game_menus_screen screen)
{
    if ((size_t)screen >= TB_GAME_MENUS_SCREEN_COUNT)
    {
        return "";
    }
    return tb_menus_screen_names[screen];
}

const char *tb_game_menus_layout(tb_game_menus_screen screen, size_t *length)
{
    const char *text = "";
    size_t bytes = 0;

    switch (screen)
    {
    case TB_GAME_MENUS_MAIN:
        text = tb_menus_layout_main;
        bytes = tb_menus_layout_main_length;
        break;
    case TB_GAME_MENUS_PAUSE:
        text = tb_menus_layout_pause;
        bytes = tb_menus_layout_pause_length;
        break;
    case TB_GAME_MENUS_OPTIONS:
        text = tb_options_menu_layout(&bytes);
        break;
    case TB_GAME_MENUS_LOAD:
    case TB_GAME_MENUS_SAVE:
        text = tb_menus_layout_slots;
        bytes = tb_menus_layout_slots_length;
        break;
    case TB_GAME_MENUS_RECONNECT:
        text = tb_menus_layout_reconnect;
        bytes = tb_menus_layout_reconnect_length;
        break;
    case TB_GAME_MENUS_NONE:
    case TB_GAME_MENUS_SCREEN_COUNT:
    default:
        break;
    }
    if (length != NULL)
    {
        *length = bytes;
    }
    return text;
}

const char *tb_game_menus_default_string(tb_game_menus_string string)
{
    if ((size_t)string >= TB_GAME_MENUS_STRING_COUNT)
    {
        return "";
    }
    if (string >= TB_GAME_MENUS_TEXT_SAVE_RESULT)
    {
        return tb_save_result_name(
            (tb_save_result)((int)string - (int)TB_GAME_MENUS_TEXT_SAVE_RESULT));
    }
    return tb_menus_default_strings[string];
}

const char *tb_menus_text(const tb_game_menus *menus, tb_game_menus_string string)
{
    const size_t index = (size_t)string;

    if (menus->desc.strings != NULL && index < menus->desc.string_count &&
        menus->desc.strings[index] != NULL)
    {
        return menus->desc.strings[index];
    }
    return tb_game_menus_default_string(string);
}

void tb_menus_trace(const tb_game_menus *menus, const char *format, ...)
{
    char line[TB_MENUS_TRACE_CAPACITY] = {0};
    va_list arguments;

    if (menus->desc.callbacks.trace == NULL)
    {
        return;
    }
    va_start(arguments, format);
    (void)tb_fmt_vbuffer(line, sizeof(line), format, arguments);
    va_end(arguments);
    menus->desc.callbacks.trace(menus->desc.callbacks.user, line);
}

/* Give a widget a text, when it is there and has another. */
static void tb_menus_set_text(tb_widget widget, const char *text)
{
    if (tb_widget_alive(widget) && !tb_text_equal(tb_widget_text(widget), tb_text_from_cstr(text)))
    {
        (void)tb_widget_set_text(widget, text);
    }
}

/* ---------------------------------------------------------------------------
 * Sounds.
 * ------------------------------------------------------------------------- */

/* Play one of the menus' sounds. A file that cannot be played is said once
 * and not tried again; a mixer that is busy for a moment is. */
static void tb_menus_play(tb_game_menus *menus, const char *path, bool *failed)
{
    tb_audio_play_options options = TB_AUDIO_PLAY_INIT;

    if (menus->desc.audio == NULL || path == NULL || *failed)
    {
        return;
    }
    options.category = TB_AUDIO_INTERFACE;
    if (menus->desc.sound_gain > 0.0f)
    {
        options.gain = menus->desc.sound_gain;
    }
    const tb_audio_result played = tb_audio_play(menus->desc.audio, path, &options, NULL);
    if (played == TB_AUDIO_OK || played == TB_AUDIO_BUSY)
    {
        return;
    }
    *failed = true;
    tb_menus_trace(menus, "sound not played: %s: %s", path, tb_audio_result_name(played));
}

void tb_menus_play_choose(tb_game_menus *menus)
{
    tb_menus_play(menus, menus->desc.choose_sound, &menus->choose_failed);
}

/* The sound of the focus moving within a screen: not of the focus given
 * as a screen or a dialog comes and goes. */
static void tb_menus_follow_focus(tb_game_menus *menus)
{
    tb_gui_stats stats = {0};

    tb_gui_stats_of(menus->gui, &stats);
    const bool same_place = tb_widget_equal(stats.modal, menus->last_modal) && !menus->skip_move;
    const bool moved = tb_widget_alive(stats.focus) && tb_widget_alive(menus->last_focus) &&
                       !tb_widget_equal(stats.focus, menus->last_focus);
    if (same_place && moved && menus->screen != TB_GAME_MENUS_NONE)
    {
        tb_menus_play(menus, menus->desc.move_sound, &menus->move_failed);
    }
    menus->last_focus = stats.focus;
    menus->last_modal = stats.modal;
    menus->skip_move = false;
}

/* ---------------------------------------------------------------------------
 * Items.
 * ------------------------------------------------------------------------- */

/* Whether quitting does anything: the game's, the runner's or the loop's. */
static bool tb_menus_can_quit(const tb_game_menus *menus)
{
    return menus->desc.callbacks.quit != NULL || menus->quit != NULL || menus->desc.loop != NULL;
}

/* Whether an item has what it needs, saves that exist aside. */
static bool tb_menus_item_possible(const tb_game_menus *menus, tb_game_menus_item item)
{
    if (menus->desc.hidden[item])
    {
        return false;
    }
    switch (item)
    {
    case TB_GAME_MENUS_ITEM_CONTINUE:
    case TB_GAME_MENUS_ITEM_LOAD:
        return menus->desc.callbacks.load != NULL && menus->store != NULL;
    case TB_GAME_MENUS_ITEM_SAVE:
        return menus->desc.callbacks.save != NULL && menus->store != NULL;
    case TB_GAME_MENUS_ITEM_OPTIONS:
    case TB_GAME_MENUS_ITEM_PAUSE_OPTIONS:
        return menus->made[TB_GAME_MENUS_OPTIONS];
    case TB_GAME_MENUS_ITEM_QUIT:
    case TB_GAME_MENUS_ITEM_PAUSE_QUIT:
        return tb_menus_can_quit(menus);
    case TB_GAME_MENUS_ITEM_NEW_GAME:
    case TB_GAME_MENUS_ITEM_RESUME:
    case TB_GAME_MENUS_ITEM_RETURN_TO_TITLE:
    case TB_GAME_MENUS_ITEM_COUNT:
    default:
        return true;
    }
}

/* Whether an item is shown now: Continue only while a save can be read. */
static bool tb_menus_item_available(tb_game_menus *menus, tb_game_menus_item item)
{
    tb_save_info newest = TB_ZERO;

    if (!tb_menus_item_possible(menus, item))
    {
        return false;
    }
    if (item == TB_GAME_MENUS_ITEM_CONTINUE)
    {
        return tb_menus_newest(menus, &newest);
    }
    return true;
}

static void tb_menus_on_custom(const tb_gui_event *event, void *user)
{
    const tb_menus_target *const target = (const tb_menus_target *)user;
    tb_game_menus *const menus = target->menus;
    const tb_game_menus_custom_item *const item = &menus->desc.items[target->index];

    (void)event;
    if (menus->pending != TB_MENUS_ACTION_NONE)
    {
        return;
    }
    tb_menus_play_choose(menus);
    tb_menus_trace(menus, "chose %s", item->name);
    item->chosen(item->user, menus);
}

/* A menu's item on its way to a row: its widget, its place, and whether it
 * is shown. */
typedef struct tb_menus_row
{
    tb_widget widget;
    int32_t order;
    bool shown;
} tb_menus_row;

/* A game's own item's button: the layout's, of its name, or one made. */
static tb_widget tb_menus_custom_button(tb_game_menus *menus, tb_widget items, size_t index)
{
    const tb_game_menus_custom_item *const item = &menus->desc.items[index];
    tb_widget button = tb_widget_find(items, item->name);

    if (!tb_widget_alive(button))
    {
        button = tb_button(items, TB_TEMPORARY(tb_button_desc, .text = item->title));
        tb_widget_set_name(button, item->name);
    }
    /* Bound once, however often the items are arranged. */
    (void)tb_unbind(button, TB_GUI_EVENT_COMMAND, tb_menus_on_custom, &menus->customs[index]);
    (void)tb_bind(button, TB_GUI_EVENT_COMMAND, tb_menus_on_custom, &menus->customs[index]);
    tb_menus_set_text(button, item->title);
    return button;
}

/* Give a menu's items their text and their rows: the screen's own that are
 * shown and the game's, in their order, each in the next row; the others
 * hidden. */
static void tb_menus_arrange_items(tb_game_menus *menus, tb_game_menus_screen screen)
{
    const tb_widget items = tb_widget_find(menus->screens[screen], TB_MENUS_ITEMS_PATH);
    const size_t capacity = (size_t)TB_GAME_MENUS_ITEM_COUNT + menus->desc.item_count;
    tb_grid_options pattern = {.sticky = TB_STICKY_E | TB_STICKY_W};
    bool patterned = false;
    size_t count = 0;

    if (!tb_widget_alive(items))
    {
        return;
    }
    tb_menus_row *const rows = (tb_menus_row *)tb_calloc(capacity, sizeof(*rows));
    for (size_t item = 0; item < TB_GAME_MENUS_ITEM_COUNT; item++)
    {
        const tb_menus_item_info *const info = &tb_menus_items[item];
        const tb_widget widget = tb_widget_find(items, info->name);
        if (info->screen != screen || !tb_widget_alive(widget))
        {
            continue;
        }
        tb_menus_set_text(widget, tb_menus_text(menus, info->text));
        if (!patterned)
        {
            patterned = tb_grid_info(widget, &pattern);
        }
        rows[count] = TB_LITERAL(tb_menus_row){
            widget, info->order, tb_menus_item_available(menus, (tb_game_menus_item)item)};
        count++;
    }
    for (size_t index = 0; index < menus->desc.item_count; index++)
    {
        const tb_game_menus_custom_item *const item = &menus->desc.items[index];
        if (item->screen != screen)
        {
            continue;
        }
        rows[count] =
            TB_LITERAL(tb_menus_row){tb_menus_custom_button(menus, items, index),
                                     item->order != 0 ? item->order : TB_MENUS_DEFAULT_ORDER, true};
        count++;
    }
    /* In their order, those of one order as they came: an insertion sort of
     * a handful. */
    for (size_t index = 1; index < count; index++)
    {
        const tb_menus_row moved = rows[index];
        size_t place = index;
        while (place > 0 && rows[place - 1].order > moved.order)
        {
            rows[place] = rows[place - 1];
            place--;
        }
        rows[place] = moved;
    }
    int32_t next_row = 0;
    for (size_t index = 0; index < count; index++)
    {
        tb_grid_options options = pattern;
        if (!rows[index].shown)
        {
            tb_widget_set_visible(rows[index].widget, false);
            continue;
        }
        (void)tb_grid_info(rows[index].widget, &options);
        options.row = next_row;
        options.column = 0;
        (void)tb_grid(rows[index].widget, &options);
        tb_widget_set_visible(rows[index].widget, true);
        next_row++;
    }
    tb_free(rows);
}

/* ---------------------------------------------------------------------------
 * Text.
 * ------------------------------------------------------------------------- */

/* The options menu's strings, from the menus' table. */
static tb_options_menu_strings tb_menus_options_strings(const tb_game_menus *menus)
{
    return TB_LITERAL(tb_options_menu_strings){
        .pending = tb_menus_text(menus, TB_GAME_MENUS_TEXT_OPTIONS_PENDING),
        .keep_title = tb_menus_text(menus, TB_GAME_MENUS_TEXT_OPTIONS_KEEP_QUESTION),
        .keep_text = tb_menus_text(menus, TB_GAME_MENUS_TEXT_OPTIONS_KEEP_WARNING),
        .not_applied_title = tb_menus_text(menus, TB_GAME_MENUS_TEXT_OPTIONS_NOT_APPLIED),
        .not_applied_text = tb_menus_text(menus, TB_GAME_MENUS_TEXT_OPTIONS_NOT_APPLIED_WARNING),
        .unavailable_title = tb_menus_text(menus, TB_GAME_MENUS_TEXT_OPTIONS_RENDERER_UNAVAILABLE),
        .switch_to = tb_menus_text(menus, TB_GAME_MENUS_TEXT_OPTIONS_SWITCH_TO),
        .press_a_key = tb_menus_text(menus, TB_GAME_MENUS_TEXT_OPTIONS_PRESS_A_KEY),
        .unbound = tb_menus_text(menus, TB_GAME_MENUS_TEXT_OPTIONS_UNBOUND),
        .reset_bindings = tb_menus_text(menus, TB_GAME_MENUS_TEXT_OPTIONS_RESET_BINDINGS),
    };
}

/* Write a screen's text: the widgets the menus know by their paths, then
 * the widgets the game names by theirs. */
static void tb_menus_write_text(tb_game_menus *menus, tb_game_menus_screen screen)
{
    const tb_widget widget = menus->screens[screen];

    for (size_t index = 0; index < sizeof(tb_menus_labels) / sizeof(tb_menus_labels[0]); index++)
    {
        if (tb_menus_labels[index].screen == screen)
        {
            tb_menus_set_text(tb_widget_find(widget, tb_menus_labels[index].path),
                              tb_menus_text(menus, tb_menus_labels[index].text));
        }
    }
    for (size_t index = 0; index < menus->desc.text_count; index++)
    {
        const tb_game_menus_text *const text = &menus->desc.texts[index];
        if (text->screen == screen && text->path != NULL && text->text != NULL)
        {
            tb_menus_set_text(tb_widget_find(widget, text->path), text->text);
        }
    }
}

/* ---------------------------------------------------------------------------
 * The loop: its pause and its input's contexts.
 * ------------------------------------------------------------------------- */

static tb_input *tb_menus_input(const tb_game_menus *menus)
{
    if (menus->desc.loop == NULL || menus->desc.leave_input)
    {
        return NULL;
    }
    return tb_game_loop_input(menus->desc.loop);
}

/* Put the `ui` context of every player who has it at a priority. */
static void tb_menus_set_ui_priority(tb_game_menus *menus, int32_t priority)
{
    tb_input *const input = tb_menus_input(menus);

    if (input == NULL)
    {
        return;
    }
    const tb_input_context ui = tb_input_find_context(input, TB_INPUT_UI_CONTEXT);
    for (size_t index = 0; index < tb_input_player_count(input); index++)
    {
        tb_input_player *const player = tb_input_player_at(input, index);
        if (tb_input_has_context(player, ui))
        {
            tb_input_add_context(player, ui, priority);
        }
    }
}

/* Whether the loop waits for a player whose gamepad went. */
static bool tb_menus_loop_awaits(const tb_game_menus *menus)
{
    tb_input *const input = tb_game_loop_input(menus->desc.loop);

    if (input == NULL)
    {
        return false;
    }
    for (size_t index = 0; index < tb_input_player_count(input); index++)
    {
        if (tb_game_loop_awaiting_player(menus->desc.loop, index))
        {
            return true;
        }
    }
    return false;
}

/* What a change of screen means for the loop and its input: the pause menu
 * pauses a loop that plays, and leaving for the game or the main menu
 * resumes one the menus paused; `ui` is over the game's contexts while any
 * screen shows. */
static void tb_menus_follow_screen(tb_game_menus *menus, tb_game_menus_screen from,
                                   tb_game_menus_screen to)
{
    tb_game_loop *const loop = menus->desc.loop;

    if (loop != NULL && from == TB_GAME_MENUS_NONE && to == TB_GAME_MENUS_PAUSE)
    {
        /* A loop that is paused already is the game's to resume, unless it
         * waits for a player: that pause ends by itself, under the menu. */
        if (!tb_game_loop_paused(loop) || tb_menus_loop_awaits(menus))
        {
            tb_game_loop_set_paused(loop, true);
            menus->paused_loop = true;
        }
    }
    const bool leaves_pause = to == TB_GAME_MENUS_NONE || to == TB_GAME_MENUS_MAIN;
    if (loop != NULL && leaves_pause && menus->paused_loop)
    {
        tb_game_loop_set_paused(loop, false);
        menus->paused_loop = false;
    }
    if (to != TB_GAME_MENUS_NONE && !menus->raised_ui)
    {
        tb_menus_set_ui_priority(menus, TB_GAME_MENUS_UI_PRIORITY);
        menus->raised_ui = true;
    }
    menus->lowering_ui = to == TB_GAME_MENUS_NONE && menus->raised_ui;
}

/* Whether a player holds a key of the `ui` context, as they have it
 * bound. */
static bool tb_menus_ui_held(const tb_game_menus *menus)
{
    tb_input *const input = tb_menus_input(menus);
    const tb_input_context ui = tb_input_find_context(input, TB_INPUT_UI_CONTEXT);
    const size_t mappings = tb_input_context_mapping_count(input, ui);

    for (size_t index = 0; index < tb_input_player_count(input); index++)
    {
        const tb_input_player *const player = tb_input_player_at(input, index);
        for (size_t mapping = 0; mapping < mappings; mapping++)
        {
            const tb_input_key bound = tb_input_binding_key(player, ui, mapping);
            if (bound == TB_INPUT_KEY_NONE)
            {
                continue;
            }
            const tb_input_value value = tb_input_key_value(player, bound);
            if (value.x != 0.0f || value.y != 0.0f || value.z != 0.0f)
            {
                return true;
            }
        }
    }
    return false;
}

/* Put `ui` back under the game's contexts once the menus have closed and
 * the keys that worked them are let go: the press that chose New game is
 * not also the game's jump. */
static void tb_menus_lower_ui(tb_game_menus *menus, bool at_once)
{
    if (!menus->lowering_ui || tb_menus_input(menus) == NULL)
    {
        return;
    }
    if (!at_once && tb_menus_ui_held(menus))
    {
        return;
    }
    tb_menus_set_ui_priority(menus, TB_GAME_LOOP_UI_PRIORITY);
    menus->raised_ui = false;
    menus->lowering_ui = false;
}

static void tb_menus_on_menu(void *user, const tb_input_action_event *event)
{
    tb_game_menus *const menus = (tb_game_menus *)user;

    (void)event;
    menus->menu_pressed = true;
    menus->menu_stamp = menus->changes;
}

/* Follow every player's `ui_menu`, and walk the GUI by player 0's `ui`
 * actions. */
static bool tb_menus_bind_input(tb_game_menus *menus)
{
    tb_input *const input = tb_menus_input(menus);

    if (input == NULL || tb_input_player_count(input) == 0)
    {
        return false;
    }
    const tb_input_action menu = tb_input_find_action(input, TB_MENUS_ACTION_MENU);
    menus->menu_binding_count = tb_input_player_count(input);
    menus->menu_bindings =
        (tb_input_binding *)tb_calloc(menus->menu_binding_count, sizeof(*menus->menu_bindings));
    for (size_t index = 0; index < menus->menu_binding_count && menu.id != 0; index++)
    {
        menus->menu_bindings[index] =
            tb_input_bind(tb_input_player_at(input, index), menu, TB_INPUT_EVENT_TRIGGERED,
                          tb_menus_on_menu, menus);
    }
    tb_gui_use_input(menus->gui,
                     TB_TEMPORARY(tb_gui_input_desc, .player = tb_input_player_at(input, 0)));
    return true;
}

static void tb_menus_unbind_input(tb_game_menus *menus)
{
    tb_input *const input = tb_menus_input(menus);

    for (size_t index = 0; input != NULL && index < menus->menu_binding_count; index++)
    {
        tb_input_unbind(tb_input_player_at(input, index), menus->menu_bindings[index]);
    }
    tb_free(menus->menu_bindings);
    menus->menu_bindings = NULL;
    menus->menu_binding_count = 0;
}

/* ---------------------------------------------------------------------------
 * Showing a screen.
 * ------------------------------------------------------------------------- */

static tb_gamepad_family tb_menus_gamepad_family(const tb_game_menus *menus);

void tb_game_menus_refresh(tb_game_menus *menus)
{
    const tb_game_menus_screen screen = menus->screen;

    if (screen == TB_GAME_MENUS_MAIN || screen == TB_GAME_MENUS_PAUSE)
    {
        tb_menus_arrange_items(menus, screen);
    }
    if (screen == TB_GAME_MENUS_LOAD || screen == TB_GAME_MENUS_SAVE)
    {
        tb_menus_fill_slots(menus, screen);
    }
    if (screen == TB_GAME_MENUS_OPTIONS)
    {
        tb_options_menu_show_bindings(menus->options, tb_menus_gamepad_family(menus));
    }
}

/* Put the prompt in front of whatever was shown after it. */
static void tb_menus_raise_prompt(tb_game_menus *menus)
{
    if (menus->awaited != TB_INPUT_NO_PLAYER)
    {
        (void)tb_widget_show_modal(menus->screens[TB_GAME_MENUS_RECONNECT]);
    }
}

void tb_menus_show_now(tb_game_menus *menus, tb_game_menus_screen screen)
{
    const tb_game_menus_screen from = menus->screen;

    if (from == screen)
    {
        return;
    }
    if (from != TB_GAME_MENUS_NONE)
    {
        tb_widget_set_visible(menus->screens[from], false);
    }
    menus->screen = screen;
    menus->changes++;
    menus->skip_move = true;
    tb_menus_follow_screen(menus, from, screen);
    if (screen == TB_GAME_MENUS_NONE)
    {
        tb_gui_close_popups(menus->gui);
        tb_gui_clear_focus(menus->gui);
    }
    else
    {
        const tb_widget widget = menus->screens[screen];
        tb_game_menus_refresh(menus);
        tb_widget_set_visible(widget, true);
        (void)tb_widget_show_modal(widget);
        (void)tb_widget_focus_default(widget);
        /* A player with a controller sees where they are at once. */
        tb_gui_set_focus_visible(menus->gui, true);
        tb_menus_raise_prompt(menus);
    }
    tb_menus_trace(menus, "screen %s", tb_game_menus_screen_name(screen));
    if (menus->desc.callbacks.screen_changed != NULL)
    {
        menus->desc.callbacks.screen_changed(menus->desc.callbacks.user, from, screen);
    }
}

/* Go back from the options or a list to the screen it was shown from, and
 * give the focus back to the widget that had it there. */
static void tb_menus_return_now(tb_game_menus *menus)
{
    const tb_game_menus_screen from = menus->screen;
    const tb_widget focus = menus->return_focus[from];

    tb_menus_show_now(menus, menus->return_to[from]);
    if (tb_widget_alive(focus))
    {
        (void)tb_widget_focus(focus);
    }
}

/* Do what waits, once the frame is covered or at once. */
static void tb_menus_perform(tb_game_menus *menus)
{
    const tb_menus_action action = menus->pending;

    menus->pending = TB_MENUS_ACTION_NONE;
    switch (action)
    {
    case TB_MENUS_ACTION_SHOW:
        tb_menus_show_now(menus, menus->pending_screen);
        break;
    case TB_MENUS_ACTION_RETURN:
        tb_menus_return_now(menus);
        break;
    case TB_MENUS_ACTION_NEW_GAME:
        tb_menus_show_now(menus, TB_GAME_MENUS_NONE);
        tb_menus_trace(menus, "new game");
        if (menus->desc.callbacks.new_game != NULL)
        {
            menus->desc.callbacks.new_game(menus->desc.callbacks.user);
        }
        break;
    case TB_MENUS_ACTION_LOAD:
        tb_menus_perform_load(menus);
        break;
    case TB_MENUS_ACTION_TITLE:
        tb_menus_show_now(menus, TB_GAME_MENUS_MAIN);
        tb_menus_trace(menus, "returned to title");
        if (menus->desc.callbacks.return_to_title != NULL)
        {
            menus->desc.callbacks.return_to_title(menus->desc.callbacks.user);
        }
        break;
    case TB_MENUS_ACTION_NONE:
    default:
        break;
    }
}

static void tb_menus_on_covered(void *user)
{
    tb_menus_perform((tb_game_menus *)user);
}

/* Whether an action goes through the fade: every one but the pause menu's
 * coming and going over the game it pauses. */
static bool tb_menus_fades(const tb_game_menus *menus, tb_menus_action action,
                           tb_game_menus_screen to)
{
    const tb_game_menus_screen from = menus->screen;

    if (menus->desc.fade == NULL || menus->desc.fade_seconds <= 0.0)
    {
        return false;
    }
    if (action != TB_MENUS_ACTION_SHOW)
    {
        return true;
    }
    const bool opens_pause = from == TB_GAME_MENUS_NONE && to == TB_GAME_MENUS_PAUSE;
    const bool closes_pause = from == TB_GAME_MENUS_PAUSE && to == TB_GAME_MENUS_NONE;
    return !opens_pause && !closes_pause;
}

tb_game_menus_result tb_menus_request(tb_game_menus *menus, tb_menus_action action,
                                      tb_game_menus_screen screen, const char *slot, bool backup)
{
    if (menus->pending != TB_MENUS_ACTION_NONE)
    {
        return TB_GAME_MENUS_BUSY;
    }
    menus->pending = action;
    menus->pending_screen = screen;
    menus->pending_backup = backup;
    (void)tb_fmt_buffer(menus->pending_slot, sizeof(menus->pending_slot), "%s",
                        slot != NULL ? slot : "");
    if (!tb_menus_fades(menus, action, screen))
    {
        tb_menus_perform(menus);
        return TB_GAME_MENUS_OK;
    }
    tb_fade_transition_start(
        menus->desc.fade,
        TB_TEMPORARY(tb_fade_transition_desc, .out_seconds = menus->desc.fade_seconds,
                     .in_seconds = menus->desc.fade_seconds, .color = menus->desc.fade_color,
                     .swap = tb_menus_on_covered, .user = menus));
    return TB_GAME_MENUS_OK;
}

/* Show the options or a list from the screen shown, to go back to it. */
static tb_game_menus_result tb_menus_show_from(tb_game_menus *menus, tb_game_menus_screen screen)
{
    tb_gui_stats stats = {0};

    if (!menus->made[screen])
    {
        return TB_GAME_MENUS_UNAVAILABLE;
    }
    if (menus->pending != TB_MENUS_ACTION_NONE)
    {
        return TB_GAME_MENUS_BUSY;
    }
    /* Shown already: it keeps the way back it has. */
    if (menus->screen == screen)
    {
        return TB_GAME_MENUS_OK;
    }
    tb_gui_stats_of(menus->gui, &stats);
    menus->return_to[screen] = menus->screen;
    menus->return_focus[screen] = stats.focus;
    return tb_menus_request(menus, TB_MENUS_ACTION_SHOW, screen, NULL, false);
}

tb_game_menus_result tb_game_menus_show(tb_game_menus *menus, tb_game_menus_screen screen)
{
    if ((size_t)screen >= TB_GAME_MENUS_SCREEN_COUNT || screen == TB_GAME_MENUS_RECONNECT)
    {
        return TB_GAME_MENUS_INVALID;
    }
    if (screen == menus->screen && menus->pending == TB_MENUS_ACTION_NONE)
    {
        return TB_GAME_MENUS_OK;
    }
    if (screen == TB_GAME_MENUS_OPTIONS || screen == TB_GAME_MENUS_LOAD ||
        screen == TB_GAME_MENUS_SAVE)
    {
        return tb_menus_show_from(menus, screen);
    }
    if (screen != TB_GAME_MENUS_NONE && !menus->made[screen])
    {
        return TB_GAME_MENUS_UNAVAILABLE;
    }
    return tb_menus_request(menus, TB_MENUS_ACTION_SHOW, screen, NULL, false);
}

tb_game_menus_screen tb_game_menus_current(const tb_game_menus *menus)
{
    return menus->screen;
}

bool tb_game_menus_busy(const tb_game_menus *menus)
{
    return menus->pending != TB_MENUS_ACTION_NONE;
}

void tb_game_menus_set_pause_allowed(tb_game_menus *menus, bool allowed)
{
    menus->pause_allowed = allowed;
}

/* ---------------------------------------------------------------------------
 * Choices and questions.
 * ------------------------------------------------------------------------- */

void tb_menus_answered(tb_game_menus *menus)
{
    menus->changes++;
    menus->skip_move = true;
}

static void tb_menus_quit_now(tb_game_menus *menus)
{
    tb_menus_trace(menus, "quit");
    if (menus->desc.callbacks.quit != NULL)
    {
        menus->desc.callbacks.quit(menus->desc.callbacks.user);
        return;
    }
    if (menus->quit != NULL)
    {
        menus->quit(menus->quit_context);
        return;
    }
    tb_game_loop_quit(menus->desc.loop);
}

static void tb_menus_on_quit_answer(tb_message_result result, void *user)
{
    tb_game_menus *const menus = (tb_game_menus *)user;

    tb_menus_answered(menus);
    if (result == TB_MESSAGE_RESULT_YES)
    {
        tb_menus_quit_now(menus);
    }
}

static void tb_menus_on_title_answer(tb_message_result result, void *user)
{
    tb_game_menus *const menus = (tb_game_menus *)user;

    tb_menus_answered(menus);
    if (result == TB_MESSAGE_RESULT_YES)
    {
        (void)tb_menus_request(menus, TB_MENUS_ACTION_TITLE, TB_GAME_MENUS_MAIN, NULL, false);
    }
}

/* Ask before doing what cannot be undone, or do it at once where the game
 * turned the question off. */
static void tb_menus_ask(tb_game_menus *menus, tb_game_menus_question question,
                         tb_game_menus_string title, tb_game_menus_string warning,
                         tb_message_callback *answer)
{
    if (menus->desc.unasked[question])
    {
        answer(TB_MESSAGE_RESULT_YES, menus);
        return;
    }
    (void)tb_gui_message_box(menus->gui, tb_menus_text(menus, title), tb_menus_text(menus, warning),
                             TB_MESSAGE_YES_NO, answer, menus);
}

tb_game_menus_result tb_game_menus_choose(tb_game_menus *menus, tb_game_menus_item item)
{
    tb_save_info newest = TB_ZERO;

    if ((size_t)item >= TB_GAME_MENUS_ITEM_COUNT)
    {
        return TB_GAME_MENUS_INVALID;
    }
    if (menus->pending != TB_MENUS_ACTION_NONE)
    {
        return TB_GAME_MENUS_BUSY;
    }
    if (!tb_menus_item_possible(menus, item))
    {
        return TB_GAME_MENUS_UNAVAILABLE;
    }
    switch (item)
    {
    case TB_GAME_MENUS_ITEM_NEW_GAME:
        return tb_menus_request(menus, TB_MENUS_ACTION_NEW_GAME, TB_GAME_MENUS_NONE, NULL, false);
    case TB_GAME_MENUS_ITEM_CONTINUE:
        if (!tb_menus_newest(menus, &newest))
        {
            return TB_GAME_MENUS_UNAVAILABLE;
        }
        return tb_game_menus_load_slot(menus, newest.slot, false);
    case TB_GAME_MENUS_ITEM_LOAD:
        return tb_menus_show_from(menus, TB_GAME_MENUS_LOAD);
    case TB_GAME_MENUS_ITEM_SAVE:
        return tb_menus_show_from(menus, TB_GAME_MENUS_SAVE);
    case TB_GAME_MENUS_ITEM_OPTIONS:
    case TB_GAME_MENUS_ITEM_PAUSE_OPTIONS:
        return tb_menus_show_from(menus, TB_GAME_MENUS_OPTIONS);
    case TB_GAME_MENUS_ITEM_QUIT:
    case TB_GAME_MENUS_ITEM_PAUSE_QUIT:
        tb_menus_ask(menus, TB_GAME_MENUS_ASK_QUIT, TB_GAME_MENUS_TEXT_QUIT_QUESTION,
                     TB_GAME_MENUS_TEXT_QUIT_WARNING, tb_menus_on_quit_answer);
        return TB_GAME_MENUS_OK;
    case TB_GAME_MENUS_ITEM_RESUME:
        return tb_menus_request(menus, TB_MENUS_ACTION_SHOW, TB_GAME_MENUS_NONE, NULL, false);
    case TB_GAME_MENUS_ITEM_RETURN_TO_TITLE:
        tb_menus_ask(menus, TB_GAME_MENUS_ASK_RETURN_TO_TITLE, TB_GAME_MENUS_TEXT_TITLE_QUESTION,
                     TB_GAME_MENUS_TEXT_TITLE_WARNING, tb_menus_on_title_answer);
        return TB_GAME_MENUS_OK;
    case TB_GAME_MENUS_ITEM_COUNT:
    default:
        return TB_GAME_MENUS_INVALID;
    }
}

/* Back, from a screen: the main menu asks whether to quit; the pause menu
 * resumes; the options ask whether to keep changes, then go back; a list
 * goes back. */
static void tb_menus_back(tb_game_menus *menus)
{
    switch (menus->screen)
    {
    case TB_GAME_MENUS_MAIN:
        (void)tb_game_menus_choose(menus, TB_GAME_MENUS_ITEM_QUIT);
        return;
    case TB_GAME_MENUS_PAUSE:
        (void)tb_game_menus_choose(menus, TB_GAME_MENUS_ITEM_RESUME);
        return;
    case TB_GAME_MENUS_OPTIONS:
        tb_options_menu_back(menus->options);
        return;
    case TB_GAME_MENUS_LOAD:
    case TB_GAME_MENUS_SAVE:
        (void)tb_menus_request(menus, TB_MENUS_ACTION_RETURN, TB_GAME_MENUS_NONE, NULL, false);
        return;
    case TB_GAME_MENUS_NONE:
    case TB_GAME_MENUS_RECONNECT:
    case TB_GAME_MENUS_SCREEN_COUNT:
    default:
        return;
    }
}

static void tb_menus_on_back_event(const tb_gui_event *event, void *user)
{
    tb_game_menus *const menus = (tb_game_menus *)user;

    tb_gui_accept_event(event);
    /* Escape is `ui_menu` and Back at once: having opened the pause menu,
     * it does not also close it. */
    if (menus->opened_by_menu)
    {
        return;
    }
    tb_menus_back(menus);
}

static void tb_menus_on_options_closed(void *user)
{
    tb_game_menus *const menus = (tb_game_menus *)user;

    /* The question about changes not applied was answered, or none was
     * asked. */
    tb_menus_answered(menus);
    if (menus->screen == TB_GAME_MENUS_OPTIONS)
    {
        (void)tb_menus_request(menus, TB_MENUS_ACTION_RETURN, TB_GAME_MENUS_NONE, NULL, false);
    }
}

static void tb_menus_on_options_trace(void *user, const char *what)
{
    tb_menus_trace((const tb_game_menus *)user, "%s", what);
}

/* A binding changed: the game is told as it asked to be, with its own
 * `user`. */
static void tb_menus_on_options_rebound(void *user)
{
    const tb_game_menus *const menus = (const tb_game_menus *)user;

    if (menus->desc.options.rebound != NULL)
    {
        menus->desc.options.rebound(menus->desc.callbacks.user);
    }
}

/* The family of the first gamepad plugged in, which the bindings' keys are
 * labelled for. */
static tb_gamepad_family tb_menus_gamepad_family(const tb_game_menus *menus)
{
    for (size_t slot = 0; menus->desc.loop != NULL && slot < TB_GAMEPAD_SLOT_COUNT; slot++)
    {
        tb_gamepad_info info = TB_ZERO;
        tb_game_loop_gamepad_info(menus->desc.loop, slot, &info);
        if (info.name[0] != '\0' || info.family != TB_GAMEPAD_FAMILY_GENERIC)
        {
            return info.family;
        }
    }
    return menus->desc.options.gamepad_family;
}

/* The item a command chooses: the options and the way out are one command
 * in both menus. */
static tb_game_menus_item tb_menus_command_item(const tb_game_menus *menus,
                                                tb_menus_command command)
{
    const bool paused = menus->screen == TB_GAME_MENUS_PAUSE;

    switch (command)
    {
    case TB_MENUS_COMMAND_NEW_GAME:
        return TB_GAME_MENUS_ITEM_NEW_GAME;
    case TB_MENUS_COMMAND_CONTINUE:
        return TB_GAME_MENUS_ITEM_CONTINUE;
    case TB_MENUS_COMMAND_LOAD:
        return TB_GAME_MENUS_ITEM_LOAD;
    case TB_MENUS_COMMAND_OPTIONS:
        return paused ? TB_GAME_MENUS_ITEM_PAUSE_OPTIONS : TB_GAME_MENUS_ITEM_OPTIONS;
    case TB_MENUS_COMMAND_QUIT:
        return paused ? TB_GAME_MENUS_ITEM_PAUSE_QUIT : TB_GAME_MENUS_ITEM_QUIT;
    case TB_MENUS_COMMAND_RESUME:
        return TB_GAME_MENUS_ITEM_RESUME;
    case TB_MENUS_COMMAND_SAVE:
        return TB_GAME_MENUS_ITEM_SAVE;
    case TB_MENUS_COMMAND_RETURN_TO_TITLE:
        return TB_GAME_MENUS_ITEM_RETURN_TO_TITLE;
    case TB_MENUS_COMMAND_BACK:
    case TB_MENUS_COMMAND_COUNT:
    default:
        return TB_GAME_MENUS_ITEM_COUNT;
    }
}

static void tb_menus_on_command(const tb_gui_event *event, void *user)
{
    const tb_menus_target *const target = (const tb_menus_target *)user;
    tb_game_menus *const menus = target->menus;
    const tb_menus_command command = (tb_menus_command)target->index;

    (void)event;
    /* A target is one of the menus' own, made with a command's number. */
    TB_ASSERT(target->index < TB_MENUS_COMMAND_COUNT);
    if (target->index >= TB_MENUS_COMMAND_COUNT || menus->pending != TB_MENUS_ACTION_NONE)
    {
        return;
    }
    tb_menus_play_choose(menus);
    if (command == TB_MENUS_COMMAND_BACK)
    {
        tb_menus_back(menus);
        return;
    }
    const tb_game_menus_result result =
        tb_game_menus_choose(menus, tb_menus_command_item(menus, command));
    if (result != TB_GAME_MENUS_OK)
    {
        tb_menus_trace(menus, "%s: %s", tb_menus_command_names[command],
                       tb_game_menus_result_name(result));
    }
}

/* ---------------------------------------------------------------------------
 * Building the screens.
 * ------------------------------------------------------------------------- */

static void tb_menus_on_reload(tb_widget widget, const tb_gui_file_error *error, void *user);

/* What code gives a screen once its widget is built: its place in the
 * menus, its text, its items or its slots, and Back. */
static void tb_menus_prepare(tb_game_menus *menus, tb_game_menus_screen screen, tb_widget widget)
{
    const bool shown = screen == menus->screen ||
                       (screen == TB_GAME_MENUS_RECONNECT && menus->awaited != TB_INPUT_NO_PLAYER);
    tb_grid_options placed = {0};

    menus->screens[screen] = widget;
    /* A screen that is in no grid, as one built in code may be, fills its
     * parent's first cell. */
    if (!tb_grid_info(widget, &placed))
    {
        (void)tb_grid(widget, TB_TEMPORARY(tb_grid_options, .sticky = TB_STICKY_NSEW));
    }
    if (menus->desc.theme != NULL)
    {
        (void)tb_widget_set_style_theme(widget, menus->desc.theme);
    }
    if (screen == TB_GAME_MENUS_OPTIONS)
    {
        tb_options_menu_set_screen(menus->options, widget);
    }
    else if (screen != TB_GAME_MENUS_RECONNECT)
    {
        (void)tb_unbind(widget, TB_GUI_EVENT_BACK, tb_menus_on_back_event, menus);
        (void)tb_bind(widget, TB_GUI_EVENT_BACK, tb_menus_on_back_event, menus);
    }
    tb_menus_write_text(menus, screen);
    if (screen == TB_GAME_MENUS_MAIN || screen == TB_GAME_MENUS_PAUSE)
    {
        tb_menus_arrange_items(menus, screen);
    }
    if (screen == TB_GAME_MENUS_LOAD || screen == TB_GAME_MENUS_SAVE)
    {
        tb_menus_fill_slots(menus, screen);
    }
    tb_widget_set_visible(widget, shown);
    if (shown)
    {
        (void)tb_widget_show_modal(widget);
        (void)tb_widget_focus_default(widget);
        tb_menus_raise_prompt(menus);
    }
}

/* Build a screen's widget from the game's file, or the engine's own
 * layout. */
static tb_gui_file_result tb_menus_build(tb_game_menus *menus, tb_game_menus_screen screen,
                                         tb_widget *widget, tb_gui_file_error *error)
{
    const char *const path = menus->desc.layouts[screen];
    size_t length = 0;

    if (path != NULL)
    {
        return tb_gui_load_file(menus->parent, menus->desc.files, path, widget, error);
    }
    const char *const text = tb_game_menus_layout(screen, &length);
    return tb_gui_load(menus->parent, text, length, tb_game_menus_screen_name(screen), widget,
                       error);
}

static void tb_menus_watch(tb_game_menus *menus, tb_game_menus_screen screen)
{
    const char *const path = menus->desc.layouts[screen];

    if (!menus->desc.watch || path == NULL)
    {
        return;
    }
    (void)tb_gui_watch(menus->screens[screen], menus->desc.files, path,
                       TB_TEMPORARY(tb_gui_watch_options, .callback = tb_menus_on_reload,
                                    .user = &menus->watches[screen]));
}

static void tb_menus_on_reload(tb_widget widget, const tb_gui_file_error *error, void *user)
{
    const tb_menus_target *const target = (const tb_menus_target *)user;

    if (error != NULL)
    {
        tb_menus_trace(target->menus, "layout not loaded: %s", error->message);
        return;
    }
    tb_menus_prepare(target->menus, target->screen, widget);
}

tb_game_menus_result tb_game_menus_reload(tb_game_menus *menus, tb_game_menus_screen screen,
                                          tb_gui_file_error *error)
{
    tb_widget built = TB_WIDGET_NONE;

    if ((size_t)screen >= TB_GAME_MENUS_SCREEN_COUNT || screen == TB_GAME_MENUS_NONE)
    {
        return TB_GAME_MENUS_INVALID;
    }
    if (!menus->made[screen])
    {
        return TB_GAME_MENUS_UNAVAILABLE;
    }
    if (tb_menus_build(menus, screen, &built, error) != TB_GUI_FILE_OK)
    {
        return TB_GAME_MENUS_LAYOUT_FAILED;
    }
    tb_widget_destroy(menus->screens[screen]);
    tb_menus_prepare(menus, screen, built);
    tb_menus_watch(menus, screen);
    return TB_GAME_MENUS_OK;
}

tb_game_menus_result tb_game_menus_set_screen_widget(tb_game_menus *menus,
                                                     tb_game_menus_screen screen, tb_widget widget)
{
    if ((size_t)screen >= TB_GAME_MENUS_SCREEN_COUNT || screen == TB_GAME_MENUS_NONE ||
        !tb_widget_alive(widget) || widget.gui != menus->gui)
    {
        return TB_GAME_MENUS_INVALID;
    }
    if (!menus->made[screen])
    {
        return TB_GAME_MENUS_UNAVAILABLE;
    }
    if (!tb_widget_equal(widget, menus->screens[screen]))
    {
        tb_widget_destroy(menus->screens[screen]);
    }
    tb_menus_prepare(menus, screen, widget);
    return TB_GAME_MENUS_OK;
}

tb_widget tb_game_menus_screen_widget(const tb_game_menus *menus, tb_game_menus_screen screen)
{
    if ((size_t)screen >= TB_GAME_MENUS_SCREEN_COUNT || !menus->made[screen])
    {
        return TB_WIDGET_NONE;
    }
    return menus->screens[screen];
}

void tb_game_menus_set_strings(tb_game_menus *menus, const char *const *strings, size_t count)
{
    menus->desc.strings = strings;
    menus->desc.string_count = strings != NULL ? count : 0;
    if (menus->options != NULL)
    {
        const tb_options_menu_strings options = tb_menus_options_strings(menus);
        tb_options_menu_set_strings(menus->options, &options);
    }
    for (size_t screen = 1; screen < TB_GAME_MENUS_SCREEN_COUNT; screen++)
    {
        if (!menus->made[screen])
        {
            continue;
        }
        tb_menus_write_text(menus, (tb_game_menus_screen)screen);
        if (screen == TB_GAME_MENUS_MAIN || screen == TB_GAME_MENUS_PAUSE)
        {
            tb_menus_arrange_items(menus, (tb_game_menus_screen)screen);
        }
    }
    tb_game_menus_refresh(menus);
    /* The prompt is written again, in the new text, at the next update. */
    if (menus->awaited != TB_INPUT_NO_PLAYER)
    {
        tb_widget_set_visible(menus->screens[TB_GAME_MENUS_RECONNECT], false);
        menus->awaited = TB_INPUT_NO_PLAYER;
    }
}

tb_options_menu *tb_game_menus_options(tb_game_menus *menus)
{
    return menus->options;
}

/* ---------------------------------------------------------------------------
 * The prompt for a gamepad that went.
 * ------------------------------------------------------------------------- */

/* The player the loop waits for, the first of them; none when it waits for
 * nobody. */
static size_t tb_menus_find_awaited(const tb_game_menus *menus)
{
    tb_input *const input = tb_game_loop_input(menus->desc.loop);

    if (input == NULL)
    {
        return TB_INPUT_NO_PLAYER;
    }
    for (size_t index = 0; index < tb_input_player_count(input); index++)
    {
        if (tb_game_loop_awaiting_player(menus->desc.loop, index))
        {
            return index;
        }
    }
    return TB_INPUT_NO_PLAYER;
}

/* Name the player and what to press, and put the prompt over everything. */
static void tb_menus_show_prompt(tb_game_menus *menus, size_t player)
{
    tb_input *const input = tb_game_loop_input(menus->desc.loop);
    const tb_widget prompt = menus->screens[TB_GAME_MENUS_RECONNECT];
    tb_input_window_prompt button = TB_ZERO;
    char number[TB_MENUS_NUMBER_CAPACITY] = {0};
    char text[TB_GAME_MENUS_TEXT_CAPACITY] = {0};

    (void)tb_fmt_buffer(number, sizeof(number), "%zu", player + 1);
    const bool named =
        tb_game_loop_action_prompt(menus->desc.loop, player,
                                   tb_input_find_context(input, TB_INPUT_UI_CONTEXT),
                                   tb_input_find_action(input, TB_MENUS_ACTION_ACCEPT), &button) &&
        button.label[0] != '\0';
    const tb_menus_place places[] = {{"{player}", number}, {"{button}", button.label}};
    (void)tb_menus_fill(text, sizeof(text),
                        tb_menus_text(menus, named ? TB_GAME_MENUS_TEXT_RECONNECT
                                                   : TB_GAME_MENUS_TEXT_RECONNECT_ANY),
                        places, sizeof(places) / sizeof(places[0]));
    tb_menus_set_text(tb_widget_find(prompt, TB_MENUS_PROMPT_TEXT_PATH), text);
    tb_widget_set_visible(prompt, true);
    (void)tb_widget_show_modal(prompt);
    menus->awaited = player;
    menus->prompt_linger = false;
    menus->skip_move = true;
    tb_menus_trace(menus, "awaiting player %zu", player + 1);
}

/* Show the prompt while the loop waits for a player, and take it away once
 * they are back: an update later, so that the button they pressed to come
 * back is the prompt's, and chooses nothing under it. */
static void tb_menus_follow_awaited(tb_game_menus *menus)
{
    if (menus->desc.loop == NULL || !menus->made[TB_GAME_MENUS_RECONNECT])
    {
        return;
    }
    const size_t awaited = tb_menus_find_awaited(menus);
    if (awaited == menus->awaited)
    {
        menus->prompt_linger = false;
        return;
    }
    if (awaited != TB_INPUT_NO_PLAYER)
    {
        tb_menus_show_prompt(menus, awaited);
        return;
    }
    if (!menus->prompt_linger)
    {
        menus->prompt_linger = true;
        return;
    }
    tb_widget_set_visible(menus->screens[TB_GAME_MENUS_RECONNECT], false);
    tb_menus_trace(menus, "player %zu is back", menus->awaited + 1);
    menus->awaited = TB_INPUT_NO_PLAYER;
    menus->prompt_linger = false;
    menus->skip_move = true;
    tb_menus_answered(menus);
}

size_t tb_game_menus_awaited_player(const tb_game_menus *menus)
{
    return menus->awaited;
}

/* ---------------------------------------------------------------------------
 * A frame.
 * ------------------------------------------------------------------------- */

/* The loop's `ui_menu` opens the pause menu over the game, and closes it:
 * unless the press that triggered it already did something in the menus,
 * as Escape does when it goes back or answers a question. */
static void tb_menus_follow_menu_action(tb_game_menus *menus)
{
    const bool pressed = menus->menu_pressed;

    menus->menu_pressed = false;
    if (!pressed || menus->menu_stamp != menus->changes || !menus->pause_allowed ||
        menus->pending != TB_MENUS_ACTION_NONE || menus->awaited != TB_INPUT_NO_PLAYER)
    {
        return;
    }
    if (menus->screen == TB_GAME_MENUS_NONE && menus->made[TB_GAME_MENUS_PAUSE])
    {
        menus->opened_by_menu = tb_game_menus_show(menus, TB_GAME_MENUS_PAUSE) == TB_GAME_MENUS_OK;
        return;
    }
    if (menus->screen == TB_GAME_MENUS_PAUSE)
    {
        tb_gui_stats stats = {0};
        tb_gui_stats_of(menus->gui, &stats);
        /* A question over the pause menu has the press, not the menu. */
        if (tb_widget_equal(stats.modal, menus->screens[TB_GAME_MENUS_PAUSE]))
        {
            (void)tb_game_menus_show(menus, TB_GAME_MENUS_NONE);
        }
    }
}

void tb_game_menus_update(tb_game_menus *menus, double seconds)
{
    if (menus->desc.fade != NULL)
    {
        (void)tb_fade_transition_advance(menus->desc.fade, seconds);
    }
    menus->opened_by_menu = false;
    tb_menus_lower_ui(menus, false);
    tb_menus_follow_menu_action(menus);
    tb_menus_follow_awaited(menus);
    if (menus->options != NULL && menus->screen == TB_GAME_MENUS_OPTIONS)
    {
        tb_options_menu_update(menus->options);
    }
    tb_menus_follow_focus(menus);
}

bool tb_game_menus_takes_event(const tb_game_menus *menus, const tb_window_event *event)
{
    return tb_menus_input(menus) != NULL && event->type == TB_WINDOW_EVENT_KEY_DOWN &&
           event->key == TB_KEY_ESCAPE;
}

/* ---------------------------------------------------------------------------
 * Making and releasing the menus.
 * ------------------------------------------------------------------------- */

/* Add a sentence to a report's message. */
static void tb_menus_note(tb_game_menus_report *report, const char *note)
{
    const size_t used = tb_str_length(report->message);

    (void)tb_fmt_buffer(report->message + used, sizeof(report->message) - used, "%s%s",
                        used > 0 ? "; " : "", note);
}

/* Why a description cannot be made into menus; NULL when it can. */
static const char *tb_menus_check(const tb_game_menus_desc *desc)
{
    if (desc->gui == NULL)
    {
        return "the menus need a GUI";
    }
    if (desc->settings != NULL && desc->engine == NULL)
    {
        return "the settings were given without the engine's settings";
    }
    if (desc->parent.gui != NULL &&
        (!tb_widget_alive(desc->parent) || desc->parent.gui != desc->gui))
    {
        return "the parent is not a widget of the GUI";
    }
    if (desc->save_slots > TB_GAME_MENUS_MOST_SLOTS)
    {
        return "more save slots than a list shows";
    }
    for (size_t screen = 0; screen < TB_GAME_MENUS_SCREEN_COUNT; screen++)
    {
        if (desc->layouts[screen] != NULL && desc->files == NULL)
        {
            return "a layout's path was given without a VFS";
        }
    }
    for (size_t index = 0; index < desc->item_count; index++)
    {
        const tb_game_menus_custom_item *const item = &desc->items[index];
        const bool placed =
            item->screen == TB_GAME_MENUS_MAIN || item->screen == TB_GAME_MENUS_PAUSE;
        if (!placed || item->name == NULL || item->title == NULL || item->chosen == NULL)
        {
            return "an item of the game's needs a menu, a name, a title and a function";
        }
    }
    return NULL;
}

/* Whether a screen has what it needs, and for a report, why not. */
static bool tb_menus_wants(const tb_game_menus *menus, tb_game_menus_screen screen,
                           tb_game_menus_report *report)
{
    const tb_game_menus_callbacks *const callbacks = &menus->desc.callbacks;

    switch (screen)
    {
    case TB_GAME_MENUS_OPTIONS:
        if (menus->desc.settings == NULL)
        {
            tb_menus_note(report, "no options: no settings");
            return false;
        }
        return true;
    case TB_GAME_MENUS_LOAD:
        if (menus->store == NULL || callbacks->load == NULL)
        {
            tb_menus_note(report, menus->store == NULL ? "no loading: no saves"
                                                       : "no loading: no load callback");
            return false;
        }
        return true;
    case TB_GAME_MENUS_SAVE:
        if (menus->store == NULL || callbacks->save == NULL)
        {
            tb_menus_note(report, menus->store == NULL ? "no saving: no saves"
                                                       : "no saving: no save callback");
            return false;
        }
        return true;
    case TB_GAME_MENUS_RECONNECT:
        if (menus->desc.loop == NULL)
        {
            tb_menus_note(report, "no reconnect prompt: no game loop");
            return false;
        }
        return true;
    case TB_GAME_MENUS_NONE:
        return false;
    case TB_GAME_MENUS_MAIN:
    case TB_GAME_MENUS_PAUSE:
    case TB_GAME_MENUS_SCREEN_COUNT:
    default:
        return true;
    }
}

/* Register the commands the layout files name; false, with the name, when
 * the GUI has one already. */
static bool tb_menus_register(tb_game_menus *menus, const char **taken)
{
    for (size_t index = 0; index < TB_MENUS_COMMAND_COUNT; index++)
    {
        menus->commands[index] = TB_LITERAL(tb_menus_target){.menus = menus, .index = index};
        menus->registered[index] =
            tb_gui_register_command(menus->gui, tb_menus_command_names[index], tb_menus_on_command,
                                    &menus->commands[index]);
        if (!menus->registered[index])
        {
            *taken = tb_menus_command_names[index];
            return false;
        }
    }
    return true;
}

/* The options menu, whose commands the options' layout names, made before
 * the layout is built. */
static void tb_menus_make_options(tb_game_menus *menus)
{
    const tb_options_menu_strings strings = tb_menus_options_strings(menus);
    tb_options_menu_desc options = menus->desc.options;

    options.screen = TB_WIDGET_NONE;
    options.settings = menus->desc.settings;
    options.engine = menus->desc.engine;
    options.closed = tb_menus_on_options_closed;
    options.trace = tb_menus_on_options_trace;
    options.user = menus;
    options.strings = &strings;
    options.rebound = tb_menus_on_options_rebound;
    if (options.input == NULL && menus->desc.loop != NULL)
    {
        options.input = tb_game_loop_input(menus->desc.loop);
    }
    tb_gui_set_settings(menus->gui, menus->desc.settings);
    menus->options = tb_options_menu_create(menus->gui, &options);
}

/* What the report says of the menus once they are made. */
static void tb_menus_fill_report(const tb_game_menus *menus, tb_game_menus_report *report)
{
    const tb_game_menus_desc *const desc = &menus->desc;

    for (size_t screen = 0; screen < TB_GAME_MENUS_SCREEN_COUNT; screen++)
    {
        report->screens[screen] = menus->made[screen];
    }
    for (size_t item = 0; item < TB_GAME_MENUS_ITEM_COUNT; item++)
    {
        report->items[item] = tb_menus_item_possible(menus, (tb_game_menus_item)item);
    }
    report->pauses = desc->loop != NULL;
    report->input = menus->menu_binding_count > 0;
    report->sounds =
        desc->audio != NULL && (desc->move_sound != NULL || desc->choose_sound != NULL);
    report->fades = desc->fade != NULL && desc->fade_seconds > 0.0;
    if (!tb_menus_can_quit(menus))
    {
        tb_menus_note(report, "no quit: no game loop and no quit callback");
    }
    if (!report->input)
    {
        tb_menus_note(report, desc->loop == NULL ? "no input bound: no game loop"
                                                 : "no input bound: the game's own");
    }
    if (!report->sounds)
    {
        tb_menus_note(report, desc->audio == NULL ? "no sounds: no audio" : "no sounds: no paths");
    }
    if (!report->fades)
    {
        tb_menus_note(report, desc->fade == NULL ? "no fades: no fade" : "no fades: no seconds");
    }
}

tb_game_menus_result tb_menus_create(const tb_game_menus_desc *desc, tb_menus_quit_function *quit,
                                     void *quit_context, tb_game_menus **menus,
                                     tb_game_menus_report *report)
{
    tb_game_menus_report local = TB_ZERO;
    tb_game_menus_report *const told = report != NULL ? report : &local;
    const char *taken = NULL;

    TB_ASSERT(desc != NULL && menus != NULL);
    *menus = NULL;
    *told = TB_LITERAL(tb_game_menus_report) TB_ZERO;
    const char *const wrong = tb_menus_check(desc);
    if (wrong != NULL)
    {
        tb_menus_note(told, wrong);
        return TB_GAME_MENUS_INVALID;
    }
    tb_game_menus *const made = (tb_game_menus *)tb_calloc(1, sizeof(*made));
    made->desc = *desc;
    made->gui = desc->gui;
    made->parent = tb_widget_alive(desc->parent) ? desc->parent : tb_gui_root(desc->gui);
    made->store = desc->store;
    if (made->store == NULL && desc->saves != NULL)
    {
        made->store = tb_save_games_store(desc->saves);
    }
    if (made->desc.save_slots == 0)
    {
        made->desc.save_slots = TB_GAME_MENUS_DEFAULT_SAVE_SLOTS;
    }
    made->quit = quit;
    made->quit_context = quit_context;
    made->awaited = TB_INPUT_NO_PLAYER;
    made->pause_allowed = true;
    made->customs = (tb_menus_target *)tb_calloc(desc->item_count > 0 ? desc->item_count : 1,
                                                 sizeof(*made->customs));
    for (size_t index = 0; index < desc->item_count; index++)
    {
        made->customs[index] = TB_LITERAL(tb_menus_target){.menus = made, .index = index};
    }
    if (!tb_menus_register(made, &taken))
    {
        (void)tb_fmt_buffer(told->message, sizeof(told->message),
                            "the GUI already has a command named %s", taken);
        tb_game_menus_destroy(made);
        return TB_GAME_MENUS_INVALID;
    }
    if (!tb_widget_alive(desc->parent))
    {
        (void)tb_grid_column_configure(made->parent, 0,
                                       TB_TEMPORARY(tb_grid_track, .weight = 1.0f));
        (void)tb_grid_row_configure(made->parent, 0, TB_TEMPORARY(tb_grid_track, .weight = 1.0f));
    }
    if (desc->settings != NULL)
    {
        tb_menus_make_options(made);
    }
    for (size_t index = 1; index < TB_GAME_MENUS_SCREEN_COUNT; index++)
    {
        const tb_game_menus_screen screen = (tb_game_menus_screen)index;
        tb_widget built = TB_WIDGET_NONE;
        made->watches[index] = TB_LITERAL(tb_menus_target){.menus = made, .screen = screen};
        if (!tb_menus_wants(made, screen, told))
        {
            continue;
        }
        if (tb_menus_build(made, screen, &built, &told->layout_error) != TB_GUI_FILE_OK)
        {
            (void)tb_fmt_buffer(told->message, sizeof(told->message), "%s",
                                told->layout_error.message);
            tb_game_menus_destroy(made);
            return TB_GAME_MENUS_LAYOUT_FAILED;
        }
        made->made[index] = true;
        tb_menus_prepare(made, screen, built);
        tb_menus_watch(made, screen);
    }
    /* The items that lead to a screen were arranged before it was made. */
    tb_menus_arrange_items(made, TB_GAME_MENUS_MAIN);
    tb_menus_arrange_items(made, TB_GAME_MENUS_PAUSE);
    (void)tb_menus_bind_input(made);
    tb_menus_fill_report(made, told);
    *menus = made;
    return TB_GAME_MENUS_OK;
}

tb_game_menus_result tb_game_menus_create(const tb_game_menus_desc *desc, tb_game_menus **menus,
                                          tb_game_menus_report *report)
{
    return tb_menus_create(desc, NULL, NULL, menus, report);
}

void tb_game_menus_destroy(tb_game_menus *menus)
{
    if (menus == NULL)
    {
        return;
    }
    if (menus->paused_loop)
    {
        tb_game_loop_set_paused(menus->desc.loop, false);
    }
    /* A fade on its way out would call menus that are gone: it goes on,
     * and swaps nothing. */
    if (menus->pending != TB_MENUS_ACTION_NONE && menus->desc.fade != NULL &&
        menus->desc.fade->user == menus)
    {
        menus->desc.fade->swap = NULL;
        menus->desc.fade->user = NULL;
    }
    menus->lowering_ui = menus->raised_ui;
    tb_menus_lower_ui(menus, true);
    tb_menus_unbind_input(menus);
    for (size_t screen = 1; screen < TB_GAME_MENUS_SCREEN_COUNT; screen++)
    {
        if (menus->made[screen])
        {
            tb_widget_destroy(menus->screens[screen]);
        }
    }
    tb_options_menu_destroy(menus->options);
    for (size_t index = 0; index < TB_MENUS_COMMAND_COUNT; index++)
    {
        if (menus->registered[index])
        {
            (void)tb_gui_unregister_command(menus->gui, tb_menus_command_names[index]);
        }
    }
    tb_free(menus->customs);
    tb_free(menus);
}
