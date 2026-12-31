/* The pipes of the Wayland clipboard, with no compositor: content another
 * program holds is read from a pipe to its end without holding the thread,
 * and content this program holds is written into another program's pipe.
 * The other program is the case itself, or a thread of it. What is checked
 * is what goes wrong between programs: one that stops sending, one that
 * sends too much, and one that goes away before it has read everything,
 * which must not end this program with a signal. */
#if !defined(_GNU_SOURCE)
#define _GNU_SOURCE
#endif
#include "platform/linux/window_linux.h"

#include "badger/memory.h"
#include "badger/thread.h"

#include "badger/language.h"
#include "badger/test.h"

#include <string.h>
#include <unistd.h>

#define MILLISECOND (UINT64_C(1000000))

/* Long enough for a slow machine; a case that passes never waits it out. */
#define PATIENCE (UINT64_C(10000) * MILLISECOND)

static void fill(char *bytes, size_t size)
{
    for (size_t index = 0; index < size; index++)
    {
        bytes[index] = (char)('a' + (index * 7u + index / 4096u) % 26u);
    }
}

/* What fits in a pipe is written at once, and read back whole. */
TB_TEST(platform_linux_clipboard, a_pipe_carries_content_to_its_end)
{
    tb_linux_waker ends = {-1, -1};
    tb_clipboard_incoming incoming = TB_ZERO;
    size_t length = 0;
    char *bytes = NULL;

    TB_TEST_REQUIRE(tb_linux_waker_open(&ends));
    /* The writer closes its end when it is done, which is the reader's end
     * of file. */
    TB_TEST_EXPECT(tb_linux_write_all(ends.write_end, "copied \xE2\x9C\x93", 10, PATIENCE));
    tb_clipboard_incoming_begin(&incoming, TB_CLIPBOARD_TRANSFER_LIMIT);
    TB_TEST_EXPECT(tb_linux_read_all(ends.read_end, -1, NULL, NULL, PATIENCE, &incoming));
    bytes = (char *)tb_clipboard_incoming_take(&incoming, &length);
    TB_TEST_REQUIRE_POINTER(bytes, !=, NULL);
    TB_TEST_EXPECT_UINT(length, ==, 10);
    TB_TEST_EXPECT_STRING(bytes, ==, "copied \xE2\x9C\x93");
    tb_free(bytes);
    (void)close(ends.read_end);

    /* Content of no bytes is an end of file at once. */
    TB_TEST_REQUIRE(tb_linux_waker_open(&ends));
    TB_TEST_EXPECT(tb_linux_write_all(ends.write_end, NULL, 0, PATIENCE));
    tb_clipboard_incoming_begin(&incoming, TB_CLIPBOARD_TRANSFER_LIMIT);
    TB_TEST_EXPECT(tb_linux_read_all(ends.read_end, -1, NULL, NULL, PATIENCE, &incoming));
    bytes = (char *)tb_clipboard_incoming_take(&incoming, &length);
    TB_TEST_REQUIRE_POINTER(bytes, !=, NULL);
    TB_TEST_EXPECT_UINT(length, ==, 0);
    tb_free(bytes);
    (void)close(ends.read_end);
}

typedef struct writer
{
    int descriptor;
    const char *bytes;
    size_t length;
    bool wrote_all;
} writer;

static void write_from_a_thread(void *argument)
{
    writer *const writing = (writer *)argument;

    writing->wrote_all =
        tb_linux_write_all(writing->descriptor, writing->bytes, writing->length, PATIENCE);
}

/* Content many times larger than a pipe holds passes while the reader
 * reads, as it does between two programs. */
TB_TEST(platform_linux_clipboard, content_larger_than_a_pipe_passes_between_threads)
{
    enum
    {
        SIZE = 3 * 1024 * 1024 + 17
    };
    tb_linux_waker ends = {-1, -1};
    tb_clipboard_incoming incoming = TB_ZERO;
    char *const content = (char *)tb_malloc(SIZE);
    writer writing = {.bytes = content, .length = SIZE};
    tb_thread thread = {0};
    size_t length = 0;
    char *bytes = NULL;
    bool whole = false;

    fill(content, SIZE);
    TB_TEST_REQUIRE(tb_linux_waker_open(&ends));
    writing.descriptor = ends.write_end;
    tb_thread_create(&thread, write_from_a_thread, &writing);
    tb_clipboard_incoming_begin(&incoming, TB_CLIPBOARD_TRANSFER_LIMIT);
    whole = tb_linux_read_all(ends.read_end, -1, NULL, NULL, PATIENCE, &incoming);
    tb_thread_join(&thread);
    TB_TEST_EXPECT(whole);
    TB_TEST_EXPECT(writing.wrote_all);
    bytes = (char *)tb_clipboard_incoming_take(&incoming, &length);
    TB_TEST_EXPECT_UINT(length, ==, SIZE);
    if (bytes != NULL && length == SIZE)
    {
        TB_TEST_EXPECT(memcmp(bytes, content, SIZE) == 0);
    }
    tb_free(bytes);
    tb_free(content);
    (void)close(ends.read_end);
}

typedef struct pumped
{
    tb_linux_waker *other;
    size_t calls;
} pumped;

static void count_and_drain(void *context)
{
    pumped *const pump = (pumped *)context;

    /* What the window system's pump does: read what woke it. */
    (void)tb_linux_waker_drain(pump->other);
    pump->calls++;
}

/* A holder that sends nothing is given up on, and the window system's
 * events are read while it is waited for. */
TB_TEST(platform_linux_clipboard, a_holder_that_stops_sending_is_given_up_on)
{
    tb_linux_waker ends = {-1, -1};
    tb_linux_waker other = {-1, -1};
    tb_clipboard_incoming incoming = TB_ZERO;
    pumped pump = {.other = &other};
    size_t length = 0;

    TB_TEST_REQUIRE(tb_linux_waker_open(&ends));
    TB_TEST_REQUIRE(tb_linux_waker_open(&other));
    /* The second descriptor has something to read, once: the pump is called
     * for it, once. */
    tb_linux_waker_wake(&other);
    tb_clipboard_incoming_begin(&incoming, TB_CLIPBOARD_TRANSFER_LIMIT);
    TB_TEST_EXPECT(!tb_linux_read_all(ends.read_end, other.read_end, count_and_drain, &pump,
                                      50 * MILLISECOND, &incoming));
    TB_TEST_EXPECT_UINT(pump.calls, ==, 1);
    TB_TEST_EXPECT(!tb_clipboard_incoming_finished(&incoming));
    TB_TEST_EXPECT_POINTER(tb_clipboard_incoming_take(&incoming, &length), ==, NULL);
    tb_clipboard_incoming_free(&incoming);
    tb_linux_waker_close(&ends);
    tb_linux_waker_close(&other);
}

/* More than the limit is too large, and is not kept. */
TB_TEST(platform_linux_clipboard, content_over_the_limit_is_refused)
{
    tb_linux_waker ends = {-1, -1};
    tb_clipboard_incoming incoming = TB_ZERO;
    char content[200] = {0};

    fill(content, sizeof(content));
    TB_TEST_REQUIRE(tb_linux_waker_open(&ends));
    TB_TEST_EXPECT(tb_linux_write_all(ends.write_end, content, sizeof(content), PATIENCE));
    tb_clipboard_incoming_begin(&incoming, 64);
    TB_TEST_EXPECT(!tb_linux_read_all(ends.read_end, -1, NULL, NULL, PATIENCE, &incoming));
    TB_TEST_EXPECT_UINT(incoming.state, ==, TB_CLIPBOARD_INCOMING_TOO_LARGE);
    TB_TEST_EXPECT_POINTER(incoming.bytes, ==, NULL);
    (void)close(ends.read_end);
}

/* A reader that goes away, or that stops reading, costs this program
 * nothing but the content: no signal ends it, and it does not wait
 * forever. */
TB_TEST(platform_linux_clipboard, a_reader_that_goes_away_does_not_end_the_program)
{
    enum
    {
        SIZE = 1024 * 1024
    };
    tb_linux_waker ends = {-1, -1};
    char *const content = (char *)tb_malloc(SIZE);

    fill(content, SIZE);
    /* Gone before anything was written. */
    TB_TEST_REQUIRE(tb_linux_waker_open(&ends));
    (void)close(ends.read_end);
    TB_TEST_EXPECT(!tb_linux_write_all(ends.write_end, content, SIZE, PATIENCE));

    /* There, but not reading: the pipe fills, and the writer gives up. */
    TB_TEST_REQUIRE(tb_linux_waker_open(&ends));
    TB_TEST_EXPECT(!tb_linux_write_all(ends.write_end, content, SIZE, 50 * MILLISECOND));
    (void)close(ends.read_end);

    /* The program is still here, and a pipe still works. */
    TB_TEST_REQUIRE(tb_linux_waker_open(&ends));
    TB_TEST_EXPECT(tb_linux_write_all(ends.write_end, "after", 5, PATIENCE));
    (void)close(ends.read_end);
    tb_free(content);
}
