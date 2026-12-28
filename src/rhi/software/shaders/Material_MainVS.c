/* clang-format off */
/* MainVS of /Engine/Private/Material.hlsl, written by badger-shaderc: do not edit (docs/shaders.md). */
/* coverage-off: which way a shader goes is its own tests' to cover */
#include "soft_shaders.h"

#define TB_SOFT_NAME tb_soft_shader_Material_MainVS
#define TB_SOFT_HASH UINT64_C(0xfe86ebd4419f6bbc)

static const tb_soft_part tb_soft_inputs[] = {
    {"POSITION", 3, false},
    {"NORMAL", 3, false},
    {"TEXCOORD0", 2, false},
    {"PREVIOUS", 3, false},
};
static const tb_soft_part tb_soft_outputs[] = {
    {"SV_Position", 4, false},
    {"TEXCOORD1", 3, false},
    {"NORMAL", 3, false},
    {"TEXCOORD0", 2, false},
    {"TEXCOORD2", 3, false},
    {"TEXCOORD3", 3, false},
    {"TEXCOORD4", 2, false},
};
static void tb_soft_run(const tb_soft_context *context, size_t count,
                        const tb_lanes *in, tb_lanes *out)
{
    (void)context;
    (void)in;
    (void)out;
    const tb_lanes v88 = tb_soft_constant(context, 1, 0);
    const tb_lanes v89 = tb_soft_constant(context, 1, 16);
    const tb_lanes v90 = tb_soft_constant(context, 1, 32);
    const tb_lanes v91 = tb_soft_constant(context, 1, 48);
    const tb_lanes v92 = tb_soft_constant(context, 1, 4);
    const tb_lanes v93 = tb_soft_constant(context, 1, 20);
    const tb_lanes v94 = tb_soft_constant(context, 1, 36);
    const tb_lanes v95 = tb_soft_constant(context, 1, 52);
    const tb_lanes v96 = tb_soft_constant(context, 1, 8);
    const tb_lanes v97 = tb_soft_constant(context, 1, 24);
    const tb_lanes v98 = tb_soft_constant(context, 1, 40);
    const tb_lanes v99 = tb_soft_constant(context, 1, 56);
    const tb_lanes v100 = tb_soft_constant(context, 1, 12);
    const tb_lanes v101 = tb_soft_constant(context, 1, 28);
    const tb_lanes v102 = tb_soft_constant(context, 1, 44);
    const tb_lanes v103 = tb_soft_constant(context, 1, 60);
    const tb_lanes v109 = tb_lanes_mul_f(v91, tb_lanes_bits(0x3f800000u));
    const tb_lanes v116 = tb_lanes_mul_f(v95, tb_lanes_bits(0x3f800000u));
    const tb_lanes v123 = tb_lanes_mul_f(v99, tb_lanes_bits(0x3f800000u));
    const tb_lanes v130 = tb_lanes_mul_f(v103, tb_lanes_bits(0x3f800000u));
    const tb_lanes v132 = tb_soft_constant(context, 1, 64);
    const tb_lanes v133 = tb_soft_constant(context, 1, 80);
    const tb_lanes v134 = tb_soft_constant(context, 1, 96);
    const tb_lanes v135 = tb_soft_constant(context, 1, 112);
    const tb_lanes v136 = tb_soft_constant(context, 1, 68);
    const tb_lanes v137 = tb_soft_constant(context, 1, 84);
    const tb_lanes v138 = tb_soft_constant(context, 1, 100);
    const tb_lanes v139 = tb_soft_constant(context, 1, 116);
    const tb_lanes v140 = tb_soft_constant(context, 1, 72);
    const tb_lanes v141 = tb_soft_constant(context, 1, 88);
    const tb_lanes v142 = tb_soft_constant(context, 1, 104);
    const tb_lanes v143 = tb_soft_constant(context, 1, 120);
    const tb_lanes v153 = tb_lanes_mul_f(v135, tb_lanes_bits(0x3f800000u));
    const tb_lanes v160 = tb_lanes_mul_f(v139, tb_lanes_bits(0x3f800000u));
    const tb_lanes v167 = tb_lanes_mul_f(v143, tb_lanes_bits(0x3f800000u));
    const tb_lanes v176 = tb_soft_constant(context, 1, 64);
    const tb_lanes v177 = tb_soft_constant(context, 1, 80);
    const tb_lanes v178 = tb_soft_constant(context, 1, 96);
    const tb_lanes v180 = tb_soft_constant(context, 1, 68);
    const tb_lanes v181 = tb_soft_constant(context, 1, 84);
    const tb_lanes v182 = tb_soft_constant(context, 1, 100);
    const tb_lanes v184 = tb_soft_constant(context, 1, 72);
    const tb_lanes v185 = tb_soft_constant(context, 1, 88);
    const tb_lanes v186 = tb_soft_constant(context, 1, 104);
    const tb_lanes v188 = tb_lanes_mul_f(v182, v185);
    const tb_lanes v189 = tb_lanes_mul_f(v181, v186);
    const tb_lanes v190 = tb_lanes_sub_f(v189, v188);
    const tb_lanes v191 = tb_lanes_mul_f(v180, v186);
    const tb_lanes v192 = tb_lanes_mul_f(v182, v184);
    const tb_lanes v193 = tb_lanes_sub_f(v192, v191);
    const tb_lanes v194 = tb_lanes_mul_f(v181, v184);
    const tb_lanes v195 = tb_lanes_mul_f(v180, v185);
    const tb_lanes v196 = tb_lanes_sub_f(v195, v194);
    const tb_lanes v202 = tb_lanes_mul_f(v186, v177);
    const tb_lanes v203 = tb_lanes_mul_f(v185, v178);
    const tb_lanes v204 = tb_lanes_sub_f(v203, v202);
    const tb_lanes v205 = tb_lanes_mul_f(v184, v178);
    const tb_lanes v206 = tb_lanes_mul_f(v186, v176);
    const tb_lanes v207 = tb_lanes_sub_f(v206, v205);
    const tb_lanes v208 = tb_lanes_mul_f(v185, v176);
    const tb_lanes v209 = tb_lanes_mul_f(v184, v177);
    const tb_lanes v210 = tb_lanes_sub_f(v209, v208);
    const tb_lanes v216 = tb_lanes_mul_f(v178, v181);
    const tb_lanes v217 = tb_lanes_mul_f(v177, v182);
    const tb_lanes v218 = tb_lanes_sub_f(v217, v216);
    const tb_lanes v219 = tb_lanes_mul_f(v176, v182);
    const tb_lanes v220 = tb_lanes_mul_f(v178, v180);
    const tb_lanes v221 = tb_lanes_sub_f(v220, v219);
    const tb_lanes v222 = tb_lanes_mul_f(v177, v180);
    const tb_lanes v223 = tb_lanes_mul_f(v176, v181);
    const tb_lanes v224 = tb_lanes_sub_f(v223, v222);
    const tb_lanes v232 = tb_soft_constant(context, 1, 232);
    const tb_lanes v234 = tb_lanes_and(v232, tb_lanes_bits(0x2u));
    const tb_lanes v235 = tb_lanes_ne_i(v234, tb_lanes_bits(0x0u));
    const tb_lanes v242 = tb_soft_constant(context, 1, 160);
    const tb_lanes v243 = tb_soft_constant(context, 1, 164);
    const tb_lanes v250 = tb_soft_constant(context, 1, 168);
    const tb_lanes v251 = tb_soft_constant(context, 1, 172);
    const tb_lanes v254 = tb_soft_constant(context, 1, 336);
    const tb_lanes v255 = tb_soft_constant(context, 1, 340);
    const tb_lanes v262 = tb_soft_constant(context, 1, 344);
    const tb_lanes v263 = tb_soft_constant(context, 1, 348);
    const tb_lanes v266 = tb_soft_constant(context, 1, 240);
    const tb_lanes v267 = tb_soft_constant(context, 1, 256);
    const tb_lanes v268 = tb_soft_constant(context, 1, 272);
    const tb_lanes v269 = tb_soft_constant(context, 1, 288);
    const tb_lanes v270 = tb_soft_constant(context, 1, 244);
    const tb_lanes v271 = tb_soft_constant(context, 1, 260);
    const tb_lanes v272 = tb_soft_constant(context, 1, 276);
    const tb_lanes v273 = tb_soft_constant(context, 1, 292);
    const tb_lanes v278 = tb_soft_constant(context, 1, 252);
    const tb_lanes v279 = tb_soft_constant(context, 1, 268);
    const tb_lanes v280 = tb_soft_constant(context, 1, 284);
    const tb_lanes v281 = tb_soft_constant(context, 1, 300);
    const tb_lanes v287 = tb_lanes_mul_f(v269, tb_lanes_bits(0x3f800000u));
    const tb_lanes v294 = tb_lanes_mul_f(v273, tb_lanes_bits(0x3f800000u));
    const tb_lanes v308 = tb_lanes_mul_f(v281, tb_lanes_bits(0x3f800000u));
    const tb_lanes v311 = tb_soft_constant(context, 1, 212);
    const tb_lanes v312 = tb_soft_constant(context, 1, 216);
    for (size_t at = 0; at < count; at++)
    {
        const tb_lanes v104 = tb_lanes_mul_f(v88, in[0]);
        const tb_lanes v105 = tb_lanes_mul_f(v89, in[1]);
        const tb_lanes v106 = tb_lanes_add_f(v104, v105);
        const tb_lanes v107 = tb_lanes_mul_f(v90, in[2]);
        const tb_lanes v108 = tb_lanes_add_f(v106, v107);
        const tb_lanes v110 = tb_lanes_add_f(v108, v109);
        const tb_lanes v111 = tb_lanes_mul_f(v92, in[0]);
        const tb_lanes v112 = tb_lanes_mul_f(v93, in[1]);
        const tb_lanes v113 = tb_lanes_add_f(v111, v112);
        const tb_lanes v114 = tb_lanes_mul_f(v94, in[2]);
        const tb_lanes v115 = tb_lanes_add_f(v113, v114);
        const tb_lanes v117 = tb_lanes_add_f(v115, v116);
        const tb_lanes v118 = tb_lanes_mul_f(v96, in[0]);
        const tb_lanes v119 = tb_lanes_mul_f(v97, in[1]);
        const tb_lanes v120 = tb_lanes_add_f(v118, v119);
        const tb_lanes v121 = tb_lanes_mul_f(v98, in[2]);
        const tb_lanes v122 = tb_lanes_add_f(v120, v121);
        const tb_lanes v124 = tb_lanes_add_f(v122, v123);
        const tb_lanes v125 = tb_lanes_mul_f(v100, in[0]);
        const tb_lanes v126 = tb_lanes_mul_f(v101, in[1]);
        const tb_lanes v127 = tb_lanes_add_f(v125, v126);
        const tb_lanes v128 = tb_lanes_mul_f(v102, in[2]);
        const tb_lanes v129 = tb_lanes_add_f(v127, v128);
        const tb_lanes v131 = tb_lanes_add_f(v129, v130);
        const tb_lanes v148 = tb_lanes_mul_f(v132, in[0]);
        const tb_lanes v149 = tb_lanes_mul_f(v133, in[1]);
        const tb_lanes v150 = tb_lanes_add_f(v148, v149);
        const tb_lanes v151 = tb_lanes_mul_f(v134, in[2]);
        const tb_lanes v152 = tb_lanes_add_f(v150, v151);
        const tb_lanes v154 = tb_lanes_add_f(v152, v153);
        const tb_lanes v155 = tb_lanes_mul_f(v136, in[0]);
        const tb_lanes v156 = tb_lanes_mul_f(v137, in[1]);
        const tb_lanes v157 = tb_lanes_add_f(v155, v156);
        const tb_lanes v158 = tb_lanes_mul_f(v138, in[2]);
        const tb_lanes v159 = tb_lanes_add_f(v157, v158);
        const tb_lanes v161 = tb_lanes_add_f(v159, v160);
        const tb_lanes v162 = tb_lanes_mul_f(v140, in[0]);
        const tb_lanes v163 = tb_lanes_mul_f(v141, in[1]);
        const tb_lanes v164 = tb_lanes_add_f(v162, v163);
        const tb_lanes v165 = tb_lanes_mul_f(v142, in[2]);
        const tb_lanes v166 = tb_lanes_add_f(v164, v165);
        const tb_lanes v168 = tb_lanes_add_f(v166, v167);
        const tb_lanes v197 = tb_lanes_mul_f(v190, in[3]);
        const tb_lanes v198 = tb_lanes_mul_f(v193, in[4]);
        const tb_lanes v199 = tb_lanes_add_f(v197, v198);
        const tb_lanes v200 = tb_lanes_mul_f(v196, in[5]);
        const tb_lanes v201 = tb_lanes_add_f(v199, v200);
        const tb_lanes v211 = tb_lanes_mul_f(v204, in[3]);
        const tb_lanes v212 = tb_lanes_mul_f(v207, in[4]);
        const tb_lanes v213 = tb_lanes_add_f(v211, v212);
        const tb_lanes v214 = tb_lanes_mul_f(v210, in[5]);
        const tb_lanes v215 = tb_lanes_add_f(v213, v214);
        const tb_lanes v225 = tb_lanes_mul_f(v218, in[3]);
        const tb_lanes v226 = tb_lanes_mul_f(v221, in[4]);
        const tb_lanes v227 = tb_lanes_add_f(v225, v226);
        const tb_lanes v228 = tb_lanes_mul_f(v224, in[5]);
        const tb_lanes v229 = tb_lanes_add_f(v227, v228);
        const tb_lanes v236 = tb_lanes_neg_f(v201);
        const tb_lanes v237 = tb_lanes_neg_f(v215);
        const tb_lanes v238 = tb_lanes_neg_f(v229);
        const tb_lanes v239 = tb_lanes_select(v235, v236, v201);
        const tb_lanes v240 = tb_lanes_select(v235, v237, v215);
        const tb_lanes v241 = tb_lanes_select(v235, v238, v229);
        const tb_lanes v246 = tb_lanes_mul_f(in[6], v242);
        const tb_lanes v247 = tb_lanes_mul_f(in[7], v243);
        const tb_lanes v252 = tb_lanes_add_f(v246, v250);
        const tb_lanes v253 = tb_lanes_add_f(v247, v251);
        const tb_lanes v258 = tb_lanes_mul_f(in[6], v254);
        const tb_lanes v259 = tb_lanes_mul_f(in[7], v255);
        const tb_lanes v264 = tb_lanes_add_f(v258, v262);
        const tb_lanes v265 = tb_lanes_add_f(v259, v263);
        const tb_lanes v282 = tb_lanes_mul_f(v266, in[8]);
        const tb_lanes v283 = tb_lanes_mul_f(v267, in[9]);
        const tb_lanes v284 = tb_lanes_add_f(v282, v283);
        const tb_lanes v285 = tb_lanes_mul_f(v268, in[10]);
        const tb_lanes v286 = tb_lanes_add_f(v284, v285);
        const tb_lanes v288 = tb_lanes_add_f(v286, v287);
        const tb_lanes v289 = tb_lanes_mul_f(v270, in[8]);
        const tb_lanes v290 = tb_lanes_mul_f(v271, in[9]);
        const tb_lanes v291 = tb_lanes_add_f(v289, v290);
        const tb_lanes v292 = tb_lanes_mul_f(v272, in[10]);
        const tb_lanes v293 = tb_lanes_add_f(v291, v292);
        const tb_lanes v295 = tb_lanes_add_f(v293, v294);
        const tb_lanes v303 = tb_lanes_mul_f(v278, in[8]);
        const tb_lanes v304 = tb_lanes_mul_f(v279, in[9]);
        const tb_lanes v305 = tb_lanes_add_f(v303, v304);
        const tb_lanes v306 = tb_lanes_mul_f(v280, in[10]);
        const tb_lanes v307 = tb_lanes_add_f(v305, v306);
        const tb_lanes v309 = tb_lanes_add_f(v307, v308);
        const tb_lanes v314 = tb_lanes_mul_f(v311, v131);
        const tb_lanes v315 = tb_lanes_mul_f(v312, v131);
        const tb_lanes v316 = tb_lanes_sub_f(v110, v314);
        const tb_lanes v317 = tb_lanes_sub_f(v117, v315);
        out[0] = v110;
        out[1] = v117;
        out[2] = v124;
        out[3] = v131;
        out[4] = v154;
        out[5] = v161;
        out[6] = v168;
        out[7] = v239;
        out[8] = v240;
        out[9] = v241;
        out[10] = v252;
        out[11] = v253;
        out[12] = v316;
        out[13] = v317;
        out[14] = v131;
        out[15] = v288;
        out[16] = v295;
        out[17] = v309;
        out[18] = v264;
        out[19] = v265;
        in += 11;
        out += 20;
    }
}
const tb_soft_shader TB_SOFT_NAME = {
    TB_SOFT_HASH, tb_soft_run, tb_soft_inputs, 4, tb_soft_outputs, 7,
    NULL, 0, 11, 20, false, false};
/* coverage-on */
