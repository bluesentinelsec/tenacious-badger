#include "sounds.h"

#include "badger/band.h"
#include "badger/dsp.h"
#include "badger/fmt.h"
#include "badger/memory.h"
#include "badger/sequence.h"
#include "badger/str.h"
#include "badger/wav.h"

#define RATE 32000
#define RATE_F 32000.0f
#define BLOCK 256
#define BEATS_IN_A_BAR 4
#define BARS 4
/* What rings on after a tune's last beat, and is put under its first. */
#define RING_FRAMES ((size_t)RATE * 2)

static const char *const paths[SOUND_COUNT] = {
    "ambience/fire.wav",   "ambience/brook.wav", "ambience/cart.wav",
    "ambience/drip.wav",   "effects/spark.wav",  "voices/horn.wav",
    "interface/click.wav", "music/calm.wav",     "music/tense.wav"};

const char *sounds_path(sound_name name)
{
    return paths[name];
}

/* Keep samples as a WAV file in memory. */
static bool keep(sounds *made, sound_name name, const float *samples, size_t count)
{
    const tb_sound_spec spec = {.format = TB_SOUND_FORMAT_S16, .sample_rate = RATE, .channels = 1};
    tb_wav_writer *writer = NULL;
    tb_wav_error error = {0};
    bool kept = false;

    tb_stream_open_buffer(NULL, &made->files[name]);
    if (tb_wav_writer_open(&made->files[name], &spec, NULL, &writer, &error) == TB_WAV_OK)
    {
        kept = tb_wav_writer_write_floats(writer, samples, count, &error) == TB_WAV_OK &&
               tb_wav_writer_finish(writer, &error) == TB_WAV_OK;
        tb_wav_writer_close(writer);
    }
    if (!kept)
    {
        (void)tb_fmt_print_error("game_sound: %s: %s\n", paths[name], error.message);
    }
    return kept;
}

/* Lay what follows the first frames over their beginning, which is then as
 * smooth to repeat as anywhere else in it. */
static void fold(float *samples, size_t frames, size_t ring)
{
    for (size_t frame = 0; frame < ring; frame++)
    {
        samples[frame] += samples[frames + frame];
    }
}

/* ---------------------------------------------------------------------------
 * Things that sound, from noise and waves.
 * ------------------------------------------------------------------------- */

/* Noise through a filter, that comes up at its beginning as it goes at its
 * end, so that it repeats without a seam. */
static void make_noise(float *samples, size_t frames, size_t ring, const tb_filter_desc *filter,
                       uint32_t seed, float gain)
{
    tb_noise noise = {0};
    tb_filter state = {0};
    tb_ramp rise = {0};
    tb_ramp fall = {0};

    tb_noise_start(&noise, seed);
    tb_noise_render(&noise, TB_NOISE_PINK, samples, frames + ring);
    tb_filter_render(&state, filter, RATE_F, NULL, samples, samples, frames + ring);
    tb_dsp_scale(samples, gain, frames + ring);
    tb_ramp_set(&rise, 0.0f);
    tb_ramp_to(&rise, 1.0f, ring);
    tb_ramp_apply(&rise, samples, ring);
    tb_ramp_set(&fall, 1.0f);
    tb_ramp_to(&fall, 0.0f, ring);
    tb_ramp_apply(&fall, samples + frames, ring);
    fold(samples, frames, ring);
}

/* A short burst of filtered noise, added to what is there. */
static void add_burst(float *samples, size_t frames, uint32_t seed, float frequency, float seconds,
                      float gain)
{
    const tb_envelope_desc shape = {.attack = 0.001f, .decay = seconds, .curve = 5.0f};
    const tb_filter_desc filter = {
        .kind = TB_FILTER_BAND_PASS, .frequency = frequency, .resonance = 2.0f};
    tb_noise noise = {0};
    tb_filter state = {0};
    tb_envelope envelope = {0};

    tb_noise_start(&noise, seed);
    tb_envelope_start(&envelope, &shape, RATE_F);
    for (size_t done = 0; done < frames; done += BLOCK)
    {
        const size_t count = frames - done < BLOCK ? frames - done : BLOCK;
        float burst[BLOCK] = {0};
        float level[BLOCK] = {0};
        tb_noise_render(&noise, TB_NOISE_WHITE, burst, count);
        tb_filter_render(&state, &filter, RATE_F, NULL, burst, burst, count);
        (void)tb_envelope_render(&envelope, &shape, RATE_F, level, count);
        tb_dsp_multiply(burst, level, count);
        tb_dsp_mix(samples + done, burst, gain, count);
    }
}

/* A tone that falls, or rises, from one pitch to another and dies away. */
static void add_tone(float *samples, size_t frames, tb_wave wave, float from, float to,
                     const tb_envelope_desc *shape, float gain)
{
    const tb_oscillator_desc tone = {.wave = wave, .frequency = from};
    tb_oscillator oscillator = {0};
    tb_envelope envelope = {0};
    tb_ramp slide = {0};

    tb_envelope_start(&envelope, shape, RATE_F);
    tb_ramp_set(&slide, 1.0f);
    tb_ramp_to(&slide, to / from, frames);
    for (size_t done = 0; done < frames; done += BLOCK)
    {
        const size_t count = frames - done < BLOCK ? frames - done : BLOCK;
        float sounded[BLOCK] = {0};
        float other[BLOCK] = {0};
        tb_ramp_render(&slide, other, count);
        tb_oscillator_render(&oscillator, &tone, RATE_F, other, NULL, sounded, count);
        (void)tb_envelope_render(&envelope, shape, RATE_F, other, count);
        tb_dsp_multiply(sounded, other, count);
        tb_dsp_mix(samples + done, sounded, gain, count);
    }
}

static bool make_effects(sounds *made, float *samples)
{
    const size_t ring = RATE / 4;
    const size_t loop = (size_t)RATE * 3;
    const tb_envelope_desc ping = {.attack = 0.002f, .decay = 0.25f, .curve = 5.0f};
    const tb_envelope_desc blown = {.attack = 0.05f, .hold = 0.5f, .decay = 0.4f, .curve = 3.0f};
    bool made_all = true;

    /* A fire: a low roar, and crackles at moments that only look random. */
    make_noise(samples, loop, ring,
               &(tb_filter_desc){.kind = TB_FILTER_LOW_PASS, .frequency = 500.0f}, 1, 0.5f);
    for (uint32_t crackle = 0; crackle < 40; crackle++)
    {
        const size_t at = (size_t)(crackle * 7919u) % (loop - ring);
        add_burst(samples + at, ring / 4, crackle, 1500.0f + 90.0f * (float)(crackle % 23), 0.015f,
                  0.25f + 0.02f * (float)(crackle % 11));
    }
    made_all = keep(made, SOUND_FIRE, samples, loop) && made_all;

    make_noise(
        samples, loop, ring,
        &(tb_filter_desc){.kind = TB_FILTER_BAND_PASS, .frequency = 1400.0f, .resonance = 0.7f}, 2,
        0.9f);
    made_all = keep(made, SOUND_BROOK, samples, loop) && made_all;

    /* A cart's engine: whole turns of two waves in a second, so that it
     * repeats as it is. */
    tb_dsp_clear(samples, RATE);
    const tb_envelope_desc steady = {.hold = 2.0f};
    add_tone(samples, RATE, TB_WAVE_SAWTOOTH, 110.0f, 110.0f, &steady, 0.2f);
    add_tone(samples, RATE, TB_WAVE_SQUARE, 165.0f, 165.0f, &steady, 0.1f);
    made_all = keep(made, SOUND_CART, samples, RATE) && made_all;

    tb_dsp_clear(samples, loop);
    add_tone(samples, ring, TB_WAVE_SINE, 900.0f, 1500.0f, &ping, 0.5f);
    add_tone(samples + RATE, ring, TB_WAVE_SINE, 700.0f, 1200.0f, &ping, 0.4f);
    add_tone(samples + RATE * 9 / 4, ring, TB_WAVE_SINE, 1000.0f, 1700.0f, &ping, 0.3f);
    made_all = keep(made, SOUND_DRIP, samples, loop) && made_all;

    tb_dsp_clear(samples, RATE);
    add_burst(samples, RATE, 3, 900.0f, 0.5f, 1.2f);
    add_tone(samples, RATE, TB_WAVE_SINE, 160.0f, 50.0f, &ping, 0.3f);
    made_all = keep(made, SOUND_SPARK, samples, RATE) && made_all;

    tb_dsp_clear(samples, RATE);
    add_tone(samples, RATE, TB_WAVE_SAWTOOTH, 220.0f, 220.0f, &blown, 0.2f);
    add_tone(samples, RATE, TB_WAVE_SAWTOOTH, 330.5f, 330.5f, &blown, 0.2f);
    made_all = keep(made, SOUND_HORN, samples, RATE) && made_all;

    tb_dsp_clear(samples, ring);
    add_burst(samples, ring, 4, 3000.0f, 0.03f, 0.8f);
    return keep(made, SOUND_CLICK, samples, ring) && made_all;
}

/* ---------------------------------------------------------------------------
 * Music, from the instruments of the catalog.
 * ------------------------------------------------------------------------- */

/* A tune of four bars: a chord to each, played one note after another over
 * its bass. */
typedef struct tune
{
    sound_name name;
    const char *melody;
    const char *bass;
    double tempo;
    int notes_in_a_beat;
    float chords[BARS][4]; /* The bass, and three notes above. */
} tune;

static const tune tunes[] = {{.name = SOUND_CALM,
                              .melody = "acoustic-guitar",
                              .bass = "warm-pad",
                              .tempo = 84.0,
                              .notes_in_a_beat = 2,
                              .chords = {{48.0f, 64.0f, 67.0f, 72.0f},
                                         {45.0f, 64.0f, 69.0f, 72.0f},
                                         {53.0f, 65.0f, 69.0f, 72.0f},
                                         {43.0f, 62.0f, 67.0f, 71.0f}}},
                             {.name = SOUND_TENSE,
                              .melody = "snes-strings",
                              .bass = "synth-bass",
                              .tempo = 138.0,
                              .notes_in_a_beat = 4,
                              .chords = {{38.0f, 62.0f, 65.0f, 69.0f},
                                         {38.0f, 62.0f, 65.0f, 70.0f},
                                         {34.0f, 62.0f, 65.0f, 70.0f},
                                         {33.0f, 61.0f, 64.0f, 69.0f}}}};

static tb_sequence *compose(const tune *from)
{
    static const int order[4] = {1, 2, 3, 2};
    tb_sequence *const piece = tb_sequence_create(NULL);
    const int notes = BEATS_IN_A_BAR * from->notes_in_a_beat;

    (void)tb_sequence_set_tempo(piece, tb_sequence_time(0, 1), from->tempo);
    (void)tb_sequence_add_track(piece, from->melody, NULL);
    (void)tb_sequence_add_track(piece, from->bass, NULL);
    for (int bar = 0; bar < BARS; bar++)
    {
        const tb_sequence_note bass = {.at = tb_sequence_time(bar * BEATS_IN_A_BAR, 1),
                                       .length = tb_sequence_time(BEATS_IN_A_BAR, 1),
                                       .note = from->chords[bar][0],
                                       .velocity = 0.6f};
        (void)tb_sequence_add_note(piece, 1, &bass);
        for (int note = 0; note < notes; note++)
        {
            const tb_sequence_note played = {
                .at = tb_sequence_time(bar * notes + note, from->notes_in_a_beat),
                .length = tb_sequence_time(1, from->notes_in_a_beat),
                .note = from->chords[bar][order[note % 4]],
                .velocity = note % from->notes_in_a_beat == 0 ? 0.7f : 0.5f};
            (void)tb_sequence_add_note(piece, 0, &played);
        }
    }
    return piece;
}

static bool make_tune(sounds *made, const tune *from)
{
    const size_t frames =
        (size_t)((double)(BARS * BEATS_IN_A_BAR) * 60.0 / from->tempo * (double)RATE);
    const tb_band_options options = {.rate = RATE_F};
    tb_sequence *const piece = compose(from);
    float *const samples = tb_calloc(frames + RING_FRAMES, sizeof(*samples));
    tb_band *band = NULL;
    bool done = false;

    if (tb_band_create(&options, &band) != TB_BAND_OK ||
        tb_band_add(band, "melody", from->melody, NULL) != TB_BAND_OK ||
        tb_band_add(band, "bass", from->bass, NULL) != TB_BAND_OK ||
        tb_band_play(band, piece) != TB_BAND_OK)
    {
        (void)tb_fmt_print_error("game_sound: %s: it cannot be played\n", paths[from->name]);
        goto cleanup;
    }
    for (size_t at = 0; at < frames + RING_FRAMES; at += BLOCK)
    {
        const size_t left = frames + RING_FRAMES - at;
        tb_band_render(band, samples + at, left < BLOCK ? left : BLOCK, 1);
    }
    fold(samples, frames, RING_FRAMES);
    done = keep(made, from->name, samples, frames);

cleanup:
    tb_band_destroy(band);
    tb_sequence_destroy(piece);
    tb_free(samples);
    return done;
}

bool sounds_make(sounds *made)
{
    float *const samples = tb_calloc((size_t)RATE * 4, sizeof(*samples));
    bool all = make_effects(made, samples);

    tb_free(samples);
    for (size_t index = 0; index < sizeof(tunes) / sizeof(tunes[0]); index++)
    {
        all = all && make_tune(made, &tunes[index]);
    }
    return all;
}

void sounds_free(sounds *made)
{
    for (size_t index = 0; index < SOUND_COUNT; index++)
    {
        (void)tb_stream_close(&made->files[index]);
    }
}

tb_audio_result sounds_open(void *context, const char *path, tb_stream *stream)
{
    const sounds *const made = context;

    for (size_t index = 0; index < SOUND_COUNT; index++)
    {
        if (tb_str_equal(path, paths[index]))
        {
            size_t length = 0;
            const unsigned char *const bytes = tb_stream_buffer_bytes(&made->files[index], &length);
            tb_stream_open_memory(bytes, length, NULL, stream);
            return TB_AUDIO_OK;
        }
    }
    return TB_AUDIO_NOT_FOUND;
}
