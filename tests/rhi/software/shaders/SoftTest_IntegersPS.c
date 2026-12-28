/* clang-format off */
/* IntegersPS of /Game/SoftTest.hlsl, written by badger-shaderc: do not edit (docs/shaders.md). */
/* coverage-off: which way a shader goes is its own tests' to cover */
#include "soft_shaders.h"

#define TB_SOFT_NAME tb_soft_shader_SoftTest_IntegersPS
#define TB_SOFT_HASH UINT64_C(0xee9b7cd6842c42c9)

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
        const tb_lanes v37 = tb_lanes_shift_right_u(in[8], tb_lanes_bits(0x1cu));
        const tb_lanes v38 = tb_lanes_count_bits(in[8]);
        const tb_lanes v39 = tb_lanes_first_bit(in[9]);
        const tb_lanes v40 = tb_lanes_mul_i(v39, tb_lanes_bits(0x64u));
        const tb_lanes v41 = tb_lanes_add_i(v38, v40);
        const tb_lanes v42 = tb_lanes_div_i(in[8], in[9]);
        const tb_lanes v43 = tb_lanes_i_to_f(v42);
        const tb_lanes v44 = tb_lanes_rem_i(in[8], in[9]);
        const tb_lanes v45 = tb_lanes_i_to_f(v44);
        const tb_lanes v46 = tb_lanes_shift_right_i(in[8], tb_lanes_bits(0x1u));
        const tb_lanes v47 = tb_lanes_i_to_f(v46);
        const tb_lanes v48 = tb_lanes_u_to_f(v37);
        const tb_lanes v49 = tb_lanes_mul_f(v48, tb_lanes_bits(0x447a0000u));
        const tb_lanes v50 = tb_lanes_add_f(v47, v49);
        const tb_lanes v51 = tb_lanes_u_to_f(v41);
        out[0] = v43;
        out[1] = v45;
        out[2] = v50;
        out[3] = v51;
        in += 12;
        out += 4;
    }
}
const tb_soft_shader TB_SOFT_NAME = {
    TB_SOFT_HASH, tb_soft_run, tb_soft_inputs, 3, tb_soft_outputs, 1,
    NULL, 0, 12, 4, true, false};
/* coverage-on */
