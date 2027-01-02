/* The sound engine at the sizes its benchmarks name (docs/sound-benchmarks.md).
 *
 * What plays is rendered as a device asks for it, 256 stereo frames at a time
 * at 48 kHz, and every block is timed: a device waits for the slowest of them
 * and for no average. A block lasts 5.33 ms. A case's times are those of one
 * block; beneath them are the share of a processor that it took, its slowest
 * block beside what a block lasts, and how many blocks would have been late.
 *
 * Notes are struck together and let go together, which is as uneven as music
 * is: the blocks that begin them do more than those between.
 *
 * What does not play against a clock, a piece made ready, written to a file
 * or read from one, is timed whole. */
#include "tb_bench.h"

#include "badger/band.h"
#include "badger/band_export.h"
#include "badger/dsp.h"
#include "badger/fmt.h"
#include "badger/instrument_catalog.h"
#include "badger/memory.h"
#include "badger/mixer.h"
#include "badger/platform.h"
#include "badger/sound.h"
#include "badger/spatial_audio.h"
#include "badger/stream.h"

#include <math.h>

#define MODULE "scale_sound"
#define RATE 48000
#define BLOCK ((size_t)256)
#define BLOCK_NANOSECONDS (1e9 * (double)BLOCK / (double)RATE)
/* Twenty seconds of them. */
#define BLOCKS ((size_t)3750)
#define SOURCES ((size_t)128)
#define STREAMS ((size_t)32)
#define CHANNELS ((size_t)64)

#define COUNT_OF(array) (sizeof(array) / sizeof((array)[0]))

typedef void render_function(void *state, float *output);

/* Time each block of what renders, and say how near the slowest came to being late. */
static void measure_blocks(tb_bench *bench, const char *name, const char *variant,
                           render_function *render, void *state)
{
    const size_t blocks = tb_bench_size(bench, BLOCKS);
    uint64_t *const times = TB_NEW_ARRAY(uint64_t, blocks);
    float output[2 * BLOCK] = {0};
    double total = 0.0;
    double worst = 0.0;
    size_t late = 0;
    const uint64_t allocations = tb_memory_allocations_made();
    for (size_t block = 0; block < blocks; block++)
    {
        const uint64_t began = tb_platform_clock_nanoseconds();
        render(state, output);
        times[block] = tb_platform_clock_nanoseconds() - began;
        const double took = (double)times[block];
        total += took;
        worst = took > worst ? took : worst;
        late += took > BLOCK_NANOSECONDS ? 1u : 0u;
        tb_bench_keep((uint64_t)(output[0] > 0.0f));
    }
    const uint64_t made = tb_memory_allocations_made() - allocations;
    tb_bench_report(bench, MODULE, name, variant, times, blocks, made);
    if (!tb_bench_prints_json(bench))
    {
        (void)tb_fmt_print("    %.1f%% of a core; slowest block %.2f ms of %.2f, %.0f%%; "
                           "%zu of %zu late\n",
                           100.0 * total / ((double)blocks * BLOCK_NANOSECONDS), worst * 1e-6,
                           BLOCK_NANOSECONDS * 1e-6, 100.0 * worst / BLOCK_NANOSECONDS, late,
                           blocks);
    }
    tb_free(times);
}

/* ---------------------------------------------------------------------------
 * Instruments.
 * ------------------------------------------------------------------------- */

static void render_band(void *state, float *output)
{
    tb_band_render(state, output, BLOCK, 2);
}

/* A kind of instrument, and what is different of it from what it is by itself. */
typedef struct part_kind
{
    const char *type;
    struct
    {
        const char *name;
        float value;
    } changes[8];
} part_kind;

/* A preset that plays so many notes at once, and lets go of none early. */
static tb_instrument_preset *make_preset(const tb_band *band, const part_kind *kind, size_t voices)
{
    tb_instrument_preset *preset = NULL;
    if (tb_instrument_preset_create(tb_band_types(band), kind->type, NULL, &preset) !=
        TB_INSTRUMENT_OK)
    {
        return NULL;
    }
    tb_instrument_preset_set(preset, TB_INSTRUMENT_VOICES, (float)voices);
    for (size_t index = 0; index < COUNT_OF(kind->changes); index++)
    {
        if (kind->changes[index].name != NULL)
        {
            tb_instrument_preset_set(preset,
                                     tb_instrument_preset_find(preset, kind->changes[index].name),
                                     kind->changes[index].value);
        }
    }
    return preset;
}

/* Every part strikes all its notes at once, every second beat. */
static tb_sequence *chords(size_t parts, size_t notes)
{
    tb_sequence *const piece = tb_sequence_create(NULL);
    for (size_t part = 0; part < parts; part++)
    {
        (void)tb_sequence_add_track(piece, "part", NULL);
        for (size_t index = 0; index < 4 * notes; index++)
        {
            const tb_sequence_note note = {.at = tb_sequence_time((int64_t)(index / notes) * 2, 1),
                                           .length = tb_sequence_time(2, 1),
                                           .note = 36.0f +
                                                   (float)((part * 5 + (index % notes) * 7) % 48),
                                           .velocity = 0.5f + 0.4f * (float)(index % 2)};
            (void)tb_sequence_add_note(piece, part, &note);
        }
    }
    return piece;
}

static void play_chords(tb_band *band, size_t notes)
{
    tb_sequence *const piece = chords(tb_band_part_count(band), notes);
    (void)tb_band_play(band, piece);
    (void)tb_sequencer_loop(tb_band_sequencer(band), 0.0, 8.0);
    tb_sequence_destroy(piece);
}

static void measure_voices(tb_bench *bench, const char *name, const char *variant,
                           const part_kind *kinds, size_t kind_count, size_t parts, size_t voices)
{
    tb_band *band = NULL;
    (void)tb_band_create(NULL, &band);
    for (size_t part = 0; part < parts; part++)
    {
        tb_instrument_preset *const preset = make_preset(band, &kinds[part % kind_count], voices);
        (void)tb_band_add_preset(band, "part", preset, NULL);
        tb_instrument_preset_destroy(preset);
    }
    play_chords(band, voices);
    measure_blocks(bench, name, variant, render_band, band);
    tb_band_destroy(band);
}

static void measure_instruments(tb_bench *bench)
{
    static const part_kind plain[] = {{.type = "subtractive", .changes = {{"level_1", 1.0f}}}};
    static const part_kind moving[] = {{.type = "subtractive",
                                        .changes = {{"level_2", 0.6f},
                                                    {"sub_level", 0.4f},
                                                    {"noise_level", 0.1f},
                                                    {"drive", 0.3f},
                                                    {"lfo_rate", 5.0f},
                                                    {"lfo_filter", 1.0f},
                                                    {"vibrato_depth", 10.0f}}}};
    static const part_kind chips[] = {{.type = "nes"},     {.type = "gameboy"}, {.type = "c64"},
                                      {.type = "genesis"}, {.type = "opl"},     {.type = "psg"},
                                      {.type = "snes"},    {.type = "nes"}};
    static const part_kind strings[] = {{.type = "plucked"}};
    measure_voices(bench, "256 oscillator voices", "one wave each", plain, 1, 4, 64);
    measure_voices(bench, "64 voices", "filters and modulation", moving, 1, 4, 16);
    measure_voices(bench, "128 chip voices", "of seven chips", chips, 8, 8, 16);
    measure_voices(bench, "32 strings", "modeled", strings, 1, 2, 16);
}

/* Instruments as they are played, with the effects that they have, mixed as a band usually is. */
static void measure_band(tb_bench *bench)
{
    static const char *const names[] = {"fusion-lead", "jazz-guitar",   "bass-guitar",
                                        "jazz-drums",  "nes-lead",      "genesis-bass",
                                        "opl-organ",   "electric-piano"};
    tb_band *band = NULL;
    tb_sound_graph *graph = NULL;
    (void)tb_band_create(NULL, &band);
    for (size_t part = 0; part < CHANNELS; part++)
    {
        (void)tb_band_add(band, "part", names[part % COUNT_OF(names)], NULL);
    }
    (void)tb_band_make_graph(band, &graph);
    (void)tb_band_set_graph(band, graph);
    tb_sound_graph_destroy(graph);
    play_chords(band, 3);
    measure_blocks(bench, "64 instruments", "three notes each, and effects", render_band, band);
    tb_band_destroy(band);
}

/* ---------------------------------------------------------------------------
 * Mixing.
 * ------------------------------------------------------------------------- */

typedef struct channel_state
{
    tb_sound_rack *rack;
    tb_sound_in inputs[CHANNELS];
    float sound[BLOCK];
    float left[BLOCK];
    float right[BLOCK];
} channel_state;

static void render_channels(void *context, float *output)
{
    channel_state *const state = (channel_state *)context;
    const tb_sound_out out = {.left = state->left, .right = state->right};
    tb_sound_rack_process(state->rack, NULL, 0, state->inputs, CHANNELS, &out, 1, BLOCK);
    output[0] = state->left[0];
}

static void measure_channels(tb_bench *bench)
{
    static const char *const strip[] = {"equalizer", "compressor", "delay"};
    channel_state state = {.rack = NULL};
    tb_noise noise = TB_ZERO;
    tb_effect_types *const types = tb_effect_types_create(NULL);
    tb_sound_graph *const graph = tb_sound_graph_create(NULL);
    tb_noise_start(&noise, 1);
    tb_noise_render(&noise, TB_NOISE_PINK, state.sound, BLOCK);
    tb_dsp_scale(state.sound, 0.02f, BLOCK);
    for (size_t index = 0; index < CHANNELS; index++)
    {
        char name[16] = {0};
        (void)tb_fmt_buffer(name, sizeof(name), "channel_%zu", index);
        (void)tb_sound_graph_add_channel(graph, types, name, strip, 3, "master");
        state.inputs[index] = TB_LITERAL(tb_sound_in){.left = state.sound, .right = state.sound};
    }
    if (tb_sound_rack_create(graph, (float)RATE, NULL, &state.rack) == TB_SOUND_GRAPH_OK)
    {
        measure_blocks(bench, "64 channels", "three effects each", render_channels, &state);
    }
    tb_sound_rack_destroy(state.rack);
    tb_sound_graph_destroy(graph);
    tb_effect_types_destroy(types);
}

typedef struct mixer_state
{
    tb_mixer *mixer;
    tb_mixer_clip *clip;
    tb_mixer_voice voices[SOURCES];
    tb_mixer_stream *streams[STREAMS];
    float turn;
    float fed[2 * BLOCK];
} mixer_state;

/* Every source has moved since the last block, and so has who listens. */
static void render_sources(void *context, float *output)
{
    mixer_state *const state = (mixer_state *)context;
    tb_spatial_listener listener = TB_SPATIAL_LISTENER_INIT;
    listener.position = TB_LITERAL(tb_vec3){sinf(state->turn), 0.0f, 0.0f};
    for (size_t index = 0; index < SOURCES; index++)
    {
        tb_spatial_source source = TB_SPATIAL_SOURCE_INIT;
        const float angle = state->turn + (float)index;
        source.position = TB_LITERAL(tb_vec3){10.0f * cosf(angle), 0.0f, 10.0f * sinf(angle)};
        source.velocity = TB_LITERAL(tb_vec3){5.0f, 0.0f, 0.0f};
        const tb_mixer_place place = tb_spatial_place(&listener, &source, 2);
        (void)tb_mixer_set_place(state->mixer, state->voices[index], &place);
    }
    state->turn += 0.005f;
    tb_mixer_render(state->mixer, output, BLOCK, 2);
}

static void measure_sources(tb_bench *bench)
{
    const tb_audio_format format = {.sample_rate = RATE, .channels = 2};
    const tb_sound_spec spec = {.format = TB_SOUND_FORMAT_F32, .sample_rate = RATE, .channels = 1};
    mixer_state state = {.mixer = tb_mixer_create(&format, SOURCES, NULL)};
    float *const samples = TB_NEW_ARRAY(float, RATE);
    tb_sound *sound = NULL;
    for (size_t index = 0; index < RATE; index++)
    {
        samples[index] = 0.01f * sinf((float)(index % 4800) * 0.0654498f);
    }
    tb_mixer_set_smoothing(state.mixer, 240);
    (void)tb_sound_create_copy(&spec, samples, RATE * sizeof(float), NULL, &sound);
    (void)tb_mixer_prepare_clip(state.mixer, sound, &state.clip);
    tb_sound_destroy(sound);
    tb_free(samples);
    for (size_t index = 0; index < SOURCES; index++)
    {
        tb_mixer_play_desc desc = TB_MIXER_PLAY_INIT;
        desc.loop = true;
        state.voices[index] = tb_mixer_play(state.mixer, state.clip, &desc);
    }
    measure_blocks(bench, "128 placed sources", "all moving, and pitched by it", render_sources,
                   &state);
    tb_mixer_destroy(state.mixer);
    (void)tb_mixer_clip_destroy(state.clip);
}

static void render_streams(void *context, float *output)
{
    mixer_state *const state = (mixer_state *)context;
    for (size_t index = 0; index < STREAMS; index++)
    {
        (void)tb_mixer_stream_write(state->streams[index], state->fed, BLOCK);
    }
    tb_mixer_render(state->mixer, output, BLOCK, 2);
}

static void measure_streams(tb_bench *bench)
{
    const tb_audio_format format = {.sample_rate = RATE, .channels = 2};
    const tb_mixer_play_desc desc = TB_MIXER_PLAY_INIT;
    mixer_state state = {.mixer = tb_mixer_create(&format, STREAMS, NULL)};
    for (size_t index = 0; index < 2 * BLOCK; index++)
    {
        state.fed[index] = 0.01f * sinf((float)index * 0.05f);
    }
    for (size_t index = 0; index < STREAMS; index++)
    {
        state.streams[index] = tb_mixer_stream_create(state.mixer, 44100, 4096);
        for (size_t block = 0; block < 4; block++)
        {
            (void)tb_mixer_stream_write(state.streams[index], state.fed, BLOCK);
        }
        (void)tb_mixer_play_stream(state.mixer, state.streams[index], &desc);
    }
    measure_blocks(bench, "32 streams", "at 44.1 kHz, converted", render_streams, &state);
    tb_mixer_destroy(state.mixer);
    for (size_t index = 0; index < STREAMS; index++)
    {
        (void)tb_mixer_stream_destroy(state.streams[index]);
    }
}

/* ---------------------------------------------------------------------------
 * Pieces.
 * ------------------------------------------------------------------------- */

/* Eight tracks of a note at a time, of a quarter of a beat each: at 120 beats a minute, 64 notes a
 * second. */
static tb_sequence *long_piece(size_t notes)
{
    tb_sequence *const piece = tb_sequence_create(NULL);
    for (size_t track = 0; track < 8; track++)
    {
        (void)tb_sequence_add_track(piece, "track", NULL);
    }
    for (size_t index = 0; index < notes; index++)
    {
        const size_t step = index / 8;
        const tb_sequence_note note = {.at = tb_sequence_time((int64_t)step, 4),
                                       .length = tb_sequence_time(1, 4),
                                       .note = 40.0f + (float)((step * 7 + index % 8 * 5) % 36),
                                       .velocity = 0.7f};
        (void)tb_sequence_add_note(piece, index % 8, &note);
    }
    return piece;
}

typedef struct piece_state
{
    tb_sequence *piece;
    tb_band *band;
    tb_sequencer *player;
    tb_instrument_types *types;
    tb_stream cooked;
    size_t count;
} piece_state;

static void run_events(void *context)
{
    const piece_state *const state = (const piece_state *)context;
    uint64_t given = 0;
    (void)tb_sequencer_seek(state->player, 0.0);
    (void)tb_sequencer_play(state->player);
    do
    {
        (void)tb_sequencer_advance(state->player, BLOCK);
        for (size_t track = 0; track < 8; track++)
        {
            size_t count = 0;
            (void)tb_sequencer_events(state->player, track, &count);
            given += count;
        }
    } while (tb_sequencer_is_playing(state->player));
    tb_bench_keep(given);
}

static void measure_events(tb_bench *bench)
{
    const size_t notes = tb_bench_size(bench, 50000);
    piece_state state = {.piece = long_piece(notes)};
    if (tb_sequencer_create(state.piece, (float)RATE, NULL, &state.player) == TB_SEQUENCE_OK)
    {
        const tb_bench_case playing = {.name = "100,000 events",
                                       .variant = "one event",
                                       .operations = (double)(2 * notes),
                                       .run = run_events,
                                       .context = &state};
        tb_bench_measure(bench, MODULE, &playing, 1);
    }
    tb_sequencer_destroy(state.player);
    tb_sequence_destroy(state.piece);
}

static void run_export(void *context)
{
    const piece_state *const state = (const piece_state *)context;
    const tb_band_export_options options = {.format = TB_SOUND_FORMAT_S16, .channels = 2};
    tb_band_export_report report = TB_ZERO;
    tb_stream file = TB_ZERO;
    tb_stream *const files[] = {&file};
    tb_stream_open_buffer(NULL, &file);
    (void)tb_band_export_to(state->band, state->piece, files, 1, &options, &report);
    (void)tb_stream_close(&file);
    tb_bench_keep((uint64_t)report.seconds);
}

static void measure_export(tb_bench *bench)
{
    static const char *const names[] = {"jazz-guitar", "bass-guitar", "electric-piano",
                                        "fusion-lead", "nes-lead",    "genesis-bass",
                                        "opl-organ",   "snes-strings"};
    /* 64 notes a second for five minutes. */
    const size_t notes = tb_bench_size(bench, (size_t)64 * 300);
    piece_state state = {.piece = long_piece(notes)};
    tb_sound_graph *graph = NULL;
    (void)tb_band_create(NULL, &state.band);
    for (size_t part = 0; part < COUNT_OF(names); part++)
    {
        (void)tb_band_add(state.band, "part", names[part], NULL);
    }
    (void)tb_band_make_graph(state.band, &graph);
    (void)tb_band_set_graph(state.band, graph);
    tb_sound_graph_destroy(graph);
    const tb_bench_case exporting = {.name = "five minutes, eight parts",
                                     .variant = "one second, to a WAV file in memory",
                                     .operations = (double)notes / 64.0,
                                     .run = run_export,
                                     .context = &state};
    tb_bench_measure(bench, MODULE, &exporting, 1);
    tb_band_destroy(state.band);
    tb_sequence_destroy(state.piece);
}

static void run_presets(void *context)
{
    piece_state *const state = (piece_state *)context;
    size_t length = 0;
    const void *const bytes = tb_stream_buffer_bytes(&state->cooked, &length);
    for (size_t index = 0; index < state->count; index++)
    {
        tb_instrument_preset *preset = NULL;
        tb_bench_keep(
            (uint64_t)tb_instrument_preset_load(state->types, bytes, length, NULL, &preset, NULL));
        tb_instrument_preset_destroy(preset);
    }
}

static void measure_presets(tb_bench *bench)
{
    piece_state state = {.types = tb_instrument_types_create(NULL),
                         .count = tb_bench_size(bench, 1000)};
    tb_instrument_preset *preset = NULL;
    (void)tb_instrument_catalog_load(state.types, "electric-piano", NULL, &preset);
    tb_stream_open_buffer(NULL, &state.cooked);
    (void)tb_instrument_preset_cook(preset, &state.cooked);
    tb_instrument_preset_destroy(preset);
    const tb_bench_case loading = {.name = "1,000 compact presets",
                                   .variant = "one preset, read and released",
                                   .operations = (double)state.count,
                                   .run = run_presets,
                                   .context = &state};
    tb_bench_measure(bench, MODULE, &loading, 1);
    (void)tb_stream_close(&state.cooked);
    tb_instrument_types_destroy(state.types);
}

void tb_bench_scale_sound(tb_bench *bench)
{
    if (!tb_bench_wants(bench, MODULE))
    {
        return;
    }
    measure_instruments(bench);
    measure_band(bench);
    measure_channels(bench);
    measure_sources(bench);
    measure_streams(bench);
    measure_events(bench);
    measure_export(bench);
    measure_presets(bench);
}
