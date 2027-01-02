cmake_minimum_required(VERSION 3.25)
project(synth_three_ways LANGUAGES C)
include("${CMAKE_CURRENT_LIST_DIR}/../cmake/BadgerExample.cmake")

# One small synthesizer, written three times: what the library takes away,
# what that costs, and how much of it is left when two of its parts are
# replaced.
set(ways with_primitives.c with_a_band.c with_own_parts.c)
badger_example(synth_three_ways SOURCES main.c tune.c ${ways}
    WITHOUT ruby windowing rhi renderer gui)
badger_example(synth_three_ways_test SOURCES three_ways_test.c tune.c ${ways}
    WITHOUT ruby windowing rhi renderer gui)

list(TRANSFORM ways PREPEND "${CMAKE_CURRENT_SOURCE_DIR}/")
badger_example_test(synth_three_ways writes_three_files
    ARGS "${CMAKE_CURRENT_BINARY_DIR}/three"
    PROPERTIES RESOURCE_LOCK synth_three_ways_files PASS_REGULAR_EXPRESSION "own parts +[0-9]")
# It reads the three sources too, to count what each took to write.
badger_example_test(synth_three_ways_test are_alike ARGS ${ways})

# The static library and the shared one are the same library: what one renders, the other does, to
# the last sample.
if(TARGET synth_three_ways AND TARGET synth_three_ways_shared)
    add_test(NAME examples.synth_three_ways.sounds_the_same_from_either_library
        COMMAND "${CMAKE_COMMAND}" -D "ONE=$<TARGET_FILE:synth_three_ways>"
            -D "OTHER=$<TARGET_FILE:synth_three_ways_shared>"
            -D "DIRECTORY=${CMAKE_CURRENT_BINARY_DIR}"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/same_sound.cmake")
endif()
