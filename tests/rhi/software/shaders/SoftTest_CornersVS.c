/* clang-format off */
/* CornersVS of /Game/SoftTest.hlsl, written by badger-shaderc: do not edit (docs/shaders.md). */
/* coverage-off: which way a shader goes is its own tests' to cover */
#include "soft_shaders.h"

#define TB_SOFT_NAME tb_soft_shader_SoftTest_CornersVS
#define TB_SOFT_HASH UINT64_C(0xf42d64f385727df6)

static const tb_soft_part tb_soft_inputs[] = {
    {"SV_VertexID", 1, true},
    {"POSITION", 3, false},
};
static const tb_soft_part tb_soft_outputs[] = {
    {"SV_Position", 4, false},
    {"TEXCOORD0", 2, false},
    {"TEXCOORD1", 1, true},
};
static void tb_soft_run(const tb_soft_context *context, size_t count,
                        const tb_lanes *in, tb_lanes *out)
{
    (void)context;
    (void)in;
    (void)out;
    for (size_t at = 0; at < count; at++)
    {
        const tb_lanes v29 = tb_lanes_shift_left(in[0], tb_lanes_bits(0x1u));
        const tb_lanes v30 = tb_lanes_and(v29, tb_lanes_bits(0x2u));
        const tb_lanes v31 = tb_lanes_u_to_f(v30);
        const tb_lanes v32 = tb_lanes_and(in[0], tb_lanes_bits(0x2u));
        const tb_lanes v33 = tb_lanes_u_to_f(v32);
        const tb_lanes v34 = tb_lanes_add_f(in[1], v31);
        const tb_lanes v35 = tb_lanes_add_f(in[2], v33);
        const tb_lanes v36 = tb_lanes_add_f(in[3], tb_lanes_bits(0x0u));
        const tb_lanes v37 = tb_lanes_mul_i(in[0], tb_lanes_bits(0x7u));
        out[0] = v34;
        out[1] = v35;
        out[2] = v36;
        out[3] = tb_lanes_bits(0x3f800000u);
        out[4] = v31;
        out[5] = v33;
        out[6] = v37;
        in += 4;
        out += 7;
    }
}
const tb_soft_shader TB_SOFT_NAME = {
    TB_SOFT_HASH, tb_soft_run, tb_soft_inputs, 2, tb_soft_outputs, 3,
    NULL, 0, 4, 7, false, false};
/* coverage-on */
