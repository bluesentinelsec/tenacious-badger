/* What mixing costs: as many voices as the sound engine's workloads name, each doing what a game
 * has it do. Operations are frames of a voice. */
#include "tb_bench.h"

#include "badger/audio.h"
#include "badger/mixer.h"
#include "badger/sound.h"

#include <math.h>

#define BLOCK ((size_t)256)

typedef struct mixer_bench_state
{
    tb_mixer *mixer;
    tb_mixer_clip *clip;
    tb_mixer_stream *streams[32];
    tb_mixer_voice voices[256];
    size_t voice_count;
    size_t blocks;
    bool feeds;
    bool moves;
    float turn;
    float output[BLOCK * 2];
    float fed[BLOCK * 2];
} mixer_bench_state;

static void run_blocks(void *context)
{
    mixer_bench_state *const state = (mixer_bench_state *)context;
    const tb_spatial_listener listener = TB_SPATIAL_LISTENER_INIT;
    for (size_t block = 0; block < state->blocks; block++)
    {
        for (size_t index = 0; index < state->voice_count && state->feeds; index++)
        {
            (void)tb_mixer_stream_write(state->streams[index], state->fed, BLOCK);
        }
        for (size_t index = 0; index < state->voice_count && state->moves; index++)
        {
            tb_spatial_source source = TB_SPATIAL_SOURCE_INIT;
            const float angle = state->turn + (float)index;
            source.position = TB_LITERAL(tb_vec3){10.0f * cosf(angle), 0.0f, 10.0f * sinf(angle)};
            source.velocity = TB_LITERAL(tb_vec3){5.0f, 0.0f, 0.0f};
            const tb_mixer_place place = tb_spatial_place(&listener, &source, 2);
            (void)tb_mixer_set_place(state->mixer, state->voices[index], &place);
        }
        state->turn += 0.01f;
        tb_mixer_render(state->mixer, state->output, BLOCK, 2);
        tb_bench_keep((uint64_t)(state->output[0] > 0.0f));
    }
}

static void begin(mixer_bench_state *state, size_t voices, float pitch)
{
    const tb_audio_format format = {.sample_rate = 48000, .channels = 2};
    const tb_sound_spec spec = {.format = TB_SOUND_FORMAT_F32, .sample_rate = 48000, .channels = 1};
    float samples[4800] = {0};
    tb_sound *sound = NULL;
    for (size_t index = 0; index < sizeof(samples) / sizeof(samples[0]); index++)
    {
        samples[index] = 0.01f * sinf((float)index * 0.0654498f);
    }
    state->mixer = tb_mixer_create(&format, voices, NULL);
    tb_mixer_set_smoothing(state->mixer, 240);
    (void)tb_sound_create_copy(&spec, samples, sizeof(samples), NULL, &sound);
    (void)tb_mixer_prepare_clip(state->mixer, sound, &state->clip);
    tb_sound_destroy(sound);
    state->voice_count = voices;
    for (size_t index = 0; index < voices; index++)
    {
        tb_mixer_play_desc desc = TB_MIXER_PLAY_INIT;
        desc.loop = true;
        desc.pitch = pitch;
        state->voices[index] = tb_mixer_play(state->mixer, state->clip, &desc);
    }
}

static void begin_streams(mixer_bench_state *state, size_t voices, uint32_t rate)
{
    const tb_audio_format format = {.sample_rate = 48000, .channels = 2};
    state->mixer = tb_mixer_create(&format, voices, NULL);
    state->voice_count = voices;
    state->feeds = true;
    for (size_t index = 0; index < voices; index++)
    {
        const tb_mixer_play_desc desc = TB_MIXER_PLAY_INIT;
        state->streams[index] = tb_mixer_stream_create(state->mixer, rate, 4096);
        for (size_t block = 0; block < 4; block++)
        {
            (void)tb_mixer_stream_write(state->streams[index], state->fed, BLOCK);
        }
        state->voices[index] = tb_mixer_play_stream(state->mixer, state->streams[index], &desc);
    }
}

static void finish(mixer_bench_state *state)
{
    tb_mixer_destroy(state->mixer);
    (void)tb_mixer_clip_destroy(state->clip);
    for (size_t index = 0; index < sizeof(state->streams) / sizeof(state->streams[0]); index++)
    {
        (void)tb_mixer_stream_destroy(state->streams[index]);
    }
}

static void measure(tb_bench *bench, mixer_bench_state *state, const char *name,
                    const char *variant)
{
    state->blocks = tb_bench_size(bench, 200);
    const tb_bench_case one = {.name = name,
                               .variant = variant,
                               .operations = (double)(state->blocks * BLOCK * state->voice_count),
                               .run = run_blocks,
                               .context = state};
    tb_bench_measure(bench, "mixer", &one, 1);
    finish(state);
}

void tb_bench_mixer(tb_bench *bench)
{
    if (!tb_bench_wants(bench, "mixer"))
    {
        return;
    }
    {
        mixer_bench_state state = {.mixer = NULL};
        begin(&state, 256, 1.0f);
        measure(bench, &state, "256 clips", "as recorded");
    }
    {
        mixer_bench_state state = {.mixer = NULL};
        begin(&state, 256, 1.3f);
        measure(bench, &state, "256 clips", "pitched");
    }
    {
        mixer_bench_state state = {.mixer = NULL, .moves = true};
        begin(&state, 128, 1.0f);
        measure(bench, &state, "128 placed sources", "all moving");
    }
    {
        mixer_bench_state state = {.mixer = NULL};
        begin_streams(&state, 32, 48000);
        measure(bench, &state, "32 streams", "at the mixer's rate");
    }
    {
        mixer_bench_state state = {.mixer = NULL};
        begin_streams(&state, 32, 44100);
        measure(bench, &state, "32 streams", "converted");
    }
}
