/* Semantic versions, read to the letter of Semantic Versioning 2.0.0: the
 * versions its own grammar accepts, those it refuses with each reason and
 * where, and their order of precedence. A project's version is checked
 * against these, so a user meets the reasons. */
#include "badger/semver.h"

#include "badger/str.h"

#include "badger/test.h"

#include <stdint.h>

/* The valid versions of semver.org's own test list. */
static const char *const valid_versions[] = {
    "0.0.4",
    "1.2.3",
    "10.20.30",
    "1.1.2-prerelease+meta",
    "1.1.2+meta",
    "1.1.2+meta-valid",
    "1.0.0-alpha",
    "1.0.0-beta",
    "1.0.0-alpha.beta",
    "1.0.0-alpha.beta.1",
    "1.0.0-alpha.1",
    "1.0.0-alpha0.valid",
    "1.0.0-alpha.0valid",
    "1.0.0-alpha-a.b-c-somethinglong+build.1-aef.1-its-okay",
    "1.0.0-rc.1+build.1",
    "2.0.0-rc.1+build.123",
    "1.2.3-beta",
    "10.2.3-DEV-SNAPSHOT",
    "1.2.3-SNAPSHOT-123",
    "1.0.0",
    "2.0.0",
    "1.1.7",
    "2.0.0+build.1848",
    "2.0.1-alpha.1227",
    "1.0.0-alpha+beta",
    "1.2.3----RC-SNAPSHOT.12.9.1--.12+788",
    "1.2.3----R-S.12.9.1--.12+meta",
    "1.2.3----RC-SNAPSHOT.12.9.1--.12",
    "1.0.0+0.build.1-rc.10000aaa-kk-0.1",
    "18446744073709551615.18446744073709551615.18446744073709551615",
    "1.0.0-0A.is.legal",
};

/* The invalid versions of semver.org's own test list. */
static const char *const invalid_versions[] = {
    "1",
    "1.2",
    "1.2.3-0123",
    "1.2.3-0123.0123",
    "1.1.2+.123",
    "+invalid",
    "-invalid",
    "-invalid+invalid",
    "-invalid.01",
    "alpha",
    "alpha.beta",
    "alpha.beta.1",
    "alpha.1",
    "alpha+beta",
    "alpha_beta",
    "alpha.",
    "alpha..",
    "beta",
    "1.0.0-alpha_beta",
    "-alpha.",
    "1.0.0-alpha..",
    "1.0.0-alpha..1",
    "1.0.0-alpha...1",
    "1.0.0-alpha....1",
    "1.0.0-alpha.....1",
    "1.0.0-alpha......1",
    "1.0.0-alpha.......1",
    "01.1.1",
    "1.01.1",
    "1.1.01",
    "1.2",
    "1.2.3.DEV",
    "1.2-SNAPSHOT",
    "1.2.31.2.3----RC-SNAPSHOT.12.09.1--..12+788",
    "1.2-RC-SNAPSHOT",
    "-1.0.3-gamma+b7718",
    "+justmeta",
    "9.8.7+meta+meta",
    "9.8.7-whatever+meta+meta",
    /* The list's longest, cut to fit a line: a number too large. */
    "99999999999999999999999.999999999999999999.99999999999999999----RC-SNAPSHOT.12.09.1",
    "",
    "v1.2.3",
    " 1.2.3",
    "1.2.3 ",
};

TB_TEST(core_semver, every_valid_version_of_the_specification_is_accepted)
{
    for (size_t index = 0; index < sizeof(valid_versions) / sizeof(valid_versions[0]); index++)
    {
        tb_semver version = TB_SEMVER_INIT;
        size_t at = 99;
        TB_TEST_CONTEXT("%s", valid_versions[index]);
        TB_TEST_EXPECT_UINT(tb_semver_parse(valid_versions[index], &version, &at), ==,
                            TB_SEMVER_OK);
        TB_TEST_EXPECT_UINT(at, ==, 0);
        TB_TEST_EXPECT(tb_semver_is_valid(valid_versions[index]));
    }
}

TB_TEST(core_semver, every_invalid_version_of_the_specification_is_refused)
{
    for (size_t index = 0; index < sizeof(invalid_versions) / sizeof(invalid_versions[0]); index++)
    {
        tb_semver version = TB_SEMVER_INIT;
        TB_TEST_CONTEXT("'%s'", invalid_versions[index]);
        TB_TEST_EXPECT_UINT(tb_semver_parse(invalid_versions[index], &version, NULL), !=,
                            TB_SEMVER_OK);
        TB_TEST_EXPECT(!tb_semver_is_valid(invalid_versions[index]));
        /* A refused version leaves nothing behind. */
        TB_TEST_EXPECT_UINT(version.major, ==, 0);
        TB_TEST_EXPECT_UINT(version.prerelease_length, ==, 0);
    }
}

TB_TEST(core_semver, the_parts_are_read)
{
    tb_semver version = TB_SEMVER_INIT;
    TB_TEST_REQUIRE_UINT(tb_semver_parse("1.4.0-rc.1+build.7", &version, NULL), ==, TB_SEMVER_OK);
    TB_TEST_EXPECT_UINT(version.major, ==, 1);
    TB_TEST_EXPECT_UINT(version.minor, ==, 4);
    TB_TEST_EXPECT_UINT(version.patch, ==, 0);
    TB_TEST_REQUIRE_UINT(version.prerelease_length, ==, 4);
    TB_TEST_EXPECT(tb_str_matches_at(version.prerelease, 0, "rc.1"));
    TB_TEST_REQUIRE_UINT(version.build_length, ==, 7);
    TB_TEST_EXPECT(tb_str_matches_at(version.build, 0, "build.7"));

    TB_TEST_REQUIRE_UINT(tb_semver_parse("18446744073709551615.0.0", &version, NULL), ==,
                         TB_SEMVER_OK);
    TB_TEST_EXPECT_UINT(version.major, ==, UINT64_MAX);
    TB_TEST_EXPECT_UINT(version.prerelease_length, ==, 0);
    TB_TEST_EXPECT_UINT(version.build_length, ==, 0);
}

/* Each reason a user can meet, and where it points. */
TB_TEST(core_semver, each_refusal_has_its_reason_and_place)
{
    static const struct
    {
        const char *text;
        tb_semver_result result;
        size_t at;
    } cases[] = {
        {"", TB_SEMVER_EMPTY, 0},
        {"v1.2.3", TB_SEMVER_PREFIX, 0},
        {"V1.2.3", TB_SEMVER_PREFIX, 0},
        {"1.0", TB_SEMVER_EXPECTED_DOT, 3},
        {"1", TB_SEMVER_EXPECTED_DOT, 1},
        {"1..3", TB_SEMVER_EXPECTED_NUMBER, 2},
        {"a.b.c", TB_SEMVER_EXPECTED_NUMBER, 0},
        {"01.0.0", TB_SEMVER_LEADING_ZERO, 0},
        {"1.0.00", TB_SEMVER_LEADING_ZERO, 4},
        {"18446744073709551616.0.0", TB_SEMVER_TOO_LARGE, 0},
        {"1.0.0-", TB_SEMVER_EMPTY_IDENTIFIER, 6},
        {"1.0.0-a..b", TB_SEMVER_EMPTY_IDENTIFIER, 8},
        {"1.0.0+", TB_SEMVER_EMPTY_IDENTIFIER, 6},
        {"1.0.0-01", TB_SEMVER_LEADING_ZERO, 6},
        {"1.0.0-a_b", TB_SEMVER_INVALID_CHARACTER, 7},
        {"1.0.0+a b", TB_SEMVER_INVALID_CHARACTER, 7},
        {"1.0.0 ", TB_SEMVER_TRAILING_CHARACTERS, 5},
        {"1.0.0.0", TB_SEMVER_TRAILING_CHARACTERS, 5},
        {"1.0.0+a+b", TB_SEMVER_INVALID_CHARACTER, 7},
    };

    for (size_t index = 0; index < sizeof(cases) / sizeof(cases[0]); index++)
    {
        tb_semver version = TB_SEMVER_INIT;
        size_t at = 99;
        TB_TEST_CONTEXT("'%s'", cases[index].text);
        TB_TEST_EXPECT_UINT(tb_semver_parse(cases[index].text, &version, &at), ==,
                            cases[index].result);
        TB_TEST_EXPECT_UINT(at, ==, cases[index].at);
    }
}

TB_TEST(core_semver, build_metadata_keeps_its_leading_zeros)
{
    /* Only a pre-release's numeric identifiers are numbers. */
    TB_TEST_EXPECT(tb_semver_is_valid("1.0.0+001"));
    TB_TEST_EXPECT(tb_semver_is_valid("1.0.0-0"));
    TB_TEST_EXPECT(tb_semver_is_valid("1.0.0-0a"));
}

/* Precedence, from rule 11's own example, each before the next. */
TB_TEST(core_semver, versions_are_ordered_by_precedence)
{
    static const char *const ordered[] = {
        "1.0.0-alpha", "1.0.0-alpha.1", "1.0.0-alpha.beta",
        "1.0.0-beta",  "1.0.0-beta.2",  "1.0.0-beta.11",
        "1.0.0-rc.1",  "1.0.0",         "1.0.1",
        "1.1.0",       "2.0.0",         "10.0.0",
    };
    const size_t count = sizeof(ordered) / sizeof(ordered[0]);

    for (size_t left = 0; left < count; left++)
    {
        for (size_t right = 0; right < count; right++)
        {
            tb_semver a = TB_SEMVER_INIT;
            tb_semver b = TB_SEMVER_INIT;
            TB_TEST_CONTEXT("%s against %s", ordered[left], ordered[right]);
            TB_TEST_REQUIRE_UINT(tb_semver_parse(ordered[left], &a, NULL), ==, TB_SEMVER_OK);
            TB_TEST_REQUIRE_UINT(tb_semver_parse(ordered[right], &b, NULL), ==, TB_SEMVER_OK);
            const int order = tb_semver_compare(&a, &b);
            if (left < right)
            {
                TB_TEST_EXPECT_INT(order, <, 0);
            }
            else if (left > right)
            {
                TB_TEST_EXPECT_INT(order, >, 0);
            }
            else
            {
                TB_TEST_EXPECT_INT(order, ==, 0);
            }
        }
    }
}

TB_TEST(core_semver, build_metadata_does_not_order)
{
    tb_semver a = TB_SEMVER_INIT;
    tb_semver b = TB_SEMVER_INIT;
    TB_TEST_REQUIRE_UINT(tb_semver_parse("1.0.0+a", &a, NULL), ==, TB_SEMVER_OK);
    TB_TEST_REQUIRE_UINT(tb_semver_parse("1.0.0+b", &b, NULL), ==, TB_SEMVER_OK);
    TB_TEST_EXPECT_INT(tb_semver_compare(&a, &b), ==, 0);
}

TB_TEST(core_semver, long_numeric_identifiers_order_by_value)
{
    tb_semver a = TB_SEMVER_INIT;
    tb_semver b = TB_SEMVER_INIT;
    TB_TEST_REQUIRE_UINT(tb_semver_parse("1.0.0-99999999999999999999", &a, NULL), ==, TB_SEMVER_OK);
    TB_TEST_REQUIRE_UINT(tb_semver_parse("1.0.0-100000000000000000000", &b, NULL), ==,
                         TB_SEMVER_OK);
    TB_TEST_EXPECT_INT(tb_semver_compare(&a, &b), <, 0);
}

TB_TEST(core_semver, results_have_reasons)
{
    for (int result = TB_SEMVER_OK; result <= TB_SEMVER_TRAILING_CHARACTERS; result++)
    {
        TB_TEST_EXPECT(tb_str_length(tb_semver_result_name((tb_semver_result)result)) > 0);
    }
    TB_TEST_EXPECT_STRING(tb_semver_result_name(TB_SEMVER_LEADING_ZERO), ==,
                          "a number has a leading zero");
    TB_TEST_EXPECT_STRING(tb_semver_result_name((tb_semver_result)99), ==, "unknown result");
}
