/* Calls a GUI makes later, after Tk's `after`: a function and the time it
 * is due, called once from the update that reaches it. What takes more
 * than a frame is done a part at a time this way: a directory read a few
 * entries an update, a message taken down after some seconds. */
#include "gui_internal.h"

#include "badger/assert.h"
#include "badger/memory.h"

#include <math.h>

/* Calls a GUI first has room for. */
#define TB_GUI_FIRST_AFTERS ((size_t)8)

struct tb_gui_after_entry
{
    uint64_t id;                     /* never 0 */
    double due;                      /* the GUI's time when it is called */
    tb_gui_after_callback *callback; /* NULL once called or cancelled */
    void *user;
};

uint64_t tb_gui_after(tb_gui *gui, double seconds, tb_gui_after_callback *callback, void *user)
{
    TB_ASSERT(gui != NULL);
    TB_ASSERT(callback != NULL);
    TB_ASSERT(isfinite(seconds));
    if (gui->after_count == gui->after_capacity)
    {
        const size_t capacity =
            gui->after_capacity > 0 ? gui->after_capacity * 2 : TB_GUI_FIRST_AFTERS;
        gui->afters = tb_realloc(gui->afters, capacity * sizeof(*gui->afters));
        gui->after_capacity = capacity;
    }
    gui->after_next++;
    gui->afters[gui->after_count] =
        (struct tb_gui_after_entry){.id = gui->after_next,
                                    .due = gui->time + (seconds > 0.0 ? seconds : 0.0),
                                    .callback = callback,
                                    .user = user};
    gui->after_count++;
    return gui->after_next;
}

bool tb_gui_after_cancel(tb_gui *gui, uint64_t id)
{
    TB_ASSERT(gui != NULL);
    for (size_t index = 0; index < gui->after_count; index++)
    {
        struct tb_gui_after_entry *const entry = &gui->afters[index];
        if (entry->id == id && entry->callback != NULL)
        {
            /* Its place is given up when the calls are next run. */
            entry->callback = NULL;
            return true;
        }
    }
    return false;
}

void tb_gui_afters_run(tb_gui *gui)
{
    /* Those asked for before this update: one asked for by a call is left
     * for the next, so a call that asks for itself again runs once an
     * update and never holds one up. */
    const size_t count = gui->after_count;
    size_t kept = 0;

    for (size_t index = 0; index < count; index++)
    {
        /* A copy: a call may ask for another, which moves the entries. */
        const struct tb_gui_after_entry entry = gui->afters[index];
        if (entry.callback != NULL && entry.due <= gui->time)
        {
            gui->afters[index].callback = NULL;
            entry.callback(gui, entry.user);
        }
    }
    for (size_t index = 0; index < gui->after_count; index++)
    {
        if (gui->afters[index].callback != NULL)
        {
            gui->afters[kept] = gui->afters[index];
            kept++;
        }
    }
    gui->after_count = kept;
}

void tb_gui_afters_free(tb_gui *gui)
{
    tb_free(gui->afters);
    gui->afters = NULL;
    gui->after_count = 0;
    gui->after_capacity = 0;
}
