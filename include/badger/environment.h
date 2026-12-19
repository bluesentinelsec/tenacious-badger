/** @file environment.h
 * @brief The process's environment variables: read, set, removed and
 * listed, as UTF-8 on every platform.
 *
 * @code
 * char home[512] = {0};
 * size_t length = 0;
 * if (tb_environment_get("HOME", home, sizeof(home), &length) == TB_ENVIRONMENT_OK) { ... }
 *
 * char *editor = NULL;
 * if (tb_environment_get_string(NULL, "EDITOR", &editor) == TB_ENVIRONMENT_NOT_SET)
 * {
 *     ...the user named none...
 * }
 * tb_str_free(NULL, editor);
 * @endcode
 *
 * **Names and values.** A name is not empty and holds no `=`. On Windows
 * the environment is UTF-16: names and values are converted at the
 * boundary, a name is matched whatever its case, and one that is not UTF-8
 * is refused. On Linux and macOS they are the bytes the process was given,
 * passed on as they are, and a name is matched exactly. A variable may be
 * set to nothing, which is not the same as not being set.
 *
 * **The environment is the whole process's**, and the C library's too:
 * `getenv` sees what tb_environment_set() set, which is how the library's
 * own readers of the environment (badger/cli.h, badger/color.h) see it. On
 * Windows there are two exceptions. A variable set to nothing is one the C
 * runtime cannot hold: `getenv` says it is not set, and
 * tb_environment_get() says it is. And a program that links the shared
 * library with a C runtime of its own, as one built with the static runtime
 * does, has a `getenv` of its own that reads the copy its runtime made when
 * the program started.
 *
 * **The layers.** Everything here is the primitive layer. Its productivity
 * counterpart is a command line's declaration (badger/cli.h): an option
 * that names an environment variable takes its value from it, below the
 * command line and above a configuration file.
 *
 * @par Threading
 * Reading is thread-safe with reading. Changing the environment is
 * externally synchronized with every other use of it in the process, this
 * interface's and the C library's `getenv` alike: on Linux and macOS the C
 * library's environment has no lock, so tb_environment_set() and
 * tb_environment_unset() are for the start of a program, before it has
 * other threads. On Windows the system serializes them, and the rule is
 * kept for programs that run on all three.
 */
#ifndef TB_ENVIRONMENT_H
#define TB_ENVIRONMENT_H

#include "badger/allocator.h"
#include "badger/api.h"

#include <stdbool.h>
#include <stddef.h>

/** @brief What a function of this interface came to. */
typedef enum tb_environment_result
{
    TB_ENVIRONMENT_OK,               /**< Done. */
    TB_ENVIRONMENT_INVALID,          /**< A name is empty or holds `=`, or text is not UTF-8. */
    TB_ENVIRONMENT_NOT_SET,          /**< No variable has that name. */
    TB_ENVIRONMENT_BUFFER_TOO_SMALL, /**< The buffer cannot hold the value; nothing was written. */
    TB_ENVIRONMENT_NO_MEMORY,        /**< Memory for the conversion or the variable ran out. */
    TB_ENVIRONMENT_OS_ERROR          /**< The system refused, in a way no other result names. */
} tb_environment_result;

/**
 * @brief Read a variable into a buffer of the caller's. Primitive; its
 * allocating form is tb_environment_get_string().
 * @param name The variable's name, UTF-8; required.
 * @param buffer Receives the value, terminated, when it fits; may be NULL
 * when `capacity` is 0, to measure.
 * @param capacity Bytes of `buffer`.
 * @param[out] length Required; the value's length in bytes, without its
 * terminator, on TB_ENVIRONMENT_OK and TB_ENVIRONMENT_BUFFER_TOO_SMALL: a
 * buffer of `length + 1` bytes holds it. 0 on any other result.
 * @return TB_ENVIRONMENT_OK with the value in `buffer`;
 * TB_ENVIRONMENT_NOT_SET; TB_ENVIRONMENT_BUFFER_TOO_SMALL with `buffer`
 * unchanged; TB_ENVIRONMENT_INVALID for a name that cannot be one;
 * TB_ENVIRONMENT_NO_MEMORY.
 * @par Threading Thread-safe with other reads; see the file comment.
 */
TB_API tb_environment_result tb_environment_get(const char *name, char *buffer, size_t capacity,
                                                size_t *length);

/**
 * @brief Read a variable into a string it allocates. Primitive; built on
 * tb_environment_get(), for a caller that does not know how long a value
 * may be.
 * @param allocator Where the string comes from; NULL for the heap.
 * @param name The variable's name, UTF-8; required.
 * @param[out] value Required; on TB_ENVIRONMENT_OK the value, terminated,
 * which the caller owns and releases with tb_str_free() and the same
 * allocator. NULL on any other result.
 * @return TB_ENVIRONMENT_OK; TB_ENVIRONMENT_NOT_SET;
 * TB_ENVIRONMENT_INVALID; TB_ENVIRONMENT_NO_MEMORY. Running out of memory
 * for the string itself ends the process, as allocation does.
 * @par Threading Thread-safe with other reads; see the file comment.
 */
TB_API tb_environment_result tb_environment_get_string(const tb_allocator *allocator,
                                                       const char *name, char **value);

/**
 * @brief Set a variable, replacing what it held. Primitive.
 * @param name The variable's name, UTF-8; required.
 * @param value Its value, UTF-8; required. Empty sets it to nothing, which
 * tb_environment_get() then gives as an empty value.
 * @return TB_ENVIRONMENT_OK; TB_ENVIRONMENT_INVALID with nothing changed;
 * TB_ENVIRONMENT_NO_MEMORY; TB_ENVIRONMENT_OS_ERROR.
 * @par Threading Externally synchronized with every use of the
 * environment; see the file comment.
 */
TB_API tb_environment_result tb_environment_set(const char *name, const char *value);

/**
 * @brief Remove a variable. Primitive.
 * @param name The variable's name, UTF-8; required.
 * @return TB_ENVIRONMENT_OK, also when no variable had that name;
 * TB_ENVIRONMENT_INVALID; TB_ENVIRONMENT_NO_MEMORY; TB_ENVIRONMENT_OS_ERROR.
 * @par Threading Externally synchronized with every use of the
 * environment; see the file comment.
 */
TB_API tb_environment_result tb_environment_unset(const char *name);

/**
 * @brief Receives one variable of the environment.
 * @param name Its name, UTF-8, terminated; valid for the call.
 * @param value Its value, UTF-8, terminated; valid for the call.
 * @param context What was given to tb_environment_visit().
 * @return true to go on to the next; false to stop.
 */
typedef bool tb_environment_visitor(const char *name, const char *value, void *context);

/**
 * @brief Call a function for each variable of the environment, in the
 * order the system keeps them. Primitive.
 *
 * On Windows the variables the system keeps for itself, whose names begin
 * with `=`, are left out. The visitor must not change the environment.
 *
 * @param visit Required. @param context Passed to it.
 * @return TB_ENVIRONMENT_OK when every variable was visited or the visitor
 * stopped; TB_ENVIRONMENT_NO_MEMORY when memory for a name ran out, with
 * the variables before it visited.
 * @par Threading Thread-safe with other reads; see the file comment.
 */
TB_API tb_environment_result tb_environment_visit(tb_environment_visitor *visit, void *context);

/**
 * @brief Name a result, for a log or a message: "not set".
 * @param result Any value; one that is no result is named "unknown result".
 * @return A string with static storage duration; never NULL.
 * @par Threading Thread-safe.
 */
TB_API const char *tb_environment_result_name(tb_environment_result result);

#endif
