# Terminals (badger/terminal.h, docs/terminal.md): the front over each
# platform's driver, the decoder of what terminals send, and the virtual
# terminal; the cells text takes (badger/cells.h); the line editor
# (badger/line_editor.h); the screen (badger/screen.h); and VT sequences
# (badger/vt.h). They are standard C, built on every platform; the drivers
# are the platform adapters' (TB_TERMINAL_DRIVER_SOURCES).
set(TB_TERMINAL_SOURCES
    "${CMAKE_CURRENT_SOURCE_DIR}/terminal.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/terminal_decode.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/cells.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/line_editor.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/screen.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/vt.c"
    CACHE INTERNAL "Terminal sources")
target_sources(badger PRIVATE ${TB_TERMINAL_SOURCES})
target_sources(badger_static PRIVATE ${TB_TERMINAL_SOURCES})
