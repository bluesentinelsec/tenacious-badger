cmake_minimum_required(VERSION 3.25)
project(minimal_console LANGUAGES C)
include("${CMAKE_CURRENT_LIST_DIR}/../cmake/BadgerExample.cmake")

badger_example(minimal_console SOURCES main.c WITHOUT ruby windowing rhi renderer gui)

# The file is three lines, eight words and forty-one bytes, and the line the
# program writes says so, with the name it was given.
badger_example_test(minimal_console counts_a_file
    ARGS "${CMAKE_CURRENT_SOURCE_DIR}/data/sample.txt"
    PROPERTIES PASS_REGULAR_EXPRESSION "^3 8 41 .*sample\\.txt")
# A file that is not there is an error that names it and says why, and the
# program fails: once for the status, once for the message.
badger_example_test(minimal_console fails_on_a_missing_file
    ARGS "${CMAKE_CURRENT_SOURCE_DIR}/data/no-such-file.txt"
    PROPERTIES WILL_FAIL TRUE)
badger_example_test(minimal_console names_a_missing_file_and_why
    ARGS "${CMAKE_CURRENT_SOURCE_DIR}/data/no-such-file.txt"
    PROPERTIES PASS_REGULAR_EXPRESSION "cannot open '.*no-such-file\\.txt': not found")
# A directory is not a file to count, and is told apart from a missing one.
badger_example_test(minimal_console refuses_a_directory
    ARGS "${CMAKE_CURRENT_SOURCE_DIR}/data"
    PROPERTIES PASS_REGULAR_EXPRESSION "minimal_console: cannot (open|read) ")
# A command line without a file is wrong: the usage, and a failure.
badger_example_test(minimal_console fails_without_a_file
    PROPERTIES WILL_FAIL TRUE)
badger_example_test(minimal_console says_how_it_is_used_without_a_file
    PROPERTIES PASS_REGULAR_EXPRESSION "usage: minimal_console")
badger_example_test(minimal_console answers_help
    ARGS --help
    PROPERTIES PASS_REGULAR_EXPRESSION "Count the lines, the words and the bytes of a file")
