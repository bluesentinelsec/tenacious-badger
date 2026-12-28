/* clang-format off */
/* MainVS of /Engine/Private/Mesh.hlsl, written by badger-shaderc: do not edit (docs/shaders.md). */
/* coverage-off: which way a shader goes is its own tests' to cover */
#include "soft_shaders.h"

#define TB_SOFT_NAME tb_soft_shader_Mesh_MainVS
#define TB_SOFT_HASH UINT64_C(0xb74784e2bdc9f6f4)

static const tb_soft_part tb_soft_inputs[] = {
    {"POSITION", 3, false},
    {"NORMAL", 3, false},
    {"TEXCOORD0", 2, false},
};
static const tb_soft_part tb_soft_outputs[] = {
    {"SV_Position", 4, false},
    {"NORMAL", 3, false},
    {"TEXCOORD0", 2, false},
};
static void tb_soft_run(const tb_soft_context *context, size_t count,
                        const tb_lanes *in, tb_lanes *out)
{
    (void)context;
    (void)in;
    (void)out;
    const tb_lanes v37 = tb_soft_constant(context, 1, 0);
    const tb_lanes v38 = tb_soft_constant(context, 1, 16);
    const tb_lanes v39 = tb_soft_constant(context, 1, 32);
    const tb_lanes v40 = tb_soft_constant(context, 1, 48);
    const tb_lanes v41 = tb_soft_constant(context, 1, 4);
    const tb_lanes v42 = tb_soft_constant(context, 1, 20);
    const tb_lanes v43 = tb_soft_constant(context, 1, 36);
    const tb_lanes v44 = tb_soft_constant(context, 1, 52);
    const tb_lanes v45 = tb_soft_constant(context, 1, 8);
    const tb_lanes v46 = tb_soft_constant(context, 1, 24);
    const tb_lanes v47 = tb_soft_constant(context, 1, 40);
    const tb_lanes v48 = tb_soft_constant(context, 1, 56);
    const tb_lanes v49 = tb_soft_constant(context, 1, 12);
    const tb_lanes v50 = tb_soft_constant(context, 1, 28);
    const tb_lanes v51 = tb_soft_constant(context, 1, 44);
    const tb_lanes v52 = tb_soft_constant(context, 1, 60);
    const tb_lanes v58 = tb_lanes_mul_f(v40, tb_lanes_bits(0x3f800000u));
    const tb_lanes v65 = tb_lanes_mul_f(v44, tb_lanes_bits(0x3f800000u));
    const tb_lanes v72 = tb_lanes_mul_f(v48, tb_lanes_bits(0x3f800000u));
    const tb_lanes v79 = tb_lanes_mul_f(v52, tb_lanes_bits(0x3f800000u));
    const tb_lanes v81 = tb_soft_constant(context, 1, 64);
    const tb_lanes v82 = tb_soft_constant(context, 1, 80);
    const tb_lanes v83 = tb_soft_constant(context, 1, 96);
    const tb_lanes v84 = tb_soft_constant(context, 1, 112);
    const tb_lanes v85 = tb_soft_constant(context, 1, 68);
    const tb_lanes v86 = tb_soft_constant(context, 1, 84);
    const tb_lanes v87 = tb_soft_constant(context, 1, 100);
    const tb_lanes v88 = tb_soft_constant(context, 1, 116);
    const tb_lanes v89 = tb_soft_constant(context, 1, 72);
    const tb_lanes v90 = tb_soft_constant(context, 1, 88);
    const tb_lanes v91 = tb_soft_constant(context, 1, 104);
    const tb_lanes v92 = tb_soft_constant(context, 1, 120);
    const tb_lanes v102 = tb_lanes_mul_f(v84, tb_lanes_bits(0x0u));
    const tb_lanes v109 = tb_lanes_mul_f(v88, tb_lanes_bits(0x0u));
    const tb_lanes v116 = tb_lanes_mul_f(v92, tb_lanes_bits(0x0u));
    for (size_t at = 0; at < count; at++)
    {
        const tb_lanes v53 = tb_lanes_mul_f(v37, in[0]);
        const tb_lanes v54 = tb_lanes_mul_f(v38, in[1]);
        const tb_lanes v55 = tb_lanes_add_f(v53, v54);
        const tb_lanes v56 = tb_lanes_mul_f(v39, in[2]);
        const tb_lanes v57 = tb_lanes_add_f(v55, v56);
        const tb_lanes v59 = tb_lanes_add_f(v57, v58);
        const tb_lanes v60 = tb_lanes_mul_f(v41, in[0]);
        const tb_lanes v61 = tb_lanes_mul_f(v42, in[1]);
        const tb_lanes v62 = tb_lanes_add_f(v60, v61);
        const tb_lanes v63 = tb_lanes_mul_f(v43, in[2]);
        const tb_lanes v64 = tb_lanes_add_f(v62, v63);
        const tb_lanes v66 = tb_lanes_add_f(v64, v65);
        const tb_lanes v67 = tb_lanes_mul_f(v45, in[0]);
        const tb_lanes v68 = tb_lanes_mul_f(v46, in[1]);
        const tb_lanes v69 = tb_lanes_add_f(v67, v68);
        const tb_lanes v70 = tb_lanes_mul_f(v47, in[2]);
        const tb_lanes v71 = tb_lanes_add_f(v69, v70);
        const tb_lanes v73 = tb_lanes_add_f(v71, v72);
        const tb_lanes v74 = tb_lanes_mul_f(v49, in[0]);
        const tb_lanes v75 = tb_lanes_mul_f(v50, in[1]);
        const tb_lanes v76 = tb_lanes_add_f(v74, v75);
        const tb_lanes v77 = tb_lanes_mul_f(v51, in[2]);
        const tb_lanes v78 = tb_lanes_add_f(v76, v77);
        const tb_lanes v80 = tb_lanes_add_f(v78, v79);
        const tb_lanes v97 = tb_lanes_mul_f(v81, in[3]);
        const tb_lanes v98 = tb_lanes_mul_f(v82, in[4]);
        const tb_lanes v99 = tb_lanes_add_f(v97, v98);
        const tb_lanes v100 = tb_lanes_mul_f(v83, in[5]);
        const tb_lanes v101 = tb_lanes_add_f(v99, v100);
        const tb_lanes v103 = tb_lanes_add_f(v101, v102);
        const tb_lanes v104 = tb_lanes_mul_f(v85, in[3]);
        const tb_lanes v105 = tb_lanes_mul_f(v86, in[4]);
        const tb_lanes v106 = tb_lanes_add_f(v104, v105);
        const tb_lanes v107 = tb_lanes_mul_f(v87, in[5]);
        const tb_lanes v108 = tb_lanes_add_f(v106, v107);
        const tb_lanes v110 = tb_lanes_add_f(v108, v109);
        const tb_lanes v111 = tb_lanes_mul_f(v89, in[3]);
        const tb_lanes v112 = tb_lanes_mul_f(v90, in[4]);
        const tb_lanes v113 = tb_lanes_add_f(v111, v112);
        const tb_lanes v114 = tb_lanes_mul_f(v91, in[5]);
        const tb_lanes v115 = tb_lanes_add_f(v113, v114);
        const tb_lanes v117 = tb_lanes_add_f(v115, v116);
        out[0] = v59;
        out[1] = v66;
        out[2] = v73;
        out[3] = v80;
        out[4] = v103;
        out[5] = v110;
        out[6] = v117;
        out[7] = in[6];
        out[8] = in[7];
        in += 8;
        out += 9;
    }
}
const tb_soft_shader TB_SOFT_NAME = {
    TB_SOFT_HASH, tb_soft_run, tb_soft_inputs, 3, tb_soft_outputs, 3,
    NULL, 0, 8, 9, false, false};
/* coverage-on */
