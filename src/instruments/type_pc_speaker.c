/* `pc_speaker`: the beeper of early PCs, which a timer turns on and off.
 *
 * Unlike the machine: it has a loudness, and a note's pitch is exact unless `authentic_pitch` says
 * otherwise. Chords are made as its programs made them, with an arpeggio. */
#include "chip.h"

typedef enum speaker_parameter
{
    BOX,
    AUTHENTIC_PITCH,
    PLAYER,
    PARAMETER_COUNT = PLAYER + TB_CHIP_PLAYER_COUNT
} speaker_parameter;

#define TIMER_CLOCK 1193181.7

static const tb_sound_parameter parameters[PARAMETER_COUNT] = {
    TB_CHIP_SHARE("box", 0.7f, "How much is heard of the small speaker and the case it is in."),
    TB_CHIP_SWITCH("authentic_pitch", 0.0f, "Pitches are as near as the timer came to them."),
    TB_CHIP_PLAYER_ROWS(0.0f, 0.0f, 1.0f, 0.0f),
};

typedef struct speaker_voice
{
    tb_chip_output output;
    tb_chip_player player;
    tb_filter cone;
    tb_filter box;
    double clock;
    bool high;
} speaker_voice;

static void start(const tb_voice *voice)
{
    speaker_voice *const state = (speaker_voice *)voice->state;
    tb_chip_player_start(&state->player, voice, voice->parameters + PLAYER);
}

static void release(const tb_voice *voice)
{
    speaker_voice *const state = (speaker_voice *)voice->state;
    tb_chip_player_release(&state->player, voice, voice->parameters + PLAYER);
}

/* A paper cone of a few centimeters: nothing low, and a peak where it rings. */
static void add_speaker(const tb_voice *voice, speaker_voice *state)
{
    static const tb_filter_desc cone = {
        .kind = TB_FILTER_HIGH_PASS, .frequency = 420.0f, .resonance = 0.9f};
    static const tb_filter_desc box = {
        .kind = TB_FILTER_PEAK, .frequency = 2300.0f, .resonance = 1.8f, .gain = 9.0f};
    const float share = voice->parameters[BOX];
    float heard[TB_VOICE_MOST_FRAMES] = {0};
    tb_filter_render(&state->cone, &cone, voice->rate, NULL, voice->samples_out, heard,
                     voice->frames);
    tb_filter_render(&state->box, &box, voice->rate, NULL, heard, heard, voice->frames);
    tb_dsp_scale(voice->samples_out, 1.0f - share, voice->frames);
    tb_dsp_mix(voice->samples_out, heard, share, voice->frames);
}

static bool render(const tb_voice *voice)
{
    speaker_voice *const state = (speaker_voice *)voice->state;
    const bool authentic = voice->parameters[AUTHENTIC_PITCH] > 0.5f;
    const bool sounds = tb_chip_player_move(&state->player, voice, voice->parameters + PLAYER,
                                            tb_chip_loudness_even, NULL);
    const double loudness = (double)state->player.loudness;
    for (size_t frame = 0; frame < voice->frames; frame++)
    {
        const double pitch = (double)voice->pitch[frame] * state->player.interval;
        const double speed = (authentic ? tb_chip_divided(pitch, TIMER_CLOCK, 65536.0) : pitch) *
                             2.0 / (double)voice->rate;
        if (frame == 0 && voice->since_tick == 0)
        {
            tb_chip_level(&state->output, state->high ? loudness : -loudness, 0.0);
        }
        state->clock += speed;
        while (state->clock >= 1.0)
        {
            state->clock -= 1.0;
            state->high = !state->high;
            tb_chip_level(&state->output, state->high ? loudness : -loudness, state->clock / speed);
        }
        voice->samples_out[frame] = tb_chip_next(&state->output, state->output.held);
    }
    add_speaker(voice, state);
    return sounds;
}

const tb_instrument_type *tb_instrument_type_pc_speaker(void)
{
    static const tb_instrument_type type = {
        .name = "pc_speaker",
        .label = "PC speaker",
        .doc = "A square from a timer, through a small speaker.",
        .version = 1,
        .parameters = parameters,
        .parameter_count = PARAMETER_COUNT,
        .voice_size = sizeof(speaker_voice),
        .start = start,
        .release = release,
        .render = render,
    };
    return &type;
}
