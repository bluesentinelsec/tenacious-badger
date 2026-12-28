/* clang-format off */
/* MainVS of /Engine/Private/DebugLines.hlsl, written by badger-shaderc: do not edit (docs/shaders.md). */
/* coverage-off: which way a shader goes is its own tests' to cover */
#include "soft_shaders.h"

#define TB_SOFT_NAME tb_soft_shader_DebugLines_MainVS
#define TB_SOFT_HASH UINT64_C(0xa58d411a32c4bc35)

static const tb_soft_part tb_soft_inputs[] = {
    {"POSITION", 3, false},
    {"COLOR0", 4, false},
};
static const tb_soft_part tb_soft_outputs[] = {
    {"SV_Position", 4, false},
    {"COLOR0", 4, false},
};
static void tb_soft_run(const tb_soft_context *context, size_t count,
                        const tb_lanes *in, tb_lanes *out)
{
    (void)context;
    (void)in;
    (void)out;
    const tb_lanes v32 = tb_soft_constant(context, 0, 0);
    const tb_lanes v33 = tb_soft_constant(context, 0, 16);
    const tb_lanes v34 = tb_soft_constant(context, 0, 32);
    const tb_lanes v35 = tb_soft_constant(context, 0, 48);
    const tb_lanes v36 = tb_soft_constant(context, 0, 4);
    const tb_lanes v37 = tb_soft_constant(context, 0, 20);
    const tb_lanes v38 = tb_soft_constant(context, 0, 36);
    const tb_lanes v39 = tb_soft_constant(context, 0, 52);
    const tb_lanes v40 = tb_soft_constant(context, 0, 8);
    const tb_lanes v41 = tb_soft_constant(context, 0, 24);
    const tb_lanes v42 = tb_soft_constant(context, 0, 40);
    const tb_lanes v43 = tb_soft_constant(context, 0, 56);
    const tb_lanes v44 = tb_soft_constant(context, 0, 12);
    const tb_lanes v45 = tb_soft_constant(context, 0, 28);
    const tb_lanes v46 = tb_soft_constant(context, 0, 44);
    const tb_lanes v47 = tb_soft_constant(context, 0, 60);
    const tb_lanes v53 = tb_lanes_mul_f(v35, tb_lanes_bits(0x3f800000u));
    const tb_lanes v60 = tb_lanes_mul_f(v39, tb_lanes_bits(0x3f800000u));
    const tb_lanes v67 = tb_lanes_mul_f(v43, tb_lanes_bits(0x3f800000u));
    const tb_lanes v74 = tb_lanes_mul_f(v47, tb_lanes_bits(0x3f800000u));
    for (size_t at = 0; at < count; at++)
    {
        const tb_lanes v48 = tb_lanes_mul_f(v32, in[0]);
        const tb_lanes v49 = tb_lanes_mul_f(v33, in[1]);
        const tb_lanes v50 = tb_lanes_add_f(v48, v49);
        const tb_lanes v51 = tb_lanes_mul_f(v34, in[2]);
        const tb_lanes v52 = tb_lanes_add_f(v50, v51);
        const tb_lanes v54 = tb_lanes_add_f(v52, v53);
        const tb_lanes v55 = tb_lanes_mul_f(v36, in[0]);
        const tb_lanes v56 = tb_lanes_mul_f(v37, in[1]);
        const tb_lanes v57 = tb_lanes_add_f(v55, v56);
        const tb_lanes v58 = tb_lanes_mul_f(v38, in[2]);
        const tb_lanes v59 = tb_lanes_add_f(v57, v58);
        const tb_lanes v61 = tb_lanes_add_f(v59, v60);
        const tb_lanes v62 = tb_lanes_mul_f(v40, in[0]);
        const tb_lanes v63 = tb_lanes_mul_f(v41, in[1]);
        const tb_lanes v64 = tb_lanes_add_f(v62, v63);
        const tb_lanes v65 = tb_lanes_mul_f(v42, in[2]);
        const tb_lanes v66 = tb_lanes_add_f(v64, v65);
        const tb_lanes v68 = tb_lanes_add_f(v66, v67);
        const tb_lanes v69 = tb_lanes_mul_f(v44, in[0]);
        const tb_lanes v70 = tb_lanes_mul_f(v45, in[1]);
        const tb_lanes v71 = tb_lanes_add_f(v69, v70);
        const tb_lanes v72 = tb_lanes_mul_f(v46, in[2]);
        const tb_lanes v73 = tb_lanes_add_f(v71, v72);
        const tb_lanes v75 = tb_lanes_add_f(v73, v74);
        out[0] = v54;
        out[1] = v61;
        out[2] = v68;
        out[3] = v75;
        out[4] = in[3];
        out[5] = in[4];
        out[6] = in[5];
        out[7] = in[6];
        in += 7;
        out += 8;
    }
}
const tb_soft_shader TB_SOFT_NAME = {
    TB_SOFT_HASH, tb_soft_run, tb_soft_inputs, 2, tb_soft_outputs, 2,
    NULL, 0, 7, 8, false, false};
/* coverage-on */
