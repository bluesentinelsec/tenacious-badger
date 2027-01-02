/* A program's own sound on the facade: a band, and functions that fill what they are given. */
#include "badger/audio.h"
#include "badger/band.h"
#include "badger/language.h"
#include "badger/test.h"

#include <math.h>

#define FRAMES ((size_t)480)

static float mixed[2 * FRAMES];

static void fill(void *context, float *output, size_t frames, uint32_t channels)
{
    const float *const level = (const float *)context;
    for (size_t index = 0; index < frames * channels; index++)
    {
        output[index] = *level;
    }
}

static tb_audio *open_offline_facade(size_t voices)
{
    const tb_audio_options options = {.voice_limit = voices, .offline = true, .no_smoothing = true};
    tb_audio *audio = NULL;
    TB_TEST_REQUIRE_UINT(tb_audio_open(&options, &audio, NULL), ==, TB_AUDIO_OK);
    return audio;
}

static float loudest(tb_audio *audio)
{
    float most = 0.0f;
    tb_audio_render(audio, mixed, FRAMES);
    for (size_t index = 0; index < 2 * FRAMES; index++)
    {
        most = fmaxf(most, fabsf(mixed[index]));
    }
    return most;
}

TB_TEST(audio_unit, a_band_plays_on_the_music_volume_until_it_is_released)
{
    tb_audio *const audio = open_offline_facade(4);
    const tb_audio_format format = tb_audio_get_format(audio);
    const tb_band_options options = {.rate = (float)format.sample_rate};
    const tb_music_event key = tb_music_note_on(0, 1, 60.0f, 1.0f);
    tb_band *band = NULL;
    tb_mixer_voice voice = TB_ZERO;
    TB_TEST_REQUIRE_UINT(tb_band_create(&options, &band), ==, TB_BAND_OK);
    TB_TEST_REQUIRE_UINT(tb_band_add(band, "keys", "nes-lead", NULL), ==, TB_BAND_OK);
    TB_TEST_REQUIRE_UINT(tb_audio_play_unit(audio, tb_band_render, band, NULL, &voice), ==,
                         TB_AUDIO_OK);
    TB_TEST_EXPECT(tb_band_send(band, 0, &key));
    TB_TEST_EXPECT_FLOAT(loudest(audio), >, 0.01f);
    tb_mixer_set_volume(tb_audio_get_mixer(audio), TB_MIXER_MUSIC, 0.0f);
    (void)loudest(audio);
    TB_TEST_EXPECT_FLOAT(loudest(audio), ==, 0.0f);
    /* A band is played once at a time. */
    TB_TEST_EXPECT_UINT(tb_audio_play_unit(audio, tb_band_render, band, NULL, NULL), ==,
                        TB_AUDIO_INVALID);
    TB_TEST_EXPECT(!tb_audio_release_unit(audio, band)); /* The mixer has yet to hear of it. */
    (void)loudest(audio);
    TB_TEST_EXPECT(tb_audio_release_unit(audio, band));
    TB_TEST_EXPECT(!tb_mixer_voice_active(tb_audio_get_mixer(audio), voice));
    tb_band_destroy(band);
    tb_audio_close(audio);
}

TB_TEST(audio_unit, it_follows_its_options_and_says_why_it_cannot_play)
{
    tb_audio *const audio = open_offline_facade(1);
    float level = 0.5f;
    float other = 0.25f;
    tb_audio_error error = TB_ZERO;
    tb_audio_play_options options = TB_AUDIO_PLAY_INIT;
    options.gain = -1.0f;
    TB_TEST_EXPECT_UINT(tb_audio_play_unit(audio, fill, &level, &options, NULL), ==,
                        TB_AUDIO_INVALID);
    options.gain = 0.5f;
    options.fade_in_seconds = (double)FRAMES / (double)tb_audio_get_format(audio).sample_rate;
    TB_TEST_REQUIRE_UINT(tb_audio_play_unit(audio, fill, &level, &options, NULL), ==, TB_AUDIO_OK);
    TB_TEST_EXPECT_FLOAT_NEAR(loudest(audio), 0.25f, 0.001f);
    TB_TEST_EXPECT_FLOAT(mixed[0], <, 0.01f);
    options.fade_in_seconds = 0.0;
    options.priority = -1;
    TB_TEST_EXPECT_UINT(tb_audio_play_unit(audio, fill, &other, &options, NULL), ==, TB_AUDIO_BUSY);
    tb_audio_get_error(audio, &error);
    TB_TEST_EXPECT(error.message[0] != '\0');
    TB_TEST_EXPECT(tb_audio_release_unit(audio, &other)); /* It is not played. */
    /* Closing lets go of what plays. */
    tb_audio_close(audio);
}
