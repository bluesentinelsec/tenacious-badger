/* An effect at work. What a type does not see to is here: parameters that move, letting sound
 * through as it is, and resting once its tail has ended. */
#include "effect_slot.h"

#include "badger/assert.h"
#include "badger/str.h"

#include "../core/blocks.h"

#include <math.h>
#include <string.h>

#define TICK ((size_t)TB_EFFECT_MOST_FRAMES)
#define BYPASS_SECONDS 0.005f
/* A delay line keeps this much more than the longest delay. */
#define LINE_MARGIN ((size_t)4)

struct tb_effect
{
    tb_blocks blocks;
    tb_effect_slot slot;
    void *memory;
    float smoothing;
    float *values;  /* As they are now, */
    float *targets; /* and where they go. */
    bool moving;
    size_t clock; /* Frames since the last tick. */
};

static size_t round_up(size_t size)
{
    return (size + 15u) & ~(size_t)15u;
}

static const tb_sound_parameter shared_parameters[TB_EFFECT_SHARED_COUNT] = {
    {.name = "bypass",
     .unit = TB_SOUND_UNIT_SWITCH,
     .maximum = 1.0f,
     .doc = "Lets sound through as it is."},
};

tb_sound_table tb_effect_type_table(const tb_effect_type *type)
{
    return TB_LITERAL(tb_sound_table){.owner = type->name,
                                      .shared = shared_parameters,
                                      .shared_count = TB_EFFECT_SHARED_COUNT,
                                      .own = type->parameters,
                                      .own_count = type->parameter_count,
                                      .version = type->version,
                                      .migrate = type->migrate};
}

static size_t state_bytes_of(const tb_effect_type *type, float rate)
{
    return round_up(round_up(type->state_size) +
                    (type->extra_size == NULL ? 0 : type->extra_size(rate)));
}

static size_t latency_of(const tb_effect_type *type, float rate, const float *parameters)
{
    return type->latency == NULL ? 0 : type->latency(parameters, rate);
}

size_t tb_effect_slot_size(const tb_effect_type *type, float rate, const float *parameters)
{
    const size_t line = latency_of(type, rate, parameters) + LINE_MARGIN;
    return state_bytes_of(type, rate) + 2 * round_up(line * sizeof(float));
}

static tb_effect_block block_of(const tb_effect_slot *slot, const float *parameters)
{
    return TB_LITERAL(tb_effect_block){
        .state = slot->state, .rate = slot->rate, .parameters = parameters};
}

void tb_effect_slot_reset(tb_effect_slot *slot, const float *parameters)
{
    const size_t line = slot->latency + LINE_MARGIN;
    float *const lines = (float *)(void *)(slot->state + slot->state_bytes);
    const tb_effect_block block = block_of(slot, parameters);
    memset(slot->state, 0, slot->state_bytes);
    memset(lines, 0, 2 * round_up(line * sizeof(float)));
    tb_delay_line_init(&slot->dry[0], lines, line);
    tb_delay_line_init(&slot->dry[1], lines + round_up(line * sizeof(float)) / sizeof(float), line);
    tb_ramp_set(&slot->wet, slot->bypassed ? 0.0f : 1.0f);
    slot->quiet = 0;
    slot->asleep = true;
    if (slot->type->start != NULL)
    {
        slot->type->start(&block);
    }
}

void tb_effect_slot_start(tb_effect_slot *slot, const tb_effect_type *type, float rate,
                          const float *parameters, bool bypassed, void *memory)
{
    *slot = TB_LITERAL(tb_effect_slot){.type = type,
                                       .rate = rate,
                                       .state = (unsigned char *)memory,
                                       .state_bytes = state_bytes_of(type, rate),
                                       .latency = latency_of(type, rate, parameters),
                                       .bypassed = bypassed};
    tb_effect_slot_reset(slot, parameters);
}

void tb_effect_slot_bypass(tb_effect_slot *slot, bool bypassed)
{
    if (slot->bypassed != bypassed)
    {
        slot->bypassed = bypassed;
        tb_ramp_to(&slot->wet, bypassed ? 0.0f : 1.0f, (size_t)(BYPASS_SECONDS * slot->rate));
    }
}

/* Where sound begins in some frames, or their count. */
static size_t first_sound(const float *left, const float *right, size_t frames)
{
    size_t at = 0;
    while (at < frames && left[at] == 0.0f && right[at] == 0.0f)
    {
        at++;
    }
    return at;
}

/* How many frames without sound end them. */
static size_t silence_at_end(const float *left, const float *right, size_t frames)
{
    size_t count = 0;
    while (count < frames && left[frames - 1 - count] == 0.0f && right[frames - 1 - count] == 0.0f)
    {
        count++;
    }
    return count;
}

static void process_awake(tb_effect_slot *slot, const float *parameters, size_t since_tick,
                          const float *key_left, const float *key_right, float *left, float *right,
                          size_t frames)
{
    float dry[2][TB_EFFECT_MOST_FRAMES] = {{0}};
    float wet[TB_EFFECT_MOST_FRAMES] = {0};
    const bool mixes = slot->bypassed || slot->wet.left > 0;
    tb_effect_block block = block_of(slot, parameters);
    for (size_t frame = 0; frame < frames; frame++)
    {
        tb_delay_line_write(&slot->dry[0], left[frame]);
        tb_delay_line_write(&slot->dry[1], right[frame]);
        dry[0][frame] = tb_delay_line_read(&slot->dry[0], slot->latency + 1);
        dry[1][frame] = tb_delay_line_read(&slot->dry[1], slot->latency + 1);
    }
    block.since_tick = since_tick;
    block.key_left = slot->type->keyed ? key_left : NULL;
    block.key_right = slot->type->keyed ? key_right : NULL;
    block.left = left;
    block.right = right;
    block.frames = frames;
    slot->type->process(&block);
    (void)tb_dsp_clean(left, frames);
    (void)tb_dsp_clean(right, frames);
    if (!mixes)
    {
        return;
    }
    tb_ramp_render(&slot->wet, wet, frames);
    for (size_t frame = 0; frame < frames; frame++)
    {
        left[frame] = dry[0][frame] + (left[frame] - dry[0][frame]) * wet[frame];
        right[frame] = dry[1][frame] + (right[frame] - dry[1][frame]) * wet[frame];
    }
}

void tb_effect_slot_process(tb_effect_slot *slot, const float *parameters, size_t since_tick,
                            const float *key_left, const float *key_right, float *left,
                            float *right, size_t frames)
{
    size_t at = 0;
    if (since_tick == 0 && !slot->asleep)
    {
        const float tail = slot->type->tail == NULL ? 0.0f : slot->type->tail(parameters);
        slot->asleep = slot->quiet > slot->latency + (size_t)(tail * slot->rate);
    }
    if (slot->asleep)
    {
        /* It wakes at the frame that sounds and not with the block that holds it, so that blocks
         * change nothing. */
        at = first_sound(left, right, frames);
        if (at == frames)
        {
            return;
        }
        slot->asleep = false;
    }
    const size_t silence = silence_at_end(left + at, right + at, frames - at);
    slot->quiet = silence == frames - at ? slot->quiet + silence : silence;
    process_awake(slot, parameters, since_tick + at, key_left == NULL ? NULL : key_left + at,
                  key_right == NULL ? NULL : key_right + at, left + at, right + at, frames - at);
}

tb_effect_result tb_effect_create(const tb_effect_type *type, float rate, const float *values,
                                  const tb_allocator *allocator, tb_effect **effect)
{
    TB_ASSERT(type != NULL);
    TB_ASSERT(effect != NULL);
    *effect = NULL;
    if (!(rate >= 8000.0f && rate <= 192000.0f))
    {
        return TB_EFFECT_INVALID;
    }
    const size_t count = type->parameter_count;
    const tb_blocks blocks = tb_blocks_make(allocator);
    tb_effect *const made = TB_BLOCKS_NEW(&blocks, tb_effect);
    made->blocks = blocks;
    made->smoothing = 1.0f - expf(-(float)TICK / (TB_EFFECT_SMOOTH_SECONDS * rate));
    made->values = (float *)tb_blocks_calloc(&blocks, count + 1, sizeof(float));
    made->targets = (float *)tb_blocks_calloc(&blocks, count + 1, sizeof(float));
    for (size_t index = 0; index < count; index++)
    {
        const tb_sound_parameter *const parameter = &type->parameters[index];
        made->targets[index] =
            values == NULL ? parameter->normal : tb_sound_parameter_keep(parameter, values[index]);
        made->values[index] = made->targets[index];
    }
    made->memory = tb_blocks_alloc(&blocks, tb_effect_slot_size(type, rate, made->values));
    tb_effect_slot_start(&made->slot, type, rate, made->values, false, made->memory);
    *effect = made;
    return TB_EFFECT_OK;
}

void tb_effect_destroy(tb_effect *effect)
{
    if (effect == NULL)
    {
        return;
    }
    const tb_blocks blocks = effect->blocks;
    tb_blocks_free(&blocks, effect->values);
    tb_blocks_free(&blocks, effect->targets);
    tb_blocks_free(&blocks, effect->memory);
    tb_blocks_free(&blocks, effect);
}

size_t tb_effect_find(const tb_effect *effect, const char *name)
{
    TB_ASSERT(effect != NULL);
    TB_ASSERT(name != NULL);
    return tb_sound_parameter_find(effect->slot.type->parameters,
                                   effect->slot.type->parameter_count, name, tb_str_length(name));
}

bool tb_effect_set(tb_effect *effect, size_t index, float value)
{
    TB_ASSERT(effect != NULL);
    TB_ASSERT(index < effect->slot.type->parameter_count);
    const tb_sound_parameter *const parameter = &effect->slot.type->parameters[index];
    if (parameter->fixed)
    {
        return false;
    }
    effect->targets[index] = tb_sound_parameter_keep(parameter, value);
    effect->moving = true;
    return true;
}

float tb_effect_get(const tb_effect *effect, size_t index)
{
    TB_ASSERT(effect != NULL);
    TB_ASSERT(index < effect->slot.type->parameter_count);
    return effect->targets[index];
}

void tb_effect_bypass(tb_effect *effect, bool bypassed)
{
    TB_ASSERT(effect != NULL);
    tb_effect_slot_bypass(&effect->slot, bypassed);
}

static void move_values(tb_effect *effect)
{
    bool moving = false;
    for (size_t index = 0; effect->moving && index < effect->slot.type->parameter_count; index++)
    {
        if (effect->values[index] != effect->targets[index])
        {
            effect->values[index] = tb_sound_parameter_approach(
                &effect->slot.type->parameters[index], effect->values[index],
                effect->targets[index], effect->smoothing);
            moving = true;
        }
    }
    effect->moving = moving;
}

void tb_effect_process(tb_effect *effect, float *left, float *right, const float *key_left,
                       const float *key_right, size_t frames)
{
    TB_ASSERT(effect != NULL);
    TB_ASSERT((left != NULL && right != NULL) || frames == 0);
    TB_ASSERT((key_left == NULL) == (key_right == NULL));
    for (size_t at = 0; at < frames;)
    {
        size_t count = TICK - effect->clock;
        count = count < frames - at ? count : frames - at;
        if (effect->clock == 0)
        {
            move_values(effect);
        }
        tb_effect_slot_process(
            &effect->slot, effect->values, effect->clock, key_left == NULL ? NULL : key_left + at,
            key_right == NULL ? NULL : key_right + at, left + at, right + at, count);
        effect->clock = (effect->clock + count) % TICK;
        at += count;
    }
}

size_t tb_effect_latency(const tb_effect *effect)
{
    TB_ASSERT(effect != NULL);
    return effect->slot.latency;
}

float tb_effect_tail(const tb_effect *effect)
{
    TB_ASSERT(effect != NULL);
    return effect->slot.type->tail == NULL ? 0.0f : effect->slot.type->tail(effect->targets);
}

void tb_effect_reset(tb_effect *effect)
{
    TB_ASSERT(effect != NULL);
    memcpy(effect->values, effect->targets, effect->slot.type->parameter_count * sizeof(float));
    effect->clock = 0;
    tb_effect_slot_reset(&effect->slot, effect->values);
}
