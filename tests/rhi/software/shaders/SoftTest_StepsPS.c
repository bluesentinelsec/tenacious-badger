/* clang-format off */
/* StepsPS of /Game/SoftTest.hlsl, written by badger-shaderc: do not edit (docs/shaders.md). */
/* coverage-off: which way a shader goes is its own tests' to cover */
#include "soft_shaders.h"

#define TB_SOFT_NAME tb_soft_shader_SoftTest_StepsPS
#define TB_SOFT_HASH UINT64_C(0x71938795251fd4fd)

static const tb_soft_part tb_soft_inputs[] = {
    {"SV_Position", 4, false},
    {"TEXCOORD0", 4, false},
    {"TEXCOORD1", 4, true},
};
static const tb_soft_part tb_soft_outputs[] = {
    {"SV_Target", 4, false},
};
static void tb_soft_run(const tb_soft_context *context, size_t count,
                        const tb_lanes *in, tb_lanes *out)
{
    (void)context;
    (void)in;
    (void)out;
    for (size_t at = 0; at < count; at++)
    {
        const tb_lanes v30 = tb_lanes_ddx_f(in[4]);
        const tb_lanes v31 = tb_lanes_ddy_f(in[4]);
        const tb_lanes v32 = tb_lanes_ddy_f(in[5]);
        const tb_lanes v33 = tb_lanes_abs_f(v32);
        const tb_lanes v34 = tb_lanes_ddx_f(in[5]);
        const tb_lanes v35 = tb_lanes_abs_f(v34);
        const tb_lanes v36 = tb_lanes_add_f(v35, v33);
        out[0] = v30;
        out[1] = v31;
        out[2] = v36;
        out[3] = tb_lanes_bits(0x0u);
        in += 12;
        out += 4;
    }
}
const tb_soft_shader TB_SOFT_NAME = {
    TB_SOFT_HASH, tb_soft_run, tb_soft_inputs, 3, tb_soft_outputs, 1,
    NULL, 0, 12, 4, true, false};
/* coverage-on */
