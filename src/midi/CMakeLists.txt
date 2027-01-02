# MIDI: messages, the events that come of them, files and ports. What opens
# the ports of a system is its platform adapter's.
set(TB_MIDI_SOURCES
    "${CMAKE_CURRENT_SOURCE_DIR}/midi.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/midi_file_read.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/midi_file_write.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/midi_map.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/midi_port.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/midi_virtual.c"
    CACHE INTERNAL "MIDI")
target_sources(badger PRIVATE ${TB_MIDI_SOURCES})
target_sources(badger_static PRIVATE ${TB_MIDI_SOURCES})
