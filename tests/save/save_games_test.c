/* Saved games as documents: a save is a document of a registered format,
 * so an old save migrates when it is loaded; an autosave rotates through
 * its slots; "continue" is the newest slot that can be read; and a write
 * runs on a worker and is polled. The files are kept in memory. */
#include "badger/jobs.h"
#include "badger/memory.h"
#include "badger/str.h"
#include "badger/test.h"
#include "save_fixture.h"

#include <math.h>
#include <string.h>

/* Version 1 of the format called the level a "stage". */
static void rename_stage(tb_data_check *check, tb_data_node *root, void *context)
{
    (void)check;
    (void)context;
    (void)tb_data_rename(root, "stage", "level");
}

/* A registry with the game's save format, at version 2, and another format
 * that is not a save. */
static tb_data_registry *game_registry(void)
{
    tb_data_registry *const registry = tb_data_registry_create(NULL);
    tb_data_type *state = NULL;
    tb_data_type *other = NULL;

    TB_TEST_REQUIRE_UINT(
        tb_data_define_type(registry, TB_TEMPORARY(tb_data_type_info, .name = "state"), &state), ==,
        TB_DATA_OK);
    TB_TEST_REQUIRE_UINT(tb_data_add_field(state, TB_TEMPORARY(tb_data_field_info, .name = "level",
                                                               .kind = TB_DATA_KIND_INT)),
                         ==, TB_DATA_OK);
    TB_TEST_REQUIRE_UINT(tb_data_add_field(state, TB_TEMPORARY(tb_data_field_info, .name = "hero",
                                                               .kind = TB_DATA_KIND_STRING)),
                         ==, TB_DATA_OK);
    TB_TEST_REQUIRE_UINT(tb_data_add_field(state, TB_TEMPORARY(tb_data_field_info, .name = "health",
                                                               .kind = TB_DATA_KIND_FLOAT)),
                         ==, TB_DATA_OK);
    TB_TEST_REQUIRE_UINT(
        tb_data_define_format(registry, TB_TEMPORARY(tb_data_format_info, .name = "test-save",
                                                     .version = 2, .root_type = "state")),
        ==, TB_DATA_OK);
    TB_TEST_REQUIRE_UINT(tb_data_add_migration(registry, "test-save", 1, rename_stage, NULL), ==,
                         TB_DATA_OK);
    TB_TEST_REQUIRE_UINT(
        tb_data_define_type(registry, TB_TEMPORARY(tb_data_type_info, .name = "other"), &other), ==,
        TB_DATA_OK);
    TB_TEST_REQUIRE_UINT(
        tb_data_define_format(registry, TB_TEMPORARY(tb_data_format_info, .name = "test-other",
                                                     .version = 1, .root_type = "other")),
        ==, TB_DATA_OK);
    return registry;
}

static tb_save_games *open_games(memory_storage *storage, const tb_data_registry *registry,
                                 size_t autosaves, struct tb_jobs *jobs)
{
    const tb_save_storage table = memory_storage_table(storage);
    const tb_save_games_options options = {.store = {.storage = &table},
                                           .registry = registry,
                                           .format = "test-save",
                                           .autosave_count = autosaves,
                                           .jobs = jobs};
    tb_save_games *games = NULL;

    TB_TEST_REQUIRE_UINT(tb_save_games_open(&options, &games), ==, TB_SAVE_OK);
    return games;
}

/* A new document of the save format at a level. */
static tb_data_document *state_at(const tb_data_registry *registry, int64_t level)
{
    tb_data_document *document = NULL;

    TB_TEST_REQUIRE_UINT(tb_data_document_create(registry, "test-save", &document), ==, TB_DATA_OK);
    tb_data_set_int(tb_data_get(tb_data_root(document), "level"), level);
    tb_data_set_string(tb_data_get(tb_data_root(document), "hero"), "Brock", 5);
    tb_data_set_float(tb_data_get(tb_data_root(document), "health"), 0.5);
    return document;
}

/* Load a slot and give its level; -1 when it does not load. */
static int64_t level_of(tb_save_games *games, const char *slot)
{
    tb_data_document *document = NULL;
    int64_t level = -1;

    if (tb_save_games_load(games, slot, &document, NULL, NULL) == TB_SAVE_OK)
    {
        level = tb_data_int(tb_data_get(tb_data_root(document), "level"));
    }
    tb_data_document_destroy(document);
    return level;
}

/* The productivity target: a game's state is saved in one call and loaded
 * in one, with what a menu shows of it. */
TB_TEST(save_games, saves_a_document_in_one_call_and_loads_it_in_one)
{
    memory_storage storage = TB_ZERO;
    tb_data_registry *const registry = game_registry();
    tb_save_games *const games = open_games(&storage, registry, 0, NULL);
    tb_data_document *const document = state_at(registry, 7);
    tb_data_document *loaded = NULL;
    tb_save_info info = TB_ZERO;

    TB_TEST_REQUIRE_UINT(tb_save_games_save(games, "slot-1", document,
                                            TB_TEMPORARY(tb_save_note, .description = "The mill",
                                                         .thumbnail = "png", .thumbnail_bytes = 3)),
                         ==, TB_SAVE_OK);
    TB_TEST_REQUIRE_UINT(tb_save_games_load(games, "slot-1", &loaded, &info, NULL), ==, TB_SAVE_OK);
    TB_TEST_REQUIRE(loaded != NULL);
    TB_TEST_EXPECT_INT(tb_data_int(tb_data_get(tb_data_root(loaded), "level")), ==, 7);
    TB_TEST_EXPECT_STRING(tb_data_string(tb_data_get(tb_data_root(loaded), "hero"), NULL), ==,
                          "Brock");
    TB_TEST_EXPECT_FLOAT(tb_data_float(tb_data_get(tb_data_root(loaded), "health")), ==, 0.5);
    TB_TEST_EXPECT_STRING(info.slot, ==, "slot-1");
    TB_TEST_EXPECT_STRING(info.description, ==, "The mill");
    TB_TEST_EXPECT_UINT(info.thumbnail_bytes, ==, 3);
    /* A save's version is its format's. */
    TB_TEST_EXPECT_UINT(info.version, ==, 2);
    TB_TEST_EXPECT(!info.from_backup);
    tb_data_document_destroy(loaded);

    /* A slot that has no save, and a name that is not one. */
    TB_TEST_EXPECT_UINT(tb_save_games_load(games, "slot-9", &loaded, NULL, NULL), ==,
                        TB_SAVE_NOT_FOUND);
    TB_TEST_EXPECT_POINTER(loaded, ==, NULL);
    TB_TEST_EXPECT_UINT(tb_save_games_save(games, "slot 1", document, NULL), ==, TB_SAVE_INVALID);
    /* The primitive layer is in reach: the store lists what was saved. */
    TB_TEST_EXPECT_UINT(tb_save_list(tb_save_games_store(games), NULL, 0), ==, 1);
    tb_data_document_destroy(document);
    tb_save_games_close(games);
    tb_save_games_close(NULL);
    tb_data_registry_destroy(registry);
    memory_storage_free(&storage);
}

/* A save written by an older version of the game is migrated when it is
 * loaded, by the migrations its format registered: the player's old saves
 * go on working. */
TB_TEST(save_games, an_old_save_is_migrated_when_it_is_loaded)
{
    static const char old[] =
        "{\"format\": \"test-save\", \"version\": 1, \"stage\": 4, \"hero\": \"Ada\"}";
    memory_storage storage = TB_ZERO;
    tb_data_registry *const registry = game_registry();
    tb_save_games *const games = open_games(&storage, registry, 0, NULL);
    tb_data_document *loaded = NULL;
    tb_save_info info = TB_ZERO;

    /* As version 1 of the game wrote it, through the store beneath. */
    TB_TEST_REQUIRE_UINT(tb_save_write(tb_save_games_store(games), "slot-1",
                                       TB_TEMPORARY(tb_save_record, .version = 1, .body = old,
                                                    .body_bytes = sizeof(old) - 1),
                                       NULL),
                         ==, TB_SAVE_OK);
    TB_TEST_REQUIRE_UINT(tb_save_games_load(games, "slot-1", &loaded, &info, NULL), ==, TB_SAVE_OK);
    TB_TEST_EXPECT_UINT(info.version, ==, 1);
    TB_TEST_EXPECT_INT(tb_data_document_file_version(loaded), ==, 1);
    /* "stage" became "level", and what version 1 did not have is its default. */
    TB_TEST_EXPECT_INT(tb_data_int(tb_data_get(tb_data_root(loaded), "level")), ==, 4);
    TB_TEST_EXPECT_POINTER(tb_data_get(tb_data_root(loaded), "stage"), ==, NULL);
    TB_TEST_EXPECT_STRING(tb_data_string(tb_data_get(tb_data_root(loaded), "hero"), NULL), ==,
                          "Ada");
    TB_TEST_EXPECT_FLOAT(tb_data_float(tb_data_get(tb_data_root(loaded), "health")), ==, 0.0);
    /* Saved again, it is a save of the current version. */
    TB_TEST_REQUIRE_UINT(tb_save_games_save(games, "slot-1", loaded, NULL), ==, TB_SAVE_OK);
    tb_data_document_destroy(loaded);
    TB_TEST_REQUIRE_UINT(tb_save_games_load(games, "slot-1", &loaded, &info, NULL), ==, TB_SAVE_OK);
    TB_TEST_EXPECT_UINT(info.version, ==, 2);
    TB_TEST_EXPECT_INT(tb_data_document_file_version(loaded), ==, 2);
    TB_TEST_EXPECT_INT(tb_data_int(tb_data_get(tb_data_root(loaded), "level")), ==, 4);
    tb_data_document_destroy(loaded);
    tb_save_games_close(games);
    tb_data_registry_destroy(registry);
    memory_storage_free(&storage);
}

/* What cannot be loaded says which it is: a save from a newer version of
 * the game, a file that is damaged, and a whole file whose values the data
 * model refuses, with the diagnostics that name them. */
TB_TEST(save_games, a_save_that_cannot_be_loaded_says_which_it_is)
{
    static const char future[] = "{\"format\": \"test-save\", \"version\": 3, \"level\": 1}";
    static const char wrong[] = "{\"format\": \"test-save\", \"version\": 2, \"level\": \"high\"}";
    memory_storage storage = TB_ZERO;
    tb_data_registry *const registry = game_registry();
    tb_save_games *const games = open_games(&storage, registry, 0, NULL);
    tb_save_store *const store = tb_save_games_store(games);
    tb_data_diagnostics *const diagnostics = tb_data_diagnostics_create();
    tb_data_document *document = state_at(registry, 5);
    tb_data_document *loaded = NULL;
    tb_save_info info = TB_ZERO;

    TB_TEST_REQUIRE_UINT(tb_save_write(store, "future",
                                       TB_TEMPORARY(tb_save_record, .version = 3, .body = future,
                                                    .body_bytes = sizeof(future) - 1),
                                       NULL),
                         ==, TB_SAVE_OK);
    TB_TEST_EXPECT_UINT(tb_save_games_load(games, "future", &loaded, &info, diagnostics), ==,
                        TB_SAVE_NEWER);
    TB_TEST_EXPECT_POINTER(loaded, ==, NULL);
    TB_TEST_EXPECT_UINT(info.version, ==, 3);
    TB_TEST_EXPECT_UINT(info.state, ==, TB_SAVE_NEWER);
    TB_TEST_EXPECT_UINT(tb_data_diagnostics_count(diagnostics), ==, 0);

    TB_TEST_REQUIRE_UINT(tb_save_write(store, "wrong",
                                       TB_TEMPORARY(tb_save_record, .version = 2, .body = wrong,
                                                    .body_bytes = sizeof(wrong) - 1),
                                       NULL),
                         ==, TB_SAVE_OK);
    TB_TEST_EXPECT_UINT(tb_save_games_load(games, "wrong", &loaded, &info, diagnostics), ==,
                        TB_SAVE_REFUSED);
    TB_TEST_EXPECT_POINTER(loaded, ==, NULL);
    TB_TEST_EXPECT_UINT(info.state, ==, TB_SAVE_REFUSED);
    TB_TEST_REQUIRE(tb_data_diagnostics_errors(diagnostics) > 0);
    tb_data_diagnostic first = TB_ZERO;
    tb_data_diagnostics_at(diagnostics, 0, &first);
    TB_TEST_EXPECT_STRING(first.file, ==, "wrong");
    TB_TEST_EXPECT_STRING(first.path, ==, "$.level");

    /* A damaged newest file loads the save before it, and says so. */
    TB_TEST_REQUIRE_UINT(tb_save_games_save(games, "slot-1", document, NULL), ==, TB_SAVE_OK);
    tb_data_set_int(tb_data_get(tb_data_root(document), "level"), 6);
    TB_TEST_REQUIRE_UINT(tb_save_games_save(games, "slot-1", document, NULL), ==, TB_SAVE_OK);
    memory_storage_find(&storage, "slot-1.save")->bytes[60] ^= 0x04;
    TB_TEST_REQUIRE_UINT(tb_save_games_load(games, "slot-1", &loaded, &info, NULL), ==, TB_SAVE_OK);
    TB_TEST_EXPECT(info.from_backup);
    TB_TEST_EXPECT_INT(tb_data_int(tb_data_get(tb_data_root(loaded), "level")), ==, 5);
    tb_data_document_destroy(loaded);
    memory_storage_find(&storage, "slot-1.save.bak")->bytes[60] ^= 0x04;
    TB_TEST_EXPECT_UINT(tb_save_games_load(games, "slot-1", &loaded, NULL, NULL), ==,
                        TB_SAVE_DAMAGED);

    /* A document that is not of the saves' format, or cannot be written. */
    tb_data_document *other = NULL;
    TB_TEST_REQUIRE_UINT(tb_data_document_create(registry, "test-other", &other), ==, TB_DATA_OK);
    TB_TEST_EXPECT_UINT(tb_save_games_save(games, "slot-2", other, NULL), ==, TB_SAVE_INVALID);
    tb_data_document_destroy(other);
    tb_data_set_float(tb_data_get(tb_data_root(document), "health"), (double)INFINITY);
    TB_TEST_EXPECT_UINT(tb_save_games_save(games, "slot-2", document, NULL), ==, TB_SAVE_REFUSED);
    TB_TEST_EXPECT_POINTER(memory_storage_find(&storage, "slot-2.save"), ==, NULL);

    tb_data_document_destroy(document);
    tb_data_diagnostics_destroy(diagnostics);
    tb_save_games_close(games);
    tb_data_registry_destroy(registry);
    memory_storage_free(&storage);
}

/* Saves are of one registered format: without it, or without a registry,
 * nothing is opened. */
TB_TEST(save_games, opening_needs_a_registered_format)
{
    memory_storage storage = TB_ZERO;
    const tb_save_storage table = memory_storage_table(&storage);
    tb_data_registry *const registry = game_registry();
    tb_save_games_options options = {
        .store = {.storage = &table}, .registry = registry, .format = "test-absent"};
    tb_save_games *games = NULL;

    TB_TEST_EXPECT_UINT(tb_save_games_open(&options, &games), ==, TB_SAVE_INVALID);
    TB_TEST_EXPECT_POINTER(games, ==, NULL);
    options.format = NULL;
    TB_TEST_EXPECT_UINT(tb_save_games_open(&options, &games), ==, TB_SAVE_INVALID);
    options.format = "test-save";
    options.registry = NULL;
    TB_TEST_EXPECT_UINT(tb_save_games_open(&options, &games), ==, TB_SAVE_INVALID);
    options.registry = registry;
    options.store = TB_LITERAL(tb_save_store_options){0};
    TB_TEST_EXPECT_UINT(tb_save_games_open(&options, &games), ==, TB_SAVE_INVALID);
    TB_TEST_EXPECT_POINTER(games, ==, NULL);

    /* The rotation's limit is public, so a caller can check against it. */
    options.store = TB_LITERAL(tb_save_store_options){.storage = &table};
    options.autosave_count = TB_SAVE_MOST_AUTOSAVES + 1;
    TB_TEST_EXPECT_UINT(tb_save_games_open(&options, &games), ==, TB_SAVE_INVALID);
    TB_TEST_EXPECT_POINTER(games, ==, NULL);
    options.autosave_count = TB_SAVE_MOST_AUTOSAVES;
    TB_TEST_REQUIRE_UINT(tb_save_games_open(&options, &games), ==, TB_SAVE_OK);
    tb_save_games_close(games);
    tb_data_registry_destroy(registry);
}

/* An autosave goes to the slot that is empty or holds the oldest save, so
 * the N newest are kept and none is written over a newer one; "continue"
 * is the newest save that can be read, whichever slot it is in. */
TB_TEST(save_games, autosaves_rotate_and_continue_finds_the_newest)
{
    memory_storage storage = TB_ZERO;
    tb_data_registry *const registry = game_registry();
    tb_save_games *games = open_games(&storage, registry, 2, NULL);
    tb_save_info info = TB_ZERO;

    TB_TEST_EXPECT_UINT(tb_save_games_continue(games, &info), ==, TB_SAVE_NOT_FOUND);
    for (int64_t level = 1; level <= 3; level++)
    {
        tb_data_document *const document = state_at(registry, level);
        TB_TEST_REQUIRE_UINT(tb_save_games_autosave(games, document, NULL, &info), ==, TB_SAVE_OK);
        tb_data_document_destroy(document);
    }
    /* The third went where the first was. */
    TB_TEST_EXPECT_STRING(info.slot, ==, "autosave-1");
    TB_TEST_EXPECT_INT(level_of(games, "autosave-1"), ==, 3);
    TB_TEST_EXPECT_INT(level_of(games, "autosave-2"), ==, 2);
    TB_TEST_EXPECT_INT(level_of(games, "autosave-3"), ==, -1);
    TB_TEST_REQUIRE_UINT(tb_save_games_continue(games, &info), ==, TB_SAVE_OK);
    TB_TEST_EXPECT_STRING(info.slot, ==, "autosave-1");

    /* A save the player made by hand is newer than any autosave. */
    tb_data_document *document = state_at(registry, 9);
    TB_TEST_REQUIRE_UINT(tb_save_games_save(games, "slot-1", document, NULL), ==, TB_SAVE_OK);
    tb_data_document_destroy(document);
    TB_TEST_REQUIRE_UINT(tb_save_games_continue(games, &info), ==, TB_SAVE_OK);
    TB_TEST_EXPECT_STRING(info.slot, ==, "slot-1");
    tb_save_games_close(games);

    /* The game is started again: the rotation goes on from the oldest. */
    games = open_games(&storage, registry, 2, NULL);
    document = state_at(registry, 4);
    TB_TEST_REQUIRE_UINT(tb_save_games_autosave(games, document, NULL, &info), ==, TB_SAVE_OK);
    tb_data_document_destroy(document);
    TB_TEST_EXPECT_STRING(info.slot, ==, "autosave-2");
    TB_TEST_EXPECT_INT(level_of(games, "autosave-1"), ==, 3);
    TB_TEST_EXPECT_INT(level_of(games, "autosave-2"), ==, 4);

    /* The newest save is from a newer game, and cannot be read: "continue"
     * is the newest that can. */
    TB_TEST_REQUIRE_UINT(
        tb_save_write(tb_save_games_store(games), "slot-2",
                      TB_TEMPORARY(tb_save_record, .version = 3, .body = "{}", .body_bytes = 2),
                      NULL),
        ==, TB_SAVE_OK);
    TB_TEST_REQUIRE_UINT(tb_save_games_continue(games, &info), ==, TB_SAVE_OK);
    TB_TEST_EXPECT_STRING(info.slot, ==, "autosave-2");
    tb_save_games_close(games);
    tb_data_registry_destroy(registry);
    memory_storage_free(&storage);
}

/* A write runs on a worker while the game goes on, and is polled for its
 * result. The document is turned to text when the write is begun, so the
 * game changes it at once; writes land in the order they were begun. */
TB_TEST(save_games, a_write_runs_on_a_worker_and_is_polled)
{
    memory_storage storage = TB_ZERO;
    tb_data_registry *const registry = game_registry();
    tb_jobs *const jobs = tb_jobs_create(TB_TEMPORARY(tb_jobs_options, .worker_count = 2));
    tb_save_games *const games = open_games(&storage, registry, 2, jobs);
    tb_data_document *const document = state_at(registry, 1);
    tb_save_ticket tickets[3] = TB_ZERO;
    tb_save_result result = TB_SAVE_REFUSED;
    tb_save_data backup = TB_ZERO;

    for (int64_t level = 1; level <= 3; level++)
    {
        tb_data_set_int(tb_data_get(tb_data_root(document), "level"), level);
        TB_TEST_REQUIRE_UINT(
            tb_save_games_begin_save(games, "slot-1", document,
                                     TB_TEMPORARY(tb_save_note, .description = "Autumn"),
                                     &tickets[level - 1]),
            ==, TB_SAVE_OK);
        TB_TEST_EXPECT(tickets[level - 1].serial != 0);
    }
    /* Changed after the last write was begun: not what was saved. */
    tb_data_set_int(tb_data_get(tb_data_root(document), "level"), 99);
    tb_jobs_wait_all(jobs);
    for (size_t index = 0; index < 3; index++)
    {
        result = TB_SAVE_REFUSED;
        TB_TEST_REQUIRE(tb_save_games_poll(games, tickets[index], &result));
        TB_TEST_EXPECT_UINT(result, ==, TB_SAVE_OK);
    }
    /* A ticket reports once. */
    TB_TEST_EXPECT(tb_save_games_poll(games, tickets[0], &result));
    TB_TEST_EXPECT_UINT(result, ==, TB_SAVE_INVALID);
    TB_TEST_EXPECT(tb_save_games_poll(games, TB_LITERAL(tb_save_ticket){0}, &result));
    TB_TEST_EXPECT_UINT(result, ==, TB_SAVE_INVALID);
    TB_TEST_EXPECT_INT(level_of(games, "slot-1"), ==, 3);
    TB_TEST_REQUIRE_UINT(tb_save_read_backup(tb_save_games_store(games), "slot-1", &backup), ==,
                         TB_SAVE_OK);
    TB_TEST_EXPECT_STRING(backup.info.description, ==, "Autumn");
    TB_TEST_EXPECT_UINT(backup.info.sequence, ==, 2);
    tb_save_data_free(&backup);

    /* With no slot named, the write is the next autosave. */
    TB_TEST_REQUIRE_UINT(tb_save_games_begin_save(games, NULL, document, NULL, &tickets[0]), ==,
                         TB_SAVE_OK);
    TB_TEST_REQUIRE_UINT(tb_save_games_begin_save(games, NULL, document, NULL, &tickets[1]), ==,
                         TB_SAVE_OK);
    tb_jobs_wait_all(jobs);
    TB_TEST_EXPECT(tb_save_games_poll(games, tickets[0], &result));
    TB_TEST_EXPECT(tb_save_games_poll(games, tickets[1], &result));
    TB_TEST_EXPECT_INT(level_of(games, "autosave-1"), ==, 99);
    TB_TEST_EXPECT_INT(level_of(games, "autosave-2"), ==, 99);

    /* A write that fails says so when it is polled: here the disk is full. */
    storage.refuse = TB_FS_NO_SPACE;
    TB_TEST_REQUIRE_UINT(tb_save_games_begin_save(games, "slot-1", document, NULL, &tickets[0]), ==,
                         TB_SAVE_OK);
    tb_jobs_wait_all(jobs);
    TB_TEST_REQUIRE(tb_save_games_poll(games, tickets[0], &result));
    TB_TEST_EXPECT_UINT(result, ==, TB_SAVE_NO_SPACE);
    storage.refuse = TB_FS_OK;
    TB_TEST_EXPECT_INT(level_of(games, "slot-1"), ==, 3);

    /* What cannot be begun is refused at once, with no ticket. */
    TB_TEST_EXPECT_UINT(tb_save_games_begin_save(games, "bad slot", document, NULL, &tickets[0]),
                        ==, TB_SAVE_INVALID);
    TB_TEST_EXPECT_UINT(tickets[0].serial, ==, 0);

    /* Closing finishes a write that is under way and was never polled. */
    TB_TEST_REQUIRE_UINT(tb_save_games_begin_save(games, "slot-3", document, NULL, &tickets[0]), ==,
                         TB_SAVE_OK);
    tb_save_games_close(games);
    TB_TEST_EXPECT(memory_storage_find(&storage, "slot-3.save") != NULL);
    tb_jobs_destroy(jobs);
    tb_data_document_destroy(document);
    tb_data_registry_destroy(registry);
    memory_storage_free(&storage);
}

/* Without a scheduler the same calls work, and the write is done when it
 * is begun: a program with no workers changes nothing else. */
TB_TEST(save_games, without_a_scheduler_a_begun_write_is_done_at_once)
{
    memory_storage storage = TB_ZERO;
    tb_data_registry *const registry = game_registry();
    tb_save_games *const games = open_games(&storage, registry, 0, NULL);
    tb_data_document *const document = state_at(registry, 2);
    tb_save_ticket ticket = {0};
    tb_save_result result = TB_SAVE_REFUSED;

    TB_TEST_REQUIRE_UINT(tb_save_games_begin_save(games, "slot-1", document, NULL, &ticket), ==,
                         TB_SAVE_OK);
    TB_TEST_REQUIRE(tb_save_games_poll(games, ticket, &result));
    TB_TEST_EXPECT_UINT(result, ==, TB_SAVE_OK);
    TB_TEST_EXPECT_INT(level_of(games, "slot-1"), ==, 2);
    tb_data_document_destroy(document);
    tb_save_games_close(games);
    tb_data_registry_destroy(registry);
    memory_storage_free(&storage);
}

/* A game whose state is a C structure describes it once, in a table of
 * members: the table is the save format's type, and the structure is saved
 * in one call and loaded in one, an old save migrated on the way. */
typedef struct game_state
{
    char hero[16];
    int32_t level;
    float health;
    int32_t keys[3];
} game_state;

static const tb_data_member state_members[] = {
    {.name = "hero", .kind = TB_DATA_KIND_STRING, TB_DATA_MEMBER(game_state, hero)},
    {.name = "level",
     .kind = TB_DATA_KIND_INT,
     .minimum = 1,
     .maximum = 99,
     .default_json = "1",
     TB_DATA_MEMBER(game_state, level)},
    {.name = "health",
     .kind = TB_DATA_KIND_FLOAT,
     .default_json = "1",
     TB_DATA_MEMBER(game_state, health)},
    {.name = "keys", .kind = TB_DATA_KIND_INT, TB_DATA_MEMBER_ARRAY(game_state, keys)},
};

TB_TEST(save_games, a_c_structure_is_saved_in_one_call_and_loaded_in_one)
{
    static const char old[] = "{\"format\": \"state-save\", \"version\": 1, \"stage\": 4}";
    memory_storage storage = TB_ZERO;
    const tb_save_storage table = memory_storage_table(&storage);
    tb_data_registry *const registry = tb_data_registry_create(NULL);
    tb_data_diagnostics *const diagnostics = tb_data_diagnostics_create();
    tb_data_type *type = NULL;
    tb_save_games *games = NULL;
    const game_state state = {.hero = "Brock", .level = 12, .health = 0.25f, .keys = {1, 0, 1}};
    game_state back = TB_ZERO;
    tb_save_info info = TB_ZERO;

    /* The table is the format's type. */
    TB_TEST_REQUIRE_UINT(
        tb_data_define_type(registry, TB_TEMPORARY(tb_data_type_info, .name = "state"), &type), ==,
        TB_DATA_OK);
    TB_TEST_REQUIRE_UINT(tb_data_add_members(type, state_members, 4), ==, TB_DATA_OK);
    TB_TEST_REQUIRE_UINT(
        tb_data_define_format(registry, TB_TEMPORARY(tb_data_format_info, .name = "state-save",
                                                     .version = 2, .root_type = "state")),
        ==, TB_DATA_OK);
    TB_TEST_REQUIRE_UINT(tb_data_add_migration(registry, "state-save", 1, rename_stage, NULL), ==,
                         TB_DATA_OK);
    TB_TEST_REQUIRE_UINT(
        tb_save_games_open(TB_TEMPORARY(tb_save_games_options, .store = {.storage = &table},
                                        .registry = registry, .format = "state-save"),
                           &games),
        ==, TB_SAVE_OK);

    TB_TEST_REQUIRE_UINT(
        tb_save_games_save_struct(games, "slot-1", state_members, 4, &state,
                                  TB_TEMPORARY(tb_save_note, .description = "The mill")),
        ==, TB_SAVE_OK);
    TB_TEST_REQUIRE_UINT(
        tb_save_games_load_struct(games, "slot-1", state_members, 4, &back, &info, NULL), ==,
        TB_SAVE_OK);
    TB_TEST_EXPECT(tb_data_struct_equal(state_members, 4, &back, &state));
    TB_TEST_EXPECT_STRING(info.description, ==, "The mill");

    /* A save of version 1 is migrated, and what it lacks is its default. */
    TB_TEST_REQUIRE_UINT(tb_save_write(tb_save_games_store(games), "old",
                                       TB_TEMPORARY(tb_save_record, .version = 1, .body = old,
                                                    .body_bytes = sizeof(old) - 1),
                                       NULL),
                         ==, TB_SAVE_OK);
    TB_TEST_REQUIRE_UINT(
        tb_save_games_load_struct(games, "old", state_members, 4, &back, NULL, NULL), ==,
        TB_SAVE_OK);
    TB_TEST_EXPECT_INT(back.level, ==, 4);
    TB_TEST_EXPECT_FLOAT(back.health, ==, 1.0f);
    TB_TEST_EXPECT_STRING(back.hero, ==, "");

    /* A save whose values the structure cannot hold is refused, and says
     * which member; the structure keeps what it held. */
    static const char long_name[] = "{\"format\": \"state-save\", \"version\": 2, "
                                    "\"hero\": \"A name longer than sixteen\"}";
    TB_TEST_REQUIRE_UINT(tb_save_write(tb_save_games_store(games), "long",
                                       TB_TEMPORARY(tb_save_record, .version = 2, .body = long_name,
                                                    .body_bytes = sizeof(long_name) - 1),
                                       NULL),
                         ==, TB_SAVE_OK);
    TB_TEST_EXPECT_UINT(
        tb_save_games_load_struct(games, "long", state_members, 4, &back, &info, diagnostics), ==,
        TB_SAVE_REFUSED);
    TB_TEST_EXPECT_UINT(info.state, ==, TB_SAVE_REFUSED);
    TB_TEST_EXPECT_INT(back.level, ==, 4);
    TB_TEST_REQUIRE_UINT(tb_data_diagnostics_errors(diagnostics), ==, 1);
    tb_data_diagnostic first = TB_ZERO;
    tb_data_diagnostics_at(diagnostics, 0, &first);
    TB_TEST_EXPECT_STRING(first.reason, ==, "too long");
    TB_TEST_EXPECT_STRING(first.detail, ==, "hero");
    /* And a structure that cannot be written is refused before any file is. */
    game_state broken = state;
    memset(broken.hero, 'x', sizeof(broken.hero));
    TB_TEST_EXPECT_UINT(tb_save_games_save_struct(games, "slot-2", state_members, 4, &broken, NULL),
                        ==, TB_SAVE_REFUSED);
    TB_TEST_EXPECT_POINTER(memory_storage_find(&storage, "slot-2.save"), ==, NULL);
    TB_TEST_EXPECT_UINT(
        tb_save_games_load_struct(games, "absent", state_members, 4, &back, NULL, NULL), ==,
        TB_SAVE_NOT_FOUND);

    tb_data_diagnostics_destroy(diagnostics);
    tb_save_games_close(games);
    tb_data_registry_destroy(registry);
    memory_storage_free(&storage);
}
