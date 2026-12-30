/* Navigation by a player's ui actions (docs/gui.md#navigation-by-actions):
 * callbacks bound to the actions feed the GUI's navigation as a gamepad
 * presses them, a held direction repeating, and the key map's keys of
 * navigation follow the keyboard keys the player has bound to them. */
#include "gui_internal.h"

#include "badger/assert.h"
#include "badger/input.h"
#include "badger/memory.h"

#include <math.h>

/* The actions the GUI follows, and what each is to it. */
typedef struct tb_gui_action_kind
{
    const char *name;
    tb_gui_nav nav; /* TB_GUI_NAV_NONE for the scroll. */
    bool repeats;
} tb_gui_action_kind;

static const tb_gui_action_kind tb_gui_action_kinds[] = {
    {"ui_up", TB_GUI_NAV_UP, true},
    {"ui_down", TB_GUI_NAV_DOWN, true},
    {"ui_left", TB_GUI_NAV_LEFT, true},
    {"ui_right", TB_GUI_NAV_RIGHT, true},
    {"ui_accept", TB_GUI_NAV_ACCEPT, false},
    {"ui_back", TB_GUI_NAV_BACK, false},
    {"ui_tab_next", TB_GUI_NAV_TAB_NEXT, false},
    {"ui_tab_previous", TB_GUI_NAV_TAB_PREVIOUS, false},
    {"ui_page_up", TB_GUI_NAV_PAGE_UP, true},
    {"ui_page_down", TB_GUI_NAV_PAGE_DOWN, true},
    {"ui_scroll", TB_GUI_NAV_NONE, false},
};

#define TB_GUI_ACTION_KINDS (sizeof(tb_gui_action_kinds) / sizeof(tb_gui_action_kinds[0]))

/* The keys of the key map, without modifiers, that the player's bindings
 * take the place of, and what they were mapped to. */
typedef struct tb_gui_followed_key
{
    tb_key key;
    tb_gui_nav nav;
} tb_gui_followed_key;

static const tb_gui_followed_key tb_gui_followed_keys[] = {
    {TB_KEY_UP, TB_GUI_NAV_UP},        {TB_KEY_DOWN, TB_GUI_NAV_DOWN},
    {TB_KEY_LEFT, TB_GUI_NAV_LEFT},    {TB_KEY_RIGHT, TB_GUI_NAV_RIGHT},
    {TB_KEY_ENTER, TB_GUI_NAV_ACCEPT}, {TB_KEY_SPACE, TB_GUI_NAV_ACCEPT},
    {TB_KEY_ESCAPE, TB_GUI_NAV_BACK},
};

#define TB_GUI_FOLLOWED_KEYS (sizeof(tb_gui_followed_keys) / sizeof(tb_gui_followed_keys[0]))

/* The most keyboard keys the player's bindings map at once. */
#define TB_GUI_MOST_SYNCED_KEYS 64u

typedef struct tb_gui_input_bridge tb_gui_input_bridge;

/* One action followed: its binding, and how far a press of it has gone. */
typedef struct tb_gui_action_link
{
    tb_gui_input_bridge *bridge;
    tb_input_action action;
    tb_gui_nav nav;
    bool repeats;
    tb_input_binding binding;
    uint32_t fed;        /* Navigations fed in this press, or 0 between presses. */
    double last_seconds; /* The scroll: how long it had been triggered at its last tick. */
} tb_gui_action_link;

struct tb_gui_input_bridge
{
    tb_gui *gui;
    tb_input *input;
    tb_input_player *player;
    tb_input_context context; /* Its ui context, or none. */
    uint32_t classes;
    double repeat_delay;
    double repeat_interval;
    tb_gui_action_link links[TB_GUI_ACTION_KINDS];
    size_t link_count;
    tb_key synced[TB_GUI_MOST_SYNCED_KEYS]; /* Keys the bindings mapped, without modifiers. */
    size_t synced_count;
    double scroll; /* Notches to scroll, not yet given. */
};

/* The navigations a press held this long is owed: the first at once, then
 * one after the delay and one every interval after. */
static uint32_t tb_gui_navigations_due(const tb_gui_input_bridge *bridge, bool repeats, double held)
{
    if (!repeats || held < bridge->repeat_delay)
    {
        return 1;
    }
    const double repeats_due = floor((held - bridge->repeat_delay) / bridge->repeat_interval);
    if (repeats_due >= (double)(UINT32_MAX - 2u))
    {
        return UINT32_MAX;
    }
    return 2u + (uint32_t)repeats_due;
}

static void tb_gui_on_action(void *user, const tb_input_action_event *event)
{
    tb_gui_action_link *const link = (tb_gui_action_link *)user;
    tb_gui_input_bridge *const bridge = link->bridge;
    const tb_input_action_status *const status = &event->status;

    if (event->event != TB_INPUT_EVENT_TRIGGERED)
    {
        link->fed = 0;
        link->last_seconds = 0.0;
        return;
    }
    if ((status->classes & bridge->classes) == 0)
    {
        return;
    }
    if (link->nav == TB_GUI_NAV_NONE)
    {
        const double ticked = status->triggered_seconds - link->last_seconds;
        link->last_seconds = status->triggered_seconds;
        bridge->scroll += (double)status->value.x * TB_GUI_SCROLL_NOTCHES_PER_SECOND * ticked;
        return;
    }
    const uint32_t due = tb_gui_navigations_due(bridge, link->repeats, status->triggered_seconds);
    if (link->fed < due)
    {
        tb_gui_feed_navigation(bridge->gui, link->nav);
        link->fed = due;
    }
}

/* The window's key of an input key, or TB_KEY_UNKNOWN for one that is not
 * the keyboard's. */
static tb_key tb_gui_window_key(tb_input_key key)
{
    for (size_t index = 0; index < (size_t)TB_KEY_COUNT; index++)
    {
        if (index != (size_t)TB_KEY_UNKNOWN && tb_input_key_from_window((tb_key)index) == key)
        {
            return (tb_key)index;
        }
    }
    return TB_KEY_UNKNOWN;
}

static tb_gui_nav tb_gui_nav_of(const tb_gui_input_bridge *bridge, tb_input_action action)
{
    for (size_t index = 0; index < bridge->link_count; index++)
    {
        if (bridge->links[index].action.id == action.id)
        {
            return bridge->links[index].nav;
        }
    }
    return TB_GUI_NAV_NONE;
}

static void tb_gui_unmap_synced(tb_gui_input_bridge *bridge)
{
    for (size_t index = 0; index < bridge->synced_count; index++)
    {
        (void)tb_gui_map_key(bridge->gui, bridge->synced[index], 0, TB_GUI_NAV_NONE);
    }
    bridge->synced_count = 0;
}

/* Map the keyboard keys the player has bound to the actions followed, in
 * place of those mapped at the last update. */
static void tb_gui_sync_keys(tb_gui_input_bridge *bridge)
{
    tb_gui_unmap_synced(bridge);
    if (bridge->context.id == 0)
    {
        return;
    }
    const size_t count = tb_input_context_mapping_count(bridge->input, bridge->context);
    for (size_t mapping = 0; mapping < count; mapping++)
    {
        tb_input_mapping_info info = TB_ZERO;
        tb_input_context_mapping_at(bridge->input, bridge->context, mapping, &info);
        const tb_gui_nav nav = tb_gui_nav_of(bridge, info.action);
        const tb_input_key bound = tb_input_binding_key(bridge->player, bridge->context, mapping);
        const tb_key key = tb_gui_window_key(bound);
        if (nav == TB_GUI_NAV_NONE || key == TB_KEY_UNKNOWN ||
            bridge->synced_count == TB_GUI_MOST_SYNCED_KEYS)
        {
            continue;
        }
        (void)tb_gui_map_key(bridge->gui, key, 0, nav);
        bridge->synced[bridge->synced_count] = key;
        bridge->synced_count++;
    }
}

static void tb_gui_stop_input(tb_gui *gui)
{
    tb_gui_input_bridge *const bridge = gui->input_bridge;

    if (bridge == NULL)
    {
        return;
    }
    for (size_t index = 0; index < bridge->link_count; index++)
    {
        tb_input_unbind(bridge->player, bridge->links[index].binding);
    }
    tb_gui_unmap_synced(bridge);
    for (size_t index = 0; index < TB_GUI_FOLLOWED_KEYS; index++)
    {
        (void)tb_gui_map_key(gui, tb_gui_followed_keys[index].key, 0,
                             tb_gui_followed_keys[index].nav);
    }
    tb_blocks_free(&gui->blocks, bridge);
    gui->input_bridge = NULL;
}

void tb_gui_use_input(tb_gui *gui, const tb_gui_input_desc *desc)
{
    TB_ASSERT(gui != NULL);
    tb_gui_stop_input(gui);
    if (desc == NULL)
    {
        return;
    }
    TB_ASSERT_MSG(desc->player != NULL, "the player whose actions the GUI follows");
    TB_ASSERT_MSG(desc->repeat_delay >= 0.0 && desc->repeat_interval >= 0.0,
                  "repeats of no negative time");
    tb_gui_input_bridge *const bridge = TB_BLOCKS_NEW(&gui->blocks, tb_gui_input_bridge);
    bridge->gui = gui;
    bridge->player = desc->player;
    bridge->input = tb_input_player_input(desc->player);
    bridge->context = tb_input_find_context(bridge->input, TB_INPUT_UI_CONTEXT);
    bridge->classes =
        desc->classes != 0 ? desc->classes : (TB_INPUT_CLASS_GAMEPAD | TB_INPUT_CLASS_TOUCH);
    bridge->repeat_delay = desc->repeat_delay > 0.0 ? desc->repeat_delay : TB_GUI_REPEAT_DELAY;
    bridge->repeat_interval =
        desc->repeat_interval > 0.0 ? desc->repeat_interval : TB_GUI_REPEAT_INTERVAL;
    for (size_t index = 0; index < TB_GUI_ACTION_KINDS; index++)
    {
        const tb_gui_action_kind *const kind = &tb_gui_action_kinds[index];
        const tb_input_action action = tb_input_find_action(bridge->input, kind->name);
        if (action.id == 0)
        {
            continue;
        }
        tb_gui_action_link *const link = &bridge->links[bridge->link_count];
        *link = TB_LITERAL(tb_gui_action_link){
            .bridge = bridge, .action = action, .nav = kind->nav, .repeats = kind->repeats};
        link->binding = tb_input_bind(bridge->player, action,
                                      TB_INPUT_EVENT_TRIGGERED | TB_INPUT_EVENT_COMPLETED |
                                          TB_INPUT_EVENT_CANCELED,
                                      tb_gui_on_action, link);
        bridge->link_count++;
    }
    gui->input_bridge = bridge;
    for (size_t index = 0; index < TB_GUI_FOLLOWED_KEYS; index++)
    {
        (void)tb_gui_map_key(gui, tb_gui_followed_keys[index].key, 0, TB_GUI_NAV_NONE);
    }
    tb_gui_sync_keys(bridge);
}

void tb_gui_input_free(tb_gui *gui)
{
    tb_gui_stop_input(gui);
}

/* Give the scroll owed to the widget with the focus and its ancestors, as
 * the wheel goes to the one under the mouse. */
static void tb_gui_give_scroll(tb_gui *gui, tb_gui_input_bridge *bridge)
{
    const double notches = bridge->scroll;

    bridge->scroll = 0.0;
    for (tb_widget widget = gui->focus; tb_widget_alive(widget); widget = tb_widget_parent(widget))
    {
        tb_gui_event wheel = tb_gui_event_for(widget, TB_GUI_EVENT_WHEEL);
        wheel.wheel = TB_LITERAL(tb_vec2){0.0f, (float)notches};
        if (tb_gui_send(widget, &wheel))
        {
            return;
        }
    }
}

void tb_gui_input_update(tb_gui *gui)
{
    tb_gui_input_bridge *const bridge = gui->input_bridge;

    if (bridge == NULL)
    {
        return;
    }
    tb_gui_sync_keys(bridge);
    if (bridge->scroll != 0.0)
    {
        tb_gui_give_scroll(gui, bridge);
    }
}

bool tb_gui_input_muted(const tb_gui *gui)
{
    const tb_gui_input_bridge *const bridge = gui->input_bridge;

    return bridge != NULL && tb_input_listen_result(bridge->input, NULL) == TB_INPUT_LISTEN_WAITING;
}
