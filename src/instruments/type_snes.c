/* `snes`: a voice of the Super Nintendo's S-DSP: a small recording, kept in blocks of 16 samples of
 * 4 bits each, and read between its samples by a soft curve that dulls it.
 *
 * Samples are in a preset as they were recorded. A voice puts each block through what the machine's
 * format would have made of it as it comes to it: the best of 12 scales and 4 predictions from the
 * two samples before.
 *
 * Unlike the machine: voices are not written at its 32,000 frames a second but at the instrument's,
 * the curve is the cubic B-spline, which its table of 512 weights is within a thirtieth of, and its
 * echo is the `delay` effect. */
#include "chip.h"

#include <math.h>
#include <string.h>

typedef enum snes_parameter
{
    COMPRESSED,
    SOFT,
    PLAYER,
    PARAMETER_COUNT = PLAYER + TB_CHIP_PLAYER_COUNT
} snes_parameter;

#define BLOCK 16
/* Of 15 bits, where the machine has 13 of which two are the same. */
#define SCALES 12
#define FULL 16383.0

static const tb_sound_parameter parameters[PARAMETER_COUNT] = {
    TB_CHIP_SWITCH("compressed", 1.0f, "The sample is as the machine's format keeps it."),
    TB_CHIP_SWITCH("soft", 1.0f, "It is read by the machine's soft curve, and not by a sharp one."),
    TB_CHIP_PLAYER_ROWS(0.002f, 0.3f, 0.8f, 0.12f),
};

typedef struct snes_voice
{
    tb_chip_player player;
    size_t at;     /* The sample's next. */
    size_t loaded; /* Blocks. */
    size_t used;   /* Of the block. */
    int32_t block[BLOCK];
    int32_t before[2]; /* The last two decoded, the last first. */
    float four[4];     /* Around the place that is read. */
    double place;      /* Between the second and the third. */
    bool begun;
    size_t over; /* Samples since the last. */
} snes_voice;

static void start(const tb_voice *voice)
{
    snes_voice *const state = (snes_voice *)voice->state;
    state->used = BLOCK;
    tb_chip_player_start(&state->player, voice, voice->parameters + PLAYER);
}

static void release(const tb_voice *voice)
{
    snes_voice *const state = (snes_voice *)voice->state;
    tb_chip_player_release(&state->player, voice, voice->parameters + PLAYER);
}

static int32_t within(int32_t value, int32_t least, int32_t most)
{
    return value < least ? least : (value > most ? most : value);
}

/* What the format foretells of a sample from the two before. */
static int32_t predicted(size_t filter, int32_t last, int32_t older)
{
    switch (filter)
    {
    case 1:
        return last * 15 / 16;
    case 2:
        return last * 61 / 32 - older * 15 / 16;
    case 3:
        return last * 115 / 64 - older * 13 / 16;
    default:
        return 0;
    }
}

/* Put 16 samples through one scale and one prediction. Returns how far off they are, or `most` once
 * it is that much. */
static int64_t try_block(const int32_t *wanted, const int32_t *before, size_t filter, int32_t scale,
                         int64_t most, int32_t *decoded)
{
    int32_t last = before[0];
    int32_t older = before[1];
    int64_t off = 0;
    for (size_t index = 0; index < BLOCK && off < most; index++)
    {
        const int32_t guess = predicted(filter, last, older);
        const int32_t rest = wanted[index] - guess;
        const int32_t rounded = (rest + (rest < 0 ? -scale / 2 : scale / 2)) / scale;
        const int32_t value =
            within(guess + within(rounded, -8, 7) * scale, -(int32_t)FULL - 1, (int32_t)FULL);
        const int64_t miss = (int64_t)wanted[index] - (int64_t)value;
        off += miss * miss;
        older = last;
        last = value;
        decoded[index] = value;
    }
    return off;
}

static void load_block(const tb_voice *voice, snes_voice *state, const tb_instrument_sample *sample)
{
    int32_t wanted[BLOCK] = {0};
    int64_t best = INT64_MAX;
    for (size_t index = 0; index < BLOCK; index++)
    {
        state->over += state->at >= sample->count && sample->loop_end == 0 ? 1u : 0u;
        const double value = (double)tb_chip_sample_next(sample, &state->at);
        wanted[index] = within((int32_t)(value * FULL), -(int32_t)FULL, (int32_t)FULL);
    }
    if (voice->parameters[COMPRESSED] < 0.5f)
    {
        memcpy(state->block, wanted, sizeof(wanted));
        best = 0;
    }
    /* The first block foretells nothing, as the format has it. */
    for (size_t filter = 0; filter < (state->loaded == 0 ? 1u : 4u) && best > 0; filter++)
    {
        for (size_t scale = 0; scale < SCALES && best > 0; scale++)
        {
            int32_t decoded[BLOCK] = {0};
            const int64_t off =
                try_block(wanted, state->before, filter, (int32_t)1 << scale, best, decoded);
            if (off < best)
            {
                best = off;
                memcpy(state->block, decoded, sizeof(decoded));
            }
        }
    }
    state->before[0] = state->block[BLOCK - 1];
    state->before[1] = state->block[BLOCK - 2];
    state->loaded++;
}

static void read_on(const tb_voice *voice, snes_voice *state, const tb_instrument_sample *sample)
{
    if (state->used >= BLOCK)
    {
        load_block(voice, state, sample);
        state->used = 0;
    }
    state->four[0] = state->four[1];
    state->four[1] = state->four[2];
    state->four[2] = state->four[3];
    state->four[3] = (float)((double)state->block[state->used] / FULL);
    state->used++;
}

/* Between the second and the third of four samples. */
static float between(const float *four, float t, bool soft)
{
    if (soft)
    {
        const float back = 1.0f - t;
        return (back * back * back * four[0] + (4.0f - 6.0f * t * t + 3.0f * t * t * t) * four[1] +
                (4.0f - 6.0f * back * back + 3.0f * back * back * back) * four[2] +
                t * t * t * four[3]) /
               6.0f;
    }
    const float slope = 0.5f * (four[2] - four[0]);
    const float rise = four[2] - four[1];
    const float end = 0.5f * (four[3] - four[1]);
    return four[1] +
           t * (slope + t * (3.0f * rise - 2.0f * slope - end + t * (slope + end - 2.0f * rise)));
}

static bool render(const tb_voice *voice)
{
    snes_voice *const state = (snes_voice *)voice->state;
    const tb_instrument_sample *const sample = tb_chip_sample_of(voice);
    const double root = (double)tb_dsp_note_frequency(sample->root);
    const bool soft = voice->parameters[SOFT] > 0.5f;
    float levels[TB_VOICE_MOST_FRAMES] = {0};
    const bool sounds =
        tb_chip_player_move(&state->player, voice, voice->parameters + PLAYER, NULL, levels);
    if (!state->begun)
    {
        state->begun = true;
        read_on(voice, state, sample);
        read_on(voice, state, sample);
    }
    for (size_t frame = 0; frame < voice->frames; frame++)
    {
        voice->samples_out[frame] = between(state->four, (float)state->place, soft);
        const double speed = (double)voice->pitch[frame] * state->player.interval / root *
                             (double)sample->rate / (double)voice->rate;
        state->place += speed < (double)BLOCK ? speed : (double)BLOCK;
        while (state->place >= 1.0)
        {
            state->place -= 1.0;
            read_on(voice, state, sample);
        }
    }
    tb_dsp_multiply(voice->samples_out, levels, voice->frames);
    return sounds && state->over < 2 * BLOCK;
}

const tb_instrument_type *tb_instrument_type_snes(void)
{
    static const tb_instrument_type type = {
        .name = "snes",
        .label = "Super Nintendo",
        .doc = "A small recording, as the machine kept it and read it.",
        .version = 1,
        .parameters = parameters,
        .parameter_count = PARAMETER_COUNT,
        .voice_size = sizeof(snes_voice),
        .start = start,
        .release = release,
        .render = render,
    };
    return &type;
}
