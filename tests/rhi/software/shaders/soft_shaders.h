/* clang-format off */
/* Shaders for the software renderer, written by badger-shaderc: do not edit (docs/shaders.md). */
#ifndef TB_SOFT_SHADERS_H
#define TB_SOFT_SHADERS_H

#include "soft_shader.h"

extern const tb_soft_shader tb_soft_shader_SoftTest_ControlPS;
extern const tb_soft_shader tb_soft_shader_SoftTest_ValuesPS;
extern const tb_soft_shader tb_soft_shader_SoftTest_MatricesPS;
extern const tb_soft_shader tb_soft_shader_SoftTest_IntegersPS;
extern const tb_soft_shader tb_soft_shader_SoftTest_IntrinsicsPS;
extern const tb_soft_shader tb_soft_shader_SoftTest_ConstantsPS;
extern const tb_soft_shader tb_soft_shader_SoftTest_DiscardPS;
extern const tb_soft_shader tb_soft_shader_SoftTest_SamplePS;
extern const tb_soft_shader tb_soft_shader_SoftTest_SampleLevelPS;
extern const tb_soft_shader tb_soft_shader_SoftTest_SampleGradPS;
extern const tb_soft_shader tb_soft_shader_SoftTest_LoadPS;
extern const tb_soft_shader tb_soft_shader_SoftTest_CubePS;
extern const tb_soft_shader tb_soft_shader_SoftTest_StepsPS;
extern const tb_soft_shader tb_soft_shader_SoftTest_CornersVS;

#define TB_SOFT_SHADER_COUNT 14
extern const tb_soft_shader *const tb_soft_shaders[TB_SOFT_SHADER_COUNT];

#endif
