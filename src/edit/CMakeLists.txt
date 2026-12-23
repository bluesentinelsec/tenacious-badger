# Editing text a user types (badger/edit_buffer.h, badger/line_history.h,
# badger/keymap.h, badger/completion.h, badger/edit_actions.h; docs/editing.md):
# the primitives a line editor, a REPL or a text field is built from, apart
# from whatever draws them or sends them keys. Standard C, built on every
# platform.
set(TB_EDIT_SOURCES
    "${CMAKE_CURRENT_SOURCE_DIR}/edit_buffer.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/line_history.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/keymap.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/completion.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/edit_actions.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/window_keys.c"
    CACHE INTERNAL "Editing sources")
target_sources(badger PRIVATE ${TB_EDIT_SOURCES})
target_sources(badger_static PRIVATE ${TB_EDIT_SOURCES})
