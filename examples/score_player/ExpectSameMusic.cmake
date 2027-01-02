# A score rendered, written again as MusicXML, and rendered from what was
# written: both are the same sound, byte for byte.
#     cmake -DPROGRAM=... -DSCORE=... -DWORK=... -P ExpectSameMusic.cmake
file(MAKE_DIRECTORY "${WORK}")
foreach(copy IN ITEMS copy.musicxml copy.mxl)
    execute_process(COMMAND "${PROGRAM}" "${SCORE}" --wav "${WORK}/first.wav"
        --write "${WORK}/${copy}" COMMAND_ERROR_IS_FATAL ANY)
    execute_process(COMMAND "${PROGRAM}" "${WORK}/${copy}" --wav "${WORK}/second.wav"
        COMMAND_ERROR_IS_FATAL ANY)
    execute_process(COMMAND "${CMAKE_COMMAND}" -E compare_files
        "${WORK}/first.wav" "${WORK}/second.wav" RESULT_VARIABLE different)
    if(different)
        message(FATAL_ERROR "${copy} is not the music that it was written from")
    endif()
endforeach()
