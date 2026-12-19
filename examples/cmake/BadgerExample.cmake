# What every example's CMakeLists.txt includes. It gives an example the
# library, whether the example is built in the library's own tree or alone
# against an installed SDK, and makes each example twice: linked with the
# static library and with the shared one.
#
#     cmake_minimum_required(VERSION 3.25)
#     project(my_example LANGUAGES C)
#     include("${CMAKE_CURRENT_LIST_DIR}/../cmake/BadgerExample.cmake")
#     badger_example(my_example SOURCES main.c)
#     badger_example_test(my_example runs)
#
# An example uses the public headers and nothing else of the tree.

if(NOT TARGET TenaciousBadger::badger_static)
    # Alone: the library is an installed SDK, found by CMAKE_PREFIX_PATH.
    find_package(TenaciousBadger CONFIG REQUIRED)
    set_property(GLOBAL PROPERTY BADGER_EXAMPLE_ALONE TRUE)
    # The project signs every executable it builds on Windows. Signing is a
    # policy of whoever builds, so its module is named from outside
    # (tools/build_examples.py does): an example includes nothing of the
    # library's tree.
    if(TB_CONSUMER_SIGNING_MODULE)
        include("${TB_CONSUMER_SIGNING_MODULE}")
    endif()
    enable_testing()
    if(COMMAND tb_add_windows_signing_tests)
        # Once every program of the example is made.
        cmake_language(DEFER DIRECTORY "${CMAKE_SOURCE_DIR}" CALL tb_add_windows_signing_tests)
    endif()
endif()

# The compiler settings of an example built alone: C17, and the warnings the
# project builds with, as errors.
function(_badger_example_compiler target)
    set_target_properties(${target} PROPERTIES
        C_STANDARD 17 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF
        MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4 /WX /sdl /utf-8
            "$<$<CONFIG:Debug>:/Od>" "$<$<CONFIG:Debug>:/Zi>")
    else()
        target_compile_options(${target} PRIVATE
            -Wall -Wextra -Wpedantic -Werror -Wconversion -Wsign-conversion
            -Wshadow -Wstrict-prototypes -Wmissing-prototypes -Wformat=2
            -Wundef -Wcast-qual -Wwrite-strings -Wswitch-enum -Wdouble-promotion -Wvla
            "$<$<CONFIG:Debug>:-O0>" "$<$<CONFIG:Debug>:-g>" "$<$<CONFIG:Release>:-O3>")
    endif()
endfunction()

# Let an example linked with an installed shared library find it when run
# from its build directory, with no change to the environment.
function(_badger_example_find_shared target)
    if(WIN32)
        add_custom_command(TARGET ${target} POST_BUILD
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different
                "$<TARGET_FILE:TenaciousBadger::badger>" "$<TARGET_FILE_DIR:${target}>"
            VERBATIM)
        return()
    endif()
    foreach(config "" _DEBUG _RELEASE _RELWITHDEBINFO _MINSIZEREL)
        get_target_property(location TenaciousBadger::badger "IMPORTED_LOCATION${config}")
        if(location AND NOT location MATCHES "NOTFOUND$")
            cmake_path(GET location PARENT_PATH directory)
            set_property(TARGET ${target} PROPERTY "BUILD_RPATH${config}" "${directory}")
        endif()
    endforeach()
endfunction()

# badger_example(<name> SOURCES <file>... [INCLUDES <directory>...] [DATA <directory>])
#
# Makes the example's programs: <name>, linked with the static library, and
# <name>_shared, linked with the shared one, from the same sources. DATA
# names a directory copied beside each program as <name>.data, where the
# program finds it from its own location.
function(badger_example name)
    cmake_parse_arguments(PARSE_ARGV 1 arg "" "DATA" "SOURCES;INCLUDES")
    if(NOT arg_SOURCES)
        message(FATAL_ERROR "badger_example(${name}) names no SOURCES")
    endif()
    get_property(alone GLOBAL PROPERTY BADGER_EXAMPLE_ALONE)
    foreach(variant IN ITEMS static shared)
        if(variant STREQUAL "static")
            set(target ${name})
            set(library TenaciousBadger::badger_static)
        else()
            set(target ${name}_shared)
            set(library TenaciousBadger::badger)
        endif()
        if(NOT TARGET ${library})
            continue()
        endif()
        add_executable(${target} ${arg_SOURCES})
        target_link_libraries(${target} PRIVATE ${library})
        if(arg_INCLUDES)
            target_include_directories(${target} PRIVATE ${arg_INCLUDES})
        endif()
        if(alone)
            _badger_example_compiler(${target})
            if(variant STREQUAL "shared")
                _badger_example_find_shared(${target})
            endif()
            if(COMMAND tb_sign_windows_target)
                tb_sign_windows_target(${target})
            endif()
        else()
            # In the library's tree: its own warnings, signing and GPU
            # preference. An example's lines are not counted as covered:
            # they are a consumer's, not the library's.
            tb_sign_windows_target(${target})
            tb_prefer_discrete_gpu(${target})
            tb_configure_compiler(${target})
        endif()
        if(arg_DATA)
            add_custom_command(TARGET ${target} POST_BUILD
                COMMAND "${CMAKE_COMMAND}" -E copy_directory
                    "${CMAKE_CURRENT_SOURCE_DIR}/${arg_DATA}" "$<TARGET_FILE_DIR:${target}>/${name}.data"
                VERBATIM)
        endif()
    endforeach()
    set_property(GLOBAL APPEND PROPERTY BADGER_EXAMPLES ${name})
endfunction()

# badger_example_test(<name> <test> [ARGS <argument>...] [PROPERTIES <property> <value>...])
#
# Runs each of the example's programs as a test: examples.<name>.<test> for
# the static one and examples.<name>.<test>.shared for the shared one. A
# program passes by exiting with 0, or by what PROPERTIES say of it
# (PASS_REGULAR_EXPRESSION, WILL_FAIL and the rest of CTest's).
function(badger_example_test name test)
    cmake_parse_arguments(PARSE_ARGV 2 arg "" "" "ARGS;PROPERTIES")
    foreach(target IN ITEMS ${name} ${name}_shared)
        if(NOT TARGET ${target})
            continue()
        endif()
        set(test_name examples.${name}.${test})
        if(target STREQUAL "${name}_shared")
            string(APPEND test_name ".shared")
        endif()
        add_test(NAME ${test_name} COMMAND ${target} ${arg_ARGS})
        if(arg_PROPERTIES)
            set_tests_properties(${test_name} PROPERTIES ${arg_PROPERTIES})
        endif()
    endforeach()
endfunction()

# badger_example_module(<name> MODULE <module> SOURCES <file>... [FILE_DEFINITION <macro>])
#
# Gives the example <name> a native module (docs/modules.md), built from the
# same sources the two ways a module is, one for each of the example's
# programs. Call it after badger_example(<name> ...).
#
# - <module>_linked is a static module on the static runtime, linked into
#   <name>, which takes it by its descriptor (tb_module_registry_add()).
# - <module> is a shared module, built beside <name>_shared, which loads it
#   while it runs (tb_module_registry_load()). FILE_DEFINITION names a macro
#   that <name>_shared alone is compiled with: the module's file name, as a
#   string, by which the program tells that it loads its module.
function(badger_example_module name)
    cmake_parse_arguments(PARSE_ARGV 1 arg "" "MODULE;FILE_DEFINITION" "SOURCES")
    if(NOT arg_MODULE OR NOT arg_SOURCES)
        message(FATAL_ERROR "badger_example_module(${name}) needs MODULE and SOURCES")
    endif()
    get_property(alone GLOBAL PROPERTY BADGER_EXAMPLE_ALONE)
    set(modules "")
    if(TARGET ${name})
        badger_add_module(NAME ${arg_MODULE}_linked SOURCES ${arg_SOURCES} STATIC RUNTIME static)
        target_link_libraries(${name} PRIVATE ${arg_MODULE}_linked)
        list(APPEND modules ${arg_MODULE}_linked)
    endif()
    if(TARGET ${name}_shared)
        badger_add_module(NAME ${arg_MODULE} SOURCES ${arg_SOURCES} SHARED)
        # A module is loaded from its program's directory, and from nowhere
        # else (tb_module_registry_load()).
        set_target_properties(${arg_MODULE} PROPERTIES
            LIBRARY_OUTPUT_DIRECTORY "$<TARGET_FILE_DIR:${name}_shared>")
        add_dependencies(${name}_shared ${arg_MODULE})
        if(arg_FILE_DEFINITION)
            target_compile_definitions(${name}_shared PRIVATE
                "${arg_FILE_DEFINITION}=\"$<TARGET_FILE_NAME:${arg_MODULE}>\"")
        endif()
        if(alone AND NOT WIN32)
            _badger_example_find_shared(${arg_MODULE})
        endif()
        list(APPEND modules ${arg_MODULE})
    endif()
    foreach(module IN LISTS modules)
        if(alone)
            _badger_example_compiler(${module})
            if(COMMAND tb_sign_windows_target)
                tb_sign_windows_target(${module})
            endif()
        else()
            tb_sign_windows_target(${module})
            tb_configure_compiler(${module})
        endif()
    endforeach()
endfunction()
