/* badger-icon: a program's icon, as its system takes one, from a picture
 * (badger/icon.h). cmake/BadgerProject.cmake runs it (docs/projects.md). */
#include "badger/icon.h"
#include "badger/bitmap.h"
#include "badger/cli.h"
#include "badger/crash.h"
#include "badger/file.h"
#include "badger/fmt.h"
#include "badger/fs.h"
#include "badger/path.h"
#include "badger/process.h"
#include "badger/str.h"
#include "badger/stream.h"
#include "badger/version.h"

#include <stdbool.h>
#include <stdlib.h>

/* Bytes of a picture's file, at most. */
#define ICON_MOST_BYTES ((size_t)1 << 28)

static const char *icon_input = NULL;
static const char *icon_output = NULL;

static tb_path_view icon_view(const char *path)
{
    return TB_LITERAL(tb_path_view){path, tb_str_length(path)};
}

static bool icon_fail(const char *path, const char *why)
{
    (void)tb_fmt_print_error("badger-icon: error: %s: %s\n", path, why);
    return false;
}

/* The picture, which the caller destroys; NULL, said. */
static tb_bitmap *icon_read(void)
{
    tb_fs_buffer bytes = {0};
    tb_bitmap *picture = NULL;
    const tb_fs_result read = tb_fs_read_file(icon_view(icon_input), NULL, ICON_MOST_BYTES, &bytes);

    if (read != TB_FS_OK)
    {
        (void)icon_fail(icon_input, tb_fs_result_name(read));
        return NULL;
    }
    const tb_bitmap_result decoded =
        tb_bitmap_decode(bytes.data, bytes.length, NULL, NULL, &picture, NULL);
    if (decoded != TB_BITMAP_OK)
    {
        (void)icon_fail(icon_input, tb_bitmap_result_name(decoded));
    }
    tb_fs_buffer_free(&bytes);
    return picture;
}

/* The format a file's name asks for; false for none. */
static bool icon_format(tb_icon_format *format)
{
    static const char *const endings[] = {".ico", ".icns", ".png"};
    static const tb_icon_format formats[] = {TB_ICON_ICO, TB_ICON_ICNS, TB_ICON_PNG};

    for (size_t index = 0; index < sizeof(formats) / sizeof(formats[0]); index++)
    {
        if (tb_str_ends_with(icon_output, endings[index]))
        {
            *format = formats[index];
            return true;
        }
    }
    return false;
}

static bool icon_write(const tb_bitmap *picture, tb_icon_format format)
{
    tb_stream file = {0};
    const tb_fs_result opened = tb_stream_open_file(
        icon_view(icon_output), TB_FILE_WRITE | TB_FILE_CREATE | TB_FILE_TRUNCATE, NULL, &file);

    if (opened != TB_FS_OK)
    {
        return icon_fail(icon_output, tb_fs_result_name(opened));
    }
    const tb_bitmap_result written = tb_icon_write(picture, format, &file);
    const bool closed = tb_stream_close(&file) == TB_STREAM_OK;
    if (written == TB_BITMAP_INVALID)
    {
        return icon_fail(icon_input, "an icon's picture is as wide as it is tall");
    }
    return (written == TB_BITMAP_OK && closed) ||
           icon_fail(icon_output, "the icon could not be written");
}

static int icon_main(const tb_cli_outcome *outcome, void *context)
{
    tb_icon_format format = TB_ICON_ICO;

    (void)outcome;
    (void)context;
    if (!icon_format(&format))
    {
        (void)icon_fail(icon_output, "an icon is an .ico, an .icns or a .png");
        return TB_CLI_EXIT_USAGE;
    }
    tb_bitmap *const picture = icon_read();
    const bool good = picture != NULL && icon_write(picture, format);
    tb_bitmap_destroy(picture);
    return good ? EXIT_SUCCESS : EXIT_FAILURE;
}

static const tb_cli_option icon_options[] = {
    {.name = "PICTURE",
     .help = "The picture: a square PNG, JPEG, BMP or TGA, best of 1024 by 1024 pixels.",
     .required = true,
     .text = &icon_input},
    {.name = "ICON",
     .help = "The icon to write: an .ico for Windows, an .icns for macOS, or a .png "
             "for Linux.",
     .required = true,
     .text = &icon_output},
};

static const tb_cli_command icon_program = {
    .name = "badger-icon",
    .description = "Write a program's icon, at every size its system shows one, from a "
                   "picture.\n\n",
    .epilog = "In CMake, badger_project() runs it. See docs/projects.md.\n\n",
    .version = TB_VERSION_STRING,
    .options = icon_options,
    .option_count = TB_CLI_COUNT_OF(icon_options),
    .run = icon_main,
};

int main(int count, char **values)
{
    tb_arguments arguments = TB_ARGUMENTS_INIT;
    int status = EXIT_FAILURE;

    tb_crash_catch();
    if (!tb_process_get_arguments(count, values, &arguments))
    {
        (void)tb_fmt_print_error("badger-icon: the command line could not be read\n");
        return EXIT_FAILURE;
    }
    status = tb_cli_run(&icon_program, arguments.count, arguments.values, NULL);
    tb_process_release_arguments(&arguments);
    return status;
}
