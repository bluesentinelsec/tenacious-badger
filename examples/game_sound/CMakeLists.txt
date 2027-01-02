cmake_minimum_required(VERSION 3.25)
project(game_sound LANGUAGES C)
include("${CMAKE_CURRENT_LIST_DIR}/../cmake/BadgerExample.cmake")

# A walk among things that sound: what a game does with the audio facade.
badger_example(game_sound SOURCES main.c walk.c sounds.c SHADERS WITHOUT ruby)
# The same walk with no window and no device, listened to by a test.
badger_example(game_sound_test SOURCES game_sound_test.c walk.c sounds.c
    WITHOUT ruby windowing rhi renderer gui)

# 77 is "this cannot run here": no window system, or a library with no fonts.
badger_example_test(game_sound draws_three_frames ARGS --renderer=null --frames=3
    PROPERTIES SKIP_RETURN_CODE 77)
badger_example_test(game_sound_test is_heard)
