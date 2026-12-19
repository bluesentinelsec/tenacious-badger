/* The smallest meaningful service: a daemon in one description. It has no
 * window and no terminal; it does a piece of work at a period, says so on
 * standard output, and stops cleanly when the system asks it to: Ctrl+C, a
 * service manager's request to end, a console that is closed.
 *
 *     minimal_service                      a beat a second, until it is asked to stop
 *     minimal_service --period 0.01        a hundred beats a second
 *     minimal_service --beats 5            five beats, then it leaves
 *     minimal_service --ask-at 3           asks itself to stop in its third beat
 *
 * It runs on the application runner (badger/app.h) with the console
 * profile, and its static program holds no window, no renderer, no GUI, no
 * sound and no game loop: the profile names what runs its front, and the
 * program carries that and nothing else.
 *
 * What the runner does that is not written here: the wait between beats,
 * which a request to stop ends at once; hearing the request, in place of
 * the process being ended where it stands; and calling `stop` before the
 * program leaves.
 *
 * Exit status: 0 when it stopped, by its beats or by a request; 2 for a
 * wrong command line. */
#include "badger/app.h"
#include "badger/cli.h"
#include "badger/fmt.h"
#include "badger/shutdown.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>

/* What the command line asks for. */
typedef struct service
{
    double period;
    int64_t beats;
    int64_t ask_at;
} service;

static bool on_start(tb_app *app, void *user)
{
    const service *const asked = user;

    (void)app;
    (void)tb_fmt_print("minimal_service: started, a beat every %.3f seconds\n", asked->period);
    return tb_fmt_flush();
}

/* The service's work, once a period. */
static void on_tick(tb_app *app, const tb_game_time *time, void *user)
{
    const service *const asked = user;
    const uint64_t beat = time->tick + 1;

    (void)app;
    (void)tb_fmt_print("minimal_service: beat %llu\n", (unsigned long long)beat);
    (void)tb_fmt_flush();
    if (asked->ask_at > 0 && beat == (uint64_t)asked->ask_at)
    {
        /* As though the system had asked: the runner hears it either way. */
        tb_shutdown_request(TB_SHUTDOWN_TERMINATE);
    }
}

/* What a service puts away before it leaves, and why it leaves. */
static void on_stop(tb_app *app, void *user)
{
    const tb_shutdown_reason reason = tb_shutdown_requested();

    (void)app;
    (void)user;
    (void)tb_fmt_print("minimal_service: stopped: %s\n", reason == TB_SHUTDOWN_NONE
                                                             ? "its beats are done"
                                                             : tb_shutdown_reason_name(reason));
    (void)tb_fmt_flush();
}

int main(int count, char **values)
{
    service asked = {.period = 1.0};
    const tb_cli_option options[] = {
        {.long_name = "period",
         .name = "SECONDS",
         .number = &asked.period,
         .help = "Seconds from one beat to the next; 1 by default."},
        {.long_name = "beats",
         .name = "N",
         .integer = &asked.beats,
         .minimum = 0,
         .maximum = INT32_MAX,
         .help = "Leave after N beats; 0, the default, runs until asked to stop."},
        {.long_name = "ask-at",
         .name = "N",
         .integer = &asked.ask_at,
         .minimum = 0,
         .maximum = INT32_MAX,
         .help = "Ask itself to stop in its Nth beat, as the system would."},
    };
    const tb_cli_command command = {.name = "minimal_service",
                                    .summary = "A daemon in one description.",
                                    .options = options,
                                    .option_count = TB_CLI_COUNT_OF(options)};
    tb_cli_outcome outcome = TB_CLI_OUTCOME_INIT;

    if (tb_cli_parse(&command, (size_t)count, (const char *const *)values, &outcome) != TB_CLI_OK)
    {
        return tb_cli_finish(&outcome);
    }
    if (asked.period <= 0.0)
    {
        (void)tb_fmt_print_error("minimal_service: error: --period: more than 0 seconds\n");
        return TB_CLI_EXIT_USAGE;
    }
    return tb_app_run(
        &(tb_app_desc){
            .name = "minimal_service",
            .profile = tb_app_profile_console(),
            .callbacks = {.start = on_start, .tick = on_tick, .stop = on_stop, .user = &asked},
            .frames = (uint64_t)asked.beats,
            .tick_seconds = asked.period},
        NULL);
}
