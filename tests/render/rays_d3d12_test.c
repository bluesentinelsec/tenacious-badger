/* The hybrid lighting mode's rays on D3D12, on WARP, which traces them on the CPU. */
#include "ray_effects.h"

#include "badger/test.h"

TB_TEST(renderer_rays, trace_the_suns_shadow)
{
    ray_effects_trace_the_suns_shadow(TB_RHI_BACKEND_D3D12);
}

TB_TEST(renderer_rays, trace_the_shadows_of_lamps)
{
    ray_effects_trace_the_shadows_of_lamps(TB_RHI_BACKEND_D3D12);
}

TB_TEST(renderer_rays, trace_the_shadows_of_more_lamps_than_have_a_ray_each)
{
    ray_effects_trace_the_shadows_of_more_lamps_than_have_a_ray_each(TB_RHI_BACKEND_D3D12);
}

TB_TEST(renderer_rays, meet_cut_out_and_skinned_surfaces)
{
    ray_effects_meet_cut_out_and_skinned_surfaces(TB_RHI_BACKEND_D3D12);
}

TB_TEST(renderer_rays, reflect_and_bounce_what_the_camera_does_not_see)
{
    ray_effects_reflect_and_bounce_what_the_camera_does_not_see(TB_RHI_BACKEND_D3D12);
}

TB_TEST(renderer_rays, share_rays_of_soft_light)
{
    ray_effects_share_rays_of_soft_light(TB_RHI_BACKEND_D3D12);
}

TB_TEST(renderer_rays, reflect_and_shadow_what_is_seen_through)
{
    ray_effects_reflect_and_shadow_what_is_seen_through(TB_RHI_BACKEND_D3D12);
}

TB_TEST(renderer_rays, follow_paths_from_mirror_to_mirror)
{
    ray_effects_follow_paths_from_mirror_to_mirror(TB_RHI_BACKEND_D3D12);
}

TB_TEST(renderer_rays, outlive_a_resize_and_a_switch)
{
    ray_effects_outlive_a_resize_and_a_switch(TB_RHI_BACKEND_D3D12);
}

TB_TEST(renderer_rays, are_refused_where_the_backend_has_none)
{
    ray_effects_are_refused_where_the_backend_has_none();
}
