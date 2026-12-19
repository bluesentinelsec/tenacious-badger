/* A simulation runs with no window, no renderer and no real time: the game
 * loop, the settings it reads, and a clock of the program's own are all it
 * names. A ball falls for one simulated second in fixed ticks, as fast as
 * the machine runs them, and ends where the same sum worked out by hand
 * says: the loop adds nothing and drops nothing. */
#include "badger/engine_settings.h"
#include "badger/fmt.h"
#include "badger/game_loop.h"
#include "badger/settings.h"

#include <stdint.h>
#include <stdlib.h>

/* Meters a second, each second. */
#define GRAVITY (-9.81)
/* How long the ball falls, in simulated seconds. */
#define FALL_SECONDS 1.0
/* What each frame costs on the program's clock, in nanoseconds: a frame at
 * 60 a second. No time passes but what the program says. */
#define FRAME_NANOSECONDS UINT64_C(16666667)

/* The ball, the loop that moves it, and the clock the loop reads. */
typedef struct ball_simulation
{
    tb_game_loop *loop;
    uint64_t now; /* the clock, in nanoseconds */
    uint64_t ticks;
    double height;
    double speed;
} ball_simulation;

static uint64_t clock_now(void *context)
{
    const ball_simulation *const simulation = context;

    return simulation->now;
}

static void clock_wait_until(void *context, uint64_t nanoseconds)
{
    ball_simulation *const simulation = context;

    if (nanoseconds > simulation->now)
    {
        simulation->now = nanoseconds;
    }
}

/* One step of the ball: its speed, then its height by that speed. */
static void fall(double *height, double *speed, double seconds)
{
    *speed += GRAVITY * seconds;
    *height += *speed * seconds;
}

static void on_tick(void *context, const tb_game_time *time)
{
    ball_simulation *const simulation = context;

    fall(&simulation->height, &simulation->speed, time->tick_seconds);
    simulation->ticks++;
    if (time->seconds + time->tick_seconds >= FALL_SECONDS)
    {
        tb_game_loop_quit(simulation->loop);
    }
}

static void on_frame(void *context, const tb_game_time *time)
{
    ball_simulation *const simulation = context;

    (void)time;
    simulation->now += FRAME_NANOSECONDS;
}

int main(void)
{
    tb_settings *const settings = tb_settings_create();
    tb_engine_settings engine = {0};
    ball_simulation simulation = {0};
    tb_game_clock clock = {.now = clock_now, .wait_until = clock_wait_until};
    double expected_height = 0.0;
    double expected_speed = 0.0;
    double tick_seconds = 0.0;
    int status = EXIT_FAILURE;

    tb_engine_settings_add(settings, NULL, &engine);
    tick_seconds = 1.0 / (double)tb_setting_integer(engine.engine.tick_rate);
    clock.context = &simulation;
    simulation.loop = tb_game_loop_create(&(tb_game_loop_options){
        .settings = &engine,
        .clock = &clock,
        .disable_input = true,
        .disable_gamepads = true,
        .callbacks = {.tick = on_tick, .frame = on_frame, .context = &simulation}});
    tb_game_loop_run(simulation.loop);

    /* The same fall, by the same steps, with no loop. */
    for (uint64_t tick = 0; tick < simulation.ticks; tick++)
    {
        fall(&expected_height, &expected_speed, tick_seconds);
    }
    if (simulation.ticks == 0 || (double)simulation.ticks * tick_seconds < FALL_SECONDS ||
        simulation.height != expected_height)
    {
        (void)tb_fmt_print_error("isolation_simulation: %llu ticks left the ball at %f, not %f\n",
                                 (unsigned long long)simulation.ticks, simulation.height,
                                 expected_height);
        goto cleanup;
    }
    (void)tb_fmt_print("isolation_simulation: %llu ticks, and the ball fell %.3f meters\n",
                       (unsigned long long)simulation.ticks, -simulation.height);
    status = EXIT_SUCCESS;

cleanup:
    tb_game_loop_destroy(simulation.loop);
    tb_settings_destroy(settings);
    return status;
}
