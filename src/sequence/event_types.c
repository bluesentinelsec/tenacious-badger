/* The engine's own event processors. */
#include "badger/event_processor.h"

#include "badger/assert.h"

#include <math.h>
#include <string.h>

/* ---------------------------------------------------------------------------
 * Transposer.
 * ------------------------------------------------------------------------- */

typedef enum transposer_parameter
{
    TRANSPOSER_SEMITONES,
    TRANSPOSER_CENTS,
    TRANSPOSER_LOWEST,
    TRANSPOSER_HIGHEST,
    TRANSPOSER_PARAMETER_COUNT
} transposer_parameter;

static const tb_sound_parameter transposer_parameters[TRANSPOSER_PARAMETER_COUNT] = {
    {.name = "semitones",
     .unit = TB_SOUND_UNIT_COUNT,
     .minimum = -48.0f,
     .maximum = 48.0f,
     .doc = "How far up, or down below 0."},
    {.name = "cents",
     .unit = TB_SOUND_UNIT_CENTS,
     .minimum = -100.0f,
     .maximum = 100.0f,
     .doc = "And how much further."},
    {.name = "lowest",
     .unit = TB_SOUND_UNIT_COUNT,
     .maximum = 127.0f,
     .doc = "Notes below it, as they come, are left as they are."},
    {.name = "highest",
     .unit = TB_SOUND_UNIT_COUNT,
     .maximum = 127.0f,
     .normal = 127.0f,
     .doc = "Notes above it, as they come, are left as they are."},
};

static void transpose(const tb_event_block *block)
{
    const float *const values = block->parameters;
    const float move = values[TRANSPOSER_SEMITONES] + values[TRANSPOSER_CENTS] * 0.01f;
    for (size_t index = 0; index < block->event_count; index++)
    {
        tb_music_event event = block->events[index];
        if (event.kind == TB_MUSIC_NOTE_ON && event.note >= values[TRANSPOSER_LOWEST] &&
            event.note <= values[TRANSPOSER_HIGHEST])
        {
            event.note += move;
            /* Past the ends of the range it keeps its name, in the nearest octave that there is. */
            while (event.note > 127.0f)
            {
                event.note -= 12.0f;
            }
            while (event.note < 0.0f)
            {
                event.note += 12.0f;
            }
        }
        (void)tb_event_processor_give(block->to, &event);
    }
}

const tb_event_processor_type *tb_event_processor_type_transposer(void)
{
    static const tb_event_processor_type type = {.name = "transposer",
                                                 .label = "Transposer",
                                                 .doc = "Moves notes up or down.",
                                                 .version = 1,
                                                 .parameters = transposer_parameters,
                                                 .parameter_count = TRANSPOSER_PARAMETER_COUNT,
                                                 .process = transpose};
    return &type;
}

/* ---------------------------------------------------------------------------
 * Arpeggiator.
 * ------------------------------------------------------------------------- */

#define MOST_KEYS ((size_t)32)
#define FIRST_STEP_ID 0x20000000u
/* Two times nearer than this, in quarters, are one. */
#define INSTANT 1e-7

typedef enum arpeggiator_parameter
{
    ARPEGGIATOR_RATE,
    ARPEGGIATOR_ORDER,
    ARPEGGIATOR_GATE,
    ARPEGGIATOR_OCTAVES,
    ARPEGGIATOR_PARAMETER_COUNT
} arpeggiator_parameter;

typedef enum step_order
{
    ORDER_UP,
    ORDER_DOWN,
    ORDER_UP_DOWN,
    ORDER_PLAYED,
    ORDER_RANDOM
} step_order;

static const char *const order_names[] = {"up", "down", "up_down", "played", "random"};

static const tb_sound_parameter arpeggiator_parameters[ARPEGGIATOR_PARAMETER_COUNT] = {
    {.name = "rate",
     .minimum = 0.25f,
     .maximum = 32.0f,
     .normal = 4.0f,
     .doc = "Notes in a quarter: 2 for eighths, 3 for triplets, 4 for sixteenths."},
    {.name = "order",
     .unit = TB_SOUND_UNIT_CHOICE,
     .maximum = 4.0f,
     .choices = order_names,
     .doc = "In which order the notes that are held are played."},
    {.name = "gate",
     .minimum = 0.05f,
     .maximum = 1.0f,
     .normal = 0.5f,
     .doc = "How much of its time a note sounds."},
    {.name = "octaves",
     .unit = TB_SOUND_UNIT_COUNT,
     .minimum = 1.0f,
     .maximum = 4.0f,
     .normal = 1.0f,
     .doc = "Over how many octaves, upward from where the notes are held."},
};

typedef struct held_key
{
    uint32_t id;
    float note;
    float velocity;
} held_key;

/* Time is in quarters: of the clock while it runs, and the arpeggiator's own while it does not. */
typedef struct arpeggiator
{
    held_key keys[MOST_KEYS]; /* As they were played. */
    size_t key_count;
    uint64_t step; /* Since the first key. */
    uint32_t random;
    uint32_t next_id;
    bool was_running;
    bool has_stepped; /* Since the first key: when, in `last_step`. */
    bool is_sounding;
    uint32_t sounding;
    double now;       /* Where the next block is expected to begin. */
    double last_step; /* When the last note began. */
    double note_end;
} arpeggiator;

/* The key at a place from the lowest. */
static const held_key *key_by_pitch(const arpeggiator *state, size_t place)
{
    const held_key *found = &state->keys[0];
    for (size_t index = 0; index < state->key_count; index++)
    {
        const held_key *const one = &state->keys[index];
        size_t below = 0;
        for (size_t other = 0; other < state->key_count; other++)
        {
            below += state->keys[other].note < one->note ||
                             (state->keys[other].note == one->note && other < index)
                         ? 1
                         : 0;
        }
        found = below == place ? one : found;
    }
    return found;
}

static size_t place_of_step(arpeggiator *state, step_order order, size_t count)
{
    TB_ASSERT(count > 0);
    const size_t turn = count > 1 ? 2 * count - 2 : 1;
    size_t place = (size_t)(state->step % count);
    switch (order)
    {
    case ORDER_UP:
    case ORDER_PLAYED:
        break;
    case ORDER_DOWN:
        place = count - 1 - place;
        break;
    case ORDER_UP_DOWN:
        place = (size_t)(state->step % turn);
        place = place < count ? place : turn - place;
        break;
    case ORDER_RANDOM:
        state->random = state->random * 1664525u + 1013904223u;
        place = (size_t)((state->random >> 8) % (uint32_t)count);
        break;
    }
    return place;
}

static void end_note(const tb_event_block *block, arpeggiator *state, size_t frame)
{
    if (state->is_sounding)
    {
        const tb_music_event off = tb_music_note_off((uint32_t)frame, state->sounding);
        (void)tb_event_processor_give(block->to, &off);
        state->is_sounding = false;
    }
}

static void begin_note(const tb_event_block *block, arpeggiator *state, size_t frame, double when)
{
    const float *const values = block->parameters;
    const step_order order = (step_order)(int)values[ARPEGGIATOR_ORDER];
    const size_t octaves = (size_t)values[ARPEGGIATOR_OCTAVES];
    const size_t place = place_of_step(state, order, state->key_count * octaves);
    const size_t within = place % state->key_count;
    const held_key *const key =
        order == ORDER_PLAYED ? &state->keys[within] : key_by_pitch(state, within);
    float number = key->note + 12.0f * (float)(place / state->key_count);
    while (number > 127.0f)
    {
        number -= 12.0f;
    }
    end_note(block, state, frame);
    state->sounding = FIRST_STEP_ID + state->next_id % FIRST_STEP_ID;
    state->next_id++;
    const tb_music_event on =
        tb_music_note_on((uint32_t)frame, state->sounding, number, key->velocity);
    state->is_sounding = tb_event_processor_give(block->to, &on);
    state->note_end = when + (double)values[ARPEGGIATOR_GATE] / (double)values[ARPEGGIATOR_RATE];
    state->last_step = when;
    state->has_stepped = true;
    state->step++;
}

/* When the next note begins, from a time on. */
static double next_step(const tb_event_block *block, const arpeggiator *state, double from)
{
    const double rate = (double)block->parameters[ARPEGGIATOR_RATE];
    if (block->clock.running)
    {
        const double step = ceil(from * rate - INSTANT) / rate;
        return state->has_stepped && step <= state->last_step + INSTANT
                   ? (floor(state->last_step * rate + INSTANT) + 1.0) / rate
                   : step;
    }
    /* With no beat to keep to, the first key is the beat. */
    return state->has_stepped ? fmax(state->last_step + 1.0 / rate, from)
                              : from + 0.5 * block->clock.quarters_per_frame;
}

/* Play the steps of some frames, from `at` until `until`. */
static void play_steps(const tb_event_block *block, arpeggiator *state, size_t at, size_t until)
{
    const double per_frame = block->clock.quarters_per_frame;
    /* What a frame is nearest to is its own. */
    double from = state->now + ((double)at - 0.5) * per_frame;
    while (at < until)
    {
        const double step = state->key_count > 0 ? next_step(block, state, from) : (double)INFINITY;
        const double end = state->is_sounding ? state->note_end : (double)INFINITY;
        const bool ends = end <= step;
        const double when = ends ? end : step;
        const double frame = floor((when - state->now) / per_frame + 0.5);
        if (!(frame < (double)until))
        {
            return;
        }
        at = frame > (double)at ? (size_t)frame : at;
        if (ends)
        {
            end_note(block, state, at);
        }
        else
        {
            begin_note(block, state, at, when);
        }
        from = when;
    }
}

static void press_key(arpeggiator *state, const tb_music_event *event)
{
    if (state->key_count == MOST_KEYS)
    {
        memmove(state->keys, state->keys + 1, (MOST_KEYS - 1) * sizeof(state->keys[0]));
        state->key_count--;
    }
    if (state->key_count == 0)
    {
        state->step = 0;
        state->random = 1;
        state->has_stepped = false;
    }
    held_key *const key = &state->keys[state->key_count];
    key->id = event->id;
    key->note = event->note;
    key->velocity = event->value;
    state->key_count++;
}

static void let_go_of_key(arpeggiator *state, uint32_t id)
{
    size_t kept = 0;
    for (size_t index = 0; index < state->key_count; index++)
    {
        if (state->keys[index].id != id)
        {
            state->keys[kept] = state->keys[index];
            kept++;
        }
    }
    state->key_count = kept;
}

static void take_event(const tb_event_block *block, arpeggiator *state, const tb_music_event *event)
{
    if (event->kind == TB_MUSIC_NOTE_ON)
    {
        press_key(state, event);
        return;
    }
    if (event->kind == TB_MUSIC_NOTE_OFF)
    {
        let_go_of_key(state, event->id);
        return;
    }
    if (event->kind == TB_MUSIC_RELEASE_ALL || event->kind == TB_MUSIC_SILENCE)
    {
        state->key_count = 0;
        state->is_sounding = false;
    }
    (void)tb_event_processor_give(block->to, event);
}

static void arpeggiate(const tb_event_block *block)
{
    arpeggiator *const state = (arpeggiator *)block->state;
    const bool is_running = block->clock.running;
    size_t at = 0;
    if (is_running != state->was_running ||
        (is_running && fabs(block->clock.quarters - state->now) > INSTANT))
    {
        /* Time has jumped. What sounds belongs to where it was. */
        end_note(block, state, 0);
        state->has_stepped = false;
        state->now = is_running ? block->clock.quarters : 0.0;
        state->was_running = is_running;
    }
    for (size_t index = 0; index < block->event_count; index++)
    {
        const tb_music_event *const event = &block->events[index];
        const size_t frame = event->frame < block->frames ? event->frame : block->frames;
        if (frame > at)
        {
            play_steps(block, state, at, frame);
            at = frame;
        }
        take_event(block, state, event);
    }
    play_steps(block, state, at, block->frames);
    state->now += (double)block->frames * block->clock.quarters_per_frame;
}

const tb_event_processor_type *tb_event_processor_type_arpeggiator(void)
{
    static const tb_event_processor_type type = {
        .name = "arpeggiator",
        .label = "Arpeggiator",
        .doc = "Plays the notes that are held one after another, in time.",
        .version = 1,
        .parameters = arpeggiator_parameters,
        .parameter_count = ARPEGGIATOR_PARAMETER_COUNT,
        .state_size = sizeof(arpeggiator),
        .process = arpeggiate};
    return &type;
}
