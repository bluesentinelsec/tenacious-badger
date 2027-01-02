/* A ring whose two counts only grow: each thread writes one of them. */
#include "event_queue.h"

bool tb_event_queue_send(tb_event_queue *queue, const tb_music_event *event, uint32_t generation)
{
    const size_t sent = tb_platform_atomic_size_load(&queue->sent);
    if (sent - tb_platform_atomic_size_load(&queue->taken) == TB_EVENT_QUEUE_SIZE)
    {
        (void)tb_platform_atomic_size_add(&queue->dropped, 1);
        return false;
    }
    tb_sent_event *const slot = &queue->events[sent % TB_EVENT_QUEUE_SIZE];
    slot->event = *event;
    slot->event.frame = 0;
    slot->generation = generation;
    tb_platform_atomic_size_store(&queue->sent, sent + 1);
    return true;
}

const tb_sent_event *tb_event_queue_next(const tb_event_queue *queue)
{
    const size_t taken = tb_platform_atomic_size_load(&queue->taken);
    return taken == tb_platform_atomic_size_load(&queue->sent)
               ? NULL
               : &queue->events[taken % TB_EVENT_QUEUE_SIZE];
}

void tb_event_queue_take(tb_event_queue *queue)
{
    tb_platform_atomic_size_store(&queue->taken, tb_platform_atomic_size_load(&queue->taken) + 1);
}

void tb_event_queue_empty(tb_event_queue *queue)
{
    tb_platform_atomic_size_store(&queue->taken, tb_platform_atomic_size_load(&queue->sent));
}
