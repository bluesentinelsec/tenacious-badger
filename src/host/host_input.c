/* The host's input: the game loop's `ui` actions for the shell's GUI, a
 * gamepad's `ui_menu`, Escape, and the hints of the controls. */
#include "host_input.h"

#include "badger/fmt.h"
#include "badger/str.h"

/* The `ui` actions the hints name. */
#define TB_HOST_INPUT_ACCEPT "ui_accept"
#define TB_HOST_INPUT_BACK "ui_back"
#define TB_HOST_INPUT_MENU "ui_menu"
#define TB_HOST_INPUT_TAB_NEXT "ui_tab_next"
#define TB_HOST_INPUT_TAB_PREVIOUS "ui_tab_previous"

/* The keyboard's hints, which window events drive. */
#define TB_HOST_INPUT_KEYBOARD_HINTS                                                               \
    "Enter  Play      Arrows  Move      Ctrl+Tab  View      Escape  Exit"

/* A gamepad's Start, or another pad's button for `ui_menu`: the keyboard's
 * Escape comes as a window event, and is not taken twice. */
static void tb_host_input_on_menu(void *user, const tb_input_action_event *event)
{
    tb_host_input *const input = (tb_host_input *)user;
    const uint32_t pads = TB_INPUT_CLASS_GAMEPAD_BUTTONS | TB_INPUT_CLASS_GAMEPAD_AXES;

    if ((event->status.classes & pads) != 0)
    {
        input->menu_pressed = true;
    }
}

void tb_host_input_attach(tb_host_input *input, tb_game_loop *loop, tb_gui *gui)
{
    tb_input *const engine_input = tb_game_loop_input(loop);

    *input = (tb_host_input){0};
    if (engine_input == NULL || tb_input_player_count(engine_input) == 0)
    {
        return;
    }
    input->loop = loop;
    input->gui = gui;
    input->player = tb_input_player_at(engine_input, 0);
    input->ui = tb_input_find_context(engine_input, TB_INPUT_UI_CONTEXT);
    input->menu =
        tb_input_bind(input->player, tb_input_find_action(engine_input, TB_HOST_INPUT_MENU),
                      TB_INPUT_EVENT_TRIGGERED, tb_host_input_on_menu, input);
    tb_gui_use_input(gui, TB_TEMPORARY(tb_gui_input_desc, .player = input->player));
}

void tb_host_input_detach(tb_host_input *input)
{
    if (input->loop == NULL)
    {
        return;
    }
    tb_gui_use_input(input->gui, NULL);
    tb_input_unbind(input->player, input->menu);
    *input = (tb_host_input){0};
}

bool tb_host_input_take_menu(tb_host_input *input)
{
    const bool pressed = input->menu_pressed;

    input->menu_pressed = false;
    return pressed;
}

bool tb_host_input_is_menu_event(const tb_window_event *event)
{
    return event->type == TB_WINDOW_EVENT_KEY_DOWN && event->key == TB_KEY_ESCAPE && !event->repeat;
}

/* An action's label, as the loop names it for the device last used. */
static void tb_host_input_label(const tb_host_input *input, const char *name,
                                tb_input_window_prompt *prompt)
{
    tb_input *const engine_input = tb_game_loop_input(input->loop);

    (void)tb_game_loop_action_prompt(input->loop, 0, input->ui,
                                     tb_input_find_action(engine_input, name), prompt);
}

void tb_host_input_hints(const tb_host_input *input, char hints[TB_HOST_INPUT_HINTS_CAPACITY])
{
    tb_input_window_prompt accept = {0};
    tb_input_window_prompt back = {0};
    tb_input_window_prompt next = {0};
    tb_input_window_prompt previous = {0};

    if (input->loop == NULL ||
        tb_input_player_last_device(input->player) < TB_INPUT_DEVICE_FIRST_OTHER)
    {
        (void)tb_fmt_buffer(hints, TB_HOST_INPUT_HINTS_CAPACITY, "%s",
                            TB_HOST_INPUT_KEYBOARD_HINTS);
        return;
    }
    tb_host_input_label(input, TB_HOST_INPUT_ACCEPT, &accept);
    tb_host_input_label(input, TB_HOST_INPUT_BACK, &back);
    tb_host_input_label(input, TB_HOST_INPUT_TAB_NEXT, &next);
    tb_host_input_label(input, TB_HOST_INPUT_TAB_PREVIOUS, &previous);
    (void)tb_fmt_buffer(hints, TB_HOST_INPUT_HINTS_CAPACITY,
                        "%s  Play      D-pad  Move      %s / %s  View      %s  Exit", accept.label,
                        previous.label, next.label, back.label);
}

bool tb_host_input_named(const char *word, tb_host_input_action *action)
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
                                                        [TB_GUI_NAV_TAB_PREVIOUS] = "tab_previous",
                                                        [TB_GUI_NAV_PAGE_UP] = "page_up",
                                                        [TB_GUI_NAV_PAGE_DOWN] = "page_down"};

    if (tb_str_equal(word, "menu"))
    {
        *action = (tb_host_input_action){TB_HOST_ACTION_MENU, TB_GUI_NAV_NONE};
        return true;
    }
    if (tb_str_equal(word, "unplug"))
    {
        *action = (tb_host_input_action){TB_HOST_ACTION_UNPLUG, TB_GUI_NAV_NONE};
        return true;
    }
    if (tb_str_equal(word, "unfocus"))
    {
        *action = (tb_host_input_action){TB_HOST_ACTION_UNFOCUS, TB_GUI_NAV_NONE};
        return true;
    }
    for (size_t index = 0; index < TB_GUI_NAV_COUNT; index++)
    {
        if (names[index] != NULL && tb_str_equal(word, names[index]))
        {
            const tb_host_action kind =
                index == TB_GUI_NAV_NONE ? TB_HOST_ACTION_NONE : TB_HOST_ACTION_NAVIGATE;
            *action = (tb_host_input_action){kind, (tb_gui_nav)index};
            return true;
        }
    }
    return false;
}
