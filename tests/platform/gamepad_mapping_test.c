/* Gamepad mappings in the format of SDL's database: what a line says, which
 * line names a device, and what a mapping makes of a joystick's buttons,
 * axes and hats. Standard C, so it is tested on every platform, with the
 * lines of every platform. */
#include "platform/shared/gamepad_mapping.h"

#include "badger/fmt.h"
#include "badger/fs.h"
#include "badger/str.h"

#include "badger/test.h"

#include <string.h>

#ifndef TB_GAMEPAD_TEST_DATABASE
#define TB_GAMEPAD_TEST_DATABASE "vendor/SDL_GameControllerDB/gamecontrollerdb.txt"
#endif

/* An Xbox 360 pad on Linux's xpad, as the database has it. */
#define XBOX_360_GUID "030000005e0400008e02000014010000"
#define XBOX_360_LINE                                                                              \
    XBOX_360_GUID ",Xbox 360 Controller,a:b0,b:b1,back:b6,dpdown:h0.4,dpleft:h0.8,dpright:h0.2,"   \
                  "dpup:h0.1,guide:b8,leftshoulder:b4,leftstick:b9,lefttrigger:a2,leftx:a0,"       \
                  "lefty:a1,rightshoulder:b5,rightstick:b10,righttrigger:a5,rightx:a3,righty:a4,"  \
                  "start:b7,x:b2,y:b3,platform:Linux,"

static tb_gamepad_mapping parse(const char *line)
{
    tb_gamepad_mapping_line parsed = TB_ZERO;

    TB_TEST_REQUIRE(tb_gamepad_mapping_parse(line, tb_str_length(line), &parsed));
    return parsed.mapping;
}

static tb_gamepad_state apply(const tb_gamepad_mapping *mapping, const tb_joystick_state *joystick)
{
    tb_gamepad_state state = {.connected = true};

    tb_gamepad_mapping_apply(mapping, joystick, &state);
    return state;
}

static size_t add(tb_gamepad_mappings *mappings, const char *text, tb_gamepad_mapping_source source)
{
    return tb_gamepad_mappings_add(mappings, text, tb_str_length(text), source, false);
}

/* The GUID a device of these IDs has, with the name its driver gives. */
static tb_gamepad_guid device(uint16_t vendor, uint16_t product, uint16_t version, const char *name)
{
    return tb_gamepad_guid_make(0x03, vendor, product, version, name);
}

/* A line names its device, its platform and its fields; what the engine
 * never reads, as the guide button, makes no binding. */
TB_TEST(platform_gamepad_mapping, a_line_gives_a_guid_a_name_a_platform_and_bindings)
{
    tb_gamepad_mapping_line parsed = TB_ZERO;
    char text[TB_GAMEPAD_GUID_CAPACITY] = {0};

    TB_TEST_REQUIRE(tb_gamepad_mapping_parse(XBOX_360_LINE, sizeof(XBOX_360_LINE) - 1u, &parsed));
    tb_gamepad_guid_text(&parsed.guid, text);
    TB_TEST_EXPECT_STRING(text, ==, XBOX_360_GUID);
    TB_TEST_EXPECT_UINT(parsed.crc, ==, 0);
    TB_TEST_EXPECT_STRING(parsed.mapping.name, ==, "Xbox 360 Controller");
    TB_TEST_REQUIRE_UINT(parsed.platform_length, ==, 5);
    TB_TEST_EXPECT_BYTES(parsed.platform, "Linux", 5);
    /* Twenty-one fields, of which `guide` is the system's. */
    TB_TEST_EXPECT_UINT(parsed.mapping.count, ==, 20);
}

/* What is no mapping is passed over, not half read: a set of mappings is
 * made from a file with comments and blank lines, and from lines players
 * write. */
TB_TEST(platform_gamepad_mapping, what_is_no_mapping_is_not_read)
{
    static const char *const lines[] = {
        "",
        "# Linux",
        "030000005e040000,Short GUID,a:b0,",
        "03000000 5e0400008e0200001401000,Not hexadecimal,a:b0,",
        XBOX_360_GUID,
        XBOX_360_GUID ",Name without fields",
        XBOX_360_GUID ",Only the system's buttons,guide:b8,misc1:b9,touchpad:b10,platform:Linux,",
        XBOX_360_GUID ",Sources nobody has,a:c0,b:b,x:h0,y:h0.0,leftx:a,lefty:b99999,",
    };
    tb_gamepad_mapping_line parsed = TB_ZERO;

    for (size_t index = 0; index < TB_TEST_COUNT_OF(lines); index++)
    {
        TB_TEST_CONTEXT("line %zu", index);
        TB_TEST_EXPECT(
            !tb_gamepad_mapping_parse(lines[index], tb_str_length(lines[index]), &parsed));
    }
    /* A field the engine does not know leaves the others read, and a line
     * from a file of Windows ends in a carriage return. */
    TB_TEST_EXPECT(tb_gamepad_mapping_parse(
        XBOX_360_GUID ",Pad,type:xbox360,a:b0,face:abxy,\r",
        sizeof(XBOX_360_GUID ",Pad,type:xbox360,a:b0,face:abxy,\r") - 1u, &parsed));
    TB_TEST_EXPECT_UINT(parsed.mapping.count, ==, 1);
    TB_TEST_EXPECT_UINT(parsed.platform_length, ==, 0);
}

/* Buttons, a hat's directions, and whole axes: the common pad. A stick's Y
 * is down positive on a joystick and up positive in the standard layout,
 * and a trigger on an axis of its own rests at the axis's least. */
TB_TEST(platform_gamepad_mapping, buttons_hats_and_axes_become_the_standard_layout)
{
    const tb_gamepad_mapping mapping = parse(XBOX_360_LINE);
    tb_joystick_state joystick = TB_ZERO;
    tb_gamepad_state state = {0};

    /* At rest: the triggers' axes at their least. */
    joystick.axes[2] = -1.0f;
    joystick.axes[5] = -1.0f;
    state = apply(&mapping, &joystick);
    TB_TEST_EXPECT(state.connected);
    TB_TEST_EXPECT_HEX(state.buttons, ==, 0);
    for (size_t axis = 0; axis < TB_GAMEPAD_AXIS_COUNT; axis++)
    {
        TB_TEST_EXPECT_FLOAT(state.axes[axis], ==, 0.0f);
    }

    tb_joystick_set_button(&joystick, 0, true);
    tb_joystick_set_button(&joystick, 3, true);
    tb_joystick_set_button(&joystick, 8, true); /* The guide button. */
    joystick.hats[0] = TB_JOYSTICK_HAT_UP | TB_JOYSTICK_HAT_LEFT;
    joystick.axes[0] = 0.5f;
    joystick.axes[1] = -1.0f; /* Pushed up. */
    joystick.axes[4] = 0.25f; /* Pulled down. */
    joystick.axes[2] = 0.0f;  /* Half squeezed. */
    joystick.axes[5] = 1.0f;
    state = apply(&mapping, &joystick);
    TB_TEST_EXPECT_HEX(state.buttons, ==,
                       (1u << TB_GAMEPAD_BUTTON_SOUTH) | (1u << TB_GAMEPAD_BUTTON_NORTH) |
                           (1u << TB_GAMEPAD_BUTTON_DPAD_UP) | (1u << TB_GAMEPAD_BUTTON_DPAD_LEFT));
    TB_TEST_EXPECT_FLOAT(state.axes[TB_GAMEPAD_AXIS_LEFT_X], ==, 0.5f);
    TB_TEST_EXPECT_FLOAT(state.axes[TB_GAMEPAD_AXIS_LEFT_Y], ==, 1.0f);
    TB_TEST_EXPECT_FLOAT(state.axes[TB_GAMEPAD_AXIS_RIGHT_Y], ==, -0.25f);
    TB_TEST_EXPECT_FLOAT(state.axes[TB_GAMEPAD_AXIS_LEFT_TRIGGER], ==, 0.5f);
    TB_TEST_EXPECT_FLOAT(state.axes[TB_GAMEPAD_AXIS_RIGHT_TRIGGER], ==, 1.0f);

    /* Released again: a state is made whole each time. */
    joystick = TB_LITERAL(tb_joystick_state) TB_ZERO;
    state = apply(&mapping, &joystick);
    TB_TEST_EXPECT_HEX(state.buttons, ==, 0);
}

/* SDL names the face buttons by an Xbox pad's labels and means their
 * places, and numbers the paddles as an Xbox Elite pad's P1 to P4: upper
 * right, upper left, lower right, lower left. */
TB_TEST(platform_gamepad_mapping, names_are_places_and_paddles_are_the_elites)
{
    static const tb_gamepad_button buttons[] = {
        TB_GAMEPAD_BUTTON_SOUTH,          TB_GAMEPAD_BUTTON_EAST,
        TB_GAMEPAD_BUTTON_WEST,           TB_GAMEPAD_BUTTON_NORTH,
        TB_GAMEPAD_BUTTON_RIGHT_PADDLE_1, TB_GAMEPAD_BUTTON_LEFT_PADDLE_1,
        TB_GAMEPAD_BUTTON_RIGHT_PADDLE_2, TB_GAMEPAD_BUTTON_LEFT_PADDLE_2,
        TB_GAMEPAD_BUTTON_BACK,           TB_GAMEPAD_BUTTON_START,
        TB_GAMEPAD_BUTTON_LEFT_STICK,     TB_GAMEPAD_BUTTON_RIGHT_STICK,
        TB_GAMEPAD_BUTTON_LEFT_SHOULDER,  TB_GAMEPAD_BUTTON_RIGHT_SHOULDER,
        TB_GAMEPAD_BUTTON_DPAD_UP,        TB_GAMEPAD_BUTTON_DPAD_DOWN,
        TB_GAMEPAD_BUTTON_DPAD_LEFT,      TB_GAMEPAD_BUTTON_DPAD_RIGHT,
    };
    const tb_gamepad_mapping mapping =
        parse(XBOX_360_GUID ",Every button,a:b0,b:b1,x:b2,y:b3,paddle1:b4,paddle2:b5,paddle3:b6,"
                            "paddle4:b7,back:b8,start:b9,leftstick:b10,rightstick:b11,"
                            "leftshoulder:b12,rightshoulder:b13,dpup:b14,dpdown:b15,dpleft:b16,"
                            "dpright:b17,");

    TB_TEST_EXPECT_UINT(TB_TEST_COUNT_OF(buttons), ==, TB_GAMEPAD_BUTTON_COUNT);
    for (size_t index = 0; index < TB_TEST_COUNT_OF(buttons); index++)
    {
        tb_joystick_state joystick = TB_ZERO;
        TB_TEST_CONTEXT("b%zu", index);
        tb_joystick_set_button(&joystick, index, true);
        TB_TEST_EXPECT_HEX(apply(&mapping, &joystick).buttons, ==,
                           (uint32_t)(1u << (unsigned)buttons[index]));
    }
}

/* Half of an axis reads one side of it, as two triggers on one axis are
 * read, and gives nothing while the axis is on its other side; `~` turns
 * an axis round. */
TB_TEST(platform_gamepad_mapping, half_axes_and_axes_turned_round)
{
    const tb_gamepad_mapping halves =
        parse(XBOX_360_GUID ",Shared triggers,lefttrigger:+a2,righttrigger:-a2,");
    const tb_gamepad_mapping turned = parse(XBOX_360_GUID ",Turned,lefty:a1~,lefttrigger:a2~,");
    tb_joystick_state joystick = TB_ZERO;
    tb_gamepad_state state = {0};

    joystick.axes[2] = 0.25f;
    state = apply(&halves, &joystick);
    TB_TEST_EXPECT_FLOAT(state.axes[TB_GAMEPAD_AXIS_LEFT_TRIGGER], ==, 0.25f);
    TB_TEST_EXPECT_FLOAT(state.axes[TB_GAMEPAD_AXIS_RIGHT_TRIGGER], ==, 0.0f);
    joystick.axes[2] = -0.75f;
    state = apply(&halves, &joystick);
    TB_TEST_EXPECT_FLOAT(state.axes[TB_GAMEPAD_AXIS_LEFT_TRIGGER], ==, 0.0f);
    TB_TEST_EXPECT_FLOAT(state.axes[TB_GAMEPAD_AXIS_RIGHT_TRIGGER], ==, 0.75f);

    /* An axis turned round is up positive already, and a trigger turned
     * round rests at its axis's most. */
    joystick = TB_LITERAL(tb_joystick_state) TB_ZERO;
    joystick.axes[1] = 1.0f;
    joystick.axes[2] = 1.0f;
    state = apply(&turned, &joystick);
    TB_TEST_EXPECT_FLOAT(state.axes[TB_GAMEPAD_AXIS_LEFT_Y], ==, 1.0f);
    TB_TEST_EXPECT_FLOAT(state.axes[TB_GAMEPAD_AXIS_LEFT_TRIGGER], ==, 0.0f);
    joystick.axes[2] = -1.0f;
    state = apply(&turned, &joystick);
    TB_TEST_EXPECT_FLOAT(state.axes[TB_GAMEPAD_AXIS_LEFT_TRIGGER], ==, 1.0f);
}

/* An axis read as a button is down past the middle of the part of it that
 * is read: a d-pad on two axes, and triggers that are buttons. */
TB_TEST(platform_gamepad_mapping, an_axis_is_a_button_past_its_middle)
{
    const tb_gamepad_mapping mapping =
        parse(XBOX_360_GUID ",Axes as buttons,dpleft:-a0,dpright:+a0,leftshoulder:a2,");
    tb_joystick_state joystick = TB_ZERO;
    const uint32_t left = 1u << TB_GAMEPAD_BUTTON_DPAD_LEFT;
    const uint32_t right = 1u << TB_GAMEPAD_BUTTON_DPAD_RIGHT;
    const uint32_t shoulder = 1u << TB_GAMEPAD_BUTTON_LEFT_SHOULDER;

    joystick.axes[2] = -1.0f;
    TB_TEST_EXPECT_HEX(apply(&mapping, &joystick).buttons, ==, 0);
    joystick.axes[0] = 0.49f;
    TB_TEST_EXPECT_HEX(apply(&mapping, &joystick).buttons, ==, 0);
    joystick.axes[0] = 0.5f;
    TB_TEST_EXPECT_HEX(apply(&mapping, &joystick).buttons, ==, right);
    joystick.axes[0] = -0.5f;
    TB_TEST_EXPECT_HEX(apply(&mapping, &joystick).buttons, ==, left);
    joystick.axes[0] = 0.0f;
    joystick.axes[2] = 0.25f;
    TB_TEST_EXPECT_HEX(apply(&mapping, &joystick).buttons, ==, shoulder);
}

/* A button or a hat read as an axis gives the far end of its part while
 * down: digital triggers, and a stick made of four buttons. */
TB_TEST(platform_gamepad_mapping, a_button_is_the_far_end_of_an_axis)
{
    const tb_gamepad_mapping mapping =
        parse(XBOX_360_GUID ",Buttons as axes,lefttrigger:b6,righttrigger:h0.2,-leftx:b0,"
                            "+leftx:b1,-lefty:b2,+lefty:b3,");
    tb_joystick_state joystick = TB_ZERO;
    tb_gamepad_state state = apply(&mapping, &joystick);

    TB_TEST_EXPECT_FLOAT(state.axes[TB_GAMEPAD_AXIS_LEFT_TRIGGER], ==, 0.0f);
    TB_TEST_EXPECT_FLOAT(state.axes[TB_GAMEPAD_AXIS_LEFT_X], ==, 0.0f);
    tb_joystick_set_button(&joystick, 6, true);
    tb_joystick_set_button(&joystick, 0, true);
    tb_joystick_set_button(&joystick, 2, true); /* SDL's -lefty is up. */
    joystick.hats[0] = TB_JOYSTICK_HAT_RIGHT;
    state = apply(&mapping, &joystick);
    TB_TEST_EXPECT_FLOAT(state.axes[TB_GAMEPAD_AXIS_LEFT_TRIGGER], ==, 1.0f);
    TB_TEST_EXPECT_FLOAT(state.axes[TB_GAMEPAD_AXIS_RIGHT_TRIGGER], ==, 1.0f);
    TB_TEST_EXPECT_FLOAT(state.axes[TB_GAMEPAD_AXIS_LEFT_X], ==, -1.0f);
    TB_TEST_EXPECT_FLOAT(state.axes[TB_GAMEPAD_AXIS_LEFT_Y], ==, 1.0f);
    tb_joystick_set_button(&joystick, 0, false);
    tb_joystick_set_button(&joystick, 1, true);
    state = apply(&mapping, &joystick);
    TB_TEST_EXPECT_FLOAT(state.axes[TB_GAMEPAD_AXIS_LEFT_X], ==, 1.0f);
}

/* A source past what a joystick can have is never down, and reading it is
 * no fault. */
TB_TEST(platform_gamepad_mapping, a_source_past_the_joystick_is_never_down)
{
    const tb_gamepad_mapping mapping =
        parse(XBOX_360_GUID ",Far sources,a:b9000,b:h9.1,leftx:a900,x:b0,");
    tb_joystick_state joystick = TB_ZERO;

    memset(joystick.buttons, 0xff, sizeof(joystick.buttons));
    memset(joystick.hats, 0xff, sizeof(joystick.hats));
    TB_TEST_EXPECT_HEX(apply(&mapping, &joystick).buttons, ==, 1u << TB_GAMEPAD_BUTTON_WEST);
    tb_joystick_set_button(&joystick, TB_JOYSTICK_BUTTON_CAPACITY, true);
    TB_TEST_EXPECT(!tb_joystick_button_down(&joystick, TB_JOYSTICK_BUTTON_CAPACITY));
}

/* Lines written for SDL 2 name a Nintendo pad's face buttons by their
 * labels and say so in a hint; they are read by place, as every line is.
 * The hint with `!` says the line is by place already. */
TB_TEST(platform_gamepad_mapping, labelled_lines_are_read_by_place)
{
    const tb_gamepad_mapping labelled =
        parse(XBOX_360_GUID ",Labelled,a:b0,b:b1,x:b2,y:b3,"
                            "hint:SDL_GAMECONTROLLER_USE_BUTTON_LABELS:=1,");
    const tb_gamepad_mapping placed =
        parse(XBOX_360_GUID ",Placed,a:b0,b:b1,x:b2,y:b3,"
                            "hint:!SDL_GAMECONTROLLER_USE_BUTTON_LABELS:=1,");
    const tb_gamepad_mapping gamecube =
        parse(XBOX_360_GUID ",GameCube,a:b0,b:b1,x:b2,y:b3,"
                            "hint:SDL_GAMECONTROLLER_USE_GAMECUBE_LABELS:=1,");
    tb_joystick_state joystick = TB_ZERO;

    tb_joystick_set_button(&joystick, 0, true);
    TB_TEST_EXPECT_HEX(apply(&labelled, &joystick).buttons, ==, 1u << TB_GAMEPAD_BUTTON_EAST);
    TB_TEST_EXPECT_HEX(apply(&placed, &joystick).buttons, ==, 1u << TB_GAMEPAD_BUTTON_SOUTH);
    tb_joystick_set_button(&joystick, 0, false);
    tb_joystick_set_button(&joystick, 2, true);
    TB_TEST_EXPECT_HEX(apply(&labelled, &joystick).buttons, ==, 1u << TB_GAMEPAD_BUTTON_NORTH);
    TB_TEST_EXPECT_HEX(apply(&gamecube, &joystick).buttons, ==, 1u << TB_GAMEPAD_BUTTON_EAST);
}

/* A GUID is SDL's: the bus, the name's CRC-16, the vendor, the product and
 * the version, each low byte first. A device without a vendor is named by
 * its name. The CRC is CRC-16/ARC, whose check value is 0xbb3d. */
TB_TEST(platform_gamepad_mapping, a_guid_is_made_as_sdl_makes_it)
{
    char text[TB_GAMEPAD_GUID_CAPACITY] = {0};
    tb_gamepad_guid guid = tb_gamepad_guid_make(0x03, 0x045e, 0x028e, 0x0114, NULL);

    tb_gamepad_guid_text(&guid, text);
    TB_TEST_EXPECT_STRING(text, ==, XBOX_360_GUID);
    TB_TEST_EXPECT_HEX(tb_gamepad_name_crc("123456789"), ==, 0xbb3d);
    TB_TEST_EXPECT_HEX(tb_gamepad_name_crc(""), ==, 0);
    TB_TEST_EXPECT_HEX(tb_gamepad_name_crc(NULL), ==, 0);

    guid = tb_gamepad_guid_make(0x05, 0x054c, 0x0ce6, 0x8100, "123456789");
    tb_gamepad_guid_text(&guid, text);
    TB_TEST_EXPECT_STRING(text, ==, "05003dbb4c050000e60c000000810000");

    /* "Generic Pad" fills the eleven bytes a name has; the twelfth is cut. */
    guid = tb_gamepad_guid_make(0x03, 0, 0x1234, 0x0100, "Generic Pads");
    TB_TEST_EXPECT_BYTES(guid.bytes + 4, "Generic Pad", 11);
    TB_TEST_EXPECT_UINT(guid.bytes[15], ==, 0);
}

/* A set keeps the lines of its platform and of none, whatever the case of
 * the platform's name, so that one file serves every platform. */
TB_TEST(platform_gamepad_mapping, a_set_keeps_its_platforms_lines)
{
    static const char text[] =
        "# A file for every platform\n"
        "\n"
        "03000000000000000100000000000000,On Linux,a:b0,platform:Linux,\n"
        "03000000000000000200000000000000,On Windows,a:b0,platform:Windows,\r\n"
        "03000000000000000300000000000000,On macOS,a:b0,platform:Mac OS X,\n"
        "03000000000000000400000000000000,On macOS as SDL 3 names it,a:b0,platform:macOS,\n"
        "03000000000000000500000000000000,Anywhere,a:b0,\n"
        "03000000000000000600000000000000,On linux,a:b0,platform:LINUX,";
    tb_gamepad_mappings *linux_set = tb_gamepad_mappings_create("Linux");
    tb_gamepad_mappings *windows_set = tb_gamepad_mappings_create("Windows");
    tb_gamepad_mappings *macos_set = tb_gamepad_mappings_create("Mac OS X");

    TB_TEST_EXPECT_UINT(add(linux_set, text, TB_GAMEPAD_MAPPING_DATABASE), ==, 3);
    TB_TEST_EXPECT_UINT(tb_gamepad_mappings_count(linux_set), ==, 3);
    TB_TEST_EXPECT_UINT(add(windows_set, text, TB_GAMEPAD_MAPPING_DATABASE), ==, 2);
    TB_TEST_EXPECT_UINT(add(macos_set, text, TB_GAMEPAD_MAPPING_DATABASE), ==, 3);
    TB_TEST_EXPECT_UINT(
        tb_gamepad_mappings_add(macos_set, NULL, 0, TB_GAMEPAD_MAPPING_ADDED, false), ==, 0);
    tb_gamepad_mappings_destroy(linux_set);
    tb_gamepad_mappings_destroy(windows_set);
    tb_gamepad_mappings_destroy(macos_set);
    tb_gamepad_mappings_destroy(NULL);
}

/* A device's line is found as SDL finds it: its own version's before
 * another's, and another version's only when asked, for a device with a
 * vendor and a product; of several versions' lines, the first. */
TB_TEST(platform_gamepad_mapping, a_device_finds_its_versions_line_first)
{
    static const char text[] = "030000005e0400008e02000001000000,Version 1,a:b1,platform:Linux,\n"
                               "030000005e0400008e02000014010000,Version 114,a:b2,platform:Linux,\n"
                               "030000005e0400008e02000047010000,Version 147,a:b3,platform:Linux,\n"
                               "03000000000000008e02000014010000,No vendor,a:b4,platform:Linux,\n";
    tb_gamepad_mappings *mappings = tb_gamepad_mappings_create("Linux");
    tb_gamepad_guid guid = device(0x045e, 0x028e, 0x0114, "Microsoft X-Box 360 pad");
    tb_gamepad_mapping mapping = TB_ZERO;
    tb_gamepad_mapping_match match = TB_ZERO;

    TB_TEST_EXPECT_UINT(add(mappings, text, TB_GAMEPAD_MAPPING_DATABASE), ==, 4);
    TB_TEST_REQUIRE(tb_gamepad_mappings_find(mappings, &guid, true, &mapping, &match));
    TB_TEST_EXPECT_STRING(mapping.name, ==, "Version 114");
    TB_TEST_EXPECT_INT(match.source, ==, TB_GAMEPAD_MAPPING_DATABASE);
    TB_TEST_EXPECT(!match.any_version);

    /* A version no line has: the first line of the vendor and product. */
    guid = device(0x045e, 0x028e, 0x0999, "Microsoft X-Box 360 pad");
    TB_TEST_REQUIRE(tb_gamepad_mappings_find(mappings, &guid, true, &mapping, &match));
    TB_TEST_EXPECT_STRING(mapping.name, ==, "Version 1");
    TB_TEST_EXPECT(match.any_version);
    TB_TEST_EXPECT(!tb_gamepad_mappings_find(mappings, &guid, false, &mapping, NULL));

    /* Another product has none, nor a device on another bus. */
    guid = device(0x045e, 0x0b12, 0x0114, "Microsoft X-Box One S pad");
    TB_TEST_EXPECT(!tb_gamepad_mappings_find(mappings, &guid, true, &mapping, &match));
    guid = tb_gamepad_guid_make(0x05, 0x045e, 0x028e, 0x0114, NULL);
    TB_TEST_EXPECT(!tb_gamepad_mappings_find(mappings, &guid, true, &mapping, &match));

    /* A device without a vendor is named by its name: it has no version to
     * leave out, and is never a line's whose bytes its name happens to
     * be. */
    guid = tb_gamepad_guid_make(0x03, 0, 0x028e, 0x0999, "");
    TB_TEST_EXPECT(!tb_gamepad_mappings_find(mappings, &guid, true, &mapping, &match));
    tb_gamepad_mappings_destroy(mappings);
}

/* Devices that share their IDs are told apart by their names' CRCs, which a
 * line gives in a `crc:` field or, in older files, in its GUID. A line that
 * asks for a name is never another name's; a line that asks for none is
 * any name's. */
TB_TEST(platform_gamepad_mapping, a_lines_crc_names_one_device_of_several)
{
    const uint16_t crc = tb_gamepad_name_crc("Clone Pad");
    tb_gamepad_mappings *mappings = tb_gamepad_mappings_create("Linux");
    tb_gamepad_guid clone = device(0x0079, 0x0006, 0x0110, "Clone Pad");
    const tb_gamepad_guid other = device(0x0079, 0x0006, 0x0110, "Another Pad");
    tb_gamepad_mapping mapping = TB_ZERO;
    char field[160] = {0};
    char in_guid[160] = {0};

    /* The field's digits are the number's; the GUID's are its bytes, the
     * low one first. */
    (void)tb_fmt_buffer(field, sizeof(field),
                        "03000000790000000600000010010000,By its field,a:b1,crc:%04x,\n", crc);
    (void)tb_fmt_buffer(in_guid, sizeof(in_guid),
                        "0300%02x%02x790000000600000010010000,By its GUID,a:b2,\n", crc & 0xffu,
                        crc >> 8u);
    TB_TEST_EXPECT_UINT(add(mappings, field, TB_GAMEPAD_MAPPING_DATABASE), ==, 1);
    TB_TEST_EXPECT(!tb_gamepad_mappings_find(mappings, &other, true, &mapping, NULL));
    TB_TEST_REQUIRE(tb_gamepad_mappings_find(mappings, &clone, true, &mapping, NULL));
    TB_TEST_EXPECT_STRING(mapping.name, ==, "By its field");

    /* The same device named the older way takes the first line's place. */
    TB_TEST_EXPECT_UINT(add(mappings, in_guid, TB_GAMEPAD_MAPPING_DATABASE), ==, 1);
    TB_TEST_EXPECT_UINT(tb_gamepad_mappings_count(mappings), ==, 1);
    TB_TEST_REQUIRE(tb_gamepad_mappings_find(mappings, &clone, true, &mapping, NULL));
    TB_TEST_EXPECT_STRING(mapping.name, ==, "By its GUID");

    /* A line for any name is the other device's, and the clone keeps its
     * own. */
    TB_TEST_EXPECT_UINT(add(mappings, "03000000790000000600000010010000,Any name,a:b3,\n",
                            TB_GAMEPAD_MAPPING_DATABASE),
                        ==, 1);
    TB_TEST_REQUIRE(tb_gamepad_mappings_find(mappings, &other, true, &mapping, NULL));
    TB_TEST_EXPECT_STRING(mapping.name, ==, "Any name");
    TB_TEST_REQUIRE(tb_gamepad_mappings_find(mappings, &clone, true, &mapping, NULL));
    TB_TEST_EXPECT_STRING(mapping.name, ==, "By its GUID");

    /* Its own name's line of another version is before any name's of
     * another version. */
    clone = device(0x0079, 0x0006, 0x0999, "Clone Pad");
    TB_TEST_REQUIRE(tb_gamepad_mappings_find(mappings, &clone, true, &mapping, NULL));
    TB_TEST_EXPECT_STRING(mapping.name, ==, "By its GUID");
    tb_gamepad_mappings_destroy(mappings);
}

/* What a game or a player adds for a device is read in place of the
 * database's line for it, whichever came first, and the last added in
 * place of the one before. */
TB_TEST(platform_gamepad_mapping, an_added_line_takes_the_databases_place)
{
    static const char database[] = XBOX_360_GUID ",The database's,a:b0,platform:Linux,\n";
    static const char first[] = XBOX_360_GUID ",The player's,a:b1,\n";
    static const char second[] = XBOX_360_GUID ",The player's second,a:b2,\n";
    tb_gamepad_mappings *mappings = tb_gamepad_mappings_create("Linux");
    const tb_gamepad_guid guid = device(0x045e, 0x028e, 0x0114, "Microsoft X-Box 360 pad");
    tb_gamepad_mapping mapping = TB_ZERO;
    tb_gamepad_mapping_match match = TB_ZERO;

    TB_TEST_EXPECT_UINT(add(mappings, first, TB_GAMEPAD_MAPPING_ADDED), ==, 1);
    /* The database's line, read after the player's, does not replace it. */
    TB_TEST_EXPECT_UINT(tb_gamepad_mappings_add(mappings, database, sizeof(database) - 1u,
                                                TB_GAMEPAD_MAPPING_DATABASE, true),
                        ==, 0);
    TB_TEST_REQUIRE(tb_gamepad_mappings_find(mappings, &guid, true, &mapping, &match));
    TB_TEST_EXPECT_STRING(mapping.name, ==, "The player's");
    TB_TEST_EXPECT_INT(match.source, ==, TB_GAMEPAD_MAPPING_ADDED);
    TB_TEST_EXPECT_UINT(add(mappings, second, TB_GAMEPAD_MAPPING_ADDED), ==, 1);
    TB_TEST_REQUIRE(tb_gamepad_mappings_find(mappings, &guid, true, &mapping, &match));
    TB_TEST_EXPECT_STRING(mapping.name, ==, "The player's second");
    TB_TEST_EXPECT_UINT(tb_gamepad_mappings_count(mappings), ==, 1);
    tb_gamepad_mappings_destroy(mappings);

    /* The other way round: the database first, as a system opens. */
    mappings = tb_gamepad_mappings_create("Linux");
    TB_TEST_EXPECT_UINT(tb_gamepad_mappings_add(mappings, database, sizeof(database) - 1u,
                                                TB_GAMEPAD_MAPPING_DATABASE, true),
                        ==, 1);
    TB_TEST_REQUIRE(tb_gamepad_mappings_find(mappings, &guid, true, &mapping, &match));
    TB_TEST_EXPECT_INT(match.source, ==, TB_GAMEPAD_MAPPING_DATABASE);
    TB_TEST_EXPECT_UINT(add(mappings, first, TB_GAMEPAD_MAPPING_ADDED), ==, 1);
    TB_TEST_REQUIRE(tb_gamepad_mappings_find(mappings, &guid, true, &mapping, &match));
    TB_TEST_EXPECT_STRING(mapping.name, ==, "The player's");
    TB_TEST_EXPECT_INT(match.source, ==, TB_GAMEPAD_MAPPING_ADDED);
    tb_gamepad_mappings_destroy(mappings);
}

/* The mappings the engine carries are its platform's, every one of which
 * is kept: the build embeds the lines a set of that platform reads. */
TB_TEST(platform_gamepad_mapping, the_engine_carries_its_platforms_mappings)
{
    tb_gamepad_mappings *mappings = tb_gamepad_mappings_create(tb_gamepad_database_platform);
    size_t lines = 0;

    for (size_t index = 0; index < tb_gamepad_database_length; index++)
    {
        if (tb_gamepad_database[index] == '\n')
        {
            lines++;
        }
    }
    TB_TEST_EXPECT_UINT(tb_str_length(tb_gamepad_database), ==, tb_gamepad_database_length);
    /* The fewest a platform has, macOS, is some three hundred. */
    TB_TEST_EXPECT_UINT(lines, >, 300);
    TB_TEST_EXPECT_UINT(tb_gamepad_mappings_add(mappings, tb_gamepad_database,
                                                tb_gamepad_database_length,
                                                TB_GAMEPAD_MAPPING_DATABASE, true),
                        ==, lines);
    tb_gamepad_mappings_destroy(mappings);
}

/* Every line of the database, of every platform, is a mapping the engine
 * reads: an update that brings a field it cannot read fails here, not on a
 * player's desk. The lines named `xinput` in place of a GUID are SDL's own
 * reading of XInput's pads, which the engine reads without a mapping. */
TB_TEST(platform_gamepad_mapping, every_line_of_the_database_is_read)
{
    static const char xinput[] = "xinput,";
    const char *const path = TB_GAMEPAD_TEST_DATABASE;
    tb_fs_buffer file = {0};
    const char *line = NULL;
    const char *end = NULL;
    size_t mappings = 0;
    size_t named_xinput = 0;
    size_t number = 0;

    TB_TEST_REQUIRE_INT(tb_fs_read_file(TB_LITERAL(tb_path_view){path, tb_str_length(path)}, NULL,
                                        4u * 1024u * 1024u, &file),
                        ==, TB_FS_OK);
    line = (const char *)file.data;
    end = line + file.length;
    while (line < end)
    {
        const char *line_end = (const char *)memchr(line, '\n', (size_t)(end - line));
        tb_gamepad_mapping_line parsed = TB_ZERO;
        if (line_end == NULL)
        {
            line_end = end;
        }
        number++;
        if ((size_t)(line_end - line) > sizeof(xinput) - 1u &&
            memcmp(line, xinput, sizeof(xinput) - 1u) == 0)
        {
            TB_TEST_EXPECT(!tb_gamepad_mapping_parse(line, (size_t)(line_end - line), &parsed));
            named_xinput++;
        }
        else if (line_end != line && line[0] != '#' && line[0] != '\r')
        {
            TB_TEST_CONTEXT("line %zu", number);
            TB_TEST_EXPECT(tb_gamepad_mapping_parse(line, (size_t)(line_end - line), &parsed));
            TB_TEST_EXPECT_UINT(parsed.platform_length, >, 0);
            /* Every pad has a south button or a left stick. */
            TB_TEST_EXPECT_UINT(parsed.mapping.count, >, 1);
            mappings++;
        }
        line = line_end < end ? line_end + 1 : end;
    }
    TB_TEST_EXPECT_UINT(mappings, >, 2000);
    TB_TEST_EXPECT_UINT(named_xinput, <=, 3);
    tb_fs_buffer_free(&file);
}
