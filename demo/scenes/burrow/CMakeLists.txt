# Burrow, the graybox shooter, from the game's library (src/CMakeLists.txt),
# its files from Burrow's own content.
if(TARGET burrow_game)
    badger_demo_add(NAME burrow TITLE "Burrow" CATEGORY "Games/Shooters"
        DESCRIPTION "The showcase game: fly through a graybox room with the mouse and the keys, or a gamepad, with Burrow's own controls and HUD."
        SOURCES burrow_demo.c LIBRARIES burrow_game RESOURCES "${TB_BURROW_CONTENT}")
endif()
