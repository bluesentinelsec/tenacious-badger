/** @file script.h
 * @brief Ruby scripts: a state that loads Ruby source files through a VFS and
 * runs them, with the engine's allocator, log, and errors.
 *
 * A game is Ruby source files under one directory of the game's files, such
 * as `Game/scripts`. A script state compiles each file as it reads it,
 * through the VFS, so a mod or a development directory mounted over the
 * game's packages replaces a script as it replaces any other file. Scripts
 * load one another with `require` and `require_relative`, each file once; a
 * file that requires itself, directly or through others, raises a LoadError
 * that names every file of the cycle. What a script raises and does not
 * rescue comes back as a tb_script_error: the exception's class, its message,
 * and a backtrace whose lines name each file by its VFS name and line.
 *
 * @code
 * tb_script_config config = TB_SCRIPT_CONFIG_INIT;
 * config.vfs = vfs;
 * config.root = "Game/scripts";
 * tb_script *script = NULL;
 * if (tb_script_create(&config, &script) == TB_SCRIPT_OK)
 * {
 *     if (tb_script_require(script, "main") != TB_SCRIPT_OK)
 *     {
 *         const tb_script_error *error = tb_script_last_error(script);
 *         tb_log_printf(log, TB_LOG_ERROR, "script", "%s:%d: %s (%s)", error->file,
 *                       (int)error->line, error->message, error->class_name);
 *     }
 *     tb_script_destroy(script);
 * }
 * @endcode
 *
 * **What a script can reach.** The Ruby language and its core library, the
 * gems docs/scripting.md lists, and the module `Badger`. A script opens no
 * file, reaches no network, starts no process, and reads no clock except
 * through the engine: the runtime carries no gem that could. `Kernel#print`,
 * `puts` and `p` write to the engine's log, under the category "script", as
 * `Badger.log` does.
 *
 * **Memory.** The Ruby heap, every object and string and every compiled
 * script, comes from the allocator of the configuration. When it has no
 * memory to give, the script that asked raises NoMemoryError, and the engine
 * goes on. The state's own few records are on the engine's heap.
 *
 * @par Threading
 * Stage-owned: a script state, and every call that takes it, belongs to the
 * thread that created it, which is the game thread. mruby is single-threaded:
 * two states on two threads share nothing. tb_script_result_name() is
 * thread-safe.
 */
#ifndef TB_SCRIPT_H
#define TB_SCRIPT_H

#include "badger/allocator.h"
#include "badger/api.h"

#include <stddef.h>
#include <stdint.h>

struct tb_vfs;
struct tb_log;

/** @brief What a call did, or why not. */
typedef enum tb_script_result
{
    TB_SCRIPT_OK,           /**< Success. */
    TB_SCRIPT_INVALID,      /**< A required argument is missing, or a name is not a script's. */
    TB_SCRIPT_NOT_FOUND,    /**< No file of the VFS has the name. */
    TB_SCRIPT_INPUT_FAILED, /**< The VFS could not read the file. */
    TB_SCRIPT_SYNTAX_ERROR, /**< The source is not valid Ruby; the error says where. */
    TB_SCRIPT_RAISED,       /**< The script raised an exception it did not rescue. */
    TB_SCRIPT_NO_MEMORY,    /**< The allocator could not give the state the memory it needs. */
} tb_script_result;

/** @brief How a script state is made. Copied by tb_script_create(). */
typedef struct tb_script_config
{
    /** Required, borrowed: where scripts are read from. It must outlive the state. */
    struct tb_vfs *vfs;
    /** The directory of the VFS under which `require` finds scripts, such as
     * "Game/scripts", without a trailing slash; NULL or "" for the VFS's root. */
    const char *root;
    /** Where `Badger.log` and `print` write, borrowed; NULL writes nowhere. */
    struct tb_log *log;
    /** Where the Ruby heap comes from; NULL for the engine's heap. */
    const tb_allocator *allocator;
} tb_script_config;

/** @brief A configuration with every field at its default. */
#define TB_SCRIPT_CONFIG_INIT {NULL, NULL, NULL, NULL}

/** @brief What went wrong in the last call that failed. Owned by the state. */
typedef struct tb_script_error
{
    tb_script_result result; /**< The result the call returned. */
    /** The exception's class, such as "NoMethodError"; "SyntaxError" for a
     * source that does not compile; "" when no script ran. */
    const char *class_name;
    const char *message; /**< What went wrong, in one line or more of UTF-8. */
    /** The VFS name of the file where it went wrong, such as
     * "Game/scripts/ship.rb"; "" when no file is to blame. */
    const char *file;
    int32_t line; /**< The line of `file`, from 1; 0 when unknown. */
    /** Every frame of the backtrace, innermost first, a line each:
     * "Game/scripts/ship.rb:12:in fire". "" when there is none. */
    const char *backtrace;
} tb_script_error;

/** @brief A script state, owned by its creator. */
typedef struct tb_script tb_script;

/**
 * @brief Make a script state, with Ruby's core, the engine's gems and `Badger`.
 * @param config Required; copied. `config->vfs` is required.
 * @param[out] script Required; the new state on OK, NULL otherwise.
 * @return OK, INVALID for a missing VFS or a root that is not a VFS name, or
 * NO_MEMORY.
 * @par Threading Stage-owned: the state belongs to the calling thread.
 */
TB_API tb_script_result tb_script_create(const tb_script_config *config, tb_script **script);

/**
 * @brief Release a state and everything its scripts made. NULL is accepted.
 * @param script The state, which the caller does not use again.
 * @par Threading Stage-owned.
 */
TB_API void tb_script_destroy(tb_script *script);

/**
 * @brief Run a script of the root, once: what Ruby's `require` does.
 *
 * `name` is relative to the root, with or without ".rb": "main" runs
 * "<root>/main.rb". A file already required, by C or by a script, does not
 * run again, and the call is OK.
 * @param script Required. @param name Required, terminated UTF-8.
 * @return OK; INVALID for a name the VFS refuses; NOT_FOUND; INPUT_FAILED;
 * SYNTAX_ERROR; RAISED; NO_MEMORY. On failure tb_script_last_error() says why.
 * @par Threading Stage-owned.
 */
TB_API tb_script_result tb_script_require(tb_script *script, const char *name);

/**
 * @brief Compile and run Ruby source that is not a file, such as a console line.
 * @param script Required.
 * @param name What errors and backtraces call the source, such as "(console)".
 * @param source Borrowed UTF-8 for the call; need not be terminated.
 * @param length Bytes of `source`.
 * @return OK, SYNTAX_ERROR, RAISED, or NO_MEMORY. On failure
 * tb_script_last_error() says why.
 * @par Threading Stage-owned.
 */
TB_API tb_script_result tb_script_eval(tb_script *script, const char *name, const char *source,
                                       size_t length);

/**
 * @brief What went wrong in the last call that did not return OK.
 * @param script Required.
 * @return The error, valid until the next call that takes the state; an error
 * with result OK and empty strings when no call has failed.
 * @par Threading Stage-owned.
 */
TB_API const tb_script_error *tb_script_last_error(const tb_script *script);

/**
 * @brief A short name of a result, such as "syntax error".
 * @param result Any value; one that is no result is named "unknown result".
 * @return A string with static storage duration; never NULL.
 * @par Threading Thread-safe.
 */
TB_API const char *tb_script_result_name(tb_script_result result);

#endif
