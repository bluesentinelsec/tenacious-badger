/* The part of NVIDIA Streamline's binary interface the engine calls, declared
 * in C from its headers of release 2.14.16. Streamline is written for C++,
 * but what it exports is plain C: functions, structures that begin with a
 * tagged header, and references that are pointers. Nothing of it is linked:
 * the functions are found in sl.interposer.dll once it is loaded.
 *
 * Streamline's headers are under this license:
 *
 * Copyright (c) 2022-2025 NVIDIA CORPORATION. All rights reserved
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
 * SOFTWARE. */
#ifndef TB_STREAMLINE_ABI_H
#define TB_STREAMLINE_ABI_H

#include "badger/assert.h"
#include "badger/math.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* The version of the interface, which slInit() checks: 2.14.16. */
#define TB_SL_SDK_VERSION ((2ull << 48) | (14ull << 32) | (16ull << 16) | 0xFEDCull)

/* A float that was not given. */
#define TB_SL_INVALID_FLOAT 3.40282346638528859811704183484516925440e+38f

#define TB_SL_OK 0 /* sl::Result::eOk; every other but the last is an error */
#define TB_SL_WARN_OUT_OF_VIDEO_MEMORY 39
#define TB_SL_LOG_WARNING 1u
#define TB_SL_LOG_ERROR 2u
#define TB_SL_API_D3D12 1u
#define TB_SL_FEATURE_DLSS 0u
#define TB_SL_FEATURE_REFLEX 3u
#define TB_SL_FEATURE_PCL 4u /* how long input takes, as NVIDIA's tools measure it */
#define TB_SL_FEATURE_FRAME_GENERATION 1000u
#define TB_SL_FEATURE_RAY_RECONSTRUCTION 1001u

/* What an application asks of slInit(): to restore the command list's state
 * itself, to hook by hand, and to tag the resources of each frame. */
#define TB_SL_PREFERENCE_NO_STATE_TRACKING (1ull << 0)
#define TB_SL_PREFERENCE_MANUAL_HOOKING (1ull << 2)
#define TB_SL_PREFERENCE_TAG_BY_FRAME (1ull << 7)

/* Booleans of the constants and options: a char. */
#define TB_SL_FALSE 0
#define TB_SL_TRUE 1

typedef struct tb_sl_type
{
    uint32_t data1;
    uint16_t data2;
    uint16_t data3;
    uint8_t data4[8];
} tb_sl_type;

/* What every structure begins with. */
typedef struct tb_sl_base
{
    struct tb_sl_base *next;
    tb_sl_type type;
    size_t version;
} tb_sl_base;

typedef struct tb_sl_preferences
{
    tb_sl_base base;
    bool show_console;
    uint32_t log_level;
    const wchar_t **plugin_paths;
    uint32_t plugin_path_count;
    const wchar_t *log_path;
    void *allocate;
    void *release;
    void (*log)(uint32_t kind, const char *message);
    uint64_t flags;
    const uint32_t *features;
    uint32_t feature_count;
    uint32_t application;
    uint32_t engine; /* 0: one of its own */
    const char *engine_version;
    const char *project;
    uint32_t api;
} tb_sl_preferences;
#define TB_SL_PREFERENCES_BASE                                                                     \
    {NULL, {0x1ca10965u, 0xbf8eu, 0x432bu, {0x8d, 0xa1, 0x67, 0x16, 0xd8, 0x79, 0xfb, 0x14}}, 1}

typedef struct tb_sl_adapter
{
    tb_sl_base base;
    uint8_t *luid;
    uint32_t luid_size;
    void *vulkan;
} tb_sl_adapter;
#define TB_SL_ADAPTER_BASE                                                                         \
    {NULL, {0x0677315fu, 0xa746u, 0x4492u, {0x9f, 0x42, 0xcb, 0x61, 0x42, 0xc9, 0xc3, 0xd4}}, 1}

typedef struct tb_sl_viewport
{
    tb_sl_base base;
    uint32_t value;
} tb_sl_viewport;
#define TB_SL_VIEWPORT_BASE                                                                        \
    {NULL, {0x171b6435u, 0x9b3cu, 0x4fc8u, {0x99, 0x94, 0xfb, 0xe5, 0x25, 0x69, 0xaa, 0xa4}}, 1}

typedef struct tb_sl_resource
{
    tb_sl_base base;
    char type; /* 0: a texture */
    void *native;
    void *memory;
    void *view;
    uint32_t state;
    uint32_t width;
    uint32_t height;
    uint32_t format;
    uint32_t mip_levels;
    uint32_t array_layers;
    uint64_t address;
    uint32_t flags;
    uint32_t usage;
    uint32_t reserved;
} tb_sl_resource;
#define TB_SL_RESOURCE_BASE                                                                        \
    {NULL, {0x3a9d70cfu, 0x2418u, 0x4b72u, {0x83, 0x91, 0x13, 0xf8, 0x72, 0x1c, 0x72, 0x61}}, 1}

/* What a tagged resource is, and how long it stays as it is. */
#define TB_SL_BUFFER_DEPTH 0u
#define TB_SL_BUFFER_MOTION 1u
#define TB_SL_BUFFER_SCENE 2u /* what is shown, without the interface */
#define TB_SL_BUFFER_INPUT_COLOR 3u
#define TB_SL_BUFFER_OUTPUT_COLOR 4u
#define TB_SL_BUFFER_ALBEDO 7u
#define TB_SL_BUFFER_SPECULAR_ALBEDO 8u
#define TB_SL_BUFFER_NORMAL_ROUGHNESS 14u
#define TB_SL_BUFFER_SPECULAR_DISTANCE 42u
#define TB_SL_BUFFER_SHOWN 53u /* the swap chain's; told of for its rectangle alone */
#define TB_SL_BUFFER_INTERFACE_OPACITY 69u
#define TB_SL_UNTIL_PRESENTED 1u
#define TB_SL_UNTIL_EVALUATED 2u

typedef struct tb_sl_tag
{
    tb_sl_base base;
    tb_sl_resource *resource;
    uint32_t buffer;
    uint32_t lifecycle;
    uint32_t top;
    uint32_t left;
    uint32_t width;
    uint32_t height;
} tb_sl_tag;
#define TB_SL_TAG_BASE                                                                             \
    {NULL, {0x4c6a5aadu, 0xb445u, 0x496cu, {0x87, 0xff, 0x1a, 0xf3, 0x84, 0x5b, 0xe6, 0x53}}, 1}

/* Matrices are rows for vectors on the left, which are the columns of ours
 * for vectors on the right: the same 16 floats in the same order. */
typedef struct tb_sl_constants
{
    tb_sl_base base;
    tb_mat4 view_to_clip;
    tb_mat4 clip_to_view;
    tb_mat4 clip_to_lens;
    tb_mat4 clip_to_previous;
    tb_mat4 previous_to_clip;
    tb_vec2 jitter;
    tb_vec2 motion_scale;
    tb_vec2 pinhole;
    tb_vec3 camera_position;
    tb_vec3 camera_up;
    tb_vec3 camera_right;
    tb_vec3 camera_forward;
    float near_plane;
    float far_plane;
    float field_of_view;
    float aspect_ratio;
    float motion_invalid;
    char depth_inverted;
    char camera_motion_included;
    char motion_3d;
    char reset;
    char orthographic;
    char motion_dilated;
    char motion_jittered;
    float minimum_relative_depth;
} tb_sl_constants;
#define TB_SL_CONSTANTS_BASE                                                                       \
    {NULL, {0xdcd35ad7u, 0x4e4au, 0x4badu, {0xa9, 0x0c, 0xe0, 0xc4, 0x9e, 0xb2, 0x3a, 0xfe}}, 2}

#define TB_SL_DLSS_MODE_PERFORMANCE 1u
#define TB_SL_DLSS_MODE_BALANCED 2u
#define TB_SL_DLSS_MODE_QUALITY 3u
#define TB_SL_DLSS_MODE_ULTRA_PERFORMANCE 4u
#define TB_SL_DLSS_MODE_DLAA 6u

typedef struct tb_sl_dlss_options
{
    tb_sl_base base;
    uint32_t mode;
    uint32_t output_width;
    uint32_t output_height;
    float sharpness;
    float pre_exposure;
    float exposure_scale;
    char hdr;
    char invert_x;
    char invert_y;
    uint32_t presets[6];
    char automatic_exposure;
    char alpha;
} tb_sl_dlss_options;
#define TB_SL_DLSS_OPTIONS_BASE                                                                    \
    {NULL, {0x6ac826e4u, 0x4c61u, 0x4101u, {0xa9, 0x2d, 0x63, 0x8d, 0x42, 0x10, 0x57, 0xb8}}, 3}

/* sl::DLSSDOptions: DLSS's, for Ray Reconstruction. */
typedef struct tb_sl_reconstruction_options
{
    tb_sl_base base;
    uint32_t mode; /* a TB_SL_DLSS_MODE_ */
    uint32_t output_width;
    uint32_t output_height;
    float sharpness;
    float pre_exposure;
    float exposure_scale;
    char hdr;
    char invert_x;
    char invert_y;
    uint32_t normal_roughness_mode;
    tb_mat4 world_to_camera;
    tb_mat4 camera_to_world;
    char alpha;
    uint32_t presets[6];
} tb_sl_reconstruction_options;
#define TB_SL_RECONSTRUCTION_OPTIONS_BASE                                                          \
    {NULL, {0x0ad87504u, 0x774eu, 0x4bf3u, {0x96, 0x33, 0xa4, 0x4d, 0x1f, 0x7f, 0x9c, 0xb8}}, 3}
/* The roughness is in the normals' alpha. */
#define TB_SL_ROUGHNESS_PACKED 1u

typedef struct tb_sl_dlss_optimal
{
    tb_sl_base base;
    uint32_t width;
    uint32_t height;
    float sharpness;
    uint32_t minimum_width;
    uint32_t minimum_height;
    uint32_t maximum_width;
    uint32_t maximum_height;
} tb_sl_dlss_optimal;
#define TB_SL_DLSS_OPTIMAL_BASE                                                                    \
    {NULL, {0xef1d0957u, 0xfd58u, 0x4df7u, {0xb5, 0x04, 0x8b, 0x69, 0xd8, 0xaa, 0x6b, 0x76}}, 1}

#define TB_SL_GENERATION_OFF 0u
#define TB_SL_GENERATION_ON 1u
#define TB_SL_GENERATION_AUTO 2u    /* off where it would not help */
#define TB_SL_GENERATION_DYNAMIC 3u /* as many as the display shows */
/* Being off keeps what being on needs. */
#define TB_SL_GENERATION_KEEP_RESOURCES (1u << 3)

/* sl::DLSSGOptions. */
typedef struct tb_sl_generation_options
{
    tb_sl_base base;
    uint32_t mode;
    uint32_t generated; /* between two rendered frames */
    uint32_t flags;
    uint32_t expected[12]; /* sizes and formats, for an estimate of memory */
    void *hear_error;
    char reserved;
    uint32_t parallelism;
    char recompose_interface;
    float target_rate; /* 0 for the display's */
} tb_sl_generation_options;
#define TB_SL_GENERATION_OPTIONS_BASE                                                              \
    {NULL, {0xfac5f1cbu, 0x2dfdu, 0x4f36u, {0xa1, 0xe6, 0x3a, 0x9e, 0x86, 0x52, 0x56, 0xc5}}, 5}
/* sl::Boolean's third value, which a reserved field holds. */
#define TB_SL_NOT_SET 2

/* What is wrong, in sl::DLSSGState::status: bits, and 0 for nothing. */
#define TB_SL_GENERATION_TOO_SMALL (1u << 0)

/* sl::DLSSGState. */
typedef struct tb_sl_generation_state
{
    tb_sl_base base;
    uint64_t video_memory;
    uint32_t status;
    uint32_t minimum_side; /* of the swap chain, either way */
    uint32_t shown;        /* frames, since the last time it was read */
    uint32_t most_generated;
    char reserved;
    char vertical_sync;
    void *fence;
    uint64_t fence_value;
    char dynamic;
} tb_sl_generation_state;
#define TB_SL_GENERATION_STATE_BASE                                                                \
    {NULL, {0xcc8ac8e1u, 0xa179u, 0x44f5u, {0x97, 0xfa, 0xe7, 0x41, 0x12, 0xf9, 0xbc, 0x61}}, 4}

#define TB_SL_REFLEX_OFF 0u
#define TB_SL_REFLEX_LOW_LATENCY 1u
#define TB_SL_REFLEX_BOOST 2u

typedef struct tb_sl_reflex_options
{
    tb_sl_base base;
    uint32_t mode;
    uint32_t frame_limit_microseconds; /* 0 for none */
    bool use_markers_to_optimize;
    uint16_t virtual_key;
    uint32_t thread;
} tb_sl_reflex_options;
#define TB_SL_REFLEX_OPTIONS_BASE                                                                  \
    {NULL, {0xf03af81au, 0x6d0bu, 0x4902u, {0xa6, 0x51, 0xc4, 0x96, 0x5e, 0x21, 0x54, 0x34}}, 1}

/* Times are microseconds of one clock; 0 for what did not come yet. */
typedef struct tb_sl_reflex_report
{
    tb_sl_base base;
    uint64_t frame;
    uint64_t input_sample;
    uint64_t simulation_start;
    uint64_t simulation_end;
    uint64_t submit_start;
    uint64_t submit_end;
    uint64_t present_start;
    uint64_t present_end;
    uint64_t driver_start;
    uint64_t driver_end;
    uint64_t queue_start;
    uint64_t queue_end;
    uint64_t gpu_start;
    uint64_t gpu_end;
    uint32_t gpu_active_microseconds;
    uint32_t gpu_frame_microseconds;
} tb_sl_reflex_report;

typedef struct tb_sl_reflex_report2
{
    tb_sl_base base;
    uint64_t camera_constructed;
    uint32_t cross_adapter_copy_microseconds;
} tb_sl_reflex_report2;

#define TB_SL_REFLEX_REPORTS 64u

typedef struct tb_sl_reflex_state
{
    tb_sl_base base;
    bool available;
    bool reported; /* the reports are of frames */
    uint32_t message;
    tb_sl_reflex_report reports[TB_SL_REFLEX_REPORTS];
    bool driver_flashes;
    tb_sl_reflex_report2 reports2[TB_SL_REFLEX_REPORTS];
} tb_sl_reflex_state;
#define TB_SL_REFLEX_STATE_BASE                                                                    \
    {NULL, {0xf0bb5985u, 0xdaf9u, 0x4728u, {0xb2, 0xfd, 0xae, 0x80, 0xa2, 0xbd, 0x79, 0x89}}, 2}

/* sl::PCLState: the Windows message NVIDIA's tools post, as if it were input. */
typedef struct tb_sl_pcl_state
{
    tb_sl_base base;
    uint32_t message;
} tb_sl_pcl_state;
#define TB_SL_PCL_STATE_BASE                                                                       \
    {NULL, {0xcfa32f9bu, 0x023cu, 0x420eu, {0x90, 0x56, 0x68, 0x32, 0xb7, 0x4f, 0x89, 0xb5}}, 1}
/* sl::PCLMarker: the first six are the engine's own, in the same order. */
#define TB_SL_MARKER_PING 8u

/* The layouts, as the C++ compiler lays out Streamline's own. */
TB_STATIC_ASSERT(sizeof(tb_sl_base) == 32, "sl::BaseStructure");
TB_STATIC_ASSERT(sizeof(tb_sl_preferences) == 144, "sl::Preferences");
TB_STATIC_ASSERT(offsetof(tb_sl_preferences, flags) == 88, "sl::Preferences::flags");
TB_STATIC_ASSERT(offsetof(tb_sl_preferences, project) == 128, "sl::Preferences::projectId");
TB_STATIC_ASSERT(sizeof(tb_sl_adapter) == 56, "sl::AdapterInfo");
TB_STATIC_ASSERT(sizeof(tb_sl_viewport) == 40, "sl::ViewportHandle");
TB_STATIC_ASSERT(sizeof(tb_sl_resource) == 112, "sl::Resource");
TB_STATIC_ASSERT(offsetof(tb_sl_resource, state) == 64, "sl::Resource::state");
TB_STATIC_ASSERT(offsetof(tb_sl_resource, address) == 88, "sl::Resource::gpuVirtualAddress");
TB_STATIC_ASSERT(sizeof(tb_sl_tag) == 64, "sl::ResourceTag");
TB_STATIC_ASSERT(sizeof(tb_sl_constants) == 456, "sl::Constants");
TB_STATIC_ASSERT(offsetof(tb_sl_constants, jitter) == 352, "sl::Constants::jitterOffset");
TB_STATIC_ASSERT(offsetof(tb_sl_constants, near_plane) == 424, "sl::Constants::cameraNear");
TB_STATIC_ASSERT(offsetof(tb_sl_constants, depth_inverted) == 444, "sl::Constants::depthInverted");
TB_STATIC_ASSERT(offsetof(tb_sl_constants, minimum_relative_depth) == 452,
                 "sl::Constants::minRelativeLinearDepthObjectSeparation");
TB_STATIC_ASSERT(sizeof(tb_sl_dlss_options) == 88, "sl::DLSSOptions");
TB_STATIC_ASSERT(offsetof(tb_sl_dlss_options, automatic_exposure) == 84,
                 "sl::DLSSOptions::useAutoExposure");
TB_STATIC_ASSERT(sizeof(tb_sl_dlss_optimal) == 64, "sl::DLSSOptimalSettings");
TB_STATIC_ASSERT(sizeof(tb_sl_reconstruction_options) == 224, "sl::DLSSDOptions");
TB_STATIC_ASSERT(offsetof(tb_sl_reconstruction_options, world_to_camera) == 64,
                 "sl::DLSSDOptions::worldToCameraView");
TB_STATIC_ASSERT(offsetof(tb_sl_reconstruction_options, presets) == 196,
                 "sl::DLSSDOptions::dlaaPreset");

TB_STATIC_ASSERT(sizeof(tb_sl_generation_options) == 120, "sl::DLSSGOptions");
TB_STATIC_ASSERT(offsetof(tb_sl_generation_options, hear_error) == 96,
                 "sl::DLSSGOptions::onErrorCallback");
TB_STATIC_ASSERT(offsetof(tb_sl_generation_options, recompose_interface) == 112,
                 "sl::DLSSGOptions::enableUserInterfaceRecomposition");
TB_STATIC_ASSERT(sizeof(tb_sl_generation_state) == 88, "sl::DLSSGState");
TB_STATIC_ASSERT(offsetof(tb_sl_generation_state, fence) == 64,
                 "sl::DLSSGState::inputsProcessingCompletionFence");
TB_STATIC_ASSERT(offsetof(tb_sl_generation_state, dynamic) == 80,
                 "sl::DLSSGState::bIsDynamicMFGSupported");
TB_STATIC_ASSERT(sizeof(tb_sl_reflex_options) == 48, "sl::ReflexOptions");
TB_STATIC_ASSERT(sizeof(tb_sl_reflex_report) == 152, "sl::ReflexReport");
TB_STATIC_ASSERT(sizeof(tb_sl_reflex_report2) == 48, "sl::ReflexReport2");
TB_STATIC_ASSERT(sizeof(tb_sl_reflex_state) == 12848, "sl::ReflexState");
TB_STATIC_ASSERT(offsetof(tb_sl_reflex_state, reports) == 40, "sl::ReflexState::frameReport");
TB_STATIC_ASSERT(offsetof(tb_sl_reflex_state, reports2) == 9776, "sl::ReflexState::frameReport2");
TB_STATIC_ASSERT(sizeof(tb_sl_pcl_state) == 40, "sl::PCLState");

/* The functions found in sl.interposer.dll. Each returns a result. */
typedef int tb_sl_init_function(const tb_sl_preferences *preferences, uint64_t version);
typedef int tb_sl_shutdown_function(void);
typedef int tb_sl_supported_function(uint32_t feature, const tb_sl_adapter *adapter);
typedef int tb_sl_set_device_function(void *device);
typedef int tb_sl_feature_function(uint32_t feature, const char *name, void **function);
typedef int tb_sl_frame_function(void **token, const uint32_t *index);
typedef int tb_sl_set_constants_function(const tb_sl_constants *constants, const void *token,
                                         const tb_sl_viewport *viewport);
typedef int tb_sl_set_tags_function(const void *token, const tb_sl_viewport *viewport,
                                    const tb_sl_tag *tags, uint32_t count, void *commands);
typedef int tb_sl_evaluate_function(uint32_t feature, const void *token, const tb_sl_base **inputs,
                                    uint32_t count, void *commands);
typedef int tb_sl_free_function(uint32_t feature, const tb_sl_viewport *viewport);
typedef int tb_sl_load_function(uint32_t feature, bool loaded);
typedef int tb_sl_upgrade_function(void **object);
typedef int tb_sl_native_function(void *proxy, void **object);

/* Those of DLSS, which slGetFeatureFunction() gives. */
typedef int tb_sl_dlss_optimal_function(const tb_sl_dlss_options *options,
                                        tb_sl_dlss_optimal *settings);
typedef int tb_sl_dlss_options_function(const tb_sl_viewport *viewport,
                                        const tb_sl_dlss_options *options);
typedef int tb_sl_reconstruction_options_function(const tb_sl_viewport *viewport,
                                                  const tb_sl_reconstruction_options *options);

/* Those of DLSS Frame Generation. */
typedef int tb_sl_generation_options_function(const tb_sl_viewport *viewport,
                                              const tb_sl_generation_options *options);
typedef int tb_sl_generation_state_function(const tb_sl_viewport *viewport,
                                            tb_sl_generation_state *state,
                                            const tb_sl_generation_options *options);

/* Those of Reflex, and of the markers. */
typedef int tb_sl_reflex_options_function(const tb_sl_reflex_options *options);
typedef int tb_sl_reflex_sleep_function(const void *token);
typedef int tb_sl_reflex_state_function(tb_sl_reflex_state *state);
typedef int tb_sl_pcl_marker_function(uint32_t marker, const void *token);
typedef int tb_sl_pcl_state_function(tb_sl_pcl_state *state);

#endif
