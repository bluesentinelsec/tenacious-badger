/* clang-format off */
/* MainPS of /Engine/Private/Upscale.hlsl, written by badger-shaderc: do not edit (docs/shaders.md). */
/* coverage-off: which way a shader goes is its own tests' to cover */
#include "soft_shaders.h"

#define TB_SOFT_NAME tb_soft_shader_Upscale_MainPS
#define TB_SOFT_HASH UINT64_C(0x285cf1ffddd74eb2)

static const tb_soft_part tb_soft_inputs[] = {
    {"SV_Position", 4, false},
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
    const tb_lanes v25 = tb_soft_constant(context, 0, 8);
    const tb_lanes v26 = tb_soft_constant(context, 0, 12);
    const tb_lanes v29 = tb_soft_constant(context, 0, 16);
    const tb_lanes v30 = tb_soft_constant(context, 0, 20);
    const tb_lanes v33 = tb_soft_constant(context, 0, 24);
    const tb_lanes v34 = tb_soft_constant(context, 0, 28);
    const tb_lanes v37 = tb_soft_constant(context, 0, 32);
    const tb_lanes v38 = tb_soft_constant(context, 0, 36);
    const tb_lanes v39 = tb_soft_constant(context, 0, 40);
    const tb_lanes v40 = tb_soft_constant(context, 0, 44);
    for (size_t at = 0; at < count; at++)
    {
        const tb_lanes v27 = tb_lanes_sub_f(in[0], v25);
        const tb_lanes v28 = tb_lanes_sub_f(in[1], v26);
        const tb_lanes v31 = tb_lanes_mul_f(v27, v29);
        const tb_lanes v32 = tb_lanes_mul_f(v28, v30);
        const tb_lanes v35 = tb_lanes_mul_f(v31, v33);
        const tb_lanes v36 = tb_lanes_mul_f(v32, v34);
        const tb_lanes v42 = tb_lanes_max_f(v35, v37);
        const tb_lanes v43 = tb_lanes_min_f(v42, v39);
        const tb_lanes v45 = tb_lanes_max_f(v36, v38);
        const tb_lanes v46 = tb_lanes_min_f(v45, v40);
        const tb_lanes4 v47 = tb_soft_sample_level(&context->slots[0], &context->slots[1], v43, v46, tb_lanes_bits(0x0u));
        out[0] = v47.part[0];
        out[1] = v47.part[1];
        out[2] = v47.part[2];
        out[3] = tb_lanes_bits(0x3f800000u);
        in += 4;
        out += 4;
    }
}
const tb_soft_shader TB_SOFT_NAME = {
    TB_SOFT_HASH, tb_soft_run, tb_soft_inputs, 1, tb_soft_outputs, 1,
    tb_soft_slots, 2, 4, 4, true, false};
/* coverage-on */
