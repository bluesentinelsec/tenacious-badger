# A demo as a program of its own: one executable, linked with the static
# runtime, that carries the host's screens, the demo's files and the shader
# libraries (decision 0055, docs/releasing.md). badger_demo_add(... PROGRAM)
# asks for one. tools/package_program.py makes its release.
#
# The target is badger_demo_<name>, and the executable bin/<name>.
function(tb_demo_program DEMO_NAME)
    foreach(field TITLE DESCRIPTION RESOURCES SOURCES LIBRARIES)
        get_property(DEMO_${field} GLOBAL PROPERTY TB_DEMO_${DEMO_NAME}_${field})
    endforeach()
    set(target badger_demo_${DEMO_NAME})
    set(title "${DEMO_TITLE}")
    tb_demo_c_string("${DEMO_TITLE}" DEMO_TITLE)
    tb_demo_c_string("${DEMO_DESCRIPTION}" DEMO_DESCRIPTION)
    configure_file("${CMAKE_CURRENT_FUNCTION_LIST_DIR}/program.c.in"
        "${CMAKE_CURRENT_BINARY_DIR}/${target}.c" @ONLY)
    add_executable(${target} "${CMAKE_CURRENT_BINARY_DIR}/${target}.c" ${DEMO_SOURCES})
    target_link_libraries(${target} PRIVATE TenaciousBadger::badger_static ${DEMO_LIBRARIES})
    target_compile_definitions(${target} PRIVATE
        "DEMO_DEVELOPER=$<IF:$<CONFIG:Release,MinSizeRel>,0,1>")
    set_target_properties(${target} PROPERTIES OUTPUT_NAME ${DEMO_NAME}
        # A game opens no console window of its own.
        WIN32_EXECUTABLE TRUE)
    if(MSVC)
        # Its entry is main(), as every other platform's is.
        target_link_options(${target} PRIVATE "/ENTRY:mainCRTStartup")
    elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        # Static but for the C library: no libgcc_s to find on another machine.
        target_link_options(${target} PRIVATE -static-libgcc)
    elseif(APPLE)
        # Leave out what nothing calls: the linker takes whole object files.
        target_link_options(${target} PRIVATE -Wl,-dead_strip)
    endif()

    set(files "=${TB_HOST_CONTENT}")
    if(DEMO_RESOURCES)
        list(APPEND files "=${DEMO_RESOURCES}")
    endif()
    badger_shader_backends(backends)
    set(shaders "")
    if(backends)
        set(shaders SHADERS)
    endif()
    badger_target_files(${target} NAME demo_files_${DEMO_NAME} ${shaders} FILES ${files})

    # What the native metadata of its release says (tools/package_program.py).
    set(TB_RESOURCE_PRODUCT "${title}")
    set(TB_RESOURCE_DESCRIPTION "${title}")
    set(TB_RESOURCE_FILENAME "${DEMO_NAME}.exe")
    set(TB_RESOURCE_TYPE VFT_APP)
    set(TB_PROGRAM_NAME "${DEMO_NAME}")
    set(TB_PROGRAM_TITLE "${title}")
    set(TB_PROGRAM_ID "${TB_APP_ID}.${DEMO_NAME}")
    get_property(TB_PROGRAM_SUMMARY GLOBAL PROPERTY TB_DEMO_${DEMO_NAME}_DESCRIPTION)
    set(generated "${PROJECT_BINARY_DIR}/generated/programs/${DEMO_NAME}")
    if(WIN32)
        configure_file("${PROJECT_SOURCE_DIR}/resources/windows/version.rc.in"
            "${generated}/version.rc" @ONLY)
        target_sources(${target} PRIVATE "${generated}/version.rc")
    elseif(APPLE)
        configure_file("${PROJECT_SOURCE_DIR}/resources/program/Info.plist.in"
            "${generated}/Info.plist" @ONLY)
    elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        foreach(extension IN ITEMS desktop metainfo.xml)
            configure_file("${PROJECT_SOURCE_DIR}/resources/program/program.${extension}.in"
                "${generated}/${TB_PROGRAM_ID}.${extension}" @ONLY)
        endforeach()
    endif()
    configure_file("${PROJECT_SOURCE_DIR}/resources/program/program.json.in"
        "${generated}/program.json" @ONLY)
    tb_configure_target(${target})
    tb_analyze_target(${target})
    tb_strip_release(${target})
endfunction()
