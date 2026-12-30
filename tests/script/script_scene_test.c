/* badger/script.h with badger/scene.h: a scene's script components run as
 * instances of their classes, made from their checked properties, driven by
 * the scene's lifecycle, and what fails is logged with the actor it was for
 * while the scene goes on. */
#include "badger/test.h"

#include "script_fixture.h"

#include "badger/data.h"
#include "badger/log.h"
#include "badger/scene.h"
#include "badger/script.h"
#include "badger/str.h"
#include "badger/vfs.h"
#include "engine_test.h"

#include <stdbool.h>
#include <stddef.h>
#include <string.h>

typedef struct scene_log
{
    char text[4096];
    size_t length;
    size_t errors;
} scene_log;

static bool scene_capture(void *context, const tb_log_record *record, const char *text,
                          size_t text_length)
{
    (void)text;
    (void)text_length;
    scene_log *log = (scene_log *)context;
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
    tb_vfs *vfs = tb_vfs_create(NULL);
    script_fixture_mount(vfs, "fleet", "Game");
    tb_data_registry *registry = tb_data_registry_create(NULL);
    TB_TEST_REQUIRE_UINT(tb_data_register_engine(registry), ==, TB_DATA_OK);
    scene_log captured = TB_ZERO;
    tb_log *log = tb_engine_test_log("test.script_scene", scene_capture, &captured);

    tb_script_config config = TB_SCRIPT_CONFIG_INIT;
    config.vfs = vfs;
    static const char *const roots[] = {"Game/scripts"};
    config.roots = roots;
    config.root_count = 1;
    config.log = log;
    config.registry = registry;
    tb_script *script = NULL;
    TB_TEST_REQUIRE_UINT(tb_script_create(&config, &script), ==, TB_SCRIPT_OK);
    size_t length = 0;
    const char *check = script_fixture_text("support/check.rb", &length);
    TB_TEST_REQUIRE(check != NULL);
    TB_TEST_REQUIRE_UINT(tb_script_eval(script, "check.rb", check, length), ==, TB_SCRIPT_OK);
    TB_TEST_REQUIRE_UINT(tb_script_require(script, "fleet"), ==, TB_SCRIPT_OK);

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
    TB_TEST_EXPECT(scene_contains(captured.text, "Game/scripts/wreck.rb:4: it fell apart "
                                                 "(RuntimeError), in update of actor wreck"));
    TB_TEST_EXPECT(scene_contains(captured.text, "Game/scripts/wreck.rb:4:in update"));
    tb_scene_late_update(scene, 0.5);
    const double pressed[1] = {1.0};
    tb_scene_input_event fire = {"fire", TB_INPUT_EVENT_TRIGGERED, pressed, 1, false};
    TB_TEST_EXPECT(!tb_scene_input(scene, &fire));
    tb_scene_input_event take = {"take", TB_INPUT_EVENT_TRIGGERED, NULL, 0, false};
    TB_TEST_EXPECT(tb_scene_input(scene, &take));
    tb_scene_fixed_update(scene, 0.25);
    /* What the scene says of its actors reaches their instances. */
    tb_scene_set_paused(scene, true);
    tb_scene_set_paused(scene, false);
    tb_actor_set_enabled(scene, tb_scene_find(scene, "lead"), false);
    tb_actor_set_enabled(scene, tb_scene_find(scene, "lead"), true);
    tb_scene_destroy(scene);
    scene_expect(script, "expected = [\"enter lead\", \"enter wing\", \"ready wing  5.0\", "
                         "\"ready lead Comet 2.0\", \"update lead 0.5\", \"update wing 0.5\", "
                         "\"late lead 0.5\", \"late wing 0.5\", \"input lead fire\", "
                         "\"input wing fire\", \"input lead take\", \"paused lead\", "
                         "\"paused wing\", \"disabled wing\", \"disabled lead\", "
                         "\"leave wing\", "
                         "\"leave lead\"]\n"
                         "Check.that($events == expected, $events.inspect)");

    tb_script_destroy(script);
    (void)tb_log_shutdown();
    tb_data_registry_destroy(registry);
    tb_vfs_destroy(vfs);
}
