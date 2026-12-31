# Writes generated/badger/version.h from the VERSION file and the abbreviated commit
# of the source: a git checkout's, or what an archive made by git says of itself. A
# source with neither, in a repository of its user's, takes nothing from that one.
# The header is replaced only when its text changes, so a later build does
# not recompile the engine for the same commit.
if(NOT DEFINED SOURCE_DIR OR NOT DEFINED OUTPUT)
    message(FATAL_ERROR "WriteVersion.cmake requires SOURCE_DIR and OUTPUT")
endif()

file(STRINGS "${SOURCE_DIR}/VERSION" TB_VERSION_RELEASE LIMIT_COUNT 1)
string(STRIP "${TB_VERSION_RELEASE}" TB_VERSION_RELEASE)
if(NOT TB_VERSION_RELEASE MATCHES "^0\\.[0-9]+\\.[0-9]+$")
    message(FATAL_ERROR "VERSION must contain a development semantic version: 0.x.y")
endif()

# The release's three numbers, for a program that compares versions.
string(REPLACE "." ";" tb_version_numbers "${TB_VERSION_RELEASE}")
list(GET tb_version_numbers 0 TB_VERSION_MAJOR)
list(GET tb_version_numbers 1 TB_VERSION_MINOR)
list(GET tb_version_numbers 2 TB_VERSION_PATCH)

set(TB_VERSION_STRING "${TB_VERSION_RELEASE}")
set(tb_git_hash "")
if(EXISTS "${SOURCE_DIR}/.git")
    find_package(Git QUIET)
    if(Git_FOUND)
        execute_process(
            COMMAND "${GIT_EXECUTABLE}" -C "${SOURCE_DIR}" rev-parse --short=12 HEAD
            OUTPUT_VARIABLE tb_git_hash
            OUTPUT_STRIP_TRAILING_WHITESPACE
            ERROR_QUIET)
    endif()
elseif(EXISTS "${SOURCE_DIR}/cmake/source-commit.txt")
    file(STRINGS "${SOURCE_DIR}/cmake/source-commit.txt" tb_git_hash LIMIT_COUNT 1)
    string(SUBSTRING "${tb_git_hash}" 0 12 tb_git_hash)
endif()
if(tb_git_hash MATCHES "^[0-9A-Fa-f]+$")
    string(TOLOWER "${tb_git_hash}" tb_git_hash)
    set(TB_VERSION_STRING "${TB_VERSION_RELEASE}+${tb_git_hash}")
endif()

get_filename_component(tb_version_directory "${OUTPUT}" DIRECTORY)
file(MAKE_DIRECTORY "${tb_version_directory}")
configure_file("${SOURCE_DIR}/cmake/version.h.in" "${OUTPUT}.tmp" @ONLY)
if(EXISTS "${OUTPUT}")
    file(SHA256 "${OUTPUT}" tb_version_old)
    file(SHA256 "${OUTPUT}.tmp" tb_version_new)
    if(tb_version_old STREQUAL tb_version_new)
        file(REMOVE "${OUTPUT}.tmp")
        return()
    endif()
endif()
file(RENAME "${OUTPUT}.tmp" "${OUTPUT}")
