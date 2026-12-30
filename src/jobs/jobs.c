#include "badger/jobs.h"

#include "badger/assert.h"
#include "badger/fatal.h"
#include "badger/fmt.h"
#include "badger/memory.h"
#include "badger/platform.h"
#include "badger/size.h"
#include "badger/system.h"
#include "badger/thread.h"
#include "deque.h"

#include "../core/blocks.h"

/* How the scheduler is put together.
 *
 * A job lives in a slot from the time it is submitted until it has finished.
 * Slots are made in blocks that never move, so a pointer to one stays good,
 * and a finished job's slot is used again for a later job. Each use has its
 * own generation, which is how a handle to a finished job is told from a
 * handle to the job that has the slot now.
 *
 * A job that is ready to run is in one of three kinds of place:
 *
 * - the queue of the worker that made it ready, which that worker pushes to
 *   and pops from without a lock, and which idle threads steal from;
 * - a queue that all threads share, behind a lock, for jobs made ready by a
 *   thread that is not a worker, and for what a worker's own queue has no
 *   room for;
 * - nowhere, while it waits for the jobs it depends on. Each of those keeps a
 *   list of the jobs that wait for it, and makes them ready as it finishes.
 *
 * There is one of each queue for each priority, and a thread looks through
 * all the foreground ones before any background one.
 *
 * A job may also wait for its time: one that was submitted with a delay, and
 * one that repeats, between two runs. Those are in a heap, ordered by when
 * they are due, behind a lock. No thread is kept for them. A thread that is
 * about to sleep for want of work looks at the heap, and when nobody else
 * has, it sleeps only until the first of them is due: it keeps the time.
 * Threads that do have work look at the heap whenever they run out of jobs
 * of their own, which is when they could take a job that has come due.
 *
 * A job that is only to be run once, now, pays for none of this. Whether
 * its description asked for more is one field of its slot, and whether it
 * has been cancelled is a bit of the generation that the thread which runs
 * it reads in any case.
 *
 * The aim throughout is that a worker which has work touches nothing that
 * another thread writes. It takes jobs from its own queue, takes slots for
 * new jobs from a store of its own, and counts what it submits and finishes
 * in counters of its own. The locks are for threads that are not workers,
 * for dependencies, and for the moments when a worker runs out. */

#define TB_JOBS_PRIORITY_COUNT ((size_t)2)

#define TB_JOBS_QUEUE_CAPACITY_DEFAULT ((size_t)256)

/* Slots and edges are made this many at a time, in blocks that are found
 * through a table of fixed size, which is what bounds how many unfinished
 * jobs there can be: 1,048,576, and four times as many dependencies. */
#define TB_JOBS_SLOTS_PER_BLOCK ((uint32_t)1024)
#define TB_JOBS_SLOT_BLOCKS_MAX ((uint32_t)1024)
#define TB_JOBS_EDGES_PER_BLOCK ((uint32_t)1024)
#define TB_JOBS_EDGE_BLOCKS_MAX ((uint32_t)4096)

/* Free slots that a worker moves between its own store and the shared one
 * at a time, so that it takes the lock of the shared one once for this many
 * jobs. Its own store holds up to twice as many. */
#define TB_JOBS_SLOT_STORE_BATCH ((uint32_t)64)

/* Jobs that a worker moves from a shared queue to its own beyond the one it
 * came for, for the same reason. */
#define TB_JOBS_SHARED_BATCH ((size_t)16)

/* How long a thread with nothing to run goes on looking through the queues
 * before it sleeps. Putting a thread to sleep and waking it costs several
 * microseconds, far more than a small job, and while one thread is looking
 * no other is woken. So a thread that would have work again within this
 * time should not sleep, and the price is a processor kept busy for this
 * long after the work has run out. */
#define TB_JOBS_SEARCH_NANOSECONDS UINT64_C(100000)

/* Times it looks between two readings of the clock. */
#define TB_JOBS_SEARCH_PASSES_PER_READING ((size_t)16)

/* Workers that go on looking at one time. The rest sleep as soon as one look
 * has found nothing. Idle workers that all keep looking do not find work any
 * sooner: they take turns at the same few cache lines, and the thread that
 * is trying to give them a job waits for its turn among them. One is enough
 * to take a job the moment it appears, and it wakes the next when there is
 * more than it can take. */
#define TB_JOBS_LOOKING_WORKERS_MAX ((size_t)1)

/* Keeps what one thread writes away from what another reads: twice the
 * usual size of a cache line, which is the size of one on Apple processors. */
#define TB_JOBS_CACHE_LINE_SIZE 128

/* The highest bit of a slot's generation is not part of the generation: it
 * says that tb_jobs_cancel() has named the job that has the slot. A thread
 * that runs a job reads the slot's generation anyway, to move it on when the
 * job has finished, so a job pays nothing to learn that it was not
 * cancelled. A handle's generation never has the bit. */
#define TB_JOBS_GENERATION_CANCEL UINT32_C(0x80000000)
#define TB_JOBS_GENERATION_MASK UINT32_C(0x7FFFFFFF)

/* Jobs that have come due which a thread takes out of the heap at a time,
 * before it lets go of the heap's lock to make them ready. */
#define TB_JOBS_DUE_BATCH ((size_t)16)

/* A wait with no limit. */
#define TB_JOBS_NO_LIMIT UINT64_MAX

typedef struct tb_job_slot tb_job_slot;

/* A job, from submission until it has finished. A slot and an edge are named
 * by an identifier, which is one more than its index, so that zero is none. */
struct tb_job_slot
{
    tb_job_function *function;
    void *argument;
    /* The next job in a shared queue. Guarded by that queue's lock. */
    tb_job_slot *next_queued;
    /* Guards `first_edge`, and the moment at which `generation` changes. */
    tb_mutex lock;
    /* Which use of the slot this is, in its lower bits: it changes when the
     * job finishes. Its highest bit is TB_JOBS_GENERATION_CANCEL, set under
     * `lock` by a thread that cancels the job. */
    tb_platform_atomic_u32 generation;
    /* Dependencies that have not finished, and one more while the job is
     * being submitted. The job is ready when it reaches zero. */
    tb_platform_atomic_size pending;
    /* The first edge to a job that waits for this one. */
    uint32_t first_edge;
    /* The next free slot, in whichever store the slot is in. */
    uint32_t next_free;
    /* This slot. */
    uint32_t id;
    /* One of tb_job_priority, in a byte. */
    uint8_t priority;
    /* Whether the job's description asked for something: a delay, an
     * interval, an outcome or a flag to stop it. Then the job has a record
     * of extras; see tb_job_extras. Written when the job is submitted,
     * before any other thread knows of it. */
    bool has_extras;
};

/* What a job's description asked for beyond running it once, now. It is kept
 * apart from the slot, in a block that is made when a job of the slot's
 * block first asks, and found by the slot's identifier. So a slot is as
 * small as it was before any of this, and a job that asks for nothing
 * touches nothing more. */
typedef struct tb_job_extras
{
    /* The caller's flag that asks the job to stop, or NULL. */
    const tb_platform_atomic_u32 *cancel_request;
    /* Where to write how the job ended, or NULL. */
    tb_job_outcome *outcome;
    /* Not zero for a job that repeats. */
    uint64_t interval;
    /* When the job is due, or was. Written by the thread that submits the
     * job or runs it, while the job is not in the heap; read under the
     * heap's lock while it is. */
    uint64_t deadline;
    /* What the job's function reported, or TB_JOB_UNFINISHED for nothing.
     * Written by the thread that runs the job. */
    int64_t reported_value;
    tb_job_status reported;
    /* The job's place in the heap of timers, plus one; zero while it is not
     * there. Guarded by the heap's lock. */
    uint32_t timer_index;
    /* Whether the job was taken out of the heap before its time, to end it.
     * Written under the heap's lock before the job is made ready, and read
     * by the thread that then runs it. */
    bool is_timer_cancelled;
} tb_job_extras;

/* One job waiting for another. */
typedef struct tb_job_edge
{
    /* The slot of the job that waits. */
    uint32_t dependent;
    /* The next edge of the job that is waited for, or the next free edge. */
    uint32_t next;
} tb_job_edge;

/* Jobs that are ready, for any thread to take, oldest first.
 *
 * It is two lists. A thread that makes a job ready adds it to the arrivals,
 * with one compare-and-exchange and no lock, so that a thread which submits
 * many jobs is never made to wait by the threads that take them. A thread
 * that takes a job takes it from the departures, under a lock, and when
 * those run out it takes all the arrivals at once and turns them round,
 * which puts the oldest first. Each job is turned round once. */
typedef struct tb_job_shared_queue
{
    /* The job that arrived last; each leads to the one before it. Written
     * by the threads that make jobs ready, and kept apart from what the
     * threads that take them write. */
    tb_platform_atomic_pointer newest_arrival;
    char padding_after_arrivals[TB_JOBS_CACHE_LINE_SIZE];

    tb_mutex lock; /* Guards `first_departure`. */
    /* The oldest job that is waiting to be taken. */
    tb_job_slot *first_departure;
    /* How many departures there are, for a thread that only wants to know
     * whether to take the lock. */
    tb_platform_atomic_size departure_count;
    char padding_after_departures[TB_JOBS_CACHE_LINE_SIZE];
} tb_job_shared_queue;

typedef struct tb_jobs_worker
{
    tb_jobs *jobs;
    tb_thread thread;
    char name[TB_THREAD_NAME_CAPACITY];
    char padding_before_queues[TB_JOBS_CACHE_LINE_SIZE];

    /* Its own ready jobs, for each priority. Thieves read and write these. */
    tb_job_deque queues[TB_JOBS_PRIORITY_COUNT];
    char padding_before_own[TB_JOBS_CACHE_LINE_SIZE];

    /* The rest is written by this worker's thread alone. */

    /* Where it looks first when it steals. */
    size_t next_victim;
    /* Its own store of free slots, and how many it holds. */
    uint32_t free_slot;
    uint32_t free_slot_count;
    /* Jobs that this thread has submitted, and finished. Other threads read
     * them to learn whether anything is unfinished. */
    tb_platform_atomic_size submitted_count;
    tb_platform_atomic_size finished_count;
    char padding_after[TB_JOBS_CACHE_LINE_SIZE];
} tb_jobs_worker;

/* The fields are grouped by who writes them, and the groups are kept a cache
 * line apart. A thread that writes a field takes its cache line away from
 * every thread that reads anything on it, so a count that one thread writes
 * for every job must not share a line with one that others read for every
 * job. */
struct tb_jobs
{
    /* Set when the scheduler is made, and only read afterwards. */
    tb_blocks blocks; /* where the scheduler and every block of its jobs come from */
    tb_jobs_worker *workers;
    size_t worker_count;
    /* The storage of every worker's queues, in one block. */
    tb_platform_atomic_pointer *queue_storage;
    /* The most unfinished jobs, or zero for no bound. */
    size_t pending_limit;
    char padding_after_constants[TB_JOBS_CACHE_LINE_SIZE];

    tb_job_shared_queue shared[TB_JOBS_PRIORITY_COUNT];

    /* Threads with nothing to run sleep here. These are written when a
     * thread goes to sleep or is woken, and read for every job. */
    tb_mutex sleep_lock;
    tb_condition wake;
    /* Threads that are asleep on `wake`, or about to be. */
    tb_platform_atomic_size sleeper_count;
    /* Those of them that wait for one job to finish. */
    tb_platform_atomic_size job_waiter_count;
    /* Those of them that wait for every job to finish. */
    tb_platform_atomic_size all_waiter_count;
    /* Not zero once the workers are to end. */
    tb_platform_atomic_u32 is_stopping;
    /* The deadline that a sleeping thread keeps the time for, or zero when
     * none does. Guarded by `sleep_lock`. */
    uint64_t timekeeper_deadline;
    char padding_after_sleepers[TB_JOBS_CACHE_LINE_SIZE];

    /* The jobs that wait for their time: a heap of slot identifiers, the
     * one due first at the front. Written when such a job is submitted,
     * comes due, repeats or is cancelled, and never for any other job. */
    tb_mutex timer_lock; /* Guards the heap, and its slots' places in it. */
    uint32_t *timers;
    size_t timer_length;
    size_t timer_capacity;
    /* The heap's length, for a thread that only wants to know whether to
     * take the lock. */
    tb_platform_atomic_u32 timer_count;
    /* Not zero once the scheduler is being destroyed: no job waits for its
     * time any more. */
    tb_platform_atomic_u32 is_draining;
    /* Jobs that reported a failure, and jobs that finished cancelled. */
    tb_platform_atomic_size failed_count;
    tb_platform_atomic_size cancelled_count;
    char padding_after_timers[TB_JOBS_CACHE_LINE_SIZE];

    /* Unfinished jobs, counted only by a scheduler with a bound, which
     * writes it for every job. */
    tb_platform_atomic_size bounded_count;
    char padding_after_bound[TB_JOBS_CACHE_LINE_SIZE];

    /* Threads that have no job and are looking for one. While there is one,
     * a job that becomes ready wakes nobody. Written whenever a thread runs
     * out of jobs of its own. */
    tb_platform_atomic_size searcher_count;
    /* Workers among them that go on looking after a first look found
     * nothing; at most TB_JOBS_LOOKING_WORKERS_MAX. */
    tb_platform_atomic_size looking_worker_count;
    char padding_after_searchers[TB_JOBS_CACHE_LINE_SIZE];

    /* What the threads that are not workers have submitted and finished.
     * Written by them for every job. */
    tb_platform_atomic_size other_submitted_count;
    tb_platform_atomic_size other_finished_count;
    char padding_after_other_counts[TB_JOBS_CACHE_LINE_SIZE];

    /* Guards the shared stores of free slots and edges, and the making of
     * new blocks. */
    tb_mutex pool_lock;
    tb_platform_atomic_pointer slot_blocks[TB_JOBS_SLOT_BLOCKS_MAX];
    tb_platform_atomic_u32 slot_count; /* Slots ever made. */
    /* The extras of the slots of each block, made when one is first asked
     * for. */
    tb_platform_atomic_pointer extras_blocks[TB_JOBS_SLOT_BLOCKS_MAX];
    uint32_t free_slot;
    tb_platform_atomic_pointer edge_blocks[TB_JOBS_EDGE_BLOCKS_MAX];
    uint32_t edge_count; /* Edges ever made. */
    uint32_t free_edge;
};

TB_STATIC_ASSERT((size_t)TB_JOB_PRIORITY_BACKGROUND + 1 == TB_JOBS_PRIORITY_COUNT,
                 "a priority is the index of its queues");

/* The worker that the calling thread is, of whichever scheduler, or NULL. */
static TB_THREAD_LOCAL tb_jobs_worker *tb_jobs_this_worker = NULL;

/* Where a thread that is not a worker looks first when it steals. A count
 * of its own, so that looking writes nothing that is shared. */
static TB_THREAD_LOCAL size_t tb_jobs_next_victim_here = 0;

/* The job that the calling thread is running, innermost, or NULL, and the
 * scheduler it is a job of. */
static TB_THREAD_LOCAL tb_job_slot *tb_jobs_running_slot = NULL;
static TB_THREAD_LOCAL tb_jobs *tb_jobs_running_scheduler = NULL;

static TB_NORETURN void tb_jobs_fail(const char *diagnostic)
{
    tb_fatal_message(diagnostic);
}

static bool tb_jobs_is_priority(tb_job_priority priority)
{
    return priority == TB_JOB_PRIORITY_FOREGROUND || priority == TB_JOB_PRIORITY_BACKGROUND;
}

/* The calling thread as a worker of `jobs`, or NULL when it is not one. */
static tb_jobs_worker *tb_jobs_worker_here(const tb_jobs *jobs)
{
    tb_jobs_worker *const worker = tb_jobs_this_worker;

    if (worker != NULL && worker->jobs == jobs)
    {
        return worker;
    }
    return NULL;
}

/* ---------------------------------------------------------------------------
 * Slots and edges.
 * ------------------------------------------------------------------------- */

static tb_job_slot *tb_jobs_slot(tb_jobs *jobs, uint32_t id)
{
    const uint32_t index = id - 1;
    tb_job_slot *const block = (tb_job_slot *)tb_platform_atomic_pointer_load(
        &jobs->slot_blocks[index / TB_JOBS_SLOTS_PER_BLOCK]);

    return &block[index % TB_JOBS_SLOTS_PER_BLOCK];
}

static tb_job_edge *tb_jobs_edge(tb_jobs *jobs, uint32_t id)
{
    const uint32_t index = id - 1;
    tb_job_edge *const block = (tb_job_edge *)tb_platform_atomic_pointer_load(
        &jobs->edge_blocks[index / TB_JOBS_EDGES_PER_BLOCK]);

    return &block[index % TB_JOBS_EDGES_PER_BLOCK];
}

/* The extras of the job that has a slot. The block is made at the first
 * call for any slot of it, zeroed. */
static tb_job_extras *tb_jobs_extras(tb_jobs *jobs, uint32_t id)
{
    const uint32_t index = id - 1;
    tb_platform_atomic_pointer *const place = &jobs->extras_blocks[index / TB_JOBS_SLOTS_PER_BLOCK];
    tb_job_extras *block = (tb_job_extras *)tb_platform_atomic_pointer_load(place);

    if (block == NULL)
    {
        tb_mutex_lock(&jobs->pool_lock);
        block = (tb_job_extras *)tb_platform_atomic_pointer_load(place);
        if (block == NULL)
        {
            block = (tb_job_extras *)tb_blocks_calloc(&jobs->blocks, TB_JOBS_SLOTS_PER_BLOCK,
                                                      sizeof(tb_job_extras));
            tb_platform_atomic_pointer_store(place, block);
        }
        tb_mutex_unlock(&jobs->pool_lock);
    }
    return &block[index % TB_JOBS_SLOTS_PER_BLOCK];
}

/* Which use of a slot this is: what a handle to the job that has the slot
 * now holds. */
static uint32_t tb_jobs_slot_generation(const tb_job_slot *slot)
{
    return tb_platform_atomic_u32_load(&slot->generation) & TB_JOBS_GENERATION_MASK;
}

/* Whether `id` names a slot that this scheduler has made. */
static bool tb_jobs_has_slot(tb_jobs *jobs, uint32_t id)
{
    return id != 0 && id <= tb_platform_atomic_u32_load(&jobs->slot_count);
}

/* A slot from the shared store, or a new one. The caller holds the lock of
 * the pools. */
static tb_job_slot *tb_jobs_take_shared_slot(tb_jobs *jobs)
{
    tb_job_slot *slot = NULL;
    uint32_t made = 0;

    if (jobs->free_slot != 0)
    {
        slot = tb_jobs_slot(jobs, jobs->free_slot);
        jobs->free_slot = slot->next_free;
        return slot;
    }
    made = tb_platform_atomic_u32_load(&jobs->slot_count);
    if (made == TB_JOBS_SLOT_BLOCKS_MAX * TB_JOBS_SLOTS_PER_BLOCK)
    {
        tb_jobs_fail("jobs: more than 1,048,576 jobs are unfinished at once\n");
    }
    if (made % TB_JOBS_SLOTS_PER_BLOCK == 0)
    {
        /* Zeroed: an unlocked lock, no edges, and the first generation. */
        tb_platform_atomic_pointer_store(
            &jobs->slot_blocks[made / TB_JOBS_SLOTS_PER_BLOCK],
            tb_blocks_calloc(&jobs->blocks, TB_JOBS_SLOTS_PER_BLOCK, sizeof(tb_job_slot)));
    }
    /* Counted once its block is in place: a slot that has an identifier can
     * be found. */
    tb_platform_atomic_u32_store(&jobs->slot_count, made + 1);
    slot = tb_jobs_slot(jobs, made + 1);
    slot->id = made + 1;
    return slot;
}

/* A slot for a new job. A worker takes it from its own store, and fills that
 * from the shared one when it is empty, a batch at a time. */
static tb_job_slot *tb_jobs_take_slot(tb_jobs *jobs, tb_jobs_worker *worker)
{
    tb_job_slot *slot = NULL;

    if (worker != NULL && worker->free_slot != 0)
    {
        slot = tb_jobs_slot(jobs, worker->free_slot);
        worker->free_slot = slot->next_free;
        worker->free_slot_count--;
        return slot;
    }
    tb_mutex_lock(&jobs->pool_lock);
    slot = tb_jobs_take_shared_slot(jobs);
    if (worker != NULL)
    {
        /* Only slots that are free already: new ones are made as needed. */
        while (worker->free_slot_count < TB_JOBS_SLOT_STORE_BATCH && jobs->free_slot != 0)
        {
            tb_job_slot *const spare = tb_jobs_slot(jobs, jobs->free_slot);

            jobs->free_slot = spare->next_free;
            spare->next_free = worker->free_slot;
            worker->free_slot = spare->id;
            worker->free_slot_count++;
        }
    }
    tb_mutex_unlock(&jobs->pool_lock);
    return slot;
}

/* Gives back the slot of a finished job. A worker keeps it, and passes a
 * batch on to the shared store when it holds two. */
static void tb_jobs_give_back_slot(tb_jobs *jobs, tb_jobs_worker *worker, tb_job_slot *slot)
{
    tb_job_slot *last = NULL;
    uint32_t first = 0;

    if (worker == NULL)
    {
        tb_mutex_lock(&jobs->pool_lock);
        slot->next_free = jobs->free_slot;
        jobs->free_slot = slot->id;
        tb_mutex_unlock(&jobs->pool_lock);
        return;
    }
    slot->next_free = worker->free_slot;
    worker->free_slot = slot->id;
    worker->free_slot_count++;
    if (worker->free_slot_count < TB_JOBS_SLOT_STORE_BATCH * 2)
    {
        return;
    }
    /* The newest batch, from the head of the list to its last slot. */
    first = worker->free_slot;
    last = tb_jobs_slot(jobs, first);
    for (uint32_t step = 1; step < TB_JOBS_SLOT_STORE_BATCH; step++)
    {
        last = tb_jobs_slot(jobs, last->next_free);
    }
    worker->free_slot = last->next_free;
    worker->free_slot_count -= TB_JOBS_SLOT_STORE_BATCH;
    tb_mutex_lock(&jobs->pool_lock);
    last->next_free = jobs->free_slot;
    jobs->free_slot = first;
    tb_mutex_unlock(&jobs->pool_lock);
}

static uint32_t tb_jobs_take_edge(tb_jobs *jobs)
{
    uint32_t id = 0;

    tb_mutex_lock(&jobs->pool_lock);
    if (jobs->free_edge != 0)
    {
        id = jobs->free_edge;
        jobs->free_edge = tb_jobs_edge(jobs, id)->next;
        tb_mutex_unlock(&jobs->pool_lock);
        return id;
    }
    if (jobs->edge_count == TB_JOBS_EDGE_BLOCKS_MAX * TB_JOBS_EDGES_PER_BLOCK)
    {
        tb_jobs_fail("jobs: more than 4,194,304 dependencies are unfinished at once\n");
    }
    if (jobs->edge_count % TB_JOBS_EDGES_PER_BLOCK == 0)
    {
        tb_platform_atomic_pointer_store(
            &jobs->edge_blocks[jobs->edge_count / TB_JOBS_EDGES_PER_BLOCK],
            tb_blocks_calloc(&jobs->blocks, TB_JOBS_EDGES_PER_BLOCK, sizeof(tb_job_edge)));
    }
    jobs->edge_count++;
    id = jobs->edge_count;
    tb_mutex_unlock(&jobs->pool_lock);
    return id;
}

/* Gives back a list of edges, from `first` to `last` by their `next`, or
 * nothing when `first` is zero. */
static void tb_jobs_give_back_edges(tb_jobs *jobs, uint32_t first, uint32_t last)
{
    if (first == 0)
    {
        return;
    }
    tb_mutex_lock(&jobs->pool_lock);
    tb_jobs_edge(jobs, last)->next = jobs->free_edge;
    jobs->free_edge = first;
    tb_mutex_unlock(&jobs->pool_lock);
}

/* ---------------------------------------------------------------------------
 * Counting what is unfinished.
 *
 * Every thread counts the jobs it submits and the jobs it finishes, a worker
 * in counters of its own and the other threads in two that they share. One
 * count of unfinished jobs would be written by every thread for every job,
 * and the threads would spend their time passing it between them.
 * ------------------------------------------------------------------------- */

static void tb_jobs_count_submitted(tb_jobs *jobs, tb_jobs_worker *worker)
{
    if (worker != NULL)
    {
        (void)tb_platform_atomic_size_add(&worker->submitted_count, 1);
        return;
    }
    (void)tb_platform_atomic_size_add(&jobs->other_submitted_count, 1);
}

static void tb_jobs_count_finished(tb_jobs *jobs, tb_jobs_worker *worker)
{
    if (worker != NULL)
    {
        (void)tb_platform_atomic_size_add(&worker->finished_count, 1);
        return;
    }
    (void)tb_platform_atomic_size_add(&jobs->other_finished_count, 1);
}

/* Whether every job that was submitted has finished.
 *
 * The finished counts are all read before any submitted count. The counts
 * only rise, so the first sum is no more than what had finished when its
 * reading ended, and the second no less than what had been submitted by
 * then. When the two are equal, nothing was unfinished at that moment. */
static bool tb_jobs_is_idle(tb_jobs *jobs)
{
    size_t finished = tb_platform_atomic_size_load(&jobs->other_finished_count);
    size_t submitted = 0;

    for (size_t index = 0; index < jobs->worker_count; index++)
    {
        finished += tb_platform_atomic_size_load(&jobs->workers[index].finished_count);
    }
    submitted = tb_platform_atomic_size_load(&jobs->other_submitted_count);
    for (size_t index = 0; index < jobs->worker_count; index++)
    {
        submitted += tb_platform_atomic_size_load(&jobs->workers[index].submitted_count);
    }
    return submitted == finished;
}

/* ---------------------------------------------------------------------------
 * Sleeping and waking.
 *
 * A thread that is about to sleep counts itself, and only then looks once
 * more for a reason not to. A thread that gives it such a reason, a job that
 * is ready or one that has finished, does so first, and only then looks at
 * the count. Whichever of the two looks second sees what the other did: the
 * sleeper stays awake, or the waker takes the lock and wakes it. The sleeper
 * holds the lock from before it counts itself until it is asleep, so a wake
 * cannot fall between its last look and its sleep.
 * ------------------------------------------------------------------------- */

/* Why a thread is looking for work, which is also when it should stop. */
typedef struct tb_jobs_reason
{
    /* A worker: until the scheduler stops. */
    bool is_worker;
    /* Until nothing is unfinished. */
    bool is_for_all;
    /* Until a scheduler with a bound has room for one more job. */
    bool is_for_room;
    /* Otherwise: until the job that had `generation` of `slot` finishes. */
    tb_job_slot *slot;
    uint32_t generation;
    /* Whichever it is, no longer than until `deadline`, when there is one. */
    bool has_deadline;
    uint64_t deadline;
} tb_jobs_reason;

/* Whether what the thread waits for has happened. */
static bool tb_jobs_reason_is_met(tb_jobs *jobs, const tb_jobs_reason *reason)
{
    if (reason->is_worker)
    {
        return tb_platform_atomic_u32_load(&jobs->is_stopping) != 0;
    }
    if (reason->is_for_all)
    {
        return tb_jobs_is_idle(jobs);
    }
    if (reason->is_for_room)
    {
        return tb_platform_atomic_size_load(&jobs->bounded_count) < jobs->pending_limit;
    }
    return tb_jobs_slot_generation(reason->slot) != reason->generation;
}

/* Whether the thread is to stop looking for work: what it waits for has
 * happened, or its time is up. */
static bool tb_jobs_reason_has_ended(tb_jobs *jobs, const tb_jobs_reason *reason)
{
    if (tb_jobs_reason_is_met(jobs, reason))
    {
        return true;
    }
    return reason->has_deadline && tb_platform_clock_nanoseconds() >= reason->deadline;
}

/* Whether a thread with this reason looks at it between any two jobs: a
 * thread that waits for one job, for room, or for a limited time. The other
 * reasons cost more to look at, and are looked at when there is nothing to
 * run. */
static bool tb_jobs_reason_is_looked_at_often(const tb_jobs_reason *reason)
{
    return reason->slot != NULL || reason->is_for_room || reason->has_deadline;
}

/* The count of sleepers that a thread with this reason is one of, beside
 * the count of them all; NULL for a worker, which waits only for work. */
static tb_platform_atomic_size *tb_jobs_waiter_count(tb_jobs *jobs, const tb_jobs_reason *reason)
{
    if (reason->is_worker)
    {
        return NULL;
    }
    if (reason->is_for_all)
    {
        return &jobs->all_waiter_count;
    }
    /* A thread that waits for room waits for a job to finish, as one that
     * waits for a job does. */
    return &jobs->job_waiter_count;
}

/* When the first of the jobs that wait for their time is due, or zero when
 * none waits. */
static uint64_t tb_jobs_next_deadline(tb_jobs *jobs)
{
    uint64_t deadline = 0;

    tb_mutex_lock(&jobs->timer_lock);
    if (jobs->timer_length != 0)
    {
        deadline = tb_jobs_extras(jobs, jobs->timers[0])->deadline;
    }
    tb_mutex_unlock(&jobs->timer_lock);
    return deadline;
}

/* How long a thread that is about to sleep may sleep: until its own time is
 * up, and, when it takes the keeping of the time on itself, until the first
 * timer is due. The caller holds the lock of the sleepers. `*kept` receives
 * the deadline the thread keeps the time for, or zero. */
static uint64_t tb_jobs_sleep_limit(tb_jobs *jobs, const tb_jobs_reason *reason, uint64_t *kept)
{
    const bool has_timers = tb_platform_atomic_u32_load(&jobs->timer_count) != 0;
    uint64_t limit = TB_JOBS_NO_LIMIT;
    uint64_t now = 0;
    uint64_t next = 0;

    *kept = 0;
    if (!reason->has_deadline && !has_timers)
    {
        return TB_JOBS_NO_LIMIT;
    }
    now = tb_platform_clock_nanoseconds();
    if (reason->has_deadline)
    {
        limit = reason->deadline > now ? reason->deadline - now : 0;
    }
    if (has_timers)
    {
        next = tb_jobs_next_deadline(jobs);
    }
    /* One thread keeps the time for a deadline. A second takes over only
     * for an earlier one. */
    if (next != 0 && (jobs->timekeeper_deadline == 0 || next < jobs->timekeeper_deadline))
    {
        const uint64_t until = next > now ? next - now : 0;

        jobs->timekeeper_deadline = next;
        *kept = next;
        if (until < limit)
        {
            limit = until;
        }
    }
    return limit;
}

/* Whether a shared queue holds a job. A moment's reading. */
static bool tb_jobs_shared_has_job(tb_job_shared_queue *queue)
{
    return tb_platform_atomic_pointer_load(&queue->newest_arrival) != NULL ||
           tb_platform_atomic_size_load(&queue->departure_count) != 0;
}

/* Whether any queue holds a job. A moment's reading. */
static bool tb_jobs_has_ready_job(tb_jobs *jobs)
{
    for (size_t priority = 0; priority < TB_JOBS_PRIORITY_COUNT; priority++)
    {
        if (tb_jobs_shared_has_job(&jobs->shared[priority]))
        {
            return true;
        }
        for (size_t index = 0; index < jobs->worker_count; index++)
        {
            if (tb_job_deque_count(&jobs->workers[index].queues[priority]) != 0)
            {
                return true;
            }
        }
    }
    return false;
}

/* Sleeps until woken, unless there is a job to run or the reason has ended.
 * It may return with neither true; the caller looks again. Returns whether
 * the thread kept the time while it slept: then a job may have come due,
 * and the time is nobody's until a thread sleeps again. */
static bool tb_jobs_sleep(tb_jobs *jobs, const tb_jobs_reason *reason)
{
    tb_platform_atomic_size *const waiter_count = tb_jobs_waiter_count(jobs, reason);
    uint64_t kept = 0;

    tb_mutex_lock(&jobs->sleep_lock);
    (void)tb_platform_atomic_size_add(&jobs->sleeper_count, 1);
    if (waiter_count != NULL)
    {
        (void)tb_platform_atomic_size_add(waiter_count, 1);
    }
    if (!tb_jobs_has_ready_job(jobs) && !tb_jobs_reason_has_ended(jobs, reason))
    {
        const uint64_t limit = tb_jobs_sleep_limit(jobs, reason, &kept);

        if (limit == TB_JOBS_NO_LIMIT)
        {
            tb_condition_wait(&jobs->wake, &jobs->sleep_lock);
        }
        else if (limit != 0)
        {
            (void)tb_condition_wait_for(&jobs->wake, &jobs->sleep_lock, limit);
        }
        /* Unless a thread with an earlier deadline has taken over. */
        if (kept != 0 && jobs->timekeeper_deadline == kept)
        {
            jobs->timekeeper_deadline = 0;
        }
    }
    if (waiter_count != NULL)
    {
        (void)tb_platform_atomic_size_subtract(waiter_count, 1);
    }
    (void)tb_platform_atomic_size_subtract(&jobs->sleeper_count, 1);
    tb_mutex_unlock(&jobs->sleep_lock);
    return kept != 0;
}

/* Wakes one sleeper, if any. Call after what it is to notice has been done. */
static void tb_jobs_wake_one(tb_jobs *jobs)
{
    if (tb_platform_atomic_size_load(&jobs->sleeper_count) == 0)
    {
        return;
    }
    tb_mutex_lock(&jobs->sleep_lock);
    tb_condition_wake_one(&jobs->wake);
    tb_mutex_unlock(&jobs->sleep_lock);
}

/* Wakes every sleeper. Call after what they are to notice has been done. */
static void tb_jobs_wake_all(tb_jobs *jobs)
{
    if (tb_platform_atomic_size_load(&jobs->sleeper_count) == 0)
    {
        return;
    }
    tb_mutex_lock(&jobs->sleep_lock);
    tb_condition_wake_all(&jobs->wake);
    tb_mutex_unlock(&jobs->sleep_lock);
}

/* ---------------------------------------------------------------------------
 * Ready jobs.
 * ------------------------------------------------------------------------- */

static void tb_jobs_share(tb_job_shared_queue *queue, tb_job_slot *slot)
{
    void *newest = tb_platform_atomic_pointer_load(&queue->newest_arrival);

    /* Written before the job is published, and written again when another
     * thread got in first. */
    do
    {
        slot->next_queued = (tb_job_slot *)newest;
    } while (!tb_platform_atomic_pointer_compare_exchange(&queue->newest_arrival, &newest, slot));
}

/* Makes the arrivals the departures, oldest first. The caller holds the
 * queue's lock, and there are no departures. */
static void tb_jobs_admit_arrivals(tb_job_shared_queue *queue)
{
    tb_job_slot *arrival =
        (tb_job_slot *)tb_platform_atomic_pointer_exchange(&queue->newest_arrival, NULL);
    tb_job_slot *first = NULL;
    size_t count = 0;

    /* The newest leads to the one before it; turned round, the oldest
     * leads to the one after it. */
    while (arrival != NULL)
    {
        tb_job_slot *const older = arrival->next_queued;

        arrival->next_queued = first;
        first = arrival;
        arrival = older;
        count++;
    }
    queue->first_departure = first;
    tb_platform_atomic_size_store(&queue->departure_count, count);
}

/* The oldest departure, removed, or NULL. The caller holds the queue's
 * lock. */
static tb_job_slot *tb_jobs_remove_first(tb_job_shared_queue *queue)
{
    tb_job_slot *const slot = queue->first_departure;

    if (slot == NULL)
    {
        return NULL;
    }
    queue->first_departure = slot->next_queued;
    (void)tb_platform_atomic_size_subtract(&queue->departure_count, 1);
    return slot;
}

/* Puts a job back as the oldest departure. The caller holds the queue's
 * lock. */
static void tb_jobs_put_back_first(tb_job_shared_queue *queue, tb_job_slot *slot)
{
    slot->next_queued = queue->first_departure;
    queue->first_departure = slot;
    (void)tb_platform_atomic_size_add(&queue->departure_count, 1);
}

/* Takes the oldest job of a shared queue, or returns NULL when it has none
 * or another thread is at it. A worker takes some of the next ones into its
 * own queue as well, so that it comes back for the lock once in a batch, and
 * idle threads can steal them without it.
 *
 * A thread that finds the lock taken does not wait for it. The thread that
 * has it may be turning round a long list of arrivals, and there are other
 * queues to look in meanwhile; a thread that finds nothing anywhere comes
 * back. */
static tb_job_slot *tb_jobs_take_shared(tb_job_shared_queue *queue, tb_job_deque *own_queue)
{
    tb_job_slot *slot = NULL;

    if (!tb_jobs_shared_has_job(queue) || !tb_mutex_try_lock(&queue->lock))
    {
        return NULL;
    }
    if (queue->first_departure == NULL)
    {
        tb_jobs_admit_arrivals(queue);
    }
    slot = tb_jobs_remove_first(queue);
    if (slot != NULL && own_queue != NULL)
    {
        for (size_t moved = 0; moved < TB_JOBS_SHARED_BATCH; moved++)
        {
            /* Removed before it is pushed: once it is in the worker's own
             * queue a thief may run it, and its slot may be in another
             * queue before this one has been stepped past it. */
            tb_job_slot *const next = tb_jobs_remove_first(queue);

            if (next == NULL)
            {
                break;
            }
            if (!tb_job_deque_push(own_queue, next))
            {
                tb_jobs_put_back_first(queue, next);
                break;
            }
        }
    }
    tb_mutex_unlock(&queue->lock);
    return slot;
}

/* Puts a job where a thread will find it, and sees to it that one looks. A
 * worker keeps the job in its own queue while there is room.
 *
 * A sleeper is woken only when no thread is searching. A searcher will find
 * the job, or will look once more as it goes to sleep and see it, and when
 * it finds one it wakes the next thread itself. So a burst of jobs wakes
 * threads one after another, not one for each job.
 *
 * Nor is one woken for the job that a worker makes ready by finishing the
 * job it waited for, when it is the only job in that worker's foreground
 * queue: the worker takes it next. A chain of jobs then runs on one thread
 * and wakes nobody. A worker that, having finished, returns to a job that is
 * waiting, and so does not take it, wakes a sleeper for it then; see
 * tb_jobs_work_until(). */
static void tb_jobs_make_ready(tb_jobs *jobs, tb_jobs_worker *worker, tb_job_slot *slot,
                               bool is_finishing)
{
    bool is_queued = false;
    bool is_next_here = false;

    if (worker != NULL)
    {
        tb_job_deque *const queue = &worker->queues[slot->priority];

        is_next_here = is_finishing && slot->priority == TB_JOB_PRIORITY_FOREGROUND &&
                       tb_job_deque_count(queue) == 0;
        is_queued = tb_job_deque_push(queue, slot);
    }
    if (!is_queued)
    {
        tb_jobs_share(&jobs->shared[slot->priority], slot);
        is_next_here = false;
    }
    if (!is_next_here && tb_platform_atomic_size_load(&jobs->searcher_count) == 0)
    {
        tb_jobs_wake_one(jobs);
    }
}

/* Takes a job from another worker's queue. `worker` is the calling thread
 * as a worker, or NULL. */
static tb_job_slot *tb_jobs_steal(tb_jobs *jobs, tb_jobs_worker *worker, size_t priority)
{
    size_t start = 0;

    /* A different victim first each time, so that thieves spread out. */
    if (worker != NULL)
    {
        start = worker->next_victim;
        worker->next_victim++;
    }
    else
    {
        start = tb_jobs_next_victim_here;
        tb_jobs_next_victim_here++;
    }
    for (size_t offset = 0; offset < jobs->worker_count; offset++)
    {
        tb_jobs_worker *const victim = &jobs->workers[(start + offset) % jobs->worker_count];
        tb_job_slot *slot = NULL;

        if (victim == worker)
        {
            continue;
        }
        slot = (tb_job_slot *)tb_job_deque_steal(&victim->queues[priority]);
        if (slot != NULL)
        {
            return slot;
        }
    }
    return NULL;
}

/* The next job for the calling thread, or NULL when it found none: every
 * foreground job before any background one, and at each priority its own
 * queue, then the shared one, then the other workers'. */
static tb_job_slot *tb_jobs_find(tb_jobs *jobs, tb_jobs_worker *worker)
{
    for (size_t priority = 0; priority < TB_JOBS_PRIORITY_COUNT; priority++)
    {
        tb_job_deque *own_queue = NULL;
        tb_job_slot *slot = NULL;

        if (worker != NULL)
        {
            own_queue = &worker->queues[priority];
            slot = (tb_job_slot *)tb_job_deque_pop(own_queue);
            if (slot != NULL)
            {
                return slot;
            }
        }
        slot = tb_jobs_take_shared(&jobs->shared[priority], own_queue);
        if (slot != NULL)
        {
            return slot;
        }
        slot = tb_jobs_steal(jobs, worker, priority);
        if (slot != NULL)
        {
            return slot;
        }
    }
    return NULL;
}

/* Whether the calling thread may go on looking for a job after a first look
 * found none. A thread that waits for a job always may: its job is on the
 * way. Of the workers, only a few at a time; one that may must say when it
 * stops, with tb_jobs_stop_looking(). */
static bool tb_jobs_may_go_on_looking(tb_jobs *jobs, const tb_jobs_reason *reason)
{
    if (!reason->is_worker)
    {
        return true;
    }
    if (tb_platform_atomic_size_add(&jobs->looking_worker_count, 1) <= TB_JOBS_LOOKING_WORKERS_MAX)
    {
        return true;
    }
    (void)tb_platform_atomic_size_subtract(&jobs->looking_worker_count, 1);
    return false;
}

static void tb_jobs_stop_looking(tb_jobs *jobs, const tb_jobs_reason *reason)
{
    if (reason->is_worker)
    {
        (void)tb_platform_atomic_size_subtract(&jobs->looking_worker_count, 1);
    }
}

static void tb_jobs_release_due(tb_jobs *jobs, tb_jobs_worker *worker);

/* Looks for a job in every queue: once, and then, if the thread may, again
 * and again for a while, before it gives up and sleeps. Returns the job, or
 * NULL when there was none or the reason ended.
 *
 * While it looks, the thread is counted as a searcher, and threads that make
 * jobs ready do not wake a sleeper. When it finds a job, no other thread is
 * searching, and more jobs are ready, it wakes one to search in its place.
 *
 * A worker comes here whenever its own foreground queue is empty, so it is
 * counted from the moment it has nothing of its own to do. Counting it only
 * once a first look had failed left a gap, after every job, in which a new
 * job found no searcher and woke a sleeping thread for nothing. */
static tb_job_slot *tb_jobs_search(tb_jobs *jobs, tb_jobs_worker *worker,
                                   const tb_jobs_reason *reason)
{
    tb_job_slot *slot = NULL;
    uint64_t start = 0;
    size_t searchers_left = 0;
    bool has_started_the_clock = false;
    bool is_over = false;
    bool is_looking_on = false;

    (void)tb_platform_atomic_size_add(&jobs->searcher_count, 1);
    /* A thread that is out of jobs of its own is one that could take a job
     * that has come due. */
    if (tb_platform_atomic_u32_load(&jobs->timer_count) != 0)
    {
        tb_jobs_release_due(jobs, worker);
    }
    slot = tb_jobs_find(jobs, worker);
    is_over = slot != NULL || tb_jobs_reason_has_ended(jobs, reason);
    if (!is_over)
    {
        is_looking_on = tb_jobs_may_go_on_looking(jobs, reason);
        is_over = !is_looking_on;
    }
    while (!is_over)
    {
        for (size_t pass = 0; pass < TB_JOBS_SEARCH_PASSES_PER_READING && !is_over; pass++)
        {
            /* Between two looks at queues that were empty: the thread whose
             * job this one waits for may share its core. */
            tb_thread_relax();
            slot = tb_jobs_find(jobs, worker);
            is_over = slot != NULL || tb_jobs_reason_has_ended(jobs, reason);
        }
        /* The clock is not read at all by a search that soon finds a job. */
        if (!is_over && !has_started_the_clock)
        {
            start = tb_platform_clock_nanoseconds();
            has_started_the_clock = true;
        }
        else if (!is_over)
        {
            is_over = tb_platform_clock_nanoseconds() - start >= TB_JOBS_SEARCH_NANOSECONDS;
        }
    }
    if (is_looking_on)
    {
        tb_jobs_stop_looking(jobs, reason);
    }
    searchers_left = tb_platform_atomic_size_subtract(&jobs->searcher_count, 1);
    /* Looked at after this thread is no longer counted: a job that became
     * ready while it was counted woke nobody, and is seen here. With one job
     * and no more, there is nothing for a second thread to do. */
    if (slot != NULL && searchers_left == 0 && tb_jobs_has_ready_job(jobs))
    {
        tb_jobs_wake_one(jobs);
    }
    return slot;
}

/* ---------------------------------------------------------------------------
 * Running a job.
 * ------------------------------------------------------------------------- */

/* One of the things a job waited for is done: a job that it depended on
 * finished, when `is_finishing`, or it was submitted. */
static void tb_jobs_count_down(tb_jobs *jobs, tb_jobs_worker *worker, tb_job_slot *slot,
                               bool is_finishing)
{
    if (tb_platform_atomic_size_subtract(&slot->pending, 1) == 0)
    {
        tb_jobs_make_ready(jobs, worker, slot, is_finishing);
    }
}

/* ---------------------------------------------------------------------------
 * Jobs that wait for their time.
 *
 * The heap holds slot identifiers, ordered by their slots' deadlines. Every
 * function here that says so is called with the heap's lock held, and none
 * of them takes another lock: a job is made ready after the lock is let go.
 * ------------------------------------------------------------------------- */

static uint64_t tb_jobs_timer_deadline(tb_jobs *jobs, size_t index)
{
    return tb_jobs_extras(jobs, jobs->timers[index])->deadline;
}

/* Puts a slot at a place in the heap, and tells the slot. Locked. */
static void tb_jobs_timer_place(tb_jobs *jobs, size_t index, uint32_t id)
{
    jobs->timers[index] = id;
    tb_jobs_extras(jobs, id)->timer_index = (uint32_t)index + 1;
}

/* Moves the slot at `index` towards the front until the one before it in
 * the heap's order is due no later. Locked. */
static void tb_jobs_timer_sift_up(tb_jobs *jobs, size_t index)
{
    const uint32_t id = jobs->timers[index];
    const uint64_t deadline = tb_jobs_extras(jobs, id)->deadline;

    while (index > 0)
    {
        const size_t parent = (index - 1) / 2;

        if (tb_jobs_timer_deadline(jobs, parent) <= deadline)
        {
            break;
        }
        tb_jobs_timer_place(jobs, index, jobs->timers[parent]);
        index = parent;
    }
    tb_jobs_timer_place(jobs, index, id);
}

/* Moves the slot at `index` towards the back until both that follow it in
 * the heap's order are due no sooner. Locked. */
static void tb_jobs_timer_sift_down(tb_jobs *jobs, size_t index)
{
    const uint32_t id = jobs->timers[index];
    const uint64_t deadline = tb_jobs_extras(jobs, id)->deadline;

    for (;;)
    {
        size_t child = index * 2 + 1;

        if (child >= jobs->timer_length)
        {
            break;
        }
        if (child + 1 < jobs->timer_length &&
            tb_jobs_timer_deadline(jobs, child + 1) < tb_jobs_timer_deadline(jobs, child))
        {
            child++;
        }
        if (deadline <= tb_jobs_timer_deadline(jobs, child))
        {
            break;
        }
        tb_jobs_timer_place(jobs, index, jobs->timers[child]);
        index = child;
    }
    tb_jobs_timer_place(jobs, index, id);
}

/* Takes the slot at `index` out of the heap. Locked. */
static tb_job_slot *tb_jobs_timer_remove_at(tb_jobs *jobs, size_t index)
{
    tb_job_slot *const slot = tb_jobs_slot(jobs, jobs->timers[index]);
    const size_t last = jobs->timer_length - 1;

    tb_jobs_extras(jobs, slot->id)->timer_index = 0;
    jobs->timer_length = last;
    tb_platform_atomic_u32_store(&jobs->timer_count, (uint32_t)last);
    if (index != last)
    {
        /* The last takes the place, and goes where its deadline puts it. */
        tb_jobs_timer_place(jobs, index, jobs->timers[last]);
        tb_jobs_timer_sift_up(jobs, index);
        tb_jobs_timer_sift_down(jobs, tb_jobs_extras(jobs, jobs->timers[last])->timer_index - 1);
    }
    return slot;
}

/* Whether a job has been asked to stop: by tb_jobs_cancel(), or by the flag
 * its description named. */
static bool tb_jobs_slot_is_cancel_requested(tb_jobs *jobs, const tb_job_slot *slot)
{
    if ((tb_platform_atomic_u32_load(&slot->generation) & TB_JOBS_GENERATION_CANCEL) != 0)
    {
        return true;
    }
    return slot->has_extras && tb_jobs_extras(jobs, slot->id)->cancel_request != NULL &&
           tb_platform_atomic_u32_load(tb_jobs_extras(jobs, slot->id)->cancel_request) != 0;
}

/* Puts a job in the heap, to wait until `tb_jobs_extras(jobs, slot->id)->deadline`. Returns false,
 * and does nothing, when the job is not to wait: it has been asked to stop,
 * or the scheduler is being destroyed. `*is_first` says whether the job is
 * now the one due first, which a sleeping thread must hear of.
 *
 * A thread that cancels the job asks first and looks in the heap second,
 * and this looks at the request under the heap's lock: one of the two sees
 * the other, so a job that was asked to stop never stays in the heap. */
static bool tb_jobs_timer_add(tb_jobs *jobs, tb_job_slot *slot, bool *is_first)
{
    *is_first = false;
    tb_mutex_lock(&jobs->timer_lock);
    if (tb_platform_atomic_u32_load(&jobs->is_draining) != 0 ||
        tb_jobs_slot_is_cancel_requested(jobs, slot))
    {
        tb_mutex_unlock(&jobs->timer_lock);
        return false;
    }
    if (jobs->timer_length == jobs->timer_capacity)
    {
        size_t capacity = 64;

        if (jobs->timer_capacity != 0)
        {
            /* Never more than there are slots, of which there are far fewer
             * than half the largest size. */
            capacity = jobs->timer_capacity * 2;
        }
        jobs->timers = (uint32_t *)tb_blocks_realloc_array(&jobs->blocks, jobs->timers, capacity,
                                                           sizeof(uint32_t));
        jobs->timer_capacity = capacity;
    }
    jobs->timers[jobs->timer_length] = slot->id;
    jobs->timer_length++;
    tb_platform_atomic_u32_store(&jobs->timer_count, (uint32_t)jobs->timer_length);
    tb_jobs_timer_sift_up(jobs, jobs->timer_length - 1);
    *is_first = jobs->timers[0] == slot->id;
    tb_mutex_unlock(&jobs->timer_lock);
    return true;
}

/* Makes ready the jobs whose time has come. A thread that finds another at
 * the heap leaves them to it. */
static void tb_jobs_release_due(tb_jobs *jobs, tb_jobs_worker *worker)
{
    for (;;)
    {
        tb_job_slot *due[TB_JOBS_DUE_BATCH] = {NULL};
        size_t count = 0;
        uint64_t now = 0;

        if (!tb_mutex_try_lock(&jobs->timer_lock))
        {
            return;
        }
        now = tb_platform_clock_nanoseconds();
        while (count < TB_JOBS_DUE_BATCH && jobs->timer_length != 0 &&
               tb_jobs_timer_deadline(jobs, 0) <= now)
        {
            due[count] = tb_jobs_timer_remove_at(jobs, 0);
            count++;
        }
        tb_mutex_unlock(&jobs->timer_lock);
        for (size_t index = 0; index < count; index++)
        {
            tb_jobs_count_down(jobs, worker, due[index], false);
        }
        if (count < TB_JOBS_DUE_BATCH)
        {
            return;
        }
    }
}

/* Ends the wait of every job that waits for its time: the scheduler is
 * being destroyed, and they are to finish as cancelled. */
static void tb_jobs_release_all_timers(tb_jobs *jobs)
{
    for (;;)
    {
        tb_job_slot *taken[TB_JOBS_DUE_BATCH] = {NULL};
        size_t count = 0;

        tb_mutex_lock(&jobs->timer_lock);
        while (count < TB_JOBS_DUE_BATCH && jobs->timer_length != 0)
        {
            taken[count] = tb_jobs_timer_remove_at(jobs, jobs->timer_length - 1);
            tb_jobs_extras(jobs, taken[count]->id)->is_timer_cancelled = true;
            count++;
        }
        tb_mutex_unlock(&jobs->timer_lock);
        for (size_t index = 0; index < count; index++)
        {
            tb_jobs_count_down(jobs, NULL, taken[index], false);
        }
        if (count < TB_JOBS_DUE_BATCH)
        {
            return;
        }
    }
}

/* Takes the job that has `generation` of `slot` out of the heap, if it is
 * there. A slot in the heap is unfinished, so its generation says whose it
 * is. Returns whether it was there; the caller then makes it ready. */
static bool tb_jobs_timer_cancel(tb_jobs *jobs, tb_job_slot *slot, uint32_t generation)
{
    bool was_waiting = false;

    tb_mutex_lock(&jobs->timer_lock);
    if (tb_jobs_extras(jobs, slot->id)->timer_index != 0 &&
        tb_jobs_slot_generation(slot) == generation)
    {
        (void)tb_jobs_timer_remove_at(jobs, tb_jobs_extras(jobs, slot->id)->timer_index - 1);
        tb_jobs_extras(jobs, slot->id)->is_timer_cancelled = true;
        was_waiting = true;
    }
    tb_mutex_unlock(&jobs->timer_lock);
    return was_waiting;
}

/* `time` and `more`, or the largest time when the sum is larger. */
static uint64_t tb_jobs_time_after(uint64_t time, uint64_t more)
{
    if (more > UINT64_MAX - time)
    {
        return UINT64_MAX;
    }
    return time + more;
}

/* Sets the next run of a job that repeats, whose run has just ended.
 * Returns false when it is not to run again. After true the job is another
 * thread's: it may be running already. */
static bool tb_jobs_repeat(tb_jobs *jobs, tb_job_slot *slot)
{
    const uint64_t now = tb_platform_clock_nanoseconds();
    uint64_t next = tb_jobs_time_after(tb_jobs_extras(jobs, slot->id)->deadline,
                                       tb_jobs_extras(jobs, slot->id)->interval);
    bool is_first = false;

    /* A time that was missed is not made up. */
    if (next < now)
    {
        next = now;
    }
    tb_jobs_extras(jobs, slot->id)->deadline = next;
    /* Its time is all it waits for now. */
    tb_platform_atomic_size_store(&slot->pending, 1);
    if (!tb_jobs_timer_add(jobs, slot, &is_first))
    {
        return false;
    }
    if (is_first)
    {
        tb_jobs_wake_one(jobs);
    }
    return true;
}

/* Calls a job's function, as the job that the calling thread is running. A
 * job that waits runs other jobs on top of itself, so the one beneath is
 * put back. */
static void tb_jobs_call(tb_jobs *jobs, tb_job_slot *slot)
{
    tb_job_slot *const outer = tb_jobs_running_slot;
    tb_jobs *const outer_scheduler = tb_jobs_running_scheduler;

    tb_jobs_running_slot = slot;
    tb_jobs_running_scheduler = jobs;
    slot->function(slot->argument);
    tb_jobs_running_slot = outer;
    tb_jobs_running_scheduler = outer_scheduler;
}

/* Runs a job of which more is asked than running it: one whose description
 * asked for something, or that was cancelled before it started. Returns
 * false when the job repeats and is to run again, which leaves it unfinished
 * and another thread's. */
static bool tb_jobs_run_with_extras(tb_jobs *jobs, tb_job_slot *slot)
{
    const bool has_extras = slot->has_extras;
    tb_job_status status = TB_JOB_SUCCEEDED;
    int64_t value = 0;

    if ((has_extras && tb_jobs_extras(jobs, slot->id)->is_timer_cancelled) ||
        tb_jobs_slot_is_cancel_requested(jobs, slot))
    {
        /* Asked to stop before it started: it does not start. */
        status = TB_JOB_CANCELLED;
    }
    else
    {
        tb_jobs_extras(jobs, slot->id)->reported = TB_JOB_UNFINISHED;
        if (slot->function != NULL)
        {
            tb_jobs_call(jobs, slot);
        }
        if (tb_jobs_extras(jobs, slot->id)->reported != TB_JOB_UNFINISHED)
        {
            status = tb_jobs_extras(jobs, slot->id)->reported;
            value = tb_jobs_extras(jobs, slot->id)->reported_value;
        }
        else if (has_extras && tb_jobs_extras(jobs, slot->id)->interval != 0)
        {
            if (tb_jobs_repeat(jobs, slot))
            {
                return false;
            }
            status = TB_JOB_CANCELLED;
        }
    }
    if (status == TB_JOB_FAILED)
    {
        (void)tb_platform_atomic_size_add(&jobs->failed_count, 1);
    }
    else if (status == TB_JOB_CANCELLED)
    {
        (void)tb_platform_atomic_size_add(&jobs->cancelled_count, 1);
    }
    /* Written before the job is finished: whoever waits for it reads it. */
    if (has_extras && tb_jobs_extras(jobs, slot->id)->outcome != NULL)
    {
        tb_jobs_extras(jobs, slot->id)->outcome->value = value;
        tb_jobs_extras(jobs, slot->id)->outcome->status = status;
    }
    return true;
}

static void tb_jobs_run_slot(tb_jobs *jobs, tb_jobs_worker *worker, tb_job_slot *slot)
{
    /* Read before the job runs, for the request to stop that it may hold,
     * and used when the job has finished, to move it on. Only this thread
     * moves it on, and a request that comes meanwhile is for a job that is
     * running, which asks for itself. */
    const uint32_t generation = tb_platform_atomic_u32_load(&slot->generation);
    uint32_t first_edge = 0;
    uint32_t last_edge = 0;
    uint32_t edge_id = 0;

    if ((generation & TB_JOBS_GENERATION_CANCEL) == 0 && !slot->has_extras)
    {
        if (slot->function != NULL)
        {
            tb_jobs_call(jobs, slot);
        }
    }
    else if (!tb_jobs_run_with_extras(jobs, slot))
    {
        return;
    }

    /* Finished. From here a handle to the job is out of date, and under the
     * same lock the list of jobs that wait for it is closed: a job that
     * comes to depend on it now sees the new generation and does not wait. */
    tb_mutex_lock(&slot->lock);
    tb_platform_atomic_u32_store(&slot->generation, (generation + 1) & TB_JOBS_GENERATION_MASK);
    first_edge = slot->first_edge;
    slot->first_edge = 0;
    tb_mutex_unlock(&slot->lock);

    edge_id = first_edge;
    while (edge_id != 0)
    {
        const tb_job_edge *const edge = tb_jobs_edge(jobs, edge_id);

        tb_jobs_count_down(jobs, worker, tb_jobs_slot(jobs, edge->dependent), true);
        last_edge = edge_id;
        edge_id = edge->next;
    }
    tb_jobs_give_back_edges(jobs, first_edge, last_edge);
    tb_jobs_give_back_slot(jobs, worker, slot);
    if (jobs->pending_limit != 0)
    {
        /* Room for another, which a thread that waits to submit is woken
         * for below, with those that wait for a job. */
        (void)tb_platform_atomic_size_subtract(&jobs->bounded_count, 1);
    }

    /* Counted as finished after the jobs that waited for it were made
     * ready and counted, so that the scheduler does not look idle in
     * between. Then whoever sleeps waiting for a job to finish is woken to
     * look at the one it waits for, and whoever waits for all of them is
     * woken when this was the last. */
    tb_jobs_count_finished(jobs, worker);
    if (tb_platform_atomic_size_load(&jobs->job_waiter_count) != 0)
    {
        tb_jobs_wake_all(jobs);
    }
    else if (tb_platform_atomic_size_load(&jobs->all_waiter_count) != 0 && tb_jobs_is_idle(jobs))
    {
        tb_jobs_wake_all(jobs);
    }
}

/* A thread that kept the time is going to do something else. When jobs
 * still wait for their time, a thread that sleeps is woken, and keeps it
 * when it sleeps again. */
static void tb_jobs_pass_on_time(tb_jobs *jobs)
{
    if (tb_platform_atomic_u32_load(&jobs->timer_count) != 0)
    {
        tb_jobs_wake_one(jobs);
    }
}

/* Runs jobs on the calling thread until the reason has ended, and sleeps
 * while there are none. */
static void tb_jobs_work_until(tb_jobs *jobs, tb_jobs_worker *worker, const tb_jobs_reason *reason)
{
    /* Whether this thread kept the time while it slept, and has not slept
     * since. When it then takes a job, or leaves, the time is nobody's, and
     * a thread that sleeps is woken to keep it. */
    bool has_kept_time = false;

    for (;;)
    {
        tb_job_slot *slot = NULL;

        /* A thread that waits for one job looks at it between jobs, which
         * costs one reading. The other reasons cost more to look at, and
         * are looked at when there is nothing to run. */
        if (tb_jobs_reason_is_looked_at_often(reason) && tb_jobs_reason_has_ended(jobs, reason))
        {
            if (has_kept_time)
            {
                tb_jobs_pass_on_time(jobs);
            }
            /* The job that the last one made ready here woke nobody, on the
             * promise that this thread takes it next; it does not. */
            if (worker != NULL &&
                tb_job_deque_count(&worker->queues[TB_JOB_PRIORITY_FOREGROUND]) != 0)
            {
                tb_jobs_wake_one(jobs);
            }
            return;
        }
        /* A worker's next job is most often in its own foreground queue,
         * where taking it touches nothing that is shared. */
        if (worker != NULL)
        {
            slot = (tb_job_slot *)tb_job_deque_pop(&worker->queues[TB_JOB_PRIORITY_FOREGROUND]);
        }
        if (slot == NULL)
        {
            slot = tb_jobs_search(jobs, worker, reason);
        }
        if (slot != NULL)
        {
            if (has_kept_time)
            {
                tb_jobs_pass_on_time(jobs);
                has_kept_time = false;
            }
            tb_jobs_run_slot(jobs, worker, slot);
            continue;
        }
        if (tb_jobs_reason_has_ended(jobs, reason))
        {
            if (has_kept_time)
            {
                tb_jobs_pass_on_time(jobs);
            }
            /* This thread was counted as searching, so a job that became
             * ready meanwhile woke nobody. It is not going to sleep, where
             * it would look once more; it looks now. */
            if (tb_jobs_has_ready_job(jobs))
            {
                tb_jobs_wake_one(jobs);
            }
            return;
        }
        has_kept_time = tb_jobs_sleep(jobs, reason);
    }
}

static void tb_jobs_worker_main(void *argument)
{
    tb_jobs_worker *const worker = (tb_jobs_worker *)argument;
    const tb_jobs_reason reason = {.is_worker = true};

    tb_jobs_this_worker = worker;
    tb_jobs_work_until(worker->jobs, worker, &reason);
    tb_jobs_this_worker = NULL;
}

/* ---------------------------------------------------------------------------
 * The public functions.
 * ------------------------------------------------------------------------- */

/* One worker for each logical processor, less one for the thread that
 * submits and waits, which runs jobs as well. */
static size_t tb_jobs_default_worker_count(void)
{
    tb_system_processors processors = {0};

    tb_system_get_processors(&processors);
    if (processors.logical_count < 2)
    {
        return 1;
    }
    return processors.logical_count - 1;
}

static bool tb_jobs_is_power_of_two(size_t value)
{
    return value != 0 && (value & (value - 1)) == 0;
}

tb_jobs *tb_jobs_create(const tb_jobs_options *options)
{
    tb_jobs *jobs = NULL;
    size_t worker_count = 0;
    size_t queue_capacity = 0;
    size_t queue_count = 0;
    size_t storage_count = 0;

    if (options != NULL)
    {
        worker_count = options->worker_count;
        queue_capacity = options->queue_capacity;
    }
    if (worker_count == 0)
    {
        worker_count = tb_jobs_default_worker_count();
    }
    if (queue_capacity == 0)
    {
        queue_capacity = TB_JOBS_QUEUE_CAPACITY_DEFAULT;
    }
    TB_ASSERT_MSG(tb_jobs_is_power_of_two(queue_capacity), "the queue capacity is a power of two");
    if (!tb_size_multiply(worker_count, TB_JOBS_PRIORITY_COUNT, &queue_count) ||
        !tb_size_multiply(queue_count, queue_capacity, &storage_count))
    {
        tb_jobs_fail("jobs: the queues of the workers are larger than any address space\n");
    }

    const tb_blocks blocks = tb_blocks_make(options != NULL ? options->allocator : NULL);
    jobs = (tb_jobs *)tb_blocks_calloc(&blocks, 1, sizeof(*jobs));
    jobs->blocks = blocks;
    jobs->worker_count = worker_count;
    if (options != NULL)
    {
        jobs->pending_limit = options->pending_limit;
    }
    jobs->workers =
        (tb_jobs_worker *)tb_blocks_calloc(&jobs->blocks, worker_count, sizeof(tb_jobs_worker));
    jobs->queue_storage = (tb_platform_atomic_pointer *)tb_blocks_calloc(
        &jobs->blocks, storage_count, sizeof(tb_platform_atomic_pointer));
    for (size_t index = 0; index < worker_count; index++)
    {
        tb_jobs_worker *const worker = &jobs->workers[index];

        worker->jobs = jobs;
        worker->next_victim = index + 1;
        (void)tb_fmt_buffer(worker->name, sizeof(worker->name), "badger-worker-%zu", index);
        for (size_t priority = 0; priority < TB_JOBS_PRIORITY_COUNT; priority++)
        {
            const size_t queue = index * TB_JOBS_PRIORITY_COUNT + priority;

            tb_job_deque_init(&worker->queues[priority],
                              &jobs->queue_storage[queue * queue_capacity], queue_capacity);
        }
    }
    /* Started last: a worker looks at every other worker's queue. */
    for (size_t index = 0; index < worker_count; index++)
    {
        tb_jobs_worker *const worker = &jobs->workers[index];
        const tb_thread_options thread_options = {.name = worker->name,
                                                  .stack_size = TB_THREAD_STACK_SIZE_DEFAULT};

        tb_thread_create_with_options(&worker->thread, &thread_options, tb_jobs_worker_main,
                                      worker);
    }
    return jobs;
}

void tb_jobs_destroy(tb_jobs *jobs)
{
    if (jobs == NULL)
    {
        return;
    }
    TB_ASSERT_MSG(tb_jobs_worker_here(jobs) == NULL,
                  "a scheduler is not destroyed from one of its own jobs");
    /* From here no job waits for its time: those that do are let go, to
     * finish as cancelled, and a job that repeats is not put back. */
    tb_platform_atomic_u32_store(&jobs->is_draining, 1);
    tb_jobs_release_all_timers(jobs);
    tb_jobs_wait_all(jobs);
    tb_platform_atomic_u32_store(&jobs->is_stopping, 1);
    tb_jobs_wake_all(jobs);
    for (size_t index = 0; index < jobs->worker_count; index++)
    {
        tb_thread_join(&jobs->workers[index].thread);
    }
    for (uint32_t block = 0; block < TB_JOBS_SLOT_BLOCKS_MAX; block++)
    {
        tb_blocks_free(&jobs->blocks, tb_platform_atomic_pointer_load(&jobs->slot_blocks[block]));
    }
    for (uint32_t block = 0; block < TB_JOBS_EDGE_BLOCKS_MAX; block++)
    {
        tb_blocks_free(&jobs->blocks, tb_platform_atomic_pointer_load(&jobs->edge_blocks[block]));
    }
    for (uint32_t block = 0; block < TB_JOBS_SLOT_BLOCKS_MAX; block++)
    {
        tb_blocks_free(&jobs->blocks, tb_platform_atomic_pointer_load(&jobs->extras_blocks[block]));
    }
    tb_blocks_free(&jobs->blocks, jobs->timers);
    tb_blocks_free(&jobs->blocks, jobs->queue_storage);
    tb_blocks_free(&jobs->blocks, jobs->workers);
    /* The scheduler is itself a block of its memory: a copy outlives it. */
    const tb_blocks blocks = jobs->blocks;
    tb_blocks_free(&blocks, jobs);
}

size_t tb_jobs_worker_count(const tb_jobs *jobs)
{
    TB_ASSERT(jobs != NULL);
    return jobs->worker_count;
}

/* Makes `slot` wait for the job that `on` names, unless that job has
 * finished. */
static void tb_jobs_depend(tb_jobs *jobs, tb_job_slot *slot, tb_job on)
{
    tb_job_slot *other = NULL;
    tb_job_edge *edge = NULL;
    uint32_t edge_id = 0;
    bool is_waiting = false;

    if (on.slot == 0)
    {
        return;
    }
    other = tb_jobs_slot(jobs, on.slot);
    /* Most often it has finished already, and nothing is needed. */
    if (tb_jobs_slot_generation(other) != on.generation)
    {
        return;
    }
    edge_id = tb_jobs_take_edge(jobs);
    edge = tb_jobs_edge(jobs, edge_id);
    edge->dependent = slot->id;
    /* Looked at again under the lock that the job finishes under: either
     * it sees this edge when it finishes, or it has finished. */
    tb_mutex_lock(&other->lock);
    if (tb_jobs_slot_generation(other) == on.generation)
    {
        edge->next = other->first_edge;
        other->first_edge = edge_id;
        (void)tb_platform_atomic_size_add(&slot->pending, 1);
        is_waiting = true;
    }
    tb_mutex_unlock(&other->lock);
    if (!is_waiting)
    {
        tb_jobs_give_back_edges(jobs, edge_id, edge_id);
    }
}

/* Whether every dependency of a description names no job or a slot that
 * this scheduler has made. */
static bool tb_jobs_made_every_dependency(tb_jobs *jobs, const tb_job_description *description)
{
    for (size_t index = 0; index < description->dependency_count; index++)
    {
        const uint32_t id = description->dependencies[index].slot;

        if (id != 0 && !tb_jobs_has_slot(jobs, id))
        {
            return false;
        }
    }
    return true;
}

/* The contract of a description. Checked before anything is taken, so that
 * a refused job leaves no trace. */
static void tb_jobs_check_description(tb_jobs *jobs, const tb_job_description *description)
{
    TB_ASSERT(jobs != NULL);
    TB_ASSERT(description != NULL);
    TB_ASSERT_MSG(tb_jobs_is_priority(description->priority),
                  "the priority is one of tb_job_priority");
    TB_ASSERT_MSG(description->dependency_count == 0 || description->dependencies != NULL,
                  "dependencies are given when they are counted");
    TB_ASSERT_MSG(tb_jobs_made_every_dependency(jobs, description),
                  "every dependency comes from this scheduler");
}

/* Counts one more unfinished job against the bound, when there is one.
 * Returns false when the scheduler is full. */
static bool tb_jobs_reserve(tb_jobs *jobs)
{
    size_t count = 0;

    if (jobs->pending_limit == 0)
    {
        return true;
    }
    count = tb_platform_atomic_size_load(&jobs->bounded_count);
    while (count < jobs->pending_limit)
    {
        /* On failure `count` is what another thread made it. */
        if (tb_platform_atomic_size_compare_exchange(&jobs->bounded_count, &count, count + 1))
        {
            return true;
        }
    }
    return false;
}

/* Whether a description asks for more than running its job once, now. */
static bool tb_jobs_description_has_extras(const tb_job_description *description)
{
    return description->delay_nanoseconds != 0 || description->interval_nanoseconds != 0 ||
           description->outcome != NULL || description->cancel_request != NULL;
}

/* Fills in what a job with extras asks for, and puts it in the heap when it
 * is to wait for its time. Returns whether a sleeping thread must hear of
 * it, once the job has been submitted. */
static bool tb_jobs_set_extras(tb_jobs *jobs, tb_job_slot *slot,
                               const tb_job_description *description)
{
    bool is_first = false;

    tb_jobs_extras(jobs, slot->id)->cancel_request = description->cancel_request;
    tb_jobs_extras(jobs, slot->id)->outcome = description->outcome;
    tb_jobs_extras(jobs, slot->id)->interval = description->interval_nanoseconds;
    tb_jobs_extras(jobs, slot->id)->timer_index = 0;
    tb_jobs_extras(jobs, slot->id)->is_timer_cancelled = false;
    tb_jobs_extras(jobs, slot->id)->deadline = 0;
    if (tb_jobs_extras(jobs, slot->id)->outcome != NULL)
    {
        *tb_jobs_extras(jobs, slot->id)->outcome = TB_LITERAL(tb_job_outcome) TB_ZERO;
    }
    if (description->delay_nanoseconds == 0 && description->interval_nanoseconds == 0)
    {
        return false;
    }
    tb_jobs_extras(jobs, slot->id)->deadline =
        tb_jobs_time_after(tb_platform_clock_nanoseconds(), description->delay_nanoseconds);
    if (description->delay_nanoseconds == 0)
    {
        /* A job that repeats from now: its first run is due. */
        return false;
    }
    /* Its time is one more thing that the job waits for. */
    (void)tb_platform_atomic_size_add(&slot->pending, 1);
    if (!tb_jobs_timer_add(jobs, slot, &is_first))
    {
        /* It is not to wait: it runs at its turn, and ends as cancelled. */
        tb_jobs_extras(jobs, slot->id)->is_timer_cancelled = true;
        (void)tb_platform_atomic_size_subtract(&slot->pending, 1);
        return false;
    }
    return is_first;
}

/* Submits a job that has been checked and counted against the bound. */
static tb_job tb_jobs_submit_counted(tb_jobs *jobs, const tb_job_description *description)
{
    tb_jobs_worker *const worker = tb_jobs_worker_here(jobs);
    tb_job_slot *const slot = tb_jobs_take_slot(jobs, worker);
    tb_job job = {0};
    bool is_first_timer = false;

    slot->function = description->function;
    slot->argument = description->argument;
    slot->priority = (uint8_t)description->priority;
    job.slot = slot->id;
    job.generation = tb_jobs_slot_generation(slot);
    /* One more than its dependencies, so that it cannot become ready while
     * they are still being counted. */
    tb_platform_atomic_size_store(&slot->pending, 1);
    slot->has_extras = tb_jobs_description_has_extras(description);
    if (slot->has_extras)
    {
        is_first_timer = tb_jobs_set_extras(jobs, slot, description);
    }
    tb_jobs_count_submitted(jobs, worker);
    for (size_t index = 0; index < description->dependency_count; index++)
    {
        tb_jobs_depend(jobs, slot, description->dependencies[index]);
    }
    /* From here the job may run, finish, and give its slot to another. */
    tb_jobs_count_down(jobs, worker, slot, false);
    if (is_first_timer)
    {
        /* The thread that keeps the time has a sooner one to keep. */
        tb_jobs_wake_one(jobs);
    }
    return job;
}

tb_job tb_jobs_submit(tb_jobs *jobs, const tb_job_description *description)
{
    const tb_jobs_reason reason = {.is_for_room = true};

    tb_jobs_check_description(jobs, description);
    while (!tb_jobs_reserve(jobs))
    {
        tb_jobs_work_until(jobs, tb_jobs_worker_here(jobs), &reason);
    }
    return tb_jobs_submit_counted(jobs, description);
}

tb_jobs_result tb_jobs_try_submit(tb_jobs *jobs, const tb_job_description *description, tb_job *job)
{
    tb_jobs_check_description(jobs, description);
    TB_ASSERT(job != NULL);
    *job = TB_LITERAL(tb_job){0};
    if (!tb_jobs_reserve(jobs))
    {
        return TB_JOBS_FULL;
    }
    *job = tb_jobs_submit_counted(jobs, description);
    return TB_JOBS_OK;
}

tb_job tb_jobs_run(tb_jobs *jobs, tb_job_function *function, void *argument)
{
    const tb_job_description description = {.function = function, .argument = argument};

    TB_ASSERT(function != NULL);
    return tb_jobs_submit(jobs, &description);
}

bool tb_jobs_is_finished(tb_jobs *jobs, tb_job job)
{
    TB_ASSERT(jobs != NULL);
    if (job.slot == 0)
    {
        return true;
    }
    TB_ASSERT_MSG(tb_jobs_has_slot(jobs, job.slot), "the job comes from this scheduler");
    return tb_jobs_slot_generation(tb_jobs_slot(jobs, job.slot)) != job.generation;
}

void tb_jobs_wait(tb_jobs *jobs, tb_job job)
{
    tb_jobs_reason reason = {0};

    TB_ASSERT(jobs != NULL);
    if (job.slot == 0)
    {
        return;
    }
    TB_ASSERT_MSG(tb_jobs_has_slot(jobs, job.slot), "the job comes from this scheduler");
    reason.slot = tb_jobs_slot(jobs, job.slot);
    reason.generation = job.generation;
    tb_jobs_work_until(jobs, tb_jobs_worker_here(jobs), &reason);
}

bool tb_jobs_wait_for(tb_jobs *jobs, tb_job job, uint64_t nanoseconds)
{
    tb_jobs_reason reason = {.has_deadline = true};

    TB_ASSERT(jobs != NULL);
    if (job.slot == 0)
    {
        return true;
    }
    TB_ASSERT_MSG(tb_jobs_has_slot(jobs, job.slot), "the job comes from this scheduler");
    reason.slot = tb_jobs_slot(jobs, job.slot);
    reason.generation = job.generation;
    reason.deadline = tb_jobs_time_after(tb_platform_clock_nanoseconds(), nanoseconds);
    tb_jobs_work_until(jobs, tb_jobs_worker_here(jobs), &reason);
    return tb_jobs_is_finished(jobs, job);
}

void tb_jobs_wait_all(tb_jobs *jobs)
{
    const tb_jobs_reason reason = {.is_for_all = true};

    TB_ASSERT(jobs != NULL);
    tb_jobs_work_until(jobs, tb_jobs_worker_here(jobs), &reason);
}

bool tb_jobs_wait_all_for(tb_jobs *jobs, uint64_t nanoseconds)
{
    tb_jobs_reason reason = {.is_for_all = true, .has_deadline = true};

    TB_ASSERT(jobs != NULL);
    reason.deadline = tb_jobs_time_after(tb_platform_clock_nanoseconds(), nanoseconds);
    tb_jobs_work_until(jobs, tb_jobs_worker_here(jobs), &reason);
    return tb_jobs_is_idle(jobs);
}

/* ---------------------------------------------------------------------------
 * Cancelling, and what a job came to.
 * ------------------------------------------------------------------------- */

bool tb_jobs_cancel(tb_jobs *jobs, tb_job job)
{
    tb_job_slot *slot = NULL;
    uint32_t generation = 0;
    bool is_unfinished = false;

    TB_ASSERT(jobs != NULL);
    if (job.slot == 0)
    {
        return false;
    }
    TB_ASSERT_MSG(tb_jobs_has_slot(jobs, job.slot), "the job comes from this scheduler");
    slot = tb_jobs_slot(jobs, job.slot);
    /* Under the lock that the job finishes under: the request is given to
     * the job the handle names, or to none. */
    tb_mutex_lock(&slot->lock);
    generation = tb_platform_atomic_u32_load(&slot->generation);
    is_unfinished = (generation & TB_JOBS_GENERATION_MASK) == job.generation;
    if (is_unfinished)
    {
        tb_platform_atomic_u32_store(&slot->generation, generation | TB_JOBS_GENERATION_CANCEL);
    }
    tb_mutex_unlock(&slot->lock);
    if (!is_unfinished)
    {
        return false;
    }
    /* A job that waits for its time stops waiting, and ends at its turn. */
    if (tb_jobs_timer_cancel(jobs, slot, job.generation))
    {
        tb_jobs_count_down(jobs, tb_jobs_worker_here(jobs), slot, false);
    }
    return true;
}

bool tb_job_is_cancel_requested(void)
{
    const tb_job_slot *const slot = tb_jobs_running_slot;
    tb_jobs *const jobs = tb_jobs_running_scheduler;

    if (slot == NULL)
    {
        return false;
    }
    return tb_jobs_slot_is_cancel_requested(jobs, slot) ||
           tb_platform_atomic_u32_load(&jobs->is_draining) != 0;
}

void tb_job_report(tb_job_status status, int64_t value)
{
    tb_job_slot *const slot = tb_jobs_running_slot;
    tb_jobs *const jobs = tb_jobs_running_scheduler;

    TB_ASSERT_MSG(slot != NULL, "a job reports from inside its function");
    TB_ASSERT_MSG(status == TB_JOB_SUCCEEDED || status == TB_JOB_FAILED ||
                      status == TB_JOB_CANCELLED,
                  "a job reports that it succeeded, failed or was cancelled");
    if (slot->has_extras)
    {
        /* Looked at when the function has returned. */
        tb_jobs_extras(jobs, slot->id)->reported = status;
        tb_jobs_extras(jobs, slot->id)->reported_value = value;
        return;
    }
    /* A job of which nothing was asked has nobody to tell. Its failure is
     * still counted. */
    if (status == TB_JOB_FAILED)
    {
        (void)tb_platform_atomic_size_add(&jobs->failed_count, 1);
    }
    else if (status == TB_JOB_CANCELLED)
    {
        (void)tb_platform_atomic_size_add(&jobs->cancelled_count, 1);
    }
}

void tb_jobs_get_counts(const tb_jobs *jobs, tb_jobs_counts *counts)
{
    size_t finished = 0;
    size_t submitted = 0;

    TB_ASSERT(jobs != NULL);
    TB_ASSERT(counts != NULL);
    /* In the order of tb_jobs_is_idle(): what had finished is read first,
     * so that it is never more than what had been submitted. */
    finished = tb_platform_atomic_size_load(&jobs->other_finished_count);
    for (size_t index = 0; index < jobs->worker_count; index++)
    {
        finished += tb_platform_atomic_size_load(&jobs->workers[index].finished_count);
    }
    submitted = tb_platform_atomic_size_load(&jobs->other_submitted_count);
    for (size_t index = 0; index < jobs->worker_count; index++)
    {
        submitted += tb_platform_atomic_size_load(&jobs->workers[index].submitted_count);
    }
    *counts = TB_LITERAL(tb_jobs_counts){0};
    counts->unfinished = submitted - finished;
    if (jobs->pending_limit != 0)
    {
        /* A scheduler with a bound keeps the count itself, as one number,
         * which is never above the bound. */
        counts->unfinished = tb_platform_atomic_size_load(&jobs->bounded_count);
    }
    counts->timed = tb_platform_atomic_u32_load(&jobs->timer_count);
    counts->failed = tb_platform_atomic_size_load(&jobs->failed_count);
    counts->cancelled = tb_platform_atomic_size_load(&jobs->cancelled_count);
}

const char *tb_jobs_result_name(tb_jobs_result result)
{
    switch (result)
    {
    case TB_JOBS_OK:
        return "ok";
    case TB_JOBS_FULL:
        return "full";
    }
    return "unknown result";
}

const char *tb_job_status_name(tb_job_status status)
{
    switch (status)
    {
    case TB_JOB_UNFINISHED:
        return "unfinished";
    case TB_JOB_SUCCEEDED:
        return "succeeded";
    case TB_JOB_FAILED:
        return "failed";
    case TB_JOB_CANCELLED:
        return "cancelled";
    }
    return "unknown status";
}

/* ---------------------------------------------------------------------------
 * Loops.
 *
 * A loop is its iterations and a count of how many have been handed out.
 * Every thread that takes part claims the next range by moving the count
 * on, runs it, and comes back for another, until none is left. The calling
 * thread takes part, and so does a job for each worker; a job that starts
 * after the last range has been claimed finds nothing and ends.
 * ------------------------------------------------------------------------- */

/* Ranges for each thread when the caller leaves the grain to the scheduler:
 * enough that a thread which gets slow iterations is not left with a large
 * share, and few enough that claiming them costs little. */
#define TB_JOBS_RANGES_PER_THREAD ((size_t)4)

/* Most jobs that take part in one loop, beside the calling thread. */
#define TB_JOBS_LOOP_HELPERS_MAX ((size_t)64)

typedef struct tb_jobs_loop
{
    tb_job_range_function *function;
    void *argument;
    size_t count; /* Iterations in the loop. */
    size_t grain; /* Most iterations in a range; at least 1. */
    /* Iterations handed out so far; never more than `count`. */
    tb_platform_atomic_size claimed;
} tb_jobs_loop;

/* Runs ranges of a loop until none is left. Also the function of the jobs
 * that take part. */
static void tb_jobs_run_ranges(void *argument)
{
    tb_jobs_loop *const loop = (tb_jobs_loop *)argument;
    size_t first = tb_platform_atomic_size_load(&loop->claimed);

    while (first < loop->count)
    {
        size_t length = loop->count - first;

        if (length > loop->grain)
        {
            length = loop->grain;
        }
        /* On failure `first` is what another thread moved the count to. */
        if (tb_platform_atomic_size_compare_exchange(&loop->claimed, &first, first + length))
        {
            loop->function(loop->argument, first, length);
            first = tb_platform_atomic_size_load(&loop->claimed);
        }
    }
}

/* `dividend` divided by `divisor`, which is not zero, rounded up. */
static size_t tb_jobs_divide_rounding_up(size_t dividend, size_t divisor)
{
    size_t quotient = dividend / divisor;

    if (dividend % divisor != 0)
    {
        quotient++;
    }
    return quotient;
}

/* The grain of a loop whose caller left it to the scheduler. */
static size_t tb_jobs_choose_grain(const tb_jobs *jobs, size_t count)
{
    /* The workers and the calling thread. A count of threads that makes
     * the product overflow is larger than any count of iterations. */
    size_t range_count = 0;

    if (!tb_size_multiply(jobs->worker_count + 1, TB_JOBS_RANGES_PER_THREAD, &range_count) ||
        range_count >= count)
    {
        return 1;
    }
    /* Rounded up, so that there are no more ranges than were aimed at. */
    return tb_jobs_divide_rounding_up(count, range_count);
}

void tb_jobs_for(tb_jobs *jobs, size_t count, size_t grain, tb_job_range_function *function,
                 void *argument)
{
    tb_jobs_loop loop = {.function = function, .argument = argument, .count = count};
    tb_job helpers[TB_JOBS_LOOP_HELPERS_MAX] = TB_ZERO;
    size_t helper_count = 0;
    size_t range_count = 0;

    TB_ASSERT(jobs != NULL);
    TB_ASSERT(function != NULL);
    if (count == 0)
    {
        return;
    }
    loop.grain = grain;
    if (grain == 0)
    {
        loop.grain = tb_jobs_choose_grain(jobs, count);
    }
    /* A job for each worker, and no more jobs than there are ranges beyond
     * the one that the calling thread starts with. */
    range_count = tb_jobs_divide_rounding_up(count, loop.grain);
    helper_count = jobs->worker_count;
    if (helper_count > TB_JOBS_LOOP_HELPERS_MAX)
    {
        helper_count = TB_JOBS_LOOP_HELPERS_MAX;
    }
    if (helper_count > range_count - 1)
    {
        helper_count = range_count - 1;
    }
    for (size_t index = 0; index < helper_count; index++)
    {
        const tb_job_description helper = {.function = tb_jobs_run_ranges, .argument = &loop};

        /* A scheduler that is full gives the loop fewer threads. */
        if (tb_jobs_try_submit(jobs, &helper, &helpers[index]) != TB_JOBS_OK)
        {
            helper_count = index;
            break;
        }
    }
    tb_jobs_run_ranges(&loop);
    /* Every range has been claimed, and the jobs that claimed some may
     * still be running them. `loop` is on this stack until they are done. */
    for (size_t index = 0; index < helper_count; index++)
    {
        tb_jobs_wait(jobs, helpers[index]);
    }
}
