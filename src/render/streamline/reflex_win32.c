/* NVIDIA Reflex on Direct3D 12, through NVIDIA Streamline
 * (streamline_session.h): the driver holds each frame back until the GPU is
 * about to be free for it, by the places every frame is marked at. */
#include "badger/latency.h"

#include "streamline_abi.h"
#include "streamline_session.h"

#include "badger/fmt.h"
#include "badger/memory.h"
#include "badger/thread.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#define TB_REFLEX_MICROSECONDS 1e6

typedef struct tb_reflex
{
    tb_streamline *session;
    tb_sl_reflex_options_function *set_options;
    tb_sl_reflex_sleep_function *sleep;
    tb_sl_reflex_state_function *get_state;
    tb_sl_pcl_marker_function *set_marker;
    void *token; /* of `frame` */
    uint64_t frame;
    tb_sl_reflex_state state; /* read into; large, so kept */
} tb_reflex;

/* NVIDIA's latency tools post a message to the program now and then, as if it
 * were input, and learn from a marker which frame picked it up. A hook on the
 * thread that draws, which reads the events of a program with one thread, sees
 * it go by. Windows gives a hook nothing to know its owner by; Streamline
 * serves one renderer, so there is one owner. */
static struct
{
    tb_reflex *reflex; /* NULL for none */
    HHOOK hook;
    UINT message;
} tb_reflex_ping;

static LRESULT CALLBACK tb_reflex_see_message(int code, WPARAM removed, LPARAM pointer)
{
    const MSG *const message = (const MSG *)pointer;
    const tb_reflex *const reflex = tb_reflex_ping.reflex;

    if (code == HC_ACTION && removed == PM_REMOVE && reflex != NULL && reflex->token != NULL &&
        message->message == tb_reflex_ping.message)
    {
        /* coverage-off: only NVIDIA's tools post it */
        (void)reflex->set_marker(TB_SL_MARKER_PING, reflex->token);
        /* coverage-on */
    }
    return CallNextHookEx(NULL, code, removed, pointer);
}

static void tb_reflex_watch_for_pings(tb_reflex *reflex)
{
    tb_sl_pcl_state state = {.base = TB_SL_PCL_STATE_BASE};
    void *get_state = NULL;

    if (tb_streamline_find(reflex->session, TB_SL_FEATURE_PCL, "slPCLGetState", &get_state) !=
            TB_SL_OK ||
        ((tb_sl_pcl_state_function *)(uintptr_t)get_state)(&state) != TB_SL_OK ||
        state.message == 0)
    {
        return;
    }
    tb_reflex_ping.reflex = reflex;
    tb_reflex_ping.message = state.message;
    tb_reflex_ping.hook = SetWindowsHookExW(WH_GETMESSAGE, tb_reflex_see_message, NULL,
                                            (DWORD)tb_thread_current_id());
}

static bool tb_reflex_available(tb_rhi_device *device, tb_latency_error *error)
{
    return tb_streamline_available(device, error->message, sizeof(error->message));
}

static void tb_reflex_set_mode(void *state, tb_latency_mode mode)
{
    static const uint32_t modes[] = {TB_ENTRY(TB_LATENCY_OFF, TB_SL_REFLEX_OFF),
                                     TB_ENTRY(TB_LATENCY_ON, TB_SL_REFLEX_LOW_LATENCY),
                                     TB_ENTRY(TB_LATENCY_BOOST, TB_SL_REFLEX_BOOST)};
    const tb_reflex *const reflex = (const tb_reflex *)state;
    const tb_sl_reflex_options options = {.base = TB_SL_REFLEX_OPTIONS_BASE, .mode = modes[mode]};

    (void)reflex->set_options(&options);
    tb_streamline_set_paced(reflex->session, mode != TB_LATENCY_OFF);
}

static bool tb_reflex_fail(tb_latency_error *error, const char *what, int result)
{
    return tb_streamline_fail(error->message, sizeof(error->message), what, result);
}

static bool tb_reflex_read(tb_reflex *reflex)
{
    reflex->state.base = TB_LITERAL(tb_sl_base) TB_SL_REFLEX_STATE_BASE;
    return reflex->get_state(&reflex->state) == TB_SL_OK;
}

static bool tb_reflex_start(tb_reflex *reflex, tb_latency_error *error)
{
    static const struct
    {
        uint32_t feature;
        const char *name;
    } needed[] = {{TB_SL_FEATURE_REFLEX, "slReflexSetOptions"},
                  {TB_SL_FEATURE_REFLEX, "slReflexSleep"},
                  {TB_SL_FEATURE_REFLEX, "slReflexGetState"},
                  {TB_SL_FEATURE_PCL, "slPCLSetMarker"}};
    void *found[sizeof(needed) / sizeof(needed[0])] = {0};
    int result = tb_streamline_supports(reflex->session, TB_SL_FEATURE_REFLEX);

    if (result != TB_SL_OK)
    {
        return tb_reflex_fail(error, "slIsFeatureSupported", result);
    }
    for (size_t index = 0; index < sizeof(needed) / sizeof(needed[0]); index++)
    {
        result = tb_streamline_find(reflex->session, needed[index].feature, needed[index].name,
                                    &found[index]);
        if (result != TB_SL_OK)
        {
            return tb_reflex_fail(error, needed[index].name, result);
        }
    }
    reflex->set_options = (tb_sl_reflex_options_function *)(uintptr_t)found[0];
    reflex->sleep = (tb_sl_reflex_sleep_function *)(uintptr_t)found[1];
    reflex->get_state = (tb_sl_reflex_state_function *)(uintptr_t)found[2];
    reflex->set_marker = (tb_sl_pcl_marker_function *)(uintptr_t)found[3];
    if (!tb_reflex_read(reflex) || !reflex->state.available)
    {
        (void)tb_fmt_buffer(error->message, sizeof(error->message),
                            "the graphics driver does not offer it for this GPU");
        return false;
    }
    return true;
}

static void tb_reflex_destroy(void *state)
{
    tb_reflex *const reflex = (tb_reflex *)state;

    if (tb_reflex_ping.reflex == reflex)
    {
        if (tb_reflex_ping.hook != NULL)
        {
            (void)UnhookWindowsHookEx(tb_reflex_ping.hook);
        }
        tb_reflex_ping.reflex = NULL;
        tb_reflex_ping.hook = NULL;
    }
    if (reflex->set_options != NULL)
    {
        tb_reflex_set_mode(reflex, TB_LATENCY_OFF);
    }
    tb_streamline_release(reflex->session);
    tb_free(reflex);
}

static bool tb_reflex_create(tb_rhi_device *device, struct tb_log *log, void **state,
                             tb_latency_error *error)
{
    *state = NULL;
    tb_streamline *const session =
        tb_streamline_acquire(device, log, error->message, sizeof(error->message));
    if (session == NULL)
    {
        return false;
    }
    tb_reflex *const reflex = (tb_reflex *)tb_calloc(1, sizeof(*reflex));
    reflex->session = session;
    if (!tb_reflex_start(reflex, error))
    {
        tb_reflex_destroy(reflex);
        return false;
    }
    /* The driver is told a mode at least once, even if it is off. */
    tb_reflex_set_mode(reflex, TB_LATENCY_OFF);
    tb_reflex_watch_for_pings(reflex);
    *state = reflex;
    return true;
}

static void tb_reflex_sleep(void *state, uint64_t frame)
{
    tb_reflex *const reflex = (tb_reflex *)state;

    if (tb_streamline_token(reflex->session, frame, &reflex->token) != TB_SL_OK)
    {
        reflex->token = NULL;
        return;
    }
    reflex->frame = frame;
    (void)reflex->sleep(reflex->token);
}

/* The engine's markers are Streamline's first, in their order. */
static void tb_reflex_mark(void *state, uint64_t frame, tb_latency_marker marker)
{
    const tb_reflex *const reflex = (const tb_reflex *)state;

    if (reflex->token != NULL && reflex->frame == frame)
    {
        (void)reflex->set_marker((uint32_t)marker, reflex->token);
    }
}

static double tb_reflex_seconds(uint64_t from, uint64_t to)
{
    return to > from ? (double)(to - from) / TB_REFLEX_MICROSECONDS : 0.0;
}

static bool tb_reflex_report(void *state, tb_latency_report *report)
{
    tb_reflex *const reflex = (tb_reflex *)state;
    const tb_sl_reflex_report *last = NULL;

    if (!tb_reflex_read(reflex) || !reflex->state.reported)
    {
        return false;
    }
    for (size_t index = 0; index < TB_SL_REFLEX_REPORTS; index++)
    {
        const tb_sl_reflex_report *const each = &reflex->state.reports[index];
        if (each->simulation_start != 0 && each->gpu_end > each->simulation_start &&
            (last == NULL || each->frame > last->frame))
        {
            last = each;
        }
    }
    if (last == NULL)
    {
        return false;
    }
    *report = TB_LITERAL(tb_latency_report){
        .frame = last->frame,
        .submit_seconds = tb_reflex_seconds(last->simulation_start, last->submit_end),
        .gpu_seconds = (double)last->gpu_active_microseconds / TB_REFLEX_MICROSECONDS,
        .complete_seconds = tb_reflex_seconds(last->simulation_start, last->gpu_end)};
    return true;
}

const tb_latency_reducer *tb_latency_reflex(void)
{
    static const tb_latency_reducer reflex = {.name = "reflex",
                                              .title = "NVIDIA Reflex",
                                              .version = 1,
                                              .available = tb_reflex_available,
                                              .create = tb_reflex_create,
                                              .destroy = tb_reflex_destroy,
                                              .set_mode = tb_reflex_set_mode,
                                              .sleep = tb_reflex_sleep,
                                              .mark = tb_reflex_mark,
                                              .report = tb_reflex_report};
    return &reflex;
}
