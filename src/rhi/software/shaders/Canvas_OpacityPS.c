/* clang-format off */
/* OpacityPS of /Engine/Private/Canvas.hlsl, written by badger-shaderc: do not edit (docs/shaders.md). */
/* coverage-off: which way a shader goes is its own tests' to cover */
#include "soft_shaders.h"

#define TB_SOFT_NAME tb_soft_shader_Canvas_OpacityPS
#define TB_SOFT_HASH UINT64_C(0xb18c464796803bd8)

static const tb_soft_part tb_soft_inputs[] = {
    {"SV_Position", 4, false},
    {"TEXCOORD0", 2, false},
    {"TEXCOORD1", 2, false},
    {"COLOR0", 4, false},
    {"TEXCOORD2", 4, true},
    {"TEXCOORD3", 4, true},
    {"TEXCOORD4", 1, true},
};
static const tb_soft_part tb_soft_outputs[] = {
    {"SV_Target", 4, false},
};
static const tb_soft_slot tb_soft_slots[] = {
    {false, 0, 16},
    {true, 0, 20},
};
static void tb_soft_run(const tb_soft_context *context, size_t count,
                        const tb_lanes *in, tb_lanes *out)
{
    (void)context;
    (void)in;
    (void)out;
    for (size_t at = 0; at < count; at++)
    {
        tb_lanes x78 = tb_lanes_bits(0u);
        tb_lanes x79 = tb_lanes_bits(0u);
        tb_lanes x80 = tb_lanes_bits(0u);
        tb_lanes x81 = tb_lanes_bits(0u);
        tb_lanes x82 = tb_lanes_bits(0u);
        tb_lanes x139 = tb_lanes_bits(0u);
        tb_lanes x140 = tb_lanes_bits(0u);
        tb_lanes x141 = tb_lanes_bits(0u);
        tb_lanes x142 = tb_lanes_bits(0u);
        tb_lanes x143 = tb_lanes_bits(0u);
        tb_lanes x144 = tb_lanes_bits(0u);
        tb_lanes x145 = tb_lanes_bits(0u);
        tb_lanes x146 = tb_lanes_bits(0u);
        const tb_lanes4 v106 = tb_soft_sample(&context->slots[0], &context->slots[1], in[6], in[7], tb_lanes_bits(0x0u));
        const tb_lanes v111 = tb_lanes_and(in[20], tb_lanes_bits(0x2u));
        const tb_lanes v112 = tb_lanes_ne_i(v111, tb_lanes_bits(0x0u));
        const tb_lanes v116 = tb_lanes_mul_f(in[11], v106.part[0]);
        const tb_lanes v120 = tb_lanes_mul_f(v106.part[3], in[11]);
        const tb_lanes v124 = tb_lanes_select(v112, v116, v120);
        x78 = tb_lanes_bits(0x3f800000u);
        const tb_lanes v125 = tb_lanes_and(in[20], tb_lanes_bits(0x1u));
        const tb_lanes v126 = tb_lanes_ne_i(v125, tb_lanes_bits(0x0u));
        if (tb_lanes_any(v126))
        {
            const tb_lanes v127 = tb_lanes_mul_f(in[16], tb_lanes_bits(0x3f000000u));
            const tb_lanes v128 = tb_lanes_mul_f(in[17], tb_lanes_bits(0x3f000000u));
            const tb_lanes v129 = x79;
            const tb_lanes v130 = tb_lanes_select(v126, v127, v129);
            x79 = v130;
            const tb_lanes v131 = x80;
            const tb_lanes v132 = tb_lanes_select(v126, v128, v131);
            x80 = v132;
            const tb_lanes v133 = tb_lanes_min_f(v130, v132);
            const tb_lanes v134 = tb_lanes_min_f(in[18], v133);
            const tb_lanes v135 = x81;
            const tb_lanes v136 = tb_lanes_select(v126, v134, v135);
            x81 = v136;
            const tb_lanes v137 = tb_lanes_sub_f(in[4], v130);
            const tb_lanes v138 = tb_lanes_sub_f(in[5], v132);
            const tb_lanes v149 = x139;
            const tb_lanes v150 = tb_lanes_select(v126, v137, v149);
            x139 = v150;
            const tb_lanes v151 = x140;
            const tb_lanes v152 = tb_lanes_select(v126, v138, v151);
            x140 = v152;
            const tb_lanes v153 = x141;
            const tb_lanes v154 = tb_lanes_select(v126, v130, v153);
            x141 = v154;
            const tb_lanes v155 = x142;
            const tb_lanes v156 = tb_lanes_select(v126, v132, v155);
            x142 = v156;
            const tb_lanes v157 = x143;
            const tb_lanes v158 = tb_lanes_select(v126, v136, v157);
            x143 = v158;
            const tb_lanes v159 = tb_lanes_abs_f(v150);
            const tb_lanes v160 = tb_lanes_abs_f(v152);
            const tb_lanes v161 = tb_lanes_sub_f(v159, v154);
            const tb_lanes v162 = tb_lanes_sub_f(v160, v156);
            const tb_lanes v163 = tb_lanes_add_f(v161, v158);
            const tb_lanes v164 = tb_lanes_add_f(v162, v158);
            const tb_lanes v165 = x144;
            const tb_lanes v166 = tb_lanes_select(v126, v163, v165);
            x144 = v166;
            const tb_lanes v167 = x145;
            const tb_lanes v168 = tb_lanes_select(v126, v164, v167);
            x145 = v168;
            const tb_lanes v169 = tb_lanes_max_f(v166, tb_lanes_bits(0x0u));
            const tb_lanes v170 = tb_lanes_max_f(v168, tb_lanes_bits(0x0u));
            const tb_lanes v171 = tb_lanes_mul_f(v169, v169);
            const tb_lanes v172 = tb_lanes_mul_f(v170, v170);
            const tb_lanes v173 = tb_lanes_add_f(v171, v172);
            const tb_lanes v174 = tb_lanes_sqrt_f(v173);
            const tb_lanes v175 = tb_lanes_max_f(v166, v168);
            const tb_lanes v176 = tb_lanes_min_f(v175, tb_lanes_bits(0x0u));
            const tb_lanes v177 = tb_lanes_add_f(v174, v176);
            const tb_lanes v178 = tb_lanes_sub_f(v177, v158);
            const tb_lanes v179 = x146;
            const tb_lanes v180 = tb_lanes_select(v126, v178, v179);
            x146 = v180;
            const tb_lanes v181 = x82;
            const tb_lanes v182 = tb_lanes_select(v126, v180, v181);
            x82 = v182;
            const tb_lanes v183 = tb_lanes_lt_f(tb_lanes_bits(0x0u), in[19]);
            const tb_lanes v184 = tb_lanes_and(v126, v183);
            const tb_lanes v185 = tb_lanes_mul_f(in[19], tb_lanes_bits(0x3f000000u));
            const tb_lanes v186 = tb_lanes_add_f(v182, v185);
            const tb_lanes v187 = tb_lanes_abs_f(v186);
            const tb_lanes v188 = tb_lanes_mul_f(in[19], tb_lanes_bits(0x3f000000u));
            const tb_lanes v189 = tb_lanes_sub_f(v187, v188);
            const tb_lanes v190 = tb_lanes_select(v184, v189, v182);
            x82 = v190;
            const tb_lanes v192 = x82;
            const tb_lanes v193 = tb_lanes_sub_f(tb_lanes_bits(0x3f000000u), v192);
            const tb_lanes v196 = tb_lanes_max_f(v193, tb_lanes_bits(0x0u));
            const tb_lanes v197 = tb_lanes_min_f(v196, tb_lanes_bits(0x3f800000u));
            const tb_lanes v198 = tb_lanes_select(v126, v197, tb_lanes_bits(0x3f800000u));
            x78 = v198;
        }
        const tb_lanes v200 = tb_lanes_le_f(in[12], in[0]);
        const tb_lanes v201 = tb_lanes_le_f(in[13], in[1]);
        const tb_lanes v202 = tb_lanes_and(v200, v201);
        const tb_lanes v203 = tb_lanes_lt_f(in[0], in[14]);
        const tb_lanes v204 = tb_lanes_lt_f(in[1], in[15]);
        const tb_lanes v205 = tb_lanes_and(v203, v204);
        const tb_lanes v206 = tb_lanes_and(v202, v205);
        const tb_lanes v207 = x78;
        const tb_lanes v208 = tb_lanes_select(v206, v207, tb_lanes_bits(0x0u));
        const tb_lanes v212 = tb_lanes_mul_f(v124, v208);
        out[0] = v212;
        out[1] = v212;
        out[2] = v212;
        out[3] = v212;
        in += 21;
        out += 4;
    }
}
const tb_soft_shader TB_SOFT_NAME = {
    TB_SOFT_HASH, tb_soft_run, tb_soft_inputs, 7, tb_soft_outputs, 1,
    tb_soft_slots, 2, 21, 4, true, false};
/* coverage-on */
