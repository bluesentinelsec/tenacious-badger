/* What stands in the courtyard: a polished floor between colored walls, a
 * colonnade, shapes on and around a pedestal, blocks and plants of a level
 * kit, characters that walk, a pool, panes and a ball of glass, and lamps that
 * move; and the skies over it.
 *
 * The models are Kenney's Platformer Kit and the skies photographs of Poly
 * Haven's, all CC0, in resources/. The stone is drawn in code. */
#include "courtyard.h"
#include "courtyard_fair.h"

#include "badger/bitmap.h"
#include "badger/jobs.h"
#include "badger/light.h"
#include "badger/material.h"
#include "badger/math.h"
#include "badger/memory.h"
#include "badger/mesh_levels.h"
#include "badger/render_model.h"
#include "badger/sky.h"
#include "badger/vfs.h"

#include <math.h>
#include <string.h>

/* The yard, in meters. */
#define YARD_HALF_WIDTH 9.0f
#define YARD_BACK -8.0f
#define YARD_FRONT 8.0f
#define YARD_WALL_HEIGHT 5.0f
#define YARD_WALL_FRONT 3.0f
#define YARD_COLUMNS 6

/* The floor's texture: texels a side, and slabs a side. */
#define FLOOR_SIDE 512u
#define FLOOR_SLABS 4u

/* The ripples' texture: texels a side. */
#define RIPPLE_SIDE 256u
#define RIPPLE_WAVES 7u

/* The pool, before the characters' walk: its water within a rim. */
#define YARD_POOL_MIDDLE 4.55f
#define YARD_POOL_WIDTH 5.8f
#define YARD_POOL_DEPTH 1.6f
#define YARD_POOL_WATER 0.34f
#define YARD_POOL_RIM 0.42f
#define YARD_POOL_RIM_WIDTH 0.18f

/* The lamps that go along the colonnade, and with them those that float about
 * the yard. */
#define YARD_COLONNADE_LAMPS 3
#define YARD_LAMPS 8
#define YARD_LAMP_RADIUS 0.13f
#define YARD_LAMP_SOURCE 0.15f
/* The fair's lanterns are small and many, and are drawn as round as they look. */
#define YARD_LANTERN_RADIUS 0.08f
#define YARD_LANTERN_SEGMENTS 12
/* The circle the characters walk. */
#define YARD_WALK_RADIUS 4.3f
#define YARD_CHARACTER_SCALE 1.7f
/* The visitors are smaller, to have room on their rings. */
#define YARD_VISITOR_SCALE 1.05f

typedef enum yard_mesh
{
    YARD_CUBE,
    YARD_SPHERE,
    YARD_CYLINDER,
    YARD_CONE,
    YARD_TORUS,
    YARD_CAPSULE,
    YARD_MESH_COUNT
} yard_mesh;

typedef enum yard_material
{
    YARD_FLOOR,
    YARD_PLASTER,
    YARD_RED,
    YARD_GREEN,
    YARD_STONE,
    YARD_CHROME,
    YARD_GOLD,
    YARD_COPPER,
    YARD_MIRROR,
    YARD_BLUE_GLOSS,
    YARD_ORANGE,
    YARD_GLASS,
    YARD_FROSTED,
    YARD_AMBER,
    YARD_WATER,
    YARD_LAMP_0, /* one for each lamp */
    YARD_MATERIAL_COUNT = YARD_LAMP_0 + YARD_LAMPS
} yard_material;

typedef enum yard_model
{
    YARD_OOBI,
    YARD_OODI,
    YARD_OOLI,
    YARD_OOPI,
    YARD_BLOCK,
    YARD_TREE,
    YARD_PINE,
    YARD_FLOWERS,
    YARD_CRATE,
    YARD_BARREL,
    YARD_COIN,
    YARD_FENCE,
    YARD_MODEL_COUNT
} yard_model;

static const char *const yard_model_files[YARD_MODEL_COUNT] = {
    "courtyard/character-oobi.glb",
    "courtyard/character-oodi.glb",
    "courtyard/character-ooli.glb",
    "courtyard/character-oopi.glb",
    "courtyard/block-grass-large.glb",
    "courtyard/tree.glb",
    "courtyard/tree-pine.glb",
    "courtyard/flowers.glb",
    "courtyard/crate.glb",
    "courtyard/barrel.glb",
    "courtyard/coin-gold.glb",
    "courtyard/fence-straight.glb",
};

/* A model that stands still. */
typedef struct yard_prop
{
    yard_model model;
    tb_vec3 place;
    float turn; /* radians about up */
    float scale;
} yard_prop;

static const yard_prop yard_props[] = {
    {YARD_BLOCK, {-6.6f, 0.0f, -2.4f}, 0.0f, 1.0f},
    {YARD_BLOCK, {-6.6f, 0.0f, -0.3f}, 0.0f, 1.0f},
    {YARD_TREE, {-6.7f, 1.0f, -2.5f}, 0.4f, 1.3f},
    {YARD_PINE, {-6.5f, 1.0f, -0.2f}, 1.2f, 1.1f},
    {YARD_FLOWERS, {-6.0f, 1.0f, -1.2f}, 0.0f, 1.2f},
    {YARD_BLOCK, {6.7f, 0.0f, 0.4f}, 1.5708f, 1.0f},
    {YARD_TREE, {6.8f, 1.0f, 0.4f}, 2.1f, 1.2f},
    {YARD_FLOWERS, {6.2f, 1.0f, 1.0f}, 0.8f, 1.1f},
    {YARD_CRATE, {6.2f, 0.0f, -2.6f}, 0.3f, 2.0f},
    {YARD_CRATE, {7.3f, 0.0f, -2.2f}, -0.2f, 2.0f},
    {YARD_CRATE, {6.7f, 1.0f, -2.5f}, 0.9f, 1.8f},
    {YARD_BARREL, {5.2f, 0.0f, -3.0f}, 0.0f, 2.0f},
    {YARD_BARREL, {-4.7f, 0.0f, -3.1f}, 0.7f, 2.0f},
    {YARD_FENCE, {-7.6f, 0.0f, 1.7f}, 0.0f, 1.8f},
    {YARD_FENCE, {-5.8f, 0.0f, 1.7f}, 0.0f, 1.8f},
    {YARD_FENCE, {5.8f, 0.0f, 2.4f}, 0.0f, 1.8f},
    {YARD_FENCE, {7.6f, 0.0f, 2.4f}, 0.0f, 1.8f},
};

typedef struct yard_sky
{
    const char *file; /* the photograph */
    float brightness; /* of the photograph */
    float turn;       /* of the photograph, so that its sun shines into the yard */
    tb_sky drawn;     /* where the photograph cannot be read */
    float sun;        /* the drawn sun's intensity */
} yard_sky;

static const yard_sky yard_skies[COURTYARD_SKY_COUNT] = {
    {"courtyard/skies/kloofendal_48d_partly_cloudy_puresky_2k.hdr",
     0.8f,
     -1.75f,
     {.kind = TB_SKY_PROCEDURAL,
      .zenith = {0.12f, 0.28f, 0.62f},
      .horizon = {0.55f, 0.66f, 0.78f},
      .ground = {0.22f, 0.20f, 0.18f},
      .sun_direction = {0.55f, 0.75f, 0.55f},
      .sun_color = {1.0f, 0.93f, 0.82f},
      .sun_radius = 0.03f},
     3.4f},
    {"courtyard/skies/venice_sunset_2k.hdr",
     0.6f,
     -2.16f,
     {.kind = TB_SKY_PROCEDURAL,
      .zenith = {0.10f, 0.13f, 0.30f},
      .horizon = {0.75f, 0.38f, 0.20f},
      .ground = {0.10f, 0.08f, 0.08f},
      .sun_direction = {0.75f, 0.30f, 0.50f},
      .sun_color = {1.0f, 0.55f, 0.28f},
      .sun_radius = 0.04f},
     2.6f},
    {"courtyard/skies/moonless_golf_2k.hdr",
     0.35f,
     0.0f,
     {.kind = TB_SKY_PROCEDURAL,
      .zenith = {0.006f, 0.010f, 0.030f},
      .horizon = {0.020f, 0.028f, 0.055f},
      .ground = {0.006f, 0.006f, 0.008f},
      .sun_direction = {-0.45f, 0.70f, 0.50f},
      .sun_color = {0.55f, 0.68f, 1.0f},
      .sun_radius = 0.02f},
     0.16f},
};

static const tb_vec3 yard_lamp_colors[YARD_LAMPS] = {
    {1.0f, 0.35f, 0.12f}, {0.2f, 0.55f, 1.0f},  {0.75f, 0.25f, 1.0f}, {1.0f, 0.62f, 0.25f},
    {0.25f, 1.0f, 0.55f}, {1.0f, 0.25f, 0.45f}, {0.35f, 0.8f, 1.0f},  {1.0f, 0.8f, 0.4f}};

struct courtyard_world
{
    tb_host_context *context;
    tb_renderer *renderer;
    tb_mesh *meshes[YARD_MESH_COUNT];
    tb_mesh *lantern;
    tb_texture *slabs;
    tb_texture *ripples;
    tb_material *materials[YARD_MATERIAL_COUNT];
    tb_render_model *models[YARD_MODEL_COUNT];
    courtyard_fire *fire;
    courtyard_marks *marks;
    tb_sky_image photograph; /* of the sky set, when it is one */
    tb_light_id sun;
    tb_light_id lamps[YARD_LAMPS];
    tb_light_id lanterns[FAIR_LANTERNS]; /* lit while the fair is on */
};

/* ---------------------------------------------------------------------------
 * Making it.
 * ------------------------------------------------------------------------- */

/* Light and dark slabs of stone with a thin joint between them, each slab a
 * shade of its own. */
static tb_texture *yard_make_slabs(tb_renderer *renderer, tb_jobs *jobs)
{
    const uint32_t slab = FLOOR_SIDE / FLOOR_SLABS;
    const size_t size = (size_t)FLOOR_SIDE * FLOOR_SIDE * 4u;
    uint8_t *const pixels = (uint8_t *)tb_malloc(size);
    tb_texture *texture = NULL;

    for (uint32_t y = 0; y < FLOOR_SIDE; y++)
    {
        for (uint32_t x = 0; x < FLOOR_SIDE; x++)
        {
            const uint32_t column = x / slab;
            const uint32_t row = y / slab;
            const bool joint = x % slab < 2u || y % slab < 2u;
            const float vein = sinf((float)x * 0.049f + (float)row * 2.0f +
                                    3.0f * sinf((float)y * 0.021f + (float)column * 1.7f));
            const float shade = (float)((column * 7u + row * 13u) % 5u) * 4.0f;
            const float stone = ((column + row) % 2u == 0u ? 196.0f : 92.0f) + shade +
                                (vein > 0.96f ? 22.0f : 4.0f * vein);
            const uint8_t value = joint ? 48u : (uint8_t)stone;
            uint8_t *const texel = &pixels[((size_t)y * FLOOR_SIDE + x) * 4u];
            texel[0] = value;
            texel[1] = (uint8_t)((uint32_t)value * 97u / 100u);
            texel[2] = (uint8_t)((uint32_t)value * 92u / 100u);
            texel[3] = 255u;
        }
    }
    texture =
        tb_texture_create(renderer,
                          TB_TEMPORARY(tb_texture_desc, .width = FLOOR_SIDE, .height = FLOOR_SIDE,
                                       .name = "courtyard slabs", .compressed = true, .jobs = jobs),
                          pixels, size);
    tb_free(pixels);
    return texture;
}

/* The normals of water that a little wind moves: waves of several lengths and
 * ways, each a whole number of times across, so that the texture repeats. */
static tb_texture *yard_make_ripples(tb_renderer *renderer, tb_jobs *jobs)
{
    static const struct
    {
        float across;
        float down;
        float phase;
        float slope;
    } waves[RIPPLE_WAVES] = {{2, 1, 0.0f, 0.09f},  {-1, 3, 1.3f, 0.08f}, {4, -2, 2.1f, 0.07f},
                             {3, 5, 4.0f, 0.06f},  {-6, 3, 0.7f, 0.05f}, {7, 4, 5.2f, 0.04f},
                             {-5, -9, 3.3f, 0.04f}};
    const size_t size = (size_t)RIPPLE_SIDE * RIPPLE_SIDE * 4u;
    uint8_t *const pixels = (uint8_t *)tb_malloc(size);
    tb_texture *texture = NULL;

    for (uint32_t y = 0; y < RIPPLE_SIDE; y++)
    {
        for (uint32_t x = 0; x < RIPPLE_SIDE; x++)
        {
            tb_vec3 normal = {0.0f, 0.0f, 1.0f};
            uint8_t *const texel = &pixels[((size_t)y * RIPPLE_SIDE + x) * 4u];
            for (size_t wave = 0; wave < RIPPLE_WAVES; wave++)
            {
                const float along = (waves[wave].across * (float)x + waves[wave].down * (float)y) *
                                    2.0f * TB_PI / (float)RIPPLE_SIDE;
                const float length = hypotf(waves[wave].across, waves[wave].down);
                const float slope = waves[wave].slope * cosf(along + waves[wave].phase) / length;
                normal.x -= slope * waves[wave].across;
                normal.y -= slope * waves[wave].down;
            }
            normal = tb_vec3_normalize(normal);
            texel[0] = (uint8_t)(127.5f + 127.5f * normal.x);
            texel[1] = (uint8_t)(127.5f + 127.5f * normal.y);
            texel[2] = (uint8_t)(127.5f + 127.5f * normal.z);
            texel[3] = 255u;
        }
    }
    texture =
        tb_texture_create(renderer,
                          TB_TEMPORARY(tb_texture_desc, .width = RIPPLE_SIDE, .height = RIPPLE_SIDE,
                                       .content = TB_TEXTURE_NORMAL, .name = "courtyard ripples",
                                       .compressed = true, .jobs = jobs),
                          pixels, size);
    tb_free(pixels);
    return texture;
}

/* What light goes through: a clear ball, a frosted pane, an amber one, and the
 * pool's water. */
static void yard_make_glass(courtyard_world *world, tb_jobs *jobs)
{
    tb_material_desc glass = TB_MATERIAL_DESC_INIT;
    tb_material_desc water = TB_MATERIAL_DESC_INIT;

    glass.transmission = 1.0f;
    glass.roughness = 0.0f;
    glass.thickness = 0.7f;
    world->materials[YARD_GLASS] = tb_material_create(world->renderer, &glass);
    glass.thickness = 0.0f;
    glass.base_color_factor = TB_LITERAL(tb_vec4){0.95f, 0.55f, 0.15f, 1.0f};
    world->materials[YARD_AMBER] = tb_material_create(world->renderer, &glass);
    glass.base_color_factor = TB_LITERAL(tb_vec4){0.80f, 0.94f, 0.90f, 1.0f};
    glass.roughness = 0.4f;
    world->materials[YARD_FROSTED] = tb_material_create(world->renderer, &glass);

    world->ripples = yard_make_ripples(world->renderer, jobs);
    water.transmission = 1.0f;
    water.roughness = 0.03f;
    water.index_of_refraction = 1.33f;
    water.thickness = 4.0f;
    water.attenuation_color = TB_LITERAL(tb_vec3){0.18f, 0.62f, 0.66f};
    water.attenuation_distance = 0.6f;
    water.normal = world->ripples;
    water.normal_scale = 0.6f;
    water.detail_normal = world->ripples;
    water.detail_normal_scale = 0.5f;
    /* Tiles as wide as they are deep, on the pool's top. */
    water.uv_scale = TB_LITERAL(tb_vec2){YARD_POOL_WIDTH / 1.6f, YARD_POOL_DEPTH / 1.6f};
    water.detail_uv_scale = TB_LITERAL(tb_vec2){YARD_POOL_WIDTH / 0.9f, YARD_POOL_DEPTH / 0.9f};
    world->materials[YARD_WATER] = tb_material_create(world->renderer, &water);
}

static tb_material *yard_surface(tb_renderer *renderer, tb_vec3 color, float roughness,
                                 float metallic)
{
    tb_material_desc desc = TB_MATERIAL_DESC_INIT;

    desc.base_color_factor = TB_LITERAL(tb_vec4){color.x, color.y, color.z, 1.0f};
    desc.roughness = roughness;
    desc.metallic = metallic;
    return tb_material_create(renderer, &desc);
}

static void yard_make_materials(courtyard_world *world, tb_jobs *jobs)
{
    static const struct
    {
        yard_material material;
        tb_vec3 color;
        float roughness;
        float metallic;
    } surfaces[] = {
        {YARD_PLASTER, {0.80f, 0.78f, 0.74f}, 0.9f, 0.0f},
        {YARD_RED, {0.70f, 0.07f, 0.05f}, 0.8f, 0.0f},
        {YARD_GREEN, {0.08f, 0.45f, 0.12f}, 0.8f, 0.0f},
        {YARD_STONE, {0.62f, 0.60f, 0.56f}, 0.6f, 0.0f},
        {YARD_CHROME, {0.95f, 0.95f, 0.96f}, 0.03f, 1.0f},
        {YARD_GOLD, {1.00f, 0.76f, 0.33f}, 0.15f, 1.0f},
        {YARD_COPPER, {0.95f, 0.50f, 0.36f}, 0.30f, 1.0f},
        {YARD_MIRROR, {0.92f, 0.94f, 0.95f}, 0.02f, 1.0f},
        {YARD_BLUE_GLOSS, {0.05f, 0.16f, 0.75f}, 0.12f, 0.0f},
        {YARD_ORANGE, {0.95f, 0.36f, 0.04f}, 0.5f, 0.0f},
    };
    tb_material_desc floor = TB_MATERIAL_DESC_INIT;

    world->slabs = yard_make_slabs(world->renderer, jobs);
    floor.base_color = world->slabs;
    floor.roughness = 0.18f;
    floor.uv_scale = TB_LITERAL(tb_vec2){4.0f, 4.0f};
    world->materials[YARD_FLOOR] = tb_material_create(world->renderer, &floor);
    for (size_t index = 0; index < sizeof(surfaces) / sizeof(surfaces[0]); index++)
    {
        world->materials[surfaces[index].material] =
            yard_surface(world->renderer, surfaces[index].color, surfaces[index].roughness,
                         surfaces[index].metallic);
    }
    yard_make_glass(world, jobs);
    for (int lamp = 0; lamp < YARD_LAMPS; lamp++)
    {
        tb_material_desc desc = TB_MATERIAL_DESC_INIT;
        desc.base_color_factor = TB_LITERAL(tb_vec4){0.0f, 0.0f, 0.0f, 1.0f};
        desc.emissive_factor = tb_vec3_scale(yard_lamp_colors[lamp], 8.0f);
        world->materials[YARD_LAMP_0 + lamp] = tb_material_create(world->renderer, &desc);
    }
}

tb_texture *courtyard_load_texture(tb_host_context *context, const char *path,
                                   tb_texture_content content)
{
    tb_bitmap *bitmap = NULL;
    tb_bitmap *rgba = NULL;
    tb_bitmap_info info = {0};
    tb_bitmap_error error = TB_ZERO;
    tb_texture *texture = NULL;

    if (tb_bitmap_load(tb_host_context_files(context), path, NULL, NULL, &bitmap, &error) !=
        TB_BITMAP_OK)
    {
        tb_host_context_log(context, "%s", error.message);
        return NULL;
    }
    rgba = tb_bitmap_convert(bitmap, TB_BITMAP_RGBA8, NULL);
    tb_bitmap_info_of(rgba, &info);
    texture =
        tb_texture_create(tb_host_context_renderer(context),
                          TB_TEMPORARY(tb_texture_desc, .width = info.width, .height = info.height,
                                       .content = content, .name = path, .compressed = true),
                          tb_bitmap_const_pixels(rgba), info.size);
    tb_bitmap_destroy(rgba);
    tb_bitmap_destroy(bitmap);
    return texture;
}

/* A shape that is drawn simpler the farther away it is. */
static tb_mesh *yard_make_shape(tb_renderer *renderer, tb_mesh_shape shape, uint32_t detail)
{
    tb_mesh_vertex *vertices = NULL;
    uint32_t *indices = NULL;
    size_t vertex_count = 0;
    size_t index_count = 0;
    tb_mesh_levels levels = TB_MESH_LEVELS_INIT;
    tb_mesh *mesh = NULL;

    tb_mesh_generate(shape, detail, &vertices, &vertex_count, &indices, &index_count);
    tb_mesh_levels_make(vertices, vertex_count, indices, index_count, &levels);
    mesh = tb_mesh_create_levels(renderer, vertices, vertex_count, levels.levels, levels.count);
    tb_mesh_levels_release(&levels);
    tb_free(vertices);
    tb_free(indices);
    return mesh;
}

courtyard_world *courtyard_world_create(tb_host_context *context)
{
    static const tb_mesh_shape shapes[YARD_MESH_COUNT] = {TB_MESH_CUBE,     TB_MESH_SPHERE,
                                                          TB_MESH_CYLINDER, TB_MESH_CONE,
                                                          TB_MESH_TORUS,    TB_MESH_CAPSULE};
    courtyard_world *const world = (courtyard_world *)tb_calloc(1, sizeof(*world));
    /* What compresses the textures, while they load. */
    tb_jobs *const jobs = tb_jobs_create(NULL);
    const tb_render_model_options models = {.jobs = jobs};
    bool loaded = true;

    world->context = context;
    world->renderer = tb_host_context_renderer(context);
    for (size_t index = 0; index < YARD_MESH_COUNT; index++)
    {
        world->meshes[index] = yard_make_shape(world->renderer, shapes[index], 48);
    }
    world->lantern = yard_make_shape(world->renderer, TB_MESH_SPHERE, YARD_LANTERN_SEGMENTS);
    yard_make_materials(world, jobs);
    for (size_t index = 0; loaded && index < YARD_MODEL_COUNT; index++)
    {
        tb_model_error error = TB_ZERO;
        if (tb_render_model_load(world->renderer, tb_host_context_files(context),
                                 yard_model_files[index], &models, &world->models[index],
                                 &error) != TB_MODEL_OK)
        {
            tb_host_context_log(context, "%s: %s", yard_model_files[index], error.message);
            loaded = false;
        }
    }
    tb_jobs_destroy(jobs);
    world->fire = courtyard_fire_create(context);
    world->marks = courtyard_marks_create(context);
    if (!loaded || world->fire == NULL || world->marks == NULL)
    {
        courtyard_world_destroy(world);
        return NULL;
    }
    return world;
}

static void yard_put_out_lanterns(courtyard_world *world)
{
    for (size_t lantern = 0; lantern < FAIR_LANTERNS; lantern++)
    {
        tb_renderer_remove_light(world->renderer, world->lanterns[lantern]);
        world->lanterns[lantern] = TB_LITERAL(tb_light_id){0};
    }
}

void courtyard_world_destroy(courtyard_world *world)
{
    if (world == NULL)
    {
        return;
    }
    tb_renderer_remove_light(world->renderer, world->sun);
    for (int lamp = 0; lamp < YARD_LAMPS; lamp++)
    {
        tb_renderer_remove_light(world->renderer, world->lamps[lamp]);
    }
    yard_put_out_lanterns(world);
    courtyard_fire_destroy(world->fire);
    courtyard_marks_destroy(world->marks);
    tb_renderer_set_sky(world->renderer, NULL);
    tb_sky_unload(world->renderer, &world->photograph);
    for (size_t index = 0; index < YARD_MODEL_COUNT; index++)
    {
        tb_render_model_destroy(world->renderer, world->models[index]);
    }
    for (size_t index = 0; index < YARD_MATERIAL_COUNT; index++)
    {
        tb_material_destroy(world->renderer, world->materials[index]);
    }
    tb_texture_destroy(world->renderer, world->slabs);
    tb_texture_destroy(world->renderer, world->ripples);
    for (size_t index = 0; index < YARD_MESH_COUNT; index++)
    {
        tb_mesh_destroy(world->renderer, world->meshes[index]);
    }
    tb_mesh_destroy(world->renderer, world->lantern);
    tb_free(world);
}

/* ---------------------------------------------------------------------------
 * Light.
 * ------------------------------------------------------------------------- */

void courtyard_world_set_sky(courtyard_world *world, courtyard_sky sky)
{
    const yard_sky *const chosen = &yard_skies[sky];
    const tb_sky_load_options options = {.brightness = chosen->brightness, .turn = chosen->turn};
    tb_vfs *const files = tb_host_context_files(world->context);
    tb_sky_image photograph = TB_ZERO;
    tb_light sun = TB_LIGHT_INIT;
    bool shines = true;

    sun.kind = TB_LIGHT_DIRECTIONAL;
    sun.direction = tb_vec3_negate(chosen->drawn.sun_direction);
    sun.color = chosen->drawn.sun_color;
    sun.intensity = chosen->sun;
    if (tb_sky_load(world->renderer, files, chosen->file, &options, &photograph, NULL) ==
        TB_BITMAP_OK)
    {
        tb_renderer_set_sky(world->renderer, &photograph.sky);
        shines = photograph.has_sun;
        sun = photograph.has_sun ? photograph.sun : sun;
    }
    else
    {
        tb_renderer_set_sky(world->renderer, &chosen->drawn);
    }
    tb_sky_unload(world->renderer, &world->photograph);
    world->photograph = photograph;
    tb_renderer_remove_light(world->renderer, world->sun);
    world->sun = shines ? tb_renderer_add_light(world->renderer, &sun) : TB_LITERAL(tb_light_id){0};
}

/* Where a lamp is: some go along the colonnade and back, at a height and a pace
 * of their own; the others float round places about the yard. */
static tb_vec3 yard_lamp_place(int lamp, double seconds)
{
    static const tb_vec3 about[YARD_LAMPS - YARD_COLONNADE_LAMPS] = {{-6.0f, 2.3f, 3.0f},
                                                                     {5.6f, 1.7f, -0.9f},
                                                                     {-3.9f, 1.1f, -1.6f},
                                                                     {2.9f, 0.9f, 3.4f},
                                                                     {-1.2f, 1.6f, 3.3f}};
    const float turn = (float)(seconds * (0.35 + 0.1 * lamp)) + (float)lamp * 2.1f;
    if (lamp >= YARD_COLONNADE_LAMPS)
    {
        const tb_vec3 float_by = {0.5f * sinf(turn), 0.25f * sinf(turn * 1.9f),
                                  0.4f * cosf(turn * 1.3f)};
        return tb_vec3_add(about[lamp - YARD_COLONNADE_LAMPS], float_by);
    }
    return TB_LITERAL(tb_vec3){6.5f * sinf(turn),
                               1.4f + 0.6f * (float)lamp + 0.3f * sinf(turn * 2.3f),
                               -6.2f + 0.5f * cosf(turn * 1.7f)};
}

static void yard_place_lanterns(courtyard_world *world, double seconds)
{
    for (size_t lantern = 0; lantern < FAIR_LANTERNS; lantern++)
    {
        tb_light light = TB_LIGHT_INIT;
        light.position = fair_lantern(lantern, seconds);
        light.color = yard_lamp_colors[lantern % YARD_LAMPS];
        light.intensity = 0.8f;
        light.range = 3.2f;
        light.source_radius = YARD_LANTERN_RADIUS + 0.02f;
        if (!tb_renderer_set_light(world->renderer, world->lanterns[lantern], &light))
        {
            world->lanterns[lantern] = tb_renderer_add_light(world->renderer, &light);
        }
    }
}

void courtyard_world_place_lights(courtyard_world *world, double seconds,
                                  const courtyard_options *options)
{
    for (int lamp = 0; lamp < YARD_LAMPS; lamp++)
    {
        tb_light light = TB_LIGHT_INIT;
        light.position = yard_lamp_place(lamp, seconds);
        light.color = yard_lamp_colors[lamp];
        light.intensity = lamp < YARD_COLONNADE_LAMPS ? 3.0f : 1.2f;
        light.range = lamp < YARD_COLONNADE_LAMPS ? 9.0f : 6.0f;
        /* Past the lamp's own sphere, which would shadow all it lights. */
        light.source_radius = YARD_LAMP_SOURCE;
        if (!tb_renderer_set_light(world->renderer, world->lamps[lamp], &light))
        {
            world->lamps[lamp] = tb_renderer_add_light(world->renderer, &light);
        }
    }
    courtyard_fire_update(world->fire, seconds, options->fire);
    courtyard_marks_update(world->marks, seconds);
    if (options->fair)
    {
        yard_place_lanterns(world, seconds);
    }
    else
    {
        yard_put_out_lanterns(world);
    }
}

/* ---------------------------------------------------------------------------
 * Drawing it.
 * ------------------------------------------------------------------------- */

/* What the draws of a frame share: everything is an object of its own, in
 * the same order every frame, so that the renderer follows it. */
typedef struct yard_frame
{
    const courtyard_world *world;
    uint64_t object;
} yard_frame;

static void yard_shape(yard_frame *frame, yard_mesh mesh, yard_material material, tb_vec3 place,
                       tb_quat turn, tb_vec3 size)
{
    const courtyard_world *const world = frame->world;

    frame->object++;
    tb_renderer_set_object(world->renderer, frame->object);
    tb_renderer_draw_mesh_material(world->renderer, world->meshes[mesh],
                                   tb_mat4_from_trs(place, turn, size), world->materials[material]);
}

static void yard_still(yard_frame *frame, yard_mesh mesh, yard_material material, tb_vec3 place,
                       tb_vec3 size)
{
    yard_shape(frame, mesh, material, place, tb_quat_identity(), size);
}

static void yard_draw_model(yard_frame *frame, yard_model model, tb_vec3 place, float turn,
                            float scale, const char *clip, double seconds)
{
    const courtyard_world *const world = frame->world;
    const tb_quat about = tb_quat_from_axis_angle(TB_LITERAL(tb_vec3){0, 1, 0}, turn);

    frame->object++;
    tb_renderer_set_object(world->renderer, frame->object);
    tb_renderer_draw_model(
        world->renderer,
        TB_TEMPORARY(tb_render_model_draw, .model = world->models[model],
                     .transform =
                         tb_mat4_from_trs(place, about, TB_LITERAL(tb_vec3){scale, scale, scale}),
                     .clip = clip == NULL ? NULL : tb_render_model_clip(world->models[model], clip),
                     .time = (float)seconds));
}

static void yard_draw_walls(yard_frame *frame)
{
    const float depth = YARD_FRONT - YARD_BACK;
    const float side_depth = YARD_WALL_FRONT - YARD_BACK;
    const float side_middle = (YARD_WALL_FRONT + YARD_BACK) * 0.5f;
    const float wall_middle = YARD_WALL_HEIGHT * 0.5f;

    yard_still(frame, YARD_CUBE, YARD_FLOOR,
               TB_LITERAL(tb_vec3){0, -0.1f, (YARD_FRONT + YARD_BACK) * 0.5f},
               TB_LITERAL(tb_vec3){YARD_HALF_WIDTH * 2.0f, 0.2f, depth});
    yard_still(frame, YARD_CUBE, YARD_PLASTER,
               TB_LITERAL(tb_vec3){0, wall_middle, YARD_BACK - 0.15f},
               TB_LITERAL(tb_vec3){YARD_HALF_WIDTH * 2.0f + 0.6f, YARD_WALL_HEIGHT, 0.3f});
    yard_still(frame, YARD_CUBE, YARD_RED,
               TB_LITERAL(tb_vec3){-YARD_HALF_WIDTH - 0.15f, wall_middle, side_middle},
               TB_LITERAL(tb_vec3){0.3f, YARD_WALL_HEIGHT, side_depth});
    yard_still(frame, YARD_CUBE, YARD_GREEN,
               TB_LITERAL(tb_vec3){YARD_HALF_WIDTH + 0.15f, wall_middle, side_middle},
               TB_LITERAL(tb_vec3){0.3f, YARD_WALL_HEIGHT, side_depth});
    /* The colonnade: a roof along the back wall, on columns. */
    yard_still(frame, YARD_CUBE, YARD_PLASTER, TB_LITERAL(tb_vec3){0, 4.0f, -6.2f},
               TB_LITERAL(tb_vec3){YARD_HALF_WIDTH * 2.0f, 0.3f, 3.6f});
    for (int column = 0; column < YARD_COLUMNS; column++)
    {
        const float x = -7.5f + 3.0f * (float)column;
        yard_still(frame, YARD_CYLINDER, YARD_STONE, TB_LITERAL(tb_vec3){x, 1.925f, -4.8f},
                   TB_LITERAL(tb_vec3){0.55f, 3.85f, 0.55f});
        yard_still(frame, YARD_CUBE, YARD_STONE, TB_LITERAL(tb_vec3){x, 0.12f, -4.8f},
                   TB_LITERAL(tb_vec3){0.8f, 0.24f, 0.8f});
        yard_still(frame, YARD_CUBE, YARD_STONE, TB_LITERAL(tb_vec3){x, 3.75f, -4.8f},
                   TB_LITERAL(tb_vec3){0.8f, 0.2f, 0.8f});
    }
    /* A mirror on the green wall. */
    yard_still(frame, YARD_CUBE, YARD_MIRROR,
               TB_LITERAL(tb_vec3){YARD_HALF_WIDTH - 0.04f, 2.2f, -1.6f},
               TB_LITERAL(tb_vec3){0.06f, 3.0f, 4.0f});
}

/* The shapes: a chrome sphere over a pedestal, and others that turn about
 * themselves round it. */
static void yard_draw_shapes(yard_frame *frame, double seconds)
{
    const float t = (float)seconds;
    const tb_quat spin = tb_quat_from_axis_angle(TB_LITERAL(tb_vec3){0, 1, 0}, t * 0.6f);
    const tb_quat tumble = tb_quat_mul(
        spin, tb_quat_from_axis_angle(TB_LITERAL(tb_vec3){1, 0, 0}, 0.9f + 0.4f * sinf(t)));

    yard_still(frame, YARD_CYLINDER, YARD_STONE, TB_LITERAL(tb_vec3){0, 0.25f, -0.6f},
               TB_LITERAL(tb_vec3){2.6f, 0.5f, 2.6f});
    yard_still(frame, YARD_SPHERE, YARD_CHROME,
               TB_LITERAL(tb_vec3){0, 1.45f + 0.12f * sinf(t * 1.1f), -0.6f},
               TB_LITERAL(tb_vec3){1.6f, 1.6f, 1.6f});
    yard_shape(frame, YARD_TORUS, YARD_GOLD, TB_LITERAL(tb_vec3){-2.6f, 1.1f, 0.4f}, tumble,
               TB_LITERAL(tb_vec3){1.3f, 1.3f, 1.3f});
    yard_shape(frame, YARD_CUBE, YARD_BLUE_GLOSS, TB_LITERAL(tb_vec3){2.6f, 1.0f, 0.3f}, tumble,
               TB_LITERAL(tb_vec3){0.8f, 0.8f, 0.8f});
    yard_shape(frame, YARD_CONE, YARD_ORANGE, TB_LITERAL(tb_vec3){1.9f, 0.6f, 2.2f}, spin,
               TB_LITERAL(tb_vec3){0.9f, 1.2f, 0.9f});
    yard_shape(frame, YARD_CAPSULE, YARD_COPPER, TB_LITERAL(tb_vec3){-1.9f, 0.9f, 2.3f}, tumble,
               TB_LITERAL(tb_vec3){0.9f, 0.9f, 0.9f});
    yard_still(frame, YARD_SPHERE, YARD_GLASS, TB_LITERAL(tb_vec3){0.4f, 0.5f, 2.5f},
               TB_LITERAL(tb_vec3){1.0f, 1.0f, 1.0f});
}

/* The pool within its rim, its two layers of ripples going their own ways, and
 * a pane of glass at each end of it. */
static void yard_draw_pool(yard_frame *frame, double seconds)
{
    const float across = YARD_POOL_WIDTH + 2.0f * YARD_POOL_RIM_WIDTH;
    const float t = (float)fmod(seconds, 1000.0);
    const tb_vec3 pane = {1.5f, 2.0f, 0.04f};

    for (int side = -1; side <= 1; side += 2)
    {
        const float half = (float)side * 0.5f;
        yard_still(
            frame, YARD_CUBE, YARD_STONE,
            TB_LITERAL(tb_vec3){0.0f, YARD_POOL_RIM * 0.5f,
                                YARD_POOL_MIDDLE + half * (YARD_POOL_DEPTH + YARD_POOL_RIM_WIDTH)},
            TB_LITERAL(tb_vec3){across, YARD_POOL_RIM, YARD_POOL_RIM_WIDTH});
        yard_still(frame, YARD_CUBE, YARD_STONE,
                   TB_LITERAL(tb_vec3){half * (YARD_POOL_WIDTH + YARD_POOL_RIM_WIDTH),
                                       YARD_POOL_RIM * 0.5f, YARD_POOL_MIDDLE},
                   TB_LITERAL(tb_vec3){YARD_POOL_RIM_WIDTH, YARD_POOL_RIM, YARD_POOL_DEPTH});
        yard_shape(frame, YARD_CUBE, side < 0 ? YARD_AMBER : YARD_FROSTED,
                   TB_LITERAL(tb_vec3){(float)side * 4.2f, 1.0f, 4.2f},
                   tb_quat_from_axis_angle(TB_LITERAL(tb_vec3){0, 1, 0}, (float)side * -0.35f),
                   pane);
    }
    /* Whole turns of the texture in the time that t takes to begin again. */
    tb_material_set_offsets(frame->world->materials[YARD_WATER],
                            TB_LITERAL(tb_vec2){0.031f * t, 0.012f * t},
                            TB_LITERAL(tb_vec2){-0.023f * t, 0.042f * t});
    yard_still(frame, YARD_CUBE, YARD_WATER,
               TB_LITERAL(tb_vec3){0.0f, YARD_POOL_WATER * 0.5f, YARD_POOL_MIDDLE},
               TB_LITERAL(tb_vec3){YARD_POOL_WIDTH, YARD_POOL_WATER, YARD_POOL_DEPTH});
}

/* How far round the yard a walker is, in radians. */
static float yard_walker_angle(int walker, double seconds)
{
    const double round = seconds * (double)(COURTYARD_WALK_SPEED / YARD_WALK_RADIUS);

    return (float)round + (float)walker * TB_PI * 2.0f / (float)COURTYARD_WALKERS;
}

tb_vec3 courtyard_walker_place(int walker, double seconds)
{
    const float angle = yard_walker_angle(walker, seconds);

    return TB_LITERAL(tb_vec3){YARD_WALK_RADIUS * cosf(angle), 0.0f,
                               -0.4f - YARD_WALK_RADIUS * 0.8f * sinf(angle)};
}

static void yard_draw_characters(yard_frame *frame, double seconds)
{
    for (int walker = 0; walker < COURTYARD_WALKERS; walker++)
    {
        yard_draw_model(frame, (yard_model)(YARD_OOBI + walker),
                        courtyard_walker_place(walker, seconds),
                        yard_walker_angle(walker, seconds) + TB_PI, YARD_CHARACTER_SCALE, "walk",
                        seconds + 0.13 * (double)walker);
    }
    /* Two in the shade of the colonnade, who stand and talk. */
    yard_draw_model(frame, YARD_OODI, TB_LITERAL(tb_vec3){-3.2f, 0.0f, -6.4f}, 1.3f,
                    YARD_CHARACTER_SCALE, "idle", seconds);
    yard_draw_model(frame, YARD_OOPI, TB_LITERAL(tb_vec3){-1.9f, 0.0f, -6.2f}, -1.5f,
                    YARD_CHARACTER_SCALE, "emote-yes", seconds);
}

/* The fair's lanterns, hills, glass and visitors. */
static void yard_draw_fair(yard_frame *frame, double seconds)
{
    static const yard_model plants[] = {YARD_TREE, YARD_PINE, YARD_FLOWERS, YARD_PINE, YARD_TREE};
    static const yard_material glasses[] = {YARD_AMBER, YARD_FROSTED};
    const courtyard_world *const world = frame->world;
    const float across = 2.0f * YARD_LANTERN_RADIUS;

    for (size_t lantern = 0; lantern < FAIR_LANTERNS; lantern++)
    {
        frame->object++;
        tb_renderer_set_object(world->renderer, frame->object);
        tb_renderer_draw_mesh_material(
            world->renderer, world->lantern,
            tb_mat4_from_trs(fair_lantern(lantern, seconds), tb_quat_identity(),
                             TB_LITERAL(tb_vec3){across, across, across}),
            world->materials[YARD_LAMP_0 + lantern % YARD_LAMPS]);
    }
    for (size_t hill = 0; hill < FAIR_HILLS; hill++)
    {
        const fair_place base = fair_hill(hill);
        const tb_vec3 top = tb_vec3_add(base.position, TB_LITERAL(tb_vec3){0.0f, 1.0f, 0.0f});
        yard_draw_model(frame, YARD_BLOCK, base.position, 0.0f, 1.0f, NULL, 0.0);
        yard_draw_model(frame, plants[hill % (sizeof(plants) / sizeof(plants[0]))], top, base.turn,
                        1.2f, NULL, 0.0);
    }
    for (size_t glass = 0; glass < FAIR_GLASS; glass++)
    {
        const fair_place base = fair_glass(glass);
        yard_shape(frame, YARD_CUBE, glasses[glass % 2u],
                   tb_vec3_add(base.position, TB_LITERAL(tb_vec3){0.0f, 0.6f, 0.0f}),
                   tb_quat_from_axis_angle(TB_LITERAL(tb_vec3){0, 1, 0}, base.turn),
                   TB_LITERAL(tb_vec3){1.1f, 1.2f, 0.04f});
        yard_still(frame, YARD_SPHERE, YARD_GLASS,
                   tb_vec3_add(base.position, TB_LITERAL(tb_vec3){0.9f, 0.3f, 0.5f}),
                   TB_LITERAL(tb_vec3){0.6f, 0.6f, 0.6f});
    }
    for (size_t visitor = 0; visitor < FAIR_VISITORS; visitor++)
    {
        const fair_place on_ring = fair_visitor(visitor, seconds);
        yard_draw_model(frame, (yard_model)(YARD_OOBI + visitor % COURTYARD_WALKERS),
                        on_ring.position, on_ring.turn, YARD_VISITOR_SCALE, "walk",
                        seconds + 0.17 * (double)visitor);
    }
}

/* The brazier: a bowl of stone on a foot, its coals below its rim. */
static void yard_draw_brazier(yard_frame *frame)
{
    const tb_vec3 coals = courtyard_fire_place();

    yard_still(frame, YARD_CYLINDER, YARD_STONE, TB_LITERAL(tb_vec3){coals.x, 0.06f, coals.z},
               TB_LITERAL(tb_vec3){0.7f, 0.12f, 0.7f});
    yard_still(frame, YARD_CYLINDER, YARD_STONE,
               TB_LITERAL(tb_vec3){coals.x, coals.y * 0.5f, coals.z},
               TB_LITERAL(tb_vec3){0.25f, coals.y, 0.25f});
    yard_still(frame, YARD_CYLINDER, YARD_COPPER,
               TB_LITERAL(tb_vec3){coals.x, coals.y - 0.1f, coals.z},
               TB_LITERAL(tb_vec3){0.8f, 0.2f, 0.8f});
}

void courtyard_world_draw(const courtyard_world *world, double seconds,
                          const courtyard_options *options)
{
    yard_frame frame = {.world = world};

    yard_draw_walls(&frame);
    yard_draw_shapes(&frame, seconds);
    yard_draw_pool(&frame, seconds);
    for (size_t index = 0; index < sizeof(yard_props) / sizeof(yard_props[0]); index++)
    {
        const yard_prop *const prop = &yard_props[index];
        yard_draw_model(&frame, prop->model, prop->place, prop->turn, prop->scale, NULL, 0.0);
    }
    for (int coin = 0; coin < 5; coin++)
    {
        const tb_vec3 place = {-2.4f + 1.2f * (float)coin,
                               0.7f + 0.1f * sinf((float)seconds * 2.0f + (float)coin),
                               YARD_POOL_MIDDLE};
        yard_draw_model(&frame, YARD_COIN, place, (float)seconds * 2.0f + (float)coin * 0.5f, 1.4f,
                        NULL, 0.0);
    }
    yard_draw_characters(&frame, seconds);
    for (int lamp = 0; lamp < YARD_LAMPS; lamp++)
    {
        yard_still(&frame, YARD_SPHERE, (yard_material)(YARD_LAMP_0 + lamp),
                   yard_lamp_place(lamp, seconds),
                   TB_LITERAL(tb_vec3){2.0f * YARD_LAMP_RADIUS, 2.0f * YARD_LAMP_RADIUS,
                                       2.0f * YARD_LAMP_RADIUS});
    }
    yard_draw_brazier(&frame);
    if (options->marks)
    {
        courtyard_marks_draw(world->marks);
    }
    if (options->fire)
    {
        courtyard_fire_draw(world->fire);
    }
    if (options->fair)
    {
        yard_draw_fair(&frame, seconds);
    }
    tb_renderer_set_object(world->renderer, 0);
}
