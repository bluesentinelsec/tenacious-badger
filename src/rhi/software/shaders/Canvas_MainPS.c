/* clang-format off */
/* MainPS of /Engine/Private/Canvas.hlsl, written by badger-shaderc: do not edit (docs/shaders.md). */
/* coverage-off: which way a shader goes is its own tests' to cover */
#include "soft_shaders.h"

#define TB_SOFT_NAME tb_soft_shader_Canvas_MainPS
#define TB_SOFT_HASH UINT64_C(0x57d73ec468502f95)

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
        tb_lanes x53 = tb_lanes_bits(0u);
        tb_lanes x54 = tb_lanes_bits(0u);
        tb_lanes x55 = tb_lanes_bits(0u);
        tb_lanes x56 = tb_lanes_bits(0u);
        tb_lanes x57 = tb_lanes_bits(0u);
        tb_lanes x114 = tb_lanes_bits(0u);
        tb_lanes x115 = tb_lanes_bits(0u);
        tb_lanes x116 = tb_lanes_bits(0u);
        tb_lanes x117 = tb_lanes_bits(0u);
        tb_lanes x118 = tb_lanes_bits(0u);
        tb_lanes x119 = tb_lanes_bits(0u);
        tb_lanes x120 = tb_lanes_bits(0u);
        tb_lanes x121 = tb_lanes_bits(0u);
        const tb_lanes4 v81 = tb_soft_sample(&context->slots[0], &context->slots[1], in[6], in[7], tb_lanes_bits(0x0u));
        const tb_lanes v86 = tb_lanes_and(in[20], tb_lanes_bits(0x2u));
        const tb_lanes v87 = tb_lanes_ne_i(v86, tb_lanes_bits(0x0u));
        const tb_lanes v88 = tb_lanes_mul_f(in[8], v81.part[0]);
        const tb_lanes v89 = tb_lanes_mul_f(in[9], v81.part[0]);
        const tb_lanes v90 = tb_lanes_mul_f(in[10], v81.part[0]);
        const tb_lanes v91 = tb_lanes_mul_f(in[11], v81.part[0]);
        const tb_lanes v92 = tb_lanes_mul_f(v81.part[0], in[8]);
        const tb_lanes v93 = tb_lanes_mul_f(v81.part[1], in[9]);
        const tb_lanes v94 = tb_lanes_mul_f(v81.part[2], in[10]);
        const tb_lanes v95 = tb_lanes_mul_f(v81.part[3], in[11]);
        const tb_lanes v96 = tb_lanes_select(v87, v88, v92);
        const tb_lanes v97 = tb_lanes_select(v87, v89, v93);
        const tb_lanes v98 = tb_lanes_select(v87, v90, v94);
        const tb_lanes v99 = tb_lanes_select(v87, v91, v95);
        x53 = tb_lanes_bits(0x3f800000u);
        const tb_lanes v100 = tb_lanes_and(in[20], tb_lanes_bits(0x1u));
        const tb_lanes v101 = tb_lanes_ne_i(v100, tb_lanes_bits(0x0u));
        if (tb_lanes_any(v101))
        {
            const tb_lanes v102 = tb_lanes_mul_f(in[16], tb_lanes_bits(0x3f000000u));
            const tb_lanes v103 = tb_lanes_mul_f(in[17], tb_lanes_bits(0x3f000000u));
            const tb_lanes v104 = x54;
            const tb_lanes v105 = tb_lanes_select(v101, v102, v104);
            x54 = v105;
            const tb_lanes v106 = x55;
            const tb_lanes v107 = tb_lanes_select(v101, v103, v106);
            x55 = v107;
            const tb_lanes v108 = tb_lanes_min_f(v105, v107);
            const tb_lanes v109 = tb_lanes_min_f(in[18], v108);
            const tb_lanes v110 = x56;
            const tb_lanes v111 = tb_lanes_select(v101, v109, v110);
            x56 = v111;
            const tb_lanes v112 = tb_lanes_sub_f(in[4], v105);
            const tb_lanes v113 = tb_lanes_sub_f(in[5], v107);
            const tb_lanes v124 = x114;
            const tb_lanes v125 = tb_lanes_select(v101, v112, v124);
            x114 = v125;
            const tb_lanes v126 = x115;
            const tb_lanes v127 = tb_lanes_select(v101, v113, v126);
            x115 = v127;
            const tb_lanes v128 = x116;
            const tb_lanes v129 = tb_lanes_select(v101, v105, v128);
            x116 = v129;
            const tb_lanes v130 = x117;
            const tb_lanes v131 = tb_lanes_select(v101, v107, v130);
            x117 = v131;
            const tb_lanes v132 = x118;
            const tb_lanes v133 = tb_lanes_select(v101, v111, v132);
            x118 = v133;
            const tb_lanes v134 = tb_lanes_abs_f(v125);
            const tb_lanes v135 = tb_lanes_abs_f(v127);
            const tb_lanes v136 = tb_lanes_sub_f(v134, v129);
            const tb_lanes v137 = tb_lanes_sub_f(v135, v131);
            const tb_lanes v138 = tb_lanes_add_f(v136, v133);
            const tb_lanes v139 = tb_lanes_add_f(v137, v133);
            const tb_lanes v140 = x119;
            const tb_lanes v141 = tb_lanes_select(v101, v138, v140);
            x119 = v141;
            const tb_lanes v142 = x120;
            const tb_lanes v143 = tb_lanes_select(v101, v139, v142);
            x120 = v143;
            const tb_lanes v144 = tb_lanes_max_f(v141, tb_lanes_bits(0x0u));
            const tb_lanes v145 = tb_lanes_max_f(v143, tb_lanes_bits(0x0u));
            const tb_lanes v146 = tb_lanes_mul_f(v144, v144);
            const tb_lanes v147 = tb_lanes_mul_f(v145, v145);
            const tb_lanes v148 = tb_lanes_add_f(v146, v147);
            const tb_lanes v149 = tb_lanes_sqrt_f(v148);
            const tb_lanes v150 = tb_lanes_max_f(v141, v143);
            const tb_lanes v151 = tb_lanes_min_f(v150, tb_lanes_bits(0x0u));
            const tb_lanes v152 = tb_lanes_add_f(v149, v151);
            const tb_lanes v153 = tb_lanes_sub_f(v152, v133);
            const tb_lanes v154 = x121;
            const tb_lanes v155 = tb_lanes_select(v101, v153, v154);
            x121 = v155;
            const tb_lanes v156 = x57;
            const tb_lanes v157 = tb_lanes_select(v101, v155, v156);
            x57 = v157;
            const tb_lanes v158 = tb_lanes_lt_f(tb_lanes_bits(0x0u), in[19]);
            const tb_lanes v159 = tb_lanes_and(v101, v158);
            const tb_lanes v160 = tb_lanes_mul_f(in[19], tb_lanes_bits(0x3f000000u));
            const tb_lanes v161 = tb_lanes_add_f(v157, v160);
            const tb_lanes v162 = tb_lanes_abs_f(v161);
            const tb_lanes v163 = tb_lanes_mul_f(in[19], tb_lanes_bits(0x3f000000u));
            const tb_lanes v164 = tb_lanes_sub_f(v162, v163);
            const tb_lanes v165 = tb_lanes_select(v159, v164, v157);
            x57 = v165;
            const tb_lanes v167 = x57;
            const tb_lanes v168 = tb_lanes_sub_f(tb_lanes_bits(0x3f000000u), v167);
            const tb_lanes v171 = tb_lanes_max_f(v168, tb_lanes_bits(0x0u));
            const tb_lanes v172 = tb_lanes_min_f(v171, tb_lanes_bits(0x3f800000u));
            const tb_lanes v173 = tb_lanes_select(v101, v172, tb_lanes_bits(0x3f800000u));
            x53 = v173;
        }
        const tb_lanes v175 = tb_lanes_le_f(in[12], in[0]);
        const tb_lanes v176 = tb_lanes_le_f(in[13], in[1]);
        const tb_lanes v177 = tb_lanes_and(v175, v176);
        const tb_lanes v178 = tb_lanes_lt_f(in[0], in[14]);
        const tb_lanes v179 = tb_lanes_lt_f(in[1], in[15]);
        const tb_lanes v180 = tb_lanes_and(v178, v179);
        const tb_lanes v181 = tb_lanes_and(v177, v180);
        const tb_lanes v182 = x53;
        const tb_lanes v183 = tb_lanes_select(v181, v182, tb_lanes_bits(0x0u));
        const tb_lanes v184 = tb_lanes_mul_f(v96, v183);
        const tb_lanes v185 = tb_lanes_mul_f(v97, v183);
        const tb_lanes v186 = tb_lanes_mul_f(v98, v183);
        const tb_lanes v187 = tb_lanes_mul_f(v99, v183);
        out[0] = v184;
        out[1] = v185;
        out[2] = v186;
        out[3] = v187;
        in += 21;
        out += 4;
    }
}
const tb_soft_shader TB_SOFT_NAME = {
    TB_SOFT_HASH, tb_soft_run, tb_soft_inputs, 7, tb_soft_outputs, 1,
    tb_soft_slots, 2, 21, 4, true, false};
/* coverage-on */
