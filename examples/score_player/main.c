/* A player of MusicXML: a score is read, given instruments, and played on the
 * default device, or rendered to a WAV file with no device at all; and written
 * again as MusicXML.
 *
 *     score_player score_player.data/badger-blues.musicxml
 *     score_player tune.mxl --wav tune.wav
 *     score_player tune.mxl --melody fusion-lead --tempo 90 --write copy.musicxml
 *
 * The score knows nothing of sound and the instruments nothing of scores. This
 * program joins them, in three steps which it could take apart:
 *   1. a score is read                       tb_musicxml_read
 *   2. it is performed, as a sequence        tb_score_perform
 *   3. its parts are given instruments       tb_score_add_parts
 * and then a band plays it, live or to a file. */
#include "badger/arena.h"
#include "badger/audio.h"
#include "badger/band.h"
#include "badger/band_export.h"
#include "badger/cli.h"
#include "badger/fmt.h"
#include "badger/fs.h"
#include "badger/musicxml.h"
#include "badger/musicxml_write.h"
#include "badger/path.h"
#include "badger/platform.h"
#include "badger/process.h"
#include "badger/score.h"
#include "badger/shutdown.h"
#include "badger/str.h"
#include "badger/text.h"

#include <stdbool.h>
#include <stdlib.h>

#define MOST_SCORE_BYTES ((size_t)64 << 20)
/* How often the bar is looked at, and what the facade is told has passed. */
#define STEP_SECONDS 0.02
#define STEP_NANOSECONDS 20000000u
#define MIXED_RATE 48000.0f

static const char *score_path = NULL;
static const char *wav_path = NULL;
static const char *copy_path = NULL;
static const char *melody = NULL;
static double tempo = 0.0;
static const tb_cli_option options[] = {
    {.name = "SCORE", .text = &score_path, .required = true, .help = "A .musicxml or .mxl file."},
    {.long_name = "wav",
     .name = "FILE",
     .text = &wav_path,
     .help = "Write a WAV file, and play nothing."},
    {.long_name = "write",
     .name = "FILE",
     .text = &copy_path,
     .help = "Write the score again, as .mxl where the name says so."},
    {.long_name = "melody",
     .name = "INSTRUMENT",
     .text = &melody,
     .help = "What plays the first part, by its name in the catalog, as jazz-guitar."},
    {.long_name = "tempo",
     .name = "QUARTERS",
     .number = &tempo,
     .help = "Quarters a minute where the score gives no tempo."},
};
static const tb_cli_command program = {.name = "score_player",
                                       .version = "0.1.0",
                                       .description =
                                           "Play a MusicXML score, or render it to a WAV file.\n\n",
                                       .options = options,
                                       .option_count = TB_CLI_COUNT_OF(options)};

/* A score and what is made of it. */
typedef struct player
{
    tb_arena *arena; /* Of the score and its order. */
    const tb_musicxml_score *score;
    tb_musicxml_order order;
    tb_sequence *piece;
    tb_band *band;
} player;

static bool complain_of_score(const tb_musicxml_error *error)
{
    (void)tb_fmt_print_error("%s:%zu:%zu: %s", score_path, error->line, error->column,
                             error->reason);
    if (error->element[0] != '\0')
    {
        (void)tb_fmt_print_error(", at <%s>", error->element);
    }
    (void)tb_fmt_print_error("\n");
    return false;
}

static bool read_score(player *state)
{
    tb_fs_buffer bytes = {0};
    tb_musicxml_error error = {0};
    const tb_fs_result opened =
        tb_fs_read_file(tb_path_from_string(score_path), NULL, MOST_SCORE_BYTES, &bytes);

    if (opened != TB_FS_OK)
    {
        (void)tb_fmt_print_error("score_player: cannot read '%s': %s\n", score_path,
                                 tb_fs_result_name(opened));
        return false;
    }
    const tb_musicxml_result read =
        tb_musicxml_read(bytes.data, bytes.length, NULL, state->arena, &state->score, &error);
    tb_fs_buffer_free(&bytes);
    return read == TB_MUSICXML_OK || complain_of_score(&error);
}

/* The first part is played by what was asked for, and the others by what is
 * nearest to what the score says. */
static const char *choose(void *user, const tb_musicxml_score *score, size_t part,
                          size_t instrument, const char *usual)
{
    (void)user;
    (void)score;
    (void)instrument;
    return part == 0 && melody != NULL ? melody : usual;
}

static bool perform(player *state)
{
    const tb_score_options how = {.playing = {.tempo = tempo}};
    tb_musicxml_error error = {0};

    if (tb_score_perform(state->score, &how, NULL, &state->piece, &error) != TB_MUSICXML_OK ||
        tb_musicxml_unfold(state->score, NULL, state->arena, &state->order, &error) !=
            TB_MUSICXML_OK)
    {
        return complain_of_score(&error);
    }
    return true;
}

static bool gather(player *state, float rate)
{
    tb_sound_graph *graph = NULL;
    tb_band_result result = tb_band_create(&(tb_band_options){.rate = rate}, &state->band);

    if (result == TB_BAND_OK)
    {
        result = tb_score_add_parts(state->band, state->score, choose, NULL);
    }
    if (result == TB_BAND_OK)
    {
        result = tb_band_make_graph(state->band, &graph);
    }
    if (result == TB_BAND_OK)
    {
        result = tb_band_set_graph(state->band, graph);
    }
    tb_sound_graph_destroy(graph);
    if (result != TB_BAND_OK)
    {
        (void)tb_fmt_print_error("score_player: no instruments could be found: %s\n",
                                 tb_band_result_name(result));
    }
    return result == TB_BAND_OK;
}

static void say_what_is_played(const player *state)
{
    const tb_musicxml_info *const info = tb_musicxml_info_of(state->score);

    (void)tb_fmt_print("%.*s, %zu bars\n", (int)info->title.length, info->title.bytes,
                       tb_musicxml_measure_count(state->score));
    for (size_t part = 0; part < tb_band_part_count(state->band); part++)
    {
        const tb_instrument *const plays = tb_band_instrument(state->band, part, 0);
        (void)tb_fmt_print("  %s: %s\n", tb_band_part_name(state->band, part),
                           tb_instrument_preset_name(tb_instrument_get_preset(plays)));
    }
    (void)tb_fmt_flush();
}

static bool render(player *state)
{
    const tb_band_export_options how = {.format = TB_SOUND_FORMAT_S16, .channels = 2};
    tb_band_export_report report = {0};

    if (tb_band_export(state->band, state->piece, wav_path, &how, &report) != TB_BAND_EXPORT_OK)
    {
        (void)tb_fmt_print_error("score_player: %s\n", report.message);
        return false;
    }
    (void)tb_fmt_print("%s: %.2f seconds, peak %.2f\n", wav_path, report.seconds,
                       (double)report.peak);
    return true;
}

/* The bar that holds a place in the score as it is written, from 1. */
static size_t bar_at(const player *state, tb_fraction written)
{
    const size_t count = tb_musicxml_measure_count(state->score);
    size_t bar = 1;

    for (size_t index = 1; index < count; index++)
    {
        tb_musicxml_measure measure = {0};
        tb_musicxml_measure_at(state->score, 0, index, &measure);
        if (tb_fraction_compare(measure.start, written) > 0)
        {
            break;
        }
        bar = index + 1;
    }
    return bar;
}

/* Say which bar is played, over what was said before. */
static void follow(const player *state, size_t *bar)
{
    const double quarters = tb_sequencer_position(tb_band_sequencer(state->band));
    const tb_fraction played = {(int64_t)(quarters * 1024.0), 1024};
    tb_fraction written = {0, 1};

    if (tb_musicxml_passage_at(&state->order, played, &written) != NULL &&
        bar_at(state, written) != *bar)
    {
        *bar = bar_at(state, written);
        (void)tb_fmt_print("\rbar %zu  ", *bar);
        (void)tb_fmt_flush();
    }
}

/* Play until it has died away, or until the user presses Ctrl+C. */
static bool play(player *state, tb_audio *audio)
{
    tb_band_status status = {.playing = true};
    size_t bar = 0;

    if (tb_audio_play_unit(audio, tb_band_render, state->band, NULL, NULL) != TB_AUDIO_OK ||
        tb_band_play(state->band, state->piece) != TB_BAND_OK)
    {
        (void)tb_fmt_print_error("score_player: the score could not be played\n");
        return false;
    }
    const bool listens = tb_shutdown_acquire() == TB_SHUTDOWN_OK;
    do
    {
        tb_platform_sleep(STEP_NANOSECONDS);
        tb_audio_update(audio, STEP_SECONDS);
        follow(state, &bar);
        tb_band_get_status(state->band, &status);
    } while ((bar == 0 || status.playing || !status.silent) &&
             tb_shutdown_requested() == TB_SHUTDOWN_NONE);
    if (listens)
    {
        tb_shutdown_release();
    }
    (void)tb_fmt_print("\n");
    return true;
}

static bool write_copy(const player *state)
{
    const bool packed = tb_text_ends_with(tb_text_from_cstr(copy_path), TB_TEXT(".mxl"));
    tb_stream file = {0};
    const tb_fs_result opened =
        tb_stream_open_file(tb_path_from_string(copy_path),
                            TB_FILE_WRITE | TB_FILE_CREATE | TB_FILE_TRUNCATE, NULL, &file);

    if (opened != TB_FS_OK)
    {
        (void)tb_fmt_print_error("score_player: cannot write '%s': %s\n", copy_path,
                                 tb_fs_result_name(opened));
        return false;
    }
    const tb_musicxml_result written = tb_musicxml_write(
        state->score, packed ? TB_MUSICXML_FILE_COMPRESSED : TB_MUSICXML_FILE_PLAIN, &file);
    const bool closed = tb_stream_close(&file) == TB_STREAM_OK;
    if (written != TB_MUSICXML_OK || !closed)
    {
        (void)tb_fmt_print_error("score_player: cannot write '%s'\n", copy_path);
        return false;
    }
    (void)tb_fmt_print("%s: the score again\n", copy_path);
    return true;
}

static bool run(player *state)
{
    tb_audio *audio = NULL;
    bool done = false;

    if (!read_score(state) || !perform(state) || (copy_path != NULL && !write_copy(state)))
    {
        return false;
    }
    if (wav_path != NULL)
    {
        if (gather(state, MIXED_RATE))
        {
            say_what_is_played(state);
            done = render(state);
        }
        return done;
    }
    if (tb_audio_open(&(tb_audio_options){.require_device = true, .stream_name = "Score player"},
                      &audio, NULL) != TB_AUDIO_OK)
    {
        (void)tb_fmt_print_error("score_player: there is no sound device; try --wav FILE\n");
        return false;
    }
    if (gather(state, (float)tb_audio_get_format(audio).sample_rate))
    {
        say_what_is_played(state);
        done = play(state, audio);
    }
    /* What makes the sound goes after the device that asks for it. */
    tb_audio_close(audio);
    return done;
}

int main(int count, char **values)
{
    tb_arguments arguments = TB_ARGUMENTS_INIT;
    tb_cli_outcome outcome = TB_CLI_OUTCOME_INIT;
    player state = {0};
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
        state.arena = tb_arena_create(0);
        status = run(&state) ? EXIT_SUCCESS : EXIT_FAILURE;
        tb_band_destroy(state.band);
        tb_sequence_destroy(state.piece);
        tb_arena_destroy(state.arena);
    }
    tb_process_release_arguments(&arguments);
    return status;
}
