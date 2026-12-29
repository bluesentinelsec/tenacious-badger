/* clang-format off */
/* MainVS of /Engine/Private/AmbientOcclusion.hlsl, written by badger-shaderc: do not edit (docs/shaders.md). */
/* coverage-off: which way a shader goes is its own tests' to cover */
#include "soft_shaders.h"

#define TB_SOFT_NAME tb_soft_shader_AmbientOcclusion_MainVS
#define TB_SOFT_HASH UINT64_C(0x583f85481e5fcac9)

static const tb_soft_part tb_soft_inputs[] = {
    {"SV_VertexID", 1, true},
};
static const tb_soft_part tb_soft_outputs[] = {
    {"SV_Position", 4, false},
};
static void tb_soft_run(const tb_soft_context *context, size_t count,
                        const tb_lanes *in, tb_lanes *out)
{
    (void)context;
    (void)in;
    (void)out;
    for (size_t at = 0; at < count; at++)
    {
        const tb_lanes v22 = tb_lanes_shift_left(in[0], tb_lanes_bits(0x1u));
        const tb_lanes v23 = tb_lanes_and(v22, tb_lanes_bits(0x2u));
        const tb_lanes v24 = tb_lanes_u_to_f(v23);
        const tb_lanes v25 = tb_lanes_and(in[0], tb_lanes_bits(0x2u));
        const tb_lanes v26 = tb_lanes_u_to_f(v25);
        const tb_lanes v27 = tb_lanes_mul_f(v24, tb_lanes_bits(0x40000000u));
        const tb_lanes v28 = tb_lanes_mul_f(v26, tb_lanes_bits(0xc0000000u));
        const tb_lanes v29 = tb_lanes_add_f(v27, tb_lanes_bits(0xbf800000u));
        const tb_lanes v30 = tb_lanes_add_f(v28, tb_lanes_bits(0x3f800000u));
        out[0] = v29;
        out[1] = v30;
        out[2] = tb_lanes_bits(0x0u);
        out[3] = tb_lanes_bits(0x3f800000u);
        in += 1;
        out += 4;
    }
}
const tb_soft_shader TB_SOFT_NAME = {
    TB_SOFT_HASH, tb_soft_run, tb_soft_inputs, 1, tb_soft_outputs, 1,
    NULL, 0, 1, 4, false, false};
/* coverage-on */
