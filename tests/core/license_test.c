/* Licenses by SPDX identifier: those known, expressions of them, the
 * escape for any other, and the suggestions a user gets for a near miss,
 * as docs/badger-new.md shows them. */
#include "badger/license.h"

#include "badger/assert.h"
#include "badger/str.h"

#include "tb_test.h"

TB_TEST(core_license, known_identifiers_and_expressions_are_accepted)
{
    static const char *const accepted[] = {
        "MIT",
        "Apache-2.0",
        "GPL-3.0-or-later",
        "BSD-3-Clause",
        "0BSD",
        "Unlicense",
        "proprietary",
        "MIT OR Apache-2.0",
        "MIT AND Zlib",
        "MIT OR Apache-2.0 OR BSL-1.0",
        "LicenseRef-My-License.1",
    };

    for (size_t index = 0; index < sizeof(accepted) / sizeof(accepted[0]); index++)
    {
        TB_TEST_CONTEXT("'%s'", accepted[index]);
        TB_TEST_EXPECT_UINT(tb_license_check(accepted[index]), ==, TB_LICENSE_OK);
    }
}

TB_TEST(core_license, others_are_refused_with_a_reason)
{
    static const struct
    {
        const char *license;
        tb_license_result result;
    } cases[] = {
        {"", TB_LICENSE_EMPTY},
        {"GPL", TB_LICENSE_UNKNOWN},
        {"mit", TB_LICENSE_UNKNOWN},
        {"Proprietary", TB_LICENSE_UNKNOWN},
        {"MIT-2", TB_LICENSE_UNKNOWN},
        {"LicenseRef-", TB_LICENSE_UNKNOWN},
        {"LicenseRef-a b", TB_LICENSE_EXPRESSION},
        {"LicenseRef-a_b", TB_LICENSE_UNKNOWN},
        {"MIT OR", TB_LICENSE_EXPRESSION},
        {"OR MIT", TB_LICENSE_EXPRESSION},
        {"MIT Apache-2.0", TB_LICENSE_EXPRESSION},
        {"MIT  OR Zlib", TB_LICENSE_EXPRESSION},
        {"MIT ", TB_LICENSE_EXPRESSION},
        {" MIT", TB_LICENSE_EXPRESSION},
        {"MIT or Zlib", TB_LICENSE_EXPRESSION},
        {"MIT OR Nonsense", TB_LICENSE_UNKNOWN},
    };

    for (size_t index = 0; index < sizeof(cases) / sizeof(cases[0]); index++)
    {
        TB_TEST_CONTEXT("'%s'", cases[index].license);
        TB_TEST_EXPECT_UINT(tb_license_check(cases[index].license), ==, cases[index].result);
    }
}

TB_TEST(core_license, a_family_suggests_its_newest_version)
{
    const char *suggestions[TB_LICENSE_SUGGESTION_LIMIT] = {NULL};

    TB_TEST_REQUIRE_UINT(tb_license_suggest("GPL", suggestions, TB_LICENSE_SUGGESTION_LIMIT), ==,
                         2);
    TB_TEST_EXPECT_STRING(suggestions[0], ==, "GPL-3.0-only");
    TB_TEST_EXPECT_STRING(suggestions[1], ==, "GPL-3.0-or-later");
    TB_TEST_REQUIRE_UINT(tb_license_suggest("lgpl", suggestions, TB_LICENSE_SUGGESTION_LIMIT), ==,
                         2);
    TB_TEST_EXPECT_STRING(suggestions[0], ==, "LGPL-3.0-only");
    TB_TEST_REQUIRE_UINT(tb_license_suggest("Apache", suggestions, TB_LICENSE_SUGGESTION_LIMIT), ==,
                         1);
    TB_TEST_EXPECT_STRING(suggestions[0], ==, "Apache-2.0");
    TB_TEST_REQUIRE_UINT(tb_license_suggest("MPL", suggestions, TB_LICENSE_SUGGESTION_LIMIT), ==,
                         2);
    TB_TEST_EXPECT_STRING(suggestions[0], ==, "MPL-2.0");
}

TB_TEST(core_license, a_near_spelling_suggests_the_identifier)
{
    const char *suggestions[TB_LICENSE_SUGGESTION_LIMIT] = {NULL};

    TB_TEST_REQUIRE_UINT(tb_license_suggest("mit", suggestions, TB_LICENSE_SUGGESTION_LIMIT), ==,
                         1);
    TB_TEST_EXPECT_STRING(suggestions[0], ==, "MIT");
    TB_TEST_REQUIRE_UINT(tb_license_suggest("Apache2.0", suggestions, TB_LICENSE_SUGGESTION_LIMIT),
                         ==, 1);
    TB_TEST_EXPECT_STRING(suggestions[0], ==, "Apache-2.0");
    TB_TEST_REQUIRE_UINT(tb_license_suggest("zlib", suggestions, TB_LICENSE_SUGGESTION_LIMIT), ==,
                         1);
    TB_TEST_EXPECT_STRING(suggestions[0], ==, "Zlib");
    TB_TEST_EXPECT_UINT(tb_license_suggest("Nonsense", suggestions, TB_LICENSE_SUGGESTION_LIMIT),
                        ==, 0);
    TB_TEST_EXPECT_UINT(tb_license_suggest("", suggestions, TB_LICENSE_SUGGESTION_LIMIT), ==, 0);
    TB_TEST_EXPECT_UINT(tb_license_suggest("GPL", suggestions, 0), ==, 0);
    TB_TEST_EXPECT_UINT(tb_license_suggest("GPL", suggestions, 1), ==, 1);
}

TB_TEST(core_license, the_list_is_in_spdx_spelling)
{
    TB_TEST_REQUIRE_UINT(tb_license_count(), >, 50);
    for (size_t index = 0; index < tb_license_count(); index++)
    {
        TB_TEST_CONTEXT("%s", tb_license_at(index));
        TB_TEST_EXPECT_UINT(tb_license_check(tb_license_at(index)), ==, TB_LICENSE_OK);
    }
}

TB_TEST(core_license, results_have_reasons)
{
    TB_TEST_EXPECT_STRING(tb_license_result_name(TB_LICENSE_UNKNOWN), ==,
                          "is not an SPDX license identifier");
    TB_TEST_EXPECT_STRING(tb_license_result_name(TB_LICENSE_OK), ==, "a license");
    TB_TEST_EXPECT_STRING(tb_license_result_name(TB_LICENSE_EMPTY), ==, "no license given");
    TB_TEST_EXPECT(tb_str_length(tb_license_result_name(TB_LICENSE_EXPRESSION)) > 0);
    TB_TEST_EXPECT_STRING(tb_license_result_name((tb_license_result)99), ==, "unknown result");
}

static void check_no_license(void *context)
{
    (void)tb_license_check(context);
}

/* The license's length was taken before the assertion that there is a
 * license, so the failure named a string of the string functions and not
 * the argument of tb_license_check(). */
TB_TEST(core_license, a_missing_license_is_caught_as_the_license)
{
    if (!tb_assert_library_enabled())
    {
        TB_TEST_SKIP("the engine was built without assertions");
    }
    TB_TEST_EXPECT_TRAP(check_no_license, NULL, "license != NULL");
}
