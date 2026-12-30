/* Dependencies: `badger.lock`, every package of a build pinned to a commit
 * and a checksum, written in one order so that a diff of it is the change. */
#include "dependencies_internal.h"

#include "badger/assert.h"
#include "badger/fatal.h"
#include "badger/json.h"
#include "badger/memory.h"
#include "badger/size.h"
#include "badger/str.h"

#include <string.h>

/* The format a lock names, and the version this engine writes and reads. */
#define TB_DEPENDENCIES_LOCK_FORMAT "badger-lock"
#define TB_DEPENDENCIES_LOCK_VERSION 1

/* A package of a lock: the strings are the lock's own copies. */
typedef struct tb_lock_entry
{
    char *module;
    char *version;
    char *commit;
    char *checksum;
    tb_dependency_kind kind;
    tb_dependency_link link;
} tb_lock_entry;

struct tb_dependency_lock
{
    tb_lock_entry *entries; /* In the order of module paths. */
    tb_dependency_locked *views;
    size_t count;
    size_t capacity;
};

tb_dependency_lock *tb_dependencies_lock_create(void)
{
    return (tb_dependency_lock *)tb_calloc(1, sizeof(tb_dependency_lock));
}

static void tb_lock_entry_release(tb_lock_entry *entry)
{
    tb_str_free(NULL, entry->module);
    tb_str_free(NULL, entry->version);
    tb_str_free(NULL, entry->commit);
    tb_str_free(NULL, entry->checksum);
    *entry = TB_LITERAL(tb_lock_entry){0};
}

void tb_dependencies_lock_destroy(tb_dependency_lock *lock)
{
    if (lock == NULL)
    {
        return;
    }
    for (size_t index = 0; index < lock->count; index++)
    {
        tb_lock_entry_release(&lock->entries[index]);
    }
    tb_free(lock->entries);
    tb_free(lock->views);
    tb_free(lock);
}

/* Where a module is, or would go, in the lock's order. */
static size_t tb_lock_position(const tb_dependency_lock *lock, const char *module, bool *found)
{
    size_t low = 0;
    size_t high = lock->count;

    *found = false;
    while (low < high)
    {
        const size_t middle = low + (high - low) / 2u;
        const int order = tb_str_compare(lock->entries[middle].module, module);
        if (order == 0)
        {
            *found = true;
            return middle;
        }
        if (order < 0)
        {
            low = middle + 1u;
        }
        else
        {
            high = middle;
        }
    }
    return low;
}

/* The views a caller reads, made again from the entries after a change. */
static void tb_lock_refresh_views(tb_dependency_lock *lock)
{
    if (lock->views == NULL)
    {
        /* coverage-off: entries and views always grow together */
        return;
        /* coverage-on */
    }
    for (size_t index = 0; index < lock->count; index++)
    {
        const tb_lock_entry *const entry = &lock->entries[index];
        lock->views[index] =
            TB_LITERAL(tb_dependency_locked){entry->module,   entry->version, entry->commit,
                                             entry->checksum, entry->kind,    entry->link};
    }
}

void tb_dependencies_lock_put(tb_dependency_lock *lock, const tb_dependency_locked *package)
{
    bool found = false;
    size_t position = 0;
    tb_lock_entry entry = {0};

    TB_ASSERT(lock != NULL && package != NULL && package->module != NULL &&
              package->version != NULL && package->commit != NULL && package->checksum != NULL);
    entry.module = tb_str_dup(NULL, package->module);
    entry.version = tb_str_dup(NULL, package->version);
    entry.commit = tb_str_dup(NULL, package->commit);
    entry.checksum = tb_str_dup(NULL, package->checksum);
    entry.kind = package->kind;
    entry.link = package->link;
    position = tb_lock_position(lock, package->module, &found);
    if (found)
    {
        tb_lock_entry_release(&lock->entries[position]);
        lock->entries[position] = entry;
        tb_lock_refresh_views(lock);
        return;
    }
    if (lock->count == lock->capacity)
    {
        size_t capacity = 0;
        if (!tb_size_grow(lock->capacity, lock->count + 1u, sizeof(tb_lock_entry), &capacity))
        {
            /* coverage-off: more packages than memory holds */
            tb_fatal("dependencies: a lock of more packages than memory holds");
            /* coverage-on */
        }
        lock->entries =
            (tb_lock_entry *)tb_realloc_array(lock->entries, capacity, sizeof(tb_lock_entry));
        lock->views = (tb_dependency_locked *)tb_realloc_array(lock->views, capacity,
                                                               sizeof(tb_dependency_locked));
        lock->capacity = capacity;
    }
    memmove(&lock->entries[position + 1u], &lock->entries[position],
            (lock->count - position) * sizeof(tb_lock_entry));
    lock->entries[position] = entry;
    lock->count++;
    tb_lock_refresh_views(lock);
}

bool tb_dependencies_lock_remove(tb_dependency_lock *lock, const char *module)
{
    bool found = false;
    size_t position = 0;

    TB_ASSERT(lock != NULL && module != NULL);
    position = tb_lock_position(lock, module, &found);
    if (!found)
    {
        return false;
    }
    tb_lock_entry_release(&lock->entries[position]);
    memmove(&lock->entries[position], &lock->entries[position + 1u],
            (lock->count - position - 1u) * sizeof(tb_lock_entry));
    lock->count--;
    tb_lock_refresh_views(lock);
    return true;
}

size_t tb_dependencies_lock_count(const tb_dependency_lock *lock)
{
    TB_ASSERT(lock != NULL);
    return lock->count;
}

const tb_dependency_locked *tb_dependencies_lock_at(const tb_dependency_lock *lock, size_t index)
{
    TB_ASSERT(lock != NULL && index < lock->count);
    return &lock->views[index];
}

const tb_dependency_locked *tb_dependencies_lock_find(const tb_dependency_lock *lock,
                                                      const char *module)
{
    bool found = false;
    size_t position = 0;

    TB_ASSERT(lock != NULL && module != NULL);
    position = tb_lock_position(lock, module, &found);
    return found ? &lock->views[position] : NULL;
}

bool tb_dependencies_lock_equal(const tb_dependency_lock *left, const tb_dependency_lock *right)
{
    TB_ASSERT(left != NULL && right != NULL);
    if (left->count != right->count)
    {
        return false;
    }
    for (size_t index = 0; index < left->count; index++)
    {
        const tb_lock_entry *const one = &left->entries[index];
        const tb_lock_entry *const other = &right->entries[index];
        if (!tb_str_equal(one->module, other->module) ||
            !tb_str_equal(one->version, other->version) ||
            !tb_str_equal(one->commit, other->commit) ||
            !tb_str_equal(one->checksum, other->checksum) || one->kind != other->kind ||
            one->link != other->link)
        {
            return false;
        }
    }
    return true;
}

/* -------------------------------------------------------------------------
 * Reading.
 * ------------------------------------------------------------------------- */

/* The line of a byte of text, from 1, for a message. */
static size_t tb_lock_line_of(const char *text, size_t offset)
{
    size_t line = 1;
    for (size_t index = 0; index < offset; index++)
    {
        if (text[index] == '\n')
        {
            line++;
        }
    }
    return line;
}

/* The text of a member, or NULL when it is missing or not a string. */
static const char *tb_lock_text(const tb_json_value *object, const char *key)
{
    const tb_json_value *const value = tb_json_find(object, key, tb_str_length(key));

    size_t length = 0;

    if (value == NULL || tb_json_type_of(value) != TB_JSON_STRING)
    {
        return NULL;
    }
    return tb_json_as_text(value, &length);
}

/* Reads one package of a lock's list into it. */
static bool tb_lock_read_package(tb_dependency_lock *lock, const tb_json_value *item,
                                 const char **missing)
{
    tb_dependency_locked package = {0};
    const char *kind = NULL;
    const char *link = NULL;

    if (tb_json_type_of(item) != TB_JSON_OBJECT)
    {
        *missing = "a package that is not an object";
        return false;
    }
    package.module = tb_lock_text(item, "module");
    package.version = tb_lock_text(item, "version");
    package.commit = tb_lock_text(item, "commit");
    package.checksum = tb_lock_text(item, "checksum");
    kind = tb_lock_text(item, "kind");
    link = tb_lock_text(item, "link");
    if (package.module == NULL || package.version == NULL || package.commit == NULL ||
        package.checksum == NULL || kind == NULL)
    {
        *missing = "a package without its module, version, commit, checksum or kind";
        return false;
    }
    if (!tb_str_equal(kind, "ruby") && !tb_str_equal(kind, "native"))
    {
        *missing = "a kind that is neither ruby nor native";
        return false;
    }
    if (link != NULL && !tb_str_equal(link, "static") && !tb_str_equal(link, "shared"))
    {
        *missing = "a link that is neither static nor shared";
        return false;
    }
    if (tb_dependencies_lock_find(lock, package.module) != NULL)
    {
        *missing = "a package locked twice";
        return false;
    }
    package.kind = tb_str_equal(kind, "native") ? TB_DEPENDENCY_NATIVE : TB_DEPENDENCY_RUBY;
    package.link = link != NULL && tb_str_equal(link, "shared") ? TB_DEPENDENCY_LINK_SHARED
                                                                : TB_DEPENDENCY_LINK_STATIC;
    tb_dependencies_lock_put(lock, &package);
    return true;
}

tb_dependencies_result tb_dependencies_lock_read(const char *text, size_t length,
                                                 tb_dependency_lock **lock, char *message,
                                                 size_t capacity)
{
    tb_arena *const arena = tb_arena_create(TB_DEPENDENCIES_ARENA_CHUNK);
    const tb_json_value *root = NULL;
    const tb_json_value *packages = NULL;
    const tb_json_value *version = NULL;
    tb_json_error error = TB_ZERO;
    tb_dependency_lock *read = NULL;
    const char *format = NULL;
    const char *fault = NULL;
    int64_t number = 0;
    tb_dependencies_result result = TB_DEPENDENCIES_OK;

    TB_ASSERT(text != NULL || length == 0);
    TB_ASSERT(lock != NULL);
    *lock = NULL;
    if (tb_json_parse(text, length, NULL, arena, &root, &error) != TB_JSON_OK)
    {
        result =
            tb_dependencies_say(TB_DEPENDENCIES_INVALID, message, capacity,
                                "badger.lock:%zu:%zu: %s", error.line, error.column, error.reason);
        goto cleanup;
    }
    format = tb_json_type_of(root) == TB_JSON_OBJECT ? tb_lock_text(root, "format") : NULL;
    version = format != NULL ? tb_json_find(root, "version", 7) : NULL;
    if (format == NULL || !tb_str_equal(format, TB_DEPENDENCIES_LOCK_FORMAT) || version == NULL ||
        !tb_json_as_int64(version, &number))
    {
        result = tb_dependencies_say(TB_DEPENDENCIES_INVALID, message, capacity,
                                     "badger.lock:1:1: not a lock: its format is not %s with a "
                                     "version",
                                     TB_DEPENDENCIES_LOCK_FORMAT);
        goto cleanup;
    }
    if (number != TB_DEPENDENCIES_LOCK_VERSION)
    {
        result = tb_dependencies_say(TB_DEPENDENCIES_INVALID, message, capacity,
                                     "badger.lock: version %lld is not %d, the version this "
                                     "badger reads; update badger",
                                     (long long)number, TB_DEPENDENCIES_LOCK_VERSION);
        goto cleanup;
    }
    packages = tb_json_find(root, "packages", 8);
    if (packages == NULL || tb_json_type_of(packages) != TB_JSON_ARRAY)
    {
        result = tb_dependencies_say(TB_DEPENDENCIES_INVALID, message, capacity,
                                     "badger.lock:1:1: its packages are not a list");
        goto cleanup;
    }
    read = tb_dependencies_lock_create();
    for (size_t index = 0; index < tb_json_count(packages); index++)
    {
        const tb_json_value *const item = tb_json_at(packages, index);
        if (!tb_lock_read_package(read, item, &fault))
        {
            result = tb_dependencies_say(TB_DEPENDENCIES_INVALID, message, capacity,
                                         "badger.lock:%zu: %s",
                                         tb_lock_line_of(text, tb_json_offset_of(item)), fault);
            tb_dependencies_lock_destroy(read);
            read = NULL;
            goto cleanup;
        }
    }
    *lock = read;
cleanup:
    tb_arena_destroy(arena);
    return result;
}

/* -------------------------------------------------------------------------
 * Writing.
 * ------------------------------------------------------------------------- */

static tb_json_result tb_lock_write_member(tb_json_writer *writer, const char *key,
                                           const char *value)
{
    tb_json_result result = tb_json_write_key(writer, key, tb_str_length(key));
    if (result == TB_JSON_OK)
    {
        result = tb_json_write_string(writer, value, tb_str_length(value));
    }
    return result;
}

static tb_json_result tb_lock_write_package(tb_json_writer *writer, const tb_lock_entry *entry)
{
    const bool native = entry->kind == TB_DEPENDENCY_NATIVE;
    tb_json_result result = tb_json_write_begin_object(writer);

    if (result == TB_JSON_OK)
    {
        result = tb_lock_write_member(writer, "module", entry->module);
    }
    if (result == TB_JSON_OK)
    {
        result = tb_lock_write_member(writer, "version", entry->version);
    }
    if (result == TB_JSON_OK)
    {
        result = tb_lock_write_member(writer, "commit", entry->commit);
    }
    if (result == TB_JSON_OK)
    {
        result = tb_lock_write_member(writer, "checksum", entry->checksum);
    }
    if (result == TB_JSON_OK)
    {
        result = tb_lock_write_member(writer, "kind", native ? "native" : "ruby");
    }
    if (result == TB_JSON_OK && native)
    {
        result = tb_lock_write_member(
            writer, "link", entry->link == TB_DEPENDENCY_LINK_SHARED ? "shared" : "static");
    }
    if (result == TB_JSON_OK)
    {
        result = tb_json_write_end_object(writer);
    }
    return result;
}

tb_dependencies_result tb_dependencies_lock_write(const tb_dependency_lock *lock, tb_stream *sink)
{
    tb_json_writer *const writer = tb_json_writer_create(sink, TB_JSON_INDENTED, NULL);
    tb_json_result result = TB_JSON_OK;

    TB_ASSERT(lock != NULL && sink != NULL);
    result = tb_json_write_begin_object(writer);
    if (result == TB_JSON_OK)
    {
        result = tb_lock_write_member(writer, "format", TB_DEPENDENCIES_LOCK_FORMAT);
    }
    if (result == TB_JSON_OK)
    {
        result = tb_json_write_key(writer, "version", 7);
    }
    if (result == TB_JSON_OK)
    {
        result = tb_json_write_int64(writer, TB_DEPENDENCIES_LOCK_VERSION);
    }
    if (result == TB_JSON_OK)
    {
        result = tb_json_write_key(writer, "packages", 8);
    }
    if (result == TB_JSON_OK)
    {
        result = tb_json_write_begin_array(writer);
    }
    for (size_t index = 0; index < lock->count && result == TB_JSON_OK; index++)
    {
        result = tb_lock_write_package(writer, &lock->entries[index]);
    }
    if (result == TB_JSON_OK)
    {
        result = tb_json_write_end_array(writer);
    }
    if (result == TB_JSON_OK)
    {
        result = tb_json_write_end_object(writer);
    }
    if (result == TB_JSON_OK)
    {
        result = tb_json_writer_finish(writer);
    }
    tb_json_writer_destroy(writer);
    return result == TB_JSON_OK ? TB_DEPENDENCIES_OK : TB_DEPENDENCIES_OS_ERROR;
}
