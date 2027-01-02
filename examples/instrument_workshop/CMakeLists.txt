cmake_minimum_required(VERSION 3.25)
project(instrument_workshop LANGUAGES C)
include("${CMAKE_CURRENT_LIST_DIR}/../cmake/BadgerExample.cmake")

# Instruments made by hand: a control for each parameter, keys to play, and
# a file that is heard again whenever an editor saves it.
badger_example(instrument_workshop SOURCES main.c workshop.c SHADERS WITHOUT ruby)
# The workshop with no window and no device.
badger_example(instrument_workshop_test SOURCES workshop_test.c workshop.c
    WITHOUT ruby windowing rhi renderer gui)

# 77 is "this cannot run here": no window system, or a library with no fonts.
badger_example_test(instrument_workshop draws_three_frames
    ARGS "${CMAKE_CURRENT_BINARY_DIR}/shown.json" --renderer=null --frames=3
    PROPERTIES SKIP_RETURN_CODE 77)
badger_example_test(instrument_workshop_test works
    ARGS "${CMAKE_CURRENT_BINARY_DIR}/tested.json"
    PROPERTIES RESOURCE_LOCK instrument_workshop_tested)
