/* What the renderer keeps, shared by its sources. */
#ifndef TB_RENDERER_INTERNAL_H
#define TB_RENDERER_INTERNAL_H

#include "canvas_internal.h"
#include "frame_pacer.h"
#include "rays.h"
#include "resolution_pacer.h"

#include "badger/arena.h"
#include "badger/decals.h"
#include "badger/fog.h"
#include "badger/font_catalog.h"
#include "badger/font_raster.h"
#include "badger/frame_generator.h"
#include "badger/light.h"
#include "badger/list.h"
#include "badger/material.h"
#include "badger/particles.h"
#include "badger/picture.h"
#include "badger/render_graph.h"
#include "badger/renderer.h"
#include "badger/sky.h"
#include "badger/thread.h"
#include "badger/viewport.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

struct tb_d3dcompiler;
struct tb_dxc;
struct tb_shader_cache;
struct tb_shader_library;

/* Frames the CPU prepares while the GPU draws the ones before. */
#define TB_RENDERER_FRAMES 2u
/* Bytes each frame in flight may write for its draws' constants and lines. */
#define TB_RENDERER_UPLOAD_BYTES ((uint64_t)16 * 1024 * 1024)
/* The jitter's positions before they repeat, as Unreal's default. */
#define TB_TEMPORAL_SAMPLES 8u
#define TB_RENDERER_COLOR_FORMAT TB_RHI_FORMAT_B8G8R8A8_UNORM
/* In high dynamic range, what stands in its place until the last pass, and the
 * swap chain's that pass writes. */
#define TB_RENDERER_HDR_FORMAT TB_RHI_FORMAT_R16G16B16A16_FLOAT
#define TB_RENDERER_HDR10_FORMAT TB_RHI_FORMAT_R10G10B10A2_UNORM
#define TB_RENDERER_DEPTH_FORMAT TB_RHI_FORMAT_D32_FLOAT
/* The raster lighting mode's targets: the scene's light, in linear HDR,
 * and the G-buffer's base color, octahedral normal, and surface (metallic,
 * roughness, ambient occlusion, and 1 for lit or 0 for unlit), the light
 * it gives, and its motion. */
#define TB_RENDERER_SCENE_FORMAT TB_RHI_FORMAT_R16G16B16A16_FLOAT
#define TB_RENDERER_BASE_COLOR_FORMAT TB_RHI_FORMAT_R8G8B8A8_SRGB
#define TB_RENDERER_NORMAL_FORMAT TB_RHI_FORMAT_R16G16_FLOAT
#define TB_RENDERER_SURFACE_FORMAT TB_RHI_FORMAT_R8G8B8A8_UNORM
#define TB_RENDERER_EMISSIVE_FORMAT TB_RHI_FORMAT_R11G11B10_FLOAT
#define TB_RENDERER_BEHIND_FORMAT TB_RHI_FORMAT_R32_FLOAT /* depth, copied to be read */
#define TB_RENDERER_SEEN_THROUGH_FORMAT TB_RHI_FORMAT_R16G16B16A16_FLOAT
#define TB_RENDERER_GUIDE_FORMAT TB_RHI_FORMAT_R16G16B16A16_FLOAT /* what decals are told */
/* How far each pixel moved since the last frame, in the scene's texture
 * coordinates; TB_RENDERER_NO_MOTION where no mesh was drawn. */
#define TB_RENDERER_MOTION_FORMAT TB_RHI_FORMAT_R16G16_FLOAT
#define TB_RENDERER_NO_MOTION 4.0f
#define TB_RENDERER_GBUFFER_TARGETS 5u
#define TB_RENDERER_GBUFFER_MOTION 4u
/* The render scale's bounds. */
#define TB_RENDERER_MIN_RENDER_SCALE 0.25f
#define TB_RENDERER_MAX_RENDER_SCALE 2.0f

/* An upload can target the active device or a separately owned candidate. */
typedef struct tb_renderer_upload_target
{
    tb_rhi_device *device;
    tb_rhi_pipeline mip_pipeline;
} tb_renderer_upload_target;

/* An owned texture or mesh and the CPU source that restores it. */
typedef struct tb_renderer_source
{
    tb_list_link link;
    const tb_mesh *mesh;
    tb_rhi_texture texture;
    bool mipmapped;
    tb_rhi_result (*upload)(tb_renderer_upload_target target, struct tb_renderer_source *source,
                            tb_rhi_error *error);
} tb_renderer_source;

/* A level of detail: a part of a mesh's indices. */
typedef struct tb_mesh_part
{
    uint32_t first_index;
    uint32_t index_count;
    float error; /* as tb_mesh_level's */
} tb_mesh_part;

struct tb_mesh
{
    tb_renderer_source source;
    void *cpu_vertices;
    uint32_t *cpu_indices;
    size_t vertex_bytes;
    tb_rhi_state vertex_state;
    tb_rhi_buffer vertices;
    tb_rhi_buffer indices;
    uint32_t index_count; /* of the full mesh, whose indices are the first */
    tb_mesh_part levels[TB_MESH_MAX_LEVELS];
    uint32_t level_count;
    /* A sphere around its vertices, in its space; as bound, when skinned. */
    tb_vec3 bound_center;
    float bound_radius;
    size_t ray_slot; /* of tb_rays::meshes */
};

/* A draw of an object, kept for the next frame's draw of it (motion.c). */
typedef struct tb_motion_draw
{
    uint64_t object; /* never 0 */
    uint32_t part;   /* which of the object's draws, in order */
    const tb_mesh *mesh;
    tb_mat4 transform;
    bool skinned;
    bool on_cpu;             /* skinned, and on the CPU */
    uint64_t skinned_offset; /* bytes into the frame's skinned vertices, of either kind */
} tb_motion_draw;

/* A frame's draws of objects, and where each is among them. */
typedef struct tb_motion_frame
{
    tb_motion_draw *draws;
    size_t count;
    size_t capacity;
    size_t *slots; /* one more than a draw's index, by hash; 0 for none */
    size_t slot_count;
} tb_motion_frame;

/* A draw's constants, as the mesh shader's DrawConstants lays them out. */
typedef struct tb_renderer_draw_constants
{
    tb_mat4 clip;
    tb_mat4 model;
    tb_vec4 color;
    tb_vec4 light; /* the light's direction, and 1 to light the mesh or 0 */
} tb_renderer_draw_constants;

/* A light as the lighting shader reads it, 64 bytes in the frame's
 * uploads. */
typedef struct tb_packed_light
{
    tb_vec4 position;  /* in the world; w: 1 / range squared, 0 for none */
    tb_vec4 direction; /* the way its light goes, of unit length; w: its tb_light_kind */
    /* color * intensity * pi, which a Lambert surface divides by pi; w: its
     * source's radius, in meters, or, a meter away, for a directional */
    tb_vec4 radiance;
    /* a spot's cosine of its outer angle, and 1 / (cos inner - cos outer);
     * z: 1 for the light of the sun's shadow map, TB_LIGHT_MAPPED and more for one
     * with a map of its own (tb_light_shadow_mark()); w: one more than its channel of
     * the traced shadows, TB_RAY_SHADOW_CHANNELS + 1 where it shares theirs with
     * the others past them, or 0 for no shadow of rays */
    tb_vec4 cone;
} tb_packed_light;

/* From where a packed light's `cone.z` is a map of its own: twice its first tile's place
 * among the frame's, and one more for the six of a cube. */
#define TB_LIGHT_MAPPED 2u
/* The tiles of the shadows of lights, in classes of three sizes (light_shadows.c). */
#define TB_LIGHT_TILE_CLASSES 3u
#define TB_LIGHT_TILES 352u

/* A tile, as the lighting shaders read it: rows that take a point of the world to across,
 * up and along the way the tile looks. */
typedef struct tb_packed_light_tile
{
    tb_vec4 across;
    tb_vec4 down;
    tb_vec4 deep;
    tb_vec4 place; /* its left and top in the texture and its side, in texels; and how wide a
                      texel is, a meter away */
} tb_packed_light_tile;

typedef struct tb_light_tile
{
    uint64_t signature; /* what its depth depends on, as it was drawn; 0 for never */
    bool taken;
} tb_light_tile;

/* The tiles of a light, held from frame to frame. */
typedef struct tb_light_map
{
    uint32_t slot; /* the light's, and the generation of its handle */
    uint32_t generation;
    uint32_t kind;       /* the class of its tiles */
    uint32_t tile_count; /* 0 for no light */
    uint32_t tiles[6];
    bool wanted;
} tb_light_map;

/* What a tile sees: a pyramid from the light. */
typedef struct tb_light_tile_view
{
    tb_vec3 position;
    tb_vec3 right;
    tb_vec3 up;
    tb_vec3 forward;
    float range;
    float nearest; /* how far away along `forward` it begins to see */
    float slope;   /* how far it sees across, a meter away */
    float texel;   /* how wide a texel is there */
} tb_light_tile_view;

typedef struct tb_shadow_sphere
{
    tb_vec3 center;
    float radius;
} tb_shadow_sphere;

/* Draws that differ only in where they are, which one call draws (batches.c). */
typedef struct tb_draw_batch
{
    uint32_t draw;  /* the first of them, which stands for all */
    uint32_t first; /* where in the order of draws they begin */
    uint32_t count;
} tb_draw_batch;

/* What a view sees of a batch: a part of the view's list. */
typedef struct tb_batch_run
{
    uint32_t draw; /* the batch's first */
    uint32_t first;
    uint32_t count;
} tb_batch_run;

/* What the camera sees, or a light: its runs, and where in the uploads its list is. */
typedef struct tb_batch_view
{
    size_t first_run;
    size_t run_count;
    size_t draw_count;
    uint64_t list;
} tb_batch_view;

#define TB_DRAW_ROW_BYTES 96u

typedef struct tb_batches
{
    tb_draw_batch *batches;
    size_t count;
    uint32_t *order; /* the draws, batch after batch */
    uint32_t *of;    /* each draw's batch */
    uint32_t *list;  /* a view's, as it is made */
    size_t draw_capacity;
    uint32_t *slots; /* one more than a batch's index, by hash; 0 for none */
    size_t slot_count;
    tb_batch_run *runs; /* of every view of the frame */
    size_t run_count;
    size_t run_capacity;
    uint64_t rows; /* where in the frame's uploads the draws' transforms are */
    size_t row_count;
} tb_batches;

/* Whether a view sees one of the renderer's draws. */
typedef bool tb_batch_sees_function(const void *context, const tb_renderer *renderer,
                                    uint32_t draw);

/* Put the frame's draws together, and their transforms into its uploads. */
void tb_renderer_batches_prepare(tb_renderer *renderer);
/* What a view sees of them, valid until the next frame: nothing where the uploads are full. */
tb_batch_view tb_renderer_batches_see(tb_renderer *renderer, tb_batch_sees_function *sees,
                                      const void *context);
/* One of a view's runs. Never NULL. */
const tb_batch_run *tb_renderer_batch_run(const tb_renderer *renderer, const tb_batch_view *view,
                                          size_t index);
/* Whether a draw is in a tb_frustum, the context. */
bool tb_batch_seen_through(const void *context, const tb_renderer *renderer, uint32_t draw);
void tb_renderer_batches_destroy(tb_renderer *renderer);

typedef struct tb_light_tile_draw
{
    uint32_t tile;
    tb_batch_view seen;
    tb_light_tile_view view;
} tb_light_tile_draw;

/* The shadows of point and spot lights, kept from frame to frame. */
/* What a decal shows of its material: bindless indices, and what multiplies them. */
typedef struct tb_decal_look
{
    uint32_t base_color;
    uint32_t normal;
    uint32_t metallic_roughness;
    uint32_t emissive;
    tb_vec4 color;
    float roughness;
    float metallic;
    float normal_scale;
    tb_vec4 uv;             /* the scale, then the offset */
    tb_vec4 emissive_color; /* and the alpha cutoff */
} tb_decal_look;

tb_decal_look tb_material_decal_look(const tb_material *material);

/* A decal of a frame (decal_draw.c). */
typedef struct tb_frame_decal
{
    tb_decal decal;
    tb_decal_look look;
    uint64_t offset; /* in the frame's uploads; UINT64_MAX when it is not drawn */
} tb_frame_decal;

typedef struct tb_frame_decals
{
    tb_frame_decal *all;
    size_t count;
    size_t capacity;
    size_t drawn; /* of them, those that are in the frame's uploads */
} tb_frame_decals;

/* Particles drawn by one call of a frame (particle_draw.c). */
typedef struct tb_particle_group
{
    tb_particle_look look;
    size_t first; /* of the frame's */
    size_t count;
    float away;      /* meters from the camera to the middle of them, straight ahead */
    uint64_t offset; /* in the frame's uploads; UINT64_MAX when there was no room */
} tb_particle_group;

/* A frame's particles, of every group one after another. */
typedef struct tb_frame_particles
{
    tb_particle *all;
    size_t count;
    size_t capacity;
    tb_particle_group *groups;
    size_t group_count;
    size_t group_capacity;
    bool soft; /* some fade where they meet what is solid */
    bool lit;  /* some are lit by the scene */
} tb_frame_particles;

/* The cells a view is cut in to light its fog, as Fog.hlsli reads them; none of any for
 * fog without lamps. */
typedef struct tb_fog_grid
{
    uint32_t columns;
    uint32_t rows;
    uint32_t slices;       /* away from the eye */
    uint32_t side_by_side; /* slices across the texture that holds them */
} tb_fog_grid;

/* The light of the last frame's cells, and what they were seen through (fog.c). */
typedef struct tb_fog_kept
{
    tb_fog_grid grid;
    tb_rhi_texture cells[2]; /* one read, one written */
    tb_rhi_state state[2];
    uint32_t written; /* which of `cells` the next frame writes */
    uint32_t frame;   /* frames lit, which say where in a cell one looks */
    bool holds;       /* the one not written has the last frame's */
    tb_mat4 clip;     /* the last frame's, unjittered */
    tb_vec3 eye;
} tb_fog_kept;

typedef struct tb_light_shadows
{
    tb_rhi_texture atlas; /* none until a light has a map */
    tb_rhi_state state;
    uint32_t side;
    bool fresh; /* nothing was drawn to it yet */
    uint32_t frame;
    tb_light_tile tiles[TB_LIGHT_TILES];
    tb_light_map maps[TB_RENDERER_MAX_LIGHT_SHADOWS];
    tb_light_tile_draw drawn[TB_LIGHT_TILES]; /* the tiles the frame draws again */
    size_t drawn_count;
    uint64_t *signatures; /* what each draw's shadow depends on; 0 for none */
    size_t signature_capacity;
} tb_light_shadows;

/* A light of the scene, and the generation of the handles that name it. */
typedef struct tb_light_slot
{
    tb_light light;
    uint32_t generation; /* of 16 bits, never 0 */
    bool used;
} tb_light_slot;

typedef struct tb_renderer_draw
{
    const tb_mesh *mesh;
    const tb_material *material; /* NULL for a color alone */
    tb_mat4 transform;
    tb_vec4 color;
    tb_mesh_shading shading;
    tb_shadow_sphere bounds; /* around what it draws, in the world */
    uint32_t level;          /* of the mesh, by how large the camera sees it */
    /* Its batch's, where in the frame's uploads; UINT64_MAX when they ran out, or the camera
     * does not see it. */
    uint64_t constants;
    bool skinned;            /* its vertices are the frame's skinned vertices, not its mesh's */
    bool skinned_on_cpu;     /* skinned, and they are the frame's skinned on the CPU */
    uint64_t skinned_offset; /* bytes into the frame's skinned vertices, of either kind */
    /* The same of the last frame, or of this one where it is not known. */
    tb_mat4 previous_transform;
    uint64_t previous_offset;
    bool previous_skinned; /* `previous_offset` is into the last frame's */
} tb_renderer_draw;

/* A skinned draw of the frame, which the skinning pass skins. */
typedef struct tb_renderer_skin
{
    uint32_t source;       /* the bindless index of the mesh's vertices */
    uint32_t vertex_count; /* of the mesh */
    uint64_t joints;       /* its joint matrices' offset in the frame's uploads */
    uint32_t joint_count;
    uint64_t output; /* bytes into the frame's skinned vertices */
} tb_renderer_skin;

typedef struct tb_renderer_custom
{
    tb_renderer_draw_function *draw;
    void *context;
} tb_renderer_custom;

typedef struct tb_renderer_line_vertex
{
    tb_vec3 position;
    tb_vec4 color;
} tb_renderer_line_vertex;

/* Lines of one layer: tested against depth, or on top. */
typedef struct tb_renderer_lines
{
    tb_renderer_line_vertex *vertices;
    size_t count;
    size_t capacity;
} tb_renderer_lines;

/* A glyph drawn this frame, kept so that it can be found in the atlas
 * again when the atlas clears before the frame ends. */
typedef struct tb_canvas_glyph
{
    size_t quad; /* its quad, an index of the canvas's batch */
    const tb_font *font;
    uint16_t glyph;
    tb_font_raster_options options;
    uint64_t generation; /* the atlas's, when the glyph was placed */
} tb_canvas_glyph;

/* A label at a point in the world, its text in the labels' bytes. */
typedef struct tb_renderer_label
{
    tb_vec3 position;
    tb_vec4 color;
    size_t offset;
    size_t length;
} tb_renderer_label;

/* What one frame in flight writes for the GPU. */
typedef struct tb_renderer_frame
{
    tb_rhi_buffer upload;
    uint64_t used;
    uint64_t submission; /* the last that read it */
} tb_renderer_frame;

/* How soon frames show their input (latency.c). Times are of
 * tb_platform_clock_nanoseconds(). */
typedef struct tb_renderer_latency
{
    const tb_latency_reducer *reducers[TB_RENDERER_MAX_LATENCY_REDUCERS];
    size_t reducer_count;
    const tb_latency_reducer *reducer; /* the one started, or NULL for the engine's pacing */
    void *state;                       /* the reducer's */
    tb_latency_error why_not;
    bool sought; /* a reducer was looked for on this device */
    tb_latency_mode mode_asked;
    tb_latency_mode mode;
    tb_frame_pacer pacer;
    uint64_t frame;      /* the number of the last frame begun; the first is 1 */
    uint64_t began;      /* when it began */
    uint64_t submission; /* of the last frame drawn */
    bool begun;          /* a frame has begun and is not submitted */
    bool starved;        /* the GPU had nothing to do as the last frame came */
    tb_latency_report last;
} tb_renderer_latency;

/* The frames shown between the rendered ones (frame_generation.c). */
typedef struct tb_renderer_generation
{
    const tb_frame_generator *generators[TB_RENDERER_MAX_FRAME_GENERATORS];
    size_t generator_count;
    const tb_frame_generator *generator; /* the one started, or NULL */
    void *state;                         /* the generator's */
    tb_frame_generator_error why_not;
    tb_frame_generator_error failure; /* of the one that runs, which the next frame stops */
    tb_frame_generation mode;         /* as asked for */
    bool sought;                      /* a generator was looked for on this device */
    bool held;                        /* off for the frame being made */
    uint32_t steady;                  /* frames drawn since the window's size changed */
    uint32_t generated;               /* what the generator was last told */
    bool automatic;
    const char *resting; /* why it was told 0; NULL where it was not */
    uint32_t most;       /* what one said it makes on this device; 0 until one has run */
    uint64_t rendered;
    uint64_t shown;
} tb_renderer_generation;

/* What draws into the frame's output, in the output's format; none without
 * bindless resources. */
typedef struct tb_output_pipelines
{
    tb_rhi_pipeline tonemap;
    tb_rhi_pipeline lines;
    tb_rhi_pipeline canvas;
    tb_rhi_pipeline upscale;
} tb_output_pipelines;

/* High dynamic range output (hdr_output.c). */
typedef struct tb_renderer_hdr
{
    tb_renderer_hdr_output asked;
    bool on;      /* the swap chain is HDR10, and what is drawn half floats */
    bool refused; /* it failed: not tried again until asked anew */
    float white;  /* nits, while it is on */
    float peak;
    const char *why_not; /* NULL where it is on, or not asked for */
    char refusal[TB_RHI_MESSAGE_CAPACITY];
    tb_output_pipelines pipelines; /* made when it is first turned on */
    tb_rhi_pipeline encode_pipeline;
} tb_renderer_hdr;

/* What the limit on flashing keeps between frames (flashing.c). */
typedef struct tb_flashing
{
    tb_rhi_pipeline meter_pipeline; /* made when it is first asked for */
    tb_rhi_pipeline spread_pipeline;
    tb_rhi_pipeline limit_pipeline;
    tb_rhi_texture shown[2]; /* what was shown, one read while the other is written */
    tb_rhi_texture cells[2];
    tb_rhi_state state[2]; /* of a frame's both */
    uint32_t written;      /* the one the next frame writes */
    uint32_t width;        /* what they were made for */
    uint32_t height;
    tb_rhi_format format;
    uint64_t metered; /* when, by tb_platform_clock_nanoseconds() */
    bool follows;     /* the other holds the last frame's */
    bool refused;     /* it could not be, on this device */
} tb_flashing;

struct tb_renderer
{
    tb_rhi_device *device;
    tb_list sources;
    tb_rhi_device_info info;
    tb_rhi_swap_chain *chain;
    struct tb_dxc *dxc;                       /* NULL where shaders come from the library only */
    struct tb_d3dcompiler *d3dcompiler;       /* D3D11's; NULL as dxc is */
    struct tb_shader_library *shader_library; /* of the device's backend; NULL for none */
    struct tb_shader_cache *shader_cache;     /* borrowed; NULL for none */
    bool shader_library_only;
    struct tb_window *window;
    struct tb_log *log;
    tb_render_graph *graph;
    uint32_t width; /* of the swap chain, in pixels */
    uint32_t height;

    /* The display policy, the player's aspect ratio, and the viewport they
     * give the swap chain. In the viewport render mode, the 3D scene and the
     * design's canvas are drawn into the viewport's target, which is
     * upscaled into its rectangle; in the canvas mode, straight into it. */
    tb_viewport_policy viewport_policy;
    float aspect_ratio;
    tb_viewport viewport;
    /* Where the 3D scene is drawn on its output, in the output's pixels:
     * the viewport's rectangle of the swap chain, or the whole target. */
    tb_rhi_rect scene_rect;
    bool viewport_mode_said; /* that the viewport render mode needs bindless was logged */
    tb_renderer_exposure exposure;
    tb_rhi_pipeline exposure_meter_pipeline;
    tb_rhi_pipeline exposure_adapt_pipeline;
    tb_rhi_texture exposure_kept[2]; /* none until it is automatic */
    tb_rhi_state exposure_state[2];
    uint32_t exposure_written; /* the one the next frame writes */
    bool exposure_follows;     /* the other holds the last frame's */
    uint64_t exposure_metered; /* when, by tb_platform_clock_nanoseconds() */
    tb_picture picture;
    uint32_t picture_frame; /* frames pictured, which the grain changes with */
    tb_rhi_pipeline bloom_down_pipeline;
    tb_rhi_pipeline bloom_up_pipeline;
    float frame_seconds; /* as it was said; 0 to measure it */
    uint64_t blur_drawn; /* when motion was last blurred, by tb_platform_clock_nanoseconds();
                            0 where the last frame's was not */
    tb_rhi_pipeline blur_pixels_pipeline;
    tb_rhi_pipeline blur_pipeline;
    tb_rhi_pipeline reach_tiles_pipeline;
    tb_rhi_pipeline reach_near_pipeline;
    tb_rhi_pipeline lens_half_pipeline;
    tb_rhi_pipeline lens_blur_pipeline;
    tb_rhi_pipeline lens_fill_pipeline;
    tb_rhi_pipeline lens_apply_pipeline;
    tb_frame_decals decals;
    tb_rhi_pipeline decal_pipeline;
    tb_rhi_pipeline decal_guide_pipeline;
    tb_frame_particles particles;
    tb_rhi_pipeline particle_pipeline;
    tb_fog fog;
    tb_fog_kept fog_kept;
    tb_rhi_pipeline fog_light_pipeline;
    tb_rhi_pipeline fog_gather_pipeline;
    tb_rhi_pipeline fog_apply_pipeline;
    tb_rhi_pipeline sky_filter_pipeline;
    tb_rhi_texture sky_light; /* the sky's cube map, filtered; none until there is one */
    tb_rhi_state sky_light_state;
    tb_rhi_texture sky_light_of; /* the cube map it was filtered from */
    bool sky_light_stale;        /* what it was filtered from may have changed, or it is lost */
    tb_rhi_pipeline occlusion_pipeline;
    tb_rhi_pipeline occlusion_filter_pipeline;
    tb_rhi_pipeline reflection_pipeline;
    tb_rhi_pipeline reflection_apply_pipeline;
    tb_rhi_pipeline upscale_opacity_pipeline; /* the same, to one channel */
    tb_renderer_hdr hdr;
    bool vsync;
    bool vsync_wanted;
    bool vsync_changed;

    /* The raster lighting mode, on a device with bindless resources: a
     * G-buffer lit by a full-screen pass, tone mapped into the swap chain.
     * Without, meshes are drawn lit by one light straight into it. */
    bool deferred;
    tb_rhi_pipeline mesh_pipeline;                /* without bindless resources */
    tb_rhi_pipeline line_pipeline;                /* lines tested against depth */
    tb_rhi_pipeline line_top_pipeline;            /* lines on top */
    tb_rhi_pipeline lighting_pipeline;            /* with bindless resources */
    tb_rhi_pipeline lighting_unshadowed_pipeline; /* of a frame with no shadow map */
    tb_output_pipelines output;                   /* with bindless resources */
    tb_rhi_pipeline brightness_pipeline;          /* made when a brightness is first asked for */
    bool brightness_refused;                      /* it could not be, on this device */
    bool finishing;                               /* this frame ends with a pass of its own */
    tb_flashing flashing;
    tb_light_slot *lights; /* the scene's, by slot */
    size_t light_slots;    /* in use or freed */
    size_t light_capacity;
    tb_packed_light *packed_lights; /* the frame's, as shaders read them */
    size_t packed_capacity;
    uint32_t *light_masks; /* and the grid's masks of them (light_grid.h) */
    size_t light_masks_capacity;
    size_t light_count;
    tb_vec3 ambient_sky; /* without a sky */
    tb_vec3 ambient_ground;

    /* What the frames are made with, and what they may be. */
    tb_renderer_profile profile_asked;
    tb_renderer_capabilities capabilities;
    tb_renderer_quality quality_asked;
    tb_renderer_quality quality; /* in effect, within the capabilities */
    uint32_t render_width;       /* the scene's, its rectangle's times the render scale */
    uint32_t render_height;
    tb_resolution_pacer resolution; /* of dynamic resolution, while it runs */

    /* Temporal anti-aliasing (temporal.c). */
    tb_rhi_pipeline temporal_pipeline;
    tb_rhi_texture history[2];         /* at the scene's rectangle's size; one read, one written */
    tb_rhi_texture history_surface[2]; /* the surface each pixel of them showed, beside it */
    tb_rhi_state history_state[2];     /* where each was left, its surface with it */
    uint32_t history_width;            /* of the history textures */
    uint32_t history_height;
    uint32_t history_written; /* which of `history` the next frame writes */
    bool history_valid;       /* the one not written holds the last frame */
    uint32_t jitter_frame;    /* frames jittered, for the Halton sequence */
    tb_mat4 previous_clip;    /* the last frame's clip, unjittered */
    bool previous_clip_known; /* there was one, and no cut since */
    tb_camera_projection previous_projection;

    /* The upscalers beside the engine's own (upscaler.c). */
    const tb_upscaler *upscalers[TB_RENDERER_MAX_UPSCALERS];
    size_t upscaler_count;
    const tb_upscaler *upscaler; /* the one started, or NULL */
    void *upscaler_state;
    const tb_upscaler *upscaler_refused; /* asked for, and could not run */
    bool upscaler_automatic;             /* the last frame asked for whichever runs */
    size_t upscalers_passed;             /* of those given, by such frames, as they do not run */
    tb_upscaler_error upscaler_why_not;
    bool upscaling;       /* it draws this frame, in the temporal pass's place */
    bool reconstructing;  /* and denoises what rays trace in it */
    bool upscaler_failed; /* while the frame was recorded */
    tb_rhi_pipeline upscaler_motion_pipeline;
    tb_rhi_pipeline upscaler_guides_pipeline;

    tb_renderer_latency latency;
    tb_renderer_generation generation;

    tb_renderer_frame frames[TB_RENDERER_FRAMES];
    uint32_t slot;
    bool in_frame;
    tb_camera camera;
    /* Where in the viewport the camera's picture is placed, in units; of no
     * size for the whole viewport (tb_renderer_set_camera_rect()). */
    float camera_rect[4];
    tb_vec4 clear;
    tb_renderer_draw *draws;
    size_t draw_count;
    size_t transparent_count;  /* of them, those the transparent pass draws */
    size_t transmissive_count; /* and of those, the ones that let light through */
    size_t glossy_count;       /* and the ones smooth enough to reflect the screen */
    size_t draw_capacity;
    tb_batches batches;
    tb_renderer_custom *customs;
    size_t custom_count;
    size_t custom_capacity;
    tb_mutex lines_lock; /* guards lines, which any thread may add to */
    tb_renderer_lines lines[2];

    tb_rhi_pipeline material_pipeline; /* into the G-buffer; none without bindless */
    /* The same, of a material seen from behind too, and of one cut out by
     * its alpha or of a mesh that is mirrored. */
    tb_rhi_pipeline two_sided_pipeline;
    tb_rhi_pipeline masked_pipeline;
    /* What is seen through (transparent.c): the faces turned toward the camera
     * and those turned away. */
    tb_rhi_pipeline transparent_pipelines[2];
    tb_rhi_pipeline scene_behind_pipeline;  /* what those that let light through read */
    tb_rhi_pipeline shadow_pipeline;        /* the sun's shadows (shadows.c) */
    tb_rhi_pipeline shadow_cutout_pipeline; /* of what a texture cuts out */
    tb_rhi_pipeline shadow_clear_pipeline;
    tb_light_shadows light_shadows;
    tb_rhi_pipeline mip_pipeline;    /* none without bindless resources */
    tb_rhi_sampler material_sampler; /* trilinear, repeating, anisotropic */
    uint32_t anisotropy;             /* of material_sampler */
    uint32_t anisotropy_wanted;      /* from the next frame on */
    tb_texture *material_white;      /* what a material without a texture samples */
    tb_texture *material_flat;       /* the normal map of a material without one */

    tb_sky sky;                   /* behind every frame, until changed */
    tb_rhi_pipeline sky_pipeline; /* none without bindless resources */

    /* Motion (motion.c): this frame's draws of objects and the last's. */
    tb_motion_frame motion[2];
    uint32_t motion_written; /* which is this frame's */
    uint64_t object;         /* what the draws that follow are of; 0 for none */
    uint32_t object_part;    /* how many draws of it there were */

    tb_rays rays; /* rays.c */

    tb_rhi_pipeline skin_pipeline; /* none where the GPU cannot skin */
    /* The skinned vertices of this frame and the last, by motion_written. */
    tb_rhi_buffer skinned_vertices[2];
    uint64_t skinned_capacity[2]; /* their bytes */
    tb_rhi_state skinned_state[2];
    tb_renderer_skin *skins; /* this frame's, for the skinning pass */
    size_t skin_count;
    size_t skin_capacity;
    uint64_t skinned_bytes; /* of the frame's skinned vertices */
    /* Why the GPU cannot skin, so that the CPU does; "" when it can. */
    char skin_unavailable[TB_RHI_MESSAGE_CAPACITY];
    bool skin_cpu_forced; /* the CPU skins from the next frame on */
    bool skin_on_cpu;     /* the CPU skins this frame */
    /* What the CPU skinned this frame and the last, by motion_written. */
    tb_mesh_vertex *cpu_skinned[2];
    size_t cpu_skinned_count[2];
    size_t cpu_skinned_capacity[2];

    tb_canvas_batch canvas; /* this frame's 2D */
    tb_rhi_pipeline canvas_opacity_pipeline;
    tb_rhi_sampler canvas_samplers[2]; /* linear, nearest */
    tb_image *canvas_white;            /* what solid quads sample */
    tb_canvas_stats canvas_stats;      /* of the last frame */

    tb_font_atlas *glyph_atlas;   /* the glyphs text is drawn from */
    tb_rhi_texture glyph_texture; /* the atlas's image on the GPU */
    uint32_t glyph_texture_index; /* its bindless index */
    uint32_t glyph_side;          /* its width and height */
    bool glyph_texture_written;   /* its first copy has been made */
    tb_arena *text_arena;         /* layouts, while text is drawn */
    tb_canvas_glyph *glyphs;      /* this frame's */
    size_t glyph_count;
    size_t glyph_capacity;
    size_t glyphs_hidden;      /* this frame's, the atlas could not hold */
    const tb_font *debug_font; /* labels', as chosen; NULL for the default */
    float debug_font_size;
    tb_font_catalog *default_catalog; /* holds the default debug font's bytes */
    tb_font *default_debug_font;      /* the catalog's UI font, opened when first needed */
    bool default_debug_font_tried;
    tb_renderer_label *labels; /* this frame's; guarded by lines_lock */
    size_t label_count;
    size_t label_capacity;
    char *label_bytes; /* their text */
    size_t label_bytes_used;
    size_t label_bytes_capacity;

    bool capture_next;
    tb_rhi_buffer capture;
    uint8_t *captured;
    uint32_t captured_width;
    uint32_t captured_height;
};

typedef tb_rhi_result tb_renderer_attach(tb_rhi_device *device, struct tb_window *window,
                                         const tb_rhi_swap_chain_desc *desc,
                                         tb_rhi_swap_chain **chain, tb_rhi_error *error);
/* Attach is the destination's window acquisition. Source rollback always uses its real backend. */
tb_rhi_result tb_renderer_switch_with(tb_renderer *renderer, const tb_rhi_device_options *options,
                                      struct tb_vfs *shaders, tb_renderer_attach *attach,
                                      tb_rhi_error *error);

void tb_renderer_mesh_init(tb_renderer *renderer, tb_mesh *mesh, const void *vertices,
                           size_t vertex_bytes, const tb_mesh_level *levels, size_t level_count,
                           bool skinned);
/* Choose the level of detail each of the frame's draws is drawn in (mesh_detail.c). */
void tb_renderer_choose_levels(tb_renderer *renderer);
/* The indices a draw's level has. */
tb_mesh_part tb_renderer_draw_part(const tb_renderer_draw *draw);
void tb_renderer_mesh_release(tb_renderer *renderer, tb_mesh *mesh);
void tb_render_graph_discard_pool(tb_render_graph *graph);

/* The skinning pass of a frame being recorded. */
typedef struct tb_skinning_recording
{
    tb_renderer *renderer;
    tb_render_graph_buffer vertices; /* what it writes; none when nothing is skinned */
    tb_render_graph_buffer previous; /* the last frame's; none when there are none */
} tb_skinning_recording;

/* Where a pass finds the frame's skinned vertices. */
typedef struct tb_skinned_sources
{
    tb_render_graph_buffer vertices; /* the GPU's; none when nothing is skinned */
    uint64_t on_cpu;                 /* the CPU's, in the uploads; UINT64_MAX for none */
} tb_skinned_sources;

/* The vertices a draw is drawn from, inside a pass: false when they did not
 * fit in the frame's uploads. */
bool tb_renderer_draw_vertices(const tb_renderer *renderer, const tb_render_graph *graph,
                               const tb_skinned_sources *skinned, const tb_renderer_draw *draw,
                               tb_rhi_buffer *vertices, uint64_t *offset);

/* The parts of the sun's shadow map: two across and two down. */
#define TB_SHADOW_CASCADES 4u

/* A part of the sun's shadow map. */
typedef struct tb_shadow_cascade
{
    tb_mat4 clip;      /* from the world */
    float texel;       /* meters a texel is wide */
    float depth_texel; /* the depth that many meters are */
} tb_shadow_cascade;

/* A cascade as the lighting shader reads it: the rows of its clip, and how
 * far a surface is moved along its normal and toward the light. */
typedef struct tb_packed_cascade
{
    tb_vec4 across;
    tb_vec4 down;
    tb_vec4 deep;
    tb_vec4 bias;
} tb_packed_cascade;

/* The sun's shadows in a frame being recorded. */
typedef struct tb_shadow_recording
{
    tb_renderer *renderer;
    tb_shadow_cascade cascades[TB_SHADOW_CASCADES];
    tb_skinned_sources skinned;
    size_t caster;   /* the light's slot; SIZE_MAX for the default light */
    uint32_t side;   /* pixels a side of a part; 0 for no shadows this frame */
    uint64_t offset; /* of its packed cascades in the frame's uploads */
    tb_batch_view seen[TB_SHADOW_CASCADES];
    tb_render_graph_texture map;
} tb_shadow_recording;

/* Where the slices of the view are cut, from `nearest` for 0 to `farthest`
 * for `count` (shadows.c). */
float tb_shadow_split(uint32_t index, uint32_t count, float nearest, float farthest);

/* The part of a shadow map of a light going `way`, of unit length, that
 * holds a slice, from the depth `nearest` along the way or its own. */
tb_shadow_cascade tb_shadow_fit(tb_shadow_sphere slice, tb_vec3 way, float nearest, uint32_t side);

/* A sphere around what a transform makes of what is in one. */
tb_shadow_sphere tb_sphere_transformed(const tb_mat4 *transform, tb_shadow_sphere sphere);

/* Choose the light that casts, and fit its cascades to the frame, before
 * the lighting's upload. */
void tb_renderer_shadows_prepare(tb_renderer *renderer, tb_shadow_recording *recording);

/* Add the pass that draws the shadow map, when there is one, with
 * `recording->skinned` filled in. `recording` lives until the graph is
 * executed. */
void tb_renderer_shadows_record(tb_renderer *renderer, tb_shadow_recording *recording);

/* Draw what a light sees, as depth, through a clip transform from the world, in a pass that
 * draws shadows; `bound` is the pipeline bound. */
void tb_shadow_draw_view(const tb_renderer *renderer, const tb_render_graph_pass_context *pass,
                         const tb_skinned_sources *skinned, const tb_mat4 *clip,
                         const tb_batch_view *view, tb_rhi_pipeline bound);

/* What a frame's shadows of point and spot lights are drawn with (light_shadows.c). */
typedef struct tb_light_shadow_recording
{
    tb_renderer *renderer;
    tb_skinned_sources skinned;
    const tb_light_map *maps[TB_RENDERER_MAX_LIGHT_SHADOWS]; /* the renderer's */
    uint32_t first_tile[TB_RENDERER_MAX_LIGHT_SHADOWS];      /* each map's, of the uploaded */
    size_t map_count;
    uint64_t offset;               /* of the tiles in the frame's uploads */
    tb_render_graph_texture atlas; /* where any is drawn this frame; else none */
} tb_light_shadow_recording;

/* Where a tile is in a texture of a side. */
tb_rhi_rect tb_light_tile_rect(uint32_t tile, uint32_t atlas);

/* The tiles a light is mapped with: 1 for a spot, or 6, the faces of a cube. */
uint32_t tb_light_tile_count(const tb_light *light);

/* What a tile of a side sees: a light's one, or a face of its cube. */
tb_light_tile_view tb_light_tile_view_of(const tb_light *light, uint32_t face, uint32_t side);

/* From the world to a tile's clip space. */
tb_mat4 tb_light_tile_clip(const tb_light_tile_view *view);

/* Whether a sphere may be in what a tile sees of its light. */
bool tb_light_tile_reaches(const tb_light_tile_view *view, tb_vec3 center, float radius);

/* Choose the lights that have a map this frame and the tiles to draw again, and write the
 * tiles to the uploads: none where rays trace the shadows, or the quality has none. */
void tb_renderer_light_shadows_prepare(tb_renderer *renderer, tb_light_shadow_recording *recording);

/* What a packed light's `cone.z` says of a light's map, 0 where it has none. */
float tb_light_shadow_mark(const tb_light_shadow_recording *recording, size_t slot);

/* Add the pass that draws them, where any is to be drawn. */
void tb_renderer_light_shadows_record(tb_renderer *renderer, tb_light_shadow_recording *recording);

/* Forget every tile, as when what they were drawn on is lost; `alive` where the device that
 * made their texture is still the renderer's. */
void tb_renderer_light_shadows_forget(tb_renderer *renderer, bool alive);

tb_rhi_result tb_renderer_light_shadows_create(tb_renderer *renderer, tb_rhi_error *error);
void tb_renderer_light_shadows_destroy(tb_renderer *renderer);
tb_rhi_result tb_renderer_shadows_create(tb_renderer *renderer, tb_rhi_error *error);
void tb_renderer_shadows_destroy(tb_renderer *renderer);

/* The canvas's draw into one target in a frame being recorded. */
typedef struct tb_canvas_draw
{
    tb_renderer *renderer;
    uint64_t offset; /* of its quads in the frame's uploads */
    uint32_t count;
    /* Its quads, in the canvas's batch, which holds them until the next
     * frame begins: what splits them into runs of one image. */
    const tb_canvas_quad *quads;
    uint32_t width; /* of the target, in pixels */
    uint32_t height;
} tb_canvas_draw;

/* The canvas's draws in a frame being recorded, by tb_canvas_target. */
typedef struct tb_canvas_recording
{
    tb_canvas_draw targets[TB_CANVAS_TARGET_COUNT];
} tb_canvas_recording;

/* Make a pipeline of a shader of the renderer's own, with entry points
 * MainVS and MainPS, for the device's backend, as tb_renderer_shader()
 * finds or compiles each. */
tb_rhi_result tb_renderer_pipeline(tb_renderer *renderer, const char *path, const char *source,
                                   tb_rhi_graphics_pipeline_desc *desc, tb_rhi_pipeline *pipeline,
                                   tb_rhi_error *error);

/* The same, with a pixel shader of another entry point than MainPS, or with
 * none, for depth alone, when it is NULL. */
tb_rhi_result tb_renderer_pipeline_of(tb_renderer *renderer, const char *path, const char *source,
                                      const char *pixel_entry, tb_rhi_graphics_pipeline_desc *desc,
                                      tb_rhi_pipeline *pipeline, tb_rhi_error *error);

/* Write bytes to this frame's uploads at an alignment; their offset, or
 * UINT64_MAX when they are full. */
uint64_t tb_renderer_upload(tb_renderer *renderer, const void *data, size_t size,
                            uint64_t alignment);

/* Bytes this frame's uploads have left at an alignment. */
uint64_t tb_renderer_upload_room(const tb_renderer *renderer, uint64_t alignment);

/* The same, for the caller to write with tb_rhi_buffer_write(). */
uint64_t tb_renderer_upload_reserve(tb_renderer *renderer, size_t size, uint64_t alignment);

/* Add a draw of a mesh to the frame. */
void tb_renderer_add_draw(tb_renderer *renderer, const tb_renderer_draw *draw);

/* A shader of the renderer's own, for the device's backend: found in the
 * shader library, else in the shader cache, else compiled where the renderer
 * may. `source` is its text, or NULL for the engine's own file at `path`
 * (tb_shader_engine_loader()), which the build compiles ahead of time when
 * shaders/Engine/Shaders.manifest lists it. */
tb_rhi_result tb_renderer_shader(tb_renderer *renderer, const char *path, const char *source,
                                 const char *entry, tb_rhi_stage stage, tb_rhi_shader *shader,
                                 tb_rhi_error *error);

/* The engine's shader at `path` for any device, from a cooked library of the
 * device's backend alone: what a switch's destination uses before it has a
 * renderer of its own. */
tb_rhi_result tb_renderer_library_shader(tb_rhi_device *device,
                                         const struct tb_shader_library *library, const char *path,
                                         const char *entry, tb_rhi_stage stage,
                                         tb_rhi_shader *shader, tb_rhi_error *error);

/* The materials' sampler, textures and pipelines (material.c). */
tb_rhi_result tb_renderer_create_mip_pipeline(tb_renderer *renderer, tb_rhi_error *error);
/* The same pipeline on a device that is not yet a renderer's, from the
 * cooked library of its backend; UNAVAILABLE where it cannot be made there. */
tb_rhi_result tb_renderer_create_library_mip_pipeline(tb_rhi_device *device,
                                                      const struct tb_shader_library *library,
                                                      tb_rhi_pipeline *pipeline,
                                                      tb_rhi_error *error);
/* Whether `anisotropy` is one of the setting's choices, each a power of two
 * up to 16: 1 is off. */
bool tb_renderer_anisotropy_offered(uint32_t anisotropy);
tb_rhi_result tb_renderer_materials_create(tb_renderer *renderer, uint32_t anisotropy,
                                           tb_rhi_error *error);
void tb_renderer_materials_destroy(tb_renderer *renderer);

/* Take the anisotropy asked for, and the bias of the frame's upscaling, at
 * the start of a frame. */
void tb_renderer_materials_begin_frame(tb_renderer *renderer);

/* A draw of a mesh with a material, as tb_renderer_draw_mesh_material()
 * adds it. */
tb_renderer_draw tb_renderer_material_draw(const tb_mesh *mesh, tb_mat4 transform,
                                           const tb_material *material);

/* A level of a texture's, four bytes a texel. */
typedef struct tb_texture_level
{
    const uint8_t *pixels;
    size_t pitch; /* bytes from a row to the next */
    uint32_t width;
    uint32_t height;
} tb_texture_level;

/* Make some rows of the level after one, each texel of the four under it, as the content
 * says to average them. */
void tb_texture_shrink_rows(const tb_texture_level *from, tb_texture_content content, uint8_t *next,
                            size_t next_pitch, uint32_t first, uint32_t count);

/* Textures of compressed blocks (texture_blocks.c). Whether one asked for is made of them:
 * the device samples them, and the texture's sides are of whole blocks. */
bool tb_texture_blocks_fit(const tb_renderer *renderer, const tb_texture_desc *desc);
tb_rhi_format tb_texture_blocks_format(tb_texture_content content);
/* The blocks of every level of every layer, one after another, for tb_free(). Never NULL. */
uint8_t *tb_texture_blocks_make(const tb_texture_desc *desc, uint32_t mips, uint32_t layers,
                                const uint8_t *pixels);
/* Copy them into a texture just made, as plain texels where it is of those, and leave it to
 * be sampled. */
tb_rhi_result tb_texture_blocks_upload(tb_rhi_device *device, tb_rhi_texture texture,
                                       tb_texture_content content, const uint8_t *blocks,
                                       tb_rhi_error *error);

/* What the G-buffer's draws of a frame are seen through. */
typedef struct tb_renderer_view
{
    tb_mat4 clip;          /* jittered, as the scene is drawn */
    tb_mat4 previous_clip; /* the last frame's, unjittered */
    tb_vec2 jitter;        /* what `clip` is moved by, in clip space a unit of w */
} tb_renderer_view;

/* Write a batch's constants for the G-buffer to the frame's uploads, of the material of any
 * draw of it or, for draws of a color, of a plain material of that color: their offset, or
 * UINT64_MAX when the uploads are full. `list` is where in the uploads the batch's part of
 * the camera's list is. */
uint64_t tb_renderer_material_upload(tb_renderer *renderer, const tb_renderer_draw *draw,
                                     const tb_renderer_view *view, uint64_t list);

/* The pipeline that draws a draw into the G-buffer: by its material's sides
 * and cutoff, and by whether its transform mirrors it. */
tb_rhi_pipeline tb_renderer_material_pipeline(const tb_renderer *renderer,
                                              const tb_renderer_draw *draw);

/* Whether a material, or NULL, cuts its surface out by a texture's alpha:
 * the texture's bindless index, its coordinates' scale and offset, and the
 * alpha below which there is nothing. */
bool tb_material_cutout(const tb_material *material, uint32_t *texture, tb_vec4 *uv, float *cutoff);

bool tb_material_is_cut_out(const tb_material *material);

/* Whether what is behind a material, or NULL, is seen through it: it is then
 * drawn by the transparent pass and by no other. */
bool tb_material_is_transparent(const tb_material *material);

/* Whether a material, or NULL, lets light through, and so reads the scene that
 * is behind it. */
bool tb_material_is_transmissive(const tb_material *material);

/* Whether a material, or NULL, is seen through and smooth enough to reflect the screen:
 * less rough than SEEN_ROUGHEST of Transparent.hlsl. */
#define TB_TRANSPARENT_ROUGHEST 0.35f
bool tb_material_is_glossy(const tb_material *material);

/* Whether a material, or NULL, is seen from behind too. */
bool tb_material_is_double_sided(const tb_material *material);

/* Whether a transform mirrors what it places, which turns its triangles over. */
bool tb_transform_mirrors(const tb_mat4 *transform);

/* The vertices the material shaders take, as a pipeline's. */
void tb_material_vertex_layout(tb_rhi_graphics_pipeline_desc *desc);

/* An instance of the scene rays are traced through, as the rays' shaders'
 * Instance: where its triangles are, and what its surface is. */
typedef struct tb_ray_record
{
    uint32_t vertices; /* bindless index */
    uint32_t vertex_offset;
    uint32_t indices;
    uint32_t flags; /* 1 when it is lit */
    uint32_t base_color;
    uint32_t metallic_roughness;
    uint32_t emissive;
    uint32_t sampler;
    tb_vec4 color;
    /* roughness, metallic, and the base map's longer side in texels, as WARP
     * loses the device when a ray's shader asks a texture its size */
    tb_vec4 surface;
    tb_vec4 uv;
    tb_vec4 emissive_factor; /* and the alpha cutoff */
} tb_ray_record;

/* A draw's record, all but where its triangles are. */
tb_ray_record tb_renderer_material_record(const tb_renderer *renderer,
                                          const tb_renderer_draw *draw);

/* A texture's bindless index, and whether it is a cube map. */
uint32_t tb_texture_bindless_index(const tb_texture *texture);
bool tb_texture_is_cube(const tb_texture *texture);

/* Whether a texture is of tb_texture_from_rhi(), whose caller may write it. */
bool tb_texture_is_borrowed(const tb_texture *texture);

/* The sky's pipeline (sky.c). */
tb_rhi_result tb_renderer_sky_create(tb_renderer *renderer, tb_rhi_error *error);

/* The frames before the noise of rough glass repeats. */
#define TB_TRANSPARENT_TURNS 64u

/* What every draw of the transparent pass shares, as its shader's
 * TransparentConstants lays them out. */
typedef struct tb_transparent_constants
{
    tb_mat4 world_to_clip; /* jittered, as the scene is drawn */
    uint32_t shadows;      /* bindless indices: the sun's map */
    uint32_t light_behind; /* the scene without what is seen through */
    uint32_t depth_behind;
    uint32_t frame;    /* turns the noise, where a temporal pass follows; else always 0 */
    uint32_t scene[4]; /* tb_ray_recording's, with that frame, where rays are traced; but the
                        * last is the steps to what of the screen is reflected, or 0 */
    tb_vec4 cone;
    uint32_t fog_gathered; /* the cells of the fog, where it has lamps */
    uint32_t unused[3];
} tb_transparent_constants;

/* The fog of a frame being recorded (fog.c). */
typedef struct tb_fog_recording
{
    tb_renderer *renderer;
    uint64_t lighting; /* the frame's lighting constants */
    tb_render_graph_texture depth;
    tb_render_graph_texture shadows; /* the sun's map and the lamps', where there are any */
    tb_render_graph_texture light_shadows;
    tb_render_graph_texture scene;
    tb_mat4 clip; /* the frame's, unjittered */
    tb_fog_grid grid;
    tb_render_graph_texture last; /* the light of the last frame's cells, where it is kept */
    tb_mat4 last_clip;
    tb_vec3 last_eye;
    tb_render_graph_texture cells;    /* the light of this frame's */
    tb_render_graph_texture gathered; /* from the eye to each; none where no lamps light it */
} tb_fog_recording;

/* Whether the frame has fog, and whether lamps and their shadows show in it. */
bool tb_renderer_has_fog(const tb_renderer *renderer);
bool tb_renderer_lights_fog(const tb_renderer *renderer);

/* The cells of a view of a size cut in so many slices, about as wide as high; none for 0
 * slices. */
tb_fog_grid tb_fog_grid_of(uint32_t slices, uint32_t width, uint32_t height);

/* Where in each cell a frame looks, from 0 to 1 each way. */
tb_vec3 tb_fog_within(uint32_t frame);

/* Write the fog to the frame's uploads: where, or UINT64_MAX when there is no room. */
uint64_t tb_renderer_fog_upload(tb_renderer *renderer);

/* Add the passes of the fog over a frame's lit scene, if it has any. */
void tb_renderer_fog_record(tb_renderer *renderer, tb_fog_recording *recording);

tb_rhi_result tb_renderer_fog_create(tb_renderer *renderer, tb_rhi_error *error);
void tb_renderer_fog_destroy(tb_renderer *renderer);

/* The device is another, or its textures' states are lost: what was kept is not. */
void tb_renderer_fog_forget(tb_renderer *renderer, bool textures_kept);

/* Write the frame's decals to its uploads, seen through a projection, whose product with
 * the view is `clip`. */
void tb_renderer_decals_upload(tb_renderer *renderer, tb_mat4 projection, tb_mat4 clip);

/* What the passes of the decals are of. */
typedef struct tb_decal_recording
{
    tb_renderer *renderer;
    tb_render_graph_texture gbuffer[TB_RENDERER_GBUFFER_MOTION];
    tb_render_graph_texture depth;
    tb_render_graph_texture guide; /* made by the passes */
    uint64_t lighting;             /* the lighting's constants in the frame's uploads */
} tb_decal_recording;

/* Add the passes that draw the frame's decals over its G-buffer; none when it has none. */
void tb_renderer_decals_record(tb_renderer *renderer, tb_decal_recording *recording);

tb_rhi_result tb_renderer_decals_create(tb_renderer *renderer, tb_rhi_error *error);
void tb_renderer_decals_destroy(tb_renderer *renderer);

/* Empty the frame's particles. */
void tb_renderer_particles_begin_frame(tb_renderer *renderer);

/* Whether something in the air is lit by lamps and their shadows, fog or particles: their
 * maps are then drawn even where rays trace the shadows of surfaces. */
bool tb_renderer_lights_air(const tb_renderer *renderer);

/* Write the frame's particles to its uploads, and find how far each group is. */
void tb_renderer_particles_upload(tb_renderer *renderer, const tb_renderer_view *view);

/* Draw a group in the transparent pass, whose constants say what it may read. */
void tb_renderer_particles_record(tb_renderer *renderer, tb_rhi_command_list *list, size_t index,
                                  uint64_t lighting, const tb_transparent_constants *shared);

tb_rhi_result tb_renderer_particles_create(tb_renderer *renderer, tb_rhi_error *error);
void tb_renderer_particles_destroy(tb_renderer *renderer);

/* What is seen through: the frame's blended draws and its particles, the farthest first. */
typedef struct tb_transparent_order
{
    uint32_t draw; /* its index in the frame's draws; past them, in its groups of particles */
    float away;    /* meters from the camera to its middle, straight ahead */
} tb_transparent_order;

/* Write the frame's blended draws in the order they are drawn in, by where the
 * middles of their bounds are, those as far away in the order they came: how
 * many. `order` has room for the renderer's `transparent_count` and its groups of particles. */
size_t tb_renderer_transparent_sort(const tb_renderer *renderer, tb_transparent_order *order);

tb_rhi_result tb_renderer_transparent_create(tb_renderer *renderer, tb_rhi_error *error);
/* The two pipelines that draw what is seen through with a shader: of the faces
 * turned toward the camera, then of those turned away. */
tb_rhi_result tb_renderer_transparent_pipelines(tb_renderer *renderer, const char *path,
                                                tb_rhi_pipeline pipelines[2], tb_rhi_error *error);
void tb_renderer_transparent_destroy(tb_renderer *renderer);
void tb_renderer_sky_destroy(tb_renderer *renderer);

/* Write the sky's constants for the frame's camera, seen through the
 * viewport: their offset in the frame's uploads, or UINT64_MAX when there
 * is no sky to draw or no room. */
uint64_t tb_renderer_sky_upload(tb_renderer *renderer);

/* Draw the sky behind what the scene pass drew so far. */
void tb_renderer_sky_record(tb_renderer *renderer, tb_rhi_command_list *list, uint64_t constants);

/* Pack a light as the lighting shader reads it (light.c). */
tb_packed_light tb_light_pack(const tb_light *light);

/* The light of a frame without lights: toward the sun of a procedural sky
 * with one, else from above and a little behind the camera. */
tb_light tb_renderer_default_light(const tb_renderer *renderer);

/* The lighting mode's pipelines (light.c). */
tb_rhi_result tb_renderer_lighting_create(tb_renderer *renderer, tb_rhi_error *error);
void tb_renderer_lighting_destroy(tb_renderer *renderer);

/* Whether two frames of so many pixels, of which some changed and whose channels
 * differ by so much in all, are one to a GPU's rounding (device_check.c). */
bool tb_device_frames_match(size_t pixels, size_t changed, uint64_t error);

/* The RHI's texture behind a texture. */
tb_rhi_texture tb_texture_rhi(const tb_texture *texture);

tb_rhi_result tb_renderer_sky_light_create(tb_renderer *renderer, tb_rhi_error *error);
void tb_renderer_sky_light_destroy(tb_renderer *renderer);

/* Filter the sky's cube map into `sky_light` where the sky is one and has changed, in
 * a submission of its own, before the frame that is lit by it is submitted
 * (sky_light.c). */
void tb_renderer_sky_light_prepare(tb_renderer *renderer);

/* The device lost its textures' contents, or, where the texture is not kept, was
 * replaced by another, which has none: filter the sky again. */
void tb_renderer_sky_light_forget(tb_renderer *renderer, bool texture_kept);

/* The ambient occlusion of a frame being recorded (occlusion.c). */
typedef struct tb_occlusion_recording
{
    tb_renderer *renderer;
    tb_mat4 projection;             /* the scene's, jittered */
    tb_render_graph_texture depth;  /* the G-buffer's */
    tb_render_graph_texture normal; /* the same */
    tb_render_graph_texture traced;
    tb_render_graph_texture output; /* what the lighting pass reads; no id for none */
} tb_occlusion_recording;

tb_rhi_result tb_renderer_occlusion_create(tb_renderer *renderer, tb_rhi_error *error);
void tb_renderer_occlusion_destroy(tb_renderer *renderer);

/* Whether the frame has ambient occlusion: the quality asks for it, and no rays
 * trace the light that bounces. Valid once the frame's rays are prepared. */
bool tb_renderer_occludes(const tb_renderer *renderer);

/* Add its passes, after the G-buffer's, to a recording of the projection, the depth
 * and the normals. */
void tb_renderer_occlusion_record(tb_renderer *renderer, tb_occlusion_recording *recording);

/* The reflections of what is on the screen, of a frame being recorded
 * (reflection.c). */
typedef struct tb_reflection_recording
{
    tb_renderer *renderer;
    tb_mat4 projection;                 /* the scene's, jittered */
    uint64_t lighting;                  /* the lighting pass's constants */
    tb_render_graph_texture base_color; /* the G-buffer's, as the next three */
    tb_render_graph_texture normal;
    tb_render_graph_texture surface;
    tb_render_graph_texture depth;
    tb_render_graph_texture occlusion; /* what the lighting pass read; no id for none */
    tb_render_graph_texture scene;     /* the lit scene, which is read and added to */
    tb_render_graph_texture found;
} tb_reflection_recording;

tb_rhi_result tb_renderer_reflection_create(tb_renderer *renderer, tb_rhi_error *error);
void tb_renderer_reflection_destroy(tb_renderer *renderer);

/* Whether the frame has them: the quality asks for them, and no rays trace
 * reflections. Valid once the frame's rays are prepared. */
bool tb_renderer_reflects_screen(const tb_renderer *renderer);
/* The same of what is seen through, whose shader follows its own. */
bool tb_renderer_seen_through_reflects(const tb_renderer *renderer);

/* Add their passes, after the lighting pass, to a recording of all but what they
 * find. */
void tb_renderer_reflection_record(tb_renderer *renderer, tb_reflection_recording *recording);

/* What the lighting pass reads, by bindless index. */
typedef struct tb_renderer_gbuffer_indices
{
    uint32_t base_color;
    uint32_t normal;
    uint32_t surface;
    uint32_t depth;
    uint32_t emissive;
    uint32_t shadows; /* the sun's shadow map, where the constants say there is one */
    /* What rays found, where the constants say they were traced. */
    uint32_t traced[TB_RAY_EFFECT_COUNT];
    uint32_t occlusion; /* the ambient occlusion, likewise */
} tb_renderer_gbuffer_indices;

/* Write the lighting pass's constants, and the frame's lights (at most the
 * quality's, the directional first, then the nearest), to its uploads, for
 * the frame's camera seen through `clip`: their offset, or UINT64_MAX when
 * there is no room. */
uint64_t tb_renderer_lighting_upload(tb_renderer *renderer, tb_mat4 clip,
                                     const tb_shadow_recording *shadows,
                                     const tb_light_shadow_recording *light_shadows);

/* Whether more lights cast shadows in the frame than have a channel each of the
 * traced ones. */
bool tb_renderer_shares_shadows(const tb_renderer *renderer);

/* Light the G-buffer into the scene's color, inside the lighting pass, by
 * the shader that reads a shadow map where the frame has one. */
void tb_renderer_lighting_record(tb_renderer *renderer, tb_rhi_command_list *list,
                                 uint64_t constants, const tb_renderer_gbuffer_indices *gbuffer,
                                 bool shadowed);

/* Tone map the scene's color, by its bindless index, into the scene's
 * rectangle of the output, inside the tonemap pass, filtered bilinearly
 * when its size is not the rectangle's, exposed by the stops in a texture too, by its
 * bindless index, or NULL for none. */
void tb_renderer_tonemap_record(tb_renderer *renderer, tb_rhi_command_list *list, uint32_t scene,
                                const uint32_t *stops, const uint32_t *bloom);

/* What the scene's color is multiplied by before the tone map's curve: the caller's
 * stops, without those an automatic exposure finds. */
float tb_renderer_exposure_scale(const tb_renderer *renderer);

/* The automatic exposure of a frame being recorded (exposure.c). */
typedef struct tb_exposure_recording
{
    tb_renderer *renderer;
    tb_render_graph_texture scene;  /* what the output transform reads */
    tb_render_graph_texture meter;  /* its light over a grid, in stops */
    tb_render_graph_texture last;   /* the last frame's exposure, in stops */
    tb_render_graph_texture output; /* this frame's; no id where it is not automatic */
    bool follows;                   /* there is a last frame's */
    float to_bright;                /* the share of the way to go */
    float to_dark;
} tb_exposure_recording;

/* The share of the way to a new exposure that is gone in a time, at a speed a second,
 * so that frames of any length come to the same; all of it at a speed of 0. */
float tb_exposure_share(float speed, double seconds);

tb_rhi_result tb_renderer_exposure_create(tb_renderer *renderer, tb_rhi_error *error);
void tb_renderer_exposure_destroy(tb_renderer *renderer);

/* Add the passes that find the exposure, where it is automatic, to a recording of the
 * scene alone. */
void tb_renderer_exposure_record(tb_renderer *renderer, tb_exposure_recording *recording);

/* The device lost its textures' contents, or, where they are not kept, was replaced
 * by another, which has none: find the exposure from nothing. */
void tb_renderer_exposure_forget(tb_renderer *renderer, bool textures_kept);

/* What of the picture the output transform does, as the end of its constants lays it out:
 * numbers a shader can use as they are. */
typedef struct tb_picture_grade
{
    float vignette;
    float grain;  /* the share of the most there is, the quality's part taken */
    float fringe; /* the same, of the chromatic aberration */
    tb_vec3 balance;
    float contrast; /* the power of a color over middle gray */
    tb_vec3 shadows;
    float saturation; /* 0 for gray, 1 as it was lit */
    tb_vec3 highlights;
    float unused;
    uint32_t frame;
    uint32_t grain_side; /* pixels a side of a grain */
    uint32_t graded;     /* 1 where any of the colors change */
} tb_picture_grade;

/* A picture as the output transform takes it, for a frame of a number and a height. */
tb_picture_grade tb_picture_grade_of(const tb_picture *picture, const tb_renderer_quality *quality,
                                     uint32_t height, uint32_t frame);

/* The most levels of bloom: enough to spread light across a 4K picture. */
#define TB_BLOOM_LEVELS 8u

typedef struct tb_bloom_size
{
    uint32_t width;
    uint32_t height;
} tb_bloom_size;

/* The sizes of the levels of bloom for a scene shown at a size, the finest first:
 * how many there are, up to #TB_BLOOM_LEVELS, none for one too small to need any. */
uint32_t tb_bloom_levels(uint32_t width, uint32_t height, tb_bloom_size *sizes);

struct tb_bloom_recording;

/* A pass of bloom: the level it draws. */
typedef struct tb_bloom_step
{
    struct tb_bloom_recording *recording;
    uint32_t level;
} tb_bloom_step;

/* The bloom of a frame being recorded (bloom.c). */
typedef struct tb_bloom_recording
{
    tb_renderer *renderer;
    tb_render_graph_texture scene; /* what the output transform reads */
    tb_render_graph_texture levels[TB_BLOOM_LEVELS];
    tb_bloom_size sizes[TB_BLOOM_LEVELS];
    tb_bloom_step down[TB_BLOOM_LEVELS];
    tb_bloom_step up[TB_BLOOM_LEVELS];
    tb_render_graph_texture output; /* the spread light; no id for none */
} tb_bloom_recording;

/* Whether the picture asks for bloom and the quality lets it. */
bool tb_renderer_blooms(const tb_renderer *renderer);

/* Add the passes that spread the light of a recording of the scene alone, where the
 * frame has bloom. */
void tb_renderer_bloom_record(tb_renderer *renderer, tb_bloom_recording *recording);

tb_rhi_result tb_renderer_bloom_create(tb_renderer *renderer, tb_rhi_error *error);
void tb_renderer_bloom_destroy(tb_renderer *renderer);

/* The passes that find how far anything about each part of a picture is spread by a blur
 * (reach_tiles.c). */
typedef struct tb_reach_recording
{
    tb_renderer *renderer;
    tb_render_graph_texture input; /* how far each pixel is spread, in its red and green */
    uint32_t width;                /* the input's */
    uint32_t height;
    uint32_t tile;                  /* pixels a side, and the farthest that one is spread */
    tb_render_graph_texture across; /* the farthest of each row of a tile */
    tb_render_graph_texture tiles;
} tb_reach_recording;

/* How many tiles so many pixels take. */
uint32_t tb_reach_tiles_along(uint32_t pixels, uint32_t tile);

/* Add the passes for a recording of an input, its size and a tile alone. Returns the
 * texture, a pixel a tile, of the farthest reach of a tile and of those about it. */
tb_render_graph_texture tb_renderer_reach_record(tb_renderer *renderer,
                                                 tb_reach_recording *recording);

tb_rhi_result tb_renderer_reach_create(tb_renderer *renderer, tb_rhi_error *error);
void tb_renderer_reach_destroy(tb_renderer *renderer);

/* What the passes of a picture's effects share, each a triangle over a target. */
/* Add a pass that reads textures and draws a new one, which is returned. */
tb_render_graph_texture tb_renderer_picture_pass(tb_renderer *renderer, void *context,
                                                 tb_render_graph_execute_function *execute,
                                                 const char *name, const tb_rhi_texture_desc *desc,
                                                 const tb_render_graph_texture *inputs,
                                                 uint32_t count);
/* Draw one, by its pipeline and constants. */
void tb_renderer_picture_draw(const tb_render_graph_pass_context *pass, tb_rhi_pipeline pipeline,
                              const void *constants, uint32_t size);
/* The index by which its shader finds a texture of the frame's. */
uint32_t tb_renderer_picture_index(const tb_renderer *renderer,
                                   const tb_render_graph_pass_context *pass,
                                   tb_render_graph_texture texture);
tb_rhi_result tb_renderer_picture_pipeline(tb_renderer *renderer, const char *path,
                                           const char *name, tb_rhi_format format,
                                           tb_rhi_pipeline *pipeline, tb_rhi_error *error);

/* How many pixels of a picture so high a lens spreads what is infinitely far each way, were
 * what is a meter away sharp: its opening is in millimeters, and `projection` is the height
 * of the camera's projection. What is d meters away is spread by it times 1 / the meters
 * that are sharp - 1 / d. */
float tb_lens_spread(float aperture, float projection, float height);

/* The depth of field of a frame being recorded (lens_blur.c). */
typedef struct tb_lens_recording
{
    tb_renderer *renderer;
    tb_mat4 projection;
    tb_render_graph_texture scene; /* at the output's size */
    tb_render_graph_texture depth;
    uint32_t width; /* of the half */
    uint32_t height;
    tb_render_graph_texture half;
    tb_reach_recording reach;
    tb_render_graph_texture around; /* the farthest reach about each tile */
    tb_render_graph_texture blurred;
    tb_render_graph_texture filled;
    tb_render_graph_texture output; /* no id for none */
} tb_lens_recording;

/* Add the passes that blur what is out of focus in a recording of the scene, its depth and
 * the camera's projection alone, where the picture and the quality ask for it. */
void tb_renderer_lens_record(tb_renderer *renderer, tb_lens_recording *recording);

tb_rhi_result tb_renderer_lens_create(tb_renderer *renderer, tb_rhi_error *error);
void tb_renderer_lens_destroy(tb_renderer *renderer);

/* The seconds that passed in the scene from a frame at `before` to one at `now`, by
 * tb_platform_clock_nanoseconds(): what a caller said they are, or else what was measured. */
double tb_renderer_frame_seconds(const tb_renderer *renderer, uint64_t before, uint64_t now);

/* How many frames a shutter open for some seconds spans, a frame taking `seconds`: at most
 * a few, and none where a frame took no time. */
float tb_motion_blur_frames(float shutter, double seconds);

/* The side, in pixels, of a tile of a scene drawn so many pixels high, which is also the
 * farthest that a pixel is spread each way. */
uint32_t tb_motion_blur_tile(uint32_t height);

/* The motion blur of a frame being recorded (motion_blur.c). */
typedef struct tb_motion_blur_recording
{
    tb_renderer *renderer;
    tb_vec2 jitter;
    tb_render_graph_texture scene; /* at the output's size */
    tb_render_graph_texture depth;
    tb_render_graph_texture motion;
    tb_mat4 projection;
    tb_mat4 to_previous;            /* this frame's unjittered clip to the last's */
    float frames;                   /* that the shutter is open for */
    tb_reach_recording reach;       /* of how far each pixel is spread, with how far away it is */
    tb_render_graph_texture around; /* the farthest reach about each tile */
    tb_render_graph_texture output; /* no id for none */
} tb_motion_blur_recording;

/* Add the passes that blur what moves in a recording of the scene, its depth and its motion
 * alone, where the picture and the quality ask for it. `clip` is the frame's, unjittered. */
void tb_renderer_motion_blur_record(tb_renderer *renderer, tb_mat4 clip,
                                    tb_motion_blur_recording *recording);

tb_rhi_result tb_renderer_motion_blur_create(tb_renderer *renderer, tb_rhi_error *error);
void tb_renderer_motion_blur_destroy(tb_renderer *renderer);

/* The i-th point of Halton's sequence of a base: the radical inverse of i,
 * from 0 to below 1 (temporal.c). */
float tb_halton(uint32_t index, uint32_t base);

/* A frame's sub-pixel jitter in a cycle of `samples`, from -0.5 to 0.5 of a pixel each way, x
 * right and y down: Halton's sequence of bases 2 and 3 from its second
 * point, eight points a cycle. */
tb_vec2 tb_temporal_jitter(uint32_t frame, uint32_t samples);

/* A projection moved by a jitter in pixels of a view of a size. */
tb_mat4 tb_temporal_jittered(tb_mat4 projection, tb_vec2 jitter, uint32_t width, uint32_t height);

/* The scene's size at a render scale of an output's: rounded, at least 1,
 * and at most `largest`. */
void tb_render_size_of(uint32_t width, uint32_t height, float scale, uint32_t largest,
                       uint32_t *render_width, uint32_t *render_height);

/* The capabilities of a device, as a profile asks (quality.c). */
tb_renderer_capabilities tb_renderer_capabilities_for(const tb_rhi_device_info *info,
                                                      tb_renderer_profile profile);

/* A quality within capabilities. */
tb_renderer_quality tb_renderer_quality_within(const tb_renderer_quality *asked,
                                               const tb_renderer_capabilities *capabilities);

/* Take the quality asked for and the scene's rectangle's size at the start
 * of a frame: the render size, and whether the history still holds. */
void tb_renderer_quality_begin_frame(tb_renderer *renderer);

/* The viewport of the swap chain's size, as the policy gives it, and the
 * scene's rectangle of its output. Without bindless resources, the
 * viewport render mode is drawn as the canvas mode: the viewport has no
 * target. */
void tb_renderer_update_viewport(tb_renderer *renderer);

/* The frame's camera's projection, unjittered, through the viewport: at
 * its aspect, the field of view given at the design's. Everything that
 * projects the scene (the scene itself, the sky, labels, temporal
 * anti-aliasing) projects through this one, so that none disagrees. */
tb_mat4 tb_renderer_projection(const tb_renderer *renderer);

/* The aspect of the rectangle the camera's picture is placed in, in pixels;
 * 0 when it is the whole viewport. */
float tb_renderer_camera_aspect(const tb_renderer *renderer);

/* Draw only into the scene's rectangle of its output, in a pass that draws
 * the 3D scene into it. */
void tb_renderer_cmd_viewport(const tb_renderer *renderer, tb_rhi_command_list *list);

/* The temporal pass's pipeline and sampler (temporal.c). */
tb_rhi_result tb_renderer_temporal_create(tb_renderer *renderer, tb_rhi_error *error);
void tb_renderer_temporal_destroy(tb_renderer *renderer);

/* A frame's temporal anti-aliasing, as it is recorded. */
/* Diffuse albedo, specular albedo, normal and roughness, and the distance of
 * what is reflected. */
#define TB_UPSCALER_GUIDES 4u

typedef struct tb_temporal_recording
{
    tb_renderer *renderer;
    uint64_t constants;            /* in the frame's uploads; UINT64_MAX for none */
    tb_render_graph_texture scene; /* what it reads */
    tb_render_graph_texture depth;
    tb_render_graph_texture motion;
    tb_render_graph_texture history; /* the last frame's */
    tb_render_graph_texture history_surface;
    tb_render_graph_texture output; /* what it writes, the next frame's history */
    tb_render_graph_texture output_surface;
    /* What an upscaler takes besides. */
    tb_render_graph_texture full_motion; /* of every pixel, the sky's too */
    tb_vec2 jitter;
    tb_mat4 clip_to_previous; /* the identity when the frame does not follow */
    bool follows;             /* from the last */
    /* What one that denoises takes, beside them. */
    uint64_t lighting; /* the lighting pass's constants */
    tb_render_graph_texture base_color;
    tb_render_graph_texture normal;
    tb_render_graph_texture surface;
    tb_render_graph_texture reflections;  /* as traced; none where they are not */
    tb_render_graph_texture seen_through; /* the surfaces of the transparent pass; none without */
    tb_render_graph_texture guides[TB_UPSCALER_GUIDES];
} tb_temporal_recording;

/* Write the temporal pass's constants for a frame whose jitter and
 * unjittered clip are these, and keep them in `recording`, whose constants
 * are their offset in the frame's uploads, or UINT64_MAX. */
void tb_renderer_temporal_upload(tb_renderer *renderer, tb_vec2 jitter, tb_mat4 clip,
                                 tb_temporal_recording *recording);

/* Add the temporal pass, which reads `recording->scene`, `->depth` and
 * `->motion`, to the frame's graph: `recording->output` is what it writes, at the
 * output's size. `recording` lives until the graph is executed. */
void tb_renderer_temporal_record(tb_renderer *renderer, tb_temporal_recording *recording);

/* After the frame's graph is executed: the history written is the next
 * frame's to read. */
void tb_renderer_temporal_end_frame(tb_renderer *renderer, tb_mat4 clip);

/* The upscalers a renderer is given (upscaler.c). */
tb_rhi_result tb_renderer_upscaler_create(tb_renderer *renderer, tb_rhi_error *error);
void tb_renderer_upscaler_destroy(tb_renderer *renderer);

/* Destroy the upscaler started, if any, with the GPU idle and before its
 * device goes: a frame that asks for it starts it again. */
void tb_renderer_upscaler_stop(tb_renderer *renderer);

/* Whether an upscaler draws the frame that begins, whose quality and scene
 * rectangle are set: the render size is then the one it asks for. */
bool tb_renderer_upscaler_begin_frame(tb_renderer *renderer);

/* The jitter's positions a cycle, and what is added to the level of a
 * material's textures, for how the frame is upscaled. */
uint32_t tb_renderer_jitter_samples(const tb_renderer *renderer);
float tb_renderer_mip_bias(const tb_renderer *renderer);

/* Add the pass that writes `recording->full_motion` from its depth, motion and
 * constants. */
void tb_renderer_full_motion_record(tb_renderer *renderer, tb_temporal_recording *recording);

/* Add the upscaler's passes in the temporal pass's place, as
 * tb_renderer_temporal_record() does. */
void tb_renderer_upscaler_record(tb_renderer *renderer, tb_temporal_recording *recording);

/* After the frame's graph is executed: stop an upscaler that failed in it. */
void tb_renderer_upscaler_end_frame(tb_renderer *renderer);

/* Stop the latency reducer started, if any, with the GPU idle and before its
 * device goes (latency.c): the next frame starts one again. */
void tb_renderer_latency_stop(tb_renderer *renderer);

/* Tell the reducer that runs, if any, of a place the frame came to. */
void tb_renderer_latency_mark(tb_renderer *renderer, tb_latency_marker marker);

/* Wait for the frame that last used `slot`, and note how far the GPU has come:
 * what tb_rhi_wait() returns. */
tb_rhi_result tb_renderer_latency_follow_gpu(tb_renderer *renderer, uint32_t slot);

/* The frame's drawing begins: so does the frame, where
 * tb_renderer_wait_for_input() did not begin it. */
void tb_renderer_latency_begin_frame(tb_renderer *renderer);

/* Just before the frame's work is submitted, and just after, as
 * `submission`. */
void tb_renderer_latency_submitting(tb_renderer *renderer);
void tb_renderer_latency_submitted(tb_renderer *renderer, uint64_t submission);

/* Turn the last frame's draws of objects over, at the start of a frame
 * (motion.c). */
void tb_renderer_motion_begin_frame(tb_renderer *renderer);

/* Fill in where a draw's object was in the last frame, and keep where it is
 * for the next. */
void tb_renderer_motion_follow(tb_renderer *renderer, tb_renderer_draw *draw);

/* Forget every object and the last frame's view: what is on the GPU was
 * made again. */
void tb_renderer_motion_forget(tb_renderer *renderer);
void tb_renderer_motion_destroy(tb_renderer *renderer);

/* The skinning pipeline (skinning.c), or, where it cannot be made, why the
 * CPU skins instead; logged. A GPU that cannot skin is a capability
 * missing, so this returns TB_RHI_OK. */
tb_rhi_result tb_renderer_skinning_create(tb_renderer *renderer, tb_rhi_error *error);
void tb_renderer_skinning_destroy(tb_renderer *renderer);

/* Turn the last frame's skinned vertices over, after the frame's motion is
 * begun. */
void tb_renderer_skinning_begin_frame(tb_renderer *renderer);

/* Copy what the CPU skinned to the frame's uploads: `offset` receives where
 * this frame's begins, and `previous` the last frame's, each UINT64_MAX for
 * none or no room. */
void tb_renderer_skinning_upload(tb_renderer *renderer, uint64_t *offset, uint64_t *previous);

/* Add the pass that skins the frame's skinned draws, before the scene
 * pass, which reads `recording->vertices`. `recording` lives until the
 * graph is executed. */
void tb_renderer_skinning_record(tb_renderer *renderer, tb_skinning_recording *recording);

/* This frame's skinned vertices on the GPU, large enough for its draws. */
tb_rhi_buffer tb_renderer_skinning_buffer(tb_renderer *renderer);

/* Whether rays can be traced, their pipelines made the first time it is
 * asked (rays.c). When they cannot, the capabilities say why from then on. */
bool tb_renderer_rays_ready(tb_renderer *renderer);

/* Destroy what rays keep on the device, before it goes or is recovered: a
 * frame that asks for rays makes it again. */
void tb_renderer_rays_forget(tb_renderer *renderer);
void tb_renderer_rays_destroy(tb_renderer *renderer);

/* A place for a mesh's acceleration structure, and its end. */
size_t tb_renderer_rays_add_mesh(tb_renderer *renderer);
void tb_renderer_rays_remove_mesh(tb_renderer *renderer, size_t slot);

/* Gather the scene that the frame's rays are traced through, before its
 * lights are uploaded, given its jitter and where its vertices skinned on
 * the CPU are in the uploads. Afterwards, tb_rays::effects are the effects
 * traced: none when none is asked for, or the uploads have no room. */
void tb_renderer_rays_prepare(tb_renderer *renderer, tb_vec2 jitter, uint64_t cpu_skinned,
                              tb_ray_recording *recording);

/* Add the passes that build the scene, trace the effects and denoise them,
 * given `recording`'s lighting, skinned vertices and G-buffer: each signal's
 * `output` is what the lighting pass reads. `recording` lives until the
 * graph is executed. */
void tb_renderer_rays_record(tb_renderer *renderer, tb_ray_recording *recording);

/* The lit scene for what lets light through to show: `scene` itself, or, where
 * an upscaler denoises only after that is drawn, a texture of it gathered over
 * the frames before, by a pass this adds. After tb_renderer_rays_record(). */
tb_render_graph_texture tb_renderer_rays_settle(tb_renderer *renderer, tb_ray_recording *recording,
                                                tb_render_graph_texture scene);
void tb_renderer_rays_end_frame(tb_renderer *renderer);

/* The canvas's samplers, image and pipeline (canvas.c). */
tb_rhi_result tb_renderer_canvas_create(tb_renderer *renderer, uint32_t glyph_atlas_size,
                                        tb_rhi_error *error);
void tb_renderer_canvas_destroy(tb_renderer *renderer);

/* The glyph atlas and its texture (canvas_text.c), made with the canvas. */
tb_rhi_result tb_renderer_text_create(tb_renderer *renderer, uint32_t side, tb_rhi_error *error);
void tb_renderer_text_destroy(tb_renderer *renderer);

/* Forget the last frame's glyphs and labels. */
void tb_renderer_text_begin_frame(tb_renderer *renderer);

/* Before the frame's 2D is recorded, while it may still be drawn to: draw
 * the labels, find again the glyphs that the atlas cleared, and copy what
 * changed in the atlas to its texture. */
void tb_renderer_text_end_frame(tb_renderer *renderer);

/* How far the canvas covers a pixel. */
#define TB_CANVAS_OPACITY_FORMAT TB_RHI_FORMAT_R8_UNORM

/* Upload the frame's quads, in order, each target's together. */
void tb_renderer_canvas_upload(tb_renderer *renderer, tb_canvas_recording *recording);

/* Add the pass that draws how far a target's quads cover each pixel of
 * `opacity`, a texture of one channel, `width` by `height`, over what covers it
 * already. */
void tb_renderer_canvas_record_opacity(tb_renderer *renderer, tb_canvas_recording *recording,
                                       tb_canvas_target target, tb_render_graph_texture opacity,
                                       uint32_t width, uint32_t height);

/* Add the pass that draws the quads of a target over `image`, of `width`
 * by `height` pixels, when it has any. `recording` lives until the graph is
 * executed. */
void tb_renderer_canvas_record(tb_renderer *renderer, tb_canvas_recording *recording,
                               tb_canvas_target target, tb_render_graph_texture image,
                               uint32_t width, uint32_t height);

/* The viewport render mode's upscale (upscale.c): its pipeline, made with
 * the raster lighting mode's. */
tb_rhi_result tb_renderer_upscale_create(tb_renderer *renderer, tb_rhi_error *error);
void tb_renderer_upscale_destroy(tb_renderer *renderer);

/* The upscale of a frame being recorded. */
typedef struct tb_upscale_recording
{
    tb_renderer *renderer;
    tb_rhi_pipeline pipeline;       /* for the format drawn to */
    tb_render_graph_texture target; /* what it reads */
} tb_upscale_recording;

/* Add the pass that clears `image` to the bar color and upscales the
 * viewport's target, `target`, into its rectangle of it: nearest-neighbour
 * at whole pixels a unit, linear otherwise. `recording` lives until the
 * graph is executed. */
void tb_renderer_upscale_record(tb_renderer *renderer, tb_upscale_recording *recording,
                                tb_render_graph_texture target, tb_render_graph_texture image);
/* The same for how far something covers each pixel of a target, in one channel:
 * nothing covers the bars. */
void tb_renderer_upscale_record_opacity(tb_renderer *renderer, tb_upscale_recording *recording,
                                        tb_render_graph_texture target,
                                        tb_render_graph_texture opacity);

/* Add the pass that copies `source` to `image`, both of the swap chain's size
 * and format. `recording` lives until the graph is executed. */
void tb_renderer_copy_record(tb_renderer *renderer, tb_upscale_recording *recording,
                             tb_render_graph_texture source, tb_render_graph_texture image);

/* A frame's passes that limit flashing (flashing.c). */
typedef struct tb_flashing_recording
{
    tb_renderer *renderer;
    tb_render_graph_texture drawn;
    tb_render_graph_texture last;       /* the last frame, as it was shown */
    tb_render_graph_texture last_cells; /* what its cells had left */
    tb_render_graph_texture shown;
    tb_render_graph_texture cells;
    tb_render_graph_texture shares; /* how much of the way to `drawn` each cell goes */
    bool follows;
    float seconds;
} tb_flashing_recording;

/* The last pass of a frame, which writes what was drawn as it is shown. */
typedef struct tb_finish_recording
{
    tb_renderer *renderer;
    tb_render_graph_texture source;
    bool changed; /* the source has the player's brightness and colors already */
} tb_finish_recording;

/* The pipelines and the format that draw into what the frame shows. */
const tb_output_pipelines *tb_renderer_output(const tb_renderer *renderer);
tb_rhi_format tb_renderer_output_format(const tb_renderer *renderer);
tb_rhi_result tb_renderer_output_pipelines(tb_renderer *renderer, tb_rhi_format format,
                                           tb_output_pipelines *pipelines, tb_rhi_error *error);
void tb_renderer_output_pipelines_destroy(tb_renderer *renderer, tb_output_pipelines *pipelines);

/* The pipelines every frame draws with. */
tb_rhi_result tb_renderer_pipelines(tb_renderer *renderer, tb_rhi_error *error);

/* The window's swap chain, at its size now. */
tb_rhi_result tb_renderer_open_chain(tb_renderer *renderer, tb_rhi_error *error);

/* `result`, with why written to `error`, which may be NULL. */
tb_rhi_result tb_renderer_fail(tb_rhi_error *error, tb_rhi_result result, const char *format, ...);

/* Each of them, made by the source that draws with it. */
tb_rhi_result tb_renderer_tonemap_pipeline(tb_renderer *renderer, tb_rhi_format format,
                                           tb_rhi_pipeline *pipeline, tb_rhi_error *error);
tb_rhi_result tb_renderer_canvas_pipeline(tb_renderer *renderer, tb_rhi_format format,
                                          tb_rhi_pipeline *pipeline, tb_rhi_error *error);
tb_rhi_result tb_renderer_upscale_pipeline(tb_renderer *renderer, tb_rhi_format format,
                                           tb_rhi_pipeline *pipeline, tb_rhi_error *error);

/* Before a frame looks at its window: turn high dynamic range on or off as it is
 * asked for and the display's mode has it. Either lets the swap chain go, for the
 * frame to make again. False where the device is lost. */
bool tb_renderer_hdr_prepare(tb_renderer *renderer);
/* It cannot be shown: off until it is asked for anew. */
void tb_renderer_hdr_refuse(tb_renderer *renderer, const char *why);
/* Off, its pipelines gone, with the GPU idle and the device alive: a frame that
 * may show it turns it on again. */
void tb_renderer_hdr_stop(tb_renderer *renderer);
/* Add the pass that writes a recording's source, drawn in TB_RENDERER_HDR_FORMAT, as HDR10. */
void tb_renderer_hdr_record(tb_finish_recording *recording, tb_render_graph_texture output);
/* The power of what is shown that is the player's brightness: 1 as the game was made. */
float tb_renderer_brightness_power(const tb_renderer *renderer);
/* What a last pass multiplies the colors by, in linear light: a row for each of red, green
 * and blue. The first row's last is 1 where there is a correction, and 0 where the colors
 * are to be left alone. */
typedef struct tb_color_correction
{
    float rows[3][4];
} tb_color_correction;
/* Whether the player's color vision asks for one. */
bool tb_renderer_corrects_colors(const tb_renderer *renderer);
/* The correction for a color vision, from none of it at a strength of 0 to all at 1. */
void tb_color_vision_correction(tb_color_vision vision, float strength,
                                tb_color_correction *correction);
/* Whether a frame in standard range has a last pass for the player's brightness or color
 * vision, whose pipeline is made the first time. */
bool tb_renderer_brightens(tb_renderer *renderer);
/* Its pipeline gone, with the GPU idle and the device alive. */
void tb_renderer_brightness_stop(tb_renderer *renderer);
/* Add the pass that writes a recording's source, brightened and corrected, into `output`, both
 * of the swap chain's format. */
void tb_renderer_brightness_record(tb_finish_recording *recording, tb_render_graph_texture output);
/* Whether this frame's flashing is limited, asked once a frame: the pipelines and textures are
 * made here, and what was shown is let go where it is not. */
bool tb_renderer_limits_flashing(tb_renderer *renderer);
/* They go, with the device alive. */
void tb_renderer_flashing_stop(tb_renderer *renderer);
/* What was shown is lost with the device's memory: the next frame follows none. */
void tb_renderer_flashing_forget(tb_renderer *renderer);
/* Add the passes that make of `drawn` what may be shown of it, which they give, with the
 * player's brightness and colors, for the pass that ends the frame. */
tb_render_graph_texture tb_renderer_flashing_record(tb_renderer *renderer,
                                                    tb_flashing_recording *recording,
                                                    tb_render_graph_texture drawn);
/* Add whichever pass ends the frame: HDR10's, or the brightness's. `source` is as drawn, or
 * `changed` by the passes that limit flashing. */
void tb_renderer_finish_record(tb_renderer *renderer, tb_finish_recording *recording,
                               tb_render_graph_texture source, bool changed,
                               tb_render_graph_texture output);
/* HDR10's pixels as BGRA in sRGB, in place, whose white is `white` nits: what is
 * brighter is white. */
void tb_hdr_to_standard(uint8_t *pixels, size_t count, float white);

/* A frame's part in generating the ones before it, as it is recorded. */
typedef struct tb_generation_recording
{
    tb_renderer *renderer;
    tb_render_graph_texture scene;   /* what is shown, without the canvas */
    tb_render_graph_texture opacity; /* the canvas's */
    tb_upscale_recording copy;       /* of the scene to what is shown */
    /* In the viewport render mode, the target with the scene alone, and how far
     * the design's canvas covers it, each drawn as the target itself is. */
    tb_upscale_recording scene_upscale;
    tb_upscale_recording opacity_upscale;
    tb_render_graph_texture target_opacity;
    tb_finish_recording finish; /* of the scene, as the swap chain has it */
    const tb_temporal_recording *temporal;
} tb_generation_recording;

/* Before a frame looks at its window: start a generator that is asked for, or
 * stop one that is not or that failed. Either lets the swap chain go, for the
 * frame to make again. */
void tb_renderer_generation_prepare(tb_renderer *renderer);

/* The swap chain could not be made: with a generator before it, the next frame
 * goes without. */
void tb_renderer_generation_chain_failed(tb_renderer *renderer, const char *why);

/* Stop the generator started, if any, with the GPU idle, the swap chain gone
 * and the device alive: a frame that asks for one starts it again. */
void tb_renderer_generation_stop(tb_renderer *renderer);

/* The window's size is about to change, or nothing of it is shown: rest. */
void tb_renderer_generation_unsteady(tb_renderer *renderer);

/* As a frame is ended: whether frames are generated before it. */
bool tb_renderer_generation_begin(tb_renderer *renderer);

/* In a frame that generates: the texture its scene is drawn into in the
 * image's place; then the image made of it, and the canvas's opacity; and,
 * after the canvas, the generator's pass, the frame's last. `recording` lives
 * until the graph is executed. */
tb_render_graph_texture tb_renderer_generation_scene(tb_renderer *renderer,
                                                     tb_generation_recording *recording);
void tb_renderer_generation_target(tb_renderer *renderer, tb_generation_recording *recording,
                                   tb_render_graph_texture target);
void tb_renderer_generation_interface(tb_renderer *renderer, tb_generation_recording *recording,
                                      tb_canvas_recording *canvas, tb_render_graph_texture image);
void tb_renderer_generation_record(tb_renderer *renderer, tb_generation_recording *recording,
                                   tb_temporal_recording *temporal);

/* A frame was presented. */
void tb_renderer_generation_presented(tb_renderer *renderer);

/* Whether the upscale reads its target nearest-neighbour: in the integer
 * scale mode, at whole pixels a unit both ways, which a policy's scale that
 * is not whole can undo. Linear otherwise. */
bool tb_upscale_is_nearest(const tb_viewport_policy *policy, const tb_viewport *viewport);

/* Why a renderer that has neither a shader library nor a shader compiler
 * cannot be made, for the caller's error: the library's file, as it was
 * looked for, and how a program gets it, before the compiler's own reason,
 * which is the part an error's capacity may cut. `has_files` is whether the
 * renderer was given shader files to look in at all. Returns the length of
 * the whole message, as tb_fmt_buffer() does. */
size_t tb_renderer_describe_missing_shaders(char *message, size_t capacity, const char *library,
                                            bool has_files, const char *compiler);

#endif
