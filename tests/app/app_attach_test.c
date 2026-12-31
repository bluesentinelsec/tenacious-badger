/* Modules that ride an application (tb_app_attach()), and the saved games
 * the runner opens for a game that asks for them.
 *
 * An attachment is what a game's menus, a console or an overlay is to the
 * runner: its own frame, event, drawing over the GUI and stop, called
 * beside the application's without the application calling it. The cases
 * here hold the runner to the order its header documents.
 *
 * A window runs on the null renderer, which draws nothing and opens the
 * sound offline: nothing here is heard. The saves are kept in memory. */
#include "badger/app.h"
#include "badger/data.h"
#include "badger/save.h"

#include "../save/save_fixture.h"
#include "badger/test.h"

/* Frames of a window's run. */
#define FRAMES 8

/* ---------------------------------------------------------------------------
 * A window's case.
 * ------------------------------------------------------------------------- */

typedef struct window_case
{
    tb_settings *settings;
    tb_engine_settings engine;
} window_case;

/* A test's window may never have the focus: it is not paused for that. */
static void open_window_case(window_case *made)
{
    made->settings = tb_settings_create();
    tb_engine_settings_add(made->settings, NULL, &made->engine);
    TB_TEST_REQUIRE_UINT(tb_settings_set(made->settings, TB_SETTING_LAYER_COMMAND_LINE,
                                         "gameplay.pause_when_unfocused", "false", NULL),
                         ==, TB_SETTING_OK);
}

static void close_window_case(window_case *made)
{
    tb_settings_destroy(made->settings);
}

/* A run that opens a window skips where there is none. Nothing is made
 * before it: a case that skips leaves nothing behind. */
static void require_windowing(void)
{
    tb_window_system *system = NULL;

    if (tb_window_system_open(NULL, &system, NULL) != TB_WINDOW_OK)
    {
        TB_TEST_SKIP("no windowing here");
    }
    tb_window_system_close(system);
}

/* ---------------------------------------------------------------------------
 * Attachments.
 * ------------------------------------------------------------------------- */

struct ride;

/* One module attached: its name in the logs, and what it was called with. */
typedef struct rider
{
    struct ride *ride;
    char name;
    bool takes_the_key; /* its `event` takes the test's key */
    int frames;
    int keys;
    int draws;
    int stops;
} rider;

/* What a run records: the order of the first frame's calls, the order of
 * the stops, and what the application itself was called with. */
typedef struct ride
{
    rider first;
    rider second;
    rider late; /* attached while the application runs */
    tb_app_attached first_handle;
    tb_app_attached second_handle;
    tb_app_attached late_handle;
    char order[32]; /* of the calls of the first frame */
    size_t order_length;
    char stops[8]; /* of the stops */
    size_t stop_count;
    int frames;
    int keys;
    bool detached_once; /* detaching the second said true, then false */
    bool refuse;        /* `start` refuses, after attaching */
} ride;

/* Write a call into the first frame's order. */
static void note(ride *made, char name)
{
    if (made->frames <= 1 && made->order_length + 1 < sizeof(made->order))
    {
        made->order[made->order_length] = name;
        made->order_length++;
    }
}

static void rider_frame(tb_app *app, const tb_game_time *time, void *user)
{
    rider *const module = (rider *)user;

    (void)app;
    (void)time;
    /* Before the application's frame of the same number. */
    if (module->ride->frames == 0)
    {
        note(module->ride, module->name);
    }
    module->frames++;
}

/* The key the test presses, and no event of the real window's. */
static bool is_the_key(const tb_window_event *event)
{
    return event->type == TB_WINDOW_EVENT_KEY_DOWN && event->key == TB_KEY_F9;
}

static bool rider_event(tb_app *app, const tb_window_event *event, void *user)
{
    rider *const module = (rider *)user;

    (void)app;
    if (!is_the_key(event))
    {
        return false;
    }
    module->keys++;
    return module->takes_the_key;
}

static void rider_draw(tb_app *app, void *user)
{
    rider *const module = (rider *)user;

    (void)app;
    /* In lower case: drawn, not updated. */
    note(module->ride, (char)(module->name + ('a' - 'A')));
    module->draws++;
}

static void rider_stop(tb_app *app, void *user)
{
    rider *const module = (rider *)user;
    ride *const made = module->ride;

    (void)app;
    module->stops++;
    if (made->stop_count + 1 < sizeof(made->stops))
    {
        made->stops[made->stop_count] = module->name;
        made->stop_count++;
    }
}

static tb_app_attachment rider_attachment(rider *module)
{
    return TB_LITERAL(tb_app_attachment){.frame = rider_frame,
                                         .event = rider_event,
                                         .draw_over_gui = rider_draw,
                                         .stop = rider_stop,
                                         .user = module};
}

static bool ride_start(tb_app *app, void *user)
{
    ride *const made = (ride *)user;
    const tb_app_attachment first = rider_attachment(&made->first);
    const tb_app_attachment second = rider_attachment(&made->second);

    made->first_handle = tb_app_attach(app, &first);
    made->second_handle = tb_app_attach(app, &second);
    return !made->refuse;
}

static void press_the_key(tb_app *app)
{
    tb_game_loop_inject(
        tb_app_loop(app),
        TB_TEMPORARY(tb_window_event, .type = TB_WINDOW_EVENT_KEY_DOWN, .key = TB_KEY_F9));
}

static void ride_frame(tb_app *app, const tb_game_time *time, void *user)
{
    ride *const made = (ride *)user;

    (void)time;
    made->frames++;
    note(made, 'g');
    /* The key while both are attached: the second takes it. */
    if (made->frames == 2)
    {
        press_the_key(app);
    }
    /* The second is detached, and another attached, from inside the run. */
    if (made->frames == 4)
    {
        const tb_app_attachment late = rider_attachment(&made->late);
        made->detached_once =
            tb_app_detach(app, made->second_handle) && !tb_app_detach(app, made->second_handle);
        made->late_handle = tb_app_attach(app, &late);
    }
    /* The key again: nothing takes it now. */
    if (made->frames == 6)
    {
        press_the_key(app);
    }
}

static void ride_draw(tb_app *app, const tb_game_time *time, void *user)
{
    ride *const made = (ride *)user;

    (void)app;
    (void)time;
    note(made, 'd');
}

static bool ride_event(tb_app *app, const tb_window_event *event, void *user)
{
    ride *const made = (ride *)user;

    (void)app;
    if (is_the_key(event))
    {
        made->keys++;
    }
    return false;
}

static void ride_stop(tb_app *app, void *user)
{
    ride *const made = (ride *)user;

    (void)app;
    if (made->stop_count + 1 < sizeof(made->stops))
    {
        made->stops[made->stop_count] = 'g';
        made->stop_count++;
    }
}

static void name_riders(ride *made)
{
    made->first = TB_LITERAL(rider){.ride = made, .name = 'A'};
    made->second = TB_LITERAL(rider){.ride = made, .name = 'B', .takes_the_key = true};
    made->late = TB_LITERAL(rider){.ride = made, .name = 'C'};
}

/* Modules attached to an application are called beside it, in the order
 * the header documents, with no call from the application: each frame
 * before the application's, in the order attached; each event before the
 * GUI and the application, until one takes it; over the GUI after it is
 * drawn; and at the stop, the last attached first, before the
 * application's own. One detached is called no more, and is not told of
 * the stop. */
TB_TEST(app_attach, a_module_attached_rides_the_application_in_the_documented_order)
{
    window_case made = {0};
    ride record = TB_ZERO;

    require_windowing();
    open_window_case(&made);
    name_riders(&record);
    const tb_app_desc desc = {.name = "tb_app_attach_test",
                              .profile = tb_app_profile_desktop(),
                              .callbacks = {.start = ride_start,
                                            .frame = ride_frame,
                                            .draw = ride_draw,
                                            .event = ride_event,
                                            .stop = ride_stop,
                                            .user = &record},
                              .frames = FRAMES,
                              .renderer = "null",
                              .settings = made.settings,
                              .engine = &made.engine};

    TB_TEST_EXPECT_INT(tb_app_run(&desc, NULL), ==, 0);
    /* The first frame: both modules, the application, its scene, then the
     * modules' drawing over the GUI, each pair in the order attached. */
    TB_TEST_EXPECT_STRING(record.order, ==, "ABgdab");
    TB_TEST_EXPECT_INT(record.frames, ==, FRAMES);
    TB_TEST_EXPECT_INT(record.first.frames, ==, FRAMES);
    TB_TEST_EXPECT_INT(record.first.draws, ==, FRAMES);
    /* The second rode four frames, and was detached before the fourth was
     * drawn. */
    TB_TEST_EXPECT(record.detached_once);
    TB_TEST_EXPECT_INT(record.second.frames, ==, 4);
    TB_TEST_EXPECT_INT(record.second.draws, ==, 3);
    /* The late one was attached in the fourth frame's update: it draws
     * from that frame on, and is updated from the fifth. */
    TB_TEST_EXPECT_INT(record.late.frames, ==, FRAMES - 4);
    TB_TEST_EXPECT_INT(record.late.draws, ==, FRAMES - 3);
    /* The first key reached the first module, then the second, which took
     * it: the application never saw it. The second key reached them all. */
    TB_TEST_EXPECT_INT(record.first.keys, ==, 2);
    TB_TEST_EXPECT_INT(record.second.keys, ==, 1);
    TB_TEST_EXPECT_INT(record.late.keys, ==, 1);
    TB_TEST_EXPECT_INT(record.keys, ==, 1);
    /* The stop: the last attached first, then the application's own; the
     * module that was detached is not told. */
    TB_TEST_EXPECT_STRING(record.stops, ==, "CAg");
    TB_TEST_EXPECT_INT(record.second.stops, ==, 0);
    close_window_case(&made);
}

/* An attachment is told of the stop on every front, a program with none
 * among them; one made by a start that then refuses is told all the same,
 * so that it lets go of what it holds, though the application's own stop
 * is not called; and a handle that names nothing detaches nothing. */
TB_TEST(app_attach, an_attachment_is_told_of_the_stop_on_every_front_and_when_start_refuses)
{
    ride record = TB_ZERO;
    ride refused = {.refuse = true};
    tb_app_desc desc = {.name = "tb_app_attach_test",
                        .profile = tb_app_profile_console(),
                        .callbacks = {.start = ride_start, .stop = ride_stop, .user = &record},
                        .no_shutdown = true};
    tb_app *app = NULL;
    tb_app_report report = TB_ZERO;

    name_riders(&record);
    TB_TEST_REQUIRE_UINT(tb_app_open(&desc, &app, NULL), ==, TB_APP_OK);
    TB_TEST_EXPECT(record.first_handle.id != 0);
    TB_TEST_EXPECT(record.second_handle.id != record.first_handle.id);
    TB_TEST_EXPECT(!tb_app_detach(app, TB_LITERAL(tb_app_attached){0}));
    TB_TEST_EXPECT(!tb_app_detach(app, TB_LITERAL(tb_app_attached){.id = 99}));
    TB_TEST_EXPECT_INT(tb_app_close(app, NULL), ==, 0);
    TB_TEST_EXPECT_STRING(record.stops, ==, "BAg");
    TB_TEST_EXPECT_INT(record.first.stops, ==, 1);
    TB_TEST_EXPECT_INT(record.second.stops, ==, 1);

    name_riders(&refused);
    desc.callbacks.user = &refused;
    TB_TEST_EXPECT_UINT(tb_app_open(&desc, &app, &report), ==, TB_APP_START_REFUSED);
    TB_TEST_EXPECT_STRING(refused.stops, ==, "BA");
}

/* ---------------------------------------------------------------------------
 * Saved games.
 * ------------------------------------------------------------------------- */

/* A registry with a save format of the test's own. */
static tb_data_registry *save_registry(void)
{
    tb_data_registry *const registry = tb_data_registry_create(NULL);
    tb_data_type *state = NULL;

    TB_TEST_REQUIRE_UINT(
        tb_data_define_type(registry, TB_TEMPORARY(tb_data_type_info, .name = "state"), &state), ==,
        TB_DATA_OK);
    TB_TEST_REQUIRE_UINT(tb_data_add_field(state, TB_TEMPORARY(tb_data_field_info, .name = "level",
                                                               .kind = TB_DATA_KIND_INT)),
                         ==, TB_DATA_OK);
    TB_TEST_REQUIRE_UINT(
        tb_data_define_format(registry, TB_TEMPORARY(tb_data_format_info, .name = "attach-save",
                                                     .version = 1, .root_type = "state")),
        ==, TB_DATA_OK);
    return registry;
}

typedef struct saves_seen
{
    int starts;
    bool handed;   /* tb_app_saves() gave the saves */
    bool has_jobs; /* and the application has a scheduler for their writes */
    size_t slots;  /* slots the store lists */
} saves_seen;

static bool saves_start(tb_app *app, void *user)
{
    saves_seen *const seen = (saves_seen *)user;
    struct tb_save_games *const saves = tb_app_saves(app);

    seen->starts++;
    seen->handed = saves != NULL;
    seen->has_jobs = tb_app_jobs(app) != NULL;
    if (saves != NULL)
    {
        seen->slots = tb_save_list(tb_save_games_store(saves), NULL, 0);
    }
    return true;
}

static void no_report(tb_app *app, const tb_app_report *report, void *user)
{
    (void)app;
    (void)report;
    (void)user;
}

/* A game that asks for its saved games is handed them, opened with its
 * options and closed with the application; one that does not ask has
 * none; and saves that cannot be opened, as for a format that was never
 * registered, fail the open with a result that says so. They are kept in
 * memory here: no file of the user's is touched. */
TB_TEST(app_saves, saved_games_are_opened_for_a_game_that_asks_for_them)
{
    window_case made = {0};
    saves_seen asked = {0};
    saves_seen unasked = {0};
    saves_seen unregistered = {0};
    memory_storage storage = TB_ZERO;
    tb_app_report report = TB_ZERO;

    require_windowing();
    open_window_case(&made);
    tb_data_registry *const registry = save_registry();
    const tb_save_storage table = memory_storage_table(&storage);
    tb_save_games_options options = {
        .store = {.storage = &table}, .registry = registry, .format = "attach-save"};
    tb_app_desc desc = {.name = "tb_app_attach_test",
                        .profile = tb_app_profile_game(),
                        .callbacks = {.start = saves_start, .report = no_report, .user = &asked},
                        .frames = 2,
                        .renderer = "null",
                        .settings = made.settings,
                        .engine = &made.engine,
                        .saves = &options};

    /* In a window, for the test's sake: a game opens the whole display. */
    TB_TEST_REQUIRE_UINT(tb_settings_set(made.settings, TB_SETTING_LAYER_COMMAND_LINE,
                                         "display.window_mode", "windowed", NULL),
                         ==, TB_SETTING_OK);
    TB_TEST_EXPECT_INT(tb_app_run(&desc, &report), ==, 0);
    TB_TEST_EXPECT_UINT(report.result, ==, TB_APP_OK);
    TB_TEST_EXPECT(asked.handed);
    TB_TEST_EXPECT(asked.has_jobs);
    TB_TEST_EXPECT_UINT(asked.slots, ==, 0);

    desc.saves = NULL;
    desc.callbacks.user = &unasked;
    TB_TEST_EXPECT_INT(tb_app_run(&desc, NULL), ==, 0);
    TB_TEST_EXPECT_INT(unasked.starts, ==, 1);
    TB_TEST_EXPECT(!unasked.handed);

    options.format = "never-registered";
    desc.saves = &options;
    desc.callbacks.user = &unregistered;
    TB_TEST_EXPECT_INT(tb_app_run(&desc, &report), ==, 1);
    TB_TEST_EXPECT_UINT(report.result, ==, TB_APP_NO_SAVES);
    TB_TEST_EXPECT_STRING(tb_app_result_name(report.result), ==, "no saved games");
    TB_TEST_EXPECT_INT(unregistered.starts, ==, 0);

    memory_storage_free(&storage);
    tb_data_registry_destroy(registry);
    close_window_case(&made);
}
