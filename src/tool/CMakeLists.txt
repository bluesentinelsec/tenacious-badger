# Tools: a command-line tool project, run: its main(args) called with the
# features its manifest grants (badger/tool.h, docs/tools.md).
set(TB_TOOL_SOURCES
    "${CMAKE_CURRENT_SOURCE_DIR}/tool.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/tool_tests.c"
    CACHE INTERNAL "Tool sources")
target_sources(badger PRIVATE ${TB_TOOL_SOURCES})
target_sources(badger_static PRIVATE ${TB_TOOL_SOURCES})
