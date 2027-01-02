/* What plays a preset.
 *
 * Everything that is shared by its notes (parameters, the wheel, gains) moves once in TICK frames,
 * at frames counted from when the instrument began, and everything that moves between is moved a
 * frame at a time. So a sample depends on when events happen and never on how the frames are asked
 * for.
 *
 * A program is a preset with the memory of its voices. Programs are made and released by the
 * controlling thread. They reach the rendering thread through `incoming`, which holds one, and come
 * back through `outgoing`. */
#include "instrument_internal.h"

#include "../sound/event_queue.h"
#include "../sound/returned.h"

#include "badger/assert.h"
#include "badger/dsp.h"
#include "badger/platform.h"

#include <math.h>
#include <string.h>

#define TICK ((size_t)TB_VOICE_MOST_FRAMES)
TB_STATIC_ASSERT(TB_VOICE_MOST_FRAMES == TB_EFFECT_MOST_FRAMES, "voices and effects tick as one");
#define MOST_KEYS 32
#define FADE_SECONDS 0.005f
#define SMOOTH_SECONDS 0.005f
#define VIBRATO_RISE_SECONDS 0.3f
#define LEAST_SLIDE_SECONDS 0.08f
#define GHOST_GAIN 0.25f
#define HALF_TURN 3.14159265f
/* A voice louder than this is not making sound any more. */
#define RUNAWAY_LEVEL 64.0f

typedef enum player_mode
{
    MODE_POLY,
    MODE_MONO,
    MODE_LEGATO
} player_mode;

typedef struct voice
{
    bool sounding;
    size_t layer;
    uint32_t seed;
    tb_ramp fade;
    bool fading;
    unsigned char *state;
} voice;

typedef struct note
{
    bool sounding;
    bool released; /* Its type was told. */
    bool held;     /* Let go, and kept by the pedal. */
    bool fading;   /* Every voice of it is cut short. */
    uint32_t id;
    uint32_t serial; /* Which was first. */
    uint32_t age;    /* Frames. */
    float number;
    float velocity;
    float pressure;
    tb_articulation articulation;
    tb_ramp position; /* The note it is at, which glides. */
    tb_ramp bend;
    tb_lfo vibrato;
    float peak;  /* Of this tick, */
    float level; /* and of the last whole one. */
    voice *voices;
} note;

typedef struct layer_mix
{
    tb_ramp left;
    tb_ramp right;
    float left_gains[TB_VOICE_MOST_FRAMES];
    float right_gains[TB_VOICE_MOST_FRAMES];
} layer_mix;

typedef struct program
{
    tb_returned returned; /* First, as what is handed back has it. */
    tb_instrument_preset *preset;
    uint32_t generation;
    float *values; /* As they are now, moving to the preset's. */
    float *rest;   /* As the preset was given: where its parameters rest. */
    bool moving;
    layer_mix *mixes;
    note *notes;
    size_t note_count; /* Twice the voices, so that what is cut short has room to fade. */
    voice *voices;
    size_t voices_per_note;
    unsigned char *states;
    size_t state_size;
    const note *last;      /* The note struck last, or NULL. */
    tb_effect_slot *slots; /* One for each effect. */
    unsigned char *slot_memory;
    tb_ramp level; /* 1, until it is cut short. */
    bool cut;
} program;

typedef struct key
{
    uint32_t id;
    float number;
    float velocity;
    tb_articulation articulation;
} key;

struct tb_instrument
{
    tb_blocks blocks;
    float rate;
    float smoothing;

    /* The controlling thread's. */
    tb_instrument_preset *preset;
    uint32_t generation;

    /* Between the two. */
    tb_platform_atomic_pointer incoming;
    tb_platform_atomic_pointer outgoing; /* A list of what was replaced. */
    tb_event_queue queue;
    tb_platform_atomic_size voices_sounding;
    tb_platform_atomic_size stolen;
    tb_platform_atomic_size faults;
    tb_platform_atomic_u32 ringing; /* A replaced program still sounds. */
    tb_platform_atomic_u32 sounds;  /* A voice or an effect does. */

    /* The rendering thread's. */
    program *now;
    bool is_taken_up; /* For the next block: it takes up no other. */
    program *old;     /* What it was before, ringing out, or NULL. */
    uint32_t clock;   /* Frames since the last tick. */
    uint32_t serial;
    key keys[MOST_KEYS]; /* Held, of an instrument of one note. */
    size_t key_count;
    bool pedal;
    float wheel;
    float wheel_target;
    float pressure;
    tb_ramp bend;
    tb_ramp expression;
    tb_ramp left;
    tb_ramp right;
    bool master_known; /* The gains are where the parameters put them. */
};

/* ---------------------------------------------------------------------------
 * Programs, made by the controlling thread.
 * ------------------------------------------------------------------------- */

static size_t round_up(size_t size)
{
    return (size + 15u) & ~(size_t)15u;
}

static size_t state_size_of(const tb_instrument_type *type, float rate)
{
    return round_up(round_up(type->voice_size) +
                    (type->extra_size == NULL ? 0 : type->extra_size(rate)));
}

static bool is_in_zone(const tb_instrument_zone *zone, float number, float velocity)
{
    return number >= zone->low_note && number <= zone->high_note &&
           velocity >= zone->low_velocity && velocity <= zone->high_velocity;
}

/* The most layers one note sounds: where zones overlap most, the lowest corner of one of them is.
 */
static size_t most_layers_at_once(const tb_instrument_preset *preset)
{
    size_t most = 1;
    for (size_t across = 0; across < preset->layer_count; across++)
    {
        for (size_t up = 0; up < preset->layer_count; up++)
        {
            size_t count = 0;
            for (size_t index = 0; index < preset->layer_count; index++)
            {
                count +=
                    is_in_zone(&preset->layers[index].zone, preset->layers[across].zone.low_note,
                               preset->layers[up].zone.low_velocity)
                        ? 1u
                        : 0u;
            }
            most = count > most ? count : most;
        }
    }
    return most;
}

static const float *effect_values(const program *from, size_t effect)
{
    return from->values + from->preset->effects[effect].first + TB_EFFECT_SHARED_COUNT;
}

static bool effect_is_bypassed(const program *from, size_t effect)
{
    return from->values[from->preset->effects[effect].first + TB_EFFECT_SHARED_BYPASS] > 0.5f;
}

static void create_slots(const tb_instrument *instrument, program *made)
{
    const tb_instrument_preset *const preset = made->preset;
    size_t size = 0;
    for (size_t index = 0; index < preset->effect_count; index++)
    {
        size += tb_effect_slot_size(preset->effects[index].type, instrument->rate,
                                    effect_values(made, index));
    }
    if (size == 0)
    {
        return;
    }
    made->slots = (tb_effect_slot *)tb_blocks_calloc(&instrument->blocks, preset->effect_count,
                                                     sizeof(*made->slots));
    made->slot_memory = (unsigned char *)tb_blocks_alloc(&instrument->blocks, size);
    size = 0;
    for (size_t index = 0; index < preset->effect_count; index++)
    {
        const tb_effect_type *const type = preset->effects[index].type;
        const float *const values = effect_values(made, index);
        tb_effect_slot_start(&made->slots[index], type, instrument->rate, values,
                             effect_is_bypassed(made, index), made->slot_memory + size);
        size += tb_effect_slot_size(type, instrument->rate, values);
    }
}

static program *program_create(const tb_instrument *instrument, const tb_instrument_preset *preset,
                               uint32_t generation)
{
    const tb_blocks *const blocks = &instrument->blocks;
    program *const made = TB_BLOCKS_NEW(blocks, program);
    made->preset = tb_instrument_preset_duplicate(preset, &blocks->allocator);
    made->generation = generation;
    made->values = (float *)tb_blocks_calloc(blocks, preset->value_count, sizeof(float));
    memcpy(made->values, preset->values, preset->value_count * sizeof(float));
    made->rest = (float *)tb_blocks_calloc(blocks, preset->value_count, sizeof(float));
    memcpy(made->rest, preset->values, preset->value_count * sizeof(float));
    made->moving = true;
    made->mixes = (layer_mix *)tb_blocks_calloc(blocks, preset->layer_count, sizeof(layer_mix));
    made->note_count = 2 * (size_t)preset->values[TB_INSTRUMENT_VOICES];
    made->voices_per_note = most_layers_at_once(preset);
    for (size_t index = 0; index < preset->layer_count; index++)
    {
        const size_t size = state_size_of(preset->layers[index].type, instrument->rate);
        made->state_size = size > made->state_size ? size : made->state_size;
    }
    const size_t voice_count = made->note_count * made->voices_per_note;
    made->notes = (note *)tb_blocks_calloc(blocks, made->note_count, sizeof(note));
    made->voices = (voice *)tb_blocks_calloc(blocks, voice_count, sizeof(voice));
    made->states = (unsigned char *)tb_blocks_calloc(blocks, voice_count, made->state_size);
    for (size_t index = 0; index < made->note_count; index++)
    {
        made->notes[index].voices = made->voices + index * made->voices_per_note;
    }
    for (size_t index = 0; index < voice_count; index++)
    {
        made->voices[index].state = made->states + index * made->state_size;
    }
    tb_ramp_set(&made->level, 1.0f);
    create_slots(instrument, made);
    return made;
}

static void program_destroy(const tb_blocks *blocks, program *made)
{
    if (made == NULL)
    {
        return;
    }
    tb_instrument_preset_destroy(made->preset);
    tb_blocks_free(blocks, made->values);
    tb_blocks_free(blocks, made->rest);
    tb_blocks_free(blocks, made->mixes);
    tb_blocks_free(blocks, made->notes);
    tb_blocks_free(blocks, made->voices);
    tb_blocks_free(blocks, made->states);
    tb_blocks_free(blocks, made->slots);
    tb_blocks_free(blocks, made->slot_memory);
    tb_blocks_free(blocks, made);
}

/* Whether the effects of one preset go on with another: the same types, and the same of what is
 * given when they are made. */
static bool has_same_effects(const tb_instrument_preset *one, const tb_instrument_preset *other)
{
    if (one->effect_count != other->effect_count)
    {
        return false;
    }
    for (size_t index = 0; index < one->effect_count; index++)
    {
        const tb_effect_type *const type = one->effects[index].type;
        const float *const left = one->values + one->effects[index].first;
        const float *const right = other->values + other->effects[index].first;
        if (type != other->effects[index].type ||
            one->effects[index].first != other->effects[index].first)
        {
            return false;
        }
        for (size_t at = 0; at < type->parameter_count; at++)
        {
            const size_t value = TB_EFFECT_SHARED_COUNT + at;
            if (type->parameters[at].fixed && left[value] != right[value])
            {
                return false;
            }
        }
    }
    return true;
}

/* Whether the voices of one preset go on with another: the same kinds of voice for the same notes,
 * and samples that a voice in the middle of one is still inside of. */
static bool is_same_shape(const tb_instrument_preset *one, const tb_instrument_preset *other)
{
    if (one->layer_count != other->layer_count ||
        one->values[TB_INSTRUMENT_VOICES] != other->values[TB_INSTRUMENT_VOICES] ||
        !has_same_effects(one, other))
    {
        return false;
    }
    for (size_t index = 0; index < one->layer_count; index++)
    {
        const tb_preset_layer *const left = &one->layers[index];
        const tb_preset_layer *const right = &other->layers[index];
        if (left->type != right->type || left->first != right->first ||
            left->sample_count != right->sample_count ||
            left->zone.low_note != right->zone.low_note ||
            left->zone.high_note != right->zone.high_note ||
            left->zone.low_velocity != right->zone.low_velocity ||
            left->zone.high_velocity != right->zone.high_velocity)
        {
            return false;
        }
        for (size_t sample = 0; sample < left->sample_count; sample++)
        {
            if (left->samples[sample].info.count != right->samples[sample].info.count ||
                left->samples[sample].info.loop_start != right->samples[sample].info.loop_start ||
                left->samples[sample].info.loop_end != right->samples[sample].info.loop_end)
            {
                return false;
            }
        }
    }
    return true;
}

tb_instrument_result tb_instrument_create(const tb_instrument_preset *preset, float rate,
                                          const tb_allocator *allocator, tb_instrument **instrument)
{
    TB_ASSERT(preset != NULL);
    TB_ASSERT(instrument != NULL);
    *instrument = NULL;
    if (!(rate >= 8000.0f && rate <= 192000.0f))
    {
        return TB_INSTRUMENT_INVALID;
    }
    const tb_blocks blocks = tb_blocks_make(allocator);
    tb_instrument *const made = TB_BLOCKS_NEW(&blocks, tb_instrument);
    made->blocks = blocks;
    made->rate = rate;
    made->smoothing = 1.0f - expf(-(float)TICK / (SMOOTH_SECONDS * rate));
    made->preset = tb_instrument_preset_duplicate(preset, &blocks.allocator);
    made->now = program_create(made, preset, 0);
    tb_ramp_set(&made->expression, 1.0f);
    *instrument = made;
    return TB_INSTRUMENT_OK;
}

static void release_returned(tb_instrument *instrument)
{
    tb_returned *next = tb_returned_take(&instrument->outgoing);
    while (next != NULL)
    {
        program *const done = (program *)next;
        next = next->next;
        program_destroy(&instrument->blocks, done);
    }
}

void tb_instrument_destroy(tb_instrument *instrument)
{
    if (instrument == NULL)
    {
        return;
    }
    const tb_blocks blocks = instrument->blocks;
    release_returned(instrument);
    program_destroy(&blocks, (program *)tb_platform_atomic_pointer_load(&instrument->incoming));
    program_destroy(&blocks, instrument->now);
    program_destroy(&blocks, instrument->old);
    tb_instrument_preset_destroy(instrument->preset);
    tb_blocks_free(&blocks, instrument);
}

const tb_instrument_preset *tb_instrument_get_preset(const tb_instrument *instrument)
{
    TB_ASSERT(instrument != NULL);
    return instrument->preset;
}

tb_instrument_result tb_instrument_replace(tb_instrument *instrument,
                                           const tb_instrument_preset *preset)
{
    TB_ASSERT(instrument != NULL);
    TB_ASSERT(preset != NULL);
    release_returned(instrument);
    if (tb_platform_atomic_pointer_load(&instrument->incoming) != NULL)
    {
        return TB_INSTRUMENT_BUSY;
    }
    /* Copied before the old one goes, since a caller may give the instrument its own. */
    tb_instrument_preset *const kept =
        tb_instrument_preset_duplicate(preset, &instrument->blocks.allocator);
    tb_instrument_preset_destroy(instrument->preset);
    instrument->preset = kept;
    instrument->generation++;
    tb_platform_atomic_pointer_store(&instrument->incoming,
                                     program_create(instrument, kept, instrument->generation));
    return TB_INSTRUMENT_OK;
}

bool tb_instrument_send(tb_instrument *instrument, const tb_music_event *event)
{
    TB_ASSERT(instrument != NULL);
    TB_ASSERT(event != NULL);
    return tb_event_queue_send(&instrument->queue, event, instrument->generation);
}

bool tb_instrument_set(tb_instrument *instrument, size_t index, float value)
{
    TB_ASSERT(instrument != NULL);
    TB_ASSERT(index < instrument->preset->value_count);
    const tb_sound_parameter *const parameter =
        tb_instrument_preset_parameter(instrument->preset, index, NULL);
    const float kept = tb_sound_parameter_keep(parameter, value);
    const tb_music_event event = tb_music_parameter(0, (uint32_t)index, kept);
    if (parameter->fixed || !tb_instrument_send(instrument, &event))
    {
        return false;
    }
    instrument->preset->values[index] = kept;
    return true;
}

void tb_instrument_get_status(const tb_instrument *instrument, tb_instrument_status *status)
{
    TB_ASSERT(instrument != NULL);
    TB_ASSERT(status != NULL);
    *status = TB_LITERAL(tb_instrument_status){
        .voices = tb_platform_atomic_size_load(&instrument->voices_sounding),
        .stolen = tb_platform_atomic_size_load(&instrument->stolen),
        .dropped = tb_platform_atomic_size_load(&instrument->queue.dropped),
        .faults = tb_platform_atomic_size_load(&instrument->faults),
        .silent = tb_platform_atomic_u32_load(&instrument->sounds) == 0,
        .settled = tb_platform_atomic_pointer_load(&instrument->incoming) == NULL &&
                   tb_platform_atomic_u32_load(&instrument->ringing) == 0};
}

/* ---------------------------------------------------------------------------
 * Notes, on the rendering thread.
 * ------------------------------------------------------------------------- */

static size_t frames_of(const tb_instrument *instrument, float seconds)
{
    const size_t frames = (size_t)(seconds * instrument->rate + 0.5f);
    return frames > 0 ? frames : 1;
}

/* What a type is told of a voice. */
static tb_voice describe(const tb_instrument *instrument, const program *from, const note *of,
                         const voice *one, const float *pitch)
{
    const tb_preset_layer *const layer = &from->preset->layers[one->layer];
    const float pressure =
        of->pressure > instrument->pressure ? of->pressure : instrument->pressure;
    return TB_LITERAL(tb_voice){
        .state = one->state,
        .rate = instrument->rate,
        .parameters = from->values + layer->first + TB_LAYER_COMMON_COUNT,
        .samples = layer->infos,
        .sample_count = layer->sample_count,
        .note = layer->zone.fixed_note >= 0.0f ? layer->zone.fixed_note : of->number,
        .velocity = of->velocity,
        .articulation = of->articulation,
        .seed = one->seed,
        .modulation = instrument->wheel,
        .pressure = pressure,
        .pitch = pitch,
    };
}

/* How far above the note a voice is at, in semitones, its layer is. */
static float layer_offset(const program *from, size_t layer)
{
    const float *const values = from->values + from->preset->layers[layer].first;
    return values[TB_LAYER_TRANSPOSE] + values[TB_LAYER_TUNE] * 0.01f;
}

static float frequency_of(const tb_instrument *instrument, float number)
{
    const float frequency = tb_dsp_note_frequency(number);
    const float most = instrument->rate * 0.5f;
    return frequency < most ? frequency : most;
}

static void fade_voice(const tb_instrument *instrument, voice *one)
{
    if (one->sounding && !one->fading)
    {
        one->fading = true;
        tb_ramp_to(&one->fade, 0.0f, frames_of(instrument, FADE_SECONDS));
    }
}

static void fade_note(const tb_instrument *instrument, const program *from, note *of)
{
    of->fading = true;
    of->released = true;
    for (size_t index = 0; index < from->voices_per_note; index++)
    {
        fade_voice(instrument, &of->voices[index]);
    }
}

static void release_note(const tb_instrument *instrument, const program *from, note *of)
{
    if (!of->sounding || of->released)
    {
        return;
    }
    of->released = true;
    of->held = false;
    for (size_t index = 0; index < from->voices_per_note; index++)
    {
        const voice *const one = &of->voices[index];
        const tb_preset_layer *const layer = &from->preset->layers[one->layer];
        const tb_instrument_type *const type = layer->type;
        const bool is_one_shot = from->values[layer->first + TB_LAYER_ONE_SHOT] > 0.5f;
        if (one->sounding && type->release != NULL && !is_one_shot)
        {
            const float pitch = frequency_of(instrument, (float)of->position.value +
                                                             layer_offset(from, one->layer));
            const tb_voice told = describe(instrument, from, of, one, &pitch);
            type->release(&told);
        }
    }
}

static void release_all(const tb_instrument *instrument, program *from)
{
    for (size_t index = 0; index < from->note_count; index++)
    {
        release_note(instrument, from, &from->notes[index]);
    }
}

static void fade_all(const tb_instrument *instrument, program *from)
{
    for (size_t index = 0; index < from->note_count; index++)
    {
        if (from->notes[index].sounding)
        {
            fade_note(instrument, from, &from->notes[index]);
        }
    }
}

/* The note of an id that is not let go, or NULL. */
static note *find_note(program *from, uint32_t id)
{
    for (size_t index = 0; index < from->note_count; index++)
    {
        note *const one = &from->notes[index];
        if (one->sounding && !one->released && one->id == id)
        {
            return one;
        }
    }
    return NULL;
}

static bool is_before(uint32_t serial, uint32_t other)
{
    return (int32_t)(serial - other) < 0;
}

/* Whether `one` is missed less than `other`: what is let go first, the quietest of that; and of
 * what is held, the oldest. */
static bool is_missed_less(const note *one, const note *other)
{
    if (one->released != other->released)
    {
        return one->released;
    }
    if (one->released && one->level != other->level)
    {
        return one->level < other->level;
    }
    return is_before(one->serial, other->serial);
}

/* Room for a note, made by cutting another short if there is none. */
static note *take_note(tb_instrument *instrument, program *from, size_t most)
{
    size_t sounding = 0;
    note *free_note = NULL;
    note *least = NULL;
    note *oldest_fading = NULL;
    for (size_t index = 0; index < from->note_count; index++)
    {
        note *const one = &from->notes[index];
        if (!one->sounding)
        {
            free_note = free_note == NULL ? one : free_note;
        }
        else if (one->fading)
        {
            oldest_fading = oldest_fading == NULL || is_before(one->serial, oldest_fading->serial)
                                ? one
                                : oldest_fading;
        }
        else
        {
            sounding++;
            least = least == NULL || is_missed_less(one, least) ? one : least;
        }
    }
    if (sounding >= most && least != NULL)
    {
        fade_note(instrument, from, least);
        (void)tb_platform_atomic_size_add(&instrument->stolen, 1);
    }
    /* With twice the notes there are, the only ones left without room are those that fade. */
    return free_note != NULL ? free_note : oldest_fading;
}

static uint32_t mix_seed(uint32_t serial, uint32_t layer)
{
    uint32_t mixed = serial * 0x9E3779B9u + layer * 0x85EBCA6Bu + 0x6A09E667u;
    mixed = (mixed ^ (mixed >> 16)) * 0x85EBCA6Bu;
    mixed = (mixed ^ (mixed >> 13)) * 0xC2B2AE35u;
    return mixed ^ (mixed >> 16);
}

static void choke(const tb_instrument *instrument, program *from, const note *by, uint32_t group)
{
    for (size_t index = 0; index < from->note_count; index++)
    {
        const note *const one = &from->notes[index];
        for (size_t at = 0; one != by && one->sounding && at < from->voices_per_note; at++)
        {
            if (from->preset->layers[one->voices[at].layer].zone.choke == group)
            {
                fade_voice(instrument, &one->voices[at]);
            }
        }
    }
}

static void strike(tb_instrument *instrument, const key *played, float from_position,
                   size_t glide_frames)
{
    program *const from = instrument->now;
    const size_t most =
        (player_mode)(int)from->values[TB_INSTRUMENT_MODE] == MODE_POLY ? from->note_count / 2 : 1;
    note *const made = take_note(instrument, from, most);
    voice *const voices = made->voices;
    size_t count = 0;
    for (size_t index = 0; index < from->voices_per_note; index++)
    {
        voices[index].sounding = false;
    }
    *made = TB_LITERAL(note){.sounding = true,
                             .id = played->id,
                             .serial = instrument->serial,
                             .number = played->number,
                             .velocity = played->velocity,
                             .articulation = played->articulation,
                             .level = played->velocity,
                             .voices = voices};
    instrument->serial++;
    tb_ramp_set(&made->position, from_position);
    tb_ramp_to(&made->position, played->number, glide_frames);
    for (size_t index = 0; index < from->preset->layer_count; index++)
    {
        const tb_preset_layer *const layer = &from->preset->layers[index];
        if (!is_in_zone(&layer->zone, played->number, played->velocity) ||
            count == from->voices_per_note)
        {
            continue;
        }
        if (layer->zone.choke != 0)
        {
            choke(instrument, from, made, layer->zone.choke);
        }
        voice *const one = &voices[count];
        unsigned char *const state = one->state;
        *one = TB_LITERAL(voice){.sounding = true,
                                 .layer = index,
                                 .seed = mix_seed(made->serial, (uint32_t)index),
                                 .state = state};
        tb_ramp_set(&one->fade, 1.0f);
        memset(state, 0, state_size_of(layer->type, instrument->rate));
        const float number =
            layer->zone.fixed_note >= 0.0f ? layer->zone.fixed_note : from_position;
        const float pitch = frequency_of(instrument, number + layer_offset(from, index));
        const tb_voice told = describe(instrument, from, made, one, &pitch);
        layer->type->start(&told);
        count++;
    }
    made->sounding = count > 0;
    from->last = made;
}

/* Whether a note's voices are those another note would have. */
static bool is_same_layers(const program *from, const note *of, const key *played)
{
    for (size_t index = 0; index < from->preset->layer_count; index++)
    {
        bool has = false;
        for (size_t at = 0; at < from->voices_per_note; at++)
        {
            has = has || (of->voices[at].sounding && of->voices[at].layer == index);
        }
        if (has != is_in_zone(&from->preset->layers[index].zone, played->number, of->velocity))
        {
            return false;
        }
    }
    return true;
}

static void play_key(tb_instrument *instrument, const key *played)
{
    program *const from = instrument->now;
    const player_mode mode = (player_mode)(int)from->values[TB_INSTRUMENT_MODE];
    const bool joined = mode == MODE_LEGATO || played->articulation == TB_ARTICULATION_LEGATO ||
                        played->articulation == TB_ARTICULATION_SLIDE;
    const bool has_last = from->last != NULL && from->last->sounding;
    const bool glides = has_last && (mode != MODE_POLY || joined);
    float glide = from->values[TB_INSTRUMENT_GLIDE];
    note *held = NULL;
    if (played->articulation == TB_ARTICULATION_SLIDE && glide < LEAST_SLIDE_SECONDS)
    {
        glide = LEAST_SLIDE_SECONDS;
    }
    const size_t frames = glide > 0.0f ? frames_of(instrument, glide) : 0;
    const float position =
        glides && frames > 0 ? (float)from->last->position.value : played->number;
    if (joined && has_last && !from->last->released && !from->last->fading)
    {
        held = &from->notes[from->last - from->notes];
    }
    if (held != NULL && is_same_layers(from, held, played))
    {
        held->id = played->id;
        held->number = played->number;
        held->held = false;
        tb_ramp_to(&held->position, played->number, frames);
        return;
    }
    strike(instrument, played, position, frames);
}

static const tb_sound_parameter note_range = {.name = "note", .maximum = 127.0f, .normal = 60.0f};
static const tb_sound_parameter velocity_range = {
    .name = "velocity", .maximum = 1.0f, .normal = 1.0f};

static void press(tb_instrument *instrument, const tb_music_event *event)
{
    program *const from = instrument->now;
    const key played = {.id = event->id,
                        .number = tb_sound_parameter_keep(&note_range, event->note),
                        .velocity = tb_sound_parameter_keep(&velocity_range, event->value),
                        .articulation = event->articulation};
    note *const again = find_note(from, event->id);
    if (again != NULL)
    {
        release_note(instrument, from, again);
    }
    if ((player_mode)(int)from->values[TB_INSTRUMENT_MODE] != MODE_POLY)
    {
        if (instrument->key_count == MOST_KEYS)
        {
            memmove(instrument->keys, instrument->keys + 1, (MOST_KEYS - 1) * sizeof(key));
            instrument->key_count--;
        }
        instrument->keys[instrument->key_count] = played;
        instrument->key_count++;
    }
    play_key(instrument, &played);
}

static void let_go(tb_instrument *instrument, uint32_t id)
{
    program *const from = instrument->now;
    note *const one = find_note(from, id);
    size_t kept = 0;
    for (size_t index = 0; index < instrument->key_count; index++)
    {
        if (instrument->keys[index].id != id)
        {
            instrument->keys[kept] = instrument->keys[index];
            kept++;
        }
    }
    instrument->key_count = kept;
    if (one != NULL && kept > 0 && (player_mode)(int)from->values[TB_INSTRUMENT_MODE] != MODE_POLY)
    {
        /* A key held under the one let go sounds again. */
        play_key(instrument, &instrument->keys[kept - 1]);
    }
    else if (one != NULL && instrument->pedal)
    {
        one->held = true;
    }
    else if (one != NULL)
    {
        release_note(instrument, from, one);
    }
    /* What rings on from the last preset is let go by its own ids. */
    note *const older = instrument->old == NULL ? NULL : find_note(instrument->old, id);
    if (older != NULL)
    {
        release_note(instrument, instrument->old, older);
    }
}

static void set_pedal(tb_instrument *instrument, bool down)
{
    program *const from = instrument->now;
    instrument->pedal = down;
    for (size_t index = 0; !down && index < from->note_count; index++)
    {
        if (from->notes[index].held)
        {
            release_note(instrument, from, &from->notes[index]);
        }
    }
}

static float share(float value)
{
    return value > 0.0f ? (value < 1.0f ? value : 1.0f) : 0.0f;
}

static void move_parameter(program *from, size_t index, float value)
{
    if (index < from->preset->value_count)
    {
        const tb_sound_parameter *const parameter =
            tb_instrument_preset_parameter(from->preset, index, NULL);
        if (!parameter->fixed)
        {
            from->preset->values[index] = tb_sound_parameter_keep(parameter, value);
            from->moving = true;
        }
    }
}

static void rest_controls(tb_instrument *instrument, size_t soon)
{
    program *const from = instrument->now;
    tb_ramp_to(&instrument->bend, 0.0f, soon);
    tb_ramp_to(&instrument->expression, 1.0f, soon);
    instrument->wheel_target = 0.0f;
    instrument->pressure = 0.0f;
    for (size_t index = 0; index < from->note_count; index++)
    {
        tb_ramp_to(&from->notes[index].bend, 0.0f, soon);
        from->notes[index].pressure = 0.0f;
    }
    set_pedal(instrument, false);
}

static void happen(tb_instrument *instrument, const tb_music_event *event)
{
    program *const from = instrument->now;
    note *const one = event->id == 0 ? NULL : find_note(from, event->id);
    const size_t soon = frames_of(instrument, SMOOTH_SECONDS);
    switch (event->kind)
    {
    case TB_MUSIC_NOTE_ON:
        press(instrument, event);
        break;
    case TB_MUSIC_NOTE_OFF:
        let_go(instrument, event->id);
        break;
    case TB_MUSIC_BEND:
        if (isfinite(event->value) && (event->id == 0 || one != NULL))
        {
            tb_ramp_to(event->id == 0 ? &instrument->bend : &one->bend, event->value, soon);
        }
        break;
    case TB_MUSIC_PRESSURE:
        if (one != NULL)
        {
            one->pressure = share(event->value);
        }
        else if (event->id == 0)
        {
            instrument->pressure = share(event->value);
        }
        break;
    case TB_MUSIC_EXPRESSION:
        tb_ramp_to(&instrument->expression, share(event->value), soon);
        break;
    case TB_MUSIC_MODULATION:
        instrument->wheel_target = share(event->value);
        break;
    case TB_MUSIC_SUSTAIN:
        set_pedal(instrument, event->value > 0.5f);
        break;
    case TB_MUSIC_PARAMETER:
        move_parameter(from, event->index, event->value);
        break;
    case TB_MUSIC_RELEASE_ALL:
        instrument->pedal = false;
        instrument->key_count = 0;
        release_all(instrument, from);
        break;
    case TB_MUSIC_SILENCE:
        instrument->pedal = false;
        instrument->key_count = 0;
        fade_all(instrument, from);
        if (instrument->old != NULL)
        {
            fade_all(instrument, instrument->old);
        }
        break;
    case TB_MUSIC_RESET_CONTROLS:
        rest_controls(instrument, soon);
        break;
    case TB_MUSIC_PARAMETER_REST:
        if (event->index < from->preset->value_count)
        {
            move_parameter(from, event->index, from->rest[event->index]);
        }
        break;
    case TB_MUSIC_INSTRUMENT:
        break;
    }
}

/* ---------------------------------------------------------------------------
 * Sound.
 * ------------------------------------------------------------------------- */

/* Gains that keep the loudness wherever a sound is, 1 and 1 in the middle. */
static void pan_gains(float gain, float pan, float *left, float *right)
{
    const float turn = (pan + 1.0f) * 0.25f * HALF_TURN;
    *left = gain * 1.41421356f * cosf(turn);
    *right = gain * 1.41421356f * sinf(turn);
}

static void smooth_values(const tb_instrument *instrument, program *from)
{
    bool moving = false;
    for (size_t index = 0; from->moving && index < from->preset->value_count; index++)
    {
        const float target = from->preset->values[index];
        if (target != from->values[index])
        {
            from->values[index] = tb_sound_parameter_approach(
                tb_instrument_preset_parameter(from->preset, index, NULL), from->values[index],
                target, instrument->smoothing);
            moving = true;
        }
    }
    from->moving = moving;
}

/* Returns whether its values moved, so that what is made of them has to be made again. */
static bool tick_program(const tb_instrument *instrument, program *from, bool at_once)
{
    const bool moved = from->moving || at_once;
    smooth_values(instrument, from);
    for (size_t index = 0; moved && index < from->preset->layer_count; index++)
    {
        const float *const values = from->values + from->preset->layers[index].first;
        layer_mix *const mix = &from->mixes[index];
        float left = 0.0f;
        float right = 0.0f;
        pan_gains(tb_dsp_gain(values[TB_LAYER_LEVEL]) * 0.70710678f, values[TB_LAYER_PAN], &left,
                  &right);
        tb_ramp_to(&mix->left, left, at_once ? 0 : TICK);
        tb_ramp_to(&mix->right, right, at_once ? 0 : TICK);
    }
    for (size_t index = 0; index < from->note_count; index++)
    {
        from->notes[index].level = from->notes[index].peak;
        from->notes[index].peak = 0.0f;
    }
    for (size_t index = 0; index < from->preset->effect_count; index++)
    {
        tb_effect_slot_bypass(&from->slots[index], effect_is_bypassed(from, index));
    }
    return moved;
}

static void tick(tb_instrument *instrument)
{
    const bool at_once = !instrument->master_known;
    const float *const values = instrument->now->values;
    float left = 0.0f;
    float right = 0.0f;
    instrument->wheel += (instrument->wheel_target - instrument->wheel) * instrument->smoothing;
    const bool moved = tick_program(instrument, instrument->now, at_once);
    if (instrument->old != NULL)
    {
        (void)tick_program(instrument, instrument->old, false);
    }
    if (!moved)
    {
        return;
    }
    pan_gains(tb_dsp_gain(values[TB_INSTRUMENT_VOLUME]), values[TB_INSTRUMENT_PAN], &left, &right);
    tb_ramp_to(&instrument->left, left, at_once ? 0 : TICK);
    tb_ramp_to(&instrument->right, right, at_once ? 0 : TICK);
    instrument->master_known = true;
}

/* Where a note is in some frames, in semitones. Returns whether it moves: if not, one is written.
 */
static bool place_note(const tb_instrument *instrument, const program *from, note *of,
                       const float *bends, float *places, size_t count)
{
    const float *const values = from->values;
    const float depth = (values[TB_INSTRUMENT_VIBRATO_DEPTH] +
                         instrument->wheel * values[TB_INSTRUMENT_WHEEL_DEPTH]) *
                        0.01f;
    const bool shakes = depth > 0.0001f;
    if (!shakes && of->position.left == 0 && of->bend.left == 0 && bends == NULL)
    {
        places[0] = (float)(of->position.value + of->bend.value + instrument->bend.value);
        return false;
    }
    float moves[TB_VOICE_MOST_FRAMES] = {0};
    tb_ramp_render(&of->position, places, count);
    tb_ramp_render(&of->bend, moves, count);
    tb_dsp_mix(places, moves, 1.0f, count);
    if (bends != NULL)
    {
        tb_dsp_mix(places, bends, 1.0f, count);
    }
    else
    {
        for (size_t frame = 0; frame < count; frame++)
        {
            places[frame] += (float)instrument->bend.value;
        }
    }
    if (shakes)
    {
        const float delay = values[TB_INSTRUMENT_VIBRATO_DELAY] * instrument->rate;
        const float rise = 1.0f / (VIBRATO_RISE_SECONDS * instrument->rate);
        tb_lfo_render(&of->vibrato, TB_LFO_SINE, values[TB_INSTRUMENT_VIBRATO_RATE],
                      instrument->rate, moves, count);
        for (size_t frame = 0; frame < count; frame++)
        {
            const float age = (float)(of->age + (uint32_t)frame);
            places[frame] += moves[frame] * depth * share((age - delay) * rise);
        }
    }
    return true;
}

static void mix_voice(const layer_mix *mix, const float *samples, float gain, float *left,
                      float *right, size_t count)
{
    if (mix->left_gains[0] == mix->left_gains[count - 1] &&
        mix->right_gains[0] == mix->right_gains[count - 1])
    {
        tb_dsp_mix(left, samples, gain * mix->left_gains[0], count);
        tb_dsp_mix(right, samples, gain * mix->right_gains[0], count);
        return;
    }
    for (size_t frame = 0; frame < count; frame++)
    {
        left[frame] += samples[frame] * gain * mix->left_gains[frame];
        right[frame] += samples[frame] * gain * mix->right_gains[frame];
    }
}

static float note_gain(const program *from, const note *of)
{
    const float amount = from->values[TB_INSTRUMENT_VELOCITY];
    const float soft = of->articulation == TB_ARTICULATION_GHOST ? GHOST_GAIN : 1.0f;
    return soft * (1.0f - amount + amount * of->velocity * of->velocity);
}

static size_t render_note(tb_instrument *instrument, program *from, note *of, const float *bends,
                          float *left, float *right, size_t count)
{
    float places[TB_VOICE_MOST_FRAMES] = {0};
    float pitches[TB_VOICE_MOST_FRAMES] = {0};
    float samples[TB_VOICE_MOST_FRAMES] = {0};
    const bool moves = place_note(instrument, from, of, bends, places, count);
    const float gain = note_gain(from, of);
    size_t sounding = 0;
    for (size_t index = 0; index < from->voices_per_note; index++)
    {
        voice *const one = &of->voices[index];
        const tb_preset_layer *const layer = &from->preset->layers[one->layer];
        if (!one->sounding)
        {
            continue;
        }
        const float fixed =
            layer->zone.fixed_note >= 0.0f ? layer->zone.fixed_note - of->number : 0.0f;
        const float offset = layer_offset(from, one->layer) + fixed;
        const float still = frequency_of(instrument, places[0] + offset);
        for (size_t frame = 0; frame < count; frame++)
        {
            pitches[frame] = moves ? frequency_of(instrument, places[frame] + offset) : still;
        }
        tb_voice told = describe(instrument, from, of, one, pitches);
        told.samples_out = samples;
        told.frames = count;
        told.since_tick = instrument->clock;
        one->sounding = layer->type->render(&told);
        const size_t no_numbers = tb_dsp_clean(samples, count);
        const float peak = tb_dsp_peak(samples, count);
        if (no_numbers > 0 || peak > RUNAWAY_LEVEL)
        {
            one->sounding = false;
            (void)tb_platform_atomic_size_add(&instrument->faults, 1);
            continue;
        }
        if (one->fading)
        {
            tb_ramp_apply(&one->fade, samples, count);
            one->sounding = one->sounding && one->fade.left > 0;
        }
        of->peak = peak > of->peak ? peak : of->peak;
        mix_voice(&from->mixes[one->layer], samples, gain, left, right, count);
        sounding += one->sounding ? 1u : 0u;
    }
    of->age += of->age < UINT32_MAX - (uint32_t)count ? (uint32_t)count : 0u;
    of->sounding = sounding > 0;
    return sounding;
}

static bool is_quiet(const program *from)
{
    for (size_t index = 0; index < from->preset->effect_count; index++)
    {
        if (!from->slots[index].asleep)
        {
            return false;
        }
    }
    return true;
}

/* The voices of a program, as loud as the player holds them, and then its effects. */
static size_t render_program(tb_instrument *instrument, program *from, const float *bends,
                             const float *levels, float *left, float *right, size_t count)
{
    size_t sounding = 0;
    tb_dsp_clear(left, count);
    tb_dsp_clear(right, count);
    for (size_t index = 0; index < from->preset->layer_count; index++)
    {
        layer_mix *const mix = &from->mixes[index];
        tb_ramp_render(&mix->left, mix->left_gains, count);
        tb_ramp_render(&mix->right, mix->right_gains, count);
    }
    for (size_t index = 0; index < from->note_count; index++)
    {
        if (from->notes[index].sounding)
        {
            sounding +=
                render_note(instrument, from, &from->notes[index], bends, left, right, count);
        }
    }
    tb_dsp_multiply(left, levels, count);
    tb_dsp_multiply(right, levels, count);
    for (size_t index = 0; index < from->preset->effect_count; index++)
    {
        tb_effect_slot_process(&from->slots[index], effect_values(from, index), instrument->clock,
                               NULL, NULL, left, right, count);
    }
    return sounding;
}

/* Some frames in which nothing happens, within a tick. Returns the voices that sound after them. */
static size_t render_piece(tb_instrument *instrument, float *left, float *right, size_t count)
{
    float bends[TB_VOICE_MOST_FRAMES] = {0};
    float levels[TB_VOICE_MOST_FRAMES] = {0};
    const bool bending = instrument->bend.left > 0;
    size_t sounding = 0;
    if (bending)
    {
        tb_ramp_render(&instrument->bend, bends, count);
    }
    tb_ramp_render(&instrument->expression, levels, count);
    sounding = render_program(instrument, instrument->now, bending ? bends : NULL, levels, left,
                              right, count);
    if (instrument->old != NULL)
    {
        float old_left[TB_VOICE_MOST_FRAMES] = {0};
        float old_right[TB_VOICE_MOST_FRAMES] = {0};
        program *const old = instrument->old;
        const size_t ringing = render_program(instrument, old, bending ? bends : NULL, levels,
                                              old_left, old_right, count);
        const bool is_over = old->cut ? old->level.left <= count : ringing == 0 && is_quiet(old);
        tb_ramp_render(&old->level, levels, count);
        tb_dsp_multiply(old_left, levels, count);
        tb_dsp_multiply(old_right, levels, count);
        tb_dsp_mix(left, old_left, 1.0f, count);
        tb_dsp_mix(right, old_right, 1.0f, count);
        if (is_over)
        {
            tb_returned_add(&instrument->outgoing, &instrument->old->returned);
            instrument->old = NULL;
            tb_platform_atomic_u32_store(&instrument->ringing, 0);
        }
        sounding += ringing;
    }
    tb_ramp_apply(&instrument->left, left, count);
    tb_ramp_apply(&instrument->right, right, count);
    return sounding;
}

/* Take up a preset that was given. */
static void take_up(tb_instrument *instrument)
{
    program *const given = (program *)tb_platform_atomic_pointer_load(&instrument->incoming);
    if (given == NULL)
    {
        return;
    }
    if (is_same_shape(given->preset, instrument->now->preset))
    {
        tb_instrument_preset *const before = instrument->now->preset;
        float *const rest_before = instrument->now->rest;
        instrument->now->preset = given->preset;
        instrument->now->rest = given->rest;
        instrument->now->generation = given->generation;
        instrument->now->moving = true;
        given->preset = before;
        given->rest = rest_before;
        tb_returned_add(&instrument->outgoing, &given->returned);
        tb_platform_atomic_pointer_store(&instrument->incoming, NULL);
        return;
    }
    if (instrument->old != NULL)
    {
        /* Two do not ring out at once: what is left of the older is cut short. */
        if (!instrument->old->cut)
        {
            instrument->old->cut = true;
            tb_ramp_to(&instrument->old->level, 0.0f, frames_of(instrument, FADE_SECONDS));
        }
        return;
    }
    instrument->old = instrument->now;
    instrument->now = given;
    instrument->key_count = 0;
    release_all(instrument, instrument->old);
    /* The gains of its layers begin where they are, and do not rise to there. */
    (void)tick_program(instrument, given, true);
    given->moving = true; /* The next tick moves the gains of the whole to where it has them. */
    tb_platform_atomic_u32_store(&instrument->ringing, 1);
    tb_platform_atomic_pointer_store(&instrument->incoming, NULL);
}

static void take_events(tb_instrument *instrument)
{
    for (const tb_sent_event *next = tb_event_queue_next(&instrument->queue); next != NULL;
         next = tb_event_queue_next(&instrument->queue))
    {
        if (is_before(instrument->now->generation, next->generation))
        {
            break; /* For a preset that is not taken up yet. */
        }
        const bool is_numbered =
            next->event.kind == TB_MUSIC_PARAMETER || next->event.kind == TB_MUSIC_PARAMETER_REST;
        if (!is_numbered || next->generation == instrument->now->generation)
        {
            happen(instrument, &next->event);
        }
        tb_event_queue_take(&instrument->queue);
    }
}

size_t tb_instrument_find_playing(tb_instrument *instrument, const char *name)
{
    TB_ASSERT(instrument != NULL);
    if (!instrument->is_taken_up)
    {
        take_up(instrument);
        instrument->is_taken_up = true;
    }
    return tb_instrument_preset_find(instrument->now->preset, name);
}

void tb_instrument_render(tb_instrument *instrument, const tb_music_event *events,
                          size_t event_count, float *left, float *right, size_t frames)
{
    TB_ASSERT(instrument != NULL);
    TB_ASSERT(events != NULL || event_count == 0);
    TB_ASSERT((left != NULL && right != NULL) || frames == 0);
    size_t at = 0;
    size_t next = 0;
    size_t sounding = tb_platform_atomic_size_load(&instrument->voices_sounding);
    if (!instrument->is_taken_up)
    {
        take_up(instrument);
    }
    instrument->is_taken_up = false;
    take_events(instrument);
    while (at < frames)
    {
        while (next < event_count && events[next].frame <= at)
        {
            happen(instrument, &events[next]);
            next++;
        }
        if (instrument->clock == 0)
        {
            tick(instrument);
        }
        size_t count = TICK - instrument->clock;
        count = count < frames - at ? count : frames - at;
        if (next < event_count && events[next].frame - at < count)
        {
            count = events[next].frame - at;
        }
        sounding = render_piece(instrument, left + at, right + at, count);
        instrument->clock = (instrument->clock + (uint32_t)count) % (uint32_t)TICK;
        at += count;
    }
    for (; next < event_count; next++)
    {
        happen(instrument, &events[next]);
    }
    tb_platform_atomic_size_store(&instrument->voices_sounding, sounding);
    tb_platform_atomic_u32_store(
        &instrument->sounds,
        sounding > 0 || instrument->old != NULL || !is_quiet(instrument->now) ? 1u : 0u);
}

size_t tb_instrument_latency(const tb_instrument *instrument)
{
    TB_ASSERT(instrument != NULL);
    const tb_instrument_preset *const preset = instrument->preset;
    size_t latency = 0;
    for (size_t index = 0; index < preset->effect_count; index++)
    {
        const tb_preset_effect *const effect = &preset->effects[index];
        const float *const values = preset->values + effect->first + TB_EFFECT_SHARED_COUNT;
        latency +=
            effect->type->latency == NULL ? 0 : effect->type->latency(values, instrument->rate);
    }
    return latency;
}

static void silence(program *from)
{
    for (size_t index = 0; index < from->preset->effect_count; index++)
    {
        from->slots[index].bypassed = effect_is_bypassed(from, index);
        tb_effect_slot_reset(&from->slots[index], effect_values(from, index));
    }
    for (size_t index = 0; index < from->note_count; index++)
    {
        from->notes[index].sounding = false;
        from->notes[index].held = false;
    }
    from->last = NULL;
}

void tb_instrument_reset(tb_instrument *instrument)
{
    TB_ASSERT(instrument != NULL);
    program *const from = instrument->now;
    memcpy(from->values, from->preset->values, from->preset->value_count * sizeof(float));
    silence(from);
    if (instrument->old != NULL)
    {
        silence(instrument->old);
    }
    instrument->clock = 0;
    instrument->serial = 0;
    instrument->key_count = 0;
    instrument->pedal = false;
    instrument->wheel = 0.0f;
    instrument->wheel_target = 0.0f;
    instrument->pressure = 0.0f;
    instrument->master_known = false;
    tb_ramp_set(&instrument->bend, 0.0f);
    tb_ramp_set(&instrument->expression, 1.0f);
    tb_event_queue_empty(&instrument->queue);
    tb_platform_atomic_size_store(&instrument->voices_sounding, 0);
    tb_platform_atomic_u32_store(&instrument->sounds, 0);
}
