/* Which textures are made of compressed blocks, and the blocks themselves, with no GPU: the
 * same on several threads as on one, for every level of every layer. */
#include "badger/block_compression.h"
#include "badger/jobs.h"
#include "badger/memory.h"
#include "render/renderer_internal.h"
#include "rhi/rhi_internal.h"

#include "badger/test.h"

/* What is no use compressed, or cannot be, is left plain. */
TB_TEST(compressed_textures, only_what_blocks_suit_is_made_of_them)
{
    static const struct
    {
        tb_texture_desc desc;
        bool fits;
    } cases[] = {
        {{.width = 8, .height = 4, .compressed = true}, true},
        {{.width = 8, .height = 4}, false},
        {{.width = 6, .height = 4, .compressed = true}, false},
        {{.width = 8, .height = 5, .compressed = true}, false},
        {{.width = 8, .height = 8, .content = TB_TEXTURE_LIGHT, .compressed = true}, false}};
    tb_renderer *const renderer = tb_calloc(1, sizeof(*renderer));

    for (size_t index = 0; index < TB_TEST_COUNT_OF(cases); index++)
    {
        TB_TEST_CONTEXT("case %d", (int)index);
        renderer->info.features = TB_RHI_FEATURE_BLOCK_COMPRESSION;
        TB_TEST_EXPECT(tb_texture_blocks_fit(renderer, &cases[index].desc) == cases[index].fits);
        renderer->info.features = 0;
        TB_TEST_EXPECT(!tb_texture_blocks_fit(renderer, &cases[index].desc));
    }
    tb_free(renderer);
}

TB_TEST(compressed_textures, several_threads_make_the_blocks_that_one_does)
{
    enum
    {
        WIDTH = 60,
        HEIGHT = 132,
        LAYERS = 2
    };
    static const tb_texture_content contents[] = {TB_TEXTURE_COLOR, TB_TEXTURE_DATA,
                                                  TB_TEXTURE_NORMAL};
    static uint8_t pixels[WIDTH * HEIGHT * 4 * LAYERS];
    tb_jobs *const jobs = tb_jobs_create(NULL);
    const uint32_t mips = tb_rhi_mip_count(WIDTH, HEIGHT);
    size_t size = 0;

    for (size_t byte = 0; byte < sizeof(pixels); byte++)
    {
        pixels[byte] = (uint8_t)(byte * byte % 253u);
    }
    for (uint32_t mip = 0; mip < mips; mip++)
    {
        size += tb_block_compressed_size(tb_rhi_mip_size(WIDTH, mip), tb_rhi_mip_size(HEIGHT, mip));
    }
    for (size_t index = 0; index < TB_TEST_COUNT_OF(contents); index++)
    {
        tb_texture_desc desc = {.width = WIDTH, .height = HEIGHT, .content = contents[index]};
        uint8_t *const alone = tb_texture_blocks_make(&desc, mips, LAYERS, pixels);
        desc.jobs = jobs;
        uint8_t *const together = tb_texture_blocks_make(&desc, mips, LAYERS, pixels);
        TB_TEST_CONTEXT("content %d", (int)contents[index]);
        TB_TEST_EXPECT_BYTES(together, alone, size * LAYERS);
        tb_free(alone);
        tb_free(together);
    }
    tb_jobs_destroy(jobs);
}

/* A level of a texture of plain texels on the software renderer. */
static void read_level(tb_rhi_device *device, tb_rhi_texture texture, uint32_t mip, uint32_t side,
                       uint8_t *texels)
{
    const uint32_t pitch = TB_RHI_TEXTURE_COPY_PITCH_ALIGNMENT;
    tb_rhi_buffer buffer = {0};
    uint64_t submission = 0;

    TB_TEST_REQUIRE_UINT(
        tb_rhi_buffer_create(
            device,
            &(tb_rhi_buffer_desc){.size = (size_t)pitch * side, .memory = TB_RHI_MEMORY_READBACK},
            &buffer, NULL),
        ==, TB_RHI_OK);
    tb_rhi_command_list *const list = tb_rhi_command_list_begin(device);
    tb_rhi_cmd_barrier(list, &(tb_rhi_barrier){.texture = texture,
                                               .before = TB_RHI_STATE_SHADER_READ,
                                               .after = TB_RHI_STATE_COPY_SOURCE});
    tb_rhi_cmd_copy_texture_to_buffer(
        list, &(tb_rhi_texture_copy){
                  .buffer = buffer, .row_pitch = pitch, .texture = texture, .mip = mip});
    TB_TEST_REQUIRE_UINT(tb_rhi_submit(device, &list, 1, &submission), ==, TB_RHI_OK);
    TB_TEST_REQUIRE_UINT(tb_rhi_wait(device, submission), ==, TB_RHI_OK);
    for (uint32_t y = 0; y < side; y++)
    {
        tb_rhi_buffer_read(device, buffer, (size_t)y * pitch, texels + (size_t)y * side * 4u,
                           (size_t)side * 4u);
    }
    tb_rhi_buffer_destroy(device, buffer);
}

/* A game that switches to a backend without blocks keeps its textures, at every level, as
 * plain texels; and has blocks again when it switches back. */
TB_TEST(compressed_textures, a_device_without_blocks_is_given_their_texels)
{
    enum
    {
        SIDE = 16
    };
    static const struct
    {
        tb_texture_content content;
        tb_rhi_format plain;
        tb_block_format blocks;
    } cases[] = {{TB_TEXTURE_COLOR, TB_RHI_FORMAT_R8G8B8A8_SRGB, TB_BLOCK_BC7},
                 {TB_TEXTURE_DATA, TB_RHI_FORMAT_R8G8B8A8_UNORM, TB_BLOCK_BC7},
                 {TB_TEXTURE_NORMAL, TB_RHI_FORMAT_R8G8B8A8_UNORM, TB_BLOCK_BC5}};
    const tb_rhi_device_options with = {.backend = TB_RHI_BACKEND_NULL};
    const tb_rhi_device_options without = {.backend = TB_RHI_BACKEND_SOFTWARE};
    const uint32_t mips = tb_rhi_mip_count(SIDE, SIDE);
    uint8_t pixels[SIDE * SIDE * 4] = {0};

    for (size_t byte = 0; byte < sizeof(pixels); byte++)
    {
        pixels[byte] = (uint8_t)(byte * 3u % 256u);
    }
    for (size_t index = 0; index < TB_TEST_COUNT_OF(cases); index++)
    {
        const tb_texture_desc desc = {
            .width = SIDE, .height = SIDE, .content = cases[index].content};
        const tb_rhi_format format = tb_texture_blocks_format(desc.content);
        tb_rhi_device *first = NULL;
        tb_rhi_device *software = NULL;
        tb_rhi_device *last = NULL;
        tb_rhi_texture texture = {0};
        tb_rhi_texture_desc seen = {0};
        tb_rhi_error error = TB_RHI_ERROR_INIT;

        TB_TEST_CONTEXT("content %d", (int)desc.content);
        TB_TEST_REQUIRE_UINT(tb_rhi_device_create(&with, &first, NULL), ==, TB_RHI_OK);
        TB_TEST_REQUIRE_UINT(
            tb_rhi_texture_create(first,
                                  &(tb_rhi_texture_desc){.format = format,
                                                         .width = SIDE,
                                                         .height = SIDE,
                                                         .mips = mips,
                                                         .usage = TB_RHI_TEXTURE_SAMPLED},
                                  &texture, NULL),
            ==, TB_RHI_OK);
        const tb_rhi_resource_set resources = {.textures = &texture, .texture_count = 1};
        TB_TEST_REQUIRE_UINT(
            tb_rhi_device_stage_resources(first, &without, &resources, &software, NULL), ==,
            TB_RHI_OK);
        tb_rhi_texture_desc_of(software, texture, &seen);
        TB_TEST_EXPECT_UINT(seen.format, ==, cases[index].plain);

        uint8_t *const blocks = tb_texture_blocks_make(&desc, mips, 1, pixels);
        const uint8_t *level = blocks;
        TB_TEST_REQUIRE_UINT(
            tb_texture_blocks_upload(software, texture, desc.content, blocks, &error), ==,
            TB_RHI_OK);
        for (uint32_t mip = 0; mip < mips; mip++)
        {
            const uint32_t side = tb_rhi_mip_size(SIDE, mip);
            const size_t size = tb_block_compressed_size(side, side);
            uint8_t expected[SIDE * SIDE * 4] = {0};
            uint8_t texels[SIDE * SIDE * 4] = {0};
            TB_TEST_REQUIRE(tb_block_decompress(cases[index].blocks, level, size, side, side,
                                                expected, (size_t)side * 4u));
            read_level(software, texture, mip, side, texels);
            TB_TEST_CONTEXT("content %d, level %d", (int)desc.content, (int)mip);
            TB_TEST_EXPECT_BYTES(texels, expected, (size_t)side * side * 4u);
            level += size;
        }
        TB_TEST_REQUIRE_UINT(
            tb_rhi_device_stage_resources(software, &with, &resources, &last, NULL), ==, TB_RHI_OK);
        tb_rhi_texture_desc_of(last, texture, &seen);
        TB_TEST_EXPECT_UINT(seen.format, ==, format);
        tb_free(blocks);
        tb_rhi_device_destroy(last);
        tb_rhi_device_destroy(software);
        tb_rhi_device_destroy(first);
    }
}

/* A caller that does not ask what a device has is told why it is refused. */
TB_TEST(compressed_textures, a_device_without_blocks_refuses_to_make_one)
{
    tb_rhi_device *device = NULL;
    tb_rhi_texture texture = {0};
    tb_rhi_error error = TB_RHI_ERROR_INIT;

    TB_TEST_REQUIRE_UINT(
        tb_rhi_device_create(&(tb_rhi_device_options){.backend = TB_RHI_BACKEND_SOFTWARE}, &device,
                             NULL),
        ==, TB_RHI_OK);
    TB_TEST_EXPECT_UINT(
        tb_rhi_texture_create(device,
                              &(tb_rhi_texture_desc){.format = TB_RHI_FORMAT_BC7_UNORM,
                                                     .width = 8,
                                                     .height = 8,
                                                     .usage = TB_RHI_TEXTURE_SAMPLED},
                              &texture, &error),
        ==, TB_RHI_UNAVAILABLE);
    TB_TEST_EXPECT(error.message[0] != '\0');
    tb_rhi_device_destroy(device);
}
