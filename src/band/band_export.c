/* Exporting: a band rendered into WAV files. The streams are one half, a loop over what a device
 * would ask for; the files are the other, made beside where they go and moved there at the end. */
#include "badger/band_export.h"

#include "badger/assert.h"
#include "badger/dsp.h"
#include "badger/file.h"
#include "badger/fmt.h"
#include "badger/fs.h"
#include "badger/language.h"
#include "badger/path.h"
#include "badger/str.h"
#include "badger/text.h"
#include "badger/wav.h"
#include "band_internal.h"

#include <math.h>
#include <string.h>

/* Frames rendered at a time. */
#define BLOCK ((size_t)1024)
/* The largest file that RIFF holds, short of its headers. */
#define MOST_BYTES ((double)UINT32_MAX - 256.0)
/* A tail is over once nothing has been louder than 100 dB below full scale for this long, which no
 * echo waits for longer. */
#define HUSH 0.00001f
#define HUSH_SECONDS 2.0
/* A name of a stem: a number, a part's name and `.wav`. */
#define STEM_NAME_SIZE (TB_BAND_NAME_SIZE + 32)
/* What tb_fs_temp_file() adds to a directory. */
#define TEMPORARY_SIZE 64

static const tb_band_export_options usual = TB_BAND_EXPORT_OPTIONS_INIT;

const char *tb_band_export_result_name(tb_band_export_result result)
{
    static const char *const names[] = {"ok",        "invalid",       "busy",     "too large",
                                        "cancelled", "output failed", "no memory"};
    const size_t index = (size_t)result;
    return index < sizeof(names) / sizeof(names[0]) ? names[index] : "unknown result";
}

static tb_band_export_result fail(tb_band_export_report *report, tb_band_export_result result,
                                  const char *what, const char *why)
{
    report->result = result;
    (void)tb_fmt_buffer(report->message, sizeof(report->message), "%s%s%s", what,
                        why[0] == '\0' ? "" : ": ", why);
    return result;
}

/* ---------------------------------------------------------------------------
 * Streams.
 * ------------------------------------------------------------------------- */

/* One output, and where it goes. */
typedef struct export_line
{
    tb_wav_writer *writer; /* NULL for nowhere. */
    tb_noise noise;
    float left[BLOCK];
    float right[BLOCK];
} export_line;

typedef struct exporter
{
    tb_band *band;
    const tb_band_export_options *options;
    tb_band_export_report *report;
    tb_allocator allocator;
    export_line *lines;
    tb_sound_out *outputs;
    size_t line_count;
    float *frames; /* A block, interleaved. */
    float *dither; /* As long. */
    size_t sample_count;
    uint64_t
        quiet_frames; /* Since something was louder than a hush, in any output that is written. */
    float step;       /* Of the format, where it is dithered; or 0. */
} exporter;

static void prepare(exporter *work, size_t count)
{
    const tb_allocator *const from = &work->allocator;
    work->line_count = count;
    work->sample_count = BLOCK * work->options->channels;
    work->lines = (export_line *)tb_allocator_calloc(from, count, sizeof(export_line),
                                                     TB_ALIGN_OF(export_line));
    work->outputs = (tb_sound_out *)tb_allocator_calloc(from, count, sizeof(tb_sound_out),
                                                        TB_ALIGN_OF(tb_sound_out));
    work->frames =
        (float *)tb_allocator_calloc(from, work->sample_count, sizeof(float), TB_ALIGN_OF(float));
    work->dither =
        (float *)tb_allocator_calloc(from, work->sample_count, sizeof(float), TB_ALIGN_OF(float));
    if (!work->options->no_dither)
    {
        work->step = work->options->format == TB_SOUND_FORMAT_S16  ? 1.0f / 32768.0f
                     : work->options->format == TB_SOUND_FORMAT_U8 ? 1.0f / 128.0f
                                                                   : 0.0f;
    }
}

static void give_back(exporter *work)
{
    const tb_allocator *const from = &work->allocator;
    for (size_t index = 0; index < work->line_count; index++)
    {
        tb_wav_writer_close(work->lines[index].writer);
    }
    tb_allocator_free_array(from, work->lines, work->line_count, sizeof(export_line),
                            TB_ALIGN_OF(export_line));
    tb_allocator_free_array(from, work->outputs, work->line_count, sizeof(tb_sound_out),
                            TB_ALIGN_OF(tb_sound_out));
    tb_allocator_free_array(from, work->frames, work->sample_count, sizeof(float),
                            TB_ALIGN_OF(float));
    tb_allocator_free_array(from, work->dither, work->sample_count, sizeof(float),
                            TB_ALIGN_OF(float));
}

static tb_band_export_result fail_to_write(exporter *work, const tb_wav_error *error)
{
    return fail(work->report,
                error->result == TB_WAV_TOO_LARGE ? TB_BAND_EXPORT_TOO_LARGE
                                                  : TB_BAND_EXPORT_OUTPUT_FAILED,
                "the sound could not be written", error->reason);
}

static tb_band_export_result open_lines(exporter *work, tb_stream *const *streams)
{
    const tb_sound_spec spec = {.format = work->options->format,
                                .sample_rate = (uint32_t)work->band->rate,
                                .channels = work->options->channels};
    for (size_t index = 0; index < work->line_count; index++)
    {
        export_line *const line = &work->lines[index];
        tb_wav_error error = TB_ZERO;
        if (streams[index] == NULL)
        {
            continue;
        }
        if (tb_wav_writer_open(streams[index], &spec, &work->allocator, &line->writer, &error) !=
            TB_WAV_OK)
        {
            return fail_to_write(work, &error);
        }
        /* Each has a noise of its own, so that stems that are added do not add it up. */
        tb_noise_start(&line->noise, (uint32_t)index + 1);
        work->outputs[index] = TB_LITERAL(tb_sound_out){line->left, line->right};
    }
    return TB_BAND_EXPORT_OK;
}

/* Put the two sides of an output side by side, as the file has them. */
static void interleave(exporter *work, const export_line *line, size_t count)
{
    const uint32_t channels = work->options->channels;
    memset(work->frames, 0, count * channels * sizeof(float));
    tb_dsp_mix_channel(work->frames, channels, 0, line->left, channels == 1 ? 0.5f : 1.0f, count);
    tb_dsp_mix_channel(work->frames, channels, channels == 1 ? 0 : 1, line->right,
                       channels == 1 ? 0.5f : 1.0f, count);
}

/* Whether a block has anything that somebody might hear. */
static bool is_heard(const exporter *work, size_t samples)
{
    for (size_t index = 0; index < samples; index++)
    {
        if (fabsf(work->frames[index]) > HUSH)
        {
            return true;
        }
    }
    return false;
}

static void measure(exporter *work, size_t samples)
{
    tb_band_export_report *const report = work->report;
    for (size_t index = 0; index < samples; index++)
    {
        const float size = fabsf(work->frames[index]);
        report->peak = size > report->peak ? size : report->peak;
        report->clipped += size > 1.0f ? 1 : 0;
    }
}

/* Add a noise whose chances are a triangle of one step to each side. Silence stays silence. */
static void add_dither(exporter *work, export_line *line, size_t samples)
{
    for (size_t turn = 0; turn < 2; turn++)
    {
        tb_noise_render(&line->noise, TB_NOISE_WHITE, work->dither, samples);
        for (size_t index = 0; index < samples; index++)
        {
            if (work->frames[index] != 0.0f)
            {
                work->frames[index] += 0.5f * work->step * work->dither[index];
            }
        }
    }
}

static tb_band_export_result write_block(exporter *work, size_t count)
{
    const size_t samples = count * work->options->channels;
    bool heard = false;
    tb_band_process(work->band, work->outputs, work->line_count, count);
    for (size_t index = 0; index < work->line_count; index++)
    {
        export_line *const line = &work->lines[index];
        tb_wav_error error = TB_ZERO;
        if (line->writer == NULL)
        {
            continue;
        }
        interleave(work, line, count);
        heard = heard || is_heard(work, samples);
        if (index == 0)
        {
            measure(work, samples);
        }
        if (work->step > 0.0f)
        {
            add_dither(work, line, samples);
        }
        if (tb_wav_writer_write_floats(line->writer, work->frames, count, &error) != TB_WAV_OK)
        {
            return fail_to_write(work, &error);
        }
    }
    work->quiet_frames = heard ? 0 : work->quiet_frames + count;
    work->report->frames += count;
    return TB_BAND_EXPORT_OK;
}

static tb_band_export_result go_on(exporter *work, size_t count, double done)
{
    const tb_band_export_options *const options = work->options;
    if (options->cancel != NULL && tb_cancel_is_cancelled(options->cancel))
    {
        return fail(work->report, TB_BAND_EXPORT_CANCELLED, "the export was cancelled", "");
    }
    const tb_band_export_result result = write_block(work, count);
    if (result == TB_BAND_EXPORT_OK && options->on_progress != NULL)
    {
        options->on_progress(options->user, done);
    }
    return result;
}

static bool is_over(const exporter *work)
{
    tb_band_status status = TB_ZERO;
    tb_band_get_status(work->band, &status);
    return !status.playing &&
           (status.silent || (double)work->quiet_frames >= HUSH_SECONDS * (double)work->band->rate);
}

/* Render the piece, which has a number of frames, and its tail, which has so many at the most. */
static tb_band_export_result render(exporter *work, uint64_t frames, uint64_t most_tail)
{
    tb_band_export_result result = TB_BAND_EXPORT_OK;
    uint64_t tail = 0;
    for (uint64_t at = 0; at < frames && result == TB_BAND_EXPORT_OK;)
    {
        const size_t count = frames - at < BLOCK ? (size_t)(frames - at) : BLOCK;
        at += count;
        result = go_on(work, count, (double)at / (double)frames);
    }
    work->quiet_frames = 0;
    while (result == TB_BAND_EXPORT_OK && tail < most_tail && !is_over(work))
    {
        const size_t count = most_tail - tail < BLOCK ? (size_t)(most_tail - tail) : BLOCK;
        tail += count;
        result = go_on(work, count, 1.0);
    }
    work->report->tail = (double)tail / (double)work->band->rate;
    return result;
}

static tb_band_export_result finish_lines(exporter *work)
{
    for (size_t index = 0; index < work->line_count; index++)
    {
        tb_wav_writer *const writer = work->lines[index].writer;
        tb_wav_error error = TB_ZERO;
        if (writer != NULL && tb_wav_writer_finish(writer, &error) != TB_WAV_OK)
        {
            return fail_to_write(work, &error);
        }
        work->report->files += writer != NULL ? 1 : 0;
    }
    return TB_BAND_EXPORT_OK;
}

/* Begin the piece, and find how many frames it has. */
static tb_band_export_result begin(const exporter *work, const tb_sequence *piece, uint64_t *frames)
{
    const tb_band_export_options *const options = work->options;
    tb_band_export_report *const report = work->report;
    if (options->channels == 0 || options->channels > TB_SOUND_MAX_CHANNELS ||
        (size_t)options->format >= TB_SOUND_FORMAT_COUNT || work->line_count == 0)
    {
        return fail(report, TB_BAND_EXPORT_INVALID, "a WAV file has 1 to 32 channels of a format",
                    "");
    }
    const tb_band_result played = tb_band_play(work->band, piece);
    if (played != TB_BAND_OK)
    {
        return fail(report, played == TB_BAND_BUSY ? TB_BAND_EXPORT_BUSY : TB_BAND_EXPORT_TOO_LARGE,
                    "the band did not take the piece", tb_band_result_name(played));
    }
    tb_sequencer *const sequencer = tb_band_sequencer(work->band);
    (void)tb_sequencer_end_loop(sequencer);
    (void)tb_sequencer_set_speed(sequencer, 1.0);
    const double length = ceil(tb_sequencer_duration(sequencer, NULL) * (double)work->band->rate);
    if (length * (double)(tb_sound_format_size(options->format) * options->channels) > MOST_BYTES)
    {
        return fail(report, TB_BAND_EXPORT_TOO_LARGE, "the piece is longer than a WAV file holds",
                    "");
    }
    *frames = (uint64_t)length;
    return TB_BAND_EXPORT_OK;
}

tb_band_export_result tb_band_export_to(tb_band *band, const tb_sequence *piece,
                                        tb_stream *const *streams, size_t stream_count,
                                        const tb_band_export_options *options,
                                        tb_band_export_report *report)
{
    tb_band_export_report made = TB_ZERO;
    exporter work = TB_ZERO;
    uint64_t frames = 0;
    TB_ASSERT(band != NULL && piece != NULL);
    TB_ASSERT(streams != NULL || stream_count == 0);
    work.band = band;
    work.options = options != NULL ? options : &usual;
    work.report = &made;
    work.allocator = band->blocks.allocator;
    work.line_count = stream_count;
    tb_band_export_result result = begin(&work, piece, &frames);
    if (result == TB_BAND_EXPORT_OK)
    {
        const double asked = work.options->most_tail;
        const double tail = asked == 0.0 ? TB_BAND_EXPORT_TAIL : asked;
        prepare(&work, stream_count);
        result = open_lines(&work, streams);
        if (result == TB_BAND_EXPORT_OK)
        {
            result = render(&work, frames,
                            tail > 0.0 ? (uint64_t)fmin(tail * (double)band->rate, MOST_BYTES) : 0);
        }
        if (result == TB_BAND_EXPORT_OK)
        {
            result = finish_lines(&work);
        }
        give_back(&work);
    }
    if (result != TB_BAND_EXPORT_OK && tb_band_sequencer(band) != NULL)
    {
        (void)tb_sequencer_pause(tb_band_sequencer(band));
    }
    made.seconds = (double)made.frames / (double)band->rate;
    if (report != NULL)
    {
        *report = made;
    }
    return result;
}

/* ---------------------------------------------------------------------------
 * Files.
 * ------------------------------------------------------------------------- */

/* A file that is made beside where it goes. */
typedef struct export_file
{
    char *path;      /* Where it goes. */
    char *temporary; /* Where it is made; "" before it is and once it is moved. */
    size_t path_size;
    size_t temporary_size;
    tb_stream stream;
    bool is_open;
} export_file;

static const tb_sound_graph *graph_of(const tb_band *band)
{
    const tb_sound_rack *const rack = tb_band_rack(band);
    return rack != NULL ? tb_sound_rack_get_graph(rack) : NULL;
}

/* The name of an output of a graph, `master` being 0; or NULL past the last. */
static const char *output_name(const tb_sound_graph *graph, size_t output)
{
    const size_t count = graph != NULL ? tb_sound_graph_nodes(graph) : 0;
    for (size_t node = 0; node < count; node++)
    {
        const char *name = NULL;
        if (tb_sound_graph_node(graph, node, &name, NULL) != TB_SOUND_NODE_OUTPUT)
        {
            continue;
        }
        if (output == 0)
        {
            return name;
        }
        output--;
    }
    return NULL;
}

/* Write a name as a file may have it on any system: what is not a letter, a digit or more than
 * ASCII is a dash. */
static void make_plain(char *name)
{
    for (char *at = name; *at != '\0'; at++)
    {
        const char letter = *at;
        const bool is_kept = (letter >= 'a' && letter <= 'z') || (letter >= 'A' && letter <= 'Z') ||
                             (letter >= '0' && letter <= '9') || letter == '_' ||
                             (unsigned char)letter >= 0x80;
        *at = is_kept ? letter : '-';
    }
}

/* What a stem's file is called after the song: the number and the name of its part, or the name of
 * its output. */
static void name_stem(const tb_band *band, const char *output, char name[STEM_NAME_SIZE])
{
    for (size_t part = 0; part < tb_band_part_count(band); part++)
    {
        char stem[32] = {0};
        (void)tb_fmt_buffer(stem, sizeof(stem), "stem_%zu", part);
        if (tb_str_equal(stem, output))
        {
            char of[TB_BAND_NAME_SIZE] = {0};
            (void)tb_fmt_buffer(of, sizeof(of), "%s", tb_band_part_name(band, part));
            make_plain(of);
            (void)tb_fmt_buffer(name, STEM_NAME_SIZE, "-%zu%s%s", part + 1,
                                of[0] == '\0' ? "" : "-", of);
            return;
        }
    }
    (void)tb_fmt_buffer(name, STEM_NAME_SIZE, "-%s",
                        tb_str_equal(output, "stem_room") ? "room" : output);
}

/* Where the name of a file begins in its path. */
static size_t find_name(const char *path, size_t length)
{
    const bool has_two = tb_fs_native_style() == TB_PATH_WINDOWS;
    size_t at = length;
    while (at > 0 && path[at - 1] != '/' && !(has_two && path[at - 1] == '\\'))
    {
        at--;
    }
    return at;
}

/* Where a path's extension begins, which is its end where it has none. */
static size_t find_extension(const char *path, size_t length)
{
    const size_t name = find_name(path, length);
    for (size_t at = length; at > name; at--)
    {
        if (path[at - 1] == '.')
        {
            return at - 1;
        }
    }
    return length;
}

static bool name_file(const tb_allocator *from, export_file *file, const char *path,
                      const char *stem)
{
    const size_t length = tb_str_length(path);
    const size_t dot = find_extension(path, length);
    file->path_size = length + tb_str_length(stem) + 1;
    file->temporary_size = find_name(path, length) + TEMPORARY_SIZE + 2;
    file->path = (char *)tb_allocator_try_calloc(from, file->path_size, 1, 1);
    file->temporary = (char *)tb_allocator_try_calloc(from, file->temporary_size, 1, 1);
    if (file->path == NULL || file->temporary == NULL)
    {
        return false;
    }
    (void)tb_fmt_buffer(file->path, file->path_size, "%.*s%s%s", (int)dot, path, stem, path + dot);
    return true;
}

static tb_fs_result open_file(export_file *file)
{
    const size_t directory = find_name(file->path, tb_str_length(file->path));
    tb_file made = TB_ZERO;
    const tb_path_view parent = directory > 0 ? TB_LITERAL(tb_path_view){file->path, directory}
                                              : TB_LITERAL(tb_path_view){".", 1};
    tb_fs_result result = tb_fs_temp_file(parent, file->temporary, file->temporary_size, &made);
    if (result != TB_FS_OK)
    {
        file->temporary[0] = '\0';
        return result;
    }
    (void)tb_file_close(&made);
    result = tb_stream_open_file(tb_path_from_string(file->temporary),
                                 TB_FILE_WRITE | TB_FILE_TRUNCATE, NULL, &file->stream);
    file->is_open = result == TB_FS_OK;
    return result;
}

/* Close a file, and put it in its place when it is whole. */
static tb_fs_result close_file(export_file *file, bool is_whole)
{
    tb_fs_result result = TB_FS_OK;
    if (file->is_open)
    {
        file->is_open = false;
        if (tb_stream_close(&file->stream) != TB_STREAM_OK)
        {
            result = TB_FS_OS_ERROR;
        }
    }
    if (is_whole && result == TB_FS_OK)
    {
        result =
            tb_fs_rename(tb_path_from_string(file->temporary), tb_path_from_string(file->path));
        if (result == TB_FS_OK)
        {
            file->temporary[0] = '\0';
        }
    }
    return result;
}

static void forget_file(const tb_allocator *from, export_file *file)
{
    (void)close_file(file, false);
    if (file->temporary != NULL && file->temporary[0] != '\0')
    {
        (void)tb_fs_remove(tb_path_from_string(file->temporary));
    }
    tb_allocator_free_array(from, file->path, file->path_size, 1, 1);
    tb_allocator_free_array(from, file->temporary, file->temporary_size, 1, 1);
}

/* Name every file and make it. */
static tb_band_export_result make_files(const tb_band *band, const char *path, export_file *files,
                                        tb_stream **streams, size_t count,
                                        tb_band_export_report *report)
{
    const tb_sound_graph *const graph = graph_of(band);
    for (size_t index = 0; index < count; index++)
    {
        char stem[STEM_NAME_SIZE] = {0};
        if (index > 0)
        {
            name_stem(band, output_name(graph, index), stem);
        }
        if (!name_file(&band->blocks.allocator, &files[index], path, stem))
        {
            return fail(report, TB_BAND_EXPORT_NO_MEMORY, "no memory for the name of a file", "");
        }
        const tb_fs_result made = open_file(&files[index]);
        if (made != TB_FS_OK)
        {
            return fail(report,
                        made == TB_FS_NO_MEMORY ? TB_BAND_EXPORT_NO_MEMORY
                                                : TB_BAND_EXPORT_OUTPUT_FAILED,
                        files[index].path, tb_fs_result_name(made));
        }
        streams[index] = &files[index].stream;
    }
    return TB_BAND_EXPORT_OK;
}

static tb_band_export_result place_files(export_file *files, size_t count,
                                         tb_band_export_report *report)
{
    /* All are closed, which may fail, before the first is moved. */
    for (size_t index = 0; index < count; index++)
    {
        const tb_fs_result closed = close_file(&files[index], false);
        if (closed != TB_FS_OK)
        {
            return fail(report, TB_BAND_EXPORT_OUTPUT_FAILED, files[index].path,
                        tb_fs_result_name(closed));
        }
    }
    for (size_t index = 0; index < count; index++)
    {
        const tb_fs_result placed = close_file(&files[index], true);
        if (placed != TB_FS_OK)
        {
            return fail(report, TB_BAND_EXPORT_OUTPUT_FAILED, files[index].path,
                        tb_fs_result_name(placed));
        }
    }
    return TB_BAND_EXPORT_OK;
}

tb_band_export_result tb_band_export(tb_band *band, const tb_sequence *piece, const char *path,
                                     const tb_band_export_options *options,
                                     tb_band_export_report *report)
{
    tb_band_export_report made = TB_ZERO;
    const tb_band_export_options *const how = options != NULL ? options : &usual;
    size_t count = 1;
    TB_ASSERT(band != NULL && piece != NULL);
    TB_ASSERT(path != NULL);
    const tb_allocator *const from = &band->blocks.allocator;
    while (how->with_stems && output_name(graph_of(band), count) != NULL)
    {
        count++;
    }
    export_file *const files = (export_file *)tb_allocator_calloc(from, count, sizeof(export_file),
                                                                  TB_ALIGN_OF(export_file));
    tb_stream **const streams = (tb_stream **)tb_allocator_calloc(from, count, sizeof(tb_stream *),
                                                                  TB_ALIGN_OF(tb_stream *));
    tb_band_export_result result = make_files(band, path, files, streams, count, &made);
    if (result == TB_BAND_EXPORT_OK)
    {
        result = tb_band_export_to(band, piece, streams, count, how, &made);
    }
    if (result == TB_BAND_EXPORT_OK)
    {
        result = place_files(files, count, &made);
    }
    for (size_t index = 0; index < count; index++)
    {
        forget_file(from, &files[index]);
    }
    tb_allocator_free_array(from, files, count, sizeof(export_file), TB_ALIGN_OF(export_file));
    tb_allocator_free_array(from, streams, count, sizeof(tb_stream *), TB_ALIGN_OF(tb_stream *));
    if (report != NULL)
    {
        *report = made;
    }
    return result;
}

/* ---------------------------------------------------------------------------
 * Stems.
 * ------------------------------------------------------------------------- */

static bool has_node(const tb_sound_graph *graph, const char *wanted)
{
    for (size_t node = 0; node < tb_sound_graph_nodes(graph); node++)
    {
        const char *name = NULL;
        (void)tb_sound_graph_node(graph, node, &name, NULL);
        if (tb_str_equal(name, wanted))
        {
            return true;
        }
    }
    return false;
}

static tb_band_result add_stem(tb_sound_graph *graph, const char *from, const char *stem)
{
    if (!has_node(graph, from))
    {
        return TB_BAND_OK;
    }
    tb_sound_graph_result result = tb_sound_graph_add(graph, TB_SOUND_NODE_OUTPUT, stem);
    if (result == TB_SOUND_GRAPH_OK)
    {
        result = tb_sound_graph_send(graph, from, stem, 0.0f);
    }
    return result == TB_SOUND_GRAPH_OK          ? TB_BAND_OK
           : result == TB_SOUND_GRAPH_TOO_LARGE ? TB_BAND_TOO_LARGE
                                                : TB_BAND_INVALID;
}

tb_band_result tb_band_add_stems(const tb_band *band, tb_sound_graph *graph)
{
    TB_ASSERT(band != NULL && graph != NULL);
    tb_band_result result = TB_BAND_OK;
    for (size_t part = 0; part < tb_band_part_count(band) && result == TB_BAND_OK; part++)
    {
        char name[32] = {0};
        char stem[32] = {0};
        (void)tb_fmt_buffer(name, sizeof(name), "part_%zu", part);
        (void)tb_fmt_buffer(stem, sizeof(stem), "stem_%zu", part);
        result = add_stem(graph, name, stem);
    }
    return result == TB_BAND_OK ? add_stem(graph, "room", "stem_room") : result;
}
