# The render hardware interface: one interface to every graphics API. The
# build selects the backends a platform has, and its list of them in its order
# of preference, as it selects the platform adapter.
set(TB_RHI_SOURCES
    "${CMAKE_CURRENT_SOURCE_DIR}/rhi.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/rhi_names.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/rhi_native.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/rhi_rays.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/rhi_recreate.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/rhi_stage.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/rhi_shader_library.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/rhi_commands.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/rhi_null.c")
tb_select_platform_adapter("${CMAKE_SYSTEM_NAME}" "${TB_USE_DEFAULT_PLATFORM_ADAPTER}"
    tb_rhi_platform)
list(APPEND TB_RHI_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/${tb_rhi_platform}/rhi_backends.c")
if(tb_rhi_platform STREQUAL "win32")
    list(APPEND TB_RHI_SOURCES
        "${CMAKE_CURRENT_SOURCE_DIR}/win32/dxgi_display.c"
        "${CMAKE_CURRENT_SOURCE_DIR}/win32/dxgi_format.c"
        "${CMAKE_CURRENT_SOURCE_DIR}/win32/gl_context.c"
        "${CMAKE_CURRENT_SOURCE_DIR}/d3d12/d3d12_commands.c"
        "${CMAKE_CURRENT_SOURCE_DIR}/d3d12/d3d12_device.c"
        "${CMAKE_CURRENT_SOURCE_DIR}/d3d12/d3d12_guids.c"
        "${CMAKE_CURRENT_SOURCE_DIR}/d3d12/d3d12_rays.c"
        "${CMAKE_CURRENT_SOURCE_DIR}/d3d12/d3d12_resources.c"
        "${CMAKE_CURRENT_SOURCE_DIR}/d3d12/d3d12_swap_chain.c"
        "${CMAKE_CURRENT_SOURCE_DIR}/d3d11/d3d11_commands.c"
        "${CMAKE_CURRENT_SOURCE_DIR}/d3d11/d3d11_device.c"
        "${CMAKE_CURRENT_SOURCE_DIR}/d3d11/d3d11_guids.c"
        "${CMAKE_CURRENT_SOURCE_DIR}/d3d11/d3d11_resources.c"
        "${CMAKE_CURRENT_SOURCE_DIR}/d3d11/d3d11_swap_chain.c"
        "${CMAKE_CURRENT_SOURCE_DIR}/d3d11/d3d11_timing.c")
elseif(tb_rhi_platform STREQUAL "macos")
    list(APPEND TB_RHI_SOURCES
        "${CMAKE_CURRENT_SOURCE_DIR}/macos/gl_context.c"
        "${CMAKE_CURRENT_SOURCE_DIR}/metal/metal_pipeline.c"
        "${CMAKE_CURRENT_SOURCE_DIR}/metal/metal_heaps.c"
        "${CMAKE_CURRENT_SOURCE_DIR}/metal/metal_commands.c"
        "${CMAKE_CURRENT_SOURCE_DIR}/metal/metal_queue.c"
        "${CMAKE_CURRENT_SOURCE_DIR}/metal/metal_rays.c"
        "${CMAKE_CURRENT_SOURCE_DIR}/metal/metal_device.c"
        "${CMAKE_CURRENT_SOURCE_DIR}/metal/metal_resources.c"
        "${CMAKE_CURRENT_SOURCE_DIR}/metal/metal_swap_chain.c"
        "${CMAKE_CURRENT_SOURCE_DIR}/metal/metal_timing.c")
endif()
if(tb_rhi_platform STREQUAL "linux")
    list(APPEND TB_RHI_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/linux/gl_context.c"
        "${CMAKE_CURRENT_SOURCE_DIR}/linux/gl_egl.c" "${CMAKE_CURRENT_SOURCE_DIR}/linux/gl_glx.c")
endif()
if(tb_rhi_platform MATCHES "^(win32|linux|macos)$")
    list(APPEND TB_RHI_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/opengl/gl_device.c"
        "${CMAKE_CURRENT_SOURCE_DIR}/opengl/gl_buffers.c"
        "${CMAKE_CURRENT_SOURCE_DIR}/opengl/gl_commands.c"
        "${CMAKE_CURRENT_SOURCE_DIR}/opengl/gl_replay.c"
        "${CMAKE_CURRENT_SOURCE_DIR}/opengl/gl_timing.c")
endif()
# Vulkan, on Windows and Linux: not a macOS backend, which has Metal.
if(tb_rhi_platform MATCHES "^(win32|linux)$")
    list(APPEND TB_RHI_SOURCES
        "${CMAKE_CURRENT_SOURCE_DIR}/${tb_rhi_platform}/vk_platform.c"
        "${CMAKE_CURRENT_SOURCE_DIR}/vulkan/vk_commands.c"
        "${CMAKE_CURRENT_SOURCE_DIR}/vulkan/vk_device.c"
        "${CMAKE_CURRENT_SOURCE_DIR}/vulkan/vk_memory.c"
        "${CMAKE_CURRENT_SOURCE_DIR}/vulkan/vk_rays.c"
        "${CMAKE_CURRENT_SOURCE_DIR}/vulkan/vk_recreate.c"
        "${CMAKE_CURRENT_SOURCE_DIR}/vulkan/vk_resources.c"
        "${CMAKE_CURRENT_SOURCE_DIR}/vulkan/vk_swap_chain.c")
endif()
# The software renderer draws on any processor, with no graphics API: it is on
# every platform. Its shaders are C that badger-shaderc wrote from the engine's
# (docs/shaders.md, Compiling for the software renderer).
file(GLOB TB_SOFT_SHADERS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/software/shaders/*.c")
set(TB_SOFT_SHADERS ${TB_SOFT_SHADERS} CACHE INTERNAL "Software renderer sources a tool wrote")
set(soft_sources "")
foreach(soft_source commands device draw output pipeline raster replay texture)
    list(APPEND soft_sources "${CMAKE_CURRENT_SOURCE_DIR}/software/soft_${soft_source}.c")
endforeach()
set(TB_SOFT_SOURCES ${soft_sources} ${TB_SOFT_SHADERS}
    CACHE INTERNAL "Software renderer sources")
set(soft_inline standard)
if(MSVC)
    set(soft_inline msvc)
endif()
set(TB_SOFT_INCLUDE_DIRECTORIES "${CMAKE_CURRENT_SOURCE_DIR}/software"
    "${CMAKE_CURRENT_SOURCE_DIR}/software/lanes/${TB_KERNEL}"
    "${CMAKE_CURRENT_SOURCE_DIR}/software/inline/${soft_inline}"
    CACHE INTERNAL "Where the software renderer's sources find its headers and its kernel")
list(APPEND TB_RHI_SOURCES ${TB_SOFT_SOURCES})
set_source_files_properties(${TB_SOFT_SOURCES} TARGET_DIRECTORY badger badger_static
    PROPERTIES INCLUDE_DIRECTORIES "${TB_SOFT_INCLUDE_DIRECTORIES}")
# What a tool wrote is not analyzed, as the embedded fonts are not: a finding there is
# the tool's. A shader is one long function, whose values fill more of the stack than
# the analyzer lets a function use.
if(TB_ENABLE_STATIC_ANALYSIS AND MSVC)
    set(TB_NOT_ANALYZED "/analyze-" CACHE INTERNAL "Options that leave a source unanalyzed")
elseif(TB_ENABLE_STATIC_ANALYSIS AND CMAKE_C_COMPILER_ID STREQUAL "GNU")
    set(TB_NOT_ANALYZED "-fno-analyzer" CACHE INTERNAL "Options that leave a source unanalyzed")
else()
    set(TB_NOT_ANALYZED "" CACHE INTERNAL "Options that leave a source unanalyzed")
endif()
set_property(SOURCE ${TB_SOFT_SHADERS} TARGET_DIRECTORY badger badger_static
    APPEND PROPERTY COMPILE_OPTIONS "${TB_NOT_ANALYZED}")
set(TB_RHI_SOURCES ${TB_RHI_SOURCES} CACHE INTERNAL "Render hardware interface sources")
target_sources(badger PRIVATE ${TB_RHI_SOURCES})
target_sources(badger_static PRIVATE ${TB_RHI_SOURCES})
