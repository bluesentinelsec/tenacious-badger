# Fetches badger, the library this project is made with, and compiles it with the project.
# Nothing has to be installed but CMake and a compiler.
#
# Which badger is "engine" in project.json: "latest", the newest release when it is fetched,
# or one release, such as "0.14.0". It is kept in .badger/engine, for every build of the
# project, and stays as it is until `badger upgrade` moves the project to another.
#
# One build may have another than the project's, a release or a directory that has badger's
# source or an installed badger:
#
#   cmake -S . -B out/other -DBADGER_ENGINE=../tenacious-badger
include(FetchContent)

set(BADGER_ENGINE "" CACHE STRING "The badger to build with; empty for project.json's")
if(DEFINED ENV{BADGER_REPOSITORY})
    set(badger_repository "$ENV{BADGER_REPOSITORY}")
else()
    set(badger_repository "https://github.com/bluesentinelsec/tenacious-badger")
endif()
get_filename_component(badger_project_directory "${CMAKE_CURRENT_LIST_DIR}" DIRECTORY)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${badger_project_directory}/project.json")
file(READ "${badger_project_directory}/project.json" badger_manifest)
string(JSON badger_type ERROR_VARIABLE badger_missing GET "${badger_manifest}" type)

set(badger_engine "${BADGER_ENGINE}")
if(badger_engine STREQUAL "")
    string(JSON badger_engine ERROR_VARIABLE badger_missing GET "${badger_manifest}" engine)
    if(badger_missing OR badger_engine STREQUAL "")
        set(badger_engine latest)
    endif()
endif()

if(badger_engine STREQUAL "latest")
    set(badger_archive refs/heads/latest)
elseif(badger_engine MATCHES "^[0-9]+\\.[0-9]+\\.[0-9]+(-[0-9A-Za-z.-]+)?$")
    set(badger_archive "refs/tags/v${badger_engine}")
elseif(badger_engine MATCHES "^[0-9a-f]+$" AND NOT IS_DIRECTORY "${badger_engine}")
    set(badger_archive "${badger_engine}")
else()
    set(badger_archive "")
    get_filename_component(badger_directory "${badger_engine}" ABSOLUTE
        BASE_DIR "${badger_project_directory}")
    if(NOT IS_DIRECTORY "${badger_directory}")
        message(FATAL_ERROR "The engine is \"${badger_engine}\", which is no release, such as "
            "0.14.0, nor latest, nor a directory")
    endif()
endif()

# What a program needs of badger, and no more.
set(TB_BUILD_SHARED_LIBRARY OFF)
set(TB_WINDOWS_SELF_SIGN OFF)
if(badger_type STREQUAL "app")
    set(TB_BUILD_SHADERS ON)
endif()

if(badger_archive)
    set(badger_directory "${badger_project_directory}/.badger/engine/${badger_engine}")
    file(MAKE_DIRECTORY "${badger_project_directory}/.badger/engine")
    # Two builds at once fetch it once.
    file(LOCK "${badger_project_directory}/.badger/engine" DIRECTORY GUARD FILE TIMEOUT 1800)
    if(NOT EXISTS "${badger_directory}/CMakeLists.txt")
        set(badger_url "${badger_repository}/archive/${badger_archive}.tar.gz")
        set(badger_file "${badger_directory}.tar.gz")
        message(STATUS "Fetching badger ${badger_engine}")
        file(DOWNLOAD "${badger_url}" "${badger_file}" STATUS badger_status TLS_VERIFY ON
            INACTIVITY_TIMEOUT 60)
        list(GET badger_status 0 badger_failed)
        if(badger_failed)
            list(GET badger_status 1 badger_reason)
            file(REMOVE "${badger_file}")
            message(FATAL_ERROR "badger ${badger_engine} could not be fetched from "
                "${badger_url}: ${badger_reason}. The first build needs a network, and "
                "\"engine\" in project.json has to name a release there is")
        endif()
        FetchContent_Declare(tenacious_badger
            URL "${badger_file}"
            SOURCE_DIR "${badger_directory}"
            DOWNLOAD_EXTRACT_TIMESTAMP FALSE)
    endif()
endif()
if(EXISTS "${badger_directory}/lib/cmake/TenaciousBadger/TenaciousBadgerConfig.cmake")
    set(TenaciousBadger_DIR "${badger_directory}/lib/cmake/TenaciousBadger" CACHE PATH "" FORCE)
    find_package(TenaciousBadger REQUIRED CONFIG)
else()
    # A declaration made above, to fetch it, is the one that counts.
    FetchContent_Declare(tenacious_badger SOURCE_DIR "${badger_directory}")
    FetchContent_MakeAvailable(tenacious_badger)
    if(DEFINED badger_file)
        file(REMOVE "${badger_file}")
    endif()
endif()
set(BADGER_ENGINE_DIRECTORY "${badger_directory}" CACHE INTERNAL "Where badger is")
if(NOT COMMAND badger_project)
    message(FATAL_ERROR "badger ${badger_engine} is too old to build a project: 0.14.0 is the "
        "first that can. Set \"engine\" in project.json to it, or to latest")
endif()
