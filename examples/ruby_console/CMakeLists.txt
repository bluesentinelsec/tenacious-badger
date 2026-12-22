cmake_minimum_required(VERSION 3.25)
project(ruby_console LANGUAGES C)
include("${CMAKE_CURRENT_LIST_DIR}/../cmake/BadgerExample.cmake")

badger_example(ruby_console SOURCES main.c WITHOUT windowing rhi renderer gui)

# Each test presses keys with no terminal: a word is a keystroke when it
# names one (C-r, Tab, Space, Enter), and text to type when it does not.

# The class the program defines in C is read and set from Ruby, and the
# program sees the change.
badger_example_test(ruby_console sets_the_thermostat_from_ruby
    ARGS --keys "Thermostat.target Enter Thermostat.target=22.5 Enter .status Enter"
    PROPERTIES PASS_REGULAR_EXPRESSION
    "^>> Thermostat.target\n=> 20.0\n>> Thermostat.target=22.5\n=> 22.5\n>> .status\ntarget 22.5, heating\n$")
# Tab completes a method of the class defined in C.
badger_example_test(ruby_console completes_the_classes_methods
    ARGS --keys "Thermostat.ro Tab Enter"
    PROPERTIES PASS_REGULAR_EXPRESSION "^>> Thermostat.room\n=> 18.5\n$")
# An error a method in C raises is printed, and the console goes on.
badger_example_test(ruby_console reports_an_error_and_goes_on
    ARGS --keys "Thermostat.target=99 Enter 1+1 Enter"
    PROPERTIES PASS_REGULAR_EXPRESSION
    "a target is from 5 to 30 degrees \\(Thermostat::OutOfRange\\).*=> 2\n$")
# An entry Ruby says is unfinished goes on to the next line.
badger_example_test(ruby_console continues_an_unfinished_entry
    ARGS --keys "def Space warmer(by) Enter Thermostat.target+by Enter end Enter warmer(2) Enter"
    PROPERTIES PASS_REGULAR_EXPRESSION "\n\\.\\. end\n=> :warmer\n>> warmer\\(2\\)\n=> 22.0\n$")
# exit gives the program its status.
badger_example_test(ruby_console exits_with_a_status
    ARGS --keys "exit(3) Enter"
    PROPERTIES WILL_FAIL TRUE)
badger_example_test(ruby_console answers_help
    ARGS --help
    PROPERTIES PASS_REGULAR_EXPRESSION "developer console")
