/* The host's public interface: its settings; the runs it refuses before it
 * opens anything; and a scene run by itself on the null renderer, in a
 * window, with the host's own screens read from the source tree: its
 * lifecycle in order, every part of its context given, a return home that
 * ends the run, and a scene that cannot be made failing it. */
#include "badger/cli.h"
#include "badger/engine_settings.h"
#include "badger/host.h"
#include "badger/settings.h"
#include "badger/str.h"
#include "badger/window.h"

#include "badger/test.h"

#include <stdlib.h>

/* The host's content and the options' in the source tree, which the build
 * names; from the tree's root otherwise, as a lint of this file compiles it. */
#ifndef TB_HOST_TEST_CONTENT
#define TB_HOST_TEST_CONTENT "resources/host"
#endif

/* What the probe scene was told, and what its context gave it. */
typedef struct probe_record
{
    int created;
    int loads;
    int entered;
    int ticks;
    int updates;
    int draws;
    int left;
    int destroyed;
    int pauses;
    bool context_complete;
    int return_at; /* The update that asks to return home; 0 for none. */
    bool refuse;   /* Create fails. */
} probe_record;

static probe_record probe = {0};

static bool probe_context_complete(tb_host_context *context)
{
    const tb_host_entry *const entry = tb_host_context_entry(context);
    const tb_host_launch *const launch = tb_host_context_launch(context);

    return tb_host_context_renderer(context) != NULL && tb_host_context_window(context) != NULL &&
           tb_host_context_window_system(context) != NULL &&
           tb_host_context_settings(context) != NULL &&
           tb_host_context_engine_settings(context) != NULL &&
           tb_host_context_fonts(context) != NULL && tb_host_context_files(context) != NULL &&
           entry != NULL && tb_str_equal(entry->name, "probe") && launch->ui_scale == 1.0f &&
           tb_str_equal(tb_host_context_name(context), "host_test");
}

static bool probe_create(tb_host_context *context, void **state)
{
    probe.created++;
    *state = &probe;
    probe.context_complete = probe_context_complete(context);
    tb_host_context_log(context, "made, on frame %d", 0);
    return !probe.refuse;
}

static tb_host_load probe_load(tb_host_context *context, void *state, float *progress)
{
    (void)context;
    (void)state;
    probe.loads++;
    *progress = 0.5f;
    return probe.loads < 2 ? TB_HOST_LOAD_MORE : TB_HOST_LOAD_DONE;
}

static void probe_enter(tb_host_context *context, void *state)
{
    tb_camera camera = tb_camera_perspective(1.0f);

    (void)state;
    probe.entered++;
    camera.position = TB_LITERAL(tb_vec3){0.0f, 1.0f, 4.0f};
    tb_host_context_set_camera(context, &camera);
    tb_host_context_set_clear(context, TB_LITERAL(tb_vec4){0.2f, 0.3f, 0.4f, 1.0f});
    tb_host_context_set_whole_window(context, true);
}

static void probe_tick(tb_host_context *context, void *state, const tb_host_time *time)
{
    (void)context;
    (void)state;
    (void)time;
    probe.ticks++;
}

static void probe_update(tb_host_context *context, void *state, const tb_host_time *time)
{
    (void)state;
    (void)time;
    probe.updates++;
    if (probe.updates == probe.return_at)
    {
        tb_host_context_return_home(context);
    }
}

static void probe_draw(tb_host_context *context, void *state, const tb_host_time *time)
{
    (void)state;
    (void)time;
    probe.draws++;
    /* The mixer opens at the first call, and plays to nothing here. */
    TB_TEST_EXPECT_POINTER(tb_host_context_mixer(context), !=, NULL);
    tb_host_context_release_clip(context, NULL);
    (void)tb_host_context_gamepads(context);
}

static void probe_pause(tb_host_context *context, void *state)
{
    (void)context;
    (void)state;
    probe.pauses++;
}

static void probe_leave(tb_host_context *context, void *state)
{
    (void)context;
    (void)state;
    probe.left++;
}

static void probe_destroy(tb_host_context *context, void *state)
{
    (void)context;
    (void)state;
    probe.destroyed++;
}

static const tb_host_scene probe_scene = {.create = probe_create,
                                          .load = probe_load,
                                          .enter = probe_enter,
                                          .tick = probe_tick,
                                          .update = probe_update,
                                          .draw = probe_draw,
                                          .pause = probe_pause,
                                          .leave = probe_leave,
                                          .destroy = probe_destroy};

static const tb_host_entry probe_entries[] = {
    {.name = "probe",
     .title = "Probe",
     .category = "Tests/Probes",
     .description = "Records what the host tells it.",
     .backends = "",
     .scene = &probe_scene},
};

static const char *const probe_categories[] = {"Tests"};

static const char *const probe_source_content[] = {TB_HOST_TEST_CONTENT};

/* The settings a run reads, on the null renderer, for some frames. */
typedef struct host_case
{
    tb_settings *settings;
    tb_engine_settings engine;
    tb_host_settings host;
    tb_host_options options;
} host_case;

static void open_case(host_case *made, const char *frames)
{
    made->settings = tb_settings_create();
    tb_engine_settings_add(
        made->settings, TB_TEMPORARY(tb_engine_settings_options, .developer = true), &made->engine);
    tb_host_settings_add(made->settings, &made->host);
    TB_TEST_REQUIRE_UINT(tb_settings_set(made->settings, TB_SETTING_LAYER_COMMAND_LINE,
                                         "graphics.renderer", "null", NULL),
                         ==, TB_SETTING_OK);
    TB_TEST_REQUIRE_UINT(tb_settings_set(made->settings, TB_SETTING_LAYER_COMMAND_LINE,
                                         "developer.frame_count", frames, NULL),
                         ==, TB_SETTING_OK);
    /* A test's window may never have the focus, which would pause it. */
    TB_TEST_REQUIRE_UINT(tb_settings_set(made->settings, TB_SETTING_LAYER_COMMAND_LINE,
                                         "gameplay.pause_when_unfocused", "false", NULL),
                         ==, TB_SETTING_OK);
    made->options =
        TB_LITERAL(tb_host_options){.name = "host_test",
                                    .settings = made->settings,
                                    .engine = &made->engine,
                                    .host = &made->host,
                                    .entries = probe_entries,
                                    .entry_count = TB_TEST_COUNT_OF(probe_entries),
                                    .categories = probe_categories,
                                    .category_count = TB_TEST_COUNT_OF(probe_categories),
                                    .content_directory = "Demo",
                                    .source_content = probe_source_content,
                                    .source_content_count = TB_TEST_COUNT_OF(probe_source_content),
                                    .start = "probe",
                                    .direct = true,
                                    .fixed_clock = true,
                                    .developer = true,
                                    .trace = true,
                                    .launch = {.ui_scale = 1.0f}};
}

static void close_case(host_case *made)
{
    tb_settings_destroy(made->settings);
}

/* A run that opens a window skips where there is none. */
static void require_windowing(void)
{
    tb_window_system *system = NULL;

    if (tb_window_system_open(NULL, &system, NULL) != TB_WINDOW_OK)
    {
        TB_TEST_SKIP("no windowing here");
    }
    tb_window_system_close(system);
}

/* The host's family, with its fades' length and easing at their defaults. */
TB_TEST(host_settings, the_demo_family_holds_the_fades)
{
    tb_settings *const settings = tb_settings_create();
    tb_host_settings host = {0};

    tb_host_settings_add(settings, &host);
    TB_TEST_REQUIRE_POINTER(host.fade_seconds, !=, NULL);
    TB_TEST_REQUIRE_POINTER(host.fade_easing, !=, NULL);
    TB_TEST_EXPECT_FLOAT(tb_setting_number(host.fade_seconds), ==, 0.35);
    TB_TEST_EXPECT_UINT(tb_setting_choice(host.fade_easing), ==, 1);
    TB_TEST_EXPECT_UINT(
        tb_settings_set(settings, TB_SETTING_LAYER_COMMAND_LINE, "demo.fade_easing", "cubic", NULL),
        ==, TB_SETTING_OK);
    TB_TEST_EXPECT_UINT(tb_setting_choice(host.fade_easing), ==, 2);
    tb_settings_destroy(settings);
}

/* A scene run by itself must be named, and named as registered, and a
 * test's script must be of actions: each is a usage error, found before
 * anything opens. */
TB_TEST(host_run, a_wrong_run_is_refused_before_anything_opens)
{
    host_case made = {0};

    open_case(&made, "1");
    made.options.start = NULL;
    TB_TEST_EXPECT_INT(tb_host_run(&made.options), ==, TB_CLI_EXIT_USAGE);
    made.options.start = "nope";
    TB_TEST_EXPECT_INT(tb_host_run(&made.options), ==, TB_CLI_EXIT_USAGE);
    made.options.start = "probe";
    made.options.navigate = "up,jump";
    TB_TEST_EXPECT_INT(tb_host_run(&made.options), ==, TB_CLI_EXIT_USAGE);
    made.options.navigate = "up,a_word_that_is_much_too_long_to_be_any_action";
    TB_TEST_EXPECT_INT(tb_host_run(&made.options), ==, TB_CLI_EXIT_USAGE);
    close_case(&made);
}

/* Run by itself, the scene is made, loaded in two steps, entered, ticked,
 * updated and drawn for the frames asked, then left and destroyed, with
 * every part of its context given. */
TB_TEST(host_run, a_scene_runs_by_itself_through_its_lifecycle)
{
    host_case made = {0};

    require_windowing();
    probe = TB_LITERAL(probe_record){0};
    open_case(&made, "30");
    TB_TEST_EXPECT_INT(tb_host_run(&made.options), ==, EXIT_SUCCESS);
    TB_TEST_EXPECT_INT(probe.created, ==, 1);
    TB_TEST_EXPECT(probe.context_complete);
    TB_TEST_EXPECT_INT(probe.loads, ==, 2);
    TB_TEST_EXPECT_INT(probe.entered, ==, 1);
    TB_TEST_EXPECT_INT(probe.ticks, >, 0);
    TB_TEST_EXPECT_INT(probe.updates, >, 0);
    TB_TEST_EXPECT_INT(probe.draws, >, 0);
    TB_TEST_EXPECT_INT(probe.left, ==, 1);
    TB_TEST_EXPECT_INT(probe.destroyed, ==, 1);
    close_case(&made);
}

/* A scene run by itself that asks to return home ends the run, well before
 * its frames are done. */
TB_TEST(host_run, a_scene_run_by_itself_ends_when_it_returns)
{
    host_case made = {0};

    require_windowing();
    probe = TB_LITERAL(probe_record){.return_at = 2};
    open_case(&made, "200");
    TB_TEST_EXPECT_INT(tb_host_run(&made.options), ==, EXIT_SUCCESS);
    TB_TEST_EXPECT_INT(probe.left, ==, 1);
    TB_TEST_EXPECT_INT(probe.destroyed, ==, 1);
    TB_TEST_EXPECT_INT(probe.draws, <, 100);
    close_case(&made);
}

/* A scene run by itself that cannot be made fails the run. */
TB_TEST(host_run, a_scene_run_by_itself_that_cannot_be_made_fails)
{
    host_case made = {0};

    require_windowing();
    probe = TB_LITERAL(probe_record){.refuse = true};
    open_case(&made, "50");
    TB_TEST_EXPECT_INT(tb_host_run(&made.options), ==, EXIT_FAILURE);
    TB_TEST_EXPECT_INT(probe.created, ==, 1);
    TB_TEST_EXPECT_INT(probe.entered, ==, 0);
    TB_TEST_EXPECT_INT(probe.destroyed, ==, 1);
    close_case(&made);
}

/* The gamepad the player was using going pauses the scene under the pause
 * menu, as the menu's own button does, so that the player comes back to a
 * game that waited: from there the script returns home. With
 * `gameplay.pause_when_gamepad_disconnects` off, the scene plays on. */
TB_TEST(host_run, the_pad_in_use_going_pauses_the_scene)
{
    static const char *const values[] = {"true", "false"};

    require_windowing();
    for (size_t index = 0; index < TB_TEST_COUNT_OF(values); index++)
    {
        host_case made = {0};
        TB_TEST_CONTEXT("gameplay.pause_when_gamepad_disconnects = %s", values[index]);
        probe = TB_LITERAL(probe_record){0};
        open_case(&made, "400");
        TB_TEST_REQUIRE_UINT(tb_settings_set(made.settings, TB_SETTING_LAYER_COMMAND_LINE,
                                             "demo.fade_seconds", "0", NULL),
                             ==, TB_SETTING_OK);
        TB_TEST_REQUIRE_UINT(tb_settings_set(made.settings, TB_SETTING_LAYER_COMMAND_LINE,
                                             "developer.quit_without_asking", "true", NULL),
                             ==, TB_SETTING_OK);
        TB_TEST_REQUIRE_UINT(tb_settings_set(made.settings, TB_SETTING_LAYER_COMMAND_LINE,
                                             "gameplay.pause_when_gamepad_disconnects",
                                             values[index], NULL),
                             ==, TB_SETTING_OK);
        made.options.start = NULL;
        made.options.direct = false;
        made.options.navigate = "accept,wait,wait,unplug,wait,down,down,accept";
        TB_TEST_EXPECT_INT(tb_host_run(&made.options), ==, EXIT_SUCCESS);
        TB_TEST_EXPECT_INT(probe.entered, ==, 1);
        TB_TEST_EXPECT_INT(probe.pauses, ==, index == 0 ? 1 : 0);
        TB_TEST_EXPECT_INT(probe.left, ==, 1);
        close_case(&made);
    }
}

/* The window losing the focus pauses a game, and leaves a tool, such as a
 * plugin, going: a user turns to another program to copy something and
 * comes back to type. */
TB_TEST(host_run, losing_the_focus_pauses_a_game_and_not_a_tool)
{
    static const bool tools[] = {false, true};

    require_windowing();
    for (size_t index = 0; index < TB_TEST_COUNT_OF(tools); index++)
    {
        host_case made = {0};
        tb_host_entry entries[1] = {probe_entries[0]};
        entries[0].tool = tools[index];
        TB_TEST_CONTEXT("tool = %s", tools[index] ? "true" : "false");
        probe = TB_LITERAL(probe_record){0};
        open_case(&made, "400");
        TB_TEST_REQUIRE_UINT(tb_settings_set(made.settings, TB_SETTING_LAYER_COMMAND_LINE,
                                             "demo.fade_seconds", "0", NULL),
                             ==, TB_SETTING_OK);
        TB_TEST_REQUIRE_UINT(tb_settings_set(made.settings, TB_SETTING_LAYER_COMMAND_LINE,
                                             "developer.quit_without_asking", "true", NULL),
                             ==, TB_SETTING_OK);
        TB_TEST_REQUIRE_UINT(tb_settings_set(made.settings, TB_SETTING_LAYER_COMMAND_LINE,
                                             "gameplay.pause_when_unfocused", "true", NULL),
                             ==, TB_SETTING_OK);
        made.options.entries = entries;
        made.options.start = NULL;
        made.options.direct = false;
        made.options.navigate = "accept,wait,wait,unfocus,wait,down,down,accept";
        TB_TEST_EXPECT_INT(tb_host_run(&made.options), ==, EXIT_SUCCESS);
        TB_TEST_EXPECT_INT(probe.entered, ==, 1);
        TB_TEST_EXPECT_INT(probe.pauses, ==, tools[index] ? 0 : 1);
        TB_TEST_EXPECT_INT(probe.left, ==, 1);
        close_case(&made);
    }
}

/* From the home screen, a script of actions opens the scene, pauses it and
 * returns home, then exits: every fade cut. */
TB_TEST(host_run, a_script_plays_a_scene_from_home_and_exits)
{
    host_case made = {0};

    require_windowing();
    probe = TB_LITERAL(probe_record){0};
    open_case(&made, "400");
    TB_TEST_REQUIRE_UINT(tb_settings_set(made.settings, TB_SETTING_LAYER_COMMAND_LINE,
                                         "demo.fade_seconds", "0", NULL),
                         ==, TB_SETTING_OK);
    TB_TEST_REQUIRE_UINT(tb_settings_set(made.settings, TB_SETTING_LAYER_COMMAND_LINE,
                                         "developer.quit_without_asking", "true", NULL),
                         ==, TB_SETTING_OK);
    made.options.start = NULL;
    made.options.direct = false;
    made.options.navigate = "accept,wait,wait,menu,down,down,accept";
    TB_TEST_EXPECT_INT(tb_host_run(&made.options), ==, EXIT_SUCCESS);
    TB_TEST_EXPECT_INT(probe.created, ==, 1);
    TB_TEST_EXPECT_INT(probe.entered, ==, 1);
    TB_TEST_EXPECT_INT(probe.left, ==, 1);
    TB_TEST_EXPECT_INT(probe.destroyed, ==, 1);
    close_case(&made);
}
