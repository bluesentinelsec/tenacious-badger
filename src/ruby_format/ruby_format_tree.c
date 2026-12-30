/* The Ruby formatter over a project's tree (badger/ruby_format.h,
 * tb_ruby_format_tree()), as go/format and gofmt -l, -d and -w are over
 * Go's: the Ruby files a project holds, each formatted, and written back. */
#include "badger/ruby_format.h"

#include "badger/array.h"
#include "badger/assert.h"
#include "badger/file.h"
#include "badger/fmt.h"
#include "badger/fs.h"
#include "badger/memory.h"
#include "badger/path.h"
#include "badger/sort.h"
#include "badger/str.h"

#include <stdbool.h>
#include <stddef.h>
#include <string.h>

/* The largest file the tree reads: past the parser's 65535 lines anyway. */
#define TB_RF_TREE_MAX_FILE_BYTES ((size_t)64 * 1024 * 1024)

/* The directory at a project's root that holds its builds and packages
 * (decisions 0010 and 0011). */
#define TB_RF_TREE_OUTPUT_DIRECTORY "out"

struct tb_ruby_format_report
{
    tb_array *files;   /* tb_ruby_format_file */
    tb_array *outputs; /* tb_ruby_format_output *, owned */
    tb_array *strings; /* char *, owned: paths and diffs */
};

typedef struct tb_rf_walk
{
    const char *root;
    const tb_ruby_format_tree_options *options;
    tb_array *paths; /* char *: relative paths, owned */
} tb_rf_walk;

static bool tb_rf_ends_with(const char *text, const char *suffix)
{
    size_t length = tb_str_length(text);
    size_t suffix_length = tb_str_length(suffix);
    return length >= suffix_length &&
           memcmp(text + length - suffix_length, suffix, suffix_length) == 0;
}

bool tb_ruby_format_selects(const char *path)
{
    TB_ASSERT(path != NULL);
    size_t begin = 0;
    size_t length = tb_str_length(path);
    for (size_t at = 0; at <= length; at++)
    {
        if (at < length && path[at] != '/' && path[at] != '\\')
        {
            continue;
        }
        /* A hidden file or directory, .git or .badger, is not the project's code. */
        if (at > begin && path[begin] == '.')
        {
            return false;
        }
        bool first = begin == 0;
        bool directory = at < length;
        /* A directory whose name begins with _ is set aside, as badger
         * test and Go's tools set it aside. */
        if (directory && at > begin && path[begin] == '_')
        {
            return false;
        }
        if (first && directory && at - begin == tb_str_length(TB_RF_TREE_OUTPUT_DIRECTORY) &&
            memcmp(path + begin, TB_RF_TREE_OUTPUT_DIRECTORY, at - begin) == 0)
        {
            return false;
        }
        begin = at + 1;
    }
    return tb_rf_ends_with(path, ".rb");
}

static bool tb_rf_excluded(const tb_rf_walk *walk, const char *relative)
{
    if (walk->options == NULL)
    {
        return false;
    }
    for (size_t index = 0; index < walk->options->exclude_count; index++)
    {
        const char *excluded = walk->options->exclude[index];
        size_t length = tb_str_length(excluded);
        while (length > 0 && excluded[length - 1] == '/')
        {
            length--;
        }
        bool inside = tb_str_length(relative) >= length &&
                      memcmp(relative, excluded, length) == 0 &&
                      (relative[length] == '\0' || relative[length] == '/');
        if (length > 0 && inside)
        {
            return true;
        }
    }
    return false;
}

static char *tb_rf_join(const char *first, const char *second)
{
    tb_path_view left = {first, tb_str_length(first)};
    tb_path_view right = {second, tb_str_length(second)};
    tb_path_result result = TB_PATH_OK;
    char *joined = tb_path_join_new(NULL, tb_fs_native_style(), left, right, &result);
    return result == TB_PATH_OK ? joined : NULL;
}

/* Collects the Ruby files under a directory, relative to the root. */
static tb_fs_result tb_rf_walk_directory(tb_rf_walk *walk, const char *relative)
{
    char *full =
        relative[0] == '\0' ? tb_str_dup(NULL, walk->root) : tb_rf_join(walk->root, relative);
    if (full == NULL)
    {
        return TB_FS_INVALID;
    }
    tb_directory directory = {0};
    tb_path_view view = {full, tb_str_length(full)};
    tb_fs_result result = tb_directory_open(view, &directory);
    tb_array *names = TB_ARRAY_CREATE(NULL, char *);
    char name[1024] = {0};
    while (result == TB_FS_OK)
    {
        size_t required = 0;
        result = tb_directory_next(&directory, name, sizeof(name), &required);
        if (result == TB_FS_OK)
        {
            char *copy = tb_str_dup(NULL, name);
            tb_array_push(names, &copy);
        }
        else if (result == TB_FS_INVALID || result == TB_FS_BUFFER_TOO_SMALL)
        {
            /* A name that is not UTF-8, or longer than any Ruby file's the
             * project would hold: it cannot be one the format applies to. */
            if (result == TB_FS_BUFFER_TOO_SMALL)
            {
                char *skipped = (char *)tb_malloc(required);
                (void)tb_directory_next(&directory, skipped, required, &required);
                tb_free(skipped);
            }
            result = TB_FS_OK;
        }
    }
    (void)tb_directory_close(&directory);
    if (result == TB_FS_END)
    {
        result = TB_FS_OK;
    }
    size_t count = tb_array_length(names);
    for (size_t index = 0; index < count && result == TB_FS_OK; index++)
    {
        const char *entry = *TB_ARRAY_AT(names, char *, index);
        char *child = relative[0] == '\0' ? tb_str_dup(NULL, entry)
                                          : tb_fmt_string(NULL, "%s/%s", relative, entry);
        char *child_full = tb_rf_join(full, entry);
        tb_fs_info info = TB_ZERO;
        tb_path_view child_view = {child_full, child_full == NULL ? 0 : tb_str_length(child_full)};
        bool hidden = entry[0] == '.';
        bool output = relative[0] == '\0' && tb_str_equal(entry, TB_RF_TREE_OUTPUT_DIRECTORY);
        if (child_full == NULL || hidden || tb_rf_excluded(walk, child))
        {
            tb_str_free(NULL, child);
        }
        else if (tb_fs_query(child_view, &info) != TB_FS_OK)
        {
            /* Gone since it was listed: not a file to format. */
            tb_str_free(NULL, child);
        }
        else if (info.kind == TB_FS_DIRECTORY && !output)
        {
            result = tb_rf_walk_directory(walk, child);
            tb_str_free(NULL, child);
        }
        else if (info.kind == TB_FS_REGULAR && tb_ruby_format_selects(child))
        {
            tb_array_push(walk->paths, &child);
        }
        else
        {
            tb_str_free(NULL, child);
        }
        tb_str_free(NULL, child_full);
    }
    for (size_t index = 0; index < count; index++)
    {
        tb_str_free(NULL, *TB_ARRAY_AT(names, char *, index));
    }
    tb_array_destroy(names);
    tb_str_free(NULL, full);
    return result;
}

static int tb_rf_compare_paths(const void *left, const void *right, void *context)
{
    (void)context;
    return tb_str_compare(*(char *const *)left, *(char *const *)right);
}

static const char *tb_rf_report_keep(tb_ruby_format_report *report, char *owned)
{
    tb_array_push(report->strings, &owned);
    return owned;
}

/* Formats one file, whose full path is full, into the report as path. */
static void tb_rf_format_file(tb_ruby_format_report *report, const char *full, const char *path,
                              bool write)
{
    tb_ruby_format_file file = {0};
    file.path = tb_rf_report_keep(report, tb_str_dup(NULL, path));
    file.diff = "";
    tb_fs_buffer buffer = {0};
    tb_path_view view = {full, tb_str_length(full)};
    file.io = tb_fs_read_file(view, NULL, TB_RF_TREE_MAX_FILE_BYTES, &buffer);
    if (file.io != TB_FS_OK)
    {
        file.result = TB_RUBY_FORMAT_INVALID;
        tb_array_push(report->files, &file);
        return;
    }
    tb_ruby_format_output *output = NULL;
    const char *source = (const char *)buffer.data;
    file.result = tb_ruby_format_source(path, source, buffer.length, &output);
    tb_array_push(report->outputs, &output);
    file.output = output;
    file.changed = tb_ruby_format_changed(output);
    if (file.changed)
    {
        size_t length = 0;
        const char *text = tb_ruby_format_text(output, &length);
        size_t diff_length = 0;
        char *diff = tb_ruby_format_diff(path, source, buffer.length, text, length, &diff_length);
        file.diff = tb_rf_report_keep(report, diff);
        file.diff_length = diff_length;
        if (write)
        {
            file.io = tb_fs_replace_file(view, text, length);
            file.written = file.io == TB_FS_OK;
        }
    }
    tb_fs_buffer_free(&buffer);
    tb_array_push(report->files, &file);
}

tb_fs_result tb_ruby_format_tree(const char *root, const tb_ruby_format_tree_options *options,
                                 tb_ruby_format_report **report)
{
    TB_ASSERT(root != NULL);
    TB_ASSERT(report != NULL);
    tb_ruby_format_report *made = TB_NEW(tb_ruby_format_report);
    made->files = TB_ARRAY_CREATE(NULL, tb_ruby_format_file);
    made->outputs = TB_ARRAY_CREATE(NULL, tb_ruby_format_output *);
    made->strings = TB_ARRAY_CREATE(NULL, char *);
    *report = made;
    bool write = options != NULL && options->write;

    tb_fs_info info = TB_ZERO;
    tb_path_view view = {root, tb_str_length(root)};
    tb_fs_result result = tb_fs_query(view, &info);
    if (result != TB_FS_OK)
    {
        return result;
    }
    if (info.kind != TB_FS_DIRECTORY)
    {
        /* One file, named as given, formatted whatever its name. */
        if (info.kind != TB_FS_REGULAR)
        {
            return TB_FS_INVALID;
        }
        tb_rf_format_file(made, root, root, write);
        return TB_FS_OK;
    }
    tb_rf_walk walk = {0};
    walk.root = root;
    walk.options = options;
    walk.paths = TB_ARRAY_CREATE(NULL, char *);
    result = tb_rf_walk_directory(&walk, "");
    size_t count = tb_array_length(walk.paths);
    char **paths = TB_ARRAY_DATA(walk.paths, char *);
    if (count > 1)
    {
        tb_sort(paths, count, sizeof(char *), tb_rf_compare_paths, NULL);
    }
    for (size_t index = 0; index < count && result == TB_FS_OK; index++)
    {
        char *full = tb_rf_join(root, paths[index]);
        if (full == NULL)
        {
            result = TB_FS_INVALID;
            break;
        }
        tb_rf_format_file(made, full, paths[index], write);
        tb_str_free(NULL, full);
    }
    for (size_t index = 0; index < count; index++)
    {
        tb_str_free(NULL, paths[index]);
    }
    tb_array_destroy(walk.paths);
    return result;
}

size_t tb_ruby_format_report_count(const tb_ruby_format_report *report)
{
    TB_ASSERT(report != NULL);
    return tb_array_length(report->files);
}

const tb_ruby_format_file *tb_ruby_format_report_file(const tb_ruby_format_report *report,
                                                      size_t index)
{
    TB_ASSERT(report != NULL);
    TB_ASSERT(index < tb_array_length(report->files));
    return TB_ARRAY_AT(report->files, tb_ruby_format_file, index);
}

void tb_ruby_format_report_destroy(tb_ruby_format_report *report)
{
    if (report == NULL)
    {
        return;
    }
    size_t outputs = tb_array_length(report->outputs);
    for (size_t index = 0; index < outputs; index++)
    {
        tb_ruby_format_destroy(*TB_ARRAY_AT(report->outputs, tb_ruby_format_output *, index));
    }
    size_t strings = tb_array_length(report->strings);
    for (size_t index = 0; index < strings; index++)
    {
        tb_free(*TB_ARRAY_AT(report->strings, char *, index));
    }
    tb_array_destroy(report->outputs);
    tb_array_destroy(report->strings);
    tb_array_destroy(report->files);
    tb_free(report);
}
