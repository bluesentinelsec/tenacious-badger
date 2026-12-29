/* clang-format off */
/* MainPS of /Engine/Private/MotionBlurNear.hlsl, written by badger-shaderc: do not edit (docs/shaders.md). */
/* coverage-off: which way a shader goes is its own tests' to cover */
#include "soft_shaders.h"

#define TB_SOFT_NAME tb_soft_shader_MotionBlurNear_MainPS
#define TB_SOFT_HASH UINT64_C(0x6509f204797deb0e)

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
    const tb_lanes v69 = tb_soft_constant(context, 0, 8);
    const tb_lanes v70 = tb_soft_constant(context, 0, 12);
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
        tb_lanes x18 = tb_lanes_bits(0u);
        tb_lanes x19 = tb_lanes_bits(0u);
        tb_lanes x40 = tb_lanes_bits(0u);
        tb_lanes x53 = tb_lanes_bits(0u);
        x10 = tb_lanes_bits(0x0u);
        x11 = tb_lanes_bits(0x0u);
        x12 = tb_lanes_bits(0x0u);
        x13 = tb_lanes_bits(0xffffffffu);
        x40 = tb_lanes_bits(0u);
        for (;;)
        {
            const tb_lanes v42 = tb_lanes_not(x40);
            if (!tb_lanes_any(v42))
            {
                break;
            }
            const tb_lanes v43 = x13;
            const tb_lanes v44 = tb_lanes_lt_i(tb_lanes_bits(0x1u), v43);
            const tb_lanes v45 = tb_lanes_not(v44);
            const tb_lanes v46 = tb_lanes_not(v45);
            const tb_lanes v47 = tb_lanes_and(v42, v46);
            x40 = tb_lanes_or(x40, v47);
            const tb_lanes v49 = tb_lanes_not(x40);
            const tb_lanes v50 = tb_lanes_and(v42, v49);
            if (tb_lanes_any(v50))
            {
                const tb_lanes v51 = x14;
                const tb_lanes v52 = tb_lanes_select(v50, tb_lanes_bits(0xffffffffu), v51);
                x14 = v52;
                x53 = tb_lanes_bits(0u);
                for (;;)
                {
                    const tb_lanes v55 = tb_lanes_not(x53);
                    const tb_lanes v56 = tb_lanes_and(v50, v55);
                    if (!tb_lanes_any(v56))
                    {
                        break;
                    }
                    const tb_lanes v57 = x14;
                    const tb_lanes v58 = tb_lanes_lt_i(tb_lanes_bits(0x1u), v57);
                    const tb_lanes v59 = tb_lanes_not(v58);
                    const tb_lanes v60 = tb_lanes_not(v59);
                    const tb_lanes v61 = tb_lanes_and(v56, v60);
                    x53 = tb_lanes_or(x53, v61);
                    const tb_lanes v63 = tb_lanes_not(x53);
                    const tb_lanes v64 = tb_lanes_and(v56, v63);
                    if (tb_lanes_any(v64))
                    {
                        const tb_lanes v65 = tb_lanes_f_to_i(in[0]);
                        const tb_lanes v66 = tb_lanes_f_to_i(in[1]);
                        const tb_lanes v67 = tb_lanes_add_i(v65, v57);
                        const tb_lanes v68 = tb_lanes_add_i(v66, v43);
                        const tb_lanes v72 = tb_lanes_max_i(v67, tb_lanes_bits(0x0u));
                        const tb_lanes v73 = tb_lanes_min_i(v72, v69);
                        const tb_lanes v75 = tb_lanes_max_i(v68, tb_lanes_bits(0x0u));
                        const tb_lanes v76 = tb_lanes_min_i(v75, v70);
                        const tb_lanes v77 = x15;
                        const tb_lanes v78 = tb_lanes_select(v64, v73, v77);
                        x15 = v78;
                        const tb_lanes v79 = x16;
                        const tb_lanes v80 = tb_lanes_select(v64, v76, v79);
                        x16 = v80;
                        const tb_lanes4 v81 = tb_soft_texel(&context->slots[0], v78, v80, tb_lanes_bits(0x0u));
                        const tb_lanes v86 = x17;
                        const tb_lanes v87 = tb_lanes_select(v64, v81.part[0], v86);
                        x17 = v87;
                        const tb_lanes v88 = x18;
                        const tb_lanes v89 = tb_lanes_select(v64, v81.part[1], v88);
                        x18 = v89;
                        const tb_lanes v90 = tb_lanes_mul_f(v87, v87);
                        const tb_lanes v91 = tb_lanes_mul_f(v89, v89);
                        const tb_lanes v92 = tb_lanes_add_f(v90, v91);
                        const tb_lanes v93 = x19;
                        const tb_lanes v94 = tb_lanes_select(v64, v92, v93);
                        x19 = v94;
                        const tb_lanes v95 = x12;
                        const tb_lanes v96 = tb_lanes_lt_f(v95, v94);
                        const tb_lanes v97 = tb_lanes_and(v64, v96);
                        const tb_lanes v98 = tb_lanes_select(v97, v94, v95);
                        x12 = v98;
                        const tb_lanes v99 = x10;
                        const tb_lanes v100 = tb_lanes_select(v97, v87, v99);
                        x10 = v100;
                        const tb_lanes v101 = x11;
                        const tb_lanes v102 = tb_lanes_select(v97, v89, v101);
                        x11 = v102;
                    }
                    const tb_lanes v104 = tb_lanes_not(x53);
                    const tb_lanes v105 = tb_lanes_and(v56, v104);
                    const tb_lanes v106 = x14;
                    const tb_lanes v107 = tb_lanes_add_i(v106, tb_lanes_bits(0x1u));
                    const tb_lanes v108 = tb_lanes_select(v105, v107, v106);
                    x14 = v108;
                }
            }
            const tb_lanes v109 = tb_lanes_not(x40);
            const tb_lanes v110 = tb_lanes_and(v42, v109);
            const tb_lanes v111 = x13;
            const tb_lanes v112 = tb_lanes_add_i(v111, tb_lanes_bits(0x1u));
            const tb_lanes v113 = tb_lanes_select(v110, v112, v111);
            x13 = v113;
        }
        const tb_lanes v114 = x10;
        const tb_lanes v115 = x11;
        out[0] = v114;
        out[1] = v115;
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
