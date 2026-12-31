/* The host's target (tb_build_host_target()), which its comment says is
 * thread-safe: threads that ask for it first, at the same moment, each see
 * the whole name, and the same one. ThreadSanitizer is what sees a race in
 * how it is made; without it, the case checks what every thread read. */
#include "badger/test.h"

#include "badger/build.h"
#include "badger/fmt.h"
#include "badger/platform.h"
#include "badger/str.h"
#include "badger/thread.h"

#include <stdbool.h>
#include <stddef.h>

#define TARGET_THREAD_COUNT ((size_t)8)
#define TARGET_CAPACITY ((size_t)32)

typedef struct target_race
{
    tb_platform_atomic_size waiting; /* Threads not yet at the start. */
} target_race;

typedef struct target_reader
{
    target_race *race;
    char seen[TARGET_CAPACITY];
} target_reader;

/* Wait until every thread is ready, so that they ask at once; then copy
 * what was given. */
static void read_the_target(void *argument)
{
    target_reader *const reader = (target_reader *)argument;

    (void)tb_platform_atomic_size_subtract(&reader->race->waiting, 1);
    while (tb_platform_atomic_size_load(&reader->race->waiting) > 0)
    {
    }
    const char *const target = tb_build_host_target();
    (void)tb_fmt_buffer(reader->seen, sizeof(reader->seen), "%s", target);
}

TB_TEST(build_target, threads_that_ask_first_at_once_all_see_the_whole_target)
{
    target_race race = {0};
    target_reader readers[TARGET_THREAD_COUNT] = TB_ZERO;
    tb_thread threads[TARGET_THREAD_COUNT] = TB_ZERO;

    tb_platform_atomic_size_store(&race.waiting, TARGET_THREAD_COUNT);
    for (size_t index = 0; index < TARGET_THREAD_COUNT; index++)
    {
        readers[index].race = &race;
        tb_thread_create(&threads[index], read_the_target, &readers[index]);
    }
    for (size_t index = 0; index < TARGET_THREAD_COUNT; index++)
    {
        tb_thread_join(&threads[index]);
    }
    const char *const target = tb_build_host_target();
    TB_TEST_EXPECT_UINT(tb_str_find_char(target, 0, TB_STR_END, '-'), !=, TB_STR_NOT_FOUND);
    for (size_t index = 0; index < TARGET_THREAD_COUNT; index++)
    {
        TB_TEST_CONTEXT("thread %zu", index);
        TB_TEST_EXPECT_STRING(readers[index].seen, ==, target);
    }
}
