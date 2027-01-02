/* Linux MIDI: ALSA's sequencer, through libasound.so.2 loaded at run time. It has every device, and
 * the ports of other programs too.
 *
 * The engine builds with no ALSA headers, so what it calls is declared below, as alsa/seq.h and
 * alsa/seq_event.h have it. Each open port is a client of its own, and an input has a thread, which
 * sleeps until something comes. */
#include "../../midi/midi_port.h"

#include "badger/assert.h"
#include "badger/fatal.h"
#include "badger/fmt.h"
#include "badger/language.h"
#include "badger/library.h"
#include "badger/memory.h"
#include "badger/platform.h"
#include "badger/str.h"
#include "badger/thread.h"

#include <poll.h>
#include <unistd.h>

#define OPEN_BOTH 3
#define OPEN_NONBLOCK 1

#define CAN_READ (1u << 0)
#define CAN_WRITE (1u << 1)
#define CAN_SUBSCRIBE_READ (1u << 5)
#define CAN_SUBSCRIBE_WRITE (1u << 6)
#define CAN_NOT_EXPORT (1u << 7)
#define PORT_IS_MIDI (1u << 1)
#define PORT_IS_APPLICATION (1u << 20)

#define CLIENT_SYSTEM 0
#define EVENT_PORT_UNSUBSCRIBED 67
#define QUEUE_DIRECT 253
#define ADDRESS_SUBSCRIBERS 254
#define ADDRESS_UNKNOWN 253

#define DECODED_BYTES 4096
#define MOST_PORTS 64
#define MOST_POLLED 8

typedef struct seq_client seq_client;
typedef struct seq_client_info seq_client_info;
typedef struct seq_port_info seq_port_info;
typedef struct seq_coder seq_coder;

typedef struct seq_address
{
    unsigned char client;
    unsigned char port;
} seq_address;

/* snd_seq_event_t, of which the engine reads only what it is and where from. */
typedef struct seq_event
{
    unsigned char type;
    unsigned char flags;
    unsigned char tag;
    unsigned char queue;
    unsigned int time[2];
    seq_address source;
    seq_address destination;
    /* Three words, of which a maker's own message has a length and an unaligned pointer. */
    unsigned int data[3];
} seq_event;
TB_STATIC_ASSERT(sizeof(seq_event) == 28, "an event is as ALSA has it");

typedef struct alsa_seq
{
    tb_library *library;
    int (*open)(seq_client **client, const char *name, int streams, int mode);
    int (*close)(seq_client *client);
    int (*set_client_name)(seq_client *client, const char *name);
    int (*create_port)(seq_client *client, const char *name, unsigned int caps, unsigned int type);
    int (*connect_from)(seq_client *client, int port, int from_client, int from_port);
    int (*connect_to)(seq_client *client, int port, int to_client, int to_port);
    int (*event_input)(seq_client *client, seq_event **event);
    int (*event_output)(seq_client *client, seq_event *event);
    int (*poll_descriptors)(seq_client *client, struct pollfd *found, unsigned int room,
                            short events);
    int (*client_info_malloc)(seq_client_info **info);
    void (*client_info_free)(seq_client_info *info);
    int (*client_info_get)(const seq_client_info *info);
    void (*client_info_set)(seq_client_info *info, int client);
    const char *(*client_info_name)(seq_client_info *info);
    int (*next_client)(seq_client *client, seq_client_info *info);
    int (*port_info_malloc)(seq_port_info **info);
    void (*port_info_free)(seq_port_info *info);
    void (*port_info_set_client)(seq_port_info *info, int client);
    void (*port_info_set_port)(seq_port_info *info, int port);
    int (*port_info_port)(const seq_port_info *info);
    const char *(*port_info_name)(const seq_port_info *info);
    unsigned int (*port_info_caps)(const seq_port_info *info);
    int (*next_port)(seq_client *client, seq_port_info *info);
    int (*get_port)(seq_client *client, int from, int port, seq_port_info *info);
    int (*coder_new)(size_t size, seq_coder **coder);
    void (*coder_free)(seq_coder *coder);
    void (*coder_no_status)(seq_coder *coder, int on);
    long (*encode)(seq_coder *coder, const unsigned char *bytes, long count, seq_event *event);
    long (*decode)(seq_coder *coder, unsigned char *bytes, long room, const seq_event *event);
    const char *(*strerror)(int error);
    seq_client *client; /* What asks which ports there are. */
} alsa_seq;

typedef struct alsa_port
{
    const alsa_seq *api;
    seq_client *client;
    seq_coder *coder;
    int port;
    seq_address peer;
    tb_midi_receive *receive;
    void *receiver;
    bool has_thread;
    int wake[2]; /* A pipe that ends the thread. */
    tb_thread thread;
    tb_platform_atomic_u32 is_gone;
} alsa_port;

/* A port that was found, and where it is now. */
typedef struct found_port
{
    char name[TB_MIDI_NAME_SIZE];
    seq_address address;
} found_port;

/* coverage-off: what follows needs a kernel with ALSA's sequencer, which CI's runners have none of.
 * A test plays it wherever there is one. */
static size_t find_ports(const alsa_seq *api, tb_midi_direction direction, found_port *found)
{
    const unsigned int wanted = direction == TB_MIDI_INPUT ? CAN_READ | CAN_SUBSCRIBE_READ
                                                           : CAN_WRITE | CAN_SUBSCRIBE_WRITE;
    seq_client_info *client = NULL;
    seq_port_info *port = NULL;
    size_t count = 0;
    if (api->client_info_malloc(&client) < 0 || api->port_info_malloc(&port) < 0)
    {
        tb_fatal("no memory for the names of MIDI ports");
    }
    api->client_info_set(client, -1);
    while (api->next_client(api->client, client) >= 0)
    {
        const int id = api->client_info_get(client);
        api->port_info_set_client(port, id);
        api->port_info_set_port(port, -1);
        while (id != CLIENT_SYSTEM && count < MOST_PORTS && api->next_port(api->client, port) >= 0)
        {
            const unsigned int caps = api->port_info_caps(port);
            if ((caps & wanted) == wanted && (caps & CAN_NOT_EXPORT) == 0)
            {
                found_port *const one = &found[count];
                (void)tb_fmt_buffer(one->name, sizeof(one->name), "%s: %s",
                                    api->client_info_name(client), api->port_info_name(port));
                one->address = TB_LITERAL(seq_address){
                    .client = (unsigned char)id, .port = (unsigned char)api->port_info_port(port)};
                count++;
            }
        }
    }
    api->port_info_free(port);
    api->client_info_free(client);
    return count;
}

static size_t alsa_list(void *native, tb_midi_direction direction, tb_midi_port_info *ports,
                        size_t room)
{
    found_port *const found = (found_port *)tb_calloc(MOST_PORTS, sizeof(*found));
    const size_t total = find_ports((const alsa_seq *)native, direction, found);
    size_t count = 0;
    for (size_t index = 0; index < total; index++)
    {
        size_t same = 0;
        for (size_t other = 0; other < index; other++)
        {
            same += tb_str_equal(found[other].name, found[index].name) ? 1 : 0;
        }
        tb_midi_list_port(ports, room, &count, found[index].name, same, NULL);
    }
    tb_free(found);
    return count;
}

static bool find_address(alsa_seq *api, tb_midi_direction direction, const char *id,
                         seq_address *address)
{
    found_port *const found = (found_port *)tb_calloc(MOST_PORTS, sizeof(*found));
    tb_midi_port_info *const ports = (tb_midi_port_info *)tb_calloc(MOST_PORTS, sizeof(*ports));
    const size_t total = find_ports(api, direction, found);
    const size_t listed = alsa_list(api, direction, ports, MOST_PORTS);
    bool is_found = false;
    for (size_t index = 0; index < total && index < listed && !is_found; index++)
    {
        is_found = tb_str_equal(ports[index].id, id);
        *address = found[index].address;
    }
    tb_free(ports);
    tb_free(found);
    return is_found;
}

/* Give everything that waits to the receiver. */
static void take_events(alsa_port *port)
{
    seq_event *event = NULL;
    unsigned char bytes[DECODED_BYTES] = {0};
    while (port->api->event_input(port->client, &event) >= 0 && event != NULL)
    {
        const uint64_t now = tb_platform_clock_nanoseconds();
        if (event->type == EVENT_PORT_UNSUBSCRIBED)
        {
            tb_platform_atomic_u32_store(&port->is_gone, 1);
            continue;
        }
        const long length = port->api->decode(port->coder, bytes, (long)sizeof(bytes), event);
        if (length > 0)
        {
            port->receive(port->receiver, bytes, (size_t)length, now);
        }
    }
}

static void receive_events(void *argument)
{
    alsa_port *const port = (alsa_port *)argument;
    struct pollfd polled[MOST_POLLED] = {{0}};
    const int count =
        port->api->poll_descriptors(port->client, polled + 1, MOST_POLLED - 1, POLLIN);
    polled[0].fd = port->wake[0];
    polled[0].events = POLLIN;
    while (polled[0].revents == 0)
    {
        take_events(port);
        (void)poll(polled, (nfds_t)(count + 1), -1);
    }
}

static void alsa_close_port(void *native, void *given)
{
    alsa_port *const port = (alsa_port *)given;
    (void)native;
    if (port->has_thread)
    {
        const char end = 0;
        while (write(port->wake[1], &end, 1) < 0)
        {
            tb_thread_yield(); /* A signal came first. */
        }
        tb_thread_join(&port->thread);
    }
    for (size_t index = 0; index < 2; index++)
    {
        if (port->wake[index] >= 0)
        {
            (void)close(port->wake[index]);
        }
    }
    if (port->coder != NULL)
    {
        port->api->coder_free(port->coder);
    }
    if (port->client != NULL)
    {
        (void)port->api->close(port->client);
    }
    tb_free(port);
}

/* Returns 0, or what ALSA says is wrong. */
static int connect_port(alsa_port *port, tb_midi_direction direction)
{
    const alsa_seq *const api = port->api;
    const bool is_input = direction == TB_MIDI_INPUT;
    int result = api->open(&port->client, "default", OPEN_BOTH, OPEN_NONBLOCK);
    if (result >= 0)
    {
        (void)api->set_client_name(port->client, "badger");
        port->port = api->create_port(port->client, is_input ? "input" : "output",
                                      (is_input ? CAN_WRITE : CAN_READ) | CAN_NOT_EXPORT,
                                      PORT_IS_MIDI | PORT_IS_APPLICATION);
        result = port->port;
    }
    if (result >= 0)
    {
        result = api->coder_new(TB_MIDI_MOST_EXCLUSIVE + 2, &port->coder);
    }
    if (result >= 0)
    {
        api->coder_no_status(port->coder, 1);
        result =
            is_input
                ? api->connect_from(port->client, port->port, port->peer.client, port->peer.port)
                : api->connect_to(port->client, port->port, port->peer.client, port->peer.port);
    }
    return result;
}

static tb_midi_result alsa_open(void *native, tb_midi_direction direction, const char *id,
                                tb_midi_receive *receive, void *receiver, void **port,
                                tb_midi_error *error)
{
    alsa_seq *const api = (alsa_seq *)native;
    seq_address address = {0};
    if (!find_address(api, direction, id, &address))
    {
        return tb_midi_fail(error, TB_MIDI_NOT_FOUND, "no MIDI device is named \"%s\"", id);
    }
    alsa_port *const made = (alsa_port *)tb_calloc(1, sizeof(*made));
    made->api = api;
    made->peer = address;
    made->receive = receive;
    made->receiver = receiver;
    made->wake[0] = -1;
    made->wake[1] = -1;
    const int result = connect_port(made, direction);
    if (result < 0)
    {
        alsa_close_port(native, made);
        return tb_midi_fail(error, TB_MIDI_FAILED, "ALSA did not open the MIDI device \"%s\": %s",
                            id, api->strerror(result));
    }
    if (direction == TB_MIDI_INPUT)
    {
        if (pipe(made->wake) != 0)
        {
            alsa_close_port(native, made);
            return tb_midi_fail(error, TB_MIDI_FAILED, "no pipe for the MIDI device \"%s\"", id);
        }
        const tb_thread_options options = {.name = "MIDI input",
                                           .priority = TB_THREAD_PRIORITY_HIGH};
        tb_thread_create_with_options(&made->thread, &options, receive_events, made);
        made->has_thread = true;
    }
    *port = made;
    return TB_MIDI_OK;
}

static bool alsa_is_alive(void *native, void *given)
{
    const alsa_seq *const api = (const alsa_seq *)native;
    const alsa_port *const port = (const alsa_port *)given;
    seq_port_info *info = NULL;
    if (api->port_info_malloc(&info) < 0)
    {
        return false;
    }
    const bool is_there = api->get_port(api->client, port->peer.client, port->peer.port, info) >= 0;
    api->port_info_free(info);
    return is_there && tb_platform_atomic_u32_load(&port->is_gone) == 0;
}

static tb_midi_result alsa_send(void *native, void *given, const uint8_t *bytes, size_t length)
{
    alsa_port *const port = (alsa_port *)given;
    seq_event event = {0};
    (void)native;
    if (port->api->encode(port->coder, bytes, (long)length, &event) < 0)
    {
        return TB_MIDI_FAILED;
    }
    event.queue = QUEUE_DIRECT;
    event.source.port = (unsigned char)port->port;
    event.destination =
        TB_LITERAL(seq_address){.client = ADDRESS_SUBSCRIBERS, .port = ADDRESS_UNKNOWN};
    return port->api->event_output(port->client, &event) >= 0 ? TB_MIDI_OK : TB_MIDI_FAILED;
}

/* coverage-on */

static void alsa_close(void *native)
{
    alsa_seq *const api = (alsa_seq *)native;
    if (api->client != NULL)
    {
        (void)api->close(api->client);
    }
    tb_library_close(api->library);
    tb_free(api);
}

static const tb_midi_backend alsa_backend = {
    .close_system = alsa_close,
    .list = alsa_list,
    .open_port = alsa_open,
    .close_port = alsa_close_port,
    .is_alive = alsa_is_alive,
    .send = alsa_send,
};

static tb_library_result load(alsa_seq *api, tb_library_error *why)
{
    const tb_library_binding bindings[] = {
        {"snd_seq_open", (tb_library_function *)&api->open, true},
        {"snd_seq_close", (tb_library_function *)&api->close, true},
        {"snd_seq_set_client_name", (tb_library_function *)&api->set_client_name, true},
        {"snd_seq_create_simple_port", (tb_library_function *)&api->create_port, true},
        {"snd_seq_connect_from", (tb_library_function *)&api->connect_from, true},
        {"snd_seq_connect_to", (tb_library_function *)&api->connect_to, true},
        {"snd_seq_event_input", (tb_library_function *)&api->event_input, true},
        {"snd_seq_event_output_direct", (tb_library_function *)&api->event_output, true},
        {"snd_seq_poll_descriptors", (tb_library_function *)&api->poll_descriptors, true},
        {"snd_seq_client_info_malloc", (tb_library_function *)&api->client_info_malloc, true},
        {"snd_seq_client_info_free", (tb_library_function *)&api->client_info_free, true},
        {"snd_seq_client_info_get_client", (tb_library_function *)&api->client_info_get, true},
        {"snd_seq_client_info_set_client", (tb_library_function *)&api->client_info_set, true},
        {"snd_seq_client_info_get_name", (tb_library_function *)&api->client_info_name, true},
        {"snd_seq_query_next_client", (tb_library_function *)&api->next_client, true},
        {"snd_seq_port_info_malloc", (tb_library_function *)&api->port_info_malloc, true},
        {"snd_seq_port_info_free", (tb_library_function *)&api->port_info_free, true},
        {"snd_seq_port_info_set_client", (tb_library_function *)&api->port_info_set_client, true},
        {"snd_seq_port_info_set_port", (tb_library_function *)&api->port_info_set_port, true},
        {"snd_seq_port_info_get_port", (tb_library_function *)&api->port_info_port, true},
        {"snd_seq_port_info_get_name", (tb_library_function *)&api->port_info_name, true},
        {"snd_seq_port_info_get_capability", (tb_library_function *)&api->port_info_caps, true},
        {"snd_seq_query_next_port", (tb_library_function *)&api->next_port, true},
        {"snd_seq_get_any_port_info", (tb_library_function *)&api->get_port, true},
        {"snd_midi_event_new", (tb_library_function *)&api->coder_new, true},
        {"snd_midi_event_free", (tb_library_function *)&api->coder_free, true},
        {"snd_midi_event_no_status", (tb_library_function *)&api->coder_no_status, true},
        {"snd_midi_event_encode", (tb_library_function *)&api->encode, true},
        {"snd_midi_event_decode", (tb_library_function *)&api->decode, true},
        {"snd_strerror", (tb_library_function *)&api->strerror, true},
    };
    const tb_library_result result =
        tb_library_open("libasound.so.2", TB_LIBRARY_SEARCH_SYSTEM, &api->library, why);
    return result == TB_LIBRARY_OK ? tb_library_bind(api->library, bindings,
                                                     sizeof(bindings) / sizeof(bindings[0]), why)
                                   : result;
}

tb_midi_result tb_midi_system_open(const tb_allocator *allocator, tb_midi_system **system,
                                   tb_midi_error *error)
{
    TB_ASSERT(system != NULL);
    alsa_seq *const api = (alsa_seq *)tb_calloc(1, sizeof(*api));
    tb_library_error why = TB_LIBRARY_ERROR_INIT;
    *system = NULL;
    if (load(api, &why) != TB_LIBRARY_OK)
    {
        alsa_close(api);
        return tb_midi_fail(error, TB_MIDI_UNAVAILABLE, "%s", why.message);
    }
    const int result = api->open(&api->client, "default", OPEN_BOTH, OPEN_NONBLOCK);
    if (result < 0)
    {
        (void)tb_midi_fail(error, TB_MIDI_UNAVAILABLE,
                           "this system has no ALSA sequencer, or does not let you use it "
                           "(/dev/snd/seq): %s",
                           api->strerror(result));
        api->client = NULL;
        alsa_close(api);
        return TB_MIDI_UNAVAILABLE;
    }
    /* coverage-off: as above */
    *system = tb_midi_system_create(&alsa_backend, api, allocator);
    return TB_MIDI_OK;
    /* coverage-on */
}
