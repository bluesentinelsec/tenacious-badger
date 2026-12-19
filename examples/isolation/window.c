/* A window opens with no Ruby VM, no renderer and no application runner:
 * the window system and a window are all this program names. It leaves
 * with 77 where there is no window system, as on a machine with no
 * display. */
#include "badger/window.h"
#include "badger/fmt.h"

#include <stdlib.h>

/* What a test harness takes for "skipped". */
#define EXIT_CANNOT_RUN_HERE 77
#define WINDOW_WIDTH 320u
#define WINDOW_HEIGHT 240u

int main(void)
{
    tb_window_system *system = NULL;
    tb_window *window = NULL;
    tb_window_error error = TB_WINDOW_ERROR_INIT;
    tb_window_state state = {0};
    int status = EXIT_FAILURE;

    if (tb_window_system_open(NULL, &system, &error) != TB_WINDOW_OK)
    {
        (void)tb_fmt_print_error("isolation_window: no window system here: %s\n", error.message);
        return EXIT_CANNOT_RUN_HERE;
    }
    if (tb_window_create(system,
                         &(tb_window_options){
                             .title = "Isolation", .width = WINDOW_WIDTH, .height = WINDOW_HEIGHT},
                         &window, &error) != TB_WINDOW_OK)
    {
        (void)tb_fmt_print_error("isolation_window: the window could not be made: %s\n",
                                 error.message);
        goto cleanup;
    }
    tb_window_state_of(window, &state);
    if (state.width == 0 || state.height == 0)
    {
        (void)tb_fmt_print_error("isolation_window: the window has no size\n");
        goto cleanup;
    }
    (void)tb_fmt_print("isolation_window: a window of %u by %u on %s\n", (unsigned)state.width,
                       (unsigned)state.height,
                       tb_window_backend_name(tb_window_system_backend(system)));
    status = EXIT_SUCCESS;

cleanup:
    tb_window_destroy(window);
    tb_window_system_close(system);
    return status;
}
