cmake_minimum_required(VERSION 3.25)
project(minimal_desktop LANGUAGES C)
include("${CMAKE_CURRENT_LIST_DIR}/../cmake/BadgerExample.cmake")

# The smallest desktop application, on the application runner: a window, a
# label and a button. SHADERS gives it the engine's shader libraries, in
# Shaders/ beside it, where the runner looks.
badger_example(minimal_desktop SOURCES main.c SHADERS WITHOUT ruby)

# 77 is "this cannot run here": no window system, as on a machine without a
# display, or a library built with no fonts. The runner takes the renderer
# and the number of frames from the command line, as it takes any setting.
badger_example_test(minimal_desktop draws_three_frames ARGS --renderer=null --frames=3
    PROPERTIES SKIP_RETURN_CODE 77)
# A value a setting refuses is an error that names the argument, and the
# program fails without opening anything.
badger_example_test(minimal_desktop refuses_a_renderer_it_does_not_know ARGS --renderer=vector
    PROPERTIES PASS_REGULAR_EXPRESSION "minimal_desktop: error: --renderer=vector: ")
