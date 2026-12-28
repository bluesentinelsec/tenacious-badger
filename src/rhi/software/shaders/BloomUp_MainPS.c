/* clang-format off */
/* MainPS of /Engine/Private/BloomUp.hlsl, written by badger-shaderc: do not edit (docs/shaders.md). */
/* coverage-off: which way a shader goes is its own tests' to cover */
#include "soft_shaders.h"

#define TB_SOFT_NAME tb_soft_shader_BloomUp_MainPS
#define TB_SOFT_HASH UINT64_C(0x47374b5586fdc043)

static const tb_soft_part tb_soft_inputs[] = {
    {"SV_Position", 4, false},
};
static const tb_soft_part tb_soft_outputs[] = {
    {"SV_Target", 4, false},
};
static const tb_soft_slot tb_soft_slots[] = {
    {false, 0, 0},
    {true, 0, 4},
};
static void tb_soft_run(const tb_soft_context *context, size_t count,
                        const tb_lanes *in, tb_lanes *out)
{
    (void)context;
    (void)in;
    (void)out;
    const tb_lanes v40 = tb_soft_constant(context, 0, 16);
    const tb_lanes v41 = tb_soft_constant(context, 0, 20);
    const tb_lanes v82 = tb_soft_constant(context, 0, 8);
    const tb_lanes v83 = tb_soft_constant(context, 0, 12);
    const tb_lanes v118 = tb_soft_constant(context, 0, 28);
    for (size_t at = 0; at < count; at++)
    {
        tb_lanes x13 = tb_lanes_bits(0u);
        tb_lanes x14 = tb_lanes_bits(0u);
        tb_lanes x15 = tb_lanes_bits(0u);
        tb_lanes x16 = tb_lanes_bits(0u);
        tb_lanes x17 = tb_lanes_bits(0u);
        tb_lanes x18 = tb_lanes_bits(0u);
        tb_lanes x44 = tb_lanes_bits(0u);
        tb_lanes x57 = tb_lanes_bits(0u);
        const tb_lanes v42 = tb_lanes_mul_f(in[0], v40);
        const tb_lanes v43 = tb_lanes_mul_f(in[1], v41);
        x13 = tb_lanes_bits(0x0u);
        x14 = tb_lanes_bits(0x0u);
        x15 = tb_lanes_bits(0x0u);
        x16 = tb_lanes_bits(0xffffffffu);
        x44 = tb_lanes_bits(0u);
        for (;;)
        {
            const tb_lanes v46 = tb_lanes_not(x44);
            if (!tb_lanes_any(v46))
            {
                break;
            }
            const tb_lanes v47 = x16;
            const tb_lanes v48 = tb_lanes_lt_i(tb_lanes_bits(0x1u), v47);
            const tb_lanes v49 = tb_lanes_not(v48);
            const tb_lanes v50 = tb_lanes_not(v49);
            const tb_lanes v51 = tb_lanes_and(v46, v50);
            x44 = tb_lanes_or(x44, v51);
            const tb_lanes v53 = tb_lanes_not(x44);
            const tb_lanes v54 = tb_lanes_and(v46, v53);
            if (tb_lanes_any(v54))
            {
                const tb_lanes v55 = x17;
                const tb_lanes v56 = tb_lanes_select(v54, tb_lanes_bits(0xffffffffu), v55);
                x17 = v56;
                x57 = tb_lanes_bits(0u);
                for (;;)
                {
                    const tb_lanes v59 = tb_lanes_not(x57);
                    const tb_lanes v60 = tb_lanes_and(v54, v59);
                    if (!tb_lanes_any(v60))
                    {
                        break;
                    }
                    const tb_lanes v61 = x17;
                    const tb_lanes v62 = tb_lanes_lt_i(tb_lanes_bits(0x1u), v61);
                    const tb_lanes v63 = tb_lanes_not(v62);
                    const tb_lanes v64 = tb_lanes_not(v63);
                    const tb_lanes v65 = tb_lanes_and(v60, v64);
                    x57 = tb_lanes_or(x57, v65);
                    const tb_lanes v67 = tb_lanes_not(x57);
                    const tb_lanes v68 = tb_lanes_and(v60, v67);
                    if (tb_lanes_any(v68))
                    {
                        const tb_lanes v69 = tb_lanes_abs_i(v61);
                        const tb_lanes v70 = tb_lanes_sub_i(tb_lanes_bits(0x2u), v69);
                        const tb_lanes v71 = tb_lanes_abs_i(v47);
                        const tb_lanes v72 = tb_lanes_sub_i(tb_lanes_bits(0x2u), v71);
                        const tb_lanes v73 = tb_lanes_mul_i(v70, v72);
                        const tb_lanes v74 = tb_lanes_i_to_f(v73);
                        const tb_lanes v75 = x18;
                        const tb_lanes v76 = tb_lanes_select(v68, v74, v75);
                        x18 = v76;
                        const tb_lanes v77 = x13;
                        const tb_lanes v78 = x14;
                        const tb_lanes v79 = x15;
                        const tb_lanes v80 = tb_lanes_i_to_f(v61);
                        const tb_lanes v81 = tb_lanes_i_to_f(v47);
                        const tb_lanes v84 = tb_lanes_mul_f(v80, v82);
                        const tb_lanes v85 = tb_lanes_mul_f(v81, v83);
                        const tb_lanes v86 = tb_lanes_add_f(v42, v84);
                        const tb_lanes v87 = tb_lanes_add_f(v43, v85);
                        const tb_lanes4 v88 = tb_soft_sample_level(&context->slots[0], &context->slots[1], v86, v87, tb_lanes_bits(0x0u));
                        const tb_lanes v93 = tb_lanes_mul_f(v88.part[0], v76);
                        const tb_lanes v94 = tb_lanes_mul_f(v88.part[1], v76);
                        const tb_lanes v95 = tb_lanes_mul_f(v88.part[2], v76);
                        const tb_lanes v96 = tb_lanes_add_f(v77, v93);
                        const tb_lanes v97 = tb_lanes_add_f(v78, v94);
                        const tb_lanes v98 = tb_lanes_add_f(v79, v95);
                        const tb_lanes v99 = tb_lanes_select(v68, v96, v77);
                        x13 = v99;
                        const tb_lanes v100 = tb_lanes_select(v68, v97, v78);
                        x14 = v100;
                        const tb_lanes v101 = tb_lanes_select(v68, v98, v79);
                        x15 = v101;
                    }
                    const tb_lanes v102 = tb_lanes_not(x57);
                    const tb_lanes v103 = tb_lanes_and(v60, v102);
                    const tb_lanes v104 = x17;
                    const tb_lanes v105 = tb_lanes_add_i(v104, tb_lanes_bits(0x1u));
                    const tb_lanes v106 = tb_lanes_select(v103, v105, v104);
                    x17 = v106;
                }
            }
            const tb_lanes v107 = tb_lanes_not(x44);
            const tb_lanes v108 = tb_lanes_and(v46, v107);
            const tb_lanes v109 = x16;
            const tb_lanes v110 = tb_lanes_add_i(v109, tb_lanes_bits(0x1u));
            const tb_lanes v111 = tb_lanes_select(v108, v110, v109);
            x16 = v111;
        }
        const tb_lanes v112 = x13;
        const tb_lanes v113 = x14;
        const tb_lanes v114 = x15;
        const tb_lanes v115 = tb_lanes_div_f(v112, tb_lanes_bits(0x41800000u));
        const tb_lanes v116 = tb_lanes_div_f(v113, tb_lanes_bits(0x41800000u));
        const tb_lanes v117 = tb_lanes_div_f(v114, tb_lanes_bits(0x41800000u));
        out[0] = v115;
        out[1] = v116;
        out[2] = v117;
        out[3] = v118;
        in += 4;
        out += 4;
    }
}
const tb_soft_shader TB_SOFT_NAME = {
    TB_SOFT_HASH, tb_soft_run, tb_soft_inputs, 1, tb_soft_outputs, 1,
    tb_soft_slots, 2, 4, 4, true, false};
/* coverage-on */
