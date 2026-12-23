cmake_minimum_required(VERSION 3.25)
project(ruby_desktop LANGUAGES C)
include("${CMAKE_CURRENT_LIST_DIR}/../cmake/BadgerExample.cmake")

# A desktop application whose window is a Ruby REPL, on the application
# runner. SHADERS gives it the engine's shader libraries, in Shaders/ beside
# it, where the runner looks.
badger_example(ruby_desktop SOURCES main.c SHADERS)

# 77 is "this cannot run here": no window system, as on a machine without a
# display, or a library built with no fonts.
badger_example_test(ruby_desktop draws_three_frames ARGS --renderer=null --frames=3
    PROPERTIES SKIP_RETURN_CODE 77)
