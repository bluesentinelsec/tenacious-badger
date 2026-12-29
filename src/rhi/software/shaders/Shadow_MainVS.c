/* clang-format off */
/* MainVS of /Engine/Private/Shadow.hlsl, written by badger-shaderc: do not edit (docs/shaders.md). */
/* coverage-off: which way a shader goes is its own tests' to cover */
#include "soft_shaders.h"

#define TB_SOFT_NAME tb_soft_shader_Shadow_MainVS
#define TB_SOFT_HASH UINT64_C(0x8684a43f50a00887)

static const tb_soft_part tb_soft_inputs[] = {
    {"POSITION", 3, false},
    {"TEXCOORD0", 2, false},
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
    const tb_lanes v24 = tb_soft_constant(context, 0, 0);
    const tb_lanes v25 = tb_soft_constant(context, 0, 16);
    const tb_lanes v26 = tb_soft_constant(context, 0, 32);
    const tb_lanes v27 = tb_soft_constant(context, 0, 48);
    const tb_lanes v28 = tb_soft_constant(context, 0, 4);
    const tb_lanes v29 = tb_soft_constant(context, 0, 20);
    const tb_lanes v30 = tb_soft_constant(context, 0, 36);
    const tb_lanes v31 = tb_soft_constant(context, 0, 52);
    const tb_lanes v32 = tb_soft_constant(context, 0, 8);
    const tb_lanes v33 = tb_soft_constant(context, 0, 24);
    const tb_lanes v34 = tb_soft_constant(context, 0, 40);
    const tb_lanes v35 = tb_soft_constant(context, 0, 56);
    const tb_lanes v36 = tb_soft_constant(context, 0, 12);
    const tb_lanes v37 = tb_soft_constant(context, 0, 28);
    const tb_lanes v38 = tb_soft_constant(context, 0, 44);
    const tb_lanes v39 = tb_soft_constant(context, 0, 60);
    const tb_lanes v45 = tb_lanes_mul_f(v27, tb_lanes_bits(0x3f800000u));
    const tb_lanes v52 = tb_lanes_mul_f(v31, tb_lanes_bits(0x3f800000u));
    const tb_lanes v59 = tb_lanes_mul_f(v35, tb_lanes_bits(0x3f800000u));
    const tb_lanes v66 = tb_lanes_mul_f(v39, tb_lanes_bits(0x3f800000u));
    const tb_lanes v68 = tb_soft_constant(context, 0, 64);
    const tb_lanes v69 = tb_soft_constant(context, 0, 68);
    const tb_lanes v76 = tb_soft_constant(context, 0, 72);
    const tb_lanes v77 = tb_soft_constant(context, 0, 76);
    for (size_t at = 0; at < count; at++)
    {
        const tb_lanes v40 = tb_lanes_mul_f(v24, in[0]);
        const tb_lanes v41 = tb_lanes_mul_f(v25, in[1]);
        const tb_lanes v42 = tb_lanes_add_f(v40, v41);
        const tb_lanes v43 = tb_lanes_mul_f(v26, in[2]);
        const tb_lanes v44 = tb_lanes_add_f(v42, v43);
        const tb_lanes v46 = tb_lanes_add_f(v44, v45);
        const tb_lanes v47 = tb_lanes_mul_f(v28, in[0]);
        const tb_lanes v48 = tb_lanes_mul_f(v29, in[1]);
        const tb_lanes v49 = tb_lanes_add_f(v47, v48);
        const tb_lanes v50 = tb_lanes_mul_f(v30, in[2]);
        const tb_lanes v51 = tb_lanes_add_f(v49, v50);
        const tb_lanes v53 = tb_lanes_add_f(v51, v52);
        const tb_lanes v54 = tb_lanes_mul_f(v32, in[0]);
        const tb_lanes v55 = tb_lanes_mul_f(v33, in[1]);
        const tb_lanes v56 = tb_lanes_add_f(v54, v55);
        const tb_lanes v57 = tb_lanes_mul_f(v34, in[2]);
        const tb_lanes v58 = tb_lanes_add_f(v56, v57);
        const tb_lanes v60 = tb_lanes_add_f(v58, v59);
        const tb_lanes v61 = tb_lanes_mul_f(v36, in[0]);
        const tb_lanes v62 = tb_lanes_mul_f(v37, in[1]);
        const tb_lanes v63 = tb_lanes_add_f(v61, v62);
        const tb_lanes v64 = tb_lanes_mul_f(v38, in[2]);
        const tb_lanes v65 = tb_lanes_add_f(v63, v64);
        const tb_lanes v67 = tb_lanes_add_f(v65, v66);
        const tb_lanes v72 = tb_lanes_mul_f(in[3], v68);
        const tb_lanes v73 = tb_lanes_mul_f(in[4], v69);
        const tb_lanes v78 = tb_lanes_add_f(v72, v76);
        const tb_lanes v79 = tb_lanes_add_f(v73, v77);
        out[0] = v46;
        out[1] = v53;
        out[2] = v60;
        out[3] = v67;
        out[4] = v78;
        out[5] = v79;
        in += 5;
        out += 6;
    }
}
const tb_soft_shader TB_SOFT_NAME = {
    TB_SOFT_HASH, tb_soft_run, tb_soft_inputs, 2, tb_soft_outputs, 2,
    NULL, 0, 5, 6, false, false};
/* coverage-on */
