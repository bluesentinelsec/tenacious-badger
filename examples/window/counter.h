/* What the window example does, apart from its window: a counter. A label
 * says how many times a button was pressed. It needs a GUI and nothing
 * else: no window, no renderer, so its test runs it with neither. */
#ifndef EXAMPLE_COUNTER_H
#define EXAMPLE_COUNTER_H

#include "badger/gui.h"

#include <stddef.h>
#include <stdint.h>

/* A counter in a GUI. Zero-initialize, then counter_build(). Its widgets
 * are the GUI's, and go with it. */
typedef struct counter
{
    tb_widget label;  /* says the count */
    tb_widget button; /* adds one */
    uint32_t count;   /* presses so far */
} counter;

/* Make the counter's label and button under a GUI's root. The counter
 * outlives the GUI: the button's command is given its address. */
void counter_build(counter *counter, tb_gui *gui);

/* What the label says for a count: "Pressed 2 times". Written into `text`,
 * terminated, and truncated to `capacity` bytes. */
void counter_describe(uint32_t count, char *text, size_t capacity);

#endif
