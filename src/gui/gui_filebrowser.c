/* A file browser: the entries of a directory in a table or an icon grid,
 * under a bar with a button to go up, the directory's path, a field to
 * filter by, and a switch between the two views. It is the productivity
 * layer over the table, the icon grid, the entry and the engine's file
 * system: a directory is read through tb_directory_next() a few entries an
 * update, so one of ten thousand entries never holds a frame up.
 *
 * The table is the model of both views: it filters and sorts the entries,
 * and the icon grid shows the table's rows in the table's order. */
#include "gui_internal.h"

#include "badger/assert.h"
#include "badger/file.h"
#include "badger/fmt.h"
#include "badger/memory.h"
#include "badger/path.h"
#include "badger/platform.h"
#include "badger/process.h"
#include "badger/str.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

/* Nanoseconds of an update a directory is read for, and the entries read
 * between looks at the clock. */
#define TB_GUI_BROWSER_READ_NANOSECONDS ((uint64_t)3000000)
#define TB_GUI_BROWSER_READ_RUN ((size_t)16)
/* Seconds between showing what was read so far: the rows are filtered and
 * sorted again each time, which a long directory should not pay each frame. */
#define TB_GUI_BROWSER_SHOW_SECONDS 0.1
/* Bytes a name is first read into; a longer one is read into its own. */
#define TB_GUI_BROWSER_NAME 512u
/* The table's columns, and their widths in units; and room beside them
 * for the bar that scrolls the rows, so that the columns fit across. */
#define TB_GUI_BROWSER_NAME_COLUMN ((size_t)0)
#define TB_GUI_BROWSER_SIZE_COLUMN ((size_t)1)
#define TB_GUI_BROWSER_DATE_COLUMN ((size_t)2)
#define TB_GUI_BROWSER_NAME_WIDTH 280.0f
#define TB_GUI_BROWSER_SIZE_WIDTH 90.0f
#define TB_GUI_BROWSER_DATE_WIDTH 150.0f
#define TB_GUI_BROWSER_BAR_ROOM 24.0f
/* Units between the bar's parts, and under the bar. */
#define TB_GUI_BROWSER_GAP 6.0f
/* Names tried for a new folder before giving up. */
#define TB_GUI_BROWSER_NEW_NAMES 100

/* An entry read: its name is in the browser's names, by its offset, since
 * the names move as they grow. */
typedef struct tb_gui_file_item
{
    size_t name;
    size_t name_length;
    bool directory;
    uint64_t size;
    int64_t modified;
} tb_gui_file_item;

typedef struct tb_gui_browser
{
    tb_widget self;
    tb_widget up;
    tb_widget path;
    tb_widget search;
    tb_widget switcher;
    tb_widget table;
    tb_widget icons;
    tb_widget menu;  /* the context menu; none until first asked for */
    char *directory; /* owned; absolute, normalized; NULL before the first */
    tb_directory reading;
    bool loading;
    tb_gui_timer after; /* the timer that reads on; none while nothing is read */
    double shown;       /* the GUI's time when the rows were last shown */
    size_t shown_count;
    tb_gui_file_item *items;
    size_t count;
    size_t capacity;
    char *names;
    size_t names_length;
    size_t names_capacity;
    char *patterns; /* owned; NULL for every file */
    char *wanted;   /* owned: a name to choose once it is read; NULL for none */
    char *scratch;  /* a path being made */
    size_t scratch_capacity;
    tb_file_view view;
    bool directories_only;
    const tb_image *folder_image;
    const tb_image *file_image;
    tb_gui_command command;
    tb_gui_command activate_command;
    tb_gui_command directory_command;
} tb_gui_browser;

static const tb_widget_class *tb_gui_browser_kind_of(void);

static tb_gui_browser *tb_gui_browser_of(tb_widget widget)
{
    if (tb_widget_class_of(widget) != tb_gui_browser_kind_of())
    {
        return NULL;
    }
    return (tb_gui_browser *)tb_widget_data(widget);
}

static tb_text tb_gui_browser_name(const tb_gui_browser *browser, size_t index)
{
    return tb_text_make(browser->names + browser->items[index].name,
                        browser->items[index].name_length);
}

static void tb_gui_browser_call(const tb_gui_browser *browser, tb_gui_command command)
{
    if (command.callback != NULL)
    {
        const tb_gui_event event = tb_gui_event_for(browser->self, TB_GUI_EVENT_COMMAND);
        command.callback(&event, command.user);
    }
}

/* ---------------------------------------------------------------------------
 * Names: matched, compared, and joined to a directory.
 * ------------------------------------------------------------------------- */

static char tb_gui_browser_lower(char letter)
{
    return letter >= 'A' && letter <= 'Z' ? (char)(letter - 'A' + 'a') : letter;
}

/* Whether a name matches one pattern: `*` is any run of bytes, `?` any one
 * byte, and ASCII letters match in either case. */
static bool tb_gui_browser_glob(const char *pattern, size_t pattern_length, tb_text name)
{
    size_t at = 0;
    size_t in = 0;
    size_t star = SIZE_MAX;
    size_t star_in = 0;

    while (in < name.length)
    {
        if (at < pattern_length && (pattern[at] == '?' || tb_gui_browser_lower(pattern[at]) ==
                                                              tb_gui_browser_lower(name.bytes[in])))
        {
            at++;
            in++;
        }
        else if (at < pattern_length && pattern[at] == '*')
        {
            star = at;
            star_in = in;
            at++;
        }
        else if (star != SIZE_MAX)
        {
            /* The last star takes one byte more. */
            at = star + 1;
            star_in++;
            in = star_in;
        }
        else
        {
            return false;
        }
    }
    while (at < pattern_length && pattern[at] == '*')
    {
        at++;
    }
    return at == pattern_length;
}

bool tb_gui_match_patterns(const char *patterns, tb_text name)
{
    TB_ASSERT(name.bytes != NULL || name.length == 0);
    if (patterns == NULL || patterns[0] == '\0')
    {
        return true;
    }
    const size_t length = tb_str_length(patterns);
    size_t begin = 0;
    while (begin <= length)
    {
        size_t end = begin;
        while (end < length && patterns[end] != ';')
        {
            end++;
        }
        /* Spaces around a pattern are not part of it. */
        size_t first = begin;
        size_t last = end;
        while (first < last && patterns[first] == ' ')
        {
            first++;
        }
        while (last > first && patterns[last - 1] == ' ')
        {
            last--;
        }
        if (last > first && tb_gui_browser_glob(patterns + first, last - first, name))
        {
            return true;
        }
        begin = end + 1;
    }
    return false;
}

/* The order of two names: letters in either case alike, then by the bytes. */
static int tb_gui_browser_compare_names(tb_text left, tb_text right)
{
    const size_t shorter = left.length < right.length ? left.length : right.length;

    for (size_t index = 0; index < shorter; index++)
    {
        const unsigned char a = (unsigned char)tb_gui_browser_lower(left.bytes[index]);
        const unsigned char b = (unsigned char)tb_gui_browser_lower(right.bytes[index]);
        if (a != b)
        {
            return a < b ? -1 : 1;
        }
    }
    if (left.length != right.length)
    {
        return left.length < right.length ? -1 : 1;
    }
    const int bytes = shorter > 0 ? memcmp(left.bytes, right.bytes, shorter) : 0;
    return bytes < 0 ? -1 : (bytes > 0 ? 1 : 0);
}

/* The memory of the GUI a browser is of, once tb_file_browser() gave it its
 * widget. */
static const tb_blocks *tb_gui_browser_blocks(const tb_gui_browser *browser)
{
    return &browser->self.gui->blocks;
}

/* A name joined to the browser's directory, in its scratch: terminated,
 * and the browser's until the next path is made. NULL when the two do not
 * make a path. */
static const char *tb_gui_browser_join(tb_gui_browser *browser, tb_text name)
{
    const tb_path_style style = tb_fs_native_style();
    const tb_path_view directory = {browser->directory, tb_str_length(browser->directory)};
    const tb_path_view last = {name.bytes, name.length};
    size_t required = 0;

    /* Measured first: `required` is 0 when the two make no path. */
    (void)tb_path_join(style, directory, last, NULL, 0, &required);
    if (required == 0)
    {
        return NULL;
    }
    if (required > browser->scratch_capacity)
    {
        browser->scratch = (char *)tb_blocks_realloc(tb_gui_browser_blocks(browser),
                                                     browser->scratch, required * 2);
        browser->scratch_capacity = required * 2;
    }
    if (tb_path_join(style, directory, last, browser->scratch, browser->scratch_capacity,
                     &required) != TB_PATH_OK)
    {
        return NULL;
    }
    return browser->scratch;
}

char *tb_gui_path_under(const tb_blocks *blocks, const char *directory, tb_text path)
{
    const tb_path_style style = tb_fs_native_style();
    const tb_path_view given = {path.bytes, path.length};
    tb_path_parts parts = TB_ZERO;
    tb_path_result result = TB_PATH_OK;
    char *joined = NULL;
    char *normal = NULL;
    char *under = NULL;
    tb_path_view from = given;

    if (path.length == 0 || tb_path_parse(style, given, &parts) != TB_PATH_OK)
    {
        return NULL;
    }
    if (!parts.absolute)
    {
        if (directory == NULL)
        {
            return NULL;
        }
        joined = tb_path_join_new(&blocks->allocator, style,
                                  TB_LITERAL(tb_path_view){directory, tb_str_length(directory)},
                                  given, &result);
        if (joined == NULL)
        {
            return NULL;
        }
        from = TB_LITERAL(tb_path_view){joined, tb_str_length(joined)};
    }
    normal = tb_path_normalize_new(&blocks->allocator, style, from, &result);
    tb_str_free(&blocks->allocator, joined);
    /* What the path functions make is released with its size: the caller is
     * given a block that knows its own. */
    if (normal != NULL)
    {
        under = tb_blocks_copy_string(blocks, normal);
        tb_str_free(&blocks->allocator, normal);
    }
    return under;
}

/* A path made absolute against the process's directory, and normalized;
 * the process's directory itself for none. The caller frees it with
 * tb_blocks_free(). NULL when it is no path. */
static char *tb_gui_browser_absolute(const tb_blocks *blocks, const char *path)
{
    const size_t length = tb_process_current_directory(NULL, 0);
    char *current = NULL;
    char *absolute = NULL;

    if (length > 0)
    {
        current = (char *)tb_blocks_alloc(blocks, length + 1);
        if (tb_process_current_directory(current, length + 1) != length)
        {
            tb_blocks_free(blocks, current);
            current = NULL;
        }
    }
    if (path == NULL || path[0] == '\0')
    {
        absolute =
            current != NULL ? tb_gui_path_under(blocks, NULL, tb_text_from_cstr(current)) : NULL;
    }
    else
    {
        absolute = tb_gui_path_under(blocks, current, tb_text_from_cstr(path));
    }
    tb_blocks_free(blocks, current);
    return absolute;
}

/* ---------------------------------------------------------------------------
 * What a cell says.
 * ------------------------------------------------------------------------- */

/* A size as a person reads it: bytes, then a decimal of the largest unit. */
static tb_text tb_gui_browser_size_text(uint64_t size, char *buffer, size_t capacity)
{
    static const char *const units[] = {"KB", "MB", "GB", "TB"};
    double amount = (double)size;
    size_t unit = 0;

    if (size < 1024)
    {
        return tb_text_make(buffer, tb_fmt_buffer(buffer, capacity, "%u B", (unsigned)size));
    }
    amount /= 1024.0;
    while (amount >= 1024.0 && unit + 1 < sizeof(units) / sizeof(units[0]))
    {
        amount /= 1024.0;
        unit++;
    }
    return tb_text_make(buffer, tb_fmt_buffer(buffer, capacity, "%.1f %s", amount, units[unit]));
}

/* Seconds since 1970 as a date and a time of day, in UTC: the engine has
 * no time zones, and a date that is the same on every machine is better
 * than one that guesses. */
static tb_text tb_gui_browser_date_text(int64_t seconds, char *buffer, size_t capacity)
{
    const int64_t day_seconds = 86400;
    int64_t days = seconds / day_seconds;
    int64_t rest = seconds % day_seconds;

    if (rest < 0)
    {
        rest += day_seconds;
        days--;
    }
    /* Days to a civil date, by eras of 400 years that begin in March. */
    const int64_t shifted = days + 719468;
    const int64_t era = (shifted >= 0 ? shifted : shifted - 146096) / 146097;
    const int64_t day_of_era = shifted - era * 146097;
    const int64_t year_of_era =
        (day_of_era - day_of_era / 1460 + day_of_era / 36524 - day_of_era / 146096) / 365;
    const int64_t day_of_year =
        day_of_era - (365 * year_of_era + year_of_era / 4 - year_of_era / 100);
    const int64_t month_from_march = (5 * day_of_year + 2) / 153;
    const int64_t day = day_of_year - (153 * month_from_march + 2) / 5 + 1;
    const int64_t month = month_from_march < 10 ? month_from_march + 3 : month_from_march - 9;
    const int64_t year = year_of_era + era * 400 + (month <= 2 ? 1 : 0);

    return tb_text_make(buffer, tb_fmt_buffer(buffer, capacity, "%04d-%02d-%02d %02d:%02d",
                                              (int)year, (int)month, (int)day, (int)(rest / 3600),
                                              (int)(rest % 3600 / 60)));
}

/* ---------------------------------------------------------------------------
 * The table's source, and the icon grid's.
 * ------------------------------------------------------------------------- */

static size_t tb_gui_browser_row_count(void *user)
{
    const tb_gui_browser *const browser = (const tb_gui_browser *)user;

    return browser->count;
}

static tb_text tb_gui_browser_cell(void *user, size_t row, size_t column, char *buffer,
                                   size_t capacity)
{
    const tb_gui_browser *const browser = (const tb_gui_browser *)user;
    const tb_gui_file_item *const item = &browser->items[row];

    if (column == TB_GUI_BROWSER_NAME_COLUMN)
    {
        return tb_gui_browser_name(browser, row);
    }
    if (column == TB_GUI_BROWSER_SIZE_COLUMN)
    {
        return item->directory ? tb_text_make("", 0)
                               : tb_gui_browser_size_text(item->size, buffer, capacity);
    }
    return tb_gui_browser_date_text(item->modified, buffer, capacity);
}

/* Directories before files, then by the column, then by the name. */
static int tb_gui_browser_compare(void *user, size_t left, size_t right, size_t column)
{
    const tb_gui_browser *const browser = (const tb_gui_browser *)user;
    const tb_gui_file_item *const a = &browser->items[left];
    const tb_gui_file_item *const b = &browser->items[right];

    if (a->directory != b->directory)
    {
        return a->directory ? -1 : 1;
    }
    if (column == TB_GUI_BROWSER_SIZE_COLUMN && a->size != b->size)
    {
        return a->size < b->size ? -1 : 1;
    }
    if (column == TB_GUI_BROWSER_DATE_COLUMN && a->modified != b->modified)
    {
        return a->modified < b->modified ? -1 : 1;
    }
    return tb_gui_browser_compare_names(tb_gui_browser_name(browser, left),
                                        tb_gui_browser_name(browser, right));
}

/* A file is shown when it matches the patterns; a directory always, so
 * that it can be entered. */
static bool tb_gui_browser_accepts(void *user, size_t row)
{
    const tb_gui_browser *const browser = (const tb_gui_browser *)user;

    if (browser->items[row].directory)
    {
        return true;
    }
    return !browser->directories_only &&
           tb_gui_match_patterns(browser->patterns, tb_gui_browser_name(browser, row));
}

/* Why a name was not taken, for the table to show. */
static const char *tb_gui_browser_reason(tb_fs_result result)
{
    switch (result)
    {
    case TB_FS_EXISTS:
        return "That name is taken.";
    case TB_FS_ACCESS:
        return "It may not be renamed.";
    case TB_FS_NOT_FOUND:
        return "It is no longer there.";
    case TB_FS_INVALID:
    case TB_FS_TOO_LARGE:
        return "That is not a name.";
    case TB_FS_OK:
    case TB_FS_NOT_DIRECTORY:
    case TB_FS_IS_DIRECTORY:
    case TB_FS_NOT_EMPTY:
    case TB_FS_NO_SPACE:
    case TB_FS_BUFFER_TOO_SMALL:
    case TB_FS_NO_MEMORY:
    case TB_FS_OS_ERROR:
    case TB_FS_END:
        break;
    }
    return "It could not be renamed.";
}

/* Whether text is a name of one entry: something, and no separator. */
static bool tb_gui_browser_is_name(tb_text text)
{
    if (text.length == 0 || tb_text_equal(text, TB_TEXT(".")) || tb_text_equal(text, TB_TEXT("..")))
    {
        return false;
    }
    for (size_t index = 0; index < text.length; index++)
    {
        if (text.bytes[index] == '/' || text.bytes[index] == '\\' || text.bytes[index] == '\0')
        {
            return false;
        }
    }
    return true;
}

/* Keep a name among the browser's: where it begins. */
static size_t tb_gui_browser_keep_name(tb_gui_browser *browser, tb_text name)
{
    const size_t at = browser->names_length;

    if (browser->names_length + name.length + 1 > browser->names_capacity)
    {
        size_t capacity = browser->names_capacity > 0 ? browser->names_capacity : 4096;
        while (capacity < browser->names_length + name.length + 1)
        {
            capacity *= 2;
        }
        browser->names =
            (char *)tb_blocks_realloc(tb_gui_browser_blocks(browser), browser->names, capacity);
        browser->names_capacity = capacity;
    }
    memcpy(browser->names + at, name.bytes, name.length);
    browser->names[at + name.length] = '\0';
    browser->names_length += name.length + 1;
    return at;
}

/* A name typed over an entry's: the entry is renamed on the disk. */
static bool tb_gui_browser_set_text(void *user, size_t row, size_t column, tb_text text,
                                    const char **reason)
{
    tb_gui_browser *const browser = (tb_gui_browser *)user;
    char *from = NULL;
    bool renamed = false;

    if (column != TB_GUI_BROWSER_NAME_COLUMN || row >= browser->count)
    {
        return false;
    }
    if (tb_text_equal(text, tb_gui_browser_name(browser, row)))
    {
        return true;
    }
    if (!tb_gui_browser_is_name(text))
    {
        *reason = "That is not a name.";
        return false;
    }
    const char *const old_path = tb_gui_browser_join(browser, tb_gui_browser_name(browser, row));
    if (old_path == NULL)
    {
        *reason = "That is not a name.";
        return false;
    }
    from = tb_blocks_copy_string(tb_gui_browser_blocks(browser), old_path);
    const char *const new_path = tb_gui_browser_join(browser, text);
    tb_fs_info info = TB_ZERO;
    tb_fs_result result = TB_FS_INVALID;
    if (new_path != NULL)
    {
        /* A rename replaces a file of the new name: here that is refused. */
        const tb_path_view target = {new_path, tb_str_length(new_path)};
        result = tb_fs_query(target, &info) == TB_FS_OK
                     ? TB_FS_EXISTS
                     : tb_fs_rename(TB_LITERAL(tb_path_view){from, tb_str_length(from)}, target);
    }
    if (result == TB_FS_OK)
    {
        browser->items[row].name = tb_gui_browser_keep_name(browser, text);
        browser->items[row].name_length = text.length;
        renamed = true;
    }
    else
    {
        *reason = tb_gui_browser_reason(result);
    }
    tb_blocks_free(tb_gui_browser_blocks(browser), from);
    return renamed;
}

static size_t tb_gui_browser_icon_count(void *user)
{
    const tb_gui_browser *const browser = (const tb_gui_browser *)user;

    return tb_table_view_row_count(browser->table);
}

/* The entry an icon stands for: the table's row at the icon's place. */
static size_t tb_gui_browser_icon_row(const tb_gui_browser *browser, size_t index)
{
    return tb_table_view_row_at(browser->table, index);
}

static tb_text tb_gui_browser_icon_label(void *user, size_t index, char *buffer, size_t capacity)
{
    const tb_gui_browser *const browser = (const tb_gui_browser *)user;
    const size_t row = tb_gui_browser_icon_row(browser, index);

    (void)buffer;
    (void)capacity;
    return row < browser->count ? tb_gui_browser_name(browser, row) : tb_text_make("", 0);
}

static const tb_image *tb_gui_browser_icon_image(void *user, size_t index)
{
    const tb_gui_browser *const browser = (const tb_gui_browser *)user;
    const size_t row = tb_gui_browser_icon_row(browser, index);

    if (row >= browser->count)
    {
        return NULL;
    }
    return browser->items[row].directory ? browser->folder_image : browser->file_image;
}

/* An entry dragged out carries its path, as text, under the type "file". */
static bool tb_gui_browser_icon_drag(void *user, size_t index, tb_gui_drag_desc *desc)
{
    tb_gui_browser *const browser = (tb_gui_browser *)user;
    const size_t row = tb_gui_browser_icon_row(browser, index);

    if (row >= browser->count)
    {
        return false;
    }
    const char *const path = tb_gui_browser_join(browser, tb_gui_browser_name(browser, row));
    if (path == NULL)
    {
        return false;
    }
    *desc = TB_LITERAL(tb_gui_drag_desc){.type = "file",
                                         .data = path,
                                         .size = tb_str_length(path) + 1,
                                         .text = browser->names + browser->items[row].name};
    return true;
}

/* ---------------------------------------------------------------------------
 * A directory read, a part an update.
 * ------------------------------------------------------------------------- */

/* The rows changed: both views ask again. */
static void tb_gui_browser_show_rows(tb_gui_browser *browser)
{
    (void)tb_table_view_refresh(browser->table);
    (void)tb_iconview_refresh(browser->icons);
    browser->shown = browser->self.gui->time;
    browser->shown_count = browser->count;
}

static void tb_gui_browser_forget_entries(tb_gui_browser *browser)
{
    (void)tb_directory_close(&browser->reading);
    browser->loading = false;
    browser->count = 0;
    browser->names_length = 0;
    tb_table_view_clear_selection(browser->table);
    tb_iconview_clear_selection(browser->icons);
}

/* Take an entry read: its name, and what the file system says of it. */
static void tb_gui_browser_add(tb_gui_browser *browser, tb_text name)
{
    const char *const path = tb_gui_browser_join(browser, name);
    tb_fs_info info = TB_ZERO;

    if (path == NULL ||
        tb_fs_query(TB_LITERAL(tb_path_view){path, tb_str_length(path)}, &info) != TB_FS_OK)
    {
        /* Gone since it was listed, or not to be looked at: not shown. */
        return;
    }
    if (browser->count == browser->capacity)
    {
        browser->capacity = browser->capacity > 0 ? browser->capacity * 2 : 256;
        browser->items =
            (tb_gui_file_item *)tb_blocks_realloc(tb_gui_browser_blocks(browser), browser->items,
                                                  browser->capacity * sizeof(*browser->items));
    }
    browser->items[browser->count] =
        TB_LITERAL(tb_gui_file_item){.name = tb_gui_browser_keep_name(browser, name),
                                     .name_length = name.length,
                                     .directory = info.kind == TB_FS_DIRECTORY,
                                     .size = info.kind == TB_FS_REGULAR ? info.size : 0,
                                     .modified = info.modified_seconds};
    browser->count++;
}

/* Read the next entry: false at the end, or when reading failed. */
static bool tb_gui_browser_read_one(tb_gui_browser *browser)
{
    char name[TB_GUI_BROWSER_NAME] = {0};
    size_t required = 0;
    const tb_fs_result result = tb_directory_next(&browser->reading, name, sizeof(name), &required);

    if (result == TB_FS_OK)
    {
        tb_gui_browser_add(browser, tb_text_make(name, required > 0 ? required - 1 : 0));
        return true;
    }
    if (result == TB_FS_INVALID)
    {
        /* A name that is not Unicode: passed over, and reading goes on. */
        return true;
    }
    if (result == TB_FS_BUFFER_TOO_SMALL && required > sizeof(name))
    {
        char *const longer = (char *)tb_blocks_alloc(tb_gui_browser_blocks(browser), required);
        size_t again = 0;
        const bool read =
            tb_directory_next(&browser->reading, longer, required, &again) == TB_FS_OK;
        if (read)
        {
            tb_gui_browser_add(browser, tb_text_make(longer, again > 0 ? again - 1 : 0));
        }
        tb_blocks_free(tb_gui_browser_blocks(browser), longer);
        return read;
    }
    return false;
}

static void tb_gui_browser_choose_wanted(tb_gui_browser *browser);

/* The timer that reads on (tb_gui_after()): entries until the update's
 * share of time is spent, then itself again, until the end. */
static void tb_gui_browser_read(tb_gui *gui, double seconds, void *user)
{
    tb_gui_browser *const browser = (tb_gui_browser *)user;
    const uint64_t until = tb_platform_clock_nanoseconds() + TB_GUI_BROWSER_READ_NANOSECONDS;

    (void)seconds;
    browser->after = TB_GUI_TIMER_NONE;
    while (browser->loading)
    {
        for (size_t run = 0; run < TB_GUI_BROWSER_READ_RUN && browser->loading; run++)
        {
            browser->loading = tb_gui_browser_read_one(browser);
        }
        if (tb_platform_clock_nanoseconds() >= until)
        {
            break;
        }
    }
    if (browser->loading)
    {
        if (browser->count != browser->shown_count &&
            gui->time - browser->shown >= TB_GUI_BROWSER_SHOW_SECONDS)
        {
            tb_gui_browser_show_rows(browser);
        }
        browser->after = tb_gui_after(gui, 0.0, tb_gui_browser_read, browser);
        return;
    }
    (void)tb_directory_close(&browser->reading);
    tb_gui_browser_show_rows(browser);
    tb_gui_browser_choose_wanted(browser);
    if (!tb_widget_equal(gui->focus, browser->path))
    {
        (void)tb_widget_see_caret(browser->path);
    }
    tb_gui_browser_call(browser, browser->directory_command);
}

/* Show a directory: false, and nothing changes, when it cannot be opened. */
static bool tb_gui_browser_open(tb_gui_browser *browser, const char *path)
{
    char *const absolute = tb_gui_browser_absolute(tb_gui_browser_blocks(browser), path);
    tb_directory opened = {0};

    if (absolute == NULL ||
        tb_directory_open(TB_LITERAL(tb_path_view){absolute, tb_str_length(absolute)}, &opened) !=
            TB_FS_OK)
    {
        tb_blocks_free(tb_gui_browser_blocks(browser), absolute);
        return false;
    }
    tb_gui_browser_forget_entries(browser);
    tb_blocks_free(tb_gui_browser_blocks(browser), browser->directory);
    browser->directory = absolute;
    browser->reading = opened;
    browser->loading = true;
    /* The path's end is the part that says where: the caret goes there,
     * and the field is scrolled to it once it has a place. */
    (void)tb_widget_set_text(browser->path, absolute);
    (void)tb_widget_select(browser->path, tb_str_length(absolute), tb_str_length(absolute));
    (void)tb_widget_see_caret(browser->path);
    tb_gui_browser_show_rows(browser);
    if (!tb_gui_timer_running(browser->after))
    {
        browser->after = tb_gui_after(browser->self.gui, 0.0, tb_gui_browser_read, browser);
    }
    tb_gui_browser_call(browser, browser->directory_command);
    return true;
}

/* ---------------------------------------------------------------------------
 * What is chosen, in whichever view is shown.
 * ------------------------------------------------------------------------- */

static size_t tb_gui_browser_active(const tb_gui_browser *browser)
{
    if (browser->view == TB_FILE_VIEW_LIST)
    {
        return tb_table_view_active(browser->table);
    }
    const size_t icon = tb_iconview_active(browser->icons);
    return icon == SIZE_MAX ? SIZE_MAX : tb_gui_browser_icon_row(browser, icon);
}

/* Choose one entry alone, in both views, and show it. */
static void tb_gui_browser_choose(tb_gui_browser *browser, size_t row)
{
    const size_t place = tb_table_view_position_of(browser->table, row);

    tb_table_view_clear_selection(browser->table);
    tb_iconview_clear_selection(browser->icons);
    if (place == SIZE_MAX)
    {
        return;
    }
    (void)tb_table_view_select(browser->table, row, true);
    (void)tb_table_view_activate(browser->table, row);
    (void)tb_table_view_see(browser->table, row);
    (void)tb_iconview_select(browser->icons, place, true);
    (void)tb_iconview_activate(browser->icons, place);
    (void)tb_iconview_see(browser->icons, place);
}

static size_t tb_gui_browser_find(const tb_gui_browser *browser, tb_text name)
{
    for (size_t index = 0; index < browser->count; index++)
    {
        if (tb_text_equal(tb_gui_browser_name(browser, index), name))
        {
            return index;
        }
    }
    return SIZE_MAX;
}

static void tb_gui_browser_choose_wanted(tb_gui_browser *browser)
{
    if (browser->wanted != NULL)
    {
        const size_t row = tb_gui_browser_find(browser, tb_text_from_cstr(browser->wanted));
        if (row != SIZE_MAX)
        {
            tb_gui_browser_choose(browser, row);
        }
        tb_blocks_free(tb_gui_browser_blocks(browser), browser->wanted);
        browser->wanted = NULL;
    }
}

/* Carry what is chosen from the view that was shown to the other. */
static void tb_gui_browser_carry_selection(tb_gui_browser *browser, tb_file_view to)
{
    const size_t places = tb_table_view_row_count(browser->table);

    if (to == TB_FILE_VIEW_ICONS)
    {
        tb_iconview_clear_selection(browser->icons);
        for (size_t place = 0; place < places; place++)
        {
            if (tb_table_view_selected(browser->table, tb_table_view_row_at(browser->table, place)))
            {
                (void)tb_iconview_select(browser->icons, place, true);
            }
        }
        return;
    }
    tb_table_view_clear_selection(browser->table);
    for (size_t place = 0; place < places; place++)
    {
        if (tb_iconview_selected(browser->icons, place))
        {
            (void)tb_table_view_select(browser->table, tb_table_view_row_at(browser->table, place),
                                       true);
        }
    }
}

static void tb_gui_browser_show_view(tb_gui_browser *browser, tb_file_view view)
{
    if (browser->view != view)
    {
        tb_gui_browser_carry_selection(browser, view);
    }
    browser->view = view;
    tb_widget_set_visible(browser->table, view == TB_FILE_VIEW_LIST);
    tb_widget_set_visible(browser->icons, view == TB_FILE_VIEW_ICONS);
    (void)tb_segmented_select(browser->switcher, view == TB_FILE_VIEW_LIST ? 0 : 1);
}

/* Activate an entry: a directory is entered, a file given to the command. */
static void tb_gui_browser_activate(tb_gui_browser *browser, size_t row)
{
    if (row >= browser->count)
    {
        return;
    }
    if (browser->items[row].directory)
    {
        const char *const path = tb_gui_browser_join(browser, tb_gui_browser_name(browser, row));
        if (path != NULL)
        {
            char *const into = tb_blocks_copy_string(tb_gui_browser_blocks(browser), path);
            (void)tb_gui_browser_open(browser, into);
            tb_blocks_free(tb_gui_browser_blocks(browser), into);
        }
        return;
    }
    tb_gui_browser_call(browser, browser->activate_command);
}

/* ---------------------------------------------------------------------------
 * The bar, the views' commands, and the context menu.
 * ------------------------------------------------------------------------- */

static void tb_gui_browser_on_up(const tb_gui_event *event, void *user)
{
    tb_gui_browser *const browser = (tb_gui_browser *)user;

    (void)event;
    (void)tb_file_browser_up(browser->self);
}

/* Enter in the path field goes to the directory typed; one that cannot be
 * opened puts the field back. */
static void tb_gui_browser_on_path_key(const tb_gui_event *event, void *user)
{
    tb_gui_browser *const browser = (tb_gui_browser *)user;

    if (event->key != TB_KEY_ENTER)
    {
        return;
    }
    tb_gui_accept_event(event);
    const tb_text typed = tb_widget_text(browser->path);
    char *const path = (char *)tb_blocks_alloc(tb_gui_browser_blocks(browser), typed.length + 1);
    memcpy(path, typed.bytes, typed.length);
    path[typed.length] = '\0';
    if (!tb_gui_browser_open(browser, path) && browser->directory != NULL)
    {
        (void)tb_widget_set_text(browser->path, browser->directory);
    }
    tb_blocks_free(tb_gui_browser_blocks(browser), path);
}

static void tb_gui_browser_on_search(const tb_gui_event *event, void *user)
{
    tb_gui_browser *const browser = (tb_gui_browser *)user;
    const tb_text typed = tb_widget_text(event->widget);
    const size_t column = TB_GUI_BROWSER_NAME_COLUMN;
    char *const text = (char *)tb_blocks_alloc(tb_gui_browser_blocks(browser), typed.length + 1);

    memcpy(text, typed.bytes, typed.length);
    text[typed.length] = '\0';
    (void)tb_table_view_set_filter_text(browser->table, text, &column, 1);
    (void)tb_iconview_refresh(browser->icons);
    tb_iconview_clear_selection(browser->icons);
    tb_blocks_free(tb_gui_browser_blocks(browser), text);
}

static void tb_gui_browser_on_switch(const tb_gui_event *event, void *user)
{
    tb_gui_browser *const browser = (tb_gui_browser *)user;

    tb_gui_browser_show_view(browser, tb_segmented_current(event->widget) == 1 ? TB_FILE_VIEW_ICONS
                                                                               : TB_FILE_VIEW_LIST);
}

static void tb_gui_browser_on_select(const tb_gui_event *event, void *user)
{
    const tb_gui_browser *const browser = (const tb_gui_browser *)user;

    (void)event;
    tb_gui_browser_call(browser, browser->command);
}

static void tb_gui_browser_on_activate(const tb_gui_event *event, void *user)
{
    tb_gui_browser *const browser = (tb_gui_browser *)user;

    (void)event;
    tb_gui_browser_activate(browser, tb_gui_browser_active(browser));
}

/* The table was sorted: the icon grid follows its order. */
static void tb_gui_browser_on_sort(const tb_gui_event *event, void *user)
{
    const tb_gui_browser *const browser = (const tb_gui_browser *)user;

    (void)event;
    (void)tb_iconview_refresh(browser->icons);
    tb_iconview_clear_selection(browser->icons);
}

static void tb_gui_browser_on_menu_open(const tb_gui_event *event, void *user)
{
    tb_gui_browser *const browser = (tb_gui_browser *)user;

    (void)event;
    tb_gui_browser_activate(browser, tb_gui_browser_active(browser));
}

static void tb_gui_browser_on_menu_rename(const tb_gui_event *event, void *user)
{
    const tb_gui_browser *const browser = (const tb_gui_browser *)user;

    (void)event;
    (void)tb_file_browser_rename(browser->self, tb_gui_browser_active(browser));
}

static void tb_gui_browser_on_menu_folder(const tb_gui_event *event, void *user)
{
    const tb_gui_browser *const browser = (const tb_gui_browser *)user;

    (void)event;
    (void)tb_file_browser_make_directory(browser->self, NULL);
}

static void tb_gui_browser_on_menu_refresh(const tb_gui_event *event, void *user)
{
    const tb_gui_browser *const browser = (const tb_gui_browser *)user;

    (void)event;
    (void)tb_file_browser_refresh(browser->self);
}

/* The right button let go over a view: its menu, at the mouse. */
static void tb_gui_browser_on_click(const tb_gui_event *event, void *user)
{
    tb_gui_browser *const browser = (tb_gui_browser *)user;

    if (event->button != TB_MOUSE_BUTTON_RIGHT)
    {
        return;
    }
    if (!tb_widget_alive(browser->menu))
    {
        browser->menu = tb_menu(browser->self);
        (void)tb_menu_add(browser->menu,
                          TB_TEMPORARY(tb_menu_item_desc, .label = "&Open",
                                       .command = tb_gui_browser_on_menu_open, .user = browser));
        (void)tb_menu_add(browser->menu,
                          TB_TEMPORARY(tb_menu_item_desc, .label = "&Rename", .accelerator = "F2",
                                       .command = tb_gui_browser_on_menu_rename, .user = browser));
        (void)tb_menu_add(browser->menu,
                          TB_TEMPORARY(tb_menu_item_desc, .kind = TB_MENU_ITEM_SEPARATOR));
        (void)tb_menu_add(browser->menu,
                          TB_TEMPORARY(tb_menu_item_desc, .label = "&New Folder",
                                       .command = tb_gui_browser_on_menu_folder, .user = browser));
        (void)tb_menu_add(browser->menu,
                          TB_TEMPORARY(tb_menu_item_desc, .label = "Re&fresh", .accelerator = "F5",
                                       .command = tb_gui_browser_on_menu_refresh, .user = browser));
    }
    (void)tb_menu_popup(browser->menu, event->position);
}

/* ---------------------------------------------------------------------------
 * The kind.
 * ------------------------------------------------------------------------- */

static void tb_gui_browser_destroy(tb_widget widget, void *data)
{
    tb_gui_browser *const browser = (tb_gui_browser *)data;

    (void)widget;
    (void)tb_gui_timer_cancel(browser->after);
    (void)tb_directory_close(&browser->reading);
    tb_blocks_free(&widget.gui->blocks, browser->directory);
    tb_blocks_free(&widget.gui->blocks, browser->patterns);
    tb_blocks_free(&widget.gui->blocks, browser->wanted);
    tb_blocks_free(&widget.gui->blocks, browser->items);
    tb_blocks_free(&widget.gui->blocks, browser->names);
    tb_blocks_free(&widget.gui->blocks, browser->scratch);
    *browser = TB_LITERAL(tb_gui_browser) TB_ZERO;
}

/* Keys its views did not use: Backspace goes up, F5 reads again, and F2
 * renames in the icon grid, which edits nothing itself. */
static bool tb_gui_browser_event(tb_widget widget, void *data, const tb_gui_event *event)
{
    const tb_gui_browser *const browser = (const tb_gui_browser *)data;

    if (event->kind != TB_GUI_EVENT_KEY || !tb_widget_alive(browser->table))
    {
        return false;
    }
    const bool from_view = tb_widget_equal(event->target, browser->table) ||
                           tb_widget_equal(event->target, browser->icons);
    if (event->key == TB_KEY_F5)
    {
        return tb_file_browser_refresh(widget);
    }
    if (from_view && event->key == TB_KEY_BACKSPACE)
    {
        return tb_file_browser_up(widget);
    }
    if (from_view && event->key == TB_KEY_F2)
    {
        return tb_file_browser_rename(widget, tb_gui_browser_active(browser));
    }
    return false;
}

/* What a layout file cannot hold yet: the directory it shows. */
static const char *tb_gui_browser_unsaved(tb_widget widget, const void *data)
{
    const tb_gui_browser *const browser = (const tb_gui_browser *)data;

    (void)widget;
    return browser->directory != NULL ? "a file browser's directory" : NULL;
}

static const tb_widget_class tb_gui_browser_kind = {.name = "filebrowser",
                                                    .data_size = sizeof(tb_gui_browser),
                                                    .mouse_filter = TB_GUI_MOUSE_PASS,
                                                    .role = TB_GUI_ROLE_GROUP,
                                                    .destroy = tb_gui_browser_destroy,
                                                    .event = tb_gui_browser_event,
                                                    .unsaved = tb_gui_browser_unsaved};

static const tb_widget_class *tb_gui_browser_kind_of(void)
{
    return &tb_gui_browser_kind;
}

const tb_widget_class *tb_file_browser_class(void)
{
    return &tb_gui_browser_kind;
}

void tb_gui_register_file_browser(tb_gui *gui)
{
    (void)tb_gui_register_class(gui, &tb_gui_browser_kind);
}

/* The bar over the views: up, the path, the filter, and the switch. */
static void tb_gui_browser_make_bar(tb_gui_browser *browser, tb_widget bar)
{
    browser->up = tb_button(bar, TB_TEMPORARY(tb_button_desc, .text = "Up",
                                              .command = tb_gui_browser_on_up, .user = browser));
    (void)tb_grid(browser->up, TB_TEMPORARY(tb_grid_options, .padx = {0.0f, TB_GUI_BROWSER_GAP}));
    browser->path = tb_entry(bar, TB_TEMPORARY(tb_entry_desc, .placeholder = "A directory"));
    tb_widget_set_name(browser->path, "path");
    (void)tb_bind(browser->path, TB_GUI_EVENT_KEY, tb_gui_browser_on_path_key, browser);
    (void)tb_grid(browser->path, TB_TEMPORARY(tb_grid_options, .column = 1, .sticky = TB_STICKY_EW,
                                              .padx = {0.0f, TB_GUI_BROWSER_GAP}));
    browser->search =
        tb_entry(bar, TB_TEMPORARY(tb_entry_desc, .placeholder = "Filter", .width = 14));
    tb_widget_set_name(browser->search, "filter");
    (void)tb_bind(browser->search, TB_GUI_EVENT_CHANGED, tb_gui_browser_on_search, browser);
    (void)tb_grid(browser->search,
                  TB_TEMPORARY(tb_grid_options, .column = 2, .padx = {0.0f, TB_GUI_BROWSER_GAP}));
    browser->switcher =
        tb_segmented(bar, TB_TEMPORARY(tb_segmented_desc, .values = "List\nIcons",
                                       .command = tb_gui_browser_on_switch, .user = browser));
    (void)tb_grid(browser->switcher, TB_TEMPORARY(tb_grid_options, .column = 3));
    (void)tb_grid_column_configure(bar, 1, TB_TEMPORARY(tb_grid_track, .weight = 1.0f));
}

tb_widget tb_file_browser(tb_widget parent, const tb_file_browser_desc *desc)
{
    const tb_file_browser_desc chosen = desc != NULL ? *desc : TB_LITERAL(tb_file_browser_desc){0};
    const tb_widget widget = tb_widget_create(parent, &tb_gui_browser_kind);
    tb_gui_browser *const browser = tb_gui_browser_of(widget);

    if (browser == NULL)
    {
        return widget;
    }
    browser->self = widget;
    browser->view = chosen.view;
    browser->directories_only = chosen.directories_only;
    browser->folder_image = chosen.folder_image;
    browser->file_image = chosen.file_image;
    browser->command = TB_LITERAL(tb_gui_command){chosen.command, chosen.user};
    browser->activate_command = TB_LITERAL(tb_gui_command){chosen.activate_command, chosen.user};
    browser->directory_command = TB_LITERAL(tb_gui_command){chosen.directory_command, chosen.user};
    browser->patterns = chosen.patterns != NULL
                            ? tb_blocks_copy_string(&widget.gui->blocks, chosen.patterns)
                            : NULL;

    const tb_widget bar = tb_frame(widget, NULL);
    (void)tb_grid(bar, TB_TEMPORARY(tb_grid_options, .sticky = TB_STICKY_EW,
                                    .pady = {0.0f, TB_GUI_BROWSER_GAP}));
    tb_gui_browser_make_bar(browser, bar);
    tb_widget_set_visible(bar, !chosen.no_bar);

    browser->table = tb_table_view(
        widget, TB_TEMPORARY(tb_table_view_desc,
                             .source = {.user = browser,
                                        .row_count = tb_gui_browser_row_count,
                                        .cell_text = tb_gui_browser_cell,
                                        .compare = tb_gui_browser_compare,
                                        .set_text = tb_gui_browser_set_text},
                             .selectmode = chosen.selectmode, .height = chosen.height,
                             .width = TB_GUI_BROWSER_NAME_WIDTH + TB_GUI_BROWSER_SIZE_WIDTH +
                                      TB_GUI_BROWSER_DATE_WIDTH + TB_GUI_BROWSER_BAR_ROOM,
                             .command = tb_gui_browser_on_select,
                             .activate_command = tb_gui_browser_on_activate,
                             .sort_command = tb_gui_browser_on_sort, .user = browser));
    tb_widget_set_name(browser->table, "list");
    (void)tb_table_view_add_column(
        browser->table, TB_TEMPORARY(tb_table_view_column_desc, .heading = "Name",
                                     .width = TB_GUI_BROWSER_NAME_WIDTH, .editable = true));
    (void)tb_table_view_add_column(browser->table,
                                   TB_TEMPORARY(tb_table_view_column_desc, .heading = "Size",
                                                .width = TB_GUI_BROWSER_SIZE_WIDTH,
                                                .align = TB_FONT_ALIGN_RIGHT));
    (void)tb_table_view_add_column(
        browser->table, TB_TEMPORARY(tb_table_view_column_desc, .heading = "Modified (UTC)",
                                     .width = TB_GUI_BROWSER_DATE_WIDTH));
    (void)tb_table_view_set_filter(browser->table, tb_gui_browser_accepts, browser);
    (void)tb_table_view_sort(browser->table, TB_GUI_BROWSER_NAME_COLUMN, false);
    (void)tb_grid(browser->table,
                  TB_TEMPORARY(tb_grid_options, .row = 1, .sticky = TB_STICKY_NSEW));
    (void)tb_bind(browser->table, TB_GUI_EVENT_CLICK, tb_gui_browser_on_click, browser);

    browser->icons = tb_iconview(
        widget, TB_TEMPORARY(tb_iconview_desc,
                             .source = {.user = browser,
                                        .count = tb_gui_browser_icon_count,
                                        .label = tb_gui_browser_icon_label,
                                        .image = tb_gui_browser_icon_image,
                                        .drag = tb_gui_browser_icon_drag},
                             .selectmode = chosen.selectmode, .command = tb_gui_browser_on_select,
                             .activate_command = tb_gui_browser_on_activate, .user = browser));
    tb_widget_set_name(browser->icons, "icons");
    (void)tb_grid(browser->icons,
                  TB_TEMPORARY(tb_grid_options, .row = 1, .sticky = TB_STICKY_NSEW));
    (void)tb_bind(browser->icons, TB_GUI_EVENT_CLICK, tb_gui_browser_on_click, browser);
    (void)tb_grid_row_configure(widget, 1, TB_TEMPORARY(tb_grid_track, .weight = 1.0f));
    (void)tb_grid_column_configure(widget, 0, TB_TEMPORARY(tb_grid_track, .weight = 1.0f));
    tb_gui_browser_show_view(browser, chosen.view);
    (void)tb_gui_browser_open(browser, chosen.directory);
    return widget;
}

/* ---------------------------------------------------------------------------
 * What an application asks of it.
 * ------------------------------------------------------------------------- */

bool tb_file_browser_set_directory(tb_widget widget, const char *path)
{
    tb_gui_browser *const browser = tb_gui_browser_of(widget);

    return browser != NULL && tb_gui_browser_open(browser, path);
}

tb_text tb_file_browser_directory(tb_widget widget)
{
    const tb_gui_browser *const browser = tb_gui_browser_of(widget);

    if (browser == NULL || browser->directory == NULL)
    {
        return tb_text_make("", 0);
    }
    return tb_text_from_cstr(browser->directory);
}

bool tb_file_browser_up(tb_widget widget)
{
    tb_gui_browser *const browser = tb_gui_browser_of(widget);
    tb_path_result result = TB_PATH_OK;
    tb_path_parts parts = TB_ZERO;
    bool went = false;

    if (browser == NULL || browser->directory == NULL)
    {
        return false;
    }
    const tb_path_view here = {browser->directory, tb_str_length(browser->directory)};
    /* The directory it leaves is chosen in the one it goes up to. */
    char *left = NULL;
    if (tb_path_parse(tb_fs_native_style(), here, &parts) == TB_PATH_OK && parts.name.length > 0)
    {
        left = (char *)tb_blocks_alloc(tb_gui_browser_blocks(browser), parts.name.length + 1);
        memcpy(left, parts.name.data, parts.name.length);
        left[parts.name.length] = '\0';
    }
    char *const parent = tb_path_parent_new(&tb_gui_browser_blocks(browser)->allocator,
                                            tb_fs_native_style(), here, &result);
    if (parent != NULL && !tb_str_equal(parent, browser->directory))
    {
        went = tb_gui_browser_open(browser, parent);
    }
    if (went && left != NULL)
    {
        tb_blocks_free(tb_gui_browser_blocks(browser), browser->wanted);
        browser->wanted = tb_blocks_copy_string(tb_gui_browser_blocks(browser), left);
    }
    tb_blocks_free(tb_gui_browser_blocks(browser), left);
    tb_str_free(&tb_gui_browser_blocks(browser)->allocator, parent);
    return went;
}

bool tb_file_browser_refresh(tb_widget widget)
{
    tb_gui_browser *const browser = tb_gui_browser_of(widget);
    bool read = false;

    if (browser == NULL || browser->directory == NULL)
    {
        return false;
    }
    char *const again = tb_blocks_copy_string(tb_gui_browser_blocks(browser), browser->directory);
    read = tb_gui_browser_open(browser, again);
    tb_blocks_free(tb_gui_browser_blocks(browser), again);
    return read;
}

bool tb_file_browser_loading(tb_widget widget)
{
    const tb_gui_browser *const browser = tb_gui_browser_of(widget);

    return browser != NULL && browser->loading;
}

size_t tb_file_browser_entry_count(tb_widget widget)
{
    const tb_gui_browser *const browser = tb_gui_browser_of(widget);

    return browser != NULL ? browser->count : 0;
}

bool tb_file_browser_entry(tb_widget widget, size_t index, tb_file_entry *entry)
{
    const tb_gui_browser *const browser = tb_gui_browser_of(widget);

    TB_ASSERT(entry != NULL);
    if (browser == NULL || index >= browser->count)
    {
        return false;
    }
    *entry = TB_LITERAL(tb_file_entry){.name = tb_gui_browser_name(browser, index),
                                       .directory = browser->items[index].directory,
                                       .size = browser->items[index].size,
                                       .modified_seconds = browser->items[index].modified};
    return true;
}

size_t tb_file_browser_shown_count(tb_widget widget)
{
    const tb_gui_browser *const browser = tb_gui_browser_of(widget);

    return browser != NULL ? tb_table_view_row_count(browser->table) : 0;
}

size_t tb_file_browser_shown_at(tb_widget widget, size_t position)
{
    const tb_gui_browser *const browser = tb_gui_browser_of(widget);

    return browser != NULL ? tb_table_view_row_at(browser->table, position) : SIZE_MAX;
}

size_t tb_file_browser_path(tb_widget widget, size_t index, char *buffer, size_t capacity)
{
    tb_gui_browser *const browser = tb_gui_browser_of(widget);

    TB_ASSERT(buffer != NULL || capacity == 0);
    if (browser == NULL || index >= browser->count || browser->directory == NULL)
    {
        return 0;
    }
    const char *const path = tb_gui_browser_join(browser, tb_gui_browser_name(browser, index));
    if (path == NULL)
    {
        return 0;
    }
    const size_t length = tb_str_length(path);
    if (length < capacity)
    {
        memcpy(buffer, path, length + 1);
    }
    return length;
}

size_t tb_file_browser_selection(tb_widget widget, size_t *indices, size_t capacity)
{
    const tb_gui_browser *const browser = tb_gui_browser_of(widget);
    size_t chosen = 0;

    TB_ASSERT(indices != NULL || capacity == 0);
    if (browser == NULL)
    {
        return 0;
    }
    if (browser->view == TB_FILE_VIEW_LIST)
    {
        return tb_table_view_selection(browser->table, indices, capacity);
    }
    const size_t places = tb_table_view_row_count(browser->table);
    for (size_t place = 0; place < places; place++)
    {
        if (tb_iconview_selected(browser->icons, place))
        {
            if (chosen < capacity)
            {
                indices[chosen] = tb_gui_browser_icon_row(browser, place);
            }
            chosen++;
        }
    }
    return chosen;
}

size_t tb_file_browser_active(tb_widget widget)
{
    const tb_gui_browser *const browser = tb_gui_browser_of(widget);

    return browser != NULL ? tb_gui_browser_active(browser) : SIZE_MAX;
}

bool tb_file_browser_select_name(tb_widget widget, const char *name)
{
    tb_gui_browser *const browser = tb_gui_browser_of(widget);

    TB_ASSERT(name != NULL);
    if (browser == NULL)
    {
        return false;
    }
    const size_t row = tb_gui_browser_find(browser, tb_text_from_cstr(name));
    if (row != SIZE_MAX)
    {
        tb_gui_browser_choose(browser, row);
        return true;
    }
    if (browser->loading)
    {
        /* Not read yet: chosen when it is. */
        tb_blocks_free(tb_gui_browser_blocks(browser), browser->wanted);
        browser->wanted = tb_blocks_copy_string(tb_gui_browser_blocks(browser), name);
        return true;
    }
    return false;
}

bool tb_file_browser_set_view(tb_widget widget, tb_file_view view)
{
    tb_gui_browser *const browser = tb_gui_browser_of(widget);

    if (browser == NULL || (view != TB_FILE_VIEW_LIST && view != TB_FILE_VIEW_ICONS))
    {
        return false;
    }
    tb_gui_browser_show_view(browser, view);
    return true;
}

tb_file_view tb_file_browser_view(tb_widget widget)
{
    const tb_gui_browser *const browser = tb_gui_browser_of(widget);

    return browser != NULL ? browser->view : TB_FILE_VIEW_LIST;
}

bool tb_file_browser_set_patterns(tb_widget widget, const char *patterns)
{
    tb_gui_browser *const browser = tb_gui_browser_of(widget);

    if (browser == NULL)
    {
        return false;
    }
    char *const copy = patterns != NULL && patterns[0] != '\0'
                           ? tb_blocks_copy_string(tb_gui_browser_blocks(browser), patterns)
                           : NULL;
    tb_blocks_free(tb_gui_browser_blocks(browser), browser->patterns);
    browser->patterns = copy;
    tb_table_view_clear_selection(browser->table);
    tb_iconview_clear_selection(browser->icons);
    tb_gui_browser_show_rows(browser);
    return true;
}

bool tb_file_browser_set_filter_text(tb_widget widget, const char *text)
{
    const tb_gui_browser *const browser = tb_gui_browser_of(widget);
    const size_t column = TB_GUI_BROWSER_NAME_COLUMN;

    if (browser == NULL)
    {
        return false;
    }
    (void)tb_widget_set_text(browser->search, text != NULL ? text : "");
    (void)tb_table_view_set_filter_text(browser->table, text, &column, 1);
    (void)tb_iconview_refresh(browser->icons);
    tb_iconview_clear_selection(browser->icons);
    return true;
}

bool tb_file_browser_rename(tb_widget widget, size_t index)
{
    tb_gui_browser *const browser = tb_gui_browser_of(widget);

    if (browser == NULL || index >= browser->count)
    {
        return false;
    }
    /* A name is edited in the list, which has a field for it. */
    tb_gui_browser_show_view(browser, TB_FILE_VIEW_LIST);
    tb_gui_layout(widget.gui);
    return tb_table_view_edit(browser->table, index, TB_GUI_BROWSER_NAME_COLUMN);
}

bool tb_file_browser_make_directory(tb_widget widget, const char *name)
{
    tb_gui_browser *const browser = tb_gui_browser_of(widget);
    char tried[64] = {0};
    tb_fs_result result = TB_FS_EXISTS;
    tb_text made = {0};

    if (browser == NULL || browser->directory == NULL)
    {
        return false;
    }
    if (name != NULL)
    {
        made = tb_text_from_cstr(name);
        const char *const path =
            tb_gui_browser_is_name(made) ? tb_gui_browser_join(browser, made) : NULL;
        result = path != NULL
                     ? tb_fs_make_directory(TB_LITERAL(tb_path_view){path, tb_str_length(path)})
                     : TB_FS_INVALID;
    }
    /* Without a name: "New folder", or the first "New folder N" not taken. */
    for (int32_t number = 1;
         name == NULL && result == TB_FS_EXISTS && number <= TB_GUI_BROWSER_NEW_NAMES; number++)
    {
        const size_t length = number == 1
                                  ? tb_fmt_buffer(tried, sizeof(tried), "New folder")
                                  : tb_fmt_buffer(tried, sizeof(tried), "New folder %d", number);
        made = tb_text_make(tried, length);
        const char *const path = tb_gui_browser_join(browser, made);
        result = path != NULL
                     ? tb_fs_make_directory(TB_LITERAL(tb_path_view){path, tb_str_length(path)})
                     : TB_FS_INVALID;
    }
    if (result != TB_FS_OK)
    {
        return false;
    }
    tb_gui_browser_add(browser, made);
    tb_gui_browser_show_rows(browser);
    const size_t row = tb_gui_browser_find(browser, made);
    if (row != SIZE_MAX)
    {
        tb_gui_browser_choose(browser, row);
    }
    return true;
}

tb_widget tb_file_browser_list(tb_widget widget)
{
    const tb_gui_browser *const browser = tb_gui_browser_of(widget);

    return browser != NULL ? browser->table : TB_WIDGET_NONE;
}

tb_widget tb_file_browser_icons(tb_widget widget)
{
    const tb_gui_browser *const browser = tb_gui_browser_of(widget);

    return browser != NULL ? browser->icons : TB_WIDGET_NONE;
}
