/* The save store: the primitive layer of saved games. A slot is a file of a
 * header, a description, a thumbnail and the caller's body, checked by a
 * CRC-32; a write replaces it in one step after the save it replaces became
 * the slot's backup. */
#include "save_internal.h"

#include "badger/assert.h"
#include "badger/checksum.h"
#include "badger/fs.h"
#include "badger/memory.h"
#include "badger/path.h"
#include "badger/platform.h"
#include "badger/str.h"

#include <string.h>

/* A save's file, in bytes, every number little-endian:
 *    0  magic, 8 bytes
 *    8  the layout's version, 4
 *   12  the CRC-32 of every other byte of the file, 4
 *   16  the save format version, the caller's, 4
 *   20  the description's length, 4
 *   24  the sequence, 8
 *   32  when it was written, UTC seconds since 1970, signed, 8
 *   40  the thumbnail's length, 4
 *   44  zero, 4
 *   48  the body's length, 8
 *   56  the description, the thumbnail, the body */
#define TB_SAVE_HEADER_BYTES ((size_t)56)
#define TB_SAVE_LAYOUT_VERSION UINT32_C(1)
#define TB_SAVE_CHECKSUM_AT ((size_t)12)
#define TB_SAVE_CHECKSUM_BYTES ((size_t)4)
#define TB_SAVE_DEFAULT_MOST_BYTES ((size_t)256 * 1024 * 1024)
#define TB_SAVE_NAME_CAPACITY (TB_SAVE_SLOT_CAPACITY + 16)
#define TB_SAVE_NANOSECONDS_A_SECOND INT64_C(1000000000)

static const unsigned char tb_save_magic[8] = {'T', 'B', 'S', 'A', 'V', 'E', 0x1A, 0x0A};
static const char tb_save_extension[] = ".save";
static const char tb_save_backup_extension[] = ".save.bak";

/* ---------------------------------------------------------------------------
 * Names and results.
 * ------------------------------------------------------------------------- */

const char *tb_save_result_name(tb_save_result result)
{
    switch (result)
    {
    case TB_SAVE_OK:
        return "ok";
    case TB_SAVE_INVALID:
        return "invalid argument";
    case TB_SAVE_NOT_FOUND:
        return "not found";
    case TB_SAVE_DAMAGED:
        return "damaged";
    case TB_SAVE_NEWER:
        return "newer version";
    case TB_SAVE_NO_SPACE:
        return "no space";
    case TB_SAVE_TOO_LARGE:
        return "too large";
    case TB_SAVE_ACCESS:
        return "access denied";
    case TB_SAVE_OS_ERROR:
        return "operating system error";
    case TB_SAVE_REFUSED:
        return "refused";
    }
    return "unknown result";
}

bool tb_save_slot_valid(const char *slot)
{
    size_t length = 0;

    if (slot == NULL)
    {
        return false;
    }
    while (slot[length] != '\0')
    {
        const char letter = slot[length];
        const bool allowed = (letter >= 'A' && letter <= 'Z') || (letter >= 'a' && letter <= 'z') ||
                             (letter >= '0' && letter <= '9') || letter == '_' || letter == '-';
        if (!allowed || length + 1 >= TB_SAVE_SLOT_CAPACITY)
        {
            return false;
        }
        length++;
    }
    return length > 0;
}

static tb_save_result tb_save_from_fs(tb_fs_result result)
{
    switch (result)
    {
    case TB_FS_OK:
        return TB_SAVE_OK;
    case TB_FS_NOT_FOUND:
        return TB_SAVE_NOT_FOUND;
    case TB_FS_NO_SPACE:
        return TB_SAVE_NO_SPACE;
    case TB_FS_ACCESS:
        return TB_SAVE_ACCESS;
    case TB_FS_TOO_LARGE:
        return TB_SAVE_TOO_LARGE;
    case TB_FS_EXISTS:
    case TB_FS_NOT_DIRECTORY:
    case TB_FS_IS_DIRECTORY:
    case TB_FS_NOT_EMPTY:
    case TB_FS_INVALID:
    case TB_FS_BUFFER_TOO_SMALL:
    case TB_FS_NO_MEMORY:
    case TB_FS_OS_ERROR:
    case TB_FS_END:
        break;
    }
    return TB_SAVE_OS_ERROR;
}

static void tb_save_file_name(const char *slot, const char *extension, char *name)
{
    const size_t slot_length = tb_str_length(slot);
    const size_t extension_length = tb_str_length(extension);

    memcpy(name, slot, slot_length);
    memcpy(name + slot_length, extension, extension_length + 1);
}

/* ---------------------------------------------------------------------------
 * A directory as a storage.
 * ------------------------------------------------------------------------- */

/* The path of a file of the store's directory; freed with tb_free(). */
static char *tb_save_path(const tb_save_store *store, const char *name)
{
    const size_t directory_length = tb_str_length(store->directory);
    const size_t name_length = tb_str_length(name);
    const size_t capacity = directory_length + name_length + 2;
    char *const path = (char *)tb_malloc(capacity);
    size_t required = 0;

    if (tb_path_join(
            tb_fs_native_style(), TB_LITERAL(tb_path_view){store->directory, directory_length},
            TB_LITERAL(tb_path_view){name, name_length}, path, capacity, &required) != TB_PATH_OK)
    {
        tb_free(path);
        return NULL;
    }
    return path;
}

static tb_fs_result tb_save_directory_load(void *context, const char *name, size_t maximum,
                                           void **bytes, size_t *length)
{
    const tb_save_store *const store = (const tb_save_store *)context;
    char *const path = tb_save_path(store, name);
    tb_fs_buffer buffer = {0};

    if (path == NULL)
    {
        return TB_FS_INVALID;
    }
    const tb_fs_result result = tb_fs_read_file(TB_LITERAL(tb_path_view){path, tb_str_length(path)},
                                                NULL, maximum, &buffer);
    tb_free(path);
    if (result != TB_FS_OK)
    {
        return result;
    }
    *bytes = NULL;
    *length = buffer.length;
    if (buffer.length > 0)
    {
        *bytes = tb_malloc(buffer.length);
        memcpy(*bytes, buffer.data, buffer.length);
    }
    tb_fs_buffer_free(&buffer);
    return TB_FS_OK;
}

static tb_fs_result tb_save_directory_store(void *context, const char *name, const void *bytes,
                                            size_t length)
{
    const tb_save_store *const store = (const tb_save_store *)context;
    char *const path = tb_save_path(store, name);

    if (path == NULL)
    {
        return TB_FS_INVALID;
    }
    const tb_fs_result result =
        tb_fs_replace_file(TB_LITERAL(tb_path_view){path, tb_str_length(path)}, bytes, length);
    tb_free(path);
    return result;
}

static tb_fs_result tb_save_directory_erase(void *context, const char *name)
{
    const tb_save_store *const store = (const tb_save_store *)context;
    char *const path = tb_save_path(store, name);

    if (path == NULL)
    {
        return TB_FS_INVALID;
    }
    const tb_fs_result result = tb_fs_remove(TB_LITERAL(tb_path_view){path, tb_str_length(path)});
    tb_free(path);
    return result;
}

static tb_fs_result tb_save_directory_list(void *context, tb_save_storage_visit_function *visit,
                                           void *visit_context)
{
    const tb_save_store *const store = (const tb_save_store *)context;
    tb_directory directory = {0};
    char name[512] = {0};
    tb_fs_result result = tb_directory_open(
        TB_LITERAL(tb_path_view){store->directory, tb_str_length(store->directory)}, &directory);

    if (result != TB_FS_OK)
    {
        return result;
    }
    for (;;)
    {
        size_t required = 0;
        result = tb_directory_next(&directory, name, sizeof(name), &required);
        if (result == TB_FS_OK)
        {
            visit(visit_context, name);
            continue;
        }
        if (result == TB_FS_END)
        {
            result = TB_FS_OK;
            break;
        }
        if (result != TB_FS_BUFFER_TOO_SMALL && result != TB_FS_INVALID)
        {
            break;
        }
        /* A name no slot's file has: too long, or not Unicode. Pass it by;
         * one too long stays the iterator's until it is measured. */
        if (result == TB_FS_BUFFER_TOO_SMALL)
        {
            char *const long_name = (char *)tb_malloc(required);
            (void)tb_directory_next(&directory, long_name, required, &required);
            tb_free(long_name);
        }
    }
    (void)tb_directory_close(&directory);
    return result;
}

/* ---------------------------------------------------------------------------
 * Opening and closing.
 * ------------------------------------------------------------------------- */

/* The application's own directory: saves/ under its name in the user's
 * data directory. NULL when the name is not one component below it. */
static char *tb_save_application_directory(const char *application, tb_save_result *result)
{
    char base[1024] = {0};
    size_t required = 0;
    tb_path_result joined = TB_PATH_OK;

    *result = TB_SAVE_INVALID;
    if (application == NULL || application[0] == '\0' ||
        tb_str_find_any(application, 0, TB_STR_END, "/\\:") != TB_STR_NOT_FOUND ||
        tb_str_equal(application, ".") || tb_str_equal(application, ".."))
    {
        return NULL;
    }
    const tb_fs_result located = tb_fs_get_location(TB_FS_USER_DATA, base, sizeof(base), &required);
    if (located != TB_FS_OK)
    {
        *result = tb_save_from_fs(located);
        return NULL;
    }
    char *const own = tb_path_rooted_join_new(
        NULL, tb_fs_native_style(), TB_LITERAL(tb_path_view){base, tb_str_length(base)},
        TB_LITERAL(tb_path_view){application, tb_str_length(application)}, &joined);
    if (own == NULL)
    {
        return NULL;
    }
    char *const saves = tb_path_join_new(NULL, tb_fs_native_style(),
                                         TB_LITERAL(tb_path_view){own, tb_str_length(own)},
                                         TB_LITERAL(tb_path_view){"saves", 5}, &joined);
    tb_str_free(NULL, own);
    if (saves != NULL)
    {
        *result = TB_SAVE_OK;
    }
    return saves;
}

tb_save_result tb_save_store_open(const tb_save_store_options *options, tb_save_store **store)
{
    tb_save_result result = TB_SAVE_OK;
    char *directory = NULL;

    TB_ASSERT(options != NULL);
    TB_ASSERT(store != NULL);
    *store = NULL;
    if (options->storage != NULL)
    {
        const tb_save_storage *const storage = options->storage;
        if (storage->load == NULL || storage->store == NULL || storage->erase == NULL ||
            storage->list == NULL)
        {
            return TB_SAVE_INVALID;
        }
    }
    else if (options->directory != NULL)
    {
        if (options->directory[0] == '\0')
        {
            return TB_SAVE_INVALID;
        }
        directory = tb_str_dup(NULL, options->directory);
    }
    else
    {
        directory = tb_save_application_directory(options->application, &result);
        if (directory == NULL)
        {
            return result;
        }
    }
    if (directory != NULL)
    {
        const tb_fs_result made =
            tb_fs_make_directories(TB_LITERAL(tb_path_view){directory, tb_str_length(directory)});
        if (made != TB_FS_OK)
        {
            tb_str_free(NULL, directory);
            return made == TB_FS_INVALID ? TB_SAVE_INVALID : tb_save_from_fs(made);
        }
    }
    tb_save_store *const opened = (tb_save_store *)tb_calloc(1, sizeof(*opened));
    opened->directory = directory;
    opened->version = options->version;
    opened->maximum_bytes =
        options->maximum_bytes != 0 ? options->maximum_bytes : TB_SAVE_DEFAULT_MOST_BYTES;
    opened->no_backup = options->no_backup;
    if (options->storage != NULL)
    {
        opened->storage = *options->storage;
    }
    else
    {
        opened->storage = TB_LITERAL(tb_save_storage){.load = tb_save_directory_load,
                                                      .store = tb_save_directory_store,
                                                      .erase = tb_save_directory_erase,
                                                      .list = tb_save_directory_list,
                                                      .context = opened};
    }
    *store = opened;
    return TB_SAVE_OK;
}

void tb_save_store_close(tb_save_store *store)
{
    if (store == NULL)
    {
        return;
    }
    tb_str_free(NULL, store->directory);
    tb_free(store);
}

const char *tb_save_store_directory(const tb_save_store *store)
{
    TB_ASSERT(store != NULL);
    return store->directory != NULL ? store->directory : "";
}

/* ---------------------------------------------------------------------------
 * A file's bytes.
 * ------------------------------------------------------------------------- */

static void tb_save_put_u32(unsigned char *bytes, uint32_t value)
{
    for (size_t index = 0; index < 4; index++)
    {
        bytes[index] = (unsigned char)(value >> (8 * index));
    }
}

static void tb_save_put_u64(unsigned char *bytes, uint64_t value)
{
    for (size_t index = 0; index < 8; index++)
    {
        bytes[index] = (unsigned char)(value >> (8 * index));
    }
}

static uint32_t tb_save_get_u32(const unsigned char *bytes)
{
    uint32_t value = 0;

    for (size_t index = 0; index < 4; index++)
    {
        value |= (uint32_t)bytes[index] << (8 * index);
    }
    return value;
}

static uint64_t tb_save_get_u64(const unsigned char *bytes)
{
    uint64_t value = 0;

    for (size_t index = 0; index < 8; index++)
    {
        value |= (uint64_t)bytes[index] << (8 * index);
    }
    return value;
}

/* The checksum of a file of at least a header: of every byte but the
 * checksum's own, whatever the layout's version, so that a later layout is
 * told from a damaged file. */
static uint32_t tb_save_checksum(const unsigned char *bytes, size_t length)
{
    const size_t after = TB_SAVE_CHECKSUM_AT + TB_SAVE_CHECKSUM_BYTES;

    return tb_crc32_update(tb_crc32(bytes, TB_SAVE_CHECKSUM_AT), bytes + after, length - after);
}

/* Read a file's header into `info`, having checked every length against
 * the bytes there are and the checksum against them all. DAMAGED for bytes
 * that are not a whole save; NEWER for a layout this code does not know. */
static tb_save_result tb_save_parse(const unsigned char *bytes, size_t length, tb_save_info *info,
                                    size_t *description_bytes)
{
    if (length < TB_SAVE_HEADER_BYTES || memcmp(bytes, tb_save_magic, sizeof(tb_save_magic)) != 0)
    {
        return TB_SAVE_DAMAGED;
    }
    if (tb_save_get_u32(bytes + TB_SAVE_CHECKSUM_AT) != tb_save_checksum(bytes, length))
    {
        return TB_SAVE_DAMAGED;
    }
    if (tb_save_get_u32(bytes + 8) > TB_SAVE_LAYOUT_VERSION)
    {
        return TB_SAVE_NEWER;
    }
    const uint64_t description = tb_save_get_u32(bytes + 20);
    const uint64_t thumbnail = tb_save_get_u32(bytes + 40);
    const uint64_t body = tb_save_get_u64(bytes + 48);
    const uint64_t rest = length - TB_SAVE_HEADER_BYTES;
    if (description >= TB_SAVE_DESCRIPTION_CAPACITY || thumbnail > TB_SAVE_MOST_THUMBNAIL_BYTES ||
        description + thumbnail > rest || body != rest - description - thumbnail)
    {
        return TB_SAVE_DAMAGED;
    }
    info->version = tb_save_get_u32(bytes + 16);
    info->sequence = tb_save_get_u64(bytes + 24);
    info->written_seconds = (int64_t)tb_save_get_u64(bytes + 32);
    memcpy(info->description, bytes + TB_SAVE_HEADER_BYTES, (size_t)description);
    info->description[description] = '\0';
    info->thumbnail_bytes = (size_t)thumbnail;
    info->body_bytes = (size_t)body;
    *description_bytes = (size_t)description;
    return TB_SAVE_OK;
}

/* Load one of a slot's two files and check it. On OK `data` owns the file,
 * of `file_bytes` bytes. */
static tb_save_result tb_save_load_file(tb_save_store *store, const char *slot,
                                        const char *extension, tb_save_data *data,
                                        size_t *file_bytes)
{
    char name[TB_SAVE_NAME_CAPACITY] = {0};
    void *bytes = NULL;
    size_t length = 0;
    /* A file may hold all of a body, a thumbnail and a description. */
    const size_t most = store->maximum_bytes <= SIZE_MAX - TB_SAVE_MOST_THUMBNAIL_BYTES -
                                                    TB_SAVE_DESCRIPTION_CAPACITY -
                                                    TB_SAVE_HEADER_BYTES
                            ? store->maximum_bytes + TB_SAVE_MOST_THUMBNAIL_BYTES +
                                  TB_SAVE_DESCRIPTION_CAPACITY + TB_SAVE_HEADER_BYTES
                            : SIZE_MAX;

    tb_save_file_name(slot, extension, name);
    const tb_fs_result loaded =
        store->storage.load(store->storage.context, name, most, &bytes, &length);
    if (loaded != TB_FS_OK)
    {
        return tb_save_from_fs(loaded);
    }
    tb_save_info info = TB_ZERO;
    size_t description = 0;
    const tb_save_result parsed =
        bytes != NULL ? tb_save_parse((const unsigned char *)bytes, length, &info, &description)
                      : TB_SAVE_DAMAGED;
    if (parsed != TB_SAVE_OK)
    {
        tb_free(bytes);
        return parsed;
    }
    memcpy(info.slot, slot, tb_str_length(slot) + 1);
    const unsigned char *const after =
        (const unsigned char *)bytes + TB_SAVE_HEADER_BYTES + description;
    *file_bytes = length;
    data->info = info;
    data->bytes = bytes;
    data->thumbnail = info.thumbnail_bytes > 0 ? after : NULL;
    data->body = info.body_bytes > 0 ? after + info.thumbnail_bytes : NULL;
    return TB_SAVE_OK;
}

/* Refuse a save of a later version than the store reads: its header stays
 * in `data`, and nothing else. */
static tb_save_result tb_save_check_version(const tb_save_store *store, tb_save_data *data)
{
    if (store->version == 0 || data->info.version <= store->version)
    {
        return TB_SAVE_OK;
    }
    tb_free(data->bytes);
    data->bytes = NULL;
    data->thumbnail = NULL;
    data->body = NULL;
    data->info.state = TB_SAVE_NEWER;
    return TB_SAVE_NEWER;
}

void tb_save_data_free(tb_save_data *data)
{
    if (data == NULL)
    {
        return;
    }
    tb_free(data->bytes);
    *data = TB_LITERAL(tb_save_data) TB_ZERO;
}

tb_save_result tb_save_read_backup(tb_save_store *store, const char *slot, tb_save_data *data)
{
    TB_ASSERT(store != NULL);
    TB_ASSERT(data != NULL);
    *data = TB_LITERAL(tb_save_data) TB_ZERO;
    if (!tb_save_slot_valid(slot))
    {
        return TB_SAVE_INVALID;
    }
    size_t file_bytes = 0;
    const tb_save_result result =
        tb_save_load_file(store, slot, tb_save_backup_extension, data, &file_bytes);
    if (result != TB_SAVE_OK)
    {
        return result;
    }
    data->info.from_backup = true;
    return tb_save_check_version(store, data);
}

tb_save_result tb_save_read(tb_save_store *store, const char *slot, tb_save_data *data)
{
    TB_ASSERT(store != NULL);
    TB_ASSERT(data != NULL);
    *data = TB_LITERAL(tb_save_data) TB_ZERO;
    if (!tb_save_slot_valid(slot))
    {
        return TB_SAVE_INVALID;
    }
    size_t file_bytes = 0;
    const tb_save_result newest =
        tb_save_load_file(store, slot, tb_save_extension, data, &file_bytes);
    if (newest == TB_SAVE_OK)
    {
        return tb_save_check_version(store, data);
    }
    if (store->no_backup || (newest != TB_SAVE_NOT_FOUND && newest != TB_SAVE_DAMAGED))
    {
        return newest;
    }
    /* The newest file is gone or damaged: the save before it will do. */
    const tb_save_result backup = tb_save_read_backup(store, slot, data);
    if (backup == TB_SAVE_OK || backup == TB_SAVE_NEWER)
    {
        return backup;
    }
    return newest == TB_SAVE_DAMAGED || backup == TB_SAVE_NOT_FOUND ? newest : backup;
}

tb_save_result tb_save_query(tb_save_store *store, const char *slot, tb_save_info *info)
{
    tb_save_data data = TB_ZERO;

    TB_ASSERT(info != NULL);
    const tb_save_result result = tb_save_read(store, slot, &data);
    if (result == TB_SAVE_OK || result == TB_SAVE_NEWER)
    {
        *info = data.info;
        info->state = result;
    }
    tb_save_data_free(&data);
    return result;
}

/* ---------------------------------------------------------------------------
 * Listing.
 * ------------------------------------------------------------------------- */

typedef struct tb_save_names
{
    char (*slots)[TB_SAVE_SLOT_CAPACITY];
    size_t count;
    size_t capacity;
} tb_save_names;

/* Note a file's slot, once, when the file is a slot's save or its backup. */
static void tb_save_note_name(void *context, const char *name)
{
    tb_save_names *const names = (tb_save_names *)context;
    char slot[TB_SAVE_SLOT_CAPACITY] = {0};
    size_t length = tb_str_length(name);

    if (tb_str_ends_with(name, tb_save_backup_extension))
    {
        length -= sizeof(tb_save_backup_extension) - 1;
    }
    else if (tb_str_ends_with(name, tb_save_extension))
    {
        length -= sizeof(tb_save_extension) - 1;
    }
    else
    {
        return;
    }
    if (length == 0 || length >= TB_SAVE_SLOT_CAPACITY)
    {
        return;
    }
    memcpy(slot, name, length);
    if (!tb_save_slot_valid(slot))
    {
        return;
    }
    for (size_t index = 0; index < names->count; index++)
    {
        if (tb_str_equal(names->slots[index], slot))
        {
            return;
        }
    }
    if (names->count == names->capacity)
    {
        names->capacity = names->capacity != 0 ? names->capacity * 2 : 16;
        names->slots = (char (*)[TB_SAVE_SLOT_CAPACITY])tb_realloc_array(
            names->slots, names->capacity, sizeof(*names->slots));
    }
    memcpy(names->slots[names->count], slot, sizeof(slot));
    names->count++;
}

/* Newer before older, and by name among those of one sequence, which
 * slots that cannot be read are. */
static bool tb_save_before(const tb_save_info *left, const tb_save_info *right)
{
    if (left->sequence != right->sequence)
    {
        return left->sequence > right->sequence;
    }
    return tb_str_compare(left->slot, right->slot) < 0;
}

/* Every slot's header, the newest first, in memory the caller frees. */
static size_t tb_save_collect(tb_save_store *store, tb_save_info **collected)
{
    tb_save_names names = {0};

    *collected = NULL;
    if (store->storage.list(store->storage.context, tb_save_note_name, &names) != TB_FS_OK ||
        names.count == 0)
    {
        tb_free(names.slots);
        return 0;
    }
    tb_save_info *const infos = (tb_save_info *)tb_calloc(names.count, sizeof(*infos));
    for (size_t index = 0; index < names.count; index++)
    {
        tb_save_info info = TB_ZERO;
        const tb_save_result result = tb_save_query(store, names.slots[index], &info);
        if (result != TB_SAVE_OK && result != TB_SAVE_NEWER)
        {
            info = TB_LITERAL(tb_save_info){.state = result};
        }
        memcpy(info.slot, names.slots[index], sizeof(info.slot));
        /* An insertion sort: a store has a handful of slots. */
        size_t at = index;
        while (at > 0 && tb_save_before(&info, &infos[at - 1]))
        {
            infos[at] = infos[at - 1];
            at--;
        }
        infos[at] = info;
    }
    tb_free(names.slots);
    *collected = infos;
    return names.count;
}

size_t tb_save_list(tb_save_store *store, tb_save_info *infos, size_t capacity)
{
    tb_save_info *collected = NULL;

    TB_ASSERT(store != NULL);
    TB_ASSERT(capacity == 0 || infos != NULL);
    const size_t count = tb_save_collect(store, &collected);
    for (size_t index = 0; index < count && index < capacity; index++)
    {
        infos[index] = collected[index];
    }
    tb_free(collected);
    return count;
}

/* The greatest sequence of the store's saves, found once: a store that is
 * only read never looks. */
static void tb_save_find_sequence(tb_save_store *store)
{
    tb_save_info *collected = NULL;

    if (store->sequence_known)
    {
        return;
    }
    const size_t count = tb_save_collect(store, &collected);
    for (size_t index = 0; index < count; index++)
    {
        if (collected[index].sequence > store->sequence)
        {
            store->sequence = collected[index].sequence;
        }
    }
    tb_free(collected);
    store->sequence_known = true;
}

/* ---------------------------------------------------------------------------
 * Writing.
 * ------------------------------------------------------------------------- */

/* Make the slot's newest file its backup, when it is a whole save: a
 * damaged one never takes a good backup's place. */
static tb_save_result tb_save_keep_backup(tb_save_store *store, const char *slot)
{
    char name[TB_SAVE_NAME_CAPACITY] = {0};
    tb_save_data current = TB_ZERO;

    size_t length = 0;

    if (tb_save_load_file(store, slot, tb_save_extension, &current, &length) != TB_SAVE_OK)
    {
        return TB_SAVE_OK;
    }
    tb_save_file_name(slot, tb_save_backup_extension, name);
    const tb_fs_result stored =
        store->storage.store(store->storage.context, name, current.bytes, length);
    tb_save_data_free(&current);
    return tb_save_from_fs(stored);
}

tb_save_result tb_save_write(tb_save_store *store, const char *slot, const tb_save_record *record,
                             tb_save_info *info)
{
    char name[TB_SAVE_NAME_CAPACITY] = {0};

    TB_ASSERT(store != NULL);
    TB_ASSERT(record != NULL);
    TB_ASSERT(record->body_bytes == 0 || record->body != NULL);
    TB_ASSERT(record->thumbnail_bytes == 0 || record->thumbnail != NULL);
    if (!tb_save_slot_valid(slot))
    {
        return TB_SAVE_INVALID;
    }
    const size_t description = record->description != NULL ? tb_str_length(record->description) : 0;
    if (description >= TB_SAVE_DESCRIPTION_CAPACITY ||
        record->thumbnail_bytes > TB_SAVE_MOST_THUMBNAIL_BYTES ||
        record->body_bytes > store->maximum_bytes ||
        record->body_bytes >
            SIZE_MAX - TB_SAVE_HEADER_BYTES - description - record->thumbnail_bytes)
    {
        return TB_SAVE_TOO_LARGE;
    }
    tb_save_find_sequence(store);
    const size_t length =
        TB_SAVE_HEADER_BYTES + description + record->thumbnail_bytes + record->body_bytes;
    const uint32_t version = record->version != 0 ? record->version : store->version;
    const uint64_t sequence = store->sequence + 1;
    const int64_t written = record->written_seconds != 0
                                ? record->written_seconds
                                : tb_platform_utc_nanoseconds() / TB_SAVE_NANOSECONDS_A_SECOND;
    unsigned char *const bytes = (unsigned char *)tb_calloc(length, 1);
    unsigned char *at = bytes + TB_SAVE_HEADER_BYTES;

    memcpy(bytes, tb_save_magic, sizeof(tb_save_magic));
    tb_save_put_u32(bytes + 8, TB_SAVE_LAYOUT_VERSION);
    tb_save_put_u32(bytes + 16, version);
    tb_save_put_u32(bytes + 20, (uint32_t)description);
    tb_save_put_u64(bytes + 24, sequence);
    tb_save_put_u64(bytes + 32, (uint64_t)written);
    tb_save_put_u32(bytes + 40, (uint32_t)record->thumbnail_bytes);
    tb_save_put_u64(bytes + 48, (uint64_t)record->body_bytes);
    if (description > 0)
    {
        memcpy(at, record->description, description);
        at += description;
    }
    if (record->thumbnail_bytes > 0)
    {
        memcpy(at, record->thumbnail, record->thumbnail_bytes);
        at += record->thumbnail_bytes;
    }
    if (record->body_bytes > 0)
    {
        memcpy(at, record->body, record->body_bytes);
    }
    tb_save_put_u32(bytes + TB_SAVE_CHECKSUM_AT, tb_save_checksum(bytes, length));

    tb_save_result result = store->no_backup ? TB_SAVE_OK : tb_save_keep_backup(store, slot);
    if (result == TB_SAVE_OK)
    {
        tb_save_file_name(slot, tb_save_extension, name);
        result = tb_save_from_fs(store->storage.store(store->storage.context, name, bytes, length));
    }
    tb_free(bytes);
    if (result != TB_SAVE_OK)
    {
        /* A storage with no such file to replace is a failure of the system's. */
        return result == TB_SAVE_NOT_FOUND ? TB_SAVE_OS_ERROR : result;
    }
    store->sequence = sequence;
    if (info != NULL)
    {
        *info = TB_LITERAL(tb_save_info){.version = version,
                                         .sequence = sequence,
                                         .written_seconds = written,
                                         .thumbnail_bytes = record->thumbnail_bytes,
                                         .body_bytes = record->body_bytes};
        memcpy(info->slot, slot, tb_str_length(slot) + 1);
        if (description > 0)
        {
            memcpy(info->description, record->description, description);
        }
    }
    return TB_SAVE_OK;
}

tb_save_result tb_save_delete(tb_save_store *store, const char *slot)
{
    char name[TB_SAVE_NAME_CAPACITY] = {0};

    TB_ASSERT(store != NULL);
    if (!tb_save_slot_valid(slot))
    {
        return TB_SAVE_INVALID;
    }
    tb_save_file_name(slot, tb_save_extension, name);
    const tb_fs_result newest = store->storage.erase(store->storage.context, name);
    tb_save_file_name(slot, tb_save_backup_extension, name);
    const tb_fs_result backup = store->storage.erase(store->storage.context, name);
    if (newest != TB_FS_OK && newest != TB_FS_NOT_FOUND)
    {
        return tb_save_from_fs(newest);
    }
    if (backup != TB_FS_OK && backup != TB_FS_NOT_FOUND)
    {
        return tb_save_from_fs(backup);
    }
    return newest == TB_FS_NOT_FOUND && backup == TB_FS_NOT_FOUND ? TB_SAVE_NOT_FOUND : TB_SAVE_OK;
}

tb_save_result tb_save_copy(tb_save_store *store, const char *from, const char *to)
{
    tb_save_data data = TB_ZERO;

    TB_ASSERT(store != NULL);
    if (!tb_save_slot_valid(to))
    {
        return TB_SAVE_INVALID;
    }
    tb_save_result result = tb_save_read(store, from, &data);
    if (result != TB_SAVE_OK)
    {
        tb_save_data_free(&data);
        return result;
    }
    const tb_save_record record = {.description = data.info.description,
                                   .version = data.info.version,
                                   .thumbnail = data.thumbnail,
                                   .thumbnail_bytes = data.info.thumbnail_bytes,
                                   .body = data.body,
                                   .body_bytes = data.info.body_bytes,
                                   .written_seconds = data.info.written_seconds};
    result = tb_save_write(store, to, &record, NULL);
    tb_save_data_free(&data);
    return result;
}
