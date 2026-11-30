/* What runs on a scene: behaviors attached top down and ready children
 * first, updates of enabled actors in the order they entered, exits in
 * reverse; removals and spawns from hooks that wait for the walk to end;
 * spawning prefabs at run time; and the stack starting its scenes and
 * pausing what an overlay covers. */
#include "badger/data.h"
#include "badger/fmt.h"
#include "badger/memory.h"
#include "badger/scene.h"
#include "badger/str.h"
#include "badger/vfs.h"
#include "tb_test.h"

#include <string.h>

/* ---------------------------------------------------------------------------
 * A VFS of files in memory, by name.
 * ------------------------------------------------------------------------- */

typedef struct run_file
{
    const char *name;
    const char *text;
} run_file;

typedef struct run_files
{
    const run_file *files;
    size_t count;
} run_files;

static const run_file *run_find(const run_files *files, const char *name, size_t length)
{
    for (size_t index = 0; index < files->count; index++)
    {
        if (tb_str_length(files->files[index].name) == length &&
            memcmp(files->files[index].name, name, length) == 0)
        {
            return &files->files[index];
        }
    }
    return NULL;
}

static tb_vfs_result run_open(void *state, const char *name, size_t length,
                              const tb_allocator *allocator, tb_stream *stream)
{
    const run_file *const file = run_find(state, name, length);
    if (file == NULL)
    {
        return TB_VFS_NOT_FOUND;
    }
    tb_stream_open_memory(file->text, tb_str_length(file->text), allocator, stream);
    return TB_VFS_OK;
}

static tb_vfs_result run_query(void *state, const char *name, size_t length, tb_vfs_info *info)
{
    const run_file *const file = run_find(state, name, length);
    if (file == NULL)
    {
        return TB_VFS_NOT_FOUND;
    }
    *info = (tb_vfs_info){.kind = TB_VFS_FILE, .size = tb_str_length(file->text)};
    return TB_VFS_OK;
}

static tb_vfs_result run_list(void *state, const char *directory, size_t length,
                              tb_vfs_list_function *function, void *context)
{
    (void)state;
    (void)directory;
    (void)length;
    (void)function;
    (void)context;
    return TB_VFS_NOT_FOUND;
}

static void run_release(void *state)
{
    (void)state;
}

static const tb_vfs_source_functions run_source = {
    .open_file = run_open, .query = run_query, .list = run_list, .release = run_release};

#define HEAD "{\"format\":\"badger-scene\",\"version\":1,"
#define T "\"components\":{\"transform\":{}}"

static const run_file run_scenes[] = {
    {"Game/level.scene.json",
     HEAD "\"id\":\"level\",\"actors\":{"
          "\"a\":{\"order\":0," T ",\"children\":{\"a1\":{" T "},\"a2\":{" T "}}},"
          "\"b\":{\"order\":1," T ",\"children\":{\"b1\":{" T "}}},"
          "\"c\":{\"order\":2,\"enabled\":false," T ",\"children\":{\"c1\":{" T "}}}}}"},
    {"Game/drone.scene.json",
     HEAD "\"id\":\"drone\",\"actors\":{\"rotor\":{" T "},\"hull\":{\"order\":-1}}}"},
    {"Game/menu.scene.json",
     HEAD "\"id\":\"menu\",\"role\":\"overlay\",\"actors\":{\"button\":{" T "}}}"},
};

/* ---------------------------------------------------------------------------
 * A behavior that records each call, and does what a test asks of a hook.
 * ------------------------------------------------------------------------- */

typedef struct run_record
{
    char text[2048];
    size_t length;
    tb_scene *scene;
    /* When an actor of this ID updates, it removes the actor of `remove`
     * and spawns `spawn` under itself. */
    const char *actor_that_acts;
    const char *remove;
    const char *spawn;
    tb_scene_result spawned;
    /* Each attach of an actor of this ID is refused. */
    const char *refused;
} run_record;

typedef struct run_state
{
    run_record *record;
    tb_scene *scene;
    tb_actor actor;
    char id[64];
} run_state;

static void run_note(run_record *record, const char *call, const char *id)
{
    const size_t room = sizeof(record->text) - record->length;
    /* The length the text would have, which must fit with its NUL. */
    const size_t written = tb_fmt_buffer(record->text + record->length, room, "%s%s:%s",
                                         record->length == 0 ? "" : " ", call, id);
    TB_TEST_REQUIRE_UINT(written, <, room);
    record->length += written;
}

static bool run_attach(void *context, tb_scene *scene, tb_actor actor, tb_data_node *component,
                       void **state)
{
    run_record *record = context;
    TB_TEST_EXPECT(component != NULL);
    const char *id = tb_actor_id(scene, actor);
    if (record->refused != NULL && tb_str_equal(id, record->refused))
    {
        run_note(record, "refused", id);
        return false;
    }
    run_state *made = tb_calloc(1, sizeof(run_state));
    made->record = record;
    made->scene = scene;
    made->actor = actor;
    (void)tb_fmt_buffer(made->id, sizeof(made->id), "%s", id);
    run_note(record, "attach", id);
    *state = made;
    return true;
}

static void run_ready(void *context, void *state)
{
    const run_state *self = state;
    run_note(context, "ready", self->id);
}

static void run_update(void *context, void *state, double seconds)
{
    run_record *record = context;
    run_state *self = state;
    TB_TEST_EXPECT(seconds == 0.5);
    run_note(record, "update", self->id);
    if (record->actor_that_acts == NULL || !tb_str_equal(self->id, record->actor_that_acts))
    {
        return;
    }
    if (record->remove != NULL)
    {
        tb_actor removed = tb_scene_find(self->scene, record->remove);
        if (tb_scene_alive(self->scene, removed))
        {
            tb_scene_remove(self->scene, removed);
            /* Alive until the walk ends. */
            TB_TEST_EXPECT(tb_scene_alive(self->scene, removed));
        }
    }
    if (record->spawn != NULL)
    {
        tb_actor spawned = TB_ACTOR_NONE;
        record->spawned =
            tb_scene_spawn(self->scene, self->actor, "drone", record->spawn, &spawned, NULL);
        record->spawn = NULL;
    }
}

static void run_fixed_update(void *context, void *state, double seconds)
{
    const run_state *self = state;
    TB_TEST_EXPECT(seconds == 0.25);
    run_note(context, "fixed", self->id);
}

static void run_input(void *context, void *state, const char *action, const double *values,
                      size_t count)
{
    const run_state *self = state;
    TB_TEST_EXPECT_STRING(action, ==, "fire");
    TB_TEST_EXPECT_UINT(count, ==, 1);
    TB_TEST_EXPECT(values[0] == 1.0);
    run_note(context, "input", self->id);
}

static void run_exit(void *context, void *state)
{
    const run_state *self = state;
    run_note(context, "exit", self->id);
}

static void run_detach(void *context, void *state)
{
    run_state *self = state;
    run_note(context, "detach", self->id);
    tb_free(self);
}

static tb_scene_behavior run_behavior(run_record *record)
{
    return (tb_scene_behavior){.component = "transform",
                               .context = record,
                               .attach = run_attach,
                               .ready = run_ready,
                               .update = run_update,
                               .fixed_update = run_fixed_update,
                               .input = run_input,
                               .exit = run_exit,
                               .detach = run_detach};
}

typedef struct run_fixture
{
    run_files files;
    tb_vfs *vfs;
    tb_data_registry *registry;
    run_record record;
} run_fixture;

static void run_open_fixture(run_fixture *test)
{
    *test = (run_fixture){.files = {run_scenes, sizeof(run_scenes) / sizeof(run_scenes[0])},
                          .vfs = tb_vfs_create(NULL),
                          .registry = tb_data_registry_create()};
    TB_TEST_REQUIRE_UINT(tb_data_register_engine(test->registry), ==, TB_DATA_OK);
    TB_TEST_REQUIRE_UINT(
        tb_vfs_mount(test->vfs, "", 0,
                     (tb_vfs_source){.functions = &run_source, .state = &test->files}, 0),
        ==, TB_VFS_OK);
}

static void run_close_fixture(run_fixture *test)
{
    tb_data_registry_destroy(test->registry);
    tb_vfs_destroy(test->vfs);
}

static tb_scene *run_load(run_fixture *test, const char *path)
{
    tb_scene *scene = NULL;
    TB_TEST_REQUIRE_UINT(tb_scene_load(test->registry, test->vfs, path, NULL, &scene, NULL), ==,
                         TB_SCENE_OK);
    return scene;
}

/* Checks what was recorded since the last check, and forgets it. */
static void run_expect(run_record *record, const char *expected)
{
    TB_TEST_EXPECT_STRING(record->text, ==, expected);
    record->length = 0;
    record->text[0] = '\0';
}

/* ---------------------------------------------------------------------------
 * Cases.
 * ------------------------------------------------------------------------- */

/* Started, a scene attaches top down and makes each actor ready after those
 * under it; updates, ticks and inputs reach enabled actors in the order
 * they entered; stopped, it exits and detaches in reverse. */
TB_TEST(scene_run, the_lifecycle_runs_in_godots_order)
{
    run_fixture test = {0};
    run_open_fixture(&test);
    tb_scene *scene = run_load(&test, "/Game/level.scene.json");
    const tb_scene_behavior behavior = run_behavior(&test.record);
    TB_TEST_REQUIRE(tb_scene_add_behavior(scene, &behavior));
    TB_TEST_EXPECT(!tb_scene_started(scene));
    tb_scene_update(scene, 0.5);
    run_expect(&test.record, "");
    TB_TEST_EXPECT(tb_actor_behavior_state(scene, tb_scene_find(scene, "a"), "transform") == NULL);

    tb_scene_start(scene);
    TB_TEST_EXPECT(tb_scene_started(scene));
    /* What the behavior's attach gave, by the component's key. */
    const run_state *a = tb_actor_behavior_state(scene, tb_scene_find(scene, "a"), "transform");
    TB_TEST_REQUIRE(a != NULL);
    TB_TEST_EXPECT_STRING(a->id, ==, "a");
    TB_TEST_EXPECT(tb_actor_behavior_state(scene, tb_scene_find(scene, "a"), "light") == NULL);
    run_expect(&test.record, "attach:a attach:a1 attach:a2 attach:b attach:b1 attach:c "
                             "attach:c1 ready:a1 ready:a2 ready:a ready:b1 ready:b ready:c1 "
                             "ready:c");
    tb_scene_update(scene, 0.5);
    run_expect(&test.record, "update:a update:a1 update:a2 update:b update:b1");
    tb_scene_fixed_update(scene, 0.25);
    run_expect(&test.record, "fixed:a fixed:a1 fixed:a2 fixed:b fixed:b1");
    const double pressed[1] = {1.0};
    tb_scene_input(scene, "fire", pressed, 1);
    run_expect(&test.record, "input:a input:a1 input:a2 input:b input:b1");

    tb_scene_stop(scene);
    TB_TEST_EXPECT(!tb_scene_started(scene));
    run_expect(&test.record, "exit:c1 exit:c exit:b1 exit:b exit:a2 exit:a1 exit:a detach:c1 "
                             "detach:c detach:b1 detach:b detach:a2 detach:a1 detach:a");
    tb_scene_stop(scene);
    run_expect(&test.record, "");
    tb_scene_destroy(scene);
    run_close_fixture(&test);
}

/* A component the behavior refuses gets no calls; a scene has at most
 * TB_SCENE_MOST_BEHAVIORS; destroying a scene that runs stops it. */
TB_TEST(scene_run, refused_components_get_no_calls)
{
    run_fixture test = {0};
    run_open_fixture(&test);
    tb_scene *scene = run_load(&test, "/Game/level.scene.json");
    test.record.refused = "a1";
    const tb_scene_behavior behavior = run_behavior(&test.record);
    TB_TEST_REQUIRE(tb_scene_add_behavior(scene, &behavior));
    tb_scene_start(scene);
    run_expect(&test.record, "attach:a refused:a1 attach:a2 attach:b attach:b1 attach:c "
                             "attach:c1 ready:a2 ready:a ready:b1 ready:b ready:c1 ready:c");
    tb_scene_update(scene, 0.5);
    run_expect(&test.record, "update:a update:a2 update:b update:b1");
    TB_TEST_EXPECT(tb_actor_behavior_state(scene, tb_scene_find(scene, "a/a1"), "transform") ==
                   NULL);
    tb_scene_destroy(scene);
    run_expect(&test.record, "exit:c1 exit:c exit:b1 exit:b exit:a2 exit:a detach:c1 detach:c "
                             "detach:b1 detach:b detach:a2 detach:a");

    scene = run_load(&test, "/Game/level.scene.json");
    for (size_t index = 0; index < TB_SCENE_MOST_BEHAVIORS; index++)
    {
        TB_TEST_EXPECT(tb_scene_add_behavior(
            scene, &(tb_scene_behavior){.component = "camera", .attach = run_attach}));
    }
    TB_TEST_EXPECT(!tb_scene_add_behavior(scene, &behavior));
    tb_scene_destroy(scene);
    run_close_fixture(&test);
}

/* Removing an actor that runs exits what runs on it and under it, children
 * first; from a hook, the removal waits for the walk to end, so the actor
 * removed still updates in it. */
TB_TEST(scene_run, removals_from_hooks_wait_for_the_walk)
{
    run_fixture test = {0};
    run_open_fixture(&test);
    tb_scene *scene = run_load(&test, "/Game/level.scene.json");
    const tb_scene_behavior behavior = run_behavior(&test.record);
    TB_TEST_REQUIRE(tb_scene_add_behavior(scene, &behavior));
    tb_scene_start(scene);
    run_expect(&test.record, test.record.text);

    tb_actor b = tb_scene_find(scene, "b");
    tb_scene_remove(scene, b);
    TB_TEST_EXPECT(!tb_scene_alive(scene, b));
    run_expect(&test.record, "exit:b1 exit:b detach:b1 detach:b");

    test.record.actor_that_acts = "a";
    test.record.remove = "a/a2";
    tb_scene_update(scene, 0.5);
    run_expect(&test.record, "update:a update:a1 update:a2 exit:a2 detach:a2");
    TB_TEST_EXPECT(tb_actor_is_none(tb_scene_find(scene, "a/a2")));
    tb_scene_update(scene, 0.5);
    run_expect(&test.record, "update:a update:a1");
    tb_scene_destroy(scene);
    run_expect(&test.record, "exit:c1 exit:c exit:a1 exit:a detach:c1 detach:c detach:a1 detach:a");
    run_close_fixture(&test);
}

/* A scene spawned at run time places its actors under the actor, in order,
 * and starts as the scene's own did; spawned from a hook, it is ready once
 * the walk ends, and that walk does not reach it. Its ID must be one, and
 * free; its scene must load. */
TB_TEST(scene_run, scenes_spawn_at_run_time)
{
    run_fixture test = {0};
    run_open_fixture(&test);
    tb_scene *scene = run_load(&test, "/Game/level.scene.json");
    const tb_scene_behavior behavior = run_behavior(&test.record);
    TB_TEST_REQUIRE(tb_scene_add_behavior(scene, &behavior));

    /* Before it starts, a spawn only places. */
    tb_actor early = TB_ACTOR_NONE;
    TB_TEST_REQUIRE_UINT(
        tb_scene_spawn(scene, TB_ACTOR_NONE, "early", "/Game/drone.scene.json", &early, NULL), ==,
        TB_SCENE_OK);
    run_expect(&test.record, "");
    TB_TEST_EXPECT(tb_scene_alive(scene, tb_scene_find(scene, "early/rotor")));
    TB_TEST_EXPECT_STRING(tb_actor_id(scene, tb_scene_first_child(scene, early)), ==, "hull");
    tb_scene_start(scene);
    run_expect(&test.record, test.record.text);

    test.record.actor_that_acts = "b1";
    test.record.spawn = "/Game/drone.scene.json";
    tb_scene_update(scene, 0.5);
    TB_TEST_EXPECT_UINT(test.record.spawned, ==, TB_SCENE_OK);
    run_expect(&test.record, "update:a update:a1 update:a2 update:rotor update:b update:b1 "
                             "attach:rotor ready:rotor");
    TB_TEST_EXPECT(tb_scene_alive(scene, tb_scene_find(scene, "b/b1/drone/rotor")));
    tb_scene_update(scene, 0.5);
    run_expect(&test.record,
               "update:a update:a1 update:a2 update:rotor update:b update:b1 update:rotor");

    /* Outside a hook, a spawn starts at once. */
    tb_actor drone = TB_ACTOR_NONE;
    TB_TEST_REQUIRE_UINT(tb_scene_spawn(scene, tb_scene_find(scene, "a"), "drone",
                                        "/Game/drone.scene.json", &drone, NULL),
                         ==, TB_SCENE_OK);
    run_expect(&test.record, "attach:rotor ready:rotor");
    TB_TEST_EXPECT_STRING(tb_actor_id(scene, tb_scene_parent(scene, drone)), ==, "a");

    tb_data_diagnostics *diagnostics = tb_data_diagnostics_create();
    tb_actor refused = early;
    TB_TEST_EXPECT_UINT(tb_scene_spawn(scene, TB_ACTOR_NONE, "two words", "/Game/drone.scene.json",
                                       &refused, diagnostics),
                        ==, TB_SCENE_INVALID);
    TB_TEST_EXPECT(tb_actor_is_none(refused));
    TB_TEST_EXPECT_UINT(
        tb_scene_spawn(scene, TB_ACTOR_NONE, "a", "/Game/drone.scene.json", &refused, diagnostics),
        ==, TB_SCENE_INVALID);
    TB_TEST_EXPECT_UINT(tb_scene_spawn(scene, TB_ACTOR_NONE, "lost", "/Game/nowhere.scene.json",
                                       &refused, diagnostics),
                        ==, TB_SCENE_NOT_FOUND);
    TB_TEST_EXPECT_UINT(tb_data_diagnostics_errors(diagnostics), >=, 2);
    TB_TEST_EXPECT(tb_actor_is_none(tb_scene_find(scene, "lost")));
    tb_data_diagnostics_destroy(diagnostics);
    tb_scene_destroy(scene);
    run_close_fixture(&test);
}

/* The stack starts each scene it is given with its behaviors, updates the
 * scenes that are not paused, gives input to the top one only, and stops a
 * scene it takes off. */
TB_TEST(scene_run, the_stack_runs_its_scenes)
{
    run_fixture test = {0};
    run_open_fixture(&test);
    tb_scene_stack *stack = tb_scene_stack_create();
    const tb_scene_behavior behavior = run_behavior(&test.record);
    TB_TEST_REQUIRE(tb_scene_stack_add_behavior(stack, &behavior));
    tb_scene_stack_input(stack, "fire", NULL, 0);

    tb_scene_stack_push(stack, run_load(&test, "/Game/drone.scene.json"));
    run_expect(&test.record, "attach:rotor ready:rotor");
    tb_scene_stack_push(stack, run_load(&test, "/Game/menu.scene.json"));
    run_expect(&test.record, "attach:button ready:button");
    tb_scene_stack_update(stack, 0.5);
    run_expect(&test.record, "update:button");
    tb_scene_stack_fixed_update(stack, 0.25);
    run_expect(&test.record, "fixed:button");
    const double pressed[1] = {1.0};
    tb_scene_stack_input(stack, "fire", pressed, 1);
    run_expect(&test.record, "input:button");

    TB_TEST_REQUIRE(tb_scene_stack_pop(stack));
    run_expect(&test.record, "exit:button detach:button");
    tb_scene_stack_update(stack, 0.5);
    run_expect(&test.record, "update:rotor");

    /* A scene started before it is pushed keeps what it runs. */
    tb_scene *started = run_load(&test, "/Game/menu.scene.json");
    tb_scene_start(started);
    tb_scene_stack_replace(stack, started);
    run_expect(&test.record, "exit:rotor detach:rotor");
    tb_scene_stack_update(stack, 0.5);
    run_expect(&test.record, "");

    for (size_t index = 1; index < TB_SCENE_MOST_BEHAVIORS; index++)
    {
        TB_TEST_EXPECT(tb_scene_stack_add_behavior(stack, &behavior));
    }
    TB_TEST_EXPECT(!tb_scene_stack_add_behavior(stack, &behavior));
    tb_scene_stack_destroy(stack);
    run_close_fixture(&test);
}
