/* A renderer's frame generation on the null backend, which every platform
 * runs: a generator of the test's own is started and stopped with the swap
 * chain gone, told how many frames to make and when to rest, and handed every
 * frame that generates. */
#include "badger/engine_settings.h"
#include "badger/fmt.h"
#include "badger/frame_generator.h"
#include "badger/renderer.h"
#include "badger/str.h"
#include "badger/window.h"

#include "badger/test.h"

/* Frames after which a window of one size has settled, and more. */
#define SETTLED 12

/* What the test's generator was called with. */
typedef struct heard
{
    bool missing; /* `available` says no */
    bool refuses; /* `create` fails */
    bool balks;   /* `record` fails */
    bool faults;  /* `presented` tells a fault */
    uint32_t most;
    int created;
    int destroyed;
    int told; /* how often `generate` was called */
    uint32_t generated;
    bool automatic;
    int recorded;
    tb_frame_generator_frame frame; /* the last */
} heard;

static heard maker;

static bool fake_available(tb_rhi_device *device, tb_frame_generator_error *error)
{
    TB_TEST_EXPECT(device != NULL);
    (void)tb_fmt_buffer(error->message, sizeof(error->message), "%s",
                        maker.missing ? "its library is missing" : "");
    return !maker.missing;
}

static bool fake_create(tb_rhi_device *device, struct tb_log *log, void **state,
                        tb_frame_generator_error *error)
{
    (void)device;
    (void)log;
    if (maker.refuses)
    {
        (void)tb_fmt_buffer(error->message, sizeof(error->message), "its driver is old");
        return false;
    }
    maker.created++;
    maker.generated = 0;
    *state = &maker;
    return true;
}

static void fake_destroy(void *state)
{
    ((heard *)state)->destroyed++;
}

static uint32_t fake_most(void *state, uint32_t width, uint32_t height)
{
    (void)width;
    (void)height;
    return ((const heard *)state)->most;
}

static void fake_generate(void *state, uint32_t generated, bool automatic)
{
    heard *const calls = (heard *)state;

    calls->told++;
    calls->generated = generated;
    calls->automatic = automatic;
}

static bool fake_record(void *state, const tb_frame_generator_frame *frame,
                        tb_frame_generator_error *error)
{
    heard *const calls = (heard *)state;

    TB_TEST_EXPECT_UINT(calls->generated, >, 0u);
    calls->recorded++;
    calls->frame = *frame;
    if (calls->balks)
    {
        (void)tb_fmt_buffer(error->message, sizeof(error->message), "it takes no such frame");
    }
    return !calls->balks;
}

static uint32_t fake_presented(void *state, tb_frame_generator_error *error)
{
    const heard *const calls = (const heard *)state;

    (void)error;
    return calls->faults ? 0u : calls->generated + 1u;
}

static const tb_frame_generator fake = {.name = "fake",
                                        .title = "Fake",
                                        .version = 1,
                                        .available = fake_available,
                                        .create = fake_create,
                                        .destroy = fake_destroy,
                                        .most = fake_most,
                                        .generate = fake_generate,
                                        .record = fake_record,
                                        .presented = fake_presented};

typedef struct screen
{
    tb_window_system *system;
    tb_window *window;
    tb_renderer *renderer;
} screen;

/* A renderer that draws as games do, with temporal anti-aliasing. */
static void open_screen(screen *opened, uint32_t most)
{
    tb_renderer_options options = {.profile = TB_RENDERER_PROFILE_FULL};
    tb_renderer_quality quality = TB_RENDERER_QUALITY_INIT;

    maker = TB_LITERAL(heard){.most = most};
    *opened = TB_LITERAL(screen){0};
    if (tb_window_system_open(NULL, &opened->system, NULL) != TB_WINDOW_OK)
    {
        TB_TEST_SKIP("no windowing here");
    }
    TB_TEST_REQUIRE_UINT(
        tb_window_create(opened->system,
                         TB_TEMPORARY(tb_window_options, .title = "generated", .width = 160,
                                      .height = 120, .fixed_size = true),
                         &opened->window, NULL),
        ==, TB_WINDOW_OK);
    options.window = opened->window;
    options.device.backend = TB_RHI_BACKEND_NULL;
    TB_TEST_REQUIRE_UINT(tb_renderer_create(&options, &opened->renderer, NULL), ==, TB_RHI_OK);
    quality.temporal_aa = true;
    tb_renderer_set_quality(opened->renderer, &quality);
    TB_TEST_REQUIRE(tb_renderer_add_frame_generator(opened->renderer, &fake));
}

static void close_screen(screen *opened)
{
    tb_renderer_destroy(opened->renderer);
    tb_window_destroy(opened->window);
    tb_window_system_close(opened->system);
}

static void draw(tb_renderer *renderer, int frames)
{
    const tb_camera camera = tb_camera_perspective(tb_radians(60.0f));

    for (int frame = 0; frame < frames; frame++)
    {
        TB_TEST_REQUIRE(
            tb_renderer_begin_frame(renderer, &camera, TB_LITERAL(tb_vec4){0, 0, 0, 1}));
        TB_TEST_REQUIRE_UINT(tb_renderer_end_frame(renderer), ==, TB_RHI_OK);
    }
}

static tb_renderer_generation_status status_of(const tb_renderer *renderer)
{
    tb_renderer_generation_status status = {0};

    tb_renderer_generation_status_of(renderer, &status);
    return status;
}

/* A renderer holds one generator of each name and so many in all. */
TB_TEST(frame_generation, a_renderer_holds_one_of_each_name)
{
    static const char *const names[TB_RENDERER_MAX_FRAME_GENERATORS] = {"a", "b", "c", "d"};
    tb_frame_generator named[TB_RENDERER_MAX_FRAME_GENERATORS] = {{0}};
    screen opened = {0};

    open_screen(&opened, 1);
    TB_TEST_EXPECT(!tb_renderer_add_frame_generator(opened.renderer, &fake));
    for (size_t index = 0; index < TB_TEST_COUNT_OF(named); index++)
    {
        named[index] = fake;
        named[index].name = names[index];
        TB_TEST_EXPECT(tb_renderer_add_frame_generator(opened.renderer, &named[index]) ==
                       (index + 1 < TB_RENDERER_MAX_FRAME_GENERATORS));
    }
    close_screen(&opened);
}

/* One is started when generation is asked for, rests until the window has
 * settled, and is stopped when generation is off again. */
TB_TEST(frame_generation, one_runs_while_it_is_asked_for)
{
    screen opened = {0};

    open_screen(&opened, 1);
    draw(opened.renderer, 2);
    TB_TEST_EXPECT_INT(maker.created, ==, 0);
    tb_renderer_set_frame_generation(opened.renderer, TB_FRAME_GENERATION_2X);
    draw(opened.renderer, 1);
    TB_TEST_EXPECT_INT(maker.created, ==, 1);
    TB_TEST_EXPECT_INT(maker.recorded, ==, 0);
    TB_TEST_EXPECT(status_of(opened.renderer).running == &fake);
    TB_TEST_EXPECT(status_of(opened.renderer).resting != NULL);
    draw(opened.renderer, SETTLED);
    TB_TEST_EXPECT(status_of(opened.renderer).resting == NULL);
    TB_TEST_EXPECT_UINT(status_of(opened.renderer).generated, ==, 1u);
    TB_TEST_EXPECT_INT(maker.recorded, >, 0);
    tb_renderer_set_frame_generation(opened.renderer, TB_FRAME_GENERATION_OFF);
    draw(opened.renderer, 2);
    TB_TEST_EXPECT_INT(maker.destroyed, ==, 1);
    TB_TEST_EXPECT(status_of(opened.renderer).running == NULL);
    tb_renderer_set_frame_generation(opened.renderer, TB_FRAME_GENERATION_2X);
    draw(opened.renderer, 1);
    TB_TEST_EXPECT_INT(maker.created, ==, 2);
    close_screen(&opened);
    TB_TEST_EXPECT_INT(maker.destroyed, ==, 2);
}

/* What is asked for is given up to what the generator can, and automatic is
 * its most, said to be so. */
TB_TEST(frame_generation, no_more_is_asked_than_can_be_made)
{
    static const struct
    {
        tb_frame_generation mode;
        uint32_t generated;
        bool automatic;
    } cases[] = {{TB_FRAME_GENERATION_2X, 1, false},
                 {TB_FRAME_GENERATION_3X, 2, false},
                 {TB_FRAME_GENERATION_4X, 3, false},
                 {TB_FRAME_GENERATION_6X, 3, false},
                 {TB_FRAME_GENERATION_AUTO, 3, true}};
    screen opened = {0};

    open_screen(&opened, 3);
    for (size_t index = 0; index < TB_TEST_COUNT_OF(cases); index++)
    {
        TB_TEST_CONTEXT("mode %d", (int)cases[index].mode);
        tb_renderer_set_frame_generation(opened.renderer, cases[index].mode);
        draw(opened.renderer, SETTLED);
        TB_TEST_EXPECT_UINT(maker.generated, ==, cases[index].generated);
        TB_TEST_EXPECT(maker.automatic == cases[index].automatic);
    }
    TB_TEST_EXPECT_INT(maker.created, ==, 1);
    close_screen(&opened);
}

/* Holding it is for one frame, whether called in it or before it, and keeps
 * the generator. */
TB_TEST(frame_generation, a_held_frame_is_shown_alone)
{
    const tb_camera camera = tb_camera_perspective(tb_radians(60.0f));
    screen opened = {0};

    open_screen(&opened, 1);
    tb_renderer_set_frame_generation(opened.renderer, TB_FRAME_GENERATION_2X);
    draw(opened.renderer, SETTLED);
    for (int inside = 0; inside < 2; inside++)
    {
        TB_TEST_CONTEXT("held inside the frame: %d", inside);
        const int recorded = maker.recorded;
        if (inside == 0)
        {
            tb_renderer_hold_frame_generation(opened.renderer);
        }
        TB_TEST_REQUIRE(
            tb_renderer_begin_frame(opened.renderer, &camera, TB_LITERAL(tb_vec4){0, 0, 0, 1}));
        if (inside == 1)
        {
            tb_renderer_hold_frame_generation(opened.renderer);
        }
        TB_TEST_REQUIRE_UINT(tb_renderer_end_frame(opened.renderer), ==, TB_RHI_OK);
        TB_TEST_EXPECT_UINT(maker.generated, ==, 0u);
        TB_TEST_EXPECT_INT(maker.recorded, ==, recorded);
        TB_TEST_EXPECT(status_of(opened.renderer).resting != NULL);
        draw(opened.renderer, 1);
        TB_TEST_EXPECT_UINT(maker.generated, ==, 1u);
        TB_TEST_EXPECT_INT(maker.recorded, ==, recorded + 1);
    }
    TB_TEST_EXPECT_INT(maker.destroyed, ==, 0);
    close_screen(&opened);
}

/* A swap chain that changes, as with vertical sync or the window's size, has
 * it rest first, and go on once nothing has changed for a while. */
TB_TEST(frame_generation, it_rests_while_the_swap_chain_changes)
{
    screen opened = {0};

    open_screen(&opened, 1);
    tb_renderer_set_frame_generation(opened.renderer, TB_FRAME_GENERATION_2X);
    draw(opened.renderer, SETTLED);
    TB_TEST_EXPECT_UINT(maker.generated, ==, 1u);
    for (int change = 0; change < 5; change++)
    {
        tb_renderer_set_vsync(opened.renderer, change % 2 == 0);
        draw(opened.renderer, 1);
        TB_TEST_EXPECT_UINT(maker.generated, ==, 0u);
    }
    draw(opened.renderer, SETTLED);
    TB_TEST_EXPECT_UINT(maker.generated, ==, 1u);
    TB_TEST_EXPECT_INT(maker.created, ==, 1);
    close_screen(&opened);
}

/* Without a history there is no motion to make a frame by, and the status
 * says what is wanted. */
TB_TEST(frame_generation, it_rests_without_temporal_anti_aliasing)
{
    tb_renderer_quality quality = TB_RENDERER_QUALITY_INIT;
    screen opened = {0};

    open_screen(&opened, 1);
    quality.temporal_aa = false;
    tb_renderer_set_quality(opened.renderer, &quality);
    tb_renderer_set_frame_generation(opened.renderer, TB_FRAME_GENERATION_2X);
    draw(opened.renderer, SETTLED);
    const tb_renderer_generation_status status = status_of(opened.renderer);
    TB_TEST_REQUIRE(status.resting != NULL);
    TB_TEST_EXPECT(tb_str_find(status.resting, 0, TB_STR_END, "temporal") != TB_STR_NOT_FOUND);
    TB_TEST_EXPECT_INT(maker.recorded, ==, 0);
    close_screen(&opened);
}

/* Frames made between those that hold a flash back would show it. */
TB_TEST(frame_generation, it_rests_while_flashing_is_reduced)
{
    tb_renderer_quality quality = TB_RENDERER_QUALITY_INIT;
    screen opened = {0};

    open_screen(&opened, 1);
    quality.reduce_flashing = true;
    tb_renderer_set_quality(opened.renderer, &quality);
    tb_renderer_set_frame_generation(opened.renderer, TB_FRAME_GENERATION_2X);
    draw(opened.renderer, SETTLED);
    const tb_renderer_generation_status status = status_of(opened.renderer);
    TB_TEST_REQUIRE(status.resting != NULL);
    TB_TEST_EXPECT(tb_str_find(status.resting, 0, TB_STR_END, "flashing") != TB_STR_NOT_FOUND);
    TB_TEST_EXPECT_INT(maker.recorded, ==, 0);
    close_screen(&opened);
}

/* Each frame is handed over whole, by its number, the first of a camera's cut
 * as one that nothing comes before. */
TB_TEST(frame_generation, a_generator_is_told_of_every_frame)
{
    screen opened = {0};
    uint32_t width = 0;
    uint32_t height = 0;

    open_screen(&opened, 1);
    tb_renderer_set_frame_generation(opened.renderer, TB_FRAME_GENERATION_2X);
    draw(opened.renderer, SETTLED);
    tb_renderer_size(opened.renderer, &width, &height);
    const tb_frame_generator_frame before = maker.frame;
    TB_TEST_EXPECT(!before.reset);
    TB_TEST_EXPECT_UINT(before.output_width, ==, width);
    TB_TEST_EXPECT_UINT(before.output_height, ==, height);
    TB_TEST_EXPECT_UINT(before.rect.width, ==, width);
    TB_TEST_EXPECT_UINT(before.depth.generation, !=, 0u);
    TB_TEST_EXPECT_UINT(before.motion.generation, !=, 0u);
    TB_TEST_EXPECT_UINT(before.scene.generation, !=, 0u);
    TB_TEST_EXPECT_UINT(before.interface_opacity.generation, !=, 0u);
    tb_renderer_camera_cut(opened.renderer);
    draw(opened.renderer, 1);
    TB_TEST_EXPECT(maker.frame.reset);
    TB_TEST_EXPECT_UINT(maker.frame.frame, ==, before.frame + 1);
    close_screen(&opened);
}

/* The rates a player is told come of what was shown, not of what was asked. */
TB_TEST(frame_generation, frames_shown_are_counted_apart_from_those_rendered)
{
    screen opened = {0};

    open_screen(&opened, 3);
    draw(opened.renderer, 5);
    TB_TEST_EXPECT_UINT(status_of(opened.renderer).rendered, ==, 5u);
    TB_TEST_EXPECT_UINT(status_of(opened.renderer).shown, ==, 5u);
    tb_renderer_set_frame_generation(opened.renderer, TB_FRAME_GENERATION_4X);
    draw(opened.renderer, SETTLED);
    const tb_renderer_generation_status before = status_of(opened.renderer);
    draw(opened.renderer, 10);
    TB_TEST_EXPECT_UINT(status_of(opened.renderer).rendered, ==, before.rendered + 10);
    TB_TEST_EXPECT_UINT(status_of(opened.renderer).shown, ==, before.shown + 40);
    close_screen(&opened);
}

/* One that cannot run, or that fails as it runs, leaves the rendered frames,
 * says why, and is not tried again until generation is asked for anew. */
TB_TEST(frame_generation, one_that_fails_leaves_the_rendered_frames)
{
    static const char *const why[] = {"Fake: its library is missing", "Fake: its driver is old",
                                      "Fake: it takes no such frame", "Fake: it failed"};

    for (int fails = 0; fails < 4; fails++)
    {
        screen opened = {0};

        TB_TEST_CONTEXT("fails at %d", fails);
        open_screen(&opened, 1);
        maker.missing = fails == 0;
        maker.refuses = fails == 1;
        maker.balks = fails == 2;
        maker.faults = fails == 3;
        tb_renderer_set_frame_generation(opened.renderer, TB_FRAME_GENERATION_2X);
        draw(opened.renderer, SETTLED);
        const tb_renderer_generation_status status = status_of(opened.renderer);
        TB_TEST_EXPECT(status.running == NULL);
        TB_TEST_EXPECT_STRING(status.why_not.message, ==, why[fails]);
        TB_TEST_EXPECT_UINT(status.rendered, ==, status.shown);
        TB_TEST_EXPECT_INT(maker.created, ==, maker.destroyed);
        TB_TEST_EXPECT_INT(maker.created, ==, fails < 2 ? 0 : 1);
        maker = TB_LITERAL(heard){.most = 1};
        draw(opened.renderer, SETTLED);
        TB_TEST_EXPECT_INT(maker.created, ==, 0);
        tb_renderer_set_frame_generation(opened.renderer, TB_FRAME_GENERATION_OFF);
        draw(opened.renderer, 1);
        const tb_renderer_generation_status fine = status_of(opened.renderer);
        TB_TEST_EXPECT_STRING(fine.why_not.message, ==, "");
        tb_renderer_set_frame_generation(opened.renderer, TB_FRAME_GENERATION_2X);
        draw(opened.renderer, 1);
        TB_TEST_EXPECT_INT(maker.created, ==, 1);
        close_screen(&opened);
    }
}

/* A generated frame holds the rendered one back, so low latency is on while
 * one runs, and as it was asked for after. */
TB_TEST(frame_generation, low_latency_is_on_while_it_runs)
{
    screen opened = {0};
    tb_renderer_latency_status latency = {0};

    open_screen(&opened, 1);
    tb_renderer_set_latency(opened.renderer, TB_LATENCY_OFF);
    tb_renderer_set_frame_generation(opened.renderer, TB_FRAME_GENERATION_2X);
    draw(opened.renderer, 2);
    tb_renderer_latency_status_of(opened.renderer, &latency);
    TB_TEST_EXPECT_INT(latency.mode, ==, TB_LATENCY_ON);
    tb_renderer_set_frame_generation(opened.renderer, TB_FRAME_GENERATION_OFF);
    draw(opened.renderer, 2);
    tb_renderer_latency_status_of(opened.renderer, &latency);
    TB_TEST_EXPECT_INT(latency.mode, ==, TB_LATENCY_OFF);
    close_screen(&opened);
}

/* In a window too small for the generator it rests, and is kept. */
TB_TEST(frame_generation, it_rests_in_a_window_too_small)
{
    screen opened = {0};

    open_screen(&opened, 0);
    tb_renderer_set_frame_generation(opened.renderer, TB_FRAME_GENERATION_2X);
    draw(opened.renderer, SETTLED);
    const tb_renderer_generation_status status = status_of(opened.renderer);
    TB_TEST_EXPECT(status.running == &fake);
    TB_TEST_REQUIRE(status.resting != NULL);
    TB_TEST_EXPECT(tb_str_find(status.resting, 0, TB_STR_END, "small") != TB_STR_NOT_FOUND);
    TB_TEST_EXPECT_INT(maker.recorded, ==, 0);
    maker.most = 1;
    draw(opened.renderer, 1);
    TB_TEST_EXPECT_INT(maker.recorded, ==, 1);
    close_screen(&opened);
}

/* DLSS Frame Generation is there to be named on every platform, and where it
 * cannot run, as on a device that is not Direct3D 12's, it says why and makes
 * nothing. */
TB_TEST(frame_generation, dlss_says_why_it_does_not_run)
{
    const tb_frame_generator *const dlss = tb_frame_generator_dlss();
    const tb_rhi_device_options options = {.backend = TB_RHI_BACKEND_NULL};
    tb_rhi_device *device = NULL;
    void *state = &maker;

    TB_TEST_EXPECT_STRING(dlss->name, ==, "dlss");
    TB_TEST_REQUIRE_UINT(tb_rhi_device_create(&options, &device, NULL), ==, TB_RHI_OK);
    for (int made = 0; made < 2; made++)
    {
        tb_frame_generator_error error = {0};

        TB_TEST_EXPECT(made == 0 ? !dlss->available(device, &error)
                                 : !dlss->create(device, NULL, &state, &error));
        TB_TEST_EXPECT(tb_str_find(error.message, 0, TB_STR_END, "Direct3D 12") !=
                       TB_STR_NOT_FOUND);
    }
    TB_TEST_EXPECT(state == NULL);
    tb_rhi_device_destroy(device);
}

/* Turned on in a window that settled long ago, with low latency off: nothing is
 * made before low latency is on, which a frame settles as it begins, before it
 * starts a generator. */
TB_TEST(frame_generation, low_latency_is_on_before_the_first_is_made)
{
    screen opened = {0};
    tb_renderer_latency_status latency = {0};

    open_screen(&opened, 1);
    tb_renderer_set_latency(opened.renderer, TB_LATENCY_OFF);
    draw(opened.renderer, SETTLED);
    tb_renderer_set_frame_generation(opened.renderer, TB_FRAME_GENERATION_2X);
    for (int frame = 0; frame < SETTLED && maker.recorded == 0; frame++)
    {
        tb_renderer_latency_status_of(opened.renderer, &latency);
        tb_renderer_wait_for_input(opened.renderer);
        draw(opened.renderer, 1);
    }
    TB_TEST_EXPECT_INT(maker.recorded, ==, 1);
    TB_TEST_EXPECT_INT(latency.mode, ==, TB_LATENCY_ON);
    close_screen(&opened);
}

/* Generated frames are a player's to ask for. */
TB_TEST(frame_generation, the_setting_names_a_mode)
{
    tb_settings *const settings = tb_settings_create();
    tb_engine_settings engine = TB_ZERO;

    tb_engine_settings_add(settings, NULL, &engine);
    TB_TEST_EXPECT_INT(tb_renderer_frame_generation_from_settings(&engine), ==,
                       TB_FRAME_GENERATION_OFF);
    TB_TEST_EXPECT_INT(
        tb_setting_set_choice(engine.graphics.frame_generation, TB_FRAME_GENERATION_COUNT - 1), ==,
        TB_SETTING_OK);
    TB_TEST_EXPECT_INT(tb_renderer_frame_generation_from_settings(&engine), ==,
                       TB_FRAME_GENERATION_AUTO);
    tb_settings_destroy(settings);
}
