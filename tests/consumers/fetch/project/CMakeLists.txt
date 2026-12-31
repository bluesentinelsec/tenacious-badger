badger_project()
# The one kind that carries an icon and shaders. This one opens no window.
add_test(NAME shared.fetch_content_project COMMAND program)
set_tests_properties(shared.fetch_content_project PROPERTIES
    PASS_REGULAR_EXPRESSION "Hello, Fetched Project 1.2.3!")
