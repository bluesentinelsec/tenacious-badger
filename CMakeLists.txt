cmake_minimum_required(VERSION 3.25)

set(TB_MACOS_MINIMUM "13.0")
if(CMAKE_HOST_SYSTEM_NAME STREQUAL "Darwin" AND NOT DEFINED CMAKE_OSX_DEPLOYMENT_TARGET)
    set(CMAKE_OSX_DEPLOYMENT_TARGET "${TB_MACOS_MINIMUM}" CACHE STRING "Minimum supported macOS")
endif()

file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" TB_VERSION LIMIT_COUNT 1)
if(NOT TB_VERSION MATCHES "^0\\.[0-9]+\\.[0-9]+$")
    message(FATAL_ERROR "VERSION must contain a development semantic version: 0.x.y")
endif()
project(TenaciousBadger VERSION "${TB_VERSION}" LANGUAGES C)

set(TB_PUBLISHER "bluesentinelsec")
set(TB_APP_ID "io.github.${TB_PUBLISHER}.badger")
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
if(WIN32)
    enable_language(RC)
    add_compile_definitions("$<$<COMPILE_LANGUAGE:C,CXX>:TB_GL_CALL=__stdcall>")
endif()

option(TB_BUILD_AS_CPP
    "Compile the engine with the C++ compiler, as C++20; it is C17, and builds as C, without this" OFF)
if(TB_BUILD_AS_CPP)
    enable_language(CXX)
else()
    set(CMAKE_C_STANDARD 17)
    set(CMAKE_C_STANDARD_REQUIRED ON)
    set(CMAKE_C_EXTENSIONS OFF)
endif()
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}/bin")
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}/bin")
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}/lib")
foreach(config DEBUG RELEASE RELWITHDEBINFO MINSIZEREL)
    set(CMAKE_RUNTIME_OUTPUT_DIRECTORY_${config} "${PROJECT_BINARY_DIR}/bin")
    set(CMAKE_LIBRARY_OUTPUT_DIRECTORY_${config} "${PROJECT_BINARY_DIR}/bin")
    set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY_${config} "${PROJECT_BINARY_DIR}/lib")
endforeach()

option(TB_BUILD_STUDIO "Build badger, the studio: the host application, with every demo on its home screen"
    ${PROJECT_IS_TOP_LEVEL})
option(TB_BUILD_SHADERS
    "Build badger-shaderc, and compile the engine's shaders ahead of time into shader libraries"
    ${PROJECT_IS_TOP_LEVEL})
option(TB_BUILD_TESTS "Build the in-house test harness" ${PROJECT_IS_TOP_LEVEL})
option(TB_BUILD_SHARED_LIBRARY
    "Build and install the shared library; OFF builds the static one alone, as badger build's runtime is"
    ON)
option(TB_BUILD_DATA_TOOL "Build badger-data, which checks and formats project and scene files"
    ${PROJECT_IS_TOP_LEVEL})
option(TB_BUILD_BENCHMARKS "Build the benchmarks of the foundation modules" ${PROJECT_IS_TOP_LEVEL})
# The examples are tests of the library as a consumer sees it: a build that
# leaves the tests out (the libraries alone, as `badger build` makes its
# runtime) leaves them out too.
option(TB_BUILD_EXAMPLES
    "Build the examples: programs that consume the library as an outside project does"
    ${TB_BUILD_TESTS})
# A project that builds the engine in its own tree may have a compiler that the
# engine was not yet built with, whose new warnings are not that project's to fix.
option(TB_WARNINGS_AS_ERRORS "Fail the build on a compiler warning in the engine's sources"
    ${PROJECT_IS_TOP_LEVEL})
option(TB_ENABLE_SANITIZERS
    "Add standalone Debug test binaries with AddressSanitizer and UndefinedBehaviorSanitizer" OFF)
option(TB_ENABLE_THREAD_SANITIZER
    "Add standalone Debug test binaries with ThreadSanitizer, in place of the other sanitizers"
    OFF)
option(TB_USE_DEFAULT_PLATFORM_ADAPTER
    "Build with the platform adapter whose every function reports \"not implemented\"" OFF)
option(TB_ENABLE_STATIC_ANALYSIS
    "Analyze every project-owned target with the compiler's static analyzer" OFF)
option(TB_ENABLE_COVERAGE
    "Record which lines of the engine the tests run, with the compiler's instrumentation" OFF)
option(TB_SCRIPT_DEBUGGER
    "Build the Ruby debugger's hook into the VM of every configuration but Release, which carries none"
    ON)
# A project that builds the engine in its own tree installs its own program or library,
# which this would put the engine's library, headers and licenses beside.
option(TB_INSTALL_SDK "Install the engine's libraries, headers and CMake package"
    ${PROJECT_IS_TOP_LEVEL})
# make install and build install pass this. ON installs Debug; the default
# installs Release. A single-config build that asks for Debug must be Debug.
option(TB_INSTALL_DEBUG "Install the Debug build instead of Release" OFF)
if(TB_INSTALL_DEBUG AND NOT CMAKE_CONFIGURATION_TYPES AND NOT CMAKE_BUILD_TYPE STREQUAL "Debug")
    message(FATAL_ERROR
        "TB_INSTALL_DEBUG=ON installs a Debug build. "
        "Configure with -DCMAKE_BUILD_TYPE=Debug.")
endif()
set(TB_EMBED_FONTS "defaults" CACHE STRING
    "Which fonts of resources/fonts the engine library carries: defaults (the families of the default font roles), all, or none")
set_property(CACHE TB_EMBED_FONTS PROPERTY STRINGS all defaults none)

include(cmake/WindowsSigning.cmake)
# tb_add_package_key, for the engine's tests and for games that build it in their tree.
include(cmake/BadgerPackageKey.cmake)
include(cmake/BadgerModule.cmake)
include(cmake/BadgerShaders.cmake)
include(cmake/BadgerFiles.cmake)
include(cmake/StaticAnalysis.cmake)
include(cmake/Coverage.cmake)
include(cmake/GpuPreference.cmake)
include(cmake/CompilerWarnings.cmake)
include(cmake/Sanitizers.cmake)
include(cmake/EmbedFonts.cmake)
# badger_project, for a project that builds the engine in its own tree.
set_property(GLOBAL PROPERTY BADGER_MACOS_DEPLOYMENT_TARGET "${TB_MACOS_MINIMUM}")
include(cmake/BadgerProject.cmake)
# The release is VERSION. A git checkout also records its abbreviated commit
# as semver build metadata, rewritten at build time when HEAD changes.
# PROJECT_* is this engine, including when a parent adds it with FetchContent.
# CMAKE_SOURCE_DIR would be that parent.
set(TB_VERSION_HEADER "${PROJECT_BINARY_DIR}/generated/badger/version.h")
execute_process(COMMAND "${CMAKE_COMMAND}"
    -DSOURCE_DIR=${PROJECT_SOURCE_DIR} -DOUTPUT=${TB_VERSION_HEADER}
    -P "${PROJECT_SOURCE_DIR}/cmake/WriteVersion.cmake" COMMAND_ERROR_IS_FATAL ANY)
add_custom_target(tb_version
    COMMAND "${CMAKE_COMMAND}" -DSOURCE_DIR=${PROJECT_SOURCE_DIR} -DOUTPUT=${TB_VERSION_HEADER}
        -P "${PROJECT_SOURCE_DIR}/cmake/WriteVersion.cmake"
    BYPRODUCTS "${TB_VERSION_HEADER}"
    VERBATIM)
# The debugger's hook (badger/script.h): every target is built with it or
# without, as the VM's state has it or not.
if(TB_SCRIPT_DEBUGGER)
    add_compile_definitions("$<$<NOT:$<CONFIG:Release>>:TB_SCRIPT_DEBUGGER>")
endif()
add_subdirectory(src)
# The test framework, for this project's tests and, installed, for others'. Its
# own tests are CTest's, which takes only those added after enable_testing().
if(TB_BUILD_TESTS)
    enable_testing()
endif()
if(PROJECT_IS_TOP_LEVEL OR TB_BUILD_TESTS)
    add_subdirectory(tests/framework)
else()
    add_subdirectory(tests/framework EXCLUDE_FROM_ALL)
endif()
# badger-pack and badger-icon, which badger_target_files() and badger_project()
# run. A project that builds the engine in its own tree builds them only where it
# calls those.
if(PROJECT_IS_TOP_LEVEL)
    add_subdirectory(tools/pack)
    add_subdirectory(tools/icon)
else()
    add_subdirectory(tools/pack EXCLUDE_FROM_ALL)
    add_subdirectory(tools/icon EXCLUDE_FROM_ALL)
endif()
if(TB_BUILD_STUDIO)
    # The native plugins first: the studio's registry lists them.
    add_subdirectory(plugins)
    add_subdirectory(demo)
    # Where badger finds the runtime's source that badger build compiles
    # (src/builder/build_runtime.c): one line, this source tree. An export
    # carries no such file. make install copies it beside the installed badger.
    file(WRITE "${PROJECT_BINARY_DIR}/bin/badger-runtime-source.txt" "${PROJECT_SOURCE_DIR}\n")
endif()
# The exported application's metadata, once its target exists.
include(cmake/DesktopExports.cmake)
if(TB_INSTALL_SDK)
    include(cmake/InstallSDK.cmake)
endif()

if(TB_BUILD_EXAMPLES)
    enable_testing()
    add_subdirectory(examples)
endif()

if(TB_BUILD_TESTS)
    add_subdirectory(tests)
endif()

if(TB_BUILD_TESTS OR TB_BUILD_EXAMPLES)
    tb_add_windows_signing_tests()
endif()

if(TB_BUILD_BENCHMARKS)
    add_subdirectory(benchmarks)
endif()

if(TB_BUILD_SHADERS)
    add_subdirectory(tools/shaderc)
endif()

if(TB_BUILD_DATA_TOOL)
    add_subdirectory(tools/data)
endif()

include(cmake/Formatting.cmake)
if(PROJECT_IS_TOP_LEVEL)
endif()
