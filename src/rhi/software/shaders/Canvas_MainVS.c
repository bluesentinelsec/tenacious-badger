/* clang-format off */
/* MainVS of /Engine/Private/Canvas.hlsl, written by badger-shaderc: do not edit (docs/shaders.md). */
/* coverage-off: which way a shader goes is its own tests' to cover */
#include "soft_shaders.h"

#define TB_SOFT_NAME tb_soft_shader_Canvas_MainVS
#define TB_SOFT_HASH UINT64_C(0x3b7a8bdc16961deb)

static const tb_soft_part tb_soft_inputs[] = {
    {"SV_VertexID", 1, true},
    {"SV_InstanceID", 1, true},
};
static const tb_soft_part tb_soft_outputs[] = {
    {"SV_Position", 4, false},
    {"TEXCOORD0", 2, false},
    {"TEXCOORD1", 2, false},
    {"COLOR0", 4, false},
    {"TEXCOORD2", 4, true},
    {"TEXCOORD3", 4, true},
    {"TEXCOORD4", 1, true},
};
static const tb_soft_slot tb_soft_slots[] = {
    {false, 0, 8},
};
static void tb_soft_run(const tb_soft_context *context, size_t count,
                        const tb_lanes *in, tb_lanes *out)
{
    (void)context;
    (void)in;
    (void)out;
    const tb_lanes v98 = tb_soft_constant(context, 0, 12);
    const tb_lanes v163 = tb_soft_constant(context, 0, 0);
    const tb_lanes v169 = tb_soft_constant(context, 0, 4);
    for (size_t at = 0; at < count; at++)
    {
        const tb_lanes v99 = tb_lanes_mul_i(in[1], tb_lanes_bits(0x60u));
        const tb_lanes v100 = tb_lanes_add_i(v98, v99);
        const tb_lanes4 v101 = tb_soft_load(&context->slots[0], v100);
        const tb_lanes v106 = tb_lanes_add_i(v100, tb_lanes_bits(0x10u));
        const tb_lanes4 v107 = tb_soft_load(&context->slots[0], v106);
        const tb_lanes v112 = tb_lanes_add_i(v100, tb_lanes_bits(0x20u));
        const tb_lanes4 v113 = tb_soft_load(&context->slots[0], v112);
        const tb_lanes v118 = tb_lanes_mul_f(v101.part[2], v101.part[2]);
        const tb_lanes v119 = tb_lanes_mul_f(v101.part[3], v101.part[3]);
        const tb_lanes v120 = tb_lanes_add_f(v118, v119);
        const tb_lanes v121 = tb_lanes_sqrt_f(v120);
        const tb_lanes v122 = tb_lanes_mul_f(v107.part[0], v107.part[0]);
        const tb_lanes v123 = tb_lanes_mul_f(v107.part[1], v107.part[1]);
        const tb_lanes v124 = tb_lanes_add_f(v122, v123);
        const tb_lanes v125 = tb_lanes_sqrt_f(v124);
        const tb_lanes v126 = tb_lanes_add_i(v100, tb_lanes_bits(0x50u));
        const tb_lanes4 v127 = tb_soft_load(&context->slots[0], v126);
        const tb_lanes v132 = tb_lanes_shift_right_u(tb_lanes_bits(0x1au), in[0]);
        const tb_lanes v133 = tb_lanes_and(v132, tb_lanes_bits(0x1u));
        const tb_lanes v134 = tb_lanes_u_to_f(v133);
        const tb_lanes v135 = tb_lanes_shift_right_u(tb_lanes_bits(0x34u), in[0]);
        const tb_lanes v136 = tb_lanes_and(v135, tb_lanes_bits(0x1u));
        const tb_lanes v137 = tb_lanes_u_to_f(v136);
        const tb_lanes v138 = tb_lanes_and(v127.part[2], tb_lanes_bits(0x1u));
        const tb_lanes v139 = tb_lanes_ne_i(v138, tb_lanes_bits(0x0u));
        const tb_lanes v140 = tb_lanes_select(v139, tb_lanes_bits(0x3f800000u), tb_lanes_bits(0x0u));
        const tb_lanes v141 = tb_lanes_mul_f(v134, v121);
        const tb_lanes v142 = tb_lanes_mul_f(v137, v125);
        const tb_lanes v143 = tb_lanes_mul_f(v134, tb_lanes_bits(0x40000000u));
        const tb_lanes v144 = tb_lanes_mul_f(v137, tb_lanes_bits(0x40000000u));
        const tb_lanes v145 = tb_lanes_sub_f(v143, tb_lanes_bits(0x3f800000u));
        const tb_lanes v146 = tb_lanes_sub_f(v144, tb_lanes_bits(0x3f800000u));
        const tb_lanes v147 = tb_lanes_mul_f(v145, v140);
        const tb_lanes v148 = tb_lanes_mul_f(v146, v140);
        const tb_lanes v149 = tb_lanes_add_f(v141, v147);
        const tb_lanes v150 = tb_lanes_add_f(v142, v148);
        const tb_lanes v151 = tb_lanes_max_f(v121, tb_lanes_bits(0x358637bdu));
        const tb_lanes v152 = tb_lanes_max_f(v125, tb_lanes_bits(0x358637bdu));
        const tb_lanes v153 = tb_lanes_div_f(v149, v151);
        const tb_lanes v154 = tb_lanes_div_f(v150, v152);
        const tb_lanes v155 = tb_lanes_mul_f(v153, v101.part[2]);
        const tb_lanes v156 = tb_lanes_mul_f(v153, v101.part[3]);
        const tb_lanes v157 = tb_lanes_add_f(v101.part[0], v155);
        const tb_lanes v158 = tb_lanes_add_f(v101.part[1], v156);
        const tb_lanes v159 = tb_lanes_mul_f(v154, v107.part[0]);
        const tb_lanes v160 = tb_lanes_mul_f(v154, v107.part[1]);
        const tb_lanes v161 = tb_lanes_add_f(v157, v159);
        const tb_lanes v162 = tb_lanes_add_f(v158, v160);
        const tb_lanes v165 = tb_lanes_div_f(v161, v163);
        const tb_lanes v166 = tb_lanes_mul_f(v165, tb_lanes_bits(0x40000000u));
        const tb_lanes v167 = tb_lanes_sub_f(v166, tb_lanes_bits(0x3f800000u));
        const tb_lanes v170 = tb_lanes_div_f(v162, v169);
        const tb_lanes v171 = tb_lanes_mul_f(v170, tb_lanes_bits(0x40000000u));
        const tb_lanes v172 = tb_lanes_sub_f(tb_lanes_bits(0x3f800000u), v171);
        const tb_lanes v174 = tb_lanes_sub_f(v113.part[2], v113.part[0]);
        const tb_lanes v175 = tb_lanes_mul_f(v153, v174);
        const tb_lanes v176 = tb_lanes_add_f(v113.part[0], v175);
        const tb_lanes v178 = tb_lanes_sub_f(v113.part[3], v113.part[1]);
        const tb_lanes v179 = tb_lanes_mul_f(v154, v178);
        const tb_lanes v180 = tb_lanes_add_f(v113.part[1], v179);
        const tb_lanes v181 = tb_lanes_add_i(v100, tb_lanes_bits(0x30u));
        const tb_lanes4 v182 = tb_soft_load(&context->slots[0], v181);
        const tb_lanes v187 = tb_lanes_add_i(v100, tb_lanes_bits(0x40u));
        const tb_lanes4 v188 = tb_soft_load(&context->slots[0], v187);
        out[0] = v167;
        out[1] = v172;
        out[2] = tb_lanes_bits(0x0u);
        out[3] = tb_lanes_bits(0x3f800000u);
        out[4] = v149;
        out[5] = v150;
        out[6] = v176;
        out[7] = v180;
        out[8] = v182.part[0];
        out[9] = v182.part[1];
        out[10] = v182.part[2];
        out[11] = v182.part[3];
        out[12] = v188.part[0];
        out[13] = v188.part[1];
        out[14] = v188.part[2];
        out[15] = v188.part[3];
        out[16] = v121;
        out[17] = v125;
        out[18] = v107.part[2];
        out[19] = v107.part[3];
        out[20] = v127.part[2];
        in += 2;
        out += 21;
    }
}
const tb_soft_shader TB_SOFT_NAME = {
    TB_SOFT_HASH, tb_soft_run, tb_soft_inputs, 2, tb_soft_outputs, 7,
    tb_soft_slots, 1, 2, 21, false, false};
/* coverage-on */
