/* Rays traced on the GPU by the backends the shader compiler writes for itself: by Vulkan
 * through its SPIR-V, and by Metal through its Metal Shading Language. */
#include "ray_tracer.h"

#include "badger/test.h"

TB_TEST(rhi_rays_vulkan, rays_meet_the_instances_in_their_way)
{
    ray_tracer_check_backend(TB_RHI_BACKEND_VULKAN, TB_SHADER_TARGET_SPIRV);
}

TB_TEST(rhi_rays_metal, rays_meet_the_instances_in_their_way)
{
    ray_tracer_check_backend(TB_RHI_BACKEND_METAL, TB_SHADER_TARGET_MSL);
}
