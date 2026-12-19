/* A thread starts with no renderer and no job system: threads and a mutex
 * are all this program names. Four threads each add to a sum the mutex
 * guards, and the sum is what they added. */
#include "badger/thread.h"
#include "badger/fmt.h"

#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>

#define THREAD_COUNT 4
/* How many times each thread adds one to the sum. */
#define ADDITIONS 10000u

/* A sum, and the mutex that guards it. */
typedef struct tally
{
    tb_mutex lock;
    uint64_t sum;
} tally;

static void add_to_tally(void *argument)
{
    tally *const shared = argument;

    for (uint32_t addition = 0; addition < ADDITIONS; addition++)
    {
        tb_mutex_lock(&shared->lock);
        shared->sum++;
        tb_mutex_unlock(&shared->lock);
    }
}

int main(void)
{
    tb_thread threads[THREAD_COUNT] = {0};
    tally shared = {0};

    for (size_t index = 0; index < THREAD_COUNT; index++)
    {
        tb_thread_create(&threads[index], add_to_tally, &shared);
    }
    for (size_t index = 0; index < THREAD_COUNT; index++)
    {
        tb_thread_join(&threads[index]);
    }
    if (shared.sum != (uint64_t)THREAD_COUNT * ADDITIONS)
    {
        (void)tb_fmt_print_error("isolation_thread: the threads added %llu, not %llu\n",
                                 (unsigned long long)shared.sum,
                                 (unsigned long long)THREAD_COUNT * ADDITIONS);
        return EXIT_FAILURE;
    }
    (void)tb_fmt_print("isolation_thread: %d threads added %llu\n", THREAD_COUNT,
                       (unsigned long long)shared.sum);
    return EXIT_SUCCESS;
}
