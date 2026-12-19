/* tb_build_host_target() says it is thread-safe. It used to build its
 * string on the first call into a buffer every caller shared, with no lock:
 * two first calls wrote it at once, and a reader could be handed a string
 * partly copied. Here many threads ask at once, each from its first
 * instruction, and every one must be given the whole target; under
 * ThreadSanitizer the same case fails on the unsynchronized write itself. */
#include "tb_test.h"

#include "badger/build.h"
#include "badger/str.h"
#include "badger/thread.h"

#include <stdbool.h>
#include <stddef.h>

enum
{
    TARGET_THREADS = 8,
    TARGET_CALLS = 4000
};

typedef struct target_reader
{
    tb_thread thread;
    const char *first; /* what its first call returned */
    size_t whole;      /* calls that returned a whole target */
    size_t same;       /* calls that returned the first call's string */
} target_reader;

/* Whether a string is `<os>-<arch>` of the operating systems and processors
 * the build knows. */
static bool is_a_target(const char *target)
{
    static const char *const systems[] = {"windows-", "macos-", "linux-"};
    static const char *const processors[] = {"x64", "arm64", "unknown"};

    for (size_t system = 0; system < TB_TEST_COUNT_OF(systems); system++)
    {
        if (!tb_str_starts_with(target, systems[system]))
        {
            continue;
        }
        const char *const processor = target + tb_str_length(systems[system]);
        for (size_t index = 0; index < TB_TEST_COUNT_OF(processors); index++)
        {
            if (tb_str_equal(processor, processors[index]))
            {
                return true;
            }
        }
    }
    return false;
}

static void read_the_target(void *argument)
{
    target_reader *const reader = argument;

    for (size_t call = 0; call < TARGET_CALLS; call++)
    {
        const char *const target = tb_build_host_target();
        if (call == 0)
        {
            reader->first = target;
        }
        reader->whole += is_a_target(target) ? 1u : 0u;
        reader->same += target == reader->first ? 1u : 0u;
    }
}

TB_TEST(build_target, the_host_target_is_whole_for_every_thread_that_asks_at_once)
{
    target_reader readers[TARGET_THREADS] = {0};

    for (size_t index = 0; index < TARGET_THREADS; index++)
    {
        tb_thread_create(&readers[index].thread, read_the_target, &readers[index]);
    }
    for (size_t index = 0; index < TARGET_THREADS; index++)
    {
        tb_thread_join(&readers[index].thread);
    }
    const char *const target = tb_build_host_target();
    TB_TEST_EXPECT(is_a_target(target));
    for (size_t index = 0; index < TARGET_THREADS; index++)
    {
        TB_TEST_CONTEXT("thread %zu", index);
        TB_TEST_EXPECT_UINT(readers[index].whole, ==, TARGET_CALLS);
        TB_TEST_EXPECT_UINT(readers[index].same, ==, TARGET_CALLS);
        TB_TEST_EXPECT_POINTER(readers[index].first, ==, target);
    }
}
