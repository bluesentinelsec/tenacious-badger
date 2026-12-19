cmake_minimum_required(VERSION 3.25)
project(hello LANGUAGES C)
include("${CMAKE_CURRENT_LIST_DIR}/../cmake/BadgerExample.cmake")

# A console program: linked statically, it holds none of what it does not
# call.
badger_example(hello SOURCES main.c WITHOUT ruby windowing rhi renderer gui)
# The version the library says, then the one the headers said.
badger_example_test(hello says_the_version
    PROPERTIES PASS_REGULAR_EXPRESSION
    "^Tenacious Badger [0-9]+\\.[0-9]+\\.[0-9]+[^ ]* \\(built with [0-9]+\\.[0-9]+\\.[0-9]+[^ ]*, ABI [0-9]+\\)")
