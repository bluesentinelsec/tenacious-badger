# The engine is C, and its public headers are C++ too: a program in C++ reads every one
# of them and links each variant of the library. The engine itself needs no C++ compiler,
# so where there is none this says so and builds nothing.
include(CheckLanguage)
check_language(CXX)
if(NOT CMAKE_CXX_COMPILER)
    message(STATUS "No C++ compiler: the public headers are not tested as C++")
    return()
endif()
enable_language(CXX)

file(GLOB tb_cpp_headers CONFIGURE_DEPENDS
    "${PROJECT_SOURCE_DIR}/include/badger/*.h"
    "${PROJECT_SOURCE_DIR}/tests/framework/include/badger/*.h")
set(tb_cpp_source "${CMAKE_CURRENT_BINARY_DIR}/every_header.cpp")
add_custom_command(OUTPUT "${tb_cpp_source}"
    COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/write_sources.py"
        "${tb_cpp_source}" "${PROJECT_SOURCE_DIR}/include/badger"
        "${PROJECT_SOURCE_DIR}/tests/framework/include/badger"
    DEPENDS write_sources.py ${tb_cpp_headers}
    COMMENT "Writing the C++ source that reads every public header"
    VERBATIM)
# One target makes it, for both programs that compile it.
add_custom_target(tb_cpp_source DEPENDS "${tb_cpp_source}")

foreach(variant IN ITEMS static shared)
    set(target tb_cpp_${variant}_tests)
    set(library TenaciousBadger::badger_static)
    if(variant STREQUAL "shared")
        set(library TenaciousBadger::badger)
    endif()
    badger_add_test_executable(${target} SOURCES cpp_test.cpp LIBRARIES ${library}
        FRAMEWORK badger_test SUFFIX .${variant})
    target_sources(${target} PRIVATE "${tb_cpp_source}")
    add_dependencies(${target} tb_cpp_source)
    target_include_directories(${target} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    tb_configure_target(${target})
    # A header is as strict in C++ as it is in C. -Wextra is not asked for by its name:
    # in C++ alone, it holds that a structure must name every member or none.
    if(MSVC)
        target_compile_options(${target} PRIVATE
            "$<$<COMPILE_LANGUAGE:CXX>:/W4;/WX;/permissive-;/utf-8;/Zc:__cplusplus>")
    else()
        target_compile_options(${target} PRIVATE
            "$<$<COMPILE_LANGUAGE:CXX>:-Wall;-Wpedantic;-Werror;-Wconversion>"
            "$<$<COMPILE_LANGUAGE:CXX>:-Wsign-conversion;-Wshadow;-Wcast-qual;-Wundef>")
    endif()
    # C++20 names the members of a structure as C does, as the engine's own starting
    # values do.
    set_target_properties(${target} PROPERTIES
        CXX_STANDARD 20 CXX_STANDARD_REQUIRED YES CXX_EXTENSIONS NO)
endforeach()
