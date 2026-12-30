/* The allocator of sound: a mixer's (tb_mixer_create()) and an audio
 * facade's (tb_audio_options::allocator). Everything either allocates for
 * itself comes from its allocator and goes back to it, and the heap gives
 * nothing. Every case renders offline: none opens a device, and none makes
 * a sound. */
#include "badger/audio.h"
#include "badger/jobs.h"
#include "badger/memory.h"
#include "badger/mixer.h"
#include "badger/str.h"
#include "badger/wav.h"

#include "badger/test.h"
#include "counting_allocator.h"

#include <stddef.h>
#include <string.h>

#define RATE 8000u
#define FILE_MOST 4
/* Frames of the case's music: several of the facade's buffers long. */
#define SONG_FRAMES 6000u
/* Frames pulled at a time, and the channels the facades mix. */
#define BLOCK_FRAMES 256u
#define CHANNELS 2u

/* The files of a case, by name, as bytes in buffers of the heap made before
 * a case begins to count. */
typedef struct allocator_file
{
    const char *name;
    tb_stream bytes;
} allocator_file;

typedef struct allocator_files
{
    allocator_file files[FILE_MOST];
    size_t count;
    /* The allocator the streams handed out are made with: the facade's, so
     * that a file opened takes nothing from the heap. */
    const tb_allocator *allocator;
} allocator_files;

static void files_add_bytes(allocator_files *files, const char *name, const void *bytes,
                            size_t length)
{
    TB_TEST_REQUIRE(files->count < FILE_MOST);
    allocator_file *const file = &files->files[files->count];
    file->name = name;
    tb_stream_open_buffer(NULL, &file->bytes);
    TB_TEST_REQUIRE_UINT(tb_stream_write_all(&file->bytes, bytes, length), ==, TB_STREAM_OK);
    files->count++;
}

/* Add a WAV file of mono floats at RATE: a ramp that repeats. */
static void files_add_wav(allocator_files *files, const char *name, size_t frames)
{
    static float values[SONG_FRAMES] = {0};
    const tb_sound_spec spec = {.sample_rate = RATE, .channels = 1, .format = TB_SOUND_FORMAT_F32};
    tb_sound *sound = NULL;

    TB_TEST_REQUIRE(files->count < FILE_MOST);
    TB_TEST_REQUIRE(frames <= SONG_FRAMES);
    for (size_t index = 0; index < frames; index++)
    {
        values[index] = (float)(index % 100) / 1000.0f;
    }
    allocator_file *const file = &files->files[files->count];
    TB_TEST_REQUIRE_UINT(
        tb_sound_create_copy(&spec, values, frames * sizeof(*values), NULL, &sound), ==,
        TB_SOUND_OK);
    file->name = name;
    tb_stream_open_buffer(NULL, &file->bytes);
    TB_TEST_REQUIRE_UINT(tb_wav_write(sound, &file->bytes, NULL), ==, TB_WAV_OK);
    tb_sound_destroy(sound);
    files->count++;
}

static void files_free(allocator_files *files)
{
    for (size_t index = 0; index < files->count; index++)
    {
        (void)tb_stream_close(&files->files[index].bytes);
    }
}

static tb_audio_result files_open(void *context, const char *path, tb_stream *stream)
{
    allocator_files *const files = context;

    for (size_t index = 0; index < files->count; index++)
    {
        size_t length = 0;
        if (!tb_str_equal(files->files[index].name, path))
        {
            continue;
        }
        const unsigned char *const bytes =
            tb_stream_buffer_bytes(&files->files[index].bytes, &length);
        tb_stream_open_memory(bytes, length, files->allocator, stream);
        return TB_AUDIO_OK;
    }
    return TB_AUDIO_NOT_FOUND;
}

/* Pull frames and let the facade do a frame's work, as a game's loop does. */
static void run_frames(tb_audio *audio, size_t blocks)
{
    float output[BLOCK_FRAMES * CHANNELS] = {0};

    for (size_t block = 0; block < blocks; block++)
    {
        tb_audio_render(audio, output, BLOCK_FRAMES);
        tb_audio_update(audio, (double)BLOCK_FRAMES / (double)RATE);
    }
}

/* A decoder of the caller's that keeps its state in the allocator it is
 * handed: a file "TONE" is three frames of one value. */
typedef struct tone_state
{
    const tb_allocator *allocator;
    size_t left;
} tone_state;

static bool tone_probe(const unsigned char *bytes, size_t length)
{
    return length >= 4 && memcmp(bytes, "TONE", 4) == 0;
}

static tb_audio_result tone_open(tb_stream *source, const tb_allocator *allocator, void **state,
                                 tb_audio_decoder_info *info, char *message, size_t capacity)
{
    tone_state *const tone = TB_ALLOCATOR_NEW(allocator, tone_state);

    (void)source;
    (void)message;
    (void)capacity;
    tone->allocator = allocator;
    tone->left = 3;
    *info = (tb_audio_decoder_info){.sample_rate = RATE, .channels = 1, .frame_count = 3};
    *state = tone;
    return TB_AUDIO_OK;
}

static tb_audio_result tone_read(void *state, float *frames, size_t capacity_frames,
                                 size_t *decoded, char *message, size_t capacity)
{
    tone_state *const tone = state;

    (void)message;
    (void)capacity;
    *decoded = 0;
    while (tone->left > 0 && *decoded < capacity_frames)
    {
        frames[*decoded] = 0.25f;
        (*decoded)++;
        tone->left--;
    }
    return TB_AUDIO_OK;
}

static void tone_close(void *state)
{
    tone_state *const tone = state;

    TB_ALLOCATOR_DELETE(tone->allocator, tone_state, tone);
}

static const tb_audio_decoder tone_decoder = {.name = "tone",
                                              .probe = tone_probe,
                                              .begin = tone_open,
                                              .decode = tone_read,
                                              .release = tone_close};

/* A mixer keeps itself, its clips and its streams in its allocator's
 * blocks, and a clip and a stream give theirs back after their mixer went:
 * each holds the allocator it was made with. */
TB_TEST(audio_allocator, a_mixer_takes_its_memory_from_its_allocator)
{
    const tb_audio_format mono = {.sample_rate = RATE, .channels = 1};
    const tb_sound_spec spec = {.sample_rate = 4000, .channels = 2, .format = TB_SOUND_FORMAT_S16};
    const int16_t stereo[] = {1000, -1000, 2000, -2000, 3000, -3000, 4000, -4000};
    const float fed[64] = {0.5f};
    const tb_mixer_play_desc play = TB_MIXER_PLAY_INIT;
    tb_counting_allocator counting = {0};
    const tb_allocator allocator = tb_counting_allocator_start(&counting);
    tb_sound *sound = NULL;
    tb_mixer_clip *clip = NULL;
    float output[128] = {0};

    /* The sound is the case's, of the heap, and made before it counts. */
    TB_TEST_REQUIRE_UINT(tb_sound_create_copy(&spec, stereo, sizeof(stereo), NULL, &sound), ==,
                         TB_SOUND_OK);
    const size_t heap_before = tb_memory_allocations_made();
    tb_mixer *const mixer = tb_mixer_create(&mono, 4, &allocator);
    TB_TEST_REQUIRE_POINTER(mixer, !=, NULL);
    /* Converted on the way: its format, its channels and its rate. */
    TB_TEST_REQUIRE_UINT(tb_mixer_prepare_clip(mixer, sound, &clip), ==, TB_SOUND_OK);
    tb_mixer_stream *const stream = tb_mixer_stream_create(mixer, RATE, 256);
    TB_TEST_REQUIRE_POINTER(stream, !=, NULL);
    TB_TEST_EXPECT_UINT(tb_mixer_stream_write(stream, fed, 64), ==, 64);
    tb_mixer_stream_end(stream);
    TB_TEST_EXPECT(tb_mixer_play(mixer, clip, &play).serial != 0);
    TB_TEST_EXPECT(tb_mixer_play_stream(mixer, stream, &play).serial != 0);
    tb_mixer_render(mixer, output, 128, 1);
    tb_mixer_render(mixer, output, 128, 1);
    const size_t live_while_used = tb_counting_allocator_live(&counting);

    tb_mixer_destroy(mixer);
    const size_t live_without_mixer = tb_counting_allocator_live(&counting);
    TB_TEST_EXPECT(tb_mixer_clip_destroy(clip));
    TB_TEST_EXPECT(tb_mixer_stream_destroy(stream));
    const size_t heap_moved = tb_memory_allocations_made() - heap_before;

    TB_TEST_EXPECT_STRING(tb_counting_allocator_violation(&counting), ==, "none");
    /* The mixer and its slots; the clip and its samples; the stream and its. */
    TB_TEST_EXPECT_UINT(live_while_used, ==, 6);
    TB_TEST_EXPECT_UINT(live_without_mixer, ==, 4);
    TB_TEST_EXPECT_UINT(tb_counting_allocator_live(&counting), ==, 0);
    TB_TEST_EXPECT_UINT(heap_moved, ==, tb_counting_allocator_made(&counting));
    tb_sound_destroy(sound);
}

/* A facade that plays sounds, keeps them, lets them go, streams music,
 * plays a track decoded whole, and reads a format of the caller's holds
 * all of it in its allocator's blocks: its mixer, its clips and streams,
 * its sounds and tracks, what a file is decoded into, and the state of its
 * decoders and of the files it opens. Closing it gives every block back,
 * and the heap gave nothing. */
TB_TEST(audio_allocator, a_facade_takes_its_memory_from_its_allocator)
{
    const tb_audio_music_options decoded = {.decoded = true, .crossfade_seconds = 0.05};
    tb_counting_allocator counting = {0};
    const tb_allocator allocator = tb_counting_allocator_start(&counting);
    allocator_files files = {.allocator = &allocator};
    tb_audio *audio = NULL;
    tb_mixer_voice voice = {0};

    files_add_wav(&files, "blip.wav", 400);
    files_add_wav(&files, "other.wav", 700);
    files_add_wav(&files, "song.wav", SONG_FRAMES);
    files_add_bytes(&files, "three.tone", "TONE", 4);
    const size_t heap_before = tb_memory_allocations_made();
    TB_TEST_REQUIRE_UINT(
        tb_audio_open(&(tb_audio_options){.offline = true,
                                          .format = {.sample_rate = RATE, .channels = CHANNELS},
                                          .open_file = files_open,
                                          .open_context = &files,
                                          .music_buffer_seconds = 0.1,
                                          .allocator = &allocator},
                      &audio, NULL),
        ==, TB_AUDIO_OK);
    TB_TEST_REQUIRE_UINT(tb_audio_add_decoder(audio, &tone_decoder), ==, TB_AUDIO_OK);

    TB_TEST_EXPECT_UINT(tb_audio_preload(audio, "other.wav"), ==, TB_AUDIO_OK);
    TB_TEST_EXPECT_UINT(tb_audio_play(audio, "blip.wav", NULL, &voice), ==, TB_AUDIO_OK);
    TB_TEST_EXPECT_UINT(tb_audio_play(audio, "blip.wav", NULL, NULL), ==, TB_AUDIO_OK);
    TB_TEST_EXPECT_UINT(tb_audio_play(audio, "three.tone", NULL, NULL), ==, TB_AUDIO_OK);
    TB_TEST_EXPECT_UINT(tb_audio_play(audio, "missing.wav", NULL, NULL), ==, TB_AUDIO_NOT_FOUND);
    TB_TEST_EXPECT_UINT(tb_audio_stop(audio, voice, 0.01), ==, TB_AUDIO_OK);
    run_frames(audio, 2);
    /* Music fed from its file a part at a time, in the facade's updates. */
    TB_TEST_EXPECT_UINT(tb_audio_play_music(audio, "song.wav", NULL), ==, TB_AUDIO_OK);
    run_frames(audio, 30);
    /* Another track, decoded whole, as the first fades out and is released. */
    TB_TEST_EXPECT_UINT(tb_audio_play_music(audio, "other.wav", &decoded), ==, TB_AUDIO_OK);
    run_frames(audio, 30);
    TB_TEST_EXPECT_UINT(tb_audio_play_music(audio, "three.tone", NULL), ==, TB_AUDIO_OK);
    run_frames(audio, 8);
    TB_TEST_EXPECT_UINT(tb_audio_stop_music(audio, 0.0), ==, TB_AUDIO_OK);
    run_frames(audio, 8);
    TB_TEST_EXPECT_UINT(tb_audio_unload(audio, "blip.wav"), >, 0);
    const size_t live_while_used = tb_counting_allocator_live(&counting);

    tb_audio_close(audio);
    const size_t heap_moved = tb_memory_allocations_made() - heap_before;

    TB_TEST_EXPECT_STRING(tb_counting_allocator_violation(&counting), ==, "none");
    TB_TEST_EXPECT_UINT(live_while_used, >, 4);
    TB_TEST_EXPECT_UINT(tb_counting_allocator_live(&counting), ==, 0);
    TB_TEST_EXPECT_UINT(tb_counting_allocator_live_bytes(&counting), ==, 0);
    TB_TEST_EXPECT_UINT(heap_moved, ==, tb_counting_allocator_made(&counting));
    files_free(&files);
}

/* With a scheduler a facade decodes its music on a worker, which allocates
 * through the facade's allocator while the thread that updates it does: an
 * allocator that is thread-safe, as the counting one is, sees every block
 * come back. */
TB_TEST(audio_allocator, music_decoded_on_a_worker_uses_the_facades_allocator)
{
    tb_counting_allocator counting = {0};
    const tb_allocator allocator = tb_counting_allocator_start(&counting);
    allocator_files files = {.allocator = &allocator};
    tb_audio *audio = NULL;
    tb_jobs *jobs = NULL;

    files_add_wav(&files, "song.wav", SONG_FRAMES);
    jobs = tb_jobs_create(&(tb_jobs_options){.worker_count = 2});
    TB_TEST_REQUIRE_POINTER(jobs, !=, NULL);
    TB_TEST_REQUIRE_UINT(
        tb_audio_open(&(tb_audio_options){.offline = true,
                                          .format = {.sample_rate = RATE, .channels = CHANNELS},
                                          .open_file = files_open,
                                          .open_context = &files,
                                          .music_buffer_seconds = 0.1,
                                          .jobs = jobs,
                                          .allocator = &allocator},
                      &audio, NULL),
        ==, TB_AUDIO_OK);
    TB_TEST_EXPECT_UINT(tb_audio_play_music(audio, "song.wav", NULL), ==, TB_AUDIO_OK);
    run_frames(audio, 60);
    TB_TEST_EXPECT_UINT(tb_audio_play(audio, "song.wav", NULL, NULL), ==, TB_AUDIO_OK);
    run_frames(audio, 60);

    tb_audio_close(audio);
    tb_jobs_destroy(jobs);
    TB_TEST_EXPECT_STRING(tb_counting_allocator_violation(&counting), ==, "none");
    TB_TEST_EXPECT_UINT(tb_counting_allocator_made(&counting), >, 0);
    TB_TEST_EXPECT_UINT(tb_counting_allocator_live(&counting), ==, 0);
    files_free(&files);
}
