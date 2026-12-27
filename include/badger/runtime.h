/** @file runtime.h
 * @brief The library a program is running with: its version, its ABI, and
 * whether it is the one the program was built for.
 *
 * `badger/version.h` is the version of the headers a program was compiled
 * with. That is not always the library it runs with: a shared library is
 * found when the program starts, and a Python program has no headers at
 * all. This header asks the library itself.
 *
 * @code
 * #include "badger/runtime.h"
 *
 * const tb_runtime_version built = TB_RUNTIME_VERSION_BUILT;
 * char why[TB_RUNTIME_MESSAGE_CAPACITY] = {0};
 *
 * if (tb_runtime_check(&built, why, sizeof(why)) != TB_RUNTIME_OK)
 * {
 *     // "built with Tenacious Badger 0.13.0 (ABI 1), and the library loaded is
 *     // 0.14.0 (ABI 1): before 1.0.0 a minor version may break its callers;
 *     // build the program again with the library it loads"
 *     tb_fmt_print_error("%s\n", why);
 *     return EXIT_FAILURE;
 * }
 * tb_fmt_print("running Tenacious Badger %s\n", tb_runtime_version_string());
 * @endcode
 *
 * **Two layers** (principle 10).
 *
 * - **The primitive layer** reports and decides nothing:
 *   tb_runtime_version_string(), tb_runtime_version_release(),
 *   tb_runtime_version_major(), tb_runtime_version_minor(),
 *   tb_runtime_version_patch(), tb_runtime_abi() and
 *   tb_runtime_version_get(). A program with a rule of its own for what it
 *   runs with reads these and applies it.
 * - **The productivity layer** holds the library's own rule of what is
 *   compatible: tb_runtime_check() for the library a program loaded, built
 *   on tb_runtime_check_versions(), which applies the same rule to any two
 *   versions. Both say why not, and what to do.
 *
 * **The rule.** A program built with one version runs with a library of
 * another when all of these hold:
 *
 * - their ABI versions (#TB_ABI_VERSION) are the same;
 * - their major versions are the same;
 * - before 1.0.0, their minor versions are the same, because until then a
 *   minor version may break its callers (AGENTS.md, principle 16);
 * - from 1.0.0, the library's minor version is the program's or a later
 *   one: a later library has everything an earlier one had.
 *
 * A patch version never matters: it changes no interface.
 *
 * **Maturity.** Every public API of the library is experimental until
 * 1.0.0: its signature and its meaning may change in any minor version.
 *
 * @par Threading
 * Thread-safe: every function reads constants, and writes only what its
 * caller gave it.
 */
#ifndef TB_RUNTIME_H
#define TB_RUNTIME_H

#include "badger/api.h"
#include "badger/version.h"

#include <stddef.h>
#include <stdint.h>

/**
 * @brief The version of the library's binary interface, as these headers
 * describe it.
 *
 * It grows when something built before could no longer run soundly with
 * the library: a public structure changes its layout, a function its
 * signature, or the contract of a native module its descriptor. It is the
 * one such number: a program compares it with tb_runtime_abi(), and a
 * native module's descriptor carries it (badger/module.h).
 *
 * 4 since structures of the renderer, the engine's settings, materials and
 * animations gained fields; 3 since a module's host lends Ruby's native
 * libraries; 2 since it lent the data model, the scenes and the commands,
 * and a module's `unload` may refuse.
 */
#define TB_ABI_VERSION 4u

/** @brief Three numbers of a version and an ABI version: of the headers a
 * program was built with (#TB_RUNTIME_VERSION_BUILT), or of the library it
 * runs with (tb_runtime_version_get()). */
typedef struct tb_runtime_version
{
    uint32_t major; /**< `MAJOR` of `MAJOR.MINOR.PATCH`. */
    uint32_t minor; /**< `MINOR`. */
    uint32_t patch; /**< `PATCH`. */
    uint32_t abi;   /**< The ABI version: #TB_ABI_VERSION, or tb_runtime_abi(). */
} tb_runtime_version;

/** @brief The version of the headers this source is compiled with: what a
 * program gives tb_runtime_check(). An initializer of a
 * #tb_runtime_version. */
#define TB_RUNTIME_VERSION_BUILT                                                                   \
    {TB_VERSION_MAJOR, TB_VERSION_MINOR, TB_VERSION_PATCH, TB_ABI_VERSION}

/** @brief Whether a program built with one version runs with a library of
 * another. */
typedef enum tb_runtime_result
{
    TB_RUNTIME_OK,             /**< It does. */
    TB_RUNTIME_ABI_MISMATCH,   /**< Their ABI versions differ. */
    TB_RUNTIME_MAJOR_MISMATCH, /**< Their major versions differ. */
    /** Both are before 1.0.0, and their minor versions differ. */
    TB_RUNTIME_MINOR_MISMATCH,
    /** The library's minor version is earlier than the program's: it may
     * lack what the program calls. */
    TB_RUNTIME_TOO_OLD
} tb_runtime_result;

/** @brief Bytes that hold any message of tb_runtime_check(), its NUL
 * included. */
#define TB_RUNTIME_MESSAGE_CAPACITY 384

/**
 * @brief The library's version, as text: its release, then `+` and an
 * abbreviated commit hash when the library's build knew its commit
 * ("0.13.0+abcdef012345").
 *
 * A primitive. This is what #TB_VERSION_STRING was where the library was
 * built, which is not always what it is where a program that uses it is
 * compiled.
 * @return The text, terminated, with static storage duration; never NULL.
 * It is the library's, and is not released.
 */
TB_API const char *tb_runtime_version_string(void);

/**
 * @brief The library's release, as text: `MAJOR.MINOR.PATCH`, with no build
 * metadata ("0.13.0"). A primitive; the library's #TB_VERSION_RELEASE.
 * @return The text, terminated, with static storage duration; never NULL.
 * It is the library's, and is not released.
 */
TB_API const char *tb_runtime_version_release(void);

/**
 * @brief The library's major version. A primitive; the library's
 * #TB_VERSION_MAJOR.
 * @return `MAJOR` of `MAJOR.MINOR.PATCH`. It cannot fail.
 */
TB_API uint32_t tb_runtime_version_major(void);

/**
 * @brief The library's minor version. A primitive; the library's
 * #TB_VERSION_MINOR.
 * @return `MINOR` of `MAJOR.MINOR.PATCH`. It cannot fail.
 */
TB_API uint32_t tb_runtime_version_minor(void);

/**
 * @brief The library's patch version. A primitive; the library's
 * #TB_VERSION_PATCH.
 * @return `PATCH` of `MAJOR.MINOR.PATCH`. It cannot fail.
 */
TB_API uint32_t tb_runtime_version_patch(void);

/**
 * @brief The library's ABI version. A primitive; the library's
 * #TB_ABI_VERSION, which a program compares with its own.
 * @return The ABI version. It cannot fail.
 */
TB_API uint32_t tb_runtime_abi(void);

/**
 * @brief The library's version and ABI version together: the four numbers
 * above in one call. A primitive.
 * @param[out] version Required; the caller's, and written whole. It cannot
 * fail.
 */
TB_API void tb_runtime_version_get(tb_runtime_version *version);

/**
 * @brief Whether a program built with one version runs with a library of
 * another, by the rule this header states, and why not.
 *
 * The rule itself, on any two versions: it reads nothing of the library it
 * is called in. tb_runtime_check() is this, with the library's own version
 * as `loaded`.
 * @param built The version the program was built with; required.
 * @param loaded The version of the library; required.
 * @param[out] message Optional. Receives why the two are not compatible and
 * what to do, in UTF-8, terminated, and truncated when `capacity` is less
 * than #TB_RUNTIME_MESSAGE_CAPACITY; empty when they are. The caller's
 * buffer; NULL when `capacity` is 0.
 * @param capacity Bytes of `message`, its terminator included.
 * @return #TB_RUNTIME_OK, or the first of the rule's conditions that does
 * not hold: #TB_RUNTIME_ABI_MISMATCH, #TB_RUNTIME_MAJOR_MISMATCH,
 * #TB_RUNTIME_MINOR_MISMATCH or #TB_RUNTIME_TOO_OLD.
 */
TB_API tb_runtime_result tb_runtime_check_versions(const tb_runtime_version *built,
                                                   const tb_runtime_version *loaded, char *message,
                                                   size_t capacity);

/**
 * @brief Whether the library this program is running with is one it was
 * built for, and why not.
 *
 * The productivity layer of this header: one call, made once when a program
 * starts, with #TB_RUNTIME_VERSION_BUILT. It is tb_runtime_version_get()
 * and tb_runtime_check_versions(); a program with a rule of its own calls
 * the first and applies it. Nothing is refused for the caller: what a
 * program does with a mismatch is the program's to say.
 * @param built The version the program was built with,
 * #TB_RUNTIME_VERSION_BUILT; required.
 * @param[out] message Optional; as tb_runtime_check_versions() writes it.
 * @param capacity Bytes of `message`, its terminator included.
 * @return As tb_runtime_check_versions() returns.
 */
TB_API tb_runtime_result tb_runtime_check(const tb_runtime_version *built, char *message,
                                          size_t capacity);

/**
 * @brief Name a result, for a message: "built for another ABI".
 * @param result Any value.
 * @return A string with static storage duration; "unknown result" for a value that is no result of
 * this header. Never NULL.
 */
TB_API const char *tb_runtime_result_name(tb_runtime_result result);

#endif
