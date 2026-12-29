/* clang-format off */
/* MainPS of /Engine/Private/LensBlurFill.hlsl, written by badger-shaderc: do not edit (docs/shaders.md). */
/* coverage-off: which way a shader goes is its own tests' to cover */
#include "soft_shaders.h"

#define TB_SOFT_NAME tb_soft_shader_LensBlurFill_MainPS
#define TB_SOFT_HASH UINT64_C(0x9a7a99068f618ebf)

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
    const tb_lanes v91 = tb_soft_constant(context, 0, 8);
    const tb_lanes v92 = tb_soft_constant(context, 0, 12);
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
        tb_lanes x26 = tb_lanes_bits(0u);
        tb_lanes x27 = tb_lanes_bits(0u);
        tb_lanes x28 = tb_lanes_bits(0u);
        tb_lanes x64 = tb_lanes_bits(0u);
        tb_lanes x77 = tb_lanes_bits(0u);
        const tb_lanes v57 = tb_lanes_f_to_i(in[0]);
        const tb_lanes v58 = tb_lanes_f_to_i(in[1]);
        const tb_lanes4 v59 = tb_soft_texel(&context->slots[1], v57, v58, tb_lanes_bits(0x0u));
        x14 = tb_lanes_bits(0x0u);
        x15 = tb_lanes_bits(0x0u);
        x16 = tb_lanes_bits(0x0u);
        x17 = tb_lanes_bits(0x0u);
        x18 = tb_lanes_bits(0x0u);
        x19 = tb_lanes_bits(0xffffffffu);
        x64 = tb_lanes_bits(0u);
        for (;;)
        {
            const tb_lanes v66 = tb_lanes_not(x64);
            if (!tb_lanes_any(v66))
            {
                break;
            }
            const tb_lanes v67 = x19;
            const tb_lanes v68 = tb_lanes_lt_i(tb_lanes_bits(0x1u), v67);
            const tb_lanes v69 = tb_lanes_not(v68);
            const tb_lanes v70 = tb_lanes_not(v69);
            const tb_lanes v71 = tb_lanes_and(v66, v70);
            x64 = tb_lanes_or(x64, v71);
            const tb_lanes v73 = tb_lanes_not(x64);
            const tb_lanes v74 = tb_lanes_and(v66, v73);
            if (tb_lanes_any(v74))
            {
                const tb_lanes v75 = x20;
                const tb_lanes v76 = tb_lanes_select(v74, tb_lanes_bits(0xffffffffu), v75);
                x20 = v76;
                x77 = tb_lanes_bits(0u);
                for (;;)
                {
                    const tb_lanes v79 = tb_lanes_not(x77);
                    const tb_lanes v80 = tb_lanes_and(v74, v79);
                    if (!tb_lanes_any(v80))
                    {
                        break;
                    }
                    const tb_lanes v81 = x20;
                    const tb_lanes v82 = tb_lanes_lt_i(tb_lanes_bits(0x1u), v81);
                    const tb_lanes v83 = tb_lanes_not(v82);
                    const tb_lanes v84 = tb_lanes_not(v83);
                    const tb_lanes v85 = tb_lanes_and(v80, v84);
                    x77 = tb_lanes_or(x77, v85);
                    const tb_lanes v87 = tb_lanes_not(x77);
                    const tb_lanes v88 = tb_lanes_and(v80, v87);
                    if (tb_lanes_any(v88))
                    {
                        const tb_lanes v89 = tb_lanes_add_i(v57, v81);
                        const tb_lanes v90 = tb_lanes_add_i(v58, v67);
                        const tb_lanes v94 = tb_lanes_max_i(v89, tb_lanes_bits(0x0u));
                        const tb_lanes v95 = tb_lanes_min_i(v94, v91);
                        const tb_lanes v97 = tb_lanes_max_i(v90, tb_lanes_bits(0x0u));
                        const tb_lanes v98 = tb_lanes_min_i(v97, v92);
                        const tb_lanes v99 = x21;
                        const tb_lanes v100 = tb_lanes_select(v88, v95, v99);
                        x21 = v100;
                        const tb_lanes v101 = x22;
                        const tb_lanes v102 = tb_lanes_select(v88, v98, v101);
                        x22 = v102;
                        const tb_lanes4 v103 = tb_soft_texel(&context->slots[1], v100, v102, tb_lanes_bits(0x0u));
                        const tb_lanes v108 = x23;
                        const tb_lanes v109 = tb_lanes_select(v88, v103.part[3], v108);
                        x23 = v109;
                        const tb_lanes v110 = tb_lanes_sub_f(v109, v59.part[3]);
                        const tb_lanes v111 = tb_lanes_abs_f(v110);
                        const tb_lanes v112 = tb_lanes_mul_f(tb_lanes_bits(0x3f000000u), v111);
                        const tb_lanes v113 = tb_lanes_sub_f(tb_lanes_bits(0x3fc00000u), v112);
                        const tb_lanes v117 = tb_lanes_max_f(v113, tb_lanes_bits(0x0u));
                        const tb_lanes v118 = tb_lanes_min_f(v117, tb_lanes_bits(0x3f800000u));
                        const tb_lanes v119 = tb_lanes_abs_f(v109);
                        const tb_lanes v123 = tb_lanes_max_f(v119, tb_lanes_bits(0x0u));
                        const tb_lanes v124 = tb_lanes_min_f(v123, tb_lanes_bits(0x3f800000u));
                        const tb_lanes v125 = tb_lanes_mul_f(v118, v124);
                        const tb_lanes v126 = x24;
                        const tb_lanes v127 = tb_lanes_select(v88, v125, v126);
                        x24 = v127;
                        const tb_lanes v128 = x14;
                        const tb_lanes v129 = x15;
                        const tb_lanes v130 = x16;
                        const tb_lanes v131 = x17;
                        const tb_lanes4 v132 = tb_soft_texel(&context->slots[0], v100, v102, tb_lanes_bits(0x0u));
                        const tb_lanes v137 = tb_lanes_mul_f(v132.part[0], v127);
                        const tb_lanes v138 = tb_lanes_mul_f(v132.part[1], v127);
                        const tb_lanes v139 = tb_lanes_mul_f(v132.part[2], v127);
                        const tb_lanes v140 = tb_lanes_mul_f(v132.part[3], v127);
                        const tb_lanes v141 = tb_lanes_add_f(v128, v137);
                        const tb_lanes v142 = tb_lanes_add_f(v129, v138);
                        const tb_lanes v143 = tb_lanes_add_f(v130, v139);
                        const tb_lanes v144 = tb_lanes_add_f(v131, v140);
                        const tb_lanes v145 = tb_lanes_select(v88, v141, v128);
                        x14 = v145;
                        const tb_lanes v146 = tb_lanes_select(v88, v142, v129);
                        x15 = v146;
                        const tb_lanes v147 = tb_lanes_select(v88, v143, v130);
                        x16 = v147;
                        const tb_lanes v148 = tb_lanes_select(v88, v144, v131);
                        x17 = v148;
                        const tb_lanes v149 = x18;
                        const tb_lanes v150 = tb_lanes_add_f(v149, v127);
                        const tb_lanes v151 = tb_lanes_select(v88, v150, v149);
                        x18 = v151;
                    }
                    const tb_lanes v152 = tb_lanes_not(x77);
                    const tb_lanes v153 = tb_lanes_and(v80, v152);
                    const tb_lanes v154 = x20;
                    const tb_lanes v155 = tb_lanes_add_i(v154, tb_lanes_bits(0x1u));
                    const tb_lanes v156 = tb_lanes_select(v153, v155, v154);
                    x20 = v156;
                }
            }
            const tb_lanes v157 = tb_lanes_not(x64);
            const tb_lanes v158 = tb_lanes_and(v66, v157);
            const tb_lanes v159 = x19;
            const tb_lanes v160 = tb_lanes_add_i(v159, tb_lanes_bits(0x1u));
            const tb_lanes v161 = tb_lanes_select(v158, v160, v159);
            x19 = v161;
        }
        const tb_lanes v162 = x18;
        const tb_lanes v163 = tb_lanes_lt_f(tb_lanes_bits(0x0u), v162);
        if (tb_lanes_any(v163))
        {
            const tb_lanes v164 = x14;
            const tb_lanes v165 = x15;
            const tb_lanes v166 = x16;
            const tb_lanes v167 = x17;
            const tb_lanes v168 = tb_lanes_div_f(v164, v162);
            const tb_lanes v169 = tb_lanes_div_f(v165, v162);
            const tb_lanes v170 = tb_lanes_div_f(v166, v162);
            const tb_lanes v171 = tb_lanes_div_f(v167, v162);
            const tb_lanes v172 = x25;
            const tb_lanes v173 = tb_lanes_select(v163, v168, v172);
            x25 = v173;
            const tb_lanes v174 = x26;
            const tb_lanes v175 = tb_lanes_select(v163, v169, v174);
            x26 = v175;
            const tb_lanes v176 = x27;
            const tb_lanes v177 = tb_lanes_select(v163, v170, v176);
            x27 = v177;
            const tb_lanes v178 = x28;
            const tb_lanes v179 = tb_lanes_select(v163, v171, v178);
            x28 = v179;
        }
        const tb_lanes v180 = tb_lanes_not(v163);
        if (tb_lanes_any(v180))
        {
            const tb_lanes4 v181 = tb_soft_texel(&context->slots[0], v57, v58, tb_lanes_bits(0x0u));
            const tb_lanes v186 = x25;
            const tb_lanes v187 = tb_lanes_select(v180, v181.part[0], v186);
            x25 = v187;
            const tb_lanes v188 = x26;
            const tb_lanes v189 = tb_lanes_select(v180, v181.part[1], v188);
            x26 = v189;
            const tb_lanes v190 = x27;
            const tb_lanes v191 = tb_lanes_select(v180, v181.part[2], v190);
            x27 = v191;
            const tb_lanes v192 = x28;
            const tb_lanes v193 = tb_lanes_select(v180, v181.part[3], v192);
            x28 = v193;
        }
        const tb_lanes v194 = x25;
        const tb_lanes v195 = x26;
        const tb_lanes v196 = x27;
        const tb_lanes v197 = x28;
        out[0] = v194;
        out[1] = v195;
        out[2] = v196;
        out[3] = v197;
        in += 4;
        out += 4;
    }
}
const tb_soft_shader TB_SOFT_NAME = {
    TB_SOFT_HASH, tb_soft_run, tb_soft_inputs, 1, tb_soft_outputs, 1,
    tb_soft_slots, 2, 4, 4, true, false};
/* coverage-on */
