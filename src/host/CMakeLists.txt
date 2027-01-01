# The host: an application that shows the scenes registered with it on a
# home screen, plays them with fades, and gives each the shell of pause,
# options, return home and exit; its command line; and the kit that the
# engine's developer scenes draw with.
set(TB_HOST_SOURCES
    "${CMAKE_CURRENT_SOURCE_DIR}/host.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/host_cards.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/host_context.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/host_director.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/host_home.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/host_input.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/host_kit.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/host_kit_inspector.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/host_kit_shapes.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/host_layers.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/host_list.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/host_doc.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/host_format.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/host_main.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/host_pack.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/host_package.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/host_play.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/host_new.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/host_plugins.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/host_project.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/host_repl.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/host_run.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/host_build.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/host_test.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/host_release.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/host_upgrade.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/host_rows.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/host_shell.c"
    CACHE INTERNAL "Host sources")
target_sources(badger PRIVATE ${TB_HOST_SOURCES})
target_sources(badger_static PRIVATE ${TB_HOST_SOURCES})
# The host's own content, read at run time through a VFS: its screens'
# layout files and their theme, under Content/UI/. A host application copies
# it into its content directory beside its executable.
set(TB_HOST_CONTENT "${PROJECT_SOURCE_DIR}/resources/host"
    CACHE INTERNAL "The host's content, under Content/")
