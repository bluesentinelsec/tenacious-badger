# What instruments and effects have in common: their parameters, and how files hold them.
set(TB_SOUND_SOURCES
    "${CMAKE_CURRENT_SOURCE_DIR}/event_queue.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/sound_file.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/sound_parameter.c"
    CACHE INTERNAL "Parameters of sound")
target_sources(badger PRIVATE ${TB_SOUND_SOURCES})
target_sources(badger_static PRIVATE ${TB_SOUND_SOURCES})
