/* Files packed into one package (badger/pack.h), for badger-pack, which a program is built
 * with, and for `badger pack`. */
#include "build_internal.h"

#include "badger/array.h"
#include "badger/assert.h"
#include "badger/file.h"
#include "badger/fmt.h"
#include "badger/fs.h"
#include "badger/memory.h"
#include "badger/pack.h"
#include "badger/path.h"
#include "badger/sort.h"
#include "badger/str.h"

#include <stdbool.h>
#include <stddef.h>
#include <string.h>

/* Bytes of one file, at most: it is read whole. */
#define TB_PACK_MOST_FILE ((size_t)1 << 31)
#define TB_PACK_LEVEL 9

/* What is compressed already: deflating it again saves next to nothing, and costs each load
 * an inflation. */
static const char *const tb_pack_compressed[] = {".png", ".jpg", ".jpeg", ".zip", ".gz", ".bpk"};

/* A file to pack; both texts are the list's own. */
typedef struct tb_pack_file
{
    char *name; /* in the package */
    char *path; /* on disk */
} tb_pack_file;

static bool tb_pack_fail(tb_pack_report *report, const char *what, const char *why)
{
    (void)tb_fmt_buffer(report->problem, sizeof(report->problem), "%s: %s", what, why);
    return false;
}

/* A file, or everything in a directory. */
static bool tb_pack_collect(tb_array *files, const tb_pack_entry *entry, tb_pack_report *report)
{
    tb_fs_info info = TB_ZERO;
    tb_build_strings names = {0};
    size_t links = 0;
    const tb_fs_result found =
        tb_fs_query(TB_LITERAL(tb_path_view){entry->path, tb_str_length(entry->path)}, &info);

    if (found != TB_FS_OK)
    {
        return tb_pack_fail(report, entry->path, tb_fs_result_name(found));
    }
    if (info.kind == TB_FS_REGULAR)
    {
        const tb_pack_file file = {.name = tb_str_dup(NULL, entry->name),
                                   .path = tb_str_dup(NULL, entry->path)};
        (void)tb_array_push(files, &file);
        return true;
    }
    if (info.kind != TB_FS_DIRECTORY)
    {
        return tb_pack_fail(report, entry->path, "neither a file nor a directory");
    }
    const bool listed = tb_build_list_files(entry->path, NULL, &names, &links);
    for (size_t index = 0; listed && index < names.count; index++)
    {
        const char *const inside = names.items[index];
        const tb_pack_file file = {.name = entry->name[0] == '\0'
                                               ? tb_str_dup(NULL, inside)
                                               : tb_fmt_string(NULL, "%s/%s", entry->name, inside),
                                   .path = tb_build_join(entry->path, inside)};
        (void)tb_array_push(files, &file);
    }
    report->left_out += links;
    tb_build_strings_release(&names);
    return listed || tb_pack_fail(report, entry->path, "its files could not be listed");
}

static int tb_pack_compare(const void *left, const void *right, void *context)
{
    (void)context;
    return tb_str_compare(((const tb_pack_file *)left)->name, ((const tb_pack_file *)right)->name);
}

static void tb_pack_release(tb_array *files)
{
    for (size_t index = 0; index < tb_array_length(files); index++)
    {
        tb_pack_file *const file = (tb_pack_file *)tb_array_at(files, index);
        tb_str_free(NULL, file->name);
        tb_str_free(NULL, file->path);
    }
    tb_array_destroy(files);
}

static int tb_pack_level(const char *name)
{
    for (size_t index = 0; index < sizeof(tb_pack_compressed) / sizeof(char *); index++)
    {
        if (tb_str_ends_with(name, tb_pack_compressed[index]))
        {
            return 0;
        }
    }
    return TB_PACK_LEVEL;
}

static bool tb_pack_add(tb_package_writer *writer, const tb_pack_file *file, tb_pack_report *report)
{
    tb_fs_buffer bytes = {0};
    const tb_fs_result read =
        tb_fs_read_file(TB_LITERAL(tb_path_view){file->path, tb_str_length(file->path)}, NULL,
                        TB_PACK_MOST_FILE, &bytes);

    if (read != TB_FS_OK)
    {
        return tb_pack_fail(report, file->path, tb_fs_result_name(read));
    }
    const tb_package_result added =
        tb_package_add(writer, file->name, tb_str_length(file->name), bytes.data, bytes.length,
                       tb_pack_level(file->name));
    report->files += 1;
    report->file_size += bytes.length;
    tb_fs_buffer_free(&bytes);
    return added == TB_PACKAGE_OK ||
           tb_pack_fail(report, file->name, tb_package_result_name(added));
}

bool tb_pack_write(const tb_pack_options *options, tb_stream *sink, tb_pack_report *report)
{
    tb_array *files = NULL;
    tb_package_writer *writer = NULL;
    tb_package_result result = TB_PACKAGE_OK;
    bool good = true;

    TB_ASSERT(options != NULL && sink != NULL && report != NULL);
    TB_ASSERT(options->entries != NULL || options->entry_count == 0);
    *report = TB_LITERAL(tb_pack_report){0};
    files = TB_ARRAY_CREATE(NULL, tb_pack_file);
    for (size_t index = 0; good && index < options->entry_count; index++)
    {
        good = tb_pack_collect(files, &options->entries[index], report);
    }
    if (good && options->entry_count > 0 && tb_array_length(files) == 0)
    {
        good = tb_pack_fail(report, "nothing to pack", "no file was found");
    }
    if (!good)
    {
        goto done;
    }
    tb_sort(tb_array_data(files), tb_array_length(files), sizeof(tb_pack_file), tb_pack_compare,
            NULL);
    result = tb_package_writer_create(sink, options->key, NULL, &writer);
    for (size_t index = 0; good && result == TB_PACKAGE_OK && index < tb_array_length(files);
         index++)
    {
        good = tb_pack_add(writer, (const tb_pack_file *)tb_array_at(files, index), report);
    }
    if (good && result == TB_PACKAGE_OK)
    {
        result = tb_package_writer_finish(writer);
    }
    if (good && result != TB_PACKAGE_OK)
    {
        good = tb_pack_fail(report, "the package", tb_package_result_name(result));
    }
    (void)tb_stream_tell(sink, &report->size);
done:
    tb_package_writer_destroy(writer);
    tb_pack_release(files);
    return good;
}

bool tb_pack_write_file(const tb_pack_options *options, const char *path, tb_pack_report *report)
{
    tb_stream package = {0};
    bool good = true;

    TB_ASSERT(options != NULL && path != NULL && report != NULL);
    *report = TB_LITERAL(tb_pack_report){0};
    for (size_t index = 0; index < options->entry_count; index++)
    {
        if (tb_build_is_within(path, options->entries[index].path))
        {
            return tb_pack_fail(report, path,
                                "it lies in what it would pack: write it somewhere else");
        }
    }
    /* Beside its place until it is whole, so that a failure leaves what was there. */
    char *const part = tb_fmt_string(NULL, "%s.part", path);
    const tb_path_view from = {part, tb_str_length(part)};
    tb_fs_result written = tb_stream_open_file(
        from, TB_FILE_WRITE | TB_FILE_CREATE | TB_FILE_TRUNCATE, NULL, &package);
    if (written != TB_FS_OK)
    {
        good = tb_pack_fail(report, path, tb_fs_result_name(written));
        goto done;
    }
    good = tb_pack_write(options, &package, report);
    if (tb_stream_close(&package) != TB_STREAM_OK && good)
    {
        good = tb_pack_fail(report, path, "it could not be written");
    }
    if (good)
    {
        written = tb_fs_rename(from, TB_LITERAL(tb_path_view){path, tb_str_length(path)});
        good = written == TB_FS_OK || tb_pack_fail(report, path, tb_fs_result_name(written));
    }
    if (!good)
    {
        (void)tb_fs_remove(from);
    }
done:
    tb_str_free(NULL, part);
    return good;
}

/* ---------------------------------------------------------------------------
 * `badger pack`.
 * ------------------------------------------------------------------------- */

/* A path as it is given, from the directory unless it is absolute, without `.` and `..`.
 * The caller frees; NULL for one that is no path. */
static char *tb_pack_resolve(const char *directory, const char *path)
{
    tb_path_result result = TB_PATH_OK;
    char *const joined =
        tb_build_is_absolute(path) ? tb_str_dup(NULL, path) : tb_build_join(directory, path);
    char *const resolved =
        tb_path_normalize_new(NULL, tb_fs_native_style(),
                              TB_LITERAL(tb_path_view){joined, tb_str_length(joined)}, &result);
    tb_str_free(NULL, joined);
    return resolved;
}

/* The name of a path that was given without one: its own from the directory, and its last
 * part where it is not beneath it. The caller frees. */
static char *tb_pack_name(const char *directory, const char *resolved)
{
    const size_t length = tb_str_length(directory);
    if (!tb_build_is_within(resolved, directory) || tb_str_length(resolved) <= length + 1)
    {
        return tb_str_dup(NULL, tb_build_leaf(resolved));
    }
    return tb_str_map(NULL, resolved + length + 1, "\\", "/");
}

/* What an entry names, `NAME=PATH` or a path. Both are the lists' to release. */
static void tb_pack_read_entry(const char *directory, const char *text, tb_build_strings *names,
                               tb_build_strings *paths)
{
    const size_t equals = tb_str_find_char(text, 0, TB_STR_END, '=');
    const char *const path = equals == TB_STR_NOT_FOUND ? text : text + equals + 1;
    char *resolved = tb_pack_resolve(directory, path);
    if (resolved == NULL)
    {
        resolved = tb_str_dup(NULL, path);
    }
    tb_build_strings_push_owned(names, equals == TB_STR_NOT_FOUND
                                           ? tb_pack_name(directory, resolved)
                                           : tb_str_sub(NULL, text, 0, equals));
    tb_build_strings_push_owned(paths, resolved);
}

/* Packs, and says what came of it. False, said. */
static bool tb_pack_session(tb_build_session *session, const tb_project_pack_options *options)
{
    tb_build_strings names = {0};
    tb_build_strings paths = {0};
    tb_pack_report report = {0};
    char *const output = tb_pack_resolve(session->directory, options->output);
    tb_pack_entry *const entries =
        (tb_pack_entry *)tb_calloc(options->entry_count, sizeof(tb_pack_entry));

    for (size_t index = 0; index < options->entry_count; index++)
    {
        tb_pack_read_entry(session->directory, options->entries[index], &names, &paths);
        entries[index] = TB_LITERAL(tb_pack_entry){names.items[index], paths.items[index]};
    }
    const tb_pack_options pack = {.entries = entries,
                                  .entry_count = options->entry_count,
                                  .key = session->obfuscate ? session->key : NULL};
    const bool good =
        tb_pack_write_file(&pack, output != NULL ? output : options->output, &report);
    if (!good)
    {
        tb_build_error(session, "badger pack: error: %s [pack]\n", report.problem);
    }
    if (report.left_out > 0)
    {
        tb_build_error(session, "badger pack: warning: %zu links were left out [links]\n",
                       report.left_out);
    }
    if (good)
    {
        tb_build_say(session, "Packed %zu files, %llu bytes, into %llu%s\n", report.files,
                     (unsigned long long)report.file_size, (unsigned long long)report.size,
                     session->obfuscate ? ", obfuscated" : "");
    }
    tb_free(entries);
    tb_str_free(NULL, output);
    tb_build_strings_release(&paths);
    tb_build_strings_release(&names);
    return good;
}

int tb_project_pack(const tb_project_pack_options *options)
{
    tb_build_session session = TB_ZERO;

    TB_ASSERT(options != NULL && options->directory != NULL && options->output != NULL);
    TB_ASSERT(options->entries != NULL && options->entry_count > 0);
    const tb_build_options build = {.directory = options->directory,
                                    .files = options->files,
                                    .console = options->console,
                                    .color = options->color};
    tb_build_session_begin(&session, &build);
    int code = tb_build_resolve_key(&session);
    if (code == TB_BUILD_EXIT_SUCCESS && !tb_pack_session(&session, options))
    {
        code = TB_BUILD_EXIT_FAILURE;
    }
    tb_build_session_release(&session);
    return code;
}
