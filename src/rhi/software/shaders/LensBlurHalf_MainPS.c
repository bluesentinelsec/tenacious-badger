/* clang-format off */
/* MainPS of /Engine/Private/LensBlurHalf.hlsl, written by badger-shaderc: do not edit (docs/shaders.md). */
/* coverage-off: which way a shader goes is its own tests' to cover */
#include "soft_shaders.h"

#define TB_SOFT_NAME tb_soft_shader_LensBlurHalf_MainPS
#define TB_SOFT_HASH UINT64_C(0x435ca8e757ace2f8)

static const tb_soft_part tb_soft_inputs[] = {
    {"SV_Position", 4, false},
};
static const tb_soft_part tb_soft_outputs[] = {
    {"SV_Target0", 4, false},
    {"SV_Target1", 4, false},
};
static const tb_soft_slot tb_soft_slots[] = {
    {false, 0, 48},
    {false, 0, 52},
    {true, 0, 56},
};
static void tb_soft_run(const tb_soft_context *context, size_t count,
                        const tb_lanes *in, tb_lanes *out)
{
    (void)context;
    (void)in;
    (void)out;
    const tb_lanes v54 = tb_soft_constant(context, 0, 0);
    const tb_lanes v55 = tb_soft_constant(context, 0, 4);
    const tb_lanes v58 = tb_soft_constant(context, 0, 8);
    const tb_lanes v59 = tb_soft_constant(context, 0, 12);
    const tb_lanes v60 = tb_lanes_mul_f(v58, tb_lanes_bits(0x3f000000u));
    const tb_lanes v61 = tb_lanes_mul_f(v59, tb_lanes_bits(0x3f000000u));
    const tb_lanes v88 = tb_soft_constant(context, 0, 44);
    const tb_lanes v121 = tb_soft_constant(context, 0, 44);
    const tb_lanes v132 = tb_lanes_neg_f(v61);
    const tb_lanes v159 = tb_soft_constant(context, 0, 44);
    const tb_lanes v170 = tb_lanes_neg_f(v60);
    const tb_lanes v197 = tb_soft_constant(context, 0, 44);
    const tb_lanes v208 = tb_soft_constant(context, 0, 64);
    const tb_lanes v209 = tb_soft_constant(context, 0, 68);
    const tb_lanes v220 = tb_soft_constant(context, 0, 20);
    const tb_lanes v224 = tb_soft_constant(context, 0, 16);
    const tb_lanes v229 = tb_soft_constant(context, 0, 32);
    const tb_lanes v230 = tb_soft_constant(context, 0, 36);
    const tb_lanes v233 = tb_soft_constant(context, 0, 40);
    const tb_lanes v234 = tb_lanes_neg_f(v233);
    const tb_lanes v235 = tb_soft_constant(context, 0, 40);
    for (size_t at = 0; at < count; at++)
    {
        const tb_lanes v56 = tb_lanes_mul_f(in[0], v54);
        const tb_lanes v57 = tb_lanes_mul_f(in[1], v55);
        const tb_lanes v62 = tb_lanes_sub_f(v56, v60);
        const tb_lanes v63 = tb_lanes_sub_f(v57, v61);
        const tb_lanes4 v64 = tb_soft_sample_level(&context->slots[0], &context->slots[2], v62, v63, tb_lanes_bits(0x0u));
        const tb_lanes v83 = tb_lanes_mul_f(v64.part[0], tb_lanes_bits(0x3e59b3d0u));
        const tb_lanes v84 = tb_lanes_mul_f(v64.part[1], tb_lanes_bits(0x3f371759u));
        const tb_lanes v85 = tb_lanes_add_f(v83, v84);
        const tb_lanes v86 = tb_lanes_mul_f(v64.part[2], tb_lanes_bits(0x3d93dd98u));
        const tb_lanes v87 = tb_lanes_add_f(v85, v86);
        const tb_lanes v89 = tb_lanes_mul_f(v87, v88);
        const tb_lanes v90 = tb_lanes_add_f(tb_lanes_bits(0x3f800000u), v89);
        const tb_lanes v91 = tb_lanes_div_f(tb_lanes_bits(0x3f800000u), v90);
        const tb_lanes v92 = tb_lanes_mul_f(v64.part[0], v91);
        const tb_lanes v93 = tb_lanes_mul_f(v64.part[1], v91);
        const tb_lanes v94 = tb_lanes_mul_f(v64.part[2], v91);
        const tb_lanes v95 = tb_lanes_add_f(v56, v60);
        const tb_lanes v96 = tb_lanes_add_f(v57, v61);
        const tb_lanes4 v97 = tb_soft_sample_level(&context->slots[0], &context->slots[2], v95, v96, tb_lanes_bits(0x0u));
        const tb_lanes v116 = tb_lanes_mul_f(v97.part[0], tb_lanes_bits(0x3e59b3d0u));
        const tb_lanes v117 = tb_lanes_mul_f(v97.part[1], tb_lanes_bits(0x3f371759u));
        const tb_lanes v118 = tb_lanes_add_f(v116, v117);
        const tb_lanes v119 = tb_lanes_mul_f(v97.part[2], tb_lanes_bits(0x3d93dd98u));
        const tb_lanes v120 = tb_lanes_add_f(v118, v119);
        const tb_lanes v122 = tb_lanes_mul_f(v120, v121);
        const tb_lanes v123 = tb_lanes_add_f(tb_lanes_bits(0x3f800000u), v122);
        const tb_lanes v124 = tb_lanes_div_f(tb_lanes_bits(0x3f800000u), v123);
        const tb_lanes v125 = tb_lanes_mul_f(v97.part[0], v124);
        const tb_lanes v126 = tb_lanes_mul_f(v97.part[1], v124);
        const tb_lanes v127 = tb_lanes_mul_f(v97.part[2], v124);
        const tb_lanes v128 = tb_lanes_add_f(v92, v125);
        const tb_lanes v129 = tb_lanes_add_f(v93, v126);
        const tb_lanes v130 = tb_lanes_add_f(v94, v127);
        const tb_lanes v131 = tb_lanes_add_f(v91, v124);
        const tb_lanes v133 = tb_lanes_add_f(v56, v60);
        const tb_lanes v134 = tb_lanes_add_f(v57, v132);
        const tb_lanes4 v135 = tb_soft_sample_level(&context->slots[0], &context->slots[2], v133, v134, tb_lanes_bits(0x0u));
        const tb_lanes v154 = tb_lanes_mul_f(v135.part[0], tb_lanes_bits(0x3e59b3d0u));
        const tb_lanes v155 = tb_lanes_mul_f(v135.part[1], tb_lanes_bits(0x3f371759u));
        const tb_lanes v156 = tb_lanes_add_f(v154, v155);
        const tb_lanes v157 = tb_lanes_mul_f(v135.part[2], tb_lanes_bits(0x3d93dd98u));
        const tb_lanes v158 = tb_lanes_add_f(v156, v157);
        const tb_lanes v160 = tb_lanes_mul_f(v158, v159);
        const tb_lanes v161 = tb_lanes_add_f(tb_lanes_bits(0x3f800000u), v160);
        const tb_lanes v162 = tb_lanes_div_f(tb_lanes_bits(0x3f800000u), v161);
        const tb_lanes v163 = tb_lanes_mul_f(v135.part[0], v162);
        const tb_lanes v164 = tb_lanes_mul_f(v135.part[1], v162);
        const tb_lanes v165 = tb_lanes_mul_f(v135.part[2], v162);
        const tb_lanes v166 = tb_lanes_add_f(v128, v163);
        const tb_lanes v167 = tb_lanes_add_f(v129, v164);
        const tb_lanes v168 = tb_lanes_add_f(v130, v165);
        const tb_lanes v169 = tb_lanes_add_f(v131, v162);
        const tb_lanes v171 = tb_lanes_add_f(v56, v170);
        const tb_lanes v172 = tb_lanes_add_f(v57, v61);
        const tb_lanes4 v173 = tb_soft_sample_level(&context->slots[0], &context->slots[2], v171, v172, tb_lanes_bits(0x0u));
        const tb_lanes v192 = tb_lanes_mul_f(v173.part[0], tb_lanes_bits(0x3e59b3d0u));
        const tb_lanes v193 = tb_lanes_mul_f(v173.part[1], tb_lanes_bits(0x3f371759u));
        const tb_lanes v194 = tb_lanes_add_f(v192, v193);
        const tb_lanes v195 = tb_lanes_mul_f(v173.part[2], tb_lanes_bits(0x3d93dd98u));
        const tb_lanes v196 = tb_lanes_add_f(v194, v195);
        const tb_lanes v198 = tb_lanes_mul_f(v196, v197);
        const tb_lanes v199 = tb_lanes_add_f(tb_lanes_bits(0x3f800000u), v198);
        const tb_lanes v200 = tb_lanes_div_f(tb_lanes_bits(0x3f800000u), v199);
        const tb_lanes v201 = tb_lanes_mul_f(v173.part[0], v200);
        const tb_lanes v202 = tb_lanes_mul_f(v173.part[1], v200);
        const tb_lanes v203 = tb_lanes_mul_f(v173.part[2], v200);
        const tb_lanes v204 = tb_lanes_add_f(v166, v201);
        const tb_lanes v205 = tb_lanes_add_f(v167, v202);
        const tb_lanes v206 = tb_lanes_add_f(v168, v203);
        const tb_lanes v207 = tb_lanes_add_f(v169, v200);
        const tb_lanes v210 = tb_lanes_mul_f(v56, v208);
        const tb_lanes v211 = tb_lanes_mul_f(v57, v209);
        const tb_lanes v212 = tb_lanes_f_to_i(v210);
        const tb_lanes v213 = tb_lanes_f_to_i(v211);
        const tb_lanes4 v214 = tb_soft_texel(&context->slots[1], v212, v213, tb_lanes_bits(0x0u));
        const tb_lanes v223 = tb_lanes_add_f(v214.part[0], v220);
        const tb_lanes v228 = tb_lanes_div_f(v223, v224);
        const tb_lanes v231 = tb_lanes_sub_f(v230, v228);
        const tb_lanes v232 = tb_lanes_mul_f(v229, v231);
        const tb_lanes v237 = tb_lanes_max_f(v232, v234);
        const tb_lanes v238 = tb_lanes_min_f(v237, v235);
        const tb_lanes v239 = tb_lanes_div_f(v204, v207);
        const tb_lanes v240 = tb_lanes_div_f(v205, v207);
        const tb_lanes v241 = tb_lanes_div_f(v206, v207);
        out[0] = v239;
        out[1] = v240;
        out[2] = v241;
        out[3] = v238;
        out[4] = v238;
        out[5] = tb_lanes_bits(0x0u);
        out[6] = tb_lanes_bits(0x0u);
        out[7] = tb_lanes_bits(0x0u);
        in += 4;
        out += 8;
    }
}
const tb_soft_shader TB_SOFT_NAME = {
    TB_SOFT_HASH, tb_soft_run, tb_soft_inputs, 1, tb_soft_outputs, 2,
    tb_soft_slots, 3, 4, 8, true, false};
/* coverage-on */
