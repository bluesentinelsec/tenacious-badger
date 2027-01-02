/* `plucked`: a string, as the wave that runs to its ends and back.
 *
 * A turn of the string is a ring of samples that is read a period later, loses what the string
 * loses, and is written again. A finger or a pick puts a short pulse in. Where it was plucked and
 * where a pickup hears it each take away the tones that have a node there, which is a difference of
 * two places in the ring. */
#include "badger/dsp.h"
#include "badger/instrument.h"

#include "../audio/dsp/dsp_internal.h"

typedef enum plucked_parameter
{
    PICK_POSITION,
    HARDNESS,
    HARDNESS_VELOCITY,
    PICK_NOISE,
    DECAY,
    BRIGHTNESS,
    TRACKING,
    STIFFNESS,
    PICKUP,
    PICKUP_POSITION,
    TONE,
    TONE_RESONANCE,
    BODY,
    BODY_SIZE,
    MUTE,
    FEEDBACK,
    RELEASE,
    PARAMETER_COUNT
} plucked_parameter;

#define SHARE(name_, normal_, doc_)                                                                \
    {.name = (name_), .maximum = 1.0f, .normal = (normal_), .doc = (doc_)}
#define PLACE(name_, normal_, doc_)                                                                \
    {.name = (name_), .minimum = 0.02f, .maximum = 0.5f, .normal = (normal_), .doc = (doc_)}

static const tb_sound_parameter parameters[PARAMETER_COUNT] = {
    PLACE("pick_position", 0.14f, "Where it is plucked: 0.02 is at the bridge, 0.5 in the middle."),
    SHARE("hardness", 0.5f, "What plucks it: 0 is a soft finger, and 1 a hard pick."),
    SHARE("hardness_velocity", 0.5f, "How much harder a hard note is plucked."),
    SHARE("pick_noise", 0.15f, "How much is heard of the pick itself."),
    {.name = "decay",
     .unit = TB_SOUND_UNIT_SECONDS,
     .minimum = 0.05f,
     .maximum = 60.0f,
     .normal = 9.0f,
     .doc = "How long a note of the lowest strings lasts."},
    SHARE("brightness", 0.5f, "How long its high tones last beside its low ones."),
    SHARE("tracking", 0.4f, "How much shorter high notes are."),
    SHARE("stiffness", 0.15f, "How far a thick string's high tones are above where they belong."),
    SHARE("pickup", 1.0f, "How much of it is heard by a pickup, and not through the air."),
    PLACE("pickup_position", 0.22f, "Where the pickup is, from the bridge."),
    {.name = "tone",
     .unit = TB_SOUND_UNIT_HERTZ,
     .minimum = 100.0f,
     .maximum = 16000.0f,
     .normal = 4200.0f,
     .doc = "Where the pickup and the tone control begin to take highs away."},
    {.name = "tone_resonance",
     .minimum = 0.5f,
     .maximum = 5.0f,
     .normal = 1.3f,
     .doc = "How much louder a pickup is there."},
    SHARE("body", 0.0f, "How much a hollow body sounds with it."),
    {.name = "body_size",
     .minimum = 0.25f,
     .maximum = 4.0f,
     .normal = 1.0f,
     .doc = "How large the body is; 1 is a jazz guitar's, and 2 a bass's."},
    SHARE("mute", 0.0f, "How much a palm lies on it."),
    SHARE("feedback", 0.0f, "How much a loud amplifier keeps it sounding."),
    {.name = "release",
     .unit = TB_SOUND_UNIT_SECONDS,
     .minimum = 0.01f,
     .maximum = 20.0f,
     .normal = 0.12f,
     .doc = "How long it takes to fall silent once it is let go."},
};

/* The lowest note, in hertz, that there is room for. */
#define LOWEST 16.0
/* The most turns back that a pluck, a pickup and a harmonic look. */
#define MOST_TURNS 1.55
#define POINTS 6
#define BENDS 2
#define HIGH_TONE 4000.0
#define FEEDBACK_LEVEL 0.25
#define SILENCE 1e-5f
/* In hertz, below which a string is held to its rest. So low that the lowest note loses nothing. */
#define REST 1.0
#define BODY_MODES 3

typedef struct plucked_voice
{
    size_t at;     /* Where the ring is written next. */
    double behind; /* Frames that the parts of a turn other than the ring take. */
    double period;
    double weights[POINTS];
    double weighed; /* The place between samples that the weights are for. */
    /* What a turn goes through. */
    double gain;
    double soft;
    double soft_state;
    double bend;
    double bend_state[BENDS];
    double rest;
    double growth;
    /* The pluck. */
    size_t age;
    double pulse_frames;
    double pulse_height;
    double noise_share;
    tb_noise noise;
    /* What it is heard through. */
    tb_filter tone;
    tb_filter body[BODY_MODES];
    size_t quiet; /* Frames since it was last heard. */
    bool let_go;
    bool over;
} plucked_voice;

static size_t ring_size(float rate)
{
    size_t size = 64;
    while ((double)size < (double)rate / LOWEST * MOST_TURNS + 16.0)
    {
        size *= 2;
    }
    return size;
}

static size_t extra_size(float rate)
{
    return ring_size(rate) * sizeof(float);
}

static float *ring_of(const tb_voice *voice)
{
    return (float *)(void *)((unsigned char *)voice->state +
                             (sizeof(plucked_voice) + 15) / 16 * 16);
}

static void start(const tb_voice *voice)
{
    plucked_voice *const state = (plucked_voice *)voice->state;
    const float *const values = voice->parameters;
    const double hardness = tb_dsp_within(
        (double)(values[HARDNESS] + values[HARDNESS_VELOCITY] * (voice->velocity - 0.5f)), 0.0,
        1.0);
    const double pitch = fmax((double)voice->pitch[0], LOWEST);
    const double period = (double)voice->rate / pitch;
    /* On a middle string, from 3 ms under a fingertip to an eighth of one at a pick's edge. A thick
     * string, which is a low one, takes longer to get away. */
    const double seconds = 0.003 * exp2(-4.6 * hardness) * sqrt(196.0 / pitch);
    state->pulse_frames = fmax(seconds * (double)voice->rate, 2.0);
    state->pulse_height = 0.5 * pow(period / state->pulse_frames, 0.35);
    state->noise_share = (double)values[PICK_NOISE] * (0.3 + 0.7 * hardness);
    state->weighed = -1.0;
    tb_noise_start(&state->noise, voice->seed);
}

static void release(const tb_voice *voice)
{
    ((plucked_voice *)voice->state)->let_go = true;
}

/* The share that is left after a turn of what falls by 60 dB in some seconds. */
static double left_after(double turn_seconds, double seconds)
{
    return exp(-6.907755 * turn_seconds / seconds);
}

/* Work out what a turn loses, and how late each of its parts is for the note's own tone, so that
 * the ring can be that much shorter and the note in tune. */
static void plan_turn(const tb_voice *voice, plucked_voice *state)
{
    const float *const values = voice->parameters;
    const double rate = (double)voice->rate;
    const double pitch = tb_dsp_within((double)voice->pitch[0], LOWEST, rate * 0.25);
    const bool muted = voice->articulation == TB_ARTICULATION_MUTE;
    const bool ghost = voice->articulation == TB_ARTICULATION_GHOST;
    const double mute = fmax((double)values[MUTE], ghost ? 0.95 : (muted ? 0.75 : 0.0));
    const double higher = fmax(log2(pitch / 82.4), 0.0);
    double low = (double)values[DECAY] * exp2(-higher * (double)values[TRACKING]);
    double high = low * 0.35 * (double)(values[BRIGHTNESS] * values[BRIGHTNESS]) + 0.02;
    low *= exp2(-7.0 * mute);
    high *= exp2(-5.0 * mute);
    if (state->let_go)
    {
        low = fmin(low, (double)values[RELEASE]);
        high = fmin(high, (double)values[RELEASE] * 0.5);
    }
    const double loud = left_after(1.0 / pitch, low);
    const double ratio = pow(left_after(1.0 / pitch, fmin(high, low)) / loud, 2.0);
    const double turn = 2.0 * 3.14159265358979323846;
    const double edge = cos(turn * fmin(HIGH_TONE, rate * 0.4) / rate);
    const double side = 1.0 - ratio * edge;
    state->soft =
        ratio > 0.999999
            ? 0.0
            : (side - sqrt(fmax(side * side - (1.0 - ratio) * (1.0 - ratio), 0.0))) / (1.0 - ratio);
    state->gain = loud;
    state->growth = 0.0;
    if (values[FEEDBACK] > 0.0f && !state->let_go)
    {
        const double share = (double)values[FEEDBACK];
        state->growth = share * 1.4 / pitch;
        state->gain = pow(loud, 1.0 - share) * (1.0 + state->growth);
    }
    state->bend = -0.75 * (double)values[STIFFNESS];
    const double angle = turn * pitch / rate;
    const double soft_late =
        atan2(state->soft * sin(angle), 1.0 - state->soft * cos(angle)) / angle;
    const double bend_late =
        1.0 - 2.0 * atan2(state->bend * sin(angle), 1.0 + state->bend * cos(angle)) / angle;
    /* What keeps the string around its rest is early, not late. */
    const double rest_early = atan2(REST / pitch, 1.0) / angle;
    state->behind = soft_late + (double)BENDS * bend_late - rest_early;
}

/* The weights of six samples for a place between the third and the fourth, by Lagrange. */
static void weigh(plucked_voice *state, double between)
{
    const double place = between + 2.0;
    for (size_t point = 0; point < POINTS; point++)
    {
        double weight = 1.0;
        for (size_t other = 0; other < POINTS; other++)
        {
            if (other != point)
            {
                weight *= (place - (double)other) / ((double)point - (double)other);
            }
        }
        state->weights[point] = weight;
    }
    state->weighed = between;
}

/* What was written some frames ago, between samples by a line. */
static float heard_at(const float *ring, size_t mask, size_t at, double ago)
{
    const size_t whole = (size_t)ago;
    const float share = (float)(ago - (double)whole);
    const float near = ring[(at - whole) & mask];
    const float far = ring[(at - whole - 1) & mask];
    return near + (far - near) * share;
}

/* One frame of the string. Returns what was written in its ring. */
static float turn_string(plucked_voice *state, float *ring, size_t mask, double rest_rate,
                         double noise)
{
    const double delay = fmax(state->period - state->behind, 3.0);
    const size_t whole = (size_t)delay;
    const double between = delay - (double)whole;
    double value = 0.0;
    if (between != state->weighed)
    {
        weigh(state, between);
    }
    for (size_t point = 0; point < POINTS; point++)
    {
        value += state->weights[point] * (double)ring[(state->at - whole + 2 - point) & mask];
    }
    state->soft_state =
        tb_dsp_keep(value * state->gain + state->soft * (state->soft_state - value * state->gain));
    value = state->soft_state;
    for (size_t index = 0; index < BENDS; index++)
    {
        /* Two products and one number kept: the transposed form. */
        const double bent = state->bend * value + state->bend_state[index];
        state->bend_state[index] = tb_dsp_keep(value - state->bend * bent);
        value = bent;
    }
    state->rest = tb_dsp_keep(state->rest + (value - state->rest) * rest_rate);
    value -= state->rest;
    if (state->growth > 0.0)
    {
        const double over = tb_dsp_within(value / FEEDBACK_LEVEL, -4.0, 4.0);
        value *= 1.0 - state->growth * over * over / (1.0 + state->growth * over * over);
    }
    if ((double)state->age < state->pulse_frames)
    {
        const double place = ((double)state->age + 0.5) / state->pulse_frames;
        const double pulse = 0.5 - 0.5 * tb_dsp_sine_at(place + 0.25);
        value += state->pulse_height * pulse * (1.0 + noise * state->noise_share);
    }
    const float written = (float)value;
    ring[state->at & mask] = written;
    return written;
}

static void add_body(const tb_voice *voice, plucked_voice *state)
{
    /* The air in it, its top, and both against each other. */
    static const float frequencies[BODY_MODES] = {98.0f, 205.0f, 410.0f};
    static const float gains[BODY_MODES] = {8.0f, 7.0f, 4.0f};
    for (size_t mode = 0; mode < BODY_MODES; mode++)
    {
        const tb_filter_desc desc = {.kind = TB_FILTER_PEAK,
                                     .frequency = frequencies[mode] / voice->parameters[BODY_SIZE],
                                     .resonance = 2.2f,
                                     .gain = gains[mode] * voice->parameters[BODY]};
        tb_filter_render(&state->body[mode], &desc, voice->rate, NULL, voice->samples_out,
                         voice->samples_out, voice->frames);
    }
}

static bool render(const tb_voice *voice)
{
    plucked_voice *const state = (plucked_voice *)voice->state;
    const float *const values = voice->parameters;
    float *const ring = ring_of(voice);
    const size_t mask = ring_size(voice->rate) - 1;
    const double rate = (double)voice->rate;
    const double rest_rate = 2.0 * 3.14159265358979323846 * REST / rate;
    const float pickup = values[PICKUP];
    const bool is_harmonic = voice->articulation == TB_ARTICULATION_HARMONIC;
    float noise[TB_VOICE_MOST_FRAMES] = {0};
    if (voice->since_tick == 0)
    {
        plan_turn(voice, state);
    }
    tb_noise_render(&state->noise, TB_NOISE_WHITE, noise, voice->frames);
    for (size_t frame = 0; frame < voice->frames; frame++)
    {
        state->period = rate / tb_dsp_within((double)voice->pitch[frame], LOWEST, rate * 0.25);
        (void)turn_string(state, ring, mask, rest_rate, (double)noise[frame]);
        const double pick = state->period * (double)values[PICK_POSITION];
        const double place = state->period * (double)values[PICKUP_POSITION];
        float sample = heard_at(ring, mask, state->at, 0.0) - heard_at(ring, mask, state->at, pick);
        sample -= pickup * (heard_at(ring, mask, state->at, place) -
                            heard_at(ring, mask, state->at, place + pick));
        if (is_harmonic)
        {
            /* A finger on the middle leaves the tones that are still there. */
            const double half = 0.5 * state->period;
            sample += heard_at(ring, mask, state->at, half) -
                      heard_at(ring, mask, state->at, half + pick);
            sample -= pickup * (heard_at(ring, mask, state->at, half + place) -
                                heard_at(ring, mask, state->at, half + place + pick));
            sample *= 0.6f;
        }
        state->at++;
        state->age++;
        state->quiet = fabsf(sample) > SILENCE ? 0 : state->quiet + 1;
        state->over = state->over || (double)state->quiet > 2.5 * state->period;
        voice->samples_out[frame] = state->over ? 0.0f : sample;
    }
    const tb_filter_desc tone = {
        .kind = TB_FILTER_LOW_PASS, .frequency = values[TONE], .resonance = values[TONE_RESONANCE]};
    tb_filter_render(&state->tone, &tone, voice->rate, NULL, voice->samples_out, voice->samples_out,
                     voice->frames);
    if (values[BODY] > 0.0f)
    {
        add_body(voice, state);
    }
    return !state->over;
}

const tb_instrument_type *tb_instrument_type_plucked(void)
{
    static const tb_instrument_type type = {
        .name = "plucked",
        .label = "Plucked string",
        .doc = "A string, what plucks it, and what hears it: guitars and basses.",
        .version = 1,
        .parameters = parameters,
        .parameter_count = PARAMETER_COUNT,
        .voice_size = sizeof(plucked_voice),
        .extra_size = extra_size,
        .start = start,
        .release = release,
        .render = render,
    };
    return &type;
}
