/* clang-format off */
/* MainPS of /Engine/Private/LensBlurFill.hlsl, written by badger-shaderc: do not edit (docs/shaders.md). */
/* coverage-off: which way a shader goes is its own tests' to cover */
#include "soft_shaders.h"

#define TB_SOFT_NAME tb_soft_shader_LensBlurFill_MainPS
#define TB_SOFT_HASH UINT64_C(0xff4f13396ffe52de)

static const tb_soft_part tb_soft_inputs[] = {
    {"SV_Position", 4, false},
};
static const tb_soft_part tb_soft_outputs[] = {
    {"SV_Target", 4, false},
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
    const tb_lanes v86 = tb_soft_constant(context, 0, 8);
    const tb_lanes v87 = tb_soft_constant(context, 0, 12);
    for (size_t at = 0; at < count; at++)
    {
        tb_lanes x14 = tb_lanes_bits(0u);
        tb_lanes x15 = tb_lanes_bits(0u);
        tb_lanes x16 = tb_lanes_bits(0u);
        tb_lanes x17 = tb_lanes_bits(0u);
        tb_lanes x18 = tb_lanes_bits(0u);
        tb_lanes x19 = tb_lanes_bits(0u);
        tb_lanes x20 = tb_lanes_bits(0u);
        tb_lanes x21 = tb_lanes_bits(0u);
        tb_lanes x22 = tb_lanes_bits(0u);
        tb_lanes x23 = tb_lanes_bits(0u);
        tb_lanes x24 = tb_lanes_bits(0u);
        tb_lanes x25 = tb_lanes_bits(0u);
        tb_lanes x59 = tb_lanes_bits(0u);
        tb_lanes x72 = tb_lanes_bits(0u);
        const tb_lanes v52 = tb_lanes_f_to_i(in[0]);
        const tb_lanes v53 = tb_lanes_f_to_i(in[1]);
        const tb_lanes4 v54 = tb_soft_texel(&context->slots[1], v52, v53, tb_lanes_bits(0x0u));
        x14 = tb_lanes_bits(0x0u);
        x15 = tb_lanes_bits(0x0u);
        x16 = tb_lanes_bits(0x0u);
        x17 = tb_lanes_bits(0x0u);
        x18 = tb_lanes_bits(0x0u);
        x19 = tb_lanes_bits(0xffffffffu);
        x59 = tb_lanes_bits(0u);
        for (;;)
        {
            const tb_lanes v61 = tb_lanes_not(x59);
            if (!tb_lanes_any(v61))
            {
                break;
            }
            const tb_lanes v62 = x19;
            const tb_lanes v63 = tb_lanes_lt_i(tb_lanes_bits(0x1u), v62);
            const tb_lanes v64 = tb_lanes_not(v63);
            const tb_lanes v65 = tb_lanes_not(v64);
            const tb_lanes v66 = tb_lanes_and(v61, v65);
            x59 = tb_lanes_or(x59, v66);
            const tb_lanes v68 = tb_lanes_not(x59);
            const tb_lanes v69 = tb_lanes_and(v61, v68);
            if (tb_lanes_any(v69))
            {
                const tb_lanes v70 = x20;
                const tb_lanes v71 = tb_lanes_select(v69, tb_lanes_bits(0xffffffffu), v70);
                x20 = v71;
                x72 = tb_lanes_bits(0u);
                for (;;)
                {
                    const tb_lanes v74 = tb_lanes_not(x72);
                    const tb_lanes v75 = tb_lanes_and(v69, v74);
                    if (!tb_lanes_any(v75))
                    {
                        break;
                    }
                    const tb_lanes v76 = x20;
                    const tb_lanes v77 = tb_lanes_lt_i(tb_lanes_bits(0x1u), v76);
                    const tb_lanes v78 = tb_lanes_not(v77);
                    const tb_lanes v79 = tb_lanes_not(v78);
                    const tb_lanes v80 = tb_lanes_and(v75, v79);
                    x72 = tb_lanes_or(x72, v80);
                    const tb_lanes v82 = tb_lanes_not(x72);
                    const tb_lanes v83 = tb_lanes_and(v75, v82);
                    if (tb_lanes_any(v83))
                    {
                        const tb_lanes v84 = tb_lanes_add_i(v52, v76);
                        const tb_lanes v85 = tb_lanes_add_i(v53, v62);
                        const tb_lanes v89 = tb_lanes_max_i(v84, tb_lanes_bits(0x0u));
                        const tb_lanes v90 = tb_lanes_min_i(v89, v86);
                        const tb_lanes v92 = tb_lanes_max_i(v85, tb_lanes_bits(0x0u));
                        const tb_lanes v93 = tb_lanes_min_i(v92, v87);
                        const tb_lanes v94 = x21;
                        const tb_lanes v95 = tb_lanes_select(v83, v90, v94);
                        x21 = v95;
                        const tb_lanes v96 = x22;
                        const tb_lanes v97 = tb_lanes_select(v83, v93, v96);
                        x22 = v97;
                        const tb_lanes4 v98 = tb_soft_texel(&context->slots[1], v95, v97, tb_lanes_bits(0x0u));
                        const tb_lanes v103 = x23;
                        const tb_lanes v104 = tb_lanes_select(v83, v98.part[3], v103);
                        x23 = v104;
                        const tb_lanes v105 = tb_lanes_sub_f(v104, v54.part[3]);
                        const tb_lanes v106 = tb_lanes_abs_f(v105);
                        const tb_lanes v107 = tb_lanes_mul_f(tb_lanes_bits(0x3f000000u), v106);
                        const tb_lanes v108 = tb_lanes_sub_f(tb_lanes_bits(0x3fc00000u), v107);
                        const tb_lanes v112 = tb_lanes_max_f(v108, tb_lanes_bits(0x0u));
                        const tb_lanes v113 = tb_lanes_min_f(v112, tb_lanes_bits(0x3f800000u));
                        const tb_lanes v114 = x24;
                        const tb_lanes v115 = tb_lanes_select(v83, v113, v114);
                        x24 = v115;
                        const tb_lanes v116 = tb_lanes_min_f(v104, v54.part[3]);
                        const tb_lanes v117 = tb_lanes_abs_f(v116);
                        const tb_lanes v121 = tb_lanes_max_f(v117, tb_lanes_bits(0x0u));
                        const tb_lanes v122 = tb_lanes_min_f(v121, tb_lanes_bits(0x3f800000u));
                        const tb_lanes v123 = tb_lanes_max_f(v115, v122);
                        const tb_lanes v124 = x25;
                        const tb_lanes v125 = tb_lanes_select(v83, v123, v124);
                        x25 = v125;
                        const tb_lanes v126 = x14;
                        const tb_lanes v127 = x15;
                        const tb_lanes v128 = x16;
                        const tb_lanes v129 = x17;
                        const tb_lanes4 v130 = tb_soft_texel(&context->slots[0], v95, v97, tb_lanes_bits(0x0u));
                        const tb_lanes v135 = tb_lanes_mul_f(v130.part[0], v125);
                        const tb_lanes v136 = tb_lanes_mul_f(v130.part[1], v125);
                        const tb_lanes v137 = tb_lanes_mul_f(v130.part[2], v125);
                        const tb_lanes v138 = tb_lanes_mul_f(v130.part[3], v125);
                        const tb_lanes v139 = tb_lanes_add_f(v126, v135);
                        const tb_lanes v140 = tb_lanes_add_f(v127, v136);
                        const tb_lanes v141 = tb_lanes_add_f(v128, v137);
                        const tb_lanes v142 = tb_lanes_add_f(v129, v138);
                        const tb_lanes v143 = tb_lanes_select(v83, v139, v126);
                        x14 = v143;
                        const tb_lanes v144 = tb_lanes_select(v83, v140, v127);
                        x15 = v144;
                        const tb_lanes v145 = tb_lanes_select(v83, v141, v128);
                        x16 = v145;
                        const tb_lanes v146 = tb_lanes_select(v83, v142, v129);
                        x17 = v146;
                        const tb_lanes v147 = x18;
                        const tb_lanes v148 = tb_lanes_add_f(v147, v125);
                        const tb_lanes v149 = tb_lanes_select(v83, v148, v147);
                        x18 = v149;
                    }
                    const tb_lanes v150 = tb_lanes_not(x72);
                    const tb_lanes v151 = tb_lanes_and(v75, v150);
                    const tb_lanes v152 = x20;
                    const tb_lanes v153 = tb_lanes_add_i(v152, tb_lanes_bits(0x1u));
                    const tb_lanes v154 = tb_lanes_select(v151, v153, v152);
                    x20 = v154;
                }
            }
            const tb_lanes v155 = tb_lanes_not(x59);
            const tb_lanes v156 = tb_lanes_and(v61, v155);
            const tb_lanes v157 = x19;
            const tb_lanes v158 = tb_lanes_add_i(v157, tb_lanes_bits(0x1u));
            const tb_lanes v159 = tb_lanes_select(v156, v158, v157);
            x19 = v159;
        }
        const tb_lanes v160 = x14;
        const tb_lanes v161 = x15;
        const tb_lanes v162 = x16;
        const tb_lanes v163 = x17;
        const tb_lanes v164 = x18;
        const tb_lanes v165 = tb_lanes_div_f(v160, v164);
        const tb_lanes v166 = tb_lanes_div_f(v161, v164);
        const tb_lanes v167 = tb_lanes_div_f(v162, v164);
        const tb_lanes v168 = tb_lanes_div_f(v163, v164);
        out[0] = v165;
        out[1] = v166;
        out[2] = v167;
        out[3] = v168;
        in += 4;
        out += 4;
    }
}
const tb_soft_shader TB_SOFT_NAME = {
    TB_SOFT_HASH, tb_soft_run, tb_soft_inputs, 1, tb_soft_outputs, 1,
    tb_soft_slots, 2, 4, 4, true, false};
/* coverage-on */
