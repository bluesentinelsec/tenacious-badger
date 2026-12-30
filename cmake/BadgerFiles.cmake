# A program that carries its files inside it, so that it ships as one file
# (docs/consuming.md):
#
#   badger_target_files(my_game NAME my_game_files SHADERS
#       FILES "sprites=${CMAKE_CURRENT_SOURCE_DIR}/sprites" "level.json=${CMAKE_CURRENT_SOURCE_DIR}/level.json")
#
# packs the files into one package and links it into my_game, whose sources
# declare it:
#
#   extern const tb_vfs_archive my_game_files;
#
# and give it to the application runner (tb_app_desc::archive), or to a VFS of
# their own (tb_vfs_mount_archive_memory()).
#
#   NAME     The archive's name in C.
#   FILES    Each a NAME=PATH: a file, or a directory whose files are under
#            NAME; under no name, `=PATH`, they are at the root.
#   SHADERS  Carry the engine's shader libraries too, `Shaders/<backend>.tbsl`,
#            where the renderer looks for them.
#   SCREENS  Carry the engine's screens too, `Content/UI/...`: the pause menu,
#            the options and the rest that tb_host_play() shows (badger/host.h).
#   EMPTY    Make the archive even where there is nothing to put in it.
#
# It serves a program that builds the engine in its own tree (FetchContent)
# and one that found an installed SDK (find_package).

# Where the engine's screens are: in its source, unless an installed package said.
get_property(badger_screens_known GLOBAL PROPERTY BADGER_SCREENS SET)
if(NOT badger_screens_known)
    set_property(GLOBAL PROPERTY BADGER_SCREENS "${CMAKE_CURRENT_LIST_DIR}/../resources/host")
endif()

function(badger_target_files target)
    cmake_parse_arguments(PARSE_ARGV 1 arg "SHADERS;SCREENS;EMPTY" "NAME" "FILES")
    if(NOT TARGET ${target})
        message(FATAL_ERROR "badger_target_files(${target}): there is no such target")
    endif()
    if(NOT arg_NAME MATCHES "^[A-Za-z_][A-Za-z0-9_]*$")
        message(FATAL_ERROR "badger_target_files(${target}): NAME must be a name in C: '${arg_NAME}'")
    endif()
    if(NOT arg_FILES AND NOT arg_SHADERS AND NOT arg_SCREENS AND NOT arg_EMPTY)
        message(FATAL_ERROR "badger_target_files(${target}): give it FILES, SHADERS or SCREENS")
    endif()
    if(TARGET TenaciousBadger::badger-pack)
        set(packer TenaciousBadger::badger-pack)
    else()
        set(packer badger-pack)
    endif()

    set(entries "")
    set(depends "")
    if(arg_SCREENS)
        get_property(screens GLOBAL PROPERTY BADGER_SCREENS)
        list(APPEND arg_FILES "=${screens}")
    endif()
    foreach(entry IN LISTS arg_FILES)
        if(NOT entry MATCHES "^([^=]*)=(.+)$")
            message(FATAL_ERROR "badger_target_files(${target}): a file is NAME=PATH: '${entry}'")
        endif()
        set(name "${CMAKE_MATCH_1}")
        get_filename_component(path "${CMAKE_MATCH_2}" ABSOLUTE BASE_DIR "${CMAKE_CURRENT_SOURCE_DIR}")
        list(APPEND entries "${name}=${path}")
        if(IS_DIRECTORY "${path}")
            file(GLOB_RECURSE files CONFIGURE_DEPENDS "${path}/*")
            list(APPEND depends ${files})
        else()
            list(APPEND depends "${path}")
        endif()
    endforeach()
    if(arg_SHADERS)
        badger_shader_backends(backends)
        if(NOT backends)
            message(FATAL_ERROR
                "badger_target_files(${target}): this build of Tenacious Badger compiles no shader "
                "library: turn TB_BUILD_SHADERS on before the engine is added")
        endif()
        get_property(shaders GLOBAL PROPERTY BADGER_SHADERS_INSTALLED)
        if(NOT shaders)
            get_property(shaders GLOBAL PROPERTY BADGER_SHADERS_BUILT)
            # The target that writes them may be defined later.
            list(APPEND depends badger_shaders)
        endif()
        foreach(backend IN LISTS backends)
            list(APPEND entries "Shaders/${backend}.tbsl=${shaders}/${backend}.tbsl")
            list(APPEND depends "${shaders}/${backend}.tbsl")
        endforeach()
    endif()

    set(directory "${CMAKE_CURRENT_BINARY_DIR}/${target}.files")
    file(MAKE_DIRECTORY "${directory}")
    set(package "${directory}/${arg_NAME}.bpk")
    set(source "${directory}/${arg_NAME}.c")
    set(outputs "${package}" "${source}")
    set(object_arguments "")
    if(MSVC)
        set(object "${directory}/${arg_NAME}_bytes.obj")
        string(TOLOWER "${CMAKE_C_COMPILER_ARCHITECTURE_ID}" machine)
        list(APPEND outputs "${object}")
        set(object_arguments --object "${object}" --machine ${machine})
        set_source_files_properties("${object}" PROPERTIES GENERATED TRUE EXTERNAL_OBJECT TRUE)
        target_sources(${target} PRIVATE "${object}")
    else()
        # The assembler reads the package as the source is compiled.
        set_source_files_properties("${source}" PROPERTIES OBJECT_DEPENDS "${package}")
    endif()
    add_custom_command(OUTPUT ${outputs}
        COMMAND ${packer} --output "${package}" --source "${source}" --symbol ${arg_NAME}
            ${object_arguments} ${entries}
        DEPENDS ${packer} ${depends}
        COMMENT "Packing the files ${target} carries"
        VERBATIM)
    target_sources(${target} PRIVATE "${source}")
endfunction()
