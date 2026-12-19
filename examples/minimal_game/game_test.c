/* The game, played with no player: the same application that main.c runs,
 * opened and stepped by the test, on a clock of the test's own, with keys
 * given to its loop as the window would give them. It draws with the null
 * renderer, so nothing is shown, and its sound is then offline, so nothing
 * is heard.
 *
 * A step is one frame. The clock moves a hundredth of a second a frame, by
 * the frame limit the command line sets, and the game ticks a hundred
 * times a second: a tick a frame, whatever the machine, each of which
 * moves the sprite by the same amount.
 *
 * The window is a real one, and may lose the focus to another program
 * while the test runs, which lets go of every key. The test therefore
 * holds a key until the sprite is where that many ticks put it: a tick
 * that was lost to the focus is made again, and one too many would show.
 *
 * Exit status: 0 when the game did what its keys said; 1, with what
 * differed on standard error, when it did not; 77 where there is no window
 * system. */
#include "game.h"

#include "badger/audio.h"
#include "badger/fmt.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>

/* What a tick moves the sprite, at a hundred ticks a second. */
#define TICK_DISTANCE ((double)GAME_SPEED / 100.0)
/* The most frames a key is held for before the test gives up. */
#define MOST_FRAMES 500u
/* How near two positions are to be the same. */
#define NEAR 0.001

/* A clock that only moves when it is waited on. */
static uint64_t clock_now(void *context)
{
    const uint64_t *const now = context;

    return *now;
}

static void clock_wait_until(void *context, uint64_t nanoseconds)
{
    uint64_t *const now = context;

    if (nanoseconds > *now)
    {
        *now = nanoseconds;
    }
}

static void key(tb_app *app, tb_window_event_type type, tb_key which)
{
    tb_game_loop_inject(tb_app_loop(app), &(tb_window_event){.type = type, .key = which});
}

/* Hold a key, a frame at a time, until the sprite has moved to where it
 * should come to rest, then let the key go. */
static void hold_until(tb_app *app, const game *state, tb_key which, double x)
{
    const bool rightward = x > (double)state->position.x;

    for (size_t frame = 0; frame < MOST_FRAMES; frame++)
    {
        const double at = (double)state->position.x;
        if ((rightward && at >= x - NEAR) || (!rightward && at <= x + NEAR))
        {
            break;
        }
        key(app, TB_WINDOW_EVENT_KEY_DOWN, which);
        if (!tb_app_step(app))
        {
            break;
        }
    }
    key(app, TB_WINDOW_EVENT_KEY_UP, which);
}

/* Whether a value is what was expected; says so if not. */
static bool expect(const char *what, double value, double expected)
{
    const double difference = value > expected ? value - expected : expected - value;

    if (difference <= NEAR)
    {
        return true;
    }
    (void)tb_fmt_print_error("minimal_game_test: %s is %.3f, not %.3f\n", what, value, expected);
    return false;
}

int main(void)
{
    char program[] = "minimal_game_test";
    char windowed[] = "--display.window_mode=windowed";
    char limit[] = "--display.frame_limit=100";
    char background[] = "--display.background_frame_limit=100";
    char unfocused[] = "--gameplay.pause_when_unfocused=false";
    char *values[] = {program, windowed, limit, background, unfocused};
    uint64_t now = 0;
    const tb_game_clock clock = {.now = clock_now, .wait_until = clock_wait_until, .context = &now};
    game state = {.position = {64.0f, 64.0f}};
    tb_app_desc desc = game_describe(&state, (int)(sizeof(values) / sizeof(values[0])), values);
    tb_app_report report = {0};
    tb_app *app = NULL;
    tb_audio_status sound = {0};
    bool passed = true;

    desc.renderer = "null";
    desc.clock = &clock;
    desc.tick_rate = 100;
    if (tb_app_open(&desc, &app, &report) != TB_APP_OK)
    {
        return report.result == TB_APP_NO_WINDOW ? GAME_EXIT_CANNOT_RUN_HERE : EXIT_FAILURE;
    }
    /* Right for ten ticks, then left for five: half way back. A sprite
     * that moved by anything but whole ticks would stop short or go past. */
    hold_until(app, &state, TB_KEY_RIGHT, 64.0 + 10.0 * TICK_DISTANCE);
    passed = expect("the sprite's x after ten ticks to the right", (double)state.position.x,
                    64.0 + 10.0 * TICK_DISTANCE) &&
             passed;
    hold_until(app, &state, TB_KEY_LEFT, 64.0 + 5.0 * TICK_DISTANCE);
    passed = expect("the sprite's x after five ticks to the left", (double)state.position.x,
                    64.0 + 5.0 * TICK_DISTANCE) &&
             passed;
    /* With no key held, it stays where it is. */
    for (size_t frame = 0; frame < 5; frame++)
    {
        (void)tb_app_step(app);
    }
    passed = expect("the sprite's x with no key held", (double)state.position.x,
                    64.0 + 5.0 * TICK_DISTANCE) &&
             passed;
    /* Space plays the sound: it is decoded once, and kept. */
    for (size_t frame = 0; frame < MOST_FRAMES && sound.cached_sounds == 0; frame++)
    {
        key(app, TB_WINDOW_EVENT_KEY_DOWN, TB_KEY_SPACE);
        (void)tb_app_step(app);
        key(app, TB_WINDOW_EVENT_KEY_UP, TB_KEY_SPACE);
        tb_audio_get_status(tb_app_audio(app), &sound);
    }
    passed = expect("the sounds played and kept", (double)sound.cached_sounds, 1.0) && passed;
    passed = expect("where the sound goes, 2 being offline", (double)sound.output,
                    (double)TB_AUDIO_OUTPUT_OFFLINE) &&
             passed;
    passed = expect("the status of a game that was closed", (double)tb_app_close(app, NULL), 0.0) &&
             passed;
    return passed ? EXIT_SUCCESS : EXIT_FAILURE;
}
