# Saved games: the save store, slots of bytes written atomically with a
# backup, and saves as documents of the data model over it.
set(TB_SAVE_SOURCES
    "${CMAKE_CURRENT_SOURCE_DIR}/save_games.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/save_store.c"
    CACHE INTERNAL "Saved game sources")
target_sources(badger PRIVATE ${TB_SAVE_SOURCES})
target_sources(badger_static PRIVATE ${TB_SAVE_SOURCES})
