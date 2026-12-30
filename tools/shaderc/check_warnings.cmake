# Whether badger-shaderc fails on a shader with a warning where --warnings-as-errors asks
# it to, and says the warning each time, though the shader cache holds no warnings.
#
#   cmake -DSHADERC=<badger-shaderc> -DROOT=<directory> -DWORK=<directory> -P check_warnings.cmake
cmake_minimum_required(VERSION 3.25)

file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${WORK}")

function(compile expected)
    execute_process(COMMAND "${SHADERC}" --quiet --root "${ROOT}" --cache "${WORK}/cache"
        --output "${WORK}/out" --backend opengl ${ARGN} "${ROOT}/Warns.manifest"
        RESULT_VARIABLE result OUTPUT_VARIABLE said ERROR_VARIABLE said)
    if(NOT result EQUAL expected)
        message(FATAL_ERROR "badger-shaderc ${ARGN} gave ${result}, not ${expected}:\n${said}")
    endif()
    if(NOT said MATCHES "warning: .*of a shader that compiles")
        message(FATAL_ERROR "badger-shaderc ${ARGN} did not say the warning:\n${said}")
    endif()
endfunction()

compile(0)
compile(0)
compile(1 --warnings-as-errors)
compile(1 --warnings-as-errors)
