include("${PROJECT_SOURCE_DIR}/cmake/EmbedProjectTemplates.cmake")
tb_embed_project_templates(tb_project_templates_source)
# Projects: the boot path of a game or an application, from its project.json.
set(TB_PROJECT_SOURCES
    "${CMAKE_CURRENT_SOURCE_DIR}/command.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/dependencies_cache.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/dependencies_checksum.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/dependencies_lock.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/dependencies_manifest.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/dependencies_resolve.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/dependencies_select.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/dependencies_source.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/dependencies_version.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/forge_github.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/project.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/project_new.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/project_new_files.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/project_new_publish.c"
    "${tb_project_templates_source}"
    "${CMAKE_CURRENT_SOURCE_DIR}/vcs.c"
    CACHE INTERNAL "Project sources")
target_sources(badger PRIVATE ${TB_PROJECT_SOURCES})
target_sources(badger_static PRIVATE ${TB_PROJECT_SOURCES})
