/* clang-format off */
/* MainVS of /Engine/Private/SkyFilter.hlsl, written by badger-shaderc: do not edit (docs/shaders.md). */
/* coverage-off: which way a shader goes is its own tests' to cover */
#include "soft_shaders.h"

#define TB_SOFT_NAME tb_soft_shader_SkyFilter_MainVS
#define TB_SOFT_HASH UINT64_C(0x0a5af55234352530)

static const tb_soft_part tb_soft_inputs[] = {
    {"SV_VertexID", 1, true},
};
static const tb_soft_part tb_soft_outputs[] = {
    {"SV_Position", 4, false},
    {"TEXCOORD0", 2, false},
};
static void tb_soft_run(const tb_soft_context *context, size_t count,
                        const tb_lanes *in, tb_lanes *out)
{
    (void)context;
    (void)in;
    (void)out;
    for (size_t at = 0; at < count; at++)
    {
        const tb_lanes v24 = tb_lanes_shift_left(in[0], tb_lanes_bits(0x1u));
        const tb_lanes v25 = tb_lanes_and(v24, tb_lanes_bits(0x2u));
        const tb_lanes v26 = tb_lanes_u_to_f(v25);
        const tb_lanes v27 = tb_lanes_and(in[0], tb_lanes_bits(0x2u));
        const tb_lanes v28 = tb_lanes_u_to_f(v27);
        const tb_lanes v29 = tb_lanes_mul_f(v26, tb_lanes_bits(0x40000000u));
        const tb_lanes v30 = tb_lanes_mul_f(v28, tb_lanes_bits(0x40000000u));
        const tb_lanes v31 = tb_lanes_sub_f(v29, tb_lanes_bits(0x3f800000u));
        const tb_lanes v32 = tb_lanes_sub_f(v30, tb_lanes_bits(0x3f800000u));
        const tb_lanes v33 = tb_lanes_neg_f(v32);
        out[0] = v31;
        out[1] = v33;
        out[2] = tb_lanes_bits(0x0u);
        out[3] = tb_lanes_bits(0x3f800000u);
        out[4] = v31;
        out[5] = v32;
        in += 1;
        out += 6;
    }
}
const tb_soft_shader TB_SOFT_NAME = {
    TB_SOFT_HASH, tb_soft_run, tb_soft_inputs, 1, tb_soft_outputs, 2,
    NULL, 0, 1, 6, false, false};
/* coverage-on */
