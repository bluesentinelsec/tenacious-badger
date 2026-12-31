function(tb_configure_target target)
    tb_sign_windows_target(${target})
    tb_prefer_discrete_gpu(${target})
    tb_cover_target(${target})
    tb_configure_compiler(${target})
endfunction()

# A program that the build runs, such as badger-fontpack, is signed and
# warned about as every other target is, but its lines are not counted as
# covered: what it runs while building is not what the tests ran.
function(tb_configure_build_tool target)
    tb_sign_windows_target(${target})
    tb_configure_compiler(${target})
endfunction()

# With TB_BUILD_AS_CPP, the same sources are C++20 to CMake, and so to the compiler, in
# every target configured here.
function(tb_configure_as_cpp target)
    # GNU's dialect, as a system's own headers want it.
    set_target_properties(${target} PROPERTIES
        CXX_STANDARD 20 CXX_STANDARD_REQUIRED YES CXX_EXTENSIONS YES)
    target_compile_definitions(${target} PRIVATE TB_BUILDING_AS_CPP)
    if(MSVC)
        target_compile_options(${target} PRIVATE
            "$<$<COMPILE_LANGUAGE:CXX>:/permissive-;/Zc:__cplusplus;/W3;/utf-8;/fp:precise>"
            "$<$<AND:$<BOOL:${TB_WARNINGS_AS_ERRORS}>,$<COMPILE_LANGUAGE:CXX>>:/WX>"
            "$<$<AND:$<COMPILE_LANGUAGE:CXX>,$<CONFIG:Debug>>:/Od;/Zi>")
    else()
        target_compile_options(${target} PRIVATE
            "$<$<COMPILE_LANGUAGE:CXX>:-Wall;-ffp-contract=off>"
            "$<$<AND:$<BOOL:${TB_WARNINGS_AS_ERRORS}>,$<COMPILE_LANGUAGE:CXX>>:-Werror>"
            "$<$<CONFIG:Debug>:-O0>" "$<$<CONFIG:Debug>:-g>"
            "$<$<CONFIG:Release>:-O3>")
    endif()
    # Once the project is read, when the target has all of its sources.
    cmake_language(EVAL CODE "cmake_language(DEFER DIRECTORY [[${TenaciousBadger_SOURCE_DIR}]]
        CALL tb_mark_sources_as_cpp [[${target}]])")
endfunction()

function(tb_mark_sources_as_cpp target)
    get_target_property(sources ${target} SOURCES)
    get_target_property(directory ${target} SOURCE_DIR)
    foreach(source IN LISTS sources)
        if(source MATCHES "\\.c$" AND NOT source MATCHES "\\$<")
            get_filename_component(source "${source}" ABSOLUTE BASE_DIR "${directory}")
            set_source_files_properties("${source}" TARGET_DIRECTORY ${target}
                PROPERTIES LANGUAGE CXX)
        endif()
    endforeach()
endfunction()

function(tb_configure_compiler target)
    if(TB_BUILD_AS_CPP)
        tb_configure_as_cpp(${target})
        return()
    endif()
    set_target_properties(${target} PROPERTIES
        C_STANDARD 17 C_STANDARD_REQUIRED YES C_EXTENSIONS NO)
    if(MSVC)
        target_compile_options(${target} PRIVATE
            "$<$<COMPILE_LANGUAGE:C>:/W4;/sdl;/utf-8>"
            "$<$<AND:$<BOOL:${TB_WARNINGS_AS_ERRORS}>,$<COMPILE_LANGUAGE:C>>:/WX>"
            # Floats are rounded as written; /fp:precise fuses no multiply-add
            # unless /fp:contract asks, so the same build gives the same
            # results (docs/math.md).
            "$<$<COMPILE_LANGUAGE:C>:/fp:precise>"
            "$<$<AND:$<COMPILE_LANGUAGE:C>,$<CONFIG:Debug>>:/Od;/Zi>")
    elseif(CMAKE_C_COMPILER_ID MATCHES "^(GNU|Clang|AppleClang)$")
        target_compile_options(${target} PRIVATE
            # The engine's own languages; what is C++ has flags of its own.
            "$<$<NOT:$<COMPILE_LANGUAGE:CXX>>:-Wall;-Wextra;-Wpedantic>"
            "$<$<AND:$<BOOL:${TB_WARNINGS_AS_ERRORS}>,$<NOT:$<COMPILE_LANGUAGE:CXX>>>:-Werror>"
            "$<$<NOT:$<COMPILE_LANGUAGE:CXX>>:-Wconversion;-Wsign-conversion>"
            "$<$<NOT:$<COMPILE_LANGUAGE:CXX>>:-Wshadow;-Wstrict-prototypes>"
            "$<$<NOT:$<COMPILE_LANGUAGE:CXX>>:-Wmissing-prototypes;-Wformat=2>"
            "$<$<NOT:$<COMPILE_LANGUAGE:CXX>>:-Wundef;-Wcast-qual;-Wwrite-strings>"
            "$<$<NOT:$<COMPILE_LANGUAGE:CXX>>:-Wswitch-enum;-Wdouble-promotion;-Wvla>"
            # Floats are rounded as written, with no multiply-add fused:
            # the same build gives the same results (docs/math.md).
            -ffp-contract=off
            "$<$<CONFIG:Debug>:-O0>" "$<$<CONFIG:Debug>:-g>"
            "$<$<CONFIG:Release>:-O3>")
    else()
        message(FATAL_ERROR "Unsupported compiler: ${CMAKE_C_COMPILER_ID}")
    endif()
endfunction()

function(tb_strip_release target)
    if(NOT MSVC)
        if(NOT CMAKE_STRIP)
            message(FATAL_ERROR "The native strip tool is required for Release builds")
        endif()
        if(APPLE)
            set(strip_flags -S -x)
        else()
            set(strip_flags --strip-unneeded)
        endif()
        add_custom_command(TARGET ${target} POST_BUILD
            COMMAND "${CMAKE_COMMAND}"
                "-DTB_CONFIG=$<CONFIG>"
                "-DTB_STRIP=${CMAKE_STRIP}"
                "-DTB_STRIP_FLAGS=${strip_flags}"
                "-DTB_BINARY=$<TARGET_FILE:${target}>"
                -P "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/StripRelease.cmake"
            VERBATIM)
    endif()
endfunction()
