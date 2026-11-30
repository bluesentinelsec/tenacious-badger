# badger-demo: every demo of the engine, on a home screen. A demo is a scene
# registered at build time: a directory under scenes/ whose CMakeLists.txt
# says one line,
#
#   badger_demo_add(NAME spinning_shapes TITLE "Spinning Shapes"
#       CATEGORY "Rendering/Lighting" DESCRIPTION "..." SOURCES spinning_shapes.c)
#
# and the build compiles its sources into the host and writes the registry,
# demo_registry.c, that the host lists. See docs/demo.md.

# The host's sources, apart from its main, which its tests build too.
set(TB_DEMO_HOST_SOURCES
    "${CMAKE_CURRENT_SOURCE_DIR}/host/demo_cards.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/host/demo_context.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/host/demo_director.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/host/demo_fade.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/host/demo_home.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/host/demo_host.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/host/demo_input.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/host/demo_list.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/host/demo_rows.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/host/demo_shell.c"
    CACHE INTERNAL "badger-demo's sources that its tests build")
set(TB_DEMO_HOST_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/host" CACHE INTERNAL "badger-demo's headers")
# The kit that the engine's developer demos, once the sandbox's scenes, draw
# with: a fly camera, the inspector, the fonts of the catalog's roles, and
# the shapes (kit/demo_kit.h).
set(TB_DEMO_KIT_SOURCES
    "${CMAKE_CURRENT_SOURCE_DIR}/kit/demo_kit.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/kit/demo_kit_inspector.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/kit/demo_kit_shapes.c")
# The host's content, read at run time through a VFS: its screens' layout
# files and their theme, and the options menu, which is Burrow's own file.
set(TB_DEMO_CONTENT "${CMAKE_CURRENT_SOURCE_DIR}/resources"
    CACHE INTERNAL "badger-demo's content, under Content/")
set(TB_DEMO_OPTIONS "${PROJECT_SOURCE_DIR}/resources/burrow"
    CACHE INTERNAL "The options menu's content, under Content/UI/")

set_property(GLOBAL PROPERTY TB_DEMO_NAMES "")

# The top-level categories, in the order the home screen shows their rows.
# A demo's CATEGORY begins with one of them; a category with no demo shows
# no row.
set(TB_DEMO_CATEGORIES "3D Rendering" "2D Rendering" "Input Devices" "Audio" "GUI" "Games" "Misc"
    CACHE INTERNAL "badger-demo's top-level categories, in order")

# Register a demo: its name, a word; its title; its category, nested by '/';
# a sentence or two of what it shows; the backends it draws with, by
# graphics.renderer's names (none for all); its sources, relative to its
# directory; the libraries they need, as a game's own library; and its
# files, a directory mounted at the root of its VFS (`resources` beside its
# CMakeLists.txt when it has one). Its sources define
# `const demo_scene demo_scene_<NAME>` (host/demo.h).
function(badger_demo_add)
    cmake_parse_arguments(PARSE_ARGV 0 DEMO "" "NAME;TITLE;CATEGORY;DESCRIPTION;RESOURCES"
        "SOURCES;BACKENDS;LIBRARIES")
    if(NOT DEMO_NAME MATCHES "^[a-z][a-z0-9_]*$")
        message(FATAL_ERROR "badger_demo_add: NAME must be a lower-case word: '${DEMO_NAME}'")
    endif()
    foreach(required TITLE CATEGORY SOURCES)
        if(NOT DEMO_${required})
            message(FATAL_ERROR "badger_demo_add(${DEMO_NAME}): ${required} is required")
        endif()
    endforeach()
    string(FIND "${DEMO_CATEGORY}" "/" slash)
    if(slash EQUAL -1)
        set(top "${DEMO_CATEGORY}")
    else()
        string(SUBSTRING "${DEMO_CATEGORY}" 0 ${slash} top)
    endif()
    if(NOT top IN_LIST TB_DEMO_CATEGORIES)
        list(JOIN TB_DEMO_CATEGORIES ", " known)
        message(FATAL_ERROR "badger_demo_add(${DEMO_NAME}): CATEGORY \"${DEMO_CATEGORY}\" must "
            "begin with a top-level category: ${known}")
    endif()
    get_property(names GLOBAL PROPERTY TB_DEMO_NAMES)
    if(DEMO_NAME IN_LIST names)
        message(FATAL_ERROR "badger_demo_add: two demos are named ${DEMO_NAME}")
    endif()
    set(sources "")
    foreach(source IN LISTS DEMO_SOURCES)
        get_filename_component(absolute "${source}" ABSOLUTE BASE_DIR "${CMAKE_CURRENT_SOURCE_DIR}")
        list(APPEND sources "${absolute}")
    endforeach()
    if(NOT DEMO_RESOURCES AND IS_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/resources")
        set(DEMO_RESOURCES "${CMAKE_CURRENT_SOURCE_DIR}/resources")
    endif()
    list(JOIN DEMO_BACKENDS " " backends)
    set_property(GLOBAL APPEND PROPERTY TB_DEMO_NAMES "${DEMO_NAME}")
    foreach(field TITLE CATEGORY DESCRIPTION RESOURCES)
        set_property(GLOBAL PROPERTY TB_DEMO_${DEMO_NAME}_${field} "${DEMO_${field}}")
    endforeach()
    set_property(GLOBAL PROPERTY TB_DEMO_${DEMO_NAME}_BACKENDS "${backends}")
    set_property(GLOBAL PROPERTY TB_DEMO_${DEMO_NAME}_SOURCES "${sources}")
    set_property(GLOBAL PROPERTY TB_DEMO_${DEMO_NAME}_LIBRARIES "${DEMO_LIBRARIES}")
endfunction()

# A text as a C string literal's contents.
function(tb_demo_c_string text variable)
    string(REPLACE "\\" "\\\\" text "${text}")
    string(REPLACE "\"" "\\\"" text "${text}")
    set(${variable} "${text}" PARENT_SCOPE)
endfunction()

# Every demo: each directory of scenes/ with a CMakeLists.txt, in the order
# of their names.
file(GLOB demo_lists CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/scenes/*/CMakeLists.txt")
list(SORT demo_lists)
foreach(demo_list IN LISTS demo_lists)
    get_filename_component(demo_directory "${demo_list}" DIRECTORY)
    add_subdirectory("${demo_directory}")
endforeach()

# The registry: a table of every demo, written when the demos change.
get_property(demo_names GLOBAL PROPERTY TB_DEMO_NAMES)
set(demo_declarations "")
set(demo_rows "")
set(demo_sources "")
set(demo_libraries "")
set(demo_resource_commands "")
foreach(name IN LISTS demo_names)
    foreach(field TITLE CATEGORY DESCRIPTION BACKENDS RESOURCES SOURCES LIBRARIES)
        get_property(demo_${field} GLOBAL PROPERTY TB_DEMO_${name}_${field})
    endforeach()
    foreach(field TITLE CATEGORY DESCRIPTION BACKENDS)
        tb_demo_c_string("${demo_${field}}" demo_${field})
    endforeach()
    string(APPEND demo_declarations "extern const demo_scene demo_scene_${name};\n")
    set(demo_source_files "NULL")
    if(demo_RESOURCES)
        tb_demo_c_string("${demo_RESOURCES}" demo_source_files)
        set(demo_source_files "DEMO_SOURCE_FILES(\"${demo_source_files}\")")
    endif()
    string(APPEND demo_rows "    {.name = \"${name}\",\n     .title = \"${demo_TITLE}\",\n"
        "     .category = \"${demo_CATEGORY}\",\n     .description = \"${demo_DESCRIPTION}\",\n"
        "     .backends = \"${demo_BACKENDS}\",\n     .scene = &demo_scene_${name},\n"
        "     .source_files = ${demo_source_files}},\n")
    list(APPEND demo_sources ${demo_SOURCES})
    list(APPEND demo_libraries ${demo_LIBRARIES})
    if(demo_RESOURCES)
        list(APPEND demo_resource_commands COMMAND "${CMAKE_COMMAND}" -E copy_directory
            "${demo_RESOURCES}" "$<TARGET_FILE_DIR:badger-demo>/Demo/Demos/${name}")
    endif()
endforeach()
list(LENGTH demo_names demo_count)
set(demo_category_rows "")
foreach(category IN LISTS TB_DEMO_CATEGORIES)
    tb_demo_c_string("${category}" category)
    string(APPEND demo_category_rows "    \"${category}\",\n")
endforeach()
list(LENGTH TB_DEMO_CATEGORIES demo_category_count)
set(demo_registry_source "${CMAKE_CURRENT_BINARY_DIR}/demo_registry.c")
file(CONFIGURE OUTPUT "${demo_registry_source}" CONTENT
"/* The demos the build registered, written by demo/CMakeLists.txt from each
 * badger_demo_add(). Not edited by hand. */
#include \"demo_registry.h\"

#include <stddef.h>

/* A demo's files where they are in the source tree, which a developer
 * build reads over their copy; none in a release build. */
#if DEMO_DEVELOPER
#define DEMO_SOURCE_FILES(path) path
#else
#define DEMO_SOURCE_FILES(path) NULL
#endif

@demo_declarations@
/* The last row is none, so that the table is never empty. */
const demo_entry demo_registry[] = {
@demo_rows@    {0},
};

const size_t demo_registry_count = @demo_count@;

const char *const demo_categories[] = {
@demo_category_rows@};

const size_t demo_category_count = @demo_category_count@;
" @ONLY)

# The host, the kit, every demo and the registry, which badger-demo and
# badger-sandbox, its command line for tests, are built from.
add_library(badger_demo_scenes STATIC ${TB_DEMO_HOST_SOURCES} ${TB_DEMO_KIT_SOURCES}
    ${demo_sources} "${demo_registry_source}")
target_include_directories(badger_demo_scenes PUBLIC "${TB_DEMO_HOST_DIRECTORY}"
    "${CMAKE_CURRENT_SOURCE_DIR}/kit")
target_link_libraries(badger_demo_scenes PUBLIC TenaciousBadger::badger ${demo_libraries})
target_compile_definitions(badger_demo_scenes PUBLIC
    "DEMO_DEVELOPER=$<IF:$<CONFIG:Release,MinSizeRel>,0,1>"
    # A developer build reads its content from the source tree first, so
    # that the screens' files load again as an author saves them.
    "$<$<NOT:$<CONFIG:Release,MinSizeRel>>:DEMO_SOURCE_CONTENT=\"${TB_DEMO_CONTENT}\">"
    "$<$<NOT:$<CONFIG:Release,MinSizeRel>>:DEMO_SOURCE_OPTIONS=\"${TB_DEMO_OPTIONS}\">")
tb_configure_target(badger_demo_scenes)
tb_analyze_target(badger_demo_scenes)

add_executable(badger-demo "${CMAKE_CURRENT_SOURCE_DIR}/host/demo_main.c")
target_link_libraries(badger-demo PRIVATE badger_demo_scenes)
tb_configure_target(badger-demo)
tb_analyze_target(badger-demo)
tb_strip_release(badger-demo)

# The content beside the executable, in Demo/: the host's screens, the
# options menu, and each demo's files in Demo/Demos/<name>.
file(GLOB_RECURSE demo_content_files CONFIGURE_DEPENDS "${TB_DEMO_CONTENT}/Content/*")
set(demo_content_stamp "${CMAKE_CURRENT_BINARY_DIR}/demo_content.stamp")
add_custom_command(OUTPUT "${demo_content_stamp}"
    COMMAND "${CMAKE_COMMAND}" -E copy_directory "${TB_DEMO_CONTENT}/Content"
        "$<TARGET_FILE_DIR:badger-demo>/Demo/Content"
    COMMAND "${CMAKE_COMMAND}" -E copy "${TB_DEMO_OPTIONS}/Content/UI/options_menu.json"
        "$<TARGET_FILE_DIR:badger-demo>/Demo/Content/UI/options_menu.json"
    ${demo_resource_commands}
    COMMAND "${CMAKE_COMMAND}" -E touch "${demo_content_stamp}"
    DEPENDS ${demo_content_files} "${TB_DEMO_OPTIONS}/Content/UI/options_menu.json"
    COMMENT "Copying badger-demo's content"
    VERBATIM)
add_custom_target(badger_demo_content ALL DEPENDS "${demo_content_stamp}")
add_dependencies(badger-demo badger_demo_content)
