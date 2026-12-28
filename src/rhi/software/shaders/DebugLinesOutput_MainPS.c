/* clang-format off */
/* MainPS of /Engine/Private/DebugLinesOutput.hlsl, written by badger-shaderc: do not edit (docs/shaders.md). */
/* coverage-off: which way a shader goes is its own tests' to cover */
#include "soft_shaders.h"

#define TB_SOFT_NAME tb_soft_shader_DebugLinesOutput_MainPS
#define TB_SOFT_HASH UINT64_C(0x7699f843bd48bf6a)

static const tb_soft_part tb_soft_inputs[] = {
    {"SV_Position", 4, false},
    {"COLOR0", 4, false},
};
static const tb_soft_part tb_soft_outputs[] = {
    {"SV_Target", 4, false},
};
static const tb_soft_slot tb_soft_slots[] = {
    {false, 0, 64},
};
static void tb_soft_run(const tb_soft_context *context, size_t count,
                        const tb_lanes *in, tb_lanes *out)
{
    (void)context;
    (void)in;
    (void)out;
    const tb_lanes v26 = tb_soft_constant(context, 0, 68);
    const tb_lanes v27 = tb_lanes_ne_i(v26, tb_lanes_bits(0x0u));
    const tb_lanes v30 = tb_soft_constant(context, 0, 80);
    const tb_lanes v31 = tb_soft_constant(context, 0, 84);
    const tb_lanes v34 = tb_soft_constant(context, 0, 72);
    const tb_lanes v35 = tb_soft_constant(context, 0, 76);
    for (size_t at = 0; at < count; at++)
    {
        tb_lanes x0 = tb_lanes_bits(0u);
        if (tb_lanes_any(v27))
        {
            const tb_lanes v32 = tb_lanes_sub_f(in[0], v30);
            const tb_lanes v33 = tb_lanes_sub_f(in[1], v31);
            const tb_lanes v36 = tb_lanes_mul_f(v32, v34);
            const tb_lanes v37 = tb_lanes_mul_f(v33, v35);
            const tb_lanes v38 = tb_lanes_f_to_i(v36);
            const tb_lanes v39 = tb_lanes_f_to_i(v37);
            const tb_lanes4 v40 = tb_soft_texel(&context->slots[0], v38, v39, tb_lanes_bits(0x0u));
            const tb_lanes v45 = tb_lanes_lt_f(in[2], v40.part[0]);
            x0 = tb_lanes_or(x0, v45);
        }
        out[0] = in[4];
        out[1] = in[5];
        out[2] = in[6];
        out[3] = in[7];
        out[4] = x0;
        in += 8;
        out += 5;
    }
}
const tb_soft_shader TB_SOFT_NAME = {
    TB_SOFT_HASH, tb_soft_run, tb_soft_inputs, 2, tb_soft_outputs, 1,
    tb_soft_slots, 1, 8, 4, true, true};
/* coverage-on */
