# Scenes at run time: the tree of actors made from a scene file, the stack of
# scenes that run, and a project's flow between them.
set(TB_SCENE_SOURCES
    "${CMAKE_CURRENT_SOURCE_DIR}/scene.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/scene_flow.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/scene_run.c"
    CACHE INTERNAL "Scene sources")
target_sources(badger PRIVATE ${TB_SCENE_SOURCES})
target_sources(badger_static PRIVATE ${TB_SCENE_SOURCES})
