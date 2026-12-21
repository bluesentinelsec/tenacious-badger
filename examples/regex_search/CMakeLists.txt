cmake_minimum_required(VERSION 3.25)
project(regex_search LANGUAGES C)
include("${CMAKE_CURRENT_LIST_DIR}/../cmake/BadgerExample.cmake")

badger_example(regex_search SOURCES main.c WITHOUT ruby windowing rhi renderer gui)

set(notes "${CMAKE_CURRENT_SOURCE_DIR}/data/notes.txt")

# The dates of the first line, at columns counted in characters.
badger_example_test(regex_search finds_every_match_and_its_column
    ARGS "\\d{4}-\\d{2}-\\d{2}" "${notes}"
    PROPERTIES PASS_REGULAR_EXPRESSION
    "^1:17: 2026-12-20\n1:32: 2027-01-03\n2 matches in 5 lines\n$")
# Named groups are reported by name, after the match.
badger_example_test(regex_search names_the_groups_that_took_part
    ARGS "(?<user>\\w+)@(?<host>[\\w.]+)" "${notes}"
    PROPERTIES PASS_REGULAR_EXPRESSION
    "^4:10: brock@sett\\.example user=brock host=sett\\.example\n4:30: mel@sett\\.example user=mel host=sett\\.example\n2 matches in 5 lines")
# A script's characters, after a line of é, so the column counts characters.
badger_example_test(regex_search matches_a_unicode_script
    ARGS "\\p{Han}+" "${notes}"
    PROPERTIES PASS_REGULAR_EXPRESSION "^2:6: 漢字\n1 match in 5 lines")
# Unicode case folding: ünë finds Ünë.
badger_example_test(regex_search ignores_case_beyond_ascii
    ARGS --ignore-case "ünë" "${notes}"
    PROPERTIES PASS_REGULAR_EXPRESSION "^3:1: Ünë\n1 match in 5 lines")
badger_example_test(regex_search replaces_through_a_template
    ARGS --replace "\${d}/\${m}/\${y}" "(?<y>\\d{4})-(?<m>\\d\\d)-(?<d>\\d\\d)" "${notes}"
    PROPERTIES PASS_REGULAR_EXPRESSION
    "^Badgers seen on 20/12/2026 and 03/01/2027\\.\n.*\n2 replacements\n$")
# A pattern that needs backtracking is refused, with where and why.
badger_example_test(regex_search refuses_a_backreference
    ARGS "(a)\\1" "${notes}"
    PROPERTIES WILL_FAIL TRUE)
badger_example_test(regex_search marks_where_a_pattern_is_wrong
    ARGS "(a)\\1" "${notes}"
    PROPERTIES PASS_REGULAR_EXPRESSION
    "TB_REGEX_UNSUPPORTED\\): backreferences are not supported.*\n  \\(a\\)\\\\1\n     \\^~\n")
badger_example_test(regex_search marks_where_a_template_is_wrong
    ARGS --replace "\${nope}" "a" "${notes}"
    PROPERTIES PASS_REGULAR_EXPRESSION "replacement is refused \\(TB_REGEX_UNKNOWN_GROUP\\)")
badger_example_test(regex_search names_a_missing_file_and_why
    ARGS badger "${CMAKE_CURRENT_SOURCE_DIR}/data/no-such-file.txt"
    PROPERTIES PASS_REGULAR_EXPRESSION "cannot read '.*no-such-file\\.txt': not found")
badger_example_test(regex_search answers_help
    ARGS --help
    PROPERTIES PASS_REGULAR_EXPRESSION "Find a regular expression in a UTF-8 file")
