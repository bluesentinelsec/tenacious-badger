/* What sound chips have in common. */
#include "chip.h"

#include "../audio/dsp/dsp_internal.h"

#define MIDDLE (TB_CHIP_EDGE_FRAMES / 2)
/* A pulse an eighth long is far to one side of its middle. */
#define OUTPUT_LEVEL 0.6f

void tb_chip_edge(tb_chip_output *output, double height, double ago)
{
    const double place = tb_dsp_within(ago, 0.0, 1.0) * (double)TB_CHIP_EDGE_PHASES;
    const size_t row =
        place < (double)TB_CHIP_EDGE_PHASES ? (size_t)place : TB_CHIP_EDGE_PHASES - 1;
    const float share = (float)(place - (double)row);
    const float *const before = TB_CHIP_EDGES[row];
    const float *const after = TB_CHIP_EDGES[row + 1];
    for (size_t frame = 0; frame < TB_CHIP_EDGE_FRAMES; frame++)
    {
        output->waiting[(output->at + frame) % TB_CHIP_EDGE_FRAMES] +=
            (float)height * (before[frame] + (after[frame] - before[frame]) * share);
    }
}

void tb_chip_level(tb_chip_output *output, double level, double ago)
{
    if (level != output->held)
    {
        tb_chip_edge(output, level - output->held, ago);
        output->held = level;
    }
}

float tb_chip_next(tb_chip_output *output, double value)
{
    output->waiting[(output->at + MIDDLE) % TB_CHIP_EDGE_FRAMES] += (float)value;
    const float sample = output->waiting[output->at];
    output->waiting[output->at] = 0.0f;
    output->at = (output->at + 1) % TB_CHIP_EDGE_FRAMES;
    return sample * OUTPUT_LEVEL;
}

static tb_envelope_desc envelope_of(const float *values)
{
    return TB_LITERAL(tb_envelope_desc){.attack = values[TB_CHIP_ATTACK],
                                        .decay = values[TB_CHIP_DECAY],
                                        .sustain = values[TB_CHIP_SUSTAIN],
                                        .release = values[TB_CHIP_RELEASE]};
}

void tb_chip_player_start(tb_chip_player *player, const tb_voice *voice, const float *values)
{
    const tb_envelope_desc desc = envelope_of(values);
    tb_envelope_start(&player->envelope, &desc, voice->rate);
}

void tb_chip_player_release(tb_chip_player *player, const tb_voice *voice, const float *values)
{
    const tb_envelope_desc desc = envelope_of(values);
    tb_envelope_release(&player->envelope, &desc, voice->rate);
}

/* How far from its note a voice is, in semitones. */
static float interval_of(const tb_chip_player *player, const tb_voice *voice, const float *values)
{
    const float seconds = (float)player->age / voice->rate;
    const float slide_time = values[TB_CHIP_SLIDE_TIME];
    float interval =
        seconds < slide_time ? values[TB_CHIP_SLIDE] * (1.0f - seconds / slide_time) : 0.0f;
    if (values[TB_CHIP_ARPEGGIO_1] != 0.0f || values[TB_CHIP_ARPEGGIO_2] != 0.0f)
    {
        /* A chord of two notes has two steps. */
        const size_t notes = values[TB_CHIP_ARPEGGIO_2] != 0.0f ? 3 : 2;
        const size_t step = (size_t)(seconds * values[TB_CHIP_ARPEGGIO_RATE]) % notes;
        interval += step == 0 ? 0.0f : values[TB_CHIP_ARPEGGIO_1 + step - 1];
    }
    return interval;
}

bool tb_chip_player_move(tb_chip_player *player, const tb_voice *voice, const float *values,
                         tb_chip_loudness *loudness, float *levels)
{
    const tb_envelope_desc desc = envelope_of(values);
    float own[TB_VOICE_MOST_FRAMES] = {0};
    float *const written = levels == NULL ? own : levels;
    (void)tb_envelope_render(&player->envelope, &desc, voice->rate, written, voice->frames);
    if (voice->since_tick == 0)
    {
        player->loudness = loudness == NULL ? 0.0f : loudness(written[0]);
        player->interval = exp2((double)interval_of(player, voice, values) / 12.0);
    }
    player->age += voice->frames;
    if (player->envelope.stage != TB_ENVELOPE_IDLE || player->loudness > 0.0f)
    {
        return true;
    }
    player->silent += voice->frames;
    return player->silent < 2 * (size_t)TB_CHIP_EDGE_FRAMES + TB_VOICE_MOST_FRAMES;
}

float tb_chip_loudness_even(float level)
{
    return floorf(level * 15.0f + 0.5f) / 15.0f;
}

double tb_chip_divided(double frequency, double clock, double most)
{
    const double divisor = floor(clock / (frequency > 1.0 ? frequency : 1.0) + 0.5);
    return clock / tb_dsp_within(divisor, 1.0, most);
}

/* ---------------------------------------------------------------------------
 * Recordings.
 * ------------------------------------------------------------------------- */

/* One turn of a wave with a soft corner, at middle C. */
static const float own_wave[32] = {0.0f,   0.35f, 0.62f,  0.8f,   0.91f,  0.97f,  1.0f,   0.98f,
                                   0.94f,  0.88f, 0.82f,  0.75f,  0.68f,  0.61f,  0.54f,  0.47f,
                                   0.4f,   0.33f, 0.26f,  0.19f,  0.11f,  0.03f,  -0.06f, -0.16f,
                                   -0.27f, -0.4f, -0.54f, -0.69f, -0.82f, -0.88f, -0.76f, -0.43f};

static const tb_instrument_sample own_sample = {.name = "",
                                                .samples = own_wave,
                                                .count = 32,
                                                .rate = 32.0f * 261.62557f,
                                                .root = 60.0f,
                                                .high_note = 127.0f,
                                                .loop_end = 32};

const tb_instrument_sample *tb_chip_sample_of(const tb_voice *voice)
{
    for (size_t index = 0; index < voice->sample_count; index++)
    {
        const tb_instrument_sample *const sample = &voice->samples[index];
        if (voice->note >= sample->low_note && voice->note <= sample->high_note)
        {
            return sample;
        }
    }
    return voice->sample_count > 0 ? &voice->samples[0] : &own_sample;
}

float tb_chip_sample_next(const tb_instrument_sample *sample, size_t *at)
{
    if (sample->loop_end > 0 && *at >= sample->loop_end)
    {
        *at = sample->loop_start;
    }
    if (*at >= sample->count)
    {
        return 0.0f;
    }
    const float value = sample->samples[*at];
    (*at)++;
    return value;
}
