/* The counter: see counter.h. */
#include "counter.h"

#include "badger/fmt.h"

/* Bytes of the label's text. */
#define COUNTER_TEXT_CAPACITY 64
/* Units between the window's edge and the counter, and between its widgets. */
#define COUNTER_PADDING 16.0f

void counter_describe(uint32_t count, char *text, size_t capacity)
{
    if (count == 0)
    {
        (void)tb_fmt_buffer(text, capacity, "Not pressed yet");
        return;
    }
    if (count == 1)
    {
        (void)tb_fmt_buffer(text, capacity, "Pressed once");
        return;
    }
    (void)tb_fmt_buffer(text, capacity, "Pressed %u times", (unsigned)count);
}

/* The button's command: count the press, and say so. */
static void counter_on_press(const tb_gui_event *event, void *user)
{
    counter *const pressed = user;
    char text[COUNTER_TEXT_CAPACITY] = {0};

    (void)event;
    pressed->count++;
    counter_describe(pressed->count, text, sizeof(text));
    (void)tb_widget_set_text(pressed->label, text);
}

void counter_build(counter *counter, tb_gui *gui)
{
    const tb_widget root = tb_gui_root(gui);
    const tb_widget form = tb_frame(root, &(tb_frame_desc){.padding = COUNTER_PADDING});
    char text[COUNTER_TEXT_CAPACITY] = {0};

    counter->count = 0;
    counter_describe(counter->count, text, sizeof(text));
    /* The form sits in the middle of the window, whatever its size. */
    tb_grid(form, NULL);
    tb_grid_column_configure(root, 0, &(tb_grid_track){.weight = 1});
    tb_grid_row_configure(root, 0, &(tb_grid_track){.weight = 1});

    counter->label = tb_label(form, &(tb_label_desc){.text = text});
    tb_grid(counter->label,
            &(tb_grid_options){.row = 0, .column = 0, .pady = {0.0f, COUNTER_PADDING}});
    counter->button = tb_button(
        form, &(tb_button_desc){.text = "Press", .command = counter_on_press, .user = counter});
    tb_grid(counter->button, &(tb_grid_options){.row = 1, .column = 0});
}
