set(TB_BUILD_AS_CPP OFF)
# The examples: programs that consume the library as an outside project
# does (docs/examples.md). Every directory here that has a CMakeLists.txt is
# one, and is found without being listed. Each also builds alone against an
# installed SDK: tools/build_examples.py does that for all of them.
file(GLOB tb_example_lists CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/*/CMakeLists.txt")
list(SORT tb_example_lists)
foreach(tb_example_list IN LISTS tb_example_lists)
    cmake_path(GET tb_example_list PARENT_PATH tb_example_directory)
    cmake_path(GET tb_example_directory FILENAME tb_example_name)
    add_subdirectory("${tb_example_name}")
endforeach()

# The tour runs every program of sound, one after the other, for a person; here it runs them unseen
# and unheard.
find_package(Python3 COMPONENTS Interpreter)
if(Python3_Interpreter_FOUND AND TARGET piano)
    add_test(NAME examples.sound_tour.runs_every_program
        COMMAND Python3::Interpreter "${PROJECT_SOURCE_DIR}/tools/sound_tour.py" --check
            --bin "$<TARGET_FILE_DIR:piano>" --files "${CMAKE_CURRENT_BINARY_DIR}/sound-tour")
endif()
