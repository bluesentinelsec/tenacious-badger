cmake_minimum_required(VERSION 3.25)
project(piano LANGUAGES C)
include("${CMAKE_CURRENT_LIST_DIR}/../cmake/BadgerExample.cmake")

# An instrument played on the computer's keyboard, with the mouse, or from a
# MIDI keyboard: a window on the application runner, and a band of one part.
badger_example(piano SOURCES main.c piano.c SHADERS WITHOUT ruby)
# What it does, with no window and no device: keys pressed by a test, and the
# sound listened to.
badger_example(piano_test SOURCES piano_test.c piano.c
    WITHOUT ruby windowing rhi renderer gui)

# 77 is "this cannot run here": no window system, or a library with no fonts.
badger_example_test(piano draws_three_frames ARGS --renderer=null --frames=3
    PROPERTIES SKIP_RETURN_CODE 77)
badger_example_test(piano_test plays)
