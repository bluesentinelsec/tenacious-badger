/* The demo kit: what the engine's developer demos, once the sandbox's
 * scenes, draw with, and the adapter that makes each a scene of the host
 * (demo.h). A kit scene is a create, a draw and a destroy over a `demo_kit`
 * of the renderer, its device, the fonts of the catalog's roles and a fly
 * camera; the kit runs the fly camera (the right mouse button held, the
 * mouse to look, W A S D to move, Q and E down and up, Shift faster, the
 * wheel the speed), the inspector over every kit scene (F1 or the
 * backquote), and the frame time in the corner. See docs/demo.md.
 *
 * A kit demo's sources define its kit scene, and its `demo_scene_<NAME>`
 * of the kit's functions, with a create that names the kit scene:
 *
 *   static bool shapes_demo_create(demo_context *context, void **state)
 *   {
 *       return demo_kit_create(context, &shapes_kit, state);
 *   }
 *
 * Threading: stage-owned, as every scene is: the host calls every function
 * on the thread that runs the game loop. */
#ifndef DEMO_KIT_H
#define DEMO_KIT_H

#include "demo.h"

#include "badger/engine_settings.h"
#include "badger/font.h"
#include "badger/font_catalog.h"
#include "badger/gui.h"
#include "badger/renderer.h"
#include "badger/rhi.h"
#include "badger/vfs.h"
#include "badger/window.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

struct tb_d3dcompiler;
struct tb_dxc;

/* Bytes of the reason the kit has no shader compiler. */
#define DEMO_KIT_REASON_CAPACITY 512

/* The fonts every kit scene may draw text in: the engine catalog's roles,
 * each at its own size (demo_kit.specs). A font this build of the engine
 * does not carry is NULL, and what would be drawn in it is not. */
typedef enum demo_kit_font
{
    DEMO_KIT_FONT_UI,        /* the UI role */
    DEMO_KIT_FONT_BODY,      /* the body role: paragraphs */
    DEMO_KIT_FONT_HEADING,   /* the heading role */
    DEMO_KIT_FONT_MONOSPACE, /* the monospace role */
    DEMO_KIT_FONT_PIXEL,     /* the pixel role, drawn at whole multiples of pixel_size */
    DEMO_KIT_FONT_COUNT
} demo_kit_font;

/* What every kit scene draws with. The kit's; valid from the scene's create
 * to its destroy. */
typedef struct demo_kit
{
    tb_renderer *renderer;
    tb_rhi_device *device; /* the renderer's, again after the renderer moves */
    tb_rhi_device_info info;
    struct tb_dxc *dxc;                 /* for D3D12; NULL for other backends, or none */
    struct tb_d3dcompiler *d3dcompiler; /* for D3D11; NULL for other backends, or none */
    /* Why the backend has no shader compiler, when it needs one and has
     * none; empty otherwise. Scenes that compile their own shaders say it. */
    char no_compiler[DEMO_KIT_REASON_CAPACITY];
    tb_window *window;
    tb_vfs *files;            /* the demo's files (demo_files()) */
    tb_camera camera;         /* the fly camera, which 3D scenes draw from */
    tb_font_catalog *catalog; /* holds the fonts' bytes */
    tb_font *fonts[DEMO_KIT_FONT_COUNT];
    tb_font_spec specs[DEMO_KIT_FONT_COUNT]; /* each font's role, and its size */
    float pixel_size;                        /* the pixel font's design size, in pixels to the em */
    float ui_scale;                   /* the interface's zoom over the display's scale: 1 is 100% */
    const tb_engine_settings *engine; /* the engine's settings, which scenes may bind */
    bool cpu_skinning;                /* skinned meshes forced onto the CPU */
} demo_kit;

/* A frame of a kit scene. */
typedef struct demo_kit_frame
{
    /* The scene's simulated time since it entered, between its last two
     * ticks; still while it is paused. */
    double seconds;
    double delta_seconds; /* real time since the last frame */
} demo_kit_frame;

/* A kit scene: made when its demo begins, drawn each frame between the
 * renderer's begin and end, released when it ends. `state` is the scene's.
 * `event`, when a scene has one, sees each window event before the
 * inspector and the fly camera, and returns true to take it. */
typedef struct demo_kit_scene
{
    bool (*create)(demo_kit *box, void **state);
    void (*draw)(demo_kit *box, void *state, const demo_kit_frame *frame);
    void (*destroy)(demo_kit *box, void *state);
    bool (*event)(demo_kit *box, void *state, const tb_window_event *event);
    /* For a scene that owns raw RHI objects: release its memory alone, when
     * the device that held its objects is gone, as when the renderer moved
     * to another backend; the kit then makes the scene again. NULL for a
     * scene that draws through the renderer alone, whose handles outlive a
     * move. */
    void (*forget)(void *state);
    tb_vec4 clear; /* the color behind everything */
    /* A tool's: no design size, whatever the settings say, so that its
     * units are logical pixels over the whole window. */
    bool whole_window;
    /* The scene takes F1 to F12 before the inspector, which the backquote
     * then shows and hides alone. */
    bool function_keys;
} demo_kit_scene;

/* The host's side: a kit scene as a scene of the host. demo_kit_create()
 * makes the kit and the scene; the rest are the functions of every kit
 * demo's `demo_scene`. */
bool demo_kit_create(demo_context *context, const demo_kit_scene *scene, void **state);
void demo_kit_enter(demo_context *context, void *state);
void demo_kit_update(demo_context *context, void *state, const demo_time *time);
void demo_kit_draw(demo_context *context, void *state, const demo_time *time);
bool demo_kit_event(demo_context *context, void *state, const tb_window_event *event);
void demo_kit_pause(demo_context *context, void *state);
void demo_kit_settings_changed(demo_context *context, void *state, uint32_t changes);
void demo_kit_destroy(demo_context *context, void *state);

/* The shapes, which several scenes draw under what they show: every shape
 * the renderer generates, in the order of tb_mesh_shape, and a floor
 * (demo_kit_shapes.c). */
#define DEMO_KIT_SHAPE_COUNT 7

typedef struct demo_kit_shapes
{
    tb_mesh *meshes[DEMO_KIT_SHAPE_COUNT];
    tb_mesh *floor;
} demo_kit_shapes;

bool demo_kit_shapes_create(demo_kit *box, void **state);
void demo_kit_shapes_draw(demo_kit *box, void *state, const demo_kit_frame *frame);
void demo_kit_shapes_destroy(demo_kit *box, void *state);

/* Make a shader for the device's backend from HLSL in memory: compiled to
 * DXIL through DXC for D3D12, to DXBC through D3DCompiler for D3D11, and by
 * the engine's compiler for the rest; the text itself for the null backend,
 * which accepts anything. Errors are printed. */
bool demo_kit_shader(demo_kit *box, const char *path, const char *source, const char *entry,
                     tb_rhi_stage stage, tb_rhi_shader *shader);

/* A graphics pipeline that draws in the renderer's scene pass. */
tb_rhi_graphics_pipeline_desc demo_kit_pipeline_desc(const demo_kit *box);

/* A pipeline from one source's MainVS and MainPS, the shaders released;
 * false, with the reason printed, when it cannot be made. */
bool demo_kit_pipeline(demo_kit *box, const char *path, const char *source,
                       tb_rhi_graphics_pipeline_desc *desc, tb_rhi_pipeline *pipeline);

#endif
