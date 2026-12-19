/* Saved games as documents: the productivity layer over the save store and
 * the data model, written with their public functions alone. A save is a
 * document of one registered format, so loading migrates it; an autosave
 * rotates through a few slots; and a write runs on a worker, in the order
 * the writes were begun, behind a lock that keeps the store one thread's at
 * a time. */
#include "badger/save.h"

#include "badger/assert.h"
#include "badger/fmt.h"
#include "badger/jobs.h"
#include "badger/memory.h"
#include "badger/platform.h"
#include "badger/str.h"
#include "badger/stream.h"
#include "badger/thread.h"

#include <string.h>

#define TB_SAVE_DEFAULT_AUTOSAVES ((size_t)3)
#define TB_SAVE_MOST_AUTOSAVES ((size_t)99)
#define TB_SAVE_AUTOSAVE_UNKNOWN SIZE_MAX

/* A write that was begun: what to write, kept until it is polled. */
typedef struct tb_save_operation
{
    tb_save_games *games;
    uint32_t serial; /* Which write has it; 0 when it is free. */
    tb_job job;
    char slot[TB_SAVE_SLOT_CAPACITY];
    char *description;
    void *thumbnail;
    size_t thumbnail_bytes;
    tb_stream text; /* The document, as its file's text. */
    /* The worker's: the result is written before `done` is. */
    tb_save_result result;
    tb_platform_atomic_u32 done;
} tb_save_operation;

struct tb_save_games
{
    tb_save_store *store;
    const tb_data_registry *registry;
    char *format;
    uint32_t version;
    size_t autosave_count;
    size_t next_autosave; /* The rotation's next slot, from 0; unknown until looked for. */
    struct tb_jobs *jobs;
    tb_mutex lock; /* The store's, between the owner's thread and a worker. */
    tb_save_operation **operations;
    size_t operation_count;
    uint32_t serial;
    tb_job last_job; /* The write begun last: the next waits for it. */
};

/* ---------------------------------------------------------------------------
 * Opening and closing.
 * ------------------------------------------------------------------------- */

tb_save_result tb_save_games_open(const tb_save_games_options *options, tb_save_games **games)
{
    tb_data_document *probe = NULL;
    tb_save_store *store = NULL;

    TB_ASSERT(options != NULL);
    TB_ASSERT(games != NULL);
    *games = NULL;
    if (options->registry == NULL || options->format == NULL ||
        options->autosave_count > TB_SAVE_MOST_AUTOSAVES)
    {
        return TB_SAVE_INVALID;
    }
    /* A new document of the format says that it is registered, and its version. */
    if (tb_data_document_create(options->registry, options->format, &probe) != TB_DATA_OK)
    {
        return TB_SAVE_INVALID;
    }
    const int64_t version = tb_data_document_file_version(probe);
    tb_data_document_destroy(probe);
    if (version < 1 || version > (int64_t)UINT32_MAX)
    {
        return TB_SAVE_INVALID;
    }
    tb_save_store_options store_options = options->store;
    store_options.version = (uint32_t)version;
    const tb_save_result result = tb_save_store_open(&store_options, &store);
    if (result != TB_SAVE_OK)
    {
        return result;
    }
    tb_save_games *const opened = tb_calloc(1, sizeof(*opened));
    opened->store = store;
    opened->registry = options->registry;
    opened->format = tb_str_dup(NULL, options->format);
    opened->version = (uint32_t)version;
    opened->autosave_count =
        options->autosave_count != 0 ? options->autosave_count : TB_SAVE_DEFAULT_AUTOSAVES;
    opened->next_autosave = TB_SAVE_AUTOSAVE_UNKNOWN;
    opened->jobs = options->jobs;
    *games = opened;
    return TB_SAVE_OK;
}

static void tb_save_operation_release(tb_save_operation *operation)
{
    tb_str_free(NULL, operation->description);
    tb_free(operation->thumbnail);
    (void)tb_stream_close(&operation->text);
    operation->description = NULL;
    operation->thumbnail = NULL;
    operation->thumbnail_bytes = 0;
    operation->serial = 0;
}

void tb_save_games_close(tb_save_games *games)
{
    if (games == NULL)
    {
        return;
    }
    for (size_t index = 0; index < games->operation_count; index++)
    {
        tb_save_operation *const operation = games->operations[index];
        if (operation->serial != 0)
        {
            if (games->jobs != NULL)
            {
                tb_jobs_wait(games->jobs, operation->job);
            }
            tb_save_operation_release(operation);
        }
        tb_free(operation);
    }
    tb_free(games->operations);
    tb_save_store_close(games->store);
    tb_str_free(NULL, games->format);
    tb_free(games);
}

tb_save_store *tb_save_games_store(tb_save_games *games)
{
    TB_ASSERT(games != NULL);
    return games->store;
}

/* ---------------------------------------------------------------------------
 * Saving.
 * ------------------------------------------------------------------------- */

/* Write a document as its file's text into a buffer stream the caller closes. */
static tb_save_result tb_save_games_text(const tb_save_games *games,
                                         const tb_data_document *document, tb_stream *text)
{
    TB_ASSERT(document != NULL);
    if (!tb_str_equal(tb_data_document_format(document), games->format))
    {
        return TB_SAVE_INVALID;
    }
    tb_stream_open_buffer(NULL, text);
    if (tb_data_save(document, text) != TB_DATA_OK)
    {
        (void)tb_stream_close(text);
        return TB_SAVE_REFUSED;
    }
    return TB_SAVE_OK;
}

static tb_save_result tb_save_games_write(tb_save_games *games, const char *slot,
                                          const tb_stream *text, const tb_save_note *note,
                                          tb_save_info *info)
{
    size_t length = 0;
    const unsigned char *const body = tb_stream_buffer_bytes(text, &length);
    const tb_save_record record = {
        .description = note != NULL ? note->description : NULL,
        .version = games->version,
        .thumbnail = note != NULL ? note->thumbnail : NULL,
        .thumbnail_bytes = note != NULL && note->thumbnail != NULL ? note->thumbnail_bytes : 0,
        .body = body,
        .body_bytes = length};

    tb_mutex_lock(&games->lock);
    const tb_save_result result = tb_save_write(games->store, slot, &record, info);
    tb_mutex_unlock(&games->lock);
    return result;
}

tb_save_result tb_save_games_save(tb_save_games *games, const char *slot,
                                  const tb_data_document *document, const tb_save_note *note)
{
    tb_stream text = {0};

    TB_ASSERT(games != NULL);
    if (!tb_save_slot_valid(slot))
    {
        return TB_SAVE_INVALID;
    }
    tb_save_result result = tb_save_games_text(games, document, &text);
    if (result != TB_SAVE_OK)
    {
        return result;
    }
    result = tb_save_games_write(games, slot, &text, note, NULL);
    (void)tb_stream_close(&text);
    return result;
}

/* ---------------------------------------------------------------------------
 * The autosave rotation.
 * ------------------------------------------------------------------------- */

static void tb_save_autosave_name(size_t index, char *slot)
{
    (void)tb_fmt_buffer(slot, TB_SAVE_SLOT_CAPACITY, "autosave-%zu", index + 1);
}

/* The slot the next autosave goes to: the first that is empty, or the one
 * that holds the oldest save. Found in the store once; from then on the
 * rotation goes round, which also holds while writes are under way. */
static size_t tb_save_next_autosave(tb_save_games *games)
{
    uint64_t oldest = UINT64_MAX;
    size_t chosen = 0;

    if (games->next_autosave != TB_SAVE_AUTOSAVE_UNKNOWN)
    {
        return games->next_autosave;
    }
    tb_mutex_lock(&games->lock);
    for (size_t index = 0; index < games->autosave_count; index++)
    {
        char slot[TB_SAVE_SLOT_CAPACITY] = {0};
        tb_save_info info = {0};
        tb_save_autosave_name(index, slot);
        const tb_save_result result = tb_save_query(games->store, slot, &info);
        /* A slot that cannot be read holds nothing worth keeping. */
        const uint64_t sequence =
            result == TB_SAVE_OK || result == TB_SAVE_NEWER ? info.sequence : 0;
        if (sequence < oldest)
        {
            oldest = sequence;
            chosen = index;
        }
        if (sequence == 0)
        {
            break;
        }
    }
    tb_mutex_unlock(&games->lock);
    return chosen;
}

tb_save_result tb_save_games_autosave(tb_save_games *games, const tb_data_document *document,
                                      const tb_save_note *note, tb_save_info *info)
{
    char slot[TB_SAVE_SLOT_CAPACITY] = {0};
    tb_stream text = {0};

    TB_ASSERT(games != NULL);
    tb_save_result result = tb_save_games_text(games, document, &text);
    if (result != TB_SAVE_OK)
    {
        return result;
    }
    const size_t index = tb_save_next_autosave(games);
    tb_save_autosave_name(index, slot);
    result = tb_save_games_write(games, slot, &text, note, info);
    (void)tb_stream_close(&text);
    if (result == TB_SAVE_OK)
    {
        /* A write that failed leaves the rotation where it was. */
        games->next_autosave = (index + 1) % games->autosave_count;
    }
    return result;
}

tb_save_result tb_save_games_continue(tb_save_games *games, tb_save_info *info)
{
    tb_save_result result = TB_SAVE_NOT_FOUND;

    TB_ASSERT(games != NULL);
    TB_ASSERT(info != NULL);
    tb_mutex_lock(&games->lock);
    const size_t count = tb_save_list(games->store, NULL, 0);
    tb_save_info *const infos = count > 0 ? tb_calloc(count, sizeof(*infos)) : NULL;
    const size_t listed = count > 0 ? tb_save_list(games->store, infos, count) : 0;
    tb_mutex_unlock(&games->lock);
    /* The list is the newest first: the first that can be read is it. */
    for (size_t index = 0; index < listed && index < count; index++)
    {
        if (infos[index].state == TB_SAVE_OK)
        {
            *info = infos[index];
            result = TB_SAVE_OK;
            break;
        }
    }
    tb_free(infos);
    return result;
}

/* ---------------------------------------------------------------------------
 * Loading.
 * ------------------------------------------------------------------------- */

tb_save_result tb_save_games_load(tb_save_games *games, const char *slot,
                                  tb_data_document **document, tb_save_info *info,
                                  tb_data_diagnostics *diagnostics)
{
    tb_save_data data = {0};

    TB_ASSERT(games != NULL);
    TB_ASSERT(document != NULL);
    *document = NULL;
    tb_mutex_lock(&games->lock);
    tb_save_result result = tb_save_read(games->store, slot, &data);
    tb_mutex_unlock(&games->lock);
    if (info != NULL && (result == TB_SAVE_OK || result == TB_SAVE_NEWER))
    {
        *info = data.info;
        info->state = result;
    }
    if (result != TB_SAVE_OK)
    {
        tb_save_data_free(&data);
        return result;
    }
    const tb_data_load_options options = {.file_name = slot, .format = games->format};
    if (tb_data_load(games->registry, data.body, data.info.body_bytes, &options, document,
                     diagnostics) != TB_DATA_OK)
    {
        *document = NULL;
        result = TB_SAVE_REFUSED;
        if (info != NULL)
        {
            info->state = TB_SAVE_REFUSED;
        }
    }
    tb_save_data_free(&data);
    return result;
}

tb_save_result tb_save_games_save_struct(tb_save_games *games, const char *slot,
                                         const tb_data_member *members, size_t count,
                                         const void *object, const tb_save_note *note)
{
    tb_data_document *document = NULL;

    TB_ASSERT(games != NULL);
    if (tb_data_document_create(games->registry, games->format, &document) != TB_DATA_OK)
    {
        return TB_SAVE_INVALID;
    }
    tb_save_result result = TB_SAVE_REFUSED;
    if (tb_data_struct_to_node(members, count, object, tb_data_root(document), NULL) == TB_DATA_OK)
    {
        result = tb_save_games_save(games, slot, document, note);
    }
    tb_data_document_destroy(document);
    return result;
}

tb_save_result tb_save_games_load_struct(tb_save_games *games, const char *slot,
                                         const tb_data_member *members, size_t count, void *object,
                                         tb_save_info *info, tb_data_diagnostics *diagnostics)
{
    tb_data_document *document = NULL;
    tb_data_struct_error error = {0};

    tb_save_result result = tb_save_games_load(games, slot, &document, info, diagnostics);
    if (result != TB_SAVE_OK)
    {
        return result;
    }
    if (tb_data_struct_from_node(members, count, object, tb_data_root(document), &error) !=
        TB_DATA_OK)
    {
        /* The document is whole, and the structure cannot hold it. */
        tb_data_diagnostics_add(diagnostics, TB_DATA_ERROR, slot, error.reason, error.member);
        result = TB_SAVE_REFUSED;
        if (info != NULL)
        {
            info->state = TB_SAVE_REFUSED;
        }
    }
    tb_data_document_destroy(document);
    return result;
}

/* ---------------------------------------------------------------------------
 * Writes on a worker.
 * ------------------------------------------------------------------------- */

static void tb_save_operation_run(void *argument)
{
    tb_save_operation *const operation = argument;
    const tb_save_note note = {.description = operation->description,
                               .thumbnail = operation->thumbnail,
                               .thumbnail_bytes = operation->thumbnail_bytes};

    operation->result =
        tb_save_games_write(operation->games, operation->slot, &operation->text, &note, NULL);
    tb_platform_atomic_u32_store(&operation->done, 1u);
}

/* An operation that no write has, made when there is none. */
static tb_save_operation *tb_save_games_operation(tb_save_games *games, uint32_t *index)
{
    for (size_t at = 0; at < games->operation_count; at++)
    {
        if (games->operations[at]->serial == 0)
        {
            *index = (uint32_t)at;
            return games->operations[at];
        }
    }
    games->operations =
        tb_realloc_array(games->operations, games->operation_count + 1, sizeof(*games->operations));
    tb_save_operation *const operation = tb_calloc(1, sizeof(*operation));
    operation->games = games;
    games->operations[games->operation_count] = operation;
    *index = (uint32_t)games->operation_count;
    games->operation_count++;
    return operation;
}

tb_save_result tb_save_games_begin_save(tb_save_games *games, const char *slot,
                                        const tb_data_document *document, const tb_save_note *note,
                                        tb_save_ticket *ticket)
{
    char autosave[TB_SAVE_SLOT_CAPACITY] = {0};
    tb_stream text = {0};
    uint32_t index = 0;

    TB_ASSERT(games != NULL);
    TB_ASSERT(ticket != NULL);
    *ticket = (tb_save_ticket){0};
    if (slot != NULL && !tb_save_slot_valid(slot))
    {
        return TB_SAVE_INVALID;
    }
    if (note != NULL &&
        ((note->description != NULL &&
          tb_str_length(note->description) >= TB_SAVE_DESCRIPTION_CAPACITY) ||
         (note->thumbnail != NULL && note->thumbnail_bytes > TB_SAVE_MOST_THUMBNAIL_BYTES)))
    {
        return TB_SAVE_TOO_LARGE;
    }
    const tb_save_result result = tb_save_games_text(games, document, &text);
    if (result != TB_SAVE_OK)
    {
        return result;
    }
    if (slot == NULL)
    {
        const size_t next = tb_save_next_autosave(games);
        tb_save_autosave_name(next, autosave);
        games->next_autosave = (next + 1) % games->autosave_count;
        slot = autosave;
    }
    tb_save_operation *const operation = tb_save_games_operation(games, &index);
    games->serial = games->serial == UINT32_MAX ? 1 : games->serial + 1;
    operation->serial = games->serial;
    operation->text = text;
    operation->result = TB_SAVE_OK;
    tb_platform_atomic_u32_store(&operation->done, 0u);
    memcpy(operation->slot, slot, tb_str_length(slot) + 1);
    if (note != NULL && note->description != NULL)
    {
        operation->description = tb_str_dup(NULL, note->description);
    }
    if (note != NULL && note->thumbnail != NULL && note->thumbnail_bytes > 0)
    {
        operation->thumbnail = tb_malloc(note->thumbnail_bytes);
        memcpy(operation->thumbnail, note->thumbnail, note->thumbnail_bytes);
        operation->thumbnail_bytes = note->thumbnail_bytes;
    }
    *ticket = (tb_save_ticket){.slot = index + 1, .serial = operation->serial};
    if (games->jobs == NULL)
    {
        tb_save_operation_run(operation);
        return TB_SAVE_OK;
    }
    /* After the write begun before it, so that two saves of one slot land
     * in the order they were asked for. */
    operation->job =
        tb_jobs_submit(games->jobs, &(tb_job_description){.function = tb_save_operation_run,
                                                          .argument = operation,
                                                          .priority = TB_JOB_PRIORITY_BACKGROUND,
                                                          .dependencies = &games->last_job,
                                                          .dependency_count = 1});
    games->last_job = operation->job;
    return TB_SAVE_OK;
}

bool tb_save_games_poll(tb_save_games *games, tb_save_ticket ticket, tb_save_result *result)
{
    TB_ASSERT(games != NULL);
    TB_ASSERT(result != NULL);
    if (ticket.serial == 0 || ticket.slot == 0 || ticket.slot > games->operation_count ||
        games->operations[ticket.slot - 1]->serial != ticket.serial)
    {
        *result = TB_SAVE_INVALID;
        return true;
    }
    tb_save_operation *const operation = games->operations[ticket.slot - 1];
    if (tb_platform_atomic_u32_load(&operation->done) == 0u)
    {
        return false;
    }
    /* The worker's function may still be returning; the scheduler says
     * when it has, and until then the operation is not given to another. */
    if (games->jobs != NULL && !tb_jobs_is_finished(games->jobs, operation->job))
    {
        return false;
    }
    *result = operation->result;
    tb_save_operation_release(operation);
    return true;
}
