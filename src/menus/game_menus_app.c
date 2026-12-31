/* A game's menus made from what the application runner opened. In a source
 * of its own, so that a program without the runner, linked statically,
 * carries none of it. */
#include "game_menus_internal.h"

#include "badger/app.h"
#include "badger/assert.h"
#include "badger/fmt.h"

/* Quit, where the game gives none: stop the run, cleanly. */
/* coverage-off: an application with a GUI has a window, which the headless
 * tests have not; the cases make the menus of one where there is windowing */
static void tb_menus_quit_app(void *context)
{
    tb_app_quit((tb_app *)context, 0);
}
/* coverage-on */

tb_game_menus_result tb_game_menus_create_for_app(struct tb_app *app,
                                                  const tb_game_menus_desc *desc,
                                                  tb_game_menus **menus,
                                                  tb_game_menus_report *report)
{
    tb_game_menus_desc made = desc != NULL ? *desc : TB_LITERAL(tb_game_menus_desc){0};

    TB_ASSERT(app != NULL && menus != NULL);
    if (made.gui == NULL)
    {
        made.gui = tb_app_gui(app);
    }
    if (made.loop == NULL)
    {
        made.loop = tb_app_loop(app);
    }
    if (made.settings == NULL)
    {
        made.settings = tb_app_settings(app);
        made.engine = tb_app_engine_settings(app);
    }
    if (made.gui == NULL)
    {
        *menus = NULL;
        if (report != NULL)
        {
            *report = TB_LITERAL(tb_game_menus_report) TB_ZERO;
            (void)tb_fmt_buffer(report->message, sizeof(report->message),
                                "the application has no GUI: it has no window, or this build of "
                                "the engine carries no fonts");
        }
        return TB_GAME_MENUS_INVALID;
    }
    /* coverage-off: an application with a GUI has a window, which the
     * headless tests have not; the cases make the menus of one where there
     * is windowing */
    return tb_menus_create(&made, tb_menus_quit_app, app, menus, report);
    /* coverage-on */
}
