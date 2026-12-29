# badger-pack: packs files into a package and writes what a program is built
# with to carry it (cmake/BadgerFiles.cmake). It runs while a program is
# built, so the SDK carries it, and it is never shipped with a program.
add_executable(badger-pack pack.c)
add_dependencies(badger-pack tb_version)
target_link_libraries(badger-pack PRIVATE TenaciousBadger::badger_static)
tb_configure_target(badger-pack)
tb_analyze_target(badger-pack)

if(TB_BUILD_TESTS)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    add_test(NAME pack_tool.packs_what_a_program_carries
        COMMAND Python3::Interpreter "${PROJECT_SOURCE_DIR}/tests/tools/pack_test.py"
            "$<TARGET_FILE:badger-pack>")
endif()
