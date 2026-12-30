/* The process's arguments, on every platform: at least the program, each
 * one terminated, and nothing left once they are released. Linux and macOS
 * give back main's own; Windows reads the real command line, whose
 * conversion tests/platform/win32/process_test.c checks. */
#include "badger/assert.h"
#include "badger/process.h"

#include "badger/test.h"
#include "fs.h"

#include <stddef.h>

static size_t text_length(const char *text)
{
    size_t length = 0;
    while (text[length] != '\0')
    {
        length++;
    }
    return length;
}

TB_TEST(platform_process, the_arguments_hold_the_program_and_are_utf8)
{
    char program[] = "tb_platform_tests";
    char first[] = "first";
    char *values[] = {program, first, NULL};
    tb_arguments arguments = TB_ARGUMENTS_INIT;

    TB_TEST_REQUIRE(tb_process_get_arguments(2, values, &arguments));
    TB_TEST_REQUIRE_UINT(arguments.count, >=, 1);
    TB_TEST_REQUIRE(arguments.values != NULL);
    for (size_t index = 0; index < arguments.count; index++)
    {
        TB_TEST_CONTEXT("argument %zu", index);
        TB_TEST_REQUIRE(arguments.values[index] != NULL);
        TB_TEST_EXPECT(
            tb_native_fs_text_valid(arguments.values[index], text_length(arguments.values[index])));
    }
    tb_process_release_arguments(&arguments);
    TB_TEST_EXPECT_UINT(arguments.count, ==, 0);
    TB_TEST_EXPECT(arguments.values == NULL && arguments.storage == NULL);
}

TB_TEST(platform_process, releasing_zero_arguments_does_nothing)
{
    tb_arguments arguments = TB_ARGUMENTS_INIT;
    tb_process_release_arguments(&arguments);
    TB_TEST_EXPECT_UINT(arguments.count, ==, 0);
}

static void get_arguments_without_mains(void *context)
{
    const size_t choice = *(const size_t *)context;
    char program[] = "program";
    char *values[] = {program, NULL};
    tb_arguments arguments = TB_ARGUMENTS_INIT;

    if (choice == 0)
    {
        (void)tb_process_get_arguments(0, values, &arguments);
    }
    else
    {
        (void)tb_process_get_arguments(1, NULL, &arguments);
    }
    tb_process_release_arguments(&arguments);
}

/* main's arguments are required on every platform, though Windows reads the
 * command line again from the system: a caller that passes none is wrong
 * everywhere, not only where they are used. */
TB_TEST(platform_process, mains_arguments_are_required_on_every_platform)
{
    if (!tb_assert_library_enabled())
    {
        TB_TEST_SKIP("assertions disabled");
    }
    for (size_t choice = 0; choice < 2; choice++)
    {
        TB_TEST_EXPECT_TRAP(get_arguments_without_mains, &choice, "assertion failed");
    }
}
