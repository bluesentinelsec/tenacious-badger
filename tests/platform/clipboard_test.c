#ifndef _CRT_SECURE_NO_WARNINGS
#define _CRT_SECURE_NO_WARNINGS /* getenv returns borrowed storage by design. */
#endif
/* The system's clipboard, on every windowing the machine has: what is
 * written is what is read, in each format, a format that is not there is
 * told from a clipboard that is empty, and a change is counted. On X11,
 * where content stays with the program that offered it, a second
 * connection on a thread of its own plays the other program, in both
 * directions, with content large enough to be sent in parts.
 *
 * These cases change the clipboard of whoever is logged in, so they run
 * only where that is nobody's: where CI says it is CI, or where
 * TB_TEST_CLIPBOARD is set by a developer who accepts it. They put back the
 * text that was there, and leave nothing of their own; what was there in
 * another format, an image, is lost. Run them alone to be sure of it:
 * `ctest -R platform_clipboard`. The cases of one machine take turns, by a
 * lock in the temporary directory, since there is one clipboard for all of
 * them. The logic that needs no clipboard is tested without one
 * (clipboard_front_test.c, clipboard_transfer_test.c). */
#include "badger/file.h"
#include "badger/fmt.h"
#include "badger/memory.h"
#include "badger/platform.h"
#include "badger/str.h"
#include "badger/thread.h"
#include "badger/window.h"

#include "badger/test.h"

#include <stdlib.h>
#include <string.h>

#define MILLISECOND (UINT64_C(1000000))

/* A format of the test's own, which no other program knows. */
#define PRIVATE_FORMAT "application/x-tenacious-badger-test"

/* How long a case waits for its turn at the clipboard, and for the other
 * thread of a case. */
#define TURN_NANOSECONDS (UINT64_C(30000) * MILLISECOND)
#define ANSWER_NANOSECONDS (UINT64_C(10000) * MILLISECOND)

/* Enough to be sent in parts on X11, whose requests hold about 256 KiB. */
#define LARGE_SIZE ((size_t)700 * 1024u)

static char lock_path[1024];
static bool lock_held;

static void skip_unless_permitted(void)
{
    const char *const asked = getenv("TB_TEST_CLIPBOARD");
    const char *const ci = getenv("CI");

    if ((asked == NULL || asked[0] == '\0') && (ci == NULL || ci[0] == '\0'))
    {
        TB_TEST_SKIP("it would change this user's clipboard; set TB_TEST_CLIPBOARD=1 to run it");
    }
}

/* Take the machine's one turn at the clipboard, waiting for another test
 * program that has it. A lock left by a run that died is taken over. */
static void take_turn(void)
{
    char directory[900] = {0};
    size_t required = 0;
    const uint64_t deadline = tb_platform_clock_nanoseconds() + TURN_NANOSECONDS;

    lock_held = false;
    if (tb_fs_get_location(TB_FS_TEMP, directory, sizeof(directory), &required) != TB_FS_OK)
    {
        return;
    }
    (void)tb_fmt_buffer(lock_path, sizeof(lock_path), "%s/tenacious-badger-clipboard-test.lock",
                        directory);
    while (tb_platform_clock_nanoseconds() < deadline)
    {
        const tb_fs_result made =
            tb_fs_make_directory(TB_LITERAL(tb_path_view){lock_path, tb_str_length(lock_path)});
        if (made == TB_FS_OK)
        {
            lock_held = true;
            return;
        }
        if (made != TB_FS_EXISTS)
        {
            return;
        }
        tb_platform_sleep(20 * MILLISECOND);
    }
    lock_held = true;
}

static void give_turn(void)
{
    if (lock_held)
    {
        (void)tb_fs_remove(TB_LITERAL(tb_path_view){lock_path, tb_str_length(lock_path)});
        lock_held = false;
    }
}

/* Write, trying again while another program holds the clipboard open, as
 * Windows lets a clipboard viewer do for a moment after every change. */
static tb_clipboard_result write_items(tb_window_system *system, tb_clipboard_id id,
                                       const tb_clipboard_item *items, size_t count)
{
    tb_clipboard_result result = TB_CLIPBOARD_BUSY;

    for (int attempt = 0; attempt < 40 && result == TB_CLIPBOARD_BUSY; attempt++)
    {
        result = tb_clipboard_write(system, id, items, count);
    }
    return result;
}

static tb_clipboard_result read_format(tb_window_system *system, tb_clipboard_id id,
                                       const char *format, void **bytes, size_t *length)
{
    tb_clipboard_result result = TB_CLIPBOARD_BUSY;

    for (int attempt = 0; attempt < 40 && result == TB_CLIPBOARD_BUSY; attempt++)
    {
        result = tb_clipboard_read(system, id, format, bytes, length);
    }
    return result;
}

static tb_clipboard_result write_text(tb_window_system *system, tb_clipboard_id id,
                                      const char *text)
{
    const tb_clipboard_item item = {TB_CLIPBOARD_TEXT, text, tb_str_length(text)};

    return write_items(system, id, &item, 1);
}

/* What the clipboard held as text, to put back. */
typedef struct saved_text
{
    bool had_text;
    void *text;
    size_t length;
} saved_text;

static saved_text save_text(tb_window_system *system, tb_clipboard_id id)
{
    saved_text saved = {0};

    saved.had_text =
        read_format(system, id, TB_CLIPBOARD_TEXT, &saved.text, &saved.length) == TB_CLIPBOARD_OK;
    return saved;
}

static void restore_text(tb_window_system *system, tb_clipboard_id id, saved_text *saved)
{
    const tb_clipboard_item item = {TB_CLIPBOARD_TEXT, saved->text, saved->length};

    (void)write_items(system, id, &item, saved->had_text ? 1u : 0u);
    tb_free(saved->text);
    *saved = TB_LITERAL(saved_text){0};
}

/* Run a case's body on each windowing that opens; skip the case when none
 * does. */
static void for_each_backend(void (*body)(tb_window_system *system))
{
    static const tb_window_backend backends[] = {TB_WINDOW_BACKEND_WIN32, TB_WINDOW_BACKEND_COCOA,
                                                 TB_WINDOW_BACKEND_WAYLAND, TB_WINDOW_BACKEND_X11};
    size_t opened = 0;

    skip_unless_permitted();
    for (size_t index = 0; index < TB_TEST_COUNT_OF(backends); index++)
    {
        tb_window_system *system = NULL;
        const tb_window_system_options options = {.backend = backends[index]};
        if (tb_window_system_open(&options, &system, NULL) != TB_WINDOW_OK)
        {
            continue;
        }
        TB_TEST_CONTEXT("%s", tb_window_backend_name(backends[index]));
        take_turn();
        body(system);
        give_turn();
        tb_window_system_close(system);
        opened++;
    }
    if (opened == 0)
    {
        TB_TEST_SKIP("no windowing here");
    }
}

/* Whether the window system has a clipboard to test: a Wayland compositor
 * without a seat has none, and a Wayland program that has had no input may
 * not copy. Either is unavailable, from every function. */
static bool has_clipboard(tb_window_system *system)
{
    void *bytes = NULL;
    size_t length = 0;
    const tb_clipboard_result asked =
        tb_clipboard_query(system, TB_CLIPBOARD_SYSTEM, TB_CLIPBOARD_TEXT);
    saved_text saved = {0};
    tb_clipboard_result written = TB_CLIPBOARD_OK;

    if (asked == TB_CLIPBOARD_UNAVAILABLE)
    {
        TB_TEST_EXPECT_UINT(
            tb_clipboard_read(system, TB_CLIPBOARD_SYSTEM, TB_CLIPBOARD_TEXT, &bytes, &length), ==,
            TB_CLIPBOARD_UNAVAILABLE);
        TB_TEST_EXPECT_POINTER(bytes, ==, NULL);
        TB_TEST_EXPECT_UINT(write_text(system, TB_CLIPBOARD_SYSTEM, "unavailable"), ==,
                            TB_CLIPBOARD_UNAVAILABLE);
        TB_TEST_EXPECT_UINT(tb_clipboard_change_count(system, TB_CLIPBOARD_SYSTEM), ==, 0);
        return false;
    }
    saved = save_text(system, TB_CLIPBOARD_SYSTEM);
    written = write_text(system, TB_CLIPBOARD_SYSTEM, "tenacious-badger-clipboard-test");
    if (written == TB_CLIPBOARD_UNAVAILABLE)
    {
        tb_free(saved.text);
        return false;
    }
    TB_TEST_EXPECT_UINT(written, ==, TB_CLIPBOARD_OK);
    restore_text(system, TB_CLIPBOARD_SYSTEM, &saved);
    return true;
}

static void what_is_written_is_what_is_read_on(tb_window_system *system)
{
    static const char text[] = "Tenacious Badger \xE2\x9C\x93\r\nsecond line\n\ttabbed";
    static const unsigned char binary[] = {1, 2, 3, 0, 5, 0xFF, 0xFE, 7};
    const tb_clipboard_item both[] = {{TB_CLIPBOARD_TEXT, "both", 4},
                                      {PRIVATE_FORMAT, binary, sizeof(binary)}};
    const tb_clipboard_item empty_text = {TB_CLIPBOARD_TEXT, "", 0};
    const tb_window_backend backend = tb_window_system_backend(system);
    saved_text saved = {0};
    uint64_t before = 0;
    void *bytes = NULL;
    size_t length = 0;

    if (!has_clipboard(system))
    {
        return;
    }
    saved = save_text(system, TB_CLIPBOARD_SYSTEM);
    before = tb_clipboard_change_count(system, TB_CLIPBOARD_SYSTEM);

    /* Text, with its line endings as they were given. */
    TB_TEST_REQUIRE_UINT(write_text(system, TB_CLIPBOARD_SYSTEM, text), ==, TB_CLIPBOARD_OK);
    TB_TEST_EXPECT_UINT(tb_clipboard_change_count(system, TB_CLIPBOARD_SYSTEM), !=, before);
    TB_TEST_EXPECT_UINT(tb_clipboard_query(system, TB_CLIPBOARD_SYSTEM, TB_CLIPBOARD_TEXT), ==,
                        TB_CLIPBOARD_OK);
    TB_TEST_EXPECT_UINT(tb_clipboard_query(system, TB_CLIPBOARD_SYSTEM, PRIVATE_FORMAT), ==,
                        TB_CLIPBOARD_NO_FORMAT);
    TB_TEST_REQUIRE_UINT(
        read_format(system, TB_CLIPBOARD_SYSTEM, TB_CLIPBOARD_TEXT, &bytes, &length), ==,
        TB_CLIPBOARD_OK);
    TB_TEST_EXPECT_UINT(length, ==, sizeof(text) - 1);
    TB_TEST_EXPECT_STRING((const char *)bytes, ==, text);
    tb_free(bytes);
    TB_TEST_EXPECT_UINT(read_format(system, TB_CLIPBOARD_SYSTEM, PRIVATE_FORMAT, &bytes, &length),
                        ==, TB_CLIPBOARD_NO_FORMAT);
    TB_TEST_EXPECT_POINTER(bytes, ==, NULL);

    /* Two formats at once: the text, and bytes in a format of the program's
     * own, NULs and all. Windows keeps a format's bytes in blocks whose
     * size it may round up. */
    before = tb_clipboard_change_count(system, TB_CLIPBOARD_SYSTEM);
    TB_TEST_REQUIRE_UINT(write_items(system, TB_CLIPBOARD_SYSTEM, both, 2), ==, TB_CLIPBOARD_OK);
    TB_TEST_EXPECT_UINT(tb_clipboard_change_count(system, TB_CLIPBOARD_SYSTEM), !=, before);
    TB_TEST_REQUIRE_UINT(read_format(system, TB_CLIPBOARD_SYSTEM, PRIVATE_FORMAT, &bytes, &length),
                         ==, TB_CLIPBOARD_OK);
    if (backend == TB_WINDOW_BACKEND_WIN32)
    {
        TB_TEST_REQUIRE_UINT(length, >=, sizeof(binary));
    }
    else
    {
        TB_TEST_REQUIRE_UINT(length, ==, sizeof(binary));
    }
    TB_TEST_EXPECT_BYTES(bytes, binary, sizeof(binary));
    tb_free(bytes);
    TB_TEST_REQUIRE_UINT(
        read_format(system, TB_CLIPBOARD_SYSTEM, TB_CLIPBOARD_TEXT, &bytes, &length), ==,
        TB_CLIPBOARD_OK);
    TB_TEST_EXPECT_STRING((const char *)bytes, ==, "both");
    tb_free(bytes);
    TB_TEST_EXPECT_UINT(tb_clipboard_query(system, TB_CLIPBOARD_SYSTEM, TB_CLIPBOARD_PNG), ==,
                        TB_CLIPBOARD_NO_FORMAT);

    /* Text of no characters is on the clipboard, and is not an empty
     * clipboard. */
    TB_TEST_REQUIRE_UINT(write_items(system, TB_CLIPBOARD_SYSTEM, &empty_text, 1), ==,
                         TB_CLIPBOARD_OK);
    TB_TEST_REQUIRE_UINT(
        read_format(system, TB_CLIPBOARD_SYSTEM, TB_CLIPBOARD_TEXT, &bytes, &length), ==,
        TB_CLIPBOARD_OK);
    TB_TEST_EXPECT_UINT(length, ==, 0);
    TB_TEST_EXPECT_STRING((const char *)bytes, ==, "");
    tb_free(bytes);

    /* Writing nothing empties it. */
    TB_TEST_REQUIRE_UINT(write_items(system, TB_CLIPBOARD_SYSTEM, NULL, 0), ==, TB_CLIPBOARD_OK);
    TB_TEST_EXPECT_UINT(tb_clipboard_query(system, TB_CLIPBOARD_SYSTEM, TB_CLIPBOARD_TEXT), ==,
                        TB_CLIPBOARD_EMPTY);
    TB_TEST_EXPECT_UINT(
        read_format(system, TB_CLIPBOARD_SYSTEM, TB_CLIPBOARD_TEXT, &bytes, &length), ==,
        TB_CLIPBOARD_EMPTY);
    TB_TEST_EXPECT_POINTER(bytes, ==, NULL);
    restore_text(system, TB_CLIPBOARD_SYSTEM, &saved);
}

TB_TEST(platform_clipboard, what_is_written_is_what_is_read)
{
    for_each_backend(what_is_written_is_what_is_read_on);
}

/* The primary selection is X11's, and apart from the clipboard there; every
 * other windowing says that it has none. */
static void the_primary_selection_is_apart_on(tb_window_system *system)
{
    saved_text clipboard = {0};
    saved_text primary = {0};
    void *bytes = NULL;
    size_t length = 0;

    if (tb_window_system_backend(system) != TB_WINDOW_BACKEND_X11)
    {
        TB_TEST_EXPECT_UINT(tb_clipboard_query(system, TB_CLIPBOARD_PRIMARY, TB_CLIPBOARD_TEXT), ==,
                            TB_CLIPBOARD_UNAVAILABLE);
        TB_TEST_EXPECT_UINT(
            tb_clipboard_read(system, TB_CLIPBOARD_PRIMARY, TB_CLIPBOARD_TEXT, &bytes, &length), ==,
            TB_CLIPBOARD_UNAVAILABLE);
        TB_TEST_EXPECT_UINT(tb_clipboard_write(system, TB_CLIPBOARD_PRIMARY, NULL, 0), ==,
                            TB_CLIPBOARD_UNAVAILABLE);
        TB_TEST_EXPECT_UINT(tb_clipboard_change_count(system, TB_CLIPBOARD_PRIMARY), ==, 0);
        return;
    }
    clipboard = save_text(system, TB_CLIPBOARD_SYSTEM);
    primary = save_text(system, TB_CLIPBOARD_PRIMARY);
    TB_TEST_REQUIRE_UINT(write_text(system, TB_CLIPBOARD_SYSTEM, "copied"), ==, TB_CLIPBOARD_OK);
    TB_TEST_REQUIRE_UINT(write_text(system, TB_CLIPBOARD_PRIMARY, "selected"), ==, TB_CLIPBOARD_OK);
    TB_TEST_REQUIRE_UINT(
        read_format(system, TB_CLIPBOARD_SYSTEM, TB_CLIPBOARD_TEXT, &bytes, &length), ==,
        TB_CLIPBOARD_OK);
    TB_TEST_EXPECT_STRING((const char *)bytes, ==, "copied");
    tb_free(bytes);
    TB_TEST_REQUIRE_UINT(
        read_format(system, TB_CLIPBOARD_PRIMARY, TB_CLIPBOARD_TEXT, &bytes, &length), ==,
        TB_CLIPBOARD_OK);
    TB_TEST_EXPECT_STRING((const char *)bytes, ==, "selected");
    tb_free(bytes);
    restore_text(system, TB_CLIPBOARD_PRIMARY, &primary);
    restore_text(system, TB_CLIPBOARD_SYSTEM, &clipboard);
}

TB_TEST(platform_clipboard, the_primary_selection_is_apart)
{
    for_each_backend(the_primary_selection_is_apart_on);
}

/* ---------------------------------------------------------------------------
 * X11: another program, played by a second connection on its own thread.
 * ------------------------------------------------------------------------- */

typedef enum holder_step
{
    HOLDER_STARTING,
    HOLDER_HOLDS,    /* It has written, and answers whoever asks. */
    HOLDER_ASKED,    /* The case asks it to read what the case wrote. */
    HOLDER_HAS_READ, /* It has, and answers on. */
    HOLDER_STOP,
    HOLDER_FAILED
} holder_step;

typedef struct holder
{
    tb_platform_atomic_u32 step;
    const tb_clipboard_item *items;
    size_t count;
    tb_clipboard_result written;
    tb_clipboard_result read;
    void *bytes;
    size_t length;
} holder;

static void hold_the_clipboard(void *argument)
{
    holder *const held = (holder *)argument;
    const tb_window_system_options options = {.backend = TB_WINDOW_BACKEND_X11};
    tb_window_system *system = NULL;

    if (tb_window_system_open(&options, &system, NULL) != TB_WINDOW_OK)
    {
        tb_platform_atomic_u32_store(&held->step, HOLDER_FAILED);
        return;
    }
    held->written = tb_clipboard_write(system, TB_CLIPBOARD_SYSTEM, held->items, held->count);
    tb_platform_atomic_u32_store(&held->step, HOLDER_HOLDS);
    while (tb_platform_atomic_u32_load(&held->step) != HOLDER_STOP)
    {
        tb_window_event event = TB_ZERO;
        while (tb_window_system_poll(system, &event))
        {
        }
        if (tb_platform_atomic_u32_load(&held->step) == HOLDER_ASKED)
        {
            held->read = tb_clipboard_read(system, TB_CLIPBOARD_SYSTEM, PRIVATE_FORMAT,
                                           &held->bytes, &held->length);
            tb_platform_atomic_u32_store(&held->step, HOLDER_HAS_READ);
        }
        tb_window_system_wait(system, 20 * MILLISECOND);
    }
    tb_window_system_close(system);
}

/* Read the case's own events until the holder reaches a step, or time
 * passes: the case's window system answers the holder from its pump. */
static bool wait_for_step(tb_window_system *system, holder *held, holder_step step)
{
    const uint64_t deadline = tb_platform_clock_nanoseconds() + ANSWER_NANOSECONDS;

    while (tb_platform_clock_nanoseconds() < deadline)
    {
        const uint32_t now = tb_platform_atomic_u32_load(&held->step);
        tb_window_event event = TB_ZERO;
        if (now == (uint32_t)step || now == HOLDER_FAILED)
        {
            return now == (uint32_t)step;
        }
        while (tb_window_system_poll(system, &event))
        {
        }
        tb_window_system_wait(system, 10 * MILLISECOND);
    }
    return false;
}

static void fill_large(unsigned char *bytes, size_t size, unsigned seed)
{
    for (size_t index = 0; index < size; index++)
    {
        bytes[index] = (unsigned char)((index * 31u + index / 251u + seed) & 0xFFu);
    }
}

static void content_passes_between_programs_on(tb_window_system *system)
{
    static const char text[] = "from another program: na\xC3\xAFve \xE2\x82\xAC";
    unsigned char *const theirs = (unsigned char *)tb_malloc(LARGE_SIZE);
    unsigned char *const ours = (unsigned char *)tb_malloc(LARGE_SIZE);
    const tb_clipboard_item held_items[] = {{TB_CLIPBOARD_TEXT, text, sizeof(text) - 1},
                                            {PRIVATE_FORMAT, theirs, LARGE_SIZE}};
    const tb_clipboard_item our_items[] = {{PRIVATE_FORMAT, ours, LARGE_SIZE}};
    holder held = {.items = held_items, .count = 2};
    tb_thread thread = {0};
    saved_text saved = {0};
    uint64_t before = 0;
    void *bytes = NULL;
    size_t length = 0;
    bool changed = false;
    bool holds = false;

    if (tb_window_system_backend(system) != TB_WINDOW_BACKEND_X11)
    {
        /* Windows and macOS keep the content themselves: one program is as
         * good as two. Wayland's is tested where a compositor has a seat. */
        tb_free(theirs);
        tb_free(ours);
        return;
    }
    fill_large(theirs, LARGE_SIZE, 1);
    fill_large(ours, LARGE_SIZE, 2);
    saved = save_text(system, TB_CLIPBOARD_SYSTEM);
    before = tb_clipboard_change_count(system, TB_CLIPBOARD_SYSTEM);

    tb_thread_create(&thread, hold_the_clipboard, &held);
    holds = wait_for_step(system, &held, HOLDER_HOLDS);
    TB_TEST_EXPECT(holds);
    if (!holds)
    {
        goto done;
    }
    TB_TEST_EXPECT_UINT(held.written, ==, TB_CLIPBOARD_OK);

    /* The other program's copy is noticed, once the events say so. */
    for (int attempt = 0; attempt < 200 && !changed; attempt++)
    {
        tb_window_event event = TB_ZERO;
        while (tb_window_system_poll(system, &event))
        {
        }
        changed = tb_clipboard_change_count(system, TB_CLIPBOARD_SYSTEM) != before;
        tb_window_system_wait(system, 10 * MILLISECOND);
    }
    TB_TEST_EXPECT(changed);

    /* Its text, and its large content, which comes in parts. */
    TB_TEST_EXPECT_UINT(tb_clipboard_query(system, TB_CLIPBOARD_SYSTEM, TB_CLIPBOARD_TEXT), ==,
                        TB_CLIPBOARD_OK);
    TB_TEST_EXPECT_UINT(tb_clipboard_query(system, TB_CLIPBOARD_SYSTEM, TB_CLIPBOARD_PNG), ==,
                        TB_CLIPBOARD_NO_FORMAT);
    TB_TEST_EXPECT_UINT(
        tb_clipboard_read(system, TB_CLIPBOARD_SYSTEM, TB_CLIPBOARD_TEXT, &bytes, &length), ==,
        TB_CLIPBOARD_OK);
    if (bytes != NULL)
    {
        TB_TEST_EXPECT_STRING((const char *)bytes, ==, text);
        tb_free(bytes);
    }
    TB_TEST_EXPECT_UINT(
        tb_clipboard_read(system, TB_CLIPBOARD_SYSTEM, PRIVATE_FORMAT, &bytes, &length), ==,
        TB_CLIPBOARD_OK);
    TB_TEST_EXPECT_UINT(length, ==, LARGE_SIZE);
    if (bytes != NULL && length == LARGE_SIZE)
    {
        TB_TEST_EXPECT(memcmp(bytes, theirs, LARGE_SIZE) == 0);
    }
    tb_free(bytes);
    TB_TEST_EXPECT_UINT(
        tb_clipboard_read(system, TB_CLIPBOARD_SYSTEM, TB_CLIPBOARD_PNG, &bytes, &length), ==,
        TB_CLIPBOARD_NO_FORMAT);

    /* And the other way: what this program copies, the other reads, while
     * this one's events are read. */
    TB_TEST_EXPECT_UINT(tb_clipboard_write(system, TB_CLIPBOARD_SYSTEM, our_items, 1), ==,
                        TB_CLIPBOARD_OK);
    tb_platform_atomic_u32_store(&held.step, HOLDER_ASKED);
    TB_TEST_EXPECT(wait_for_step(system, &held, HOLDER_HAS_READ));
    TB_TEST_EXPECT_UINT(held.read, ==, TB_CLIPBOARD_OK);
    TB_TEST_EXPECT_UINT(held.length, ==, LARGE_SIZE);
    if (held.bytes != NULL && held.length == LARGE_SIZE)
    {
        TB_TEST_EXPECT(memcmp(held.bytes, ours, LARGE_SIZE) == 0);
    }
    tb_free(held.bytes);

done:
    /* The holder looks at its step every time its short wait ends. */
    tb_platform_atomic_u32_store(&held.step, HOLDER_STOP);
    tb_thread_join(&thread);
    restore_text(system, TB_CLIPBOARD_SYSTEM, &saved);
    tb_free(theirs);
    tb_free(ours);
}

TB_TEST(platform_clipboard, content_passes_between_programs)
{
    for_each_backend(content_passes_between_programs_on);
}
