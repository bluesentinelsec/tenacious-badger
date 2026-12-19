/* The window example's counter, tested with no window and no renderer: a
 * GUI of the library's fonts in a frame of a size the test gives, a mouse
 * click fed as the window system would give it, and what the label then
 * says. This is how a program made of primitives tests what it does: the
 * part apart from its window runs anywhere. */
#include "counter.h"

#include "badger/fmt.h"
#include "badger/font_catalog.h"
#include "badger/gui.h"
#include "badger/text.h"
#include "badger/ui.h"
#include "badger/window.h"

#include <stdbool.h>
#include <stdlib.h>

/* What the test leaves with where the library carries no fonts: skipped. */
#define EXIT_CANNOT_RUN_HERE 77
#define FRAME_WIDTH 480u
#define FRAME_HEIGHT 320u
#define FRAME_SECONDS (1.0 / 60.0)
#define TEXT_CAPACITY 64

static int failures = 0;

/* Check that the counter's label says what a count says. */
static void expect_label(const counter *counter, uint32_t count)
{
    char expected[TEXT_CAPACITY] = {0};
    const tb_text shown = tb_widget_text(counter->label);

    counter_describe(count, expected, sizeof(expected));
    if (counter->count != count || !tb_text_equal(shown, tb_text_from_cstr(expected)))
    {
        (void)tb_fmt_print_error(
            "counter_test: expected %u and \"%s\", and it has %u and \"%.*s\"\n", (unsigned)count,
            expected, (unsigned)counter->count, (int)shown.length, shown.bytes);
        failures++;
    }
}

/* A mouse event at a place in the frame, in logical pixels, which at a
 * display scale of 1 are the frame's pixels. */
static void feed_mouse(tb_gui *gui, tb_window_event_type type, float x, float y)
{
    const tb_window_event event = {.type = type,
                                   .button = TB_MOUSE_BUTTON_LEFT,
                                   .x = (double)x,
                                   .y = (double)y,
                                   .pixel_x = (double)x,
                                   .pixel_y = (double)y};

    tb_gui_feed_event(gui, &event);
    tb_gui_update(gui, FRAME_SECONDS);
}

int main(void)
{
    tb_font_catalog *const catalog = tb_font_catalog_create(NULL);
    tb_ui_fonts fonts = {0};
    tb_ui_theme theme = tb_ui_theme_dark();
    tb_gui *gui = NULL;
    counter counter = {0};
    tb_canvas_rect button = {0};

    if (!tb_ui_fonts_open(catalog, NULL, &fonts))
    {
        (void)tb_fmt_print_error("counter_test: this build of the library carries no fonts\n");
        tb_font_catalog_destroy(catalog);
        return EXIT_CANNOT_RUN_HERE;
    }
    tb_ui_theme_set_fonts(&theme, &fonts);
    gui = tb_gui_create(&(tb_gui_options){.theme = &theme, .catalog = catalog});
    tb_gui_resize(gui, FRAME_WIDTH, FRAME_HEIGHT, 1.0f);
    counter_build(&counter, gui);
    tb_gui_update(gui, FRAME_SECONDS);
    expect_label(&counter, 0);

    /* A click: the mouse moves over the button, and its button goes down
     * and comes up there. */
    button = tb_widget_rect(counter.button);
    if (button.width <= 0.0f || button.height <= 0.0f)
    {
        (void)tb_fmt_print_error("counter_test: the button was given no place in the frame\n");
        failures++;
    }
    feed_mouse(gui, TB_WINDOW_EVENT_MOUSE_MOVED, button.x + button.width / 2.0f,
               button.y + button.height / 2.0f);
    feed_mouse(gui, TB_WINDOW_EVENT_MOUSE_BUTTON_DOWN, button.x + button.width / 2.0f,
               button.y + button.height / 2.0f);
    feed_mouse(gui, TB_WINDOW_EVENT_MOUSE_BUTTON_UP, button.x + button.width / 2.0f,
               button.y + button.height / 2.0f);
    expect_label(&counter, 1);

    /* The keyboard, a gamepad and a test invoke the button the same way. */
    (void)tb_widget_invoke(counter.button);
    tb_gui_update(gui, FRAME_SECONDS);
    expect_label(&counter, 2);

    /* A click beside the button counts nothing. */
    feed_mouse(gui, TB_WINDOW_EVENT_MOUSE_MOVED, 1.0f, 1.0f);
    feed_mouse(gui, TB_WINDOW_EVENT_MOUSE_BUTTON_DOWN, 1.0f, 1.0f);
    feed_mouse(gui, TB_WINDOW_EVENT_MOUSE_BUTTON_UP, 1.0f, 1.0f);
    expect_label(&counter, 2);

    tb_gui_destroy(gui);
    tb_ui_fonts_close(&fonts);
    tb_font_catalog_destroy(catalog);
    if (failures > 0)
    {
        return EXIT_FAILURE;
    }
    (void)tb_fmt_print("counter_test: the counter counts a click and an invocation\n");
    return EXIT_SUCCESS;
}
