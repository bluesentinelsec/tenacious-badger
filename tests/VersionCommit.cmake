# `badger version` prints the release, and `+` the abbreviated commit when
# the source tree is a git checkout. That suffix is semver build metadata.
#
#   TB_PROGRAM  The badger executable.
#   TB_SOURCE   The source tree whose VERSION file and commit it was built from.
if(NOT DEFINED TB_PROGRAM OR NOT DEFINED TB_SOURCE)
    message(FATAL_ERROR "VersionCommit.cmake requires TB_PROGRAM and TB_SOURCE")
endif()

execute_process(COMMAND "${TB_PROGRAM}" version
    RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE diagnostic TIMEOUT 60)
if(NOT result EQUAL 0)
    message(FATAL_ERROR "badger version exited ${result}\n${output}${diagnostic}")
endif()
string(STRIP "${output}" output)

file(STRINGS "${TB_SOURCE}/VERSION" release LIMIT_COUNT 1)
string(STRIP "${release}" release)
set(expected "badger ${release}")
execute_process(COMMAND git -C "${TB_SOURCE}" rev-parse --short=12 HEAD
    RESULT_VARIABLE git_result OUTPUT_VARIABLE hash
    OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
if(git_result EQUAL 0 AND hash MATCHES "^[0-9A-Fa-f]+$")
    string(TOLOWER "${hash}" hash)
    set(expected "${expected}+${hash}")
endif()
if(NOT output STREQUAL expected)
    message(FATAL_ERROR "Expected '${expected}', got '${output}'")
endif()
