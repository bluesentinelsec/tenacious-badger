/** @file semver.h
 * @brief Semantic versions, rigidly checked: `MAJOR.MINOR.PATCH`, with an
 * optional pre-release and build, as Semantic Versioning 2.0.0 defines them.
 *
 * A project's version is a semantic version (decision 0010). This module
 * reads one and says exactly what is wrong with text that is not, and
 * orders two by their precedence.
 *
 * @code
 * tb_semver version = TB_SEMVER_INIT;
 * size_t at = 0;
 * const tb_semver_result result = tb_semver_parse("1.4.0-rc.1+build.7", &version, &at);
 * // result == TB_SEMVER_OK; version.major == 1, version.minor == 4, version.patch == 0;
 * // version.prerelease is "rc.1" and version.build "build.7", each with its length.
 * @endcode
 *
 * **What is accepted**, and nothing else:
 * - three numbers separated by dots, each `0` or a digit 1 to 9 followed by
 *   digits, with no leading zero, and each at most `UINT64_MAX`;
 * - then, optionally, `-` and a pre-release: identifiers of ASCII letters,
 *   digits and hyphens separated by dots, none empty, and a numeric one
 *   without a leading zero;
 * - then, optionally, `+` and build metadata: identifiers as a
 *   pre-release's, where leading zeros are allowed.
 *
 * A `v` before the version, spaces, and a version short of a patch number
 * (`1.2`) are refused, each with its own reason.
 *
 * @par Threading
 * Thread-safe: every function is pure.
 */
#ifndef TB_SEMVER_H
#define TB_SEMVER_H

#include "badger/api.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** @brief A semantic version. Its pre-release and build point into the text
 * it was read from, which must outlive them. */
typedef struct tb_semver
{
    uint64_t major; /**< Incremented for changes that break compatibility. */
    uint64_t minor; /**< Incremented for compatible features. */
    uint64_t patch; /**< Incremented for compatible fixes. */
    /** The pre-release, without its `-`: "rc.1"; empty when there is none.
     * Not terminated; `prerelease_length` bytes. Never NULL after a parse. */
    const char *prerelease;
    size_t prerelease_length; /**< Bytes of `prerelease`; 0 for none. */
    /** The build metadata, without its `+`: "build.7"; empty when there is
     * none. Not terminated; `build_length` bytes. Never NULL after a parse. */
    const char *build;
    size_t build_length; /**< Bytes of `build`; 0 for none. */
} tb_semver;

/** @brief A version before a parse: 0.0.0. */
#define TB_SEMVER_INIT {0, 0, 0, "", 0, "", 0}

/** @brief Why text is not a semantic version. */
typedef enum tb_semver_result
{
    TB_SEMVER_OK,              /**< It is one. */
    TB_SEMVER_EMPTY,           /**< There is no text. */
    TB_SEMVER_PREFIX,          /**< It begins with `v` or `V`. */
    TB_SEMVER_EXPECTED_NUMBER, /**< A number is missing, or is not digits. */
    TB_SEMVER_EXPECTED_DOT,    /**< A number is not followed by the dot before the next. */
    TB_SEMVER_LEADING_ZERO,    /**< A number, or a numeric pre-release identifier, begins with 0. */
    TB_SEMVER_TOO_LARGE,       /**< A number is greater than UINT64_MAX. */
    TB_SEMVER_EMPTY_IDENTIFIER,   /**< A pre-release or build identifier is empty. */
    TB_SEMVER_INVALID_CHARACTER,  /**< A pre-release or build holds a character it may not. */
    TB_SEMVER_TRAILING_CHARACTERS /**< Something follows the patch number that is not `-` or `+`. */
} tb_semver_result;

/**
 * @brief Read a semantic version.
 * @param text The version, terminated; required.
 * @param[out] version Required; the version on success, #TB_SEMVER_INIT
 * otherwise. Its pre-release and build point into `text`.
 * @param[out] error_at Optional; on failure, the byte offset in `text` where
 * the problem is; 0 on success.
 * @return OK, or why the text is not a semantic version: EMPTY, PREFIX, EXPECTED_NUMBER,
 * EXPECTED_DOT, LEADING_ZERO, TOO_LARGE, EMPTY_IDENTIFIER, INVALID_CHARACTER or
 * TRAILING_CHARACTERS.
 */
TB_API tb_semver_result tb_semver_parse(const char *text, tb_semver *version, size_t *error_at);

/**
 * @brief Whether text is a semantic version.
 * @param text Terminated; required. @return Whether tb_semver_parse() accepts it.
 */
TB_API bool tb_semver_is_valid(const char *text);

/**
 * @brief Order two versions by precedence, as Semantic Versioning's rule 11
 * does: by major, minor and patch, then a version with a pre-release before
 * the same without one, then pre-releases identifier by identifier, numeric
 * ones by value and before alphanumeric ones, which are compared in ASCII
 * order, and a shorter list before a longer one it begins. Build metadata
 * is ignored.
 * @param left Required. @param right Required.
 * @return Less than 0, 0, or greater than 0, as `left` precedes, equals or
 * follows `right`.
 */
TB_API int tb_semver_compare(const tb_semver *left, const tb_semver *right);

/**
 * @brief Say what a result means, for a message: "a number has a leading zero".
 * @param result Any value.
 * @return A string with static storage duration; "unknown result" for no result. Never NULL.
 */
TB_API const char *tb_semver_result_name(tb_semver_result result);

#endif
