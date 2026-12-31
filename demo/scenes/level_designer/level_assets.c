#include "level_assets.h"

#include "badger/assert.h"
#include "badger/fmt.h"
#include "badger/memory.h"

#include <math.h>
#include <string.h>

#define LEVEL_BASIC_MATERIALS 16u
/* The golden angle, in turns: hues a step of it apart never bunch. */
#define LEVEL_HUE_STEP 0.61803398875f

static const char *const level_folder_names[LEVEL_FOLDER_COUNT] = {"Actors", "Materials", "Basic",
                                                                   "Generated"};
static const size_t level_folder_parents[LEVEL_FOLDER_COUNT] = {
    LEVEL_FOLDER_ANY, LEVEL_FOLDER_ANY, LEVEL_FOLDER_MATERIALS, LEVEL_FOLDER_MATERIALS};
static const char *const level_asset_type_names[LEVEL_ASSET_TYPE_COUNT] = {"Actor", "Material"};

static const struct
{
    const char *name;
    tb_vec4 color;
} level_basic[LEVEL_BASIC_MATERIALS] = {
    {"Chalk", {0.93f, 0.93f, 0.90f, 1.0f}},  {"Slate", {0.36f, 0.40f, 0.46f, 1.0f}},
    {"Coal", {0.13f, 0.13f, 0.15f, 1.0f}},   {"Brick", {0.70f, 0.28f, 0.20f, 1.0f}},
    {"Rust", {0.72f, 0.38f, 0.16f, 1.0f}},   {"Sand", {0.86f, 0.76f, 0.54f, 1.0f}},
    {"Gold", {0.98f, 0.76f, 0.16f, 1.0f}},   {"Moss", {0.40f, 0.56f, 0.24f, 1.0f}},
    {"Leaf", {0.22f, 0.70f, 0.36f, 1.0f}},   {"Teal", {0.12f, 0.62f, 0.62f, 1.0f}},
    {"Sky", {0.36f, 0.68f, 0.96f, 1.0f}},    {"Cobalt", {0.16f, 0.36f, 0.86f, 1.0f}},
    {"Violet", {0.52f, 0.36f, 0.86f, 1.0f}}, {"Orchid", {0.80f, 0.40f, 0.76f, 1.0f}},
    {"Cherry", {0.86f, 0.16f, 0.30f, 1.0f}}, {"Timber", {0.62f, 0.44f, 0.27f, 1.0f}},
};

const char *level_folder_name(size_t folder)
{
    return folder < LEVEL_FOLDER_COUNT ? level_folder_names[folder] : "Assets";
}

size_t level_folder_parent(size_t folder)
{
    return folder < LEVEL_FOLDER_COUNT ? level_folder_parents[folder] : LEVEL_FOLDER_ANY;
}

const char *level_asset_type_name(level_asset_type type)
{
    return (size_t)type < LEVEL_ASSET_TYPE_COUNT ? level_asset_type_names[type] : "Asset";
}

/* A color of a hue, from 0 to 1 around the wheel, a saturation and a value. */
static tb_vec4 level_hue(float hue, float saturation, float value)
{
    const float sixth = (hue - floorf(hue)) * 6.0f;
    const float part = sixth - floorf(sixth);
    const float low = value * (1.0f - saturation);
    const float falling = value * (1.0f - saturation * part);
    const float rising = value * (1.0f - saturation * (1.0f - part));

    switch ((int)sixth)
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
        return TB_LITERAL(tb_vec4){value, low, falling, 1.0f};
    }
}

void level_assets_init(level_assets *assets, size_t generated)
{
    const size_t count = (size_t)LEVEL_KIND_COUNT + LEVEL_BASIC_MATERIALS + generated;
    size_t at = 0;

    TB_ASSERT(assets != NULL);
    *assets = TB_LITERAL(level_assets){.count = count};
    assets->assets = (level_asset *)tb_calloc(count, sizeof(*assets->assets));
    assets->shown = (size_t *)tb_calloc(count, sizeof(*assets->shown));
    assets->wanted = (size_t *)tb_calloc(count, sizeof(*assets->wanted));
    for (size_t kind = 0; kind < LEVEL_KIND_COUNT; kind++)
    {
        level_asset *const asset = &assets->assets[at];
        asset->type = LEVEL_ASSET_ACTOR;
        asset->folder = LEVEL_FOLDER_ACTORS;
        asset->kind = (level_kind)kind;
        asset->color = level_kind_color((level_kind)kind);
        (void)tb_fmt_buffer(asset->name, sizeof(asset->name), "%s",
                            level_kind_name((level_kind)kind));
        at++;
    }
    for (size_t index = 0; index < LEVEL_BASIC_MATERIALS; index++)
    {
        level_asset *const asset = &assets->assets[at];
        asset->type = LEVEL_ASSET_MATERIAL;
        asset->folder = LEVEL_FOLDER_BASIC;
        asset->color = level_basic[index].color;
        (void)tb_fmt_buffer(asset->name, sizeof(asset->name), "%s", level_basic[index].name);
        at++;
    }
    for (size_t index = 0; index < generated; index++)
    {
        level_asset *const asset = &assets->assets[at];
        asset->type = LEVEL_ASSET_MATERIAL;
        asset->folder = LEVEL_FOLDER_GENERATED;
        asset->color =
            level_hue((float)index * LEVEL_HUE_STEP, 0.45f + 0.5f * (float)(index % 3u) / 2.0f,
                      0.55f + 0.4f * (float)(index % 5u) / 4.0f);
        (void)tb_fmt_buffer(asset->name, sizeof(asset->name), "Tint %04u", (unsigned)index + 1u);
        at++;
    }
    level_assets_filter(assets, LEVEL_FOLDER_ANY, LEVEL_ASSET_TYPE_COUNT, tb_text_make("", 0));
}

void level_assets_free(level_assets *assets)
{
    TB_ASSERT(assets != NULL);
    tb_free(assets->assets);
    tb_free(assets->shown);
    tb_free(assets->wanted);
    *assets = TB_LITERAL(level_assets){0};
}

static char level_asset_lower(char letter)
{
    return letter >= 'A' && letter <= 'Z' ? (char)(letter - 'A' + 'a') : letter;
}

static bool level_name_holds(const char *name, tb_text search)
{
    const size_t length = tb_str_length(name);

    if (search.length == 0)
    {
        return true;
    }
    for (size_t at = 0; at + search.length <= length; at++)
    {
        size_t same = 0;
        while (same < search.length &&
               level_asset_lower(name[at + same]) == level_asset_lower(search.bytes[same]))
        {
            same++;
        }
        if (same == search.length)
        {
            return true;
        }
    }
    return false;
}

/* Whether a folder is another, or in it. */
static bool level_folder_in(size_t folder, size_t ancestor)
{
    for (size_t depth = 0; folder != LEVEL_FOLDER_ANY && depth < LEVEL_FOLDER_COUNT; depth++)
    {
        if (folder == ancestor)
        {
            return true;
        }
        folder = level_folder_parent(folder);
    }
    return ancestor == LEVEL_FOLDER_ANY;
}

void level_assets_filter(level_assets *assets, size_t folder, level_asset_type type, tb_text search)
{
    TB_ASSERT(assets != NULL);
    assets->shown_count = 0;
    for (size_t index = 0; index < assets->count; index++)
    {
        const level_asset *const asset = &assets->assets[index];
        if (!level_folder_in(asset->folder, folder) ||
            (type != LEVEL_ASSET_TYPE_COUNT && asset->type != type) ||
            !level_name_holds(asset->name, search))
        {
            continue;
        }
        assets->shown[assets->shown_count] = index;
        assets->shown_count++;
    }
    assets->revision++;
}

void level_assets_want(level_assets *assets, size_t index)
{
    TB_ASSERT(assets != NULL);
    if (index >= assets->count || assets->assets[index].thumbnail != LEVEL_THUMBNAIL_NONE)
    {
        return;
    }
    assets->assets[index].thumbnail = LEVEL_THUMBNAIL_WANTED;
    assets->wanted[assets->wanted_count] = index;
    assets->wanted_count++;
}

size_t level_assets_load_next(level_assets *assets, uint8_t *pixels)
{
    TB_ASSERT(assets != NULL && pixels != NULL);
    if (assets->wanted_count == 0)
    {
        return SIZE_MAX;
    }
    const size_t index = assets->wanted[0];
    memmove(assets->wanted, assets->wanted + 1,
            (assets->wanted_count - 1u) * sizeof(*assets->wanted));
    assets->wanted_count--;
    level_asset_draw(&assets->assets[index], pixels);
    assets->assets[index].thumbnail = LEVEL_THUMBNAIL_READY;
    assets->ready++;
    return index;
}

/* ---------------------------------------------------------------------------
 * Thumbnails. A point of one is from (-1, -1) at its top left to (1, 1) at
 * its bottom right; a shape is how far a point is outside it, less than 0
 * inside.
 * ------------------------------------------------------------------------- */

static float level_box_distance(float x, float y, float half_width, float half_height)
{
    const float across = fabsf(x) - half_width;
    const float down = fabsf(y) - half_height;
    const float outside = hypotf(across > 0.0f ? across : 0.0f, down > 0.0f ? down : 0.0f);
    const float inside = across > down ? across : down;

    return outside + (inside < 0.0f ? inside : 0.0f);
}

static float level_shape_distance(const level_asset *asset, float x, float y)
{
    if (asset->type == LEVEL_ASSET_MATERIAL)
    {
        return hypotf(x, y) - 0.84f;
    }
    switch (asset->kind)
    {
    case LEVEL_PLAYER: {
        /* A capsule: every point within a radius of an upright line. */
        const float along = y < -0.42f ? -0.42f : (y > 0.42f ? 0.42f : y);
        return hypotf(x, y - along) - 0.36f;
    }
    case LEVEL_ENEMY: {
        /* A cone, seen from its side: narrow at the top. */
        const float width = 0.62f * (y + 0.8f) / 1.5f;
        const float side = (fabsf(x) - width) * 0.92f;
        const float ends = fabsf(y - (-0.05f)) - 0.75f;
        return side > ends ? side : ends;
    }
    case LEVEL_PICKUP:
        return hypotf(x, y) - 0.56f;
    case LEVEL_FINISH: {
        /* A ring, seen from a little above. */
        const float round = hypotf(x, y * 1.9f);
        const float outer = round - 0.82f;
        const float inner = 0.5f - round;
        return outer > inner ? outer : inner;
    }
    case LEVEL_CRATE:
        return level_box_distance(x, y, 0.6f, 0.6f) - 0.05f;
    case LEVEL_GROUP:
    case LEVEL_KIND_COUNT:
        break;
    }
    /* A folder: a body, and a tab at its top left. */
    const float body = level_box_distance(x, y - 0.12f, 0.74f, 0.46f) - 0.06f;
    const float tab = level_box_distance(x + 0.4f, y + 0.42f, 0.3f, 0.16f) - 0.06f;
    return body < tab ? body : tab;
}

/* How bright a point of a shape is: lit from the top left, as a ball is
 * where the shape is round, and as a card is where it is flat. */
static float level_shape_light(const level_asset *asset, float x, float y)
{
    const bool round = asset->type == LEVEL_ASSET_MATERIAL || asset->kind == LEVEL_PICKUP ||
                       asset->kind == LEVEL_PLAYER;
    const float radius = asset->type == LEVEL_ASSET_MATERIAL ? 0.84f : 0.6f;

    if (!round)
    {
        return 0.94f - 0.22f * y;
    }
    const float along = asset->kind == LEVEL_PLAYER && asset->type == LEVEL_ASSET_ACTOR
                            ? (y < -0.42f ? -0.42f : (y > 0.42f ? 0.42f : y))
                            : 0.0f;
    const float nx = x / radius;
    const float ny = (y - along) / radius;
    const float squared = 1.0f - nx * nx - ny * ny;
    const float nz = squared > 0.0f ? sqrtf(squared) : 0.0f;
    const float lit = -0.45f * nx - 0.55f * ny + 0.70f * nz;

    return 0.32f + 0.78f * (lit > 0.0f ? lit : 0.0f) + (lit > 0.93f ? (lit - 0.93f) * 5.0f : 0.0f);
}

static uint8_t level_byte(float value)
{
    const float kept = value < 0.0f ? 0.0f : (value > 1.0f ? 1.0f : value);

    return (uint8_t)(kept * 255.0f + 0.5f);
}

void level_asset_draw(const level_asset *asset, uint8_t *pixels)
{
    const float pixel = 2.0f / (float)LEVEL_THUMBNAIL_SIDE;

    TB_ASSERT(asset != NULL && pixels != NULL);
    for (size_t row = 0; row < LEVEL_THUMBNAIL_SIDE; row++)
    {
        for (size_t column = 0; column < LEVEL_THUMBNAIL_SIDE; column++)
        {
            const float x = ((float)column + 0.5f) * pixel - 1.0f;
            const float y = ((float)row + 0.5f) * pixel - 1.0f;
            const float distance = level_shape_distance(asset, x, y);
            /* An edge a pixel wide, between in and out. */
            const float cover = 0.5f - distance / pixel;
            const float light = level_shape_light(asset, x, y);
            uint8_t *const out = &pixels[(row * LEVEL_THUMBNAIL_SIDE + column) * 4u];
            out[0] = level_byte(asset->color.x * light);
            out[1] = level_byte(asset->color.y * light);
            out[2] = level_byte(asset->color.z * light);
            out[3] = level_byte(cover);
        }
    }
}
