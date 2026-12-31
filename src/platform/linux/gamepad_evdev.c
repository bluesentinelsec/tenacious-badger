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

void tb_evdev_layout_make(const tb_evdev_device *device, tb_evdev_layout *layout)
{
    bool right_stick_on_z = false;

    *layout = TB_LITERAL(tb_evdev_layout) TB_ZERO;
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

static void tb_evdev_apply_axis(const tb_evdev_device *device, const tb_evdev_layout *layout,
                                uint32_t code, int32_t value, tb_gamepad_state *state)
{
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
    *state = TB_LITERAL(tb_gamepad_state){.connected = true};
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

/* ---------------------------------------------------------------------------
 * A device as a joystick: SDL's numbering of its keys and axes, which the
 * database's lines name. The facts of the numbering are from SDL's Linux
 * backend; the code is the engine's own.
 * ------------------------------------------------------------------------- */

/* The Xbox One S pad over Bluetooth, whose newer firmware has another
 * version and one more key, and the Atari VCS pads, whose version changes
 * with their firmware: SDL reads each by one line. */
#define TB_EVDEV_XBOX_ONE_S_BLUETOOTH 0x0b05u
#define TB_EVDEV_XBOX_ONE_S_NEW_VERSION 0x0903u
#define TB_EVDEV_XBOX_ONE_S_OLD_VERSION 0x0902u
#define TB_EVDEV_ATARI_CLASSIC 0x1001u
#define TB_EVDEV_ATARI_MODERN 0x1002u

static bool tb_evdev_has_any_key(const tb_evdev_device *device)
{
    for (size_t index = 0; index < sizeof(device->keys); index++)
    {
        if (device->keys[index] != 0)
        {
            return true;
        }
    }
    return false;
}

bool tb_evdev_is_joystick(const tb_evdev_device *device)
{
    static const uint32_t more_axes[] = {
        TB_EVDEV_ABS_RX,     TB_EVDEV_ABS_RY,    TB_EVDEV_ABS_RZ,  TB_EVDEV_ABS_THROTTLE,
        TB_EVDEV_ABS_RUDDER, TB_EVDEV_ABS_WHEEL, TB_EVDEV_ABS_GAS, TB_EVDEV_ABS_BRAKE,
    };

    TB_ASSERT(device != NULL);
    /* A motion sensor has a stick's axes and no key. */
    if (!tb_evdev_has_any_key(device) || !tb_evdev_has_pair(device, TB_EVDEV_ABS_X, TB_EVDEV_ABS_Y))
    {
        return false;
    }
    if (tb_evdev_has_key(device, TB_EVDEV_BTN_TRIGGER) ||
        tb_evdev_has_key(device, TB_EVDEV_BTN_SOUTH) || tb_evdev_has_key(device, TB_EVDEV_BTN_1))
    {
        return true;
    }
    for (size_t index = 0; index < sizeof(more_axes) / sizeof(more_axes[0]); index++)
    {
        if (tb_evdev_has_axis(device, more_axes[index]))
        {
            return true;
        }
    }
    return false;
}

/* Whether a hat axis, if the device has it, is a digital hat's by its
 * range, and by having none of what an analog axis has. */
static bool tb_evdev_hat_range(const tb_evdev_device *device, uint32_t code)
{
    return !tb_evdev_has_axis(device, code) ||
           (device->minimum[code] == -1 && device->maximum[code] == 1);
}

static bool tb_evdev_hat_plain(const tb_evdev_device *device, uint32_t code)
{
    return !tb_evdev_has_axis(device, code) ||
           (device->fuzz[code] == 0 && device->flat[code] == 0 && device->resolution[code] == 0);
}

/* Whether a pair of hat axes is a digital hat: a d-pad, and not two analog
 * axes that a driver put there, as hid-steam puts the Steam Deck's
 * triggers. */
static bool tb_evdev_digital_hat(const tb_evdev_device *device, size_t pair)
{
    const uint32_t x = TB_EVDEV_ABS_HAT0X + (uint32_t)pair * 2u;
    const uint32_t y = x + 1u;

    if (!tb_evdev_has_axis(device, x) && !tb_evdev_has_axis(device, y))
    {
        return false;
    }
    if (tb_evdev_hat_range(device, x) && tb_evdev_hat_range(device, y))
    {
        return true;
    }
    return tb_evdev_hat_plain(device, x) && tb_evdev_hat_plain(device, y);
}

/* The pair of hat axes a code is of, or TB_EVDEV_HAT_PAIRS for another. */
static size_t tb_evdev_hat_pair(uint32_t code)
{
    if (code < TB_EVDEV_ABS_HAT0X || code > TB_EVDEV_ABS_HAT3Y)
    {
        return TB_EVDEV_HAT_PAIRS;
    }
    return (size_t)(code - TB_EVDEV_ABS_HAT0X) / 2u;
}

/* Number the keys of a range that the device has, from `next` on. */
static uint16_t tb_evdev_number_keys(const tb_evdev_device *device, uint32_t first, uint32_t end,
                                     uint16_t next, tb_evdev_joystick *joystick)
{
    for (uint32_t code = first; code < end; code++)
    {
        if (tb_evdev_has_key(device, code))
        {
            joystick->buttons[code] = next;
            next++;
        }
    }
    return next;
}

void tb_evdev_joystick_make(const tb_evdev_device *device, tb_evdev_joystick *joystick)
{
    uint16_t next = 0;

    TB_ASSERT(device != NULL && joystick != NULL);
    for (size_t code = 0; code < TB_EVDEV_KEY_COUNT; code++)
    {
        joystick->buttons[code] = TB_EVDEV_NO_INDEX;
    }
    for (size_t code = 0; code < TB_EVDEV_ABS_COUNT; code++)
    {
        joystick->axes[code] = TB_EVDEV_NO_INDEX;
    }
    /* The last key code, KEY_MAX, is no button of SDL's, nor the last axis
     * code, ABS_MAX, an axis. */
    next =
        tb_evdev_number_keys(device, TB_EVDEV_BTN_JOYSTICK, TB_EVDEV_KEY_COUNT - 1u, 0, joystick);
    (void)tb_evdev_number_keys(device, 0, TB_EVDEV_BTN_JOYSTICK, next, joystick);
    next = 0;
    for (size_t pair = 0; pair < TB_EVDEV_HAT_PAIRS; pair++)
    {
        joystick->hats[pair] = TB_EVDEV_NO_INDEX;
        if (tb_evdev_digital_hat(device, pair))
        {
            joystick->hats[pair] = next;
            next++;
        }
    }
    next = 0;
    for (uint32_t code = 0; code < TB_EVDEV_ABS_COUNT - 1u; code++)
    {
        const size_t pair = tb_evdev_hat_pair(code);
        const bool hat = pair < TB_EVDEV_HAT_PAIRS && joystick->hats[pair] != TB_EVDEV_NO_INDEX;
        if (!hat && tb_evdev_has_axis(device, code))
        {
            joystick->axes[code] = next;
            next++;
        }
    }
}

/* Where a hat's axis is: -1, 0 or 1. A third of the way to an end is
 * there, as SDL reads it, so that a hat a driver gives a wider range is
 * read as one. */
static int tb_evdev_hat_position(const tb_evdev_device *device, uint32_t code, int32_t value)
{
    const int32_t minimum = device->minimum[code];
    const int32_t maximum = device->maximum[code];

    if (value < 0 && (value <= minimum || value < minimum / 3))
    {
        return -1;
    }
    if (value > 0 && (value >= maximum || value > maximum / 3))
    {
        return 1;
    }
    return 0;
}

static void tb_evdev_joystick_axis(const tb_evdev_device *device, const tb_evdev_joystick *joystick,
                                   uint32_t code, int32_t value, tb_joystick_state *state)
{
    const size_t pair = tb_evdev_hat_pair(code);
    uint16_t index = TB_EVDEV_NO_INDEX;

    if (code >= TB_EVDEV_ABS_COUNT)
    {
        return;
    }
    if (pair < TB_EVDEV_HAT_PAIRS && joystick->hats[pair] != TB_EVDEV_NO_INDEX)
    {
        const bool vertical = (code - TB_EVDEV_ABS_HAT0X) % 2u == 1u;
        const uint8_t before = vertical ? TB_JOYSTICK_HAT_UP : TB_JOYSTICK_HAT_LEFT;
        const uint8_t after = vertical ? TB_JOYSTICK_HAT_DOWN : TB_JOYSTICK_HAT_RIGHT;
        const int position = tb_evdev_hat_position(device, code, value);
        uint8_t *const hat = &state->hats[joystick->hats[pair]];
        *hat &= (uint8_t)~(before | after);
        if (position < 0)
        {
            *hat |= before;
        }
        else if (position > 0)
        {
            *hat |= after;
        }
        return;
    }
    index = joystick->axes[code];
    if (index < TB_JOYSTICK_AXIS_CAPACITY)
    {
        state->axes[index] =
            tb_gamepad_stick_value(value, device->minimum[code], device->maximum[code], false);
    }
}

void tb_evdev_joystick_apply(const tb_evdev_device *device, const tb_evdev_joystick *joystick,
                             uint32_t type, uint32_t code, int32_t value, tb_joystick_state *state)
{
    TB_ASSERT(device != NULL && joystick != NULL && state != NULL);
    if (type == TB_EVDEV_EV_KEY && code < TB_EVDEV_KEY_COUNT)
    {
        tb_joystick_set_button(state, joystick->buttons[code], value != 0);
        return;
    }
    if (type == TB_EVDEV_EV_ABS)
    {
        tb_evdev_joystick_axis(device, joystick, code, value, state);
    }
}

void tb_evdev_joystick_resync(const tb_evdev_device *device, const tb_evdev_joystick *joystick,
                              const uint8_t *keys_down, const int32_t *values,
                              tb_joystick_state *state)
{
    TB_ASSERT(device != NULL && joystick != NULL && state != NULL);
    TB_ASSERT(keys_down != NULL && values != NULL);
    *state = TB_LITERAL(tb_joystick_state) TB_ZERO;
    for (uint32_t code = 0; code < TB_EVDEV_KEY_COUNT; code++)
    {
        tb_joystick_set_button(state, joystick->buttons[code],
                               tb_evdev_has(keys_down, TB_EVDEV_KEY_COUNT, code));
    }
    for (uint32_t code = 0; code < TB_EVDEV_ABS_COUNT; code++)
    {
        if (tb_evdev_has_axis(device, code))
        {
            tb_evdev_joystick_axis(device, joystick, code, values[code], state);
        }
    }
}

tb_gamepad_guid tb_evdev_guid(const tb_evdev_device *device, const char *name)
{
    uint16_t version = 0;

    TB_ASSERT(device != NULL);
    version = device->version;
    if (device->vendor == TB_EVDEV_VENDOR_MICROSOFT &&
        device->product == TB_EVDEV_XBOX_ONE_S_BLUETOOTH &&
        version == TB_EVDEV_XBOX_ONE_S_NEW_VERSION &&
        tb_evdev_has_key(device, TB_EVDEV_BTN_TRIGGER_HAPPY1))
    {
        version = TB_EVDEV_XBOX_ONE_S_OLD_VERSION;
    }
    if (device->vendor == TB_EVDEV_VENDOR_ATARI &&
        (device->product == TB_EVDEV_ATARI_CLASSIC || device->product == TB_EVDEV_ATARI_MODERN))
    {
        version = 0;
    }
    return tb_gamepad_guid_make(device->bus, device->vendor, device->product, version, name);
}

static bool tb_evdev_sony_or_nintendo(const tb_evdev_device *device)
{
    return device->vendor == TB_EVDEV_VENDOR_SONY || device->vendor == TB_EVDEV_VENDOR_NINTENDO;
}

bool tb_evdev_rules_first(const tb_evdev_device *device)
{
    TB_ASSERT(device != NULL);
    return tb_evdev_sony_or_nintendo(device) &&
           (device->version & TB_EVDEV_VERSION_KERNEL_DRIVER) != 0;
}

bool tb_evdev_any_version(const tb_evdev_device *device)
{
    TB_ASSERT(device != NULL);
    return !tb_evdev_sony_or_nintendo(device);
}
