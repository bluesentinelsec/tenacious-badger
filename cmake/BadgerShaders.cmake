# The engine's shader libraries, for a program that draws (docs/consuming.md).
#
# The renderer finds the shaders of its device's backend in a shader library,
# `Shaders/<backend>.tbsl`, beside the program (docs/shaders.md). The engine's
# build compiles one for each backend of its platform, and the SDK carries
# them. A program takes them with one line:
#
#   badger_target_shaders(my_game)
#
# After my_game is built, the libraries are copied to `Shaders/` beside it,
# or into the `Resources/Shaders` of a macOS bundle: where tb_app_run()
# looks, and where a program with a renderer of its own mounts its shader
# files (tb_renderer_options::shader_vfs).
#
#   badger_shader_backends(<variable>)
#
# sets the variable to the backends whose libraries a program is given:
# "d3d12;d3d11;opengl;vulkan;software" on Windows, "metal;opengl;software" on
# macOS, "opengl;vulkan;software" on Linux, and nothing where the engine was built without
# them.
#
# The same two functions serve a program that builds the engine in its own
# tree (FetchContent, with TB_BUILD_SHADERS on) and one that found an
# installed SDK (find_package).

# Run as a script, this file is the copy itself:
#   cmake -DBADGER_SHADERS_FROM=<directory> -DBADGER_SHADERS_TO=<directory>
#         -DBADGER_SHADERS_LOCK=<file> -P BadgerShaders.cmake
# Copies that name the same lock file take turns.
if(CMAKE_SCRIPT_MODE_FILE)
    if(NOT BADGER_SHADERS_FROM OR NOT BADGER_SHADERS_TO OR NOT BADGER_SHADERS_LOCK)
        message(FATAL_ERROR
            "BadgerShaders.cmake: BADGER_SHADERS_FROM, BADGER_SHADERS_TO and BADGER_SHADERS_LOCK are required")
    endif()
    file(GLOB badger_shader_files "${BADGER_SHADERS_FROM}/*.tbsl")
    if(NOT badger_shader_files)
        message(FATAL_ERROR
            "badger_target_shaders: there is no shader library in ${BADGER_SHADERS_FROM}. "
            "They are written when the engine is built with TB_BUILD_SHADERS=ON: build it, "
            "or install it, again.")
    endif()
    file(REAL_PATH "${BADGER_SHADERS_FROM}" badger_shaders_from)
    file(MAKE_DIRECTORY "${BADGER_SHADERS_TO}")
    file(REAL_PATH "${BADGER_SHADERS_TO}" badger_shaders_to)
    # A program built into the engine's own output directory has them already.
    if(NOT badger_shaders_from STREQUAL badger_shaders_to)
        # Programs of one directory share its Shaders, and a parallel build
        # finishes them at the same time. file(COPY) removes a file before it
        # writes it again, so a second copy at once would take away what the
        # first is writing. The lock is held until this process ends.
        file(LOCK "${BADGER_SHADERS_LOCK}")
        file(COPY ${badger_shader_files} DESTINATION "${BADGER_SHADERS_TO}")
    endif()
    return()
endif()

include_guard(GLOBAL)

set_property(GLOBAL PROPERTY BADGER_SHADERS_MODULE "${CMAKE_CURRENT_LIST_FILE}")
# Where the engine's build writes the libraries (tools/shaderc), when this
# file is included by that build and not by an installed package, which
# names its own in BADGER_SHADERS_INSTALLED before it includes this.
set_property(GLOBAL PROPERTY BADGER_SHADERS_BUILT "${PROJECT_BINARY_DIR}/bin/Shaders")

# The backends of the platform this build is for whose shaders are compiled
# ahead of time. D3D12's are DXIL, compiled by DXC; D3D11's are DXBC,
# compiled by D3DCompiler, part of Windows; the others are written by the
# engine's own compiler, and the software renderer's name the C it was built
# with. The default platform adapter has no window, so only the backends that
# need none keep theirs.
function(_badger_shader_backends_of_build output)
    set(backends "")
    if(WIN32)
        list(APPEND backends d3d12 d3d11)
        if(NOT TB_USE_DEFAULT_PLATFORM_ADAPTER)
            list(APPEND backends opengl vulkan)
        endif()
    elseif(APPLE AND NOT TB_USE_DEFAULT_PLATFORM_ADAPTER)
        list(APPEND backends metal opengl)
    elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NOT TB_USE_DEFAULT_PLATFORM_ADAPTER)
        list(APPEND backends opengl vulkan)
    endif()
    # The software renderer draws on every platform, once the platform has an
    # adapter: badger-shaderc writes no file through the default one.
    if(NOT TB_USE_DEFAULT_PLATFORM_ADAPTER)
        list(APPEND backends software)
    endif()
    set(${output} "${backends}" PARENT_SCOPE)
endfunction()

# badger_shader_backends(<variable>)
function(badger_shader_backends output)
    get_property(installed GLOBAL PROPERTY BADGER_SHADERS_INSTALLED)
    set(backends "")
    if(installed)
        # An installed SDK: the libraries it holds.
        file(GLOB libraries "${installed}/*.tbsl")
        list(SORT libraries)
        foreach(library IN LISTS libraries)
            cmake_path(GET library STEM backend)
            list(APPEND backends "${backend}")
        endforeach()
    elseif(TB_BUILD_SHADERS)
        _badger_shader_backends_of_build(backends)
    endif()
    set(${output} "${backends}" PARENT_SCOPE)
endfunction()

# badger_target_shaders(<target>...)
function(badger_target_shaders)
    if(NOT ARGN)
        message(FATAL_ERROR "badger_target_shaders: name a target")
    endif()
    get_property(module GLOBAL PROPERTY BADGER_SHADERS_MODULE)
    get_property(installed GLOBAL PROPERTY BADGER_SHADERS_INSTALLED)
    if(installed)
        set(from "${installed}")
    elseif(TB_BUILD_SHADERS)
        # Built in this tree: where tools/shaderc writes them.
        get_property(from GLOBAL PROPERTY BADGER_SHADERS_BUILT)
    else()
        message(FATAL_ERROR
            "badger_target_shaders(${ARGN}): this build of Tenacious Badger compiles no shader "
            "library, because TB_BUILD_SHADERS is OFF, as it is by default where another "
            "project builds the engine in its tree. Turn it on before the engine is added:\n"
            "  set(TB_BUILD_SHADERS ON CACHE BOOL \"\" FORCE)\n"
            "  FetchContent_MakeAvailable(tenacious_badger)")
    endif()
    foreach(target IN LISTS ARGN)
        if(NOT TARGET ${target})
            message(FATAL_ERROR "badger_target_shaders(${target}): there is no such target")
        endif()
        get_target_property(bundle ${target} MACOSX_BUNDLE)
        if(APPLE AND bundle)
            set(to "$<TARGET_BUNDLE_CONTENT_DIR:${target}>/Resources/Shaders")
        else()
            set(to "$<TARGET_FILE_DIR:${target}>/Shaders")
        endif()
        add_custom_command(TARGET ${target} POST_BUILD
            COMMAND "${CMAKE_COMMAND}" "-DBADGER_SHADERS_FROM=${from}" "-DBADGER_SHADERS_TO=${to}"
                "-DBADGER_SHADERS_LOCK=${CMAKE_BINARY_DIR}/CMakeFiles/badger_shaders.lock" -P "${module}"
            VERBATIM)
        if(NOT installed)
            # The libraries are written before the program that carries them
            # is. The target is tools/shaderc's, which may be defined later.
            add_dependencies(${target} badger_shaders)
        endif()
    endforeach()
endfunction()
