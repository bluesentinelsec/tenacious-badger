cmake_minimum_required(VERSION 3.25)
project(window LANGUAGES C)
include("${CMAKE_CURRENT_LIST_DIR}/../cmake/BadgerExample.cmake")

# A graphical program from primitives alone: its own window, renderer, GUI
# and loop, with no application runner. SHADERS gives it the engine's shader
# libraries, in Shaders/ beside it.
badger_example(window SOURCES main.c counter.c SHADERS)
# What it does, with no window: the counter in a GUI, clicked by fed events.
badger_example(window_counter_test SOURCES counter_test.c counter.c)

# 77 is "this cannot run here": no window system, as on a machine without a
# display, or a library built with no fonts.
badger_example_test(window draws_three_frames ARGS --frames 3 --renderer null
    PROPERTIES SKIP_RETURN_CODE 77)
badger_example_test(window refuses_a_renderer_it_does_not_know ARGS --renderer vector
    PROPERTIES PASS_REGULAR_EXPRESSION "there is no renderer named vector")
badger_example_test(window_counter_test counts PROPERTIES SKIP_RETURN_CODE 77)

# The build gave the program the shader libraries the renderer loads: each
# is found beside it, and is whole.
badger_shader_backends(window_shader_backends)
foreach(backend IN LISTS window_shader_backends)
    badger_example_test(window has_its_${backend}_shader_library ARGS --shader-library ${backend}
        PROPERTIES PASS_REGULAR_EXPRESSION "Shaders/${backend}.tbsl holds [1-9][0-9]* shaders")
endforeach()
