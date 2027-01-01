# badger build: a tool project shipped as one native program (badger/build.h,
# docs/badger-build.md). How each operating system builds is a host adapter
# under host/, chosen here as the platform adapter is.
include("${PROJECT_SOURCE_DIR}/cmake/PlatformAdapter.cmake")
tb_select_platform_adapter("${CMAKE_SYSTEM_NAME}" "${TB_USE_DEFAULT_PLATFORM_ADAPTER}"
    tb_build_adapter)
if(tb_build_adapter STREQUAL "win32")
    set(tb_build_host_sources "${CMAKE_CURRENT_SOURCE_DIR}/host/build_host_win32.c")
elseif(tb_build_adapter STREQUAL "linux")
    set(tb_build_host_sources "${CMAKE_CURRENT_SOURCE_DIR}/host/build_host_linux.c"
        "${CMAKE_CURRENT_SOURCE_DIR}/host/build_host_unix.c")
elseif(tb_build_adapter STREQUAL "macos")
    set(tb_build_host_sources "${CMAKE_CURRENT_SOURCE_DIR}/host/build_host_macos.c"
        "${CMAKE_CURRENT_SOURCE_DIR}/host/build_host_unix.c")
else()
    set(tb_build_host_sources "${CMAKE_CURRENT_SOURCE_DIR}/host/build_host_default.c")
endif()
set(TB_BUILD_SOURCES
    "${CMAKE_CURRENT_SOURCE_DIR}/build.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/build_dist.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/build_engine.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/build_files.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/build_icon.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/build_key.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/build_links.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/build_metadata.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/build_native.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/build_native_package.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/build_pack.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/build_package.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/build_project.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/build_release.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/build_runtime.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/build_tests.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/build_toolchain.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/build_upgrade.c"
    ${tb_build_host_sources}
    CACHE INTERNAL "Build sources")
target_sources(badger PRIVATE ${TB_BUILD_SOURCES})
target_sources(badger_static PRIVATE ${TB_BUILD_SOURCES})
