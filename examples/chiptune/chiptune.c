#include "chiptune.h"

#include "badger/band_export.h"
#include "badger/fmt.h"
#include "badger/fs.h"
#include "badger/path.h"
#include "badger/sound_graph.h"
#include "badger/stream.h"

#include <stddef.h>

#define MOST_TUNE_BYTES ((size_t)16 << 20)
#define BARS 8
#define SIXTEENTHS 16
#define KICK 36.0f
#define SNARE 38.0f
#define CLOSED_HAT 42.0f
#define OPEN_HAT 46.0f

/* The tracks, by the instruments that play them: a Commodore 64 sings, a NES
 * has the bass, a Game Boy runs up and down the chords, a Super Nintendo's
 * strings hold them, and a Sega Genesis drums. */
enum
{
    LEAD,
    ARPEGGIO,
    STRINGS,
    BASS,
    DRUMS,
    TRACK_COUNT
};
static const char *const instruments[TRACK_COUNT] = {"c64-lead", "gameboy-lead", "snes-strings",
                                                     "nes-bass", "genesis-drums"};

/* A chord for each bar: its bass, and three notes above. */
static const float chords[BARS][4] = {{45.0f, 69.0f, 72.0f, 76.0f}, {41.0f, 69.0f, 72.0f, 77.0f},
                                      {48.0f, 67.0f, 72.0f, 76.0f}, {43.0f, 67.0f, 71.0f, 74.0f},
                                      {45.0f, 69.0f, 72.0f, 76.0f}, {41.0f, 69.0f, 72.0f, 77.0f},
                                      {38.0f, 69.0f, 74.0f, 77.0f}, {40.0f, 68.0f, 71.0f, 76.0f}};

/* The melody: where a note begins and how long it is, in sixteenths. */
static const struct
{
    int at;
    int length;
    float note;
} melody[] = {{0, 6, 76.0f},   {6, 2, 74.0f},   {8, 4, 72.0f},   {12, 4, 69.0f},  {16, 6, 72.0f},
              {22, 2, 74.0f},  {24, 8, 77.0f},  {32, 6, 79.0f},  {38, 2, 77.0f},  {40, 4, 76.0f},
              {44, 4, 72.0f},  {48, 12, 74.0f}, {60, 2, 71.0f},  {62, 2, 74.0f},  {64, 6, 76.0f},
              {70, 2, 81.0f},  {72, 4, 79.0f},  {76, 4, 76.0f},  {80, 6, 77.0f},  {86, 2, 76.0f},
              {88, 4, 74.0f},  {92, 4, 72.0f},  {96, 4, 74.0f},  {100, 4, 77.0f}, {104, 4, 81.0f},
              {108, 4, 79.0f}, {112, 4, 76.0f}, {116, 4, 71.0f}, {120, 8, 80.0f}, {128, 16, 81.0f},
              {128, 16, 76.0f}};

static void add(tb_sequence *tune, size_t track, int at, int length, float note, float velocity)
{
    const tb_sequence_note added = {.at = tb_sequence_time(at, 4),
                                    .length = tb_sequence_time(length, 4),
                                    .note = note,
                                    .velocity = velocity};
    (void)tb_sequence_add_note(tune, track, &added);
}

static void add_bar(tb_sequence *tune, int bar)
{
    const float *const chord = chords[bar];
    const int start = bar * SIXTEENTHS;

    for (int step = 0; step < SIXTEENTHS; step++)
    {
        /* Up the chord and down again. */
        static const int order[4] = {1, 2, 3, 2};
        add(tune, ARPEGGIO, start + step, 1, chord[order[step % 4]], step % 4 == 0 ? 0.7f : 0.5f);
        if (step % 2 == 0)
        {
            add(tune, BASS, start + step, step % 4 == 0 ? 2 : 1,
                chord[0] + (step % 8 == 6 ? 12.0f : 0.0f), 0.8f);
            add(tune, DRUMS, start + step, 1, step == 14 ? OPEN_HAT : CLOSED_HAT,
                step % 4 == 0 ? 0.6f : 0.4f);
        }
    }
    for (int tone = 1; tone < 4; tone++)
    {
        add(tune, STRINGS, start, SIXTEENTHS, chord[tone] - 12.0f, 0.5f);
    }
    add(tune, DRUMS, start, 1, KICK, 0.9f);
    add(tune, DRUMS, start + 10, 1, KICK, 0.7f);
    add(tune, DRUMS, start + 4, 1, SNARE, 0.8f);
    add(tune, DRUMS, start + 12, 1, SNARE, 0.8f);
}

tb_sequence *chiptune_compose(void)
{
    tb_sequence *const tune = tb_sequence_create(NULL);

    (void)tb_sequence_set_tempo(tune, tb_sequence_time(0, 1), 132.0);
    for (size_t track = 0; track < TRACK_COUNT; track++)
    {
        (void)tb_sequence_add_track(tune, instruments[track], NULL);
    }
    for (size_t index = 0; index < sizeof(melody) / sizeof(melody[0]); index++)
    {
        add(tune, LEAD, melody[index].at, melody[index].length, melody[index].note, 0.8f);
    }
    /* The last note of the melody bends up to where it goes. */
    const tb_sequence_change bend = {.at = tb_sequence_time(128, 4),
                                     .length = tb_sequence_time(1, 2),
                                     .kind = TB_MUSIC_BEND,
                                     .from = -2.0f,
                                     .value = 0.0f};
    (void)tb_sequence_add_change(tune, LEAD, &bend);
    for (int bar = 0; bar < BARS; bar++)
    {
        add_bar(tune, bar);
    }
    add(tune, BASS, 128, 8, 45.0f, 0.9f);
    add(tune, DRUMS, 128, 1, KICK, 1.0f);
    return tune;
}

bool chiptune_save(const tb_sequence *tune, const char *path)
{
    tb_stream file = {0};
    const tb_fs_result opened = tb_stream_open_file(
        tb_path_from_string(path), TB_FILE_WRITE | TB_FILE_CREATE | TB_FILE_TRUNCATE, NULL, &file);

    if (opened != TB_FS_OK)
    {
        (void)tb_fmt_print_error("chiptune: cannot write '%s': %s\n", path,
                                 tb_fs_result_name(opened));
        return false;
    }
    const tb_sequence_result saved = tb_sequence_save(tune, &file);
    const bool closed = tb_stream_close(&file) == TB_STREAM_OK;
    if (saved != TB_SEQUENCE_OK || !closed)
    {
        (void)tb_fmt_print_error("chiptune: cannot write '%s'\n", path);
    }
    return saved == TB_SEQUENCE_OK && closed;
}

tb_sequence *chiptune_load(const char *path)
{
    tb_fs_buffer bytes = {0};
    tb_sound_file_error error = {0};
    tb_sequence *tune = NULL;
    const tb_fs_result opened =
        tb_fs_read_file(tb_path_from_string(path), NULL, MOST_TUNE_BYTES, &bytes);

    if (opened != TB_FS_OK)
    {
        (void)tb_fmt_print_error("chiptune: cannot read '%s': %s\n", path,
                                 tb_fs_result_name(opened));
        return NULL;
    }
    if (tb_sequence_load((const char *)bytes.data, bytes.length, NULL, &tune, &error) !=
        TB_SEQUENCE_OK)
    {
        (void)tb_fmt_print_error("%s:%zu:%zu: %s: %s\n", path, error.line, error.column,
                                 error.where, error.message);
    }
    tb_fs_buffer_free(&bytes);
    return tune;
}

/* The usual mix, with an echo after the first part and a bit crusher beside
 * the last. What is added to it is two nodes and how loud each is sent to. */
static bool mix(tb_band *band, size_t parts)
{
    const tb_effect_types *const effects = tb_instrument_types_effects(tb_band_types(band));
    tb_sound_graph *graph = NULL;
    char last[32] = {0};

    if (tb_band_make_graph(band, &graph) != TB_BAND_OK)
    {
        return false;
    }
    (void)tb_fmt_buffer(last, sizeof(last), "part_%zu", parts - 1);
    const bool made =
        tb_sound_graph_add_effect(graph, effects, "delay", "echo") == TB_SOUND_GRAPH_OK &&
        tb_sound_graph_add_effect(graph, effects, "crusher", "crunch") == TB_SOUND_GRAPH_OK &&
        tb_sound_graph_send(graph, "part_0", "echo", -9.0f) == TB_SOUND_GRAPH_OK &&
        tb_sound_graph_send(graph, "echo", "room", 0.0f) == TB_SOUND_GRAPH_OK &&
        tb_sound_graph_send(graph, last, "crunch", -10.0f) == TB_SOUND_GRAPH_OK &&
        tb_sound_graph_send(graph, "crunch", "room", 0.0f) == TB_SOUND_GRAPH_OK;
    /* Each track may be written to a file of its own. */
    const bool set = made && tb_band_add_stems(band, graph) == TB_BAND_OK &&
                     tb_band_set_graph(band, graph) == TB_BAND_OK;
    tb_sound_graph_destroy(graph);
    return set;
}

tb_band *chiptune_gather(const tb_sequence *tune)
{
    const size_t parts = tb_sequence_track_count(tune);
    tb_band *band = NULL;

    if (parts == 0 || tb_band_create(NULL, &band) != TB_BAND_OK)
    {
        (void)tb_fmt_print_error("chiptune: there is nothing to play\n");
        return NULL;
    }
    for (size_t part = 0; part < parts; part++)
    {
        const char *const name = tb_sequence_track_name(tune, part);
        const tb_band_result added = tb_band_add(band, name, name, NULL);
        if (added != TB_BAND_OK)
        {
            (void)tb_fmt_print_error("chiptune: no instrument '%s': %s\n", name,
                                     tb_band_result_name(added));
            tb_band_destroy(band);
            return NULL;
        }
    }
    if (!mix(band, parts))
    {
        (void)tb_fmt_print_error("chiptune: the mix could not be made\n");
        tb_band_destroy(band);
        return NULL;
    }
    return band;
}
