/* The host's input: Escape, and the gamepads' buttons and left stick, as
 * navigation and the menu. */
#include "demo_input.h"

#include "badger/fmt.h"
#include "badger/input.h"
#include "badger/str.h"

/* A direction held repeats after this long, then this often, in seconds,
 * as a key does. */
#define DEMO_REPEAT_DELAY 0.4
#define DEMO_REPEAT_INTERVAL 0.08

/* A gamepad's buttons, and what each asks of the host. */
static const struct
{
    tb_gamepad_button button;
    demo_action action;
    tb_gui_nav nav;
} demo_pad_buttons[] = {
    {TB_GAMEPAD_BUTTON_DPAD_UP, DEMO_ACTION_NAVIGATE, TB_GUI_NAV_UP},
    {TB_GAMEPAD_BUTTON_DPAD_DOWN, DEMO_ACTION_NAVIGATE, TB_GUI_NAV_DOWN},
    {TB_GAMEPAD_BUTTON_DPAD_LEFT, DEMO_ACTION_NAVIGATE, TB_GUI_NAV_LEFT},
    {TB_GAMEPAD_BUTTON_DPAD_RIGHT, DEMO_ACTION_NAVIGATE, TB_GUI_NAV_RIGHT},
    {TB_GAMEPAD_BUTTON_SOUTH, DEMO_ACTION_NAVIGATE, TB_GUI_NAV_ACCEPT},
    {TB_GAMEPAD_BUTTON_EAST, DEMO_ACTION_NAVIGATE, TB_GUI_NAV_BACK},
    {TB_GAMEPAD_BUTTON_LEFT_SHOULDER, DEMO_ACTION_NAVIGATE, TB_GUI_NAV_TAB_PREVIOUS},
    {TB_GAMEPAD_BUTTON_RIGHT_SHOULDER, DEMO_ACTION_NAVIGATE, TB_GUI_NAV_TAB_NEXT},
    {TB_GAMEPAD_BUTTON_START, DEMO_ACTION_MENU, TB_GUI_NAV_NONE},
};

/* The left stick's directions. */
static const struct
{
    tb_gamepad_virtual_button button;
    tb_gui_nav nav;
} demo_pad_stick[] = {
    {TB_GAMEPAD_VIRTUAL_LEFT_STICK_UP, TB_GUI_NAV_UP},
    {TB_GAMEPAD_VIRTUAL_LEFT_STICK_DOWN, TB_GUI_NAV_DOWN},
    {TB_GAMEPAD_VIRTUAL_LEFT_STICK_LEFT, TB_GUI_NAV_LEFT},
    {TB_GAMEPAD_VIRTUAL_LEFT_STICK_RIGHT, TB_GUI_NAV_RIGHT},
};

void demo_input_init(demo_input *input, tb_gamepad_system *gamepads)
{
    *input = (demo_input){0};
    input->gamepads = gamepads;
}

bool demo_input_is_menu_event(const tb_window_event *event)
{
    return event->type == TB_WINDOW_EVENT_KEY_DOWN && event->key == TB_KEY_ESCAPE && !event->repeat;
}

static bool demo_input_is_direction(tb_gui_nav nav)
{
    return nav == TB_GUI_NAV_UP || nav == TB_GUI_NAV_DOWN || nav == TB_GUI_NAV_LEFT ||
           nav == TB_GUI_NAV_RIGHT;
}

static size_t demo_input_add(demo_input_action actions[DEMO_INPUT_MOST_ACTIONS], size_t count,
                             demo_action action, tb_gui_nav nav)
{
    if (count >= DEMO_INPUT_MOST_ACTIONS)
    {
        return count;
    }
    actions[count] = (demo_input_action){action, nav};
    return count + 1;
}

/* One pad's presses since the last poll, and the direction it holds. */
static size_t demo_input_read_pad(demo_input *input, size_t slot, size_t count,
                                  demo_input_action actions[DEMO_INPUT_MOST_ACTIONS],
                                  tb_gui_nav *holding)
{
    tb_gamepad_state state = {0};

    tb_gamepad_get_state(input->gamepads, slot, &state);
    const uint32_t pressed = state.buttons & ~input->buttons[slot];
    const uint32_t virtuals = tb_gamepad_virtual_buttons(&state, input->virtuals[slot], NULL);
    const uint32_t pushed = virtuals & ~input->virtuals[slot];
    for (size_t index = 0; index < sizeof(demo_pad_buttons) / sizeof(demo_pad_buttons[0]); index++)
    {
        const uint32_t bit = 1u << (uint32_t)demo_pad_buttons[index].button;
        if ((state.buttons & bit) != 0 && demo_input_is_direction(demo_pad_buttons[index].nav))
        {
            *holding = demo_pad_buttons[index].nav;
        }
        if ((pressed & bit) != 0)
        {
            count = demo_input_add(actions, count, demo_pad_buttons[index].action,
                                   demo_pad_buttons[index].nav);
        }
    }
    for (size_t index = 0; index < sizeof(demo_pad_stick) / sizeof(demo_pad_stick[0]); index++)
    {
        const uint32_t bit = 1u << (uint32_t)demo_pad_stick[index].button;
        if ((virtuals & bit) != 0)
        {
            *holding = demo_pad_stick[index].nav;
        }
        if ((pushed & bit) != 0)
        {
            count = demo_input_add(actions, count, DEMO_ACTION_NAVIGATE, demo_pad_stick[index].nav);
        }
    }
    if (pressed != 0 || pushed != 0)
    {
        tb_gamepad_info info = {0};
        tb_gamepad_get_info(input->gamepads, slot, &info);
        input->gamepad = true;
        input->family = info.family;
    }
    input->buttons[slot] = state.buttons;
    input->virtuals[slot] = virtuals;
    return count;
}

size_t demo_input_poll(demo_input *input, double seconds,
                       demo_input_action actions[DEMO_INPUT_MOST_ACTIONS])
{
    size_t count = 0;
    tb_gui_nav holding = TB_GUI_NAV_NONE;

    if (input->gamepads == NULL)
    {
        return 0;
    }
    for (size_t slot = 0; slot < TB_GAMEPAD_SLOT_COUNT; slot++)
    {
        count = demo_input_read_pad(input, slot, count, actions, &holding);
    }
    if (holding != input->held)
    {
        input->held = holding;
        input->held_seconds = DEMO_REPEAT_DELAY;
        return count;
    }
    if (holding == TB_GUI_NAV_NONE)
    {
        return count;
    }
    input->held_seconds -= seconds;
    if (input->held_seconds <= 0.0)
    {
        input->held_seconds += DEMO_REPEAT_INTERVAL;
        count = demo_input_add(actions, count, DEMO_ACTION_NAVIGATE, holding);
    }
    return count;
}

void demo_input_note_event(demo_input *input, const tb_window_event *event)
{
    if (event->type == TB_WINDOW_EVENT_KEY_DOWN || event->type == TB_WINDOW_EVENT_MOUSE_BUTTON_DOWN)
    {
        input->gamepad = false;
    }
}

/* A key's label, as the device's family prints it. */
static const char *demo_input_label(const demo_input *input, tb_input_key key)
{
    tb_input_prompt prompt = {0};

    tb_input_key_prompt(key, input->family, &prompt);
    return prompt.label;
}

void demo_input_hints(const demo_input *input, char hints[DEMO_INPUT_HINTS_CAPACITY])
{
    if (!input->gamepad)
    {
        (void)tb_fmt_buffer(hints, DEMO_INPUT_HINTS_CAPACITY,
                            "Enter  Play      Arrows  Move      Ctrl+Tab  View      Escape  Exit");
        return;
    }
    (void)tb_fmt_buffer(hints, DEMO_INPUT_HINTS_CAPACITY,
                        "%s  Play      D-pad  Move      %s / %s  View      %s  Exit",
                        demo_input_label(input, TB_INPUT_KEY_GAMEPAD_FACE_SOUTH),
                        demo_input_label(input, TB_INPUT_KEY_GAMEPAD_LEFT_SHOULDER),
                        demo_input_label(input, TB_INPUT_KEY_GAMEPAD_RIGHT_SHOULDER),
                        demo_input_label(input, TB_INPUT_KEY_GAMEPAD_FACE_EAST));
}

bool demo_input_named(const char *word, demo_input_action *action)
{
    static const char *const names[TB_GUI_NAV_COUNT] = {[TB_GUI_NAV_NONE] = "wait",
                                                        [TB_GUI_NAV_UP] = "up",
                                                        [TB_GUI_NAV_DOWN] = "down",
                                                        [TB_GUI_NAV_LEFT] = "left",
                                                        [TB_GUI_NAV_RIGHT] = "right",
                                                        [TB_GUI_NAV_ACCEPT] = "accept",
                                                        [TB_GUI_NAV_BACK] = "back",
                                                        [TB_GUI_NAV_NEXT] = "next",
                                                        [TB_GUI_NAV_PREVIOUS] = "previous",
                                                        [TB_GUI_NAV_TAB_NEXT] = "tab_next",
                                                        [TB_GUI_NAV_TAB_PREVIOUS] = "tab_previous"};

    if (tb_str_equal(word, "menu"))
    {
        *action = (demo_input_action){DEMO_ACTION_MENU, TB_GUI_NAV_NONE};
        return true;
    }
    for (size_t index = 0; index < TB_GUI_NAV_COUNT; index++)
    {
        if (tb_str_equal(word, names[index]))
        {
            const demo_action kind =
                index == TB_GUI_NAV_NONE ? DEMO_ACTION_NONE : DEMO_ACTION_NAVIGATE;
            *action = (demo_input_action){kind, (tb_gui_nav)index};
            return true;
        }
    }
    return false;
}
