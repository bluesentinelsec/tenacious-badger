# Menus every game has: the options over the engine's settings, and a game's
# whole set of them (a main menu, a pause menu, saving and loading, the
# prompt for a gamepad that went).
#
# Their layouts, layouts/*.json, travel in the library: each file is written
# as a C source when CMake configures, and again whenever it changes, which
# makes CMake configure again.
file(MAKE_DIRECTORY "${PROJECT_BINARY_DIR}/generated/menus")
set(TB_MENUS_LAYOUT_SOURCES "")
foreach(layout main pause options slots reconnect)
    set(INPUT "${CMAKE_CURRENT_SOURCE_DIR}/layouts/${layout}.json")
    set(OUTPUT "${PROJECT_BINARY_DIR}/generated/menus/menus_layout_${layout}.c")
    set(NAME "tb_menus_layout_${layout}")
    include("${PROJECT_SOURCE_DIR}/cmake/EmbedText.cmake")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${INPUT}")
    list(APPEND TB_MENUS_LAYOUT_SOURCES "${OUTPUT}")
endforeach()
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${PROJECT_SOURCE_DIR}/cmake/EmbedText.cmake")
unset(INPUT)
unset(OUTPUT)
unset(NAME)
set(TB_MENUS_SOURCES
    ${TB_MENUS_LAYOUT_SOURCES}
    "${CMAKE_CURRENT_SOURCE_DIR}/game_menus.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/game_menus_app.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/game_menus_slots.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/menus_text.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/options_graphics.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/options_menu.c"
    CACHE INTERNAL "Menus sources")
unset(TB_MENUS_LAYOUT_SOURCES)
target_sources(badger PRIVATE ${TB_MENUS_SOURCES})
target_sources(badger_static PRIVATE ${TB_MENUS_SOURCES})
