/* What a device's callback can rely on: that whoever controls a sound never holds up what renders
 * it, and that the sound is the same at every rate and in blocks of every size. */
#include "badger/band.h"
#include "badger/instrument_catalog.h"
#include "badger/mixer.h"
#include "badger/sound.h"

#include "../instruments/instrument_play.h"

#include "badger/allocator.h"
#include "badger/language.h"

#include <string.h>

/* ---------------------------------------------------------------------------
 * A block falls due in the middle of everything.
 * ------------------------------------------------------------------------- */

/* An allocator that renders a block whenever it is asked for memory or given it back. What asks is
 * then in the middle of its work, holding whatever it holds: a renderer that waited for any of it
 * would wait for ever, here, on one thread. */
typedef struct interrupting
{
    tb_band *band;
    tb_mixer *mixer;
    size_t blocks;
    bool renders;
} interrupting;

static void *interrupt(void *context, void *block, size_t old_size, size_t new_size,
                       size_t alignment)
{
    interrupting *const state = (interrupting *)context;
    const tb_allocator heap = tb_allocator_heap();
    float output[2 * 64] = {0};
    /* One that took memory to render would come back here. */
    TB_TEST_REQUIRE(!state->renders);
    state->renders = true;
    if (state->band != NULL)
    {
        tb_band_render(state->band, output, 64, 2);
        state->blocks++;
    }
    if (state->mixer != NULL)
    {
        tb_mixer_render(state->mixer, output, 64, 2);
        state->blocks++;
    }
    state->renders = false;
    return heap.function(heap.context, block, old_size, new_size, alignment);
}

static tb_sequence *scale_of_notes(void)
{
    tb_sequence *const piece = tb_sequence_create(NULL);
    TB_TEST_REQUIRE_UINT(tb_sequence_add_track(piece, "notes", NULL), ==, TB_SEQUENCE_OK);
    for (size_t index = 0; index < 8; index++)
    {
        const tb_sequence_note note = {.at = tb_sequence_time((int64_t)index, 4),
                                       .length = tb_sequence_time(1, 4),
                                       .note = 60.0f + (float)index,
                                       .velocity = 0.8f};
        TB_TEST_REQUIRE_UINT(tb_sequence_add_note(piece, 0, &note), ==, TB_SEQUENCE_OK);
    }
    return piece;
}

TB_TEST(audio_callback, a_band_renders_in_the_middle_of_whatever_controls_it)
{
    static const char *const names[] = {"jazz-guitar", "nes-lead", "electric-piano"};
    interrupting state = TB_ZERO;
    const tb_allocator allocator = {.function = interrupt, .context = &state};
    const tb_band_options options = {.rate = (float)RATE, .allocator = &allocator};
    tb_band *band = NULL;
    tb_sequence *const piece = scale_of_notes();
    TB_TEST_REQUIRE_UINT(tb_band_create(&options, &band), ==, TB_BAND_OK);
    state.band = band;
    for (size_t round = 0; round < 12; round++)
    {
        const char *const name = names[round % TB_TEST_COUNT_OF(names)];
        tb_sound_graph *graph = NULL;
        tb_instrument_preset *preset = NULL;
        float output[2 * 64] = {0};
        if (round < 3)
        {
            TB_TEST_EXPECT_UINT(tb_band_add(band, "part", name, NULL), ==, TB_BAND_OK);
        }
        TB_TEST_REQUIRE_UINT(tb_instrument_catalog_load(tb_band_types(band), name, NULL, &preset),
                             ==, TB_INSTRUMENT_OK);
        (void)tb_band_set_instrument(band, 0, 0, preset);
        tb_instrument_preset_destroy(preset);
        TB_TEST_REQUIRE_UINT(tb_band_make_graph(band, &graph), ==, TB_BAND_OK);
        (void)tb_band_set_graph(band, graph);
        tb_sound_graph_destroy(graph);
        (void)tb_band_play(band, piece);
        tb_band_render(band, output, 64, 2);
    }
    TB_TEST_EXPECT_UINT(state.blocks, >, 100);
    state.band = NULL;
    tb_band_destroy(band);
    tb_sequence_destroy(piece);
}

TB_TEST(audio_callback, a_mixer_renders_in_the_middle_of_whatever_controls_it)
{
    interrupting state = TB_ZERO;
    const tb_allocator allocator = {.function = interrupt, .context = &state};
    const tb_audio_format format = {.sample_rate = RATE, .channels = 2};
    const tb_sound_spec spec = {.format = TB_SOUND_FORMAT_F32, .sample_rate = 22050, .channels = 1};
    const tb_mixer_play_desc desc = TB_MIXER_PLAY_INIT;
    static float samples[4000];
    float output[2 * 64] = {0};
    tb_mixer *const mixer = tb_mixer_create(&format, 4, &allocator);
    state.mixer = mixer;
    for (size_t index = 0; index < TB_TEST_COUNT_OF(samples); index++)
    {
        samples[index] = 0.1f;
    }
    for (size_t round = 0; round < 12; round++)
    {
        tb_sound *sound = NULL;
        tb_mixer_clip *clip = NULL;
        TB_TEST_REQUIRE_UINT(tb_sound_create_copy(&spec, samples, sizeof(samples), NULL, &sound),
                             ==, TB_SOUND_OK);
        TB_TEST_REQUIRE_UINT(tb_mixer_prepare_clip(mixer, sound, &clip), ==, TB_SOUND_OK);
        tb_sound_destroy(sound);
        const tb_mixer_voice voice = tb_mixer_play(mixer, clip, &desc);
        tb_mixer_stream *const stream = tb_mixer_stream_create(mixer, 44100, 1024);
        (void)tb_mixer_stream_write(stream, samples, 512);
        const tb_mixer_voice fed = tb_mixer_play_stream(mixer, stream, &desc);
        tb_mixer_render(mixer, output, 64, 2);
        (void)tb_mixer_stop(mixer, voice, 0);
        (void)tb_mixer_stop(mixer, fed, 0);
        for (size_t block = 0; block < 4; block++)
        {
            tb_mixer_render(mixer, output, 64, 2);
        }
        TB_TEST_EXPECT(tb_mixer_clip_destroy(clip));
        TB_TEST_EXPECT(tb_mixer_stream_destroy(stream));
    }
    TB_TEST_EXPECT_UINT(state.blocks, >, 24);
    state.mixer = NULL;
    tb_mixer_destroy(mixer);
}

/* ---------------------------------------------------------------------------
 * Rates and blocks.
 * ------------------------------------------------------------------------- */

#define SECONDS 1
#define MOST_RATE 96000

static float whole[2 * SECONDS * MOST_RATE];
static float pieces[2 * SECONDS * MOST_RATE];
static float middle[SECONDS * MOST_RATE];

static void play_scale(float rate, size_t block, float *output)
{
    const tb_band_options options = {.rate = rate};
    const size_t frames = (size_t)rate * SECONDS;
    tb_band *band = NULL;
    tb_sound_graph *graph = NULL;
    tb_sequence *const piece = tb_sequence_create(NULL);
    const tb_sequence_note note = {.at = tb_sequence_time(0, 1),
                                   .length = tb_sequence_time(3, 1),
                                   .note = 69.0f,
                                   .velocity = 0.8f};
    TB_TEST_REQUIRE_UINT(tb_band_create(&options, &band), ==, TB_BAND_OK);
    TB_TEST_REQUIRE_UINT(tb_band_add(band, "lead", "fusion-lead", NULL), ==, TB_BAND_OK);
    TB_TEST_REQUIRE_UINT(tb_band_add(band, "guitar", "jazz-guitar", NULL), ==, TB_BAND_OK);
    TB_TEST_REQUIRE_UINT(tb_band_make_graph(band, &graph), ==, TB_BAND_OK);
    TB_TEST_REQUIRE_UINT(tb_band_set_graph(band, graph), ==, TB_BAND_OK);
    tb_sound_graph_destroy(graph);
    for (size_t track = 0; track < 2; track++)
    {
        TB_TEST_REQUIRE_UINT(tb_sequence_add_track(piece, "track", NULL), ==, TB_SEQUENCE_OK);
        TB_TEST_REQUIRE_UINT(tb_sequence_add_note(piece, track, &note), ==, TB_SEQUENCE_OK);
    }
    TB_TEST_REQUIRE_UINT(tb_band_play(band, piece), ==, TB_BAND_OK);
    for (size_t at = 0; at < frames; at += block)
    {
        tb_band_render(band, output + 2 * at, block < frames - at ? block : frames - at, 2);
    }
    tb_band_destroy(band);
    tb_sequence_destroy(piece);
}

TB_TEST(audio_callback, a_band_is_the_same_in_every_block_and_in_tune_at_every_rate)
{
    static const float rates[] = {44100.0f, 48000.0f, 96000.0f};
    static const size_t blocks[] = {64, 128, 512, 1024, 2048};
    for (size_t rate = 0; rate < TB_TEST_COUNT_OF(rates); rate++)
    {
        const size_t frames = (size_t)rates[rate] * SECONDS;
        const size_t from = frames / 4;
        play_scale(rates[rate], 256, whole);
        for (size_t frame = 0; frame < frames; frame++)
        {
            middle[frame] = 0.5f * (whole[2 * frame] + whole[2 * frame + 1]);
        }
        const float there = tone(middle + from, frames / 2, 440.0, (double)rates[rate]);
        TB_TEST_CONTEXT("at %.0f", (double)rates[rate]);
        TB_TEST_EXPECT_FLOAT(there, >, 0.01f);
        TB_TEST_EXPECT_FLOAT(tone(middle + from, frames / 2, 440.0 * 1.06, (double)rates[rate]), <,
                             there * 0.25f);
        for (size_t block = 0; block < TB_TEST_COUNT_OF(blocks); block++)
        {
            TB_TEST_CONTEXT("at %.0f in blocks of %zu", (double)rates[rate], blocks[block]);
            play_scale(rates[rate], blocks[block], pieces);
            TB_TEST_EXPECT(memcmp(whole, pieces, 2 * frames * sizeof(float)) == 0);
        }
    }
}
