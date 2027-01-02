/* What the composer promises, with no device: every track is heard, and a tune
 * that was saved and read again is the same music, sample for sample. */
#include "chiptune.h"

#include "badger/band_export.h"
#include "badger/fmt.h"
#include "badger/stream.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(expression) check((expression), #expression, __LINE__)

static int failures = 0;

static void check(bool passed, const char *expression, int line)
{
    if (!passed)
    {
        (void)tb_fmt_print_error("chiptune_test.c:%d: %s failed\n", line, expression);
        failures++;
    }
}

/* Render a tune to memory: a stream that the caller closes. */
static tb_stream render(const tb_sequence *tune)
{
    const tb_band_export_options how = {.format = TB_SOUND_FORMAT_S16, .channels = 2};
    tb_stream stream = {0};
    tb_stream *streams[1] = {&stream};
    tb_band_export_report report = {0};
    tb_band *const band = chiptune_gather(tune);

    tb_stream_open_buffer(NULL, &stream);
    CHECK(band != NULL);
    if (band != NULL)
    {
        CHECK(tb_band_export_to(band, tune, streams, 1, &how, &report) == TB_BAND_EXPORT_OK);
        CHECK(report.seconds > 14.0);
        CHECK(report.peak > 0.2f);
        CHECK(report.clipped == 0);
        tb_band_destroy(band);
    }
    return stream;
}

static void a_saved_tune_is_the_same_music(const tb_sequence *tune, const char *path)
{
    size_t before = 0;
    size_t after = 0;

    CHECK(chiptune_save(tune, path));
    tb_sequence *const loaded = chiptune_load(path);
    CHECK(loaded != NULL);
    if (loaded == NULL)
    {
        return;
    }
    tb_stream first = render(tune);
    tb_stream second = render(loaded);
    const unsigned char *const one = tb_stream_buffer_bytes(&first, &before);
    const unsigned char *const other = tb_stream_buffer_bytes(&second, &after);
    CHECK(before > 1000000 && before == after);
    CHECK(before == after && memcmp(one, other, before) == 0);
    (void)tb_stream_close(&first);
    (void)tb_stream_close(&second);
    tb_sequence_destroy(loaded);
}

/* Each instrument plays a bar alone. */
static void every_track_is_heard(const tb_sequence *tune)
{
    static float left[48000];
    static float right[48000];
    const tb_sound_out output = {left, right};

    for (size_t track = 0; track < tb_sequence_track_count(tune); track++)
    {
        tb_band *const band = chiptune_gather(tune);
        float most = 0.0f;
        CHECK(band != NULL);
        for (size_t part = 0; part < tb_band_part_count(band); part++)
        {
            tb_band_set_gain(band, part, part == track ? 1.0f : 0.0f);
        }
        CHECK(tb_band_play(band, tune) == TB_BAND_OK);
        tb_band_process(band, &output, 1, 48000);
        for (size_t frame = 4800; frame < 48000; frame++)
        {
            most = fmaxf(most, fabsf(left[frame]));
        }
        if (most < 0.01f)
        {
            (void)tb_fmt_print_error("%s is not heard\n", tb_sequence_track_name(tune, track));
        }
        CHECK(most >= 0.01f);
        tb_band_destroy(band);
    }
}

int main(int count, char **values)
{
    if (count != 2)
    {
        (void)tb_fmt_print_error("usage: chiptune_test FILE\n");
        return EXIT_FAILURE;
    }
    tb_sequence *const tune = chiptune_compose();
    a_saved_tune_is_the_same_music(tune, values[1]);
    every_track_is_heard(tune);
    tb_sequence_destroy(tune);
    return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
