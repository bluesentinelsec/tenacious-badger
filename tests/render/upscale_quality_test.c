/* How near an upscaler, the engine's own or Apple's, comes to the picture it
 * stands for.
 * A scene of what temporal upscalers find hard (poles thinner than a pixel,
 * fine checks running to the horizon, a ball crossing in front of both) is
 * drawn upscaled, and compared with the same instant drawn with 64 samples a
 * pixel: standing still, as the camera turns, and where the ball has just
 * been, whether or not the renderer was told that it moves; and soon after the
 * sun has dimmed. What stands still is also compared with itself a frame
 * later, which is its shimmer. */
#include "badger/canvas.h"
#include "badger/light.h"
#include "badger/log.h"
#include "badger/material.h"
#include "badger/memory.h"
#include "badger/sky.h"
#include "badger/upscaler.h"
#include "badger/window.h"
#include "engine_test.h"

#include "golden.h"
#include "tb_test.h"

#include <math.h>
#include <string.h>

/* The backend the case runs on. */
static tb_rhi_backend tb_test_backend = TB_RHI_BACKEND_D3D12;

#define POLES 9
/* Frames before the one compared, enough for the history to settle. */
#define SETTLED 48
/* Pictures averaged for the reference a side, each of 2x2 samples a pixel. */
#define REFERENCE_SIDE 4
/* Frames after a light changes, in which the change should be seen. */
#define SOON 4
#define CHECKS_SIDE 64u
#define VIEW_ANGLE 50.0f

typedef struct stage
{
    tb_window_system *system;
    tb_window *window;
    tb_renderer *renderer;
    tb_log *log;
    tb_mesh *cube;
    tb_mesh *plane;
    tb_mesh *sphere;
    tb_texture *checks;
    tb_material *floor;
    tb_material *pole;
    tb_material *ball;
    tb_light sun;
    tb_light_id sun_id;
} stage;

/* An instant of the scene: how far the camera has turned, and where the ball
 * is across the view. */
typedef struct instant
{
    float yaw;
    float ball;
    bool unnamed; /* the ball is drawn as no object, so that nothing says it moves */
} instant;

static bool hear(void *context, const tb_log_record *record, const char *text, size_t text_length)
{
    (void)context;
    (void)text;
    (void)text_length;
    if (record->level >= TB_LOG_WARNING)
    {
        TB_TEST_FAIL("validation: %.*s", (int)record->length, record->message);
    }
    return true;
}

static void open_stage(stage *opened)
{
    tb_rhi_error error = TB_RHI_ERROR_INIT;
    tb_renderer_options options = {0};
    tb_rhi_device_info info = {0};
    tb_material_desc desc = TB_MATERIAL_DESC_INIT;
    tb_light light = TB_LIGHT_INIT;
    tb_sky sky = TB_SKY_PROCEDURAL_INIT;
    uint8_t texels[CHECKS_SIDE * CHECKS_SIDE * 4] = {0};

    *opened = (stage){0};
    if (!tb_rhi_backend_implemented(tb_test_backend))
    {
        TB_TEST_SKIP("%s is not a backend of this platform", tb_rhi_backend_name(tb_test_backend));
    }
    golden_skip_without_backend(tb_test_backend);
    if (tb_window_system_open(NULL, &opened->system, NULL) != TB_WINDOW_OK)
    {
        TB_TEST_SKIP("no windowing here");
    }
    opened->window = golden_window(opened->system, "upscale quality");
    opened->log = tb_engine_test_log("test.upscale", hear, NULL);
    options.window = opened->window;
    options.log = opened->log;
    options.profile = TB_RENDERER_PROFILE_FULL;
    options.device =
        (tb_rhi_device_options){.backend = tb_test_backend,
                                .adapter = tb_test_backend == TB_RHI_BACKEND_OPENGL ||
                                                   tb_test_backend == TB_RHI_BACKEND_METAL
                                               ? TB_RHI_ADAPTER_HIGH_PERFORMANCE
                                               : TB_RHI_ADAPTER_SOFTWARE,
                                .validation = true};
    if (tb_renderer_create(&options, &opened->renderer, &error) != TB_RHI_OK)
    {
        (void)tb_log_shutdown();
        tb_window_destroy(opened->window);
        tb_window_system_close(opened->system);
        TB_TEST_SKIP("no renderer: %s", error.message);
    }
    tb_rhi_device_info_of(tb_renderer_device(opened->renderer), &info);
    if ((info.features & TB_RHI_FEATURE_HEAP_INDICES) == 0)
    {
        tb_renderer_destroy(opened->renderer);
        (void)tb_log_shutdown();
        tb_window_destroy(opened->window);
        tb_window_system_close(opened->system);
        TB_TEST_SKIP("no bindless resources on this device, so no raster lighting mode");
    }
    if (tb_test_backend == TB_RHI_BACKEND_OPENGL && info.software &&
        tb_rhi_backend_implemented(TB_RHI_BACKEND_METAL))
    {
        /* Apple's takes seconds for each of hundreds of frames, and Metal draws them here. */
        tb_renderer_destroy(opened->renderer);
        (void)tb_log_shutdown();
        tb_window_destroy(opened->window);
        tb_window_system_close(opened->system);
        TB_TEST_SKIP("this Mac's OpenGL has no GPU to draw on");
    }
    opened->cube = tb_mesh_create_shape(opened->renderer, TB_MESH_CUBE, 0);
    opened->plane = tb_mesh_create_shape(opened->renderer, TB_MESH_PLANE, 0);
    opened->sphere = tb_mesh_create_shape(opened->renderer, TB_MESH_SPHERE, 24);
    tb_image_fill_checkerboard(texels, sizeof(texels), CHECKS_SIDE, CHECKS_SIDE, 8,
                               (tb_vec4){0.8f, 0.8f, 0.8f, 1}, (tb_vec4){0.1f, 0.12f, 0.2f, 1});
    opened->checks = tb_texture_create(
        opened->renderer, &(tb_texture_desc){.width = CHECKS_SIDE, .height = CHECKS_SIDE}, texels,
        sizeof(texels));
    desc.base_color = opened->checks;
    desc.uv_scale = (tb_vec2){6, 6};
    opened->floor = tb_material_create(opened->renderer, &desc);
    desc = (tb_material_desc)TB_MATERIAL_DESC_INIT;
    desc.base_color_factor = (tb_vec4){0.9f, 0.85f, 0.7f, 1};
    opened->pole = tb_material_create(opened->renderer, &desc);
    desc.base_color_factor = (tb_vec4){0.8f, 0.08f, 0.05f, 1};
    opened->ball = tb_material_create(opened->renderer, &desc);
    tb_renderer_set_sky(opened->renderer, &sky);
    light.kind = TB_LIGHT_DIRECTIONAL;
    light.direction = tb_vec3_negate(sky.sun_direction);
    light.color = sky.sun_color;
    light.intensity = 1.2f;
    opened->sun = light;
    opened->sun_id = tb_renderer_add_light(opened->renderer, &light);
    TB_TEST_REQUIRE(opened->sun_id.id != 0);
}

static void close_stage(stage *opened)
{
    tb_material_destroy(opened->renderer, opened->ball);
    tb_material_destroy(opened->renderer, opened->pole);
    tb_material_destroy(opened->renderer, opened->floor);
    tb_texture_destroy(opened->renderer, opened->checks);
    tb_mesh_destroy(opened->renderer, opened->sphere);
    tb_mesh_destroy(opened->renderer, opened->plane);
    tb_mesh_destroy(opened->renderer, opened->cube);
    tb_renderer_destroy(opened->renderer);
    (void)tb_log_shutdown();
    tb_window_destroy(opened->window);
    tb_window_system_close(opened->system);
}

/* Draw an instant, the view moved by a share of a pixel right and down. */
static void draw_instant(stage *opened, instant at, float right, float down, bool capture)
{
    const float pixel = tb_radians(VIEW_ANGLE) / (float)GOLDEN_HEIGHT;
    const float yaw = at.yaw + right * pixel;
    const float pitch = -0.12f - down * pixel;
    const tb_vec3 eye = {0, 1.5f, 6.0f};
    const tb_vec3 way = {sinf(yaw) * cosf(pitch), sinf(pitch), -cosf(yaw) * cosf(pitch)};
    tb_camera camera = tb_camera_perspective(tb_radians(VIEW_ANGLE));

    TB_TEST_REQUIRE(tb_camera_look_at(&camera, eye, tb_vec3_add(eye, way)));
    if (capture)
    {
        tb_renderer_capture_next_frame(opened->renderer);
    }
    TB_TEST_REQUIRE(tb_renderer_begin_frame(opened->renderer, &camera, (tb_vec4){0, 0, 0, 1}));
    tb_renderer_set_object(opened->renderer, 1);
    tb_renderer_draw_mesh_material(opened->renderer, opened->plane,
                                   tb_mat4_scaling((tb_vec3){30, 1, 30}), opened->floor);
    for (int index = 0; index < POLES; index++)
    {
        const float across = (float)(index - POLES / 2);
        const tb_quat lean = tb_quat_from_axis_angle((tb_vec3){0, 0, 1}, 0.06f * across);
        tb_renderer_set_object(opened->renderer, 10u + (uint64_t)index);
        tb_renderer_draw_mesh_material(opened->renderer, opened->cube,
                                       tb_mat4_from_trs((tb_vec3){across * 0.8f, 1.2f, -1.5f}, lean,
                                                        (tb_vec3){0.018f, 2.6f, 0.018f}),
                                       opened->pole);
    }
    tb_renderer_set_object(opened->renderer, at.unnamed ? 0u : 2u);
    tb_renderer_draw_mesh_material(opened->renderer, opened->sphere,
                                   tb_mat4_translation((tb_vec3){at.ball, 1.0f, 0.8f}),
                                   opened->ball);
    TB_TEST_REQUIRE_UINT(tb_renderer_end_frame(opened->renderer), ==, TB_RHI_OK);
}

static float to_linear(uint8_t encoded)
{
    return powf((float)encoded / 255.0f, 2.2f);
}

/* The last frame captured, its green as light. */
static void keep_picture(const stage *opened, float *light, float share)
{
    uint32_t width = 0;
    uint32_t height = 0;
    const uint8_t *const pixels = tb_renderer_captured(opened->renderer, &width, &height);

    TB_TEST_REQUIRE(pixels != NULL);
    TB_TEST_REQUIRE_UINT(width, ==, GOLDEN_WIDTH);
    TB_TEST_REQUIRE_UINT(height, ==, GOLDEN_HEIGHT);
    for (size_t index = 0; index < (size_t)width * height; index++)
    {
        light[index] += to_linear(pixels[index * 4u + 1u]) * share;
    }
}

/* An instant with 64 samples a pixel and no history. */
static void draw_reference(stage *opened, instant at, float *light)
{
    const tb_renderer_quality quality = {
        .render_scale = 2.0f, .temporal_aa = false, .max_lights = 8, .reflections = true};
    const float share = 1.0f / (float)(REFERENCE_SIDE * REFERENCE_SIDE);

    tb_renderer_set_quality(opened->renderer, &quality);
    for (int index = 0; index < REFERENCE_SIDE * REFERENCE_SIDE; index++)
    {
        const float right = ((float)(index % REFERENCE_SIDE) + 0.5f) / REFERENCE_SIDE - 0.5f;
        const float down = ((float)(index / REFERENCE_SIDE) + 0.5f) / REFERENCE_SIDE - 0.5f;
        draw_instant(opened, at, right * 0.5f, down * 0.5f, true);
        keep_picture(opened, light, share);
    }
}

/* The error of a picture of what is shown, of 255, over a rectangle in shares
 * of the picture: the root of its mean square, as eyes see light. */
static double error_within(const float *picture, const float *reference, float left, float right)
{
    double sum = 0.0;
    size_t count = 0;

    for (uint32_t y = 0; y < GOLDEN_HEIGHT; y++)
    {
        for (uint32_t x = (uint32_t)(left * GOLDEN_WIDTH); x < (uint32_t)(right * GOLDEN_WIDTH);
             x++)
        {
            const size_t index = (size_t)y * GOLDEN_WIDTH + x;
            const double shown = pow((double)picture[index], 1.0 / 2.2);
            const double wanted = pow((double)reference[index], 1.0 / 2.2);
            sum += (shown - wanted) * (shown - wanted);
            count++;
        }
    }
    return 255.0 * sqrt(sum / (double)count);
}

/* What is measured of an upscaler at one render scale, each of 255. */
typedef struct marks
{
    double still;     /* from the reference, nothing moving */
    double shimmer;   /* from itself a frame later */
    double turning;   /* from the reference, as the camera turns */
    double uncovered; /* from the reference, where the ball has just been */
    double unnamed;   /* the same, of a ball that nothing says has moved */
    double dimmed;    /* from the reference, soon after the sun has dimmed */
} marks;

/* Light the scene by a sun of another intensity. */
static void shine(stage *opened, float intensity)
{
    opened->sun.intensity = intensity;
    TB_TEST_REQUIRE(tb_renderer_set_light(opened->renderer, opened->sun_id, &opened->sun));
}

/* Measure the engine's own upscaler at a render scale, or a vendor's in the
 * mode that draws at it. */
static marks measure(stage *opened, float render_scale, const char *upscaler, tb_upscaler_mode mode)
{
    const size_t size = (size_t)GOLDEN_WIDTH * GOLDEN_HEIGHT;
    tb_renderer_quality quality = TB_RENDERER_QUALITY_INIT;
    float *const pictures = tb_calloc(size * 10u, sizeof(float));
    const instant still = {0.0f, 2.0f, false};
    instant at = still;
    marks made = {0};

    quality.render_scale = render_scale;
    quality.upscaler = upscaler;
    quality.upscaler_mode = mode;
    quality.shadow_size = 0;
    tb_renderer_set_quality(opened->renderer, &quality);
    tb_renderer_camera_cut(opened->renderer);
    for (int frame = 0; frame <= SETTLED; frame++)
    {
        draw_instant(opened, still, 0, 0, frame >= SETTLED - 1);
        if (frame >= SETTLED - 1)
        {
            keep_picture(opened, &pictures[(frame == SETTLED ? 0u : 1u) * size], 1.0f);
        }
    }
    tb_renderer_camera_cut(opened->renderer);
    for (int frame = 0; frame <= SETTLED; frame++)
    {
        at = (instant){0.004f * (float)(frame - SETTLED), 2.0f, false};
        draw_instant(opened, at, 0, 0, frame == SETTLED);
    }
    keep_picture(opened, &pictures[2u * size], 1.0f);
    draw_reference(opened, at, &pictures[3u * size]);
    tb_renderer_set_quality(opened->renderer, &quality);
    tb_renderer_camera_cut(opened->renderer);
    for (int frame = 0; frame <= SETTLED; frame++)
    {
        at = (instant){0.0f, -2.5f + 0.07f * (float)(frame - SETTLED + 48), false};
        draw_instant(opened, at, 0, 0, frame == SETTLED);
    }
    keep_picture(opened, &pictures[4u * size], 1.0f);
    draw_reference(opened, at, &pictures[5u * size]);
    tb_renderer_set_quality(opened->renderer, &quality);
    tb_renderer_camera_cut(opened->renderer);
    for (int frame = 0; frame <= SETTLED; frame++)
    {
        at = (instant){0.0f, -2.5f + 0.07f * (float)(frame - SETTLED + 48), true};
        draw_instant(opened, at, 0, 0, frame == SETTLED);
    }
    keep_picture(opened, &pictures[6u * size], 1.0f);
    tb_renderer_camera_cut(opened->renderer);
    for (int frame = 0; frame <= SETTLED + SOON; frame++)
    {
        if (frame == SETTLED)
        {
            shine(opened, 0.4f);
        }
        draw_instant(opened, still, 0, 0, frame == SETTLED + SOON);
    }
    keep_picture(opened, &pictures[7u * size], 1.0f);
    draw_reference(opened, still, &pictures[8u * size]);
    shine(opened, 1.2f);

    made.shimmer = error_within(&pictures[0], &pictures[size], 0.0f, 1.0f);
    made.turning = error_within(&pictures[2u * size], &pictures[3u * size], 0.0f, 1.0f);
    made.uncovered = error_within(&pictures[4u * size], &pictures[5u * size], 0.38f, 0.55f);
    made.unnamed = error_within(&pictures[6u * size], &pictures[5u * size], 0.38f, 0.55f);
    made.dimmed = error_within(&pictures[7u * size], &pictures[8u * size], 0.0f, 1.0f);
    memset(&pictures[size], 0, size * sizeof(float));
    draw_reference(opened, still, &pictures[size]);
    made.still = error_within(&pictures[0], &pictures[size], 0.0f, 1.0f);
    tb_free(pictures);
    return made;
}

/* The most each mark may be at a render scale: a tenth or more above what the
 * upscaler does, as each driver filters textures its own way. */
typedef struct limits
{
    float scale;
    tb_upscaler_mode mode; /* the one of that scale */
    marks most;
} limits;

#define SCALES 3

/* Hold an upscaler to its limits; NULL for the engine's own. */
static void expect_near(stage *opened, const char *upscaler, const limits wanted[SCALES])
{
    for (size_t index = 0; index < SCALES; index++)
    {
        const marks *const most = &wanted[index].most;
        const marks made = measure(opened, wanted[index].scale, upscaler, wanted[index].mode);
        TB_TEST_CONTEXT("at a scale of %.2f", (double)wanted[index].scale);
        TB_TEST_EXPECT_FLOAT(made.still, <, most->still);
        TB_TEST_EXPECT_FLOAT(made.shimmer, <, most->shimmer);
        TB_TEST_EXPECT_FLOAT(made.turning, <, most->turning);
        TB_TEST_EXPECT_FLOAT(made.uncovered, <, most->uncovered);
        TB_TEST_EXPECT_FLOAT(made.unnamed, <, most->unnamed);
        TB_TEST_EXPECT_FLOAT(made.dimmed, <, most->dimmed);
    }
}

static void the_upscaler_comes_near_the_picture_case(void)
{
    static const limits wanted[SCALES] = {
        {1.0f, TB_UPSCALER_MODE_NATIVE, {5.5, 1.0, 8.2, 6.8, 7.0, 10.0}},
        {2.0f / 3.0f, TB_UPSCALER_MODE_QUALITY, {10.0, 0.9, 14.0, 13.2, 13.0, 15.5}},
        {0.5f, TB_UPSCALER_MODE_PERFORMANCE, {14.0, 2.4, 19.5, 17.5, 17.5, 19.5}},
    };
    stage opened = {0};

    open_stage(&opened);
    expect_near(&opened, NULL, wanted);
    close_stage(&opened);
}

TB_TEST(upscale_quality, the_upscaler_comes_near_the_picture_on_metal)
{
    tb_test_backend = TB_RHI_BACKEND_METAL;
    the_upscaler_comes_near_the_picture_case();
}

TB_TEST(upscale_quality, metalfx_comes_near_the_picture)
{
    static const limits wanted[SCALES] = {
        {1.0f, TB_UPSCALER_MODE_NATIVE, {4.5, 1.3, 8.2, 8.0, 7.8, 7.0}},
        {2.0f / 3.0f, TB_UPSCALER_MODE_QUALITY, {9.5, 1.2, 12.8, 13.8, 12.0, 11.5}},
        {0.5f, TB_UPSCALER_MODE_PERFORMANCE, {14.0, 1.0, 16.5, 17.5, 16.0, 15.5}},
    };
    const tb_upscaler *const metalfx = tb_upscaler_metalfx();
    tb_renderer_quality quality = TB_RENDERER_QUALITY_INIT;
    tb_renderer_upscaler_status status = {0};
    tb_upscaler_error why = {0};
    stage opened = {0};

    tb_test_backend = TB_RHI_BACKEND_METAL;
    open_stage(&opened);
    TB_TEST_REQUIRE(tb_renderer_add_upscaler(opened.renderer, metalfx));
    if (!tb_renderer_upscaler_available(opened.renderer, metalfx->name, &why))
    {
        close_stage(&opened);
        TB_TEST_SKIP("%s", why.message);
    }
    quality.upscaler = metalfx->name;
    quality.upscaler_mode = TB_UPSCALER_MODE_QUALITY;
    tb_renderer_set_quality(opened.renderer, &quality);
    draw_instant(&opened, (instant){0.0f, 2.0f, false}, 0, 0, false);
    tb_renderer_upscaler_status_of(opened.renderer, &status);
    TB_TEST_CONTEXT("%s", status.why_not.message);
    TB_TEST_REQUIRE(status.running == metalfx);
    expect_near(&opened, metalfx->name, wanted);
    close_stage(&opened);
}

TB_TEST(upscale_quality, the_upscaler_comes_near_the_picture_on_d3d12)
{
    tb_test_backend = TB_RHI_BACKEND_D3D12;
    the_upscaler_comes_near_the_picture_case();
}

TB_TEST(upscale_quality, the_upscaler_comes_near_the_picture_on_d3d11)
{
    tb_test_backend = TB_RHI_BACKEND_D3D11;
    the_upscaler_comes_near_the_picture_case();
}

TB_TEST(upscale_quality, the_upscaler_comes_near_the_picture_on_opengl)
{
    tb_test_backend = TB_RHI_BACKEND_OPENGL;
    the_upscaler_comes_near_the_picture_case();
}

/* The still scene once it has settled, at a quality. */
static void settle(stage *opened, const tb_renderer_quality *quality, float *light)
{
    const instant still = {0.0f, 2.0f, false};

    tb_renderer_set_quality(opened->renderer, quality);
    tb_renderer_camera_cut(opened->renderer);
    for (int frame = 0; frame <= SETTLED; frame++)
    {
        draw_instant(opened, still, 0, 0, frame == SETTLED);
    }
    keep_picture(opened, light, 1.0f);
}

/* The least and the most light of a picture. */
static void range_of(const float *picture, float *least, float *most)
{
    *least = 1.0f;
    *most = 0.0f;
    for (size_t index = 0; index < (size_t)GOLDEN_WIDTH * GOLDEN_HEIGHT; index++)
    {
        *least = fminf(*least, picture[index]);
        *most = fmaxf(*most, picture[index]);
    }
}

/* Sharpening brings an upscaled picture nearer to what it stands for, with
 * nothing darker or brighter than there was, and leaves alone a picture that
 * no temporal pass softened. */
static void sharpening_takes_back_what_upscaling_softened_case(void)
{
    const size_t size = (size_t)GOLDEN_WIDTH * GOLDEN_HEIGHT;
    const instant still = {0.0f, 2.0f, false};
    tb_renderer_quality quality = TB_RENDERER_QUALITY_INIT;
    float least[2] = {0};
    float most[2] = {0};
    stage opened = {0};

    open_stage(&opened); /* or the case is skipped, with nothing to free */
    float *const pictures = tb_calloc(size * 5u, sizeof(float));
    quality.shadow_size = 0;
    quality.render_scale = 2.0f / 3.0f;
    settle(&opened, &quality, &pictures[0]);
    quality.sharpening = 0.5f;
    settle(&opened, &quality, &pictures[size]);
    draw_reference(&opened, still, &pictures[2u * size]);
    TB_TEST_EXPECT_FLOAT(error_within(&pictures[size], &pictures[2u * size], 0.0f, 1.0f), <,
                         error_within(&pictures[0], &pictures[2u * size], 0.0f, 1.0f) * 0.97);
    range_of(&pictures[0], &least[0], &most[0]);
    range_of(&pictures[size], &least[1], &most[1]);
    TB_TEST_EXPECT_FLOAT(least[1], >=, least[0] - 0.01f);
    TB_TEST_EXPECT_FLOAT(most[1], <=, most[0] + 0.01f);

    quality.temporal_aa = false;
    quality.sharpening = 0.0f;
    settle(&opened, &quality, &pictures[3u * size]);
    quality.sharpening = 1.0f;
    settle(&opened, &quality, &pictures[4u * size]);
    TB_TEST_EXPECT_FLOAT(error_within(&pictures[3u * size], &pictures[4u * size], 0.0f, 1.0f), ==,
                         0.0);
    close_stage(&opened);
    tb_free(pictures);
}

TB_TEST(upscale_quality, sharpening_takes_back_what_upscaling_softened_on_metal)
{
    tb_test_backend = TB_RHI_BACKEND_METAL;
    sharpening_takes_back_what_upscaling_softened_case();
}

TB_TEST(upscale_quality, sharpening_takes_back_what_upscaling_softened_on_d3d12)
{
    tb_test_backend = TB_RHI_BACKEND_D3D12;
    sharpening_takes_back_what_upscaling_softened_case();
}

TB_TEST(upscale_quality, sharpening_takes_back_what_upscaling_softened_on_d3d11)
{
    tb_test_backend = TB_RHI_BACKEND_D3D11;
    sharpening_takes_back_what_upscaling_softened_case();
}

TB_TEST(upscale_quality, sharpening_takes_back_what_upscaling_softened_on_opengl)
{
    tb_test_backend = TB_RHI_BACKEND_OPENGL;
    sharpening_takes_back_what_upscaling_softened_case();
}
