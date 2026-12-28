/* clang-format off */
/* MainPS of /Engine/Private/Sky.hlsl, written by badger-shaderc: do not edit (docs/shaders.md). */
/* coverage-off: which way a shader goes is its own tests' to cover */
#include "soft_shaders.h"

#define TB_SOFT_NAME tb_soft_shader_Sky_MainPS
#define TB_SOFT_HASH UINT64_C(0x78518580a42bd993)

static const tb_soft_part tb_soft_inputs[] = {
    {"SV_Position", 4, false},
    {"TEXCOORD0", 2, false},
};
static const tb_soft_part tb_soft_outputs[] = {
    {"SV_Target", 4, false},
};
static const tb_soft_slot tb_soft_slots[] = {
    {false, 1, 132},
    {true, 1, 136},
};
static void tb_soft_run(const tb_soft_context *context, size_t count,
                        const tb_lanes *in, tb_lanes *out)
{
    (void)context;
    (void)in;
    (void)out;
    const tb_lanes v26 = tb_soft_constant(context, 1, 0);
    const tb_lanes v27 = tb_soft_constant(context, 1, 4);
    const tb_lanes v28 = tb_soft_constant(context, 1, 8);
    const tb_lanes v30 = tb_soft_constant(context, 1, 16);
    const tb_lanes v31 = tb_soft_constant(context, 1, 20);
    const tb_lanes v32 = tb_soft_constant(context, 1, 24);
    const tb_lanes v40 = tb_soft_constant(context, 1, 32);
    const tb_lanes v41 = tb_soft_constant(context, 1, 36);
    const tb_lanes v42 = tb_soft_constant(context, 1, 40);
    const tb_lanes v59 = tb_soft_constant(context, 1, 128);
    const tb_lanes v63 = tb_lanes_ne_i(v59, tb_lanes_bits(0x0u));
    const tb_lanes v108 = tb_soft_constant(context, 1, 64);
    const tb_lanes v109 = tb_soft_constant(context, 1, 68);
    const tb_lanes v110 = tb_soft_constant(context, 1, 72);
    const tb_lanes v112 = tb_soft_constant(context, 1, 80);
    const tb_lanes v113 = tb_soft_constant(context, 1, 84);
    const tb_lanes v114 = tb_soft_constant(context, 1, 88);
    const tb_lanes v122 = tb_lanes_sub_f(v112, v108);
    const tb_lanes v125 = tb_lanes_sub_f(v113, v109);
    const tb_lanes v128 = tb_lanes_sub_f(v114, v110);
    const tb_lanes v139 = tb_soft_constant(context, 1, 64);
    const tb_lanes v140 = tb_soft_constant(context, 1, 68);
    const tb_lanes v141 = tb_soft_constant(context, 1, 72);
    const tb_lanes v143 = tb_soft_constant(context, 1, 48);
    const tb_lanes v144 = tb_soft_constant(context, 1, 52);
    const tb_lanes v145 = tb_soft_constant(context, 1, 56);
    const tb_lanes v148 = tb_lanes_sub_f(v143, v139);
    const tb_lanes v151 = tb_lanes_sub_f(v144, v140);
    const tb_lanes v154 = tb_lanes_sub_f(v145, v141);
    const tb_lanes v161 = tb_soft_constant(context, 1, 96);
    const tb_lanes v162 = tb_soft_constant(context, 1, 100);
    const tb_lanes v163 = tb_soft_constant(context, 1, 104);
    const tb_lanes v183 = tb_soft_constant(context, 1, 108);
    const tb_lanes v188 = tb_soft_constant(context, 1, 108);
    const tb_lanes v216 = tb_soft_constant(context, 1, 124);
    const tb_lanes v222 = tb_soft_constant(context, 1, 112);
    const tb_lanes v223 = tb_soft_constant(context, 1, 116);
    const tb_lanes v224 = tb_soft_constant(context, 1, 120);
    const tb_lanes v236 = tb_soft_constant(context, 1, 112);
    const tb_lanes v237 = tb_soft_constant(context, 1, 116);
    const tb_lanes v238 = tb_soft_constant(context, 1, 120);
    for (size_t at = 0; at < count; at++)
    {
        tb_lanes x18 = tb_lanes_bits(0u);
        tb_lanes x19 = tb_lanes_bits(0u);
        tb_lanes x20 = tb_lanes_bits(0u);
        tb_lanes x21 = tb_lanes_bits(0u);
        tb_lanes x22 = tb_lanes_bits(0u);
        tb_lanes x83 = tb_lanes_bits(0u);
        tb_lanes x84 = tb_lanes_bits(0u);
        tb_lanes x85 = tb_lanes_bits(0u);
        tb_lanes x86 = tb_lanes_bits(0u);
        tb_lanes x87 = tb_lanes_bits(0u);
        tb_lanes x88 = tb_lanes_bits(0u);
        tb_lanes x89 = tb_lanes_bits(0u);
        tb_lanes x90 = tb_lanes_bits(0u);
        tb_lanes x91 = tb_lanes_bits(0u);
        tb_lanes x92 = tb_lanes_bits(0u);
        tb_lanes x93 = tb_lanes_bits(0u);
        tb_lanes x94 = tb_lanes_bits(0u);
        tb_lanes x95 = tb_lanes_bits(0u);
        tb_lanes x96 = tb_lanes_bits(0u);
        x22 = tb_lanes_bits(0u);
        const tb_lanes v34 = tb_lanes_mul_f(in[4], v30);
        const tb_lanes v35 = tb_lanes_mul_f(in[4], v31);
        const tb_lanes v36 = tb_lanes_mul_f(in[4], v32);
        const tb_lanes v37 = tb_lanes_add_f(v26, v34);
        const tb_lanes v38 = tb_lanes_add_f(v27, v35);
        const tb_lanes v39 = tb_lanes_add_f(v28, v36);
        const tb_lanes v44 = tb_lanes_mul_f(in[5], v40);
        const tb_lanes v45 = tb_lanes_mul_f(in[5], v41);
        const tb_lanes v46 = tb_lanes_mul_f(in[5], v42);
        const tb_lanes v47 = tb_lanes_add_f(v37, v44);
        const tb_lanes v48 = tb_lanes_add_f(v38, v45);
        const tb_lanes v49 = tb_lanes_add_f(v39, v46);
        const tb_lanes v50 = tb_lanes_mul_f(v47, v47);
        const tb_lanes v51 = tb_lanes_mul_f(v48, v48);
        const tb_lanes v52 = tb_lanes_add_f(v50, v51);
        const tb_lanes v53 = tb_lanes_mul_f(v49, v49);
        const tb_lanes v54 = tb_lanes_add_f(v52, v53);
        const tb_lanes v55 = tb_lanes_rsqrt_f(v54);
        const tb_lanes v56 = tb_lanes_mul_f(v47, v55);
        const tb_lanes v57 = tb_lanes_mul_f(v48, v55);
        const tb_lanes v58 = tb_lanes_mul_f(v49, v55);
        if (tb_lanes_any(v63))
        {
            const tb_lanes4 v75 = tb_soft_sample_cube(&context->slots[0], &context->slots[1], v56, v57, v58, tb_lanes_bits(0x0u));
            x18 = v75.part[0];
            x19 = v75.part[1];
            x20 = v75.part[2];
            x21 = tb_lanes_bits(0x3f800000u);
            x22 = tb_lanes_or(x22, tb_lanes_bits(0xffffffffu));
        }
        const tb_lanes v82 = tb_lanes_not(x22);
        if (tb_lanes_any(v82))
        {
            const tb_lanes v102 = x83;
            const tb_lanes v103 = tb_lanes_select(v82, v56, v102);
            x83 = v103;
            const tb_lanes v104 = x84;
            const tb_lanes v105 = tb_lanes_select(v82, v57, v104);
            x84 = v105;
            const tb_lanes v106 = x85;
            const tb_lanes v107 = tb_lanes_select(v82, v58, v106);
            x85 = v107;
            const tb_lanes v116 = tb_lanes_neg_f(v105);
            const tb_lanes v117 = tb_lanes_mul_f(v116, tb_lanes_bits(0x41400000u));
            const tb_lanes v120 = tb_lanes_max_f(v117, tb_lanes_bits(0x0u));
            const tb_lanes v121 = tb_lanes_min_f(v120, tb_lanes_bits(0x3f800000u));
            const tb_lanes v123 = tb_lanes_mul_f(v121, v122);
            const tb_lanes v124 = tb_lanes_add_f(v108, v123);
            const tb_lanes v126 = tb_lanes_mul_f(v121, v125);
            const tb_lanes v127 = tb_lanes_add_f(v109, v126);
            const tb_lanes v129 = tb_lanes_mul_f(v121, v128);
            const tb_lanes v130 = tb_lanes_add_f(v110, v129);
            const tb_lanes v131 = x86;
            const tb_lanes v132 = tb_lanes_select(v82, v124, v131);
            x86 = v132;
            const tb_lanes v133 = x87;
            const tb_lanes v134 = tb_lanes_select(v82, v127, v133);
            x87 = v134;
            const tb_lanes v135 = x88;
            const tb_lanes v136 = tb_lanes_select(v82, v130, v135);
            x88 = v136;
            const tb_lanes v137 = tb_lanes_le_f(tb_lanes_bits(0x0u), v105);
            const tb_lanes v138 = tb_lanes_and(v82, v137);
            if (tb_lanes_any(v138))
            {
                const tb_lanes v147 = tb_lanes_sqrt_f(v105);
                const tb_lanes v149 = tb_lanes_mul_f(v147, v148);
                const tb_lanes v150 = tb_lanes_add_f(v139, v149);
                const tb_lanes v152 = tb_lanes_mul_f(v147, v151);
                const tb_lanes v153 = tb_lanes_add_f(v140, v152);
                const tb_lanes v155 = tb_lanes_mul_f(v147, v154);
                const tb_lanes v156 = tb_lanes_add_f(v141, v155);
                const tb_lanes v157 = tb_lanes_select(v138, v150, v132);
                x86 = v157;
                const tb_lanes v158 = tb_lanes_select(v138, v153, v134);
                x87 = v158;
                const tb_lanes v159 = tb_lanes_select(v138, v156, v136);
                x88 = v159;
            }
            const tb_lanes v165 = tb_lanes_mul_f(v103, v161);
            const tb_lanes v166 = tb_lanes_mul_f(v105, v162);
            const tb_lanes v167 = tb_lanes_add_f(v165, v166);
            const tb_lanes v168 = tb_lanes_mul_f(v107, v163);
            const tb_lanes v169 = tb_lanes_add_f(v167, v168);
            const tb_lanes v170 = x89;
            const tb_lanes v171 = tb_lanes_select(v82, v169, v170);
            x89 = v171;
            const tb_lanes v172 = tb_lanes_ddy_f(v171);
            const tb_lanes v173 = tb_lanes_abs_f(v172);
            const tb_lanes v174 = tb_lanes_ddx_f(v171);
            const tb_lanes v175 = tb_lanes_abs_f(v174);
            const tb_lanes v176 = tb_lanes_add_f(v175, v173);
            const tb_lanes v177 = tb_lanes_max_f(v176, tb_lanes_bits(0x358637bdu));
            const tb_lanes v178 = x90;
            const tb_lanes v179 = tb_lanes_select(v82, v177, v178);
            x90 = v179;
            const tb_lanes v184 = tb_lanes_sub_f(v183, v179);
            const tb_lanes v189 = tb_lanes_add_f(v188, v179);
            const tb_lanes v190 = tb_lanes_sub_f(v171, v184);
            const tb_lanes v191 = tb_lanes_sub_f(v189, v184);
            const tb_lanes v192 = tb_lanes_div_f(v190, v191);
            const tb_lanes v195 = tb_lanes_max_f(v192, tb_lanes_bits(0x0u));
            const tb_lanes v196 = tb_lanes_min_f(v195, tb_lanes_bits(0x3f800000u));
            const tb_lanes v198 = tb_lanes_mul_f(tb_lanes_bits(0x40000000u), v196);
            const tb_lanes v200 = tb_lanes_sub_f(tb_lanes_bits(0x40400000u), v198);
            const tb_lanes v201 = tb_lanes_mul_f(v196, v196);
            const tb_lanes v202 = tb_lanes_mul_f(v201, v200);
            const tb_lanes v203 = x91;
            const tb_lanes v204 = tb_lanes_select(v82, v202, v203);
            x91 = v204;
            const tb_lanes v207 = tb_lanes_max_f(v171, tb_lanes_bits(0x0u));
            const tb_lanes v208 = tb_lanes_min_f(v207, tb_lanes_bits(0x3f800000u));
            const tb_lanes v209 = tb_lanes_pow_f(v208, tb_lanes_bits(0x42800000u));
            const tb_lanes v210 = tb_lanes_mul_f(v209, tb_lanes_bits(0x3e800000u));
            const tb_lanes v211 = x92;
            const tb_lanes v212 = tb_lanes_select(v82, v210, v211);
            x92 = v212;
            const tb_lanes v217 = x93;
            const tb_lanes v218 = tb_lanes_select(v82, v216, v217);
            x93 = v218;
            const tb_lanes v219 = x86;
            const tb_lanes v220 = x87;
            const tb_lanes v221 = x88;
            const tb_lanes v226 = tb_lanes_mul_f(v204, v218);
            const tb_lanes v227 = tb_lanes_sub_f(v222, v219);
            const tb_lanes v228 = tb_lanes_mul_f(v226, v227);
            const tb_lanes v229 = tb_lanes_add_f(v219, v228);
            const tb_lanes v230 = tb_lanes_sub_f(v223, v220);
            const tb_lanes v231 = tb_lanes_mul_f(v226, v230);
            const tb_lanes v232 = tb_lanes_add_f(v220, v231);
            const tb_lanes v233 = tb_lanes_sub_f(v224, v221);
            const tb_lanes v234 = tb_lanes_mul_f(v226, v233);
            const tb_lanes v235 = tb_lanes_add_f(v221, v234);
            const tb_lanes v240 = tb_lanes_mul_f(v236, v212);
            const tb_lanes v241 = tb_lanes_mul_f(v237, v212);
            const tb_lanes v242 = tb_lanes_mul_f(v238, v212);
            const tb_lanes v243 = tb_lanes_mul_f(v240, v218);
            const tb_lanes v244 = tb_lanes_mul_f(v241, v218);
            const tb_lanes v245 = tb_lanes_mul_f(v242, v218);
            const tb_lanes v246 = tb_lanes_add_f(v229, v243);
            const tb_lanes v247 = tb_lanes_add_f(v232, v244);
            const tb_lanes v248 = tb_lanes_add_f(v235, v245);
            const tb_lanes v249 = tb_lanes_select(v82, v246, v219);
            x86 = v249;
            const tb_lanes v250 = tb_lanes_select(v82, v247, v220);
            x87 = v250;
            const tb_lanes v251 = tb_lanes_select(v82, v248, v221);
            x88 = v251;
            const tb_lanes v252 = x94;
            const tb_lanes v253 = tb_lanes_select(v82, v249, v252);
            x94 = v253;
            const tb_lanes v254 = x95;
            const tb_lanes v255 = tb_lanes_select(v82, v250, v254);
            x95 = v255;
            const tb_lanes v256 = x96;
            const tb_lanes v257 = tb_lanes_select(v82, v251, v256);
            x96 = v257;
            const tb_lanes v258 = x18;
            const tb_lanes v259 = tb_lanes_select(v82, v253, v258);
            x18 = v259;
            const tb_lanes v260 = x19;
            const tb_lanes v261 = tb_lanes_select(v82, v255, v260);
            x19 = v261;
            const tb_lanes v262 = x20;
            const tb_lanes v263 = tb_lanes_select(v82, v257, v262);
            x20 = v263;
            const tb_lanes v264 = x21;
            const tb_lanes v265 = tb_lanes_select(v82, tb_lanes_bits(0x3f800000u), v264);
            x21 = v265;
            x22 = tb_lanes_or(x22, v82);
        }
        const tb_lanes v266 = x18;
        const tb_lanes v267 = x19;
        const tb_lanes v268 = x20;
        const tb_lanes v269 = x21;
        out[0] = v266;
        out[1] = v267;
        out[2] = v268;
        out[3] = v269;
        in += 6;
        out += 4;
    }
}
const tb_soft_shader TB_SOFT_NAME = {
    TB_SOFT_HASH, tb_soft_run, tb_soft_inputs, 2, tb_soft_outputs, 1,
    tb_soft_slots, 2, 6, 4, true, false};
/* coverage-on */
