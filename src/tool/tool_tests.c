/* A tool project's tests, run (badger/tool.h, docs/tools.md): every
 * *_test.rb under its directory found, each required in a script state of
 * its own with Badger::Test defined and the manifest's features granted,
 * and each test it defines run with the console captured; then a report,
 * for a person or as JSON. */
#include "badger/tool.h"

#include "tool_internal.h"

#include "badger/assert.h"
#include "badger/fmt.h"
#include "badger/json.h"
#include "badger/memory.h"
#include "badger/str.h"
#include "badger/stream.h"
#include "badger/vfs.h"

#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

/* What a test file's name ends with (decision 0011). */
#define TB_TOOL_TEST_SUFFIX "_test.rb"
/* What a Ruby file's name ends with, which a require leaves out. */
#define TB_TOOL_RUBY_SUFFIX ".rb"
/* The directory a build writes, which holds no test of the project's own. */
#define TB_TOOL_OUT_DIRECTORY "out"
/* What begins each line under a test that did not pass. */
#define TB_TOOL_INDENT "    "

/* ---------------------------------------------------------------------------
 * Text that grows: what a test writes, and what is said of it.
 * ------------------------------------------------------------------------- */

typedef struct tb_tool_text
{
    char *bytes;
    size_t length;
    size_t capacity;
} tb_tool_text;

static bool tb_tool_text_append(tb_tool_text *text, const char *bytes, size_t length)
{
    size_t needed = text->length + length;
    if (needed < length || needed == SIZE_MAX)
    {
        return false;
    }
    if (needed + 1 > text->capacity)
    {
        size_t capacity = text->capacity == 0 ? 256 : text->capacity;
        while (capacity < needed + 1)
        {
            capacity = capacity * 2;
        }
        text->bytes = (char *)tb_realloc(text->bytes, capacity);
        text->capacity = capacity;
    }
    if (length > 0)
    {
        memcpy(text->bytes + text->length, bytes, length);
    }
    text->length = needed;
    text->bytes[needed] = '\0';
    return true;
}

/* The text, terminated, taken from it: the caller frees it with tb_str_free(). */
static char *tb_tool_text_take(tb_tool_text *text)
{
    char *taken = tb_str_dup(NULL, text->length == 0 ? "" : text->bytes);
    tb_free(text->bytes);
    *text = TB_LITERAL(tb_tool_text){0};
    return taken;
}

static bool tb_tool_capture_write(void *context, tb_script_stream stream, const char *bytes,
                                  size_t length)
{
    (void)stream;
    return tb_tool_text_append((tb_tool_text *)context, bytes, length);
}

/* A test reads no input: its standard input is empty. */
static bool tb_tool_capture_read(void *context, char *bytes, size_t capacity, size_t *length)
{
    (void)context;
    (void)bytes;
    (void)capacity;
    *length = 0;
    return true;
}

static bool tb_tool_capture_flush(void *context)
{
    (void)context;
    return true;
}

/* A console that keeps what is written to either stream, in order. */
static tb_script_console tb_tool_capture(tb_tool_text *text)
{
    tb_script_console console = {tb_tool_capture_write, tb_tool_capture_read, tb_tool_capture_flush,
                                 text};
    return console;
}

/* ---------------------------------------------------------------------------
 * The test files.
 * ------------------------------------------------------------------------- */

typedef struct tb_tool_names
{
    char **names;
    size_t count;
    size_t capacity;
} tb_tool_names;

static void tb_tool_names_push(tb_tool_names *names, char *name)
{
    if (names->count == names->capacity)
    {
        names->capacity = names->capacity == 0 ? 16 : names->capacity * 2;
        names->names = (char **)tb_realloc(names->names, names->capacity * sizeof(char *));
    }
    names->names[names->count] = name;
    names->count += 1;
}

static void tb_tool_names_release(tb_tool_names *names)
{
    for (size_t index = 0; index < names->count; index++)
    {
        tb_str_free(NULL, names->names[index]);
    }
    tb_free(names->names);
    *names = TB_LITERAL(tb_tool_names){0};
}

/* A directory's entries, as tb_vfs_list() gives them: each name, and
 * whether it is a directory. */
typedef struct tb_tool_listing
{
    const char *directory;
    tb_tool_names files;
    tb_tool_names directories;
} tb_tool_listing;

static void tb_tool_list_one(void *context, const char *name, size_t length,
                             const tb_vfs_info *info)
{
    tb_tool_listing *listing = (tb_tool_listing *)context;
    char *path = listing->directory[0] == '\0'
                     ? tb_fmt_string(NULL, "%.*s", (int)length, name)
                     : tb_fmt_string(NULL, "%s/%.*s", listing->directory, (int)length, name);
    bool hidden = length > 0 && (name[0] == '.' || name[0] == '_');
    bool out = listing->directory[0] == '\0' && length == sizeof(TB_TOOL_OUT_DIRECTORY) - 1 &&
               memcmp(name, TB_TOOL_OUT_DIRECTORY, length) == 0;
    if (info->kind == TB_VFS_DIRECTORY && !hidden && !out)
    {
        tb_tool_names_push(&listing->directories, path);
        return;
    }
    if (info->kind == TB_VFS_FILE && tb_str_ends_with(path, TB_TOOL_TEST_SUFFIX))
    {
        tb_tool_names_push(&listing->files, path);
        return;
    }
    tb_str_free(NULL, path);
}

/* Every test file under a directory of the VFS, depth first, each
 * directory's entries in the order of their bytes. */
static void tb_tool_find(tb_vfs *vfs, const char *directory, tb_tool_names *found)
{
    tb_tool_listing listing = {directory, {0}, {0}};
    (void)tb_vfs_list(vfs, directory, tb_str_length(directory), tb_tool_list_one, &listing);
    for (size_t index = 0; index < listing.files.count; index++)
    {
        tb_tool_names_push(found, listing.files.names[index]);
        listing.files.names[index] = NULL;
    }
    for (size_t index = 0; index < listing.directories.count; index++)
    {
        tb_tool_find(vfs, listing.directories.names[index], found);
    }
    tb_tool_names_release(&listing.files);
    tb_tool_names_release(&listing.directories);
}

/* ---------------------------------------------------------------------------
 * Results.
 * ------------------------------------------------------------------------- */

typedef struct tb_tool_result
{
    char *file;
    /* The test's name; "" for a file that could not be required. */
    char *name;
    tb_script_test_status status;
    /* Where it failed, "file:line"; "" when it passed, or for an error. */
    char *location;
    /* Why it did not pass; "" when it did. */
    char *message;
    /* What it wrote. */
    char *output;
} tb_tool_result;

typedef struct tb_tool_report
{
    const tb_tool_test_options *options;
    const tb_script_console *console;
    bool color; /* Whether the output stream is colored (badger/color.h). */
    tb_tool_result *results;
    size_t count;
    size_t capacity;
    size_t passed;
    size_t failed;
    size_t errored;
} tb_tool_report;

static void tb_tool_write(const tb_tool_report *report, const char *format, ...)
{
    va_list arguments = TB_ZERO;
    va_start(arguments, format);
    char *text = tb_fmt_vstring(NULL, format, arguments);
    va_end(arguments);
    (void)report->console->write_stream(report->console->context, TB_SCRIPT_OUTPUT, text,
                                        tb_str_length(text));
    tb_str_free(NULL, text);
}

/* Each line of a text, indented, for a person: what a test wrote, or why. */
static void tb_tool_write_indented(const tb_tool_report *report, const char *text)
{
    size_t start = 0;
    size_t length = tb_str_length(text);
    while (start < length)
    {
        size_t end = tb_str_find_char(text, start, TB_STR_END, '\n');
        size_t stop = end == TB_STR_NOT_FOUND ? length : end;
        tb_tool_write(report, "%s%.*s\n", TB_TOOL_INDENT, (int)(stop - start), text + start);
        start = stop + 1;
    }
}

/* A word of the report in a style, where the output is colored. */
static void tb_tool_write_word(const tb_tool_report *report, tb_color_style style, const char *word)
{
    if (report->color)
    {
        tb_tool_write(report, "%s%s%s", tb_color_style_escape(style), word, TB_COLOR_RESET);
    }
    else
    {
        tb_tool_write(report, "%s", word);
    }
}

static const char *tb_tool_status_word(tb_script_test_status status)
{
    switch (status)
    {
    case TB_SCRIPT_TEST_PASSED:
        return "PASS";
    case TB_SCRIPT_TEST_FAILED:
        return "FAIL";
    case TB_SCRIPT_TEST_ERRORED:
        return "ERROR";
    }
    return "?";
}

/* PASS green, FAIL red and ERROR yellow. */
static tb_color_style tb_tool_status_style(tb_script_test_status status)
{
    switch (status)
    {
    case TB_SCRIPT_TEST_PASSED:
        return TB_COLOR_STYLE_SUCCESS;
    case TB_SCRIPT_TEST_FAILED:
        return TB_COLOR_STYLE_ERROR;
    case TB_SCRIPT_TEST_ERRORED:
        return TB_COLOR_STYLE_WARNING;
    }
    return TB_COLOR_STYLE_PLAIN;
}

/* A result's lines, for a person: the status word in a column of five. */
static void tb_tool_write_result(const tb_tool_report *report, const tb_tool_result *result)
{
    const char *const word = tb_tool_status_word(result->status);
    tb_tool_write_word(report, tb_tool_status_style(result->status), word);
    tb_tool_write(report, "%*s %s%s%s\n", (int)(5u - tb_str_length(word)), "", result->file,
                  result->name[0] == '\0' ? "" : " ", result->name);
    if (result->status == TB_SCRIPT_TEST_PASSED)
    {
        return;
    }
    if (result->location[0] != '\0')
    {
        tb_tool_write(report, "%s%s: %s\n", TB_TOOL_INDENT, result->location, result->message);
    }
    else
    {
        tb_tool_write_indented(report, result->message);
    }
    if (result->output[0] != '\0')
    {
        tb_tool_write(report, "%swrote:\n", TB_TOOL_INDENT);
        tb_tool_write_indented(report, result->output);
    }
}

/* Adds a result, which it takes, and writes it for a person as it comes. */
static void tb_tool_add(tb_tool_report *report, tb_tool_result result)
{
    if (report->count == report->capacity)
    {
        report->capacity = report->capacity == 0 ? 16 : report->capacity * 2;
        report->results = (tb_tool_result *)tb_realloc(report->results,
                                                       report->capacity * sizeof(tb_tool_result));
    }
    report->results[report->count] = result;
    report->count += 1;
    if (result.status == TB_SCRIPT_TEST_PASSED)
    {
        report->passed += 1;
    }
    else if (result.status == TB_SCRIPT_TEST_FAILED)
    {
        report->failed += 1;
    }
    else
    {
        report->errored += 1;
    }
    if (!report->options->json)
    {
        tb_tool_write_result(report, &report->results[report->count - 1]);
    }
}

static void tb_tool_report_release(tb_tool_report *report)
{
    for (size_t index = 0; index < report->count; index++)
    {
        tb_tool_result *result = &report->results[index];
        tb_str_free(NULL, result->file);
        tb_str_free(NULL, result->name);
        tb_str_free(NULL, result->location);
        tb_str_free(NULL, result->message);
        tb_str_free(NULL, result->output);
    }
    tb_free(report->results);
}

static void tb_tool_json_string(tb_json_writer *writer, const char *key, const char *value)
{
    (void)tb_json_write_key(writer, key, tb_str_length(key));
    (void)tb_json_write_string(writer, value, tb_str_length(value));
}

static void tb_tool_json_count(tb_json_writer *writer, const char *key, size_t value)
{
    (void)tb_json_write_key(writer, key, tb_str_length(key));
    (void)tb_json_write_uint64(writer, (uint64_t)value);
}

/* The report as one JSON document, on the output stream. */
static void tb_tool_write_json(const tb_tool_report *report)
{
    tb_stream sink = {0};
    tb_stream_open_buffer(NULL, &sink);
    tb_json_writer *writer = tb_json_writer_create(&sink, TB_JSON_INDENTED, NULL);
    (void)tb_json_write_begin_object(writer);
    (void)tb_json_write_key(writer, "tests", 5);
    (void)tb_json_write_begin_array(writer);
    for (size_t index = 0; index < report->count; index++)
    {
        const tb_tool_result *result = &report->results[index];
        (void)tb_json_write_begin_object(writer);
        tb_tool_json_string(writer, "file", result->file);
        tb_tool_json_string(writer, "name", result->name);
        tb_tool_json_string(writer, "status", tb_script_test_status_name(result->status));
        tb_tool_json_string(writer, "location", result->location);
        tb_tool_json_string(writer, "message", result->message);
        tb_tool_json_string(writer, "output", result->output);
        (void)tb_json_write_end_object(writer);
    }
    (void)tb_json_write_end_array(writer);
    tb_tool_json_count(writer, "passed", report->passed);
    tb_tool_json_count(writer, "failed", report->failed);
    tb_tool_json_count(writer, "errored", report->errored);
    (void)tb_json_write_end_object(writer);
    (void)tb_json_writer_finish(writer);
    tb_json_writer_destroy(writer);
    size_t length = 0;
    const unsigned char *bytes = tb_stream_buffer_bytes(&sink, &length);
    if (bytes != NULL)
    {
        (void)report->console->write_stream(report->console->context, TB_SCRIPT_OUTPUT,
                                            (const char *)bytes, length);
    }
    (void)tb_stream_close(&sink);
}

/* The summary, for a person: "ok" when nothing failed, as Go says it. */
static void tb_tool_write_summary(const tb_tool_report *report)
{
    if (report->count == 0)
    {
        tb_tool_write_word(report, TB_COLOR_STYLE_SUCCESS, "ok");
        tb_tool_write(report, "    no tests to run\n");
        return;
    }
    if (report->failed == 0 && report->errored == 0)
    {
        tb_tool_write_word(report, TB_COLOR_STYLE_SUCCESS, "ok");
        tb_tool_write(report, "    %zu passed\n", report->passed);
        return;
    }
    tb_tool_write_word(report, TB_COLOR_STYLE_ERROR, "FAIL");
    tb_tool_write(report, "  %zu passed, %zu failed, %zu errored\n", report->passed, report->failed,
                  report->errored);
}

/* ---------------------------------------------------------------------------
 * Running the tests of a file.
 * ------------------------------------------------------------------------- */

/* A result's message, as tb_tool_say_raised() or tb_tool_say_not_loaded()
 * writes an error, without its last line break. */
static char *tb_tool_describe(const tb_script_error *error, bool loading)
{
    tb_tool_text text = {0};
    tb_script_console console = tb_tool_capture(&text);
    if (loading)
    {
        tb_tool_say_not_loaded(&console, error);
    }
    else
    {
        tb_tool_say_raised(&console, error);
    }
    while (text.length > 0 && text.bytes[text.length - 1] == '\n')
    {
        text.length -= 1;
        text.bytes[text.length] = '\0';
    }
    return tb_tool_text_take(&text);
}

static bool tb_tool_selected(const tb_tool_test_options *options, const char *name)
{
    if (options->run == NULL || options->run[0] == '\0')
    {
        return true;
    }
    return tb_str_find(name, 0, TB_STR_END, options->run) != TB_STR_NOT_FOUND;
}

/* A result for a test that ran: how it ended, where, why, and what it wrote. */
static tb_tool_result tb_tool_result_of(tb_script *script, const char *file, const char *name,
                                        tb_script_test_status status, tb_tool_text *output)
{
    const tb_script_error *error = tb_script_last_error(script);
    tb_tool_result result = {0};
    result.file = tb_str_dup(NULL, file);
    result.name = tb_str_dup(NULL, name);
    result.status = status;
    result.output = tb_tool_text_take(output);
    if (status == TB_SCRIPT_TEST_FAILED)
    {
        result.location = tb_fmt_string(NULL, "%s:%d", error->file, (int)error->line);
        result.message = tb_str_dup(NULL, error->message);
    }
    else if (status == TB_SCRIPT_TEST_ERRORED)
    {
        result.location = tb_str_dup(NULL, "");
        result.message = tb_tool_describe(error, false);
    }
    else
    {
        result.location = tb_str_dup(NULL, "");
        result.message = tb_str_dup(NULL, "");
    }
    return result;
}

/* A result for a file that could not be required, or run. */
static tb_tool_result tb_tool_file_error(const char *file, char *message, tb_tool_text *output)
{
    tb_tool_result result = {0};
    result.file = tb_str_dup(NULL, file);
    result.name = tb_str_dup(NULL, "");
    result.status = TB_SCRIPT_TEST_ERRORED;
    result.location = tb_str_dup(NULL, "");
    result.message = message;
    result.output = tb_tool_text_take(output);
    return result;
}

/* Requires one test file in a state of its own, and runs each test it
 * defines that the options select. */
static void tb_tool_test_file(tb_tool_report *report, const tb_tool_session *session,
                              const char *file)
{
    tb_tool_text output = {0};
    tb_script_console captured = tb_tool_capture(&output);
    tb_script_config config = tb_tool_script_config(session);
    config.console = &captured;
    config.test = true;
    tb_script *script = NULL;
    tb_script_result made = tb_script_create(&config, &script);
    if (made != TB_SCRIPT_OK)
    {
        tb_tool_add(report, tb_tool_file_error(file,
                                               tb_fmt_string(NULL,
                                                             "the Ruby runtime could not start: "
                                                             "%s",
                                                             tb_script_result_name(made)),
                                               &output));
        return;
    }
    char *required =
        tb_str_sub(NULL, file, 0, tb_str_length(file) - (sizeof(TB_TOOL_RUBY_SUFFIX) - 1));
    tb_script_result loaded = tb_script_require(script, required);
    tb_str_free(NULL, required);
    if (loaded != TB_SCRIPT_OK)
    {
        tb_tool_add(report,
                    tb_tool_file_error(file, tb_tool_describe(tb_script_last_error(script), true),
                                       &output));
        tb_script_destroy(script);
        return;
    }
    /* What the file wrote as it loaded belongs to no test. */
    char *dropped = tb_tool_text_take(&output);
    tb_str_free(NULL, dropped);
    size_t count = tb_script_test_count(script);
    for (size_t index = 0; index < count; index++)
    {
        char *name = tb_str_dup(NULL, tb_script_test_name(script, index));
        if (tb_tool_selected(report->options, name))
        {
            tb_script_test_status status = TB_SCRIPT_TEST_PASSED;
            tb_script_result ran = tb_script_test_run(script, index, &status);
            if (ran != TB_SCRIPT_OK)
            {
                status = TB_SCRIPT_TEST_ERRORED;
            }
            tb_tool_add(report, tb_tool_result_of(script, file, name, status, &output));
        }
        tb_str_free(NULL, name);
    }
    char *left = tb_tool_text_take(&output);
    tb_str_free(NULL, left);
    tb_script_destroy(script);
}

int tb_tool_test(const tb_tool_test_options *options)
{
    TB_ASSERT(options != NULL && options->directory != NULL);
    tb_tool_session session = {0};
    tb_tool_begin(&session, options->console, options->color);
    TB_ASSERT(session.console != NULL && session.script_console != NULL);
    tb_tool_report report = {0};
    report.options = options;
    report.console = session.script_console;
    report.color = tb_tool_colors(session.script_console, options->color, TB_PROCESS_OUTPUT);
    tb_tool_names files = {0};
    int code = TB_TOOL_EXIT_FAILURE;
    if (!tb_tool_open(&session, options->directory))
    {
        goto done;
    }
    tb_tool_find(session.vfs, "", &files);
    for (size_t index = 0; index < files.count; index++)
    {
        tb_tool_test_file(&report, &session, files.names[index]);
    }
    if (options->json)
    {
        tb_tool_write_json(&report);
    }
    else
    {
        tb_tool_write_summary(&report);
    }
    code = report.failed == 0 && report.errored == 0 ? TB_TOOL_EXIT_SUCCESS : TB_TOOL_EXIT_FAILURE;
done:
    (void)session.console->flush(session.console->context);
    tb_tool_names_release(&files);
    tb_tool_report_release(&report);
    tb_tool_close(&session);
    return code;
}
