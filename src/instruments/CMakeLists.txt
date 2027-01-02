# Instruments: musical events, presets, what plays them, and the engine's kinds of synthesis.
include("${PROJECT_SOURCE_DIR}/cmake/EmbedFiles.cmake")
tb_embed_files(OUTPUT tb_instrument_catalog_source
    DIRECTORY "${PROJECT_SOURCE_DIR}/resources/instruments" SOURCE instruments/instrument_catalog_files.c
    HEADER src/instruments/instrument_catalog_internal.h TYPE tb_instrument_catalog_file
    ARRAY tb_instrument_catalog_files COUNT tb_instrument_catalog_file_count)
set(TB_INSTRUMENT_SOURCES
    "${tb_instrument_catalog_source}"
    "${CMAKE_CURRENT_SOURCE_DIR}/chip.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/fm.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/instrument.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/instrument_catalog.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/instrument_cooked.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/instrument_file.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/instrument_preset.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/instrument_types.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/music_event.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/type_c64.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/type_cymbal.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/type_drum.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/type_gameboy.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/type_genesis.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/type_nes.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/type_opl.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/type_pc_speaker.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/type_plucked.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/type_psg.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/type_sampler.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/type_snes.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/type_subtractive.c"
    CACHE INTERNAL "Instruments")
target_sources(badger PRIVATE ${TB_INSTRUMENT_SOURCES})
target_sources(badger_static PRIVATE ${TB_INSTRUMENT_SOURCES})
