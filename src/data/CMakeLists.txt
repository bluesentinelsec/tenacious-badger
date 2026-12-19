# The data model: the type registry, and documents of projects and scenes
# read, checked, migrated and written by it.
set(TB_DATA_SOURCES
    "${CMAKE_CURRENT_SOURCE_DIR}/data_check.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/data_components.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/data_diagnostics.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/data_node.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/data_project.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/data_registry.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/data_save.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/data_scene.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/data_schema.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/data_struct.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/data_struct_json.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/data_struct_node.c"
    CACHE INTERNAL "Data model sources")
target_sources(badger PRIVATE ${TB_DATA_SOURCES})
target_sources(badger_static PRIVATE ${TB_DATA_SOURCES})
