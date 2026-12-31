/* Skies, on every backend: looking up shows the zenith, down the ground, toward the sun
 * the sun; the sky stays behind what the scene drew; and a cube map shows the face a
 * direction reaches. */
#include "badger/fmt.h"
#include "badger/fs.h"
#include "badger/hdr.h"
#include "badger/log.h"
#include "badger/material.h"
#include "badger/memory.h"
#include "badger/path.h"
#include "badger/sky.h"
#include "badger/str.h"
#include "badger/vfs.h"
#include "badger/window.h"
#include "engine_test.h"

#include "badger/test.h"
#include "display_color.h"
#include "golden.h"

#include <stdlib.h>
#include <string.h>

typedef struct screen
{
    tb_window_system *system;
    tb_window *window;
    tb_renderer *renderer;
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

/* A window and a renderer on it, or a skipped case where there is none. */
static void open_screen(screen *opened)
{
    tb_rhi_error error = TB_RHI_ERROR_INIT;
    tb_renderer_options options = {0};
    tb_rhi_device_info info = TB_ZERO;

    *opened = TB_LITERAL(screen){0};
    if (tb_window_system_open(NULL, &opened->system, NULL) != TB_WINDOW_OK)
    {
        TB_TEST_SKIP("no windowing here");
    }
    TB_TEST_REQUIRE_UINT(
        tb_window_create(opened->system,
                         TB_TEMPORARY(tb_window_options, .title = "sky", .width = 160,
                                      .height = 120, .fixed_size = true),
                         &opened->window, NULL),
        ==, TB_WINDOW_OK);
    opened->log = tb_engine_test_log("test.sky", hear, NULL);
    options.window = opened->window;
    options.log = opened->log;
    options.device = TB_LITERAL(tb_rhi_device_options){
        .backend = golden_backend(), .adapter = golden_adapter(), .validation = true};
    /* The full path at the output's resolution, without temporal
     * anti-aliasing, so that each pixel is the scene where the camera puts
     * it: WARP would take the low profile by itself. */
    options.profile = TB_RENDERER_PROFILE_FULL;
    if (tb_renderer_create(&options, &opened->renderer, &error) != TB_RHI_OK)
    {
        (void)tb_log_shutdown();
        tb_window_destroy(opened->window);
        tb_window_system_close(opened->system);
        TB_TEST_SKIP("no renderer: %s", error.message);
    }
    tb_renderer_set_quality(opened->renderer,
                            TB_TEMPORARY(tb_renderer_quality, .render_scale = 1.0f,
                                         .temporal_aa = false, .max_lights = 256,
                                         .reflections = true));
    tb_rhi_device_info_of(tb_renderer_device(opened->renderer), &info);
    if ((info.features & TB_RHI_FEATURE_HEAP_INDICES) == 0)
    {
        tb_renderer_destroy(opened->renderer);
        (void)tb_log_shutdown();
        tb_window_destroy(opened->window);
        tb_window_system_close(opened->system);
        TB_TEST_SKIP("no bindless resources on this device");
    }
}

static void close_screen(screen *opened)
{
    tb_renderer_destroy(opened->renderer);
    (void)tb_log_shutdown();
    tb_window_destroy(opened->window);
    tb_window_system_close(opened->system);
}

/* A camera at the origin turned from looking down -Z. */
static tb_camera camera_turned(tb_vec3 axis, float angle)
{
    tb_camera camera = tb_camera_perspective(tb_radians(60.0f));
    camera.orientation = tb_quat_from_axis_angle(axis, angle);
    return camera;
}

/* The middle pixel of a frame through a camera, as 0xRRGGBB, with a mesh
 * drawn first if any. */
static uint32_t middle_of(screen *opened, const tb_camera *camera, const tb_mesh *mesh)
{
    const uint8_t *pixels = NULL;
    uint32_t width = 0;
    uint32_t height = 0;
    const uint8_t *bgra = NULL;

    tb_renderer_capture_next_frame(opened->renderer);
    TB_TEST_REQUIRE(
        tb_renderer_begin_frame(opened->renderer, camera, TB_LITERAL(tb_vec4){1, 0, 1, 1}));
    if (mesh != NULL)
    {
        tb_renderer_draw_mesh_shaded(opened->renderer, mesh,
                                     tb_mat4_translation(TB_LITERAL(tb_vec3){0, 0, -3}),
                                     TB_LITERAL(tb_vec4){0, 1, 0, 1}, TB_MESH_FLAT);
    }
    TB_TEST_REQUIRE_UINT(tb_renderer_end_frame(opened->renderer), ==, TB_RHI_OK);
    pixels = tb_renderer_captured(opened->renderer, &width, &height);
    TB_TEST_REQUIRE(pixels != NULL);
    bgra = &pixels[((size_t)(height / 2u) * width + width / 2u) * 4u];
    return (uint32_t)bgra[2] << 16 | (uint32_t)bgra[1] << 8 | (uint32_t)bgra[0];
}

/* Whether two 0xRRGGBB colors are the same, each channel within a
 * tolerance. */
static bool near_color(uint32_t actual, uint32_t expected, int tolerance)
{
    for (int shift = 0; shift < 24; shift += 8)
    {
        const int a = (int)((actual >> shift) & 0xFFu);
        const int e = (int)((expected >> shift) & 0xFFu);
        if (abs(a - e) > tolerance)
        {
            return false;
        }
    }
    return true;
}

/* A procedural sky: straight up is the zenith's color, straight down the
 * ground's, and toward the sun the sun's; a mesh in front hides it. Each
 * is as the output transform shows it. */
static void a_procedural_sky_shows_zenith_ground_and_sun_case(void)
{
    screen opened = {0};
    tb_sky sky = TB_SKY_PROCEDURAL_INIT;
    const tb_vec3 sun = {0.6f, 0.3f, -1.0f};
    tb_camera camera = tb_camera_perspective(tb_radians(60.0f));
    tb_mesh *cube = NULL;
    uint32_t color = 0;

    open_screen(&opened);
    sky.zenith = TB_LITERAL(tb_vec3){0.2f, 0.4f, 0.8f};
    sky.horizon = TB_LITERAL(tb_vec3){0.8f, 0.8f, 0.8f};
    sky.ground = TB_LITERAL(tb_vec3){0.4f, 0.2f, 0.0f};
    sky.sun_direction = sun;
    sky.sun_color = TB_LITERAL(tb_vec3){1.0f, 1.0f, 0.0f};
    sky.sun_radius = 0.1f;
    tb_renderer_set_sky(opened.renderer, &sky);
    cube = tb_mesh_create_shape(opened.renderer, TB_MESH_CUBE, 0);

    camera = camera_turned(TB_LITERAL(tb_vec3){1, 0, 0}, TB_PI * 0.5f);
    color = middle_of(&opened, &camera, NULL);
    TB_TEST_CONTEXT("up: %06X", (unsigned)color);
    TB_TEST_EXPECT(near_color(color, display_rgb(0.2f, 0.4f, 0.8f), 2));
    camera = camera_turned(TB_LITERAL(tb_vec3){1, 0, 0}, -TB_PI * 0.5f);
    color = middle_of(&opened, &camera, NULL);
    TB_TEST_CONTEXT("down: %06X", (unsigned)color);
    TB_TEST_EXPECT(near_color(color, display_rgb(0.4f, 0.2f, 0.0f), 2));
    camera = tb_camera_perspective(tb_radians(60.0f));
    TB_TEST_REQUIRE(tb_camera_look_at(&camera, TB_LITERAL(tb_vec3){0, 0, 0}, sun));
    color = middle_of(&opened, &camera, NULL);
    TB_TEST_CONTEXT("sun: %06X", (unsigned)color);
    /* The disc's color with its glow, a quarter more, at its middle. */
    TB_TEST_EXPECT(near_color(color, display_rgb(1.25f, 1.25f, 0), 2));
    /* Straight ahead, at the horizon, a cube three meters away is in front
     * of the sky; without it, the horizon's color, nearly: the middle pixel
     * is half a pixel below the horizon, a little toward the ground. */
    camera = tb_camera_perspective(tb_radians(60.0f));
    TB_TEST_CONTEXT("ahead");
    TB_TEST_EXPECT_HEX(middle_of(&opened, &camera, cube), ==, display_rgb(0, 1, 0));
    TB_TEST_EXPECT(
        near_color(middle_of(&opened, &camera, NULL), display_rgb(0.8f, 0.8f, 0.8f), 16));
    /* Without a sky, the clear color. */
    tb_renderer_set_sky(opened.renderer, NULL);
    TB_TEST_EXPECT_HEX(middle_of(&opened, &camera, NULL), ==, display_rgb(1, 0, 1));
    tb_mesh_destroy(opened.renderer, cube);
    close_screen(&opened);
}

TB_TEST(sky_frame, a_procedural_sky_shows_zenith_ground_and_sun_on_d3d12)
{
    golden_draw_on(TB_RHI_BACKEND_D3D12, a_procedural_sky_shows_zenith_ground_and_sun_case);
}

TB_TEST(sky_frame, a_procedural_sky_shows_zenith_ground_and_sun_on_d3d11)
{
    golden_draw_on(TB_RHI_BACKEND_D3D11, a_procedural_sky_shows_zenith_ground_and_sun_case);
}

TB_TEST(sky_frame, a_procedural_sky_shows_zenith_ground_and_sun_on_opengl)
{
    golden_draw_on(TB_RHI_BACKEND_OPENGL, a_procedural_sky_shows_zenith_ground_and_sun_case);
}

TB_TEST(sky_frame, a_procedural_sky_shows_zenith_ground_and_sun_on_vulkan)
{
    golden_draw_on(TB_RHI_BACKEND_VULKAN, a_procedural_sky_shows_zenith_ground_and_sun_case);
}

TB_TEST(sky_frame, a_procedural_sky_shows_zenith_ground_and_sun_on_metal)
{
    golden_draw_on(TB_RHI_BACKEND_METAL, a_procedural_sky_shows_zenith_ground_and_sun_case);
}

TB_TEST(sky_frame, a_procedural_sky_shows_zenith_ground_and_sun_on_software)
{
    golden_draw_on(TB_RHI_BACKEND_SOFTWARE, a_procedural_sky_shows_zenith_ground_and_sun_case);
}

/* A cube map of six plain faces: each direction shows its face, Direct3D's
 * order (+X, -X, +Y, -Y, +Z, -Z). Each channel of a face is 0 or 1, the
 * same in sRGB and in linear. */
static void a_cube_map_sky_shows_each_face_where_it_should_case(void)
{
    enum
    {
        FACE = 4
    };
    static const uint32_t faces[6] = {0xFF0000u, 0x00FFFFu, 0x00FF00u,
                                      0xFF00FFu, 0x0000FFu, 0xFFFF00u};
    static const struct
    {
        tb_vec3 axis;
        float angle;
        int face;
    } looks[6] = {{{0, 1, 0}, -0.5f, 0}, {{0, 1, 0}, 0.5f, 1}, {{1, 0, 0}, 0.5f, 2},
                  {{1, 0, 0}, -0.5f, 3}, {{0, 1, 0}, 1.0f, 4}, {{0, 1, 0}, 0.0f, 5}};
    screen opened = {0};
    const size_t size = (size_t)FACE * FACE * 4u * 6u;
    uint8_t *pixels = NULL;
    tb_texture *cube = NULL;

    open_screen(&opened);
    pixels = (uint8_t *)tb_malloc(size);
    for (size_t texel = 0; texel < (size_t)FACE * FACE * 6u; texel++)
    {
        const uint32_t color = faces[texel / (FACE * FACE)];
        pixels[texel * 4u + 0] = (uint8_t)(color >> 16);
        pixels[texel * 4u + 1] = (uint8_t)(color >> 8);
        pixels[texel * 4u + 2] = (uint8_t)color;
        pixels[texel * 4u + 3] = UINT8_MAX;
    }
    cube = tb_texture_create_cube(opened.renderer,
                                  TB_TEMPORARY(tb_texture_desc, .width = FACE, .height = FACE),
                                  pixels, size);
    tb_renderer_set_sky(opened.renderer, TB_TEMPORARY(tb_sky, .kind = TB_SKY_CUBE, .cube = cube));
    for (size_t look = 0; look < TB_TEST_COUNT_OF(looks); look++)
    {
        const tb_camera camera = camera_turned(looks[look].axis, looks[look].angle * TB_PI);
        TB_TEST_CONTEXT("face %d", looks[look].face);
        const uint32_t face = faces[looks[look].face];
        TB_TEST_EXPECT_HEX(middle_of(&opened, &camera, NULL), ==,
                           display_rgb((float)(face >> 16) / 255.0f,
                                       (float)((face >> 8) & 0xFFu) / 255.0f,
                                       (float)(face & 0xFFu) / 255.0f));
    }
    tb_renderer_set_sky(opened.renderer, NULL);
    tb_texture_destroy(opened.renderer, cube);
    tb_free(pixels);
    close_screen(&opened);
}

TB_TEST(sky_frame, a_cube_map_sky_shows_each_face_where_it_should_on_d3d12)
{
    golden_draw_on(TB_RHI_BACKEND_D3D12, a_cube_map_sky_shows_each_face_where_it_should_case);
}

TB_TEST(sky_frame, a_cube_map_sky_shows_each_face_where_it_should_on_d3d11)
{
    golden_draw_on(TB_RHI_BACKEND_D3D11, a_cube_map_sky_shows_each_face_where_it_should_case);
}

TB_TEST(sky_frame, a_cube_map_sky_shows_each_face_where_it_should_on_opengl)
{
    golden_draw_on(TB_RHI_BACKEND_OPENGL, a_cube_map_sky_shows_each_face_where_it_should_case);
}

TB_TEST(sky_frame, a_cube_map_sky_shows_each_face_where_it_should_on_vulkan)
{
    golden_draw_on(TB_RHI_BACKEND_VULKAN, a_cube_map_sky_shows_each_face_where_it_should_case);
}

TB_TEST(sky_frame, a_cube_map_sky_shows_each_face_where_it_should_on_metal)
{
    golden_draw_on(TB_RHI_BACKEND_METAL, a_cube_map_sky_shows_each_face_where_it_should_case);
}

TB_TEST(sky_frame, a_cube_map_sky_shows_each_face_where_it_should_on_software)
{
    golden_draw_on(TB_RHI_BACKEND_SOFTWARE, a_cube_map_sky_shows_each_face_where_it_should_case);
}

/* The share of the light arriving at a surface that comes from the face, of a cube
 * around it, that it looks at, and from each of the four beside: the view factors of
 * a cube's faces from its middle. */
#define SHARE_AHEAD 0.5541f
#define SHARE_BESIDE 0.1115f
/* What a rough dielectric seen straight on reflects of its surroundings besides. */
#define SHARE_REFLECTED 0.016f

/* The middle of a white matte cube's near side, which faces +Z, lit by the sky. */
static uint32_t middle_lit(screen *opened, const tb_mesh *cube)
{
    const tb_camera camera = tb_camera_perspective(tb_radians(60.0f));
    const uint8_t *shown = NULL;
    uint32_t width = 0;
    uint32_t height = 0;

    tb_renderer_capture_next_frame(opened->renderer);
    TB_TEST_REQUIRE(
        tb_renderer_begin_frame(opened->renderer, &camera, TB_LITERAL(tb_vec4){0, 0, 0, 1}));
    tb_renderer_draw_mesh(opened->renderer, cube,
                          tb_mat4_translation(TB_LITERAL(tb_vec3){0, 0, -3}),
                          TB_LITERAL(tb_vec4){1, 1, 1, 1});
    TB_TEST_REQUIRE_UINT(tb_renderer_end_frame(opened->renderer), ==, TB_RHI_OK);
    shown = tb_renderer_captured(opened->renderer, &width, &height);
    TB_TEST_REQUIRE(shown != NULL);
    return shown[((size_t)(height / 2u) * width + width / 2u) * 4u + 1u];
}

/* The same lit by a cube map alone, with one white face, or all where `white` is 6.
 * The map is made and destroyed here, so that one after another may lie at the same
 * place. */
static uint32_t middle_lit_by_face(screen *opened, const tb_mesh *cube, size_t white)
{
    enum
    {
        FACE = 32
    };
    const size_t face_bytes = (size_t)FACE * FACE * 4u;
    uint8_t *const pixels = (uint8_t *)tb_calloc(6, face_bytes);
    tb_texture *map = NULL;

    for (size_t face = 0; face < 6; face++)
    {
        memset(&pixels[face * face_bytes], face == white || white == 6 ? UINT8_MAX : 0, face_bytes);
    }
    map = tb_texture_create_cube(opened->renderer,
                                 TB_TEMPORARY(tb_texture_desc, .width = FACE, .height = FACE),
                                 pixels, 6u * face_bytes);
    tb_free(pixels);
    tb_renderer_set_sky(opened->renderer, TB_TEMPORARY(tb_sky, .kind = TB_SKY_CUBE, .cube = map));
    const uint32_t green = middle_lit(opened, cube);
    tb_texture_destroy(opened->renderer, map);
    return green;
}

/* A surface takes from each part of a sky what arrives from there: most from what it
 * faces, some from beside it, and nothing from behind. */
static void a_cube_map_lights_a_surface_by_what_it_faces_case(void)
{
    static const float shares[7] = {SHARE_BESIDE, SHARE_BESIDE, SHARE_BESIDE, SHARE_BESIDE,
                                    SHARE_AHEAD,  0.0f,         1.0f};
    screen opened = {0};
    tb_light light = TB_LIGHT_INIT;
    tb_mesh *cube = NULL;

    open_screen(&opened);
    tb_renderer_set_quality(
        opened.renderer, TB_TEMPORARY(tb_renderer_quality, .render_scale = 1.0f, .max_lights = 16));
    light.intensity = 0.0f;
    TB_TEST_REQUIRE(tb_renderer_add_light(opened.renderer, &light).id != 0);
    cube = tb_mesh_create_shape(opened.renderer, TB_MESH_CUBE, 0);
    for (size_t white = 0; white < TB_TEST_COUNT_OF(shares); white++)
    {
        const float light_given = shares[white] * (1.0f + SHARE_REFLECTED);
        const uint32_t expected = display_rgb(light_given, light_given, light_given) & 0xFFu;
        const uint32_t shown = middle_lit_by_face(&opened, cube, white);
        TB_TEST_CONTEXT("face %u: %u, not %u", (unsigned)white, shown, expected);
        TB_TEST_EXPECT(abs((int)shown - (int)expected) <= 4);
    }
    tb_renderer_set_sky(opened.renderer, NULL);
    tb_mesh_destroy(opened.renderer, cube);
    close_screen(&opened);
}

TB_TEST(sky_frame, a_cube_map_lights_a_surface_by_what_it_faces_on_d3d12)
{
    golden_draw_on(TB_RHI_BACKEND_D3D12, a_cube_map_lights_a_surface_by_what_it_faces_case);
}

TB_TEST(sky_frame, a_cube_map_lights_a_surface_by_what_it_faces_on_d3d11)
{
    golden_draw_on(TB_RHI_BACKEND_D3D11, a_cube_map_lights_a_surface_by_what_it_faces_case);
}

TB_TEST(sky_frame, a_cube_map_lights_a_surface_by_what_it_faces_on_opengl)
{
    golden_draw_on(TB_RHI_BACKEND_OPENGL, a_cube_map_lights_a_surface_by_what_it_faces_case);
}

TB_TEST(sky_frame, a_cube_map_lights_a_surface_by_what_it_faces_on_vulkan)
{
    golden_draw_on(TB_RHI_BACKEND_VULKAN, a_cube_map_lights_a_surface_by_what_it_faces_case);
}

TB_TEST(sky_frame, a_cube_map_lights_a_surface_by_what_it_faces_on_metal)
{
    golden_draw_on(TB_RHI_BACKEND_METAL, a_cube_map_lights_a_surface_by_what_it_faces_case);
}

TB_TEST(sky_frame, a_cube_map_lights_a_surface_by_what_it_faces_on_software)
{
    golden_draw_on(TB_RHI_BACKEND_SOFTWARE, a_cube_map_lights_a_surface_by_what_it_faces_case);
}

/* Texels a side of the cube map a caller fills, and the bytes of a row and a face of
 * it in the buffer it is copied from. */
#define DRAWN_SIDE 16u
#define DRAWN_ROW TB_RHI_TEXTURE_COPY_PITCH_ALIGNMENT
#define DRAWN_FACE (DRAWN_ROW * DRAWN_SIDE)

/* Fill every face of a cube map with a gray, and leave it to be sampled. */
static void fill_cube(screen *opened, tb_rhi_texture cube, tb_rhi_state before, float gray)
{
    static uint16_t texels[DRAWN_FACE * 6u / sizeof(uint16_t)];
    tb_rhi_device *const device = tb_renderer_device(opened->renderer);
    tb_rhi_command_list *list = NULL;
    tb_rhi_buffer staging = {0};
    uint64_t submission = 0;

    for (size_t channel = 0; channel < TB_TEST_COUNT_OF(texels); channel++)
    {
        texels[channel] = tb_half_from_float(channel % 4u == 3u ? 1.0f : gray);
    }
    TB_TEST_REQUIRE_UINT(
        tb_rhi_buffer_create(device,
                             TB_TEMPORARY(tb_rhi_buffer_desc, .size = sizeof(texels),
                                          .memory = TB_RHI_MEMORY_UPLOAD,
                                          .name = "drawn sky's texels"),
                             &staging, NULL),
        ==, TB_RHI_OK);
    tb_rhi_buffer_write(device, staging, 0, texels, sizeof(texels));
    list = tb_rhi_command_list_begin(device);
    tb_rhi_cmd_barrier(list, TB_TEMPORARY(tb_rhi_barrier, .texture = cube, .before = before,
                                          .after = TB_RHI_STATE_COPY_DEST));
    for (uint32_t face = 0; face < 6; face++)
    {
        tb_rhi_cmd_copy_buffer_to_texture(list, TB_TEMPORARY(tb_rhi_texture_copy, .buffer = staging,
                                                             .offset = (uint64_t)DRAWN_FACE * face,
                                                             .row_pitch = DRAWN_ROW,
                                                             .texture = cube, .layer = face));
    }
    tb_rhi_cmd_barrier(list, TB_TEMPORARY(tb_rhi_barrier, .texture = cube,
                                          .before = TB_RHI_STATE_COPY_DEST,
                                          .after = TB_RHI_STATE_SHADER_READ));
    TB_TEST_REQUIRE_UINT(tb_rhi_submit(device, &list, 1, &submission), ==, TB_RHI_OK);
    tb_rhi_buffer_destroy(device, staging);
}

/* A caller who draws another sky into a cube map of its own, and sets it again, has
 * the scene lit by the new one. */
static void a_sky_drawn_again_lights_anew_once_set_case(void)
{
    static const float grays[2] = {0.25f, 0.75f};
    screen opened = {0};
    tb_light light = TB_LIGHT_INIT;
    tb_mesh *cube = NULL;
    tb_texture *sky = NULL;
    tb_rhi_texture faces = {0};
    tb_rhi_state state = TB_RHI_STATE_COMMON;

    open_screen(&opened);
    tb_renderer_set_quality(
        opened.renderer, TB_TEMPORARY(tb_renderer_quality, .render_scale = 1.0f, .max_lights = 16));
    light.intensity = 0.0f;
    TB_TEST_REQUIRE(tb_renderer_add_light(opened.renderer, &light).id != 0);
    cube = tb_mesh_create_shape(opened.renderer, TB_MESH_CUBE, 0);
    TB_TEST_REQUIRE_UINT(
        tb_rhi_texture_create(tb_renderer_device(opened.renderer),
                              TB_TEMPORARY(tb_rhi_texture_desc, .kind = TB_RHI_TEXTURE_CUBE,
                                           .format = TB_RHI_FORMAT_R16G16B16A16_FLOAT,
                                           .width = DRAWN_SIDE, .height = DRAWN_SIDE, .layers = 6,
                                           .usage = TB_RHI_TEXTURE_SAMPLED, .name = "drawn sky"),
                              &faces, NULL),
        ==, TB_RHI_OK);
    sky = tb_texture_from_rhi(opened.renderer, faces);
    for (size_t index = 0; index < TB_TEST_COUNT_OF(grays); index++)
    {
        const float given = grays[index] * (1.0f + SHARE_REFLECTED);
        const uint32_t expected = display_rgb(given, given, given) & 0xFFu;
        fill_cube(&opened, faces, state, grays[index]);
        state = TB_RHI_STATE_SHADER_READ;
        tb_renderer_set_sky(opened.renderer,
                            TB_TEMPORARY(tb_sky, .kind = TB_SKY_CUBE, .cube = sky));
        const uint32_t shown = middle_lit(&opened, cube);
        TB_TEST_CONTEXT("sky %u: %u, not %u", (unsigned)index, shown, expected);
        TB_TEST_EXPECT(abs((int)shown - (int)expected) <= 3);
    }
    tb_renderer_set_sky(opened.renderer, NULL);
    tb_texture_destroy(opened.renderer, sky);
    tb_rhi_texture_destroy(tb_renderer_device(opened.renderer), faces);
    tb_mesh_destroy(opened.renderer, cube);
    close_screen(&opened);
}

TB_TEST(sky_frame, a_sky_drawn_again_lights_anew_once_set_on_d3d12)
{
    golden_draw_on(TB_RHI_BACKEND_D3D12, a_sky_drawn_again_lights_anew_once_set_case);
}

TB_TEST(sky_frame, a_sky_drawn_again_lights_anew_once_set_on_d3d11)
{
    golden_draw_on(TB_RHI_BACKEND_D3D11, a_sky_drawn_again_lights_anew_once_set_case);
}

TB_TEST(sky_frame, a_sky_drawn_again_lights_anew_once_set_on_opengl)
{
    golden_draw_on(TB_RHI_BACKEND_OPENGL, a_sky_drawn_again_lights_anew_once_set_case);
}

TB_TEST(sky_frame, a_sky_drawn_again_lights_anew_once_set_on_vulkan)
{
    golden_draw_on(TB_RHI_BACKEND_VULKAN, a_sky_drawn_again_lights_anew_once_set_case);
}

TB_TEST(sky_frame, a_sky_drawn_again_lights_anew_once_set_on_metal)
{
    golden_draw_on(TB_RHI_BACKEND_METAL, a_sky_drawn_again_lights_anew_once_set_case);
}

TB_TEST(sky_frame, a_sky_drawn_again_lights_anew_once_set_on_software)
{
    golden_draw_on(TB_RHI_BACKEND_SOFTWARE, a_sky_drawn_again_lights_anew_once_set_case);
}

/* A scene lit by a cube map is lit the same on the device it is moved to, and on the
 * first again: the light is filtered anew on each. */
TB_TEST(sky_frame, a_cube_map_lights_the_same_after_a_switch_of_device)
{
    enum
    {
        FACE = 32
    };
    static const tb_rhi_backend route[2] = {TB_RHI_BACKEND_D3D11, TB_RHI_BACKEND_D3D12};
    const size_t size = (size_t)FACE * FACE * 4u * 6u;
    screen opened = {0};
    tb_light light = TB_LIGHT_INIT;
    uint8_t *pixels = NULL;
    tb_texture *map = NULL;
    tb_mesh *cube = NULL;
    uint32_t before = 0;

    golden_use(TB_RHI_BACKEND_D3D12);
    tb_vfs *const vfs = tb_vfs_create(NULL);
    open_screen(&opened);
    TB_TEST_REQUIRE_UINT(tb_vfs_mount_directory(vfs, "", 0, TB_TEST_SHADER_DIRECTORY, 0), ==,
                         TB_VFS_OK);
    tb_renderer_set_quality(
        opened.renderer, TB_TEMPORARY(tb_renderer_quality, .render_scale = 1.0f, .max_lights = 16));
    light.intensity = 0.0f;
    TB_TEST_REQUIRE(tb_renderer_add_light(opened.renderer, &light).id != 0);
    cube = tb_mesh_create_shape(opened.renderer, TB_MESH_CUBE, 0);
    pixels = (uint8_t *)tb_malloc(size);
    memset(pixels, UINT8_MAX, size);
    map = tb_texture_create_cube(opened.renderer,
                                 TB_TEMPORARY(tb_texture_desc, .width = FACE, .height = FACE),
                                 pixels, size);
    tb_free(pixels);
    tb_renderer_set_sky(opened.renderer, TB_TEMPORARY(tb_sky, .kind = TB_SKY_CUBE, .cube = map));
    before = middle_lit(&opened, cube);
    TB_TEST_EXPECT(before > 200u);
    for (size_t index = 0; index < TB_TEST_COUNT_OF(route); index++)
    {
        const tb_rhi_device_options options = {
            .backend = route[index], .adapter = TB_RHI_ADAPTER_SOFTWARE, .validation = true};
        tb_rhi_error error = TB_RHI_ERROR_INIT;
        TB_TEST_CONTEXT("switch %u", (unsigned)index);
        TB_TEST_REQUIRE_UINT(tb_renderer_switch_device(opened.renderer, &options, vfs, &error), ==,
                             TB_RHI_OK);
        const uint32_t after = middle_lit(&opened, cube);
        TB_TEST_EXPECT(abs((int)after - (int)before) <= 1);
    }
    tb_renderer_set_sky(opened.renderer, NULL);
    tb_texture_destroy(opened.renderer, map);
    tb_mesh_destroy(opened.renderer, cube);
    close_screen(&opened);
    tb_vfs_destroy(vfs);
}

/* A panorama of green twice as bright as white above, and dim orange below,
 * written as a Radiance file: a scanline's four bytes a pixel. */
static size_t write_panorama(uint8_t *file, size_t capacity)
{
    static const uint8_t above[4] = {0, 128, 0, 130};
    static const uint8_t below[4] = {128, 64, 0, 128};
    size_t length =
        tb_fmt_buffer((char *)file, capacity, "#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n-Y 8 +X 16\n");

    for (size_t pixel = 0; pixel < 128; pixel++)
    {
        memcpy(&file[length], pixel < 64 ? above : below, 4);
        length += 4u;
    }
    return length;
}

/* A sky from a file keeps light over 1, on each backend, and is where
 * the panorama has it. */
static void a_panorama_lights_past_white_case(void)
{
    static char root[32768];
    static char path[33000];
    uint8_t file[1024] = {0};
    screen opened = {0};
    tb_sky_image image = TB_ZERO;
    tb_bitmap_error error = TB_ZERO;

    open_screen(&opened);
    TB_TEST_REQUIRE_UINT(tb_fs_temp_directory(TB_LITERAL(tb_path_view){0}, root, sizeof(root)), ==,
                         TB_FS_OK);
    (void)tb_fmt_buffer(path, sizeof(path), "%s/sky.hdr", root);
    TB_TEST_REQUIRE_UINT(tb_fs_write_file(TB_LITERAL(tb_path_view){path, tb_str_length(path)}, file,
                                          write_panorama(file, sizeof(file))),
                         ==, TB_FS_OK);
    TB_TEST_REQUIRE_UINT(tb_sky_load(opened.renderer, NULL, path,
                                     TB_TEMPORARY(tb_sky_load_options, .side = 16), &image, &error),
                         ==, TB_BITMAP_OK);
    TB_TEST_EXPECT(!image.has_sun);
    tb_renderer_set_sky(opened.renderer, &image.sky);
    tb_camera camera = camera_turned(TB_LITERAL(tb_vec3){1, 0, 0}, TB_PI * 0.5f);
    uint32_t color = middle_of(&opened, &camera, NULL);
    TB_TEST_CONTEXT("up: %06X", (unsigned)color);
    TB_TEST_EXPECT(near_color(color, display_rgb(0.0f, 2.0f, 0.0f), 2));
    camera = camera_turned(TB_LITERAL(tb_vec3){1, 0, 0}, -TB_PI * 0.5f);
    color = middle_of(&opened, &camera, NULL);
    TB_TEST_CONTEXT("down: %06X", (unsigned)color);
    TB_TEST_EXPECT(near_color(color, display_rgb(0.5f, 0.25f, 0.0f), 2));
    tb_renderer_set_sky(opened.renderer, NULL);
    tb_sky_unload(opened.renderer, &image);
    TB_TEST_EXPECT(image.cube == NULL);
    (void)tb_fs_remove(TB_LITERAL(tb_path_view){path, tb_str_length(path)});
    (void)tb_fs_remove(TB_LITERAL(tb_path_view){root, tb_str_length(root)});
    close_screen(&opened);
}

TB_TEST(sky_frame, a_panorama_lights_past_white_on_d3d12)
{
    golden_draw_on(TB_RHI_BACKEND_D3D12, a_panorama_lights_past_white_case);
}

TB_TEST(sky_frame, a_panorama_lights_past_white_on_d3d11)
{
    golden_draw_on(TB_RHI_BACKEND_D3D11, a_panorama_lights_past_white_case);
}

TB_TEST(sky_frame, a_panorama_lights_past_white_on_opengl)
{
    golden_draw_on(TB_RHI_BACKEND_OPENGL, a_panorama_lights_past_white_case);
}

TB_TEST(sky_frame, a_panorama_lights_past_white_on_vulkan)
{
    golden_draw_on(TB_RHI_BACKEND_VULKAN, a_panorama_lights_past_white_case);
}

TB_TEST(sky_frame, a_panorama_lights_past_white_on_metal)
{
    golden_draw_on(TB_RHI_BACKEND_METAL, a_panorama_lights_past_white_case);
}

TB_TEST(sky_frame, a_panorama_lights_past_white_on_software)
{
    golden_draw_on(TB_RHI_BACKEND_SOFTWARE, a_panorama_lights_past_white_case);
}
