/* clang-format off */
/* Written by badger-shaderc: do not edit (docs/shaders.md). */
#include "soft_shaders.h"

const tb_soft_shader *const tb_soft_shaders[TB_SOFT_SHADER_COUNT] = {
    &tb_soft_shader_SoftTest_ControlPS,
    &tb_soft_shader_SoftTest_ValuesPS,
    &tb_soft_shader_SoftTest_MatricesPS,
    &tb_soft_shader_SoftTest_IntegersPS,
    &tb_soft_shader_SoftTest_IntrinsicsPS,
    &tb_soft_shader_SoftTest_ConstantsPS,
    &tb_soft_shader_SoftTest_DiscardPS,
    &tb_soft_shader_SoftTest_SamplePS,
    &tb_soft_shader_SoftTest_SampleLevelPS,
    &tb_soft_shader_SoftTest_SampleGradPS,
    &tb_soft_shader_SoftTest_LoadPS,
    &tb_soft_shader_SoftTest_CubePS,
    &tb_soft_shader_SoftTest_StepsPS,
    &tb_soft_shader_SoftTest_CornersVS,
};
