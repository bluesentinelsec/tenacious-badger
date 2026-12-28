/* Ray tracing in the renderer (rays.c): the scene's acceleration structures,
 * kept from frame to frame, and the hybrid lighting mode's effects traced
 * through them. */
#ifndef TB_RENDER_RAYS_H
#define TB_RENDER_RAYS_H

#include "badger/math.h"
#include "badger/render_graph.h"
#include "badger/rhi_rays.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* What rays give the lighting pass, a bit for each; the lighting shader's
 * flags are the same, moved up by one. */
typedef enum tb_ray_effect
{
    TB_RAY_SHADOWS,
    TB_RAY_REFLECTIONS,
    TB_RAY_BOUNCE,
    TB_RAY_LIGHTS, /* the shadows of the lights past those with a channel each */
    TB_RAY_EFFECT_COUNT
} tb_ray_effect;

/* The lights whose shadows are each traced by a ray of their own, one a channel
 * of a texture. Those past them share one ray and are marked with the number
 * after the last channel's. */
#define TB_RAY_SHADOW_CHANNELS 4u
/* The denoisers' number for the lit scene behind glass, the shaders'
 * SIGNAL_BEHIND, past any effect's. */
#define TB_RAY_SIGNAL_BEHIND 7u
/* Above the effects' bits: reflections and bounced light follow paths. */
#define TB_RAY_PATHS (1u << TB_RAY_EFFECT_COUNT)

typedef enum tb_ray_pipeline
{
    TB_RAY_PIPELINE_SHADOWS, /* in the order of tb_ray_effect */
    TB_RAY_PIPELINE_REFLECTIONS,
    TB_RAY_PIPELINE_BOUNCE,
    TB_RAY_PIPELINE_LIGHTS,
    TB_RAY_PIPELINE_PATH_REFLECTIONS, /* reflections and bounce, following paths */
    TB_RAY_PIPELINE_PATH_BOUNCE,
    TB_RAY_PIPELINE_GEOMETRY,
    TB_RAY_PIPELINE_ACCUMULATE,
    TB_RAY_PIPELINE_FILTER,
    TB_RAY_PIPELINE_UPSAMPLE,
    TB_RAY_PIPELINE_COUNT
} tb_ray_pipeline;

/* A mesh's acceleration structure, made when a ray first may meet it. */
typedef struct tb_ray_mesh
{
    tb_rhi_acceleration structure;
    uint64_t scratch; /* bytes, to build it */
    bool used;        /* by a mesh that is alive */
    bool built;       /* on the GPU, or will be by the frame recorded */
} tb_ray_mesh;

/* A skinned draw's, moved each frame to the frame's skinned vertices, and built from
 * them again every so often. */
typedef struct tb_ray_skin
{
    tb_rhi_acceleration structure;
    uint64_t scratch;      /* bytes, to build or to update it */
    tb_rhi_buffer indices; /* of the mesh it was built of */
    uint32_t vertex_count;
    uint32_t index_count;
} tb_ray_skin;

/* The pixels a side that may share a ray are 1 or 2: a grid of each. */
#define TB_RAY_GRIDS 2u

/* A texture of this frame and one of the last, that a denoiser reads. */
typedef struct tb_ray_history
{
    tb_rhi_texture textures[2];
    tb_rhi_state states[2];
} tb_ray_history;

/* What the renderer keeps. */
typedef struct tb_rays
{
    tb_rhi_pipeline pipelines[TB_RAY_PIPELINE_COUNT]; /* made when rays are first asked for */
    tb_rhi_pipeline seen_through[2]; /* what is seen through, traced: near faces, far ones */
    uint32_t effects;                /* by tb_ray_effect, and TB_RAY_PATHS */
    tb_ray_mesh *meshes;             /* by tb_mesh::ray_slot */
    size_t mesh_count;
    size_t mesh_capacity;
    tb_ray_skin *skins; /* by the order of the frame's skinned draws */
    size_t skin_count;
    size_t skin_capacity;
    tb_rhi_acceleration scene;
    uint64_t scene_scratch;
    uint32_t scene_capacity; /* instances */
    tb_rhi_buffer scratch;
    uint64_t scratch_capacity;
    tb_rhi_state scratch_state;
    /* What the frame builds: a geometry for each bottom structure's build. */
    tb_rhi_acceleration_build *builds;
    tb_rhi_ray_geometry *geometries;
    tb_rhi_acceleration_build scene_build; /* after them */
    size_t build_count;
    size_t build_capacity;
    uint64_t build_scratch; /* bytes the bottom structures' builds take */
    tb_rhi_ray_instance *instances;
    size_t instance_capacity;
    /* The denoisers' histories, of a size and of some effects. */
    tb_ray_history geometry[TB_RAY_GRIDS]; /* of a pixel a cell, and of two a side */
    tb_ray_history signals[TB_RAY_EFFECT_COUNT];
    tb_ray_history behind; /* the lit scene, where glass shows it before it is denoised */
    bool settles_behind;   /* this frame keeps it */
    uint32_t history_width;
    uint32_t history_height;
    uint32_t history_effects; /* those with a history, and a bit past them for `behind` */
    uint32_t history_spacing; /* pixels a side that share a ray, of what may */
    uint32_t history_written; /* which of each two this frame writes */
    bool history_valid;       /* the other holds the last frame */
    tb_vec2 previous_jitter;  /* in pixels */
    uint32_t frame;
} tb_rays;

/* The denoiser's textures of one effect in a frame being recorded. */
typedef struct tb_ray_signal
{
    struct tb_ray_recording *recording;
    tb_ray_effect effect;
    uint32_t spacing; /* pixels a side of what shares one of its rays */
    tb_render_graph_texture traced;
    tb_render_graph_texture before; /* accumulated, of the last frame */
    tb_render_graph_texture now;    /* and of this */
    tb_render_graph_texture filtered[2];
    tb_render_graph_texture output; /* one of `filtered`, or `upsampled` */
    tb_render_graph_texture upsampled;
} tb_ray_signal;

/* What a grid of cells shows, for the denoisers: of this frame and of the last. */
typedef struct tb_ray_grid
{
    struct tb_ray_recording *recording;
    uint32_t spacing;
    tb_render_graph_texture geometry;
    tb_render_graph_texture geometry_before;
} tb_ray_grid;

/* The rays of a frame being recorded. */
typedef struct tb_ray_recording
{
    struct tb_renderer *renderer;
    uint64_t constants; /* in the frame's uploads */
    /* The shaders' RayConstants.Scene and Cone, for a pass that traces but has
     * other constants. */
    uint32_t scene[4];
    tb_vec4 cone;
    uint64_t lighting; /* the lighting pass's, which the rays' passes read too */
    tb_render_graph_buffer skinned;
    tb_render_graph_buffer scratch;
    tb_render_graph_texture base_color;
    tb_render_graph_texture normal;
    tb_render_graph_texture surface;
    tb_render_graph_texture depth;
    tb_render_graph_texture motion;
    tb_ray_grid grids[TB_RAY_GRIDS]; /* by the pixels a side of a cell, less one */
    tb_ray_signal signals[TB_RAY_EFFECT_COUNT];
    /* The lit scene as traced, as settled in the last frame, and in this. */
    tb_render_graph_texture lit;
    tb_render_graph_texture behind_before;
    tb_render_graph_texture behind;
} tb_ray_recording;

#endif
