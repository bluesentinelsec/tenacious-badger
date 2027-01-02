/* The audio facade over a device, with a backend of the test's own in place
 * of the platform's: no real device is opened and nothing is heard. The
 * facade opens the device at the device's own format, wires its mixer to
 * it and starts it; where the backend has no device, it runs silent and
 * says so, and its sounds end as time passes. */
#include "platform/shared/audio_device.h"

#include "badger/audio.h"
#include "badger/band.h"
#include "badger/memory.h"
#include "badger/str.h"

#include "badger/test.h"

#include <math.h>
#include <string.h>

#define FAKE_RATE 44100u
#define FAKE_CHANNELS 2u

typedef struct fake_backend
{
    tb_audio_device_result open_result;
    tb_audio_device *device; /* The stream's device, for the test to pull from. */
    char device_id[TB_AUDIO_DEVICE_ID_CAPACITY];
    size_t streams_closed;
    bool closed;
} fake_backend;

static void fake_close(void *native)
{
    fake_backend *const backend = (fake_backend *)native;
    backend->closed = true;
}

static void fake_info(void *native, tb_audio_system_info *info)
{
    (void)native;
    memcpy(info->backend, "fake", sizeof("fake"));
}

static size_t fake_list(void *native, tb_audio_device_info *devices, size_t capacity)
{
    (void)native;
    (void)devices;
    (void)capacity;
    return 0;
}

static tb_audio_device_result fake_open(void *native, tb_audio_device_request *request,
                                        tb_audio_device *device, void **opened,
                                        tb_audio_device_error *error)
{
    fake_backend *const backend = (fake_backend *)native;
    const tb_audio_device_latency latency = tb_audio_device_latency_of(64, 128, FAKE_RATE, 0.0);

    if (backend->open_result != TB_AUDIO_DEVICE_OK)
    {
        return tb_audio_device_fail(error, backend->open_result, "fake: no output device");
    }
    tb_audio_device_copy_name(backend->device_id, sizeof(backend->device_id), request->device_id,
                              tb_str_length(request->device_id));
    if (request->format.sample_rate == 0)
    {
        request->format.sample_rate = FAKE_RATE;
    }
    if (request->format.channels == 0)
    {
        request->format.channels = FAKE_CHANNELS;
    }
    tb_audio_device_set_latency(device, &latency);
    backend->device = device;
    *opened = backend;
    return TB_AUDIO_DEVICE_OK;
}

static void fake_close_stream(void *native, void *opened)
{
    fake_backend *const backend = (fake_backend *)native;
    (void)opened;
    backend->streams_closed++;
    backend->device = NULL;
}

static const tb_audio_system_ops fake_ops = {.close = fake_close,
                                             .info = fake_info,
                                             .list = fake_list,
                                             .open = fake_open,
                                             .close_stream = fake_close_stream};

/* A clip of one value, played on the facade's mixer by the mixer's own
 * functions: no file is needed to hear what a device is given. */
static tb_mixer_clip *play_tone(tb_audio *audio, float value, size_t frames, tb_mixer_voice *voice)
{
    tb_audio_format format = {0};
    tb_sound *sound = NULL;
    tb_mixer_clip *clip = NULL;
    const tb_mixer_play_desc desc = TB_MIXER_PLAY_INIT;

    tb_mixer_get_format(tb_audio_get_mixer(audio), &format);
    const tb_sound_spec spec = {
        .format = TB_SOUND_FORMAT_F32, .sample_rate = format.sample_rate, .channels = 1};
    TB_TEST_REQUIRE_UINT(tb_sound_create(&spec, frames, NULL, &sound), ==, TB_SOUND_OK);
    for (size_t frame = 0; frame < frames; frame++)
    {
        tb_sound_set_sample(sound, frame, 0, value);
    }
    TB_TEST_REQUIRE_UINT(tb_mixer_prepare_clip(tb_audio_get_mixer(audio), sound, &clip), ==,
                         TB_SOUND_OK);
    tb_sound_destroy(sound);
    *voice = tb_mixer_play(tb_audio_get_mixer(audio), clip, &desc);
    TB_TEST_REQUIRE(voice->serial != 0);
    return clip;
}

/* One call opens the device at the device's own format, makes a mixer of
 * that format, wires the one to the other and starts it: what the device
 * pulls is what the mixer plays. */
TB_TEST(audio_device, opens_the_device_wires_a_mixer_to_it_and_starts_it)
{
    fake_backend backend = TB_ZERO;
    tb_audio_system *const system = tb_audio_system_make(&fake_ops, &backend);
    const tb_audio_options options = {.device_id = "speakers", .system = system};
    tb_audio_report report = TB_ZERO;
    tb_audio *audio = NULL;
    tb_mixer_voice voice = {0};
    float buffer[8] = {0};

    TB_TEST_REQUIRE_UINT(tb_audio_open(&options, &audio, &report), ==, TB_AUDIO_OK);
    TB_TEST_EXPECT_UINT(report.output, ==, TB_AUDIO_OUTPUT_DEVICE);
    TB_TEST_EXPECT_UINT(report.format.sample_rate, ==, FAKE_RATE);
    TB_TEST_EXPECT_UINT(report.format.channels, ==, FAKE_CHANNELS);
    TB_TEST_EXPECT_STRING(report.backend, ==, "fake");
    TB_TEST_EXPECT_STRING(report.message, ==, "");
    TB_TEST_EXPECT_STRING(backend.device_id, ==, "speakers");
    TB_TEST_EXPECT_POINTER(tb_audio_get_system(audio), ==, system);
    TB_TEST_REQUIRE(tb_audio_get_device(audio) != NULL);
    TB_TEST_EXPECT_POINTER(tb_audio_get_device(audio), ==, backend.device);

    tb_mixer_clip *const clip = play_tone(audio, 0.25f, 3, &voice);
    /* The backend's thread, here the test, asks the device for frames. */
    tb_audio_device_render(backend.device, buffer, 4, FAKE_CHANNELS);
    TB_TEST_EXPECT_FLOAT(buffer[0], ==, 0.25f);
    TB_TEST_EXPECT_FLOAT(buffer[1], ==, 0.25f);
    TB_TEST_EXPECT_FLOAT(buffer[5], ==, 0.25f);
    TB_TEST_EXPECT_FLOAT(buffer[6], ==, 0.0f);
    /* An update with a device lets no time go by on its own. */
    tb_audio_update(audio, 1.0);
    /* A device's loss is told in the status. */
    tb_audio_device_report(backend.device, TB_AUDIO_DEVICE_EVENT_LOST, NULL);
    tb_audio_update(audio, 0.0);
    tb_audio_status status = TB_ZERO;
    tb_audio_get_status(audio, &status);
    TB_TEST_EXPECT(status.device_lost);
    tb_audio_device_report(backend.device, TB_AUDIO_DEVICE_EVENT_CHANGED, "Headphones");
    tb_audio_update(audio, 0.0);
    tb_audio_get_status(audio, &status);
    TB_TEST_EXPECT(!status.device_lost);

    tb_audio_close(audio);
    TB_TEST_EXPECT_UINT(backend.streams_closed, ==, 1);
    /* The system was the caller's: the facade did not close it. */
    TB_TEST_EXPECT(!backend.closed);
    tb_audio_system_close(system);
    TB_TEST_EXPECT(backend.closed);
    TB_TEST_EXPECT(tb_mixer_clip_destroy(clip));
}

/* A machine with no device is not a failure: the facade is silent, says so
 * and why, and a sound still ends when its time has passed, so that a game
 * that waits for one is not stuck. */
TB_TEST(audio_device, without_a_device_it_runs_silent_and_says_so)
{
    fake_backend backend = {.open_result = TB_AUDIO_DEVICE_UNAVAILABLE};
    tb_audio_system *const system = tb_audio_system_make(&fake_ops, &backend);
    const tb_audio_options options = {.format = {.sample_rate = 8000, .channels = 1},
                                      .system = system};
    tb_audio_report report = TB_ZERO;
    tb_audio_status status = TB_ZERO;
    tb_audio *audio = NULL;
    tb_mixer_voice voice = {0};

    TB_TEST_REQUIRE_UINT(tb_audio_open(&options, &audio, &report), ==, TB_AUDIO_OK);
    TB_TEST_EXPECT_UINT(report.output, ==, TB_AUDIO_OUTPUT_SILENT);
    TB_TEST_EXPECT_UINT(report.device_result, ==, TB_AUDIO_DEVICE_UNAVAILABLE);
    TB_TEST_EXPECT_STRING(report.message, ==, "silent: fake: no output device");
    TB_TEST_EXPECT_UINT(report.format.sample_rate, ==, 8000);
    TB_TEST_EXPECT_STRING(report.backend, ==, "");
    TB_TEST_EXPECT_POINTER(tb_audio_get_device(audio), ==, NULL);
    tb_audio_get_status(audio, &status);
    TB_TEST_EXPECT_UINT(status.output, ==, TB_AUDIO_OUTPUT_SILENT);

    /* Half a second of sound: still playing after a quarter, over after
     * three quarters. */
    tb_mixer_clip *const clip = play_tone(audio, 0.5f, 4000, &voice);
    tb_audio_update(audio, 0.25);
    TB_TEST_EXPECT(tb_mixer_voice_active(tb_audio_get_mixer(audio), voice));
    tb_audio_update(audio, 0.5);
    TB_TEST_EXPECT(!tb_mixer_voice_active(tb_audio_get_mixer(audio), voice));
    tb_audio_close(audio);
    tb_audio_system_close(system);
    TB_TEST_EXPECT(tb_mixer_clip_destroy(clip));
}

/* While a device is unplugged, what plays goes on unheard: a sound ends when it would have, and its
 * voice is free. A device that still asks for frames is not helped along, and neither is one that
 * has come back. */
TB_TEST(audio_device, sounds_go_on_while_the_device_is_lost)
{
    fake_backend backend = TB_ZERO;
    tb_audio_system *const system = tb_audio_system_make(&fake_ops, &backend);
    const tb_audio_options options = {.format = {.sample_rate = 8000, .channels = 1},
                                      .system = system};
    tb_audio *audio = NULL;
    tb_mixer_voice voice = {0};
    const tb_mixer_play_desc usual = TB_MIXER_PLAY_INIT;
    float heard[800] = {0};

    TB_TEST_REQUIRE_UINT(tb_audio_open(&options, &audio, NULL), ==, TB_AUDIO_OK);
    tb_mixer_clip *const clip = play_tone(audio, 0.5f, 4000, &voice);
    tb_mixer *const mixer = tb_audio_get_mixer(audio);
    tb_audio_device_render(backend.device, heard, 800, 1);
    TB_TEST_EXPECT_UINT(tb_mixer_frame(mixer), ==, 800);
    tb_audio_device_report(backend.device, TB_AUDIO_DEVICE_EVENT_LOST, NULL);
    /* The device asked since the last update, and may yet: nothing more goes by. */
    tb_audio_update(audio, 0.1);
    TB_TEST_EXPECT_UINT(tb_mixer_frame(mixer), ==, 800);
    tb_audio_update(audio, 0.1);
    TB_TEST_EXPECT_UINT(tb_mixer_frame(mixer), ==, 1600);
    TB_TEST_EXPECT(tb_mixer_voice_active(mixer, voice));
    tb_audio_update(audio, 0.4);
    TB_TEST_EXPECT(!tb_mixer_voice_active(mixer, voice));

    tb_audio_device_report(backend.device, TB_AUDIO_DEVICE_EVENT_CHANGED, "Headphones");
    tb_audio_update(audio, 0.5);
    TB_TEST_EXPECT_UINT(tb_mixer_frame(mixer), ==, 4800);
    (void)tb_mixer_play(mixer, clip, &usual);
    tb_audio_device_render(backend.device, heard, 800, 1);
    TB_TEST_EXPECT_FLOAT(heard[799], ==, 0.5f);
    tb_audio_close(audio);
    tb_audio_system_close(system);
    TB_TEST_EXPECT(tb_mixer_clip_destroy(clip));
}

/* Play a second through a device that asks for its blocks on time, while a game updates when it
 * can: after so many blocks, and then after so many, round and round. */
static void play_beside_a_game(const size_t *pauses, size_t pause_count, float *heard,
                               size_t blocks)
{
    fake_backend backend = TB_ZERO;
    tb_audio_system *const system = tb_audio_system_make(&fake_ops, &backend);
    const tb_audio_options options = {.format = {.sample_rate = 48000, .channels = 2},
                                      .system = system};
    const tb_band_options played = {.rate = 48000.0f};
    const tb_sequence_note note = {.at = tb_sequence_time(0, 1),
                                   .length = tb_sequence_time(1, 4),
                                   .note = 57.0f,
                                   .velocity = 0.8f};
    tb_audio *audio = NULL;
    tb_band *band = NULL;
    tb_mixer_voice voice = {0};
    tb_sequence *const piece = tb_sequence_create(NULL);

    TB_TEST_REQUIRE_UINT(tb_audio_open(&options, &audio, NULL), ==, TB_AUDIO_OK);
    TB_TEST_REQUIRE_UINT(tb_band_create(&played, &band), ==, TB_BAND_OK);
    TB_TEST_REQUIRE_UINT(tb_band_add(band, "lead", "nes-lead", NULL), ==, TB_BAND_OK);
    TB_TEST_REQUIRE_UINT(tb_sequence_add_track(piece, "lead", NULL), ==, TB_SEQUENCE_OK);
    TB_TEST_REQUIRE_UINT(tb_sequence_add_note(piece, 0, &note), ==, TB_SEQUENCE_OK);
    TB_TEST_REQUIRE_UINT(tb_band_play(band, piece), ==, TB_BAND_OK);
    TB_TEST_REQUIRE(tb_sequencer_loop(tb_band_sequencer(band), 0.0, 0.5));
    TB_TEST_REQUIRE_UINT(tb_audio_play_unit(audio, tb_band_render, band, NULL, NULL), ==,
                         TB_AUDIO_OK);
    tb_mixer_clip *const clip = play_tone(audio, 0.1f, 30000, &voice);
    size_t next = 0;
    size_t until = pauses[0];
    for (size_t block = 0; block < blocks; block++)
    {
        tb_audio_device_render(backend.device, heard + block * 2 * 256, 256, 2);
        if (--until == 0)
        {
            tb_audio_update(audio, (double)pauses[next] * 256.0 / 48000.0);
            next = (next + 1) % pause_count;
            until = pauses[next];
        }
    }
    tb_audio_close(audio);
    tb_audio_system_close(system);
    TB_TEST_EXPECT(tb_mixer_clip_destroy(clip));
    tb_band_destroy(band);
    tb_sequence_destroy(piece);
}

/* Music and sounds are on the device's clock: a game at 190 frames a second and one that drops from
 * there to two are heard alike, to the last bit. */
TB_TEST(audio_device, a_game_that_stutters_is_not_heard)
{
    enum
    {
        BLOCKS = 187
    };
    static const size_t steady[] = {1};
    static const size_t uneven[] = {3, 1, 40, 2, 7, 90, 1};
    static float smooth[BLOCKS * 2 * 256];
    static float rough[BLOCKS * 2 * 256];
    play_beside_a_game(steady, TB_TEST_COUNT_OF(steady), smooth, BLOCKS);
    play_beside_a_game(uneven, TB_TEST_COUNT_OF(uneven), rough, BLOCKS);
    TB_TEST_EXPECT_FLOAT(fabsf(smooth[2 * 256 * 40]), >, 0.0f);
    TB_TEST_EXPECT_BYTES(smooth, rough, sizeof(smooth));
}

/* A program that must have sound asks for a failure instead of silence. */
TB_TEST(audio_device, a_required_device_that_is_missing_fails_with_the_reason)
{
    fake_backend backend = {.open_result = TB_AUDIO_DEVICE_UNAVAILABLE};
    tb_audio_system *const system = tb_audio_system_make(&fake_ops, &backend);
    const tb_audio_options options = {.require_device = true, .system = system};
    tb_audio_report report = TB_ZERO;
    tb_audio *audio = NULL;

    TB_TEST_EXPECT_UINT(tb_audio_open(&options, &audio, &report), ==, TB_AUDIO_UNAVAILABLE);
    TB_TEST_EXPECT_POINTER(audio, ==, NULL);
    TB_TEST_EXPECT_UINT(report.device_result, ==, TB_AUDIO_DEVICE_UNAVAILABLE);
    TB_TEST_EXPECT_STRING(report.message, ==, "fake: no output device");
    TB_TEST_EXPECT(!backend.closed);
    tb_audio_system_close(system);
}
