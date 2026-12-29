/* clang-format off */
/* ValuesPS of /Game/SoftTest.hlsl, written by badger-shaderc: do not edit (docs/shaders.md). */
/* coverage-off: which way a shader goes is its own tests' to cover */
#include "soft_shaders.h"

#define TB_SOFT_NAME tb_soft_shader_SoftTest_ValuesPS
#define TB_SOFT_HASH UINT64_C(0xa64b8fd725d43633)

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
        tb_lanes x0[3] = {0};
        tb_lanes x29[4] = {0};
        tb_lanes x35 = tb_lanes_bits(0u);
        tb_lanes x36 = tb_lanes_bits(0u);
        tb_lanes x71 = tb_lanes_bits(0u);
        tb_lanes x99 = tb_lanes_bits(0u);
        tb_lanes x100 = tb_lanes_bits(0u);
        x0[0] = tb_lanes_bits(0x3f000000u);
        x0[1] = tb_lanes_bits(0x3e800000u);
        x0[2] = tb_lanes_bits(0x3e000000u);
        x29[0] = tb_lanes_bits(0x0u);
        x29[1] = tb_lanes_bits(0x0u);
        x29[2] = tb_lanes_bits(0x0u);
        x29[3] = tb_lanes_bits(0x0u);
        const tb_lanes v53 = tb_lanes_and(in[8], tb_lanes_bits(0x3u));
        const tb_lanes v55 = tb_lanes_min_u(v53, tb_lanes_bits(0x3u));
        const tb_lanes v57 = tb_lanes_mul_i(v55, tb_lanes_bits(0x1u));
        tb_lanes_put(x29 + 0, 4u, v57, tb_lanes_bits(0xffffffffu), in[4]);
        const tb_lanes v68 = tb_lanes_mul_f(in[4], tb_lanes_bits(0x40000000u));
        const tb_lanes v69 = tb_lanes_mul_f(in[4], tb_lanes_bits(0x40400000u));
        x36 = tb_lanes_bits(0x3f800000u);
        x71 = tb_lanes_bits(0u);
        const tb_lanes v74 = tb_lanes_lt_f(in[5], tb_lanes_bits(0x0u));
        const tb_lanes v75 = x35;
        const tb_lanes v76 = tb_lanes_select(v74, tb_lanes_bits(0xbf800000u), v75);
        x35 = v76;
        x71 = tb_lanes_or(x71, v74);
        const tb_lanes v78 = tb_lanes_not(x71);
        const tb_lanes v79 = tb_lanes_floor_f(in[5]);
        const tb_lanes v80 = x35;
        const tb_lanes v81 = tb_lanes_select(v78, v79, v80);
        x35 = v81;
        const tb_lanes v82 = tb_lanes_sub_f(in[5], v81);
        const tb_lanes v83 = tb_lanes_add_f(tb_lanes_bits(0x3f800000u), v82);
        const tb_lanes v84 = tb_lanes_select(v78, v83, tb_lanes_bits(0x3f800000u));
        x36 = v84;
        const tb_lanes v85 = x35;
        const tb_lanes v86 = x36;
        const tb_lanes v87 = x29[1];
        const tb_lanes v88 = tb_lanes_min_u(in[8], tb_lanes_bits(0x2u));
        const tb_lanes v90 = tb_lanes_min_u(v88, tb_lanes_bits(0x2u));
        const tb_lanes v92 = tb_lanes_mul_i(v90, tb_lanes_bits(0x1u));
        const tb_lanes v93 = tb_lanes_pick(x0 + 0, 3u, v92);
        const tb_lanes v94 = tb_lanes_add_f(v87, v93);
        const tb_lanes v95 = tb_lanes_add_f(in[4], v68);
        const tb_lanes v96 = tb_lanes_add_f(v95, v69);
        const tb_lanes v97 = tb_lanes_add_f(v85, v86);
        x100 = tb_lanes_bits(0u);
        const tb_lanes v104 = tb_lanes_lt_f(tb_lanes_bits(0x40000000u), in[4]);
        const tb_lanes v105 = tb_lanes_mul_f(in[4], tb_lanes_bits(0x41200000u));
        const tb_lanes v106 = x99;
        const tb_lanes v107 = tb_lanes_select(v104, v105, v106);
        x99 = v107;
        x100 = tb_lanes_or(x100, v104);
        const tb_lanes v109 = tb_lanes_not(x100);
        const tb_lanes v110 = tb_lanes_add_f(in[4], tb_lanes_bits(0x3f800000u));
        const tb_lanes v111 = tb_lanes_select(v109, v110, in[4]);
        const tb_lanes v112 = x99;
        const tb_lanes v113 = tb_lanes_select(v109, v111, v112);
        x99 = v113;
        x100 = tb_lanes_or(x100, v109);
        const tb_lanes v114 = x99;
        out[0] = v94;
        out[1] = v96;
        out[2] = v97;
        out[3] = v114;
        in += 12;
        out += 4;
    }
}
const tb_soft_shader TB_SOFT_NAME = {
    TB_SOFT_HASH, tb_soft_run, tb_soft_inputs, 3, tb_soft_outputs, 1,
    NULL, 0, 12, 4, true, false};
/* coverage-on */
