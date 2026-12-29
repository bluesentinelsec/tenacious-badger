/* clang-format off */
/* DiscardPS of /Game/SoftTest.hlsl, written by badger-shaderc: do not edit (docs/shaders.md). */
/* coverage-off: which way a shader goes is its own tests' to cover */
#include "soft_shaders.h"

#define TB_SOFT_NAME tb_soft_shader_SoftTest_DiscardPS
#define TB_SOFT_HASH UINT64_C(0x3b58d53c939322ef)

static const tb_soft_part tb_soft_inputs[] = {
    {"SV_Position", 4, false},
    {"TEXCOORD0", 4, false},
    {"TEXCOORD1", 4, true},
};
static const tb_soft_part tb_soft_outputs[] = {
    {"SV_Target", 4, false},
};
static void tb_soft_run(const tb_soft_context *context, size_t count,
                        const tb_lanes *in, tb_lanes *out)
{
    (void)context;
    (void)in;
    (void)out;
    for (size_t at = 0; at < count; at++)
    {
        tb_lanes x0 = tb_lanes_bits(0u);
        const tb_lanes v31 = tb_lanes_lt_f(in[4], tb_lanes_bits(0x40000000u));
        x0 = tb_lanes_or(x0, v31);
        const tb_lanes v33 = tb_lanes_sub_f(tb_lanes_bits(0x40600000u), in[4]);
        const tb_lanes v35 = tb_lanes_lt_f(v33, tb_lanes_bits(0x0u));
        x0 = tb_lanes_or(x0, v35);
        out[0] = in[4];
        out[1] = in[5];
        out[2] = in[6];
        out[3] = in[7];
        out[4] = x0;
        in += 12;
        out += 5;
    }
}
const tb_soft_shader TB_SOFT_NAME = {
    TB_SOFT_HASH, tb_soft_run, tb_soft_inputs, 3, tb_soft_outputs, 1,
    NULL, 0, 12, 4, true, true};
/* coverage-on */
