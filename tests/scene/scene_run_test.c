/* What runs on a scene: behaviors attached top down and ready children
 * first, updates of enabled actors in the order they entered, leaves in
 * reverse; removals and spawns from hooks that wait for the walk to end;
 * spawning prefabs at run time; and the stack starting its scenes and
 * pausing what an overlay covers. */
#include "badger/data.h"
#include "badger/fmt.h"
#include "badger/memory.h"
#include "badger/scene.h"
#include "badger/str.h"
#include "badger/vfs.h"

#include "badger/test.h"
#include "counting_allocator.h"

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
    const run_file *const file = run_find((const run_files *)state, name, length);
    if (file == NULL)
    {
        return TB_VFS_NOT_FOUND;
    }
    tb_stream_open_memory(file->text, tb_str_length(file->text), allocator, stream);
    return TB_VFS_OK;
}

static tb_vfs_result run_query(void *state, const char *name, size_t length, tb_vfs_info *info)
{
    const run_file *const file = run_find((const run_files *)state, name, length);
    if (file == NULL)
    {
        return TB_VFS_NOT_FOUND;
    }
    *info = TB_LITERAL(tb_vfs_info){.kind = TB_VFS_FILE, .size = tb_str_length(file->text)};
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
    /* The actor of this ID consumes each input event it gets. */
    const char *consumer;
    /* Whether enter, late_update, enabled, disabled, paused and resumed are
     * recorded too; the cases about the other calls leave them out. */
    bool everything;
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
    run_record *record = (run_record *)context;
    TB_TEST_EXPECT(component != NULL);
    const char *id = tb_actor_id(scene, actor);
    if (record->refused != NULL && tb_str_equal(id, record->refused))
    {
        run_note(record, "refused", id);
        return false;
    }
    run_state *made = (run_state *)tb_calloc(1, sizeof(run_state));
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
    const run_state *self = (const run_state *)state;
    run_note((run_record *)context, "ready", self->id);
}

static void run_update(void *context, void *state, double seconds)
{
    run_record *record = (run_record *)context;
    run_state *self = (run_state *)state;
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
    const run_state *self = (const run_state *)state;
    TB_TEST_EXPECT(seconds == 0.25);
    run_note((run_record *)context, "fixed", self->id);
}

static void run_input(void *context, void *state, tb_scene_input_event *event)
{
    run_record *record = (run_record *)context;
    const run_state *self = (const run_state *)state;
    TB_TEST_EXPECT_STRING(event->action, ==, "fire");
    TB_TEST_EXPECT_UINT(event->phase, ==, TB_INPUT_EVENT_TRIGGERED);
    TB_TEST_EXPECT_UINT(event->count, ==, 1);
    TB_TEST_EXPECT(event->values[0] == 1.0);
    run_note(record, "input", self->id);
    if (record->consumer != NULL && tb_str_equal(self->id, record->consumer))
    {
        event->consumed = true;
    }
}

static void run_leave(void *context, void *state)
{
    const run_state *self = (const run_state *)state;
    run_note((run_record *)context, "leave", self->id);
}

/* The calls only the cases about them record. */
static void run_extra(run_record *record, const char *call, const run_state *self)
{
    if (record->everything)
    {
        run_note(record, call, self->id);
    }
}

static void run_enter(void *context, void *state)
{
    run_extra((run_record *)context, "enter", (const run_state *)state);
}

static void run_late_update(void *context, void *state, double seconds)
{
    TB_TEST_EXPECT(seconds == 0.5);
    run_extra((run_record *)context, "late", (const run_state *)state);
}

static void run_enabled(void *context, void *state)
{
    run_extra((run_record *)context, "enabled", (const run_state *)state);
}

static void run_disabled(void *context, void *state)
{
    run_extra((run_record *)context, "disabled", (const run_state *)state);
}

static void run_paused(void *context, void *state)
{
    run_extra((run_record *)context, "paused", (const run_state *)state);
}

static void run_resumed(void *context, void *state)
{
    run_extra((run_record *)context, "resumed", (const run_state *)state);
}

static void run_detach(void *context, void *state)
{
    run_state *self = (run_state *)state;
    run_note((run_record *)context, "detach", self->id);
    tb_free(self);
}

static tb_scene_behavior run_behavior(run_record *record)
{
    return TB_LITERAL(tb_scene_behavior){.component = "transform",
                                         .context = record,
                                         .attach = run_attach,
                                         .enter = run_enter,
                                         .ready = run_ready,
                                         .fixed_update = run_fixed_update,
                                         .update = run_update,
                                         .late_update = run_late_update,
                                         .input = run_input,
                                         .enabled = run_enabled,
                                         .disabled = run_disabled,
                                         .paused = run_paused,
                                         .resumed = run_resumed,
                                         .leave = run_leave,
                                         .detach = run_detach};
}

typedef struct run_fixture
{
    run_files files;
    tb_vfs *vfs;
    tb_data_registry *registry;
    run_record record;
    /* The registry's allocator, and so its scenes': closing the fixture
     * checks that every block came back, each with the size it was given.
     * The fixture does not move while its registry lives. */
    tb_counting_allocator memory;
} run_fixture;

static void run_open_fixture(run_fixture *test)
{
    *test =
        TB_LITERAL(run_fixture){.files = {run_scenes, sizeof(run_scenes) / sizeof(run_scenes[0])},
                                .vfs = tb_vfs_create(NULL)};
    const tb_allocator allocator = tb_counting_allocator_start(&test->memory);
    test->registry = tb_data_registry_create(&allocator);
    TB_TEST_REQUIRE_UINT(tb_data_register_engine(test->registry), ==, TB_DATA_OK);
    TB_TEST_REQUIRE_UINT(
        tb_vfs_mount(test->vfs, "", 0,
                     TB_LITERAL(tb_vfs_source){.functions = &run_source, .state = &test->files}, 0),
        ==, TB_VFS_OK);
}

static void run_close_fixture(run_fixture *test)
{
    tb_data_registry_destroy(test->registry);
    tb_vfs_destroy(test->vfs);
    TB_TEST_EXPECT_STRING(tb_counting_allocator_violation(&test->memory), ==, "none");
    TB_TEST_EXPECT_UINT(tb_counting_allocator_live(&test->memory), ==, 0);
}

static tb_scene *run_load(run_fixture *test, const char *path)
{
    tb_scene *scene = NULL;
    TB_TEST_REQUIRE_UINT(tb_scene_load(test->registry, test->vfs, path, NULL, &scene, NULL), ==,
                         TB_SCENE_OK);
    return scene;
}

/* Whether what was recorded since the last check has a call. */
static bool run_recorded(const run_record *record, const char *call)
{
    return tb_str_find(record->text, 0, TB_STR_END, call) != TB_STR_NOT_FOUND;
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
    run_fixture test = TB_ZERO;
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
    const run_state *a =
        (const run_state *)tb_actor_behavior_state(scene, tb_scene_find(scene, "a"), "transform");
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
    tb_scene_input_event fire = {"fire", TB_INPUT_EVENT_TRIGGERED, pressed, 1, false};
    TB_TEST_EXPECT(!tb_scene_input(scene, &fire));
    run_expect(&test.record, "input:a input:a1 input:a2 input:b input:b1");

    tb_scene_stop(scene);
    TB_TEST_EXPECT(!tb_scene_started(scene));
    run_expect(&test.record,
               "leave:c1 leave:c leave:b1 leave:b leave:a2 leave:a1 leave:a detach:c1 "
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
    run_fixture test = TB_ZERO;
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
    run_expect(&test.record,
               "leave:c1 leave:c leave:b1 leave:b leave:a2 leave:a detach:c1 detach:c "
               "detach:b1 detach:b detach:a2 detach:a");

    scene = run_load(&test, "/Game/level.scene.json");
    for (size_t index = 0; index < TB_SCENE_MOST_BEHAVIORS; index++)
    {
        TB_TEST_EXPECT(tb_scene_add_behavior(
            scene, TB_TEMPORARY(tb_scene_behavior, .component = "camera", .attach = run_attach)));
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
    run_fixture test = TB_ZERO;
    run_open_fixture(&test);
    tb_scene *scene = run_load(&test, "/Game/level.scene.json");
    const tb_scene_behavior behavior = run_behavior(&test.record);
    TB_TEST_REQUIRE(tb_scene_add_behavior(scene, &behavior));
    tb_scene_start(scene);
    run_expect(&test.record, test.record.text);

    tb_actor b = tb_scene_find(scene, "b");
    tb_scene_remove(scene, b);
    TB_TEST_EXPECT(!tb_scene_alive(scene, b));
    run_expect(&test.record, "leave:b1 leave:b detach:b1 detach:b");

    test.record.actor_that_acts = "a";
    test.record.remove = "a/a2";
    tb_scene_update(scene, 0.5);
    run_expect(&test.record, "update:a update:a1 update:a2 leave:a2 detach:a2");
    TB_TEST_EXPECT(tb_actor_is_none(tb_scene_find(scene, "a/a2")));
    tb_scene_update(scene, 0.5);
    run_expect(&test.record, "update:a update:a1");
    tb_scene_destroy(scene);
    run_expect(&test.record,
               "leave:c1 leave:c leave:a1 leave:a detach:c1 detach:c detach:a1 detach:a");
    run_close_fixture(&test);
}

/* A scene spawned at run time places its actors under the actor, in order,
 * and starts as the scene's own did; spawned from a hook, it is ready once
 * the walk ends, and that walk does not reach it. Its ID must be one, and
 * free; its scene must load. */
TB_TEST(scene_run, scenes_spawn_at_run_time)
{
    run_fixture test = TB_ZERO;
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
    run_fixture test = TB_ZERO;
    run_open_fixture(&test);
    tb_scene_stack *stack = tb_scene_stack_create();
    const tb_scene_behavior behavior = run_behavior(&test.record);
    TB_TEST_REQUIRE(tb_scene_stack_add_behavior(stack, &behavior));
    const double pressed[1] = {1.0};
    tb_scene_input_event fire = {"fire", TB_INPUT_EVENT_TRIGGERED, pressed, 1, false};
    TB_TEST_EXPECT(!tb_scene_stack_input(stack, &fire));

    TB_TEST_REQUIRE_UINT(tb_scene_stack_push(stack, run_load(&test, "/Game/drone.scene.json")), ==,
                         TB_SCENE_OK);
    run_expect(&test.record, "attach:rotor ready:rotor");
    TB_TEST_REQUIRE_UINT(tb_scene_stack_push(stack, run_load(&test, "/Game/menu.scene.json")), ==,
                         TB_SCENE_OK);
    run_expect(&test.record, "attach:button ready:button");
    tb_scene_stack_update(stack, 0.5);
    run_expect(&test.record, "update:button");
    tb_scene_stack_fixed_update(stack, 0.25);
    run_expect(&test.record, "fixed:button");
    TB_TEST_EXPECT(!tb_scene_stack_input(stack, &fire));
    run_expect(&test.record, "input:button");

    TB_TEST_REQUIRE(tb_scene_stack_pop(stack));
    run_expect(&test.record, "leave:button detach:button");
    tb_scene_stack_update(stack, 0.5);
    run_expect(&test.record, "update:rotor");

    /* A scene started before it is pushed keeps what it runs. */
    tb_scene *started = run_load(&test, "/Game/menu.scene.json");
    tb_scene_start(started);
    TB_TEST_REQUIRE_UINT(tb_scene_stack_replace(stack, started), ==, TB_SCENE_OK);
    run_expect(&test.record, "leave:rotor detach:rotor");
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

/* A scene that cannot take every behavior of the stack is refused, not
 * started without some of them (#721); it stays the caller's. */
TB_TEST(scene_run, a_scene_with_no_room_for_the_stacks_behaviors_is_refused)
{
    run_fixture test = TB_ZERO;
    run_open_fixture(&test);
    tb_scene_stack *stack = tb_scene_stack_create();
    const tb_scene_behavior behavior = run_behavior(&test.record);
    TB_TEST_REQUIRE(tb_scene_stack_add_behavior(stack, &behavior));
    tb_scene *full = run_load(&test, "/Game/drone.scene.json");
    for (size_t index = 0; index < TB_SCENE_MOST_BEHAVIORS; index++)
    {
        TB_TEST_REQUIRE(tb_scene_add_behavior(full, &behavior));
    }
    TB_TEST_EXPECT_UINT(tb_scene_stack_push(stack, full), ==, TB_SCENE_TOO_LARGE);
    TB_TEST_EXPECT_UINT(tb_scene_stack_count(stack), ==, 0);
    TB_TEST_EXPECT(!tb_scene_started(full));
    TB_TEST_EXPECT_UINT(tb_scene_stack_replace(stack, full), ==, TB_SCENE_TOO_LARGE);
    TB_TEST_EXPECT_UINT(tb_scene_stack_count(stack), ==, 0);
    run_expect(&test.record, "");
    tb_scene_destroy(full);
    TB_TEST_EXPECT_STRING(tb_scene_result_name(TB_SCENE_TOO_LARGE), ==, "too large");
    tb_scene_stack_destroy(stack);
    run_close_fixture(&test);
}

/* Every hook of the lifecycle, in order: enter top down before ready
 * children first; late_update after the frame's updates; disabling and
 * enabling a subtree told children first and top down, to the actors whose
 * state changes; a stack's overlay pausing and resuming what it covers; an
 * input event stopping at the actor that consumes it, before lower scenes. */
TB_TEST(scene_run, every_hook_comes_in_its_order)
{
    run_fixture test = TB_ZERO;
    run_open_fixture(&test);
    test.record.everything = true;
    tb_scene_stack *stack = tb_scene_stack_create();
    const tb_scene_behavior behavior = run_behavior(&test.record);
    TB_TEST_REQUIRE(tb_scene_stack_add_behavior(stack, &behavior));
    tb_scene *level = run_load(&test, "/Game/level.scene.json");
    TB_TEST_REQUIRE_UINT(tb_scene_stack_push(stack, level), ==, TB_SCENE_OK);
    run_expect(&test.record, "attach:a attach:a1 attach:a2 attach:b attach:b1 attach:c attach:c1 "
                             "enter:a enter:a1 enter:a2 enter:b enter:b1 enter:c enter:c1 "
                             "ready:a1 ready:a2 ready:a ready:b1 ready:b ready:c1 ready:c");

    tb_scene_stack_late_update(stack, 0.5);
    run_expect(&test.record, "late:a late:a1 late:a2 late:b late:b1");

    /* c1 stays disabled under c; a1 and a2 change with a. */
    tb_actor_set_enabled(level, tb_scene_find(level, "a"), false);
    run_expect(&test.record, "disabled:a2 disabled:a1 disabled:a");
    tb_actor_set_enabled(level, tb_scene_find(level, "c/c1"), true);
    run_expect(&test.record, "");
    tb_actor_set_enabled(level, tb_scene_find(level, "a"), true);
    run_expect(&test.record, "enabled:a enabled:a1 enabled:a2");
    tb_actor_set_enabled(level, tb_scene_find(level, "c"), true);
    run_expect(&test.record, "enabled:c enabled:c1");
    tb_actor_set_enabled(level, tb_scene_find(level, "c"), true);
    run_expect(&test.record, "");

    /* A scene above, not an overlay, takes input first. */
    TB_TEST_REQUIRE_UINT(tb_scene_stack_push(stack, run_load(&test, "/Game/drone.scene.json")), ==,
                         TB_SCENE_OK);
    run_expect(&test.record, "attach:rotor enter:rotor ready:rotor");
    const double pressed[1] = {1.0};
    tb_scene_input_event fire = {"fire", TB_INPUT_EVENT_TRIGGERED, pressed, 1, false};
    test.record.consumer = "a1";
    TB_TEST_EXPECT(tb_scene_stack_input(stack, &fire));
    run_expect(&test.record, "input:rotor input:a input:a1");
    TB_TEST_EXPECT(tb_scene_stack_input(stack, &fire));
    run_expect(&test.record, "");
    fire.consumed = false;
    test.record.consumer = "rotor";
    TB_TEST_EXPECT(tb_scene_stack_input(stack, &fire));
    run_expect(&test.record, "input:rotor");

    /* An overlay pauses both, and taking it off resumes them. */
    TB_TEST_REQUIRE_UINT(tb_scene_stack_push(stack, run_load(&test, "/Game/menu.scene.json")), ==,
                         TB_SCENE_OK);
    run_expect(&test.record, "attach:button enter:button ready:button paused:a paused:a1 "
                             "paused:a2 paused:b paused:b1 paused:c paused:c1 paused:rotor");
    TB_TEST_EXPECT(tb_scene_paused(level));
    tb_scene_set_paused(level, true);
    run_expect(&test.record, "");
    TB_TEST_REQUIRE(tb_scene_stack_pop(stack));
    run_expect(&test.record, "leave:button detach:button resumed:a resumed:a1 resumed:a2 "
                             "resumed:b resumed:b1 resumed:c resumed:c1 resumed:rotor");
    TB_TEST_EXPECT(!tb_scene_paused(level));

    /* Destroying the stack resumes nothing on its way out. */
    TB_TEST_REQUIRE_UINT(tb_scene_stack_push(stack, run_load(&test, "/Game/menu.scene.json")), ==,
                         TB_SCENE_OK);
    run_expect(&test.record, test.record.text);
    tb_scene_stack_destroy(stack);
    TB_TEST_EXPECT(!run_recorded(&test.record, "resumed"));
    run_close_fixture(&test);
}
