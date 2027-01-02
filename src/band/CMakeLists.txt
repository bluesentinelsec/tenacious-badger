# Bands: instruments that play a piece together, and live.
set(TB_BAND_SOURCES
    "${CMAKE_CURRENT_SOURCE_DIR}/band.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/band_export.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/band_render.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/band_usual.c"
    CACHE INTERNAL "Bands")
target_sources(badger PRIVATE ${TB_BAND_SOURCES})
target_sources(badger_static PRIVATE ${TB_BAND_SOURCES})
