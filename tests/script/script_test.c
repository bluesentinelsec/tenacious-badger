/* badger/script.h: script states that read Ruby through a VFS, require one
 * another once, report errors with the VFS name and line of their cause,
 * log through the engine, and reach nothing outside it. */
#include "badger/test.h"

#include "script_fixture.h"

#include "badger/allocator.h"
#include "badger/log.h"
#include "badger/memory.h"
#include "badger/platform.h"
#include "badger/script.h"
#include "badger/str.h"
#include "badger/stream.h"
#include "badger/thread.h"
#include "badger/vfs.h"
#include "engine_test.h"

#include <stdbool.h>
#include <stddef.h>
#include <string.h>

/* A VFS of tests/data/script/game under Game/scripts, and a state over it,
 * with the tests' checks (support/check.rb) defined. */
typedef struct script_fixture
{
    tb_vfs *vfs;
    tb_script *script;
} script_fixture;

/* The game's one script root. */
static const char *const script_roots[] = {"Game/scripts"};

static script_fixture script_start(struct tb_log *log, const tb_allocator *allocator)
{
    script_fixture fixture = {tb_vfs_create(NULL), NULL};
    script_fixture_mount(fixture.vfs, "game", "Game/scripts");
    tb_script_config config = TB_SCRIPT_CONFIG_INIT;
    config.vfs = fixture.vfs;
    config.roots = script_roots;
    config.root_count = 1;
    config.log = log;
    config.allocator = allocator;
    TB_TEST_REQUIRE_UINT(tb_script_create(&config, &fixture.script), ==, TB_SCRIPT_OK);
    size_t length = 0;
    const char *check = script_fixture_text("support/check.rb", &length);
    TB_TEST_REQUIRE(check != NULL);
    TB_TEST_REQUIRE_UINT(tb_script_eval(fixture.script, "check.rb", check, length), ==,
                         TB_SCRIPT_OK);
    return fixture;
}

static void script_stop(script_fixture *fixture)
{
    tb_script_destroy(fixture->script);
    tb_vfs_destroy(fixture->vfs);
}

/* Runs Ruby that raises when what it checks is false: a Check.that(...). */
static void script_expect(tb_script *script, const char *check)
{
    tb_script_result result = tb_script_eval(script, "(check)", check, tb_str_length(check));
    if (result != TB_SCRIPT_OK)
    {
        TB_TEST_CONTEXT("%s: %s", check, tb_script_last_error(script)->message);
    }
    TB_TEST_EXPECT_UINT(result, ==, TB_SCRIPT_OK);
}

/* ---------------------------------------------------------------------------
 * Cases.
 * ------------------------------------------------------------------------- */

/* A state needs a VFS to read scripts from. */
TB_TEST(script, a_state_needs_a_vfs)
{
    tb_script_config config = TB_SCRIPT_CONFIG_INIT;
    tb_script *script = (tb_script *)&config;
    TB_TEST_EXPECT_UINT(tb_script_create(&config, &script), ==, TB_SCRIPT_INVALID);
    TB_TEST_EXPECT(script == NULL);
    tb_script_destroy(NULL);
}

/* Scripts require one another by the root, and beside themselves, each file
 * once, in the order Ruby runs them. */
TB_TEST(script, scripts_require_one_another_once)
{
    script_fixture fixture = script_start(NULL, NULL);
    script_expect(fixture.script, "$order = []");
    TB_TEST_EXPECT_UINT(tb_script_require(fixture.script, "main"), ==, TB_SCRIPT_OK);
    script_expect(fixture.script,
                  "Check.that($order == [:engine, :ship, :helper, :main], \"order\")");
    script_expect(fixture.script, "Check.that($required_again == false, \"once\")");
    script_expect(fixture.script, "Check.that(Ship.new.speed == 5, \"speed\")");
    /* ".rb" may be named, and a file is not run again from C either. */
    TB_TEST_EXPECT_UINT(tb_script_require(fixture.script, "count.rb"), ==, TB_SCRIPT_OK);
    TB_TEST_EXPECT_UINT(tb_script_require(fixture.script, "count"), ==, TB_SCRIPT_OK);
    script_expect(fixture.script, "Check.that($count == 1, \"count\")");
    script_expect(fixture.script, "Check.that(require(\"count\") == false, \"again\")");
    script_stop(&fixture);
}

/* A cycle of requires is a LoadError that names every file of it. */
TB_TEST(script, a_require_cycle_is_reported)
{
    script_fixture fixture = script_start(NULL, NULL);
    TB_TEST_EXPECT_UINT(tb_script_require(fixture.script, "a"), ==, TB_SCRIPT_RAISED);
    const tb_script_error *error = tb_script_last_error(fixture.script);
    TB_TEST_EXPECT_STRING(error->class_name, ==, "LoadError");
    TB_TEST_EXPECT_STRING(error->message, ==,
                          "require cycle: Game/scripts/a.rb -> Game/scripts/b.rb -> "
                          "Game/scripts/a.rb");
    /* Neither file counts as required: the cycle is reported again. */
    TB_TEST_EXPECT_UINT(tb_script_require(fixture.script, "b"), ==, TB_SCRIPT_RAISED);
    script_stop(&fixture);
}

/* A source that does not compile says where, by its VFS name and line. */
TB_TEST(script, a_syntax_error_names_its_file_and_line)
{
    script_fixture fixture = script_start(NULL, NULL);
    TB_TEST_EXPECT_UINT(tb_script_require(fixture.script, "broken"), ==, TB_SCRIPT_SYNTAX_ERROR);
    const tb_script_error *error = tb_script_last_error(fixture.script);
    TB_TEST_EXPECT_STRING(error->class_name, ==, "SyntaxError");
    TB_TEST_EXPECT_STRING(error->file, ==, "Game/scripts/broken.rb");
    TB_TEST_EXPECT_INT(error->line, >=, 2);
    TB_TEST_EXPECT(error->message[0] != '\0');
    /* Required by a script, it raises SyntaxError there, with the place. */
    TB_TEST_EXPECT_UINT(tb_script_require(fixture.script, "requires_broken"), ==, TB_SCRIPT_RAISED);
    TB_TEST_EXPECT_STRING(tb_script_last_error(fixture.script)->class_name, ==, "SyntaxError");
    TB_TEST_EXPECT(tb_str_starts_with(tb_script_last_error(fixture.script)->message,
                                      "Game/scripts/broken.rb:"));
    script_stop(&fixture);
}

/* What a script raises and does not rescue comes back with its class, its
 * message, and a backtrace whose frames name the VFS file and line. */
TB_TEST(script, an_uncaught_exception_has_a_backtrace_of_vfs_names)
{
    script_fixture fixture = script_start(NULL, NULL);
    TB_TEST_EXPECT_UINT(tb_script_require(fixture.script, "raises"), ==, TB_SCRIPT_RAISED);
    const tb_script_error *error = tb_script_last_error(fixture.script);
    TB_TEST_EXPECT_STRING(error->class_name, ==, "NoMethodError");
    TB_TEST_EXPECT(tb_str_find(error->message, 0, TB_STR_END, "missing_method_of_the_turret") !=
                   TB_STR_NOT_FOUND);
    TB_TEST_EXPECT_STRING(error->file, ==, "Game/scripts/turret.rb");
    TB_TEST_EXPECT_INT(error->line, ==, 3);
    TB_TEST_EXPECT(tb_str_starts_with(error->backtrace, "Game/scripts/turret.rb:3"));
    TB_TEST_EXPECT(tb_str_find(error->backtrace, 0, TB_STR_END, "Game/scripts/raises.rb:3") !=
                   TB_STR_NOT_FOUND);
    /* The state goes on after an error, and the error clears. */
    script_expect(fixture.script, "1 + 1");
    TB_TEST_EXPECT_UINT(tb_script_last_error(fixture.script)->result, ==, TB_SCRIPT_OK);
    TB_TEST_EXPECT_STRING(tb_script_last_error(fixture.script)->message, ==, "");
    script_stop(&fixture);
}

/* A script that is not there is NOT_FOUND from C and a LoadError in Ruby; a
 * name that climbs out of the VFS is refused. */
TB_TEST(script, a_missing_or_invalid_script_is_refused)
{
    script_fixture fixture = script_start(NULL, NULL);
    TB_TEST_EXPECT_UINT(tb_script_require(fixture.script, "nowhere"), ==, TB_SCRIPT_NOT_FOUND);
    TB_TEST_EXPECT_STRING(tb_script_last_error(fixture.script)->class_name, ==, "LoadError");
    TB_TEST_EXPECT_STRING(tb_script_last_error(fixture.script)->file, ==,
                          "Game/scripts/nowhere.rb");
    TB_TEST_EXPECT_UINT(tb_script_require(fixture.script, "requires_missing"), ==, TB_SCRIPT_OK);
    script_expect(fixture.script,
                  "Check.that($load_error.include?(\"Game/scripts/nowhere.rb\"), \"name\")");
    TB_TEST_EXPECT_UINT(tb_script_require(fixture.script, "../../../outside"), ==,
                        TB_SCRIPT_INVALID);
    TB_TEST_EXPECT_UINT(tb_script_require(fixture.script, "climbs_out"), ==, TB_SCRIPT_OK);
    script_stop(&fixture);
}

/* A method the scripts define at the top level is found; Ruby's own methods,
 * which every object answers, are not the scripts' (#722). */
TB_TEST(script, only_the_scripts_own_top_level_methods_are_defined)
{
    script_fixture fixture = script_start(NULL, NULL);
    static const char source[] = "def main(args)\n  return 0\nend\n";
    TB_TEST_EXPECT(!tb_script_defines(fixture.script, "main"));
    TB_TEST_REQUIRE_UINT(tb_script_eval(fixture.script, "(main)", source, sizeof(source) - 1), ==,
                         TB_SCRIPT_OK);
    TB_TEST_EXPECT(tb_script_defines(fixture.script, "main"));
    TB_TEST_EXPECT(!tb_script_defines(fixture.script, "puts"));
    TB_TEST_EXPECT(!tb_script_defines(fixture.script, "inspect"));
    TB_TEST_EXPECT(!tb_script_defines(fixture.script, "nobody_has_this"));
    script_stop(&fixture);
}

/* Source that is not a file runs under the name it is given. */
TB_TEST(script, evaluated_source_is_named_in_its_errors)
{
    script_fixture fixture = script_start(NULL, NULL);
    static const char source[] = "\n\nraise(ArgumentError, \"from the console\")";
    TB_TEST_EXPECT_UINT(tb_script_eval(fixture.script, "(console)", source, sizeof(source) - 1), ==,
                        TB_SCRIPT_RAISED);
    const tb_script_error *error = tb_script_last_error(fixture.script);
    TB_TEST_EXPECT_STRING(error->class_name, ==, "ArgumentError");
    TB_TEST_EXPECT_STRING(error->message, ==, "from the console");
    TB_TEST_EXPECT_STRING(error->file, ==, "(console)");
    TB_TEST_EXPECT_INT(error->line, ==, 3);
    TB_TEST_EXPECT_UINT(tb_script_eval(fixture.script, "(empty)", NULL, 0), ==, TB_SCRIPT_OK);
    script_stop(&fixture);
}

/* A script reaches no file, stream, process or eval: the runtime carries
 * none of the gems that would let it. */
TB_TEST(script, scripts_reach_nothing_outside_the_engine)
{
    script_fixture fixture = script_start(NULL, NULL);
    TB_TEST_EXPECT_UINT(tb_script_require(fixture.script, "sandbox"), ==, TB_SCRIPT_OK);
    /* No String is compiled as code: these are what the style rules out in
     * a script, so they are asked here, of the runtime. */
    static const char *const evaluated[] = {
        "Object.instance_eval(\"1\")", "Object.class_eval(\"1\")", "Object.module_eval(\"1\")"};
    for (size_t index = 0; index < sizeof(evaluated) / sizeof(evaluated[0]); index++)
    {
        TB_TEST_EXPECT_UINT(tb_script_eval(fixture.script, "(evaluated)", evaluated[index],
                                           tb_str_length(evaluated[index])),
                            ==, TB_SCRIPT_RAISED);
        TB_TEST_EXPECT_STRING(tb_script_last_error(fixture.script)->class_name, ==,
                              "NotImplementedError");
    }
    script_stop(&fixture);
}

/* What scripts log arrives in the engine's log, under "script". */
typedef struct script_log_capture
{
    char text[1024];
    size_t length;
    size_t records;
    size_t warnings;
    size_t errors;
    bool wrong_category;
} script_log_capture;

static bool script_capture_write(void *context, const tb_log_record *record, const char *text,
                                 size_t text_length)
{
    (void)text;
    (void)text_length;
    script_log_capture *capture = (script_log_capture *)context;
    if (!tb_str_equal(record->name, "test.script"))
    {
        capture->wrong_category = true;
    }
    capture->records += 1;
    capture->warnings += record->level == TB_LOG_WARNING ? 1 : 0;
    capture->errors += record->level == TB_LOG_ERROR ? 1 : 0;
    if (record->length + 1 < sizeof(capture->text) - capture->length)
    {
        memcpy(capture->text + capture->length, record->message, record->length);
        capture->length += record->length;
        capture->text[capture->length++] = '|';
        capture->text[capture->length] = '\0';
    }
    return true;
}

TB_TEST(script, scripts_log_through_the_engine)
{
    script_log_capture capture = TB_ZERO;
    tb_log *log = tb_engine_test_log("test.script", script_capture_write, &capture);
    script_fixture fixture = script_start(log, NULL);
    TB_TEST_EXPECT_UINT(tb_script_require(fixture.script, "logs"), ==, TB_SCRIPT_OK);
    TB_TEST_EXPECT_STRING(capture.text, ==, "hello 1|careful|broken|ab|one\ntwo|:x|");
    TB_TEST_EXPECT_UINT(capture.records, ==, 6);
    TB_TEST_EXPECT_UINT(capture.warnings, ==, 1);
    TB_TEST_EXPECT_UINT(capture.errors, ==, 1);
    TB_TEST_EXPECT(!capture.wrong_category);
    script_expect(fixture.script, "Check.that($p_result == :x, \"p of one\")");
    script_expect(fixture.script, "Check.that(p(1, 2) == [1, 2], \"p of two\")");
    script_expect(fixture.script, "Check.that(p == nil, \"p of none\")");
    script_stop(&fixture);
    (void)tb_log_shutdown();

    /* With no log, what scripts print goes nowhere; Badger::Log's loggers
     * are the engine's still, here with the root's handler taken away. */
    TB_TEST_REQUIRE_UINT(tb_log_clear_handlers(tb_log_get("")), ==, TB_LOG_OK);
    script_fixture quiet = script_start(NULL, NULL);
    TB_TEST_EXPECT_UINT(tb_script_require(quiet.script, "logs"), ==, TB_SCRIPT_OK);
    script_stop(&quiet);
    (void)tb_log_shutdown();
}

/* An allocator that counts what the state takes and can refuse. */
typedef struct script_counting
{
    size_t live;
    size_t calls;
    size_t refuse_after;
} script_counting;

static void *script_counting_function(void *context, void *memory, size_t old_size, size_t new_size,
                                      size_t alignment)
{
    script_counting *counting = (script_counting *)context;
    tb_allocator heap = tb_allocator_heap();
    if (new_size == 0)
    {
        counting->live -= 1;
        return heap.function(heap.context, memory, old_size, 0, alignment);
    }
    counting->calls += 1;
    if (counting->refuse_after != 0 && counting->calls > counting->refuse_after)
    {
        return NULL;
    }
    void *block = heap.function(heap.context, memory, old_size, new_size, alignment);
    if (block != NULL && memory == NULL)
    {
        counting->live += 1;
    }
    return block;
}

/* A state takes all its memory from its allocator, and gives it all back. */
TB_TEST(script, a_state_uses_its_allocator)
{
    script_counting counting = {0};
    tb_allocator allocator = {script_counting_function, &counting};
    script_fixture fixture = script_start(NULL, &allocator);
    TB_TEST_EXPECT_UINT(counting.live, >, 100);
    script_expect(fixture.script, "$order = []");
    TB_TEST_EXPECT_UINT(tb_script_require(fixture.script, "main"), ==, TB_SCRIPT_OK);
    script_stop(&fixture);
    TB_TEST_EXPECT_UINT(counting.live, ==, 0);
}

/* A state that cannot get the memory to start reports it, and leaks nothing;
 * a script that runs out of memory raises NoMemoryError and the state goes on. */
TB_TEST(script, running_out_of_memory_is_reported)
{
    tb_vfs *vfs = tb_vfs_create(NULL);
    tb_script_config config = TB_SCRIPT_CONFIG_INIT;
    config.vfs = vfs;
    for (size_t limit = 1; limit < 4000; limit += 97)
    {
        script_counting counting = {.refuse_after = limit};
        tb_allocator allocator = {script_counting_function, &counting};
        config.allocator = &allocator;
        tb_script *script = NULL;
        tb_script_result result = tb_script_create(&config, &script);
        TB_TEST_CONTEXT("refused after %zu", limit);
        if (result == TB_SCRIPT_OK)
        {
            tb_script_destroy(script);
        }
        else
        {
            TB_TEST_EXPECT_UINT(result, ==, TB_SCRIPT_NO_MEMORY);
            TB_TEST_EXPECT(script == NULL);
        }
        TB_TEST_EXPECT_UINT(counting.live, ==, 0);
    }
    script_counting counting = {0};
    tb_allocator allocator = {script_counting_function, &counting};
    config.allocator = &allocator;
    tb_script *script = NULL;
    TB_TEST_REQUIRE_UINT(tb_script_create(&config, &script), ==, TB_SCRIPT_OK);
    counting.refuse_after = counting.calls + 50;
    static const char greedy[] = "texts = []\n"
                                 "while true\n"
                                 "  texts.push(\"x\" * 1000)\n"
                                 "end\n";
    TB_TEST_EXPECT_UINT(tb_script_eval(script, "(greedy)", greedy, sizeof(greedy) - 1), ==,
                        TB_SCRIPT_NO_MEMORY);
    TB_TEST_EXPECT_STRING(tb_script_last_error(script)->class_name, ==, "NoMemoryError");
    counting.refuse_after = 0;
    static const char after[] = "1 + 1";
    TB_TEST_EXPECT_UINT(tb_script_eval(script, "(after)", after, sizeof(after) - 1), ==,
                        TB_SCRIPT_OK);
    tb_script_destroy(script);
    TB_TEST_EXPECT_UINT(counting.live, ==, 0);
    tb_vfs_destroy(vfs);
}

TB_TEST(script, results_have_names)
{
    TB_TEST_EXPECT_STRING(tb_script_result_name(TB_SCRIPT_OK), ==, "ok");
    TB_TEST_EXPECT_STRING(tb_script_result_name(TB_SCRIPT_INVALID), ==, "invalid");
    TB_TEST_EXPECT_STRING(tb_script_result_name(TB_SCRIPT_NOT_FOUND), ==, "not found");
    TB_TEST_EXPECT_STRING(tb_script_result_name(TB_SCRIPT_INPUT_FAILED), ==, "input failed");
    TB_TEST_EXPECT_STRING(tb_script_result_name(TB_SCRIPT_SYNTAX_ERROR), ==, "syntax error");
    TB_TEST_EXPECT_STRING(tb_script_result_name(TB_SCRIPT_RAISED), ==, "raised");
    TB_TEST_EXPECT_STRING(tb_script_result_name(TB_SCRIPT_NO_MEMORY), ==, "no memory");
    TB_TEST_EXPECT_STRING(tb_script_result_name((tb_script_result)99), ==, "unknown result");
}

/* Runs Ruby and says what it came to, with the class of what it raised. */
static tb_script_result script_run(tb_script *script, const char *source)
{
    return tb_script_eval(script, "(interrupt)", source, tb_str_length(source));
}

/* tb_script_interrupt() is how a REPL's Ctrl+C and a window's Stop stop
 * Ruby that would never return: it raises Interrupt in the running code at
 * its next backward branch, and at the next block or method it enters, so
 * that loops and recursion both hear it. A request made before the code
 * runs is heard by it. */
TB_TEST(script, an_interrupt_stops_loops_and_recursion)
{
    script_fixture fixture = script_start(NULL, NULL);
    tb_script_interrupt(fixture.script);
    TB_TEST_EXPECT_UINT(script_run(fixture.script, "$count = 0\nwhile true\n  $count += 1\nend"),
                        ==, TB_SCRIPT_RAISED);
    const tb_script_error *error = tb_script_last_error(fixture.script);
    TB_TEST_EXPECT_STRING(error->class_name, ==, "Interrupt");
    TB_TEST_EXPECT_STRING(error->message, ==, "interrupted");
    TB_TEST_EXPECT_STRING(error->file, ==, "(interrupt)");
    /* At the loop's branch back, which mruby places after its body. */
    TB_TEST_EXPECT_INT(error->line, ==, 3);
    /* It is heard once: the state goes on, and the loop's work stays. */
    script_expect(fixture.script, "Check.that($count == 1, \"one pass\")");

    tb_script_interrupt(fixture.script);
    TB_TEST_EXPECT_UINT(script_run(fixture.script, "def spin(n)\n  spin(n + 1)\nend\nspin(0)"), ==,
                        TB_SCRIPT_RAISED);
    TB_TEST_EXPECT_STRING(tb_script_last_error(fixture.script)->class_name, ==, "Interrupt");

    /* A block entered by a method of C, as `times` enters its block. */
    tb_script_interrupt(fixture.script);
    TB_TEST_EXPECT_UINT(script_run(fixture.script, "1000000000.times do |index|\nend"), ==,
                        TB_SCRIPT_RAISED);
    TB_TEST_EXPECT_STRING(tb_script_last_error(fixture.script)->class_name, ==, "Interrupt");
    script_stop(&fixture);
}

/* Interrupt is an Exception and no StandardError, as CRuby's: `rescue =>
 * error` lets it through, so that code that rescues its own errors is
 * still stopped, an `ensure` runs, and only `rescue Interrupt` takes it. */
TB_TEST(script, an_interrupt_passes_rescue_of_errors_and_runs_ensure)
{
    script_fixture fixture = script_start(NULL, NULL);
    tb_script_interrupt(fixture.script);
    TB_TEST_EXPECT_UINT(script_run(fixture.script, "$rescued = false\n$ensured = false\n"
                                                   "begin\n  while true\n  end\n"
                                                   "rescue => error\n  $rescued = true\n"
                                                   "ensure\n  $ensured = true\nend"),
                        ==, TB_SCRIPT_RAISED);
    script_expect(fixture.script, "Check.that($rescued == false, \"not rescued\")");
    script_expect(fixture.script, "Check.that($ensured == true, \"ensured\")");
    script_expect(fixture.script,
                  "Check.that(Interrupt.ancestors.include?(StandardError) == false, \"class\")");

    tb_script_interrupt(fixture.script);
    script_expect(fixture.script, "$message = nil\nbegin\n  while true\n  end\n"
                                  "rescue Interrupt => error\n  $message = error.message\nend\n"
                                  "Check.that($message == \"interrupted\", \"rescued\")");
    script_stop(&fixture);
}

/* A request no Ruby has heard is forgotten by tb_script_interrupt_clear(),
 * as a REPL forgets a Ctrl+C pressed between entries; and Ruby that loops
 * and ends is not touched by an interrupt never asked for. */
TB_TEST(script, a_cleared_interrupt_stops_nothing)
{
    script_fixture fixture = script_start(NULL, NULL);
    tb_script_interrupt(fixture.script);
    tb_script_interrupt_clear(fixture.script);
    script_expect(fixture.script, "$sum = 0\nindex = 0\nwhile index < 1000\n  $sum += index\n"
                                  "  index += 1\nend\nCheck.that($sum == 499500, \"sum\")");
    script_stop(&fixture);
}

typedef struct interrupter
{
    tb_script *script;
} interrupter;

static void interrupt_later(void *argument)
{
    interrupter *from = (interrupter *)argument;
    /* Long enough that the loop runs first, on any machine. */
    tb_platform_sleep(20u * 1000u * 1000u);
    tb_script_interrupt(from->script);
}

/* From another thread, while the state runs: what a window's thread does
 * while Ruby runs on a worker, and what the shutdown interface's thread
 * does for Ctrl+C. */
TB_TEST(script, an_interrupt_from_another_thread_stops_running_ruby)
{
    script_fixture fixture = script_start(NULL, NULL);
    interrupter from = {fixture.script};
    tb_thread thread = {0};
    tb_thread_create(&thread, interrupt_later, &from);
    TB_TEST_EXPECT_UINT(script_run(fixture.script, "loop do\nend"), ==, TB_SCRIPT_RAISED);
    tb_thread_join(&thread);
    TB_TEST_EXPECT_STRING(tb_script_last_error(fixture.script)->class_name, ==, "Interrupt");
    script_stop(&fixture);
}
