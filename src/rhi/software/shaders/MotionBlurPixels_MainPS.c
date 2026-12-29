/* clang-format off */
/* MainPS of /Engine/Private/MotionBlurPixels.hlsl, written by badger-shaderc: do not edit (docs/shaders.md). */
/* coverage-off: which way a shader goes is its own tests' to cover */
#include "soft_shaders.h"

#define TB_SOFT_NAME tb_soft_shader_MotionBlurPixels_MainPS
#define TB_SOFT_HASH UINT64_C(0xfbb3bbabb9429055)

static const tb_soft_part tb_soft_inputs[] = {
    {"SV_Position", 4, false},
};
static const tb_soft_part tb_soft_outputs[] = {
    {"SV_Target", 4, false},
};
static const tb_soft_slot tb_soft_slots[] = {
    {false, 0, 112},
    {false, 0, 116},
};
static void tb_soft_run(const tb_soft_context *context, size_t count,
                        const tb_lanes *in, tb_lanes *out)
{
    (void)context;
    (void)in;
    (void)out;
    const tb_lanes v84 = tb_soft_constant(context, 0, 96);
    const tb_lanes v85 = tb_soft_constant(context, 0, 100);
    const tb_lanes v90 = tb_soft_constant(context, 0, 72);
    const tb_lanes v91 = tb_soft_constant(context, 0, 76);
    const tb_lanes v110 = tb_soft_constant(context, 0, 0);
    const tb_lanes v111 = tb_soft_constant(context, 0, 16);
    const tb_lanes v112 = tb_soft_constant(context, 0, 32);
    const tb_lanes v113 = tb_soft_constant(context, 0, 48);
    const tb_lanes v114 = tb_soft_constant(context, 0, 4);
    const tb_lanes v115 = tb_soft_constant(context, 0, 20);
    const tb_lanes v116 = tb_soft_constant(context, 0, 36);
    const tb_lanes v117 = tb_soft_constant(context, 0, 52);
    const tb_lanes v122 = tb_soft_constant(context, 0, 12);
    const tb_lanes v123 = tb_soft_constant(context, 0, 28);
    const tb_lanes v124 = tb_soft_constant(context, 0, 44);
    const tb_lanes v125 = tb_soft_constant(context, 0, 60);
    const tb_lanes v189 = tb_soft_constant(context, 0, 64);
    const tb_lanes v190 = tb_soft_constant(context, 0, 68);
    const tb_lanes v195 = tb_soft_constant(context, 0, 104);
    const tb_lanes v196 = tb_lanes_mul_f(tb_lanes_bits(0x3f000000u), v195);
    const tb_lanes v203 = tb_soft_constant(context, 0, 108);
    const tb_lanes v205 = tb_soft_constant(context, 0, 108);
    const tb_lanes v218 = tb_soft_constant(context, 0, 88);
    const tb_lanes v220 = tb_lanes_ne_f(v218, tb_lanes_bits(0x0u));
    const tb_lanes v221 = tb_soft_constant(context, 0, 80);
    const tb_lanes v226 = tb_soft_constant(context, 0, 84);
    const tb_lanes v233 = tb_soft_constant(context, 0, 80);
    const tb_lanes v239 = tb_soft_constant(context, 0, 84);
    for (size_t at = 0; at < count; at++)
    {
        tb_lanes x42 = tb_lanes_bits(0u);
        tb_lanes x43 = tb_lanes_bits(0u);
        tb_lanes x44 = tb_lanes_bits(0u);
        tb_lanes x45 = tb_lanes_bits(0u);
        tb_lanes x46 = tb_lanes_bits(0u);
        tb_lanes x47 = tb_lanes_bits(0u);
        tb_lanes x48 = tb_lanes_bits(0u);
        tb_lanes x49 = tb_lanes_bits(0u);
        tb_lanes x51 = tb_lanes_bits(0u);
        tb_lanes x52 = tb_lanes_bits(0u);
        tb_lanes x53 = tb_lanes_bits(0u);
        tb_lanes x54 = tb_lanes_bits(0u);
        tb_lanes x55 = tb_lanes_bits(0u);
        tb_lanes x56 = tb_lanes_bits(0u);
        const tb_lanes v26 = tb_lanes_f_to_i(in[0]);
        const tb_lanes v27 = tb_lanes_f_to_i(in[1]);
        const tb_lanes4 v28 = tb_soft_texel(&context->slots[0], v26, v27, tb_lanes_bits(0x0u));
        x56 = tb_lanes_bits(0u);
        const tb_lanes4 v72 = tb_soft_texel(&context->slots[1], v26, v27, tb_lanes_bits(0x0u));
        const tb_lanes v77 = tb_lanes_lt_f(v72.part[0], tb_lanes_bits(0x40400000u));
        const tb_lanes v78 = x54;
        const tb_lanes v79 = tb_lanes_select(v77, v72.part[0], v78);
        x54 = v79;
        const tb_lanes v80 = x55;
        const tb_lanes v81 = tb_lanes_select(v77, v72.part[1], v80);
        x55 = v81;
        x56 = tb_lanes_or(x56, v77);
        const tb_lanes v83 = tb_lanes_not(x56);
        if (tb_lanes_any(v83))
        {
            const tb_lanes v86 = tb_lanes_sub_f(in[0], v84);
            const tb_lanes v87 = tb_lanes_sub_f(in[1], v85);
            const tb_lanes v92 = tb_lanes_mul_f(v86, v90);
            const tb_lanes v93 = tb_lanes_mul_f(v87, v91);
            const tb_lanes v94 = x42;
            const tb_lanes v95 = tb_lanes_select(v83, v92, v94);
            x42 = v95;
            const tb_lanes v96 = x43;
            const tb_lanes v97 = tb_lanes_select(v83, v93, v96);
            x43 = v97;
            const tb_lanes v98 = tb_lanes_mul_f(v95, tb_lanes_bits(0x40000000u));
            const tb_lanes v99 = tb_lanes_sub_f(v98, tb_lanes_bits(0x3f800000u));
            const tb_lanes v100 = tb_lanes_mul_f(v97, tb_lanes_bits(0x40000000u));
            const tb_lanes v101 = tb_lanes_sub_f(tb_lanes_bits(0x3f800000u), v100);
            const tb_lanes v102 = x44;
            const tb_lanes v103 = tb_lanes_select(v83, v99, v102);
            x44 = v103;
            const tb_lanes v104 = x45;
            const tb_lanes v105 = tb_lanes_select(v83, v101, v104);
            x45 = v105;
            const tb_lanes v106 = x46;
            const tb_lanes v107 = tb_lanes_select(v83, v28.part[0], v106);
            x46 = v107;
            const tb_lanes v108 = x47;
            const tb_lanes v109 = tb_lanes_select(v83, tb_lanes_bits(0x3f800000u), v108);
            x47 = v109;
            const tb_lanes v126 = tb_lanes_mul_f(v110, v103);
            const tb_lanes v127 = tb_lanes_mul_f(v111, v105);
            const tb_lanes v128 = tb_lanes_add_f(v126, v127);
            const tb_lanes v129 = tb_lanes_mul_f(v112, v107);
            const tb_lanes v130 = tb_lanes_add_f(v128, v129);
            const tb_lanes v131 = tb_lanes_mul_f(v113, v109);
            const tb_lanes v132 = tb_lanes_add_f(v130, v131);
            const tb_lanes v133 = tb_lanes_mul_f(v114, v103);
            const tb_lanes v134 = tb_lanes_mul_f(v115, v105);
            const tb_lanes v135 = tb_lanes_add_f(v133, v134);
            const tb_lanes v136 = tb_lanes_mul_f(v116, v107);
            const tb_lanes v137 = tb_lanes_add_f(v135, v136);
            const tb_lanes v138 = tb_lanes_mul_f(v117, v109);
            const tb_lanes v139 = tb_lanes_add_f(v137, v138);
            const tb_lanes v147 = tb_lanes_mul_f(v122, v103);
            const tb_lanes v148 = tb_lanes_mul_f(v123, v105);
            const tb_lanes v149 = tb_lanes_add_f(v147, v148);
            const tb_lanes v150 = tb_lanes_mul_f(v124, v107);
            const tb_lanes v151 = tb_lanes_add_f(v149, v150);
            const tb_lanes v152 = tb_lanes_mul_f(v125, v109);
            const tb_lanes v153 = tb_lanes_add_f(v151, v152);
            const tb_lanes v154 = x48;
            const tb_lanes v155 = tb_lanes_select(v83, v132, v154);
            x48 = v155;
            const tb_lanes v156 = x49;
            const tb_lanes v157 = tb_lanes_select(v83, v139, v156);
            x49 = v157;
            const tb_lanes v160 = x51;
            const tb_lanes v161 = tb_lanes_select(v83, v153, v160);
            x51 = v161;
            const tb_lanes v162 = tb_lanes_le_f(v161, tb_lanes_bits(0x0u));
            const tb_lanes v163 = tb_lanes_and(v83, v162);
            const tb_lanes v164 = x54;
            const tb_lanes v165 = tb_lanes_select(v163, tb_lanes_bits(0x0u), v164);
            x54 = v165;
            const tb_lanes v166 = x55;
            const tb_lanes v167 = tb_lanes_select(v163, tb_lanes_bits(0x0u), v166);
            x55 = v167;
            x56 = tb_lanes_or(x56, v163);
            const tb_lanes v169 = tb_lanes_not(x56);
            const tb_lanes v170 = tb_lanes_and(v83, v169);
            if (tb_lanes_any(v170))
            {
                const tb_lanes v171 = tb_lanes_div_f(v155, v161);
                const tb_lanes v172 = tb_lanes_div_f(v157, v161);
                const tb_lanes v173 = x52;
                const tb_lanes v174 = tb_lanes_select(v170, v171, v173);
                x52 = v174;
                const tb_lanes v175 = x53;
                const tb_lanes v176 = tb_lanes_select(v170, v172, v175);
                x53 = v176;
                const tb_lanes v177 = tb_lanes_mul_f(v174, tb_lanes_bits(0x3f000000u));
                const tb_lanes v178 = tb_lanes_add_f(v177, tb_lanes_bits(0x3f000000u));
                const tb_lanes v179 = tb_lanes_mul_f(v176, tb_lanes_bits(0x3f000000u));
                const tb_lanes v180 = tb_lanes_sub_f(tb_lanes_bits(0x3f000000u), v179);
                const tb_lanes v181 = tb_lanes_sub_f(v178, v95);
                const tb_lanes v182 = tb_lanes_sub_f(v180, v97);
                const tb_lanes v183 = x54;
                const tb_lanes v184 = tb_lanes_select(v170, v181, v183);
                x54 = v184;
                const tb_lanes v185 = x55;
                const tb_lanes v186 = tb_lanes_select(v170, v182, v185);
                x55 = v186;
                x56 = tb_lanes_or(x56, v170);
            }
        }
        const tb_lanes v187 = x54;
        const tb_lanes v188 = x55;
        const tb_lanes v193 = tb_lanes_mul_f(v187, v189);
        const tb_lanes v194 = tb_lanes_mul_f(v188, v190);
        const tb_lanes v197 = tb_lanes_mul_f(v193, v196);
        const tb_lanes v198 = tb_lanes_mul_f(v194, v196);
        const tb_lanes v199 = tb_lanes_mul_f(v197, v197);
        const tb_lanes v200 = tb_lanes_mul_f(v198, v198);
        const tb_lanes v201 = tb_lanes_add_f(v199, v200);
        const tb_lanes v202 = tb_lanes_sqrt_f(v201);
        const tb_lanes v204 = tb_lanes_lt_f(v203, v202);
        const tb_lanes v206 = tb_lanes_div_f(v205, v202);
        const tb_lanes v207 = tb_lanes_mul_f(v197, v206);
        const tb_lanes v208 = tb_lanes_mul_f(v198, v206);
        const tb_lanes v209 = tb_lanes_select(v204, v207, v197);
        const tb_lanes v210 = tb_lanes_select(v204, v208, v198);
        const tb_lanes v229 = tb_lanes_add_f(v28.part[0], v226);
        const tb_lanes v230 = tb_lanes_max_f(v229, tb_lanes_bits(0x33d6bf95u));
        const tb_lanes v231 = tb_lanes_div_f(v221, v230);
        const tb_lanes v232 = tb_lanes_min_f(v231, tb_lanes_bits(0x476a6000u));
        const tb_lanes v237 = tb_lanes_mul_f(v233, v28.part[0]);
        const tb_lanes v242 = tb_lanes_add_f(v237, v239);
        const tb_lanes v243 = tb_lanes_select(v220, v232, v242);
        out[0] = v209;
        out[1] = v210;
        out[2] = v243;
        out[3] = tb_lanes_bits(0x0u);
        in += 4;
        out += 4;
    }
}
const tb_soft_shader TB_SOFT_NAME = {
    TB_SOFT_HASH, tb_soft_run, tb_soft_inputs, 1, tb_soft_outputs, 1,
    tb_soft_slots, 2, 4, 4, true, false};
/* coverage-on */
