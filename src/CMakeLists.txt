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
set_target_properties(badger PROPERTIES
    C_VISIBILITY_PRESET hidden
    VERSION "${PROJECT_VERSION}"
    SOVERSION "${PROJECT_VERSION_MAJOR}")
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
add_subdirectory(data)
add_subdirectory(font)
add_subdirectory(vfs)
add_subdirectory(script)
add_subdirectory(ruby_format)
add_subdirectory(doc)
add_subdirectory(terminal)
add_subdirectory(shader)
add_subdirectory(rhi)
add_subdirectory(render)
add_subdirectory(ui)
add_subdirectory(gui)
add_subdirectory(menus)
add_subdirectory(settings)
add_subdirectory(project)
add_subdirectory(tool)
add_subdirectory(scene)
add_subdirectory(input)
add_subdirectory(game)
add_subdirectory(host)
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

if(TB_BUILD_BURROW OR TB_BUILD_STUDIO)
    # Burrow's default settings travel in the game's library; the file is
    # edited as text, and the build turns it into a C source.
    set(burrow_defaults_source "${CMAKE_CURRENT_BINARY_DIR}/burrow_defaults.c")
    add_custom_command(OUTPUT "${burrow_defaults_source}"
        COMMAND "${CMAKE_COMMAND}" "-DINPUT=${CMAKE_CURRENT_SOURCE_DIR}/burrow_defaults.cfg"
            "-DOUTPUT=${burrow_defaults_source}" -DNAME=burrow_defaults
            -P "${PROJECT_SOURCE_DIR}/cmake/EmbedText.cmake"
        DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/burrow_defaults.cfg"
            "${PROJECT_SOURCE_DIR}/cmake/EmbedText.cmake"
        COMMENT "Embedding Burrow's default settings"
        VERBATIM)
    # The game, a library of its logic and data that the burrow executable,
    # the studio's Burrow, and the game's tests link: the room, the
    # scene, the controls, the HUD, the
    # menus, and the settings. It is built for those consumers alone, and
    # is not part of the engine's SDK.
    add_library(burrow_game STATIC
        burrow_controls.c burrow_hud.c burrow_menu.c burrow_menus.c
        burrow_rebind.c burrow_room.c burrow_scene.c burrow_settings.c
        "${burrow_defaults_source}")
    target_include_directories(burrow_game PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
    target_link_libraries(burrow_game PUBLIC TenaciousBadger::badger)
    tb_configure_target(burrow_game)
    tb_analyze_target(burrow_game)
    # Burrow's content, resources/burrow/Content: the menus' layout files and
    # their theme, read at run time through a VFS. The build copies it
    # beside the executable, or into a macOS bundle's Resources, where the
    # game and its exports find it, as they find the shader libraries.
    set(TB_BURROW_CONTENT "${PROJECT_SOURCE_DIR}/resources/burrow"
        CACHE INTERNAL "Burrow's content, under Content/")
endif()

if(TB_BUILD_BURROW)
    file(GLOB_RECURSE burrow_content_files CONFIGURE_DEPENDS
        "${TB_BURROW_CONTENT}/Content/*")
    set(burrow_content_destination "$<TARGET_FILE_DIR:burrow>/Content")
    set(burrow_content_stamp "${CMAKE_CURRENT_BINARY_DIR}/burrow_content.stamp")
    # The options menu's file is the host's, which Burrow's menus read too.
    add_custom_command(OUTPUT "${burrow_content_stamp}"
        COMMAND "${CMAKE_COMMAND}" -E copy_directory "${TB_BURROW_CONTENT}/Content"
            "${burrow_content_destination}"
        COMMAND "${CMAKE_COMMAND}" -E copy "${TB_HOST_CONTENT}/Content/UI/options_menu.json"
            "${burrow_content_destination}/UI/options_menu.json"
        COMMAND "${CMAKE_COMMAND}" -E touch "${burrow_content_stamp}"
        DEPENDS ${burrow_content_files} "${TB_HOST_CONTENT}/Content/UI/options_menu.json"
        COMMENT "Copying Burrow's content"
        VERBATIM)
    add_custom_target(burrow_content ALL DEPENDS "${burrow_content_stamp}")
    # The executable: the command line, the window, the game loop, and the
    # menus around the game.
    add_executable(burrow main.c burrow_app.c)
    target_link_libraries(burrow PRIVATE burrow_game)
    # A developer build starts in a window and quits on Escape; Release and
    # MinSizeRel are release builds.
    target_compile_definitions(burrow PRIVATE
        "BURROW_DEVELOPER=$<IF:$<CONFIG:Release,MinSizeRel>,0,1>")
    # A developer build reads its content from the source tree before the
    # copy, so that the menus' files load again as an author saves them; a
    # release build knows no source tree.
    target_compile_definitions(burrow PRIVATE
        "$<$<NOT:$<CONFIG:Release,MinSizeRel>>:BURROW_SOURCE_CONTENT=\"${TB_BURROW_CONTENT}\">"
        "$<$<NOT:$<CONFIG:Release,MinSizeRel>>:BURROW_SOURCE_HOST_CONTENT=\"${TB_HOST_CONTENT}\">")
    add_dependencies(burrow burrow_content)
    tb_configure_target(burrow)
    tb_analyze_target(burrow)
    tb_strip_release(burrow)
endif()

