cmake_minimum_required(VERSION 3.25)
project(minimal_game LANGUAGES C)
include("${CMAKE_CURRENT_LIST_DIR}/../cmake/BadgerExample.cmake")

# The smallest game, on the application runner: a sprite that a mapped
# action moves, in fixed ticks, with a sound. DATA copies its sprite and its
# sound beside the program, as minimal_game.data, where the runner's VFS
# finds them; SHADERS gives it the engine's shader libraries.
badger_example(minimal_game SOURCES main.c game.c DATA data SHADERS WITHOUT ruby)
# The game played with no player: the same application, stepped by a test
# on a clock of its own, with keys fed to its loop.
badger_example(minimal_game_test SOURCES game_test.c game.c)
# The test's programs read the game's data, which the game's programs copy.
foreach(target IN ITEMS minimal_game_test minimal_game_test_shared)
    if(TARGET ${target})
        add_dependencies(${target} minimal_game)
    endif()
endforeach()

# 77 is "this cannot run here": no window system, as on a machine without a
# display. In a window, for the test's sake: a game opens the whole display.
badger_example_test(minimal_game draws_three_frames
    ARGS --renderer=null --frames=3 --display.window_mode=windowed
    PROPERTIES SKIP_RETURN_CODE 77)
badger_example_test(minimal_game_test moves_its_sprite_and_plays_its_sound
    PROPERTIES SKIP_RETURN_CODE 77)
