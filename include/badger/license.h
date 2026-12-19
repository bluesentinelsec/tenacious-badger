/** @file license.h
 * @brief Licenses named by SPDX identifiers, checked, with suggestions for
 * one mistyped.
 *
 * A project's license is an SPDX license identifier, such as `MIT` or
 * `Apache-2.0`, or an expression of them joined by `OR` and `AND`, such as
 * `MIT OR Apache-2.0`, as Cargo takes it; or `proprietary`, for code that is
 * not open source. An identifier is matched exactly, case included, and a
 * near miss gets suggestions: `GPL` suggests `GPL-3.0-only` and
 * `GPL-3.0-or-later`, and `mit` suggests `MIT`.
 *
 * The identifiers known are the licenses in common use, from the SPDX
 * License List; `LicenseRef-` followed by letters, digits, dots and hyphens
 * names any other, as SPDX allows.
 *
 * @par Threading
 * Thread-safe: every function is pure.
 */
#ifndef TB_LICENSE_H
#define TB_LICENSE_H

#include "badger/api.h"

#include <stdbool.h>
#include <stddef.h>

/** @brief The license of code that is not open source. */
#define TB_LICENSE_PROPRIETARY "proprietary"

/** @brief The most suggestions tb_license_suggest() gives. */
#define TB_LICENSE_SUGGESTION_LIMIT 4

/** @brief What is wrong with a license, or that nothing is. */
typedef enum tb_license_result
{
    TB_LICENSE_OK,        /**< A known identifier, an expression of them, or `proprietary`. */
    TB_LICENSE_EMPTY,     /**< There is nothing. */
    TB_LICENSE_UNKNOWN,   /**< An identifier SPDX does not know, as far as this list goes. */
    TB_LICENSE_EXPRESSION /**< `OR` or `AND` with nothing on one side, or another word between
                             identifiers. */
} tb_license_result;

/**
 * @brief Check a license.
 * @param license Terminated; required.
 * @return OK; EMPTY for ""; UNKNOWN for an identifier that is not known; EXPRESSION for `OR` or
 * `AND` with nothing on one side, another word between identifiers, or a space doubled or at
 * either end.
 */
TB_API tb_license_result tb_license_check(const char *license);

/**
 * @brief The identifiers nearest one that is not known: those it begins
 * (newest version first), the one it is but for case, or the nearest by
 * spelling.
 * @param license An identifier; terminated; required.
 * @param[out] suggestions Receives up to `capacity` identifiers, each with
 * static storage duration; required unless `capacity` is 0.
 * @param capacity Room in `suggestions`.
 * @return How many were written; 0 when nothing is near.
 */
TB_API size_t tb_license_suggest(const char *license, const char **suggestions, size_t capacity);

/** @brief The number of identifiers known.
 * @return The count, the same for the life of the process. */
TB_API size_t tb_license_count(void);

/**
 * @brief An identifier known, in order.
 * @param index Less than tb_license_count().
 * @return The identifier, with static storage duration. Never NULL.
 */
TB_API const char *tb_license_at(size_t index);

/**
 * @brief Say what a result means, for a message.
 * @param result Any value.
 * @return A string with static storage duration; "unknown result" for a value that is no result.
 * Never NULL.
 */
TB_API const char *tb_license_result_name(tb_license_result result);

#endif
