# Sequences: music as data, and what plays it.
set(TB_SEQUENCE_SOURCES
    "${CMAKE_CURRENT_SOURCE_DIR}/event_processor.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/event_types.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/sequence.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/sequence_file.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/sequence_program.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/sequencer.c"
    CACHE INTERNAL "Sequences")
target_sources(badger PRIVATE ${TB_SEQUENCE_SOURCES})
target_sources(badger_static PRIVATE ${TB_SEQUENCE_SOURCES})
