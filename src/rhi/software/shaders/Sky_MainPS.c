/* clang-format off */
/* MainPS of /Engine/Private/Sky.hlsl, written by badger-shaderc: do not edit (docs/shaders.md). */
/* coverage-off: which way a shader goes is its own tests' to cover */
#include "soft_shaders.h"

#define TB_SOFT_NAME tb_soft_shader_Sky_MainPS
#define TB_SOFT_HASH UINT64_C(0x7e5f013ed9a6d26a)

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
    const tb_lanes v124 = tb_lanes_sub_f(v112, v108);
    const tb_lanes v128 = tb_lanes_sub_f(v113, v109);
    const tb_lanes v132 = tb_lanes_sub_f(v114, v110);
    const tb_lanes v143 = tb_soft_constant(context, 1, 64);
    const tb_lanes v144 = tb_soft_constant(context, 1, 68);
    const tb_lanes v145 = tb_soft_constant(context, 1, 72);
    const tb_lanes v147 = tb_soft_constant(context, 1, 48);
    const tb_lanes v148 = tb_soft_constant(context, 1, 52);
    const tb_lanes v149 = tb_soft_constant(context, 1, 56);
    const tb_lanes v153 = tb_lanes_sub_f(v147, v143);
    const tb_lanes v157 = tb_lanes_sub_f(v148, v144);
    const tb_lanes v161 = tb_lanes_sub_f(v149, v145);
    const tb_lanes v168 = tb_soft_constant(context, 1, 96);
    const tb_lanes v169 = tb_soft_constant(context, 1, 100);
    const tb_lanes v170 = tb_soft_constant(context, 1, 104);
    const tb_lanes v191 = tb_soft_constant(context, 1, 108);
    const tb_lanes v196 = tb_soft_constant(context, 1, 108);
    const tb_lanes v226 = tb_soft_constant(context, 1, 124);
    const tb_lanes v232 = tb_soft_constant(context, 1, 112);
    const tb_lanes v233 = tb_soft_constant(context, 1, 116);
    const tb_lanes v234 = tb_soft_constant(context, 1, 120);
    const tb_lanes v249 = tb_soft_constant(context, 1, 112);
    const tb_lanes v250 = tb_soft_constant(context, 1, 116);
    const tb_lanes v251 = tb_soft_constant(context, 1, 120);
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
            const tb_lanes v121 = tb_lanes_max_f(v117, tb_lanes_bits(0x0u));
            const tb_lanes v122 = tb_lanes_min_f(v121, tb_lanes_bits(0x3f800000u));
            const tb_lanes v125 = tb_lanes_mul_f(v122, v124);
            const tb_lanes v126 = tb_lanes_add_f(v108, v125);
            const tb_lanes v129 = tb_lanes_mul_f(v122, v128);
            const tb_lanes v130 = tb_lanes_add_f(v109, v129);
            const tb_lanes v133 = tb_lanes_mul_f(v122, v132);
            const tb_lanes v134 = tb_lanes_add_f(v110, v133);
            const tb_lanes v135 = x86;
            const tb_lanes v136 = tb_lanes_select(v82, v126, v135);
            x86 = v136;
            const tb_lanes v137 = x87;
            const tb_lanes v138 = tb_lanes_select(v82, v130, v137);
            x87 = v138;
            const tb_lanes v139 = x88;
            const tb_lanes v140 = tb_lanes_select(v82, v134, v139);
            x88 = v140;
            const tb_lanes v141 = tb_lanes_le_f(tb_lanes_bits(0x0u), v105);
            const tb_lanes v142 = tb_lanes_and(v82, v141);
            if (tb_lanes_any(v142))
            {
                const tb_lanes v151 = tb_lanes_sqrt_f(v105);
                const tb_lanes v154 = tb_lanes_mul_f(v151, v153);
                const tb_lanes v155 = tb_lanes_add_f(v143, v154);
                const tb_lanes v158 = tb_lanes_mul_f(v151, v157);
                const tb_lanes v159 = tb_lanes_add_f(v144, v158);
                const tb_lanes v162 = tb_lanes_mul_f(v151, v161);
                const tb_lanes v163 = tb_lanes_add_f(v145, v162);
                const tb_lanes v164 = tb_lanes_select(v142, v155, v136);
                x86 = v164;
                const tb_lanes v165 = tb_lanes_select(v142, v159, v138);
                x87 = v165;
                const tb_lanes v166 = tb_lanes_select(v142, v163, v140);
                x88 = v166;
            }
            const tb_lanes v172 = tb_lanes_mul_f(v103, v168);
            const tb_lanes v173 = tb_lanes_mul_f(v105, v169);
            const tb_lanes v174 = tb_lanes_add_f(v172, v173);
            const tb_lanes v175 = tb_lanes_mul_f(v107, v170);
            const tb_lanes v176 = tb_lanes_add_f(v174, v175);
            const tb_lanes v177 = x89;
            const tb_lanes v178 = tb_lanes_select(v82, v176, v177);
            x89 = v178;
            const tb_lanes v180 = tb_lanes_ddx_f(v178);
            const tb_lanes v181 = tb_lanes_abs_f(v180);
            const tb_lanes v182 = tb_lanes_ddy_f(v178);
            const tb_lanes v183 = tb_lanes_abs_f(v182);
            const tb_lanes v184 = tb_lanes_add_f(v181, v183);
            const tb_lanes v185 = tb_lanes_max_f(v184, tb_lanes_bits(0x358637bdu));
            const tb_lanes v186 = x90;
            const tb_lanes v187 = tb_lanes_select(v82, v185, v186);
            x90 = v187;
            const tb_lanes v192 = tb_lanes_sub_f(v191, v187);
            const tb_lanes v197 = tb_lanes_add_f(v196, v187);
            const tb_lanes v199 = tb_lanes_sub_f(v178, v192);
            const tb_lanes v200 = tb_lanes_sub_f(v197, v192);
            const tb_lanes v201 = tb_lanes_div_f(v199, v200);
            const tb_lanes v204 = tb_lanes_max_f(v201, tb_lanes_bits(0x0u));
            const tb_lanes v205 = tb_lanes_min_f(v204, tb_lanes_bits(0x3f800000u));
            const tb_lanes v208 = tb_lanes_mul_f(tb_lanes_bits(0x40000000u), v205);
            const tb_lanes v209 = tb_lanes_sub_f(tb_lanes_bits(0x40400000u), v208);
            const tb_lanes v210 = tb_lanes_mul_f(v205, v205);
            const tb_lanes v211 = tb_lanes_mul_f(v210, v209);
            const tb_lanes v212 = x91;
            const tb_lanes v213 = tb_lanes_select(v82, v211, v212);
            x91 = v213;
            const tb_lanes v217 = tb_lanes_max_f(v178, tb_lanes_bits(0x0u));
            const tb_lanes v218 = tb_lanes_min_f(v217, tb_lanes_bits(0x3f800000u));
            const tb_lanes v219 = tb_lanes_pow_f(v218, tb_lanes_bits(0x42800000u));
            const tb_lanes v220 = tb_lanes_mul_f(v219, tb_lanes_bits(0x3e800000u));
            const tb_lanes v221 = x92;
            const tb_lanes v222 = tb_lanes_select(v82, v220, v221);
            x92 = v222;
            const tb_lanes v227 = x93;
            const tb_lanes v228 = tb_lanes_select(v82, v226, v227);
            x93 = v228;
            const tb_lanes v229 = x86;
            const tb_lanes v230 = x87;
            const tb_lanes v231 = x88;
            const tb_lanes v236 = tb_lanes_mul_f(v213, v228);
            const tb_lanes v238 = tb_lanes_sub_f(v232, v229);
            const tb_lanes v239 = tb_lanes_mul_f(v236, v238);
            const tb_lanes v240 = tb_lanes_add_f(v229, v239);
            const tb_lanes v242 = tb_lanes_sub_f(v233, v230);
            const tb_lanes v243 = tb_lanes_mul_f(v236, v242);
            const tb_lanes v244 = tb_lanes_add_f(v230, v243);
            const tb_lanes v246 = tb_lanes_sub_f(v234, v231);
            const tb_lanes v247 = tb_lanes_mul_f(v236, v246);
            const tb_lanes v248 = tb_lanes_add_f(v231, v247);
            const tb_lanes v253 = tb_lanes_mul_f(v249, v222);
            const tb_lanes v254 = tb_lanes_mul_f(v250, v222);
            const tb_lanes v255 = tb_lanes_mul_f(v251, v222);
            const tb_lanes v256 = tb_lanes_mul_f(v253, v228);
            const tb_lanes v257 = tb_lanes_mul_f(v254, v228);
            const tb_lanes v258 = tb_lanes_mul_f(v255, v228);
            const tb_lanes v259 = tb_lanes_add_f(v240, v256);
            const tb_lanes v260 = tb_lanes_add_f(v244, v257);
            const tb_lanes v261 = tb_lanes_add_f(v248, v258);
            const tb_lanes v262 = tb_lanes_select(v82, v259, v229);
            x86 = v262;
            const tb_lanes v263 = tb_lanes_select(v82, v260, v230);
            x87 = v263;
            const tb_lanes v264 = tb_lanes_select(v82, v261, v231);
            x88 = v264;
            const tb_lanes v265 = x94;
            const tb_lanes v266 = tb_lanes_select(v82, v262, v265);
            x94 = v266;
            const tb_lanes v267 = x95;
            const tb_lanes v268 = tb_lanes_select(v82, v263, v267);
            x95 = v268;
            const tb_lanes v269 = x96;
            const tb_lanes v270 = tb_lanes_select(v82, v264, v269);
            x96 = v270;
            const tb_lanes v271 = x18;
            const tb_lanes v272 = tb_lanes_select(v82, v266, v271);
            x18 = v272;
            const tb_lanes v273 = x19;
            const tb_lanes v274 = tb_lanes_select(v82, v268, v273);
            x19 = v274;
            const tb_lanes v275 = x20;
            const tb_lanes v276 = tb_lanes_select(v82, v270, v275);
            x20 = v276;
            const tb_lanes v277 = x21;
            const tb_lanes v278 = tb_lanes_select(v82, tb_lanes_bits(0x3f800000u), v277);
            x21 = v278;
            x22 = tb_lanes_or(x22, v82);
        }
        const tb_lanes v279 = x18;
        const tb_lanes v280 = x19;
        const tb_lanes v281 = x20;
        const tb_lanes v282 = x21;
        out[0] = v279;
        out[1] = v280;
        out[2] = v281;
        out[3] = v282;
        in += 6;
        out += 4;
    }
}
const tb_soft_shader TB_SOFT_NAME = {
    TB_SOFT_HASH, tb_soft_run, tb_soft_inputs, 2, tb_soft_outputs, 1,
    tb_soft_slots, 2, 6, 4, true, false};
/* coverage-on */
