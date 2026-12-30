/* badger/script.h, tests: Badger::Test, defined only for a state that asks;
 * its tests collected in order and run one by one; its assertions, which
 * fail naming the line of the assertion; and run_main, which runs a tool's
 * main(args) with the console captured, over tests/data/script/tested. */
#include "badger/test.h"

#include "script_fixture.h"

#include "badger/fmt.h"
#include "badger/script.h"
#include "badger/str.h"
#include "badger/vfs.h"

#include <stdbool.h>
#include <stddef.h>

/* A console that keeps what the state writes outside run_main. */
typedef struct testing_console
{
    char *output;
    char *error;
} testing_console;

static bool testing_write(void *context, tb_script_stream stream, const char *bytes, size_t length)
{
    testing_console *console = (testing_console *)context;
    char **text = stream == TB_SCRIPT_ERROR ? &console->error : &console->output;
    char *longer = tb_fmt_string(NULL, "%s%.*s", *text, (int)length, bytes);
    tb_str_free(NULL, *text);
    *text = longer;
    return true;
}

static bool testing_read(void *context, char *bytes, size_t capacity, size_t *length)
{
    (void)context;
    (void)bytes;
    (void)capacity;
    *length = 0;
    return true;
}

static bool testing_flush(void *context)
{
    (void)context;
    return true;
}

typedef struct testing_fixture
{
    tb_vfs *vfs;
    tb_script *script;
    testing_console console;
    tb_script_console functions;
} testing_fixture;

static const char *const testing_console_feature[] = {"console"};
/* The tool's directory, as a script root: run_main requires its main.rb. */
static const char *const testing_roots[] = {"Tool"};

/* A state over tests/data/script/tested, mounted as Tool, granted `count` features, with
 * Badger::Test defined when `test` is. */
static void testing_start(testing_fixture *fixture, size_t count, bool test)
{
    fixture->vfs = tb_vfs_create(NULL);
    script_fixture_mount(fixture->vfs, "tested", "Tool");
    fixture->console.output = tb_str_dup(NULL, "");
    fixture->console.error = tb_str_dup(NULL, "");
    fixture->functions = TB_LITERAL(tb_script_console){testing_write, testing_read, testing_flush,
                                                       &fixture->console};
    tb_script_config config = TB_SCRIPT_CONFIG_INIT;
    config.vfs = fixture->vfs;
    config.roots = testing_roots;
    config.root_count = TB_TEST_COUNT_OF(testing_roots);
    config.features = count == 0 ? NULL : testing_console_feature;
    config.feature_count = count;
    config.console = &fixture->functions;
    config.test = test;
    TB_TEST_REQUIRE_UINT(tb_script_create(&config, &fixture->script), ==, TB_SCRIPT_OK);
}

static void testing_stop(testing_fixture *fixture)
{
    tb_script_destroy(fixture->script);
    tb_vfs_destroy(fixture->vfs);
    tb_str_free(NULL, fixture->console.output);
    tb_str_free(NULL, fixture->console.error);
}

/* Defines tests from source, named as a test file: "check_test.rb". */
static void testing_define(testing_fixture *fixture, const char *source)
{
    tb_script_result result =
        tb_script_eval(fixture->script, "check_test.rb", source, tb_str_length(source));
    if (result != TB_SCRIPT_OK)
    {
        TB_TEST_CONTEXT("%s: %s", tb_script_last_error(fixture->script)->class_name,
                        tb_script_last_error(fixture->script)->message);
    }
    TB_TEST_REQUIRE_UINT(result, ==, TB_SCRIPT_OK);
}

/* Runs the test of a name; how it ended. */
static tb_script_test_status testing_run(testing_fixture *fixture, const char *name)
{
    size_t count = tb_script_test_count(fixture->script);
    size_t found = count;
    for (size_t index = 0; index < count; index++)
    {
        if (tb_str_equal(tb_script_test_name(fixture->script, index), name))
        {
            found = index;
        }
    }
    TB_TEST_CONTEXT("a test named %s", name);
    TB_TEST_REQUIRE_UINT(found, <, count);
    tb_script_test_status status = TB_SCRIPT_TEST_PASSED;
    TB_TEST_REQUIRE_UINT(tb_script_test_run(fixture->script, found, &status), ==, TB_SCRIPT_OK);
    return status;
}

/* A test that must pass; what it failed with, when it did not. */
static void testing_passes(testing_fixture *fixture, const char *name)
{
    TB_TEST_CONTEXT("%s", name);
    tb_script_test_status status = testing_run(fixture, name);
    if (status != TB_SCRIPT_TEST_PASSED)
    {
        TB_TEST_CONTEXT("%s: %s", tb_script_last_error(fixture->script)->class_name,
                        tb_script_last_error(fixture->script)->message);
    }
    TB_TEST_EXPECT_UINT(status, ==, TB_SCRIPT_TEST_PASSED);
}

/* A test that must fail, with this message, at this line of check_test.rb. */
static void testing_fails(testing_fixture *fixture, const char *name, const char *message, int line)
{
    TB_TEST_CONTEXT("%s", name);
    TB_TEST_EXPECT_UINT(testing_run(fixture, name), ==, TB_SCRIPT_TEST_FAILED);
    const tb_script_error *error = tb_script_last_error(fixture->script);
    TB_TEST_EXPECT_STRING(error->class_name, ==, "Badger::Test::Failure");
    TB_TEST_EXPECT_STRING(error->message, ==, message);
    TB_TEST_EXPECT_STRING(error->file, ==, "check_test.rb");
    TB_TEST_EXPECT_INT(error->line, ==, line);
}

#define TESTING_REQUIRE_CONSOLE()                                                                  \
    if (!tb_script_feature_find("console")->compiled)                                              \
    {                                                                                              \
        TB_TEST_SKIP("this build does not carry the console feature");                             \
        return;                                                                                    \
    }

TB_TEST(script_testing, only_a_state_of_tests_defines_badger_test)
{
    /* A game's or a tool's state has no test library to ship. */
    testing_fixture fixture = {0};
    testing_start(&fixture, 0, false);
    static const char probe[] = "if Badger.const_defined?(:Test)\n  raise(\"defined\")\nend\n";
    TB_TEST_EXPECT_UINT(tb_script_eval(fixture.script, "(probe)", probe, sizeof(probe) - 1), ==,
                        TB_SCRIPT_OK);
    TB_TEST_EXPECT_UINT(tb_script_test_count(fixture.script), ==, 0);
    testing_stop(&fixture);

    testing_start(&fixture, 0, true);
    static const char defined[] = "Badger::Test\n";
    TB_TEST_EXPECT_UINT(tb_script_eval(fixture.script, "(probe)", defined, sizeof(defined) - 1), ==,
                        TB_SCRIPT_OK);
    TB_TEST_EXPECT_UINT(tb_script_test_count(fixture.script), ==, 0);
    testing_stop(&fixture);
}

TB_TEST(script_testing, tests_are_collected_by_class_in_order_then_by_name)
{
    /* Classes in the order they are defined; their test methods by name,
     * those inherited from a class of tests too; no helper, and no private
     * method, is a test. */
    testing_fixture fixture = {0};
    testing_start(&fixture, 0, true);
    testing_define(&fixture, "module Weather\n"
                             "  class ZebraTest < Badger::Test\n"
                             "    def test_b\n"
                             "    end\n"
                             "\n"
                             "    def test_a\n"
                             "    end\n"
                             "\n"
                             "    def helper\n"
                             "    end\n"
                             "\n"
                             "    private\n"
                             "\n"
                             "    def test_hidden\n"
                             "    end\n"
                             "  end\n"
                             "\n"
                             "  class AppleTest < ZebraTest\n"
                             "    def test_c\n"
                             "    end\n"
                             "  end\n"
                             "end\n");
    TB_TEST_REQUIRE_UINT(tb_script_test_count(fixture.script), ==, 5);
    static const char *const expected[] = {
        "Weather::ZebraTest#test_a", "Weather::ZebraTest#test_b", "Weather::AppleTest#test_a",
        "Weather::AppleTest#test_b", "Weather::AppleTest#test_c",
    };
    for (size_t index = 0; index < TB_TEST_COUNT_OF(expected); index++)
    {
        TB_TEST_EXPECT_STRING(tb_script_test_name(fixture.script, index), ==, expected[index]);
    }
    tb_script_test_status status = TB_SCRIPT_TEST_PASSED;
    TB_TEST_EXPECT_UINT(tb_script_test_run(fixture.script, 5, &status), ==, TB_SCRIPT_INVALID);
    testing_stop(&fixture);
}

TB_TEST(script_testing, assertions_pass_or_fail_at_their_own_line)
{
    testing_fixture fixture = {0};
    testing_start(&fixture, 0, true);
    testing_define(&fixture, "class CheckTest < Badger::Test\n"                        /* 1 */
                             "  def test_holds\n"                                      /* 2 */
                             "    assert_equal([1, \"two\"], [1, \"two\"])\n"          /* 3 */
                             "    assert_true(1 < 2)\n"                                /* 4 */
                             "    assert_false(1 > 2)\n"                               /* 5 */
                             "    assert_includes(\"Hello, Seattle!\", \"Seattle\")\n" /* 6 */
                             "    assert_includes([1, 2], 2)\n"                        /* 7 */
                             "  end\n"                                                 /* 8 */
                             "\n"                                                      /* 9 */
                             "  def test_equal\n"                                      /* 10 */
                             "    assert_equal(\"Hello\", \"Hullo\")\n"                /* 11 */
                             "  end\n"                                                 /* 12 */
                             "\n"                                                      /* 13 */
                             "  def test_true\n"                                       /* 14 */
                             "    assert_true(nil)\n"                                  /* 15 */
                             "  end\n"                                                 /* 16 */
                             "\n"                                                      /* 17 */
                             "  def test_false\n"                                      /* 18 */
                             "    assert_false(0)\n"                                   /* 19 */
                             "  end\n"                                                 /* 20 */
                             "\n"                                                      /* 21 */
                             "  def test_includes\n"                                   /* 22 */
                             "    assert_includes([1, 2], 3)\n"                        /* 23 */
                             "  end\n"                                                 /* 24 */
                             "\n"                                                      /* 25 */
                             "  def test_error\n"                                      /* 26 */
                             "    nil.upcase\n"                                        /* 27 */
                             "  end\n"                                                 /* 28 */
                             "end\n");
    testing_passes(&fixture, "CheckTest#test_holds");
    testing_fails(&fixture, "CheckTest#test_equal", "expected \"Hello\", got \"Hullo\"", 11);
    testing_fails(&fixture, "CheckTest#test_true", "expected true, got nil", 15);
    testing_fails(&fixture, "CheckTest#test_false", "expected false, got 0", 19);
    testing_fails(&fixture, "CheckTest#test_includes", "expected [1, 2] to include 3", 23);

    /* Anything else a test raises is an error, not a failure. */
    TB_TEST_EXPECT_UINT(testing_run(&fixture, "CheckTest#test_error"), ==, TB_SCRIPT_TEST_ERRORED);
    TB_TEST_EXPECT_STRING(tb_script_last_error(fixture.script)->class_name, ==, "NoMethodError");
    TB_TEST_EXPECT_INT(tb_script_last_error(fixture.script)->line, ==, 27);
    testing_stop(&fixture);
}

TB_TEST(script_testing, assert_raises_returns_the_error_or_fails)
{
    testing_fixture fixture = {0};
    testing_start(&fixture, 0, true);
    testing_define(&fixture, "class RaisesTest < Badger::Test\n"              /* 1 */
                             "  def test_raised\n"                            /* 2 */
                             "    error = assert_raises(ArgumentError) do\n"  /* 3 */
                             "      raise(ArgumentError, \"no name\")\n"      /* 4 */
                             "    end\n"                                      /* 5 */
                             "    assert_equal(\"no name\", error.message)\n" /* 6 */
                             "  end\n"                                        /* 7 */
                             "\n"                                             /* 8 */
                             "  def test_nothing\n"                           /* 9 */
                             "    assert_raises(ArgumentError) do\n"          /* 10 */
                             "      1 + 1\n"                                  /* 11 */
                             "    end\n"                                      /* 12 */
                             "  end\n"                                        /* 13 */
                             "\n"                                             /* 14 */
                             "  def test_another\n"                           /* 15 */
                             "    assert_raises(ArgumentError) do\n"          /* 16 */
                             "      raise(\"jammed\")\n"                      /* 17 */
                             "    end\n"                                      /* 18 */
                             "  end\n"                                        /* 19 */
                             "\n"                                             /* 20 */
                             "  def test_failure_within\n"                    /* 21 */
                             "    assert_raises(ArgumentError) do\n"          /* 22 */
                             "      assert_equal(1, 2)\n"                     /* 23 */
                             "    end\n"                                      /* 24 */
                             "  end\n"                                        /* 25 */
                             "end\n");
    testing_passes(&fixture, "RaisesTest#test_raised");
    testing_fails(&fixture, "RaisesTest#test_nothing",
                  "expected ArgumentError to be raised, but nothing was", 10);
    testing_fails(&fixture, "RaisesTest#test_another",
                  "expected ArgumentError to be raised, got RuntimeError: jammed", 16);
    /* An assertion inside the block fails the test where it is. */
    testing_fails(&fixture, "RaisesTest#test_failure_within", "expected 1, got 2", 23);
    testing_stop(&fixture);
}

TB_TEST(script_testing, run_main_captures_the_exit_code_and_the_streams)
{
    TESTING_REQUIRE_CONSOLE();
    testing_fixture fixture = {0};
    testing_start(&fixture, 1, true);
    testing_define(&fixture,
                   "class MainTest < Badger::Test\n"
                   "  def test_greets\n"
                   "    result = run_main([\"Seattle\", \"--loud\"])\n"
                   "    assert_equal(0, result.exit_code)\n"
                   "    assert_equal(\"Hello, Seattle!\\nARGV has 2\\n\", result.stdout)\n"
                   "    assert_equal(\"\", result.stderr)\n"
                   "  end\n"
                   "\n"
                   "  def test_usage\n"
                   "    result = run_main([])\n"
                   "    assert_equal(2, result.exit_code)\n"
                   "    assert_equal(\"\", result.stdout)\n"
                   "    assert_equal(\"usage: tested NAME\\n\", result.stderr)\n"
                   "  end\n"
                   "\n"
                   "  def test_raises\n"
                   "    result = run_main([\"raise\"])\n"
                   "    assert_equal(1, result.exit_code)\n"
                   "    assert_includes(result.stderr, \"Tool/main.rb:11:in main: a bad name "
                   "(ArgumentError)\")\n"
                   "  end\n"
                   "\n"
                   "  def test_argv_is_put_back\n"
                   "    before = ARGV.length\n"
                   "    run_main([\"a\", \"b\", \"c\"])\n"
                   "    assert_equal(before, ARGV.length)\n"
                   "  end\n"
                   "end\n");
    testing_passes(&fixture, "MainTest#test_greets");
    testing_passes(&fixture, "MainTest#test_usage");
    testing_passes(&fixture, "MainTest#test_raises");
    testing_passes(&fixture, "MainTest#test_argv_is_put_back");
    /* What main wrote went to the captures, not to the state's console. */
    TB_TEST_EXPECT_STRING(fixture.console.output, ==, "");
    TB_TEST_EXPECT_STRING(fixture.console.error, ==, "");
    testing_stop(&fixture);
}
