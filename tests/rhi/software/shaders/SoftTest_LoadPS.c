/* clang-format off */
/* LoadPS of /Game/SoftTest.hlsl, written by badger-shaderc: do not edit (docs/shaders.md). */
/* coverage-off: which way a shader goes is its own tests' to cover */
#include "soft_shaders.h"

#define TB_SOFT_NAME tb_soft_shader_SoftTest_LoadPS
#define TB_SOFT_HASH UINT64_C(0x66b2bf9618ccf87f)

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
    {false, 0, 8},
};
static void tb_soft_run(const tb_soft_context *context, size_t count,
                        const tb_lanes *in, tb_lanes *out)
{
    (void)context;
    (void)in;
    (void)out;
    for (size_t at = 0; at < count; at++)
    {
        const tb_lanes4 v35 = tb_soft_texel(&context->slots[0], in[8], in[9], in[10]);
        const tb_lanes4 v40 = tb_soft_load(&context->slots[1], in[11]);
        const tb_lanes v45 = tb_lanes_add_f(v35.part[0], v40.part[0]);
        const tb_lanes v46 = tb_lanes_add_f(v35.part[1], v40.part[1]);
        const tb_lanes v47 = tb_lanes_add_f(v35.part[2], v40.part[2]);
        const tb_lanes v48 = tb_lanes_add_f(v35.part[3], v40.part[3]);
        out[0] = v45;
        out[1] = v46;
        out[2] = v47;
        out[3] = v48;
        in += 12;
        out += 4;
    }
}
const tb_soft_shader TB_SOFT_NAME = {
    TB_SOFT_HASH, tb_soft_run, tb_soft_inputs, 3, tb_soft_outputs, 1,
    tb_soft_slots, 2, 12, 4, true, false};
/* coverage-on */
