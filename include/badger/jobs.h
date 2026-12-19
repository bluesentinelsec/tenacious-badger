/** @file jobs.h
 * @brief The job system: a pool of worker threads, and the jobs they run.
 *
 * A job is a function and an argument. The scheduler runs it on one of its
 * worker threads, or on a thread that is waiting for a job and has nothing
 * better to do. A job can be made to wait for others, and can be given one of
 * two priorities.
 *
 * @code
 * tb_jobs *const jobs = tb_jobs_create(NULL);
 * tb_job cull = tb_jobs_run(jobs, cull_objects, &scene);
 * tb_job animate = tb_jobs_run(jobs, animate_skeletons, &scene);
 *
 * // Drawing waits for both.
 * const tb_job needs[] = {cull, animate};
 * const tb_job_description draw = {.function = record_draws,
 *                                  .argument = &scene,
 *                                  .dependencies = needs,
 *                                  .dependency_count = 2};
 *
 * tb_jobs_wait(jobs, tb_jobs_submit(jobs, &draw));
 * tb_jobs_destroy(jobs);
 * @endcode
 *
 * **A handle never dangles.** A tb_job names a job by a slot and a
 * generation. Once the job has finished the handle is simply out of date:
 * waiting for it returns at once, and a job that depends on it does not wait.
 * Nothing has to release a handle, and one may be kept or copied freely.
 *
 * **Waiting helps.** tb_jobs_wait() does not put its thread to sleep while
 * there are jobs to run: it runs them. So a job may wait for the jobs it
 * submitted, and every worker may do so at once, without the pool running
 * out of threads.
 *
 * **What a service needs of it** is here as well, and costs a job that does
 * not ask for it nothing:
 *
 * - **A job that runs later, or again and again.** A description gives a
 *   delay, an interval, or both. The scheduler's own threads keep the time
 *   while they wait for work: there is no thread for a timer, and none that
 *   spins.
 * - **Cancelling.** tb_jobs_cancel() asks a job to stop. One that has not
 *   started never runs; one that is running sees the request with
 *   tb_job_is_cancel_requested() and stops when it chooses to. A description
 *   may also name a flag of the caller's that asks the same of every job
 *   that names it, which is how a program stops all its work at once.
 * - **What a job came to.** A description names a tb_job_outcome of the
 *   caller's, and the job says how it ended with tb_job_report(): the
 *   scheduler fills the outcome in before anyone who waits for the job is
 *   let go.
 * - **A wait with a limit**: tb_jobs_wait_for() and tb_jobs_wait_all_for().
 * - **A bound.** A scheduler made with a `pending_limit` holds no more
 *   unfinished jobs than that. At the bound tb_jobs_submit() waits for room,
 *   running jobs meanwhile, and tb_jobs_try_submit() says
 *   #TB_JOBS_FULL: the caller chooses, call by call.
 *
 * @code
 * // Every five seconds, until the program stops.
 * static void write_heartbeat(void *argument);
 *
 * tb_job_outcome outcome = {0};
 * const tb_job_description heartbeat = {.function = write_heartbeat,
 *                                       .priority = TB_JOB_PRIORITY_BACKGROUND,
 *                                       .interval_nanoseconds = UINT64_C(5000000000),
 *                                       .outcome = &outcome};
 * const tb_job beat = tb_jobs_submit(jobs, &heartbeat);
 * // ...
 * (void)tb_jobs_cancel(jobs, beat);
 * tb_jobs_wait(jobs, beat);
 * // outcome.status is TB_JOB_CANCELLED.
 * @endcode
 *
 * **Its layers.** Every function here is a primitive: the scheduler runs
 * what it is given, when it is told, and decides nothing else. tb_jobs_for()
 * is of the productivity layer, built from tb_jobs_try_submit() and
 * tb_jobs_wait(): it chooses how a loop is divided and how many threads take
 * part.
 *
 * @par Threading
 * Every function is thread-safe and may be called from inside a job, except
 * tb_jobs_create() and tb_jobs_destroy(), which the owner of the scheduler
 * calls with no other thread using it.
 */
#ifndef TB_JOBS_H
#define TB_JOBS_H

#include "badger/allocator.h"
#include "badger/api.h"
#include "badger/platform.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** @brief A pool of worker threads and the jobs they run. Opaque. */
typedef struct tb_jobs tb_jobs;

/**
 * @brief The function a job runs.
 * @param argument The pointer given when the job was submitted; may be NULL.
 */
typedef void tb_job_function(void *argument);

/**
 * @brief Names a job that was submitted.
 *
 * Zero-initialized, it names no job: waiting for it returns at once and
 * depending on it does nothing. The fields are private to the scheduler.
 */
typedef struct tb_job
{
    uint32_t slot;       /**< Where the scheduler keeps the job; zero for no job. */
    uint32_t generation; /**< Which of the jobs that have used the slot. */
} tb_job;

/** @brief Which jobs a worker takes first. */
typedef enum tb_job_priority
{
    /** The work of the frame. A worker takes it before any background job. */
    TB_JOB_PRIORITY_FOREGROUND = 0,
    /** Work that may wait: loading, streaming, baking. It runs when no
     * foreground job is ready. A foreground job that depends on a background
     * job waits for it as long as the background job waits. */
    TB_JOB_PRIORITY_BACKGROUND
} tb_job_priority;

/** @brief What a call that can fail came to. */
typedef enum tb_jobs_result
{
    TB_JOBS_OK, /**< Success. */
    /** The scheduler holds as many unfinished jobs as its `pending_limit`
     * allows. Nothing was submitted: try again when a job has finished, or
     * do without. */
    TB_JOBS_FULL
} tb_jobs_result;

/** @brief How a job ended. */
typedef enum tb_job_status
{
    /** It has not ended. A zero-initialized tb_job_outcome says this until
     * its job finishes. */
    TB_JOB_UNFINISHED = 0,
    /** Its function returned, and reported this or nothing. */
    TB_JOB_SUCCEEDED,
    /** Its function reported a failure, with tb_job_report(). */
    TB_JOB_FAILED,
    /** It was asked to stop: before it started, in which case its function
     * never ran; or while it ran, and its function reported that it stopped
     * for it; or, for a job that repeats, between two runs. */
    TB_JOB_CANCELLED
} tb_job_status;

/**
 * @brief How a job ended, for whoever waits for it.
 *
 * The caller owns it: zero-initialize it, name it in the job's description,
 * and keep it valid until the job has finished. The scheduler writes it
 * once, when the job finishes, before any thread that waits for the job
 * returns. Read it after tb_jobs_wait() has returned or
 * tb_jobs_is_finished() has said true; before that it is the scheduler's.
 */
typedef struct tb_job_outcome
{
    tb_job_status status; /**< How the job ended. */
    /** What the job gave with tb_job_report(): a count, a size, an error
     * code of the caller's own. Zero when it reported nothing. A job with
     * more to say writes it through its argument. */
    int64_t value;
} tb_job_outcome;

/** @brief How a scheduler is made. Zero-initialized, it asks for the defaults. */
typedef struct tb_jobs_options
{
    /** Worker threads to start, or 0 for one for each logical processor that
     * the process may use, less one for the thread that submits and waits,
     * and never fewer than one. See tb_system_get_processors(). */
    size_t worker_count;
    /** Jobs a worker can keep to itself before it shares the rest, for each
     * priority: a power of two, or 0 for 256. Jobs beyond it are not lost;
     * they go to a queue that every worker shares, behind a lock. */
    size_t queue_capacity;
    /** The most jobs that may be unfinished at once, or 0 for no bound of
     * the caller's: then about a million end the process. A job is
     * unfinished from its submission until it has finished, while it is
     * ready, running, or waiting for other jobs or for its time. At the
     * bound, tb_jobs_submit() and tb_jobs_run() wait for room and
     * tb_jobs_try_submit() returns #TB_JOBS_FULL. This is what keeps a
     * service that is given work faster than it does it from growing
     * without end. */
    size_t pending_limit;
    /** Where the scheduler's memory comes from; copied; NULL is the engine's
     * heap. Everything the scheduler allocates for itself comes from it and
     * goes back to it by tb_jobs_destroy(): the scheduler, its workers and
     * their queues, and the blocks that hold its jobs, their dependencies
     * and its timers, which are made as jobs are submitted and kept until
     * the scheduler is destroyed. It is called by tb_jobs_create() and
     * tb_jobs_destroy() on their thread, and by any thread that submits a
     * job, makes one wait for another or for its time, or reports from one:
     * the callers' threads and the workers, at the same time. **It must be
     * thread-safe.** What its context points to outlives the scheduler.
     * Each block is asked for at an alignment of 16 bytes, with 16 bytes
     * before it for its size.
     *
     * Not from it: the worker threads themselves and their stacks, which
     * are the operating system's; and whatever a job's function allocates,
     * which is the job's. */
    const tb_allocator *allocator;
} tb_jobs_options;

/**
 * @brief Start a pool of worker threads.
 * @param options How to make it, or NULL for the defaults. Borrowed for the
 * call.
 * @return The scheduler; never NULL. The caller owns it and releases it with
 * tb_jobs_destroy().
 * @par Errors A `queue_capacity` that is not zero or a power of two is a
 * contract violation. Running out of memory, or a system that cannot start a
 * thread, ends the process as it does everywhere.
 * @par Threading Thread-safe; schedulers are independent of one another.
 */
TB_API tb_jobs *tb_jobs_create(const tb_jobs_options *options);

/**
 * @brief Finish every job, stop the workers, and release the scheduler.
 *
 * Jobs that are still waiting to run are run first, by the workers and by
 * the calling thread, including jobs that those jobs submit. Then the
 * workers are joined.
 *
 * A job that is waiting for its time does not hold the scheduler up: it is
 * cancelled, and so is a job that repeats, after the run it is in. Their
 * outcomes say #TB_JOB_CANCELLED. A job that should run before the program
 * ends is waited for before this is called.
 *
 * @param jobs The scheduler, or NULL, which does nothing.
 * @par Threading Externally synchronized: no other thread may use the
 * scheduler during or after the call, and it must not be called from a job
 * of this scheduler.
 */
TB_API void tb_jobs_destroy(tb_jobs *jobs);

/**
 * @brief How many worker threads a scheduler has.
 * @param jobs Required non-null.
 * @return The count, at least 1. A thread that waits also runs jobs, so more
 * than this many can run at once.
 * @par Threading Thread-safe.
 */
TB_API size_t tb_jobs_worker_count(const tb_jobs *jobs);

/** @brief A job to submit. Zero-initialize it and set what is needed. */
typedef struct tb_job_description
{
    /** What to run, or NULL for a job that does nothing itself: it finishes
     * when its dependencies have, which makes it a way to wait for many
     * jobs at once. */
    tb_job_function *function;
    /** Passed to `function`; may be NULL. Whatever it points to must stay
     * valid until the job has finished. */
    void *argument;
    /** One of tb_job_priority. */
    tb_job_priority priority;
    /** Jobs that must finish before this one starts; NULL when there are
     * none. Borrowed for the call. A handle that names no job, or a job that
     * has finished already, is not waited for. */
    const tb_job *dependencies;
    /** How many handles `dependencies` holds. */
    size_t dependency_count;
    /** How long from its submission the job may not start, on the clock of
     * tb_platform_clock_nanoseconds(); 0 for no delay. It starts when the
     * time has passed, its dependencies have finished, and a thread is
     * free: never early, and as late as the threads are busy. */
    uint64_t delay_nanoseconds;
    /** Not zero for a job that repeats: how long from the time one run was
     * due until the next is. The first run is due at submission, or after
     * `delay_nanoseconds`. Runs never overlap, and a time that was missed
     * because a run took longer than the interval is not made up: the next
     * run follows at once. The job is unfinished, and its handle good, until
     * it is cancelled or reports how it ended; its dependencies are waited
     * for before its first run only. */
    uint64_t interval_nanoseconds;
    /** Where the scheduler writes how the job ended, or NULL when nobody
     * wants to know. See tb_job_outcome for whose it is and how long it must
     * last. */
    tb_job_outcome *outcome;
    /** A flag of the caller's that asks the job to stop when it is not
     * zero, or NULL. It is read, never written, and must stay valid until
     * the job has finished. Any number of jobs may name one flag: storing 1
     * in it asks them all, as tb_jobs_cancel() asks one. A job that waits
     * for its time notices it when its time comes; tb_jobs_cancel() ends
     * that wait at once. */
    const tb_platform_atomic_u32 *cancel_request;
} tb_job_description;

/**
 * @brief Submit a job, waiting for room when the scheduler is full.
 *
 * The job may start before this function returns, and may have finished by
 * the time the caller looks at the handle.
 *
 * A scheduler with a `pending_limit` that holds that many unfinished jobs
 * makes this wait until one has finished, running jobs meanwhile as
 * tb_jobs_wait() does. A job that submits to a scheduler which the jobs in
 * flight alone keep full would wait for itself: such a job uses
 * tb_jobs_try_submit().
 *
 * @param jobs Required non-null.
 * @param description Required non-null; borrowed for the call.
 * @return A handle to the job.
 * @par Errors A priority that is not one of tb_job_priority, a non-zero
 * `dependency_count` with NULL `dependencies`, and a dependency that came
 * from another scheduler are contract violations. Without a `pending_limit`,
 * more than about a million unfinished jobs at once ends the process with a
 * diagnostic.
 * @par Threading Thread-safe; may be called from inside a job.
 */
TB_API tb_job tb_jobs_submit(tb_jobs *jobs, const tb_job_description *description);

/**
 * @brief Submit a job, or say that the scheduler is full.
 *
 * As tb_jobs_submit(), except that it never waits: at the bound of a
 * scheduler with a `pending_limit` it submits nothing and says so. A
 * scheduler with no limit is never full.
 *
 * @param jobs Required non-null.
 * @param description Required non-null; borrowed for the call.
 * @param[out] job Receives the handle on #TB_JOBS_OK, and a handle that
 * names no job on #TB_JOBS_FULL. Required non-null.
 * @return #TB_JOBS_OK, or #TB_JOBS_FULL when nothing was submitted.
 * @par Errors As tb_jobs_submit().
 * @par Threading Thread-safe; may be called from inside a job.
 */
TB_API tb_jobs_result tb_jobs_try_submit(tb_jobs *jobs, const tb_job_description *description,
                                         tb_job *job);

/**
 * @brief Submit a foreground job with no dependencies.
 *
 * As tb_jobs_submit() with a description that holds only the function and
 * its argument, waiting for room in the same way.
 *
 * @param jobs Required non-null.
 * @param function What to run; required non-null.
 * @param argument Passed to `function`; may be NULL.
 * @return A handle to the job.
 * @par Threading Thread-safe; may be called from inside a job.
 */
TB_API tb_job tb_jobs_run(tb_jobs *jobs, tb_job_function *function, void *argument);

/**
 * @brief Whether a job has finished.
 * @param jobs Required non-null; the scheduler the handle came from.
 * @param job A handle. One that names no job counts as finished.
 * @return true once the job's function has returned; then it stays true.
 * @par Threading Thread-safe.
 */
TB_API bool tb_jobs_is_finished(tb_jobs *jobs, tb_job job);

/**
 * @brief Return when a job has finished, running other jobs meanwhile.
 *
 * The calling thread runs jobs that are ready, any of them, until the one it
 * waits for has finished, and sleeps only when there is nothing to run. It
 * may therefore return some time after the job finished, when it was in the
 * middle of another.
 *
 * A job must not wait for itself, or for a job that depends on it: neither
 * can ever finish. That is not checked.
 *
 * @param jobs Required non-null; the scheduler the handle came from.
 * @param job A handle. One that names no job returns at once.
 * @par Threading Thread-safe; may be called from inside a job. Each job that
 * the waiting thread runs is on top of the waiter's stack, so jobs that wait
 * inside jobs that wait use stack for every level.
 */
TB_API void tb_jobs_wait(tb_jobs *jobs, tb_job job);

/**
 * @brief Wait for a job for a limited time, running other jobs meanwhile.
 *
 * As tb_jobs_wait(), except that it gives up when the time has passed on the
 * clock of tb_platform_clock_nanoseconds(). The time is looked at between
 * jobs, so a call that is in the middle of a job when the time passes
 * returns when that job is done.
 *
 * @param jobs Required non-null; the scheduler the handle came from.
 * @param job A handle. One that names no job returns true at once.
 * @param nanoseconds The longest to wait. Zero looks once and does not wait.
 * @return true when the job has finished; false when the time passed first,
 * and the job goes on.
 * @par Threading Thread-safe; may be called from inside a job.
 */
TB_API bool tb_jobs_wait_for(tb_jobs *jobs, tb_job job, uint64_t nanoseconds);

/**
 * @brief Return when no job is unfinished, running jobs meanwhile.
 *
 * As tb_jobs_wait(), for everything that has been submitted, including what
 * running jobs go on to submit. Other threads may submit more as soon as it
 * returns, or before.
 *
 * A job that waits for its time is unfinished, and is waited for. A job
 * that repeats never finishes by itself: cancel it first, or this does not
 * return.
 *
 * @param jobs Required non-null.
 * @par Threading Thread-safe, but not from inside a job, which would wait
 * for itself.
 */
TB_API void tb_jobs_wait_all(tb_jobs *jobs);

/**
 * @brief Wait for a limited time until no job is unfinished, running jobs
 * meanwhile.
 *
 * As tb_jobs_wait_all(), giving up when the time has passed, as
 * tb_jobs_wait_for() does. This is how a program that is stopping gives its
 * work a while to end before it goes without it.
 *
 * @param jobs Required non-null.
 * @param nanoseconds The longest to wait. Zero looks once and does not wait.
 * @return true when nothing was unfinished; false when the time passed
 * first.
 * @par Threading Thread-safe, but not from inside a job.
 */
TB_API bool tb_jobs_wait_all_for(tb_jobs *jobs, uint64_t nanoseconds);

/* -------------------------------------------------------------------------
 * Cancelling, and what a job came to.
 * ------------------------------------------------------------------------- */

/**
 * @brief Ask a job to stop.
 *
 * A job that has not started will not: when its turn comes it finishes at
 * once, as #TB_JOB_CANCELLED, without its function being called. A job that
 * is waiting for its time stops waiting. A job that is running goes on
 * until its function returns; the function learns of the request from
 * tb_job_is_cancel_requested(), and a job that repeats is not run again.
 *
 * The job finishes either way, and the jobs that depend on it then run:
 * a dependency says what comes first, not what must have succeeded. A job
 * that minds reads the outcome of the one it depends on.
 *
 * Asking is not waiting: follow it with tb_jobs_wait() to know that the job
 * has ended.
 *
 * @param jobs Required non-null; the scheduler the handle came from.
 * @param job A handle.
 * @return true when the job was unfinished and has been asked; false when
 * it had finished already or the handle names no job, and nothing was done.
 * @par Threading Thread-safe; may be called from inside a job, including
 * the job itself.
 */
TB_API bool tb_jobs_cancel(tb_jobs *jobs, tb_job job);

/**
 * @brief Whether the job that the calling thread is running has been asked
 * to stop.
 *
 * A job that takes a while asks this between its steps, and returns early
 * when the answer is true, after reporting #TB_JOB_CANCELLED if it has an
 * outcome. It is true once tb_jobs_cancel() has named the job, once the flag
 * that the job's description names is not zero, or once the scheduler is
 * being destroyed.
 *
 * @return The answer for the innermost job that the calling thread is
 * running; false when it is not running a job, as in the body of a
 * tb_jobs_for() on the thread that called it.
 * @par Threading Thread-safe.
 */
TB_API bool tb_job_is_cancel_requested(void);

/**
 * @brief Say how the job that the calling thread is running ended.
 *
 * Called from inside a job's function, most often just before it returns.
 * The scheduler writes the status and the value to the job's outcome when
 * the function has returned. A job that reports nothing succeeded, with a
 * value of zero. The last report before the function returns is the one
 * that counts.
 *
 * A job with no outcome reports to nobody; the scheduler still counts its
 * failure, for tb_jobs_get_counts(). A job that repeats and reports is not
 * run again: reporting is how it ends itself.
 *
 * @param status #TB_JOB_SUCCEEDED, #TB_JOB_FAILED or #TB_JOB_CANCELLED.
 * @param value Any number of the job's own: a result, or what went wrong.
 * @par Errors Calling it on a thread that is not running a job, or with
 * #TB_JOB_UNFINISHED, is a contract violation.
 * @par Threading Thread-safe.
 */
TB_API void tb_job_report(tb_job_status status, int64_t value);

/** @brief How much work a scheduler holds and has seen fail, at one moment. */
typedef struct tb_jobs_counts
{
    /** Jobs submitted and not finished: ready, running, or waiting for other
     * jobs or for their time. */
    size_t unfinished;
    /** Those of them that wait for their time: delayed, or between two runs
     * of a job that repeats. */
    size_t timed;
    /** Jobs that reported #TB_JOB_FAILED since the scheduler was made. */
    size_t failed;
    /** Jobs that finished as #TB_JOB_CANCELLED since the scheduler was
     * made. */
    size_t cancelled;
} tb_jobs_counts;

/**
 * @brief Count the work a scheduler holds.
 *
 * For a service that watches its own load, and that wants to know of
 * failures no outcome was given for. The counts are read one after another
 * while jobs come and go, so together they are only nearly a moment.
 *
 * @param jobs Required non-null.
 * @param[out] counts Receives the counts. Required non-null.
 * @par Threading Thread-safe.
 */
TB_API void tb_jobs_get_counts(const tb_jobs *jobs, tb_jobs_counts *counts);

/**
 * @brief Name a result, for a log or a message.
 * @param result A result of this module.
 * @return "ok" or "full", with static storage duration; "unknown result" for a value that is no
 * result. Never NULL.
 * @par Threading Thread-safe.
 */
TB_API const char *tb_jobs_result_name(tb_jobs_result result);

/**
 * @brief Name a status, for a log or a message.
 * @param status A status of a job.
 * @return "unfinished", "succeeded", "failed" or "cancelled", with static storage duration;
 * "unknown status" for a value that is no status. Never NULL.
 * @par Threading Thread-safe.
 */
TB_API const char *tb_job_status_name(tb_job_status status);

/* -------------------------------------------------------------------------
 * Loops.
 * ------------------------------------------------------------------------- */

/**
 * @brief The body of a parallel loop: do the work of some of its iterations.
 *
 * It is given a range, not one index, so that the call is paid for once for
 * many iterations.
 *
 * @code
 * static void scale_some(void *argument, size_t first, size_t count)
 * {
 *     float *const values = argument;
 *
 *     for (size_t index = first; index < first + count; index++)
 *     {
 *         values[index] *= 2.0f;
 *     }
 * }
 * @endcode
 *
 * @param argument The pointer given to tb_jobs_for(); may be NULL.
 * @param first The first iteration of the range.
 * @param count How many iterations the range has; at least 1.
 */
typedef void tb_job_range_function(void *argument, size_t first, size_t count);

/**
 * @brief Run the iterations of a loop on every thread, and return when all
 * of them are done.
 *
 * The iterations `0` to `count - 1` are divided into ranges of at most
 * `grain` iterations, and `function` is called once for each range, on the
 * workers and on the calling thread at the same time. Every iteration is in
 * exactly one range. Ranges are handed out as threads become free, so a
 * thread that gets slow iterations does not hold the others up.
 *
 * @code
 * tb_jobs_for(jobs, value_count, 0, scale_some, values);
 * @endcode
 *
 * The ranges run in no particular order and at the same time, so the body
 * must not depend on the order, and iterations in different ranges must not
 * write the same memory.
 *
 * @param jobs Required non-null.
 * @param count How many iterations there are. Zero returns at once.
 * @param grain The most iterations in one range, or 0 to let the scheduler
 * choose: about four ranges for each thread. Choose it yourself when you know
 * what an iteration costs: a range should be worth a microsecond or more of
 * work, and small enough that there are several for each thread.
 * @param function The body; required non-null.
 * @param argument Passed to every call of `function`; may be NULL. Whatever
 * it points to is only needed until this function returns.
 *
 * Of the productivity layer: it is built from tb_jobs_try_submit() and
 * tb_jobs_wait(), which a caller with another way to divide a loop uses
 * directly. On a scheduler that is full it takes fewer threads, down to the
 * calling one alone; it never waits for room.
 * @par Threading Thread-safe; may be called from inside a job, and from
 * inside the body of another loop.
 */
TB_API void tb_jobs_for(tb_jobs *jobs, size_t count, size_t grain, tb_job_range_function *function,
                        void *argument);

#endif
