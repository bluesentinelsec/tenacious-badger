/* A history of actions to take back and to make again: steps of one or
 * more actions, a place among them up to which they are done, groups,
 * merges, a saved mark, and a limit. See badger/history.h. */
#include "badger/history.h"

#include "badger/assert.h"
#include "badger/memory.h"
#include "badger/str.h"

#include <string.h>

/* An action as the history keeps it: its bytes are its own copy. */
typedef struct tb_history_entry
{
    void *data;
    size_t size;
    tb_history_function *undo;
    tb_history_function *redo;
    tb_history_function *release;
    uintptr_t merge;
    tb_history_merge *merge_into;
} tb_history_entry;

/* What is taken back at once: an action, or a group's. */
typedef struct tb_history_step
{
    char *name; /* owned; NULL for none */
    tb_history_entry *entries;
    size_t count;
    size_t capacity;
    bool sealed; /* no later action merges into it */
} tb_history_step;

/* The saved mark of a history whose saved state can no longer be reached. */
#define TB_HISTORY_NEVER SIZE_MAX

struct tb_history
{
    tb_history_step *steps;
    size_t count; /* steps, done and taken back */
    size_t capacity;
    size_t done; /* steps done: those before it are taken back first */
    size_t limit;
    size_t saved_at; /* `done` when it was saved, or TB_HISTORY_NEVER */
    void *user;
    size_t depth;      /* groups open */
    bool group_pushed; /* the open group has its step */
    char *group_name;  /* owned; the open group's, until its step is made */
    bool replaying;    /* inside an action's undo or redo */
};

tb_history *tb_history_create(const tb_history_options *options)
{
    tb_history *const history = TB_NEW(tb_history);

    history->limit =
        options != NULL && options->limit > 0 ? options->limit : TB_HISTORY_DEFAULT_LIMIT;
    history->user = options != NULL ? options->user : NULL;
    return history;
}

static void tb_history_release_step(tb_history *history, tb_history_step *step)
{
    for (size_t index = 0; index < step->count; index++)
    {
        tb_history_entry *const entry = &step->entries[index];
        if (entry->release != NULL)
        {
            entry->release(entry->data, history->user);
        }
        tb_free(entry->data);
    }
    tb_free(step->entries);
    tb_free(step->name);
    *step = TB_LITERAL(tb_history_step){0};
}

/* Release the steps that were taken back: a new action ends what could be
 * made again. A saved state among them can never be reached again. */
static void tb_history_forget_redo(tb_history *history)
{
    for (size_t index = history->done; index < history->count; index++)
    {
        tb_history_release_step(history, &history->steps[index]);
    }
    history->count = history->done;
    if (history->saved_at != TB_HISTORY_NEVER && history->saved_at > history->done)
    {
        history->saved_at = TB_HISTORY_NEVER;
    }
}

void tb_history_clear(tb_history *history)
{
    TB_ASSERT(history != NULL);
    const bool saved = tb_history_saved(history);

    history->done = 0;
    tb_history_forget_redo(history);
    history->saved_at = saved ? 0 : TB_HISTORY_NEVER;
    history->depth = 0;
    history->group_pushed = false;
    tb_free(history->group_name);
    history->group_name = NULL;
}

void tb_history_destroy(tb_history *history)
{
    if (history == NULL)
    {
        return;
    }
    tb_history_clear(history);
    tb_free(history->steps);
    tb_free(history);
}

/* Drop the oldest step, to stay within the limit. The state before it,
 * if that was the saved one, is gone with it. */
static void tb_history_drop_oldest(tb_history *history)
{
    tb_history_release_step(history, &history->steps[0]);
    memmove(&history->steps[0], &history->steps[1],
            (history->count - 1) * sizeof(history->steps[0]));
    history->count--;
    history->done--;
    if (history->saved_at != TB_HISTORY_NEVER)
    {
        history->saved_at = history->saved_at > 0 ? history->saved_at - 1 : TB_HISTORY_NEVER;
    }
}

static tb_history_step *tb_history_new_step(tb_history *history, const char *name)
{
    if (history->count == history->capacity)
    {
        history->capacity = history->capacity == 0 ? 16u : history->capacity * 2u;
        history->steps = (tb_history_step *)tb_realloc_array(history->steps, history->capacity,
                                                             sizeof(*history->steps));
    }
    tb_history_step *const step = &history->steps[history->count];
    *step = TB_LITERAL(tb_history_step){.name = name != NULL ? tb_str_dup(NULL, name) : NULL};
    history->count++;
    history->done = history->count;
    return step;
}

static void tb_history_add_entry(tb_history_step *step, const tb_history_action *action)
{
    if (step->count == step->capacity)
    {
        step->capacity = step->capacity == 0 ? 4u : step->capacity * 2u;
        step->entries = (tb_history_entry *)tb_realloc_array(step->entries, step->capacity,
                                                             sizeof(*step->entries));
    }
    tb_history_entry *const entry = &step->entries[step->count];
    *entry = TB_LITERAL(tb_history_entry){.size = action->size,
                                          .undo = action->undo,
                                          .redo = action->redo,
                                          .release = action->release,
                                          .merge = action->merge,
                                          .merge_into = action->merge_into};
    if (action->size > 0)
    {
        entry->data = tb_malloc(action->size);
        memcpy(entry->data, action->data, action->size);
    }
    step->count++;
}

/* Take an action into the step before it, when both are of one gesture:
 * the same key, the same size, and the step still open to it. */
static bool tb_history_merges(tb_history *history, const tb_history_action *action)
{
    if (action->merge == 0 || history->done == 0)
    {
        return false;
    }
    tb_history_step *const step = &history->steps[history->done - 1];
    if (step->sealed || step->count != 1 || step->entries[0].merge != action->merge ||
        step->entries[0].size != action->size)
    {
        return false;
    }
    if (action->merge_into != NULL)
    {
        action->merge_into(step->entries[0].data, action->data, history->user);
    }
    else if (action->release != NULL)
    {
        action->release(action->data, history->user);
    }
    /* What is edited moved on without a step being added: if it was saved
     * as it stood after this step, it is that no more. */
    if (history->saved_at == history->done)
    {
        history->saved_at = TB_HISTORY_NEVER;
    }
    return true;
}

void tb_history_push(tb_history *history, const tb_history_action *action)
{
    TB_ASSERT(history != NULL);
    TB_ASSERT(action != NULL);
    TB_ASSERT(action->undo != NULL);
    TB_ASSERT(action->redo != NULL);
    TB_ASSERT(action->data != NULL || action->size == 0);
    if (history->replaying)
    {
        return;
    }
    tb_history_forget_redo(history);
    if (history->depth > 0)
    {
        if (!history->group_pushed)
        {
            const char *const name =
                history->group_name != NULL ? history->group_name : action->name;
            (void)tb_history_new_step(history, name);
            history->group_pushed = true;
        }
        tb_history_add_entry(&history->steps[history->done - 1], action);
    }
    else if (!tb_history_merges(history, action))
    {
        tb_history_add_entry(tb_history_new_step(history, action->name), action);
    }
    while (history->count > history->limit && history->count > 1)
    {
        tb_history_drop_oldest(history);
    }
}

void tb_history_begin(tb_history *history, const char *name)
{
    TB_ASSERT(history != NULL);
    if (history->depth == 0)
    {
        /* The step before it is closed: a group never merges into it. */
        tb_history_seal(history);
        history->group_pushed = false;
        tb_free(history->group_name);
        history->group_name = name != NULL ? tb_str_dup(NULL, name) : NULL;
    }
    history->depth++;
}

void tb_history_end(tb_history *history)
{
    TB_ASSERT(history != NULL);
    if (history->depth == 0)
    {
        return;
    }
    history->depth--;
    if (history->depth == 0)
    {
        if (history->group_pushed)
        {
            tb_history_seal(history);
        }
        history->group_pushed = false;
        tb_free(history->group_name);
        history->group_name = NULL;
    }
}

void tb_history_seal(tb_history *history)
{
    TB_ASSERT(history != NULL);
    if (history->done > 0)
    {
        history->steps[history->done - 1].sealed = true;
    }
}

bool tb_history_undo(tb_history *history)
{
    TB_ASSERT(history != NULL);
    if (history->done == 0 || history->depth > 0 || history->replaying)
    {
        return false;
    }
    tb_history_step *const step = &history->steps[history->done - 1];
    step->sealed = true;
    history->replaying = true;
    for (size_t index = step->count; index > 0; index--)
    {
        step->entries[index - 1].undo(step->entries[index - 1].data, history->user);
    }
    history->replaying = false;
    history->done--;
    return true;
}

bool tb_history_redo(tb_history *history)
{
    TB_ASSERT(history != NULL);
    if (history->done == history->count || history->depth > 0 || history->replaying)
    {
        return false;
    }
    const tb_history_step *const step = &history->steps[history->done];
    history->replaying = true;
    for (size_t index = 0; index < step->count; index++)
    {
        step->entries[index].redo(step->entries[index].data, history->user);
    }
    history->replaying = false;
    history->done++;
    return true;
}

size_t tb_history_undo_count(const tb_history *history)
{
    TB_ASSERT(history != NULL);
    return history->done;
}

size_t tb_history_redo_count(const tb_history *history)
{
    TB_ASSERT(history != NULL);
    return history->count - history->done;
}

const char *tb_history_undo_name(const tb_history *history)
{
    TB_ASSERT(history != NULL);
    if (history->done == 0 || history->steps[history->done - 1].name == NULL)
    {
        return "";
    }
    return history->steps[history->done - 1].name;
}

const char *tb_history_redo_name(const tb_history *history)
{
    TB_ASSERT(history != NULL);
    if (history->done == history->count || history->steps[history->done].name == NULL)
    {
        return "";
    }
    return history->steps[history->done].name;
}

void tb_history_mark_saved(tb_history *history)
{
    TB_ASSERT(history != NULL);
    history->saved_at = history->done;
    /* What is done next is a change since: it never merges into the step
     * that was saved. */
    tb_history_seal(history);
}

bool tb_history_saved(const tb_history *history)
{
    TB_ASSERT(history != NULL);
    return history->saved_at == history->done;
}
