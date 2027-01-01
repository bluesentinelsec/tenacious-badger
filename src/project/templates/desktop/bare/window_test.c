/* A file named _test.c holds tests: it is found, and never ships. This one makes the
 * window's widgets in a GUI that nothing shows. */
#include "window.h"

#include "badger/test.h"

TB_TEST(window, greets)
{
    window state = {0};
    tb_gui *const gui = tb_gui_create(NULL);

    window_build(&state, gui);
    TB_TEST_EXPECT(tb_text_equal(tb_widget_text(state.greeting), TB_TEXT("Hello")));
    tb_gui_destroy(gui);
}
