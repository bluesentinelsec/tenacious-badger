# The renderer: the render graph, and what draws through it.
set(TB_RENDER_SOURCES
    "${CMAKE_CURRENT_SOURCE_DIR}/batches.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/bloom.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/brightness.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/camera.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/camera2d.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/canvas.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/canvas_slice.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/canvas_batch.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/canvas_text.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/color_vision.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/debug_draw.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/device_check.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/fade.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/flashing.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/frame_generation.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/frame_pacer.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/graphics_presets.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/image_load.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/image_pixels.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/hdr_output.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/latency.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/light.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/light_grid.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/light_shadows.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/material.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/mesh.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/mesh_detail.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/mesh_levels.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/mesh_shapes.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/mesh_simplify.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/occlusion.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/picture.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/quality.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/decal_draw.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/decals.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/lens_blur.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/motion_blur.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/reach_tiles.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/fog.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/particle_draw.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/particles.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/reflection.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/screen_space.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/render_graph.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/resolution_pacer.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/motion.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/render_model.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/renderer.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/renderer_frame.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/renderer_pipelines.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/renderer_viewport.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/skin_vertices.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/rays.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/shadows.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/skinning.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/sky.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/sky_light.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/exposure.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/texture_blocks.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/transparent.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/sky_load.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/temporal.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/upscale.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/upscaler.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/viewport.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/viewport_settings.c"
    )
# DLSS and Reflex, through NVIDIA Streamline, whose libraries are of 64-bit
# Windows; elsewhere each is there to be named, and says it is unavailable.
tb_select_platform_adapter("${CMAKE_SYSTEM_NAME}" "${TB_USE_DEFAULT_PLATFORM_ADAPTER}"
    tb_render_platform)
if(tb_render_platform STREQUAL "win32" AND CMAKE_SIZEOF_VOID_P EQUAL 8)
    list(APPEND TB_RENDER_SOURCES
        "${CMAKE_CURRENT_SOURCE_DIR}/streamline/dlss_generator_win32.c"
        "${CMAKE_CURRENT_SOURCE_DIR}/streamline/dlss_win32.c"
        "${CMAKE_CURRENT_SOURCE_DIR}/streamline/reflex_win32.c"
        "${CMAKE_CURRENT_SOURCE_DIR}/streamline/streamline_frame_win32.c"
        "${CMAKE_CURRENT_SOURCE_DIR}/streamline/streamline_session_win32.c"
        "${CMAKE_CURRENT_SOURCE_DIR}/streamline/streamline_trust.c")
else()
    list(APPEND TB_RENDER_SOURCES
        "${CMAKE_CURRENT_SOURCE_DIR}/streamline/dlss_default.c"
        "${CMAKE_CURRENT_SOURCE_DIR}/streamline/dlss_generator_default.c"
        "${CMAKE_CURRENT_SOURCE_DIR}/streamline/reflex_default.c")
endif()
# MetalFX, a framework of macOS.
if(tb_render_platform STREQUAL "macos")
    list(APPEND TB_RENDER_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/metalfx/metalfx_macos.c")
else()
    list(APPEND TB_RENDER_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/metalfx/metalfx_default.c")
endif()
set(TB_RENDER_SOURCES ${TB_RENDER_SOURCES} CACHE INTERNAL "Renderer sources")
target_sources(badger PRIVATE ${TB_RENDER_SOURCES})
target_sources(badger_static PRIVATE ${TB_RENDER_SOURCES})
