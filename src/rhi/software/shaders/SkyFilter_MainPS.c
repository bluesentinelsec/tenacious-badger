/* clang-format off */
/* MainPS of /Engine/Private/SkyFilter.hlsl, written by badger-shaderc: do not edit (docs/shaders.md). */
/* coverage-off: which way a shader goes is its own tests' to cover */
#include "soft_shaders.h"

#define TB_SOFT_NAME tb_soft_shader_SkyFilter_MainPS
#define TB_SOFT_HASH UINT64_C(0xc480509c5061cf3f)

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
    const tb_lanes v101 = tb_soft_constant(context, 0, 8);
    const tb_lanes v120 = tb_lanes_eq_i(v101, tb_lanes_bits(0x0u));
    const tb_lanes v126 = tb_lanes_eq_i(v101, tb_lanes_bits(0x1u));
    const tb_lanes v137 = tb_lanes_eq_i(v101, tb_lanes_bits(0x2u));
    const tb_lanes v147 = tb_lanes_eq_i(v101, tb_lanes_bits(0x3u));
    const tb_lanes v158 = tb_lanes_eq_i(v101, tb_lanes_bits(0x4u));
    const tb_lanes v221 = tb_soft_constant(context, 0, 12);
    const tb_lanes v222 = tb_soft_constant(context, 0, 12);
    const tb_lanes v223 = tb_lanes_mul_f(v221, v222);
    const tb_lanes v224 = tb_lanes_mul_f(v223, v223);
    const tb_lanes v225 = tb_soft_constant(context, 0, 16);
    const tb_lanes v226 = tb_lanes_mul_f(tb_lanes_bits(0x40c00000u), v225);
    const tb_lanes v227 = tb_soft_constant(context, 0, 16);
    const tb_lanes v228 = tb_lanes_mul_f(v226, v227);
    const tb_lanes v229 = tb_lanes_div_f(tb_lanes_bits(0x41490fdbu), v228);
    const tb_lanes v234 = tb_soft_constant(context, 0, 24);
    const tb_lanes v243 = tb_soft_constant(context, 0, 24);
    const tb_lanes v244 = tb_lanes_u_to_f(v243);
    const tb_lanes v258 = tb_soft_constant(context, 0, 12);
    const tb_lanes v259 = tb_lanes_lt_f(tb_lanes_bits(0x0u), v258);
    const tb_lanes v261 = tb_lanes_sub_f(v224, tb_lanes_bits(0x3f800000u));
    const tb_lanes v328 = tb_lanes_sub_f(v224, tb_lanes_bits(0x3f800000u));
    const tb_lanes v339 = tb_lanes_not(v259);
    const tb_lanes v377 = tb_soft_constant(context, 0, 24);
    const tb_lanes v378 = tb_lanes_u_to_f(v377);
    const tb_lanes v389 = tb_soft_constant(context, 0, 20);
    const tb_lanes v390 = tb_lanes_sub_f(v389, tb_lanes_bits(0x3f800000u));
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
        tb_lanes x105 = tb_lanes_bits(0u);
        tb_lanes x106 = tb_lanes_bits(0u);
        tb_lanes x107 = tb_lanes_bits(0u);
        tb_lanes x108 = tb_lanes_bits(0u);
        tb_lanes x230 = tb_lanes_bits(0u);
        x108 = tb_lanes_bits(0u);
        if (tb_lanes_any(v120))
        {
            const tb_lanes v121 = tb_lanes_neg_f(in[5]);
            const tb_lanes v122 = tb_lanes_neg_f(in[4]);
            x105 = tb_lanes_bits(0x3f800000u);
            x106 = v121;
            x107 = v122;
            x108 = tb_lanes_or(x108, tb_lanes_bits(0xffffffffu));
        }
        const tb_lanes v125 = tb_lanes_not(x108);
        if (tb_lanes_any(v125))
        {
            if (tb_lanes_any(v126))
            {
                const tb_lanes v127 = tb_lanes_neg_f(in[5]);
                const tb_lanes v128 = x105;
                const tb_lanes v129 = tb_lanes_select(v125, tb_lanes_bits(0xbf800000u), v128);
                x105 = v129;
                const tb_lanes v130 = x106;
                const tb_lanes v131 = tb_lanes_select(v125, v127, v130);
                x106 = v131;
                const tb_lanes v132 = x107;
                const tb_lanes v133 = tb_lanes_select(v125, in[4], v132);
                x107 = v133;
                x108 = tb_lanes_or(x108, v125);
            }
            const tb_lanes v135 = tb_lanes_not(x108);
            const tb_lanes v136 = tb_lanes_and(v125, v135);
            if (tb_lanes_any(v136))
            {
                if (tb_lanes_any(v137))
                {
                    const tb_lanes v138 = x105;
                    const tb_lanes v139 = tb_lanes_select(v136, in[4], v138);
                    x105 = v139;
                    const tb_lanes v140 = x106;
                    const tb_lanes v141 = tb_lanes_select(v136, tb_lanes_bits(0x3f800000u), v140);
                    x106 = v141;
                    const tb_lanes v142 = x107;
                    const tb_lanes v143 = tb_lanes_select(v136, in[5], v142);
                    x107 = v143;
                    x108 = tb_lanes_or(x108, v136);
                }
                const tb_lanes v145 = tb_lanes_not(x108);
                const tb_lanes v146 = tb_lanes_and(v136, v145);
                if (tb_lanes_any(v146))
                {
                    if (tb_lanes_any(v147))
                    {
                        const tb_lanes v148 = tb_lanes_neg_f(in[5]);
                        const tb_lanes v149 = x105;
                        const tb_lanes v150 = tb_lanes_select(v146, in[4], v149);
                        x105 = v150;
                        const tb_lanes v151 = x106;
                        const tb_lanes v152 = tb_lanes_select(v146, tb_lanes_bits(0xbf800000u), v151);
                        x106 = v152;
                        const tb_lanes v153 = x107;
                        const tb_lanes v154 = tb_lanes_select(v146, v148, v153);
                        x107 = v154;
                        x108 = tb_lanes_or(x108, v146);
                    }
                    const tb_lanes v156 = tb_lanes_not(x108);
                    const tb_lanes v157 = tb_lanes_and(v146, v156);
                    if (tb_lanes_any(v157))
                    {
                        if (tb_lanes_any(v158))
                        {
                            const tb_lanes v159 = tb_lanes_neg_f(in[5]);
                            const tb_lanes v160 = x105;
                            const tb_lanes v161 = tb_lanes_select(v157, in[4], v160);
                            x105 = v161;
                            const tb_lanes v162 = x106;
                            const tb_lanes v163 = tb_lanes_select(v157, v159, v162);
                            x106 = v163;
                            const tb_lanes v164 = x107;
                            const tb_lanes v165 = tb_lanes_select(v157, tb_lanes_bits(0x3f800000u), v164);
                            x107 = v165;
                            x108 = tb_lanes_or(x108, v157);
                        }
                        const tb_lanes v167 = tb_lanes_not(x108);
                        const tb_lanes v168 = tb_lanes_and(v157, v167);
                        const tb_lanes v169 = tb_lanes_neg_f(in[4]);
                        const tb_lanes v170 = tb_lanes_neg_f(in[5]);
                        const tb_lanes v171 = x105;
                        const tb_lanes v172 = tb_lanes_select(v168, v169, v171);
                        x105 = v172;
                        const tb_lanes v173 = x106;
                        const tb_lanes v174 = tb_lanes_select(v168, v170, v173);
                        x106 = v174;
                        const tb_lanes v175 = x107;
                        const tb_lanes v176 = tb_lanes_select(v168, tb_lanes_bits(0xbf800000u), v175);
                        x107 = v176;
                        x108 = tb_lanes_or(x108, v168);
                    }
                }
            }
        }
        const tb_lanes v177 = x105;
        const tb_lanes v178 = x106;
        const tb_lanes v179 = x107;
        const tb_lanes v180 = tb_lanes_mul_f(v177, v177);
        const tb_lanes v181 = tb_lanes_mul_f(v178, v178);
        const tb_lanes v182 = tb_lanes_add_f(v180, v181);
        const tb_lanes v183 = tb_lanes_mul_f(v179, v179);
        const tb_lanes v184 = tb_lanes_add_f(v182, v183);
        const tb_lanes v185 = tb_lanes_rsqrt_f(v184);
        const tb_lanes v186 = tb_lanes_mul_f(v177, v185);
        const tb_lanes v187 = tb_lanes_mul_f(v178, v185);
        const tb_lanes v188 = tb_lanes_mul_f(v179, v185);
        const tb_lanes v189 = tb_lanes_abs_f(v187);
        const tb_lanes v190 = tb_lanes_lt_f(v189, tb_lanes_bits(0x3f666666u));
        const tb_lanes v191 = tb_lanes_select(v190, tb_lanes_bits(0x0u), tb_lanes_bits(0x3f800000u));
        const tb_lanes v192 = tb_lanes_select(v190, tb_lanes_bits(0x3f800000u), tb_lanes_bits(0x0u));
        const tb_lanes v193 = tb_lanes_select(v190, tb_lanes_bits(0x0u), tb_lanes_bits(0x0u));
        const tb_lanes v194 = tb_lanes_mul_f(v192, v188);
        const tb_lanes v195 = tb_lanes_mul_f(v193, v187);
        const tb_lanes v196 = tb_lanes_sub_f(v194, v195);
        const tb_lanes v197 = tb_lanes_mul_f(v193, v186);
        const tb_lanes v198 = tb_lanes_mul_f(v191, v188);
        const tb_lanes v199 = tb_lanes_sub_f(v197, v198);
        const tb_lanes v200 = tb_lanes_mul_f(v191, v187);
        const tb_lanes v201 = tb_lanes_mul_f(v192, v186);
        const tb_lanes v202 = tb_lanes_sub_f(v200, v201);
        const tb_lanes v203 = tb_lanes_mul_f(v196, v196);
        const tb_lanes v204 = tb_lanes_mul_f(v199, v199);
        const tb_lanes v205 = tb_lanes_add_f(v203, v204);
        const tb_lanes v206 = tb_lanes_mul_f(v202, v202);
        const tb_lanes v207 = tb_lanes_add_f(v205, v206);
        const tb_lanes v208 = tb_lanes_rsqrt_f(v207);
        const tb_lanes v209 = tb_lanes_mul_f(v196, v208);
        const tb_lanes v210 = tb_lanes_mul_f(v199, v208);
        const tb_lanes v211 = tb_lanes_mul_f(v202, v208);
        const tb_lanes v212 = tb_lanes_mul_f(v187, v211);
        const tb_lanes v213 = tb_lanes_mul_f(v188, v210);
        const tb_lanes v214 = tb_lanes_sub_f(v212, v213);
        const tb_lanes v215 = tb_lanes_mul_f(v188, v209);
        const tb_lanes v216 = tb_lanes_mul_f(v186, v211);
        const tb_lanes v217 = tb_lanes_sub_f(v215, v216);
        const tb_lanes v218 = tb_lanes_mul_f(v186, v210);
        const tb_lanes v219 = tb_lanes_mul_f(v187, v209);
        const tb_lanes v220 = tb_lanes_sub_f(v218, v219);
        x30 = tb_lanes_bits(0x0u);
        x31 = tb_lanes_bits(0x0u);
        x32 = tb_lanes_bits(0x0u);
        x33 = tb_lanes_bits(0x0u);
        x34 = tb_lanes_bits(0x0u);
        x230 = tb_lanes_bits(0u);
        for (;;)
        {
            const tb_lanes v232 = tb_lanes_not(x230);
            if (!tb_lanes_any(v232))
            {
                break;
            }
            const tb_lanes v233 = x34;
            const tb_lanes v235 = tb_lanes_lt_u(v233, v234);
            const tb_lanes v236 = tb_lanes_not(v235);
            const tb_lanes v237 = tb_lanes_and(v232, v236);
            x230 = tb_lanes_or(x230, v237);
            const tb_lanes v239 = tb_lanes_not(x230);
            const tb_lanes v240 = tb_lanes_and(v232, v239);
            if (tb_lanes_any(v240))
            {
                const tb_lanes v241 = tb_lanes_u_to_f(v233);
                const tb_lanes v242 = tb_lanes_add_f(v241, tb_lanes_bits(0x3f000000u));
                const tb_lanes v245 = tb_lanes_div_f(v242, v244);
                const tb_lanes v246 = x35;
                const tb_lanes v247 = tb_lanes_select(v240, v245, v246);
                x35 = v247;
                const tb_lanes v248 = tb_lanes_u_to_f(v233);
                const tb_lanes v249 = tb_lanes_mul_f(tb_lanes_bits(0x407886b6u), v248);
                const tb_lanes v250 = x36;
                const tb_lanes v251 = tb_lanes_select(v240, v249, v250);
                x36 = v251;
                const tb_lanes v252 = tb_lanes_cos_f(v251);
                const tb_lanes v253 = tb_lanes_sin_f(v251);
                const tb_lanes v254 = x37;
                const tb_lanes v255 = tb_lanes_select(v240, v252, v254);
                x37 = v255;
                const tb_lanes v256 = x38;
                const tb_lanes v257 = tb_lanes_select(v240, v253, v256);
                x38 = v257;
                if (tb_lanes_any(v259))
                {
                    const tb_lanes v260 = tb_lanes_sub_f(tb_lanes_bits(0x3f800000u), v247);
                    const tb_lanes v262 = tb_lanes_mul_f(v261, v247);
                    const tb_lanes v263 = tb_lanes_add_f(tb_lanes_bits(0x3f800000u), v262);
                    const tb_lanes v264 = tb_lanes_div_f(v260, v263);
                    const tb_lanes v265 = x44;
                    const tb_lanes v266 = tb_lanes_select(v240, v264, v265);
                    x44 = v266;
                    const tb_lanes v267 = tb_lanes_sqrt_f(v266);
                    const tb_lanes v268 = x45;
                    const tb_lanes v269 = tb_lanes_select(v240, v267, v268);
                    x45 = v269;
                    const tb_lanes v270 = tb_lanes_sub_f(tb_lanes_bits(0x3f800000u), v266);
                    const tb_lanes v274 = tb_lanes_max_f(v270, tb_lanes_bits(0x0u));
                    const tb_lanes v275 = tb_lanes_min_f(v274, tb_lanes_bits(0x3f800000u));
                    const tb_lanes v276 = tb_lanes_sqrt_f(v275);
                    const tb_lanes v277 = x46;
                    const tb_lanes v278 = tb_lanes_select(v240, v276, v277);
                    x46 = v278;
                    const tb_lanes v279 = tb_lanes_mul_f(v209, v255);
                    const tb_lanes v280 = tb_lanes_mul_f(v210, v255);
                    const tb_lanes v281 = tb_lanes_mul_f(v211, v255);
                    const tb_lanes v282 = tb_lanes_mul_f(v214, v257);
                    const tb_lanes v283 = tb_lanes_mul_f(v217, v257);
                    const tb_lanes v284 = tb_lanes_mul_f(v220, v257);
                    const tb_lanes v285 = tb_lanes_add_f(v279, v282);
                    const tb_lanes v286 = tb_lanes_add_f(v280, v283);
                    const tb_lanes v287 = tb_lanes_add_f(v281, v284);
                    const tb_lanes v288 = tb_lanes_mul_f(v285, v278);
                    const tb_lanes v289 = tb_lanes_mul_f(v286, v278);
                    const tb_lanes v290 = tb_lanes_mul_f(v287, v278);
                    const tb_lanes v291 = tb_lanes_mul_f(v186, v269);
                    const tb_lanes v292 = tb_lanes_mul_f(v187, v269);
                    const tb_lanes v293 = tb_lanes_mul_f(v188, v269);
                    const tb_lanes v294 = tb_lanes_add_f(v288, v291);
                    const tb_lanes v295 = tb_lanes_add_f(v289, v292);
                    const tb_lanes v296 = tb_lanes_add_f(v290, v293);
                    const tb_lanes v297 = x47;
                    const tb_lanes v298 = tb_lanes_select(v240, v294, v297);
                    x47 = v298;
                    const tb_lanes v299 = x48;
                    const tb_lanes v300 = tb_lanes_select(v240, v295, v299);
                    x48 = v300;
                    const tb_lanes v301 = x49;
                    const tb_lanes v302 = tb_lanes_select(v240, v296, v301);
                    x49 = v302;
                    const tb_lanes v303 = tb_lanes_mul_f(tb_lanes_bits(0x40000000u), v269);
                    const tb_lanes v304 = tb_lanes_mul_f(v303, v298);
                    const tb_lanes v305 = tb_lanes_mul_f(v303, v300);
                    const tb_lanes v306 = tb_lanes_mul_f(v303, v302);
                    const tb_lanes v307 = tb_lanes_sub_f(v304, v186);
                    const tb_lanes v308 = tb_lanes_sub_f(v305, v187);
                    const tb_lanes v309 = tb_lanes_sub_f(v306, v188);
                    const tb_lanes v310 = x39;
                    const tb_lanes v311 = tb_lanes_select(v240, v307, v310);
                    x39 = v311;
                    const tb_lanes v312 = x40;
                    const tb_lanes v313 = tb_lanes_select(v240, v308, v312);
                    x40 = v313;
                    const tb_lanes v314 = x41;
                    const tb_lanes v315 = tb_lanes_select(v240, v309, v314);
                    x41 = v315;
                    const tb_lanes v316 = tb_lanes_mul_f(v186, v311);
                    const tb_lanes v317 = tb_lanes_mul_f(v187, v313);
                    const tb_lanes v318 = tb_lanes_add_f(v316, v317);
                    const tb_lanes v319 = tb_lanes_mul_f(v188, v315);
                    const tb_lanes v320 = tb_lanes_add_f(v318, v319);
                    const tb_lanes v324 = tb_lanes_max_f(v320, tb_lanes_bits(0x0u));
                    const tb_lanes v325 = tb_lanes_min_f(v324, tb_lanes_bits(0x3f800000u));
                    const tb_lanes v326 = x42;
                    const tb_lanes v327 = tb_lanes_select(v240, v325, v326);
                    x42 = v327;
                    const tb_lanes v329 = tb_lanes_mul_f(v266, v328);
                    const tb_lanes v330 = tb_lanes_add_f(v329, tb_lanes_bits(0x3f800000u));
                    const tb_lanes v331 = x50;
                    const tb_lanes v332 = tb_lanes_select(v240, v330, v331);
                    x50 = v332;
                    const tb_lanes v333 = tb_lanes_mul_f(tb_lanes_bits(0x40490fdbu), v332);
                    const tb_lanes v334 = tb_lanes_mul_f(v333, v332);
                    const tb_lanes v335 = tb_lanes_div_f(v224, v334);
                    const tb_lanes v336 = tb_lanes_mul_f(v335, tb_lanes_bits(0x3e800000u));
                    const tb_lanes v337 = x43;
                    const tb_lanes v338 = tb_lanes_select(v240, v336, v337);
                    x43 = v338;
                }
                if (tb_lanes_any(v339))
                {
                    const tb_lanes v340 = tb_lanes_sub_f(tb_lanes_bits(0x3f800000u), v247);
                    const tb_lanes v341 = tb_lanes_sqrt_f(v340);
                    const tb_lanes v342 = x51;
                    const tb_lanes v343 = tb_lanes_select(v240, v341, v342);
                    x51 = v343;
                    const tb_lanes v344 = tb_lanes_mul_f(v209, v255);
                    const tb_lanes v345 = tb_lanes_mul_f(v210, v255);
                    const tb_lanes v346 = tb_lanes_mul_f(v211, v255);
                    const tb_lanes v347 = tb_lanes_mul_f(v214, v257);
                    const tb_lanes v348 = tb_lanes_mul_f(v217, v257);
                    const tb_lanes v349 = tb_lanes_mul_f(v220, v257);
                    const tb_lanes v350 = tb_lanes_add_f(v344, v347);
                    const tb_lanes v351 = tb_lanes_add_f(v345, v348);
                    const tb_lanes v352 = tb_lanes_add_f(v346, v349);
                    const tb_lanes v353 = tb_lanes_sqrt_f(v247);
                    const tb_lanes v354 = tb_lanes_mul_f(v350, v353);
                    const tb_lanes v355 = tb_lanes_mul_f(v351, v353);
                    const tb_lanes v356 = tb_lanes_mul_f(v352, v353);
                    const tb_lanes v357 = tb_lanes_mul_f(v186, v343);
                    const tb_lanes v358 = tb_lanes_mul_f(v187, v343);
                    const tb_lanes v359 = tb_lanes_mul_f(v188, v343);
                    const tb_lanes v360 = tb_lanes_add_f(v354, v357);
                    const tb_lanes v361 = tb_lanes_add_f(v355, v358);
                    const tb_lanes v362 = tb_lanes_add_f(v356, v359);
                    const tb_lanes v363 = x39;
                    const tb_lanes v364 = tb_lanes_select(v240, v360, v363);
                    x39 = v364;
                    const tb_lanes v365 = x40;
                    const tb_lanes v366 = tb_lanes_select(v240, v361, v365);
                    x40 = v366;
                    const tb_lanes v367 = x41;
                    const tb_lanes v368 = tb_lanes_select(v240, v362, v367);
                    x41 = v368;
                    const tb_lanes v369 = x42;
                    const tb_lanes v370 = tb_lanes_select(v240, tb_lanes_bits(0x3f800000u), v369);
                    x42 = v370;
                    const tb_lanes v371 = tb_lanes_div_f(v343, tb_lanes_bits(0x40490fdbu));
                    const tb_lanes v372 = x43;
                    const tb_lanes v373 = tb_lanes_select(v240, v371, v372);
                    x43 = v373;
                }
                const tb_lanes v374 = x42;
                const tb_lanes v375 = tb_lanes_lt_f(tb_lanes_bits(0x0u), v374);
                const tb_lanes v376 = tb_lanes_and(v240, v375);
                if (tb_lanes_any(v376))
                {
                    const tb_lanes v379 = x43;
                    const tb_lanes v380 = tb_lanes_max_f(v379, tb_lanes_bits(0x358637bdu));
                    const tb_lanes v381 = tb_lanes_mul_f(v378, v380);
                    const tb_lanes v382 = tb_lanes_div_f(tb_lanes_bits(0x3f800000u), v381);
                    const tb_lanes v383 = x52;
                    const tb_lanes v384 = tb_lanes_select(v376, v382, v383);
                    x52 = v384;
                    const tb_lanes v385 = tb_lanes_div_f(v384, v229);
                    const tb_lanes v386 = tb_lanes_log2_f(v385);
                    const tb_lanes v387 = tb_lanes_mul_f(tb_lanes_bits(0x3f000000u), v386);
                    const tb_lanes v388 = tb_lanes_add_f(v387, tb_lanes_bits(0x3f800000u));
                    const tb_lanes v392 = tb_lanes_max_f(v388, tb_lanes_bits(0x0u));
                    const tb_lanes v393 = tb_lanes_min_f(v392, v390);
                    const tb_lanes v394 = x53;
                    const tb_lanes v395 = tb_lanes_select(v376, v393, v394);
                    x53 = v395;
                    const tb_lanes v396 = x30;
                    const tb_lanes v397 = x31;
                    const tb_lanes v398 = x32;
                    const tb_lanes v399 = x39;
                    const tb_lanes v400 = x40;
                    const tb_lanes v401 = x41;
                    const tb_lanes4 v402 = tb_soft_sample_cube_level(&context->slots[0], &context->slots[1], v399, v400, v401, v395);
                    const tb_lanes v407 = tb_lanes_mul_f(v402.part[0], v374);
                    const tb_lanes v408 = tb_lanes_mul_f(v402.part[1], v374);
                    const tb_lanes v409 = tb_lanes_mul_f(v402.part[2], v374);
                    const tb_lanes v410 = tb_lanes_add_f(v396, v407);
                    const tb_lanes v411 = tb_lanes_add_f(v397, v408);
                    const tb_lanes v412 = tb_lanes_add_f(v398, v409);
                    const tb_lanes v413 = tb_lanes_select(v376, v410, v396);
                    x30 = v413;
                    const tb_lanes v414 = tb_lanes_select(v376, v411, v397);
                    x31 = v414;
                    const tb_lanes v415 = tb_lanes_select(v376, v412, v398);
                    x32 = v415;
                    const tb_lanes v416 = x33;
                    const tb_lanes v417 = tb_lanes_add_f(v416, v374);
                    const tb_lanes v418 = tb_lanes_select(v376, v417, v416);
                    x33 = v418;
                }
            }
            const tb_lanes v420 = tb_lanes_not(x230);
            const tb_lanes v421 = tb_lanes_and(v232, v420);
            const tb_lanes v422 = x34;
            const tb_lanes v423 = tb_lanes_add_i(v422, tb_lanes_bits(0x1u));
            const tb_lanes v424 = tb_lanes_select(v421, v423, v422);
            x34 = v424;
        }
        const tb_lanes v425 = x30;
        const tb_lanes v426 = x31;
        const tb_lanes v427 = x32;
        const tb_lanes v428 = x33;
        const tb_lanes v429 = tb_lanes_max_f(v428, tb_lanes_bits(0x358637bdu));
        const tb_lanes v430 = tb_lanes_div_f(v425, v429);
        const tb_lanes v431 = tb_lanes_div_f(v426, v429);
        const tb_lanes v432 = tb_lanes_div_f(v427, v429);
        out[0] = v430;
        out[1] = v431;
        out[2] = v432;
        out[3] = tb_lanes_bits(0x3f800000u);
        in += 6;
        out += 4;
    }
}
const tb_soft_shader TB_SOFT_NAME = {
    TB_SOFT_HASH, tb_soft_run, tb_soft_inputs, 2, tb_soft_outputs, 1,
    tb_soft_slots, 2, 6, 4, true, false};
/* coverage-on */
