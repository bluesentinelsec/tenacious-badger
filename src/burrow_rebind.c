/* The Controls tab's bindings: rows of buttons that listen for a key and
 * bind it, swapping with the control that had it, and save the rebinds. */
#include "burrow_rebind.h"

#include "badger/fmt.h"

/* The most mappings a key collides with that a swap looks at. */
#define BURROW_REBIND_MOST_CONFLICTS 8u

/* A control the tab lists: its label, its action, and the default keys of
 * its keyboard and gamepad mappings, by which the rows find them; none for
 * a control without one, which a stick drives. */
static const struct
{
    const char *label;
    const char *action;
    tb_input_key keys[BURROW_REBIND_COLUMNS];
} burrow_rebind_rows[BURROW_REBIND_ROWS] = {
    {"Move forward", "move", {TB_INPUT_KEY_W, TB_INPUT_KEY_NONE}},
    {"Move back", "move", {TB_INPUT_KEY_S, TB_INPUT_KEY_NONE}},
    {"Move left", "move", {TB_INPUT_KEY_A, TB_INPUT_KEY_NONE}},
    {"Move right", "move", {TB_INPUT_KEY_D, TB_INPUT_KEY_NONE}},
    {"Fly up", "jump", {TB_INPUT_KEY_SPACE, TB_INPUT_KEY_GAMEPAD_FACE_SOUTH}},
    {"Fly down", "crouch", {TB_INPUT_KEY_LEFT_CONTROL, TB_INPUT_KEY_GAMEPAD_FACE_EAST}},
    {"Sprint", "sprint", {TB_INPUT_KEY_LEFT_SHIFT, TB_INPUT_KEY_GAMEPAD_LEFT_STICK_CLICK}},
    {"Interact", "interact", {TB_INPUT_KEY_E, TB_INPUT_KEY_GAMEPAD_FACE_WEST}},
    {"Pause", "pause", {TB_INPUT_KEY_ESCAPE, TB_INPUT_KEY_GAMEPAD_START}},
};

/* The classes of keys each column listens for. */
static const uint32_t burrow_rebind_classes[BURROW_REBIND_COLUMNS] = {
    TB_INPUT_CLASS_KEYBOARD | TB_INPUT_CLASS_MOUSE_BUTTONS, TB_INPUT_CLASS_GAMEPAD};

static const char *const burrow_rebind_waiting[BURROW_REBIND_COLUMNS] = {"Press a key",
                                                                         "Press a button"};

/* The mapping of the gameplay context of an action from a default key, or
 * TB_INPUT_NO_MAPPING. */
static size_t burrow_rebind_find(const burrow_controls *controls, const char *action,
                                 tb_input_key key)
{
    const tb_input_action wanted = tb_input_find_action(controls->input, action);
    const size_t count = tb_input_context_mapping_count(controls->input, controls->gameplay);

    if (key == TB_INPUT_KEY_NONE)
    {
        return TB_INPUT_NO_MAPPING;
    }
    for (size_t mapping = 0; mapping < count; mapping++)
    {
        tb_input_mapping_info info = {0};
        tb_input_context_mapping_at(controls->input, controls->gameplay, mapping, &info);
        if (info.action.id == wanted.id && info.key == key)
        {
            return mapping;
        }
    }
    return TB_INPUT_NO_MAPPING;
}

/* Show what each button's mapping is bound to, as its device labels it. */
static void burrow_rebind_show(burrow_rebind *rebind)
{
    const burrow_controls *const controls = rebind->controls;

    for (size_t row = 0; row < BURROW_REBIND_ROWS; row++)
    {
        for (size_t column = 0; column < BURROW_REBIND_COLUMNS; column++)
        {
            char *const text = rebind->texts[row][column];
            const size_t mapping = rebind->mappings[row][column];
            if (mapping == TB_INPUT_NO_MAPPING)
            {
                (void)tb_fmt_buffer(text, BURROW_REBIND_TEXT_CAPACITY, "%s",
                                    column == 0 ? "" : "Left stick");
            }
            else if (rebind->listening && rebind->row == row && rebind->column == column)
            {
                (void)tb_fmt_buffer(text, BURROW_REBIND_TEXT_CAPACITY, "%s",
                                    burrow_rebind_waiting[column]);
            }
            else
            {
                tb_input_window_prompt prompt = {0};
                const tb_input_key key =
                    tb_input_binding_key(controls->player, controls->gameplay, mapping);
                tb_input_key_prompt_for_window(rebind->system, key, TB_GAMEPAD_FAMILY_GENERIC,
                                               &prompt);
                (void)tb_fmt_buffer(text, BURROW_REBIND_TEXT_CAPACITY, "%s",
                                    key == TB_INPUT_KEY_NONE ? "Unbound" : prompt.label);
            }
            if (tb_widget_alive(rebind->keys[row][column]))
            {
                (void)tb_widget_set_text(rebind->keys[row][column], text);
            }
        }
    }
}

static void burrow_rebind_save(const burrow_rebind *rebind)
{
    if (rebind->bindings_path != NULL)
    {
        (void)burrow_controls_save_bindings(rebind->controls, rebind->bindings_path);
    }
}

bool burrow_rebind_listen(burrow_rebind *rebind, size_t row, size_t column)
{
    const burrow_controls *const controls = rebind->controls;

    if (controls == NULL || row >= BURROW_REBIND_ROWS || column >= BURROW_REBIND_COLUMNS ||
        rebind->mappings[row][column] == TB_INPUT_NO_MAPPING)
    {
        return false;
    }
    tb_input_listen(controls->input,
                    &(tb_input_listen_desc){.player = controls->player,
                                            .classes = burrow_rebind_classes[column],
                                            .type = TB_INPUT_VALUE_BOOL});
    rebind->listening = true;
    rebind->row = row;
    rebind->column = column;
    burrow_rebind_show(rebind);
    return true;
}

static void burrow_rebind_on_choose(const tb_gui_event *event, void *user)
{
    const burrow_rebind_slot *const slot = user;
    (void)event;
    (void)burrow_rebind_listen(slot->rebind, slot->row, slot->column);
}

static void burrow_rebind_on_reset(const tb_gui_event *event, void *user)
{
    (void)event;
    burrow_rebind_reset(user);
}

void burrow_rebind_build(burrow_rebind *rebind, tb_widget frame)
{
    const burrow_controls *const controls = rebind->controls;

    rebind->listening = false;
    if (controls == NULL || !tb_widget_alive(frame))
    {
        return;
    }
    for (size_t row = 0; row < BURROW_REBIND_ROWS; row++)
    {
        const int32_t grid_row = (int32_t)row;
        const tb_widget label =
            tb_label(frame, &(tb_label_desc){.text = burrow_rebind_rows[row].label});
        tb_widget_set_style(label, "Field.Label");
        (void)tb_grid(label, &(tb_grid_options){.row = grid_row,
                                                .sticky = TB_STICKY_W,
                                                .padx = {0.0f, 32.0f},
                                                .pady = {4.0f, 4.0f}});
        for (size_t column = 0; column < BURROW_REBIND_COLUMNS; column++)
        {
            rebind->mappings[row][column] = burrow_rebind_find(
                controls, burrow_rebind_rows[row].action, burrow_rebind_rows[row].keys[column]);
            rebind->slots[row][column] =
                (burrow_rebind_slot){.rebind = rebind, .row = row, .column = column};
            const tb_widget button =
                tb_button(frame, &(tb_button_desc){.command = burrow_rebind_on_choose,
                                                   .user = &rebind->slots[row][column]});
            (void)tb_grid(button, &(tb_grid_options){.row = grid_row,
                                                     .column = (int32_t)column + 1,
                                                     .sticky = TB_STICKY_E | TB_STICKY_W,
                                                     .padx = {0.0f, 16.0f},
                                                     .pady = {4.0f, 4.0f}});
            tb_widget_set_enabled(button, rebind->mappings[row][column] != TB_INPUT_NO_MAPPING);
            rebind->keys[row][column] = button;
        }
    }
    const tb_widget reset = tb_button(frame, &(tb_button_desc){.text = "Reset Controls",
                                                               .command = burrow_rebind_on_reset,
                                                               .user = rebind});
    (void)tb_grid(reset, &(tb_grid_options){.row = (int32_t)BURROW_REBIND_ROWS,
                                            .column = 1,
                                            .column_span = 2,
                                            .sticky = TB_STICKY_W,
                                            .pady = {12.0f, 0.0f}});
    burrow_rebind_show(rebind);
}

/* Bind the key captured to the control listened for, and give the control
 * that had it the key this one had, so that no key does two things. */
static void burrow_rebind_bind(burrow_rebind *rebind, tb_input_key key)
{
    const burrow_controls *const controls = rebind->controls;
    const size_t mapping = rebind->mappings[rebind->row][rebind->column];
    const tb_input_key old = tb_input_binding_key(controls->player, controls->gameplay, mapping);
    size_t conflicts[BURROW_REBIND_MOST_CONFLICTS] = {0};
    const size_t found = tb_input_find_conflicts(controls->player, controls->gameplay, mapping, key,
                                                 conflicts, BURROW_REBIND_MOST_CONFLICTS);

    for (size_t index = 0; index < found && index < BURROW_REBIND_MOST_CONFLICTS; index++)
    {
        tb_input_rebind(controls->player, controls->gameplay, conflicts[index], old);
    }
    tb_input_rebind(controls->player, controls->gameplay, mapping, key);
}

void burrow_rebind_update(burrow_rebind *rebind)
{
    tb_input_capture capture = {0};

    if (!rebind->listening)
    {
        return;
    }
    const tb_input_listen_state state = tb_input_listen_result(rebind->controls->input, &capture);
    if (state == TB_INPUT_LISTEN_WAITING)
    {
        return;
    }
    if (state == TB_INPUT_LISTEN_CAPTURED)
    {
        burrow_rebind_bind(rebind, capture.key);
        burrow_rebind_save(rebind);
    }
    tb_input_stop_listening(rebind->controls->input);
    rebind->listening = false;
    burrow_rebind_show(rebind);
}

bool burrow_rebind_listening(const burrow_rebind *rebind)
{
    return rebind->listening;
}

void burrow_rebind_reset(burrow_rebind *rebind)
{
    if (rebind->controls == NULL)
    {
        return;
    }
    if (rebind->listening)
    {
        tb_input_stop_listening(rebind->controls->input);
        rebind->listening = false;
    }
    tb_input_reset_bindings(rebind->controls->player);
    burrow_rebind_save(rebind);
    burrow_rebind_show(rebind);
}

const char *burrow_rebind_text(const burrow_rebind *rebind, size_t row, size_t column)
{
    if (row >= BURROW_REBIND_ROWS || column >= BURROW_REBIND_COLUMNS)
    {
        return "";
    }
    return rebind->texts[row][column];
}
