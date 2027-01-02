cmake_minimum_required(VERSION 3.25)
project(headless_synth LANGUAGES C)
include("${CMAKE_CURRENT_LIST_DIR}/../cmake/BadgerExample.cmake")

# An instrument from a file, a phrase, and a WAV file: music with no window,
# no device and no host.
badger_example(headless_synth SOURCES main.c DATA data
    WITHOUT ruby windowing rhi renderer gui)

badger_example_test(headless_synth renders_a_phrase
    ARGS "${CMAKE_CURRENT_SOURCE_DIR}/data/glass-organ.json"
        "${CMAKE_CURRENT_BINARY_DIR}/phrase.wav"
    PROPERTIES RESOURCE_LOCK headless_synth_phrase PASS_REGULAR_EXPRESSION
        "phrase.wav: Glass organ, 1[0-9]\\.[0-9]+ seconds, of which [0-9.]+ die away, peak 0\\.[1-9]")
# A file that is no instrument is refused, with where it goes wrong.
badger_example_test(headless_synth says_what_is_wrong_with_a_preset
    ARGS "${CMAKE_CURRENT_SOURCE_DIR}/CMakeLists.txt" "${CMAKE_CURRENT_BINARY_DIR}/none.wav"
    PROPERTIES PASS_REGULAR_EXPRESSION "CMakeLists.txt:1:1: ")
