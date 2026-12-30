/* A builder's promises are about its memory as much as its text: the zero
 * value works, growth is geometric so appending is linear, the bytes are
 * always terminated, a replace grows at most once and moves bytes within the
 * block, finishing hands over exactly the text's bytes, and a builder takes
 * nothing from anywhere but its allocator. Replacing is checked against
 * tb_text_replace(), which text_test.c checks one byte at a time. */
#include "badger/text_builder.h"

#include "badger/arena.h"
#include "badger/assert.h"
#include "badger/memory.h"
#include "badger/str.h"
#include "badger/test.h"
#include "badger/text.h"
#include "test_allocator.h"

#include <string.h>

/* Checks the text a builder holds, and that its bytes are terminated. */
static void expect_holds(const tb_text_builder *builder, const char *expected)
{
    const size_t length = tb_str_length(expected);
    const tb_text text = tb_text_builder_text(builder);

    TB_TEST_EXPECT_UINT(builder->length, ==, length);
    TB_TEST_EXPECT(tb_text_equal(text, tb_text_make(expected, length)));
    TB_TEST_EXPECT_STRING(tb_text_builder_cstr(builder), ==, expected);
    TB_TEST_EXPECT_UINT(builder->length, <=, builder->capacity);
}

TB_TEST(core_text_builder, the_zero_builder_is_empty_and_ready_on_the_heap)
{
    const size_t blocks = tb_memory_allocation_count();
    tb_text_builder builder = TB_TEXT_BUILDER_INIT;
    tb_text_builder zeroed = {0};

    /* Empty, and holding nothing: an empty C string costs no allocation. */
    expect_holds(&builder, "");
    TB_TEST_EXPECT_POINTER(builder.bytes, ==, NULL);
    TB_TEST_EXPECT_UINT(tb_text_builder_text(&builder).length, ==, 0);
    TB_TEST_EXPECT_UINT(tb_memory_allocation_count(), ==, blocks);

    tb_text_builder_append(&builder, TB_TEXT("badger"));
    tb_text_builder_append_byte(&zeroed, '!');
    expect_holds(&builder, "badger");
    expect_holds(&zeroed, "!");
    TB_TEST_EXPECT_UINT(tb_memory_allocation_count(), ==, blocks + 2);
    tb_text_builder_release(&builder);
    tb_text_builder_release(&zeroed);
    expect_holds(&builder, "");
    /* Releasing twice is harmless. */
    tb_text_builder_release(&builder);
}

TB_TEST(core_text_builder, appends_of_every_kind_go_end_to_end)
{
    tb_test_allocator tracker = TB_ZERO;
    const tb_allocator allocator = tb_test_allocator_start(&tracker);
    tb_text_builder builder = {0};

    tb_text_builder_init(&builder, &allocator);
    tb_text_builder_append(&builder, TB_TEXT("loaded "));
    TB_TEST_EXPECT_UINT(tb_text_builder_append_format(&builder, "%zu of %d", (size_t)3, 7), ==, 6);
    tb_text_builder_append_byte(&builder, ' ');
    TB_TEST_EXPECT(tb_text_builder_append_scalar(&builder, 0x1F9A1u)); /* a badger */
    TB_TEST_EXPECT(tb_text_builder_append_scalar(&builder, 0xE9u));
    /* Not scalars: nothing is appended. */
    TB_TEST_EXPECT(!tb_text_builder_append_scalar(&builder, 0xD800u));
    TB_TEST_EXPECT(!tb_text_builder_append_scalar(&builder, 0x110000u));
    /* Nothing appended by an empty text or an empty format. */
    tb_text_builder_append(&builder, tb_text_make(NULL, 0));
    TB_TEST_EXPECT_UINT(tb_text_builder_append_format(&builder, "%s", ""), ==, 0);
    expect_holds(&builder, "loaded 3 of 7 \xF0\x9F\xA6\xA1\xC3\xA9");
    TB_TEST_EXPECT_UINT(tracker.live_block_count, ==, 1);

    tb_text_builder_release(&builder);
    TB_TEST_EXPECT_UINT(tracker.live_block_count, ==, 0);
    TB_TEST_EXPECT_STRING(tracker.first_violation, ==, "none");
}

TB_TEST(core_text_builder, a_format_longer_than_the_room_left_is_formatted_whole)
{
    tb_text_builder builder = {0};

    tb_text_builder_append(&builder, TB_TEXT("start"));
    /* More than the first capacity: measured, grown once, formatted again.
     * "start", then "right" right-justified in 300 bytes, then "|42". */
    (void)tb_text_builder_append_format(&builder, "%300s|%d", "right", 42);
    TB_TEST_EXPECT_UINT(builder.length, ==, 5 + 300 + 3);
    TB_TEST_EXPECT(tb_text_ends_with(tb_text_builder_text(&builder), TB_TEXT("right|42")));
    TB_TEST_EXPECT(tb_text_starts_with(tb_text_builder_text(&builder), TB_TEXT("start   ")));
    TB_TEST_EXPECT_UINT(tb_str_length(tb_text_builder_cstr(&builder)), ==, builder.length);
    tb_text_builder_release(&builder);
}

TB_TEST(core_text_builder, growth_is_geometric_so_appending_is_linear)
{
    enum
    {
        APPEND_COUNT = 100000
    };
    tb_test_allocator tracker = TB_ZERO;
    const tb_allocator allocator = tb_test_allocator_start(&tracker);
    tb_text_builder builder = {0};
    size_t previous_capacity = 0;
    size_t growth_count = 0;

    tb_text_builder_init(&builder, &allocator);
    for (size_t append = 0; append < APPEND_COUNT; append++)
    {
        tb_text_builder_append(&builder, TB_TEXT("abc"));
        if (builder.capacity != previous_capacity)
        {
            /* Each growth at least doubles the capacity. */
            TB_TEST_REQUIRE_UINT(builder.capacity, >=, 2 * previous_capacity);
            previous_capacity = builder.capacity;
            growth_count++;
        }
    }
    TB_TEST_EXPECT_UINT(builder.length, ==, 3 * APPEND_COUNT);
    /* 300,000 bytes from 32 by doubling is 14 steps: one allocation and 13
     * resizes, where an append that grew by what it needed would take 100,000. */
    TB_TEST_EXPECT_UINT(growth_count, <=, 15);
    TB_TEST_EXPECT_UINT(tracker.allocation_count + tracker.reallocation_count, ==, growth_count);
    TB_TEST_EXPECT_UINT(builder.capacity, <, 2 * builder.length);

    /* Truncating keeps the capacity, so the builder is filled again for free. */
    tb_text_builder_truncate(&builder, 0);
    expect_holds(&builder, "");
    tb_text_builder_append(&builder, TB_TEXT("again"));
    TB_TEST_EXPECT_UINT(tracker.allocation_count + tracker.reallocation_count, ==, growth_count);
    tb_text_builder_release(&builder);
    TB_TEST_EXPECT_UINT(tracker.live_block_count, ==, 0);
}

TB_TEST(core_text_builder, reserving_makes_room_so_appends_do_not_allocate)
{
    tb_test_allocator tracker = TB_ZERO;
    const tb_allocator allocator = tb_test_allocator_start(&tracker);
    tb_text_builder builder = {0};

    tb_text_builder_init(&builder, &allocator);
    tb_text_builder_reserve(&builder, 1000);
    TB_TEST_EXPECT_UINT(builder.capacity, >=, 1000);
    TB_TEST_EXPECT_UINT(tracker.allocation_count, ==, 1);
    for (size_t append = 0; append < 100; append++)
    {
        tb_text_builder_append(&builder, TB_TEXT("0123456789"));
    }
    TB_TEST_EXPECT_UINT(tracker.allocation_count, ==, 1);
    TB_TEST_EXPECT_UINT(tracker.reallocation_count, ==, 0);
    /* Reserving what is already there does nothing. */
    tb_text_builder_reserve(&builder, 0);
    TB_TEST_EXPECT_UINT(tracker.reallocation_count, ==, 0);
    tb_text_builder_release(&builder);
}

TB_TEST(core_text_builder, a_part_of_its_own_text_is_appended_safely)
{
    tb_test_allocator tracker = TB_ZERO;
    const tb_allocator allocator = tb_test_allocator_start(&tracker);
    tb_text_builder builder = {0};

    tb_text_builder_init(&builder, &allocator);
    tb_text_builder_append(&builder, TB_TEXT("abcdefghijklmnopqrstuvwxyz012345")); /* 32 bytes */
    TB_TEST_EXPECT_UINT(builder.capacity, ==, 32);
    /* The builder is full, so the append grows it, and the test allocator
     * moves every block it resizes: the part must be found again. */
    tb_text_builder_append(&builder, tb_text_sub(tb_text_builder_text(&builder), 0, 3));
    tb_text_builder_append(&builder, tb_text_builder_text(&builder));
    expect_holds(&builder, "abcdefghijklmnopqrstuvwxyz012345abc"
                           "abcdefghijklmnopqrstuvwxyz012345abc");
    tb_text_builder_release(&builder);
    TB_TEST_EXPECT_STRING(tracker.first_violation, ==, "none");
}

TB_TEST(core_text_builder, replace_works_in_place_and_grows_at_most_once)
{
    tb_test_allocator tracker = TB_ZERO;
    const tb_allocator allocator = tb_test_allocator_start(&tracker);
    tb_text_builder builder = {0};
    char *bytes = NULL;

    tb_text_builder_init(&builder, &allocator);
    tb_text_builder_append(&builder, TB_TEXT("assets\\levels\\one.map"));
    bytes = builder.bytes;

    /* No longer than the pattern: the same block. */
    TB_TEST_EXPECT_UINT(tb_text_builder_replace(&builder, TB_TEXT("\\"), TB_TEXT("/"), 1), ==, 1);
    expect_holds(&builder, "assets/levels\\one.map");
    TB_TEST_EXPECT_UINT(tb_text_builder_replace(&builder, TB_TEXT("\\"), TB_TEXT(""), TB_TEXT_ALL),
                        ==, 1);
    expect_holds(&builder, "assets/levelsone.map");
    TB_TEST_EXPECT_POINTER(builder.bytes, ==, bytes);
    TB_TEST_EXPECT_UINT(tracker.reallocation_count, ==, 0);
    TB_TEST_EXPECT_UINT(tb_text_builder_replace(&builder, TB_TEXT("#"), TB_TEXT("?"), TB_TEXT_ALL),
                        ==, 0);

    /* Longer, with room to spare: still the same block. */
    TB_TEST_EXPECT_UINT(
        tb_text_builder_replace(&builder, TB_TEXT("/"), TB_TEXT(" / "), TB_TEXT_ALL), ==, 1);
    expect_holds(&builder, "assets / levelsone.map");
    TB_TEST_EXPECT_POINTER(builder.bytes, ==, bytes);

    /* Longer, beyond the capacity: one resize for all four occurrences, from
     * 22 bytes to 38. */
    TB_TEST_EXPECT_UINT(builder.capacity, <, 38);
    TB_TEST_EXPECT_UINT(
        tb_text_builder_replace(&builder, TB_TEXT("e"), TB_TEXT("<\xE2\x86\x92>"), TB_TEXT_ALL), ==,
        4);
    expect_holds(&builder,
                 "ass<\xE2\x86\x92>ts / l<\xE2\x86\x92>v<\xE2\x86\x92>lson<\xE2\x86\x92>.map");
    TB_TEST_EXPECT_UINT(tracker.reallocation_count, ==, 1);
    tb_text_builder_release(&builder);
    TB_TEST_EXPECT_UINT(tracker.live_block_count, ==, 0);
}

TB_TEST(core_text_builder, random_replacements_in_place_agree_with_making_a_new_text)
{
    enum
    {
        ROUND_COUNT = 4000,
        TEXT_LIMIT = 64
    };
    static const char alphabet[] = "aab";

    for (size_t round = 0; round < ROUND_COUNT; round++)
    {
        char bytes[TEXT_LIMIT] = {0};
        char pattern_bytes[3] = {0};
        char replacement_bytes[6] = {0};
        const size_t length = (size_t)tb_test_random_below(TEXT_LIMIT + 1);
        const size_t pattern_length = 1 + (size_t)tb_test_random_below(3);
        const size_t replacement_length = (size_t)tb_test_random_below(7);
        const size_t limits[] = {0, 1, 3, TB_TEXT_ALL};
        const size_t limit = limits[tb_test_random_below(4)];
        const size_t reserve = (size_t)tb_test_random_below(2 * TEXT_LIMIT);
        tb_text_builder builder = {0};
        tb_text expected = {0};

        for (size_t index = 0; index < length; index++)
        {
            bytes[index] = alphabet[tb_test_random_below(3)];
        }
        for (size_t index = 0; index < pattern_length; index++)
        {
            pattern_bytes[index] = alphabet[tb_test_random_below(3)];
        }
        for (size_t index = 0; index < replacement_length; index++)
        {
            replacement_bytes[index] = "abc"[tb_test_random_below(3)];
        }
        expected = tb_text_replace(NULL, tb_text_make(bytes, length),
                                   tb_text_make(pattern_bytes, pattern_length),
                                   tb_text_make(replacement_bytes, replacement_length), limit);
        /* Spare room of every size, so the replace grows and does not. */
        tb_text_builder_reserve(&builder, reserve);
        tb_text_builder_append(&builder, tb_text_make(bytes, length));
        (void)tb_text_builder_replace(&builder, tb_text_make(pattern_bytes, pattern_length),
                                      tb_text_make(replacement_bytes, replacement_length), limit);
        TB_TEST_CONTEXT("round %zu", round);
        TB_TEST_REQUIRE(tb_text_equal(tb_text_builder_text(&builder), expected));
        TB_TEST_REQUIRE_UINT(tb_str_length(tb_text_builder_cstr(&builder)), ==, builder.length);
        tb_text_free(NULL, expected);
        tb_text_builder_release(&builder);
    }
}

TB_TEST(core_text_builder, finishing_hands_over_exactly_the_bytes_of_the_text)
{
    tb_test_allocator tracker = TB_ZERO;
    const tb_allocator allocator = tb_test_allocator_start(&tracker);
    tb_text_builder builder = {0};
    tb_text text = {0};
    char *string = NULL;
    size_t length = 0;

    tb_text_builder_init(&builder, &allocator);
    tb_text_builder_append(&builder, TB_TEXT("badger"));
    text = tb_text_builder_finish(&builder);
    TB_TEST_EXPECT(tb_text_equal(text, TB_TEXT("badger")));
    /* The block is exactly the text, released as any text is. */
    TB_TEST_EXPECT(tb_test_allocator_owns(&tracker, text.bytes, 6));
    TB_TEST_EXPECT_UINT(tracker.live_byte_count, ==, 6);
    expect_holds(&builder, "");
    TB_TEST_EXPECT_POINTER(builder.bytes, ==, NULL);
    tb_text_free(&allocator, text);

    /* The builder is used again after it finished. */
    tb_text_builder_append(&builder, TB_TEXT("bad"));
    tb_text_builder_append_byte(&builder, '\0');
    tb_text_builder_append(&builder, TB_TEXT("ger"));
    string = tb_text_builder_finish_cstr(&builder, &length);
    TB_TEST_EXPECT_UINT(length, ==, 7);
    TB_TEST_EXPECT_BYTES(string, "bad\0ger", 8);
    TB_TEST_EXPECT(tb_test_allocator_owns(&tracker, string, 8));
    tb_allocator_free(&allocator, string, length + 1, 1);

    /* An empty builder finishes as the empty text, and as an empty string. */
    text = tb_text_builder_finish(&builder);
    TB_TEST_EXPECT_UINT(text.length, ==, 0);
    TB_TEST_EXPECT_POINTER(text.bytes, ==, NULL);
    string = tb_text_builder_finish_cstr(&builder, NULL);
    TB_TEST_EXPECT_STRING(string, ==, "");
    tb_allocator_free(&allocator, string, 1, 1);
    /* A builder emptied by truncation finishes empty and releases its bytes. */
    tb_text_builder_append(&builder, TB_TEXT("gone"));
    tb_text_builder_truncate(&builder, 0);
    text = tb_text_builder_finish(&builder);
    TB_TEST_EXPECT_UINT(text.length, ==, 0);

    TB_TEST_EXPECT_UINT(tracker.live_block_count, ==, 0);
    TB_TEST_EXPECT_STRING(tracker.first_violation, ==, "none");
}

TB_TEST(core_text_builder, a_builder_in_an_arena_is_released_with_the_arena)
{
    tb_arena *const arena = tb_arena_create(TB_ARENA_DEFAULT_CHUNK_SIZE);
    const tb_allocator in_arena = tb_arena_allocator(arena);
    const size_t blocks = tb_memory_allocation_count();

    for (size_t frame = 0; frame < 3; frame++)
    {
        tb_text_builder builder = {0};

        tb_text_builder_init(&builder, &in_arena);
        for (size_t line = 0; line < 100; line++)
        {
            (void)tb_text_builder_append_format(&builder, "line %zu of frame %zu\n", line, frame);
        }
        TB_TEST_EXPECT(
            tb_text_starts_with(tb_text_builder_text(&builder), TB_TEXT("line 0 of frame ")));
        /* Nothing is released: the arena takes the builder's bytes back. */
        tb_arena_reset(arena);
    }
    TB_TEST_EXPECT_UINT(tb_memory_allocation_count(), ==, blocks);
    tb_arena_destroy(arena);
}

TB_TEST(core_text_builder, try_reserve_reports_what_reserve_would_end_the_process_for)
{
    tb_test_allocator tracker = TB_ZERO;
    const tb_allocator allocator = tb_test_allocator_start(&tracker);
    tb_text_builder builder = {0};

    tb_text_builder_init(&builder, &allocator);
    tb_text_builder_append(&builder, TB_TEXT("kept"));

    /* A capacity that overflows is refused before the allocator is asked. */
    TB_TEST_EXPECT(!tb_text_builder_try_reserve(&builder, SIZE_MAX));
    TB_TEST_EXPECT(!tb_text_builder_try_reserve(&builder, SIZE_MAX - 4));
    TB_TEST_EXPECT_UINT(tracker.request_count, ==, 1);

    /* The allocator's refusal leaves the builder as it was. */
    tb_test_allocator_fail_after(&tracker, 0);
    TB_TEST_EXPECT(!tb_text_builder_try_reserve(&builder, 1000));
    TB_TEST_EXPECT_UINT(tracker.refusal_count, ==, 1);
    expect_holds(&builder, "kept");
    TB_TEST_EXPECT_UINT(builder.capacity, ==, 32);
    /* Room it already has needs no allocator. */
    TB_TEST_EXPECT(tb_text_builder_try_reserve(&builder, 28));

    tb_test_allocator_stop_failing(&tracker);
    TB_TEST_EXPECT(tb_text_builder_try_reserve(&builder, 1000));
    TB_TEST_EXPECT_UINT(builder.capacity, >=, 1004);
    expect_holds(&builder, "kept");
    tb_text_builder_release(&builder);
    TB_TEST_EXPECT_UINT(tracker.live_block_count, ==, 0);
}

/* --- running out of memory, and contract violations --------------------------- */

static void append_with_no_memory(void *context)
{
    tb_text_builder builder = {0};

    tb_text_builder_init(&builder, (const tb_allocator *)context);
    tb_text_builder_append(&builder, TB_TEXT("badger"));
}

static void reserve_beyond_memory(void *context)
{
    tb_text_builder builder = {0};

    tb_text_builder_init(&builder, (const tb_allocator *)context);
    tb_text_builder_reserve(&builder, SIZE_MAX);
}

TB_TEST(core_text_builder, a_builder_that_cannot_grow_ends_the_process)
{
    tb_test_allocator tracker = TB_ZERO;
    tb_allocator allocator = tb_test_allocator_start(&tracker);

    TB_TEST_EXPECT_TRAP(reserve_beyond_memory, &allocator, "out of memory");
    TB_TEST_EXPECT_UINT(tracker.request_count, ==, 0);
    tb_test_allocator_fail_after(&tracker, 0);
    TB_TEST_EXPECT_TRAP(append_with_no_memory, &allocator, "out of memory: 1 x 33 bytes");
    TB_TEST_EXPECT_UINT(tracker.live_block_count, ==, 0);
}

static void truncate_beyond_the_length(void *context)
{
    tb_text_builder builder = {0};

    (void)context;
    tb_text_builder_truncate(&builder, 1);
}

static void replace_the_empty_pattern(void *context)
{
    tb_text_builder builder = {0};

    (void)context;
    (void)tb_text_builder_replace(&builder, TB_TEXT(""), TB_TEXT("x"), TB_TEXT_ALL);
}

TB_TEST(core_text_builder, bad_arguments_violate_the_contract)
{
    if (!tb_assert_library_enabled())
    {
        TB_TEST_SKIP("the engine was built without assertions");
    }
    TB_TEST_EXPECT_TRAP(truncate_beyond_the_length, NULL,
                        "a builder is truncated to at most its length");
    TB_TEST_EXPECT_TRAP(replace_the_empty_pattern, NULL, "the empty pattern cannot be replaced");
}
