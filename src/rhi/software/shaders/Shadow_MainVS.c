/* clang-format off */
/* MainVS of /Engine/Private/Shadow.hlsl, written by badger-shaderc: do not edit (docs/shaders.md). */
/* coverage-off: which way a shader goes is its own tests' to cover */
#include "soft_shaders.h"

#define TB_SOFT_NAME tb_soft_shader_Shadow_MainVS
#define TB_SOFT_HASH UINT64_C(0xd0118590ff94cb63)

static const tb_soft_part tb_soft_inputs[] = {
    {"POSITION", 3, false},
    {"TEXCOORD0", 2, false},
    {"SV_InstanceID", 1, true},
};
static const tb_soft_part tb_soft_outputs[] = {
    {"SV_Position", 4, false},
    {"TEXCOORD0", 2, false},
};
static const tb_soft_slot tb_soft_slots[] = {
    {false, 0, 96},
};
static void tb_soft_run(const tb_soft_context *context, size_t count,
                        const tb_lanes *in, tb_lanes *out)
{
    (void)context;
    (void)in;
    (void)out;
    const tb_lanes v53 = tb_soft_constant(context, 0, 100);
    const tb_lanes v154 = tb_soft_constant(context, 0, 0);
    const tb_lanes v155 = tb_soft_constant(context, 0, 16);
    const tb_lanes v156 = tb_soft_constant(context, 0, 32);
    const tb_lanes v157 = tb_soft_constant(context, 0, 48);
    const tb_lanes v158 = tb_soft_constant(context, 0, 4);
    const tb_lanes v159 = tb_soft_constant(context, 0, 20);
    const tb_lanes v160 = tb_soft_constant(context, 0, 36);
    const tb_lanes v161 = tb_soft_constant(context, 0, 52);
    const tb_lanes v162 = tb_soft_constant(context, 0, 8);
    const tb_lanes v163 = tb_soft_constant(context, 0, 24);
    const tb_lanes v164 = tb_soft_constant(context, 0, 40);
    const tb_lanes v165 = tb_soft_constant(context, 0, 56);
    const tb_lanes v166 = tb_soft_constant(context, 0, 12);
    const tb_lanes v167 = tb_soft_constant(context, 0, 28);
    const tb_lanes v168 = tb_soft_constant(context, 0, 44);
    const tb_lanes v169 = tb_soft_constant(context, 0, 60);
    const tb_lanes v219 = tb_lanes_mul_f(v157, tb_lanes_bits(0x3f800000u));
    const tb_lanes v226 = tb_lanes_mul_f(v161, tb_lanes_bits(0x3f800000u));
    const tb_lanes v233 = tb_lanes_mul_f(v165, tb_lanes_bits(0x3f800000u));
    const tb_lanes v240 = tb_lanes_mul_f(v169, tb_lanes_bits(0x3f800000u));
    const tb_lanes v242 = tb_soft_constant(context, 0, 64);
    const tb_lanes v243 = tb_soft_constant(context, 0, 68);
    const tb_lanes v250 = tb_soft_constant(context, 0, 72);
    const tb_lanes v251 = tb_soft_constant(context, 0, 76);
    for (size_t at = 0; at < count; at++)
    {
        const tb_lanes v112 = tb_lanes_mul_i(in[5], tb_lanes_bits(0x4u));
        const tb_lanes v113 = tb_lanes_add_i(v53, v112);
        const tb_lanes4 v114 = tb_soft_load(&context->slots[0], v113);
        const tb_lanes4 v119 = tb_soft_load(&context->slots[0], v114.part[0]);
        const tb_lanes v124 = tb_lanes_add_i(v114.part[0], tb_lanes_bits(0x10u));
        const tb_lanes4 v125 = tb_soft_load(&context->slots[0], v124);
        const tb_lanes v130 = tb_lanes_add_i(v114.part[0], tb_lanes_bits(0x20u));
        const tb_lanes4 v131 = tb_soft_load(&context->slots[0], v130);
        const tb_lanes v193 = tb_lanes_mul_f(v119.part[0], in[0]);
        const tb_lanes v194 = tb_lanes_mul_f(v119.part[1], in[1]);
        const tb_lanes v195 = tb_lanes_add_f(v193, v194);
        const tb_lanes v196 = tb_lanes_mul_f(v119.part[2], in[2]);
        const tb_lanes v197 = tb_lanes_add_f(v195, v196);
        const tb_lanes v198 = tb_lanes_mul_f(v119.part[3], tb_lanes_bits(0x3f800000u));
        const tb_lanes v199 = tb_lanes_add_f(v197, v198);
        const tb_lanes v200 = tb_lanes_mul_f(v125.part[0], in[0]);
        const tb_lanes v201 = tb_lanes_mul_f(v125.part[1], in[1]);
        const tb_lanes v202 = tb_lanes_add_f(v200, v201);
        const tb_lanes v203 = tb_lanes_mul_f(v125.part[2], in[2]);
        const tb_lanes v204 = tb_lanes_add_f(v202, v203);
        const tb_lanes v205 = tb_lanes_mul_f(v125.part[3], tb_lanes_bits(0x3f800000u));
        const tb_lanes v206 = tb_lanes_add_f(v204, v205);
        const tb_lanes v207 = tb_lanes_mul_f(v131.part[0], in[0]);
        const tb_lanes v208 = tb_lanes_mul_f(v131.part[1], in[1]);
        const tb_lanes v209 = tb_lanes_add_f(v207, v208);
        const tb_lanes v210 = tb_lanes_mul_f(v131.part[2], in[2]);
        const tb_lanes v211 = tb_lanes_add_f(v209, v210);
        const tb_lanes v212 = tb_lanes_mul_f(v131.part[3], tb_lanes_bits(0x3f800000u));
        const tb_lanes v213 = tb_lanes_add_f(v211, v212);
        const tb_lanes v214 = tb_lanes_mul_f(v154, v199);
        const tb_lanes v215 = tb_lanes_mul_f(v155, v206);
        const tb_lanes v216 = tb_lanes_add_f(v214, v215);
        const tb_lanes v217 = tb_lanes_mul_f(v156, v213);
        const tb_lanes v218 = tb_lanes_add_f(v216, v217);
        const tb_lanes v220 = tb_lanes_add_f(v218, v219);
        const tb_lanes v221 = tb_lanes_mul_f(v158, v199);
        const tb_lanes v222 = tb_lanes_mul_f(v159, v206);
        const tb_lanes v223 = tb_lanes_add_f(v221, v222);
        const tb_lanes v224 = tb_lanes_mul_f(v160, v213);
        const tb_lanes v225 = tb_lanes_add_f(v223, v224);
        const tb_lanes v227 = tb_lanes_add_f(v225, v226);
        const tb_lanes v228 = tb_lanes_mul_f(v162, v199);
        const tb_lanes v229 = tb_lanes_mul_f(v163, v206);
        const tb_lanes v230 = tb_lanes_add_f(v228, v229);
        const tb_lanes v231 = tb_lanes_mul_f(v164, v213);
        const tb_lanes v232 = tb_lanes_add_f(v230, v231);
        const tb_lanes v234 = tb_lanes_add_f(v232, v233);
        const tb_lanes v235 = tb_lanes_mul_f(v166, v199);
        const tb_lanes v236 = tb_lanes_mul_f(v167, v206);
        const tb_lanes v237 = tb_lanes_add_f(v235, v236);
        const tb_lanes v238 = tb_lanes_mul_f(v168, v213);
        const tb_lanes v239 = tb_lanes_add_f(v237, v238);
        const tb_lanes v241 = tb_lanes_add_f(v239, v240);
        const tb_lanes v246 = tb_lanes_mul_f(in[3], v242);
        const tb_lanes v247 = tb_lanes_mul_f(in[4], v243);
        const tb_lanes v252 = tb_lanes_add_f(v246, v250);
        const tb_lanes v253 = tb_lanes_add_f(v247, v251);
        out[0] = v220;
        out[1] = v227;
        out[2] = v234;
        out[3] = v241;
        out[4] = v252;
        out[5] = v253;
        in += 6;
        out += 6;
    }
}
const tb_soft_shader TB_SOFT_NAME = {
    TB_SOFT_HASH, tb_soft_run, tb_soft_inputs, 3, tb_soft_outputs, 2,
    tb_soft_slots, 1, 6, 6, false, false};
/* coverage-on */
