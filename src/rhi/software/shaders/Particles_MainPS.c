/* clang-format off */
/* MainPS of /Engine/Private/Particles.hlsl, written by badger-shaderc: do not edit (docs/shaders.md). */
/* coverage-off: which way a shader goes is its own tests' to cover */
#include "soft_shaders.h"

#define TB_SOFT_NAME tb_soft_shader_Particles_MainPS
#define TB_SOFT_HASH UINT64_C(0xe83211c5db67b231)

static const tb_soft_part tb_soft_inputs[] = {
    {"SV_Position", 4, false},
    {"COLOR", 4, false},
    {"TEXCOORD0", 4, false},
    {"TEXCOORD1", 4, false},
    {"TEXCOORD2", 4, false},
    {"TEXCOORD3", 4, false},
    {"TEXCOORD4", 3, false},
    {"TEXCOORD5", 3, false},
};
static const tb_soft_part tb_soft_outputs[] = {
    {"SV_Target0", 4, false},
    {"SV_Target1", 4, false},
    {"SV_Target2", 4, false},
};
static const tb_soft_slot tb_soft_slots[] = {
    {false, 0, 4},
    {true, 0, 8},
    {false, 0, 16},
};
static void tb_soft_run(const tb_soft_context *context, size_t count,
                        const tb_lanes *in, tb_lanes *out)
{
    (void)context;
    (void)in;
    (void)out;
    const tb_lanes v198 = tb_soft_constant(context, 1, 168);
    const tb_lanes v206 = tb_soft_constant(context, 1, 172);
    const tb_lanes v214 = tb_soft_constant(context, 1, 0);
    const tb_lanes v215 = tb_soft_constant(context, 1, 16);
    const tb_lanes v216 = tb_soft_constant(context, 1, 32);
    const tb_lanes v217 = tb_soft_constant(context, 1, 48);
    const tb_lanes v218 = tb_soft_constant(context, 1, 4);
    const tb_lanes v219 = tb_soft_constant(context, 1, 20);
    const tb_lanes v220 = tb_soft_constant(context, 1, 36);
    const tb_lanes v221 = tb_soft_constant(context, 1, 52);
    const tb_lanes v222 = tb_soft_constant(context, 1, 8);
    const tb_lanes v223 = tb_soft_constant(context, 1, 24);
    const tb_lanes v224 = tb_soft_constant(context, 1, 40);
    const tb_lanes v225 = tb_soft_constant(context, 1, 56);
    const tb_lanes v226 = tb_soft_constant(context, 1, 12);
    const tb_lanes v227 = tb_soft_constant(context, 1, 28);
    const tb_lanes v228 = tb_soft_constant(context, 1, 44);
    const tb_lanes v229 = tb_soft_constant(context, 1, 60);
    const tb_lanes v236 = tb_lanes_mul_f(v217, tb_lanes_bits(0x3f800000u));
    const tb_lanes v243 = tb_lanes_mul_f(v221, tb_lanes_bits(0x3f800000u));
    const tb_lanes v250 = tb_lanes_mul_f(v225, tb_lanes_bits(0x3f800000u));
    const tb_lanes v257 = tb_lanes_mul_f(v229, tb_lanes_bits(0x3f800000u));
    const tb_lanes v270 = tb_soft_constant(context, 1, 64);
    const tb_lanes v271 = tb_soft_constant(context, 1, 68);
    const tb_lanes v272 = tb_soft_constant(context, 1, 72);
    const tb_lanes v277 = tb_soft_constant(context, 1, 80);
    const tb_lanes v278 = tb_soft_constant(context, 1, 84);
    const tb_lanes v279 = tb_soft_constant(context, 1, 88);
    for (size_t at = 0; at < count; at++)
    {
        tb_lanes x66 = tb_lanes_bits(0u);
        tb_lanes x67 = tb_lanes_bits(0u);
        tb_lanes x69 = tb_lanes_bits(0u);
        tb_lanes x70 = tb_lanes_bits(0u);
        tb_lanes x71 = tb_lanes_bits(0u);
        tb_lanes x72 = tb_lanes_bits(0u);
        tb_lanes x73 = tb_lanes_bits(0u);
        tb_lanes x74 = tb_lanes_bits(0u);
        tb_lanes x75 = tb_lanes_bits(0u);
        tb_lanes x76 = tb_lanes_bits(0u);
        tb_lanes x90 = tb_lanes_bits(0u);
        tb_lanes x91 = tb_lanes_bits(0u);
        const tb_lanes4 v137 = tb_soft_sample(&context->slots[0], &context->slots[1], in[12], in[13], tb_lanes_bits(0x0u));
        const tb_lanes4 v143 = tb_soft_sample(&context->slots[0], &context->slots[1], in[14], in[15], tb_lanes_bits(0x0u));
        const tb_lanes v149 = tb_lanes_sub_f(v143.part[0], v137.part[0]);
        const tb_lanes v150 = tb_lanes_mul_f(in[16], v149);
        const tb_lanes v151 = tb_lanes_add_f(v137.part[0], v150);
        const tb_lanes v153 = tb_lanes_sub_f(v143.part[1], v137.part[1]);
        const tb_lanes v154 = tb_lanes_mul_f(in[16], v153);
        const tb_lanes v155 = tb_lanes_add_f(v137.part[1], v154);
        const tb_lanes v157 = tb_lanes_sub_f(v143.part[2], v137.part[2]);
        const tb_lanes v158 = tb_lanes_mul_f(in[16], v157);
        const tb_lanes v159 = tb_lanes_add_f(v137.part[2], v158);
        const tb_lanes v161 = tb_lanes_sub_f(v143.part[3], v137.part[3]);
        const tb_lanes v162 = tb_lanes_mul_f(in[16], v161);
        const tb_lanes v163 = tb_lanes_add_f(v137.part[3], v162);
        const tb_lanes v164 = tb_lanes_mul_f(in[4], v151);
        const tb_lanes v165 = tb_lanes_mul_f(in[5], v155);
        const tb_lanes v166 = tb_lanes_mul_f(in[6], v159);
        const tb_lanes v167 = tb_lanes_mul_f(in[7], v163);
        x66 = v167;
        const tb_lanes v168 = tb_lanes_lt_f(tb_lanes_bits(0x3f000000u), in[19]);
        if (tb_lanes_any(v168))
        {
            const tb_lanes v169 = tb_lanes_mul_f(in[20], in[20]);
            const tb_lanes v170 = tb_lanes_mul_f(in[21], in[21]);
            const tb_lanes v171 = tb_lanes_add_f(v169, v170);
            const tb_lanes v172 = tb_lanes_sub_f(tb_lanes_bits(0x3f800000u), v171);
            const tb_lanes v176 = tb_lanes_max_f(v172, tb_lanes_bits(0x0u));
            const tb_lanes v177 = tb_lanes_min_f(v176, tb_lanes_bits(0x3f800000u));
            const tb_lanes v178 = x67;
            const tb_lanes v179 = tb_lanes_select(v168, v177, v178);
            x67 = v179;
            const tb_lanes v180 = tb_lanes_mul_f(v179, v179);
            const tb_lanes v181 = tb_lanes_mul_f(v167, v180);
            const tb_lanes v182 = tb_lanes_select(v168, v181, v167);
            x66 = v182;
        }
        const tb_lanes v184 = tb_lanes_lt_f(tb_lanes_bits(0x0u), in[18]);
        if (tb_lanes_any(v184))
        {
            const tb_lanes v187 = tb_lanes_f_to_i(in[0]);
            const tb_lanes v188 = tb_lanes_f_to_i(in[1]);
            const tb_lanes4 v189 = tb_soft_texel(&context->slots[2], v187, v188, tb_lanes_bits(0x0u));
            const tb_lanes v194 = x69;
            const tb_lanes v195 = tb_lanes_select(v184, v189.part[0], v194);
            x69 = v195;
            const tb_lanes v200 = tb_lanes_mul_f(in[0], v198);
            const tb_lanes v201 = tb_lanes_mul_f(v200, tb_lanes_bits(0x40000000u));
            const tb_lanes v202 = tb_lanes_sub_f(v201, tb_lanes_bits(0x3f800000u));
            const tb_lanes v207 = tb_lanes_mul_f(in[1], v206);
            const tb_lanes v208 = tb_lanes_mul_f(v207, tb_lanes_bits(0x40000000u));
            const tb_lanes v209 = tb_lanes_sub_f(tb_lanes_bits(0x3f800000u), v208);
            const tb_lanes v210 = x70;
            const tb_lanes v211 = tb_lanes_select(v184, v202, v210);
            x70 = v211;
            const tb_lanes v212 = x71;
            const tb_lanes v213 = tb_lanes_select(v184, v209, v212);
            x71 = v213;
            const tb_lanes v230 = tb_lanes_max_f(v195, tb_lanes_bits(0x33d6bf95u));
            const tb_lanes v231 = tb_lanes_mul_f(v214, v211);
            const tb_lanes v232 = tb_lanes_mul_f(v215, v213);
            const tb_lanes v233 = tb_lanes_add_f(v231, v232);
            const tb_lanes v234 = tb_lanes_mul_f(v216, v230);
            const tb_lanes v235 = tb_lanes_add_f(v233, v234);
            const tb_lanes v237 = tb_lanes_add_f(v235, v236);
            const tb_lanes v238 = tb_lanes_mul_f(v218, v211);
            const tb_lanes v239 = tb_lanes_mul_f(v219, v213);
            const tb_lanes v240 = tb_lanes_add_f(v238, v239);
            const tb_lanes v241 = tb_lanes_mul_f(v220, v230);
            const tb_lanes v242 = tb_lanes_add_f(v240, v241);
            const tb_lanes v244 = tb_lanes_add_f(v242, v243);
            const tb_lanes v245 = tb_lanes_mul_f(v222, v211);
            const tb_lanes v246 = tb_lanes_mul_f(v223, v213);
            const tb_lanes v247 = tb_lanes_add_f(v245, v246);
            const tb_lanes v248 = tb_lanes_mul_f(v224, v230);
            const tb_lanes v249 = tb_lanes_add_f(v247, v248);
            const tb_lanes v251 = tb_lanes_add_f(v249, v250);
            const tb_lanes v252 = tb_lanes_mul_f(v226, v211);
            const tb_lanes v253 = tb_lanes_mul_f(v227, v213);
            const tb_lanes v254 = tb_lanes_add_f(v252, v253);
            const tb_lanes v255 = tb_lanes_mul_f(v228, v230);
            const tb_lanes v256 = tb_lanes_add_f(v254, v255);
            const tb_lanes v258 = tb_lanes_add_f(v256, v257);
            const tb_lanes v259 = x72;
            const tb_lanes v260 = tb_lanes_select(v184, v237, v259);
            x72 = v260;
            const tb_lanes v261 = x73;
            const tb_lanes v262 = tb_lanes_select(v184, v244, v261);
            x73 = v262;
            const tb_lanes v263 = x74;
            const tb_lanes v264 = tb_lanes_select(v184, v251, v263);
            x74 = v264;
            const tb_lanes v265 = x75;
            const tb_lanes v266 = tb_lanes_select(v184, v258, v265);
            x75 = v266;
            const tb_lanes v267 = tb_lanes_div_f(v260, v266);
            const tb_lanes v268 = tb_lanes_div_f(v262, v266);
            const tb_lanes v269 = tb_lanes_div_f(v264, v266);
            const tb_lanes v274 = tb_lanes_sub_f(v267, v270);
            const tb_lanes v275 = tb_lanes_sub_f(v268, v271);
            const tb_lanes v276 = tb_lanes_sub_f(v269, v272);
            const tb_lanes v281 = tb_lanes_mul_f(v274, v277);
            const tb_lanes v282 = tb_lanes_mul_f(v275, v278);
            const tb_lanes v283 = tb_lanes_add_f(v281, v282);
            const tb_lanes v284 = tb_lanes_mul_f(v276, v279);
            const tb_lanes v285 = tb_lanes_add_f(v283, v284);
            const tb_lanes v286 = tb_lanes_sub_f(v285, in[22]);
            const tb_lanes v287 = x76;
            const tb_lanes v288 = tb_lanes_select(v184, v286, v287);
            x76 = v288;
            const tb_lanes v289 = x66;
            const tb_lanes v290 = tb_lanes_lt_f(tb_lanes_bits(0x0u), v195);
            const tb_lanes v291 = tb_lanes_mul_f(v288, in[18]);
            const tb_lanes v295 = tb_lanes_max_f(v291, tb_lanes_bits(0x0u));
            const tb_lanes v296 = tb_lanes_min_f(v295, tb_lanes_bits(0x3f800000u));
            const tb_lanes v297 = tb_lanes_select(v290, v296, tb_lanes_bits(0x3f800000u));
            const tb_lanes v298 = tb_lanes_mul_f(v289, v297);
            const tb_lanes v299 = tb_lanes_select(v184, v298, v289);
            x66 = v299;
        }
        const tb_lanes v301 = x66;
        const tb_lanes v302 = tb_lanes_sub_f(tb_lanes_bits(0x3f800000u), in[17]);
        const tb_lanes v303 = tb_lanes_mul_f(v301, v302);
        const tb_lanes v304 = tb_lanes_mul_f(v301, in[11]);
        const tb_lanes v305 = tb_lanes_mul_f(v164, v304);
        const tb_lanes v306 = tb_lanes_mul_f(v165, v304);
        const tb_lanes v307 = tb_lanes_mul_f(v166, v304);
        const tb_lanes v308 = tb_lanes_mul_f(in[8], v303);
        const tb_lanes v309 = tb_lanes_mul_f(in[9], v303);
        const tb_lanes v310 = tb_lanes_mul_f(in[10], v303);
        const tb_lanes v311 = tb_lanes_add_f(v305, v308);
        const tb_lanes v312 = tb_lanes_add_f(v306, v309);
        const tb_lanes v313 = tb_lanes_add_f(v307, v310);
        x90 = tb_lanes_bits(0x40000000u);
        x91 = tb_lanes_bits(0x40000000u);
        const tb_lanes v314 = tb_lanes_lt_f(tb_lanes_bits(0x0u), in[29]);
        if (tb_lanes_any(v314))
        {
            const tb_lanes v315 = tb_lanes_div_f(in[27], in[29]);
            const tb_lanes v316 = tb_lanes_div_f(in[28], in[29]);
            const tb_lanes v317 = tb_lanes_div_f(in[24], in[26]);
            const tb_lanes v318 = tb_lanes_div_f(in[25], in[26]);
            const tb_lanes v319 = tb_lanes_sub_f(v315, v317);
            const tb_lanes v320 = tb_lanes_sub_f(v316, v318);
            const tb_lanes v321 = tb_lanes_mul_f(v319, tb_lanes_bits(0x3f000000u));
            const tb_lanes v322 = tb_lanes_mul_f(v320, tb_lanes_bits(0xbf000000u));
            const tb_lanes v324 = tb_lanes_max_f(v321, tb_lanes_bits(0xc0000000u));
            const tb_lanes v325 = tb_lanes_min_f(v324, tb_lanes_bits(0x40000000u));
            const tb_lanes v327 = tb_lanes_max_f(v322, tb_lanes_bits(0xc0000000u));
            const tb_lanes v328 = tb_lanes_min_f(v327, tb_lanes_bits(0x40000000u));
            const tb_lanes v329 = tb_lanes_select(v314, v325, tb_lanes_bits(0x40000000u));
            x90 = v329;
            const tb_lanes v330 = tb_lanes_select(v314, v328, tb_lanes_bits(0x40000000u));
            x91 = v330;
        }
        const tb_lanes v332 = x90;
        const tb_lanes v333 = x91;
        const tb_lanes v334 = tb_lanes_le_f(tb_lanes_bits(0x3f000000u), v301);
        const tb_lanes v335 = tb_lanes_select(v334, tb_lanes_bits(0x3f800000u), tb_lanes_bits(0x0u));
        out[0] = v311;
        out[1] = v312;
        out[2] = v313;
        out[3] = v303;
        out[4] = v332;
        out[5] = v333;
        out[6] = tb_lanes_bits(0x0u);
        out[7] = v335;
        out[8] = tb_lanes_bits(0x0u);
        out[9] = tb_lanes_bits(0x0u);
        out[10] = tb_lanes_bits(0x0u);
        out[11] = tb_lanes_bits(0x0u);
        in += 30;
        out += 12;
    }
}
const tb_soft_shader TB_SOFT_NAME = {
    TB_SOFT_HASH, tb_soft_run, tb_soft_inputs, 8, tb_soft_outputs, 3,
    tb_soft_slots, 3, 30, 12, true, false};
/* coverage-on */
