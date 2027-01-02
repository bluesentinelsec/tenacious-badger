/* A WAV file written a block at a time: the same bytes as a sound written whole, floats rounded as
 * sounds round them, a file cut short that reads as empty, and streams and sizes that are refused.
 */
#include "badger/language.h"
#include "badger/sound.h"
#include "badger/stream.h"
#include "badger/test.h"
#include "badger/wav.h"

#include <math.h>
#include <string.h>

#define FRAMES ((size_t)1001)
#define MOST_CHANNELS ((size_t)6)

static float wave[FRAMES * MOST_CHANNELS];

/* A tone that goes past full scale, with each channel apart. */
static void make_wave(uint32_t channels)
{
    for (size_t index = 0; index < FRAMES * channels; index++)
    {
        wave[index] = 1.2f * sinf((float)index * 0.0371f);
    }
}

/* Write the wave in blocks of different sizes, none of which is all of it. */
static void write_blocks(tb_wav_writer *writer, const unsigned char *samples, size_t frame_size)
{
    static const size_t sizes[] = {1, 0, 7, 400, 593};
    size_t at = 0;
    for (size_t index = 0; index < TB_TEST_COUNT_OF(sizes); index++)
    {
        TB_TEST_EXPECT_UINT(
            tb_wav_writer_write(writer, samples + at * frame_size, sizes[index], NULL), ==,
            TB_WAV_OK);
        at += sizes[index];
    }
    TB_TEST_EXPECT_UINT(at, ==, FRAMES);
}

static void expect_as_whole(tb_sound_format format, uint32_t channels)
{
    const tb_sound_spec spec = {.format = format, .sample_rate = 44100, .channels = channels};
    tb_sound *sound = NULL;
    tb_wav_writer *writer = NULL;
    tb_stream whole = TB_ZERO;
    tb_stream samples = TB_ZERO;
    tb_stream floats = TB_ZERO;
    size_t whole_length = 0;
    size_t length = 0;
    size_t sample_length = 0;
    TB_TEST_CONTEXT("format %d of %u channels", (int)format, channels);
    make_wave(channels);
    TB_TEST_REQUIRE_UINT(tb_sound_create(&spec, FRAMES, NULL, &sound), ==, TB_SOUND_OK);
    tb_sound_write_frames(sound, 0, FRAMES, wave, FRAMES * (size_t)channels);
    tb_stream_open_buffer(NULL, &whole);
    tb_stream_open_buffer(NULL, &samples);
    tb_stream_open_buffer(NULL, &floats);
    TB_TEST_REQUIRE_UINT(tb_wav_write(sound, &whole, NULL), ==, TB_WAV_OK);

    TB_TEST_REQUIRE_UINT(tb_wav_writer_open(&samples, &spec, NULL, &writer, NULL), ==, TB_WAV_OK);
    write_blocks(writer, (const unsigned char *)tb_sound_samples(sound, &sample_length),
                 tb_sound_frame_size(sound));
    TB_TEST_EXPECT_UINT(tb_wav_writer_frame_count(writer), ==, FRAMES);
    TB_TEST_EXPECT_UINT(tb_wav_writer_finish(writer, NULL), ==, TB_WAV_OK);
    tb_wav_writer_close(writer);

    TB_TEST_REQUIRE_UINT(tb_wav_writer_open(&floats, &spec, NULL, &writer, NULL), ==, TB_WAV_OK);
    TB_TEST_EXPECT_UINT(tb_wav_writer_write_floats(writer, wave, FRAMES, NULL), ==, TB_WAV_OK);
    TB_TEST_EXPECT_UINT(tb_wav_writer_finish(writer, NULL), ==, TB_WAV_OK);
    tb_wav_writer_close(writer);

    const unsigned char *const expected = tb_stream_buffer_bytes(&whole, &whole_length);
    const unsigned char *const blocks = tb_stream_buffer_bytes(&samples, &length);
    TB_TEST_REQUIRE_UINT(length, ==, whole_length);
    TB_TEST_EXPECT_BYTES(blocks, expected, length);
    const unsigned char *const rounded = tb_stream_buffer_bytes(&floats, &length);
    TB_TEST_REQUIRE_UINT(length, ==, whole_length);
    TB_TEST_EXPECT_BYTES(rounded, expected, length);
    (void)tb_stream_close(&whole);
    (void)tb_stream_close(&samples);
    (void)tb_stream_close(&floats);
    tb_sound_destroy(sound);
}

TB_TEST(media_wav_writer, blocks_are_the_file_that_a_sound_is)
{
    static const uint32_t channels[] = {1, 2, 6};
    for (int format = TB_SOUND_FORMAT_U8; format <= TB_SOUND_FORMAT_F32; format++)
    {
        for (size_t index = 0; index < TB_TEST_COUNT_OF(channels); index++)
        {
            expect_as_whole((tb_sound_format)format, channels[index]);
        }
    }
}

/* What is written and not finished, as when a program ends in the middle, is a file of no frames;
 * and a file may begin anywhere in its stream. */
TB_TEST(media_wav_writer, a_file_is_empty_until_it_is_finished)
{
    const tb_sound_spec spec = {.format = TB_SOUND_FORMAT_S16, .sample_rate = 48000, .channels = 1};
    tb_wav_writer *writer = NULL;
    tb_stream stream = TB_ZERO;
    tb_sound *sound = NULL;
    size_t length = 0;
    make_wave(1);
    tb_stream_open_buffer(NULL, &stream);
    TB_TEST_REQUIRE_UINT(tb_stream_write_all(&stream, "before", 6), ==, TB_STREAM_OK);
    TB_TEST_REQUIRE_UINT(tb_wav_writer_open(&stream, &spec, NULL, &writer, NULL), ==, TB_WAV_OK);
    TB_TEST_REQUIRE_UINT(tb_wav_writer_write_floats(writer, wave, 100, NULL), ==, TB_WAV_OK);
    const unsigned char *bytes = tb_stream_buffer_bytes(&stream, &length);
    TB_TEST_REQUIRE_UINT(tb_wav_read(bytes + 6, length - 6, NULL, &sound, NULL), ==, TB_WAV_OK);
    TB_TEST_EXPECT_UINT(tb_sound_frame_count(sound), ==, 0);
    tb_sound_destroy(sound);

    TB_TEST_REQUIRE_UINT(tb_wav_writer_finish(writer, NULL), ==, TB_WAV_OK);
    tb_wav_writer_close(writer);
    TB_TEST_REQUIRE_UINT(tb_stream_write_all(&stream, "after", 5), ==, TB_STREAM_OK);
    bytes = tb_stream_buffer_bytes(&stream, &length);
    TB_TEST_EXPECT_BYTES(bytes, "before", 6);
    TB_TEST_EXPECT_BYTES(bytes + length - 5, "after", 5);
    TB_TEST_REQUIRE_UINT(tb_wav_read(bytes + 6, length - 11, NULL, &sound, NULL), ==, TB_WAV_OK);
    TB_TEST_EXPECT_UINT(tb_sound_frame_count(sound), ==, 100);
    tb_sound_destroy(sound);
    (void)tb_stream_close(&stream);
}

/* ---------------------------------------------------------------------------
 * What is refused.
 * ------------------------------------------------------------------------- */

/* A stream that takes so many writes and then no more, and goes back or does not. */
typedef struct tired_stream
{
    size_t writes;
    size_t seeks;
    uint64_t position;
} tired_stream;

static tb_stream_result tired_write(void *state, const void *bytes, size_t length,
                                    size_t *transferred)
{
    tired_stream *const stream = (tired_stream *)state;
    (void)bytes;
    *transferred = 0;
    if (stream->writes == 0)
    {
        return TB_STREAM_NO_SPACE;
    }
    stream->writes--;
    stream->position += length;
    *transferred = length;
    return TB_STREAM_OK;
}

static tb_stream_result tired_seek(void *state, int64_t offset, tb_stream_origin origin,
                                   uint64_t *position)
{
    tired_stream *const stream = (tired_stream *)state;
    if (origin == TB_STREAM_FROM_START)
    {
        if (stream->seeks == 0)
        {
            return TB_STREAM_UNSUPPORTED;
        }
        stream->seeks--;
        stream->position = (uint64_t)offset;
    }
    if (position != NULL)
    {
        *position = stream->position;
    }
    return TB_STREAM_OK;
}

static tb_stream_result tired_release(void *state)
{
    (void)state;
    return TB_STREAM_OK;
}

static const tb_stream_functions tired_functions = {
    .write_bytes = tired_write, .seek = tired_seek, .release = tired_release};

/* Write an odd number of bytes to a stream that tires after some writes and seeks, and say how that
 * ended. */
static tb_wav_result write_tired(size_t writes, size_t seeks, tb_wav_error *error)
{
    const tb_sound_spec spec = {.format = TB_SOUND_FORMAT_U8, .sample_rate = 8000, .channels = 1};
    tired_stream state = {.writes = writes, .seeks = seeks};
    tb_stream stream = {.functions = &tired_functions, .state = &state};
    tb_wav_writer *writer = NULL;
    tb_wav_result result = tb_wav_writer_open(&stream, &spec, NULL, &writer, error);
    if (result == TB_WAV_OK)
    {
        result = tb_wav_writer_write_floats(writer, wave, 3, error);
    }
    if (result == TB_WAV_OK)
    {
        result = tb_wav_writer_finish(writer, error);
    }
    tb_wav_writer_close(writer);
    return result;
}

TB_TEST(media_wav_writer, a_stream_that_fails_says_so_wherever_it_does)
{
    tb_wav_error error = TB_ZERO;
    TB_TEST_EXPECT_UINT(write_tired(0, 0, &error), ==, TB_WAV_UNSEEKABLE);
    TB_TEST_EXPECT_STRING(error.reason, ==,
                          "the stream cannot go back to say how long the file is");
    /* The header, the samples, the padding, and the header again. */
    for (size_t writes = 0; writes < 4; writes++)
    {
        TB_TEST_CONTEXT("%zu writes", writes);
        TB_TEST_EXPECT_UINT(write_tired(writes, 3, NULL), ==, TB_WAV_OUTPUT_FAILED);
    }
    TB_TEST_EXPECT_UINT(write_tired(4, 1, NULL), ==, TB_WAV_OUTPUT_FAILED);
    TB_TEST_EXPECT_UINT(write_tired(4, 2, NULL), ==, TB_WAV_OUTPUT_FAILED);
    TB_TEST_EXPECT_UINT(write_tired(4, 3, NULL), ==, TB_WAV_OK);
}

/* A file says its size in 32 bits. What would pass that is refused before any of it is written, and
 * what was written may still be finished. */
TB_TEST(media_wav_writer, what_no_file_holds_is_refused)
{
    const tb_sound_spec none = {.format = TB_SOUND_FORMAT_S16, .sample_rate = 48000};
    const tb_sound_spec wide = {
        .format = TB_SOUND_FORMAT_F32, .sample_rate = 48000, .channels = TB_SOUND_MAX_CHANNELS};
    tb_wav_writer *writer = NULL;
    tb_wav_error error = TB_ZERO;
    tb_stream stream = TB_ZERO;
    tb_sound *sound = NULL;
    size_t length = 0;
    tb_stream_open_buffer(NULL, &stream);
    TB_TEST_EXPECT_UINT(tb_wav_writer_open(&stream, &none, NULL, &writer, &error), ==,
                        TB_WAV_UNSUPPORTED);
    TB_TEST_EXPECT_POINTER(writer, ==, NULL);
    TB_TEST_REQUIRE_UINT(tb_wav_writer_open(&stream, &wide, NULL, &writer, NULL), ==, TB_WAV_OK);
    TB_TEST_REQUIRE_UINT(tb_wav_writer_write_floats(writer, wave, 1, NULL), ==, TB_WAV_OK);
    TB_TEST_EXPECT_UINT(tb_wav_writer_write_floats(writer, wave, (size_t)1 << 25, &error), ==,
                        TB_WAV_TOO_LARGE);
    TB_TEST_EXPECT_UINT(tb_wav_writer_write(writer, wave, (size_t)1 << 25, &error), ==,
                        TB_WAV_TOO_LARGE);
    TB_TEST_EXPECT_UINT(tb_wav_writer_finish(writer, NULL), ==, TB_WAV_OK);
    tb_wav_writer_close(writer);
    const unsigned char *const bytes = tb_stream_buffer_bytes(&stream, &length);
    TB_TEST_REQUIRE_UINT(tb_wav_read(bytes, length, NULL, &sound, NULL), ==, TB_WAV_OK);
    TB_TEST_EXPECT_UINT(tb_sound_frame_count(sound), ==, 1);
    tb_sound_destroy(sound);
    (void)tb_stream_close(&stream);
}
