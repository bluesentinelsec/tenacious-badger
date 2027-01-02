/* One small synthesizer, written three times: from the signal primitives
 * alone (with_primitives.c), on the library's band (with_a_band.c), and on
 * the band with an oscillator and a mix of its own (with_own_parts.c).
 *
 *     synth_three_ways three
 *
 * writes what each plays to three-1.wav, three-2.wav and three-3.wav, which
 * are the same music, and says what each cost the processor. Run it with
 * nothing else running: they take turns, so that a processor that changes its
 * speed changes it for all. */
#include "badger/cli.h"
#include "badger/fmt.h"
#include "badger/memory.h"
#include "badger/path.h"
#include "badger/platform.h"
#include "badger/process.h"
#include "badger/sort.h"
#include "badger/stream.h"
#include "badger/wav.h"
#include "tune.h"

#include <stdlib.h>

#define RATE 48000
#define FRAMES ((size_t)((TUNE_SECONDS + TUNE_TAIL_SECONDS) * RATE))
#define BLOCK 256
#define WAYS 3
#define ROUNDS 9

static const way *const ways[WAYS] = {&with_primitives, &with_a_band, &with_own_parts};

static const char *prefix = NULL;
static const tb_cli_option options[] = {
    {.name = "PREFIX",
     .text = &prefix,
     .required = true,
     .help = "What the three files' names begin with."},
};
static const tb_cli_command program = {
    .name = "synth_three_ways",
    .version = "0.1.0",
    .description = "Play a tune with one synthesizer written three ways.\n\n",
    .options = options,
    .option_count = TB_CLI_COUNT_OF(options)};

static bool write_file(size_t which, const float *samples)
{
    const tb_sound_spec spec = {.format = TB_SOUND_FORMAT_S16, .sample_rate = RATE, .channels = 2};
    char path[1024] = {0};
    tb_stream stream = {0};
    tb_wav_writer *writer = NULL;
    tb_wav_error error = {0};

    (void)tb_fmt_buffer(path, sizeof(path), "%s-%zu.wav", prefix, which + 1);
    const tb_fs_result opened =
        tb_stream_open_file(tb_path_from_string(path),
                            TB_FILE_WRITE | TB_FILE_CREATE | TB_FILE_TRUNCATE, NULL, &stream);
    if (opened != TB_FS_OK)
    {
        (void)tb_fmt_print_error("synth_three_ways: cannot write '%s': %s\n", path,
                                 tb_fs_result_name(opened));
        return false;
    }
    bool written = tb_wav_writer_open(&stream, &spec, NULL, &writer, &error) == TB_WAV_OK &&
                   tb_wav_writer_write_floats(writer, samples, FRAMES, &error) == TB_WAV_OK &&
                   tb_wav_writer_finish(writer, &error) == TB_WAV_OK;
    tb_wav_writer_close(writer);
    written = tb_stream_close(&stream) == TB_STREAM_OK && written;
    if (!written)
    {
        (void)tb_fmt_print_error("synth_three_ways: '%s' is not whole: %s\n", path, error.message);
    }
    return written;
}

/* Play the whole tune. The nanoseconds it took, or 0 when it cannot be. */
static uint64_t play(const way *by, float *samples)
{
    void *const state = by->make((float)RATE);

    if (state == NULL)
    {
        (void)tb_fmt_print_error("synth_three_ways: %s cannot be made\n", by->name);
        return 0;
    }
    const uint64_t began = tb_platform_clock_nanoseconds();
    for (size_t at = 0; at < FRAMES; at += BLOCK)
    {
        by->render(state, samples + at * 2, FRAMES - at < BLOCK ? FRAMES - at : BLOCK);
    }
    const uint64_t took = tb_platform_clock_nanoseconds() - began;
    by->release(state);
    return took > 0 ? took : 1;
}

static int compare_times(const void *one, const void *other, void *context)
{
    (void)context;
    const double first = *(const double *)one;
    const double second = *(const double *)other;

    return (first > second) - (first < second);
}

/* The middle of what the rounds gave, which one slow round does not move. */
static double middle(double *values)
{
    tb_sort(values, ROUNDS, sizeof(*values), compare_times, NULL);
    return values[ROUNDS / 2];
}

/* Every way in turn, round after round, and a file of each in the first. */
static bool measure(float *samples)
{
    static double times[WAYS][ROUNDS];
    static double ratios[WAYS][ROUNDS];

    for (size_t round = 0; round < ROUNDS; round++)
    {
        for (size_t index = 0; index < WAYS; index++)
        {
            const uint64_t took = play(ways[index], samples);
            if (took == 0 || (round == 0 && !write_file(index, samples)))
            {
                return false;
            }
            times[index][round] = (double)took;
            ratios[index][round] = (double)took / times[0][round];
        }
    }
    for (size_t index = 0; index < WAYS; index++)
    {
        const double share = middle(times[index]) * 1e-7 / (TUNE_SECONDS + TUNE_TAIL_SECONDS);
        (void)tb_fmt_print("%-12s %.3f%% of a core, %.2f times the first\n", ways[index]->name,
                           share, middle(ratios[index]));
    }
    return true;
}

static int play_all(void)
{
    float *const samples = tb_calloc(FRAMES * 2, sizeof(*samples));
    const bool measured = measure(samples);

    tb_free(samples);
    return measured ? EXIT_SUCCESS : EXIT_FAILURE;
}

int main(int count, char **values)
{
    tb_arguments arguments = TB_ARGUMENTS_INIT;
    tb_cli_outcome outcome = TB_CLI_OUTCOME_INIT;
    int status = EXIT_FAILURE;

    if (!tb_process_get_arguments(count, values, &arguments))
    {
        return EXIT_FAILURE;
    }
    if (tb_cli_parse(&program, arguments.count, arguments.values, &outcome) != TB_CLI_OK)
    {
        status = tb_cli_finish(&outcome);
    }
    else
    {
        status = play_all();
    }
    tb_process_release_arguments(&arguments);
    return status;
}
