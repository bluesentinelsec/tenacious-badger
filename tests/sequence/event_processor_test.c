/* What changes notes on their way: the registry, the transposer and the arpeggiator. */
#include "badger/event_processor.h"

#include "badger/test.h"

#include "badger/language.h"
#include "badger/memory.h"
#include "badger/str.h"

#include <math.h>

#define QUARTER ((size_t)24000)
#define MOST_HEARD ((size_t)4096)

typedef struct heard_note
{
    size_t frame;
    tb_music_event event;
} heard_note;

typedef struct heard_notes
{
    heard_note notes[MOST_HEARD];
    size_t count;
} heard_notes;

static heard_notes heard;

static tb_music_clock clock_at(size_t frame, bool running)
{
    return TB_LITERAL(tb_music_clock){.quarters = (double)frame / (double)QUARTER,
                                      .quarters_per_frame = 1.0 / (double)QUARTER,
                                      .running = running};
}

/* Run some frames in blocks, from events whose frames count from the first. */
static void run(tb_event_processor *processor, const tb_music_event *events, size_t count,
                size_t frames, size_t block, bool running)
{
    size_t next = 0;
    heard.count = 0;
    for (size_t at = 0; at < frames; at += block)
    {
        const size_t length = frames - at < block ? frames - at : block;
        const tb_music_clock clock = clock_at(at, running);
        tb_music_event given[64] = TB_ZERO;
        size_t given_count = 0;
        size_t result_count = 0;
        while (next < count && events[next].frame < at + length && given_count < 64)
        {
            given[given_count] = events[next];
            given[given_count].frame -= (uint32_t)at;
            given_count++;
            next++;
        }
        const tb_music_event *const results =
            tb_event_processor_run(processor, &clock, given, given_count, length, &result_count);
        for (size_t index = 0; index < result_count && heard.count < MOST_HEARD; index++)
        {
            TB_TEST_EXPECT(index == 0 || results[index].frame >= results[index - 1].frame);
            heard.notes[heard.count].frame = at + results[index].frame;
            heard.notes[heard.count].event = results[index];
            heard.count++;
        }
    }
}

/* The note begun as the `index`th; one of no frame if there is none. */
static heard_note begun(size_t index)
{
    for (size_t at = 0; at < heard.count; at++)
    {
        if (heard.notes[at].event.kind == TB_MUSIC_NOTE_ON)
        {
            if (index == 0)
            {
                return heard.notes[at];
            }
            index--;
        }
    }
    return TB_LITERAL(heard_note){.frame = SIZE_MAX};
}

static size_t end_of(uint32_t id)
{
    for (size_t at = 0; at < heard.count; at++)
    {
        if (heard.notes[at].event.kind == TB_MUSIC_NOTE_OFF && heard.notes[at].event.id == id)
        {
            return heard.notes[at].frame;
        }
    }
    return SIZE_MAX;
}

static tb_event_processor *arpeggiator_of(float rate, const char *order, float gate, float octaves)
{
    tb_event_processor *const made =
        tb_event_processor_create(tb_event_processor_type_arpeggiator(), NULL, NULL);
    static const char *const orders[] = {"up", "down", "up_down", "played", "random"};
    tb_event_processor_set(made, tb_event_processor_find(made, "rate"), rate);
    tb_event_processor_set(made, tb_event_processor_find(made, "gate"), gate);
    tb_event_processor_set(made, tb_event_processor_find(made, "octaves"), octaves);
    for (size_t index = 0; index < 5; index++)
    {
        if (tb_str_equal(order, orders[index]))
        {
            tb_event_processor_set(made, tb_event_processor_find(made, "order"), (float)index);
        }
    }
    return made;
}

static void name_nothing(const tb_event_block *block)
{
    (void)block;
}

TB_TEST(event_processor, types_are_registered_found_and_removed)
{
    static const tb_event_processor_type own = {
        .name = "echo", .label = "Echo", .version = 1, .process = name_nothing};
    tb_event_processor_type wrong = own;
    tb_event_processor_types *const types = tb_event_processor_types_create(NULL);
    TB_TEST_EXPECT_UINT(tb_event_processor_types_count(types), ==, 2);
    TB_TEST_EXPECT_POINTER(tb_event_processor_types_find(types, "transposer"), ==,
                           tb_event_processor_type_transposer());
    TB_TEST_EXPECT_INT(tb_event_processor_types_add(types, &own), ==, TB_EVENT_PROCESSOR_OK);
    TB_TEST_EXPECT_INT(tb_event_processor_types_add(types, &own), ==, TB_EVENT_PROCESSOR_DUPLICATE);
    TB_TEST_EXPECT_POINTER(tb_event_processor_types_at(types, 2), ==, &own);
    wrong.name = "No Name";
    TB_TEST_EXPECT_INT(tb_event_processor_types_add(types, &wrong), ==, TB_EVENT_PROCESSOR_INVALID);
    TB_TEST_EXPECT_INT(tb_event_processor_types_remove(types, "arpeggiator"), ==,
                       TB_EVENT_PROCESSOR_OK);
    TB_TEST_EXPECT_INT(tb_event_processor_types_remove(types, "arpeggiator"), ==,
                       TB_EVENT_PROCESSOR_NOT_FOUND);
    TB_TEST_EXPECT_POINTER(tb_event_processor_types_find(types, "arpeggiator"), ==, NULL);
    tb_event_processor_types_destroy(types);
    tb_event_processor_types_destroy(NULL);
}

TB_TEST(event_processor, the_transposer_moves_notes_and_nothing_else)
{
    tb_event_processor *const processor =
        tb_event_processor_create(tb_event_processor_type_transposer(), NULL, NULL);
    const tb_music_event events[] = {
        tb_music_note_on(0, 1, 60.0f, 0.5f),
        tb_music_note_on(10, 2, 125.0f, 0.5f),
        tb_music_note_on(20, 3, 30.0f, 0.5f),
        tb_music_control(30, TB_MUSIC_BEND, 2.0f),
        tb_music_note_off(40, 1),
    };
    tb_event_processor_set(processor, tb_event_processor_find(processor, "semitones"), 7.0f);
    tb_event_processor_set(processor, tb_event_processor_find(processor, "cents"), 50.0f);
    tb_event_processor_set(processor, tb_event_processor_find(processor, "lowest"), 40.0f);
    TB_TEST_EXPECT_FLOAT(tb_event_processor_get(processor, 0), ==, 7.0f);
    run(processor, events, TB_TEST_COUNT_OF(events), 100, 100, true);
    TB_TEST_REQUIRE(heard.count == 5);
    TB_TEST_EXPECT_FLOAT(heard.notes[0].event.note, ==, 67.5f);
    /* Above the highest there is, it is an octave lower. */
    TB_TEST_EXPECT_FLOAT(heard.notes[1].event.note, ==, 120.5f);
    TB_TEST_EXPECT_FLOAT(heard.notes[2].event.note, ==, 30.0f);
    TB_TEST_EXPECT_FLOAT(heard.notes[3].event.value, ==, 2.0f);
    TB_TEST_EXPECT_UINT(heard.notes[4].event.id, ==, 1);
    tb_event_processor_destroy(processor);
    tb_event_processor_destroy(NULL);
}

static const tb_music_event chord[] = {
    {.kind = TB_MUSIC_NOTE_ON, .frame = 0, .id = 1, .note = 64.0f, .value = 0.5f},
    {.kind = TB_MUSIC_NOTE_ON, .frame = 0, .id = 2, .note = 60.0f, .value = 0.7f},
    {.kind = TB_MUSIC_NOTE_ON, .frame = 0, .id = 3, .note = 67.0f, .value = 0.9f},
};

TB_TEST(event_processor, the_arpeggiator_plays_in_each_order)
{
    static const char *const orders[] = {"up", "down", "up_down", "played"};
    static const float notes[4][8] = {
        {60.0f, 64.0f, 67.0f, 72.0f, 76.0f, 79.0f, 60.0f, 64.0f},
        {79.0f, 76.0f, 72.0f, 67.0f, 64.0f, 60.0f, 79.0f, 76.0f},
        {60.0f, 64.0f, 67.0f, 72.0f, 76.0f, 79.0f, 76.0f, 72.0f},
        {64.0f, 60.0f, 67.0f, 76.0f, 72.0f, 79.0f, 64.0f, 60.0f},
    };
    for (size_t order = 0; order < 4; order++)
    {
        tb_event_processor *const processor = arpeggiator_of(4.0f, orders[order], 0.5f, 2.0f);
        run(processor, chord, 3, 2 * QUARTER, 512, true);
        for (size_t index = 0; index < 8; index++)
        {
            const heard_note one = begun(index);
            TB_TEST_CONTEXT("%s, note %zu", orders[order], index);
            TB_TEST_EXPECT_UINT(one.frame, ==, index * 6000);
            TB_TEST_EXPECT_FLOAT(one.event.note, ==, notes[order][index]);
            TB_TEST_EXPECT_UINT(end_of(one.event.id), ==, index * 6000 + 3000);
        }
        tb_event_processor_destroy(processor);
    }
}

TB_TEST(event_processor, random_order_is_the_same_each_time)
{
    float first[16] = {0};
    for (size_t pass = 0; pass < 2; pass++)
    {
        tb_event_processor *const processor = arpeggiator_of(4.0f, "random", 0.5f, 1.0f);
        tb_event_processor_set(processor, 1, 4.0f);
        size_t different = 0;
        run(processor, chord, 3, 4 * QUARTER, pass == 0 ? 512 : 100, true);
        for (size_t index = 0; index < 16; index++)
        {
            const float note = begun(index).event.note;
            different += index > 0 && note != begun(index - 1).event.note ? 1 : 0;
            TB_TEST_EXPECT(pass == 0 || note == first[index]);
            first[index] = note;
        }
        TB_TEST_EXPECT(different > 4);
        tb_event_processor_destroy(processor);
    }
}

TB_TEST(event_processor, blocks_change_nothing_of_an_arpeggio)
{
    static const size_t blocks[] = {1, 33, 480, 48000};
    for (size_t index = 0; index < TB_TEST_COUNT_OF(blocks); index++)
    {
        /* Sevenths of a quarter, which are no whole number of frames, and a note joined to the
         * next. */
        tb_event_processor *const processor = arpeggiator_of(7.0f, "up", 1.0f, 1.0f);
        run(processor, chord, 3, 3 * QUARTER, blocks[index], true);
        TB_TEST_CONTEXT("blocks of %zu", blocks[index]);
        for (size_t note = 0; note < 20; note++)
        {
            const double exact = (double)note * (double)QUARTER / 7.0;
            const heard_note one = begun(note);
            TB_TEST_EXPECT_UINT(one.frame, ==, (size_t)floor(exact + 0.5));
            TB_TEST_EXPECT_UINT(end_of(one.event.id), ==, begun(note + 1).frame);
        }
        TB_TEST_EXPECT_UINT(begun(21).frame, ==, SIZE_MAX);
        tb_event_processor_destroy(processor);
    }
}

TB_TEST(event_processor, an_arpeggio_keeps_to_the_beat_or_begins_with_the_key)
{
    const tb_music_event late[] = {tb_music_note_on(1000, 1, 60.0f, 1.0f),
                                   tb_music_note_off(13500, 1)};
    tb_event_processor *const processor = arpeggiator_of(4.0f, "up", 0.5f, 1.0f);
    run(processor, late, 2, 2 * QUARTER, 512, true);
    TB_TEST_EXPECT_UINT(begun(0).frame, ==, 6000);
    TB_TEST_EXPECT_UINT(begun(1).frame, ==, 12000);
    /* The key let go of, its last note is as long as the others. */
    TB_TEST_EXPECT_UINT(begun(2).frame, ==, SIZE_MAX);
    TB_TEST_EXPECT_UINT(end_of(begun(1).event.id), ==, 15000);
    run(processor, late, 2, 2 * QUARTER, 512, false);
    TB_TEST_EXPECT_UINT(begun(0).frame, ==, 1000);
    TB_TEST_EXPECT_UINT(begun(1).frame, ==, 7000);
    TB_TEST_EXPECT_UINT(begun(2).frame, ==, 13000);
    TB_TEST_EXPECT_UINT(begun(3).frame, ==, SIZE_MAX);
    tb_event_processor_destroy(processor);
}

TB_TEST(event_processor, a_jump_and_a_bypass_let_go_of_what_sounds)
{
    tb_event_processor *const processor = arpeggiator_of(1.0f, "up", 1.0f, 1.0f);
    size_t count = 0;
    tb_music_clock clock = clock_at(0, true);
    (void)tb_event_processor_run(processor, &clock, chord, 3, 480, &count);
    TB_TEST_EXPECT_UINT(count, ==, 1);
    clock = clock_at(9 * QUARTER, true);
    const tb_music_event *events = tb_event_processor_run(processor, &clock, NULL, 0, 480, &count);
    TB_TEST_REQUIRE(count == 2);
    TB_TEST_EXPECT_INT(events[0].kind, ==, TB_MUSIC_NOTE_OFF);
    TB_TEST_EXPECT_INT(events[1].kind, ==, TB_MUSIC_NOTE_ON);
    const uint32_t sounding = events[1].id;
    tb_event_processor_bypass(processor, true);
    clock = clock_at(9 * QUARTER + 480, true);
    events = tb_event_processor_run(processor, &clock, chord, 3, 480, &count);
    TB_TEST_REQUIRE(count == 4);
    TB_TEST_EXPECT_INT(events[0].kind, ==, TB_MUSIC_NOTE_OFF);
    TB_TEST_EXPECT_UINT(events[0].id, ==, sounding);
    TB_TEST_EXPECT_FLOAT(events[1].note, ==, 64.0f);
    tb_event_processor_reset(processor);
    (void)tb_event_processor_run(processor, &clock, NULL, 0, 480, &count);
    TB_TEST_EXPECT_UINT(count, ==, 3);
    tb_event_processor_destroy(processor);
}

/* A thousand notes at once: those there is room for begin, and every one of them ends. */
TB_TEST(event_processor, too_many_notes_are_dropped_and_none_hangs)
{
    static tb_music_event events[1000];
    tb_event_processor *const processor =
        tb_event_processor_create(tb_event_processor_type_transposer(), NULL, NULL);
    const tb_music_clock clock = clock_at(0, false);
    size_t count = 0;
    for (uint32_t index = 0; index < 1000; index++)
    {
        events[index] = tb_music_note_on(0, index + 1, 60.0f, 1.0f);
    }
    (void)tb_event_processor_run(processor, &clock, events, 1000, 480, &count);
    TB_TEST_EXPECT_UINT(count, ==, TB_EVENT_PROCESSOR_MOST_NOTES);
    TB_TEST_EXPECT_UINT(tb_event_processor_dropped(processor), ==,
                        1000 - TB_EVENT_PROCESSOR_MOST_NOTES);
    for (uint32_t index = 0; index < 1000; index++)
    {
        events[index] = tb_music_note_off(0, index + 1);
    }
    (void)tb_event_processor_run(processor, &clock, events, 1000, 480, &count);
    TB_TEST_EXPECT_UINT(count, ==, TB_EVENT_PROCESSOR_MOST_NOTES);
    for (uint32_t index = 0; index < 1000; index++)
    {
        events[index] = tb_music_control(0, TB_MUSIC_BEND, 1.0f);
    }
    const size_t before = tb_memory_allocations_made();
    (void)tb_event_processor_run(processor, &clock, events, 1000, 480, &count);
    TB_TEST_EXPECT_UINT(count, ==, TB_EVENT_PROCESSOR_MOST_NOTES);
    TB_TEST_EXPECT_UINT(tb_memory_allocations_made(), ==, before);
    tb_event_processor_destroy(processor);
}
