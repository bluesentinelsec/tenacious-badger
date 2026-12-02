# Checks that a program built on badger/cli.h, and every command it lists in
# its own help, answers each spelling of help (issue #549): --help, -h,
# --HELP and -H. Each must write the command's help to standard output alone,
# exit 0, and do nothing else: it runs in an empty directory, which must stay
# empty, with standard input empty, so that a command that asked a question
# or wrote a file would be caught. The commands are read from the program's
# help, so a command registered later is checked without editing this file.
#
#   TB_PROGRAM    The program.
#   TB_NAME       Its name, as its usage line gives it: "badger".
#   TB_WORK       A directory this script may empty and use.
#   TB_HELP_COMMAND  ON when the program has a `help COMMAND` that must write
#                 what `COMMAND --help` writes, as badger/command.h's does.

set(spellings "--help" "-h" "--HELP" "-H")
file(REMOVE_RECURSE "${TB_WORK}")
file(MAKE_DIRECTORY "${TB_WORK}")
file(WRITE "${TB_WORK}/empty-input" "")

# Runs the program with the arguments given, in a fresh empty directory, and
# sets `status`, `output` and `diagnostic`; fails if the directory is not
# empty afterwards.
function(run_in_empty_directory label)
    set(directory "${TB_WORK}/${label}")
    file(REMOVE_RECURSE "${directory}")
    file(MAKE_DIRECTORY "${directory}")
    execute_process(COMMAND "${TB_PROGRAM}" ${ARGN}
        WORKING_DIRECTORY "${directory}"
        INPUT_FILE "${TB_WORK}/empty-input"
        RESULT_VARIABLE result OUTPUT_VARIABLE out ERROR_VARIABLE err TIMEOUT 60)
    file(GLOB left "${directory}/*" "${directory}/.*")
    if(left)
        message(FATAL_ERROR "'${TB_NAME} ${ARGN}' left files behind: ${left}\n--- stdout:\n${out}")
    endif()
    set(status "${result}" PARENT_SCOPE)
    set(output "${out}" PARENT_SCOPE)
    set(diagnostic "${err}" PARENT_SCOPE)
endfunction()

# Checks that a help's Examples, when it has them, kept their lines: each
# one its own, beginning with two spaces and naming the program once.
function(check_examples command output)
    string(FIND "${output}" "Examples:" at)
    if(at EQUAL -1)
        return()
    endif()
    string(SUBSTRING "${output}" ${at} -1 rest)
    string(REPLACE "\r" "" rest "${rest}")
    string(REGEX MATCH "Examples:\n\n([^\n]+\n)+" block "${rest}")
    string(REGEX REPLACE "^Examples:\n\n" "" block "${block}")
    string(REGEX REPLACE "\n$" "" block "${block}")
    string(REPLACE "\n" ";" lines "${block}")
    if(NOT lines)
        message(FATAL_ERROR "'${TB_NAME} ${command} --help' has Examples but none follow:\n${output}")
    endif()
    foreach(line IN LISTS lines)
        string(REGEX MATCHALL "${TB_NAME} " named "${line}")
        list(LENGTH named times)
        if(NOT line MATCHES "^  " OR NOT times EQUAL 1)
            message(FATAL_ERROR "'${TB_NAME} ${command} --help' ran its examples together: "
                "'${line}'\n--- stdout:\n${output}")
        endif()
    endforeach()
endfunction()

# Checks every spelling for one command line ("" for the program itself).
function(check_command command)
    if(command STREQUAL "")
        set(prefix "${TB_NAME}")
        set(words)
        set(label "program")
    else()
        set(prefix "${TB_NAME} ${command}")
        set(words "${command}")
        set(label "${command}")
    endif()
    set(reference "")
    set(index 0)
    foreach(spelling IN LISTS spellings)
        run_in_empty_directory("${label}-${index}" ${words} ${spelling})
        set(report "'${prefix} ${spelling}': status '${status}'\n--- stdout:\n${output}\n--- stderr:\n${diagnostic}")
        if(NOT status STREQUAL "0")
            message(FATAL_ERROR "Help must exit 0: ${report}")
        endif()
        if(NOT output MATCHES "^usage: ${prefix}[ \r\n]")
            message(FATAL_ERROR "Help must begin with the command's usage: ${report}")
        endif()
        if(NOT diagnostic STREQUAL "")
            message(FATAL_ERROR "Help must write nothing to standard error: ${report}")
        endif()
        if(index EQUAL 0)
            set(reference "${output}")
        elseif(NOT output STREQUAL reference)
            message(FATAL_ERROR "'${prefix} ${spelling}' differs from '${prefix} --help': ${report}")
        endif()
        math(EXPR index "${index} + 1")
    endforeach()
    check_examples("${command}" "${reference}")
    if(TB_HELP_COMMAND AND NOT command STREQUAL "")
        run_in_empty_directory("${label}-by-help" help ${command})
        if(NOT status STREQUAL "0" OR NOT output STREQUAL reference)
            message(FATAL_ERROR "'${TB_NAME} help ${command}' must write what "
                "'${prefix} --help' writes: status '${status}'\n--- stdout:\n${output}\n"
                "--- expected:\n${reference}")
        endif()
    endif()
    set(reference "${reference}" PARENT_SCOPE)
endfunction()

check_command("")

# The commands: the rows of the help's "commands:" section.
string(REPLACE "\r" "" help "${reference}")
string(REGEX MATCH "\ncommands:\n([^\n]+\n)+" section "${help}")
string(REGEX MATCHALL "\n  [a-z][a-z0-9-]*" rows "${section}")
set(commands)
foreach(row IN LISTS rows)
    string(STRIP "${row}" name)
    list(APPEND commands "${name}")
endforeach()
if(NOT commands AND TB_HELP_COMMAND)
    message(FATAL_ERROR "'${TB_NAME} --help' lists no commands:\n${help}")
endif()
foreach(command IN LISTS commands)
    check_command("${command}")
endforeach()
list(LENGTH commands count)
message(STATUS "${TB_NAME}: help checked in ${count} commands: ${commands}")
file(REMOVE_RECURSE "${TB_WORK}")
