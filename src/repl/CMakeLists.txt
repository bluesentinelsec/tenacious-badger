# The Ruby REPL (badger/ruby_repl.h, docs/repl.md): a script session joined to
# the editing primitives, run on a terminal, a pipe, or keys a program hands
# it. Standard C, built on every platform.
set(TB_REPL_SOURCES
    "${CMAKE_CURRENT_SOURCE_DIR}/ruby_repl.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/ruby_repl_view.c"
    CACHE INTERNAL "REPL sources")
target_sources(badger PRIVATE ${TB_REPL_SOURCES})
target_sources(badger_static PRIVATE ${TB_REPL_SOURCES})
