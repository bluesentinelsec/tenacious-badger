cmake_minimum_required(VERSION 3.25)
project(text_search LANGUAGES C)
include("${CMAKE_CURRENT_LIST_DIR}/../cmake/BadgerExample.cmake")

badger_example(text_search SOURCES main.c WITHOUT ruby windowing rhi renderer gui)

# The word is on the fourth line, at the fifth character and the seventeenth, and the counts
# are of the file's characters, not its bytes: it holds é, 漢, 字, 🦡, Ü and ë.
badger_example_test(text_search finds_a_word_and_its_column_in_characters
    ARGS badger "${CMAKE_CURRENT_SOURCE_DIR}/data/notes.txt"
    PROPERTIES PASS_REGULAR_EXPRESSION
    "^4:5: Ünë badger, two badgers\\.\n4:17: Ünë badger, two badgers\\.\n2 matches in 5 lines, 118 characters, 128 bytes\n$")
# Ignoring case finds Badger too, and the column of a match after Ünë is
# still counted in characters.
badger_example_test(text_search ignores_ascii_case_when_asked
    ARGS --ignore-case BADGER "${CMAKE_CURRENT_SOURCE_DIR}/data/notes.txt"
    PROPERTIES PASS_REGULAR_EXPRESSION
    "^2:11: The honey Badger does not wait\\.\n4:5: Ünë badger, two badgers\\.\n4:17: Ünë badger, two badgers\\.\n3 matches in 5 lines")
# A word that is not there is no failure.
badger_example_test(text_search reports_no_match
    ARGS wolverine "${CMAKE_CURRENT_SOURCE_DIR}/data/notes.txt"
    PROPERTIES PASS_REGULAR_EXPRESSION "^0 matches in 5 lines")
# A file in Latin-1 is not UTF-8: refused, with the byte that is wrong.
badger_example_test(text_search refuses_a_file_that_is_not_utf8
    ARGS cafe "${CMAKE_CURRENT_SOURCE_DIR}/data/latin1.txt"
    PROPERTIES WILL_FAIL TRUE)
badger_example_test(text_search names_the_byte_that_is_not_utf8
    ARGS cafe "${CMAKE_CURRENT_SOURCE_DIR}/data/latin1.txt"
    PROPERTIES PASS_REGULAR_EXPRESSION "is not UTF-8: byte 35 is wrong")
badger_example_test(text_search names_a_missing_file_and_why
    ARGS badger "${CMAKE_CURRENT_SOURCE_DIR}/data/no-such-file.txt"
    PROPERTIES PASS_REGULAR_EXPRESSION "cannot read '.*no-such-file\\.txt': not found")
badger_example_test(text_search refuses_an_empty_word
    ARGS "" "${CMAKE_CURRENT_SOURCE_DIR}/data/notes.txt"
    PROPERTIES WILL_FAIL TRUE)
badger_example_test(text_search answers_help
    ARGS --help
    PROPERTIES PASS_REGULAR_EXPRESSION "Find a word in a UTF-8 file")
