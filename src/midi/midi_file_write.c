/* Sequences written as Standard MIDI Files, from the program that a player walks: as they are
 * performed. */
#include "badger/midi_file.h"

#include "badger/assert.h"
#include "badger/language.h"
#include "badger/midi.h"
#include "badger/str.h"

#include "../sequence/sequence_internal.h"

#include <math.h>
#include <string.h>

#define CHANNELS 16
#define LEAST_QUARTER 480
#define MOST_QUARTER 32767
#define MOST_TICKS 268435455.0 /* What a file's numbers hold, and so the longest a wait is. */
#define MOST_BEND_RANGE 96.0f

typedef struct chunk_writer
{
    const tb_blocks *blocks;
    uint8_t *bytes;
    size_t length;
    size_t room;
    uint32_t ticks; /* When the last event was. */
} chunk_writer;

static void put_bytes(chunk_writer *out, const void *bytes, size_t length)
{
    if (length > out->room - out->length)
    {
        out->room = out->room + out->room / 2 + length + 256;
        out->bytes = (uint8_t *)tb_blocks_realloc(out->blocks, out->bytes, out->room);
    }
    if (length > 0)
    {
        memcpy(out->bytes + out->length, bytes, length);
        out->length += length;
    }
}

static void put_number(chunk_writer *out, uint32_t value, size_t size)
{
    uint8_t bytes[4] = {0};
    for (size_t index = 0; index < size; index++)
    {
        bytes[index] = (uint8_t)(value >> (8 * (size - 1 - index)));
    }
    put_bytes(out, bytes, size);
}

static void put_length(chunk_writer *out, uint32_t value)
{
    uint8_t bytes[4] = {0};
    size_t at = 3;
    bytes[3] = (uint8_t)(value & 0x7Fu);
    while (value > 0x7Fu)
    {
        value >>= 7;
        at--;
        bytes[at] = (uint8_t)(0x80u | (value & 0x7Fu));
    }
    put_bytes(out, bytes + at, 4 - at);
}

static void put_wait(chunk_writer *out, uint32_t ticks)
{
    put_length(out, ticks - out->ticks);
    out->ticks = ticks;
}

static void put_meta(chunk_writer *out, uint32_t ticks, uint8_t kind, const void *bytes,
                     size_t length)
{
    const uint8_t start[2] = {0xFF, kind};
    put_wait(out, ticks);
    put_bytes(out, start, sizeof(start));
    put_length(out, (uint32_t)length);
    put_bytes(out, bytes, length);
}

static void put_message(chunk_writer *out, uint32_t ticks, const tb_midi_message *message)
{
    uint8_t bytes[TB_MIDI_MOST_BYTES] = {0};
    const size_t length = tb_midi_encode(message, bytes, sizeof(bytes));
    put_wait(out, ticks);
    put_bytes(out, bytes, length);
}

static bool write_bytes(tb_stream *sink, const void *bytes, size_t length)
{
    size_t written = 0;
    return tb_stream_write(sink, bytes, length, &written) == TB_STREAM_OK;
}

static bool write_chunk(const chunk_writer *from, const char *kind, tb_stream *sink)
{
    const uint8_t length[4] = {(uint8_t)(from->length >> 24), (uint8_t)(from->length >> 16),
                               (uint8_t)(from->length >> 8), (uint8_t)from->length};
    return write_bytes(sink, kind, 4) && write_bytes(sink, length, 4) &&
           write_bytes(sink, from->bytes, from->length);
}

/* ---------------------------------------------------------------------------
 * Time.
 * ------------------------------------------------------------------------- */

static int64_t greatest_divisor(int64_t left, int64_t right)
{
    while (right != 0)
    {
        const int64_t rest = left % right;
        left = right;
        right = rest;
    }
    return left;
}

/* The least that both divide, or `quarter` where a file cannot count so finely. */
static int64_t divide_finer(int64_t quarter, tb_fraction time)
{
    const int64_t shared = greatest_divisor(quarter, time.denominator);
    TB_ASSERT(quarter > 0 && shared > 0);
    const int64_t factor = time.denominator / shared;
    return factor > MOST_QUARTER / quarter ? quarter : quarter * factor;
}

/* Ticks in a quarter by which every note is where it is written, where there is such a number. */
static int64_t quarter_of(const tb_sequence *sequence)
{
    int64_t quarter = LEAST_QUARTER;
    for (size_t index = 0; index < sequence->track_count; index++)
    {
        const tb_sequence_track *const track = &sequence->tracks[index];
        for (size_t note = 0; note < track->note_count; note++)
        {
            quarter = divide_finer(quarter, track->notes[note].at);
            quarter = divide_finer(quarter, track->notes[note].length);
        }
    }
    return quarter;
}

static uint32_t ticks_of(double quarters, int64_t quarter)
{
    return (uint32_t)floor(quarters * (double)quarter + 0.5);
}

/* ---------------------------------------------------------------------------
 * Tracks.
 * ------------------------------------------------------------------------- */

static void put_meter(chunk_writer *out, uint32_t ticks, const tb_sequence_meter *meter)
{
    uint8_t unit = 0;
    while ((1u << unit) < meter->unit)
    {
        unit++;
    }
    const uint8_t bytes[4] = {(uint8_t)meter->beats, unit, 24, 8};
    put_meta(out, ticks, 0x58, bytes, sizeof(bytes));
}

/* The tempos that are not written yet, up to a time. Returns the first that is left. */
static size_t put_tempos(chunk_writer *out, const tb_sequence_program *program, size_t next,
                         double until, int64_t quarter)
{
    for (; next < program->tempo_count && program->tempos[next].quarters <= until; next++)
    {
        const tb_program_tempo *const tempo = &program->tempos[next];
        const uint32_t microseconds = (uint32_t)(1000000.0 / tempo->quarters_per_second + 0.5);
        const uint8_t bytes[3] = {(uint8_t)(microseconds >> 16), (uint8_t)(microseconds >> 8),
                                  (uint8_t)microseconds};
        put_meta(out, ticks_of(tempo->quarters, quarter), 0x51, bytes, sizeof(bytes));
    }
    return next;
}

/* A file's first track: tempos and time signatures, both as they are performed. */
static void write_time_track(chunk_writer *out, const tb_sequence *sequence,
                             const tb_sequence_program *program, int64_t quarter)
{
    const tb_sequence_span whole = {.from = TB_FRACTION_ZERO, .to = sequence->end};
    const size_t spans = sequence->order_count > 0 ? sequence->order_count : 1;
    size_t tempo = 0;
    double offset = 0.0;
    for (size_t index = 0; index < spans; index++)
    {
        const tb_sequence_span *const span =
            sequence->order_count > 0 ? &sequence->order[index] : &whole;
        const double from = tb_fraction_to_double(span->from);
        const double to = tb_fraction_to_double(span->to);
        for (size_t at = 0; at < sequence->meter_count; at++)
        {
            const double begins = tb_fraction_to_double(sequence->meters[at].at);
            const bool is_over = at + 1 < sequence->meter_count &&
                                 tb_fraction_to_double(sequence->meters[at + 1].at) <= from;
            if (is_over || (begins >= to && at > 0))
            {
                continue;
            }
            const double when = offset + (begins > from ? begins - from : 0.0);
            tempo = put_tempos(out, program, tempo, when, quarter);
            put_meter(out, ticks_of(when, quarter), &sequence->meters[at]);
        }
        offset += to - from;
    }
    (void)put_tempos(out, program, tempo, (double)INFINITY, quarter);
}

typedef struct track_writer
{
    chunk_writer *out;
    const tb_sequence_track *track;
    uint8_t channel;
    float range;
    size_t lost;
    int last[TB_MUSIC_INSTRUMENT + 1]; /* What was last said of each kind of change. */
    int *last_parameters;
    uint8_t *keys; /* Of each event that ends a note, which. */
} track_writer;

/* Whether something says what is not said already. */
static bool is_news(int *last, int value)
{
    const bool is_new = *last != value;
    *last = value;
    return is_new;
}

static int data_of(float value)
{
    const float whole = floorf(value * 127.0f + 0.5f);
    return whole > 0.0f ? (whole < 127.0f ? (int)whole : 127) : 0;
}

/* The controller that a parameter's name says, or -1. */
static int controller_of(const char *name)
{
    int number = 0;
    size_t index = 2;
    if (name[0] != 'c' || name[1] != 'c' || name[2] == '\0')
    {
        return -1;
    }
    for (; name[index] >= '0' && name[index] <= '9' && number < TB_MIDI_CONTROLLER_SOUND_OFF;
         index++)
    {
        number = number * 10 + (name[index] - '0');
    }
    return name[index] == '\0' && number < TB_MIDI_CONTROLLER_SOUND_OFF ? number : -1;
}

/* Begin a note or end it. An event that ends one names no key: that is kept for it as the note
 * begins. */
static void write_note(track_writer *to, uint32_t ticks, const tb_program_event *one, size_t index)
{
    const tb_music_event *const event = &one->event;
    if (event->kind == TB_MUSIC_NOTE_OFF)
    {
        const tb_midi_message off = tb_midi_note_off(to->channel, to->keys[index]);
        put_message(to->out, ticks, &off);
        return;
    }
    const float whole = floorf(event->note + 0.5f);
    const int velocity = data_of(event->value);
    const tb_midi_message on =
        tb_midi_note_on(to->channel, (uint8_t)whole, (uint8_t)(velocity > 0 ? velocity : 1));
    if (one->off != TB_PROGRAM_NO_EVENT)
    {
        to->keys[one->off] = on.number;
    }
    to->lost += whole != event->note ? 1 : 0;
    to->lost += event->articulation != TB_ARTICULATION_NORMAL ? 1 : 0;
    put_message(to->out, ticks, &on);
}

static void write_control(track_writer *to, uint32_t ticks, tb_music_event_kind kind,
                          uint8_t controller, int value)
{
    if (is_news(&to->last[kind], value))
    {
        const tb_midi_message message = tb_midi_control(to->channel, controller, (uint8_t)value);
        put_message(to->out, ticks, &message);
    }
}

static void write_parameter(track_writer *to, uint32_t ticks, const tb_music_event *event)
{
    const int controller = controller_of(to->track->parameters[event->index].name);
    if (controller < 0 || event->kind == TB_MUSIC_PARAMETER_REST)
    {
        to->lost++;
        return;
    }
    const int value = data_of(event->value);
    if (is_news(&to->last_parameters[event->index], value))
    {
        const tb_midi_message message =
            tb_midi_control(to->channel, (uint8_t)controller, (uint8_t)value);
        put_message(to->out, ticks, &message);
    }
}

static void write_bend(track_writer *to, uint32_t ticks, float semitones)
{
    const float turned = floorf(semitones / to->range * 8192.0f + 0.5f) + 8192.0f;
    const int value = turned > 0.0f ? (turned < 16383.0f ? (int)turned : 16383) : 0;
    if (is_news(&to->last[TB_MUSIC_BEND], value))
    {
        const tb_midi_message message = tb_midi_bend(to->channel, (uint16_t)value);
        put_message(to->out, ticks, &message);
    }
}

static void write_event(track_writer *to, uint32_t ticks, const tb_program_event *one, size_t index)
{
    const tb_music_event *const event = &one->event;
    const tb_music_event_kind kind = event->kind;
    if (kind == TB_MUSIC_BEND)
    {
        write_bend(to, ticks, event->value);
    }
    else if (kind == TB_MUSIC_EXPRESSION)
    {
        write_control(to, ticks, kind, TB_MIDI_CONTROLLER_EXPRESSION, data_of(event->value));
    }
    else if (kind == TB_MUSIC_MODULATION)
    {
        write_control(to, ticks, kind, TB_MIDI_CONTROLLER_MODULATION, data_of(event->value));
    }
    else if (kind == TB_MUSIC_SUSTAIN)
    {
        write_control(to, ticks, kind, TB_MIDI_CONTROLLER_SUSTAIN, event->value > 0.5f ? 127 : 0);
    }
    else if (kind == TB_MUSIC_PRESSURE)
    {
        const int value = data_of(event->value);
        const tb_midi_message message = {
            .kind = TB_MIDI_CHANNEL_PRESSURE, .channel = to->channel, .value = (uint16_t)value};
        if (is_news(&to->last[kind], value))
        {
            put_message(to->out, ticks, &message);
        }
    }
    else if (kind == TB_MUSIC_INSTRUMENT)
    {
        const tb_midi_message message = {.kind = TB_MIDI_PROGRAM,
                                         .channel = to->channel,
                                         .number = (uint8_t)(event->index & 0x7Fu)};
        to->lost +=
            event->index / TB_MIDI_FILE_DRUMS != (to->channel == TB_MIDI_DRUM_CHANNEL ? 1u : 0u)
                ? 1
                : 0;
        put_message(to->out, ticks, &message);
    }
    else if (kind == TB_MUSIC_PARAMETER || kind == TB_MUSIC_PARAMETER_REST)
    {
        write_parameter(to, ticks, event);
    }
    else
    {
        write_note(to, ticks, one, index);
    }
}

/* Whether a track's first instrument is one of drums. */
static bool is_drums(const tb_sequence_track *track)
{
    const tb_sequence_change *first = NULL;
    for (size_t index = 0; index < track->change_count; index++)
    {
        const tb_sequence_change *const change = &track->changes[index];
        if (change->kind == TB_MUSIC_INSTRUMENT &&
            (first == NULL || tb_fraction_is_below(change->at, first->at)))
        {
            first = change;
        }
    }
    return first != NULL && first->index >= TB_MIDI_FILE_DRUMS;
}

/* How far a wheel has to bend, in whole semitones. */
static float range_of(const tb_sequence_track *track)
{
    float range = 2.0f;
    for (size_t index = 0; index < track->change_count; index++)
    {
        const tb_sequence_change *const change = &track->changes[index];
        if (change->kind == TB_MUSIC_BEND)
        {
            range = fmaxf(range, ceilf(fabsf(change->value)));
            range = fmaxf(range, change->length.numerator > 0 ? ceilf(fabsf(change->from)) : 0.0f);
        }
    }
    return fminf(range, MOST_BEND_RANGE);
}

static size_t write_track(chunk_writer *out, const tb_sequence *sequence, size_t index,
                          const tb_sequence_program *program, int64_t quarter, uint8_t channel)
{
    const tb_sequence_track *const track = &sequence->tracks[index];
    track_writer to = {.out = out, .track = track, .channel = channel, .range = range_of(track)};
    for (size_t kind = 0; kind < sizeof(to.last) / sizeof(to.last[0]); kind++)
    {
        to.last[kind] = -1;
    }
    to.last_parameters =
        (int *)tb_blocks_calloc(out->blocks, track->parameter_count + 1, sizeof(int));
    to.keys = (uint8_t *)tb_blocks_calloc(out->blocks, program->event_count + 1, 1);
    for (size_t parameter = 0; parameter < track->parameter_count; parameter++)
    {
        to.last_parameters[parameter] = -1;
    }
    put_meta(out, 0, 0x03, track->name, tb_str_length(track->name));
    if (to.range != 2.0f)
    {
        const tb_midi_message said[] = {
            tb_midi_control(channel, TB_MIDI_CONTROLLER_REGISTERED, 0),
            tb_midi_control(channel, TB_MIDI_CONTROLLER_REGISTERED_FINE, 0),
            tb_midi_control(channel, TB_MIDI_CONTROLLER_DATA, (uint8_t)to.range),
            tb_midi_control(channel, TB_MIDI_CONTROLLER_DATA_FINE, 0),
        };
        for (size_t message = 0; message < sizeof(said) / sizeof(said[0]); message++)
        {
            put_message(out, 0, &said[message]);
        }
    }
    for (size_t event = 0; event < program->event_count; event++)
    {
        const tb_program_event *const one = &program->events[event];
        if (one->track == index)
        {
            const uint32_t ticks = ticks_of(tb_program_quarters(program, one->seconds), quarter);
            write_event(&to, ticks > out->ticks ? ticks : out->ticks, one, event);
        }
    }
    tb_blocks_free(out->blocks, to.last_parameters);
    tb_blocks_free(out->blocks, to.keys);
    return to.lost;
}

static bool write_file(const tb_sequence *sequence, const tb_sequence_program *program,
                       tb_stream *sink, int64_t quarter, size_t *lost)
{
    const uint32_t end = ticks_of(program->end_quarters, quarter);
    chunk_writer out = {.blocks = &sequence->blocks};
    uint8_t next_channel = 0;
    put_number(&out, 1, 2);
    put_number(&out, (uint32_t)sequence->track_count + 1, 2);
    put_number(&out, (uint32_t)quarter, 2);
    bool is_written = write_chunk(&out, "MThd", sink);
    for (size_t index = 0; index <= sequence->track_count && is_written; index++)
    {
        out.length = 0;
        out.ticks = 0;
        if (index == 0)
        {
            write_time_track(&out, sequence, program, quarter);
        }
        else
        {
            const bool drums = is_drums(&sequence->tracks[index - 1]);
            *lost += write_track(&out, sequence, index - 1, program, quarter,
                                 drums ? TB_MIDI_DRUM_CHANNEL : next_channel);
            if (!drums)
            {
                /* The channel of drums is theirs. After the last, channels are shared. */
                next_channel = (uint8_t)((next_channel + 1) % CHANNELS);
                next_channel =
                    (uint8_t)(next_channel + (next_channel == TB_MIDI_DRUM_CHANNEL ? 1 : 0));
            }
        }
        put_meta(&out, end > out.ticks ? end : out.ticks, 0x2F, NULL, 0);
        is_written = write_chunk(&out, "MTrk", sink);
    }
    tb_blocks_free(&sequence->blocks, out.bytes);
    return is_written;
}

tb_sequence_result tb_midi_file_write(const tb_sequence *sequence, tb_stream *sink, size_t *lost)
{
    size_t left_out = 0;
    TB_ASSERT(sequence != NULL);
    TB_ASSERT(sink != NULL);
    /* A parameter is known by its name here, and not by what an instrument calls it. */
    tb_sequence *const unbound = tb_sequence_duplicate(sequence, &sequence->blocks.allocator);
    for (size_t track = 0; track < unbound->track_count; track++)
    {
        for (size_t index = 0; index < unbound->tracks[track].parameter_count; index++)
        {
            unbound->tracks[track].parameters[index].index = (uint32_t)index;
        }
    }
    tb_sequence_program *program = NULL;
    tb_sequence_result result = tb_sequence_compile(unbound, &unbound->blocks, 0, 0, &program);
    if (result == TB_SEQUENCE_OK)
    {
        const int64_t quarter = quarter_of(unbound);
        if (program->end_quarters * (double)quarter > MOST_TICKS)
        {
            result = TB_SEQUENCE_TOO_LARGE;
        }
        else if (!write_file(unbound, program, sink, quarter, &left_out))
        {
            result = TB_SEQUENCE_OUTPUT_FAILED;
        }
    }
    tb_sequence_program_destroy(&unbound->blocks, program);
    tb_sequence_destroy(unbound);
    if (lost != NULL)
    {
        *lost = left_out;
    }
    return result;
}
