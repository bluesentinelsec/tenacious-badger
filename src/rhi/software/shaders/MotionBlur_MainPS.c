/* clang-format off */
/* MainPS of /Engine/Private/MotionBlur.hlsl, written by badger-shaderc: do not edit (docs/shaders.md). */
/* coverage-off: which way a shader goes is its own tests' to cover */
#include "soft_shaders.h"

#define TB_SOFT_NAME tb_soft_shader_MotionBlur_MainPS
#define TB_SOFT_HASH UINT64_C(0x75cb45b38b3c91eb)

static const tb_soft_part tb_soft_inputs[] = {
    {"SV_Position", 4, false},
};
static const tb_soft_part tb_soft_outputs[] = {
    {"SV_Target", 4, false},
};
static const tb_soft_slot tb_soft_slots[] = {
    {false, 0, 0},
    {false, 0, 4},
    {false, 0, 8},
    {true, 0, 12},
};
static void tb_soft_run(const tb_soft_context *context, size_t count,
                        const tb_lanes *in, tb_lanes *out)
{
    (void)context;
    (void)in;
    (void)out;
    const tb_lanes v90 = tb_soft_constant(context, 0, 32);
    const tb_lanes v91 = tb_soft_constant(context, 0, 36);
    const tb_lanes v111 = tb_soft_constant(context, 0, 16);
    const tb_lanes v112 = tb_soft_constant(context, 0, 20);
    const tb_lanes v135 = tb_soft_constant(context, 0, 40);
    const tb_lanes v144 = tb_soft_constant(context, 0, 48);
    const tb_lanes v145 = tb_soft_constant(context, 0, 52);
    const tb_lanes v215 = tb_soft_constant(context, 0, 44);
    const tb_lanes v224 = tb_soft_constant(context, 0, 44);
    const tb_lanes v225 = tb_lanes_u_to_f(v224);
    const tb_lanes v249 = tb_soft_constant(context, 0, 16);
    const tb_lanes v250 = tb_soft_constant(context, 0, 20);
    const tb_lanes v253 = tb_lanes_sub_f(v249, tb_lanes_bits(0x3f000000u));
    const tb_lanes v254 = tb_lanes_sub_f(v250, tb_lanes_bits(0x3f000000u));
    const tb_lanes v354 = tb_soft_constant(context, 0, 24);
    const tb_lanes v355 = tb_soft_constant(context, 0, 28);
    const tb_lanes v385 = tb_soft_constant(context, 0, 44);
    const tb_lanes v386 = tb_lanes_u_to_f(v385);
    const tb_lanes v395 = tb_soft_constant(context, 0, 44);
    const tb_lanes v396 = tb_lanes_u_to_f(v395);
    for (size_t at = 0; at < count; at++)
    {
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
        tb_lanes x51 = tb_lanes_bits(0u);
        tb_lanes x52 = tb_lanes_bits(0u);
        tb_lanes x53 = tb_lanes_bits(0u);
        tb_lanes x54 = tb_lanes_bits(0u);
        tb_lanes x55 = tb_lanes_bits(0u);
        tb_lanes x208 = tb_lanes_bits(0u);
        tb_lanes x278 = tb_lanes_bits(0u);
        tb_lanes x279 = tb_lanes_bits(0u);
        tb_lanes x280 = tb_lanes_bits(0u);
        tb_lanes x309 = tb_lanes_bits(0u);
        tb_lanes x310 = tb_lanes_bits(0u);
        tb_lanes x311 = tb_lanes_bits(0u);
        tb_lanes x328 = tb_lanes_bits(0u);
        tb_lanes x329 = tb_lanes_bits(0u);
        tb_lanes x330 = tb_lanes_bits(0u);
        x55 = tb_lanes_bits(0u);
        const tb_lanes v92 = tb_lanes_mul_f(in[0], v90);
        const tb_lanes v93 = tb_lanes_mul_f(in[1], v91);
        const tb_lanes4 v94 = tb_soft_sample_level(&context->slots[0], &context->slots[3], v92, v93, tb_lanes_bits(0x0u));
        const tb_lanes v105 = tb_lanes_mul_f(in[0], tb_lanes_bits(0x3d897143u));
        const tb_lanes v106 = tb_lanes_mul_f(in[1], tb_lanes_bits(0x3bbf4590u));
        const tb_lanes v107 = tb_lanes_add_f(v105, v106);
        const tb_lanes v108 = tb_lanes_frac_f(v107);
        const tb_lanes v109 = tb_lanes_mul_f(tb_lanes_bits(0x4253ee82u), v108);
        const tb_lanes v110 = tb_lanes_frac_f(v109);
        const tb_lanes v115 = tb_lanes_mul_f(v92, v111);
        const tb_lanes v116 = tb_lanes_mul_f(v93, v112);
        const tb_lanes v117 = tb_lanes_add_f(in[1], tb_lanes_bits(0x41880000u));
        const tb_lanes v118 = tb_lanes_add_f(in[0], tb_lanes_bits(0x41880000u));
        const tb_lanes v125 = tb_lanes_mul_f(v117, tb_lanes_bits(0x3d897143u));
        const tb_lanes v126 = tb_lanes_mul_f(v118, tb_lanes_bits(0x3bbf4590u));
        const tb_lanes v127 = tb_lanes_add_f(v125, v126);
        const tb_lanes v128 = tb_lanes_frac_f(v127);
        const tb_lanes v129 = tb_lanes_mul_f(tb_lanes_bits(0x4253ee82u), v128);
        const tb_lanes v130 = tb_lanes_frac_f(v129);
        const tb_lanes v131 = tb_lanes_sub_f(v110, tb_lanes_bits(0x3f000000u));
        const tb_lanes v132 = tb_lanes_sub_f(v130, tb_lanes_bits(0x3f000000u));
        const tb_lanes v133 = tb_lanes_mul_f(v131, tb_lanes_bits(0x3f000000u));
        const tb_lanes v134 = tb_lanes_mul_f(v132, tb_lanes_bits(0x3f000000u));
        const tb_lanes v136 = tb_lanes_div_f(v115, v135);
        const tb_lanes v137 = tb_lanes_div_f(v116, v135);
        const tb_lanes v138 = tb_lanes_add_f(v136, v133);
        const tb_lanes v139 = tb_lanes_add_f(v137, v134);
        const tb_lanes v140 = tb_lanes_floor_f(v138);
        const tb_lanes v141 = tb_lanes_floor_f(v139);
        const tb_lanes v142 = tb_lanes_f_to_i(v140);
        const tb_lanes v143 = tb_lanes_f_to_i(v141);
        const tb_lanes v147 = tb_lanes_max_i(v142, tb_lanes_bits(0x0u));
        const tb_lanes v148 = tb_lanes_min_i(v147, v144);
        const tb_lanes v150 = tb_lanes_max_i(v143, tb_lanes_bits(0x0u));
        const tb_lanes v151 = tb_lanes_min_i(v150, v145);
        const tb_lanes4 v152 = tb_soft_texel(&context->slots[2], v148, v151, tb_lanes_bits(0x0u));
        const tb_lanes v157 = tb_lanes_mul_f(v152.part[0], v152.part[0]);
        const tb_lanes v158 = tb_lanes_mul_f(v152.part[1], v152.part[1]);
        const tb_lanes v159 = tb_lanes_add_f(v157, v158);
        const tb_lanes v160 = tb_lanes_sqrt_f(v159);
        const tb_lanes v161 = tb_lanes_le_f(v160, tb_lanes_bits(0x3f000000u));
        if (tb_lanes_any(v161))
        {
            const tb_lanes v162 = x51;
            const tb_lanes v163 = tb_lanes_select(v161, v94.part[0], v162);
            x51 = v163;
            const tb_lanes v164 = x52;
            const tb_lanes v165 = tb_lanes_select(v161, v94.part[1], v164);
            x52 = v165;
            const tb_lanes v166 = x53;
            const tb_lanes v167 = tb_lanes_select(v161, v94.part[2], v166);
            x53 = v167;
            const tb_lanes v168 = x54;
            const tb_lanes v169 = tb_lanes_select(v161, v94.part[3], v168);
            x54 = v169;
            x55 = tb_lanes_or(x55, v161);
        }
        const tb_lanes v171 = tb_lanes_not(x55);
        if (tb_lanes_any(v171))
        {
            const tb_lanes v172 = tb_lanes_f_to_i(v115);
            const tb_lanes v173 = tb_lanes_f_to_i(v116);
            const tb_lanes4 v174 = tb_soft_texel(&context->slots[1], v172, v173, tb_lanes_bits(0x0u));
            const tb_lanes v179 = x29;
            const tb_lanes v180 = tb_lanes_select(v171, v174.part[0], v179);
            x29 = v180;
            const tb_lanes v181 = x30;
            const tb_lanes v182 = tb_lanes_select(v171, v174.part[1], v181);
            x30 = v182;
            const tb_lanes v183 = x31;
            const tb_lanes v184 = tb_lanes_select(v171, v174.part[2], v183);
            x31 = v184;
            const tb_lanes v185 = tb_lanes_mul_f(v180, v180);
            const tb_lanes v186 = tb_lanes_mul_f(v182, v182);
            const tb_lanes v187 = tb_lanes_add_f(v185, v186);
            const tb_lanes v188 = tb_lanes_sqrt_f(v187);
            const tb_lanes v189 = x32;
            const tb_lanes v190 = tb_lanes_select(v171, v188, v189);
            x32 = v190;
            const tb_lanes v191 = tb_lanes_lt_f(tb_lanes_bits(0x3f000000u), v190);
            const tb_lanes v192 = tb_lanes_select(v191, v180, v152.part[0]);
            const tb_lanes v193 = tb_lanes_select(v191, v182, v152.part[1]);
            const tb_lanes v194 = x33;
            const tb_lanes v195 = tb_lanes_select(v171, v192, v194);
            x33 = v195;
            const tb_lanes v196 = x34;
            const tb_lanes v197 = tb_lanes_select(v171, v193, v196);
            x34 = v197;
            const tb_lanes v198 = x35;
            const tb_lanes v199 = tb_lanes_select(v171, tb_lanes_bits(0x0u), v198);
            x35 = v199;
            const tb_lanes v200 = x36;
            const tb_lanes v201 = tb_lanes_select(v171, tb_lanes_bits(0x0u), v200);
            x36 = v201;
            const tb_lanes v202 = x37;
            const tb_lanes v203 = tb_lanes_select(v171, tb_lanes_bits(0x0u), v202);
            x37 = v203;
            const tb_lanes v204 = x38;
            const tb_lanes v205 = tb_lanes_select(v171, tb_lanes_bits(0x0u), v204);
            x38 = v205;
            const tb_lanes v206 = x39;
            const tb_lanes v207 = tb_lanes_select(v171, tb_lanes_bits(0x0u), v206);
            x39 = v207;
            x208 = tb_lanes_bits(0u);
            for (;;)
            {
                const tb_lanes v210 = tb_lanes_not(x208);
                const tb_lanes v211 = tb_lanes_and(v171, v210);
                const tb_lanes v212 = tb_lanes_not(x55);
                const tb_lanes v213 = tb_lanes_and(v211, v212);
                if (!tb_lanes_any(v213))
                {
                    break;
                }
                const tb_lanes v214 = x39;
                const tb_lanes v216 = tb_lanes_lt_u(v214, v215);
                const tb_lanes v217 = tb_lanes_not(v216);
                const tb_lanes v218 = tb_lanes_and(v213, v217);
                x208 = tb_lanes_or(x208, v218);
                const tb_lanes v220 = tb_lanes_not(x208);
                const tb_lanes v221 = tb_lanes_and(v213, v220);
                if (tb_lanes_any(v221))
                {
                    const tb_lanes v222 = tb_lanes_u_to_f(v214);
                    const tb_lanes v223 = tb_lanes_add_f(v222, v110);
                    const tb_lanes v226 = tb_lanes_div_f(v223, v225);
                    const tb_lanes v227 = tb_lanes_mul_f(v226, tb_lanes_bits(0x40000000u));
                    const tb_lanes v228 = tb_lanes_sub_f(v227, tb_lanes_bits(0x3f800000u));
                    const tb_lanes v229 = x40;
                    const tb_lanes v230 = tb_lanes_select(v221, v228, v229);
                    x40 = v230;
                    const tb_lanes v231 = tb_lanes_rem_u(v214, tb_lanes_bits(0x2u));
                    const tb_lanes v232 = tb_lanes_eq_i(v231, tb_lanes_bits(0x0u));
                    const tb_lanes v233 = tb_lanes_select(v232, v152.part[0], v195);
                    const tb_lanes v234 = tb_lanes_select(v232, v152.part[1], v197);
                    const tb_lanes v235 = tb_lanes_mul_f(v233, v230);
                    const tb_lanes v236 = tb_lanes_mul_f(v234, v230);
                    const tb_lanes v237 = x41;
                    const tb_lanes v238 = tb_lanes_select(v221, v235, v237);
                    x41 = v238;
                    const tb_lanes v239 = x42;
                    const tb_lanes v240 = tb_lanes_select(v221, v236, v239);
                    x42 = v240;
                    const tb_lanes v241 = tb_lanes_mul_f(v238, v238);
                    const tb_lanes v242 = tb_lanes_mul_f(v240, v240);
                    const tb_lanes v243 = tb_lanes_add_f(v241, v242);
                    const tb_lanes v244 = tb_lanes_sqrt_f(v243);
                    const tb_lanes v245 = x43;
                    const tb_lanes v246 = tb_lanes_select(v221, v244, v245);
                    x43 = v246;
                    const tb_lanes v247 = tb_lanes_add_f(v115, v238);
                    const tb_lanes v248 = tb_lanes_add_f(v116, v240);
                    const tb_lanes v256 = tb_lanes_max_f(v247, tb_lanes_bits(0x3f000000u));
                    const tb_lanes v257 = tb_lanes_min_f(v256, v253);
                    const tb_lanes v259 = tb_lanes_max_f(v248, tb_lanes_bits(0x3f000000u));
                    const tb_lanes v260 = tb_lanes_min_f(v259, v254);
                    const tb_lanes v261 = x44;
                    const tb_lanes v262 = tb_lanes_select(v221, v257, v261);
                    x44 = v262;
                    const tb_lanes v263 = x45;
                    const tb_lanes v264 = tb_lanes_select(v221, v260, v263);
                    x45 = v264;
                    const tb_lanes v265 = tb_lanes_f_to_i(v262);
                    const tb_lanes v266 = tb_lanes_f_to_i(v264);
                    const tb_lanes4 v267 = tb_soft_texel(&context->slots[1], v265, v266, tb_lanes_bits(0x0u));
                    const tb_lanes v272 = x46;
                    const tb_lanes v273 = tb_lanes_select(v221, v267.part[0], v272);
                    x46 = v273;
                    const tb_lanes v274 = x47;
                    const tb_lanes v275 = tb_lanes_select(v221, v267.part[1], v274);
                    x47 = v275;
                    const tb_lanes v276 = x48;
                    const tb_lanes v277 = tb_lanes_select(v221, v267.part[2], v276);
                    x48 = v277;
                    const tb_lanes v285 = x278;
                    const tb_lanes v286 = tb_lanes_select(v221, v277, v285);
                    x278 = v286;
                    const tb_lanes v287 = x279;
                    const tb_lanes v288 = tb_lanes_select(v221, v184, v287);
                    x279 = v288;
                    const tb_lanes v289 = tb_lanes_sub_f(v288, v286);
                    const tb_lanes v290 = tb_lanes_mul_f(tb_lanes_bits(0x3f000000u), v289);
                    const tb_lanes v291 = tb_lanes_min_f(v286, v288);
                    const tb_lanes v292 = tb_lanes_mul_f(v291, tb_lanes_bits(0x3c23d70au));
                    const tb_lanes v293 = tb_lanes_add_f(v292, tb_lanes_bits(0x3ca3d70au));
                    const tb_lanes v294 = tb_lanes_div_f(v290, v293);
                    const tb_lanes v295 = tb_lanes_add_f(tb_lanes_bits(0x3f000000u), v294);
                    const tb_lanes v299 = tb_lanes_max_f(v295, tb_lanes_bits(0x0u));
                    const tb_lanes v300 = tb_lanes_min_f(v299, tb_lanes_bits(0x3f800000u));
                    const tb_lanes v301 = x280;
                    const tb_lanes v302 = tb_lanes_select(v221, v300, v301);
                    x280 = v302;
                    const tb_lanes v303 = x49;
                    const tb_lanes v304 = tb_lanes_select(v221, v302, v303);
                    x49 = v304;
                    const tb_lanes v305 = tb_lanes_mul_f(v273, v273);
                    const tb_lanes v306 = tb_lanes_mul_f(v275, v275);
                    const tb_lanes v307 = tb_lanes_add_f(v305, v306);
                    const tb_lanes v308 = tb_lanes_sqrt_f(v307);
                    const tb_lanes v313 = x309;
                    const tb_lanes v314 = tb_lanes_select(v221, v308, v313);
                    x309 = v314;
                    const tb_lanes v315 = x310;
                    const tb_lanes v316 = tb_lanes_select(v221, v246, v315);
                    x310 = v316;
                    const tb_lanes v317 = tb_lanes_sub_f(v314, v316);
                    const tb_lanes v318 = tb_lanes_add_f(v317, tb_lanes_bits(0x3f000000u));
                    const tb_lanes v322 = tb_lanes_max_f(v318, tb_lanes_bits(0x0u));
                    const tb_lanes v323 = tb_lanes_min_f(v322, tb_lanes_bits(0x3f800000u));
                    const tb_lanes v324 = x311;
                    const tb_lanes v325 = tb_lanes_select(v221, v323, v324);
                    x311 = v325;
                    const tb_lanes v326 = tb_lanes_mul_f(v304, v325);
                    const tb_lanes v327 = tb_lanes_sub_f(tb_lanes_bits(0x3f800000u), v304);
                    const tb_lanes v332 = x328;
                    const tb_lanes v333 = tb_lanes_select(v221, v190, v332);
                    x328 = v333;
                    const tb_lanes v334 = x329;
                    const tb_lanes v335 = tb_lanes_select(v221, v246, v334);
                    x329 = v335;
                    const tb_lanes v336 = tb_lanes_sub_f(v333, v335);
                    const tb_lanes v337 = tb_lanes_add_f(v336, tb_lanes_bits(0x3f000000u));
                    const tb_lanes v341 = tb_lanes_max_f(v337, tb_lanes_bits(0x0u));
                    const tb_lanes v342 = tb_lanes_min_f(v341, tb_lanes_bits(0x3f800000u));
                    const tb_lanes v343 = x330;
                    const tb_lanes v344 = tb_lanes_select(v221, v342, v343);
                    x330 = v344;
                    const tb_lanes v345 = tb_lanes_mul_f(v327, v344);
                    const tb_lanes v346 = tb_lanes_add_f(v326, v345);
                    const tb_lanes v347 = x50;
                    const tb_lanes v348 = tb_lanes_select(v221, v346, v347);
                    x50 = v348;
                    const tb_lanes v349 = x35;
                    const tb_lanes v350 = x36;
                    const tb_lanes v351 = x37;
                    const tb_lanes v356 = tb_lanes_mul_f(v262, v354);
                    const tb_lanes v357 = tb_lanes_mul_f(v264, v355);
                    const tb_lanes4 v358 = tb_soft_sample_level(&context->slots[0], &context->slots[3], v356, v357, tb_lanes_bits(0x0u));
                    const tb_lanes v363 = tb_lanes_mul_f(v358.part[0], v348);
                    const tb_lanes v364 = tb_lanes_mul_f(v358.part[1], v348);
                    const tb_lanes v365 = tb_lanes_mul_f(v358.part[2], v348);
                    const tb_lanes v366 = tb_lanes_add_f(v349, v363);
                    const tb_lanes v367 = tb_lanes_add_f(v350, v364);
                    const tb_lanes v368 = tb_lanes_add_f(v351, v365);
                    const tb_lanes v369 = tb_lanes_select(v221, v366, v349);
                    x35 = v369;
                    const tb_lanes v370 = tb_lanes_select(v221, v367, v350);
                    x36 = v370;
                    const tb_lanes v371 = tb_lanes_select(v221, v368, v351);
                    x37 = v371;
                    const tb_lanes v372 = x38;
                    const tb_lanes v373 = tb_lanes_add_f(v372, v348);
                    const tb_lanes v374 = tb_lanes_select(v221, v373, v372);
                    x38 = v374;
                }
                const tb_lanes v375 = tb_lanes_not(x208);
                const tb_lanes v376 = tb_lanes_and(v213, v375);
                const tb_lanes v377 = tb_lanes_not(x55);
                const tb_lanes v378 = tb_lanes_and(v376, v377);
                const tb_lanes v379 = x39;
                const tb_lanes v380 = tb_lanes_add_i(v379, tb_lanes_bits(0x1u));
                const tb_lanes v381 = tb_lanes_select(v378, v380, v379);
                x39 = v381;
            }
            const tb_lanes v382 = x35;
            const tb_lanes v383 = x36;
            const tb_lanes v384 = x37;
            const tb_lanes v387 = x38;
            const tb_lanes v388 = tb_lanes_sub_f(v386, v387);
            const tb_lanes v389 = tb_lanes_mul_f(v94.part[0], v388);
            const tb_lanes v390 = tb_lanes_mul_f(v94.part[1], v388);
            const tb_lanes v391 = tb_lanes_mul_f(v94.part[2], v388);
            const tb_lanes v392 = tb_lanes_add_f(v382, v389);
            const tb_lanes v393 = tb_lanes_add_f(v383, v390);
            const tb_lanes v394 = tb_lanes_add_f(v384, v391);
            const tb_lanes v397 = tb_lanes_div_f(v392, v396);
            const tb_lanes v398 = tb_lanes_div_f(v393, v396);
            const tb_lanes v399 = tb_lanes_div_f(v394, v396);
            const tb_lanes v400 = x51;
            const tb_lanes v401 = tb_lanes_select(v171, v397, v400);
            x51 = v401;
            const tb_lanes v402 = x52;
            const tb_lanes v403 = tb_lanes_select(v171, v398, v402);
            x52 = v403;
            const tb_lanes v404 = x53;
            const tb_lanes v405 = tb_lanes_select(v171, v399, v404);
            x53 = v405;
            const tb_lanes v406 = x54;
            const tb_lanes v407 = tb_lanes_select(v171, v94.part[3], v406);
            x54 = v407;
            x55 = tb_lanes_or(x55, v171);
        }
        const tb_lanes v408 = x51;
        const tb_lanes v409 = x52;
        const tb_lanes v410 = x53;
        const tb_lanes v411 = x54;
        out[0] = v408;
        out[1] = v409;
        out[2] = v410;
        out[3] = v411;
        in += 4;
        out += 4;
    }
}
const tb_soft_shader TB_SOFT_NAME = {
    TB_SOFT_HASH, tb_soft_run, tb_soft_inputs, 1, tb_soft_outputs, 1,
    tb_soft_slots, 4, 4, 4, true, false};
/* coverage-on */
