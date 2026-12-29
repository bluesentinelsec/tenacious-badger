/* clang-format off */
/* MainPS of /Engine/Private/Brightness.hlsl, written by badger-shaderc: do not edit (docs/shaders.md). */
/* coverage-off: which way a shader goes is its own tests' to cover */
#include "soft_shaders.h"

#define TB_SOFT_NAME tb_soft_shader_Brightness_MainPS
#define TB_SOFT_HASH UINT64_C(0xb65c2decdf3f2efa)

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
    const tb_lanes v25 = tb_soft_constant(context, 0, 4);
    for (size_t at = 0; at < count; at++)
    {
        const tb_lanes v18 = tb_lanes_f_to_i(in[0]);
        const tb_lanes v19 = tb_lanes_f_to_i(in[1]);
        const tb_lanes4 v20 = tb_soft_texel(&context->slots[0], v18, v19, tb_lanes_bits(0x0u));
        const tb_lanes v35 = tb_lanes_lt_f(v20.part[0], tb_lanes_bits(0x3f800000u));
        const tb_lanes v36 = tb_lanes_lt_f(v20.part[1], tb_lanes_bits(0x3f800000u));
        const tb_lanes v37 = tb_lanes_lt_f(v20.part[2], tb_lanes_bits(0x3f800000u));
        const tb_lanes v38 = tb_lanes_max_f(v20.part[0], tb_lanes_bits(0x0u));
        const tb_lanes v39 = tb_lanes_max_f(v20.part[1], tb_lanes_bits(0x0u));
        const tb_lanes v40 = tb_lanes_max_f(v20.part[2], tb_lanes_bits(0x0u));
        const tb_lanes v41 = tb_lanes_pow_f(v38, v25);
        const tb_lanes v42 = tb_lanes_pow_f(v39, v25);
        const tb_lanes v43 = tb_lanes_pow_f(v40, v25);
        const tb_lanes v45 = tb_lanes_select(v35, v41, v20.part[0]);
        const tb_lanes v47 = tb_lanes_select(v36, v42, v20.part[1]);
        const tb_lanes v49 = tb_lanes_select(v37, v43, v20.part[2]);
        out[0] = v45;
        out[1] = v47;
        out[2] = v49;
        out[3] = tb_lanes_bits(0x3f800000u);
        in += 4;
        out += 4;
    }
}
const tb_soft_shader TB_SOFT_NAME = {
    TB_SOFT_HASH, tb_soft_run, tb_soft_inputs, 1, tb_soft_outputs, 1,
    tb_soft_slots, 1, 4, 4, true, false};
/* coverage-on */
