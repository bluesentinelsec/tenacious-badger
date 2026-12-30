/* A renderer's low latency on the null backend, which every platform runs: a
 * reducer of the test's own hears of every frame in order and is told the
 * mode, and the engine's own pacing stands in for one that cannot run. */
#include "badger/engine_settings.h"
#include "badger/fmt.h"
#include "badger/latency.h"
#include "badger/renderer.h"
#include "badger/str.h"
#include "badger/window.h"

#include "badger/test.h"

#define MOST_HEARD 64u

/* What the test's reducer was called with. */
typedef struct heard
{
    bool missing;  /* `available` says no */
    bool refuses;  /* `create` fails */
    bool measured; /* `report` has a frame */
    int created;
    int destroyed;
    int slept;
    uint64_t slept_for; /* the frame last slept for */
    tb_latency_mode mode;
    size_t mark_count;
    tb_latency_marker marks[MOST_HEARD];
    uint64_t marked[MOST_HEARD];
} heard;

static heard reducer;

static bool fake_available(tb_rhi_device *device, tb_latency_error *error)
{
    TB_TEST_EXPECT(device != NULL);
    (void)tb_fmt_buffer(error->message, sizeof(error->message), "%s",
                        reducer.missing ? "its library is missing" : "");
    return !reducer.missing;
}

static bool fake_create(tb_rhi_device *device, struct tb_log *log, void **state,
                        tb_latency_error *error)
{
    (void)device;
    (void)log;
    if (reducer.refuses)
    {
        (void)tb_fmt_buffer(error->message, sizeof(error->message), "its driver is old");
        return false;
    }
    reducer.created++;
    *state = &reducer;
    return true;
}

static void fake_destroy(void *state)
{
    ((heard *)state)->destroyed++;
}

static void fake_set_mode(void *state, tb_latency_mode mode)
{
    ((heard *)state)->mode = mode;
}

static void fake_sleep(void *state, uint64_t frame)
{
    heard *const calls = (heard *)state;

    calls->slept++;
    calls->slept_for = frame;
}

static void fake_mark(void *state, uint64_t frame, tb_latency_marker marker)
{
    heard *const calls = (heard *)state;

    TB_TEST_REQUIRE_UINT(calls->mark_count, <, MOST_HEARD);
    calls->marks[calls->mark_count] = marker;
    calls->marked[calls->mark_count] = frame;
    calls->mark_count++;
}

static bool fake_report(void *state, tb_latency_report *report)
{
    if (!((heard *)state)->measured)
    {
        return false;
    }
    *report = TB_LITERAL(tb_latency_report){.frame = 77, .complete_seconds = 0.02};
    return true;
}

static const tb_latency_reducer fake = {.name = "fake",
                                        .title = "Fake",
                                        .version = 1,
                                        .available = fake_available,
                                        .create = fake_create,
                                        .destroy = fake_destroy,
                                        .set_mode = fake_set_mode,
                                        .sleep = fake_sleep,
                                        .mark = fake_mark,
                                        .report = fake_report};

typedef struct screen
{
    tb_window_system *system;
    tb_window *window;
    tb_renderer *renderer;
} screen;

static void open_screen(screen *opened)
{
    tb_renderer_options options = {0};

    *opened = TB_LITERAL(screen){0};
    reducer = TB_LITERAL(heard){0};
    if (tb_window_system_open(NULL, &opened->system, NULL) != TB_WINDOW_OK)
    {
        TB_TEST_SKIP("no windowing here");
    }
    TB_TEST_REQUIRE_UINT(
        tb_window_create(opened->system,
                         TB_TEMPORARY(tb_window_options, .title = "latency", .width = 160,
                                      .height = 120, .fixed_size = true),
                         &opened->window, NULL),
        ==, TB_WINDOW_OK);
    options.window = opened->window;
    options.device = TB_LITERAL(tb_rhi_device_options){.backend = TB_RHI_BACKEND_NULL};
    TB_TEST_REQUIRE_UINT(tb_renderer_create(&options, &opened->renderer, NULL), ==, TB_RHI_OK);
}

static void close_screen(screen *opened)
{
    tb_renderer_destroy(opened->renderer);
    tb_window_destroy(opened->window);
    tb_window_system_close(opened->system);
}

static void draw(tb_renderer *renderer)
{
    const tb_camera camera = tb_camera_perspective(tb_radians(60.0f));

    TB_TEST_REQUIRE(tb_renderer_begin_frame(renderer, &camera, TB_LITERAL(tb_vec4){0, 0, 0, 1}));
    TB_TEST_REQUIRE_UINT(tb_renderer_end_frame(renderer), ==, TB_RHI_OK);
}

static tb_renderer_latency_status status_of(const tb_renderer *renderer)
{
    tb_renderer_latency_status status = {0};

    tb_renderer_latency_status_of(renderer, &status);
    return status;
}

/* A renderer holds one reducer of each name, and starts none until low
 * latency is asked for. */
TB_TEST(latency, a_reducer_starts_when_low_latency_is_asked_for)
{
    screen opened = {0};

    open_screen(&opened);
    TB_TEST_EXPECT(tb_renderer_add_latency_reducer(opened.renderer, &fake));
    TB_TEST_EXPECT(!tb_renderer_add_latency_reducer(opened.renderer, &fake));
    draw(opened.renderer);
    TB_TEST_EXPECT_INT(reducer.created, ==, 0);
    TB_TEST_EXPECT(status_of(opened.renderer).running == NULL);
    tb_renderer_set_latency(opened.renderer, TB_LATENCY_BOOST);
    draw(opened.renderer);
    TB_TEST_EXPECT_INT(reducer.created, ==, 1);
    TB_TEST_EXPECT_INT(reducer.mode, ==, TB_LATENCY_BOOST);
    TB_TEST_EXPECT(status_of(opened.renderer).running == &fake);
    TB_TEST_EXPECT_INT(status_of(opened.renderer).mode, ==, TB_LATENCY_BOOST);
    /* Off again, it is told so and kept, and still hears of every frame. */
    tb_renderer_set_latency(opened.renderer, TB_LATENCY_OFF);
    draw(opened.renderer);
    TB_TEST_EXPECT_INT(reducer.mode, ==, TB_LATENCY_OFF);
    TB_TEST_EXPECT_INT(reducer.slept, ==, 2);
    TB_TEST_EXPECT_INT(reducer.destroyed, ==, 0);
    close_screen(&opened);
    TB_TEST_EXPECT_INT(reducer.destroyed, ==, 1);
}

/* A menu learns whether one could run, and why not, and none is started. */
TB_TEST(latency, whether_a_reducer_could_run_is_known_without_starting_it)
{
    screen opened = {0};
    tb_latency_error why = {0};

    open_screen(&opened);
    TB_TEST_EXPECT(!tb_renderer_latency_reducer_available(opened.renderer, &why));
    TB_TEST_EXPECT_STRING(why.message, ==, "there is no latency reducer");
    TB_TEST_REQUIRE(tb_renderer_add_latency_reducer(opened.renderer, &fake));
    TB_TEST_EXPECT(tb_renderer_latency_reducer_available(opened.renderer, &why));
    TB_TEST_EXPECT_STRING(why.message, ==, "");
    reducer.missing = true;
    TB_TEST_EXPECT(!tb_renderer_latency_reducer_available(opened.renderer, &why));
    TB_TEST_EXPECT_STRING(why.message, ==, "its library is missing");
    TB_TEST_EXPECT(!tb_renderer_latency_reducer_available(opened.renderer, NULL));
    TB_TEST_EXPECT_INT(reducer.created, ==, 0);
    close_screen(&opened);
}

/* Every frame sleeps once and passes every place once, in order, by one
 * number, whether or not the program waits for its input. */
TB_TEST(latency, a_frame_is_marked_in_order_by_one_number)
{
    screen opened = {0};

    open_screen(&opened);
    TB_TEST_REQUIRE(tb_renderer_add_latency_reducer(opened.renderer, &fake));
    tb_renderer_set_latency(opened.renderer, TB_LATENCY_ON);
    for (int waits = 0; waits < 2; waits++)
    {
        TB_TEST_CONTEXT("waits for its input: %d", waits);
        reducer.mark_count = 0;
        reducer.slept = 0;
        if (waits == 1)
        {
            tb_renderer_wait_for_input(opened.renderer);
            TB_TEST_EXPECT_UINT(reducer.mark_count, ==, 1u);
        }
        draw(opened.renderer);
        TB_TEST_EXPECT_INT(reducer.slept, ==, 1);
        TB_TEST_REQUIRE_UINT(reducer.mark_count, ==, TB_LATENCY_MARKER_COUNT);
        for (size_t place = 0; place < TB_LATENCY_MARKER_COUNT; place++)
        {
            TB_TEST_EXPECT_UINT(reducer.marks[place], ==, place);
            TB_TEST_EXPECT_UINT(reducer.marked[place], ==, reducer.slept_for);
        }
    }
    close_screen(&opened);
}

/* A wait whose frame is never drawn, as a hidden window's is not, is followed
 * by a frame of a number of its own. */
TB_TEST(latency, a_frame_not_drawn_keeps_its_number)
{
    screen opened = {0};

    open_screen(&opened);
    TB_TEST_REQUIRE(tb_renderer_add_latency_reducer(opened.renderer, &fake));
    tb_renderer_set_latency(opened.renderer, TB_LATENCY_ON);
    tb_renderer_wait_for_input(opened.renderer);
    const uint64_t skipped = reducer.slept_for;
    tb_renderer_wait_for_input(opened.renderer);
    draw(opened.renderer);
    TB_TEST_EXPECT_UINT(reducer.slept_for, ==, skipped + 1);
    TB_TEST_EXPECT_INT(reducer.slept, ==, 2);
    close_screen(&opened);
}

/* One that cannot run leaves the pacing to the engine, which says why and does
 * not try again. */
TB_TEST(latency, the_engine_paces_where_a_reducer_cannot_run)
{
    screen opened = {0};

    for (int refuses = 0; refuses < 2; refuses++)
    {
        TB_TEST_CONTEXT("refuses: %d", refuses);
        open_screen(&opened);
        reducer.missing = refuses == 0;
        reducer.refuses = refuses == 1;
        TB_TEST_REQUIRE(tb_renderer_add_latency_reducer(opened.renderer, &fake));
        for (int mode = TB_LATENCY_ON; mode <= TB_LATENCY_BOOST; mode++)
        {
            tb_renderer_set_latency(opened.renderer, (tb_latency_mode)mode);
            for (int frame = 0; frame < 4; frame++)
            {
                tb_renderer_wait_for_input(opened.renderer);
                draw(opened.renderer);
            }
        }
        const tb_renderer_latency_status status = status_of(opened.renderer);
        TB_TEST_EXPECT(status.running == NULL);
        TB_TEST_EXPECT_STRING(status.why_not.message, ==,
                              refuses == 0 ? "Fake: its library is missing"
                                           : "Fake: its driver is old");
        TB_TEST_EXPECT_UINT(status.last.frame, ==, 8u);
        TB_TEST_EXPECT_FLOAT(status.last.complete_seconds, >=, status.last.submit_seconds);
        close_screen(&opened);
    }
}

/* What a reducer measured is told in place of the engine's reckoning, once it
 * has measured a frame. */
TB_TEST(latency, a_reducer_that_measures_is_believed)
{
    screen opened = {0};

    open_screen(&opened);
    TB_TEST_REQUIRE(tb_renderer_add_latency_reducer(opened.renderer, &fake));
    tb_renderer_set_latency(opened.renderer, TB_LATENCY_ON);
    draw(opened.renderer);
    TB_TEST_EXPECT_UINT(status_of(opened.renderer).last.frame, ==, 1u);
    reducer.measured = true;
    TB_TEST_EXPECT_UINT(status_of(opened.renderer).last.frame, ==, 77u);
    close_screen(&opened);
}

/* A renderer holds so many reducers and no more. */
TB_TEST(latency, a_full_renderer_takes_no_more_reducers)
{
    static const char *const names[TB_RENDERER_MAX_LATENCY_REDUCERS + 1] = {"a", "b", "c", "d",
                                                                            "e"};
    tb_latency_reducer named[TB_RENDERER_MAX_LATENCY_REDUCERS + 1] = {{0}};
    screen opened = {0};

    open_screen(&opened);
    for (size_t index = 0; index < TB_TEST_COUNT_OF(named); index++)
    {
        named[index] = fake;
        named[index].name = names[index];
        TB_TEST_EXPECT(tb_renderer_add_latency_reducer(opened.renderer, &named[index]) ==
                       (index < TB_RENDERER_MAX_LATENCY_REDUCERS));
    }
    close_screen(&opened);
}

/* Low latency is on until a player says otherwise. */
TB_TEST(latency, the_setting_names_a_mode)
{
    tb_settings *const settings = tb_settings_create();
    tb_engine_settings engine = TB_ZERO;

    tb_engine_settings_add(settings, NULL, &engine);
    TB_TEST_EXPECT_INT(tb_renderer_latency_from_settings(&engine), ==, TB_LATENCY_ON);
    TB_TEST_EXPECT_INT(tb_setting_set_choice(engine.graphics.low_latency, 2), ==, TB_SETTING_OK);
    TB_TEST_EXPECT_INT(tb_renderer_latency_from_settings(&engine), ==, TB_LATENCY_BOOST);
    tb_settings_destroy(settings);
}

/* Reflex is there to be named on every platform, and where it cannot run, as on
 * a device that is not Direct3D 12's, it says why and makes nothing. */
TB_TEST(latency, reflex_says_why_it_does_not_run)
{
    const tb_latency_reducer *const reflex = tb_latency_reflex();
    const tb_rhi_device_options options = {.backend = TB_RHI_BACKEND_NULL};
    tb_rhi_device *device = NULL;
    tb_latency_error error = {0};
    void *state = &reducer;

    TB_TEST_EXPECT_STRING(reflex->name, ==, "reflex");
    TB_TEST_REQUIRE_UINT(tb_rhi_device_create(&options, &device, NULL), ==, TB_RHI_OK);
    TB_TEST_EXPECT(!reflex->available(device, &error));
    TB_TEST_EXPECT(tb_str_find(error.message, 0, TB_STR_END, "Direct3D 12") != TB_STR_NOT_FOUND);
    error = TB_LITERAL(tb_latency_error){0};
    TB_TEST_EXPECT(!reflex->create(device, NULL, &state, &error));
    TB_TEST_EXPECT(state == NULL);
    TB_TEST_EXPECT(tb_str_find(error.message, 0, TB_STR_END, "Direct3D 12") != TB_STR_NOT_FOUND);
    tb_rhi_device_destroy(device);
}
