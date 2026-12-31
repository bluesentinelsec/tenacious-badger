#include "badger/text.h"

#include "badger/assert.h"
#include "badger/fmt.h"
#include "badger/size.h"
#include "badger/str.h"
#include "bytes.h"
#include "memory_internal.h"

#include <limits.h>
#include <string.h>

/* Text is bytes, so it needs no alignment. */
#define TB_TEXT_ALIGNMENT ((size_t)1)

/* A text is well formed when it has bytes wherever it has length. */
static bool tb_text_is_valid(tb_text text)
{
    return text.bytes != NULL || text.length == 0;
}

/* Checks a range against a text and returns the index it really ends at,
 * which is the length of the text when the caller passed TB_TEXT_END. */
static size_t tb_text_range_end(tb_text text, size_t begin, size_t end)
{
    TB_ASSERT_MSG(tb_text_is_valid(text), "a text with a length must have bytes");
    if (end == TB_TEXT_END)
    {
        end = text.length;
    }
    TB_ASSERT_MSG(begin <= end && end <= text.length,
                  "the range must be in order and within the text");
    return end;
}

/* Copies bytes when there are any. The C library must not be given a null
 * pointer, which an empty text may have, even to copy nothing. */
static void tb_text_copy_bytes(char *destination, const char *source, size_t length)
{
    if (length > 0)
    {
        memcpy(destination, source, length);
    }
}

/* ---------------------------------------------------------------------------
 * Making texts that borrow their bytes.
 * ------------------------------------------------------------------------- */

tb_text tb_text_make(const char *bytes, size_t length)
{
    const tb_text text = {.length = length, .bytes = bytes};

    TB_ASSERT_MSG(tb_text_is_valid(text), "a text with a length must have bytes");
    return text;
}

tb_text tb_text_from_cstr(const char *string)
{
    TB_ASSERT(string != NULL);
    return tb_text_make(string, tb_str_length(string));
}

tb_text tb_text_sub(tb_text text, size_t begin, size_t end)
{
    tb_text part = {0};

    end = tb_text_range_end(text, begin, end);
    part.length = end - begin;
    /* The empty text may have no bytes to point into. */
    if (text.bytes != NULL)
    {
        part.bytes = text.bytes + begin;
    }
    return part;
}

tb_text tb_text_trim(tb_text text, tb_text set)
{
    tb_byte_set members = {0};
    size_t leading = {0};
    size_t trailing = {0};

    TB_ASSERT_MSG(tb_text_is_valid(text), "a text with a length must have bytes");
    TB_ASSERT_MSG(tb_text_is_valid(set), "a text with a length must have bytes");
    /* The set is built once for both ends. */
    tb_byte_set_add(&members, set.bytes, set.length);
    leading = tb_bytes_span(text.bytes, 0, text.length, &members);
    trailing = tb_bytes_rspan(text.bytes, leading, text.length, &members);
    return tb_text_sub(text, leading, text.length - trailing);
}

/* ---------------------------------------------------------------------------
 * Comparing.
 * ------------------------------------------------------------------------- */

int tb_text_compare(tb_text left, tb_text right)
{
    TB_ASSERT_MSG(tb_text_is_valid(left), "a text with a length must have bytes");
    TB_ASSERT_MSG(tb_text_is_valid(right), "a text with a length must have bytes");
    return tb_bytes_compare(left.bytes, left.length, right.bytes, right.length);
}

bool tb_text_equal(tb_text left, tb_text right)
{
    return left.length == right.length && tb_text_compare(left, right) == 0;
}

bool tb_text_matches_at(tb_text text, size_t position, tb_text pattern)
{
    TB_ASSERT_MSG(tb_text_is_valid(text), "a text with a length must have bytes");
    TB_ASSERT_MSG(tb_text_is_valid(pattern), "a text with a length must have bytes");
    TB_ASSERT_MSG(position <= text.length, "the position must be within the text");
    if (pattern.length > text.length - position)
    {
        return false;
    }
    if (pattern.length == 0)
    {
        return true;
    }
    return memcmp(text.bytes + position, pattern.bytes, pattern.length) == 0;
}

bool tb_text_starts_with(tb_text text, tb_text prefix)
{
    return tb_text_matches_at(text, 0, prefix);
}

bool tb_text_ends_with(tb_text text, tb_text suffix)
{
    TB_ASSERT_MSG(tb_text_is_valid(text), "a text with a length must have bytes");
    if (suffix.length > text.length)
    {
        return false;
    }
    return tb_text_matches_at(text, text.length - suffix.length, suffix);
}

/* Eight bytes at a time: a word of a text, read with memcpy so that the
 * bytes need no alignment. */
#define TB_TEXT_WORD_BYTES ((size_t)8)
/* The same byte in each of a word's eight. */
#define TB_TEXT_EACH_BYTE(value) ((uint64_t)0x0101010101010101u * (uint64_t)(value))
/* The bit that tells an ASCII letter's cases apart. */
#define TB_TEXT_CASE_BIT 0x20u

/* The byte as a small ASCII letter if it is a capital one, else itself. */
static unsigned char tb_text_fold_byte(unsigned char byte)
{
    if (byte >= 'A' && byte <= 'Z')
    {
        return (unsigned char)(byte | TB_TEXT_CASE_BIT);
    }
    return byte;
}

/* The bytes of a word that are ASCII letters from `first` to `last`, as the
 * case bit of each. Adding to the low seven bits of a byte carries into its
 * high bit exactly when the byte reaches a bound, and no carry crosses into
 * the next byte; a byte whose own high bit is set is no letter. */
static uint64_t tb_text_letters_of_word(uint64_t word, unsigned char first, unsigned char last)
{
    const uint64_t low_seven = word & TB_TEXT_EACH_BYTE(0x7F);
    const uint64_t from_first = low_seven + TB_TEXT_EACH_BYTE(0x80 - first);
    const uint64_t past_last = low_seven + TB_TEXT_EACH_BYTE(0x80 - last - 1);
    const uint64_t letters = from_first & ~past_last & ~word & TB_TEXT_EACH_BYTE(0x80);

    return letters >> 2;
}

/* A word with its capital ASCII letters made small. */
static uint64_t tb_text_fold_word(uint64_t word)
{
    return word | tb_text_letters_of_word(word, 'A', 'Z');
}

int tb_text_compare_ascii_case(tb_text left, tb_text right)
{
    const size_t shorter = left.length < right.length ? left.length : right.length;
    size_t index = 0;

    TB_ASSERT_MSG(tb_text_is_valid(left), "a text with a length must have bytes");
    TB_ASSERT_MSG(tb_text_is_valid(right), "a text with a length must have bytes");
    /* Whole words that are equal once folded are passed at once; the bytes
     * of the first word that differs are compared one at a time below. */
    while (shorter - index >= TB_TEXT_WORD_BYTES)
    {
        uint64_t left_word = {0};
        uint64_t right_word = {0};

        memcpy(&left_word, left.bytes + index, TB_TEXT_WORD_BYTES);
        memcpy(&right_word, right.bytes + index, TB_TEXT_WORD_BYTES);
        if (tb_text_fold_word(left_word) != tb_text_fold_word(right_word))
        {
            break;
        }
        index += TB_TEXT_WORD_BYTES;
    }
    for (; index < shorter; index++)
    {
        const unsigned char left_byte = tb_text_fold_byte((unsigned char)left.bytes[index]);
        const unsigned char right_byte = tb_text_fold_byte((unsigned char)right.bytes[index]);

        if (left_byte != right_byte)
        {
            return left_byte < right_byte ? -1 : 1;
        }
    }
    if (left.length == right.length)
    {
        return 0;
    }
    return left.length < right.length ? -1 : 1;
}

bool tb_text_equal_ascii_case(tb_text left, tb_text right)
{
    return left.length == right.length && tb_text_compare_ascii_case(left, right) == 0;
}

/* ---------------------------------------------------------------------------
 * Searching.
 * ------------------------------------------------------------------------- */

size_t tb_text_find_char(tb_text text, size_t begin, size_t end, char character)
{
    end = tb_text_range_end(text, begin, end);
    return tb_bytes_find_byte(text.bytes, begin, end, character);
}

size_t tb_text_rfind_char(tb_text text, size_t begin, size_t end, char character)
{
    end = tb_text_range_end(text, begin, end);
    return tb_bytes_rfind_byte(text.bytes, begin, end, character);
}

size_t tb_text_find_any(tb_text text, size_t begin, size_t end, tb_text set)
{
    tb_byte_set members = {0};

    TB_ASSERT_MSG(tb_text_is_valid(set), "a text with a length must have bytes");
    end = tb_text_range_end(text, begin, end);
    tb_byte_set_add(&members, set.bytes, set.length);
    return tb_bytes_find_any(text.bytes, begin, end, &members);
}

size_t tb_text_rfind_any(tb_text text, size_t begin, size_t end, tb_text set)
{
    tb_byte_set members = {0};

    TB_ASSERT_MSG(tb_text_is_valid(set), "a text with a length must have bytes");
    end = tb_text_range_end(text, begin, end);
    tb_byte_set_add(&members, set.bytes, set.length);
    return tb_bytes_rfind_any(text.bytes, begin, end, &members);
}

size_t tb_text_find(tb_text text, size_t begin, size_t end, tb_text pattern)
{
    TB_ASSERT_MSG(tb_text_is_valid(pattern), "a text with a length must have bytes");
    end = tb_text_range_end(text, begin, end);
    return tb_bytes_find(text.bytes, begin, end, pattern.bytes, pattern.length);
}

size_t tb_text_rfind(tb_text text, size_t begin, size_t end, tb_text pattern)
{
    TB_ASSERT_MSG(tb_text_is_valid(pattern), "a text with a length must have bytes");
    end = tb_text_range_end(text, begin, end);
    return tb_bytes_rfind(text.bytes, begin, end, pattern.bytes, pattern.length);
}

size_t tb_text_span(tb_text text, size_t begin, size_t end, tb_text set)
{
    tb_byte_set members = {0};

    TB_ASSERT_MSG(tb_text_is_valid(set), "a text with a length must have bytes");
    end = tb_text_range_end(text, begin, end);
    tb_byte_set_add(&members, set.bytes, set.length);
    return tb_bytes_span(text.bytes, begin, end, &members);
}

size_t tb_text_rspan(tb_text text, size_t begin, size_t end, tb_text set)
{
    tb_byte_set members = {0};

    TB_ASSERT_MSG(tb_text_is_valid(set), "a text with a length must have bytes");
    end = tb_text_range_end(text, begin, end);
    tb_byte_set_add(&members, set.bytes, set.length);
    return tb_bytes_rspan(text.bytes, begin, end, &members);
}

/* ---------------------------------------------------------------------------
 * Taking a text apart at a separator.
 * ------------------------------------------------------------------------- */

bool tb_text_cut(tb_text text, tb_text separator, tb_text *before, tb_text *after)
{
    size_t found = {0};

    TB_ASSERT(before != NULL);
    TB_ASSERT(after != NULL);
    found = tb_text_find(text, 0, TB_TEXT_END, separator);
    if (found == TB_TEXT_NOT_FOUND)
    {
        *before = text;
        *after = tb_text_sub(text, text.length, TB_TEXT_END);
        return false;
    }
    *before = tb_text_sub(text, 0, found);
    *after = tb_text_sub(text, found + separator.length, TB_TEXT_END);
    return true;
}

tb_text_splitter tb_text_split(tb_text text, tb_text separator)
{
    tb_text_splitter splitter = TB_ZERO;

    TB_ASSERT_MSG(tb_text_is_valid(text), "a text with a length must have bytes");
    TB_ASSERT_MSG(tb_text_is_valid(separator), "a text with a length must have bytes");
    TB_ASSERT_MSG(separator.length > 0, "a text cannot be split at the empty separator");
    splitter.rest = text;
    splitter.separator = separator;
    return splitter;
}

bool tb_text_split_next(tb_text_splitter *splitter, tb_text *part)
{
    tb_text before = {0};
    tb_text after = {0};

    TB_ASSERT(splitter != NULL);
    TB_ASSERT(part != NULL);
    if (splitter->finished)
    {
        return false;
    }
    if (tb_text_cut(splitter->rest, splitter->separator, &before, &after))
    {
        *part = before;
        splitter->rest = after;
        return true;
    }
    *part = splitter->rest;
    splitter->rest = after;
    splitter->finished = true;
    return true;
}

/* ---------------------------------------------------------------------------
 * Making texts with bytes of their own.
 * ------------------------------------------------------------------------- */

/* Allocates the bytes of a text of a length, uninitialized. An empty text
 * allocates nothing. */
static char *tb_text_new_bytes(const tb_allocator *allocator, size_t length)
{
    if (length == 0)
    {
        return NULL;
    }
    return (char *)tb_allocator_alloc(allocator, length, TB_TEXT_ALIGNMENT);
}

tb_text tb_text_join(const tb_allocator *allocator, const tb_text *texts, size_t count,
                     tb_text separator)
{
    char *bytes = NULL;
    char *position = NULL;
    size_t length = {0};

    TB_ASSERT(texts != NULL || count == 0);
    TB_ASSERT_MSG(tb_text_is_valid(separator), "a text with a length must have bytes");
    for (size_t index = 0; index < count; index++)
    {
        TB_ASSERT_MSG(tb_text_is_valid(texts[index]), "a text with a length must have bytes");
        if (!tb_size_add(length, texts[index].length, &length))
        {
            tb_memory_fail(1, SIZE_MAX, TB_TEXT_ALIGNMENT);
        }
        if (index == 0)
        {
            continue;
        }
        if (!tb_size_add(length, separator.length, &length))
        {
            tb_memory_fail(1, SIZE_MAX, TB_TEXT_ALIGNMENT);
        }
    }
    if (length == 0)
    {
        /* Nothing to copy, and no bytes to copy it to. */
        return tb_text_make(NULL, 0);
    }
    bytes = tb_text_new_bytes(allocator, length);
    position = bytes;
    for (size_t index = 0; index < count; index++)
    {
        if (index > 0)
        {
            tb_text_copy_bytes(position, separator.bytes, separator.length);
            position += separator.length;
        }
        tb_text_copy_bytes(position, texts[index].bytes, texts[index].length);
        position += texts[index].length;
    }
    return tb_text_make(bytes, length);
}

tb_text tb_text_copy(const tb_allocator *allocator, tb_text text)
{
    return tb_text_join(allocator, &text, 1, tb_text_make(NULL, 0));
}

tb_text tb_text_cat(const tb_allocator *allocator, tb_text left, tb_text right)
{
    const tb_text texts[] = {left, right};

    return tb_text_join(allocator, texts, 2, tb_text_make(NULL, 0));
}

char *tb_text_to_cstr(const tb_allocator *allocator, tb_text text)
{
    char *string = NULL;
    size_t size = {0};

    TB_ASSERT_MSG(tb_text_is_valid(text), "a text with a length must have bytes");
    if (!tb_size_add(text.length, 1, &size))
    {
        tb_memory_fail(1, text.length, TB_TEXT_ALIGNMENT);
    }
    string = (char *)tb_allocator_alloc(allocator, size, TB_TEXT_ALIGNMENT);
    tb_text_copy_bytes(string, text.bytes, text.length);
    string[text.length] = '\0';
    return string;
}

tb_text tb_text_repeat(const tb_allocator *allocator, tb_text text, size_t count)
{
    char *bytes = NULL;
    size_t length = {0};

    TB_ASSERT_MSG(tb_text_is_valid(text), "a text with a length must have bytes");
    if (!tb_size_multiply(text.length, count, &length))
    {
        tb_memory_fail(count, text.length, TB_TEXT_ALIGNMENT);
    }
    /* An empty result has no bytes: no offset is taken from their NULL. */
    if (length == 0)
    {
        return tb_text_make(NULL, 0);
    }
    bytes = tb_text_new_bytes(allocator, length);
    for (size_t copy = 0; copy < count; copy++)
    {
        tb_text_copy_bytes(bytes + copy * text.length, text.bytes, text.length);
    }
    return tb_text_make(bytes, length);
}

tb_text tb_text_reverse(const tb_allocator *allocator, tb_text text)
{
    char *bytes = NULL;

    TB_ASSERT_MSG(tb_text_is_valid(text), "a text with a length must have bytes");
    bytes = tb_text_new_bytes(allocator, text.length);
    for (size_t index = 0; index < text.length; index++)
    {
        bytes[index] = text.bytes[text.length - 1 - index];
    }
    return tb_text_make(bytes, text.length);
}

tb_text tb_text_map(const tb_allocator *allocator, tb_text text, tb_text from, tb_text to)
{
    /* What each byte value becomes; a byte that is not in `from` stays. */
    unsigned char mapped[UCHAR_MAX + 1] = {0};
    char *bytes = NULL;

    TB_ASSERT_MSG(tb_text_is_valid(text), "a text with a length must have bytes");
    TB_ASSERT_MSG(tb_text_is_valid(from), "a text with a length must have bytes");
    TB_ASSERT_MSG(tb_text_is_valid(to), "a text with a length must have bytes");
    TB_ASSERT_MSG(from.length == to.length, "from and to must have the same length");
    for (size_t value = 0; value <= UCHAR_MAX; value++)
    {
        mapped[value] = (unsigned char)value;
    }
    for (size_t index = 0; index < from.length; index++)
    {
        mapped[(unsigned char)from.bytes[index]] = (unsigned char)to.bytes[index];
    }
    bytes = tb_text_new_bytes(allocator, text.length);
    for (size_t index = 0; index < text.length; index++)
    {
        bytes[index] = (char)mapped[(unsigned char)text.bytes[index]];
    }
    return tb_text_make(bytes, text.length);
}

/* Counts the occurrences tb_text_replace() replaces, at most `limit`. */
static size_t tb_text_count_occurrences(tb_text text, tb_text pattern, size_t limit)
{
    size_t count = {0};
    size_t position = {0};

    while (count < limit)
    {
        const size_t found = tb_text_find(text, position, TB_TEXT_END, pattern);

        if (found == TB_TEXT_NOT_FOUND)
        {
            break;
        }
        count++;
        position = found + pattern.length;
    }
    return count;
}

tb_text tb_text_replace(const tb_allocator *allocator, tb_text text, tb_text pattern,
                        tb_text replacement, size_t limit)
{
    size_t count = {0};
    size_t removed = {0};
    size_t added = {0};
    size_t length = {0};
    size_t read = {0};
    size_t written = {0};
    char *bytes = NULL;

    TB_ASSERT_MSG(tb_text_is_valid(text), "a text with a length must have bytes");
    TB_ASSERT_MSG(tb_text_is_valid(pattern), "a text with a length must have bytes");
    TB_ASSERT_MSG(tb_text_is_valid(replacement), "a text with a length must have bytes");
    TB_ASSERT_MSG(pattern.length > 0, "the empty pattern cannot be replaced");
    count = tb_text_count_occurrences(text, pattern, limit);
    /* Each occurrence lies inside the text, so what is removed is at most its
     * length; what is added may overflow. */
    removed = count * pattern.length;
    if (!tb_size_multiply(count, replacement.length, &added) ||
        !tb_size_add(text.length - removed, added, &length))
    {
        tb_memory_fail(1, SIZE_MAX, TB_TEXT_ALIGNMENT);
    }
    if (length == 0)
    {
        return tb_text_make(NULL, 0);
    }
    bytes = tb_text_new_bytes(allocator, length);
    for (size_t replaced = 0; replaced < count; replaced++)
    {
        const size_t found = tb_text_find(text, read, TB_TEXT_END, pattern);

        tb_text_copy_bytes(bytes + written, text.bytes + read, found - read);
        written += found - read;
        tb_text_copy_bytes(bytes + written, replacement.bytes, replacement.length);
        written += replacement.length;
        read = found + pattern.length;
    }
    tb_text_copy_bytes(bytes + written, text.bytes + read, text.length - read);
    return tb_text_make(bytes, length);
}

/* Makes a copy of a text with each ASCII letter from `first` to `last` given
 * the other case, a word at a time. */
static tb_text tb_text_change_case(const tb_allocator *allocator, tb_text text, unsigned char first,
                                   unsigned char last)
{
    char *bytes = NULL;
    size_t index = 0;

    TB_ASSERT_MSG(tb_text_is_valid(text), "a text with a length must have bytes");
    bytes = tb_text_new_bytes(allocator, text.length);
    while (text.length - index >= TB_TEXT_WORD_BYTES)
    {
        uint64_t word = {0};

        memcpy(&word, text.bytes + index, TB_TEXT_WORD_BYTES);
        /* The two cases of an ASCII letter differ in one bit. */
        word ^= tb_text_letters_of_word(word, first, last);
        memcpy(bytes + index, &word, TB_TEXT_WORD_BYTES);
        index += TB_TEXT_WORD_BYTES;
    }
    for (; index < text.length; index++)
    {
        const unsigned char byte = (unsigned char)text.bytes[index];
        const bool is_letter = byte >= first && byte <= last;

        bytes[index] = (char)(is_letter ? byte ^ TB_TEXT_CASE_BIT : byte);
    }
    return tb_text_make(bytes, text.length);
}

tb_text tb_text_lower(const tb_allocator *allocator, tb_text text)
{
    return tb_text_change_case(allocator, text, 'A', 'Z');
}

tb_text tb_text_upper(const tb_allocator *allocator, tb_text text)
{
    return tb_text_change_case(allocator, text, 'a', 'z');
}

void tb_text_free(const tb_allocator *allocator, tb_text text)
{
    /* The bytes were handed out as constant, because nobody may change a
     * text. Their owner gives them back as the plain memory they are. */
    void *const memory = (void *)(uintptr_t)text.bytes;

    if (text.length == 0)
    {
        return;
    }
    tb_allocator_free(allocator, memory, text.length, TB_TEXT_ALIGNMENT);
}

/* ---------------------------------------------------------------------------
 * Formatting.
 * ------------------------------------------------------------------------- */

/* "%T" takes a tb_text by value. Like "%s", a precision is the most bytes to
 * write and the width pads with spaces. */
static void tb_text_format(tb_fmt_output *output, const tb_fmt_spec *spec, va_list *arguments)
{
    const tb_text text = va_arg(*arguments, tb_text);
    size_t length = text.length;

    if (spec->has_precision && spec->precision < length)
    {
        length = spec->precision;
    }
    tb_fmt_put_padded(output, spec, text.bytes, length);
}

void tb_text_register_format(void)
{
    (void)tb_fmt_register('T', tb_text_format);
}
