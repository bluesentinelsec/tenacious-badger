/* The lookups over the Unicode tables of unicode_data.c. */
#include "unicode_data.h"

#include "badger/assert.h"

/* A byte of a property's name, as loose matching compares it: lower case,
 * or 0 for a byte loose matching ignores. */
static char tb_unicode_loose_byte(char byte)
{
    if (byte == ' ' || byte == '_' || byte == '-')
    {
        return 0;
    }
    if (byte >= 'A' && byte <= 'Z')
    {
        return (char)(byte - 'A' + 'a');
    }
    return byte;
}

/* Whether `name`, of `length` bytes, and the terminated `candidate` are the
 * same name, loosely. */
static bool tb_unicode_loose_equal(const char *name, size_t length, const char *candidate)
{
    size_t index = 0;
    size_t candidate_index = 0;

    for (;;)
    {
        while (index < length && tb_unicode_loose_byte(name[index]) == 0)
        {
            index++;
        }
        while (candidate[candidate_index] != '\0' &&
               tb_unicode_loose_byte(candidate[candidate_index]) == 0)
        {
            candidate_index++;
        }
        const bool name_ended = index == length;
        const bool candidate_ended = candidate[candidate_index] == '\0';
        if (name_ended || candidate_ended)
        {
            return name_ended && candidate_ended;
        }
        if (tb_unicode_loose_byte(name[index]) != tb_unicode_loose_byte(candidate[candidate_index]))
        {
            return false;
        }
        index++;
        candidate_index++;
    }
}

static const tb_unicode_property *tb_unicode_property_find_exactly(const char *name, size_t length)
{
    for (size_t index = 0; index < tb_unicode_property_count; index++)
    {
        const tb_unicode_property *const property = &tb_unicode_properties[index];

        if (tb_unicode_loose_equal(name, length, property->name) ||
            tb_unicode_loose_equal(name, length, property->long_name))
        {
            return property;
        }
    }
    return NULL;
}

const tb_unicode_property *tb_unicode_property_find(const char *name, size_t length)
{
    const tb_unicode_property *property = NULL;

    TB_ASSERT(name != NULL || length == 0);
    property = tb_unicode_property_find_exactly(name, length);
    if (property != NULL)
    {
        return property;
    }
    /* "IsLatin", "is_letter" and " is greek" are Latin, Letter and Greek:
     * the "is" is found past what loose matching ignores. */
    size_t start = 0;
    while (start < length && tb_unicode_loose_byte(name[start]) == '\0')
    {
        start++;
    }
    if (length - start > 2 && tb_unicode_loose_byte(name[start]) == 'i' &&
        tb_unicode_loose_byte(name[start + 1]) == 's')
    {
        property = tb_unicode_property_find_exactly(name + start + 2, length - start - 2);
    }
    return property;
}

bool tb_unicode_ranges_contain(const tb_unicode_range *ranges, size_t count, uint32_t code_point)
{
    size_t low = 0;
    size_t high = count;

    TB_ASSERT(ranges != NULL || count == 0);
    while (low < high)
    {
        const size_t middle = low + (high - low) / 2;

        if (code_point < ranges[middle].first)
        {
            high = middle;
        }
        else if (code_point > ranges[middle].last)
        {
            low = middle + 1;
        }
        else
        {
            return true;
        }
    }
    return false;
}

size_t tb_unicode_folds_between(uint32_t first, uint32_t last, size_t *count)
{
    size_t low = 0;
    size_t high = tb_unicode_fold_count;
    size_t end = 0;

    TB_ASSERT(count != NULL);
    /* The first entry at or after `first`. */
    while (low < high)
    {
        const size_t middle = low + (high - low) / 2;

        if (tb_unicode_folds[middle].code_point < first)
        {
            low = middle + 1;
        }
        else
        {
            high = middle;
        }
    }
    end = low;
    while (end < tb_unicode_fold_count && tb_unicode_folds[end].code_point <= last)
    {
        end++;
    }
    *count = end - low;
    return low;
}
