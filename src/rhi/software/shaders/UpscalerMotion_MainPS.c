/* clang-format off */
/* MainPS of /Engine/Private/UpscalerMotion.hlsl, written by badger-shaderc: do not edit (docs/shaders.md). */
/* coverage-off: which way a shader goes is its own tests' to cover */
#include "soft_shaders.h"

#define TB_SOFT_NAME tb_soft_shader_UpscalerMotion_MainPS
#define TB_SOFT_HASH UINT64_C(0x155312b3e4eca643)

static const tb_soft_part tb_soft_inputs[] = {
    {"SV_Position", 4, false},
};
static const tb_soft_part tb_soft_outputs[] = {
    {"SV_Target0", 2, false},
};
static const tb_soft_slot tb_soft_slots[] = {
    {false, 0, 0},
    {false, 0, 4},
};
static void tb_soft_run(const tb_soft_context *context, size_t count,
                        const tb_lanes *in, tb_lanes *out)
{
    (void)context;
    (void)in;
    (void)out;
    const tb_lanes v67 = tb_soft_constant(context, 1, 64);
    const tb_lanes v68 = tb_soft_constant(context, 1, 68);
    const tb_lanes v75 = tb_soft_constant(context, 1, 88);
    const tb_lanes v76 = tb_soft_constant(context, 1, 92);
    const tb_lanes v91 = tb_soft_constant(context, 1, 0);
    const tb_lanes v92 = tb_soft_constant(context, 1, 16);
    const tb_lanes v93 = tb_soft_constant(context, 1, 32);
    const tb_lanes v94 = tb_soft_constant(context, 1, 48);
    const tb_lanes v95 = tb_soft_constant(context, 1, 4);
    const tb_lanes v96 = tb_soft_constant(context, 1, 20);
    const tb_lanes v97 = tb_soft_constant(context, 1, 36);
    const tb_lanes v98 = tb_soft_constant(context, 1, 52);
    const tb_lanes v103 = tb_soft_constant(context, 1, 12);
    const tb_lanes v104 = tb_soft_constant(context, 1, 28);
    const tb_lanes v105 = tb_soft_constant(context, 1, 44);
    const tb_lanes v106 = tb_soft_constant(context, 1, 60);
    const tb_lanes v117 = tb_lanes_mul_f(v94, tb_lanes_bits(0x3f800000u));
    const tb_lanes v124 = tb_lanes_mul_f(v98, tb_lanes_bits(0x3f800000u));
    const tb_lanes v138 = tb_lanes_mul_f(v106, tb_lanes_bits(0x3f800000u));
    for (size_t at = 0; at < count; at++)
    {
        tb_lanes x9 = tb_lanes_bits(0u);
        tb_lanes x10 = tb_lanes_bits(0u);
        tb_lanes x18 = tb_lanes_bits(0u);
        tb_lanes x19 = tb_lanes_bits(0u);
        tb_lanes x20 = tb_lanes_bits(0u);
        tb_lanes x21 = tb_lanes_bits(0u);
        tb_lanes x22 = tb_lanes_bits(0u);
        tb_lanes x23 = tb_lanes_bits(0u);
        tb_lanes x25 = tb_lanes_bits(0u);
        tb_lanes x26 = tb_lanes_bits(0u);
        tb_lanes x27 = tb_lanes_bits(0u);
        tb_lanes x28 = tb_lanes_bits(0u);
        tb_lanes x29 = tb_lanes_bits(0u);
        tb_lanes x30 = tb_lanes_bits(0u);
        x30 = tb_lanes_bits(0u);
        const tb_lanes v49 = tb_lanes_f_to_i(in[0]);
        const tb_lanes v50 = tb_lanes_f_to_i(in[1]);
        const tb_lanes4 v51 = tb_soft_texel(&context->slots[1], v49, v50, tb_lanes_bits(0x0u));
        const tb_lanes v56 = tb_lanes_lt_f(v51.part[0], tb_lanes_bits(0x40400000u));
        if (tb_lanes_any(v56))
        {
            const tb_lanes v57 = x9;
            const tb_lanes v58 = tb_lanes_select(v56, v51.part[0], v57);
            x9 = v58;
            const tb_lanes v59 = x10;
            const tb_lanes v60 = tb_lanes_select(v56, v51.part[1], v59);
            x10 = v60;
            const tb_lanes v61 = x28;
            const tb_lanes v62 = tb_lanes_select(v56, v58, v61);
            x28 = v62;
            const tb_lanes v63 = x29;
            const tb_lanes v64 = tb_lanes_select(v56, v60, v63);
            x29 = v64;
            x30 = tb_lanes_or(x30, v56);
        }
        const tb_lanes v66 = tb_lanes_not(x30);
        if (tb_lanes_any(v66))
        {
            const tb_lanes v71 = tb_lanes_sub_f(in[0], v67);
            const tb_lanes v72 = tb_lanes_sub_f(in[1], v68);
            const tb_lanes v77 = tb_lanes_mul_f(v71, v75);
            const tb_lanes v78 = tb_lanes_mul_f(v72, v76);
            const tb_lanes v79 = x18;
            const tb_lanes v80 = tb_lanes_select(v66, v77, v79);
            x18 = v80;
            const tb_lanes v81 = x19;
            const tb_lanes v82 = tb_lanes_select(v66, v78, v81);
            x19 = v82;
            const tb_lanes v83 = tb_lanes_mul_f(v80, tb_lanes_bits(0x40000000u));
            const tb_lanes v84 = tb_lanes_sub_f(v83, tb_lanes_bits(0x3f800000u));
            const tb_lanes v85 = tb_lanes_mul_f(v82, tb_lanes_bits(0x40000000u));
            const tb_lanes v86 = tb_lanes_sub_f(tb_lanes_bits(0x3f800000u), v85);
            const tb_lanes v87 = x20;
            const tb_lanes v88 = tb_lanes_select(v66, v84, v87);
            x20 = v88;
            const tb_lanes v89 = x21;
            const tb_lanes v90 = tb_lanes_select(v66, v86, v89);
            x21 = v90;
            const tb_lanes4 v107 = tb_soft_texel(&context->slots[0], v49, v50, tb_lanes_bits(0x0u));
            const tb_lanes v112 = tb_lanes_mul_f(v91, v88);
            const tb_lanes v113 = tb_lanes_mul_f(v92, v90);
            const tb_lanes v114 = tb_lanes_add_f(v112, v113);
            const tb_lanes v115 = tb_lanes_mul_f(v93, v107.part[0]);
            const tb_lanes v116 = tb_lanes_add_f(v114, v115);
            const tb_lanes v118 = tb_lanes_add_f(v116, v117);
            const tb_lanes v119 = tb_lanes_mul_f(v95, v88);
            const tb_lanes v120 = tb_lanes_mul_f(v96, v90);
            const tb_lanes v121 = tb_lanes_add_f(v119, v120);
            const tb_lanes v122 = tb_lanes_mul_f(v97, v107.part[0]);
            const tb_lanes v123 = tb_lanes_add_f(v121, v122);
            const tb_lanes v125 = tb_lanes_add_f(v123, v124);
            const tb_lanes v133 = tb_lanes_mul_f(v103, v88);
            const tb_lanes v134 = tb_lanes_mul_f(v104, v90);
            const tb_lanes v135 = tb_lanes_add_f(v133, v134);
            const tb_lanes v136 = tb_lanes_mul_f(v105, v107.part[0]);
            const tb_lanes v137 = tb_lanes_add_f(v135, v136);
            const tb_lanes v139 = tb_lanes_add_f(v137, v138);
            const tb_lanes v140 = x22;
            const tb_lanes v141 = tb_lanes_select(v66, v118, v140);
            x22 = v141;
            const tb_lanes v142 = x23;
            const tb_lanes v143 = tb_lanes_select(v66, v125, v142);
            x23 = v143;
            const tb_lanes v146 = x25;
            const tb_lanes v147 = tb_lanes_select(v66, v139, v146);
            x25 = v147;
            const tb_lanes v148 = tb_lanes_le_f(v147, tb_lanes_bits(0x0u));
            const tb_lanes v149 = tb_lanes_and(v66, v148);
            if (tb_lanes_any(v149))
            {
                const tb_lanes v150 = x9;
                const tb_lanes v151 = tb_lanes_select(v149, tb_lanes_bits(0x0u), v150);
                x9 = v151;
                const tb_lanes v152 = x10;
                const tb_lanes v153 = tb_lanes_select(v149, tb_lanes_bits(0x0u), v152);
                x10 = v153;
                const tb_lanes v154 = x28;
                const tb_lanes v155 = tb_lanes_select(v149, v151, v154);
                x28 = v155;
                const tb_lanes v156 = x29;
                const tb_lanes v157 = tb_lanes_select(v149, v153, v156);
                x29 = v157;
                x30 = tb_lanes_or(x30, v149);
            }
            const tb_lanes v159 = tb_lanes_not(x30);
            const tb_lanes v160 = tb_lanes_and(v66, v159);
            if (tb_lanes_any(v160))
            {
                const tb_lanes v161 = tb_lanes_div_f(v141, v147);
                const tb_lanes v162 = tb_lanes_div_f(v143, v147);
                const tb_lanes v163 = x26;
                const tb_lanes v164 = tb_lanes_select(v160, v161, v163);
                x26 = v164;
                const tb_lanes v165 = x27;
                const tb_lanes v166 = tb_lanes_select(v160, v162, v165);
                x27 = v166;
                const tb_lanes v167 = tb_lanes_mul_f(v164, tb_lanes_bits(0x3f000000u));
                const tb_lanes v168 = tb_lanes_add_f(v167, tb_lanes_bits(0x3f000000u));
                const tb_lanes v169 = tb_lanes_mul_f(v166, tb_lanes_bits(0x3f000000u));
                const tb_lanes v170 = tb_lanes_sub_f(tb_lanes_bits(0x3f000000u), v169);
                const tb_lanes v171 = tb_lanes_sub_f(v168, v80);
                const tb_lanes v172 = tb_lanes_sub_f(v170, v82);
                const tb_lanes v173 = x9;
                const tb_lanes v174 = tb_lanes_select(v160, v171, v173);
                x9 = v174;
                const tb_lanes v175 = x10;
                const tb_lanes v176 = tb_lanes_select(v160, v172, v175);
                x10 = v176;
                const tb_lanes v177 = x28;
                const tb_lanes v178 = tb_lanes_select(v160, v174, v177);
                x28 = v178;
                const tb_lanes v179 = x29;
                const tb_lanes v180 = tb_lanes_select(v160, v176, v179);
                x29 = v180;
                x30 = tb_lanes_or(x30, v160);
            }
        }
        const tb_lanes v181 = x28;
        const tb_lanes v182 = x29;
        out[0] = v181;
        out[1] = v182;
        in += 4;
        out += 2;
    }
}
const tb_soft_shader TB_SOFT_NAME = {
    TB_SOFT_HASH, tb_soft_run, tb_soft_inputs, 1, tb_soft_outputs, 1,
    tb_soft_slots, 2, 4, 2, true, false};
/* coverage-on */
