/* clang-format off */
/* MainPS of /Engine/Private/MotionBlurTiles.hlsl, written by badger-shaderc: do not edit (docs/shaders.md). */
/* coverage-off: which way a shader goes is its own tests' to cover */
#include "soft_shaders.h"

#define TB_SOFT_NAME tb_soft_shader_MotionBlurTiles_MainPS
#define TB_SOFT_HASH UINT64_C(0xfc4c9b58a5d898f5)

static const tb_soft_part tb_soft_inputs[] = {
    {"SV_Position", 4, false},
};
static const tb_soft_part tb_soft_outputs[] = {
    {"SV_Target", 4, false},
};
static const tb_soft_slot tb_soft_slots[] = {
    {false, 0, 0},
};
static void tb_soft_run(const tb_soft_context *context, size_t count,
                        const tb_lanes *in, tb_lanes *out)
{
    (void)context;
    (void)in;
    (void)out;
    const tb_lanes v38 = tb_soft_constant(context, 0, 8);
    const tb_lanes v39 = tb_soft_constant(context, 0, 12);
    const tb_lanes v42 = tb_soft_constant(context, 0, 4);
    const tb_lanes v43 = tb_lanes_sub_i(v42, tb_lanes_bits(0x1u));
    const tb_lanes v44 = tb_lanes_mul_i(v38, v43);
    const tb_lanes v45 = tb_lanes_mul_i(v39, v43);
    const tb_lanes v46 = tb_lanes_add_i(tb_lanes_bits(0x1u), v44);
    const tb_lanes v47 = tb_lanes_add_i(tb_lanes_bits(0x1u), v45);
    const tb_lanes v54 = tb_soft_constant(context, 0, 4);
    const tb_lanes v65 = tb_soft_constant(context, 0, 16);
    const tb_lanes v66 = tb_soft_constant(context, 0, 20);
    for (size_t at = 0; at < count; at++)
    {
        tb_lanes x14 = tb_lanes_bits(0u);
        tb_lanes x15 = tb_lanes_bits(0u);
        tb_lanes x16 = tb_lanes_bits(0u);
        tb_lanes x17 = tb_lanes_bits(0u);
        tb_lanes x18 = tb_lanes_bits(0u);
        tb_lanes x19 = tb_lanes_bits(0u);
        tb_lanes x20 = tb_lanes_bits(0u);
        tb_lanes x50 = tb_lanes_bits(0u);
        const tb_lanes v40 = tb_lanes_f_to_i(in[0]);
        const tb_lanes v41 = tb_lanes_f_to_i(in[1]);
        const tb_lanes v48 = tb_lanes_mul_i(v40, v46);
        const tb_lanes v49 = tb_lanes_mul_i(v41, v47);
        x14 = tb_lanes_bits(0x0u);
        x15 = tb_lanes_bits(0x0u);
        x16 = tb_lanes_bits(0x0u);
        x17 = tb_lanes_bits(0x0u);
        x50 = tb_lanes_bits(0u);
        for (;;)
        {
            const tb_lanes v52 = tb_lanes_not(x50);
            if (!tb_lanes_any(v52))
            {
                break;
            }
            const tb_lanes v53 = x17;
            const tb_lanes v55 = tb_lanes_lt_u(v53, v54);
            const tb_lanes v56 = tb_lanes_not(v55);
            const tb_lanes v57 = tb_lanes_and(v52, v56);
            x50 = tb_lanes_or(x50, v57);
            const tb_lanes v59 = tb_lanes_not(x50);
            const tb_lanes v60 = tb_lanes_and(v52, v59);
            if (tb_lanes_any(v60))
            {
                const tb_lanes v61 = tb_lanes_mul_i(v38, v53);
                const tb_lanes v62 = tb_lanes_mul_i(v39, v53);
                const tb_lanes v63 = tb_lanes_add_i(v48, v61);
                const tb_lanes v64 = tb_lanes_add_i(v49, v62);
                const tb_lanes v67 = tb_lanes_min_i(v63, v65);
                const tb_lanes v68 = tb_lanes_min_i(v64, v66);
                const tb_lanes4 v69 = tb_soft_texel(&context->slots[0], v67, v68, tb_lanes_bits(0x0u));
                const tb_lanes v74 = x18;
                const tb_lanes v75 = tb_lanes_select(v60, v69.part[0], v74);
                x18 = v75;
                const tb_lanes v76 = x19;
                const tb_lanes v77 = tb_lanes_select(v60, v69.part[1], v76);
                x19 = v77;
                const tb_lanes v78 = tb_lanes_mul_f(v75, v75);
                const tb_lanes v79 = tb_lanes_mul_f(v77, v77);
                const tb_lanes v80 = tb_lanes_add_f(v78, v79);
                const tb_lanes v81 = x20;
                const tb_lanes v82 = tb_lanes_select(v60, v80, v81);
                x20 = v82;
                const tb_lanes v83 = x16;
                const tb_lanes v84 = tb_lanes_lt_f(v83, v82);
                const tb_lanes v85 = tb_lanes_and(v60, v84);
                const tb_lanes v86 = tb_lanes_select(v85, v82, v83);
                x16 = v86;
                const tb_lanes v87 = x14;
                const tb_lanes v88 = tb_lanes_select(v85, v75, v87);
                x14 = v88;
                const tb_lanes v89 = x15;
                const tb_lanes v90 = tb_lanes_select(v85, v77, v89);
                x15 = v90;
            }
            const tb_lanes v92 = tb_lanes_not(x50);
            const tb_lanes v93 = tb_lanes_and(v52, v92);
            const tb_lanes v94 = x17;
            const tb_lanes v95 = tb_lanes_add_i(v94, tb_lanes_bits(0x1u));
            const tb_lanes v96 = tb_lanes_select(v93, v95, v94);
            x17 = v96;
        }
        const tb_lanes v97 = x14;
        const tb_lanes v98 = x15;
        out[0] = v97;
        out[1] = v98;
        out[2] = tb_lanes_bits(0x0u);
        out[3] = tb_lanes_bits(0x0u);
        in += 4;
        out += 4;
    }
}
const tb_soft_shader TB_SOFT_NAME = {
    TB_SOFT_HASH, tb_soft_run, tb_soft_inputs, 1, tb_soft_outputs, 1,
    tb_soft_slots, 1, 4, 4, true, false};
/* coverage-on */
