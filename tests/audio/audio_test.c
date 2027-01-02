/* The audio facade, offline: no test here opens a device. Files are WAV
 * bytes the tests make in memory and hand out through the facade's own
 * escape hatch for where files come from, so each case also counts how
 * often a file was opened; the frames are pulled with tb_audio_render()
 * and compared with what was written. */
#include "badger/audio.h"
#include "badger/engine_settings.h"
#include "badger/fmt.h"
#include "badger/fs.h"
#include "badger/jobs.h"
#include "badger/memory.h"
#include "badger/str.h"
#include "badger/test.h"
#include "badger/vfs.h"
#include "badger/wav.h"

#include <math.h>
#include <string.h>

#define FILE_MOST 8
#define RATE 8000u

/* The files of a case, by name, as WAV bytes or as anything else. */
typedef struct test_file
{
    const char *name;
    tb_stream bytes; /* A buffer stream that holds the file. */
} test_file;

typedef struct test_files
{
    test_file files[FILE_MOST];
    size_t count;
    size_t opens;    /* Times any file was opened. */
    bool unseekable; /* Hand out streams that can only be read forward. */
} test_files;

static void files_add_bytes(test_files *files, const char *name, const void *bytes, size_t length)
{
    TB_TEST_REQUIRE(files->count < FILE_MOST);
    test_file *const file = &files->files[files->count];
    file->name = name;
    tb_stream_open_buffer(NULL, &file->bytes);
    TB_TEST_REQUIRE_UINT(tb_stream_write_all(&file->bytes, bytes, length), ==, TB_STREAM_OK);
    files->count++;
}

/* Add a WAV file of mono floats at RATE, with a loop when one is given. */
static void files_add_wav(test_files *files, const char *name, const float *values, size_t frames,
                          const tb_sound_loop *loop)
{
    const tb_sound_spec spec = {.format = TB_SOUND_FORMAT_F32, .sample_rate = RATE, .channels = 1};
    tb_sound *sound = NULL;

    TB_TEST_REQUIRE(files->count < FILE_MOST);
    test_file *const file = &files->files[files->count];
    TB_TEST_REQUIRE_UINT(
        tb_sound_create_copy(&spec, values, frames * sizeof(*values), NULL, &sound), ==,
        TB_SOUND_OK);
    if (loop != NULL)
    {
        TB_TEST_REQUIRE_UINT(tb_sound_add_loop(sound, loop), ==, TB_SOUND_OK);
    }
    file->name = name;
    tb_stream_open_buffer(NULL, &file->bytes);
    TB_TEST_REQUIRE_UINT(tb_wav_write(sound, &file->bytes, NULL), ==, TB_WAV_OK);
    tb_sound_destroy(sound);
    files->count++;
}

static void files_free(test_files *files)
{
    for (size_t index = 0; index < files->count; index++)
    {
        (void)tb_stream_close(&files->files[index].bytes);
    }
}

/* A stream that only reads forward, over another: what a compressed entry
 * of a package is to its reader. */
typedef struct forward_stream
{
    tb_stream inner;
} forward_stream;

static tb_stream_result forward_read(void *state, void *bytes, size_t capacity, size_t *transferred)
{
    forward_stream *const forward = (forward_stream *)state;
    return tb_stream_read(&forward->inner, bytes, capacity, transferred);
}

static tb_stream_result forward_release(void *state)
{
    forward_stream *const forward = (forward_stream *)state;
    (void)tb_stream_close(&forward->inner);
    tb_free(forward);
    return TB_STREAM_OK;
}

static const tb_stream_functions forward_functions = {.read_bytes = forward_read,
                                                      .release = forward_release};

static tb_audio_result files_open(void *context, const char *path, tb_stream *stream)
{
    test_files *const files = (test_files *)context;

    for (size_t index = 0; index < files->count; index++)
    {
        size_t length = 0;
        if (!tb_str_equal(files->files[index].name, path))
        {
            continue;
        }
        const unsigned char *const bytes =
            tb_stream_buffer_bytes(&files->files[index].bytes, &length);
        files->opens++;
        if (!files->unseekable)
        {
            tb_stream_open_memory(bytes, length, NULL, stream);
            return TB_AUDIO_OK;
        }
        forward_stream *const forward = (forward_stream *)tb_calloc(1, sizeof(*forward));
        tb_stream_open_memory(bytes, length, NULL, &forward->inner);
        *stream = TB_LITERAL(tb_stream){&forward_functions, forward};
        return TB_AUDIO_OK;
    }
    return TB_AUDIO_NOT_FOUND;
}

/* An offline facade in mono at the files' rate, reading from `files`. */
static tb_audio *open_offline(test_files *files, const tb_audio_options *more)
{
    tb_audio_options options = more != NULL ? *more : TB_LITERAL(tb_audio_options) TB_ZERO;
    options.no_smoothing = true; /* Changes are then exact from one frame to the next. */
    tb_audio *audio = NULL;

    options.offline = true;
    options.format = TB_LITERAL(tb_audio_format){.sample_rate = RATE, .channels = 1};
    options.open_file = files_open;
    options.open_context = files;
    TB_TEST_REQUIRE_UINT(tb_audio_open(&options, &audio, NULL), ==, TB_AUDIO_OK);
    return audio;
}

static void expect_frames(tb_audio *audio, const float *expected, size_t count)
{
    for (size_t index = 0; index < count; index++)
    {
        float sample = 0.0f;
        tb_audio_render(audio, &sample, 1);
        TB_TEST_CONTEXT("frame %zu", index);
        TB_TEST_EXPECT_FLOAT_NEAR(sample, expected[index], 1e-6);
    }
}

static const float ramp[] = {0.1f, 0.2f, 0.3f, 0.4f, 0.5f, 0.6f, 0.7f, 0.8f, 0.9f, 1.0f};

/* ---------------------------------------------------------------------------
 * Opening.
 * ------------------------------------------------------------------------- */

/* One call opens everything, and says what it opened; offline, there is no
 * device and no system, and the mixer is the caller's to reach. */
TB_TEST(audio, opens_offline_in_one_call_and_reports_what_it_opened)
{
    const tb_audio_options options = {.format = {.sample_rate = 22050, .channels = 2},
                                      .offline = true};
    tb_audio_report report = TB_ZERO;
    tb_audio_status status = TB_ZERO;
    tb_audio_error error = TB_ZERO;
    tb_audio_format format = {0};
    tb_audio *audio = NULL;

    TB_TEST_REQUIRE_UINT(tb_audio_open(&options, &audio, &report), ==, TB_AUDIO_OK);
    TB_TEST_REQUIRE(audio != NULL);
    TB_TEST_EXPECT_UINT(report.output, ==, TB_AUDIO_OUTPUT_OFFLINE);
    TB_TEST_EXPECT_UINT(report.format.sample_rate, ==, 22050);
    TB_TEST_EXPECT_UINT(report.format.channels, ==, 2);
    TB_TEST_EXPECT_UINT(report.voice_limit, ==, 64);
    TB_TEST_EXPECT_UINT(report.device_result, ==, TB_AUDIO_DEVICE_OK);
    TB_TEST_EXPECT_STRING(report.backend, ==, "");
    TB_TEST_EXPECT_STRING(report.message, ==, "");
    TB_TEST_EXPECT_POINTER(tb_audio_get_device(audio), ==, NULL);
    TB_TEST_EXPECT_POINTER(tb_audio_get_system(audio), ==, NULL);
    TB_TEST_REQUIRE(tb_audio_get_mixer(audio) != NULL);
    tb_mixer_get_format(tb_audio_get_mixer(audio), &format);
    TB_TEST_EXPECT_UINT(format.sample_rate, ==, 22050);
    tb_audio_get_status(audio, &status);
    TB_TEST_EXPECT_UINT(status.output, ==, TB_AUDIO_OUTPUT_OFFLINE);
    TB_TEST_EXPECT(!status.music_playing);
    TB_TEST_EXPECT_STRING(status.music_path, ==, "");
    tb_audio_get_error(audio, &error);
    TB_TEST_EXPECT_UINT(error.result, ==, TB_AUDIO_OK);
    /* WAV is read unless the caller says otherwise. */
    TB_TEST_REQUIRE_UINT(tb_audio_decoder_count(audio), ==, 1);
    TB_TEST_EXPECT_POINTER(tb_audio_decoder_at(audio, 0), ==, tb_audio_wav_decoder());
    tb_audio_close(audio);
    tb_audio_close(NULL);
}

/* With no format asked, a facade without a device mixes at 48000 in stereo. */
TB_TEST(audio, defaults_to_48000_in_stereo_without_a_device)
{
    const tb_audio_options options = {.voice_limit = 3, .offline = true};
    tb_audio_report report = TB_ZERO;
    tb_audio *audio = NULL;

    TB_TEST_REQUIRE_UINT(tb_audio_open(&options, &audio, &report), ==, TB_AUDIO_OK);
    TB_TEST_EXPECT_UINT(report.format.sample_rate, ==, 48000);
    TB_TEST_EXPECT_UINT(report.format.channels, ==, 2);
    TB_TEST_EXPECT_UINT(report.voice_limit, ==, 3);
    tb_audio_close(audio);
}

/* Options out of range are refused with a reason, and nothing is opened. */
TB_TEST(audio, refuses_options_out_of_range_and_says_why)
{
    tb_audio_options options = {.format = {.sample_rate = 100, .channels = 2}, .offline = true};
    tb_audio_report report = TB_ZERO;
    tb_audio *audio = NULL;

    TB_TEST_EXPECT_UINT(tb_audio_open(&options, &audio, &report), ==, TB_AUDIO_INVALID);
    TB_TEST_EXPECT_POINTER(audio, ==, NULL);
    TB_TEST_EXPECT(report.message[0] != '\0');
    options.format.sample_rate = 48000;
    options.format.channels = 9;
    TB_TEST_EXPECT_UINT(tb_audio_open(&options, &audio, NULL), ==, TB_AUDIO_INVALID);
    options.format.channels = 2;
    options.music_buffer_seconds = -1.0;
    TB_TEST_EXPECT_UINT(tb_audio_open(&options, &audio, NULL), ==, TB_AUDIO_INVALID);
    TB_TEST_EXPECT_POINTER(audio, ==, NULL);
    TB_TEST_EXPECT_STRING(tb_audio_result_name(TB_AUDIO_BUSY), ==, "busy");
    TB_TEST_EXPECT_STRING(tb_audio_result_name(TB_AUDIO_UNAVAILABLE), ==, "unavailable");
    TB_TEST_EXPECT_STRING(tb_audio_result_name((tb_audio_result)99), ==, "unknown result");
    TB_TEST_EXPECT_STRING(tb_audio_output_name(TB_AUDIO_OUTPUT_SILENT), ==, "silent");
    TB_TEST_EXPECT_STRING(tb_audio_output_name((tb_audio_output)99), ==, "unknown");
}

/* ---------------------------------------------------------------------------
 * Sounds.
 * ------------------------------------------------------------------------- */

/* The productivity target: a sound file plays in one call. The second play
 * of a path reads nothing, because the first decoded it into the cache. */
TB_TEST(audio, plays_a_file_in_one_call_and_decodes_it_once)
{
    test_files files = TB_ZERO;
    tb_audio_status status = TB_ZERO;
    tb_mixer_voice voice = {0};

    files_add_wav(&files, "sounds/beep.wav", ramp, 4, NULL);
    tb_audio *const audio = open_offline(&files, NULL);
    TB_TEST_REQUIRE_UINT(tb_audio_play(audio, "sounds/beep.wav", NULL, &voice), ==, TB_AUDIO_OK);
    TB_TEST_EXPECT(voice.serial != 0);
    TB_TEST_EXPECT(tb_mixer_voice_active(tb_audio_get_mixer(audio), voice));
    expect_frames(audio, TB_TEMPORARY_ARRAY(float, 0.1f, 0.2f, 0.3f, 0.4f, 0.0f), 5);
    TB_TEST_EXPECT(!tb_mixer_voice_active(tb_audio_get_mixer(audio), voice));
    TB_TEST_EXPECT_UINT(files.opens, ==, 1);
    /* Again, and twice at once: no file is opened. */
    TB_TEST_REQUIRE_UINT(tb_audio_play(audio, "sounds/beep.wav", NULL, NULL), ==, TB_AUDIO_OK);
    TB_TEST_REQUIRE_UINT(tb_audio_play(audio, "sounds/beep.wav", NULL, NULL), ==, TB_AUDIO_OK);
    expect_frames(audio, TB_TEMPORARY_ARRAY(float, 0.2f, 0.4f, 0.6f, 0.8f, 0.0f), 5);
    TB_TEST_EXPECT_UINT(files.opens, ==, 1);
    tb_audio_get_status(audio, &status);
    TB_TEST_EXPECT_UINT(status.cached_sounds, ==, 1);
    TB_TEST_EXPECT(status.cached_bytes >= 4 * sizeof(float));
    tb_audio_close(audio);
    files_free(&files);
}

/* A failure says what failed and why, and plays nothing: a missing file, a
 * damaged one, and one no decoder reads are told apart. */
TB_TEST(audio, a_file_that_cannot_be_played_says_why)
{
    test_files files = TB_ZERO;
    tb_audio_error error = TB_ZERO;
    tb_mixer_voice voice = {.slot = 9, .serial = 9};
    size_t length = 0;

    files_add_wav(&files, "whole.wav", ramp, 10, NULL);
    const unsigned char *const whole = tb_stream_buffer_bytes(&files.files[0].bytes, &length);
    files_add_bytes(&files, "cut.wav", whole, 30);
    files_add_bytes(&files, "notes.txt", "not a sound at all", 18);
    tb_audio *const audio = open_offline(&files, NULL);

    TB_TEST_EXPECT_UINT(tb_audio_play(audio, "absent.wav", NULL, &voice), ==, TB_AUDIO_NOT_FOUND);
    TB_TEST_EXPECT_UINT(voice.serial, ==, 0);
    tb_audio_get_error(audio, &error);
    TB_TEST_EXPECT_UINT(error.result, ==, TB_AUDIO_NOT_FOUND);
    TB_TEST_EXPECT(tb_str_starts_with(error.message, "absent.wav: "));

    TB_TEST_EXPECT_UINT(tb_audio_play(audio, "cut.wav", NULL, NULL), ==, TB_AUDIO_MALFORMED);
    tb_audio_get_error(audio, &error);
    TB_TEST_EXPECT(tb_str_starts_with(error.message, "cut.wav: "));

    TB_TEST_EXPECT_UINT(tb_audio_play(audio, "notes.txt", NULL, NULL), ==, TB_AUDIO_UNSUPPORTED);
    tb_audio_get_error(audio, &error);
    TB_TEST_EXPECT_STRING(error.message, ==, "notes.txt: no decoder reads this format");

    TB_TEST_EXPECT_UINT(tb_audio_play(audio, "", NULL, NULL), ==, TB_AUDIO_INVALID);
    TB_TEST_EXPECT_UINT(tb_audio_play(audio, NULL, NULL, NULL), ==, TB_AUDIO_INVALID);
    tb_audio_play_options options = TB_AUDIO_PLAY_INIT;
    options.gain = 2.0f;
    TB_TEST_EXPECT_UINT(tb_audio_play(audio, "whole.wav", &options, NULL), ==, TB_AUDIO_INVALID);
    TB_TEST_EXPECT_UINT(tb_audio_preload(audio, "absent.wav"), ==, TB_AUDIO_NOT_FOUND);
    /* Nothing was played by any of it. */
    expect_frames(audio, TB_TEMPORARY_ARRAY(float, 0.0f, 0.0f), 2);
    tb_audio_close(audio);
    files_free(&files);
}

/* The cache is bounded: past its bytes, the sound played longest ago that
 * no voice plays is let go, and is decoded again when it is next played. */
TB_TEST(audio, the_cache_lets_go_of_what_was_played_longest_ago)
{
    test_files files = TB_ZERO;
    /* Each sound is 10 frames of mono floats: room for two of them. */
    const tb_audio_options options = {.cache_bytes = 2 * 11 * sizeof(float)};
    tb_audio_status status = TB_ZERO;
    float silence[16] = {0};

    files_add_wav(&files, "a.wav", ramp, 10, NULL);
    files_add_wav(&files, "b.wav", ramp, 10, NULL);
    files_add_wav(&files, "c.wav", ramp, 10, NULL);
    tb_audio *const audio = open_offline(&files, &options);
    TB_TEST_REQUIRE_UINT(tb_audio_play(audio, "a.wav", NULL, NULL), ==, TB_AUDIO_OK);
    TB_TEST_REQUIRE_UINT(tb_audio_play(audio, "b.wav", NULL, NULL), ==, TB_AUDIO_OK);
    tb_audio_render(audio, silence, 16);
    /* `a` is played again, so `b` is now the one played longest ago. */
    TB_TEST_REQUIRE_UINT(tb_audio_play(audio, "a.wav", NULL, NULL), ==, TB_AUDIO_OK);
    TB_TEST_REQUIRE_UINT(tb_audio_play(audio, "c.wav", NULL, NULL), ==, TB_AUDIO_OK);
    tb_audio_get_status(audio, &status);
    TB_TEST_EXPECT_UINT(status.cached_sounds, ==, 2);
    TB_TEST_EXPECT_UINT(files.opens, ==, 3);
    tb_audio_render(audio, silence, 16);
    TB_TEST_REQUIRE_UINT(tb_audio_play(audio, "a.wav", NULL, NULL), ==, TB_AUDIO_OK);
    TB_TEST_EXPECT_UINT(files.opens, ==, 3);
    TB_TEST_REQUIRE_UINT(tb_audio_play(audio, "b.wav", NULL, NULL), ==, TB_AUDIO_OK);
    TB_TEST_EXPECT_UINT(files.opens, ==, 4);
    /* A sound that is playing is never let go, whatever the bound: here
     * all three play, and the cache waits for a voice to end. */
    TB_TEST_REQUIRE_UINT(tb_audio_play(audio, "c.wav", NULL, NULL), ==, TB_AUDIO_OK);
    tb_audio_render(audio, silence, 16);
    tb_audio_update(audio, 0.0);
    tb_audio_get_status(audio, &status);
    TB_TEST_EXPECT_UINT(status.cached_sounds, ==, 2);
    tb_audio_close(audio);
    files_free(&files);
}

/* The cache is an option: without it, a sound is decoded for each play and
 * released when its voice ends; and a sound is preloaded or let go by hand. */
TB_TEST(audio, the_cache_is_turned_off_preloaded_and_emptied_by_hand)
{
    test_files files = TB_ZERO;
    const tb_audio_options uncached = {.no_cache = true};
    tb_audio_status status = TB_ZERO;
    float silence[16] = {0};

    files_add_wav(&files, "a.wav", ramp, 10, NULL);
    tb_audio *audio = open_offline(&files, &uncached);
    TB_TEST_REQUIRE_UINT(tb_audio_play(audio, "a.wav", NULL, NULL), ==, TB_AUDIO_OK);
    TB_TEST_REQUIRE_UINT(tb_audio_play(audio, "a.wav", NULL, NULL), ==, TB_AUDIO_OK);
    TB_TEST_EXPECT_UINT(files.opens, ==, 2);
    tb_audio_get_status(audio, &status);
    TB_TEST_EXPECT_UINT(status.cached_sounds, ==, 0);
    expect_frames(audio, TB_TEMPORARY_ARRAY(float, 0.2f, 0.4f), 2);
    tb_audio_render(audio, silence, 16);
    tb_audio_update(audio, 0.0);
    tb_audio_close(audio);

    files.opens = 0;
    audio = open_offline(&files, NULL);
    TB_TEST_REQUIRE_UINT(tb_audio_preload(audio, "a.wav"), ==, TB_AUDIO_OK);
    TB_TEST_EXPECT_UINT(files.opens, ==, 1);
    TB_TEST_REQUIRE_UINT(tb_audio_play(audio, "a.wav", NULL, NULL), ==, TB_AUDIO_OK);
    TB_TEST_EXPECT_UINT(files.opens, ==, 1);
    /* Let go while it plays: it plays to its end, and is read again after. */
    TB_TEST_EXPECT_UINT(tb_audio_unload(audio, "a.wav"), ==, 1);
    TB_TEST_EXPECT_UINT(tb_audio_unload(audio, "a.wav"), ==, 0);
    tb_audio_get_status(audio, &status);
    TB_TEST_EXPECT_UINT(status.cached_sounds, ==, 0);
    expect_frames(audio, TB_TEMPORARY_ARRAY(float, 0.1f, 0.2f, 0.3f), 3);
    TB_TEST_REQUIRE_UINT(tb_audio_preload(audio, "a.wav"), ==, TB_AUDIO_OK);
    TB_TEST_EXPECT_UINT(files.opens, ==, 2);
    TB_TEST_EXPECT_UINT(tb_audio_unload(audio, NULL), ==, 1);
    tb_audio_close(audio);
    files_free(&files);
}

/* A sound is played on the bus of what it is, so each category follows its
 * own volume; and the handle is the mixer's own, for the mixer's functions. */
TB_TEST(audio, a_category_is_a_bus_of_the_mixer_and_the_handle_is_the_mixers)
{
    test_files files = TB_ZERO;
    tb_audio_play_options options = TB_AUDIO_PLAY_INIT;
    tb_mixer_voice voice = {0};

    TB_TEST_EXPECT_UINT(tb_audio_bus(TB_AUDIO_EFFECT), ==, TB_MIXER_EFFECTS);
    TB_TEST_EXPECT_UINT(tb_audio_bus(TB_AUDIO_MUSIC), ==, TB_MIXER_MUSIC);
    TB_TEST_EXPECT_UINT(tb_audio_bus(TB_AUDIO_VOICE), ==, TB_MIXER_VOICE);
    TB_TEST_EXPECT_UINT(tb_audio_bus(TB_AUDIO_INTERFACE), ==, TB_MIXER_INTERFACE);
    TB_TEST_EXPECT_UINT(tb_audio_bus(TB_AUDIO_AMBIENCE), ==, TB_MIXER_AMBIENT);

    files_add_wav(&files, "line.wav", ramp, 10, NULL);
    tb_audio *const audio = open_offline(&files, NULL);
    tb_mixer *const mixer = tb_audio_get_mixer(audio);
    tb_mixer_set_volume(mixer, tb_audio_bus(TB_AUDIO_VOICE), 0.5f);
    options.category = TB_AUDIO_VOICE;
    TB_TEST_REQUIRE_UINT(tb_audio_play(audio, "line.wav", &options, &voice), ==, TB_AUDIO_OK);
    TB_TEST_REQUIRE_UINT(tb_audio_play(audio, "line.wav", NULL, NULL), ==, TB_AUDIO_OK);
    /* The speech at half its level, and the effect at its own. */
    expect_frames(audio, TB_TEMPORARY_ARRAY(float, 0.15f, 0.3f), 2);
    /* Dropping down for one thing: the mixer holds the speech. */
    TB_TEST_EXPECT(tb_mixer_pause(mixer, voice, true));
    expect_frames(audio, TB_TEMPORARY_ARRAY(float, 0.3f, 0.4f), 2);
    tb_audio_close(audio);
    files_free(&files);
}

/* An offline facade in stereo, for sounds that have a side. */
static tb_audio *open_stereo(test_files *files, size_t voices)
{
    const tb_audio_options options = {.format = {.sample_rate = RATE, .channels = 2},
                                      .voice_limit = voices,
                                      .offline = true,
                                      .open_file = files_open,
                                      .open_context = files,
                                      .no_smoothing = true};
    tb_audio *audio = NULL;
    TB_TEST_REQUIRE_UINT(tb_audio_open(&options, &audio, NULL), ==, TB_AUDIO_OK);
    return audio;
}

/* A sound stays where its source is, as it moves and as its listener does, until it ends. */
TB_TEST(audio, a_sound_in_a_place_is_heard_from_there)
{
    test_files files = TB_ZERO;
    const float ones[] = {1, 1, 1, 1, 1, 1, 1, 1};
    tb_audio_play_options options = TB_AUDIO_PLAY_INIT;
    tb_spatial_source source = TB_SPATIAL_SOURCE_INIT;
    tb_spatial_listener listener = TB_SPATIAL_LISTENER_INIT;
    tb_mixer_voice voice = {0};
    float frame[2] = {0};

    files_add_wav(&files, "torch.wav", ones, 8, NULL);
    tb_audio *const audio = open_stereo(&files, 4);
    options.loop = true;
    source.curve = TB_SPATIAL_LINEAR;
    source.far_distance = 11.0f;
    source.position = TB_LITERAL(tb_vec3){-6.0f, 0.0f, 0.0f};
    TB_TEST_REQUIRE_UINT(tb_audio_play_at(audio, "torch.wav", &options, &source, &voice), ==,
                         TB_AUDIO_OK);
    tb_audio_render(audio, frame, 1);
    TB_TEST_EXPECT_FLOAT_NEAR(frame[0], 0.5f, 1e-5);
    TB_TEST_EXPECT_FLOAT_NEAR(frame[1], 0.0f, 1e-5);
    source.position = TB_LITERAL(tb_vec3){8.5f, 0.0f, 0.0f};
    TB_TEST_EXPECT_UINT(tb_audio_move(audio, voice, &source), ==, TB_AUDIO_OK);
    tb_audio_update(audio, 0.0);
    tb_audio_render(audio, frame, 1);
    TB_TEST_EXPECT_FLOAT_NEAR(frame[0], 0.0f, 1e-5);
    TB_TEST_EXPECT_FLOAT_NEAR(frame[1], 0.25f, 1e-5);
    /* The one who hears goes past it. */
    listener.position = TB_LITERAL(tb_vec3){14.5f, 0.0f, 0.0f};
    TB_TEST_EXPECT_UINT(tb_audio_set_listener(audio, &listener), ==, TB_AUDIO_OK);
    tb_audio_update(audio, 0.0);
    tb_audio_render(audio, frame, 1);
    TB_TEST_EXPECT_FLOAT_NEAR(frame[0], 0.5f, 1e-5);
    TB_TEST_EXPECT_FLOAT_NEAR(frame[1], 0.0f, 1e-5);
    /* What is wrong is told, and nothing moves. */
    source.near_distance = -1.0f;
    TB_TEST_EXPECT_UINT(tb_audio_move(audio, voice, &source), ==, TB_AUDIO_INVALID);
    TB_TEST_EXPECT_UINT(tb_audio_play_at(audio, "torch.wav", NULL, &source, NULL), ==,
                        TB_AUDIO_INVALID);
    listener.up = listener.forward;
    TB_TEST_EXPECT_UINT(tb_audio_set_listener(audio, &listener), ==, TB_AUDIO_INVALID);
    TB_TEST_EXPECT_UINT(tb_audio_stop(audio, voice, 0.0), ==, TB_AUDIO_OK);
    tb_audio_render(audio, frame, 1);
    TB_TEST_EXPECT_FLOAT(frame[0], ==, 0.0f);
    tb_audio_update(audio, 0.0);
    source.near_distance = 1.0f;
    TB_TEST_EXPECT_UINT(tb_audio_move(audio, voice, &source), ==, TB_AUDIO_INVALID);
    /* A sound of no place that takes the slot is not moved by what was there. */
    TB_TEST_REQUIRE_UINT(tb_audio_play(audio, "torch.wav", NULL, NULL), ==, TB_AUDIO_OK);
    tb_audio_update(audio, 0.0);
    tb_audio_render(audio, frame, 1);
    TB_TEST_EXPECT_FLOAT(frame[0], ==, 1.0f);
    tb_audio_close(audio);
    files_free(&files);
}

/* Music and what matters keep their voices, however many sounds are played at once. */
TB_TEST(audio, music_and_what_matters_outlast_a_crowd_of_sounds)
{
    test_files files = TB_ZERO;
    tb_audio_play_options options = TB_AUDIO_PLAY_INIT;
    tb_mixer_voice speech = {0};
    tb_mixer_voice first = {0};

    files_add_wav(&files, "line.wav", ramp, 10, NULL);
    tb_audio *const audio = open_stereo(&files, 4);
    tb_mixer *const mixer = tb_audio_get_mixer(audio);
    options.loop = true;
    TB_TEST_REQUIRE_UINT(tb_audio_play_music(audio, "line.wav", NULL), ==, TB_AUDIO_OK);
    options.priority = 10;
    TB_TEST_REQUIRE_UINT(tb_audio_play(audio, "line.wav", &options, &speech), ==, TB_AUDIO_OK);
    options.priority = 0;
    TB_TEST_REQUIRE_UINT(tb_audio_play(audio, "line.wav", &options, &first), ==, TB_AUDIO_OK);
    for (int shot = 0; shot < 20; shot++)
    {
        TB_TEST_REQUIRE_UINT(tb_audio_play(audio, "line.wav", &options, NULL), ==, TB_AUDIO_OK);
    }
    TB_TEST_EXPECT(tb_mixer_voice_active(mixer, tb_audio_music_voice(audio)));
    TB_TEST_EXPECT(tb_mixer_voice_active(mixer, speech));
    TB_TEST_EXPECT(!tb_mixer_voice_active(mixer, first));
    options.priority = -5;
    TB_TEST_EXPECT_UINT(tb_audio_play(audio, "line.wav", &options, NULL), ==, TB_AUDIO_BUSY);
    tb_audio_close(audio);
    files_free(&files);
}

/* A pause is a few milliseconds down and up, unless it is told to be a cut. */
TB_TEST(audio, a_pause_does_not_click)
{
    test_files files = TB_ZERO;
    const float ones[] = {1, 1, 1, 1, 1, 1, 1, 1};
    const tb_audio_options options = {.format = {.sample_rate = RATE, .channels = 1},
                                      .offline = true,
                                      .open_file = files_open,
                                      .open_context = &files};
    tb_audio_play_options looped = TB_AUDIO_PLAY_INIT;
    tb_audio *audio = NULL;
    float last = 1.0f;

    files_add_wav(&files, "hum.wav", ones, 8, NULL);
    TB_TEST_REQUIRE_UINT(tb_audio_open(&options, &audio, NULL), ==, TB_AUDIO_OK);
    looped.loop = true;
    TB_TEST_REQUIRE_UINT(tb_audio_play(audio, "hum.wav", &looped, NULL), ==, TB_AUDIO_OK);
    tb_audio_render(audio, &last, 1);
    for (size_t frame = 0; frame < 400; frame++)
    {
        float sample = 0.0f;
        if (frame % 200 == 0)
        {
            tb_audio_set_paused(audio, frame == 0);
        }
        tb_audio_render(audio, &sample, 1);
        TB_TEST_EXPECT_FLOAT(fabsf(sample - last), <=, 0.03f);
        last = sample;
        if (frame == 199)
        {
            TB_TEST_EXPECT_FLOAT(sample, ==, 0.0f);
        }
    }
    TB_TEST_EXPECT_FLOAT(last, ==, 1.0f);
    tb_audio_close(audio);
    files_free(&files);
}

/* A sound fades in, changes its gain over a time, and stops after a fade,
 * with times in seconds. */
TB_TEST(audio, sounds_fade_in_change_and_stop_over_seconds)
{
    test_files files = TB_ZERO;
    const float ones[] = {1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1};
    tb_audio_play_options options = TB_AUDIO_PLAY_INIT;
    tb_mixer_voice voice = {0};

    files_add_wav(&files, "tone.wav", ones, 20, NULL);
    tb_audio *const audio = open_offline(&files, NULL);
    options.fade_in_seconds = 4.0 / RATE;
    options.loop = true;
    TB_TEST_REQUIRE_UINT(tb_audio_play(audio, "tone.wav", &options, &voice), ==, TB_AUDIO_OK);
    expect_frames(audio, TB_TEMPORARY_ARRAY(float, 0.25f, 0.5f, 0.75f, 1.0f, 1.0f), 5);
    TB_TEST_EXPECT_UINT(tb_audio_fade(audio, voice, 0.5f, 2.0 / RATE), ==, TB_AUDIO_OK);
    expect_frames(audio, TB_TEMPORARY_ARRAY(float, 0.75f, 0.5f, 0.5f), 3);
    TB_TEST_EXPECT_UINT(tb_audio_fade(audio, voice, 2.0f, 0.0), ==, TB_AUDIO_INVALID);
    TB_TEST_EXPECT_UINT(tb_audio_stop(audio, voice, -1.0), ==, TB_AUDIO_INVALID);
    TB_TEST_EXPECT_UINT(tb_audio_stop(audio, voice, 2.0 / RATE), ==, TB_AUDIO_OK);
    expect_frames(audio, TB_TEMPORARY_ARRAY(float, 0.25f, 0.0f, 0.0f), 3);
    /* It has ended: there is nothing left to stop. */
    TB_TEST_EXPECT_UINT(tb_audio_stop(audio, voice, 0.0), ==, TB_AUDIO_INVALID);
    tb_audio_close(audio);
    files_free(&files);
}

/* ---------------------------------------------------------------------------
 * Volumes and pausing.
 * ------------------------------------------------------------------------- */

/* The settings' volumes are followed at each update without the caller
 * applying them, until the caller says to follow none. */
TB_TEST(audio, follows_the_settings_volumes_each_update_until_told_not_to)
{
    test_files files = TB_ZERO;
    tb_settings *const settings = tb_settings_create();
    tb_engine_settings engine = TB_ZERO;
    const float ones[] = {1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1};
    tb_audio_play_options options = TB_AUDIO_PLAY_INIT;

    tb_engine_settings_add(settings, NULL, &engine);
    files_add_wav(&files, "tone.wav", ones, 12, NULL);
    const tb_audio_options with_settings = {.settings = &engine};
    tb_audio *const audio = open_offline(&files, &with_settings);
    options.loop = true;
    TB_TEST_REQUIRE_UINT(tb_audio_play(audio, "tone.wav", &options, NULL), ==, TB_AUDIO_OK);
    TB_TEST_REQUIRE_UINT(tb_setting_set_number(engine.audio.master_volume, 1.0), ==, TB_SETTING_OK);
    TB_TEST_REQUIRE_UINT(tb_setting_set_number(engine.audio.effects_volume, 0.5), ==,
                         TB_SETTING_OK);
    tb_audio_update(audio, 0.0);
    expect_frames(audio, TB_TEMPORARY_ARRAY(float, 0.5f), 1);
    TB_TEST_REQUIRE_UINT(tb_setting_set_number(engine.audio.effects_volume, 0.25), ==,
                         TB_SETTING_OK);
    tb_audio_update(audio, 0.0);
    expect_frames(audio, TB_TEMPORARY_ARRAY(float, 0.25f), 1);
    /* Out of focus, with the setting that mutes it. */
    TB_TEST_REQUIRE_UINT(tb_setting_set_boolean(engine.audio.mute_when_unfocused, true), ==,
                         TB_SETTING_OK);
    tb_audio_set_focused(audio, false);
    tb_audio_update(audio, 0.0);
    expect_frames(audio, TB_TEMPORARY_ARRAY(float, 0.0f), 1);
    tb_audio_set_focused(audio, true);
    tb_audio_update(audio, 0.0);
    expect_frames(audio, TB_TEMPORARY_ARRAY(float, 0.25f), 1);
    /* Following none, the volumes are the caller's again. */
    tb_audio_follow_settings(audio, NULL);
    tb_mixer_set_volume(tb_audio_get_mixer(audio), TB_MIXER_EFFECTS, 1.0f);
    tb_audio_update(audio, 0.0);
    expect_frames(audio, TB_TEMPORARY_ARRAY(float, 1.0f), 1);
    tb_audio_close(audio);
    tb_settings_destroy(settings);
    files_free(&files);
}

/* What a player chose in one run is heard in the next: the volumes are settings, in the player's
 * file, and a facade that follows them asks for nothing else. */
TB_TEST(audio, a_players_volumes_are_kept_from_one_run_to_the_next)
{
    test_files files = TB_ZERO;
    char path[600] = {0};
    char directory[512] = {0};
    const float ones[] = {1, 1, 1, 1};
    tb_audio_play_options options = TB_AUDIO_PLAY_INIT;

    options.loop = true;
    files_add_wav(&files, "tone.wav", ones, 4, NULL);
    TB_TEST_REQUIRE_UINT(
        tb_fs_temp_directory(TB_LITERAL(tb_path_view){NULL, 0}, directory, sizeof(directory)), ==,
        TB_FS_OK);
    (void)tb_fmt_buffer(path, sizeof(path), "%s/settings.cfg", directory);
    for (size_t run = 0; run < 2; run++)
    {
        tb_settings *const settings = tb_settings_create();
        tb_engine_settings engine = TB_ZERO;
        tb_engine_settings_add(settings, NULL, &engine);
        if (run == 1)
        {
            TB_TEST_REQUIRE_UINT(tb_settings_load_file(settings, TB_SETTING_LAYER_PLAYER_FILE,
                                                       tb_path_from_string(path), NULL, NULL),
                                 ==, TB_FS_OK);
        }
        const tb_audio_options with_settings = {.settings = &engine};
        tb_audio *const audio = open_offline(&files, &with_settings);
        if (run == 0)
        {
            TB_TEST_REQUIRE_UINT(tb_setting_set_number(engine.audio.master_volume, 0.5), ==,
                                 TB_SETTING_OK);
            TB_TEST_REQUIRE_UINT(tb_setting_set_number(engine.audio.effects_volume, 0.5), ==,
                                 TB_SETTING_OK);
            TB_TEST_REQUIRE_UINT(tb_settings_save_file(settings, tb_path_from_string(path)), ==,
                                 TB_FS_OK);
        }
        TB_TEST_REQUIRE_UINT(tb_audio_play(audio, "tone.wav", &options, NULL), ==, TB_AUDIO_OK);
        tb_audio_update(audio, 0.0);
        expect_frames(audio, TB_TEMPORARY_ARRAY(float, 0.25f), 1);
        tb_audio_close(audio);
        tb_settings_destroy(settings);
    }
    TB_TEST_EXPECT_UINT(tb_fs_remove(tb_path_from_string(path)), ==, TB_FS_OK);
    TB_TEST_EXPECT_UINT(tb_fs_remove(tb_path_from_string(directory)), ==, TB_FS_OK);
    files_free(&files);
}

/* A game's pause holds its effects where they are and leaves the
 * interface's sounds playing; which categories it holds is an option. */
TB_TEST(audio, a_pause_holds_everything_but_the_interface)
{
    test_files files = TB_ZERO;
    tb_audio_play_options options = TB_AUDIO_PLAY_INIT;
    tb_audio_status status = TB_ZERO;

    files_add_wav(&files, "step.wav", ramp, 10, NULL);
    tb_audio *audio = open_offline(&files, NULL);
    TB_TEST_REQUIRE_UINT(tb_audio_play(audio, "step.wav", NULL, NULL), ==, TB_AUDIO_OK);
    expect_frames(audio, TB_TEMPORARY_ARRAY(float, 0.1f), 1);
    tb_audio_set_paused(audio, true);
    tb_audio_get_status(audio, &status);
    TB_TEST_EXPECT(status.paused);
    options.category = TB_AUDIO_INTERFACE;
    TB_TEST_REQUIRE_UINT(tb_audio_play(audio, "step.wav", &options, NULL), ==, TB_AUDIO_OK);
    /* Only the menu's sound is heard. */
    expect_frames(audio, TB_TEMPORARY_ARRAY(float, 0.1f, 0.2f), 2);
    tb_audio_set_paused(audio, false);
    /* The effect goes on from its second frame, beside the menu's third. */
    expect_frames(audio, TB_TEMPORARY_ARRAY(float, 0.2f + 0.3f, 0.3f + 0.4f), 2);
    tb_audio_close(audio);

    /* Holding the interface alone, as an option. */
    const tb_audio_options only_interface = {.pause_categories =
                                                 TB_AUDIO_CATEGORY_BIT(TB_AUDIO_INTERFACE)};
    audio = open_offline(&files, &only_interface);
    TB_TEST_REQUIRE_UINT(tb_audio_play(audio, "step.wav", NULL, NULL), ==, TB_AUDIO_OK);
    TB_TEST_REQUIRE_UINT(tb_audio_play(audio, "step.wav", &options, NULL), ==, TB_AUDIO_OK);
    tb_audio_set_paused(audio, true);
    expect_frames(audio, TB_TEMPORARY_ARRAY(float, 0.1f, 0.2f), 2);
    tb_audio_close(audio);
    files_free(&files);
}

/* ---------------------------------------------------------------------------
 * Music.
 * ------------------------------------------------------------------------- */

/* Pull frames a few at a time with an update between, as a device and a
 * game's frames interleave. */
static void expect_music(tb_audio *audio, const float *expected, size_t count)
{
    for (size_t index = 0; index < count; index++)
    {
        float sample = 0.0f;
        tb_audio_update(audio, 0.0);
        tb_audio_render(audio, &sample, 1);
        TB_TEST_CONTEXT("frame %zu", index);
        TB_TEST_EXPECT_FLOAT_NEAR(sample, expected[index], 1e-6);
    }
}

/* Music is one current track, read from its file a part at a time and
 * repeated whole: the file is opened once, and never decoded whole. */
TB_TEST(audio, music_is_streamed_from_its_file_and_repeats)
{
    test_files files = TB_ZERO;
    tb_audio_status status = TB_ZERO;

    files_add_wav(&files, "music/theme.wav", ramp, 4, NULL);
    tb_audio *const audio = open_offline(&files, NULL);
    TB_TEST_REQUIRE_UINT(tb_audio_play_music(audio, "music/theme.wav", NULL), ==, TB_AUDIO_OK);
    tb_audio_get_status(audio, &status);
    TB_TEST_EXPECT(status.music_playing);
    TB_TEST_EXPECT(status.music_streamed);
    TB_TEST_EXPECT_STRING(status.music_path, ==, "music/theme.wav");
    TB_TEST_EXPECT(tb_audio_music_voice(audio).serial != 0);
    expect_music(audio,
                 TB_TEMPORARY_ARRAY(float, 0.1f, 0.2f, 0.3f, 0.4f, 0.1f, 0.2f, 0.3f, 0.4f, 0.1f,
                                    0.2f, 0.3f, 0.4f, 0.1f),
                 13);
    tb_audio_get_status(audio, &status);
    TB_TEST_EXPECT_UINT(status.cached_sounds, ==, 0);
    TB_TEST_EXPECT_UINT(status.music_underruns, ==, 0);
    TB_TEST_EXPECT_FLOAT_NEAR(status.music_seconds, 13.0 / RATE, 1e-9);
    TB_TEST_EXPECT_UINT(status.music_result, ==, TB_AUDIO_OK);
    TB_TEST_EXPECT_UINT(files.opens, ==, 1);
    tb_audio_close(audio);
    files_free(&files);
}

/* A file that has a loop plays its introduction once, then repeats from
 * the loop's start to its end, and never plays what follows it. */
TB_TEST(audio, music_with_a_loop_plays_its_introduction_once)
{
    test_files files = TB_ZERO;
    const tb_sound_loop loop = {.start = 2, .end = 5, .kind = TB_SOUND_LOOP_FORWARD};

    files_add_wav(&files, "theme.wav", ramp, 8, &loop);
    tb_audio *const audio = open_offline(&files, NULL);
    TB_TEST_REQUIRE_UINT(tb_audio_play_music(audio, "theme.wav", NULL), ==, TB_AUDIO_OK);
    expect_music(audio,
                 TB_TEMPORARY_ARRAY(float, 0.1f, 0.2f, 0.3f, 0.4f, 0.5f, 0.3f, 0.4f, 0.5f, 0.3f,
                                    0.4f, 0.5f, 0.3f),
                 12);
    tb_audio_close(audio);
    files_free(&files);
}

/* A track played once ends with its file, and is then no longer current. */
TB_TEST(audio, music_played_once_ends_with_its_file)
{
    test_files files = TB_ZERO;
    const tb_audio_music_options once = {.gain = 0.5f, .once = true};
    tb_audio_status status = TB_ZERO;

    files_add_wav(&files, "sting.wav", ramp, 3, NULL);
    tb_audio *const audio = open_offline(&files, NULL);
    TB_TEST_REQUIRE_UINT(tb_audio_play_music(audio, "sting.wav", &once), ==, TB_AUDIO_OK);
    expect_music(audio, TB_TEMPORARY_ARRAY(float, 0.05f, 0.1f, 0.15f, 0.0f, 0.0f), 5);
    tb_audio_update(audio, 0.0);
    tb_audio_get_status(audio, &status);
    TB_TEST_EXPECT(!status.music_playing);
    TB_TEST_EXPECT_STRING(status.music_path, ==, "");
    TB_TEST_EXPECT_UINT(tb_audio_music_voice(audio).serial, ==, 0);
    TB_TEST_EXPECT_UINT(status.music_underruns, ==, 0);
    tb_audio_close(audio);
    files_free(&files);
}

/* Playing another track crossfades to it over seconds: the old one fades
 * out as the new one fades in, and only the new one is current. */
TB_TEST(audio, music_crossfades_to_the_next_track_over_seconds)
{
    test_files files = TB_ZERO;
    const float ones[] = {1, 1, 1, 1, 1, 1, 1, 1};
    const float halves[] = {0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f};
    const tb_audio_music_options next = {.crossfade_seconds = 4.0 / RATE};
    tb_audio_status status = TB_ZERO;

    files_add_wav(&files, "first.wav", ones, 8, NULL);
    files_add_wav(&files, "second.wav", halves, 8, NULL);
    tb_audio *const audio = open_offline(&files, NULL);
    TB_TEST_REQUIRE_UINT(tb_audio_play_music(audio, "first.wav", NULL), ==, TB_AUDIO_OK);
    const tb_mixer_voice first = tb_audio_music_voice(audio);
    expect_music(audio, TB_TEMPORARY_ARRAY(float, 1.0f, 1.0f), 2);
    TB_TEST_REQUIRE_UINT(tb_audio_play_music(audio, "second.wav", &next), ==, TB_AUDIO_OK);
    tb_audio_get_status(audio, &status);
    TB_TEST_EXPECT_STRING(status.music_path, ==, "second.wav");
    /* The first goes 1 to 0 as the second goes 0 to 0.5, over four frames. */
    expect_music(
        audio, TB_TEMPORARY_ARRAY(float, 0.75f + 0.125f, 0.5f + 0.25f, 0.25f + 0.375f, 0.5f, 0.5f),
        5);
    TB_TEST_EXPECT(!tb_mixer_voice_active(tb_audio_get_mixer(audio), first));
    /* A track that cannot be played leaves the current one playing. */
    TB_TEST_EXPECT_UINT(tb_audio_play_music(audio, "absent.wav", NULL), ==, TB_AUDIO_NOT_FOUND);
    expect_music(audio, TB_TEMPORARY_ARRAY(float, 0.5f, 0.5f), 2);
    tb_audio_get_status(audio, &status);
    TB_TEST_EXPECT_STRING(status.music_path, ==, "second.wav");
    /* Stopped over two frames. */
    TB_TEST_EXPECT_UINT(tb_audio_stop_music(audio, 2.0 / RATE), ==, TB_AUDIO_OK);
    expect_music(audio, TB_TEMPORARY_ARRAY(float, 0.25f, 0.0f, 0.0f), 3);
    tb_audio_get_status(audio, &status);
    TB_TEST_EXPECT(!status.music_playing);
    TB_TEST_EXPECT_UINT(tb_audio_stop_music(audio, 0.0), ==, TB_AUDIO_OK);
    tb_audio_close(audio);
    files_free(&files);
}

/* Music is held and let go on, by itself or with a game's pause. */
TB_TEST(audio, music_pauses_and_resumes_where_it_was)
{
    test_files files = TB_ZERO;
    tb_audio_status status = TB_ZERO;

    files_add_wav(&files, "theme.wav", ramp, 6, NULL);
    tb_audio *const audio = open_offline(&files, NULL);
    TB_TEST_REQUIRE_UINT(tb_audio_play_music(audio, "theme.wav", NULL), ==, TB_AUDIO_OK);
    expect_music(audio, TB_TEMPORARY_ARRAY(float, 0.1f, 0.2f), 2);
    TB_TEST_EXPECT_UINT(tb_audio_pause_music(audio, true), ==, TB_AUDIO_OK);
    tb_audio_get_status(audio, &status);
    TB_TEST_EXPECT(status.music_paused);
    expect_music(audio, TB_TEMPORARY_ARRAY(float, 0.0f, 0.0f, 0.0f), 3);
    TB_TEST_EXPECT_UINT(tb_audio_pause_music(audio, false), ==, TB_AUDIO_OK);
    expect_music(audio, TB_TEMPORARY_ARRAY(float, 0.3f, 0.4f), 2);
    /* A game's pause holds music too, by default. */
    tb_audio_set_paused(audio, true);
    expect_music(audio, TB_TEMPORARY_ARRAY(float, 0.0f, 0.0f), 2);
    tb_audio_set_paused(audio, false);
    expect_music(audio, TB_TEMPORARY_ARRAY(float, 0.5f, 0.6f, 0.1f), 3);
    tb_audio_get_status(audio, &status);
    TB_TEST_EXPECT(!status.music_paused);
    TB_TEST_EXPECT_UINT(status.music_underruns, ==, 0);
    tb_audio_close(audio);
    files_free(&files);
}

/* A source that cannot seek, as a compressed entry cannot, is opened again
 * to repeat, and decoded up to its loop's start. */
TB_TEST(audio, music_from_a_source_that_cannot_seek_is_opened_again_to_repeat)
{
    test_files files = {.unseekable = true};
    const tb_sound_loop loop = {.start = 1, .end = 4, .kind = TB_SOUND_LOOP_FORWARD};

    files_add_wav(&files, "plain.wav", ramp, 3, NULL);
    files_add_wav(&files, "looped.wav", ramp, 4, &loop);
    tb_audio *const audio = open_offline(&files, NULL);
    TB_TEST_REQUIRE_UINT(tb_audio_play_music(audio, "plain.wav", NULL), ==, TB_AUDIO_OK);
    /* Opened once to see what it is, once to decode it, and again each
     * time it repeated while its first second was decoded. */
    TB_TEST_EXPECT(files.opens > 2);
    expect_music(audio, TB_TEMPORARY_ARRAY(float, 0.1f, 0.2f, 0.3f, 0.1f, 0.2f, 0.3f, 0.1f), 7);
    /* A source that cannot seek does not find a loop that follows its
     * samples, so such a track repeats whole. */
    TB_TEST_REQUIRE_UINT(tb_audio_play_music(audio, "looped.wav", NULL), ==, TB_AUDIO_OK);
    expect_music(audio, TB_TEMPORARY_ARRAY(float, 0.1f, 0.2f, 0.3f, 0.4f, 0.1f, 0.2f), 6);
    tb_audio_close(audio);
    files_free(&files);
}

/* A feeder that does not keep up is heard, and so it is counted: here the
 * frames are pulled without an update between, past what was decoded. */
TB_TEST(audio, music_that_is_not_fed_counts_its_underruns)
{
    test_files files = TB_ZERO;
    const float ones[] = {1, 1, 1, 1, 1, 1, 1, 1};
    float output[2048] = {0};
    tb_audio_status status = TB_ZERO;

    /* A tenth of a second ahead is fewer frames than a stream holds at the
     * least, which is 1024: 2048 run it dry. */
    const tb_audio_options short_buffer = {.music_buffer_seconds = 0.1};

    files_add_wav(&files, "theme.wav", ones, 8, NULL);
    tb_audio *const audio = open_offline(&files, &short_buffer);
    TB_TEST_REQUIRE_UINT(tb_audio_play_music(audio, "theme.wav", NULL), ==, TB_AUDIO_OK);
    tb_audio_render(audio, output, 2048);
    TB_TEST_EXPECT_FLOAT(output[1023], ==, 1.0f);
    TB_TEST_EXPECT_FLOAT(output[2047], ==, 0.0f);
    tb_audio_get_status(audio, &status);
    TB_TEST_EXPECT_UINT(status.music_underruns, ==, 1);
    TB_TEST_EXPECT_UINT(status.music_starved_frames, ==, 1024);
    /* Fed again, it plays on; and the count outlives the track. */
    tb_audio_update(audio, 0.0);
    tb_audio_render(audio, output, 2);
    TB_TEST_EXPECT_FLOAT(output[1], ==, 1.0f);
    TB_TEST_EXPECT_UINT(tb_audio_stop_music(audio, 0.0), ==, TB_AUDIO_OK);
    tb_audio_render(audio, output, 1);
    tb_audio_update(audio, 0.0);
    tb_audio_get_status(audio, &status);
    TB_TEST_EXPECT_UINT(status.music_underruns, ==, 1);
    tb_audio_close(audio);
    files_free(&files);
}

/* With a scheduler, music is decoded on a worker: the frames are the same,
 * and nothing is decoded on the thread that updates. */
TB_TEST(audio, music_is_fed_on_a_worker_when_given_a_scheduler)
{
    test_files files = TB_ZERO;
    tb_jobs *const jobs = tb_jobs_create(TB_TEMPORARY(tb_jobs_options, .worker_count = 2));
    const tb_audio_options options = {.jobs = jobs};
    tb_audio_status status = TB_ZERO;
    float output[512] = {0};
    size_t wrong = 0;

    files_add_wav(&files, "theme.wav", ramp, 10, NULL);
    tb_audio *const audio = open_offline(&files, &options);
    TB_TEST_REQUIRE_UINT(tb_audio_play_music(audio, "theme.wav", NULL), ==, TB_AUDIO_OK);
    for (size_t block = 0; block < 16; block++)
    {
        tb_audio_update(audio, 0.0);
        /* The worker is waited for, so that the case does not depend on
         * how fast it is: a game's frame does not wait. */
        tb_jobs_wait_all(jobs);
        tb_audio_render(audio, output, 512);
        for (size_t frame = 0; frame < 512; frame++)
        {
            const float expected = ramp[(block * 512 + frame) % 10];
            if (output[frame] < expected - 1e-6f || output[frame] > expected + 1e-6f)
            {
                wrong++;
            }
        }
    }
    TB_TEST_EXPECT_UINT(wrong, ==, 0);
    tb_audio_get_status(audio, &status);
    TB_TEST_EXPECT_UINT(status.music_underruns, ==, 0);
    /* Closing waits for a worker that is still decoding. */
    tb_audio_update(audio, 0.0);
    tb_audio_close(audio);
    tb_jobs_destroy(jobs);
    files_free(&files);
}

/* A short track is decoded whole instead, as a sound is, and loops as a
 * clip does: an option of the track. */
TB_TEST(audio, music_is_decoded_whole_when_asked)
{
    test_files files = TB_ZERO;
    const tb_audio_music_options decoded = {.decoded = true};
    tb_audio_status status = TB_ZERO;

    files_add_wav(&files, "jingle.wav", ramp, 3, NULL);
    tb_audio *const audio = open_offline(&files, NULL);
    TB_TEST_REQUIRE_UINT(tb_audio_play_music(audio, "jingle.wav", &decoded), ==, TB_AUDIO_OK);
    tb_audio_get_status(audio, &status);
    TB_TEST_EXPECT(status.music_playing);
    TB_TEST_EXPECT(!status.music_streamed);
    TB_TEST_EXPECT_UINT(status.cached_sounds, ==, 1);
    expect_music(audio, TB_TEMPORARY_ARRAY(float, 0.1f, 0.2f, 0.3f, 0.1f, 0.2f), 5);
    tb_audio_update(audio, 0.5);
    tb_audio_get_status(audio, &status);
    TB_TEST_EXPECT_FLOAT_NEAR(status.music_seconds, 0.5, 1e-9);
    tb_audio_close(audio);
    files_free(&files);
}

/* A decoder that gives 1500 frames of a half and then fails, as a file
 * damaged past its header does: a file that begins "BRKN". */
typedef struct broken_state
{
    size_t given;
} broken_state;

static bool broken_probe(const unsigned char *bytes, size_t length)
{
    return length >= 4 && memcmp(bytes, "BRKN", 4) == 0;
}

static tb_audio_result broken_open(tb_stream *source, const tb_allocator *allocator, void **state,
                                   tb_audio_decoder_info *info, char *message, size_t capacity)
{
    (void)source;
    (void)allocator;
    (void)message;
    (void)capacity;
    *info =
        TB_LITERAL(tb_audio_decoder_info){.sample_rate = RATE, .channels = 1, .frame_count = 3000};
    *state = tb_calloc(1, sizeof(broken_state));
    return TB_AUDIO_OK;
}

static tb_audio_result broken_read(void *state, float *frames, size_t capacity_frames,
                                   size_t *decoded, char *message, size_t capacity)
{
    broken_state *const broken = (broken_state *)state;

    *decoded = 0;
    if (broken->given >= 1500)
    {
        (void)tb_fmt_buffer(message, capacity, "%s", "data chunk at byte 6044: cut short");
        return TB_AUDIO_MALFORMED;
    }
    while (*decoded < capacity_frames && broken->given < 1500)
    {
        frames[*decoded] = 0.5f;
        (*decoded)++;
        broken->given++;
    }
    return TB_AUDIO_OK;
}

static void broken_close(void *state)
{
    tb_free(state);
}

/* Music that fails while it plays says so: it plays what was decoded, ends,
 * and reports why, in the status and as the facade's error. */
TB_TEST(audio, music_that_breaks_while_it_plays_reports_why)
{
    static const tb_audio_decoder broken = {.name = "broken",
                                            .probe = broken_probe,
                                            .begin = broken_open,
                                            .decode = broken_read,
                                            .release = broken_close};
    /* A short buffer, so that the failure comes after the track started. */
    const tb_audio_options short_buffer = {.music_buffer_seconds = 0.1};
    test_files files = TB_ZERO;
    tb_audio_status status = TB_ZERO;
    tb_audio_error error = TB_ZERO;
    float output[1024] = {0};

    files_add_bytes(&files, "cut.brkn", "BRKN", 4);
    tb_audio *const audio = open_offline(&files, &short_buffer);
    TB_TEST_REQUIRE_UINT(tb_audio_add_decoder(audio, &broken), ==, TB_AUDIO_OK);
    TB_TEST_REQUIRE_UINT(tb_audio_play_music(audio, "cut.brkn", NULL), ==, TB_AUDIO_OK);
    tb_audio_get_status(audio, &status);
    TB_TEST_EXPECT_UINT(status.music_result, ==, TB_AUDIO_OK);
    for (size_t block = 0; block < 3; block++)
    {
        tb_audio_update(audio, 0.0);
        tb_audio_render(audio, output, 1024);
    }
    /* All 1500 frames were heard, and then silence. */
    TB_TEST_EXPECT_FLOAT(output[0], ==, 0.0f);
    tb_audio_update(audio, 0.0);
    tb_audio_get_status(audio, &status);
    TB_TEST_EXPECT_UINT(status.music_result, ==, TB_AUDIO_MALFORMED);
    TB_TEST_EXPECT(!status.music_playing);
    tb_audio_get_error(audio, &error);
    TB_TEST_EXPECT_UINT(error.result, ==, TB_AUDIO_MALFORMED);
    TB_TEST_EXPECT_STRING(error.message, ==, "cut.brkn: data chunk at byte 6044: cut short");
    /* Running out of file is not an underrun: the feeder said it ended. */
    TB_TEST_EXPECT_UINT(status.music_underruns, ==, 0);
    tb_audio_close(audio);
    files_free(&files);
}

/* ---------------------------------------------------------------------------
 * Decoders.
 * ------------------------------------------------------------------------- */

/* A decoder of the test's own: a file that begins "TONE" is three frames
 * of the byte that follows, as a tenth each. */
typedef struct tone_state
{
    float value;
    size_t left;
} tone_state;

static bool tone_probe(const unsigned char *bytes, size_t length)
{
    return length >= 5 && memcmp(bytes, "TONE", 4) == 0;
}

static tb_audio_result tone_open(tb_stream *source, const tb_allocator *allocator, void **state,
                                 tb_audio_decoder_info *info, char *message, size_t capacity)
{
    unsigned char header[5] = {0};

    (void)allocator;
    (void)message;
    (void)capacity;
    if (tb_stream_read_exact(source, header, sizeof(header)) != TB_STREAM_OK)
    {
        return TB_AUDIO_INPUT_FAILED;
    }
    tone_state *const tone = (tone_state *)tb_calloc(1, sizeof(*tone));
    tone->value = (float)(header[4] - '0') / 10.0f;
    tone->left = 3;
    *info = TB_LITERAL(tb_audio_decoder_info){.sample_rate = RATE, .channels = 1, .frame_count = 3};
    *state = tone;
    return TB_AUDIO_OK;
}

static tb_audio_result tone_read(void *state, float *frames, size_t capacity_frames,
                                 size_t *decoded, char *message, size_t capacity)
{
    tone_state *const tone = (tone_state *)state;

    (void)message;
    (void)capacity;
    *decoded = 0;
    while (tone->left > 0 && *decoded < capacity_frames)
    {
        frames[*decoded] = tone->value;
        (*decoded)++;
        tone->left--;
    }
    return TB_AUDIO_OK;
}

static void tone_close(void *state)
{
    tb_free(state);
}

/* A format is added without touching the facade: a table of functions,
 * asked before the decoders added earlier. Without the default decoder, a
 * WAV is a format nothing reads. */
TB_TEST(audio, a_decoder_of_the_callers_own_is_registered_and_used)
{
    static const tb_audio_decoder tone = {.name = "tone",
                                          .probe = tone_probe,
                                          .begin = tone_open,
                                          .decode = tone_read,
                                          .release = tone_close};
    static const tb_audio_decoder broken = {.name = "broken"};
    const tb_audio_options bare = {.no_default_decoders = true};
    const tb_audio_music_options once = {.once = true};
    test_files files = TB_ZERO;

    files_add_bytes(&files, "five.tone", "TONE5", 5);
    files_add_wav(&files, "beep.wav", ramp, 2, NULL);
    tb_audio *const audio = open_offline(&files, &bare);
    TB_TEST_EXPECT_UINT(tb_audio_decoder_count(audio), ==, 0);
    TB_TEST_EXPECT_UINT(tb_audio_play(audio, "beep.wav", NULL, NULL), ==, TB_AUDIO_UNSUPPORTED);
    TB_TEST_EXPECT_UINT(tb_audio_add_decoder(audio, &broken), ==, TB_AUDIO_INVALID);
    TB_TEST_REQUIRE_UINT(tb_audio_add_decoder(audio, &tone), ==, TB_AUDIO_OK);
    TB_TEST_REQUIRE_UINT(tb_audio_add_decoder(audio, tb_audio_wav_decoder()), ==, TB_AUDIO_OK);
    TB_TEST_EXPECT_UINT(tb_audio_decoder_count(audio), ==, 2);
    TB_TEST_EXPECT_POINTER(tb_audio_decoder_at(audio, 0), ==, &tone);
    TB_TEST_REQUIRE_UINT(tb_audio_play(audio, "five.tone", NULL, NULL), ==, TB_AUDIO_OK);
    TB_TEST_REQUIRE_UINT(tb_audio_play(audio, "beep.wav", NULL, NULL), ==, TB_AUDIO_OK);
    expect_frames(audio, TB_TEMPORARY_ARRAY(float, 0.5f + 0.1f, 0.5f + 0.2f, 0.5f, 0.0f), 4);
    /* And streamed: a decoder that never seeks plays once to its end. */
    TB_TEST_REQUIRE_UINT(tb_audio_play_music(audio, "five.tone", &once), ==, TB_AUDIO_OK);
    expect_music(audio, TB_TEMPORARY_ARRAY(float, 0.5f, 0.5f, 0.5f, 0.0f), 4);
    tb_audio_close(audio);
    files_free(&files);
}

/* ---------------------------------------------------------------------------
 * Where files come from.
 * ------------------------------------------------------------------------- */

/* By default a path is a file on the disk; with a VFS it is a name in it. */
TB_TEST(audio, reads_from_the_disk_and_from_a_vfs)
{
    const tb_sound_spec spec = {.format = TB_SOUND_FORMAT_F32, .sample_rate = RATE, .channels = 1};
    char directory[512] = {0};
    char path[600] = {0};
    tb_sound *sound = NULL;
    tb_stream file = {0};
    tb_audio *audio = NULL;
    tb_audio_options options = {.format = {.sample_rate = RATE, .channels = 1}, .offline = true};
    size_t required = 0;

    TB_TEST_REQUIRE_UINT(
        tb_fs_temp_directory(TB_LITERAL(tb_path_view){0}, directory, sizeof(directory)), ==,
        TB_FS_OK);
    TB_TEST_REQUIRE_UINT(tb_path_join(tb_fs_native_style(),
                                      TB_LITERAL(tb_path_view){directory, tb_str_length(directory)},
                                      TB_LITERAL(tb_path_view){"beep.wav", 8}, path, sizeof(path),
                                      &required),
                         ==, TB_PATH_OK);
    TB_TEST_REQUIRE_UINT(tb_sound_create_copy(&spec, ramp, 3 * sizeof(float), NULL, &sound), ==,
                         TB_SOUND_OK);
    TB_TEST_REQUIRE_UINT(tb_stream_open_file(TB_LITERAL(tb_path_view){path, tb_str_length(path)},
                                             TB_FILE_WRITE | TB_FILE_CREATE | TB_FILE_TRUNCATE,
                                             NULL, &file),
                         ==, TB_FS_OK);
    TB_TEST_REQUIRE_UINT(tb_wav_write(sound, &file, NULL), ==, TB_WAV_OK);
    TB_TEST_REQUIRE_UINT(tb_stream_close(&file), ==, TB_STREAM_OK);
    tb_sound_destroy(sound);

    TB_TEST_REQUIRE_UINT(tb_audio_open(&options, &audio, NULL), ==, TB_AUDIO_OK);
    TB_TEST_REQUIRE_UINT(tb_audio_play(audio, path, NULL, NULL), ==, TB_AUDIO_OK);
    expect_frames(audio, TB_TEMPORARY_ARRAY(float, 0.1f, 0.2f, 0.3f, 0.0f), 4);
    TB_TEST_EXPECT_UINT(tb_audio_play(audio, "no/such/file.wav", NULL, NULL), ==,
                        TB_AUDIO_NOT_FOUND);
    tb_audio_close(audio);

    tb_vfs *const vfs = tb_vfs_create(NULL);
    TB_TEST_REQUIRE_UINT(tb_vfs_mount_directory(vfs, "music", 5, directory, 0), ==, TB_VFS_OK);
    options.vfs = vfs;
    TB_TEST_REQUIRE_UINT(tb_audio_open(&options, &audio, NULL), ==, TB_AUDIO_OK);
    TB_TEST_REQUIRE_UINT(tb_audio_play_music(audio, "music/beep.wav", NULL), ==, TB_AUDIO_OK);
    expect_music(audio, TB_TEMPORARY_ARRAY(float, 0.1f, 0.2f, 0.3f, 0.1f), 4);
    TB_TEST_EXPECT_UINT(tb_audio_play(audio, "music/absent.wav", NULL, NULL), ==,
                        TB_AUDIO_NOT_FOUND);
    tb_audio_close(audio);
    tb_vfs_destroy(vfs);
    TB_TEST_EXPECT_UINT(tb_fs_remove(TB_LITERAL(tb_path_view){path, tb_str_length(path)}), ==,
                        TB_FS_OK);
    TB_TEST_EXPECT_UINT(tb_fs_remove(TB_LITERAL(tb_path_view){directory, tb_str_length(directory)}),
                        ==, TB_FS_OK);
}
