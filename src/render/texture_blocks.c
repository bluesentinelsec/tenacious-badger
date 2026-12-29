/* Textures of compressed blocks: their levels made and compressed on the CPU, since a GPU
 * writes no blocks, and copied to the device as they are. The blocks are kept in place of the
 * pixels, for a device that is lost, so that they save as much of the CPU's memory. */
#include "renderer_internal.h"

#include "badger/assert.h"
#include "badger/block_compression.h"
#include "badger/jobs.h"
#include "badger/memory.h"

#include <string.h>

/* Rows of blocks a job compresses, and rows of texels one makes. */
#define TB_BLOCK_ROWS_A_JOB 8u
#define TB_TEXEL_ROWS_A_JOB (TB_BLOCK_ROWS_A_JOB * TB_BLOCK_SIDE)

/* A level being made: compressed from its texels, or its texels from the level's before. */
typedef struct tb_level_work
{
    const uint8_t *from;
    uint8_t *to;
    uint32_t width; /* of `from` */
    uint32_t height;
    tb_texture_content content;
} tb_level_work;

static size_t tb_blocks_row(uint32_t width)
{
    return tb_block_compressed_size(width, 1);
}

static void tb_level_compress(void *argument, size_t first, size_t count)
{
    const tb_level_work *const work = argument;
    const size_t row = (size_t)work->width * 4u;
    const uint32_t top = (uint32_t)first * TB_BLOCK_SIDE;
    const uint32_t left = work->height - top;
    const uint32_t height = count * TB_BLOCK_SIDE < left ? (uint32_t)count * TB_BLOCK_SIDE : left;

    tb_block_compress(work->content == TB_TEXTURE_NORMAL ? TB_BLOCK_BC5 : TB_BLOCK_BC7,
                      work->from + top * row, work->width, height, row,
                      work->to + first * tb_blocks_row(work->width),
                      count * tb_blocks_row(work->width));
}

static void tb_level_shrink(void *argument, size_t first, size_t count)
{
    const tb_level_work *const work = argument;

    tb_texture_shrink_rows(&(tb_texture_level){.pixels = work->from,
                                               .pitch = (size_t)work->width * 4u,
                                               .width = work->width,
                                               .height = work->height},
                           work->content, work->to, (size_t)tb_rhi_mip_size(work->width, 1) * 4u,
                           (uint32_t)first, (uint32_t)count);
}

/* A loop over rows, on the jobs' threads where there are any. */
static void tb_level_for(tb_jobs *jobs, size_t rows, size_t grain, tb_job_range_function *function,
                         tb_level_work *work)
{
    if (jobs != NULL)
    {
        tb_jobs_for(jobs, rows, grain, function, work);
        return;
    }
    function(work, 0, rows);
}

bool tb_texture_blocks_fit(const tb_renderer *renderer, const tb_texture_desc *desc)
{
    return desc->compressed && desc->content != TB_TEXTURE_LIGHT &&
           desc->width % TB_BLOCK_SIDE == 0 && desc->height % TB_BLOCK_SIDE == 0 &&
           (renderer->info.features & TB_RHI_FEATURE_BLOCK_COMPRESSION) != 0;
}

tb_rhi_format tb_texture_blocks_format(tb_texture_content content)
{
    switch (content)
    {
    case TB_TEXTURE_COLOR:
        return TB_RHI_FORMAT_BC7_SRGB;
    case TB_TEXTURE_NORMAL:
        return TB_RHI_FORMAT_BC5_UNORM;
    case TB_TEXTURE_DATA:
    case TB_TEXTURE_LIGHT:
        break;
    }
    return TB_RHI_FORMAT_BC7_UNORM;
}

uint8_t *tb_texture_blocks_make(const tb_texture_desc *desc, uint32_t mips, uint32_t layers,
                                const uint8_t *pixels)
{
    const size_t layer_pixels = (size_t)desc->width * desc->height * 4u;
    size_t size = 0;

    for (uint32_t mip = 0; mip < mips; mip++)
    {
        size += tb_block_compressed_size(tb_rhi_mip_size(desc->width, mip),
                                         tb_rhi_mip_size(desc->height, mip));
    }
    uint8_t *const blocks = tb_calloc(layers, size);
    uint8_t *to = blocks;
    for (uint32_t layer = 0; layer < layers; layer++)
    {
        const uint8_t *level = pixels + layer * layer_pixels;
        uint8_t *made = NULL;
        for (uint32_t mip = 0; mip < mips; mip++)
        {
            tb_level_work work = {.from = level,
                                  .to = to,
                                  .width = tb_rhi_mip_size(desc->width, mip),
                                  .height = tb_rhi_mip_size(desc->height, mip),
                                  .content = desc->content};
            tb_level_for(desc->jobs, (work.height + TB_BLOCK_SIDE - 1u) / TB_BLOCK_SIDE,
                         TB_BLOCK_ROWS_A_JOB, tb_level_compress, &work);
            to += tb_block_compressed_size(work.width, work.height);
            if (mip + 1u < mips)
            {
                const uint32_t height = tb_rhi_mip_size(work.height, 1);
                uint8_t *const next =
                    tb_malloc((size_t)tb_rhi_mip_size(work.width, 1) * height * 4u);
                work.to = next;
                tb_level_for(desc->jobs, height, TB_TEXEL_ROWS_A_JOB, tb_level_shrink, &work);
                tb_free(made);
                made = next;
                level = next;
            }
        }
        tb_free(made);
    }
    return blocks;
}

/* How a level's bytes lie: rows of them, of blocks or of plain texels. */
typedef struct tb_level_rows
{
    size_t row;
    size_t pitch; /* from a row to the next in the staging buffer */
    uint32_t rows;
} tb_level_rows;

/* Bytes, rounded up to where a copy may begin. */
static size_t tb_copy_aligned(size_t bytes, size_t alignment)
{
    return (bytes + alignment - 1u) / alignment * alignment;
}

static tb_level_rows tb_level_rows_of(const tb_rhi_texture_desc *desc, uint32_t mip)
{
    const uint32_t side = tb_rhi_format_block_side(desc->format);
    const size_t row = (size_t)((tb_rhi_mip_size(desc->width, mip) + side - 1u) / side) *
                       tb_rhi_format_size(desc->format);

    return (tb_level_rows){.row = row,
                           .pitch = tb_copy_aligned(row, TB_RHI_TEXTURE_COPY_PITCH_ALIGNMENT),
                           .rows = (tb_rhi_mip_size(desc->height, mip) + side - 1u) / side};
}

/* A level's texels, read back from its blocks, for tb_free(). Never NULL. */
static uint8_t *tb_level_texels(const uint8_t *blocks, tb_texture_content content, uint32_t width,
                                uint32_t height)
{
    uint8_t *const texels = tb_malloc((size_t)width * height * 4u);
    const bool read = tb_block_decompress(
        content == TB_TEXTURE_NORMAL ? TB_BLOCK_BC5 : TB_BLOCK_BC7, blocks,
        tb_block_compressed_size(width, height), width, height, texels, (size_t)width * 4u);

    TB_ASSERT_MSG(read, "blocks made here are read here");
    (void)read;
    return texels;
}

tb_rhi_result tb_texture_blocks_upload(tb_rhi_device *device, tb_rhi_texture texture,
                                       tb_texture_content content, const uint8_t *blocks,
                                       tb_rhi_error *error)
{
    tb_rhi_texture_desc desc = {0};
    tb_rhi_buffer staging = {0};
    tb_rhi_command_list *list = NULL;
    uint64_t submission = 0;
    size_t size = 0;
    size_t offset = 0;
    tb_rhi_result result = TB_RHI_OK;

    tb_rhi_texture_desc_of(device, texture, &desc);
    for (uint32_t mip = 0; mip < desc.mips; mip++)
    {
        const tb_level_rows level = tb_level_rows_of(&desc, mip);
        size += tb_copy_aligned(level.pitch * level.rows, TB_RHI_TEXTURE_COPY_OFFSET_ALIGNMENT);
    }
    size *= desc.layers;
    result = tb_rhi_buffer_create(device,
                                  &(tb_rhi_buffer_desc){.size = size,
                                                        .memory = TB_RHI_MEMORY_UPLOAD,
                                                        .name = "texture blocks"},
                                  &staging, error);
    if (result != TB_RHI_OK)
    {
        return result;
    }
    list = tb_rhi_command_list_begin(device);
    tb_rhi_cmd_barrier(list, &(tb_rhi_barrier){.texture = texture,
                                               .before = TB_RHI_STATE_COMMON,
                                               .after = TB_RHI_STATE_COPY_DEST});
    for (uint32_t image = 0; image < desc.layers * desc.mips; image++)
    {
        const uint32_t mip = image % desc.mips;
        const uint32_t width = tb_rhi_mip_size(desc.width, mip);
        const uint32_t height = tb_rhi_mip_size(desc.height, mip);
        const tb_level_rows level = tb_level_rows_of(&desc, mip);
        /* A device that samples no blocks was given a texture of plain texels. */
        uint8_t *const texels = tb_rhi_format_block_side(desc.format) == 1
                                    ? tb_level_texels(blocks, content, width, height)
                                    : NULL;
        const uint8_t *const from = texels != NULL ? texels : blocks;
        for (uint32_t y = 0; y < level.rows; y++)
        {
            tb_rhi_buffer_write(device, staging, offset + y * level.pitch, from + y * level.row,
                                level.row);
        }
        tb_free(texels);
        blocks += tb_block_compressed_size(width, height);
        tb_rhi_cmd_copy_buffer_to_texture(list,
                                          &(tb_rhi_texture_copy){.buffer = staging,
                                                                 .offset = offset,
                                                                 .row_pitch = (uint32_t)level.pitch,
                                                                 .texture = texture,
                                                                 .layer = image / desc.mips,
                                                                 .mip = mip});
        offset = tb_copy_aligned(offset + level.rows * level.pitch,
                                 TB_RHI_TEXTURE_COPY_OFFSET_ALIGNMENT);
    }
    tb_rhi_cmd_barrier(list, &(tb_rhi_barrier){.texture = texture,
                                               .before = TB_RHI_STATE_COPY_DEST,
                                               .after = TB_RHI_STATE_SHADER_READ});
    result = tb_rhi_submit(device, &list, 1, &submission);
    /* The staging buffer goes once the GPU has copied it. */
    tb_rhi_buffer_destroy(device, staging);
    return result;
}
