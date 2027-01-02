/* macOS MIDI: Core MIDI, with CoreMIDI and CoreFoundation loaded at run time from
 * /System/Library/Frameworks.
 *
 * The engine builds against no framework headers, so what it calls is declared below, as
 * CoreMIDI/MIDIServices.h has it. Messages come on a thread of Core MIDI's own, of high priority.
 * Core MIDI learns of devices that come and go through the run loop of the thread that it was
 * opened on, which is run for what waits in it each time that ports are listed. */
#include "../../midi/midi_port.h"

#include "badger/assert.h"
#include "badger/fmt.h"
#include "badger/library.h"
#include "badger/memory.h"
#include "badger/platform.h"
#include "badger/str.h"

#include <string.h>

#define CF_UTF8 0x08000100u
#define MOST_PORTS 256
#define COUNT_OF(array) (sizeof(array) / sizeof((array)[0]))

/* Of a list of packets: the bytes before its first packet, and of a packet, before its data. */
#define LIST_START 4
#define PACKET_TIME 8
#define PACKET_START 10

typedef int32_t cm_status;
typedef uint32_t cm_object;
typedef const void *cf_string;

typedef void cm_read(const void *packets, void *context, void *connection);

typedef struct core_midi
{
    tb_library *midi;
    tb_library *foundation;
    cm_status (*client_create)(cf_string name, void *notify, void *context, cm_object *client);
    cm_status (*client_dispose)(cm_object client);
    unsigned long (*source_count)(void);
    unsigned long (*destination_count)(void);
    cm_object (*source)(unsigned long index);
    cm_object (*destination)(unsigned long index);
    cm_status (*get_string)(cm_object object, cf_string property, cf_string *value);
    cm_status (*get_integer)(cm_object object, cf_string property, int32_t *value);
    cm_status (*input_create)(cm_object client, cf_string name, cm_read *read, void *context,
                              cm_object *port);
    cm_status (*output_create)(cm_object client, cf_string name, cm_object *port);
    cm_status (*port_dispose)(cm_object port);
    cm_status (*connect)(cm_object port, cm_object source, void *connection);
    cm_status (*disconnect)(cm_object port, cm_object source);
    cm_status (*send)(cm_object port, cm_object destination, const void *packets);
    cf_string (*string_create)(const void *allocator, const char *text, uint32_t encoding);
    unsigned char (*string_get)(cf_string string, char *text, long room, uint32_t encoding);
    void (*release)(const void *object);
    int32_t (*run_loop)(cf_string mode, double seconds, unsigned char once);
    /* Each is the address of a constant. */
    const cf_string *display_name;
    const cf_string *unique_id;
    const cf_string *offline;
    const cf_string *default_mode;
    cf_string name;
    cm_object client;
} core_midi;

typedef struct core_port
{
    const core_midi *api;
    cm_object port;
    cm_object peer;
    tb_midi_direction direction;
    tb_midi_receive *receive;
    void *receiver;
} core_port;

static void core_name(const core_midi *api, cm_object endpoint, char *name)
{
    cf_string string = NULL;
    name[0] = '\0';
    if (api->get_string(endpoint, *api->display_name, &string) == 0 && string != NULL)
    {
        if (api->string_get(string, name, TB_MIDI_NAME_SIZE, CF_UTF8) == 0)
        {
            name[0] = '\0';
        }
        api->release(string);
    }
    if (name[0] == '\0')
    {
        (void)tb_fmt_buffer(name, TB_MIDI_NAME_SIZE, "MIDI device");
    }
}

static cm_object endpoint_at(const core_midi *api, tb_midi_direction direction, unsigned long index)
{
    return direction == TB_MIDI_INPUT ? api->source(index) : api->destination(index);
}

static unsigned long endpoint_count(const core_midi *api, tb_midi_direction direction)
{
    (void)api->run_loop(*api->default_mode, 0.0, 0);
    return direction == TB_MIDI_INPUT ? api->source_count() : api->destination_count();
}

/* A device that was unplugged is remembered, and is offline. */
static bool is_there(const core_midi *api, cm_object endpoint)
{
    int32_t offline = 0;
    return endpoint != 0 &&
           (api->get_integer(endpoint, *api->offline, &offline) != 0 || offline == 0);
}

static void id_of(const core_midi *api, cm_object endpoint, const char *name, char *id)
{
    int32_t unique = 0;
    if (api->get_integer(endpoint, *api->unique_id, &unique) != 0)
    {
        (void)tb_fmt_buffer(id, TB_MIDI_NAME_SIZE, "%s", name);
        return;
    }
    (void)tb_fmt_buffer(id, TB_MIDI_NAME_SIZE, "%d", unique);
}

static size_t core_list(void *native, tb_midi_direction direction, tb_midi_port_info *ports,
                        size_t room)
{
    const core_midi *const api = (const core_midi *)native;
    const unsigned long total = endpoint_count(api, direction);
    size_t count = 0;
    for (unsigned long index = 0; index < total; index++)
    {
        const cm_object endpoint = endpoint_at(api, direction, index);
        char name[TB_MIDI_NAME_SIZE] = {0};
        char id[TB_MIDI_NAME_SIZE] = {0};
        if (is_there(api, endpoint))
        {
            core_name(api, endpoint, name);
            id_of(api, endpoint, name, id);
            tb_midi_list_port(ports, room, &count, name, 0, id);
        }
    }
    return count;
}

/* The endpoint that an id is of, or 0. */
static cm_object find_endpoint(const core_midi *api, tb_midi_direction direction, const char *given)
{
    const unsigned long total = endpoint_count(api, direction);
    for (unsigned long index = 0; index < total; index++)
    {
        const cm_object endpoint = endpoint_at(api, direction, index);
        char name[TB_MIDI_NAME_SIZE] = {0};
        char id[TB_MIDI_NAME_SIZE] = {0};
        if (is_there(api, endpoint))
        {
            core_name(api, endpoint, name);
            id_of(api, endpoint, name, id);
            if (tb_str_equal(id, given))
            {
                return endpoint;
            }
        }
    }
    return 0;
}

static void on_packets(const void *packets, void *context, void *connection)
{
    const core_port *const port = (const core_port *)context;
    const uint64_t now = tb_platform_clock_nanoseconds();
    const uint8_t *packet = (const uint8_t *)packets + LIST_START;
    uint32_t count = 0;
    (void)connection;
    memcpy(&count, packets, sizeof(count));
    for (uint32_t index = 0; index < count; index++)
    {
        uint16_t length = 0;
        memcpy(&length, packet + PACKET_TIME, sizeof(length));
        if (length > 0)
        {
            port->receive(port->receiver, packet + PACKET_START, length, now);
        }
        packet += PACKET_START + (size_t)length;
#if defined(__aarch64__)
        /* Packets begin at whole words there, and follow one another directly on Intel's. */
        packet += (4 - ((uintptr_t)packet & 3)) & 3;
#endif
    }
}

static void core_close_port(void *native, void *given)
{
    core_port *const port = (core_port *)given;
    (void)native;
    if (port->port != 0)
    {
        if (port->direction == TB_MIDI_INPUT)
        {
            (void)port->api->disconnect(port->port, port->peer);
        }
        (void)port->api->port_dispose(port->port);
    }
    tb_free(port);
}

static tb_midi_result core_open(void *native, tb_midi_direction direction, const char *id,
                                tb_midi_receive *receive, void *receiver, void **port,
                                tb_midi_error *error)
{
    const core_midi *const api = (const core_midi *)native;
    const cm_object peer = find_endpoint(api, direction, id);
    if (peer == 0)
    {
        return tb_midi_fail(error, TB_MIDI_NOT_FOUND, "no MIDI device has the id \"%s\"", id);
    }
    core_port *const made = (core_port *)tb_calloc(1, sizeof(*made));
    made->api = api;
    made->peer = peer;
    made->direction = direction;
    made->receive = receive;
    made->receiver = receiver;
    cm_status status =
        direction == TB_MIDI_INPUT
            ? api->input_create(api->client, api->name, on_packets, made, &made->port)
            : api->output_create(api->client, api->name, &made->port);
    if (status == 0 && direction == TB_MIDI_INPUT)
    {
        status = api->connect(made->port, peer, NULL);
    }
    if (status != 0)
    {
        core_close_port(native, made);
        return tb_midi_fail(error, TB_MIDI_FAILED,
                            "Core MIDI did not open the device \"%s\" (error %d)", id, (int)status);
    }
    *port = made;
    return TB_MIDI_OK;
}

static bool core_is_alive(void *native, void *given)
{
    const core_midi *const api = (const core_midi *)native;
    const core_port *const port = (const core_port *)given;
    const unsigned long total = endpoint_count(api, port->direction);
    for (unsigned long index = 0; index < total; index++)
    {
        if (endpoint_at(api, port->direction, index) == port->peer)
        {
            return is_there(api, port->peer);
        }
    }
    return false;
}

static tb_midi_result core_send(void *native, void *given, const uint8_t *bytes, size_t length)
{
    const core_port *const port = (const core_port *)given;
    /* A list of one packet, whose time of 0 is now. */
    uint32_t list[(LIST_START + PACKET_START + TB_MIDI_MOST_EXCLUSIVE + 2) / 4 + 1] = {1};
    uint8_t *const packet = (uint8_t *)list + LIST_START;
    const uint16_t size = (uint16_t)length;
    (void)native;
    TB_ASSERT(length <= TB_MIDI_MOST_EXCLUSIVE + 2);
    memcpy(packet + PACKET_TIME, &size, sizeof(size));
    memcpy(packet + PACKET_START, bytes, length);
    return port->api->send(port->port, port->peer, list) == 0 ? TB_MIDI_OK : TB_MIDI_FAILED;
}

static void core_close(void *native)
{
    core_midi *const api = (core_midi *)native;
    if (api->client != 0)
    {
        (void)api->client_dispose(api->client);
    }
    if (api->name != NULL)
    {
        api->release(api->name);
    }
    tb_library_close(api->midi);
    tb_library_close(api->foundation);
    tb_free(api);
}

static const tb_midi_backend core_backend = {
    .close_system = core_close,
    .list = core_list,
    .open_port = core_open,
    .close_port = core_close_port,
    .is_alive = core_is_alive,
    .send = core_send,
};

static bool load(core_midi *api, tb_library_error *why)
{
    const tb_library_binding midi[] = {
        {"MIDIClientCreate", (tb_library_function *)&api->client_create, true},
        {"MIDIClientDispose", (tb_library_function *)&api->client_dispose, true},
        {"MIDIGetNumberOfSources", (tb_library_function *)&api->source_count, true},
        {"MIDIGetNumberOfDestinations", (tb_library_function *)&api->destination_count, true},
        {"MIDIGetSource", (tb_library_function *)&api->source, true},
        {"MIDIGetDestination", (tb_library_function *)&api->destination, true},
        {"MIDIObjectGetStringProperty", (tb_library_function *)&api->get_string, true},
        {"MIDIObjectGetIntegerProperty", (tb_library_function *)&api->get_integer, true},
        {"MIDIInputPortCreate", (tb_library_function *)&api->input_create, true},
        {"MIDIOutputPortCreate", (tb_library_function *)&api->output_create, true},
        {"MIDIPortDispose", (tb_library_function *)&api->port_dispose, true},
        {"MIDIPortConnectSource", (tb_library_function *)&api->connect, true},
        {"MIDIPortDisconnectSource", (tb_library_function *)&api->disconnect, true},
        {"MIDISend", (tb_library_function *)&api->send, true},
    };
    const tb_library_binding foundation[] = {
        {"CFStringCreateWithCString", (tb_library_function *)&api->string_create, true},
        {"CFStringGetCString", (tb_library_function *)&api->string_get, true},
        {"CFRelease", (tb_library_function *)&api->release, true},
        {"CFRunLoopRunInMode", (tb_library_function *)&api->run_loop, true},
    };
    void *display_name = NULL;
    void *unique_id = NULL;
    void *offline = NULL;
    void *default_mode = NULL;
    const bool is_loaded =
        tb_library_open("CoreMIDI.framework/CoreMIDI", TB_LIBRARY_SEARCH_SYSTEM, &api->midi, why) ==
            TB_LIBRARY_OK &&
        tb_library_open("CoreFoundation.framework/CoreFoundation", TB_LIBRARY_SEARCH_SYSTEM,
                        &api->foundation, why) == TB_LIBRARY_OK &&
        tb_library_bind(api->midi, midi, COUNT_OF(midi), why) == TB_LIBRARY_OK &&
        tb_library_bind(api->foundation, foundation, COUNT_OF(foundation), why) == TB_LIBRARY_OK &&
        tb_library_find_data(api->midi, "kMIDIPropertyDisplayName", &display_name, why) ==
            TB_LIBRARY_OK &&
        tb_library_find_data(api->midi, "kMIDIPropertyUniqueID", &unique_id, why) ==
            TB_LIBRARY_OK &&
        tb_library_find_data(api->midi, "kMIDIPropertyOffline", &offline, why) == TB_LIBRARY_OK &&
        tb_library_find_data(api->foundation, "kCFRunLoopDefaultMode", &default_mode, why) ==
            TB_LIBRARY_OK;
    api->display_name = (const cf_string *)display_name;
    api->unique_id = (const cf_string *)unique_id;
    api->offline = (const cf_string *)offline;
    api->default_mode = (const cf_string *)default_mode;
    return is_loaded;
}

tb_midi_result tb_midi_system_open(const tb_allocator *allocator, tb_midi_system **system,
                                   tb_midi_error *error)
{
    TB_ASSERT(system != NULL);
    core_midi *const api = (core_midi *)tb_calloc(1, sizeof(*api));
    tb_library_error why = TB_LIBRARY_ERROR_INIT;
    *system = NULL;
    if (!load(api, &why))
    {
        /* coverage-off: the frameworks are part of every macOS */
        core_close(api);
        return tb_midi_fail(error, TB_MIDI_UNAVAILABLE, "%s", why.message);
        /* coverage-on */
    }
    api->name = api->string_create(NULL, "badger", CF_UTF8);
    const cm_status status = api->client_create(api->name, NULL, NULL, &api->client);
    if (status != 0)
    {
        /* coverage-off: only where the system's MIDI server does not run */
        api->client = 0;
        core_close(api);
        return tb_midi_fail(error, TB_MIDI_UNAVAILABLE,
                            "the system's MIDI server did not answer (error %d)", (int)status);
        /* coverage-on */
    }
    *system = tb_midi_system_create(&core_backend, api, allocator);
    return TB_MIDI_OK;
}
