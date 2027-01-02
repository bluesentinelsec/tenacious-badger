/* What a mixer does for a caller's own code, for sounds that must begin together, for more sounds
 * than there are voices, and for changes that must not click. Everything is rendered offline. */
#include "badger/memory.h"
#include "badger/mixer.h"
#include "badger/test.h"

#include <math.h>
#include <string.h>

static const tb_audio_format stereo = {.sample_rate = 8000, .channels = 2};

/* A clip of one value, which loops to sound for as long as it is let. */
static tb_mixer_clip *steady(const tb_mixer *mixer, float value)
{
    const tb_sound_spec spec = {.format = TB_SOUND_FORMAT_F32, .sample_rate = 8000, .channels = 1};
    tb_sound *sound = NULL;
    tb_mixer_clip *clip = NULL;
    TB_TEST_REQUIRE_UINT(tb_sound_create_copy(&spec, &value, sizeof(value), NULL, &sound), ==,
                         TB_SOUND_OK);
    TB_TEST_REQUIRE_UINT(tb_mixer_prepare_clip(mixer, sound, &clip), ==, TB_SOUND_OK);
    tb_sound_destroy(sound);
    return clip;
}

typedef struct tb_mixer_probe
{
    size_t calls;
    size_t frames;
    size_t most;
    float value;
} tb_mixer_probe;

/* Writes one value, and counts what it is asked for. */
static void write_value(void *context, float *samples, size_t frame_count, uint32_t channels)
{
    tb_mixer_probe *const probe = (tb_mixer_probe *)context;
    probe->calls++;
    probe->frames += frame_count;
    probe->most = frame_count > probe->most ? frame_count : probe->most;
    for (size_t index = 0; index < frame_count * channels; index++)
    {
        TB_TEST_EXPECT_FLOAT(samples[index], ==, 0.0f);
        samples[index] = probe->value;
    }
}

/* Halves what is there. */
static void halve(void *context, float *samples, size_t frame_count, uint32_t channels)
{
    tb_mixer_probe *const probe = (tb_mixer_probe *)context;
    probe->calls++;
    for (size_t index = 0; index < frame_count * channels; index++)
    {
        samples[index] *= 0.5f;
    }
}

TB_TEST(audio_mixer_unit, a_unit_is_a_voice_like_any_other)
{
    tb_mixer_probe probe = {.value = 0.5f};
    tb_mixer *const mixer = tb_mixer_create(&stereo, 2, NULL);
    tb_mixer_unit *const unit = tb_mixer_unit_create(mixer, write_value, &probe);
    tb_mixer_play_desc desc = TB_MIXER_PLAY_INIT;
    float output[1200] = {0};
    desc.bus = TB_MIXER_MUSIC;
    desc.pan = 1.0f;
    const tb_mixer_voice voice = tb_mixer_play_unit(mixer, unit, &desc);
    TB_TEST_REQUIRE(voice.serial != 0);
    TB_TEST_EXPECT_UINT(tb_mixer_play_unit(mixer, unit, &desc).serial, ==, 0);
    tb_mixer_set_volume(mixer, TB_MIXER_MUSIC, 0.5f);
    tb_mixer_render(mixer, output, 600, 2);
    TB_TEST_EXPECT_UINT(probe.frames, ==, 600);
    TB_TEST_EXPECT_UINT(probe.most, ==, TB_MIXER_UNIT_MOST_FRAMES);
    TB_TEST_EXPECT_FLOAT(output[0], ==, 0.0f);
    TB_TEST_EXPECT_FLOAT(output[1199], ==, 0.25f);
    /* It is not asked for anything while it is held. */
    tb_mixer_set_bus_paused(mixer, TB_MIXER_MUSIC, true);
    tb_mixer_render(mixer, output, 100, 2);
    TB_TEST_EXPECT_UINT(probe.frames, ==, 600);
    TB_TEST_EXPECT_FLOAT(output[1], ==, 0.0f);
    tb_mixer_set_bus_paused(mixer, TB_MIXER_MUSIC, false);
    /* It is the caller's again once its voice has ended, and not before. */
    TB_TEST_EXPECT(tb_mixer_stop(mixer, voice, 4));
    TB_TEST_EXPECT(!tb_mixer_unit_destroy(unit));
    tb_mixer_render(mixer, output, 8, 2);
    TB_TEST_EXPECT_FLOAT(output[1], ==, 0.1875f);
    TB_TEST_EXPECT_FLOAT(output[9], ==, 0.0f);
    TB_TEST_EXPECT(tb_mixer_unit_destroy(unit));
    TB_TEST_EXPECT(tb_mixer_unit_destroy(NULL));
    tb_mixer_destroy(mixer);
}

TB_TEST(audio_mixer_unit, what_a_unit_writes_that_is_no_sound_is_silence)
{
    tb_mixer_probe probe = {.value = NAN};
    tb_mixer *const mixer = tb_mixer_create(&stereo, 2, NULL);
    tb_mixer_unit *const unit = tb_mixer_unit_create(mixer, write_value, &probe);
    const tb_mixer_play_desc desc = TB_MIXER_PLAY_INIT;
    float output[4] = {1.0f, 1.0f, 1.0f, 1.0f};
    TB_TEST_REQUIRE(tb_mixer_play_unit(mixer, unit, &desc).serial != 0);
    tb_mixer_render(mixer, output, 2, 2);
    TB_TEST_EXPECT_FLOAT(output[0], ==, 0.0f);
    TB_TEST_EXPECT_FLOAT(output[3], ==, 0.0f);
    /* A mixer that goes lets go of what it played. */
    tb_mixer_destroy(mixer);
    TB_TEST_EXPECT(tb_mixer_unit_destroy(unit));
}

TB_TEST(audio_mixer_unit, a_unit_refuses_what_it_cannot_do)
{
    const tb_audio_format mono = {.sample_rate = 8000, .channels = 1};
    tb_mixer_probe probe = TB_ZERO;
    tb_mixer *const mixer = tb_mixer_create(&stereo, 2, NULL);
    tb_mixer *const other = tb_mixer_create(&mono, 2, NULL);
    tb_mixer_unit *const unit = tb_mixer_unit_create(mixer, write_value, &probe);
    tb_mixer_play_desc desc = TB_MIXER_PLAY_INIT;
    TB_TEST_EXPECT_UINT(tb_mixer_play_unit(other, unit, &desc).serial, ==, 0);
    TB_TEST_EXPECT(!tb_mixer_set_bus_unit(other, TB_MIXER_MUSIC, unit));
    desc.loop = true;
    TB_TEST_EXPECT_UINT(tb_mixer_play_unit(mixer, unit, &desc).serial, ==, 0);
    desc.loop = false;
    desc.pitch = 2.0f;
    TB_TEST_EXPECT_UINT(tb_mixer_play_unit(mixer, unit, &desc).serial, ==, 0);
    desc.pitch = 1.0f;
    desc.place.pitch = 0.5f;
    TB_TEST_EXPECT_UINT(tb_mixer_play_unit(mixer, unit, &desc).serial, ==, 0);
    desc.place.pitch = 1.0f;
    desc.place.left = 1.5f;
    TB_TEST_EXPECT_UINT(tb_mixer_play_unit(mixer, unit, &desc).serial, ==, 0);
    tb_mixer_destroy(mixer);
    tb_mixer_destroy(other);
    TB_TEST_EXPECT(tb_mixer_unit_destroy(unit));
}

/* A bus's unit changes that bus alone, before its volume, and the master's all of them. */
TB_TEST(audio_mixer_unit, a_bus_is_changed_by_the_unit_on_it)
{
    tb_mixer_probe music = TB_ZERO;
    tb_mixer_probe all = TB_ZERO;
    tb_mixer *const mixer = tb_mixer_create(&stereo, 4, NULL);
    tb_mixer_clip *const clip = steady(mixer, 0.25f);
    tb_mixer_unit *const on_music = tb_mixer_unit_create(mixer, halve, &music);
    tb_mixer_unit *const on_all = tb_mixer_unit_create(mixer, halve, &all);
    tb_mixer_play_desc desc = TB_MIXER_PLAY_INIT;
    float output[2] = {0};
    desc.loop = true;
    TB_TEST_REQUIRE(tb_mixer_play(mixer, clip, &desc).serial != 0);
    desc.bus = TB_MIXER_MUSIC;
    TB_TEST_REQUIRE(tb_mixer_play(mixer, clip, &desc).serial != 0);
    TB_TEST_REQUIRE(tb_mixer_set_bus_unit(mixer, TB_MIXER_MUSIC, on_music));
    tb_mixer_render(mixer, output, 1, 2);
    TB_TEST_EXPECT_FLOAT(output[0], ==, 0.375f);
    TB_TEST_REQUIRE(tb_mixer_set_bus_unit(mixer, TB_MIXER_MASTER, on_all));
    TB_TEST_EXPECT(!tb_mixer_set_bus_unit(mixer, TB_MIXER_VOICE, on_all));
    tb_mixer_render(mixer, output, 1, 2);
    TB_TEST_EXPECT_FLOAT(output[0], ==, 0.1875f);
    /* A unit goes on while the voices of its bus are held, so that an echo dies away. */
    tb_mixer_set_bus_paused(mixer, TB_MIXER_MASTER, true);
    tb_mixer_render(mixer, output, 1, 2);
    TB_TEST_EXPECT_FLOAT(output[0], ==, 0.0f);
    TB_TEST_EXPECT_UINT(music.calls, ==, 3);
    TB_TEST_REQUIRE(tb_mixer_set_bus_unit(mixer, TB_MIXER_MUSIC, NULL));
    TB_TEST_EXPECT(!tb_mixer_unit_destroy(on_music));
    tb_mixer_render(mixer, NULL, 0, 2);
    TB_TEST_EXPECT(tb_mixer_unit_destroy(on_music));
    tb_mixer_destroy(mixer);
    TB_TEST_EXPECT(tb_mixer_unit_destroy(on_all));
    TB_TEST_EXPECT(tb_mixer_clip_destroy(clip));
}

/* A start is a frame of the mixer's clock, wherever the blocks begin. */
TB_TEST(audio_mixer, sounds_begin_at_the_frame_they_are_given_in_blocks_of_any_size)
{
    const size_t blocks[] = {1, 7, 64, 300, 1000};
    for (size_t index = 0; index < TB_TEST_COUNT_OF(blocks); index++)
    {
        tb_mixer *const mixer = tb_mixer_create(&stereo, 2, NULL);
        tb_mixer_clip *const clip = steady(mixer, 0.25f);
        tb_mixer_play_desc desc = TB_MIXER_PLAY_INIT;
        float output[2000] = {0};
        TB_TEST_CONTEXT("blocks of %zu", blocks[index]);
        desc.loop = true;
        desc.start_frame = 333;
        TB_TEST_REQUIRE(tb_mixer_play(mixer, clip, &desc).serial != 0);
        desc.start_frame = 777;
        TB_TEST_REQUIRE(tb_mixer_play(mixer, clip, &desc).serial != 0);
        for (size_t done = 0; done < 1000;)
        {
            const size_t left = 1000 - done;
            const size_t frames = left < blocks[index] ? left : blocks[index];
            TB_TEST_EXPECT_UINT(tb_mixer_frame(mixer), ==, done);
            tb_mixer_render(mixer, &output[done * 2], frames, 2);
            done += frames;
        }
        TB_TEST_EXPECT_FLOAT(output[332 * 2], ==, 0.0f);
        TB_TEST_EXPECT_FLOAT(output[333 * 2], ==, 0.25f);
        TB_TEST_EXPECT_FLOAT(output[776 * 2], ==, 0.25f);
        TB_TEST_EXPECT_FLOAT(output[777 * 2], ==, 0.5f);
        tb_mixer_destroy(mixer);
        TB_TEST_EXPECT(tb_mixer_clip_destroy(clip));
    }
}

/* A voice that waits for its frame waits longer while it is held. */
TB_TEST(audio_mixer, a_held_start_waits_as_much_longer)
{
    tb_mixer *const mixer = tb_mixer_create(&stereo, 1, NULL);
    tb_mixer_clip *const clip = steady(mixer, 0.25f);
    tb_mixer_play_desc desc = TB_MIXER_PLAY_INIT;
    float output[40] = {0};
    desc.loop = true;
    desc.start_frame = 10;
    TB_TEST_REQUIRE(tb_mixer_play(mixer, clip, &desc).serial != 0);
    tb_mixer_render(mixer, output, 5, 2);
    tb_mixer_set_bus_paused(mixer, TB_MIXER_EFFECTS, true);
    tb_mixer_render(mixer, output, 20, 2);
    TB_TEST_EXPECT_FLOAT(output[38], ==, 0.0f);
    tb_mixer_set_bus_paused(mixer, TB_MIXER_EFFECTS, false);
    tb_mixer_render(mixer, output, 10, 2);
    TB_TEST_EXPECT_FLOAT(output[8], ==, 0.0f);
    TB_TEST_EXPECT_FLOAT(output[10], ==, 0.25f);
    tb_mixer_destroy(mixer);
    TB_TEST_EXPECT(tb_mixer_clip_destroy(clip));
}

/* When every voice is taken, what is worth least goes, and never what is worth more. */
TB_TEST(audio_mixer, important_sounds_keep_their_voices)
{
    tb_mixer *const mixer = tb_mixer_create(&stereo, 3, NULL);
    tb_mixer_clip *const clip = steady(mixer, 0.1f);
    tb_mixer_play_desc desc = TB_MIXER_PLAY_INIT;
    desc.loop = true;
    desc.priority = 5;
    const tb_mixer_voice speech = tb_mixer_play(mixer, clip, &desc);
    desc.priority = 0;
    const tb_mixer_voice older = tb_mixer_play(mixer, clip, &desc);
    const tb_mixer_voice newer = tb_mixer_play(mixer, clip, &desc);
    desc.priority = -1;
    TB_TEST_EXPECT_UINT(tb_mixer_play(mixer, clip, &desc).serial, ==, 0);
    desc.priority = 0;
    TB_TEST_REQUIRE(tb_mixer_play(mixer, clip, &desc).serial != 0);
    TB_TEST_EXPECT(!tb_mixer_voice_active(mixer, older));
    TB_TEST_EXPECT(tb_mixer_voice_active(mixer, newer));
    desc.priority = 5;
    TB_TEST_REQUIRE(tb_mixer_play(mixer, clip, &desc).serial != 0);
    TB_TEST_REQUIRE(tb_mixer_play(mixer, clip, &desc).serial != 0);
    TB_TEST_EXPECT(tb_mixer_voice_active(mixer, speech));
    TB_TEST_EXPECT(!tb_mixer_voice_active(mixer, newer));
    tb_mixer_destroy(mixer);
    TB_TEST_EXPECT(tb_mixer_clip_destroy(clip));
}

/* The greatest step from a frame to the next, on either side. */
static float greatest_step(const float *samples, size_t frames)
{
    float greatest = 0.0f;
    for (size_t index = 2; index < frames * 2; index++)
    {
        greatest = fmaxf(greatest, fabsf(samples[index] - samples[index - 2]));
    }
    return greatest;
}

/* Every change that is a click when it is made at once, made over 40 frames. */
TB_TEST(audio_mixer, changes_take_the_time_they_are_given)
{
    tb_mixer *const mixer = tb_mixer_create(&stereo, 1, NULL);
    tb_mixer_clip *const clip = steady(mixer, 1.0f);
    const tb_mixer_place place = {0.25f, 0.75f, 1.0f};
    tb_mixer_play_desc desc = TB_MIXER_PLAY_INIT;
    float output[2 * 700] = {0};
    desc.loop = true;
    tb_mixer_set_smoothing(mixer, 40);
    const tb_mixer_voice voice = tb_mixer_play(mixer, clip, &desc);
    tb_mixer_render(mixer, output, 100, 2);
    TB_TEST_EXPECT_FLOAT(output[0], ==, 1.0f);
    tb_mixer_set_volume(mixer, TB_MIXER_EFFECTS, 0.5f);
    tb_mixer_render(mixer, &output[200], 100, 2);
    TB_TEST_EXPECT_FLOAT(output[2 * 199], ==, 0.5f);
    tb_mixer_set_volume(mixer, TB_MIXER_EFFECTS, 1.0f);
    TB_TEST_EXPECT(tb_mixer_set_pan(mixer, voice, 1.0f));
    tb_mixer_render(mixer, &output[400], 100, 2);
    TB_TEST_EXPECT_FLOAT(output[2 * 299], ==, 0.0f);
    TB_TEST_EXPECT_FLOAT(output[2 * 299 + 1], ==, 1.0f);
    TB_TEST_EXPECT(tb_mixer_set_pan(mixer, voice, 0.0f));
    TB_TEST_EXPECT(tb_mixer_set_place(mixer, voice, &place));
    tb_mixer_render(mixer, &output[600], 100, 2);
    TB_TEST_EXPECT_FLOAT(output[2 * 399], ==, 0.25f);
    TB_TEST_EXPECT_FLOAT(output[2 * 399 + 1], ==, 0.75f);
    /* Held, and let go before it was silent, and held again. */
    TB_TEST_EXPECT(tb_mixer_pause(mixer, voice, true));
    tb_mixer_render(mixer, &output[800], 20, 2);
    TB_TEST_EXPECT(tb_mixer_pause(mixer, voice, false));
    tb_mixer_render(mixer, &output[840], 80, 2);
    TB_TEST_EXPECT(tb_mixer_pause(mixer, voice, true));
    tb_mixer_render(mixer, &output[1000], 100, 2);
    TB_TEST_EXPECT_FLOAT(output[2 * 599], ==, 0.0f);
    TB_TEST_EXPECT(tb_mixer_pause(mixer, voice, false));
    tb_mixer_render(mixer, &output[1200], 100, 2);
    TB_TEST_EXPECT_FLOAT(output[2 * 699 + 1], ==, 0.75f);
    TB_TEST_EXPECT_FLOAT(greatest_step(output, 700), <, 0.05f);
    tb_mixer_destroy(mixer);
    TB_TEST_EXPECT(tb_mixer_clip_destroy(clip));
}

/* A place scales what the voice already has, and its pitch. */
TB_TEST(audio_mixer, a_place_scales_gain_pan_and_pitch)
{
    tb_mixer *const mixer = tb_mixer_create(&stereo, 1, NULL);
    const float ramp[] = {0.0f, 0.1f, 0.2f, 0.3f, 0.4f, 0.5f, 0.6f, 0.7f};
    const tb_sound_spec spec = {.format = TB_SOUND_FORMAT_F32, .sample_rate = 8000, .channels = 1};
    const tb_mixer_place beyond = {1.0f, 1.0f, 0.0f};
    tb_sound *sound = NULL;
    tb_mixer_clip *clip = NULL;
    tb_mixer_play_desc desc = TB_MIXER_PLAY_INIT;
    float output[6] = {0};
    TB_TEST_REQUIRE_UINT(tb_sound_create_copy(&spec, ramp, sizeof(ramp), NULL, &sound), ==,
                         TB_SOUND_OK);
    TB_TEST_REQUIRE_UINT(tb_mixer_prepare_clip(mixer, sound, &clip), ==, TB_SOUND_OK);
    tb_sound_destroy(sound);
    desc.gain = 0.5f;
    desc.place.left = 0.5f;
    desc.place.pitch = 2.0f;
    const tb_mixer_voice voice = tb_mixer_play(mixer, clip, &desc);
    TB_TEST_REQUIRE(voice.serial != 0);
    TB_TEST_EXPECT(!tb_mixer_set_place(mixer, voice, &beyond));
    tb_mixer_render(mixer, output, 3, 2);
    TB_TEST_EXPECT_FLOAT_NEAR(output[2], 0.05f, 1e-6);
    TB_TEST_EXPECT_FLOAT_NEAR(output[3], 0.1f, 1e-6);
    TB_TEST_EXPECT_FLOAT_NEAR(output[5], 0.2f, 1e-6);
    tb_mixer_render(mixer, output, 2, 2);
    TB_TEST_EXPECT(!tb_mixer_set_place(mixer, voice, &desc.place));
    tb_mixer_destroy(mixer);
    TB_TEST_EXPECT(tb_mixer_clip_destroy(clip));
}

/* Sound in long runs is the sound a frame at a time, with loops of every kind and a fade in it. */
TB_TEST(audio_mixer, blocks_of_any_size_give_the_same_samples)
{
    enum
    {
        LENGTH = 700,
        FRAMES = 3000
    };
    const tb_sound_spec spec = {.format = TB_SOUND_FORMAT_F32, .sample_rate = 8000, .channels = 1};
    const tb_sound_loop_kind kinds[] = {TB_SOUND_LOOP_FORWARD, TB_SOUND_LOOP_PING_PONG,
                                        TB_SOUND_LOOP_BACKWARD};
    static float samples[LENGTH];
    static float whole[2 * FRAMES];
    static float pieces[2 * FRAMES];
    for (size_t index = 0; index < LENGTH; index++)
    {
        samples[index] = sinf((float)index * 0.07f) * 0.3f;
    }
    for (size_t kind = 0; kind < TB_TEST_COUNT_OF(kinds); kind++)
    {
        const tb_sound_loop loop = {.start = 100, .end = 600, .play_count = 3, .kind = kinds[kind]};
        tb_sound *sound = NULL;
        TB_TEST_CONTEXT("kind %zu", kind);
        TB_TEST_REQUIRE_UINT(tb_sound_create_copy(&spec, samples, sizeof(samples), NULL, &sound),
                             ==, TB_SOUND_OK);
        TB_TEST_REQUIRE_UINT(tb_sound_add_loop(sound, &loop), ==, TB_SOUND_OK);
        for (int pass = 0; pass < 2; pass++)
        {
            float *const output = pass == 0 ? whole : pieces;
            tb_mixer *const mixer = tb_mixer_create(&stereo, 3, NULL);
            tb_mixer_clip *clip = NULL;
            tb_mixer_play_desc desc = TB_MIXER_PLAY_INIT;
            TB_TEST_REQUIRE_UINT(tb_mixer_prepare_clip(mixer, sound, &clip), ==, TB_SOUND_OK);
            desc.loop = true;
            desc.pan = 0.25f;
            (void)tb_mixer_crossfade(mixer, TB_LITERAL(tb_mixer_voice){0}, clip, &desc, 333);
            desc.pitch = 1.37f;
            desc.start_frame = 451;
            (void)tb_mixer_play(mixer, clip, &desc);
            for (size_t done = 0; done < FRAMES;)
            {
                const size_t step = pass == 0 ? FRAMES : 1 + done % 7;
                const size_t left = FRAMES - done;
                tb_mixer_render(mixer, &output[2 * done], step < left ? step : left, 2);
                done += step < left ? step : left;
            }
            tb_mixer_destroy(mixer);
            TB_TEST_EXPECT(tb_mixer_clip_destroy(clip));
        }
        tb_sound_destroy(sound);
        TB_TEST_EXPECT_BYTES(whole, pieces, sizeof(whole));
    }
}
