# Whether the C files badger-shaderc writes of a manifest's shaders are the
# ones in a directory of the source tree:
#   cmake -DSHADERC=<badger-shaderc> -DROOT=<directory> -DMANIFEST=<file>
#         -DSOURCES=<directory> -DWORK=<directory> [-DUPDATE=ON] -P check_sources.cmake
# With UPDATE, they are made so.
file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${WORK}")
execute_process(COMMAND "${SHADERC}" --no-cache --quiet --root "${ROOT}" --backend software
    --output "${WORK}" --sources "${WORK}/sources" "${MANIFEST}"
    COMMAND_ERROR_IS_FATAL ANY)
file(GLOB written RELATIVE "${WORK}/sources" "${WORK}/sources/*")
file(GLOB kept RELATIVE "${SOURCES}" "${SOURCES}/*")
set(stale "")
foreach(name IN LISTS written kept)
    if(EXISTS "${WORK}/sources/${name}" AND EXISTS "${SOURCES}/${name}")
        execute_process(COMMAND "${CMAKE_COMMAND}" -E compare_files --ignore-eol
            "${WORK}/sources/${name}" "${SOURCES}/${name}" RESULT_VARIABLE different)
        if(NOT different)
            continue()
        endif()
    endif()
    list(APPEND stale "${name}")
endforeach()
list(REMOVE_DUPLICATES stale)
if(stale AND UPDATE)
    foreach(name IN LISTS stale)
        file(REMOVE "${SOURCES}/${name}")
        if(EXISTS "${WORK}/sources/${name}")
            file(COPY "${WORK}/sources/${name}" DESTINATION "${SOURCES}")
        endif()
    endforeach()
    message(STATUS "Written again: ${stale}")
elseif(stale)
    message(FATAL_ERROR "The C written of the shaders of ${MANIFEST} is out of date: ${stale}. "
        "Build the target badger_soft_shaders, and commit what it writes in ${SOURCES}.")
endif()
