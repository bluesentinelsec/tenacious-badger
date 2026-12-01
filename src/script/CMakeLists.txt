# Scripts: Ruby, run by the engine's mruby (src/mruby), loaded through a VFS
# (badger/script.h, docs/scripting.md).
set(TB_SCRIPT_SOURCES
    "${CMAKE_CURRENT_SOURCE_DIR}/script.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/script_actor.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/script_debug.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/script_scene.c"
    CACHE INTERNAL "Script sources")
# The binding calls mruby, whose headers are the engine's own and private.
set_source_files_properties(${TB_SCRIPT_SOURCES} DIRECTORY "${PROJECT_SOURCE_DIR}/src"
    PROPERTIES INCLUDE_DIRECTORIES "${TB_MRUBY_INCLUDE_DIRECTORIES}")
target_sources(badger PRIVATE ${TB_SCRIPT_SOURCES})
target_sources(badger_static PRIVATE ${TB_SCRIPT_SOURCES})
