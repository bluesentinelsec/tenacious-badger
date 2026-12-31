/* What evdev devices' codes mean in the standard layout, fed as the
 * kernel's events, for the drivers whose devices a Linux player and the
 * Steam Deck have: xpad (and Steam's virtual pads, which are made like it),
 * hid-playstation, hid-nintendo, hid-steam, and a generic HID pad; by the
 * engine's rules, and as joysticks read through the lines of SDL's
 * database. Both are standard C, so they are tested on every platform. */
#include "platform/linux/gamepad_evdev.h"

#include "badger/str.h"

#include "badger/test.h"

#include <stddef.h>

static void set_bit(uint8_t *bits, uint32_t code)
{
    bits[code / 8u] = (uint8_t)(bits[code / 8u] | (1u << (code % 8u)));
}

static void add_keys(tb_evdev_device *device, const uint32_t *codes, size_t count)
{
    for (size_t index = 0; index < count; index++)
    {
        set_bit(device->keys, codes[index]);
    }
}

static void add_axis(tb_evdev_device *device, uint32_t code, int32_t minimum, int32_t maximum)
{
    set_bit(device->axes, code);
    device->minimum[code] = minimum;
    device->maximum[code] = maximum;
}

static const uint32_t common_keys[] = {
    TB_EVDEV_BTN_SOUTH, TB_EVDEV_BTN_EAST,   TB_EVDEV_BTN_NORTH,  TB_EVDEV_BTN_WEST,
    TB_EVDEV_BTN_TL,    TB_EVDEV_BTN_TR,     TB_EVDEV_BTN_SELECT, TB_EVDEV_BTN_START,
    TB_EVDEV_BTN_MODE,  TB_EVDEV_BTN_THUMBL, TB_EVDEV_BTN_THUMBR,
};

/* An Xbox pad on xpad: sticks on X, Y, RX and RY from -32768 to 32767,
 * triggers on Z and RZ from 0 to 1023, the d-pad a hat. */
static tb_evdev_device xpad(void)
{
    tb_evdev_device device = {.vendor = 0x045e, .product = 0x0b12};

    add_keys(&device, common_keys, TB_TEST_COUNT_OF(common_keys));
    add_axis(&device, TB_EVDEV_ABS_X, -32768, 32767);
    add_axis(&device, TB_EVDEV_ABS_Y, -32768, 32767);
    add_axis(&device, TB_EVDEV_ABS_RX, -32768, 32767);
    add_axis(&device, TB_EVDEV_ABS_RY, -32768, 32767);
    add_axis(&device, TB_EVDEV_ABS_Z, 0, 1023);
    add_axis(&device, TB_EVDEV_ABS_RZ, 0, 1023);
    add_axis(&device, TB_EVDEV_ABS_HAT0X, -1, 1);
    add_axis(&device, TB_EVDEV_ABS_HAT0Y, -1, 1);
    set_bit(device.effects, TB_EVDEV_FF_RUMBLE);
    return device;
}

static void press(const tb_evdev_device *device, const tb_evdev_layout *layout, uint32_t code,
                  tb_gamepad_state *state)
{
    tb_evdev_apply(device, layout, TB_EVDEV_EV_KEY, code, 1, state);
}

static void move(const tb_evdev_device *device, const tb_evdev_layout *layout, uint32_t code,
                 int32_t value, tb_gamepad_state *state)
{
    tb_evdev_apply(device, layout, TB_EVDEV_EV_ABS, code, value, state);
}

TB_TEST(platform_gamepad_evdev, gamepads_are_told_from_other_devices)
{
    tb_evdev_device device = xpad();
    tb_evdev_device keyboard = TB_ZERO;
    tb_evdev_device joystick = TB_ZERO;
    const uint32_t trigger = 0x120u; /* BTN_TRIGGER, a joystick's. */

    TB_TEST_EXPECT(tb_evdev_is_gamepad(&device));
    TB_TEST_EXPECT(tb_evdev_can_rumble(&device));
    set_bit(keyboard.keys, 30u); /* KEY_A */
    TB_TEST_EXPECT(!tb_evdev_is_gamepad(&keyboard));
    add_keys(&joystick, &trigger, 1);
    add_axis(&joystick, TB_EVDEV_ABS_X, 0, 1023);
    add_axis(&joystick, TB_EVDEV_ABS_Y, 0, 1023);
    TB_TEST_EXPECT(!tb_evdev_is_gamepad(&joystick));
    TB_TEST_EXPECT(!tb_evdev_can_rumble(&joystick));
    /* A gamepad without a stick, as a touchpad's buttons. */
    device = TB_LITERAL(tb_evdev_device) TB_ZERO;
    add_keys(&device, common_keys, TB_TEST_COUNT_OF(common_keys));
    TB_TEST_EXPECT(!tb_evdev_is_gamepad(&device));
    TB_TEST_EXPECT(!tb_evdev_has(device.keys, TB_EVDEV_KEY_COUNT, TB_EVDEV_KEY_COUNT));
}

/* xpad reports the Xbox labels: BTN_X (0x133) is the left button and BTN_Y
 * (0x134) the top. The guide button is never a button of the layout. */
TB_TEST(platform_gamepad_evdev, xpad_buttons_are_by_label)
{
    const tb_evdev_device device = xpad();
    tb_evdev_layout layout = TB_ZERO;
    tb_gamepad_state state = {.connected = true};
    static const struct
    {
        uint32_t code;
        tb_gamepad_button button;
    } rows[] = {
        {TB_EVDEV_BTN_SOUTH, TB_GAMEPAD_BUTTON_SOUTH},
        {TB_EVDEV_BTN_EAST, TB_GAMEPAD_BUTTON_EAST},
        {TB_EVDEV_BTN_NORTH, TB_GAMEPAD_BUTTON_WEST},
        {TB_EVDEV_BTN_WEST, TB_GAMEPAD_BUTTON_NORTH},
        {TB_EVDEV_BTN_TL, TB_GAMEPAD_BUTTON_LEFT_SHOULDER},
        {TB_EVDEV_BTN_TR, TB_GAMEPAD_BUTTON_RIGHT_SHOULDER},
        {TB_EVDEV_BTN_SELECT, TB_GAMEPAD_BUTTON_BACK},
        {TB_EVDEV_BTN_START, TB_GAMEPAD_BUTTON_START},
        {TB_EVDEV_BTN_THUMBL, TB_GAMEPAD_BUTTON_LEFT_STICK},
        {TB_EVDEV_BTN_THUMBR, TB_GAMEPAD_BUTTON_RIGHT_STICK},
        {TB_EVDEV_BTN_TRIGGER_HAPPY5, TB_GAMEPAD_BUTTON_RIGHT_PADDLE_1},
        {TB_EVDEV_BTN_TRIGGER_HAPPY6, TB_GAMEPAD_BUTTON_RIGHT_PADDLE_2},
        {TB_EVDEV_BTN_TRIGGER_HAPPY7, TB_GAMEPAD_BUTTON_LEFT_PADDLE_1},
        {TB_EVDEV_BTN_TRIGGER_HAPPY8, TB_GAMEPAD_BUTTON_LEFT_PADDLE_2},
    };

    tb_evdev_layout_make(&device, &layout);
    TB_TEST_EXPECT(!layout.positional_faces);
    for (size_t index = 0; index < TB_TEST_COUNT_OF(rows); index++)
    {
        TB_TEST_CONTEXT("code 0x%x", (unsigned)rows[index].code);
        state.buttons = 0;
        press(&device, &layout, rows[index].code, &state);
        TB_TEST_EXPECT_HEX(state.buttons, ==, (uint32_t)(1u << (unsigned)rows[index].button));
        tb_evdev_apply(&device, &layout, TB_EVDEV_EV_KEY, rows[index].code, 0, &state);
        TB_TEST_EXPECT_HEX(state.buttons, ==, 0);
    }
    press(&device, &layout, TB_EVDEV_BTN_MODE, &state);
    press(&device, &layout, 167u, &state); /* KEY_RECORD: the share button. */
    TB_TEST_EXPECT_HEX(state.buttons, ==, 0);
    /* Synchronization and other types change nothing. */
    tb_evdev_apply(&device, &layout, TB_EVDEV_EV_SYN, TB_EVDEV_SYN_REPORT, 0, &state);
    tb_evdev_apply(&device, &layout, TB_EVDEV_EV_FF, 0, 1, &state);
    TB_TEST_EXPECT_HEX(state.buttons, ==, 0);
}

/* Sticks scale to -1 to 1 with up positive, though evdev's Y is down
 * positive; triggers to 0 to 1; the hat is the d-pad. */
TB_TEST(platform_gamepad_evdev, xpad_axes_scale_to_the_standard_ranges)
{
    const tb_evdev_device device = xpad();
    tb_evdev_layout layout = TB_ZERO;
    tb_gamepad_state state = {.connected = true};

    tb_evdev_layout_make(&device, &layout);
    move(&device, &layout, TB_EVDEV_ABS_X, 32767, &state);
    move(&device, &layout, TB_EVDEV_ABS_Y, -32768, &state);
    move(&device, &layout, TB_EVDEV_ABS_RX, -32768, &state);
    move(&device, &layout, TB_EVDEV_ABS_RY, 16384, &state);
    move(&device, &layout, TB_EVDEV_ABS_Z, 1023, &state);
    move(&device, &layout, TB_EVDEV_ABS_RZ, 0, &state);
    TB_TEST_EXPECT_FLOAT(state.axes[TB_GAMEPAD_AXIS_LEFT_X], ==, 1.0f);
    TB_TEST_EXPECT_FLOAT(state.axes[TB_GAMEPAD_AXIS_LEFT_Y], ==, 1.0f);
    TB_TEST_EXPECT_FLOAT(state.axes[TB_GAMEPAD_AXIS_RIGHT_X], ==, -1.0f);
    TB_TEST_EXPECT_FLOAT_NEAR(state.axes[TB_GAMEPAD_AXIS_RIGHT_Y], -0.5f, 1e-4f);
    TB_TEST_EXPECT_FLOAT(state.axes[TB_GAMEPAD_AXIS_LEFT_TRIGGER], ==, 1.0f);
    TB_TEST_EXPECT_FLOAT(state.axes[TB_GAMEPAD_AXIS_RIGHT_TRIGGER], ==, 0.0f);

    move(&device, &layout, TB_EVDEV_ABS_HAT0X, -1, &state);
    move(&device, &layout, TB_EVDEV_ABS_HAT0Y, -1, &state);
    TB_TEST_EXPECT_HEX(state.buttons, ==,
                       (1u << TB_GAMEPAD_BUTTON_DPAD_LEFT) | (1u << TB_GAMEPAD_BUTTON_DPAD_UP));
    move(&device, &layout, TB_EVDEV_ABS_HAT0X, 1, &state);
    move(&device, &layout, TB_EVDEV_ABS_HAT0Y, 1, &state);
    TB_TEST_EXPECT_HEX(state.buttons, ==,
                       (1u << TB_GAMEPAD_BUTTON_DPAD_RIGHT) | (1u << TB_GAMEPAD_BUTTON_DPAD_DOWN));
    move(&device, &layout, TB_EVDEV_ABS_HAT0X, 0, &state);
    move(&device, &layout, TB_EVDEV_ABS_HAT0Y, 0, &state);
    TB_TEST_EXPECT_HEX(state.buttons, ==, 0);
    /* An axis the layout does not use, and one past the kernel's. */
    move(&device, &layout, TB_EVDEV_ABS_GAS, 99, &state);
    move(&device, &layout, TB_EVDEV_ABS_COUNT, 99, &state);
    TB_TEST_EXPECT_HEX(state.buttons, ==, 0);
}

/* A DualSense on hid-playstation names the face buttons by place: BTN_NORTH
 * the triangle, BTN_WEST the square. Its sticks go from 0 to 255. */
TB_TEST(platform_gamepad_evdev, playstation_buttons_are_by_place)
{
    tb_evdev_device device = {.vendor = TB_EVDEV_VENDOR_SONY, .product = 0x0ce6};
    tb_evdev_layout layout = TB_ZERO;
    tb_gamepad_state state = {.connected = true};
    const uint32_t digital[] = {TB_EVDEV_BTN_TL2, TB_EVDEV_BTN_TR2};

    add_keys(&device, common_keys, TB_TEST_COUNT_OF(common_keys));
    add_keys(&device, digital, 2);
    add_axis(&device, TB_EVDEV_ABS_X, 0, 255);
    add_axis(&device, TB_EVDEV_ABS_Y, 0, 255);
    add_axis(&device, TB_EVDEV_ABS_RX, 0, 255);
    add_axis(&device, TB_EVDEV_ABS_RY, 0, 255);
    add_axis(&device, TB_EVDEV_ABS_Z, 0, 255);
    add_axis(&device, TB_EVDEV_ABS_RZ, 0, 255);
    tb_evdev_layout_make(&device, &layout);
    TB_TEST_EXPECT(layout.positional_faces);
    TB_TEST_EXPECT(!layout.digital_triggers);
    press(&device, &layout, TB_EVDEV_BTN_NORTH, &state);
    TB_TEST_EXPECT_HEX(state.buttons, ==, 1u << TB_GAMEPAD_BUTTON_NORTH);
    press(&device, &layout, TB_EVDEV_BTN_WEST, &state);
    TB_TEST_EXPECT(tb_gamepad_button_down(&state, TB_GAMEPAD_BUTTON_WEST));
    /* With analog triggers, the digital ones are not buttons. */
    press(&device, &layout, TB_EVDEV_BTN_TL2, &state);
    TB_TEST_EXPECT_FLOAT(state.axes[TB_GAMEPAD_AXIS_LEFT_TRIGGER], ==, 0.0f);
    TB_TEST_EXPECT_HEX(state.buttons, ==,
                       (1u << TB_GAMEPAD_BUTTON_NORTH) | (1u << TB_GAMEPAD_BUTTON_WEST));
    move(&device, &layout, TB_EVDEV_ABS_Y, 128, &state);
    TB_TEST_EXPECT_FLOAT(state.axes[TB_GAMEPAD_AXIS_LEFT_Y], ==, 0.0f);
}

/* A DualSense as hid-playstation makes it (Linux 5.12 and later): the
 * kernel's codes for each of its buttons, sticks and triggers from 0 to
 * 255, the d-pad a hat, and FF_RUMBLE. The Edge (from Linux 6.2) is the
 * same, and from Linux 7.2 adds its Fn buttons and back buttons as
 * BTN_TRIGGER_HAPPY1 to 4. */
static tb_evdev_device dualsense(uint16_t product)
{
    tb_evdev_device device = {.vendor = TB_EVDEV_VENDOR_SONY, .product = product};
    const uint32_t triggers[] = {TB_EVDEV_BTN_TL2, TB_EVDEV_BTN_TR2};
    const uint32_t edge[] = {TB_EVDEV_BTN_TRIGGER_HAPPY1, TB_EVDEV_BTN_TRIGGER_HAPPY2,
                             TB_EVDEV_BTN_TRIGGER_HAPPY3, TB_EVDEV_BTN_TRIGGER_HAPPY4};

    add_keys(&device, common_keys, TB_TEST_COUNT_OF(common_keys));
    add_keys(&device, triggers, TB_TEST_COUNT_OF(triggers));
    if (product == TB_EVDEV_DUALSENSE_EDGE)
    {
        add_keys(&device, edge, TB_TEST_COUNT_OF(edge));
    }
    add_axis(&device, TB_EVDEV_ABS_X, 0, 255);
    add_axis(&device, TB_EVDEV_ABS_Y, 0, 255);
    add_axis(&device, TB_EVDEV_ABS_Z, 0, 255);
    add_axis(&device, TB_EVDEV_ABS_RX, 0, 255);
    add_axis(&device, TB_EVDEV_ABS_RY, 0, 255);
    add_axis(&device, TB_EVDEV_ABS_RZ, 0, 255);
    add_axis(&device, TB_EVDEV_ABS_HAT0X, -1, 1);
    add_axis(&device, TB_EVDEV_ABS_HAT0Y, -1, 1);
    set_bit(device.effects, TB_EVDEV_FF_RUMBLE);
    return device;
}

/* Every DualSense button by place: Cross south, Circle east, Square west,
 * Triangle north, Create back and Options start; L2 and R2 are their
 * analog axes, and the PS button (BTN_MODE) is not read. The Edge's back
 * buttons are the upper paddles, its Fn buttons not read; on a DualSense
 * the same codes are nothing. */
TB_TEST(platform_gamepad_evdev, dualsense_and_edge_by_place)
{
    static const struct
    {
        uint32_t code;
        uint32_t buttons;
    } rows[] = {
        {TB_EVDEV_BTN_SOUTH, 1u << TB_GAMEPAD_BUTTON_SOUTH}, /* Cross */
        {TB_EVDEV_BTN_EAST, 1u << TB_GAMEPAD_BUTTON_EAST},   /* Circle */
        {TB_EVDEV_BTN_WEST, 1u << TB_GAMEPAD_BUTTON_WEST},   /* Square */
        {TB_EVDEV_BTN_NORTH, 1u << TB_GAMEPAD_BUTTON_NORTH}, /* Triangle */
        {TB_EVDEV_BTN_TL, 1u << TB_GAMEPAD_BUTTON_LEFT_SHOULDER},
        {TB_EVDEV_BTN_TR, 1u << TB_GAMEPAD_BUTTON_RIGHT_SHOULDER},
        {TB_EVDEV_BTN_TL2, 0},
        {TB_EVDEV_BTN_TR2, 0},
        {TB_EVDEV_BTN_SELECT, 1u << TB_GAMEPAD_BUTTON_BACK}, /* Create */
        {TB_EVDEV_BTN_START, 1u << TB_GAMEPAD_BUTTON_START}, /* Options */
        {TB_EVDEV_BTN_THUMBL, 1u << TB_GAMEPAD_BUTTON_LEFT_STICK},
        {TB_EVDEV_BTN_THUMBR, 1u << TB_GAMEPAD_BUTTON_RIGHT_STICK},
        {TB_EVDEV_BTN_MODE, 0}, /* PS */
        {TB_EVDEV_BTN_TRIGGER_HAPPY1, 0},
        {TB_EVDEV_BTN_TRIGGER_HAPPY2, 0},
    };
    const uint16_t products[] = {0x0ce6, TB_EVDEV_DUALSENSE_EDGE};

    for (size_t pad = 0; pad < TB_TEST_COUNT_OF(products); pad++)
    {
        const tb_evdev_device device = dualsense(products[pad]);
        tb_evdev_layout layout = TB_ZERO;
        tb_gamepad_state state = {.connected = true};
        const bool edge = products[pad] == TB_EVDEV_DUALSENSE_EDGE;
        tb_evdev_layout_make(&device, &layout);
        TB_TEST_EXPECT(tb_evdev_is_gamepad(&device));
        TB_TEST_EXPECT(tb_evdev_can_rumble(&device));
        TB_TEST_EXPECT(layout.positional_faces);
        TB_TEST_EXPECT(layout.hat_dpad);
        TB_TEST_EXPECT(!layout.happy_dpad);
        TB_TEST_EXPECT(layout.edge_paddles == edge);
        for (size_t index = 0; index < TB_TEST_COUNT_OF(rows); index++)
        {
            TB_TEST_CONTEXT("product 0x%04x, code 0x%x", (unsigned)products[pad],
                            (unsigned)rows[index].code);
            state.buttons = 0;
            press(&device, &layout, rows[index].code, &state);
            TB_TEST_EXPECT_HEX(state.buttons, ==, rows[index].buttons);
        }
        state.buttons = 0;
        press(&device, &layout, TB_EVDEV_BTN_TRIGGER_HAPPY3, &state);
        press(&device, &layout, TB_EVDEV_BTN_TRIGGER_HAPPY4, &state);
        TB_TEST_EXPECT_HEX(state.buttons, ==,
                           edge ? (1u << TB_GAMEPAD_BUTTON_LEFT_PADDLE_1) |
                                      (1u << TB_GAMEPAD_BUTTON_RIGHT_PADDLE_1)
                                : 0u);
        /* The sticks, up positive, and the analog triggers. */
        move(&device, &layout, TB_EVDEV_ABS_Y, 0, &state);
        move(&device, &layout, TB_EVDEV_ABS_RX, 255, &state);
        move(&device, &layout, TB_EVDEV_ABS_Z, 255, &state);
        move(&device, &layout, TB_EVDEV_ABS_RZ, 0, &state);
        move(&device, &layout, TB_EVDEV_ABS_HAT0Y, -1, &state);
        TB_TEST_EXPECT_FLOAT_NEAR(state.axes[TB_GAMEPAD_AXIS_LEFT_Y], 1.0f, 0.001f);
        TB_TEST_EXPECT_FLOAT_NEAR(state.axes[TB_GAMEPAD_AXIS_RIGHT_X], 1.0f, 0.001f);
        TB_TEST_EXPECT_FLOAT_NEAR(state.axes[TB_GAMEPAD_AXIS_LEFT_TRIGGER], 1.0f, 0.001f);
        TB_TEST_EXPECT_FLOAT(state.axes[TB_GAMEPAD_AXIS_RIGHT_TRIGGER], ==, 0.0f);
        TB_TEST_EXPECT(tb_gamepad_button_down(&state, TB_GAMEPAD_BUTTON_DPAD_UP));
    }
}

/* hid-playstation's other two devices of a DualSense are not gamepads: its
 * touchpad, whose only key is BTN_LEFT, and its motion sensors, which have
 * no keys. */
TB_TEST(platform_gamepad_evdev, dualsense_touchpad_and_motion_are_not_gamepads)
{
    tb_evdev_device touchpad = {.vendor = TB_EVDEV_VENDOR_SONY, .product = 0x0ce6};
    tb_evdev_device motion = {.vendor = TB_EVDEV_VENDOR_SONY, .product = 0x0ce6};
    const uint32_t left = 0x110u; /* BTN_LEFT */

    add_keys(&touchpad, &left, 1);
    add_axis(&touchpad, TB_EVDEV_ABS_X, 0, 1919);
    add_axis(&touchpad, TB_EVDEV_ABS_Y, 0, 1079);
    add_axis(&motion, TB_EVDEV_ABS_X, -32768, 32767);
    add_axis(&motion, TB_EVDEV_ABS_Y, -32768, 32767);
    add_axis(&motion, TB_EVDEV_ABS_Z, -32768, 32767);
    TB_TEST_EXPECT(!tb_evdev_is_gamepad(&touchpad));
    TB_TEST_EXPECT(!tb_evdev_is_gamepad(&motion));
}

/* A Switch Pro pad on hid-nintendo: by place, digital triggers, the d-pad
 * as buttons. */
TB_TEST(platform_gamepad_evdev, nintendo_triggers_are_digital)
{
    tb_evdev_device device = {.vendor = TB_EVDEV_VENDOR_NINTENDO, .product = 0x2009};
    tb_evdev_layout layout = TB_ZERO;
    tb_gamepad_state state = {.connected = true};
    const uint32_t extra[] = {TB_EVDEV_BTN_TL2,       TB_EVDEV_BTN_TR2,
                              TB_EVDEV_BTN_DPAD_UP,   TB_EVDEV_BTN_DPAD_DOWN,
                              TB_EVDEV_BTN_DPAD_LEFT, TB_EVDEV_BTN_DPAD_RIGHT};

    add_keys(&device, common_keys, TB_TEST_COUNT_OF(common_keys));
    add_keys(&device, extra, TB_TEST_COUNT_OF(extra));
    add_axis(&device, TB_EVDEV_ABS_X, -32767, 32767);
    add_axis(&device, TB_EVDEV_ABS_Y, -32767, 32767);
    add_axis(&device, TB_EVDEV_ABS_RX, -32767, 32767);
    add_axis(&device, TB_EVDEV_ABS_RY, -32767, 32767);
    tb_evdev_layout_make(&device, &layout);
    TB_TEST_EXPECT(layout.digital_triggers);
    TB_TEST_EXPECT(!layout.hat_dpad);
    TB_TEST_EXPECT_UINT(layout.axes[TB_GAMEPAD_AXIS_LEFT_TRIGGER], ==, TB_EVDEV_NO_AXIS);
    press(&device, &layout, TB_EVDEV_BTN_TR2, &state);
    TB_TEST_EXPECT_FLOAT(state.axes[TB_GAMEPAD_AXIS_RIGHT_TRIGGER], ==, 1.0f);
    press(&device, &layout, TB_EVDEV_BTN_TL2, &state);
    TB_TEST_EXPECT_FLOAT(state.axes[TB_GAMEPAD_AXIS_LEFT_TRIGGER], ==, 1.0f);
    tb_evdev_apply(&device, &layout, TB_EVDEV_EV_KEY, TB_EVDEV_BTN_TL2, 0, &state);
    TB_TEST_EXPECT_FLOAT(state.axes[TB_GAMEPAD_AXIS_LEFT_TRIGGER], ==, 0.0f);
    press(&device, &layout, TB_EVDEV_BTN_DPAD_UP, &state);
    press(&device, &layout, TB_EVDEV_BTN_DPAD_DOWN, &state);
    press(&device, &layout, TB_EVDEV_BTN_DPAD_LEFT, &state);
    press(&device, &layout, TB_EVDEV_BTN_DPAD_RIGHT, &state);
    TB_TEST_EXPECT_HEX(state.buttons, ==,
                       (1u << TB_GAMEPAD_BUTTON_DPAD_UP) | (1u << TB_GAMEPAD_BUTTON_DPAD_DOWN) |
                           (1u << TB_GAMEPAD_BUTTON_DPAD_LEFT) |
                           (1u << TB_GAMEPAD_BUTTON_DPAD_RIGHT));
}

/* A Switch 2 Pro Controller on Linux 7.4's hid-nintendo, which names A
 * and B by label: A, the right button, is BTN_SOUTH, and B, the bottom
 * one, BTN_EAST. They are read by place, as every other button is; GL and
 * GR are the upper paddles, digital ZL and ZR the triggers, and Home
 * (BTN_MODE), Capture (KEY_RECORD) and C (BTN_C) are not read. */
TB_TEST(platform_gamepad_evdev, switch2_pro_faces_by_place)
{
    tb_evdev_device device = {.vendor = TB_EVDEV_VENDOR_NINTENDO, .product = TB_EVDEV_SWITCH2_PRO};
    tb_evdev_layout layout = TB_ZERO;
    tb_gamepad_state state = {.connected = true};
    const uint32_t key_record = 0xa7u;
    const uint32_t btn_c = 0x132u;
    const uint32_t extra[] = {TB_EVDEV_BTN_TL2,   TB_EVDEV_BTN_TR2, TB_EVDEV_BTN_GRIPL,
                              TB_EVDEV_BTN_GRIPR, key_record,       btn_c};
    static const struct
    {
        uint32_t code;
        tb_gamepad_button button;
    } rows[] = {
        {TB_EVDEV_BTN_SOUTH, TB_GAMEPAD_BUTTON_EAST},  /* A */
        {TB_EVDEV_BTN_EAST, TB_GAMEPAD_BUTTON_SOUTH},  /* B */
        {TB_EVDEV_BTN_NORTH, TB_GAMEPAD_BUTTON_NORTH}, /* X */
        {TB_EVDEV_BTN_WEST, TB_GAMEPAD_BUTTON_WEST},   /* Y */
        {TB_EVDEV_BTN_GRIPL, TB_GAMEPAD_BUTTON_LEFT_PADDLE_1},
        {TB_EVDEV_BTN_GRIPR, TB_GAMEPAD_BUTTON_RIGHT_PADDLE_1},
    };

    add_keys(&device, common_keys, TB_TEST_COUNT_OF(common_keys));
    add_keys(&device, extra, TB_TEST_COUNT_OF(extra));
    add_axis(&device, TB_EVDEV_ABS_X, -32768, 32767);
    add_axis(&device, TB_EVDEV_ABS_Y, -32768, 32767);
    add_axis(&device, TB_EVDEV_ABS_RX, -32768, 32767);
    add_axis(&device, TB_EVDEV_ABS_RY, -32768, 32767);
    add_axis(&device, TB_EVDEV_ABS_HAT0X, -1, 1);
    add_axis(&device, TB_EVDEV_ABS_HAT0Y, -1, 1);
    tb_evdev_layout_make(&device, &layout);
    TB_TEST_EXPECT(tb_evdev_is_gamepad(&device));
    TB_TEST_EXPECT(layout.positional_faces);
    TB_TEST_EXPECT(layout.swapped_south_east);
    TB_TEST_EXPECT(layout.digital_triggers);
    for (size_t index = 0; index < TB_TEST_COUNT_OF(rows); index++)
    {
        TB_TEST_CONTEXT("code 0x%x", (unsigned)rows[index].code);
        state = TB_LITERAL(tb_gamepad_state){.connected = true};
        press(&device, &layout, rows[index].code, &state);
        TB_TEST_EXPECT_HEX(state.buttons, ==, (uint32_t)(1u << (unsigned)rows[index].button));
    }
    state = TB_LITERAL(tb_gamepad_state){.connected = true};
    press(&device, &layout, TB_EVDEV_BTN_MODE, &state);
    press(&device, &layout, key_record, &state);
    press(&device, &layout, btn_c, &state);
    TB_TEST_EXPECT_HEX(state.buttons, ==, 0);
    press(&device, &layout, TB_EVDEV_BTN_TR2, &state);
    TB_TEST_EXPECT_FLOAT(state.axes[TB_GAMEPAD_AXIS_RIGHT_TRIGGER], ==, 1.0f);

    /* The first Switch Pro pad's driver is by place already. */
    device.product = 0x2009;
    tb_evdev_layout_make(&device, &layout);
    TB_TEST_EXPECT(!layout.swapped_south_east);
    device.product = TB_EVDEV_SWITCH2_GAMECUBE;
    tb_evdev_layout_make(&device, &layout);
    TB_TEST_EXPECT(layout.swapped_south_east);
    device.product = TB_EVDEV_SWITCH2_JOYCON_LEFT;
    tb_evdev_layout_make(&device, &layout);
    TB_TEST_EXPECT(layout.swapped_south_east);
    device.product = TB_EVDEV_SWITCH2_JOYCON_RIGHT;
    tb_evdev_layout_make(&device, &layout);
    TB_TEST_EXPECT(layout.swapped_south_east);
    device.vendor = 0x045e;
    tb_evdev_layout_make(&device, &layout);
    TB_TEST_EXPECT(!layout.swapped_south_east);
}

/* The Steam Deck on hid-steam: triggers on HAT2Y and HAT2X, and its four
 * back buttons. */
TB_TEST(platform_gamepad_evdev, steam_deck_triggers_and_back_buttons)
{
    tb_evdev_device device = {.vendor = 0x28de, .product = 0x1205};
    tb_evdev_layout layout = TB_ZERO;
    tb_gamepad_state state = {.connected = true};
    const uint32_t grips[] = {TB_EVDEV_BTN_GRIPL, TB_EVDEV_BTN_GRIPR, TB_EVDEV_BTN_GRIPL2,
                              TB_EVDEV_BTN_GRIPR2};

    add_keys(&device, common_keys, TB_TEST_COUNT_OF(common_keys));
    add_keys(&device, grips, TB_TEST_COUNT_OF(grips));
    add_axis(&device, TB_EVDEV_ABS_X, -32767, 32767);
    add_axis(&device, TB_EVDEV_ABS_Y, -32767, 32767);
    add_axis(&device, TB_EVDEV_ABS_RX, -32767, 32767);
    add_axis(&device, TB_EVDEV_ABS_RY, -32767, 32767);
    add_axis(&device, TB_EVDEV_ABS_HAT2Y, 0, 32767);
    add_axis(&device, TB_EVDEV_ABS_HAT2X, 0, 32767);
    tb_evdev_layout_make(&device, &layout);
    move(&device, &layout, TB_EVDEV_ABS_HAT2Y, 32767, &state);
    move(&device, &layout, TB_EVDEV_ABS_HAT2X, 0, &state);
    TB_TEST_EXPECT_FLOAT(state.axes[TB_GAMEPAD_AXIS_LEFT_TRIGGER], ==, 1.0f);
    TB_TEST_EXPECT_FLOAT(state.axes[TB_GAMEPAD_AXIS_RIGHT_TRIGGER], ==, 0.0f);
    for (size_t index = 0; index < TB_TEST_COUNT_OF(grips); index++)
    {
        press(&device, &layout, grips[index], &state);
    }
    TB_TEST_EXPECT_HEX(
        state.buttons, ==,
        (1u << TB_GAMEPAD_BUTTON_LEFT_PADDLE_1) | (1u << TB_GAMEPAD_BUTTON_LEFT_PADDLE_2) |
            (1u << TB_GAMEPAD_BUTTON_RIGHT_PADDLE_1) | (1u << TB_GAMEPAD_BUTTON_RIGHT_PADDLE_2));
}

/* A generic HID pad: the right stick on Z and RZ, the triggers on BRAKE and
 * GAS. */
TB_TEST(platform_gamepad_evdev, generic_pads_put_the_right_stick_on_z)
{
    tb_evdev_device device = {.vendor = 0x0079, .product = 0x0006};
    tb_evdev_layout layout = TB_ZERO;
    tb_gamepad_state state = {.connected = true};

    add_keys(&device, common_keys, TB_TEST_COUNT_OF(common_keys));
    add_axis(&device, TB_EVDEV_ABS_X, 0, 255);
    add_axis(&device, TB_EVDEV_ABS_Y, 0, 255);
    add_axis(&device, TB_EVDEV_ABS_Z, 0, 255);
    add_axis(&device, TB_EVDEV_ABS_RZ, 0, 255);
    add_axis(&device, TB_EVDEV_ABS_BRAKE, 0, 255);
    add_axis(&device, TB_EVDEV_ABS_GAS, 0, 255);
    tb_evdev_layout_make(&device, &layout);
    TB_TEST_EXPECT_UINT(layout.axes[TB_GAMEPAD_AXIS_RIGHT_X], ==, TB_EVDEV_ABS_Z);
    TB_TEST_EXPECT_UINT(layout.axes[TB_GAMEPAD_AXIS_RIGHT_Y], ==, TB_EVDEV_ABS_RZ);
    TB_TEST_EXPECT_UINT(layout.axes[TB_GAMEPAD_AXIS_LEFT_TRIGGER], ==, TB_EVDEV_ABS_BRAKE);
    TB_TEST_EXPECT_UINT(layout.axes[TB_GAMEPAD_AXIS_RIGHT_TRIGGER], ==, TB_EVDEV_ABS_GAS);
    move(&device, &layout, TB_EVDEV_ABS_RZ, 0, &state);
    TB_TEST_EXPECT_FLOAT(state.axes[TB_GAMEPAD_AXIS_RIGHT_Y], ==, 1.0f);

    /* With neither, no right stick and no triggers. */
    device = TB_LITERAL(tb_evdev_device) TB_ZERO;
    add_keys(&device, common_keys, TB_TEST_COUNT_OF(common_keys));
    add_axis(&device, TB_EVDEV_ABS_X, 0, 255);
    add_axis(&device, TB_EVDEV_ABS_Y, 0, 255);
    tb_evdev_layout_make(&device, &layout);
    TB_TEST_EXPECT_UINT(layout.axes[TB_GAMEPAD_AXIS_RIGHT_X], ==, TB_EVDEV_NO_AXIS);
    TB_TEST_EXPECT_UINT(layout.axes[TB_GAMEPAD_AXIS_LEFT_TRIGGER], ==, TB_EVDEV_NO_AXIS);
    TB_TEST_EXPECT(!layout.digital_triggers);
}

/* xpad's pads that give the d-pad as buttons give it on the first four
 * BTN_TRIGGER_HAPPY codes: left, right, up, down. */
TB_TEST(platform_gamepad_evdev, xpad_dpad_as_buttons)
{
    tb_evdev_device device = {.vendor = 0x045e, .product = 0x028e};
    tb_evdev_layout layout = TB_ZERO;
    tb_gamepad_state state = {.connected = true};
    const uint32_t happy[] = {TB_EVDEV_BTN_TRIGGER_HAPPY1, TB_EVDEV_BTN_TRIGGER_HAPPY2,
                              TB_EVDEV_BTN_TRIGGER_HAPPY3, TB_EVDEV_BTN_TRIGGER_HAPPY4};
    const tb_gamepad_button buttons[] = {TB_GAMEPAD_BUTTON_DPAD_LEFT, TB_GAMEPAD_BUTTON_DPAD_RIGHT,
                                         TB_GAMEPAD_BUTTON_DPAD_UP, TB_GAMEPAD_BUTTON_DPAD_DOWN};

    add_keys(&device, common_keys, TB_TEST_COUNT_OF(common_keys));
    add_keys(&device, happy, TB_TEST_COUNT_OF(happy));
    add_axis(&device, TB_EVDEV_ABS_X, -32768, 32767);
    add_axis(&device, TB_EVDEV_ABS_Y, -32768, 32767);
    tb_evdev_layout_make(&device, &layout);
    TB_TEST_EXPECT(layout.happy_dpad);
    for (size_t index = 0; index < TB_TEST_COUNT_OF(happy); index++)
    {
        TB_TEST_CONTEXT("code 0x%x", (unsigned)happy[index]);
        state.buttons = 0;
        press(&device, &layout, happy[index], &state);
        TB_TEST_EXPECT_HEX(state.buttons, ==, (uint32_t)(1u << (unsigned)buttons[index]));
    }
}

/* After the device is opened, or its events were dropped, its whole state
 * comes from the keys down and the axes' values. */
TB_TEST(platform_gamepad_evdev, a_resync_reads_the_whole_state)
{
    const tb_evdev_device device = xpad();
    tb_evdev_layout layout = TB_ZERO;
    tb_gamepad_state state = {.buttons = 0xffffu};
    uint8_t keys_down[TB_EVDEV_KEY_COUNT / 8u] = {0};
    int32_t values[TB_EVDEV_ABS_COUNT] = {0};

    tb_evdev_layout_make(&device, &layout);
    set_bit(keys_down, TB_EVDEV_BTN_EAST);
    set_bit(keys_down, TB_EVDEV_BTN_MODE);
    values[TB_EVDEV_ABS_X] = -32768;
    values[TB_EVDEV_ABS_RZ] = 1023;
    values[TB_EVDEV_ABS_HAT0Y] = 1;
    tb_evdev_resync(&device, &layout, keys_down, values, &state);
    TB_TEST_EXPECT(state.connected);
    TB_TEST_EXPECT_HEX(state.buttons, ==,
                       (1u << TB_GAMEPAD_BUTTON_EAST) | (1u << TB_GAMEPAD_BUTTON_DPAD_DOWN));
    TB_TEST_EXPECT_FLOAT(state.axes[TB_GAMEPAD_AXIS_LEFT_X], ==, -1.0f);
    TB_TEST_EXPECT_FLOAT(state.axes[TB_GAMEPAD_AXIS_RIGHT_TRIGGER], ==, 1.0f);
}

/* ---------------------------------------------------------------------------
 * Devices as joysticks, for the mappings of SDL's database.
 * ------------------------------------------------------------------------- */

/* The database's lines of the two pads below, as it has them. */
#define XBOX_360_LINE                                                                              \
    "030000005e0400008e02000014010000,Xbox 360 Controller,a:b0,b:b1,back:b6,dpdown:h0.4,"          \
    "dpleft:h0.8,dpright:h0.2,dpup:h0.1,guide:b8,leftshoulder:b4,leftstick:b9,lefttrigger:a2,"     \
    "leftx:a0,lefty:a1,rightshoulder:b5,rightstick:b10,righttrigger:a5,rightx:a3,righty:a4,"       \
    "start:b7,x:b2,y:b3,platform:Linux,"
#define STEAM_DECK_LINE                                                                            \
    "03000000de2800000512000011010000,Valve Steam Deck,a:b3,b:b4,back:b11,dpdown:b17,"             \
    "dpleft:b18,dpright:b19,dpup:b16,guide:b13,leftshoulder:b7,leftstick:b14,lefttrigger:a9,"      \
    "leftx:a0,lefty:a1,misc1:b2,paddle1:b21,paddle2:b20,paddle3:b23,paddle4:b22,"                  \
    "rightshoulder:b8,rightstick:b15,righttrigger:a8,rightx:a2,righty:a3,start:b12,x:b5,y:b6,"     \
    "platform:Linux,"

/* A device read through a line of the database, as the backend reads it. */
typedef struct mapped_pad
{
    tb_evdev_device device;
    tb_evdev_joystick joystick;
    tb_gamepad_mapping mapping;
    tb_joystick_state raw;
} mapped_pad;

static void map_pad(mapped_pad *pad, const tb_evdev_device *device, const char *line)
{
    tb_gamepad_mapping_line parsed = TB_ZERO;

    *pad = TB_LITERAL(mapped_pad){.device = *device};
    tb_evdev_joystick_make(&pad->device, &pad->joystick);
    TB_TEST_REQUIRE(tb_gamepad_mapping_parse(line, tb_str_length(line), &parsed));
    pad->mapping = parsed.mapping;
}

static tb_gamepad_state mapped_state(const mapped_pad *pad)
{
    tb_gamepad_state state = {.connected = true};

    tb_gamepad_mapping_apply(&pad->mapping, &pad->raw, &state);
    return state;
}

static void mapped_key(mapped_pad *pad, uint32_t code, bool down)
{
    tb_evdev_joystick_apply(&pad->device, &pad->joystick, TB_EVDEV_EV_KEY, code, down ? 1 : 0,
                            &pad->raw);
}

static void mapped_axis(mapped_pad *pad, uint32_t code, int32_t value)
{
    tb_evdev_joystick_apply(&pad->device, &pad->joystick, TB_EVDEV_EV_ABS, code, value, &pad->raw);
}

/* SDL numbers a device's keys from BTN_JOYSTICK up, then those below it;
 * its axes in the order of their codes; and its d-pad as a hat. An Xbox
 * pad's line of the database names those numbers, and reads the pad as the
 * rules do. */
TB_TEST(platform_gamepad_evdev, an_xbox_pad_is_numbered_as_its_line_names_it)
{
    static const struct
    {
        uint32_t code;
        tb_gamepad_button button;
    } rows[] = {
        {TB_EVDEV_BTN_SOUTH, TB_GAMEPAD_BUTTON_SOUTH},
        {TB_EVDEV_BTN_EAST, TB_GAMEPAD_BUTTON_EAST},
        {TB_EVDEV_BTN_NORTH, TB_GAMEPAD_BUTTON_WEST}, /* BTN_X, xpad's label. */
        {TB_EVDEV_BTN_WEST, TB_GAMEPAD_BUTTON_NORTH},
        {TB_EVDEV_BTN_TL, TB_GAMEPAD_BUTTON_LEFT_SHOULDER},
        {TB_EVDEV_BTN_TR, TB_GAMEPAD_BUTTON_RIGHT_SHOULDER},
        {TB_EVDEV_BTN_SELECT, TB_GAMEPAD_BUTTON_BACK},
        {TB_EVDEV_BTN_START, TB_GAMEPAD_BUTTON_START},
        {TB_EVDEV_BTN_THUMBL, TB_GAMEPAD_BUTTON_LEFT_STICK},
        {TB_EVDEV_BTN_THUMBR, TB_GAMEPAD_BUTTON_RIGHT_STICK},
    };
    const tb_evdev_device device = xpad();
    mapped_pad pad = TB_ZERO;
    tb_gamepad_state state = {0};

    map_pad(&pad, &device, XBOX_360_LINE);
    TB_TEST_EXPECT_UINT(pad.joystick.buttons[TB_EVDEV_BTN_SOUTH], ==, 0);
    TB_TEST_EXPECT_UINT(pad.joystick.buttons[TB_EVDEV_BTN_THUMBR], ==, 10);
    TB_TEST_EXPECT_UINT(pad.joystick.buttons[TB_EVDEV_BTN_TL2], ==, TB_EVDEV_NO_INDEX);
    TB_TEST_EXPECT_UINT(pad.joystick.axes[TB_EVDEV_ABS_RZ], ==, 5);
    TB_TEST_EXPECT_UINT(pad.joystick.axes[TB_EVDEV_ABS_HAT0X], ==, TB_EVDEV_NO_INDEX);
    TB_TEST_EXPECT_UINT(pad.joystick.hats[0], ==, 0);
    TB_TEST_EXPECT_UINT(pad.joystick.hats[1], ==, TB_EVDEV_NO_INDEX);

    for (size_t index = 0; index < TB_TEST_COUNT_OF(rows); index++)
    {
        TB_TEST_CONTEXT("code 0x%x", (unsigned)rows[index].code);
        mapped_key(&pad, rows[index].code, true);
        TB_TEST_EXPECT_HEX(mapped_state(&pad).buttons, ==,
                           (uint32_t)(1u << (unsigned)rows[index].button));
        mapped_key(&pad, rows[index].code, false);
    }
    /* The guide button is the system's, whatever a line says. */
    mapped_key(&pad, TB_EVDEV_BTN_MODE, true);
    TB_TEST_EXPECT_HEX(mapped_state(&pad).buttons, ==, 0);

    mapped_axis(&pad, TB_EVDEV_ABS_Y, -32768);
    mapped_axis(&pad, TB_EVDEV_ABS_RX, 32767);
    mapped_axis(&pad, TB_EVDEV_ABS_Z, 0);
    mapped_axis(&pad, TB_EVDEV_ABS_RZ, 1023);
    mapped_axis(&pad, TB_EVDEV_ABS_HAT0X, -1);
    mapped_axis(&pad, TB_EVDEV_ABS_HAT0Y, 1);
    state = mapped_state(&pad);
    TB_TEST_EXPECT_FLOAT(state.axes[TB_GAMEPAD_AXIS_LEFT_Y], ==, 1.0f);
    TB_TEST_EXPECT_FLOAT(state.axes[TB_GAMEPAD_AXIS_RIGHT_X], ==, 1.0f);
    TB_TEST_EXPECT_FLOAT(state.axes[TB_GAMEPAD_AXIS_LEFT_TRIGGER], ==, 0.0f);
    TB_TEST_EXPECT_FLOAT(state.axes[TB_GAMEPAD_AXIS_RIGHT_TRIGGER], ==, 1.0f);
    TB_TEST_EXPECT_HEX(state.buttons, ==,
                       (1u << TB_GAMEPAD_BUTTON_DPAD_LEFT) | (1u << TB_GAMEPAD_BUTTON_DPAD_DOWN));
    mapped_axis(&pad, TB_EVDEV_ABS_HAT0X, 0);
    mapped_axis(&pad, TB_EVDEV_ABS_HAT0Y, 0);
    TB_TEST_EXPECT_HEX(mapped_state(&pad).buttons, ==, 0);
}

/* The Steam Deck's own controls on hid-steam: the pads' touches and the
 * quick-access button are joystick buttons, so its face buttons are not
 * the first; and its pads and triggers are on hat axes that are no hats,
 * which SDL numbers as axes after the sticks'. */
static tb_evdev_device steam_deck(void)
{
    static const uint32_t keys[] = {
        0x121u, /* BTN_THUMB: the left pad, touched. */
        0x122u, /* BTN_THUMB2: the right pad. */
        0x126u, /* BTN_BASE: the quick-access button. */
        TB_EVDEV_BTN_SOUTH,
        TB_EVDEV_BTN_EAST,
        TB_EVDEV_BTN_NORTH,
        TB_EVDEV_BTN_WEST,
        TB_EVDEV_BTN_TL,
        TB_EVDEV_BTN_TR,
        TB_EVDEV_BTN_TL2,
        TB_EVDEV_BTN_TR2,
        TB_EVDEV_BTN_SELECT,
        TB_EVDEV_BTN_START,
        TB_EVDEV_BTN_MODE,
        TB_EVDEV_BTN_THUMBL,
        TB_EVDEV_BTN_THUMBR,
        TB_EVDEV_BTN_DPAD_UP,
        TB_EVDEV_BTN_DPAD_DOWN,
        TB_EVDEV_BTN_DPAD_LEFT,
        TB_EVDEV_BTN_DPAD_RIGHT,
        TB_EVDEV_BTN_GRIPL,
        TB_EVDEV_BTN_GRIPR,
        TB_EVDEV_BTN_GRIPL2,
        TB_EVDEV_BTN_GRIPR2,
    };
    static const uint32_t sticks[] = {TB_EVDEV_ABS_X, TB_EVDEV_ABS_Y, TB_EVDEV_ABS_RX,
                                      TB_EVDEV_ABS_RY};
    tb_evdev_device device = {.bus = 3, .vendor = 0x28de, .product = 0x1205, .version = 0x0111};

    add_keys(&device, keys, TB_TEST_COUNT_OF(keys));
    for (size_t index = 0; index < TB_TEST_COUNT_OF(sticks); index++)
    {
        add_axis(&device, sticks[index], -32767, 32767);
    }
    /* The pads, and then the triggers: each with a resolution, as an
     * analog axis has and a d-pad's hat has not. */
    for (uint32_t code = TB_EVDEV_ABS_HAT0X; code <= TB_EVDEV_ABS_HAT0Y + 2u; code++)
    {
        add_axis(&device, code, -32767, 32767);
        device.fuzz[code] = 256;
        device.resolution[code] = 1638;
    }
    add_axis(&device, TB_EVDEV_ABS_HAT2X, 0, 32767);
    add_axis(&device, TB_EVDEV_ABS_HAT2Y, 0, 32767);
    device.resolution[TB_EVDEV_ABS_HAT2X] = 5461;
    device.resolution[TB_EVDEV_ABS_HAT2Y] = 5461;
    return device;
}

TB_TEST(platform_gamepad_evdev, the_steam_deck_is_numbered_as_its_line_names_it)
{
    const tb_evdev_device device = steam_deck();
    mapped_pad pad = TB_ZERO;
    tb_gamepad_state state = {0};

    map_pad(&pad, &device, STEAM_DECK_LINE);
    TB_TEST_EXPECT_UINT(pad.joystick.buttons[TB_EVDEV_BTN_SOUTH], ==, 3);
    TB_TEST_EXPECT_UINT(pad.joystick.buttons[TB_EVDEV_BTN_GRIPR2], ==, 23);
    for (size_t pair = 0; pair < TB_EVDEV_HAT_PAIRS; pair++)
    {
        TB_TEST_EXPECT_UINT(pad.joystick.hats[pair], ==, TB_EVDEV_NO_INDEX);
    }
    TB_TEST_EXPECT_UINT(pad.joystick.axes[TB_EVDEV_ABS_RY], ==, 3);
    TB_TEST_EXPECT_UINT(pad.joystick.axes[TB_EVDEV_ABS_HAT2X], ==, 8);
    TB_TEST_EXPECT_UINT(pad.joystick.axes[TB_EVDEV_ABS_HAT2Y], ==, 9);

    /* The triggers rest at their least, as the kernel reports them. */
    mapped_axis(&pad, TB_EVDEV_ABS_HAT2X, 0);
    mapped_axis(&pad, TB_EVDEV_ABS_HAT2Y, 0);
    mapped_key(&pad, TB_EVDEV_BTN_SOUTH, true);
    mapped_key(&pad, TB_EVDEV_BTN_NORTH, true); /* BTN_X, hid-steam's label. */
    mapped_key(&pad, TB_EVDEV_BTN_DPAD_UP, true);
    mapped_key(&pad, TB_EVDEV_BTN_GRIPL, true);  /* L4 */
    mapped_key(&pad, TB_EVDEV_BTN_GRIPR2, true); /* R5 */
    mapped_key(&pad, 0x126u, true);              /* Quick access: the system's. */
    state = mapped_state(&pad);
    TB_TEST_EXPECT_HEX(state.buttons, ==,
                       (1u << TB_GAMEPAD_BUTTON_SOUTH) | (1u << TB_GAMEPAD_BUTTON_WEST) |
                           (1u << TB_GAMEPAD_BUTTON_DPAD_UP) |
                           (1u << TB_GAMEPAD_BUTTON_LEFT_PADDLE_1) |
                           (1u << TB_GAMEPAD_BUTTON_RIGHT_PADDLE_2));
    TB_TEST_EXPECT_FLOAT(state.axes[TB_GAMEPAD_AXIS_LEFT_TRIGGER], ==, 0.0f);
    TB_TEST_EXPECT_FLOAT(state.axes[TB_GAMEPAD_AXIS_RIGHT_TRIGGER], ==, 0.0f);

    mapped_axis(&pad, TB_EVDEV_ABS_HAT2Y, 32767);
    mapped_axis(&pad, TB_EVDEV_ABS_RY, 32767);
    state = mapped_state(&pad);
    TB_TEST_EXPECT_FLOAT(state.axes[TB_GAMEPAD_AXIS_LEFT_TRIGGER], ==, 1.0f);
    TB_TEST_EXPECT_FLOAT(state.axes[TB_GAMEPAD_AXIS_RIGHT_TRIGGER], ==, 0.0f);
    TB_TEST_EXPECT_FLOAT(state.axes[TB_GAMEPAD_AXIS_RIGHT_Y], ==, -1.0f);
}

/* A generic HID pad has a joystick's buttons, numbered from the trigger,
 * and a d-pad on a hat whose range a driver made wider than -1 to 1: it is
 * a hat by having no fuzz, flat or resolution, and a third of the way to
 * an end is there. The rules do not know such a pad: its line reads it. */
TB_TEST(platform_gamepad_evdev, a_generic_pad_is_read_by_its_line_alone)
{
    static const char line[] =
        "03000000790000000600000010010000,Generic USB Joystick,a:b2,b:b1,x:b3,y:b0,back:b8,"
        "start:b9,dpup:h0.1,dpdown:h0.4,dpleft:h0.8,dpright:h0.2,leftx:a0,lefty:a1,rightx:a2,"
        "righty:a3,lefttrigger:b6,righttrigger:b7,platform:Linux,";
    tb_evdev_device device = {.bus = 3, .vendor = 0x0079, .product = 0x0006, .version = 0x0110};
    mapped_pad pad = TB_ZERO;
    tb_gamepad_state state = {0};

    for (uint32_t code = TB_EVDEV_BTN_TRIGGER; code < TB_EVDEV_BTN_TRIGGER + 12u; code++)
    {
        add_keys(&device, &code, 1);
    }
    add_axis(&device, TB_EVDEV_ABS_X, 0, 255);
    add_axis(&device, TB_EVDEV_ABS_Y, 0, 255);
    add_axis(&device, TB_EVDEV_ABS_Z, 0, 255);
    add_axis(&device, TB_EVDEV_ABS_RZ, 0, 255);
    add_axis(&device, TB_EVDEV_ABS_HAT0X, -127, 127);
    add_axis(&device, TB_EVDEV_ABS_HAT0Y, -127, 127);
    TB_TEST_EXPECT(tb_evdev_is_joystick(&device));
    TB_TEST_EXPECT(!tb_evdev_is_gamepad(&device));

    map_pad(&pad, &device, line);
    TB_TEST_EXPECT_UINT(pad.joystick.hats[0], ==, 0);
    TB_TEST_EXPECT_UINT(pad.joystick.axes[TB_EVDEV_ABS_RZ], ==, 3);
    mapped_axis(&pad, TB_EVDEV_ABS_X, 128);
    mapped_axis(&pad, TB_EVDEV_ABS_Y, 255);
    mapped_axis(&pad, TB_EVDEV_ABS_Z, 128);
    mapped_axis(&pad, TB_EVDEV_ABS_RZ, 128);
    mapped_key(&pad, TB_EVDEV_BTN_TRIGGER + 2u, true);
    mapped_key(&pad, TB_EVDEV_BTN_TRIGGER + 6u, true);
    mapped_axis(&pad, TB_EVDEV_ABS_HAT0Y, -127);
    mapped_axis(&pad, TB_EVDEV_ABS_HAT0X, 50);
    state = mapped_state(&pad);
    TB_TEST_EXPECT_HEX(state.buttons, ==,
                       (1u << TB_GAMEPAD_BUTTON_SOUTH) | (1u << TB_GAMEPAD_BUTTON_DPAD_UP) |
                           (1u << TB_GAMEPAD_BUTTON_DPAD_RIGHT));
    TB_TEST_EXPECT_FLOAT(state.axes[TB_GAMEPAD_AXIS_LEFT_X], ==, 0.0f);
    TB_TEST_EXPECT_FLOAT(state.axes[TB_GAMEPAD_AXIS_LEFT_Y], ==, -1.0f);
    TB_TEST_EXPECT_FLOAT(state.axes[TB_GAMEPAD_AXIS_LEFT_TRIGGER], ==, 1.0f);
    /* Less than a third of the way is the middle. */
    mapped_axis(&pad, TB_EVDEV_ABS_HAT0X, 30);
    mapped_axis(&pad, TB_EVDEV_ABS_HAT0Y, -30);
    TB_TEST_EXPECT_HEX(mapped_state(&pad).buttons, ==, 1u << TB_GAMEPAD_BUTTON_SOUTH);
}

/* A joystick's whole state comes from the keys down and the axes' values,
 * as a gamepad's does, after a device is opened or its events dropped. */
TB_TEST(platform_gamepad_evdev, a_joysticks_resync_reads_the_whole_state)
{
    const tb_evdev_device device = xpad();
    mapped_pad pad = TB_ZERO;
    uint8_t keys_down[TB_EVDEV_KEY_COUNT / 8u] = {0};
    int32_t values[TB_EVDEV_ABS_COUNT] = {0};
    tb_gamepad_state state = {0};

    map_pad(&pad, &device, XBOX_360_LINE);
    mapped_key(&pad, TB_EVDEV_BTN_SOUTH, true);
    set_bit(keys_down, TB_EVDEV_BTN_EAST);
    values[TB_EVDEV_ABS_X] = -32768;
    values[TB_EVDEV_ABS_RZ] = 1023;
    values[TB_EVDEV_ABS_HAT0Y] = 1;
    tb_evdev_joystick_resync(&pad.device, &pad.joystick, keys_down, values, &pad.raw);
    state = mapped_state(&pad);
    TB_TEST_EXPECT_HEX(state.buttons, ==,
                       (1u << TB_GAMEPAD_BUTTON_EAST) | (1u << TB_GAMEPAD_BUTTON_DPAD_DOWN));
    TB_TEST_EXPECT_FLOAT(state.axes[TB_GAMEPAD_AXIS_LEFT_X], ==, -1.0f);
    TB_TEST_EXPECT_FLOAT(state.axes[TB_GAMEPAD_AXIS_RIGHT_TRIGGER], ==, 1.0f);
    /* Events of other types, and codes past the last, change nothing. */
    tb_evdev_joystick_apply(&pad.device, &pad.joystick, TB_EVDEV_EV_SYN, 0, 0, &pad.raw);
    tb_evdev_joystick_apply(&pad.device, &pad.joystick, TB_EVDEV_EV_KEY, TB_EVDEV_KEY_COUNT, 1,
                            &pad.raw);
    tb_evdev_joystick_apply(&pad.device, &pad.joystick, TB_EVDEV_EV_ABS, TB_EVDEV_ABS_COUNT, 1,
                            &pad.raw);
    TB_TEST_EXPECT_HEX(mapped_state(&pad).buttons, ==, state.buttons);
}

/* A mapping names a device by its IDs, which a pad's other devices share:
 * a DualSense's touchpad and motion sensors have its vendor, product and
 * version. Only a joystick is a mapping's to read. */
TB_TEST(platform_gamepad_evdev, a_pads_other_devices_are_no_joysticks)
{
    static const uint32_t touchpad_keys[] = {0x110u /* BTN_LEFT */, 0x145u /* BTN_TOOL_FINGER */,
                                             0x14au /* BTN_TOUCH */};
    static const uint32_t stick_keys[] = {TB_EVDEV_BTN_TRIGGER, 0x121u};
    tb_evdev_device touchpad = {.bus = 3, .vendor = 0x054c, .product = 0x0ce6, .version = 0x8111};
    tb_evdev_device motion = touchpad;
    tb_evdev_device keyboard = TB_ZERO;
    tb_evdev_device flight_stick = TB_ZERO;
    tb_evdev_device wheel = TB_ZERO;
    const tb_evdev_device pad = xpad();

    add_keys(&touchpad, touchpad_keys, TB_TEST_COUNT_OF(touchpad_keys));
    add_axis(&touchpad, TB_EVDEV_ABS_X, 0, 1919);
    add_axis(&touchpad, TB_EVDEV_ABS_Y, 0, 1079);
    TB_TEST_EXPECT(!tb_evdev_is_joystick(&touchpad));

    /* Six axes and no key: an accelerometer and a gyroscope. */
    for (uint32_t code = TB_EVDEV_ABS_X; code <= TB_EVDEV_ABS_RZ; code++)
    {
        add_axis(&motion, code, -32768, 32767);
    }
    TB_TEST_EXPECT(!tb_evdev_is_joystick(&motion));

    set_bit(keyboard.keys, 30u); /* KEY_A */
    TB_TEST_EXPECT(!tb_evdev_is_joystick(&keyboard));

    /* A flight stick and a wheel are joysticks, and no gamepads: a line
     * that names one reads it. */
    add_keys(&flight_stick, stick_keys, TB_TEST_COUNT_OF(stick_keys));
    add_axis(&flight_stick, TB_EVDEV_ABS_X, 0, 1023);
    add_axis(&flight_stick, TB_EVDEV_ABS_Y, 0, 1023);
    TB_TEST_EXPECT(tb_evdev_is_joystick(&flight_stick));
    TB_TEST_EXPECT(!tb_evdev_is_gamepad(&flight_stick));
    set_bit(wheel.keys, 0x102u);
    add_axis(&wheel, TB_EVDEV_ABS_X, 0, 1023);
    add_axis(&wheel, TB_EVDEV_ABS_Y, 0, 1023);
    TB_TEST_EXPECT(!tb_evdev_is_joystick(&wheel));
    add_axis(&wheel, TB_EVDEV_ABS_GAS, 0, 255);
    TB_TEST_EXPECT(tb_evdev_is_joystick(&wheel));

    TB_TEST_EXPECT(tb_evdev_is_joystick(&pad));
}

/* A device's GUID is what SDL makes of its IDs and its driver's name, so
 * that it finds the line SDL would. Two pads' versions are put right as
 * SDL puts them. */
TB_TEST(platform_gamepad_evdev, a_devices_guid_is_sdls)
{
    tb_evdev_device device = xpad();
    char text[TB_GAMEPAD_GUID_CAPACITY] = {0};
    tb_gamepad_guid guid = {0};

    device.bus = 3;
    device.product = 0x028e;
    device.version = 0x0114;
    guid = tb_evdev_guid(&device, NULL);
    tb_gamepad_guid_text(&guid, text);
    TB_TEST_EXPECT_STRING(text, ==, "030000005e0400008e02000014010000");
    guid = tb_evdev_guid(&device, "Microsoft X-Box 360 pad");
    TB_TEST_EXPECT_UINT((unsigned)guid.bytes[2] | ((unsigned)guid.bytes[3] << 8u), ==,
                        tb_gamepad_name_crc("Microsoft X-Box 360 pad"));

    /* The Xbox One S pad over Bluetooth, whose newer firmware has a share
     * button and another version, is read by the older version's line. */
    device = TB_LITERAL(tb_evdev_device){
        .bus = 5, .vendor = 0x045e, .product = 0x0b05, .version = 0x0903};
    guid = tb_evdev_guid(&device, NULL);
    tb_gamepad_guid_text(&guid, text);
    TB_TEST_EXPECT_STRING(text, ==, "050000005e040000050b000003090000");
    set_bit(device.keys, TB_EVDEV_BTN_TRIGGER_HAPPY1);
    guid = tb_evdev_guid(&device, NULL);
    tb_gamepad_guid_text(&guid, text);
    TB_TEST_EXPECT_STRING(text, ==, "050000005e040000050b000002090000");

    /* The Atari VCS pads' version changes with their firmware. */
    device = TB_LITERAL(tb_evdev_device){
        .bus = 3, .vendor = 0x3250, .product = 0x1002, .version = 0x0321};
    guid = tb_evdev_guid(&device, NULL);
    tb_gamepad_guid_text(&guid, text);
    TB_TEST_EXPECT_STRING(text, ==, "03000000503200000210000000000000");
}

/* Sony's and Nintendo's kernel drivers mark the devices they make in the
 * version. The rules, written for those drivers, read such a device before
 * the database does; and no line of another version reads a pad of either
 * maker, since the version says whose numbering the device has. */
TB_TEST(platform_gamepad_evdev, the_rules_come_first_for_the_drivers_they_know)
{
    tb_evdev_device device = {.vendor = 0x054c, .product = 0x0df2, .version = 0x8111};

    TB_TEST_EXPECT(tb_evdev_rules_first(&device));
    TB_TEST_EXPECT(!tb_evdev_any_version(&device));
    device.version = 0x0111; /* The generic driver's. */
    TB_TEST_EXPECT(!tb_evdev_rules_first(&device));
    TB_TEST_EXPECT(!tb_evdev_any_version(&device));
    device = TB_LITERAL(tb_evdev_device){.vendor = 0x057e, .product = 0x2009, .version = 0x8111};
    TB_TEST_EXPECT(tb_evdev_rules_first(&device));
    device = TB_LITERAL(tb_evdev_device){.vendor = 0x045e, .product = 0x028e, .version = 0x8114};
    TB_TEST_EXPECT(!tb_evdev_rules_first(&device));
    TB_TEST_EXPECT(tb_evdev_any_version(&device));
}
