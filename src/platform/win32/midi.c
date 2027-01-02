/* Windows MIDI: the multimedia API, winmm.dll, loaded at run time. Every device of every version of
 * Windows is there, and its driver's thread calls this program as soon as a message comes. */
#include "../../midi/midi_port.h"

#include "badger/assert.h"
#include "badger/fmt.h"
#include "badger/language.h"
#include "badger/library.h"
#include "badger/memory.h"
#include "badger/platform.h"
#include "badger/str.h"
#include "badger/utf8.h"

#include "com.h"
#include <windows.h>

#include <mmsystem.h>

#include <string.h>

#define EXCLUSIVE_BUFFERS 4
#define EXCLUSIVE_BYTES 512
#define MOST_DEVICES 64
#define SEND_PATIENCE_MILLISECONDS 2000

typedef struct winmm
{
    tb_library *library;
    UINT(WINAPI *in_count)(void);
    UINT(WINAPI *out_count)(void);
    MMRESULT(WINAPI *in_caps)(UINT_PTR device, LPMIDIINCAPSW caps, UINT size);
    MMRESULT(WINAPI *out_caps)(UINT_PTR device, LPMIDIOUTCAPSW caps, UINT size);
    MMRESULT(WINAPI *in_open)
    (LPHMIDIIN handle, UINT device, DWORD_PTR callback, DWORD_PTR context, DWORD flags);
    MMRESULT(WINAPI *in_start)(HMIDIIN handle);
    MMRESULT(WINAPI *in_reset)(HMIDIIN handle);
    MMRESULT(WINAPI *in_close)(HMIDIIN handle);
    MMRESULT(WINAPI *in_prepare)(HMIDIIN handle, LPMIDIHDR header, UINT size);
    MMRESULT(WINAPI *in_unprepare)(HMIDIIN handle, LPMIDIHDR header, UINT size);
    MMRESULT(WINAPI *in_add)(HMIDIIN handle, LPMIDIHDR header, UINT size);
    MMRESULT(WINAPI *out_open)
    (LPHMIDIOUT handle, UINT device, DWORD_PTR callback, DWORD_PTR context, DWORD flags);
    MMRESULT(WINAPI *out_reset)(HMIDIOUT handle);
    MMRESULT(WINAPI *out_close)(HMIDIOUT handle);
    MMRESULT(WINAPI *out_short)(HMIDIOUT handle, DWORD message);
    MMRESULT(WINAPI *out_long)(HMIDIOUT handle, LPMIDIHDR header, UINT size);
    MMRESULT(WINAPI *out_prepare)(HMIDIOUT handle, LPMIDIHDR header, UINT size);
    MMRESULT(WINAPI *out_unprepare)(HMIDIOUT handle, LPMIDIHDR header, UINT size);
} winmm;

typedef struct winmm_port
{
    const winmm *api;
    HMIDIIN in;
    HMIDIOUT out;
    tb_midi_receive *receive;
    void *receiver;
    char id[TB_MIDI_NAME_SIZE];
    tb_midi_direction direction;
    tb_platform_atomic_u32 is_closing;
    tb_platform_atomic_u32 is_closed; /* By the driver, as when a device is unplugged. */
    MIDIHDR headers[EXCLUSIVE_BUFFERS];
    char buffers[EXCLUSIVE_BUFFERS][EXCLUSIVE_BYTES];
} winmm_port;

static bool device_name(const winmm *api, tb_midi_direction direction, UINT device, char *name)
{
    MIDIINCAPSW in = {0};
    MIDIOUTCAPSW out = {0};
    const bool is_input = direction == TB_MIDI_INPUT;
    const MMRESULT result =
        is_input ? api->in_caps(device, &in, sizeof(in)) : api->out_caps(device, &out, sizeof(out));
    const WCHAR *const wide = is_input ? in.szPname : out.szPname;
    size_t length = 0;
    size_t written = 0;
    while (length < MAXPNAMELEN && wide[length] != L'\0')
    {
        length++;
    }
    if (result != MMSYSERR_NOERROR ||
        !tb_utf8_from_utf16((const uint16_t *)wide, length, name, TB_MIDI_NAME_SIZE - 1, &written))
    {
        return false;
    }
    name[written] = '\0';
    return true;
}

static size_t winmm_list(void *native, tb_midi_direction direction, tb_midi_port_info *ports,
                         size_t room)
{
    const winmm *const api = (const winmm *)native;
    char (*const names)[TB_MIDI_NAME_SIZE] =
        (char (*)[TB_MIDI_NAME_SIZE])tb_calloc(MOST_DEVICES, sizeof(*names));
    const UINT devices = direction == TB_MIDI_INPUT ? api->in_count() : api->out_count();
    size_t count = 0;
    for (UINT device = 0; device < devices && device < MOST_DEVICES; device++)
    {
        size_t same = 0;
        if (!device_name(api, direction, device, names[device]))
        {
            names[device][0] = '\0';
        }
        for (UINT other = 0; other < device; other++)
        {
            same += tb_str_equal(names[other], names[device]) ? 1 : 0;
        }
        tb_midi_list_port(ports, room, &count, names[device], same, NULL);
    }
    tb_free(names);
    return count;
}

/* The number of the device that an id is of now; the numbers change as devices come and go. */
static bool find_device(const winmm *api, tb_midi_direction direction, const char *id, UINT *device)
{
    tb_midi_port_info *const ports = (tb_midi_port_info *)tb_calloc(MOST_DEVICES, sizeof(*ports));
    const size_t count = winmm_list((void *)(uintptr_t)api, direction, ports, MOST_DEVICES);
    bool is_found = false;
    for (size_t index = 0; index < count && index < MOST_DEVICES && !is_found; index++)
    {
        is_found = tb_str_equal(ports[index].id, id);
        *device = (UINT)index;
    }
    tb_free(ports);
    return is_found;
}

static void CALLBACK on_input(HMIDIIN handle, UINT what, DWORD_PTR context, DWORD_PTR first,
                              DWORD_PTR second)
{
    winmm_port *const port = (winmm_port *)context;
    const uint64_t now = tb_platform_clock_nanoseconds();
    (void)second;
    if (what == MIM_DATA || what == MIM_MOREDATA)
    {
        const uint8_t bytes[3] = {(uint8_t)first, (uint8_t)(first >> 8), (uint8_t)(first >> 16)};
        tb_midi_parser parser = TB_ZERO;
        tb_midi_message unused = TB_ZERO;
        size_t length = 1;
        /* Three bytes come of every message, and some are of fewer. */
        while (!tb_midi_parser_take(&parser, bytes[length - 1], now, &unused) && length < 3)
        {
            length++;
        }
        port->receive(port->receiver, bytes, length, now);
    }
    else if (what == MIM_LONGDATA)
    {
        MIDIHDR *const header = (MIDIHDR *)first;
        if (header->dwBytesRecorded > 0)
        {
            port->receive(port->receiver, (const uint8_t *)header->lpData, header->dwBytesRecorded,
                          now);
        }
        if (tb_platform_atomic_u32_load(&port->is_closing) == 0)
        {
            (void)port->api->in_add(handle, header, sizeof(*header));
        }
    }
    else if (what == MIM_CLOSE)
    {
        tb_platform_atomic_u32_store(&port->is_closed, 1);
    }
}

static void CALLBACK on_output(HMIDIOUT handle, UINT what, DWORD_PTR context, DWORD_PTR first,
                               DWORD_PTR second)
{
    winmm_port *const port = (winmm_port *)context;
    (void)handle;
    (void)first;
    (void)second;
    if (what == MOM_CLOSE)
    {
        tb_platform_atomic_u32_store(&port->is_closed, 1);
    }
}

static tb_midi_result result_of(MMRESULT result)
{
    if (result == MMSYSERR_NOERROR)
    {
        return TB_MIDI_OK;
    }
    if (result == MMSYSERR_ALLOCATED)
    {
        return TB_MIDI_BUSY;
    }
    return result == MMSYSERR_NODRIVER || result == MMSYSERR_BADDEVICEID ? TB_MIDI_GONE
                                                                         : TB_MIDI_FAILED;
}

static MMRESULT open_input(winmm_port *port, UINT device)
{
    const winmm *const api = port->api;
    MMRESULT result =
        api->in_open(&port->in, device, (DWORD_PTR)on_input, (DWORD_PTR)port, CALLBACK_FUNCTION);
    if (result != MMSYSERR_NOERROR)
    {
        port->in = NULL;
        return result;
    }
    for (size_t index = 0; index < EXCLUSIVE_BUFFERS && result == MMSYSERR_NOERROR; index++)
    {
        port->headers[index].lpData = port->buffers[index];
        port->headers[index].dwBufferLength = EXCLUSIVE_BYTES;
        result = api->in_prepare(port->in, &port->headers[index], sizeof(MIDIHDR));
        if (result == MMSYSERR_NOERROR)
        {
            result = api->in_add(port->in, &port->headers[index], sizeof(MIDIHDR));
        }
    }
    return result == MMSYSERR_NOERROR ? api->in_start(port->in) : result;
}

static void winmm_close_port(void *native, void *given)
{
    winmm_port *const port = (winmm_port *)given;
    const winmm *const api = port->api;
    (void)native;
    tb_platform_atomic_u32_store(&port->is_closing, 1);
    if (port->in != NULL)
    {
        (void)api->in_reset(port->in);
        for (size_t index = 0; index < EXCLUSIVE_BUFFERS; index++)
        {
            (void)api->in_unprepare(port->in, &port->headers[index], sizeof(MIDIHDR));
        }
        (void)api->in_close(port->in);
    }
    if (port->out != NULL)
    {
        (void)api->out_reset(port->out);
        (void)api->out_close(port->out);
    }
    tb_free(port);
}

static tb_midi_result winmm_open(void *native, tb_midi_direction direction, const char *id,
                                 tb_midi_receive *receive, void *receiver, void **port,
                                 tb_midi_error *error)
{
    const winmm *const api = (const winmm *)native;
    UINT device = 0;
    if (!find_device(api, direction, id, &device))
    {
        return tb_midi_fail(error, TB_MIDI_NOT_FOUND, "no MIDI device is named \"%s\"", id);
    }
    winmm_port *const made = (winmm_port *)tb_calloc(1, sizeof(*made));
    made->api = api;
    made->direction = direction;
    made->receive = receive;
    made->receiver = receiver;
    (void)tb_fmt_buffer(made->id, sizeof(made->id), "%s", id);
    const MMRESULT result = direction == TB_MIDI_INPUT
                                ? open_input(made, device)
                                : api->out_open(&made->out, device, (DWORD_PTR)on_output,
                                                (DWORD_PTR)made, CALLBACK_FUNCTION);
    if (result != MMSYSERR_NOERROR)
    {
        made->out = NULL;
        winmm_close_port(native, made);
        return result == MMSYSERR_ALLOCATED
                   ? tb_midi_fail(error, TB_MIDI_BUSY,
                                  "another program has the MIDI device \"%s\": close it there", id)
                   : tb_midi_fail(error, TB_MIDI_FAILED,
                                  "Windows did not open the MIDI device \"%s\" (error %u)", id,
                                  (unsigned)result);
    }
    *port = made;
    return TB_MIDI_OK;
}

static bool winmm_is_alive(void *native, void *given)
{
    const winmm_port *const port = (const winmm_port *)given;
    UINT device = 0;
    return tb_platform_atomic_u32_load(&port->is_closed) == 0 &&
           find_device((const winmm *)native, port->direction, port->id, &device);
}

static tb_midi_result send_long(const winmm_port *port, const uint8_t *bytes, size_t length)
{
    const winmm *const api = port->api;
    char copy[TB_MIDI_MOST_EXCLUSIVE + 2] = {0};
    MIDIHDR header = {0};
    TB_ASSERT(length <= sizeof(copy));
    memcpy(copy, bytes, length);
    header.lpData = copy;
    header.dwBufferLength = (DWORD)length;
    header.dwBytesRecorded = (DWORD)length;
    MMRESULT result = api->out_prepare(port->out, &header, sizeof(header));
    if (result != MMSYSERR_NOERROR)
    {
        return result_of(result);
    }
    result = api->out_long(port->out, &header, sizeof(header));
    /* The driver has the bytes until it has sent them. */
    for (unsigned waited = 0;
         api->out_unprepare(port->out, &header, sizeof(header)) == MIDIERR_STILLPLAYING; waited++)
    {
        if (waited == SEND_PATIENCE_MILLISECONDS)
        {
            (void)api->out_reset(port->out);
        }
        tb_platform_sleep(1000000);
    }
    return result_of(result);
}

static tb_midi_result winmm_send(void *native, void *given, const uint8_t *bytes, size_t length)
{
    const winmm_port *const port = (const winmm_port *)given;
    DWORD message = 0;
    (void)native;
    if (tb_platform_atomic_u32_load(&port->is_closed) != 0)
    {
        return TB_MIDI_GONE;
    }
    if (length > TB_MIDI_MOST_BYTES)
    {
        return send_long(port, bytes, length);
    }
    for (size_t index = 0; index < length; index++)
    {
        message |= (DWORD)bytes[index] << (8 * index);
    }
    return result_of(port->api->out_short(port->out, message));
}

static void winmm_close(void *native)
{
    winmm *const api = (winmm *)native;
    tb_library_close(api->library);
    tb_free(api);
}

static const tb_midi_backend winmm_backend = {
    .close_system = winmm_close,
    .list = winmm_list,
    .open_port = winmm_open,
    .close_port = winmm_close_port,
    .is_alive = winmm_is_alive,
    .send = winmm_send,
};

tb_midi_result tb_midi_system_open(const tb_allocator *allocator, tb_midi_system **system,
                                   tb_midi_error *error)
{
    TB_ASSERT(system != NULL);
    winmm *const api = (winmm *)tb_calloc(1, sizeof(*api));
    tb_library_error why = TB_LIBRARY_ERROR_INIT;
    const tb_library_binding bindings[] = {
        {"midiInGetNumDevs", (tb_library_function *)&api->in_count, true},
        {"midiOutGetNumDevs", (tb_library_function *)&api->out_count, true},
        {"midiInGetDevCapsW", (tb_library_function *)&api->in_caps, true},
        {"midiOutGetDevCapsW", (tb_library_function *)&api->out_caps, true},
        {"midiInOpen", (tb_library_function *)&api->in_open, true},
        {"midiInStart", (tb_library_function *)&api->in_start, true},
        {"midiInReset", (tb_library_function *)&api->in_reset, true},
        {"midiInClose", (tb_library_function *)&api->in_close, true},
        {"midiInPrepareHeader", (tb_library_function *)&api->in_prepare, true},
        {"midiInUnprepareHeader", (tb_library_function *)&api->in_unprepare, true},
        {"midiInAddBuffer", (tb_library_function *)&api->in_add, true},
        {"midiOutOpen", (tb_library_function *)&api->out_open, true},
        {"midiOutReset", (tb_library_function *)&api->out_reset, true},
        {"midiOutClose", (tb_library_function *)&api->out_close, true},
        {"midiOutShortMsg", (tb_library_function *)&api->out_short, true},
        {"midiOutLongMsg", (tb_library_function *)&api->out_long, true},
        {"midiOutPrepareHeader", (tb_library_function *)&api->out_prepare, true},
        {"midiOutUnprepareHeader", (tb_library_function *)&api->out_unprepare, true},
    };
    *system = NULL;
    if (tb_library_open("winmm.dll", TB_LIBRARY_SEARCH_SYSTEM, &api->library, &why) !=
            TB_LIBRARY_OK ||
        tb_library_bind(api->library, bindings, sizeof(bindings) / sizeof(bindings[0]), &why) !=
            TB_LIBRARY_OK)
    {
        /* coverage-off: winmm.dll is part of every Windows that the engine runs on. */
        winmm_close(api);
        return tb_midi_fail(error, TB_MIDI_UNAVAILABLE, "%s", why.message);
        /* coverage-on */
    }
    *system = tb_midi_system_create(&winmm_backend, api, allocator);
    return TB_MIDI_OK;
}
