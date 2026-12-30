/* The menus' lists of slots, to load and to save in: a button for each
 * slot of the store, its line of text, the question before a save is
 * written over, and the dialog that says why a load or a save failed. */
#include "game_menus_internal.h"

#include "badger/assert.h"
#include "badger/fmt.h"
#include "badger/str.h"

/* Where a list's widgets are, under its screen. */
#define TB_MENUS_SLOTS_PATH "panel/slots"
#define TB_MENUS_EMPTY_PATH "panel/empty"

/* Units between two slots' buttons. */
#define TB_MENUS_SLOT_SPACING 4.0f

/* Bytes of a dialog's text: why, the game's reason, and a question. */
#define TB_MENUS_DIALOG_CAPACITY (2 * TB_GAME_MENUS_TEXT_CAPACITY)

/* Bytes of a time as the lists write it: "2026-12-19 14:03 UTC". */
#define TB_MENUS_TIME_CAPACITY 32

#define TB_MENUS_SECONDS_PER_DAY 86400
#define TB_MENUS_SECONDS_PER_HOUR 3600
#define TB_MENUS_SECONDS_PER_MINUTE 60

/* The list a screen shows. */
static size_t tb_menus_list_of(tb_game_menus_screen screen)
{
    return screen == TB_GAME_MENUS_LOAD ? TB_MENUS_LIST_LOAD : TB_MENUS_LIST_SAVE;
}

bool tb_menus_newest(tb_game_menus *menus, tb_save_info *info)
{
    tb_save_info listed[TB_GAME_MENUS_MOST_SLOTS] = TB_ZERO;

    if (menus->desc.saves != NULL)
    {
        return tb_save_games_continue(menus->desc.saves, info) == TB_SAVE_OK;
    }
    if (menus->store == NULL)
    {
        return false;
    }
    const size_t total = tb_save_list(menus->store, listed, TB_GAME_MENUS_MOST_SLOTS);
    const size_t count = total < TB_GAME_MENUS_MOST_SLOTS ? total : TB_GAME_MENUS_MOST_SLOTS;
    for (size_t index = 0; index < count; index++)
    {
        if (listed[index].state == TB_SAVE_OK)
        {
            *info = listed[index];
            return true;
        }
    }
    return false;
}

/* ---------------------------------------------------------------------------
 * A slot's line.
 * ------------------------------------------------------------------------- */

/* A time as UTC seconds since 1970, written as a date and a time of day:
 * the days since 1970 turned into a date of the proleptic Gregorian
 * calendar, by eras of 400 years. Empty for a time before 1970, which no
 * save has. */
static void tb_menus_write_time(int64_t seconds, char text[TB_MENUS_TIME_CAPACITY])
{
    text[0] = '\0';
    if (seconds <= 0)
    {
        return;
    }
    const int64_t days = seconds / TB_MENUS_SECONDS_PER_DAY;
    const int64_t of_day = seconds % TB_MENUS_SECONDS_PER_DAY;
    /* Days from the first of March of year 0, so that a leap day ends a year. */
    const int64_t shifted = days + 719468;
    const int64_t era = shifted / 146097;
    const int64_t day_of_era = shifted % 146097;
    const int64_t year_of_era =
        (day_of_era - day_of_era / 1460 + day_of_era / 36524 - day_of_era / 146096) / 365;
    const int64_t day_of_year =
        day_of_era - (365 * year_of_era + year_of_era / 4 - year_of_era / 100);
    const int64_t month_from_march = (5 * day_of_year + 2) / 153;
    const int64_t day = day_of_year - (153 * month_from_march + 2) / 5 + 1;
    const int64_t month = month_from_march < 10 ? month_from_march + 3 : month_from_march - 9;
    const int64_t year = year_of_era + era * 400 + (month <= 2 ? 1 : 0);
    (void)tb_fmt_buffer(
        text, TB_MENUS_TIME_CAPACITY, "%04lld-%02lld-%02lld %02lld:%02lld UTC", (long long)year,
        (long long)month, (long long)day, (long long)(of_day / TB_MENUS_SECONDS_PER_HOUR),
        (long long)(of_day % TB_MENUS_SECONDS_PER_HOUR / TB_MENUS_SECONDS_PER_MINUTE));
}

/* Add a part to a line, after a separator when the line has text. */
static void tb_menus_add_part(char *text, size_t capacity, const char *separator, const char *part)
{
    const size_t used = tb_str_length(text);

    if (part[0] == '\0' || used + 1 >= capacity)
    {
        return;
    }
    (void)tb_fmt_buffer(text + used, capacity - used, "%s%s", used > 0 ? separator : "", part);
}

/* The menus' own line for a slot: its name, its description, when it was
 * written, and what is wrong with it. */
static void tb_menus_slot_line(const tb_game_menus *menus, const tb_save_info *info, char *text,
                               size_t capacity)
{
    char written[TB_MENUS_TIME_CAPACITY] = {0};
    char mark[TB_GAME_MENUS_TEXT_CAPACITY] = {0};

    text[0] = '\0';
    tb_menus_add_part(text, capacity, "", info->slot);
    if (info->state == TB_SAVE_NOT_FOUND)
    {
        tb_menus_add_part(text, capacity, ": ",
                          tb_menus_text(menus, TB_GAME_MENUS_TEXT_EMPTY_SLOT));
        return;
    }
    tb_menus_add_part(text, capacity, " - ", info->description);
    tb_menus_write_time(info->written_seconds, written);
    tb_menus_add_part(text, capacity, " - ", written);
    if (info->state == TB_SAVE_NEWER)
    {
        (void)tb_fmt_buffer(mark, sizeof(mark), "(%s)",
                            tb_menus_text(menus, TB_GAME_MENUS_TEXT_NEWER));
    }
    else if (info->state != TB_SAVE_OK)
    {
        (void)tb_fmt_buffer(mark, sizeof(mark), "(%s)",
                            tb_menus_text(menus, TB_GAME_MENUS_TEXT_DAMAGED));
    }
    else if (info->from_backup)
    {
        (void)tb_fmt_buffer(mark, sizeof(mark), "(%s)",
                            tb_menus_text(menus, TB_GAME_MENUS_TEXT_FROM_BACKUP));
    }
    tb_menus_add_part(text, capacity, " ", mark);
}

/* ---------------------------------------------------------------------------
 * The lists.
 * ------------------------------------------------------------------------- */

/* The slots a list shows: the store's, the newest first, to load; the
 * save slots in their order, each with its save or without, to save in. */
static size_t tb_menus_read_slots(tb_game_menus *menus, tb_game_menus_screen screen,
                                  tb_save_info *infos)
{
    if (menus->store == NULL)
    {
        return 0;
    }
    if (screen == TB_GAME_MENUS_LOAD)
    {
        const size_t total = tb_save_list(menus->store, infos, TB_GAME_MENUS_MOST_SLOTS);
        return total < TB_GAME_MENUS_MOST_SLOTS ? total : TB_GAME_MENUS_MOST_SLOTS;
    }
    for (size_t index = 0; index < menus->desc.save_slots; index++)
    {
        char name[TB_SAVE_SLOT_CAPACITY] = {0};
        (void)tb_fmt_buffer(name, sizeof(name), "slot-%zu", index + 1);
        infos[index] = TB_LITERAL(tb_save_info) TB_ZERO;
        const tb_save_result state = tb_save_query(menus->store, name, &infos[index]);
        (void)tb_fmt_buffer(infos[index].slot, sizeof(infos[index].slot), "%s", name);
        infos[index].state = state;
    }
    return menus->desc.save_slots;
}

static void tb_menus_on_slot(const tb_gui_event *event, void *user)
{
    const tb_menus_target *const target = (const tb_menus_target *)user;
    tb_game_menus *const menus = target->menus;
    const size_t list = tb_menus_list_of(target->screen);
    const char *const slot = menus->slots[list][target->index].slot;

    (void)event;
    if (menus->pending != TB_MENUS_ACTION_NONE)
    {
        return;
    }
    tb_menus_play_choose(menus);
    if (target->screen == TB_GAME_MENUS_LOAD)
    {
        (void)tb_game_menus_load_slot(menus, slot, false);
        return;
    }
    (void)tb_game_menus_save_slot(menus, slot);
}

void tb_menus_fill_slots(tb_game_menus *menus, tb_game_menus_screen screen)
{
    const size_t list = tb_menus_list_of(screen);
    const tb_widget slots = tb_widget_find(menus->screens[screen], TB_MENUS_SLOTS_PATH);
    const tb_widget empty = tb_widget_find(menus->screens[screen], TB_MENUS_EMPTY_PATH);

    menus->slot_counts[list] = tb_menus_read_slots(menus, screen, menus->slots[list]);
    if (tb_widget_alive(empty))
    {
        tb_widget_set_visible(empty, menus->slot_counts[list] == 0);
    }
    if (!tb_widget_alive(slots))
    {
        return;
    }
    tb_widget child = tb_widget_first_child(slots);
    while (tb_widget_alive(child))
    {
        const tb_widget next = tb_widget_next_sibling(child);
        tb_widget_destroy(child);
        child = next;
    }
    for (size_t index = 0; index < menus->slot_counts[list]; index++)
    {
        char line[TB_GAME_MENUS_TEXT_CAPACITY] = {0};
        const tb_save_info *const info = &menus->slots[list][index];
        if (menus->desc.callbacks.slot_text != NULL)
        {
            menus->desc.callbacks.slot_text(menus->desc.callbacks.user, info, line, sizeof(line));
        }
        else
        {
            tb_menus_slot_line(menus, info, line, sizeof(line));
        }
        menus->slot_targets[list][index] =
            TB_LITERAL(tb_menus_target){.menus = menus, .index = index, .screen = screen};
        const tb_widget button =
            tb_button(slots, TB_TEMPORARY(tb_button_desc, .text = line, .command = tb_menus_on_slot,
                                          .user = &menus->slot_targets[list][index]));
        tb_widget_set_name(button, info->slot);
        (void)tb_grid(button, TB_TEMPORARY(tb_grid_options, .row = (int32_t)index,
                                           .sticky = TB_STICKY_E | TB_STICKY_W,
                                           .pady = {0.0f, TB_MENUS_SLOT_SPACING}));
    }
}

/* ---------------------------------------------------------------------------
 * Loading and saving, and saying why one failed.
 * ------------------------------------------------------------------------- */

static void tb_menus_on_said(tb_message_result result, void *user)
{
    (void)result;
    tb_menus_answered((tb_game_menus *)user);
}

static void tb_menus_on_backup_answer(tb_message_result result, void *user)
{
    tb_game_menus *const menus = (tb_game_menus *)user;

    tb_menus_answered(menus);
    if (result == TB_MESSAGE_RESULT_YES)
    {
        (void)tb_game_menus_load_slot(menus, menus->question_slot, true);
    }
}

/* Whether a slot has a save before its newest that can be read. */
static bool tb_menus_has_backup(tb_game_menus *menus, const char *slot)
{
    tb_save_data data = TB_ZERO;

    if (menus->store == NULL || tb_save_read_backup(menus->store, slot, &data) != TB_SAVE_OK)
    {
        return false;
    }
    tb_save_data_free(&data);
    return true;
}

/* Say why a load or a save failed: the result, in the table's words, and
 * the game's reason; and, for a load, offer the save before it. */
static void tb_menus_say_failure(tb_game_menus *menus, tb_game_menus_string title,
                                 tb_save_result result, const char *reason, bool offer_backup)
{
    const tb_game_menus_string why = TB_GAME_MENUS_TEXT_OF_SAVE_RESULT(result);
    char text[TB_MENUS_DIALOG_CAPACITY] = {0};

    tb_menus_add_part(text, sizeof(text), "", tb_menus_text(menus, why));
    tb_menus_add_part(text, sizeof(text), ": ", reason);
    if (!offer_backup)
    {
        (void)tb_gui_message_box(menus->gui, tb_menus_text(menus, title), text, TB_MESSAGE_OK,
                                 tb_menus_on_said, menus);
        return;
    }
    tb_menus_add_part(text, sizeof(text), "\n",
                      tb_menus_text(menus, TB_GAME_MENUS_TEXT_BACKUP_QUESTION));
    (void)tb_gui_message_box(menus->gui, tb_menus_text(menus, title), text, TB_MESSAGE_YES_NO,
                             tb_menus_on_backup_answer, menus);
}

void tb_menus_perform_load(tb_game_menus *menus)
{
    char reason[TB_GAME_MENUS_TEXT_CAPACITY] = {0};
    char slot[TB_SAVE_SLOT_CAPACITY] = {0};
    const bool backup = menus->pending_backup;

    (void)tb_fmt_buffer(slot, sizeof(slot), "%s", menus->pending_slot);
    const tb_save_result result = menus->desc.callbacks.load(menus->desc.callbacks.user, slot,
                                                             backup, reason, sizeof(reason));
    reason[sizeof(reason) - 1] = '\0';
    if (result == TB_SAVE_OK)
    {
        tb_menus_trace(menus, "loaded %s%s", slot, backup ? " from its backup" : "");
        tb_menus_show_now(menus, TB_GAME_MENUS_NONE);
        return;
    }
    tb_menus_trace(menus, "not loaded: %s: %s", slot, tb_save_result_name(result));
    (void)tb_fmt_buffer(menus->question_slot, sizeof(menus->question_slot), "%s", slot);
    tb_menus_say_failure(menus, TB_GAME_MENUS_TEXT_LOAD_FAILED, result, reason,
                         !backup && result != TB_SAVE_NOT_FOUND &&
                             tb_menus_has_backup(menus, slot));
}

tb_game_menus_result tb_game_menus_load_slot(tb_game_menus *menus, const char *slot, bool backup)
{
    if (!tb_save_slot_valid(slot))
    {
        return TB_GAME_MENUS_INVALID;
    }
    if (menus->desc.callbacks.load == NULL)
    {
        return TB_GAME_MENUS_UNAVAILABLE;
    }
    return tb_menus_request(menus, TB_MENUS_ACTION_LOAD, TB_GAME_MENUS_NONE, slot, backup);
}

/* Have the game save in a slot, and go back to where the save screen was
 * shown from; or say why it could not. */
static void tb_menus_save_now(tb_game_menus *menus, const char *slot)
{
    char reason[TB_GAME_MENUS_TEXT_CAPACITY] = {0};
    const tb_save_result result =
        menus->desc.callbacks.save(menus->desc.callbacks.user, slot, reason, sizeof(reason));

    reason[sizeof(reason) - 1] = '\0';
    if (result != TB_SAVE_OK)
    {
        tb_menus_trace(menus, "not saved: %s: %s", slot, tb_save_result_name(result));
        tb_menus_say_failure(menus, TB_GAME_MENUS_TEXT_SAVE_FAILED, result, reason, false);
        return;
    }
    tb_menus_trace(menus, "saved %s", slot);
    /* The save screen gives way to the one it was shown from, which looks
     * at the saves as it is shown; its list is not filled again under the
     * button that was just chosen. */
    if (menus->screen == TB_GAME_MENUS_SAVE)
    {
        (void)tb_menus_request(menus, TB_MENUS_ACTION_RETURN, TB_GAME_MENUS_NONE, NULL, false);
        return;
    }
    tb_game_menus_refresh(menus);
}

static void tb_menus_on_overwrite_answer(tb_message_result result, void *user)
{
    tb_game_menus *const menus = (tb_game_menus *)user;

    tb_menus_answered(menus);
    if (result == TB_MESSAGE_RESULT_YES)
    {
        tb_menus_save_now(menus, menus->question_slot);
    }
}

tb_game_menus_result tb_game_menus_save_slot(tb_game_menus *menus, const char *slot)
{
    tb_save_info held = TB_ZERO;

    if (!tb_save_slot_valid(slot))
    {
        return TB_GAME_MENUS_INVALID;
    }
    if (menus->desc.callbacks.save == NULL || menus->store == NULL)
    {
        return TB_GAME_MENUS_UNAVAILABLE;
    }
    if (menus->pending != TB_MENUS_ACTION_NONE)
    {
        return TB_GAME_MENUS_BUSY;
    }
    (void)tb_fmt_buffer(menus->question_slot, sizeof(menus->question_slot), "%s", slot);
    const bool holds_save = tb_save_query(menus->store, slot, &held) != TB_SAVE_NOT_FOUND;
    if (!holds_save || menus->desc.unasked[TB_GAME_MENUS_ASK_OVERWRITE])
    {
        tb_menus_save_now(menus, menus->question_slot);
        return TB_GAME_MENUS_OK;
    }
    (void)tb_gui_message_box(menus->gui,
                             tb_menus_text(menus, TB_GAME_MENUS_TEXT_OVERWRITE_QUESTION),
                             tb_menus_text(menus, TB_GAME_MENUS_TEXT_OVERWRITE_WARNING),
                             TB_MESSAGE_YES_NO, tb_menus_on_overwrite_answer, menus);
    return TB_GAME_MENUS_OK;
}
