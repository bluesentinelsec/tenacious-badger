/* What a feature of NVIDIA Streamline is told of a frame (streamline_frame.h). */
#include "streamline_frame.h"

#include "badger/rhi_native.h"

#include <math.h>

/* Meters to the end of a view that has none, which Streamline must be told. */
#define TB_STREAMLINE_NO_END 1.0e8f

tb_mat4 tb_streamline_inverse(tb_mat4 matrix)
{
    tb_mat4 inverse = tb_mat4_identity();

    if (!tb_mat4_inverse(matrix, &inverse))
    {
        return tb_mat4_identity();
    }
    return inverse;
}

tb_sl_constants tb_streamline_constants_of(const tb_streamline_view *view)
{
    const tb_mat4 camera = tb_streamline_inverse(view->view);
    /* A projection's second diagonal is the cotangent of half its angle. */
    const float cotangent = view->projection.columns[1].y;
    const char reset = view->reset ? TB_SL_TRUE : TB_SL_FALSE;
    const char orthographic = view->orthographic ? TB_SL_TRUE : TB_SL_FALSE;

    return TB_LITERAL(tb_sl_constants){
        .base = TB_SL_CONSTANTS_BASE,
        .view_to_clip = view->projection,
        .clip_to_view = tb_streamline_inverse(view->projection),
        .clip_to_lens = tb_mat4_identity(),
        .clip_to_previous = view->clip_to_previous,
        .previous_to_clip = tb_streamline_inverse(view->clip_to_previous),
        /* As the engine's: how far the picture was moved, y down. A wrong
         * sign is a softer picture and no error: tests/render/dlss_d3d12_test.c
         * measures it. */
        .jitter = view->jitter,
        .motion_scale = {1.0f, 1.0f},
        .camera_position = {camera.columns[3].x, camera.columns[3].y, camera.columns[3].z},
        .camera_up = {camera.columns[1].x, camera.columns[1].y, camera.columns[1].z},
        .camera_right = {camera.columns[0].x, camera.columns[0].y, camera.columns[0].z},
        .camera_forward = {-camera.columns[2].x, -camera.columns[2].y, -camera.columns[2].z},
        .near_plane = view->near_plane,
        .far_plane = view->far_plane > 0.0f ? view->far_plane : TB_STREAMLINE_NO_END,
        .field_of_view = view->orthographic ? 0.0f : 2.0f * atanf(1.0f / cotangent),
        .aspect_ratio = (float)view->output_width / (float)view->output_height,
        .motion_invalid = TB_SL_INVALID_FLOAT,
        .depth_inverted = TB_SL_TRUE,
        .camera_motion_included = TB_SL_TRUE,
        .motion_3d = TB_SL_FALSE,
        .reset = reset,
        .orthographic = orthographic,
        .motion_dilated = TB_SL_FALSE,
        .motion_jittered = TB_SL_FALSE,
        .minimum_relative_depth = 40.0f};
}

tb_sl_resource tb_streamline_resource(tb_rhi_device *device, tb_rhi_texture texture,
                                      tb_rhi_state state, uint32_t width, uint32_t height)
{
    return TB_LITERAL(tb_sl_resource){.base = TB_SL_RESOURCE_BASE,
                                      .native = tb_rhi_native_texture(device, texture),
                                      .state = tb_rhi_native_state(device, state),
                                      .width = width,
                                      .height = height};
}
