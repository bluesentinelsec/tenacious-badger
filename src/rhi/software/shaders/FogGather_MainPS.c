/* clang-format off */
/* MainPS of /Engine/Private/FogGather.hlsl, written by badger-shaderc: do not edit (docs/shaders.md). */
/* coverage-off: which way a shader goes is its own tests' to cover */
#include "soft_shaders.h"

#define TB_SOFT_NAME tb_soft_shader_FogGather_MainPS
#define TB_SOFT_HASH UINT64_C(0x87da2467b920145d)

static const tb_soft_part tb_soft_inputs[] = {
    {"SV_Position", 4, false},
};
static const tb_soft_part tb_soft_outputs[] = {
    {"SV_Target", 4, false},
};
static const tb_soft_slot tb_soft_slots[] = {
    {false, 1, 176},
    {false, 0, 100},
};
static void tb_soft_run(const tb_soft_context *context, size_t count,
                        const tb_lanes *in, tb_lanes *out)
{
    (void)context;
    (void)in;
    (void)out;
    const tb_lanes v153 = tb_soft_constant(context, 1, 236);
    const tb_lanes v154 = tb_lanes_sub_i(v153, tb_lanes_bits(0x1u));
    const tb_lanes v184 = tb_lanes_add_i(v154, tb_lanes_bits(0x50u));
    const tb_lanes4 v185 = tb_soft_load(&context->slots[0], v184);
    for (size_t at = 0; at < count; at++)
    {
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
        tb_lanes x257 = tb_lanes_bits(0u);
        x53 = tb_lanes_bits(0u);
        const tb_lanes v225 = tb_lanes_f_to_u(in[0]);
        const tb_lanes v226 = tb_lanes_f_to_u(in[1]);
        const tb_lanes v227 = tb_lanes_div_u(v225, v185.part[0]);
        const tb_lanes v228 = tb_lanes_div_u(v226, v185.part[1]);
        const tb_lanes v229 = tb_lanes_mul_i(v227, v185.part[0]);
        const tb_lanes v230 = tb_lanes_mul_i(v228, v185.part[1]);
        const tb_lanes v231 = tb_lanes_sub_i(v225, v229);
        const tb_lanes v232 = tb_lanes_sub_i(v226, v230);
        const tb_lanes v233 = tb_lanes_mul_i(v228, v185.part[3]);
        const tb_lanes v234 = tb_lanes_add_i(v233, v227);
        const tb_lanes v235 = tb_lanes_lt_u(v234, v185.part[2]);
        const tb_lanes v236 = tb_lanes_not(v235);
        if (tb_lanes_any(v236))
        {
            const tb_lanes v237 = x49;
            const tb_lanes v238 = tb_lanes_select(v236, tb_lanes_bits(0x0u), v237);
            x49 = v238;
            const tb_lanes v239 = x50;
            const tb_lanes v240 = tb_lanes_select(v236, tb_lanes_bits(0x0u), v239);
            x50 = v240;
            const tb_lanes v241 = x51;
            const tb_lanes v242 = tb_lanes_select(v236, tb_lanes_bits(0x0u), v241);
            x51 = v242;
            const tb_lanes v243 = x52;
            const tb_lanes v244 = tb_lanes_select(v236, tb_lanes_bits(0x0u), v243);
            x52 = v244;
            x53 = tb_lanes_or(x53, v236);
        }
        const tb_lanes v246 = tb_lanes_not(x53);
        if (tb_lanes_any(v246))
        {
            const tb_lanes v247 = x38;
            const tb_lanes v248 = tb_lanes_select(v246, tb_lanes_bits(0x0u), v247);
            x38 = v248;
            const tb_lanes v249 = x39;
            const tb_lanes v250 = tb_lanes_select(v246, tb_lanes_bits(0x0u), v249);
            x39 = v250;
            const tb_lanes v251 = x40;
            const tb_lanes v252 = tb_lanes_select(v246, tb_lanes_bits(0x0u), v251);
            x40 = v252;
            const tb_lanes v253 = x41;
            const tb_lanes v254 = tb_lanes_select(v246, tb_lanes_bits(0x0u), v253);
            x41 = v254;
            const tb_lanes v255 = x42;
            const tb_lanes v256 = tb_lanes_select(v246, tb_lanes_bits(0x0u), v255);
            x42 = v256;
            x257 = tb_lanes_bits(0u);
            for (;;)
            {
                const tb_lanes v259 = tb_lanes_not(x257);
                const tb_lanes v260 = tb_lanes_and(v246, v259);
                const tb_lanes v261 = tb_lanes_not(x53);
                const tb_lanes v262 = tb_lanes_and(v260, v261);
                if (!tb_lanes_any(v262))
                {
                    break;
                }
                const tb_lanes v263 = x42;
                const tb_lanes v264 = tb_lanes_lt_u(v234, v263);
                const tb_lanes v265 = tb_lanes_not(v264);
                const tb_lanes v266 = tb_lanes_not(v265);
                const tb_lanes v267 = tb_lanes_and(v262, v266);
                x257 = tb_lanes_or(x257, v267);
                const tb_lanes v269 = tb_lanes_not(x257);
                const tb_lanes v270 = tb_lanes_and(v262, v269);
                if (tb_lanes_any(v270))
                {
                    const tb_lanes v271 = tb_lanes_rem_u(v263, v185.part[3]);
                    const tb_lanes v272 = tb_lanes_div_u(v263, v185.part[3]);
                    const tb_lanes v273 = x43;
                    const tb_lanes v274 = tb_lanes_select(v270, v271, v273);
                    x43 = v274;
                    const tb_lanes v275 = x44;
                    const tb_lanes v276 = tb_lanes_select(v270, v272, v275);
                    x44 = v276;
                    const tb_lanes v277 = tb_lanes_mul_i(v274, v185.part[0]);
                    const tb_lanes v278 = tb_lanes_mul_i(v276, v185.part[1]);
                    const tb_lanes v279 = tb_lanes_add_i(v231, v277);
                    const tb_lanes v280 = tb_lanes_add_i(v232, v278);
                    const tb_lanes4 v281 = tb_soft_texel(&context->slots[1], v279, v280, tb_lanes_bits(0x0u));
                    const tb_lanes v286 = x45;
                    const tb_lanes v287 = tb_lanes_select(v270, v281.part[0], v286);
                    x45 = v287;
                    const tb_lanes v288 = x46;
                    const tb_lanes v289 = tb_lanes_select(v270, v281.part[1], v288);
                    x46 = v289;
                    const tb_lanes v290 = x47;
                    const tb_lanes v291 = tb_lanes_select(v270, v281.part[2], v290);
                    x47 = v291;
                    const tb_lanes v292 = x48;
                    const tb_lanes v293 = tb_lanes_select(v270, v281.part[3], v292);
                    x48 = v293;
                    const tb_lanes v294 = x38;
                    const tb_lanes v295 = x39;
                    const tb_lanes v296 = x40;
                    const tb_lanes v297 = x41;
                    const tb_lanes v298 = tb_lanes_sub_f(tb_lanes_bits(0x3f800000u), v297);
                    const tb_lanes v299 = tb_lanes_mul_f(v293, v298);
                    const tb_lanes v300 = tb_lanes_mul_f(v287, v299);
                    const tb_lanes v301 = tb_lanes_mul_f(v289, v299);
                    const tb_lanes v302 = tb_lanes_mul_f(v291, v299);
                    const tb_lanes v303 = tb_lanes_mul_f(tb_lanes_bits(0x3f800000u), v299);
                    const tb_lanes v304 = tb_lanes_add_f(v294, v300);
                    const tb_lanes v305 = tb_lanes_add_f(v295, v301);
                    const tb_lanes v306 = tb_lanes_add_f(v296, v302);
                    const tb_lanes v307 = tb_lanes_add_f(v297, v303);
                    const tb_lanes v308 = tb_lanes_select(v270, v304, v294);
                    x38 = v308;
                    const tb_lanes v309 = tb_lanes_select(v270, v305, v295);
                    x39 = v309;
                    const tb_lanes v310 = tb_lanes_select(v270, v306, v296);
                    x40 = v310;
                    const tb_lanes v311 = tb_lanes_select(v270, v307, v297);
                    x41 = v311;
                }
                const tb_lanes v312 = tb_lanes_not(x257);
                const tb_lanes v313 = tb_lanes_and(v262, v312);
                const tb_lanes v314 = tb_lanes_not(x53);
                const tb_lanes v315 = tb_lanes_and(v313, v314);
                const tb_lanes v316 = x42;
                const tb_lanes v317 = tb_lanes_add_i(v316, tb_lanes_bits(0x1u));
                const tb_lanes v318 = tb_lanes_select(v315, v317, v316);
                x42 = v318;
            }
            const tb_lanes v319 = x38;
            const tb_lanes v320 = x39;
            const tb_lanes v321 = x40;
            const tb_lanes v322 = x41;
            const tb_lanes v323 = x49;
            const tb_lanes v324 = tb_lanes_select(v246, v319, v323);
            x49 = v324;
            const tb_lanes v325 = x50;
            const tb_lanes v326 = tb_lanes_select(v246, v320, v325);
            x50 = v326;
            const tb_lanes v327 = x51;
            const tb_lanes v328 = tb_lanes_select(v246, v321, v327);
            x51 = v328;
            const tb_lanes v329 = x52;
            const tb_lanes v330 = tb_lanes_select(v246, v322, v329);
            x52 = v330;
            x53 = tb_lanes_or(x53, v246);
        }
        const tb_lanes v331 = x49;
        const tb_lanes v332 = x50;
        const tb_lanes v333 = x51;
        const tb_lanes v334 = x52;
        out[0] = v331;
        out[1] = v332;
        out[2] = v333;
        out[3] = v334;
        in += 4;
        out += 4;
    }
}
const tb_soft_shader TB_SOFT_NAME = {
    TB_SOFT_HASH, tb_soft_run, tb_soft_inputs, 1, tb_soft_outputs, 1,
    tb_soft_slots, 2, 4, 4, true, false};
/* coverage-on */
