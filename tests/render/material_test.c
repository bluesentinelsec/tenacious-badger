/* Textures and materials on the null backend, which every platform runs:
 * textures know their size and mip chain, borrowed textures stay their
 * caller's, and frames draw materials beside plain meshes as the
 * anisotropy changes. */
#include "badger/assert.h"
#include "badger/canvas.h"
#include "badger/engine_settings.h"
#include "badger/material.h"
#include "badger/memory.h"
#include "badger/settings.h"
#include "badger/window.h"

#include "badger/test.h"

typedef struct screen
{
    tb_window_system *system;
    tb_window *window;
    tb_renderer *renderer;
} screen;

/* A window and a renderer on the null backend, or a skipped case where
 * there is no windowing. */
static void open_screen(screen *opened, uint32_t anisotropy)
{
    tb_rhi_error error = TB_RHI_ERROR_INIT;
    tb_renderer_options options = {0};

    *opened = (screen){0};
    if (tb_window_system_open(NULL, &opened->system, NULL) != TB_WINDOW_OK)
    {
        TB_TEST_SKIP("no windowing here");
    }
    TB_TEST_REQUIRE_UINT(
        tb_window_create(opened->system,
                         &(tb_window_options){
                             .title = "materials", .width = 160, .height = 120, .fixed_size = true},
                         &opened->window, NULL),
        ==, TB_WINDOW_OK);
    options.window = opened->window;
    options.device = (tb_rhi_device_options){.backend = TB_RHI_BACKEND_NULL};
    options.anisotropy = anisotropy;
    TB_TEST_REQUIRE_UINT(tb_renderer_create(&options, &opened->renderer, &error), ==, TB_RHI_OK);
}

static void close_screen(screen *opened)
{
    tb_renderer_destroy(opened->renderer);
    tb_window_destroy(opened->window);
    tb_window_system_close(opened->system);
}

/* Pixels of a texture of a size, a checkerboard. */
static uint8_t *checker_pixels(uint32_t width, uint32_t height, size_t *size)
{
    uint8_t *pixels = NULL;

    *size = (size_t)width * height * 4u;
    pixels = tb_malloc(*size);
    tb_image_fill_checkerboard(pixels, *size, width, height, 1, (tb_vec4){1, 1, 1, 1},
                               (tb_vec4){0, 0, 0, 1});
    return pixels;
}

/* A texture has the full mip chain of its size unless it asks for none:
 * every level down to one texel. */
TB_TEST(material_texture, a_texture_has_the_mip_chain_of_its_size)
{
    screen opened = {0};
    size_t size = 0;
    uint8_t *pixels = NULL;
    tb_texture *color = NULL;
    tb_texture *data = NULL;
    tb_texture *normal = NULL;
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t mips = 0;

    open_screen(&opened, 0);
    pixels = checker_pixels(16, 6, &size);
    color = tb_texture_create(opened.renderer, &(tb_texture_desc){.width = 16, .height = 6}, pixels,
                              size);
    data = tb_texture_create(opened.renderer,
                             &(tb_texture_desc){.width = 16,
                                                .height = 6,
                                                .content = TB_TEXTURE_DATA,
                                                .no_mipmaps = true,
                                                .name = "data"},
                             pixels, size);
    normal = tb_texture_create(
        opened.renderer, &(tb_texture_desc){.width = 16, .height = 6, .content = TB_TEXTURE_NORMAL},
        pixels, size);
    tb_texture_size(color, &width, &height, &mips);
    TB_TEST_EXPECT_UINT(width, ==, 16);
    TB_TEST_EXPECT_UINT(height, ==, 6);
    TB_TEST_EXPECT_UINT(mips, ==, 5);
    tb_texture_size(data, &width, &height, &mips);
    TB_TEST_EXPECT_UINT(mips, ==, 1);
    tb_texture_size(normal, &width, &height, NULL);
    TB_TEST_EXPECT_UINT(width, ==, 16);
    tb_texture_destroy(opened.renderer, normal);
    tb_texture_destroy(opened.renderer, data);
    tb_texture_destroy(opened.renderer, color);
    tb_texture_destroy(opened.renderer, NULL);
    tb_free(pixels);
    close_screen(&opened);
}

/* The quality's most texels a side halve what is made with mipmaps until it fits, and
 * leave alone what is small enough, what has no mipmaps, and what is made already. */
TB_TEST(material_texture, a_texture_is_no_larger_than_the_quality_has_it)
{
    const tb_texture_desc desc = {.width = 64, .height = 24};
    const tb_texture_desc sharp = {.width = 64, .height = 24, .no_mipmaps = true};
    tb_renderer_quality quality = TB_RENDERER_QUALITY_INIT;
    screen opened = {0};
    tb_texture *made[4] = {0};
    size_t size = 0;
    uint8_t *pixels = NULL;
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t mips = 0;

    open_screen(&opened, 0);
    pixels = checker_pixels(64, 24, &size);
    made[0] = tb_texture_create(opened.renderer, &desc, pixels, size);
    quality.texture_side = 16;
    tb_renderer_set_quality(opened.renderer, &quality);
    made[1] = tb_texture_create(opened.renderer, &desc, pixels, size);
    made[2] = tb_texture_create(opened.renderer, &sharp, pixels, size);
    quality.texture_side = 64;
    tb_renderer_set_quality(opened.renderer, &quality);
    made[3] = tb_texture_create(opened.renderer, &desc, pixels, size);
    tb_texture_size(made[1], &width, &height, &mips);
    TB_TEST_EXPECT_UINT(width, ==, 16);
    TB_TEST_EXPECT_UINT(height, ==, 6);
    TB_TEST_EXPECT_UINT(mips, ==, 5);
    for (size_t index = 0; index < TB_TEST_COUNT_OF(made); index++)
    {
        if (index != 1)
        {
            TB_TEST_CONTEXT("texture %d", (int)index);
            tb_texture_size(made[index], &width, &height, NULL);
            TB_TEST_EXPECT_UINT(width, ==, 64);
            TB_TEST_EXPECT_UINT(height, ==, 24);
        }
        tb_texture_destroy(opened.renderer, made[index]);
    }
    tb_free(pixels);
    close_screen(&opened);
}

TB_TEST(material_texture, staging_requires_a_cooked_library_only_for_generated_mips)
{
    screen opened = {0};
    open_screen(&opened, 0);
    tb_rhi_device *staged = NULL;
    const tb_rhi_device_options options = {.backend = TB_RHI_BACKEND_NULL};
    const uint8_t pixels[16] = {0};
    tb_texture *const texture = tb_texture_create(
        opened.renderer, &(tb_texture_desc){.width = 2, .height = 2}, pixels, sizeof(pixels));
    const tb_rhi_device_options unavailable = {.backend = TB_RHI_BACKEND_NULL};
    tb_rhi_error unavailable_error = TB_RHI_ERROR_INIT;
    TB_TEST_EXPECT_UINT(
        tb_renderer_switch_device(opened.renderer, &unavailable, NULL, &unavailable_error), ==,
        TB_RHI_UNAVAILABLE);
    TB_TEST_EXPECT_UINT(unavailable_error.result, ==, TB_RHI_UNAVAILABLE);
    TB_TEST_EXPECT_UINT(tb_renderer_stage_resources(opened.renderer, &options, NULL, &staged, NULL),
                        ==, TB_RHI_UNAVAILABLE);
    TB_TEST_EXPECT_POINTER(staged, ==, NULL);
    tb_texture_destroy(opened.renderer, texture);
    TB_TEST_REQUIRE_UINT(
        tb_renderer_stage_resources(opened.renderer, &options, NULL, &staged, NULL), ==, TB_RHI_OK);
    close_screen(&opened);
    tb_rhi_device_destroy(staged);
}

/* A texture of the caller's own RHI texture borrows it: destroying the
 * texture leaves the RHI's texture alive, the caller's to destroy. */
TB_TEST(material_texture, a_texture_borrows_a_callers_rhi_texture)
{
    screen opened = {0};
    tb_rhi_device *device = NULL;
    tb_rhi_texture made = {0};
    tb_rhi_texture_desc desc = {0};
    tb_texture *texture = NULL;
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t mips = 0;

    open_screen(&opened, 0);
    device = tb_renderer_device(opened.renderer);
    TB_TEST_REQUIRE_UINT(tb_rhi_texture_create(device,
                                               &(tb_rhi_texture_desc){
                                                   .format = TB_RHI_FORMAT_R8G8B8A8_SRGB,
                                                   .width = 32,
                                                   .height = 8,
                                                   .mips = 2,
                                                   .usage = TB_RHI_TEXTURE_SAMPLED,
                                               },
                                               &made, NULL),
                         ==, TB_RHI_OK);
    texture = tb_texture_from_rhi(opened.renderer, made);
    tb_texture_size(texture, &width, &height, &mips);
    TB_TEST_EXPECT_UINT(width, ==, 32);
    TB_TEST_EXPECT_UINT(height, ==, 8);
    TB_TEST_EXPECT_UINT(mips, ==, 2);
    tb_texture_destroy(opened.renderer, texture);
    /* Still alive: describing a stale handle would be a contract violation. */
    tb_rhi_texture_desc_of(device, made, &desc);
    TB_TEST_EXPECT_UINT(desc.width, ==, 32);
    tb_rhi_texture_destroy(device, made);
    close_screen(&opened);
}

/* Frames draw meshes with materials, with textures and without, beside
 * plain meshes; the anisotropy changes between frames; and materials go
 * before their textures. */
TB_TEST(material_frame, materials_draw_on_the_null_backend)
{
    screen opened = {0};
    size_t size = 0;
    uint8_t *pixels = NULL;
    tb_mesh *cube = NULL;
    tb_texture *base = NULL;
    tb_texture *normal = NULL;
    tb_texture *surface = NULL;
    tb_material *plain = NULL;
    tb_material *textured = NULL;
    tb_material_desc desc = TB_MATERIAL_DESC_INIT;
    tb_camera camera = tb_camera_perspective(tb_radians(60.0f));

    open_screen(&opened, 4);
    pixels = checker_pixels(8, 8, &size);
    cube = tb_mesh_create_shape(opened.renderer, TB_MESH_CUBE, 0);
    base = tb_texture_create(opened.renderer, &(tb_texture_desc){.width = 8, .height = 8}, pixels,
                             size);
    normal = tb_texture_create(
        opened.renderer, &(tb_texture_desc){.width = 8, .height = 8, .content = TB_TEXTURE_NORMAL},
        pixels, size);
    surface = tb_texture_create(
        opened.renderer, &(tb_texture_desc){.width = 8, .height = 8, .content = TB_TEXTURE_DATA},
        pixels, size);
    plain = tb_material_create(opened.renderer, &desc);
    desc.base_color = base;
    desc.normal = normal;
    desc.metallic_roughness = surface;
    desc.metallic = 1.0f;
    desc.unlit = true;
    desc.name = "textured";
    textured = tb_material_create(opened.renderer, &desc);
    TB_TEST_REQUIRE(tb_camera_look_at(&camera, (tb_vec3){0, 1, 4}, (tb_vec3){0, 0, 0}));
    for (int frame = 0; frame < 3; frame++)
    {
        if (frame == 1)
        {
            tb_renderer_set_anisotropy(opened.renderer, 16);
        }
        TB_TEST_REQUIRE(tb_renderer_begin_frame(opened.renderer, &camera, (tb_vec4){0, 0, 0, 1}));
        tb_renderer_draw_mesh_material(opened.renderer, cube, tb_mat4_identity(), plain);
        tb_renderer_draw_mesh(opened.renderer, cube, tb_mat4_translation((tb_vec3){2, 0, 0}),
                              (tb_vec4){1, 0, 0, 1});
        tb_renderer_draw_mesh_material(opened.renderer, cube,
                                       tb_mat4_translation((tb_vec3){-2, 0, 0}), textured);
        TB_TEST_REQUIRE_UINT(tb_renderer_end_frame(opened.renderer), ==, TB_RHI_OK);
    }
    tb_material_destroy(opened.renderer, textured);
    tb_material_destroy(opened.renderer, plain);
    tb_material_destroy(opened.renderer, NULL);
    tb_texture_destroy(opened.renderer, surface);
    tb_texture_destroy(opened.renderer, normal);
    tb_texture_destroy(opened.renderer, base);
    tb_mesh_destroy(opened.renderer, cube);
    tb_free(pixels);
    close_screen(&opened);
}

/* The setting's choices are the renderer's anisotropy: off is 1, and each
 * choice after doubles it. */
TB_TEST(material_settings, anisotropic_filtering_comes_from_the_setting)
{
    tb_settings *const settings = tb_settings_create();
    tb_engine_settings engine = {0};

    tb_engine_settings_add(settings, NULL, &engine);
    TB_TEST_EXPECT_UINT(tb_engine_settings_anisotropy(&engine), ==, 8);
    TB_TEST_REQUIRE_UINT(tb_setting_set_choice(engine.graphics.anisotropic_filtering, 0), ==,
                         TB_SETTING_OK);
    TB_TEST_EXPECT_UINT(tb_engine_settings_anisotropy(&engine), ==, 1);
    TB_TEST_REQUIRE_UINT(tb_setting_set_choice(engine.graphics.anisotropic_filtering, 4), ==,
                         TB_SETTING_OK);
    TB_TEST_EXPECT_UINT(tb_engine_settings_anisotropy(&engine), ==, 16);
    tb_settings_destroy(settings);
}

typedef struct anisotropy_request
{
    tb_renderer *renderer;
    uint32_t anisotropy;
} anisotropy_request;

static void set_the_anisotropy(void *context)
{
    const anisotropy_request *const request = context;

    tb_renderer_set_anisotropy(request->renderer, request->anisotropy);
}

/* The anisotropy a renderer takes is one the setting offers, 1, 2, 4, 8 or
 * 16: any other, though within them, breaks the contract rather than
 * reaching the sampler. */
TB_TEST(material_settings, an_anisotropy_the_setting_does_not_offer_violates_the_contract)
{
    static const uint32_t refused[] = {0, 3, 5, 6, 7, 9, 12, 15, 17, 32};
    static const uint32_t taken[] = {1, 2, 4, 8, 16};
    screen opened = {0};

    if (!tb_assert_library_enabled())
    {
        TB_TEST_SKIP("the engine was built without assertions");
    }
    open_screen(&opened, 0);
    for (size_t index = 0; index < TB_TEST_COUNT_OF(refused); index++)
    {
        anisotropy_request request = {.renderer = opened.renderer, .anisotropy = refused[index]};

        TB_TEST_CONTEXT("anisotropy %u", refused[index]);
        TB_TEST_EXPECT_TRAP(set_the_anisotropy, &request, "an anisotropy of 1, 2, 4, 8 or 16");
    }
    for (size_t index = 0; index < TB_TEST_COUNT_OF(taken); index++)
    {
        tb_renderer_set_anisotropy(opened.renderer, taken[index]);
    }
    close_screen(&opened);
}

typedef struct anisotropy_creation
{
    tb_window *window;
    uint32_t anisotropy;
} anisotropy_creation;

static void create_with_the_anisotropy(void *context)
{
    const anisotropy_creation *const creation = context;
    tb_rhi_error error = TB_RHI_ERROR_INIT;
    tb_renderer *renderer = NULL;
    tb_renderer_options options = {0};

    options.window = creation->window;
    options.device = (tb_rhi_device_options){.backend = TB_RHI_BACKEND_NULL};
    options.anisotropy = creation->anisotropy;
    TB_TEST_REQUIRE_UINT(tb_renderer_create(&options, &renderer, &error), ==, TB_RHI_OK);
    tb_renderer_destroy(renderer);
}

/* A renderer's options hold it to the same choices from the start: 0, for
 * the setting's default, or 1, 2, 4, 8 or 16. Any other never reaches the
 * sampler, as it would if it were clamped. */
TB_TEST(material_settings, an_anisotropy_the_options_do_not_offer_violates_the_contract)
{
    static const uint32_t refused[] = {3, 5, 12, 17, 32};
    static const uint32_t taken[] = {0, 1, 2, 4, 8, 16};
    screen opened = {0};

    if (!tb_assert_library_enabled())
    {
        TB_TEST_SKIP("the engine was built without assertions");
    }
    open_screen(&opened, 0);
    for (size_t index = 0; index < TB_TEST_COUNT_OF(refused); index++)
    {
        anisotropy_creation creation = {.window = opened.window, .anisotropy = refused[index]};

        TB_TEST_CONTEXT("anisotropy %u", refused[index]);
        TB_TEST_EXPECT_TRAP(create_with_the_anisotropy, &creation,
                            "an anisotropy of 1, 2, 4, 8 or 16");
    }
    for (size_t index = 0; index < TB_TEST_COUNT_OF(taken); index++)
    {
        anisotropy_creation creation = {.window = opened.window, .anisotropy = taken[index]};

        create_with_the_anisotropy(&creation);
    }
    close_screen(&opened);
}
