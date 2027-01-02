cmake_minimum_required(VERSION 3.25)
project(chiptune LANGUAGES C)
include("${CMAKE_CURRENT_LIST_DIR}/../cmake/BadgerExample.cmake")

# A tune for the sound chips of five machines, kept as a file and rendered.
badger_example(chiptune SOURCES main.c chiptune.c
    WITHOUT ruby windowing rhi renderer gui)
badger_example(chiptune_test SOURCES chiptune_test.c chiptune.c
    WITHOUT ruby windowing rhi renderer gui)

badger_example_test(chiptune renders_a_tune
    ARGS "${CMAKE_CURRENT_BINARY_DIR}/tune.json" "${CMAKE_CURRENT_BINARY_DIR}/tune.wav" --stems
    PROPERTIES RESOURCE_LOCK chiptune_tune PASS_REGULAR_EXPRESSION
        "tune.wav: 5 tracks, 2[0-9]\\.[0-9]+ seconds, peak 0\\.[0-9]+, 7 files")
badger_example_test(chiptune_test plays
    ARGS "${CMAKE_CURRENT_BINARY_DIR}/tested.json"
    PROPERTIES RESOURCE_LOCK chiptune_tested)
