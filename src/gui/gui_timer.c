/* Timers: functions a GUI calls from its update, once after a time or again
 * and again, after Tk's `after`. They are how a panel does a little work
 * each update (a thumbnail loaded, a value read again) without its
 * application calling it every frame. */
#include "gui_internal.h"

#include "badger/assert.h"
#include "badger/memory.h"

/* Slots a GUI's first timers are given, doubled when they are all taken. */
#define TB_GUI_TIMER_FIRST 8u

struct tb_gui_timer_slot
{
    bool active;
    bool repeats;
    /* Made during the update that is running its timers: it waits for the
     * next one. */
    bool fresh;
    uint32_t generation;
    double period; /* seconds between two calls, or before the one call */
    double waited; /* seconds since it was made or last called */
    tb_gui_timer_function *function;
    void *user;
};

static tb_gui_timer_slot *tb_gui_timer_of(tb_gui_timer timer)
{
    if (timer.gui == NULL || timer.index >= timer.gui->timer_capacity)
    {
        return NULL;
    }
    tb_gui_timer_slot *const slot = &timer.gui->timers[timer.index];
    return slot->active && slot->generation == timer.generation ? slot : NULL;
}

static tb_gui_timer tb_gui_timer_make(tb_gui *gui, double seconds, bool repeats,
                                      tb_gui_timer_function *function, void *user)
{
    size_t index = 0;

    TB_ASSERT(gui != NULL);
    TB_ASSERT(function != NULL);
    while (index < gui->timer_capacity && gui->timers[index].active)
    {
        index++;
    }
    if (index == gui->timer_capacity)
    {
        const size_t grown =
            gui->timer_capacity == 0 ? TB_GUI_TIMER_FIRST : gui->timer_capacity * 2;
        gui->timers = (tb_gui_timer_slot *)tb_blocks_realloc_array(&gui->blocks, gui->timers, grown,
                                                                   sizeof(*gui->timers));
        for (size_t at = gui->timer_capacity; at < grown; at++)
        {
            gui->timers[at] = TB_LITERAL(tb_gui_timer_slot){.generation = 1u};
        }
        gui->timer_capacity = grown;
    }
    tb_gui_timer_slot *const slot = &gui->timers[index];
    const uint32_t generation = slot->generation;
    *slot = TB_LITERAL(tb_gui_timer_slot){.active = true,
                                          .repeats = repeats,
                                          .fresh = gui->timers_running,
                                          .generation = generation,
                                          .period = seconds > 0.0 ? seconds : 0.0,
                                          .function = function,
                                          .user = user};
    gui->timer_count++;
    return TB_LITERAL(tb_gui_timer){gui, (uint32_t)index, generation};
}

tb_gui_timer tb_gui_after(tb_gui *gui, double seconds, tb_gui_timer_function *function, void *user)
{
    return tb_gui_timer_make(gui, seconds, false, function, user);
}

tb_gui_timer tb_gui_every(tb_gui *gui, double seconds, tb_gui_timer_function *function, void *user)
{
    return tb_gui_timer_make(gui, seconds, true, function, user);
}

bool tb_gui_timer_running(tb_gui_timer timer)
{
    return tb_gui_timer_of(timer) != NULL;
}

bool tb_gui_timer_cancel(tb_gui_timer timer)
{
    tb_gui_timer_slot *const slot = tb_gui_timer_of(timer);

    if (slot == NULL)
    {
        return false;
    }
    slot->active = false;
    slot->generation++;
    timer.gui->timer_count--;
    return true;
}

size_t tb_gui_timer_count(const tb_gui *gui)
{
    TB_ASSERT(gui != NULL);
    return gui->timer_count;
}

void tb_gui_timers_update(tb_gui *gui, double seconds)
{
    if (gui->timer_count == 0)
    {
        return;
    }
    /* A function may make timers, which moves the slots, and may cancel
     * any, its own included: each slot is found again by its index. */
    const size_t capacity = gui->timer_capacity;
    gui->timers_running = true;
    gui->dispatch_depth++;
    for (size_t index = 0; index < capacity; index++)
    {
        tb_gui_timer_slot *const slot = &gui->timers[index];
        if (!slot->active || slot->fresh)
        {
            continue;
        }
        slot->waited += seconds;
        if (slot->waited < slot->period)
        {
            continue;
        }
        tb_gui_timer_function *const function = slot->function;
        void *const user = slot->user;
        const double waited = slot->waited;
        if (slot->repeats)
        {
            /* Once an update at most: a long frame does not call it twice. */
            slot->waited = 0.0;
        }
        else
        {
            slot->active = false;
            slot->generation++;
            gui->timer_count--;
        }
        function(gui, waited, user);
    }
    for (size_t index = 0; index < gui->timer_capacity; index++)
    {
        gui->timers[index].fresh = false;
    }
    gui->timers_running = false;
    gui->dispatch_depth--;
    if (gui->dispatch_depth == 0)
    {
        tb_gui_flush_deferred(gui);
    }
}

void tb_gui_timers_free(tb_gui *gui)
{
    tb_blocks_free(&gui->blocks, gui->timers);
    gui->timers = NULL;
    gui->timer_capacity = 0;
    gui->timer_count = 0;
}
