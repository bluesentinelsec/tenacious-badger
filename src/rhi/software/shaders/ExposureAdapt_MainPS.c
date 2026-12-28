/* clang-format off */
/* MainPS of /Engine/Private/ExposureAdapt.hlsl, written by badger-shaderc: do not edit (docs/shaders.md). */
/* coverage-off: which way a shader goes is its own tests' to cover */
#include "soft_shaders.h"

#define TB_SOFT_NAME tb_soft_shader_ExposureAdapt_MainPS
#define TB_SOFT_HASH UINT64_C(0x233cd27885ad7a74)

static const tb_soft_part tb_soft_inputs[] = {
    {"SV_Position", 4, false},
};
static const tb_soft_part tb_soft_outputs[] = {
    {"SV_Target", 4, false},
};
static const tb_soft_slot tb_soft_slots[] = {
    {false, 0, 0},
    {false, 0, 8},
};
static void tb_soft_run(const tb_soft_context *context, size_t count,
                        const tb_lanes *in, tb_lanes *out)
{
    (void)context;
    (void)in;
    (void)out;
    const tb_lanes v134 = tb_lanes_log2_f(tb_lanes_bits(0x3e3851ecu));
    const tb_lanes v139 = tb_soft_constant(context, 0, 16);
    const tb_lanes v140 = tb_soft_constant(context, 0, 20);
    const tb_lanes v143 = tb_soft_constant(context, 0, 12);
    const tb_lanes v144 = tb_lanes_eq_i(v143, tb_lanes_bits(0x0u));
    const tb_lanes4 v150 = tb_soft_texel(&context->slots[1], tb_lanes_bits(0x0u), tb_lanes_bits(0x0u), tb_lanes_bits(0x0u));
    const tb_lanes v158 = tb_soft_constant(context, 0, 24);
    const tb_lanes v159 = tb_soft_constant(context, 0, 28);
    for (size_t at = 0; at < count; at++)
    {
        tb_lanes x10 = tb_lanes_bits(0u);
        tb_lanes x11 = tb_lanes_bits(0u);
        tb_lanes x12 = tb_lanes_bits(0u);
        tb_lanes x13 = tb_lanes_bits(0u);
        tb_lanes x14 = tb_lanes_bits(0u);
        tb_lanes x15 = tb_lanes_bits(0u);
        tb_lanes x16 = tb_lanes_bits(0u);
        tb_lanes x17 = tb_lanes_bits(0u);
        tb_lanes x20 = tb_lanes_bits(0u);
        tb_lanes x21 = tb_lanes_bits(0u);
        tb_lanes x22 = tb_lanes_bits(0u);
        tb_lanes x23 = tb_lanes_bits(0u);
        tb_lanes x24 = tb_lanes_bits(0u);
        tb_lanes x25 = tb_lanes_bits(0u);
        tb_lanes x26 = tb_lanes_bits(0u);
        tb_lanes x59 = tb_lanes_bits(0u);
        tb_lanes x90 = tb_lanes_bits(0u);
        x26 = tb_lanes_bits(0u);
        x10 = tb_lanes_bits(0x0u);
        x11 = tb_lanes_bits(0x0u);
        x59 = tb_lanes_bits(0u);
        for (;;)
        {
            const tb_lanes v61 = tb_lanes_not(x59);
            const tb_lanes v62 = tb_lanes_not(x26);
            const tb_lanes v63 = tb_lanes_and(v61, v62);
            if (!tb_lanes_any(v63))
            {
                break;
            }
            const tb_lanes v64 = x11;
            const tb_lanes v65 = tb_lanes_lt_u(v64, tb_lanes_bits(0x100u));
            const tb_lanes v66 = tb_lanes_not(v65);
            const tb_lanes v67 = tb_lanes_and(v63, v66);
            x59 = tb_lanes_or(x59, v67);
            const tb_lanes v69 = tb_lanes_not(x59);
            const tb_lanes v70 = tb_lanes_and(v63, v69);
            if (tb_lanes_any(v70))
            {
                const tb_lanes v71 = x10;
                const tb_lanes v72 = tb_lanes_rem_u(v64, tb_lanes_bits(0x10u));
                const tb_lanes v73 = tb_lanes_div_u(v64, tb_lanes_bits(0x10u));
                const tb_lanes4 v74 = tb_soft_texel(&context->slots[0], v72, v73, tb_lanes_bits(0x0u));
                const tb_lanes v79 = tb_lanes_add_f(v71, v74.part[0]);
                const tb_lanes v80 = tb_lanes_select(v70, v79, v71);
                x10 = v80;
            }
            const tb_lanes v81 = tb_lanes_not(x59);
            const tb_lanes v82 = tb_lanes_and(v63, v81);
            const tb_lanes v83 = tb_lanes_not(x26);
            const tb_lanes v84 = tb_lanes_and(v82, v83);
            const tb_lanes v85 = x11;
            const tb_lanes v86 = tb_lanes_add_i(v85, tb_lanes_bits(0x1u));
            const tb_lanes v87 = tb_lanes_select(v84, v86, v85);
            x11 = v87;
        }
        const tb_lanes v88 = x10;
        const tb_lanes v89 = tb_lanes_div_f(v88, tb_lanes_bits(0x43800000u));
        x10 = v89;
        x12 = tb_lanes_bits(0x0u);
        x13 = tb_lanes_bits(0x0u);
        x14 = tb_lanes_bits(0x0u);
        x90 = tb_lanes_bits(0u);
        for (;;)
        {
            const tb_lanes v92 = tb_lanes_not(x90);
            const tb_lanes v93 = tb_lanes_not(x26);
            const tb_lanes v94 = tb_lanes_and(v92, v93);
            if (!tb_lanes_any(v94))
            {
                break;
            }
            const tb_lanes v95 = x14;
            const tb_lanes v96 = tb_lanes_lt_u(v95, tb_lanes_bits(0x100u));
            const tb_lanes v97 = tb_lanes_not(v96);
            const tb_lanes v98 = tb_lanes_and(v94, v97);
            x90 = tb_lanes_or(x90, v98);
            const tb_lanes v100 = tb_lanes_not(x90);
            const tb_lanes v101 = tb_lanes_and(v94, v100);
            if (tb_lanes_any(v101))
            {
                const tb_lanes v102 = tb_lanes_rem_u(v95, tb_lanes_bits(0x10u));
                const tb_lanes v103 = tb_lanes_div_u(v95, tb_lanes_bits(0x10u));
                const tb_lanes4 v104 = tb_soft_texel(&context->slots[0], v102, v103, tb_lanes_bits(0x0u));
                const tb_lanes v109 = x15;
                const tb_lanes v110 = tb_lanes_select(v101, v104.part[0], v109);
                x15 = v110;
                const tb_lanes v111 = tb_lanes_sub_f(v110, v89);
                const tb_lanes v112 = tb_lanes_div_f(v111, tb_lanes_bits(0x40000000u));
                const tb_lanes v113 = x16;
                const tb_lanes v114 = tb_lanes_select(v101, v112, v113);
                x16 = v114;
                const tb_lanes v115 = tb_lanes_mul_f(v114, v114);
                const tb_lanes v116 = tb_lanes_add_f(tb_lanes_bits(0x3f800000u), v115);
                const tb_lanes v117 = tb_lanes_div_f(tb_lanes_bits(0x3f800000u), v116);
                const tb_lanes v118 = x17;
                const tb_lanes v119 = tb_lanes_select(v101, v117, v118);
                x17 = v119;
                const tb_lanes v120 = x12;
                const tb_lanes v121 = tb_lanes_mul_f(v110, v119);
                const tb_lanes v122 = tb_lanes_add_f(v120, v121);
                const tb_lanes v123 = tb_lanes_select(v101, v122, v120);
                x12 = v123;
                const tb_lanes v124 = x13;
                const tb_lanes v125 = tb_lanes_add_f(v124, v119);
                const tb_lanes v126 = tb_lanes_select(v101, v125, v124);
                x13 = v126;
            }
            const tb_lanes v127 = tb_lanes_not(x90);
            const tb_lanes v128 = tb_lanes_and(v94, v127);
            const tb_lanes v129 = tb_lanes_not(x26);
            const tb_lanes v130 = tb_lanes_and(v128, v129);
            const tb_lanes v131 = x14;
            const tb_lanes v132 = tb_lanes_add_i(v131, tb_lanes_bits(0x1u));
            const tb_lanes v133 = tb_lanes_select(v130, v132, v131);
            x14 = v133;
        }
        const tb_lanes v135 = x12;
        const tb_lanes v136 = x13;
        const tb_lanes v137 = tb_lanes_div_f(v135, v136);
        const tb_lanes v138 = tb_lanes_sub_f(v134, v137);
        const tb_lanes v141 = tb_lanes_max_f(v138, v139);
        const tb_lanes v142 = tb_lanes_min_f(v141, v140);
        if (tb_lanes_any(v144))
        {
            x22 = v142;
            x23 = tb_lanes_bits(0x0u);
            x24 = tb_lanes_bits(0x0u);
            x25 = tb_lanes_bits(0x3f800000u);
            x26 = tb_lanes_or(x26, tb_lanes_bits(0xffffffffu));
        }
        const tb_lanes v147 = tb_lanes_not(x26);
        if (tb_lanes_any(v147))
        {
            const tb_lanes v155 = x20;
            const tb_lanes v156 = tb_lanes_select(v147, v150.part[0], v155);
            x20 = v156;
            const tb_lanes v157 = tb_lanes_lt_f(v142, v156);
            const tb_lanes v160 = tb_lanes_select(v157, v158, v159);
            const tb_lanes v161 = x21;
            const tb_lanes v162 = tb_lanes_select(v147, v160, v161);
            x21 = v162;
            const tb_lanes v163 = tb_lanes_sub_f(v142, v156);
            const tb_lanes v164 = tb_lanes_mul_f(v162, v163);
            const tb_lanes v165 = tb_lanes_add_f(v156, v164);
            const tb_lanes v166 = x22;
            const tb_lanes v167 = tb_lanes_select(v147, v165, v166);
            x22 = v167;
            const tb_lanes v168 = x23;
            const tb_lanes v169 = tb_lanes_select(v147, tb_lanes_bits(0x0u), v168);
            x23 = v169;
            const tb_lanes v170 = x24;
            const tb_lanes v171 = tb_lanes_select(v147, tb_lanes_bits(0x0u), v170);
            x24 = v171;
            const tb_lanes v172 = x25;
            const tb_lanes v173 = tb_lanes_select(v147, tb_lanes_bits(0x3f800000u), v172);
            x25 = v173;
            x26 = tb_lanes_or(x26, v147);
        }
        const tb_lanes v174 = x22;
        const tb_lanes v175 = x23;
        const tb_lanes v176 = x24;
        const tb_lanes v177 = x25;
        out[0] = v174;
        out[1] = v175;
        out[2] = v176;
        out[3] = v177;
        in += 4;
        out += 4;
    }
}
const tb_soft_shader TB_SOFT_NAME = {
    TB_SOFT_HASH, tb_soft_run, tb_soft_inputs, 1, tb_soft_outputs, 1,
    tb_soft_slots, 2, 4, 4, true, false};
/* coverage-on */
