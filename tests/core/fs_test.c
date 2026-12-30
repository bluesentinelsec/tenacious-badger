#include "badger/assert.h"
#include "badger/fs.h"
#include "badger/platform.h"
#include "badger/str.h"
#include "badger/test.h"
#include "badger/thread.h"
#include "test_allocator.h"
#include <string.h>

static tb_path_view view(const char *text)
{
    return TB_LITERAL(tb_path_view){text, tb_str_length(text)};
}
static void make_fixture(char *root, size_t root_capacity, char *path, size_t path_capacity)
{
    size_t required = {0};
    TB_TEST_REQUIRE_UINT(tb_fs_temp_directory(TB_LITERAL(tb_path_view){0}, root, root_capacity), ==,
                         TB_FS_OK);
    TB_TEST_REQUIRE_UINT(tb_path_join(tb_fs_native_style(), view(root), view("payload.bin"), path,
                                      path_capacity, &required),
                         ==, TB_PATH_OK);
}
TB_TEST(core_files, whole_file_roundtrips_limits_and_allocator_ownership)
{
    char root[32768] = {0};
    char path[32768] = {0};
    unsigned char payload[8193] = {0};
    tb_test_allocator tracker = TB_ZERO;
    tb_allocator allocator = {0};
    allocator = tb_test_allocator_start(&tracker);
    make_fixture(root, sizeof(root), path, sizeof(path));
    tb_test_random_bytes(payload, sizeof(payload));
    for (size_t trial = {0}; trial < 24; trial++)
    {
        size_t length = {0};
        tb_fs_buffer content = {0};
        length = trial == 0 ? 0 : (size_t)tb_test_random_below(sizeof(payload));
        /* Cached and flushed writes alike are read back at once. */
        if (trial % 2 == 0)
        {
            TB_TEST_REQUIRE_UINT(tb_fs_write_file(view(path), payload, length), ==, TB_FS_OK);
        }
        else
        {
            TB_TEST_REQUIRE_UINT(tb_fs_write_file_cached(view(path), payload, length), ==,
                                 TB_FS_OK);
        }
        TB_TEST_REQUIRE_UINT(tb_fs_read_file(view(path), &allocator, length, &content), ==,
                             TB_FS_OK);
        TB_TEST_EXPECT_UINT(content.length, ==, length);
        TB_TEST_EXPECT(memcmp(content.data, payload, length) == 0);
        TB_TEST_EXPECT_UINT(content.data[length], ==, 0);
        TB_TEST_EXPECT(tb_test_allocator_owns(&tracker, content.data, content.capacity));
        tb_fs_buffer_free(&content);
        tb_fs_buffer_free(&content);
        TB_TEST_EXPECT_POINTER(content.data, ==, NULL);
        if (length != 0)
        {
            TB_TEST_EXPECT_UINT(tb_fs_read_file(view(path), &allocator, length - 1, &content), ==,
                                TB_FS_TOO_LARGE);
            TB_TEST_EXPECT_POINTER(content.data, ==, NULL);
        }
    }
    {
        tb_fs_buffer content = {0};
        tb_test_allocator_fail_after(&tracker, 0);
        TB_TEST_EXPECT_UINT(tb_fs_read_file(view(path), &allocator, SIZE_MAX, &content), ==,
                            TB_FS_NO_MEMORY);
        TB_TEST_EXPECT_POINTER(content.data, ==, NULL);
        TB_TEST_EXPECT_UINT(content.capacity, ==, 0);
    }
    TB_TEST_EXPECT_UINT(tracker.live_block_count, ==, 0);
    TB_TEST_EXPECT_STRING(tracker.first_violation, ==, "none");
    TB_TEST_EXPECT_UINT(tb_fs_remove(view(path)), ==, TB_FS_OK);
    TB_TEST_EXPECT_UINT(tb_fs_remove(view(root)), ==, TB_FS_OK);
}

typedef struct growing_file
{
    tb_allocator delegate;
    const char *path;
    bool changed;
    tb_fs_result result;
} growing_file;
static void *grow_during_allocation(void *context, void *memory, size_t old_size, size_t new_size,
                                    size_t alignment)
{
    growing_file *state = NULL;
    state = (growing_file *)context;
    if (!state->changed && new_size != 0)
    {
        state->changed = true;
        state->result = tb_fs_write_file(view(state->path), "longer file data", 16);
    }
    return state->delegate.function(state->delegate.context, memory, old_size, new_size, alignment);
}
TB_TEST(core_files, growth_after_size_query_obeys_limit_and_cleans_failed_reallocation)
{
    char root[32768] = {0};
    char path[32768] = {0};
    make_fixture(root, sizeof(root), path, sizeof(path));
    for (size_t scenario = {0}; scenario < 3; scenario++)
    {
        tb_test_allocator tracker = TB_ZERO;
        growing_file growing = TB_ZERO;
        tb_allocator allocator = {0};
        tb_fs_buffer content = {0};
        growing.delegate = tb_test_allocator_start(&tracker);
        growing.path = path;
        allocator.function = grow_during_allocation;
        allocator.context = &growing;
        if (scenario == 2)
        {
            tb_test_allocator_fail_after(&tracker, 1);
        }
        TB_TEST_REQUIRE_UINT(tb_fs_write_file(view(path), "x", 1), ==, TB_FS_OK);
        if (scenario == 0)
        {
            TB_TEST_REQUIRE_UINT(tb_fs_read_file(view(path), &allocator, 100, &content), ==,
                                 TB_FS_OK);
            TB_TEST_EXPECT_UINT(content.length, ==, 16);
            TB_TEST_EXPECT(memcmp(content.data, "longer file data", 16) == 0);
        }
        else
        {
            TB_TEST_EXPECT_UINT(
                tb_fs_read_file(view(path), &allocator, scenario == 1 ? 8 : 100, &content), ==,
                scenario == 1 ? TB_FS_TOO_LARGE : TB_FS_NO_MEMORY);
            TB_TEST_EXPECT_POINTER(content.data, ==, NULL);
        }
        TB_TEST_EXPECT_UINT(growing.result, ==, TB_FS_OK);
        tb_fs_buffer_free(&content);
        TB_TEST_EXPECT_UINT(tracker.live_block_count, ==, 0);
        TB_TEST_EXPECT_STRING(tracker.first_violation, ==, "none");
    }
    TB_TEST_EXPECT_UINT(tb_fs_remove(view(path)), ==, TB_FS_OK);
    TB_TEST_EXPECT_UINT(tb_fs_remove(view(root)), ==, TB_FS_OK);
}
TB_TEST(core_files, directory_creation_and_replacement_report_bad_inputs)
{
    char root[32768] = {0};
    char path[32768] = {0};
    char nested[32768] = {0};
    size_t required = {0};
    tb_fs_buffer content = {0};
    make_fixture(root, sizeof(root), path, sizeof(path));
    TB_TEST_REQUIRE_UINT(tb_path_join(tb_fs_native_style(), view(root), view("a/b"), nested,
                                      sizeof(nested), &required),
                         ==, TB_PATH_OK);
    TB_TEST_EXPECT_UINT(tb_fs_make_directories(view(nested)), ==, TB_FS_OK);
    TB_TEST_EXPECT_UINT(tb_fs_make_directories(view(nested)), ==, TB_FS_OK);
    TB_TEST_EXPECT_UINT(tb_fs_remove(view(nested)), ==, TB_FS_OK);
    TB_TEST_REQUIRE_UINT(
        tb_path_parent(tb_fs_native_style(), view(nested), nested, sizeof(nested), &required), ==,
        TB_PATH_OK);
    TB_TEST_EXPECT_UINT(tb_fs_remove(view(nested)), ==, TB_FS_OK);
    TB_TEST_EXPECT_UINT(tb_fs_replace_file(view(path), "new", 3), ==, TB_FS_OK);
    TB_TEST_EXPECT_UINT(tb_fs_make_directories(view(path)), ==, TB_FS_NOT_DIRECTORY);
    TB_TEST_EXPECT_UINT(tb_fs_read_file(view(root), NULL, 100, &content), ==, TB_FS_IS_DIRECTORY);
    TB_TEST_REQUIRE_UINT(tb_fs_read_file(view(path), NULL, 100, &content), ==, TB_FS_OK);
    TB_TEST_EXPECT_STRING((const char *)content.data, ==, "new");
    tb_fs_buffer_free(&content);
    TB_TEST_EXPECT_UINT(tb_fs_replace_file(view(root), "new", 3), !=, TB_FS_OK);
    TB_TEST_EXPECT_UINT(tb_fs_replace_file(view("."), "new", 3), ==, TB_FS_INVALID);
    TB_TEST_EXPECT_UINT(tb_fs_replace_file(view(".."), "new", 3), ==, TB_FS_INVALID);
    TB_TEST_EXPECT_UINT(tb_fs_replace_file(view(""), "new", 3), ==, TB_FS_INVALID);
    TB_TEST_EXPECT_UINT(tb_fs_replace_file_cached(view(".."), "new", 3), ==, TB_FS_INVALID);
    TB_TEST_EXPECT_UINT(tb_fs_replace_file_cached(view(path), "newer", 5), ==, TB_FS_OK);
    TB_TEST_REQUIRE_UINT(tb_fs_read_file(view(path), NULL, 100, &content), ==, TB_FS_OK);
    TB_TEST_EXPECT_STRING((const char *)content.data, ==, "newer");
    tb_fs_buffer_free(&content);
    TB_TEST_EXPECT_UINT(tb_fs_replace_file(view("bad\xFF"), "new", 3), ==, TB_FS_INVALID);
    TB_TEST_EXPECT_UINT(tb_fs_make_directories(view("bad\xFF")), ==, TB_FS_INVALID);
    TB_TEST_EXPECT_UINT(tb_fs_make_directories(view("")), ==, TB_FS_INVALID);
    TB_TEST_EXPECT_UINT(tb_fs_remove(view(path)), ==, TB_FS_OK);
    TB_TEST_EXPECT_UINT(tb_fs_read_file(view(path), NULL, 100, &content), ==, TB_FS_NOT_FOUND);
    TB_TEST_EXPECT_UINT(tb_fs_remove(view(root)), ==, TB_FS_OK);
}

typedef struct replacement_reader
{
    const char *path;
    tb_platform_atomic_u32 stop;
    tb_mutex start_lock;
    tb_condition ready;
    bool started;
    /* Reads that gave something other than one whole payload: part of one,
     * or two mixed. This is what a replacement must never show. */
    size_t torn;
    /* Reads that found no file or were refused. Windows' rename is not
     * atomic to a thread that looks the name up at that instant, so a
     * reader tries again, as tb_fs_replace_file() says. */
    size_t refused;
    /* Times the file stayed out of reach for longer than a reader waits. */
    size_t lost;
    uint64_t refused_since; /* When the refusals now running began; 0 for none. */
    size_t reads;
} replacement_reader;

/* How long a reader keeps trying a file that is being replaced. A
 * replacement takes microseconds; this is far beyond a busy machine's
 * longest pause, and short enough to end a test that would hang. */
#define REPLACEMENT_READER_PATIENCE_NANOSECONDS UINT64_C(5000000000)

static void read_during_replacement(void *context)
{
    replacement_reader *reader = NULL;
    reader = (replacement_reader *)context;
    while (tb_platform_atomic_u32_load(&reader->stop) == 0)
    {
        tb_fs_buffer content = {0};
        tb_fs_result result = TB_ZERO;
        result = tb_fs_read_file(view(reader->path), NULL, 4096, &content);
        if (result != TB_FS_OK)
        {
            const uint64_t now = tb_platform_clock_nanoseconds();

            reader->refused++;
            if (reader->refused_since == 0)
            {
                reader->refused_since = now;
            }
            else if (now - reader->refused_since > REPLACEMENT_READER_PATIENCE_NANOSECONDS)
            {
                reader->lost++;
                reader->refused_since = 0;
            }
        }
        else if (content.length != 4096)
        {
            reader->refused_since = 0;
            reader->torn++;
        }
        else
        {
            unsigned char first = {0};
            reader->refused_since = 0;
            first = content.data[0];
            if (first != 'a' && first != 'b')
            {
                reader->torn++;
            }
            for (size_t index = {0}; index < content.length; index++)
            {
                if (content.data[index] != first)
                {
                    reader->torn++;
                    break;
                }
            }
        }
        tb_fs_buffer_free(&content);
        reader->reads++;
        tb_mutex_lock(&reader->start_lock);
        reader->started = true;
        tb_condition_wake_one(&reader->ready);
        tb_mutex_unlock(&reader->start_lock);
    }
}
TB_TEST(core_files, concurrent_readers_never_observe_partial_atomic_replacements)
{
    char root[32768] = {0};
    char path[32768] = {0};
    char payload[4096] = {0};
    replacement_reader reader = {0};
    tb_thread thread = {0};
    size_t failures = {0};
    make_fixture(root, sizeof(root), path, sizeof(path));
    memset(payload, 'a', sizeof(payload));
    TB_TEST_REQUIRE_UINT(tb_fs_replace_file(view(path), payload, sizeof(payload)), ==, TB_FS_OK);
    reader.path = path;
    tb_thread_create(&thread, read_during_replacement, &reader);
    tb_mutex_lock(&reader.start_lock);
    while (!reader.started)
    {
        tb_condition_wait(&reader.ready, &reader.start_lock);
    }
    tb_mutex_unlock(&reader.start_lock);
    /* A replacement left in the system's cache is as whole to a reader as a
     * flushed one: every fourth round is cached. */
    for (size_t round = {0}; round < 200; round++)
    {
        tb_fs_result result = TB_ZERO;
        memset(payload, round % 2 == 0 ? 'b' : 'a', sizeof(payload));
        if (round % 4 == 3)
        {
            result = tb_fs_replace_file_cached(view(path), payload, sizeof(payload));
        }
        else
        {
            result = tb_fs_replace_file(view(path), payload, sizeof(payload));
        }
        if (result != TB_FS_OK)
        {
            failures++;
        }
    }
    tb_platform_atomic_u32_store(&reader.stop, 1);
    tb_thread_join(&thread);
    TB_TEST_EXPECT_UINT(failures, ==, 0);
    /* No read ever gave part of a payload, and no reader that kept trying
     * was left without the file. */
    TB_TEST_EXPECT_UINT(reader.torn, ==, 0);
    TB_TEST_EXPECT_UINT(reader.lost, ==, 0);
    TB_TEST_EXPECT(reader.reads > 0);
    TB_TEST_EXPECT_UINT(tb_fs_remove(view(path)), ==, TB_FS_OK);
    TB_TEST_EXPECT_UINT(tb_fs_remove(view(root)), ==, TB_FS_OK);
}

static void invalid_file_helper_contract(void *context)
{
    size_t choice = {0};
    tb_fs_buffer buffer = {0};
    choice = *(const size_t *)context;
    switch (choice)
    {
    case 0:
        (void)tb_fs_read_file(view("x"), NULL, 1, NULL);
        break;
    case 1:
        buffer.length = 1;
        (void)tb_fs_read_file(view("x"), NULL, 1, &buffer);
        break;
    case 2:
        tb_fs_buffer_free(NULL);
        break;
    case 3:
        (void)tb_fs_write_file(view("x"), NULL, 1);
        break;
    case 4:
        (void)tb_fs_replace_file(view("x"), NULL, 1);
        break;
    case 5:
        (void)tb_fs_make_directories(TB_LITERAL(tb_path_view){NULL, 1});
        break;
    case 6:
        (void)tb_fs_write_file_cached(view("x"), NULL, 1);
        break;
    case 7:
        (void)tb_fs_replace_file_cached(view("x"), NULL, 1);
        break;
    default:
        break;
    }
}
TB_TEST(core_files, helper_required_pointers_and_empty_output_are_contracts)
{
    if (!tb_assert_library_enabled())
    {
        TB_TEST_SKIP("assertions disabled");
    }
    for (size_t choice = {0}; choice < 8; choice++)
    {
        TB_TEST_EXPECT_TRAP(invalid_file_helper_contract, &choice, "assertion failed");
    }
}

/* What makes a file appear a moment after a reader first looks for it, as
 * a replacement on Windows gives a name back. */
typedef struct late_writer
{
    const char *path;
    tb_fs_result result;
} late_writer;

/* Long enough that the reader has looked and missed before the file is
 * there. */
#define LATE_WRITER_DELAY_NANOSECONDS UINT64_C(50000000)
/* Far beyond a busy machine's longest pause, so that only a reader that does
 * not try again misses the file. */
#define PATIENT_TOTAL_NANOSECONDS UINT64_C(10000000000)

static void write_late(void *context)
{
    late_writer *const writer = (late_writer *)context;

    tb_platform_sleep(LATE_WRITER_DELAY_NANOSECONDS);
    writer->result = tb_fs_replace_file(view(writer->path), "late", 4);
}

/* A file read because it changed is tried again while it is out of reach,
 * and read once it is back (#751). The primitive, asked the same, reports
 * at once that there is no file: it never tries again. */
TB_TEST(core_files, a_changed_file_out_of_reach_for_a_moment_is_read_when_it_is_back)
{
    char root[32768] = {0};
    char path[32768] = {0};
    tb_fs_buffer content = {0};
    tb_thread thread = {0};
    late_writer writer = {0};
    const tb_fs_retry_options patient = {.total_nanoseconds = PATIENT_TOTAL_NANOSECONDS,
                                         .interval_nanoseconds = UINT64_C(1000000)};

    make_fixture(root, sizeof(root), path, sizeof(path));
    TB_TEST_EXPECT_UINT(tb_fs_read_file(view(path), NULL, 100, &content), ==, TB_FS_NOT_FOUND);
    writer.path = path;
    tb_thread_create(&thread, write_late, &writer);
    TB_TEST_EXPECT_UINT(tb_fs_read_changed_file(view(path), NULL, 100, &patient, &content), ==,
                        TB_FS_OK);
    tb_thread_join(&thread);
    TB_TEST_EXPECT_UINT(writer.result, ==, TB_FS_OK);
    TB_TEST_EXPECT_UINT(content.length, ==, 4);
    TB_TEST_EXPECT(content.data != NULL && memcmp(content.data, "late", 4) == 0);
    tb_fs_buffer_free(&content);
    TB_TEST_EXPECT_UINT(tb_fs_remove(view(path)), ==, TB_FS_OK);
    TB_TEST_EXPECT_UINT(tb_fs_remove(view(root)), ==, TB_FS_OK);
}

/* A file that stays gone is reported gone once the time to try again has
 * passed, and no sooner; a failure that is not a file out of reach is
 * reported at once, however long the caller would wait. */
TB_TEST(core_files, a_changed_file_that_stays_out_of_reach_is_reported_after_its_time)
{
    char root[32768] = {0};
    char path[32768] = {0};
    tb_fs_buffer content = {0};
    const tb_fs_retry_options forever = {.total_nanoseconds = UINT64_MAX};
    uint64_t start = 0;

    make_fixture(root, sizeof(root), path, sizeof(path));
    start = tb_platform_clock_nanoseconds();
    TB_TEST_EXPECT_UINT(tb_fs_read_changed_file(view(path), NULL, 100, NULL, &content), ==,
                        TB_FS_NOT_FOUND);
    TB_TEST_EXPECT(tb_platform_clock_nanoseconds() - start >= TB_FS_RETRY_TOTAL_DEFAULT);
    TB_TEST_EXPECT(content.data == NULL);

    /* Too large is no replacement in progress: waiting would not change it. */
    TB_TEST_REQUIRE_UINT(tb_fs_write_file(view(path), "too long", 8), ==, TB_FS_OK);
    TB_TEST_EXPECT_UINT(tb_fs_read_changed_file(view(path), NULL, 2, &forever, &content), ==,
                        TB_FS_TOO_LARGE);
    TB_TEST_EXPECT_UINT(tb_fs_read_changed_file(view(path), NULL, 100, &forever, &content), ==,
                        TB_FS_OK);
    TB_TEST_EXPECT_UINT(content.length, ==, 8);
    tb_fs_buffer_free(&content);
    TB_TEST_EXPECT_UINT(tb_fs_remove(view(path)), ==, TB_FS_OK);
    TB_TEST_EXPECT_UINT(tb_fs_remove(view(root)), ==, TB_FS_OK);
}
