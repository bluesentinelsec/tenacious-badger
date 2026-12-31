/* A demo's card: the picture captured of it at build time, Cards/<name>.png
 * among the host's files, or one made for it: a gradient in its category's
 * color. */
#include "host_cards.h"

#include "badger/bitmap.h"
#include "badger/fmt.h"
#include "badger/memory.h"
#include "badger/str.h"

#include <math.h>
#include <stdint.h>

/* A turn's share between the hues of two categories: the golden angle. */
#define TB_HOST_CARD_GOLDEN 0.381966

/* A made card's size, in pixels: 16 by 9, small, since it is a gradient. */
#define TB_HOST_CARD_MADE_WIDTH 64u
#define TB_HOST_CARD_MADE_HEIGHT 36u

/* Bytes of a card's path. */
#define TB_HOST_CARD_PATH_CAPACITY 192

/* The largest captured card read, each way, in pixels. */
#define TB_HOST_CARD_MOST_SIDE 2048u

/* A color of a hue, from 0 to 1, at a saturation and value, as HSV gives it. */
static tb_vec4 tb_host_card_hue(float hue, float saturation, float value)
{
    const float sector = hue * 6.0f;
    const float whole = floorf(sector);
    const float part = sector - whole;
    const float low = value * (1.0f - saturation);
    const float falling = value * (1.0f - saturation * part);
    const float rising = value * (1.0f - saturation * (1.0f - part));

    switch ((int)whole % 6)
    {
    case 0:
        return TB_LITERAL(tb_vec4){value, rising, low, 1.0f};
    case 1:
        return TB_LITERAL(tb_vec4){falling, value, low, 1.0f};
    case 2:
        return TB_LITERAL(tb_vec4){low, value, rising, 1.0f};
    case 3:
        return TB_LITERAL(tb_vec4){low, falling, value, 1.0f};
    case 4:
        return TB_LITERAL(tb_vec4){rising, low, value, 1.0f};
    default:
        break;
    }
    return TB_LITERAL(tb_vec4){value, low, falling, 1.0f};
}

tb_vec4 tb_host_card_color(size_t category)
{
    /* The golden angle apart, so that neighbouring categories differ most. */
    const double turns = 0.08 + (double)category * TB_HOST_CARD_GOLDEN;
    const float hue = (float)(turns - floor(turns));

    return tb_host_card_hue(hue, 0.55f, 0.62f);
}

/* The picture captured of the demo, when the host's files have one. */
static tb_image *tb_host_card_captured(tb_renderer *renderer, tb_vfs *files,
                                       const tb_host_entry *entry)
{
    char path[TB_HOST_CARD_PATH_CAPACITY] = {0};
    tb_bitmap *bitmap = NULL;
    tb_image *image = NULL;
    const tb_bitmap_decode_options options = {.max_side = TB_HOST_CARD_MOST_SIDE};

    (void)tb_fmt_buffer(path, sizeof(path), "Cards/%s.png", entry->name);
    if (files == NULL || tb_bitmap_load(files, path, &options, NULL, &bitmap, NULL) != TB_BITMAP_OK)
    {
        return NULL;
    }
    tb_bitmap *const rgba = tb_bitmap_convert(bitmap, TB_BITMAP_RGBA8, NULL);
    tb_bitmap_info info = {0};
    tb_bitmap_info_of(rgba, &info);
    const tb_image_desc desc = {
        .width = info.width, .height = info.height, .filter = TB_IMAGE_LINEAR, .name = path};
    image = tb_image_create(renderer, &desc, tb_bitmap_const_pixels(rgba),
                            (size_t)info.width * info.height * 4u);
    tb_bitmap_destroy(rgba);
    tb_bitmap_destroy(bitmap);
    return image;
}

/* A card made for the demo: its category's color, darkening down and to
 * the right. */
static tb_image *tb_host_card_made(tb_renderer *renderer, const tb_host_entry *entry,
                                   size_t category)
{
    uint8_t pixels[TB_HOST_CARD_MADE_WIDTH * TB_HOST_CARD_MADE_HEIGHT * 4u] = {0};
    const tb_vec4 color = tb_host_card_color(category);
    const tb_vec4 dark = {color.x * 0.25f, color.y * 0.25f, color.z * 0.3f, 1.0f};
    const tb_image_desc desc = {.width = TB_HOST_CARD_MADE_WIDTH,
                                .height = TB_HOST_CARD_MADE_HEIGHT,
                                .filter = TB_IMAGE_LINEAR,
                                .name = entry->name};

    tb_image_fill_gradient(pixels, sizeof(pixels), TB_HOST_CARD_MADE_WIDTH,
                           TB_HOST_CARD_MADE_HEIGHT, TB_IMAGE_GRADIENT_VERTICAL, color, dark);
    return tb_image_create(renderer, &desc, pixels, sizeof(pixels));
}

tb_image *tb_host_card_create(tb_renderer *renderer, tb_vfs *files, const tb_host_entry *entry,
                              size_t category, bool *captured)
{
    tb_image *const image = tb_host_card_captured(renderer, files, entry);

    *captured = image != NULL;
    if (image != NULL)
    {
        return image;
    }
    return tb_host_card_made(renderer, entry, category);
}
