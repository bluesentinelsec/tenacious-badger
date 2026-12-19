/* The smallest meaningful desktop application: a window with a label and a
 * button, used with the mouse or the keyboard, that keeps one preference
 * and leaves cleanly. The button switches between the light and the dark
 * appearance; the label says which; and the choice is the player's the
 * next time the program starts.
 *
 *     minimal_desktop
 *     minimal_desktop --renderer=null --frames=3     three frames, drawn by nothing
 *
 * It is the desktop profile's entry of library benchmark D ("the minimal
 * useful application"), so what it takes to write is counted here, and
 * kept true by whoever changes it.
 *
 * Lines: 92 in all; 45 without blank lines and comments, of which 35 are
 * statements, declarations and directives, and the rest lone braces.
 *
 * API concepts, 4:
 *   1. an application described and run       tb_app_desc, tb_app_run, tb_app_report
 *   2. a profile, for a kind of program       tb_app_profile_desktop
 *   3. widgets made with options, in a grid   tb_label, tb_button, tb_grid, tb_widget_set_text
 *   4. the look, as a preference kept         tb_app_toggle_appearance, tb_gui_appearance_of
 *
 * Manual resource-management operations, 0: the runner opens the window,
 * the renderer, the GUI, the settings and their file, and closes them.
 *
 * What the runner does that is not written here: the window in the
 * settings' mode and size; the keyboard and a gamepad walking the GUI; the
 * settings read from the player's file and written back when the
 * appearance changed; `--renderer=` and every other setting on the command
 * line; closing on the window's close button and on a request to stop.
 *
 * Exit status: 0 when the window was closed; 1 when something could not be
 * opened, which standard error says; 77 where there is no window system or
 * the library was built with no fonts, which a test takes for "cannot run
 * here". */
#include "badger/app.h"

#include <stdbool.h>
#include <stddef.h>

/* What a test is told when the program cannot run on this machine. */
#define EXIT_CANNOT_RUN_HERE 77

static tb_widget label;

static void say_appearance(tb_gui_appearance appearance)
{
    const bool dark = appearance == TB_GUI_APPEARANCE_DARK;

    (void)tb_widget_set_text(label, dark ? "The appearance is dark" : "The appearance is light");
}

/* The button's command: switch the appearance, which the runner keeps. */
static void on_press(const tb_gui_event *event, void *user)
{
    (void)event;
    say_appearance(tb_app_toggle_appearance(user));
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
    label = tb_label(tb_gui_root(gui), &(tb_label_desc){.text = ""});
    (void)tb_grid(label,
                  &(tb_grid_options){.row = 0, .padx = {16.0f, 16.0f}, .pady = {16.0f, 8.0f}});
    (void)tb_grid(
        tb_button(tb_gui_root(gui),
                  &(tb_button_desc){.text = "Light or dark", .command = on_press, .user = app}),
        &(tb_grid_options){.row = 1});
    say_appearance(tb_gui_appearance_of(gui));
    return true;
}

int main(int count, char **values)
{
    tb_app_report report = {0};
    const int status = tb_app_run(&(tb_app_desc){.name = "minimal_desktop",
                                                 .profile = tb_app_profile_desktop(),
                                                 .callbacks = {.start = on_start},
                                                 .argument_count = count,
                                                 .arguments = values},
                                  &report);

    return report.result == TB_APP_NO_WINDOW ? EXIT_CANNOT_RUN_HERE : status;
}
