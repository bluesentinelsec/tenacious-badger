/* Standard MIDI Files read as sequences. Nothing in a file is trusted: every length is checked
 * against the bytes that there are. */
#include "badger/midi_file.h"

#include "badger/assert.h"
#include "badger/fmt.h"
#include "badger/language.h"
#include "badger/midi.h"
#include "badger/utf8.h"

#include "../core/blocks.h"

#include <string.h>

#define CHANNELS 16
#define KEYS 128
#define NO_TRACK SIZE_MAX
#define NO_NOTE SIZE_MAX
#define NO_PARAMETER 0x3FFF

/* A note that waits for its end. Those of one key wait in the order that they began. */
typedef struct open_note
{
    uint64_t begun;
    uint8_t velocity;
    size_t next;
} open_note;

typedef struct channel_reader
{
    size_t track; /* Of the sequence, or NO_TRACK until something happens on it. */
    size_t first[KEYS];
    size_t last[KEYS];
    float volume;
    float expression;
    float range;
    uint16_t parameter;
} channel_reader;

typedef struct midi_reader
{
    tb_blocks blocks;
    const uint8_t *bytes;
    size_t length;
    size_t at;
    size_t end; /* Of the chunk. */
    tb_sequence *sequence;
    tb_sequence_result result;
    tb_sound_file_error *error;
    /* A quarter is `quarter` ticks; where time is in seconds, `quarter` / `over` of them. */
    int64_t quarter;
    int64_t over;
    bool is_seconds;
    open_note *open;
    size_t open_count;
    size_t open_room;
    size_t open_free;
    char name[TB_SEQUENCE_NAME_SIZE];
    channel_reader channels[CHANNELS];
} midi_reader;

static bool fail(midi_reader *in, tb_sequence_result result, const char *why)
{
    in->result = result;
    (void)tb_fmt_buffer(in->error->message, sizeof(in->error->message), "%s, at byte %zu", why,
                        in->at);
    return false;
}

static bool take(midi_reader *in, tb_sequence_result result)
{
    return result == TB_SEQUENCE_OK ||
           fail(in, result,
                result == TB_SEQUENCE_TOO_LARGE ? "more than a sequence holds"
                                                : "something that cannot be played");
}

static uint32_t number_at(const uint8_t *bytes, size_t size)
{
    uint32_t value = 0;
    for (size_t index = 0; index < size; index++)
    {
        value = (value << 8) | bytes[index];
    }
    return value;
}

/* A number of one to four bytes, of seven bits each. */
static bool read_length(midi_reader *in, uint32_t *value)
{
    *value = 0;
    for (size_t index = 0; index < 4; index++)
    {
        if (in->at == in->end)
        {
            return fail(in, TB_SEQUENCE_MALFORMED, "a track ends in the middle of a number");
        }
        const uint8_t byte = in->bytes[in->at];
        in->at++;
        *value = (*value << 7) | (byte & 0x7Fu);
        if ((byte & 0x80u) == 0)
        {
            return true;
        }
    }
    return fail(in, TB_SEQUENCE_MALFORMED, "a number of more than four bytes");
}

/* A time in ticks, in quarters. */
static bool time_of(midi_reader *in, uint64_t ticks, tb_fraction *time)
{
    const int64_t over = in->over;
    return (ticks <= (uint64_t)(INT64_MAX / over) &&
            tb_fraction_make((int64_t)ticks * over, in->quarter, time)) ||
           fail(in, TB_SEQUENCE_TOO_LARGE, "a time too long");
}

/* ---------------------------------------------------------------------------
 * What happens on a channel.
 * ------------------------------------------------------------------------- */

static void begin_channels(midi_reader *in)
{
    for (size_t index = 0; index < CHANNELS; index++)
    {
        channel_reader *const channel = &in->channels[index];
        *channel = TB_LITERAL(channel_reader){.track = NO_TRACK,
                                              .volume = 1.0f,
                                              .expression = 1.0f,
                                              .range = 2.0f,
                                              .parameter = NO_PARAMETER};
        for (size_t key = 0; key < KEYS; key++)
        {
            channel->first[key] = NO_NOTE;
            channel->last[key] = NO_NOTE;
        }
    }
    in->open_count = 0;
    in->open_free = NO_NOTE;
    memset(in->name, 0, sizeof(in->name));
}

static bool add_change(midi_reader *in, size_t track, uint64_t ticks, tb_music_event_kind kind,
                       uint32_t index, float value)
{
    tb_sequence_change change = {.length = TB_FRACTION_ZERO};
    if (!time_of(in, ticks, &change.at))
    {
        return false;
    }
    change.kind = kind;
    change.index = index;
    change.value = value;
    return take(in, tb_sequence_add_change(in->sequence, track, &change));
}

/* The track of a channel, made when it is first needed. */
static bool track_of(midi_reader *in, size_t index, size_t *track)
{
    channel_reader *const channel = &in->channels[index];
    if (channel->track == NO_TRACK)
    {
        if (!take(in, tb_sequence_add_track(in->sequence, in->name, &channel->track)) ||
            (index == TB_MIDI_DRUM_CHANNEL &&
             !add_change(in, channel->track, 0, TB_MUSIC_INSTRUMENT, TB_MIDI_FILE_DRUMS, 0.0f)))
        {
            return false;
        }
    }
    *track = channel->track;
    return true;
}

static void begin_note(midi_reader *in, channel_reader *channel, const tb_midi_message *message)
{
    size_t made = in->open_free;
    if (made != NO_NOTE)
    {
        in->open_free = in->open[made].next;
    }
    else
    {
        if (in->open_count == in->open_room)
        {
            in->open_room = in->open_room + in->open_room / 2 + 64;
            in->open = (open_note *)tb_blocks_realloc_array(&in->blocks, in->open, in->open_room,
                                                            sizeof(*in->open));
        }
        made = in->open_count;
        in->open_count++;
    }
    in->open[made] = TB_LITERAL(open_note){
        .begun = message->time, .velocity = (uint8_t)message->value, .next = NO_NOTE};
    if (channel->first[message->number] == NO_NOTE)
    {
        channel->first[message->number] = made;
    }
    else
    {
        in->open[channel->last[message->number]].next = made;
    }
    channel->last[message->number] = made;
}

static bool end_note(midi_reader *in, channel_reader *channel, uint8_t key, uint64_t ticks)
{
    const size_t index = channel->first[key];
    tb_sequence_note note = {.at = TB_FRACTION_ZERO, .length = TB_FRACTION_ZERO};
    if (index == NO_NOTE)
    {
        return true; /* Files end notes that never began. */
    }
    const open_note ended = in->open[index];
    channel->first[key] = ended.next;
    in->open[index].next = in->open_free;
    in->open_free = index;
    /* One that ends as it begins is still heard, as a drum is. */
    const uint64_t length = ticks > ended.begun ? ticks - ended.begun : 1;
    if (!time_of(in, ended.begun, &note.at) || !time_of(in, length, &note.length))
    {
        return false;
    }
    note.note = (float)key;
    note.velocity = (float)ended.velocity / 127.0f;
    return take(in, tb_sequence_add_note(in->sequence, channel->track, &note));
}

static bool end_notes(midi_reader *in, uint64_t ticks)
{
    for (size_t index = 0; index < CHANNELS; index++)
    {
        for (size_t key = 0; key < KEYS; key++)
        {
            while (in->channels[index].first[key] != NO_NOTE)
            {
                if (!end_note(in, &in->channels[index], (uint8_t)key, ticks))
                {
                    return false;
                }
            }
        }
    }
    return true;
}

static bool add_parameter(midi_reader *in, size_t track, const tb_midi_message *message)
{
    char name[8] = {0};
    uint32_t number = 0;
    (void)tb_fmt_buffer(name, sizeof(name), "cc%u", (unsigned)message->number);
    return take(in, tb_sequence_parameter(in->sequence, track, name, &number)) &&
           add_change(in, track, message->time, TB_MUSIC_PARAMETER, number,
                      (float)message->value / 127.0f);
}

static bool take_control(midi_reader *in, channel_reader *channel, const tb_midi_message *message)
{
    const float share = (float)message->value / 127.0f;
    const uint64_t at = message->time;
    switch (message->number)
    {
    case TB_MIDI_CONTROLLER_MODULATION:
        return add_change(in, channel->track, at, TB_MUSIC_MODULATION, 0, share);
    case TB_MIDI_CONTROLLER_VOLUME:
        channel->volume = share;
        return add_change(in, channel->track, at, TB_MUSIC_EXPRESSION, 0,
                          channel->volume * channel->expression);
    case TB_MIDI_CONTROLLER_EXPRESSION:
        channel->expression = share;
        return add_change(in, channel->track, at, TB_MUSIC_EXPRESSION, 0,
                          channel->volume * channel->expression);
    case TB_MIDI_CONTROLLER_SUSTAIN:
        return add_change(in, channel->track, at, TB_MUSIC_SUSTAIN, 0,
                          message->value >= 64 ? 1.0f : 0.0f);
    case TB_MIDI_CONTROLLER_REGISTERED:
        channel->parameter =
            (uint16_t)((channel->parameter & 0x7Fu) | ((unsigned)message->value << 7));
        return true;
    case TB_MIDI_CONTROLLER_REGISTERED_FINE:
        channel->parameter = (uint16_t)((channel->parameter & 0x3F80u) | message->value);
        return true;
    case TB_MIDI_CONTROLLER_OTHER:
    case TB_MIDI_CONTROLLER_OTHER_FINE:
        channel->parameter = NO_PARAMETER;
        return true;
    case TB_MIDI_CONTROLLER_DATA:
        channel->range = channel->parameter == 0 ? (float)message->value : channel->range;
        return true;
    case TB_MIDI_CONTROLLER_DATA_FINE:
        return true;
    default:
        break;
    }
    return message->number >= TB_MIDI_CONTROLLER_SOUND_OFF ||
           add_parameter(in, channel->track, message);
}

static bool take_message(midi_reader *in, const tb_midi_message *message)
{
    channel_reader *const channel = &in->channels[message->channel];
    size_t track = 0;
    if (!track_of(in, message->channel, &track))
    {
        return false;
    }
    if (message->kind == TB_MIDI_NOTE_ON && message->value > 0)
    {
        begin_note(in, channel, message);
        return true;
    }
    if (message->kind == TB_MIDI_NOTE_ON || message->kind == TB_MIDI_NOTE_OFF)
    {
        return end_note(in, channel, message->number, message->time);
    }
    if (message->kind == TB_MIDI_CONTROL)
    {
        return take_control(in, channel, message);
    }
    if (message->kind == TB_MIDI_PROGRAM)
    {
        return add_change(in, track, message->time, TB_MUSIC_INSTRUMENT,
                          message->number +
                              (message->channel == TB_MIDI_DRUM_CHANNEL ? TB_MIDI_FILE_DRUMS : 0u),
                          0.0f);
    }
    if (message->kind == TB_MIDI_CHANNEL_PRESSURE)
    {
        return add_change(in, track, message->time, TB_MUSIC_PRESSURE, 0,
                          (float)message->value / 127.0f);
    }
    if (message->kind == TB_MIDI_BEND)
    {
        return add_change(in, track, message->time, TB_MUSIC_BEND, 0,
                          ((float)message->value - (float)TB_MIDI_BEND_CENTER) / 8192.0f *
                              channel->range);
    }
    return true; /* The pressure of one key, which a sequence has no place for. */
}

/* ---------------------------------------------------------------------------
 * Chunks.
 * ------------------------------------------------------------------------- */

/* A track's name. Files say nothing of how it is written: what is not UTF-8 is read as Latin-1. */
static void take_name(midi_reader *in, const uint8_t *bytes, size_t length)
{
    size_t whole = 0;
    const bool is_utf8 = tb_utf8_validate((const char *)bytes, length, &whole);
    size_t written = 0;
    for (size_t index = 0; index < length && bytes[index] != 0; index++)
    {
        char encoded[4] = {0};
        size_t size = 1;
        if (is_utf8)
        {
            encoded[0] = (char)bytes[index];
        }
        else
        {
            size = tb_utf8_encode(bytes[index], encoded, sizeof(encoded));
        }
        if (written + size >= sizeof(in->name))
        {
            break;
        }
        memcpy(in->name + written, encoded, size);
        written += size;
    }
    /* Not cut in the middle of a character. */
    if (!tb_utf8_validate(in->name, written, &whole))
    {
        in->name[whole] = '\0';
    }
}

static bool take_meta(midi_reader *in, uint8_t kind, size_t length, uint64_t ticks)
{
    const uint8_t *const bytes = in->bytes + in->at;
    tb_fraction at = TB_FRACTION_ZERO;
    if (kind == 0x03 && in->name[0] == '\0')
    {
        take_name(in, bytes, length);
        return true;
    }
    if (kind == 0x51 && length == 3 && !in->is_seconds)
    {
        const uint32_t microseconds = number_at(bytes, 3);
        const double tempo = microseconds == 0 ? 1000.0 : 60000000.0 / (double)microseconds;
        return time_of(in, ticks, &at) &&
               take(in, tb_sequence_set_tempo(in->sequence, at, tempo < 1000.0 ? tempo : 1000.0));
    }
    if (kind == 0x58 && length >= 2 && !in->is_seconds)
    {
        if (!time_of(in, ticks, &at))
        {
            return false;
        }
        /* One that a sequence cannot hold moves no note, and is passed over. */
        (void)tb_sequence_set_meter(in->sequence, at, bytes[0], bytes[1] <= 6 ? 1u << bytes[1] : 0);
    }
    return true;
}

static bool read_track(midi_reader *in)
{
    uint64_t ticks = 0;
    uint8_t status = 0;
    begin_channels(in);
    while (in->at < in->end)
    {
        uint32_t wait = 0;
        uint32_t length = 0;
        if (!read_length(in, &wait))
        {
            return false;
        }
        ticks += wait;
        if (in->at == in->end)
        {
            return fail(in, TB_SEQUENCE_MALFORMED, "a track ends before an event");
        }
        if ((in->bytes[in->at] & 0x80u) != 0)
        {
            status = in->bytes[in->at];
            in->at++;
        }
        if (status == 0xFF || status == 0xF0 || status == 0xF7)
        {
            const bool is_meta = status == 0xFF;
            const uint8_t kind = is_meta && in->at < in->end ? in->bytes[in->at] : 0;
            in->at += is_meta && in->at < in->end ? 1 : 0;
            if (!read_length(in, &length))
            {
                return false;
            }
            if (length > in->end - in->at)
            {
                return fail(in, TB_SEQUENCE_MALFORMED, "an event longer than its track");
            }
            if (is_meta && kind == 0x2F)
            {
                break;
            }
            if (is_meta && !take_meta(in, kind, length, ticks))
            {
                return false;
            }
            in->at += length;
            status = 0;
            continue;
        }
        if (status < 0x80u || status >= 0xF0u)
        {
            return fail(in, TB_SEQUENCE_MALFORMED, "expected an event");
        }
        tb_midi_parser parser = TB_ZERO;
        tb_midi_message message = TB_ZERO;
        bool is_whole = tb_midi_parser_take(&parser, status, ticks, &message);
        while (!is_whole && in->at < in->end && (in->bytes[in->at] & 0x80u) == 0)
        {
            is_whole = tb_midi_parser_take(&parser, in->bytes[in->at], ticks, &message);
            in->at++;
        }
        if (!is_whole)
        {
            return fail(in, TB_SEQUENCE_MALFORMED, "an event that is not whole");
        }
        if (!take_message(in, &message))
        {
            return false;
        }
    }
    tb_fraction end = TB_FRACTION_ZERO;
    return end_notes(in, ticks) && time_of(in, ticks, &end) &&
           (tb_fraction_compare(end, tb_sequence_end(in->sequence)) <= 0 ||
            take(in, tb_sequence_set_end(in->sequence, end)));
}

/* What time is counted in: ticks of a quarter, or of a second. */
static bool read_division(midi_reader *in, uint32_t division)
{
    if ((division & 0x8000u) == 0)
    {
        in->quarter = division;
        in->over = 1;
        return division != 0 || fail(in, TB_SEQUENCE_MALFORMED, "no ticks in a quarter");
    }
    const uint32_t frames = 256u - (division >> 8);
    const uint32_t parts = division & 0xFFu;
    if ((frames != 24 && frames != 25 && frames != 29 && frames != 30) || parts == 0)
    {
        return fail(in, TB_SEQUENCE_MALFORMED, "expected 24, 25, 29 or 30 frames in a second");
    }
    /* At 120 quarters a minute, which such a file is given, a second is two. */
    in->is_seconds = true;
    in->quarter = frames == 29 ? 30000 * (int64_t)parts : (int64_t)frames * parts;
    in->over = frames == 29 ? 2 * 1001 : 2;
    return true;
}

static bool read_file(midi_reader *in)
{
    if (in->length < 14 || memcmp(in->bytes, "MThd", 4) != 0 || number_at(in->bytes + 4, 4) < 6 ||
        number_at(in->bytes + 4, 4) > in->length - 8)
    {
        return fail(in, TB_SEQUENCE_MALFORMED, "expected the header of a MIDI file");
    }
    const uint32_t format = number_at(in->bytes + 8, 2);
    if (format > 1)
    {
        return fail(in, format == 2 ? TB_SEQUENCE_UNSUPPORTED : TB_SEQUENCE_MALFORMED,
                    "expected format 0 or 1");
    }
    if (!read_division(in, number_at(in->bytes + 12, 2)))
    {
        return false;
    }
    in->at = 8 + (size_t)number_at(in->bytes + 4, 4);
    size_t tracks = 0;
    while (in->length - in->at >= 8)
    {
        const bool is_track = memcmp(in->bytes + in->at, "MTrk", 4) == 0;
        const uint32_t length = number_at(in->bytes + in->at + 4, 4);
        in->at += 8;
        if (length > in->length - in->at)
        {
            return fail(in, TB_SEQUENCE_MALFORMED, "a chunk longer than the file");
        }
        in->end = in->at + length;
        /* Other chunks are for other programs. */
        if (is_track && !read_track(in))
        {
            return false;
        }
        tracks += is_track ? 1 : 0;
        in->at = in->end;
    }
    return tracks > 0 || fail(in, TB_SEQUENCE_MALFORMED, "no track");
}

tb_sequence_result tb_midi_file_read(const void *bytes, size_t length,
                                     const tb_allocator *allocator, tb_sequence **sequence,
                                     tb_sound_file_error *error)
{
    tb_sound_file_error unused = TB_ZERO;
    TB_ASSERT(bytes != NULL || length == 0);
    TB_ASSERT(sequence != NULL);
    *sequence = NULL;
    const tb_blocks blocks = tb_blocks_make(allocator);
    midi_reader *const in = TB_BLOCKS_NEW(&blocks, midi_reader);
    in->blocks = blocks;
    in->bytes = (const uint8_t *)bytes;
    in->length = length;
    in->error = error != NULL ? error : &unused;
    *in->error = unused;
    in->sequence = tb_sequence_create(allocator);
    if (read_file(in))
    {
        *sequence = in->sequence;
    }
    else
    {
        tb_sequence_destroy(in->sequence);
    }
    const tb_sequence_result result = in->result;
    tb_blocks_free(&blocks, in->open);
    tb_blocks_free(&blocks, in);
    return result;
}
