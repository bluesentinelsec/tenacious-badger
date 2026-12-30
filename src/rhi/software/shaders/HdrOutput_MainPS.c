/* clang-format off */
/* MainPS of /Engine/Private/HdrOutput.hlsl, written by badger-shaderc: do not edit (docs/shaders.md). */
/* coverage-off: which way a shader goes is its own tests' to cover */
#include "soft_shaders.h"

#define TB_SOFT_NAME tb_soft_shader_HdrOutput_MainPS
#define TB_SOFT_HASH UINT64_C(0xbb6d172915aac92d)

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
    const tb_lanes v48 = tb_soft_constant(context, 0, 12);
    const tb_lanes v109 = tb_soft_constant(context, 0, 4);
    const tb_lanes v113 = tb_soft_constant(context, 0, 8);
    for (size_t at = 0; at < count; at++)
    {
        const tb_lanes v38 = tb_lanes_f_to_i(in[0]);
        const tb_lanes v39 = tb_lanes_f_to_i(in[1]);
        const tb_lanes4 v40 = tb_soft_texel(&context->slots[0], v38, v39, tb_lanes_bits(0x0u));
        const tb_lanes v45 = tb_lanes_max_f(v40.part[0], tb_lanes_bits(0x0u));
        const tb_lanes v46 = tb_lanes_max_f(v40.part[1], tb_lanes_bits(0x0u));
        const tb_lanes v47 = tb_lanes_max_f(v40.part[2], tb_lanes_bits(0x0u));
        const tb_lanes v58 = tb_lanes_lt_f(v45, tb_lanes_bits(0x3f800000u));
        const tb_lanes v59 = tb_lanes_lt_f(v46, tb_lanes_bits(0x3f800000u));
        const tb_lanes v60 = tb_lanes_lt_f(v47, tb_lanes_bits(0x3f800000u));
        const tb_lanes v61 = tb_lanes_max_f(v45, tb_lanes_bits(0x0u));
        const tb_lanes v62 = tb_lanes_max_f(v46, tb_lanes_bits(0x0u));
        const tb_lanes v63 = tb_lanes_max_f(v47, tb_lanes_bits(0x0u));
        const tb_lanes v64 = tb_lanes_pow_f(v61, v48);
        const tb_lanes v65 = tb_lanes_pow_f(v62, v48);
        const tb_lanes v66 = tb_lanes_pow_f(v63, v48);
        const tb_lanes v68 = tb_lanes_select(v58, v64, v45);
        const tb_lanes v70 = tb_lanes_select(v59, v65, v46);
        const tb_lanes v72 = tb_lanes_select(v60, v66, v47);
        const tb_lanes v85 = tb_lanes_le_f(v68, tb_lanes_bits(0x3d25aee6u));
        const tb_lanes v86 = tb_lanes_le_f(v70, tb_lanes_bits(0x3d25aee6u));
        const tb_lanes v87 = tb_lanes_le_f(v72, tb_lanes_bits(0x3d25aee6u));
        const tb_lanes v88 = tb_lanes_div_f(v68, tb_lanes_bits(0x414eb852u));
        const tb_lanes v89 = tb_lanes_div_f(v70, tb_lanes_bits(0x414eb852u));
        const tb_lanes v90 = tb_lanes_div_f(v72, tb_lanes_bits(0x414eb852u));
        const tb_lanes v91 = tb_lanes_max_f(v68, tb_lanes_bits(0x3d25aee6u));
        const tb_lanes v92 = tb_lanes_max_f(v70, tb_lanes_bits(0x3d25aee6u));
        const tb_lanes v93 = tb_lanes_max_f(v72, tb_lanes_bits(0x3d25aee6u));
        const tb_lanes v94 = tb_lanes_add_f(v91, tb_lanes_bits(0x3d6147aeu));
        const tb_lanes v95 = tb_lanes_add_f(v92, tb_lanes_bits(0x3d6147aeu));
        const tb_lanes v96 = tb_lanes_add_f(v93, tb_lanes_bits(0x3d6147aeu));
        const tb_lanes v97 = tb_lanes_div_f(v94, tb_lanes_bits(0x3f870a3du));
        const tb_lanes v98 = tb_lanes_div_f(v95, tb_lanes_bits(0x3f870a3du));
        const tb_lanes v99 = tb_lanes_div_f(v96, tb_lanes_bits(0x3f870a3du));
        const tb_lanes v100 = tb_lanes_pow_f(v97, tb_lanes_bits(0x4019999au));
        const tb_lanes v101 = tb_lanes_pow_f(v98, tb_lanes_bits(0x4019999au));
        const tb_lanes v102 = tb_lanes_pow_f(v99, tb_lanes_bits(0x4019999au));
        const tb_lanes v104 = tb_lanes_select(v85, v88, v100);
        const tb_lanes v106 = tb_lanes_select(v86, v89, v101);
        const tb_lanes v108 = tb_lanes_select(v87, v90, v102);
        const tb_lanes v110 = tb_lanes_mul_f(v104, v109);
        const tb_lanes v111 = tb_lanes_mul_f(v106, v109);
        const tb_lanes v112 = tb_lanes_mul_f(v108, v109);
        const tb_lanes v114 = tb_lanes_min_f(v110, v113);
        const tb_lanes v115 = tb_lanes_min_f(v111, v113);
        const tb_lanes v116 = tb_lanes_min_f(v112, v113);
        const tb_lanes v117 = tb_lanes_mul_f(v114, tb_lanes_bits(0x3f209d8bu));
        const tb_lanes v118 = tb_lanes_mul_f(v115, tb_lanes_bits(0x3ea897c8u));
        const tb_lanes v119 = tb_lanes_add_f(v117, v118);
        const tb_lanes v120 = tb_lanes_mul_f(v116, tb_lanes_bits(0x3d316914u));
        const tb_lanes v121 = tb_lanes_add_f(v119, v120);
        const tb_lanes v122 = tb_lanes_mul_f(v114, tb_lanes_bits(0x3d8d82e3u));
        const tb_lanes v123 = tb_lanes_mul_f(v115, tb_lanes_bits(0x3f6b6700u));
        const tb_lanes v124 = tb_lanes_add_f(v122, v123);
        const tb_lanes v125 = tb_lanes_mul_f(v116, tb_lanes_bits(0x3c3a28f1u));
        const tb_lanes v126 = tb_lanes_add_f(v124, v125);
        const tb_lanes v127 = tb_lanes_mul_f(v114, tb_lanes_bits(0x3c864742u));
        const tb_lanes v128 = tb_lanes_mul_f(v115, tb_lanes_bits(0x3db44051u));
        const tb_lanes v129 = tb_lanes_add_f(v127, v128);
        const tb_lanes v130 = tb_lanes_mul_f(v116, tb_lanes_bits(0x3f6545bcu));
        const tb_lanes v131 = tb_lanes_add_f(v129, v130);
        const tb_lanes v132 = tb_lanes_div_f(v121, tb_lanes_bits(0x461c4000u));
        const tb_lanes v133 = tb_lanes_div_f(v126, tb_lanes_bits(0x461c4000u));
        const tb_lanes v134 = tb_lanes_div_f(v131, tb_lanes_bits(0x461c4000u));
        const tb_lanes v151 = tb_lanes_max_f(v132, tb_lanes_bits(0x0u));
        const tb_lanes v152 = tb_lanes_max_f(v133, tb_lanes_bits(0x0u));
        const tb_lanes v153 = tb_lanes_max_f(v134, tb_lanes_bits(0x0u));
        const tb_lanes v154 = tb_lanes_pow_f(v151, tb_lanes_bits(0x3e232000u));
        const tb_lanes v155 = tb_lanes_pow_f(v152, tb_lanes_bits(0x3e232000u));
        const tb_lanes v156 = tb_lanes_pow_f(v153, tb_lanes_bits(0x3e232000u));
        const tb_lanes v157 = tb_lanes_mul_f(tb_lanes_bits(0x4196d000u), v154);
        const tb_lanes v158 = tb_lanes_mul_f(tb_lanes_bits(0x4196d000u), v155);
        const tb_lanes v159 = tb_lanes_mul_f(tb_lanes_bits(0x4196d000u), v156);
        const tb_lanes v160 = tb_lanes_add_f(tb_lanes_bits(0x3f560000u), v157);
        const tb_lanes v161 = tb_lanes_add_f(tb_lanes_bits(0x3f560000u), v158);
        const tb_lanes v162 = tb_lanes_add_f(tb_lanes_bits(0x3f560000u), v159);
        const tb_lanes v163 = tb_lanes_mul_f(tb_lanes_bits(0x41958000u), v154);
        const tb_lanes v164 = tb_lanes_mul_f(tb_lanes_bits(0x41958000u), v155);
        const tb_lanes v165 = tb_lanes_mul_f(tb_lanes_bits(0x41958000u), v156);
        const tb_lanes v166 = tb_lanes_add_f(tb_lanes_bits(0x3f800000u), v163);
        const tb_lanes v167 = tb_lanes_add_f(tb_lanes_bits(0x3f800000u), v164);
        const tb_lanes v168 = tb_lanes_add_f(tb_lanes_bits(0x3f800000u), v165);
        const tb_lanes v169 = tb_lanes_div_f(v160, v166);
        const tb_lanes v170 = tb_lanes_div_f(v161, v167);
        const tb_lanes v171 = tb_lanes_div_f(v162, v168);
        const tb_lanes v172 = tb_lanes_pow_f(v169, tb_lanes_bits(0x429db000u));
        const tb_lanes v173 = tb_lanes_pow_f(v170, tb_lanes_bits(0x429db000u));
        const tb_lanes v174 = tb_lanes_pow_f(v171, tb_lanes_bits(0x429db000u));
        out[0] = v172;
        out[1] = v173;
        out[2] = v174;
        out[3] = tb_lanes_bits(0x3f800000u);
        in += 4;
        out += 4;
    }
}
const tb_soft_shader TB_SOFT_NAME = {
    TB_SOFT_HASH, tb_soft_run, tb_soft_inputs, 1, tb_soft_outputs, 1,
    tb_soft_slots, 1, 4, 4, true, false};
/* coverage-on */
