/* clang-format off */
/* ConstantsPS of /Game/SoftTest.hlsl, written by badger-shaderc: do not edit (docs/shaders.md). */
/* coverage-off: which way a shader goes is its own tests' to cover */
#include "soft_shaders.h"

#define TB_SOFT_NAME tb_soft_shader_SoftTest_ConstantsPS
#define TB_SOFT_HASH UINT64_C(0x8108d5e93d346085)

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
    const tb_lanes v39 = tb_soft_constant(context, 0, 16);
    const tb_lanes v40 = tb_soft_constant(context, 0, 20);
    const tb_lanes v41 = tb_soft_constant(context, 0, 24);
    const tb_lanes v42 = tb_soft_constant(context, 0, 28);
    const tb_lanes v48 = tb_soft_constant(context, 0, 36);
    const tb_lanes v51 = tb_lanes_u_to_f(v48);
    for (size_t at = 0; at < count; at++)
    {
        const tb_lanes v30 = tb_lanes_and(in[8], tb_lanes_bits(0x3u));
        const tb_lanes v32 = tb_lanes_min_u(v30, tb_lanes_bits(0x3u));
        const tb_lanes v34 = tb_lanes_mul_i(v32, tb_lanes_bits(0x10u));
        const tb_lanes v35 = tb_soft_constant_at(context, 1, 128, v34);
        const tb_lanes v36 = tb_soft_constant_at(context, 1, 132, v34);
        const tb_lanes v37 = tb_soft_constant_at(context, 1, 136, v34);
        const tb_lanes v38 = tb_soft_constant_at(context, 1, 140, v34);
        const tb_lanes v43 = tb_lanes_mul_f(v35, v39);
        const tb_lanes v44 = tb_lanes_mul_f(v36, v40);
        const tb_lanes v45 = tb_lanes_mul_f(v37, v41);
        const tb_lanes v46 = tb_lanes_mul_f(v38, v42);
        const tb_lanes v52 = tb_lanes_add_f(v43, v51);
        const tb_lanes v53 = tb_lanes_add_f(v44, v51);
        const tb_lanes v54 = tb_lanes_add_f(v45, v51);
        const tb_lanes v55 = tb_lanes_add_f(v46, v51);
        out[0] = v52;
        out[1] = v53;
        out[2] = v54;
        out[3] = v55;
        in += 12;
        out += 4;
    }
}
const tb_soft_shader TB_SOFT_NAME = {
    TB_SOFT_HASH, tb_soft_run, tb_soft_inputs, 3, tb_soft_outputs, 1,
    NULL, 0, 12, 4, true, false};
/* coverage-on */
