/* Images from files, sprite sheets with their images, and a sheet's frame
 * as a sprite: the canvas's productivity layer. Everything here is written
 * with the public functions of the canvas, the bitmaps, the sheets, the
 * streams and the VFS, as a caller of the library would write it. */
#include "badger/canvas.h"

#include "badger/allocator.h"
#include "badger/assert.h"
#include "badger/bitmap.h"
#include "badger/fmt.h"
#include "badger/fs.h"
#include "badger/path.h"
#include "badger/sprite.h"
#include "badger/str.h"
#include "badger/stream.h"
#include "badger/vfs.h"

#include <stdalign.h>

/* The most bytes of a sprite sheet's file read from the file system: what
 * the sheets' own reader takes from a VFS. */
#define TB_IMAGE_SHEET_MOST_BYTES ((uint64_t)16 * 1024 * 1024)

static const char *const tb_image_result_names[] = {
    "ok",        "invalid argument", "out of memory",  "too large",
    "not found", "input failed",     "unknown format", "unsupported",
    "malformed", "sheet invalid",    "no image"};

const char *tb_image_result_name(tb_image_result result)
{
    const size_t count = sizeof(tb_image_result_names) / sizeof(tb_image_result_names[0]);

    if ((size_t)result >= count)
    {
        return "unknown result";
    }
    return tb_image_result_names[result];
}

/* Say why a load failed, and for which file. */
static tb_image_result tb_image_fail(tb_image_error *error, tb_image_result result,
                                     const char *path, const char *message)
{
    if (error == NULL)
    {
        return result;
    }
    *error = TB_LITERAL(tb_image_error){.result = result};
    (void)tb_fmt_buffer(error->path, sizeof(error->path), "%s", path);
    if (message != NULL && message[0] != '\0')
    {
        (void)tb_fmt_buffer(error->message, sizeof(error->message), "%s", message);
    }
    else
    {
        (void)tb_fmt_buffer(error->message, sizeof(error->message), "%s: %s", path,
                            tb_image_result_name(result));
    }
    return result;
}

static tb_image_result tb_image_result_of_bitmap(tb_bitmap_result result)
{
    switch (result)
    {
    case TB_BITMAP_OK:
        return TB_IMAGE_OK;
    case TB_BITMAP_INVALID:
        return TB_IMAGE_INVALID;
    case TB_BITMAP_NO_MEMORY:
        return TB_IMAGE_NO_MEMORY;
    case TB_BITMAP_TOO_LARGE:
        return TB_IMAGE_TOO_LARGE;
    case TB_BITMAP_UNKNOWN_FORMAT:
        return TB_IMAGE_UNKNOWN_FORMAT;
    case TB_BITMAP_UNSUPPORTED:
        return TB_IMAGE_UNSUPPORTED;
    case TB_BITMAP_MALFORMED:
        return TB_IMAGE_MALFORMED;
    case TB_BITMAP_NOT_FOUND:
        return TB_IMAGE_NOT_FOUND;
    case TB_BITMAP_INPUT_FAILED:
    case TB_BITMAP_OUTPUT_FAILED:
        break;
    }
    return TB_IMAGE_INPUT_FAILED;
}

/* The largest texture a renderer's device makes, on a side. */
static uint32_t tb_image_most_side(tb_renderer *renderer)
{
    tb_rhi_device_info info = TB_ZERO;

    tb_rhi_device_info_of(tb_renderer_device(renderer), &info);
    return info.max_texture_size;
}

tb_image *tb_image_create_from_bitmap(tb_renderer *renderer, const struct tb_bitmap *bitmap,
                                      tb_image_filter filter, const char *name)
{
    tb_bitmap_info info = {0};
    tb_bitmap *converted = NULL;
    const tb_bitmap *pixels = bitmap;

    TB_ASSERT(renderer != NULL && bitmap != NULL);
    tb_bitmap_info_of(bitmap, &info);
    const uint32_t most = tb_image_most_side(renderer);
    if (info.width == 0 || info.height == 0 || info.width > most || info.height > most)
    {
        return NULL;
    }
    /* The canvas takes RGBA rows with nothing between them: a bitmap of
     * another format, or a region of a wider one, is copied into that. */
    if (info.format != TB_BITMAP_RGBA8 || info.stride != (size_t)info.width * 4u)
    {
        converted = tb_bitmap_convert(bitmap, TB_BITMAP_RGBA8, NULL);
        pixels = converted;
        tb_bitmap_info_of(converted, &info);
    }
    const tb_image_desc desc = {.width = info.width,
                                .height = info.height,
                                .filter = filter,
                                .premultiplied = info.premultiplied,
                                .name = name};
    tb_image *const image = tb_image_create(renderer, &desc, tb_bitmap_const_pixels(pixels),
                                            (size_t)info.width * info.height * 4u);
    tb_bitmap_destroy(converted);
    return image;
}

/* Open a file of a VFS, or of the file system when there is none. */
static tb_image_result tb_image_open(struct tb_vfs *vfs, const char *path,
                                     const tb_allocator *allocator, tb_stream *stream,
                                     const char **reason)
{
    if (vfs != NULL)
    {
        const tb_vfs_result opened = tb_vfs_open(vfs, path, tb_str_length(path), allocator, stream);

        *reason = tb_vfs_result_name(opened);
        if (opened == TB_VFS_OK)
        {
            return TB_IMAGE_OK;
        }
        return opened == TB_VFS_NOT_FOUND || opened == TB_VFS_NOT_A_FILE || opened == TB_VFS_INVALID
                   ? TB_IMAGE_NOT_FOUND
                   : TB_IMAGE_INPUT_FAILED;
    }
    const tb_fs_result opened = tb_stream_open_file(
        TB_LITERAL(tb_path_view){path, tb_str_length(path)}, TB_FILE_READ, allocator, stream);

    *reason = tb_fs_result_name(opened);
    if (opened == TB_FS_OK)
    {
        return TB_IMAGE_OK;
    }
    return opened == TB_FS_NOT_FOUND || opened == TB_FS_IS_DIRECTORY ||
                   opened == TB_FS_NOT_DIRECTORY || opened == TB_FS_INVALID
               ? TB_IMAGE_NOT_FOUND
               : TB_IMAGE_INPUT_FAILED;
}

/* Read and decode an image's file. */
static tb_image_result tb_image_read_bitmap(tb_renderer *renderer, struct tb_vfs *vfs,
                                            const char *path, const tb_image_load_options *options,
                                            tb_bitmap **bitmap, tb_image_error *error)
{
    const uint32_t most = tb_image_most_side(renderer);
    const tb_allocator *const allocator = options != NULL ? options->allocator : NULL;
    tb_bitmap_decode_options decode = {.max_side = most, .name = path};
    tb_bitmap_error why = TB_ZERO;
    tb_stream stream = {0};
    const char *reason = "";
    char message[TB_IMAGE_ERROR_CAPACITY] = {0};

    if (options != NULL && options->max_side != 0 && options->max_side < most)
    {
        decode.max_side = options->max_side;
    }
    const tb_image_result opened = tb_image_open(vfs, path, allocator, &stream, &reason);
    if (opened != TB_IMAGE_OK)
    {
        (void)tb_fmt_buffer(message, sizeof(message), "%s: %s", path,
                            opened == TB_IMAGE_NOT_FOUND ? "no such file" : reason);
        return tb_image_fail(error, opened, path, message);
    }
    const tb_bitmap_result decoded = tb_bitmap_read(&stream, &decode, allocator, bitmap, &why);
    (void)tb_stream_close(&stream);
    if (decoded != TB_BITMAP_OK)
    {
        return tb_image_fail(error, tb_image_result_of_bitmap(decoded), path, why.message);
    }
    return TB_IMAGE_OK;
}

tb_image_result tb_image_load(tb_renderer *renderer, struct tb_vfs *vfs, const char *path,
                              const tb_image_load_options *options, tb_image **image,
                              tb_image_error *error)
{
    tb_bitmap *bitmap = NULL;

    TB_ASSERT(renderer != NULL && path != NULL && image != NULL);
    *image = NULL;
    const tb_image_result read = tb_image_read_bitmap(renderer, vfs, path, options, &bitmap, error);
    if (read != TB_IMAGE_OK)
    {
        return read;
    }
    *image = tb_image_create_from_bitmap(renderer, bitmap,
                                         options != NULL ? options->filter : TB_IMAGE_LINEAR, path);
    tb_bitmap_destroy(bitmap);
    if (*image == NULL)
    {
        /* The decoder's limit was the device's: only an image of no pixels
         * is left to refuse. */
        return tb_image_fail(error, TB_IMAGE_MALFORMED, path, NULL);
    }
    return TB_IMAGE_OK;
}

/* Read a sheet's file from the file system into a sheet. */
static tb_image_result tb_image_read_sheet_file(tb_sprite_sheet *sheet, const char *path,
                                                const tb_allocator *allocator,
                                                tb_image_error *error)
{
    tb_stream stream = {0};
    const char *reason = "";
    uint64_t size = 0;
    char message[TB_IMAGE_ERROR_CAPACITY] = {0};
    tb_sprite_error why = TB_ZERO;
    tb_image_result result = TB_IMAGE_OK;
    char *text = NULL;

    const tb_image_result opened = tb_image_open(NULL, path, allocator, &stream, &reason);
    if (opened != TB_IMAGE_OK)
    {
        (void)tb_fmt_buffer(message, sizeof(message), "%s: %s", path,
                            opened == TB_IMAGE_NOT_FOUND ? "no such file" : reason);
        return tb_image_fail(error, opened, path, message);
    }
    if (tb_stream_size(&stream, &size) != TB_STREAM_OK)
    {
        result = tb_image_fail(error, TB_IMAGE_INPUT_FAILED, path, NULL);
        goto done;
    }
    if (size > TB_IMAGE_SHEET_MOST_BYTES)
    {
        result = tb_image_fail(error, TB_IMAGE_TOO_LARGE, path, NULL);
        goto done;
    }
    text = (char *)tb_allocator_alloc(allocator, (size_t)size, alignof(char));
    if (tb_stream_read_exact(&stream, text, (size_t)size) != TB_STREAM_OK)
    {
        result = tb_image_fail(error, TB_IMAGE_INPUT_FAILED, path, NULL);
        goto done;
    }
    if (tb_sprite_sheet_load(sheet, text, (size_t)size, path, &why) != TB_SPRITE_OK)
    {
        result = tb_image_fail(
            error, why.result == TB_SPRITE_TOO_LARGE ? TB_IMAGE_TOO_LARGE : TB_IMAGE_SHEET_INVALID,
            path, why.message);
    }
done:
    tb_allocator_free(allocator, text, (size_t)size, alignof(char));
    (void)tb_stream_close(&stream);
    return result;
}

/* Read a sheet's file into a sheet, from a VFS or the file system. */
static tb_image_result tb_image_read_sheet(tb_sprite_sheet *sheet, struct tb_vfs *vfs,
                                           const char *path, const tb_allocator *allocator,
                                           tb_image_error *error)
{
    tb_sprite_error why = TB_ZERO;

    if (vfs == NULL)
    {
        return tb_image_read_sheet_file(sheet, path, allocator, error);
    }
    const tb_sprite_result loaded = tb_sprite_sheet_load_file(sheet, vfs, path, &why);
    switch (loaded)
    {
    case TB_SPRITE_OK:
        return TB_IMAGE_OK;
    case TB_SPRITE_NOT_FOUND:
        return tb_image_fail(error, TB_IMAGE_NOT_FOUND, path, why.message);
    case TB_SPRITE_INPUT_FAILED:
        return tb_image_fail(error, TB_IMAGE_INPUT_FAILED, path, why.message);
    case TB_SPRITE_TOO_LARGE:
        return tb_image_fail(error, TB_IMAGE_TOO_LARGE, path, why.message);
    case TB_SPRITE_INVALID:
    case TB_SPRITE_NAME_TAKEN:
    case TB_SPRITE_MALFORMED:
    case TB_SPRITE_FILE_INVALID:
    case TB_SPRITE_UNSUPPORTED:
    case TB_SPRITE_OUTPUT_FAILED:
        break;
    }
    return tb_image_fail(error, TB_IMAGE_SHEET_INVALID, path, why.message);
}

/* The path of a sheet's image: beside the sheet's file, unless it begins
 * at a root. False when it does not fit. */
static bool tb_image_path_beside(const char *sheet_path, const char *image_name, char *path,
                                 size_t capacity)
{
    size_t directory = 0;

    for (size_t index = 0; sheet_path[index] != '\0'; index++)
    {
        if (sheet_path[index] == '/' || sheet_path[index] == '\\')
        {
            directory = index + 1;
        }
    }
    if (image_name[0] == '/' || image_name[0] == '\\')
    {
        directory = 0;
    }
    const size_t name_length = tb_str_length(image_name);
    if (directory + name_length >= capacity)
    {
        return false;
    }
    for (size_t index = 0; index < directory; index++)
    {
        path[index] = sheet_path[index];
    }
    for (size_t index = 0; index <= name_length; index++)
    {
        path[directory + index] = image_name[index];
    }
    return true;
}

tb_image_result tb_image_load_sheet(tb_renderer *renderer, struct tb_vfs *vfs, const char *path,
                                    const tb_image_load_options *options,
                                    struct tb_sprite_sheet **sheet, tb_image **image,
                                    tb_image_error *error)
{
    const char *image_name = NULL;
    const tb_allocator *const allocator = options != NULL ? options->allocator : NULL;
    char image_path[TB_IMAGE_ERROR_CAPACITY] = {0};
    tb_image_result result = TB_IMAGE_OK;

    TB_ASSERT(renderer != NULL && path != NULL && sheet != NULL && image != NULL);
    *sheet = NULL;
    *image = NULL;
    tb_sprite_sheet *const made = tb_sprite_sheet_create(allocator);
    result = tb_image_read_sheet(made, vfs, path, allocator, error);
    if (result != TB_IMAGE_OK)
    {
        goto failed;
    }
    image_name = tb_sprite_sheet_image(made);
    if (image_name[0] == '\0')
    {
        result = tb_image_fail(error, TB_IMAGE_NO_IMAGE, path, NULL);
        goto failed;
    }
    if (!tb_image_path_beside(path, image_name, image_path, sizeof(image_path)))
    {
        result = tb_image_fail(error, TB_IMAGE_TOO_LARGE, image_name, NULL);
        goto failed;
    }
    result = tb_image_load(renderer, vfs, image_path, options, image, error);
    if (result != TB_IMAGE_OK)
    {
        goto failed;
    }
    *sheet = made;
    return TB_IMAGE_OK;
failed:
    tb_sprite_sheet_destroy(made);
    return result;
}

tb_image_result tb_image_load_grid(tb_renderer *renderer, struct tb_vfs *vfs, const char *path,
                                   const struct tb_sprite_grid *grid,
                                   const tb_image_load_options *options,
                                   struct tb_sprite_sheet **sheet, tb_image **image,
                                   tb_image_error *error)
{
    const tb_allocator *const allocator = options != NULL ? options->allocator : NULL;
    tb_sprite_grid cells = {0};
    char message[TB_IMAGE_ERROR_CAPACITY] = {0};

    TB_ASSERT(renderer != NULL && path != NULL && grid != NULL && sheet != NULL && image != NULL);
    *sheet = NULL;
    const tb_image_result loaded = tb_image_load(renderer, vfs, path, options, image, error);
    if (loaded != TB_IMAGE_OK)
    {
        return loaded;
    }
    cells = *grid;
    tb_image_size(*image, &cells.image_width, &cells.image_height);
    tb_sprite_sheet *const made = tb_sprite_sheet_create(allocator);
    tb_sprite_sheet_set_image(made, path);
    const tb_sprite_result cut = tb_sprite_sheet_add_grid(made, &cells, NULL, NULL);
    if (cut != TB_SPRITE_OK)
    {
        (void)tb_fmt_buffer(message, sizeof(message), "%s: the grid: %s", path,
                            tb_sprite_result_name(cut));
        tb_sprite_sheet_destroy(made);
        tb_image_destroy(renderer, *image);
        *image = NULL;
        return tb_image_fail(error, TB_IMAGE_SHEET_INVALID, path, message);
    }
    *sheet = made;
    return TB_IMAGE_OK;
}

/* ---------------------------------------------------------------------------
 * A sheet's frame as a sprite.
 * ------------------------------------------------------------------------- */

/* One axis of a frame placed: its size on the canvas, negative when it is
 * mirrored, and the pivot as a share of that size. */
static void tb_canvas_frame_axis(float texels, float offset, float pivot, float scale, bool flip,
                                 float *size, float *share)
{
    const float units = scale != 0.0f ? scale : 1.0f;
    const bool mirrored = flip != (units < 0.0f);
    const float length = texels * (units < 0.0f ? -units : units);

    /* Mirrored about the pivot, the frame's far edge is the near one. */
    *share = mirrored ? (offset + texels - pivot) / texels : (pivot - offset) / texels;
    *size = mirrored ? -length : length;
}

tb_canvas_sprite tb_canvas_sprite_from_frame(const tb_image *image,
                                             const struct tb_sprite_frame *frame,
                                             const tb_canvas_frame_placement *placement)
{
    const tb_canvas_frame_placement none = TB_ZERO;
    const tb_canvas_frame_placement *const placed = placement != NULL ? placement : &none;
    const tb_vec4 white = {1.0f, 1.0f, 1.0f, 1.0f};
    const bool untinted = placed->tint.x == 0.0f && placed->tint.y == 0.0f &&
                          placed->tint.z == 0.0f && placed->tint.w == 0.0f;
    tb_canvas_sprite sprite = {.image = image,
                               .position = placed->position,
                               .rotation = placed->rotation,
                               .tint = untinted ? white : placed->tint};

    TB_ASSERT(frame != NULL);
    TB_ASSERT_MSG(frame->rect.width > 0 && frame->rect.height > 0, "a frame of some size");
    sprite.source = TB_LITERAL(tb_rhi_rect){(int32_t)frame->rect.x, (int32_t)frame->rect.y,
                                            frame->rect.width, frame->rect.height};
    tb_canvas_frame_axis((float)frame->rect.width, (float)frame->offset_x, frame->pivot_x,
                         placed->scale.x, placed->flip_x, &sprite.size.x, &sprite.pivot.x);
    tb_canvas_frame_axis((float)frame->rect.height, (float)frame->offset_y, frame->pivot_y,
                         placed->scale.y, placed->flip_y, &sprite.size.y, &sprite.pivot.y);
    return sprite;
}

void tb_canvas_draw_sprite_frame(tb_renderer *renderer, const tb_image *image,
                                 const struct tb_sprite_frame *frame,
                                 const tb_canvas_frame_placement *placement)
{
    const tb_canvas_sprite sprite = tb_canvas_sprite_from_frame(image, frame, placement);

    tb_canvas_draw_sprite(renderer, &sprite);
}
