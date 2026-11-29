/* badger-demo's director, driven frame by frame without a window: a scene's
 * functions called in the order demo.h promises; the fades' frames, the
 * scene made only under full black and first drawn under it; the scene's
 * time standing still while it is paused; returning home, at the player's
 * choice and at the scene's; a load in steps, and one that fails; and
 * exiting, from home and from a scene. */
#include "demo_context.h"
#include "demo_director.h"

#include "badger/engine_settings.h"
#include "badger/str.h"

#include "tb_test.h"

#include <string.h>

/* A frame of a 64th of a second, a tick as long: a length that adds up
 * exactly, so that a fade of a quarter of a second takes 16 frames. */
#define FRAME_SECONDS (1.0 / 64.0)

/* Bytes of the calls a scene records. */
#define CALLS_CAPACITY 1024

/* What the fake scene does, and what it saw. */
typedef struct fake_scene
{
    char calls[CALLS_CAPACITY]; /* Each call's name, then a space. */
    size_t load_steps;          /* Steps its load takes; 0 for none. */
    size_t loaded;              /* Steps taken. */
    bool fail_create;
    bool fail_load;
    bool ask_return;         /* Its update asks to return home. */
    double darkness_at_draw; /* At its first draw. */
    double seconds;          /* Its time, at its last update. */
    uint64_t ticks;          /* Ticks it ran. */
    uint32_t width;          /* Its last resize. */
    uint32_t changes;        /* Its last settings change. */
    demo_director *director; /* To ask how dark the frame is. */
    bool drawn;
} fake_scene;

static fake_scene fake = {0};

static void record(const char *call)
{
    const size_t used = tb_str_length(fake.calls);
    const size_t length = tb_str_length(call);

    TB_TEST_REQUIRE_UINT(used + length + 2, <, sizeof(fake.calls));
    memcpy(fake.calls + used, call, length);
    fake.calls[used + length] = ' ';
}

static bool fake_create(demo_context *context, void **state)
{
    (void)context;
    record("create");
    *state = &fake;
    return !fake.fail_create;
}

static demo_load fake_load(demo_context *context, void *state, float *progress)
{
    (void)context;
    (void)state;
    record("load");
    if (fake.fail_load)
    {
        return DEMO_LOAD_FAILED;
    }
    fake.loaded++;
    *progress = fake.load_steps > 0 ? (float)fake.loaded / (float)fake.load_steps : 1.0f;
    return fake.loaded >= fake.load_steps ? DEMO_LOAD_DONE : DEMO_LOAD_MORE;
}

static void fake_enter(demo_context *context, void *state)
{
    (void)context;
    (void)state;
    record("enter");
}

static void fake_tick(demo_context *context, void *state, const demo_time *time)
{
    (void)context;
    (void)state;
    (void)time;
    fake.ticks++;
}

static void fake_update(demo_context *context, void *state, const demo_time *time)
{
    (void)state;
    fake.seconds = time->seconds;
    if (fake.ask_return)
    {
        fake.ask_return = false;
        demo_return_to_host(context);
    }
}

static void fake_draw(demo_context *context, void *state, const demo_time *time)
{
    (void)context;
    (void)state;
    (void)time;
    if (!fake.drawn)
    {
        fake.darkness_at_draw = demo_director_darkness(fake.director);
        fake.drawn = true;
    }
}

static void fake_pause(demo_context *context, void *state)
{
    (void)context;
    (void)state;
    record("pause");
}

static void fake_resume(demo_context *context, void *state)
{
    (void)context;
    (void)state;
    record("resume");
}

static void fake_resize(demo_context *context, void *state, uint32_t width, uint32_t height)
{
    (void)context;
    (void)state;
    (void)height;
    fake.width = width;
}

static void fake_settings(demo_context *context, void *state, uint32_t changes)
{
    (void)context;
    (void)state;
    fake.changes = changes;
}

static bool fake_event(demo_context *context, void *state, const tb_window_event *event)
{
    (void)context;
    (void)state;
    return event->type == TB_WINDOW_EVENT_KEY_DOWN;
}

static void fake_leave(demo_context *context, void *state)
{
    (void)context;
    (void)state;
    record("leave");
}

static void fake_destroy(demo_context *context, void *state)
{
    (void)context;
    (void)state;
    record("destroy");
}

static const demo_scene fake_scene_functions = {.create = fake_create,
                                                .load = fake_load,
                                                .enter = fake_enter,
                                                .tick = fake_tick,
                                                .update = fake_update,
                                                .draw = fake_draw,
                                                .event = fake_event,
                                                .pause = fake_pause,
                                                .resume = fake_resume,
                                                .resize = fake_resize,
                                                .settings_changed = fake_settings,
                                                .leave = fake_leave,
                                                .destroy = fake_destroy};

/* A scene with only draw, as a demo may be. */
static const demo_scene bare_scene_functions = {.draw = fake_draw};

static const demo_entry fake_entry = {.name = "fake",
                                      .title = "Fake",
                                      .category = "Tests/Fakes",
                                      .description = "A scene that records what it is told.",
                                      .backends = "",
                                      .scene = &fake_scene_functions};

static const demo_entry bare_entry = {.name = "bare",
                                      .title = "Bare",
                                      .category = "Tests",
                                      .description = "Draws, and nothing else.",
                                      .backends = "",
                                      .scene = &bare_scene_functions};

typedef struct director_case
{
    tb_settings *settings;
    tb_engine_settings engine;
    demo_context *context;
    demo_director *director;
} director_case;

static void open_case(director_case *made, double fade_seconds)
{
    fake = (fake_scene){0};
    made->settings = tb_settings_create();
    tb_engine_settings_add(made->settings, &(tb_engine_settings_options){.developer = true},
                           &made->engine);
    made->context = demo_context_create(
        &(demo_context_desc){.settings = made->settings, .engine = &made->engine, .quiet = true});
    made->director = demo_director_create(&(demo_director_options){
        .context = made->context, .fade_seconds = fade_seconds, .easing = DEMO_EASING_LINEAR});
    fake.director = made->director;
}

static void close_case(director_case *made)
{
    demo_director_destroy(made->director);
    demo_context_destroy(made->context);
    tb_settings_destroy(made->settings);
}

/* A frame: the director moves on, then draws. */
static void frame(director_case *made)
{
    const demo_frame at = {.seconds = FRAME_SECONDS,
                           .alpha = 0.5,
                           .tick_seconds = FRAME_SECONDS,
                           .width = 1920,
                           .height = 1080};

    demo_director_tick(made->director, FRAME_SECONDS);
    demo_director_frame(made->director, &at);
    demo_director_draw(made->director, &at);
}

/* Frames until the director is in a phase; how many it took. */
static size_t frames_until(director_case *made, demo_phase phase)
{
    size_t count = 0;

    while (demo_director_phase(made->director) != phase)
    {
        TB_TEST_REQUIRE_UINT(count, <, 1000);
        frame(made);
        count++;
    }
    return count;
}

/* ---------------------------------------------------------------------------
 * Fades.
 * ------------------------------------------------------------------------- */

/* Each easing goes from 0 to 1, and is half way at half its time. */
TB_TEST(demo_fade, easings_run_from_none_to_all)
{
    for (int easing = 0; easing < DEMO_EASING_COUNT; easing++)
    {
        TB_TEST_EXPECT_FLOAT(demo_ease((demo_easing)easing, -1.0), ==, 0.0);
        TB_TEST_EXPECT_FLOAT(demo_ease((demo_easing)easing, 0.0), ==, 0.0);
        TB_TEST_EXPECT_FLOAT_NEAR(demo_ease((demo_easing)easing, 0.5), 0.5, 1e-9);
        TB_TEST_EXPECT_FLOAT(demo_ease((demo_easing)easing, 1.0), ==, 1.0);
        TB_TEST_EXPECT_FLOAT(demo_ease((demo_easing)easing, 2.0), ==, 1.0);
    }
    /* Eased fades start slower than an even one. */
    TB_TEST_EXPECT_FLOAT(demo_ease(DEMO_EASING_SMOOTH, 0.1), <, 0.1);
    TB_TEST_EXPECT_FLOAT(demo_ease(DEMO_EASING_CUBIC, 0.1), <, demo_ease(DEMO_EASING_SMOOTH, 0.1));
    TB_TEST_EXPECT_FLOAT(demo_ease(DEMO_EASING_CUBIC, 0.9), >, 0.9);
    TB_TEST_EXPECT_STRING(demo_easing_name(DEMO_EASING_CUBIC), ==, "cubic");
    TB_TEST_EXPECT_STRING(demo_easing_name(DEMO_EASING_COUNT), ==, "");
}

/* A fade begun midway starts from how dark it is, never jumping; one of no
 * length is there at once. */
TB_TEST(demo_fade, a_fade_starts_where_the_last_one_is)
{
    demo_fade fade = DEMO_FADE_CLEAR;

    demo_fade_start(&fade, 1.0, 1.0, DEMO_EASING_LINEAR);
    demo_fade_advance(&fade, 0.25);
    TB_TEST_EXPECT_FLOAT_NEAR(demo_fade_darkness(&fade), 0.25, 1e-9);
    TB_TEST_EXPECT(!demo_fade_done(&fade));
    demo_fade_start(&fade, 0.0, 1.0, DEMO_EASING_LINEAR);
    TB_TEST_EXPECT_FLOAT_NEAR(demo_fade_darkness(&fade), 0.25, 1e-9);
    demo_fade_advance(&fade, -5.0);
    TB_TEST_EXPECT_FLOAT_NEAR(demo_fade_darkness(&fade), 0.25, 1e-9);
    demo_fade_advance(&fade, 1.0);
    TB_TEST_EXPECT(demo_fade_done(&fade));
    TB_TEST_EXPECT_FLOAT(demo_fade_darkness(&fade), ==, 0.0);
    demo_fade_start(&fade, 1.0, 0.0, DEMO_EASING_SMOOTH);
    TB_TEST_EXPECT(demo_fade_done(&fade));
    TB_TEST_EXPECT_FLOAT(demo_fade_darkness(&fade), ==, 1.0);
}

/* ---------------------------------------------------------------------------
 * The lifecycle.
 * ------------------------------------------------------------------------- */

/* Open, play, pause, resume, and return: every function in its order, the
 * scene made only once the home screen is black, and first drawn while the
 * frame is still black, so that no frame shows it half made. */
TB_TEST(demo_director, a_scene_is_called_in_its_order)
{
    director_case made = {0};
    open_case(&made, 0.25);

    TB_TEST_EXPECT_INT(demo_director_phase(made.director), ==, DEMO_PHASE_HOME);
    TB_TEST_EXPECT(demo_director_home_shown(made.director));
    TB_TEST_EXPECT(demo_director_settled(made.director));
    TB_TEST_REQUIRE(demo_director_open(made.director, &fake_entry));
    TB_TEST_EXPECT(!demo_director_open(made.director, &fake_entry));
    TB_TEST_EXPECT(!demo_director_settled(made.director));
    /* A quarter of a second of fading: sixteen frames, darker each. */
    double last = 0.0;
    for (int index = 0; index < 15; index++)
    {
        frame(&made);
        TB_TEST_EXPECT_INT(demo_director_phase(made.director), ==, DEMO_PHASE_TO_SCENE);
        TB_TEST_EXPECT_FLOAT(demo_director_darkness(made.director), >, last);
        last = demo_director_darkness(made.director);
        TB_TEST_EXPECT_STRING(fake.calls, ==, "");
    }
    frame(&made);
    TB_TEST_EXPECT_INT(demo_director_phase(made.director), ==, DEMO_PHASE_LOADING);
    TB_TEST_EXPECT_FLOAT(demo_director_darkness(made.director), ==, 1.0);
    TB_TEST_EXPECT_STRING(fake.calls, ==, "create ");
    frame(&made);
    TB_TEST_EXPECT_STRING(fake.calls, ==, "create load enter ");
    TB_TEST_EXPECT_INT(demo_director_phase(made.director), ==, DEMO_PHASE_SCENE_IN);
    TB_TEST_EXPECT(demo_director_scene_shown(made.director));
    TB_TEST_EXPECT(fake.drawn);
    TB_TEST_EXPECT_FLOAT(fake.darkness_at_draw, ==, 1.0);
    TB_TEST_EXPECT_UINT(frames_until(&made, DEMO_PHASE_PLAYING), ==, 16);
    TB_TEST_EXPECT_FLOAT(demo_director_darkness(made.director), ==, 0.0);
    TB_TEST_EXPECT(demo_director_settled(made.director));

    demo_director_set_paused(made.director, true);
    demo_director_set_paused(made.director, true);
    demo_director_set_paused(made.director, false);
    TB_TEST_REQUIRE(demo_director_return_home(made.director));
    TB_TEST_EXPECT(!demo_director_return_home(made.director));
    (void)frames_until(&made, DEMO_PHASE_HOME_IN);
    TB_TEST_EXPECT_STRING(fake.calls, ==, "create load enter pause resume leave destroy ");
    TB_TEST_EXPECT_POINTER(demo_director_entry(made.director), ==, NULL);
    TB_TEST_EXPECT(demo_director_home_shown(made.director));
    TB_TEST_EXPECT_UINT(frames_until(&made, DEMO_PHASE_HOME), ==, 16);
    TB_TEST_EXPECT_STRING(demo_director_failure(made.director), ==, "");
    close_case(&made);
}

/* While paused, the scene runs no ticks and its time stands still; frames
 * go on. Resumed, its time goes on from where it stood. */
TB_TEST(demo_director, a_paused_scene_keeps_its_time)
{
    director_case made = {0};
    open_case(&made, 0.0);

    TB_TEST_REQUIRE(demo_director_open(made.director, &fake_entry));
    (void)frames_until(&made, DEMO_PHASE_PLAYING);
    for (int index = 0; index < 60; index++)
    {
        frame(&made);
    }
    const uint64_t ticks = fake.ticks;
    const double seconds = fake.seconds;
    TB_TEST_EXPECT_FLOAT(seconds, >, 0.9);
    demo_director_set_paused(made.director, true);
    TB_TEST_EXPECT(demo_director_paused(made.director));
    for (int index = 0; index < 60; index++)
    {
        frame(&made);
    }
    TB_TEST_EXPECT_UINT(fake.ticks, ==, ticks);
    TB_TEST_EXPECT_FLOAT(fake.seconds, ==, seconds);
    /* A paused scene takes no events: the host's menu has them. */
    const tb_window_event key = {.type = TB_WINDOW_EVENT_KEY_DOWN, .key = TB_KEY_W};
    TB_TEST_EXPECT(!demo_director_event(made.director, &key));
    demo_director_set_paused(made.director, false);
    TB_TEST_EXPECT(demo_director_event(made.director, &key));
    frame(&made);
    TB_TEST_EXPECT_UINT(fake.ticks, ==, ticks + 1);
    TB_TEST_EXPECT_FLOAT_NEAR(fake.seconds, seconds + FRAME_SECONDS, 1e-9);
    close_case(&made);
}

/* A scene that asks to return goes home after the frame, with the fade. */
TB_TEST(demo_director, a_scene_returns_to_the_host)
{
    director_case made = {0};
    open_case(&made, 0.1);

    TB_TEST_REQUIRE(demo_director_open(made.director, &fake_entry));
    (void)frames_until(&made, DEMO_PHASE_PLAYING);
    fake.ask_return = true;
    frame(&made);
    frame(&made);
    TB_TEST_EXPECT_INT(demo_director_phase(made.director), ==, DEMO_PHASE_TO_HOME);
    (void)frames_until(&made, DEMO_PHASE_HOME);
    TB_TEST_EXPECT(tb_str_ends_with(fake.calls, "leave destroy "));
    close_case(&made);
}

/* A load of several steps runs one a frame behind the black, its progress
 * rising, before the scene enters. */
TB_TEST(demo_director, a_load_runs_a_step_a_frame)
{
    director_case made = {0};
    open_case(&made, 0.0);

    fake.load_steps = 4;
    TB_TEST_REQUIRE(demo_director_open(made.director, &fake_entry));
    frame(&made);
    TB_TEST_EXPECT_INT(demo_director_phase(made.director), ==, DEMO_PHASE_LOADING);
    frame(&made);
    frame(&made);
    TB_TEST_EXPECT_FLOAT(demo_director_progress(made.director), ==, 0.5f);
    TB_TEST_EXPECT_INT(demo_director_phase(made.director), ==, DEMO_PHASE_LOADING);
    TB_TEST_EXPECT(!fake.drawn);
    frame(&made);
    frame(&made);
    TB_TEST_EXPECT_STRING(fake.calls, ==, "create load load load load enter ");
    TB_TEST_EXPECT_FLOAT(demo_director_progress(made.director), ==, 1.0f);
    close_case(&made);
}

/* A scene that cannot be made, or loaded, is destroyed, and the home
 * screen comes back saying why. */
TB_TEST(demo_director, a_scene_that_fails_goes_home_saying_why)
{
    director_case made = {0};
    open_case(&made, 0.0);

    fake.fail_create = true;
    TB_TEST_REQUIRE(demo_director_open(made.director, &fake_entry));
    (void)frames_until(&made, DEMO_PHASE_HOME);
    TB_TEST_EXPECT_STRING(fake.calls, ==, "create destroy ");
    TB_TEST_EXPECT_STRING(demo_director_failure(made.director), ==, "Fake could not be made.");

    fake = (fake_scene){.fail_load = true, .director = made.director};
    TB_TEST_REQUIRE(demo_director_open(made.director, &fake_entry));
    TB_TEST_EXPECT_STRING(demo_director_failure(made.director), ==, "");
    (void)frames_until(&made, DEMO_PHASE_HOME);
    TB_TEST_EXPECT_STRING(fake.calls, ==, "create load destroy ");
    TB_TEST_EXPECT_STRING(demo_director_failure(made.director), ==, "Fake could not be loaded.");
    close_case(&made);
}

/* Exiting from a scene leaves it under the black, then the director is
 * done; exiting again changes nothing. Exiting from home needs no scene. */
TB_TEST(demo_director, exiting_leaves_the_scene_first)
{
    director_case made = {0};
    open_case(&made, 0.05);

    TB_TEST_REQUIRE(demo_director_open(made.director, &fake_entry));
    (void)frames_until(&made, DEMO_PHASE_PLAYING);
    TB_TEST_REQUIRE(demo_director_exit(made.director));
    TB_TEST_EXPECT(!demo_director_exit(made.director));
    TB_TEST_EXPECT(demo_director_scene_shown(made.director));
    (void)frames_until(&made, DEMO_PHASE_EXITED);
    TB_TEST_EXPECT(tb_str_ends_with(fake.calls, "leave destroy "));
    TB_TEST_EXPECT_FLOAT(demo_director_darkness(made.director), ==, 1.0);
    TB_TEST_EXPECT_STRING(demo_phase_name(DEMO_PHASE_EXITED), ==, "exited");
    TB_TEST_EXPECT_STRING(demo_phase_name(DEMO_PHASE_COUNT), ==, "");
    close_case(&made);

    open_case(&made, 0.05);
    TB_TEST_REQUIRE(demo_director_exit(made.director));
    TB_TEST_EXPECT(demo_director_home_shown(made.director));
    (void)frames_until(&made, DEMO_PHASE_EXITED);
    TB_TEST_EXPECT_STRING(fake.calls, ==, "");
    close_case(&made);
}

/* The scene hears of the frame's size when it changes, and of settings;
 * a scene of draw alone runs as well, and a destroyed director leaves the
 * scene it runs. */
TB_TEST(demo_director, scenes_hear_of_changes_and_may_be_bare)
{
    director_case made = {0};
    open_case(&made, 0.0);

    TB_TEST_REQUIRE(demo_director_open(made.director, &fake_entry));
    (void)frames_until(&made, DEMO_PHASE_PLAYING);
    const demo_frame wider = {.seconds = FRAME_SECONDS, .width = 2560, .height = 1080};
    demo_director_frame(made.director, &wider);
    TB_TEST_EXPECT_UINT(fake.width, ==, 2560);
    demo_director_settings_changed(made.director, DEMO_CHANGE_RENDERER);
    TB_TEST_EXPECT_UINT(fake.changes, ==, DEMO_CHANGE_RENDERER);
    TB_TEST_EXPECT_STRING(demo_entry_of(made.context)->name, ==, "fake");
    demo_director_destroy(made.director);
    made.director = NULL;
    TB_TEST_EXPECT(tb_str_ends_with(fake.calls, "leave destroy "));
    TB_TEST_EXPECT_POINTER(demo_entry_of(made.context), ==, NULL);
    made.director = demo_director_create(&(demo_director_options){.context = made.context});
    fake.director = made.director;

    TB_TEST_REQUIRE(demo_director_open(made.director, &bare_entry));
    (void)frames_until(&made, DEMO_PHASE_PLAYING);
    demo_director_set_paused(made.director, true);
    demo_director_settings_changed(made.director, DEMO_CHANGE_SETTINGS);
    const tb_window_event key = {.type = TB_WINDOW_EVENT_KEY_DOWN, .key = TB_KEY_W};
    demo_director_set_paused(made.director, false);
    TB_TEST_EXPECT(!demo_director_event(made.director, &key));
    frame(&made);
    demo_director_set_fade(made.director, 0.0, DEMO_EASING_CUBIC);
    TB_TEST_REQUIRE(demo_director_return_home(made.director));
    (void)frames_until(&made, DEMO_PHASE_HOME);
    TB_TEST_EXPECT(fake.drawn);
    close_case(&made);
}
