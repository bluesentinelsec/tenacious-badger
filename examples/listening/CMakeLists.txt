cmake_minimum_required(VERSION 3.25)
project(listening LANGUAGES C)
include("${CMAKE_CURRENT_LIST_DIR}/../cmake/BadgerExample.cmake")

# Phrases of the library's instruments as WAV files, for somebody to listen to.
badger_example(listening SOURCES main.c notation.c phrases.c
    WITHOUT ruby windowing rhi renderer gui)

# Every phrase is written as music is, by an instrument there is, and is neither silent nor cut off.
badger_example_test(listening writes_every_phrase
    ARGS "${CMAKE_CURRENT_BINARY_DIR}/sounds"
    PROPERTIES RESOURCE_LOCK listening_sounds)
badger_example_test(listening says_when_there_is_no_such_phrase
    ARGS "${CMAKE_CURRENT_BINARY_DIR}/none" kazoo
    PROPERTIES PASS_REGULAR_EXPRESSION "no phrase begins with 'kazoo'")
