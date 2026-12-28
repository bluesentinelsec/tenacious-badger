/* clang-format off */
/* MainPS of /Engine/Private/Shadow.hlsl, written by badger-shaderc: do not edit (docs/shaders.md). */
/* coverage-off: which way a shader goes is its own tests' to cover */
#include "soft_shaders.h"

#define TB_SOFT_NAME tb_soft_shader_Shadow_MainPS
#define TB_SOFT_HASH UINT64_C(0x6759aabecda6f764)

static const tb_soft_part tb_soft_inputs[] = {
    {"SV_Position", 4, false},
    {"TEXCOORD0", 2, false},
};
static const tb_soft_slot tb_soft_slots[] = {
    {false, 0, 80},
    {true, 0, 84},
};
static void tb_soft_run(const tb_soft_context *context, size_t count,
                        const tb_lanes *in, tb_lanes *out)
{
    (void)context;
    (void)in;
    (void)out;
    const tb_lanes v25 = tb_soft_constant(context, 0, 92);
    const tb_lanes v27 = tb_soft_constant(context, 0, 88);
    for (size_t at = 0; at < count; at++)
    {
        tb_lanes x0 = tb_lanes_bits(0u);
        const tb_lanes4 v20 = tb_soft_sample(&context->slots[0], &context->slots[1], in[4], in[5], tb_lanes_bits(0x0u));
        const tb_lanes v26 = tb_lanes_mul_f(v20.part[3], v25);
        const tb_lanes v28 = tb_lanes_lt_f(v26, v27);
        x0 = tb_lanes_or(x0, v28);
        out[0] = x0;
        in += 6;
        out += 1;
    }
}
const tb_soft_shader TB_SOFT_NAME = {
    TB_SOFT_HASH, tb_soft_run, tb_soft_inputs, 2, NULL, 0,
    tb_soft_slots, 2, 6, 0, true, true};
/* coverage-on */
