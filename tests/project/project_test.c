/* Projects: project.json read from a project's directory, its content
 * mounted, its defaults of settings layered under the player's, the scene it
 * starts in, and the check an export makes of it and every scene it names. */
#include "badger/data.h"
#include "badger/engine_settings.h"
#include "badger/fs.h"
#include "badger/memory.h"
#include "badger/path.h"
#include "badger/project.h"
#include "badger/settings.h"
#include "badger/str.h"
#include "badger/test.h"
#include "badger/vfs.h"

#include <string.h>

/* Files at most a test's directory holds, its directories counted. */
#define TREE_MOST 16

/* A project's directory, made for a test and removed after it. */
typedef struct tree
{
    char root[4096];
    char *made[TREE_MOST]; /* files and directories, in the order made */
    size_t count;
} tree;

static void tree_open(tree *files)
{
    *files = TB_LITERAL(tree) TB_ZERO;
    TB_TEST_REQUIRE_UINT(
        tb_fs_temp_directory(TB_LITERAL(tb_path_view){0}, files->root, sizeof(files->root)), ==,
        TB_FS_OK);
}

static char *tree_path(const tree *files, const char *name)
{
    tb_path_result result = TB_PATH_OK;
    char *const path =
        tb_path_join_new(NULL, tb_fs_native_style(),
                         TB_LITERAL(tb_path_view){files->root, tb_str_length(files->root)},
                         TB_LITERAL(tb_path_view){name, tb_str_length(name)}, &result);
    TB_TEST_REQUIRE_POINTER(path, !=, NULL);
    return path;
}

static void tree_directory(tree *files, const char *name)
{
    char *const path = tree_path(files, name);
    TB_TEST_REQUIRE_UINT(tb_fs_make_directory(TB_LITERAL(tb_path_view){path, tb_str_length(path)}),
                         ==, TB_FS_OK);
    TB_TEST_REQUIRE_UINT(files->count, <, TREE_MOST);
    files->made[files->count] = path;
    files->count++;
}

static void tree_file(tree *files, const char *name, const char *text)
{
    char *const path = tree_path(files, name);
    TB_TEST_REQUIRE_UINT(tb_fs_write_file(TB_LITERAL(tb_path_view){path, tb_str_length(path)}, text,
                                          tb_str_length(text)),
                         ==, TB_FS_OK);
    TB_TEST_REQUIRE_UINT(files->count, <, TREE_MOST);
    files->made[files->count] = path;
    files->count++;
}

static void tree_close(tree *files)
{
    for (size_t index = files->count; index > 0; index--)
    {
        char *const path = files->made[index - 1];
        TB_TEST_EXPECT_UINT(tb_fs_remove(TB_LITERAL(tb_path_view){path, tb_str_length(path)}), ==,
                            TB_FS_OK);
        tb_str_free(NULL, path);
    }
    TB_TEST_EXPECT_UINT(
        tb_fs_remove(TB_LITERAL(tb_path_view){files->root, tb_str_length(files->root)}), ==,
        TB_FS_OK);
}

static const char game_project[] =
    "{\"format\":\"badger-project\",\"version\":1,\"id\":\"io.github.someone.game\","
    "\"name\":\"Game\",\"copyright\":\"Copyright 2026 someone\",\"icon\":\"/Game/icon.png\","
    "\"startup\":{\"scene\":\"/Game/Scenes/play.scene.json\"},"
    "\"settings\":{\"defaults\":{\"display.vsync\":\"off\",\"audio.master_volume\":0.5,"
    "\"display.frame_limit\":60},\"development\":{\"display.frame_limit\":30},"
    "\"release\":{\"display.frame_limit\":120}}}";

static void game_tree(tree *files)
{
    tree_open(files);
    tree_file(files, "project.json", game_project);
    tree_directory(files, "Content");
    tree_file(files, "Content/icon.png", "not really a png");
    tree_directory(files, "Content/Scenes");
    tree_file(files, "Content/Scenes/play.scene.json",
              "{\"format\":\"badger-scene\",\"version\":1,\"id\":\"play\",\"actors\":{\"spawn\":{"
              "\"components\":{\"spawner\":{\"scene\":\"/Game/Scenes/enemy.scene.json\"}}}}}");
    tree_file(files, "Content/Scenes/enemy.scene.json",
              "{\"format\":\"badger-scene\",\"version\":1,\"id\":\"enemy\",\"actors\":{\"body\":{"
              "\"components\":{\"sprite\":{\"sheet\":\"/Game/enemy.sprites.json\"}}}}}");
}

static tb_data_registry *engine_registry(void)
{
    tb_data_registry *const registry = tb_data_registry_create(NULL);
    TB_TEST_REQUIRE_UINT(tb_data_register_engine(registry), ==, TB_DATA_OK);
    return registry;
}

TB_TEST(project_boot, a_project_is_read_from_its_directory)
{
    tree files = TB_ZERO;
    tb_data_registry *const registry = engine_registry();
    tb_project *project = NULL;

    game_tree(&files);
    TB_TEST_REQUIRE_UINT(tb_project_load(registry, files.root, NULL, &project, NULL), ==,
                         TB_PROJECT_OK);
    TB_TEST_EXPECT_STRING(tb_project_id(project), ==, "io.github.someone.game");
    TB_TEST_EXPECT_STRING(tb_project_name(project), ==, "Game");
    /* A version 1 game is a version 2 app. */
    TB_TEST_EXPECT_STRING(tb_project_type(project), ==, "app");
    TB_TEST_EXPECT(tb_project_is_application(project));
    TB_TEST_EXPECT_STRING(tb_project_start_scene(project), ==, "/Game/Scenes/play.scene.json");
    TB_TEST_EXPECT_STRING(tb_data_document_format(tb_project_document(project)), ==,
                          "badger-project");
    tb_project_destroy(project);
    tree_close(&files);
    tb_data_registry_destroy(registry);
}

/* A tool runs with no start-up scene, which only an app or a plugin starts
 * in, and says its type. */
TB_TEST(project_boot, a_tool_loads_to_run_without_a_scene)
{
    tree files = TB_ZERO;
    tb_data_registry *const registry = engine_registry();
    tb_project *project = NULL;
    const tb_project_options options = {.stage = TB_DATA_STAGE_RUN, .development = true};

    tree_open(&files);
    tree_file(&files, "project.json",
              "{\"format\":\"badger-project\",\"version\":2,\"type\":\"tool\","
              "\"id\":\"io.a.greet\",\"name\":\"Greet\"}");
    TB_TEST_REQUIRE_UINT(tb_project_load(registry, files.root, &options, &project, NULL), ==,
                         TB_PROJECT_OK);
    TB_TEST_EXPECT_STRING(tb_project_type(project), ==, "tool");
    TB_TEST_EXPECT(!tb_project_is_application(project));
    tb_project_destroy(project);
    tree_close(&files);
    tb_data_registry_destroy(registry);
}

/* With a flow, the project starts in its initial state's scene. */
TB_TEST(project_boot, a_flow_starts_in_its_initial_state)
{
    tree files = TB_ZERO;
    tb_data_registry *const registry = engine_registry();
    tb_project *project = NULL;

    tree_open(&files);
    tree_file(&files, "project.json",
              "{\"format\":\"badger-project\",\"version\":1,\"id\":\"io.a.b\",\"name\":\"A\","
              "\"kind\":\"application\",\"startup\":{\"scene\":\"/Game/unused.scene.json\"},"
              "\"flow\":{\"initial\":\"splash\",\"states\":{\"splash\":{\"scene\":"
              "\"/Game/splash.scene.json\"}}}}");
    TB_TEST_REQUIRE_UINT(tb_project_load(registry, files.root, NULL, &project, NULL), ==,
                         TB_PROJECT_OK);
    TB_TEST_EXPECT_STRING(tb_project_start_scene(project), ==, "/Game/splash.scene.json");
    TB_TEST_EXPECT(tb_project_is_application(project));
    tb_project_destroy(project);
    tree_close(&files);
    tb_data_registry_destroy(registry);
}

TB_TEST(project_boot, a_project_that_cannot_be_read_says_why)
{
    tree files = TB_ZERO;
    tb_data_registry *const registry = engine_registry();
    tb_data_diagnostics *const diagnostics = tb_data_diagnostics_create();
    tb_project *project = NULL;
    tb_data_diagnostic diagnostic = TB_ZERO;
    char *path = NULL;

    tree_open(&files);
    TB_TEST_EXPECT_UINT(tb_project_load(registry, "relative/game", NULL, &project, diagnostics), ==,
                        TB_PROJECT_NOT_FOUND);
    TB_TEST_EXPECT_UINT(tb_project_load(registry, files.root, NULL, &project, diagnostics), ==,
                        TB_PROJECT_NOT_FOUND);
    TB_TEST_REQUIRE_UINT(tb_data_diagnostics_count(diagnostics), ==, 2);
    tb_data_diagnostics_at(diagnostics, 0, &diagnostic);
    TB_TEST_EXPECT_STRING(diagnostic.reason, ==, "a project's directory is an absolute path");
    tb_data_diagnostics_at(diagnostics, 1, &diagnostic);
    TB_TEST_EXPECT_STRING(diagnostic.reason, ==, "no project file");

    /* A file with errors names itself in each of them. */
    tree_file(&files, "project.json", "{\"format\":\"badger-project\",\"version\":1,\"id\":\"x\"}");
    tb_data_diagnostics_clear(diagnostics);
    TB_TEST_EXPECT_UINT(tb_project_load(registry, files.root, NULL, &project, diagnostics), ==,
                        TB_PROJECT_INVALID);
    TB_TEST_EXPECT_POINTER(project, ==, NULL);
    TB_TEST_REQUIRE_UINT(tb_data_diagnostics_errors(diagnostics), ==, 3);
    tb_data_diagnostics_at(diagnostics, 0, &diagnostic);
    path = tree_path(&files, "project.json");
    TB_TEST_EXPECT_STRING(diagnostic.file, ==, path);
    tb_str_free(NULL, path);
    /* Another format than a project's is refused. */
    tree_close(&files);
    tree_open(&files);
    tree_file(&files, "project.json", "{\"format\":\"badger-scene\",\"version\":1,\"id\":\"x\"}");
    tb_data_diagnostics_clear(diagnostics);
    TB_TEST_EXPECT_UINT(tb_project_load(registry, files.root, NULL, &project, diagnostics), ==,
                        TB_PROJECT_INVALID);
    tree_close(&files);
    tb_data_diagnostics_destroy(diagnostics);
    tb_data_registry_destroy(registry);
    TB_TEST_EXPECT_STRING(tb_project_result_name(TB_PROJECT_MOUNT_FAILED), ==, "mount failed");
    TB_TEST_EXPECT_STRING(tb_project_result_name((tb_project_result)99), ==, "unknown result");
}

/* In development the content's directories are mounted, where /Game names them. */
TB_TEST(project_boot, development_mounts_the_content_directories)
{
    tree files = TB_ZERO;
    tb_data_registry *const registry = engine_registry();
    tb_data_diagnostics *const diagnostics = tb_data_diagnostics_create();
    tb_vfs *const vfs = tb_vfs_create(NULL);
    tb_project *project = NULL;
    tb_vfs_info info = TB_ZERO;
    const tb_project_options development = {.development = true};

    game_tree(&files);
    TB_TEST_REQUIRE_UINT(tb_project_load(registry, files.root, &development, &project, NULL), ==,
                         TB_PROJECT_OK);
    TB_TEST_REQUIRE_UINT(tb_project_mount(project, vfs, NULL, diagnostics), ==, TB_PROJECT_OK);
    TB_TEST_EXPECT_UINT(tb_vfs_query(vfs, "Game/Scenes/play.scene.json", 27, &info), ==, TB_VFS_OK);
    TB_TEST_EXPECT_UINT(info.kind, ==, TB_VFS_FILE);
    tb_project_destroy(project);

    /* A release mounts the packages, and a package not there is reported where it is named. */
    tree_close(&files);
    tree_open(&files);
    tree_file(&files, "project.json",
              "{\"format\":\"badger-project\",\"version\":1,\"id\":\"io.a.b\",\"name\":\"A\","
              "\"startup\":{\"scene\":\"/Game/a.scene.json\"},\"content\":{\"packages\":["
              "{\"path\":\"game.pkg\"}]}}");
    TB_TEST_REQUIRE_UINT(tb_project_load(registry, files.root, NULL, &project, NULL), ==,
                         TB_PROJECT_OK);
    TB_TEST_EXPECT_UINT(tb_project_mount(project, vfs, NULL, diagnostics), ==,
                        TB_PROJECT_MOUNT_FAILED);
    TB_TEST_REQUIRE_UINT(tb_data_diagnostics_errors(diagnostics), ==, 1);
    {
        tb_data_diagnostic diagnostic = TB_ZERO;
        tb_data_diagnostics_at(diagnostics, 0, &diagnostic);
        TB_TEST_EXPECT_STRING(diagnostic.path, ==, "$.content.packages[0].path");
        TB_TEST_EXPECT_STRING(diagnostic.reason, ==, "cannot be mounted");
    }
    tb_project_destroy(project);
    tb_vfs_destroy(vfs);
    tree_close(&files);
    tb_data_diagnostics_destroy(diagnostics);
    tb_data_registry_destroy(registry);
}

/* The project's defaults go under the player's: in the default file's layer,
 * the build's own over those of every build. */
TB_TEST(project_boot, settings_defaults_are_layered_under_the_players)
{
    tree files = TB_ZERO;
    tb_data_registry *const registry = engine_registry();
    tb_settings *const settings = tb_settings_create();
    tb_engine_settings engine = TB_ZERO;
    tb_project *project = NULL;
    const tb_project_options development = {.development = true};

    tb_engine_settings_add(settings, NULL, &engine);
    game_tree(&files);
    TB_TEST_REQUIRE_UINT(tb_project_load(registry, files.root, &development, &project, NULL), ==,
                         TB_PROJECT_OK);
    TB_TEST_REQUIRE_UINT(tb_project_apply_settings(project, settings, NULL), ==, TB_PROJECT_OK);
    TB_TEST_EXPECT_INT(tb_setting_integer(engine.display.frame_limit), ==, 30);
    TB_TEST_EXPECT_FLOAT(tb_setting_number(engine.audio.master_volume), ==, 0.5);
    TB_TEST_EXPECT_UINT(tb_setting_source(engine.display.vsync), ==, TB_SETTING_LAYER_DEFAULT_FILE);
    /* The player's choice is over the project's. */
    TB_TEST_REQUIRE_UINT(
        tb_settings_set(settings, TB_SETTING_LAYER_PLAYER_FILE, "display.frame_limit", "144", NULL),
        ==, TB_SETTING_OK);
    TB_TEST_EXPECT_INT(tb_setting_integer(engine.display.frame_limit), ==, 144);
    tb_project_destroy(project);
    TB_TEST_REQUIRE_UINT(tb_project_load(registry, files.root, NULL, &project, NULL), ==,
                         TB_PROJECT_OK);
    tb_setting_clear(engine.display.frame_limit, TB_SETTING_LAYER_PLAYER_FILE);
    TB_TEST_REQUIRE_UINT(tb_project_apply_settings(project, settings, NULL), ==, TB_PROJECT_OK);
    TB_TEST_EXPECT_INT(tb_setting_integer(engine.display.frame_limit), ==, 120);
    tb_project_destroy(project);
    tree_close(&files);
    tb_settings_destroy(settings);
    tb_data_registry_destroy(registry);
}

/* A setting not there, and a value one refuses, are each reported where
 * they are written, and the rest are applied. */
TB_TEST(project_boot, settings_a_project_cannot_set_are_reported)
{
    tree files = TB_ZERO;
    tb_data_registry *const registry = engine_registry();
    tb_data_diagnostics *const diagnostics = tb_data_diagnostics_create();
    tb_settings *const settings = tb_settings_create();
    tb_engine_settings engine = TB_ZERO;
    tb_project *project = NULL;
    tb_data_diagnostic diagnostic = TB_ZERO;

    tb_engine_settings_add(settings, NULL, &engine);
    tree_open(&files);
    tree_file(&files, "project.json",
              "{\"format\":\"badger-project\",\"version\":1,\"id\":\"io.a.b\",\"name\":\"A\","
              "\"startup\":{\"scene\":\"/Game/a.scene.json\"},\"settings\":{\"defaults\":{"
              "\"display.vsync\":\"sometimes\",\"no.such\":1,\"display.frame_limit\":[1],"
              "\"audio.master_volume\":0.25}}}");
    TB_TEST_REQUIRE_UINT(tb_project_load(registry, files.root, NULL, &project, NULL), ==,
                         TB_PROJECT_OK);
    TB_TEST_EXPECT_UINT(tb_project_apply_settings(project, settings, diagnostics), ==,
                        TB_PROJECT_INVALID);
    TB_TEST_REQUIRE_UINT(tb_data_diagnostics_errors(diagnostics), ==, 3);
    tb_data_diagnostics_at(diagnostics, 0, &diagnostic);
    TB_TEST_EXPECT_STRING(diagnostic.path, ==, "$.settings.defaults[\"display.vsync\"]");
    TB_TEST_EXPECT_STRING(diagnostic.reason, ==, "a value the setting refuses");
    TB_TEST_EXPECT_STRING(diagnostic.detail, ==, "'display.vsync' has no choice 'sometimes'");
    TB_TEST_EXPECT_UINT(diagnostic.line, ==, 1);
    tb_data_diagnostics_at(diagnostics, 1, &diagnostic);
    TB_TEST_EXPECT_STRING(diagnostic.reason, ==, "no such setting");
    TB_TEST_EXPECT_STRING(diagnostic.detail, ==, "no.such");
    tb_data_diagnostics_at(diagnostics, 2, &diagnostic);
    TB_TEST_EXPECT_STRING(diagnostic.reason, ==, "expected a boolean, a number or a string");
    TB_TEST_EXPECT_FLOAT(tb_setting_number(engine.audio.master_volume), ==, 0.25);
    tb_project_destroy(project);
    tree_close(&files);
    tb_settings_destroy(settings);
    tb_data_diagnostics_destroy(diagnostics);
    tb_data_registry_destroy(registry);
}

/* An export checks the project and every scene it names, following the
 * scenes those name, with every file required to be there. */
TB_TEST(project_boot, an_export_checks_every_scene_the_project_reaches)
{
    tree files = TB_ZERO;
    tb_data_registry *const registry = engine_registry();
    tb_data_diagnostics *const diagnostics = tb_data_diagnostics_create();
    tb_vfs *const vfs = tb_vfs_create(NULL);
    tb_project *project = NULL;
    const tb_project_options development = {.development = true};
    tb_data_diagnostic diagnostic = TB_ZERO;

    game_tree(&files);
    TB_TEST_REQUIRE_UINT(tb_project_load(registry, files.root, &development, &project, NULL), ==,
                         TB_PROJECT_OK);
    TB_TEST_REQUIRE_UINT(tb_project_mount(project, vfs, NULL, NULL), ==, TB_PROJECT_OK);
    TB_TEST_EXPECT_UINT(tb_project_check(project, vfs, TB_DATA_STAGE_EXPORT, diagnostics), ==,
                        TB_PROJECT_INVALID);
    /* The enemy scene, which only the play scene names, names a sheet not there. */
    TB_TEST_REQUIRE_UINT(tb_data_diagnostics_errors(diagnostics), ==, 1);
    tb_data_diagnostics_at(diagnostics, 0, &diagnostic);
    TB_TEST_EXPECT_STRING(diagnostic.file, ==, "/Game/Scenes/enemy.scene.json");
    TB_TEST_EXPECT_STRING(diagnostic.path, ==, "$.actors.body.components.sprite.sheet");
    TB_TEST_EXPECT_STRING(diagnostic.reason, ==, "no such file");
    tb_project_destroy(project);
    tb_vfs_destroy(vfs);
    tree_close(&files);
    tb_data_diagnostics_destroy(diagnostics);
    tb_data_registry_destroy(registry);
}
