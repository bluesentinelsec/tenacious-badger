/* Gamepad mappings, in the format of SDL's community database
 * (vendor/SDL_GameControllerDB): which of a joystick's numbered buttons,
 * axes and hats are which of the standard layout's, for one device, named
 * by its GUID.
 *
 * A platform's backend reads a device as a **joystick**: buttons, axes and
 * hats, numbered as SDL numbers them on that platform, which is what a
 * mapping's sources name. This module is standard C and knows no platform:
 * it parses a mapping, finds a device's among those it holds, and turns a
 * joystick's state into the standard layout's. The backends that read the
 * system's own layout, as XInput and the GameController framework give it,
 * have no use for it.
 *
 * The format, a line a mapping:
 *
 *   030000005e0400008e02000014010000,Xbox 360 Controller,a:b0,b:b1,
 *   dpup:h0.1,leftx:a0,lefty:a1,lefttrigger:a2,...,platform:Linux,
 *
 * - **The GUID**, 32 hexadecimal digits: the device's bus, vendor, product
 *   and version, as tb_gamepad_guid gives them.
 * - **The name**, which the engine shows in place of the driver's.
 * - **Fields**, `target:source`. A target is a button or an axis of the
 *   standard layout by SDL's name (`a`, `leftshoulder`, `lefttrigger`), or
 *   half of an axis (`+leftx`, `-leftx`). A source is a button (`b3`), an
 *   axis (`a2`), half of one (`+a2`, `-a2`), either turned round (`a2~`),
 *   or one direction of a hat (`h0.4`).
 * - **`platform:`**, the platform whose numbering the sources follow. A
 *   set of mappings keeps the lines of its own platform, and those of none.
 * - **`crc:`**, the CRC-16 of the device's name, for devices that share
 *   their IDs.
 * - **`hint:SDL_GAMECONTROLLER_USE_BUTTON_LABELS:=1`**, of a line written
 *   for SDL 2 that names a Nintendo pad's face buttons by their labels:
 *   its `a` and `b`, and its `x` and `y`, change places, so that every
 *   mapping is by place.
 *
 * Fields it does not know are passed over, as are the targets the engine
 * never reads: `guide`, `misc1` to `misc6` and `touchpad`, the system's
 * buttons and what the standard layout has no place for.
 *
 * Threading: a set of mappings is externally synchronized: the gamepad
 * system that owns it uses it on its own thread. The functions that take
 * none are thread-safe. */
#ifndef TB_PLATFORM_SHARED_GAMEPAD_MAPPING_H
#define TB_PLATFORM_SHARED_GAMEPAD_MAPPING_H

#include "badger/gamepad.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* ---------------------------------------------------------------------------
 * A joystick: what a mapping's sources name.
 * ------------------------------------------------------------------------- */

/* The most buttons, axes and hats of a joystick a mapping can name; a
 * source past them is never pressed. The database's largest are b161, a31
 * and h0. */
#define TB_JOYSTICK_BUTTON_CAPACITY 256u
#define TB_JOYSTICK_AXIS_CAPACITY 64u
#define TB_JOYSTICK_HAT_CAPACITY 4u

/* A hat's directions, as the bits of its value and of a source's `hN.M`. */
#define TB_JOYSTICK_HAT_UP 1u
#define TB_JOYSTICK_HAT_RIGHT 2u
#define TB_JOYSTICK_HAT_DOWN 4u
#define TB_JOYSTICK_HAT_LEFT 8u

/* A joystick as its backend last read it. All zero is a joystick at rest
 * whose axes are centered. */
typedef struct tb_joystick_state
{
    /* Bit `index % 8` of byte `index / 8` for each button that is down. */
    uint8_t buttons[TB_JOYSTICK_BUTTON_CAPACITY / 8u];
    /* Each axis from -1, the least the device reports, to 1, the most, as
     * tb_gamepad_stick_value() scales it without turning it round: a
     * stick's Y is down positive on every platform's joysticks, and a
     * trigger on an axis of its own rests at -1. */
    float axes[TB_JOYSTICK_AXIS_CAPACITY];
    uint8_t hats[TB_JOYSTICK_HAT_CAPACITY]; /* TB_JOYSTICK_HAT_* bits. */
} tb_joystick_state;

/* Press or release a button of a joystick; an index past the capacity is
 * ignored. */
void tb_joystick_set_button(tb_joystick_state *joystick, size_t index, bool down);

/* Whether a button of a joystick is down; false past the capacity. */
bool tb_joystick_button_down(const tb_joystick_state *joystick, size_t index);

/* ---------------------------------------------------------------------------
 * A device's GUID.
 * ------------------------------------------------------------------------- */

/* What names a device in the database: 16 bytes, as SDL lays them out. Two
 * bytes each, the low byte first: the bus (0x03 USB, 0x05 Bluetooth), the
 * CRC-16 of the device's name, the vendor, zero, the product, zero, the
 * version, and two bytes of the backend's own that the database leaves
 * zero. A device without a vendor has its name's first bytes from the fifth
 * byte on instead. */
typedef struct tb_gamepad_guid
{
    uint8_t bytes[16];
} tb_gamepad_guid;

/* The GUID of a device by its IDs and the name its driver gives; `name`
 * may be NULL, for none. */
tb_gamepad_guid tb_gamepad_guid_make(uint16_t bus, uint16_t vendor, uint16_t product,
                                     uint16_t version, const char *name);

/* A GUID as the database writes it: 32 lowercase hexadecimal digits and a
 * NUL, into `text`, of TB_GAMEPAD_GUID_CAPACITY bytes. */
void tb_gamepad_guid_text(const tb_gamepad_guid *guid, char *text);

/* The CRC-16 of a device's name, as a GUID's third and fourth bytes and a
 * mapping's `crc:` field hold it; 0 for NULL or "". */
uint16_t tb_gamepad_name_crc(const char *name);

/* ---------------------------------------------------------------------------
 * A mapping.
 * ------------------------------------------------------------------------- */

/* What a binding reads. */
typedef enum tb_gamepad_source_kind
{
    TB_GAMEPAD_SOURCE_BUTTON,
    TB_GAMEPAD_SOURCE_AXIS,
    TB_GAMEPAD_SOURCE_HAT
} tb_gamepad_source_kind;

/* One field of a mapping: a source of the joystick, and the button or the
 * part of an axis of the standard layout it gives. */
typedef struct tb_gamepad_binding
{
    tb_gamepad_source_kind source;
    uint16_t index;   /* Which button, axis or hat of the joystick. */
    uint8_t hat_mask; /* For a hat: the TB_JOYSTICK_HAT_* bit that presses. */
    /* For an axis: the part of it that is read, from the value that gives
     * the target's `output_from` to the one that gives its `output_to`.
     * -1 to 1 for all of it; 0 to 1 and 0 to -1 for its halves; turned
     * round by `~`. A value outside the part gives nothing. */
    float input_from;
    float input_to;
    bool to_axis;   /* The target is an axis, not a button. */
    uint8_t target; /* A tb_gamepad_axis or a tb_gamepad_button. */
    /* For an axis target: what the source's range becomes, in SDL's sense
     * of the axis, down positive: -1 to 1 for a stick's axis, 0 to 1 for a
     * trigger and for `+leftx`, 0 to -1 for `-leftx`. A button or a hat
     * gives `output_to` while down and `output_from` while up. */
    float output_from;
    float output_to;
} tb_gamepad_binding;

/* The most bindings a mapping keeps: every button, and both halves of
 * every axis, with room for a target given twice. Fields past them are
 * dropped. */
#define TB_GAMEPAD_BINDING_CAPACITY 48u

/* A device's mapping. */
typedef struct tb_gamepad_mapping
{
    tb_gamepad_binding bindings[TB_GAMEPAD_BINDING_CAPACITY];
    size_t count;
    char name[TB_GAMEPAD_NAME_CAPACITY]; /* The database's name of the device. */
} tb_gamepad_mapping;

/* A line of the database, read. */
typedef struct tb_gamepad_mapping_line
{
    tb_gamepad_guid guid; /* With its CRC, if it had one, moved to `crc`. */
    uint16_t crc;         /* The name's CRC-16 the line asks for; 0 for any. */
    /* The line's `platform:` value, in the line and not NUL-terminated;
     * `platform_length` 0 for a line without one. */
    const char *platform;
    size_t platform_length;
    tb_gamepad_mapping mapping;
} tb_gamepad_mapping_line;

/* Read one line of the database, `length` bytes without its newline. False
 * for a line that is no mapping: a blank one, a comment, one whose GUID is
 * not 32 hexadecimal digits, or one without a field the engine reads. */
bool tb_gamepad_mapping_parse(const char *line, size_t length, tb_gamepad_mapping_line *parsed);

/* Turn a joystick's state into the standard layout's: every button and
 * axis the mapping gives, the others up and at rest, a stick's Y up
 * positive and a trigger from 0 to 1. `state->connected` is left as it
 * was. */
void tb_gamepad_mapping_apply(const tb_gamepad_mapping *mapping, const tb_joystick_state *joystick,
                              tb_gamepad_state *state);

/* ---------------------------------------------------------------------------
 * A set of mappings.
 * ------------------------------------------------------------------------- */

/* The mappings of one platform: the database's, and those a game or a
 * player added. Created by tb_gamepad_mappings_create(); released by
 * tb_gamepad_mappings_destroy(). */
typedef struct tb_gamepad_mappings tb_gamepad_mappings;

/* The platform's mappings the engine carries, which
 * cmake/EmbedGamepadDatabase.cmake writes: the platform's name as the
 * database's `platform:` field gives it, and its lines. */
extern const char tb_gamepad_database_platform[];
extern const char tb_gamepad_database[];
extern const size_t tb_gamepad_database_length;

/* An empty set for a platform, named as the database names it: "Windows",
 * "Linux" or "Mac OS X". Never NULL; exhaustion calls the memory failure
 * handler. */
tb_gamepad_mappings *tb_gamepad_mappings_create(const char *platform);

/* Release a set; NULL is ignored. */
void tb_gamepad_mappings_destroy(tb_gamepad_mappings *mappings);

/* Add the mappings of a text, one a line, to a set, and return how many
 * were kept: the lines that parse and are of the set's platform or of
 * none. A line whose GUID and CRC a kept line has takes that line's place,
 * unless that one was added and this one is the database's. With
 * `borrowed`, the text must outlive the set, as the engine's own database
 * does; without, it is copied. */
size_t tb_gamepad_mappings_add(tb_gamepad_mappings *mappings, const char *text, size_t length,
                               tb_gamepad_mapping_source source, bool borrowed);

/* How many mappings a set holds. */
size_t tb_gamepad_mappings_count(const tb_gamepad_mappings *mappings);

/* How a device's mapping was found. */
typedef struct tb_gamepad_mapping_match
{
    tb_gamepad_mapping_source source; /* The database's, or one added. */
    /* The line is of the device's vendor and product, and of another
     * version: of another driver's view of the device, perhaps. */
    bool any_version;
} tb_gamepad_mapping_match;

/* Find a device's mapping, as SDL finds it: the first line, in the order
 * the lines were added, of its GUID and its name's CRC; then of its GUID
 * for any name; then, with `any_version` and for a device with a vendor and
 * a product, the same two whatever the version. A line that asks for a CRC
 * is never another name's. False when the set has none, which leaves
 * `*mapping` and `*match` as they were. `match` may be NULL. */
bool tb_gamepad_mappings_find(const tb_gamepad_mappings *mappings, const tb_gamepad_guid *guid,
                              bool any_version, tb_gamepad_mapping *mapping,
                              tb_gamepad_mapping_match *match);

#endif
