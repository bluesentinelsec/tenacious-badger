/* A desktop application whose window is a Ruby REPL: a transcript over an
 * input, with Emacs's keys, completion, a history kept between runs, and
 * entries run on a thread of their own so that the window goes on while one
 * runs and Ctrl+C stops it. A command of the program's own, `.theme`,
 * switches between the light and the dark appearance.
 *
 *     ruby_desktop
 *     ruby_desktop --renderer=null --frames=3     three frames, drawn by nothing
 *
 * It is the GUI's entry of library benchmark T.7 ("the same primitives drive
 * a terminal and a GUI REPL"): the REPL of examples/ruby_console, in a
 * window, through badger/ruby_repl_view.h.
 *
 * API concepts, 3:
 *   1. an application described and run    tb_app_desc, tb_app_run
 *   2. a REPL view, a widget in a grid      tb_ruby_repl_view_create, tb_grid, tb_widget_focus
 *   3. a command of the REPL's              tb_ruby_repl_add_command
 *
 * Exit status: that of `exit` in the REPL, or 0 when the window was closed;
 * 1 when something could not be opened, which standard error says; 77 where
 * there is no window system or the library was built with no fonts, which a
 * test takes for "cannot run here". */
#include "badger/app.h"
#include "badger/ruby_repl_view.h"

#include <stdbool.h>
#include <stddef.h>

/* What a test is told when the program cannot run on this machine. */
#define EXIT_CANNOT_RUN_HERE 77

static tb_ruby_repl_view *view;

/* `.theme`: the other appearance, which the runner keeps for next time. */
static void command_theme(tb_ruby_repl *repl, tb_text argument, void *user)
{
    (void)argument;
    const tb_gui_appearance now = tb_app_toggle_appearance(user);
    tb_ruby_repl_write(repl, TB_SCRIPT_OUTPUT,
                       now == TB_GUI_APPEARANCE_DARK ? TB_TEXT("dark\n") : TB_TEXT("light\n"));
}

static bool on_start(tb_app *app, void *user)
{
    tb_gui *const gui = tb_app_gui(app);

    (void)user;
    if (gui == NULL)
    {
        tb_app_quit(app, EXIT_CANNOT_RUN_HERE);
        return true;
    }
    tb_ruby_repl_view_options options = {0};
    options.repl.history_path = NULL; /* none kept: an example leaves no file */
    if (tb_ruby_repl_view_create(tb_gui_root(gui), &options, &view) != TB_SCRIPT_OK)
    {
        return false;
    }
    (void)tb_grid_row_configure(tb_gui_root(gui), 0, &(tb_grid_track){.weight = 1.0f});
    (void)tb_grid_column_configure(tb_gui_root(gui), 0, &(tb_grid_track){.weight = 1.0f});
    (void)tb_grid(
        tb_ruby_repl_view_widget(view),
        &(tb_grid_options){.sticky = TB_STICKY_NSEW, .padx = {8.0f, 8.0f}, .pady = {8.0f, 8.0f}});
    (void)tb_widget_focus(tb_ruby_repl_view_input(view));
    const tb_ruby_repl_command theme = {.name = "theme",
                                        .summary = "Switch between light and dark.",
                                        .function = command_theme,
                                        .user = app};
    (void)tb_ruby_repl_add_command(tb_ruby_repl_view_repl(view), &theme);
    return true;
}

/* The REPL's `exit` ends the program, with its status. */
static void on_frame(tb_app *app, const tb_game_time *time, void *user)
{
    int status = 0;

    (void)time;
    (void)user;
    if (view != NULL && tb_ruby_repl_view_ended(view, &status))
    {
        tb_app_quit(app, status);
    }
}

static void on_stop(tb_app *app, void *user)
{
    (void)app;
    (void)user;
    tb_ruby_repl_view_destroy(view);
    view = NULL;
}

int main(int count, char **values)
{
    tb_app_report report = {0};
    const int status = tb_app_run(
        &(tb_app_desc){.name = "ruby_desktop",
                       .profile = tb_app_profile_desktop(),
                       .callbacks = {.start = on_start, .frame = on_frame, .stop = on_stop},
                       .argument_count = count,
                       .arguments = values},
        &report);

    return report.result == TB_APP_NO_WINDOW ? EXIT_CANNOT_RUN_HERE : status;
}
