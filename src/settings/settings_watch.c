/* A settings file that is followed: its directory is watched, and the file
 * is loaded again when it has changed.
 *
 * The watcher reports the paths of a directory that have settled. Whether
 * one of them is the settings file is not asked of its name alone: a system
 * may report a file under another spelling than the caller's, by the case
 * the disk keeps or by a short name, and an editor may save by renaming
 * another file over it. So any settled change is a reason to look at the
 * file itself, and it is loaded again when its name was reported, or when
 * its size or its time of writing is not what it was when it was last
 * looked at.
 *
 * What was read is applied only if the file was left alone meanwhile. One
 * that changed as it was read may be half written, or empty before its
 * first byte: its change has yet to settle, and it is read again then. */
#include "settings_internal.h"

#include "badger/assert.h"
#include "badger/fs.h"
#include "badger/memory.h"
#include "badger/str.h"

#include <string.h>

/* What a file looked like when it was last looked at. */
typedef struct tb_settings_stamp
{
    bool exists;
    uint64_t size;
    int64_t modified_seconds;
    uint32_t modified_nanoseconds;
} tb_settings_stamp;

struct tb_settings_watch
{
    tb_settings *settings;
    tb_setting_layer layer;
    tb_watcher *watcher;
    /* The file's path as it was given, and its last name. Owned. */
    char *path;
    size_t path_length;
    char *name;
    tb_settings_stamp stamp;
    /* Of the changes that have settled and are not answered yet: whether
     * there is any, and whether one of them named the file. */
    bool has_settled;
    bool is_named;
    bool unknown_is_fault;
    tb_settings_reload_function *on_reload;
    void *context;
    tb_fs_retry_options retry;
    /* Why the directory is no longer watched, or TB_WATCH_OK while it is. */
    tb_watch_result ended;
};

static tb_path_view tb_settings_watch_path(const tb_settings_watch *watch)
{
    return TB_LITERAL(tb_path_view){watch->path, watch->path_length};
}

static tb_settings_stamp tb_settings_watch_look(const tb_settings_watch *watch)
{
    tb_settings_stamp stamp = {0};
    tb_fs_info info = TB_ZERO;

    if (tb_fs_query(tb_settings_watch_path(watch), &info) == TB_FS_OK)
    {
        stamp.exists = true;
        stamp.size = info.size;
        stamp.modified_seconds = info.modified_seconds;
        stamp.modified_nanoseconds = info.modified_nanoseconds;
    }
    return stamp;
}

static bool tb_settings_stamp_equal(const tb_settings_stamp *left, const tb_settings_stamp *right)
{
    return left->exists == right->exists && left->size == right->size &&
           left->modified_seconds == right->modified_seconds &&
           left->modified_nanoseconds == right->modified_nanoseconds;
}

tb_watch_result tb_settings_watch_file(tb_settings *settings, tb_setting_layer layer,
                                       tb_path_view path, const tb_settings_watch_options *options,
                                       tb_settings_watch **watch)
{
    static const char here[] = ".";
    tb_settings_watch_options chosen = {0};
    tb_watcher_options watcher_options = {0};
    tb_path_parts parts = TB_ZERO;
    tb_path_view directory = {here, sizeof(here) - 1};
    tb_watcher *watcher = NULL;
    tb_watch_result result = TB_WATCH_OK;

    TB_ASSERT(settings != NULL);
    TB_ASSERT(watch != NULL);
    TB_ASSERT_MSG(layer > TB_SETTING_LAYER_BUILT_IN && layer < TB_SETTING_LAYER_COUNT,
                  "the layer is one a value may be set at");
    *watch = NULL;
    if (options != NULL)
    {
        chosen = *options;
    }
    if (path.length == 0 || memchr(path.data, '\0', path.length) != NULL ||
        tb_path_parse(tb_fs_native_style(), path, &parts) != TB_PATH_OK || parts.name.length == 0)
    {
        return TB_WATCH_INVALID;
    }
    /* Everything before the name, its separator included, is a directory
     * the system opens as it is; a name alone is in the working directory. */
    if (parts.name.data != path.data)
    {
        directory = TB_LITERAL(tb_path_view){path.data, (size_t)(parts.name.data - path.data)};
    }
    watcher_options.quiet_nanoseconds = chosen.quiet_nanoseconds;
    watcher_options.clock = chosen.clock;
    watcher_options.clock_context = chosen.clock_context;
    result = tb_watcher_open(directory, &watcher_options, &watcher);
    if (result != TB_WATCH_OK)
    {
        return result;
    }
    *watch = (tb_settings_watch *)tb_calloc(1, sizeof(**watch));
    (*watch)->settings = settings;
    (*watch)->layer = layer;
    (*watch)->watcher = watcher;
    (*watch)->path = (char *)tb_malloc(path.length + 1);
    memcpy((*watch)->path, path.data, path.length);
    (*watch)->path[path.length] = '\0';
    (*watch)->path_length = path.length;
    (*watch)->name = (char *)tb_malloc(parts.name.length + 1);
    memcpy((*watch)->name, parts.name.data, parts.name.length);
    (*watch)->name[parts.name.length] = '\0';
    (*watch)->unknown_is_fault = chosen.unknown_is_fault;
    (*watch)->on_reload = chosen.on_reload;
    (*watch)->context = chosen.context;
    (*watch)->retry = chosen.retry;
    (*watch)->stamp = tb_settings_watch_look(*watch);
    return TB_WATCH_OK;
}

/* Takes every change that has settled: one look at the file answers for all
 * of them. */
static void tb_settings_watch_take_settled(tb_settings_watch *watch)
{
    tb_watcher_change change = TB_ZERO;
    tb_watch_result result = TB_WATCH_OK;

    for (;;)
    {
        result = tb_watcher_next(watch->watcher, 0, &change);
        if (result != TB_WATCH_OK)
        {
            break;
        }
        watch->has_settled = true;
        if (change.kind != TB_WATCHER_RESCAN && tb_str_equal(change.path.data, watch->name))
        {
            watch->is_named = true;
        }
    }
    if (result != TB_WATCH_TIMEOUT)
    {
        watch->ended = result;
    }
}

/* Whether the file has changed since it looked as `before`. The system may
 * name it as the caller does not, which its size and time of writing tell. */
static bool tb_settings_watch_changed_since(tb_settings_watch *watch,
                                            const tb_settings_stamp *before)
{
    const tb_settings_stamp now = tb_settings_watch_look(watch);

    tb_settings_watch_take_settled(watch);
    return watch->is_named || !tb_settings_stamp_equal(&now, before) ||
           (watch->ended == TB_WATCH_OK && tb_watcher_is_pending(watch->watcher, watch->name));
}

tb_watch_result tb_settings_watch_poll(tb_settings_watch *watch)
{
    tb_settings_stamp stamp = {0};
    tb_fs_buffer buffer = {0};
    tb_fs_result file = TB_FS_OK;
    bool is_named = false;

    TB_ASSERT(watch != NULL);
    if (watch->ended != TB_WATCH_OK)
    {
        return watch->ended;
    }
    tb_settings_watch_take_settled(watch);
    if (!watch->has_settled)
    {
        return watch->ended != TB_WATCH_OK ? watch->ended : TB_WATCH_TIMEOUT;
    }
    is_named = watch->is_named;
    watch->has_settled = false;
    watch->is_named = false;
    stamp = tb_settings_watch_look(watch);
    if (!is_named && tb_settings_stamp_equal(&stamp, &watch->stamp))
    {
        /* Something else in the directory changed. */
        return watch->ended != TB_WATCH_OK ? watch->ended : TB_WATCH_TIMEOUT;
    }
    watch->stamp = stamp;
    /* The file changed, and may still be being replaced: it is tried again
     * for a moment before it is reported unread. */
    file = tb_fs_read_changed_file(tb_settings_watch_path(watch), NULL, TB_SETTINGS_FILE_LIMIT,
                                   &watch->retry, &buffer);
    if (tb_settings_watch_changed_since(watch, &stamp))
    {
        tb_fs_buffer_free(&buffer);
        return TB_WATCH_TIMEOUT;
    }
    (void)tb_settings_reload_read(watch->settings, watch->layer, file, &buffer,
                                  watch->unknown_is_fault, watch->on_reload, watch->context);
    return TB_WATCH_OK;
}

void tb_settings_watch_close(tb_settings_watch *watch)
{
    if (watch == NULL)
    {
        return;
    }
    tb_watcher_close(watch->watcher);
    tb_free(watch->path);
    tb_free(watch->name);
    tb_free(watch);
}
