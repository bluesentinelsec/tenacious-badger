/* clang-format off */
/* MainPS of /Engine/Private/FlashingSpread.hlsl, written by badger-shaderc: do not edit (docs/shaders.md). */
/* coverage-off: which way a shader goes is its own tests' to cover */
#include "soft_shaders.h"

#define TB_SOFT_NAME tb_soft_shader_FlashingSpread_MainPS
#define TB_SOFT_HASH UINT64_C(0xc082e4d8dd1fcbe7)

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
    for (size_t at = 0; at < count; at++)
    {
        tb_lanes x12 = tb_lanes_bits(0u);
        tb_lanes x13 = tb_lanes_bits(0u);
        tb_lanes x14 = tb_lanes_bits(0u);
        tb_lanes x15 = tb_lanes_bits(0u);
        tb_lanes x16 = tb_lanes_bits(0u);
        tb_lanes x17 = tb_lanes_bits(0u);
        tb_lanes x42 = tb_lanes_bits(0u);
        const tb_lanes v40 = tb_lanes_f_to_i(in[0]);
        const tb_lanes v41 = tb_lanes_f_to_i(in[1]);
        x12 = tb_lanes_bits(0x3f800000u);
        x13 = tb_lanes_bits(0x0u);
        x42 = tb_lanes_bits(0u);
        for (;;)
        {
            const tb_lanes v44 = tb_lanes_not(x42);
            if (!tb_lanes_any(v44))
            {
                break;
            }
            const tb_lanes v45 = x13;
            const tb_lanes v46 = tb_lanes_lt_u(v45, tb_lanes_bits(0x9u));
            const tb_lanes v47 = tb_lanes_not(v46);
            const tb_lanes v48 = tb_lanes_and(v44, v47);
            x42 = tb_lanes_or(x42, v48);
            const tb_lanes v50 = tb_lanes_not(x42);
            const tb_lanes v51 = tb_lanes_and(v44, v50);
            if (tb_lanes_any(v51))
            {
                const tb_lanes v52 = tb_lanes_rem_u(v45, tb_lanes_bits(0x3u));
                const tb_lanes v53 = tb_lanes_sub_i(v52, tb_lanes_bits(0x1u));
                const tb_lanes v54 = tb_lanes_div_u(v45, tb_lanes_bits(0x3u));
                const tb_lanes v55 = tb_lanes_sub_i(v54, tb_lanes_bits(0x1u));
                const tb_lanes v56 = tb_lanes_add_i(v40, v53);
                const tb_lanes v57 = tb_lanes_add_i(v41, v55);
                const tb_lanes v58 = x14;
                const tb_lanes v59 = tb_lanes_select(v51, v56, v58);
                x14 = v59;
                const tb_lanes v60 = x15;
                const tb_lanes v61 = tb_lanes_select(v51, v57, v60);
                x15 = v61;
                const tb_lanes v63 = tb_lanes_max_i(v59, tb_lanes_bits(0x0u));
                const tb_lanes v64 = tb_lanes_min_i(v63, tb_lanes_bits(0xfu));
                const tb_lanes v66 = tb_lanes_max_i(v61, tb_lanes_bits(0x0u));
                const tb_lanes v67 = tb_lanes_min_i(v66, tb_lanes_bits(0x8u));
                const tb_lanes v68 = x16;
                const tb_lanes v69 = tb_lanes_select(v51, v64, v68);
                x16 = v69;
                const tb_lanes v70 = x17;
                const tb_lanes v71 = tb_lanes_select(v51, v67, v70);
                x17 = v71;
                const tb_lanes v72 = x12;
                const tb_lanes4 v73 = tb_soft_texel(&context->slots[0], v69, v71, tb_lanes_bits(0x0u));
                const tb_lanes v78 = tb_lanes_min_f(v72, v73.part[3]);
                const tb_lanes v79 = tb_lanes_select(v51, v78, v72);
                x12 = v79;
            }
            const tb_lanes v80 = tb_lanes_not(x42);
            const tb_lanes v81 = tb_lanes_and(v44, v80);
            const tb_lanes v82 = x13;
            const tb_lanes v83 = tb_lanes_add_i(v82, tb_lanes_bits(0x1u));
            const tb_lanes v84 = tb_lanes_select(v81, v83, v82);
            x13 = v84;
        }
        const tb_lanes v85 = x12;
        out[0] = v85;
        out[1] = tb_lanes_bits(0x0u);
        out[2] = tb_lanes_bits(0x0u);
        out[3] = tb_lanes_bits(0x3f800000u);
        in += 4;
        out += 4;
    }
}
const tb_soft_shader TB_SOFT_NAME = {
    TB_SOFT_HASH, tb_soft_run, tb_soft_inputs, 1, tb_soft_outputs, 1,
    tb_soft_slots, 1, 4, 4, true, false};
/* coverage-on */
