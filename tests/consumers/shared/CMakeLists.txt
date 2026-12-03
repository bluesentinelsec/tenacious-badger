cmake_minimum_required(VERSION 3.25)
project(BadgerSharedConsumer LANGUAGES C)
find_package(TenaciousBadger CONFIG REQUIRED)
add_executable(shared_consumer main.c)
target_link_libraries(shared_consumer PRIVATE TenaciousBadger::badger)
set_target_properties(shared_consumer PROPERTIES
    C_STANDARD 17 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF
    MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# The installed library records a soname or an @rpath install name. The
# consumer records the directory that holds it, so it runs without
# LD_LIBRARY_PATH or DYLD_LIBRARY_PATH.
foreach(config DEBUG RELEASE RELWITHDEBINFO MINSIZEREL)
    get_target_property(tb_shared TenaciousBadger::badger "IMPORTED_LOCATION_${config}")
    if(tb_shared AND NOT tb_shared MATCHES "NOTFOUND$")
        cmake_path(GET tb_shared PARENT_PATH tb_shared_dir)
        set_property(TARGET shared_consumer PROPERTY "BUILD_RPATH_${config}" "${tb_shared_dir}")
    endif()
endforeach()
get_target_property(tb_shared TenaciousBadger::badger IMPORTED_LOCATION)
if(tb_shared AND NOT tb_shared MATCHES "NOTFOUND$")
    cmake_path(GET tb_shared PARENT_PATH tb_shared_dir)
    set_property(TARGET shared_consumer PROPERTY BUILD_RPATH "${tb_shared_dir}")
endif()

include("${CMAKE_CURRENT_LIST_DIR}/../../../cmake/WindowsSigning.cmake")
tb_sign_windows_target(shared_consumer)
enable_testing()
add_test(NAME shared.installed_sdk COMMAND shared_consumer)
if(WIN32)
    # badger.dll is installed beside badger.exe, in bin/.
    set_tests_properties(shared.installed_sdk PROPERTIES
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${TB_PREFIX}/bin")
endif()
tb_add_windows_signing_tests()
