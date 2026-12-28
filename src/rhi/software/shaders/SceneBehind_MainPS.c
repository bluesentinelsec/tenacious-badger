/* clang-format off */
/* MainPS of /Engine/Private/SceneBehind.hlsl, written by badger-shaderc: do not edit (docs/shaders.md). */
/* coverage-off: which way a shader goes is its own tests' to cover */
#include "soft_shaders.h"

#define TB_SOFT_NAME tb_soft_shader_SceneBehind_MainPS
#define TB_SOFT_HASH UINT64_C(0x7b1174a8de66e019)

static const tb_soft_part tb_soft_inputs[] = {
    {"SV_Position", 4, false},
};
static const tb_soft_part tb_soft_outputs[] = {
    {"SV_Target0", 4, false},
    {"SV_Target1", 1, false},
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
        const tb_lanes v30 = tb_lanes_f_to_i(in[0]);
        const tb_lanes v31 = tb_lanes_f_to_i(in[1]);
        const tb_lanes4 v32 = tb_soft_texel(&context->slots[0], v30, v31, tb_lanes_bits(0x0u));
        const tb_lanes4 v37 = tb_soft_texel(&context->slots[1], v30, v31, tb_lanes_bits(0x0u));
        out[0] = v32.part[0];
        out[1] = v32.part[1];
        out[2] = v32.part[2];
        out[3] = tb_lanes_bits(0x3f800000u);
        out[4] = v37.part[0];
        in += 4;
        out += 5;
    }
}
const tb_soft_shader TB_SOFT_NAME = {
    TB_SOFT_HASH, tb_soft_run, tb_soft_inputs, 1, tb_soft_outputs, 2,
    tb_soft_slots, 2, 4, 5, true, false};
/* coverage-on */
