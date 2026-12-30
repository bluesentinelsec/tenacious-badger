/* The application runner, the productivity layer of badger/app.h: an
 * application opened, stepped and closed, and what an application reads of
 * any front. The runner opens nothing of a front itself: it calls the
 * driver the profile names (app_internal.h), and so names none of a
 * front's modules. What it does itself is what every front has: reports of
 * failure, functions posted from other threads and waking, requests to
 * stop, the job scheduler, and the ticks of a front without a window. Each
 * opinion is a field of the profile or of the description, or a setting,
 * and everything opened is handed to the application. */
#include "app_internal.h"

#include "badger/assert.h"
#include "badger/fmt.h"
#include "badger/jobs.h"
#include "badger/platform.h"
#include "badger/shutdown.h"
#include "badger/str.h"

#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>

/* The longer side of the window a stub is simulated in, in logical units:
 * what fits a laptop's display with room around it. */
#define TB_APP_SIMULATED_SIDE 800u

/* Seconds between the ticks of a front without a window, when the
 * description gives none. */
#define TB_APP_TICK_SECONDS 1.0

#define TB_APP_NANOSECONDS_PER_SECOND 1000000000.0

/* The functions posted that the queue first has room for. */
#define TB_APP_POSTED_CAPACITY 16u

static const char *const tb_app_result_names[] = {
    "ok",
    "invalid argument",
    "not implemented",
    "no window",
    "no renderer",
    "no terminal",
    "no sound",
    "start refused",
    "graphics device lost",
    "terminal failed",
    "renderer switch refused",
    "no shutdown requests",
    "no saved games",
};

const char *tb_app_result_name(tb_app_result result)
{
    const size_t count = sizeof(tb_app_result_names) / sizeof(tb_app_result_names[0]);

    return (size_t)result < count ? tb_app_result_names[result] : "unknown result";
}

/* ---------------------------------------------------------------------------
 * The profile and the clock.
 * ------------------------------------------------------------------------- */

/* The size of the window a stub is simulated in: its design's shape, its
 * longer side TB_APP_SIMULATED_SIDE units. */
static void tb_app_simulated_size(const tb_app_profile *profile, uint32_t *width, uint32_t *height)
{
    const uint32_t design_width = profile->policy.design_width;
    const uint32_t design_height = profile->policy.design_height;
    const uint32_t longer = design_width > design_height ? design_width : design_height;

    if (design_width == 0 || design_height == 0)
    {
        return;
    }
    *width = (uint32_t)((uint64_t)design_width * TB_APP_SIMULATED_SIDE / longer);
    *height = (uint32_t)((uint64_t)design_height * TB_APP_SIMULATED_SIDE / longer);
}

/* The description's profile, with the description's own changes, and the
 * shape of a desktop window for a stub that is simulated. */
static void tb_app_choose_profile(tb_app *app)
{
    const tb_app_desc *const desc = app->desc;

    app->profile = *desc->profile;
    if (desc->design_width > 0 && desc->design_height > 0)
    {
        app->profile.policy.design_width = desc->design_width;
        app->profile.policy.design_height = desc->design_height;
    }
    if (desc->orientations != 0)
    {
        app->profile.orientations = desc->orientations;
    }
    if (desc->look != NULL)
    {
        app->profile.look = desc->look;
    }
    if (desc->simulate && app->profile.host != TB_APP_HOST_DESKTOP)
    {
        app->profile.window_mode = TB_WINDOW_MODE_WINDOWED;
        tb_app_simulated_size(&app->profile, &app->profile.window_width,
                              &app->profile.window_height);
    }
}

static uint64_t tb_app_platform_now(void *context)
{
    (void)context;
    return tb_platform_clock_nanoseconds();
}

static void tb_app_platform_wait_until(void *context, uint64_t nanoseconds)
{
    (void)context;
    tb_platform_wait_until(nanoseconds);
}

static void tb_app_choose_clock(tb_app *app)
{
    const tb_game_clock *const clock = app->desc->clock;

    if (clock != NULL)
    {
        TB_ASSERT_MSG(clock->now != NULL && clock->wait_until != NULL,
                      "a clock tells the time and waits");
        app->clock = *clock;
        return;
    }
    app->clock = TB_LITERAL(tb_game_clock){.now = tb_app_platform_now,
                                           .wait_until = tb_app_platform_wait_until};
    app->platform_clock = true;
}

uint64_t tb_app_now(const tb_app *app)
{
    return app->clock.now(app->clock.context);
}

/* ---------------------------------------------------------------------------
 * Reports.
 * ------------------------------------------------------------------------- */

/* Keep a report, and tell it: to the application's callback, or to standard
 * error. */
static void tb_app_tell(tb_app *app, tb_app_result result, int status, const char *what,
                        const char *why)
{
    const tb_app_callbacks *const callbacks = &app->desc->callbacks;

    app->report = TB_LITERAL(tb_app_report){.result = result, .status = status};
    if (why != NULL && why[0] != '\0')
    {
        (void)tb_fmt_buffer(app->report.message, sizeof(app->report.message), "%s: %s", what, why);
    }
    else
    {
        (void)tb_fmt_buffer(app->report.message, sizeof(app->report.message), "%s", what);
    }
    if (callbacks->report != NULL)
    {
        callbacks->report(app, &app->report, callbacks->user);
        return;
    }
    (void)tb_fmt_print_error("%s: %s: %s\n", app->desc->name, status != 0 ? "error" : "warning",
                             app->report.message);
}

void tb_app_fail(tb_app *app, tb_app_result result, const char *what, const char *why)
{
    const int status =
        result == TB_APP_NOT_IMPLEMENTED ? TB_APP_EXIT_NOT_IMPLEMENTED : EXIT_FAILURE;
    /* A failure before the front is opened has no front to stop, and may
     * be that the profile names none. */
    const tb_app_front_functions *const driver = app->opened ? app->profile.driver : NULL;

    app->status = status;
    app->failed = true;
    app->quitting = true;
    if (driver != NULL && driver->quit != NULL)
    {
        driver->quit(app);
    }
    tb_app_tell(app, result, status, what, why);
}

void tb_app_note(tb_app *app, tb_app_result result, const char *what, const char *why)
{
    tb_app_tell(app, result, 0, what, why);
}

void tb_app_last_report(const tb_app *app, tb_app_report *report)
{
    TB_ASSERT(app != NULL);
    TB_ASSERT(report != NULL);
    *report = app->report;
}

/* ---------------------------------------------------------------------------
 * Functions posted from other threads, and waking.
 * ------------------------------------------------------------------------- */

void tb_app_wake(tb_app *app)
{
    TB_ASSERT(app != NULL);
    tb_mutex_lock(&app->lock);
    app->woken = true;
    tb_condition_wake_all(&app->wake_condition);
    tb_mutex_unlock(&app->lock);
    if (app->profile.driver->wake != NULL)
    {
        app->profile.driver->wake(app);
    }
}

bool tb_app_take_wake(tb_app *app)
{
    bool woken = false;

    tb_mutex_lock(&app->lock);
    woken = app->woken;
    app->woken = false;
    tb_mutex_unlock(&app->lock);
    return woken;
}

void tb_app_wait_until(tb_app *app, uint64_t deadline)
{
    if (!app->platform_clock)
    {
        /* A clock of the caller's waits as it likes, and is not woken. */
        if (!tb_app_take_wake(app) && tb_app_now(app) < deadline)
        {
            app->clock.wait_until(app->clock.context, deadline);
        }
        return;
    }
    tb_mutex_lock(&app->lock);
    while (!app->woken)
    {
        const uint64_t now = tb_platform_clock_nanoseconds();
        if (now >= deadline)
        {
            break;
        }
        (void)tb_condition_wait_for(&app->wake_condition, &app->lock, deadline - now);
    }
    app->woken = false;
    tb_mutex_unlock(&app->lock);
}

void tb_app_post(tb_app *app, tb_app_post_function *function, void *user)
{
    TB_ASSERT(app != NULL);
    TB_ASSERT(function != NULL);
    tb_mutex_lock(&app->lock);
    if (app->posted_count == app->posted_capacity)
    {
        const size_t capacity =
            app->posted_capacity > 0 ? app->posted_capacity * 2 : TB_APP_POSTED_CAPACITY;
        app->posted = (tb_app_posted *)tb_allocator_realloc(
            &app->allocator, app->posted, app->posted_capacity * sizeof(*app->posted),
            capacity * sizeof(*app->posted), TB_ALIGN_OF(tb_app_posted));
        app->posted_capacity = capacity;
    }
    app->posted[app->posted_count] = TB_LITERAL(tb_app_posted){.function = function, .user = user};
    app->posted_count++;
    tb_mutex_unlock(&app->lock);
    tb_app_wake(app);
}

/* Take what was posted: the caller's to run and to release. */
static tb_app_posted *tb_app_take_posted(tb_app *app, size_t *count, size_t *capacity)
{
    tb_app_posted *posted = NULL;

    tb_mutex_lock(&app->lock);
    posted = app->posted;
    *count = app->posted_count;
    *capacity = app->posted_capacity;
    app->posted = NULL;
    app->posted_count = 0;
    app->posted_capacity = 0;
    tb_mutex_unlock(&app->lock);
    return posted;
}

void tb_app_run_posted(tb_app *app)
{
    size_t count = 0;
    size_t capacity = 0;
    tb_app_posted *const posted = tb_app_take_posted(app, &count, &capacity);

    /* The lock is not held while they run: a function may post another,
     * which the next step runs. */
    for (size_t index = 0; index < count; index++)
    {
        posted[index].function(app, posted[index].user);
    }
    tb_allocator_free(&app->allocator, posted, capacity * sizeof(*posted),
                      TB_ALIGN_OF(tb_app_posted));
}

/* Whether anything is posted and not yet run. */
static bool tb_app_has_posted(tb_app *app)
{
    bool has = false;

    tb_mutex_lock(&app->lock);
    has = app->posted_count > 0;
    tb_mutex_unlock(&app->lock);
    return has;
}

/* ---------------------------------------------------------------------------
 * Requests to stop.
 * ------------------------------------------------------------------------- */

/* A request is delivered on a thread that is not the application's: end
 * the wait the application is in, so that its step follows the request. */
static void tb_app_on_shutdown(tb_shutdown_reason reason, void *context)
{
    (void)reason;
    tb_app_wake((tb_app *)context);
}

/* Ask to be told of requests to stop, in place of being ended by them. A
 * program that is its `main` is left as it was: its whole run is one step,
 * so the runner has no step between which to follow a request, and holding
 * the interface would only make the program deaf to an interrupt. */
static void tb_app_hold_shutdown(tb_app *app)
{
    const bool is_its_main =
        app->profile.front == TB_APP_FRONT_NONE && app->desc->callbacks.main != NULL;
    tb_shutdown_result result = TB_SHUTDOWN_OK;

    if (app->desc->no_shutdown || is_its_main)
    {
        return;
    }
    result = tb_shutdown_acquire();
    if (result == TB_SHUTDOWN_OK)
    {
        result = tb_shutdown_listen(tb_app_on_shutdown, app);
        if (result != TB_SHUTDOWN_OK)
        {
            tb_shutdown_release();
        }
    }
    if (result != TB_SHUTDOWN_OK)
    {
        tb_app_note(app, TB_APP_NO_SHUTDOWN, "requests to stop cannot be heard",
                    tb_shutdown_result_name(result));
        return;
    }
    app->shutdown_held = true;
}

static void tb_app_release_shutdown(tb_app *app)
{
    if (!app->shutdown_held)
    {
        return;
    }
    tb_shutdown_unlisten(tb_app_on_shutdown, app);
    tb_shutdown_release();
    app->shutdown_held = false;
}

bool tb_app_stop_pending(const tb_app *app)
{
    return app->shutdown_held && tb_shutdown_request_count() > app->shutdown_seen;
}

bool tb_app_stop_requested(tb_app *app)
{
    size_t count = 0;

    if (!app->shutdown_held)
    {
        return false;
    }
    count = tb_shutdown_request_count();
    if (count <= app->shutdown_seen)
    {
        /* Fewer than were followed: the application forgot them
         * (tb_shutdown_clear()), and the next is new again. */
        app->shutdown_seen = count;
        return false;
    }
    app->shutdown_seen = count;
    return true;
}

/* ---------------------------------------------------------------------------
 * The scheduler.
 * ------------------------------------------------------------------------- */

struct tb_jobs *tb_app_make_jobs(tb_app *app)
{
    if (app->jobs == NULL && !app->desc->no_jobs)
    {
        app->jobs = tb_jobs_create(NULL);
        app->owns_jobs = true;
    }
    return app->jobs;
}

struct tb_jobs *tb_app_jobs(tb_app *app)
{
    TB_ASSERT(app != NULL);
    return tb_app_make_jobs(app);
}

void tb_app_finish_work(tb_app *app)
{
    if (app->owns_jobs)
    {
        /* Destroying it finishes its jobs, which may post. */
        tb_jobs_destroy(app->jobs);
        app->owns_jobs = false;
    }
    app->jobs = NULL;
    while (tb_app_has_posted(app))
    {
        tb_app_run_posted(app);
    }
}

/* ---------------------------------------------------------------------------
 * The ticks of a front without a window.
 * ------------------------------------------------------------------------- */

void tb_app_begin_ticks(tb_app *app)
{
    const double seconds =
        app->desc->tick_seconds > 0.0 ? app->desc->tick_seconds : TB_APP_TICK_SECONDS;
    const uint64_t now = tb_app_now(app);

    if (app->desc->callbacks.tick == NULL)
    {
        return;
    }
    app->tick_period = (uint64_t)(seconds * TB_APP_NANOSECONDS_PER_SECOND + 0.5);
    if (app->tick_period == 0)
    {
        app->tick_period = 1;
    }
    app->time = TB_LITERAL(tb_game_time){.tick_seconds = seconds, .focused = true, .visible = true};
    app->last_tick = now;
    app->next_tick = now + app->tick_period;
}

uint64_t tb_app_tick_due(const tb_app *app)
{
    return app->tick_period > 0 ? app->next_tick : UINT64_MAX;
}

bool tb_app_run_tick(tb_app *app)
{
    const tb_app_callbacks *const callbacks = &app->desc->callbacks;
    uint64_t now = 0;

    if (app->tick_period == 0)
    {
        return false;
    }
    now = tb_app_now(app);
    if (now < app->next_tick)
    {
        return false;
    }
    app->time.frame_seconds = (double)(now - app->last_tick) / TB_APP_NANOSECONDS_PER_SECOND;
    callbacks->tick(app, &app->time, callbacks->user);
    app->time.tick++;
    app->time.frame++;
    app->time.seconds += app->time.tick_seconds;
    app->last_tick = now;
    /* A tick that came late is not made up for. */
    app->next_tick += app->tick_period;
    if (app->next_tick <= now)
    {
        app->next_tick = now + app->tick_period;
    }
    return true;
}

/* ---------------------------------------------------------------------------
 * Attachments.
 * ------------------------------------------------------------------------- */

tb_app_attached tb_app_attach(tb_app *app, const tb_app_attachment *attachment)
{
    TB_ASSERT(app != NULL);
    TB_ASSERT(attachment != NULL);
    if (app->rider_count == app->rider_capacity)
    {
        const size_t capacity = app->rider_capacity > 0 ? app->rider_capacity * 2 : 4;
        app->riders = (tb_app_rider *)tb_allocator_realloc(
            &app->allocator, app->riders, app->rider_capacity * sizeof(*app->riders),
            capacity * sizeof(*app->riders), TB_ALIGN_OF(tb_app_rider));
        app->rider_capacity = capacity;
    }
    app->rider_serial++;
    app->riders[app->rider_count] =
        TB_LITERAL(tb_app_rider){.attachment = *attachment, .id = app->rider_serial};
    app->rider_count++;
    return TB_LITERAL(tb_app_attached){.id = app->rider_serial};
}

/* Close the places of what was detached, keeping the others' order. */
static void tb_app_compact_riders(tb_app *app)
{
    size_t kept = 0;

    for (size_t index = 0; index < app->rider_count; index++)
    {
        if (app->riders[index].id != 0)
        {
            app->riders[kept] = app->riders[index];
            kept++;
        }
    }
    app->rider_count = kept;
    app->riders_detached = false;
}

bool tb_app_detach(tb_app *app, tb_app_attached attached)
{
    TB_ASSERT(app != NULL);
    if (attached.id == 0)
    {
        return false;
    }
    for (size_t index = 0; index < app->rider_count; index++)
    {
        if (app->riders[index].id == attached.id)
        {
            /* Its place is kept while the runner is calling the others. */
            app->riders[index] = TB_LITERAL(tb_app_rider) TB_ZERO;
            app->riders_detached = true;
            if (app->riding == 0)
            {
                tb_app_compact_riders(app);
            }
            return true;
        }
    }
    return false;
}

/* Begin a call of what is attached: how many there are now. One attached
 * during the call is not called in it. */
static size_t tb_app_begin_ride(tb_app *app)
{
    app->riding++;
    return app->rider_count;
}

static void tb_app_end_ride(tb_app *app)
{
    app->riding--;
    if (app->riding == 0 && app->riders_detached)
    {
        tb_app_compact_riders(app);
    }
}

void tb_app_ride_frame(tb_app *app, const tb_game_time *time)
{
    const size_t count = tb_app_begin_ride(app);

    for (size_t index = 0; index < count; index++)
    {
        /* A copy: one that attaches another may move them all. */
        const tb_app_attachment attachment = app->riders[index].attachment;
        if (attachment.frame != NULL)
        {
            attachment.frame(app, time, attachment.user);
        }
    }
    tb_app_end_ride(app);
}

bool tb_app_ride_event(tb_app *app, const tb_window_event *event)
{
    const size_t count = tb_app_begin_ride(app);
    bool taken = false;

    for (size_t index = 0; index < count && !taken; index++)
    {
        const tb_app_attachment attachment = app->riders[index].attachment;
        if (attachment.event != NULL)
        {
            taken = attachment.event(app, event, attachment.user);
        }
    }
    tb_app_end_ride(app);
    return taken;
}

void tb_app_ride_draw(tb_app *app)
{
    const size_t count = tb_app_begin_ride(app);

    for (size_t index = 0; index < count; index++)
    {
        const tb_app_attachment attachment = app->riders[index].attachment;
        if (attachment.draw_over_gui != NULL)
        {
            attachment.draw_over_gui(app, attachment.user);
        }
    }
    tb_app_end_ride(app);
}

/* Tell what is attached that the application stops, the last attached
 * first, and let go of them all: each is told once. */
static void tb_app_ride_stop(tb_app *app)
{
    const size_t count = tb_app_begin_ride(app);

    for (size_t index = count; index > 0; index--)
    {
        const tb_app_attachment attachment = app->riders[index - 1].attachment;
        app->riders[index - 1] = TB_LITERAL(tb_app_rider) TB_ZERO;
        if (attachment.stop != NULL)
        {
            attachment.stop(app, attachment.user);
        }
    }
    app->riders_detached = true;
    tb_app_end_ride(app);
}

/* ---------------------------------------------------------------------------
 * The runner: open, step, close.
 * ------------------------------------------------------------------------- */

/* Call the application's start; false when it refused. */
static bool tb_app_start(tb_app *app)
{
    const tb_app_callbacks *const callbacks = &app->desc->callbacks;

    if (callbacks->start != NULL && !callbacks->start(app, callbacks->user))
    {
        tb_app_fail(app, TB_APP_START_REFUSED, "the application could not start",
                    "its start returned false");
        return false;
    }
    app->started = true;
    return true;
}

/* Call the application's stop, when its start was called and returned true. */
static void tb_app_stop(tb_app *app)
{
    const tb_app_callbacks *const callbacks = &app->desc->callbacks;

    if (app->started && callbacks->stop != NULL)
    {
        callbacks->stop(app, callbacks->user);
    }
    app->started = false;
}

/* Whether the description can be run; when not, the failure is reported. */
static bool tb_app_check(tb_app *app)
{
    const tb_app_front_functions *const driver = app->profile.driver;
    char why[TB_APP_MESSAGE_CAPACITY / 2] = {0};

    if (!app->desc->simulate &&
        tb_app_profile_status(&app->profile, why, sizeof(why)) == TB_APP_PROFILE_NOT_IMPLEMENTED)
    {
        tb_app_fail(app, TB_APP_NOT_IMPLEMENTED, "app: tb_app_open", why);
        return false;
    }
    if (driver == NULL)
    {
        tb_app_fail(app, TB_APP_INVALID, "the profile names nothing to run its front",
                    "set tb_app_profile::driver to tb_app_front_window(), "
                    "tb_app_front_terminal() or tb_app_front_none(), or copy one of the "
                    "engine's profiles");
        return false;
    }
    if (driver->front != app->profile.front)
    {
        tb_app_fail(app, TB_APP_INVALID, "the profile's driver is of another front than its own",
                    tb_app_front_name(app->profile.front));
        return false;
    }
    return true;
}

/* Close what was opened, as far as it got, release the application, and tell its user of
 * the failure that ended it: not before, since a window may fill the screen until then. */
static void tb_app_release(tb_app *app)
{
    const tb_allocator allocator = app->allocator;
    const tb_app_front_functions *const driver = app->profile.driver;
    const tb_app_report failure = app->report;
    const char *const name = app->desc->name;
    /* A run of so many frames is a test's, with nobody to close a box. */
    const bool tells = app->failed && driver != NULL && driver->tell != NULL &&
                       app->desc->callbacks.report == NULL && !app->desc->no_message_box &&
                       app->desc->frames == 0;

    if (app->opened && driver != NULL)
    {
        driver->close_front(app);
    }
    tb_app_finish_work(app);
    tb_app_release_shutdown(app);
    tb_allocator_free(&allocator, app->riders, app->rider_capacity * sizeof(*app->riders),
                      TB_ALIGN_OF(tb_app_rider));
    TB_ALLOCATOR_DELETE(&allocator, tb_app, app);
    if (tells)
    {
        (void)driver->tell(name, failure.message);
    }
}

tb_app_result tb_app_open(const tb_app_desc *desc, tb_app **app, tb_app_report *report)
{
    TB_ASSERT(desc != NULL);
    TB_ASSERT(app != NULL);
    TB_ASSERT_MSG(desc->name != NULL, "an application without a name");
    TB_ASSERT_MSG(desc->profile != NULL, "an application without a profile");
    TB_ASSERT_MSG(desc->tick_seconds >= 0.0, "a tick's length is not negative");
    const tb_allocator allocator = tb_allocator_resolve(desc->allocator);
    tb_app *const made = TB_ALLOCATOR_NEW(&allocator, tb_app);
    tb_app_result result = TB_APP_OK;

    *app = NULL;
    made->allocator = allocator;
    made->description = *desc;
    made->desc = &made->description;
    made->jobs = desc->no_jobs ? NULL : desc->jobs;
    tb_app_choose_profile(made);
    tb_app_choose_clock(made);
    if (!tb_app_check(made))
    {
        goto failed;
    }
    tb_app_hold_shutdown(made);
    made->opened = true;
    if (!made->profile.driver->open_front(made) || !tb_app_start(made))
    {
        goto failed;
    }
    if (report != NULL)
    {
        *report = TB_LITERAL(tb_app_report) TB_ZERO;
    }
    *app = made;
    return TB_APP_OK;

failed:
    result = made->report.result;
    if (report != NULL)
    {
        *report = made->report;
    }
    /* What a start that refused had attached is told all the same. */
    tb_app_ride_stop(made);
    tb_app_release(made);
    return result;
}

bool tb_app_step(tb_app *app)
{
    TB_ASSERT(app != NULL);
    if (app->quitting)
    {
        return false;
    }
    tb_app_run_posted(app);
    /* A posted function may have quit the application. */
    if (app->quitting)
    {
        return false;
    }
    if (!app->profile.driver->step(app))
    {
        app->quitting = true;
    }
    return !app->quitting;
}

int tb_app_close(tb_app *app, tb_app_report *report)
{
    int status = EXIT_SUCCESS;

    if (report != NULL)
    {
        *report = TB_LITERAL(tb_app_report) TB_ZERO;
    }
    if (app == NULL)
    {
        return EXIT_SUCCESS;
    }
    tb_app_ride_stop(app);
    tb_app_stop(app);
    status = app->status;
    if (report != NULL && app->failed)
    {
        *report = app->report;
    }
    tb_app_release(app);
    return status;
}

/* Whether the command line asks for the version and nothing else, of an
 * application that has one. */
static bool tb_app_asks_version(const tb_app_desc *desc)
{
    return desc->version != NULL && !desc->no_arguments && desc->argument_count == 2 &&
           desc->arguments != NULL && tb_str_equal(desc->arguments[1], "--version");
}

int tb_app_run(const tb_app_desc *desc, tb_app_report *report)
{
    tb_app *app = NULL;
    tb_app_report opened = TB_ZERO;

    TB_ASSERT(desc != NULL);
    if (tb_app_asks_version(desc))
    {
        (void)tb_fmt_print("%s %s\n", desc->name, desc->version);
        opened.status = tb_fmt_flush() ? EXIT_SUCCESS : EXIT_FAILURE;
        if (report != NULL)
        {
            *report = opened;
        }
        return opened.status;
    }
    if (tb_app_open(desc, &app, &opened) != TB_APP_OK)
    {
        if (report != NULL)
        {
            *report = opened;
        }
        return opened.status;
    }
    while (tb_app_step(app))
    {
    }
    return tb_app_close(app, report);
}

/* ---------------------------------------------------------------------------
 * What an application reads, and sets.
 * ------------------------------------------------------------------------- */

const tb_app_profile *tb_app_profile_of(const tb_app *app)
{
    TB_ASSERT(app != NULL);
    return &app->profile;
}

const char *tb_app_name(const tb_app *app)
{
    TB_ASSERT(app != NULL);
    return app->desc->name;
}

tb_window *tb_app_window(tb_app *app)
{
    TB_ASSERT(app != NULL);
    return app->window;
}

tb_window_system *tb_app_window_system(tb_app *app)
{
    TB_ASSERT(app != NULL);
    return app->system;
}

tb_renderer *tb_app_renderer(tb_app *app)
{
    TB_ASSERT(app != NULL);
    return app->renderer;
}

tb_gui *tb_app_gui(tb_app *app)
{
    TB_ASSERT(app != NULL);
    return app->gui;
}

tb_game_loop *tb_app_loop(tb_app *app)
{
    TB_ASSERT(app != NULL);
    return app->loop;
}

tb_input *tb_app_input(tb_app *app)
{
    TB_ASSERT(app != NULL);
    return app->input;
}

tb_gamepad_system *tb_app_gamepads(tb_app *app)
{
    TB_ASSERT(app != NULL);
    return app->gamepads;
}

tb_settings *tb_app_settings(tb_app *app)
{
    TB_ASSERT(app != NULL);
    return app->settings;
}

const tb_engine_settings *tb_app_engine_settings(const tb_app *app)
{
    TB_ASSERT(app != NULL);
    return app->engine;
}

tb_font_catalog *tb_app_fonts(tb_app *app)
{
    TB_ASSERT(app != NULL);
    return app->catalog;
}

tb_terminal *tb_app_terminal(tb_app *app)
{
    TB_ASSERT(app != NULL);
    return app->terminal;
}

tb_screen *tb_app_screen(tb_app *app)
{
    TB_ASSERT(app != NULL);
    return app->screen;
}

struct tb_vfs *tb_app_vfs(tb_app *app)
{
    TB_ASSERT(app != NULL);
    return app->vfs;
}

struct tb_audio *tb_app_audio(tb_app *app)
{
    TB_ASSERT(app != NULL);
    return app->audio;
}

struct tb_save_games *tb_app_saves(tb_app *app)
{
    TB_ASSERT(app != NULL);
    return app->saves;
}

const tb_allocator *tb_app_allocator(const tb_app *app)
{
    TB_ASSERT(app != NULL);
    return &app->allocator;
}

void tb_app_set_camera(tb_app *app, const tb_camera *camera)
{
    TB_ASSERT(app != NULL);
    TB_ASSERT(camera != NULL);
    app->camera = *camera;
}

void tb_app_set_clear(tb_app *app, tb_vec4 color)
{
    TB_ASSERT(app != NULL);
    app->clear = color;
    app->clear_chosen = true;
}

void tb_app_quit(tb_app *app, int status)
{
    TB_ASSERT(app != NULL);
    app->status = status;
    app->quitting = true;
    if (app->profile.driver->quit != NULL)
    {
        app->profile.driver->quit(app);
    }
}
