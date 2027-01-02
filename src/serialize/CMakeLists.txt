# Serialization: JSON and XML now, binary formats later.
set(TB_SERIALIZE_SOURCES
    "${CMAKE_CURRENT_SOURCE_DIR}/json_document.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/json_reader.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/json_writer.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/xml_decode.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/xml_document.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/xml_reader.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/xml_writer.c"
    CACHE INTERNAL "Serialization sources")
target_sources(badger PRIVATE ${TB_SERIALIZE_SOURCES})
target_sources(badger_static PRIVATE ${TB_SERIALIZE_SOURCES})
