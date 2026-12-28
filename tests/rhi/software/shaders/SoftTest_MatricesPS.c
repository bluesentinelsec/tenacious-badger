/* clang-format off */
/* MatricesPS of /Game/SoftTest.hlsl, written by badger-shaderc: do not edit (docs/shaders.md). */
/* coverage-off: which way a shader goes is its own tests' to cover */
#include "soft_shaders.h"

#define TB_SOFT_NAME tb_soft_shader_SoftTest_MatricesPS
#define TB_SOFT_HASH UINT64_C(0xa8dcb026ca667e14)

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
    const tb_lanes v52 = tb_soft_constant(context, 1, 0);
    const tb_lanes v53 = tb_soft_constant(context, 1, 16);
    const tb_lanes v54 = tb_soft_constant(context, 1, 32);
    const tb_lanes v55 = tb_soft_constant(context, 1, 48);
    const tb_lanes v56 = tb_soft_constant(context, 1, 4);
    const tb_lanes v57 = tb_soft_constant(context, 1, 20);
    const tb_lanes v58 = tb_soft_constant(context, 1, 36);
    const tb_lanes v59 = tb_soft_constant(context, 1, 52);
    const tb_lanes v60 = tb_soft_constant(context, 1, 8);
    const tb_lanes v61 = tb_soft_constant(context, 1, 24);
    const tb_lanes v62 = tb_soft_constant(context, 1, 40);
    const tb_lanes v63 = tb_soft_constant(context, 1, 56);
    const tb_lanes v64 = tb_soft_constant(context, 1, 12);
    const tb_lanes v65 = tb_soft_constant(context, 1, 28);
    const tb_lanes v66 = tb_soft_constant(context, 1, 44);
    const tb_lanes v67 = tb_soft_constant(context, 1, 60);
    const tb_lanes v96 = tb_soft_constant(context, 1, 64);
    const tb_lanes v97 = tb_soft_constant(context, 1, 68);
    const tb_lanes v98 = tb_soft_constant(context, 1, 72);
    const tb_lanes v99 = tb_soft_constant(context, 1, 76);
    const tb_lanes v100 = tb_soft_constant(context, 1, 80);
    const tb_lanes v101 = tb_soft_constant(context, 1, 84);
    const tb_lanes v102 = tb_soft_constant(context, 1, 88);
    const tb_lanes v103 = tb_soft_constant(context, 1, 92);
    const tb_lanes v104 = tb_soft_constant(context, 1, 96);
    const tb_lanes v105 = tb_soft_constant(context, 1, 100);
    const tb_lanes v106 = tb_soft_constant(context, 1, 104);
    const tb_lanes v107 = tb_soft_constant(context, 1, 108);
    const tb_lanes v108 = tb_soft_constant(context, 1, 112);
    const tb_lanes v109 = tb_soft_constant(context, 1, 116);
    const tb_lanes v110 = tb_soft_constant(context, 1, 120);
    const tb_lanes v111 = tb_soft_constant(context, 1, 124);
    const tb_lanes v140 = tb_soft_constant(context, 1, 0);
    const tb_lanes v141 = tb_soft_constant(context, 1, 16);
    const tb_lanes v142 = tb_soft_constant(context, 1, 32);
    const tb_lanes v144 = tb_soft_constant(context, 1, 4);
    const tb_lanes v145 = tb_soft_constant(context, 1, 20);
    const tb_lanes v146 = tb_soft_constant(context, 1, 36);
    const tb_lanes v148 = tb_soft_constant(context, 1, 8);
    const tb_lanes v149 = tb_soft_constant(context, 1, 24);
    const tb_lanes v150 = tb_soft_constant(context, 1, 40);
    const tb_lanes v164 = tb_lanes_mul_f(v140, tb_lanes_bits(0x3f800000u));
    const tb_lanes v165 = tb_lanes_mul_f(v141, tb_lanes_bits(0x0u));
    const tb_lanes v166 = tb_lanes_add_f(v164, v165);
    const tb_lanes v167 = tb_lanes_mul_f(v142, tb_lanes_bits(0x0u));
    const tb_lanes v168 = tb_lanes_add_f(v166, v167);
    const tb_lanes v169 = tb_lanes_mul_f(v144, tb_lanes_bits(0x3f800000u));
    const tb_lanes v170 = tb_lanes_mul_f(v145, tb_lanes_bits(0x0u));
    const tb_lanes v171 = tb_lanes_add_f(v169, v170);
    const tb_lanes v172 = tb_lanes_mul_f(v146, tb_lanes_bits(0x0u));
    const tb_lanes v173 = tb_lanes_add_f(v171, v172);
    const tb_lanes v174 = tb_lanes_mul_f(v148, tb_lanes_bits(0x3f800000u));
    const tb_lanes v175 = tb_lanes_mul_f(v149, tb_lanes_bits(0x0u));
    const tb_lanes v176 = tb_lanes_add_f(v174, v175);
    const tb_lanes v177 = tb_lanes_mul_f(v150, tb_lanes_bits(0x0u));
    const tb_lanes v178 = tb_lanes_add_f(v176, v177);
    const tb_lanes v179 = tb_lanes_mul_f(v168, tb_lanes_bits(0x461c4000u));
    const tb_lanes v180 = tb_lanes_mul_f(v173, tb_lanes_bits(0x461c4000u));
    const tb_lanes v181 = tb_lanes_mul_f(v178, tb_lanes_bits(0x461c4000u));
    const tb_lanes v182 = tb_lanes_mul_f(tb_lanes_bits(0x0u), tb_lanes_bits(0x461c4000u));
    for (size_t at = 0; at < count; at++)
    {
        const tb_lanes v68 = tb_lanes_mul_f(v52, in[4]);
        const tb_lanes v69 = tb_lanes_mul_f(v53, in[5]);
        const tb_lanes v70 = tb_lanes_add_f(v68, v69);
        const tb_lanes v71 = tb_lanes_mul_f(v54, in[6]);
        const tb_lanes v72 = tb_lanes_add_f(v70, v71);
        const tb_lanes v73 = tb_lanes_mul_f(v55, in[7]);
        const tb_lanes v74 = tb_lanes_add_f(v72, v73);
        const tb_lanes v75 = tb_lanes_mul_f(v56, in[4]);
        const tb_lanes v76 = tb_lanes_mul_f(v57, in[5]);
        const tb_lanes v77 = tb_lanes_add_f(v75, v76);
        const tb_lanes v78 = tb_lanes_mul_f(v58, in[6]);
        const tb_lanes v79 = tb_lanes_add_f(v77, v78);
        const tb_lanes v80 = tb_lanes_mul_f(v59, in[7]);
        const tb_lanes v81 = tb_lanes_add_f(v79, v80);
        const tb_lanes v82 = tb_lanes_mul_f(v60, in[4]);
        const tb_lanes v83 = tb_lanes_mul_f(v61, in[5]);
        const tb_lanes v84 = tb_lanes_add_f(v82, v83);
        const tb_lanes v85 = tb_lanes_mul_f(v62, in[6]);
        const tb_lanes v86 = tb_lanes_add_f(v84, v85);
        const tb_lanes v87 = tb_lanes_mul_f(v63, in[7]);
        const tb_lanes v88 = tb_lanes_add_f(v86, v87);
        const tb_lanes v89 = tb_lanes_mul_f(v64, in[4]);
        const tb_lanes v90 = tb_lanes_mul_f(v65, in[5]);
        const tb_lanes v91 = tb_lanes_add_f(v89, v90);
        const tb_lanes v92 = tb_lanes_mul_f(v66, in[6]);
        const tb_lanes v93 = tb_lanes_add_f(v91, v92);
        const tb_lanes v94 = tb_lanes_mul_f(v67, in[7]);
        const tb_lanes v95 = tb_lanes_add_f(v93, v94);
        const tb_lanes v112 = tb_lanes_mul_f(in[4], v96);
        const tb_lanes v113 = tb_lanes_mul_f(in[5], v100);
        const tb_lanes v114 = tb_lanes_add_f(v112, v113);
        const tb_lanes v115 = tb_lanes_mul_f(in[6], v104);
        const tb_lanes v116 = tb_lanes_add_f(v114, v115);
        const tb_lanes v117 = tb_lanes_mul_f(in[7], v108);
        const tb_lanes v118 = tb_lanes_add_f(v116, v117);
        const tb_lanes v119 = tb_lanes_mul_f(in[4], v97);
        const tb_lanes v120 = tb_lanes_mul_f(in[5], v101);
        const tb_lanes v121 = tb_lanes_add_f(v119, v120);
        const tb_lanes v122 = tb_lanes_mul_f(in[6], v105);
        const tb_lanes v123 = tb_lanes_add_f(v121, v122);
        const tb_lanes v124 = tb_lanes_mul_f(in[7], v109);
        const tb_lanes v125 = tb_lanes_add_f(v123, v124);
        const tb_lanes v126 = tb_lanes_mul_f(in[4], v98);
        const tb_lanes v127 = tb_lanes_mul_f(in[5], v102);
        const tb_lanes v128 = tb_lanes_add_f(v126, v127);
        const tb_lanes v129 = tb_lanes_mul_f(in[6], v106);
        const tb_lanes v130 = tb_lanes_add_f(v128, v129);
        const tb_lanes v131 = tb_lanes_mul_f(in[7], v110);
        const tb_lanes v132 = tb_lanes_add_f(v130, v131);
        const tb_lanes v133 = tb_lanes_mul_f(in[4], v99);
        const tb_lanes v134 = tb_lanes_mul_f(in[5], v103);
        const tb_lanes v135 = tb_lanes_add_f(v133, v134);
        const tb_lanes v136 = tb_lanes_mul_f(in[6], v107);
        const tb_lanes v137 = tb_lanes_add_f(v135, v136);
        const tb_lanes v138 = tb_lanes_mul_f(in[7], v111);
        const tb_lanes v139 = tb_lanes_add_f(v137, v138);
        const tb_lanes v156 = tb_lanes_mul_f(v118, tb_lanes_bits(0x42c80000u));
        const tb_lanes v157 = tb_lanes_mul_f(v125, tb_lanes_bits(0x42c80000u));
        const tb_lanes v158 = tb_lanes_mul_f(v132, tb_lanes_bits(0x42c80000u));
        const tb_lanes v159 = tb_lanes_mul_f(v139, tb_lanes_bits(0x42c80000u));
        const tb_lanes v160 = tb_lanes_add_f(v74, v156);
        const tb_lanes v161 = tb_lanes_add_f(v81, v157);
        const tb_lanes v162 = tb_lanes_add_f(v88, v158);
        const tb_lanes v163 = tb_lanes_add_f(v95, v159);
        const tb_lanes v183 = tb_lanes_add_f(v160, v179);
        const tb_lanes v184 = tb_lanes_add_f(v161, v180);
        const tb_lanes v185 = tb_lanes_add_f(v162, v181);
        const tb_lanes v186 = tb_lanes_add_f(v163, v182);
        out[0] = v183;
        out[1] = v184;
        out[2] = v185;
        out[3] = v186;
        in += 12;
        out += 4;
    }
}
const tb_soft_shader TB_SOFT_NAME = {
    TB_SOFT_HASH, tb_soft_run, tb_soft_inputs, 3, tb_soft_outputs, 1,
    NULL, 0, 12, 4, true, false};
/* coverage-on */
