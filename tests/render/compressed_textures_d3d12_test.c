/* Compressed textures as they are seen, on every backend there is and the software renderer:
 * each of a material's textures, compressed, looks as it does plain, near and in its small
 * levels far away; or is left plain where the device samples no blocks, and says so. */
#include "badger/light.h"
#include "badger/material.h"
#include "badger/memory.h"
#include "badger/renderer.h"
#include "badger/window.h"
#include "engine_test.h"

#include "golden.h"
#include "tb_test.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

/* Texels a side of the textures. */
#define SIDE 64u

static tb_rhi_backend tb_test_backend = TB_RHI_BACKEND_D3D12;

typedef struct screen
{
    tb_window_system *system;
    tb_window *window;
    tb_renderer *renderer;
    tb_mesh *floor;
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
    tb_mesh_destroy(opened->renderer, opened->floor);
    tb_renderer_destroy(opened->renderer);
    (void)tb_log_shutdown();
    tb_window_destroy(opened->window);
    tb_window_system_close(opened->system);
}

static void open_screen(screen *opened)
{
    tb_rhi_error error = TB_RHI_ERROR_INIT;
    tb_renderer_options options = {.profile = TB_RENDERER_PROFILE_FULL};

    *opened = (screen){0};
    if (tb_window_system_open(NULL, &opened->system, NULL) != TB_WINDOW_OK)
    {
        TB_TEST_SKIP("no windowing here");
    }
    opened->window = golden_window(opened->system, "compressed");
    opened->log = tb_engine_test_log("test.compressed", hear, NULL);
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
    opened->floor = tb_mesh_create_shape(opened->renderer, TB_MESH_PLANE, 0);
    tb_renderer_set_quality(opened->renderer,
                            &(tb_renderer_quality){.render_scale = 1.0f, .max_lights = 4});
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

/* A color that goes round, bumps, or how rough and metallic a surface is. */
static void paint(uint8_t *pixels, tb_texture_content content)
{
    for (uint32_t index = 0; index < SIDE * SIDE; index++)
    {
        const float x = (float)(index % SIDE) * 2.0f * TB_PI / (float)SIDE;
        const float y = (float)(index / SIDE) * 2.0f * TB_PI / (float)SIDE;
        const tb_vec3 bump = tb_vec3_normalize((tb_vec3){0.5f * sinf(x), 0.4f * cosf(y), 1.0f});
        const tb_vec3 color = {0.6f * sinf(x), 0.6f * cosf(y), 0.5f * sinf(x + y)};
        const tb_vec3 value = content == TB_TEXTURE_NORMAL ? bump : color;
        uint8_t *const texel = &pixels[index * 4u];
        texel[0] = (uint8_t)(127.5f + 127.5f * value.x);
        texel[1] = (uint8_t)(127.5f + 127.5f * value.y);
        texel[2] = (uint8_t)(127.5f + 127.5f * value.z);
        texel[3] = 255u;
    }
}

/* A floor that goes from near to far away, in a material of three textures. */
static const uint8_t *draw(screen *opened, bool compressed)
{
    static const tb_texture_content contents[3] = {TB_TEXTURE_COLOR, TB_TEXTURE_NORMAL,
                                                   TB_TEXTURE_DATA};
    tb_rhi_device_info info = {0};
    uint8_t *const pixels = tb_malloc(SIDE * SIDE * 4u);
    tb_material_desc desc = TB_MATERIAL_DESC_INIT;
    tb_camera camera = tb_camera_perspective(tb_radians(50.0f));
    tb_texture *textures[3] = {0};
    const uint8_t *seen = NULL;

    tb_rhi_device_info_of(tb_renderer_device(opened->renderer), &info);
    const bool blocks = (info.features & TB_RHI_FEATURE_BLOCK_COMPRESSION) != 0;
    for (size_t index = 0; index < 3u; index++)
    {
        paint(pixels, contents[index]);
        textures[index] = tb_texture_create(opened->renderer,
                                            &(tb_texture_desc){.width = SIDE,
                                                               .height = SIDE,
                                                               .content = contents[index],
                                                               .compressed = compressed},
                                            pixels, SIDE * SIDE * 4u);
        TB_TEST_EXPECT(tb_texture_is_compressed(textures[index]) == (compressed && blocks));
    }
    tb_free(pixels);
    desc.base_color = textures[0];
    desc.normal = textures[1];
    desc.metallic_roughness = textures[2];
    desc.uv_scale = (tb_vec2){20.0f, 20.0f};
    tb_material *const material = tb_material_create(opened->renderer, &desc);
    camera.position = (tb_vec3){0, 1.5f, 19};
    camera.orientation = tb_quat_from_axis_angle((tb_vec3){1, 0, 0}, -0.3f);
    tb_renderer_capture_next_frame(opened->renderer);
    TB_TEST_REQUIRE(tb_renderer_begin_frame(opened->renderer, &camera, (tb_vec4){0, 0, 0, 1}));
    tb_renderer_draw_mesh_material(opened->renderer, opened->floor,
                                   tb_mat4_scaling((tb_vec3){40, 1, 40}), material);
    seen = finish(opened);
    tb_material_destroy(opened->renderer, material);
    for (size_t index = 0; index < 3u; index++)
    {
        tb_texture_destroy(opened->renderer, textures[index]);
    }
    return seen;
}

static void a_compressed_texture_looks_as_a_plain_one_case(void)
{
    static uint8_t plain[GOLDEN_WIDTH * GOLDEN_HEIGHT * 4u];
    const tb_light sun = {.kind = TB_LIGHT_DIRECTIONAL,
                          .color = {1, 1, 1},
                          .intensity = 1.0f,
                          .direction = {-0.5f, -1, -0.3f}};
    const uint8_t *pixels = NULL;
    double off = 0.0;
    int most = 0;
    int colored = 0;
    screen opened;

    open_screen(&opened);
    (void)tb_renderer_add_light(opened.renderer, &sun);
    memcpy(plain, draw(&opened, false), sizeof(plain));
    pixels = draw(&opened, true);
    for (size_t index = 0; index < sizeof(plain); index++)
    {
        const int here = abs((int)pixels[index] - (int)plain[index]);
        off += here;
        most = here > most ? here : most;
        colored += index % 4u == 0 && abs((int)plain[index] - (int)plain[index + 2u]) > 20;
    }
    /* Three channels that go each their own way are the hardest a block of one line of colors
     * is given: this texture loses 2 to 4 levels of 255 itself in the levels seen most. */
    TB_TEST_EXPECT_FLOAT((float)(off / (double)sizeof(plain)), <=, 1.5f);
    TB_TEST_EXPECT_INT(most, <=, 32);
    TB_TEST_EXPECT_INT(colored, >, 4000);
    close_screen(&opened);
}

TB_TEST(compressed_textures_frame, look_as_plain_ones_on_d3d12)
{
    tb_test_backend = TB_RHI_BACKEND_D3D12;
    golden_skip_without_backend(tb_test_backend);
    a_compressed_texture_looks_as_a_plain_one_case();
}

TB_TEST(compressed_textures_frame, look_as_plain_ones_on_d3d11)
{
    tb_test_backend = TB_RHI_BACKEND_D3D11;
    golden_skip_without_backend(tb_test_backend);
    a_compressed_texture_looks_as_a_plain_one_case();
}

TB_TEST(compressed_textures_frame, look_as_plain_ones_on_opengl)
{
    tb_test_backend = TB_RHI_BACKEND_OPENGL;
    golden_skip_without_backend(tb_test_backend);
    a_compressed_texture_looks_as_a_plain_one_case();
}

TB_TEST(compressed_textures_frame, look_as_plain_ones_on_vulkan)
{
    tb_test_backend = TB_RHI_BACKEND_VULKAN;
    golden_skip_without_backend(tb_test_backend);
    a_compressed_texture_looks_as_a_plain_one_case();
}

TB_TEST(compressed_textures_frame, look_as_plain_ones_on_metal)
{
    tb_test_backend = TB_RHI_BACKEND_METAL;
    golden_skip_without_backend(tb_test_backend);
    a_compressed_texture_looks_as_a_plain_one_case();
}

TB_TEST(compressed_textures_frame, look_as_plain_ones_on_software)
{
    tb_test_backend = TB_RHI_BACKEND_SOFTWARE;
    a_compressed_texture_looks_as_a_plain_one_case();
}
