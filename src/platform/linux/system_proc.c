#include "system_proc.h"

#include "../shared/system_text.h"

/* Everything here is plain C over text and numbers. What the kernel says
 * arrives as bytes that the caller read, so the tests can write any file. */

#define TB_LINUX_PROC_DECIMAL_BASE UINT64_C(10)

/* The kernel's "kB" is 1024 bytes. */
#define TB_LINUX_PROC_BYTES_PER_KILOBYTE UINT64_C(1024)

/* ---------------------------------------------------------------------------
 * Reading text.
 * ------------------------------------------------------------------------- */

/* A place in a text that is given with its length. */
typedef struct tb_linux_proc_cursor
{
    const char *text;
    size_t length;
    size_t at;
} tb_linux_proc_cursor;

static bool tb_linux_proc_is_digit(char character)
{
    return character >= '0' && character <= '9';
}

/* The character at the cursor, or NUL at the end of the text. */
static char tb_linux_proc_peek(const tb_linux_proc_cursor *cursor)
{
    if (cursor->at >= cursor->length)
    {
        return '\0';
    }
    return cursor->text[cursor->at];
}

static bool tb_linux_proc_is_at_end(const tb_linux_proc_cursor *cursor)
{
    return cursor->at >= cursor->length;
}

static void tb_linux_proc_skip_blanks(tb_linux_proc_cursor *cursor)
{
    while (tb_linux_proc_peek(cursor) == ' ' || tb_linux_proc_peek(cursor) == '\t')
    {
        cursor->at++;
    }
}

/* Moves to the start of the next line. Returns whether a newline ended this
 * one: a line without one was cut where the text ends. */
static bool tb_linux_proc_skip_line(tb_linux_proc_cursor *cursor)
{
    while (!tb_linux_proc_is_at_end(cursor))
    {
        const char character = cursor->text[cursor->at];

        cursor->at++;
        if (character == '\n')
        {
            return true;
        }
    }
    return false;
}

/* Moves past `word`, which is NUL-terminated, when the text at the cursor
 * begins with it; otherwise leaves the cursor and returns false. */
static bool tb_linux_proc_skip_word(tb_linux_proc_cursor *cursor, const char *word)
{
    size_t index = 0;

    while (word[index] != '\0')
    {
        if (cursor->at + index >= cursor->length || cursor->text[cursor->at + index] != word[index])
        {
            return false;
        }
        index++;
    }
    cursor->at += index;
    return true;
}

static uint64_t tb_linux_proc_add(uint64_t left, uint64_t right)
{
    if (left > UINT64_MAX - right)
    {
        return UINT64_MAX;
    }
    return left + right;
}

/* Reads a decimal number at the cursor and moves past it. A number too
 * large for 64 bits is UINT64_MAX, or with `overflow` not NULL is reported
 * there. Returns false, with the cursor where it was, when no digit is
 * there. */
static bool tb_linux_proc_parse_number(tb_linux_proc_cursor *cursor, uint64_t *number,
                                       bool *overflow)
{
    uint64_t value = 0;
    bool is_too_large = false;

    if (!tb_linux_proc_is_digit(tb_linux_proc_peek(cursor)))
    {
        return false;
    }
    while (tb_linux_proc_is_digit(tb_linux_proc_peek(cursor)))
    {
        const uint64_t digit = (uint64_t)(tb_linux_proc_peek(cursor) - '0');

        if (value > (UINT64_MAX - digit) / TB_LINUX_PROC_DECIMAL_BASE)
        {
            is_too_large = true;
        }
        else
        {
            value = value * TB_LINUX_PROC_DECIMAL_BASE + digit;
        }
        cursor->at++;
    }
    if (is_too_large)
    {
        value = UINT64_MAX;
    }
    if (overflow != NULL)
    {
        *overflow = is_too_large;
    }
    *number = value;
    return true;
}

/* ---------------------------------------------------------------------------
 * /proc/stat.
 * ------------------------------------------------------------------------- */

/* The numbers of a "cpu" line that are read: user, nice, system, idle,
 * iowait, irq and softirq. The kernel writes more after them, which count
 * time already counted or time given to other guests. */
#define TB_LINUX_PROC_CPU_FIELDS ((size_t)7)

/* The numbers that every kernel has written: user, nice, system and idle. */
#define TB_LINUX_PROC_CPU_FIELDS_MIN ((size_t)4)

/* The kernel's ticks in nanoseconds. */
#define TB_LINUX_PROC_NANOSECONDS_PER_SECOND UINT64_C(1000000000)

/* Reads the numbers of a "cpu" line from the cursor, which is after the
 * line's name, and moves to the next line. False when the line has too few
 * numbers or was cut. */
static bool tb_linux_proc_parse_cpu_line(tb_linux_proc_cursor *cursor, uint64_t ticks_per_second,
                                         tb_system_processor_times *times)
{
    uint64_t fields[TB_LINUX_PROC_CPU_FIELDS] = {0};
    size_t field_count = 0;
    uint64_t user_ticks = 0;
    uint64_t system_ticks = 0;
    uint64_t idle_ticks = 0;

    while (field_count < TB_LINUX_PROC_CPU_FIELDS)
    {
        tb_linux_proc_skip_blanks(cursor);
        if (!tb_linux_proc_parse_number(cursor, &fields[field_count], NULL))
        {
            break;
        }
        field_count++;
    }
    if (field_count < TB_LINUX_PROC_CPU_FIELDS_MIN)
    {
        return false;
    }
    if (!tb_linux_proc_skip_line(cursor))
    {
        return false;
    }
    user_ticks = tb_linux_proc_add(fields[0], fields[1]);
    system_ticks = tb_linux_proc_add(tb_linux_proc_add(fields[2], fields[5]), fields[6]);
    idle_ticks = tb_linux_proc_add(fields[3], fields[4]);
    times->user_nanoseconds =
        tb_native_system_scale(user_ticks, TB_LINUX_PROC_NANOSECONDS_PER_SECOND, ticks_per_second);
    times->system_nanoseconds = tb_native_system_scale(
        system_ticks, TB_LINUX_PROC_NANOSECONDS_PER_SECOND, ticks_per_second);
    times->idle_nanoseconds =
        tb_native_system_scale(idle_ticks, TB_LINUX_PROC_NANOSECONDS_PER_SECOND, ticks_per_second);
    return true;
}

bool tb_linux_proc_parse_cpu_times(const char *text, size_t length, uint64_t ticks_per_second,
                                   tb_system_processor_times *total,
                                   tb_system_processor_times *each, size_t capacity, size_t *count)
{
    tb_linux_proc_cursor cursor = {.text = text, .length = length};
    tb_system_processor_times times = {0};
    size_t found = 0;

    *count = 0;
    /* All the processors together: "cpu" and a space. */
    if (!tb_linux_proc_skip_word(&cursor, "cpu ") ||
        !tb_linux_proc_parse_cpu_line(&cursor, ticks_per_second, &times))
    {
        return false;
    }
    if (total != NULL)
    {
        *total = times;
    }
    /* Each processor: "cpu" and its number. The lines after them are about
     * other things. */
    while (tb_linux_proc_skip_word(&cursor, "cpu"))
    {
        uint64_t number = 0;

        if (!tb_linux_proc_parse_number(&cursor, &number, NULL) ||
            !tb_linux_proc_parse_cpu_line(&cursor, ticks_per_second, &times))
        {
            return false;
        }
        if (found < capacity)
        {
            each[found] = times;
        }
        found++;
    }
    *count = found;
    return true;
}

/* ---------------------------------------------------------------------------
 * /proc/meminfo and /proc/<id>/status.
 * ------------------------------------------------------------------------- */

bool tb_linux_proc_find_kilobytes(const char *text, size_t length, const char *key, uint64_t *bytes)
{
    tb_linux_proc_cursor cursor = {.text = text, .length = length};

    while (!tb_linux_proc_is_at_end(&cursor))
    {
        uint64_t kilobytes = 0;
        bool is_found = false;

        if (tb_linux_proc_skip_word(&cursor, key) && tb_linux_proc_skip_word(&cursor, ":"))
        {
            tb_linux_proc_skip_blanks(&cursor);
            is_found = tb_linux_proc_parse_number(&cursor, &kilobytes, NULL);
        }
        /* A number at the very end of the text may be the start of a longer
         * one that was cut. */
        if (!tb_linux_proc_skip_line(&cursor))
        {
            return false;
        }
        if (is_found)
        {
            *bytes = tb_native_system_scale(kilobytes, TB_LINUX_PROC_BYTES_PER_KILOBYTE, 1);
            return true;
        }
    }
    return false;
}

bool tb_linux_proc_parse_memory(const char *text, size_t length, uint64_t *total_bytes,
                                uint64_t *available_bytes)
{
    uint64_t total = 0;
    uint64_t available = 0;

    if (!tb_linux_proc_find_kilobytes(text, length, "MemTotal", &total))
    {
        return false;
    }
    if (!tb_linux_proc_find_kilobytes(text, length, "MemAvailable", &available))
    {
        uint64_t unused = 0;
        uint64_t buffers = 0;
        uint64_t cached = 0;

        if (!tb_linux_proc_find_kilobytes(text, length, "MemFree", &unused))
        {
            return false;
        }
        /* What the kernel can drop: its buffers and its cache of files. */
        (void)tb_linux_proc_find_kilobytes(text, length, "Buffers", &buffers);
        (void)tb_linux_proc_find_kilobytes(text, length, "Cached", &cached);
        available = tb_linux_proc_add(tb_linux_proc_add(unused, buffers), cached);
    }
    if (available > total)
    {
        available = total;
    }
    *total_bytes = total;
    *available_bytes = available;
    return true;
}

/* ---------------------------------------------------------------------------
 * /proc/<id>/stat.
 * ------------------------------------------------------------------------- */

/* The fields of the line, counted from one as proc(5) counts them. The name
 * is the second, and the first after it the third. */
#define TB_LINUX_PROC_STAT_FIRST_AFTER_NAME ((size_t)3)
#define TB_LINUX_PROC_STAT_PARENT ((size_t)4)
#define TB_LINUX_PROC_STAT_USER_TIME ((size_t)14)
#define TB_LINUX_PROC_STAT_SYSTEM_TIME ((size_t)15)
#define TB_LINUX_PROC_STAT_START_TIME ((size_t)22)
#define TB_LINUX_PROC_STAT_RESIDENT ((size_t)24)

/* Where field `field` of the line goes, or NULL for a field that is not
 * read. */
static uint64_t *tb_linux_proc_stat_field(tb_linux_process_stat *stat, size_t field)
{
    if (field == TB_LINUX_PROC_STAT_PARENT)
    {
        return &stat->parent_id;
    }
    if (field == TB_LINUX_PROC_STAT_USER_TIME)
    {
        return &stat->user_ticks;
    }
    if (field == TB_LINUX_PROC_STAT_SYSTEM_TIME)
    {
        return &stat->system_ticks;
    }
    if (field == TB_LINUX_PROC_STAT_START_TIME)
    {
        return &stat->start_ticks;
    }
    if (field == TB_LINUX_PROC_STAT_RESIDENT)
    {
        return &stat->resident_pages;
    }
    return NULL;
}

/* Moves past a field that is not read: whatever is there up to the next
 * space. False when nothing is there. */
static bool tb_linux_proc_skip_field(tb_linux_proc_cursor *cursor)
{
    const size_t start = cursor->at;

    while (!tb_linux_proc_is_at_end(cursor) && tb_linux_proc_peek(cursor) != ' ' &&
           tb_linux_proc_peek(cursor) != '\n')
    {
        cursor->at++;
    }
    return cursor->at > start;
}

bool tb_linux_proc_parse_process_stat(const char *text, size_t length, tb_linux_process_stat *stat)
{
    tb_linux_proc_cursor cursor = {.text = text, .length = length};
    size_t name_start = 0;
    size_t name_end = length;

    /* The id, a space, and the parenthesis that opens the name. */
    if (!tb_linux_proc_parse_number(&cursor, &stat->id, NULL) ||
        !tb_linux_proc_skip_word(&cursor, " ("))
    {
        return false;
    }
    name_start = cursor.at;
    /* The parenthesis that closes it is the last of the text: nothing after
     * the name has one. */
    while (name_end > name_start && text[name_end - 1] != ')')
    {
        name_end--;
    }
    if (name_end == name_start)
    {
        return false;
    }
    stat->name = text + name_start;
    stat->name_length = name_end - 1 - name_start;
    cursor.at = name_end;
    for (size_t field = TB_LINUX_PROC_STAT_FIRST_AFTER_NAME; field <= TB_LINUX_PROC_STAT_RESIDENT;
         field++)
    {
        uint64_t *const number = tb_linux_proc_stat_field(stat, field);

        if (!tb_linux_proc_skip_word(&cursor, " "))
        {
            return false;
        }
        if (number == NULL)
        {
            if (!tb_linux_proc_skip_field(&cursor))
            {
                return false;
            }
            continue;
        }
        if (!tb_linux_proc_parse_number(&cursor, number, NULL))
        {
            return false;
        }
    }
    /* A last number that the text ends in may have been cut. */
    return tb_linux_proc_peek(&cursor) == ' ' || tb_linux_proc_peek(&cursor) == '\n';
}

/* ---------------------------------------------------------------------------
 * /etc/os-release.
 * ------------------------------------------------------------------------- */

/* Longest value of /etc/os-release that is read, before it is fitted into
 * the caller's buffer. */
#define TB_LINUX_PROC_OS_RELEASE_VALUE_MAX ((size_t)256)

/* Reads the value of an assignment from the cursor, which is after the '=',
 * into `raw`, of TB_LINUX_PROC_OS_RELEASE_VALUE_MAX bytes, without its
 * quotes and backslashes. Returns its length. */
static size_t tb_linux_proc_read_os_release_value(tb_linux_proc_cursor *cursor, char *raw)
{
    const char quote = tb_linux_proc_peek(cursor);
    const bool is_quoted = quote == '"' || quote == '\'';
    size_t raw_length = 0;

    if (is_quoted)
    {
        cursor->at++;
    }
    while (!tb_linux_proc_is_at_end(cursor) && raw_length < TB_LINUX_PROC_OS_RELEASE_VALUE_MAX)
    {
        char character = tb_linux_proc_peek(cursor);

        if (character == '\n' || (is_quoted && character == quote))
        {
            break;
        }
        /* In double quotes a backslash keeps the character after it. */
        if (quote == '"' && character == '\\' && cursor->at + 1 < cursor->length)
        {
            cursor->at++;
            character = tb_linux_proc_peek(cursor);
        }
        raw[raw_length] = character;
        raw_length++;
        cursor->at++;
    }
    /* A bare value ends where its line does, without the blanks or the
     * carriage return that may precede the newline. */
    while (
        !is_quoted && raw_length > 0 &&
        (raw[raw_length - 1] == ' ' || raw[raw_length - 1] == '\t' || raw[raw_length - 1] == '\r'))
    {
        raw_length--;
    }
    return raw_length;
}

bool tb_linux_proc_find_os_release(const char *text, size_t length, const char *key, char *value,
                                   size_t capacity)
{
    tb_linux_proc_cursor cursor = {.text = text, .length = length};

    value[0] = '\0';
    while (!tb_linux_proc_is_at_end(&cursor))
    {
        if (tb_linux_proc_skip_word(&cursor, key) && tb_linux_proc_skip_word(&cursor, "="))
        {
            char raw[TB_LINUX_PROC_OS_RELEASE_VALUE_MAX] = {0};
            const size_t raw_length = tb_linux_proc_read_os_release_value(&cursor, raw);

            return tb_native_system_copy_text(value, capacity, raw, raw_length) > 0;
        }
        (void)tb_linux_proc_skip_line(&cursor);
    }
    return false;
}

/* ---------------------------------------------------------------------------
 * The directories of /proc.
 * ------------------------------------------------------------------------- */

bool tb_linux_proc_parse_id(const char *name, uint64_t *id)
{
    tb_linux_proc_cursor cursor = {.text = name, .length = 0};
    uint64_t number = 0;
    bool overflow = false;

    while (name[cursor.length] != '\0')
    {
        cursor.length++;
    }
    if (!tb_linux_proc_parse_number(&cursor, &number, &overflow) || overflow ||
        !tb_linux_proc_is_at_end(&cursor))
    {
        return false;
    }
    *id = number;
    return true;
}
