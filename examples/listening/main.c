/* What nobody can test but a listener: whether an instrument sounds as it
 * should. Each of the library's instruments plays phrases that show what it
 * must do, and the files are the same every time:
 *
 *     listening sounds              every phrase, and sounds/index.html
 *     listening sounds jazz-guitar  those whose names begin so
 *
 * The page plays them, and says of each what to listen for.
 *
 * API concepts, 4:
 *   1. a piece, made of what phrases.c says  tb_sequence_create (notation.c)
 *   2. a band of one instrument              tb_band_create, tb_band_add
 *   3. an export, which renders it           tb_band_export
 *   4. a text that grows, for the page       tb_text_builder */
#include "phrases.h"

#include "badger/band.h"
#include "badger/band_export.h"
#include "badger/cli.h"
#include "badger/fmt.h"
#include "badger/fs.h"
#include "badger/path.h"
#include "badger/process.h"
#include "badger/text.h"
#include "badger/text_builder.h"

#include <stdlib.h>

static const char *directory = NULL;
static const char *beginning = NULL;
static const tb_cli_option options[] = {
    {.name = "DIRECTORY",
     .text = &directory,
     .required = true,
     .help = "Where the files go; made if there is none."},
    {.name = "NAME", .text = &beginning, .help = "Only phrases whose names begin with this."},
};
static const tb_cli_command program = {
    .name = "listening",
    .version = "0.1.0",
    .description =
        "Write phrases of the library's instruments to WAV files, to be listened to.\n\n",
    .options = options,
    .option_count = TB_CLI_COUNT_OF(options)};

static const char page_top[] =
    "<!DOCTYPE html>\n"
    "<html lang=\"en\">\n"
    "<head>\n"
    "<meta charset=\"utf-8\">\n"
    "<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">\n"
    "<title>Listening to the instruments</title>\n"
    "<style>\n"
    ":root { color-scheme: light dark; }\n"
    "body { font: 17px/1.5 system-ui, sans-serif; max-width: 44rem; margin: 2rem auto; "
    "padding: 0 1rem; }\n"
    "section { border-top: 1px solid #8886; padding: 1rem 0; }\n"
    "h2 { font-size: 1.1rem; margin: 0; }\n"
    "p { margin: .3rem 0 .6rem; }\n"
    "audio { width: 100%; }\n"
    "</style>\n"
    "</head>\n"
    "<body>\n"
    "<h1>Listening to the instruments</h1>\n"
    "<p>Headphones or good speakers, at a volume you would play music at. Start with the first: "
    "one sound stops when another starts.</p>\n";
static const char page_bottom[] =
    "<script>\n"
    "const players = document.querySelectorAll('audio');\n"
    "for (const player of players) {\n"
    "  player.addEventListener('play', () => {\n"
    "    for (const other of players) { if (other !== player) { other.pause(); } }\n"
    "  });\n"
    "}\n"
    "</script>\n"
    "</body>\n"
    "</html>\n";

static bool write_phrase(const phrase *played, tb_text_builder *page)
{
    const tb_band_export_options how = {.format = TB_SOUND_FORMAT_S16, .channels = 2};
    tb_band_export_report report = {0};
    char path[1024] = {0};
    tb_band *band = NULL;
    bool written = false;
    tb_sequence *const piece = phrase_compose(played);

    if (piece == NULL)
    {
        return false;
    }
    (void)tb_fmt_buffer(path, sizeof(path), "%s/%s.wav", directory, played->name);
    tb_band_result ready = tb_band_create(NULL, &band);
    if (ready == TB_BAND_OK)
    {
        ready = tb_band_add(band, played->name, played->instrument, NULL);
    }
    if (ready != TB_BAND_OK)
    {
        (void)tb_fmt_print_error("listening: no '%s': %s\n", played->instrument,
                                 tb_band_result_name(ready));
        goto cleanup;
    }
    if (tb_band_export(band, piece, path, &how, &report) != TB_BAND_EXPORT_OK)
    {
        (void)tb_fmt_print_error("listening: %s\n", report.message);
        goto cleanup;
    }
    (void)tb_fmt_print("%-28s %5.1f seconds, peak %.2f\n", played->name, report.seconds,
                       (double)report.peak);
    (void)tb_text_builder_append_format(
        page,
        "<section><h2>%s</h2><p>%s</p><audio controls preload=\"none\" src=\"%s.wav\"></audio>"
        "</section>\n",
        played->name, played->listen_for, played->name);
    written = report.peak > 0.02f && report.clipped == 0;
    if (!written)
    {
        (void)tb_fmt_print_error("listening: %s is %s\n", played->name,
                                 report.clipped > 0 ? "too loud, and cut off" : "silent");
    }
cleanup:
    tb_band_destroy(band);
    tb_sequence_destroy(piece);
    return written;
}

static int write_all(void)
{
    tb_text_builder page = TB_TEXT_BUILDER_INIT;
    const tb_text wanted = tb_text_from_cstr(beginning != NULL ? beginning : "");
    size_t written = 0;
    size_t asked = 0;
    char path[1024] = {0};
    tb_fs_result result = tb_fs_make_directories(tb_path_from_string(directory));

    if (result != TB_FS_OK)
    {
        (void)tb_fmt_print_error("listening: cannot make '%s': %s\n", directory,
                                 tb_fs_result_name(result));
        return EXIT_FAILURE;
    }
    tb_text_builder_append(&page, tb_text_from_cstr(page_top));
    for (size_t index = 0; index < phrase_count; index++)
    {
        if (tb_text_starts_with(tb_text_from_cstr(phrases[index].name), wanted))
        {
            asked++;
            written += write_phrase(&phrases[index], &page) ? 1 : 0;
        }
    }
    tb_text_builder_append(&page, tb_text_from_cstr(page_bottom));
    (void)tb_fmt_buffer(path, sizeof(path), "%s/index.html", directory);
    result = tb_fs_write_file(tb_path_from_string(path), page.bytes, page.length);
    tb_text_builder_release(&page);
    if (result != TB_FS_OK)
    {
        (void)tb_fmt_print_error("listening: cannot write '%s': %s\n", path,
                                 tb_fs_result_name(result));
        return EXIT_FAILURE;
    }
    if (asked == 0)
    {
        (void)tb_fmt_print_error("listening: no phrase begins with '%s'\n", beginning);
    }
    (void)tb_fmt_print("%zu phrases of %zu; open %s\n", written, asked, path);
    return asked > 0 && written == asked ? EXIT_SUCCESS : EXIT_FAILURE;
}

int main(int count, char **values)
{
    tb_arguments arguments = TB_ARGUMENTS_INIT;
    tb_cli_outcome outcome = TB_CLI_OUTCOME_INIT;
    int status = EXIT_FAILURE;

    if (!tb_process_get_arguments(count, values, &arguments))
    {
        return EXIT_FAILURE;
    }
    status = tb_cli_parse(&program, arguments.count, arguments.values, &outcome) == TB_CLI_OK
                 ? write_all()
                 : tb_cli_finish(&outcome);
    tb_process_release_arguments(&arguments);
    return status;
}
