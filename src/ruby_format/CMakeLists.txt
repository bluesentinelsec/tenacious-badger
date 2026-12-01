# The Ruby formatter (badger/ruby_format.h, docs/ruby-format.md): Ruby laid
# out in one fixed layout, with one spelling of each thing, read by the
# engine's own mruby parser.
set(TB_RUBY_FORMAT_SOURCES
    "${CMAKE_CURRENT_SOURCE_DIR}/ruby_format.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/ruby_format_diff.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/ruby_format_layout.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/ruby_format_rewrite.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/ruby_format_rules.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/ruby_format_tree.c"
    CACHE INTERNAL "Ruby formatter sources")
# The formatter reads mruby's parser, whose headers are the engine's own and private.
set_source_files_properties(${TB_RUBY_FORMAT_SOURCES} DIRECTORY "${PROJECT_SOURCE_DIR}/src"
    PROPERTIES INCLUDE_DIRECTORIES "${TB_MRUBY_INCLUDE_DIRECTORIES}")
target_sources(badger PRIVATE ${TB_RUBY_FORMAT_SOURCES})
target_sources(badger_static PRIVATE ${TB_RUBY_FORMAT_SOURCES})
