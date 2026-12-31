/* Materials, on every backend: a texture's texels land where they should on a quad facing
 * the camera, its mip chain averages in linear light, and a normal map's up is up. */
#include "badger/canvas.h"
#include "badger/light.h"
#include "badger/log.h"
#include "badger/material.h"
#include "badger/memory.h"
#include "badger/window.h"
#include "engine_test.h"

#include "badger/test.h"
#include "display_color.h"
#include "golden.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

typedef struct screen
{
    tb_window_system *system;
    tb_window *window;
    tb_renderer *renderer;
    tb_mesh *quad;
    tb_log *log;
} screen;

/* What validation warns of fails the case: uploads, mip levels and draws
 * that break D3D12's rules show here even where the pixels come out right. */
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

/* A quad from -1 to 1 in X and Y, facing +Z, its texture's top left at its
 * top left. */
static tb_mesh *make_quad(tb_renderer *renderer)
{
    static const tb_mesh_vertex vertices[4] = {{{-1, 1, 0}, {0, 0, 1}, {0, 0}},
                                               {{1, 1, 0}, {0, 0, 1}, {1, 0}},
                                               {{-1, -1, 0}, {0, 0, 1}, {0, 1}},
                                               {{1, -1, 0}, {0, 0, 1}, {1, 1}}};
    static const uint32_t indices[6] = {0, 2, 1, 1, 2, 3};

    return tb_mesh_create(renderer, vertices, 4, indices, 6);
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
                         TB_TEMPORARY(tb_window_options, .title = "materials", .width = 160,
                                      .height = 120, .fixed_size = true),
                         &opened->window, NULL),
        ==, TB_WINDOW_OK);
    opened->log = tb_engine_test_log("test.material", hear, NULL);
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
    opened->quad = make_quad(opened->renderer);
}

static void close_screen(screen *opened)
{
    tb_mesh_destroy(opened->renderer, opened->quad);
    tb_renderer_destroy(opened->renderer);
    (void)tb_log_shutdown();
    tb_window_destroy(opened->window);
    tb_window_system_close(opened->system);
}

/* Draw quads with materials, through an orthographic camera that shows
 * from -1 to 1 down: each quad fills the view's height. */
static const uint8_t *draw_quads(screen *opened, const tb_material *const *materials,
                                 const tb_mat4 *transforms, size_t count, uint32_t *width,
                                 uint32_t *height)
{
    const tb_camera camera = tb_camera_orthographic(2.0f);
    const uint8_t *pixels = NULL;

    tb_renderer_capture_next_frame(opened->renderer);
    TB_TEST_REQUIRE(
        tb_renderer_begin_frame(opened->renderer, &camera, TB_LITERAL(tb_vec4){0, 0, 0, 1}));
    for (size_t index = 0; index < count; index++)
    {
        tb_renderer_set_object(opened->renderer, index + 1u);
        tb_renderer_draw_mesh_material(opened->renderer, opened->quad, transforms[index],
                                       materials[index]);
    }
    TB_TEST_REQUIRE_UINT(tb_renderer_end_frame(opened->renderer), ==, TB_RHI_OK);
    pixels = tb_renderer_captured(opened->renderer, width, height);
    TB_TEST_REQUIRE(pixels != NULL);
    return pixels;
}

/* One channel of a pixel, 0 blue, 1 green, 2 red. */
static int channel_at(const uint8_t *pixels, uint32_t width, uint32_t x, uint32_t y, int channel)
{
    return pixels[((size_t)y * width + x) * 4u + (size_t)channel];
}

/* Whether a pixel is a color, each channel within a tolerance. */
static bool pixel_near(const uint8_t *pixels, uint32_t width, uint32_t x, uint32_t y, int red,
                       int green, int blue, int tolerance)
{
    return abs(channel_at(pixels, width, x, y, 2) - red) <= tolerance &&
           abs(channel_at(pixels, width, x, y, 1) - green) <= tolerance &&
           abs(channel_at(pixels, width, x, y, 0) - blue) <= tolerance;
}

/* A 4 by 4 texture, unlit, on a quad facing the camera: each texel covers a
 * quarter of the quad each way, its top left at the quad's top left. A
 * checkerboard of white and black, its corners marked: red at the top
 * left, green at the top right, blue at the bottom left. */
static void texels_land_where_they_should_case(void)
{
    screen opened = {0};
    uint8_t texels[4 * 4 * 4] = {0};
    tb_texture *texture = NULL;
    tb_material *material = NULL;
    tb_material_desc desc = TB_MATERIAL_DESC_INIT;
    const tb_mat4 transform = tb_mat4_identity();
    const uint8_t *pixels = NULL;
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t left = 0;
    uint32_t texel = 0;
    /* Each channel of 255 in sRGB is 1 in linear light, which the output
     * transform shows a little darker. A pixel's middle may miss its texel's
     * by half a pixel at some sizes of the view, so that bilinear filtering
     * brings in up to a sixtieth of each neighbor, and the output
     * transform's toe raises a black that took a little white a long way:
     * the tolerance is what 0.05 in linear light shows as. */
    const int white = display_channel(1.0f);
    const int near = display_channel(0.05f);

    open_screen(&opened);
    tb_image_fill_checkerboard(texels, sizeof(texels), 4, 4, 1, TB_LITERAL(tb_vec4){1, 1, 1, 1},
                               TB_LITERAL(tb_vec4){0, 0, 0, 1});
    texels[0] = 255; /* the top left, red */
    texels[1] = 0;
    texels[2] = 0;
    texels[3 * 4 + 0] = 0; /* the top right, green */
    texels[3 * 4 + 1] = 255;
    texels[3 * 4 + 2] = 0;
    texels[12 * 4 + 0] = 0; /* the bottom left, blue */
    texels[12 * 4 + 1] = 0;
    texels[12 * 4 + 2] = 255;
    texture =
        tb_texture_create(opened.renderer, TB_TEMPORARY(tb_texture_desc, .width = 4, .height = 4),
                          texels, sizeof(texels));
    desc.base_color = texture;
    desc.unlit = true;
    material = tb_material_create(opened.renderer, &desc);
    pixels = draw_quads(&opened, TB_TEMPORARY_ARRAY(const tb_material *, material), &transform, 1,
                        &width, &height);
    /* The quad is as wide as it is high, in the middle of the view. */
    left = (width - height) / 2u;
    texel = height / 4u;
    for (uint32_t row = 0; row < 4; row++)
    {
        for (uint32_t column = 0; column < 4; column++)
        {
            const uint32_t x = left + texel * column + texel / 2u;
            const uint32_t y = texel * row + texel / 2u;
            const int expected = (row + column) % 2u == 0 ? white : 0;
            TB_TEST_CONTEXT("texel %u, %u", column, row);
            if (row == 0 && column == 0)
            {
                TB_TEST_EXPECT(pixel_near(pixels, width, x, y, white, 0, 0, near));
            }
            else if (row == 0 && column == 3)
            {
                TB_TEST_EXPECT(pixel_near(pixels, width, x, y, 0, white, 0, near));
            }
            else if (row == 3 && column == 0)
            {
                TB_TEST_EXPECT(pixel_near(pixels, width, x, y, 0, 0, white, near));
            }
            else
            {
                TB_TEST_EXPECT(pixel_near(pixels, width, x, y, expected, expected, expected, near));
            }
        }
    }
    /* Outside the quad: the clear color. */
    TB_TEST_EXPECT(pixel_near(pixels, width, left / 2u, height / 2u, 0, 0, 0, 0));
    tb_material_destroy(opened.renderer, material);
    tb_texture_destroy(opened.renderer, texture);
    close_screen(&opened);
}

TB_TEST(material_frame, texels_land_where_they_should_on_d3d12)
{
    golden_draw_on(TB_RHI_BACKEND_D3D12, texels_land_where_they_should_case);
}

TB_TEST(material_frame, texels_land_where_they_should_on_d3d11)
{
    golden_draw_on(TB_RHI_BACKEND_D3D11, texels_land_where_they_should_case);
}

TB_TEST(material_frame, texels_land_where_they_should_on_opengl)
{
    golden_draw_on(TB_RHI_BACKEND_OPENGL, texels_land_where_they_should_case);
}

TB_TEST(material_frame, texels_land_where_they_should_on_vulkan)
{
    golden_draw_on(TB_RHI_BACKEND_VULKAN, texels_land_where_they_should_case);
}

TB_TEST(material_frame, texels_land_where_they_should_on_metal)
{
    golden_draw_on(TB_RHI_BACKEND_METAL, texels_land_where_they_should_case);
}

TB_TEST(material_frame, texels_land_where_they_should_on_software)
{
    golden_draw_on(TB_RHI_BACKEND_SOFTWARE, texels_land_where_they_should_case);
}

/* A checkerboard of single black and white texels, tiled so that many
 * texels fall in each pixel, is sampled from its smaller levels: an even
 * gray. The levels average in linear light, so the gray is half of white
 * in linear (177 once the output transform shows it); averaged in sRGB it
 * would be about a fifth of white in linear (117). */
static void mip_levels_average_in_linear_light_case(void)
{
    enum
    {
        SIZE = 64
    };
    screen opened = {0};
    uint8_t *texels = NULL;
    tb_texture *texture = NULL;
    tb_material *material = NULL;
    tb_material_desc desc = TB_MATERIAL_DESC_INIT;
    const tb_mat4 transform = tb_mat4_identity();
    const uint8_t *pixels = NULL;
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t mips = 0;

    open_screen(&opened);
    texels = (uint8_t *)tb_malloc((size_t)SIZE * SIZE * 4u);
    tb_image_fill_checkerboard(texels, (size_t)SIZE * SIZE * 4u, SIZE, SIZE, 1,
                               TB_LITERAL(tb_vec4){1, 1, 1, 1}, TB_LITERAL(tb_vec4){0, 0, 0, 1});
    texture = tb_texture_create(opened.renderer,
                                TB_TEMPORARY(tb_texture_desc, .width = SIZE, .height = SIZE),
                                texels, (size_t)SIZE * SIZE * 4u);
    tb_texture_size(texture, &width, &height, &mips);
    TB_TEST_EXPECT_UINT(mips, ==, 7);
    desc.base_color = texture;
    desc.unlit = true;
    desc.uv_scale = TB_LITERAL(tb_vec2){16, 16};
    material = tb_material_create(opened.renderer, &desc);
    pixels = draw_quads(&opened, TB_TEMPORARY_ARRAY(const tb_material *, material), &transform, 1,
                        &width, &height);
    for (uint32_t y = height / 4u; y < height * 3u / 4u; y += height / 8u)
    {
        const uint32_t x = width / 2u - height / 4u + y / 2u;
        TB_TEST_CONTEXT("pixel %u, %u", x, y);
        const int gray = display_channel(0.5f);
        TB_TEST_EXPECT(pixel_near(pixels, width, x, y, gray, gray, gray, 12));
    }
    tb_material_destroy(opened.renderer, material);
    tb_texture_destroy(opened.renderer, texture);
    tb_free(texels);
    close_screen(&opened);
}

TB_TEST(material_frame, mip_levels_average_in_linear_light_on_d3d12)
{
    golden_draw_on(TB_RHI_BACKEND_D3D12, mip_levels_average_in_linear_light_case);
}

TB_TEST(material_frame, mip_levels_average_in_linear_light_on_d3d11)
{
    golden_draw_on(TB_RHI_BACKEND_D3D11, mip_levels_average_in_linear_light_case);
}

TB_TEST(material_frame, mip_levels_average_in_linear_light_on_opengl)
{
    golden_draw_on(TB_RHI_BACKEND_OPENGL, mip_levels_average_in_linear_light_case);
}

TB_TEST(material_frame, mip_levels_average_in_linear_light_on_vulkan)
{
    golden_draw_on(TB_RHI_BACKEND_VULKAN, mip_levels_average_in_linear_light_case);
}

TB_TEST(material_frame, mip_levels_average_in_linear_light_on_metal)
{
    golden_draw_on(TB_RHI_BACKEND_METAL, mip_levels_average_in_linear_light_case);
}

TB_TEST(material_frame, mip_levels_average_in_linear_light_on_software)
{
    golden_draw_on(TB_RHI_BACKEND_SOFTWARE, mip_levels_average_in_linear_light_case);
}

/* A normal map's +Y is up in the image: a quad whose normals lean up, lit
 * from above, is brighter than one whose normals lean down, and a flat one
 * is between. */
static void a_normal_maps_up_is_up_case(void)
{
    static const uint8_t up[4] = {128, 218, 218, 255};
    static const uint8_t down[4] = {128, 38, 218, 255};
    screen opened = {0};
    tb_texture *leaning_up = NULL;
    tb_texture *leaning_down = NULL;
    tb_material *materials[3] = {0};
    tb_material_desc desc = TB_MATERIAL_DESC_INIT;
    const tb_mat4 transforms[3] = {
        tb_mat4_from_trs(TB_LITERAL(tb_vec3){-0.9f, 0, 0}, tb_quat_identity(),
                         TB_LITERAL(tb_vec3){0.3f, 0.3f, 1}),
        tb_mat4_from_trs(TB_LITERAL(tb_vec3){0, 0, 0}, tb_quat_identity(),
                         TB_LITERAL(tb_vec3){0.3f, 0.3f, 1}),
        tb_mat4_from_trs(TB_LITERAL(tb_vec3){0.9f, 0, 0}, tb_quat_identity(),
                         TB_LITERAL(tb_vec3){0.3f, 0.3f, 1})};
    const uint8_t *pixels = NULL;
    uint32_t width = 0;
    uint32_t height = 0;
    int brightness[3] = {0};

    open_screen(&opened);
    leaning_up = tb_texture_create(
        opened.renderer,
        TB_TEMPORARY(tb_texture_desc, .width = 1, .height = 1, .content = TB_TEXTURE_NORMAL), up,
        sizeof(up));
    leaning_down = tb_texture_create(
        opened.renderer,
        TB_TEMPORARY(tb_texture_desc, .width = 1, .height = 1, .content = TB_TEXTURE_NORMAL), down,
        sizeof(down));
    desc.normal = leaning_up;
    materials[0] = tb_material_create(opened.renderer, &desc);
    desc.normal = NULL;
    materials[1] = tb_material_create(opened.renderer, &desc);
    desc.normal = leaning_down;
    materials[2] = tb_material_create(opened.renderer, &desc);
    pixels =
        draw_quads(&opened, (const tb_material *const *)materials, transforms, 3, &width, &height);
    for (int quad = 0; quad < 3; quad++)
    {
        /* The middle of each quad: -0.9, 0 and 0.9 across, of a view
         * height / 2 pixels a unit. */
        const float unit = (float)height * 0.5f;
        const uint32_t x = (uint32_t)((float)width * 0.5f + ((float)quad - 1.0f) * 0.9f * unit);
        brightness[quad] = channel_at(pixels, width, x, height / 2u, 1);
    }
    TB_TEST_EXPECT_INT(brightness[0], >, brightness[1] + 20);
    TB_TEST_EXPECT_INT(brightness[1], >, brightness[2] + 20);
    for (int index = 0; index < 3; index++)
    {
        tb_material_destroy(opened.renderer, materials[index]);
    }
    tb_texture_destroy(opened.renderer, leaning_up);
    tb_texture_destroy(opened.renderer, leaning_down);
    close_screen(&opened);
}

TB_TEST(material_frame, a_normal_maps_up_is_up_on_d3d12)
{
    golden_draw_on(TB_RHI_BACKEND_D3D12, a_normal_maps_up_is_up_case);
}

TB_TEST(material_frame, a_normal_maps_up_is_up_on_d3d11)
{
    golden_draw_on(TB_RHI_BACKEND_D3D11, a_normal_maps_up_is_up_case);
}

TB_TEST(material_frame, a_normal_maps_up_is_up_on_opengl)
{
    golden_draw_on(TB_RHI_BACKEND_OPENGL, a_normal_maps_up_is_up_case);
}

TB_TEST(material_frame, a_normal_maps_up_is_up_on_vulkan)
{
    golden_draw_on(TB_RHI_BACKEND_VULKAN, a_normal_maps_up_is_up_case);
}

TB_TEST(material_frame, a_normal_maps_up_is_up_on_metal)
{
    golden_draw_on(TB_RHI_BACKEND_METAL, a_normal_maps_up_is_up_case);
}

TB_TEST(material_frame, a_normal_maps_up_is_up_on_software)
{
    golden_draw_on(TB_RHI_BACKEND_SOFTWARE, a_normal_maps_up_is_up_case);
}

/* What a material says of its sides, its cutouts and its own light, each on
 * a small quad of a row. */
enum
{
    ROW_PLAIN,
    ROW_BEHIND,          /* one side, seen from behind: nothing */
    ROW_TWO_SIDED,       /* two sides, seen from behind: lit as from the front */
    ROW_MIRRORED,        /* one side, mirrored: its front is still its front */
    ROW_MIRRORED_BEHIND, /* and its back still its back */
    ROW_CUT,             /* its left half cut out */
    ROW_EMISSIVE,        /* black, giving green light */
    ROW_OCCLUDED,        /* no light from the sky */
    ROW_TILTED_UP,       /* leaning back, toward the light from above */
    ROW_TILTED_DOWN,     /* leaning forward, away from it */
    ROW_COUNT
};

static void sides_cutouts_and_light_case(void)
{
    static const uint8_t halves[2 * 4] = {255, 255, 255, 0, 255, 255, 255, 255};
    static const uint8_t dark[4] = {0, 0, 0, 255};
    const float spacing = 0.26f;
    const tb_quat around = tb_quat_from_axis_angle(TB_LITERAL(tb_vec3){0, 1, 0}, TB_PI);
    screen opened = {0};
    tb_texture *cut = NULL;
    tb_texture *occlusion = NULL;
    tb_material *materials[ROW_COUNT] = {0};
    tb_mat4 transforms[ROW_COUNT] = TB_ZERO;
    uint32_t across[ROW_COUNT] = {0};
    const uint8_t *pixels = NULL;
    uint32_t width = 0;
    uint32_t height = 0;

    open_screen(&opened);
    cut = tb_texture_create(
        opened.renderer, TB_TEMPORARY(tb_texture_desc, .width = 2, .height = 1, .no_mipmaps = true),
        halves, sizeof(halves));
    occlusion = tb_texture_create(
        opened.renderer,
        TB_TEMPORARY(tb_texture_desc, .width = 1, .height = 1, .content = TB_TEXTURE_DATA), dark,
        sizeof(dark));
    for (int index = 0; index < ROW_COUNT; index++)
    {
        const bool turned =
            index == ROW_BEHIND || index == ROW_TWO_SIDED || index == ROW_MIRRORED_BEHIND;
        const bool mirrored = index == ROW_MIRRORED || index == ROW_MIRRORED_BEHIND;
        tb_material_desc desc = TB_MATERIAL_DESC_INIT;
        desc.double_sided = index == ROW_TWO_SIDED;
        if (index == ROW_CUT)
        {
            desc.base_color = cut;
            desc.alpha_cutoff = 0.5f;
        }
        if (index == ROW_EMISSIVE)
        {
            desc.base_color_factor = TB_LITERAL(tb_vec4){0, 0, 0, 1};
            desc.emissive_factor = TB_LITERAL(tb_vec3){0, 1, 0};
        }
        desc.occlusion = index == ROW_OCCLUDED ? occlusion : NULL;
        materials[index] = tb_material_create(opened.renderer, &desc);
        float lean = index == ROW_TILTED_UP ? -0.6f : 0.0f;
        lean = index == ROW_TILTED_DOWN ? 0.6f : lean;
        const tb_quat facing =
            turned ? around : tb_quat_from_axis_angle(TB_LITERAL(tb_vec3){1, 0, 0}, lean);
        transforms[index] =
            tb_mat4_from_trs(TB_LITERAL(tb_vec3){((float)index - 4.5f) * spacing, 0, 0}, facing,
                             TB_LITERAL(tb_vec3){mirrored ? -0.1f : 0.1f, 0.1f, 0.1f});
    }
    pixels = draw_quads(&opened, (const tb_material *const *)materials, transforms, ROW_COUNT,
                        &width, &height);
    for (int index = 0; index < ROW_COUNT; index++)
    {
        const float unit = (float)height * 0.5f;
        across[index] = (uint32_t)((float)width * 0.5f + ((float)index - 4.5f) * spacing * unit);
    }
    const uint32_t middle = height / 2u;
    const int plain = channel_at(pixels, width, across[ROW_PLAIN], middle, 1);
    TB_TEST_EXPECT_INT(plain, >, 100);
    TB_TEST_EXPECT(pixel_near(pixels, width, across[ROW_BEHIND], middle, 0, 0, 0, 1));
    TB_TEST_EXPECT(
        pixel_near(pixels, width, across[ROW_TWO_SIDED], middle, plain, plain, plain, 2));
    TB_TEST_EXPECT(pixel_near(pixels, width, across[ROW_MIRRORED], middle, plain, plain, plain, 2));
    TB_TEST_EXPECT(pixel_near(pixels, width, across[ROW_MIRRORED_BEHIND], middle, 0, 0, 0, 1));
    /* A quad is a tenth of the view's height from its middle to its edge. */
    const uint32_t half = height / 40u;
    TB_TEST_EXPECT(pixel_near(pixels, width, across[ROW_CUT] - half, middle, 0, 0, 0, 1));
    TB_TEST_EXPECT(
        pixel_near(pixels, width, across[ROW_CUT] + half, middle, plain, plain, plain, 2));
    const int green = channel_at(pixels, width, across[ROW_EMISSIVE], middle, 1);
    TB_TEST_EXPECT_INT(abs(green - display_channel(1.0f)), <=, 6);
    TB_TEST_EXPECT_INT(channel_at(pixels, width, across[ROW_EMISSIVE], middle, 2), <, green / 2);
    TB_TEST_EXPECT_INT(channel_at(pixels, width, across[ROW_OCCLUDED], middle, 1), <, plain - 4);
    TB_TEST_EXPECT_INT(channel_at(pixels, width, across[ROW_OCCLUDED], middle, 1), >, plain / 2);
    TB_TEST_EXPECT_INT(channel_at(pixels, width, across[ROW_TILTED_UP], middle, 1), >, plain + 5);
    TB_TEST_EXPECT_INT(channel_at(pixels, width, across[ROW_TILTED_DOWN], middle, 1), <, plain - 5);
    for (int index = 0; index < ROW_COUNT; index++)
    {
        tb_material_destroy(opened.renderer, materials[index]);
    }
    tb_texture_destroy(opened.renderer, cut);
    tb_texture_destroy(opened.renderer, occlusion);
    close_screen(&opened);
}

TB_TEST(material_frame, sides_cutouts_and_light_are_the_materials_on_d3d12)
{
    golden_draw_on(TB_RHI_BACKEND_D3D12, sides_cutouts_and_light_case);
}

TB_TEST(material_frame, sides_cutouts_and_light_are_the_materials_on_d3d11)
{
    golden_draw_on(TB_RHI_BACKEND_D3D11, sides_cutouts_and_light_case);
}

TB_TEST(material_frame, sides_cutouts_and_light_are_the_materials_on_opengl)
{
    golden_draw_on(TB_RHI_BACKEND_OPENGL, sides_cutouts_and_light_case);
}

TB_TEST(material_frame, sides_cutouts_and_light_are_the_materials_on_vulkan)
{
    golden_draw_on(TB_RHI_BACKEND_VULKAN, sides_cutouts_and_light_case);
}

TB_TEST(material_frame, sides_cutouts_and_light_are_the_materials_on_metal)
{
    golden_draw_on(TB_RHI_BACKEND_METAL, sides_cutouts_and_light_case);
}

TB_TEST(material_frame, sides_cutouts_and_light_are_the_materials_on_software)
{
    golden_draw_on(TB_RHI_BACKEND_SOFTWARE, sides_cutouts_and_light_case);
}

/* A material of a color, unlit, solid or seen through. */
static tb_material *make_color(tb_renderer *renderer, tb_vec4 color, bool blended)
{
    tb_material_desc desc = TB_MATERIAL_DESC_INIT;

    desc.base_color_factor = color;
    desc.unlit = true;
    desc.blended = blended;
    return tb_material_create(renderer, &desc);
}

/* What is seen through is blended in linear light over what is solid and over
 * what is seen through behind it, whatever order the draws came in, and is
 * hidden by what is solid in front of it. */
static void what_is_seen_through_is_blended_back_to_front_case(void)
{
    screen opened = {0};
    const uint8_t *pixels = NULL;
    uint32_t width = 0;
    uint32_t height = 0;

    open_screen(&opened);
    tb_material *const red = make_color(opened.renderer, TB_LITERAL(tb_vec4){1, 0, 0, 0.5f}, true);
    tb_material *const green =
        make_color(opened.renderer, TB_LITERAL(tb_vec4){0, 1, 0, 0.5f}, true);
    tb_material *const blue = make_color(opened.renderer, TB_LITERAL(tb_vec4){0, 0, 1, 1}, false);
    /* Nearest first: green over red, over blue on the left alone. */
    const tb_mat4 places[] = {tb_mat4_translation(TB_LITERAL(tb_vec3){0, 0, 0.2f}),
                              tb_mat4_translation(TB_LITERAL(tb_vec3){0, 0, 0.1f}),
                              tb_mat4_translation(TB_LITERAL(tb_vec3){-1, 0, 0})};
    const tb_mat4 behind[] = {tb_mat4_translation(TB_LITERAL(tb_vec3){0, 0, 0}),
                              tb_mat4_translation(TB_LITERAL(tb_vec3){0, 0, 0.1f})};

    pixels = draw_quads(&opened, TB_TEMPORARY_ARRAY(const tb_material *, green, red, blue), places,
                        3, &width, &height);
    TB_TEST_EXPECT(pixel_near(pixels, width, width / 2u + height / 4u, height / 2u,
                              display_channel(0.25f), display_channel(0.5f), 0, 3));
    TB_TEST_EXPECT(pixel_near(pixels, width, width / 2u - height / 4u, height / 2u,
                              display_channel(0.25f), display_channel(0.5f), display_channel(0.25f),
                              3));
    pixels = draw_quads(&opened, TB_TEMPORARY_ARRAY(const tb_material *, red, blue), behind, 2,
                        &width, &height);
    TB_TEST_EXPECT(
        pixel_near(pixels, width, width / 2u, height / 2u, 0, 0, display_channel(1.0f), 1));
    tb_material_destroy(opened.renderer, red);
    tb_material_destroy(opened.renderer, green);
    tb_material_destroy(opened.renderer, blue);
    close_screen(&opened);
}

TB_TEST(material_frame, what_is_seen_through_is_blended_back_to_front_on_d3d12)
{
    golden_draw_on(TB_RHI_BACKEND_D3D12, what_is_seen_through_is_blended_back_to_front_case);
}

TB_TEST(material_frame, what_is_seen_through_is_blended_back_to_front_on_d3d11)
{
    golden_draw_on(TB_RHI_BACKEND_D3D11, what_is_seen_through_is_blended_back_to_front_case);
}

TB_TEST(material_frame, what_is_seen_through_is_blended_back_to_front_on_opengl)
{
    golden_draw_on(TB_RHI_BACKEND_OPENGL, what_is_seen_through_is_blended_back_to_front_case);
}

TB_TEST(material_frame, what_is_seen_through_is_blended_back_to_front_on_vulkan)
{
    golden_draw_on(TB_RHI_BACKEND_VULKAN, what_is_seen_through_is_blended_back_to_front_case);
}

TB_TEST(material_frame, what_is_seen_through_is_blended_back_to_front_on_metal)
{
    golden_draw_on(TB_RHI_BACKEND_METAL, what_is_seen_through_is_blended_back_to_front_case);
}

TB_TEST(material_frame, what_is_seen_through_is_blended_back_to_front_on_software)
{
    golden_draw_on(TB_RHI_BACKEND_SOFTWARE, what_is_seen_through_is_blended_back_to_front_case);
}

/* The most any channel of two pictures differs by, within a rectangle. */
static int most_difference(const uint8_t *left, const uint8_t *right, uint32_t width,
                           tb_rhi_rect in)
{
    int most = 0;

    for (uint32_t y = (uint32_t)in.y; y < (uint32_t)in.y + in.height; y++)
    {
        for (uint32_t x = (uint32_t)in.x; x < (uint32_t)in.x + in.width; x++)
        {
            for (int channel = 0; channel < 3; channel++)
            {
                const int apart = abs(channel_at(left, width, x, y, channel) -
                                      channel_at(right, width, x, y, channel));
                most = apart > most ? apart : most;
            }
        }
    }
    return most;
}

/* Frames of a checkered quad that moves across the view, lit by a sun that a
 * solid quad beside it blocks from part of it: the last one, copied. */
static uint8_t *draw_checkers(screen *opened, bool blended, int frames, float step, uint32_t *width,
                              uint32_t *height)
{
    enum
    {
        SIZE = 32
    };
    uint8_t texels[SIZE * SIZE * 4] = {0};
    tb_material_desc desc = TB_MATERIAL_DESC_INIT;
    tb_light sun = TB_LIGHT_INIT;
    const uint8_t *pixels = NULL;

    tb_image_fill_checkerboard(texels, sizeof(texels), SIZE, SIZE, 4,
                               TB_LITERAL(tb_vec4){1, 1, 1, 1},
                               TB_LITERAL(tb_vec4){0.2f, 0.1f, 0.4f, 1});
    tb_texture *const checkers = tb_texture_create(
        opened->renderer, TB_TEMPORARY(tb_texture_desc, .width = SIZE, .height = SIZE), texels,
        sizeof(texels));
    desc.base_color = checkers;
    desc.roughness = 0.4f;
    desc.blended = blended;
    tb_material *const checkered = tb_material_create(opened->renderer, &desc);
    tb_material *const blocker =
        make_color(opened->renderer, TB_LITERAL(tb_vec4){1, 1, 1, 1}, false);
    sun.kind = TB_LIGHT_DIRECTIONAL;
    sun.direction = TB_LITERAL(tb_vec3){1, 0, -1};
    sun.casts_shadow = true;
    const tb_light_id light = tb_renderer_add_light(opened->renderer, &sun);
    for (int frame = 0; frame < frames; frame++)
    {
        const tb_mat4 places[] = {
            tb_mat4_translation(TB_LITERAL(tb_vec3){step * (float)frame, 0, 0}),
            tb_mat4_translation(TB_LITERAL(tb_vec3){-2.0f, 0, 0.5f})};
        pixels = draw_quads(opened, TB_TEMPORARY_ARRAY(const tb_material *, checkered, blocker),
                            places, 2, width, height);
    }
    const size_t bytes = (size_t)*width * *height * 4u;
    uint8_t *const kept = (uint8_t *)tb_malloc(bytes);
    memcpy(kept, pixels, bytes);
    tb_renderer_remove_light(opened->renderer, light);
    tb_material_destroy(opened->renderer, checkered);
    tb_material_destroy(opened->renderer, blocker);
    tb_texture_destroy(opened->renderer, checkers);
    return kept;
}

/* What is seen through, at an alpha of 1, is lit and shadowed as the same
 * surface solid is. */
static void what_is_seen_through_is_lit_as_what_is_solid_case(void)
{
    screen opened = {0};
    uint32_t width = 0;
    uint32_t height = 0;

    open_screen(&opened);
    tb_renderer_set_quality(opened.renderer,
                            TB_TEMPORARY(tb_renderer_quality, .render_scale = 1.0f,
                                         .max_lights = 256, .reflections = true,
                                         .shadow_size = 1024, .shadow_distance = 40.0f));
    uint8_t *const solid = draw_checkers(&opened, false, 1, 0.0f, &width, &height);
    uint8_t *const blended = draw_checkers(&opened, true, 1, 0.0f, &width, &height);
    const tb_rhi_rect all = {0, 0, width, height};
    const uint32_t left = (width - height) / 2u;
    TB_TEST_EXPECT_INT(most_difference(solid, blended, width, all), <=, 2);
    /* The left of the quad is in the shadow, and its right is not. */
    TB_TEST_EXPECT_INT(channel_at(blended, width, left + height / 16u, height / 16u, 1) + 20, <,
                       channel_at(blended, width, left + height * 9u / 16u, height / 16u, 1));
    tb_free(solid);
    tb_free(blended);
    close_screen(&opened);
}

TB_TEST(material_frame, what_is_seen_through_is_lit_as_what_is_solid_on_d3d12)
{
    golden_draw_on(TB_RHI_BACKEND_D3D12, what_is_seen_through_is_lit_as_what_is_solid_case);
}

TB_TEST(material_frame, what_is_seen_through_is_lit_as_what_is_solid_on_d3d11)
{
    golden_draw_on(TB_RHI_BACKEND_D3D11, what_is_seen_through_is_lit_as_what_is_solid_case);
}

TB_TEST(material_frame, what_is_seen_through_is_lit_as_what_is_solid_on_opengl)
{
    golden_draw_on(TB_RHI_BACKEND_OPENGL, what_is_seen_through_is_lit_as_what_is_solid_case);
}

TB_TEST(material_frame, what_is_seen_through_is_lit_as_what_is_solid_on_vulkan)
{
    golden_draw_on(TB_RHI_BACKEND_VULKAN, what_is_seen_through_is_lit_as_what_is_solid_case);
}

TB_TEST(material_frame, what_is_seen_through_is_lit_as_what_is_solid_on_metal)
{
    golden_draw_on(TB_RHI_BACKEND_METAL, what_is_seen_through_is_lit_as_what_is_solid_case);
}

TB_TEST(material_frame, what_is_seen_through_is_lit_as_what_is_solid_on_software)
{
    golden_draw_on(TB_RHI_BACKEND_SOFTWARE, what_is_seen_through_is_lit_as_what_is_solid_case);
}

/* Temporal anti-aliasing follows what is seen through where it is most of what
 * is seen, as it follows what is solid: it leaves no trail. */
TB_TEST(material_frame, what_is_seen_through_is_followed_as_it_moves)
{
    const tb_renderer_quality quality = {
        .render_scale = 1.0f, .temporal_aa = true, .max_lights = 256, .reflections = true};
    screen opened = {0};
    uint32_t width = 0;
    uint32_t height = 0;

    golden_use(TB_RHI_BACKEND_D3D12);
    open_screen(&opened);
    tb_renderer_set_quality(opened.renderer, &quality);
    uint8_t *const solid = draw_checkers(&opened, false, 16, 0.021f, &width, &height);
    /* A renderer of its own, so that both begin the same cycle of the jitter. */
    close_screen(&opened);
    open_screen(&opened);
    tb_renderer_set_quality(opened.renderer, &quality);
    uint8_t *const blended = draw_checkers(&opened, true, 16, 0.021f, &width, &height);
    /* Away from the quad's edges, whose depth only what is solid writes. */
    const tb_rhi_rect middle = {(int32_t)(width / 2u - height / 8u), (int32_t)(height / 4u),
                                height / 4u, height / 2u};
    TB_TEST_EXPECT_INT(most_difference(solid, blended, width, middle), <=, 6);
    tb_free(solid);
    tb_free(blended);
    close_screen(&opened);
}

/* Where rays trace the shadows of what is solid, what is seen through is still
 * shadowed, by the sun's map. */
TB_TEST(material_frame, what_is_seen_through_is_shadowed_where_rays_trace_the_rest)
{
    screen opened = {0};
    tb_renderer_capabilities capabilities = TB_ZERO;
    uint32_t width = 0;
    uint32_t height = 0;

    golden_use(TB_RHI_BACKEND_D3D12);
    open_screen(&opened);
    tb_renderer_capabilities_of(opened.renderer, &capabilities);
    if (!capabilities.ray_tracing)
    {
        close_screen(&opened);
        TB_TEST_SKIP("no rays here");
    }
    tb_renderer_set_quality(
        opened.renderer, TB_TEMPORARY(tb_renderer_quality, .render_scale = 1.0f, .max_lights = 256,
                                      .reflections = true, .shadow_size = 1024,
                                      .shadow_distance = 40.0f, .ray_shadows = true));
    uint8_t *const blended = draw_checkers(&opened, true, 1, 0.0f, &width, &height);
    const uint32_t left = (width - height) / 2u;
    TB_TEST_EXPECT_INT(channel_at(blended, width, left + height / 16u, height / 16u, 1) + 20, <,
                       channel_at(blended, width, left + height * 9u / 16u, height / 16u, 1));
    tb_free(blended);
    close_screen(&opened);
}

/* One side of what is seen through is seen, the same one when a transform
 * mirrors it, and both when its material has two: then the far faces are drawn
 * and the near ones, which for a flat quad is one or the other. */
TB_TEST(material_frame, what_is_seen_through_has_the_sides_its_material_says)
{
    const tb_mat4 front = tb_mat4_identity();
    const tb_mat4 behind =
        tb_mat4_rotation(tb_quat_from_axis_angle(TB_LITERAL(tb_vec3){0, 1, 0}, TB_PI));
    const tb_mat4 mirrored = tb_mat4_scaling(TB_LITERAL(tb_vec3){-1, 1, 1});
    screen opened = {0};
    tb_material_desc desc = TB_MATERIAL_DESC_INIT;
    uint32_t width = 0;
    uint32_t height = 0;

    golden_use(TB_RHI_BACKEND_D3D12);
    open_screen(&opened);
    desc.base_color_factor = TB_LITERAL(tb_vec4){1, 1, 1, 0.5f};
    desc.unlit = true;
    desc.blended = true;
    tb_material *const one = tb_material_create(opened.renderer, &desc);
    desc.double_sided = true;
    tb_material *const two = tb_material_create(opened.renderer, &desc);
    const struct
    {
        const tb_material *material;
        const tb_mat4 *transform;
        float shown;
    } cases[] = {{one, &front, 0.5f},
                 {one, &behind, 0.0f},
                 {one, &mirrored, 0.5f},
                 {two, &front, 0.5f},
                 {two, &behind, 0.5f}};
    for (size_t index = 0; index < sizeof(cases) / sizeof(cases[0]); index++)
    {
        TB_TEST_CONTEXT("case %zu", index);
        const int gray = cases[index].shown > 0.0f ? display_channel(cases[index].shown) : 0;
        const uint8_t *const pixels =
            draw_quads(&opened, &cases[index].material, cases[index].transform, 1, &width, &height);
        TB_TEST_EXPECT(pixel_near(pixels, width, width / 2u, height / 2u, gray, gray, gray, 2));
    }
    tb_material_destroy(opened.renderer, one);
    tb_material_destroy(opened.renderer, two);
    close_screen(&opened);
}

/* A wall of a red left half and a green right half, one meter behind a pane or
 * a block of glass that covers the view, seen straight on: the view's row
 * across the middle, at 160 places however many pixels it has. */
static void draw_through(screen *opened, const tb_material_desc *desc, float away,
                         uint8_t row[160 * 4])
{
    tb_material *const red = make_color(opened->renderer, TB_LITERAL(tb_vec4){1, 0, 0, 1}, false);
    tb_material *const green = make_color(opened->renderer, TB_LITERAL(tb_vec4){0, 1, 0, 1}, false);
    tb_material *const glass = tb_material_create(opened->renderer, desc);
    const tb_mat4 wide = tb_mat4_scaling(TB_LITERAL(tb_vec3){2, 2, 1});
    const tb_mat4 places[] = {
        tb_mat4_mul(tb_mat4_translation(TB_LITERAL(tb_vec3){-2, 0, -away}), wide),
        tb_mat4_mul(tb_mat4_translation(TB_LITERAL(tb_vec3){2, 0, -away}), wide), wide};
    uint32_t width = 0;
    uint32_t height = 0;
    const uint8_t *const pixels =
        draw_quads(opened, TB_TEMPORARY_ARRAY(const tb_material *, red, green, glass), places, 3,
                   &width, &height);

    for (uint32_t x = 0; x < 160u; x++)
    {
        const size_t at = (size_t)(height / 2u) * width + (2u * x + 1u) * width / 320u;
        memcpy(&row[(size_t)x * 4u], &pixels[at * 4u], 4u);
    }
    tb_material_destroy(opened->renderer, red);
    tb_material_destroy(opened->renderer, green);
    tb_material_destroy(opened->renderer, glass);
}

/* Where along a row green begins to be more than red. */
static uint32_t edge_of(const uint8_t row[160 * 4])
{
    uint32_t x = 0;

    while (x < 160u && row[x * 4u + 1u] <= row[x * 4u + 2u])
    {
        x++;
    }
    return x;
}

/* Glass shows what is behind it: whole through a pane, moved the way light
 * bends through a block that leans, blurred by a rough one, and tinted by how
 * far light went through it, which what is behind makes less. */
static void glass_bends_blurs_and_tints_case(void)
{
    screen opened = {0};
    tb_material_desc desc = TB_MATERIAL_DESC_INIT;
    uint8_t clear[160 * 4] = {0};
    uint8_t other[160 * 4] = {0};
    uint8_t leaning[4] = {0};

    open_screen(&opened);
    tb_renderer_set_ambient(opened.renderer, TB_LITERAL(tb_vec3){0, 0, 0},
                            TB_LITERAL(tb_vec3){0, 0, 0});
    const tb_light dark = {.kind = TB_LIGHT_POINT, .position = {50, 50, 50}, .range = 0.01f};
    (void)tb_renderer_add_light(opened.renderer, &dark);
    desc.roughness = 0.0f;
    desc.transmission = 1.0f;
    draw_through(&opened, &desc, 1.0f, clear);
    TB_TEST_EXPECT_UINT(edge_of(clear), ==, 80u);
    /* All but the 0.04 that glass reflects of what comes straight on. */
    TB_TEST_EXPECT_INT(abs((int)clear[40 * 4 + 2] - display_channel(0.96f)), <=, 3);
    TB_TEST_EXPECT_INT(clear[40 * 4 + 1], <=, 2);

    /* Normals that lean right by 45 degrees: light that goes left to right at
     * that angle to them bends toward them, to the left of straight on, by
     * tan(45 - asin(sin(45) / 1.5)) of the meter it goes. */
    leaning[0] = 218;
    leaning[1] = 128;
    leaning[2] = 218;
    leaning[3] = 255;
    tb_texture *const slope = tb_texture_create(
        opened.renderer,
        TB_TEMPORARY(tb_texture_desc, .width = 1, .height = 1, .content = TB_TEXTURE_NORMAL),
        leaning, 4);
    desc.normal = slope;
    desc.thickness = 10.0f;
    draw_through(&opened, &desc, 1.0f, other);
    const float bent = sinf(TB_PI / 4.0f - asinf(sinf(TB_PI / 4.0f) / 1.5f));
    TB_TEST_EXPECT_INT(abs((int)edge_of(other) - (int)(80.0f + 60.0f * bent)), <=, 2);
    /* The same slope as fine normals over a flat surface. */
    desc.normal = NULL;
    desc.detail_normal = slope;
    draw_through(&opened, &desc, 1.0f, other);
    TB_TEST_EXPECT_INT(abs((int)edge_of(other) - (int)(80.0f + 60.0f * bent)), <=, 2);
    desc.detail_normal = NULL;

    desc.thickness = 0.0f;
    desc.roughness = 0.5f;
    draw_through(&opened, &desc, 1.0f, other);
    TB_TEST_EXPECT_INT(clear[77 * 4 + 1], <=, 2);
    TB_TEST_EXPECT_INT(other[77 * 4 + 1], >, 20);

    /* Half of the light is left after a meter, and the wall is one away. */
    desc.roughness = 0.0f;
    desc.thickness = 10.0f;
    desc.attenuation_color = TB_LITERAL(tb_vec3){0.5f, 0.5f, 0.5f};
    desc.attenuation_distance = 1.0f;
    draw_through(&opened, &desc, 1.0f, other);
    TB_TEST_EXPECT_INT(abs((int)other[40 * 4 + 2] - display_channel(0.48f)), <=, 3);
    draw_through(&opened, &desc, 2.0f, other);
    TB_TEST_EXPECT_INT(abs((int)other[40 * 4 + 2] - display_channel(0.24f)), <=, 3);
    desc.thickness = 1.0f;
    draw_through(&opened, &desc, 2.0f, other);
    TB_TEST_EXPECT_INT(abs((int)other[40 * 4 + 2] - display_channel(0.48f)), <=, 3);
    tb_texture_destroy(opened.renderer, slope);
    close_screen(&opened);
}

TB_TEST(material_frame, glass_bends_blurs_and_tints_on_d3d12)
{
    golden_draw_on(TB_RHI_BACKEND_D3D12, glass_bends_blurs_and_tints_case);
}

TB_TEST(material_frame, glass_bends_blurs_and_tints_on_d3d11)
{
    golden_draw_on(TB_RHI_BACKEND_D3D11, glass_bends_blurs_and_tints_case);
}

TB_TEST(material_frame, glass_bends_blurs_and_tints_on_opengl)
{
    golden_draw_on(TB_RHI_BACKEND_OPENGL, glass_bends_blurs_and_tints_case);
}

TB_TEST(material_frame, glass_bends_blurs_and_tints_on_vulkan)
{
    golden_draw_on(TB_RHI_BACKEND_VULKAN, glass_bends_blurs_and_tints_case);
}

TB_TEST(material_frame, glass_bends_blurs_and_tints_on_metal)
{
    golden_draw_on(TB_RHI_BACKEND_METAL, glass_bends_blurs_and_tints_case);
}

TB_TEST(material_frame, glass_bends_blurs_and_tints_on_software)
{
    golden_draw_on(TB_RHI_BACKEND_SOFTWARE, glass_bends_blurs_and_tints_case);
}

/* A material's texture moves over its surface: half a texture along, what was
 * red is green. */
TB_TEST(material_frame, a_texture_moves_over_its_surface)
{
    /* Two texels of each, so that what is looked at is between two alike and
     * filters to their color wherever in a pixel its middle is. */
    static const uint8_t halves[] = {255, 0,   0, 255, 255, 0,   0, 255,
                                     0,   255, 0, 255, 0,   255, 0, 255};
    const tb_mat4 place = tb_mat4_identity();
    const int white = display_channel(1.0f);
    screen opened = {0};
    tb_material_desc desc = TB_MATERIAL_DESC_INIT;
    uint32_t width = 0;
    uint32_t height = 0;

    golden_use(TB_RHI_BACKEND_D3D12);
    open_screen(&opened);
    tb_texture *const texture =
        tb_texture_create(opened.renderer, TB_TEMPORARY(tb_texture_desc, .width = 4, .height = 1),
                          halves, sizeof(halves));
    desc.base_color = texture;
    desc.unlit = true;
    tb_material *const material = tb_material_create(opened.renderer, &desc);
    const tb_material *const drawn = material;
    const uint8_t *pixels = draw_quads(&opened, &drawn, &place, 1, &width, &height);
    TB_TEST_EXPECT(
        pixel_near(pixels, width, width / 2u - height / 4u, height / 2u, white, 0, 0, 2));
    tb_material_set_offsets(material, TB_LITERAL(tb_vec2){0.5f, 0.0f},
                            TB_LITERAL(tb_vec2){0.0f, 0.0f});
    pixels = draw_quads(&opened, &drawn, &place, 1, &width, &height);
    TB_TEST_EXPECT(
        pixel_near(pixels, width, width / 2u - height / 4u, height / 2u, 0, white, 0, 2));
    tb_material_destroy(opened.renderer, material);
    tb_texture_destroy(opened.renderer, texture);
    close_screen(&opened);
}
