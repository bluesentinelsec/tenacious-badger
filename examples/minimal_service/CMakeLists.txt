cmake_minimum_required(VERSION 3.25)
project(minimal_service LANGUAGES C)
include("${CMAKE_CURRENT_LIST_DIR}/../cmake/BadgerExample.cmake")

# A daemon on the application runner. Its profile names what runs a program
# with no front, so its static program holds none of what a window needs:
# examples.minimal_service.holds_only_what_it_calls says so.
badger_example(minimal_service SOURCES main.c
    WITHOUT ruby windowing rhi renderer gui audio input shader fonts scene loop)

# Three beats, a hundredth of a second apart, and it leaves by itself.
badger_example_test(minimal_service beats_and_leaves ARGS --period 0.01 --beats 3
    PROPERTIES PASS_REGULAR_EXPRESSION
        "beat 1[\r\n]+.*beat 2[\r\n]+.*beat 3[\r\n]+minimal_service: stopped: its beats are done")
# Asked to stop in its second beat, as the system would ask it, it runs no
# third, puts away what it holds, and leaves with success. It was given no
# number of beats: left alone it would run until it was ended.
badger_example_test(minimal_service stops_when_it_is_asked_to ARGS --period 0.01 --ask-at 2
    PROPERTIES PASS_REGULAR_EXPRESSION "beat 2[\r\n]+minimal_service: stopped: terminated"
               TIMEOUT 30)
# Once more for the status: a pattern that passes says nothing of it.
badger_example_test(minimal_service leaves_with_success_when_asked_to_stop
    ARGS --period 0.01 --ask-at 2
    PROPERTIES TIMEOUT 30)
badger_example_test(minimal_service refuses_a_period_of_no_time ARGS --period 0
    PROPERTIES PASS_REGULAR_EXPRESSION "minimal_service: error: --period: more than 0 seconds")
badger_example_test(minimal_service answers_help ARGS --help
    PROPERTIES PASS_REGULAR_EXPRESSION "A daemon in one description")
