/* What the application runner's sources share: the application's state, the
 * table of functions a front is run by, and what every front asks of the
 * runner. The runner (app.c) opens nothing of a front itself and names no
 * front's modules: it calls the driver its profile names, so that a program
 * linked statically carries the fronts its profiles name and no other.
 *
 *   app.c           the runner: open, step and close; reports; posted
 *                   functions and waking; requests to stop; the scheduler;
 *                   the ticks of a front without a window; and what an
 *                   application reads of any front
 *   app_profile.c   whether a platform runs a profile, and names
 *   app_profiles.c  the registry of profiles, which names all six
 *   app_none.c      no front: `main`, or `tick`; the console profile
 *   app_terminal.c  a terminal: its screen, its events and its ticks; the
 *                   console GUI's profile
 *   app_window.c    a window: settings, a window, a renderer, a GUI, sound
 *                   and a loop; the profiles with a window */
#ifndef TB_APP_INTERNAL_H
#define TB_APP_INTERNAL_H

#include "badger/app.h"
#include "badger/shader_cache.h"
#include "badger/thread.h"
#include "badger/ui.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* How a front is run. `open_front` opens what the front needs and returns false
 * once it has called tb_app_fail(); `close_front` closes what it opened, as
 * far as it got, and calls tb_app_finish_work() while the front still
 * stands. `wake` is called from any thread. */
struct tb_app_front_functions
{
    tb_app_front front;
    bool (*open_front)(tb_app *app);
    bool (*step)(tb_app *app);
    void (*close_front)(tb_app *app);
    void (*quit)(tb_app *app); /* NULL when quitting needs nothing of the front */
    void (*wake)(tb_app *app); /* NULL when the front waits on the runner's condition */
    /* Tell the user of a failure, once everything is closed; NULL for a front whose
     * user reads the streams. */
    bool (*tell)(const char *program, const char *message);
};

/* The engine's drivers, each defined in its front's source. */
extern const tb_app_front_functions tb_app_window_front;
extern const tb_app_front_functions tb_app_terminal_front;
extern const tb_app_front_functions tb_app_none_front;

/* A module attached, and the handle it is known by; 0 once detached. */
typedef struct tb_app_rider
{
    tb_app_attachment attachment;
    uint64_t id;
} tb_app_rider;

/* A function posted, and what it is given. */
typedef struct tb_app_posted
{
    tb_app_post_function *function;
    void *user;
} tb_app_posted;

struct tb_app
{
    tb_app_desc description; /* the caller's, copied */
    const tb_app_desc *desc; /* &description */
    tb_app_profile profile;  /* the description's, with its changes */
    tb_allocator allocator;
    tb_game_clock clock;
    bool platform_clock;  /* the clock is the platform's: waits end when woken */
    tb_app_report report; /* the last failure */
    int status;
    bool quitting;
    bool failed;  /* a failure ends the run */
    bool opened;  /* the driver's open was called: its close is owed */
    bool started; /* start was called, and returned true */

    /* Requests to stop. */
    bool shutdown_held;
    size_t shutdown_seen; /* requests followed so far */

    /* The scheduler. */
    struct tb_jobs *jobs;
    bool owns_jobs;

    /* Posted functions and waking: guarded by `lock`. */
    tb_mutex lock;
    tb_condition wake_condition;
    bool woken;
    tb_app_posted *posted;
    size_t posted_count;
    size_t posted_capacity;

    /* The ticks of a front without a window. */
    tb_game_time time;
    uint64_t tick_period; /* nanoseconds; 0 without a tick */
    uint64_t next_tick;   /* when the next is due */
    uint64_t last_tick;   /* when the last ran, or the run began */

    /* What is attached: in the order attached. One detached while the
     * runner is calling them keeps its place, with an id of 0, until the
     * call is over. */
    tb_app_rider *riders;
    size_t rider_count;
    size_t rider_capacity;
    uint64_t rider_serial; /* the last id given */
    size_t riding;         /* calls of the attachments under way */
    bool riders_detached;  /* some have an id of 0 */

    /* Resources. */
    struct tb_vfs *vfs;
    bool owns_vfs;

    /* A window's. */
    tb_settings *settings;
    bool owns_settings;
    tb_engine_settings own_engine; /* the engine's settings, when the runner made them */
    const tb_engine_settings *engine;
    char *player_path;         /* the player's settings file, when the runner keeps one */
    uint64_t settings_version; /* of the registry, when the run began */
    tb_window_system *system;
    tb_window *window;
    tb_shader_cache *shader_cache;
    tb_renderer *renderer;
    tb_font_catalog *catalog;
    tb_ui_fonts fonts;
    tb_gui *gui;
    tb_game_loop *loop;
    tb_input *input;             /* the loop's, or the description's; NULL without one */
    tb_gamepad_system *gamepads; /* likewise */
    struct tb_audio *audio;
    struct tb_save_games *saves; /* NULL unless the description asked for them */
    bool audio_paused;           /* as the sound was last told */
    tb_camera camera;
    tb_vec4 clear;
    bool clear_chosen; /* the application set it: it no longer follows the look */
    uint64_t vsync_version;
    uint64_t renderer_version; /* of `graphics.renderer`, as last followed */
    bool in_frame;             /* between tb_app_begin_frame() and tb_app_end_frame() */

    /* A terminal's. */
    tb_terminal *terminal;
    bool owns_terminal;
    bool was_raw;
    tb_screen *screen;
    uint64_t drawn; /* draws so far */
};

/* Report a failure that ends the run: keep it, tell the application or
 * standard error, and make the run's status a failure's. `why` may be NULL. */
void tb_app_fail(tb_app *app, tb_app_result result, const char *what, const char *why);

/* Report a failure the run goes on from: keep it and tell it, and leave
 * the status alone. */
void tb_app_note(tb_app *app, tb_app_result result, const char *what, const char *why);

/* Run what was posted, in order. */
void tb_app_run_posted(tb_app *app);

/* Whether a request to stop has come that the runner has not yet followed;
 * it is then counted as followed. */
bool tb_app_stop_requested(tb_app *app);

/* Whether such a request has come, without counting it as followed. */
bool tb_app_stop_pending(const tb_app *app);

/* What a front does before it closes what posted functions may use: finish
 * the runner's own scheduler's jobs, destroy it, and run what was posted
 * and not yet run. Safe to call again. */
void tb_app_finish_work(tb_app *app);

/* The scheduler, made if the runner is to make one and has not; NULL when
 * the description wants none. */
struct tb_jobs *tb_app_make_jobs(tb_app *app);

/* The time now, by the application's clock, in nanoseconds. */
uint64_t tb_app_now(const tb_app *app);

/* Begin the ticks of a front without a window, when the application has a
 * tick: the first is due a period from now. */
void tb_app_begin_ticks(tb_app *app);

/* When the next tick is due; UINT64_MAX without a tick. */
uint64_t tb_app_tick_due(const tb_app *app);

/* Call `tick` if it is due, and say whether it was. */
bool tb_app_run_tick(tb_app *app);

/* Wait until a time, or until woken when the
 * clock is the platform's. A wake that came before the wait ends it at
 * once, and is used up. */
void tb_app_wait_until(tb_app *app, uint64_t deadline);

/* Call the `frame` of what is attached, in the order attached. */
void tb_app_ride_frame(tb_app *app, const tb_game_time *time);

/* Give an event to what is attached, in the order attached, until one
 * takes it; whether one did. */
bool tb_app_ride_event(tb_app *app, const tb_window_event *event);

/* Call the `draw_over_gui` of what is attached, in the order attached. */
void tb_app_ride_draw(tb_app *app);

/* Whether tb_app_wake() was called since the last wait or the last call of
 * this; it is then used up. For a front that waits on something of its own. */
bool tb_app_take_wake(tb_app *app);

#endif
