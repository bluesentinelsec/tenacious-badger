include_guard(GLOBAL)

# Native modules (include/badger/module.h, docs/modules.md): C code that
# extends the runtime through its registries. One source builds either way.
#
#   badger_add_module(NAME weather SOURCES weather.c [SHARED | STATIC]
#       [RUNTIME shared | static] [LIBRARIES ...])
#
# SHARED builds a shared library that a program loads while it runs
# (tb_module_registry_load()): it exports `tb_module_entry`, and links the
# shared runtime, `TenaciousBadger::badger`, never a copy of its own.
#
# STATIC, the default, builds object code linked into a program at build
# time. The program names the module's entry, `tb_module_<identifier>()`,
# and adds it to its registry (tb_module_registry_add()). It is compiled
# against the runtime its program links: RUNTIME static, the default, is
# `TenaciousBadger::badger_static`, for a program that ships as one
# executable; RUNTIME shared is `TenaciousBadger::badger`.
#
# The target is named NAME, and a program links a static module as it links
# any library: target_link_libraries(game PRIVATE weather).
function(badger_add_module)
    cmake_parse_arguments(PARSE_ARGV 0 module "SHARED;STATIC" "NAME;RUNTIME" "SOURCES;LIBRARIES")
    if(NOT module_NAME)
        message(FATAL_ERROR "badger_add_module: NAME is required")
    endif()
    if(NOT module_SOURCES)
        message(FATAL_ERROR "badger_add_module(${module_NAME}): SOURCES is required")
    endif()
    if(module_SHARED AND module_STATIC)
        message(FATAL_ERROR "badger_add_module(${module_NAME}): SHARED or STATIC, not both; "
            "call it twice, with two names, to build both")
    endif()
    if(module_UNPARSED_ARGUMENTS)
        message(FATAL_ERROR "badger_add_module(${module_NAME}): unknown arguments: "
            "${module_UNPARSED_ARGUMENTS}")
    endif()
    if(NOT module_RUNTIME)
        if(module_SHARED)
            set(module_RUNTIME shared)
        else()
            set(module_RUNTIME static)
        endif()
    endif()
    if(module_RUNTIME STREQUAL "shared")
        set(module_runtime_target TenaciousBadger::badger)
    elseif(module_RUNTIME STREQUAL "static")
        set(module_runtime_target TenaciousBadger::badger_static)
    else()
        message(FATAL_ERROR "badger_add_module(${module_NAME}): RUNTIME is shared or static, "
            "not ${module_RUNTIME}")
    endif()
    if(module_SHARED AND NOT module_RUNTIME STREQUAL "shared")
        message(FATAL_ERROR "badger_add_module(${module_NAME}): a SHARED module shares its "
            "host's runtime, so it links the shared library: a program on badger_static takes "
            "its modules STATIC")
    endif()
    if(NOT TARGET ${module_runtime_target})
        message(FATAL_ERROR "badger_add_module(${module_NAME}): there is no "
            "${module_runtime_target} to build it against")
    endif()

    if(module_SHARED)
        # A MODULE library is loaded, never linked. Its name is the same on
        # every platform but for its suffix, so that a program finds it.
        add_library(${module_NAME} MODULE ${module_SOURCES})
        set_target_properties(${module_NAME} PROPERTIES PREFIX "")
        target_compile_definitions(${module_NAME} PRIVATE TB_MODULE_SHARED)
        target_link_libraries(${module_NAME} PRIVATE ${module_runtime_target} ${module_LIBRARIES})
    else()
        add_library(${module_NAME} STATIC ${module_SOURCES})
        # A program that links the module links the runtime it was built for.
        target_link_libraries(${module_NAME} PUBLIC ${module_runtime_target}
            PRIVATE ${module_LIBRARIES})
    endif()
    set_target_properties(${module_NAME} PROPERTIES C_STANDARD 17 C_STANDARD_REQUIRED ON
        C_EXTENSIONS OFF)
endfunction()

# Fetch a module's source at configure time, and build it as its own
# CMakeLists.txt says, which calls badger_add_module():
#
#   badger_fetch_module(NAME weather
#       GIT_REPOSITORY https://github.com/someone/weather.git
#       GIT_TAG v1.2.0)
#   target_link_libraries(game PRIVATE weather)
#
# GIT_TAG is required: a tag or a commit, so that the same source is built
# every time. Fetching runs no program of the module's; its CMakeLists.txt is
# read as part of this project's configure, as any FetchContent project's is.
function(badger_fetch_module)
    cmake_parse_arguments(PARSE_ARGV 0 module "" "NAME;GIT_REPOSITORY;GIT_TAG;SOURCE_SUBDIR" "")
    foreach(required NAME GIT_REPOSITORY GIT_TAG)
        if(NOT module_${required})
            message(FATAL_ERROR "badger_fetch_module: ${required} is required")
        endif()
    endforeach()
    if(module_UNPARSED_ARGUMENTS)
        message(FATAL_ERROR "badger_fetch_module(${module_NAME}): unknown arguments: "
            "${module_UNPARSED_ARGUMENTS}")
    endif()
    include(FetchContent)
    set(module_subdirectory "")
    if(module_SOURCE_SUBDIR)
        set(module_subdirectory SOURCE_SUBDIR "${module_SOURCE_SUBDIR}")
    endif()
    FetchContent_Declare(${module_NAME}
        GIT_REPOSITORY "${module_GIT_REPOSITORY}"
        GIT_TAG "${module_GIT_TAG}"
        ${module_subdirectory})
    FetchContent_MakeAvailable(${module_NAME})
endfunction()
