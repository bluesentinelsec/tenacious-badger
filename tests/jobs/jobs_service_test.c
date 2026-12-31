/* What a long-running service asks of the job system: jobs that are
 * cancelled, that say how they ended, that run later or again and again,
 * waits with a limit, and a bound on how much work is held.
 *
 * Time in these cases is the system's, so they assert only what holds
 * however slow the machine is: a job never runs before its time, and what
 * must happen does happen within a generous limit. None asserts that
 * something has not happened yet after a fixed wait. */
#include "badger/assert.h"
#include "badger/jobs.h"
#include "badger/memory.h"
#include "badger/platform.h"
#include "badger/thread.h"

#include "badger/test.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define NANOSECONDS_PER_MILLISECOND UINT64_C(1000000)
#define NANOSECONDS_PER_SECOND UINT64_C(1000000000)

/* How long a case waits for what must happen before it says it did not. */
#define PATIENCE_NANOSECONDS (UINT64_C(20) * NANOSECONDS_PER_SECOND)

/* A time no case waits for: a job that is due then is never due. */
#define AN_HOUR (UINT64_C(3600) * NANOSECONDS_PER_SECOND)

/* ---------------------------------------------------------------------------
 * Helpers.
 * ------------------------------------------------------------------------- */

static tb_jobs *create_with_workers(size_t worker_count)
{
    const tb_jobs_options options = {.worker_count = worker_count};

    return tb_jobs_create(&options);
}

static void count_one(void *argument)
{
    (void)tb_platform_atomic_size_add((tb_platform_atomic_size *)argument, 1);
}

/* Waits, without running jobs, until a count reaches a value. Returns false
 * when it has not in all the time it could take. */
static bool reaches(const tb_platform_atomic_size *count, size_t value)
{
    const uint64_t start = tb_platform_clock_nanoseconds();

    while (tb_platform_atomic_size_load(count) < value)
    {
        if (tb_platform_clock_nanoseconds() - start > PATIENCE_NANOSECONDS)
        {
            return false;
        }
        tb_platform_sleep(NANOSECONDS_PER_MILLISECOND);
    }
    return true;
}

/* Waits, without running jobs, until a job has finished: the workers alone
 * must do it. */
static bool finishes_without_help(tb_jobs *jobs, tb_job job)
{
    const uint64_t start = tb_platform_clock_nanoseconds();

    while (!tb_jobs_is_finished(jobs, job))
    {
        if (tb_platform_clock_nanoseconds() - start > PATIENCE_NANOSECONDS)
        {
            return false;
        }
        tb_platform_sleep(NANOSECONDS_PER_MILLISECOND);
    }
    return true;
}

/* A place where jobs stop until the case lets them go. A scheduler with one
 * worker whose worker is here runs nothing else, unless the case's own
 * thread waits. */
typedef struct gate
{
    tb_mutex lock;       /* Guards `is_open`. */
    tb_condition opened; /* Woken when `is_open` becomes true. */
    bool is_open;
    tb_platform_atomic_size arrived; /* Jobs that have reached the gate. */
} gate;

static void wait_at_the_gate(void *argument)
{
    gate *const barrier = (gate *)argument;

    (void)tb_platform_atomic_size_add(&barrier->arrived, 1);
    tb_mutex_lock(&barrier->lock);
    while (!barrier->is_open)
    {
        tb_condition_wait(&barrier->opened, &barrier->lock);
    }
    tb_mutex_unlock(&barrier->lock);
}

static void open_the_gate(gate *barrier)
{
    tb_mutex_lock(&barrier->lock);
    barrier->is_open = true;
    tb_condition_wake_all(&barrier->opened);
    tb_mutex_unlock(&barrier->lock);
}

/* Stops the one worker of a scheduler at a gate, and returns the job that
 * holds it there. */
static tb_job hold_the_worker(tb_jobs *jobs, gate *barrier)
{
    const tb_job held = tb_jobs_run(jobs, wait_at_the_gate, barrier);

    TB_TEST_REQUIRE(reaches(&barrier->arrived, 1));
    return held;
}

/* ---------------------------------------------------------------------------
 * Cancelling.
 * ------------------------------------------------------------------------- */

/* A job that is cancelled while it waits its turn is finished without its
 * function being called, and its outcome says why. */
TB_TEST(jobs_cancel, a_job_cancelled_before_it_starts_never_runs)
{
    tb_jobs *const jobs = create_with_workers(1);
    gate barrier = TB_ZERO;
    tb_platform_atomic_size count = {0};
    tb_job_outcome outcome = TB_ZERO;
    tb_jobs_counts counts = {0};
    const tb_job_description description = {
        .function = count_one, .argument = &count, .outcome = &outcome};
    tb_job held = {0};
    tb_job job = {0};

    held = hold_the_worker(jobs, &barrier);
    job = tb_jobs_submit(jobs, &description);
    TB_TEST_EXPECT(tb_jobs_cancel(jobs, job));
    TB_TEST_EXPECT(!tb_jobs_is_finished(jobs, job));
    open_the_gate(&barrier);
    tb_jobs_wait(jobs, job);
    tb_jobs_wait(jobs, held);

    TB_TEST_EXPECT_UINT(tb_platform_atomic_size_load(&count), ==, 0);
    TB_TEST_EXPECT_UINT(outcome.status, ==, TB_JOB_CANCELLED);
    TB_TEST_EXPECT_INT(outcome.value, ==, 0);
    /* A job is counted as finished a moment after those that wait for it
     * are let go. */
    tb_jobs_wait_all(jobs);
    tb_jobs_get_counts(jobs, &counts);
    TB_TEST_EXPECT_UINT(counts.cancelled, ==, 1);
    TB_TEST_EXPECT_UINT(counts.unfinished, ==, 0);
    tb_jobs_destroy(jobs);
}

/* A plain job, of which nothing was asked when it was submitted, is
 * cancelled by its handle like any other. */
TB_TEST(jobs_cancel, a_job_with_no_outcome_is_cancelled_by_its_handle)
{
    tb_jobs *const jobs = create_with_workers(1);
    gate barrier = TB_ZERO;
    tb_platform_atomic_size count = {0};
    tb_job held = {0};
    tb_job job = {0};

    held = hold_the_worker(jobs, &barrier);
    job = tb_jobs_run(jobs, count_one, &count);
    TB_TEST_EXPECT(tb_jobs_cancel(jobs, job));
    open_the_gate(&barrier);
    tb_jobs_wait(jobs, job);
    tb_jobs_wait(jobs, held);
    TB_TEST_EXPECT_UINT(tb_platform_atomic_size_load(&count), ==, 0);
    tb_jobs_destroy(jobs);
}

/* There is nothing to ask of a job that has finished, or of no job: the
 * answer says so, and the job that has the slot now is left alone. */
TB_TEST(jobs_cancel, cancelling_a_finished_job_or_no_job_does_nothing)
{
    tb_jobs *const jobs = create_with_workers(1);
    tb_platform_atomic_size count = {0};
    const tb_job none = {0};
    tb_job first = {0};
    tb_job second = {0};

    first = tb_jobs_run(jobs, count_one, &count);
    tb_jobs_wait(jobs, first);
    TB_TEST_EXPECT(!tb_jobs_cancel(jobs, first));
    TB_TEST_EXPECT(!tb_jobs_cancel(jobs, none));

    /* The next job may be given the first one's slot: the old handle does
     * not reach it. */
    second = tb_jobs_run(jobs, count_one, &count);
    TB_TEST_EXPECT(!tb_jobs_cancel(jobs, first));
    tb_jobs_wait(jobs, second);
    TB_TEST_EXPECT_UINT(tb_platform_atomic_size_load(&count), ==, 2);
    tb_jobs_destroy(jobs);
}

typedef struct long_work
{
    tb_platform_atomic_size started;
    tb_platform_atomic_size steps;
    bool saw_no_request_at_first;
} long_work;

/* Works in steps until it is asked to stop, and says that it stopped. */
static void work_until_asked_to_stop(void *argument)
{
    long_work *const work = (long_work *)argument;

    work->saw_no_request_at_first = !tb_job_is_cancel_requested();
    (void)tb_platform_atomic_size_add(&work->started, 1);
    while (!tb_job_is_cancel_requested())
    {
        (void)tb_platform_atomic_size_add(&work->steps, 1);
        tb_thread_yield();
    }
    tb_job_report(TB_JOB_CANCELLED, 7);
}

/* A job that is running is not stopped: it is told, and stops itself. */
TB_TEST(jobs_cancel, a_running_job_sees_the_request_and_stops_itself)
{
    tb_jobs *const jobs = create_with_workers(1);
    long_work work = TB_ZERO;
    tb_job_outcome outcome = TB_ZERO;
    const tb_job_description description = {
        .function = work_until_asked_to_stop, .argument = &work, .outcome = &outcome};
    tb_job job = {0};

    job = tb_jobs_submit(jobs, &description);
    TB_TEST_REQUIRE(reaches(&work.started, 1));
    TB_TEST_EXPECT(tb_jobs_cancel(jobs, job));
    tb_jobs_wait(jobs, job);

    TB_TEST_EXPECT(work.saw_no_request_at_first);
    TB_TEST_EXPECT_UINT(outcome.status, ==, TB_JOB_CANCELLED);
    TB_TEST_EXPECT_INT(outcome.value, ==, 7);
    tb_jobs_destroy(jobs);
}

/* One flag of the caller's asks every job that names it, which is how a
 * program stops all its work at once: those that had not started never
 * run, and the one that is running sees it. */
TB_TEST(jobs_cancel, a_flag_of_the_callers_stops_every_job_that_names_it)
{
    enum
    {
        WAITING_COUNT = 5
    };
    tb_jobs *const jobs = create_with_workers(1);
    tb_platform_atomic_u32 stop = {0};
    long_work work = TB_ZERO;
    tb_platform_atomic_size count = {0};
    tb_job_outcome outcomes[WAITING_COUNT] = {TB_ZERO};
    tb_job_outcome running_outcome = TB_ZERO;
    const tb_job_description running = {.function = work_until_asked_to_stop,
                                        .argument = &work,
                                        .outcome = &running_outcome,
                                        .cancel_request = &stop};
    tb_job jobs_waiting[WAITING_COUNT] = {{0}};
    tb_job job = {0};

    job = tb_jobs_submit(jobs, &running);
    TB_TEST_REQUIRE(reaches(&work.started, 1));
    for (size_t index = 0; index < WAITING_COUNT; index++)
    {
        const tb_job_description waiting = {.function = count_one,
                                            .argument = &count,
                                            .outcome = &outcomes[index],
                                            .cancel_request = &stop};

        jobs_waiting[index] = tb_jobs_submit(jobs, &waiting);
    }
    tb_platform_atomic_u32_store(&stop, 1);
    tb_jobs_wait(jobs, job);
    for (size_t index = 0; index < WAITING_COUNT; index++)
    {
        tb_jobs_wait(jobs, jobs_waiting[index]);
        TB_TEST_EXPECT_UINT(outcomes[index].status, ==, TB_JOB_CANCELLED);
    }
    TB_TEST_EXPECT_UINT(running_outcome.status, ==, TB_JOB_CANCELLED);
    TB_TEST_EXPECT_UINT(tb_platform_atomic_size_load(&count), ==, 0);
    tb_jobs_destroy(jobs);
}

/* A dependency says what comes first, not what must have succeeded: the
 * job that waited for a cancelled one runs when it has ended. */
TB_TEST(jobs_cancel, a_job_that_depends_on_a_cancelled_job_still_runs)
{
    tb_jobs *const jobs = create_with_workers(1);
    gate barrier = TB_ZERO;
    tb_platform_atomic_size count = {0};
    tb_job_outcome outcome = TB_ZERO;
    tb_job_description description = {
        .function = count_one, .argument = &count, .outcome = &outcome};
    tb_job held = {0};
    tb_job first = {0};
    tb_job second = {0};

    held = hold_the_worker(jobs, &barrier);
    first = tb_jobs_submit(jobs, &description);
    description.outcome = NULL;
    description.dependencies = &first;
    description.dependency_count = 1;
    second = tb_jobs_submit(jobs, &description);
    TB_TEST_EXPECT(tb_jobs_cancel(jobs, first));
    open_the_gate(&barrier);
    tb_jobs_wait(jobs, second);
    tb_jobs_wait(jobs, held);

    TB_TEST_EXPECT_UINT(outcome.status, ==, TB_JOB_CANCELLED);
    TB_TEST_EXPECT_UINT(tb_platform_atomic_size_load(&count), ==, 1);
    tb_jobs_destroy(jobs);
}

/* A thread that runs no job has not been asked to stop. */
TB_TEST(jobs_cancel, a_thread_that_runs_no_job_is_not_asked_to_stop)
{
    TB_TEST_EXPECT(!tb_job_is_cancel_requested());
}

/* ---------------------------------------------------------------------------
 * What a job came to.
 * ------------------------------------------------------------------------- */

static void report_what_the_argument_says(void *argument)
{
    const tb_job_outcome *const wanted = (const tb_job_outcome *)argument;

    tb_job_report(wanted->status, wanted->value);
}

static void report_twice(void *argument)
{
    (void)argument;
    tb_job_report(TB_JOB_FAILED, 1);
    tb_job_report(TB_JOB_SUCCEEDED, 2);
}

/* A job says how it ended, and whoever waits for it reads that when the
 * wait returns. A job that says nothing succeeded. */
TB_TEST(jobs_outcome, a_job_reports_how_it_ended_to_whoever_waits)
{
    tb_jobs *const jobs = create_with_workers(2);
    tb_platform_atomic_size count = {0};
    const tb_job_outcome wanted_failure = {.status = TB_JOB_FAILED, .value = -5};
    const tb_job_outcome wanted_success = {.status = TB_JOB_SUCCEEDED, .value = 1234567890123};
    tb_job_outcome failure = {.status = TB_JOB_SUCCEEDED, .value = 99};
    tb_job_outcome success = TB_ZERO;
    tb_job_outcome silent = TB_ZERO;
    tb_job_outcome twice = TB_ZERO;
    tb_job_description description = {.function = report_what_the_argument_says};
    tb_jobs_counts counts = {0};

    /* The scheduler clears an outcome when its job is submitted. The job
     * may be done by then, so what is told here is only that it is not left
     * as the caller had it. */
    description.argument = (void *)(uintptr_t)&wanted_failure;
    description.outcome = &failure;
    tb_jobs_wait(jobs, tb_jobs_submit(jobs, &description));
    TB_TEST_EXPECT_UINT(failure.status, ==, TB_JOB_FAILED);
    TB_TEST_EXPECT_INT(failure.value, ==, -5);

    description.argument = (void *)(uintptr_t)&wanted_success;
    description.outcome = &success;
    tb_jobs_wait(jobs, tb_jobs_submit(jobs, &description));
    TB_TEST_EXPECT_UINT(success.status, ==, TB_JOB_SUCCEEDED);
    TB_TEST_EXPECT_INT(success.value, ==, 1234567890123);

    description.function = count_one;
    description.argument = &count;
    description.outcome = &silent;
    tb_jobs_wait(jobs, tb_jobs_submit(jobs, &description));
    TB_TEST_EXPECT_UINT(silent.status, ==, TB_JOB_SUCCEEDED);
    TB_TEST_EXPECT_INT(silent.value, ==, 0);

    /* The last report is the one that counts. */
    description.function = report_twice;
    description.outcome = &twice;
    tb_jobs_wait(jobs, tb_jobs_submit(jobs, &description));
    TB_TEST_EXPECT_UINT(twice.status, ==, TB_JOB_SUCCEEDED);
    TB_TEST_EXPECT_INT(twice.value, ==, 2);

    tb_jobs_get_counts(jobs, &counts);
    TB_TEST_EXPECT_UINT(counts.failed, ==, 1);
    tb_jobs_destroy(jobs);
}

/* A failure that no outcome was given for is not lost: the scheduler
 * counts it. */
TB_TEST(jobs_outcome, a_failure_with_no_outcome_is_still_counted)
{
    tb_jobs *const jobs = create_with_workers(1);
    tb_job_outcome wanted = {.status = TB_JOB_FAILED, .value = 3};
    tb_jobs_counts counts = {0};

    tb_jobs_wait(jobs, tb_jobs_run(jobs, report_what_the_argument_says, &wanted));
    tb_jobs_wait(jobs, tb_jobs_run(jobs, report_what_the_argument_says, &wanted));
    tb_jobs_get_counts(jobs, &counts);
    TB_TEST_EXPECT_UINT(counts.failed, ==, 2);
    TB_TEST_EXPECT_UINT(counts.cancelled, ==, 0);
    tb_jobs_destroy(jobs);
}

/* An outcome is written before the job is finished: a thread that sees the
 * job finished, without having waited, reads what the job said. */
TB_TEST(jobs_outcome, an_outcome_is_there_as_soon_as_the_job_is_finished)
{
    enum
    {
        JOB_COUNT = 2000
    };
    tb_jobs *const jobs = create_with_workers(3);
    const tb_job_outcome wanted = {.status = TB_JOB_FAILED, .value = 11};
    tb_job_outcome *const outcomes = (tb_job_outcome *)tb_calloc(JOB_COUNT, sizeof(tb_job_outcome));
    tb_job *const handles = (tb_job *)tb_calloc(JOB_COUNT, sizeof(tb_job));
    size_t wrong = 0;

    for (size_t index = 0; index < JOB_COUNT; index++)
    {
        const tb_job_description description = {.function = report_what_the_argument_says,
                                                .argument = (void *)(uintptr_t)&wanted,
                                                .outcome = &outcomes[index]};

        handles[index] = tb_jobs_submit(jobs, &description);
    }
    for (size_t index = 0; index < JOB_COUNT; index++)
    {
        TB_TEST_REQUIRE(finishes_without_help(jobs, handles[index]));
        if (outcomes[index].status != TB_JOB_FAILED || outcomes[index].value != 11)
        {
            wrong++;
        }
    }
    TB_TEST_EXPECT_UINT(wrong, ==, 0);
    tb_jobs_destroy(jobs);
    tb_free(handles);
    tb_free(outcomes);
}

TB_TEST(jobs_outcome, results_and_statuses_have_names)
{
    TB_TEST_EXPECT_STRING(tb_jobs_result_name(TB_JOBS_OK), ==, "ok");
    TB_TEST_EXPECT_STRING(tb_jobs_result_name(TB_JOBS_FULL), ==, "full");
    TB_TEST_EXPECT_STRING(tb_jobs_result_name((tb_jobs_result)99), ==, "unknown result");
    TB_TEST_EXPECT_STRING(tb_job_status_name(TB_JOB_UNFINISHED), ==, "unfinished");
    TB_TEST_EXPECT_STRING(tb_job_status_name(TB_JOB_SUCCEEDED), ==, "succeeded");
    TB_TEST_EXPECT_STRING(tb_job_status_name(TB_JOB_FAILED), ==, "failed");
    TB_TEST_EXPECT_STRING(tb_job_status_name(TB_JOB_CANCELLED), ==, "cancelled");
    TB_TEST_EXPECT_STRING(tb_job_status_name((tb_job_status)99), ==, "unknown status");
}

/* ---------------------------------------------------------------------------
 * Jobs that run later.
 * ------------------------------------------------------------------------- */

typedef struct timed_run
{
    tb_platform_atomic_size runs;
    /* When the job last ran, in nanoseconds of the engine's clock. */
    uint64_t ran_at;
} timed_run;

static void note_the_time(void *argument)
{
    timed_run *const run = (timed_run *)argument;

    run->ran_at = tb_platform_clock_nanoseconds();
    (void)tb_platform_atomic_size_add(&run->runs, 1);
}

/* A job with a delay never starts before its time, whoever runs it: the
 * workers, with every one of them asleep when it is submitted and nobody
 * waiting for it, or a thread that waits for it. */
TB_TEST(jobs_timers, a_delayed_job_runs_when_its_time_has_come_and_not_before)
{
    const uint64_t delay = UINT64_C(30) * NANOSECONDS_PER_MILLISECOND;

    for (size_t round = 0; round < 2; round++)
    {
        tb_jobs *const jobs = create_with_workers(2);
        timed_run run = TB_ZERO;
        const tb_job_description description = {
            .function = note_the_time, .argument = &run, .delay_nanoseconds = delay};
        const uint64_t submitted_at = tb_platform_clock_nanoseconds();
        const tb_job job = tb_jobs_submit(jobs, &description);
        tb_jobs_counts counts = {0};

        tb_jobs_get_counts(jobs, &counts);
        TB_TEST_EXPECT_UINT(counts.timed, <=, 1);
        if (round == 0)
        {
            TB_TEST_REQUIRE(finishes_without_help(jobs, job));
        }
        else
        {
            tb_jobs_wait(jobs, job);
        }
        TB_TEST_EXPECT_UINT(tb_platform_atomic_size_load(&run.runs), ==, 1);
        TB_TEST_EXPECT_UINT(run.ran_at - submitted_at, >=, delay);
        tb_jobs_get_counts(jobs, &counts);
        TB_TEST_EXPECT_UINT(counts.timed, ==, 0);
        tb_jobs_destroy(jobs);
    }
}

/* Many jobs with different delays, submitted at once: each runs once, and
 * none before its own time. */
TB_TEST(jobs_timers, many_delayed_jobs_each_run_once_at_their_own_times)
{
    enum
    {
        JOB_COUNT = 200
    };
    tb_jobs *const jobs = create_with_workers(3);
    timed_run *const runs = (timed_run *)tb_calloc(JOB_COUNT, sizeof(timed_run));
    uint64_t *const due = (uint64_t *)tb_calloc(JOB_COUNT, sizeof(uint64_t));
    size_t early = 0;
    size_t wrong = 0;

    for (size_t index = 0; index < JOB_COUNT; index++)
    {
        /* From 1 to 40 milliseconds, in no order. */
        const uint64_t delay = (uint64_t)(1 + (index * 37) % 40) * NANOSECONDS_PER_MILLISECOND;
        const tb_job_description description = {
            .function = note_the_time, .argument = &runs[index], .delay_nanoseconds = delay};

        due[index] = tb_platform_clock_nanoseconds() + delay;
        (void)tb_jobs_submit(jobs, &description);
    }
    tb_jobs_wait_all(jobs);
    for (size_t index = 0; index < JOB_COUNT; index++)
    {
        if (tb_platform_atomic_size_load(&runs[index].runs) != 1)
        {
            wrong++;
        }
        if (runs[index].ran_at < due[index])
        {
            early++;
        }
    }
    TB_TEST_EXPECT_UINT(wrong, ==, 0);
    TB_TEST_EXPECT_UINT(early, ==, 0);
    tb_jobs_destroy(jobs);
    tb_free(due);
    tb_free(runs);
}

/* A job that waits for its time and for another job starts when both have
 * come to pass. */
TB_TEST(jobs_timers, a_delayed_job_also_waits_for_what_it_depends_on)
{
    const uint64_t delay = UINT64_C(5) * NANOSECONDS_PER_MILLISECOND;
    tb_jobs *const jobs = create_with_workers(2);
    gate barrier = TB_ZERO;
    timed_run run = TB_ZERO;
    tb_job_description description = {
        .function = note_the_time, .argument = &run, .delay_nanoseconds = delay};
    tb_job held = {0};
    tb_job job = {0};
    uint64_t opened_at = 0;

    held = tb_jobs_run(jobs, wait_at_the_gate, &barrier);
    TB_TEST_REQUIRE(reaches(&barrier.arrived, 1));
    description.dependencies = &held;
    description.dependency_count = 1;
    job = tb_jobs_submit(jobs, &description);
    /* Well past the job's time, with the job it depends on still held. */
    tb_platform_sleep(delay * 4);
    TB_TEST_EXPECT_UINT(tb_platform_atomic_size_load(&run.runs), ==, 0);
    opened_at = tb_platform_clock_nanoseconds();
    open_the_gate(&barrier);
    tb_jobs_wait(jobs, job);
    TB_TEST_EXPECT_UINT(tb_platform_atomic_size_load(&run.runs), ==, 1);
    TB_TEST_EXPECT_UINT(run.ran_at, >=, opened_at);
    tb_jobs_destroy(jobs);
}

/* A job that waits for its time and is cancelled does not wait it out: it
 * ends at once, as cancelled, and never runs. */
TB_TEST(jobs_timers, cancelling_a_job_that_waits_for_its_time_ends_it_at_once)
{
    tb_jobs *const jobs = create_with_workers(2);
    tb_platform_atomic_size count = {0};
    tb_job_outcome outcome = TB_ZERO;
    const tb_job_description description = {.function = count_one,
                                            .argument = &count,
                                            .delay_nanoseconds = AN_HOUR,
                                            .outcome = &outcome};
    const tb_job job = tb_jobs_submit(jobs, &description);
    tb_jobs_counts counts = {0};

    tb_jobs_get_counts(jobs, &counts);
    TB_TEST_EXPECT_UINT(counts.timed, ==, 1);
    TB_TEST_EXPECT_UINT(counts.unfinished, ==, 1);
    TB_TEST_EXPECT(!tb_jobs_is_finished(jobs, job));
    TB_TEST_EXPECT(tb_jobs_cancel(jobs, job));
    TB_TEST_EXPECT(tb_jobs_wait_for(jobs, job, PATIENCE_NANOSECONDS));

    TB_TEST_EXPECT_UINT(outcome.status, ==, TB_JOB_CANCELLED);
    TB_TEST_EXPECT_UINT(tb_platform_atomic_size_load(&count), ==, 0);
    tb_jobs_get_counts(jobs, &counts);
    TB_TEST_EXPECT_UINT(counts.timed, ==, 0);
    tb_jobs_destroy(jobs);
}

/* Destroying a scheduler does not wait an hour for a job that is due then,
 * nor for ever for one that repeats: both end as cancelled. */
TB_TEST(jobs_timers, destroying_a_scheduler_cancels_the_jobs_that_wait_for_their_time)
{
    tb_jobs *const jobs = create_with_workers(2);
    tb_platform_atomic_size count = {0};
    tb_platform_atomic_size beats = {0};
    tb_job_outcome delayed_outcome = TB_ZERO;
    tb_job_outcome repeating_outcome = TB_ZERO;
    const tb_job_description delayed = {.function = count_one,
                                        .argument = &count,
                                        .delay_nanoseconds = AN_HOUR,
                                        .outcome = &delayed_outcome};
    const tb_job_description repeating = {.function = count_one,
                                          .argument = &beats,
                                          .interval_nanoseconds = NANOSECONDS_PER_MILLISECOND,
                                          .outcome = &repeating_outcome};

    (void)tb_jobs_submit(jobs, &delayed);
    (void)tb_jobs_submit(jobs, &repeating);
    TB_TEST_REQUIRE(reaches(&beats, 2));
    tb_jobs_destroy(jobs);

    TB_TEST_EXPECT_UINT(delayed_outcome.status, ==, TB_JOB_CANCELLED);
    TB_TEST_EXPECT_UINT(repeating_outcome.status, ==, TB_JOB_CANCELLED);
    TB_TEST_EXPECT_UINT(tb_platform_atomic_size_load(&count), ==, 0);
}

/* ---------------------------------------------------------------------------
 * Jobs that repeat.
 * ------------------------------------------------------------------------- */

/* A job with an interval runs again and again, with every worker asleep
 * between its runs and nobody waiting, until it is cancelled. Its handle is
 * good all the while. */
TB_TEST(jobs_timers, a_repeating_job_runs_until_it_is_cancelled)
{
    tb_jobs *const jobs = create_with_workers(2);
    tb_platform_atomic_size beats = {0};
    tb_job_outcome outcome = TB_ZERO;
    const tb_job_description description = {.function = count_one,
                                            .argument = &beats,
                                            .priority = TB_JOB_PRIORITY_BACKGROUND,
                                            .interval_nanoseconds =
                                                UINT64_C(2) * NANOSECONDS_PER_MILLISECOND,
                                            .outcome = &outcome};
    const tb_job job = tb_jobs_submit(jobs, &description);
    tb_jobs_counts counts = {0};

    TB_TEST_REQUIRE(reaches(&beats, 5));
    TB_TEST_EXPECT(!tb_jobs_is_finished(jobs, job));
    TB_TEST_EXPECT(!tb_jobs_wait_for(jobs, job, 0));
    TB_TEST_EXPECT(tb_jobs_cancel(jobs, job));
    tb_jobs_wait(jobs, job);

    TB_TEST_EXPECT(tb_jobs_is_finished(jobs, job));
    TB_TEST_EXPECT_UINT(outcome.status, ==, TB_JOB_CANCELLED);
    tb_jobs_wait_all(jobs);
    tb_jobs_get_counts(jobs, &counts);
    TB_TEST_EXPECT_UINT(counts.unfinished, ==, 0);
    TB_TEST_EXPECT_UINT(counts.timed, ==, 0);
    tb_jobs_destroy(jobs);
}

typedef struct slow_beat
{
    tb_platform_atomic_size beats;
    tb_platform_atomic_size running;
    tb_platform_atomic_size overlaps;
} slow_beat;

/* Takes longer than its interval, and notes whether another run of it is
 * going on at the same time. */
static void beat_slowly(void *argument)
{
    slow_beat *const beat = (slow_beat *)argument;

    if (tb_platform_atomic_size_add(&beat->running, 1) != 1)
    {
        (void)tb_platform_atomic_size_add(&beat->overlaps, 1);
    }
    tb_platform_sleep(UINT64_C(2) * NANOSECONDS_PER_MILLISECOND);
    (void)tb_platform_atomic_size_subtract(&beat->running, 1);
    (void)tb_platform_atomic_size_add(&beat->beats, 1);
}

/* A run that takes longer than the interval is followed by the next, and
 * the two never overlap, however many threads are free. */
TB_TEST(jobs_timers, the_runs_of_a_repeating_job_never_overlap)
{
    tb_jobs *const jobs = create_with_workers(4);
    slow_beat beat = TB_ZERO;
    const tb_job_description description = {
        .function = beat_slowly, .argument = &beat, .interval_nanoseconds = 1000};
    const tb_job job = tb_jobs_submit(jobs, &description);

    TB_TEST_REQUIRE(reaches(&beat.beats, 10));
    TB_TEST_EXPECT(tb_jobs_cancel(jobs, job));
    tb_jobs_wait(jobs, job);
    TB_TEST_EXPECT_UINT(tb_platform_atomic_size_load(&beat.overlaps), ==, 0);
    tb_jobs_destroy(jobs);
}

/* Counts its runs, and ends itself on the third by saying how it ended. */
static void run_three_times(void *argument)
{
    if (tb_platform_atomic_size_add((tb_platform_atomic_size *)argument, 1) == 3)
    {
        tb_job_report(TB_JOB_SUCCEEDED, 3);
    }
}

/* A repeating job that reports is not run again: that is how it ends
 * itself, and whoever waits for it is let go with what it said. */
TB_TEST(jobs_timers, a_repeating_job_ends_itself_by_reporting)
{
    tb_jobs *const jobs = create_with_workers(2);
    tb_platform_atomic_size runs = {0};
    tb_job_outcome outcome = TB_ZERO;
    const tb_job_description description = {.function = run_three_times,
                                            .argument = &runs,
                                            .delay_nanoseconds = NANOSECONDS_PER_MILLISECOND,
                                            .interval_nanoseconds = NANOSECONDS_PER_MILLISECOND,
                                            .outcome = &outcome};

    tb_jobs_wait(jobs, tb_jobs_submit(jobs, &description));
    TB_TEST_EXPECT_UINT(tb_platform_atomic_size_load(&runs), ==, 3);
    TB_TEST_EXPECT_UINT(outcome.status, ==, TB_JOB_SUCCEEDED);
    TB_TEST_EXPECT_INT(outcome.value, ==, 3);
    tb_jobs_destroy(jobs);
}

/* ---------------------------------------------------------------------------
 * Waits with a limit.
 * ------------------------------------------------------------------------- */

/* A wait with a limit gives up on a job that is not done, says so, and
 * leaves the job as it was; a later wait finds it done. */
TB_TEST(jobs_wait, a_wait_with_a_limit_gives_up_and_says_so)
{
    tb_jobs *const jobs = create_with_workers(1);
    gate barrier = TB_ZERO;
    const tb_job none = {0};
    tb_job held = {0};

    held = hold_the_worker(jobs, &barrier);
    TB_TEST_EXPECT(!tb_jobs_wait_for(jobs, held, 0));
    TB_TEST_EXPECT(!tb_jobs_wait_for(jobs, held, NANOSECONDS_PER_MILLISECOND));
    TB_TEST_EXPECT(!tb_jobs_wait_all_for(jobs, 0));
    TB_TEST_EXPECT(!tb_jobs_wait_all_for(jobs, NANOSECONDS_PER_MILLISECOND));
    TB_TEST_EXPECT(!tb_jobs_is_finished(jobs, held));

    open_the_gate(&barrier);
    TB_TEST_EXPECT(tb_jobs_wait_for(jobs, held, PATIENCE_NANOSECONDS));
    TB_TEST_EXPECT(tb_jobs_wait_all_for(jobs, PATIENCE_NANOSECONDS));
    TB_TEST_EXPECT(tb_jobs_wait_for(jobs, held, 0));
    TB_TEST_EXPECT(tb_jobs_wait_for(jobs, none, 0));
    tb_jobs_destroy(jobs);
}

/* A thread that waits with a limit runs jobs meanwhile, as one that waits
 * without: the only worker is held, and the jobs still get done. */
TB_TEST(jobs_wait, a_wait_with_a_limit_runs_jobs_meanwhile)
{
    enum
    {
        JOB_COUNT = 50
    };
    tb_jobs *const jobs = create_with_workers(1);
    gate barrier = TB_ZERO;
    tb_platform_atomic_size count = {0};
    tb_job held = {0};
    tb_job last = {0};

    held = hold_the_worker(jobs, &barrier);
    for (size_t index = 0; index < JOB_COUNT; index++)
    {
        last = tb_jobs_run(jobs, count_one, &count);
    }
    TB_TEST_EXPECT(tb_jobs_wait_for(jobs, last, PATIENCE_NANOSECONDS));
    TB_TEST_EXPECT(!tb_jobs_wait_all_for(jobs, NANOSECONDS_PER_MILLISECOND));
    TB_TEST_EXPECT_UINT(tb_platform_atomic_size_load(&count), ==, JOB_COUNT);
    open_the_gate(&barrier);
    tb_jobs_wait(jobs, held);
    tb_jobs_destroy(jobs);
}

/* ---------------------------------------------------------------------------
 * A bound on what is held.
 * ------------------------------------------------------------------------- */

/* A scheduler with a bound refuses a job beyond it, when asked not to
 * wait, and takes one again when a job has finished. */
TB_TEST(jobs_bound, a_full_scheduler_says_so_to_a_caller_that_does_not_wait)
{
    const tb_jobs_options options = {.worker_count = 1, .pending_limit = 2};
    tb_jobs *const jobs = tb_jobs_create(&options);
    gate barrier = TB_ZERO;
    tb_platform_atomic_size count = {0};
    const tb_job_description description = {.function = count_one, .argument = &count};
    tb_job held = {0};
    tb_job second = {.slot = 1, .generation = 1};
    tb_job third = {.slot = 1, .generation = 1};
    tb_jobs_counts counts = {0};

    held = hold_the_worker(jobs, &barrier);
    TB_TEST_EXPECT_UINT(tb_jobs_try_submit(jobs, &description, &second), ==, TB_JOBS_OK);
    TB_TEST_EXPECT_UINT(tb_jobs_try_submit(jobs, &description, &third), ==, TB_JOBS_FULL);
    TB_TEST_EXPECT_UINT(third.slot, ==, 0);
    TB_TEST_EXPECT_UINT(third.generation, ==, 0);
    tb_jobs_get_counts(jobs, &counts);
    TB_TEST_EXPECT_UINT(counts.unfinished, ==, 2);

    open_the_gate(&barrier);
    tb_jobs_wait(jobs, held);
    tb_jobs_wait(jobs, second);
    TB_TEST_EXPECT_UINT(tb_jobs_try_submit(jobs, &description, &third), ==, TB_JOBS_OK);
    tb_jobs_wait(jobs, third);
    TB_TEST_EXPECT_UINT(tb_platform_atomic_size_load(&count), ==, 2);
    tb_jobs_destroy(jobs);
}

typedef struct bounded_load
{
    tb_jobs *jobs;
    tb_platform_atomic_size count;
    tb_platform_atomic_size most_unfinished;
} bounded_load;

/* Notes the most unfinished jobs any job of the load has seen. */
static void note_the_load(void *argument)
{
    bounded_load *const load = (bounded_load *)argument;
    tb_jobs_counts counts = {0};
    size_t most = tb_platform_atomic_size_load(&load->most_unfinished);

    tb_jobs_get_counts(load->jobs, &counts);
    while (counts.unfinished > most && !tb_platform_atomic_size_compare_exchange(
                                           &load->most_unfinished, &most, counts.unfinished))
    {
    }
    (void)tb_platform_atomic_size_add(&load->count, 1);
}

/* A thread that submits faster than the jobs are done is made to wait at
 * the bound, running jobs meanwhile: every job runs, and the scheduler
 * never holds more than it was told to. */
TB_TEST(jobs_bound, submitting_waits_for_room_and_loses_nothing)
{
    enum
    {
        JOB_COUNT = 5000,
        LIMIT = 8
    };
    const tb_jobs_options options = {.worker_count = 3, .pending_limit = LIMIT};
    bounded_load load = {0};

    load.jobs = tb_jobs_create(&options);
    for (size_t index = 0; index < JOB_COUNT; index++)
    {
        (void)tb_jobs_run(load.jobs, note_the_load, &load);
    }
    tb_jobs_wait_all(load.jobs);
    TB_TEST_EXPECT_UINT(tb_platform_atomic_size_load(&load.count), ==, JOB_COUNT);
    TB_TEST_EXPECT_UINT(tb_platform_atomic_size_load(&load.most_unfinished), <=, LIMIT);
    TB_TEST_EXPECT_UINT(tb_platform_atomic_size_load(&load.most_unfinished), >=, 1);
    tb_jobs_destroy(load.jobs);
}

static void add_the_range(void *argument, size_t first, size_t count)
{
    (void)first;
    (void)tb_platform_atomic_size_add((tb_platform_atomic_size *)argument, count);
}

/* A loop on a scheduler that is full does not wait for room: it takes
 * fewer threads, down to the one that called it. */
TB_TEST(jobs_bound, a_loop_runs_on_a_scheduler_that_is_full)
{
    const tb_jobs_options options = {.worker_count = 1, .pending_limit = 1};
    tb_jobs *const jobs = tb_jobs_create(&options);
    gate barrier = TB_ZERO;
    tb_platform_atomic_size total = {0};
    tb_job held = {0};

    held = hold_the_worker(jobs, &barrier);
    tb_jobs_for(jobs, 1000, 10, add_the_range, &total);
    TB_TEST_EXPECT_UINT(tb_platform_atomic_size_load(&total), ==, 1000);
    open_the_gate(&barrier);
    tb_jobs_wait(jobs, held);
    tb_jobs_destroy(jobs);
}

/* ---------------------------------------------------------------------------
 * A service's load, for a while.
 * ------------------------------------------------------------------------- */

typedef struct service
{
    tb_jobs *jobs;
    tb_platform_atomic_u32 stop;
    tb_platform_atomic_size done;
    tb_platform_atomic_size beats;
} service;

/* A piece of work that sometimes fails, and gives way when asked to stop. */
static void do_a_piece_of_work(void *argument)
{
    service *const daemon = (service *)argument;
    const size_t number = tb_platform_atomic_size_add(&daemon->done, 1);

    if (tb_job_is_cancel_requested())
    {
        tb_job_report(TB_JOB_CANCELLED, 0);
        return;
    }
    if (number % 7 == 0)
    {
        tb_job_report(TB_JOB_FAILED, (int64_t)number);
    }
}

/* What a service does all day, for a few thousand rounds: work comes in
 * faster than it is done, against a bound; some of it is delayed, some is
 * cancelled, some fails; a heartbeat repeats throughout; and waits have
 * limits. At the end everything has ended, nothing is held, and the memory
 * in use is what it was when the load began: the case's check for leaks,
 * and the count of allocations taken between two halves of the load, say
 * that nothing grows. */
TB_TEST(jobs_soak, a_service_under_load_ends_clean_and_does_not_grow)
{
    enum
    {
        ROUND_COUNT = 4000,
        LIMIT = 64
    };
    const tb_jobs_options options = {.worker_count = 3, .pending_limit = LIMIT};
    service daemon = {0};
    tb_job_outcome heartbeat_outcome = TB_ZERO;
    tb_job_outcome *const outcomes =
        (tb_job_outcome *)tb_calloc(ROUND_COUNT, sizeof(tb_job_outcome));
    tb_job_description heartbeat = {.function = count_one,
                                    .priority = TB_JOB_PRIORITY_BACKGROUND,
                                    .interval_nanoseconds = NANOSECONDS_PER_MILLISECOND,
                                    .outcome = &heartbeat_outcome};
    tb_jobs_counts counts = {0};
    size_t allocations_half_way = 0;
    size_t unfinished_outcomes = 0;
    tb_job beat = {0};

    daemon.jobs = tb_jobs_create(&options);
    heartbeat.argument = &daemon.beats;
    beat = tb_jobs_submit(daemon.jobs, &heartbeat);
    for (size_t round = 0; round < ROUND_COUNT; round++)
    {
        tb_job_description work = {.function = do_a_piece_of_work,
                                   .argument = &daemon,
                                   .outcome = &outcomes[round],
                                   .cancel_request = &daemon.stop};
        tb_job job = {0};

        if (round % 5 == 0)
        {
            work.delay_nanoseconds = (uint64_t)(round % 3) * 100000;
        }
        if (round % 2 == 0)
        {
            job = tb_jobs_submit(daemon.jobs, &work);
        }
        else if (tb_jobs_try_submit(daemon.jobs, &work, &job) != TB_JOBS_OK)
        {
            /* Full: a service sheds the work, or does it later. Here it is
             * done later, when there is room. */
            job = tb_jobs_submit(daemon.jobs, &work);
        }
        if (round % 11 == 0)
        {
            (void)tb_jobs_cancel(daemon.jobs, job);
        }
        if (round % 13 == 0)
        {
            (void)tb_jobs_wait_for(daemon.jobs, job, 50000);
        }
        if (round == ROUND_COUNT / 2)
        {
            /* The scheduler has made every slot and every place in its heap
             * that this load needs. */
            (void)tb_jobs_wait_all_for(daemon.jobs, 0);
            allocations_half_way = tb_memory_allocation_count();
        }
    }
    /* The service stops: its work is asked to end, given a while, and the
     * heartbeat is ended. */
    TB_TEST_EXPECT_UINT(tb_memory_allocation_count(), <=, allocations_half_way + 2);
    tb_platform_atomic_u32_store(&daemon.stop, 1);
    TB_TEST_EXPECT(tb_jobs_cancel(daemon.jobs, beat));
    TB_TEST_EXPECT(tb_jobs_wait_all_for(daemon.jobs, PATIENCE_NANOSECONDS));

    tb_jobs_get_counts(daemon.jobs, &counts);
    TB_TEST_EXPECT_UINT(counts.unfinished, ==, 0);
    TB_TEST_EXPECT_UINT(counts.timed, ==, 0);
    TB_TEST_EXPECT_UINT(counts.failed, >=, 1);
    TB_TEST_EXPECT_UINT(counts.cancelled, >=, 1);
    TB_TEST_EXPECT_UINT(heartbeat_outcome.status, ==, TB_JOB_CANCELLED);
    for (size_t round = 0; round < ROUND_COUNT; round++)
    {
        if (outcomes[round].status == TB_JOB_UNFINISHED)
        {
            unfinished_outcomes++;
        }
    }
    TB_TEST_EXPECT_UINT(unfinished_outcomes, ==, 0);
    tb_jobs_destroy(daemon.jobs);
    tb_free(outcomes);
}
