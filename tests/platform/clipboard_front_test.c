/* The front of the clipboard, with a backend of the test's own, so that no
 * clipboard of the machine's is read or changed: what a window system
 * without a clipboard answers, which names are formats, which text is text,
 * and what the front makes of what a backend gives it. */
#include "platform/shared/clipboard_transfer.h"
#include "platform/shared/window.h"

#include "badger/memory.h"
#include "badger/str.h"

#include "badger/test.h"

#include <string.h>

/* A backend that keeps what is written, and counts what it is asked. */
typedef struct fake_clipboard
{
    tb_clipboard_store store;
    uint64_t changes;
    size_t queries;
    size_t reads;
    size_t writes;
    /* What the next read gives in place of the store's, to play a program
     * that put something odd on the clipboard. */
    const char *planted;
    size_t planted_length;
} fake_clipboard;

static tb_clipboard_result fake_query(tb_window_system *system, tb_clipboard_id id,
                                      const char *format)
{
    fake_clipboard *const fake = (fake_clipboard *)system->native;

    fake->queries++;
    if (id != TB_CLIPBOARD_SYSTEM)
    {
        return TB_CLIPBOARD_UNAVAILABLE;
    }
    return tb_clipboard_store_query(&fake->store, format);
}

static tb_clipboard_result fake_read(tb_window_system *system, tb_clipboard_id id,
                                     const char *format, void **bytes, size_t *length)
{
    fake_clipboard *const fake = (fake_clipboard *)system->native;

    fake->reads++;
    if (id != TB_CLIPBOARD_SYSTEM)
    {
        return TB_CLIPBOARD_UNAVAILABLE;
    }
    if (fake->planted != NULL)
    {
        char *const copy = (char *)tb_malloc(fake->planted_length + 1u);
        memcpy(copy, fake->planted, fake->planted_length);
        copy[fake->planted_length] = '\0';
        *bytes = copy;
        *length = fake->planted_length;
        return TB_CLIPBOARD_OK;
    }
    return tb_clipboard_store_read(&fake->store, format, bytes, length);
}

static tb_clipboard_result fake_write(tb_window_system *system, tb_clipboard_id id,
                                      const tb_clipboard_item *items, size_t count)
{
    fake_clipboard *const fake = (fake_clipboard *)system->native;

    fake->writes++;
    if (id != TB_CLIPBOARD_SYSTEM)
    {
        return TB_CLIPBOARD_UNAVAILABLE;
    }
    tb_clipboard_store_set(&fake->store, items, count);
    fake->changes++;
    return TB_CLIPBOARD_OK;
}

static uint64_t fake_change_count(tb_window_system *system, tb_clipboard_id id)
{
    const fake_clipboard *const fake = (const fake_clipboard *)system->native;

    return id == TB_CLIPBOARD_SYSTEM ? fake->changes : 0;
}

static const tb_clipboard_ops fake_ops = {
    .query = fake_query, .read = fake_read, .write = fake_write, .change_count = fake_change_count};

static tb_clipboard_result write_text(tb_window_system *system, const char *text)
{
    const tb_clipboard_item item = {TB_CLIPBOARD_TEXT, text, tb_str_length(text)};

    return tb_clipboard_write(system, TB_CLIPBOARD_SYSTEM, &item, 1);
}

/* A window system whose backend has no clipboard answers that there is
 * none, and never touches the backend. */
TB_TEST(platform_clipboard_front, a_window_system_without_a_clipboard_is_unavailable)
{
    tb_window_system system = TB_ZERO;
    void *bytes = &system;
    size_t length = 7;

    TB_TEST_EXPECT_UINT(tb_clipboard_query(&system, TB_CLIPBOARD_SYSTEM, TB_CLIPBOARD_TEXT), ==,
                        TB_CLIPBOARD_UNAVAILABLE);
    TB_TEST_EXPECT_UINT(
        tb_clipboard_read(&system, TB_CLIPBOARD_SYSTEM, TB_CLIPBOARD_TEXT, &bytes, &length), ==,
        TB_CLIPBOARD_UNAVAILABLE);
    TB_TEST_EXPECT_POINTER(bytes, ==, NULL);
    TB_TEST_EXPECT_UINT(length, ==, 0);
    TB_TEST_EXPECT_UINT(write_text(&system, "text"), ==, TB_CLIPBOARD_UNAVAILABLE);
    TB_TEST_EXPECT_UINT(tb_clipboard_change_count(&system, TB_CLIPBOARD_SYSTEM), ==, 0);
}

/* What is written comes back, in each format it was offered in, and the
 * count of changes says that it was. */
TB_TEST(platform_clipboard_front, what_is_written_is_read_in_each_format)
{
    fake_clipboard fake = TB_ZERO;
    tb_window_system system = {.clipboard = &fake_ops, .native = &fake};
    const tb_clipboard_item items[] = {
        {TB_CLIPBOARD_TEXT, "caf\xC3\xA9\r\nline", 11},
        {"application/x-test", "\x00\x01\x02", 3},
    };
    void *bytes = NULL;
    size_t length = 0;

    TB_TEST_EXPECT_UINT(tb_clipboard_query(&system, TB_CLIPBOARD_SYSTEM, TB_CLIPBOARD_TEXT), ==,
                        TB_CLIPBOARD_EMPTY);
    TB_TEST_EXPECT_UINT(tb_clipboard_write(&system, TB_CLIPBOARD_SYSTEM, items, 2), ==,
                        TB_CLIPBOARD_OK);
    TB_TEST_EXPECT_UINT(tb_clipboard_change_count(&system, TB_CLIPBOARD_SYSTEM), ==, 1);
    TB_TEST_EXPECT_UINT(tb_clipboard_query(&system, TB_CLIPBOARD_SYSTEM, TB_CLIPBOARD_TEXT), ==,
                        TB_CLIPBOARD_OK);
    TB_TEST_EXPECT_UINT(tb_clipboard_query(&system, TB_CLIPBOARD_SYSTEM, TB_CLIPBOARD_PNG), ==,
                        TB_CLIPBOARD_NO_FORMAT);

    /* Text keeps its line endings, and is a C string. */
    TB_TEST_REQUIRE_UINT(
        tb_clipboard_read(&system, TB_CLIPBOARD_SYSTEM, TB_CLIPBOARD_TEXT, &bytes, &length), ==,
        TB_CLIPBOARD_OK);
    TB_TEST_EXPECT_UINT(length, ==, 11);
    TB_TEST_EXPECT_STRING((const char *)bytes, ==, "caf\xC3\xA9\r\nline");
    tb_free(bytes);

    /* Bytes of a format of the program's own come back whole, NULs and all. */
    TB_TEST_REQUIRE_UINT(
        tb_clipboard_read(&system, TB_CLIPBOARD_SYSTEM, "application/x-test", &bytes, &length), ==,
        TB_CLIPBOARD_OK);
    TB_TEST_EXPECT_UINT(length, ==, 3);
    TB_TEST_EXPECT_BYTES(bytes, "\x00\x01\x02", 3);
    tb_free(bytes);

    TB_TEST_EXPECT_UINT(
        tb_clipboard_read(&system, TB_CLIPBOARD_SYSTEM, TB_CLIPBOARD_PNG, &bytes, &length), ==,
        TB_CLIPBOARD_NO_FORMAT);
    TB_TEST_EXPECT_POINTER(bytes, ==, NULL);

    /* Writing nothing empties it. */
    TB_TEST_EXPECT_UINT(tb_clipboard_write(&system, TB_CLIPBOARD_SYSTEM, NULL, 0), ==,
                        TB_CLIPBOARD_OK);
    TB_TEST_EXPECT_UINT(
        tb_clipboard_read(&system, TB_CLIPBOARD_SYSTEM, TB_CLIPBOARD_TEXT, &bytes, &length), ==,
        TB_CLIPBOARD_EMPTY);
    TB_TEST_EXPECT_UINT(tb_clipboard_change_count(&system, TB_CLIPBOARD_SYSTEM), ==, 2);

    /* A backend without the primary selection says so. */
    TB_TEST_EXPECT_UINT(tb_clipboard_query(&system, TB_CLIPBOARD_PRIMARY, TB_CLIPBOARD_TEXT), ==,
                        TB_CLIPBOARD_UNAVAILABLE);
    TB_TEST_EXPECT_UINT(tb_clipboard_change_count(&system, TB_CLIPBOARD_PRIMARY), ==, 0);
    tb_clipboard_store_clear(&fake.store);
}

/* A name that is no format's is refused before the backend sees it. */
TB_TEST(platform_clipboard_front, a_name_that_is_no_format_is_invalid)
{
    static const char *const names[] = {"", "two words", "tab\there", "caf\xC3\xA9", "\x7F"};
    fake_clipboard fake = TB_ZERO;
    tb_window_system system = {.clipboard = &fake_ops, .native = &fake};
    char long_name[TB_CLIPBOARD_FORMAT_CAPACITY + 1] = {0};
    void *bytes = NULL;
    size_t length = 0;

    for (size_t index = 0; index < TB_TEST_COUNT_OF(names); index++)
    {
        const tb_clipboard_item item = {names[index], "x", 1};
        TB_TEST_CONTEXT("'%s'", names[index]);
        TB_TEST_EXPECT_UINT(tb_clipboard_query(&system, TB_CLIPBOARD_SYSTEM, names[index]), ==,
                            TB_CLIPBOARD_INVALID);
        TB_TEST_EXPECT_UINT(
            tb_clipboard_read(&system, TB_CLIPBOARD_SYSTEM, names[index], &bytes, &length), ==,
            TB_CLIPBOARD_INVALID);
        TB_TEST_EXPECT_UINT(tb_clipboard_write(&system, TB_CLIPBOARD_SYSTEM, &item, 1), ==,
                            TB_CLIPBOARD_INVALID);
    }
    /* The longest name is one byte short of the capacity. */
    memset(long_name, 'a', TB_CLIPBOARD_FORMAT_CAPACITY - 1);
    TB_TEST_EXPECT_UINT(tb_clipboard_query(&system, TB_CLIPBOARD_SYSTEM, long_name), ==,
                        TB_CLIPBOARD_EMPTY);
    long_name[TB_CLIPBOARD_FORMAT_CAPACITY - 1] = 'a';
    TB_TEST_EXPECT_UINT(tb_clipboard_query(&system, TB_CLIPBOARD_SYSTEM, long_name), ==,
                        TB_CLIPBOARD_INVALID);
    TB_TEST_EXPECT_UINT(fake.queries, ==, 1);
    TB_TEST_EXPECT_UINT(fake.reads, ==, 0);
    TB_TEST_EXPECT_UINT(fake.writes, ==, 0);
}

/* Text that is not UTF-8, or that holds a NUL, would not come back whole on
 * every system, so it is refused; so is a format offered twice. The
 * clipboard keeps what it had. */
TB_TEST(platform_clipboard_front, text_that_is_not_text_is_refused_and_nothing_changes)
{
    fake_clipboard fake = TB_ZERO;
    tb_window_system system = {.clipboard = &fake_ops, .native = &fake};
    const tb_clipboard_item not_utf8 = {TB_CLIPBOARD_TEXT, "\xFF\xFE", 2};
    const tb_clipboard_item with_nul = {TB_CLIPBOARD_TEXT, "a\0b", 3};
    const tb_clipboard_item twice[] = {{"application/x-test", "a", 1},
                                       {"application/x-test", "b", 1}};
    const tb_clipboard_item empty_text = {TB_CLIPBOARD_TEXT, NULL, 0};
    void *bytes = NULL;
    size_t length = 0;

    TB_TEST_REQUIRE_UINT(write_text(&system, "kept"), ==, TB_CLIPBOARD_OK);
    TB_TEST_EXPECT_UINT(tb_clipboard_write(&system, TB_CLIPBOARD_SYSTEM, &not_utf8, 1), ==,
                        TB_CLIPBOARD_INVALID);
    TB_TEST_EXPECT_UINT(tb_clipboard_write(&system, TB_CLIPBOARD_SYSTEM, &with_nul, 1), ==,
                        TB_CLIPBOARD_INVALID);
    TB_TEST_EXPECT_UINT(tb_clipboard_write(&system, TB_CLIPBOARD_SYSTEM, twice, 2), ==,
                        TB_CLIPBOARD_INVALID);
    TB_TEST_EXPECT_UINT(fake.writes, ==, 1);
    TB_TEST_REQUIRE_UINT(
        tb_clipboard_read(&system, TB_CLIPBOARD_SYSTEM, TB_CLIPBOARD_TEXT, &bytes, &length), ==,
        TB_CLIPBOARD_OK);
    TB_TEST_EXPECT_STRING((const char *)bytes, ==, "kept");
    tb_free(bytes);

    /* Text of no characters is text. */
    TB_TEST_EXPECT_UINT(tb_clipboard_write(&system, TB_CLIPBOARD_SYSTEM, &empty_text, 1), ==,
                        TB_CLIPBOARD_OK);
    TB_TEST_REQUIRE_UINT(
        tb_clipboard_read(&system, TB_CLIPBOARD_SYSTEM, TB_CLIPBOARD_TEXT, &bytes, &length), ==,
        TB_CLIPBOARD_OK);
    TB_TEST_EXPECT_UINT(length, ==, 0);
    TB_TEST_EXPECT_STRING((const char *)bytes, ==, "");
    tb_free(bytes);
    tb_clipboard_store_clear(&fake.store);
}

/* What another program put there is not the engine's to trust: text ends at
 * a NUL the program counted, and bytes that are not UTF-8 are not text. */
TB_TEST(platform_clipboard_front, text_from_another_program_is_checked)
{
    fake_clipboard fake = TB_ZERO;
    tb_window_system system = {.clipboard = &fake_ops, .native = &fake};
    void *bytes = NULL;
    size_t length = 0;

    fake.planted = "counted\0\0";
    fake.planted_length = 9;
    TB_TEST_REQUIRE_UINT(
        tb_clipboard_read(&system, TB_CLIPBOARD_SYSTEM, TB_CLIPBOARD_TEXT, &bytes, &length), ==,
        TB_CLIPBOARD_OK);
    TB_TEST_EXPECT_UINT(length, ==, 7);
    TB_TEST_EXPECT_STRING((const char *)bytes, ==, "counted");
    tb_free(bytes);

    fake.planted = "bad \xC3 text";
    fake.planted_length = 10;
    bytes = &fake;
    length = 3;
    TB_TEST_EXPECT_UINT(
        tb_clipboard_read(&system, TB_CLIPBOARD_SYSTEM, TB_CLIPBOARD_TEXT, &bytes, &length), ==,
        TB_CLIPBOARD_INVALID);
    TB_TEST_EXPECT_POINTER(bytes, ==, NULL);
    TB_TEST_EXPECT_UINT(length, ==, 0);

    /* Bytes of another format are whatever they are. */
    TB_TEST_REQUIRE_UINT(
        tb_clipboard_read(&system, TB_CLIPBOARD_SYSTEM, "application/x-test", &bytes, &length), ==,
        TB_CLIPBOARD_OK);
    TB_TEST_EXPECT_UINT(length, ==, 10);
    tb_free(bytes);
}

TB_TEST(platform_clipboard_front, results_are_named)
{
    TB_TEST_EXPECT_STRING(tb_clipboard_result_name(TB_CLIPBOARD_OK), ==, "ok");
    TB_TEST_EXPECT_STRING(tb_clipboard_result_name(TB_CLIPBOARD_EMPTY), ==, "empty");
    TB_TEST_EXPECT_STRING(tb_clipboard_result_name(TB_CLIPBOARD_NO_FORMAT), ==, "no such format");
    TB_TEST_EXPECT_STRING(tb_clipboard_result_name(TB_CLIPBOARD_INVALID), ==, "invalid argument");
    TB_TEST_EXPECT_STRING(tb_clipboard_result_name(TB_CLIPBOARD_TOO_LARGE), ==, "too large");
    TB_TEST_EXPECT_STRING(tb_clipboard_result_name(TB_CLIPBOARD_UNAVAILABLE), ==, "unavailable");
    TB_TEST_EXPECT_STRING(tb_clipboard_result_name(TB_CLIPBOARD_BUSY), ==, "busy");
    TB_TEST_EXPECT_STRING(tb_clipboard_result_name(TB_CLIPBOARD_TIMED_OUT), ==, "timed out");
    TB_TEST_EXPECT_STRING(tb_clipboard_result_name(TB_CLIPBOARD_OS_ERROR), ==,
                          "operating system error");
    TB_TEST_EXPECT_STRING(tb_clipboard_result_name((tb_clipboard_result)99), ==, "unknown result");
}
