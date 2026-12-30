/* The level editor's edits and its files, without a GUI: every change to a
 * level is a step that is taken back and made again, and a level saved is
 * the level read. */
#include "level_edit.h"
#include "level_file.h"

#include "badger/file.h"
#include "badger/fmt.h"
#include "badger/fs.h"
#include "badger/memory.h"
#include "badger/path.h"
#include "badger/str.h"

#include "badger/test.h"

#include <string.h>

typedef struct edit_fixture
{
    level_world world;
    level_edit edit;
} edit_fixture;

/* An empty world, and an edit of it with nothing to take back. */
static void open_edit(edit_fixture *fixture)
{
    level_world_init_empty(&fixture->world);
    level_edit_init(&fixture->edit, &fixture->world);
}

static void close_edit(edit_fixture *fixture)
{
    level_edit_free(&fixture->edit);
    level_world_free(&fixture->world);
}

/* Adding, deleting and duplicating are steps: taken back, the world is as
 * it was, each actor with its id, at its place among the others, with its
 * keys; made again, it is as the step left it. */
TB_TEST(level_edit, actors_added_deleted_and_copied_are_taken_back)
{
    static edit_fixture fixture;
    open_edit(&fixture);
    level_world *const world = &fixture.world;
    level_edit *const edit = &fixture.edit;
    tb_history *const history = edit->history;

    TB_TEST_EXPECT(tb_history_saved(history));
    const uint32_t group = level_edit_add(edit, LEVEL_GROUP, 0.0f, 0.0f);
    const uint32_t a = level_edit_add(edit, LEVEL_CRATE, 1.0f, 0.0f);
    const uint32_t b = level_edit_add(edit, LEVEL_ENEMY, 2.0f, 0.0f);
    TB_TEST_REQUIRE(group != 0 && a != 0 && b != 0);
    TB_TEST_EXPECT_STRING(tb_history_undo_name(history), ==, "Add Enemy");
    TB_TEST_EXPECT(!tb_history_saved(history));
    TB_TEST_EXPECT_UINT(tb_history_undo_count(history), ==, 3);
    /* The last added is taken back, and added again with its id. */
    TB_TEST_EXPECT(level_edit_undo(edit));
    TB_TEST_EXPECT(level_find_actor(world, b) == NULL);
    TB_TEST_EXPECT_STRING(tb_history_redo_name(history), ==, "Add Enemy");
    TB_TEST_EXPECT(level_edit_redo(edit));
    TB_TEST_REQUIRE(level_find_actor(world, b) != NULL);
    TB_TEST_EXPECT_STRING(level_find_actor(world, b)->name, ==, "Enemy 1");

    /* The group, with the crate in it and the crate's key, is deleted as
     * one step, and comes back whole. */
    TB_TEST_EXPECT_UINT(level_edit_reparent(edit, &a, 1, group, 0), ==, 1);
    TB_TEST_EXPECT(level_edit_set_key(edit, a, 1.0f, 3.0f, 3.0f) != 0);
    const size_t group_index = level_index_of(world, group);
    const size_t a_index = level_index_of(world, a);
    TB_TEST_EXPECT_UINT(level_edit_delete(edit, &group, 1), ==, 1);
    TB_TEST_EXPECT_STRING(tb_history_undo_name(history), ==, "Delete Group 1");
    TB_TEST_EXPECT_UINT(world->actor_count, ==, 1);
    TB_TEST_EXPECT_UINT(world->key_count, ==, 0);
    TB_TEST_EXPECT(level_edit_undo(edit));
    TB_TEST_EXPECT_UINT(world->actor_count, ==, 3);
    TB_TEST_EXPECT_UINT(level_index_of(world, group), ==, group_index);
    TB_TEST_EXPECT_UINT(level_index_of(world, a), ==, a_index);
    TB_TEST_EXPECT_UINT(level_find_actor(world, a)->parent, ==, group);
    TB_TEST_EXPECT_UINT(world->key_count, ==, 1);
    TB_TEST_EXPECT(level_edit_redo(edit));
    TB_TEST_EXPECT_UINT(world->actor_count, ==, 1);
    TB_TEST_EXPECT(level_edit_undo(edit));
    /* Deleting what is not there is no step. */
    const size_t steps = tb_history_undo_count(history);
    const uint32_t nobody = 999;
    TB_TEST_EXPECT_UINT(level_edit_delete(edit, &nobody, 1), ==, 0);
    TB_TEST_EXPECT_UINT(tb_history_undo_count(history), ==, steps);

    /* Two at once are one step, named for how many. */
    const uint32_t both[] = {a, b};
    uint32_t copies[2] = {0};
    TB_TEST_EXPECT_UINT(level_edit_duplicate(edit, both, 2, copies), ==, 2);
    TB_TEST_EXPECT_STRING(tb_history_undo_name(history), ==, "Duplicate 2 Actors");
    TB_TEST_REQUIRE(copies[0] != 0 && copies[1] != 0);
    TB_TEST_EXPECT_STRING(level_find_actor(world, copies[0])->name, ==, "Crate 1 copy");
    TB_TEST_EXPECT_UINT(world->key_count, ==, 2);
    TB_TEST_EXPECT(level_edit_undo(edit));
    TB_TEST_EXPECT_UINT(world->actor_count, ==, 3);
    TB_TEST_EXPECT_UINT(world->key_count, ==, 1);
    TB_TEST_EXPECT(level_edit_redo(edit));
    TB_TEST_EXPECT_UINT(world->actor_count, ==, 5);
    TB_TEST_EXPECT_UINT(level_edit_delete(edit, both, 2), ==, 2);
    TB_TEST_EXPECT_STRING(tb_history_undo_name(history), ==, "Delete 2 Actors");

    /* A second player is the first, moved: a step that moves it back. */
    const uint32_t player = level_edit_add(edit, LEVEL_PLAYER, 1.0f, 1.0f);
    TB_TEST_EXPECT_UINT(level_edit_add(edit, LEVEL_PLAYER, 6.0f, 1.0f), ==, player);
    TB_TEST_EXPECT_STRING(tb_history_undo_name(history), ==, "Move Player");
    TB_TEST_EXPECT(level_edit_undo(edit));
    TB_TEST_EXPECT_FLOAT(level_find_actor(world, player)->x, ==, 1.0f);
    /* Nothing is taken back while the level is played. */
    TB_TEST_REQUIRE(level_play_begin(world));
    TB_TEST_EXPECT(!level_edit_undo(edit));
    level_play_end(world);
    /* Another level opened has nothing to take back, and is as saved. */
    level_edit_reset(edit);
    TB_TEST_EXPECT_UINT(tb_history_undo_count(history), ==, 0);
    TB_TEST_EXPECT(tb_history_saved(history));
    close_edit(&fixture);
}

/* An actor's values, its name and its place in the hierarchy are steps. */
TB_TEST(level_edit, an_actors_values_and_place_are_taken_back)
{
    static edit_fixture fixture;
    open_edit(&fixture);
    level_world *const world = &fixture.world;
    level_edit *const edit = &fixture.edit;
    tb_history *const history = edit->history;
    const uint32_t group = level_edit_add(edit, LEVEL_GROUP, 0.0f, 0.0f);
    const uint32_t a = level_edit_add(edit, LEVEL_CRATE, 1.0f, 0.0f);
    const uint32_t b = level_edit_add(edit, LEVEL_CRATE, 2.0f, 0.0f);
    const uint32_t c = level_edit_add(edit, LEVEL_CRATE, 3.0f, 0.0f);

    /* Moved by hand: the world is changed first, then the step recorded. */
    level_actor before = *level_find_actor(world, a);
    level_move_actor(world, level_find_actor(world, a), 8.0f, -4.0f);
    TB_TEST_EXPECT(level_edit_moved(edit, &before));
    TB_TEST_EXPECT_STRING(tb_history_undo_name(history), ==, "Move Crate 1");
    TB_TEST_EXPECT(level_edit_undo(edit));
    TB_TEST_EXPECT_FLOAT(level_find_actor(world, a)->x, ==, 1.0f);
    TB_TEST_EXPECT(level_edit_redo(edit));
    TB_TEST_EXPECT_FLOAT(level_find_actor(world, a)->x, ==, 8.0f);
    TB_TEST_EXPECT_FLOAT(level_find_actor(world, a)->z, ==, -4.0f);
    /* Nothing moved is no step. */
    before = *level_find_actor(world, a);
    TB_TEST_EXPECT(!level_edit_moved(edit, &before));

    /* Renamed, which those that list the actors see. */
    const uint64_t version = world->actors_version;
    TB_TEST_EXPECT(level_edit_rename(edit, a, "Barrel", 6));
    TB_TEST_EXPECT_STRING(tb_history_undo_name(history), ==, "Rename Crate 1");
    TB_TEST_EXPECT(!level_edit_rename(edit, a, "Barrel", 6));
    TB_TEST_EXPECT(!level_edit_rename(edit, 999, "Nobody", 6));
    TB_TEST_EXPECT(level_edit_undo(edit));
    TB_TEST_EXPECT_STRING(level_find_actor(world, a)->name, ==, "Crate 1");
    TB_TEST_EXPECT(world->actors_version > version + 1u);
    TB_TEST_EXPECT(level_edit_redo(edit));
    TB_TEST_EXPECT_STRING(level_find_actor(world, a)->name, ==, "Barrel");

    /* Any value: a color, as a material dropped on it gives. */
    before = *level_find_actor(world, b);
    level_find_actor(world, b)->color = TB_LITERAL(tb_vec4){0.1f, 0.2f, 0.3f, 1.0f};
    level_find_actor(world, b)->stack = 3;
    TB_TEST_EXPECT(level_edit_changed(edit, "Paint", &before));
    TB_TEST_EXPECT_STRING(tb_history_undo_name(history), ==, "Paint Crate 2");
    TB_TEST_EXPECT(level_edit_undo(edit));
    TB_TEST_EXPECT_INT(level_find_actor(world, b)->stack, ==, 1);
    TB_TEST_EXPECT_FLOAT(level_find_actor(world, b)->color.x, ==, before.color.x);
    TB_TEST_EXPECT(level_edit_redo(edit));
    TB_TEST_EXPECT_INT(level_find_actor(world, b)->stack, ==, 3);

    /* Three into the group at once, in the order given; the step puts each
     * back where it was among the world's actors. */
    const uint32_t three[] = {c, a, b};
    const size_t indices[] = {level_index_of(world, a), level_index_of(world, b),
                              level_index_of(world, c)};
    TB_TEST_EXPECT_UINT(level_edit_reparent(edit, three, 3, group, 0), ==, 3);
    TB_TEST_EXPECT_STRING(tb_history_undo_name(history), ==, "Move 3 Actors");
    size_t *const first = (size_t *)tb_calloc(world->actor_count + 1u, sizeof(*first));
    size_t *const next = (size_t *)tb_calloc(world->actor_count, sizeof(*next));
    level_children(world, first, next);
    size_t child = first[level_index_of(world, group)];
    TB_TEST_REQUIRE(child != SIZE_MAX);
    TB_TEST_EXPECT_UINT(world->actors[child].id, ==, c);
    child = next[child];
    TB_TEST_REQUIRE(child != SIZE_MAX);
    TB_TEST_EXPECT_UINT(world->actors[child].id, ==, a);
    tb_free(first);
    tb_free(next);
    TB_TEST_EXPECT(level_edit_undo(edit));
    TB_TEST_EXPECT_UINT(level_find_actor(world, c)->parent, ==, 0);
    TB_TEST_EXPECT_UINT(level_index_of(world, a), ==, indices[0]);
    TB_TEST_EXPECT_UINT(level_index_of(world, b), ==, indices[1]);
    TB_TEST_EXPECT_UINT(level_index_of(world, c), ==, indices[2]);
    TB_TEST_EXPECT(level_edit_redo(edit));
    TB_TEST_EXPECT_UINT(level_find_actor(world, b)->parent, ==, group);
    /* One into one is named for both; into itself, nothing moves. */
    TB_TEST_EXPECT_UINT(level_edit_reparent(edit, &a, 1, 0, SIZE_MAX), ==, 1);
    TB_TEST_EXPECT_UINT(level_edit_reparent(edit, &a, 1, group, SIZE_MAX), ==, 1);
    TB_TEST_EXPECT_STRING(tb_history_undo_name(history), ==, "Move Barrel into Group 1");
    const size_t steps = tb_history_undo_count(history);
    TB_TEST_EXPECT_UINT(level_edit_reparent(edit, &group, 1, a, 0), ==, 0);
    TB_TEST_EXPECT_UINT(tb_history_undo_count(history), ==, steps);
    close_edit(&fixture);
}

/* A stroke of the brush is one step however long it lasts, and keys are
 * steps: set, moved and deleted. An actor with keys moved by hand is given
 * a key, so that the move is kept. */
TB_TEST(level_edit, a_stroke_and_keys_are_taken_back)
{
    static edit_fixture fixture;
    open_edit(&fixture);
    level_world *const world = &fixture.world;
    level_edit *const edit = &fixture.edit;
    tb_history *const history = edit->history;

    /* Many frames of sculpting between a begin and an end. */
    level_edit_stroke_begin(edit);
    for (int frame = 0; frame < 30; frame++)
    {
        level_sculpt(world, 0.0f, 0.0f, 4.0f, 3.0f, LEVEL_BRUSH_RAISE, 1.0f / 60.0f);
    }
    const float raised = level_height_at(world, 0.0f, 0.0f);
    TB_TEST_EXPECT(level_edit_stroke_end(edit, "Sculpt Terrain"));
    TB_TEST_EXPECT_FLOAT(raised, >, 0.5f);
    TB_TEST_EXPECT_UINT(tb_history_undo_count(history), ==, 1);
    const uint64_t version = world->terrain_version;
    TB_TEST_EXPECT(level_edit_undo(edit));
    TB_TEST_EXPECT_FLOAT(level_height_at(world, 0.0f, 0.0f), ==, 0.0f);
    TB_TEST_EXPECT(world->terrain_version > version);
    TB_TEST_EXPECT(level_edit_redo(edit));
    TB_TEST_EXPECT_FLOAT(level_height_at(world, 0.0f, 0.0f), ==, raised);
    /* A stroke that changed nothing, and an end without a begin, are none. */
    level_edit_stroke_begin(edit);
    TB_TEST_EXPECT(!level_edit_stroke_end(edit, "Sculpt Terrain"));
    TB_TEST_EXPECT(!level_edit_stroke_end(edit, "Sculpt Terrain"));
    TB_TEST_EXPECT_UINT(tb_history_undo_count(history), ==, 1);

    const uint32_t crate = level_edit_add(edit, LEVEL_CRATE, 0.0f, 0.0f);
    const uint32_t first = level_edit_set_key(edit, crate, 0.0f, 0.0f, 0.0f);
    const uint32_t second = level_edit_set_key(edit, crate, 2.0f, 10.0f, 0.0f);
    TB_TEST_REQUIRE(first != 0 && second != 0);
    TB_TEST_EXPECT_STRING(tb_history_undo_name(history), ==, "Key Crate 1");
    TB_TEST_EXPECT_UINT(level_edit_set_key(edit, 999, 0.0f, 0.0f, 0.0f), ==, 0);
    /* Setting a key where there is one replaces it; taken back, the first
     * is as it was. */
    TB_TEST_EXPECT_UINT(level_edit_set_key(edit, crate, 2.0f, 6.0f, 0.0f), ==, second);
    TB_TEST_EXPECT_UINT(world->key_count, ==, 2);
    TB_TEST_EXPECT(level_edit_undo(edit));
    TB_TEST_EXPECT_FLOAT(level_find_key(world, second)->x, ==, 10.0f);
    /* A key dragged: changed in the world, then recorded. */
    const level_key before = *level_find_key(world, second);
    level_key later = before;
    later.time = 3.0f;
    (void)level_put_key(world, &later);
    TB_TEST_EXPECT(level_edit_key_changed(edit, &before));
    TB_TEST_EXPECT_STRING(tb_history_undo_name(history), ==, "Move Key");
    TB_TEST_EXPECT(!level_edit_key_changed(edit, level_find_key(world, second)));
    TB_TEST_EXPECT(level_edit_undo(edit));
    TB_TEST_EXPECT_FLOAT(level_find_key(world, second)->time, ==, 2.0f);
    TB_TEST_EXPECT(level_edit_redo(edit));
    TB_TEST_EXPECT_FLOAT(level_find_key(world, second)->time, ==, 3.0f);
    /* The world shown at a time, the actor is where its keys put it; moved
     * by hand there, it has a key there. */
    level_set_time(world, 1.5f);
    TB_TEST_EXPECT_FLOAT_NEAR(level_find_actor(world, crate)->x, 5.0f, 1e-4f);
    const level_actor placed = *level_find_actor(world, crate);
    level_move_actor(world, level_find_actor(world, crate), 0.0f, 7.0f);
    TB_TEST_EXPECT(level_edit_moved(edit, &placed));
    TB_TEST_EXPECT_UINT(world->key_count, ==, 3);
    TB_TEST_REQUIRE(level_key_at(world, crate, 1.5f) != NULL);
    TB_TEST_EXPECT_FLOAT(level_key_at(world, crate, 1.5f)->z, ==, 7.0f);
    TB_TEST_EXPECT(level_edit_undo(edit));
    TB_TEST_EXPECT_UINT(world->key_count, ==, 2);
    TB_TEST_EXPECT_FLOAT_NEAR(level_find_actor(world, crate)->x, 5.0f, 1e-4f);
    /* Both deleted are one step. */
    const uint32_t both[] = {first, second};
    TB_TEST_EXPECT_UINT(level_edit_delete_keys(edit, both, 2), ==, 2);
    TB_TEST_EXPECT_STRING(tb_history_undo_name(history), ==, "Delete 2 Keys");
    TB_TEST_EXPECT_UINT(world->key_count, ==, 0);
    TB_TEST_EXPECT(level_edit_undo(edit));
    TB_TEST_EXPECT_UINT(world->key_count, ==, 2);
    TB_TEST_EXPECT_FLOAT(level_find_key(world, second)->time, ==, 3.0f);
    TB_TEST_EXPECT_UINT(level_edit_delete_keys(edit, &first, 1), ==, 1);
    TB_TEST_EXPECT_STRING(tb_history_undo_name(history), ==, "Delete Key");
    TB_TEST_EXPECT_UINT(level_edit_delete_keys(edit, &first, 1), ==, 0);
    close_edit(&fixture);
}

/* A level written is the level read: its terrain, its actors with their
 * places in the hierarchy and what their kinds hold, and its keys. */
TB_TEST(level_file, a_level_saved_is_the_level_read)
{
    static level_world world;
    static level_world read;
    tb_stream sink = {0};
    size_t length = 0;
    level_file_error error = {0};

    level_world_init(&world);
    level_world_init_empty(&read);
    const uint32_t group = level_add_actor(&world, LEVEL_GROUP, 0.0f, 0.0f)->id;
    level_actor *const enemy = level_first_of(&world, LEVEL_ENEMY);
    const uint32_t enemy_id = enemy->id;
    enemy->mood = LEVEL_MOOD_GUARDS;
    enemy->sight = 4.5f;
    enemy->lift = 0.75f;
    enemy->hidden = true;
    enemy->color = TB_LITERAL(tb_vec4){0.25f, 0.5f, 0.75f, 1.0f};
    level_rename_actor(&world, enemy, "A \"quoted\" name", 15);
    level_first_of(&world, LEVEL_PICKUP)->value = 250;
    level_first_of(&world, LEVEL_CRATE)->stack = 3;
    level_first_of(&world, LEVEL_FINISH)->reach = 2.5f;
    TB_TEST_REQUIRE(level_reparent(&world, enemy_id, group, 0));
    (void)level_put_key(
        &world, TB_TEMPORARY(level_key, .actor = enemy_id, .time = 0.5f, .x = 1.0f, .z = 2.0f));
    (void)level_put_key(
        &world, TB_TEMPORARY(level_key, .actor = enemy_id, .time = 6.0f, .x = 3.0f, .z = 4.0f));

    tb_stream_open_buffer(NULL, &sink);
    TB_TEST_REQUIRE(level_save(&world, &sink));
    const char *const text = (const char *)tb_stream_buffer_bytes(&sink, &length);
    const uint64_t version = read.actors_version;
    TB_TEST_REQUIRE(level_load(&read, text, length, &error));
    TB_TEST_EXPECT_STRING(error.message, ==, "");
    TB_TEST_EXPECT(read.actors_version > version);
    TB_TEST_EXPECT_UINT(read.actor_count, ==, world.actor_count);
    TB_TEST_EXPECT(memcmp(read.heights, world.heights, sizeof(world.heights)) == 0);
    for (size_t index = 0; index < world.actor_count; index++)
    {
        TB_TEST_EXPECT_UINT(read.actors[index].id, ==, world.actors[index].id);
        TB_TEST_EXPECT_UINT(read.actors[index].kind, ==, world.actors[index].kind);
        TB_TEST_EXPECT_STRING(read.actors[index].name, ==, world.actors[index].name);
        TB_TEST_EXPECT_FLOAT(read.actors[index].x, ==, world.actors[index].x);
        TB_TEST_EXPECT_FLOAT(read.actors[index].z, ==, world.actors[index].z);
    }
    const level_actor *const again = level_find_actor(&read, enemy_id);
    TB_TEST_REQUIRE(again != NULL);
    TB_TEST_EXPECT_UINT(again->parent, ==, group);
    TB_TEST_EXPECT_INT(again->mood, ==, LEVEL_MOOD_GUARDS);
    TB_TEST_EXPECT_FLOAT(again->sight, ==, 4.5f);
    TB_TEST_EXPECT_FLOAT(again->lift, ==, 0.75f);
    TB_TEST_EXPECT(again->hidden);
    TB_TEST_EXPECT_FLOAT(again->color.z, ==, 0.75f);
    TB_TEST_EXPECT_INT(level_first_of(&read, LEVEL_PICKUP)->value, ==, 250);
    TB_TEST_EXPECT_INT(level_first_of(&read, LEVEL_CRATE)->stack, ==, 3);
    TB_TEST_EXPECT_FLOAT(level_first_of(&read, LEVEL_FINISH)->reach, ==, 2.5f);
    TB_TEST_EXPECT_UINT(read.key_count, ==, 2);
    TB_TEST_EXPECT_FLOAT(read.keys[1].time, ==, 6.0f);
    TB_TEST_EXPECT_FLOAT(read.length, ==, 6.0f);
    /* An actor added after a level is read has an id no actor of it has. */
    const uint32_t added = level_add_actor(&read, LEVEL_CRATE, 0.0f, 0.0f)->id;
    TB_TEST_EXPECT_UINT(added, >, group);
    (void)tb_stream_close(&sink);
    level_world_free(&read);
    level_world_free(&world);
}

/* A file that is no level leaves the world as it was, and says why. */
TB_TEST(level_file, a_file_that_is_no_level_is_refused)
{
    static level_world world;
    level_file_error error = {0};
    static const char *const refused[] = {
        "{ not json",
        "[1, 2, 3]",
        "{\"badger_level\": 99}",
        "{\"badger_level\": 1, \"terrain\": {\"grid\": 4, \"heights\": [0, 0]}}",
    };

    level_world_init(&world);
    const size_t actors = world.actor_count;
    const uint64_t version = world.actors_version;
    for (size_t index = 0; index < sizeof(refused) / sizeof(refused[0]); index++)
    {
        TB_TEST_EXPECT(!level_load(&world, refused[index], tb_str_length(refused[index]), &error));
        TB_TEST_EXPECT(error.message[0] != '\0');
        TB_TEST_EXPECT_UINT(world.actor_count, ==, actors);
        TB_TEST_EXPECT_UINT(world.actors_version, ==, version);
    }
    /* No error is asked for, and none is written. */
    TB_TEST_EXPECT(!level_load(&world, "{}", 2, NULL));
    level_world_free(&world);
}

/* A level is written to a file and read from it, its directory made; a
 * file that is not there says so; and a level's place in the user's data
 * ends in its name. */
TB_TEST(level_file, a_level_is_kept_in_a_file)
{
    static level_world world;
    static level_world read;
    level_file_error error = {0};
    char directory[512] = {0};
    char folder[600] = {0};
    char path[700] = {0};
    char place[512] = {0};

    level_world_init(&world);
    level_world_init_empty(&read);
    /* In a folder that is not there yet, which saving makes. */
    TB_TEST_REQUIRE_UINT(
        tb_fs_temp_directory(TB_LITERAL(tb_path_view){0}, directory, sizeof(directory)), ==,
        TB_FS_OK);
    (void)tb_fmt_buffer(folder, sizeof(folder), "%s/levels", directory);
    (void)tb_fmt_buffer(path, sizeof(path), "%s/first.json", folder);
    TB_TEST_REQUIRE(level_save_file(&world, path, &error));
    TB_TEST_EXPECT_STRING(error.message, ==, "");
    TB_TEST_REQUIRE(level_load_file(&read, path, &error));
    TB_TEST_EXPECT_UINT(read.actor_count, ==, world.actor_count);
    /* Saved again over itself. */
    (void)level_add_actor(&world, LEVEL_CRATE, 0.0f, 0.0f);
    TB_TEST_REQUIRE(level_save_file(&world, path, &error));
    TB_TEST_REQUIRE(level_load_file(&read, path, &error));
    TB_TEST_EXPECT_UINT(read.actor_count, ==, world.actor_count);
    TB_TEST_EXPECT_UINT(tb_fs_remove(TB_LITERAL(tb_path_view){path, tb_str_length(path)}), ==,
                        TB_FS_OK);
    TB_TEST_EXPECT_UINT(tb_fs_remove(TB_LITERAL(tb_path_view){folder, tb_str_length(folder)}), ==,
                        TB_FS_OK);
    TB_TEST_EXPECT_UINT(tb_fs_remove(TB_LITERAL(tb_path_view){directory, tb_str_length(directory)}),
                        ==, TB_FS_OK);
    TB_TEST_EXPECT(!level_load_file(&read, path, &error));
    TB_TEST_EXPECT(error.message[0] != '\0');
    TB_TEST_EXPECT_UINT(read.actor_count, ==, world.actor_count);
    if (level_file_path("badger", "level", place, sizeof(place)))
    {
        const size_t length = tb_str_length(place);
        TB_TEST_REQUIRE(length > 10);
        TB_TEST_EXPECT_STRING(place + length - 10, ==, "level.json");
    }
    TB_TEST_EXPECT(!level_file_path("badger", "level", place, 4));
    level_world_free(&read);
    level_world_free(&world);
}
