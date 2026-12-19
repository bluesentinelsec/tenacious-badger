cmake_minimum_required(VERSION 3.25)
project(file_transform LANGUAGES C)
include("${CMAKE_CURRENT_LIST_DIR}/../cmake/BadgerExample.cmake")

# The program, and its tests: the same logic, transform.c, with the process
# around it in one and a test's streams in the other.
badger_example(file_transform SOURCES main.c transform.c
    WITHOUT ruby windowing rhi renderer gui)
badger_example(file_transform_tests SOURCES tests.c transform.c)

# Each case runs the whole program in the test's own process (tests.c), in a
# directory of its own for the files it makes.
set(file_transform_cases
    line_endings_are_rewritten
    a_line_ending_split_between_blocks_is_one
    base64_is_written_and_read_back
    text_that_is_not_base64_is_refused
    what_is_compressed_decompresses_to_what_it_was
    input_that_is_not_gzip_is_refused
    checksums_are_the_published_ones
    an_option_comes_from_the_command_line_the_environment_or_a_file
    a_file_is_transformed_into_a_file
    a_file_that_cannot_be_used_is_named_with_the_reason
    an_interrupt_leaves_no_partial_output
    a_program_already_asked_to_stop_does_no_work
    progress_is_a_line_that_is_redrawn_and_then_erased
    progress_is_erased_when_the_program_is_interrupted
    a_wrong_command_line_is_explained
    the_log_is_written_only_when_asked_for)
foreach(case IN LISTS file_transform_cases)
    foreach(variant IN ITEMS "" "_shared")
        if(TARGET file_transform_tests${variant})
            set(test_name examples.file_transform.${case})
            if(variant)
                string(APPEND test_name ".shared")
            endif()
            add_test(NAME ${test_name} COMMAND file_transform_tests${variant} ${case}
                "${CMAKE_CURRENT_BINARY_DIR}/work/${case}${variant}")
        endif()
    endforeach()
endforeach()

# The advanced benchmark: more than 4 GiB through the program in memory that
# stays under a quarter of a megabyte. It takes seconds where the others take
# none, so it is labelled, and it runs with the rest.
foreach(variant IN ITEMS "" "_shared")
    if(TARGET file_transform_tests${variant})
        set(test_name examples.file_transform.gigabytes_are_transformed_in_bounded_memory)
        if(variant)
            string(APPEND test_name ".shared")
        endif()
        add_test(NAME ${test_name}
            COMMAND file_transform_tests${variant} gigabytes_are_transformed_in_bounded_memory
                "${CMAKE_CURRENT_BINARY_DIR}/work/gigabytes${variant}")
        set_tests_properties(${test_name} PROPERTIES LABELS long TIMEOUT 900)
    endif()
endforeach()

# End to end, as a user runs it: the program itself, a file named on its
# command line, and its result on its standard output.
badger_example_test(file_transform prints_the_checksum_of_a_file
    ARGS checksum --algorithm sha256 "${CMAKE_CURRENT_SOURCE_DIR}/data/sample.txt"
    PROPERTIES PASS_REGULAR_EXPRESSION
        "^a2ea32660dd5b1a6d180edee19b30fa694be702eb54beef1638a879d7b653fd2  .*sample\\.txt")
badger_example_test(file_transform answers_help
    ARGS --help
    PROPERTIES PASS_REGULAR_EXPRESSION "usage: file_transform")
# And through its standard streams, which pass bytes as they are on every
# platform: Base64 is decoded from standard input to standard output and
# encoded back, with a line feed, a carriage return, an end-of-file
# character and a zero among the bytes.
foreach(variant IN ITEMS "" "_shared")
    if(TARGET file_transform${variant})
        set(test_name examples.file_transform.pipes_carry_bytes_as_they_are)
        if(variant)
            string(APPEND test_name ".shared")
        endif()
        add_test(NAME ${test_name}
            COMMAND "${CMAKE_COMMAND}" "-DPROGRAM=$<TARGET_FILE:file_transform${variant}>"
                "-DENCODED=${CMAKE_CURRENT_SOURCE_DIR}/data/bytes.base64"
                "-DWORK=${CMAKE_CURRENT_BINARY_DIR}/work/pipes${variant}"
                -P "${CMAKE_CURRENT_SOURCE_DIR}/ExpectPipes.cmake")
    endif()
endforeach()
