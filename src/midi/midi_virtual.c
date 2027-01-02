/* Virtual ports: a backend that is nothing but memory. */
#include "midi_port.h"

#include "badger/assert.h"
#include "badger/fmt.h"
#include "badger/language.h"
#include "badger/platform.h"
#include "badger/str.h"

#include "../core/blocks.h"

#include <string.h>

#define MESSAGE_ROOM (TB_MIDI_MOST_EXCLUSIVE + 2)

typedef struct sent_message
{
    uint64_t time;
    size_t length;
    uint8_t bytes[MESSAGE_ROOM];
} sent_message;

typedef struct virtual_port
{
    struct virtual_port *next;
    tb_midi_direction direction;
    bool is_plugged; /* One that was unplugged while it was open stays until it is closed. */
    size_t opened;
    char name[TB_MIDI_NAME_SIZE];
    tb_midi_receive *receive;
    void *receiver;
    sent_message *sent;
    size_t sent_count;
    size_t sent_room;
    size_t heard;
    tb_midi_parser parser;
} virtual_port;

typedef struct virtual_system
{
    tb_blocks blocks;
    virtual_port *first;
} virtual_system;

static virtual_port *find(const virtual_system *system, tb_midi_direction direction,
                          const char *name)
{
    virtual_port *port = system->first;
    while (port != NULL &&
           !(port->is_plugged && port->direction == direction && tb_str_equal(port->name, name)))
    {
        port = port->next;
    }
    return port;
}

/* Forget the ports that are neither plugged in nor open. */
static void sweep(virtual_system *system, bool all)
{
    virtual_port **link = &system->first;
    while (*link != NULL)
    {
        virtual_port *const port = *link;
        if (all || (!port->is_plugged && port->opened == 0))
        {
            *link = port->next;
            tb_blocks_free(&system->blocks, port->sent);
            tb_blocks_free(&system->blocks, port);
        }
        else
        {
            link = &port->next;
        }
    }
}

static void virtual_close(void *native)
{
    virtual_system *const system = (virtual_system *)native;
    const tb_blocks blocks = system->blocks;
    sweep(system, true);
    tb_blocks_free(&blocks, system);
}

static size_t virtual_list(void *native, tb_midi_direction direction, tb_midi_port_info *ports,
                           size_t room)
{
    const virtual_system *const system = (const virtual_system *)native;
    size_t count = 0;
    for (const virtual_port *port = system->first; port != NULL; port = port->next)
    {
        if (port->is_plugged && port->direction == direction)
        {
            tb_midi_list_port(ports, room, &count, port->name, 0, NULL);
        }
    }
    return count;
}

static tb_midi_result virtual_open(void *native, tb_midi_direction direction, const char *id,
                                   tb_midi_receive *receive, void *receiver, void **port,
                                   tb_midi_error *error)
{
    virtual_port *const found = find((const virtual_system *)native, direction, id);
    if (found == NULL)
    {
        return tb_midi_fail(error, TB_MIDI_NOT_FOUND, "no virtual port is named \"%s\"", id);
    }
    if (found->opened > 0)
    {
        return tb_midi_fail(error, TB_MIDI_BUSY, "the virtual port \"%s\" is open already", id);
    }
    found->opened = 1;
    found->receive = receive;
    found->receiver = receiver;
    *port = found;
    return TB_MIDI_OK;
}

static void virtual_close_port(void *native, void *port)
{
    virtual_port *const closed = (virtual_port *)port;
    closed->opened = 0;
    closed->receive = NULL;
    sweep((virtual_system *)native, false);
}

static bool virtual_is_alive(void *native, void *port)
{
    (void)native;
    return ((const virtual_port *)port)->is_plugged;
}

static tb_midi_result virtual_send(void *native, void *port, const uint8_t *bytes, size_t length)
{
    const virtual_system *const system = (const virtual_system *)native;
    virtual_port *const to = (virtual_port *)port;
    if (!to->is_plugged)
    {
        return TB_MIDI_GONE;
    }
    TB_ASSERT(length <= MESSAGE_ROOM);
    if (to->sent_count == to->sent_room)
    {
        to->sent_room = to->sent_room + to->sent_room / 2 + 32;
        to->sent = (sent_message *)tb_blocks_realloc_array(&system->blocks, to->sent, to->sent_room,
                                                           sizeof(*to->sent));
    }
    sent_message *const sent = &to->sent[to->sent_count];
    *sent = TB_LITERAL(sent_message){.time = tb_platform_clock_nanoseconds(), .length = length};
    memcpy(sent->bytes, bytes, length);
    to->sent_count++;
    return TB_MIDI_OK;
}

static const tb_midi_backend virtual_backend = {
    .close_system = virtual_close,
    .list = virtual_list,
    .open_port = virtual_open,
    .close_port = virtual_close_port,
    .is_alive = virtual_is_alive,
    .send = virtual_send,
};

tb_midi_system *tb_midi_system_create_virtual(const tb_allocator *allocator)
{
    const tb_blocks blocks = tb_blocks_make(allocator);
    virtual_system *const made = TB_BLOCKS_NEW(&blocks, virtual_system);
    made->blocks = blocks;
    return tb_midi_system_create(&virtual_backend, made, allocator);
}

static virtual_system *virtual_of(tb_midi_system *system)
{
    TB_ASSERT(system != NULL);
    TB_ASSERT(tb_midi_system_backend(system)->open_port == virtual_open);
    return (virtual_system *)tb_midi_system_native(system);
}

bool tb_midi_virtual_add(tb_midi_system *system, tb_midi_direction direction, const char *name)
{
    virtual_system *const ports = virtual_of(system);
    TB_ASSERT(name != NULL);
    if (find(ports, direction, name) != NULL)
    {
        return false;
    }
    virtual_port *const made = TB_BLOCKS_NEW(&ports->blocks, virtual_port);
    made->direction = direction;
    made->is_plugged = true;
    (void)tb_fmt_buffer(made->name, sizeof(made->name), "%s", name);
    virtual_port **link = &ports->first;
    while (*link != NULL)
    {
        link = &(*link)->next;
    }
    *link = made;
    return true;
}

bool tb_midi_virtual_remove(tb_midi_system *system, tb_midi_direction direction, const char *name)
{
    virtual_system *const ports = virtual_of(system);
    TB_ASSERT(name != NULL);
    virtual_port *const port = find(ports, direction, name);
    if (port == NULL)
    {
        return false;
    }
    port->is_plugged = false;
    sweep(ports, false);
    return true;
}

bool tb_midi_virtual_play(tb_midi_system *system, const char *name, const tb_midi_message *message)
{
    uint8_t bytes[MESSAGE_ROOM] = {0};
    TB_ASSERT(name != NULL);
    TB_ASSERT(message != NULL);
    const virtual_port *const port = find(virtual_of(system), TB_MIDI_INPUT, name);
    const size_t length = tb_midi_encode(message, bytes, sizeof(bytes));
    if (port == NULL || port->receive == NULL || length == 0)
    {
        return false;
    }
    port->receive(port->receiver, bytes, length, message->time);
    return true;
}

bool tb_midi_virtual_hear(tb_midi_system *system, const char *name, tb_midi_message *message)
{
    TB_ASSERT(name != NULL);
    TB_ASSERT(message != NULL);
    virtual_port *const port = find(virtual_of(system), TB_MIDI_OUTPUT, name);
    bool is_whole = false;
    if (port == NULL || port->heard == port->sent_count)
    {
        return false;
    }
    const sent_message *const sent = &port->sent[port->heard];
    for (size_t index = 0; index < sent->length; index++)
    {
        is_whole = tb_midi_parser_take(&port->parser, sent->bytes[index], sent->time, message);
    }
    port->heard++;
    if (port->heard == port->sent_count)
    {
        port->heard = 0;
        port->sent_count = 0;
    }
    return is_whole;
}
