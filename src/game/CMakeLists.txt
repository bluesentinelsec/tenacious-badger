# The game loop: fixed ticks, frames between them, pausing, settings applied
# as they change, and quitting; and the first-person controller a game
# steers its camera with.
set(TB_GAME_SOURCES
    "${CMAKE_CURRENT_SOURCE_DIR}/first_person.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/game_loop.c"
    CACHE INTERNAL "Game loop sources")
target_sources(badger PRIVATE ${TB_GAME_SOURCES})
target_sources(badger_static PRIVATE ${TB_GAME_SOURCES})
