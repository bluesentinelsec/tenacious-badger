/* The environment through the library: a variable read into a string it
 * allocates, the names of its results, and a command line that takes an
 * option's value from a variable this interface set. What each platform
 * does with a variable is tested with the adapter, in
 * tests/platform/environment_test.c. */
#include "badger/environment.h"

#include "badger/cli.h"
#include "badger/str.h"

#include "badger/test.h"
#include "test_allocator.h"

#include <stddef.h>

/* A caller that does not know how long a value may be asks for a string:
 * it is the value, from the caller's allocator, and the caller's to
 * release. */
TB_TEST(core_environment, a_variable_is_read_into_a_string_from_the_callers_allocator)
{
    tb_test_allocator tracker = TB_ZERO;
    const tb_allocator allocator = tb_test_allocator_start(&tracker);
    char *value = NULL;

    TB_TEST_REQUIRE_UINT(tb_environment_set("TB_TEST_STRING", "a value of some length"), ==,
                         TB_ENVIRONMENT_OK);
    TB_TEST_REQUIRE_UINT(tb_environment_get_string(&allocator, "TB_TEST_STRING", &value), ==,
                         TB_ENVIRONMENT_OK);
    TB_TEST_EXPECT_STRING(value, ==, "a value of some length");
    TB_TEST_EXPECT_UINT(tracker.live_block_count, ==, 1);
    tb_str_free(&allocator, value);
    TB_TEST_EXPECT_UINT(tracker.live_block_count, ==, 0);
    TB_TEST_EXPECT_STRING(tracker.first_violation, ==, "none");
    TB_TEST_EXPECT_UINT(tb_environment_unset("TB_TEST_STRING"), ==, TB_ENVIRONMENT_OK);
}

/* Not set and set to nothing are told apart: the first gives no string and
 * says so, the second an empty one. A name that cannot be one is refused. */
TB_TEST(core_environment, a_string_is_given_only_for_a_variable_that_is_set)
{
    char untouched[] = "untouched";
    char *value = untouched;

    TB_TEST_EXPECT_UINT(tb_environment_get_string(NULL, "TB_TEST_ABSENT", &value), ==,
                        TB_ENVIRONMENT_NOT_SET);
    TB_TEST_EXPECT(value == NULL);

    TB_TEST_REQUIRE_UINT(tb_environment_set("TB_TEST_NOTHING", ""), ==, TB_ENVIRONMENT_OK);
    TB_TEST_REQUIRE_UINT(tb_environment_get_string(NULL, "TB_TEST_NOTHING", &value), ==,
                         TB_ENVIRONMENT_OK);
    TB_TEST_EXPECT_STRING(value, ==, "");
    tb_str_free(NULL, value);
    TB_TEST_EXPECT_UINT(tb_environment_unset("TB_TEST_NOTHING"), ==, TB_ENVIRONMENT_OK);

    value = untouched;
    TB_TEST_EXPECT_UINT(tb_environment_get_string(NULL, "A=B", &value), ==, TB_ENVIRONMENT_INVALID);
    TB_TEST_EXPECT(value == NULL);
}

/* The environment is one: what this interface sets, a command line's
 * declaration reads, below the command line itself. */
TB_TEST(core_environment, a_command_line_option_takes_its_value_from_a_variable_set_here)
{
    const char *level = "default";
    const tb_cli_option options[] = {
        {.long_name = "level", .text = &level, .environment = "TB_TEST_LEVEL"},
    };
    const tb_cli_command program = {
        .name = "tool", .options = options, .option_count = TB_CLI_COUNT_OF(options)};
    const char *const from_environment[] = {"tool"};
    const char *const from_command_line[] = {"tool", "--level", "given"};
    tb_cli_outcome outcome = TB_CLI_OUTCOME_INIT;

    TB_TEST_REQUIRE_UINT(tb_environment_set("TB_TEST_LEVEL", "from the environment"), ==,
                         TB_ENVIRONMENT_OK);
    TB_TEST_REQUIRE_UINT(tb_cli_parse(&program, 1, from_environment, &outcome), ==, TB_CLI_OK);
    TB_TEST_EXPECT_STRING(level, ==, "from the environment");
    TB_TEST_REQUIRE_UINT(tb_cli_parse(&program, 3, from_command_line, &outcome), ==, TB_CLI_OK);
    TB_TEST_EXPECT_STRING(level, ==, "given");
    TB_TEST_EXPECT_UINT(tb_environment_unset("TB_TEST_LEVEL"), ==, TB_ENVIRONMENT_OK);
}

/* A message says what went wrong, so every result has a name. */
TB_TEST(core_environment, results_have_names)
{
    TB_TEST_EXPECT_STRING(tb_environment_result_name(TB_ENVIRONMENT_OK), ==, "ok");
    TB_TEST_EXPECT_STRING(tb_environment_result_name(TB_ENVIRONMENT_INVALID), ==,
                          "invalid argument");
    TB_TEST_EXPECT_STRING(tb_environment_result_name(TB_ENVIRONMENT_NOT_SET), ==, "not set");
    TB_TEST_EXPECT_STRING(tb_environment_result_name(TB_ENVIRONMENT_BUFFER_TOO_SMALL), ==,
                          "buffer too small");
    TB_TEST_EXPECT_STRING(tb_environment_result_name(TB_ENVIRONMENT_NO_MEMORY), ==,
                          "out of memory");
    TB_TEST_EXPECT_STRING(tb_environment_result_name(TB_ENVIRONMENT_OS_ERROR), ==,
                          "operating system error");
    TB_TEST_EXPECT_STRING(tb_environment_result_name((tb_environment_result)99), ==,
                          "unknown result");
}
