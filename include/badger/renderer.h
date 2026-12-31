/** @file renderer.h
 * @brief The renderer: frames drawn to a window from a camera, meshes, and
 * debug drawing, through the render graph and the RHI.
 *
 * @code
 * tb_renderer *renderer = NULL;
 * tb_rhi_error error = TB_RHI_ERROR_INIT;
 * (void)tb_renderer_create(&(tb_renderer_options){.window = window}, &renderer, &error);
 * tb_mesh *const cube = tb_mesh_create_shape(renderer, TB_MESH_CUBE, 0);
 *
 * // each frame
 * tb_camera camera = tb_camera_perspective(tb_radians(90.0f));
 * tb_camera_look_at(&camera, (tb_vec3){0, 2, 5}, (tb_vec3){0, 0, 0});
 * if (tb_renderer_begin_frame(renderer, &camera, (tb_vec4){0.1f, 0.1f, 0.1f, 1}))
 * {
 *     tb_renderer_draw_mesh(renderer, cube, tb_mat4_identity(), (tb_vec4){1, 0.5f, 0, 1});
 *     tb_debug_grid(renderer, (tb_vec3){0, 0, 0}, 10.0f, 10, (tb_vec4){0.5f, 0.5f, 0.5f, 1}, 0);
 *     tb_renderer_end_frame(renderer);
 * }
 * @endcode
 *
 * **Frames.** A frame begins with a camera and a clear color, gathers what
 * is drawn, and ends by recording it through the render graph and showing
 * it. The swap chain follows the window's size in pixels by itself. Frames
 * the window does not show, when it is minimized, are skipped: begin says
 * so. Two frames are in flight at once, so the CPU prepares one while the
 * GPU draws the last.
 *
 * **Meshes** are triangles with positions, normals and texture coordinates,
 * made from data a caller gives or as shapes the renderer generates. A mesh
 * is drawn with a transform and a color, lit or flat, or with a material of
 * textures (badger/material.h).
 *
 * **The viewport.** The 3D scene is drawn into the viewport that the
 * display policy gives the frame (badger/viewport.h): a rectangle of the
 * swap chain, with bars of the policy's color beside it. The camera
 * projects at the viewport's aspect. Until a policy is set
 * (tb_renderer_set_viewport_policy()), the viewport is the whole frame.
 *
 * **Resolution and quality.** The scene renders at a share of the
 * viewport's resolution, the render scale, and temporal anti-aliasing
 * upsamples it to the viewport's, as Unreal's TAAU does; the canvas and the
 * debug lines are drawn at the output's. A tb_renderer_quality holds what the quality
 * settings set (tb_renderer_quality_from_settings()). On a software
 * adapter, or a device without what the full path needs, the renderer
 * takes a low profile: a lower render scale and the costly features off
 * (tb_renderer_capabilities_of()).
 *
 * **Lighting.** On a device with bindless resources, frames are drawn in
 * the raster lighting mode: meshes into a G-buffer, lit by the scene's
 * lights (badger/light.h) and its sky (badger/sky.h) with Unreal's default
 * lit model, and tone mapped from linear HDR into the swap chain by an ACES
 * filmic curve and sRGB's encoding, so that the colors given are light, not
 * pixels. Without bindless resources, meshes are drawn straight into the
 * swap chain, lit by one light.
 *
 * **Debug drawing** puts lines in the world for one frame: lines, boxes,
 * spheres, grids, axes and arrows, tested against depth or drawn over
 * everything. It may be called from any thread between a frame's begin and
 * its end.
 *
 * **Labels** (tb_debug_text()) are text at a point in the world, drawn by
 * the canvas over everything, in the debug font that
 * tb_renderer_set_debug_font() chooses, or else in the font of the UI role
 * of the engine's font catalog (badger/font_catalog.h).
 *
 * **Conventions** are the engine's (docs/math.md): right-handed, Y up, a
 * camera looking down −Z, and reversed depth.
 *
 * @par Layer
 * Drawing is the primitive layer: a frame is begun, given what to draw, and ended, and
 * nothing is kept but what was made and set. Over it, badger/render_model.h loads and poses
 * whole models, badger/first_person.h moves a camera, and the application runner
 * (badger/app.h) owns the window, the renderer and the loop.
 * The functions named `_from_settings` are the productivity layer of those that take the same
 * values: tb_renderer_quality_from_settings() of tb_renderer_set_quality(), and so with the
 * display policy, high dynamic range and latency. Under the renderer are the render graph
 * (badger/render_graph.h) and the RHI (badger/rhi.h), which tb_renderer_graph() and
 * tb_renderer_device() give.
 *
 * @par Threading
 * Stage-owned: every function is called on the thread that renders, except
 * the tb_debug_ functions, which are thread-safe.
 */
#ifndef TB_RENDERER_H
#define TB_RENDERER_H

#include "badger/api.h"
#include "badger/frame_generator.h"
#include "badger/geometry.h"
#include "badger/latency.h"
#include "badger/math.h"
#include "badger/rhi.h"
#include "badger/text.h"
#include "badger/upscaler.h"
#include "badger/viewport.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

struct tb_engine_settings;
struct tb_font;
struct tb_log;
struct tb_shader_cache;
struct tb_shader_library;
struct tb_vfs;
struct tb_window;

/** @brief A renderer. Created by tb_renderer_create(); owned by the caller;
 * destroyed by tb_renderer_destroy() before its window. */
typedef struct tb_renderer tb_renderer;

/** @brief A mesh. Made by tb_mesh_create() or tb_mesh_create_shape(); owned
 * by the caller; destroyed by tb_mesh_destroy() before its renderer. */
typedef struct tb_mesh tb_mesh;

/** @brief How much a renderer spends on its frames: what it may draw, as
 * the profile allows. */
typedef enum tb_renderer_profile
{
    /** Full, unless the device runs on the CPU (a software adapter such as
     * WARP) or lacks the bindless resources the raster lighting mode needs:
     * then low. */
    TB_RENDERER_PROFILE_AUTOMATIC,
    TB_RENDERER_PROFILE_FULL, /**< Whatever the quality asks. */
    /** At most #TB_RENDERER_LOW_RENDER_SCALE of the output's resolution, and
     * no temporal anti-aliasing, reflections, or more than
     * #TB_RENDERER_LOW_LIGHTS lights: for GPUs that run on the CPU. */
    TB_RENDERER_PROFILE_LOW
} tb_renderer_profile;

/** @brief The render scale of the low profile at most. */
#define TB_RENDERER_LOW_RENDER_SCALE 0.5f
/** @brief The lights the low profile shades at most. */
#define TB_RENDERER_LOW_LIGHTS 16u

/** @brief How a renderer is made. Zero-initialize, then set what differs. */
typedef struct tb_renderer_options
{
    struct tb_window *window;     /**< Required; outlives the renderer. */
    tb_rhi_device_options device; /**< The device: backend, adapter, validation. */
    bool vsync;                   /**< Wait for the display's refresh. */
    /** Texels a material's sample blends along a slope at most: 1 (off), 2,
     * 4, 8 or 16, as `graphics.anisotropic_filtering` says
     * (tb_engine_settings_anisotropy()); 0 is 8, the setting's default. Any
     * other value breaks the contract, as tb_renderer_set_anisotropy() says. */
    uint32_t anisotropy;
    /** Where messages go, the RHI's validation included; NULL drops them.
     * Borrowed until the renderer is destroyed. */
    struct tb_log *log;
    /** Pixels a side of the glyph atlas, the texture the canvas draws text
     * from: from 16 to the device's largest texture; 0 for 1024. */
    uint32_t glyph_atlas_size;
    /** What it may spend: automatic, the default, takes the low profile on
     * a software adapter. Tests of the full path on WARP ask for full. */
    tb_renderer_profile profile;
    /** Where the renderer finds the shader library of its device's backend,
     * `Shaders/<backend>.tbsl` (`Shaders/d3d12.tbsl`), which `badger-shaderc`
     * writes (badger/shader_library.h). Its shaders are found first, and
     * need no compiler. NULL, or a VFS without the library, finds none
     * there. Borrowed for the call. */
    struct tb_vfs *shader_vfs;
    /** The shader cache (badger/shader_cache.h), searched for the shaders
     * the library lacks, and given those compiled; NULL for none. Borrowed
     * until the renderer is destroyed. */
    struct tb_shader_cache *shader_cache;
    /** Use the library's shaders only, compiling none at run time, as
     * `shaders.runtime_compile` off asks of a shipped game: a shader the
     * library lacks makes tb_renderer_create() fail. */
    bool shader_library_only;
} tb_renderer_options;

/** @brief The colors a player tells apart, in the order of `accessibility.color_blind_mode`. */
typedef enum tb_color_vision
{
    TB_COLOR_VISION_FULL,         /**< All of them. */
    TB_COLOR_VISION_PROTANOPIA,   /**< Not red from green, and red looks dark. */
    TB_COLOR_VISION_DEUTERANOPIA, /**< Not red from green. */
    TB_COLOR_VISION_TRITANOPIA,   /**< Not blue from green, nor yellow from pink. */
    TB_COLOR_VISION_COUNT         /**< Not one: how many there are. */
} tb_color_vision;

/** @brief What a renderer's frames are made with: the renderer's values of
 * the quality settings. Start from #TB_RENDERER_QUALITY_INIT. */
typedef struct tb_renderer_quality
{
    /** The scene's resolution over the output's, each way: from 0.25 to 2.
     * Below 1, temporal anti-aliasing upsamples it, or, without, a bilinear
     * filter. The canvas is drawn at the output's. */
    float render_scale;
    /** Dynamic resolution: the frames a second to hold, 0 for a fixed
     * resolution. While the GPU takes longer over a frame than that leaves,
     * the scene is drawn smaller than `render_scale`, by steps, down to
     * `lowest_render_scale`; and larger again once there is room. It needs the
     * GPU's clock (tb_renderer_capabilities::dynamic_resolution), and does
     * nothing while an upscaler that is given (`upscaler`) runs, which draws
     * at its mode's. */
    float target_frame_rate;
    /** The least dynamic resolution draws at, from 0.25; of no effect where
     * it is over `render_scale`. */
    float lowest_render_scale;
    /** The upscaler to draw with, by its name (badger/upscaler.h), a string
     * that outlives the renderer; NULL for the engine's own, which
     * `render_scale` and `temporal_aa` describe. Where the one named runs, it
     * decides the scene's resolution from `upscaler_mode`, and smooths edges;
     * where it cannot, the engine's own draws, as described.
     * #TB_UPSCALER_AUTOMATIC is the first the renderer was given that runs. */
    const char *upscaler;
    tb_upscaler_mode upscaler_mode; /**< How far the upscaler named upscales. */
    /** Temporal anti-aliasing: each frame's projection jittered within a
     * pixel, and blended with the frames before. */
    bool temporal_aa;
    /** How much the scene is sharpened, from 0, not at all, to 1: what
     * temporal anti-aliasing or an upscaler softened, and nothing that
     * neither drew. */
    float sharpening;
    /** How bright all that is shown is, the interface with the scene, from 0.5 to 2: 1, and
     * 0, as the game was made. Black and white stay as they are, and what is between them is
     * raised to a power. */
    float brightness;
    /** Whose colors all that is shown is corrected for, the interface with the scene: what
     * they cannot tell apart is moved into what they can. Grays stay as they are. */
    tb_color_vision color_vision;
    /** How much of the correction is made, from 0, none, to 1. */
    float color_vision_strength;
    /** Hold back what flashes, in all that is shown: any part of the picture may flash once,
     * and once more a second. What would flash sooner, or turn a saturated red again, stays
     * near what was shown before. A frame generator rests meanwhile. */
    bool reduce_flashing;
    /** The most texels a side of a texture made from then on with mipmaps (tb_texture_create()):
     * a larger one is halved until it is not, which takes less memory; 0 for any size. Light
     * and cubes are left as they are. */
    uint32_t texture_side;
    /** The part of an effect's particles that are drawn (tb_particles_draw()), over 0 and up
     * to 1; 0 is 1. What an effect does stays the same. */
    float particle_share;
    /** Let the picture have the bloom it is given (tb_picture::bloom). */
    bool bloom;
    /** How finely the depth of field it is given (tb_picture::aperture) is drawn: the
     * places looked at in the disc that a pixel is spread over; 0 for everything sharp, and
     * at most #TB_RENDERER_MAX_DEPTH_OF_FIELD_SAMPLES. */
    uint32_t depth_of_field_samples;
    /** How finely the motion blur it is given (tb_picture::shutter) is drawn: the places
     * looked at along each pixel's way; 0 for no motion blur, and at most
     * #TB_RENDERER_MAX_MOTION_BLUR_SAMPLES. */
    uint32_t motion_blur_samples;
    /** Let it have the fringes of color it is given (tb_picture::chromatic_aberration). */
    bool chromatic_aberration;
    /** How much of the grain it is given it has (tb_picture::film_grain), from 0 to 1. */
    float film_grain;
    /** The lights shaded a frame at most, from 1: the directional lights
     * first, then the nearest to the camera. */
    uint32_t max_lights;
    /** Smooth surfaces reflect the sky. */
    bool reflections;
    /** Smooth surfaces reflect what is on the screen too, where `reflections` is
     * set: the places a ray looks along its way, the more the thinner the things
     * it meets; 0 for the sky alone; at most #TB_RENDERER_MAX_REFLECTION_STEPS.
     * What is out of view is not reflected. Where rays trace reflections
     * (`ray_reflections`), they take its place. */
    uint32_t reflection_steps;
    /** What light goes through, as water and glass, reflects what is on the screen too, as
     * `reflection_steps` has solid surfaces do, and with the same most; 0 for the sky alone. */
    uint32_t seen_through_steps;
    /** Lights and their shadows show in fog (badger/fog.h), as beams: the
     * slices the fog is cut in away from the camera, each twice as many cells high; 0
     * for fog that the sky and the sun light evenly; at most
     * #TB_RENDERER_MAX_FOG_SLICES. */
    uint32_t fog_slices;
    /** The pixels of the output's height that a decal (badger/decals.h) is at least, to be
     * drawn; it fades from twice as many. 0 draws every one. */
    float decal_pixels;
    /** Levels of detail (badger/mesh_levels.h): how far, in pixels of the output, a coarser
     * level of a mesh may be from the full mesh to be drawn in its place, for the camera and
     * for shadows alike. 0 draws every mesh in full. While rays trace, which meet the full
     * mesh, less than a pixel is allowed whatever this is. */
    float mesh_error;
    /** The sun's shadows: pixels a side of each of the four parts of their
     * map, the nearest the finest; 0 for no shadows, and at most
     * #TB_RENDERER_MAX_SHADOW_SIZE. */
    uint32_t shadow_size;
    float shadow_distance; /**< Meters from the camera shadows reach, from 1. */
    /** How many point and spot lights cast shadows, those that are largest in the view
     * first; 0 for none, and at most #TB_RENDERER_MAX_LIGHT_SHADOWS. The rest light what
     * is behind things too. Where rays trace shadows (`ray_shadows`), every light casts
     * one, and these are not drawn. */
    uint32_t light_shadows;
    /** Pixels a side of the texture those shadows share, a power of two from
     * #TB_RENDERER_MIN_LIGHT_SHADOW_SIZE to #TB_RENDERER_MAX_LIGHT_SHADOW_SIZE: a light
     * that is large in the view has an eighth of it for each way it shines. */
    uint32_t light_shadow_size;
    /** Ambient occlusion: how much of the sky's light the scene around each
     * pixel lets in, so that corners and what stands on the ground are darker.
     * The directions each pixel looks both ways along, from 1, the more the less
     * noise; 0 for none; at most #TB_RENDERER_MAX_OCCLUSION_SLICES. Where rays
     * trace the light that bounces (`ray_bounce`), it has none, as that light is
     * darker there by itself. */
    uint32_t occlusion_slices;
    /** The places looked at each way along a direction, from 1 to
     * #TB_RENDERER_MAX_OCCLUSION_STEPS. */
    uint32_t occlusion_steps;
    float occlusion_radius; /**< Meters around a pixel that are looked at, over 0. */
    /** Shadows traced by rays, in the map's place: of every light that casts
     * them, softer the larger the light. */
    bool ray_shadows;
    /** Reflections of the scene, traced by rays, on what is not too rough. */
    bool ray_reflections;
    /** Light that surfaces send on to each other, and the sky's where it
     * reaches, traced by rays in the ambient light's place. */
    bool ray_bounce;
    /** The pixels a side that share a ray of bounced light, and of the shadows of the
     * lights past the first four: 1 or 2, and 0 is 1. At 2 they take about a third of the time,
     * and what is thin or in a corner is softer. A ray a pixel is traced whatever this
     * is for reflections and the first lights' shadows, and where the upscaler
     * denoises (`ray_reconstruction`). */
    uint32_t ray_spacing;
    /** Path tracing: the light of `ray_reflections` and of `ray_bounce` is
     * followed on from surface to surface, up to four, and reflections are
     * traced on rough surfaces too. Alone it draws nothing. */
    bool path_tracing;
    /** Leave the denoising of what rays trace to the upscaler, where it does
     * that (DLSS Ray Reconstruction); else the engine's own denoises. */
    bool ray_reconstruction;
} tb_renderer_quality;

/** @brief The most pixels a side of a part of the sun's shadow map. */
#define TB_RENDERER_MAX_SHADOW_SIZE 8192u

/** @brief The most point and spot lights that cast shadows in a frame. */
#define TB_RENDERER_MAX_LIGHT_SHADOWS 64u

/** @brief The smallest and the largest side of the texture their shadows share. */
#define TB_RENDERER_MIN_LIGHT_SHADOW_SIZE 1024u
#define TB_RENDERER_MAX_LIGHT_SHADOW_SIZE 8192u
/** @brief The most places a ray of the screen's reflections looks. */
#define TB_RENDERER_MAX_REFLECTION_STEPS 128u
/** @brief The most slices of fog. */
#define TB_RENDERER_MAX_FOG_SLICES 128u
/** @brief The most places depth of field looks at in a pixel's disc. */
#define TB_RENDERER_MAX_DEPTH_OF_FIELD_SAMPLES 128u
/** @brief The most places motion blur looks at along a pixel's way. */
#define TB_RENDERER_MAX_MOTION_BLUR_SAMPLES 64u
/** @brief The most directions of ambient occlusion. */
#define TB_RENDERER_MAX_OCCLUSION_SLICES 8u
/** @brief The most places each way along a direction of ambient occlusion. */
#define TB_RENDERER_MAX_OCCLUSION_STEPS 16u

/** @brief The full quality: the output's resolution, temporal
 * anti-aliasing, 256 lights, reflections, the sun's shadows, and ambient
 * occlusion. */
#define TB_RENDERER_QUALITY_INIT                                                                   \
    {.render_scale = 1.0f,                                                                         \
     .lowest_render_scale = 0.5f,                                                                  \
     .temporal_aa = true,                                                                          \
     .brightness = 1.0f,                                                                           \
     .color_vision_strength = 1.0f,                                                                \
     .particle_share = 1.0f,                                                                       \
     .bloom = true,                                                                                \
     .depth_of_field_samples = 48u,                                                                \
     .motion_blur_samples = 12u,                                                                   \
     .chromatic_aberration = true,                                                                 \
     .film_grain = 1.0f,                                                                           \
     .max_lights = 256u,                                                                           \
     .reflections = true,                                                                          \
     .reflection_steps = 24u,                                                                      \
     .seen_through_steps = 24u,                                                                    \
     .fog_slices = 48u,                                                                            \
     .decal_pixels = 8.0f,                                                                         \
     .mesh_error = 1.0f,                                                                           \
     .shadow_size = 2048u,                                                                         \
     .shadow_distance = 100.0f,                                                                    \
     .light_shadows = 32u,                                                                         \
     .light_shadow_size = 4096u,                                                                   \
     .occlusion_slices = 2u,                                                                       \
     .occlusion_steps = 4u,                                                                        \
     .occlusion_radius = 1.0f,                                                                     \
     .ray_spacing = 1u,                                                                            \
     .ray_reconstruction = true}

/** @brief How bright a scene is shown: a number of stops, and, where it is asked for,
 * those that a camera would find by itself. A stop is twice the light. Start from
 * #TB_RENDERER_EXPOSURE_INIT. */
typedef struct tb_renderer_exposure
{
    float stops; /**< Brighter, or darker below 0; added to what `automatic` finds. */
    /** Find the exposure from the scene, so that what most of it shows is a middle
     * gray, and follow it as it changes. */
    bool automatic;
    float least; /**< Automatic: the stops it goes down to for a bright scene. */
    /** Automatic: the stops it goes up to for a dark scene, not under `least`. A
     * night stays dark by what it needs over this. */
    float most;
    /** Automatic: how fast it follows to a brighter scene, a second: at 1, about two
     * thirds of the way in each. 0 for at once. */
    float to_bright;
    float to_dark; /**< Automatic: the same, to a darker scene; eyes are slower at it. */
} tb_renderer_exposure;

/** @brief A scene shown as it is lit, with an automatic exposure off; turned on, it
 * goes two stops each way, and follows light faster than dark. */
#define TB_RENDERER_EXPOSURE_INIT                                                                  \
    {.stops = 0.0f, .least = -2.0f, .most = 2.0f, .to_bright = 3.0f, .to_dark = 1.0f}

/** @brief What a renderer can draw, and why not, as its profile decides. */
typedef struct tb_renderer_capabilities
{
    tb_renderer_profile profile; /**< Full or low; never automatic. */
    /** The raster lighting mode: deferred lights, the sky's light, tone
     * mapping, and temporal anti-aliasing. Without bindless resources, a
     * mesh is lit by one light. */
    bool raster_lighting;
    float max_render_scale; /**< The render scale at most. */
    bool temporal_aa;       /**< Temporal anti-aliasing can run. */
    uint32_t max_lights;    /**< The lights shaded a frame at most. */
    bool reflections;       /**< Reflections of the sky can run. */
    bool shadows;           /**< The sun's shadows can be drawn. */
    bool ray_tracing;       /**< Rays can be traced. */
    /** The GPU's time can be measured, which dynamic resolution goes by. */
    bool dynamic_resolution;
    /** Why the profile is low, in UTF-8, for the console and an options
     * menu; empty for full. */
    char reason[128];
    /** Why no rays are traced, in UTF-8; empty where they can be. */
    char ray_tracing_reason[128];
} tb_renderer_capabilities;

/** @brief The most upscalers a renderer holds. */
#define TB_RENDERER_MAX_UPSCALERS 8u

/** @brief Which upscaler a renderer draws with. */
typedef struct tb_renderer_upscaler_status
{
    /** The one that drew the last frame; NULL for the engine's own. */
    const tb_upscaler *running;
    /** Why the one asked for does not run; empty where it does, or where
     * none was asked for. */
    tb_upscaler_error why_not;
    /** The one that ran denoised what rays traced, too. */
    bool denoised;
} tb_renderer_upscaler_status;

/** @brief The most latency reducers a renderer holds. */
#define TB_RENDERER_MAX_LATENCY_REDUCERS 4u

/** @brief How a renderer shortens the wait from input to its frame. */
typedef struct tb_renderer_latency_status
{
    /** The vendor's that runs; NULL for the engine's own pacing. */
    const tb_latency_reducer *running;
    /** Why the last one tried does not run; empty where one does, and where
     * none was given or none was wanted yet. */
    tb_latency_error why_not;
    tb_latency_mode mode; /**< Of the last frame begun. */
    /** How long a recent frame took, whatever the mode. The engine's own
     * reckons when the GPU finishes from what frames before took. */
    tb_latency_report last;
} tb_renderer_latency_status;

/** @brief High dynamic range output, as asked for: see tb_renderer_set_hdr_output(). */
typedef struct tb_renderer_hdr_output
{
    bool enabled; /**< Show it, wherever the display is in such a mode. */
    /** The nits that white is shown at: of the canvas, and of a scene in standard
     * range. 0 is the system's own, or 203 where it does not say. */
    float white;
    /** The nits the brightest of the scene is shown at, `white` at the least. 0 is
     * what the display says it can, or 1,000 where it does not. */
    float peak;
} tb_renderer_hdr_output;

/** @brief Whether frames are shown in high dynamic range. */
typedef struct tb_renderer_hdr_output_status
{
    bool running; /**< The last frame was. */
    float white;  /**< The nits white is shown at; 0 while it is not running. */
    float peak;   /**< The brightest shown, in nits; 0 while it is not running. */
    /** Why it is not running, in UTF-8; NULL where it is, or was not asked for.
     * The renderer's, until the next frame begins. */
    const char *why_not;
} tb_renderer_hdr_output_status;

/** @brief The most frame generators a renderer holds. */
#define TB_RENDERER_MAX_FRAME_GENERATORS 4u

/** @brief How a renderer shows more frames than it renders. */
typedef struct tb_renderer_generation_status
{
    /** The one that runs; NULL for none. */
    const tb_frame_generator *running;
    /** Why the last one tried does not run; empty where one does, and where
     * none was given or none is asked for. */
    tb_frame_generator_error why_not;
    /** The most frames made between two rendered ones; 0 where it rests. */
    uint32_t generated;
    /** Why the one that runs made none for the last frame, for a player to
     * read: a menu, a window being dragged. NULL where it did, and where none
     * runs. A string that is never freed. */
    const char *resting;
    /** Frames rendered and presented since the renderer was made. */
    uint64_t rendered;
    /** Frames shown since, the generated ones among them: how much this grew
     * in a second is the rate a player sees. */
    uint64_t shown;
} tb_renderer_generation_status;

/** @brief How a camera projects. */
typedef enum tb_camera_projection
{
    TB_CAMERA_PERSPECTIVE, /**< Things farther away are smaller: 3D games. */
    TB_CAMERA_ORTHOGRAPHIC /**< Sizes do not change with distance: 2D, isometric and CAD views. */
} tb_camera_projection;

/**
 * @brief Which of a camera's extents holds when the view's aspect is not
 * the one its field of view is given at, after Unreal's
 * `EAspectRatioAxisConstraint`.
 *
 * A camera's field of view (`vertical_fov`, or an orthographic `height`)
 * is given at a **reference aspect**: the design's, which the renderer
 * takes from the viewport (tb_viewport_design_aspect()). A view of another
 * aspect, such as a 16:10 frame showing a 16:9 design in `expand`, keeps
 * one extent of the reference view and gives the other what the aspect
 * leaves. Without a reference, every constraint keeps the vertical extent.
 */
typedef enum tb_camera_axis_constraint
{
    /** The view always holds the whole reference view: a wider view sees
     * more across (Hor+), a taller one more down (Vert+). The default, so
     * that what a game is designed to show is shown on every display. */
    TB_CAMERA_AXIS_DESIGN,
    /** The vertical extent holds at every aspect: a taller view sees less
     * across. Unreal's `MaintainYFOV`. */
    TB_CAMERA_AXIS_VERTICAL,
    /** The horizontal extent of the reference view holds at every aspect:
     * a wider view sees less down. Unreal's `MaintainXFOV`. */
    TB_CAMERA_AXIS_HORIZONTAL,
    TB_CAMERA_AXIS_COUNT /**< The number of constraints. */
} tb_camera_axis_constraint;

/** @brief A camera: where it is, which way it looks, and how it projects. */
typedef struct tb_camera
{
    tb_vec3 position;                /**< In the world. */
    tb_quat orientation;             /**< Its rotation from looking down −Z with +Y up. */
    tb_camera_projection projection; /**< Perspective or orthographic. */
    /** Perspective: radians from the bottom of the view to its top, at the
     * reference aspect. */
    float vertical_fov;
    /** Orthographic: the world's height that the view shows, at the
     * reference aspect. */
    float height;
    float near_plane; /**< Distance to the nearest drawn; more than 0 for perspective. */
    float far_plane;  /**< Distance to the farthest drawn; 0 for none (perspective). */
    /** Which extent holds at another aspect than the reference's; zero is
     * #TB_CAMERA_AXIS_DESIGN. */
    tb_camera_axis_constraint axis_constraint;
} tb_camera;

/**
 * @brief A perspective camera at the origin looking down −Z, near plane at
 * 0.1, with no far plane.
 * @param vertical_fov Radians, more than 0 and less than π; from
 * `graphics.field_of_view`, which settings give in degrees.
 * @return The camera, by value.
 * @par Threading Thread-safe.
 */
TB_API tb_camera tb_camera_perspective(float vertical_fov);

/**
 * @brief An orthographic camera at the origin looking down −Z, showing
 * `height` of the world from top to bottom, from −1000 to 1000 deep.
 * @param height World units shown from top to bottom; more than 0.
 * @return The camera, by value.
 * @par Threading Thread-safe.
 */
TB_API tb_camera tb_camera_orthographic(float height);

/**
 * @brief Place a camera at `eye`, looking at `target` with +Y up.
 * @param camera Required.
 * @param eye Where the camera is, in the world.
 * @param target The point it looks at.
 * @return false, with the camera unchanged, when the two are the same point
 * or the view is straight up or down.
 * @par Threading Thread-safe.
 */
TB_API bool tb_camera_look_at(tb_camera *camera, tb_vec3 eye, tb_vec3 target);

/** @brief The camera's view matrix: the world as the camera sees it.
 * @param camera Required.
 * @return The matrix from the world's space to the camera's.
 * @par Threading Thread-safe. */
TB_API tb_mat4 tb_camera_view(const tb_camera *camera);

/** @brief The camera's projection for a view of an aspect (width over height),
 * without a reference aspect: the vertical extent holds, whatever the
 * camera's axis constraint. tb_camera_projection_fit() with a reference.
 * @param camera Required.
 * @param aspect The view's, width over height; more than 0.
 * @return The matrix from the camera's space to clip space.
 * @par Threading Thread-safe. */
TB_API tb_mat4 tb_camera_projection_of(const tb_camera *camera, float aspect);

/**
 * @brief The camera's projection for a view of an aspect, its field of
 * view given at a reference aspect and held by its axis constraint: what
 * the renderer draws the scene, the sky, labels and temporal
 * anti-aliasing's jitter with, the aspect tb_viewport_aspect_of() and the
 * reference tb_viewport_design_aspect() of its viewport.
 * @param camera Required.
 * @param aspect The view's, width over height; more than 0.
 * @param reference_aspect The aspect the field of view is given at; 0 for
 * none, which keeps the vertical extent.
 * @return The matrix from the camera's space to clip space.
 * @par Threading Thread-safe.
 */
TB_API tb_mat4 tb_camera_projection_fit(const tb_camera *camera, float aspect,
                                        float reference_aspect);

/**
 * @brief Half the extents of the view that tb_camera_projection_fit()
 * gives, across and down: for a perspective camera, the tangents of half
 * its horizontal and vertical fields of view, the view's half size a unit
 * ahead; for an orthographic one, half the world's width and height shown.
 * @param camera Required.
 * @param aspect As tb_camera_projection_fit().
 * @param reference_aspect As tb_camera_projection_fit().
 * @return Half the width in `x` and half the height in `y`.
 * @par Threading Thread-safe.
 */
TB_API tb_vec2 tb_camera_half_extent(const tb_camera *camera, float aspect, float reference_aspect);

/**
 * @brief A rectangle of a view that a camera's picture is placed in: its
 * left, its top, its width and its height as fractions of the view, from
 * the view's top left. `{0, 0, 1, 1}` is the whole view.
 */
typedef struct tb_camera_rect
{
    float x;      /**< Its left edge, from 0 at the view's left to 1 at its right. */
    float y;      /**< Its top edge, from 0 at the view's top to 1 at its bottom. */
    float width;  /**< Its width, as a share of the view's; more than 0. */
    float height; /**< Its height, as a share of the view's; more than 0. */
} tb_camera_rect;

/**
 * @brief The camera's projection for a view, with its picture placed in a
 * rectangle of that view: what tb_camera_projection_fit() gives for the
 * rectangle's aspect appears inside the rectangle, and the view beyond it
 * shows what lies beyond the picture's edges. A tool draws its scene in a
 * panel so, and covers the rest of the view with its interface.
 * @param camera Required.
 * @param aspect The rectangle's own aspect, width over height, in pixels;
 * more than 0.
 * @param reference_aspect As tb_camera_projection_fit().
 * @param rect Where in the view the picture lies; its width and height more
 * than 0.
 * @return The matrix from the camera's space to clip space.
 * @par Threading Thread-safe.
 */
TB_API tb_mat4 tb_camera_projection_in(const tb_camera *camera, float aspect,
                                       float reference_aspect, tb_camera_rect rect);

/**
 * @brief The ray a camera sees along at a point of its picture: for a
 * perspective camera from its position, for an orthographic one from the
 * point of its plane, both along what it looks at there.
 * @param camera Required.
 * @param aspect As tb_camera_projection_fit().
 * @param reference_aspect As tb_camera_projection_fit().
 * @param point The point, from (-1, -1) at the picture's bottom left to
 * (1, 1) at its top right.
 * @return The ray, its direction of unit length.
 * @par Threading Thread-safe.
 */
TB_API tb_ray tb_camera_ray(const tb_camera *camera, float aspect, float reference_aspect,
                            tb_vec2 point);

/** @brief A constraint's name: "design", "vertical" or "horizontal";
 * "unknown" for another value.
 * @param constraint Any value.
 * @return A string with static storage duration; never NULL.
 * @par Threading Thread-safe. */
TB_API const char *tb_camera_axis_constraint_name(tb_camera_axis_constraint constraint);

/**
 * @brief Make a renderer: a device, a swap chain on the window, and the
 * shaders it draws with.
 * @param options Required.
 * @param[out] renderer Required; set to the renderer, the caller's to destroy with
 * tb_renderer_destroy(), or to NULL on failure.
 * @param error May be NULL; on failure, says why.
 * @return #TB_RHI_OK; otherwise why there is no renderer: no backend, no shader compiler for it,
 * or no swap chain.
 */
TB_API tb_rhi_result tb_renderer_create(const tb_renderer_options *options, tb_renderer **renderer,
                                        tb_rhi_error *error);

/** @brief Destroy a renderer, waiting for the GPU. NULL is ignored.
 * @param renderer The renderer, or NULL to do nothing. */
TB_API void tb_renderer_destroy(tb_renderer *renderer);

/**
 * @brief Recover a reported device loss on a supported backend and restore renderer-owned assets.
 * @param renderer Required, between frames. Release additional caller-owned swap chains first.
 * @param error Optional reason for failure.
 * @return #TB_RHI_OK when drawing can resume; #TB_RHI_UNAVAILABLE on a backend without device
 * recovery; #TB_RHI_SYSTEM_ERROR when no loss was reported; otherwise why the device or the
 * renderer's assets could not be made again. After failure, retry recovery or destroy the
 * renderer. Meshes, images, materials, texture handles and bindless indices stay valid. The caller
 * must re-upload any raw RHI data it owns, including textures borrowed by a material.
 * @par Threading Stage-owned. Call on the presentation thread with exclusive device access.
 */
TB_API tb_rhi_result tb_renderer_recover_device(tb_renderer *renderer, tb_rhi_error *error);

/**
 * @brief Stage the renderer's persistent scene resources on an independent destination device.
 * @param renderer Active renderer between frames, with exclusive access to scene and device.
 * @param options Destination device and descriptor heap sizes.
 * @param library Cooked destination shader library for regenerating mipmaps. NULL uses the
 * active library on the same backend. A scene without mipmaps requires no library.
 * @param staged Receives the owned device on success or NULL on failure. Mesh buffers, owned
 * material textures, canvas images and scene samplers use their original handles and indices.
 * Uploads complete before return. Destroy the staged device with tb_rhi_device_destroy().
 * @param error Optional destination allocation, shader or upload diagnostic.
 * @return #TB_RHI_OK or a staging error. The active renderer keeps its device and window.
 * Frame targets, swap chains and caller-owned raw resources are outside this snapshot.
 * @par Threading Stage-owned. Call on the presentation thread.
 */
TB_API tb_rhi_result tb_renderer_stage_resources(tb_renderer *renderer,
                                                 const tb_rhi_device_options *options,
                                                 const struct tb_shader_library *library,
                                                 tb_rhi_device **staged, tb_rhi_error *error);

/**
 * @brief Switch devices between frames, preserving renderer-owned scene handles and indices.
 * @param renderer Active presenting renderer. Release extra swap chains and caller-owned raw
 * resources first. Reacquire the device and render graph after success.
 * @param options Explicit destination backend and adapter.
 * @param shaders VFS containing the destination's cooked shader library.
 * @param error Optional diagnostic for allocation, shader lookup, upload or window attachment.
 * @return #TB_RHI_OK once the new device owns the window. A failed switch keeps the old
 * device and scene. If its window is temporarily unavailable, begin_frame retries attachment.
 * @par Threading Stage-owned. Call on the presentation thread with exclusive device access.
 */
TB_API tb_rhi_result tb_renderer_switch_device(tb_renderer *renderer,
                                               const tb_rhi_device_options *options,
                                               struct tb_vfs *shaders, tb_rhi_error *error);

/** @brief A change of the graphics device that tb_renderer_check_device()
 * makes, as a game may make it while it runs. */
typedef enum tb_renderer_device_change
{
    /** The device made again on its adapter (tb_rhi_device_recreate()). */
    TB_RENDERER_DEVICE_RECREATE,
    /** A switch to another backend, a frame drawn there, and a switch back
     * (tb_renderer_switch_device()). */
    TB_RENDERER_DEVICE_SWITCH,
    /** The scene's resources staged on a second device, after a destination
     * too small for them is refused (tb_renderer_stage_resources()). */
    TB_RENDERER_DEVICE_STAGE,
    /** The device reported lost, then recovered from the scene's CPU data
     * (tb_renderer_recover_device()). */
    TB_RENDERER_DEVICE_LOSE
} tb_renderer_device_change;

/** @brief Draw one whole frame, from tb_renderer_begin_frame() to
 * tb_renderer_end_frame(), as the game draws it. Returns false when no frame
 * was drawn. */
typedef bool tb_renderer_draw_frame(void *user);

/** @brief What tb_renderer_check_device() does. Each pointer is borrowed
 * for the call. */
typedef struct tb_renderer_device_check
{
    tb_renderer_device_change change; /**< The change made. */
    /** The device a switch or a stage makes: its adapter, and for a switch
     * its backend, the destination. */
    tb_rhi_device_options device;
    struct tb_vfs *shaders;       /**< A switch's shader libraries (tb_renderer_switch_device()). */
    tb_renderer_draw_frame *draw; /**< Required: draws the frame compared. */
    void *user;                   /**< Given to `draw`. */
} tb_renderer_device_check;

/** @brief What tb_renderer_check_device() found. Pixels are compared a
 * channel at a time; a pixel "changed" when a channel differs by over 4. */
typedef struct tb_renderer_device_report
{
    uint64_t before; /**< The hash of the frame before the change (tb_hash_bytes()). */
    uint64_t after;  /**< The hash of the frame after it. */
    size_t pixels;   /**< Pixels compared; 0 when the frames' sizes differ. */
    size_t changed;  /**< Pixels that changed between before and after. */
    uint64_t error;  /**< The sum of every channel's difference. */
    /** A switch's frame drawn by the destination backend: its hash, its
     * pixels that changed from the frame before, the sum of their channels'
     * differences, and whether the destination rasterizes on the CPU. */
    uint64_t switched;
    size_t switched_changed;
    uint64_t switched_error;
    bool switched_software;
    /** The destination's frame is near the first: at most one pixel in two
     * hundred changed, and an average error of at most 4 a pixel. Backends
     * draw the same scene with small differences, so it is reported for the
     * caller to judge, and does not fail the check. */
    bool switched_near;
    /** The frames were compared with a tolerance: a switch back to OpenGL on
     * a software rasterizer, whose draws vary even on one context, may
     * change at most a pixel in ten thousand and an error of a fifth of the
     * pixels. Otherwise they match when no pixel changed, and every channel's
     * difference summed is at most one for each hundred thousand pixels, which
     * is a GPU's rounding; a small frame must be equal. */
    bool tolerant;
    bool matches; /**< The frame after is the frame before, as `tolerant` says. */
} tb_renderer_device_report;

/**
 * @brief Prove that a change of the graphics device keeps what the renderer
 * draws: draw a frame, make the change, draw it again, and compare the
 * two, as the engine's tests do on every backend. A switch also draws a
 * frame with the destination backend, and reports how near it is to the
 * first (tb_renderer_device_report::switched_near).
 *
 * Temporal anti-aliasing is off for the frames compared, which must be the
 * same scene at the same time; the renderer's quality is as it was after.
 * @param renderer Required, between frames.
 * @param check Required.
 * @param report Required; filled as far as the check went.
 * @param error Optional; says why on failure.
 * @return #TB_RHI_OK when every change was made and every frame drawn, the
 * report then saying whether they match; otherwise the failure of the
 * change, or #TB_RHI_UNAVAILABLE when a frame was not drawn or captured,
 * or a stage's too-small destination was not refused.
 * @par Threading Stage-owned. Call on the presentation thread with exclusive device access.
 */
TB_API tb_rhi_result tb_renderer_check_device(tb_renderer *renderer,
                                              const tb_renderer_device_check *check,
                                              tb_renderer_device_report *report,
                                              tb_rhi_error *error);

/** @brief The renderer's device, for what draws through the RHI itself.
 * @param renderer Required.
 * @return The device, the renderer's; never NULL. Valid until the renderer is destroyed or moves
 * to another device (tb_renderer_switch_device()). */
TB_API tb_rhi_device *tb_renderer_device(tb_renderer *renderer);

/**
 * @brief The size of the frames in pixels: the window's, as of the last
 * tb_renderer_begin_frame() that drew, or the renderer's creation.
 * @param renderer Required.
 * @param width Required; receives the pixels across.
 * @param height Required; receives the pixels down.
 */
TB_API void tb_renderer_size(const tb_renderer *renderer, uint32_t *width, uint32_t *height);

/**
 * @brief The render graph the renderer records its frames through: for
 * tb_render_graph_dump(), to see the last frame's passes and barriers.
 * @param renderer Required.
 * @return The renderer's; never NULL. Valid until the renderer is destroyed or moves to another
 * device (tb_renderer_switch_device()). Read it outside a frame, on the thread that renders.
 */
TB_API const struct tb_render_graph *tb_renderer_graph(const tb_renderer *renderer);

/** @brief Wait for the display's refresh from the next frame on, or not.
 * @param renderer Required.
 * @param vsync true to wait. */
TB_API void tb_renderer_set_vsync(tb_renderer *renderer, bool vsync);

/**
 * @brief Place the 3D scene by a display policy from now on: the viewport
 * of each frame follows from it, the frame's size, the display's scale, and
 * the player's aspect ratio. A renderer begins with
 * #TB_VIEWPORT_POLICY_LOGICAL, whose viewport is the whole frame; an app
 * gives the policy its settings describe (tb_viewport_policy_from_settings()).
 *
 * In the viewport render mode, the 3D scene, its debug lines, and what the
 * canvas draws in views of the viewport's target are drawn into that
 * target, a pixel a unit, which is then upscaled into the viewport; what
 * the canvas draws in views of the frame is drawn over it, at the frame's
 * pixels. A device without bindless resources draws the canvas mode
 * instead, which the renderer logs once.
 *
 * @param renderer Required.
 * @param policy Required; copied.
 * @param aspect_ratio The player's, width over height, from
 * tb_viewport_aspect_ratio_from_settings(); 0 for none.
 */
TB_API void tb_renderer_set_viewport_policy(tb_renderer *renderer, const tb_viewport_policy *policy,
                                            float aspect_ratio);

/** @brief The display policy in use (tb_renderer_set_viewport_policy()).
 * @param renderer Required.
 * @param policy Required; receives it. */
TB_API void tb_renderer_viewport_policy(const tb_renderer *renderer, tb_viewport_policy *policy);

/**
 * @brief The viewport: where the 3D scene is drawn, and where an app's units
 * are, for the canvas (tb_canvas_view_viewport()), the GUI
 * (tb_gui_set_viewport()) and the mouse. Of the frame's size as of the last
 * tb_renderer_begin_frame() that drew, or the renderer's creation, and the
 * policy set since. Its target is of the size the device makes, and none
 * where the device draws the viewport render mode as the canvas mode.
 * @param renderer Required.
 * @return The viewport, by value.
 */
TB_API tb_viewport tb_renderer_viewport(const tb_renderer *renderer);

/**
 * @brief Place the camera's picture in a rectangle of the viewport from the
 * frame being drawn on, in the viewport's units: the 3D scene, its sky and
 * its labels are projected so that the camera sees through the rectangle,
 * at the rectangle's aspect and the camera's own vertical extent. The scene
 * is still drawn over the whole viewport: what is outside the rectangle is
 * for the caller to cover, as an interface's panels cover it around a
 * surface widget (badger/gui.h). A renderer begins without one.
 * @param renderer Required.
 * @param x The rectangle's left edge, in the viewport's units.
 * @param y Its top edge.
 * @param width Units across; 0 or less, as `height`, for the whole
 * viewport again.
 * @param height Units down; 0 or less, as `width`, for the whole viewport again.
 */
TB_API void tb_renderer_set_camera_rect(tb_renderer *renderer, float x, float y, float width,
                                        float height);

/**
 * @brief The rectangle tb_renderer_set_camera_rect() set, as fractions of
 * the viewport; `{0, 0, 1, 1}` when there is none.
 * @param renderer Required.
 * @return The rectangle, by value.
 */
TB_API tb_camera_rect tb_renderer_camera_rect(const tb_renderer *renderer);

/**
 * @brief Ask for a quality from the next frame on. The renderer takes what
 * its profile allows of it (tb_renderer_quality_of()); a change of the
 * render scale or of temporal anti-aliasing starts its history again.
 * @param renderer Required.
 * @param quality Required; copied. A render scale from 0.25 to 2, and at
 * least one light.
 */
TB_API void tb_renderer_set_quality(tb_renderer *renderer, const tb_renderer_quality *quality);

/**
 * @brief The quality the renderer draws with: what was asked, within what
 * its profile allows.
 * @param renderer Required.
 * @param quality Required; receives it.
 */
TB_API void tb_renderer_quality_of(const tb_renderer *renderer, tb_renderer_quality *quality);

/**
 * @brief Set how bright the scene is shown, from the next frame until it is set again.
 * The canvas, the debug lines and the bars beside the viewport are not exposed.
 * An automatic exposure starts right for the first frame it is on, and for the first
 * after tb_renderer_camera_cut(), and follows the scene from there by the clock.
 * @param renderer Required.
 * @param exposure Copied; NULL for #TB_RENDERER_EXPOSURE_INIT. Of no effect without
 * bindless resources, where the scene is drawn as it is.
 * @par Threading Stage-owned. Call on the presentation thread.
 */
TB_API void tb_renderer_set_exposure(tb_renderer *renderer, const tb_renderer_exposure *exposure);

/**
 * @brief The exposure as it was set: not what an automatic one found.
 * @param renderer Required.
 * @param exposure Required; receives it.
 * @par Threading Stage-owned. Call on the presentation thread.
 */
TB_API void tb_renderer_exposure_of(const tb_renderer *renderer, tb_renderer_exposure *exposure);

/**
 * @brief Give a renderer an upscaler, for tb_renderer_quality::upscaler to
 * name. It starts when a frame first asks for it, which takes a moment, and
 * is kept until another is asked for or the renderer goes.
 *
 * The primitive is the upscaler itself (badger/upscaler.h).
 * @param renderer Required.
 * @param upscaler Required, its fields too; borrowed for the renderer's life.
 * @return false, adding nothing, when it has one of that name or
 * #TB_RENDERER_MAX_UPSCALERS already, or the name is #TB_UPSCALER_AUTOMATIC.
 * @par Threading Stage-owned: the thread that draws, outside a frame.
 */
TB_API bool tb_renderer_add_upscaler(tb_renderer *renderer, const tb_upscaler *upscaler);

/**
 * @brief The upscalers a renderer was given, in the order they came.
 * @param renderer Required.
 * @param[out] upscalers Receives up to `capacity`, borrowed; may be NULL at 0.
 * @param capacity How many `upscalers` holds.
 * @return How many there are.
 * @par Threading Stage-owned: the thread that draws.
 */
TB_API size_t tb_renderer_upscalers(const tb_renderer *renderer, const tb_upscaler **upscalers,
                                    size_t capacity);

/**
 * @brief Whether an upscaler could run here, found without starting it: what
 * an options menu asks before it offers one.
 * @param renderer Required.
 * @param name Required; the upscaler's.
 * @param[out] error Receives why not, or nothing; may be NULL.
 * @return Whether it could; false for a name the renderer was not given.
 * @par Threading Stage-owned: the thread that draws, outside a frame.
 */
TB_API bool tb_renderer_upscaler_available(const tb_renderer *renderer, const char *name,
                                           tb_upscaler_error *error);

/**
 * @brief Which upscaler #TB_UPSCALER_AUTOMATIC would ask for here, found without
 * starting one: what an options menu names beside that choice.
 *
 * The primitive is tb_renderer_upscaler_available(), of each.
 * @param renderer Required.
 * @return The first the renderer was given that could run, borrowed; NULL for the
 * engine's own. One that turns out not to start is passed over when it is asked
 * for, which tb_renderer_upscaler_status_of() tells.
 * @par Threading Stage-owned: the thread that draws, outside a frame.
 */
TB_API const tb_upscaler *tb_renderer_upscaler_automatic(const tb_renderer *renderer);

/**
 * @brief Which upscaler drew the last frame, and why the one asked for did
 * not, which the renderer also logs once.
 * @param renderer Required.
 * @param[out] status Required; receives it.
 * @par Threading Stage-owned: the thread that draws.
 */
TB_API void tb_renderer_upscaler_status_of(const tb_renderer *renderer,
                                           tb_renderer_upscaler_status *status);

/**
 * @brief Give a renderer a latency reducer, to run in place of its own pacing
 * where it can. The first given that runs here is started when a frame first
 * asks for low latency, and kept while the device is.
 *
 * The primitive is the reducer itself (badger/latency.h).
 * @param renderer Required.
 * @param reducer Required, its fields too; borrowed for the renderer's life.
 * @return false, adding nothing, when it has one of that name or
 * #TB_RENDERER_MAX_LATENCY_REDUCERS already.
 * @par Threading Stage-owned: the thread that draws, outside a frame, before
 * low latency is first asked for.
 */
TB_API bool tb_renderer_add_latency_reducer(tb_renderer *renderer,
                                            const tb_latency_reducer *reducer);

/**
 * @brief Whether a latency reducer the renderer was given could run here, found
 * without starting it: what an options menu asks before it offers
 * #TB_LATENCY_BOOST, which the engine's own pacing has nothing more for.
 * @param renderer Required.
 * @param[out] error Receives why the last of them could not, or nothing; may be
 * NULL.
 * @return Whether one could.
 * @par Threading Stage-owned: the thread that draws, outside a frame.
 */
TB_API bool tb_renderer_latency_reducer_available(const tb_renderer *renderer,
                                                  tb_latency_error *error);

/**
 * @brief Shorten the wait from input to its frame, from the next frame on. A
 * renderer begins with #TB_LATENCY_OFF.
 *
 * It takes a program that calls tb_renderer_wait_for_input() before it reads
 * its input, as the game loop's `begin` lets it.
 * @param renderer Required.
 * @param mode How hard to work for it.
 * @par Threading Stage-owned: the thread that draws.
 */
TB_API void tb_renderer_set_latency(tb_renderer *renderer, tb_latency_mode mode);

/**
 * @brief Give a renderer a way to show frames between those it renders. The
 * first of them that runs on its device is started when generation is first
 * asked for (tb_renderer_set_frame_generation()), and stopped when it no
 * longer is.
 *
 * The primitive is the generator itself (badger/frame_generator.h).
 * @param renderer Required.
 * @param generator Required, its fields too; borrowed for the renderer's life.
 * @return false, adding nothing, when it has one of that name or
 * #TB_RENDERER_MAX_FRAME_GENERATORS already.
 * @par Threading Stage-owned: the thread that draws, outside a frame, before
 * generation is first asked for.
 */
TB_API bool tb_renderer_add_frame_generator(tb_renderer *renderer,
                                            const tb_frame_generator *generator);

/**
 * @brief The most frames that can be shown between two rendered ones here, for
 * an options menu to offer no more.
 *
 * It is found without starting a generator, which alone knows its number: until
 * one has generated on this device, a generator that could run counts as one
 * that makes 1, and from then on it is what the generator said.
 * @param renderer Required.
 * @param[out] error Receives why none can, or nothing; may be NULL.
 * @return How many; 0 where no generator the renderer was given could run.
 * @par Threading Stage-owned: the thread that draws, outside a frame.
 */
TB_API uint32_t tb_renderer_frame_generation_most(const tb_renderer *renderer,
                                                  tb_frame_generator_error *error);

/**
 * @brief Show generated frames between the rendered ones, from the next frame
 * on. A renderer begins with #TB_FRAME_GENERATION_OFF.
 *
 * Turning it on and off makes the window's swap chain again, which takes a
 * moment: for a menu or a pause, call tb_renderer_hold_frame_generation().
 * Low latency is on while a generator runs, whatever tb_renderer_set_latency()
 * was given. The renderer makes no frames, and tb_renderer_generation_status
 * says so, while the window changes size, without temporal anti-aliasing or an
 * upscaler, and in the viewport render mode.
 * @param renderer Required.
 * @param mode How many frames to show for each rendered; more than the
 * generator can is as many as it can.
 * @par Threading Stage-owned: the thread that draws.
 */
TB_API void tb_renderer_set_frame_generation(tb_renderer *renderer, tb_frame_generation mode);

/**
 * @brief The frame generation the engine's settings describe:
 * `graphics.frame_generation`.
 * @param engine Required; the engine's settings.
 * @return The mode.
 * @par Threading Thread-safe, as reading settings is.
 */
TB_API tb_frame_generation
tb_renderer_frame_generation_from_settings(const struct tb_engine_settings *engine);

/**
 * @brief Show no generated frames before one frame: the one being made, or the
 * next where none is. Call it in every frame of a menu that covers the scene,
 * a pause, a loading screen or a film, where there is nothing to make them of.
 *
 * What generates is kept, so that it goes on at once in the first frame this
 * is not called in. The application runner and the studio call it while their
 * game is paused.
 * @param renderer Required.
 * @par Threading Stage-owned: the thread that draws.
 */
TB_API void tb_renderer_hold_frame_generation(tb_renderer *renderer);

/**
 * @brief What generates frames, why it does not, and how many were shown.
 * @param renderer Required.
 * @param[out] status Required; receives it.
 * @par Threading Stage-owned: the thread that draws.
 */
TB_API void tb_renderer_generation_status_of(const tb_renderer *renderer,
                                             tb_renderer_generation_status *status);

/**
 * @brief Show frames in high dynamic range, from the next one on, while the
 * window is on a display that is in such a mode; elsewhere they are shown in
 * standard range, and tb_renderer_hdr_output_status_of() says why. A renderer
 * begins without.
 *
 * The scene is tone mapped up to the display's peak in place of white, and is the
 * same as in standard range up to half of white. The canvas looks as it does
 * there, its white at `output->white`. Turning it on and off makes the window's
 * swap chain again, which takes a moment. tb_renderer_captured() gives standard
 * range all the same: what is brighter than white is white in it.
 *
 * The primitives are tb_rhi_display_of() and #TB_RHI_COLOR_SPACE_HDR10
 * (badger/rhi.h).
 * @param renderer Required.
 * @param output Required; copied. Its nits are 0 or more.
 * @par Threading Stage-owned: the thread that draws, outside a frame.
 */
TB_API void tb_renderer_set_hdr_output(tb_renderer *renderer, const tb_renderer_hdr_output *output);

/**
 * @brief Whether frames are shown in high dynamic range, and why not.
 * @param renderer Required.
 * @param[out] status Required; receives it.
 * @par Threading Stage-owned: the thread that draws.
 */
TB_API void tb_renderer_hdr_output_status_of(const tb_renderer *renderer,
                                             tb_renderer_hdr_output_status *status);

/**
 * @brief Whether the display the window is on now would show high dynamic range,
 * were it asked for: for a menu that offers it.
 * @param renderer Required.
 * @return Whether it would.
 * @par Threading Stage-owned: the thread that draws.
 */
TB_API bool tb_renderer_hdr_output_available(const tb_renderer *renderer);

/**
 * @brief The high dynamic range output the engine's settings describe:
 * `display.hdr`, `display.hdr_white` and `display.hdr_peak`.
 * @param engine Required; the engine's settings.
 * @param[out] output Required; receives it, for tb_renderer_set_hdr_output().
 * @par Threading Thread-safe, as reading settings is.
 */
TB_API void tb_renderer_hdr_output_from_settings(const struct tb_engine_settings *engine,
                                                 tb_renderer_hdr_output *output);

/**
 * @brief The latency mode the engine's settings describe:
 * `graphics.low_latency`.
 * @param engine Required; the engine's settings.
 * @return The mode.
 * @par Threading Thread-safe, as reading settings is.
 */
TB_API tb_latency_mode tb_renderer_latency_from_settings(const struct tb_engine_settings *engine);

/**
 * @brief Begin a frame: with low latency on, wait until the GPU is about to be
 * free for it. Call it once a frame, before the frame's input is read, and
 * read the input as it returns.
 *
 * A program that never calls it is not held back by the engine's own pacing:
 * its frames begin with tb_renderer_begin_frame(), when their input was read
 * already.
 * @param renderer Required, outside a frame.
 * @par Threading Stage-owned: the thread that draws.
 */
TB_API void tb_renderer_wait_for_input(tb_renderer *renderer);

/**
 * @brief What shortens the wait from input to its frame, and how long it is.
 * @param renderer Required.
 * @param[out] status Required; receives it.
 * @par Threading Stage-owned: the thread that draws.
 */
TB_API void tb_renderer_latency_status_of(const tb_renderer *renderer,
                                          tb_renderer_latency_status *status);

/**
 * @brief What the renderer can draw: its profile, what the profile allows,
 * and why it is low, which the renderer also logs when it is made.
 * @param renderer Required.
 * @param capabilities Required; receives them.
 */
TB_API void tb_renderer_capabilities_of(const tb_renderer *renderer,
                                        tb_renderer_capabilities *capabilities);

/**
 * @brief The size the scene renders at, in pixels: the viewport's times the
 * render scale in effect, at least 1, or what an upscaler asks for. As of the last
 * tb_renderer_begin_frame() that drew, or the renderer's creation.
 * @param renderer Required.
 * @param width Required; receives the pixels across.
 * @param height Required; receives the pixels down.
 */
TB_API void tb_renderer_render_size(const tb_renderer *renderer, uint32_t *width, uint32_t *height);

/**
 * @brief Say that the next frame does not follow from the last: a cut to
 * another camera, or a teleport. Temporal anti-aliasing then forgets its
 * history, which would otherwise ghost, and an automatic exposure is right at
 * once. A change of the viewport's size, of
 * the render scale or of the camera's projection forgets it by itself.
 * @param renderer Required.
 */
TB_API void tb_renderer_camera_cut(tb_renderer *renderer);

/**
 * @brief The quality the engine's settings describe, as Unreal's
 * scalability groups set renderer values: the render scale from
 * `graphics.upscaler_mode` (native 1, quality 2/3, balanced 0.58,
 * performance 1/2, ultra_performance 1/3, custom `graphics.render_scale`);
 * temporal anti-aliasing when it upsamples or `graphics.anti_aliasing` is
 * taa; lights from `graphics.light_quality` (16, 64, 256, 1024);
 * reflections unless `graphics.reflection_quality` is low, with more
 * places looked at at each level above it; and ambient
 * occlusion unless `graphics.directional_occlusion_quality` is low.
 * @param engine Required; the engine's settings.
 * @param quality Required; receives the quality.
 * @par Threading Thread-safe, as reading settings is.
 */
TB_API void tb_renderer_quality_from_settings(const struct tb_engine_settings *engine,
                                              tb_renderer_quality *quality);

/**
 * @brief Begin a frame seen through a camera.
 * @param renderer Required; outside a frame: the frame before was ended.
 * @param camera Required; copied.
 * @param clear The color behind everything in the viewport; the bars beside
 * it are the policy's color.
 * @return true to draw the frame and end it; false when the window shows
 * nothing or the device was lost. On false, skip the frame. A wait for submission
 * zero distinguishes device loss from a minimized window.
 */
TB_API bool tb_renderer_begin_frame(tb_renderer *renderer, const tb_camera *camera, tb_vec4 clear);

/**
 * @brief The clear color that shows as a color given: what to pass
 * tb_renderer_begin_frame() for the ground behind everything to be that
 * color on the screen, as an interface's colors are.
 *
 * A frame's clear is a color of the scene, as a camera's background is in
 * Unity and Godot: the output transform that lights the scene (exposure,
 * the ACES filmic curve, sRGB's encoding) changes it as it changes the sky.
 * This is that transform's inverse, for the path the renderer draws by: a
 * renderer without bindless resources clears its output directly, and the
 * color is given back unchanged. A GUI's look's window color passed through
 * it is the GUI's ground exactly, to the rounding of the output's 8 bits;
 * the application runner and the studio clear so.
 *
 * It takes the stops of tb_renderer_set_exposure() into account, and not those an
 * automatic exposure finds from the scene, which only the GPU knows.
 *
 * @param renderer Required.
 * @param display The color wanted on the screen, as a GUI's colors are
 * written: sRGB-encoded red, green and blue from 0 to 1, each clamped to
 * that range. Its alpha is given back as it is.
 * @return The clear color, linear and in the scene's units.
 * @par Threading Thread-safe while no thread sets the exposure.
 */
TB_API tb_vec4 tb_renderer_display_clear(const tb_renderer *renderer, tb_vec4 display);

/**
 * @brief End the frame: record what was drawn, and show it.
 * @param renderer Required; inside a frame, one that tb_renderer_begin_frame() returned true for.
 * @return #TB_RHI_OK; #TB_RHI_DEVICE_LOST; or #TB_RHI_OUT_OF_MEMORY when the backend could not
 * finish recording the frame (tb_rhi_submit()), which then is not shown.
 */
TB_API tb_rhi_result tb_renderer_end_frame(tb_renderer *renderer);

/**
 * @brief Save the next frame's pixels when it ends, for tests and
 * screenshots: tb_renderer_captured() gives them after.
 * @param renderer Required.
 */
TB_API void tb_renderer_capture_next_frame(tb_renderer *renderer);

/**
 * @brief The pixels the last captured frame ended with: BGRA, 8 bits each,
 * rows from the top, `width * 4` bytes apart.
 * @param renderer Required.
 * @param width Required; receives the width in pixels, 0 if none was captured.
 * @param height Required; receives the height in pixels.
 * @return The pixels, owned by the renderer, good until the next capture or
 * its destruction; NULL if none was captured.
 */
TB_API const uint8_t *tb_renderer_captured(const tb_renderer *renderer, uint32_t *width,
                                           uint32_t *height);

/** @brief A vertex of a mesh. */
typedef struct tb_mesh_vertex
{
    tb_vec3 position; /**< In the mesh's space. */
    tb_vec3 normal;   /**< Unit length, outward. */
    tb_vec2 uv;       /**< Texture coordinates. */
} tb_mesh_vertex;

/** @brief Shapes the renderer generates. Each fits in a unit box centered
 * on the origin, its normals outward, its triangles counter-clockwise seen
 * from outside. */
typedef enum tb_mesh_shape
{
    TB_MESH_CUBE,     /**< A cube of side 1, each face with its own normals. */
    TB_MESH_PLANE,    /**< A square of side 1 in XZ, facing +Y. */
    TB_MESH_SPHERE,   /**< A sphere of diameter 1. */
    TB_MESH_CYLINDER, /**< A capped cylinder of diameter 1 along Y. */
    TB_MESH_CONE,     /**< A capped cone of diameter 1 along Y, its tip up. */
    TB_MESH_TORUS,    /**< A torus of diameter 1 around Y, its tube 0.25 across. */
    TB_MESH_CAPSULE   /**< A capsule of diameter 0.5 and height 1 along Y. */
} tb_mesh_shape;

/**
 * @brief Make a mesh from triangles.
 * @param renderer Required.
 * @param vertices Required; `vertex_count` of them; copied.
 * @param vertex_count How many vertices; more than 0.
 * @param indices Required; `index_count` of them, three to a triangle,
 * counter-clockwise seen from its front; copied.
 * @param index_count How many indices; a multiple of 3, more than 0.
 * @return The mesh, the caller's to destroy with tb_mesh_destroy(); never NULL.
 * @par Errors Running out of memory ends the process.
 */
TB_API tb_mesh *tb_mesh_create(tb_renderer *renderer, const tb_mesh_vertex *vertices,
                               size_t vertex_count, const uint32_t *indices, size_t index_count);

/** @brief The most levels of detail a mesh has, the full mesh among them. */
#define TB_MESH_MAX_LEVELS 8u

/** @brief A level of detail of a mesh: triangles between the mesh's vertices, and how much
 * they leave out. */
typedef struct tb_mesh_level
{
    const uint32_t *indices; /**< Three to a triangle, counter-clockwise seen from its front. */
    size_t index_count;      /**< A multiple of 3, more than 0. */
    /** How far what it shows is from the full mesh, in the mesh's space: how far the surface
     * moved, the texture slid on it, or the light on it is wrong. 0 for the full mesh. */
    float error;
} tb_mesh_level;

/**
 * @brief Make a mesh with levels of detail: far away, the renderer draws the coarsest whose
 * error is too small to see (tb_renderer_quality::mesh_error). tb_mesh_levels_make() makes
 * levels of a mesh.
 * @param renderer Required.
 * @param vertices Required; `vertex_count` of them, for every level; copied.
 * @param vertex_count How many vertices; more than 0.
 * @param levels Required; `level_count` of them, the full mesh first, then each with an error
 * no less than the one before; copied, their indices too.
 * @param level_count From 1 to #TB_MESH_MAX_LEVELS.
 * @return The mesh, the caller's to destroy with tb_mesh_destroy(); never NULL.
 * @par Errors Running out of memory ends the process.
 */
TB_API tb_mesh *tb_mesh_create_levels(tb_renderer *renderer, const tb_mesh_vertex *vertices,
                                      size_t vertex_count, const tb_mesh_level *levels,
                                      size_t level_count);

/**
 * @brief How many levels of detail a mesh has.
 * @param mesh Required.
 * @return 1 for the full mesh alone, or more.
 */
TB_API size_t tb_mesh_level_count(const tb_mesh *mesh);

/**
 * @brief Make a mesh of a shape.
 * @param renderer Required.
 * @param shape Which shape.
 * @param detail Segments around a round shape; 0 is 32. Any other count is
 * raised to at least 4 and, when odd, by one to the next even count. A cube
 * and a plane ignore it.
 * @return The mesh, the caller's to destroy with tb_mesh_destroy(); never NULL.
 * @par Errors Running out of memory ends the process.
 */
TB_API tb_mesh *tb_mesh_create_shape(tb_renderer *renderer, tb_mesh_shape shape, uint32_t detail);

/**
 * @brief Generate a shape's triangles without making a mesh, for a caller
 * that keeps its own.
 * @param shape Which shape.
 * @param detail As tb_mesh_create_shape().
 * @param[out] vertices Required; receives `*vertex_count` vertices from tb_malloc(), which the
 * caller frees with tb_free().
 * @param[out] vertex_count Required; receives how many vertices.
 * @param[out] indices Required; receives `*index_count` indices from tb_malloc(), which the caller
 * frees with tb_free().
 * @param[out] index_count Required; receives how many indices, three to a triangle.
 * @par Threading Thread-safe.
 */
TB_API void tb_mesh_generate(tb_mesh_shape shape, uint32_t detail, tb_mesh_vertex **vertices,
                             size_t *vertex_count, uint32_t **indices, size_t *index_count);

/** @brief Destroy a mesh. NULL is ignored.
 * @param renderer Required.
 * @param mesh The mesh, or NULL to do nothing. */
TB_API void tb_mesh_destroy(tb_renderer *renderer, tb_mesh *mesh);

/**
 * @brief Say what object the draws that follow are of, so that each is
 * matched with the same draw of the last frame and what moves is followed:
 * temporal anti-aliasing then finds where every pixel of it was, where a
 * draw of no object is taken to have moved with the camera alone.
 *
 * An object's draws of a frame are matched with those of the last in the
 * order they are made, each to one of the same mesh. An object is named once
 * a frame, before all of its draws, of whatever kind: meshes, skinned
 * meshes, or a model (badger/render_model.h).
 *
 * @code
 * tb_renderer_set_object(renderer, ship_id);
 * tb_renderer_draw_mesh(renderer, hull, transform, color);
 * tb_renderer_draw_mesh(renderer, turret, turret_transform, color);
 * tb_renderer_set_object(renderer, 0);
 * @endcode
 * @param renderer Required; inside a frame. Each frame begins with none.
 * @param object Any number the caller keeps for the object from frame to
 * frame, or 0 for none. An object that jumps is given a new one, or its
 * path across the view is taken for motion.
 */
TB_API void tb_renderer_set_object(tb_renderer *renderer, uint64_t object);

/** @brief How a mesh is shaded. */
typedef enum tb_mesh_shading
{
    TB_MESH_LIT, /**< Lit by the scene's lights and its ambient light. */
    TB_MESH_FLAT /**< Its color alone. */
} tb_mesh_shading;

/**
 * @brief Draw a mesh this frame. Draws of one mesh in one color, or with one material, are put
 * together wherever in the frame they are made, and what a view does not see is left out of
 * it: draw what is out of the camera's view too, where its shadow or its reflection may be in
 * it. Draws past what the frame's uploads hold, about 85,000, are left out.
 * @param renderer Required; inside a frame.
 * @param mesh Required.
 * @param transform From the mesh's space to the world's.
 * @param color Linear RGB and alpha; alpha below 1 is not blended yet.
 */
TB_API void tb_renderer_draw_mesh(tb_renderer *renderer, const tb_mesh *mesh, tb_mat4 transform,
                                  tb_vec4 color);

/** @brief Draw a mesh this frame, shaded as asked. As tb_renderer_draw_mesh().
 * @param renderer Required; inside a frame.
 * @param mesh Required.
 * @param transform From the mesh's space to the world's.
 * @param color Linear RGB and alpha.
 * @param shading Lit by the scene, or its color alone. */
TB_API void tb_renderer_draw_mesh_shaded(tb_renderer *renderer, const tb_mesh *mesh,
                                         tb_mat4 transform, tb_vec4 color, tb_mesh_shading shading);

/** @brief What a custom draw is given, inside the frame's pass of what is
 * drawn as it is after lighting, or, without bindless resources, its scene
 * pass. */
typedef struct tb_renderer_draw_context
{
    tb_rhi_device *device;     /**< The renderer's device. */
    tb_rhi_command_list *list; /**< To record into, inside the pass. */
    tb_mat4 view;              /**< The frame's camera's view. */
    tb_mat4 projection;        /**< Its projection, for the frame's aspect. */
    tb_mat4 clip;              /**< `projection * view`. */
    uint32_t width;            /**< The frame's size, in pixels. */
    uint32_t height;           /**< See `width`. */
    void *context;             /**< The caller's. */
} tb_renderer_draw_context;

/** @brief Records a custom draw. */
typedef void tb_renderer_draw_function(const tb_renderer_draw_context *draw);

/**
 * @brief Record a draw of the caller's own in this frame, after the meshes
 * are lit and before the sky and the debug lines: what draws through the
 * RHI itself with pipelines of tb_renderer_target_formats(). Its colors
 * are light, in linear HDR, which the output transform maps as the
 * scene's; it tests and writes the scene's depth.
 * @param renderer Required; inside a frame.
 * @param draw Required; called once, while the frame ends.
 * @param context Given to `draw`.
 */
TB_API void tb_renderer_draw_custom(tb_renderer *renderer, tb_renderer_draw_function *draw,
                                    void *context);

/**
 * @brief The formats of the targets custom draws draw into, which their
 * pipelines use: the scene's light (#TB_RHI_FORMAT_R16G16B16A16_FLOAT) in
 * the raster lighting mode, else the swap chain's; and depth, which is
 * reversed: clear to 0, keep what is greater.
 * @param renderer Required.
 * @param color Required; receives the color target's format.
 * @param depth Required; receives the depth target's format.
 */
TB_API void tb_renderer_target_formats(const tb_renderer *renderer, tb_rhi_format *color,
                                       tb_rhi_format *depth);

/** @brief Debug drawing over everything, not hidden by what is nearer. */
#define TB_DEBUG_ON_TOP 1u

/** @brief A line from `a` to `b` this frame.
 * @param renderer Required.
 * @param a Where it starts, in the world.
 * @param b Where it ends.
 * @param color Linear RGB and alpha.
 * @param flags 0, or #TB_DEBUG_ON_TOP.
 * @par Threading Thread-safe. */
TB_API void tb_debug_line(tb_renderer *renderer, tb_vec3 a, tb_vec3 b, tb_vec4 color,
                          unsigned flags);

/** @brief The edges of a box, `half_extents` from its center along each
 * axis, turned by `transform` (the identity for one aligned to the world).
 * @param renderer Required.
 * @param transform From the box's space to the world's.
 * @param half_extents Half its size along each of its axes.
 * @param color Linear RGB and alpha.
 * @param flags 0, or #TB_DEBUG_ON_TOP.
 * @par Threading Thread-safe. */
TB_API void tb_debug_box(tb_renderer *renderer, tb_mat4 transform, tb_vec3 half_extents,
                         tb_vec4 color, unsigned flags);

/** @brief A sphere, as three circles around its axes.
 * @param renderer Required.
 * @param center Its center, in the world.
 * @param radius World units.
 * @param color Linear RGB and alpha.
 * @param flags 0, or #TB_DEBUG_ON_TOP.
 * @par Threading Thread-safe. */
TB_API void tb_debug_sphere(tb_renderer *renderer, tb_vec3 center, float radius, tb_vec4 color,
                            unsigned flags);

/** @brief A square grid in XZ around `center`, `size` across, of
 * `divisions` cells a side.
 * @param renderer Required.
 * @param center Its middle, in the world.
 * @param size World units across.
 * @param divisions Cells a side; more than 0.
 * @param color Linear RGB and alpha.
 * @param flags 0, or #TB_DEBUG_ON_TOP.
 * @par Threading Thread-safe. */
TB_API void tb_debug_grid(tb_renderer *renderer, tb_vec3 center, float size, uint32_t divisions,
                          tb_vec4 color, unsigned flags);

/** @brief The axes of a transform, `size` long: X red, Y green, Z blue.
 * @param renderer Required.
 * @param transform Whose axes; its origin is where they meet.
 * @param size How long each axis is drawn, in the transform's units.
 * @param flags 0, or #TB_DEBUG_ON_TOP.
 * @par Threading Thread-safe. */
TB_API void tb_debug_axes(tb_renderer *renderer, tb_mat4 transform, float size, unsigned flags);

/** @brief An arrow from `from` to `to`, its head a fifth of its length.
 * @param renderer Required.
 * @param from Where it starts, in the world.
 * @param to Where its head points.
 * @param color Linear RGB and alpha.
 * @param flags 0, or #TB_DEBUG_ON_TOP.
 * @par Threading Thread-safe. */
TB_API void tb_debug_arrow(tb_renderer *renderer, tb_vec3 from, tb_vec3 to, tb_vec4 color,
                           unsigned flags);

/**
 * @brief Choose the font labels are drawn in (tb_debug_text()). Until one
 * is chosen, labels are drawn at 14 units in the font of the UI role of the
 * engine's font catalog, opened the first time a label is drawn; in a
 * build that carries no fonts, they are not drawn.
 * @param renderer Required.
 * @param font Open while the renderer draws with it; NULL for the default.
 * Call tb_canvas_forget_font() before closing it.
 * @param size Its size in the window's logical units to the em; more than 0.
 */
TB_API void tb_renderer_set_debug_font(tb_renderer *renderer, const struct tb_font *font,
                                       float size);

/** @brief A label at a point in the world this frame: text centered on
 * where the point is drawn, over everything, in the debug font. A point
 * behind the camera is not drawn.
 * @param renderer Required.
 * @param position Where in the world the label is centered.
 * @param text UTF-8; copied.
 * @param color Linear RGB and alpha.
 * @par Threading Thread-safe. */
TB_API void tb_debug_text(tb_renderer *renderer, tb_vec3 position, tb_text text, tb_vec4 color);

#endif
