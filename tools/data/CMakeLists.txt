# badger-data: checks project and scene files, writes them in full, and
# writes their schemas. A developer tool: built with the engine, never
# shipped with a game. Linked as the tests are, coverage included.
add_executable(badger-data data_tool.c)
target_link_libraries(badger-data PRIVATE TenaciousBadger::badger_static)
tb_configure_target(badger-data)
tb_analyze_target(badger-data)

if(TB_BUILD_TESTS)
    set(data_tool_examples "${PROJECT_SOURCE_DIR}/tests/data/model")
    add_test(NAME data_tool.checks_a_scene
        COMMAND badger-data check "${data_tool_examples}/title.scene.json")
    add_test(NAME data_tool.a_scene_in_the_tree_is_in_its_full_form
        COMMAND badger-data format --check "${data_tool_examples}/title.scene.json")
    add_test(NAME data_tool.reports_every_error_of_a_scene
        COMMAND badger-data check "${data_tool_examples}/errors.scene.json")
    set_tests_properties(data_tool.reports_every_error_of_a_scene PROPERTIES
        WILL_FAIL TRUE)
    add_test(NAME data_tool.says_where_each_error_is
        COMMAND badger-data check "${data_tool_examples}/errors.scene.json")
    set_tests_properties(data_tool.says_where_each_error_is PROPERTIES
        PASS_REGULAR_EXPRESSION "errors[.]scene[.]json:10:27: error: [^ ]*light[.]type: not one of the choices")
    add_test(NAME data_tool.burrow_is_ready_to_export
        COMMAND badger-data project --stage export "${PROJECT_SOURCE_DIR}/resources/burrow")
    set_tests_properties(data_tool.burrow_is_ready_to_export PROPERTIES
        PASS_REGULAR_EXPRESSION "is ready to export")
    add_test(NAME data_tool.burrows_files_are_in_their_full_form
        COMMAND badger-data format --check "${PROJECT_SOURCE_DIR}/resources/burrow/project.json"
            "${PROJECT_SOURCE_DIR}/resources/burrow/Content/Scenes/room.scene.json")
    add_test(NAME data_tool.a_relative_project_directory_is_refused
        COMMAND badger-data project resources/burrow)
    set_tests_properties(data_tool.a_relative_project_directory_is_refused PROPERTIES
        WILL_FAIL TRUE)
    add_test(NAME data_tool.writes_the_schemas
        COMMAND badger-data schema --output "${CMAKE_CURRENT_BINARY_DIR}/schemas")
    set_tests_properties(data_tool.writes_the_schemas PROPERTIES
        PASS_REGULAR_EXPRESSION "badger-scene.schema.json")
endif()
