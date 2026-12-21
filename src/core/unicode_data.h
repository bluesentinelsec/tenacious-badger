/* Unicode properties and simple case folding, as tables generated from the
 * Unicode Character Database by tools/generate_unicode_data.py, and the
 * lookups over them. Private to the engine: regular expressions use them for
 * \p{...}, for \d, \w and \s over Unicode, and for matching without regard to
 * case; the edit buffer and completion use them for words and for matching
 * without regard to case. Decision 0039 says which properties there are.
 *
 * Threading: thread-safe; the tables are constants. */
#ifndef TB_CORE_UNICODE_DATA_H
#define TB_CORE_UNICODE_DATA_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* The code points from `first` to `last`, both included. */
typedef struct tb_unicode_range
{
    uint32_t first;
    uint32_t last;
} tb_unicode_range;

/* What a property is: a general category, a script, or a binary property. */
typedef enum tb_unicode_property_kind
{
    TB_UNICODE_CATEGORY,
    TB_UNICODE_SCRIPT,
    TB_UNICODE_BINARY
} tb_unicode_property_kind;

/* A property: its names, and its ranges in tb_unicode_ranges, sorted and
 * apart, from `first_range`. */
typedef struct tb_unicode_property
{
    const char *name;      /* "L", "Latin", "White_Space" */
    const char *long_name; /* "Letter", "Latin", "White_Space" */
    tb_unicode_property_kind kind;
    size_t first_range;
    size_t range_count;
} tb_unicode_property;

/* A code point whose simple case fold others share, and those others: "k"
 * has "K" and KELVIN SIGN. Sorted by `code_point`. */
typedef struct tb_unicode_fold
{
    uint32_t code_point;
    uint32_t count;
    uint32_t others[3];
} tb_unicode_fold;

extern const char tb_unicode_data_version[];
extern const tb_unicode_range tb_unicode_ranges[];
extern const size_t tb_unicode_range_count;
extern const tb_unicode_property tb_unicode_properties[];
extern const size_t tb_unicode_property_count;
extern const tb_unicode_fold tb_unicode_folds[];
extern const size_t tb_unicode_fold_count;

/* The property of a name, or NULL. Names are matched as Unicode's loose
 * matching has them (UAX #44, LM3): case, spaces, '_' and '-' are ignored,
 * and an "Is" before the name is allowed. "Letter", "l" and "is_letter" all
 * name L. */
const tb_unicode_property *tb_unicode_property_find(const char *name, size_t length);

/* Whether a code point is in ranges sorted and apart. */
bool tb_unicode_ranges_contain(const tb_unicode_range *ranges, size_t count, uint32_t code_point);

/* The fold entries for the code points from `first` to `last`: the index of
 * the first, and through `count` how many. */
size_t tb_unicode_folds_between(uint32_t first, uint32_t last, size_t *count);

/* A code point's simple case fold, as a key: the smallest code point of its
 * orbit, so that two code points fold to the same key exactly when Unicode's
 * simple case folding makes them match. "K", "k" and KELVIN SIGN fold to
 * "K". A code point with no fold is its own key. */
uint32_t tb_unicode_fold_key(uint32_t code_point);

/* Whether a code point is of a word, as Unicode's \w has it (UTS #18): a
 * letter, a mark, a number, or connector punctuation such as '_'. */
bool tb_unicode_is_word(uint32_t code_point);

#endif
