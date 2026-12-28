/* The cases of the hybrid lighting mode's rays, for each backend that traces them: a
 * quad facing the camera is shadowed, reflects and is lit by things the camera does
 * not see, each only where its effect is asked for; and rays go on through a change of
 * the window's size and of the device. Each case is skipped where the backend has no
 * device that traces rays. Windows only, as golden_window() and D3D11 are. */
#ifndef TB_TEST_RAY_EFFECTS_H
#define TB_TEST_RAY_EFFECTS_H

#include "badger/rhi.h"

void ray_effects_trace_the_suns_shadow(tb_rhi_backend backend);
void ray_effects_trace_the_shadows_of_lamps(tb_rhi_backend backend);
void ray_effects_trace_the_shadows_of_more_lamps_than_have_a_ray_each(tb_rhi_backend backend);
void ray_effects_meet_cut_out_and_skinned_surfaces(tb_rhi_backend backend);
void ray_effects_reflect_and_bounce_what_the_camera_does_not_see(tb_rhi_backend backend);
void ray_effects_share_rays_of_soft_light(tb_rhi_backend backend);
void ray_effects_reflect_and_shadow_what_is_seen_through(tb_rhi_backend backend);
void ray_effects_follow_paths_from_mirror_to_mirror(tb_rhi_backend backend);
void ray_effects_outlive_a_resize_and_a_switch(tb_rhi_backend backend);
void ray_effects_are_refused_where_the_backend_has_none(void);

#endif
