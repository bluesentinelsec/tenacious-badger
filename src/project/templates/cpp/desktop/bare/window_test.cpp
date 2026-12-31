// A file named _test.cpp holds tests: it is found, and never ships. This one makes the
// window's widgets in a GUI that nothing shows.
#include "window.h"

#include "badger/test.h"

TB_TEST(window, greets)
{
    Window window;
    tb_gui *const gui = tb_gui_create(nullptr);

    window.build(gui);
    TB_TEST_EXPECT(tb_text_equal(tb_widget_text(window.greeting), TB_TEXT("Hello")));
    tb_gui_destroy(gui);
}
