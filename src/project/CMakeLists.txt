# Projects: the boot path of a game or an application, from its project.json.
set(TB_PROJECT_SOURCES
    "${CMAKE_CURRENT_SOURCE_DIR}/project.c"
    CACHE INTERNAL "Project sources")
target_sources(badger PRIVATE ${TB_PROJECT_SOURCES})
target_sources(badger_static PRIVATE ${TB_PROJECT_SOURCES})
