/* The front of MIDI's ports: what is the same whatever system they are of. What comes of an input
 * waits in a queue of one writer, the thread that a backend receives on, and one reader. */
#include "midi_port.h"

#include "badger/assert.h"
#include "badger/fmt.h"
#include "badger/language.h"
#include "badger/platform.h"
#include "badger/str.h"

#include "../core/blocks.h"

#include <stdarg.h>
#include <string.h>

#define CHUNK_BYTES 7
#define QUEUE_CHUNKS ((size_t)4096) /* A power of two. */
#define MOST_PORTS ((size_t)64)

/* Bytes that came together, or a part of them. */
typedef struct byte_chunk
{
    uint64_t time;
    uint8_t count;
    uint8_t bytes[CHUNK_BYTES];
} byte_chunk;

struct tb_midi_system
{
    tb_blocks blocks;
    tb_midi_backend backend;
    void *native;
    size_t open_count;
};

struct tb_midi_input
{
    tb_midi_system *system;
    void *port; /* NULL while the device is gone. */
    char id[TB_MIDI_NAME_SIZE];
    byte_chunk *chunks;
    tb_platform_atomic_size sent;
    tb_platform_atomic_size taken;
    tb_platform_atomic_size lost;
    size_t at; /* Within the chunk that is being read. */
    tb_midi_parser parser;
};

struct tb_midi_output
{
    tb_midi_system *system;
    void *port;
    char id[TB_MIDI_NAME_SIZE];
};

const char *tb_midi_result_name(tb_midi_result result)
{
    static const char *const names[] = {
        "ok",
        "invalid argument",
        "MIDI is unavailable",
        "no such port",
        "busy",
        "the device is gone",
        "failed",
    };
    return (unsigned)result <= (unsigned)TB_MIDI_FAILED ? names[result] : "unknown result";
}

tb_midi_result tb_midi_fail(tb_midi_error *error, tb_midi_result result, const char *format, ...)
{
    if (error != NULL)
    {
        va_list arguments;
        va_start(arguments, format);
        (void)tb_fmt_vbuffer(error->message, sizeof(error->message), format, arguments);
        va_end(arguments);
    }
    return result;
}

void tb_midi_list_port(tb_midi_port_info *ports, size_t room, size_t *count, const char *name,
                       size_t same_before, const char *id)
{
    if (*count < room)
    {
        tb_midi_port_info *const port = &ports[*count];
        (void)tb_fmt_buffer(port->name, sizeof(port->name), "%s", name);
        if (id != NULL || same_before == 0)
        {
            (void)tb_fmt_buffer(port->id, sizeof(port->id), "%s", id != NULL ? id : name);
        }
        else
        {
            (void)tb_fmt_buffer(port->id, sizeof(port->id), "%s (%zu)", name, same_before + 1);
        }
    }
    (*count)++;
}

/* ---------------------------------------------------------------------------
 * Systems.
 * ------------------------------------------------------------------------- */

tb_midi_system *tb_midi_system_create(const tb_midi_backend *backend, void *native,
                                      const tb_allocator *allocator)
{
    TB_ASSERT(backend != NULL);
    TB_ASSERT(backend->close_system != NULL && backend->list != NULL && backend->open_port != NULL);
    TB_ASSERT(backend->close_port != NULL && backend->is_alive != NULL && backend->send != NULL);
    const tb_blocks blocks = tb_blocks_make(allocator);
    tb_midi_system *const system = TB_BLOCKS_NEW(&blocks, tb_midi_system);
    system->blocks = blocks;
    system->backend = *backend;
    system->native = native;
    return system;
}

const tb_midi_backend *tb_midi_system_backend(const tb_midi_system *system)
{
    TB_ASSERT(system != NULL);
    return &system->backend;
}

void *tb_midi_system_native(tb_midi_system *system)
{
    TB_ASSERT(system != NULL);
    return system->native;
}

void tb_midi_system_close(tb_midi_system *system)
{
    if (system != NULL)
    {
        const tb_blocks blocks = system->blocks;
        TB_ASSERT(system->open_count == 0);
        system->backend.close_system(system->native);
        tb_blocks_free(&blocks, system);
    }
}

size_t tb_midi_system_list(tb_midi_system *system, tb_midi_direction direction,
                           tb_midi_port_info *ports, size_t room)
{
    TB_ASSERT(system != NULL);
    TB_ASSERT(ports != NULL || room == 0);
    return system->backend.list(system->native, direction, ports, room);
}

/* Whether there is a port of an id, or any for an empty one, whose id is then written. */
static bool find_port(tb_midi_system *system, tb_midi_direction direction, char *id)
{
    bool is_found = false;
    tb_midi_port_info *const ports =
        (tb_midi_port_info *)tb_blocks_calloc(&system->blocks, MOST_PORTS, sizeof(*ports));
    const size_t count = tb_midi_system_list(system, direction, ports, MOST_PORTS);
    for (size_t index = 0; index < count && index < MOST_PORTS && !is_found; index++)
    {
        if (id[0] == '\0')
        {
            memcpy(id, ports[index].id, TB_MIDI_NAME_SIZE);
        }
        is_found = tb_str_equal(ports[index].id, id);
    }
    tb_blocks_free(&system->blocks, ports);
    return is_found;
}

static tb_midi_result find_to_open(tb_midi_system *system, tb_midi_direction direction,
                                   const char *given, char *id, tb_midi_error *error)
{
    if (error != NULL)
    {
        error->message[0] = '\0';
    }
    if (given != NULL)
    {
        (void)tb_fmt_buffer(id, TB_MIDI_NAME_SIZE, "%s", given);
    }
    if ((given == NULL || given[0] != '\0') && find_port(system, direction, id))
    {
        return TB_MIDI_OK;
    }
    return given == NULL
               ? tb_midi_fail(error, TB_MIDI_NOT_FOUND, "no MIDI device is plugged in")
               : tb_midi_fail(error, TB_MIDI_NOT_FOUND, "no MIDI device is named \"%s\"", given);
}

/* ---------------------------------------------------------------------------
 * Inputs.
 * ------------------------------------------------------------------------- */

/* The queue's writer. What does not fit is lost as a whole, so that no message is torn. */
static void receive(void *receiver, const uint8_t *bytes, size_t length, uint64_t time)
{
    tb_midi_input *const input = (tb_midi_input *)receiver;
    const size_t chunks = (length + CHUNK_BYTES - 1) / CHUNK_BYTES;
    size_t sent = tb_platform_atomic_size_load(&input->sent);
    if (chunks > QUEUE_CHUNKS - (sent - tb_platform_atomic_size_load(&input->taken)))
    {
        (void)tb_platform_atomic_size_add(&input->lost, length);
        return;
    }
    for (size_t at = 0; at < length; sent++)
    {
        byte_chunk *const chunk = &input->chunks[sent & (QUEUE_CHUNKS - 1)];
        const size_t count = length - at < CHUNK_BYTES ? length - at : CHUNK_BYTES;
        chunk->time = time;
        chunk->count = (uint8_t)count;
        memcpy(chunk->bytes, bytes + at, count);
        at += count;
    }
    tb_platform_atomic_size_store(&input->sent, sent);
}

tb_midi_result tb_midi_input_open(tb_midi_system *system, const char *id, tb_midi_input **input,
                                  tb_midi_error *error)
{
    char found[TB_MIDI_NAME_SIZE] = {0};
    TB_ASSERT(system != NULL);
    TB_ASSERT(input != NULL);
    *input = NULL;
    tb_midi_result result = find_to_open(system, TB_MIDI_INPUT, id, found, error);
    if (result != TB_MIDI_OK)
    {
        return result;
    }
    tb_midi_input *const made = TB_BLOCKS_NEW(&system->blocks, tb_midi_input);
    made->system = system;
    memcpy(made->id, found, sizeof(found));
    made->chunks =
        (byte_chunk *)tb_blocks_calloc(&system->blocks, QUEUE_CHUNKS, sizeof(*made->chunks));
    result = system->backend.open_port(system->native, TB_MIDI_INPUT, found, receive, made,
                                       &made->port, error);
    if (result != TB_MIDI_OK)
    {
        tb_blocks_free(&system->blocks, made->chunks);
        tb_blocks_free(&system->blocks, made);
        return result;
    }
    system->open_count++;
    *input = made;
    return TB_MIDI_OK;
}

void tb_midi_input_close(tb_midi_input *input)
{
    if (input != NULL)
    {
        tb_midi_system *const system = input->system;
        if (input->port != NULL)
        {
            system->backend.close_port(system->native, input->port);
        }
        system->open_count--;
        tb_blocks_free(&system->blocks, input->chunks);
        tb_blocks_free(&system->blocks, input);
    }
}

bool tb_midi_input_take(tb_midi_input *input, tb_midi_message *message)
{
    TB_ASSERT(input != NULL);
    TB_ASSERT(message != NULL);
    size_t taken = tb_platform_atomic_size_load(&input->taken);
    while (taken != tb_platform_atomic_size_load(&input->sent))
    {
        const byte_chunk *const chunk = &input->chunks[taken & (QUEUE_CHUNKS - 1)];
        const uint8_t byte = chunk->bytes[input->at];
        const uint64_t time = chunk->time;
        input->at++;
        if (input->at == chunk->count)
        {
            input->at = 0;
            taken++;
            tb_platform_atomic_size_store(&input->taken, taken);
        }
        if (tb_midi_parser_take(&input->parser, byte, time, message))
        {
            return true;
        }
    }
    return false;
}

size_t tb_midi_input_lost(const tb_midi_input *input)
{
    TB_ASSERT(input != NULL);
    return tb_platform_atomic_size_load(&input->lost);
}

static bool close_if_gone(tb_midi_system *system, void **port)
{
    const bool is_gone = *port != NULL && !system->backend.is_alive(system->native, *port);
    if (is_gone)
    {
        system->backend.close_port(system->native, *port);
        *port = NULL;
    }
    return is_gone;
}

static void open_if_back(tb_midi_system *system, tb_midi_direction direction, char *id, void **port,
                         void *receiver)
{
    if (*port == NULL && find_port(system, direction, id) &&
        system->backend.open_port(system->native, direction, id, receive, receiver, port, NULL) !=
            TB_MIDI_OK)
    {
        *port = NULL;
    }
}

bool tb_midi_input_check(tb_midi_input *input)
{
    static const uint8_t reset = 0xFF;
    TB_ASSERT(input != NULL);
    if (close_if_gone(input->system, &input->port))
    {
        /* Nothing else writes now. */
        receive(input, &reset, 1, tb_platform_clock_nanoseconds());
    }
    open_if_back(input->system, TB_MIDI_INPUT, input->id, &input->port, input);
    return input->port != NULL;
}

/* ---------------------------------------------------------------------------
 * Outputs.
 * ------------------------------------------------------------------------- */

tb_midi_result tb_midi_output_open(tb_midi_system *system, const char *id, tb_midi_output **output,
                                   tb_midi_error *error)
{
    char found[TB_MIDI_NAME_SIZE] = {0};
    void *port = NULL;
    TB_ASSERT(system != NULL);
    TB_ASSERT(output != NULL);
    *output = NULL;
    tb_midi_result result = find_to_open(system, TB_MIDI_OUTPUT, id, found, error);
    if (result == TB_MIDI_OK)
    {
        result = system->backend.open_port(system->native, TB_MIDI_OUTPUT, found, NULL, NULL, &port,
                                           error);
    }
    if (result == TB_MIDI_OK)
    {
        *output = TB_BLOCKS_NEW(&system->blocks, tb_midi_output);
        (*output)->system = system;
        (*output)->port = port;
        memcpy((*output)->id, found, sizeof(found));
        system->open_count++;
    }
    return result;
}

void tb_midi_output_close(tb_midi_output *output)
{
    if (output != NULL)
    {
        tb_midi_system *const system = output->system;
        if (output->port != NULL)
        {
            system->backend.close_port(system->native, output->port);
        }
        system->open_count--;
        tb_blocks_free(&system->blocks, output);
    }
}

tb_midi_result tb_midi_output_send(tb_midi_output *output, const tb_midi_message *message)
{
    uint8_t bytes[TB_MIDI_MOST_EXCLUSIVE + 2] = {0};
    TB_ASSERT(output != NULL);
    TB_ASSERT(message != NULL);
    const size_t length = tb_midi_encode(message, bytes, sizeof(bytes));
    if (length == 0)
    {
        return TB_MIDI_INVALID;
    }
    return output->port == NULL
               ? TB_MIDI_GONE
               : output->system->backend.send(output->system->native, output->port, bytes, length);
}

bool tb_midi_output_check(tb_midi_output *output)
{
    TB_ASSERT(output != NULL);
    (void)close_if_gone(output->system, &output->port);
    open_if_back(output->system, TB_MIDI_OUTPUT, output->id, &output->port, NULL);
    return output->port != NULL;
}
