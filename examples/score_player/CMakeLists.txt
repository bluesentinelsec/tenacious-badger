cmake_minimum_required(VERSION 3.25)
project(score_player LANGUAGES C)
include("${CMAKE_CURRENT_LIST_DIR}/../cmake/BadgerExample.cmake")

# A MusicXML score, played or rendered, and written again.
badger_example(score_player SOURCES main.c DATA data
    WITHOUT ruby windowing rhi renderer gui)

set(score "${CMAKE_CURRENT_SOURCE_DIR}/data/badger-blues.musicxml")
badger_example_test(score_player renders_a_score
    ARGS "${score}" --wav "${CMAKE_CURRENT_BINARY_DIR}/blues.wav" --melody fusion-lead
    PROPERTIES RESOURCE_LOCK score_player_blues PASS_REGULAR_EXPRESSION
        "Badger Blues, 12 bars.*Jazz Guitar: Fusion lead.*Bass: .*Drums: .*blues.wav: 4[0-9]\\.")
badger_example_test(score_player says_what_is_wrong_with_a_score
    ARGS "${CMAKE_CURRENT_SOURCE_DIR}/CMakeLists.txt" --wav "${CMAKE_CURRENT_BINARY_DIR}/none.wav"
    PROPERTIES PASS_REGULAR_EXPRESSION "CMakeLists.txt:1:1: ")
foreach(variant IN ITEMS "" "_shared")
    if(TARGET score_player${variant})
        set(test_name examples.score_player.a_score_written_again_is_the_same_music)
        if(variant)
            string(APPEND test_name ".shared")
        endif()
        add_test(NAME ${test_name}
            COMMAND "${CMAKE_COMMAND}" "-DPROGRAM=$<TARGET_FILE:score_player${variant}>"
                "-DSCORE=${score}" "-DWORK=${CMAKE_CURRENT_BINARY_DIR}/work${variant}"
                -P "${CMAKE_CURRENT_SOURCE_DIR}/ExpectSameMusic.cmake")
    endif()
endforeach()
