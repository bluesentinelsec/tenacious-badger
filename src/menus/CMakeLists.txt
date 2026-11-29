# Menus every game has, over the engine's settings: the options menu.
set(TB_MENUS_SOURCES
    "${CMAKE_CURRENT_SOURCE_DIR}/options_menu.c"
    CACHE INTERNAL "Menus sources")
target_sources(badger PRIVATE ${TB_MENUS_SOURCES})
target_sources(badger_static PRIVATE ${TB_MENUS_SOURCES})
