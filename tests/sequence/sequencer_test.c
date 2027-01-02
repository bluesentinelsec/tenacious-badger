/* A player gives every event at its frame, whatever the blocks, and leaves nothing sounding. */
#include "badger/sequencer.h"

#include "badger/test.h"

#include "badger/language.h"
#include "badger/memory.h"

#include <math.h>
#include <string.h>

#define RATE 48000.0f
/* At 120 quarters a minute. */
#define QUARTER ((size_t)24000)
#define MOST_HEARD ((size_t)8192)

typedef struct heard_event
{
    size_t frame;
    tb_music_event event;
} heard_event;

typedef struct heard_events
{
    heard_event events[MOST_HEARD];
    size_t count;
    size_t now;
} heard_events;

static heard_events heard;
static heard_events other;

/* Play some frames in blocks, and keep what a track is given. */
static void listen(tb_sequencer *player, size_t track, size_t frames, size_t block,
                   heard_events *to)
{
    size_t done = 0;
    size_t stuck = 0;
    while (done < frames && stuck < 1000)
    {
        const size_t left = frames - done < block ? frames - done : block;
        const size_t step = tb_sequencer_advance(player, left);
        size_t count = 0;
        const tb_music_event *const events = tb_sequencer_events(player, track, &count);
        for (size_t index = 0; index < count && to->count < MOST_HEARD; index++)
        {
            to->events[to->count].frame = to->now + events[index].frame;
            to->events[to->count].event = events[index];
            to->count++;
        }
        to->now += step;
        done += step;
        stuck = step == 0 ? stuck + 1 : 0;
    }
    TB_TEST_EXPECT_UINT(done, ==, frames);
}

static void forget(heard_events *all)
{
    all->count = 0;
    all->now = 0;
}

/* The event of a kind that is the `skip`th heard; one at no frame if there is none. */
static heard_event find(const heard_events *in, tb_music_event_kind kind, size_t skip)
{
    for (size_t index = 0; index < in->count; index++)
    {
        if (in->events[index].event.kind == kind)
        {
            if (skip == 0)
            {
                return in->events[index];
            }
            skip--;
        }
    }
    return TB_LITERAL(heard_event){.frame = SIZE_MAX};
}

static size_t count_of(const heard_events *in, tb_music_event_kind kind)
{
    size_t count = 0;
    for (size_t index = 0; index < in->count; index++)
    {
        count += in->events[index].event.kind == kind ? 1 : 0;
    }
    return count;
}

/* How many notes are begun and not let go. */
static size_t held(const heard_events *in)
{
    size_t count = 0;
    for (size_t index = 0; index < in->count; index++)
    {
        bool is_held = in->events[index].event.kind == TB_MUSIC_NOTE_ON;
        for (size_t later = index + 1; later < in->count && is_held; later++)
        {
            is_held = in->events[later].event.id != in->events[index].event.id;
        }
        count += is_held ? 1 : 0;
    }
    return count;
}

static tb_sequence *piece_of_one_track(void)
{
    tb_sequence *const piece = tb_sequence_create(NULL);
    (void)tb_sequence_add_track(piece, "one", NULL);
    return piece;
}

static void add(tb_sequence *piece, tb_fraction at, tb_fraction length, float number)
{
    const tb_sequence_note note = {.at = at, .length = length, .note = number, .velocity = 0.5f};
    TB_TEST_EXPECT_INT(tb_sequence_add_note(piece, 0, &note), ==, TB_SEQUENCE_OK);
}

static void change(tb_sequence *piece, tb_fraction at, tb_music_event_kind kind, float value)
{
    const tb_sequence_change made = {
        .at = at, .length = TB_FRACTION_ZERO, .kind = kind, .value = value};
    TB_TEST_EXPECT_INT(tb_sequence_add_change(piece, 0, &made), ==, TB_SEQUENCE_OK);
}

/* The player waits; its piece is released. */
static tb_sequencer *player_of(tb_sequence *piece)
{
    tb_sequencer *player = NULL;
    TB_TEST_EXPECT_INT(tb_sequencer_create(piece, RATE, NULL, &player), ==, TB_SEQUENCE_OK);
    tb_sequence_destroy(piece);
    forget(&heard);
    return player;
}

TB_TEST(sequencer, every_event_is_at_its_frame_whatever_the_blocks)
{
    static const size_t blocks[] = {1, 7, 64, 480, 4096, 200000};
    for (size_t index = 0; index < TB_TEST_COUNT_OF(blocks); index++)
    {
        tb_sequence *const piece = piece_of_one_track();
        for (int64_t note = 0; note < 12; note++)
        {
            add(piece, tb_sequence_time(note, 3), tb_sequence_time(1, 3), 60.0f + (float)note);
        }
        change(piece, tb_sequence_time(5, 7), TB_MUSIC_EXPRESSION, 0.5f);
        tb_sequencer *const player = player_of(piece);
        (void)tb_sequencer_play(player);
        listen(player, 0, 5 * QUARTER, blocks[index], &heard);
        TB_TEST_CONTEXT("blocks of %zu", blocks[index]);
        TB_TEST_EXPECT_UINT(count_of(&heard, TB_MUSIC_NOTE_ON), ==, 12);
        for (size_t note = 0; note < 12; note++)
        {
            TB_TEST_EXPECT_UINT(find(&heard, TB_MUSIC_NOTE_ON, note).frame, ==, note * 8000);
            TB_TEST_EXPECT_UINT(find(&heard, TB_MUSIC_NOTE_OFF, note).frame, ==, (note + 1) * 8000);
        }
        TB_TEST_EXPECT_UINT(find(&heard, TB_MUSIC_EXPRESSION, 0).frame, ==, 17143);
        TB_TEST_EXPECT(!tb_sequencer_is_playing(player));
        TB_TEST_EXPECT(tb_sequencer_position(player) == 4.0);
        tb_sequencer_destroy(player);
    }
}

TB_TEST(sequencer, a_note_ends_before_the_next_of_its_key_begins)
{
    tb_sequence *const piece = piece_of_one_track();
    add(piece, tb_sequence_time(1, 1), tb_sequence_time(1, 1), 60.0f);
    add(piece, tb_sequence_time(0, 1), tb_sequence_time(1, 1), 60.0f);
    tb_sequencer *const player = player_of(piece);
    (void)tb_sequencer_play(player);
    listen(player, 0, 3 * QUARTER, 512, &heard);
    TB_TEST_REQUIRE(heard.count == 4);
    TB_TEST_EXPECT_INT(heard.events[1].event.kind, ==, TB_MUSIC_NOTE_OFF);
    TB_TEST_EXPECT_INT(heard.events[2].event.kind, ==, TB_MUSIC_NOTE_ON);
    TB_TEST_EXPECT_UINT(heard.events[1].frame, ==, heard.events[2].frame);
    TB_TEST_EXPECT(heard.events[1].event.id != heard.events[2].event.id);
    tb_sequencer_destroy(player);
}

TB_TEST(sequencer, tempos_hold_from_where_they_are)
{
    tb_sequence *const piece = piece_of_one_track();
    (void)tb_sequence_set_tempo(piece, tb_sequence_time(4, 1), 60.0);
    (void)tb_sequence_set_tempo(piece, tb_sequence_time(6, 1), 240.0);
    add(piece, tb_sequence_time(5, 1), tb_sequence_time(3, 1), 60.0f);
    tb_sequencer *const player = player_of(piece);
    double quarters = 0.0;
    /* 4 at half a second, 2 at a second, and 2 at a quarter. */
    TB_TEST_EXPECT(fabs(tb_sequencer_duration(player, &quarters) - 4.5) < 1e-9);
    TB_TEST_EXPECT(quarters == 8.0);
    (void)tb_sequencer_play(player);
    listen(player, 0, 144000, 1000, &heard);
    TB_TEST_EXPECT_FLOAT_NEAR((float)tb_sequencer_position(player), 5.0f, 0.001f);
    listen(player, 0, 144000, 1000, &heard);
    TB_TEST_EXPECT_UINT(find(&heard, TB_MUSIC_NOTE_ON, 0).frame, ==, 144000);
    TB_TEST_EXPECT_UINT(find(&heard, TB_MUSIC_NOTE_OFF, 0).frame, ==, 216000);
    tb_sequencer_destroy(player);
}

TB_TEST(sequencer, swing_moves_the_offbeats_and_leaves_tuplets)
{
    tb_sequence *const piece = piece_of_one_track();
    (void)tb_sequence_set_swing(piece, tb_sequence_time(0, 1), tb_sequence_time(1, 1),
                                tb_sequence_time(2, 3));
    (void)tb_sequence_set_swing(piece, tb_sequence_time(2, 1), tb_sequence_time(1, 1),
                                tb_sequence_time(1, 2));
    add(piece, tb_sequence_time(0, 1), tb_sequence_time(1, 2), 60.0f);
    add(piece, tb_sequence_time(1, 2), tb_sequence_time(1, 2), 61.0f);
    add(piece, tb_sequence_time(5, 4), tb_sequence_time(1, 4), 62.0f);
    add(piece, tb_sequence_time(4, 3), tb_sequence_time(1, 3), 63.0f);
    add(piece, tb_sequence_time(5, 2), tb_sequence_time(1, 2), 64.0f);
    tb_sequencer *const player = player_of(piece);
    (void)tb_sequencer_play(player);
    listen(player, 0, 4 * QUARTER, 999, &heard);
    /* The first lasts until the second begins. */
    TB_TEST_EXPECT_UINT(find(&heard, TB_MUSIC_NOTE_OFF, 0).frame, ==, 16000);
    static const size_t frames[] = {0, 16000, 32000, 32000, 60000};
    for (size_t index = 0; index < TB_TEST_COUNT_OF(frames); index++)
    {
        TB_TEST_CONTEXT("note %zu", index);
        TB_TEST_EXPECT_UINT(find(&heard, TB_MUSIC_NOTE_ON, index).frame, ==, frames[index]);
    }
    TB_TEST_EXPECT_UINT(held(&heard), ==, 0);
    tb_sequencer_destroy(player);
}

TB_TEST(sequencer, parts_are_played_in_their_order)
{
    /* A bar, a first ending, the bar again, and a second ending. */
    tb_sequence *const piece = piece_of_one_track();
    const tb_sequence_span order[] = {
        {.from = tb_sequence_time(0, 1), .to = tb_sequence_time(4, 1)},
        {.from = tb_sequence_time(0, 1), .to = tb_sequence_time(2, 1)},
        {.from = tb_sequence_time(4, 1), .to = tb_sequence_time(6, 1)},
    };
    (void)tb_sequence_set_order(piece, order, 3);
    (void)tb_sequence_set_tempo(piece, tb_sequence_time(2, 1), 60.0);
    change(piece, tb_sequence_time(2, 1), TB_MUSIC_EXPRESSION, 0.25f);
    change(piece, tb_sequence_time(4, 1), TB_MUSIC_BEND, 2.0f);
    add(piece, tb_sequence_time(0, 1), tb_sequence_time(1, 1), 60.0f);
    add(piece, tb_sequence_time(3, 1), tb_sequence_time(3, 1), 61.0f);
    add(piece, tb_sequence_time(4, 1), tb_sequence_time(1, 1), 62.0f);
    tb_sequencer *const player = player_of(piece);
    double quarters = 0.0;
    /* 2 fast, 2 slow; 2 fast; 2 slow. */
    TB_TEST_EXPECT(fabs(tb_sequencer_duration(player, &quarters) - 6.0) < 1e-9);
    TB_TEST_EXPECT(quarters == 8.0);
    (void)tb_sequencer_play(player);
    listen(player, 0, 300000, 777, &heard);
    static const float notes[] = {60.0f, 61.0f, 60.0f, 62.0f};
    static const size_t frames[] = {0, 96000, 144000, 192000};
    TB_TEST_EXPECT_UINT(count_of(&heard, TB_MUSIC_NOTE_ON), ==, 4);
    for (size_t index = 0; index < 4; index++)
    {
        const heard_event one = find(&heard, TB_MUSIC_NOTE_ON, index);
        TB_TEST_CONTEXT("note %zu", index);
        TB_TEST_EXPECT_UINT(one.frame, ==, frames[index]);
        TB_TEST_EXPECT_FLOAT(one.event.note, ==, notes[index]);
    }
    /* What is held over the jump ends there. */
    TB_TEST_EXPECT_UINT(find(&heard, TB_MUSIC_NOTE_OFF, 1).frame, ==, 144000);
    /* Loudness is as it is written at each place: all, then a quarter, then all again. */
    TB_TEST_EXPECT_UINT(find(&heard, TB_MUSIC_EXPRESSION, 0).frame, ==, 48000);
    TB_TEST_EXPECT_UINT(find(&heard, TB_MUSIC_EXPRESSION, 1).frame, ==, 144000);
    TB_TEST_EXPECT_FLOAT(find(&heard, TB_MUSIC_EXPRESSION, 1).event.value, ==, 1.0f);
    TB_TEST_EXPECT_UINT(find(&heard, TB_MUSIC_EXPRESSION, 2).frame, ==, 192000);
    TB_TEST_EXPECT_FLOAT(find(&heard, TB_MUSIC_EXPRESSION, 2).event.value, ==, 0.25f);
    tb_sequencer_destroy(player);
}

TB_TEST(sequencer, notes_are_held_over_parts_that_follow_on)
{
    tb_sequence *const piece = piece_of_one_track();
    const tb_sequence_span order[] = {
        {.from = tb_sequence_time(0, 1), .to = tb_sequence_time(1, 1)},
        {.from = tb_sequence_time(1, 1), .to = tb_sequence_time(3, 1)},
    };
    (void)tb_sequence_set_order(piece, order, 2);
    add(piece, tb_sequence_time(0, 1), tb_sequence_time(2, 1), 60.0f);
    tb_sequencer *const player = player_of(piece);
    (void)tb_sequencer_play(player);
    listen(player, 0, 4 * QUARTER, 480, &heard);
    TB_TEST_EXPECT_UINT(find(&heard, TB_MUSIC_NOTE_OFF, 0).frame, ==, 2 * QUARTER);
    tb_sequencer_destroy(player);
}

/* A loop whose length is no whole number of frames, a thousand times: never a frame out. */
TB_TEST(sequencer, a_loop_has_no_gap_and_does_not_drift)
{
    tb_sequence *const piece = piece_of_one_track();
    (void)tb_sequence_set_tempo(piece, tb_sequence_time(0, 1), 997.0);
    add(piece, tb_sequence_time(0, 1), tb_sequence_time(1, 2), 60.0f);
    add(piece, tb_sequence_time(1, 2), tb_sequence_time(1, 2), 61.0f);
    add(piece, tb_sequence_time(2, 1), tb_sequence_time(1, 2), 62.0f);
    tb_sequencer *const player = player_of(piece);
    TB_TEST_EXPECT(!tb_sequencer_loop(player, 1.0, 1.0));
    TB_TEST_EXPECT(!tb_sequencer_loop(player, -1.0, 1.0));
    TB_TEST_EXPECT(tb_sequencer_loop(player, 0.0, 1.0));
    (void)tb_sequencer_play(player);
    const double quarter = 48000.0 * 60.0 / 997.0;
    listen(player, 0, (size_t)(1000.0 * quarter), 333, &heard);
    TB_TEST_EXPECT_UINT(count_of(&heard, TB_MUSIC_NOTE_ON), ==, 2000);
    for (size_t index = 0; index < 2000; index++)
    {
        const heard_event one = find(&heard, TB_MUSIC_NOTE_ON, index);
        const double exact = (double)index * quarter / 2.0;
        TB_TEST_CONTEXT("note %zu", index);
        TB_TEST_EXPECT(fabs((double)one.frame - exact) <= 0.5001);
        TB_TEST_EXPECT_FLOAT(one.event.note, ==, index % 2 == 0 ? 60.0f : 61.0f);
    }
    /* Let out of the loop, it plays on to its end. */
    forget(&heard);
    (void)tb_sequencer_end_loop(player);
    listen(player, 0, 20000, 333, &heard);
    TB_TEST_EXPECT_FLOAT(
        find(&heard, TB_MUSIC_NOTE_ON, count_of(&heard, TB_MUSIC_NOTE_ON) - 1).event.note, ==,
        62.0f);
    TB_TEST_EXPECT(!tb_sequencer_is_playing(player));
    tb_sequencer_destroy(player);
}

static tb_sequence *piece_with_everything(void)
{
    tb_sequence *const piece = piece_of_one_track();
    uint32_t gain = 0;
    (void)tb_sequence_parameter(piece, 0, "gain", &gain);
    tb_sequence_bind_parameter(piece, 0, gain, 17);
    change(piece, tb_sequence_time(1, 1), TB_MUSIC_BEND, 2.0f);
    change(piece, tb_sequence_time(1, 1), TB_MUSIC_SUSTAIN, 1.0f);
    const tb_sequence_change instrument = {.at = tb_sequence_time(1, 1),
                                           .length = TB_FRACTION_ZERO,
                                           .kind = TB_MUSIC_INSTRUMENT,
                                           .index = 3};
    const tb_sequence_change parameter = {.at = tb_sequence_time(1, 1),
                                          .length = TB_FRACTION_ZERO,
                                          .kind = TB_MUSIC_PARAMETER,
                                          .index = gain,
                                          .value = 6.0f};
    (void)tb_sequence_add_change(piece, 0, &instrument);
    (void)tb_sequence_add_change(piece, 0, &parameter);
    add(piece, tb_sequence_time(1, 1), tb_sequence_time(4, 1), 48.0f);
    add(piece, tb_sequence_time(1, 1), tb_sequence_time(1, 1), 52.0f);
    add(piece, tb_sequence_time(3, 1), tb_sequence_time(1, 1), 55.0f);
    return piece;
}

TB_TEST(sequencer, a_jump_sets_everything_as_it_is_there)
{
    tb_sequencer *const player = player_of(piece_with_everything());
    (void)tb_sequencer_seek(player, 2.5);
    (void)tb_sequencer_play(player);
    listen(player, 0, 100, 100, &heard);
    /* The instrument first, then what it is told, then the one note that is held. */
    static const tb_music_event_kind kinds[] = {TB_MUSIC_INSTRUMENT, TB_MUSIC_RESET_CONTROLS,
                                                TB_MUSIC_BEND,       TB_MUSIC_SUSTAIN,
                                                TB_MUSIC_PARAMETER,  TB_MUSIC_NOTE_ON};
    TB_TEST_REQUIRE(heard.count == TB_TEST_COUNT_OF(kinds));
    for (size_t index = 0; index < heard.count; index++)
    {
        TB_TEST_CONTEXT("event %zu", index);
        TB_TEST_EXPECT_INT(heard.events[index].event.kind, ==, kinds[index]);
        TB_TEST_EXPECT_UINT(heard.events[index].frame, ==, 0);
    }
    TB_TEST_EXPECT_UINT(heard.events[0].event.index, ==, 3);
    TB_TEST_EXPECT_UINT(heard.events[4].event.index, ==, 17);
    TB_TEST_EXPECT_FLOAT(heard.events[4].event.value, ==, 6.0f);
    TB_TEST_EXPECT_FLOAT(heard.events[5].event.note, ==, 48.0f);

    /* Back to before any of it: each is as it was at the beginning, and the note is let go. */
    forget(&heard);
    (void)tb_sequencer_seek(player, 0.0);
    listen(player, 0, 100, 100, &heard);
    TB_TEST_EXPECT_UINT(count_of(&heard, TB_MUSIC_NOTE_ON), ==, 0);
    TB_TEST_EXPECT_UINT(count_of(&heard, TB_MUSIC_NOTE_OFF), ==, 1);
    TB_TEST_EXPECT_UINT(count_of(&heard, TB_MUSIC_RESET_CONTROLS), ==, 1);
    TB_TEST_EXPECT_UINT(find(&heard, TB_MUSIC_PARAMETER_REST, 0).event.index, ==, 17);
    TB_TEST_EXPECT_UINT(find(&heard, TB_MUSIC_INSTRUMENT, 0).event.index, ==, 0);
    tb_sequencer_destroy(player);
}

TB_TEST(sequencer, a_pause_lets_go_and_playing_on_takes_up_again)
{
    tb_sequencer *const player = player_of(piece_with_everything());
    (void)tb_sequencer_play(player);
    listen(player, 0, 30000, 512, &heard);
    TB_TEST_EXPECT_UINT(held(&heard), ==, 2);
    (void)tb_sequencer_pause(player);
    listen(player, 0, 50000, 512, &heard);
    TB_TEST_EXPECT_UINT(held(&heard), ==, 0);
    TB_TEST_EXPECT_FLOAT(heard.events[heard.count - 1].event.value, ==, 0.0f);
    TB_TEST_EXPECT_INT(heard.events[heard.count - 1].event.kind, ==, TB_MUSIC_SUSTAIN);
    TB_TEST_EXPECT(!tb_sequencer_is_playing(player));
    TB_TEST_EXPECT(tb_sequencer_position(player) == 1.25);
    forget(&heard);
    (void)tb_sequencer_play(player);
    listen(player, 0, 6 * QUARTER, 512, &heard);
    /* A quarter of a second's worth was played: the rest comes as far from here as it was. */
    TB_TEST_EXPECT_UINT(find(&heard, TB_MUSIC_NOTE_ON, 2).frame, ==, 3 * QUARTER - 30000);
    TB_TEST_EXPECT_UINT(held(&heard), ==, 0);
    tb_sequencer_destroy(player);
}

TB_TEST(sequencer, commands_at_random_leave_nothing_sounding)
{
    uint32_t state = 1;
    tb_sequencer *const player = player_of(piece_with_everything());
    for (size_t turn = 0; turn < 400; turn++)
    {
        state = state * 1664525u + 1013904223u;
        const double place = (double)((state >> 8) % 600) / 100.0;
        switch ((state >> 24) % 6)
        {
        case 0:
            (void)tb_sequencer_pause(player);
            break;
        case 1:
            (void)tb_sequencer_seek(player, place);
            break;
        case 2:
            (void)tb_sequencer_loop(player, place, place + 0.1);
            break;
        case 3:
            (void)tb_sequencer_end_loop(player);
            break;
        case 4:
            (void)tb_sequencer_set_speed(player, 0.5 + place);
            break;
        default:
            (void)tb_sequencer_play(player);
            break;
        }
        listen(player, 0, 1 + (state >> 12) % 5000, 256, &heard);
    }
    (void)tb_sequencer_pause(player);
    listen(player, 0, 1, 1, &heard);
    TB_TEST_EXPECT(heard.count < MOST_HEARD);
    TB_TEST_EXPECT(count_of(&heard, TB_MUSIC_NOTE_ON) > 50);
    TB_TEST_EXPECT_UINT(held(&heard), ==, 0);
    tb_sequencer_destroy(player);
}

TB_TEST(sequencer, a_slow_change_moves_in_steps_until_the_next)
{
    tb_sequence *const piece = piece_of_one_track();
    const tb_sequence_change rise = {.at = tb_sequence_time(0, 1),
                                     .length = tb_sequence_time(4, 1),
                                     .kind = TB_MUSIC_BEND,
                                     .value = 4.0f};
    (void)tb_sequence_add_change(piece, 0, &rise);
    change(piece, tb_sequence_time(2, 1), TB_MUSIC_BEND, -1.0f);
    tb_sequencer *const player = player_of(piece);
    (void)tb_sequencer_play(player);
    listen(player, 0, 5 * QUARTER, 512, &heard);
    const size_t count = count_of(&heard, TB_MUSIC_BEND);
    TB_TEST_EXPECT(count > 150 && count < 260);
    for (size_t index = 0; index + 1 < count; index++)
    {
        const heard_event one = find(&heard, TB_MUSIC_BEND, index);
        TB_TEST_EXPECT_FLOAT_NEAR(one.event.value, (float)one.frame / (float)QUARTER, 0.001f);
    }
    const heard_event last = find(&heard, TB_MUSIC_BEND, count - 1);
    TB_TEST_EXPECT_UINT(last.frame, ==, 2 * QUARTER);
    TB_TEST_EXPECT_FLOAT(last.event.value, ==, -1.0f);
    tb_sequencer_destroy(player);
}

TB_TEST(sequencer, speed_changes_time_and_nothing_else)
{
    tb_sequence *const piece = piece_of_one_track();
    add(piece, tb_sequence_time(1, 1), tb_sequence_time(1, 1), 60.0f);
    tb_sequencer *const player = player_of(piece);
    (void)tb_sequencer_play(player);
    listen(player, 0, 12000, 512, &heard);
    (void)tb_sequencer_set_speed(player, 0.5);
    listen(player, 0, 80000, 512, &heard);
    TB_TEST_EXPECT_UINT(find(&heard, TB_MUSIC_NOTE_ON, 0).frame, ==, 36000);
    TB_TEST_EXPECT_UINT(find(&heard, TB_MUSIC_NOTE_OFF, 0).frame, ==, 84000);
    TB_TEST_EXPECT_FLOAT(find(&heard, TB_MUSIC_NOTE_ON, 0).event.note, ==, 60.0f);
    tb_sequencer_destroy(player);
}

TB_TEST(sequencer, a_changed_piece_goes_on_from_the_same_quarter)
{
    tb_sequence *const piece = piece_of_one_track();
    add(piece, tb_sequence_time(0, 1), tb_sequence_time(4, 1), 60.0f);
    tb_sequence *const changed = tb_sequence_duplicate(piece, NULL);
    tb_sequencer *const player = player_of(piece);
    (void)tb_sequence_set_tempo(changed, tb_sequence_time(0, 1), 60.0);
    add(changed, tb_sequence_time(2, 1), tb_sequence_time(1, 1), 70.0f);
    (void)tb_sequencer_play(player);
    listen(player, 0, QUARTER, 512, &heard);
    TB_TEST_EXPECT_INT(tb_sequencer_replace(player, changed), ==, TB_SEQUENCE_OK);
    TB_TEST_EXPECT_INT(tb_sequencer_replace(player, changed), ==, TB_SEQUENCE_BUSY);
    listen(player, 0, 4 * QUARTER, 512, &heard);
    TB_TEST_EXPECT_INT(tb_sequencer_replace(player, changed), ==, TB_SEQUENCE_OK);
    const heard_event added = find(&heard, TB_MUSIC_NOTE_ON, 2);
    TB_TEST_EXPECT_FLOAT(added.event.note, ==, 70.0f);
    TB_TEST_EXPECT_UINT(added.frame, ==, 3 * QUARTER);
    listen(player, 0, 8 * QUARTER, 512, &heard);
    TB_TEST_EXPECT_UINT(held(&heard), ==, 0);
    tb_sequence_destroy(changed);
    tb_sequencer_destroy(player);
}

/* More at one time than a step has room for: given in steps of no frames, none of it lost. */
TB_TEST(sequencer, a_step_too_full_is_given_in_parts)
{
    tb_sequence *const piece = piece_of_one_track();
    for (int64_t index = 0; index < 3000; index++)
    {
        add(piece, tb_sequence_time(index / 300, 1000), tb_sequence_time(1, 1000000), 60.0f);
    }
    tb_sequencer *const player = player_of(piece);
    (void)tb_sequencer_play(player);
    listen(player, 0, 4 * QUARTER, 48000, &heard);
    TB_TEST_EXPECT_UINT(count_of(&heard, TB_MUSIC_NOTE_ON), ==, 3000);
    TB_TEST_EXPECT_UINT(count_of(&heard, TB_MUSIC_NOTE_OFF), ==, 3000);
    TB_TEST_EXPECT_UINT(find(&heard, TB_MUSIC_NOTE_ON, 2999).frame, ==, 216);
    tb_sequencer_destroy(player);
}

TB_TEST(sequencer, each_track_has_its_own_events)
{
    tb_sequence *const piece = piece_of_one_track();
    (void)tb_sequence_add_track(piece, "two", NULL);
    const tb_sequence_note second = {.at = tb_sequence_time(1, 2),
                                     .length = tb_sequence_time(1, 2),
                                     .note = 72.0f,
                                     .velocity = 1.0f};
    add(piece, tb_sequence_time(0, 1), tb_sequence_time(1, 1), 60.0f);
    (void)tb_sequence_add_note(piece, 1, &second);
    tb_sequencer *const player = player_of(piece);
    size_t count = 0;
    (void)tb_sequencer_play(player);
    TB_TEST_EXPECT_UINT(tb_sequencer_advance(player, QUARTER), ==, QUARTER);
    const tb_music_event *const one = tb_sequencer_events(player, 0, &count);
    TB_TEST_EXPECT(count == 1 && one[0].note == 60.0f);
    const tb_music_event *const two = tb_sequencer_events(player, 1, &count);
    TB_TEST_EXPECT(count == 1 && two[0].note == 72.0f && two[0].frame == 12000);
    (void)tb_sequencer_events(player, 2, &count);
    TB_TEST_EXPECT_UINT(count, ==, 0);
    tb_sequencer_destroy(player);
}

TB_TEST(sequencer, advancing_takes_no_memory_and_repeats_itself)
{
    tb_sequencer *const player = player_of(piece_with_everything());
    tb_sequencer *const twin = player_of(piece_with_everything());
    forget(&other);
    (void)tb_sequencer_play(player);
    (void)tb_sequencer_play(twin);
    const size_t before = tb_memory_allocations_made();
    listen(player, 0, 6 * QUARTER, 512, &heard);
    TB_TEST_EXPECT_UINT(tb_memory_allocations_made(), ==, before);
    listen(twin, 0, 6 * QUARTER, 97, &other);
    TB_TEST_REQUIRE(heard.count == other.count);
    for (size_t index = 0; index < heard.count; index++)
    {
        TB_TEST_EXPECT_UINT(heard.events[index].frame, ==, other.events[index].frame);
        TB_TEST_EXPECT_INT(heard.events[index].event.kind, ==, other.events[index].event.kind);
        TB_TEST_EXPECT_UINT(heard.events[index].event.id, ==, other.events[index].event.id);
    }
    tb_sequencer_destroy(player);
    tb_sequencer_destroy(twin);
}

TB_TEST(sequencer, what_it_cannot_do_is_said)
{
    tb_sequence *const piece = piece_of_one_track();
    tb_sequencer *player = NULL;
    TB_TEST_EXPECT_INT(tb_sequencer_create(piece, 100.0f, NULL, &player), ==, TB_SEQUENCE_INVALID);
    TB_TEST_EXPECT_POINTER(player, ==, NULL);
    TB_TEST_REQUIRE(tb_sequencer_create(piece, RATE, NULL, &player) == TB_SEQUENCE_OK);
    for (size_t index = 0; index < 64; index++)
    {
        TB_TEST_EXPECT(tb_sequencer_pause(player));
    }
    TB_TEST_EXPECT(!tb_sequencer_pause(player));
    (void)tb_sequencer_advance(player, 1);
    TB_TEST_EXPECT(tb_sequencer_set_speed(player, NAN));
    (void)tb_sequencer_play(player);
    TB_TEST_EXPECT_UINT(tb_sequencer_advance(player, 10), ==, 10);
    TB_TEST_EXPECT(!tb_sequencer_is_playing(player));
    tb_sequencer_destroy(player);
    tb_sequencer_destroy(NULL);
    tb_sequence_destroy(piece);
}
