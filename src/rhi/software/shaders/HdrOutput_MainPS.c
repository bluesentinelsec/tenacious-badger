/* clang-format off */
/* MainPS of /Engine/Private/HdrOutput.hlsl, written by badger-shaderc: do not edit (docs/shaders.md). */
/* coverage-off: which way a shader goes is its own tests' to cover */
#include "soft_shaders.h"

#define TB_SOFT_NAME tb_soft_shader_HdrOutput_MainPS
#define TB_SOFT_HASH UINT64_C(0xd555b1e312bc7fe6)

static const tb_soft_part tb_soft_inputs[] = {
    {"SV_Position", 4, false},
};
static const tb_soft_part tb_soft_outputs[] = {
    {"SV_Target", 4, false},
};
static const tb_soft_slot tb_soft_slots[] = {
    {false, 0, 0},
};
static void tb_soft_run(const tb_soft_context *context, size_t count,
                        const tb_lanes *in, tb_lanes *out)
{
    (void)context;
    (void)in;
    (void)out;
    const tb_lanes v84 = tb_soft_constant(context, 0, 4);
    const tb_lanes v88 = tb_soft_constant(context, 0, 8);
    for (size_t at = 0; at < count; at++)
    {
        const tb_lanes v38 = tb_lanes_f_to_i(in[0]);
        const tb_lanes v39 = tb_lanes_f_to_i(in[1]);
        const tb_lanes4 v40 = tb_soft_texel(&context->slots[0], v38, v39, tb_lanes_bits(0x0u));
        const tb_lanes v45 = tb_lanes_max_f(v40.part[0], tb_lanes_bits(0x0u));
        const tb_lanes v46 = tb_lanes_max_f(v40.part[1], tb_lanes_bits(0x0u));
        const tb_lanes v47 = tb_lanes_max_f(v40.part[2], tb_lanes_bits(0x0u));
        const tb_lanes v60 = tb_lanes_le_f(v45, tb_lanes_bits(0x3d25aee6u));
        const tb_lanes v61 = tb_lanes_le_f(v46, tb_lanes_bits(0x3d25aee6u));
        const tb_lanes v62 = tb_lanes_le_f(v47, tb_lanes_bits(0x3d25aee6u));
        const tb_lanes v63 = tb_lanes_div_f(v45, tb_lanes_bits(0x414eb852u));
        const tb_lanes v64 = tb_lanes_div_f(v46, tb_lanes_bits(0x414eb852u));
        const tb_lanes v65 = tb_lanes_div_f(v47, tb_lanes_bits(0x414eb852u));
        const tb_lanes v66 = tb_lanes_max_f(v45, tb_lanes_bits(0x3d25aee6u));
        const tb_lanes v67 = tb_lanes_max_f(v46, tb_lanes_bits(0x3d25aee6u));
        const tb_lanes v68 = tb_lanes_max_f(v47, tb_lanes_bits(0x3d25aee6u));
        const tb_lanes v69 = tb_lanes_add_f(v66, tb_lanes_bits(0x3d6147aeu));
        const tb_lanes v70 = tb_lanes_add_f(v67, tb_lanes_bits(0x3d6147aeu));
        const tb_lanes v71 = tb_lanes_add_f(v68, tb_lanes_bits(0x3d6147aeu));
        const tb_lanes v72 = tb_lanes_div_f(v69, tb_lanes_bits(0x3f870a3du));
        const tb_lanes v73 = tb_lanes_div_f(v70, tb_lanes_bits(0x3f870a3du));
        const tb_lanes v74 = tb_lanes_div_f(v71, tb_lanes_bits(0x3f870a3du));
        const tb_lanes v75 = tb_lanes_pow_f(v72, tb_lanes_bits(0x4019999au));
        const tb_lanes v76 = tb_lanes_pow_f(v73, tb_lanes_bits(0x4019999au));
        const tb_lanes v77 = tb_lanes_pow_f(v74, tb_lanes_bits(0x4019999au));
        const tb_lanes v79 = tb_lanes_select(v60, v63, v75);
        const tb_lanes v81 = tb_lanes_select(v61, v64, v76);
        const tb_lanes v83 = tb_lanes_select(v62, v65, v77);
        const tb_lanes v85 = tb_lanes_mul_f(v79, v84);
        const tb_lanes v86 = tb_lanes_mul_f(v81, v84);
        const tb_lanes v87 = tb_lanes_mul_f(v83, v84);
        const tb_lanes v89 = tb_lanes_min_f(v85, v88);
        const tb_lanes v90 = tb_lanes_min_f(v86, v88);
        const tb_lanes v91 = tb_lanes_min_f(v87, v88);
        const tb_lanes v92 = tb_lanes_mul_f(v89, tb_lanes_bits(0x3f209d8bu));
        const tb_lanes v93 = tb_lanes_mul_f(v90, tb_lanes_bits(0x3ea897c8u));
        const tb_lanes v94 = tb_lanes_add_f(v92, v93);
        const tb_lanes v95 = tb_lanes_mul_f(v91, tb_lanes_bits(0x3d316914u));
        const tb_lanes v96 = tb_lanes_add_f(v94, v95);
        const tb_lanes v97 = tb_lanes_mul_f(v89, tb_lanes_bits(0x3d8d82e3u));
        const tb_lanes v98 = tb_lanes_mul_f(v90, tb_lanes_bits(0x3f6b6700u));
        const tb_lanes v99 = tb_lanes_add_f(v97, v98);
        const tb_lanes v100 = tb_lanes_mul_f(v91, tb_lanes_bits(0x3c3a28f1u));
        const tb_lanes v101 = tb_lanes_add_f(v99, v100);
        const tb_lanes v102 = tb_lanes_mul_f(v89, tb_lanes_bits(0x3c864742u));
        const tb_lanes v103 = tb_lanes_mul_f(v90, tb_lanes_bits(0x3db44051u));
        const tb_lanes v104 = tb_lanes_add_f(v102, v103);
        const tb_lanes v105 = tb_lanes_mul_f(v91, tb_lanes_bits(0x3f6545bcu));
        const tb_lanes v106 = tb_lanes_add_f(v104, v105);
        const tb_lanes v107 = tb_lanes_div_f(v96, tb_lanes_bits(0x461c4000u));
        const tb_lanes v108 = tb_lanes_div_f(v101, tb_lanes_bits(0x461c4000u));
        const tb_lanes v109 = tb_lanes_div_f(v106, tb_lanes_bits(0x461c4000u));
        const tb_lanes v125 = tb_lanes_pow_f(v107, tb_lanes_bits(0x3e232000u));
        const tb_lanes v126 = tb_lanes_pow_f(v108, tb_lanes_bits(0x3e232000u));
        const tb_lanes v127 = tb_lanes_pow_f(v109, tb_lanes_bits(0x3e232000u));
        const tb_lanes v128 = tb_lanes_mul_f(tb_lanes_bits(0x4196d000u), v125);
        const tb_lanes v129 = tb_lanes_mul_f(tb_lanes_bits(0x4196d000u), v126);
        const tb_lanes v130 = tb_lanes_mul_f(tb_lanes_bits(0x4196d000u), v127);
        const tb_lanes v131 = tb_lanes_add_f(tb_lanes_bits(0x3f560000u), v128);
        const tb_lanes v132 = tb_lanes_add_f(tb_lanes_bits(0x3f560000u), v129);
        const tb_lanes v133 = tb_lanes_add_f(tb_lanes_bits(0x3f560000u), v130);
        const tb_lanes v134 = tb_lanes_mul_f(tb_lanes_bits(0x41958000u), v125);
        const tb_lanes v135 = tb_lanes_mul_f(tb_lanes_bits(0x41958000u), v126);
        const tb_lanes v136 = tb_lanes_mul_f(tb_lanes_bits(0x41958000u), v127);
        const tb_lanes v137 = tb_lanes_add_f(tb_lanes_bits(0x3f800000u), v134);
        const tb_lanes v138 = tb_lanes_add_f(tb_lanes_bits(0x3f800000u), v135);
        const tb_lanes v139 = tb_lanes_add_f(tb_lanes_bits(0x3f800000u), v136);
        const tb_lanes v140 = tb_lanes_div_f(v131, v137);
        const tb_lanes v141 = tb_lanes_div_f(v132, v138);
        const tb_lanes v142 = tb_lanes_div_f(v133, v139);
        const tb_lanes v143 = tb_lanes_pow_f(v140, tb_lanes_bits(0x429db000u));
        const tb_lanes v144 = tb_lanes_pow_f(v141, tb_lanes_bits(0x429db000u));
        const tb_lanes v145 = tb_lanes_pow_f(v142, tb_lanes_bits(0x429db000u));
        out[0] = v143;
        out[1] = v144;
        out[2] = v145;
        out[3] = tb_lanes_bits(0x3f800000u);
        in += 4;
        out += 4;
    }
}
const tb_soft_shader TB_SOFT_NAME = {
    TB_SOFT_HASH, tb_soft_run, tb_soft_inputs, 1, tb_soft_outputs, 1,
    tb_soft_slots, 1, 4, 4, true, false};
/* coverage-on */
