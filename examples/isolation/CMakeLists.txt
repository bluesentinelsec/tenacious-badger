cmake_minimum_required(VERSION 3.25)
project(isolation LANGUAGES C)
include("${CMAKE_CURRENT_LIST_DIR}/../cmake/BadgerExample.cmake")

# One small program for each primitive the library says stands alone
# (docs/library-benchmarks.md, benchmark B). Each includes only the headers
# of what it uses, and its test passes with nothing else set up. WITHOUT
# says what each, linked statically, must hold none of: a program carries
# what it calls.
badger_example(isolation_window SOURCES window.c
    WITHOUT ruby rhi renderer gui)
badger_example(isolation_file SOURCES file.c DATA file_data
    WITHOUT ruby windowing rhi renderer gui)
badger_example(isolation_thread SOURCES thread.c
    WITHOUT ruby windowing rhi renderer gui)
badger_example(isolation_image SOURCES image.c
    WITHOUT ruby windowing rhi renderer gui)
# A device on the null backend still holds its platform's other backends,
# and the window their swap chains name (#677).
badger_example(isolation_gpu_buffer SOURCES gpu_buffer.c
    WITHOUT ruby renderer gui)
badger_example(isolation_data SOURCES data.c
    WITHOUT ruby windowing rhi renderer gui)
# Sound is made with nothing to hear it: no device, no mixer, no MIDI port.
badger_example(isolation_instrument SOURCES instrument.c
    WITHOUT ruby windowing rhi renderer gui sound_output input shader fonts scene loop)
# The game loop names the window it may be given and the gamepads it may
# open, so a simulation with no window still holds windowing (#675).
badger_example(isolation_simulation SOURCES simulation.c
    WITHOUT ruby rhi renderer gui)
# A console program on the application runner. Its profile names what runs
# its front, a program with none, so the program holds no window, no
# renderer, no GUI, no sound and no game loop: only what it calls.
badger_example(isolation_console_app SOURCES console_app.c
    WITHOUT ruby windowing rhi renderer gui audio input shader fonts scene loop)

# 77 is "this cannot run here": no window system, as on a machine without a
# display.
badger_example_test(isolation_window opens_with_no_ruby_vm PROPERTIES SKIP_RETURN_CODE 77)
badger_example_test(isolation_file reads_with_no_runner)
badger_example_test(isolation_thread starts_with_no_renderer)
badger_example_test(isolation_image decodes_with_no_gpu_device)
badger_example_test(isolation_gpu_buffer is_made_with_no_scene)
badger_example_test(isolation_data is_used_with_no_project)
badger_example_test(isolation_instrument plays_with_no_device)
badger_example_test(isolation_simulation runs_with_no_window)
badger_example_test(isolation_console_app runs_main_with_its_arguments ARGS one two
    PROPERTIES PASS_REGULAR_EXPRESSION "a console program with 2 arguments: one two")
