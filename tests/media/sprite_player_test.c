/* A sprite player keeps the time of one animation. An animation that
 * depends on the frame rate, misses a footstep on a slow frame or restarts
 * every tick is a bug a player sees at once: these cases move a player in
 * steps of every size and check it against the sheet's own answer for the
 * time that has passed, and count its loops and its marked frames. */
#include "badger/sprite.h"

#include "badger/memory.h"

#include "badger/test.h"

/* A sheet of four frames in a row, with one animation of each loop: four
 * steps of 100, 200, 100 and 50 milliseconds. */
static tb_sprite_sheet *make_sheet(void)
{
    static const tb_sprite_step steps[4] = {{0, 100}, {1, 200}, {2, 100}, {3, 50}};
    static const tb_sprite_step single[1] = {{2, 80}};
    tb_sprite_sheet *const sheet = tb_sprite_sheet_create(NULL);
    const tb_sprite_grid grid = {
        .name = "f", .cell_width = 8, .cell_height = 8, .columns = 4, .rows = 1};

    TB_TEST_REQUIRE_UINT(tb_sprite_sheet_add_grid(sheet, &grid, NULL, NULL), ==, TB_SPRITE_OK);
    TB_TEST_REQUIRE_UINT(
        tb_sprite_sheet_add_animation(sheet, "loop", steps, 4, TB_SPRITE_LOOP, NULL), ==,
        TB_SPRITE_OK);
    TB_TEST_REQUIRE_UINT(
        tb_sprite_sheet_add_animation(sheet, "once", steps, 4, TB_SPRITE_ONCE, NULL), ==,
        TB_SPRITE_OK);
    TB_TEST_REQUIRE_UINT(
        tb_sprite_sheet_add_animation(sheet, "ping", steps, 4, TB_SPRITE_PING_PONG, NULL), ==,
        TB_SPRITE_OK);
    TB_TEST_REQUIRE_UINT(
        tb_sprite_sheet_add_animation(sheet, "still", single, 1, TB_SPRITE_LOOP, NULL), ==,
        TB_SPRITE_OK);
    return sheet;
}

/* A player that plays nothing shows nothing, and time does nothing to it. */
TB_TEST(sprite_player, a_player_that_plays_nothing_shows_nothing)
{
    tb_sprite_player player = TB_SPRITE_PLAYER_INIT;
    tb_sprite_player_report report = {.loops = 7};

    TB_TEST_EXPECT_POINTER(tb_sprite_player_frame(&player), ==, NULL);
    TB_TEST_EXPECT_UINT(tb_sprite_player_advance(&player, 1.0, &report), ==, 0);
    TB_TEST_EXPECT_UINT(report.loops, ==, 0);
    TB_TEST_EXPECT_FLOAT(player.speed, ==, 1.0);
}

/* The frame shown follows the steps' durations, and an advance says what
 * happened on the way. */
TB_TEST(sprite_player, it_shows_each_step_for_its_duration)
{
    tb_sprite_sheet *const sheet = make_sheet();
    tb_sprite_player player = TB_SPRITE_PLAYER_INIT;

    TB_TEST_REQUIRE(tb_sprite_player_play(&player, sheet, "loop"));
    TB_TEST_EXPECT_STRING(tb_sprite_player_frame(&player)->name, ==, "f_0");
    TB_TEST_EXPECT_UINT(tb_sprite_player_advance(&player, 0.05, NULL), ==, 0);
    TB_TEST_EXPECT_STRING(tb_sprite_player_frame(&player)->name, ==, "f_0");
    TB_TEST_EXPECT_UINT(tb_sprite_player_advance(&player, 0.06, NULL), ==,
                        TB_SPRITE_PLAYER_STEPPED);
    TB_TEST_EXPECT_STRING(tb_sprite_player_frame(&player)->name, ==, "f_1");
    /* 0.31 more: through the second step and the third, into the fourth. */
    TB_TEST_EXPECT_UINT(tb_sprite_player_advance(&player, 0.31, NULL), ==,
                        TB_SPRITE_PLAYER_STEPPED);
    TB_TEST_EXPECT_STRING(tb_sprite_player_frame(&player)->name, ==, "f_3");
    TB_TEST_EXPECT_UINT(tb_sprite_player_advance(&player, 0.05, NULL), ==,
                        TB_SPRITE_PLAYER_STEPPED | TB_SPRITE_PLAYER_LOOPED);
    TB_TEST_EXPECT_STRING(tb_sprite_player_frame(&player)->name, ==, "f_0");

    /* Time that does not pass, or runs backward, changes nothing. */
    TB_TEST_EXPECT_UINT(tb_sprite_player_advance(&player, 0.0, NULL), ==, 0);
    TB_TEST_EXPECT_UINT(tb_sprite_player_advance(&player, -3.0, NULL), ==, 0);
    TB_TEST_EXPECT_STRING(tb_sprite_player_frame(&player)->name, ==, "f_0");
    tb_sprite_sheet_destroy(sheet);
}

/* However the time is divided, the player shows what the sheet says shows
 * at the time that has passed: for every loop, in steps from a thousandth
 * of a second to several rounds at once. */
TB_TEST(sprite_player, it_shows_what_the_sheet_says_at_any_frame_rate)
{
    static const char *const names[] = {"loop", "once", "ping", "still"};
    tb_sprite_sheet *const sheet = make_sheet();

    for (size_t round = 0; round < 400; round++)
    {
        const char *const name = names[round % TB_TEST_COUNT_OF(names)];
        const tb_sprite_animation *const animation =
            tb_sprite_sheet_animation(sheet, tb_sprite_sheet_find_animation(sheet, name));
        tb_sprite_player player = TB_SPRITE_PLAYER_INIT;
        uint64_t elapsed_sixteenths = 1;

        TB_TEST_REQUIRE(tb_sprite_player_play(&player, sheet, name));
        /* Sixteenths of a millisecond add up exactly. One to begin with
         * and an even number each tick keep the time off every whole
         * millisecond, and so off the edge between two steps, where either
         * is right. */
        (void)tb_sprite_player_advance(&player, 1.0 / 16000.0, NULL);
        for (size_t tick = 0; tick < 60; tick++)
        {
            const uint64_t sixteenths = (tb_test_random_below(tick % 9 == 0 ? 40000 : 800) + 1) * 2;

            elapsed_sixteenths += sixteenths;
            (void)tb_sprite_player_advance(&player, (double)sixteenths / 16000.0, NULL);
            const size_t expected = tb_sprite_animation_step_at(animation, elapsed_sixteenths / 16);
            TB_TEST_CONTEXT("round %zu: %s at %llu/16 ms", round, name,
                            (unsigned long long)elapsed_sixteenths);
            TB_TEST_EXPECT_UINT(player.step, ==, expected);
            TB_TEST_EXPECT_POINTER(tb_sprite_player_frame(&player), ==,
                                   tb_sprite_sheet_frame(sheet, animation->steps[expected].frame));
        }
    }
    tb_sprite_sheet_destroy(sheet);
}

/* An animation that plays once holds its last step and says that it ended,
 * once; playing it again starts it again. */
TB_TEST(sprite_player, an_animation_that_plays_once_ends_and_holds)
{
    tb_sprite_sheet *const sheet = make_sheet();
    tb_sprite_player player = TB_SPRITE_PLAYER_INIT;

    TB_TEST_REQUIRE(tb_sprite_player_play(&player, sheet, "once"));
    TB_TEST_EXPECT_UINT(tb_sprite_player_advance(&player, 0.44, NULL), ==,
                        TB_SPRITE_PLAYER_STEPPED);
    TB_TEST_EXPECT(!player.has_ended);
    TB_TEST_EXPECT_UINT(tb_sprite_player_advance(&player, 10.0, NULL), ==, TB_SPRITE_PLAYER_ENDED);
    TB_TEST_EXPECT(player.has_ended);
    TB_TEST_EXPECT_STRING(tb_sprite_player_frame(&player)->name, ==, "f_3");
    TB_TEST_EXPECT_UINT(tb_sprite_player_advance(&player, 10.0, NULL), ==, 0);

    /* Asked to play what it already plays, a player goes on; one that
     * ended starts again. */
    TB_TEST_REQUIRE(tb_sprite_player_play(&player, sheet, "once"));
    TB_TEST_EXPECT(!player.has_ended);
    TB_TEST_EXPECT_STRING(tb_sprite_player_frame(&player)->name, ==, "f_0");
    (void)tb_sprite_player_advance(&player, 0.15, NULL);
    TB_TEST_REQUIRE(tb_sprite_player_play(&player, sheet, "once"));
    TB_TEST_EXPECT_STRING(tb_sprite_player_frame(&player)->name, ==, "f_1");
    TB_TEST_REQUIRE(tb_sprite_player_play(&player, sheet, "loop"));
    TB_TEST_EXPECT_STRING(tb_sprite_player_frame(&player)->name, ==, "f_0");
    tb_sprite_player_start(&player, sheet, player.animation);
    TB_TEST_EXPECT_FLOAT(player.step_seconds, ==, 0.0);

    /* No such animation changes nothing. */
    (void)tb_sprite_player_advance(&player, 0.15, NULL);
    TB_TEST_EXPECT(!tb_sprite_player_play(&player, sheet, "fly"));
    TB_TEST_EXPECT_STRING(tb_sprite_player_frame(&player)->name, ==, "f_1");
    tb_sprite_sheet_destroy(sheet);
}

/* The marked frame is reported each time the player comes to it, also when
 * one long advance passes it several times, and loops are counted. */
TB_TEST(sprite_player, it_counts_loops_and_the_marked_frame_however_long_the_time)
{
    tb_sprite_sheet *const sheet = make_sheet();
    tb_sprite_player player = TB_SPRITE_PLAYER_INIT;
    tb_sprite_player_report report = {0};

    /* The frame a foot lands in: f_2, the loop's third step. */
    player.mark = tb_sprite_sheet_find_frame(sheet, "f_2");
    TB_TEST_REQUIRE(tb_sprite_player_play(&player, sheet, "loop"));
    TB_TEST_EXPECT_UINT(tb_sprite_player_advance(&player, 0.25, &report), ==,
                        TB_SPRITE_PLAYER_STEPPED);
    TB_TEST_EXPECT_UINT(report.marks, ==, 0);
    TB_TEST_EXPECT_UINT(tb_sprite_player_advance(&player, 0.1, &report), ==,
                        TB_SPRITE_PLAYER_STEPPED | TB_SPRITE_PLAYER_MARKED);
    TB_TEST_EXPECT_UINT(report.marks, ==, 1);
    TB_TEST_EXPECT_UINT(report.loops, ==, 0);

    /* A round is 0.45 s: ten rounds and a little, in one advance, from
     * 0.35 s in: ten loops and ten marks, and the same step after. */
    const size_t before = player.step;
    TB_TEST_EXPECT_UINT(tb_sprite_player_advance(&player, 4.51, &report), ==,
                        TB_SPRITE_PLAYER_LOOPED | TB_SPRITE_PLAYER_MARKED);
    TB_TEST_EXPECT_UINT(report.loops, ==, 10);
    TB_TEST_EXPECT_UINT(report.marks, ==, 10);
    TB_TEST_EXPECT_UINT(player.step, ==, before);

    /* The same total in small steps reports the same counts. */
    tb_sprite_player fine = TB_SPRITE_PLAYER_INIT;
    uint32_t loops = 0;
    uint32_t marks = 0;
    fine.mark = player.mark;
    TB_TEST_REQUIRE(tb_sprite_player_play(&fine, sheet, "ping"));
    tb_sprite_player coarse = fine;
    for (size_t tick = 0; tick < 640; tick++)
    {
        (void)tb_sprite_player_advance(&fine, 1.0 / 64.0, &report);
        loops += report.loops;
        marks += report.marks;
    }
    (void)tb_sprite_player_advance(&coarse, 10.0, &report);
    TB_TEST_EXPECT_UINT(report.loops, ==, loops);
    TB_TEST_EXPECT_UINT(report.marks, ==, marks);
    TB_TEST_EXPECT_UINT(coarse.step, ==, fine.step);
    /* A ping-pong round is 0.75 s and passes f_2 twice. */
    TB_TEST_EXPECT_UINT(loops, ==, 13);
    TB_TEST_EXPECT_UINT(marks, ==, 26);
    tb_sprite_sheet_destroy(sheet);
}

/* Speed, the loop and the mark are the caller's to change while it plays;
 * and playing allocates nothing. */
TB_TEST(sprite_player, its_speed_and_loop_are_the_callers_and_it_allocates_nothing)
{
    tb_sprite_sheet *const sheet = make_sheet();
    tb_sprite_player player = TB_SPRITE_PLAYER_INIT;
    const size_t allocations = tb_memory_allocations_made();

    TB_TEST_REQUIRE(tb_sprite_player_play(&player, sheet, "loop"));
    player.speed = 2.0;
    (void)tb_sprite_player_advance(&player, 0.05, NULL);
    TB_TEST_EXPECT_STRING(tb_sprite_player_frame(&player)->name, ==, "f_1");
    player.speed = 0.0;
    TB_TEST_EXPECT_UINT(tb_sprite_player_advance(&player, 100.0, NULL), ==, 0);
    TB_TEST_EXPECT_STRING(tb_sprite_player_frame(&player)->name, ==, "f_1");

    /* A looping animation told to play once ends at its last step. */
    player.speed = 1.0;
    player.loop = TB_SPRITE_ONCE;
    TB_TEST_EXPECT_UINT(tb_sprite_player_advance(&player, 100.0, NULL), ==,
                        TB_SPRITE_PLAYER_STEPPED | TB_SPRITE_PLAYER_ENDED);
    TB_TEST_EXPECT_STRING(tb_sprite_player_frame(&player)->name, ==, "f_3");
    for (size_t tick = 0; tick < 1000; tick++)
    {
        TB_TEST_REQUIRE(tb_sprite_player_play(&player, sheet, tick % 200 < 100 ? "ping" : "loop"));
        (void)tb_sprite_player_advance(&player, 1.0 / 60.0, NULL);
    }
    TB_TEST_EXPECT_UINT(tb_memory_allocations_made(), ==, allocations);
    tb_sprite_sheet_destroy(sheet);
}
