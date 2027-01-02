/* Private to the engine: events from the thread that controls a sound to the one that renders it.
 * One thread sends and one takes, and neither waits. */
#ifndef TB_SOUND_EVENT_QUEUE_H
#define TB_SOUND_EVENT_QUEUE_H

#include "badger/music_event.h"
#include "badger/platform.h"

#define TB_EVENT_QUEUE_SIZE ((size_t)256)

/* An event, and the generation of what it was sent to: what numbers parameters may be replaced
 * between its sending and its taking. */
typedef struct tb_sent_event
{
    tb_music_event event;
    uint32_t generation;
} tb_sent_event;

typedef struct tb_event_queue
{
    tb_sent_event events[TB_EVENT_QUEUE_SIZE];
    tb_platform_atomic_size taken;
    tb_platform_atomic_size sent;
    tb_platform_atomic_size dropped; /* Those that found no room. */
} tb_event_queue;

/* False when there is no room, and the event is counted as dropped. */
bool tb_event_queue_send(tb_event_queue *queue, const tb_music_event *event, uint32_t generation);

/* The next event, until it is taken; NULL for none. */
const tb_sent_event *tb_event_queue_next(const tb_event_queue *queue);
void tb_event_queue_take(tb_event_queue *queue);

/* Forget what was sent, from the thread that takes. */
void tb_event_queue_empty(tb_event_queue *queue);

#endif
