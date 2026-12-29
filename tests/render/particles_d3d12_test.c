/* Particles as they are seen, on every backend there is and the software renderer: they
 * cover what is behind them or add to it, the farthest first; they fade where they meet a
 * surface; fog lies before them; their picture's frames play; what flies is drawn out; and
 * lamps light them, but where something is in the way. */
#include "badger/fog.h"
#include "badger/light.h"
#include "badger/material.h"
#include "badger/particles.h"
#include "badger/renderer.h"
#include "badger/window.h"
#include "engine_test.h"

#include "golden.h"
#include "tb_test.h"

#include <math.h>

/* The view's height, in meters, and how far the camera is from the middle of it. */
#define VIEW 4.0f
#define AWAY 5.0f
/* What a level may be off by, of 255: a rounding, and as much of a blend. */
#define NEAR 3

static tb_rhi_backend tb_test_backend = TB_RHI_BACKEND_D3D12;

typedef struct screen
{
    tb_window_system *system;
    tb_window *window;
    tb_renderer *renderer;
    tb_mesh *quad;
    tb_material *black;
    tb_log *log;
} screen;

/* What validation warns of fails the case. */
static bool hear(void *context, const tb_log_record *record, const char *text, size_t text_length)
{
    (void)text;
    (void)text_length;
    (void)context;
    if (record->level >= TB_LOG_WARNING)
    {
        TB_TEST_FAIL("validation: %.*s", (int)record->length, record->message);
    }
    return true;
}

static void close_screen(screen *opened)
{
    tb_material_destroy(opened->renderer, opened->black);
    tb_mesh_destroy(opened->renderer, opened->quad);
    tb_renderer_destroy(opened->renderer);
    (void)tb_log_shutdown();
    tb_window_destroy(opened->window);
    tb_window_system_close(opened->system);
}

static void open_screen(screen *opened)
{
    static const tb_mesh_vertex vertices[4] = {{{-1, 1, 0}, {0, 0, 1}, {0, 0}},
                                               {{1, 1, 0}, {0, 0, 1}, {1, 0}},
                                               {{-1, -1, 0}, {0, 0, 1}, {0, 1}},
                                               {{1, -1, 0}, {0, 0, 1}, {1, 1}}};
    static const uint32_t indices[6] = {0, 2, 1, 1, 2, 3};
    tb_rhi_error error = TB_RHI_ERROR_INIT;
    tb_renderer_options options = {.profile = TB_RENDERER_PROFILE_FULL};
    tb_material_desc desc = TB_MATERIAL_DESC_INIT;

    *opened = (screen){0};
    if (tb_window_system_open(NULL, &opened->system, NULL) != TB_WINDOW_OK)
    {
        TB_TEST_SKIP("no windowing here");
    }
    opened->window = golden_window(opened->system, "particles");
    opened->log = tb_engine_test_log("test.particles", hear, NULL);
    options.window = opened->window;
    options.log = opened->log;
    options.device =
        (tb_rhi_device_options){.backend = tb_test_backend,
                                .adapter = tb_test_backend == TB_RHI_BACKEND_D3D12 ||
                                                   tb_test_backend == TB_RHI_BACKEND_D3D11
                                               ? TB_RHI_ADAPTER_SOFTWARE
                                               : TB_RHI_ADAPTER_HIGH_PERFORMANCE,
                                .validation = true};
    if (tb_renderer_create(&options, &opened->renderer, &error) != TB_RHI_OK)
    {
        (void)tb_log_shutdown();
        tb_window_destroy(opened->window);
        tb_window_system_close(opened->system);
        TB_TEST_SKIP("no renderer: %s", error.message);
    }
    opened->quad = tb_mesh_create(opened->renderer, vertices, 4, indices, 6);
    desc.double_sided = true;
    desc.base_color_factor = (tb_vec4){0, 0, 0, 1};
    desc.roughness = 1.0f;
    opened->black = tb_material_create(opened->renderer, &desc);
    tb_renderer_set_ambient(opened->renderer, (tb_vec3){0}, (tb_vec3){0});
    tb_renderer_set_quality(opened->renderer, &(tb_renderer_quality){.render_scale = 1.0f,
                                                                     .max_lights = 16,
                                                                     .light_shadows = 4,
                                                                     .light_shadow_size = 1024});
}

static void expect_level(int found, int wanted, int off_by)
{
    TB_TEST_EXPECT_INT(found, >=, wanted - off_by);
    TB_TEST_EXPECT_INT(found, <=, wanted + off_by);
}

static const uint8_t *finish(screen *opened)
{
    const uint8_t *pixels = NULL;
    uint32_t width = 0;
    uint32_t height = 0;

    TB_TEST_REQUIRE_UINT(tb_renderer_end_frame(opened->renderer), ==, TB_RHI_OK);
    pixels = tb_renderer_captured(opened->renderer, &width, &height);
    TB_TEST_REQUIRE(pixels != NULL);
    return pixels;
}

/* A wall that glows, behind the middle of the view by so much; and what is before it. */
typedef struct picture
{
    float wall;
    float behind;
    tb_particle_look look;
    const tb_particle *particles;
    size_t count;
    bool plank; /* between the lamp and the middle */
} picture;

static const uint8_t *draw(screen *opened, const tb_camera *camera, const picture *seen)
{
    tb_material_desc desc = TB_MATERIAL_DESC_INIT;
    tb_material *material = NULL;
    const uint8_t *pixels = NULL;

    desc.base_color_factor = (tb_vec4){0, 0, 0, 1};
    desc.roughness = 1.0f;
    desc.emissive_factor = (tb_vec3){seen->wall, seen->wall, seen->wall};
    material = tb_material_create(opened->renderer, &desc);
    tb_renderer_capture_next_frame(opened->renderer);
    TB_TEST_REQUIRE(tb_renderer_begin_frame(opened->renderer, camera, (tb_vec4){0, 0, 0, 1}));
    tb_renderer_draw_mesh_material(opened->renderer, opened->quad,
                                   tb_mat4_mul(tb_mat4_translation((tb_vec3){0, 0, -seen->behind}),
                                               tb_mat4_scaling((tb_vec3){40.0f, 40.0f, 1.0f})),
                                   material);
    if (seen->plank)
    {
        tb_renderer_draw_mesh_material(opened->renderer, opened->quad,
                                       tb_mat4_mul(tb_mat4_translation((tb_vec3){-1.4f, 0, 0}),
                                                   tb_mat4_rotation(tb_quat_from_axis_angle(
                                                       (tb_vec3){0, 1, 0}, TB_PI * 0.5f))),
                                       opened->black);
    }
    tb_renderer_draw_particles(opened->renderer, &seen->look, seen->particles, seen->count);
    pixels = finish(opened);
    tb_material_destroy(opened->renderer, material);
    return pixels;
}

/* The green, or another channel, at a place of the plane through the middle. */
static int channel_at(const uint8_t *pixels, float x, float y, size_t channel)
{
    const float scale = (float)GOLDEN_HEIGHT / VIEW;
    const size_t across = (size_t)((float)GOLDEN_WIDTH * 0.5f + x * scale);
    const size_t down = (size_t)((float)GOLDEN_HEIGHT * 0.5f - y * scale);

    return pixels[(down * GOLDEN_WIDTH + across) * 4u + channel];
}

static int green_at(const uint8_t *pixels, float x, float y)
{
    return channel_at(pixels, x, y, 1u);
}

/* What a wall that glows by this looks like. */
static int plain(screen *opened, const tb_camera *camera, float glow)
{
    const picture alone = {.wall = glow, .behind = 2.0f, .look = TB_PARTICLE_LOOK_INIT};

    return green_at(draw(opened, camera, &alone), 0.0f, 0.0f);
}

/* The two kinds of camera, which see the same of the plane through the middle. */
static void make_cameras(tb_camera cameras[2])
{
    cameras[0] = tb_camera_orthographic(VIEW);
    cameras[1] = tb_camera_perspective(2.0f * atanf(VIEW * 0.5f / AWAY));
    cameras[0].position = (tb_vec3){0, 0, AWAY};
    cameras[1].position = (tb_vec3){0, 0, AWAY};
}

static tb_particle dot(float light, float alpha, float ahead)
{
    return (tb_particle){
        .position = {0, 0, ahead}, .size = 2.0f, .color = {light, light, light, alpha}};
}

/* What is seen at a particle's middle is what a wall is that glows as the two together do. */
static void they_cover_and_add_case(void)
{
    const tb_fog fog = {.density = 0.1f, .glow = {0.4f, 0.4f, 0.4f}, .reach = 20.0f};
    const float left = expf(-0.1f * AWAY);
    const tb_particle half[] = {dot(0.4f, 0.5f, 0.0f)};
    /* The nearest is given first, and hides the other. */
    const tb_particle two[] = {dot(0.2f, 1.0f, 1.0f), dot(0.9f, 1.0f, 0.0f)};
    const tb_particle hidden[] = {dot(0.9f, 1.0f, -3.0f)};
    const struct
    {
        picture seen;
        float wanted;
    } cases[] = {
        {{.wall = 0.1f, .particles = half, .count = 1}, 0.4f * 0.5f + 0.1f * 0.5f},
        {{.wall = 0.1f, .look.additive = 1.0f, .particles = half, .count = 1}, 0.4f * 0.5f + 0.1f},
        {{.wall = 0.1f, .particles = two, .count = 2}, 0.2f},
        {{.wall = 0.1f, .particles = hidden, .count = 1}, 0.1f},
        /* Half a meter before the wall, it has faded by half of a meter's softness. */
        {{.wall = 0.1f, .behind = 0.5f, .look.softness = 1.0f, .particles = half, .count = 1},
         0.4f * 0.25f + 0.1f * 0.75f}};
    tb_camera cameras[2];
    screen opened = {0};

    make_cameras(cameras);
    open_screen(&opened);
    for (size_t index = 0; index < TB_TEST_COUNT_OF(cases) * 2u; index++)
    {
        const tb_camera *const camera = &cameras[index % 2u];
        picture seen = cases[index / 2u].seen;

        TB_TEST_CONTEXT("case %d, camera %d", (int)(index / 2u), (int)(index % 2u));
        seen.look.columns = 1;
        seen.look.rows = 1;
        seen.behind = seen.behind > 0.0f ? seen.behind : 2.0f;
        expect_level(green_at(draw(&opened, camera, &seen), 0.0f, 0.0f),
                     plain(&opened, camera, cases[index / 2u].wanted), NEAR);
    }
    for (int index = 0; index < 2; index++)
    {
        const tb_particle whole[] = {dot(0.8f, 1.0f, 0.0f)};
        const picture seen = {
            .behind = 2.0f, .look = {.columns = 1, .rows = 1}, .particles = whole, .count = 1};
        const int wanted = plain(&opened, &cameras[index], 0.8f * left + 0.4f * (1.0f - left));

        TB_TEST_CONTEXT("in fog, camera %d", index);
        tb_renderer_set_fog(opened.renderer, &fog);
        expect_level(green_at(draw(&opened, &cameras[index], &seen), 0.0f, 0.0f), wanted, NEAR);
        tb_renderer_set_fog(opened.renderer, NULL);
    }
    close_screen(&opened);
}

/* A picture of two frames, one red and one green, is played by the particle's frame; and a
 * particle that flies is drawn out along its way, by its look's streak. */
static void they_play_and_streak_case(void)
{
    static const uint8_t frames[8] = {255, 0, 0, 255, 0, 255, 0, 255};
    const tb_texture_desc desc = {.width = 2, .height = 1, .no_mipmaps = true, .name = "frames"};
    tb_particle one = dot(0.5f, 1.0f, 0.0f);
    picture seen = {.behind = 2.0f, .particles = &one, .count = 1};
    tb_texture *texture = NULL;
    tb_camera cameras[2];
    screen opened = {0};

    make_cameras(cameras);
    open_screen(&opened);
    texture = tb_texture_create(opened.renderer, &desc, frames, sizeof(frames));
    seen.look = (tb_particle_look){.texture = texture, .columns = 2, .rows = 1};
    for (int frame = 0; frame <= 2; frame++)
    {
        const uint8_t *pixels = NULL;
        int red = 0;
        int green = 0;

        TB_TEST_CONTEXT("frame %d halves", frame);
        one.frame = (float)frame * 0.5f;
        pixels = draw(&opened, &cameras[0], &seen);
        red = channel_at(pixels, 0, 0, 2);
        green = channel_at(pixels, 0, 0, 1);
        if (frame == 1)
        {
            TB_TEST_EXPECT_INT(red, >, 60);
            TB_TEST_EXPECT_INT(green, >, 60);
            continue;
        }
        TB_TEST_EXPECT_INT(frame == 0 ? red : green, >, 100);
        TB_TEST_EXPECT_INT(frame == 0 ? green : red, <, 60);
    }
    one.size = 0.4f;
    one.velocity = (tb_vec3){10.0f, 0, 0};
    seen.look = (tb_particle_look){.columns = 1, .rows = 1};
    for (int index = 0; index < 2; index++)
    {
        const uint8_t *pixels = NULL;

        TB_TEST_CONTEXT("camera %d", index);
        seen.look.streak = 0.0f;
        TB_TEST_EXPECT_INT(green_at(draw(&opened, &cameras[index], &seen), 0.6f, 0), <, 5);
        seen.look.streak = 0.2f;
        pixels = draw(&opened, &cameras[index], &seen);
        TB_TEST_EXPECT_INT(green_at(pixels, 0.6f, 0), >, 40);
        TB_TEST_EXPECT_INT(green_at(pixels, -0.6f, 0), >, 40);
        TB_TEST_EXPECT_INT(green_at(pixels, 0, 0.4f), <, 5);
    }
    tb_texture_destroy(opened.renderer, texture);
    close_screen(&opened);
}

/* A lamp to the left lights a particle, and more of its left than of its right; and it does
 * not through a plank. */
static void a_lamp_lights_them_case(void)
{
    const tb_particle puffs[] = {dot(1.0f, 1.0f, 0.0f)};
    picture seen = {.behind = 8.0f,
                    .look = {.columns = 1, .rows = 1, .lit = 1.0f},
                    .particles = puffs,
                    .count = 1};
    tb_light light = TB_LIGHT_INIT;
    tb_camera cameras[2];
    screen opened = {0};

    make_cameras(cameras);
    open_screen(&opened);
    light.kind = TB_LIGHT_POINT;
    light.intensity = 12.0f;
    light.range = 20.0f;
    light.position = (tb_vec3){-2.0f, 0, 0};
    (void)tb_renderer_add_light(opened.renderer, &light);
    for (int index = 0; index < 2; index++)
    {
        const uint8_t *pixels = NULL;
        int middle = 0;

        TB_TEST_CONTEXT("camera %d", index);
        seen.plank = false;
        pixels = draw(&opened, &cameras[index], &seen);
        middle = green_at(pixels, 0, 0);
        TB_TEST_EXPECT_INT(middle, >, 60);
        TB_TEST_EXPECT_INT(green_at(pixels, -0.4f, 0), >, green_at(pixels, 0.4f, 0) + 10);
        seen.plank = true;
        TB_TEST_EXPECT_INT(green_at(draw(&opened, &cameras[index], &seen), 0, 0), <, middle / 4);
    }
    close_screen(&opened);
}

/* The columns of a row of particles that are lit, where a part of them is drawn. */
static size_t lit_columns(screen *opened, tb_particles *particles, float share,
                          bool lit[GOLDEN_WIDTH])
{
    tb_renderer_quality quality = TB_RENDERER_QUALITY_INIT;
    tb_camera cameras[2];
    const uint8_t *pixels = NULL;
    size_t count = 0;

    make_cameras(cameras);
    quality.temporal_aa = false;
    quality.bloom = false;
    quality.particle_share = share;
    tb_renderer_set_quality(opened->renderer, &quality);
    tb_renderer_capture_next_frame(opened->renderer);
    TB_TEST_REQUIRE(tb_renderer_begin_frame(opened->renderer, &cameras[0], (tb_vec4){0, 0, 0, 1}));
    tb_particles_draw(particles, opened->renderer);
    pixels = finish(opened);
    for (size_t column = 0; column < GOLDEN_WIDTH; column++)
    {
        lit[column] = pixels[(GOLDEN_HEIGHT / 2u * GOLDEN_WIDTH + column) * 4u + 1u] > 20;
        count += lit[column] ? 1u : 0u;
    }
    return count;
}

/* The quality's part of an effect is drawn: fewer for less, each of them one that a larger
 * part has too, and as many live whatever is drawn. */
static void a_part_of_them_is_drawn_case(void)
{
    const tb_particle_effect effect = {.most = 24u,
                                       .life_least = 100.0f,
                                       .life_most = 100.0f,
                                       .size_least = 0.03f,
                                       .size_most = 0.03f,
                                       .grows = 1.0f,
                                       .box = {VIEW * 0.45f, 0, 0},
                                       .colors = {{1, 1, 1, 1}, {1, 1, 1, 1}, {1, 1, 1, 1}},
                                       .look = {.columns = 1, .rows = 1}};
    static const float shares[] = {1.0f, 0.65f, 0.35f};
    bool lit[3][GOLDEN_WIDTH] = {{0}};
    size_t counts[3] = {0};
    size_t alive = 0;
    screen opened = {0};

    open_screen(&opened);
    tb_particles *const particles = tb_particles_create(&effect, NULL);
    TB_TEST_REQUIRE_UINT(tb_particles_burst(particles, 24u), ==, 24u);
    for (size_t index = 0; index < TB_TEST_COUNT_OF(shares); index++)
    {
        counts[index] = lit_columns(&opened, particles, shares[index], lit[index]);
    }
    TB_TEST_CONTEXT("lit %d, %d, %d", (int)counts[0], (int)counts[1], (int)counts[2]);
    TB_TEST_EXPECT(counts[0] > counts[1] && counts[1] > counts[2] && counts[2] > 0);
    for (size_t column = 0; column < GOLDEN_WIDTH; column++)
    {
        TB_TEST_EXPECT(lit[0][column] || !lit[1][column]);
        TB_TEST_EXPECT(lit[1][column] || !lit[2][column]);
    }
    (void)tb_particles_alive(particles, &alive);
    TB_TEST_EXPECT_UINT(alive, ==, 24u);
    tb_particles_destroy(particles);
    close_screen(&opened);
}

TB_TEST(particles_frame, a_part_of_them_is_drawn_on_d3d12)
{
    tb_test_backend = TB_RHI_BACKEND_D3D12;
    golden_skip_without_backend(tb_test_backend);
    a_part_of_them_is_drawn_case();
}

TB_TEST(particles_frame, a_part_of_them_is_drawn_on_d3d11)
{
    tb_test_backend = TB_RHI_BACKEND_D3D11;
    golden_skip_without_backend(tb_test_backend);
    a_part_of_them_is_drawn_case();
}

TB_TEST(particles_frame, a_part_of_them_is_drawn_on_opengl)
{
    tb_test_backend = TB_RHI_BACKEND_OPENGL;
    golden_skip_without_backend(tb_test_backend);
    a_part_of_them_is_drawn_case();
}

TB_TEST(particles_frame, a_part_of_them_is_drawn_on_vulkan)
{
    tb_test_backend = TB_RHI_BACKEND_VULKAN;
    golden_skip_without_backend(tb_test_backend);
    a_part_of_them_is_drawn_case();
}

TB_TEST(particles_frame, a_part_of_them_is_drawn_on_metal)
{
    tb_test_backend = TB_RHI_BACKEND_METAL;
    golden_skip_without_backend(tb_test_backend);
    a_part_of_them_is_drawn_case();
}

TB_TEST(particles_frame, a_part_of_them_is_drawn_on_software)
{
    tb_test_backend = TB_RHI_BACKEND_SOFTWARE;
    a_part_of_them_is_drawn_case();
}

TB_TEST(particles_frame, they_cover_and_add_on_d3d12)
{
    tb_test_backend = TB_RHI_BACKEND_D3D12;
    golden_skip_without_backend(tb_test_backend);
    they_cover_and_add_case();
}

TB_TEST(particles_frame, they_cover_and_add_on_d3d11)
{
    tb_test_backend = TB_RHI_BACKEND_D3D11;
    golden_skip_without_backend(tb_test_backend);
    they_cover_and_add_case();
}

TB_TEST(particles_frame, they_cover_and_add_on_opengl)
{
    tb_test_backend = TB_RHI_BACKEND_OPENGL;
    golden_skip_without_backend(tb_test_backend);
    they_cover_and_add_case();
}

TB_TEST(particles_frame, they_cover_and_add_on_vulkan)
{
    tb_test_backend = TB_RHI_BACKEND_VULKAN;
    golden_skip_without_backend(tb_test_backend);
    they_cover_and_add_case();
}

TB_TEST(particles_frame, they_cover_and_add_on_metal)
{
    tb_test_backend = TB_RHI_BACKEND_METAL;
    golden_skip_without_backend(tb_test_backend);
    they_cover_and_add_case();
}

TB_TEST(particles_frame, they_cover_and_add_on_software)
{
    tb_test_backend = TB_RHI_BACKEND_SOFTWARE;
    they_cover_and_add_case();
}

TB_TEST(particles_frame, they_play_and_streak_on_d3d12)
{
    tb_test_backend = TB_RHI_BACKEND_D3D12;
    golden_skip_without_backend(tb_test_backend);
    they_play_and_streak_case();
}

TB_TEST(particles_frame, they_play_and_streak_on_d3d11)
{
    tb_test_backend = TB_RHI_BACKEND_D3D11;
    golden_skip_without_backend(tb_test_backend);
    they_play_and_streak_case();
}

TB_TEST(particles_frame, they_play_and_streak_on_opengl)
{
    tb_test_backend = TB_RHI_BACKEND_OPENGL;
    golden_skip_without_backend(tb_test_backend);
    they_play_and_streak_case();
}

TB_TEST(particles_frame, they_play_and_streak_on_vulkan)
{
    tb_test_backend = TB_RHI_BACKEND_VULKAN;
    golden_skip_without_backend(tb_test_backend);
    they_play_and_streak_case();
}

TB_TEST(particles_frame, they_play_and_streak_on_metal)
{
    tb_test_backend = TB_RHI_BACKEND_METAL;
    golden_skip_without_backend(tb_test_backend);
    they_play_and_streak_case();
}

TB_TEST(particles_frame, they_play_and_streak_on_software)
{
    tb_test_backend = TB_RHI_BACKEND_SOFTWARE;
    they_play_and_streak_case();
}

TB_TEST(particles_frame, a_lamp_lights_them_on_d3d12)
{
    tb_test_backend = TB_RHI_BACKEND_D3D12;
    golden_skip_without_backend(tb_test_backend);
    a_lamp_lights_them_case();
}

TB_TEST(particles_frame, a_lamp_lights_them_on_d3d11)
{
    tb_test_backend = TB_RHI_BACKEND_D3D11;
    golden_skip_without_backend(tb_test_backend);
    a_lamp_lights_them_case();
}

TB_TEST(particles_frame, a_lamp_lights_them_on_opengl)
{
    tb_test_backend = TB_RHI_BACKEND_OPENGL;
    golden_skip_without_backend(tb_test_backend);
    a_lamp_lights_them_case();
}

TB_TEST(particles_frame, a_lamp_lights_them_on_vulkan)
{
    tb_test_backend = TB_RHI_BACKEND_VULKAN;
    golden_skip_without_backend(tb_test_backend);
    a_lamp_lights_them_case();
}

TB_TEST(particles_frame, a_lamp_lights_them_on_metal)
{
    tb_test_backend = TB_RHI_BACKEND_METAL;
    golden_skip_without_backend(tb_test_backend);
    a_lamp_lights_them_case();
}

TB_TEST(particles_frame, a_lamp_lights_them_on_software)
{
    tb_test_backend = TB_RHI_BACKEND_SOFTWARE;
    a_lamp_lights_them_case();
}
