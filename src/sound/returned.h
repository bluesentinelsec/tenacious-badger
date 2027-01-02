/* Private to the engine: what a processing thread is done with, handed back to the controlling
 * thread, which may release it. Handing back never fails and never waits, however long the
 * controlling thread stays away.
 *
 * What is handed back has a tb_returned as its first member. */
#ifndef TB_SOUND_RETURNED_H
#define TB_SOUND_RETURNED_H

#include "badger/platform.h"

typedef struct tb_returned
{
    struct tb_returned *next;
} tb_returned;

/* Add one to a list. Only ever called by one thread. */
static inline void tb_returned_add(tb_platform_atomic_pointer *list, tb_returned *item)
{
    /* While the list is held here, the other thread finds it empty and changes nothing. */
    item->next = (tb_returned *)tb_platform_atomic_pointer_exchange(list, NULL);
    tb_platform_atomic_pointer_store(list, item);
}

/* Take the whole list, from another thread: the first of it, or NULL. */
static inline tb_returned *tb_returned_take(tb_platform_atomic_pointer *list)
{
    return (tb_returned *)tb_platform_atomic_pointer_exchange(list, NULL);
}

#endif
