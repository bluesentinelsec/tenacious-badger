/** @file save.h
 * @brief Saved games: named slots written so that a crash, a full disk or a
 * damaged file never costs a player more than the last save, and the
 * documents, autosaves and background writes a game makes of them.
 *
 * @code
 * // Once: a store of documents of the game's registered format.
 * tb_save_games *saves = NULL;
 * tb_save_games_open(&(tb_save_games_options){.store = {.application = "meadow"},
 *                                             .registry = registry,
 *                                             .format = "meadow-save"}, &saves);
 * // Save and load, each one call.
 * tb_save_games_save(saves, "slot-1", document, &(tb_save_note){.description = "The mill"});
 * tb_save_games_load(saves, "slot-1", &document, NULL, NULL);
 * // Or, for a game whose state is a C structure with a table of members:
 * tb_save_games_save_struct(saves, "slot-1", state_members, state_count, &state, NULL);
 * tb_save_games_load_struct(saves, "slot-1", state_members, state_count, &state, NULL, NULL);
 * @endcode
 *
 * **Two layers.** The *primitive layer* is the **save store**
 * (#tb_save_store): a place of named **slots**, each a file of the caller's
 * bytes behind a header, written atomically, checked by a checksum, with the
 * file before it kept as a backup. It decides nothing about what a save
 * holds. The *productivity layer* is #tb_save_games, written with the store
 * and the data model's public functions alone: a save is a document of a
 * registered format (badger/data.h), so an old save is migrated when it is
 * loaded; an autosave rotates through a few slots; "continue" finds the
 * newest slot; and a write runs on a worker while the game goes on. Each of
 * those is an option, and tb_save_games_store() hands out the store beneath.
 *
 * **What a slot's file holds.** A header of the save's format version, when
 * it was written, a sequence number that orders the store's saves whatever
 * the clock says, a short description for a menu, an optional thumbnail's
 * bytes, and a CRC-32 of all of it; then the body. tb_save_list() gives the
 * headers without the bodies.
 *
 * **What cannot be lost.** A write puts the new file in place in one step
 * (tb_fs_replace_file()): a reader finds the old save or the new one, whole.
 * Before that, the save it replaces becomes the slot's backup, and a read
 * that finds the newest file damaged or gone gives the backup and says so.
 *
 * **Failure says what was wrong:** a slot that is missing, a file that is
 * damaged, a save written by a newer version of the program, a disk that is
 * full. See #tb_save_result.
 *
 * Nothing here is needed by a program that is not a game, and a tool uses
 * the store for anything it must not lose. See `docs/saves.md`.
 *
 * @par Threading
 * A store is externally synchronized. A #tb_save_games is externally
 * synchronized too, by the thread that owns it; the writes it runs on a
 * worker take a lock of its own, so that thread calls it meanwhile.
 * tb_save_result_name() and tb_save_slot_valid() are thread-safe.
 */
#ifndef TB_SAVE_H
#define TB_SAVE_H

#include "badger/api.h"
#include "badger/data.h"
#include "badger/file.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

struct tb_jobs;

/** @brief What a call came to. */
typedef enum tb_save_result
{
    TB_SAVE_OK, /**< Done. */
    /** A slot's name is not one, or an argument is malformed. */
    TB_SAVE_INVALID,
    TB_SAVE_NOT_FOUND, /**< The slot has no save. */
    /** The slot's file is not a save, is cut short, or fails its checksum,
     * and so does its backup, or it has none. */
    TB_SAVE_DAMAGED,
    /** The save was written by a newer version of the program than this
     * one reads. Nothing is wrong with the file. */
    TB_SAVE_NEWER,
    TB_SAVE_NO_SPACE,  /**< The disk is full, or a quota is spent; the save before is intact. */
    TB_SAVE_TOO_LARGE, /**< A description, a thumbnail or a body is over its limit. */
    TB_SAVE_ACCESS,    /**< The system refused: a permission, or a file another program holds. */
    TB_SAVE_OS_ERROR,  /**< The system failed in a way no other result names. */
    /** The file is whole, and the data model refuses what it holds: the
     * diagnostics say which values. Of #tb_save_games only. */
    TB_SAVE_REFUSED
} tb_save_result;

/** @brief Bytes of a slot's name, its NUL included. */
#define TB_SAVE_SLOT_CAPACITY 65

/** @brief Bytes of a save's description, its NUL included. */
#define TB_SAVE_DESCRIPTION_CAPACITY 256

/** @brief The most bytes a thumbnail has: 16 MiB. */
#define TB_SAVE_MOST_THUMBNAIL_BYTES ((size_t)16 * 1024 * 1024)

/** @brief The most slots an autosave rotation has
 * (tb_save_games_options::autosave_count): 99. */
#define TB_SAVE_MOST_AUTOSAVES ((size_t)99)

/* ---------------------------------------------------------------------------
 * The primitive layer: a save store.
 * ------------------------------------------------------------------------- */

/** @brief A place of named slots. Opened by tb_save_store_open(); owned by
 * the caller; closed by tb_save_store_close(). */
typedef struct tb_save_store tb_save_store;

/**
 * @brief Give a storage's whole file.
 * @param context As the storage gave it. @param name The file's name: a
 * slot's name and an extension, with no directory.
 * @param maximum The most bytes to give.
 * @param[out] bytes The file's bytes, from tb_malloc(), which the store
 * frees; NULL for an empty file. Set on #TB_FS_OK only.
 * @param[out] length Their number.
 * @return #TB_FS_OK; #TB_FS_NOT_FOUND; #TB_FS_TOO_LARGE past `maximum`; or
 * what else went wrong.
 */
typedef tb_fs_result tb_save_storage_load_function(void *context, const char *name, size_t maximum,
                                                   void **bytes, size_t *length);

/**
 * @brief Put a whole file in place of the one of its name, in one step: a
 * reader finds the old file or the new one, never a part of either.
 * @param context As the storage gave it. @param name As for a load.
 * @param bytes The file. @param length Its bytes.
 * @return #TB_FS_OK; #TB_FS_NO_SPACE; or what else went wrong, with the old
 * file intact.
 */
typedef tb_fs_result tb_save_storage_store_function(void *context, const char *name,
                                                    const void *bytes, size_t length);

/** @brief Remove a file. @param context As the storage gave it.
 * @param name As for a load. @return #TB_FS_OK; #TB_FS_NOT_FOUND; or what
 * else went wrong. */
typedef tb_fs_result tb_save_storage_erase_function(void *context, const char *name);

/** @brief What a storage's listing calls for each file it has.
 * @param context As tb_save_storage_list_function was given it.
 * @param name The file's name, valid during the call. */
typedef void tb_save_storage_visit_function(void *context, const char *name);

/** @brief Name every file a storage has, in any order.
 * @param context As the storage gave it. @param visit Called for each file.
 * @param visit_context Given to `visit`.
 * @return #TB_FS_OK, or what went wrong. */
typedef tb_fs_result tb_save_storage_list_function(void *context,
                                                   tb_save_storage_visit_function *visit,
                                                   void *visit_context);

/** @brief Where a store keeps its files, when that is not a directory: a
 * console's save data, a cloud, or a test's memory. Every function is
 * required, and called on the thread that calls the store. */
typedef struct tb_save_storage
{
    tb_save_storage_load_function *load;   /**< Give a whole file. */
    tb_save_storage_store_function *store; /**< Replace a file in one step. */
    tb_save_storage_erase_function *erase; /**< Remove a file. */
    tb_save_storage_list_function *list;   /**< Name every file. */
    void *context;                         /**< Given to each. */
} tb_save_storage;

/** @brief How a store is opened. Zero-initialize, then say where it is: a
 * directory, an application's name, or a storage. */
typedef struct tb_save_store_options
{
    /** The directory the slots' files are in, as a native UTF-8 path; made
     * with its parents when it is missing. NULL for the application's own:
     * `saves` under its name in the user's data directory
     * (#TB_FS_USER_DATA). Copied. */
    const char *directory;
    /** The application's name, when `directory` is NULL: one path component,
     * such as "meadow". Copied. */
    const char *application;
    /** The save format version this program writes, and the newest it
     * reads: a save of a later version is #TB_SAVE_NEWER. 0 checks none,
     * and writes the version each record gives. */
    uint32_t version;
    /** The most bytes of a body; 0 is 256 MiB. */
    size_t maximum_bytes;
    /** Keep no backup: a write replaces the slot's file, and a damaged file
     * is #TB_SAVE_DAMAGED. */
    bool no_backup;
    /** Keep the files here instead of in a directory. The table is copied;
     * its context is borrowed until the store is closed. */
    const tb_save_storage *storage;
} tb_save_store_options;

/** @brief A slot's save, without its body: what a menu lists. */
typedef struct tb_save_info
{
    char slot[TB_SAVE_SLOT_CAPACITY]; /**< The slot's name. */
    /** How it stands, in a listing: #TB_SAVE_OK for one that can be read,
     * #TB_SAVE_DAMAGED or #TB_SAVE_NEWER for one that cannot. */
    tb_save_result state;
    uint32_t version; /**< The save format version it was written in. */
    /** Its place among the store's saves: greater is newer, whatever the
     * clock said when each was written. */
    uint64_t sequence;
    int64_t written_seconds; /**< When it was written: UTC seconds since 1970. */
    /** The caller's description, in UTF-8; "" for none. */
    char description[TB_SAVE_DESCRIPTION_CAPACITY];
    size_t thumbnail_bytes; /**< Bytes of its thumbnail; 0 for none. */
    size_t body_bytes;      /**< Bytes of its body. */
    /** The slot's newest file is damaged or gone: this is the save before
     * it, from the backup. */
    bool from_backup;
} tb_save_info;

/** @brief What to write in a slot. Zero-initialize, then give a body. */
typedef struct tb_save_record
{
    /** A short description for a menu, in UTF-8: "Chapter 3: the mill". At
     * most 255 bytes; NULL for none. */
    const char *description;
    uint32_t version;       /**< The save format version; 0 for the store's. */
    const void *thumbnail;  /**< A picture's bytes, in a format of the caller's; NULL for none. */
    size_t thumbnail_bytes; /**< At most #TB_SAVE_MOST_THUMBNAIL_BYTES. */
    const void *body;       /**< The save itself; NULL only at length zero. */
    size_t body_bytes;      /**< At most the store's limit. */
    /** When it was written, as UTC seconds since 1970; 0 for now. */
    int64_t written_seconds;
} tb_save_record;

/** @brief A save that was read. Zero-initialize; release with
 * tb_save_data_free(). */
typedef struct tb_save_data
{
    tb_save_info info;     /**< Its header. */
    const void *thumbnail; /**< `info.thumbnail_bytes` bytes, or NULL. */
    const void *body;      /**< `info.body_bytes` bytes, or NULL for an empty body. */
    void *bytes;           /**< Private: the file, which the two point into. */
} tb_save_data;

/**
 * @brief Open a store: a directory of slots, or a storage of the caller's.
 * @param options Required; where the store is.
 * @param[out] store Required; the store on #TB_SAVE_OK, for
 * tb_save_store_close(); NULL otherwise.
 * @return #TB_SAVE_OK; #TB_SAVE_INVALID without a directory, an application
 * or a storage, for an application's name that is not one path component,
 * or for a storage without a function; #TB_SAVE_ACCESS, #TB_SAVE_NO_SPACE or
 * #TB_SAVE_OS_ERROR when the directory cannot be made or read.
 * @par Errors Running out of memory ends the process.
 * @par Threading Thread-safe; stores are independent. Two stores on one
 * directory are not: the caller serializes them.
 */
TB_API tb_save_result tb_save_store_open(const tb_save_store_options *options,
                                         tb_save_store **store);

/** @brief Close a store. Its files stay. @param store The store, or NULL to
 * do nothing. */
TB_API void tb_save_store_close(tb_save_store *store);

/** @brief The directory a store's files are in, as a native UTF-8 path.
 * @param store Required.
 * @return The path, valid until the store is closed; "" for a store on a storage of the caller's.
 * Never NULL. */
TB_API const char *tb_save_store_directory(const tb_save_store *store);

/**
 * @brief Write a slot's save, in one step, keeping the save it replaces as
 * the slot's backup.
 * @param store Required. @param slot The slot's name: 1 to 64 of
 * `A-Z a-z 0-9 _ -`. @param record Required; what to write. Borrowed.
 * @param[out] info Optional; the header as written, on #TB_SAVE_OK.
 * @return #TB_SAVE_OK; #TB_SAVE_INVALID for a slot's name that is not one;
 * #TB_SAVE_TOO_LARGE for a description, a thumbnail or a body over its
 * limit; #TB_SAVE_NO_SPACE, #TB_SAVE_ACCESS or #TB_SAVE_OS_ERROR when the
 * storage refused. On any failure the slot holds what it held.
 */
TB_API tb_save_result tb_save_write(tb_save_store *store, const char *slot,
                                    const tb_save_record *record, tb_save_info *info);

/**
 * @brief Read a slot's save: its newest file, or its backup when the newest
 * is damaged or gone, which `data->info.from_backup` then says.
 * @param store Required. @param slot The slot's name.
 * @param[out] data Required, zero-initialized; the save on #TB_SAVE_OK, for
 * tb_save_data_free(). On #TB_SAVE_NEWER its `info` is filled and it owns
 * nothing; otherwise it is left zero.
 * @return #TB_SAVE_OK; #TB_SAVE_INVALID; #TB_SAVE_NOT_FOUND;
 * #TB_SAVE_DAMAGED; #TB_SAVE_NEWER; #TB_SAVE_TOO_LARGE for a file past the
 * store's limit; #TB_SAVE_ACCESS or #TB_SAVE_OS_ERROR.
 */
TB_API tb_save_result tb_save_read(tb_save_store *store, const char *slot, tb_save_data *data);

/**
 * @brief Read a slot's backup, the save before its newest, whatever state
 * the newest is in: for a player who asks for it.
 * @param store Required. @param slot The slot's name.
 * @param[out] data As tb_save_read(); `info.from_backup` is set.
 * @return As tb_save_read(); #TB_SAVE_NOT_FOUND when the slot has no backup.
 */
TB_API tb_save_result tb_save_read_backup(tb_save_store *store, const char *slot,
                                          tb_save_data *data);

/** @brief Release a save that was read, and zero it.
 * @param data The save, or NULL; one already zero is accepted. */
TB_API void tb_save_data_free(tb_save_data *data);

/**
 * @brief A slot's header, without keeping its body.
 * @param store Required. @param slot The slot's name.
 * @param[out] info Required; filled on #TB_SAVE_OK and #TB_SAVE_NEWER, with
 * `state` as returned.
 * @return As tb_save_read().
 */
TB_API tb_save_result tb_save_query(tb_save_store *store, const char *slot, tb_save_info *info);

/**
 * @brief List the store's slots, the newest first: what a load menu shows.
 * A slot whose save cannot be read is listed with why in its `state`.
 * @param store Required.
 * @param[out] infos Room for `capacity` headers; NULL only at capacity 0.
 * @param capacity Headers `infos` holds.
 * @return How many slots the store has, which may be more than `capacity`;
 * 0 when it has none, or its storage cannot be listed.
 */
TB_API size_t tb_save_list(tb_save_store *store, tb_save_info *infos, size_t capacity);

/**
 * @brief Remove a slot's save and its backup.
 * @param store Required. @param slot The slot's name.
 * @return #TB_SAVE_OK; #TB_SAVE_INVALID; #TB_SAVE_NOT_FOUND when the slot
 * had neither; #TB_SAVE_ACCESS or #TB_SAVE_OS_ERROR.
 */
TB_API tb_save_result tb_save_delete(tb_save_store *store, const char *slot);

/**
 * @brief Copy a slot's save to another slot, as tb_save_write() writes it:
 * the same body, description, thumbnail, version and time, as the store's
 * newest save.
 * @param store Required. @param from The slot to copy. @param to The slot
 * to write, whose save becomes its backup.
 * @return As tb_save_read() for `from`, then as tb_save_write() for `to`.
 */
TB_API tb_save_result tb_save_copy(tb_save_store *store, const char *from, const char *to);

/** @brief Whether a text is a slot's name: 1 to 64 of `A-Z a-z 0-9 _ -`.
 * @param slot A text, or NULL, which is not one.
 * @return true for a slot's name; false for any other text, and for NULL. */
TB_API bool tb_save_slot_valid(const char *slot);

/** @brief Name a result: "damaged". @param result Any value.
 * @return A string with static storage duration; "unknown result" for no result. Never NULL. */
TB_API const char *tb_save_result_name(tb_save_result result);

/* ---------------------------------------------------------------------------
 * The productivity layer: saved games as documents.
 * ------------------------------------------------------------------------- */

/** @brief A game's saves: a store, the format its saves are documents of,
 * an autosave rotation, and the writes under way. Opened by
 * tb_save_games_open(); owned by the caller; closed by
 * tb_save_games_close(). */
typedef struct tb_save_games tb_save_games;

/** @brief How a game's saves are opened. Zero-initialize, then give where
 * they are, a registry and a format. */
typedef struct tb_save_games_options
{
    /** Where the saves are; its `version` is not used, the format's is. */
    tb_save_store_options store;
    /** The registry the format is registered in, with its type and its
     * migrations. Borrowed until the saves are closed. Required. */
    const tb_data_registry *registry;
    /** The name of the registered format a save is a document of. Its
     * version is the saves' version. Copied. Required. */
    const char *format;
    /** Slots the autosave rotates through, from 1 to #TB_SAVE_MOST_AUTOSAVES;
     * 0 is 3. */
    size_t autosave_count;
    /** Run tb_save_games_begin_save()'s writes on a worker of this
     * scheduler. NULL runs them at once, on the caller's thread. Borrowed
     * until the saves are closed. */
    struct tb_jobs *jobs;
} tb_save_games_options;

/** @brief What a menu shows of a save, given when it is written. */
typedef struct tb_save_note
{
    const char *description; /**< As #tb_save_record's; NULL for none. */
    const void *thumbnail;   /**< As #tb_save_record's; NULL for none. */
    size_t thumbnail_bytes;  /**< Its bytes. */
} tb_save_note;

/** @brief Names a write that tb_save_games_begin_save() started. Zero names
 * none. */
typedef struct tb_save_ticket
{
    uint32_t slot;   /**< Where the saves keep the write; private. */
    uint32_t serial; /**< Which of the writes that have used it; 0 for none. */
} tb_save_ticket;

/**
 * @brief Open a game's saves: a store whose slots hold documents of one
 * registered format.
 * @param options Required.
 * @param[out] games Required; the saves on #TB_SAVE_OK, for tb_save_games_close(); NULL otherwise.
 * @return As tb_save_store_open(); #TB_SAVE_INVALID also without a registry,
 * for a format that is not registered in it or whose version is not from 1
 * to UINT32_MAX, or for an `autosave_count` above #TB_SAVE_MOST_AUTOSAVES.
 * @par Errors Running out of memory ends the process.
 */
TB_API tb_save_result tb_save_games_open(const tb_save_games_options *options,
                                         tb_save_games **games);

/** @brief Finish the writes under way, then close the saves and their
 * store. @param games The saves, or NULL to do nothing. */
TB_API void tb_save_games_close(tb_save_games *games);

/** @brief The store beneath, for the primitive layer's functions: to list
 * the slots, to delete one, or to copy one. While a write of
 * tb_save_games_begin_save() is under way the store is the worker's: wait
 * for it with tb_save_games_poll() first.
 * @param games Required.
 * @return The store; the saves', valid until they are closed. Never NULL. */
TB_API tb_save_store *tb_save_games_store(tb_save_games *games);

/**
 * @brief Save a document in a slot, and return when it is written. Its
 * primitives are tb_data_save() and tb_save_write().
 * @param games Required. @param slot The slot's name.
 * @param document Required; a document of the saves' format. Not kept.
 * @param note Optional; its description and thumbnail.
 * @return As tb_save_write(); #TB_SAVE_INVALID also for a document of
 * another format; #TB_SAVE_REFUSED for a document that cannot be written,
 * such as one holding a number that is not finite.
 */
TB_API tb_save_result tb_save_games_save(tb_save_games *games, const char *slot,
                                         const tb_data_document *document,
                                         const tb_save_note *note);

/**
 * @brief Load a slot's save as a document: read it, migrate it to the
 * format's version, and check it. Its primitives are tb_save_read() and
 * tb_data_load().
 * @param games Required. @param slot The slot's name.
 * @param[out] document Required; the document on #TB_SAVE_OK, for
 * tb_data_document_destroy(); NULL otherwise.
 * @param[out] info Optional; the save's header, on #TB_SAVE_OK,
 * #TB_SAVE_NEWER and #TB_SAVE_REFUSED: `from_backup` says the newest file
 * was damaged and the save before it was loaded.
 * @param diagnostics Optional; what the data model found is added to it.
 * @return As tb_save_read(); #TB_SAVE_REFUSED for a save whose file is whole
 * and whose values the data model refuses.
 */
TB_API tb_save_result tb_save_games_load(tb_save_games *games, const char *slot,
                                         tb_data_document **document, tb_save_info *info,
                                         tb_data_diagnostics *diagnostics);

/**
 * @brief Save a C structure in a slot, in one call: a new document of the
 * saves' format is filled from the structure by its table of members
 * (tb_data_struct_to_node()) and saved as tb_save_games_save() saves one.
 * The format's root type is the table, registered with
 * tb_data_add_members().
 * @param games Required. @param slot The slot's name.
 * @param members The structure's table; required. @param count Its rows.
 * @param object The structure; required. @param note Optional.
 * @return As tb_save_games_save(); #TB_SAVE_REFUSED also for a structure
 * that cannot be written, such as one whose text is not ended.
 */
TB_API tb_save_result tb_save_games_save_struct(tb_save_games *games, const char *slot,
                                                const tb_data_member *members, size_t count,
                                                const void *object, const tb_save_note *note);

/**
 * @brief Load a slot's save into a C structure, in one call: the save is
 * loaded as tb_save_games_load() loads one, migrated and checked, and its
 * values become the structure's (tb_data_struct_from_node()).
 * @param games Required. @param slot The slot's name.
 * @param members The structure's table; required. @param count Its rows.
 * @param[in,out] object The structure; required; unchanged unless #TB_SAVE_OK.
 * @param[out] info Optional; as tb_save_games_load().
 * @param diagnostics Optional; what the data model found, and the member
 * the structure could not hold, are added to it.
 * @return As tb_save_games_load(); #TB_SAVE_REFUSED also for a value the
 * structure cannot hold, such as text longer than its member.
 */
TB_API tb_save_result tb_save_games_load_struct(tb_save_games *games, const char *slot,
                                                const tb_data_member *members, size_t count,
                                                void *object, tb_save_info *info,
                                                tb_data_diagnostics *diagnostics);

/**
 * @brief Save a document in the autosave rotation: in the slot of
 * `autosave-1` to `autosave-N` that is empty or holds the oldest save, so
 * that the N newest autosaves are kept and a save is never written over a
 * newer one.
 * @param games Required. @param document As tb_save_games_save().
 * @param note Optional. @param[out] info Optional; the header as written,
 * with the slot it went to.
 * @return As tb_save_games_save().
 */
TB_API tb_save_result tb_save_games_autosave(tb_save_games *games, const tb_data_document *document,
                                             const tb_save_note *note, tb_save_info *info);

/**
 * @brief The save a "Continue" button loads: the newest slot that can be
 * read, autosaves included.
 * @param games Required. @param[out] info Required; its header on #TB_SAVE_OK.
 * @return #TB_SAVE_OK; #TB_SAVE_NOT_FOUND when no slot can be read.
 */
TB_API tb_save_result tb_save_games_continue(tb_save_games *games, tb_save_info *info);

/**
 * @brief Start saving a document, and return before it is written: the
 * document is turned to text now, on the calling thread, and the file is
 * written on a worker, in the order the writes were begun. The caller is
 * free to change the document at once.
 * @param games Required. @param slot The slot's name; NULL for the next
 * slot of the autosave rotation.
 * @param document As tb_save_games_save(). @param note Optional; copied.
 * @param[out] ticket Required; names the write, for tb_save_games_poll(),
 * on #TB_SAVE_OK; zero otherwise.
 * @return #TB_SAVE_OK when the write was begun; #TB_SAVE_INVALID,
 * #TB_SAVE_TOO_LARGE or #TB_SAVE_REFUSED when it could not be, as
 * tb_save_games_save() returns them. What the write itself came to is
 * tb_save_games_poll()'s to say.
 */
TB_API tb_save_result tb_save_games_begin_save(tb_save_games *games, const char *slot,
                                               const tb_data_document *document,
                                               const tb_save_note *note, tb_save_ticket *ticket);

/**
 * @brief Whether a write that was begun has finished, and what it came to.
 * It never waits.
 * @param games Required. @param ticket As tb_save_games_begin_save() gave it.
 * @param[out] result Required; the write's result once it has finished, as
 * tb_save_write() returns it. A ticket reports once: asked again, or one
 * that names no write, it is #TB_SAVE_INVALID.
 * @return True once the write has finished; false while it is under way,
 * with `result` untouched.
 */
TB_API bool tb_save_games_poll(tb_save_games *games, tb_save_ticket ticket, tb_save_result *result);

#endif
