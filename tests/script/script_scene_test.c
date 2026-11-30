/* badger/script.h with badger/scene.h: a scene's script components run as
 * instances of their classes, made from their checked properties, driven by
 * the scene's lifecycle, and what fails is logged with the actor it was for
 * while the scene goes on. */
#include "tb_test.h"

#include "badger/data.h"
#include "badger/log.h"
#include "badger/scene.h"
#include "badger/script.h"
#include "badger/str.h"
#include "badger/vfs.h"

#include <stdbool.h>
#include <stddef.h>
#include <string.h>

typedef struct scene_file
{
    const char *name;
    const char *text;
} scene_file;

typedef struct scene_files
{
    const scene_file *files;
    size_t count;
} scene_files;

static const scene_file *scene_find_file(const scene_files *files, const char *name, size_t length)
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

static tb_vfs_result scene_open(void *state, const char *name, size_t length,
                                const tb_allocator *allocator, tb_stream *stream)
{
    const scene_file *file = scene_find_file(state, name, length);
    if (file == NULL)
    {
        return TB_VFS_NOT_FOUND;
    }
    tb_stream_open_memory(file->text, tb_str_length(file->text), allocator, stream);
    return TB_VFS_OK;
}

static tb_vfs_result scene_query(void *state, const char *name, size_t length, tb_vfs_info *info)
{
    const scene_file *file = scene_find_file(state, name, length);
    if (file == NULL)
    {
        return TB_VFS_NOT_FOUND;
    }
    *info = (tb_vfs_info){.kind = TB_VFS_FILE, .size = tb_str_length(file->text)};
    return TB_VFS_OK;
}

static tb_vfs_result scene_list(void *state, const char *directory, size_t length,
                                tb_vfs_list_function *function, void *context)
{
    (void)state;
    (void)directory;
    (void)length;
    (void)function;
    (void)context;
    return TB_VFS_NOT_FOUND;
}

static void scene_release(void *state)
{
    (void)state;
}

static const tb_vfs_source_functions scene_source = {scene_open, scene_query, scene_list,
                                                     scene_release};

static const scene_file scene_game[] = {
    {"Game/scripts/ships.rb", "class Ship < Badger::Actor\n"
                              "  property :speed, :float, default: 2\n"
                              "  property :name, :string\n"
                              "\n"
                              "  def ready\n"
                              "    $events << \"ready #{id} #{name} #{speed}\"\n"
                              "  end\n"
                              "\n"
                              "  def update(seconds)\n"
                              "    $events << \"update #{id} #{seconds}\"\n"
                              "  end\n"
                              "\n"
                              "  def on_input(action, value)\n"
                              "    $events << \"input #{id} #{action} #{value}\"\n"
                              "  end\n"
                              "\n"
                              "  def exit\n"
                              "    $events << \"exit #{id}\"\n"
                              "  end\n"
                              "end\n"
                              "\n"
                              "class Wreck < Badger::Actor\n"
                              "  def update(seconds)\n"
                              "    raise 'it fell apart'\n"
                              "  end\n"
                              "end\n"
                              "\n"
                              "$events = []\n"},
    {"Game/fleet.scene.json",
     "{\"format\":\"badger-scene\",\"version\":1,\"id\":\"fleet\",\"actors\":{"
     "\"lead\":{\"order\":0,\"components\":{\"script\":{\"class\":\"Ship\","
     "\"properties\":{\"name\":\"Comet\"}}},\"children\":{"
     "\"wing\":{\"components\":{\"script\":{\"class\":\"Ship\",\"properties\":{\"speed\":5}}}}}},"
     "\"wreck\":{\"order\":1,\"components\":{\"script\":{\"class\":\"Wreck\"}}},"
     "\"ghost\":{\"order\":2,\"components\":{\"script\":{\"class\":\"Nobody\"}}}}}"},
};

typedef struct scene_log
{
    char text[4096];
    size_t length;
    size_t errors;
} scene_log;

static bool scene_capture(void *context, const tb_log_record *record)
{
    scene_log *log = context;
    log->errors += record->level == TB_LOG_ERROR ? 1 : 0;
    if (record->length + 1 < sizeof(log->text) - log->length)
    {
        memcpy(log->text + log->length, record->message, record->length);
        log->length += record->length;
        log->text[log->length++] = '|';
        log->text[log->length] = '\0';
    }
    return true;
}

static bool scene_contains(const char *text, const char *pattern)
{
    return tb_str_find(text, 0, TB_STR_END, pattern) != TB_STR_NOT_FOUND;
}

static void scene_expect(tb_script *script, const char *check)
{
    tb_script_result result = tb_script_eval(script, "(check)", check, tb_str_length(check));
    if (result != TB_SCRIPT_OK)
    {
        TB_TEST_CONTEXT("%s: %s", check, tb_script_last_error(script)->message);
    }
    TB_TEST_EXPECT_UINT(result, ==, TB_SCRIPT_OK);
}

/* The classes register before the scene loads, so its components' properties
 * are typed and filled; each script component then runs as an instance of
 * its class, in the scene's order; what cannot be made, and a hook that
 * raises, is logged with its actor, and the rest run on. */
TB_TEST(script_scene, script_components_run_in_the_scene_lifecycle)
{
    scene_files files = {scene_game, sizeof(scene_game) / sizeof(scene_game[0])};
    tb_vfs *vfs = tb_vfs_create(NULL);
    TB_TEST_REQUIRE_UINT(tb_vfs_mount(vfs, "", 0, (tb_vfs_source){&scene_source, &files}, 0), ==,
                         TB_VFS_OK);
    tb_data_registry *registry = tb_data_registry_create();
    TB_TEST_REQUIRE_UINT(tb_data_register_engine(registry), ==, TB_DATA_OK);
    scene_log captured = {0};
    tb_log *log = tb_log_create();
    tb_log_config log_config = {TB_LOG_TRACE, NULL, scene_capture, NULL, &captured};
    TB_TEST_REQUIRE_UINT(tb_log_configure(log, &log_config), ==, TB_LOG_OK);

    tb_script_config config = TB_SCRIPT_CONFIG_INIT;
    config.vfs = vfs;
    config.root = "Game/scripts";
    config.log = log;
    config.registry = registry;
    tb_script *script = NULL;
    TB_TEST_REQUIRE_UINT(tb_script_create(&config, &script), ==, TB_SCRIPT_OK);
    TB_TEST_REQUIRE_UINT(tb_script_require(script, "ships"), ==, TB_SCRIPT_OK);

    tb_scene *scene = NULL;
    TB_TEST_REQUIRE_UINT(tb_scene_load(registry, vfs, "/Game/fleet.scene.json", NULL, &scene, NULL),
                         ==, TB_SCENE_OK);
    tb_scene_behavior behavior = {0};
    tb_script_scene_behavior(script, &behavior);
    TB_TEST_REQUIRE(tb_scene_add_behavior(scene, &behavior));
    tb_scene_start(scene);
    TB_TEST_EXPECT_UINT(captured.errors, ==, 1);
    TB_TEST_EXPECT(scene_contains(captured.text, "no class of Badger::Actor is named Nobody"));
    TB_TEST_EXPECT(scene_contains(captured.text, "making its instance of actor ghost"));

    tb_scene_update(scene, 0.5);
    TB_TEST_EXPECT_UINT(captured.errors, ==, 2);
    TB_TEST_EXPECT(scene_contains(captured.text, "ships.rb:24: it fell apart (RuntimeError), "
                                                 "in update of actor wreck"));
    TB_TEST_EXPECT(scene_contains(captured.text, "ships.rb:24:in update"));
    const double pressed[1] = {1.0};
    tb_scene_input(scene, "fire", pressed, 1);
    tb_scene_fixed_update(scene, 0.25);
    tb_scene_destroy(scene);
    scene_expect(script, "raise $events.inspect unless $events == ['ready wing  5.0', "
                         "'ready lead Comet 2.0', 'update lead 0.5', 'update wing 0.5', "
                         "'input lead fire 1.0', 'input wing fire 1.0', 'exit wing', "
                         "'exit lead']");

    tb_script_destroy(script);
    (void)tb_log_destroy(log);
    tb_data_registry_destroy(registry);
    tb_vfs_destroy(vfs);
}
