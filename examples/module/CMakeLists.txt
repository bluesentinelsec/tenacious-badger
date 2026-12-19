cmake_minimum_required(VERSION 3.25)
project(module LANGUAGES C)
include("${CMAKE_CURRENT_LIST_DIR}/../cmake/BadgerExample.cmake")

# A program, and the native module it takes: linked into `module`, and loaded
# by `module_shared` from the shared library beside it.
badger_example(module SOURCES main.c)
badger_example_module(module MODULE module_kit SOURCES kit.c
    FILE_DEFINITION MODULE_EXAMPLE_KIT_FILE)

# The tour uses each entry the module added, and fails if one does not work.
badger_example_test(module uses_each_entry_the_module_adds)
# A script requires the module's native library of Ruby by the module's
# name, and calls the class it defines in C.
badger_example_test(module requires_the_modules_ruby_library
    PROPERTIES PASS_REGULAR_EXPRESSION "ruby +Kit::Dial: required as \"badger.example/kit\"")
# The command line finds the command the module added.
badger_example_test(module runs_the_modules_command ARGS kit-greet badger
    PROPERTIES PASS_REGULAR_EXPRESSION "^hello, badger, from the kit")
# And lists it with the program's own.
badger_example_test(module lists_the_modules_command ARGS help
    PROPERTIES PASS_REGULAR_EXPRESSION "kit-greet +Greet someone, from the kit")
