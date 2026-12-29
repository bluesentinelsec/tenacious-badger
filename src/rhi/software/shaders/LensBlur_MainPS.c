/* clang-format off */
/* MainPS of /Engine/Private/LensBlur.hlsl, written by badger-shaderc: do not edit (docs/shaders.md). */
/* coverage-off: which way a shader goes is its own tests' to cover */
#include "soft_shaders.h"

#define TB_SOFT_NAME tb_soft_shader_LensBlur_MainPS
#define TB_SOFT_HASH UINT64_C(0xbcadf46904b11e7b)

static const tb_soft_part tb_soft_inputs[] = {
    {"SV_Position", 4, false},
};
static const tb_soft_part tb_soft_outputs[] = {
    {"SV_Target", 4, false},
};
static const tb_soft_slot tb_soft_slots[] = {
    {false, 0, 16},
    {false, 0, 20},
};
static void tb_soft_run(const tb_soft_context *context, size_t count,
                        const tb_lanes *in, tb_lanes *out)
{
    (void)context;
    (void)in;
    (void)out;
    const tb_lanes v91 = tb_soft_constant(context, 0, 28);
    const tb_lanes v96 = tb_soft_constant(context, 0, 32);
    const tb_lanes v97 = tb_soft_constant(context, 0, 36);
    const tb_lanes v152 = tb_soft_constant(context, 0, 24);
    const tb_lanes v163 = tb_soft_constant(context, 0, 24);
    const tb_lanes v164 = tb_lanes_u_to_f(v163);
    const tb_lanes v188 = tb_soft_constant(context, 0, 0);
    const tb_lanes v189 = tb_soft_constant(context, 0, 4);
    const tb_lanes v192 = tb_lanes_f_to_i(v188);
    const tb_lanes v193 = tb_lanes_f_to_i(v189);
    const tb_lanes v194 = tb_lanes_sub_i(v192, tb_lanes_bits(0x1u));
    const tb_lanes v195 = tb_lanes_sub_i(v193, tb_lanes_bits(0x1u));
    const tb_lanes v316 = tb_soft_constant(context, 0, 24);
    const tb_lanes v317 = tb_lanes_u_to_f(v316);
    for (size_t at = 0; at < count; at++)
    {
        tb_lanes x20 = tb_lanes_bits(0u);
        tb_lanes x21 = tb_lanes_bits(0u);
        tb_lanes x22 = tb_lanes_bits(0u);
        tb_lanes x23 = tb_lanes_bits(0u);
        tb_lanes x24 = tb_lanes_bits(0u);
        tb_lanes x25 = tb_lanes_bits(0u);
        tb_lanes x26 = tb_lanes_bits(0u);
        tb_lanes x27 = tb_lanes_bits(0u);
        tb_lanes x28 = tb_lanes_bits(0u);
        tb_lanes x29 = tb_lanes_bits(0u);
        tb_lanes x30 = tb_lanes_bits(0u);
        tb_lanes x31 = tb_lanes_bits(0u);
        tb_lanes x32 = tb_lanes_bits(0u);
        tb_lanes x33 = tb_lanes_bits(0u);
        tb_lanes x34 = tb_lanes_bits(0u);
        tb_lanes x35 = tb_lanes_bits(0u);
        tb_lanes x36 = tb_lanes_bits(0u);
        tb_lanes x37 = tb_lanes_bits(0u);
        tb_lanes x38 = tb_lanes_bits(0u);
        tb_lanes x39 = tb_lanes_bits(0u);
        tb_lanes x40 = tb_lanes_bits(0u);
        tb_lanes x41 = tb_lanes_bits(0u);
        tb_lanes x42 = tb_lanes_bits(0u);
        tb_lanes x43 = tb_lanes_bits(0u);
        tb_lanes x44 = tb_lanes_bits(0u);
        tb_lanes x45 = tb_lanes_bits(0u);
        tb_lanes x46 = tb_lanes_bits(0u);
        tb_lanes x47 = tb_lanes_bits(0u);
        tb_lanes x48 = tb_lanes_bits(0u);
        tb_lanes x49 = tb_lanes_bits(0u);
        tb_lanes x50 = tb_lanes_bits(0u);
        tb_lanes x145 = tb_lanes_bits(0u);
        tb_lanes x230 = tb_lanes_bits(0u);
        tb_lanes x231 = tb_lanes_bits(0u);
        tb_lanes x232 = tb_lanes_bits(0u);
        tb_lanes x259 = tb_lanes_bits(0u);
        tb_lanes x260 = tb_lanes_bits(0u);
        tb_lanes x261 = tb_lanes_bits(0u);
        x50 = tb_lanes_bits(0u);
        const tb_lanes v84 = tb_lanes_f_to_i(in[0]);
        const tb_lanes v85 = tb_lanes_f_to_i(in[1]);
        const tb_lanes4 v86 = tb_soft_texel(&context->slots[0], v84, v85, tb_lanes_bits(0x0u));
        const tb_lanes v92 = tb_lanes_div_f(in[0], v91);
        const tb_lanes v93 = tb_lanes_div_f(in[1], v91);
        const tb_lanes v94 = tb_lanes_f_to_i(v92);
        const tb_lanes v95 = tb_lanes_f_to_i(v93);
        const tb_lanes v98 = tb_lanes_min_i(v94, v96);
        const tb_lanes v99 = tb_lanes_min_i(v95, v97);
        const tb_lanes4 v100 = tb_soft_texel(&context->slots[1], v98, v99, tb_lanes_bits(0x0u));
        const tb_lanes v105 = tb_lanes_abs_f(v100.part[0]);
        const tb_lanes v106 = tb_lanes_lt_f(v105, tb_lanes_bits(0x3f000000u));
        if (tb_lanes_any(v106))
        {
            const tb_lanes v107 = x46;
            const tb_lanes v108 = tb_lanes_select(v106, v86.part[0], v107);
            x46 = v108;
            const tb_lanes v109 = x47;
            const tb_lanes v110 = tb_lanes_select(v106, v86.part[1], v109);
            x47 = v110;
            const tb_lanes v111 = x48;
            const tb_lanes v112 = tb_lanes_select(v106, v86.part[2], v111);
            x48 = v112;
            const tb_lanes v113 = x49;
            const tb_lanes v114 = tb_lanes_select(v106, tb_lanes_bits(0x0u), v113);
            x49 = v114;
            x50 = tb_lanes_or(x50, v106);
        }
        const tb_lanes v116 = tb_lanes_not(x50);
        if (tb_lanes_any(v116))
        {
            const tb_lanes v117 = tb_lanes_abs_f(v86.part[3]);
            const tb_lanes v118 = x20;
            const tb_lanes v119 = tb_lanes_select(v116, v117, v118);
            x20 = v119;
            const tb_lanes v120 = tb_lanes_rem_i(v84, tb_lanes_bits(0x3u));
            const tb_lanes v121 = tb_lanes_rem_i(v85, tb_lanes_bits(0x3u));
            const tb_lanes v122 = tb_lanes_mul_i(v121, tb_lanes_bits(0x3u));
            const tb_lanes v123 = tb_lanes_add_i(v120, v122);
            const tb_lanes v124 = tb_lanes_i_to_f(v123);
            const tb_lanes v125 = x21;
            const tb_lanes v126 = tb_lanes_select(v116, v124, v125);
            x21 = v126;
            const tb_lanes v127 = x22;
            const tb_lanes v128 = tb_lanes_select(v116, v86.part[0], v127);
            x22 = v128;
            const tb_lanes v129 = x23;
            const tb_lanes v130 = tb_lanes_select(v116, v86.part[1], v129);
            x23 = v130;
            const tb_lanes v131 = x24;
            const tb_lanes v132 = tb_lanes_select(v116, v86.part[2], v131);
            x24 = v132;
            const tb_lanes v133 = x25;
            const tb_lanes v134 = tb_lanes_select(v116, tb_lanes_bits(0x3f800000u), v133);
            x25 = v134;
            const tb_lanes v135 = x26;
            const tb_lanes v136 = tb_lanes_select(v116, tb_lanes_bits(0x0u), v135);
            x26 = v136;
            const tb_lanes v137 = x27;
            const tb_lanes v138 = tb_lanes_select(v116, tb_lanes_bits(0x0u), v137);
            x27 = v138;
            const tb_lanes v139 = x28;
            const tb_lanes v140 = tb_lanes_select(v116, tb_lanes_bits(0x0u), v139);
            x28 = v140;
            const tb_lanes v141 = x29;
            const tb_lanes v142 = tb_lanes_select(v116, tb_lanes_bits(0x0u), v141);
            x29 = v142;
            const tb_lanes v143 = x30;
            const tb_lanes v144 = tb_lanes_select(v116, tb_lanes_bits(0x0u), v143);
            x30 = v144;
            x145 = tb_lanes_bits(0u);
            for (;;)
            {
                const tb_lanes v147 = tb_lanes_not(x145);
                const tb_lanes v148 = tb_lanes_and(v116, v147);
                const tb_lanes v149 = tb_lanes_not(x50);
                const tb_lanes v150 = tb_lanes_and(v148, v149);
                if (!tb_lanes_any(v150))
                {
                    break;
                }
                const tb_lanes v151 = x30;
                const tb_lanes v153 = tb_lanes_lt_u(v151, v152);
                const tb_lanes v154 = tb_lanes_not(v153);
                const tb_lanes v155 = tb_lanes_and(v150, v154);
                x145 = tb_lanes_or(x145, v155);
                const tb_lanes v157 = tb_lanes_not(x145);
                const tb_lanes v158 = tb_lanes_and(v150, v157);
                if (tb_lanes_any(v158))
                {
                    const tb_lanes v159 = tb_lanes_u_to_f(v151);
                    const tb_lanes v160 = tb_lanes_add_f(v126, tb_lanes_bits(0x3f000000u));
                    const tb_lanes v161 = tb_lanes_div_f(v160, tb_lanes_bits(0x41100000u));
                    const tb_lanes v162 = tb_lanes_add_f(v159, v161);
                    const tb_lanes v165 = tb_lanes_div_f(v162, v164);
                    const tb_lanes v166 = tb_lanes_sqrt_f(v165);
                    const tb_lanes v167 = tb_lanes_mul_f(v105, v166);
                    const tb_lanes v168 = x31;
                    const tb_lanes v169 = tb_lanes_select(v158, v167, v168);
                    x31 = v169;
                    const tb_lanes v170 = tb_lanes_u_to_f(v151);
                    const tb_lanes v171 = tb_lanes_mul_f(v170, tb_lanes_bits(0x401998ffu));
                    const tb_lanes v172 = tb_lanes_mul_f(v126, tb_lanes_bits(0x3f32b8c2u));
                    const tb_lanes v173 = tb_lanes_add_f(v171, v172);
                    const tb_lanes v174 = x32;
                    const tb_lanes v175 = tb_lanes_select(v158, v173, v174);
                    x32 = v175;
                    const tb_lanes v176 = tb_lanes_cos_f(v175);
                    const tb_lanes v177 = tb_lanes_sin_f(v175);
                    const tb_lanes v178 = tb_lanes_mul_f(v176, v169);
                    const tb_lanes v179 = tb_lanes_mul_f(v177, v169);
                    const tb_lanes v180 = tb_lanes_add_f(in[0], v178);
                    const tb_lanes v181 = tb_lanes_add_f(in[1], v179);
                    const tb_lanes v182 = tb_lanes_f_to_i(v180);
                    const tb_lanes v183 = tb_lanes_f_to_i(v181);
                    const tb_lanes v184 = x33;
                    const tb_lanes v185 = tb_lanes_select(v158, v182, v184);
                    x33 = v185;
                    const tb_lanes v186 = x34;
                    const tb_lanes v187 = tb_lanes_select(v158, v183, v186);
                    x34 = v187;
                    const tb_lanes v197 = tb_lanes_max_i(v185, tb_lanes_bits(0x0u));
                    const tb_lanes v198 = tb_lanes_min_i(v197, v194);
                    const tb_lanes v200 = tb_lanes_max_i(v187, tb_lanes_bits(0x0u));
                    const tb_lanes v201 = tb_lanes_min_i(v200, v195);
                    const tb_lanes4 v202 = tb_soft_texel(&context->slots[0], v198, v201, tb_lanes_bits(0x0u));
                    const tb_lanes v207 = x35;
                    const tb_lanes v208 = tb_lanes_select(v158, v202.part[0], v207);
                    x35 = v208;
                    const tb_lanes v209 = x36;
                    const tb_lanes v210 = tb_lanes_select(v158, v202.part[1], v209);
                    x36 = v210;
                    const tb_lanes v211 = x37;
                    const tb_lanes v212 = tb_lanes_select(v158, v202.part[2], v211);
                    x37 = v212;
                    const tb_lanes v213 = x38;
                    const tb_lanes v214 = tb_lanes_select(v158, v202.part[3], v213);
                    x38 = v214;
                    const tb_lanes v215 = tb_lanes_abs_f(v214);
                    const tb_lanes v216 = tb_lanes_max_f(v215, tb_lanes_bits(0x3f800000u));
                    const tb_lanes v217 = x39;
                    const tb_lanes v218 = tb_lanes_select(v158, v216, v217);
                    x39 = v218;
                    const tb_lanes v219 = tb_lanes_sub_f(v86.part[3], v214);
                    const tb_lanes v220 = tb_lanes_mul_f(tb_lanes_bits(0x3f000000u), v219);
                    const tb_lanes v221 = tb_lanes_add_f(tb_lanes_bits(0x3f000000u), v220);
                    const tb_lanes v225 = tb_lanes_max_f(v221, tb_lanes_bits(0x0u));
                    const tb_lanes v226 = tb_lanes_min_f(v225, tb_lanes_bits(0x3f800000u));
                    const tb_lanes v227 = x40;
                    const tb_lanes v228 = tb_lanes_select(v158, v226, v227);
                    x40 = v228;
                    const tb_lanes v229 = tb_lanes_abs_f(v214);
                    const tb_lanes v234 = x230;
                    const tb_lanes v235 = tb_lanes_select(v158, v229, v234);
                    x230 = v235;
                    const tb_lanes v236 = x231;
                    const tb_lanes v237 = tb_lanes_select(v158, v169, v236);
                    x231 = v237;
                    const tb_lanes v238 = tb_lanes_sub_f(v235, v237);
                    const tb_lanes v239 = tb_lanes_add_f(v238, tb_lanes_bits(0x3f000000u));
                    const tb_lanes v243 = tb_lanes_max_f(v239, tb_lanes_bits(0x0u));
                    const tb_lanes v244 = tb_lanes_min_f(v243, tb_lanes_bits(0x3f800000u));
                    const tb_lanes v245 = x232;
                    const tb_lanes v246 = tb_lanes_select(v158, v244, v245);
                    x232 = v246;
                    const tb_lanes v247 = tb_lanes_mul_f(v228, v246);
                    const tb_lanes v248 = tb_lanes_mul_f(v105, v105);
                    const tb_lanes v249 = tb_lanes_mul_f(v247, v248);
                    const tb_lanes v250 = tb_lanes_mul_f(v218, v218);
                    const tb_lanes v251 = tb_lanes_div_f(v249, v250);
                    const tb_lanes v252 = x41;
                    const tb_lanes v253 = tb_lanes_select(v158, v251, v252);
                    x41 = v253;
                    const tb_lanes v254 = x22;
                    const tb_lanes v255 = x23;
                    const tb_lanes v256 = x24;
                    const tb_lanes v257 = x25;
                    const tb_lanes v258 = tb_lanes_sub_f(tb_lanes_bits(0x3f800000u), v228);
                    const tb_lanes v263 = x259;
                    const tb_lanes v264 = tb_lanes_select(v158, v119, v263);
                    x259 = v264;
                    const tb_lanes v265 = x260;
                    const tb_lanes v266 = tb_lanes_select(v158, v169, v265);
                    x260 = v266;
                    const tb_lanes v267 = tb_lanes_sub_f(v264, v266);
                    const tb_lanes v268 = tb_lanes_add_f(v267, tb_lanes_bits(0x3f000000u));
                    const tb_lanes v272 = tb_lanes_max_f(v268, tb_lanes_bits(0x0u));
                    const tb_lanes v273 = tb_lanes_min_f(v272, tb_lanes_bits(0x3f800000u));
                    const tb_lanes v274 = x261;
                    const tb_lanes v275 = tb_lanes_select(v158, v273, v274);
                    x261 = v275;
                    const tb_lanes v276 = tb_lanes_mul_f(v258, v275);
                    const tb_lanes v277 = tb_lanes_mul_f(v208, v276);
                    const tb_lanes v278 = tb_lanes_mul_f(v210, v276);
                    const tb_lanes v279 = tb_lanes_mul_f(v212, v276);
                    const tb_lanes v280 = tb_lanes_mul_f(tb_lanes_bits(0x3f800000u), v276);
                    const tb_lanes v281 = tb_lanes_add_f(v254, v277);
                    const tb_lanes v282 = tb_lanes_add_f(v255, v278);
                    const tb_lanes v283 = tb_lanes_add_f(v256, v279);
                    const tb_lanes v284 = tb_lanes_add_f(v257, v280);
                    const tb_lanes v285 = tb_lanes_select(v158, v281, v254);
                    x22 = v285;
                    const tb_lanes v286 = tb_lanes_select(v158, v282, v255);
                    x23 = v286;
                    const tb_lanes v287 = tb_lanes_select(v158, v283, v256);
                    x24 = v287;
                    const tb_lanes v288 = tb_lanes_select(v158, v284, v257);
                    x25 = v288;
                    const tb_lanes v289 = x26;
                    const tb_lanes v290 = x27;
                    const tb_lanes v291 = x28;
                    const tb_lanes v292 = x29;
                    const tb_lanes v293 = tb_lanes_mul_f(v208, v253);
                    const tb_lanes v294 = tb_lanes_mul_f(v210, v253);
                    const tb_lanes v295 = tb_lanes_mul_f(v212, v253);
                    const tb_lanes v296 = tb_lanes_mul_f(tb_lanes_bits(0x3f800000u), v253);
                    const tb_lanes v297 = tb_lanes_add_f(v289, v293);
                    const tb_lanes v298 = tb_lanes_add_f(v290, v294);
                    const tb_lanes v299 = tb_lanes_add_f(v291, v295);
                    const tb_lanes v300 = tb_lanes_add_f(v292, v296);
                    const tb_lanes v301 = tb_lanes_select(v158, v297, v289);
                    x26 = v301;
                    const tb_lanes v302 = tb_lanes_select(v158, v298, v290);
                    x27 = v302;
                    const tb_lanes v303 = tb_lanes_select(v158, v299, v291);
                    x28 = v303;
                    const tb_lanes v304 = tb_lanes_select(v158, v300, v292);
                    x29 = v304;
                }
                const tb_lanes v305 = tb_lanes_not(x145);
                const tb_lanes v306 = tb_lanes_and(v150, v305);
                const tb_lanes v307 = tb_lanes_not(x50);
                const tb_lanes v308 = tb_lanes_and(v306, v307);
                const tb_lanes v309 = x30;
                const tb_lanes v310 = tb_lanes_add_i(v309, tb_lanes_bits(0x1u));
                const tb_lanes v311 = tb_lanes_select(v308, v310, v309);
                x30 = v311;
            }
            const tb_lanes v312 = x26;
            const tb_lanes v313 = x27;
            const tb_lanes v314 = x28;
            const tb_lanes v315 = x29;
            const tb_lanes v318 = tb_lanes_div_f(v315, v317);
            const tb_lanes v322 = tb_lanes_max_f(v318, tb_lanes_bits(0x0u));
            const tb_lanes v323 = tb_lanes_min_f(v322, tb_lanes_bits(0x3f800000u));
            const tb_lanes v324 = x42;
            const tb_lanes v325 = tb_lanes_select(v116, v323, v324);
            x42 = v325;
            const tb_lanes v326 = x22;
            const tb_lanes v327 = x23;
            const tb_lanes v328 = x24;
            const tb_lanes v329 = x25;
            const tb_lanes v330 = tb_lanes_div_f(v326, v329);
            const tb_lanes v331 = tb_lanes_div_f(v327, v329);
            const tb_lanes v332 = tb_lanes_div_f(v328, v329);
            const tb_lanes v333 = x43;
            const tb_lanes v334 = tb_lanes_select(v116, v330, v333);
            x43 = v334;
            const tb_lanes v335 = x44;
            const tb_lanes v336 = tb_lanes_select(v116, v331, v335);
            x44 = v336;
            const tb_lanes v337 = x45;
            const tb_lanes v338 = tb_lanes_select(v116, v332, v337);
            x45 = v338;
            const tb_lanes v339 = tb_lanes_max_f(v315, tb_lanes_bits(0x3727c5acu));
            const tb_lanes v340 = tb_lanes_div_f(v312, v339);
            const tb_lanes v341 = tb_lanes_div_f(v313, v339);
            const tb_lanes v342 = tb_lanes_div_f(v314, v339);
            const tb_lanes v344 = tb_lanes_sub_f(v340, v334);
            const tb_lanes v345 = tb_lanes_mul_f(v325, v344);
            const tb_lanes v346 = tb_lanes_add_f(v334, v345);
            const tb_lanes v348 = tb_lanes_sub_f(v341, v336);
            const tb_lanes v349 = tb_lanes_mul_f(v325, v348);
            const tb_lanes v350 = tb_lanes_add_f(v336, v349);
            const tb_lanes v352 = tb_lanes_sub_f(v342, v338);
            const tb_lanes v353 = tb_lanes_mul_f(v325, v352);
            const tb_lanes v354 = tb_lanes_add_f(v338, v353);
            const tb_lanes v355 = x46;
            const tb_lanes v356 = tb_lanes_select(v116, v346, v355);
            x46 = v356;
            const tb_lanes v357 = x47;
            const tb_lanes v358 = tb_lanes_select(v116, v350, v357);
            x47 = v358;
            const tb_lanes v359 = x48;
            const tb_lanes v360 = tb_lanes_select(v116, v354, v359);
            x48 = v360;
            const tb_lanes v361 = x49;
            const tb_lanes v362 = tb_lanes_select(v116, v325, v361);
            x49 = v362;
            x50 = tb_lanes_or(x50, v116);
        }
        const tb_lanes v363 = x46;
        const tb_lanes v364 = x47;
        const tb_lanes v365 = x48;
        const tb_lanes v366 = x49;
        out[0] = v363;
        out[1] = v364;
        out[2] = v365;
        out[3] = v366;
        in += 4;
        out += 4;
    }
}
const tb_soft_shader TB_SOFT_NAME = {
    TB_SOFT_HASH, tb_soft_run, tb_soft_inputs, 1, tb_soft_outputs, 1,
    tb_soft_slots, 2, 4, 4, true, false};
/* coverage-on */
