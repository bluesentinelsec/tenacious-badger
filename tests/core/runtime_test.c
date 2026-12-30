/* The library says which version it is while a program runs, and whether a
 * program built with another version may run with it. A shared library is
 * found when a program starts, so the header a program was compiled with
 * cannot answer either question: these check that the library does, that
 * the rule is the one the header states, and that a refusal says why and
 * what to do. */
#include "badger/runtime.h"

#include "badger/fmt.h"
#include "badger/str.h"
#include "badger/version.h"

#include "badger/test.h"

#include <stdint.h>

static bool mentions(const char *sentence, const char *words)
{
    return tb_str_find(sentence, 0, TB_STR_END, words) != TB_STR_NOT_FOUND;
}

/* The tests are built from the tree the library is built from, so the
 * library's own numbers are the header's. */
TB_TEST(core_runtime, the_library_says_the_version_it_was_built_as)
{
    char release[64] = {0};

    TB_TEST_EXPECT_STRING(tb_runtime_version_string(), ==, TB_VERSION_STRING);
    TB_TEST_EXPECT_STRING(tb_runtime_version_release(), ==, TB_VERSION_RELEASE);
    TB_TEST_EXPECT_UINT(tb_runtime_version_major(), ==, TB_VERSION_MAJOR);
    TB_TEST_EXPECT_UINT(tb_runtime_version_minor(), ==, TB_VERSION_MINOR);
    TB_TEST_EXPECT_UINT(tb_runtime_version_patch(), ==, TB_VERSION_PATCH);
    TB_TEST_EXPECT_UINT(tb_runtime_abi(), ==, TB_ABI_VERSION);

    /* The numbers and the text are one version, not two kept in step by hand. */
    (void)tb_fmt_buffer(release, sizeof(release), "%u.%u.%u", (unsigned)tb_runtime_version_major(),
                        (unsigned)tb_runtime_version_minor(), (unsigned)tb_runtime_version_patch());
    TB_TEST_EXPECT_STRING(tb_runtime_version_release(), ==, release);
    TB_TEST_EXPECT(tb_str_starts_with(tb_runtime_version_string(), release));
}

TB_TEST(core_runtime, the_four_numbers_come_in_one_call)
{
    tb_runtime_version version = {99, 99, 99, 99};

    tb_runtime_version_get(&version);
    TB_TEST_EXPECT_UINT(version.major, ==, tb_runtime_version_major());
    TB_TEST_EXPECT_UINT(version.minor, ==, tb_runtime_version_minor());
    TB_TEST_EXPECT_UINT(version.patch, ==, tb_runtime_version_patch());
    TB_TEST_EXPECT_UINT(version.abi, ==, tb_runtime_abi());
}

TB_TEST(core_runtime, a_program_runs_with_the_library_it_was_built_with)
{
    const tb_runtime_version built = TB_RUNTIME_VERSION_BUILT;
    char why[TB_RUNTIME_MESSAGE_CAPACITY] = "not written";

    TB_TEST_EXPECT_UINT(tb_runtime_check(&built, why, sizeof(why)), ==, TB_RUNTIME_OK);
    TB_TEST_EXPECT_STRING(why, ==, "");
    /* The message is optional. */
    TB_TEST_EXPECT_UINT(tb_runtime_check(&built, NULL, 0), ==, TB_RUNTIME_OK);
}

/* A program that loaded a library of another ABI is told so by the library
 * itself: the case a shared library found at start makes possible. */
TB_TEST(core_runtime, a_program_built_for_another_abi_is_told_so_by_the_library)
{
    tb_runtime_version built = TB_RUNTIME_VERSION_BUILT;
    char why[TB_RUNTIME_MESSAGE_CAPACITY] = {0};

    built.abi = TB_ABI_VERSION + 1;
    TB_TEST_EXPECT_UINT(tb_runtime_check(&built, why, sizeof(why)), ==, TB_RUNTIME_ABI_MISMATCH);
    TB_TEST_EXPECT(mentions(why, tb_runtime_version_release()));
    TB_TEST_EXPECT(mentions(why, "build the program again"));
}

/* One row of the rule: a program's version, a library's, and what comes of it. */
typedef struct rule_case
{
    tb_runtime_version built;
    tb_runtime_version loaded;
    tb_runtime_result expected;
} rule_case;

TB_TEST(core_runtime, the_rule_is_the_one_the_header_states)
{
    static const rule_case cases[] = {
        /* The same version, and a patch either way: a patch changes no interface. */
        {{0, 13, 0, 1}, {0, 13, 0, 1}, TB_RUNTIME_OK},
        {{0, 13, 0, 1}, {0, 13, 4, 1}, TB_RUNTIME_OK},
        {{0, 13, 4, 1}, {0, 13, 0, 1}, TB_RUNTIME_OK},
        /* Before 1.0.0 a minor version may break, later or earlier. */
        {{0, 13, 0, 1}, {0, 14, 0, 1}, TB_RUNTIME_MINOR_MISMATCH},
        {{0, 14, 0, 1}, {0, 13, 0, 1}, TB_RUNTIME_MINOR_MISMATCH},
        /* From 1.0.0 a later library has what an earlier one had. */
        {{1, 2, 0, 1}, {1, 2, 0, 1}, TB_RUNTIME_OK},
        {{1, 2, 0, 1}, {1, 5, 0, 1}, TB_RUNTIME_OK},
        {{1, 5, 0, 1}, {1, 2, 9, 1}, TB_RUNTIME_TOO_OLD},
        /* A major version breaks, whichever is later. */
        {{0, 13, 0, 1}, {1, 0, 0, 1}, TB_RUNTIME_MAJOR_MISMATCH},
        {{2, 0, 0, 1}, {1, 9, 0, 1}, TB_RUNTIME_MAJOR_MISMATCH},
        /* The ABI is asked first: equal versions of another ABI do not run. */
        {{0, 13, 0, 1}, {0, 13, 0, 2}, TB_RUNTIME_ABI_MISMATCH},
        {{1, 2, 0, 3}, {2, 0, 0, 2}, TB_RUNTIME_ABI_MISMATCH},
    };

    for (size_t index = 0; index < TB_TEST_COUNT_OF(cases); index++)
    {
        const rule_case *const one = &cases[index];
        char why[TB_RUNTIME_MESSAGE_CAPACITY] = {0};

        TB_TEST_CONTEXT("built %u.%u.%u ABI %u, loaded %u.%u.%u ABI %u", (unsigned)one->built.major,
                        (unsigned)one->built.minor, (unsigned)one->built.patch,
                        (unsigned)one->built.abi, (unsigned)one->loaded.major,
                        (unsigned)one->loaded.minor, (unsigned)one->loaded.patch,
                        (unsigned)one->loaded.abi);
        TB_TEST_EXPECT_UINT(tb_runtime_check_versions(&one->built, &one->loaded, why, sizeof(why)),
                            ==, one->expected);
        /* A message exactly when the two do not run together. */
        TB_TEST_EXPECT((why[0] == '\0') == (one->expected == TB_RUNTIME_OK));
    }
}

TB_TEST(core_runtime, a_refusal_names_both_versions_and_says_what_to_do)
{
    const tb_runtime_version built = {0, 13, 2, 1};
    const tb_runtime_version later = {0, 14, 0, 1};
    const tb_runtime_version built_stable = {1, 5, 0, 1};
    const tb_runtime_version earlier = {1, 2, 9, 1};
    char why[TB_RUNTIME_MESSAGE_CAPACITY] = {0};

    (void)tb_runtime_check_versions(&built, &later, why, sizeof(why));
    TB_TEST_EXPECT(mentions(why, "built with Tenacious Badger 0.13.2 (ABI 1)"));
    TB_TEST_EXPECT(mentions(why, "the library loaded is 0.14.0 (ABI 1)"));
    TB_TEST_EXPECT(mentions(why, "before 1.0.0 a minor version may break"));
    TB_TEST_EXPECT(mentions(why, "build the program again with the library it loads"));

    /* An older library is not answered by building again, but by a newer library. */
    (void)tb_runtime_check_versions(&built_stable, &earlier, why, sizeof(why));
    TB_TEST_EXPECT(mentions(why, "older than the program"));
    TB_TEST_EXPECT(mentions(why, "install the newer library"));
}

/* TB_RUNTIME_MESSAGE_CAPACITY is what a caller is told to give: the longest
 * message, of the largest numbers, must end where it was meant to. */
TB_TEST(core_runtime, the_longest_message_fits_the_documented_capacity)
{
    const tb_runtime_version largest = {UINT32_MAX, UINT32_MAX, UINT32_MAX, UINT32_MAX};
    const tb_runtime_version other_abi = {UINT32_MAX, UINT32_MAX, UINT32_MAX, UINT32_MAX - 1};
    const tb_runtime_version other_major = {UINT32_MAX - 1, UINT32_MAX, UINT32_MAX, UINT32_MAX};
    const tb_runtime_version other_minor = {UINT32_MAX, UINT32_MAX - 1, UINT32_MAX, UINT32_MAX};
    const tb_runtime_version zero_major = {0, UINT32_MAX, UINT32_MAX, UINT32_MAX};
    const tb_runtime_version zero_major_other = {0, UINT32_MAX - 1, UINT32_MAX, UINT32_MAX};
    char why[TB_RUNTIME_MESSAGE_CAPACITY] = {0};

    TB_TEST_EXPECT_UINT(tb_runtime_check_versions(&largest, &other_abi, why, sizeof(why)), ==,
                        TB_RUNTIME_ABI_MISMATCH);
    TB_TEST_EXPECT(tb_str_ends_with(why, "the library it loads"));
    TB_TEST_EXPECT_UINT(tb_runtime_check_versions(&largest, &other_major, why, sizeof(why)), ==,
                        TB_RUNTIME_MAJOR_MISMATCH);
    TB_TEST_EXPECT(tb_str_ends_with(why, "the library it loads"));
    TB_TEST_EXPECT_UINT(tb_runtime_check_versions(&largest, &other_minor, why, sizeof(why)), ==,
                        TB_RUNTIME_TOO_OLD);
    TB_TEST_EXPECT(tb_str_ends_with(why, "install the newer library"));
    TB_TEST_EXPECT_UINT(tb_runtime_check_versions(&zero_major, &zero_major_other, why, sizeof(why)),
                        ==, TB_RUNTIME_MINOR_MISMATCH);
    TB_TEST_EXPECT(tb_str_ends_with(why, "the library it loads"));
}

TB_TEST(core_runtime, a_short_buffer_is_filled_and_terminated)
{
    const tb_runtime_version built = {0, 13, 0, 1};
    const tb_runtime_version loaded = {0, 14, 0, 1};
    char why[12] = {0};
    char untouched[4] = "abc";

    TB_TEST_EXPECT_UINT(tb_runtime_check_versions(&built, &loaded, why, sizeof(why)), ==,
                        TB_RUNTIME_MINOR_MISMATCH);
    TB_TEST_EXPECT_STRING(why, ==, "built with ");
    /* No capacity writes nothing, and the result is still given. */
    TB_TEST_EXPECT_UINT(tb_runtime_check_versions(&built, &loaded, untouched, 0), ==,
                        TB_RUNTIME_MINOR_MISMATCH);
    TB_TEST_EXPECT_STRING(untouched, ==, "abc");
}

TB_TEST(core_runtime, every_result_has_a_name)
{
    static const tb_runtime_result results[] = {
        TB_RUNTIME_OK,
        TB_RUNTIME_ABI_MISMATCH,
        TB_RUNTIME_MAJOR_MISMATCH,
        TB_RUNTIME_MINOR_MISMATCH,
        TB_RUNTIME_TOO_OLD,
    };

    for (size_t index = 0; index < TB_TEST_COUNT_OF(results); index++)
    {
        TB_TEST_EXPECT(tb_str_length(tb_runtime_result_name(results[index])) > 0);
        TB_TEST_EXPECT(!tb_str_equal(tb_runtime_result_name(results[index]), "unknown result"));
    }
    TB_TEST_EXPECT_STRING(tb_runtime_result_name(TB_RUNTIME_OK), ==, "ok");
    TB_TEST_EXPECT_STRING(tb_runtime_result_name((tb_runtime_result)99), ==, "unknown result");
}
