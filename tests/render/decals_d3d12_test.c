/* Decals as they are seen, on every backend there is and the software renderer: a surface in
 * a decal's box looks as one of the decal's material does, as much as its alpha says; its
 * picture is the right way round; and what is outside, faces away, takes none or would be
 * too small to see is as it was. */
#include "badger/decals.h"
#include "badger/light.h"
#include "badger/material.h"
#include "badger/renderer.h"
#include "badger/window.h"
#include "engine_test.h"

#include "golden.h"
#include "tb_test.h"

#include <math.h>

/* The view's height, in meters, and how far the camera is from the wall. */
#define VIEW 4.0f
#define AWAY 5.0f
/* What a level may be off by, of 255: a rounding or two, of a color and of a normal. */
#define NEAR 3

static tb_rhi_backend tb_test_backend = TB_RHI_BACKEND_D3D12;

typedef struct screen
{
    tb_window_system *system;
    tb_window *window;
    tb_renderer *renderer;
    tb_mesh *quad;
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

    *opened = (screen){0};
    if (tb_window_system_open(NULL, &opened->system, NULL) != TB_WINDOW_OK)
    {
        TB_TEST_SKIP("no windowing here");
    }
    opened->window = golden_window(opened->system, "decals");
    opened->log = tb_engine_test_log("test.decals", hear, NULL);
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
    tb_renderer_set_ambient(opened->renderer, (tb_vec3){0}, (tb_vec3){0});
    tb_renderer_set_quality(opened->renderer,
                            &(tb_renderer_quality){.render_scale = 1.0f, .max_lights = 4});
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

/* A wall through the middle of the view, the decals on it, and which way it all faces. */
typedef struct picture
{
    const tb_material_desc *wall;
    const tb_decal *decals;
    size_t count;
    bool behind; /* the wall faces -Z, and is seen from there */
} picture;

static const uint8_t *draw(screen *opened, tb_camera camera, const picture *seen)
{
    const tb_mat4 turn =
        tb_mat4_rotation(tb_quat_from_axis_angle((tb_vec3){0, 1, 0}, seen->behind ? TB_PI : 0.0f));
    tb_material *const material = tb_material_create(opened->renderer, seen->wall);
    const uint8_t *pixels = NULL;

    if (seen->behind)
    {
        camera.position.z = -camera.position.z;
        camera.orientation = tb_quat_from_axis_angle((tb_vec3){0, 1, 0}, TB_PI);
    }
    tb_renderer_capture_next_frame(opened->renderer);
    TB_TEST_REQUIRE(tb_renderer_begin_frame(opened->renderer, &camera, (tb_vec4){0, 0, 0, 1}));
    tb_renderer_draw_mesh_material(
        opened->renderer, opened->quad,
        tb_mat4_mul(turn, tb_mat4_scaling((tb_vec3){40.0f, 40.0f, 1.0f})), material);
    for (size_t index = 0; index < seen->count; index++)
    {
        tb_renderer_draw_decal(opened->renderer, &seen->decals[index]);
    }
    pixels = finish(opened);
    tb_material_destroy(opened->renderer, material);
    return pixels;
}

/* A channel, of blue, green and red, at a place of the wall. */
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

/* The two kinds of camera, which see the same of the wall. */
static void make_cameras(tb_camera cameras[2])
{
    cameras[0] = tb_camera_orthographic(VIEW);
    cameras[1] = tb_camera_perspective(2.0f * atanf(VIEW * 0.5f / AWAY));
    cameras[0].position = (tb_vec3){0, 0, AWAY};
    cameras[1].position = (tb_vec3){0, 0, AWAY};
}

/* A material shown as its color is, whatever light there is. */
static tb_material_desc plain(float gray, float alpha)
{
    tb_material_desc desc = TB_MATERIAL_DESC_INIT;

    desc.unlit = true;
    desc.base_color_factor = (tb_vec4){gray, gray, gray, alpha};
    return desc;
}

static int plain_level(screen *opened, const tb_camera *camera, float gray)
{
    const tb_material_desc wall = plain(gray, 1.0f);

    return green_at(draw(opened, *camera, &(picture){.wall = &wall}), 0.0f, 0.0f);
}

static tb_decal on_wall(const tb_material *material, tb_vec3 position, tb_vec3 size)
{
    tb_decal decal = TB_DECAL_INIT;

    decal.material = material;
    decal.transform = tb_decal_on(position, (tb_vec3){0, 0, 1}, 0.0f, size);
    return decal;
}

/* What is seen in the middle is what a plain wall is of the color that is wanted, and what is
 * beside the box is the wall's own. */
static void they_take_a_surfaces_place_case(void)
{
    const float of_wall = 0.6f;
    const float of_mark = 0.1f;
    const tb_vec3 size = {2.0f, 2.0f, 0.5f};
    const tb_vec3 leaning = {sinf(1.4f), 0, cosf(1.4f)};
    tb_material_desc wall = plain(of_wall, 1.0f);
    tb_material_desc whole = plain(of_mark, 1.0f);
    tb_material_desc half = plain(of_mark, 0.5f);
    tb_material_desc cut = plain(of_mark, 0.5f);
    tb_material *materials[3] = {0};
    tb_camera cameras[2];
    screen opened = {0};

    make_cameras(cameras);
    open_screen(&opened);
    cut.alpha_cutoff = 0.6f;
    materials[0] = tb_material_create(opened.renderer, &whole);
    materials[1] = tb_material_create(opened.renderer, &half);
    materials[2] = tb_material_create(opened.renderer, &cut);

    const tb_decal one = on_wall(materials[0], (tb_vec3){0}, size);
    const tb_decal clear = on_wall(materials[1], (tb_vec3){0}, size);
    const tb_decal nothing = on_wall(materials[2], (tb_vec3){0}, size);
    const tb_decal before = on_wall(materials[0], (tb_vec3){0, 0, 1.0f}, size);
    const tb_decal around = on_wall(materials[0], (tb_vec3){0}, (tb_vec3){2.0f, 2.0f, 30.0f});
    tb_decal faded = one;
    tb_decal mirrored = one;
    tb_decal aslant = one;
    tb_decal any_way = one;
    faded.opacity = 0.25f;
    mirrored.transform.columns[0].x = -mirrored.transform.columns[0].x;
    aslant.transform = tb_decal_on((tb_vec3){0}, leaning, 0.0f, (tb_vec3){2.0f, 2.0f, 2.0f});
    any_way.transform = aslant.transform;
    any_way.angle = TB_PI;
    const tb_decal both[2] = {one, clear};
    const struct
    {
        const tb_decal *decals;
        size_t count;
        float wanted;
        bool refused; /* by the wall */
        float least;  /* the pixels one must be */
    } cases[] = {{&one, 1, of_mark, false, 0},
                 {&clear, 1, (of_mark + of_wall) * 0.5f, false, 0},
                 {&faded, 1, of_mark * 0.25f + of_wall * 0.75f, false, 0},
                 {&nothing, 1, of_wall, false, 0},
                 {&before, 1, of_wall, false, 0},
                 {&around, 1, of_mark, false, 0},
                 {&mirrored, 1, of_mark, false, 0},
                 {&aslant, 1, of_wall, false, 0},
                 {&any_way, 1, of_mark, false, 0},
                 {both, 2, of_mark, false, 0},
                 {&one, 1, of_wall, true, 0},
                 {&one, 1, of_mark, false, 8.0f},
                 {&one, 1, of_wall, false, 4000.0f}};

    for (size_t index = 0; index < TB_TEST_COUNT_OF(cases) * 2u; index++)
    {
        const size_t at = index / 2u;
        const tb_camera *const camera = &cameras[index % 2u];
        const picture seen = {.wall = &wall, .decals = cases[at].decals, .count = cases[at].count};
        const uint8_t *pixels = NULL;
        int middle = 0;
        int beside = 0;

        TB_TEST_CONTEXT("case %d, camera %d", (int)at, (int)(index % 2u));
        wall.no_decals = cases[at].refused;
        tb_renderer_set_quality(opened.renderer,
                                &(tb_renderer_quality){.render_scale = 1.0f,
                                                       .max_lights = 4,
                                                       .decal_pixels = cases[at].least});
        pixels = draw(&opened, *camera, &seen);
        middle = green_at(pixels, 0.0f, 0.0f);
        beside = green_at(pixels, 1.4f, 0.0f);
        expect_level(middle, plain_level(&opened, camera, cases[at].wanted), NEAR);
        expect_level(beside, plain_level(&opened, camera, of_wall), NEAR);
    }
    for (size_t index = 0; index < TB_TEST_COUNT_OF(materials); index++)
    {
        tb_material_destroy(opened.renderer, materials[index]);
    }
    close_screen(&opened);
}

/* A picture of four colors: its corners are where they would be were it hung on the wall, and
 * turn with it. Kept marks are drawn as one given by itself is. */
static void their_picture_is_the_right_way_round_case(void)
{
    /* Red and green over blue and white. */
    static const uint8_t colors[16] = {255, 0, 0,   255, 0,   255, 0,   255,
                                       0,   0, 255, 255, 255, 255, 255, 255};
    /* Seen at the middle of each, where none of its neighbors is mixed in.
     * By quarter turns: which color is at the top left, the top right and the bottom left. */
    static const int wanted[4][3] = {{0, 1, 2}, {1, 3, 0}, {3, 2, 1}, {2, 0, 3}};
    static const tb_vec3 places[3] = {{-0.5f, 0.5f, 0}, {0.5f, 0.5f, 0}, {-0.5f, -0.5f, 0}};
    const tb_texture_desc desc = {.width = 2, .height = 2, .no_mipmaps = true, .name = "corners"};
    const tb_material_desc wall = plain(0.2f, 1.0f);
    tb_material_desc hung = plain(1.0f, 1.0f);
    tb_decals *kept = NULL;
    tb_material *material = NULL;
    tb_texture *texture = NULL;
    tb_camera cameras[2];
    screen opened = {0};

    make_cameras(cameras);
    open_screen(&opened);
    kept = tb_decals_create(1, NULL);
    texture = tb_texture_create(opened.renderer, &desc, colors, sizeof(colors));
    hung.base_color = texture;
    material = tb_material_create(opened.renderer, &hung);
    for (int turn = 0; turn < 4; turn++)
    {
        const uint8_t *pixels = NULL;
        tb_decal decal = TB_DECAL_INIT;

        decal.material = material;
        decal.transform = tb_decal_on((tb_vec3){0}, (tb_vec3){0, 0, 1}, (float)turn * TB_PI * 0.5f,
                                      (tb_vec3){2.0f, 2.0f, 0.5f});
        tb_decals_add(kept, &decal, 0.0f);
        decal = tb_decals_at(kept, 0);
        pixels = draw(&opened, cameras[turn % 2],
                      &(picture){.wall = &wall, .decals = &decal, .count = 1});
        for (int place = 0; place < 3; place++)
        {
            const uint8_t *const color = &colors[wanted[turn][place] * 4];

            TB_TEST_CONTEXT("%d quarter turns, place %d", turn, place);
            for (size_t channel = 0; channel < 3; channel++)
            {
                const int level =
                    channel_at(pixels, places[place].x, places[place].y, 2u - channel);
                TB_TEST_EXPECT(color[channel] > 0 ? level > 180 : level < 90);
            }
        }
    }
    tb_material_destroy(opened.renderer, material);
    tb_texture_destroy(opened.renderer, texture);
    close_screen(&opened);
    tb_decals_destroy(kept);
}

/* Lit, a wall with a decal on it is a wall of the decal's material: its color, its bent
 * normal, how rough and how much of a metal it is, and its own light; whichever way the
 * wall faces. */
static void they_are_lit_as_their_material_is_case(void)
{
    /* Leaning to the right and up, by 0.4 each. */
    static const uint8_t leaning[4] = {178, 178, 232, 255};
    const tb_texture_desc normal = {
        .width = 1, .height = 1, .content = TB_TEXTURE_NORMAL, .name = "leaning"};
    tb_material_desc wall = TB_MATERIAL_DESC_INIT;
    tb_material_desc mark = TB_MATERIAL_DESC_INIT;
    tb_material_desc flat = TB_MATERIAL_DESC_INIT;
    tb_material *material = NULL;
    tb_texture *texture = NULL;
    tb_light light = TB_LIGHT_INIT;
    tb_light_id lamp = {0};
    tb_camera cameras[2];
    screen opened = {0};

    make_cameras(cameras);
    open_screen(&opened);
    wall.base_color_factor = (tb_vec4){0.8f, 0.8f, 0.8f, 1.0f};
    wall.roughness = 1.0f;
    wall.emissive_factor = (tb_vec3){0.2f, 0.2f, 0.2f};
    mark.base_color_factor = (tb_vec4){0.3f, 0.3f, 0.3f, 1.0f};
    mark.roughness = 0.5f;
    mark.metallic = 0.4f;
    mark.emissive_factor = (tb_vec3){0.02f, 0.02f, 0.02f};
    flat = mark;
    texture = tb_texture_create(opened.renderer, &normal, leaning, sizeof(leaning));
    mark.normal = texture;
    material = tb_material_create(opened.renderer, &mark);
    light.kind = TB_LIGHT_POINT;
    light.intensity = 40.0f;
    light.range = 30.0f;
    lamp = tb_renderer_add_light(opened.renderer, &light);
    for (int index = 0; index < 4; index++)
    {
        const bool behind = index >= 2;
        const tb_camera *const camera = &cameras[index % 2];
        const float side = behind ? -1.0f : 1.0f;
        tb_decal decal = TB_DECAL_INIT;
        int with_decal = 0;
        int of_material = 0;

        TB_TEST_CONTEXT("camera %d, %s", index % 2, behind ? "from behind" : "from the front");
        light.position = (tb_vec3){side * 2.0f, 1.5f, side * 3.0f};
        (void)tb_renderer_set_light(opened.renderer, lamp, &light);
        decal.material = material;
        decal.transform =
            tb_decal_on((tb_vec3){0}, (tb_vec3){0, 0, side}, 0.0f, (tb_vec3){2.0f, 2.0f, 0.5f});
        with_decal = green_at(
            draw(&opened, *camera,
                 &(picture){.wall = &wall, .decals = &decal, .count = 1, .behind = behind}),
            0, 0);
        of_material =
            green_at(draw(&opened, *camera, &(picture){.wall = &mark, .behind = behind}), 0, 0);
        expect_level(with_decal, of_material, NEAR);
        /* It is the normal that did it, not only the color. */
        TB_TEST_EXPECT_INT(
            green_at(draw(&opened, *camera, &(picture){.wall = &flat, .behind = behind}), 0, 0), <,
            of_material - 2 * NEAR);
    }
    tb_material_destroy(opened.renderer, material);
    tb_texture_destroy(opened.renderer, texture);
    close_screen(&opened);
}

TB_TEST(decals_frame, they_take_a_surfaces_place_on_d3d12)
{
    tb_test_backend = TB_RHI_BACKEND_D3D12;
    golden_skip_without_backend(tb_test_backend);
    they_take_a_surfaces_place_case();
}

TB_TEST(decals_frame, they_take_a_surfaces_place_on_d3d11)
{
    tb_test_backend = TB_RHI_BACKEND_D3D11;
    golden_skip_without_backend(tb_test_backend);
    they_take_a_surfaces_place_case();
}

TB_TEST(decals_frame, they_take_a_surfaces_place_on_opengl)
{
    tb_test_backend = TB_RHI_BACKEND_OPENGL;
    golden_skip_without_backend(tb_test_backend);
    they_take_a_surfaces_place_case();
}

TB_TEST(decals_frame, they_take_a_surfaces_place_on_vulkan)
{
    tb_test_backend = TB_RHI_BACKEND_VULKAN;
    golden_skip_without_backend(tb_test_backend);
    they_take_a_surfaces_place_case();
}

TB_TEST(decals_frame, they_take_a_surfaces_place_on_metal)
{
    tb_test_backend = TB_RHI_BACKEND_METAL;
    golden_skip_without_backend(tb_test_backend);
    they_take_a_surfaces_place_case();
}

TB_TEST(decals_frame, they_take_a_surfaces_place_on_software)
{
    tb_test_backend = TB_RHI_BACKEND_SOFTWARE;
    they_take_a_surfaces_place_case();
}

TB_TEST(decals_frame, their_picture_is_the_right_way_round_on_d3d12)
{
    tb_test_backend = TB_RHI_BACKEND_D3D12;
    golden_skip_without_backend(tb_test_backend);
    their_picture_is_the_right_way_round_case();
}

TB_TEST(decals_frame, their_picture_is_the_right_way_round_on_d3d11)
{
    tb_test_backend = TB_RHI_BACKEND_D3D11;
    golden_skip_without_backend(tb_test_backend);
    their_picture_is_the_right_way_round_case();
}

TB_TEST(decals_frame, their_picture_is_the_right_way_round_on_opengl)
{
    tb_test_backend = TB_RHI_BACKEND_OPENGL;
    golden_skip_without_backend(tb_test_backend);
    their_picture_is_the_right_way_round_case();
}

TB_TEST(decals_frame, their_picture_is_the_right_way_round_on_vulkan)
{
    tb_test_backend = TB_RHI_BACKEND_VULKAN;
    golden_skip_without_backend(tb_test_backend);
    their_picture_is_the_right_way_round_case();
}

TB_TEST(decals_frame, their_picture_is_the_right_way_round_on_metal)
{
    tb_test_backend = TB_RHI_BACKEND_METAL;
    golden_skip_without_backend(tb_test_backend);
    their_picture_is_the_right_way_round_case();
}

TB_TEST(decals_frame, their_picture_is_the_right_way_round_on_software)
{
    tb_test_backend = TB_RHI_BACKEND_SOFTWARE;
    their_picture_is_the_right_way_round_case();
}

TB_TEST(decals_frame, they_are_lit_as_their_material_is_on_d3d12)
{
    tb_test_backend = TB_RHI_BACKEND_D3D12;
    golden_skip_without_backend(tb_test_backend);
    they_are_lit_as_their_material_is_case();
}

TB_TEST(decals_frame, they_are_lit_as_their_material_is_on_d3d11)
{
    tb_test_backend = TB_RHI_BACKEND_D3D11;
    golden_skip_without_backend(tb_test_backend);
    they_are_lit_as_their_material_is_case();
}

TB_TEST(decals_frame, they_are_lit_as_their_material_is_on_opengl)
{
    tb_test_backend = TB_RHI_BACKEND_OPENGL;
    golden_skip_without_backend(tb_test_backend);
    they_are_lit_as_their_material_is_case();
}

TB_TEST(decals_frame, they_are_lit_as_their_material_is_on_vulkan)
{
    tb_test_backend = TB_RHI_BACKEND_VULKAN;
    golden_skip_without_backend(tb_test_backend);
    they_are_lit_as_their_material_is_case();
}

TB_TEST(decals_frame, they_are_lit_as_their_material_is_on_metal)
{
    tb_test_backend = TB_RHI_BACKEND_METAL;
    golden_skip_without_backend(tb_test_backend);
    they_are_lit_as_their_material_is_case();
}

TB_TEST(decals_frame, they_are_lit_as_their_material_is_on_software)
{
    tb_test_backend = TB_RHI_BACKEND_SOFTWARE;
    they_are_lit_as_their_material_is_case();
}
