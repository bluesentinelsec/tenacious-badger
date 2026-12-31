/* The save store: slots of the caller's bytes behind a header, written in
 * one step with the save before kept as a backup, and results that say what
 * was wrong. Most cases keep the files in memory, so that one can be
 * damaged or a write refused; one keeps them in a directory. */
#include "badger/checksum.h"
#include "badger/fs.h"
#include "badger/memory.h"
#include "badger/str.h"
#include "badger/test.h"
#include "save_fixture.h"

#include <string.h>

static tb_save_store *open_memory(memory_storage *storage, uint32_t version, bool no_backup)
{
    const tb_save_storage table = memory_storage_table(storage);
    const tb_save_store_options options = {
        .version = version, .no_backup = no_backup, .storage = &table};
    tb_save_store *store = NULL;

    TB_TEST_REQUIRE_UINT(tb_save_store_open(&options, &store), ==, TB_SAVE_OK);
    return store;
}

static void write_text(tb_save_store *store, const char *slot, const char *body)
{
    const tb_save_record record = {.body = body, .body_bytes = tb_str_length(body)};

    TB_TEST_REQUIRE_UINT(tb_save_write(store, slot, &record, NULL), ==, TB_SAVE_OK);
}

/* Read a slot and expect its body to be a text. */
static void expect_text(tb_save_store *store, const char *slot, const char *body, bool from_backup)
{
    tb_save_data data = TB_ZERO;

    TB_TEST_REQUIRE_UINT(tb_save_read(store, slot, &data), ==, TB_SAVE_OK);
    TB_TEST_REQUIRE_UINT(data.info.body_bytes, ==, tb_str_length(body));
    TB_TEST_EXPECT_BYTES(data.body, body, data.info.body_bytes);
    TB_TEST_EXPECT(data.info.from_backup == from_backup);
    tb_save_data_free(&data);
}

/* A slot holds what was written with it: the body, a description for a
 * menu, a thumbnail's bytes, the save's version and when it was written. */
TB_TEST(save_store, a_slot_reads_back_what_was_written_with_its_header)
{
    memory_storage storage = TB_ZERO;
    tb_save_store *const store = open_memory(&storage, 0, false);
    const unsigned char picture[] = {0x89, 'P', 'N', 'G', 0, 1, 2, 3};
    const tb_save_record record = {.description = "Chapter 3: the mill",
                                   .version = 7,
                                   .thumbnail = picture,
                                   .thumbnail_bytes = sizeof(picture),
                                   .body = "the body\0with a zero",
                                   .body_bytes = 20,
                                   .written_seconds = 1800000000};
    tb_save_info written = TB_ZERO;
    tb_save_info queried = TB_ZERO;
    tb_save_data data = TB_ZERO;

    TB_TEST_REQUIRE_UINT(tb_save_write(store, "slot-1", &record, &written), ==, TB_SAVE_OK);
    TB_TEST_EXPECT_STRING(written.slot, ==, "slot-1");
    TB_TEST_EXPECT_UINT(written.sequence, ==, 1);
    TB_TEST_REQUIRE_UINT(tb_save_read(store, "slot-1", &data), ==, TB_SAVE_OK);
    TB_TEST_EXPECT_STRING(data.info.slot, ==, "slot-1");
    TB_TEST_EXPECT_STRING(data.info.description, ==, "Chapter 3: the mill");
    TB_TEST_EXPECT_UINT(data.info.version, ==, 7);
    TB_TEST_EXPECT_UINT(data.info.sequence, ==, 1);
    TB_TEST_EXPECT_INT(data.info.written_seconds, ==, 1800000000);
    TB_TEST_REQUIRE_UINT(data.info.thumbnail_bytes, ==, sizeof(picture));
    TB_TEST_EXPECT_BYTES(data.thumbnail, picture, sizeof(picture));
    TB_TEST_REQUIRE_UINT(data.info.body_bytes, ==, 20);
    TB_TEST_EXPECT_BYTES(data.body, "the body\0with a zero", 20);
    TB_TEST_EXPECT(!data.info.from_backup);
    tb_save_data_free(&data);
    TB_TEST_EXPECT_POINTER(data.body, ==, NULL);
    tb_save_data_free(&data);
    tb_save_data_free(NULL);
    /* The header alone. */
    TB_TEST_REQUIRE_UINT(tb_save_query(store, "slot-1", &queried), ==, TB_SAVE_OK);
    TB_TEST_EXPECT_STRING(queried.description, ==, "Chapter 3: the mill");
    TB_TEST_EXPECT_UINT(queried.state, ==, TB_SAVE_OK);

    /* An empty save is a save; and one written without a time is written now. */
    TB_TEST_REQUIRE_UINT(tb_save_write(store, "empty", TB_TEMPORARY_ZERO(tb_save_record), &written),
                         ==, TB_SAVE_OK);
    TB_TEST_EXPECT(written.written_seconds > 1700000000);
    TB_TEST_REQUIRE_UINT(tb_save_read(store, "empty", &data), ==, TB_SAVE_OK);
    TB_TEST_EXPECT_UINT(data.info.body_bytes, ==, 0);
    TB_TEST_EXPECT_POINTER(data.body, ==, NULL);
    TB_TEST_EXPECT_STRING(data.info.description, ==, "");
    tb_save_data_free(&data);
    TB_TEST_EXPECT_STRING(tb_save_store_directory(store), ==, "");
    tb_save_store_close(store);
    tb_save_store_close(NULL);
    memory_storage_free(&storage);
}

/* The save a write replaces is kept, so that a newest file that is damaged
 * or gone costs the player one save and no more. */
TB_TEST(save_store, the_save_before_is_the_backup_a_damaged_file_falls_back_to)
{
    memory_storage storage = TB_ZERO;
    tb_save_store *const store = open_memory(&storage, 0, false);
    tb_save_data data = TB_ZERO;

    write_text(store, "slot-1", "first");
    TB_TEST_EXPECT_POINTER(memory_storage_find(&storage, "slot-1.save.bak"), ==, NULL);
    TB_TEST_EXPECT_UINT(tb_save_read_backup(store, "slot-1", &data), ==, TB_SAVE_NOT_FOUND);
    write_text(store, "slot-1", "second");
    expect_text(store, "slot-1", "second", false);
    /* The save before is there for a player who asks for it. */
    TB_TEST_REQUIRE_UINT(tb_save_read_backup(store, "slot-1", &data), ==, TB_SAVE_OK);
    TB_TEST_EXPECT_BYTES(data.body, "first", 5);
    TB_TEST_EXPECT(data.info.from_backup);
    tb_save_data_free(&data);

    /* One byte of the newest file is wrong: its checksum says so. */
    memory_file *const newest = memory_storage_find(&storage, "slot-1.save");
    TB_TEST_REQUIRE(newest != NULL);
    newest->bytes[newest->length - 1] ^= 0x01;
    expect_text(store, "slot-1", "first", true);
    tb_save_info info = TB_ZERO;
    TB_TEST_REQUIRE_UINT(tb_save_query(store, "slot-1", &info), ==, TB_SAVE_OK);
    TB_TEST_EXPECT(info.from_backup);

    /* Writing over a damaged file does not put it in the good backup's place. */
    write_text(store, "slot-1", "third");
    expect_text(store, "slot-1", "third", false);
    TB_TEST_REQUIRE_UINT(tb_save_read_backup(store, "slot-1", &data), ==, TB_SAVE_OK);
    TB_TEST_EXPECT_BYTES(data.body, "first", 5);
    tb_save_data_free(&data);

    /* The newest file is gone, as after a crash between two steps. */
    const tb_save_storage table = memory_storage_table(&storage);
    TB_TEST_REQUIRE_UINT(table.erase(table.context, "slot-1.save"), ==, TB_FS_OK);
    expect_text(store, "slot-1", "first", true);

    /* Both damaged: nothing can be read, and the result says which it is. */
    write_text(store, "slot-1", "fourth");
    memory_storage_find(&storage, "slot-1.save")->bytes[20] ^= 0x40;
    memory_storage_find(&storage, "slot-1.save.bak")->bytes[20] ^= 0x40;
    TB_TEST_EXPECT_UINT(tb_save_read(store, "slot-1", &data), ==, TB_SAVE_DAMAGED);
    TB_TEST_EXPECT_POINTER(data.bytes, ==, NULL);
    tb_save_store_close(store);
    memory_storage_free(&storage);
}

/* Keeping a backup is an option: without it a slot is one file. */
TB_TEST(save_store, without_backups_a_slot_is_one_file)
{
    memory_storage storage = TB_ZERO;
    tb_save_store *const store = open_memory(&storage, 0, true);
    tb_save_data data = TB_ZERO;

    write_text(store, "slot-1", "first");
    write_text(store, "slot-1", "second");
    TB_TEST_EXPECT_UINT(storage.count, ==, 1);
    expect_text(store, "slot-1", "second", false);
    memory_storage_find(&storage, "slot-1.save")->bytes[30] ^= 0x10;
    TB_TEST_EXPECT_UINT(tb_save_read(store, "slot-1", &data), ==, TB_SAVE_DAMAGED);
    tb_save_store_close(store);
    memory_storage_free(&storage);
}

/* A slot that has no save, and a name that is no slot's, are told apart. */
TB_TEST(save_store, a_missing_slot_and_a_name_that_is_not_one_are_told_apart)
{
    memory_storage storage = TB_ZERO;
    tb_save_store *const store = open_memory(&storage, 0, false);
    tb_save_data data = TB_ZERO;
    tb_save_info info = TB_ZERO;
    char long_name[80] = {0};

    memset(long_name, 'a', 65);
    TB_TEST_EXPECT_UINT(tb_save_read(store, "slot-1", &data), ==, TB_SAVE_NOT_FOUND);
    TB_TEST_EXPECT_UINT(tb_save_query(store, "slot-1", &info), ==, TB_SAVE_NOT_FOUND);
    TB_TEST_EXPECT_UINT(tb_save_delete(store, "slot-1"), ==, TB_SAVE_NOT_FOUND);
    TB_TEST_EXPECT_UINT(tb_save_read(store, "", &data), ==, TB_SAVE_INVALID);
    TB_TEST_EXPECT_UINT(tb_save_read(store, NULL, &data), ==, TB_SAVE_INVALID);
    TB_TEST_EXPECT_UINT(tb_save_read(store, "../escape", &data), ==, TB_SAVE_INVALID);
    TB_TEST_EXPECT_UINT(tb_save_write(store, "a b", TB_TEMPORARY_ZERO(tb_save_record), NULL), ==,
                        TB_SAVE_INVALID);
    TB_TEST_EXPECT_UINT(tb_save_write(store, long_name, TB_TEMPORARY_ZERO(tb_save_record), NULL),
                        ==, TB_SAVE_INVALID);
    TB_TEST_EXPECT_UINT(tb_save_delete(store, "a.b"), ==, TB_SAVE_INVALID);
    TB_TEST_EXPECT_UINT(tb_save_copy(store, "slot-1", "a/b"), ==, TB_SAVE_INVALID);
    TB_TEST_EXPECT_UINT(tb_save_copy(store, "slot-1", "slot-2"), ==, TB_SAVE_NOT_FOUND);
    long_name[64] = '\0';
    TB_TEST_EXPECT(tb_save_slot_valid(long_name));
    TB_TEST_EXPECT(tb_save_slot_valid("Slot_1-b"));
    TB_TEST_EXPECT(!tb_save_slot_valid("slot.1"));
    TB_TEST_EXPECT_UINT(storage.count, ==, 0);
    TB_TEST_EXPECT_STRING(tb_save_result_name(TB_SAVE_DAMAGED), ==, "damaged");
    TB_TEST_EXPECT_STRING(tb_save_result_name(TB_SAVE_NEWER), ==, "newer version");
    TB_TEST_EXPECT_STRING(tb_save_result_name(TB_SAVE_NO_SPACE), ==, "no space");
    TB_TEST_EXPECT_STRING(tb_save_result_name(TB_SAVE_NOT_FOUND), ==, "not found");
    TB_TEST_EXPECT_STRING(tb_save_result_name((tb_save_result)99), ==, "unknown result");
    tb_save_store_close(store);
    memory_storage_free(&storage);
}

/* A save from a newer version of the program is not damaged: the result
 * says what it is, with its header, so a menu can say "update the game". */
TB_TEST(save_store, a_save_of_a_newer_version_than_this_program_is_named_as_such)
{
    memory_storage storage = TB_ZERO;
    tb_save_store *const newer = open_memory(&storage, 3, false);
    tb_save_data data = TB_ZERO;
    tb_save_info info = TB_ZERO;
    tb_save_info written = TB_ZERO;
    tb_save_info listed[2] = TB_ZERO;

    /* Without a version of its own, a record is written in the store's. */
    TB_TEST_REQUIRE_UINT(
        tb_save_write(newer, "slot-1",
                      TB_TEMPORARY(tb_save_record, .description = "from the future", .body = "v3",
                                   .body_bytes = 2),
                      &written),
        ==, TB_SAVE_OK);
    TB_TEST_EXPECT_UINT(written.version, ==, 3);
    tb_save_store_close(newer);

    tb_save_store *const older = open_memory(&storage, 2, false);
    TB_TEST_EXPECT_UINT(tb_save_read(older, "slot-1", &data), ==, TB_SAVE_NEWER);
    TB_TEST_EXPECT_UINT(data.info.version, ==, 3);
    TB_TEST_EXPECT_STRING(data.info.description, ==, "from the future");
    TB_TEST_EXPECT_POINTER(data.body, ==, NULL);
    TB_TEST_EXPECT_POINTER(data.bytes, ==, NULL);
    TB_TEST_EXPECT_UINT(tb_save_query(older, "slot-1", &info), ==, TB_SAVE_NEWER);
    TB_TEST_EXPECT_UINT(info.state, ==, TB_SAVE_NEWER);
    TB_TEST_EXPECT_UINT(tb_save_list(older, listed, 2), ==, 1);
    TB_TEST_EXPECT_UINT(listed[0].state, ==, TB_SAVE_NEWER);
    TB_TEST_EXPECT_UINT(tb_save_copy(older, "slot-1", "slot-2"), ==, TB_SAVE_NEWER);
    tb_save_store_close(older);
    /* A store that checks no version reads any. */
    tb_save_store *const any = open_memory(&storage, 0, false);
    expect_text(any, "slot-1", "v3", false);
    tb_save_store_close(any);
    memory_storage_free(&storage);
}

/* A disk that is full is said to be, and the save before it is intact:
 * whichever of the write's two steps the disk refuses. */
TB_TEST(save_store, a_full_disk_is_reported_and_leaves_the_save_before_intact)
{
    memory_storage storage = TB_ZERO;
    tb_save_store *const store = open_memory(&storage, 0, false);
    const tb_save_record record = {.body = "second", .body_bytes = 6};
    tb_save_info info = TB_ZERO;

    write_text(store, "slot-1", "first");
    /* Refused while the save before is made the backup. */
    storage.refuse = TB_FS_NO_SPACE;
    TB_TEST_EXPECT_UINT(tb_save_write(store, "slot-1", &record, NULL), ==, TB_SAVE_NO_SPACE);
    storage.refuse = TB_FS_OK;
    expect_text(store, "slot-1", "first", false);
    /* Refused when the new file is put in place. */
    storage.refuse = TB_FS_NO_SPACE;
    storage.refuse_suffix = ".save";
    TB_TEST_EXPECT_UINT(tb_save_write(store, "slot-1", &record, NULL), ==, TB_SAVE_NO_SPACE);
    storage.refuse = TB_FS_ACCESS;
    TB_TEST_EXPECT_UINT(tb_save_write(store, "slot-1", &record, NULL), ==, TB_SAVE_ACCESS);
    storage.refuse = TB_FS_OS_ERROR;
    TB_TEST_EXPECT_UINT(tb_save_write(store, "slot-2", &record, NULL), ==, TB_SAVE_OS_ERROR);
    storage.refuse = TB_FS_OK;
    expect_text(store, "slot-1", "first", false);
    TB_TEST_EXPECT_UINT(tb_save_query(store, "slot-2", &info), ==, TB_SAVE_NOT_FOUND);
    /* A write that failed took no place in the order of the saves. */
    TB_TEST_REQUIRE_UINT(tb_save_write(store, "slot-1", &record, &info), ==, TB_SAVE_OK);
    TB_TEST_EXPECT_UINT(info.sequence, ==, 2);
    tb_save_store_close(store);
    memory_storage_free(&storage);
}

/* A listing is the newest first, whatever the clock said, with a slot that
 * cannot be read listed with why; files that are no slot's are passed by. */
TB_TEST(save_store, lists_the_slots_newest_first_each_with_its_state)
{
    memory_storage storage = TB_ZERO;
    tb_save_store *store = open_memory(&storage, 0, false);
    tb_save_info infos[8] = TB_ZERO;

    TB_TEST_EXPECT_UINT(tb_save_list(store, NULL, 0), ==, 0);
    /* Written in this order, with clocks that run backward. */
    TB_TEST_REQUIRE_UINT(
        tb_save_write(store, "b", TB_TEMPORARY(tb_save_record, .written_seconds = 3000), NULL), ==,
        TB_SAVE_OK);
    TB_TEST_REQUIRE_UINT(
        tb_save_write(store, "c", TB_TEMPORARY(tb_save_record, .written_seconds = 2000), NULL), ==,
        TB_SAVE_OK);
    TB_TEST_REQUIRE_UINT(
        tb_save_write(store, "a", TB_TEMPORARY(tb_save_record, .written_seconds = 1000), NULL), ==,
        TB_SAVE_OK);
    TB_TEST_REQUIRE(memory_storage_put(&storage, "notes.txt", "not a save", 10));
    TB_TEST_REQUIRE(memory_storage_put(&storage, "broken.save", "not a save either", 17));
    TB_TEST_REQUIRE(memory_storage_put(&storage, "bad name.save", "x", 1));
    TB_TEST_EXPECT_UINT(tb_save_list(store, infos, 2), ==, 4);
    TB_TEST_EXPECT_STRING(infos[0].slot, ==, "a");
    TB_TEST_EXPECT_STRING(infos[1].slot, ==, "c");
    TB_TEST_REQUIRE_UINT(tb_save_list(store, infos, 8), ==, 4);
    TB_TEST_EXPECT_STRING(infos[2].slot, ==, "b");
    TB_TEST_EXPECT_INT(infos[2].written_seconds, ==, 3000);
    TB_TEST_EXPECT_UINT(infos[2].state, ==, TB_SAVE_OK);
    TB_TEST_EXPECT_STRING(infos[3].slot, ==, "broken");
    TB_TEST_EXPECT_UINT(infos[3].state, ==, TB_SAVE_DAMAGED);
    tb_save_store_close(store);

    /* Another store on the same files goes on from their newest save. */
    store = open_memory(&storage, 0, false);
    tb_save_info written = TB_ZERO;
    TB_TEST_REQUIRE_UINT(tb_save_write(store, "d", TB_TEMPORARY_ZERO(tb_save_record), &written), ==,
                         TB_SAVE_OK);
    TB_TEST_EXPECT_UINT(written.sequence, ==, 4);
    TB_TEST_REQUIRE_UINT(tb_save_list(store, infos, 8), ==, 5);
    TB_TEST_EXPECT_STRING(infos[0].slot, ==, "d");
    tb_save_store_close(store);
    memory_storage_free(&storage);
}

/* A slot is copied to another, as a player keeps a save before a choice,
 * and deleted with its backup. */
TB_TEST(save_store, copies_a_slot_and_deletes_one_with_its_backup)
{
    memory_storage storage = TB_ZERO;
    tb_save_store *const store = open_memory(&storage, 0, false);
    const unsigned char picture[] = {1, 2, 3};
    tb_save_data data = TB_ZERO;
    tb_save_info info = TB_ZERO;

    TB_TEST_REQUIRE_UINT(
        tb_save_write(store, "slot-1",
                      TB_TEMPORARY(tb_save_record, .description = "Before the door", .version = 4,
                                   .thumbnail = picture, .thumbnail_bytes = 3, .body = "body",
                                   .body_bytes = 4, .written_seconds = 5000),
                      NULL),
        ==, TB_SAVE_OK);
    write_text(store, "slot-2", "old");
    TB_TEST_REQUIRE_UINT(tb_save_copy(store, "slot-1", "slot-2"), ==, TB_SAVE_OK);
    TB_TEST_REQUIRE_UINT(tb_save_read(store, "slot-2", &data), ==, TB_SAVE_OK);
    TB_TEST_EXPECT_STRING(data.info.description, ==, "Before the door");
    TB_TEST_EXPECT_UINT(data.info.version, ==, 4);
    TB_TEST_EXPECT_INT(data.info.written_seconds, ==, 5000);
    TB_TEST_EXPECT_BYTES(data.thumbnail, picture, 3);
    TB_TEST_EXPECT_BYTES(data.body, "body", 4);
    /* The copy is the store's newest save. */
    TB_TEST_EXPECT_UINT(data.info.sequence, ==, 3);
    tb_save_data_free(&data);
    /* What the copy replaced is its slot's backup. */
    TB_TEST_REQUIRE_UINT(tb_save_read_backup(store, "slot-2", &data), ==, TB_SAVE_OK);
    TB_TEST_EXPECT_BYTES(data.body, "old", 3);
    tb_save_data_free(&data);

    TB_TEST_EXPECT_UINT(tb_save_delete(store, "slot-2"), ==, TB_SAVE_OK);
    TB_TEST_EXPECT_UINT(tb_save_query(store, "slot-2", &info), ==, TB_SAVE_NOT_FOUND);
    TB_TEST_EXPECT_POINTER(memory_storage_find(&storage, "slot-2.save.bak"), ==, NULL);
    TB_TEST_EXPECT_UINT(tb_save_delete(store, "slot-2"), ==, TB_SAVE_NOT_FOUND);
    TB_TEST_EXPECT_UINT(tb_save_query(store, "slot-1", &info), ==, TB_SAVE_OK);
    tb_save_store_close(store);
    memory_storage_free(&storage);
}

/* What is over a limit is refused before anything is written. */
TB_TEST(save_store, refuses_what_is_over_its_limits)
{
    memory_storage storage = TB_ZERO;
    const tb_save_storage table = memory_storage_table(&storage);
    const tb_save_store_options options = {.maximum_bytes = 8, .storage = &table};
    tb_save_store *store = NULL;
    char description[300] = {0};

    TB_TEST_REQUIRE_UINT(tb_save_store_open(&options, &store), ==, TB_SAVE_OK);
    memset(description, 'd', 256);
    TB_TEST_EXPECT_UINT(tb_save_write(store, "slot-1",
                                      TB_TEMPORARY(tb_save_record, .description = description),
                                      NULL),
                        ==, TB_SAVE_TOO_LARGE);
    description[255] = '\0';
    TB_TEST_EXPECT_UINT(tb_save_write(store, "slot-1",
                                      TB_TEMPORARY(tb_save_record, .description = description),
                                      NULL),
                        ==, TB_SAVE_OK);
    TB_TEST_EXPECT_UINT(
        tb_save_write(store, "slot-2",
                      TB_TEMPORARY(tb_save_record, .body = "123456789", .body_bytes = 9), NULL),
        ==, TB_SAVE_TOO_LARGE);
    TB_TEST_EXPECT_UINT(
        tb_save_write(store, "slot-2",
                      TB_TEMPORARY(tb_save_record, .body = "12345678", .body_bytes = 8), NULL),
        ==, TB_SAVE_OK);
    TB_TEST_EXPECT_UINT(
        tb_save_write(store, "slot-3",
                      TB_TEMPORARY(tb_save_record, .thumbnail = description,
                                   .thumbnail_bytes = TB_SAVE_MOST_THUMBNAIL_BYTES + 1),
                      NULL),
        ==, TB_SAVE_TOO_LARGE);
    TB_TEST_EXPECT_POINTER(memory_storage_find(&storage, "slot-3.save"), ==, NULL);
    tb_save_store_close(store);
    memory_storage_free(&storage);
}

/* A file's bytes are untrusted: cut anywhere, or with a length that lies,
 * it is damaged, never a read past its end. */
TB_TEST(save_store, a_file_cut_short_or_with_lengths_that_lie_is_damaged)
{
    memory_storage storage = TB_ZERO;
    tb_save_store *const store = open_memory(&storage, 0, true);
    tb_save_data data = TB_ZERO;
    unsigned char copy[256] = {0};

    TB_TEST_REQUIRE_UINT(
        tb_save_write(store, "whole",
                      TB_TEMPORARY(tb_save_record, .description = "desc", .thumbnail = "th",
                                   .thumbnail_bytes = 2, .body = "body", .body_bytes = 4),
                      NULL),
        ==, TB_SAVE_OK);
    const memory_file *const whole = memory_storage_find(&storage, "whole.save");
    TB_TEST_REQUIRE(whole != NULL && whole->length == 66 && whole->length <= sizeof(copy));
    const size_t length = whole->length;
    memcpy(copy, whole->bytes, length);
    for (size_t cut = 0; cut < length; cut++)
    {
        TB_TEST_REQUIRE(memory_storage_put(&storage, "cut.save", copy, cut));
        TB_TEST_CONTEXT("cut at %zu", cut);
        TB_TEST_EXPECT_UINT(tb_save_read(store, "cut", &data), ==, TB_SAVE_DAMAGED);
    }
    /* Every byte matters: none can change unseen. */
    for (size_t at = 0; at < length; at++)
    {
        copy[at] ^= 0x80;
        TB_TEST_REQUIRE(memory_storage_put(&storage, "bent.save", copy, length));
        TB_TEST_CONTEXT("byte %zu", at);
        TB_TEST_EXPECT_UINT(tb_save_read(store, "bent", &data), ==, TB_SAVE_DAMAGED);
        copy[at] ^= 0x80;
    }
    /* A file of a later layout, whole by its checksum, is a newer file and
     * not a damaged one: bytes 8 to 11 are the layout's version, and 12 to
     * 15 the CRC-32 of every other byte. */
    copy[8] = 2;
    const uint32_t checksum = tb_crc32_update(tb_crc32(copy, 12), copy + 16, length - 16);
    copy[12] = (unsigned char)checksum;
    copy[13] = (unsigned char)(checksum >> 8);
    copy[14] = (unsigned char)(checksum >> 16);
    copy[15] = (unsigned char)(checksum >> 24);
    TB_TEST_REQUIRE(memory_storage_put(&storage, "later.save", copy, length));
    TB_TEST_EXPECT_UINT(tb_save_read(store, "later", &data), ==, TB_SAVE_NEWER);
    /* And bytes after the end are not part of a save. */
    TB_TEST_REQUIRE(memory_storage_put(&storage, "long.save", copy, length + 1));
    TB_TEST_EXPECT_UINT(tb_save_read(store, "long", &data), ==, TB_SAVE_DAMAGED);
    tb_save_store_close(store);
    memory_storage_free(&storage);
}

/* A store says where it is: a directory, an application's name, or a
 * storage; and refuses one with none of them, or a name that would leave
 * the user's data directory. */
TB_TEST(save_store, opening_needs_a_place_and_refuses_a_name_that_escapes)
{
    const tb_save_storage broken = {0};
    tb_save_store *store = NULL;

    TB_TEST_EXPECT_UINT(tb_save_store_open(TB_TEMPORARY_ZERO(tb_save_store_options), &store), ==,
                        TB_SAVE_INVALID);
    TB_TEST_EXPECT_POINTER(store, ==, NULL);
    TB_TEST_EXPECT_UINT(
        tb_save_store_open(TB_TEMPORARY(tb_save_store_options, .application = "../other"), &store),
        ==, TB_SAVE_INVALID);
    TB_TEST_EXPECT_UINT(
        tb_save_store_open(TB_TEMPORARY(tb_save_store_options, .application = ".."), &store), ==,
        TB_SAVE_INVALID);
    TB_TEST_EXPECT_UINT(
        tb_save_store_open(TB_TEMPORARY(tb_save_store_options, .application = ""), &store), ==,
        TB_SAVE_INVALID);
    TB_TEST_EXPECT_UINT(
        tb_save_store_open(TB_TEMPORARY(tb_save_store_options, .directory = ""), &store), ==,
        TB_SAVE_INVALID);
    TB_TEST_EXPECT_UINT(
        tb_save_store_open(TB_TEMPORARY(tb_save_store_options, .storage = &broken), &store), ==,
        TB_SAVE_INVALID);
    TB_TEST_EXPECT_POINTER(store, ==, NULL);
}

/* By default a store is a directory, made when it is missing, with a file
 * and a backup for each slot, written in one step by tb_fs_replace_file(). */
TB_TEST(save_store, keeps_its_slots_as_files_of_a_directory_it_makes)
{
    char root[512] = {0};
    char directory[600] = {0};
    char file[700] = {0};
    size_t required = 0;
    tb_save_store *store = NULL;
    tb_save_info infos[4] = TB_ZERO;
    tb_fs_info found = TB_ZERO;

    TB_TEST_REQUIRE_UINT(tb_fs_temp_directory(TB_LITERAL(tb_path_view){0}, root, sizeof(root)), ==,
                         TB_FS_OK);
    TB_TEST_REQUIRE_UINT(
        tb_path_join(tb_fs_native_style(), TB_LITERAL(tb_path_view){root, tb_str_length(root)},
                     TB_LITERAL(tb_path_view){"saves", 5}, directory, sizeof(directory), &required),
        ==, TB_PATH_OK);
    TB_TEST_REQUIRE_UINT(
        tb_save_store_open(TB_TEMPORARY(tb_save_store_options, .directory = directory), &store), ==,
        TB_SAVE_OK);
    TB_TEST_EXPECT_STRING(tb_save_store_directory(store), ==, directory);
    write_text(store, "slot-1", "first");
    write_text(store, "slot-1", "second");
    write_text(store, "slot-2", "other");
    tb_save_store_close(store);

    TB_TEST_REQUIRE_UINT(
        tb_save_store_open(TB_TEMPORARY(tb_save_store_options, .directory = directory), &store), ==,
        TB_SAVE_OK);
    expect_text(store, "slot-1", "second", false);
    TB_TEST_REQUIRE_UINT(tb_save_list(store, infos, 4), ==, 2);
    TB_TEST_EXPECT_STRING(infos[0].slot, ==, "slot-2");
    TB_TEST_EXPECT_STRING(infos[1].slot, ==, "slot-1");
    /* The newest file is cut to nothing, as a loss of power can leave it. */
    TB_TEST_REQUIRE_UINT(tb_path_join(tb_fs_native_style(),
                                      TB_LITERAL(tb_path_view){directory, tb_str_length(directory)},
                                      TB_LITERAL(tb_path_view){"slot-1.save", 11}, file,
                                      sizeof(file), &required),
                         ==, TB_PATH_OK);
    TB_TEST_REQUIRE_UINT(tb_fs_query(TB_LITERAL(tb_path_view){file, tb_str_length(file)}, &found),
                         ==, TB_FS_OK);
    TB_TEST_REQUIRE_UINT(
        tb_fs_write_file(TB_LITERAL(tb_path_view){file, tb_str_length(file)}, NULL, 0), ==,
        TB_FS_OK);
    expect_text(store, "slot-1", "first", true);
    TB_TEST_EXPECT_UINT(tb_save_delete(store, "slot-1"), ==, TB_SAVE_OK);
    TB_TEST_EXPECT_UINT(tb_save_delete(store, "slot-2"), ==, TB_SAVE_OK);
    TB_TEST_EXPECT_UINT(tb_save_list(store, NULL, 0), ==, 0);
    tb_save_store_close(store);
    TB_TEST_EXPECT_UINT(tb_fs_remove(TB_LITERAL(tb_path_view){directory, tb_str_length(directory)}),
                        ==, TB_FS_OK);
    TB_TEST_EXPECT_UINT(tb_fs_remove(TB_LITERAL(tb_path_view){root, tb_str_length(root)}), ==,
                        TB_FS_OK);
}
