include_guard(GLOBAL)

#[[
badger_project([SCREENS] [LIBRARIES <target>...])

Builds the project of the directory's project.json (docs/projects.md): what
`badger new` writes calls it, and it is all that a project's CMakeLists.txt
needs:

  cmake_minimum_required(VERSION 3.25)
  project(Weather-Report LANGUAGES C)
  enable_testing()
  find_package(TenaciousBadger REQUIRED CONFIG)
  badger_project()

Nothing is listed: a file added under src/ or data/ is found by the next build.

  src/            Every .c and .cpp file, in any directories. A header is included
                  by its path from src/: "player/player.h".
  src/main.c      The entry point, or main.cpp, which tests are built without.
  src/**/*_test.c Tests, or *_test.cpp, in cases of TB_TEST() (badger/test.h). Each
                  is a test of CTest's, and none is in the program.
  data/           What the program reads. It is packed into the program, under
                  the names it has in the project: "data/player.png".

A project with .cpp files says `LANGUAGES C CXX`: what is generated for it is in C.

It makes these targets, which a CMakeLists.txt may add to after the call:

  program         The program, named by the manifest's `binary`.
  program_code    The code that the program and its tests share: all but main.
  program_tests   The tests, where there are any.

`cmake --install` installs the program at the top of its prefix, and beside the program of
a Debug build its symbols, where they are not in it. What else the
CMakeLists.txt installs, `badger package` puts beside it.

On Windows the program carries the manifest's icon, name, version, publisher and
copyright, as Explorer shows them. A Release build is stripped, and on macOS the
program runs on the oldest macOS that both the manifest and the engine name.

SCREENS carries the engine's screens, for a game that tb_host_play() runs
(badger/host.h). LIBRARIES are linked to all three. The code includes "badger_project.h", which
is written from the manifest: the project's name, version and the like, and the
archive of its data. An app, which draws, carries the engine's shaders too.
]]
function(badger_project)
    cmake_parse_arguments(PARSE_ARGV 0 arg "SCREENS" "" "LIBRARIES")
    if(arg_UNPARSED_ARGUMENTS)
        message(FATAL_ERROR "badger_project: unknown arguments: ${arg_UNPARSED_ARGUMENTS}")
    endif()
    set(manifest_file "${CMAKE_CURRENT_SOURCE_DIR}/project.json")
    if(NOT EXISTS "${manifest_file}")
        message(FATAL_ERROR "badger_project: ${CMAKE_CURRENT_SOURCE_DIR} has no project.json")
    endif()
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${manifest_file}")
    file(READ "${manifest_file}" manifest)
    foreach(key IN ITEMS type name binary project_version description id)
        string(JSON value ERROR_VARIABLE problem GET "${manifest}" ${key})
        if(problem OR value STREQUAL "")
            message(FATAL_ERROR "badger_project: ${manifest_file} does not say its `${key}`")
        endif()
        set(project_${key} "${value}")
        string(REPLACE "\\" "\\\\" value "${value}")
        string(REPLACE "\"" "\\\"" value "${value}")
        set(PROJECT_JSON_${key} "${value}")
    endforeach()

    if(APPLE)
        badger_project_macos_target("${manifest}")
    endif()
    get_property(several GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
    if(NOT several AND NOT CMAKE_BUILD_TYPE)
        set(CMAKE_BUILD_TYPE Debug CACHE STRING "Debug, Release, RelWithDebInfo or MinSizeRel" FORCE)
    endif()

    set(root "${CMAKE_CURRENT_SOURCE_DIR}/src")
    file(GLOB_RECURSE sources CONFIGURE_DEPENDS "${root}/*.c" "${root}/*.cpp")
    file(GLOB_RECURSE headers CONFIGURE_DEPENDS "${root}/*.h" "${root}/*.hpp")
    badger_project_check_languages("${sources}")
    set(tests "${sources}")
    list(FILTER tests INCLUDE REGEX "_test\\.(c|cpp)$")
    list(FILTER sources EXCLUDE REGEX "_test\\.(c|cpp)$")
    set(main "")
    foreach(file IN ITEMS "${root}/main.c" "${root}/main.cpp")
        if(file IN_LIST sources)
            list(APPEND main "${file}")
        endif()
    endforeach()
    list(LENGTH main count)
    if(count EQUAL 0)
        message(FATAL_ERROR
            "badger_project: ${root} has no main.c or main.cpp, where the program starts")
    elseif(count EQUAL 2)
        message(FATAL_ERROR
            "badger_project: ${root} has both main.c and main.cpp: a program starts in one")
    endif()
    list(REMOVE_ITEM sources "${main}")
    source_group(TREE "${root}" FILES "${main}" ${sources} ${headers} ${tests})

    set(generated "${CMAKE_CURRENT_BINARY_DIR}/generated")
    configure_file("${CMAKE_CURRENT_FUNCTION_LIST_DIR}/badger_project.h.in"
        "${generated}/badger_project.h" @ONLY)

    file(GLOB_RECURSE data CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/data/*")
    set(files "")
    if(data)
        set(files "data=${CMAKE_CURRENT_SOURCE_DIR}/data")
    endif()

    add_executable(program "${main}" ${headers})
    set(targets program)
    set(code "")
    if(sources)
        add_library(program_code OBJECT ${sources})
        list(APPEND targets program_code)
        set(code program_code)
    endif()
    if(tests)
        badger_add_test_executable(program_tests SOURCES ${tests})
        list(APPEND targets program_tests)
    endif()
    foreach(target IN LISTS targets)
        target_include_directories(${target} PRIVATE "${root}" "${generated}")
        badger_project_compile_settings(${target})
        # The shared code brings the libraries with it: named here again, each
        # would be on the linker's command line twice, which Apple's warns of.
        if(target STREQUAL "program_code" OR NOT code)
            target_link_libraries(${target} PUBLIC ${arg_LIBRARIES} TenaciousBadger::badger_static)
        else()
            target_link_libraries(${target} PRIVATE ${code})
        endif()
    endforeach()

    # The same place with every generator: bin/Debug/<binary>.
    set_target_properties(program PROPERTIES OUTPUT_NAME "${project_binary}"
        RUNTIME_OUTPUT_DIRECTORY "$<1:${CMAKE_CURRENT_BINARY_DIR}/bin/$<CONFIG>>")
    badger_project_link_settings(program)
    install(TARGETS program RUNTIME DESTINATION .)
    badger_project_install_symbols(program "${project_binary}")
    if(WIN32)
        badger_project_resources(program "${manifest}" "${generated}")
    endif()
    set(carried "")
    if(arg_SCREENS)
        list(APPEND carried SCREENS)
    endif()
    if(project_type STREQUAL "app")
        list(APPEND carried SHADERS)
        if(WIN32)
            badger_project_prefer_discrete_gpu(program)
        endif()
        # It opens a window, and no console with it. Its entry is main(), as on
        # every other platform.
        set_target_properties(program PROPERTIES WIN32_EXECUTABLE TRUE)
        if(MSVC)
            target_link_options(program PRIVATE "/ENTRY:mainCRTStartup")
        endif()
    endif()
    badger_target_files(program NAME project_files ${carried} EMPTY FILES ${files})
    if(tests)
        badger_target_files(program_tests NAME project_files EMPTY FILES ${files})
    endif()
endfunction()

# Whether the project enabled the language of each source: CMake leaves a file of
# another out of the build without a word.
function(badger_project_check_languages sources)
    get_property(languages GLOBAL PROPERTY ENABLED_LANGUAGES)
    if(NOT C IN_LIST languages)
        message(FATAL_ERROR "badger_project: C is needed, whatever a project is written in: "
            "write LANGUAGES C, or LANGUAGES C CXX, in the call of project()")
    endif()
    list(FILTER sources INCLUDE REGEX "\\.cpp$")
    if(sources AND NOT CXX IN_LIST languages)
        list(GET sources 0 first)
        message(FATAL_ERROR "badger_project: ${first} is C++, which the project does not build: "
            "write LANGUAGES C CXX in the call of project()")
    endif()
endfunction()

# The oldest macOS a program runs on, unless whoever configures it said: the later
# of the manifest's and the engine's, which it is linked to.
function(badger_project_macos_target manifest)
    if(CMAKE_OSX_DEPLOYMENT_TARGET)
        return()
    endif()
    get_property(target GLOBAL PROPERTY BADGER_MACOS_DEPLOYMENT_TARGET)
    string(JSON asked ERROR_VARIABLE problem GET "${manifest}" platforms macos minimum_os)
    if(NOT problem AND asked VERSION_GREATER "${target}")
        set(target "${asked}")
    endif()
    set(CMAKE_OSX_DEPLOYMENT_TARGET "${target}" CACHE STRING "Oldest macOS it runs on" FORCE)
endfunction()

# How a program is linked: without what nothing calls or names in a Release
# build, and on Linux needing no library of the compiler's own.
function(badger_project_link_settings target)
    if(APPLE)
        target_link_options(${target} PRIVATE -Wl,-dead_strip "$<$<CONFIG:Release>:-Wl,-x,-S>")
    elseif(NOT MSVC)
        target_link_options(${target} PRIVATE -static-libgcc -Wl,--gc-sections
            "$<$<LINK_LANGUAGE:CXX>:-static-libstdc++>" "$<$<CONFIG:Release>:-s>")
    endif()
endfunction()

# What a debugger reads of a build that has it, installed beside the program: a .pdb on
# Windows, and a .dSYM on macOS, gathered from the object files, which stay where they were
# compiled. On Linux it is in the program.
function(badger_project_install_symbols target binary)
    if(MSVC)
        install(FILES "$<TARGET_PDB_FILE:${target}>" DESTINATION .
            CONFIGURATIONS Debug RelWithDebInfo)
    elseif(APPLE)
        find_program(BADGER_DSYMUTIL dsymutil REQUIRED)
        install(CODE "
            if(CMAKE_INSTALL_CONFIG_NAME MATCHES \"^(Debug|RelWithDebInfo)$\")
                execute_process(COMMAND \"${BADGER_DSYMUTIL}\" \"$<TARGET_FILE:${target}>\"
                    -o \"\$ENV{DESTDIR}\${CMAKE_INSTALL_PREFIX}/${binary}.dSYM\"
                    COMMAND_ERROR_IS_FATAL ANY)
            endif()")
    endif()
endfunction()

# Asks a laptop with two GPUs for the faster, by what its drivers read in the
# program itself. Drivers read nothing of a library's.
function(badger_project_prefer_discrete_gpu target)
    set(source "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/gpu_preference.c")
    if(NOT EXISTS "${source}")
        set(source "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../src/platform/win32/gpu_preference.c")
    endif()
    target_sources(${target} PRIVATE "${source}")
endfunction()

# What Explorer shows of a program: its icon, name, version, publisher and
# copyright, from the manifest. With no icon of its own it has badger's.
function(badger_project_resources target manifest generated)
    foreach(key IN ITEMS name binary project_version publisher copyright icon)
        string(JSON value ERROR_VARIABLE problem GET "${manifest}" ${key})
        if(problem)
            set(value "")
        endif()
        set(${key} "${value}")
        # In a resource script a quote is doubled, and a backslash escapes.
        string(REPLACE "\\" "\\\\" value "${value}")
        string(REPLACE "\"" "\"\"" value "${value}")
        set(PROJECT_RC_${key} "${value}")
    endforeach()
    if(NOT project_version MATCHES "^([0-9]+)\\.([0-9]+)\\.([0-9]+)")
        message(FATAL_ERROR
            "badger_project: \"project_version\" is not MAJOR.MINOR.PATCH: ${project_version}")
    endif()
    set(PROJECT_RC_numbers "${CMAKE_MATCH_1},${CMAKE_MATCH_2},${CMAKE_MATCH_3}")

    set(picture "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/badger_project.png")
    if(NOT EXISTS "${picture}")
        set(picture "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../resources/icons/badger.png")
    endif()
    if(icon)
        # /Game is the project's own directory.
        string(REGEX REPLACE "^/Game/" "" icon "${icon}")
        get_filename_component(picture "${icon}" ABSOLUTE BASE_DIR "${CMAKE_CURRENT_SOURCE_DIR}")
        if(NOT EXISTS "${picture}")
            message(FATAL_ERROR "badger_project: the manifest's icon is not there: ${picture}")
        endif()
    endif()
    set(tool badger-icon)
    if(TARGET TenaciousBadger::badger-icon)
        set(tool TenaciousBadger::badger-icon)
    endif()
    add_custom_command(OUTPUT "${generated}/program.ico"
        COMMAND ${tool} "${picture}" "${generated}/program.ico"
        DEPENDS ${tool} "${picture}"
        COMMENT "Making the program's icon"
        VERBATIM)
    configure_file("${CMAKE_CURRENT_FUNCTION_LIST_DIR}/badger_project.rc.in"
        "${generated}/program.rc" @ONLY)
    set_source_files_properties("${generated}/program.rc" PROPERTIES
        OBJECT_DEPENDS "${generated}/program.ico"
        COMPILE_DEFINITIONS "$<$<CONFIG:Debug>:PROJECT_DEBUG>")
    target_sources(${target} PRIVATE "${generated}/program.rc" "${generated}/program.ico")
endfunction()

# How a project's own code is compiled: C17 or C++20 with strong warnings, on the C
# runtime that the library is built with.
function(badger_project_compile_settings target)
    set_target_properties(${target} PROPERTIES
        C_STANDARD 17 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF
        CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
    if(NOT MSVC)
        # In C++, -Wextra holds that a structure must name every member or none.
        target_compile_options(${target} PRIVATE -Wall "$<$<COMPILE_LANGUAGE:C>:-Wextra>")
        return()
    endif()
    target_compile_options(${target} PRIVATE /W4 /utf-8)
    # An installed library is linked as it was built: an SDK that holds one
    # configuration is what every program links, and brings its runtime.
    get_target_property(imported TenaciousBadger::badger_static IMPORTED)
    get_target_property(configurations TenaciousBadger::badger_static IMPORTED_CONFIGURATIONS)
    if(imported AND configurations STREQUAL "DEBUG")
        set_target_properties(${target} PROPERTIES MSVC_RUNTIME_LIBRARY "MultiThreadedDebug")
    elseif(imported AND NOT "DEBUG" IN_LIST configurations)
        set_target_properties(${target} PROPERTIES MSVC_RUNTIME_LIBRARY "MultiThreaded")
    else()
        set_target_properties(${target} PROPERTIES
            MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    endif()
endfunction()
