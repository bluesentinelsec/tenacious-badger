# Effects: their registry, one at work, and the engine's types.
set(TB_EFFECT_SOURCES
    "${CMAKE_CURRENT_SOURCE_DIR}/effect.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/effect_types.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/sound_graph.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/sound_graph_file.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/sound_rack.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/type_drive.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/type_dynamics.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/type_movement.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/type_space.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/type_tone.c"
    CACHE INTERNAL "Effects")
target_sources(badger PRIVATE ${TB_EFFECT_SOURCES})
target_sources(badger_static PRIVATE ${TB_EFFECT_SOURCES})
