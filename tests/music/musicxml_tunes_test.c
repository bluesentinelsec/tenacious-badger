/* Whole lead sheets, read and played, against what was worked out by hand
 * (tests/data/musicxml/README.md): the chords with their tones, the order, the
 * tempos, and every note that sounds. */
#include "badger/arena.h"
#include "badger/fmt.h"
#include "badger/musicxml.h"
#include "badger/str.h"
#include "badger/test.h"

#include "test_data.h"

#define REPORT_CAPACITY ((size_t)4096)
#define NAME_CAPACITY ((size_t)128)
#define MUSIC ".musicxml"
#define EVENTS ".events.txt"
#define TUNE_COUNT ((size_t)3)

extern const tb_test_file tb_musicxml_files[];
extern const size_t tb_musicxml_files_count;

typedef struct report
{
    char text[REPORT_CAPACITY];
    size_t length;
} report;

#define WRITE(output, ...)                                                                         \
    ((output)->length += tb_fmt_buffer((output)->text + (output)->length,                          \
                                       sizeof((output)->text) - (output)->length, __VA_ARGS__))

static void write_fraction(report *output, tb_fraction value)
{
    WRITE(output, " %lld", (long long)value.numerator);
    if (value.denominator != 1)
    {
        WRITE(output, "/%lld", (long long)value.denominator);
    }
}

static void write_letter(report *output, char step, tb_fraction alter)
{
    WRITE(output, "%c", step);
    if (alter.numerator != 0)
    {
        WRITE(output, "%+lld", (long long)alter.numerator);
    }
}

static void write_chords(report *output, const tb_musicxml_score *score)
{
    size_t count = 0;
    const tb_musicxml_chord *const chords = tb_musicxml_chords(score, 0, &count);
    for (size_t index = 0; index < count; index++)
    {
        const tb_musicxml_chord *const chord = &chords[index];
        WRITE(output, "chord");
        write_fraction(output, chord->place.onset);
        write_fraction(output, chord->length);
        if (chord->kind != TB_MUSICXML_CHORD_NONE)
        {
            WRITE(output, " ");
            write_letter(output, chord->root_step, chord->root_alter);
        }
        WRITE(output, " %s", tb_musicxml_chord_kind_name(chord->kind));
        if (chord->bass_step != 0)
        {
            WRITE(output, " /");
            write_letter(output, chord->bass_step, chord->bass_alter);
        }
        for (size_t tone = 0; tone < chord->tone_count; tone++)
        {
            write_fraction(output, chord->tones[tone].semitones);
        }
        WRITE(output, "\n");
    }
}

static void write_playback(report *output, const tb_musicxml_score *score,
                           const tb_musicxml_playback *playback)
{
    size_t count = 0;
    const tb_musicxml_note *const notes = tb_musicxml_notes(score, 0, &count);
    for (size_t index = 0; index < playback->order.passage_count; index++)
    {
        const tb_musicxml_passage *const passage = &playback->order.passages[index];
        WRITE(output, "passage");
        write_fraction(output, passage->start);
        write_fraction(output, passage->end);
        WRITE(output, " time %u\n", (unsigned int)passage->time);
    }
    for (size_t index = 0; index < playback->tempo_count; index++)
    {
        WRITE(output, "tempo");
        write_fraction(output, playback->tempos[index].played);
        write_fraction(output, playback->tempos[index].tempo);
        WRITE(output, "\n");
    }
    for (size_t index = 0; index < playback->event_count; index++)
    {
        const tb_musicxml_event *const event = &playback->events[index];
        TB_TEST_REQUIRE_UINT(event->note, <, count);
        WRITE(output, "note");
        write_fraction(output, event->played);
        write_fraction(output, event->quarters);
        write_fraction(output, notes[event->note].sounding);
        WRITE(output, "\n");
    }
    WRITE(output, "milliseconds %lld\n", (long long)(playback->duration * 1000.0 + 0.5));
}

static const tb_test_file *find_events(const char *music)
{
    char name[NAME_CAPACITY] = {0};
    (void)tb_fmt_buffer(name, sizeof(name), "%.*s" EVENTS,
                        (int)(tb_str_length(music) - (sizeof(MUSIC) - 1)), music);
    for (size_t index = 0; index < tb_musicxml_files_count; index++)
    {
        if (tb_str_equal(tb_musicxml_files[index].name, name))
        {
            return &tb_musicxml_files[index];
        }
    }
    return NULL;
}

static void expect_tune(const tb_test_file *file, tb_arena *arena)
{
    report output = TB_ZERO;
    tb_musicxml_error error = TB_ZERO;
    tb_musicxml_playback playback = TB_ZERO;
    const tb_musicxml_score *score = NULL;
    const tb_test_file *const expected = find_events(file->name);
    TB_TEST_REQUIRE(expected != NULL);
    (void)tb_musicxml_read(file->bytes, file->length, NULL, arena, &score, &error);
    TB_TEST_CONTEXT("%s: %zu:%zu %s", file->name, error.line, error.column, error.reason);
    TB_TEST_REQUIRE(score != NULL);
    TB_TEST_REQUIRE_UINT(tb_musicxml_play(score, NULL, NULL, arena, &playback, &error), ==,
                         TB_MUSICXML_OK);
    write_chords(&output, score);
    write_playback(&output, score, &playback);
    TB_TEST_EXPECT_STRING(output.text, ==, (const char *)expected->bytes);
}

TB_TEST(musicxml_tunes, are_read_and_played_as_worked_out_by_hand)
{
    size_t tunes = 0;
    for (size_t index = 0; index < tb_musicxml_files_count; index++)
    {
        const char *const name = tb_musicxml_files[index].name;
        if (tb_str_ends_with(name, MUSIC))
        {
            tb_arena *const arena = tb_arena_create(0);
            expect_tune(&tb_musicxml_files[index], arena);
            tb_arena_destroy(arena);
            tunes++;
        }
    }
    TB_TEST_EXPECT_UINT(tunes, ==, TUNE_COUNT);
}
