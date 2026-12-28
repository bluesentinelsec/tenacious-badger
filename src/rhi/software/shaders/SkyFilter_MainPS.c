/* clang-format off */
/* MainPS of /Engine/Private/SkyFilter.hlsl, written by badger-shaderc: do not edit (docs/shaders.md). */
/* coverage-off: which way a shader goes is its own tests' to cover */
#include "soft_shaders.h"

#define TB_SOFT_NAME tb_soft_shader_SkyFilter_MainPS
#define TB_SOFT_HASH UINT64_C(0x3bcfd3a7ecff87a9)

static const tb_soft_part tb_soft_inputs[] = {
    {"SV_Position", 4, false},
    {"TEXCOORD0", 2, false},
};
static const tb_soft_part tb_soft_outputs[] = {
    {"SV_Target", 4, false},
};
static const tb_soft_slot tb_soft_slots[] = {
    {false, 0, 0},
    {true, 0, 4},
};
static void tb_soft_run(const tb_soft_context *context, size_t count,
                        const tb_lanes *in, tb_lanes *out)
{
    (void)context;
    (void)in;
    (void)out;
    const tb_lanes v104 = tb_soft_constant(context, 0, 8);
    const tb_lanes v123 = tb_lanes_eq_i(v104, tb_lanes_bits(0x0u));
    const tb_lanes v129 = tb_lanes_eq_i(v104, tb_lanes_bits(0x1u));
    const tb_lanes v140 = tb_lanes_eq_i(v104, tb_lanes_bits(0x2u));
    const tb_lanes v150 = tb_lanes_eq_i(v104, tb_lanes_bits(0x3u));
    const tb_lanes v161 = tb_lanes_eq_i(v104, tb_lanes_bits(0x4u));
    const tb_lanes v224 = tb_soft_constant(context, 0, 12);
    const tb_lanes v225 = tb_soft_constant(context, 0, 12);
    const tb_lanes v226 = tb_lanes_mul_f(v224, v225);
    const tb_lanes v227 = tb_lanes_mul_f(v226, v226);
    const tb_lanes v228 = tb_soft_constant(context, 0, 16);
    const tb_lanes v229 = tb_lanes_mul_f(tb_lanes_bits(0x40c00000u), v228);
    const tb_lanes v230 = tb_soft_constant(context, 0, 16);
    const tb_lanes v231 = tb_lanes_mul_f(v229, v230);
    const tb_lanes v232 = tb_lanes_div_f(tb_lanes_bits(0x41490fdbu), v231);
    const tb_lanes v258 = tb_soft_constant(context, 0, 12);
    const tb_lanes v259 = tb_lanes_lt_f(tb_lanes_bits(0x0u), v258);
    const tb_lanes v261 = tb_lanes_sub_f(v227, tb_lanes_bits(0x3f800000u));
    const tb_lanes v326 = tb_lanes_sub_f(v227, tb_lanes_bits(0x3f800000u));
    const tb_lanes v337 = tb_lanes_not(v259);
    const tb_lanes v385 = tb_soft_constant(context, 0, 20);
    const tb_lanes v386 = tb_lanes_sub_f(v385, tb_lanes_bits(0x3f800000u));
    for (size_t at = 0; at < count; at++)
    {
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
        tb_lanes x108 = tb_lanes_bits(0u);
        tb_lanes x109 = tb_lanes_bits(0u);
        tb_lanes x110 = tb_lanes_bits(0u);
        tb_lanes x111 = tb_lanes_bits(0u);
        tb_lanes x233 = tb_lanes_bits(0u);
        x111 = tb_lanes_bits(0u);
        if (tb_lanes_any(v123))
        {
            const tb_lanes v124 = tb_lanes_neg_f(in[5]);
            const tb_lanes v125 = tb_lanes_neg_f(in[4]);
            x108 = tb_lanes_bits(0x3f800000u);
            x109 = v124;
            x110 = v125;
            x111 = tb_lanes_or(x111, tb_lanes_bits(0xffffffffu));
        }
        const tb_lanes v128 = tb_lanes_not(x111);
        if (tb_lanes_any(v128))
        {
            if (tb_lanes_any(v129))
            {
                const tb_lanes v130 = tb_lanes_neg_f(in[5]);
                const tb_lanes v131 = x108;
                const tb_lanes v132 = tb_lanes_select(v128, tb_lanes_bits(0xbf800000u), v131);
                x108 = v132;
                const tb_lanes v133 = x109;
                const tb_lanes v134 = tb_lanes_select(v128, v130, v133);
                x109 = v134;
                const tb_lanes v135 = x110;
                const tb_lanes v136 = tb_lanes_select(v128, in[4], v135);
                x110 = v136;
                x111 = tb_lanes_or(x111, v128);
            }
            const tb_lanes v138 = tb_lanes_not(x111);
            const tb_lanes v139 = tb_lanes_and(v128, v138);
            if (tb_lanes_any(v139))
            {
                if (tb_lanes_any(v140))
                {
                    const tb_lanes v141 = x108;
                    const tb_lanes v142 = tb_lanes_select(v139, in[4], v141);
                    x108 = v142;
                    const tb_lanes v143 = x109;
                    const tb_lanes v144 = tb_lanes_select(v139, tb_lanes_bits(0x3f800000u), v143);
                    x109 = v144;
                    const tb_lanes v145 = x110;
                    const tb_lanes v146 = tb_lanes_select(v139, in[5], v145);
                    x110 = v146;
                    x111 = tb_lanes_or(x111, v139);
                }
                const tb_lanes v148 = tb_lanes_not(x111);
                const tb_lanes v149 = tb_lanes_and(v139, v148);
                if (tb_lanes_any(v149))
                {
                    if (tb_lanes_any(v150))
                    {
                        const tb_lanes v151 = tb_lanes_neg_f(in[5]);
                        const tb_lanes v152 = x108;
                        const tb_lanes v153 = tb_lanes_select(v149, in[4], v152);
                        x108 = v153;
                        const tb_lanes v154 = x109;
                        const tb_lanes v155 = tb_lanes_select(v149, tb_lanes_bits(0xbf800000u), v154);
                        x109 = v155;
                        const tb_lanes v156 = x110;
                        const tb_lanes v157 = tb_lanes_select(v149, v151, v156);
                        x110 = v157;
                        x111 = tb_lanes_or(x111, v149);
                    }
                    const tb_lanes v159 = tb_lanes_not(x111);
                    const tb_lanes v160 = tb_lanes_and(v149, v159);
                    if (tb_lanes_any(v160))
                    {
                        if (tb_lanes_any(v161))
                        {
                            const tb_lanes v162 = tb_lanes_neg_f(in[5]);
                            const tb_lanes v163 = x108;
                            const tb_lanes v164 = tb_lanes_select(v160, in[4], v163);
                            x108 = v164;
                            const tb_lanes v165 = x109;
                            const tb_lanes v166 = tb_lanes_select(v160, v162, v165);
                            x109 = v166;
                            const tb_lanes v167 = x110;
                            const tb_lanes v168 = tb_lanes_select(v160, tb_lanes_bits(0x3f800000u), v167);
                            x110 = v168;
                            x111 = tb_lanes_or(x111, v160);
                        }
                        const tb_lanes v170 = tb_lanes_not(x111);
                        const tb_lanes v171 = tb_lanes_and(v160, v170);
                        const tb_lanes v172 = tb_lanes_neg_f(in[4]);
                        const tb_lanes v173 = tb_lanes_neg_f(in[5]);
                        const tb_lanes v174 = x108;
                        const tb_lanes v175 = tb_lanes_select(v171, v172, v174);
                        x108 = v175;
                        const tb_lanes v176 = x109;
                        const tb_lanes v177 = tb_lanes_select(v171, v173, v176);
                        x109 = v177;
                        const tb_lanes v178 = x110;
                        const tb_lanes v179 = tb_lanes_select(v171, tb_lanes_bits(0xbf800000u), v178);
                        x110 = v179;
                        x111 = tb_lanes_or(x111, v171);
                    }
                }
            }
        }
        const tb_lanes v180 = x108;
        const tb_lanes v181 = x109;
        const tb_lanes v182 = x110;
        const tb_lanes v183 = tb_lanes_mul_f(v180, v180);
        const tb_lanes v184 = tb_lanes_mul_f(v181, v181);
        const tb_lanes v185 = tb_lanes_add_f(v183, v184);
        const tb_lanes v186 = tb_lanes_mul_f(v182, v182);
        const tb_lanes v187 = tb_lanes_add_f(v185, v186);
        const tb_lanes v188 = tb_lanes_rsqrt_f(v187);
        const tb_lanes v189 = tb_lanes_mul_f(v180, v188);
        const tb_lanes v190 = tb_lanes_mul_f(v181, v188);
        const tb_lanes v191 = tb_lanes_mul_f(v182, v188);
        const tb_lanes v192 = tb_lanes_abs_f(v190);
        const tb_lanes v193 = tb_lanes_lt_f(v192, tb_lanes_bits(0x3f666666u));
        const tb_lanes v194 = tb_lanes_select(v193, tb_lanes_bits(0x0u), tb_lanes_bits(0x3f800000u));
        const tb_lanes v195 = tb_lanes_select(v193, tb_lanes_bits(0x3f800000u), tb_lanes_bits(0x0u));
        const tb_lanes v196 = tb_lanes_select(v193, tb_lanes_bits(0x0u), tb_lanes_bits(0x0u));
        const tb_lanes v197 = tb_lanes_mul_f(v196, v190);
        const tb_lanes v198 = tb_lanes_mul_f(v195, v191);
        const tb_lanes v199 = tb_lanes_sub_f(v198, v197);
        const tb_lanes v200 = tb_lanes_mul_f(v194, v191);
        const tb_lanes v201 = tb_lanes_mul_f(v196, v189);
        const tb_lanes v202 = tb_lanes_sub_f(v201, v200);
        const tb_lanes v203 = tb_lanes_mul_f(v195, v189);
        const tb_lanes v204 = tb_lanes_mul_f(v194, v190);
        const tb_lanes v205 = tb_lanes_sub_f(v204, v203);
        const tb_lanes v206 = tb_lanes_mul_f(v199, v199);
        const tb_lanes v207 = tb_lanes_mul_f(v202, v202);
        const tb_lanes v208 = tb_lanes_add_f(v206, v207);
        const tb_lanes v209 = tb_lanes_mul_f(v205, v205);
        const tb_lanes v210 = tb_lanes_add_f(v208, v209);
        const tb_lanes v211 = tb_lanes_rsqrt_f(v210);
        const tb_lanes v212 = tb_lanes_mul_f(v199, v211);
        const tb_lanes v213 = tb_lanes_mul_f(v202, v211);
        const tb_lanes v214 = tb_lanes_mul_f(v205, v211);
        const tb_lanes v215 = tb_lanes_mul_f(v191, v213);
        const tb_lanes v216 = tb_lanes_mul_f(v190, v214);
        const tb_lanes v217 = tb_lanes_sub_f(v216, v215);
        const tb_lanes v218 = tb_lanes_mul_f(v189, v214);
        const tb_lanes v219 = tb_lanes_mul_f(v191, v212);
        const tb_lanes v220 = tb_lanes_sub_f(v219, v218);
        const tb_lanes v221 = tb_lanes_mul_f(v190, v212);
        const tb_lanes v222 = tb_lanes_mul_f(v189, v213);
        const tb_lanes v223 = tb_lanes_sub_f(v222, v221);
        x30 = tb_lanes_bits(0x0u);
        x31 = tb_lanes_bits(0x0u);
        x32 = tb_lanes_bits(0x0u);
        x33 = tb_lanes_bits(0x0u);
        x34 = tb_lanes_bits(0x0u);
        x233 = tb_lanes_bits(0u);
        for (;;)
        {
            const tb_lanes v235 = tb_lanes_not(x233);
            if (!tb_lanes_any(v235))
            {
                break;
            }
            const tb_lanes v236 = x34;
            const tb_lanes v237 = tb_lanes_lt_u(v236, tb_lanes_bits(0x80u));
            const tb_lanes v238 = tb_lanes_not(v237);
            const tb_lanes v239 = tb_lanes_and(v235, v238);
            x233 = tb_lanes_or(x233, v239);
            const tb_lanes v241 = tb_lanes_not(x233);
            const tb_lanes v242 = tb_lanes_and(v235, v241);
            if (tb_lanes_any(v242))
            {
                const tb_lanes v243 = tb_lanes_u_to_f(v236);
                const tb_lanes v244 = tb_lanes_add_f(v243, tb_lanes_bits(0x3f000000u));
                const tb_lanes v245 = tb_lanes_div_f(v244, tb_lanes_bits(0x43000000u));
                const tb_lanes v246 = x35;
                const tb_lanes v247 = tb_lanes_select(v242, v245, v246);
                x35 = v247;
                const tb_lanes v248 = tb_lanes_u_to_f(v236);
                const tb_lanes v249 = tb_lanes_mul_f(tb_lanes_bits(0x407886b6u), v248);
                const tb_lanes v250 = x36;
                const tb_lanes v251 = tb_lanes_select(v242, v249, v250);
                x36 = v251;
                const tb_lanes v252 = tb_lanes_cos_f(v251);
                const tb_lanes v253 = tb_lanes_sin_f(v251);
                const tb_lanes v254 = x37;
                const tb_lanes v255 = tb_lanes_select(v242, v252, v254);
                x37 = v255;
                const tb_lanes v256 = x38;
                const tb_lanes v257 = tb_lanes_select(v242, v253, v256);
                x38 = v257;
                if (tb_lanes_any(v259))
                {
                    const tb_lanes v260 = tb_lanes_sub_f(tb_lanes_bits(0x3f800000u), v247);
                    const tb_lanes v262 = tb_lanes_mul_f(v261, v247);
                    const tb_lanes v263 = tb_lanes_add_f(tb_lanes_bits(0x3f800000u), v262);
                    const tb_lanes v264 = tb_lanes_div_f(v260, v263);
                    const tb_lanes v265 = x44;
                    const tb_lanes v266 = tb_lanes_select(v242, v264, v265);
                    x44 = v266;
                    const tb_lanes v267 = tb_lanes_sqrt_f(v266);
                    const tb_lanes v268 = x45;
                    const tb_lanes v269 = tb_lanes_select(v242, v267, v268);
                    x45 = v269;
                    const tb_lanes v270 = tb_lanes_sub_f(tb_lanes_bits(0x3f800000u), v266);
                    const tb_lanes v273 = tb_lanes_max_f(v270, tb_lanes_bits(0x0u));
                    const tb_lanes v274 = tb_lanes_min_f(v273, tb_lanes_bits(0x3f800000u));
                    const tb_lanes v275 = tb_lanes_sqrt_f(v274);
                    const tb_lanes v276 = x46;
                    const tb_lanes v277 = tb_lanes_select(v242, v275, v276);
                    x46 = v277;
                    const tb_lanes v278 = tb_lanes_mul_f(v212, v255);
                    const tb_lanes v279 = tb_lanes_mul_f(v213, v255);
                    const tb_lanes v280 = tb_lanes_mul_f(v214, v255);
                    const tb_lanes v281 = tb_lanes_mul_f(v217, v257);
                    const tb_lanes v282 = tb_lanes_mul_f(v220, v257);
                    const tb_lanes v283 = tb_lanes_mul_f(v223, v257);
                    const tb_lanes v284 = tb_lanes_add_f(v278, v281);
                    const tb_lanes v285 = tb_lanes_add_f(v279, v282);
                    const tb_lanes v286 = tb_lanes_add_f(v280, v283);
                    const tb_lanes v287 = tb_lanes_mul_f(v284, v277);
                    const tb_lanes v288 = tb_lanes_mul_f(v285, v277);
                    const tb_lanes v289 = tb_lanes_mul_f(v286, v277);
                    const tb_lanes v290 = tb_lanes_mul_f(v189, v269);
                    const tb_lanes v291 = tb_lanes_mul_f(v190, v269);
                    const tb_lanes v292 = tb_lanes_mul_f(v191, v269);
                    const tb_lanes v293 = tb_lanes_add_f(v287, v290);
                    const tb_lanes v294 = tb_lanes_add_f(v288, v291);
                    const tb_lanes v295 = tb_lanes_add_f(v289, v292);
                    const tb_lanes v296 = x47;
                    const tb_lanes v297 = tb_lanes_select(v242, v293, v296);
                    x47 = v297;
                    const tb_lanes v298 = x48;
                    const tb_lanes v299 = tb_lanes_select(v242, v294, v298);
                    x48 = v299;
                    const tb_lanes v300 = x49;
                    const tb_lanes v301 = tb_lanes_select(v242, v295, v300);
                    x49 = v301;
                    const tb_lanes v302 = tb_lanes_mul_f(tb_lanes_bits(0x40000000u), v269);
                    const tb_lanes v303 = tb_lanes_mul_f(v302, v297);
                    const tb_lanes v304 = tb_lanes_mul_f(v302, v299);
                    const tb_lanes v305 = tb_lanes_mul_f(v302, v301);
                    const tb_lanes v306 = tb_lanes_sub_f(v303, v189);
                    const tb_lanes v307 = tb_lanes_sub_f(v304, v190);
                    const tb_lanes v308 = tb_lanes_sub_f(v305, v191);
                    const tb_lanes v309 = x39;
                    const tb_lanes v310 = tb_lanes_select(v242, v306, v309);
                    x39 = v310;
                    const tb_lanes v311 = x40;
                    const tb_lanes v312 = tb_lanes_select(v242, v307, v311);
                    x40 = v312;
                    const tb_lanes v313 = x41;
                    const tb_lanes v314 = tb_lanes_select(v242, v308, v313);
                    x41 = v314;
                    const tb_lanes v315 = tb_lanes_mul_f(v189, v310);
                    const tb_lanes v316 = tb_lanes_mul_f(v190, v312);
                    const tb_lanes v317 = tb_lanes_add_f(v315, v316);
                    const tb_lanes v318 = tb_lanes_mul_f(v191, v314);
                    const tb_lanes v319 = tb_lanes_add_f(v317, v318);
                    const tb_lanes v322 = tb_lanes_max_f(v319, tb_lanes_bits(0x0u));
                    const tb_lanes v323 = tb_lanes_min_f(v322, tb_lanes_bits(0x3f800000u));
                    const tb_lanes v324 = x42;
                    const tb_lanes v325 = tb_lanes_select(v242, v323, v324);
                    x42 = v325;
                    const tb_lanes v327 = tb_lanes_mul_f(v266, v326);
                    const tb_lanes v328 = tb_lanes_add_f(v327, tb_lanes_bits(0x3f800000u));
                    const tb_lanes v329 = x50;
                    const tb_lanes v330 = tb_lanes_select(v242, v328, v329);
                    x50 = v330;
                    const tb_lanes v331 = tb_lanes_mul_f(tb_lanes_bits(0x40490fdbu), v330);
                    const tb_lanes v332 = tb_lanes_mul_f(v331, v330);
                    const tb_lanes v333 = tb_lanes_div_f(v227, v332);
                    const tb_lanes v334 = tb_lanes_mul_f(v333, tb_lanes_bits(0x3e800000u));
                    const tb_lanes v335 = x43;
                    const tb_lanes v336 = tb_lanes_select(v242, v334, v335);
                    x43 = v336;
                }
                if (tb_lanes_any(v337))
                {
                    const tb_lanes v338 = tb_lanes_sub_f(tb_lanes_bits(0x3f800000u), v247);
                    const tb_lanes v339 = tb_lanes_sqrt_f(v338);
                    const tb_lanes v340 = x51;
                    const tb_lanes v341 = tb_lanes_select(v242, v339, v340);
                    x51 = v341;
                    const tb_lanes v342 = tb_lanes_mul_f(v212, v255);
                    const tb_lanes v343 = tb_lanes_mul_f(v213, v255);
                    const tb_lanes v344 = tb_lanes_mul_f(v214, v255);
                    const tb_lanes v345 = tb_lanes_mul_f(v217, v257);
                    const tb_lanes v346 = tb_lanes_mul_f(v220, v257);
                    const tb_lanes v347 = tb_lanes_mul_f(v223, v257);
                    const tb_lanes v348 = tb_lanes_add_f(v342, v345);
                    const tb_lanes v349 = tb_lanes_add_f(v343, v346);
                    const tb_lanes v350 = tb_lanes_add_f(v344, v347);
                    const tb_lanes v351 = tb_lanes_sqrt_f(v247);
                    const tb_lanes v352 = tb_lanes_mul_f(v348, v351);
                    const tb_lanes v353 = tb_lanes_mul_f(v349, v351);
                    const tb_lanes v354 = tb_lanes_mul_f(v350, v351);
                    const tb_lanes v355 = tb_lanes_mul_f(v189, v341);
                    const tb_lanes v356 = tb_lanes_mul_f(v190, v341);
                    const tb_lanes v357 = tb_lanes_mul_f(v191, v341);
                    const tb_lanes v358 = tb_lanes_add_f(v352, v355);
                    const tb_lanes v359 = tb_lanes_add_f(v353, v356);
                    const tb_lanes v360 = tb_lanes_add_f(v354, v357);
                    const tb_lanes v361 = x39;
                    const tb_lanes v362 = tb_lanes_select(v242, v358, v361);
                    x39 = v362;
                    const tb_lanes v363 = x40;
                    const tb_lanes v364 = tb_lanes_select(v242, v359, v363);
                    x40 = v364;
                    const tb_lanes v365 = x41;
                    const tb_lanes v366 = tb_lanes_select(v242, v360, v365);
                    x41 = v366;
                    const tb_lanes v367 = x42;
                    const tb_lanes v368 = tb_lanes_select(v242, tb_lanes_bits(0x3f800000u), v367);
                    x42 = v368;
                    const tb_lanes v369 = tb_lanes_div_f(v341, tb_lanes_bits(0x40490fdbu));
                    const tb_lanes v370 = x43;
                    const tb_lanes v371 = tb_lanes_select(v242, v369, v370);
                    x43 = v371;
                }
                const tb_lanes v372 = x42;
                const tb_lanes v373 = tb_lanes_lt_f(tb_lanes_bits(0x0u), v372);
                const tb_lanes v374 = tb_lanes_and(v242, v373);
                if (tb_lanes_any(v374))
                {
                    const tb_lanes v375 = x43;
                    const tb_lanes v376 = tb_lanes_max_f(v375, tb_lanes_bits(0x358637bdu));
                    const tb_lanes v377 = tb_lanes_mul_f(tb_lanes_bits(0x43000000u), v376);
                    const tb_lanes v378 = tb_lanes_div_f(tb_lanes_bits(0x3f800000u), v377);
                    const tb_lanes v379 = x52;
                    const tb_lanes v380 = tb_lanes_select(v374, v378, v379);
                    x52 = v380;
                    const tb_lanes v381 = tb_lanes_div_f(v380, v232);
                    const tb_lanes v382 = tb_lanes_log2_f(v381);
                    const tb_lanes v383 = tb_lanes_mul_f(tb_lanes_bits(0x3f000000u), v382);
                    const tb_lanes v384 = tb_lanes_add_f(v383, tb_lanes_bits(0x3f800000u));
                    const tb_lanes v387 = tb_lanes_max_f(v384, tb_lanes_bits(0x0u));
                    const tb_lanes v388 = tb_lanes_min_f(v387, v386);
                    const tb_lanes v389 = x53;
                    const tb_lanes v390 = tb_lanes_select(v374, v388, v389);
                    x53 = v390;
                    const tb_lanes v391 = x30;
                    const tb_lanes v392 = x31;
                    const tb_lanes v393 = x32;
                    const tb_lanes v394 = x39;
                    const tb_lanes v395 = x40;
                    const tb_lanes v396 = x41;
                    const tb_lanes4 v397 = tb_soft_sample_cube_level(&context->slots[0], &context->slots[1], v394, v395, v396, v390);
                    const tb_lanes v402 = tb_lanes_mul_f(v397.part[0], v372);
                    const tb_lanes v403 = tb_lanes_mul_f(v397.part[1], v372);
                    const tb_lanes v404 = tb_lanes_mul_f(v397.part[2], v372);
                    const tb_lanes v405 = tb_lanes_add_f(v391, v402);
                    const tb_lanes v406 = tb_lanes_add_f(v392, v403);
                    const tb_lanes v407 = tb_lanes_add_f(v393, v404);
                    const tb_lanes v408 = tb_lanes_select(v374, v405, v391);
                    x30 = v408;
                    const tb_lanes v409 = tb_lanes_select(v374, v406, v392);
                    x31 = v409;
                    const tb_lanes v410 = tb_lanes_select(v374, v407, v393);
                    x32 = v410;
                    const tb_lanes v411 = x33;
                    const tb_lanes v412 = tb_lanes_add_f(v411, v372);
                    const tb_lanes v413 = tb_lanes_select(v374, v412, v411);
                    x33 = v413;
                }
            }
            const tb_lanes v415 = tb_lanes_not(x233);
            const tb_lanes v416 = tb_lanes_and(v235, v415);
            const tb_lanes v417 = x34;
            const tb_lanes v418 = tb_lanes_add_i(v417, tb_lanes_bits(0x1u));
            const tb_lanes v419 = tb_lanes_select(v416, v418, v417);
            x34 = v419;
        }
        const tb_lanes v420 = x30;
        const tb_lanes v421 = x31;
        const tb_lanes v422 = x32;
        const tb_lanes v423 = x33;
        const tb_lanes v424 = tb_lanes_max_f(v423, tb_lanes_bits(0x358637bdu));
        const tb_lanes v425 = tb_lanes_div_f(v420, v424);
        const tb_lanes v426 = tb_lanes_div_f(v421, v424);
        const tb_lanes v427 = tb_lanes_div_f(v422, v424);
        out[0] = v425;
        out[1] = v426;
        out[2] = v427;
        out[3] = tb_lanes_bits(0x3f800000u);
        in += 6;
        out += 4;
    }
}
const tb_soft_shader TB_SOFT_NAME = {
    TB_SOFT_HASH, tb_soft_run, tb_soft_inputs, 2, tb_soft_outputs, 1,
    tb_soft_slots, 2, 6, 4, true, false};
/* coverage-on */
