/* What an evdev gamepad's codes mean in the standard layout. Standard C: the
 * backend in gamepad.c reads the device, and this turns what it read into a
 * state, whichever driver made the device.
 *
 * Drivers disagree on two things, which the layout settles per device:
 *
 * - **The face buttons.** The kernel's gamepad documentation names them by
 *   place, BTN_NORTH (0x133) the top and BTN_WEST (0x134) the left, and the
 *   Sony and Nintendo drivers follow it. xpad, hid-steam and Steam's
 *   virtual pads report the Xbox labels instead, BTN_X (also 0x133) for the
 *   left button and BTN_Y (0x134) for the top. A device of Sony's or
 *   Nintendo's vendor is read by place; any other by label. Linux's driver
 *   of the Switch 2 controllers (hid-nintendo, since Linux 7.4) names each
 *   button by its label's code instead: A, on the right, is BTN_A
 *   (BTN_SOUTH), B, at the bottom, BTN_B (BTN_EAST), X, at the top, BTN_X
 *   (BTN_NORTH), and Y, on the left, BTN_Y (BTN_WEST). Their south and east
 *   are swapped back.
 * - **The right stick and the triggers.** xpad and the PlayStation drivers
 *   put the right stick on ABS_RX and ABS_RY and the triggers on ABS_Z and
 *   ABS_RZ; generic HID pads put the right stick on ABS_Z and ABS_RZ;
 *   hid-steam puts the triggers on ABS_HAT2Y and ABS_HAT2X; some drivers on
 *   ABS_BRAKE and ABS_GAS; and Nintendo's have digital triggers only,
 *   BTN_TL2 and BTN_TR2.
 *
 * The guide button (BTN_MODE) and the share button (KEY_RECORD on xpad) are
 * the system's and Steam's, and are never read. The DualSense Edge's back
 * buttons, which hid-playstation gives from Linux 7.2 as
 * BTN_TRIGGER_HAPPY3 and 4, are the upper paddles; its Fn buttons, 1 and 2,
 * switch the pad's own profiles and are not read. */
#include "gamepad_evdev.h"

#include "../shared/gamepad.h"

#include "badger/assert.h"

#include <string.h>

bool tb_evdev_has(const uint8_t *bits, size_t count, uint32_t code)
{
    if (code >= count)
    {
        return false;
    }
    return (bits[code / 8u] & (1u << (code % 8u))) != 0;
}

static bool tb_evdev_has_key(const tb_evdev_device *device, uint32_t code)
{
    return tb_evdev_has(device->keys, TB_EVDEV_KEY_COUNT, code);
}

static bool tb_evdev_has_axis(const tb_evdev_device *device, uint32_t code)
{
    return tb_evdev_has(device->axes, TB_EVDEV_ABS_COUNT, code);
}

bool tb_evdev_is_gamepad(const tb_evdev_device *device)
{
    return tb_evdev_has_key(device, TB_EVDEV_BTN_SOUTH) &&
           tb_evdev_has_axis(device, TB_EVDEV_ABS_X) && tb_evdev_has_axis(device, TB_EVDEV_ABS_Y);
}

bool tb_evdev_can_rumble(const tb_evdev_device *device)
{
    return tb_evdev_has(device->effects, TB_EVDEV_FF_COUNT, TB_EVDEV_FF_RUMBLE);
}

/* Whether a device has both axes of a pair. */
static bool tb_evdev_has_pair(const tb_evdev_device *device, uint32_t first, uint32_t second)
{
    return tb_evdev_has_axis(device, first) && tb_evdev_has_axis(device, second);
}

static void tb_evdev_set_pair(tb_evdev_layout *layout, tb_gamepad_axis first_axis, uint32_t first,
                              uint32_t second)
{
    layout->axes[first_axis] = (uint16_t)first;
    layout->axes[first_axis + 1] = (uint16_t)second;
}

/* The triggers, by what the device has: analog on one of three pairs, or
 * digital. */
static void tb_evdev_choose_triggers(const tb_evdev_device *device, bool right_stick_on_z,
                                     tb_evdev_layout *layout)
{
    if (!right_stick_on_z && tb_evdev_has_pair(device, TB_EVDEV_ABS_Z, TB_EVDEV_ABS_RZ))
    {
        tb_evdev_set_pair(layout, TB_GAMEPAD_AXIS_LEFT_TRIGGER, TB_EVDEV_ABS_Z, TB_EVDEV_ABS_RZ);
        return;
    }
    if (tb_evdev_has_pair(device, TB_EVDEV_ABS_HAT2Y, TB_EVDEV_ABS_HAT2X))
    {
        tb_evdev_set_pair(layout, TB_GAMEPAD_AXIS_LEFT_TRIGGER, TB_EVDEV_ABS_HAT2Y,
                          TB_EVDEV_ABS_HAT2X);
        return;
    }
    if (tb_evdev_has_pair(device, TB_EVDEV_ABS_BRAKE, TB_EVDEV_ABS_GAS))
    {
        tb_evdev_set_pair(layout, TB_GAMEPAD_AXIS_LEFT_TRIGGER, TB_EVDEV_ABS_BRAKE,
                          TB_EVDEV_ABS_GAS);
        return;
    }
    layout->digital_triggers =
        tb_evdev_has_key(device, TB_EVDEV_BTN_TL2) || tb_evdev_has_key(device, TB_EVDEV_BTN_TR2);
}

/* Whether a device is one of the Switch 2 controllers. */
static bool tb_evdev_is_switch2(const tb_evdev_device *device)
{
    if (device->vendor != TB_EVDEV_VENDOR_NINTENDO)
    {
        return false;
    }
    switch (device->product)
    {
    case TB_EVDEV_SWITCH2_JOYCON_RIGHT:
    case TB_EVDEV_SWITCH2_JOYCON_LEFT:
    case TB_EVDEV_SWITCH2_PRO:
    case TB_EVDEV_SWITCH2_GAMECUBE:
        return true;
    default:
        return false;
    }
}

static bool tb_evdev_digital_hat(const tb_evdev_device *device, size_t hat)
{
    const uint32_t x = TB_EVDEV_ABS_HAT0X + (uint32_t)(hat * 2u);
    const uint32_t y = x + 1u;
    const bool has_x = tb_evdev_has_axis(device, x);
    const bool has_y = tb_evdev_has_axis(device, y);
    const bool x_range_is_hat = !has_x || (device->minimum[x] == -1 && device->maximum[x] == 1);
    const bool y_range_is_hat = !has_y || (device->minimum[y] == -1 && device->maximum[y] == 1);
    const bool x_has_no_resolution =
        !has_x || (device->fuzz[x] == 0 && device->flat[x] == 0 && device->resolution[x] == 0);
    const bool y_has_no_resolution =
        !has_y || (device->fuzz[y] == 0 && device->flat[y] == 0 && device->resolution[y] == 0);

    return (has_x || has_y) &&
           ((x_range_is_hat && y_range_is_hat) || (x_has_no_resolution && y_has_no_resolution));
}

static bool tb_evdev_code_for_index(const tb_evdev_device *device, tb_evdev_input_type type,
                                    uint32_t index, uint16_t *code)
{
    uint32_t current = 0;

    if (type == TB_EVDEV_INPUT_BUTTON)
    {
        for (uint32_t key = TB_EVDEV_BTN_JOYSTICK; key < TB_EVDEV_KEY_COUNT; key++)
        {
            if (tb_evdev_has_key(device, key))
            {
                if (current == index)
                {
                    *code = (uint16_t)key;
                    return true;
                }
                current++;
            }
        }
        for (uint32_t key = 0; key < TB_EVDEV_BTN_JOYSTICK; key++)
        {
            if (tb_evdev_has_key(device, key))
            {
                if (current == index)
                {
                    *code = (uint16_t)key;
                    return true;
                }
                current++;
            }
        }
        return false;
    }

    for (uint32_t axis = 0; axis < TB_EVDEV_ABS_COUNT; axis++)
    {
        bool is_digital_hat_axis = false;
        if (!tb_evdev_has_axis(device, axis))
        {
            continue;
        }
        if (axis >= TB_EVDEV_ABS_HAT0X && axis <= TB_EVDEV_ABS_HAT3Y)
        {
            const size_t hat = (size_t)(axis - TB_EVDEV_ABS_HAT0X) / 2u;
            is_digital_hat_axis = tb_evdev_digital_hat(device, hat);
        }
        if (is_digital_hat_axis)
        {
            continue;
        }
        if (current == index)
        {
            *code = (uint16_t)axis;
            return true;
        }
        current++;
    }
    return false;
}

static bool tb_evdev_parse_hex_byte(const char *text, uint8_t *value)
{
    uint8_t result = 0;
    for (size_t digit = 0; digit < 2; digit++)
    {
        const char character = text[digit];
        uint8_t nibble = 0;
        if (character >= '0' && character <= '9')
        {
            nibble = (uint8_t)(character - '0');
        }
        else if (character >= 'a' && character <= 'f')
        {
            nibble = (uint8_t)(character - 'a' + 10);
        }
        else if (character >= 'A' && character <= 'F')
        {
            nibble = (uint8_t)(character - 'A' + 10);
        }
        else
        {
            return false;
        }
        result = (uint8_t)((result << 4u) | nibble);
    }
    *value = result;
    return true;
}

static bool tb_evdev_guid_field_matches(const char *text, uint16_t expected)
{
    uint8_t low = 0;
    uint8_t high = 0;

    if (!tb_evdev_parse_hex_byte(text, &low) || !tb_evdev_parse_hex_byte(text + 2, &high))
    {
        return false;
    }
    for (size_t digit = 4; digit < 8; digit++)
    {
        if (text[digit] != '0')
        {
            return false;
        }
    }
    return (uint16_t)((uint16_t)low | ((uint16_t)high << 8u)) == expected;
}

static bool tb_evdev_guid_matches(const char *guid, const char *end, const tb_evdev_device *device)
{
    const uint16_t expected[] = {device->bus, device->vendor, device->product, device->version};

    if ((size_t)(end - guid) != 32u)
    {
        return false;
    }
    for (size_t field = 0; field < sizeof(expected) / sizeof(expected[0]); field++)
    {
        if (!tb_evdev_guid_field_matches(guid + field * 8u, expected[field]))
        {
            return false;
        }
    }
    return true;
}

static bool tb_evdev_slice_is(const char *text, size_t length, const char *word)
{
    return length == strlen(word) && memcmp(text, word, length) == 0;
}

static bool tb_evdev_target(const char *text, size_t length, bool *is_axis, uint8_t *target)
{
    static const struct
    {
        const char *name;
        tb_gamepad_button button;
    } buttons[] = {
        {"a", TB_GAMEPAD_BUTTON_SOUTH},
        {"b", TB_GAMEPAD_BUTTON_EAST},
        {"x", TB_GAMEPAD_BUTTON_WEST},
        {"y", TB_GAMEPAD_BUTTON_NORTH},
        {"back", TB_GAMEPAD_BUTTON_BACK},
        {"start", TB_GAMEPAD_BUTTON_START},
        {"leftshoulder", TB_GAMEPAD_BUTTON_LEFT_SHOULDER},
        {"rightshoulder", TB_GAMEPAD_BUTTON_RIGHT_SHOULDER},
        {"leftstick", TB_GAMEPAD_BUTTON_LEFT_STICK},
        {"rightstick", TB_GAMEPAD_BUTTON_RIGHT_STICK},
        {"dpup", TB_GAMEPAD_BUTTON_DPAD_UP},
        {"dpdown", TB_GAMEPAD_BUTTON_DPAD_DOWN},
        {"dpleft", TB_GAMEPAD_BUTTON_DPAD_LEFT},
        {"dpright", TB_GAMEPAD_BUTTON_DPAD_RIGHT},
        {"paddle1", TB_GAMEPAD_BUTTON_LEFT_PADDLE_1},
        {"paddle2", TB_GAMEPAD_BUTTON_RIGHT_PADDLE_1},
        {"paddle3", TB_GAMEPAD_BUTTON_LEFT_PADDLE_2},
        {"paddle4", TB_GAMEPAD_BUTTON_RIGHT_PADDLE_2},
    };
    static const struct
    {
        const char *name;
        tb_gamepad_axis axis;
    } axes[] = {
        {"leftx", TB_GAMEPAD_AXIS_LEFT_X},
        {"lefty", TB_GAMEPAD_AXIS_LEFT_Y},
        {"rightx", TB_GAMEPAD_AXIS_RIGHT_X},
        {"righty", TB_GAMEPAD_AXIS_RIGHT_Y},
        {"lefttrigger", TB_GAMEPAD_AXIS_LEFT_TRIGGER},
        {"righttrigger", TB_GAMEPAD_AXIS_RIGHT_TRIGGER},
    };

    for (size_t index = 0; index < sizeof(buttons) / sizeof(buttons[0]); index++)
    {
        if (tb_evdev_slice_is(text, length, buttons[index].name))
        {
            *is_axis = false;
            *target = (uint8_t)buttons[index].button;
            return true;
        }
    }
    for (size_t index = 0; index < sizeof(axes) / sizeof(axes[0]); index++)
    {
        if (tb_evdev_slice_is(text, length, axes[index].name))
        {
            *is_axis = true;
            *target = (uint8_t)axes[index].axis;
            return true;
        }
    }
    return false;
}

static bool tb_evdev_decimal(const char **text, const char *end, uint32_t *value)
{
    uint32_t result = 0;
    size_t digits = 0;

    while (*text < end && **text >= '0' && **text <= '9')
    {
        const uint32_t digit = (uint32_t)(**text - '0');
        if (result > (UINT32_MAX - digit) / 10u)
        {
            return false;
        }
        result = result * 10u + digit;
        (*text)++;
        digits++;
    }
    if (digits == 0)
    {
        return false;
    }
    *value = result;
    return true;
}

static bool tb_evdev_parse_source(const char *text, const char *end, const tb_evdev_device *device,
                                  tb_evdev_binding *binding)
{
    uint32_t index = 0;
    uint32_t mask = 0;
    char source_type = '\0';

    if (text < end && (*text == '+' || *text == '-'))
    {
        binding->direction = *text == '+' ? 1 : -1;
        text++;
    }
    if (text == end)
    {
        return false;
    }
    source_type = *text;
    text++;
    if (!tb_evdev_decimal(&text, end, &index))
    {
        return false;
    }
    if (source_type == 'h')
    {
        if (text == end || *text != '.')
        {
            return false;
        }
        text++;
        if (!tb_evdev_decimal(&text, end, &mask) || mask > UINT8_MAX ||
            (mask != 1u && mask != 2u && mask != 4u && mask != 8u) || index >= 4u ||
            binding->direction != 0)
        {
            return false;
        }
        binding->input_type = TB_EVDEV_INPUT_HAT;
        binding->input_code = (uint16_t)index;
        binding->hat_mask = (uint8_t)mask;
    }
    else if (source_type == 'a' || source_type == 'b')
    {
        if (source_type == 'a' && text < end && *text == '~')
        {
            binding->inverted = true;
            text++;
        }
        if (text != end || (binding->direction != 0 && source_type != 'a'))
        {
            return false;
        }
        if (source_type == 'a')
        {
            binding->input_type =
                binding->direction == 0 ? TB_EVDEV_INPUT_AXIS : TB_EVDEV_INPUT_AXIS_DIRECTION;
            if (!tb_evdev_code_for_index(device, TB_EVDEV_INPUT_AXIS, index, &binding->input_code))
            {
                return false;
            }
        }
        else
        {
            binding->input_type = TB_EVDEV_INPUT_BUTTON;
            if (!tb_evdev_code_for_index(device, TB_EVDEV_INPUT_BUTTON, index,
                                         &binding->input_code))
            {
                return false;
            }
        }
    }
    else
    {
        return false;
    }
    return true;
}

static bool tb_evdev_parse_binding(const char *field, const char *end,
                                   const tb_evdev_device *device, tb_evdev_layout *layout)
{
    const char *colon = memchr(field, ':', (size_t)(end - field));
    tb_evdev_binding binding = {0};

    if (colon == NULL ||
        !tb_evdev_target(field, (size_t)(colon - field), &binding.target_is_axis, &binding.target))
    {
        return true;
    }
    if (!tb_evdev_parse_source(colon + 1, end, device, &binding) ||
        layout->binding_count >= sizeof(layout->bindings) / sizeof(layout->bindings[0]))
    {
        return false;
    }
    for (size_t index = 0; index < layout->binding_count; index++)
    {
        if (layout->bindings[index].target_is_axis == binding.target_is_axis &&
            layout->bindings[index].target == binding.target)
        {
            layout->bindings[index] = binding;
            return true;
        }
    }
    layout->bindings[layout->binding_count] = binding;
    layout->binding_count++;
    return true;
}

static bool tb_evdev_mapping_for_device(const tb_evdev_device *device, const char *database,
                                        tb_evdev_layout *layout)
{
    const char *line = database;

    if (database == NULL)
    {
        return false;
    }
    while (*line != '\0')
    {
        const char *line_end = strchr(line, '\n');
        const char *comma = NULL;
        if (line_end == NULL)
        {
            line_end = line + strlen(line);
        }
        comma = memchr(line, ',', (size_t)(line_end - line));
        if (comma != NULL && tb_evdev_guid_matches(line, comma, device))
        {
            const char *field = comma + 1;
            bool linux_mapping = false;
            bool valid = true;
            tb_evdev_layout candidate = {0};

            while (field < line_end)
            {
                const char *field_end = memchr(field, ',', (size_t)(line_end - field));
                if (field_end == NULL)
                {
                    field_end = line_end;
                }
                if (tb_evdev_slice_is(field, (size_t)(field_end - field), "platform:Linux"))
                {
                    linux_mapping = true;
                }
                else if (!tb_evdev_parse_binding(field, field_end, device, &candidate))
                {
                    valid = false;
                    break;
                }
                if (field_end == line_end)
                {
                    break;
                }
                field = field_end + 1;
            }
            if (valid && linux_mapping && candidate.binding_count > 0)
            {
                candidate.mapped = true;
                *layout = candidate;
                return true;
            }
        }
        line = *line_end == '\0' ? line_end : line_end + 1;
    }
    return false;
}

static void tb_evdev_layout_fallback(const tb_evdev_device *device, tb_evdev_layout *layout)
{
    bool right_stick_on_z = false;

    *layout = (tb_evdev_layout){0};
    for (size_t axis = 0; axis < TB_GAMEPAD_AXIS_COUNT; axis++)
    {
        layout->axes[axis] = TB_EVDEV_NO_AXIS;
    }
    tb_evdev_set_pair(layout, TB_GAMEPAD_AXIS_LEFT_X, TB_EVDEV_ABS_X, TB_EVDEV_ABS_Y);
    if (tb_evdev_has_pair(device, TB_EVDEV_ABS_RX, TB_EVDEV_ABS_RY))
    {
        tb_evdev_set_pair(layout, TB_GAMEPAD_AXIS_RIGHT_X, TB_EVDEV_ABS_RX, TB_EVDEV_ABS_RY);
    }
    else if (tb_evdev_has_pair(device, TB_EVDEV_ABS_Z, TB_EVDEV_ABS_RZ))
    {
        tb_evdev_set_pair(layout, TB_GAMEPAD_AXIS_RIGHT_X, TB_EVDEV_ABS_Z, TB_EVDEV_ABS_RZ);
        right_stick_on_z = true;
    }
    tb_evdev_choose_triggers(device, right_stick_on_z, layout);
    layout->positional_faces =
        device->vendor == TB_EVDEV_VENDOR_SONY || device->vendor == TB_EVDEV_VENDOR_NINTENDO;
    layout->swapped_south_east = tb_evdev_is_switch2(device);
    layout->edge_paddles =
        device->vendor == TB_EVDEV_VENDOR_SONY && device->product == TB_EVDEV_DUALSENSE_EDGE;
    layout->hat_dpad = tb_evdev_has_pair(device, TB_EVDEV_ABS_HAT0X, TB_EVDEV_ABS_HAT0Y);
    layout->happy_dpad = !layout->hat_dpad && !tb_evdev_has_key(device, TB_EVDEV_BTN_DPAD_UP) &&
                         tb_evdev_has_key(device, TB_EVDEV_BTN_TRIGGER_HAPPY1) &&
                         tb_evdev_has_key(device, TB_EVDEV_BTN_TRIGGER_HAPPY4);
}

void tb_evdev_layout_make_with_database(const tb_evdev_device *device, const char *database,
                                        tb_evdev_layout *layout)
{
    tb_evdev_layout_fallback(device, layout);
    (void)tb_evdev_mapping_for_device(device, database, layout);
}

void tb_evdev_layout_make(const tb_evdev_device *device, tb_evdev_layout *layout)
{
    tb_evdev_layout_make_with_database(device, NULL, layout);
}

/* The button of a d-pad given as xpad's buttons. */
static tb_gamepad_button tb_evdev_happy_dpad(uint32_t code)
{
    switch (code)
    {
    case TB_EVDEV_BTN_TRIGGER_HAPPY1:
        return TB_GAMEPAD_BUTTON_DPAD_LEFT;
    case TB_EVDEV_BTN_TRIGGER_HAPPY2:
        return TB_GAMEPAD_BUTTON_DPAD_RIGHT;
    case TB_EVDEV_BTN_TRIGGER_HAPPY3:
        return TB_GAMEPAD_BUTTON_DPAD_UP;
    default:
        return TB_GAMEPAD_BUTTON_DPAD_DOWN;
    }
}

/* The button of a key, or TB_GAMEPAD_BUTTON_COUNT for none. */
static tb_gamepad_button tb_evdev_button(const tb_evdev_layout *layout, uint32_t code)
{
    if (layout->happy_dpad && code >= TB_EVDEV_BTN_TRIGGER_HAPPY1 &&
        code <= TB_EVDEV_BTN_TRIGGER_HAPPY4)
    {
        return tb_evdev_happy_dpad(code);
    }
    if (layout->edge_paddles && code == TB_EVDEV_BTN_TRIGGER_HAPPY3)
    {
        return TB_GAMEPAD_BUTTON_LEFT_PADDLE_1;
    }
    if (layout->edge_paddles && code == TB_EVDEV_BTN_TRIGGER_HAPPY4)
    {
        return TB_GAMEPAD_BUTTON_RIGHT_PADDLE_1;
    }
    switch (code)
    {
    case TB_EVDEV_BTN_SOUTH:
        return layout->swapped_south_east ? TB_GAMEPAD_BUTTON_EAST : TB_GAMEPAD_BUTTON_SOUTH;
    case TB_EVDEV_BTN_EAST:
        return layout->swapped_south_east ? TB_GAMEPAD_BUTTON_SOUTH : TB_GAMEPAD_BUTTON_EAST;
    case TB_EVDEV_BTN_NORTH:
        return layout->positional_faces ? TB_GAMEPAD_BUTTON_NORTH : TB_GAMEPAD_BUTTON_WEST;
    case TB_EVDEV_BTN_WEST:
        return layout->positional_faces ? TB_GAMEPAD_BUTTON_WEST : TB_GAMEPAD_BUTTON_NORTH;
    case TB_EVDEV_BTN_TL:
        return TB_GAMEPAD_BUTTON_LEFT_SHOULDER;
    case TB_EVDEV_BTN_TR:
        return TB_GAMEPAD_BUTTON_RIGHT_SHOULDER;
    case TB_EVDEV_BTN_SELECT:
        return TB_GAMEPAD_BUTTON_BACK;
    case TB_EVDEV_BTN_START:
        return TB_GAMEPAD_BUTTON_START;
    case TB_EVDEV_BTN_THUMBL:
        return TB_GAMEPAD_BUTTON_LEFT_STICK;
    case TB_EVDEV_BTN_THUMBR:
        return TB_GAMEPAD_BUTTON_RIGHT_STICK;
    case TB_EVDEV_BTN_DPAD_UP:
        return TB_GAMEPAD_BUTTON_DPAD_UP;
    case TB_EVDEV_BTN_DPAD_DOWN:
        return TB_GAMEPAD_BUTTON_DPAD_DOWN;
    case TB_EVDEV_BTN_DPAD_LEFT:
        return TB_GAMEPAD_BUTTON_DPAD_LEFT;
    case TB_EVDEV_BTN_DPAD_RIGHT:
        return TB_GAMEPAD_BUTTON_DPAD_RIGHT;
    case TB_EVDEV_BTN_GRIPL:
    case TB_EVDEV_BTN_TRIGGER_HAPPY7:
        return TB_GAMEPAD_BUTTON_LEFT_PADDLE_1;
    case TB_EVDEV_BTN_GRIPL2:
    case TB_EVDEV_BTN_TRIGGER_HAPPY8:
        return TB_GAMEPAD_BUTTON_LEFT_PADDLE_2;
    case TB_EVDEV_BTN_GRIPR:
    case TB_EVDEV_BTN_TRIGGER_HAPPY5:
        return TB_GAMEPAD_BUTTON_RIGHT_PADDLE_1;
    case TB_EVDEV_BTN_GRIPR2:
    case TB_EVDEV_BTN_TRIGGER_HAPPY6:
        return TB_GAMEPAD_BUTTON_RIGHT_PADDLE_2;
    default:
        return TB_GAMEPAD_BUTTON_COUNT;
    }
}

static void tb_evdev_set_button(tb_gamepad_state *state, tb_gamepad_button button, bool down)
{
    const uint32_t bit = 1u << (unsigned)button;

    if (down)
    {
        state->buttons |= bit;
    }
    else
    {
        state->buttons &= ~bit;
    }
}

static void tb_evdev_apply_mapped_button(const tb_evdev_binding *binding, bool down,
                                         tb_gamepad_state *state)
{
    if (binding->target_is_axis)
    {
        const tb_gamepad_axis axis = (tb_gamepad_axis)binding->target;
        state->axes[axis] = down ? 1.0f : 0.0f;
        return;
    }
    tb_evdev_set_button(state, (tb_gamepad_button)binding->target, down);
}

static void tb_evdev_apply_mapped_key(const tb_evdev_layout *layout, uint32_t code, bool down,
                                      tb_gamepad_state *state)
{
    for (size_t index = 0; index < layout->binding_count; index++)
    {
        const tb_evdev_binding *const binding = &layout->bindings[index];
        if (binding->input_type == TB_EVDEV_INPUT_BUTTON && binding->input_code == code)
        {
            tb_evdev_apply_mapped_button(binding, down, state);
        }
    }
}

static void tb_evdev_apply_key(const tb_evdev_layout *layout, uint32_t code, bool down,
                               tb_gamepad_state *state)
{
    tb_gamepad_button button = TB_GAMEPAD_BUTTON_COUNT;

    if (layout->digital_triggers && (code == TB_EVDEV_BTN_TL2 || code == TB_EVDEV_BTN_TR2))
    {
        const tb_gamepad_axis axis =
            code == TB_EVDEV_BTN_TL2 ? TB_GAMEPAD_AXIS_LEFT_TRIGGER : TB_GAMEPAD_AXIS_RIGHT_TRIGGER;
        state->axes[axis] = down ? 1.0f : 0.0f;
        return;
    }
    if (layout->mapped)
    {
        tb_evdev_apply_mapped_key(layout, code, down, state);
        return;
    }
    button = tb_evdev_button(layout, code);
    if (button == TB_GAMEPAD_BUTTON_COUNT)
    {
        return;
    }
    tb_evdev_set_button(state, button, down);
}

static void tb_evdev_apply_hat(uint32_t code, int32_t value, tb_gamepad_state *state)
{
    if (code == TB_EVDEV_ABS_HAT0X)
    {
        tb_evdev_set_button(state, TB_GAMEPAD_BUTTON_DPAD_LEFT, value < 0);
        tb_evdev_set_button(state, TB_GAMEPAD_BUTTON_DPAD_RIGHT, value > 0);
        return;
    }
    /* The hat's Y is down positive, as the sticks' are. */
    tb_evdev_set_button(state, TB_GAMEPAD_BUTTON_DPAD_UP, value < 0);
    tb_evdev_set_button(state, TB_GAMEPAD_BUTTON_DPAD_DOWN, value > 0);
}

static float tb_evdev_mapped_axis_value(const tb_evdev_device *device,
                                        const tb_evdev_binding *binding, int32_t value)
{
    const uint32_t code = binding->input_code;
    const float scaled =
        tb_gamepad_stick_value(value, device->minimum[code], device->maximum[code], false);
    float mapped = binding->inverted ? -scaled : scaled;

    if (binding->target == TB_GAMEPAD_AXIS_LEFT_Y || binding->target == TB_GAMEPAD_AXIS_RIGHT_Y)
    {
        mapped = -mapped;
    }
    if (binding->target >= TB_GAMEPAD_AXIS_LEFT_TRIGGER)
    {
        mapped = tb_gamepad_trigger_value(value, device->minimum[code], device->maximum[code]);
        if (binding->inverted)
        {
            mapped = 1.0f - mapped;
        }
    }
    return mapped;
}

static bool tb_evdev_mapped_hat_pressed(const tb_evdev_device *device,
                                        const tb_evdev_binding *binding, uint32_t code,
                                        int32_t value, bool *relevant)
{
    const uint32_t x = TB_EVDEV_ABS_HAT0X + (uint32_t)(binding->input_code * 2u);
    const uint32_t y = x + 1u;
    float scaled = 0.0f;

    *relevant = false;
    if ((code != x && code != y) ||
        (code == x && binding->hat_mask != 2u && binding->hat_mask != 8u) ||
        (code == y && binding->hat_mask != 1u && binding->hat_mask != 4u))
    {
        return false;
    }
    *relevant = true;
    scaled = tb_gamepad_stick_value(value, device->minimum[code], device->maximum[code], false);
    if (binding->hat_mask == 1u || binding->hat_mask == 8u)
    {
        return scaled < -0.5f;
    }
    return scaled > 0.5f;
}

static void tb_evdev_apply_mapped_axis(const tb_evdev_device *device,
                                       const tb_evdev_binding *binding, uint32_t code,
                                       int32_t value, tb_gamepad_state *state)
{
    const float scaled =
        binding->input_type == TB_EVDEV_INPUT_HAT
            ? tb_gamepad_stick_value(value, device->minimum[code], device->maximum[code], false)
            : tb_gamepad_stick_value(value, device->minimum[code], device->maximum[code],
                                     binding->inverted);
    bool down = false;
    bool relevant = true;

    if (binding->input_type == TB_EVDEV_INPUT_HAT)
    {
        down = tb_evdev_mapped_hat_pressed(device, binding, code, value, &relevant);
    }
    else if (binding->input_type == TB_EVDEV_INPUT_AXIS_DIRECTION)
    {
        down = binding->direction > 0 ? scaled >= 0.5f : scaled <= -0.5f;
    }
    else if (binding->input_type == TB_EVDEV_INPUT_AXIS && !binding->target_is_axis)
    {
        down = scaled >= 0.5f;
    }
    if (!relevant)
    {
        return;
    }
    if (binding->target_is_axis)
    {
        const tb_gamepad_axis axis = (tb_gamepad_axis)binding->target;
        if (binding->input_type == TB_EVDEV_INPUT_AXIS)
        {
            state->axes[axis] = tb_evdev_mapped_axis_value(device, binding, value);
        }
        else if (binding->input_type == TB_EVDEV_INPUT_AXIS_DIRECTION)
        {
            float directed = scaled;
            if (axis >= TB_GAMEPAD_AXIS_LEFT_TRIGGER)
            {
                directed = binding->direction > 0 ? scaled : -scaled;
                if (directed < 0.0f)
                {
                    directed = 0.0f;
                }
            }
            else
            {
                if ((binding->direction > 0 && directed < 0.0f) ||
                    (binding->direction < 0 && directed > 0.0f))
                {
                    directed = 0.0f;
                }
                if (axis == TB_GAMEPAD_AXIS_LEFT_Y || axis == TB_GAMEPAD_AXIS_RIGHT_Y)
                {
                    directed = -directed;
                }
            }
            state->axes[axis] = directed;
        }
        else
        {
            state->axes[axis] = down ? 1.0f : 0.0f;
        }
        return;
    }
    tb_evdev_set_button(state, (tb_gamepad_button)binding->target, down);
}

static void tb_evdev_apply_axis(const tb_evdev_device *device, const tb_evdev_layout *layout,
                                uint32_t code, int32_t value, tb_gamepad_state *state)
{
    if (layout->mapped)
    {
        for (size_t index = 0; index < layout->binding_count; index++)
        {
            const tb_evdev_binding *const binding = &layout->bindings[index];
            if ((binding->input_type == TB_EVDEV_INPUT_AXIS ||
                 binding->input_type == TB_EVDEV_INPUT_AXIS_DIRECTION) &&
                binding->input_code == code)
            {
                tb_evdev_apply_mapped_axis(device, binding, code, value, state);
            }
            else if (binding->input_type == TB_EVDEV_INPUT_HAT)
            {
                tb_evdev_apply_mapped_axis(device, binding, code, value, state);
            }
        }
        return;
    }
    if (layout->hat_dpad && (code == TB_EVDEV_ABS_HAT0X || code == TB_EVDEV_ABS_HAT0Y))
    {
        tb_evdev_apply_hat(code, value, state);
        return;
    }
    if (code >= TB_EVDEV_ABS_COUNT)
    {
        return;
    }
    for (size_t axis = 0; axis < TB_GAMEPAD_AXIS_COUNT; axis++)
    {
        const int32_t minimum = device->minimum[code];
        const int32_t maximum = device->maximum[code];
        if (layout->axes[axis] != code)
        {
            continue;
        }
        if (axis >= TB_GAMEPAD_AXIS_LEFT_TRIGGER)
        {
            state->axes[axis] = tb_gamepad_trigger_value(value, minimum, maximum);
            continue;
        }
        /* A stick's Y is down positive in evdev, and up positive here. */
        state->axes[axis] = tb_gamepad_stick_value(value, minimum, maximum,
                                                   axis == TB_GAMEPAD_AXIS_LEFT_Y ||
                                                       axis == TB_GAMEPAD_AXIS_RIGHT_Y);
    }
}

void tb_evdev_apply(const tb_evdev_device *device, const tb_evdev_layout *layout, uint32_t type,
                    uint32_t code, int32_t value, tb_gamepad_state *state)
{
    TB_ASSERT(device != NULL && layout != NULL && state != NULL);
    if (type == TB_EVDEV_EV_KEY)
    {
        tb_evdev_apply_key(layout, code, value != 0, state);
        return;
    }
    if (type == TB_EVDEV_EV_ABS)
    {
        tb_evdev_apply_axis(device, layout, code, value, state);
    }
}

void tb_evdev_resync(const tb_evdev_device *device, const tb_evdev_layout *layout,
                     const uint8_t *keys_down, const int32_t *values, tb_gamepad_state *state)
{
    *state = (tb_gamepad_state){.connected = true};
    for (uint32_t code = 0; code < TB_EVDEV_KEY_COUNT; code++)
    {
        if (tb_evdev_has_key(device, code))
        {
            tb_evdev_apply_key(layout, code, tb_evdev_has(keys_down, TB_EVDEV_KEY_COUNT, code),
                               state);
        }
    }
    for (uint32_t code = 0; code < TB_EVDEV_ABS_COUNT; code++)
    {
        if (tb_evdev_has_axis(device, code))
        {
            tb_evdev_apply_axis(device, layout, code, values[code], state);
        }
    }
}
