/* The allocator a scheduler is made with (tb_jobs_options::allocator):
 * everything the scheduler allocates for itself comes from it and goes back
 * to it, from whichever thread submits, and the heap gives nothing. */
#include "badger/jobs.h"

#include "badger/memory.h"
#include "badger/platform.h"

#include "badger/test.h"
#include "counting_allocator.h"

#include <stddef.h>
#include <stdint.h>

#define NANOSECONDS_PER_MILLISECOND UINT64_C(1000000)
/* More jobs unfinished at once than a block of the scheduler holds, so that
 * it makes more blocks while its workers run. */
#define MANY_JOBS 3000u
/* Jobs each of which submits jobs of its own, from a worker's thread. */
#define PARENTS 64u
#define CHILDREN 8u

typedef struct family
{
    tb_jobs *jobs;
    tb_platform_atomic_size *ran;
} family;

static void count_one(void *argument)
{
    (void)tb_platform_atomic_size_add(argument, 1);
}

/* A job that submits jobs and waits for them: a worker allocates for the
 * scheduler while other threads do. */
static void have_children(void *argument)
{
    const family *const given = argument;
    tb_job children[CHILDREN] = {0};

    for (size_t index = 0; index < CHILDREN; index++)
    {
        children[index] = tb_jobs_run(given->jobs, count_one, given->ran);
    }
    for (size_t index = 0; index < CHILDREN; index++)
    {
        tb_jobs_wait(given->jobs, children[index]);
    }
    (void)tb_platform_atomic_size_add(given->ran, 1);
}

/* A scheduler that runs thousands of jobs, jobs that wait for others, jobs
 * that wait for their time, a job that repeats, and jobs submitted from its
 * own workers keeps its workers, their queues, and the blocks of its jobs,
 * their dependencies and its timers in the allocator's blocks. The
 * allocator is called from several threads at once, so the case's counts
 * under a lock; every block comes back when the scheduler is destroyed, and
 * the heap gave nothing. */
TB_TEST(jobs_allocator, a_scheduler_takes_its_memory_from_its_allocator)
{
    static tb_job waited[MANY_JOBS] = {0};
    tb_counting_allocator counting = {0};
    const tb_allocator allocator = tb_counting_allocator_start(&counting);
    tb_platform_atomic_size ran = {0};
    family given = {.ran = &ran};
    tb_job gate = {0};

    const size_t heap_before = tb_memory_allocations_made();
    tb_jobs *const jobs =
        tb_jobs_create(&(tb_jobs_options){.worker_count = 3, .allocator = &allocator});
    TB_TEST_REQUIRE_POINTER(jobs, !=, NULL);
    given.jobs = jobs;
    const size_t live_at_rest = tb_counting_allocator_live(&counting);

    /* A job that waits for its time, and thousands that wait for it: they
     * are all unfinished at once, each with a dependency. */
    gate = tb_jobs_submit(jobs,
                          &(tb_job_description){.function = count_one,
                                                .argument = &ran,
                                                .delay_nanoseconds = NANOSECONDS_PER_MILLISECOND});
    for (size_t index = 0; index < MANY_JOBS; index++)
    {
        waited[index] = tb_jobs_submit(jobs, &(tb_job_description){.function = count_one,
                                                                   .argument = &ran,
                                                                   .dependencies = &gate,
                                                                   .dependency_count = 1});
    }
    for (size_t index = 0; index < PARENTS; index++)
    {
        (void)tb_jobs_run(jobs, have_children, &given);
    }
    /* One that repeats until the scheduler is destroyed, and many timers. */
    (void)tb_jobs_submit(
        jobs, &(tb_job_description){.function = count_one,
                                    .argument = &ran,
                                    .interval_nanoseconds = NANOSECONDS_PER_MILLISECOND});
    for (size_t index = 0; index < 100; index++)
    {
        (void)tb_jobs_submit(
            jobs,
            &(tb_job_description){.function = count_one,
                                  .argument = &ran,
                                  .delay_nanoseconds = 3600 * 1000 * NANOSECONDS_PER_MILLISECOND});
    }
    for (size_t index = 0; index < MANY_JOBS; index++)
    {
        tb_jobs_wait(jobs, waited[index]);
    }
    const size_t live_while_used = tb_counting_allocator_live(&counting);

    tb_jobs_destroy(jobs);
    const size_t heap_moved = tb_memory_allocations_made() - heap_before;

    TB_TEST_EXPECT_UINT(tb_platform_atomic_size_load(&ran), >=,
                        1 + MANY_JOBS + PARENTS * (CHILDREN + 1));
    TB_TEST_EXPECT_STRING(tb_counting_allocator_violation(&counting), ==, "none");
    /* The scheduler, its workers and their queues. */
    TB_TEST_EXPECT_UINT(live_at_rest, ==, 3);
    TB_TEST_EXPECT_UINT(live_while_used, >, live_at_rest);
    TB_TEST_EXPECT_UINT(tb_counting_allocator_live(&counting), ==, 0);
    TB_TEST_EXPECT_UINT(tb_counting_allocator_live_bytes(&counting), ==, 0);
    TB_TEST_EXPECT_UINT(heap_moved, ==, tb_counting_allocator_made(&counting));
}

/* Two schedulers with an allocator each keep their memory apart: the work
 * of one leaves the other's count as it was. */
TB_TEST(jobs_allocator, two_schedulers_keep_their_memory_apart)
{
    tb_counting_allocator busy_counting = {0};
    tb_counting_allocator idle_counting = {0};
    const tb_allocator busy_allocator = tb_counting_allocator_start(&busy_counting);
    const tb_allocator idle_allocator = tb_counting_allocator_start(&idle_counting);
    tb_platform_atomic_size ran = {0};

    tb_jobs *const busy =
        tb_jobs_create(&(tb_jobs_options){.worker_count = 2, .allocator = &busy_allocator});
    tb_jobs *const idle =
        tb_jobs_create(&(tb_jobs_options){.worker_count = 2, .allocator = &idle_allocator});
    const size_t idle_made = tb_counting_allocator_made(&idle_counting);
    const size_t busy_at_rest = tb_counting_allocator_live(&busy_counting);

    for (size_t index = 0; index < MANY_JOBS; index++)
    {
        (void)tb_jobs_run(busy, count_one, &ran);
    }
    tb_jobs_wait_all(busy);
    TB_TEST_EXPECT_UINT(tb_platform_atomic_size_load(&ran), ==, MANY_JOBS);
    TB_TEST_EXPECT_UINT(tb_counting_allocator_live(&busy_counting), >, busy_at_rest);
    TB_TEST_EXPECT_UINT(tb_counting_allocator_made(&idle_counting), ==, idle_made);

    tb_jobs_destroy(busy);
    TB_TEST_EXPECT_UINT(tb_counting_allocator_live(&busy_counting), ==, 0);
    TB_TEST_EXPECT_UINT(tb_counting_allocator_made(&idle_counting), ==, idle_made);
    tb_jobs_destroy(idle);
    TB_TEST_EXPECT_UINT(tb_counting_allocator_live(&idle_counting), ==, 0);
    TB_TEST_EXPECT_STRING(tb_counting_allocator_violation(&busy_counting), ==, "none");
    TB_TEST_EXPECT_STRING(tb_counting_allocator_violation(&idle_counting), ==, "none");
}
