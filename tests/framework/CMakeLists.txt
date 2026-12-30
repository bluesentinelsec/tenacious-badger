# The unit test framework: TenaciousBadger::badger_test, which is installed with
# the SDK for a project's own tests. It is independent of the engine, so that it
# can test the engine's lowest layers, and no program that ships links it.

# The framework's headers contain no compiler checks; the build selects
# compiler-specific support here, as it does for the engine's api.h.
if(CMAKE_C_COMPILER_ID MATCHES "^(GNU|Clang|AppleClang)$")
    set(TB_TEST_PRINTF_FORMAT_ATTRIBUTE
        "__attribute__((format(printf, format_index, arguments_index)))")
elseif(MSVC)
    # MSVC checks printf formats itself and has no attribute for user functions.
    set(TB_TEST_PRINTF_FORMAT_ATTRIBUTE "")
else()
    message(FATAL_ERROR "Unsupported compiler: ${CMAKE_C_COMPILER_ID}")
endif()
configure_file(include/badger/test_config.h.in
    "${CMAKE_CURRENT_BINARY_DIR}/generated/badger/test_config.h" @ONLY)

if(WIN32)
    set(TB_TEST_PLATFORM_SOURCE src/platform/win32.c)
elseif(UNIX)
    set(TB_TEST_PLATFORM_SOURCE src/platform/posix.c)
else()
    message(FATAL_ERROR
        "The test framework has no platform adapter for ${CMAKE_SYSTEM_NAME}; "
        "add one under tests/framework/src/platform")
endif()

function(tb_test_add_framework_library target)
    add_library(${target} STATIC
        src/checks.c
        src/options.c
        src/pattern.c
        src/random.c
        src/report.c
        src/runner.c
        src/support.c
        "${TB_TEST_PLATFORM_SOURCE}")
    target_include_directories(${target} PUBLIC
        "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
        "$<BUILD_INTERFACE:${CMAKE_CURRENT_BINARY_DIR}/generated>"
        "$<INSTALL_INTERFACE:include>")
    tb_configure_target(${target})
endfunction()

tb_test_add_framework_library(badger_test)
add_library(TenaciousBadger::badger_test ALIAS badger_test)
if(TB_SANITIZER)
    # Standalone sanitizer executables link an instrumented copy, so the
    # framework's own code is checked along with the code under test.
    tb_test_add_framework_library(tb_test_sanitized)
    target_compile_definitions(tb_test_sanitized PRIVATE TB_TEST_SANITIZED)
    tb_enable_sanitizers(tb_test_sanitized)
endif()

include(cmake/BadgerTest.cmake)
if(PROJECT_IS_TOP_LEVEL)
    install(TARGETS badger_test EXPORT TenaciousBadgerTargets ARCHIVE DESTINATION lib)
    install(FILES include/badger/test.h
        "${CMAKE_CURRENT_BINARY_DIR}/generated/badger/test_config.h" DESTINATION include/badger)
    install(FILES cmake/BadgerTest.cmake cmake/BadgerTestScan.cmake cmake/BadgerTestMain.c
        DESTINATION lib/cmake/TenaciousBadger)
endif()
if(TB_BUILD_TESTS)
    add_subdirectory(selftest)
endif()
