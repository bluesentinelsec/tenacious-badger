/* clang-format off */
/* MainPS of /Engine/Private/LensBlurApply.hlsl, written by badger-shaderc: do not edit (docs/shaders.md). */
/* coverage-off: which way a shader goes is its own tests' to cover */
#include "soft_shaders.h"

#define TB_SOFT_NAME tb_soft_shader_LensBlurApply_MainPS
#define TB_SOFT_HASH UINT64_C(0x51ecd3ce98ff56b4)

static const tb_soft_part tb_soft_inputs[] = {
    {"SV_Position", 4, false},
};
static const tb_soft_part tb_soft_outputs[] = {
    {"SV_Target", 4, false},
};
static const tb_soft_slot tb_soft_slots[] = {
    {false, 0, 40},
    {false, 0, 44},
    {false, 0, 48},
    {true, 0, 52},
};
static void tb_soft_run(const tb_soft_context *context, size_t count,
                        const tb_lanes *in, tb_lanes *out)
{
    (void)context;
    (void)in;
    (void)out;
    const tb_lanes v45 = tb_soft_constant(context, 0, 0);
    const tb_lanes v46 = tb_soft_constant(context, 0, 4);
    const tb_lanes v61 = tb_soft_constant(context, 0, 8);
    const tb_lanes v62 = tb_soft_constant(context, 0, 12);
    const tb_lanes v73 = tb_soft_constant(context, 0, 20);
    const tb_lanes v77 = tb_soft_constant(context, 0, 16);
    const tb_lanes v82 = tb_soft_constant(context, 0, 32);
    const tb_lanes v83 = tb_soft_constant(context, 0, 36);
    const tb_lanes v89 = tb_lanes_sub_f(tb_lanes_bits(0x40000000u), tb_lanes_bits(0x3f000000u));
    for (size_t at = 0; at < count; at++)
    {
        const tb_lanes v47 = tb_lanes_mul_f(in[0], v45);
        const tb_lanes v48 = tb_lanes_mul_f(in[1], v46);
        const tb_lanes v49 = tb_lanes_f_to_i(in[0]);
        const tb_lanes v50 = tb_lanes_f_to_i(in[1]);
        const tb_lanes4 v51 = tb_soft_texel(&context->slots[0], v49, v50, tb_lanes_bits(0x0u));
        const tb_lanes4 v56 = tb_soft_sample_level(&context->slots[1], &context->slots[3], v47, v48, tb_lanes_bits(0x0u));
        const tb_lanes v63 = tb_lanes_mul_f(v47, v61);
        const tb_lanes v64 = tb_lanes_mul_f(v48, v62);
        const tb_lanes v65 = tb_lanes_f_to_i(v63);
        const tb_lanes v66 = tb_lanes_f_to_i(v64);
        const tb_lanes4 v67 = tb_soft_texel(&context->slots[2], v65, v66, tb_lanes_bits(0x0u));
        const tb_lanes v76 = tb_lanes_add_f(v67.part[0], v73);
        const tb_lanes v81 = tb_lanes_div_f(v76, v77);
        const tb_lanes v84 = tb_lanes_sub_f(v83, v81);
        const tb_lanes v85 = tb_lanes_mul_f(v82, v84);
        const tb_lanes v86 = tb_lanes_abs_f(v85);
        const tb_lanes v88 = tb_lanes_sub_f(v86, tb_lanes_bits(0x3f000000u));
        const tb_lanes v90 = tb_lanes_div_f(v88, v89);
        const tb_lanes v93 = tb_lanes_max_f(v90, tb_lanes_bits(0x0u));
        const tb_lanes v94 = tb_lanes_min_f(v93, tb_lanes_bits(0x3f800000u));
        const tb_lanes v97 = tb_lanes_mul_f(tb_lanes_bits(0x40000000u), v94);
        const tb_lanes v98 = tb_lanes_sub_f(tb_lanes_bits(0x40400000u), v97);
        const tb_lanes v99 = tb_lanes_mul_f(v94, v94);
        const tb_lanes v100 = tb_lanes_mul_f(v99, v98);
        const tb_lanes v101 = tb_lanes_mul_f(v56.part[3], tb_lanes_bits(0x40400000u));
        const tb_lanes v105 = tb_lanes_max_f(v101, tb_lanes_bits(0x0u));
        const tb_lanes v106 = tb_lanes_min_f(v105, tb_lanes_bits(0x3f800000u));
        const tb_lanes v107 = tb_lanes_max_f(v100, v106);
        const tb_lanes v109 = tb_lanes_sub_f(v56.part[0], v51.part[0]);
        const tb_lanes v110 = tb_lanes_mul_f(v107, v109);
        const tb_lanes v111 = tb_lanes_add_f(v51.part[0], v110);
        const tb_lanes v113 = tb_lanes_sub_f(v56.part[1], v51.part[1]);
        const tb_lanes v114 = tb_lanes_mul_f(v107, v113);
        const tb_lanes v115 = tb_lanes_add_f(v51.part[1], v114);
        const tb_lanes v117 = tb_lanes_sub_f(v56.part[2], v51.part[2]);
        const tb_lanes v118 = tb_lanes_mul_f(v107, v117);
        const tb_lanes v119 = tb_lanes_add_f(v51.part[2], v118);
        out[0] = v111;
        out[1] = v115;
        out[2] = v119;
        out[3] = v51.part[3];
        in += 4;
        out += 4;
    }
}
const tb_soft_shader TB_SOFT_NAME = {
    TB_SOFT_HASH, tb_soft_run, tb_soft_inputs, 1, tb_soft_outputs, 1,
    tb_soft_slots, 4, 4, 4, true, false};
/* coverage-on */
