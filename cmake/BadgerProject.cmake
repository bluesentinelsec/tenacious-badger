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
  src/main.c      The entry point, or main.cpp, which tests are built without. A
                  library has none.
  include/        A library's headers, which are installed with it.
  src/**/*_test.c Tests, or *_test.cpp, in cases of TB_TEST() (badger/test.h). Each
                  is a test of CTest's, and none is in the program.
  data/           What the program reads, by the names it has in the project:
                  "data/player.png". The manifest's `build.directories` names others.

How those files ship, `build` in the manifest says, and badger_project.h's
`project_files` mounts them the same each way (tb_vfs_mount_carried()):

  "data": "embed"     Compressed, inside the program: the default.
  "data": "archive"   Compressed, in <binary>.bpk beside the program.
  "obfuscate": true   And obfuscated, with a key compiled in, hidden. It is made from the
                      password in the environment's BADGER_PACKAGE_PASSWORD, or else kept
                      in .badger/package.key, made once.

A build whose CMAKE_BUILD_TYPE is Debug packs none of them: it reads the directories
themselves, so that a file that changes is seen without a build. These options of
CMake's, which badger's commands set, say otherwise: BADGER_LIVE_FILES (ON or OFF),
BADGER_DATA (embed or archive), BADGER_OBFUSCATE (ON or OFF), and
BADGER_PACKAGE_KEY_FILE, a file with the key.

A project with .cpp files says `LANGUAGES C CXX`: what is generated for it is in C.

It makes these targets, which a CMakeLists.txt may add to after the call:

  program         The program, named by the manifest's `binary`.
  program_code    The code that the program and its tests share: all but main.
  program_tests   The tests, where there are any.

Of a project whose type is "library" these are `library`, a shared library,
`library_code` and `library_tests`. badger is in it, linked statically, and none of
badger's functions are its own: what its headers mark with <NAME>_API is all that a
program sees, where <NAME> is `binary` in capitals, with _ for each hyphen.
badger_project() defines <NAME>_BUILDING for its own code. It is installed as a CMake
package: a program finds it with find_package(<binary>) and links <binary>::<binary>.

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

    # What the targets are named after: `program`, or `library`.
    set(kind program)
    if(project_type STREQUAL "library")
        set(kind library)
    endif()
    set(root "${CMAKE_CURRENT_SOURCE_DIR}/src")
    file(GLOB_RECURSE sources CONFIGURE_DEPENDS "${root}/*.c" "${root}/*.cpp")
    file(GLOB_RECURSE headers CONFIGURE_DEPENDS "${root}/*.h" "${root}/*.hpp")
    badger_project_check_languages("${sources}")
    set(tests "${sources}")
    list(FILTER tests INCLUDE REGEX "_test\\.(c|cpp)$")
    list(FILTER sources EXCLUDE REGEX "_test\\.(c|cpp)$")
    set(main "")
    if(kind STREQUAL "library" AND NOT sources)
        message(FATAL_ERROR "badger_project: ${root} has no .c or .cpp file for the library")
    endif()
    foreach(file IN ITEMS "${root}/main.c" "${root}/main.cpp")
        if(kind STREQUAL "program" AND file IN_LIST sources)
            list(APPEND main "${file}")
        endif()
    endforeach()
    list(LENGTH main count)
    if(kind STREQUAL "program" AND count EQUAL 0)
        message(FATAL_ERROR
            "badger_project: ${root} has no main.c or main.cpp, where the program starts")
    elseif(count EQUAL 2)
        message(FATAL_ERROR
            "badger_project: ${root} has both main.c and main.cpp: a program starts in one")
    endif()
    list(REMOVE_ITEM sources ${main})
    source_group(TREE "${root}" FILES "${main}" ${sources} ${headers} ${tests})

    set(generated "${CMAKE_CURRENT_BINARY_DIR}/generated")
    configure_file("${CMAKE_CURRENT_FUNCTION_LIST_DIR}/badger_project.h.in"
        "${generated}/badger_project.h" @ONLY)

    badger_project_files("${manifest}" files how)

    if(kind STREQUAL "library")
        add_library(library SHARED ${headers})
    else()
        add_executable(program "${main}" ${headers})
    endif()
    set(targets ${kind})
    set(code "")
    if(sources)
        add_library(${kind}_code OBJECT ${sources})
        list(APPEND targets ${kind}_code)
        set(code ${kind}_code)
    endif()
    if(tests)
        badger_add_test_executable(${kind}_tests SOURCES ${tests})
        list(APPEND targets ${kind}_tests)
    endif()
    foreach(target IN LISTS targets)
        target_include_directories(${target} PRIVATE "${root}" "${generated}")
        badger_project_compile_settings(${target})
        # The shared code brings the libraries with it: named here again, each
        # would be on the linker's command line twice, which Apple's warns of.
        if(target STREQUAL "${kind}_code" OR NOT code)
            target_link_libraries(${target} PUBLIC ${arg_LIBRARIES} TenaciousBadger::badger_static)
        else()
            target_link_libraries(${target} PRIVATE ${code})
        endif()
    endforeach()

    # The same place with every generator: bin/Debug/<binary>.
    set(output "$<1:${CMAKE_CURRENT_BINARY_DIR}/bin/$<CONFIG>>")
    set_target_properties(${kind} PROPERTIES OUTPUT_NAME "${project_binary}"
        RUNTIME_OUTPUT_DIRECTORY "${output}" LIBRARY_OUTPUT_DIRECTORY "${output}"
        ARCHIVE_OUTPUT_DIRECTORY "${output}")
    badger_project_link_settings(${kind})
    if(kind STREQUAL "library")
        badger_project_library(library "${targets}" "${project_binary}" "${project_project_version}")
    else()
        install(TARGETS program RUNTIME DESTINATION .)
        badger_project_install_symbols(program "." "${project_binary}")
    endif()
    if(WIN32)
        badger_project_resources(${kind} "${manifest}" "${generated}")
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
    if("archive" IN_LIST how)
        list(REMOVE_ITEM how "archive")
        if(kind STREQUAL "library")
            message(FATAL_ERROR "badger_project: a library has its files inside it, being loaded "
                "from wherever its user puts it: \"data\" is \"embed\" under \"build\" in "
                "project.json")
        endif()
        list(APPEND how BESIDE "${project_binary}.bpk")
    endif()
    badger_target_files(${kind} NAME project_files ${carried} EMPTY ${how} FILES ${files})
    get_target_property(package ${kind} BADGER_PACKAGE)
    if(package)
        install(FILES "${package}" DESTINATION . RENAME "${project_binary}.bpk")
    endif()
    if(tests)
        # They ship with nobody: their files are inside them, or live.
        list(FILTER how INCLUDE REGEX "^LIVE$")
        badger_target_files(${kind}_tests NAME project_files EMPTY ${how} FILES ${files})
    endif()
endfunction()

# The directories whose files a project carries, as NAME=PATH for badger_target_files(), and
# how: its options, with "archive" for a package beside the program.
function(badger_project_files manifest files_variable how_variable)
    set(files "")
    set(names "data")
    string(JSON count ERROR_VARIABLE problem LENGTH "${manifest}" build directories)
    if(NOT problem)
        set(names "")
        foreach(index RANGE ${count})
            string(JSON name ERROR_VARIABLE problem GET "${manifest}" build directories ${index})
            if(NOT problem)
                list(APPEND names "${name}")
            endif()
        endforeach()
    endif()
    foreach(name IN LISTS names)
        if(NOT name MATCHES "^[^/\\\\:;=][^\\\\:;=]*$" OR name MATCHES "(^|/)(\\.\\.?)?(/|$)")
            message(FATAL_ERROR "badger_project: \"directories\" under \"build\" names "
                "directories of the project, such as \"data\" or \"art/levels\": \"${name}\"")
        endif()
        # Looked for by each build, so that one made later is found.
        file(GLOB there CONFIGURE_DEPENDS LIST_DIRECTORIES true "${CMAKE_CURRENT_SOURCE_DIR}/${name}")
        if(IS_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/${name}")
            list(APPEND files "${name}=${CMAKE_CURRENT_SOURCE_DIR}/${name}")
        elseif(NOT name STREQUAL "data")
            message(FATAL_ERROR "badger_project: the project has no directory ${name}, which "
                "\"directories\" under \"build\" in project.json names")
        endif()
    endforeach()
    set(${files_variable} "${files}" PARENT_SCOPE)

    set(live "${BADGER_LIVE_FILES}")
    if(live STREQUAL "" AND CMAKE_BUILD_TYPE STREQUAL "Debug")
        set(live ON)
    endif()
    if(live)
        set(${how_variable} LIVE PARENT_SCOPE)
        return()
    endif()
    # What a directory that has no file yet carries is nothing.
    set(filled "")
    foreach(entry IN LISTS files)
        string(REGEX REPLACE "^[^=]*=" "" path "${entry}")
        file(GLOB_RECURSE found CONFIGURE_DEPENDS "${path}/*")
        if(found)
            list(APPEND filled "${entry}")
        endif()
    endforeach()
    set(${files_variable} "${filled}" PARENT_SCOPE)

    set(data "${BADGER_DATA}")
    if(data STREQUAL "")
        string(JSON data ERROR_VARIABLE problem GET "${manifest}" build data)
    endif()
    set(obfuscate "${BADGER_OBFUSCATE}")
    if(obfuscate STREQUAL "")
        string(JSON obfuscate ERROR_VARIABLE problem GET "${manifest}" build obfuscate)
    endif()
    set(how "")
    if(data STREQUAL "archive")
        list(APPEND how archive)
    endif()
    if(obfuscate)
        badger_project_key(key_file)
        list(APPEND how KEY_FILE "${key_file}")
    endif()
    set(${how_variable} "${how}" PARENT_SCOPE)
endfunction()

# The file of the key that a project's files are obfuscated with.
function(badger_project_key variable)
    if(BADGER_PACKAGE_KEY_FILE)
        set(${variable} "${BADGER_PACKAGE_KEY_FILE}" PARENT_SCOPE)
    elseif(NOT "$ENV{BADGER_PACKAGE_PASSWORD}" STREQUAL "")
        string(SHA256 key "${TB_PACKAGE_KEY_LABEL}$ENV{BADGER_PACKAGE_PASSWORD}")
        set(file "${CMAKE_CURRENT_BINARY_DIR}/package.key")
        file(CONFIGURE OUTPUT "${file}" CONTENT "${key}\n")
        set(${variable} "${file}" PARENT_SCOPE)
    else()
        set(${variable} "${CMAKE_CURRENT_SOURCE_DIR}/.badger/package.key" PARENT_SCOPE)
    endif()
endfunction()

# What makes a library of a project one that other programs link: it gives them what its
# headers mark with <NAME>_API and nothing else, badger's own functions least of all, and
# CMake finds it, installed, as <binary>::<binary>.
function(badger_project_library target targets binary version)
    # The name as C has names: weather_report. badger new makes it of `binary` too.
    string(TOLOWER "${binary}" symbol)
    string(REPLACE "-" "_" symbol "${symbol}")
    string(TOUPPER "${symbol}" upper)
    foreach(each IN LISTS targets)
        target_include_directories(${each} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/include")
        target_compile_definitions(${each} PRIVATE "${upper}_BUILDING")
        set_target_properties(${each} PROPERTIES POSITION_INDEPENDENT_CODE ON
            C_VISIBILITY_PRESET hidden CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN ON)
    endforeach()
    if(NOT APPLE AND NOT MSVC)
        target_link_options(${target} PRIVATE -Wl,--exclude-libs,ALL -Wl,--no-undefined)
    endif()
    set_target_properties(${target} PROPERTIES EXPORT_NAME "${binary}")
    target_include_directories(${target} INTERFACE "$<INSTALL_INTERFACE:include>"
        "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>")
    add_library(${binary}::${binary} ALIAS ${target})

    set(package "lib/cmake/${binary}")
    # Before 1.0.0 a minor version may break what the last one had.
    set(compatible SameMajorVersion)
    if(version MATCHES "^0\\.")
        set(compatible SameMinorVersion)
    endif()
    string(REGEX MATCH "^[0-9.]+" release "${version}")
    include(CMakePackageConfigHelpers)
    write_basic_package_version_file("${CMAKE_CURRENT_BINARY_DIR}/${binary}ConfigVersion.cmake"
        VERSION "${release}" COMPATIBILITY ${compatible})
    install(TARGETS ${target} EXPORT badger_project_library RUNTIME DESTINATION bin
        LIBRARY DESTINATION lib ARCHIVE DESTINATION lib)
    install(EXPORT badger_project_library FILE "${binary}Config.cmake"
        NAMESPACE "${binary}::" DESTINATION "${package}")
    install(FILES "${CMAKE_CURRENT_BINARY_DIR}/${binary}ConfigVersion.cmake"
        DESTINATION "${package}")
    if(IS_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/include")
        install(DIRECTORY include/ DESTINATION include)
    endif()
    if(WIN32)
        badger_project_install_symbols(${target} bin "${binary}")
    else()
        badger_project_install_symbols(${target} lib "lib${binary}.dylib")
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
function(badger_project_install_symbols target directory name)
    if(MSVC)
        install(FILES "$<TARGET_PDB_FILE:${target}>" DESTINATION "${directory}"
            CONFIGURATIONS Debug RelWithDebInfo)
    elseif(APPLE)
        find_program(BADGER_DSYMUTIL dsymutil REQUIRED)
        install(CODE "
            if(CMAKE_INSTALL_CONFIG_NAME MATCHES \"^(Debug|RelWithDebInfo)$\")
                execute_process(COMMAND \"${BADGER_DSYMUTIL}\" \"$<TARGET_FILE:${target}>\"
                    -o \"\$ENV{DESTDIR}\${CMAKE_INSTALL_PREFIX}/${directory}/${name}.dSYM\"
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
    get_target_property(type ${target} TYPE)
    if(type STREQUAL "SHARED_LIBRARY")
        # Explorer shows no icon of a library's own.
        set(PROJECT_RC_icon "")
        set(PROJECT_RC_type VFT_DLL)
        set(PROJECT_RC_suffix .dll)
        configure_file("${CMAKE_CURRENT_FUNCTION_LIST_DIR}/badger_project.rc.in"
            "${generated}/${target}.rc" @ONLY)
        set_source_files_properties("${generated}/${target}.rc" PROPERTIES
            COMPILE_DEFINITIONS "$<$<CONFIG:Debug>:PROJECT_DEBUG>")
        target_sources(${target} PRIVATE "${generated}/${target}.rc")
        return()
    endif()
    set(PROJECT_RC_icon "1 ICON \"${generated}/program.ico\"")
    set(PROJECT_RC_type VFT_APP)
    set(PROJECT_RC_suffix .exe)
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
