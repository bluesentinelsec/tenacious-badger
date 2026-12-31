/* What is seen of the foundry: its sectors' faces in their materials, its lamps with their
 * fixtures, pipes along its corridors, lava, water, glass, smoke, sparks, and marks. */
#include "foundry.h"
#include "foundry_map.h"

#include "badger/bitmap.h"
#include "badger/decals.h"
#include "badger/fmt.h"
#include "badger/jobs.h"
#include "badger/light.h"
#include "badger/material.h"
#include "badger/memory.h"
#include "badger/particles.h"
#include "badger/renderer.h"

#include <math.h>

/* Cells a side of a part of the map, whose faces in one material are one mesh: small enough
 * that what is out of view is left out. */
#define PART_CELLS 8
#define PARTS_ACROSS ((FOUNDRY_COLUMNS + PART_CELLS - 1) / PART_CELLS)
#define PARTS_DOWN ((FOUNDRY_ROWS + PART_CELLS - 1) / PART_CELLS)
#define PART_FACES (PART_CELLS * PART_CELLS * FOUNDRY_CELL_FACES)

/* The pictures of a surface: its color, its normals, and its occlusion, roughness and metal. */
#define PICTURES 3
#define DRAWN_SIDE 256u
#define MOST_LAMPS 32u
#define MARK_PICTURES 4
/* Seconds of a clock that a frame catches up with at most. */
#define MOST_BEHIND 0.25
#define EFFECT_COUNT 5

typedef enum world_step
{
    STEP_MAP = FOUNDRY_SURFACE_COUNT, /* after a step for each surface */
    STEP_REST,
    STEP_COUNT
} world_step;

typedef struct surface_look
{
    const char *name; /* of its files; NULL for lava, which is drawn in code */
    float meters;     /* that its picture is across */
} surface_look;

static const surface_look looks[FOUNDRY_SURFACE_COUNT] = {
    TB_ENTRY(FOUNDRY_PLATES, {"metal_plate_02", 3.0f}),
    TB_ENTRY(FOUNDRY_GRID, {"rusty_metal_grid", 2.0f}),
    TB_ENTRY(FOUNDRY_SLABS, {"concrete_slab_wall_02", 3.0f}),
    TB_ENTRY(FOUNDRY_TREAD, {"metal_plate", 1.5f}),
    TB_ENTRY(FOUNDRY_TILES, {"large_grey_tiles", 3.0f}),
    TB_ENTRY(FOUNDRY_IRON, {"corrugated_iron_02", 2.0f}),
    TB_ENTRY(FOUNDRY_ROCK, {"dark_rock", 4.0f}),
    TB_ENTRY(FOUNDRY_PAINT, {"blue_metal_plate", 2.5f}),
    TB_ENTRY(FOUNDRY_LAVA, {NULL, 4.0f}),
};

/* A pipe, from one end to the other. */
typedef struct world_pipe
{
    tb_vec3 from;
    tb_vec3 to;
    float across;
} world_pipe;

static const world_pipe pipes[] = {
    {{30.4f, 2.7f, 42.0f}, {30.4f, 2.7f, 46.0f}, 0.24f},
    {{30.7f, 2.8f, 42.0f}, {30.7f, 2.8f, 46.0f}, 0.12f},
    {{6.4f, 2.7f, 24.0f}, {6.4f, 2.7f, 34.0f}, 0.24f},
    {{6.0f, 2.7f, 33.6f}, {18.0f, 2.7f, 33.6f}, 0.24f},
    {{46.0f, 2.7f, 33.6f}, {58.0f, 2.7f, 33.6f}, 0.24f},
    {{57.6f, 2.7f, 18.0f}, {57.6f, 2.7f, 34.0f}, 0.24f},
    {{57.3f, 2.8f, 18.0f}, {57.3f, 2.8f, 34.0f}, 0.12f},
    {{18.5f, 0.0f, 22.5f}, {18.5f, 9.0f, 22.5f}, 0.5f},
    {{45.5f, 0.0f, 22.5f}, {45.5f, 9.0f, 22.5f}, 0.5f},
    {{18.5f, 0.0f, 41.5f}, {18.5f, 9.0f, 41.5f}, 0.5f},
    {{45.5f, 0.0f, 41.5f}, {45.5f, 9.0f, 41.5f}, 0.5f},
    /* Rails along the walk over the shaft. */
    {{28.0f, 1.0f, 6.0f}, {28.0f, 1.0f, 10.0f}, 0.07f},
    {{28.0f, 1.0f, 14.0f}, {28.0f, 1.0f, 20.0f}, 0.07f},
    {{36.0f, 1.0f, 6.0f}, {36.0f, 1.0f, 10.0f}, 0.07f},
    {{36.0f, 1.0f, 14.0f}, {36.0f, 1.0f, 20.0f}, 0.07f},
    {{20.0f, 1.0f, 10.0f}, {28.0f, 1.0f, 10.0f}, 0.07f},
    {{20.0f, 1.0f, 14.0f}, {28.0f, 1.0f, 14.0f}, 0.07f},
    {{36.0f, 1.0f, 10.0f}, {44.0f, 1.0f, 10.0f}, 0.07f},
    {{36.0f, 1.0f, 14.0f}, {44.0f, 1.0f, 14.0f}, 0.07f},
};

#define PIPE_COUNT (sizeof(pipes) / sizeof(pipes[0]))

typedef struct world_box
{
    tb_vec3 middle;
    tb_vec3 size;
    float turn;
    foundry_surface surface;
} world_box;

static const world_box boxes[] = {
    {{25.4f, 0.6f, 55.0f}, {1.2f, 1.2f, 1.2f}, 0.2f, FOUNDRY_PAINT},
    {{25.3f, 1.65f, 55.1f}, {0.9f, 0.9f, 0.9f}, 0.7f, FOUNDRY_GRID},
    {{38.6f, 0.6f, 47.6f}, {1.2f, 1.2f, 1.2f}, -0.3f, FOUNDRY_GRID},
    {{19.4f, 0.75f, 39.4f}, {1.5f, 1.5f, 1.5f}, 0.1f, FOUNDRY_GRID},
    {{44.4f, 0.75f, 24.8f}, {1.5f, 1.5f, 1.5f}, 0.5f, FOUNDRY_PAINT},
    {{44.6f, 1.95f, 24.7f}, {0.9f, 0.9f, 0.9f}, 0.1f, FOUNDRY_GRID},
    {{13.6f, 2.2f, 7.0f}, {1.2f, 1.2f, 1.2f}, 0.4f, FOUNDRY_PLATES},
    {{3.0f, 2.35f, 15.4f}, {1.5f, 1.5f, 1.5f}, 0.2f, FOUNDRY_PLATES},
};

#define BOX_COUNT (sizeof(boxes) / sizeof(boxes[0]))

typedef enum mark_picture
{
    MARK_SCORCH = 0,
    MARK_PUDDLE = 1,
    MARK_CHIPS = 3 /* the sheet's third is a shoe's print */
} mark_picture;

typedef struct world_mark
{
    mark_picture picture;
    tb_vec3 place;
    tb_vec3 normal;
    float turn;
    tb_vec3 size;
} world_mark;

static const world_mark marks[] = {
    {MARK_PUDDLE, {31.4f, 0.0f, 43.4f}, {0, 1, 0}, 2.0f, {2.4f, 3.2f, 0.1f}},
    {MARK_PUDDLE, {13.0f, 0.0f, 31.6f}, {0, 1, 0}, 0.8f, {3.6f, 2.2f, 0.1f}},
    {MARK_PUDDLE, {52.0f, 0.0f, 32.4f}, {0, 1, 0}, 2.6f, {3.6f, 2.4f, 0.1f}},
    {MARK_PUDDLE, {56.2f, 0.0f, 25.0f}, {0, 1, 0}, 0.1f, {2.2f, 3.4f, 0.1f}},
    {MARK_SCORCH, {36.4f, 0.0f, 30.0f}, {0, 1, 0}, 0.0f, {3.6f, 3.6f, 0.5f}},
    {MARK_SCORCH, {27.0f, 0.0f, 32.6f}, {0, 1, 0}, 1.3f, {2.8f, 2.8f, 0.5f}},
    {MARK_CHIPS, {24.0f, 1.8f, 52.6f}, {1, 0, 0}, 1.7f, {1.8f, 1.8f, 0.3f}},
};

#define MARK_COUNT (sizeof(marks) / sizeof(marks[0]))

typedef enum effect_kind
{
    EFFECT_EMBERS,
    EFFECT_STEAM,
    EFFECT_CABLE
} effect_kind;

typedef struct world_effect
{
    tb_vec3 place;
    tb_vec3 box;
    effect_kind kind;
} world_effect;

/* Embers over the lava, steam from two pipes, and a cable that is broken. */
static const world_effect effects[EFFECT_COUNT] = {
    {{32.0f, -5.8f, 11.0f}, {11.0f, 0.1f, 8.0f}, EFFECT_EMBERS},
    {{32.0f, -1.0f, 32.0f}, {9.0f, 0.1f, 5.4f}, EFFECT_EMBERS},
    {{6.6f, 2.6f, 29.0f}, {0.05f, 0.05f, 0.05f}, EFFECT_STEAM},
    {{18.6f, 0.4f, 40.6f}, {0.1f, 0.05f, 0.1f}, EFFECT_STEAM},
    {{57.4f, 2.6f, 27.0f}, {0.02f, 0.02f, 0.02f}, EFFECT_CABLE},
};

typedef struct map_part
{
    tb_mesh *mesh; /* NULL where the part has none of the surface */
    foundry_surface surface;
} map_part;

struct foundry_world
{
    tb_host_context *context;
    tb_renderer *renderer;
    tb_jobs *jobs;
    int step; /* of loading */
    tb_texture *pictures[FOUNDRY_SURFACE_COUNT][PICTURES];
    tb_material *materials[FOUNDRY_SURFACE_COUNT];
    tb_material *box_materials[FOUNDRY_SURFACE_COUNT]; /* the same, in a box's coordinates */
    tb_texture *ripples;
    tb_texture *mark_pictures;
    tb_texture *mark_normals;
    tb_texture *puffs;
    tb_material *mark_materials[MARK_PICTURES];
    tb_material *water;
    tb_material *glass;
    tb_material *steel;
    map_part parts[PARTS_ACROSS * PARTS_DOWN * FOUNDRY_SURFACE_COUNT];
    tb_mesh *cube;
    tb_mesh *cylinder;
    tb_mesh *plane;
    tb_light_id lights[MOST_LAMPS];
    tb_particles *effects[EFFECT_COUNT];
    double seconds;
};

/* ---------------------------------------------------------------------------
 * Loading.
 * ------------------------------------------------------------------------- */

static tb_texture *load_picture(foundry_world *world, const char *path, tb_texture_content content)
{
    tb_bitmap *bitmap = NULL;
    tb_bitmap *rgba = NULL;
    tb_bitmap_info info = {0};
    tb_bitmap_error error = TB_ZERO;
    tb_texture *texture = NULL;

    if (tb_bitmap_load(tb_host_context_files(world->context), path, NULL, NULL, &bitmap, &error) !=
        TB_BITMAP_OK)
    {
        tb_host_context_log(world->context, "%s", error.message);
        return NULL;
    }
    rgba = tb_bitmap_convert(bitmap, TB_BITMAP_RGBA8, NULL);
    tb_bitmap_info_of(rgba, &info);
    texture = tb_texture_create(world->renderer,
                                TB_TEMPORARY(tb_texture_desc, .width = info.width,
                                             .height = info.height, .content = content,
                                             .name = path, .compressed = true, .jobs = world->jobs),
                                tb_bitmap_const_pixels(rgba), info.size);
    tb_bitmap_destroy(rgba);
    tb_bitmap_destroy(bitmap);
    return texture;
}

/* Waves of several lengths and ways, each a whole number of times across, so that what is
 * made of them repeats: from -1 to 1. */
static float waves_at(float x, float y, float turn)
{
    const float a = sinf(2.0f * x + y + turn + 1.7f * sinf(y - x));
    const float b = sinf(3.0f * y - 2.0f * x + 1.3f + 1.4f * sinf(2.0f * x + turn));
    const float c = sinf(5.0f * x + 4.0f * y + 2.0f * sinf(3.0f * y));

    return (a + b + 0.5f * c) / 2.5f;
}

static uint8_t byte_of(float share)
{
    return (uint8_t)(255.0f * fminf(fmaxf(share, 0.0f), 1.0f));
}

/* A dark crust with bright cracks. */
static void lava_texel(float x, float y, uint8_t *texel)
{
    const float crack = 1.0f - fabsf(waves_at(x, y, 0.0f));
    const float fine = 1.0f - fabsf(waves_at(3.0f * x, 3.0f * y, 2.0f));
    const float heat = powf(crack, 7.0f) + 0.35f * powf(fine, 9.0f) * crack;

    texel[0] = byte_of(0.10f + heat);
    texel[1] = byte_of(0.02f + 0.62f * heat * heat);
    texel[2] = byte_of(0.01f + 0.2f * heat * heat * heat);
}

/* The normal of waves on water. */
static void ripple_texel(float x, float y, float step, uint8_t *texel)
{
    const float across = waves_at(x + step, y, 1.0f) - waves_at(x - step, y, 1.0f);
    const float down = waves_at(x, y + step, 1.0f) - waves_at(x, y - step, 1.0f);
    const tb_vec3 normal =
        tb_vec3_normalize(TB_LITERAL(tb_vec3){-across * 1.4f, -down * 1.4f, 1.0f});

    texel[0] = byte_of(0.5f + 0.5f * normal.x);
    texel[1] = byte_of(0.5f + 0.5f * normal.y);
    texel[2] = byte_of(0.5f + 0.5f * normal.z);
}

static tb_texture *draw_picture(foundry_world *world, bool lava)
{
    const size_t size = (size_t)DRAWN_SIDE * DRAWN_SIDE * 4u;
    const float step = 2.0f * TB_PI / (float)DRAWN_SIDE;
    uint8_t *const pixels = (uint8_t *)tb_malloc(size);
    tb_texture *texture = NULL;

    for (uint32_t index = 0; index < DRAWN_SIDE * DRAWN_SIDE; index++)
    {
        const float x = (float)(index % DRAWN_SIDE) * step;
        const float y = (float)(index / DRAWN_SIDE) * step;
        uint8_t *const texel = &pixels[(size_t)index * 4u];
        texel[3] = 255u;
        if (lava)
        {
            lava_texel(x, y, texel);
        }
        else
        {
            ripple_texel(x, y, step, texel);
        }
    }
    texture =
        tb_texture_create(world->renderer,
                          TB_TEMPORARY(tb_texture_desc, .width = DRAWN_SIDE, .height = DRAWN_SIDE,
                                       .content = lava ? TB_TEXTURE_COLOR : TB_TEXTURE_NORMAL,
                                       .name = lava ? "foundry lava" : "foundry ripples",
                                       .compressed = true, .jobs = world->jobs),
                          pixels, size);
    tb_free(pixels);
    return texture;
}

static bool load_surface(foundry_world *world, foundry_surface surface)
{
    static const char *const ends[PICTURES] = {"diff", "nor_gl", "arm"};
    static const tb_texture_content contents[PICTURES] = {TB_TEXTURE_COLOR, TB_TEXTURE_NORMAL,
                                                          TB_TEXTURE_DATA};
    const surface_look *const look = &looks[surface];
    tb_texture **const pictures = world->pictures[surface];
    tb_material_desc desc = TB_MATERIAL_DESC_INIT;

    desc.uv_scale = TB_LITERAL(tb_vec2){1.0f / look->meters, 1.0f / look->meters};
    if (look->name == NULL)
    {
        pictures[0] = draw_picture(world, true);
        desc.base_color_factor = TB_LITERAL(tb_vec4){0.02f, 0.02f, 0.02f, 1.0f};
        desc.emissive = pictures[0];
        desc.emissive_factor = TB_LITERAL(tb_vec3){6.0f, 6.0f, 6.0f};
        desc.name = "foundry lava";
        world->materials[surface] = tb_material_create(world->renderer, &desc);
        return true;
    }
    for (int picture = 0; picture < PICTURES; picture++)
    {
        char path[96] = {0};
        (void)tb_fmt_buffer(path, sizeof(path), "data/%s_%s.jpg", look->name, ends[picture]);
        pictures[picture] = load_picture(world, path, contents[picture]);
        if (pictures[picture] == NULL)
        {
            return false;
        }
    }
    desc.base_color = pictures[0];
    desc.normal = pictures[1];
    desc.metallic_roughness = pictures[2];
    desc.occlusion = pictures[2];
    desc.metallic = 1.0f;
    desc.name = look->name;
    world->materials[surface] = tb_material_create(world->renderer, &desc);
    /* A box's coordinates go from 0 to 1 across each of its faces. */
    desc.uv_scale = TB_LITERAL(tb_vec2){0.5f, 0.5f};
    world->box_materials[surface] = tb_material_create(world->renderer, &desc);
    return true;
}

/* The faces of a part of the map in one surface, as one mesh; NULL for none. `vertices` and
 * `indices` have room for all of them. */
static tb_mesh *make_part(tb_renderer *renderer, const foundry_face *faces, size_t face_count,
                          foundry_surface surface, tb_mesh_vertex *vertices, uint32_t *indices)
{
    static const uint32_t order[6] = {0, 1, 2, 0, 2, 3};
    uint32_t made = 0;

    for (size_t index = 0; index < face_count; index++)
    {
        const foundry_face *const face = &faces[index];
        if (face->surface != surface)
        {
            continue;
        }
        for (uint32_t corner = 0; corner < 4u; corner++)
        {
            vertices[made * 4u + corner] =
                TB_LITERAL(tb_mesh_vertex){.position = face->corners[corner],
                                           .normal = face->normal,
                                           .uv = face->across[corner]};
        }
        for (uint32_t corner = 0; corner < 6u; corner++)
        {
            indices[made * 6u + corner] = made * 4u + order[corner];
        }
        made++;
    }
    if (made == 0)
    {
        return NULL;
    }
    return tb_mesh_create(renderer, vertices, (size_t)made * 4u, indices, (size_t)made * 6u);
}

static void make_map(foundry_world *world)
{
    foundry_face *const faces = (foundry_face *)tb_calloc(PART_FACES, sizeof(*faces));
    tb_mesh_vertex *const vertices =
        (tb_mesh_vertex *)tb_calloc((size_t)PART_FACES * 4u, sizeof(*vertices));
    uint32_t *const indices = (uint32_t *)tb_calloc((size_t)PART_FACES * 6u, sizeof(*indices));

    for (int part = 0; part < PARTS_ACROSS * PARTS_DOWN; part++)
    {
        size_t count = 0;
        for (int cell = 0; cell < PART_CELLS * PART_CELLS; cell++)
        {
            const int column = part % PARTS_ACROSS * PART_CELLS + cell % PART_CELLS;
            const int row = part / PARTS_ACROSS * PART_CELLS + cell / PART_CELLS;
            count += foundry_cell_faces(column, row, &faces[count]);
        }
        for (int surface = 0; surface < FOUNDRY_SURFACE_COUNT; surface++)
        {
            map_part *const made = &world->parts[part * FOUNDRY_SURFACE_COUNT + surface];
            made->surface = (foundry_surface)surface;
            made->mesh = make_part(world->renderer, faces, count, made->surface, vertices, indices);
        }
    }
    tb_free(faces);
    tb_free(vertices);
    tb_free(indices);
    world->cube = tb_mesh_create_shape(world->renderer, TB_MESH_CUBE, 0);
    world->cylinder = tb_mesh_create_shape(world->renderer, TB_MESH_CYLINDER, 20);
    world->plane = tb_mesh_create_shape(world->renderer, TB_MESH_PLANE, 0);
}

static void make_effects(foundry_world *world)
{
    for (int index = 0; index < EFFECT_COUNT; index++)
    {
        tb_particle_effect effect = TB_PARTICLE_SPARKS_INIT;
        if (effects[index].kind == EFFECT_EMBERS)
        {
            effect.rate = 40.0f;
            effect.life_least = 2.0f;
            effect.life_most = 4.5f;
            effect.speed_least = 0.4f;
            effect.speed_most = 1.4f;
            effect.pull = TB_LITERAL(tb_vec3){0.0f, 0.5f, 0.0f};
            effect.swirl = 0.8f;
            effect.swirl_size = 1.5f;
        }
        else if (effects[index].kind == EFFECT_STEAM)
        {
            effect = TB_LITERAL(tb_particle_effect) TB_PARTICLE_SMOKE_INIT;
            effect.look.texture = world->puffs;
            effect.look.columns = 2;
            effect.look.rows = 2;
        }
        else
        {
            effect.rate = 14.0f;
        }
        effect.box = effects[index].box;
        world->effects[index] = tb_particles_create(&effect, NULL);
        tb_particles_place(world->effects[index], effects[index].place, tb_quat_identity());
    }
}

static void make_clear_materials(foundry_world *world)
{
    tb_material_desc water = TB_MATERIAL_DESC_INIT;
    tb_material_desc glass = TB_MATERIAL_DESC_INIT;

    world->ripples = draw_picture(world, false);
    water.transmission = 1.0f;
    water.roughness = 0.03f;
    water.index_of_refraction = 1.33f;
    water.thickness = 1.0f;
    water.attenuation_color = TB_LITERAL(tb_vec3){0.18f, 0.62f, 0.66f};
    water.attenuation_distance = 0.9f;
    water.normal = world->ripples;
    water.normal_scale = 0.5f;
    water.detail_normal = world->ripples;
    water.detail_normal_scale = 0.4f;
    water.uv_scale = TB_LITERAL(tb_vec2){3.0f, 2.4f};
    water.detail_uv_scale = TB_LITERAL(tb_vec2){7.0f, 5.6f};
    world->water = tb_material_create(world->renderer, &water);
    glass.transmission = 1.0f;
    glass.roughness = 0.12f;
    glass.base_color_factor = TB_LITERAL(tb_vec4){0.7f, 0.95f, 0.9f, 1.0f};
    world->glass = tb_material_create(world->renderer, &glass);
}

static bool load_rest(foundry_world *world)
{
    static const float roughness[MARK_PICTURES] = {0.95f, 0.04f, 0.25f, 0.9f};
    tb_material_desc steel = TB_MATERIAL_DESC_INIT;

    world->mark_pictures = load_picture(world, "data/marks.png", TB_TEXTURE_COLOR);
    world->mark_normals = load_picture(world, "data/marks_normal.png", TB_TEXTURE_NORMAL);
    world->puffs = load_picture(world, "data/smoke.png", TB_TEXTURE_COLOR);
    if (world->mark_pictures == NULL || world->mark_normals == NULL || world->puffs == NULL)
    {
        return false;
    }
    for (int picture = 0; picture < MARK_PICTURES; picture++)
    {
        tb_material_desc mark = TB_MATERIAL_DESC_INIT;
        mark.base_color = world->mark_pictures;
        mark.normal = world->mark_normals;
        mark.roughness = roughness[picture];
        mark.uv_scale = TB_LITERAL(tb_vec2){0.5f, 0.5f};
        mark.uv_offset =
            TB_LITERAL(tb_vec2){0.5f * (float)(picture % 2), 0.5f * (float)(picture / 2)};
        mark.name = "foundry mark";
        world->mark_materials[picture] = tb_material_create(world->renderer, &mark);
    }
    make_clear_materials(world);
    steel.base_color_factor = TB_LITERAL(tb_vec4){0.42f, 0.4f, 0.38f, 1.0f};
    steel.roughness = 0.38f;
    steel.metallic = 1.0f;
    world->steel = tb_material_create(world->renderer, &steel);
    make_effects(world);
    return true;
}

foundry_world *foundry_world_create(tb_host_context *context)
{
    foundry_world *const world = (foundry_world *)tb_calloc(1, sizeof(*world));

    world->context = context;
    world->renderer = tb_host_context_renderer(context);
    world->jobs = tb_jobs_create(NULL);
    return world;
}

tb_host_load foundry_world_load(foundry_world *world, float *progress)
{
    bool loaded = true;

    if (world->step < STEP_MAP)
    {
        loaded = load_surface(world, (foundry_surface)world->step);
    }
    else if (world->step == STEP_MAP)
    {
        make_map(world);
    }
    else
    {
        loaded = load_rest(world);
    }
    world->step++;
    *progress = (float)world->step / (float)STEP_COUNT;
    if (!loaded)
    {
        return TB_HOST_LOAD_FAILED;
    }
    return world->step < STEP_COUNT ? TB_HOST_LOAD_MORE : TB_HOST_LOAD_DONE;
}

void foundry_world_destroy(foundry_world *world)
{
    if (world == NULL)
    {
        return;
    }
    for (size_t lamp = 0; lamp < MOST_LAMPS; lamp++)
    {
        tb_renderer_remove_light(world->renderer, world->lights[lamp]);
    }
    for (int effect = 0; effect < EFFECT_COUNT; effect++)
    {
        tb_particles_destroy(world->effects[effect]);
    }
    for (size_t part = 0; part < sizeof(world->parts) / sizeof(world->parts[0]); part++)
    {
        tb_mesh_destroy(world->renderer, world->parts[part].mesh);
    }
    tb_mesh_destroy(world->renderer, world->cube);
    tb_mesh_destroy(world->renderer, world->cylinder);
    tb_mesh_destroy(world->renderer, world->plane);
    for (int surface = 0; surface < FOUNDRY_SURFACE_COUNT; surface++)
    {
        tb_material_destroy(world->renderer, world->materials[surface]);
        tb_material_destroy(world->renderer, world->box_materials[surface]);
        for (int picture = 0; picture < PICTURES; picture++)
        {
            tb_texture_destroy(world->renderer, world->pictures[surface][picture]);
        }
    }
    for (int picture = 0; picture < MARK_PICTURES; picture++)
    {
        tb_material_destroy(world->renderer, world->mark_materials[picture]);
    }
    tb_material_destroy(world->renderer, world->water);
    tb_material_destroy(world->renderer, world->glass);
    tb_material_destroy(world->renderer, world->steel);
    tb_texture_destroy(world->renderer, world->ripples);
    tb_texture_destroy(world->renderer, world->mark_pictures);
    tb_texture_destroy(world->renderer, world->mark_normals);
    tb_texture_destroy(world->renderer, world->puffs);
    tb_jobs_destroy(world->jobs);
    tb_free(world);
}

/* ---------------------------------------------------------------------------
 * A moment of it.
 * ------------------------------------------------------------------------- */

static void place_lamps(foundry_world *world)
{
    size_t count = 0;
    const foundry_lamp *const lamps = foundry_lamps(&count);

    for (size_t index = 0; index < count && index < MOST_LAMPS; index++)
    {
        const foundry_lamp *const lamp = &lamps[index];
        tb_light light = TB_LIGHT_INIT;
        light.position = lamp->position;
        light.color = lamp->color;
        light.intensity = lamp->intensity * foundry_lamp_level(index, world->seconds);
        light.range = lamp->range;
        light.casts_shadow = lamp->casts_shadow;
        /* The fixture is within the source, so that it does not shade its own lamp. */
        light.source_radius = 0.2f;
        if (lamp->cone > 0.0f)
        {
            light.kind = TB_LIGHT_SPOT;
            light.inner_angle = lamp->cone * 0.6f;
            light.outer_angle = lamp->cone;
        }
        if (!tb_renderer_set_light(world->renderer, world->lights[index], &light))
        {
            world->lights[index] = tb_renderer_add_light(world->renderer, &light);
        }
    }
}

void foundry_world_update(foundry_world *world, double seconds)
{
    const double behind = fmin(fmax(seconds - world->seconds, 0.0), MOST_BEHIND);
    const float t = (float)fmod(seconds, 2000.0);

    world->seconds = seconds;
    place_lamps(world);
    for (int effect = 0; effect < EFFECT_COUNT; effect++)
    {
        tb_particles_update(world->effects[effect], (float)behind);
    }
    tb_material_set_offsets(world->materials[FOUNDRY_LAVA],
                            TB_LITERAL(tb_vec2){0.006f * t, 0.004f * t}, TB_LITERAL(tb_vec2){0});
    tb_material_set_offsets(world->water, TB_LITERAL(tb_vec2){0.02f * t, 0.012f * t},
                            TB_LITERAL(tb_vec2){-0.03f * t, 0.025f * t});
}

static void draw_pipe(const foundry_world *world, const world_pipe *pipe)
{
    const tb_vec3 along = tb_vec3_sub(pipe->to, pipe->from);
    const tb_vec3 middle = tb_vec3_scale(tb_vec3_add(pipe->from, pipe->to), 0.5f);
    const tb_vec3 size = {pipe->across, tb_vec3_length(along), pipe->across};
    /* A cylinder stands along Y: laid along X or Z by a quarter turn. */
    tb_quat turn = tb_quat_identity();

    if (fabsf(along.x) > 0.1f)
    {
        turn = tb_quat_from_axis_angle(TB_LITERAL(tb_vec3){0.0f, 0.0f, 1.0f}, TB_PI * 0.5f);
    }
    else if (fabsf(along.z) > 0.1f)
    {
        turn = tb_quat_from_axis_angle(TB_LITERAL(tb_vec3){1.0f, 0.0f, 0.0f}, TB_PI * 0.5f);
    }
    tb_renderer_draw_mesh_material(world->renderer, world->cylinder,
                                   tb_mat4_from_trs(middle, turn, size), world->steel);
}

static void draw_fixtures(const foundry_world *world)
{
    const tb_quat level = tb_quat_identity();
    size_t count = 0;
    const foundry_lamp *const lamps = foundry_lamps(&count);

    for (size_t index = 0; index < count; index++)
    {
        const foundry_lamp *const lamp = &lamps[index];
        const float bright = 7.0f * foundry_lamp_level(index, world->seconds);
        const tb_vec3 glow = tb_vec3_scale(lamp->color, bright);
        const tb_vec3 above = tb_vec3_add(lamp->position, TB_LITERAL(tb_vec3){0.0f, 0.09f, 0.0f});
        if (!lamp->has_fixture)
        {
            continue;
        }
        tb_renderer_draw_mesh_shaded(
            world->renderer, world->cube,
            tb_mat4_from_trs(lamp->position, level, TB_LITERAL(tb_vec3){0.26f, 0.06f, 0.26f}),
            TB_LITERAL(tb_vec4){glow.x, glow.y, glow.z, 1.0f}, TB_MESH_FLAT);
        tb_renderer_draw_mesh_material(
            world->renderer, world->cube,
            tb_mat4_from_trs(above, level, TB_LITERAL(tb_vec3){0.34f, 0.1f, 0.34f}), world->steel);
    }
}

static void draw_things(const foundry_world *world)
{
    for (size_t index = 0; index < PIPE_COUNT; index++)
    {
        draw_pipe(world, &pipes[index]);
    }
    for (size_t index = 0; index < BOX_COUNT; index++)
    {
        const world_box *const box = &boxes[index];
        const tb_quat turn =
            tb_quat_from_axis_angle(TB_LITERAL(tb_vec3){0.0f, 1.0f, 0.0f}, box->turn);
        tb_renderer_draw_mesh_material(world->renderer, world->cube,
                                       tb_mat4_from_trs(box->middle, turn, box->size),
                                       world->box_materials[box->surface]);
    }
    for (size_t index = 0; index < MARK_COUNT; index++)
    {
        const world_mark *const mark = &marks[index];
        tb_decal decal = TB_DECAL_INIT;
        decal.transform = tb_decal_on(mark->place, mark->normal, mark->turn, mark->size);
        decal.material = world->mark_materials[mark->picture];
        tb_renderer_draw_decal(world->renderer, &decal);
    }
}

void foundry_world_draw(const foundry_world *world)
{
    const tb_quat level = tb_quat_identity();

    for (size_t index = 0; index < sizeof(world->parts) / sizeof(world->parts[0]); index++)
    {
        const map_part *const part = &world->parts[index];
        if (part->mesh != NULL)
        {
            tb_renderer_draw_mesh_material(world->renderer, part->mesh, tb_mat4_identity(),
                                           world->materials[part->surface]);
        }
    }
    draw_things(world);
    draw_fixtures(world);
    /* The cistern's water, and a pane beside its door. */
    tb_renderer_draw_mesh_material(world->renderer, world->plane,
                                   tb_mat4_from_trs(TB_LITERAL(tb_vec3){55.0f, -0.1f, 12.0f}, level,
                                                    TB_LITERAL(tb_vec3){10.0f, 1.0f, 8.0f}),
                                   world->water);
    tb_renderer_draw_mesh_material(world->renderer, world->cube,
                                   tb_mat4_from_trs(TB_LITERAL(tb_vec3){49.9f, 1.25f, 7.6f}, level,
                                                    TB_LITERAL(tb_vec3){0.06f, 2.5f, 3.0f}),
                                   world->glass);
    for (int effect = 0; effect < EFFECT_COUNT; effect++)
    {
        tb_particles_draw(world->effects[effect], world->renderer);
    }
}
