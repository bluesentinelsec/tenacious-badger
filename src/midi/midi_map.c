#include "badger/midi_map.h"

#include "badger/assert.h"
#include "badger/language.h"

#include "../core/blocks.h"

#include <math.h>

#define CHANNELS 16
#define KEYS 128
#define CONTROLLERS 120
#define NO_PARAMETER 0x3FFF /* No registered parameter is chosen. */
#define MOST_BEND_RANGE 96.0f

typedef struct bound_controller
{
    bool is_bound;
    uint32_t parameter;
    float low;
    float high;
} bound_controller;

typedef struct key_state
{
    bool is_down;
    float begun_at; /* How far its channel was bent as it began: part of its pitch. */
} key_state;

typedef struct channel_state
{
    key_state keys[KEYS];
    float range;
    float bend; /* In semitones. */
    float volume;
    float expression;
    uint16_t parameter; /* The registered one that data is for. */
} channel_state;

struct tb_midi_map
{
    tb_blocks blocks;
    int channel;
    float range;
    bound_controller bound[CONTROLLERS];
    channel_state channels[CHANNELS];
};

/* Where events go. */
typedef struct event_writer
{
    tb_music_event *events;
    size_t count;
    size_t room;
    uint32_t frame;
} event_writer;

static void put(event_writer *out, tb_music_event event)
{
    TB_ASSERT(out->count < out->room);
    event.frame = out->frame;
    out->events[out->count] = event;
    out->count++;
}

static float between(float value, float least, float most)
{
    return value > least ? (value < most ? value : most) : least;
}

static void rest(const tb_midi_map *map, channel_state *channel)
{
    *channel = TB_LITERAL(channel_state){
        .range = map->range, .volume = 1.0f, .expression = 1.0f, .parameter = NO_PARAMETER};
}

tb_midi_map *tb_midi_map_create(const tb_midi_map_options *options, const tb_allocator *allocator)
{
    const tb_midi_map_options normal = TB_MIDI_MAP_OPTIONS_DEFAULT;
    const tb_midi_map_options *const given = options != NULL ? options : &normal;
    const tb_blocks blocks = tb_blocks_make(allocator);
    tb_midi_map *const made = TB_BLOCKS_NEW(&blocks, tb_midi_map);
    made->blocks = blocks;
    made->channel =
        given->channel >= 0 && given->channel < CHANNELS ? given->channel : TB_MIDI_EVERY_CHANNEL;
    made->range = between(given->bend_range, 0.0f, MOST_BEND_RANGE);
    for (size_t index = 0; index < CHANNELS; index++)
    {
        rest(made, &made->channels[index]);
    }
    return made;
}

void tb_midi_map_destroy(tb_midi_map *map)
{
    if (map != NULL)
    {
        const tb_blocks blocks = map->blocks;
        tb_blocks_free(&blocks, map);
    }
}

void tb_midi_map_bind(tb_midi_map *map, uint8_t controller, uint32_t parameter, float low,
                      float high)
{
    TB_ASSERT(map != NULL);
    TB_ASSERT(controller < CONTROLLERS);
    map->bound[controller] = TB_LITERAL(bound_controller){
        .is_bound = true, .parameter = parameter, .low = low, .high = high};
}

void tb_midi_map_unbind(tb_midi_map *map, uint8_t controller)
{
    TB_ASSERT(map != NULL);
    TB_ASSERT(controller < CONTROLLERS);
    map->bound[controller].is_bound = false;
}

/* A number for a note that no other of the map's has while it is held. */
static uint32_t id_of(size_t channel, size_t key)
{
    return (uint32_t)(channel * KEYS + key + 1);
}

/* Something of a whole channel: of all notes when the map hears one channel, and otherwise of each
 * note of that channel. */
static void put_for_channel(const tb_midi_map *map, event_writer *out, size_t channel,
                            tb_music_event_kind kind, float value)
{
    const channel_state *const state = &map->channels[channel];
    if (map->channel != TB_MIDI_EVERY_CHANNEL)
    {
        put(out, tb_music_control(0, kind, value));
        return;
    }
    for (size_t key = 0; key < KEYS; key++)
    {
        if (state->keys[key].is_down)
        {
            tb_music_event event = tb_music_control(
                0, kind, kind == TB_MUSIC_BEND ? value - state->keys[key].begun_at : value);
            event.id = id_of(channel, key);
            put(out, event);
        }
    }
}

static void press(tb_midi_map *map, event_writer *out, const tb_midi_message *message)
{
    channel_state *const channel = &map->channels[message->channel];
    key_state *const key = &channel->keys[message->number];
    key->is_down = true;
    key->begun_at = map->channel == TB_MIDI_EVERY_CHANNEL ? channel->bend : 0.0f;
    put(out, tb_music_note_on(0, id_of(message->channel, message->number),
                              between((float)message->number + key->begun_at, 0.0f, 127.0f),
                              (float)message->value / 127.0f));
}

static void let_go(tb_midi_map *map, event_writer *out, size_t channel, size_t key)
{
    if (map->channels[channel].keys[key].is_down)
    {
        map->channels[channel].keys[key].is_down = false;
        put(out, tb_music_note_off(0, id_of(channel, key)));
    }
}

static void let_go_of_channel(tb_midi_map *map, event_writer *out, size_t channel)
{
    for (size_t key = 0; key < KEYS; key++)
    {
        let_go(map, out, channel, key);
    }
}

static void put_loudness(event_writer *out, const channel_state *channel)
{
    put(out, tb_music_control(0, TB_MUSIC_EXPRESSION, channel->volume * channel->expression));
}

/* What a controller does by itself. */
static void control(tb_midi_map *map, event_writer *out, const tb_midi_message *message)
{
    channel_state *const channel = &map->channels[message->channel];
    const float share = (float)message->value / 127.0f;
    switch (message->number)
    {
    case TB_MIDI_CONTROLLER_MODULATION:
        put(out, tb_music_control(0, TB_MUSIC_MODULATION, share));
        break;
    case TB_MIDI_CONTROLLER_VOLUME:
        channel->volume = share;
        put_loudness(out, channel);
        break;
    case TB_MIDI_CONTROLLER_EXPRESSION:
        channel->expression = share;
        put_loudness(out, channel);
        break;
    case TB_MIDI_CONTROLLER_SUSTAIN:
        put(out, tb_music_control(0, TB_MUSIC_SUSTAIN, message->value >= 64 ? 1.0f : 0.0f));
        break;
    case TB_MIDI_CONTROLLER_REGISTERED:
        channel->parameter =
            (uint16_t)((channel->parameter & 0x7Fu) | ((unsigned)message->value << 7));
        break;
    case TB_MIDI_CONTROLLER_REGISTERED_FINE:
        channel->parameter = (uint16_t)((channel->parameter & 0x3F80u) | message->value);
        break;
    case TB_MIDI_CONTROLLER_OTHER:
    case TB_MIDI_CONTROLLER_OTHER_FINE:
        channel->parameter = NO_PARAMETER;
        break;
    case TB_MIDI_CONTROLLER_DATA:
        /* Parameter 0 is the range of the wheel: semitones, and then hundredths. */
        channel->range = channel->parameter == 0
                             ? between((float)message->value, 0.0f, MOST_BEND_RANGE)
                             : channel->range;
        break;
    case TB_MIDI_CONTROLLER_DATA_FINE:
        channel->range = channel->parameter == 0
                             ? between(floorf(channel->range) + (float)message->value * 0.01f, 0.0f,
                                       MOST_BEND_RANGE)
                             : channel->range;
        break;
    case TB_MIDI_CONTROLLER_RESET:
        channel->bend = 0.0f;
        channel->expression = 1.0f;
        put_for_channel(map, out, message->channel, TB_MUSIC_BEND, 0.0f);
        put(out, tb_music_control(0, TB_MUSIC_MODULATION, 0.0f));
        put(out, tb_music_control(0, TB_MUSIC_SUSTAIN, 0.0f));
        put_loudness(out, channel);
        break;
    case TB_MIDI_CONTROLLER_NOTES_OFF:
        let_go_of_channel(map, out, message->channel);
        break;
    default:
        break;
    }
}

size_t tb_midi_map_take(tb_midi_map *map, const tb_midi_message *message, uint32_t frame,
                        tb_music_event *events, size_t room)
{
    TB_ASSERT(map != NULL);
    TB_ASSERT(message != NULL);
    TB_ASSERT(events != NULL);
    TB_ASSERT(room >= TB_MIDI_MAP_MOST_EVENTS);
    event_writer out = {.events = events, .room = room, .frame = frame};
    if (message->kind == TB_MIDI_RESET)
    {
        return tb_midi_map_reset(map, frame, events, room);
    }
    if ((unsigned)message->kind > (unsigned)TB_MIDI_BEND || message->channel >= CHANNELS ||
        message->number >= KEYS ||
        (map->channel != TB_MIDI_EVERY_CHANNEL && map->channel != (int)message->channel))
    {
        return 0;
    }
    channel_state *const channel = &map->channels[message->channel];
    const float share = between((float)message->value / 127.0f, 0.0f, 1.0f);
    if (message->kind == TB_MIDI_NOTE_ON && message->value > 0)
    {
        press(map, &out, message);
    }
    else if (message->kind == TB_MIDI_NOTE_ON || message->kind == TB_MIDI_NOTE_OFF)
    {
        let_go(map, &out, message->channel, message->number);
    }
    else if (message->kind == TB_MIDI_KEY_PRESSURE)
    {
        tb_music_event event = tb_music_control(0, TB_MUSIC_PRESSURE, share);
        event.id = id_of(message->channel, message->number);
        put(&out, event);
    }
    else if (message->kind == TB_MIDI_CHANNEL_PRESSURE)
    {
        put_for_channel(map, &out, message->channel, TB_MUSIC_PRESSURE, share);
    }
    else if (message->kind == TB_MIDI_BEND)
    {
        const float turned = ((float)message->value - (float)TB_MIDI_BEND_CENTER) /
                             (message->value < TB_MIDI_BEND_CENTER ? 8192.0f : 8191.0f);
        channel->bend = between(turned, -1.0f, 1.0f) * channel->range;
        put_for_channel(map, &out, message->channel, TB_MUSIC_BEND, channel->bend);
    }
    else if (message->kind == TB_MIDI_PROGRAM)
    {
        tb_music_event event = tb_music_control(0, TB_MUSIC_INSTRUMENT, 0.0f);
        event.index = message->number;
        put(&out, event);
    }
    else if (message->number == TB_MIDI_CONTROLLER_SOUND_OFF)
    {
        for (size_t key = 0; key < KEYS; key++)
        {
            channel->keys[key].is_down = false;
        }
        put(&out, tb_music_control(0, TB_MUSIC_SILENCE, 0.0f));
    }
    else if (message->number < CONTROLLERS && map->bound[message->number].is_bound)
    {
        const bound_controller *const bound = &map->bound[message->number];
        put(&out, tb_music_parameter(0, bound->parameter,
                                     bound->low + (bound->high - bound->low) * share));
    }
    else
    {
        control(map, &out, message);
    }
    return out.count;
}

size_t tb_midi_map_reset(tb_midi_map *map, uint32_t frame, tb_music_event *events, size_t room)
{
    TB_ASSERT(map != NULL);
    TB_ASSERT(events != NULL);
    TB_ASSERT(room >= TB_MIDI_MAP_MOST_EVENTS);
    event_writer out = {.events = events, .room = room, .frame = frame};
    for (size_t index = 0; index < CHANNELS; index++)
    {
        rest(map, &map->channels[index]);
    }
    put(&out, tb_music_control(0, TB_MUSIC_RELEASE_ALL, 0.0f));
    put(&out, tb_music_control(0, TB_MUSIC_RESET_CONTROLS, 0.0f));
    return out.count;
}
