/* A frame as every feature of NVIDIA Streamline is told of it: its camera, and
 * its textures. */
#ifndef TB_STREAMLINE_FRAME_H
#define TB_STREAMLINE_FRAME_H

#include "streamline_abi.h"

#include "badger/math.h"
#include "badger/rhi.h"

#include <stdbool.h>
#include <stdint.h>

/* What a tb_upscaler_frame and a tb_frame_generator_frame both say of the
 * camera, in the terms of both. */
typedef struct tb_streamline_view
{
    tb_mat4 view;
    tb_mat4 projection;
    tb_mat4 clip_to_previous;
    tb_vec2 jitter;
    float near_plane;
    float far_plane; /* 0 for no end */
    uint32_t output_width;
    uint32_t output_height;
    bool orthographic;
    bool reset;
} tb_streamline_view;

/* A matrix's inverse, or the identity for one that has none, as no camera's
 * does. */
tb_mat4 tb_streamline_inverse(tb_mat4 matrix);

tb_sl_constants tb_streamline_constants_of(const tb_streamline_view *view);

/* A texture of a device, in the state it is in where the GPU reads it. */
tb_sl_resource tb_streamline_resource(tb_rhi_device *device, tb_rhi_texture texture,
                                      tb_rhi_state state, uint32_t width, uint32_t height);

#endif
