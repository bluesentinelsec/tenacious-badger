/* A chiptune composer: a short tune for the sound chips of five machines,
 * which no machine had together, with effects, kept as a file that may be
 * changed by hand, and rendered to a WAV file.
 *
 *     chiptune tune.json tune.wav
 *
 * Where there is no tune.json the program composes one and writes it. What is
 * rendered is always what the file holds: change a note, or the name of a
 * track to that of another instrument, and run it again. */
#include "chiptune.h"

#include "badger/band_export.h"
#include "badger/cli.h"
#include "badger/file.h"
#include "badger/fmt.h"
#include "badger/path.h"
#include "badger/process.h"

#include <stdlib.h>

static const char *tune_path = NULL;
static const char *output_path = NULL;
static bool with_stems = false;
static const tb_cli_option options[] = {
    {.name = "TUNE",
     .text = &tune_path,
     .required = true,
     .help = "The tune, as JSON. It is composed where there is none."},
    {.name = "OUTPUT", .text = &output_path, .required = true, .help = "The WAV file to write."},
    {.long_name = "stems", .flag = &with_stems, .help = "Write a file for each track too."},
};
static const tb_cli_command program = {
    .name = "chiptune",
    .version = "0.1.0",
    .description = "Play a tune on the sound chips of old machines, to a WAV file.\n\n",
    .options = options,
    .option_count = TB_CLI_COUNT_OF(options)};

static int render(const tb_sequence *tune)
{
    const tb_band_export_options how = {
        .format = TB_SOUND_FORMAT_S16, .channels = 2, .with_stems = with_stems};
    tb_band_export_report report = {0};
    tb_band *const band = chiptune_gather(tune);

    if (band == NULL)
    {
        return EXIT_FAILURE;
    }
    const tb_band_export_result result = tb_band_export(band, tune, output_path, &how, &report);
    tb_band_destroy(band);
    if (result != TB_BAND_EXPORT_OK)
    {
        (void)tb_fmt_print_error("chiptune: %s\n", report.message);
        return EXIT_FAILURE;
    }
    (void)tb_fmt_print("%s: %zu tracks, %.2f seconds, peak %.2f, %zu files\n", output_path,
                       tb_sequence_track_count(tune), report.seconds, (double)report.peak,
                       report.files);
    return EXIT_SUCCESS;
}

static int run(void)
{
    tb_fs_info info = {0};
    int status = EXIT_FAILURE;

    if (tb_fs_query(tb_path_from_string(tune_path), &info) == TB_FS_NOT_FOUND)
    {
        tb_sequence *const composed = chiptune_compose();
        const bool saved = chiptune_save(composed, tune_path);
        tb_sequence_destroy(composed);
        if (!saved)
        {
            return EXIT_FAILURE;
        }
    }
    tb_sequence *const tune = chiptune_load(tune_path);
    if (tune != NULL)
    {
        status = render(tune);
        tb_sequence_destroy(tune);
    }
    return status;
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
        status = run();
    }
    tb_process_release_arguments(&arguments);
    return status;
}
