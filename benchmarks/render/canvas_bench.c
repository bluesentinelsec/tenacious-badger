/* Sprites through the canvas, on the null backend: what building and
 * batching a frame of them costs the CPU.
 *
 * **No GPU time is in any of these numbers.** The null backend accepts
 * every call and draws nothing, so what is timed is the canvas turning
 * sprites into quads in the frame's pixels, putting them in the order of
 * their layers, finding the runs that share an image, and handing them to
 * the RHI, and the renderer's own frame around that. What a GPU then takes
 * to draw ten thousand quads is not here.
 *
 * Two things are measured. **At scale** (`scale_sprites`): 10,000 sprites
 * of one sprite sheet, of sixteen images taken in turn so that every sprite
 * breaks the batch, and on a hundred layers out of order, with a frame of
 * no sprites beside them for what the frame costs alone. **Against the
 * primitive** (`layers`): the same sprites, turned into the same quads by
 * hand and given to the RHI in one buffer and one draw, which is what the
 * canvas is built from.
 *
 * The canvas draws through a renderer, and a renderer has a window, so its
 * cases open one, and are left out where there is no windowing. The RHI's
 * case needs none. The sprites' places are from a fixed seed. */
#include "layers_bench.h"

#include "badger/canvas.h"
#include "badger/memory.h"
#include "badger/renderer.h"
#include "badger/rhi.h"
#include "badger/window.h"

#include <math.h>
#include <stddef.h>
#include <stdint.h>

#define CANVAS_SPRITES ((size_t)10000)
#define CANVAS_SEED UINT64_C(10000)

/* The frame, in pixels. */
#define CANVAS_WIDTH 1280u
#define CANVAS_HEIGHT 720u

/* A sprite sheet of four frames by four, each of sixteen texels. */
#define CANVAS_SHEET_SIZE 64u
#define CANVAS_FRAME_SIZE 16u
#define CANVAS_FRAMES_ACROSS 4u
#define CANVAS_SHEET_BYTES ((size_t)CANVAS_SHEET_SIZE * CANVAS_SHEET_SIZE * 4u)

/* A sprite is drawn at twice its frame's size. */
#define CANVAS_SPRITE_SIZE 32.0f

#define CANVAS_IMAGES ((size_t)16)
#define CANVAS_LAYERS 100u

/* Vertices of a quad drawn as two triangles. */
#define CANVAS_QUAD_VERTICES 6u

/* Where one sprite is, and which. */
typedef struct canvas_place
{
    float x;
    float y;
    float rotation; /* Radians; every other sprite is not turned. */
    uint32_t frame; /* Of the sheet's sixteen. */
    int32_t layer;
} canvas_place;

/* A quad as the canvas's shader reads it: six groups of four floats. What a
 * program that draws sprites through the RHI itself would fill. */
typedef struct canvas_quad
{
    float corner[2];
    float axis_x[2];
    float axis_y[2];
    float radius;
    float thickness;
    float uv[4];
    float color[4];
    float clip[4];
    uint32_t texture;
    uint32_t sampler;
    uint32_t flags;
    uint32_t target;
} canvas_quad;

/* What the canvas's shader is told of the frame. */
typedef struct canvas_constants
{
    float frame[2];  /* The frame's size, in pixels. */
    uint32_t buffer; /* Where the quads are. */
    uint32_t first;  /* The first quad of the draw. */
} canvas_constants;

typedef struct canvas_bench
{
    size_t sprites;
    canvas_place *places;
    size_t images; /* Images the sprites take in turn; 1 for one sheet. */
    bool layered;  /* Each sprite on its own layer of a hundred. */

    /* The canvas's side. */
    tb_window_system *system;
    tb_window *window;
    tb_renderer *renderer;
    tb_image *sheets[CANVAS_IMAGES];

    /* The RHI's side. */
    tb_rhi_device *device;
    tb_rhi_buffer upload;
    tb_rhi_texture target;
    tb_rhi_pipeline pipeline;
    canvas_quad *quads;
} canvas_bench;

/* ---------------------------------------------------------------------------
 * The canvas.
 * ------------------------------------------------------------------------- */

static void run_canvas_frame(void *context)
{
    const canvas_bench *const bench = (const canvas_bench *)context;
    const tb_camera camera = tb_camera_orthographic(10.0f);
    const tb_canvas_view view = tb_canvas_view_pixels();
    tb_canvas_stats stats = {0};

    if (!tb_renderer_begin_frame(bench->renderer, &camera,
                                 TB_LITERAL(tb_vec4){0.0f, 0.0f, 0.0f, 1.0f}))
    {
        return;
    }
    tb_canvas_set_view(bench->renderer, &view);
    for (size_t index = 0; index < bench->sprites; index++)
    {
        const canvas_place *const place = &bench->places[index];
        const tb_canvas_sprite sprite = {
            .image = bench->sheets[index % bench->images],
            .source = {(int32_t)((place->frame % CANVAS_FRAMES_ACROSS) * CANVAS_FRAME_SIZE),
                       (int32_t)((place->frame / CANVAS_FRAMES_ACROSS) * CANVAS_FRAME_SIZE),
                       CANVAS_FRAME_SIZE, CANVAS_FRAME_SIZE},
            .position = {place->x, place->y},
            .size = {CANVAS_SPRITE_SIZE, CANVAS_SPRITE_SIZE},
            .pivot = {0.5f, 0.5f},
            .rotation = place->rotation,
            .tint = {1.0f, 1.0f, 1.0f, 1.0f},
        };

        if (bench->layered)
        {
            tb_canvas_set_layer(bench->renderer, place->layer);
        }
        tb_canvas_draw_sprite(bench->renderer, &sprite);
    }
    (void)tb_renderer_end_frame(bench->renderer);
    tb_canvas_stats_of(bench->renderer, &stats);
    tb_bench_keep(stats.quads + stats.draws);
}

/* A window, a renderer on the null backend, and the sprite sheets. Returns
 * false, with nothing left open, where there is no windowing or no renderer. */
static bool open_canvas(canvas_bench *bench)
{
    tb_renderer_options options = {0};
    uint8_t *pixels = NULL;

    if (tb_window_system_open(NULL, &bench->system, NULL) != TB_WINDOW_OK)
    {
        return false;
    }
    if (tb_window_create(bench->system,
                         TB_TEMPORARY(tb_window_options, .title = "tb_bench", .width = CANVAS_WIDTH,
                                      .height = CANVAS_HEIGHT, .fixed_size = true),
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
    pixels = (uint8_t *)tb_malloc(CANVAS_SHEET_BYTES);
    tb_image_fill_checkerboard(pixels, CANVAS_SHEET_BYTES, CANVAS_SHEET_SIZE, CANVAS_SHEET_SIZE,
                               CANVAS_FRAME_SIZE, TB_LITERAL(tb_vec4){1.0f, 1.0f, 1.0f, 1.0f},
                               TB_LITERAL(tb_vec4){0.2f, 0.4f, 0.8f, 1.0f});
    for (size_t index = 0; index < CANVAS_IMAGES; index++)
    {
        bench->sheets[index] =
            tb_image_create(bench->renderer,
                            TB_TEMPORARY(tb_image_desc, .width = CANVAS_SHEET_SIZE,
                                         .height = CANVAS_SHEET_SIZE, .filter = TB_IMAGE_NEAREST),
                            pixels, CANVAS_SHEET_BYTES);
    }
    tb_free(pixels);
    return true;
}

static void close_canvas(canvas_bench *bench)
{
    for (size_t index = 0; index < CANVAS_IMAGES; index++)
    {
        tb_image_destroy(bench->renderer, bench->sheets[index]);
    }
    tb_renderer_destroy(bench->renderer);
    tb_window_destroy(bench->window);
    tb_window_system_close(bench->system);
}

/* Whether a frame of the sprites draws them all: the canvas drops quads
 * past what a frame's uploads hold. */
static bool draws_every_sprite(canvas_bench *bench)
{
    tb_canvas_stats stats = {0};

    run_canvas_frame(bench);
    tb_canvas_stats_of(bench->renderer, &stats);
    return stats.dropped == 0 && stats.quads == bench->sprites;
}

/* ---------------------------------------------------------------------------
 * The RHI, by hand.
 * ------------------------------------------------------------------------- */

/* The quad of a sprite in the frame's pixels: its pivot in its middle,
 * turned about it. */
static void fill_quad(canvas_quad *quad, const canvas_place *place)
{
    const float cosine = cosf(place->rotation);
    const float sine = sinf(place->rotation);
    const float half = CANVAS_SPRITE_SIZE * 0.5f;
    const float frame_x = (float)(place->frame % CANVAS_FRAMES_ACROSS) * CANVAS_FRAME_SIZE;
    const float frame_y = (float)(place->frame / CANVAS_FRAMES_ACROSS) * CANVAS_FRAME_SIZE;

    quad->axis_x[0] = cosine * CANVAS_SPRITE_SIZE;
    quad->axis_x[1] = sine * CANVAS_SPRITE_SIZE;
    quad->axis_y[0] = -sine * CANVAS_SPRITE_SIZE;
    quad->axis_y[1] = cosine * CANVAS_SPRITE_SIZE;
    quad->corner[0] = place->x - cosine * half + sine * half;
    quad->corner[1] = place->y - sine * half - cosine * half;
    quad->radius = 0.0f;
    quad->thickness = 0.0f;
    quad->uv[0] = frame_x / (float)CANVAS_SHEET_SIZE;
    quad->uv[1] = frame_y / (float)CANVAS_SHEET_SIZE;
    quad->uv[2] = (frame_x + (float)CANVAS_FRAME_SIZE) / (float)CANVAS_SHEET_SIZE;
    quad->uv[3] = (frame_y + (float)CANVAS_FRAME_SIZE) / (float)CANVAS_SHEET_SIZE;
    for (size_t channel = 0; channel < 4; channel++)
    {
        quad->color[channel] = 1.0f;
    }
    quad->clip[0] = 0.0f;
    quad->clip[1] = 0.0f;
    quad->clip[2] = (float)CANVAS_WIDTH;
    quad->clip[3] = (float)CANVAS_HEIGHT;
    quad->texture = 0;
    quad->sampler = 0;
    quad->flags = 0;
    quad->target = 0;
}

static void run_rhi_frame(void *context)
{
    const canvas_bench *const bench = (const canvas_bench *)context;
    const canvas_constants constants = {.frame = {(float)CANVAS_WIDTH, (float)CANVAS_HEIGHT},
                                        .buffer = tb_rhi_buffer_index(bench->device, bench->upload),
                                        .first = 0};
    tb_rhi_pass pass = {.color_count = 1};
    tb_rhi_command_list *list = NULL;

    for (size_t index = 0; index < bench->sprites; index++)
    {
        fill_quad(&bench->quads[index], &bench->places[index]);
    }
    tb_rhi_buffer_write(bench->device, bench->upload, 0, bench->quads,
                        bench->sprites * sizeof(bench->quads[0]));
    list = tb_rhi_command_list_begin(bench->device);
    tb_rhi_cmd_barrier(list, TB_TEMPORARY(tb_rhi_barrier, .texture = bench->target,
                                          .before = TB_RHI_STATE_COMMON,
                                          .after = TB_RHI_STATE_RENDER_TARGET));
    pass.colors[0] =
        TB_LITERAL(tb_rhi_color_target){.texture = bench->target, .load = TB_RHI_LOAD_CLEAR};
    tb_rhi_cmd_begin_pass(list, &pass);
    tb_rhi_cmd_viewport(list, 0.0f, 0.0f, (float)CANVAS_WIDTH, (float)CANVAS_HEIGHT, 0.0f, 1.0f);
    tb_rhi_cmd_scissor(list, TB_LITERAL(tb_rhi_rect){0, 0, CANVAS_WIDTH, CANVAS_HEIGHT});
    tb_rhi_cmd_pipeline(list, bench->pipeline);
    tb_rhi_cmd_push_constants(list, &constants, sizeof(constants));
    tb_rhi_cmd_draw(list, CANVAS_QUAD_VERTICES, (uint32_t)bench->sprites, 0, 0);
    tb_rhi_cmd_end_pass(list);
    tb_rhi_cmd_barrier(list, TB_TEMPORARY(tb_rhi_barrier, .texture = bench->target,
                                          .before = TB_RHI_STATE_RENDER_TARGET,
                                          .after = TB_RHI_STATE_COMMON));
    uint64_t submission = 0;
    tb_bench_keep((uint64_t)tb_rhi_submit(bench->device, &list, 1, &submission));
    tb_bench_keep(submission);
}

/* A device on the null backend with no window, a target of the frame's
 * size, a buffer for the quads and a pipeline to draw them. The null
 * backend runs no shader, so the pipeline's are bytes that stand for one. */
static bool open_rhi(canvas_bench *bench)
{
    static const uint8_t code[4] = {0};
    const tb_rhi_device_options options = {.backend = TB_RHI_BACKEND_NULL};
    tb_rhi_graphics_pipeline_desc pipeline = TB_ZERO;
    tb_rhi_shader vertex = {0};
    tb_rhi_shader pixel = {0};
    bool is_open = false;

    if (tb_rhi_device_create(&options, &bench->device, NULL) != TB_RHI_OK)
    {
        return false;
    }
    is_open = tb_rhi_buffer_create(
                  bench->device,
                  TB_TEMPORARY(tb_rhi_buffer_desc, .size = bench->sprites * sizeof(canvas_quad),
                               .usage = TB_RHI_BUFFER_STORAGE, .memory = TB_RHI_MEMORY_UPLOAD),
                  &bench->upload, NULL) == TB_RHI_OK &&
              tb_rhi_texture_create(bench->device,
                                    TB_TEMPORARY(tb_rhi_texture_desc,
                                                 .format = TB_RHI_FORMAT_R8G8B8A8_UNORM,
                                                 .width = CANVAS_WIDTH, .height = CANVAS_HEIGHT,
                                                 .usage = TB_RHI_TEXTURE_RENDER_TARGET),
                                    &bench->target, NULL) == TB_RHI_OK &&
              tb_rhi_shader_create(bench->device,
                                   TB_TEMPORARY(tb_rhi_shader_desc, .stage = TB_RHI_STAGE_VERTEX,
                                                .code = code, .size = sizeof(code)),
                                   &vertex, NULL) == TB_RHI_OK &&
              tb_rhi_shader_create(bench->device,
                                   TB_TEMPORARY(tb_rhi_shader_desc, .stage = TB_RHI_STAGE_PIXEL,
                                                .code = code, .size = sizeof(code)),
                                   &pixel, NULL) == TB_RHI_OK;
    if (is_open)
    {
        pipeline.vertex = vertex;
        pipeline.pixel = pixel;
        pipeline.colors[0] = TB_RHI_FORMAT_R8G8B8A8_UNORM;
        pipeline.color_count = 1;
        is_open = tb_rhi_graphics_pipeline_create(bench->device, &pipeline, &bench->pipeline,
                                                  NULL) == TB_RHI_OK;
    }
    if (!is_open)
    {
        tb_rhi_device_destroy(bench->device);
        bench->device = NULL;
        return false;
    }
    /* A pipeline keeps working without its shaders. */
    tb_rhi_shader_destroy(bench->device, vertex);
    tb_rhi_shader_destroy(bench->device, pixel);
    bench->quads = (canvas_quad *)tb_calloc(bench->sprites, sizeof(*bench->quads));
    return true;
}

static void close_rhi(canvas_bench *bench)
{
    tb_free(bench->quads);
    (void)tb_rhi_wait_idle(bench->device);
    tb_rhi_pipeline_destroy(bench->device, bench->pipeline);
    tb_rhi_texture_destroy(bench->device, bench->target);
    tb_rhi_buffer_destroy(bench->device, bench->upload);
    tb_rhi_device_destroy(bench->device);
}

/* ---------------------------------------------------------------------------
 * The cases.
 * ------------------------------------------------------------------------- */

static void place_sprites(canvas_bench *bench, tb_bench *harness)
{
    uint64_t random = CANVAS_SEED;

    bench->sprites = tb_bench_size(harness, CANVAS_SPRITES);
    bench->places = (canvas_place *)tb_calloc(bench->sprites, sizeof(*bench->places));
    bench->images = 1;
    for (size_t index = 0; index < bench->sprites; index++)
    {
        const uint64_t value = tb_bench_random(&random);
        canvas_place *const place = &bench->places[index];

        place->x = (float)(value % CANVAS_WIDTH);
        place->y = (float)((value >> 16) % CANVAS_HEIGHT);
        place->rotation = index % 2 == 0 ? 0.0f : (float)((value >> 32) % 628) / 100.0f;
        place->frame = (uint32_t)((value >> 44) % (CANVAS_FRAMES_ACROSS * CANVAS_FRAMES_ACROSS));
        place->layer = (int32_t)((value >> 52) % CANVAS_LAYERS);
    }
}

void tb_bench_scale_sprites(tb_bench *harness)
{
    canvas_bench one = {0};
    canvas_bench many_images = {0};
    canvas_bench many_layers = {0};
    canvas_bench none = {0};
    tb_bench_case cases[3] = {
        {.name = "10,000 sprites of one sheet, a sprite: a frame built and batched, on the null "
                 "backend",
         .variant = "tb_canvas_draw_sprite",
         .run = run_canvas_frame,
         .context = &one},
        {.name = "10,000 sprites of 16 images in turn, a sprite: each its own draw",
         .variant = "tb_canvas_draw_sprite",
         .run = run_canvas_frame,
         .context = &many_images},
        {.name = "10,000 sprites on 100 layers out of order, a sprite: put in order",
         .variant = "tb_canvas_draw_sprite",
         .run = run_canvas_frame,
         .context = &many_layers},
    };
    const tb_bench_case empty = {.name = "a frame with no sprites, for what the frame costs alone",
                                 .variant = "tb_renderer_end_frame",
                                 .operations = 1.0,
                                 .run = run_canvas_frame,
                                 .context = &none};

    if (!tb_bench_wants(harness, "scale_sprites"))
    {
        return;
    }
    place_sprites(&one, harness);
    if (!open_canvas(&one))
    {
        tb_bench_skip(harness, "scale_sprites",
                      "the canvas draws through a renderer, which needs a window, and there is "
                      "no windowing here");
        tb_free(one.places);
        return;
    }
    if (!draws_every_sprite(&one))
    {
        tb_bench_skip(harness, "scale_sprites",
                      "a frame's uploads do not hold this many quads, so some were dropped");
        close_canvas(&one);
        tb_free(one.places);
        return;
    }
    many_images = one;
    many_images.images = CANVAS_IMAGES;
    many_layers = one;
    many_layers.layered = true;
    none = one;
    none.sprites = 0;
    for (size_t index = 0; index < 3; index++)
    {
        cases[index].operations = (double)one.sprites;
    }
    tb_bench_measure(harness, "scale_sprites", cases, 3);
    tb_bench_measure(harness, "scale_sprites", &empty, 1);
    close_canvas(&one);
    tb_free(one.places);
}

void tb_bench_layers_canvas(tb_bench *harness)
{
    canvas_bench bench = {0};
    tb_bench_case cases[2] = {
        {.name = "10,000 sprites of one sheet, a sprite: a frame built, on the null backend",
         .variant = "tb_canvas_draw_sprite",
         .run = run_canvas_frame,
         .context = &bench},
        {.name = "10,000 sprites of one sheet, a sprite: a frame built, on the null backend",
         .variant = "quads filled by hand, one tb_rhi_cmd_draw",
         .run = run_rhi_frame,
         .context = &bench},
    };

    place_sprites(&bench, harness);
    cases[0].operations = (double)bench.sprites;
    cases[1].operations = (double)bench.sprites;
    if (!open_rhi(&bench))
    {
        tb_bench_skip(harness, "layers", "the canvas cases: the null backend gave no device");
        tb_free(bench.places);
        return;
    }
    if (open_canvas(&bench))
    {
        tb_bench_compare(harness, "layers", cases, 2, 1);
        close_canvas(&bench);
    }
    else
    {
        tb_bench_skip(harness, "layers",
                      "the canvas beside the RHI: the canvas draws through a renderer, which "
                      "needs a window, and there is no windowing here");
        tb_bench_measure(harness, "layers", &cases[1], 1);
    }
    close_rhi(&bench);
    tb_free(bench.places);
}
