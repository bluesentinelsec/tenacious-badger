/* clang-format off */
/* MainPS of /Engine/Private/ExposureMeter.hlsl, written by badger-shaderc: do not edit (docs/shaders.md). */
/* coverage-off: which way a shader goes is its own tests' to cover */
#include "soft_shaders.h"

#define TB_SOFT_NAME tb_soft_shader_ExposureMeter_MainPS
#define TB_SOFT_HASH UINT64_C(0xf21ed03b569ada03)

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
    const tb_lanes v104 = tb_lanes_exp2_f(tb_lanes_bits(0xc1600000u));
    for (size_t at = 0; at < count; at++)
    {
        tb_lanes x13 = tb_lanes_bits(0u);
        tb_lanes x14 = tb_lanes_bits(0u);
        tb_lanes x15 = tb_lanes_bits(0u);
        tb_lanes x16 = tb_lanes_bits(0u);
        tb_lanes x17 = tb_lanes_bits(0u);
        tb_lanes x18 = tb_lanes_bits(0u);
        tb_lanes x19 = tb_lanes_bits(0u);
        tb_lanes x20 = tb_lanes_bits(0u);
        tb_lanes x21 = tb_lanes_bits(0u);
        tb_lanes x22 = tb_lanes_bits(0u);
        tb_lanes x52 = tb_lanes_bits(0u);
        const tb_lanes v50 = tb_lanes_floor_f(in[0]);
        const tb_lanes v51 = tb_lanes_floor_f(in[1]);
        x13 = tb_lanes_bits(0x0u);
        x14 = tb_lanes_bits(0x0u);
        x52 = tb_lanes_bits(0u);
        for (;;)
        {
            const tb_lanes v54 = tb_lanes_not(x52);
            if (!tb_lanes_any(v54))
            {
                break;
            }
            const tb_lanes v55 = x14;
            const tb_lanes v56 = tb_lanes_lt_u(v55, tb_lanes_bits(0x40u));
            const tb_lanes v57 = tb_lanes_not(v56);
            const tb_lanes v58 = tb_lanes_and(v54, v57);
            x52 = tb_lanes_or(x52, v58);
            const tb_lanes v60 = tb_lanes_not(x52);
            const tb_lanes v61 = tb_lanes_and(v54, v60);
            if (tb_lanes_any(v61))
            {
                const tb_lanes v62 = tb_lanes_rem_u(v55, tb_lanes_bits(0x8u));
                const tb_lanes v63 = tb_lanes_u_to_f(v62);
                const tb_lanes v64 = tb_lanes_div_u(v55, tb_lanes_bits(0x8u));
                const tb_lanes v65 = tb_lanes_u_to_f(v64);
                const tb_lanes v66 = x15;
                const tb_lanes v67 = tb_lanes_select(v61, v63, v66);
                x15 = v67;
                const tb_lanes v68 = x16;
                const tb_lanes v69 = tb_lanes_select(v61, v65, v68);
                x16 = v69;
                const tb_lanes v70 = tb_lanes_add_f(v67, tb_lanes_bits(0x3f000000u));
                const tb_lanes v71 = tb_lanes_add_f(v69, tb_lanes_bits(0x3f000000u));
                const tb_lanes v72 = tb_lanes_div_f(v70, tb_lanes_bits(0x41000000u));
                const tb_lanes v73 = tb_lanes_div_f(v71, tb_lanes_bits(0x41000000u));
                const tb_lanes v74 = tb_lanes_add_f(v50, v72);
                const tb_lanes v75 = tb_lanes_add_f(v51, v73);
                const tb_lanes v76 = tb_lanes_div_f(v74, tb_lanes_bits(0x41800000u));
                const tb_lanes v77 = tb_lanes_div_f(v75, tb_lanes_bits(0x41800000u));
                const tb_lanes v78 = x17;
                const tb_lanes v79 = tb_lanes_select(v61, v76, v78);
                x17 = v79;
                const tb_lanes v80 = x18;
                const tb_lanes v81 = tb_lanes_select(v61, v77, v80);
                x18 = v81;
                const tb_lanes4 v82 = tb_soft_sample_level(&context->slots[0], &context->slots[1], v79, v81, tb_lanes_bits(0x0u));
                const tb_lanes v87 = tb_lanes_max_f(v82.part[0], tb_lanes_bits(0x0u));
                const tb_lanes v88 = tb_lanes_max_f(v82.part[1], tb_lanes_bits(0x0u));
                const tb_lanes v89 = tb_lanes_max_f(v82.part[2], tb_lanes_bits(0x0u));
                const tb_lanes v90 = x19;
                const tb_lanes v91 = tb_lanes_select(v61, v87, v90);
                x19 = v91;
                const tb_lanes v92 = x20;
                const tb_lanes v93 = tb_lanes_select(v61, v88, v92);
                x20 = v93;
                const tb_lanes v94 = x21;
                const tb_lanes v95 = tb_lanes_select(v61, v89, v94);
                x21 = v95;
                const tb_lanes v96 = tb_lanes_mul_f(v91, tb_lanes_bits(0x3e59b3d0u));
                const tb_lanes v97 = tb_lanes_mul_f(v93, tb_lanes_bits(0x3f371759u));
                const tb_lanes v98 = tb_lanes_add_f(v96, v97);
                const tb_lanes v99 = tb_lanes_mul_f(v95, tb_lanes_bits(0x3d93dd98u));
                const tb_lanes v100 = tb_lanes_add_f(v98, v99);
                const tb_lanes v101 = x22;
                const tb_lanes v102 = tb_lanes_select(v61, v100, v101);
                x22 = v102;
                const tb_lanes v103 = x13;
                const tb_lanes v105 = tb_lanes_max_f(v102, v104);
                const tb_lanes v106 = tb_lanes_log2_f(v105);
                const tb_lanes v107 = tb_lanes_add_f(v103, v106);
                const tb_lanes v108 = tb_lanes_select(v61, v107, v103);
                x13 = v108;
            }
            const tb_lanes v109 = tb_lanes_not(x52);
            const tb_lanes v110 = tb_lanes_and(v54, v109);
            const tb_lanes v111 = x14;
            const tb_lanes v112 = tb_lanes_add_i(v111, tb_lanes_bits(0x1u));
            const tb_lanes v113 = tb_lanes_select(v110, v112, v111);
            x14 = v113;
        }
        const tb_lanes v114 = x13;
        const tb_lanes v115 = tb_lanes_div_f(v114, tb_lanes_bits(0x42800000u));
        out[0] = v115;
        out[1] = tb_lanes_bits(0x0u);
        out[2] = tb_lanes_bits(0x0u);
        out[3] = tb_lanes_bits(0x3f800000u);
        in += 4;
        out += 4;
    }
}
const tb_soft_shader TB_SOFT_NAME = {
    TB_SOFT_HASH, tb_soft_run, tb_soft_inputs, 1, tb_soft_outputs, 1,
    tb_soft_slots, 2, 4, 4, true, false};
/* coverage-on */
