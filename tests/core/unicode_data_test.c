/* The Unicode tables are generated (tools/generate_unicode_data.py), and the
 * lookups that read them assume an order the generator promises: each
 * property's ranges sorted and apart, and the folds sorted by code point. A
 * table that broke that would make a lookup quietly wrong, so the order is
 * checked here, with characters whose properties and folds are known. */
#include "core/unicode_data.h"

#include "badger/str.h"
#include "badger/test.h"

#include <string.h>

static const tb_unicode_property *find(const char *name)
{
    return tb_unicode_property_find(name, tb_str_length(name));
}

/* Whether a property, found by name, holds a code point. */
static bool holds(const char *name, uint32_t code_point)
{
    const tb_unicode_property *const property = find(name);

    TB_TEST_REQUIRE_POINTER(property, !=, NULL);
    return tb_unicode_ranges_contain(tb_unicode_ranges + property->first_range,
                                     property->range_count, code_point);
}

TB_TEST(core_unicode_data, every_property_has_sorted_ranges_that_do_not_touch)
{
    TB_TEST_EXPECT(tb_str_length(tb_unicode_data_version) > 0);
    TB_TEST_EXPECT_UINT(tb_unicode_property_count, >, 30);
    for (size_t index = 0; index < tb_unicode_property_count; index++)
    {
        const tb_unicode_property property = tb_unicode_properties[index];

        TB_TEST_CONTEXT("property %s", property.name);
        TB_TEST_EXPECT_UINT(property.range_count, >, 0);
        TB_TEST_REQUIRE_UINT((size_t)property.first_range + property.range_count, <=,
                             tb_unicode_range_count);
        for (size_t range = 0; range < property.range_count; range++)
        {
            const tb_unicode_range current = tb_unicode_ranges[property.first_range + range];

            TB_TEST_EXPECT_UINT(current.first, <=, current.last);
            TB_TEST_EXPECT_UINT(current.last, <=, 0x10FFFF);
            if (range > 0)
            {
                /* Touching ranges would have been merged into one. */
                TB_TEST_EXPECT_UINT(tb_unicode_ranges[property.first_range + range - 1].last + 1, <,
                                    current.first);
            }
        }
    }
}

TB_TEST(core_unicode_data, the_folds_are_sorted_and_each_orbit_is_symmetric)
{
    TB_TEST_EXPECT_UINT(tb_unicode_fold_count, >, 2000);
    for (size_t index = 0; index < tb_unicode_fold_count; index++)
    {
        const tb_unicode_fold fold = tb_unicode_folds[index];

        TB_TEST_CONTEXT("fold of U+%04X", (unsigned)fold.code_point);
        if (index > 0)
        {
            TB_TEST_EXPECT_UINT(tb_unicode_folds[index - 1].code_point, <, fold.code_point);
        }
        TB_TEST_REQUIRE_UINT(fold.count, >=, 1);
        TB_TEST_REQUIRE_UINT(fold.count, <=, 3);
        /* Every other member of an orbit lists this one among its own. */
        for (size_t other = 0; other < fold.count; other++)
        {
            size_t count = 0;
            const size_t found =
                tb_unicode_folds_between(fold.others[other], fold.others[other], &count);
            bool listed = false;

            TB_TEST_REQUIRE_UINT(count, ==, 1);
            for (size_t member = 0; member < tb_unicode_folds[found].count; member++)
            {
                if (tb_unicode_folds[found].others[member] == fold.code_point)
                {
                    listed = true;
                }
            }
            TB_TEST_EXPECT(listed);
        }
    }
}

TB_TEST(core_unicode_data, known_characters_have_their_known_properties_and_folds)
{
    size_t count = 0;

    TB_TEST_EXPECT(holds("L", 'a'));
    TB_TEST_EXPECT(holds("Lu", 0xC9));
    TB_TEST_EXPECT(!holds("Lu", 0xE9));
    TB_TEST_EXPECT(holds("Nd", 0x661));
    TB_TEST_EXPECT(holds("Nl", 0x2162));
    TB_TEST_EXPECT(holds("P", 0x3002));
    TB_TEST_EXPECT(holds("Greek", 0x3B1));
    TB_TEST_EXPECT(holds("Han", 0x6F22));
    TB_TEST_EXPECT(holds("Latin", 'z'));
    TB_TEST_EXPECT(holds("Common", '1'));
    TB_TEST_EXPECT(holds("White_Space", 0xA0));
    TB_TEST_EXPECT(holds("L", 0x1D400));
    TB_TEST_EXPECT(!holds("L", 0x1F9A1));

    const size_t kelvin = tb_unicode_folds_between('K', 'K', &count);
    TB_TEST_REQUIRE_UINT(count, ==, 1);
    TB_TEST_EXPECT_UINT(tb_unicode_folds[kelvin].count, ==, 2);
    TB_TEST_EXPECT_HEX(tb_unicode_folds[kelvin].others[0], ==, 'k');
    TB_TEST_EXPECT_HEX(tb_unicode_folds[kelvin].others[1], ==, 0x212A);
    (void)tb_unicode_folds_between('0', '9', &count);
    TB_TEST_EXPECT_UINT(count, ==, 0);
    (void)tb_unicode_folds_between('A', 'Z', &count);
    TB_TEST_EXPECT_UINT(count, ==, 26);
}

TB_TEST(core_unicode_data, property_names_are_matched_loosely_as_unicode_says)
{
    TB_TEST_EXPECT_POINTER(find("greek"), ==, find("Greek"));
    TB_TEST_EXPECT_POINTER(find("Is Greek"), ==, find("Greek"));
    TB_TEST_EXPECT_POINTER(find("isgreek"), ==, find("Greek"));
    TB_TEST_EXPECT_POINTER(find("decimal-number"), ==, find("Nd"));
    TB_TEST_EXPECT_POINTER(find("Uppercase_Letter"), ==, find("Lu"));
    TB_TEST_EXPECT_POINTER(find("Klingon"), ==, NULL);
    TB_TEST_EXPECT_POINTER(find(""), ==, NULL);
    TB_TEST_EXPECT_POINTER(find("Is"), ==, NULL);
}
