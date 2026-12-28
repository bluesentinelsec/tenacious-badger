/* clang-format off */
/* MainPS of /Engine/Private/Mesh.hlsl, written by badger-shaderc: do not edit (docs/shaders.md). */
/* coverage-off: which way a shader goes is its own tests' to cover */
#include "soft_shaders.h"

#define TB_SOFT_NAME tb_soft_shader_Mesh_MainPS
#define TB_SOFT_HASH UINT64_C(0x40182e573c405a98)

static const tb_soft_part tb_soft_inputs[] = {
    {"SV_Position", 4, false},
    {"NORMAL", 3, false},
    {"TEXCOORD0", 2, false},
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
    const tb_lanes v40 = tb_soft_constant(context, 1, 144);
    const tb_lanes v41 = tb_soft_constant(context, 1, 148);
    const tb_lanes v42 = tb_soft_constant(context, 1, 152);
    const tb_lanes v44 = tb_lanes_neg_f(v40);
    const tb_lanes v45 = tb_lanes_neg_f(v41);
    const tb_lanes v46 = tb_lanes_neg_f(v42);
    const tb_lanes v61 = tb_soft_constant(context, 1, 156);
    const tb_lanes v65 = tb_soft_constant(context, 1, 128);
    const tb_lanes v66 = tb_soft_constant(context, 1, 132);
    const tb_lanes v67 = tb_soft_constant(context, 1, 136);
    const tb_lanes v75 = tb_soft_constant(context, 1, 140);
    for (size_t at = 0; at < count; at++)
    {
        const tb_lanes v31 = tb_lanes_mul_f(in[4], in[4]);
        const tb_lanes v32 = tb_lanes_mul_f(in[5], in[5]);
        const tb_lanes v33 = tb_lanes_add_f(v31, v32);
        const tb_lanes v34 = tb_lanes_mul_f(in[6], in[6]);
        const tb_lanes v35 = tb_lanes_add_f(v33, v34);
        const tb_lanes v36 = tb_lanes_rsqrt_f(v35);
        const tb_lanes v37 = tb_lanes_mul_f(in[4], v36);
        const tb_lanes v38 = tb_lanes_mul_f(in[5], v36);
        const tb_lanes v39 = tb_lanes_mul_f(in[6], v36);
        const tb_lanes v47 = tb_lanes_mul_f(v37, v44);
        const tb_lanes v48 = tb_lanes_mul_f(v38, v45);
        const tb_lanes v49 = tb_lanes_add_f(v47, v48);
        const tb_lanes v50 = tb_lanes_mul_f(v39, v46);
        const tb_lanes v51 = tb_lanes_add_f(v49, v50);
        const tb_lanes v54 = tb_lanes_max_f(v51, tb_lanes_bits(0x0u));
        const tb_lanes v55 = tb_lanes_min_f(v54, tb_lanes_bits(0x3f800000u));
        const tb_lanes v56 = tb_lanes_mul_f(tb_lanes_bits(0x3f400000u), v55);
        const tb_lanes v57 = tb_lanes_add_f(tb_lanes_bits(0x3e800000u), v56);
        const tb_lanes v62 = tb_lanes_sub_f(v57, tb_lanes_bits(0x3f800000u));
        const tb_lanes v63 = tb_lanes_mul_f(v61, v62);
        const tb_lanes v64 = tb_lanes_add_f(tb_lanes_bits(0x3f800000u), v63);
        const tb_lanes v69 = tb_lanes_mul_f(v65, v64);
        const tb_lanes v70 = tb_lanes_mul_f(v66, v64);
        const tb_lanes v71 = tb_lanes_mul_f(v67, v64);
        out[0] = v69;
        out[1] = v70;
        out[2] = v71;
        out[3] = v75;
        in += 9;
        out += 4;
    }
}
const tb_soft_shader TB_SOFT_NAME = {
    TB_SOFT_HASH, tb_soft_run, tb_soft_inputs, 3, tb_soft_outputs, 1,
    NULL, 0, 9, 4, true, false};
/* coverage-on */
