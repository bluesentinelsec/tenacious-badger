/* clang-format off */
/* MainPS of /Engine/Private/DebugLines.hlsl, written by badger-shaderc: do not edit (docs/shaders.md). */
/* coverage-off: which way a shader goes is its own tests' to cover */
#include "soft_shaders.h"

#define TB_SOFT_NAME tb_soft_shader_DebugLines_MainPS
#define TB_SOFT_HASH UINT64_C(0x71fb65e51c21ce42)

static const tb_soft_part tb_soft_inputs[] = {
    {"SV_Position", 4, false},
    {"COLOR0", 4, false},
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
        out[0] = in[4];
        out[1] = in[5];
        out[2] = in[6];
        out[3] = in[7];
        in += 8;
        out += 4;
    }
}
const tb_soft_shader TB_SOFT_NAME = {
    TB_SOFT_HASH, tb_soft_run, tb_soft_inputs, 2, tb_soft_outputs, 1,
    NULL, 0, 8, 4, true, false};
/* coverage-on */
