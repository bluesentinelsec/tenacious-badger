# The engine's sources read as C++.
#
# The engine is C17 and builds as C. The `tb_cpp` target has a C++ compiler read every
# source under src/ as well, with tools/check_sources_as_cpp.py, so that the sources stay
# in what the two languages share. It compiles none of them as C++: it builds the static
# library, for the sources and headers that the build itself writes, and reads the
# compilation database, which the generators of Ninja and of Makefiles write.
function(tb_add_cpp_check)
    if(NOT CMAKE_GENERATOR MATCHES "Ninja|Makefiles")
        return()
    endif()
    find_package(Python3 COMPONENTS Interpreter)
    if(NOT Python3_FOUND)
        return()
    endif()
    add_custom_target(tb_cpp
        COMMAND Python3::Interpreter "${PROJECT_SOURCE_DIR}/tools/check_sources_as_cpp.py"
            "${PROJECT_BINARY_DIR}/compile_commands.json"
        DEPENDS badger_static
        WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}"
        COMMENT "Reading every source of the engine as C++"
        VERBATIM)
endfunction()
