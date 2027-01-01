/* Damaged scores, and many threads at once. The lead sheets of
 * tests/data/musicxml are changed at random: a byte at a time, which mostly
 * breaks the XML, and a line at a time, which leaves XML that is wrong as music.
 * Each is read and played, or refused with a reason, and never read or written
 * out of bounds (run under AddressSanitizer). */
#include "badger/arena.h"
#include "badger/memory.h"
#include "badger/musicxml.h"
#include "badger/str.h"
#include "badger/test.h"
#include "badger/thread.h"

#include "test_data.h"

#include <string.h>

#define ROUNDS ((size_t)1500)
#define EXTRA ((size_t)4096)
#define THREADS ((size_t)4)
#define THREAD_ROUNDS ((size_t)20)

extern const tb_test_file tb_musicxml_files[];
extern const size_t tb_musicxml_files_count;

typedef struct damaged
{
    char *text;
    size_t length;
    size_t capacity;
} damaged;

/* Put bytes in place of some of a text, when there is room. */
static void replace(damaged *score, size_t at, size_t count, const char *bytes, size_t length)
{
    if (score->length - count + length > score->capacity)
    {
        return;
    }
    memmove(score->text + at + length, score->text + at + count, score->length - at - count);
    memcpy(score->text + at, bytes, length);
    score->length = score->length - count + length;
}

static void change_byte(damaged *score)
{
    static const char interesting[] = "<>/&;\"'= -0919.\x80\xFF\n";
    const size_t at = (size_t)tb_test_random_below(score->length);
    const char byte = interesting[tb_test_random_below(sizeof(interesting) - 1)];
    replace(score, at, (size_t)tb_test_random_below(2), &byte, (size_t)tb_test_random_below(2));
}

/* The line that holds a random place, its line feed counted. */
static size_t pick_line(const damaged *score, size_t *length)
{
    size_t start = (size_t)tb_test_random_below(score->length);
    size_t end = start;
    while (start > 0 && score->text[start - 1] != '\n')
    {
        start--;
    }
    while (end < score->length && score->text[end] != '\n')
    {
        end++;
    }
    *length = end - start + (end < score->length ? 1 : 0);
    return start;
}

/* Give the element of a line another value: `<duration>6</duration>`. */
static void change_value(damaged *score, size_t start, size_t length)
{
    static const char *const values[] = {"0",
                                         "1",
                                         "-1",
                                         "2",
                                         "7",
                                         "9223372036854775807",
                                         "0.000000000000000001",
                                         "99999",
                                         "",
                                         "G",
                                         "start",
                                         "stop",
                                         "quarter",
                                         "1024th",
                                         "major",
                                         "none",
                                         "P1",
                                         "1, 2",
                                         "percent",
                                         "65",
                                         "128"};
    const char *const value = values[tb_test_random_below(TB_TEST_COUNT_OF(values))];
    size_t from = start;
    size_t to = 0;
    while (from < start + length && score->text[from] != '>')
    {
        from++;
    }
    to = from + 1;
    while (to < start + length && score->text[to] != '<')
    {
        to++;
    }
    if (to < start + length)
    {
        replace(score, from + 1, to - from - 1, value, tb_str_length(value));
    }
}

static void change_line(damaged *score)
{
    char line[256];
    size_t length = 0;
    const size_t start = pick_line(score, &length);
    size_t ignored = 0;
    switch (tb_test_random_below(4))
    {
    case 0:
        replace(score, start, length, "", 0);
        break;
    case 1:
        /* Another place for it, or a second one. */
        if (length <= sizeof(line))
        {
            memcpy(line, score->text + start, length);
            replace(score, pick_line(score, &ignored), 0, line, length);
        }
        break;
    default:
        change_value(score, start, length);
        break;
    }
}

static bool is_note(size_t note, size_t count)
{
    return note == TB_MUSICXML_NO_NOTE || note < count;
}

/* Hold what was read to what every score must have. */
static void expect_sound(const tb_musicxml_score *score)
{
    const size_t measures = tb_musicxml_measure_count(score);
    for (size_t part = 0; part < tb_musicxml_part_count(score); part++)
    {
        size_t count = 0;
        size_t spans = 0;
        const tb_musicxml_note *const notes = tb_musicxml_notes(score, part, &count);
        const tb_musicxml_span *const slurs = tb_musicxml_slurs(score, part, &spans);
        for (size_t index = 0; index < count; index++)
        {
            TB_TEST_EXPECT_UINT(notes[index].measure, <, measures);
            TB_TEST_EXPECT(notes[index].duration.numerator >= 0);
            TB_TEST_EXPECT(is_note(notes[index].tied_to, count));
            TB_TEST_EXPECT(is_note(notes[index].tied_from, count));
            TB_TEST_EXPECT(index == 0 ||
                           tb_fraction_compare(notes[index - 1].onset, notes[index].onset) <= 0 ||
                           notes[index - 1].measure < notes[index].measure);
            (void)tb_musicxml_alter_in_force(score, part, index);
        }
        for (size_t index = 0; index < spans; index++)
        {
            TB_TEST_EXPECT(is_note(slurs[index].first_note, count));
            TB_TEST_EXPECT(is_note(slurs[index].last_note, count));
        }
    }
}

static void expect_reason(const tb_musicxml_error *error, tb_musicxml_result result, size_t length)
{
    TB_TEST_EXPECT_UINT(error->result, ==, result);
    TB_TEST_EXPECT(error->fault != TB_MUSICXML_FAULT_NONE);
    TB_TEST_EXPECT(error->reason[0] != '\0');
    TB_TEST_EXPECT_UINT(error->offset, <=, length);
}

/* Read and play a score. Returns whether it could be read. */
static bool try_score(const damaged *damage, tb_arena *arena)
{
    tb_musicxml_error error = TB_ZERO;
    tb_musicxml_playback playback = TB_ZERO;
    const tb_musicxml_score *score = NULL;
    tb_musicxml_result result = TB_MUSICXML_OK;
    /* In a block of its own size, so that one byte too far is seen. */
    char *const bytes = (char *)tb_malloc(damage->length > 0 ? damage->length : 1);
    memcpy(bytes, damage->text, damage->length);
    tb_arena_reset(arena);
    result = tb_musicxml_read(bytes, damage->length, NULL, arena, &score, &error);
    TB_TEST_EXPECT((result == TB_MUSICXML_OK) == (score != NULL));
    tb_free(bytes);
    if (score == NULL)
    {
        expect_reason(&error, result, damage->length);
        return false;
    }
    expect_sound(score);
    result = tb_musicxml_play(score, NULL, NULL, arena, &playback, &error);
    if (result != TB_MUSICXML_OK)
    {
        expect_reason(&error, result, damage->length);
    }
    for (size_t index = 1; index < playback.event_count; index++)
    {
        TB_TEST_EXPECT(playback.events[index - 1].seconds <= playback.events[index].seconds);
    }
    return true;
}

static void load(damaged *score, const tb_test_file *file)
{
    memcpy(score->text, file->bytes, file->length);
    score->length = file->length;
}

static damaged make_room(void)
{
    damaged score = TB_ZERO;
    for (size_t index = 0; index < tb_musicxml_files_count; index++)
    {
        const size_t length = tb_musicxml_files[index].length + EXTRA;
        score.capacity = length > score.capacity ? length : score.capacity;
    }
    score.text = (char *)tb_malloc(score.capacity);
    return score;
}

static const tb_test_file *pick_tune(size_t number)
{
    size_t index = number % tb_musicxml_files_count;
    while (!tb_str_ends_with(tb_musicxml_files[index].name, ".musicxml"))
    {
        index = (index + 1) % tb_musicxml_files_count;
    }
    return &tb_musicxml_files[index];
}

TB_TEST(musicxml_fuzz, damaged_bytes_are_refused_or_read)
{
    tb_arena *const arena = tb_arena_create(0);
    damaged score = make_room();
    for (size_t round = 0; round < ROUNDS; round++)
    {
        load(&score, pick_tune(round));
        for (size_t changes = 1 + (size_t)tb_test_random_below(3); changes > 0; changes--)
        {
            change_byte(&score);
        }
        TB_TEST_CONTEXT("round %zu", round);
        (void)try_score(&score, arena);
    }
    tb_free(score.text);
    tb_arena_destroy(arena);
}

TB_TEST(musicxml_fuzz, damaged_music_is_refused_or_read)
{
    tb_arena *const arena = tb_arena_create(0);
    damaged score = make_room();
    size_t read = 0;
    for (size_t round = 0; round < ROUNDS; round++)
    {
        load(&score, pick_tune(round));
        for (size_t changes = 1 + (size_t)tb_test_random_below(4); changes > 0; changes--)
        {
            change_line(&score);
        }
        TB_TEST_CONTEXT("round %zu", round);
        read += try_score(&score, arena) ? 1 : 0;
    }
    /* Changes that no score survived, or that changed nothing, would test little. */
    TB_TEST_EXPECT_UINT(read, >, ROUNDS / 20);
    TB_TEST_EXPECT_UINT(read, <, ROUNDS - ROUNDS / 20);
    tb_free(score.text);
    tb_arena_destroy(arena);
}

/* A file that ends too soon is never a shorter score. */
TB_TEST(musicxml_fuzz, a_score_cut_short_is_refused)
{
    tb_arena *const arena = tb_arena_create(0);
    damaged score = make_room();
    const tb_test_file *const file = pick_tune(0);
    /* Without what follows the root element's `>`, it is whole. */
    size_t whole = file->length;
    while (file->bytes[whole - 1] != '>')
    {
        whole--;
    }
    for (size_t length = 0; length < whole; length += 1 + (size_t)tb_test_random_below(16))
    {
        load(&score, file);
        score.length = length;
        TB_TEST_CONTEXT("%zu bytes", length);
        TB_TEST_EXPECT(!try_score(&score, arena));
    }
    tb_free(score.text);
    tb_arena_destroy(arena);
}

/* One score that many threads play, and others that each reads for itself. */
typedef struct reader
{
    const tb_musicxml_score *shared;
    const tb_test_file *file;
    size_t expected_events;
    double expected_duration;
    size_t wrong;
} reader;

static void play_and_compare(reader *self, const tb_musicxml_score *score, tb_arena *arena)
{
    tb_musicxml_playback playback = TB_ZERO;
    if (score == NULL ||
        tb_musicxml_play(score, NULL, NULL, arena, &playback, NULL) != TB_MUSICXML_OK ||
        playback.event_count != self->expected_events ||
        memcmp(&playback.duration, &self->expected_duration, sizeof(playback.duration)) != 0)
    {
        self->wrong++;
    }
}

static void read_and_play(void *argument)
{
    reader *const self = (reader *)argument;
    tb_arena *const arena = tb_arena_create(0);
    for (size_t round = 0; round < THREAD_ROUNDS; round++)
    {
        const tb_musicxml_score *score = NULL;
        tb_arena_reset(arena);
        (void)tb_musicxml_read(self->file->bytes, self->file->length, NULL, arena, &score, NULL);
        play_and_compare(self, score, arena);
        play_and_compare(self, self->shared, arena);
    }
    tb_arena_destroy(arena);
}

TB_TEST(musicxml_fuzz, threads_read_and_play_at_once)
{
    tb_arena *const arena = tb_arena_create(0);
    tb_thread threads[THREADS] = TB_ZERO;
    reader readers[THREADS] = TB_ZERO;
    reader expected = TB_ZERO;
    tb_musicxml_playback playback = TB_ZERO;
    expected.file = pick_tune(0);
    (void)tb_musicxml_read(expected.file->bytes, expected.file->length, NULL, arena,
                           &expected.shared, NULL);
    TB_TEST_REQUIRE(expected.shared != NULL);
    TB_TEST_REQUIRE_UINT(tb_musicxml_play(expected.shared, NULL, NULL, arena, &playback, NULL), ==,
                         TB_MUSICXML_OK);
    expected.expected_events = playback.event_count;
    expected.expected_duration = playback.duration;
    for (size_t index = 0; index < THREADS; index++)
    {
        readers[index] = expected;
        tb_thread_create(&threads[index], read_and_play, &readers[index]);
    }
    for (size_t index = 0; index < THREADS; index++)
    {
        tb_thread_join(&threads[index]);
        TB_TEST_EXPECT_UINT(readers[index].wrong, ==, 0);
    }
    tb_arena_destroy(arena);
}
