# badger-icon: writes a program's icon, as its system takes one, from a picture
# (badger/icon.h). badger_project() runs it while a project is built, so the SDK
# carries it, and it is never shipped with a program.
add_executable(badger-icon icon.c)
add_dependencies(badger-icon tb_version)
target_link_libraries(badger-icon PRIVATE TenaciousBadger::badger_static)
tb_configure_target(badger-icon)
tb_analyze_target(badger-icon)

if(TB_BUILD_TESTS)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    add_test(NAME icon_tool.writes_an_icon_from_a_picture
        COMMAND Python3::Interpreter "${PROJECT_SOURCE_DIR}/tests/tools/icon_test.py"
            "$<TARGET_FILE:badger-icon>" "${PROJECT_SOURCE_DIR}/resources/icons/badger.png")
endif()
