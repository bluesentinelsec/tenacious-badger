/* clang-format off */
/* ControlPS of /Game/SoftTest.hlsl, written by badger-shaderc: do not edit (docs/shaders.md). */
/* coverage-off: which way a shader goes is its own tests' to cover */
#include "soft_shaders.h"

#define TB_SOFT_NAME tb_soft_shader_SoftTest_ControlPS
#define TB_SOFT_HASH UINT64_C(0x3cf98fd01b38874c)

static const tb_soft_part tb_soft_inputs[] = {
    {"SV_Position", 4, false},
    {"TEXCOORD0", 4, false},
    {"TEXCOORD1", 4, true},
};
static const tb_soft_part tb_soft_outputs[] = {
    {"SV_Target", 4, false},
};
static void tb_soft_run(const tb_soft_context *context, size_t count,
                        const tb_lanes *in, tb_lanes *out)
{
    (void)context;
    (void)in;
    (void)out;
    for (size_t at = 0; at < count; at++)
    {
        tb_lanes x25 = tb_lanes_bits(0u);
        tb_lanes x26 = tb_lanes_bits(0u);
        tb_lanes x27 = tb_lanes_bits(0u);
        tb_lanes x28 = tb_lanes_bits(0u);
        tb_lanes x29 = tb_lanes_bits(0u);
        tb_lanes x30 = tb_lanes_bits(0u);
        tb_lanes x31 = tb_lanes_bits(0u);
        tb_lanes x32 = tb_lanes_bits(0u);
        tb_lanes x33 = tb_lanes_bits(0u);
        tb_lanes x34 = tb_lanes_bits(0u);
        tb_lanes x35 = tb_lanes_bits(0u);
        tb_lanes x84 = tb_lanes_bits(0u);
        tb_lanes x85 = tb_lanes_bits(0u);
        tb_lanes x123 = tb_lanes_bits(0u);
        x35 = tb_lanes_bits(0u);
        x25 = tb_lanes_bits(0x0u);
        x26 = tb_lanes_bits(0x0u);
        x27 = tb_lanes_bits(0x0u);
        x28 = tb_lanes_bits(0x0u);
        const tb_lanes v57 = tb_lanes_eq_i(in[8], tb_lanes_bits(0x0u));
        if (tb_lanes_any(v57))
        {
            const tb_lanes v58 = x31;
            const tb_lanes v59 = tb_lanes_select(v57, tb_lanes_bits(0x42c80000u), v58);
            x31 = v59;
            const tb_lanes v60 = x32;
            const tb_lanes v61 = tb_lanes_select(v57, tb_lanes_bits(0x43480000u), v60);
            x32 = v61;
            const tb_lanes v62 = x33;
            const tb_lanes v63 = tb_lanes_select(v57, tb_lanes_bits(0x43960000u), v62);
            x33 = v63;
            const tb_lanes v64 = x34;
            const tb_lanes v65 = tb_lanes_select(v57, tb_lanes_bits(0x43c80000u), v64);
            x34 = v65;
            x35 = tb_lanes_or(x35, v57);
        }
        const tb_lanes v67 = tb_lanes_not(x35);
        if (tb_lanes_any(v67))
        {
            const tb_lanes v68 = tb_lanes_lt_f(tb_lanes_bits(0x40000000u), in[4]);
            const tb_lanes v69 = tb_lanes_and(v67, v68);
            if (tb_lanes_any(v69))
            {
                const tb_lanes v70 = tb_lanes_select(v69, tb_lanes_bits(0x3f800000u), tb_lanes_bits(0x0u));
                x25 = v70;
                const tb_lanes v71 = tb_lanes_lt_f(tb_lanes_bits(0x40400000u), in[4]);
                const tb_lanes v72 = tb_lanes_and(v69, v71);
                const tb_lanes v73 = tb_lanes_add_f(v70, tb_lanes_bits(0x41200000u));
                const tb_lanes v74 = tb_lanes_select(v72, v73, v70);
                x25 = v74;
                const tb_lanes v75 = tb_lanes_not(v71);
                const tb_lanes v76 = tb_lanes_and(v69, v75);
                const tb_lanes v77 = tb_lanes_select(v76, tb_lanes_bits(0x40a00000u), tb_lanes_bits(0x0u));
                x26 = v77;
            }
            const tb_lanes v78 = tb_lanes_not(v68);
            const tb_lanes v79 = tb_lanes_and(v67, v78);
            const tb_lanes v80 = x25;
            const tb_lanes v81 = tb_lanes_select(v79, tb_lanes_bits(0xbf800000u), v80);
            x25 = v81;
            const tb_lanes v82 = x29;
            const tb_lanes v83 = tb_lanes_select(v67, tb_lanes_bits(0x0u), v82);
            x29 = v83;
            x84 = tb_lanes_bits(0u);
            for (;;)
            {
                const tb_lanes v86 = tb_lanes_not(x84);
                const tb_lanes v87 = tb_lanes_and(v67, v86);
                const tb_lanes v88 = tb_lanes_not(x35);
                const tb_lanes v89 = tb_lanes_and(v87, v88);
                if (!tb_lanes_any(v89))
                {
                    break;
                }
                x85 = tb_lanes_bits(0u);
                const tb_lanes v90 = x29;
                const tb_lanes v91 = tb_lanes_lt_u(v90, tb_lanes_bits(0x8u));
                const tb_lanes v92 = tb_lanes_not(v91);
                const tb_lanes v93 = tb_lanes_and(v89, v92);
                x84 = tb_lanes_or(x84, v93);
                const tb_lanes v95 = tb_lanes_not(x84);
                const tb_lanes v96 = tb_lanes_and(v89, v95);
                if (tb_lanes_any(v96))
                {
                    const tb_lanes v97 = tb_lanes_eq_i(v90, in[8]);
                    const tb_lanes v98 = tb_lanes_and(v96, v97);
                    x84 = tb_lanes_or(x84, v98);
                    const tb_lanes v100 = tb_lanes_not(x84);
                    const tb_lanes v101 = tb_lanes_and(v96, v100);
                    if (tb_lanes_any(v101))
                    {
                        const tb_lanes v102 = tb_lanes_and(v90, tb_lanes_bits(0x1u));
                        const tb_lanes v103 = tb_lanes_ne_i(v102, tb_lanes_bits(0x0u));
                        const tb_lanes v104 = tb_lanes_and(v101, v103);
                        x85 = tb_lanes_or(x85, v104);
                        const tb_lanes v106 = tb_lanes_not(x85);
                        const tb_lanes v107 = tb_lanes_and(v101, v106);
                        const tb_lanes v110 = x27;
                        const tb_lanes v112 = tb_lanes_add_f(v110, tb_lanes_bits(0x3f800000u));
                        const tb_lanes v113 = tb_lanes_select(v107, v112, v110);
                        x27 = v113;
                    }
                }
                const tb_lanes v114 = tb_lanes_not(x84);
                const tb_lanes v115 = tb_lanes_and(v89, v114);
                const tb_lanes v116 = tb_lanes_not(x35);
                const tb_lanes v117 = tb_lanes_and(v115, v116);
                const tb_lanes v118 = x29;
                const tb_lanes v119 = tb_lanes_add_i(v118, tb_lanes_bits(0x1u));
                const tb_lanes v120 = tb_lanes_select(v117, v119, v118);
                x29 = v120;
            }
            const tb_lanes v121 = x30;
            const tb_lanes v122 = tb_lanes_select(v67, in[9], v121);
            x30 = v122;
            x123 = tb_lanes_bits(0u);
            for (;;)
            {
                const tb_lanes v125 = tb_lanes_not(x123);
                const tb_lanes v126 = tb_lanes_and(v67, v125);
                const tb_lanes v127 = tb_lanes_not(x35);
                const tb_lanes v128 = tb_lanes_and(v126, v127);
                if (!tb_lanes_any(v128))
                {
                    break;
                }
                const tb_lanes v129 = x30;
                const tb_lanes v130 = tb_lanes_ne_i(v129, tb_lanes_bits(0x0u));
                const tb_lanes v131 = tb_lanes_not(v130);
                const tb_lanes v132 = tb_lanes_and(v128, v131);
                x123 = tb_lanes_or(x123, v132);
                const tb_lanes v134 = tb_lanes_not(x123);
                const tb_lanes v135 = tb_lanes_and(v128, v134);
                const tb_lanes v136 = tb_lanes_shift_right_u(v129, tb_lanes_bits(0x1u));
                const tb_lanes v137 = tb_lanes_select(v135, v136, v129);
                x30 = v137;
                const tb_lanes v141 = x28;
                const tb_lanes v142 = tb_lanes_add_f(v141, tb_lanes_bits(0x3f800000u));
                const tb_lanes v143 = tb_lanes_select(v135, v142, v141);
                x28 = v143;
            }
            const tb_lanes v148 = x25;
            const tb_lanes v149 = x26;
            const tb_lanes v150 = x27;
            const tb_lanes v151 = x28;
            const tb_lanes v152 = x31;
            const tb_lanes v153 = tb_lanes_select(v67, v148, v152);
            x31 = v153;
            const tb_lanes v154 = x32;
            const tb_lanes v155 = tb_lanes_select(v67, v149, v154);
            x32 = v155;
            const tb_lanes v156 = x33;
            const tb_lanes v157 = tb_lanes_select(v67, v150, v156);
            x33 = v157;
            const tb_lanes v158 = x34;
            const tb_lanes v159 = tb_lanes_select(v67, v151, v158);
            x34 = v159;
            x35 = tb_lanes_or(x35, v67);
        }
        const tb_lanes v160 = x31;
        const tb_lanes v161 = x32;
        const tb_lanes v162 = x33;
        const tb_lanes v163 = x34;
        out[0] = v160;
        out[1] = v161;
        out[2] = v162;
        out[3] = v163;
        in += 12;
        out += 4;
    }
}
const tb_soft_shader TB_SOFT_NAME = {
    TB_SOFT_HASH, tb_soft_run, tb_soft_inputs, 3, tb_soft_outputs, 1,
    NULL, 0, 12, 4, true, false};
/* coverage-on */
