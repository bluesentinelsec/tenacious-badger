/* clang-format off */
/* MainVS of /Engine/Private/Decal.hlsl, written by badger-shaderc: do not edit (docs/shaders.md). */
/* coverage-off: which way a shader goes is its own tests' to cover */
#include "soft_shaders.h"

#define TB_SOFT_NAME tb_soft_shader_Decal_MainVS
#define TB_SOFT_HASH UINT64_C(0x413e996bbf1f07c3)

static const tb_soft_part tb_soft_inputs[] = {
    {"SV_VertexID", 1, true},
};
static const tb_soft_part tb_soft_outputs[] = {
    {"SV_Position", 4, false},
};
static const tb_soft_slot tb_soft_slots[] = {
    {false, 1, 176},
};
static void tb_soft_run(const tb_soft_context *context, size_t count,
                        const tb_lanes *in, tb_lanes *out)
{
    (void)context;
    (void)in;
    (void)out;
    const tb_lanes v38 = tb_soft_constant(context, 0, 0);
    const tb_lanes v39 = tb_lanes_add_i(v38, tb_lanes_bits(0x80u));
    const tb_lanes4 v40 = tb_soft_load(&context->slots[0], v39);
    const tb_lanes v45 = tb_lanes_lt_f(tb_lanes_bits(0x3f000000u), v40.part[3]);
    const tb_lanes v123 = tb_soft_constant(context, 0, 0);
    const tb_lanes4 v124 = tb_soft_load(&context->slots[0], v123);
    const tb_lanes v134 = tb_lanes_mul_f(v124.part[3], tb_lanes_bits(0x3f800000u));
    const tb_lanes v136 = tb_soft_constant(context, 0, 0);
    const tb_lanes v137 = tb_lanes_add_i(v136, tb_lanes_bits(0x10u));
    const tb_lanes4 v138 = tb_soft_load(&context->slots[0], v137);
    const tb_lanes v148 = tb_lanes_mul_f(v138.part[3], tb_lanes_bits(0x3f800000u));
    const tb_lanes v150 = tb_soft_constant(context, 0, 0);
    const tb_lanes v151 = tb_lanes_add_i(v150, tb_lanes_bits(0x20u));
    const tb_lanes4 v152 = tb_soft_load(&context->slots[0], v151);
    const tb_lanes v162 = tb_lanes_mul_f(v152.part[3], tb_lanes_bits(0x3f800000u));
    const tb_lanes v164 = tb_soft_constant(context, 0, 0);
    const tb_lanes v165 = tb_lanes_add_i(v164, tb_lanes_bits(0x30u));
    const tb_lanes4 v166 = tb_soft_load(&context->slots[0], v165);
    const tb_lanes v176 = tb_lanes_mul_f(v166.part[3], tb_lanes_bits(0x3f800000u));
    for (size_t at = 0; at < count; at++)
    {
        const tb_lanes v46 = tb_lanes_sub_i(tb_lanes_bits(0x23u), in[0]);
        const tb_lanes v47 = tb_lanes_select(v45, v46, in[0]);
        const tb_lanes v90 = tb_lanes_div_u(v47, tb_lanes_bits(0x3u));
        const tb_lanes v91 = tb_lanes_lt_u(v90, tb_lanes_bits(0x6u));
        const tb_lanes v92 = tb_lanes_lt_u(v90, tb_lanes_bits(0x3u));
        const tb_lanes v93 = tb_lanes_select(v92, tb_lanes_bits(0x1d9u), tb_lanes_bits(0xb0u));
        const tb_lanes v94 = tb_lanes_select(v92, tb_lanes_bits(0x179u), tb_lanes_bits(0x1f2u));
        const tb_lanes v95 = tb_lanes_select(v92, tb_lanes_bits(0x1a0u), tb_lanes_bits(0xfau));
        const tb_lanes v96 = tb_lanes_lt_u(v90, tb_lanes_bits(0x9u));
        const tb_lanes v97 = tb_lanes_select(v96, tb_lanes_bits(0x148u), tb_lanes_bits(0x1bcu));
        const tb_lanes v98 = tb_lanes_select(v96, tb_lanes_bits(0x128u), tb_lanes_bits(0xd0u));
        const tb_lanes v99 = tb_lanes_select(v96, tb_lanes_bits(0x1ecu), tb_lanes_bits(0x58u));
        const tb_lanes v100 = tb_lanes_select(v91, v93, v97);
        const tb_lanes v101 = tb_lanes_select(v91, v94, v98);
        const tb_lanes v102 = tb_lanes_select(v91, v95, v99);
        const tb_lanes v103 = tb_lanes_rem_u(v90, tb_lanes_bits(0x3u));
        const tb_lanes v104 = tb_lanes_eq_i(v103, tb_lanes_bits(0x0u));
        const tb_lanes v105 = tb_lanes_eq_i(v103, tb_lanes_bits(0x1u));
        const tb_lanes v106 = tb_lanes_select(v105, v101, v102);
        const tb_lanes v107 = tb_lanes_select(v104, v100, v106);
        const tb_lanes v108 = tb_lanes_rem_u(v47, tb_lanes_bits(0x3u));
        const tb_lanes v109 = tb_lanes_mul_i(v108, tb_lanes_bits(0x3u));
        const tb_lanes v110 = tb_lanes_shift_right_u(v107, v109);
        const tb_lanes v111 = tb_lanes_and(v110, tb_lanes_bits(0x7u));
        const tb_lanes v112 = tb_lanes_and(v111, tb_lanes_bits(0x1u));
        const tb_lanes v113 = tb_lanes_u_to_f(v112);
        const tb_lanes v114 = tb_lanes_sub_f(v113, tb_lanes_bits(0x3f000000u));
        const tb_lanes v115 = tb_lanes_shift_right_u(v111, tb_lanes_bits(0x1u));
        const tb_lanes v116 = tb_lanes_and(v115, tb_lanes_bits(0x1u));
        const tb_lanes v117 = tb_lanes_u_to_f(v116);
        const tb_lanes v118 = tb_lanes_sub_f(v117, tb_lanes_bits(0x3f000000u));
        const tb_lanes v119 = tb_lanes_shift_right_u(v111, tb_lanes_bits(0x2u));
        const tb_lanes v120 = tb_lanes_and(v119, tb_lanes_bits(0x1u));
        const tb_lanes v121 = tb_lanes_u_to_f(v120);
        const tb_lanes v122 = tb_lanes_sub_f(v121, tb_lanes_bits(0x3f000000u));
        const tb_lanes v129 = tb_lanes_mul_f(v124.part[0], v114);
        const tb_lanes v130 = tb_lanes_mul_f(v124.part[1], v118);
        const tb_lanes v131 = tb_lanes_add_f(v129, v130);
        const tb_lanes v132 = tb_lanes_mul_f(v124.part[2], v122);
        const tb_lanes v133 = tb_lanes_add_f(v131, v132);
        const tb_lanes v135 = tb_lanes_add_f(v133, v134);
        const tb_lanes v143 = tb_lanes_mul_f(v138.part[0], v114);
        const tb_lanes v144 = tb_lanes_mul_f(v138.part[1], v118);
        const tb_lanes v145 = tb_lanes_add_f(v143, v144);
        const tb_lanes v146 = tb_lanes_mul_f(v138.part[2], v122);
        const tb_lanes v147 = tb_lanes_add_f(v145, v146);
        const tb_lanes v149 = tb_lanes_add_f(v147, v148);
        const tb_lanes v157 = tb_lanes_mul_f(v152.part[0], v114);
        const tb_lanes v158 = tb_lanes_mul_f(v152.part[1], v118);
        const tb_lanes v159 = tb_lanes_add_f(v157, v158);
        const tb_lanes v160 = tb_lanes_mul_f(v152.part[2], v122);
        const tb_lanes v161 = tb_lanes_add_f(v159, v160);
        const tb_lanes v163 = tb_lanes_add_f(v161, v162);
        const tb_lanes v171 = tb_lanes_mul_f(v166.part[0], v114);
        const tb_lanes v172 = tb_lanes_mul_f(v166.part[1], v118);
        const tb_lanes v173 = tb_lanes_add_f(v171, v172);
        const tb_lanes v174 = tb_lanes_mul_f(v166.part[2], v122);
        const tb_lanes v175 = tb_lanes_add_f(v173, v174);
        const tb_lanes v177 = tb_lanes_add_f(v175, v176);
        out[0] = v135;
        out[1] = v149;
        out[2] = v163;
        out[3] = v177;
        in += 1;
        out += 4;
    }
}
const tb_soft_shader TB_SOFT_NAME = {
    TB_SOFT_HASH, tb_soft_run, tb_soft_inputs, 1, tb_soft_outputs, 1,
    tb_soft_slots, 1, 1, 4, false, false};
/* coverage-on */
