/* A renderer's upscalers on the null backend, which every platform runs: one
 * of the test's own is given by name, starts when a frame asks for it,
 * decides the render size, and is handed every frame until it cannot run,
 * when the engine's own draws and the renderer says why. */
#include "badger/fmt.h"
#include "badger/renderer.h"
#include "badger/rhi_native.h"
#include "badger/str.h"
#include "badger/upscaler.h"
#include "badger/window.h"

#include "badger/test.h"

/* What the test's upscaler was called with. */
typedef struct seen
{
    bool missing;   /* `available` says no */
    bool refuses;   /* `create` fails */
    bool fails;     /* `record` fails */
    bool too_small; /* `render_size` fails */
    int created;
    int destroyed;
    int recorded;
    int resets;
    tb_upscaler_frame last;
} seen;

static seen upscaler;

static bool fake_available(tb_rhi_device *device, tb_upscaler_error *error)
{
    TB_TEST_EXPECT(device != NULL);
    (void)tb_fmt_buffer(error->message, sizeof(error->message), "%s",
                        upscaler.missing ? "its library is missing" : "");
    return !upscaler.missing;
}

static bool fake_create(tb_rhi_device *device, struct tb_log *log, void **state,
                        tb_upscaler_error *error)
{
    (void)device;
    (void)log;
    if (upscaler.refuses)
    {
        (void)tb_fmt_buffer(error->message, sizeof(error->message), "its driver is old");
        return false;
    }
    upscaler.created++;
    *state = &upscaler;
    return true;
}

static void fake_destroy(void *state)
{
    ((seen *)state)->destroyed++;
}

static bool fake_render_size(void *state, tb_upscaler_mode mode, uint32_t output_width,
                             uint32_t output_height, uint32_t *width, uint32_t *height)
{
    const uint32_t divisor = mode == TB_UPSCALER_MODE_PERFORMANCE ? 2u : 1u;

    if (((seen *)state)->too_small)
    {
        return false;
    }
    *width = output_width / divisor;
    *height = output_height / divisor;
    return true;
}

static bool fake_record(void *state, const tb_upscaler_frame *frame, tb_upscaler_error *error)
{
    seen *const calls = state;

    calls->recorded++;
    calls->resets += frame->reset ? 1 : 0;
    calls->last = *frame;
    if (calls->fails)
    {
        (void)tb_fmt_buffer(error->message, sizeof(error->message), "it ran out of memory");
        return false;
    }
    return true;
}

static const tb_upscaler fake = {.name = "fake",
                                 .title = "Fake",
                                 .version = 1,
                                 .available = fake_available,
                                 .create = fake_create,
                                 .destroy = fake_destroy,
                                 .render_size = fake_render_size,
                                 .record = fake_record};

typedef struct screen
{
    tb_window_system *system;
    tb_window *window;
    tb_renderer *renderer;
} screen;

/* A window and a renderer on the null backend with an upscaler, or a skipped
 * case where there is no windowing. */
static void open_screen(screen *opened, const tb_upscaler *given)
{
    tb_rhi_error error = TB_RHI_ERROR_INIT;
    tb_renderer_options options = {.profile = TB_RENDERER_PROFILE_FULL};

    *opened = (screen){0};
    upscaler = (seen){0};
    if (tb_window_system_open(NULL, &opened->system, NULL) != TB_WINDOW_OK)
    {
        TB_TEST_SKIP("no windowing here");
    }
    TB_TEST_REQUIRE_UINT(
        tb_window_create(opened->system,
                         &(tb_window_options){
                             .title = "upscaler", .width = 160, .height = 120, .fixed_size = true},
                         &opened->window, NULL),
        ==, TB_WINDOW_OK);
    options.window = opened->window;
    options.device = (tb_rhi_device_options){.backend = TB_RHI_BACKEND_NULL};
    TB_TEST_REQUIRE_UINT(tb_renderer_create(&options, &opened->renderer, &error), ==, TB_RHI_OK);
    TB_TEST_REQUIRE(tb_renderer_add_upscaler(opened->renderer, given));
}

static void close_screen(screen *opened)
{
    tb_renderer_destroy(opened->renderer);
    tb_window_destroy(opened->window);
    tb_window_system_close(opened->system);
}

static void ask_for(tb_renderer *renderer, const char *name, tb_upscaler_mode mode)
{
    tb_renderer_quality quality = TB_RENDERER_QUALITY_INIT;

    quality.upscaler = name;
    quality.upscaler_mode = mode;
    tb_renderer_set_quality(renderer, &quality);
}

static void draw_frames(tb_renderer *renderer, int count)
{
    const tb_camera camera = tb_camera_perspective(tb_radians(60.0f));

    for (int frame = 0; frame < count; frame++)
    {
        TB_TEST_REQUIRE(tb_renderer_begin_frame(renderer, &camera, (tb_vec4){0, 0, 0, 1}));
        TB_TEST_REQUIRE_UINT(tb_renderer_end_frame(renderer), ==, TB_RHI_OK);
    }
}

/* A renderer holds the upscalers it is given, one of each name. */
TB_TEST(upscaler, a_renderer_holds_one_of_each_name)
{
    screen opened = {0};
    const tb_upscaler *found[2] = {0};
    tb_upscaler_error why = {0};

    open_screen(&opened, &fake);
    TB_TEST_EXPECT(!tb_renderer_add_upscaler(opened.renderer, &fake));
    TB_TEST_EXPECT_UINT(tb_renderer_upscalers(opened.renderer, found, 2), ==, 1u);
    TB_TEST_EXPECT(found[0] == &fake);
    TB_TEST_EXPECT(tb_renderer_upscaler_available(opened.renderer, "fake", NULL));
    TB_TEST_EXPECT(!tb_renderer_upscaler_available(opened.renderer, "other", &why));
    TB_TEST_EXPECT(tb_str_find(why.message, 0, TB_STR_END, "other") != TB_STR_NOT_FOUND);
    upscaler.missing = true;
    TB_TEST_EXPECT(!tb_renderer_upscaler_available(opened.renderer, "fake", &why));
    TB_TEST_EXPECT_STRING(why.message, ==, "its library is missing");
    TB_TEST_EXPECT_INT(upscaler.created, ==, 0);
    close_screen(&opened);
}

/* The upscaler starts with the first frame that names it, sets the render
 * size, and is given each frame: the first to begin anew, the others to
 * follow. The engine's own takes over when none is named, and the one
 * started is kept for when it is named again. */
TB_TEST(upscaler, the_one_named_draws_the_frames)
{
    screen opened = {0};
    tb_renderer_upscaler_status status = {0};
    uint32_t width = 0;
    uint32_t height = 0;

    open_screen(&opened, &fake);
    draw_frames(opened.renderer, 1);
    TB_TEST_EXPECT_INT(upscaler.created, ==, 0);
    ask_for(opened.renderer, "fake", TB_UPSCALER_MODE_PERFORMANCE);
    draw_frames(opened.renderer, 3);
    TB_TEST_EXPECT_INT(upscaler.created, ==, 1);
    TB_TEST_EXPECT_INT(upscaler.recorded, ==, 3);
    TB_TEST_EXPECT_INT(upscaler.resets, ==, 1);
    const tb_viewport viewport = tb_renderer_viewport(opened.renderer);
    tb_renderer_render_size(opened.renderer, &width, &height);
    TB_TEST_EXPECT_UINT(width, ==, viewport.width / 2u);
    TB_TEST_EXPECT_UINT(height, ==, viewport.height / 2u);
    TB_TEST_EXPECT_UINT(upscaler.last.render_width, ==, width);
    TB_TEST_EXPECT_UINT(upscaler.last.output_height, ==, viewport.height);
    TB_TEST_EXPECT_UINT(upscaler.last.mode, ==, TB_UPSCALER_MODE_PERFORMANCE);
    TB_TEST_EXPECT(!upscaler.last.orthographic);
    tb_renderer_upscaler_status_of(opened.renderer, &status);
    TB_TEST_EXPECT(status.running == &fake);
    TB_TEST_EXPECT_STRING(status.why_not.message, ==, "");

    /* A cut begins anew. */
    tb_renderer_camera_cut(opened.renderer);
    draw_frames(opened.renderer, 1);
    TB_TEST_EXPECT_INT(upscaler.resets, ==, 2);

    ask_for(opened.renderer, NULL, TB_UPSCALER_MODE_NATIVE);
    draw_frames(opened.renderer, 2);
    tb_renderer_upscaler_status_of(opened.renderer, &status);
    TB_TEST_EXPECT(status.running == NULL);
    TB_TEST_EXPECT_INT(upscaler.recorded, ==, 4);
    TB_TEST_EXPECT_INT(upscaler.destroyed, ==, 0);
    ask_for(opened.renderer, "fake", TB_UPSCALER_MODE_NATIVE);
    draw_frames(opened.renderer, 1);
    TB_TEST_EXPECT_INT(upscaler.created, ==, 1);
    TB_TEST_EXPECT_INT(upscaler.resets, ==, 3);
    close_screen(&opened);
    TB_TEST_EXPECT_INT(upscaler.destroyed, ==, 1);
}

static bool never_available(tb_rhi_device *device, tb_upscaler_error *error)
{
    (void)device;
    (void)tb_fmt_buffer(error->message, sizeof(error->message), "of another vendor");
    return false;
}

/* Automatic is the first given that runs, whichever were given before it, and
 * the engine's own where none does, which nobody asked about and nothing
 * explains. One that failed is passed over until another choice was made. */
TB_TEST(upscaler, automatic_is_the_first_that_runs)
{
    screen opened = {0};
    tb_renderer_upscaler_status status = {0};
    tb_upscaler absent = fake;
    tb_upscaler later = fake;
    tb_upscaler automatic = fake;

    absent.name = "absent";
    absent.available = never_available;
    later.name = "later";
    automatic.name = TB_UPSCALER_AUTOMATIC;
    open_screen(&opened, &absent);
    TB_TEST_EXPECT(!tb_renderer_add_upscaler(opened.renderer, &automatic));
    TB_TEST_EXPECT(tb_renderer_upscaler_automatic(opened.renderer) == NULL);
    ask_for(opened.renderer, TB_UPSCALER_AUTOMATIC, TB_UPSCALER_MODE_QUALITY);
    draw_frames(opened.renderer, 2);
    tb_renderer_upscaler_status_of(opened.renderer, &status);
    TB_TEST_EXPECT(status.running == NULL);
    TB_TEST_EXPECT_STRING(status.why_not.message, ==, "");

    /* Given while such frames are drawn, they are found. */
    TB_TEST_REQUIRE(tb_renderer_add_upscaler(opened.renderer, &fake));
    TB_TEST_REQUIRE(tb_renderer_add_upscaler(opened.renderer, &later));
    TB_TEST_EXPECT(tb_renderer_upscaler_automatic(opened.renderer) == &fake);
    draw_frames(opened.renderer, 3);
    tb_renderer_upscaler_status_of(opened.renderer, &status);
    TB_TEST_EXPECT(status.running == &fake);
    TB_TEST_EXPECT_INT(upscaler.created, ==, 1);
    TB_TEST_EXPECT_INT(upscaler.recorded, ==, 3);

    /* It fails, and the next that runs takes over. */
    upscaler.fails = true;
    draw_frames(opened.renderer, 1);
    upscaler.fails = false;
    draw_frames(opened.renderer, 2);
    tb_renderer_upscaler_status_of(opened.renderer, &status);
    TB_TEST_EXPECT(status.running == &later);
    TB_TEST_EXPECT_INT(upscaler.created, ==, 2);
    TB_TEST_EXPECT_INT(upscaler.destroyed, ==, 1);

    /* Named, the one that failed is tried again; and so it is by automatic. */
    ask_for(opened.renderer, "fake", TB_UPSCALER_MODE_QUALITY);
    draw_frames(opened.renderer, 1);
    tb_renderer_upscaler_status_of(opened.renderer, &status);
    TB_TEST_EXPECT(status.running == &fake);
    ask_for(opened.renderer, TB_UPSCALER_AUTOMATIC, TB_UPSCALER_MODE_QUALITY);
    draw_frames(opened.renderer, 1);
    tb_renderer_upscaler_status_of(opened.renderer, &status);
    TB_TEST_EXPECT(status.running == &fake);
    TB_TEST_EXPECT_INT(upscaler.created, ==, 3);
    close_screen(&opened);
    TB_TEST_EXPECT_INT(upscaler.destroyed, ==, 3);
}

/* One that runs by name only is passed by in the automatic choice, and draws
 * when it is named. */
TB_TEST(upscaler, automatic_passes_by_one_that_runs_by_name_only)
{
    screen opened = {0};
    tb_renderer_upscaler_status status = {0};
    tb_upscaler named = fake;

    named.name = "named";
    named.by_name_only = true;
    open_screen(&opened, &named);
    TB_TEST_EXPECT(tb_renderer_upscaler_automatic(opened.renderer) == NULL);
    ask_for(opened.renderer, TB_UPSCALER_AUTOMATIC, TB_UPSCALER_MODE_QUALITY);
    draw_frames(opened.renderer, 1);
    tb_renderer_upscaler_status_of(opened.renderer, &status);
    TB_TEST_EXPECT(status.running == NULL);
    TB_TEST_EXPECT_INT(upscaler.created, ==, 0);

    TB_TEST_REQUIRE(tb_renderer_add_upscaler(opened.renderer, &fake));
    TB_TEST_EXPECT(tb_renderer_upscaler_automatic(opened.renderer) == &fake);
    ask_for(opened.renderer, "named", TB_UPSCALER_MODE_QUALITY);
    draw_frames(opened.renderer, 1);
    tb_renderer_upscaler_status_of(opened.renderer, &status);
    TB_TEST_EXPECT(status.running == &named);
    close_screen(&opened);
}

/* MetalFX can be given to a renderer of any backend and named there, and says
 * what it needs where it cannot run. */
TB_TEST(upscaler, metalfx_says_why_it_does_not_run)
{
    screen opened = {0};
    tb_renderer_upscaler_status status = {0};
    tb_upscaler_error why = {0};

    open_screen(&opened, tb_upscaler_metalfx());
    TB_TEST_EXPECT(!tb_renderer_upscaler_available(opened.renderer, "metalfx", &why));
    TB_TEST_EXPECT(tb_str_find(why.message, 0, TB_STR_END, "Metal") != TB_STR_NOT_FOUND);
    ask_for(opened.renderer, "metalfx", TB_UPSCALER_MODE_QUALITY);
    draw_frames(opened.renderer, 1);
    tb_renderer_upscaler_status_of(opened.renderer, &status);
    TB_TEST_EXPECT(status.running == NULL);
    TB_TEST_EXPECT_STRING(status.why_not.message, ==, why.message);
    close_screen(&opened);
}

/* MetalFX asked for by itself, without a renderer, on a device that is not Metal's
 * makes nothing, and says why as it does when asked whether it runs. */
TB_TEST(upscaler, metalfx_starts_on_no_other_device)
{
    const tb_upscaler *const metalfx = tb_upscaler_metalfx();
    const tb_rhi_device_options options = {.backend = TB_RHI_BACKEND_NULL};
    tb_rhi_device *device = NULL;
    void *state = &upscaler;
    tb_upscaler_error error = {0};

    TB_TEST_REQUIRE_UINT(tb_rhi_device_create(&options, &device, NULL), ==, TB_RHI_OK);
    TB_TEST_EXPECT(!metalfx->create(device, NULL, &state, &error));
    TB_TEST_EXPECT(state == NULL);
    TB_TEST_EXPECT(tb_str_find(error.message, 0, TB_STR_END, "Metal") != TB_STR_NOT_FOUND);
    tb_rhi_device_destroy(device);
}

/* Upscaling to four times the pixels takes four times the jitters, so that
 * each of the output's pixels has as many samples. */
TB_TEST(upscaler, the_jitter_covers_the_outputs_pixels)
{
    screen opened = {0};
    tb_vec2 first = {0};

    open_screen(&opened, &fake);
    ask_for(opened.renderer, "fake", TB_UPSCALER_MODE_PERFORMANCE);
    draw_frames(opened.renderer, 1);
    first = upscaler.last.jitter;
    draw_frames(opened.renderer, 8);
    TB_TEST_EXPECT(upscaler.last.jitter.x != first.x || upscaler.last.jitter.y != first.y);
    draw_frames(opened.renderer, 24);
    TB_TEST_EXPECT_FLOAT(upscaler.last.jitter.x, ==, first.x);
    TB_TEST_EXPECT_FLOAT(upscaler.last.jitter.y, ==, first.y);
    close_screen(&opened);
}

/* One that cannot run leaves the frame to the engine's own, and the
 * renderer says why: it is missing, it does not start, it cannot do the
 * size, or it fails while a frame is recorded, after which it is stopped. */
TB_TEST(upscaler, one_that_cannot_run_leaves_the_frame_to_the_engines)
{
    screen opened = {0};
    tb_renderer_upscaler_status status = {0};

    open_screen(&opened, &fake);
    ask_for(opened.renderer, "other", TB_UPSCALER_MODE_QUALITY);
    draw_frames(opened.renderer, 2);
    tb_renderer_upscaler_status_of(opened.renderer, &status);
    TB_TEST_EXPECT(status.running == NULL);
    TB_TEST_EXPECT(tb_str_find(status.why_not.message, 0, TB_STR_END, "other") != TB_STR_NOT_FOUND);

    upscaler.refuses = true;
    ask_for(opened.renderer, "fake", TB_UPSCALER_MODE_QUALITY);
    draw_frames(opened.renderer, 2);
    tb_renderer_upscaler_status_of(opened.renderer, &status);
    TB_TEST_EXPECT(status.running == NULL);
    TB_TEST_EXPECT_STRING(status.why_not.message, ==, "its driver is old");

    /* It is tried again only once another choice has been made. */
    upscaler.refuses = false;
    draw_frames(opened.renderer, 1);
    TB_TEST_EXPECT_INT(upscaler.created, ==, 0);
    ask_for(opened.renderer, NULL, TB_UPSCALER_MODE_QUALITY);
    draw_frames(opened.renderer, 1);
    ask_for(opened.renderer, "fake", TB_UPSCALER_MODE_QUALITY);
    upscaler.too_small = true;
    draw_frames(opened.renderer, 1);
    TB_TEST_EXPECT_INT(upscaler.created, ==, 1);
    TB_TEST_EXPECT_INT(upscaler.recorded, ==, 0);
    tb_renderer_upscaler_status_of(opened.renderer, &status);
    TB_TEST_EXPECT(tb_str_find(status.why_not.message, 0, TB_STR_END, "cannot make") !=
                   TB_STR_NOT_FOUND);

    upscaler.too_small = false;
    upscaler.fails = true;
    draw_frames(opened.renderer, 3);
    TB_TEST_EXPECT_INT(upscaler.recorded, ==, 1);
    TB_TEST_EXPECT_INT(upscaler.destroyed, ==, 1);
    tb_renderer_upscaler_status_of(opened.renderer, &status);
    TB_TEST_EXPECT(status.running == NULL);
    TB_TEST_EXPECT_STRING(status.why_not.message, ==, "it ran out of memory");
    close_screen(&opened);
    TB_TEST_EXPECT_INT(upscaler.destroyed, ==, 1);
}

/* A backend without its API's objects says so, and nothing is hooked. */
TB_TEST(rhi_native, a_backend_without_objects_says_so)
{
    tb_rhi_device *device = NULL;
    tb_rhi_native_device native = {.device = &upscaler};
    tb_rhi_texture texture = {0};
    const tb_rhi_device_options options = {.backend = TB_RHI_BACKEND_NULL};

    TB_TEST_REQUIRE_UINT(tb_rhi_device_create(&options, &device, NULL), ==, TB_RHI_OK);
    TB_TEST_REQUIRE_UINT(tb_rhi_texture_create(device,
                                               &(tb_rhi_texture_desc){
                                                   .format = TB_RHI_FORMAT_R8G8B8A8_UNORM,
                                                   .width = 4,
                                                   .height = 4,
                                                   .usage = TB_RHI_TEXTURE_SAMPLED,
                                               },
                                               &texture, NULL),
                         ==, TB_RHI_OK);
    TB_TEST_EXPECT(!tb_rhi_native_device_of(device, &native));
    TB_TEST_EXPECT(native.device == NULL);
    TB_TEST_EXPECT(tb_rhi_native_texture(device, texture) == NULL);
    TB_TEST_EXPECT_UINT(tb_rhi_native_state(device, TB_RHI_STATE_SHADER_READ), ==, 0u);
    TB_TEST_EXPECT(!tb_rhi_device_hook_swap_chains(device, NULL));
    tb_rhi_command_list *const list = tb_rhi_command_list_begin(device);
    TB_TEST_EXPECT(tb_rhi_cmd_begin_native(list) == NULL);
    tb_rhi_command_list_discard(list);
    tb_rhi_texture_destroy(device, texture);
    tb_rhi_device_destroy(device);
}

/* DLSS is there to be named on every platform, and where it cannot run, as
 * on a device that is not Direct3D 12's, it says why and makes nothing. */
TB_TEST(upscaler, dlss_says_why_it_does_not_run)
{
    const tb_upscaler *const dlss = tb_upscaler_dlss();
    const tb_rhi_device_options options = {.backend = TB_RHI_BACKEND_NULL};
    tb_rhi_device *device = NULL;
    tb_upscaler_error error = {0};
    void *state = &upscaler;

    TB_TEST_EXPECT_STRING(dlss->name, ==, "dlss");
    TB_TEST_REQUIRE_UINT(tb_rhi_device_create(&options, &device, NULL), ==, TB_RHI_OK);
    TB_TEST_EXPECT(!dlss->available(device, &error));
    TB_TEST_EXPECT_UINT(tb_str_find(error.message, 0, TB_STR_END, "Direct3D 12"), !=,
                        TB_STR_NOT_FOUND);
    error = (tb_upscaler_error){0};
    TB_TEST_EXPECT(!dlss->create(device, NULL, &state, &error));
    TB_TEST_EXPECT(state == NULL);
    TB_TEST_EXPECT_UINT(tb_str_find(error.message, 0, TB_STR_END, "Direct3D 12"), !=,
                        TB_STR_NOT_FOUND);
    tb_rhi_device_destroy(device);
}
