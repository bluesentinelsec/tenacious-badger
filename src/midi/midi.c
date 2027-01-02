#include "badger/midi.h"

#include "badger/assert.h"
#include "badger/language.h"

#define STATUS 0x80u
#define EXCLUSIVE 0xF0u
#define EXCLUSIVE_END 0xF7u
#define REAL_TIME 0xF8u
#define DATA 0x7Fu

static const char *const kind_names[] = {
    "note off",       "note on",
    "key pressure",   "control",
    "program",        "channel pressure",
    "bend",           "system exclusive",
    "time code",      "song position",
    "song select",    "tune request",
    "clock",          "start",
    "continue",       "stop",
    "active sensing", "reset",
};

const char *tb_midi_kind_name(tb_midi_kind kind)
{
    return (unsigned)kind <= (unsigned)TB_MIDI_RESET ? kind_names[kind] : "unknown";
}

/* What a first byte begins, and how many bytes follow it. False for one that means nothing. */
static bool kind_of(uint8_t status, tb_midi_kind *kind, size_t *data)
{
    static const tb_midi_kind channel_kinds[] = {
        TB_MIDI_NOTE_OFF, TB_MIDI_NOTE_ON,          TB_MIDI_KEY_PRESSURE, TB_MIDI_CONTROL,
        TB_MIDI_PROGRAM,  TB_MIDI_CHANNEL_PRESSURE, TB_MIDI_BEND};
    if (status < EXCLUSIVE)
    {
        *kind = channel_kinds[(status >> 4) - 8];
        *data = *kind == TB_MIDI_PROGRAM || *kind == TB_MIDI_CHANNEL_PRESSURE ? 1 : 2;
        return true;
    }
    *data = 0;
    switch (status)
    {
    case 0xF1:
        *kind = TB_MIDI_TIME_CODE;
        *data = 1;
        return true;
    case 0xF2:
        *kind = TB_MIDI_SONG_POSITION;
        *data = 2;
        return true;
    case 0xF3:
        *kind = TB_MIDI_SONG_SELECT;
        *data = 1;
        return true;
    case 0xF6:
        *kind = TB_MIDI_TUNE_REQUEST;
        return true;
    case 0xF8:
        *kind = TB_MIDI_CLOCK;
        return true;
    case 0xFA:
        *kind = TB_MIDI_START;
        return true;
    case 0xFB:
        *kind = TB_MIDI_CONTINUE;
        return true;
    case 0xFC:
        *kind = TB_MIDI_STOP;
        return true;
    case 0xFE:
        *kind = TB_MIDI_ACTIVE_SENSING;
        return true;
    case 0xFF:
        *kind = TB_MIDI_RESET;
        return true;
    default:
        return false;
    }
}

static tb_midi_message message_of(const tb_midi_parser *parser, tb_midi_kind kind)
{
    const uint16_t both = (uint16_t)(parser->data[0] | (parser->data[1] << 7));
    tb_midi_message made = {.kind = kind, .time = parser->time};
    made.channel = parser->status < EXCLUSIVE ? (uint8_t)(parser->status & 0x0Fu) : 0;
    if (kind == TB_MIDI_BEND || kind == TB_MIDI_SONG_POSITION)
    {
        made.value = both;
    }
    else if (kind == TB_MIDI_CHANNEL_PRESSURE || kind == TB_MIDI_TIME_CODE)
    {
        made.value = parser->data[0];
    }
    else
    {
        made.number = parser->data[0];
        made.value = parser->data[1];
    }
    return made;
}

static bool take_status(tb_midi_parser *parser, uint8_t byte, uint64_t time,
                        tb_midi_message *message)
{
    tb_midi_kind kind = TB_MIDI_RESET;
    size_t data = 0;
    if (byte >= REAL_TIME)
    {
        /* These come between the bytes of others, and change nothing of them. */
        if (!kind_of(byte, &kind, &data))
        {
            return false;
        }
        if (kind == TB_MIDI_RESET)
        {
            *parser = TB_LITERAL(tb_midi_parser){.status = 0};
        }
        *message = TB_LITERAL(tb_midi_message){.kind = kind, .time = time};
        return true;
    }
    const bool ends = byte == EXCLUSIVE_END && parser->is_exclusive && !parser->is_too_long;
    parser->is_exclusive = byte == EXCLUSIVE;
    parser->is_too_long = false;
    parser->count = 0;
    parser->data[0] = 0;
    parser->data[1] = 0;
    parser->status = 0;
    if (ends)
    {
        *message = TB_LITERAL(tb_midi_message){.kind = TB_MIDI_SYSTEM_EXCLUSIVE,
                                               .time = parser->time,
                                               .bytes = parser->exclusive,
                                               .length = parser->length};
        return true;
    }
    parser->time = time;
    parser->length = 0;
    parser->is_running = false;
    if (byte == EXCLUSIVE || !kind_of(byte, &kind, &data))
    {
        return false;
    }
    parser->status = data > 0 ? byte : 0;
    if (data == 0)
    {
        *message = TB_LITERAL(tb_midi_message){.kind = kind, .time = time};
    }
    return data == 0;
}

bool tb_midi_parser_take(tb_midi_parser *parser, uint8_t byte, uint64_t time,
                         tb_midi_message *message)
{
    tb_midi_kind kind = TB_MIDI_RESET;
    size_t data = 0;
    TB_ASSERT(parser != NULL);
    TB_ASSERT(message != NULL);
    if ((byte & STATUS) != 0)
    {
        return take_status(parser, byte, time, message);
    }
    if (parser->is_exclusive)
    {
        if (parser->length == TB_MIDI_MOST_EXCLUSIVE)
        {
            parser->is_too_long = true;
            return false;
        }
        parser->exclusive[parser->length] = byte;
        parser->length++;
        return false;
    }
    if (parser->status == 0 || !kind_of(parser->status, &kind, &data))
    {
        return false;
    }
    if (parser->count == 0 && parser->is_running)
    {
        /* Another message of the same first byte, which is not sent again. */
        parser->time = time;
    }
    parser->data[parser->count] = byte;
    parser->count++;
    if (parser->count < data)
    {
        return false;
    }
    *message = message_of(parser, kind);
    parser->count = 0;
    parser->is_running = true;
    if (parser->status >= EXCLUSIVE)
    {
        parser->status = 0;
    }
    return true;
}

size_t tb_midi_encode(const tb_midi_message *message, uint8_t *bytes, size_t room)
{
    static const uint8_t statuses[] = {0x80, 0x90, 0xA0, 0xB0, 0xC0, 0xD0, 0xE0, 0xF0, 0xF1,
                                       0xF2, 0xF3, 0xF6, 0xF8, 0xFA, 0xFB, 0xFC, 0xFE, 0xFF};
    tb_midi_kind unused = TB_MIDI_RESET;
    size_t data = 0;
    TB_ASSERT(message != NULL);
    TB_ASSERT(bytes != NULL || room == 0);
    TB_ASSERT((unsigned)message->kind <= (unsigned)TB_MIDI_RESET);
    uint8_t status = statuses[message->kind];
    if (message->kind == TB_MIDI_SYSTEM_EXCLUSIVE)
    {
        if (room < 2 || message->length > room - 2)
        {
            return 0;
        }
        bytes[0] = status;
        for (size_t index = 0; index < message->length; index++)
        {
            bytes[index + 1] = (uint8_t)(message->bytes[index] & DATA);
        }
        bytes[message->length + 1] = EXCLUSIVE_END;
        return message->length + 2;
    }
    status = status < EXCLUSIVE ? (uint8_t)(status | (message->channel & 0x0Fu)) : status;
    (void)kind_of(status, &unused, &data);
    if (room < data + 1)
    {
        return 0;
    }
    const bool is_wide = message->kind == TB_MIDI_BEND || message->kind == TB_MIDI_SONG_POSITION;
    const bool is_value =
        message->kind == TB_MIDI_CHANNEL_PRESSURE || message->kind == TB_MIDI_TIME_CODE;
    TB_ASSERT(bytes != NULL);
    bytes[0] = status;
    if (data > 0)
    {
        bytes[1] = (uint8_t)((is_wide || is_value ? message->value : message->number) & DATA);
    }
    if (data > 1)
    {
        bytes[2] = (uint8_t)((is_wide ? message->value >> 7 : message->value) & DATA);
    }
    return data + 1;
}

tb_midi_message tb_midi_note_on(uint8_t channel, uint8_t key, uint8_t velocity)
{
    return TB_LITERAL(tb_midi_message){
        .kind = TB_MIDI_NOTE_ON, .channel = channel, .number = key, .value = velocity};
}

tb_midi_message tb_midi_note_off(uint8_t channel, uint8_t key)
{
    return TB_LITERAL(tb_midi_message){
        .kind = TB_MIDI_NOTE_OFF, .channel = channel, .number = key, .value = 64};
}

tb_midi_message tb_midi_control(uint8_t channel, uint8_t controller, uint8_t value)
{
    return TB_LITERAL(tb_midi_message){
        .kind = TB_MIDI_CONTROL, .channel = channel, .number = controller, .value = value};
}

tb_midi_message tb_midi_bend(uint8_t channel, uint16_t value)
{
    return TB_LITERAL(tb_midi_message){.kind = TB_MIDI_BEND, .channel = channel, .value = value};
}
