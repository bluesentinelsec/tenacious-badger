#include "badger/log.h"
#include "badger/assert.h"
#include "badger/color.h"
#include "badger/fatal.h"
#include "badger/fmt.h"
#include "badger/memory.h"
#include "badger/platform.h"
#include "badger/size.h"
#include "badger/str.h"
#include "badger/thread.h"
#include "badger/utf8.h"
#include "log_internal.h"
#include <limits.h>
#include <string.h>

/* ---------------------------------------------------------------------------
 * State. One process-wide lock guards every logger, handler and level; the
 * effective levels are also kept in atomics, so a filtered record takes no lock.
 * ------------------------------------------------------------------------- */

typedef enum tb_log_destination
{
    /* Below ERROR to standard output, ERROR and above to standard error. */
    TB_LOG_TO_CONSOLE,
    TB_LOG_TO_STDERR,
    TB_LOG_TO_STDOUT,
    TB_LOG_TO_FILE,
    TB_LOG_TO_FUNCTION
} tb_log_destination;

struct tb_log_handler
{
    size_t references;
    bool is_static; /* the root's first handler, never freed */
    tb_log_level level;
    tb_log_formatter formatter;
    tb_log_formatter_function *format_function; /* for TB_LOG_FORMATTER_FUNCTION */
    void *format_context;
    char *format; /* NULL is TB_LOG_DEFAULT_FORMAT */
    tb_log_styler *styler;
    void *styler_context;
    tb_log_destination destination;
    tb_log_file file; /* for TB_LOG_TO_FILE */
    tb_log_handler_write *deliver;
    tb_log_handler_flush_function *deliver_flush;
    void *context;
    size_t failures;      /* writes and flushes that failed */
    bool reported;        /* whether a failure has been said on standard error */
    uint64_t reported_at; /* when, by tb_platform_clock_nanoseconds() */
};

struct tb_log
{
    char *name; /* owned, but the root's */
    size_t name_length;
    tb_log *parent;
    tb_log_level level;
    tb_platform_atomic_u32 effective;
    bool propagate;
    tb_log_handler *handlers[TB_LOG_HANDLER_MOST];
    size_t handler_count;
    /* The fields it carries: one block, the fields and then the bytes of
     * their keys and text. NULL when there are none. */
    tb_log_field *fields;
    size_t field_count;
};

typedef struct tb_log_level_entry
{
    tb_log_level level;
    char name[TB_LOG_LEVEL_NAME_MOST + 1];
} tb_log_level_entry;

/* The engine's own levels, which tb_log_shutdown() keeps. */
#define TB_LOG_ENGINE_LEVEL_COUNT 6
static char tb_log_root_name[] = "root";
/* Fields a record's are gathered in before they need the heap. */
#define TB_LOG_FIELDS_LOCAL 16
#define TB_LOG_NANOSECONDS_PER_SECOND INT64_C(1000000000)
/* Room for "LEVEL 999" and the like. */
#define TB_LOG_LEVEL_LABEL_CAPACITY 16

static tb_mutex tb_log_lock = {0};
/* Across the whole module, while this thread formats or sends a record: a
 * nested call would log inside a record, or take the lock it holds. */
static TB_THREAD_LOCAL bool tb_log_inside = {0};
/* While this thread holds the lock. */
static TB_THREAD_LOCAL bool tb_log_holding = {0};

static tb_log_handler tb_log_default_handler = {
    .references = 1, .is_static = true, .destination = TB_LOG_TO_CONSOLE};
static tb_log tb_log_root = {.name = tb_log_root_name,
                             .name_length = sizeof(tb_log_root_name) - 1,
                             .level = TB_LOG_DEBUG,
                             .effective = {TB_LOG_DEBUG},
                             .handlers = {&tb_log_default_handler},
                             .handler_count = 1};
static tb_log **tb_log_loggers = NULL; /* every logger but the root */
/* How many loggers carry fields: while it is 0, a record without fields of
 * its own asks no logger for any. */
static size_t tb_log_carrying_count = {0};
static size_t tb_log_logger_count = {0};
static size_t tb_log_logger_capacity = {0};

static tb_log_level_entry tb_log_levels[TB_LOG_ENGINE_LEVEL_COUNT + TB_LOG_CUSTOM_LEVEL_MOST] = {
    {TB_LOG_TRACE, "TRACE"},     {TB_LOG_DEBUG, "DEBUG"}, {TB_LOG_INFO, "INFO"},
    {TB_LOG_WARNING, "WARNING"}, {TB_LOG_ERROR, "ERROR"}, {TB_LOG_FATAL, "FATAL"}};
static size_t tb_log_level_count = TB_LOG_ENGINE_LEVEL_COUNT;

static void tb_log_take(void)
{
    tb_mutex_lock(&tb_log_lock);
    tb_log_holding = true;
}

static void tb_log_give(void)
{
    tb_log_holding = false;
    tb_mutex_unlock(&tb_log_lock);
}

/* For a change: refused inside a record. */
static bool tb_log_enter(void)
{
    if (tb_log_inside)
    {
        return false;
    }
    tb_log_inside = true;
    tb_log_take();
    return true;
}

static void tb_log_leave(void)
{
    tb_log_give();
    tb_log_inside = false;
}

/* For a read, which a handler may make: takes the lock unless this thread
 * holds it already, and says whether it took it. */
static bool tb_log_read_begin(void)
{
    if (tb_log_holding)
    {
        return false;
    }
    tb_log_take();
    return true;
}

static void tb_log_read_end(bool taken)
{
    if (taken)
    {
        tb_log_give();
    }
}

static bool tb_log_text_is_valid(const char *bytes, size_t length)
{
    size_t error = {0};
    if (length == 0)
    {
        return true;
    }
    return memchr(bytes, 0, length) == NULL && tb_utf8_validate(bytes, length, &error);
}

static bool tb_log_record_level_is_valid(tb_log_level level)
{
    return level >= 1 && level <= TB_LOG_LEVEL_MOST;
}

static bool tb_log_threshold_is_valid(tb_log_level level)
{
    return level == TB_LOG_NOTSET || level == TB_LOG_OFF || tb_log_record_level_is_valid(level);
}

/* ---------------------------------------------------------------------------
 * Text built for a record: on the stack while it is short.
 * ------------------------------------------------------------------------- */

void tb_log_text_start(tb_log_text *text)
{
    text->bytes = text->local;
    text->length = 0;
    text->capacity = sizeof(text->local);
    text->local[0] = '\0';
}

void tb_log_text_end(tb_log_text *text)
{
    if (text->bytes != text->local)
    {
        tb_free(text->bytes);
    }
    tb_log_text_start(text);
}

/* Appends bytes and keeps the text terminated; running out of memory is fatal. */
void tb_log_text_put(void *context, const char *bytes, size_t length)
{
    tb_log_text *const text = (tb_log_text *)context;
    size_t needed = {0};
    size_t grown = {0};
    if (length == 0)
    {
        return;
    }
    if (!tb_size_add(text->length, length, &needed) || !tb_size_add(needed, 1, &needed))
    {
        tb_fatal("a log record's text is larger than memory");
    }
    if (needed > text->capacity)
    {
        if (!tb_size_grow(text->capacity, needed, 1, &grown))
        {
            tb_fatal("a log record's text is larger than memory");
        }
        if (text->bytes == text->local)
        {
            char *const moved = (char *)tb_malloc(grown);
            memcpy(moved, text->local, text->length + 1);
            text->bytes = moved;
        }
        else
        {
            text->bytes = (char *)tb_realloc(text->bytes, grown);
        }
        text->capacity = grown;
    }
    memcpy(text->bytes + text->length, bytes, length);
    text->length += length;
    text->bytes[text->length] = '\0';
}

void tb_log_text_put_string(tb_log_text *text, const char *string)
{
    tb_log_text_put(text, string, tb_str_length(string));
}

size_t tb_log_text_copy(const tb_log_text *text, char *buffer, size_t capacity)
{
    if (capacity > 0)
    {
        const size_t copied = text->length < capacity ? text->length : capacity - 1;
        memcpy(buffer, text->bytes, copied);
        buffer[copied] = '\0';
    }
    return text->length;
}

/* ---------------------------------------------------------------------------
 * Formats.
 * ------------------------------------------------------------------------- */

/* What a format names in braces. */
typedef enum tb_log_placeholder
{
    TB_LOG_PLACEHOLDER_NONE,
    TB_LOG_PLACEHOLDER_TIME,
    TB_LOG_PLACEHOLDER_LEVEL,
    TB_LOG_PLACEHOLDER_NAME,
    TB_LOG_PLACEHOLDER_MESSAGE,
    TB_LOG_PLACEHOLDER_FILE,
    TB_LOG_PLACEHOLDER_LINE,
    TB_LOG_PLACEHOLDER_THREAD,
    TB_LOG_PLACEHOLDER_FIELDS
} tb_log_placeholder;

static tb_log_placeholder tb_log_placeholder_named(const char *name, size_t length)
{
    static const struct
    {
        const char *name;
        tb_log_placeholder placeholder;
    } placeholders[] = {
        {"time", TB_LOG_PLACEHOLDER_TIME},     {"level", TB_LOG_PLACEHOLDER_LEVEL},
        {"name", TB_LOG_PLACEHOLDER_NAME},     {"message", TB_LOG_PLACEHOLDER_MESSAGE},
        {"file", TB_LOG_PLACEHOLDER_FILE},     {"line", TB_LOG_PLACEHOLDER_LINE},
        {"thread", TB_LOG_PLACEHOLDER_THREAD}, {"fields", TB_LOG_PLACEHOLDER_FIELDS}};
    for (size_t index = 0; index < sizeof(placeholders) / sizeof(placeholders[0]); index++)
    {
        if (tb_str_length(placeholders[index].name) == length &&
            memcmp(placeholders[index].name, name, length) == 0)
        {
            return placeholders[index].placeholder;
        }
    }
    return TB_LOG_PLACEHOLDER_NONE;
}

bool tb_log_format_is_valid(const char *format)
{
    TB_ASSERT(format != NULL);
    const size_t length = tb_str_length(format);
    size_t at = {0};
    if (!tb_log_text_is_valid(format, length))
    {
        return false;
    }
    while (at < length)
    {
        const char *close = NULL;
        if (format[at] == '}')
        {
            if (at + 1 >= length || format[at + 1] != '}')
            {
                return false;
            }
            at += 2;
            continue;
        }
        if (format[at] != '{')
        {
            at++;
            continue;
        }
        if (at + 1 < length && format[at + 1] == '{')
        {
            at += 2;
            continue;
        }
        close = (const char *)(memchr(format + at + 1, '}', length - at - 1));
        if (close == NULL ||
            tb_log_placeholder_named(format + at + 1, (size_t)(close - format) - at - 1) ==
                TB_LOG_PLACEHOLDER_NONE)
        {
            return false;
        }
        at = (size_t)(close - format) + 1;
    }
    return true;
}

/* Days since 1970-01-01 to a civil date, after Howard Hinnant's algorithm. */
static void tb_log_civil_date(int64_t days, int64_t *year, unsigned *month, unsigned *day)
{
    const int64_t shifted = days + 719468;
    const int64_t era = (shifted >= 0 ? shifted : shifted - 146096) / 146097;
    const int64_t day_of_era = shifted - era * 146097;
    const int64_t year_of_era =
        (day_of_era - day_of_era / 1460 + day_of_era / 36524 - day_of_era / 146096) / 365;
    const int64_t day_of_year =
        day_of_era - (365 * year_of_era + year_of_era / 4 - year_of_era / 100);
    const int64_t month_index = (5 * day_of_year + 2) / 153;
    *day = (unsigned)(day_of_year - (153 * month_index + 2) / 5 + 1);
    *month = (unsigned)(month_index < 10 ? month_index + 3 : month_index - 9);
    *year = year_of_era + era * 400 + (*month <= 2 ? 1 : 0);
}

/* Room for the digits of any 64-bit number. */
#define TB_LOG_DIGITS_CAPACITY 20

void tb_log_put_unsigned(tb_log_text *text, uint64_t value)
{
    char digits[TB_LOG_DIGITS_CAPACITY] = {0};
    size_t start = sizeof(digits);
    uint64_t rest = value;
    do
    {
        start--;
        digits[start] = (char)('0' + rest % 10);
        rest /= 10;
    } while (rest > 0);
    tb_log_text_put(text, digits + start, sizeof(digits) - start);
}

void tb_log_put_integer(tb_log_text *text, int64_t value)
{
    if (value >= 0)
    {
        tb_log_put_unsigned(text, (uint64_t)value);
        return;
    }
    tb_log_text_put(text, "-", 1);
    /* The magnitude of INT64_MIN does not fit an int64_t; it fits a uint64_t. */
    tb_log_put_unsigned(text, (uint64_t)(-(value + 1)) + 1);
}

/* Writes a number below 10 to the power of `width` in exactly that many
 * digits, with leading zeros. */
static void tb_log_fixed_digits(char *digits, size_t width, unsigned value)
{
    unsigned rest = value;
    for (size_t index = width; index > 0; index--)
    {
        digits[index - 1] = (char)('0' + rest % 10);
        rest /= 10;
    }
}

void tb_log_put_time(tb_log_text *text, const tb_log_record *record)
{
    static const int64_t seconds_per_day = 86400;
    /* 2026-12-01T09:30:05.123Z, the digits filled in below. */
    char stamp[] = "0000-00-00T00:00:00.000Z";
    int64_t days = record->seconds / seconds_per_day;
    int64_t second_of_day = record->seconds % seconds_per_day;
    int64_t year = {0};
    unsigned month = {0};
    unsigned day = {0};
    if (second_of_day < 0)
    {
        second_of_day += seconds_per_day;
        days--;
    }
    tb_log_civil_date(days, &year, &month, &day);
    if (year < 0 || year > 9999)
    {
        /* A year of another width: rare enough to be formatted the long way. */
        (void)tb_fmt_write(tb_log_text_put, text, "%04lld-%02u-%02uT%02u:%02u:%02u.%03dZ",
                           (long long)year, month, day, (unsigned)(second_of_day / 3600),
                           (unsigned)(second_of_day / 60 % 60), (unsigned)(second_of_day % 60),
                           (int)(record->nanoseconds / 1000000));
        return;
    }
    tb_log_fixed_digits(&stamp[0], 4, (unsigned)year);
    tb_log_fixed_digits(&stamp[5], 2, month);
    tb_log_fixed_digits(&stamp[8], 2, day);
    tb_log_fixed_digits(&stamp[11], 2, (unsigned)(second_of_day / 3600));
    tb_log_fixed_digits(&stamp[14], 2, (unsigned)(second_of_day / 60 % 60));
    tb_log_fixed_digits(&stamp[17], 2, (unsigned)(second_of_day % 60));
    tb_log_fixed_digits(&stamp[20], 3, (unsigned)(record->nanoseconds / 1000000));
    tb_log_text_put(text, stamp, sizeof(stamp) - 1);
}

const char *tb_log_base_name(const char *path)
{
    const char *name = path;
    for (const char *at = path; *at != '\0'; at++)
    {
        if (*at == '/' || *at == '\\')
        {
            name = at + 1;
        }
    }
    return name;
}

/* How a record's `{level}` is written: between a styler's two strings, or
 * in a color of the console color policy's. */
typedef struct tb_log_level_look
{
    const char *before;
    const char *after;
    bool colored;
    tb_color_style style;
} tb_log_level_look;

#define TB_LOG_LEVEL_LOOK_PLAIN {"", "", false, TB_COLOR_STYLE_PLAIN}

/* A level's color: that of the nearest standard level at or below it, so a
 * program's own levels are colored as their neighbors are. */
static tb_color_style tb_log_level_color(tb_log_level level)
{
    if (level >= TB_LOG_ERROR)
    {
        return TB_COLOR_STYLE_ERROR;
    }
    if (level >= TB_LOG_WARNING)
    {
        return TB_COLOR_STYLE_WARNING;
    }
    if (level >= TB_LOG_INFO)
    {
        return TB_COLOR_STYLE_PLAIN;
    }
    return TB_COLOR_STYLE_DIM;
}

static void tb_log_put_level(tb_log_text *text, const tb_log_record *record,
                             const tb_log_level_look *look)
{
    if (look->colored)
    {
        (void)tb_color_write(tb_log_text_put, text, true, look->style, "%s", record->level_name);
        return;
    }
    tb_log_text_put_string(text, look->before);
    tb_log_text_put_string(text, record->level_name);
    tb_log_text_put_string(text, look->after);
}

static void tb_log_put_placeholder(tb_log_text *text, tb_log_placeholder placeholder,
                                   const tb_log_record *record, const tb_log_level_look *look)
{
    switch (placeholder)
    {
    case TB_LOG_PLACEHOLDER_TIME:
        tb_log_put_time(text, record);
        break;
    case TB_LOG_PLACEHOLDER_LEVEL:
        tb_log_put_level(text, record, look);
        break;
    case TB_LOG_PLACEHOLDER_NAME:
        tb_log_text_put_string(text, record->name);
        break;
    case TB_LOG_PLACEHOLDER_MESSAGE:
        tb_log_text_put(text, record->message, record->length);
        break;
    case TB_LOG_PLACEHOLDER_FILE:
        tb_log_text_put_string(text, tb_log_base_name(record->file));
        break;
    case TB_LOG_PLACEHOLDER_LINE:
        tb_log_put_integer(text, record->line);
        break;
    case TB_LOG_PLACEHOLDER_THREAD:
        tb_log_put_unsigned(text, record->thread);
        break;
    case TB_LOG_PLACEHOLDER_FIELDS:
        tb_log_put_fields(text, record);
        break;
    case TB_LOG_PLACEHOLDER_NONE:
        break;
    }
}

/* Writes a record in a valid format, its level as `look` says. */
static void tb_log_render(tb_log_text *text, const char *format, const tb_log_record *record,
                          const tb_log_level_look *look)
{
    const size_t length = tb_str_length(format);
    size_t at = {0};
    while (at < length)
    {
        const char *close = NULL;
        size_t run = {0};
        if ((format[at] == '{' || format[at] == '}') && at + 1 < length &&
            format[at + 1] == format[at])
        {
            tb_log_text_put(text, format + at, 1);
            at += 2;
            continue;
        }
        if (format[at] == '{')
        {
            close = (const char *)(memchr(format + at + 1, '}', length - at - 1));
            TB_ASSERT(close != NULL);
            tb_log_put_placeholder(
                text, tb_log_placeholder_named(format + at + 1, (size_t)(close - format) - at - 1),
                record, look);
            at = (size_t)(close - format) + 1;
            continue;
        }
        while (at + run < length && format[at + run] != '{' && format[at + run] != '}')
        {
            run++;
        }
        tb_log_text_put(text, format + at, run);
        at += run;
    }
}

size_t tb_log_format_record(const char *format, const tb_log_record *record, char *buffer,
                            size_t capacity)
{
    tb_log_text text = {0};
    size_t length = {0};
    const tb_log_level_look plain = TB_LOG_LEVEL_LOOK_PLAIN;
    TB_ASSERT(format != NULL && record != NULL && (buffer != NULL || capacity == 0));
    TB_ASSERT(record->fields != NULL || record->field_count == 0);
    TB_ASSERT(tb_log_format_is_valid(format));
    tb_log_text_start(&text);
    tb_log_render(&text, format, record, &plain);
    length = tb_log_text_copy(&text, buffer, capacity);
    tb_log_text_end(&text);
    return length;
}

/* ---------------------------------------------------------------------------
 * Handlers.
 * ------------------------------------------------------------------------- */

static tb_log_handler *tb_log_handler_make(tb_log_destination destination)
{
    tb_log_handler *const handler = TB_NEW(tb_log_handler);
    handler->references = 1;
    handler->level = TB_LOG_NOTSET;
    handler->destination = destination;
    return handler;
}

/* ERROR and FATAL, and a custom level at or above ERROR, are the error stream.
 * Debug, info, warning and anything milder are standard output. */
static bool tb_log_handler_uses_error(const tb_log_handler *handler, tb_log_level level)
{
    if (handler->destination == TB_LOG_TO_STDERR)
    {
        return true;
    }
    if (handler->destination == TB_LOG_TO_CONSOLE)
    {
        return level >= TB_LOG_ERROR;
    }
    return false;
}

tb_log_handler *tb_log_handler_create_console(void)
{
    return tb_log_handler_make(TB_LOG_TO_CONSOLE);
}

tb_log_handler *tb_log_handler_create_stderr(void)
{
    return tb_log_handler_make(TB_LOG_TO_STDERR);
}

tb_log_handler *tb_log_handler_create_stdout(void)
{
    return tb_log_handler_make(TB_LOG_TO_STDOUT);
}

tb_log_handler *tb_log_handler_create(tb_log_handler_write *write,
                                      tb_log_handler_flush_function *flush, void *context)
{
    tb_log_handler *handler = NULL;
    TB_ASSERT(write != NULL);
    handler = tb_log_handler_make(TB_LOG_TO_FUNCTION);
    handler->deliver = write;
    handler->deliver_flush = flush;
    handler->context = context;
    return handler;
}

tb_log_result tb_log_handler_open_file(const char *path, const tb_log_file_options *options,
                                       tb_log_handler **handler)
{
    tb_log_file file = TB_ZERO;
    tb_log_result result = TB_LOG_OK;
    TB_ASSERT(path != NULL && handler != NULL);
    *handler = NULL;
    result = tb_log_file_open(&file, path, options);
    if (result != TB_LOG_OK)
    {
        return result;
    }
    *handler = tb_log_handler_make(TB_LOG_TO_FILE);
    (*handler)->file = file;
    return TB_LOG_OK;
}

/* Writes all of the bytes to standard error or standard output. */
static bool tb_log_stream_write(bool to_error, const char *bytes, size_t length)
{
    size_t offset = {0};
    while (offset < length)
    {
        size_t part = length - offset;
        if (part > INT_MAX)
        {
            part = INT_MAX;
        }
        if (to_error)
        {
            (void)tb_fmt_print_error("%.*s", (int)part, bytes + offset);
        }
        else
        {
            (void)tb_fmt_print("%.*s", (int)part, bytes + offset);
        }
        offset += part;
    }
    return to_error ? tb_fmt_flush_error() : tb_fmt_flush();
}

/* How often a handler's failure is said on standard error, at most. */
#define TB_LOG_REPORT_INTERVAL_NANOSECONDS UINT64_C(10000000000)
/* Room for the line that says it. */
#define TB_LOG_REPORT_CAPACITY 512

/* What a handler failed to do. */
typedef enum tb_log_failure
{
    TB_LOG_FAILED_TO_WRITE,
    TB_LOG_FAILED_TO_FLUSH,
    TB_LOG_FAILED_TO_ROTATE
} tb_log_failure;

/* Called under the lock when a handler fails: the failure is counted, and
 * said on standard error, at most once every interval for each handler, as
 * Python's Handler.handleError does. It is written straight to the stream,
 * never through a logger, so it cannot recurse; and a failure is no failure
 * of the caller's, which carries on. `logger` is the record's, for a write. */
static void tb_log_handler_failed(tb_log_handler *handler, tb_log_failure failure,
                                  const char *logger)
{
    char line[TB_LOG_REPORT_CAPACITY] = {0};
    size_t length = {0};
    const uint64_t now = tb_platform_clock_nanoseconds();
    handler->failures++;
    if (handler->reported && now - handler->reported_at < TB_LOG_REPORT_INTERVAL_NANOSECONDS)
    {
        return;
    }
    handler->reported = true;
    handler->reported_at = now;
    switch (failure)
    {
    case TB_LOG_FAILED_TO_WRITE:
        length =
            tb_fmt_buffer(line, sizeof(line),
                          "log: a handler failed to write a record of \"%s\" (failures so far: "
                          "%zu); logging carries on, and says this at most once every "
                          "10 seconds for each handler\n",
                          logger, handler->failures);
        break;
    case TB_LOG_FAILED_TO_FLUSH:
        length = tb_fmt_buffer(line, sizeof(line),
                               "log: a handler failed to flush (failures so far: %zu); logging "
                               "carries on, and says this at most once every 10 seconds for "
                               "each handler\n",
                               handler->failures);
        break;
    case TB_LOG_FAILED_TO_ROTATE:
        length = tb_fmt_buffer(line, sizeof(line),
                               "log: a handler failed to rotate its file (failures so far: %zu); "
                               "logging carries on in the same file, and says this at most once "
                               "every 10 seconds for each handler\n",
                               handler->failures);
        break;
    }
    if (length >= sizeof(line))
    {
        length = sizeof(line) - 1;
    }
    tb_platform_write_error(line, length);
}

/* Called under the lock: the record as the handler's formatter writes it,
 * without its final newline. */
static void tb_log_handler_format_record(tb_log_handler *handler, const tb_log_record *record,
                                         tb_log_text *text)
{
    tb_log_level_look look = TB_LOG_LEVEL_LOOK_PLAIN;
    switch (handler->formatter)
    {
    case TB_LOG_FORMATTER_JSON:
        tb_log_put_json(text, record);
        return;
    case TB_LOG_FORMATTER_LOGFMT:
        tb_log_put_logfmt(text, record);
        return;
    case TB_LOG_FORMATTER_FUNCTION:
        handler->format_function(handler->format_context, record, tb_log_text_put, text);
        return;
    case TB_LOG_FORMATTER_TEXT:
        break;
    }
    if (handler->styler != NULL)
    {
        handler->styler(handler->styler_context, record->level, &look.before, &look.after);
        look.before = look.before != NULL ? look.before : "";
        look.after = look.after != NULL ? look.after : "";
    }
    else if (handler->destination == TB_LOG_TO_CONSOLE ||
             handler->destination == TB_LOG_TO_STDERR || handler->destination == TB_LOG_TO_STDOUT)
    {
        /* A standard stream is colored as the console color policy decides,
         * for that stream alone. The console handler picks the stream from
         * the record's level. */
        const bool to_error = tb_log_handler_uses_error(handler, record->level);
        look.colored = tb_color_enabled(to_error ? TB_PROCESS_ERROR : TB_PROCESS_OUTPUT);
        look.style = tb_log_level_color(record->level);
    }
    tb_log_render(text, handler->format != NULL ? handler->format : TB_LOG_DEFAULT_FORMAT, record,
                  &look);
}

/* Called under the lock. Returns false when the handler failed: to write
 * the record, or to rotate its file before writing it there all the same. */
static bool tb_log_handler_emit(tb_log_handler *handler, const tb_log_record *record)
{
    tb_log_text text = {0};
    bool written = false;
    bool rotation_failed = false;
    tb_log_text_start(&text);
    tb_log_handler_format_record(handler, record, &text);
    tb_log_text_put(&text, "\n", 1);
    switch (handler->destination)
    {
    case TB_LOG_TO_CONSOLE:
    case TB_LOG_TO_STDERR:
        written = tb_log_stream_write(tb_log_handler_uses_error(handler, record->level), text.bytes,
                                      text.length);
        break;
    case TB_LOG_TO_STDOUT:
        written = tb_log_stream_write(false, text.bytes, text.length);
        break;
    case TB_LOG_TO_FILE:
        written = tb_log_file_write(&handler->file, text.bytes, text.length, &rotation_failed);
        break;
    case TB_LOG_TO_FUNCTION:
        written = handler->deliver(handler->context, record, text.bytes, text.length);
        break;
    }
    tb_log_text_end(&text);
    if (rotation_failed)
    {
        tb_log_handler_failed(handler, TB_LOG_FAILED_TO_ROTATE, record->name);
    }
    if (!written)
    {
        tb_log_handler_failed(handler, TB_LOG_FAILED_TO_WRITE, record->name);
    }
    return written && !rotation_failed;
}

static bool tb_log_handler_deliver_flush(tb_log_handler *handler)
{
    switch (handler->destination)
    {
    case TB_LOG_TO_CONSOLE: {
        const bool error_flushed = tb_fmt_flush_error();
        const bool output_flushed = tb_fmt_flush();
        return error_flushed && output_flushed;
    }
    case TB_LOG_TO_STDERR:
        return tb_fmt_flush_error();
    case TB_LOG_TO_STDOUT:
        return tb_fmt_flush();
    case TB_LOG_TO_FILE:
        return tb_log_file_flush(&handler->file);
    case TB_LOG_TO_FUNCTION:
        return handler->deliver_flush == NULL || handler->deliver_flush(handler->context);
    }
    return true;
}

/* Called under the lock. */
static bool tb_log_handler_flush_locked(tb_log_handler *handler)
{
    const bool flushed = tb_log_handler_deliver_flush(handler);
    if (!flushed)
    {
        tb_log_handler_failed(handler, TB_LOG_FAILED_TO_FLUSH, NULL);
    }
    return flushed;
}

static void tb_log_handler_reset_static(tb_log_handler *handler)
{
    tb_str_free(NULL, handler->format);
    handler->format = NULL;
    handler->level = TB_LOG_NOTSET;
    handler->formatter = TB_LOG_FORMATTER_TEXT;
    handler->format_function = NULL;
    handler->format_context = NULL;
    handler->styler = NULL;
    handler->styler_context = NULL;
    handler->failures = 0;
    handler->reported = false;
    handler->reported_at = 0;
}

/* Called under the lock: drops one reference, and frees the handler at none.
 * Returns false when its last flush failed. */
static bool tb_log_handler_drop(tb_log_handler *handler)
{
    bool flushed = true;
    TB_ASSERT(handler->references > 0);
    handler->references--;
    if (handler->references > 0 || handler->is_static)
    {
        return true;
    }
    flushed = tb_log_handler_flush_locked(handler);
    if (handler->destination == TB_LOG_TO_FILE)
    {
        flushed = tb_log_file_close(&handler->file) && flushed;
    }
    tb_str_free(NULL, handler->format);
    tb_free(handler);
    return flushed;
}

void tb_log_handler_release(tb_log_handler *handler)
{
    if (handler == NULL)
    {
        return;
    }
    /* Allowed inside a handler: a logger still holds any handler that is
     * running, so this cannot free it. */
    const bool taken = tb_log_read_begin();
    (void)tb_log_handler_drop(handler);
    tb_log_read_end(taken);
}

tb_log_result tb_log_handler_set_level(tb_log_handler *handler, tb_log_level level)
{
    TB_ASSERT(handler != NULL);
    if (!tb_log_enter())
    {
        return TB_LOG_REENTRANT;
    }
    if (!tb_log_threshold_is_valid(level))
    {
        tb_log_leave();
        return TB_LOG_INVALID;
    }
    handler->level = level;
    tb_log_leave();
    return TB_LOG_OK;
}

tb_log_level tb_log_handler_level(tb_log_handler *handler)
{
    tb_log_level level = TB_LOG_NOTSET;
    bool taken = false;
    TB_ASSERT(handler != NULL);
    taken = tb_log_read_begin();
    level = handler->level;
    tb_log_read_end(taken);
    return level;
}

tb_log_result tb_log_handler_set_format(tb_log_handler *handler, const char *format)
{
    char *copy = NULL;
    TB_ASSERT(handler != NULL && format != NULL);
    if (tb_log_inside)
    {
        return TB_LOG_REENTRANT;
    }
    if (!tb_log_format_is_valid(format))
    {
        return TB_LOG_INVALID;
    }
    copy = tb_str_dup(NULL, format);
    (void)tb_log_enter();
    tb_str_free(NULL, handler->format);
    handler->format = copy;
    tb_log_leave();
    return TB_LOG_OK;
}

size_t tb_log_handler_format(tb_log_handler *handler, char *buffer, size_t capacity)
{
    const char *format = NULL;
    size_t length = {0};
    bool taken = false;
    TB_ASSERT(handler != NULL && (buffer != NULL || capacity == 0));
    taken = tb_log_read_begin();
    format = handler->format != NULL ? handler->format : TB_LOG_DEFAULT_FORMAT;
    length = tb_str_length(format);
    if (capacity > 0)
    {
        const size_t copied = length < capacity ? length : capacity - 1;
        memcpy(buffer, format, copied);
        buffer[copied] = '\0';
    }
    tb_log_read_end(taken);
    return length;
}

size_t tb_log_handler_failures(tb_log_handler *handler)
{
    size_t failures = {0};
    bool taken = false;
    TB_ASSERT(handler != NULL);
    taken = tb_log_read_begin();
    failures = handler->failures;
    tb_log_read_end(taken);
    return failures;
}

tb_log_result tb_log_handler_set_styler(tb_log_handler *handler, tb_log_styler *styler,
                                        void *context)
{
    TB_ASSERT(handler != NULL);
    if (!tb_log_enter())
    {
        return TB_LOG_REENTRANT;
    }
    handler->styler = styler;
    handler->styler_context = context;
    tb_log_leave();
    return TB_LOG_OK;
}

tb_log_result tb_log_handler_set_formatter(tb_log_handler *handler, tb_log_formatter formatter)
{
    TB_ASSERT(handler != NULL);
    if (!tb_log_enter())
    {
        return TB_LOG_REENTRANT;
    }
    if (formatter != TB_LOG_FORMATTER_TEXT && formatter != TB_LOG_FORMATTER_JSON &&
        formatter != TB_LOG_FORMATTER_LOGFMT)
    {
        tb_log_leave();
        return TB_LOG_INVALID;
    }
    handler->formatter = formatter;
    handler->format_function = NULL;
    handler->format_context = NULL;
    tb_log_leave();
    return TB_LOG_OK;
}

tb_log_result tb_log_handler_set_formatter_function(tb_log_handler *handler,
                                                    tb_log_formatter_function *function,
                                                    void *context)
{
    TB_ASSERT(handler != NULL && function != NULL);
    if (!tb_log_enter())
    {
        return TB_LOG_REENTRANT;
    }
    handler->formatter = TB_LOG_FORMATTER_FUNCTION;
    handler->format_function = function;
    handler->format_context = context;
    tb_log_leave();
    return TB_LOG_OK;
}

tb_log_formatter tb_log_handler_formatter(tb_log_handler *handler)
{
    tb_log_formatter formatter = TB_LOG_FORMATTER_TEXT;
    bool taken = false;
    TB_ASSERT(handler != NULL);
    taken = tb_log_read_begin();
    formatter = handler->formatter;
    tb_log_read_end(taken);
    return formatter;
}

tb_log_result tb_log_handler_rotate(tb_log_handler *handler)
{
    tb_log_result result = TB_LOG_OK;
    TB_ASSERT(handler != NULL);
    if (!tb_log_enter())
    {
        return TB_LOG_REENTRANT;
    }
    if (handler->destination != TB_LOG_TO_FILE)
    {
        result = TB_LOG_INVALID;
    }
    else if (!tb_log_file_rotate(&handler->file))
    {
        tb_log_handler_failed(handler, TB_LOG_FAILED_TO_ROTATE, NULL);
        result = TB_LOG_IO;
    }
    tb_log_leave();
    return result;
}

tb_log_result tb_log_handler_flush(tb_log_handler *handler)
{
    bool flushed = false;
    TB_ASSERT(handler != NULL);
    if (!tb_log_enter())
    {
        return TB_LOG_REENTRANT;
    }
    flushed = tb_log_handler_flush_locked(handler);
    tb_log_leave();
    return flushed ? TB_LOG_OK : TB_LOG_IO;
}

/* ---------------------------------------------------------------------------
 * Levels.
 * ------------------------------------------------------------------------- */

/* Called under the lock. */
static const char *tb_log_level_name_locked(tb_log_level level)
{
    for (size_t index = 0; index < tb_log_level_count; index++)
    {
        if (tb_log_levels[index].level == level)
        {
            return tb_log_levels[index].name;
        }
    }
    return NULL;
}

static bool tb_log_level_name_is_valid(const char *name)
{
    const size_t length = tb_str_length(name);
    if (length == 0 || length > TB_LOG_LEVEL_NAME_MOST || name[0] < 'A' || name[0] > 'Z')
    {
        return false;
    }
    for (size_t index = 1; index < length; index++)
    {
        const char letter = name[index];
        const bool is_upper = letter >= 'A' && letter <= 'Z';
        const bool is_digit = letter >= '0' && letter <= '9';
        if (!is_upper && !is_digit && letter != '_')
        {
            return false;
        }
    }
    return true;
}

tb_log_result tb_log_add_level(tb_log_level level, const char *name)
{
    tb_log_result result = TB_LOG_OK;
    const char *existing = NULL;
    TB_ASSERT(name != NULL);
    if (!tb_log_enter())
    {
        return TB_LOG_REENTRANT;
    }
    if (!tb_log_record_level_is_valid(level) || !tb_log_level_name_is_valid(name))
    {
        result = TB_LOG_INVALID;
        goto done;
    }
    existing = tb_log_level_name_locked(level);
    if (existing != NULL)
    {
        result = tb_str_equal(existing, name) ? TB_LOG_OK : TB_LOG_INVALID;
        goto done;
    }
    for (size_t index = 0; index < tb_log_level_count; index++)
    {
        if (tb_str_equal(tb_log_levels[index].name, name))
        {
            result = TB_LOG_INVALID;
            goto done;
        }
    }
    if (tb_log_level_count == sizeof(tb_log_levels) / sizeof(tb_log_levels[0]))
    {
        result = TB_LOG_TOO_LARGE;
        goto done;
    }
    tb_log_levels[tb_log_level_count].level = level;
    memcpy(tb_log_levels[tb_log_level_count].name, name, tb_str_length(name) + 1);
    tb_log_level_count++;
done:
    tb_log_leave();
    return result;
}

const char *tb_log_level_name(tb_log_level level)
{
    const bool taken = tb_log_read_begin();
    const char *const name = tb_log_level_name_locked(level);
    tb_log_read_end(taken);
    return name;
}

bool tb_log_level_named(const char *name, tb_log_level *level)
{
    bool found = false;
    bool taken = false;
    TB_ASSERT(name != NULL && level != NULL);
    taken = tb_log_read_begin();
    for (size_t index = 0; index < tb_log_level_count; index++)
    {
        if (tb_str_equal(tb_log_levels[index].name, name))
        {
            *level = tb_log_levels[index].level;
            found = true;
            break;
        }
    }
    tb_log_read_end(taken);
    return found;
}

/* ---------------------------------------------------------------------------
 * Loggers.
 * ------------------------------------------------------------------------- */

/* Called under the lock, after any logger's level or parent changes. */
static void tb_log_refresh_effective_levels(void)
{
    tb_platform_atomic_u32_store(&tb_log_root.effective, (uint32_t)tb_log_root.level);
    for (size_t index = 0; index < tb_log_logger_count; index++)
    {
        tb_log *const logger = tb_log_loggers[index];
        const tb_log *at = logger;
        while (at->level == TB_LOG_NOTSET && at->parent != NULL)
        {
            at = at->parent;
        }
        tb_platform_atomic_u32_store(&logger->effective, (uint32_t)at->level);
    }
}

static bool tb_log_name_is_valid(const char *name, size_t length)
{
    if (length > TB_LOG_NAME_MOST || !tb_log_text_is_valid(name, length))
    {
        return false;
    }
    if (length == 0)
    {
        return true;
    }
    if (name[0] == '.' || name[length - 1] == '.')
    {
        return false;
    }
    for (size_t index = 1; index < length; index++)
    {
        if (name[index] == '.' && name[index - 1] == '.')
        {
            return false;
        }
    }
    return true;
}

/* Called under the lock. */
static tb_log *tb_log_find_locked(const char *name, size_t length)
{
    for (size_t index = 0; index < tb_log_logger_count; index++)
    {
        tb_log *const logger = tb_log_loggers[index];
        if (logger->name_length == length && memcmp(logger->name, name, length) == 0)
        {
            return logger;
        }
    }
    return NULL;
}

/* Called under the lock. */
static tb_log *tb_log_make_locked(const char *name, size_t length, tb_log *parent)
{
    tb_log *const logger = TB_NEW(tb_log);
    char *const copy = (char *)tb_malloc(length + 1);
    size_t grown = {0};
    memcpy(copy, name, length);
    copy[length] = '\0';
    logger->name = copy;
    logger->name_length = length;
    logger->parent = parent;
    logger->level = TB_LOG_NOTSET;
    logger->propagate = true;
    tb_platform_atomic_u32_store(&logger->effective,
                                 tb_platform_atomic_u32_load(&parent->effective));
    if (tb_log_logger_count == tb_log_logger_capacity)
    {
        if (!tb_size_grow(tb_log_logger_capacity, tb_log_logger_count + 1, sizeof(tb_log *),
                          &grown))
        {
            tb_fatal("too many loggers");
        }
        tb_log_loggers = (tb_log **)tb_realloc(tb_log_loggers, grown * sizeof(tb_log *));
        tb_log_logger_capacity = grown;
    }
    tb_log_loggers[tb_log_logger_count] = logger;
    tb_log_logger_count++;
    return logger;
}

tb_log *tb_log_get(const char *name)
{
    tb_log *logger = &tb_log_root;
    size_t length = {0};
    TB_ASSERT(name != NULL);
    length = tb_str_length(name);
    if (!tb_log_name_is_valid(name, length))
    {
        return NULL;
    }
    if (length == 0)
    {
        return &tb_log_root;
    }
    if (!tb_log_enter())
    {
        return NULL;
    }
    /* Each prefix that ends before a dot is an ancestor, made first. */
    for (size_t end = 1; end <= length; end++)
    {
        if (end < length && name[end] != '.')
        {
            continue;
        }
        tb_log *found = tb_log_find_locked(name, end);
        if (found == NULL)
        {
            found = tb_log_make_locked(name, end, logger);
        }
        logger = found;
    }
    tb_log_leave();
    return logger;
}

const char *tb_log_name(const tb_log *log)
{
    TB_ASSERT(log != NULL);
    return log->name;
}

tb_log_result tb_log_set_level(tb_log *log, tb_log_level level)
{
    TB_ASSERT(log != NULL);
    if (!tb_log_enter())
    {
        return TB_LOG_REENTRANT;
    }
    if (!tb_log_threshold_is_valid(level))
    {
        tb_log_leave();
        return TB_LOG_INVALID;
    }
    log->level = level;
    tb_log_refresh_effective_levels();
    tb_log_leave();
    return TB_LOG_OK;
}

tb_log_level tb_log_level_of(tb_log *log)
{
    tb_log_level level = TB_LOG_NOTSET;
    bool taken = false;
    TB_ASSERT(log != NULL);
    taken = tb_log_read_begin();
    level = log->level;
    tb_log_read_end(taken);
    return level;
}

tb_log_level tb_log_effective_level(const tb_log *log)
{
    TB_ASSERT(log != NULL);
    return (tb_log_level)tb_platform_atomic_u32_load(&log->effective);
}

bool tb_log_is_enabled(const tb_log *log, tb_log_level level)
{
    TB_ASSERT(log != NULL);
    return tb_log_record_level_is_valid(level) && level >= tb_log_effective_level(log);
}

tb_log_result tb_log_set_propagate(tb_log *log, bool propagate)
{
    TB_ASSERT(log != NULL);
    if (!tb_log_enter())
    {
        return TB_LOG_REENTRANT;
    }
    log->propagate = propagate;
    tb_log_leave();
    return TB_LOG_OK;
}

bool tb_log_propagates(tb_log *log)
{
    bool propagates = false;
    bool taken = false;
    TB_ASSERT(log != NULL);
    if (log->parent == NULL)
    {
        return false;
    }
    taken = tb_log_read_begin();
    propagates = log->propagate;
    tb_log_read_end(taken);
    return propagates;
}

tb_log_result tb_log_add_handler(tb_log *log, tb_log_handler *handler)
{
    tb_log_result result = TB_LOG_OK;
    TB_ASSERT(log != NULL && handler != NULL);
    if (!tb_log_enter())
    {
        return TB_LOG_REENTRANT;
    }
    for (size_t index = 0; index < log->handler_count; index++)
    {
        if (log->handlers[index] == handler)
        {
            goto done;
        }
    }
    if (log->handler_count == TB_LOG_HANDLER_MOST)
    {
        result = TB_LOG_TOO_LARGE;
        goto done;
    }
    handler->references++;
    log->handlers[log->handler_count] = handler;
    log->handler_count++;
done:
    tb_log_leave();
    return result;
}

tb_log_result tb_log_remove_handler(tb_log *log, tb_log_handler *handler)
{
    TB_ASSERT(log != NULL && handler != NULL);
    if (!tb_log_enter())
    {
        return TB_LOG_REENTRANT;
    }
    bool flushed = true;
    for (size_t index = 0; index < log->handler_count; index++)
    {
        if (log->handlers[index] != handler)
        {
            continue;
        }
        memmove(&log->handlers[index], &log->handlers[index + 1],
                (log->handler_count - index - 1) * sizeof(log->handlers[0]));
        log->handler_count--;
        log->handlers[log->handler_count] = NULL;
        flushed = tb_log_handler_drop(handler);
        break;
    }
    tb_log_leave();
    return flushed ? TB_LOG_OK : TB_LOG_IO;
}

/* Called under the lock. With `flush_kept`, a handler that outlives its
 * detachment is flushed too, as one that is freed always is. */
static bool tb_log_clear_handlers_locked(tb_log *log, bool flush_kept)
{
    bool flushed = true;
    while (log->handler_count > 0)
    {
        tb_log_handler *const handler = log->handlers[log->handler_count - 1];
        log->handler_count--;
        log->handlers[log->handler_count] = NULL;
        if (flush_kept && (handler->references > 1 || handler->is_static))
        {
            flushed = tb_log_handler_flush_locked(handler) && flushed;
        }
        flushed = tb_log_handler_drop(handler) && flushed;
    }
    return flushed;
}

tb_log_result tb_log_clear_handlers(tb_log *log)
{
    TB_ASSERT(log != NULL);
    if (!tb_log_enter())
    {
        return TB_LOG_REENTRANT;
    }
    const bool flushed = tb_log_clear_handlers_locked(log, false);
    tb_log_leave();
    return flushed ? TB_LOG_OK : TB_LOG_IO;
}

size_t tb_log_handler_count(tb_log *log)
{
    size_t count = {0};
    bool taken = false;
    TB_ASSERT(log != NULL);
    taken = tb_log_read_begin();
    count = log->handler_count;
    tb_log_read_end(taken);
    return count;
}

/* A copy of fields in one block: the fields, then the bytes of their keys,
 * terminated, and of their text. A key given more than once keeps its last
 * value. `count` is not 0, and the fields are valid. */
static tb_log_field *tb_log_fields_copy(const tb_log_field *fields, size_t count, size_t *kept)
{
    size_t bytes = count * sizeof(tb_log_field);
    tb_log_field *copy = NULL;
    char *at = NULL;
    size_t made = {0};
    for (size_t index = 0; index < count; index++)
    {
        const bool is_text = fields[index].type == TB_LOG_FIELD_TEXT;
        if (!tb_size_add(bytes, tb_str_length(fields[index].key) + 1, &bytes) ||
            !tb_size_add(bytes, is_text ? fields[index].length : 0, &bytes))
        {
            tb_fatal("a logger's fields are larger than memory");
        }
    }
    copy = (tb_log_field *)tb_malloc(bytes);
    at = (char *)copy + count * sizeof(tb_log_field);
    for (size_t index = 0; index < count; index++)
    {
        const size_t key_length = tb_str_length(fields[index].key) + 1;
        bool given_again = false;
        for (size_t later = index + 1; later < count && !given_again; later++)
        {
            given_again = tb_log_keys_equal(fields[index].key, fields[later].key);
        }
        if (given_again)
        {
            continue;
        }
        copy[made] = fields[index];
        memcpy(at, fields[index].key, key_length);
        copy[made].key = at;
        at += key_length;
        if (fields[index].type == TB_LOG_FIELD_TEXT)
        {
            /* Its own bytes, and a pointer into the block even when it has
             * none: nothing of the caller's is kept. */
            copy[made].text = at;
            if (fields[index].length > 0)
            {
                memcpy(at, fields[index].text, fields[index].length);
                at += fields[index].length;
            }
        }
        made++;
    }
    *kept = made;
    return copy;
}

tb_log_result tb_log_set_fields(tb_log *log, const tb_log_field *fields, size_t count)
{
    tb_log_result result = TB_LOG_OK;
    tb_log_field *copy = NULL;
    size_t kept = {0};
    TB_ASSERT(log != NULL && (fields != NULL || count == 0));
    if (tb_log_inside)
    {
        return TB_LOG_REENTRANT;
    }
    result = tb_log_fields_check(fields, count);
    if (result != TB_LOG_OK)
    {
        return result;
    }
    if (count > 0)
    {
        copy = tb_log_fields_copy(fields, count, &kept);
    }
    (void)tb_log_enter();
    if (log->field_count > 0)
    {
        tb_log_carrying_count--;
    }
    if (kept > 0)
    {
        tb_log_carrying_count++;
    }
    tb_free(log->fields);
    log->fields = copy;
    log->field_count = kept;
    tb_log_leave();
    return TB_LOG_OK;
}

size_t tb_log_field_count(tb_log *log)
{
    size_t count = {0};
    bool taken = false;
    TB_ASSERT(log != NULL);
    taken = tb_log_read_begin();
    count = log->field_count;
    tb_log_read_end(taken);
    return count;
}

/* ---------------------------------------------------------------------------
 * Records.
 * ------------------------------------------------------------------------- */

/* Called under the lock: gives a record to the logger's handlers and its
 * ancestors', up to a logger that does not propagate. */
static tb_log_result tb_log_deliver(tb_log *log, const tb_log_record *record)
{
    tb_log_result result = TB_LOG_OK;
    for (tb_log *at = log; at != NULL; at = at->propagate ? at->parent : NULL)
    {
        for (size_t index = 0; index < at->handler_count; index++)
        {
            tb_log_handler *const handler = at->handlers[index];
            if (record->level >= handler->level && !tb_log_handler_emit(handler, record))
            {
                result = TB_LOG_IO;
            }
        }
    }
    return result;
}

/* Called under the lock: how many fields the logger and its ancestors carry. */
static size_t tb_log_carried_field_count(const tb_log *log)
{
    size_t carried = {0};
    for (const tb_log *at = log; at != NULL; at = at->parent)
    {
        carried += at->field_count;
    }
    return carried;
}

/* Called under the lock: gathers a record's fields and delivers it. They are
 * the fields the logger's ancestors carry, the root's first, then the
 * logger's, then the call's, each key once: of a key given more than once
 * the last stays. They are gathered on the stack while they are few. */
static tb_log_result tb_log_deliver_with_fields(tb_log *log, tb_log_record *record,
                                                const tb_log_field *fields, size_t count,
                                                size_t carried)
{
    tb_log_field local[TB_LOG_FIELDS_LOCAL] = TB_ZERO;
    tb_log_field *heap = NULL;
    tb_log_field *all = local;
    const size_t total = carried + count;
    size_t offset = carried;
    size_t kept = {0};
    tb_log_result result = TB_LOG_OK;
    if (total > TB_LOG_FIELDS_LOCAL)
    {
        heap = (tb_log_field *)tb_malloc(total * sizeof(tb_log_field));
        all = heap;
    }
    /* The nearest logger's fields are the last of the carried ones. */
    for (const tb_log *at = log; at != NULL; at = at->parent)
    {
        if (at->field_count > 0)
        {
            offset -= at->field_count;
            memcpy(&all[offset], at->fields, at->field_count * sizeof(tb_log_field));
        }
    }
    if (count > 0)
    {
        memcpy(&all[carried], fields, count * sizeof(tb_log_field));
    }
    for (size_t index = 0; index < total; index++)
    {
        bool given_again = false;
        for (size_t later = index + 1; later < total && !given_again; later++)
        {
            given_again = tb_log_keys_equal(all[index].key, all[later].key);
        }
        if (!given_again)
        {
            all[kept] = all[index];
            kept++;
        }
    }
    record->fields = all;
    record->field_count = kept;
    result = tb_log_deliver(log, record);
    record->fields = NULL;
    record->field_count = 0;
    tb_free(heap);
    return result;
}

/* Gives a whole record to the logger's handlers and its ancestors'; called
 * inside, with the lock not yet taken. */
static tb_log_result tb_log_dispatch(tb_log *log, tb_log_level level, const char *file, int line,
                                     const char *message, size_t length, const tb_log_field *fields,
                                     size_t field_count)
{
    tb_log_result result = TB_LOG_OK;
    char label[TB_LOG_LEVEL_LABEL_CAPACITY] = {0};
    const int64_t now = tb_platform_utc_nanoseconds();
    int64_t seconds = now / TB_LOG_NANOSECONDS_PER_SECOND;
    int64_t nanoseconds = now % TB_LOG_NANOSECONDS_PER_SECOND;
    size_t carried = {0};
    tb_log_record record = {0};
    /* Before 1970 the remainder is negative; the record's never is. */
    if (nanoseconds < 0)
    {
        nanoseconds += TB_LOG_NANOSECONDS_PER_SECOND;
        seconds--;
    }
    record.level = level;
    record.name = log->name;
    record.message = message;
    record.length = length;
    record.file = file != NULL ? file : "";
    record.line = line;
    record.thread = tb_thread_current_id();
    record.seconds = seconds;
    record.nanoseconds = (int32_t)nanoseconds;
    tb_log_take();
    record.level_name = tb_log_level_name_locked(level);
    if (record.level_name == NULL)
    {
        (void)tb_fmt_buffer(label, sizeof(label), "LEVEL %d", level);
        record.level_name = label;
    }
    if (tb_log_carrying_count > 0)
    {
        carried = tb_log_carried_field_count(log);
    }
    if (carried == 0 && field_count == 0)
    {
        /* A record without fields pays nothing for them. */
        result = tb_log_deliver(log, &record);
    }
    else
    {
        result = tb_log_deliver_with_fields(log, &record, fields, field_count, carried);
    }
    tb_log_give();
    return result;
}

/* Called inside: checks the message and the fields, then dispatches them. */
static tb_log_result tb_log_send(tb_log *log, tb_log_level level, const char *file, int line,
                                 const char *message, size_t length, const tb_log_field *fields,
                                 size_t field_count)
{
    if (!tb_log_text_is_valid(message, length))
    {
        return TB_LOG_INVALID;
    }
    if (field_count > 0)
    {
        const tb_log_result checked = tb_log_fields_check(fields, field_count);
        if (checked != TB_LOG_OK)
        {
            return checked;
        }
    }
    return tb_log_dispatch(log, level, file, line, message, length, fields, field_count);
}

tb_log_result tb_log_write(tb_log *log, tb_log_level level, const char *file, int line,
                           const char *message, size_t length, const tb_log_field *fields,
                           size_t field_count)
{
    tb_log_text text = {0};
    tb_log_result result = TB_LOG_OK;
    TB_ASSERT(log != NULL && (message != NULL || length == 0));
    TB_ASSERT(fields != NULL || field_count == 0);
    if (tb_log_inside)
    {
        return TB_LOG_REENTRANT;
    }
    if (!tb_log_record_level_is_valid(level))
    {
        return TB_LOG_INVALID;
    }
    if (!tb_log_is_enabled(log, level))
    {
        return TB_LOG_FILTERED;
    }
    tb_log_inside = true;
    /* A terminated copy, which every record's message is. */
    tb_log_text_start(&text);
    tb_log_text_put(&text, message, length);
    result = tb_log_send(log, level, file, line, text.bytes, length, fields, field_count);
    tb_log_text_end(&text);
    tb_log_inside = false;
    return result;
}

tb_log_result tb_log_vformat(tb_log *log, tb_log_level level, const char *file, int line,
                             const tb_log_field *fields, size_t field_count, const char *format,
                             va_list arguments)
{
    tb_log_text text = {0};
    tb_log_result result = TB_LOG_OK;
    TB_ASSERT(log != NULL && format != NULL);
    TB_ASSERT(fields != NULL || field_count == 0);
    if (tb_log_inside)
    {
        return TB_LOG_REENTRANT;
    }
    if (!tb_log_record_level_is_valid(level))
    {
        return TB_LOG_INVALID;
    }
    if (!tb_log_is_enabled(log, level))
    {
        return TB_LOG_FILTERED;
    }
    /* Inside while formatting too: a conversion of the program's own may log. */
    tb_log_inside = true;
    tb_log_text_start(&text);
    /* The count of bytes is the text's length; the sink cannot fail, as it
     * ends the process when memory does. */
    (void)tb_fmt_vwrite(tb_log_text_put, &text, format, arguments);
    result = tb_log_send(log, level, file, line, text.bytes, text.length, fields, field_count);
    tb_log_text_end(&text);
    tb_log_inside = false;
    return result;
}

tb_log_result tb_log_format(tb_log *log, tb_log_level level, const char *file, int line,
                            const tb_log_field *fields, size_t field_count, const char *format, ...)
{
    va_list arguments;
    tb_log_result result = TB_LOG_OK;
    va_start(arguments, format);
    result = tb_log_vformat(log, level, file, line, fields, field_count, format, arguments);
    va_end(arguments);
    return result;
}

/* ---------------------------------------------------------------------------
 * The whole module.
 * ------------------------------------------------------------------------- */

tb_log_result tb_log_shutdown(void)
{
    bool flushed = true;
    TB_ASSERT(!tb_log_inside);
    (void)tb_log_enter();
    for (size_t index = 0; index < tb_log_logger_count; index++)
    {
        tb_log *const logger = tb_log_loggers[index];
        flushed = tb_log_clear_handlers_locked(logger, true) && flushed;
        tb_free(logger->fields);
        tb_free(logger->name);
        tb_free(logger);
    }
    tb_free(tb_log_loggers);
    tb_log_loggers = NULL;
    tb_log_logger_count = 0;
    tb_log_logger_capacity = 0;
    flushed = tb_log_clear_handlers_locked(&tb_log_root, true) && flushed;
    tb_log_handler_reset_static(&tb_log_default_handler);
    tb_log_default_handler.references = 1; /* the root's */
    tb_log_root.handlers[0] = &tb_log_default_handler;
    tb_log_root.handler_count = 1;
    tb_free(tb_log_root.fields);
    tb_log_root.fields = NULL;
    tb_log_root.field_count = 0;
    tb_log_carrying_count = 0;
    tb_log_root.level = TB_LOG_DEBUG;
    tb_platform_atomic_u32_store(&tb_log_root.effective, TB_LOG_DEBUG);
    memset(&tb_log_levels[TB_LOG_ENGINE_LEVEL_COUNT], 0,
           sizeof(tb_log_levels) - TB_LOG_ENGINE_LEVEL_COUNT * sizeof(tb_log_levels[0]));
    tb_log_level_count = TB_LOG_ENGINE_LEVEL_COUNT;
    tb_log_leave();
    return flushed ? TB_LOG_OK : TB_LOG_IO;
}

const char *tb_log_result_name(tb_log_result result)
{
    switch (result)
    {
    case TB_LOG_OK:
        return "ok";
    case TB_LOG_FILTERED:
        return "filtered";
    case TB_LOG_INVALID:
        return "invalid argument";
    case TB_LOG_IO:
        return "handler failed";
    case TB_LOG_REENTRANT:
        return "called from a handler";
    case TB_LOG_TOO_LARGE:
        return "too large";
    case TB_LOG_OS_ERROR:
        return "operating system error";
    }
    return "unknown result";
}
