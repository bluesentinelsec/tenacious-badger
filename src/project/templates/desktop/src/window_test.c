/* The window tested without one: its widgets are made in a GUI that nothing shows. */
#include "window.h"

#include "badger/test.h"

/* The GUI answers what it was given when it is next updated, as in each frame. */
static void give(tb_gui *gui, const tb_window_event *event)
{
    tb_gui_feed_event(gui, event);
    tb_gui_update(gui, 0.0);
}

TB_TEST(window, counts_the_words_that_are_typed)
{
    window state = {0};
    tb_gui *const gui = tb_gui_create(NULL);
    const tb_window_event typed = {.type = TB_WINDOW_EVENT_TEXT_INPUT, .text = "one two"};
    const tb_window_event new_text = {
        .type = TB_WINDOW_EVENT_KEY_DOWN, .key = TB_KEY_N, .modifiers = TB_MODIFIER_CONTROL};

    window_build(&state, gui);
    TB_TEST_EXPECT(tb_text_equal(tb_widget_text(state.status), TB_TEXT("0 words")));

    give(gui, &typed);
    TB_TEST_EXPECT(tb_text_equal(tb_widget_text(state.status), TB_TEXT("2 words")));

    /* The menu's key, pressed in the text. */
    give(gui, &new_text);
    TB_TEST_EXPECT(tb_text_equal(tb_widget_text(state.text), TB_TEXT("")));
    TB_TEST_EXPECT(tb_text_equal(tb_widget_text(state.status), TB_TEXT("0 words")));
    tb_gui_destroy(gui);
}
