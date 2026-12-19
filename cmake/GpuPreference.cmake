include_guard(GLOBAL)

# A Windows executable of the project asks hybrid-graphics laptops for their
# discrete GPU, so that OpenGL draws on the same GPU as Direct3D's
# high-performance adapter (docs/rhi.md, OpenGL on Windows). The exports must
# be in the executable's image; in the engine library the drivers ignore them.
function(tb_prefer_discrete_gpu target)
    if(NOT WIN32 OR TB_USE_DEFAULT_PLATFORM_ADAPTER)
        return()
    endif()
    get_target_property(target_type ${target} TYPE)
    if(NOT target_type STREQUAL "EXECUTABLE")
        return()
    endif()
    target_sources(${target} PRIVATE "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../src/platform/win32/gpu_preference.c")
endfunction()
