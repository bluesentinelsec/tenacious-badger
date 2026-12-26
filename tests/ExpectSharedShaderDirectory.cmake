# Programs built into one directory are given their shader libraries by
# copies that a parallel build runs at the same time. Each copy must succeed,
# and the libraries must be whole after them.
#
# Copies are started together into a directory that does not exist yet,
# again and again, since what is checked depends on when each one runs.
#
#   cmake -DTB_MODULE=<BadgerShaders.cmake> -DTB_DIRECTORY=<directory> -P ExpectSharedShaderDirectory.cmake

cmake_minimum_required(VERSION 3.25)

set(rounds 12)
set(copies_at_once 8)
set(from "${TB_DIRECTORY}/from")
set(to "${TB_DIRECTORY}/program/Shaders")

file(REMOVE_RECURSE "${TB_DIRECTORY}")
string(REPEAT "a shader library\n" 100000 content)
set(libraries first.tbsl second.tbsl third.tbsl)
foreach(library IN LISTS libraries)
    file(WRITE "${from}/${library}" "${library}\n${content}")
endforeach()

# execute_process() runs all of its commands at the same time.
set(copies "")
foreach(copy RANGE 1 ${copies_at_once})
    list(APPEND copies COMMAND "${CMAKE_COMMAND}"
        "-DBADGER_SHADERS_FROM=${from}" "-DBADGER_SHADERS_TO=${to}"
        "-DBADGER_SHADERS_LOCK=${TB_DIRECTORY}/shaders.lock" -P "${TB_MODULE}")
endforeach()

foreach(round RANGE 1 ${rounds})
    file(REMOVE_RECURSE "${TB_DIRECTORY}/program")
    execute_process(${copies} RESULTS_VARIABLE results ERROR_VARIABLE errors)
    foreach(result IN LISTS results)
        if(NOT result STREQUAL "0")
            message(FATAL_ERROR "round ${round}: a copy ended with ${result}:\n${errors}")
        endif()
    endforeach()
    foreach(library IN LISTS libraries)
        file(SHA256 "${from}/${library}" expected)
        file(SHA256 "${to}/${library}" copied)
        if(NOT copied STREQUAL expected)
            message(FATAL_ERROR "round ${round}: ${library} is not what was copied")
        endif()
    endforeach()
    file(GLOB written RELATIVE "${to}" "${to}/*")
    if(NOT written STREQUAL libraries)
        message(FATAL_ERROR "round ${round}: the program's directory holds ${written}")
    endif()
endforeach()
file(REMOVE_RECURSE "${TB_DIRECTORY}")
