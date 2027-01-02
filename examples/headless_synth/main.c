/* A synthesizer with no window, no device and no host: an instrument is read
 * from a file, plays a phrase that is written here, and is rendered to a WAV
 * file as fast as the processor can.
 *
 *     headless_synth headless_synth.data/glass-organ.json phrase.wav
 *
 * The instrument is data: change a number in its file and run it again. A file
 * with something wrong in it is refused with the line and the name of what is
 * wrong.
 *
 * API concepts, 5:
 *   1. a file read whole                     tb_fs_read_file
 *   2. a preset, which is an instrument      tb_instrument_preset_load
 *   3. a band, which plays instruments       tb_band_create, tb_band_add_preset
 *   4. a sequence, which is music as data    tb_sequence_create, tb_sequence_add_note
 *   5. an export, which renders it           tb_band_export */
#include "badger/band.h"
#include "badger/band_export.h"
#include "badger/cli.h"
#include "badger/fmt.h"
#include "badger/fs.h"
#include "badger/instrument.h"
#include "badger/path.h"
#include "badger/process.h"
#include "badger/sequence.h"

#include <stdlib.h>

#define MOST_PRESET_BYTES ((size_t)16 << 20)

/* Eighths of a phrase in A minor; each is held until the next of its line. */
static const struct
{
    int eighth;
    int length;
    float note;
} phrase[] = {{0, 8, 45.0f},  {0, 3, 69.0f},  {3, 1, 71.0f},  {4, 2, 72.0f},  {6, 2, 76.0f},
              {8, 8, 41.0f},  {8, 3, 74.0f},  {11, 1, 72.0f}, {12, 4, 69.0f}, {16, 8, 43.0f},
              {16, 3, 71.0f}, {19, 1, 72.0f}, {20, 2, 74.0f}, {22, 2, 79.0f}, {24, 8, 45.0f},
              {24, 8, 76.0f}, {24, 8, 72.0f}, {24, 8, 64.0f}};

static const char *preset_path = NULL;
static const char *output_path = NULL;
static const tb_cli_option options[] = {
    {.name = "PRESET",
     .text = &preset_path,
     .required = true,
     .help = "The instrument, as badger/instrument.h reads it."},
    {.name = "OUTPUT", .text = &output_path, .required = true, .help = "The WAV file to write."},
};
static const tb_cli_command program = {
    .name = "headless_synth",
    .version = "0.1.0",
    .description = "Play a phrase with an instrument and write it to a WAV file.\n\n",
    .options = options,
    .option_count = TB_CLI_COUNT_OF(options)};

static tb_instrument_preset *read_preset(const tb_instrument_types *types)
{
    tb_fs_buffer bytes = {0};
    tb_sound_file_error error = {0};
    tb_instrument_preset *preset = NULL;
    const tb_fs_result opened =
        tb_fs_read_file(tb_path_from_string(preset_path), NULL, MOST_PRESET_BYTES, &bytes);

    if (opened != TB_FS_OK)
    {
        (void)tb_fmt_print_error("headless_synth: cannot read '%s': %s\n", preset_path,
                                 tb_fs_result_name(opened));
        return NULL;
    }
    if (tb_instrument_preset_load(types, bytes.data, bytes.length, NULL, &preset, &error) !=
        TB_INSTRUMENT_OK)
    {
        (void)tb_fmt_print_error("%s:%zu:%zu: %s: %s\n", preset_path, error.line, error.column,
                                 error.where, error.message);
    }
    tb_fs_buffer_free(&bytes);
    return preset;
}

static tb_sequence *write_phrase(void)
{
    tb_sequence *const piece = tb_sequence_create(NULL);

    (void)tb_sequence_set_tempo(piece, tb_sequence_time(0, 1), 104.0);
    (void)tb_sequence_add_track(piece, "phrase", NULL);
    for (size_t index = 0; index < sizeof(phrase) / sizeof(phrase[0]); index++)
    {
        const tb_sequence_note note = {.at = tb_sequence_time(phrase[index].eighth, 2),
                                       .length = tb_sequence_time(phrase[index].length, 2),
                                       .note = phrase[index].note,
                                       .velocity = phrase[index].length > 1 ? 0.8f : 0.55f};
        (void)tb_sequence_add_note(piece, 0, &note);
    }
    return piece;
}

static int play(tb_band *band)
{
    const tb_band_export_options how = {.format = TB_SOUND_FORMAT_S16, .channels = 2};
    tb_band_export_report report = {0};
    tb_instrument_preset *const preset = read_preset(tb_band_types(band));

    if (preset == NULL)
    {
        return EXIT_FAILURE;
    }
    tb_sequence *const piece = write_phrase();
    (void)tb_band_add_preset(band, "phrase", preset, NULL);
    const tb_band_export_result result = tb_band_export(band, piece, output_path, &how, &report);
    if (result == TB_BAND_EXPORT_OK)
    {
        (void)tb_fmt_print("%s: %s, %.2f seconds, of which %.2f die away, peak %.2f\n", output_path,
                           tb_instrument_preset_name(preset), report.seconds, report.tail,
                           (double)report.peak);
    }
    else
    {
        (void)tb_fmt_print_error("headless_synth: %s\n", report.message);
    }
    tb_sequence_destroy(piece);
    tb_instrument_preset_destroy(preset);
    return result == TB_BAND_EXPORT_OK ? EXIT_SUCCESS : EXIT_FAILURE;
}

int main(int count, char **values)
{
    tb_arguments arguments = TB_ARGUMENTS_INIT;
    tb_cli_outcome outcome = TB_CLI_OUTCOME_INIT;
    tb_band *band = NULL;
    int status = EXIT_FAILURE;

    if (!tb_process_get_arguments(count, values, &arguments))
    {
        return EXIT_FAILURE;
    }
    if (tb_cli_parse(&program, arguments.count, arguments.values, &outcome) != TB_CLI_OK)
    {
        status = tb_cli_finish(&outcome);
    }
    else if (tb_band_create(NULL, &band) == TB_BAND_OK)
    {
        status = play(band);
        tb_band_destroy(band);
    }
    tb_process_release_arguments(&arguments);
    return status;
}
