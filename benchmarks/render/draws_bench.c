/* Meshes through the renderer, on the null backend: what a frame of ten
 * thousand of them costs the CPU.
 *
 * **No GPU time is in any of these numbers**, nor a driver's: the null
 * backend accepts every call and draws nothing. What is timed is the
 * renderer finding what each view sees, putting together what is drawn
 * alike, and handing it to the RHI: for the camera, and for the sun's
 * shadows. A driver then takes its own time for each call, so fewer calls
 * save more than these numbers show.
 *
 * The scene is what a level is made of: a few meshes in a few materials,
 * each used many times, about a camera that sees a part of them. Their
 * places are from a fixed seed. A renderer has a window, so the cases open
 * one, and are left out where there is no windowing. */
#include "tb_bench.h"

#include "badger/material.h"
#include "badger/memory.h"
#include "badger/renderer.h"
#include "badger/window.h"

#include <stddef.h>
#include <stdint.h>

#define DRAWS ((size_t)10000)
#define DRAWS_SEED UINT64_C(20000)
#define DRAWS_MESHES 8u
#define DRAWS_MATERIALS 4u
/* The side of the square they stand in, in meters. */
#define DRAWS_FIELD 200u

typedef struct draws_place
{
    tb_mat4 transform;
    uint32_t mesh;
    uint32_t material;
} draws_place;

typedef struct draws_bench
{
    size_t count;
    draws_place *places;
    bool colored; /* each in a color of its own, so that no two are drawn alike */
    tb_window_system *system;
    tb_window *window;
    tb_renderer *renderer;
    tb_mesh *meshes[DRAWS_MESHES];
    tb_material *materials[DRAWS_MATERIALS];
} draws_bench;

static void run_draws_frame(void *context)
{
    const draws_bench *const bench = (const draws_bench *)context;
    tb_camera camera = tb_camera_perspective(1.0f);

    camera.position = TB_LITERAL(tb_vec3){0.0f, 2.0f, 0.0f};
    if (!tb_renderer_begin_frame(bench->renderer, &camera,
                                 TB_LITERAL(tb_vec4){0.0f, 0.0f, 0.0f, 1.0f}))
    {
        return;
    }
    for (size_t index = 0; index < bench->count; index++)
    {
        const draws_place *const place = &bench->places[index];

        if (bench->colored)
        {
            const float shade = (float)index / (float)bench->count;
            tb_renderer_draw_mesh(bench->renderer, bench->meshes[place->mesh], place->transform,
                                  TB_LITERAL(tb_vec4){shade, 1.0f - shade, 0.5f, 1.0f});
        }
        else
        {
            tb_renderer_draw_mesh_material(bench->renderer, bench->meshes[place->mesh],
                                           place->transform, bench->materials[place->material]);
        }
    }
    (void)tb_renderer_end_frame(bench->renderer);
}

static bool open_draws(draws_bench *bench)
{
    static const tb_mesh_vertex corners[3] = {{{-0.5f, 0.0f, 0.0f}, {0, 0, 1}, {0, 1}},
                                              {{0.5f, 0.0f, 0.0f}, {0, 0, 1}, {1, 1}},
                                              {{0.0f, 1.0f, 0.0f}, {0, 0, 1}, {0.5f, 0}}};
    static const uint32_t indices[3] = {0, 1, 2};
    tb_renderer_options options = {0};

    if (tb_window_system_open(NULL, &bench->system, NULL) != TB_WINDOW_OK)
    {
        return false;
    }
    if (tb_window_create(bench->system,
                         TB_TEMPORARY(tb_window_options, .title = "tb_bench", .width = 1280,
                                      .height = 720, .fixed_size = true),
                         &bench->window, NULL) != TB_WINDOW_OK)
    {
        tb_window_system_close(bench->system);
        return false;
    }
    options.window = bench->window;
    options.device = TB_LITERAL(tb_rhi_device_options){.backend = TB_RHI_BACKEND_NULL};
    if (tb_renderer_create(&options, &bench->renderer, NULL) != TB_RHI_OK)
    {
        tb_window_destroy(bench->window);
        tb_window_system_close(bench->system);
        return false;
    }
    for (size_t index = 0; index < DRAWS_MESHES; index++)
    {
        bench->meshes[index] = tb_mesh_create(bench->renderer, corners, 3, indices, 3);
    }
    for (size_t index = 0; index < DRAWS_MATERIALS; index++)
    {
        tb_material_desc desc = TB_MATERIAL_DESC_INIT;
        desc.roughness = (float)(index + 1u) / (float)DRAWS_MATERIALS;
        bench->materials[index] = tb_material_create(bench->renderer, &desc);
    }
    return true;
}

static void close_draws(draws_bench *bench)
{
    for (size_t index = 0; index < DRAWS_MATERIALS; index++)
    {
        tb_material_destroy(bench->renderer, bench->materials[index]);
    }
    for (size_t index = 0; index < DRAWS_MESHES; index++)
    {
        tb_mesh_destroy(bench->renderer, bench->meshes[index]);
    }
    tb_renderer_destroy(bench->renderer);
    tb_window_destroy(bench->window);
    tb_window_system_close(bench->system);
}

static void place_draws(draws_bench *bench, tb_bench *harness)
{
    uint64_t random = DRAWS_SEED;

    bench->count = tb_bench_size(harness, DRAWS);
    bench->places = (draws_place *)tb_calloc(bench->count, sizeof(*bench->places));
    for (size_t index = 0; index < bench->count; index++)
    {
        const uint64_t value = tb_bench_random(&random);
        const float half = (float)DRAWS_FIELD * 0.5f;
        const float x = (float)(value % (DRAWS_FIELD * 16u)) / 16.0f - half;
        const float z = (float)((value >> 16) % (DRAWS_FIELD * 16u)) / 16.0f - half;

        bench->places[index] = TB_LITERAL(draws_place){
            .transform = tb_mat4_translation(TB_LITERAL(tb_vec3){x, 0.0f, z}),
            .mesh = (uint32_t)((value >> 32) % DRAWS_MESHES),
            .material = (uint32_t)((value >> 40) % DRAWS_MATERIALS)};
    }
}

void tb_bench_scale_draws(tb_bench *harness)
{
    draws_bench alike = {0};
    draws_bench apart = {0};
    draws_bench none = {0};
    tb_bench_case cases[2] = {
        {.name = "10,000 meshes of 8 kinds in 4 materials, a mesh: a frame, on the null backend",
         .variant = "tb_renderer_draw_mesh_material",
         .run = run_draws_frame,
         .context = &alike},
        {.name = "10,000 meshes each of a color of its own, a mesh: none drawn with another",
         .variant = "tb_renderer_draw_mesh",
         .run = run_draws_frame,
         .context = &apart},
    };
    const tb_bench_case empty = {.name = "a frame with no meshes, for what the frame costs alone",
                                 .variant = "tb_renderer_end_frame",
                                 .operations = 1.0,
                                 .run = run_draws_frame,
                                 .context = &none};

    if (!tb_bench_wants(harness, "scale_draws"))
    {
        return;
    }
    place_draws(&alike, harness);
    if (!open_draws(&alike))
    {
        tb_bench_skip(harness, "scale_draws",
                      "meshes are drawn through a renderer, which needs a window, and there is "
                      "no windowing here");
        tb_free(alike.places);
        return;
    }
    apart = alike;
    apart.colored = true;
    none = alike;
    none.count = 0;
    for (size_t index = 0; index < 2; index++)
    {
        cases[index].operations = (double)alike.count;
    }
    tb_bench_measure(harness, "scale_draws", cases, 2);
    tb_bench_measure(harness, "scale_draws", &empty, 1);
    close_draws(&alike);
    tb_free(alike.places);
}
