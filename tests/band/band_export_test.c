/* A band rendered to files: what a device would hear and nothing else, its tail and its stems, the
 * same each time; and files that are whole or not there, whatever stops them. */
#include "badger/band_export.h"

#include "../instruments/instrument_play.h"

#include "badger/file.h"
#include "badger/fmt.h"
#include "badger/fs.h"
#include "badger/language.h"
#include "badger/str.h"
#include "badger/wav.h"

#include <string.h>

#define BEAT ((size_t)24000) /* Frames of a quarter, at 120 a minute. */
#define PATH_SIZE 700

static double pitch_of(double key)
{
    return 440.0 * pow(2.0, (key - 69.0) / 12.0);
}

/* A band of sines, and a piece of two quarters in which each part has one note, the second five
 * semitones up. */
typedef struct stage
{
    tb_band *band;
    tb_sequence *piece;
} stage;

static stage make_stage(size_t parts, float volume)
{
    static const char *const names[] = {"Bass / low", "lead", ""};
    stage made = TB_ZERO;
    tb_instrument_preset *const preset = preset_of_type("subtractive");
    make_plain(preset);
    set_choice(preset, "wave_1", "sine");
    set_value(preset, "volume", volume);
    TB_TEST_REQUIRE_UINT(tb_band_create(NULL, &made.band), ==, TB_BAND_OK);
    made.piece = tb_sequence_create(NULL);
    for (size_t part = 0; part < parts; part++)
    {
        const tb_sequence_note note = {.at = tb_sequence_time(0, 1),
                                       .length = tb_sequence_time(2, 1),
                                       .note = 60.0f + 5.0f * (float)part,
                                       .velocity = 1.0f};
        TB_TEST_REQUIRE_UINT(tb_band_add_preset(made.band, names[part], preset, NULL), ==,
                             TB_BAND_OK);
        TB_TEST_REQUIRE_UINT(tb_sequence_add_track(made.piece, "track", NULL), ==, TB_SEQUENCE_OK);
        TB_TEST_REQUIRE_UINT(tb_sequence_add_note(made.piece, part, &note), ==, TB_SEQUENCE_OK);
    }
    tb_instrument_preset_destroy(preset);
    return made;
}

static void strike(stage *made)
{
    tb_band_destroy(made->band);
    tb_sequence_destroy(made->piece);
}

/* Mix a stage in its usual room, with an output for each part. */
static void give_stems(const stage *made)
{
    tb_sound_graph *graph = NULL;
    TB_TEST_REQUIRE_UINT(tb_band_make_graph(made->band, &graph), ==, TB_BAND_OK);
    TB_TEST_REQUIRE_UINT(tb_band_add_stems(made->band, graph), ==, TB_BAND_OK);
    /* They are there already. */
    TB_TEST_EXPECT_UINT(tb_band_add_stems(made->band, graph), ==, TB_BAND_INVALID);
    TB_TEST_REQUIRE_UINT(tb_band_set_graph(made->band, graph), ==, TB_BAND_OK);
    tb_sound_graph_destroy(graph);
}

/* Export a stage to memory, and read what was written. */
static tb_sound *export_sound(const stage *made, const tb_band_export_options *options,
                              tb_band_export_report *report)
{
    tb_stream stream = TB_ZERO;
    tb_stream *streams[1] = {&stream};
    tb_sound *sound = NULL;
    size_t length = 0;
    tb_stream_open_buffer(NULL, &stream);
    TB_TEST_REQUIRE_UINT(tb_band_export_to(made->band, made->piece, streams, 1, options, report),
                         ==, TB_BAND_EXPORT_OK);
    const unsigned char *const bytes = tb_stream_buffer_bytes(&stream, &length);
    TB_TEST_REQUIRE_UINT(tb_wav_read(bytes, length, NULL, &sound, NULL), ==, TB_WAV_OK);
    (void)tb_stream_close(&stream);
    return sound;
}

/* ---------------------------------------------------------------------------
 * What is in a file.
 * ------------------------------------------------------------------------- */

/* A file has what a device would be given, sample for sample, in blocks of another size. */
TB_TEST(band_export, a_file_is_what_a_device_hears)
{
    static float heard[2 * 2 * BEAT];
    const tb_band_export_options options = {
        .format = TB_SOUND_FORMAT_F32, .channels = 2, .most_tail = TB_BAND_EXPORT_NO_TAIL};
    stage live = make_stage(2, -12.0f);
    stage written = make_stage(2, -12.0f);
    tb_band_export_report report = TB_ZERO;
    size_t length = 0;
    TB_TEST_REQUIRE_UINT(tb_band_play(live.band, live.piece), ==, TB_BAND_OK);
    for (size_t at = 0; at < 2 * BEAT; at += 375)
    {
        tb_band_render(live.band, heard + 2 * at, 375, 2);
    }
    tb_sound *const sound = export_sound(&written, &options, &report);
    TB_TEST_REQUIRE_UINT(tb_sound_frame_count(sound), ==, 2 * BEAT);
    TB_TEST_EXPECT_BYTES(tb_sound_samples(sound, &length), heard, sizeof(heard));
    TB_TEST_EXPECT_UINT(report.frames, ==, 2 * BEAT);
    TB_TEST_EXPECT_FLOAT_NEAR(report.seconds, 1.0, 1e-9);
    TB_TEST_EXPECT_FLOAT_NEAR(report.tail, 0.0, 1e-9);
    TB_TEST_EXPECT_UINT(report.files, ==, 1);
    TB_TEST_EXPECT_UINT(report.clipped, ==, 0);
    TB_TEST_EXPECT(report.peak > 0.1f && report.peak < 1.0f);
    TB_TEST_EXPECT_STRING(report.message, ==, "");
    tb_sound_destroy(sound);
    strike(&live);
    strike(&written);
}

/* The same piece on two bands that have just been made is the same file, dither and all. */
TB_TEST(band_export, a_piece_is_the_same_file_each_time)
{
    tb_band_export_options options = TB_BAND_EXPORT_OPTIONS_INIT;
    tb_sound *sounds[2] = {NULL, NULL};
    size_t lengths[2] = {0, 0};
    options.format = TB_SOUND_FORMAT_S16;
    for (size_t turn = 0; turn < 2; turn++)
    {
        stage made = make_stage(3, -12.0f);
        give_stems(&made);
        sounds[turn] = export_sound(&made, &options, NULL);
        strike(&made);
    }
    const void *const first = tb_sound_samples(sounds[0], &lengths[0]);
    const void *const second = tb_sound_samples(sounds[1], &lengths[1]);
    TB_TEST_REQUIRE_UINT(lengths[0], ==, lengths[1]);
    TB_TEST_EXPECT_BYTES(first, second, lengths[0]);
    tb_sound_destroy(sounds[0]);
    tb_sound_destroy(sounds[1]);
}

/* A room rings on after the last note, to its end or for as long as it is given. */
TB_TEST(band_export, the_tail_is_kept_until_it_has_died_away)
{
    tb_band_export_options options = TB_BAND_EXPORT_OPTIONS_INIT;
    tb_band_export_report report = TB_ZERO;
    stage made = make_stage(1, -12.0f);
    give_stems(&made);
    tb_sound *const all = export_sound(&made, &options, &report);
    TB_TEST_EXPECT(report.tail > 0.3);
    TB_TEST_EXPECT(report.tail < TB_BAND_EXPORT_TAIL);
    TB_TEST_EXPECT_FLOAT_NEAR(report.seconds, 1.0 + report.tail, 1e-6);
    TB_TEST_EXPECT_UINT(tb_sound_frame_count(all), ==, report.frames);
    float after = 0.0f;
    for (size_t frame = 2 * BEAT + 2400; frame < 2 * BEAT + 4800; frame++)
    {
        after = fmaxf(after, fabsf(tb_sound_get_sample(all, frame, 0)));
    }
    TB_TEST_EXPECT(after > 0.0001f);
    strike(&made);

    made = make_stage(1, -12.0f);
    give_stems(&made);
    options.most_tail = 0.1;
    tb_sound *const some = export_sound(&made, &options, &report);
    TB_TEST_EXPECT_UINT(tb_sound_frame_count(some), ==, 2 * BEAT + 4800);
    strike(&made);
    tb_sound_destroy(all);
    tb_sound_destroy(some);
}

/* An echo that takes half a minute to be silent takes less to be heard no more, and the silence
 * before one that comes late is not the end. */
TB_TEST(band_export, an_echo_is_waited_for_and_a_hush_is_not)
{
    tb_band_export_options options = TB_BAND_EXPORT_OPTIONS_INIT;
    tb_band_export_report report = TB_ZERO;
    tb_sound_graph *graph = NULL;
    stage made = make_stage(1, -12.0f);
    TB_TEST_REQUIRE_UINT(tb_band_make_graph(made.band, &graph), ==, TB_BAND_OK);
    TB_TEST_REQUIRE_UINT(
        tb_sound_graph_add_effect(graph, tb_instrument_types_effects(tb_band_types(made.band)),
                                  "delay", "echo"),
        ==, TB_SOUND_GRAPH_OK);
    TB_TEST_REQUIRE_UINT(tb_sound_graph_send(graph, "part_0", "echo", 0.0f), ==, TB_SOUND_GRAPH_OK);
    TB_TEST_REQUIRE_UINT(tb_sound_graph_send(graph, "echo", "master", 0.0f), ==, TB_SOUND_GRAPH_OK);
    tb_sound_graph_set(graph, tb_sound_graph_find(graph, "echo.time"), 1.9f);
    tb_sound_graph_set(graph, tb_sound_graph_find(graph, "echo.feedback"), 0.3f);
    TB_TEST_REQUIRE_UINT(tb_band_set_graph(made.band, graph), ==, TB_BAND_OK);
    options.most_tail = 120.0;
    tb_sound_destroy(export_sound(&made, &options, &report));
    TB_TEST_CONTEXT("a tail of %g seconds", report.tail);
    TB_TEST_EXPECT(report.tail > 12.0);
    TB_TEST_EXPECT(report.tail < 25.0);
    tb_sound_graph_destroy(graph);
    strike(&made);
}

/* One channel is the middle of both, and those past two are silent. */
TB_TEST(band_export, as_many_channels_as_are_asked_for)
{
    for (uint32_t channels = 1; channels <= 6; channels += 5)
    {
        const tb_band_export_options options = {.format = TB_SOUND_FORMAT_F32,
                                                .channels = channels,
                                                .most_tail = TB_BAND_EXPORT_NO_TAIL};
        stage made = make_stage(1, -12.0f);
        tb_sound *const sound = export_sound(&made, &options, NULL);
        tb_sound_spec spec = TB_ZERO;
        float last = 0.0f;
        tb_sound_get_spec(sound, &spec);
        TB_TEST_EXPECT_UINT(spec.channels, ==, channels);
        for (size_t frame = 0; frame < BEAT; frame++)
        {
            last = fmaxf(last, fabsf(tb_sound_get_sample(sound, frame, channels - 1)));
        }
        TB_TEST_EXPECT((last > 0.05f) == (channels == 1));
        tb_sound_destroy(sound);
        strike(&made);
    }
}

/* What is past full scale is counted, since whole numbers cannot hold it. */
TB_TEST(band_export, what_is_too_loud_is_counted)
{
    tb_band_export_options options = TB_BAND_EXPORT_OPTIONS_INIT;
    tb_band_export_report report = TB_ZERO;
    stage made = make_stage(3, 0.0f);
    tb_band_set_gain(made.band, 0, 4.0f);
    tb_sound_destroy(export_sound(&made, &options, &report));
    TB_TEST_EXPECT(report.peak > 1.0f);
    TB_TEST_EXPECT(report.clipped > 100);
    strike(&made);
}

/* A tone of less than half a step is nothing once rounded, and is there still, in noise, where the
 * noise was added first. */
TB_TEST(band_export, dither_keeps_what_is_very_quiet)
{
    static float samples[2 * BEAT];
    for (size_t turn = 0; turn < 2; turn++)
    {
        const tb_band_export_options options = {.format = TB_SOUND_FORMAT_S16,
                                                .channels = 1,
                                                .most_tail = TB_BAND_EXPORT_NO_TAIL,
                                                .no_dither = turn == 1};
        stage made = make_stage(1, -12.0f);
        tb_band_set_gain(made.band, 0, 1.0f / 16384.0f);
        tb_sound *const sound = export_sound(&made, &options, NULL);
        tb_sound_read_frames(sound, 0, 2 * BEAT, samples, 2 * BEAT);
        /* The gain is there by the second beat. */
        const float heard = tone(samples + BEAT, BEAT, pitch_of(60.0), RATE) * 32768.0f;
        TB_TEST_CONTEXT("heard %g of a step", (double)heard);
        TB_TEST_EXPECT((heard > 0.05f) == (turn == 0));
        TB_TEST_EXPECT((heard < 0.5f));
        tb_sound_destroy(sound);
        strike(&made);
    }
}

/* ---------------------------------------------------------------------------
 * Files.
 * ------------------------------------------------------------------------- */

typedef struct place
{
    char directory[512];
    char path[PATH_SIZE];
} place;

static void name_in(const place *where, const char *name, char path[PATH_SIZE])
{
    (void)tb_fmt_buffer(path, PATH_SIZE, "%s/%s", where->directory, name);
}

static place make_place(void)
{
    place where = TB_ZERO;
    TB_TEST_REQUIRE_UINT(tb_fs_temp_directory(TB_LITERAL(tb_path_view){NULL, 0}, where.directory,
                                              sizeof(where.directory)),
                         ==, TB_FS_OK);
    name_in(&where, "my.song.wav", where.path);
    return where;
}

/* Remove a place, and say how many files were in it. */
static size_t clear_place(const place *where)
{
    size_t count = 0;
    for (bool is_empty = false; !is_empty;)
    {
        tb_directory directory = TB_ZERO;
        char name[256] = {0};
        char path[PATH_SIZE] = {0};
        size_t required = 0;
        TB_TEST_REQUIRE_UINT(tb_directory_open(tb_path_from_string(where->directory), &directory),
                             ==, TB_FS_OK);
        const bool found = tb_directory_next(&directory, name, sizeof(name), &required) == TB_FS_OK;
        (void)tb_directory_close(&directory);
        is_empty = !found;
        if (found)
        {
            name_in(where, name, path);
            TB_TEST_REQUIRE_UINT(tb_fs_remove(tb_path_from_string(path)), ==, TB_FS_OK);
            count++;
        }
    }
    TB_TEST_EXPECT_UINT(tb_fs_remove(tb_path_from_string(where->directory)), ==, TB_FS_OK);
    return count;
}

static tb_sound *read_file(const char *path)
{
    tb_fs_buffer bytes = TB_ZERO;
    tb_sound *sound = NULL;
    TB_TEST_CONTEXT("%s", path);
    TB_TEST_REQUIRE_UINT(tb_fs_read_file(tb_path_from_string(path), NULL, (size_t)1 << 26, &bytes),
                         ==, TB_FS_OK);
    TB_TEST_REQUIRE_UINT(tb_wav_read(bytes.data, bytes.length, NULL, &sound, NULL), ==, TB_WAV_OK);
    tb_fs_buffer_free(&bytes);
    return sound;
}

static float heard_in(const place *where, const char *name, double key)
{
    static float samples[BEAT];
    char path[PATH_SIZE] = {0};
    name_in(where, name, path);
    tb_sound *const sound = read_file(path);
    tb_sound_spec spec = TB_ZERO;
    tb_sound_get_spec(sound, &spec);
    TB_TEST_REQUIRE(tb_sound_frame_count(sound) > 2 * BEAT);
    TB_TEST_EXPECT_UINT(spec.format, ==, TB_SOUND_FORMAT_S24);
    for (size_t frame = 0; frame < BEAT; frame++)
    {
        samples[frame] = tb_sound_get_sample(sound, frame, 0);
    }
    tb_sound_destroy(sound);
    return tone(samples + 4800, 9600, pitch_of(key), RATE);
}

/* Each part is in a file of its own, called after it, and the room that they share in another. */
TB_TEST(band_export, stems_are_files_beside_the_song)
{
    tb_band_export_options options = TB_BAND_EXPORT_OPTIONS_INIT;
    tb_band_export_report report = TB_ZERO;
    stage made = make_stage(3, -12.0f);
    const place where = make_place();
    give_stems(&made);
    options.with_stems = true;
    TB_TEST_REQUIRE_UINT(tb_band_export(made.band, made.piece, where.path, &options, &report), ==,
                         TB_BAND_EXPORT_OK);
    TB_TEST_EXPECT_UINT(report.files, ==, 5);
    TB_TEST_EXPECT(heard_in(&where, "my.song.wav", 60.0) > 0.05f);
    TB_TEST_EXPECT(heard_in(&where, "my.song.wav", 65.0) > 0.05f);
    TB_TEST_EXPECT(heard_in(&where, "my.song-1-Bass---low.wav", 60.0) > 0.05f);
    TB_TEST_EXPECT(heard_in(&where, "my.song-1-Bass---low.wav", 65.0) < 0.001f);
    TB_TEST_EXPECT(heard_in(&where, "my.song-2-lead.wav", 65.0) > 0.05f);
    TB_TEST_EXPECT(heard_in(&where, "my.song-2-lead.wav", 60.0) < 0.001f);
    TB_TEST_EXPECT(heard_in(&where, "my.song-3.wav", 70.0) > 0.05f);
    TB_TEST_EXPECT(heard_in(&where, "my.song-room.wav", 60.0) > 0.0005f);
    TB_TEST_EXPECT_UINT(clear_place(&where), ==, 5);
    strike(&made);
}

static void cancel_half_way(void *user, double done)
{
    if (done > 0.5)
    {
        (void)tb_cancel_request((tb_cancel *)user, TB_CANCEL_REQUESTED);
    }
}

/* An export that is stopped leaves the file that was there, and nothing beside it. */
TB_TEST(band_export, a_cancelled_export_leaves_what_was_there)
{
    tb_band_export_options options = TB_BAND_EXPORT_OPTIONS_INIT;
    tb_band_export_report report = TB_ZERO;
    tb_cancel *const cancel = tb_cancel_create(NULL);
    tb_fs_buffer bytes = TB_ZERO;
    stage made = make_stage(2, -12.0f);
    const place where = make_place();
    TB_TEST_REQUIRE_UINT(tb_fs_write_file(tb_path_from_string(where.path), "old", 3), ==, TB_FS_OK);
    give_stems(&made);
    options.with_stems = true;
    options.cancel = cancel;
    options.on_progress = cancel_half_way;
    options.user = cancel;
    TB_TEST_EXPECT_UINT(tb_band_export(made.band, made.piece, where.path, &options, &report), ==,
                        TB_BAND_EXPORT_CANCELLED);
    TB_TEST_EXPECT_UINT(report.result, ==, TB_BAND_EXPORT_CANCELLED);
    TB_TEST_EXPECT_STRING(report.message, ==, "the export was cancelled");
    TB_TEST_EXPECT(report.frames > BEAT && report.frames < 2 * BEAT);
    TB_TEST_EXPECT_UINT(report.files, ==, 0);
    TB_TEST_REQUIRE_UINT(tb_fs_read_file(tb_path_from_string(where.path), NULL, 100, &bytes), ==,
                         TB_FS_OK);
    TB_TEST_REQUIRE_UINT(bytes.length, ==, 3);
    TB_TEST_EXPECT_BYTES(bytes.data, "old", 3);
    tb_fs_buffer_free(&bytes);
    TB_TEST_EXPECT_UINT(clear_place(&where), ==, 1);
    tb_cancel_destroy(cancel);
    strike(&made);
}

/* ---------------------------------------------------------------------------
 * What is refused.
 * ------------------------------------------------------------------------- */

TB_TEST(band_export, what_cannot_be_written_says_why)
{
    unsigned char room[64] = {0};
    tb_band_export_options options = TB_BAND_EXPORT_OPTIONS_INIT;
    tb_band_export_report report = TB_ZERO;
    tb_stream stream = TB_ZERO;
    tb_stream *streams[1] = {&stream};
    stage made = make_stage(1, -12.0f);
    char path[PATH_SIZE] = {0};
    const place where = make_place();
    name_in(&where, "nowhere/song.wav", path);
    TB_TEST_EXPECT_UINT(tb_band_export(made.band, made.piece, path, NULL, &report), ==,
                        TB_BAND_EXPORT_OUTPUT_FAILED);
    TB_TEST_EXPECT(tb_str_find(report.message, 0, TB_STR_END, "nowhere/song.wav") !=
                   TB_STR_NOT_FOUND);
    /* A directory has the name. */
    TB_TEST_REQUIRE_UINT(tb_fs_make_directory(tb_path_from_string(where.path)), ==, TB_FS_OK);
    TB_TEST_EXPECT_UINT(tb_band_export(made.band, made.piece, where.path, NULL, &report), ==,
                        TB_BAND_EXPORT_OUTPUT_FAILED);
    TB_TEST_EXPECT_UINT(clear_place(&where), ==, 1);

    tb_stream_open_memory(room, sizeof(room), NULL, &stream);
    TB_TEST_EXPECT_UINT(tb_band_export_to(made.band, made.piece, streams, 1, NULL, &report), ==,
                        TB_BAND_EXPORT_OUTPUT_FAILED);
    options.channels = 33;
    TB_TEST_EXPECT_UINT(tb_band_export_to(made.band, made.piece, streams, 1, &options, &report), ==,
                        TB_BAND_EXPORT_INVALID);
    TB_TEST_EXPECT_UINT(tb_band_export_to(made.band, made.piece, NULL, 0, NULL, NULL), ==,
                        TB_BAND_EXPORT_INVALID);
    (void)tb_stream_close(&stream);
    strike(&made);
}

/* Nine hours of 24 bits in stereo are more than a WAV file says the size of, which is known before
 * any of it is rendered. */
TB_TEST(band_export, a_piece_longer_than_a_file_is_refused_at_once)
{
    tb_band_export_report report = TB_ZERO;
    tb_stream stream = TB_ZERO;
    tb_stream *streams[1] = {&stream};
    size_t length = 0;
    stage made = make_stage(1, -12.0f);
    TB_TEST_REQUIRE_UINT(tb_sequence_set_end(made.piece, tb_sequence_time(9 * 7200, 1)), ==,
                         TB_SEQUENCE_OK);
    tb_stream_open_buffer(NULL, &stream);
    TB_TEST_EXPECT_UINT(tb_band_export_to(made.band, made.piece, streams, 1, NULL, &report), ==,
                        TB_BAND_EXPORT_TOO_LARGE);
    TB_TEST_EXPECT_STRING(report.message, ==, "the piece is longer than a WAV file holds");
    (void)tb_stream_buffer_bytes(&stream, &length);
    TB_TEST_EXPECT_UINT(length, ==, 0);
    (void)tb_stream_close(&stream);
    /* Of pieces given to a band that has not rendered since, one more waits and the next may not.
     */
    TB_TEST_EXPECT_UINT(tb_band_play(made.band, made.piece), ==, TB_BAND_OK);
    TB_TEST_EXPECT_UINT(tb_band_export_to(made.band, made.piece, streams, 1, NULL, &report), ==,
                        TB_BAND_EXPORT_BUSY);
    strike(&made);
}
