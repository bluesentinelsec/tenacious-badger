# Documentation of a project's Ruby (badger/doc.h, docs/doc.md): an index of
# what the project declares, read by the engine's own mruby parser, looked up
# and rendered as go doc does Go's.
set(TB_DOC_SOURCES
    "${CMAKE_CURRENT_SOURCE_DIR}/doc_extract.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/doc_index.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/doc_render.c"
    CACHE INTERNAL "Documentation index sources")
# The extractor reads mruby's parser, whose headers are the engine's own and private.
set_source_files_properties("${CMAKE_CURRENT_SOURCE_DIR}/doc_extract.c" DIRECTORY "${PROJECT_SOURCE_DIR}/src"
    PROPERTIES INCLUDE_DIRECTORIES "${TB_MRUBY_INCLUDE_DIRECTORIES}")
target_sources(badger PRIVATE ${TB_DOC_SOURCES})
target_sources(badger_static PRIVATE ${TB_DOC_SOURCES})
