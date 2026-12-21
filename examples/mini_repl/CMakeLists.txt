cmake_minimum_required(VERSION 3.25)
project(mini_repl LANGUAGES C)
include("${CMAKE_CURRENT_LIST_DIR}/../cmake/BadgerExample.cmake")

badger_example(mini_repl SOURCES main.c WITHOUT ruby windowing rhi renderer gui)

# Each test presses keys with no terminal: a word is a keystroke when it
# names one (C-r, Tab, Space, Enter), and text to type when it does not.

# An entry is taken by Enter and run; its output follows it.
badger_example_test(mini_repl sets_and_gets_a_value
    ARGS --keys "set Space greeting Space hello, Space world Enter get Space greeting Enter"
    PROPERTIES PASS_REGULAR_EXPRESSION
    "^> set greeting hello, world\n> get greeting\nhello, world\n$")
# Tab completes a command at the start, then a name after it.
badger_example_test(mini_repl completes_commands_then_names
    ARGS --keys "set Space apple Space 1 Enter s Tab Space ap Tab Space 2 Enter g Tab Space a Tab Enter"
    PROPERTIES PASS_REGULAR_EXPRESSION
    "> set apple 2\n> get apple\n2\n$")
# A second Tab lists the candidates the first could not choose between.
badger_example_test(mini_repl lists_what_tab_cannot_choose
    ARGS --keys "set Space bat Space 1 Enter set Space bee Space 2 Enter get Space b Tab Tab"
    PROPERTIES PASS_REGULAR_EXPRESSION "\nbat  bee  \n$")
# Ctrl+R finds an earlier entry; Enter takes it again.
badger_example_test(mini_repl searches_the_history
    ARGS --keys "set Space x Space 42 Enter get Space x Enter names Enter C-r get Enter"
    PROPERTIES PASS_REGULAR_EXPRESSION "> names\nx\n> get x\n42\n$")
# Up recalls; editing keys change it before it is taken.
badger_example_test(mini_repl edits_a_recalled_entry
    ARGS --keys "set Space n Space 1 Enter Up C-a M-f M-f C-k Space 7 Enter get Space n Enter"
    PROPERTIES PASS_REGULAR_EXPRESSION "> set n 7\n> get n\n7\n$")
# A backslash at the end goes on to the next line, and the entry is one.
badger_example_test(mini_repl continues_an_entry
    ARGS --keys "set Space long Space \\ Enter value Enter get Space long Enter"
    PROPERTIES PASS_REGULAR_EXPRESSION "> set long \\\\\nvalue\n> get long\nvalue\n$")
# The keys are listed from the keymap, each with its action and description.
badger_example_test(mini_repl lists_its_keys
    ARGS --keys "keys Enter"
    PROPERTIES PASS_REGULAR_EXPRESSION
    "C-r +reverse-search-history +Search the history")
# Ctrl+D on an empty entry ends the input; nothing after it runs.
badger_example_test(mini_repl ends_on_control_d
    ARGS --keys "help Enter C-d names Enter"
    PROPERTIES PASS_REGULAR_EXPRESSION "^> help\nset NAME VALUE, get NAME, names, keys, quit\n$")
badger_example_test(mini_repl answers_help
    ARGS --help
    PROPERTIES PASS_REGULAR_EXPRESSION "A REPL of named values")
