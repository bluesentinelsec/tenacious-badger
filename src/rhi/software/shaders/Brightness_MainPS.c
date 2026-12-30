/* clang-format off */
/* MainPS of /Engine/Private/Brightness.hlsl, written by badger-shaderc: do not edit (docs/shaders.md). */
/* coverage-off: which way a shader goes is its own tests' to cover */
#include "soft_shaders.h"

#define TB_SOFT_NAME tb_soft_shader_Brightness_MainPS
#define TB_SOFT_HASH UINT64_C(0x5fea907bc3022347)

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
    const tb_lanes v28 = tb_soft_constant(context, 0, 16);
    const tb_lanes v29 = tb_soft_constant(context, 0, 20);
    const tb_lanes v30 = tb_soft_constant(context, 0, 24);
    const tb_lanes v31 = tb_soft_constant(context, 0, 28);
    const tb_lanes v32 = tb_soft_constant(context, 0, 32);
    const tb_lanes v33 = tb_soft_constant(context, 0, 36);
    const tb_lanes v34 = tb_soft_constant(context, 0, 40);
    const tb_lanes v36 = tb_soft_constant(context, 0, 48);
    const tb_lanes v37 = tb_soft_constant(context, 0, 52);
    const tb_lanes v38 = tb_soft_constant(context, 0, 56);
    const tb_lanes v40 = tb_soft_constant(context, 0, 4);
    const tb_lanes v70 = tb_lanes_eq_f(v31, tb_lanes_bits(0x0u));
    for (size_t at = 0; at < count; at++)
    {
        tb_lanes x57 = tb_lanes_bits(0u);
        tb_lanes x58 = tb_lanes_bits(0u);
        tb_lanes x59 = tb_lanes_bits(0u);
        tb_lanes x60 = tb_lanes_bits(0u);
        tb_lanes x61 = tb_lanes_bits(0u);
        tb_lanes x62 = tb_lanes_bits(0u);
        tb_lanes x63 = tb_lanes_bits(0u);
        tb_lanes x64 = tb_lanes_bits(0u);
        tb_lanes x65 = tb_lanes_bits(0u);
        tb_lanes x66 = tb_lanes_bits(0u);
        tb_lanes x101 = tb_lanes_bits(0u);
        tb_lanes x102 = tb_lanes_bits(0u);
        tb_lanes x103 = tb_lanes_bits(0u);
        tb_lanes x104 = tb_lanes_bits(0u);
        tb_lanes x105 = tb_lanes_bits(0u);
        tb_lanes x106 = tb_lanes_bits(0u);
        tb_lanes x179 = tb_lanes_bits(0u);
        tb_lanes x180 = tb_lanes_bits(0u);
        tb_lanes x181 = tb_lanes_bits(0u);
        tb_lanes x182 = tb_lanes_bits(0u);
        tb_lanes x183 = tb_lanes_bits(0u);
        tb_lanes x184 = tb_lanes_bits(0u);
        tb_lanes x227 = tb_lanes_bits(0u);
        tb_lanes x228 = tb_lanes_bits(0u);
        tb_lanes x229 = tb_lanes_bits(0u);
        tb_lanes x230 = tb_lanes_bits(0u);
        tb_lanes x231 = tb_lanes_bits(0u);
        tb_lanes x232 = tb_lanes_bits(0u);
        tb_lanes x233 = tb_lanes_bits(0u);
        const tb_lanes v21 = tb_lanes_f_to_i(in[0]);
        const tb_lanes v22 = tb_lanes_f_to_i(in[1]);
        const tb_lanes4 v23 = tb_soft_texel(&context->slots[0], v21, v22, tb_lanes_bits(0x0u));
        x66 = tb_lanes_bits(0u);
        if (tb_lanes_any(v70))
        {
            const tb_lanes v80 = tb_lanes_lt_f(v23.part[0], tb_lanes_bits(0x3f800000u));
            const tb_lanes v81 = tb_lanes_lt_f(v23.part[1], tb_lanes_bits(0x3f800000u));
            const tb_lanes v82 = tb_lanes_lt_f(v23.part[2], tb_lanes_bits(0x3f800000u));
            const tb_lanes v83 = tb_lanes_max_f(v23.part[0], tb_lanes_bits(0x0u));
            const tb_lanes v84 = tb_lanes_max_f(v23.part[1], tb_lanes_bits(0x0u));
            const tb_lanes v85 = tb_lanes_max_f(v23.part[2], tb_lanes_bits(0x0u));
            const tb_lanes v86 = tb_lanes_pow_f(v83, v40);
            const tb_lanes v87 = tb_lanes_pow_f(v84, v40);
            const tb_lanes v88 = tb_lanes_pow_f(v85, v40);
            const tb_lanes v90 = tb_lanes_select(v80, v86, v23.part[0]);
            const tb_lanes v92 = tb_lanes_select(v81, v87, v23.part[1]);
            const tb_lanes v94 = tb_lanes_select(v82, v88, v23.part[2]);
            x63 = v90;
            x64 = v92;
            x65 = v94;
            x66 = tb_lanes_or(x66, tb_lanes_bits(0xffffffffu));
        }
        const tb_lanes v97 = tb_lanes_not(x66);
        if (tb_lanes_any(v97))
        {
            const tb_lanes v98 = tb_lanes_max_f(v23.part[0], tb_lanes_bits(0x0u));
            const tb_lanes v99 = tb_lanes_max_f(v23.part[1], tb_lanes_bits(0x0u));
            const tb_lanes v100 = tb_lanes_max_f(v23.part[2], tb_lanes_bits(0x0u));
            const tb_lanes v113 = x101;
            const tb_lanes v114 = tb_lanes_select(v97, v98, v113);
            x101 = v114;
            const tb_lanes v115 = x102;
            const tb_lanes v116 = tb_lanes_select(v97, v99, v115);
            x102 = v116;
            const tb_lanes v117 = x103;
            const tb_lanes v118 = tb_lanes_select(v97, v100, v117);
            x103 = v118;
            const tb_lanes v119 = tb_lanes_le_f(v114, tb_lanes_bits(0x3d25aee6u));
            const tb_lanes v120 = tb_lanes_le_f(v116, tb_lanes_bits(0x3d25aee6u));
            const tb_lanes v121 = tb_lanes_le_f(v118, tb_lanes_bits(0x3d25aee6u));
            const tb_lanes v122 = tb_lanes_div_f(v114, tb_lanes_bits(0x414eb852u));
            const tb_lanes v123 = tb_lanes_div_f(v116, tb_lanes_bits(0x414eb852u));
            const tb_lanes v124 = tb_lanes_div_f(v118, tb_lanes_bits(0x414eb852u));
            const tb_lanes v125 = tb_lanes_max_f(v114, tb_lanes_bits(0x3d25aee6u));
            const tb_lanes v126 = tb_lanes_max_f(v116, tb_lanes_bits(0x3d25aee6u));
            const tb_lanes v127 = tb_lanes_max_f(v118, tb_lanes_bits(0x3d25aee6u));
            const tb_lanes v128 = tb_lanes_add_f(v125, tb_lanes_bits(0x3d6147aeu));
            const tb_lanes v129 = tb_lanes_add_f(v126, tb_lanes_bits(0x3d6147aeu));
            const tb_lanes v130 = tb_lanes_add_f(v127, tb_lanes_bits(0x3d6147aeu));
            const tb_lanes v131 = tb_lanes_div_f(v128, tb_lanes_bits(0x3f870a3du));
            const tb_lanes v132 = tb_lanes_div_f(v129, tb_lanes_bits(0x3f870a3du));
            const tb_lanes v133 = tb_lanes_div_f(v130, tb_lanes_bits(0x3f870a3du));
            const tb_lanes v134 = tb_lanes_pow_f(v131, tb_lanes_bits(0x4019999au));
            const tb_lanes v135 = tb_lanes_pow_f(v132, tb_lanes_bits(0x4019999au));
            const tb_lanes v136 = tb_lanes_pow_f(v133, tb_lanes_bits(0x4019999au));
            const tb_lanes v138 = tb_lanes_select(v119, v122, v134);
            const tb_lanes v140 = tb_lanes_select(v120, v123, v135);
            const tb_lanes v142 = tb_lanes_select(v121, v124, v136);
            const tb_lanes v143 = x104;
            const tb_lanes v144 = tb_lanes_select(v97, v138, v143);
            x104 = v144;
            const tb_lanes v145 = x105;
            const tb_lanes v146 = tb_lanes_select(v97, v140, v145);
            x105 = v146;
            const tb_lanes v147 = x106;
            const tb_lanes v148 = tb_lanes_select(v97, v142, v147);
            x106 = v148;
            const tb_lanes v149 = x57;
            const tb_lanes v150 = tb_lanes_select(v97, v144, v149);
            x57 = v150;
            const tb_lanes v151 = x58;
            const tb_lanes v152 = tb_lanes_select(v97, v146, v151);
            x58 = v152;
            const tb_lanes v153 = x59;
            const tb_lanes v154 = tb_lanes_select(v97, v148, v153);
            x59 = v154;
            const tb_lanes v155 = tb_lanes_mul_f(v28, v150);
            const tb_lanes v156 = tb_lanes_mul_f(v29, v152);
            const tb_lanes v157 = tb_lanes_add_f(v155, v156);
            const tb_lanes v158 = tb_lanes_mul_f(v30, v154);
            const tb_lanes v159 = tb_lanes_add_f(v157, v158);
            const tb_lanes v160 = tb_lanes_mul_f(v32, v150);
            const tb_lanes v161 = tb_lanes_mul_f(v33, v152);
            const tb_lanes v162 = tb_lanes_add_f(v160, v161);
            const tb_lanes v163 = tb_lanes_mul_f(v34, v154);
            const tb_lanes v164 = tb_lanes_add_f(v162, v163);
            const tb_lanes v165 = tb_lanes_mul_f(v36, v150);
            const tb_lanes v166 = tb_lanes_mul_f(v37, v152);
            const tb_lanes v167 = tb_lanes_add_f(v165, v166);
            const tb_lanes v168 = tb_lanes_mul_f(v38, v154);
            const tb_lanes v169 = tb_lanes_add_f(v167, v168);
            const tb_lanes v170 = x60;
            const tb_lanes v171 = tb_lanes_select(v97, v159, v170);
            x60 = v171;
            const tb_lanes v172 = x61;
            const tb_lanes v173 = tb_lanes_select(v97, v164, v172);
            x61 = v173;
            const tb_lanes v174 = x62;
            const tb_lanes v175 = tb_lanes_select(v97, v169, v174);
            x62 = v175;
            const tb_lanes v176 = tb_lanes_max_f(v171, tb_lanes_bits(0x0u));
            const tb_lanes v177 = tb_lanes_max_f(v173, tb_lanes_bits(0x0u));
            const tb_lanes v178 = tb_lanes_max_f(v175, tb_lanes_bits(0x0u));
            const tb_lanes v191 = x179;
            const tb_lanes v192 = tb_lanes_select(v97, v176, v191);
            x179 = v192;
            const tb_lanes v193 = x180;
            const tb_lanes v194 = tb_lanes_select(v97, v177, v193);
            x180 = v194;
            const tb_lanes v195 = x181;
            const tb_lanes v196 = tb_lanes_select(v97, v178, v195);
            x181 = v196;
            const tb_lanes v197 = tb_lanes_le_f(v192, tb_lanes_bits(0x3b4d2e1cu));
            const tb_lanes v198 = tb_lanes_le_f(v194, tb_lanes_bits(0x3b4d2e1cu));
            const tb_lanes v199 = tb_lanes_le_f(v196, tb_lanes_bits(0x3b4d2e1cu));
            const tb_lanes v200 = tb_lanes_mul_f(v192, tb_lanes_bits(0x414eb852u));
            const tb_lanes v201 = tb_lanes_mul_f(v194, tb_lanes_bits(0x414eb852u));
            const tb_lanes v202 = tb_lanes_mul_f(v196, tb_lanes_bits(0x414eb852u));
            const tb_lanes v203 = tb_lanes_max_f(v192, tb_lanes_bits(0x3b4d2e1cu));
            const tb_lanes v204 = tb_lanes_max_f(v194, tb_lanes_bits(0x3b4d2e1cu));
            const tb_lanes v205 = tb_lanes_max_f(v196, tb_lanes_bits(0x3b4d2e1cu));
            const tb_lanes v206 = tb_lanes_pow_f(v203, tb_lanes_bits(0x3ed55555u));
            const tb_lanes v207 = tb_lanes_pow_f(v204, tb_lanes_bits(0x3ed55555u));
            const tb_lanes v208 = tb_lanes_pow_f(v205, tb_lanes_bits(0x3ed55555u));
            const tb_lanes v209 = tb_lanes_mul_f(tb_lanes_bits(0x3f870a3du), v206);
            const tb_lanes v210 = tb_lanes_mul_f(tb_lanes_bits(0x3f870a3du), v207);
            const tb_lanes v211 = tb_lanes_mul_f(tb_lanes_bits(0x3f870a3du), v208);
            const tb_lanes v212 = tb_lanes_sub_f(v209, tb_lanes_bits(0x3d6147aeu));
            const tb_lanes v213 = tb_lanes_sub_f(v210, tb_lanes_bits(0x3d6147aeu));
            const tb_lanes v214 = tb_lanes_sub_f(v211, tb_lanes_bits(0x3d6147aeu));
            const tb_lanes v216 = tb_lanes_select(v197, v200, v212);
            const tb_lanes v218 = tb_lanes_select(v198, v201, v213);
            const tb_lanes v220 = tb_lanes_select(v199, v202, v214);
            const tb_lanes v221 = x182;
            const tb_lanes v222 = tb_lanes_select(v97, v216, v221);
            x182 = v222;
            const tb_lanes v223 = x183;
            const tb_lanes v224 = tb_lanes_select(v97, v218, v223);
            x183 = v224;
            const tb_lanes v225 = x184;
            const tb_lanes v226 = tb_lanes_select(v97, v220, v225);
            x184 = v226;
            const tb_lanes v236 = x227;
            const tb_lanes v237 = tb_lanes_select(v97, v222, v236);
            x227 = v237;
            const tb_lanes v238 = x228;
            const tb_lanes v239 = tb_lanes_select(v97, v224, v238);
            x228 = v239;
            const tb_lanes v240 = x229;
            const tb_lanes v241 = tb_lanes_select(v97, v226, v240);
            x229 = v241;
            const tb_lanes v242 = x230;
            const tb_lanes v243 = tb_lanes_select(v97, v40, v242);
            x230 = v243;
            const tb_lanes v244 = tb_lanes_lt_f(v237, tb_lanes_bits(0x3f800000u));
            const tb_lanes v245 = tb_lanes_lt_f(v239, tb_lanes_bits(0x3f800000u));
            const tb_lanes v246 = tb_lanes_lt_f(v241, tb_lanes_bits(0x3f800000u));
            const tb_lanes v247 = tb_lanes_max_f(v237, tb_lanes_bits(0x0u));
            const tb_lanes v248 = tb_lanes_max_f(v239, tb_lanes_bits(0x0u));
            const tb_lanes v249 = tb_lanes_max_f(v241, tb_lanes_bits(0x0u));
            const tb_lanes v250 = tb_lanes_pow_f(v247, v243);
            const tb_lanes v251 = tb_lanes_pow_f(v248, v243);
            const tb_lanes v252 = tb_lanes_pow_f(v249, v243);
            const tb_lanes v254 = tb_lanes_select(v244, v250, v237);
            const tb_lanes v256 = tb_lanes_select(v245, v251, v239);
            const tb_lanes v258 = tb_lanes_select(v246, v252, v241);
            const tb_lanes v259 = x231;
            const tb_lanes v260 = tb_lanes_select(v97, v254, v259);
            x231 = v260;
            const tb_lanes v261 = x232;
            const tb_lanes v262 = tb_lanes_select(v97, v256, v261);
            x232 = v262;
            const tb_lanes v263 = x233;
            const tb_lanes v264 = tb_lanes_select(v97, v258, v263);
            x233 = v264;
            const tb_lanes v265 = x63;
            const tb_lanes v266 = tb_lanes_select(v97, v260, v265);
            x63 = v266;
            const tb_lanes v267 = x64;
            const tb_lanes v268 = tb_lanes_select(v97, v262, v267);
            x64 = v268;
            const tb_lanes v269 = x65;
            const tb_lanes v270 = tb_lanes_select(v97, v264, v269);
            x65 = v270;
            x66 = tb_lanes_or(x66, v97);
        }
        const tb_lanes v271 = x63;
        const tb_lanes v272 = x64;
        const tb_lanes v273 = x65;
        out[0] = v271;
        out[1] = v272;
        out[2] = v273;
        out[3] = tb_lanes_bits(0x3f800000u);
        in += 4;
        out += 4;
    }
}
const tb_soft_shader TB_SOFT_NAME = {
    TB_SOFT_HASH, tb_soft_run, tb_soft_inputs, 1, tb_soft_outputs, 1,
    tb_soft_slots, 1, 4, 4, true, false};
/* coverage-on */
