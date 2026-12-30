/* The mixer's streams, voices held and changed while they play, and buses
 * held: the primitives music and a game's pause stand on. Everything is
 * rendered offline, into a buffer. */
#include "badger/mixer.h"
#include "badger/test.h"

#include <math.h>

static const tb_audio_format mono = {.sample_rate = 8000, .channels = 1};

static tb_mixer_clip *make_clip(tb_mixer *mixer, const float *values, size_t frames)
{
    const tb_sound_spec spec = {.sample_rate = 8000, .channels = 1, .format = TB_SOUND_FORMAT_F32};
    tb_sound *sound = NULL;
    tb_mixer_clip *clip = NULL;
    TB_TEST_REQUIRE_UINT(
        tb_sound_create_copy(&spec, values, frames * sizeof(*values), NULL, &sound), ==,
        TB_SOUND_OK);
    TB_TEST_REQUIRE_UINT(tb_mixer_prepare_clip(mixer, sound, &clip), ==, TB_SOUND_OK);
    tb_sound_destroy(sound);
    return clip;
}

/* A stream is a ring one thread feeds and one voice plays: what is written
 * is heard in order, across the ring's end, and the voice finishes once its
 * feeder has said that no more comes and the ring is empty. */
TB_TEST(audio_mixer_stream, a_fed_stream_plays_in_order_and_ends_when_told)
{
    tb_mixer *const mixer = tb_mixer_create(&mono, 2, NULL);
    tb_mixer_stream *const stream = tb_mixer_stream_create(mixer, 8000, 4);
    const tb_mixer_play_desc desc = TB_MIXER_PLAY_INIT;
    const float first[] = {0.1f, 0.2f, 0.3f, 0.4f, 0.5f};
    const float second[] = {0.5f, 0.6f};
    float output[8] = {0};
    tb_mixer_stream_status status = {0};

    TB_TEST_REQUIRE(stream != NULL);
    TB_TEST_EXPECT_UINT(tb_mixer_stream_space(stream), ==, 4);
    /* The ring takes what it has room for, and says how much that was. */
    TB_TEST_EXPECT_UINT(tb_mixer_stream_write(stream, first, 5), ==, 4);
    TB_TEST_EXPECT_UINT(tb_mixer_stream_space(stream), ==, 0);
    const tb_mixer_voice voice = tb_mixer_play_stream(mixer, stream, &desc);
    TB_TEST_REQUIRE(voice.serial != 0);
    tb_mixer_render(mixer, output, 3, 1);
    TB_TEST_EXPECT_FLOAT(output[0], ==, 0.1f);
    TB_TEST_EXPECT_FLOAT(output[1], ==, 0.2f);
    TB_TEST_EXPECT_FLOAT(output[2], ==, 0.3f);
    /* Three frames were played: the ring has room for three again, which
     * wrap past its end. */
    TB_TEST_EXPECT_UINT(tb_mixer_stream_write(stream, second, 2), ==, 2);
    tb_mixer_stream_end(stream);
    tb_mixer_render(mixer, output, 5, 1);
    TB_TEST_EXPECT_FLOAT(output[0], ==, 0.4f);
    TB_TEST_EXPECT_FLOAT(output[1], ==, 0.5f);
    TB_TEST_EXPECT_FLOAT(output[2], ==, 0.6f);
    TB_TEST_EXPECT_FLOAT(output[3], ==, 0.0f);
    TB_TEST_EXPECT(!tb_mixer_voice_active(mixer, voice));
    tb_mixer_stream_get_status(stream, &status);
    TB_TEST_EXPECT_UINT(status.played_frames, ==, 6);
    TB_TEST_EXPECT_UINT(status.buffered_frames, ==, 0);
    TB_TEST_EXPECT_UINT(status.underruns, ==, 0);
    TB_TEST_EXPECT(status.ended);
    TB_TEST_EXPECT(tb_mixer_stream_destroy(stream));
    tb_mixer_destroy(mixer);
}

/* A feeder that falls behind is heard, so it must be counted: each time a
 * voice finds its ring empty is one underrun, and every silent frame is a
 * starved one. A stream that was told it ended is not starved. */
TB_TEST(audio_mixer_stream, an_empty_ring_is_an_underrun_that_is_counted)
{
    tb_mixer *const mixer = tb_mixer_create(&mono, 1, NULL);
    tb_mixer_stream *const stream = tb_mixer_stream_create(mixer, 8000, 8);
    const tb_mixer_play_desc desc = TB_MIXER_PLAY_INIT;
    const float frames[] = {0.5f, 0.5f};
    float output[6] = {0};
    tb_mixer_stream_status status = {0};

    TB_TEST_EXPECT_UINT(tb_mixer_stream_write(stream, frames, 2), ==, 2);
    const tb_mixer_voice voice = tb_mixer_play_stream(mixer, stream, &desc);
    tb_mixer_render(mixer, output, 5, 1);
    TB_TEST_EXPECT_FLOAT(output[1], ==, 0.5f);
    TB_TEST_EXPECT_FLOAT(output[2], ==, 0.0f);
    tb_mixer_stream_get_status(stream, &status);
    TB_TEST_EXPECT_UINT(status.underruns, ==, 1);
    TB_TEST_EXPECT_UINT(status.starved_frames, ==, 3);
    TB_TEST_EXPECT(tb_mixer_voice_active(mixer, voice));
    /* Fed again, it plays on; running dry again is a second underrun. */
    TB_TEST_EXPECT_UINT(tb_mixer_stream_write(stream, frames, 2), ==, 2);
    tb_mixer_render(mixer, output, 4, 1);
    TB_TEST_EXPECT_FLOAT(output[0], ==, 0.5f);
    TB_TEST_EXPECT_FLOAT(output[2], ==, 0.0f);
    tb_mixer_stream_get_status(stream, &status);
    TB_TEST_EXPECT_UINT(status.underruns, ==, 2);
    TB_TEST_EXPECT_UINT(status.starved_frames, ==, 5);
    /* A stream in use is not released; once its voice is stopped it is. */
    TB_TEST_EXPECT(!tb_mixer_stream_destroy(stream));
    TB_TEST_EXPECT(tb_mixer_stop(mixer, voice, 0));
    tb_mixer_render(mixer, output, 1, 1);
    TB_TEST_EXPECT(tb_mixer_stream_destroy(stream));
    tb_mixer_destroy(mixer);
}

/* A stream has a rate of its own, so a file is fed as it is decoded: the
 * mixer converts by the interpolation it uses for pitch. */
TB_TEST(audio_mixer_stream, a_stream_at_another_rate_is_converted_as_it_plays)
{
    const tb_audio_format fast = {.sample_rate = 16000, .channels = 1};
    tb_mixer *const mixer = tb_mixer_create(&fast, 1, NULL);
    tb_mixer_stream *const stream = tb_mixer_stream_create(mixer, 8000, 8);
    const tb_mixer_play_desc desc = TB_MIXER_PLAY_INIT;
    const float frames[] = {0.0f, 0.5f, 1.0f};
    const float expected[] = {0.0f, 0.25f, 0.5f, 0.75f, 1.0f, 1.0f};
    float output[6] = {0};

    TB_TEST_EXPECT_UINT(tb_mixer_stream_write(stream, frames, 3), ==, 3);
    tb_mixer_stream_end(stream);
    TB_TEST_REQUIRE(tb_mixer_play_stream(mixer, stream, &desc).serial != 0);
    tb_mixer_render(mixer, output, 6, 1);
    for (size_t index = 0; index < TB_TEST_COUNT_OF(output); index++)
    {
        TB_TEST_EXPECT_FLOAT(output[index], ==, expected[index]);
    }
    tb_mixer_destroy(mixer);
    TB_TEST_EXPECT(tb_mixer_stream_destroy(stream));
}

/* What a stream refuses, so that a ring never has two readers and never
 * holds what would be heard as noise. */
TB_TEST(audio_mixer_stream, refuses_a_second_voice_a_loop_and_what_is_not_finite)
{
    const tb_audio_format stereo = {.sample_rate = 8000, .channels = 2};
    tb_mixer *const mixer = tb_mixer_create(&mono, 2, NULL);
    tb_mixer *const other = tb_mixer_create(&stereo, 1, NULL);
    tb_mixer_stream *const stream = tb_mixer_stream_create(mixer, 8000, 4);
    tb_mixer_play_desc desc = TB_MIXER_PLAY_INIT;
    const float frames[] = {INFINITY, 0.25f};
    float output[2] = {0};

    TB_TEST_EXPECT_POINTER(tb_mixer_stream_create(mixer, 8000, 1), ==, NULL);
    TB_TEST_EXPECT_POINTER(tb_mixer_stream_create(mixer, 100, 16), ==, NULL);
    /* Its channels are its mixer's: another mixer does not play it. */
    TB_TEST_EXPECT_UINT(tb_mixer_play_stream(other, stream, &desc).serial, ==, 0);
    /* Repeating is the feeder's to do. */
    desc.loop = true;
    TB_TEST_EXPECT_UINT(tb_mixer_play_stream(mixer, stream, &desc).serial, ==, 0);
    desc.loop = false;
    TB_TEST_EXPECT_UINT(tb_mixer_stream_write(stream, frames, 2), ==, 2);
    const tb_mixer_voice voice = tb_mixer_play_stream(mixer, stream, &desc);
    TB_TEST_REQUIRE(voice.serial != 0);
    TB_TEST_EXPECT_UINT(tb_mixer_play_stream(mixer, stream, &desc).serial, ==, 0);
    tb_mixer_render(mixer, output, 2, 1);
    TB_TEST_EXPECT_FLOAT(output[0], ==, 0.0f);
    TB_TEST_EXPECT_FLOAT(output[1], ==, 0.25f);
    tb_mixer_destroy(other);
    /* Destroying the mixer lets go of the stream its voice had. */
    tb_mixer_destroy(mixer);
    TB_TEST_EXPECT(tb_mixer_stream_destroy(stream));
    TB_TEST_EXPECT(tb_mixer_stream_destroy(NULL));
}

/* A crossfade to a stream fades the old voice out, whatever it plays, while
 * the stream fades in over the same frames. */
TB_TEST(audio_mixer_stream, crossfades_from_a_clip_to_a_stream)
{
    tb_mixer *const mixer = tb_mixer_create(&mono, 2, NULL);
    const float ones[] = {1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f};
    tb_mixer_clip *const clip = make_clip(mixer, ones, 8);
    tb_mixer_stream *const stream = tb_mixer_stream_create(mixer, 8000, 8);
    tb_mixer_play_desc desc = TB_MIXER_PLAY_INIT;
    float output[6] = {0};

    const tb_mixer_voice old = tb_mixer_play(mixer, clip, &desc);
    TB_TEST_EXPECT_UINT(tb_mixer_stream_write(stream, ones, 8), ==, 8);
    desc.gain = 0.5f;
    const tb_mixer_voice next = tb_mixer_crossfade_stream(mixer, old, stream, &desc, 4);
    TB_TEST_REQUIRE(next.serial != 0);
    tb_mixer_render(mixer, output, 6, 1);
    /* The clip goes 1 to 0 as the stream goes 0 to 0.5, a quarter a frame. */
    TB_TEST_EXPECT_FLOAT_NEAR(output[0], 0.75f + 0.125f, 1e-6);
    TB_TEST_EXPECT_FLOAT_NEAR(output[1], 0.5f + 0.25f, 1e-6);
    TB_TEST_EXPECT_FLOAT_NEAR(output[3], 0.5f, 1e-6);
    TB_TEST_EXPECT_FLOAT_NEAR(output[5], 0.5f, 1e-6);
    TB_TEST_EXPECT(!tb_mixer_voice_active(mixer, old));
    TB_TEST_EXPECT(tb_mixer_voice_active(mixer, next));
    tb_mixer_destroy(mixer);
    TB_TEST_EXPECT(tb_mixer_stream_destroy(stream));
    TB_TEST_EXPECT(tb_mixer_clip_destroy(clip));
}

/* A paused voice keeps its place: a game holds a sound and lets it go on. */
TB_TEST(audio_mixer_stream, a_paused_voice_is_silent_and_goes_on_from_where_it_was)
{
    tb_mixer *const mixer = tb_mixer_create(&mono, 1, NULL);
    const float ramp[] = {0.1f, 0.2f, 0.3f, 0.4f};
    tb_mixer_clip *const clip = make_clip(mixer, ramp, 4);
    const tb_mixer_play_desc desc = TB_MIXER_PLAY_INIT;
    float output[4] = {0};

    const tb_mixer_voice voice = tb_mixer_play(mixer, clip, &desc);
    tb_mixer_render(mixer, output, 1, 1);
    TB_TEST_EXPECT_FLOAT(output[0], ==, 0.1f);
    TB_TEST_EXPECT(tb_mixer_pause(mixer, voice, true));
    tb_mixer_render(mixer, output, 3, 1);
    TB_TEST_EXPECT_FLOAT(output[0], ==, 0.0f);
    TB_TEST_EXPECT_FLOAT(output[2], ==, 0.0f);
    TB_TEST_EXPECT(tb_mixer_voice_active(mixer, voice));
    TB_TEST_EXPECT(tb_mixer_pause(mixer, voice, false));
    tb_mixer_render(mixer, output, 3, 1);
    TB_TEST_EXPECT_FLOAT(output[0], ==, 0.2f);
    TB_TEST_EXPECT_FLOAT(output[2], ==, 0.4f);
    TB_TEST_EXPECT(!tb_mixer_voice_active(mixer, voice));
    /* A voice that ended is not paused. */
    TB_TEST_EXPECT(!tb_mixer_pause(mixer, voice, true));
    tb_mixer_destroy(mixer);
    TB_TEST_EXPECT(tb_mixer_clip_destroy(clip));
}

/* A held bus holds every voice of it and no other; the master holds all. */
TB_TEST(audio_mixer_stream, a_paused_bus_holds_its_voices_and_no_others)
{
    tb_mixer *const mixer = tb_mixer_create(&mono, 2, NULL);
    const float quarter[] = {0.25f, 0.25f, 0.25f, 0.25f, 0.25f, 0.25f};
    const float half[] = {0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f};
    tb_mixer_clip *const effect = make_clip(mixer, quarter, 6);
    tb_mixer_clip *const click = make_clip(mixer, half, 6);
    tb_mixer_play_desc desc = TB_MIXER_PLAY_INIT;
    float output[2] = {0};

    (void)tb_mixer_play(mixer, effect, &desc);
    desc.bus = TB_MIXER_INTERFACE;
    (void)tb_mixer_play(mixer, click, &desc);
    tb_mixer_render(mixer, output, 1, 1);
    TB_TEST_EXPECT_FLOAT(output[0], ==, 0.75f);
    tb_mixer_set_bus_paused(mixer, TB_MIXER_EFFECTS, true);
    TB_TEST_EXPECT(tb_mixer_bus_paused(mixer, TB_MIXER_EFFECTS));
    TB_TEST_EXPECT(!tb_mixer_bus_paused(mixer, TB_MIXER_INTERFACE));
    tb_mixer_render(mixer, output, 2, 1);
    TB_TEST_EXPECT_FLOAT(output[1], ==, 0.5f);
    tb_mixer_set_bus_paused(mixer, TB_MIXER_MASTER, true);
    tb_mixer_render(mixer, output, 2, 1);
    TB_TEST_EXPECT_FLOAT(output[1], ==, 0.0f);
    tb_mixer_set_bus_paused(mixer, TB_MIXER_MASTER, false);
    tb_mixer_set_bus_paused(mixer, TB_MIXER_EFFECTS, false);
    tb_mixer_render(mixer, output, 2, 1);
    TB_TEST_EXPECT_FLOAT(output[1], ==, 0.75f);
    tb_mixer_destroy(mixer);
    TB_TEST_EXPECT(tb_mixer_clip_destroy(effect));
    TB_TEST_EXPECT(tb_mixer_clip_destroy(click));
}

/* A voice's balance and pitch change while it plays, from the next block. */
TB_TEST(audio_mixer_stream, pan_and_pitch_change_while_a_voice_plays)
{
    const tb_audio_format stereo = {.sample_rate = 8000, .channels = 2};
    tb_mixer *const mixer = tb_mixer_create(&stereo, 1, NULL);
    const float ramp[] = {0.1f, 0.2f, 0.3f, 0.4f, 0.5f, 0.6f, 0.7f, 0.8f};
    tb_mixer_clip *const clip = make_clip(mixer, ramp, 8);
    const tb_mixer_play_desc desc = TB_MIXER_PLAY_INIT;
    tb_audio_format format = {0};
    float output[4] = {0};

    tb_mixer_get_format(mixer, &format);
    TB_TEST_EXPECT_UINT(format.sample_rate, ==, 8000);
    TB_TEST_EXPECT_UINT(format.channels, ==, 2);
    const tb_mixer_voice voice = tb_mixer_play(mixer, clip, &desc);
    tb_mixer_render(mixer, output, 1, 2);
    TB_TEST_EXPECT_FLOAT(output[0], ==, 0.1f);
    TB_TEST_EXPECT_FLOAT(output[1], ==, 0.1f);
    TB_TEST_EXPECT(tb_mixer_set_pan(mixer, voice, 1.0f));
    TB_TEST_EXPECT(tb_mixer_set_pitch(mixer, voice, 2.0f));
    TB_TEST_EXPECT(!tb_mixer_set_pan(mixer, voice, 2.0f));
    TB_TEST_EXPECT(!tb_mixer_set_pitch(mixer, voice, 0.0f));
    tb_mixer_render(mixer, output, 2, 2);
    /* To the right only, and two source frames an output frame. */
    TB_TEST_EXPECT_FLOAT(output[0], ==, 0.0f);
    TB_TEST_EXPECT_FLOAT(output[1], ==, 0.2f);
    TB_TEST_EXPECT_FLOAT(output[3], ==, 0.4f);
    tb_mixer_destroy(mixer);
    TB_TEST_EXPECT(tb_mixer_clip_destroy(clip));
}
