# Scores played by instruments: what goes from a score to a sequence and a band.
set(TB_SCORE_SOURCES
    "${CMAKE_CURRENT_SOURCE_DIR}/score_band.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/score_export.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/score_loudness.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/score_perform.c"
    CACHE INTERNAL "Scores played")
target_sources(badger PRIVATE ${TB_SCORE_SOURCES})
target_sources(badger_static PRIVATE ${TB_SCORE_SOURCES})
