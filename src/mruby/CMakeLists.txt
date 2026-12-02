# mruby, the engine's scripting runtime (docs/scripting.md).
#
# mruby is built by CMake alone, in three steps:
#
#   1. badger-mrbc, the compiler from Ruby to bytecode (tools/mrbc), is built
#      from the runtime's C and the engine's core and platform modules. It
#      cannot link the engine library, which holds the bytecode it makes.
#   2. badger-mrbc compiles mrblib, the part of the runtime written in Ruby,
#      and the Ruby half of each gem, into C arrays of bytecode.
#   3. Those arrays and gems.c, which starts the gems, join the runtime's C in
#      the engine. TB_MRUBY_OBJECTS names the objects, which the shared and
#      static libraries, and the test programs built from the engine's
#      sources, all take; a sanitizer build adds an instrumented twin,
#      TB_MRUBY_SANITIZED_OBJECTS.
#
# badger-mrbc runs on the machine that builds. Cross-compiling, it runs
# through CMAKE_CROSSCOMPILING_EMULATOR when there is one; otherwise build the
# target badger-mrbc natively first and name it with TB_MRBC.

set(TB_MRBC "" CACHE FILEPATH
    "A badger-mrbc built for the build machine, for cross-compiling; empty to build one")

set(tb_mruby_runtime_sources)
foreach(name allocf array backtrace class debug enum error etc fmt_fp gc hash init kernel
        load mempool numeric object print proc range readfloat readint state string symbol
        variable version vm)
    list(APPEND tb_mruby_runtime_sources "${CMAKE_CURRENT_SOURCE_DIR}/core/${name}.c")
endforeach()
# The compiler, which the engine also runs to load scripts. y.tab.c is made
# from parse.y by tools/generate_mruby_parser.py and kept.
list(APPEND tb_mruby_runtime_sources
    "${CMAKE_CURRENT_SOURCE_DIR}/compiler/codegen.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/compiler/y.tab.c")

# The gems the engine carries, in the order they start: each after those it
# needs. gems.c starts them in this order, and docs/scripting.md says why
# each is here.
set(TB_MRUBY_GEMS
    compar-ext enum-ext string-ext numeric-ext array-ext hash-ext range-ext proc-ext
    symbol-ext object-ext fiber enumerator kernel-ext class-ext error sprintf struct math)
foreach(gem IN LISTS TB_MRUBY_GEMS)
    file(GLOB gem_c CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/gems/${gem}/*.c")
    list(SORT gem_c)
    list(APPEND tb_mruby_runtime_sources ${gem_c})
endforeach()

set(TB_MRUBY_INCLUDE_DIRECTORIES
    "${CMAKE_CURRENT_SOURCE_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/core"
    "${PROJECT_SOURCE_DIR}/include" "${PROJECT_BINARY_DIR}/generated"
    CACHE INTERNAL "What mruby's sources and the engine's binding to it include")

# An object library of mruby's sources, compiled as engine code is.
function(tb_add_mruby_objects target)
    add_library(${target} OBJECT ${ARGN})
    target_include_directories(${target} PRIVATE ${TB_MRUBY_INCLUDE_DIRECTORIES})
    set_target_properties(${target} PROPERTIES POSITION_INDEPENDENT_CODE ON)
    tb_configure_compiler(${target})
    tb_analyze_target(${target})
endfunction()

# 1. badger-mrbc.
if(TB_MRBC)
    set(tb_mrbc "${TB_MRBC}")
else()
    if(CMAKE_CROSSCOMPILING AND NOT CMAKE_CROSSCOMPILING_EMULATOR)
        message(FATAL_ERROR
            "Cross-compiling, the build cannot run badger-mrbc, which compiles mruby's own "
            "Ruby code. Build the target badger-mrbc natively and pass its path as "
            "-DTB_MRBC=<path>.")
    endif()
    # badger-mrbc is built from the engine's core and platform modules, and
    # with the default adapter every platform function ends the process: it
    # could not run. A port builds it for the machine it builds on.
    if(TB_USE_DEFAULT_PLATFORM_ADAPTER)
        message(FATAL_ERROR
            "With the default platform adapter, the build cannot run badger-mrbc, which "
            "compiles mruby's own Ruby code. Build the target badger-mrbc natively, without "
            "the default adapter, and pass its path as -DTB_MRBC=<path>.")
    endif()
    # The core and platform modules, as an archive, so that the tool takes
    # only the objects that it calls.
    add_library(tb_mrbc_foundation STATIC ${TB_CORE_SOURCES} ${TB_PLATFORM_SOURCES})
    target_include_directories(tb_mrbc_foundation PUBLIC
        "${PROJECT_SOURCE_DIR}/include" "${PROJECT_BINARY_DIR}/generated")
    target_include_directories(tb_mrbc_foundation PRIVATE "${PROJECT_SOURCE_DIR}/src")
    target_compile_definitions(tb_mrbc_foundation PUBLIC TB_STATIC)
    target_link_libraries(tb_mrbc_foundation PUBLIC ${TB_MATH_LIBRARIES})
    tb_configure_compiler(tb_mrbc_foundation)
    tb_add_mruby_objects(tb_mrbc_runtime ${tb_mruby_runtime_sources})
    target_compile_definitions(tb_mrbc_runtime PRIVATE TB_STATIC)
    # Writing bytecode: the engine's own is in its library, which this tool
    # cannot link (step 3).
    add_executable(badger-mrbc "${PROJECT_SOURCE_DIR}/tools/mrbc/mrbc.c"
        "${CMAKE_CURRENT_SOURCE_DIR}/core/dump.c" $<TARGET_OBJECTS:tb_mrbc_runtime>)
    target_include_directories(badger-mrbc PRIVATE ${TB_MRUBY_INCLUDE_DIRECTORIES})
    target_link_libraries(badger-mrbc PRIVATE tb_mrbc_foundation)
    tb_configure_build_tool(badger-mrbc)
    tb_analyze_target(badger-mrbc)
    set(tb_mrbc badger-mrbc)
endif()

# 2. Ruby to bytecode: a C array named after what it holds, as mruby's own
# build names it: mrblib_irep, and gem_mrblib_irep_<gem> with the gem's
# dashes made underscores.
set(tb_mruby_bytecode_sources)
# Ninja makes the directory of a command's output; Makefiles do not.
file(MAKE_DIRECTORY "${PROJECT_BINARY_DIR}/generated/mruby")
function(tb_mruby_compile_ruby symbol)
    set(source "${PROJECT_BINARY_DIR}/generated/mruby/${symbol}.c")
    add_custom_command(OUTPUT "${source}"
        COMMAND ${tb_mrbc} "${source}" ${symbol} ${ARGN}
        DEPENDS ${ARGN} ${tb_mrbc}
        COMMENT "Compiling ${symbol} to mruby bytecode"
        VERBATIM)
    set(tb_mruby_bytecode_sources ${tb_mruby_bytecode_sources} "${source}" PARENT_SCOPE)
endfunction()
file(GLOB tb_mruby_mrblib CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/mrblib/*.rb")
list(SORT tb_mruby_mrblib)
tb_mruby_compile_ruby(mrblib_irep ${tb_mruby_mrblib})
foreach(gem IN LISTS TB_MRUBY_GEMS)
    file(GLOB gem_ruby CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/gems/${gem}/*.rb")
    list(SORT gem_ruby)
    if(gem_ruby)
        string(REPLACE "-" "_" gem_symbol "${gem}")
        tb_mruby_compile_ruby("gem_mrblib_irep_mruby_${gem_symbol}" ${gem_ruby})
    endif()
endforeach()

# 3. The engine's mruby, once as the libraries take it and once instrumented.
# It writes bytecode too, for tb_script_compile(): `badger build` ships a
# tool's Ruby compiled.
set(tb_mruby_sources ${tb_mruby_runtime_sources} ${tb_mruby_bytecode_sources}
    "${CMAKE_CURRENT_SOURCE_DIR}/core/dump.c" "${CMAKE_CURRENT_SOURCE_DIR}/gems.c")
tb_add_mruby_objects(tb_mruby ${tb_mruby_sources})
target_compile_definitions(tb_mruby PRIVATE TB_BUILDING_BADGER)
tb_cover_target(tb_mruby)
set(TB_MRUBY_OBJECTS "$<TARGET_OBJECTS:tb_mruby>" CACHE INTERNAL "mruby, compiled")
target_sources(badger PRIVATE ${TB_MRUBY_OBJECTS})
target_sources(badger_static PRIVATE ${TB_MRUBY_OBJECTS})
if(TB_SANITIZER)
    tb_add_mruby_objects(tb_mruby_sanitized ${tb_mruby_sources})
    target_compile_definitions(tb_mruby_sanitized PRIVATE TB_BUILDING_BADGER)
    tb_enable_sanitizers(tb_mruby_sanitized)
    set(TB_MRUBY_SANITIZED_OBJECTS "$<TARGET_OBJECTS:tb_mruby_sanitized>"
        CACHE INTERNAL "mruby, compiled with the build's sanitizer")
endif()
