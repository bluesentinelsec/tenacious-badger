/* clang-format off */
/* IntrinsicsPS of /Game/SoftTest.hlsl, written by badger-shaderc: do not edit (docs/shaders.md). */
/* coverage-off: which way a shader goes is its own tests' to cover */
#include "soft_shaders.h"

#define TB_SOFT_NAME tb_soft_shader_SoftTest_IntrinsicsPS
#define TB_SOFT_HASH UINT64_C(0x9bfa3900cbe9bae7)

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
    const tb_lanes v83 = tb_lanes_sub_f(tb_lanes_bits(0x40800000u), tb_lanes_bits(0x0u));
    const tb_lanes v106 = tb_lanes_sub_f(tb_lanes_bits(0x40400000u), tb_lanes_bits(0x3f800000u));
    for (size_t at = 0; at < count; at++)
    {
        const tb_lanes v52 = tb_lanes_mul_f(in[5], tb_lanes_bits(0x0u));
        const tb_lanes v53 = tb_lanes_mul_f(in[6], tb_lanes_bits(0x3f800000u));
        const tb_lanes v54 = tb_lanes_sub_f(v52, v53);
        const tb_lanes v58 = tb_lanes_mul_f(in[4], tb_lanes_bits(0x3f800000u));
        const tb_lanes v59 = tb_lanes_mul_f(in[5], tb_lanes_bits(0x0u));
        const tb_lanes v60 = tb_lanes_sub_f(v58, v59);
        const tb_lanes v62 = tb_lanes_mul_f(in[4], tb_lanes_bits(0x0u));
        const tb_lanes v63 = tb_lanes_mul_f(in[5], tb_lanes_bits(0x3f800000u));
        const tb_lanes v64 = tb_lanes_add_f(v62, v63);
        const tb_lanes v65 = tb_lanes_mul_f(in[6], tb_lanes_bits(0x0u));
        const tb_lanes v66 = tb_lanes_add_f(v64, v65);
        const tb_lanes v67 = tb_lanes_mul_f(tb_lanes_bits(0x40000000u), v66);
        const tb_lanes v68 = tb_lanes_mul_f(v67, tb_lanes_bits(0x0u));
        const tb_lanes v69 = tb_lanes_sub_f(in[4], v68);
        const tb_lanes v70 = tb_lanes_mul_f(v67, tb_lanes_bits(0x3f800000u));
        const tb_lanes v71 = tb_lanes_sub_f(in[5], v70);
        const tb_lanes v72 = tb_lanes_mul_f(v67, tb_lanes_bits(0x0u));
        const tb_lanes v73 = tb_lanes_sub_f(in[6], v72);
        const tb_lanes v74 = tb_lanes_mul_f(in[4], v69);
        const tb_lanes v75 = tb_lanes_mul_f(in[5], v71);
        const tb_lanes v76 = tb_lanes_add_f(v74, v75);
        const tb_lanes v77 = tb_lanes_mul_f(in[6], v73);
        const tb_lanes v78 = tb_lanes_add_f(v76, v77);
        const tb_lanes v79 = tb_lanes_mul_f(v60, tb_lanes_bits(0x41200000u));
        const tb_lanes v80 = tb_lanes_add_f(v54, v79);
        const tb_lanes v82 = tb_lanes_sub_f(in[4], tb_lanes_bits(0x0u));
        const tb_lanes v84 = tb_lanes_div_f(v82, v83);
        const tb_lanes v87 = tb_lanes_max_f(v84, tb_lanes_bits(0x0u));
        const tb_lanes v88 = tb_lanes_min_f(v87, tb_lanes_bits(0x3f800000u));
        const tb_lanes v91 = tb_lanes_mul_f(tb_lanes_bits(0x40000000u), v88);
        const tb_lanes v92 = tb_lanes_sub_f(tb_lanes_bits(0x40400000u), v91);
        const tb_lanes v93 = tb_lanes_mul_f(v88, v88);
        const tb_lanes v94 = tb_lanes_mul_f(v93, v92);
        const tb_lanes v96 = tb_lanes_le_f(tb_lanes_bits(0x40000000u), in[4]);
        const tb_lanes v97 = tb_lanes_and(v96, tb_lanes_bits(0x3f800000u));
        const tb_lanes v98 = tb_lanes_add_f(v94, v97);
        const tb_lanes v99 = tb_lanes_mul_f(in[4], tb_lanes_bits(0x3e800000u));
        const tb_lanes v103 = tb_lanes_max_f(v99, tb_lanes_bits(0x0u));
        const tb_lanes v104 = tb_lanes_min_f(v103, tb_lanes_bits(0x3f800000u));
        const tb_lanes v107 = tb_lanes_mul_f(v104, v106);
        const tb_lanes v108 = tb_lanes_add_f(tb_lanes_bits(0x3f800000u), v107);
        const tb_lanes v109 = tb_lanes_sub_f(in[5], tb_lanes_bits(0x40000000u));
        const tb_lanes v112 = tb_lanes_lt_f(v109, tb_lanes_bits(0x0u));
        const tb_lanes v113 = tb_lanes_lt_f(tb_lanes_bits(0x0u), v109);
        const tb_lanes v114 = tb_lanes_sub_i(v112, v113);
        const tb_lanes v115 = tb_lanes_i_to_f(v114);
        const tb_lanes v116 = tb_lanes_add_f(v108, v115);
        const tb_lanes v117 = tb_lanes_frac_f(in[6]);
        const tb_lanes v118 = tb_lanes_add_f(v116, v117);
        out[0] = v78;
        out[1] = v80;
        out[2] = v98;
        out[3] = v118;
        in += 12;
        out += 4;
    }
}
const tb_soft_shader TB_SOFT_NAME = {
    TB_SOFT_HASH, tb_soft_run, tb_soft_inputs, 3, tb_soft_outputs, 1,
    NULL, 0, 12, 4, true, false};
/* coverage-on */
