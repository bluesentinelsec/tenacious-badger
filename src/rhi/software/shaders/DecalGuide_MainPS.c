/* clang-format off */
/* MainPS of /Engine/Private/DecalGuide.hlsl, written by badger-shaderc: do not edit (docs/shaders.md). */
/* coverage-off: which way a shader goes is its own tests' to cover */
#include "soft_shaders.h"

#define TB_SOFT_NAME tb_soft_shader_DecalGuide_MainPS
#define TB_SOFT_HASH UINT64_C(0x449d0dd81f1b2941)

static const tb_soft_part tb_soft_inputs[] = {
    {"SV_Position", 4, false},
};
static const tb_soft_part tb_soft_outputs[] = {
    {"SV_Target", 4, false},
};
static const tb_soft_slot tb_soft_slots[] = {
    {false, 0, 0},
    {false, 0, 4},
};
static void tb_soft_run(const tb_soft_context *context, size_t count,
                        const tb_lanes *in, tb_lanes *out)
{
    (void)context;
    (void)in;
    (void)out;
    for (size_t at = 0; at < count; at++)
    {
        const tb_lanes v24 = tb_lanes_f_to_i(in[0]);
        const tb_lanes v25 = tb_lanes_f_to_i(in[1]);
        const tb_lanes4 v26 = tb_soft_texel(&context->slots[1], v24, v25, tb_lanes_bits(0x0u));
        const tb_lanes4 v31 = tb_soft_texel(&context->slots[0], v24, v25, tb_lanes_bits(0x0u));
        out[0] = v26.part[0];
        out[1] = v26.part[1];
        out[2] = v31.part[3];
        out[3] = tb_lanes_bits(0x0u);
        in += 4;
        out += 4;
    }
}
const tb_soft_shader TB_SOFT_NAME = {
    TB_SOFT_HASH, tb_soft_run, tb_soft_inputs, 1, tb_soft_outputs, 1,
    tb_soft_slots, 2, 4, 4, true, false};
/* coverage-on */
