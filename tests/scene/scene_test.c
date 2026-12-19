/* Scenes at run time: a scene file made into a tree of actors in order;
 * scenes placed as prefabs, their overrides applied; a base scene extended;
 * cycles and missing scenes refused; actors removed with their handles gone
 * stale; the scene stack and its overlays; and a project's flow. */
#include "badger/data.h"
#include "badger/memory.h"
#include "badger/scene.h"
#include "badger/str.h"
#include "badger/vfs.h"

#include "counting_allocator.h"
#include "tb_test.h"

#include <string.h>

/* A VFS of files in memory, by name. */
typedef struct memory_file
{
    const char *name;
    const char *text;
} memory_file;

typedef struct memory_files
{
    const memory_file *files;
    size_t count;
} memory_files;

static const memory_file *memory_find(const memory_files *files, const char *name, size_t length)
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

static tb_vfs_result memory_open(void *state, const char *name, size_t length,
                                 const tb_allocator *allocator, tb_stream *stream)
{
    const memory_file *const file = memory_find(state, name, length);
    if (file == NULL)
    {
        return TB_VFS_NOT_FOUND;
    }
    tb_stream_open_memory(file->text, tb_str_length(file->text), allocator, stream);
    return TB_VFS_OK;
}

static tb_vfs_result memory_query(void *state, const char *name, size_t length, tb_vfs_info *info)
{
    const memory_file *const file = memory_find(state, name, length);
    if (file == NULL)
    {
        return TB_VFS_NOT_FOUND;
    }
    *info = (tb_vfs_info){.kind = TB_VFS_FILE, .size = tb_str_length(file->text)};
    return TB_VFS_OK;
}

static tb_vfs_result memory_list(void *state, const char *directory, size_t length,
                                 tb_vfs_list_function *function, void *context)
{
    (void)state;
    (void)directory;
    (void)length;
    (void)function;
    (void)context;
    return TB_VFS_NOT_FOUND;
}

static void memory_release(void *state)
{
    (void)state;
}

static const tb_vfs_source_functions memory_source = {.open_file = memory_open,
                                                      .query = memory_query,
                                                      .list = memory_list,
                                                      .release = memory_release};

typedef struct fixture
{
    memory_files files;
    tb_vfs *vfs;
    tb_data_registry *registry;
    tb_data_diagnostics *diagnostics;
    /* The registry's allocator, and so its scenes': closing the fixture
     * checks that every block came back, each with the size it was given.
     * The fixture does not move while its registry lives. */
    tb_counting_allocator memory;
} fixture;

static void fixture_open(fixture *test, const memory_file *files, size_t count)
{
    *test = (fixture){.files = {files, count},
                      .vfs = tb_vfs_create(NULL),
                      .diagnostics = tb_data_diagnostics_create()};
    const tb_allocator allocator = tb_counting_allocator_start(&test->memory);
    test->registry = tb_data_registry_create(&allocator);
    TB_TEST_REQUIRE_UINT(tb_data_register_engine(test->registry), ==, TB_DATA_OK);
    TB_TEST_REQUIRE_UINT(
        tb_vfs_mount(test->vfs, "", 0,
                     (tb_vfs_source){.functions = &memory_source, .state = &test->files}, 0),
        ==, TB_VFS_OK);
}

static void fixture_close(fixture *test)
{
    tb_data_diagnostics_destroy(test->diagnostics);
    tb_data_registry_destroy(test->registry);
    tb_vfs_destroy(test->vfs);
    TB_TEST_EXPECT_STRING(tb_counting_allocator_violation(&test->memory), ==, "none");
    TB_TEST_EXPECT_UINT(tb_counting_allocator_live(&test->memory), ==, 0);
}

static void print_diagnostics(const tb_data_diagnostics *diagnostics)
{
    tb_data_diagnostic diagnostic = {0};
    for (size_t index = 0; index < tb_data_diagnostics_count(diagnostics); index++)
    {
        tb_data_diagnostics_at(diagnostics, index, &diagnostic);
        TB_TEST_CONTEXT("%s", diagnostic.message);
    }
}

#define HEAD "{\"format\":\"badger-scene\",\"version\":1,"

static const memory_file level_files[] = {
    {"Game/level.scene.json",
     HEAD "\"id\":\"level\",\"actors\":{"
          "\"ship\":{\"name\":\"Ship\",\"order\":1,\"tags\":[\"player\"],\"components\":{"
          "\"transform\":{},\"light#rim\":{\"intensity\":2}},\"children\":{"
          "\"gun\":{\"instance\":\"/Game/gun.scene.json\",\"overrides\":{"
          "\"barrel/mesh.visible\":false,\"barrel/light.color.1\":0.5},\"children\":{"
          "\"sight\":{\"order\":-1}}},"
          "\"wing\":{\"enabled\":false,\"children\":{\"tip\":{}}}}},"
          "\"camera\":{\"order\":0,\"components\":{\"camera\":{}}},"
          "\"beacon\":{\"order\":1}}}"},
    {"Game/gun.scene.json",
     HEAD "\"id\":\"gun\",\"actors\":{\"barrel\":{\"components\":{\"mesh\":{\"mesh\":"
          "\"/Game/barrel.mesh\"},\"light\":{}}},\"muzzle\":{\"order\":2}}}"},
    {"Game/barrel.mesh", "a mesh"},
};

/* Actors in order: by `order`, then ID; children under their parents. */
TB_TEST(scene_graph, a_scene_is_a_tree_of_actors_in_order)
{
    fixture test = {0};
    tb_scene *scene = NULL;
    tb_actor actor = TB_ACTOR_NONE;
    char path[64] = {0};

    fixture_open(&test, level_files, TB_TEST_COUNT_OF(level_files));
    TB_TEST_REQUIRE_UINT(tb_scene_load(test.registry, test.vfs, "/Game/level.scene.json", NULL,
                                       &scene, test.diagnostics),
                         ==, TB_SCENE_OK);
    print_diagnostics(test.diagnostics);
    TB_TEST_EXPECT_STRING(tb_scene_path(scene), ==, "/Game/level.scene.json");
    TB_TEST_EXPECT_STRING(tb_scene_role(scene), ==, "level");
    /* camera (0), then beacon and ship (1), by ID. */
    actor = tb_scene_first_child(scene, TB_ACTOR_NONE);
    TB_TEST_EXPECT_STRING(tb_actor_id(scene, actor), ==, "camera");
    actor = tb_scene_next_sibling(scene, actor);
    TB_TEST_EXPECT_STRING(tb_actor_id(scene, actor), ==, "beacon");
    actor = tb_scene_next_sibling(scene, actor);
    TB_TEST_EXPECT_STRING(tb_actor_id(scene, actor), ==, "ship");
    TB_TEST_EXPECT_STRING(tb_actor_name(scene, actor), ==, "Ship");
    TB_TEST_EXPECT(tb_actor_has_tag(scene, actor, "player"));
    TB_TEST_EXPECT(!tb_actor_has_tag(scene, actor, "enemy"));
    TB_TEST_EXPECT_UINT(tb_data_count(tb_actor_components(scene, actor)), ==, 2);
    TB_TEST_EXPECT_FLOAT(
        tb_data_float(tb_data_get(tb_actor_component(scene, actor, "light#rim"), "intensity")), ==,
        2.0);
    TB_TEST_EXPECT_POINTER(tb_actor_component(scene, actor, "light"), ==, NULL);
    TB_TEST_EXPECT(tb_actor_is_none(tb_scene_next_sibling(scene, actor)));
    /* Enabled is its own and every parent's. */
    TB_TEST_EXPECT(!tb_actor_enabled(scene, tb_scene_find(scene, "ship/wing/tip")));
    TB_TEST_EXPECT(tb_actor_enabled(scene, tb_scene_find(scene, "ship/gun")));
    actor = tb_scene_find(scene, "ship/wing/tip");
    TB_TEST_EXPECT_STRING(tb_actor_id(scene, tb_scene_parent(scene, actor)), ==, "wing");
    TB_TEST_EXPECT_UINT(tb_actor_path(scene, actor, path, sizeof(path)), ==, 13);
    TB_TEST_EXPECT_STRING(path, ==, "ship/wing/tip");
    TB_TEST_EXPECT(tb_actor_is_none(tb_scene_find(scene, "ship/nobody")));
    TB_TEST_EXPECT(tb_actor_is_none(tb_scene_find(scene, "")));
    TB_TEST_EXPECT(tb_actor_is_none(tb_scene_find(scene, "ship//gun")));
    tb_scene_destroy(scene);
    fixture_close(&test);
}

/* A placed scene's actors become the actor's children, before its own, and
 * its overrides change them there alone. */
TB_TEST(scene_graph, an_instance_places_a_scene_with_its_overrides)
{
    fixture test = {0};
    tb_scene *scene = NULL;
    tb_actor gun = TB_ACTOR_NONE;
    tb_actor child = TB_ACTOR_NONE;
    const tb_data_node *mesh = NULL;
    double color[4] = {0.0, 0.0, 0.0, 0.0};

    fixture_open(&test, level_files, TB_TEST_COUNT_OF(level_files));
    TB_TEST_REQUIRE_UINT(tb_scene_load(test.registry, test.vfs, "/Game/level.scene.json", NULL,
                                       &scene, test.diagnostics),
                         ==, TB_SCENE_OK);
    gun = tb_scene_find(scene, "ship/gun");
    child = tb_scene_first_child(scene, gun);
    TB_TEST_EXPECT_STRING(tb_actor_id(scene, child), ==, "sight");
    child = tb_scene_next_sibling(scene, child);
    TB_TEST_EXPECT_STRING(tb_actor_id(scene, child), ==, "barrel");
    child = tb_scene_next_sibling(scene, child);
    TB_TEST_EXPECT_STRING(tb_actor_id(scene, child), ==, "muzzle");
    mesh = tb_actor_component(scene, tb_scene_find(scene, "ship/gun/barrel"), "mesh");
    TB_TEST_REQUIRE_POINTER(mesh, !=, NULL);
    TB_TEST_EXPECT(!tb_data_bool(tb_data_get(mesh, "visible")));
    TB_TEST_EXPECT(tb_data_bool(tb_data_get(mesh, "cast_shadows")));
    TB_TEST_REQUIRE(tb_data_floats(
        tb_data_get(tb_actor_component(scene, tb_scene_find(scene, "ship/gun/barrel"), "light"),
                    "color"),
        color, 4));
    TB_TEST_EXPECT_FLOAT(color[1], ==, 0.5);
    TB_TEST_EXPECT_FLOAT(color[0], ==, 1.0);
    /* The checked tree describes what was placed by its types. */
    TB_TEST_REQUIRE_POINTER(tb_data_node_type(mesh), !=, NULL);
    TB_TEST_EXPECT_UINT(tb_scene_actor_count(scene), ==, 9);
    tb_scene_destroy(scene);
    fixture_close(&test);
}

TB_TEST(scene_graph, an_override_of_nothing_is_an_error)
{
    static const memory_file files[] = {
        {"Game/a.scene.json",
         HEAD "\"id\":\"a\",\"actors\":{\"gun\":{\"instance\":\"/Game/gun.scene.json\","
              "\"overrides\":{\"nobody/mesh.visible\":false,\"barrel/mesh.colour\":1,"
              "\"barrel.visible\":true}}}}"},
        {"Game/gun.scene.json",
         HEAD "\"id\":\"gun\",\"actors\":{\"barrel\":{\"components\":{\"mesh\":{\"mesh\":"
              "\"/Game/barrel.mesh\"}}}}}"},
        {"Game/barrel.mesh", "a mesh"},
    };
    fixture test = {0};
    tb_scene *scene = NULL;
    tb_data_diagnostic diagnostic = {0};

    fixture_open(&test, files, TB_TEST_COUNT_OF(files));
    TB_TEST_EXPECT_UINT(tb_scene_load(test.registry, test.vfs, "/Game/a.scene.json", NULL, &scene,
                                      test.diagnostics),
                        ==, TB_SCENE_INVALID);
    TB_TEST_EXPECT_POINTER(scene, ==, NULL);
    TB_TEST_REQUIRE_UINT(tb_data_diagnostics_errors(test.diagnostics), ==, 3);
    tb_data_diagnostics_at(test.diagnostics, 0, &diagnostic);
    TB_TEST_EXPECT_STRING(diagnostic.reason, ==, "an override of no actor of the instance");
    TB_TEST_EXPECT_STRING(diagnostic.file, ==, "/Game/a.scene.json");
    TB_TEST_EXPECT_STRING(diagnostic.path, ==, "$.actors.gun.overrides[\"nobody/mesh.visible\"]");
    TB_TEST_EXPECT_UINT(diagnostic.line, ==, 1);
    tb_data_diagnostics_at(test.diagnostics, 1, &diagnostic);
    TB_TEST_EXPECT_STRING(diagnostic.reason, ==, "an override of no component's field");
    tb_data_diagnostics_at(test.diagnostics, 2, &diagnostic);
    TB_TEST_EXPECT_STRING(diagnostic.reason, ==,
                          "expected an override of <actor path>/<component>.<field>");
    fixture_close(&test);
}

/* An override puts its value where it names, whatever the value is, and
 * the merged document is then checked again by its types. That check's
 * result was thrown away with its diagnostics: a visible that is a string
 * loaded as OK, with nothing said. */
TB_TEST(scene_graph, an_override_of_the_wrong_kind_is_an_error_of_the_load)
{
    static const memory_file files[] = {
        {"Game/a.scene.json",
         HEAD "\"id\":\"a\",\"actors\":{\"gun\":{\"instance\":\"/Game/gun.scene.json\","
              "\"overrides\":{\"barrel/mesh.visible\":\"yes\"}}}}"},
        {"Game/gun.scene.json",
         HEAD "\"id\":\"gun\",\"actors\":{\"barrel\":{\"components\":{\"mesh\":{\"mesh\":"
              "\"/Game/barrel.mesh\"}}}}}"},
        {"Game/barrel.mesh", "a mesh"},
    };
    fixture test = {0};
    tb_scene *scene = NULL;
    tb_data_diagnostic diagnostic = {0};

    fixture_open(&test, files, TB_TEST_COUNT_OF(files));
    TB_TEST_EXPECT_UINT(tb_scene_load(test.registry, test.vfs, "/Game/a.scene.json", NULL, &scene,
                                      test.diagnostics),
                        ==, TB_SCENE_INVALID);
    TB_TEST_EXPECT_POINTER(scene, ==, NULL);
    tb_scene_destroy(scene);
    TB_TEST_REQUIRE_UINT(tb_data_diagnostics_errors(test.diagnostics), ==, 1);
    tb_data_diagnostics_at(test.diagnostics, 0, &diagnostic);
    TB_TEST_EXPECT_STRING(diagnostic.path, ==,
                          "$.actors.gun.children.barrel.components.mesh.visible");
    fixture_close(&test);
}

/* A scene spawned at run time is merged and checked the same way, and the
 * same result was thrown away: the spawn said OK. Refused, it leaves the
 * scene as it was. */
TB_TEST(scene_graph, a_spawned_scene_whose_merge_is_wrong_is_refused_and_leaves_no_actor)
{
    static const memory_file files[] = {
        {"Game/level.scene.json", HEAD "\"id\":\"level\",\"actors\":{\"ship\":{}}}"},
        {"Game/turret.scene.json",
         HEAD "\"id\":\"turret\",\"actors\":{\"gun\":{\"instance\":\"/Game/gun.scene.json\","
              "\"overrides\":{\"barrel/mesh.visible\":\"yes\"}}}}"},
        {"Game/gun.scene.json",
         HEAD "\"id\":\"gun\",\"actors\":{\"barrel\":{\"components\":{\"mesh\":{\"mesh\":"
              "\"/Game/barrel.mesh\"}}}}}"},
        {"Game/barrel.mesh", "a mesh"},
    };
    fixture test = {0};
    tb_scene *scene = NULL;
    tb_actor spawned = TB_ACTOR_NONE;

    fixture_open(&test, files, TB_TEST_COUNT_OF(files));
    TB_TEST_REQUIRE_UINT(tb_scene_load(test.registry, test.vfs, "/Game/level.scene.json", NULL,
                                       &scene, test.diagnostics),
                         ==, TB_SCENE_OK);
    const size_t actors = tb_scene_actor_count(scene);
    TB_TEST_EXPECT_UINT(tb_scene_spawn(scene, tb_scene_find(scene, "ship"), "turret",
                                       "/Game/turret.scene.json", &spawned, test.diagnostics),
                        ==, TB_SCENE_INVALID);
    TB_TEST_EXPECT(tb_actor_is_none(spawned));
    TB_TEST_EXPECT_UINT(tb_data_diagnostics_errors(test.diagnostics), ==, 1);
    TB_TEST_EXPECT_UINT(tb_scene_actor_count(scene), ==, actors);
    TB_TEST_EXPECT(tb_actor_is_none(tb_scene_find(scene, "ship/turret")));
    /* The ID is free again: a scene that is right takes it. */
    TB_TEST_EXPECT_UINT(tb_scene_spawn(scene, tb_scene_find(scene, "ship"), "turret",
                                       "/Game/gun.scene.json", &spawned, test.diagnostics),
                        ==, TB_SCENE_OK);
    TB_TEST_EXPECT(tb_scene_alive(scene, tb_scene_find(scene, "ship/turret/barrel")));
    tb_scene_destroy(scene);
    fixture_close(&test);
}

/* A scene that extends a base has the base's actors, with its own merged in by ID. */
TB_TEST(scene_graph, a_scene_extends_its_base)
{
    static const memory_file files[] = {
        {"Game/base.scene.json",
         HEAD "\"id\":\"base\",\"actors\":{\"lamp\":{\"name\":\"Lamp\",\"components\":{"
              "\"light\":{\"intensity\":1},\"transform\":{\"position\":[1,2,3]}},\"children\":{"
              "\"bulb\":{}}},\"floor\":{}}}"},
        {"Game/night.scene.json",
         HEAD "\"id\":\"night\",\"extends\":\"/Game/base.scene.json\",\"role\":\"overlay\","
              "\"actors\":{\"lamp\":{\"name\":\"Night lamp\",\"components\":{\"light\":{"
              "\"intensity\":3}},\"children\":{\"moth\":{}}},\"moon\":{}}}"},
    };
    fixture test = {0};
    tb_scene *scene = NULL;
    tb_actor lamp = TB_ACTOR_NONE;
    double position[3] = {0.0, 0.0, 0.0};

    fixture_open(&test, files, TB_TEST_COUNT_OF(files));
    TB_TEST_REQUIRE_UINT(tb_scene_load(test.registry, test.vfs, "/Game/night.scene.json", NULL,
                                       &scene, test.diagnostics),
                         ==, TB_SCENE_OK);
    TB_TEST_EXPECT_STRING(tb_scene_role(scene), ==, "overlay");
    lamp = tb_scene_find(scene, "lamp");
    TB_TEST_EXPECT_STRING(tb_actor_name(scene, lamp), ==, "Night lamp");
    TB_TEST_EXPECT_FLOAT(
        tb_data_float(tb_data_get(tb_actor_component(scene, lamp, "light"), "intensity")), ==, 3.0);
    TB_TEST_REQUIRE(tb_data_floats(
        tb_data_get(tb_actor_component(scene, lamp, "transform"), "position"), position, 3));
    TB_TEST_EXPECT_FLOAT(position[2], ==, 3.0);
    TB_TEST_EXPECT(tb_scene_alive(scene, tb_scene_find(scene, "lamp/bulb")));
    TB_TEST_EXPECT(tb_scene_alive(scene, tb_scene_find(scene, "lamp/moth")));
    TB_TEST_EXPECT(tb_scene_alive(scene, tb_scene_find(scene, "floor")));
    TB_TEST_EXPECT(tb_scene_alive(scene, tb_scene_find(scene, "moon")));
    TB_TEST_EXPECT_UINT(tb_scene_actor_count(scene), ==, 5);
    tb_scene_destroy(scene);
    fixture_close(&test);
}

TB_TEST(scene_graph, cycles_and_missing_scenes_are_refused)
{
    static const memory_file files[] = {
        {"Game/a.scene.json",
         HEAD "\"id\":\"a\",\"actors\":{\"b\":{\"instance\":\"/Game/b.scene.json\"}}}"},
        {"Game/b.scene.json", HEAD "\"id\":\"b\",\"extends\":\"/Game/a.scene.json\"}"},
        {"Game/c.scene.json",
         HEAD "\"id\":\"c\",\"actors\":{\"d\":{\"instance\":\"/Game/gone.scene.json\"}}}"},
    };
    fixture test = {0};
    tb_scene *scene = NULL;

    fixture_open(&test, files, TB_TEST_COUNT_OF(files));
    TB_TEST_EXPECT_UINT(tb_scene_load(test.registry, test.vfs, "/Game/a.scene.json", NULL, &scene,
                                      test.diagnostics),
                        ==, TB_SCENE_TOO_DEEP);
    TB_TEST_EXPECT_POINTER(scene, ==, NULL);
    tb_data_diagnostics_clear(test.diagnostics);
    /* A scene placed that is not there is a reference to no file, as any is. */
    TB_TEST_EXPECT_UINT(tb_scene_load(test.registry, test.vfs, "/Game/c.scene.json", NULL, &scene,
                                      test.diagnostics),
                        ==, TB_SCENE_INVALID);
    {
        tb_data_diagnostic diagnostic = {0};
        TB_TEST_REQUIRE_UINT(tb_data_diagnostics_count(test.diagnostics), ==, 1);
        tb_data_diagnostics_at(test.diagnostics, 0, &diagnostic);
        TB_TEST_EXPECT_STRING(diagnostic.reason, ==, "no such file");
        TB_TEST_EXPECT_STRING(diagnostic.path, ==, "$.actors.d.instance");
    }
    TB_TEST_EXPECT_UINT(tb_scene_load(test.registry, test.vfs, "/Game/none.scene.json", NULL,
                                      &scene, test.diagnostics),
                        ==, TB_SCENE_NOT_FOUND);
    TB_TEST_EXPECT_UINT(
        tb_scene_load(test.registry, test.vfs, "Game/a.scene.json", NULL, &scene, test.diagnostics),
        ==, TB_SCENE_NOT_FOUND);
    TB_TEST_EXPECT_STRING(tb_scene_result_name(TB_SCENE_TOO_DEEP), ==, "too deep");
    TB_TEST_EXPECT_STRING(tb_scene_result_name((tb_scene_result)99), ==, "unknown result");
    fixture_close(&test);
}

TB_TEST(scene_graph, a_removed_actor_takes_its_children_and_its_handles_go_stale)
{
    fixture test = {0};
    tb_scene *scene = NULL;
    tb_actor ship = TB_ACTOR_NONE;
    tb_actor tip = TB_ACTOR_NONE;
    fixture_open(&test, level_files, TB_TEST_COUNT_OF(level_files));
    TB_TEST_REQUIRE_UINT(tb_scene_load(test.registry, test.vfs, "/Game/level.scene.json", NULL,
                                       &scene, test.diagnostics),
                         ==, TB_SCENE_OK);
    ship = tb_scene_find(scene, "ship");
    tip = tb_scene_find(scene, "ship/wing/tip");
    tb_scene_remove(scene, tb_scene_find(scene, "beacon"));
    TB_TEST_EXPECT_UINT(tb_scene_actor_count(scene), ==, 8);
    tb_scene_remove(scene, ship);
    TB_TEST_EXPECT(!tb_scene_alive(scene, ship));
    TB_TEST_EXPECT(!tb_scene_alive(scene, tip));
    TB_TEST_EXPECT(!tb_scene_alive(scene, TB_ACTOR_NONE));
    TB_TEST_EXPECT_UINT(tb_scene_actor_count(scene), ==, 1);
    TB_TEST_EXPECT_STRING(tb_actor_id(scene, tb_scene_first_child(scene, TB_ACTOR_NONE)), ==,
                          "camera");
    TB_TEST_EXPECT(
        tb_actor_is_none(tb_scene_next_sibling(scene, tb_scene_first_child(scene, TB_ACTOR_NONE))));
    TB_TEST_EXPECT(tb_actor_is_none(tb_scene_find(scene, "ship")));
    tb_scene_destroy(scene);
    fixture_close(&test);
}

static tb_scene *load_or_fail(fixture *test, const char *path)
{
    tb_scene *scene = NULL;
    TB_TEST_REQUIRE_UINT(
        tb_scene_load(test->registry, test->vfs, path, NULL, &scene, test->diagnostics), ==,
        TB_SCENE_OK);
    return scene;
}

/* An overlay pauses what is under it; replacing empties the stack first. */
TB_TEST(scene_graph, the_stack_pauses_what_is_under_an_overlay)
{
    static const memory_file files[] = {
        {"Game/level.scene.json", HEAD "\"id\":\"level\"}"},
        {"Game/hud.scene.json", HEAD "\"id\":\"hud\",\"role\":\"menu\"}"},
        {"Game/pause.scene.json", HEAD "\"id\":\"pause\",\"role\":\"overlay\"}"},
    };
    fixture test = {0};
    tb_scene_stack *const stack = tb_scene_stack_create();

    fixture_open(&test, files, TB_TEST_COUNT_OF(files));
    (void)tb_scene_stack_push(stack, load_or_fail(&test, "/Game/level.scene.json"));
    (void)tb_scene_stack_push(stack, load_or_fail(&test, "/Game/hud.scene.json"));
    TB_TEST_EXPECT(!tb_scene_stack_paused(stack, 0));
    (void)tb_scene_stack_push(stack, load_or_fail(&test, "/Game/pause.scene.json"));
    TB_TEST_EXPECT_UINT(tb_scene_stack_count(stack), ==, 3);
    TB_TEST_EXPECT(tb_scene_stack_paused(stack, 0));
    TB_TEST_EXPECT(tb_scene_stack_paused(stack, 1));
    TB_TEST_EXPECT(!tb_scene_stack_paused(stack, 2));
    TB_TEST_EXPECT(tb_scene_stack_pop(stack));
    TB_TEST_EXPECT(!tb_scene_stack_paused(stack, 0));
    (void)tb_scene_stack_replace(stack, load_or_fail(&test, "/Game/pause.scene.json"));
    TB_TEST_EXPECT_UINT(tb_scene_stack_count(stack), ==, 1);
    TB_TEST_EXPECT_STRING(tb_scene_path(tb_scene_stack_at(stack, 0)), ==, "/Game/pause.scene.json");
    TB_TEST_EXPECT(tb_scene_stack_pop(stack));
    TB_TEST_EXPECT(!tb_scene_stack_pop(stack));
    (void)tb_scene_stack_push(stack, load_or_fail(&test, "/Game/level.scene.json"));
    tb_scene_stack_destroy(stack);
    fixture_close(&test);
}

/* A splash that times out to the title, which plays on an event, with its fade. */
TB_TEST(scene_graph, a_flow_moves_on_events_and_timeouts)
{
    static const char project_text[] =
        "{\"format\":\"badger-project\",\"version\":1,\"id\":\"io.a.b\",\"name\":\"A\","
        "\"flow\":{\"initial\":\"splash\",\"states\":{"
        "\"splash\":{\"scene\":\"/Game/splash.scene.json\",\"transitions\":["
        "{\"on\":\"timeout\",\"after\":2,\"to\":\"title\"}]},"
        "\"title\":{\"scene\":\"/Game/title.scene.json\",\"transitions\":["
        "{\"on\":\"play\",\"to\":\"game\",\"fade\":{\"duration\":1,\"easing\":\"cubic\","
        "\"color\":[1,1,1,1]}}]},"
        "\"game\":{\"scene\":\"/Game/game.scene.json\"}}}}";
    tb_data_registry *const registry = tb_data_registry_create(NULL);
    tb_data_document *project = NULL;
    tb_flow *flow = NULL;
    tb_flow_change change = {0};

    TB_TEST_REQUIRE_UINT(tb_data_register_engine(registry), ==, TB_DATA_OK);
    TB_TEST_REQUIRE_UINT(
        tb_data_load(registry, project_text, sizeof(project_text) - 1, NULL, &project, NULL), ==,
        TB_DATA_OK);
    TB_TEST_REQUIRE(tb_flow_create(project, &flow));
    TB_TEST_EXPECT_STRING(tb_flow_state(flow), ==, "splash");
    TB_TEST_EXPECT_STRING(tb_flow_scene(flow), ==, "/Game/splash.scene.json");
    TB_TEST_EXPECT(!tb_flow_send(flow, "play", &change));
    TB_TEST_EXPECT(!tb_flow_update(flow, 1.5, &change));
    TB_TEST_REQUIRE(tb_flow_update(flow, 0.5, &change));
    TB_TEST_EXPECT_STRING(change.state, ==, "title");
    TB_TEST_EXPECT_STRING(change.scene, ==, "/Game/title.scene.json");
    TB_TEST_EXPECT_FLOAT(change.fade, ==, 0.35);
    TB_TEST_EXPECT_STRING(change.easing, ==, "smooth");
    /* The title has no timeout; time alone does not move it. */
    TB_TEST_EXPECT(!tb_flow_update(flow, 100.0, &change));
    TB_TEST_REQUIRE(tb_flow_send(flow, "play", &change));
    TB_TEST_EXPECT_STRING(change.state, ==, "game");
    TB_TEST_EXPECT_FLOAT(change.fade, ==, 1.0);
    TB_TEST_EXPECT_STRING(change.easing, ==, "cubic");
    TB_TEST_EXPECT_FLOAT(change.color[0], ==, 1.0);
    TB_TEST_EXPECT(!tb_flow_send(flow, "play", NULL));
    tb_flow_destroy(flow);
    tb_data_document_destroy(project);

    /* A project without a flow has none. */
    TB_TEST_REQUIRE_UINT(
        tb_data_load(registry,
                     "{\"format\":\"badger-project\",\"version\":1,\"id\":\"io.a.b\","
                     "\"name\":\"A\",\"startup\":{\"scene\":\"/Game/a.scene.json\"}}",
                     tb_str_length("{\"format\":\"badger-project\",\"version\":1,"
                                   "\"id\":\"io.a.b\",\"name\":\"A\",\"startup\":{"
                                   "\"scene\":\"/Game/a.scene.json\"}}"),
                     NULL, &project, NULL),
        ==, TB_DATA_OK);
    TB_TEST_EXPECT(!tb_flow_create(project, &flow));
    TB_TEST_EXPECT_POINTER(flow, ==, NULL);
    tb_data_document_destroy(project);
    tb_data_registry_destroy(registry);
}
