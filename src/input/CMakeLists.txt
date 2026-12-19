# Input: actions, mapping contexts, modifiers and triggers after Unreal's
# Enhanced Input, evaluated once a tick, and read from and written to JSON.
#
# The engine's ui actions and context, ui.json, travel in the library: the
# file is written as a C source when CMake configures, and again whenever it
# changes, which makes CMake configure again.
set(INPUT "${CMAKE_CURRENT_SOURCE_DIR}/ui.json")
set(OUTPUT "${PROJECT_BINARY_DIR}/generated/input/input_ui_text.c")
set(NAME tb_input_ui_text)
file(MAKE_DIRECTORY "${PROJECT_BINARY_DIR}/generated/input")
include("${PROJECT_SOURCE_DIR}/cmake/EmbedText.cmake")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${INPUT}"
    "${PROJECT_SOURCE_DIR}/cmake/EmbedText.cmake")
set(TB_INPUT_SOURCES
    "${OUTPUT}"
    "${CMAKE_CURRENT_SOURCE_DIR}/input.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/input_bindings.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/input_file.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/input_keys.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/input_prompts.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/input_quick.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/input_recording.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/input_rules.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/input_ui.c"
    CACHE INTERNAL "Input sources")
unset(INPUT)
unset(OUTPUT)
unset(NAME)
target_sources(badger PRIVATE ${TB_INPUT_SOURCES})
target_sources(badger_static PRIVATE ${TB_INPUT_SOURCES})
