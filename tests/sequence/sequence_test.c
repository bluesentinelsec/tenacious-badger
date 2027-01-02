/* A piece as data: what it takes, what it refuses, and the time it is in. */
#include "badger/sequence.h"

#include "../support/counting_allocator.h"
#include "badger/test.h"

#include "badger/language.h"

#include <math.h>

static tb_sequence_note note_at(tb_fraction at, tb_fraction length)
{
    return TB_LITERAL(tb_sequence_note){
        .at = at, .length = length, .note = 60.0f, .velocity = 0.5f};
}

TB_TEST(sequence, keeps_what_it_is_given)
{
    tb_sequence *const piece = tb_sequence_create(NULL);
    size_t track = 9;
    uint32_t gain = 9;
    uint32_t again = 9;
    const tb_sequence_note first = note_at(tb_sequence_time(1, 3), tb_sequence_time(2, 3));
    const tb_sequence_note second = note_at(tb_sequence_time(0, 1), tb_sequence_time(4, 1));
    TB_TEST_EXPECT_INT(tb_sequence_add_track(piece, "bass", &track), ==, TB_SEQUENCE_OK);
    TB_TEST_EXPECT_UINT(track, ==, 0);
    TB_TEST_EXPECT_UINT(tb_sequence_track_count(piece), ==, 1);
    TB_TEST_EXPECT_STRING(tb_sequence_track_name(piece, 0), ==, "bass");
    TB_TEST_EXPECT_INT(tb_sequence_add_note(piece, 0, &first), ==, TB_SEQUENCE_OK);
    TB_TEST_EXPECT_INT(tb_sequence_add_note(piece, 0, &second), ==, TB_SEQUENCE_OK);
    TB_TEST_EXPECT_UINT(tb_sequence_note_count(piece, 0), ==, 2);
    TB_TEST_EXPECT_INT(tb_sequence_note_at(piece, 0, 0).at.denominator, ==, 3);
    TB_TEST_EXPECT_INT(tb_sequence_end(piece).numerator, ==, 4);
    tb_sequence_remove_note(piece, 0, 0);
    TB_TEST_EXPECT_INT(tb_sequence_note_at(piece, 0, 0).length.numerator, ==, 4);

    TB_TEST_EXPECT_INT(tb_sequence_parameter(piece, 0, "amp.gain", &gain), ==, TB_SEQUENCE_OK);
    TB_TEST_EXPECT_INT(tb_sequence_parameter(piece, 0, "amp.tone", &again), ==, TB_SEQUENCE_OK);
    TB_TEST_EXPECT_UINT(again, ==, 1);
    TB_TEST_EXPECT_INT(tb_sequence_parameter(piece, 0, "amp.gain", &again), ==, TB_SEQUENCE_OK);
    TB_TEST_EXPECT_UINT(again, ==, gain);
    TB_TEST_EXPECT_UINT(tb_sequence_parameter_count(piece, 0), ==, 2);
    TB_TEST_EXPECT_STRING(tb_sequence_parameter_name(piece, 0, 1), ==, "amp.tone");
    TB_TEST_EXPECT_INT(tb_sequence_parameter(piece, 0, "", &again), ==, TB_SEQUENCE_INVALID);

    const tb_sequence_change change = {.at = tb_sequence_time(8, 1),
                                       .length = TB_FRACTION_ZERO,
                                       .kind = TB_MUSIC_PARAMETER,
                                       .index = gain,
                                       .value = 3.0f};
    TB_TEST_EXPECT_INT(tb_sequence_add_change(piece, 0, &change), ==, TB_SEQUENCE_OK);
    TB_TEST_EXPECT_UINT(tb_sequence_change_count(piece, 0), ==, 1);
    TB_TEST_EXPECT_FLOAT(tb_sequence_change_at(piece, 0, 0).value, ==, 3.0f);
    TB_TEST_EXPECT_INT(tb_sequence_end(piece).numerator, ==, 8);
    tb_sequence_remove_change(piece, 0, 0);
    TB_TEST_EXPECT_UINT(tb_sequence_change_count(piece, 0), ==, 0);
    tb_sequence_destroy(piece);
}

TB_TEST(sequence, a_change_that_names_no_length_is_at_once)
{
    tb_sequence *const piece = tb_sequence_create(NULL);
    const tb_sequence_change pedal = {
        .at = tb_sequence_time(1, 1), .kind = TB_MUSIC_SUSTAIN, .value = 1.0f};
    (void)tb_sequence_add_track(piece, "one", NULL);
    TB_TEST_REQUIRE_INT(tb_sequence_add_change(piece, 0, &pedal), ==, TB_SEQUENCE_OK);
    TB_TEST_EXPECT_INT(
        tb_fraction_compare(tb_sequence_change_at(piece, 0, 0).length, tb_sequence_time(0, 1)), ==,
        0);
    tb_sequence_destroy(piece);
}

TB_TEST(sequence, refuses_what_is_out_of_range)
{
    tb_sequence *const piece = tb_sequence_create(NULL);
    const tb_fraction zero = TB_FRACTION_ZERO;
    const tb_fraction one = tb_sequence_time(1, 1);
    const tb_fraction below = tb_sequence_time(-1, 1);
    (void)tb_sequence_add_track(piece, "one", NULL);
    tb_sequence_note notes[5] = {note_at(below, one), note_at(zero, zero), note_at(zero, one),
                                 note_at(zero, one), note_at(zero, one)};
    notes[2].note = 128.0f;
    notes[3].velocity = NAN;
    notes[4].articulation = TB_ARTICULATION_COUNT;
    for (size_t index = 0; index < TB_TEST_COUNT_OF(notes); index++)
    {
        TB_TEST_CONTEXT("note %zu", index);
        TB_TEST_EXPECT_INT(tb_sequence_add_note(piece, 0, &notes[index]), ==, TB_SEQUENCE_INVALID);
    }
    const tb_sequence_change changes[] = {
        {.at = below, .length = zero, .kind = TB_MUSIC_BEND},
        {.at = zero, .length = zero, .kind = TB_MUSIC_NOTE_ON},
        {.at = zero, .length = zero, .kind = TB_MUSIC_PARAMETER},
        {.at = zero, .length = one, .kind = TB_MUSIC_SUSTAIN},
        {.at = zero, .length = zero, .kind = TB_MUSIC_BEND, .value = INFINITY},
    };
    for (size_t index = 0; index < TB_TEST_COUNT_OF(changes); index++)
    {
        TB_TEST_CONTEXT("change %zu", index);
        TB_TEST_EXPECT_INT(tb_sequence_add_change(piece, 0, &changes[index]), ==,
                           TB_SEQUENCE_INVALID);
    }
    TB_TEST_EXPECT_INT(tb_sequence_set_tempo(piece, below, 100.0), ==, TB_SEQUENCE_INVALID);
    TB_TEST_EXPECT_INT(tb_sequence_set_tempo(piece, zero, 0.5), ==, TB_SEQUENCE_INVALID);
    TB_TEST_EXPECT_INT(tb_sequence_set_meter(piece, zero, 4, 3), ==, TB_SEQUENCE_INVALID);
    TB_TEST_EXPECT_INT(tb_sequence_set_meter(piece, zero, 0, 4), ==, TB_SEQUENCE_INVALID);
    TB_TEST_EXPECT_INT(tb_sequence_set_swing(piece, zero, zero, one), ==, TB_SEQUENCE_INVALID);
    TB_TEST_EXPECT_INT(tb_sequence_set_swing(piece, zero, one, one), ==, TB_SEQUENCE_INVALID);
    TB_TEST_EXPECT_INT(tb_sequence_set_end(piece, below), ==, TB_SEQUENCE_INVALID);
    const tb_sequence_span backwards = {.from = one, .to = zero};
    TB_TEST_EXPECT_INT(tb_sequence_set_order(piece, &backwards, 1), ==, TB_SEQUENCE_INVALID);

    /* Times whose sum 64 bits cannot hold are refused, and never wrong. */
    const tb_sequence_note far_off =
        note_at(tb_sequence_time(1, 4611686018427387847), tb_sequence_time(1, 4611686018427387761));
    TB_TEST_EXPECT_INT(tb_sequence_add_note(piece, 0, &far_off), ==, TB_SEQUENCE_TOO_LARGE);
    TB_TEST_EXPECT_UINT(tb_sequence_note_count(piece, 0), ==, 0);
    tb_sequence_destroy(piece);
    tb_sequence_destroy(NULL);
}

TB_TEST(sequence, tempos_and_meters_are_in_order_and_one_at_a_time)
{
    tb_sequence *const piece = tb_sequence_create(NULL);
    TB_TEST_EXPECT_UINT(tb_sequence_tempo_count(piece), ==, 1);
    TB_TEST_EXPECT(tb_sequence_tempo_at(piece, 0).quarters_per_minute == 120.0);
    (void)tb_sequence_set_tempo(piece, tb_sequence_time(8, 1), 90.0);
    (void)tb_sequence_set_tempo(piece, tb_sequence_time(4, 1), 60.0);
    (void)tb_sequence_set_tempo(piece, tb_sequence_time(8, 1), 100.0);
    TB_TEST_REQUIRE(tb_sequence_tempo_count(piece) == 3);
    TB_TEST_EXPECT(tb_sequence_tempo_at(piece, 1).quarters_per_minute == 60.0);
    TB_TEST_EXPECT(tb_sequence_tempo_at(piece, 2).quarters_per_minute == 100.0);
    TB_TEST_EXPECT_UINT(tb_sequence_meter_count(piece), ==, 1);
    TB_TEST_EXPECT_UINT(tb_sequence_meter_at(piece, 0).beats, ==, 4);
    TB_TEST_EXPECT_UINT(tb_sequence_swing_count(piece), ==, 0);
    tb_sequence_destroy(piece);
}

TB_TEST(sequence, bars_begin_where_their_meters_say)
{
    tb_sequence *const piece = tb_sequence_create(NULL);
    /* Two bars of 4/4, then three of 7/8, the last cut short, then 3/4. */
    (void)tb_sequence_set_meter(piece, tb_sequence_time(8, 1), 7, 8);
    (void)tb_sequence_set_meter(piece, tb_sequence_time(16, 1), 3, 4);
    const tb_fraction starts[] = {{0, 1}, {4, 1}, {8, 1}, {23, 2}, {15, 1}, {16, 1}, {19, 1}};
    for (uint32_t bar = 0; bar < TB_TEST_COUNT_OF(starts); bar++)
    {
        const tb_fraction start = tb_sequence_bar_start(piece, bar);
        TB_TEST_CONTEXT("bar %u begins at %lld/%lld", (unsigned)bar, (long long)start.numerator,
                        (long long)start.denominator);
        TB_TEST_EXPECT_INT(tb_fraction_compare(start, starts[bar]), ==, 0);
    }
    tb_sequence_destroy(piece);
}

TB_TEST(sequence, its_end_is_where_its_last_note_ends_or_later)
{
    tb_sequence *const piece = tb_sequence_create(NULL);
    const tb_sequence_note note = note_at(tb_sequence_time(3, 1), tb_sequence_time(3, 2));
    (void)tb_sequence_add_track(piece, "one", NULL);
    (void)tb_sequence_add_note(piece, 0, &note);
    (void)tb_sequence_set_end(piece, tb_sequence_time(8, 1));
    TB_TEST_EXPECT_INT(tb_sequence_end(piece).numerator, ==, 8);
    (void)tb_sequence_set_end(piece, tb_sequence_time(1, 1));
    TB_TEST_EXPECT_INT(tb_sequence_end(piece).numerator, ==, 9);
    TB_TEST_EXPECT_INT(tb_sequence_end(piece).denominator, ==, 2);
    tb_sequence_destroy(piece);
}

TB_TEST(sequence, a_copy_is_its_own_and_everything_goes_back_to_the_allocator)
{
    tb_counting_allocator counting = TB_ZERO;
    const tb_allocator allocator = tb_counting_allocator_start(&counting);
    tb_sequence *const piece = tb_sequence_create(&allocator);
    const tb_sequence_note note = note_at(tb_sequence_time(0, 1), tb_sequence_time(1, 1));
    const tb_sequence_span span = {.from = TB_FRACTION_ZERO, .to = tb_sequence_time(1, 1)};
    uint32_t number = 0;
    (void)tb_sequence_add_track(piece, "one", NULL);
    (void)tb_sequence_parameter(piece, 0, "level", &number);
    (void)tb_sequence_add_note(piece, 0, &note);
    (void)tb_sequence_set_order(piece, &span, 1);
    (void)tb_sequence_set_swing(piece, TB_LITERAL(tb_fraction){0, 1}, tb_sequence_time(1, 1),
                                tb_sequence_time(2, 3));
    tb_sequence *const copy = tb_sequence_duplicate(piece, &allocator);
    (void)tb_sequence_add_note(copy, 0, &note);
    (void)tb_sequence_add_track(copy, "two", NULL);
    TB_TEST_EXPECT_UINT(tb_sequence_note_count(piece, 0), ==, 1);
    TB_TEST_EXPECT_UINT(tb_sequence_track_count(piece), ==, 1);
    tb_sequence_destroy(piece);
    TB_TEST_EXPECT_UINT(tb_sequence_note_count(copy, 0), ==, 2);
    TB_TEST_EXPECT_UINT(tb_sequence_order_count(copy), ==, 1);
    TB_TEST_EXPECT_INT(tb_sequence_order_at(copy, 0).to.numerator, ==, 1);
    TB_TEST_EXPECT_INT(tb_sequence_swing_at(copy, 0).share.denominator, ==, 3);
    tb_sequence_destroy(copy);
    TB_TEST_EXPECT_UINT(tb_counting_allocator_live(&counting), ==, 0);
    TB_TEST_EXPECT_STRING(tb_counting_allocator_violation(&counting), ==, "none");
}
