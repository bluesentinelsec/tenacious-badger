# badger, the studio: the host application of the runtime (badger/host.h),
# with every demo of the engine on its home screen, and every native plugin
# of plugins/ in its Plugins row. A demo is a scene
# registered at build time: a directory under scenes/ whose CMakeLists.txt
# says one line,
#
#   badger_demo_add(NAME spinning_shapes TITLE "Spinning Shapes"
#       CATEGORY "Rendering/Lighting" DESCRIPTION "..." SOURCES spinning_shapes.c)
#
# and the build compiles its sources into badger and writes the registry,
# demo_registry.c, the table of demos that badger's main gives the host.
# Everything else badger does is the runtime's. See docs/demo.md.
#
# A demo that is a project of its own too (docs/projects.md) says the line in a
# demo.cmake, since its CMakeLists.txt is the project's. Its title and description
# are its project.json's, and its files its data/.

set_property(GLOBAL PROPERTY TB_DEMO_NAMES "")

# Cards captured at build time (cards.cmake): each demo played by itself
# for its card time, its last frame saved as Demo/Cards/<name>.png, which
# the home screen shows.
option(TB_DEMO_CARDS "Capture each demo's card for badger's home screen as it builds" ON)
if(WIN32)
    # WARP: the same pixels on every Windows machine.
    set(demo_card_default_arguments "--renderer=d3d12;--software")
elseif(APPLE)
    set(demo_card_default_arguments "")
else()
    # Mesa's lavapipe or llvmpipe, where there is no other.
    set(demo_card_default_arguments "--software")
endif()
set(TB_DEMO_CARD_ARGUMENTS "${demo_card_default_arguments}" CACHE STRING
    "badger's options for capturing the cards, such as the renderer")
cmake_host_system_information(RESULT demo_card_cores QUERY NUMBER_OF_LOGICAL_CORES)
math(EXPR demo_card_jobs "${demo_card_cores} / 2")
if(demo_card_jobs LESS 1)
    set(demo_card_jobs 1)
elseif(demo_card_jobs GREATER 6)
    set(demo_card_jobs 6)
endif()
set(TB_DEMO_CARD_JOBS "${demo_card_jobs}" CACHE STRING "Cards captured at once")
set(TB_DEMO_CARD_CACHE "${CMAKE_CURRENT_BINARY_DIR}/cards" CACHE PATH
    "Where captured cards are kept by their demo's hash")
# A card's time when its demo gives none, in seconds after it begins.
set(TB_DEMO_CARD_TIME 2)

# The top-level categories, in the order the home screen shows their rows.
# A demo's CATEGORY begins with one of them; a category with no demo shows
# no row.
set(TB_DEMO_CATEGORIES "3D Rendering" "2D Rendering" "Input Devices" "Audio" "GUI" "Games" "Misc"
    CACHE INTERNAL "badger's top-level categories, in order")

# Register a demo: its name, a word; its title; its category, nested by '/';
# a sentence or two of what it shows; the backends it draws with, by
# graphics.renderer's names (none for all); its sources, relative to its
# directory; the libraries they need, as a game's own library; its files,
# a directory mounted at the root of its VFS (`resources` beside its
# CMakeLists.txt when it has one); and when its card is captured, in seconds
# after it begins (CARD_TIME, 2 by default). Its sources define
# `TB_EXTERN_C const tb_host_scene demo_scene_<NAME>` (badger/host.h). A project's title,
# description and files are found, and need not be given.
function(badger_demo_add)
    cmake_parse_arguments(PARSE_ARGV 0 DEMO ""
        "NAME;TITLE;CATEGORY;DESCRIPTION;RESOURCES;CARD_TIME"
        "SOURCES;BACKENDS;LIBRARIES")
    # The demo's directory: that of the file that calls this.
    set(directory "${CMAKE_CURRENT_LIST_DIR}")
    set(DEMO_DATA "")
    if(EXISTS "${directory}/project.json")
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${directory}/project.json")
        file(READ "${directory}/project.json" manifest)
        string(JSON DEMO_TITLE GET "${manifest}" name)
        string(JSON DEMO_DESCRIPTION GET "${manifest}" description)
        if(IS_DIRECTORY "${directory}/data")
            set(DEMO_DATA "${directory}/data")
        endif()
    endif()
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
    if(NOT DEFINED DEMO_CARD_TIME)
        set(DEMO_CARD_TIME ${TB_DEMO_CARD_TIME})
    endif()
    if(NOT DEMO_CARD_TIME MATCHES "^[0-9]+(\\.[0-9]?[0-9]?[0-9]?)?$")
        message(FATAL_ERROR "badger_demo_add(${DEMO_NAME}): CARD_TIME is seconds, with at most "
            "three decimals: '${DEMO_CARD_TIME}'")
    endif()
    get_property(names GLOBAL PROPERTY TB_DEMO_NAMES)
    if(DEMO_NAME IN_LIST names)
        message(FATAL_ERROR "badger_demo_add: two demos are named ${DEMO_NAME}")
    endif()
    set(sources "")
    foreach(source IN LISTS DEMO_SOURCES)
        get_filename_component(absolute "${source}" ABSOLUTE BASE_DIR "${directory}")
        list(APPEND sources "${absolute}")
    endforeach()
    if(NOT DEMO_RESOURCES AND IS_DIRECTORY "${directory}/resources")
        set(DEMO_RESOURCES "${directory}/resources")
    endif()
    list(JOIN DEMO_BACKENDS " " backends)
    set_property(GLOBAL APPEND PROPERTY TB_DEMO_NAMES "${DEMO_NAME}")
    foreach(field TITLE CATEGORY DESCRIPTION RESOURCES DATA CARD_TIME)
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
    if(EXISTS "${demo_directory}/demo.cmake")
        include("${demo_directory}/demo.cmake")
    else()
        add_subdirectory("${demo_directory}")
    endif()
endforeach()

# The registry: a table of every demo, written when the demos change.
get_property(demo_names GLOBAL PROPERTY TB_DEMO_NAMES)
set(demo_declarations "")
set(demo_rows "")
set(demo_sources "")
set(demo_libraries "")
set(demo_resource_commands "")
set(demo_card_lines "")
foreach(name IN LISTS demo_names)
    foreach(field TITLE CATEGORY DESCRIPTION BACKENDS RESOURCES DATA SOURCES LIBRARIES CARD_TIME)
        get_property(demo_${field} GLOBAL PROPERTY TB_DEMO_${name}_${field})
    endforeach()
    foreach(field TITLE CATEGORY DESCRIPTION BACKENDS)
        tb_demo_c_string("${demo_${field}}" demo_${field})
    endforeach()
    string(APPEND demo_declarations "TB_EXTERN const tb_host_scene demo_scene_${name};\n")
    set(demo_source_files "NULL")
    # A project names its files as they are in it: data/smoke.png.
    set(demo_root "${demo_RESOURCES}")
    set(demo_place "")
    if(demo_DATA)
        get_filename_component(demo_root "${demo_DATA}" DIRECTORY)
        set(demo_RESOURCES "${demo_DATA}")
        set(demo_place "/data")
    endif()
    if(demo_RESOURCES)
        tb_demo_c_string("${demo_root}" demo_source_files)
        set(demo_source_files "DEMO_SOURCE_FILES(\"${demo_source_files}\")")
    endif()
    string(APPEND demo_rows "    {.name = \"${name}\",\n     .title = \"${demo_TITLE}\",\n"
        "     .category = \"${demo_CATEGORY}\",\n     .description = \"${demo_DESCRIPTION}\",\n"
        "     .backends = \"${demo_BACKENDS}\",\n     .scene = &demo_scene_${name},\n"
        "     .source_files = ${demo_source_files}},\n")
    list(APPEND demo_sources ${demo_SOURCES})
    list(APPEND demo_libraries ${demo_LIBRARIES})
    # What its card is captured from: its sources and files, whose hash
    # says when it must be captured again.
    set(demo_card_files ${demo_SOURCES})
    if(demo_RESOURCES)
        file(GLOB_RECURSE demo_resource_files CONFIGURE_DEPENDS "${demo_RESOURCES}/*")
        list(SORT demo_resource_files)
        list(APPEND demo_card_files ${demo_resource_files})
        list(APPEND demo_all_resource_files ${demo_resource_files})
    endif()
    list(JOIN demo_card_files "|" demo_card_files)
    string(APPEND demo_card_lines "${name}|${demo_CARD_TIME}|${demo_card_files}\n")
    if(demo_RESOURCES)
        list(APPEND demo_resource_commands COMMAND "${CMAKE_COMMAND}" -E copy_directory
            "${demo_RESOURCES}" "$<TARGET_FILE_DIR:badger_studio>/Demo/Demos/${name}${demo_place}")
    endif()
endforeach()
list(LENGTH demo_names demo_count)
set(demo_category_rows "")
foreach(category IN LISTS TB_DEMO_CATEGORIES)
    tb_demo_c_string("${category}" category)
    string(APPEND demo_category_rows "    \"${category}\",\n")
endforeach()
list(LENGTH TB_DEMO_CATEGORIES demo_category_count)
# The native plugins (plugins/CMakeLists.txt): each one's descriptor, which
# its static library defines, and the library linked into badger.
get_property(plugin_names GLOBAL PROPERTY TB_PLUGIN_NAMES)
set(plugin_declarations "")
set(plugin_rows "")
set(plugin_libraries "")
foreach(name IN LISTS plugin_names)
    string(APPEND plugin_declarations "TB_EXTERN const tb_host_plugin badger_plugin_${name};\n")
    string(APPEND plugin_rows "    &badger_plugin_${name},\n")
    list(APPEND plugin_libraries badger_plugin_${name})
    # Its card, captured as a demo's is, from its sources.
    get_property(plugin_sources GLOBAL PROPERTY TB_PLUGIN_${name}_SOURCES)
    list(JOIN plugin_sources "|" plugin_sources)
    string(APPEND demo_card_lines "${name}|${TB_DEMO_CARD_TIME}|${plugin_sources}\n")
endforeach()
list(LENGTH plugin_names plugin_count)
set(demo_registry_source "${CMAKE_CURRENT_BINARY_DIR}/demo_registry.c")
file(CONFIGURE OUTPUT "${demo_registry_source}" CONTENT
"/* The demos and the plugins the build registered, written by
 * demo/CMakeLists.txt from each badger_demo_add() and badger_plugin_add().
 * Not edited by hand. */
#include \"badger/host.h\"

#include <stddef.h>

/* A demo's files where they are in the source tree, which a developer
 * build reads over their copy; none in a release build. */
#if DEMO_DEVELOPER
#define DEMO_SOURCE_FILES(path) path
#else
#define DEMO_SOURCE_FILES(path) NULL
#endif

@demo_declarations@
@plugin_declarations@
extern const tb_host_entry demo_registry[];
extern const size_t demo_registry_count;
extern const char *const demo_categories[];
extern const size_t demo_category_count;

/* The last row is none, so that the table is never empty. */
const tb_host_entry demo_registry[] = {
@demo_rows@    {0},
};

const size_t demo_registry_count = @demo_count@;

const char *const demo_categories[] = {
@demo_category_rows@};

const size_t demo_category_count = @demo_category_count@;

extern const tb_host_plugin *const plugin_registry[];
extern const size_t plugin_registry_count;

/* The last row is none, so that the table is never empty. */
const tb_host_plugin *const plugin_registry[] = {
@plugin_rows@    NULL,
};

const size_t plugin_registry_count = @plugin_count@;
" @ONLY)

# badger: its main, the registry and every demo. The CMake target is
# badger_studio, since the engine's library is the target `badger`; the
# executable is named badger.
add_executable(badger_studio "${CMAKE_CURRENT_SOURCE_DIR}/badger_main.c" ${demo_sources}
    "${demo_registry_source}" ${TB_MATH_VERSIONS_SOURCE})
set_target_properties(badger_studio PROPERTIES OUTPUT_NAME badger
    # Its symbols and import library beside the engine library's badger.pdb
    # and badger.lib, not over them.
    PDB_NAME badger_studio ARCHIVE_OUTPUT_NAME badger_studio)
target_link_libraries(badger_studio PRIVATE TenaciousBadger::badger ${demo_libraries}
    ${plugin_libraries})
target_compile_definitions(badger_studio PRIVATE
    "DEMO_DEVELOPER=$<IF:$<CONFIG:Release,MinSizeRel>,0,1>"
    # A developer build reads the host's content from the source tree first,
    # so that the screens' files load again as an author saves them.
    "$<$<NOT:$<CONFIG:Release,MinSizeRel>>:DEMO_SOURCE_CONTENT=\"${TB_HOST_CONTENT}\">")
tb_configure_target(badger_studio)
tb_analyze_target(badger_studio)
tb_strip_release(badger_studio)

# The content beside the executable, in Demo/: the host's screens, its
# options menu among them, and each demo's files in Demo/Demos/<name>.
file(GLOB_RECURSE demo_content_files CONFIGURE_DEPENDS "${TB_HOST_CONTENT}/Content/*")
set(demo_content_stamp "${CMAKE_CURRENT_BINARY_DIR}/demo_content.stamp")
add_custom_command(OUTPUT "${demo_content_stamp}"
    COMMAND "${CMAKE_COMMAND}" -E copy_directory "${TB_HOST_CONTENT}/Content"
        "$<TARGET_FILE_DIR:badger_studio>/Demo/Content"
    ${demo_resource_commands}
    COMMAND "${CMAKE_COMMAND}" -E touch "${demo_content_stamp}"
    DEPENDS ${demo_content_files} ${demo_all_resource_files}
    COMMENT "Copying badger's content"
    VERBATIM)
add_custom_target(badger_demo_content ALL DEPENDS "${demo_content_stamp}")
add_dependencies(badger_studio badger_demo_content)

# NVIDIA's libraries for DLSS, its Frame Generation and Reflex, where tools/fetch_streamline.py has put them:
# beside the executable of this build, and in no package.
set(TB_STREAMLINE_DIRECTORY "${PROJECT_SOURCE_DIR}/vendor/streamline")
if(WIN32 AND EXISTS "${TB_STREAMLINE_DIRECTORY}/version.txt")
    add_custom_target(badger_streamline ALL
        COMMAND "${CMAKE_COMMAND}" -E copy_directory "${TB_STREAMLINE_DIRECTORY}"
            "$<TARGET_FILE_DIR:badger_studio>/streamline"
        COMMENT "Copying NVIDIA Streamline"
        VERBATIM)
    add_dependencies(badger_studio badger_streamline)
endif()

# The cards, after badger and its content: each demo whose hash is new is
# captured, the rest taken from the cache. It runs at every build, and is
# quick when nothing changed; a card that cannot be captured is warned
# about, and never stops the build.
if(TB_DEMO_CARDS)
    set(demo_card_list "${CMAKE_CURRENT_BINARY_DIR}/cards.txt")
    # Joined by commas: a list would be split on its way to the script.
    list(JOIN TB_DEMO_CARD_ARGUMENTS "," demo_card_arguments)
    file(CONFIGURE OUTPUT "${demo_card_list}" CONTENT "${demo_card_lines}" @ONLY)
    add_custom_target(badger_demo_cards ALL
        COMMAND "${CMAKE_COMMAND}" "-DTB_DEMO=$<TARGET_FILE:badger_studio>"
            "-DTB_DEMO_LIST=${demo_card_list}"
            "-DTB_DEMO_CARDS=$<TARGET_FILE_DIR:badger_studio>/Demo/Cards"
            "-DTB_DEMO_CACHE=${TB_DEMO_CARD_CACHE}/$<CONFIG>"
            "-DTB_DEMO_JOBS=${TB_DEMO_CARD_JOBS}"
            "-DTB_DEMO_ARGUMENTS=${demo_card_arguments}"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cards.cmake"
        COMMENT "Capturing badger's cards"
        VERBATIM)
    add_dependencies(badger_demo_cards badger_studio badger_demo_content)
endif()
