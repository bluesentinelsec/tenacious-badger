/* The entries a file browser shows: see file_list.h. */
#include "file_list.h"

#include "badger/file.h"
#include "badger/fmt.h"
#include "badger/memory.h"
#include "badger/path.h"
#include "badger/rng.h"
#include "badger/sort.h"
#include "badger/str.h"

#include <string.h>

#define FILE_SECONDS_A_DAY 86400

static const char *const file_column_names[FILE_COLUMN_COUNT] = {"Name", "Size", "Modified",
                                                                 "Kind"};

const char *file_column_name(file_column column)
{
    return (int32_t)column >= 0 && column < FILE_COLUMN_COUNT ? file_column_names[column] : "";
}

void file_list_free(file_list *list)
{
    tb_free(list->entries);
    *list = TB_LITERAL(file_list){0};
}

static file_entry *file_list_push(file_list *list)
{
    if (list->count == list->capacity)
    {
        list->capacity = list->capacity > 0 ? list->capacity * 2 : 64;
        list->entries =
            (file_entry *)tb_realloc_array(list->entries, list->capacity, sizeof(*list->entries));
    }
    file_entry *const entry = &list->entries[list->count];
    *entry = TB_LITERAL(file_entry) TB_ZERO;
    list->count++;
    return entry;
}

/* ---------------------------------------------------------------------------
 * Order.
 * ------------------------------------------------------------------------- */

/* A letter of ASCII as its small one, so that names sort as a person reads
 * them and not capitals first. */
static int file_fold(char letter)
{
    return letter >= 'A' && letter <= 'Z' ? letter - 'A' + 'a' : (unsigned char)letter;
}

static int file_compare_names(const char *left, const char *right)
{
    size_t at = 0;

    while (left[at] != '\0' && file_fold(left[at]) == file_fold(right[at]))
    {
        at++;
    }
    const int difference = file_fold(left[at]) - file_fold(right[at]);
    return difference != 0 ? difference : tb_str_compare(left, right);
}

static int file_compare_entries(const file_entry *left, const file_entry *right)
{
    if (left->directory != right->directory)
    {
        return left->directory ? -1 : 1;
    }
    return file_compare_names(left->name, right->name);
}

static int file_compare_sort(const void *left, const void *right, void *user)
{
    (void)user;
    return file_compare_entries((const file_entry *)left, (const file_entry *)right);
}

static int file_compare_numbers(uint64_t left, uint64_t right)
{
    return left < right ? -1 : (left > right ? 1 : 0);
}

int file_list_compare(const file_list *list, size_t left, size_t right, file_column column)
{
    const file_entry *const a = &list->entries[left];
    const file_entry *const b = &list->entries[right];

    switch (column)
    {
    case FILE_COLUMN_NAME:
        return file_compare_entries(a, b);
    case FILE_COLUMN_SIZE:
        return file_compare_numbers(a->size, b->size);
    case FILE_COLUMN_MODIFIED:
        return a->modified < b->modified ? -1 : (a->modified > b->modified ? 1 : 0);
    case FILE_COLUMN_KIND:
        return tb_str_compare(file_entry_kind(a), file_entry_kind(b));
    case FILE_COLUMN_COUNT:
        break;
    }
    return 0;
}

/* ---------------------------------------------------------------------------
 * Reading a directory, and making entries up.
 * ------------------------------------------------------------------------- */

static bool file_refuse(const char **reason, const char *why)
{
    if (reason != NULL)
    {
        *reason = why;
    }
    return false;
}

static tb_path_view file_view(const char *path)
{
    return TB_LITERAL(tb_path_view){path, tb_str_length(path)};
}

/* A directory's path and a name in it, joined; false when it does not fit. */
static bool file_join(const char *directory, const char *name, char *buffer, size_t capacity)
{
    size_t required = 0;

    return tb_path_join(tb_fs_native_style(), file_view(directory), file_view(name), buffer,
                        capacity, &required) == TB_PATH_OK;
}

bool file_list_read(file_list *list, const char *path, const char **reason)
{
    tb_directory directory = {0};
    file_list read = {0};
    char name[FILE_PATH_SIZE] = {0};
    char full[FILE_PATH_SIZE] = {0};
    size_t required = 0;
    tb_fs_result result = TB_FS_OK;

    if (tb_str_length(path) >= sizeof(read.path))
    {
        return file_refuse(reason, "That path is too long.");
    }
    result = tb_directory_open(file_view(path), &directory);
    if (result != TB_FS_OK)
    {
        return file_refuse(reason, result == TB_FS_ACCESS ? "That folder may not be read."
                                                          : "There is no such folder.");
    }
    (void)tb_fmt_buffer(read.path, sizeof(read.path), "%s", path);
    for (;;)
    {
        tb_fs_info info = TB_ZERO;

        result = tb_directory_next(&directory, name, sizeof(name), &required);
        if (result == TB_FS_END)
        {
            break;
        }
        if (result == TB_FS_BUFFER_TOO_SMALL)
        {
            /* A name no buffer here holds: read past it, and count it. */
            char *const long_name = (char *)tb_malloc(required);
            (void)tb_directory_next(&directory, long_name, required, &required);
            tb_free(long_name);
            read.skipped++;
            continue;
        }
        if (result != TB_FS_OK)
        {
            /* A name that is not Unicode is passed over; anything else ends
             * the reading with what was read. */
            if (result == TB_FS_INVALID)
            {
                read.skipped++;
                continue;
            }
            break;
        }
        if (tb_str_length(name) >= FILE_NAME_SIZE || !file_join(path, name, full, sizeof(full)))
        {
            read.skipped++;
            continue;
        }
        file_entry *const entry = file_list_push(&read);
        (void)tb_fmt_buffer(entry->name, sizeof(entry->name), "%s", name);
        if (tb_fs_query(file_view(full), &info) == TB_FS_OK)
        {
            entry->directory = info.kind == TB_FS_DIRECTORY;
            entry->size = entry->directory ? 0 : info.size;
            entry->modified = info.modified_seconds;
        }
    }
    (void)tb_directory_close(&directory);
    if (read.count > 1)
    {
        tb_sort(read.entries, read.count, sizeof(*read.entries), file_compare_sort, NULL);
    }
    file_list_free(list);
    *list = read;
    return true;
}

void file_list_generate(file_list *list, size_t count, uint64_t seed)
{
    static const char *const stems[] = {"report", "level",  "player", "terrain", "notes",
                                        "music",  "shader", "scene",  "icon",    "build"};
    static const char *const endings[] = {".png", ".c", ".h", ".txt", ".json", ".wav", ".md", ""};
    const size_t stem_count = sizeof(stems) / sizeof(stems[0]);
    const size_t ending_count = sizeof(endings) / sizeof(endings[0]);
    tb_rng rng = {0};

    file_list_free(list);
    tb_rng_seed(&rng, seed);
    for (size_t index = 0; index < count; index++)
    {
        file_entry *const entry = file_list_push(list);
        /* One in sixteen is a folder, the first among them. */
        entry->directory = index % 16 == 0;
        const char *const stem = stems[tb_rng_below(&rng, stem_count)];
        const char *const ending =
            entry->directory ? "" : endings[tb_rng_below(&rng, ending_count)];
        (void)tb_fmt_buffer(entry->name, sizeof(entry->name), "%s_%05zu%s", stem, index, ending);
        entry->size = entry->directory ? 0 : tb_rng_below(&rng, 64u * 1024u * 1024u);
        /* Some time in the five years from the first of 2022. */
        entry->modified = 1640995200 + (int64_t)tb_rng_below(&rng, 5u * 365u * FILE_SECONDS_A_DAY);
    }
    if (list->count > 1)
    {
        tb_sort(list->entries, list->count, sizeof(*list->entries), file_compare_sort, NULL);
    }
}

/* ---------------------------------------------------------------------------
 * What an entry says of itself.
 * ------------------------------------------------------------------------- */

const char *file_entry_kind(const file_entry *entry)
{
    static const struct
    {
        const char *ending;
        const char *kind;
    } kinds[] = {{".png", "Image"}, {".bmp", "Image"}, {".jpg", "Image"}, {".c", "Source"},
                 {".h", "Source"},  {".rb", "Source"}, {".txt", "Text"},  {".md", "Text"},
                 {".json", "Data"}, {".csv", "Data"},  {".wav", "Sound"}};

    if (entry->directory)
    {
        return "Folder";
    }
    for (size_t index = 0; index < sizeof(kinds) / sizeof(kinds[0]); index++)
    {
        if (tb_str_ends_with(entry->name, kinds[index].ending))
        {
            return kinds[index].kind;
        }
    }
    return "File";
}

void file_size_text(uint64_t size, char *buffer, size_t capacity)
{
    static const char *const units[] = {"KB", "MB", "GB", "TB"};
    double scaled = (double)size;
    size_t unit = 0;

    if (size < 1024)
    {
        (void)tb_fmt_buffer(buffer, capacity, "%u bytes", (unsigned)size);
        return;
    }
    scaled /= 1024.0;
    while (scaled >= 1024.0 && unit + 1 < sizeof(units) / sizeof(units[0]))
    {
        scaled /= 1024.0;
        unit++;
    }
    (void)tb_fmt_buffer(buffer, capacity, "%.1f %s", scaled, units[unit]);
}

void file_time_text(int64_t seconds, char *buffer, size_t capacity)
{
    /* Days since 1970 to a year, a month and a day of the Gregorian
     * calendar, by counting from the first of March of year 0: eras of 400
     * years, whose days never vary. */
    const int64_t whole_days = seconds >= 0
                                   ? seconds / FILE_SECONDS_A_DAY
                                   : -((-seconds + FILE_SECONDS_A_DAY - 1) / FILE_SECONDS_A_DAY);
    const int64_t of_day = seconds - whole_days * FILE_SECONDS_A_DAY;
    const int64_t shifted = whole_days + 719468;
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

    (void)tb_fmt_buffer(buffer, capacity, "%04d-%02d-%02d %02d:%02d", (int)year, (int)month,
                        (int)day, (int)(of_day / 3600), (int)(of_day % 3600 / 60));
}

tb_text file_list_cell(const file_list *list, size_t row, file_column column, char *buffer,
                       size_t capacity)
{
    if (row >= list->count || capacity == 0)
    {
        return tb_text_make("", 0);
    }
    const file_entry *const entry = &list->entries[row];
    switch (column)
    {
    case FILE_COLUMN_NAME:
        return tb_text_from_cstr(entry->name);
    case FILE_COLUMN_SIZE:
        if (entry->directory)
        {
            return tb_text_make("", 0);
        }
        file_size_text(entry->size, buffer, capacity);
        break;
    case FILE_COLUMN_MODIFIED:
        file_time_text(entry->modified, buffer, capacity);
        break;
    case FILE_COLUMN_KIND:
        return tb_text_from_cstr(file_entry_kind(entry));
    case FILE_COLUMN_COUNT:
        return tb_text_make("", 0);
    }
    return tb_text_from_cstr(buffer);
}

/* ---------------------------------------------------------------------------
 * Paths, renaming and moving.
 * ------------------------------------------------------------------------- */

bool file_list_path_of(const file_list *list, size_t row, char *buffer, size_t capacity)
{
    if (row >= list->count || list->path[0] == '\0')
    {
        return false;
    }
    return file_join(list->path, list->entries[row].name, buffer, capacity);
}

bool file_list_parent(const file_list *list, char *buffer, size_t capacity)
{
    size_t required = 0;

    if (list->path[0] == '\0' || tb_path_parent(tb_fs_native_style(), file_view(list->path), buffer,
                                                capacity, &required) != TB_PATH_OK)
    {
        return false;
    }
    /* The top of a disk is its own parent: there is nowhere to go. */
    return buffer[0] != '\0' && !tb_str_equal(buffer, list->path);
}

static void file_list_remove(file_list *list, size_t row)
{
    memmove(&list->entries[row], &list->entries[row + 1],
            (list->count - row - 1) * sizeof(*list->entries));
    list->count--;
}

bool file_list_rename(file_list *list, size_t row, tb_text name, const char **reason)
{
    char wanted[FILE_NAME_SIZE] = {0};
    char from[FILE_PATH_SIZE] = {0};
    char to[FILE_PATH_SIZE] = {0};

    if (row >= list->count)
    {
        return file_refuse(reason, "There is no such entry.");
    }
    if (name.length == 0)
    {
        return file_refuse(reason, "A name cannot be empty.");
    }
    if (name.length >= sizeof(wanted))
    {
        return file_refuse(reason, "That name is too long.");
    }
    for (size_t at = 0; at < name.length; at++)
    {
        if (name.bytes[at] == '/' || name.bytes[at] == '\\' || name.bytes[at] == ':' ||
            (unsigned char)name.bytes[at] < ' ')
        {
            return file_refuse(reason, "A name has no slash, colon or line break.");
        }
    }
    memcpy(wanted, name.bytes, name.length);
    if (tb_str_equal(wanted, ".") || tb_str_equal(wanted, ".."))
    {
        return file_refuse(reason, "That name means a folder already.");
    }
    if (tb_str_equal(wanted, list->entries[row].name))
    {
        return true;
    }
    for (size_t index = 0; index < list->count; index++)
    {
        if (index != row && tb_str_equal(list->entries[index].name, wanted))
        {
            return file_refuse(reason, "Another entry has that name.");
        }
    }
    if (list->path[0] != '\0')
    {
        if (!file_join(list->path, list->entries[row].name, from, sizeof(from)) ||
            !file_join(list->path, wanted, to, sizeof(to)))
        {
            return file_refuse(reason, "That path is too long.");
        }
        if (tb_fs_rename(file_view(from), file_view(to)) != TB_FS_OK)
        {
            return file_refuse(reason, "The disk refused that name.");
        }
    }
    memcpy(list->entries[row].name, wanted, sizeof(wanted));
    return true;
}

bool file_list_move(file_list *list, size_t row, size_t into, const char **reason)
{
    char from[FILE_PATH_SIZE] = {0};
    char folder[FILE_PATH_SIZE] = {0};
    char to[FILE_PATH_SIZE] = {0};

    if (row >= list->count || into >= list->count)
    {
        return file_refuse(reason, "There is no such entry.");
    }
    if (row == into)
    {
        return file_refuse(reason, "A folder is not moved into itself.");
    }
    if (!list->entries[into].directory)
    {
        return file_refuse(reason, "Only a folder takes what is dropped on it.");
    }
    if (list->path[0] != '\0')
    {
        if (!file_join(list->path, list->entries[row].name, from, sizeof(from)) ||
            !file_join(list->path, list->entries[into].name, folder, sizeof(folder)) ||
            !file_join(folder, list->entries[row].name, to, sizeof(to)))
        {
            return file_refuse(reason, "That path is too long.");
        }
        if (tb_fs_rename(file_view(from), file_view(to)) != TB_FS_OK)
        {
            return file_refuse(reason, "The disk refused the move.");
        }
    }
    file_list_remove(list, row);
    return true;
}
