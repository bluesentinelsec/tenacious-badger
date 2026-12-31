/* The tests of a project in C (tb_project_test(), badger/project_build.h), which CTest runs:
 * it was told of each case by badger_add_test_executable() as the project was built. */
#include "build_native.h"

#include "badger/arena.h"
#include "badger/assert.h"
#include "badger/fmt.h"
#include "badger/json.h"
#include "badger/memory.h"
#include "badger/project_build.h"
#include "badger/str.h"
#include "badger/text_builder.h"

#include <stdbool.h>
#include <stddef.h>

/* Where CTest keeps, in the tree it runs, the names of what failed last. */
#define TB_BUILD_FAILED_FILE "Testing/Temporary/LastTestsFailed.log"

/* CTest, which is installed beside CMake. */
static char *tb_build_ctest(const tb_build_session *session)
{
    static const char suffix[] = "cmake.exe";
    const char *const cmake = session->toolchain.cmake;
    if (!tb_str_ends_with(cmake, suffix))
    {
        return tb_str_dup(NULL, "ctest");
    }
    char *const directory = tb_str_sub(NULL, cmake, 0, tb_str_length(cmake) - (sizeof(suffix) - 1));
    char *const ctest = tb_str_cat(NULL, directory, "ctest.exe");
    tb_str_free(NULL, directory);
    return ctest;
}

/* A pattern of CTest's that matches names that hold text, or are it, and no others. */
static char *tb_build_literal_pattern(const char *text, bool exact)
{
    tb_text_builder pattern = {0};

    tb_text_builder_init(&pattern, NULL);
    if (exact)
    {
        tb_text_builder_append_byte(&pattern, '^');
    }
    for (size_t index = 0; text[index] != '\0'; index++)
    {
        if (tb_str_find_char("\\.+*?[](){}^$|", 0, TB_STR_END, text[index]) != TB_STR_NOT_FOUND)
        {
            tb_text_builder_append_byte(&pattern, '\\');
        }
        tb_text_builder_append_byte(&pattern, text[index]);
    }
    if (exact)
    {
        tb_text_builder_append_byte(&pattern, '$');
    }
    return tb_text_builder_finish_cstr(&pattern, NULL);
}

/* Whether a name was given, which it is a mistake for no test to have. */
static bool tb_build_names_tests(const tb_project_test_options *tests)
{
    return !tests->failed && (tests->run != NULL || tests->skip != NULL);
}

/* What selects the tests: the same to list them and to run them. */
static void tb_build_select(const tb_build_native *native, const tb_project_test_options *tests,
                            tb_build_strings *arguments)
{
    tb_build_strings_push(arguments, "--test-dir");
    tb_build_strings_push(arguments, native->tree);
    tb_build_strings_push(arguments, "--build-config");
    tb_build_strings_push(arguments, native->session.configuration);
    if (tests->failed)
    {
        tb_build_strings_push(arguments, "--rerun-failed");
        return;
    }
    if (tests->run != NULL)
    {
        tb_build_strings_push(arguments, "--tests-regex");
        tb_build_strings_push_owned(arguments, tb_build_literal_pattern(tests->run, tests->exact));
    }
    if (tests->skip != NULL)
    {
        tb_build_strings_push(arguments, "--exclude-regex");
        tb_build_strings_push_owned(arguments, tb_build_literal_pattern(tests->skip, false));
    }
}

/* Writes the names in CTest's description of its tests, one to a line, and gives how many
 * there are. */
static size_t tb_build_say_names(const tb_build_session *session, const char *described)
{
    const tb_json_value *root = NULL;
    size_t count = 0;
    tb_arena *const arena = tb_arena_create(TB_ARENA_DEFAULT_CHUNK_SIZE);

    if (tb_json_parse(described, tb_str_length(described), NULL, arena, &root, NULL) == TB_JSON_OK)
    {
        const tb_json_value *const tests = tb_json_find(root, "tests", sizeof("tests") - 1);
        count = tests != NULL ? tb_json_count(tests) : 0;
        for (size_t index = 0; index < count; index++)
        {
            const tb_json_value *const name =
                tb_json_find(tb_json_at(tests, index), "name", sizeof("name") - 1);
            size_t length = 0;
            const char *const text = name != NULL ? tb_json_as_text(name, &length) : NULL;
            tb_build_say(session, "%s\n", text != NULL ? text : "");
        }
    }
    tb_arena_destroy(arena);
    return count;
}

static int tb_build_list_tests(const tb_build_native *native, const char *ctest,
                               const tb_project_test_options *tests)
{
    tb_build_strings arguments = {0};
    int code = TB_BUILD_EXIT_FAILURE;

    tb_build_select(native, tests, &arguments);
    tb_build_strings_push(&arguments, "--show-only=json-v1");
    char *const described =
        tb_build_capture(ctest, (const char *const *)arguments.items, arguments.count);
    if (described == NULL)
    {
        tb_build_error(&native->session,
                       "badger test: error: %s could not list the tests [toolchain]\n", ctest);
    }
    else if (tb_build_say_names(&native->session, described) > 0 || !tb_build_names_tests(tests))
    {
        code = TB_BUILD_EXIT_SUCCESS;
    }
    else
    {
        tb_build_error(&native->session, "badger test: error: no test has such a name [tests]\n");
    }
    tb_build_flush(&native->session);
    tb_free(described);
    tb_build_strings_release(&arguments);
    return code;
}

static int tb_build_run_tests(const tb_build_native *native, const char *ctest,
                              const tb_project_test_options *tests)
{
    const tb_build_session *const session = &native->session;
    const bool chosen = tb_build_names_tests(tests);
    tb_build_strings arguments = {0};

    tb_build_select(native, tests, &arguments);
    tb_build_strings_push(&arguments,
                          session->options->verbose ? "--verbose" : "--output-on-failure");
    /* A project may have no tests yet; text that leaves none is a mistake. */
    tb_build_strings_push(&arguments, chosen ? "--no-tests=error" : "--no-tests=ignore");
    tb_build_strings_push(&arguments, "--parallel");
    tb_build_strings_push_owned(&arguments, tests->jobs != 0
                                                ? tb_fmt_string(NULL, "%u", (unsigned)tests->jobs)
                                                : tb_build_parallel());
    if (tests->fail_fast)
    {
        tb_build_strings_push(&arguments, "--stop-on-failure");
    }
    if (tests->repeat > 1)
    {
        tb_build_strings_push(&arguments, "--repeat");
        tb_build_strings_push_owned(&arguments,
                                    tb_fmt_string(NULL, "until-fail:%u", (unsigned)tests->repeat));
    }
    if (tests->junit != NULL)
    {
        tb_build_strings_push(&arguments, "--output-junit");
        tb_build_strings_push_owned(&arguments,
                                    tb_build_is_absolute(tests->junit)
                                        ? tb_str_dup(NULL, tests->junit)
                                        : tb_build_join(session->directory, tests->junit));
    }
    const int code = tb_build_run_inherited(session, ctest, (const char *const *)arguments.items,
                                            arguments.count) == 0
                         ? TB_BUILD_EXIT_SUCCESS
                         : TB_BUILD_EXIT_FAILURE;
    tb_build_strings_release(&arguments);
    return code;
}

int tb_project_test(const tb_project_build_options *options, const tb_project_test_options *tests)
{
    const tb_project_test_options every = TB_PROJECT_TEST_OPTIONS_INIT;
    const tb_project_test_options *const asked = tests != NULL ? tests : &every;
    tb_build_native native = TB_ZERO;

    if (!tb_build_native_run(&native, options))
    {
        const int failure = native.failure;
        tb_build_native_release(&native);
        return failure;
    }
    char *const ctest = tb_build_ctest(&native.session);
    char *const failures = tb_build_join(native.tree, TB_BUILD_FAILED_FILE);
    int code = TB_BUILD_EXIT_SUCCESS;
    if (asked->failed && !tb_build_is_file(failures))
    {
        static const char none[] = "No test failed when they last ran.\n";
        tb_build_echo(&native.session, none, sizeof(none) - 1);
    }
    else if (asked->list)
    {
        code = tb_build_list_tests(&native, ctest, asked);
    }
    else
    {
        code = tb_build_run_tests(&native, ctest, asked);
        /* CTest keeps what failed until something else fails. */
        if (code == TB_BUILD_EXIT_SUCCESS && !tb_build_names_tests(asked))
        {
            (void)tb_build_remove_tree(failures);
        }
    }
    tb_str_free(NULL, failures);
    tb_str_free(NULL, ctest);
    tb_build_native_release(&native);
    return code;
}
