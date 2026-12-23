# The studio's native plugins (decision 0042): each a directory under
# plugins/ whose CMakeLists.txt says one line,
#
#   badger_plugin_add(NAME repl SOURCES repl_plugin.c)
#
# and the build compiles its sources into a static library, badger_plugin_<NAME>,
# which badger links, and lists the plugin's descriptor in badger's registry
# (demo/CMakeLists.txt). Its sources define
# `const tb_host_plugin badger_plugin_<NAME>` (badger/host.h): its title, its
# version, the ABI it was built for, what it reads and writes, and its scene.
# A new plugin is a new directory; no list is edited. See docs/plugins.md.

set_property(GLOBAL PROPERTY TB_PLUGIN_NAMES "")

# Register a plugin: its name, a lower-case word; its sources, relative to its
# directory; and the libraries they need besides the engine's.
function(badger_plugin_add)
    cmake_parse_arguments(PARSE_ARGV 0 PLUGIN "" "NAME" "SOURCES;LIBRARIES")
    if(NOT PLUGIN_NAME MATCHES "^[a-z][a-z0-9_]*$")
        message(FATAL_ERROR "badger_plugin_add: NAME must be a lower-case word: '${PLUGIN_NAME}'")
    endif()
    if(NOT PLUGIN_SOURCES)
        message(FATAL_ERROR "badger_plugin_add(${PLUGIN_NAME}): SOURCES is required")
    endif()
    get_property(names GLOBAL PROPERTY TB_PLUGIN_NAMES)
    if(PLUGIN_NAME IN_LIST names)
        message(FATAL_ERROR "badger_plugin_add: two plugins are named ${PLUGIN_NAME}")
    endif()
    set(target badger_plugin_${PLUGIN_NAME})
    add_library(${target} STATIC ${PLUGIN_SOURCES})
    target_link_libraries(${target} PUBLIC TenaciousBadger::badger ${PLUGIN_LIBRARIES})
    tb_configure_target(${target})
    tb_analyze_target(${target})
    set(sources "")
    foreach(source IN LISTS PLUGIN_SOURCES)
        get_filename_component(absolute "${source}" ABSOLUTE BASE_DIR "${CMAKE_CURRENT_SOURCE_DIR}")
        list(APPEND sources "${absolute}")
    endforeach()
    set_property(GLOBAL APPEND PROPERTY TB_PLUGIN_NAMES "${PLUGIN_NAME}")
    # What its card is captured from, as a demo's is.
    set_property(GLOBAL PROPERTY TB_PLUGIN_${PLUGIN_NAME}_SOURCES "${sources}")
endfunction()

# Every plugin: each directory of plugins/ with a CMakeLists.txt, in the
# order of their names.
file(GLOB plugin_lists CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/*/CMakeLists.txt")
list(SORT plugin_lists)
foreach(plugin_list IN LISTS plugin_lists)
    get_filename_component(plugin_directory "${plugin_list}" DIRECTORY)
    add_subdirectory("${plugin_directory}")
endforeach()
