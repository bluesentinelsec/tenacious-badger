# Music: MusicXML scores.
set(TB_MUSIC_SOURCES
    "${CMAKE_CURRENT_SOURCE_DIR}/musicxml_archive.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/musicxml_attributes.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/musicxml_chords.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/musicxml_draft.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/musicxml_groups.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/musicxml_marks.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/musicxml_instruments.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/musicxml_notes.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/musicxml_order.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/musicxml_playback.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/musicxml_schema.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/musicxml_score.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/musicxml_signs.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/musicxml_spans.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/musicxml_tables.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/musicxml_value.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/musicxml_write.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/musicxml_write_marks.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/musicxml_write_note.c"
    CACHE INTERNAL "Music sources")
target_sources(badger PRIVATE ${TB_MUSIC_SOURCES})
target_sources(badger_static PRIVATE ${TB_MUSIC_SOURCES})
