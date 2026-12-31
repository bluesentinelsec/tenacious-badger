/* clang-format off */
/* MainPS of /Engine/Private/LensBlur.hlsl, written by badger-shaderc: do not edit (docs/shaders.md). */
/* coverage-off: which way a shader goes is its own tests' to cover */
#include "soft_shaders.h"

#define TB_SOFT_NAME tb_soft_shader_LensBlur_MainPS
#define TB_SOFT_HASH UINT64_C(0xa125230a829696b2)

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
    const tb_lanes v93 = tb_soft_constant(context, 0, 28);
    const tb_lanes v98 = tb_soft_constant(context, 0, 32);
    const tb_lanes v99 = tb_soft_constant(context, 0, 36);
    const tb_lanes v158 = tb_soft_constant(context, 0, 24);
    const tb_lanes v169 = tb_soft_constant(context, 0, 24);
    const tb_lanes v170 = tb_lanes_u_to_f(v169);
    const tb_lanes v194 = tb_soft_constant(context, 0, 0);
    const tb_lanes v195 = tb_soft_constant(context, 0, 4);
    const tb_lanes v198 = tb_lanes_f_to_i(v194);
    const tb_lanes v199 = tb_lanes_f_to_i(v195);
    const tb_lanes v200 = tb_lanes_sub_i(v198, tb_lanes_bits(0x1u));
    const tb_lanes v201 = tb_lanes_sub_i(v199, tb_lanes_bits(0x1u));
    const tb_lanes v322 = tb_soft_constant(context, 0, 24);
    const tb_lanes v323 = tb_lanes_u_to_f(v322);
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
        tb_lanes x51 = tb_lanes_bits(0u);
        tb_lanes x52 = tb_lanes_bits(0u);
        tb_lanes x151 = tb_lanes_bits(0u);
        tb_lanes x236 = tb_lanes_bits(0u);
        tb_lanes x237 = tb_lanes_bits(0u);
        tb_lanes x238 = tb_lanes_bits(0u);
        tb_lanes x265 = tb_lanes_bits(0u);
        tb_lanes x266 = tb_lanes_bits(0u);
        tb_lanes x267 = tb_lanes_bits(0u);
        x52 = tb_lanes_bits(0u);
        const tb_lanes v86 = tb_lanes_f_to_i(in[0]);
        const tb_lanes v87 = tb_lanes_f_to_i(in[1]);
        const tb_lanes4 v88 = tb_soft_texel(&context->slots[0], v86, v87, tb_lanes_bits(0x0u));
        const tb_lanes v94 = tb_lanes_div_f(in[0], v93);
        const tb_lanes v95 = tb_lanes_div_f(in[1], v93);
        const tb_lanes v96 = tb_lanes_f_to_i(v94);
        const tb_lanes v97 = tb_lanes_f_to_i(v95);
        const tb_lanes v100 = tb_lanes_min_i(v96, v98);
        const tb_lanes v101 = tb_lanes_min_i(v97, v99);
        const tb_lanes4 v102 = tb_soft_texel(&context->slots[1], v100, v101, tb_lanes_bits(0x0u));
        const tb_lanes v107 = tb_lanes_abs_f(v102.part[0]);
        const tb_lanes v108 = tb_lanes_lt_f(v107, tb_lanes_bits(0x3f000000u));
        if (tb_lanes_any(v108))
        {
            const tb_lanes v109 = x48;
            const tb_lanes v110 = tb_lanes_select(v108, v88.part[0], v109);
            x48 = v110;
            const tb_lanes v111 = x49;
            const tb_lanes v112 = tb_lanes_select(v108, v88.part[1], v111);
            x49 = v112;
            const tb_lanes v113 = x50;
            const tb_lanes v114 = tb_lanes_select(v108, v88.part[2], v113);
            x50 = v114;
            const tb_lanes v115 = x51;
            const tb_lanes v116 = tb_lanes_select(v108, tb_lanes_bits(0x0u), v115);
            x51 = v116;
            x52 = tb_lanes_or(x52, v108);
        }
        const tb_lanes v118 = tb_lanes_not(x52);
        if (tb_lanes_any(v118))
        {
            const tb_lanes v119 = tb_lanes_abs_f(v88.part[3]);
            const tb_lanes v120 = x20;
            const tb_lanes v121 = tb_lanes_select(v118, v119, v120);
            x20 = v121;
            const tb_lanes v122 = tb_lanes_rem_u(v86, tb_lanes_bits(0x3u));
            const tb_lanes v123 = tb_lanes_rem_u(v87, tb_lanes_bits(0x3u));
            const tb_lanes v124 = x21;
            const tb_lanes v125 = tb_lanes_select(v118, v122, v124);
            x21 = v125;
            const tb_lanes v126 = x22;
            const tb_lanes v127 = tb_lanes_select(v118, v123, v126);
            x22 = v127;
            const tb_lanes v128 = tb_lanes_mul_i(v127, tb_lanes_bits(0x3u));
            const tb_lanes v129 = tb_lanes_add_i(v125, v128);
            const tb_lanes v130 = tb_lanes_u_to_f(v129);
            const tb_lanes v131 = x23;
            const tb_lanes v132 = tb_lanes_select(v118, v130, v131);
            x23 = v132;
            const tb_lanes v133 = x24;
            const tb_lanes v134 = tb_lanes_select(v118, v88.part[0], v133);
            x24 = v134;
            const tb_lanes v135 = x25;
            const tb_lanes v136 = tb_lanes_select(v118, v88.part[1], v135);
            x25 = v136;
            const tb_lanes v137 = x26;
            const tb_lanes v138 = tb_lanes_select(v118, v88.part[2], v137);
            x26 = v138;
            const tb_lanes v139 = x27;
            const tb_lanes v140 = tb_lanes_select(v118, tb_lanes_bits(0x3f800000u), v139);
            x27 = v140;
            const tb_lanes v141 = x28;
            const tb_lanes v142 = tb_lanes_select(v118, tb_lanes_bits(0x0u), v141);
            x28 = v142;
            const tb_lanes v143 = x29;
            const tb_lanes v144 = tb_lanes_select(v118, tb_lanes_bits(0x0u), v143);
            x29 = v144;
            const tb_lanes v145 = x30;
            const tb_lanes v146 = tb_lanes_select(v118, tb_lanes_bits(0x0u), v145);
            x30 = v146;
            const tb_lanes v147 = x31;
            const tb_lanes v148 = tb_lanes_select(v118, tb_lanes_bits(0x0u), v147);
            x31 = v148;
            const tb_lanes v149 = x32;
            const tb_lanes v150 = tb_lanes_select(v118, tb_lanes_bits(0x0u), v149);
            x32 = v150;
            x151 = tb_lanes_bits(0u);
            for (;;)
            {
                const tb_lanes v153 = tb_lanes_not(x151);
                const tb_lanes v154 = tb_lanes_and(v118, v153);
                const tb_lanes v155 = tb_lanes_not(x52);
                const tb_lanes v156 = tb_lanes_and(v154, v155);
                if (!tb_lanes_any(v156))
                {
                    break;
                }
                const tb_lanes v157 = x32;
                const tb_lanes v159 = tb_lanes_lt_u(v157, v158);
                const tb_lanes v160 = tb_lanes_not(v159);
                const tb_lanes v161 = tb_lanes_and(v156, v160);
                x151 = tb_lanes_or(x151, v161);
                const tb_lanes v163 = tb_lanes_not(x151);
                const tb_lanes v164 = tb_lanes_and(v156, v163);
                if (tb_lanes_any(v164))
                {
                    const tb_lanes v165 = tb_lanes_u_to_f(v157);
                    const tb_lanes v166 = tb_lanes_add_f(v132, tb_lanes_bits(0x3f000000u));
                    const tb_lanes v167 = tb_lanes_div_f(v166, tb_lanes_bits(0x41100000u));
                    const tb_lanes v168 = tb_lanes_add_f(v165, v167);
                    const tb_lanes v171 = tb_lanes_div_f(v168, v170);
                    const tb_lanes v172 = tb_lanes_sqrt_f(v171);
                    const tb_lanes v173 = tb_lanes_mul_f(v107, v172);
                    const tb_lanes v174 = x33;
                    const tb_lanes v175 = tb_lanes_select(v164, v173, v174);
                    x33 = v175;
                    const tb_lanes v176 = tb_lanes_u_to_f(v157);
                    const tb_lanes v177 = tb_lanes_mul_f(v176, tb_lanes_bits(0x401998ffu));
                    const tb_lanes v178 = tb_lanes_mul_f(v132, tb_lanes_bits(0x3f32b8c2u));
                    const tb_lanes v179 = tb_lanes_add_f(v177, v178);
                    const tb_lanes v180 = x34;
                    const tb_lanes v181 = tb_lanes_select(v164, v179, v180);
                    x34 = v181;
                    const tb_lanes v182 = tb_lanes_cos_f(v181);
                    const tb_lanes v183 = tb_lanes_sin_f(v181);
                    const tb_lanes v184 = tb_lanes_mul_f(v182, v175);
                    const tb_lanes v185 = tb_lanes_mul_f(v183, v175);
                    const tb_lanes v186 = tb_lanes_add_f(in[0], v184);
                    const tb_lanes v187 = tb_lanes_add_f(in[1], v185);
                    const tb_lanes v188 = tb_lanes_f_to_i(v186);
                    const tb_lanes v189 = tb_lanes_f_to_i(v187);
                    const tb_lanes v190 = x35;
                    const tb_lanes v191 = tb_lanes_select(v164, v188, v190);
                    x35 = v191;
                    const tb_lanes v192 = x36;
                    const tb_lanes v193 = tb_lanes_select(v164, v189, v192);
                    x36 = v193;
                    const tb_lanes v203 = tb_lanes_max_i(v191, tb_lanes_bits(0x0u));
                    const tb_lanes v204 = tb_lanes_min_i(v203, v200);
                    const tb_lanes v206 = tb_lanes_max_i(v193, tb_lanes_bits(0x0u));
                    const tb_lanes v207 = tb_lanes_min_i(v206, v201);
                    const tb_lanes4 v208 = tb_soft_texel(&context->slots[0], v204, v207, tb_lanes_bits(0x0u));
                    const tb_lanes v213 = x37;
                    const tb_lanes v214 = tb_lanes_select(v164, v208.part[0], v213);
                    x37 = v214;
                    const tb_lanes v215 = x38;
                    const tb_lanes v216 = tb_lanes_select(v164, v208.part[1], v215);
                    x38 = v216;
                    const tb_lanes v217 = x39;
                    const tb_lanes v218 = tb_lanes_select(v164, v208.part[2], v217);
                    x39 = v218;
                    const tb_lanes v219 = x40;
                    const tb_lanes v220 = tb_lanes_select(v164, v208.part[3], v219);
                    x40 = v220;
                    const tb_lanes v221 = tb_lanes_abs_f(v220);
                    const tb_lanes v222 = tb_lanes_max_f(v221, tb_lanes_bits(0x3f800000u));
                    const tb_lanes v223 = x41;
                    const tb_lanes v224 = tb_lanes_select(v164, v222, v223);
                    x41 = v224;
                    const tb_lanes v225 = tb_lanes_sub_f(v88.part[3], v220);
                    const tb_lanes v226 = tb_lanes_mul_f(tb_lanes_bits(0x3f000000u), v225);
                    const tb_lanes v227 = tb_lanes_add_f(tb_lanes_bits(0x3f000000u), v226);
                    const tb_lanes v231 = tb_lanes_max_f(v227, tb_lanes_bits(0x0u));
                    const tb_lanes v232 = tb_lanes_min_f(v231, tb_lanes_bits(0x3f800000u));
                    const tb_lanes v233 = x42;
                    const tb_lanes v234 = tb_lanes_select(v164, v232, v233);
                    x42 = v234;
                    const tb_lanes v235 = tb_lanes_abs_f(v220);
                    const tb_lanes v240 = x236;
                    const tb_lanes v241 = tb_lanes_select(v164, v235, v240);
                    x236 = v241;
                    const tb_lanes v242 = x237;
                    const tb_lanes v243 = tb_lanes_select(v164, v175, v242);
                    x237 = v243;
                    const tb_lanes v244 = tb_lanes_sub_f(v241, v243);
                    const tb_lanes v245 = tb_lanes_add_f(v244, tb_lanes_bits(0x3f000000u));
                    const tb_lanes v249 = tb_lanes_max_f(v245, tb_lanes_bits(0x0u));
                    const tb_lanes v250 = tb_lanes_min_f(v249, tb_lanes_bits(0x3f800000u));
                    const tb_lanes v251 = x238;
                    const tb_lanes v252 = tb_lanes_select(v164, v250, v251);
                    x238 = v252;
                    const tb_lanes v253 = tb_lanes_mul_f(v234, v252);
                    const tb_lanes v254 = tb_lanes_mul_f(v107, v107);
                    const tb_lanes v255 = tb_lanes_mul_f(v253, v254);
                    const tb_lanes v256 = tb_lanes_mul_f(v224, v224);
                    const tb_lanes v257 = tb_lanes_div_f(v255, v256);
                    const tb_lanes v258 = x43;
                    const tb_lanes v259 = tb_lanes_select(v164, v257, v258);
                    x43 = v259;
                    const tb_lanes v260 = x24;
                    const tb_lanes v261 = x25;
                    const tb_lanes v262 = x26;
                    const tb_lanes v263 = x27;
                    const tb_lanes v264 = tb_lanes_sub_f(tb_lanes_bits(0x3f800000u), v234);
                    const tb_lanes v269 = x265;
                    const tb_lanes v270 = tb_lanes_select(v164, v121, v269);
                    x265 = v270;
                    const tb_lanes v271 = x266;
                    const tb_lanes v272 = tb_lanes_select(v164, v175, v271);
                    x266 = v272;
                    const tb_lanes v273 = tb_lanes_sub_f(v270, v272);
                    const tb_lanes v274 = tb_lanes_add_f(v273, tb_lanes_bits(0x3f000000u));
                    const tb_lanes v278 = tb_lanes_max_f(v274, tb_lanes_bits(0x0u));
                    const tb_lanes v279 = tb_lanes_min_f(v278, tb_lanes_bits(0x3f800000u));
                    const tb_lanes v280 = x267;
                    const tb_lanes v281 = tb_lanes_select(v164, v279, v280);
                    x267 = v281;
                    const tb_lanes v282 = tb_lanes_mul_f(v264, v281);
                    const tb_lanes v283 = tb_lanes_mul_f(v214, v282);
                    const tb_lanes v284 = tb_lanes_mul_f(v216, v282);
                    const tb_lanes v285 = tb_lanes_mul_f(v218, v282);
                    const tb_lanes v286 = tb_lanes_mul_f(tb_lanes_bits(0x3f800000u), v282);
                    const tb_lanes v287 = tb_lanes_add_f(v260, v283);
                    const tb_lanes v288 = tb_lanes_add_f(v261, v284);
                    const tb_lanes v289 = tb_lanes_add_f(v262, v285);
                    const tb_lanes v290 = tb_lanes_add_f(v263, v286);
                    const tb_lanes v291 = tb_lanes_select(v164, v287, v260);
                    x24 = v291;
                    const tb_lanes v292 = tb_lanes_select(v164, v288, v261);
                    x25 = v292;
                    const tb_lanes v293 = tb_lanes_select(v164, v289, v262);
                    x26 = v293;
                    const tb_lanes v294 = tb_lanes_select(v164, v290, v263);
                    x27 = v294;
                    const tb_lanes v295 = x28;
                    const tb_lanes v296 = x29;
                    const tb_lanes v297 = x30;
                    const tb_lanes v298 = x31;
                    const tb_lanes v299 = tb_lanes_mul_f(v214, v259);
                    const tb_lanes v300 = tb_lanes_mul_f(v216, v259);
                    const tb_lanes v301 = tb_lanes_mul_f(v218, v259);
                    const tb_lanes v302 = tb_lanes_mul_f(tb_lanes_bits(0x3f800000u), v259);
                    const tb_lanes v303 = tb_lanes_add_f(v295, v299);
                    const tb_lanes v304 = tb_lanes_add_f(v296, v300);
                    const tb_lanes v305 = tb_lanes_add_f(v297, v301);
                    const tb_lanes v306 = tb_lanes_add_f(v298, v302);
                    const tb_lanes v307 = tb_lanes_select(v164, v303, v295);
                    x28 = v307;
                    const tb_lanes v308 = tb_lanes_select(v164, v304, v296);
                    x29 = v308;
                    const tb_lanes v309 = tb_lanes_select(v164, v305, v297);
                    x30 = v309;
                    const tb_lanes v310 = tb_lanes_select(v164, v306, v298);
                    x31 = v310;
                }
                const tb_lanes v311 = tb_lanes_not(x151);
                const tb_lanes v312 = tb_lanes_and(v156, v311);
                const tb_lanes v313 = tb_lanes_not(x52);
                const tb_lanes v314 = tb_lanes_and(v312, v313);
                const tb_lanes v315 = x32;
                const tb_lanes v316 = tb_lanes_add_i(v315, tb_lanes_bits(0x1u));
                const tb_lanes v317 = tb_lanes_select(v314, v316, v315);
                x32 = v317;
            }
            const tb_lanes v318 = x28;
            const tb_lanes v319 = x29;
            const tb_lanes v320 = x30;
            const tb_lanes v321 = x31;
            const tb_lanes v324 = tb_lanes_div_f(v321, v323);
            const tb_lanes v328 = tb_lanes_max_f(v324, tb_lanes_bits(0x0u));
            const tb_lanes v329 = tb_lanes_min_f(v328, tb_lanes_bits(0x3f800000u));
            const tb_lanes v330 = x44;
            const tb_lanes v331 = tb_lanes_select(v118, v329, v330);
            x44 = v331;
            const tb_lanes v332 = x24;
            const tb_lanes v333 = x25;
            const tb_lanes v334 = x26;
            const tb_lanes v335 = x27;
            const tb_lanes v336 = tb_lanes_div_f(v332, v335);
            const tb_lanes v337 = tb_lanes_div_f(v333, v335);
            const tb_lanes v338 = tb_lanes_div_f(v334, v335);
            const tb_lanes v339 = x45;
            const tb_lanes v340 = tb_lanes_select(v118, v336, v339);
            x45 = v340;
            const tb_lanes v341 = x46;
            const tb_lanes v342 = tb_lanes_select(v118, v337, v341);
            x46 = v342;
            const tb_lanes v343 = x47;
            const tb_lanes v344 = tb_lanes_select(v118, v338, v343);
            x47 = v344;
            const tb_lanes v345 = tb_lanes_max_f(v321, tb_lanes_bits(0x3727c5acu));
            const tb_lanes v346 = tb_lanes_div_f(v318, v345);
            const tb_lanes v347 = tb_lanes_div_f(v319, v345);
            const tb_lanes v348 = tb_lanes_div_f(v320, v345);
            const tb_lanes v350 = tb_lanes_sub_f(v346, v340);
            const tb_lanes v351 = tb_lanes_mul_f(v331, v350);
            const tb_lanes v352 = tb_lanes_add_f(v340, v351);
            const tb_lanes v354 = tb_lanes_sub_f(v347, v342);
            const tb_lanes v355 = tb_lanes_mul_f(v331, v354);
            const tb_lanes v356 = tb_lanes_add_f(v342, v355);
            const tb_lanes v358 = tb_lanes_sub_f(v348, v344);
            const tb_lanes v359 = tb_lanes_mul_f(v331, v358);
            const tb_lanes v360 = tb_lanes_add_f(v344, v359);
            const tb_lanes v361 = x48;
            const tb_lanes v362 = tb_lanes_select(v118, v352, v361);
            x48 = v362;
            const tb_lanes v363 = x49;
            const tb_lanes v364 = tb_lanes_select(v118, v356, v363);
            x49 = v364;
            const tb_lanes v365 = x50;
            const tb_lanes v366 = tb_lanes_select(v118, v360, v365);
            x50 = v366;
            const tb_lanes v367 = x51;
            const tb_lanes v368 = tb_lanes_select(v118, v331, v367);
            x51 = v368;
            x52 = tb_lanes_or(x52, v118);
        }
        const tb_lanes v369 = x48;
        const tb_lanes v370 = x49;
        const tb_lanes v371 = x50;
        const tb_lanes v372 = x51;
        out[0] = v369;
        out[1] = v370;
        out[2] = v371;
        out[3] = v372;
        in += 4;
        out += 4;
    }
}
const tb_soft_shader TB_SOFT_NAME = {
    TB_SOFT_HASH, tb_soft_run, tb_soft_inputs, 1, tb_soft_outputs, 1,
    tb_soft_slots, 2, 4, 4, true, false};
/* coverage-on */
