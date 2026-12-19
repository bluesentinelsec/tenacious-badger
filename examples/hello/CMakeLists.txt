cmake_minimum_required(VERSION 3.25)
project(hello LANGUAGES C)
include("${CMAKE_CURRENT_LIST_DIR}/../cmake/BadgerExample.cmake")

badger_example(hello SOURCES main.c)
badger_example_test(hello says_the_version
    PROPERTIES PASS_REGULAR_EXPRESSION "^Tenacious Badger [0-9]+\\.[0-9]+\\.[0-9]+")
