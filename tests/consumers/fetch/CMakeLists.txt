cmake_minimum_required(VERSION 3.25)
project(BadgerFetchConsumer LANGUAGES C)
include(FetchContent)
# A local source override exercises the same integration without any download.
if(NOT TB_SOURCE_ROOT)
    message(FATAL_ERROR "Set TB_SOURCE_ROOT to the Tenacious Badger source directory")
endif()
file(TO_CMAKE_PATH "${TB_SOURCE_ROOT}" TB_SOURCE_ROOT)
# A consumer that draws asks for the engine's shader libraries, which a build
# of the engine in another project's tree leaves out unless asked.
set(TB_BUILD_SHADERS ON CACHE BOOL "Compile the engine's shader libraries" FORCE)
FetchContent_Declare(tenacious_badger SOURCE_DIR "${TB_SOURCE_ROOT}")
FetchContent_MakeAvailable(tenacious_badger)
if(TARGET badger_studio OR TARGET tb_tests)
    message(FATAL_ERROR "Embedded builds must default to libraries only")
endif()
add_executable(fetch_consumer ../static/main.c)
target_link_libraries(fetch_consumer PRIVATE TenaciousBadger::badger)
set_target_properties(fetch_consumer PROPERTIES
    C_STANDARD 17 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
if(WIN32)
    add_custom_command(TARGET fetch_consumer POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different
            "$<TARGET_FILE:badger>" "$<TARGET_FILE_DIR:fetch_consumer>"
        VERBATIM)
endif()
tb_sign_windows_target(fetch_consumer)
enable_testing()
add_test(NAME shared.fetch_content COMMAND fetch_consumer)

# A graphical consumer: the window example's sources, built here as a project
# that fetched the engine would build its own program, with the engine's
# shader libraries copied beside it.
add_executable(fetch_window
    "${TB_SOURCE_ROOT}/examples/window/main.c" "${TB_SOURCE_ROOT}/examples/window/counter.c")
target_link_libraries(fetch_window PRIVATE TenaciousBadger::badger)
set_target_properties(fetch_window PROPERTIES
    C_STANDARD 17 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
if(WIN32)
    add_custom_command(TARGET fetch_window POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different
            "$<TARGET_FILE:badger>" "$<TARGET_FILE_DIR:fetch_window>"
        VERBATIM)
endif()
tb_sign_windows_target(fetch_window)
badger_shader_backends(fetch_shader_backends)
if(fetch_shader_backends)
    badger_target_shaders(fetch_window)
endif()
# 77: no window system here, as on a machine without a display.
add_test(NAME shared.fetch_content_window COMMAND fetch_window --frames 3 --renderer null)
set_tests_properties(shared.fetch_content_window PROPERTIES SKIP_RETURN_CODE 77)
foreach(backend IN LISTS fetch_shader_backends)
    add_test(NAME shared.fetch_content_window_has_its_${backend}_shader_library
        COMMAND fetch_window --shader-library ${backend})
    set_tests_properties(shared.fetch_content_window_has_its_${backend}_shader_library PROPERTIES
        PASS_REGULAR_EXPRESSION "Shaders/${backend}.tbsl holds [1-9][0-9]* shaders")
endforeach()

# A program that carries its files inside it, the engine's shader libraries
# among them (badger_target_files()): the packer is built here, on demand.
add_executable(fetch_carried_files "${TB_SOURCE_ROOT}/examples/carried_files/main.c")
target_link_libraries(fetch_carried_files PRIVATE TenaciousBadger::badger_static)
set_target_properties(fetch_carried_files PROPERTIES
    C_STANDARD 17 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
badger_target_files(fetch_carried_files NAME carried_files_archive SHADERS
    FILES "texts=${TB_SOURCE_ROOT}/examples/carried_files/files")
tb_sign_windows_target(fetch_carried_files)
add_test(NAME shared.fetch_content_carried_files COMMAND fetch_carried_files)
set_tests_properties(shared.fetch_content_carried_files PROPERTIES
    PASS_REGULAR_EXPRESSION "Carried inside the program")

# A project of badger new's, built with the engine in its own tree: its program, with
# badger's icon and shaders, and its test.
add_subdirectory(project)
tb_add_windows_signing_tests()
