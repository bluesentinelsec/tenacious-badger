#include "level_console.h"

#include "badger/assert.h"
#include "badger/fmt.h"
#include "badger/memory.h"

#include <string.h>

#define LEVEL_CONSOLE_FIRST_LINES 256u
#define LEVEL_CONSOLE_FIRST_TEXT 8192u

static const char *const level_severity_names[LEVEL_SEVERITY_COUNT] = {"Debug", "Info", "Warning",
                                                                       "Error", "Command"};

const char *level_severity_name(level_severity severity)
{
    return (size_t)severity < LEVEL_SEVERITY_COUNT ? level_severity_names[severity] : "Line";
}

void level_console_init(level_console *console)
{
    TB_ASSERT(console != NULL);
    *console = TB_LITERAL(level_console){0};
}

void level_console_free(level_console *console)
{
    TB_ASSERT(console != NULL);
    tb_free(console->lines);
    tb_free(console->text);
    *console = TB_LITERAL(level_console){0};
}

void level_console_clear(level_console *console)
{
    TB_ASSERT(console != NULL);
    console->line_count = 0;
    console->text_length = 0;
    memset(console->counts, 0, sizeof(console->counts));
    console->revision++;
}

/* Let the oldest quarter of the lines go, and their text. */
static void level_console_drop(level_console *console)
{
    const size_t gone = console->line_count / 4u;
    const uint32_t from = console->lines[gone].offset;

    for (size_t index = 0; index < gone; index++)
    {
        console->counts[console->lines[index].severity]--;
    }
    memmove(console->text, console->text + from, console->text_length - from);
    console->text_length -= from;
    memmove(console->lines, console->lines + gone,
            (console->line_count - gone) * sizeof(*console->lines));
    console->line_count -= gone;
    for (size_t index = 0; index < console->line_count; index++)
    {
        console->lines[index].offset -= from;
    }
}

void level_console_log(level_console *console, level_severity severity, double time,
                       const char *text)
{
    const size_t whole = text != NULL ? tb_str_length(text) : 0;
    const size_t length = whole < LEVEL_CONSOLE_LINE ? whole : LEVEL_CONSOLE_LINE;

    TB_ASSERT(console != NULL);
    TB_ASSERT((size_t)severity < LEVEL_SEVERITY_COUNT);
    if (console->line_count == LEVEL_CONSOLE_MOST_LINES)
    {
        level_console_drop(console);
    }
    if (console->line_count == console->line_capacity)
    {
        console->line_capacity =
            console->line_capacity == 0 ? LEVEL_CONSOLE_FIRST_LINES : console->line_capacity * 2;
        console->lines = (level_console_line *)tb_realloc_array(
            console->lines, console->line_capacity, sizeof(*console->lines));
    }
    if (console->text_length + length > console->text_capacity)
    {
        console->text_capacity =
            console->text_capacity == 0 ? LEVEL_CONSOLE_FIRST_TEXT : console->text_capacity * 2;
        console->text = (char *)tb_realloc(console->text, console->text_capacity);
    }
    if (length > 0)
    {
        memcpy(console->text + console->text_length, text, length);
    }
    console->lines[console->line_count] =
        TB_LITERAL(level_console_line){.time = time,
                                       .offset = (uint32_t)console->text_length,
                                       .length = (uint32_t)length,
                                       .severity = (uint8_t)severity};
    console->text_length += length;
    console->line_count++;
    console->counts[severity]++;
    console->revision++;
}

tb_text level_console_text(const level_console *console, size_t line)
{
    TB_ASSERT(console != NULL);
    if (line >= console->line_count)
    {
        return tb_text_make("", 0);
    }
    return tb_text_make(console->text + console->lines[line].offset, console->lines[line].length);
}

static char level_lower(char letter)
{
    return letter >= 'A' && letter <= 'Z' ? (char)(letter - 'A' + 'a') : letter;
}

/* Whether text holds other text, whatever the case of its letters. */
static bool level_text_holds(tb_text text, tb_text search)
{
    if (search.length == 0)
    {
        return true;
    }
    for (size_t at = 0; at + search.length <= text.length; at++)
    {
        size_t same = 0;
        while (same < search.length &&
               level_lower(text.bytes[at + same]) == level_lower(search.bytes[same]))
        {
            same++;
        }
        if (same == search.length)
        {
            return true;
        }
    }
    return false;
}

bool level_console_shows(const level_console *console, size_t line, uint32_t mask, tb_text search)
{
    TB_ASSERT(console != NULL);
    if (line >= console->line_count || (mask & (1u << console->lines[line].severity)) == 0)
    {
        return false;
    }
    return level_text_holds(level_console_text(console, line), search);
}

/* ---------------------------------------------------------------------------
 * The command line.
 * ------------------------------------------------------------------------- */

size_t level_console_split(tb_text text, tb_text *words)
{
    size_t count = 0;
    size_t at = 0;

    TB_ASSERT(words != NULL);
    while (at < text.length && count < LEVEL_CONSOLE_WORDS)
    {
        while (at < text.length && text.bytes[at] == ' ')
        {
            at++;
        }
        const size_t from = at;
        while (at < text.length && text.bytes[at] != ' ')
        {
            at++;
        }
        if (at > from)
        {
            words[count] = tb_text_make(text.bytes + from, at - from);
            count++;
        }
    }
    return count;
}

void level_console_remember(level_console *console, const char *text)
{
    TB_ASSERT(console != NULL && text != NULL);
    const bool repeated = console->history_count > 0 &&
                          tb_str_equal(console->history[console->history_count - 1u], text);

    if (text[0] != '\0' && !repeated)
    {
        if (console->history_count == LEVEL_CONSOLE_HISTORY)
        {
            memmove(console->history, console->history + 1,
                    (LEVEL_CONSOLE_HISTORY - 1u) * sizeof(console->history[0]));
            console->history_count--;
        }
        (void)tb_fmt_buffer(console->history[console->history_count], LEVEL_CONSOLE_LINE, "%s",
                            text);
        console->history_count++;
    }
    console->history_at = console->history_count;
}

const char *level_console_recall(level_console *console, bool older)
{
    TB_ASSERT(console != NULL);
    if (older)
    {
        if (console->history_at == 0)
        {
            return NULL;
        }
        console->history_at--;
        return console->history[console->history_at];
    }
    if (console->history_at >= console->history_count)
    {
        return "";
    }
    console->history_at++;
    return console->history_at < console->history_count ? console->history[console->history_at]
                                                        : "";
}

/* Whether a name begins with a prefix, whatever the case. */
static bool level_begins(const char *name, tb_text prefix)
{
    for (size_t at = 0; at < prefix.length; at++)
    {
        if (name[at] == '\0' || level_lower(name[at]) != level_lower(prefix.bytes[at]))
        {
            return false;
        }
    }
    return true;
}

const char *level_console_complete(const level_command *commands, size_t count, tb_text prefix,
                                   tb_text current)
{
    const char *first = NULL;
    bool passed = false;

    TB_ASSERT(commands != NULL || count == 0);
    for (size_t index = 0; index < count; index++)
    {
        const char *const name = commands[index].name;
        if (!level_begins(name, prefix))
        {
            continue;
        }
        first = first != NULL ? first : name;
        if (passed)
        {
            return name;
        }
        passed = tb_text_equal(tb_text_from_cstr(name), current);
    }
    return first;
}

bool level_console_run(level_console *console, const level_command *commands, size_t count,
                       const char *text, double time, void *user)
{
    char line[LEVEL_CONSOLE_LINE + 48u] = {0};
    tb_text words[LEVEL_CONSOLE_WORDS] = TB_ZERO;

    TB_ASSERT(console != NULL && text != NULL);
    TB_ASSERT(commands != NULL || count == 0);
    const size_t word_count = level_console_split(tb_text_from_cstr(text), words);
    if (word_count == 0)
    {
        return false;
    }
    (void)tb_fmt_buffer(line, sizeof(line), "> %s", text);
    level_console_log(console, LEVEL_LOG_COMMAND, time, line);
    level_console_remember(console, text);
    for (size_t index = 0; index < count; index++)
    {
        if (tb_text_equal(tb_text_from_cstr(commands[index].name), words[0]))
        {
            commands[index].run(user, words, word_count);
            return true;
        }
    }
    (void)tb_fmt_buffer(line, sizeof(line), "No command is named \"%.*s\". Type help.",
                        (int)words[0].length, words[0].bytes);
    level_console_log(console, LEVEL_LOG_ERROR, time, line);
    return false;
}
