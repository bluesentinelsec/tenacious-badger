/* Gamepad mappings in the format of SDL's community database: reading a
 * line, finding a device's line among a platform's, and turning a
 * joystick's state into the standard layout's. Standard C; the facts of
 * the format are from SDL's reading of it, and the code is the engine's
 * own. */
#include "gamepad_mapping.h"

#include "gamepad.h"

#include "badger/array.h"
#include "badger/assert.h"
#include "badger/memory.h"
#include "badger/str.h"

#include <string.h>

/* A GUID's bytes, as SDL lays them out. */
#define TB_GUID_BUS 0u
#define TB_GUID_CRC 2u
#define TB_GUID_VENDOR 4u
#define TB_GUID_PRODUCT 8u
#define TB_GUID_VERSION 12u
/* Where the name of a device without a vendor and a product begins, and
 * how many of its bytes fit before the two the backend keeps. */
#define TB_GUID_NAME 4u
#define TB_GUID_NAME_CAPACITY 11u

/* The digits of a GUID as text. */
#define TB_GUID_DIGITS 32u

/* ---------------------------------------------------------------------------
 * A joystick.
 * ------------------------------------------------------------------------- */

void tb_joystick_set_button(tb_joystick_state *joystick, size_t index, bool down)
{
    TB_ASSERT(joystick != NULL);
    if (index >= TB_JOYSTICK_BUTTON_CAPACITY)
    {
        return;
    }
    if (down)
    {
        joystick->buttons[index / 8u] |= (uint8_t)(1u << (index % 8u));
    }
    else
    {
        joystick->buttons[index / 8u] &= (uint8_t)~(1u << (index % 8u));
    }
}

bool tb_joystick_button_down(const tb_joystick_state *joystick, size_t index)
{
    TB_ASSERT(joystick != NULL);
    if (index >= TB_JOYSTICK_BUTTON_CAPACITY)
    {
        return false;
    }
    return (joystick->buttons[index / 8u] & (1u << (index % 8u))) != 0;
}

/* ---------------------------------------------------------------------------
 * GUIDs.
 * ------------------------------------------------------------------------- */

static uint16_t tb_guid_get(const tb_gamepad_guid *guid, size_t at)
{
    return (uint16_t)((uint16_t)guid->bytes[at] | ((uint16_t)guid->bytes[at + 1u] << 8u));
}

static void tb_guid_set(tb_gamepad_guid *guid, size_t at, uint16_t value)
{
    guid->bytes[at] = (uint8_t)(value & 0xffu);
    guid->bytes[at + 1u] = (uint8_t)(value >> 8u);
}

/* CRC-16 as SDL computes a name's: the reflected polynomial 0xa001, from
 * 0, a bit at a time; a name is a few dozen bytes, read once a device. */
uint16_t tb_gamepad_name_crc(const char *name)
{
    uint16_t crc = 0;

    if (name == NULL)
    {
        return 0;
    }
    for (const char *at = name; *at != '\0'; at++)
    {
        crc ^= (uint8_t)*at;
        for (unsigned bit = 0; bit < 8u; bit++)
        {
            const bool carry = (crc & 1u) != 0;
            crc = (uint16_t)(crc >> 1u);
            if (carry)
            {
                crc ^= 0xa001u;
            }
        }
    }
    return crc;
}

tb_gamepad_guid tb_gamepad_guid_make(uint16_t bus, uint16_t vendor, uint16_t product,
                                     uint16_t version, const char *name)
{
    tb_gamepad_guid guid = {0};

    tb_guid_set(&guid, TB_GUID_BUS, bus);
    tb_guid_set(&guid, TB_GUID_CRC, tb_gamepad_name_crc(name));
    if (vendor != 0)
    {
        tb_guid_set(&guid, TB_GUID_VENDOR, vendor);
        tb_guid_set(&guid, TB_GUID_PRODUCT, product);
        tb_guid_set(&guid, TB_GUID_VERSION, version);
        return guid;
    }
    if (name != NULL)
    {
        for (size_t index = 0; index < TB_GUID_NAME_CAPACITY && name[index] != '\0'; index++)
        {
            guid.bytes[TB_GUID_NAME + index] = (uint8_t)name[index];
        }
    }
    return guid;
}

void tb_gamepad_guid_text(const tb_gamepad_guid *guid, char *text)
{
    static const char digits[] = "0123456789abcdef";

    TB_ASSERT(guid != NULL && text != NULL);
    for (size_t index = 0; index < sizeof(guid->bytes); index++)
    {
        text[index * 2u] = digits[guid->bytes[index] >> 4u];
        text[index * 2u + 1u] = digits[guid->bytes[index] & 0x0fu];
    }
    text[TB_GUID_DIGITS] = '\0';
}

static bool tb_mapping_hex_digit(char character, uint8_t *value)
{
    if (character >= '0' && character <= '9')
    {
        *value = (uint8_t)(character - '0');
        return true;
    }
    if (character >= 'a' && character <= 'f')
    {
        *value = (uint8_t)(character - 'a' + 10);
        return true;
    }
    if (character >= 'A' && character <= 'F')
    {
        *value = (uint8_t)(character - 'A' + 10);
        return true;
    }
    return false;
}

/* Read hexadecimal digits, at most four, as a number; false for none, for
 * more, or for another character. */
static bool tb_mapping_hex16(const char *text, size_t length, uint16_t *value)
{
    uint16_t result = 0;

    if (length == 0 || length > 4u)
    {
        return false;
    }
    for (size_t index = 0; index < length; index++)
    {
        uint8_t digit = 0;
        if (!tb_mapping_hex_digit(text[index], &digit))
        {
            return false;
        }
        result = (uint16_t)((result << 4u) | digit);
    }
    *value = result;
    return true;
}

static bool tb_mapping_guid_parse(const char *text, size_t length, tb_gamepad_guid *guid)
{
    if (length != TB_GUID_DIGITS)
    {
        return false;
    }
    for (size_t index = 0; index < sizeof(guid->bytes); index++)
    {
        uint8_t high = 0;
        uint8_t low = 0;
        if (!tb_mapping_hex_digit(text[index * 2u], &high) ||
            !tb_mapping_hex_digit(text[index * 2u + 1u], &low))
        {
            return false;
        }
        guid->bytes[index] = (uint8_t)((high << 4u) | low);
    }
    return true;
}

/* ---------------------------------------------------------------------------
 * Reading a line.
 * ------------------------------------------------------------------------- */

static bool tb_mapping_slice_is(const char *text, size_t length, const char *word)
{
    return length == tb_str_length(word) && memcmp(text, word, length) == 0;
}

static char tb_mapping_lower(char character)
{
    return character >= 'A' && character <= 'Z' ? (char)(character - 'A' + 'a') : character;
}

/* Whether a slice is a word, whatever the case of their ASCII letters. */
static bool tb_mapping_slice_is_word(const char *text, size_t length, const char *word)
{
    if (length != tb_str_length(word))
    {
        return false;
    }
    for (size_t index = 0; index < length; index++)
    {
        if (tb_mapping_lower(text[index]) != tb_mapping_lower(word[index]))
        {
            return false;
        }
    }
    return true;
}

/* Whether a slice begins with a word; `*rest` and `*rest_length` are what
 * follows it. */
static bool tb_mapping_slice_after(const char *text, size_t length, const char *word,
                                   const char **rest, size_t *rest_length)
{
    const size_t word_length = tb_str_length(word);

    if (length < word_length || memcmp(text, word, word_length) != 0)
    {
        return false;
    }
    *rest = text + word_length;
    *rest_length = length - word_length;
    return true;
}

typedef struct tb_mapping_target
{
    const char *name;
    bool to_axis;
    uint8_t target;
} tb_mapping_target;

/* SDL's names of the standard layout. Its face buttons are named by an
 * Xbox pad's labels and mean their places: `a` is the bottom one. Its
 * paddles are numbered as an Xbox Elite pad's, P1 to P4: the upper right,
 * the upper left, the lower right, the lower left, as the player holds it. */
static const tb_mapping_target tb_mapping_targets[] = {
    {"a", false, TB_GAMEPAD_BUTTON_SOUTH},
    {"b", false, TB_GAMEPAD_BUTTON_EAST},
    {"x", false, TB_GAMEPAD_BUTTON_WEST},
    {"y", false, TB_GAMEPAD_BUTTON_NORTH},
    {"back", false, TB_GAMEPAD_BUTTON_BACK},
    {"start", false, TB_GAMEPAD_BUTTON_START},
    {"leftstick", false, TB_GAMEPAD_BUTTON_LEFT_STICK},
    {"rightstick", false, TB_GAMEPAD_BUTTON_RIGHT_STICK},
    {"leftshoulder", false, TB_GAMEPAD_BUTTON_LEFT_SHOULDER},
    {"rightshoulder", false, TB_GAMEPAD_BUTTON_RIGHT_SHOULDER},
    {"dpup", false, TB_GAMEPAD_BUTTON_DPAD_UP},
    {"dpdown", false, TB_GAMEPAD_BUTTON_DPAD_DOWN},
    {"dpleft", false, TB_GAMEPAD_BUTTON_DPAD_LEFT},
    {"dpright", false, TB_GAMEPAD_BUTTON_DPAD_RIGHT},
    {"paddle1", false, TB_GAMEPAD_BUTTON_RIGHT_PADDLE_1},
    {"paddle2", false, TB_GAMEPAD_BUTTON_LEFT_PADDLE_1},
    {"paddle3", false, TB_GAMEPAD_BUTTON_RIGHT_PADDLE_2},
    {"paddle4", false, TB_GAMEPAD_BUTTON_LEFT_PADDLE_2},
    {"leftx", true, TB_GAMEPAD_AXIS_LEFT_X},
    {"lefty", true, TB_GAMEPAD_AXIS_LEFT_Y},
    {"rightx", true, TB_GAMEPAD_AXIS_RIGHT_X},
    {"righty", true, TB_GAMEPAD_AXIS_RIGHT_Y},
    {"lefttrigger", true, TB_GAMEPAD_AXIS_LEFT_TRIGGER},
    {"righttrigger", true, TB_GAMEPAD_AXIS_RIGHT_TRIGGER},
};

static const tb_mapping_target *tb_mapping_find_target(const char *text, size_t length)
{
    for (size_t index = 0; index < sizeof(tb_mapping_targets) / sizeof(tb_mapping_targets[0]);
         index++)
    {
        if (tb_mapping_slice_is(text, length, tb_mapping_targets[index].name))
        {
            return &tb_mapping_targets[index];
        }
    }
    return NULL;
}

/* Read decimal digits from `*at`, which moves past them; false for none or
 * for a number past `limit`. */
static bool tb_mapping_decimal(const char **at, const char *end, uint32_t limit, uint32_t *value)
{
    const char *const begin = *at;
    uint32_t result = 0;

    while (*at < end && **at >= '0' && **at <= '9')
    {
        result = result * 10u + (uint32_t)(**at - '0');
        if (result > limit)
        {
            return false;
        }
        (*at)++;
    }
    *value = result;
    return *at != begin;
}

/* The largest index a source may give: more than any joystick has, and
 * small enough to be kept. */
#define TB_MAPPING_INDEX_LIMIT 9999u

/* Read a field's source into a binding: `b3`, `a2`, `+a2`, `-a2`, `a2~`,
 * `h0.4`. False for any other. */
static bool tb_mapping_parse_source(const char *text, size_t length, tb_gamepad_binding *binding)
{
    const char *at = text;
    const char *const end = text + length;
    char half = '\0';
    char kind = '\0';
    uint32_t index = 0;
    uint32_t mask = 0;

    if (at < end && (*at == '+' || *at == '-'))
    {
        half = *at;
        at++;
    }
    if (at == end)
    {
        return false;
    }
    kind = *at;
    at++;
    if (!tb_mapping_decimal(&at, end, TB_MAPPING_INDEX_LIMIT, &index))
    {
        return false;
    }
    binding->index = (uint16_t)index;
    switch (kind)
    {
    case 'b':
        binding->source = TB_GAMEPAD_SOURCE_BUTTON;
        return at == end;
    case 'h':
        if (at == end || *at != '.')
        {
            return false;
        }
        at++;
        if (!tb_mapping_decimal(&at, end, UINT8_MAX, &mask) || mask == 0)
        {
            return false;
        }
        binding->source = TB_GAMEPAD_SOURCE_HAT;
        binding->hat_mask = (uint8_t)mask;
        return at == end;
    case 'a':
        binding->source = TB_GAMEPAD_SOURCE_AXIS;
        binding->input_from = half == '\0' ? -1.0f : 0.0f;
        binding->input_to = half == '-' ? -1.0f : 1.0f;
        if (at < end && *at == '~')
        {
            const float from = binding->input_from;
            binding->input_from = binding->input_to;
            binding->input_to = from;
            at++;
        }
        return at == end;
    default:
        return false;
    }
}

/* Read one field, `target:source`, into a mapping. A field that names no
 * target the engine reads, or whose source it cannot read, is passed
 * over. */
static void tb_mapping_parse_field(const char *field, size_t length, tb_gamepad_mapping *mapping)
{
    const char *const colon = (const char *)memchr(field, ':', length);
    const tb_mapping_target *target = NULL;
    tb_gamepad_binding binding = TB_ZERO;
    const char *name = field;
    size_t name_length = 0;
    char half = '\0';

    if (colon == NULL || colon == field || mapping->count == TB_GAMEPAD_BINDING_CAPACITY)
    {
        return;
    }
    name_length = (size_t)(colon - field);
    if (*name == '+' || *name == '-')
    {
        half = *name;
        name++;
        name_length--;
    }
    target = tb_mapping_find_target(name, name_length);
    if (target == NULL ||
        !tb_mapping_parse_source(colon + 1, length - (size_t)(colon + 1 - field), &binding))
    {
        return;
    }
    binding.to_axis = target->to_axis;
    binding.target = target->target;
    if (target->to_axis)
    {
        const bool trigger = target->target == TB_GAMEPAD_AXIS_LEFT_TRIGGER ||
                             target->target == TB_GAMEPAD_AXIS_RIGHT_TRIGGER;
        binding.output_from = trigger || half != '\0' ? 0.0f : -1.0f;
        binding.output_to = !trigger && half == '-' ? -1.0f : 1.0f;
    }
    mapping->bindings[mapping->count] = binding;
    mapping->count++;
}

/* The head of a line: its GUID, with a CRC it held moved out, and where
 * its name and its fields are. False for a line that is no mapping. */
typedef struct tb_mapping_head
{
    tb_gamepad_guid guid;
    uint16_t crc;
    const char *name;
    size_t name_length;
    const char *fields; /* After the name's comma; may be the line's end. */
    size_t fields_length;
} tb_mapping_head;

static bool tb_mapping_parse_head(const char *line, size_t length, tb_mapping_head *head)
{
    const char *const end = line + length;
    const char *guid_end = NULL;
    const char *name_end = NULL;

    *head = TB_LITERAL(tb_mapping_head) TB_ZERO;
    if (length == 0 || line[0] == '#')
    {
        return false;
    }
    guid_end = (const char *)memchr(line, ',', length);
    if (guid_end == NULL || !tb_mapping_guid_parse(line, (size_t)(guid_end - line), &head->guid))
    {
        return false;
    }
    /* Older lines hold the name's CRC in the GUID; it is asked for like a
     * `crc:` field's, and the GUID is compared without it. */
    head->crc = tb_guid_get(&head->guid, TB_GUID_CRC);
    tb_guid_set(&head->guid, TB_GUID_CRC, 0);
    head->name = guid_end + 1;
    name_end = (const char *)memchr(head->name, ',', (size_t)(end - head->name));
    if (name_end == NULL)
    {
        return false;
    }
    head->name_length = (size_t)(name_end - head->name);
    head->fields = name_end + 1;
    head->fields_length = (size_t)(end - head->fields);
    return true;
}

/* The hints of lines written for SDL 2, whose face buttons are named by the
 * labels of a Nintendo pad, where A is on the right, or of a GameCube pad,
 * where B and X change places. A hint with `!` before its name says the
 * line is by place already. */
#define TB_MAPPING_LABELS_HINT "SDL_GAMECONTROLLER_USE_BUTTON_LABELS"
#define TB_MAPPING_GAMECUBE_HINT "SDL_GAMECONTROLLER_USE_GAMECUBE_LABELS"

/* Give each of two buttons the other's sources. */
static void tb_mapping_swap(tb_gamepad_mapping *mapping, tb_gamepad_button first,
                            tb_gamepad_button second)
{
    for (size_t index = 0; index < mapping->count; index++)
    {
        tb_gamepad_binding *const binding = &mapping->bindings[index];
        if (binding->to_axis)
        {
            continue;
        }
        if (binding->target == (uint8_t)first)
        {
            binding->target = (uint8_t)second;
        }
        else if (binding->target == (uint8_t)second)
        {
            binding->target = (uint8_t)first;
        }
    }
}

bool tb_gamepad_mapping_parse(const char *line, size_t length, tb_gamepad_mapping_line *parsed)
{
    tb_mapping_head head = TB_ZERO;
    const char *field = NULL;
    const char *end = NULL;
    bool labels = false;
    bool gamecube = false;

    TB_ASSERT(line != NULL || length == 0);
    TB_ASSERT(parsed != NULL);
    *parsed = TB_LITERAL(tb_gamepad_mapping_line) TB_ZERO;
    /* A line read from a file made on Windows ends in a carriage return. */
    while (length > 0 && (line[length - 1u] == '\r' || line[length - 1u] == '\n'))
    {
        length--;
    }
    if (!tb_mapping_parse_head(line, length, &head))
    {
        return false;
    }
    parsed->guid = head.guid;
    parsed->crc = head.crc;
    tb_gamepad_copy_name(parsed->mapping.name, head.name, head.name_length);
    field = head.fields;
    end = head.fields + head.fields_length;
    while (field < end)
    {
        const char *field_end = (const char *)memchr(field, ',', (size_t)(end - field));
        const char *value = NULL;
        size_t value_length = 0;
        size_t field_length = 0;
        if (field_end == NULL)
        {
            field_end = end;
        }
        field_length = (size_t)(field_end - field);
        if (tb_mapping_slice_after(field, field_length, "platform:", &value, &value_length))
        {
            parsed->platform = value;
            parsed->platform_length = value_length;
        }
        else if (tb_mapping_slice_after(field, field_length, "crc:", &value, &value_length))
        {
            uint16_t crc = 0;
            if (tb_mapping_hex16(value, value_length, &crc))
            {
                parsed->crc = crc;
            }
        }
        else if (tb_mapping_slice_after(field, field_length, "hint:", &value, &value_length))
        {
            const char *rest = NULL;
            size_t rest_length = 0;
            labels = labels || tb_mapping_slice_after(value, value_length, TB_MAPPING_LABELS_HINT,
                                                      &rest, &rest_length);
            gamecube =
                gamecube || tb_mapping_slice_after(value, value_length, TB_MAPPING_GAMECUBE_HINT,
                                                   &rest, &rest_length);
        }
        else
        {
            tb_mapping_parse_field(field, field_length, &parsed->mapping);
        }
        field = field_end < end ? field_end + 1 : end;
    }
    if (labels)
    {
        tb_mapping_swap(&parsed->mapping, TB_GAMEPAD_BUTTON_SOUTH, TB_GAMEPAD_BUTTON_EAST);
        tb_mapping_swap(&parsed->mapping, TB_GAMEPAD_BUTTON_WEST, TB_GAMEPAD_BUTTON_NORTH);
    }
    else if (gamecube)
    {
        tb_mapping_swap(&parsed->mapping, TB_GAMEPAD_BUTTON_EAST, TB_GAMEPAD_BUTTON_WEST);
    }
    return parsed->mapping.count > 0;
}

/* ---------------------------------------------------------------------------
 * Applying a mapping.
 * ------------------------------------------------------------------------- */

static float tb_mapping_magnitude(float value)
{
    return value < 0.0f ? -value : value;
}

static float tb_mapping_clamp(float value, float lowest, float highest)
{
    if (value < lowest)
    {
        return lowest;
    }
    if (value > highest)
    {
        return highest;
    }
    return value;
}

/* What a binding's source gives now: whether it gives anything, whether it
 * is down as a button, and, for an axis read into an axis, how far along
 * its part it is, from 0 to 1. */
typedef struct tb_mapping_reading
{
    bool active;
    bool down;
    bool analog;
    float along;
} tb_mapping_reading;

static tb_mapping_reading tb_mapping_read_axis(const tb_gamepad_binding *binding,
                                               const tb_joystick_state *joystick)
{
    const float from = binding->input_from;
    const float to = binding->input_to;
    const float lowest = from < to ? from : to;
    const float highest = from < to ? to : from;
    const float middle = from + (to - from) / 2.0f;
    tb_mapping_reading reading = {0};
    float value = 0.0f;

    if (binding->index >= TB_JOYSTICK_AXIS_CAPACITY)
    {
        return reading;
    }
    value = joystick->axes[binding->index];
    /* A half of an axis gives nothing while the axis is in its other half. */
    if (value < lowest || value > highest)
    {
        return reading;
    }
    reading.active = true;
    reading.analog = true;
    reading.along = (value - from) / (to - from);
    reading.down = to < from ? value <= middle : value >= middle;
    return reading;
}

static tb_mapping_reading tb_mapping_read(const tb_gamepad_binding *binding,
                                          const tb_joystick_state *joystick)
{
    tb_mapping_reading reading = {.active = true};

    switch (binding->source)
    {
    case TB_GAMEPAD_SOURCE_BUTTON:
        reading.down = tb_joystick_button_down(joystick, binding->index);
        return reading;
    case TB_GAMEPAD_SOURCE_HAT:
        reading.down = binding->index < TB_JOYSTICK_HAT_CAPACITY &&
                       (joystick->hats[binding->index] & binding->hat_mask) != 0;
        return reading;
    case TB_GAMEPAD_SOURCE_AXIS:
        return tb_mapping_read_axis(binding, joystick);
    default:
        return TB_LITERAL(tb_mapping_reading){0};
    }
}

void tb_gamepad_mapping_apply(const tb_gamepad_mapping *mapping, const tb_joystick_state *joystick,
                              tb_gamepad_state *state)
{
    /* The axes in SDL's sense, a stick's Y down positive; of the bindings
     * that give an axis, as its two halves do, the one furthest from rest
     * is the axis's value. */
    float axes[TB_GAMEPAD_AXIS_COUNT] = {0};

    TB_ASSERT(mapping != NULL && joystick != NULL && state != NULL);
    TB_ASSERT(mapping->count <= TB_GAMEPAD_BINDING_CAPACITY);
    state->buttons = 0;
    for (size_t index = 0; index < mapping->count; index++)
    {
        const tb_gamepad_binding *const binding = &mapping->bindings[index];
        const tb_mapping_reading reading = tb_mapping_read(binding, joystick);
        float along = 0.0f;
        float value = 0.0f;
        if (!reading.active)
        {
            continue;
        }
        if (!binding->to_axis)
        {
            if (reading.down)
            {
                state->buttons |= 1u << binding->target;
            }
            continue;
        }
        /* A button or a hat gives the far end of its part while down, and
         * nothing while up. */
        if (!reading.analog && !reading.down)
        {
            continue;
        }
        along = reading.analog ? reading.along : 1.0f;
        value = binding->output_from + along * (binding->output_to - binding->output_from);
        if (tb_mapping_magnitude(value) > tb_mapping_magnitude(axes[binding->target]))
        {
            axes[binding->target] = value;
        }
    }
    state->axes[TB_GAMEPAD_AXIS_LEFT_X] =
        tb_mapping_clamp(axes[TB_GAMEPAD_AXIS_LEFT_X], -1.0f, 1.0f);
    state->axes[TB_GAMEPAD_AXIS_LEFT_Y] =
        tb_mapping_clamp(-axes[TB_GAMEPAD_AXIS_LEFT_Y], -1.0f, 1.0f);
    state->axes[TB_GAMEPAD_AXIS_RIGHT_X] =
        tb_mapping_clamp(axes[TB_GAMEPAD_AXIS_RIGHT_X], -1.0f, 1.0f);
    state->axes[TB_GAMEPAD_AXIS_RIGHT_Y] =
        tb_mapping_clamp(-axes[TB_GAMEPAD_AXIS_RIGHT_Y], -1.0f, 1.0f);
    state->axes[TB_GAMEPAD_AXIS_LEFT_TRIGGER] =
        tb_mapping_clamp(axes[TB_GAMEPAD_AXIS_LEFT_TRIGGER], 0.0f, 1.0f);
    state->axes[TB_GAMEPAD_AXIS_RIGHT_TRIGGER] =
        tb_mapping_clamp(axes[TB_GAMEPAD_AXIS_RIGHT_TRIGGER], 0.0f, 1.0f);
}

/* ---------------------------------------------------------------------------
 * A set of mappings.
 * ------------------------------------------------------------------------- */

/* A line a set keeps: what finds it, and where it is. */
typedef struct tb_mapping_entry
{
    tb_gamepad_guid guid; /* Without its CRC. */
    uint16_t crc;         /* 0 for any name. */
    tb_gamepad_mapping_source source;
    const char *line;
    size_t length;
} tb_mapping_entry;

struct tb_gamepad_mappings
{
    char *platform;
    /* tb_mapping_entry, one for a GUID and a CRC, in the order their first
     * lines were added, which is the order they are asked in. */
    tb_array *entries;
    tb_array *texts; /* char *, the texts copied, which the entries point into. */
};

/* What macOS is called by lines written for SDL 3, beside the database's
 * "Mac OS X". */
#define TB_MAPPING_MACOS "Mac OS X"
#define TB_MAPPING_MACOS_NOW "macOS"

tb_gamepad_mappings *tb_gamepad_mappings_create(const char *platform)
{
    tb_gamepad_mappings *const mappings = (tb_gamepad_mappings *)tb_calloc(1, sizeof(*mappings));

    TB_ASSERT(platform != NULL);
    mappings->platform = tb_str_dup(NULL, platform);
    mappings->entries = TB_ARRAY_CREATE(NULL, tb_mapping_entry);
    mappings->texts = TB_ARRAY_CREATE(NULL, char *);
    return mappings;
}

void tb_gamepad_mappings_destroy(tb_gamepad_mappings *mappings)
{
    if (mappings == NULL)
    {
        return;
    }
    for (size_t index = 0; index < tb_array_length(mappings->texts); index++)
    {
        tb_free(*TB_ARRAY_AT(mappings->texts, char *, index));
    }
    tb_array_destroy(mappings->texts);
    tb_array_destroy(mappings->entries);
    tb_str_free(NULL, mappings->platform);
    tb_free(mappings);
}

static bool tb_mappings_platform_is(const tb_gamepad_mappings *mappings, const char *platform,
                                    size_t length)
{
    if (tb_mapping_slice_is_word(platform, length, mappings->platform))
    {
        return true;
    }
    return tb_str_equal(mappings->platform, TB_MAPPING_MACOS) &&
           tb_mapping_slice_is_word(platform, length, TB_MAPPING_MACOS_NOW);
}

static tb_mapping_entry *tb_mappings_entry(const tb_gamepad_mappings *mappings,
                                           const tb_gamepad_guid *guid, uint16_t crc)
{
    for (size_t index = 0; index < tb_array_length(mappings->entries); index++)
    {
        tb_mapping_entry *const entry = TB_ARRAY_AT(mappings->entries, tb_mapping_entry, index);
        if (entry->crc == crc && memcmp(entry->guid.bytes, guid->bytes, sizeof(guid->bytes)) == 0)
        {
            return entry;
        }
    }
    return NULL;
}

/* Keep a line when it is a mapping of the set's platform, or of none. A
 * line of a GUID and a CRC the set has takes the first's place, unless
 * that one was added and this one is the database's. */
static bool tb_mappings_keep(tb_gamepad_mappings *mappings, const char *line, size_t length,
                             tb_gamepad_mapping_source source)
{
    tb_gamepad_mapping_line parsed = TB_ZERO;
    tb_mapping_entry entry = TB_ZERO;
    tb_mapping_entry *existing = NULL;

    if (!tb_gamepad_mapping_parse(line, length, &parsed))
    {
        return false;
    }
    if (parsed.platform_length != 0 &&
        !tb_mappings_platform_is(mappings, parsed.platform, parsed.platform_length))
    {
        return false;
    }
    entry = TB_LITERAL(tb_mapping_entry){
        .guid = parsed.guid, .crc = parsed.crc, .source = source, .line = line, .length = length};
    existing = tb_mappings_entry(mappings, &parsed.guid, parsed.crc);
    if (existing == NULL)
    {
        (void)tb_array_push(mappings->entries, &entry);
        return true;
    }
    if (existing->source == TB_GAMEPAD_MAPPING_ADDED && source != TB_GAMEPAD_MAPPING_ADDED)
    {
        return false;
    }
    *existing = entry;
    return true;
}

size_t tb_gamepad_mappings_add(tb_gamepad_mappings *mappings, const char *text, size_t length,
                               tb_gamepad_mapping_source source, bool borrowed)
{
    const char *kept = text;
    const char *line = NULL;
    const char *end = NULL;
    size_t count = 0;

    TB_ASSERT(mappings != NULL);
    TB_ASSERT(text != NULL || length == 0);
    if (length == 0)
    {
        return 0;
    }
    if (!borrowed)
    {
        char *const copy = (char *)tb_malloc(length);
        memcpy(copy, text, length);
        (void)tb_array_push(mappings->texts, &copy);
        kept = copy;
    }
    line = kept;
    end = kept + length;
    while (line < end)
    {
        const char *line_end = (const char *)memchr(line, '\n', (size_t)(end - line));
        if (line_end == NULL)
        {
            line_end = end;
        }
        if (tb_mappings_keep(mappings, line, (size_t)(line_end - line), source))
        {
            count++;
        }
        line = line_end < end ? line_end + 1 : end;
    }
    return count;
}

size_t tb_gamepad_mappings_count(const tb_gamepad_mappings *mappings)
{
    TB_ASSERT(mappings != NULL);
    return tb_array_length(mappings->entries);
}

/* How a device's GUID is compared with a line's. */
typedef struct tb_mappings_query
{
    tb_gamepad_guid guid; /* The device's, without its CRC. */
    uint16_t crc;         /* The CRC a line must ask for; 0 for a line that asks for none. */
    bool any_version;
} tb_mappings_query;

static bool tb_mappings_same(const tb_mappings_query *query, const tb_mapping_entry *entry)
{
    tb_gamepad_guid wanted = query->guid;
    tb_gamepad_guid given = entry->guid;

    if (query->any_version)
    {
        tb_guid_set(&wanted, TB_GUID_VERSION, 0);
        tb_guid_set(&given, TB_GUID_VERSION, 0);
    }
    return entry->crc == query->crc && memcmp(wanted.bytes, given.bytes, sizeof(wanted.bytes)) == 0;
}

/* The first line a query finds. */
static const tb_mapping_entry *tb_mappings_search(const tb_gamepad_mappings *mappings,
                                                  const tb_mappings_query *query)
{
    for (size_t index = 0; index < tb_array_length(mappings->entries); index++)
    {
        const tb_mapping_entry *const entry =
            TB_ARRAY_AT(mappings->entries, tb_mapping_entry, index);
        if (tb_mappings_same(query, entry))
        {
            return entry;
        }
    }
    return NULL;
}

bool tb_gamepad_mappings_find(const tb_gamepad_mappings *mappings, const tb_gamepad_guid *guid,
                              bool any_version, tb_gamepad_mapping *mapping,
                              tb_gamepad_mapping_match *match)
{
    /* SDL's order: the device's own line, by its version and its name's
     * CRC; its version's line for any name; then, for a device with a
     * vendor and a product, the same two whatever the version. A GUID made
     * of a name has no version to leave out. */
    tb_mappings_query query = TB_ZERO;
    uint16_t crc = 0;
    size_t count = 2;

    TB_ASSERT(mappings != NULL && guid != NULL && mapping != NULL);
    crc = tb_guid_get(guid, TB_GUID_CRC);
    if (any_version && tb_guid_get(guid, TB_GUID_VENDOR) != 0 &&
        tb_guid_get(guid, TB_GUID_PRODUCT) != 0)
    {
        count = 4;
    }
    query.guid = *guid;
    tb_guid_set(&query.guid, TB_GUID_CRC, 0);
    for (size_t pass = 0; pass < count; pass++)
    {
        const tb_mapping_entry *entry = NULL;
        tb_gamepad_mapping_line parsed = TB_ZERO;
        query.crc = pass % 2u == 0 ? crc : 0;
        query.any_version = pass >= 2u;
        /* A device without a name has no CRC, and its two passes are one. */
        if (pass % 2u == 0 && crc == 0)
        {
            continue;
        }
        entry = tb_mappings_search(mappings, &query);
        if (entry == NULL || !tb_gamepad_mapping_parse(entry->line, entry->length, &parsed))
        {
            continue;
        }
        *mapping = parsed.mapping;
        if (match != NULL)
        {
            *match = TB_LITERAL(tb_gamepad_mapping_match){.source = entry->source,
                                                          .any_version = query.any_version};
        }
        return true;
    }
    return false;
}
