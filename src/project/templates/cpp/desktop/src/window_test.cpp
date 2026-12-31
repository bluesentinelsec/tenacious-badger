// The window tested without one: its widgets are made in a GUI that nothing shows.
#include "window.h"

#include "badger/test.h"

namespace
{

// The GUI answers what it was given when it is next updated, as in each frame.
void give(tb_gui *gui, const tb_window_event &event)
{
    tb_gui_feed_event(gui, &event);
    tb_gui_update(gui, 0.0);
}

} // namespace

TB_TEST(window, counts_the_words_that_are_typed)
{
    Window window;
    tb_gui *const gui = tb_gui_create(nullptr);
    tb_window_event typed = {TB_WINDOW_EVENT_TEXT_INPUT};
    tb_window_event new_text = {TB_WINDOW_EVENT_KEY_DOWN};

    window.build(gui);
    TB_TEST_EXPECT(tb_text_equal(tb_widget_text(window.status), TB_TEXT("0 words")));

    typed.text[0] = 'o';
    typed.text[1] = 'k';
    give(gui, typed);
    TB_TEST_EXPECT(tb_text_equal(tb_widget_text(window.status), TB_TEXT("1 word")));

    // The menu's key, pressed in the text.
    new_text.key = TB_KEY_N;
    new_text.modifiers = TB_MODIFIER_CONTROL;
    give(gui, new_text);
    TB_TEST_EXPECT(tb_text_equal(tb_widget_text(window.text), TB_TEXT("")));
    TB_TEST_EXPECT(tb_text_equal(tb_widget_text(window.status), TB_TEXT("0 words")));
    tb_gui_destroy(gui);
}
