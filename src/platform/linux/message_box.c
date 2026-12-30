/* Linux: the desktop's own dialog program, which shows a box as the rest of
 * the desktop looks: KDE's kdialog, or zenity, which every other desktop
 * with a portal has. SDL and Steam do the same. Each is given the message as
 * one argument, with no shell between. */
#include "../shared/message_box_driver.h"

#include "badger/assert.h"
#include "badger/environment.h"
#include "badger/fmt.h"
#include "badger/memory.h"
#include "badger/process.h"
#include "badger/str.h"

#define TB_LINUX_DESKTOP_CAPACITY 128

/* What the programs exit with when their user closed the box: with its button,
 * or with its window's or Escape. */
#define TB_LINUX_DIALOG_CLOSED 1

static bool tb_linux_has(const char *name)
{
    char value[TB_LINUX_DESKTOP_CAPACITY] = {0};
    size_t length = 0;

    /* A value too long for the buffer is one all the same. */
    const tb_environment_result got = tb_environment_get(name, value, sizeof(value), &length);
    return got != TB_ENVIRONMENT_NOT_SET && length > 0;
}

static bool tb_linux_is_kde(void)
{
    char desktop[TB_LINUX_DESKTOP_CAPACITY] = {0};
    size_t length = 0;

    return tb_environment_get("XDG_CURRENT_DESKTOP", desktop, sizeof(desktop), &length) ==
               TB_ENVIRONMENT_OK &&
           tb_str_find(desktop, 0, TB_STR_END, "KDE") != TB_STR_NOT_FOUND;
}

/* Run a dialog program and wait for it; whether it showed the box. */
static bool tb_linux_run(const char *program, const char *const *arguments, size_t count)
{
    tb_process_command command = TB_PROCESS_COMMAND_INIT;
    tb_process_outcome outcome = TB_PROCESS_OUTCOME_INIT;

    command.program = program;
    command.arguments = arguments;
    command.argument_count = count;
    command.input = TB_PROCESS_PIPE_NULL;
    command.output = TB_PROCESS_PIPE_NULL;
    command.error = TB_PROCESS_PIPE_NULL;
    const bool shown = tb_process_run(&command, &outcome) == TB_PROCESS_EXITED &&
                       outcome.exit_code >= 0 && outcome.exit_code <= TB_LINUX_DIALOG_CLOSED;
    tb_process_outcome_release(&outcome);
    return shown;
}

static bool tb_linux_kdialog(const tb_message_box_desc *desc)
{
    static const char *const kinds[] = {"--msgbox", "--sorry", "--error"};
    const char *const arguments[] = {"--title", desc->title, kinds[desc->kind], desc->message};

    return tb_linux_run("kdialog", arguments, sizeof(arguments) / sizeof(arguments[0]));
}

static bool tb_linux_zenity(const tb_message_box_desc *desc)
{
    static const char *const kinds[] = {"--info", "--warning", "--error"};
    char *const title = tb_fmt_string(NULL, "--title=%s", desc->title);
    char *const text = tb_fmt_string(NULL, "--text=%s", desc->message);
    /* Without --no-markup, a "<" or a "&" of the message is read as markup. */
    const char *const arguments[] = {kinds[desc->kind], title, text, "--no-markup"};
    const bool shown = tb_linux_run("zenity", arguments, sizeof(arguments) / sizeof(arguments[0]));

    tb_str_free(NULL, text);
    tb_str_free(NULL, title);
    return shown;
}

tb_message_box_result tb_message_box_show(const tb_message_box_desc *desc,
                                          tb_message_box_error *error)
{
    TB_ASSERT(desc != NULL && desc->title != NULL && desc->message != NULL);
    (void)tb_message_box_fail(error, TB_MESSAGE_BOX_SHOWN, "");
    if (!tb_linux_has("WAYLAND_DISPLAY") && !tb_linux_has("DISPLAY"))
    {
        return tb_message_box_fail(error, TB_MESSAGE_BOX_UNAVAILABLE,
                                   "no display: neither WAYLAND_DISPLAY nor DISPLAY is set");
    }
    const bool kde = tb_linux_is_kde();
    if ((kde && tb_linux_kdialog(desc)) || tb_linux_zenity(desc) ||
        (!kde && tb_linux_kdialog(desc)))
    {
        return TB_MESSAGE_BOX_SHOWN;
    }
    return tb_message_box_fail(error, TB_MESSAGE_BOX_UNAVAILABLE,
                               "no kdialog or zenity to show it with; install either");
}
