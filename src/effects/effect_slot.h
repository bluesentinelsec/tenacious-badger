/* Private to the engine: an effect at work in memory and with parameters that its owner keeps. An
 * owner ticks: it moves the parameters every TB_EFFECT_MOST_FRAMES frames and not between, and
 * gives no more frames at once than are left of the tick. */
#ifndef TB_EFFECTS_EFFECT_SLOT_H
#define TB_EFFECTS_EFFECT_SLOT_H

#include "badger/dsp.h"
#include "badger/sound_effect.h"

#include "../sound/sound_file.h"

/* Seconds in which a parameter goes most of its way. */
#define TB_EFFECT_SMOOTH_SECONDS 0.005f

typedef struct tb_effect_slot
{
    const tb_effect_type *type;
    float rate;
    unsigned char *state;
    size_t state_bytes;
    size_t latency;
    size_t quiet; /* Frames since something entered it. */
    bool asleep;  /* Its tail has ended, and nothing enters it. */
    bool bypassed;
    tb_ramp wet;
    tb_delay_line dry[2]; /* The sound as it was, as late as the effect is. */
} tb_effect_slot;

/* A type's parameters, with none that all effects have. */
tb_sound_table tb_effect_type_table(const tb_effect_type *type);

/* What a slot takes, 16-byte aligned. Of the parameters, the fixed ones matter. */
size_t tb_effect_slot_size(const tb_effect_type *type, float rate, const float *parameters);

/* Begin in memory of that size, which is zeroed here. */
void tb_effect_slot_start(tb_effect_slot *slot, const tb_effect_type *type, float rate,
                          const float *parameters, bool bypassed, void *memory);

/* Forget every sound. */
void tb_effect_slot_reset(tb_effect_slot *slot, const float *parameters);

void tb_effect_slot_bypass(tb_effect_slot *slot, bool bypassed);

/* Change some frames of a tick. The keys may be NULL. */
void tb_effect_slot_process(tb_effect_slot *slot, const float *parameters, size_t since_tick,
                            const float *key_left, const float *key_right, float *left,
                            float *right, size_t frames);

#endif
