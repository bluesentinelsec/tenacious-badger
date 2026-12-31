#include "ray_effects.h"

#include "badger/fmt.h"
#include "badger/light.h"
#include "badger/log.h"
#include "badger/material.h"
#include "badger/skinning.h"
#include "badger/vfs.h"
#include "badger/window.h"
#include "engine_test.h"

#include "badger/test.h"
#include "golden.h"

/* Frames drawn before one is looked at, for the denoisers to settle. */
#define FRAMES 12

typedef struct screen
{
    tb_window_system *system;
    tb_window *window;
    tb_renderer *renderer;
    tb_mesh *quad;
    tb_material *matte;
    tb_material *mirror;
    tb_log *log;
    bool drawing;      /* the renderer is open */
    char warning[256]; /* the first heard while it was opened; empty for none */
} screen;

/* What stands in front of the quad looked at. */
typedef struct things
{
    const tb_material *material;    /* of the quad */
    const tb_material *blocker;     /* between it and the light; NULL for none */
    const tb_skinned_mesh *skinned; /* or this, bent in its place */
    float aside;                    /* how far its joint takes it from there */
    bool red;                       /* a great red thing behind the camera */
    bool corner;                    /* a mirror there, and the red thing in it */
} things;

/* What validation warns of fails the case. A warning while the renderer opens is kept
 * until it has: a system without the backend warns of that, and the case is skipped. */
static bool hear(void *context, const tb_log_record *record, const char *text, size_t text_length)
{
    (void)text;
    (void)text_length;
    screen *const heard = (screen *)context;

    if (record->level < TB_LOG_WARNING)
    {
        return true;
    }
    if (heard->drawing)
    {
        TB_TEST_FAIL("validation: %.*s", (int)record->length, record->message);
    }
    else if (heard->warning[0] == '\0')
    {
        (void)tb_fmt_buffer(heard->warning, sizeof(heard->warning), "%.*s", (int)record->length,
                            record->message);
    }
    return true;
}

/* WARP, where Windows' own APIs have it, and else the GPU. */
static tb_rhi_device_options device_options(tb_rhi_backend backend)
{
    return TB_LITERAL(tb_rhi_device_options){.backend = backend,
                                             .adapter = backend == TB_RHI_BACKEND_D3D12 ||
                                                                backend == TB_RHI_BACKEND_D3D11
                                                            ? TB_RHI_ADAPTER_SOFTWARE
                                                            : TB_RHI_ADAPTER_HIGH_PERFORMANCE,
                                             .validation = true};
}

static void open_screen(screen *opened, tb_rhi_backend backend)
{
    static const tb_mesh_vertex vertices[4] = {{{-1, 1, 0}, {0, 0, 1}, {0, 0}},
                                               {{1, 1, 0}, {0, 0, 1}, {1, 0}},
                                               {{-1, -1, 0}, {0, 0, 1}, {0, 1}},
                                               {{1, -1, 0}, {0, 0, 1}, {1, 1}}};
    static const uint32_t indices[6] = {0, 2, 1, 1, 2, 3};
    tb_material_desc desc = TB_MATERIAL_DESC_INIT;
    tb_renderer_options options = {0};
    tb_rhi_error error = TB_RHI_ERROR_INIT;

    *opened = TB_LITERAL(screen){0};
    if (tb_window_system_open(NULL, &opened->system, NULL) != TB_WINDOW_OK)
    {
        TB_TEST_SKIP("no windowing here");
    }
    opened->window = golden_window(opened->system, "rays");
    opened->log = tb_engine_test_log("test.rays", hear, opened);
    options.window = opened->window;
    options.log = opened->log;
    options.device = device_options(backend);
    options.profile = TB_RENDERER_PROFILE_FULL;
    if (tb_renderer_create(&options, &opened->renderer, &error) != TB_RHI_OK)
    {
        (void)tb_log_shutdown();
        tb_window_destroy(opened->window);
        tb_window_system_close(opened->system);
        TB_TEST_SKIP("no renderer: %s", error.message);
    }
    opened->drawing = true;
    if (opened->warning[0] != '\0')
    {
        TB_TEST_FAIL("validation: %s", opened->warning);
    }
    opened->quad = tb_mesh_create(opened->renderer, vertices, 4, indices, 6);
    opened->matte = tb_material_create(opened->renderer, &desc);
    desc.roughness = 0.0f;
    desc.metallic = 1.0f;
    opened->mirror = tb_material_create(opened->renderer, &desc);
    tb_renderer_set_ambient(opened->renderer, TB_LITERAL(tb_vec3){0, 0, 0},
                            TB_LITERAL(tb_vec3){0, 0, 0});
}

static void close_screen(screen *opened)
{
    tb_material_destroy(opened->renderer, opened->mirror);
    tb_material_destroy(opened->renderer, opened->matte);
    tb_mesh_destroy(opened->renderer, opened->quad);
    tb_renderer_destroy(opened->renderer);
    (void)tb_log_shutdown();
    tb_window_destroy(opened->window);
    tb_window_system_close(opened->system);
}

/* Open one whose device traces rays, or skip the case. */
static void open_traced(screen *opened, tb_rhi_backend backend)
{
    tb_renderer_capabilities capabilities = TB_ZERO;

    open_screen(opened, backend);
    tb_renderer_capabilities_of(opened->renderer, &capabilities);
    if (!capabilities.ray_tracing)
    {
        close_screen(opened);
        TB_TEST_SKIP("no rays here: %s", capabilities.ray_tracing_reason);
    }
}

/* The quality of these cases: no shadow map, and the effects asked for. */
static void ask(screen *opened, bool shadows, bool reflections, bool bounce)
{
    tb_renderer_set_quality(opened->renderer,
                            TB_TEMPORARY(tb_renderer_quality, .render_scale = 1.0f,
                                         .max_lights = 16, .reflections = true,
                                         .shadow_distance = 100.0f, .ray_shadows = shadows,
                                         .ray_reflections = reflections, .ray_bounce = bounce));
}

/* Have two pixels a side share a ray of soft light, or not. */
static void share(screen *opened, uint32_t spacing)
{
    tb_renderer_quality quality = {0};

    tb_renderer_quality_of(opened->renderer, &quality);
    quality.ray_spacing = spacing;
    tb_renderer_set_quality(opened->renderer, &quality);
}

static bool draw(screen *opened, const things *scene)
{
    tb_camera camera = tb_camera_perspective(0.8f);
    const tb_mat4 joint = tb_mat4_translation(TB_LITERAL(tb_vec3){scene->aside, 0.0f, 0.0f});
    const tb_mat4 between =
        tb_mat4_from_trs(TB_LITERAL(tb_vec3){1.0f, 0.0f, 1.0f}, tb_quat_identity(),
                         TB_LITERAL(tb_vec3){0.5f, 0.5f, 0.5f});

    camera.position = TB_LITERAL(tb_vec3){0.0f, 0.0f, 5.0f};
    if (!tb_renderer_begin_frame(opened->renderer, &camera, TB_LITERAL(tb_vec4){0, 0, 0, 1}))
    {
        return false;
    }
    tb_renderer_draw_mesh_material(opened->renderer, opened->quad, tb_mat4_identity(),
                                   scene->material);
    if (scene->blocker != NULL)
    {
        tb_renderer_draw_mesh_material(opened->renderer, opened->quad, between, scene->blocker);
    }
    if (scene->skinned != NULL)
    {
        tb_renderer_draw_skinned(opened->renderer,
                                 TB_TEMPORARY(tb_skinned_draw, .mesh = scene->skinned,
                                              .transform = between, .joints = &joint,
                                              .joint_count = 1, .color = {1, 1, 1, 1}));
    }
    if (scene->red)
    {
        tb_renderer_draw_mesh_shaded(opened->renderer, opened->quad,
                                     tb_mat4_from_trs(TB_LITERAL(tb_vec3){0.0f, 0.0f, 20.0f},
                                                      tb_quat_identity(),
                                                      TB_LITERAL(tb_vec3){100.0f, 100.0f, 1.0f}),
                                     TB_LITERAL(tb_vec4){1, 0, 0, 1}, TB_MESH_FLAT);
    }
    if (scene->corner)
    {
        const tb_quat half_right =
            tb_quat_from_axis_angle(TB_LITERAL(tb_vec3){0, 1, 0}, TB_PI / 4.0f);
        const tb_quat right = tb_quat_from_axis_angle(TB_LITERAL(tb_vec3){0, 1, 0}, TB_PI / 2.0f);
        tb_renderer_draw_mesh_material(opened->renderer, opened->quad,
                                       tb_mat4_from_trs(TB_LITERAL(tb_vec3){0, 0, 10}, half_right,
                                                        TB_LITERAL(tb_vec3){4, 4, 1}),
                                       opened->mirror);
        for (int side = -1; side <= 1; side += 2)
        {
            tb_renderer_draw_mesh_shaded(
                opened->renderer, opened->quad,
                tb_mat4_from_trs(TB_LITERAL(tb_vec3){20.0f * (float)side, 0, 10}, right,
                                 TB_LITERAL(tb_vec3){8, 8, 1}),
                TB_LITERAL(tb_vec4){1, 0, 0, 1}, TB_MESH_FLAT);
        }
    }
    return tb_renderer_end_frame(opened->renderer) == TB_RHI_OK;
}

/* The middle pixel once the denoisers settled, as 0xRRGGBB. */
static uint32_t middle(screen *opened, const things *scene)
{
    const uint8_t *pixels = NULL;
    const uint8_t *bgra = NULL;
    uint32_t width = 0;
    uint32_t height = 0;

    for (int frame = 0; frame < FRAMES; frame++)
    {
        if (frame == FRAMES - 1)
        {
            tb_renderer_capture_next_frame(opened->renderer);
        }
        TB_TEST_REQUIRE(draw(opened, scene));
    }
    pixels = tb_renderer_captured(opened->renderer, &width, &height);
    TB_TEST_REQUIRE(pixels != NULL);
    bgra = &pixels[((size_t)(height / 2u) * width + width / 2u) * 4u];
    return (uint32_t)bgra[2] << 16 | (uint32_t)bgra[1] << 8 | (uint32_t)bgra[0];
}

static uint32_t red_of(uint32_t color)
{
    return color >> 16;
}

static uint32_t green_of(uint32_t color)
{
    return (color >> 8) & 0xFFu;
}

/* A sun from the camera's right, whose way to the middle of the quad the
 * blocker is in. */
static void add_sun(screen *opened)
{
    tb_light light = TB_LIGHT_INIT;

    light.kind = TB_LIGHT_DIRECTIONAL;
    light.direction = TB_LITERAL(tb_vec3){-1, 0, -1};
    TB_TEST_REQUIRE(tb_renderer_add_light(opened->renderer, &light).id != 0);
}

/* The sun's shadow falls only where it is traced and something is there. */
void ray_effects_trace_the_suns_shadow(tb_rhi_backend backend)
{
    screen opened = {0};
    things scene = {0};

    open_traced(&opened, backend);
    add_sun(&opened);
    scene.material = opened.matte;
    scene.blocker = opened.matte;
    ask(&opened, false, false, false);
    TB_TEST_EXPECT_UINT(green_of(middle(&opened, &scene)), >, 150);
    ask(&opened, true, false, false);
    TB_TEST_EXPECT_UINT(green_of(middle(&opened, &scene)), <, 8);
    scene.blocker = NULL;
    TB_TEST_EXPECT_UINT(green_of(middle(&opened, &scene)), >, 150);
    close_screen(&opened);
}

/* Lights other than the sun cast shadows too, unless told not to. */
void ray_effects_trace_the_shadows_of_lamps(tb_rhi_backend backend)
{
    screen opened = {0};
    things scene = {0};
    tb_light light = TB_LIGHT_INIT;
    tb_light_id id = {0};

    open_traced(&opened, backend);
    light.position = TB_LITERAL(tb_vec3){2, 0, 2};
    light.intensity = 10.0f;
    id = tb_renderer_add_light(opened.renderer, &light);
    TB_TEST_REQUIRE(id.id != 0);
    scene.material = opened.matte;
    scene.blocker = opened.matte;
    ask(&opened, true, false, false);
    TB_TEST_EXPECT_UINT(green_of(middle(&opened, &scene)), <, 8);
    light.casts_shadow = false;
    tb_renderer_set_light(opened.renderer, id, &light);
    TB_TEST_EXPECT_UINT(green_of(middle(&opened, &scene)), >, 150);
    close_screen(&opened);
}

/* Lights past the four that have a ray each cast shadows too, in their own
 * colors: of two of them, what is behind the blocker is dark, and the other
 * still lights the wall as if it were alone. */
void ray_effects_trace_the_shadows_of_more_lamps_than_have_a_ray_each(tb_rhi_backend backend)
{
    screen opened = {0};
    things scene = {0};
    tb_light light = TB_LIGHT_INIT;
    uint32_t alone = 0;
    uint32_t both = 0;

    open_traced(&opened, backend);
    light.position = TB_LITERAL(tb_vec3){0, 50, 50};
    light.intensity = 0.0f;
    for (int first = 0; first < 4; first++)
    {
        TB_TEST_REQUIRE(tb_renderer_add_light(opened.renderer, &light).id != 0);
    }
    light.position = TB_LITERAL(tb_vec3){-2, 0, 2};
    light.color = TB_LITERAL(tb_vec3){0, 1, 0};
    light.intensity = 5.0f;
    TB_TEST_REQUIRE(tb_renderer_add_light(opened.renderer, &light).id != 0);
    scene.material = opened.matte;
    ask(&opened, true, false, false);
    alone = green_of(middle(&opened, &scene));
    TB_TEST_EXPECT_UINT(alone, >, 100);
    light.position = TB_LITERAL(tb_vec3){2, 0, 2};
    light.color = TB_LITERAL(tb_vec3){1, 0, 0};
    TB_TEST_REQUIRE(tb_renderer_add_light(opened.renderer, &light).id != 0);
    TB_TEST_EXPECT_UINT(red_of(middle(&opened, &scene)), >, 100);
    scene.blocker = opened.matte;
    both = middle(&opened, &scene);
    TB_TEST_EXPECT_UINT(red_of(both), <, 60);
    TB_TEST_EXPECT_UINT(green_of(both) + 12u, >=, alone);
    TB_TEST_EXPECT_UINT(green_of(both), <=, alone + 12u);
    close_screen(&opened);
}

/* A surface that its alpha cuts out blocks nothing, and one that a skeleton
 * bends blocks as another does, wherever it is bent to. */
void ray_effects_meet_cut_out_and_skinned_surfaces(tb_rhi_backend backend)
{
    static const tb_skinned_vertex vertices[4] = {
        {{-1, 1, 0}, {0, 0, 1}, {0, 0}, {0}, {1, 0, 0, 0}},
        {{1, 1, 0}, {0, 0, 1}, {1, 0}, {0}, {1, 0, 0, 0}},
        {{-1, -1, 0}, {0, 0, 1}, {0, 1}, {0}, {1, 0, 0, 0}},
        {{1, -1, 0}, {0, 0, 1}, {1, 1}, {0}, {1, 0, 0, 0}}};
    static const uint32_t indices[6] = {0, 2, 1, 1, 2, 3};
    tb_material_desc desc = TB_MATERIAL_DESC_INIT;
    screen opened = {0};
    things scene = {0};
    tb_material *absent = NULL;
    tb_skinned_mesh *skinned = NULL;

    open_traced(&opened, backend);
    add_sun(&opened);
    ask(&opened, true, false, false);
    desc.alpha_cutoff = 0.5f;
    desc.base_color_factor.w = 0.25f;
    absent = tb_material_create(opened.renderer, &desc);
    skinned = tb_skinned_mesh_create(opened.renderer, vertices, 4, indices, 6);
    scene.material = opened.matte;
    scene.blocker = absent;
    TB_TEST_EXPECT_UINT(green_of(middle(&opened, &scene)), >, 150);
    scene.blocker = NULL;
    scene.skinned = skinned;
    TB_TEST_EXPECT_UINT(green_of(middle(&opened, &scene)), <, 8);
    /* Rays meet it where its joint has taken it, and not where it was built. */
    scene.aside = 40.0f;
    TB_TEST_EXPECT_UINT(green_of(middle(&opened, &scene)), >, 150);
    scene.aside = 0.0f;
    TB_TEST_EXPECT_UINT(green_of(middle(&opened, &scene)), <, 8);
    tb_skinned_mesh_destroy(opened.renderer, skinned);
    tb_material_destroy(opened.renderer, absent);
    close_screen(&opened);
}

/* A mirror shows what is behind the camera, and a matte surface is lit by
 * it, each only by its own effect. */
void ray_effects_reflect_and_bounce_what_the_camera_does_not_see(tb_rhi_backend backend)
{
    screen opened = {0};
    things scene = {.red = true};
    uint32_t color = 0;

    open_traced(&opened, backend);
    /* Nothing lights the scene but the red thing itself. */
    {
        tb_light light = TB_LIGHT_INIT;
        light.position = TB_LITERAL(tb_vec3){0, 0, -500};
        light.range = 1.0f;
        TB_TEST_REQUIRE(tb_renderer_add_light(opened.renderer, &light).id != 0);
    }
    scene.material = opened.mirror;
    ask(&opened, true, false, true);
    TB_TEST_EXPECT_UINT(red_of(middle(&opened, &scene)), <, 8);
    ask(&opened, false, true, false);
    color = middle(&opened, &scene);
    TB_TEST_EXPECT_UINT(red_of(color), >, 150);
    TB_TEST_EXPECT_UINT(green_of(color), <, 40);

    scene.material = opened.matte;
    TB_TEST_EXPECT_UINT(red_of(middle(&opened, &scene)), <, 8);
    ask(&opened, false, false, true);
    color = middle(&opened, &scene);
    TB_TEST_EXPECT_UINT(red_of(color), >, 150);
    TB_TEST_EXPECT_UINT(green_of(color), <, 40);
    close_screen(&opened);
}

/* Pixels that share a ray are lit as those with one each: by what the light bounces
 * from, by the lamps that share a ray and by none behind what is in their way; and
 * the change from one to the other starts neither from nothing. */
void ray_effects_share_rays_of_soft_light(tb_rhi_backend backend)
{
    screen opened = {0};
    things scene = {.red = true};
    tb_light light = TB_LIGHT_INIT;
    uint32_t alone = 0;
    uint32_t shared = 0;

    open_traced(&opened, backend);
    /* Four lamps that light nothing, so that a fifth shares its ray. */
    light.position = TB_LITERAL(tb_vec3){0, 50, 50};
    light.intensity = 0.0f;
    for (int first = 0; first < 4; first++)
    {
        TB_TEST_REQUIRE(tb_renderer_add_light(opened.renderer, &light).id != 0);
    }
    scene.material = opened.matte;
    ask(&opened, false, false, true);
    alone = red_of(middle(&opened, &scene));
    TB_TEST_EXPECT_UINT(alone, >, 150);
    share(&opened, 2);
    shared = red_of(middle(&opened, &scene));
    TB_TEST_EXPECT_UINT(shared + 8u, >=, alone);
    TB_TEST_EXPECT_UINT(shared, <=, alone + 8u);

    scene.red = false;
    light.position = TB_LITERAL(tb_vec3){2, 0, 2};
    light.intensity = 10.0f;
    TB_TEST_REQUIRE(tb_renderer_add_light(opened.renderer, &light).id != 0);
    ask(&opened, true, false, false);
    share(&opened, 2);
    TB_TEST_EXPECT_UINT(green_of(middle(&opened, &scene)), >, 150);
    scene.blocker = opened.matte;
    TB_TEST_EXPECT_UINT(green_of(middle(&opened, &scene)), <, 8);
    share(&opened, 1);
    TB_TEST_EXPECT_UINT(green_of(middle(&opened, &scene)), <, 8);
    close_screen(&opened);
}

/* What is seen through has rays of its own: it reflects what is behind the
 * camera and is shadowed by what is in the light's way, each only where that is
 * asked for. */
void ray_effects_reflect_and_shadow_what_is_seen_through(tb_rhi_backend backend)
{
    tb_material_desc desc = TB_MATERIAL_DESC_INIT;
    screen opened = {0};
    things scene = {.red = true};
    tb_material *shiny = NULL;
    tb_material *cloth = NULL;
    uint32_t color = 0;

    open_traced(&opened, backend);
    desc.blended = true;
    cloth = tb_material_create(opened.renderer, &desc);
    desc.roughness = 0.0f;
    desc.metallic = 1.0f;
    shiny = tb_material_create(opened.renderer, &desc);
    add_sun(&opened);
    scene.material = shiny;
    ask(&opened, true, false, false);
    TB_TEST_EXPECT_UINT(red_of(middle(&opened, &scene)), <, 8);
    ask(&opened, false, true, false);
    color = middle(&opened, &scene);
    TB_TEST_EXPECT_UINT(red_of(color), >, 150);
    TB_TEST_EXPECT_UINT(green_of(color), <, 40);

    scene = TB_LITERAL(things){.material = cloth, .blocker = opened.matte};
    TB_TEST_EXPECT_UINT(green_of(middle(&opened, &scene)), >, 150);
    ask(&opened, true, false, false);
    TB_TEST_EXPECT_UINT(green_of(middle(&opened, &scene)), <, 8);
    scene.blocker = NULL;
    TB_TEST_EXPECT_UINT(green_of(middle(&opened, &scene)), >, 150);
    tb_material_destroy(opened.renderer, shiny);
    tb_material_destroy(opened.renderer, cloth);
    close_screen(&opened);
}

/* A mirror, turned to look at another behind the camera, shows the red thing
 * that one sees only where light is followed from surface to surface; and a
 * matte surface is lit by way of the mirror. */
void ray_effects_follow_paths_from_mirror_to_mirror(tb_rhi_backend backend)
{
    screen opened = {0};
    things scene = {.red = false, .corner = true};
    tb_light light = TB_LIGHT_INIT;
    tb_renderer_quality quality = {0};
    uint32_t color = 0;

    open_traced(&opened, backend);
    light.position = TB_LITERAL(tb_vec3){0, 0, -500};
    light.range = 1.0f;
    TB_TEST_REQUIRE(tb_renderer_add_light(opened.renderer, &light).id != 0);
    scene.material = opened.mirror;
    ask(&opened, false, true, true);
    TB_TEST_EXPECT_UINT(red_of(middle(&opened, &scene)), <, 8);
    tb_renderer_quality_of(opened.renderer, &quality);
    quality.path_tracing = true;
    tb_renderer_set_quality(opened.renderer, &quality);
    color = middle(&opened, &scene);
    TB_TEST_EXPECT_UINT(red_of(color), >, 150);
    TB_TEST_EXPECT_UINT(green_of(color), <, 40);
    scene.material = opened.matte;
    TB_TEST_EXPECT_UINT(red_of(middle(&opened, &scene)), >, 20);
    close_screen(&opened);
}

static void switch_to(screen *opened, tb_rhi_backend backend)
{
    const tb_rhi_device_options options = device_options(backend);
    tb_vfs *const vfs = tb_vfs_create(NULL);
    tb_rhi_error error = TB_RHI_ERROR_INIT;
    tb_rhi_result result = TB_RHI_OK;

    TB_TEST_REQUIRE_UINT(tb_vfs_mount_directory(vfs, "", 0, TB_TEST_SHADER_DIRECTORY, 0), ==,
                         TB_VFS_OK);
    result = tb_renderer_switch_device(opened->renderer, &options, vfs, &error);
    TB_TEST_CONTEXT("%s", error.message);
    TB_TEST_REQUIRE_UINT(result, ==, TB_RHI_OK);
    tb_vfs_destroy(vfs);
}

/* A backend of the platform's that traces no rays. */
static tb_rhi_backend without_rays(void)
{
    return tb_rhi_backend_implemented(TB_RHI_BACKEND_D3D11) ? TB_RHI_BACKEND_D3D11
                                                            : TB_RHI_BACKEND_OPENGL;
}

/* Shadows go on through another size, frames without rays, frames without
 * anything drawn, and a switch to a backend with no rays and back. */
void ray_effects_outlive_a_resize_and_a_switch(tb_rhi_backend backend)
{
    screen opened = {0};
    things scene = {0};
    tb_renderer_quality quality = {0};
    const tb_camera camera = tb_camera_perspective(0.8f);

    open_traced(&opened, backend);
    add_sun(&opened);
    scene.material = opened.matte;
    scene.blocker = opened.matte;
    ask(&opened, true, true, true);
    TB_TEST_EXPECT_UINT(green_of(middle(&opened, &scene)), <, 40);
    tb_renderer_quality_of(opened.renderer, &quality);
    TB_TEST_EXPECT(quality.ray_shadows && quality.ray_reflections && quality.ray_bounce);
    quality.render_scale = 0.5f;
    tb_renderer_set_quality(opened.renderer, &quality);
    TB_TEST_EXPECT_UINT(green_of(middle(&opened, &scene)), <, 40);
    TB_TEST_REQUIRE(
        tb_renderer_begin_frame(opened.renderer, &camera, TB_LITERAL(tb_vec4){0, 0, 0, 1}));
    TB_TEST_REQUIRE_UINT(tb_renderer_end_frame(opened.renderer), ==, TB_RHI_OK);
    ask(&opened, false, false, false);
    TB_TEST_EXPECT_UINT(green_of(middle(&opened, &scene)), >, 150);
    ask(&opened, true, false, false);
    TB_TEST_EXPECT_UINT(green_of(middle(&opened, &scene)), <, 8);
    switch_to(&opened, without_rays());
    TB_TEST_EXPECT_UINT(green_of(middle(&opened, &scene)), >, 150);
    switch_to(&opened, backend);
    TB_TEST_EXPECT_UINT(green_of(middle(&opened, &scene)), <, 8);
    close_screen(&opened);
}

/* A device that traces none says so, and draws the raster mode whatever is
 * asked. */
void ray_effects_are_refused_where_the_backend_has_none(void)
{
    screen opened = {0};
    things scene = {0};
    tb_renderer_capabilities capabilities = TB_ZERO;
    tb_renderer_quality quality = {0};

    open_screen(&opened, without_rays());
    add_sun(&opened);
    tb_renderer_capabilities_of(opened.renderer, &capabilities);
    TB_TEST_EXPECT(!capabilities.ray_tracing);
    TB_TEST_EXPECT(capabilities.ray_tracing_reason[0] != '\0');
    ask(&opened, true, true, true);
    tb_renderer_quality_of(opened.renderer, &quality);
    TB_TEST_EXPECT(!quality.ray_shadows && !quality.ray_reflections && !quality.ray_bounce);
    scene.material = opened.matte;
    scene.blocker = opened.matte;
    TB_TEST_EXPECT_UINT(green_of(middle(&opened, &scene)), >, 150);
    close_screen(&opened);
}
