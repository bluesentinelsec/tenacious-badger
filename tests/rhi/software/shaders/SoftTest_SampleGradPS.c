/* clang-format off */
/* SampleGradPS of /Game/SoftTest.hlsl, written by badger-shaderc: do not edit (docs/shaders.md). */
/* coverage-off: which way a shader goes is its own tests' to cover */
#include "soft_shaders.h"

#define TB_SOFT_NAME tb_soft_shader_SoftTest_SampleGradPS
#define TB_SOFT_HASH UINT64_C(0xe51190bc7498f161)

static const tb_soft_part tb_soft_inputs[] = {
    {"SV_Position", 4, false},
    {"TEXCOORD0", 4, false},
    {"TEXCOORD1", 4, true},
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
    for (size_t at = 0; at < count; at++)
    {
        const tb_lanes4 v37 = tb_soft_sample_grad(&context->slots[0], &context->slots[1], in[4], in[5], in[6], tb_lanes_bits(0x0u), tb_lanes_bits(0x0u), in[7]);
        out[0] = v37.part[0];
        out[1] = v37.part[1];
        out[2] = v37.part[2];
        out[3] = v37.part[3];
        in += 12;
        out += 4;
    }
}
const tb_soft_shader TB_SOFT_NAME = {
    TB_SOFT_HASH, tb_soft_run, tb_soft_inputs, 3, tb_soft_outputs, 1,
    tb_soft_slots, 2, 12, 4, true, false};
/* coverage-on */
