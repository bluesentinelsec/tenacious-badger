# Run two programs that write the same three files, and compare what they wrote.
#
#     cmake -D ONE=<program> -D OTHER=<program> -D DIRECTORY=<directory> -P same_sound.cmake
foreach(which IN ITEMS ONE OTHER)
    execute_process(COMMAND "${${which}}" "${DIRECTORY}/${which}" RESULT_VARIABLE failed)
    if(failed)
        message(FATAL_ERROR "${${which}} failed: ${failed}")
    endif()
endforeach()
foreach(way RANGE 1 3)
    file(SHA256 "${DIRECTORY}/ONE-${way}.wav" one)
    file(SHA256 "${DIRECTORY}/OTHER-${way}.wav" other)
    if(NOT one STREQUAL other)
        message(FATAL_ERROR "ONE-${way}.wav and OTHER-${way}.wav in ${DIRECTORY} differ")
    endif()
endforeach()
message(STATUS "The two programs wrote the same three files.")
