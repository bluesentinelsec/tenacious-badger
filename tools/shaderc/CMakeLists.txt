# badger-shaderc: compiles shaders ahead of time into shader libraries, as
# Unreal's ShaderCompileWorker does. A developer tool: built with the engine,
# never shipped with a game. Linked as the tests are, coverage included,
# since the engine library it links may be built for coverage.
add_executable(badger-shaderc shaderc.c)
add_dependencies(badger-shaderc tb_version)
target_link_libraries(badger-shaderc PRIVATE TenaciousBadger::badger_static)
tb_configure_target(badger-shaderc)
tb_analyze_target(badger-shaderc)

# The engine's shaders, compiled when the engine is built into a library for
# each backend of this platform that needs compiled shaders, beside the
# executables: bin/Shaders/d3d12.tbsl and d3d11.tbsl. The renderer finds them there by the
# keys it compiles them by. shaders/Engine/Shaders.manifest lists them.
set(TB_SHADER_MANIFEST "${PROJECT_SOURCE_DIR}/shaders/Engine/Shaders.manifest")
set(TB_SHADER_LIBRARY_DIRECTORY "${PROJECT_BINARY_DIR}/bin/Shaders")
# The backends this platform builds whose shaders are compiled ahead of
# time: the list a consumer's badger_shader_backends() gives too
# (cmake/BadgerShaders.cmake).
_badger_shader_backends_of_build(TB_SHADER_BACKENDS)
set(TB_SHADER_LIBRARIES "")
set(backend_arguments "")
foreach(backend IN LISTS TB_SHADER_BACKENDS)
    list(APPEND TB_SHADER_LIBRARIES "${TB_SHADER_LIBRARY_DIRECTORY}/${backend}.tbsl")
    list(APPEND backend_arguments --backend ${backend})
endforeach()
if(TB_SHADER_LIBRARIES)
    file(GLOB_RECURSE shader_files CONFIGURE_DEPENDS
        "${PROJECT_SOURCE_DIR}/shaders/*.hlsl" "${PROJECT_SOURCE_DIR}/shaders/*.hlsli")
    add_custom_command(OUTPUT ${TB_SHADER_LIBRARIES}
        COMMAND badger-shaderc --quiet --warnings-as-errors --root "${PROJECT_SOURCE_DIR}/shaders"
            --output "${TB_SHADER_LIBRARY_DIRECTORY}" ${backend_arguments} "${TB_SHADER_MANIFEST}"
        DEPENDS badger-shaderc "${TB_SHADER_MANIFEST}" ${shader_files}
        COMMENT "Compiling the engine's shaders for ${TB_SHADER_BACKENDS}"
        VERBATIM)
    message(STATUS "badger: compiling the engine's shaders ahead of time for ${TB_SHADER_BACKENDS}")
else()
    message(STATUS "badger: no backend of ${CMAKE_SYSTEM_NAME} needs shaders compiled ahead of "
        "time yet; no shader library is built")
endif()
add_custom_target(badger_shaders ALL DEPENDS ${TB_SHADER_LIBRARIES})
# The executables that draw find the libraries beside them, in bin/Shaders;
# the macOS export copies them into Badger.app's Resources.
if(TARGET badger_studio)
    add_dependencies(badger_studio badger_shaders)
endif()
set(TB_SHADER_LIBRARIES "${TB_SHADER_LIBRARIES}" CACHE INTERNAL "The engine's shader libraries")

# The C the software renderer is built with, written from the shaders and kept
# in the source tree, because the engine is built before badger-shaderc is:
# each a root, a manifest and the directory the C is in.
set(TB_SOFT_SHADER_SETS
    "shaders|shaders/Engine/Shaders.manifest|src/rhi/software/shaders"
    "tests/data/soft|tests/data/soft/Soft.manifest|tests/rhi/software/shaders")
set(soft_updates "")
foreach(soft_set IN LISTS TB_SOFT_SHADER_SETS)
    string(REPLACE "|" ";" parts "${soft_set}")
    list(GET parts 0 root)
    list(GET parts 1 manifest)
    list(GET parts 2 sources)
    string(MAKE_C_IDENTIFIER "${sources}" name)
    set(check "${CMAKE_COMMAND}" "-DSHADERC=$<TARGET_FILE:badger-shaderc>"
        "-DROOT=${PROJECT_SOURCE_DIR}/${root}" "-DMANIFEST=${PROJECT_SOURCE_DIR}/${manifest}"
        "-DSOURCES=${PROJECT_SOURCE_DIR}/${sources}" "-DWORK=${CMAKE_CURRENT_BINARY_DIR}/${name}")
    list(APPEND soft_updates COMMAND ${check} -DUPDATE=ON
        -P "${CMAKE_CURRENT_SOURCE_DIR}/check_sources.cmake")
    if(TB_BUILD_TESTS)
        # A shader changed without its C would not be found.
        add_test(NAME shaderc.the_c_in_${name}_is_up_to_date
            COMMAND ${check} -P "${CMAKE_CURRENT_SOURCE_DIR}/check_sources.cmake")
    endif()
endforeach()
add_custom_target(badger_soft_shaders ${soft_updates} VERBATIM
    COMMENT "Writing the software renderer's shaders as C")

if(TB_BUILD_TESTS)
    add_test(NAME shaderc.reads_its_manifest_and_compiles_nothing_without_a_backend
        COMMAND badger-shaderc --no-cache "${TB_SHADER_MANIFEST}")
    set_tests_properties(shaderc.reads_its_manifest_and_compiles_nothing_without_a_backend
        PROPERTIES PASS_REGULAR_EXPRESSION "nothing to compile")
    add_test(NAME shaderc.refuses_a_backend_without_libraries
        COMMAND badger-shaderc --no-cache --backend unknown "${TB_SHADER_MANIFEST}")
    set_tests_properties(shaderc.refuses_a_backend_without_libraries PROPERTIES WILL_FAIL TRUE)
    add_test(NAME shaderc.refuses_a_manifest_with_errors
        COMMAND badger-shaderc --no-cache "${PROJECT_SOURCE_DIR}/shaders/Engine/Private/Sky.hlsl")
    set_tests_properties(shaderc.refuses_a_manifest_with_errors PROPERTIES WILL_FAIL TRUE)
    # A shader with a warning, twice through one cache: it fails each time where that is
    # asked, and only warns where it is not.
    if(NOT TB_USE_DEFAULT_PLATFORM_ADAPTER)
        add_test(NAME shaderc.fails_on_a_warning_when_asked
            COMMAND "${CMAKE_COMMAND}" "-DSHADERC=$<TARGET_FILE:badger-shaderc>"
                "-DROOT=${PROJECT_SOURCE_DIR}/tests/data/shaderc"
                "-DWORK=${CMAKE_CURRENT_BINARY_DIR}/warnings"
                -P "${CMAKE_CURRENT_SOURCE_DIR}/check_warnings.cmake")
    endif()
endif()
