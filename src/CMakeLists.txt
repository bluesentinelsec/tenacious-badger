add_library(badger SHARED)
add_library(TenaciousBadger::badger ALIAS badger)
add_library(badger_static STATIC)
add_library(TenaciousBadger::badger_static ALIAS badger_static)
foreach(target badger badger_static)
    target_include_directories(${target} PUBLIC
        "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>"
        "$<BUILD_INTERFACE:${PROJECT_BINARY_DIR}/generated>"
        "$<INSTALL_INTERFACE:include>")
    tb_configure_target(${target})
    tb_analyze_target(${target})
endforeach()
# The C library's math functions are in a library of their own on Linux, and
# badger/math.h calls them from its inline functions, so its users link it too.
include(CheckLibraryExists)
# Programs built from the engine's sources, in place of linking a library,
# link TB_MATH_LIBRARIES themselves.
check_library_exists(m sqrtf "" TB_HAVE_LIBM)
if(TB_HAVE_LIBM)
    set(TB_MATH_LIBRARIES m CACHE INTERNAL "The C library's math functions, where separate")
else()
    set(TB_MATH_LIBRARIES "" CACHE INTERNAL "The C library's math functions, where separate")
endif()
target_link_libraries(badger PUBLIC ${TB_MATH_LIBRARIES})
target_link_libraries(badger_static PUBLIC ${TB_MATH_LIBRARIES})
target_compile_definitions(badger PRIVATE TB_BUILDING_BADGER)
target_compile_definitions(badger_static PUBLIC TB_STATIC)
if(NOT TB_BUILD_SHARED_LIBRARY)
    if(TB_BUILD_STUDIO OR TB_BUILD_TESTS)
        message(FATAL_ERROR "TB_BUILD_SHARED_LIBRARY=OFF builds the static library alone: "
            "turn off TB_BUILD_STUDIO and TB_BUILD_TESTS too")
    endif()
    set_target_properties(badger PROPERTIES EXCLUDE_FROM_ALL ON)
endif()
set_target_properties(badger PROPERTIES
    VERSION "${PROJECT_VERSION}"
    SOVERSION "${PROJECT_VERSION_MAJOR}")
if(NOT TB_USE_DEFAULT_PLATFORM_ADAPTER)
    # Only what TB_API marks is exported. The default adapter is standard C,
    # which has no way to mark a symbol: its TB_API is empty, so hiding the
    # rest would leave a shared library that exports nothing.
    set_target_properties(badger PROPERTIES
        C_VISIBILITY_PRESET hidden CXX_VISIBILITY_PRESET hidden)
endif()
# The static library is also linked into shared ones, a project's own, which give their
# programs none of its functions.
set_target_properties(badger_static PROPERTIES POSITION_INDEPENDENT_CODE ON)
if(NOT TB_USE_DEFAULT_PLATFORM_ADAPTER)
    set_target_properties(badger_static PROPERTIES
        C_VISIBILITY_PRESET hidden CXX_VISIBILITY_PRESET hidden)
endif()
add_dependencies(badger tb_version)
add_dependencies(badger_static tb_version)
add_subdirectory(core)
add_subdirectory(platform)
# After core and platform, whose sources its compiler is built from.
add_subdirectory(mruby)
add_subdirectory(jobs)
add_subdirectory(anim)
add_subdirectory(codec)
add_subdirectory(media)
add_subdirectory(audio)
add_subdirectory(serialize)
add_subdirectory(sound)
add_subdirectory(effects)
add_subdirectory(instruments)
add_subdirectory(sequence)
add_subdirectory(midi)
add_subdirectory(band)
add_subdirectory(score)
add_subdirectory(music)
add_subdirectory(data)
add_subdirectory(save)
add_subdirectory(font)
add_subdirectory(vfs)
add_subdirectory(script)
add_subdirectory(ruby_format)
add_subdirectory(doc)
add_subdirectory(terminal)
add_subdirectory(edit)
add_subdirectory(repl)
add_subdirectory(shader)
add_subdirectory(rhi)
add_subdirectory(render)
add_subdirectory(ui)
add_subdirectory(gui)
add_subdirectory(menus)
add_subdirectory(settings)
add_subdirectory(project)
add_subdirectory(tool)
add_subdirectory(builder)
add_subdirectory(scene)
add_subdirectory(input)
add_subdirectory(game)
add_subdirectory(host)
add_subdirectory(app)
add_subdirectory(module)
tb_strip_release(badger)

# The engine's modules call one another across source files, and a compiler
# that sees one file at a time can neither inline those calls nor shape a
# function to its callers. Release builds of the shared library are therefore
# optimized as a whole when they are linked, wherever the toolchain can do it.
# Nothing selects this and nothing else changes: a toolchain that cannot builds
# as before. The static library is left alone, because an archive of objects
# meant for link-time optimization can only be linked by the same version of
# the same compiler, and the SDK ships that archive to others.
include(CheckIPOSupported)
check_ipo_supported(RESULT tb_ipo_supported OUTPUT tb_ipo_output LANGUAGES C)
if(tb_ipo_supported)
    set_target_properties(badger PROPERTIES INTERPROCEDURAL_OPTIMIZATION_RELEASE ON)
else()
    message(STATUS "badger: Release is not optimized at link time; the toolchain cannot")
endif()
