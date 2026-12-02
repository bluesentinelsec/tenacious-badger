#define _CRT_SECURE_NO_WARNINGS /* getenv returns borrowed storage by design. */
/* Color in console text (badger/color.h): the policy over a stream's facts,
 * the process's one answer for each standard stream, and styled writing of
 * text, diagnostics and diffs. */
#include "badger/color.h"

#include "badger/assert.h"
#include "badger/platform.h"
#include "badger/str.h"

#include "bytes.h"

#include <stdlib.h>
#include <string.h>

/* What the process's answer for a stream holds: not yet decided, or the
 * answer. */
enum
{
    TB_COLOR_UNDECIDED = 0,
    TB_COLOR_PLAIN_ANSWER = 1,
    TB_COLOR_COLORED_ANSWER = 2
};

/* The number of standard streams the process writes. */
#define TB_COLOR_STREAM_COUNT 2u

/* The process's policy, and its answer for each stream. */
static tb_platform_atomic_u32 tb_color_when_setting = {TB_COLOR_AUTO};
static tb_platform_atomic_u32 tb_color_answers[TB_COLOR_STREAM_COUNT] = {{TB_COLOR_UNDECIDED},
                                                                         {TB_COLOR_UNDECIDED}};

/* -------------------------------------------------------------------------
 * The policy.
 * ------------------------------------------------------------------------- */

static bool tb_color_is_set(const char *value)
{
    return value != NULL && value[0] != '\0';
}

/* FORCE_COLOR and CLICOLOR_FORCE force color when set, not empty, and not
 * "0", which the programs that read them take to mean "do not force". */
static bool tb_color_forces(const char *value)
{
    return tb_color_is_set(value) && !tb_str_equal(value, "0");
}

bool tb_color_decide(tb_color_when when, const tb_color_facts *facts)
{
    TB_ASSERT(facts != NULL);
    if (when == TB_COLOR_NEVER)
    {
        return false;
    }
    if (when == TB_COLOR_ALWAYS)
    {
        return true;
    }
    if (tb_color_is_set(facts->no_color))
    {
        return false;
    }
    if (tb_color_forces(facts->force_color) || tb_color_forces(facts->clicolor_force))
    {
        return true;
    }
    if (!facts->terminal)
    {
        return false;
    }
    if (facts->term != NULL && tb_str_equal(facts->term, "dumb"))
    {
        return false;
    }
    return facts->escapes;
}

bool tb_color_for(tb_color_when when, tb_process_stream stream)
{
    tb_color_facts facts = TB_COLOR_FACTS_INIT;

    facts.no_color = getenv("NO_COLOR");
    facts.force_color = getenv("FORCE_COLOR");
    facts.clicolor_force = getenv("CLICOLOR_FORCE");
    facts.term = getenv("TERM");
    if (stream == TB_PROCESS_ERROR)
    {
        facts.terminal = tb_process_error_is_terminal();
    }
    else
    {
        facts.terminal = tb_process_output_is_terminal();
    }
    /* Escapes are turned on only where they may be used: never leaves the
     * console as it was. */
    if (facts.terminal && when != TB_COLOR_NEVER)
    {
        facts.escapes = tb_process_enable_escapes(stream);
    }
    return tb_color_decide(when, &facts);
}

void tb_color_set_when(tb_color_when when)
{
    tb_platform_atomic_u32_store(&tb_color_when_setting, (uint32_t)when);
    for (size_t index = 0; index < TB_COLOR_STREAM_COUNT; index++)
    {
        tb_platform_atomic_u32_store(&tb_color_answers[index], TB_COLOR_UNDECIDED);
    }
}

tb_color_when tb_color_get_when(void)
{
    return (tb_color_when)tb_platform_atomic_u32_load(&tb_color_when_setting);
}

bool tb_color_enabled(tb_process_stream stream)
{
    const size_t index = stream == TB_PROCESS_ERROR ? 1u : 0u;
    const uint32_t answer = tb_platform_atomic_u32_load(&tb_color_answers[index]);

    if (answer != TB_COLOR_UNDECIDED)
    {
        return answer == TB_COLOR_COLORED_ANSWER;
    }
    const bool colored = tb_color_for(tb_color_get_when(), stream);
    tb_platform_atomic_u32_store(&tb_color_answers[index],
                                 colored ? TB_COLOR_COLORED_ANSWER : TB_COLOR_PLAIN_ANSWER);
    return colored;
}

const char *tb_color_when_name(tb_color_when when)
{
    switch (when)
    {
    case TB_COLOR_AUTO:
        return "auto";
    case TB_COLOR_ALWAYS:
        return "always";
    case TB_COLOR_NEVER:
        return "never";
    }
    return "unknown";
}

/* -------------------------------------------------------------------------
 * Styled writing.
 * ------------------------------------------------------------------------- */

const char *tb_color_style_escape(tb_color_style style)
{
    switch (style)
    {
    case TB_COLOR_STYLE_PLAIN:
        return "";
    case TB_COLOR_STYLE_ERROR:
        return "\x1b[1;31m";
    case TB_COLOR_STYLE_WARNING:
        return "\x1b[1;33m";
    case TB_COLOR_STYLE_NOTE:
        return "\x1b[2m";
    case TB_COLOR_STYLE_SUCCESS:
        return "\x1b[32m";
    case TB_COLOR_STYLE_HEADING:
        return "\x1b[1m";
    case TB_COLOR_STYLE_EMPHASIS:
        return "\x1b[1;36m";
    case TB_COLOR_STYLE_DIM:
        return "\x1b[2m";
    case TB_COLOR_STYLE_ADDED:
        return "\x1b[32m";
    case TB_COLOR_STYLE_REMOVED:
        return "\x1b[31m";
    }
    return "";
}

/* Whether text in a style gets escapes. */
static bool tb_color_styles(bool colored, tb_color_style style)
{
    return colored && tb_color_style_escape(style)[0] != '\0';
}

static void tb_color_put(tb_fmt_sink *sink, void *context, const char *text)
{
    const size_t length = tb_str_length(text);
    if (length > 0)
    {
        sink(context, text, length);
    }
}

size_t tb_color_vwrite(tb_fmt_sink *sink, void *context, bool colored, tb_color_style style,
                       const char *format, va_list arguments)
{
    const bool styled = tb_color_styles(colored, style);
    size_t written = 0;

    TB_ASSERT(sink != NULL && format != NULL);
    if (styled)
    {
        written += tb_fmt_write(sink, context, "%s", tb_color_style_escape(style));
    }
    written += tb_fmt_vwrite(sink, context, format, arguments);
    if (styled)
    {
        written += tb_fmt_write(sink, context, "%s", TB_COLOR_RESET);
    }
    return written;
}

size_t tb_color_write(tb_fmt_sink *sink, void *context, bool colored, tb_color_style style,
                      const char *format, ...)
{
    va_list arguments;
    va_start(arguments, format);
    const size_t written = tb_color_vwrite(sink, context, colored, style, format, arguments);
    va_end(arguments);
    return written;
}

static void tb_color_to_output(void *context, const char *bytes, size_t length)
{
    (void)context;
    (void)tb_fmt_print("%.*s", (int)length, bytes);
}

static void tb_color_to_error(void *context, const char *bytes, size_t length)
{
    (void)context;
    (void)tb_fmt_print_error("%.*s", (int)length, bytes);
}

size_t tb_color_print(tb_process_stream stream, tb_color_style style, const char *format, ...)
{
    tb_fmt_sink *const sink = stream == TB_PROCESS_ERROR ? tb_color_to_error : tb_color_to_output;
    va_list arguments;

    va_start(arguments, format);
    const size_t written =
        tb_color_vwrite(sink, NULL, tb_color_enabled(stream), style, format, arguments);
    va_end(arguments);
    return written;
}

/* Writes bytes in a style, the escapes around them only when there are any. */
static void tb_color_span(tb_fmt_sink *sink, void *context, bool colored, tb_color_style style,
                          const char *bytes, size_t length)
{
    if (length == 0)
    {
        return;
    }
    const bool styled = tb_color_styles(colored, style);
    if (styled)
    {
        tb_color_put(sink, context, tb_color_style_escape(style));
    }
    sink(context, bytes, length);
    if (styled)
    {
        tb_color_put(sink, context, TB_COLOR_RESET);
    }
}

/* The length of a line of `text` from `start`, without its "\n". */
static size_t tb_color_line_end(const char *text, size_t start, size_t length)
{
    size_t end = start;
    while (end < length && text[end] != '\n')
    {
        end++;
    }
    return end;
}

/* Whether bytes are a rule's name: lowercase letters, digits and hyphens. */
static bool tb_color_is_rule(const char *bytes, size_t length)
{
    if (length == 0)
    {
        return false;
    }
    for (size_t index = 0; index < length; index++)
    {
        const char c = bytes[index];
        const bool allowed = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-';
        if (!allowed)
        {
            return false;
        }
    }
    return true;
}

/* Whether a line begins with `prefix`. */
static bool tb_color_begins(const char *line, size_t length, const char *prefix)
{
    const size_t prefix_length = tb_str_length(prefix);
    return length >= prefix_length && memcmp(line, prefix, prefix_length) == 0;
}

/* A severity a diagnostic may have, as its line spells it. */
typedef struct tb_color_severity
{
    const char *word;   /* "error:", with its colon. */
    const char *marker; /* ": error: ", after a place. */
    tb_color_style style;
} tb_color_severity;

static const tb_color_severity tb_color_severities[] = {
    {"error:", ": error: ", TB_COLOR_STYLE_ERROR},
    {"warning:", ": warning: ", TB_COLOR_STYLE_WARNING},
    {"note:", ": note: ", TB_COLOR_STYLE_NOTE},
};

#define TB_COLOR_SEVERITY_COUNT (sizeof(tb_color_severities) / sizeof(tb_color_severities[0]))

/* Where a line's severity word begins, and which it is: at 0, for a line
 * that begins with one and a space, or after the first ": " that comes
 * before one and a space. NULL when the line has none. */
static const tb_color_severity *tb_color_find_severity(const char *line, size_t length, size_t *at)
{
    const tb_color_severity *found = NULL;
    size_t best = TB_BYTES_NOT_FOUND;

    for (size_t index = 0; index < TB_COLOR_SEVERITY_COUNT; index++)
    {
        const tb_color_severity *const severity = &tb_color_severities[index];
        const size_t word_length = tb_str_length(severity->word);
        if (tb_color_begins(line, length, severity->word) &&
            (length == word_length || line[word_length] == ' '))
        {
            *at = 0;
            return severity;
        }
        const size_t where =
            tb_bytes_find(line, 0, length, severity->marker, tb_str_length(severity->marker));
        if (where != TB_BYTES_NOT_FOUND && (found == NULL || where + 2 < best))
        {
            best = where + 2;
            found = severity;
        }
    }
    *at = best;
    return found;
}

/* One line of a diagnostic, without its "\n". */
static void tb_color_diagnostic_line(tb_fmt_sink *sink, void *context, const char *line,
                                     size_t length)
{
    size_t at = 0;
    const tb_color_severity *const severity = tb_color_find_severity(line, length, &at);

    if (severity == NULL)
    {
        tb_color_span(sink, context, false, TB_COLOR_STYLE_PLAIN, line, length);
        return;
    }
    const size_t word_end = at + tb_str_length(severity->word);
    if (at > 0)
    {
        /* The place with its colon, bold, then the space before the word. */
        tb_color_span(sink, context, true, TB_COLOR_STYLE_HEADING, line, at - 1);
        sink(context, " ", 1);
    }
    tb_color_span(sink, context, true, severity->style, line + at, word_end - at);
    /* " [rule]" at the end, dim. */
    size_t rule = length;
    if (length > word_end + 3 && line[length - 1] == ']')
    {
        const size_t open = tb_bytes_rfind(line, word_end, length, " [", 2);
        if (open != TB_BYTES_NOT_FOUND && tb_color_is_rule(line + open + 2, length - open - 3))
        {
            rule = open;
        }
    }
    tb_color_span(sink, context, false, TB_COLOR_STYLE_PLAIN, line + word_end, rule - word_end);
    if (rule < length)
    {
        sink(context, " ", 1);
        tb_color_span(sink, context, true, TB_COLOR_STYLE_DIM, line + rule + 1, length - rule - 1);
    }
}

void tb_color_write_diagnostic(tb_fmt_sink *sink, void *context, bool colored, const char *text,
                               size_t length)
{
    TB_ASSERT(sink != NULL && (text != NULL || length == 0));
    if (!colored)
    {
        if (length > 0)
        {
            sink(context, text, length);
        }
        return;
    }
    size_t start = 0;
    while (start < length)
    {
        const size_t end = tb_color_line_end(text, start, length);
        tb_color_diagnostic_line(sink, context, text + start, end - start);
        if (end < length)
        {
            sink(context, "\n", 1);
        }
        start = end + 1;
    }
}

void tb_color_write_diff(tb_fmt_sink *sink, void *context, bool colored, const char *diff,
                         size_t length)
{
    TB_ASSERT(sink != NULL && (diff != NULL || length == 0));
    if (!colored)
    {
        if (length > 0)
        {
            sink(context, diff, length);
        }
        return;
    }
    size_t start = 0;
    bool header = false;
    while (start < length)
    {
        const size_t end = tb_color_line_end(diff, start, length);
        const char *const line = diff + start;
        const size_t line_length = end - start;
        tb_color_style style = TB_COLOR_STYLE_PLAIN;
        /* A file's header is "--- " then "+++ "; a removed line may begin
         * with "--" too, so the next line decides. */
        if (tb_color_begins(line, line_length, "--- ") && end < length &&
            tb_color_begins(diff + end + 1, length - end - 1, "+++ "))
        {
            style = TB_COLOR_STYLE_HEADING;
            header = true;
        }
        else if (header && tb_color_begins(line, line_length, "+++ "))
        {
            style = TB_COLOR_STYLE_HEADING;
            header = false;
        }
        else if (tb_color_begins(line, line_length, "@@"))
        {
            style = TB_COLOR_STYLE_DIM;
        }
        else if (tb_color_begins(line, line_length, "+"))
        {
            style = TB_COLOR_STYLE_ADDED;
        }
        else if (tb_color_begins(line, line_length, "-"))
        {
            style = TB_COLOR_STYLE_REMOVED;
        }
        tb_color_span(sink, context, true, style, line, line_length);
        if (end < length)
        {
            sink(context, "\n", 1);
        }
        start = end + 1;
    }
}
