/* Where a facade's files come from and how they are decoded: the path opened
 * as the options say, the decoder that takes the file, the WAV decoder, and
 * a file decoded whole into a clip. */
#include "audio_internal.h"

#include "badger/assert.h"
#include "badger/fmt.h"
#include "badger/memory.h"
#include "badger/str.h"
#include "badger/vfs.h"
#include "badger/wav.h"

#include <string.h>

/* Bytes of a file's start a probe is shown. */
#define TB_AUDIO_PROBE_BYTES ((size_t)16)
/* Frames a whole decode makes room for before it has decoded any: a header
 * that claims more is believed only as its frames arrive. */
#define TB_AUDIO_FIRST_FRAMES ((size_t)1 << 20)
/* And for a file that does not say how many frames it has. */
#define TB_AUDIO_UNKNOWN_FRAMES ((size_t)1 << 16)

/* ---------------------------------------------------------------------------
 * Files.
 * ------------------------------------------------------------------------- */

tb_audio_result tb_audio_open_path(const tb_audio *audio, const char *path, tb_stream *stream)
{
    const size_t length = tb_str_length(path);

    if (audio->open_file != NULL)
    {
        return audio->open_file(audio->open_context, path, stream);
    }
    if (audio->vfs != NULL)
    {
        const tb_vfs_result result =
            tb_vfs_open(audio->vfs, path, length, &audio->blocks.allocator, stream);
        if (result == TB_VFS_OK)
        {
            return TB_AUDIO_OK;
        }
        return result == TB_VFS_NOT_FOUND ? TB_AUDIO_NOT_FOUND : TB_AUDIO_INPUT_FAILED;
    }
    const tb_fs_result result = tb_stream_open_file(TB_LITERAL(tb_path_view){path, length},
                                                    TB_FILE_READ, &audio->blocks.allocator, stream);
    if (result == TB_FS_OK)
    {
        return TB_AUDIO_OK;
    }
    return result == TB_FS_NOT_FOUND ? TB_AUDIO_NOT_FOUND : TB_AUDIO_INPUT_FAILED;
}

/* Read up to `capacity` of a stream's first bytes; how many there were. */
static size_t tb_audio_read_start(tb_stream *source, unsigned char *bytes, size_t capacity)
{
    size_t length = 0;

    while (length < capacity)
    {
        size_t transferred = 0;
        if (tb_stream_read(source, bytes + length, capacity - length, &transferred) !=
                TB_STREAM_OK ||
            transferred == 0)
        {
            break;
        }
        length += transferred;
    }
    return length;
}

tb_audio_result tb_audio_open_decoder(const tb_audio *audio, const char *path, tb_stream *source,
                                      const tb_audio_decoder **decoder, void **state,
                                      tb_audio_decoder_info *info, char *message, size_t capacity)
{
    unsigned char start[TB_AUDIO_PROBE_BYTES] = {0};
    const tb_audio_decoder *chosen = NULL;

    tb_audio_result result = tb_audio_open_path(audio, path, source);
    if (result != TB_AUDIO_OK)
    {
        (void)tb_fmt_buffer(message, capacity, "%s",
                            result == TB_AUDIO_NOT_FOUND ? "no such file" : "cannot be opened");
        return result;
    }
    const size_t length = tb_audio_read_start(source, start, sizeof(start));
    /* Back to the first byte: by seeking, or for a source that cannot, by
     * opening the file again. */
    if (tb_stream_seek(source, 0, TB_STREAM_FROM_START, NULL) != TB_STREAM_OK)
    {
        (void)tb_stream_close(source);
        result = tb_audio_open_path(audio, path, source);
        if (result != TB_AUDIO_OK)
        {
            (void)tb_fmt_buffer(message, capacity, "%s", "cannot be opened again");
            return result;
        }
    }
    for (size_t index = audio->decoder_count; index > 0 && chosen == NULL; index--)
    {
        if (audio->decoders[index - 1]->probe(start, length))
        {
            chosen = audio->decoders[index - 1];
        }
    }
    if (chosen == NULL)
    {
        (void)tb_stream_close(source);
        (void)tb_fmt_buffer(message, capacity, "%s", "no decoder reads this format");
        return TB_AUDIO_UNSUPPORTED;
    }
    *info = TB_LITERAL(tb_audio_decoder_info){0};
    message[0] = '\0';
    result = chosen->begin(source, &audio->blocks.allocator, state, info, message, capacity);
    if (result == TB_AUDIO_OK && (info->channels == 0 || info->channels > TB_SOUND_MAX_CHANNELS ||
                                  info->sample_rate == 0 || info->sample_rate > TB_SOUND_MAX_RATE))
    {
        chosen->release(*state);
        (void)tb_fmt_buffer(message, capacity, "%s: a rate or channels out of range", chosen->name);
        result = TB_AUDIO_MALFORMED;
    }
    if (result != TB_AUDIO_OK)
    {
        (void)tb_stream_close(source);
        return result;
    }
    *decoder = chosen;
    return TB_AUDIO_OK;
}

/* ---------------------------------------------------------------------------
 * The registry of decoders.
 * ------------------------------------------------------------------------- */

tb_audio_result tb_audio_add_decoder(tb_audio *audio, const tb_audio_decoder *decoder)
{
    TB_ASSERT(audio != NULL);
    TB_ASSERT(decoder != NULL);
    if (decoder->name == NULL || decoder->probe == NULL || decoder->begin == NULL ||
        decoder->decode == NULL || decoder->release == NULL)
    {
        return tb_audio_fail(audio, TB_AUDIO_INVALID, "%s",
                             "a decoder needs a name and its probe, begin, decode and release");
    }
    /* A feeder's job reads the decoders when it opens a file again. */
    tb_audio_music_wait(audio);
    if (audio->decoder_count == audio->decoder_capacity)
    {
        audio->decoder_capacity = audio->decoder_capacity != 0 ? audio->decoder_capacity * 2 : 4;
        audio->decoders = (const tb_audio_decoder **)tb_blocks_realloc_array(
            &audio->blocks, (void *)audio->decoders, audio->decoder_capacity,
            sizeof(*audio->decoders));
    }
    audio->decoders[audio->decoder_count] = decoder;
    audio->decoder_count++;
    return TB_AUDIO_OK;
}

size_t tb_audio_decoder_count(const tb_audio *audio)
{
    TB_ASSERT(audio != NULL);
    return audio->decoder_count;
}

const tb_audio_decoder *tb_audio_decoder_at(const tb_audio *audio, size_t index)
{
    TB_ASSERT(audio != NULL);
    TB_ASSERT(index < audio->decoder_count);
    return audio->decoders[index];
}

/* ---------------------------------------------------------------------------
 * WAV.
 * ------------------------------------------------------------------------- */

typedef struct tb_audio_wav
{
    tb_blocks blocks; /* The facade's allocator, as `begin` was given it. */
    tb_wav_reader *reader;
    tb_wav_info info;
    size_t frame_bytes;  /* Of a frame as the reader decodes it. */
    unsigned char *raw;  /* Frames in the file's own sample format. */
    size_t raw_capacity; /* Bytes of `raw`. */
} tb_audio_wav;

static tb_audio_result tb_audio_wav_result(tb_wav_result result)
{
    switch (result)
    {
    case TB_WAV_OK:
        return TB_AUDIO_OK;
    case TB_WAV_NOT_FOUND:
        return TB_AUDIO_NOT_FOUND;
    case TB_WAV_MALFORMED:
        return TB_AUDIO_MALFORMED;
    case TB_WAV_UNSUPPORTED:
    case TB_WAV_UNSEEKABLE:
        return TB_AUDIO_UNSUPPORTED;
    case TB_WAV_TOO_LARGE:
    case TB_WAV_NO_MEMORY:
        return TB_AUDIO_TOO_LARGE;
    case TB_WAV_INPUT_FAILED:
    case TB_WAV_OUTPUT_FAILED:
        break;
    }
    return TB_AUDIO_INPUT_FAILED;
}

static bool tb_audio_wav_probe(const unsigned char *bytes, size_t length)
{
    if (length < 12 || memcmp(bytes + 8, "WAVE", 4) != 0)
    {
        return false;
    }
    return memcmp(bytes, "RIFF", 4) == 0 || memcmp(bytes, "RF64", 4) == 0 ||
           memcmp(bytes, "BW64", 4) == 0;
}

static tb_audio_result tb_audio_wav_open(tb_stream *source, const tb_allocator *allocator,
                                         void **state, tb_audio_decoder_info *info, char *message,
                                         size_t capacity)
{
    const tb_blocks blocks = tb_blocks_make(allocator);
    tb_wav_error error = TB_ZERO;
    tb_wav_reader *reader = NULL;
    const tb_wav_result result = tb_wav_reader_open(source, allocator, &reader, &error);

    if (result != TB_WAV_OK)
    {
        (void)tb_fmt_buffer(message, capacity, "%s", error.message);
        return tb_audio_wav_result(result);
    }
    tb_audio_wav *const wav = (tb_audio_wav *)tb_blocks_calloc(&blocks, 1, sizeof(*wav));
    wav->blocks = blocks;
    wav->reader = reader;
    tb_wav_reader_info(reader, &wav->info);
    wav->frame_bytes = tb_sound_format_size(wav->info.spec.format) * wav->info.spec.channels;
    *info = TB_LITERAL(tb_audio_decoder_info){.sample_rate = wav->info.spec.sample_rate,
                                              .channels = wav->info.spec.channels,
                                              .frame_count = wav->info.frame_count};
    if (wav->info.loop_count > 0)
    {
        /* A sampler's loop is repeated forward, whatever kind it is of. */
        info->has_loop = true;
        info->loop_start = wav->info.loops[0].start;
        info->loop_end = wav->info.loops[0].end;
    }
    *state = wav;
    return TB_AUDIO_OK;
}

static tb_audio_result tb_audio_wav_read(void *state, float *frames, size_t capacity_frames,
                                         size_t *decoded, char *message, size_t capacity)
{
    tb_audio_wav *const wav = (tb_audio_wav *)state;
    tb_wav_error error = TB_ZERO;
    tb_sound *view = NULL;

    *decoded = 0;
    if (capacity_frames > SIZE_MAX / wav->frame_bytes)
    {
        capacity_frames = SIZE_MAX / wav->frame_bytes;
    }
    const size_t bytes = capacity_frames * wav->frame_bytes;
    if (bytes > wav->raw_capacity)
    {
        wav->raw = (unsigned char *)tb_blocks_realloc(&wav->blocks, wav->raw, bytes);
        wav->raw_capacity = bytes;
    }
    const tb_wav_result result = tb_wav_reader_read(wav->reader, wav->raw, bytes, decoded, &error);
    if (result != TB_WAV_OK)
    {
        *decoded = 0;
        (void)tb_fmt_buffer(message, capacity, "%s", error.message);
        return tb_audio_wav_result(result);
    }
    if (*decoded == 0)
    {
        return TB_AUDIO_OK;
    }
    /* The sound's own conversion to floats, over the bytes in place. */
    if (tb_sound_create_borrowed(&wav->info.spec, wav->raw, *decoded * wav->frame_bytes,
                                 &wav->blocks.allocator, &view) != TB_SOUND_OK)
    {
        *decoded = 0;
        (void)tb_fmt_buffer(message, capacity, "%s", "wav: frames no sound can hold");
        return TB_AUDIO_MALFORMED;
    }
    tb_sound_read_frames(view, 0, *decoded, frames, *decoded * wav->info.spec.channels);
    tb_sound_destroy(view);
    return TB_AUDIO_OK;
}

static tb_audio_result tb_audio_wav_seek(void *state, uint64_t frame)
{
    tb_audio_wav *const wav = (tb_audio_wav *)state;

    if (frame > wav->info.frame_count)
    {
        return TB_AUDIO_INVALID;
    }
    return tb_audio_wav_result(tb_wav_reader_seek(wav->reader, (size_t)frame, NULL));
}

static void tb_audio_wav_close(void *state)
{
    tb_audio_wav *const wav = (tb_audio_wav *)state;

    const tb_blocks blocks = wav->blocks;

    tb_wav_reader_close(wav->reader);
    tb_blocks_free(&blocks, wav->raw);
    tb_blocks_free(&blocks, wav);
}

const tb_audio_decoder *tb_audio_wav_decoder(void)
{
    static const tb_audio_decoder decoder = {.name = "wav",
                                             .probe = tb_audio_wav_probe,
                                             .begin = tb_audio_wav_open,
                                             .decode = tb_audio_wav_read,
                                             .seek = tb_audio_wav_seek,
                                             .release = tb_audio_wav_close};
    return &decoder;
}

/* ---------------------------------------------------------------------------
 * A file decoded whole.
 * ------------------------------------------------------------------------- */

/* Decode every frame of an open decoder into memory the caller frees. */
static tb_audio_result tb_audio_decode_all(const tb_blocks *blocks, const tb_audio_decoder *decoder,
                                           void *state, const tb_audio_decoder_info *info,
                                           float **frames, size_t *frame_count, char *message,
                                           size_t capacity)
{
    const size_t channels = info->channels;
    const size_t most = SIZE_MAX / sizeof(float) / channels;
    size_t room = TB_AUDIO_UNKNOWN_FRAMES;
    if (info->frame_count != 0)
    {
        room = info->frame_count < TB_AUDIO_FIRST_FRAMES ? (size_t)info->frame_count
                                                         : TB_AUDIO_FIRST_FRAMES;
    }
    float *held = (float *)tb_blocks_calloc(blocks, room * channels, sizeof(float));
    size_t count = 0;

    for (;;)
    {
        size_t decoded = 0;
        if (count == room)
        {
            if (room > most / 2)
            {
                tb_blocks_free(blocks, held);
                (void)tb_fmt_buffer(message, capacity, "%s", "more frames than memory can hold");
                return TB_AUDIO_TOO_LARGE;
            }
            room *= 2;
            held = (float *)tb_blocks_realloc_array(blocks, held, room * channels, sizeof(float));
        }
        const tb_audio_result result = decoder->decode(state, held + count * channels, room - count,
                                                       &decoded, message, capacity);
        if (result != TB_AUDIO_OK)
        {
            tb_blocks_free(blocks, held);
            return result;
        }
        if (decoded == 0)
        {
            break;
        }
        count += decoded;
    }
    *frames = held;
    *frame_count = count;
    return TB_AUDIO_OK;
}

tb_audio_result tb_audio_decode_clip(tb_audio *audio, const char *path, tb_mixer_clip **clip,
                                     size_t *bytes)
{
    char message[TB_AUDIO_MESSAGE_CAPACITY] = {0};
    tb_stream source = {0};
    const tb_audio_decoder *decoder = NULL;
    void *state = NULL;
    tb_audio_decoder_info info = {0};
    float *frames = NULL;
    size_t frame_count = 0;
    tb_sound *sound = NULL;

    *clip = NULL;
    tb_audio_result result = tb_audio_open_decoder(audio, path, &source, &decoder, &state, &info,
                                                   message, sizeof(message));
    if (result != TB_AUDIO_OK)
    {
        return tb_audio_fail(audio, result, "%s: %s", path, message);
    }
    result = tb_audio_decode_all(&audio->blocks, decoder, state, &info, &frames, &frame_count,
                                 message, sizeof(message));
    decoder->release(state);
    (void)tb_stream_close(&source);
    if (result != TB_AUDIO_OK)
    {
        return tb_audio_fail(audio, result, "%s: %s", path, message);
    }
    const tb_sound_spec spec = {
        .format = TB_SOUND_FORMAT_F32, .sample_rate = info.sample_rate, .channels = info.channels};
    tb_sound_result made =
        frame_count != 0
            ? tb_sound_create_copy(&spec, frames, frame_count * info.channels * sizeof(float),
                                   &audio->blocks.allocator, &sound)
            : TB_SOUND_INVALID;
    tb_blocks_free(&audio->blocks, frames);
    if (made == TB_SOUND_OK && info.has_loop && info.loop_start < info.loop_end &&
        info.loop_end <= frame_count)
    {
        (void)tb_sound_add_loop(sound, TB_TEMPORARY(tb_sound_loop, .start = (size_t)info.loop_start,
                                                    .end = (size_t)info.loop_end,
                                                    .kind = TB_SOUND_LOOP_FORWARD));
    }
    if (made == TB_SOUND_OK)
    {
        made = tb_mixer_prepare_clip(audio->mixer, sound, clip);
    }
    tb_sound_destroy(sound);
    if (made != TB_SOUND_OK)
    {
        return tb_audio_fail(
            audio, made == TB_SOUND_TOO_LARGE ? TB_AUDIO_TOO_LARGE : TB_AUDIO_MALFORMED, "%s: %s",
            path, frame_count == 0 ? "no frames" : tb_sound_result_name(made));
    }
    /* What the clip holds, in the mixer's format: the file's frames at the
     * mixer's rate, to the frame. */
    const double seconds = (double)frame_count / (double)info.sample_rate;
    *bytes = (size_t)(seconds * (double)audio->format.sample_rate + 1.0) * audio->format.channels *
             sizeof(float);
    return TB_AUDIO_OK;
}
