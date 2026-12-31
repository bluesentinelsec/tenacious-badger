/* badger/script.h, the debugger: scripted sessions over a fixture project
 * (tests/data/script/debug). Each test attaches a debugger, runs the
 * project, and checks where execution stopped, in order, and what the
 * stops showed: frames, variables, expressions. Builds without the debugger
 * check only that it says so. */
#include "badger/test.h"

#include "script_fixture.h"

#include "badger/fmt.h"
#include "badger/memory.h"
#include "badger/script.h"
#include "badger/str.h"
#include "badger/vfs.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

static const char *const debug_roots[] = {"Game/scripts"};

typedef struct debug_session debug_session;

/* Looks at a stop, as a front end would, before the session goes on. */
typedef void debug_probe(debug_session *session, tb_script_debugger *debugger,
                         const tb_script_stop *stop);

/* A session: how to go on from each stop, in order, and a line for each
 * stop: "reason file:line method detail". */
struct debug_session
{
    const tb_script_resume *plan;
    size_t plan_count;
    size_t stops;
    debug_probe *probe;
    char *log;
};

typedef struct debug_fixture
{
    tb_vfs *vfs;
    tb_script *script;
    tb_script_debugger *debugger;
    debug_session session;
} debug_fixture;

static const char *debug_reason(tb_script_stop_reason reason)
{
    switch (reason)
    {
    case TB_SCRIPT_STOP_BREAKPOINT:
        return "break";
    case TB_SCRIPT_STOP_STEP:
        return "step";
    case TB_SCRIPT_STOP_WATCH:
        return "watch";
    case TB_SCRIPT_STOP_EXCEPTION:
        return "raise";
    }
    return "?";
}

static tb_script_resume debug_stopped(void *context, tb_script_debugger *debugger,
                                      const tb_script_stop *stop)
{
    debug_session *session = (debug_session *)context;
    const char *space = stop->detail[0] == '\0' ? "" : " ";
    char *longer =
        tb_fmt_string(NULL, "%s%s %s:%d %s%s%s\n", session->log, debug_reason(stop->reason),
                      stop->file, (int)stop->line, stop->method, space, stop->detail);
    tb_str_free(NULL, session->log);
    session->log = longer;
    if (session->probe != NULL)
    {
        session->probe(session, debugger, stop);
    }
    tb_script_resume resume = TB_SCRIPT_RESUME_CONTINUE;
    if (session->stops < session->plan_count)
    {
        resume = session->plan[session->stops];
    }
    session->stops += 1;
    return resume;
}

/* Makes a state of the fixture project, with a debugger attached. */
static void debug_start(debug_fixture *fixture, bool break_on_raise)
{
    fixture->vfs = tb_vfs_create(NULL);
    script_fixture_mount(fixture->vfs, "debug", "Game");
    tb_script_config config = TB_SCRIPT_CONFIG_INIT;
    config.vfs = fixture->vfs;
    config.roots = debug_roots;
    config.root_count = 1;
    TB_TEST_REQUIRE_UINT(tb_script_create(&config, &fixture->script), ==, TB_SCRIPT_OK);
    fixture->session.log = tb_str_dup(NULL, "");
    tb_script_debugger_config attach = TB_SCRIPT_DEBUGGER_CONFIG_INIT;
    attach.stopped = debug_stopped;
    attach.context = &fixture->session;
    attach.break_on_raise = break_on_raise;
    TB_TEST_REQUIRE_UINT(tb_script_debugger_attach(fixture->script, &attach, &fixture->debugger),
                         ==, TB_SCRIPT_OK);
}

static void debug_stop(debug_fixture *fixture)
{
    tb_script_destroy(fixture->script);
    tb_vfs_destroy(fixture->vfs);
    tb_str_free(NULL, fixture->session.log);
}

static void debug_run(debug_fixture *fixture, const char *name)
{
    tb_script_result result = tb_script_require(fixture->script, name);
    if (result != TB_SCRIPT_OK)
    {
        TB_TEST_CONTEXT("%s", tb_script_last_error(fixture->script)->message);
    }
    TB_TEST_EXPECT_UINT(result, ==, TB_SCRIPT_OK);
}

/* What a Ruby expression gives, at the top level, after a session. */
static void debug_expect(debug_fixture *fixture, const char *check)
{
    tb_script_result result =
        tb_script_eval(fixture->script, "(check)", check, tb_str_length(check));
    if (result != TB_SCRIPT_OK)
    {
        TB_TEST_CONTEXT("%s: %s", check, tb_script_last_error(fixture->script)->message);
    }
    TB_TEST_EXPECT_UINT(result, ==, TB_SCRIPT_OK);
}

#define DEBUG_REQUIRE_AVAILABLE()                                                                  \
    if (!tb_script_debugger_available())                                                           \
    {                                                                                              \
        TB_TEST_SKIP("this build carries no debugger");                                            \
        return;                                                                                    \
    }

/* ---------------------------------------------------------------------------
 * Tests.
 * ------------------------------------------------------------------------- */

TB_TEST(script_debug, a_build_says_whether_it_carries_the_debugger)
{
    /* A build without the hook refuses to attach, and says why; one with it
     * attaches once. */
    tb_vfs *vfs = tb_vfs_create(NULL);
    tb_script_config config = TB_SCRIPT_CONFIG_INIT;
    config.vfs = vfs;
    tb_script *script = NULL;
    TB_TEST_REQUIRE_UINT(tb_script_create(&config, &script), ==, TB_SCRIPT_OK);
    debug_session session = {0};
    tb_script_debugger_config attach = TB_SCRIPT_DEBUGGER_CONFIG_INIT;
    attach.stopped = debug_stopped;
    attach.context = &session;
    tb_script_debugger *debugger = NULL;
    tb_script_result result = tb_script_debugger_attach(script, &attach, &debugger);
    if (tb_script_debugger_available())
    {
        TB_TEST_EXPECT_UINT(result, ==, TB_SCRIPT_OK);
        tb_script_debugger *second = NULL;
        TB_TEST_EXPECT_UINT(tb_script_debugger_attach(script, &attach, &second), ==,
                            TB_SCRIPT_INVALID);
        TB_TEST_EXPECT_POINTER(second, ==, NULL);
        tb_script_debugger_detach(debugger);
        tb_script_debugger_config silent = TB_SCRIPT_DEBUGGER_CONFIG_INIT;
        TB_TEST_EXPECT_UINT(tb_script_debugger_attach(script, &silent, &second), ==,
                            TB_SCRIPT_INVALID);
    }
    else
    {
        TB_TEST_EXPECT_UINT(result, ==, TB_SCRIPT_UNAVAILABLE);
        TB_TEST_EXPECT_POINTER(debugger, ==, NULL);
        TB_TEST_EXPECT_STRING(tb_script_result_name(result), ==, "unavailable");
    }
    tb_script_destroy(script);
    tb_vfs_destroy(vfs);
}

/* At the first stop in Ship#fire: the frames, both frames' variables, and
 * expressions evaluated in each. */
static void debug_probe_fire(debug_session *session, tb_script_debugger *debugger,
                             const tb_script_stop *stop)
{
    (void)stop;
    if (session->stops != 0)
    {
        return;
    }
    TB_TEST_REQUIRE_UINT(tb_script_debugger_frame_count(debugger), >=, 2);
    tb_script_frame frame = {0};
    tb_script_debugger_frame(debugger, 0, &frame);
    TB_TEST_EXPECT_STRING(frame.file, ==, "Game/scripts/ship.rb");
    TB_TEST_EXPECT_INT(frame.line, ==, 9);
    TB_TEST_EXPECT_STRING(frame.method, ==, "Ship#fire");
    tb_script_debugger_frame(debugger, 1, &frame);
    TB_TEST_EXPECT_STRING(frame.file, ==, "Game/scripts/main.rb");
    TB_TEST_EXPECT_INT(frame.line, ==, 6);
    TB_TEST_EXPECT_STRING(frame.method, ==, "");

    const char *name = NULL;
    const char *value = NULL;
    TB_TEST_REQUIRE_UINT(tb_script_debugger_variable_count(debugger, TB_SCRIPT_LOCALS), ==, 2);
    tb_script_debugger_variable(debugger, TB_SCRIPT_LOCALS, 0, &name, &value);
    TB_TEST_EXPECT_STRING(name, ==, "power");
    TB_TEST_EXPECT_STRING(value, ==, "3");
    tb_script_debugger_variable(debugger, TB_SCRIPT_LOCALS, 1, &name, &value);
    TB_TEST_EXPECT_STRING(name, ==, "boost");
    TB_TEST_EXPECT_STRING(value, ==, "nil");
    TB_TEST_REQUIRE_UINT(tb_script_debugger_variable_count(debugger, TB_SCRIPT_INSTANCE_VARIABLES),
                         ==, 2);
    tb_script_debugger_variable(debugger, TB_SCRIPT_INSTANCE_VARIABLES, 0, &name, &value);
    TB_TEST_EXPECT_STRING(name, ==, "@name");
    TB_TEST_EXPECT_STRING(value, ==, "\"wren\"");

    TB_TEST_EXPECT_UINT(tb_script_debugger_evaluate(debugger, "power + @shots", &value), ==,
                        TB_SCRIPT_OK);
    TB_TEST_EXPECT_STRING(value, ==, "3");
    TB_TEST_EXPECT_UINT(tb_script_debugger_evaluate(debugger, "power +", &value), ==,
                        TB_SCRIPT_SYNTAX_ERROR);
    TB_TEST_EXPECT(tb_str_starts_with(value, "SyntaxError: "));
    TB_TEST_EXPECT_UINT(tb_script_debugger_evaluate(debugger, "raise(\"jammed\")", &value), ==,
                        TB_SCRIPT_RAISED);
    TB_TEST_EXPECT_STRING(value, ==, "RuntimeError: jammed");

    /* The caller's frame: the top of main.rb, its locals not yet all set. */
    TB_TEST_EXPECT(tb_script_debugger_select(debugger, 1));
    TB_TEST_EXPECT(!tb_script_debugger_select(debugger, tb_script_debugger_frame_count(debugger)));
    TB_TEST_REQUIRE_UINT(tb_script_debugger_variable_count(debugger, TB_SCRIPT_LOCALS), ==, 3);
    tb_script_debugger_variable(debugger, TB_SCRIPT_LOCALS, 0, &name, &value);
    TB_TEST_EXPECT_STRING(name, ==, "ship");
    tb_script_debugger_variable(debugger, TB_SCRIPT_LOCALS, 1, &name, &value);
    TB_TEST_EXPECT_STRING(name, ==, "first");
    TB_TEST_EXPECT_STRING(value, ==, "nil");
    TB_TEST_EXPECT_UINT(tb_script_debugger_evaluate(debugger, "ship.class", &value), ==,
                        TB_SCRIPT_OK);
    TB_TEST_EXPECT_STRING(value, ==, "Ship");
}

TB_TEST(script_debug, a_line_breakpoint_stops_and_shows_the_frames)
{
    DEBUG_REQUIRE_AVAILABLE();
    debug_fixture fixture = {0};
    debug_start(&fixture, false);
    int id = 0;
    TB_TEST_REQUIRE_UINT(tb_script_debugger_break_line(fixture.debugger, "ship.rb", 9, NULL, &id),
                         ==, TB_SCRIPT_OK);
    TB_TEST_EXPECT_INT(id, ==, 1);
    fixture.session.probe = debug_probe_fire;
    debug_run(&fixture, "main");
    TB_TEST_EXPECT_STRING(fixture.session.log, ==,
                          "break Game/scripts/ship.rb:9 Ship#fire\n"
                          "break Game/scripts/ship.rb:9 Ship#fire\n");
    /* Looking changed nothing: the project ran on to its end. */
    debug_expect(&fixture, "raise('score') unless $score == 10");
    debug_stop(&fixture);
}

TB_TEST(script_debug, a_condition_chooses_the_stops)
{
    DEBUG_REQUIRE_AVAILABLE();
    debug_fixture fixture = {0};
    debug_start(&fixture, false);
    int id = 0;
    TB_TEST_REQUIRE_UINT(tb_script_debugger_break_line(fixture.debugger, "Game/scripts/ship.rb", 10,
                                                       "power == 4", &id),
                         ==, TB_SCRIPT_OK);
    debug_run(&fixture, "main");
    TB_TEST_EXPECT_STRING(fixture.session.log, ==, "break Game/scripts/ship.rb:10 Ship#fire\n");
    debug_stop(&fixture);
}

TB_TEST(script_debug, a_method_breakpoint_stops_as_it_is_entered)
{
    DEBUG_REQUIRE_AVAILABLE();
    debug_fixture fixture = {0};
    debug_start(&fixture, false);
    int made = 0;
    int fired = 0;
    TB_TEST_REQUIRE_UINT(
        tb_script_debugger_break_method(fixture.debugger, "Ship.make", NULL, &made), ==,
        TB_SCRIPT_OK);
    TB_TEST_REQUIRE_UINT(tb_script_debugger_break_method(fixture.debugger, "fire", NULL, &fired),
                         ==, TB_SCRIPT_OK);
    /* A class's own method is not its instances'. */
    int instance = 0;
    TB_TEST_REQUIRE_UINT(
        tb_script_debugger_break_method(fixture.debugger, "Ship#make", NULL, &instance), ==,
        TB_SCRIPT_OK);
    debug_run(&fixture, "main");
    TB_TEST_EXPECT_STRING(fixture.session.log, ==,
                          "break Game/scripts/ship.rb:14 Ship.make\n"
                          "break Game/scripts/ship.rb:8 Ship#fire\n"
                          "break Game/scripts/ship.rb:8 Ship#fire\n");
    debug_stop(&fixture);
}

TB_TEST(script_debug, steps_go_into_over_and_out_of_calls)
{
    DEBUG_REQUIRE_AVAILABLE();
    debug_fixture fixture = {0};
    debug_start(&fixture, false);
    static const tb_script_resume plan[] = {
        TB_SCRIPT_RESUME_STEP,   /* from main.rb:6, into Ship#fire */
        TB_SCRIPT_RESUME_NEXT,   /* past its entry, to its first line */
        TB_SCRIPT_RESUME_FINISH, /* out, to the line of its call */
        TB_SCRIPT_RESUME_NEXT,   /* to main.rb:7 */
        TB_SCRIPT_RESUME_NEXT,   /* to main.rb:8 */
        TB_SCRIPT_RESUME_NEXT,   /* over its call to Ship#fire, to main.rb:9 */
        TB_SCRIPT_RESUME_CONTINUE,
    };
    fixture.session.plan = plan;
    fixture.session.plan_count = TB_TEST_COUNT_OF(plan);
    int id = 0;
    TB_TEST_REQUIRE_UINT(tb_script_debugger_break_line(fixture.debugger, "main.rb", 6, NULL, &id),
                         ==, TB_SCRIPT_OK);
    debug_run(&fixture, "main");
    TB_TEST_EXPECT_STRING(fixture.session.log, ==,
                          "break Game/scripts/main.rb:6 \n"
                          "step Game/scripts/ship.rb:8 Ship#fire\n"
                          "step Game/scripts/ship.rb:9 Ship#fire\n"
                          "step Game/scripts/main.rb:6 \n"
                          "step Game/scripts/main.rb:7 \n"
                          "step Game/scripts/main.rb:8 \n"
                          "step Game/scripts/main.rb:9 \n");
    debug_stop(&fixture);
}

TB_TEST(script_debug, a_watch_stops_when_its_value_changes)
{
    DEBUG_REQUIRE_AVAILABLE();
    debug_fixture fixture = {0};
    debug_start(&fixture, false);
    int id = 0;
    TB_TEST_REQUIRE_UINT(tb_script_debugger_watch(fixture.debugger, "$score", &id), ==,
                         TB_SCRIPT_OK);
    debug_run(&fixture, "main");
    TB_TEST_EXPECT_STRING(fixture.session.log, ==,
                          "watch Game/scripts/main.rb:5  nil -> 0\n"
                          "watch Game/scripts/main.rb:8  0 -> 7\n");
    debug_stop(&fixture);
}

/* At the raise: the frame that raised, and the exception's text. */
static void debug_probe_raise(debug_session *session, tb_script_debugger *debugger,
                              const tb_script_stop *stop)
{
    (void)session;
    (void)stop;
    const char *value = NULL;
    TB_TEST_EXPECT_UINT(tb_script_debugger_evaluate(debugger, "ship", &value), ==, TB_SCRIPT_OK);
    TB_TEST_EXPECT_STRING(value, ==, "1");
}

TB_TEST(script_debug, an_exception_stops_where_it_is_raised_once)
{
    DEBUG_REQUIRE_AVAILABLE();
    debug_fixture fixture = {0};
    debug_start(&fixture, true);
    fixture.session.probe = debug_probe_raise;
    debug_run(&fixture, "raising");
    TB_TEST_EXPECT_STRING(fixture.session.log, ==,
                          "raise Game/scripts/raising.rb:3 Object#jam ArgumentError: jammed\n");
    /* The script rescued it, as it would without a debugger. */
    debug_expect(&fixture, "raise('caught') unless $caught == 'jammed'");
    debug_stop(&fixture);
}

TB_TEST(script_debug, breakpoints_are_deleted_and_refused)
{
    DEBUG_REQUIRE_AVAILABLE();
    debug_fixture fixture = {0};
    debug_start(&fixture, false);
    int id = 0;
    TB_TEST_EXPECT_UINT(tb_script_debugger_break_line(fixture.debugger, "ship.rb", 0, NULL, &id),
                        ==, TB_SCRIPT_INVALID);
    TB_TEST_EXPECT_UINT(tb_script_debugger_break_line(fixture.debugger, "", 3, NULL, &id), ==,
                        TB_SCRIPT_INVALID);
    TB_TEST_EXPECT_UINT(
        tb_script_debugger_break_line(fixture.debugger, "ship.rb", 9, "power ==", &id), ==,
        TB_SCRIPT_SYNTAX_ERROR);
    TB_TEST_EXPECT_STRING(tb_script_last_error(fixture.script)->file, ==, "(debugger)");
    TB_TEST_EXPECT_UINT(tb_script_debugger_break_method(fixture.debugger, "Ship#", NULL, &id), ==,
                        TB_SCRIPT_INVALID);
    TB_TEST_EXPECT_UINT(tb_script_debugger_watch(fixture.debugger, "$score +", &id), ==,
                        TB_SCRIPT_SYNTAX_ERROR);
    TB_TEST_REQUIRE_UINT(tb_script_debugger_break_line(fixture.debugger, "ship.rb", 9, NULL, &id),
                         ==, TB_SCRIPT_OK);
    int watch = 0;
    TB_TEST_REQUIRE_UINT(tb_script_debugger_watch(fixture.debugger, "$score", &watch), ==,
                         TB_SCRIPT_OK);
    TB_TEST_EXPECT(tb_script_debugger_delete(fixture.debugger, id));
    TB_TEST_EXPECT(!tb_script_debugger_delete(fixture.debugger, id));
    TB_TEST_EXPECT(tb_script_debugger_delete(fixture.debugger, watch));
    debug_run(&fixture, "main");
    TB_TEST_EXPECT_STRING(fixture.session.log, ==, "");
    debug_stop(&fixture);
}

TB_TEST(script_debug, a_state_destroyed_releases_its_debugger)
{
    /* With breakpoints and a watch whose Proc the collector keeps: the
     * sanitizers see that nothing is left. */
    DEBUG_REQUIRE_AVAILABLE();
    debug_fixture fixture = {0};
    debug_start(&fixture, true);
    int id = 0;
    TB_TEST_REQUIRE_UINT(
        tb_script_debugger_break_line(fixture.debugger, "ship.rb", 9, "power > 100", &id), ==,
        TB_SCRIPT_OK);
    TB_TEST_REQUIRE_UINT(tb_script_debugger_break_method(fixture.debugger, "jam", NULL, &id), ==,
                         TB_SCRIPT_OK);
    TB_TEST_REQUIRE_UINT(tb_script_debugger_watch(fixture.debugger, "$caught", &id), ==,
                         TB_SCRIPT_OK);
    debug_run(&fixture, "main");
    TB_TEST_EXPECT_STRING(fixture.session.log, ==, "");
    debug_stop(&fixture);
}
