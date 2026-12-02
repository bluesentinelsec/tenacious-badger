# The generic tool runner, as badger build builds it for one project
# (src/builder/build_runtime.c, docs/badger-build.md): runner.c, the project's
# generated runner_inputs.c, and the runtime the build installed into its
# cache, linked statically. It is a project of its own, configured by
# badger build, never by the engine's own build:
#
#   CMAKE_PREFIX_PATH       The runtime, installed: its TenaciousBadger package.
#   TB_RUNNER_BINARY        The program's name, the project's binary.
#   TB_RUNNER_INPUTS        The directory of the generated runner_inputs.c.
#   TB_RUNNER_KEY_FILE      For obfuscated data, the key, compiled in hidden.
#   TB_RUNNER_RESOURCE      On Windows, the program's resources: version and icon.
#   TB_WINDOWS_SELF_SIGN, TB_PUBLISHER, TB_WINDOWS_SIGNING_THUMBPRINT
#                           On Windows, how the program is signed.
cmake_minimum_required(VERSION 3.25)
if(CMAKE_HOST_SYSTEM_NAME STREQUAL "Darwin" AND NOT DEFINED CMAKE_OSX_DEPLOYMENT_TARGET)
    set(CMAKE_OSX_DEPLOYMENT_TARGET "13.0" CACHE STRING "Minimum supported macOS")
endif()
project(BadgerToolRunner LANGUAGES C)
if(WIN32)
    enable_language(RC)
endif()

foreach(input TB_RUNNER_BINARY TB_RUNNER_INPUTS)
    if(NOT ${input})
        message(FATAL_ERROR "The tool runner is built by badger build, which gives ${input}")
    endif()
endforeach()
find_package(TenaciousBadger CONFIG REQUIRED)

add_executable(tool_runner "${CMAKE_CURRENT_LIST_DIR}/runner.c"
    "${TB_RUNNER_INPUTS}/runner_inputs.c")
target_include_directories(tool_runner PRIVATE "${CMAKE_CURRENT_LIST_DIR}")
target_link_libraries(tool_runner PRIVATE TenaciousBadger::badger_static)
set_target_properties(tool_runner PROPERTIES
    OUTPUT_NAME "${TB_RUNNER_BINARY}"
    C_STANDARD 17 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF
    MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
if(MSVC)
    target_compile_options(tool_runner PRIVATE /W4 /WX /utf-8)
else()
    target_compile_options(tool_runner PRIVATE -Wall -Wextra -Werror)
endif()
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    # Static but for the C library: no libgcc_s to find on another machine.
    target_link_options(tool_runner PRIVATE -static-libgcc)
endif()

if(TB_RUNNER_KEY_FILE)
    tb_add_package_key(tool_runner FUNCTION tb_runner_key KEY_FILE "${TB_RUNNER_KEY_FILE}")
    target_compile_definitions(tool_runner PRIVATE TB_RUNNER_OBFUSCATED=1)
else()
    target_compile_definitions(tool_runner PRIVATE TB_RUNNER_OBFUSCATED=0)
endif()

if(WIN32)
    if(TB_RUNNER_RESOURCE)
        target_sources(tool_runner PRIVATE "${TB_RUNNER_RESOURCE}")
    endif()
    include("${CMAKE_CURRENT_LIST_DIR}/../../../cmake/WindowsSigning.cmake")
    tb_sign_windows_target(tool_runner)
endif()

install(TARGETS tool_runner RUNTIME DESTINATION .)
