/* A program for message_box_test.py to start as a desktop starts one, with
 * nothing to read what it writes. Its arguments say how it fails:
 *
 *   tell TITLE MESSAGE   by tb_message_box_tell_failure(); exits with 0 when a
 *                        box was shown, and 1 when none was
 *   show TITLE MESSAGE   by tb_message_box_show(), and writes why none was shown;
 *                        exits as tell does
 *   app                  as an application whose setting is refused
 *   (none)               as a game whose files are damaged, which reads the
 *                        command line itself */
#include "badger/app.h"
#include "badger/fmt.h"
#include "badger/host.h"
#include "badger/message_box.h"
#include "badger/process.h"
#include "badger/str.h"
#include "badger/vfs.h"

#include <stdlib.h>

/* The exit status of arguments the probe does not know. */
#define PROBE_USAGE 64

static void probe_draw(tb_host_context *context, void *state, const tb_host_time *time)
{
    (void)context;
    (void)state;
    (void)time;
}

static int probe_app(void)
{
    static char refused[] = "--renderer=no-such-renderer";
    static char program[] = "probe";
    char *arguments[] = {program, refused, NULL};
    const tb_app_desc desc = {.name = "Probe application",
                              .profile = tb_app_profile_desktop(),
                              .argument_count = 2,
                              .arguments = arguments};

    return tb_app_run(&desc, NULL);
}

static int probe_game(void)
{
    static const unsigned char damaged[] = {'n', 'o', 't', ' ', 'o', 'n', 'e'};
    static const tb_host_scene scene = {.draw = probe_draw};
    const tb_vfs_archive files = {.bytes = damaged, .size = sizeof(damaged)};
    const tb_host_game game = {
        .name = "message-box-probe", .title = "Probe game", .scene = &scene, .files = &files};
    static char program[] = "probe";
    char *arguments[] = {program, NULL};

    return tb_host_play(&game, 1, arguments);
}

static int probe_show(const char *title, const char *message)
{
    const tb_message_box_desc desc = {
        .kind = TB_MESSAGE_BOX_ERROR, .title = title, .message = message};
    tb_message_box_error error = TB_MESSAGE_BOX_ERROR_INIT;
    const tb_message_box_result shown = tb_message_box_show(&desc, &error);

    (void)tb_fmt_print("%s\n", error.message);
    return tb_fmt_flush() && shown == TB_MESSAGE_BOX_SHOWN ? EXIT_SUCCESS : EXIT_FAILURE;
}

static int probe(size_t count, const char *const *values)
{
    if (count == 4 && tb_str_equal(values[1], "tell"))
    {
        return tb_message_box_tell_failure(values[2], values[3]) ? EXIT_SUCCESS : EXIT_FAILURE;
    }
    if (count == 4 && tb_str_equal(values[1], "show"))
    {
        return probe_show(values[2], values[3]);
    }
    if (count == 2 && tb_str_equal(values[1], "app"))
    {
        return probe_app();
    }
    if (count == 1)
    {
        return probe_game();
    }
    return PROBE_USAGE;
}

int main(int count, char **values)
{
    tb_arguments arguments = TB_ZERO;
    int status = PROBE_USAGE;

    if (tb_process_get_arguments(count, values, &arguments))
    {
        status = probe(arguments.count, arguments.values);
        tb_process_release_arguments(&arguments);
    }
    return status;
}
