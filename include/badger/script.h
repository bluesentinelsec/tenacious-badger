/** @file script.h
 * @brief Ruby scripts: a state that loads Ruby source files through a VFS and
 * runs them, with the engine's allocator, log, and errors.
 *
 * A game is Ruby source files under its **script roots**, directories of the
 * game's files such as `Game/scripts`. A script state compiles each file as
 * it reads it, through the VFS, so a mod or a development directory mounted
 * over the game's packages replaces a script as it replaces any other file.
 * Scripts load one another with `require` and `require_relative`, each file
 * once; a file that requires itself, directly or through others, raises a
 * LoadError that names every file of the cycle. What a script raises and
 * does not rescue comes back as a tb_script_error: the exception's class,
 * its message, and a backtrace whose lines name each file by its VFS name
 * and line.
 *
 * **Confined to its roots.** A script requires only files under the
 * project's script roots: no name climbs out of the root it starts from, and
 * no name is absolute, holds a control character, a backslash or a colon,
 * names a device Windows reserves (`CON`, `NUL`, `COM1`...), ends a
 * component with a dot or a space, or differs only by case from a file the
 * state has loaded. docs/scripting.md has the whole of it, and the limits.
 *
 * @code
 * tb_script_config config = TB_SCRIPT_CONFIG_INIT;
 * config.vfs = vfs;
 * static const char *const roots[] = {"Game/scripts"};
 * config.roots = roots;
 * config.root_count = 1;
 * tb_script *script = NULL;
 * if (tb_script_create(&config, &script) == TB_SCRIPT_OK)
 * {
 *     if (tb_script_require(script, "main") != TB_SCRIPT_OK)
 *     {
 *         const tb_script_error *error = tb_script_last_error(script);
 *         tb_log_error(log, "%s:%d: %s (%s)", error->file,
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
 * `puts` and `p` write to the state's log; `Badger::Log` reaches the
 * engine's loggers by name (badger/log.h); `Badger::Data` reads the files
 * under `data/` of the VFS, a project's own data.
 *
 * **Actors.** A script class of `Badger::Actor` is what an actor's `script`
 * component names. It declares properties, which register in the data
 * model's type registry, and signals; the engine makes an instance of it for
 * each actor, from the component's checked properties, and calls its hooks:
 *
 * @code{.rb}
 * class Ship < Badger::Actor
 *   property(:speed, :float, default: 12.0, min: 0.0, doc: "Its top speed, in meters a second.")
 *   signal(:destroyed)
 *
 *   def ready
 *     id = self.id
 *     speed = self.speed
 *     log = Badger::Log.get("game")
 *     log.info("#{id} is ready, at #{speed}")
 *   end
 *
 *   def update(dt)
 *     if self.speed > 100.0
 *       self.emit(:destroyed)
 *     end
 *   end
 * end
 * @endcode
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

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

struct tb_vfs;
struct tb_log;
struct tb_data_registry;
struct tb_script_libraries;
struct tb_data_node;
struct tb_scene_behavior;
struct tb_scene_input_event;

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
    TB_SCRIPT_LIMIT,        /**< A script is too large, or requires nest or number too many. */
    TB_SCRIPT_UNAVAILABLE,  /**< This build carries no debugger: a Release build. */
    /** A native library of the name is registered, or a constant of the
     * name is defined. */
    TB_SCRIPT_DUPLICATE,
    /** A state still holds what a native library defined: destroy it first. */
    TB_SCRIPT_IN_USE,
} tb_script_result;

/** @brief Bytes of a script's source, at most. */
#define TB_SCRIPT_MOST_SOURCE ((size_t)16 << 20)
/** @brief Requires nested in one another, at most. */
#define TB_SCRIPT_MOST_DEPTH 32
/** @brief Files a state loads, at most. */
#define TB_SCRIPT_MOST_FILES 4096
/** @brief Bytes of a name a script requires, at most. */
#define TB_SCRIPT_MOST_NAME 1024
/** @brief Script roots of a state, at most. */
#define TB_SCRIPT_MOST_ROOTS 16
/** @brief Bytes of a file of a project's data a state reads, at most. */
#define TB_SCRIPT_MOST_DATA ((size_t)256 << 20)
/** @brief The suffix of a script's bytecode, which takes the place of its
 * ".rb" in a state that reads bytecode: "lib/cli/app.mrb" is the bytecode of
 * "lib/cli/app.rb" (tb_script_config::bytecode). */
#define TB_SCRIPT_BYTECODE_SUFFIX ".mrb"

/* ---------------------------------------------------------------------------
 * Features.
 * ------------------------------------------------------------------------- */

/**
 * @defgroup script_features Features
 *
 * A feature is an optional part of the runtime, with the Ruby it defines
 * (decision 0009): `console` is ARGV, the standard streams and `exit`. The
 * build compiles some in, CMake's `TB_SCRIPT_FEATURES` choosing which; the
 * `badger` host compiles in every one. A state is granted a subset of those,
 * by its configuration: what its project declares.
 *
 * What a state is not granted is not defined: `const_defined?(:ARGV)` and
 * `respond_to?(:exit, true)` are false. A script that names it anyway raises
 * `Badger::FeatureMissing`, whose message names the feature and how to grant
 * it, and whose `feature` is its name, so a missing feature is never a bare
 * NameError or NoMethodError.
 * @{
 */

/** @brief A feature the engine knows, compiled in or not. Static. */
typedef struct tb_script_feature
{
    const char *name;    /**< "console". */
    const char *version; /**< The semantic version of what it defines: "0.1.0". */
    const char *summary; /**< What it is, in a line. */
    /** Features it needs granted with it, by name. */
    const char *const *
        requires;
    size_t require_count; /**< Names in `requires`. */
    bool compiled;        /**< Whether this build carries it. */
} tb_script_feature;

/**
 * @brief The features the engine knows, compiled in or not.
 * @return How many there are: the bound of tb_script_feature_at()'s index.
 * @par Threading Thread-safe.
 */
TB_API size_t tb_script_feature_count(void);

/**
 * @brief A feature the engine knows, in a fixed order.
 * @param index Below tb_script_feature_count().
 * @return The feature; static. Never NULL.
 * @par Threading Thread-safe.
 */
TB_API const tb_script_feature *tb_script_feature_at(size_t index);

/**
 * @brief A feature the engine knows, by name.
 * @param name Required.
 * @return The feature, static; NULL for a name of none.
 * @par Threading Thread-safe.
 */
TB_API const tb_script_feature *tb_script_feature_find(const char *name);

/**
 * @brief Whether features may be granted together, as tb_script_create()
 * checks them, for a caller that reports why not before it makes a state.
 * @param features The names, borrowed; NULL with a count of 0.
 * @param count Names in `features`.
 * @param[out] culprit Optional: on failure, the name at fault: the one
 * unknown, not compiled in, or not granted though another requires it.
 * Borrowed from `features`, or static.
 * @return OK; INVALID for a NULL name, a name of no feature, or a feature
 * whose requirement is not granted; UNAVAILABLE for a feature this build
 * does not carry.
 * @par Threading Thread-safe.
 */
TB_API tb_script_result tb_script_features_check(const char *const *features, size_t count,
                                                 const char **culprit);

/** @} */

/* ---------------------------------------------------------------------------
 * The console.
 * ------------------------------------------------------------------------- */

/** @brief A stream the console feature writes. */
typedef enum tb_script_stream
{
    TB_SCRIPT_OUTPUT, /**< `STDOUT`: what a tool gives. */
    TB_SCRIPT_ERROR,  /**< `STDERR`: what it says went wrong. */
} tb_script_stream;

/**
 * @brief Where the console feature reads and writes: the process's standard
 * streams, or a caller's, such as a test's or a GUI's. Borrowed; it must
 * outlive the state.
 *
 * Its functions are called on the thread that runs the state's scripts.
 */
typedef struct tb_script_console
{
    /** Write `length` bytes of UTF-8 to a stream; false when they could not
     * be. Required. */
    bool (*write_stream)(void *context, tb_script_stream stream, const char *bytes, size_t length);
    /** Read up to `capacity` bytes of input into `bytes`, waiting for one;
     * `*length` is 0 at the end of the input. false when it could not be
     * read. Required. */
    bool (*read_input)(void *context, char *bytes, size_t capacity, size_t *length);
    /** Write out what the streams hold. false when it could not be. Required. */
    bool (*flush)(void *context);
    void *context; /**< Given to each. */
} tb_script_console;

/**
 * @brief The process's standard input, output and error, through
 * badger/process.h.
 * @return The console; static. Never NULL.
 * @par Threading Thread-safe; one thread reads standard input at a time.
 */
TB_API const tb_script_console *tb_script_standard_console(void);

/** @brief How a script state is made. Copied by tb_script_create(). */
typedef struct tb_script_config
{
    /** Required, borrowed: where scripts are read from. It must outlive the state. */
    struct tb_vfs *vfs;
    /** The project's script roots, borrowed for the call: directories of the
     * VFS, such as "Game/scripts", without a slash at either end. `require`
     * looks in each in turn, and no script reaches a file outside them. NULL,
     * with a count of 0, for one root: the whole VFS. */
    const char *const *roots;
    /** Roots in `roots`, at most #TB_SCRIPT_MOST_ROOTS. */
    size_t root_count;
    /** Where `print`, `puts` and `p` write, and what the state reports, borrowed;
     * NULL writes nowhere. */
    struct tb_log *log;
    /** Where the Ruby heap comes from; NULL for the engine's heap. */
    const tb_allocator *allocator;
    /** Where script classes register their properties' types, borrowed; it
     * must outlive the state. NULL registers them nowhere: instances still
     * have their properties, at the values the class declares. */
    struct tb_data_registry *registry;
    /** The features granted, by name, borrowed for the call: what the
     * project declares. NULL, with a count of 0, grants none. */
    const char *const *features;
    /** Names in `features`. */
    size_t feature_count;
    /** Where the console feature reads and writes, borrowed; NULL for the
     * process's standard streams. */
    const tb_script_console *console;
    /** `ARGV`, for the console feature: the program's arguments, without its
     * name, copied. NULL with a count of 0 for none. */
    const char *const *arguments;
    /** Strings in `arguments`. */
    size_t argument_count;
    /** Define `Badger::Test`, the test library, for a run of tests such as
     * `badger test` makes; false for every other state, which has no such
     * name. */
    bool test;
    /** Read a script's bytecode, made by tb_script_compile(), where its
     * source is not: `require("lib/cli/app")` runs "lib/cli/app.mrb" when
     * the VFS has no "lib/cli/app.rb". Only for a VFS of files the engine's
     * own compiler made, such as a package that `badger build` wrote: the VM
     * runs bytecode without verifying it. false reads source alone. */
    bool bytecode;
    /** The native libraries `require` finds by name, borrowed: what native
     * modules defined in C (@ref script_native). It must outlive the state.
     * NULL finds none: `require` reads files alone. */
    struct tb_script_libraries *libraries;
} tb_script_config;

/** @brief A configuration with every field at its default. */
#define TB_SCRIPT_CONFIG_INIT                                                                      \
    {NULL, NULL, 0, NULL, NULL, NULL, NULL, 0, NULL, NULL, 0, false, false, NULL}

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
    /** For a `SystemExit`, which the console feature's `exit` raises, the
     * status it was given: 0 for `exit` or `exit(true)`, 1 for
     * `exit(false)`. 0 for any other error. */
    int32_t exit_status;
} tb_script_error;

/** @brief A script state, owned by its creator. */
typedef struct tb_script tb_script;

/** @brief An instance of a script class of `Badger::Actor`, owned by its creator. */
typedef struct tb_script_instance tb_script_instance;

/**
 * @brief Make a script state, with Ruby's core, the engine's gems and `Badger`.
 * @param config Required; copied. `config->vfs` is required.
 * @param[out] script Required; the new state on OK, the caller's to release with
 * tb_script_destroy(); NULL otherwise.
 * @return OK; INVALID for a missing VFS, too many roots, a root that is NULL
 * or not a name of the VFS, arguments or roots that are NULL at a count above
 * 0, or features that tb_script_features_check() refuses as INVALID;
 * UNAVAILABLE for a feature granted that this build does not carry;
 * NO_MEMORY; or RAISED when the engine's own definitions raise, which leaves
 * no state to ask for the error.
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
 * @brief Run a script of the roots, once: what Ruby's `require` does.
 *
 * `name` is first a native library's, when the state's libraries hold one
 * of it (tb_script_config::libraries): "github.com/someone/weather" runs that
 * library's definitions in the state. Otherwise it is relative to a root,
 * with or without ".rb": "main" runs the first "<root>/main.rb" of the roots,
 * in their order. A library or a file already required, by C or by a script,
 * does not run again, and the call is OK.
 * @param script Required. @param name Required, terminated UTF-8.
 * @return OK; INVALID for a name a script may not require; NOT_FOUND, its
 * LoadError naming what was asked, the file looked for and the libraries;
 * RAISED for a native library whose definitions failed, its LoadError saying
 * why;
 * INPUT_FAILED; SYNTAX_ERROR; RAISED; NO_MEMORY; LIMIT for a script larger
 * than #TB_SCRIPT_MOST_SOURCE, requires nested deeper than
 * #TB_SCRIPT_MOST_DEPTH, or more than #TB_SCRIPT_MOST_FILES files. On failure
 * tb_script_last_error() says why.
 * @par Threading Stage-owned.
 */
TB_API tb_script_result tb_script_require(tb_script *script, const char *name);

/**
 * @brief Whether the state's scripts define a method at the top level, as
 * `def main(args)` in a file defines `main`.
 * @param script Required. @param method Required: its name.
 * @return true when a script defined it at the top level; false for a method of Ruby's own that
 * every object answers, such as `puts`, and for one no script defined.
 * @par Threading Stage-owned.
 */
TB_API bool tb_script_defines(const tb_script *script, const char *method);

/**
 * @brief Call a method defined at the top level with one argument: an Array
 * of the strings, as a tool's `main(args)` is called.
 * @param script Required. @param method Required: its name.
 * @param strings Borrowed for the call: UTF-8, each terminated; NULL with a
 * count of 0.
 * @param count Strings in `strings`.
 * @return OK; RAISED, with tb_script_last_error() saying what, among it a
 * `SystemExit` and its `exit_status`; or NO_MEMORY. A method that is not
 * defined raises NoMethodError.
 * @par Threading Stage-owned.
 */
TB_API tb_script_result tb_script_call_with_strings(tb_script *script, const char *method,
                                                    const char *const *strings, size_t count);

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
 * @brief Ask the Ruby running in a state to stop, as Ctrl+C asks irb: it
 * raises `Interrupt` at its next backward branch, or the next block or
 * method it enters, so that every loop and every recursion hears it. The
 * call that ran it returns #TB_SCRIPT_RAISED, with `Interrupt` as the
 * error's class and its backtrace. `Interrupt` is an `Exception` and no
 * `StandardError`: `rescue => error` lets it through, as CRuby's does, and
 * an `ensure` still runs.
 *
 * A request made while nothing runs is kept for the next Ruby that runs,
 * until tb_script_interrupt_clear(). Code that runs in C for a long time,
 * without returning to Ruby, hears it only when it does.
 *
 * A primitive: what a REPL's Ctrl+C, a window's Stop button and a watchdog
 * are made of.
 * @param script Required: a state that outlives the call.
 * @par Threading Thread-safe, and safe in a signal's handler: it stores one
 * atomic value and allocates nothing. This is the one function of a state
 * that is not stage-owned.
 */
TB_API void tb_script_interrupt(tb_script *script);

/**
 * @brief Forget a request of tb_script_interrupt() that no Ruby has heard
 * yet: what a REPL does before an entry, so that a Ctrl+C pressed between
 * entries stops none.
 * @param script Required.
 * @par Threading Thread-safe.
 */
TB_API void tb_script_interrupt_clear(tb_script *script);

/** @brief Bytes of the message of a syntax error that tb_script_compile() reports, at most. */
#define TB_SCRIPT_SYNTAX_MESSAGE_CAPACITY 256

/** @brief Where and why a source did not compile. */
typedef struct tb_script_syntax
{
    int32_t line;   /**< Its line, from 1; 0 when unknown. */
    int32_t column; /**< Its column, from 1; 0 when unknown. */
    /** What is wrong, as mruby's parser says it, terminated and cut short at
     * the capacity. */
    char message[TB_SCRIPT_SYNTAX_MESSAGE_CAPACITY];
} tb_script_syntax;

/**
 * @brief Compile a Ruby source file to bytecode, which a state configured
 * with tb_script_config::bytecode runs in its place.
 *
 * The bytecode keeps the file's name and lines, so that a backtrace of the
 * code it runs reads as one of its source does. It runs only on the mruby of
 * the same version of the engine. Nothing is run: compiling a file has no
 * effect but its bytecode.
 * @param name Required: the VFS name the file is required by, such as
 * "lib/cli/app.rb", which errors and backtraces give.
 * @param source Borrowed UTF-8 for the call; need not be terminated; NULL
 * only at length 0.
 * @param length Bytes of `source`, at most #TB_SCRIPT_MOST_SOURCE.
 * @param[out] bytecode Required; on OK the bytecode, from tb_malloc(),
 * which the caller releases with tb_free(); NULL otherwise.
 * @param[out] size Required; bytes of the bytecode on OK, 0 otherwise.
 * @param[out] syntax Optional; on SYNTAX_ERROR, where and why.
 * @return OK; SYNTAX_ERROR; LIMIT for a source too large; or NO_MEMORY.
 * @par Threading Thread-safe: each call compiles in a state of its own.
 */
TB_API tb_script_result tb_script_compile(const char *name, const char *source, size_t length,
                                          uint8_t **bytecode, size_t *size,
                                          tb_script_syntax *syntax);

/* ---------------------------------------------------------------------------
 * Sessions: a REPL's evaluation.
 * ------------------------------------------------------------------------- */

/**
 * @defgroup script_session Sessions
 *
 * A session evaluates entries one after another at the top level of a
 * state, as a REPL does: a local variable one entry assigns, the next
 * reads, and each entry's value is given back as `inspect` writes it. The
 * value of the last entry that ran is also `_` to the next, as irb has it.
 * Entries are named as the session is, "(repl)", and their lines are
 * counted on from one entry to the next, so that a backtrace says which
 * entry, and where in it.
 *
 * A session also answers, without running anything, what a REPL's editor
 * asks as the user types: whether an entry is whole or wants more lines
 * (tb_script_session_check()), its tokens, for colors
 * (tb_script_session_tokens()), and the names that may come next
 * (tb_script_session_names(), tb_script_session_members(),
 * tb_script_files()).
 *
 * @code
 * tb_script_session *session = NULL;
 * if (tb_script_session_create(script, "(repl)", &session) == TB_SCRIPT_OK)
 * {
 *     tb_script_value value = {0};
 *     (void)tb_script_session_eval(session, "x = 6 * 7", 9, &value);
 *     if (tb_script_session_eval(session, "x + 1", 5, &value) == TB_SCRIPT_OK)
 *     {
 *         printf("=> %s\n", value.inspect); // => 43
 *     }
 *     tb_script_session_destroy(session);
 * }
 * @endcode
 *
 * **Layers.** These are primitives. badger/ruby_repl.h is the productivity
 * layer over them: a REPL that edits, completes, colors, evaluates and
 * prints, on a terminal or driven by keys.
 *
 * **The top level is the session's.** A state has at most one session, and
 * its local variables live in the state's top-level frame. A source run
 * from C at the top level while the session is open, by tb_script_eval() or
 * tb_script_require(), may set them to nil; a `require` from an entry does
 * not.
 *
 * @par Threading
 * Stage-owned, as the state is: every call that names a session is made on
 * the state's thread, and never from inside a method a script called.
 * @{
 */

/** @brief A session of a state. Made by tb_script_session_create(); owned by
 * the caller; destroyed by tb_script_session_destroy() before its state. */
typedef struct tb_script_session tb_script_session;

/** @brief Whether a source is a whole entry. */
typedef enum tb_script_entry_status
{
    TB_SCRIPT_ENTRY_COMPLETE,   /**< It is whole: evaluate it. */
    TB_SCRIPT_ENTRY_INCOMPLETE, /**< It wants more lines: an open `def`, string or bracket. */
    TB_SCRIPT_ENTRY_INVALID     /**< No more lines would make it Ruby: evaluate it, to say why. */
} tb_script_entry_status;

/** @brief An entry's value, as tb_script_session_eval() gives it. */
typedef struct tb_script_value
{
    /** What `inspect` returned, UTF-8, terminated: "42", "\"text\"", "nil".
     * Owned by the session; valid until its next evaluation or its
     * destruction. */
    const char *inspect;
    size_t length; /**< Bytes of `inspect`. */
    /** The value's class, such as "Integer"; owned and valid as `inspect` is. */
    const char *class_name;
    /** `inspect` raised, or did not return a String: `inspect` is then the
     * class and the object's identity, "#<Ship:0x...>", as Ruby's default
     * `to_s` writes it. */
    bool inspect_failed;
} tb_script_value;

/** @brief What a token of Ruby is, for colors. */
typedef enum tb_script_token_kind
{
    TB_SCRIPT_TOKEN_OTHER,    /**< An operator, a bracket, a method's or a local's name. */
    TB_SCRIPT_TOKEN_KEYWORD,  /**< `def`, `if`, `end`, `self`, `nil`, `true`... */
    TB_SCRIPT_TOKEN_CONSTANT, /**< A name that begins with a capital: a class, a module. */
    TB_SCRIPT_TOKEN_NUMBER,   /**< An Integer or a Float, its sign included. */
    TB_SCRIPT_TOKEN_STRING,   /**< A string, a character, a command string, a here document. */
    TB_SCRIPT_TOKEN_SYMBOL,   /**< A symbol, or a label: `:name`, `name:`. */
    TB_SCRIPT_TOKEN_REGEXP,   /**< A regular expression. */
    TB_SCRIPT_TOKEN_VARIABLE, /**< An instance, class or global variable: `@x`, `@@x`, `$x`. */
    TB_SCRIPT_TOKEN_COMMENT   /**< A comment, an embedded document, or what follows __END__. */
} tb_script_token_kind;

/** @brief A token: where it is in the source, and what it is. */
typedef struct tb_script_token
{
    size_t begin;              /**< Its first byte. */
    size_t end;                /**< The byte after its last. */
    tb_script_token_kind kind; /**< What it is. */
} tb_script_token;

/** @brief What a name is, as the name functions give it. */
typedef enum tb_script_name_kind
{
    TB_SCRIPT_NAME_LOCAL,             /**< A local variable of the session. */
    TB_SCRIPT_NAME_METHOD,            /**< A method. */
    TB_SCRIPT_NAME_CONSTANT,          /**< A constant: a class, a module or a value. */
    TB_SCRIPT_NAME_GLOBAL,            /**< A global variable, with its `$`. */
    TB_SCRIPT_NAME_INSTANCE_VARIABLE, /**< An instance variable of the top level, with its `@`. */
    TB_SCRIPT_NAME_KEYWORD,           /**< A keyword of Ruby. */
    TB_SCRIPT_NAME_FILE,              /**< A script that can be required, without ".rb". */
    TB_SCRIPT_NAME_DIRECTORY          /**< A directory of scripts, with a '/' after it. */
} tb_script_name_kind;

/**
 * @brief Take a name, from tb_script_session_names() and its kin.
 * @param context As the caller gave it.
 * @param kind What the name is.
 * @param name UTF-8, not terminated; borrowed for the call.
 * @param length Bytes of `name`.
 */
typedef void tb_script_name_function(void *context, tb_script_name_kind kind, const char *name,
                                     size_t length);

/** @brief What follows a receiver, and so which of its names are asked for. */
typedef enum tb_script_member_kind
{
    TB_SCRIPT_MEMBER_METHODS,  /**< After `.` or `&.`: its public methods. */
    TB_SCRIPT_MEMBER_CONSTANTS /**< After `::`: a module's constants, and its public methods. */
} tb_script_member_kind;

/**
 * @brief Open a session on a state: its entries named `name`, counted
 * from line 1, with no local variables yet.
 * @param script Required: a state with no session.
 * @param name What backtraces call the entries, such as "(repl)"; NULL for
 * "(repl)". Copied.
 * @param[out] session Required: the session on OK, the caller's to destroy
 * with tb_script_session_destroy(); NULL otherwise.
 * @return OK; IN_USE when the state has a session already; NO_MEMORY. On
 * failure tb_script_last_error() says why.
 * @par Threading Stage-owned.
 */
TB_API tb_script_result tb_script_session_create(tb_script *script, const char *name,
                                                 tb_script_session **session);

/**
 * @brief Close a session. Its local variables are forgotten by the state;
 * what its entries defined (methods, classes, globals) stays.
 * @param session NULL is accepted and does nothing.
 * @par Threading Stage-owned.
 */
TB_API void tb_script_session_destroy(tb_script_session *session);

/**
 * @brief The state a session evaluates in.
 * @param session Required.
 * @return The state it was made on, borrowed. Never NULL.
 */
TB_API tb_script *tb_script_session_script(const tb_script_session *session);

/**
 * @brief Whether a source is a whole entry, or wants more lines, as a REPL
 * asks when Enter is pressed. Nothing is run, and nothing is kept.
 * @param session Required: its local variables are known, as Ruby reads
 * `x -1` by whether `x` is one.
 * @param source UTF-8, borrowed for the call; need not be terminated; NULL only at length 0.
 * @param length Bytes of `source`; an empty source is whole.
 * @return Whether it is whole, wants more, or is wrong whatever follows. A
 * source that could not be read for want of memory is whole, so that its
 * evaluation says so.
 * @par Threading Stage-owned.
 */
TB_API tb_script_entry_status tb_script_session_check(tb_script_session *session,
                                                      const char *source, size_t length);

/**
 * @brief Evaluate an entry at the top level, keeping its local variables
 * for the next, and give back its value.
 * @param session Required.
 * @param source UTF-8, borrowed for the call; need not be terminated; NULL only at length 0.
 * @param length Bytes of `source`.
 * @param[out] value Optional: on OK the entry's value; zero otherwise.
 * @return OK; SYNTAX_ERROR; RAISED, an `exit` among them as a `SystemExit`
 * whose status tb_script_error::exit_status gives; NO_MEMORY. On failure
 * tb_script_last_error() says why, and where: the session's name and the
 * line, counted on from earlier entries.
 * @par Threading Stage-owned.
 */
TB_API tb_script_result tb_script_session_eval(tb_script_session *session, const char *source,
                                               size_t length, tb_script_value *value);

/**
 * @brief The tokens of a source, in order, for a highlighter: as much of it
 * as Ruby's lexer reads, up to an error. Nothing is run.
 * @param session Required: its local variables are known, as for
 * tb_script_session_check().
 * @param source UTF-8, borrowed for the call; NULL only at length 0.
 * @param length Bytes of `source`.
 * @param[out] tokens Where to write them; NULL only at a capacity of 0.
 * @param capacity Tokens `tokens` holds.
 * @return How many tokens the source has: more than `capacity` when only
 * the first `capacity` were written. Whatever lies between tokens is space.
 * @par Threading Stage-owned.
 */
TB_API size_t tb_script_session_tokens(tb_script_session *session, const char *source,
                                       size_t length, tb_script_token *tokens, size_t capacity);

/**
 * @brief Every name an entry may begin with at the top level: the
 * session's local variables, the top level's instance variables, the
 * globals, the constants of Object, the methods of the top-level object,
 * private ones included, and Ruby's keywords. Nothing is run.
 * @param session Required.
 * @param each Required: given each name, in no order; a name may come twice
 * as two kinds.
 * @param context Given to `each`.
 * @par Threading Stage-owned.
 */
TB_API void tb_script_session_names(tb_script_session *session, tb_script_name_function *each,
                                    void *context);

/**
 * @brief The names that may follow a receiver: after `.`, its public
 * methods; after `::`, a module's constants and public methods.
 *
 * The receiver is found without running code: a local variable of the
 * session, `self`, `nil`, `true`, `false`, an instance variable of the top
 * level, a global, a constant's path (`Badger::Math`, `::Object`), or a
 * literal whose class its first and last characters say: a number, a
 * string, a symbol, an array `[...]` or a hash `{...}`. A method's result
 * is not found, as finding it would run the method.
 * @param session Required.
 * @param receiver Its text, UTF-8, borrowed for the call: what is before
 * the `.` or the `::`.
 * @param length Bytes of `receiver`.
 * @param kind What follows the receiver.
 * @param each Required: given each name, in no order.
 * @param context Given to `each`.
 * @return OK; NOT_FOUND when the receiver is not one found without running
 * code, or names nothing, with no name given. Nothing is recorded as the
 * last error.
 * @par Threading Stage-owned.
 */
TB_API tb_script_result tb_script_session_members(tb_script_session *session, const char *receiver,
                                                  size_t length, tb_script_member_kind kind,
                                                  tb_script_name_function *each, void *context);

/**
 * @brief The scripts and directories a `require` may name in a directory
 * of the state's roots, for completing its name: "lib" gives "ship" for
 * each root's lib/ship.rb, and "cli/" for its lib/cli. Nothing is run.
 * @param script Required.
 * @param directory A directory under the roots, without a slash at either
 * end; "" for the roots themselves. Borrowed for the call.
 * @param length Bytes of `directory`.
 * @param each Required: given each script (#TB_SCRIPT_NAME_FILE, without
 * ".rb") and each directory (#TB_SCRIPT_NAME_DIRECTORY, with '/'), in the
 * order of their bytes, root by root.
 * @param context Given to `each`.
 * @return OK; NOT_FOUND when no root has the directory; INVALID for a name
 * a script may not require.
 * @par Threading Stage-owned.
 */
TB_API tb_script_result tb_script_files(tb_script *script, const char *directory, size_t length,
                                        tb_script_name_function *each, void *context);

/** @} */

/* ---------------------------------------------------------------------------
 * Ruby defined in C.
 * ------------------------------------------------------------------------- */

/**
 * @defgroup script_native Ruby defined in C
 *
 * Classes whose methods are C functions, as the engine's own are (decision
 * 0007), defined by a program or a native module without mruby's headers:
 * a Ruby author calls them and never writes a C signature (decision 0036).
 *
 * @code
 * // A class that wraps a C object: Weather::Station.new(name), station.reading
 * static void station_initialize(tb_script_call *call, void *context)
 * {
 *     const char *name = NULL;
 *     size_t length = 0;
 *     if (!tb_script_call_string(call, 0, &name, &length))
 *     {
 *         return; // it raised TypeError, naming the argument
 *     }
 *     station *made = station_open(name, length);
 *     if (made == NULL)
 *     {
 *         tb_script_call_raise(call, "Weather::Error", "no station of the name");
 *         return;
 *     }
 *     (void)tb_script_call_set_object(call, made);
 * }
 *
 * static void station_reading(tb_script_call *call, void *context)
 * {
 *     const station *self = tb_script_call_object(call);
 *     if (self == NULL)
 *     {
 *         // a subclass whose initialize did not call super
 *         tb_script_call_raise(call, "Weather::Error", "the station was not opened");
 *         return;
 *     }
 *     tb_script_return_float(call, station_read(self));
 * }
 *
 * static void station_release(void *object, void *context)
 * {
 *     station_close(object);
 * }
 *
 * static const tb_script_method station_methods[] = {
 *     {.name = "initialize", .function = station_initialize, .arguments = 1},
 *     {.name = "reading", .function = station_reading},
 * };
 *
 * static tb_script_result weather_define(tb_script *script, void *context)
 * {
 *     tb_script_result result = tb_script_define_error(script, "Weather::Error");
 *     if (result != TB_SCRIPT_OK)
 *     {
 *         return result;
 *     }
 *     return tb_script_define_class(script, &(tb_script_class){
 *         .name = "Weather::Station", .methods = station_methods,
 *         .method_count = 2, .release = station_release});
 * }
 * @endcode
 *
 * **A method never longjmps through C.** Its function converts its
 * arguments and gives its value through the call; each conversion that
 * fails, and tb_script_call_raise(), leaves an exception pending, which is
 * raised in Ruby when the function has returned. Nothing a helper does
 * skips the rest of the function, so its own cleanup always runs.
 *
 * **The two layers.** The primitive layer is tb_script_define_class() and
 * tb_script_define_error(), which define in a state now, and the call's
 * functions. The productivity layer is a registry of native libraries
 * (#tb_script_libraries), each a name and the function that defines it,
 * which a script reaches with `require("github.com/someone/weather")`: the
 * definitions run once in a state that requires the library, and in no
 * other. A native module adds its library to the registry its host lends it
 * (tb_module_host::ruby) and removes it when it is unloaded.
 *
 * **What is not done:** a superclass other than Object; methods of optional
 * or keyword arguments, or with a block; values other than nil, booleans,
 * Integers, Floats and Strings, given or returned; a method of a module
 * that is not a class. A method that needs one is a gap to report (#747).
 * @{
 */

/** @brief One call of a method defined in C: its arguments, its receiver,
 * and what it returns or raises. Lent to the method's function, and valid
 * only during it. */
typedef struct tb_script_call tb_script_call;

/** @brief A method defined in C.
 * @param call The call, valid until the function returns.
 * @param context The class's tb_script_class::context. */
typedef void tb_script_method_function(tb_script_call *call, void *context);

/** @brief Release the C object an instance wraps, as the instance is
 * collected or its state is destroyed.
 * @param object What tb_script_call_set_object() gave the instance.
 * @param context The class's tb_script_class::context. */
typedef void tb_script_release_function(void *object, void *context);

/** @brief A method of a class defined in C. */
typedef struct tb_script_method
{
    /** Its Ruby name, borrowed for the definition: "reading", "valid?",
     * "speed=", or "initialize", which `new` calls. Required. */
    const char *name;
    tb_script_method_function *function; /**< Required. */
    /** How many arguments it takes, exactly; another count raises
     * ArgumentError before the function is called. At most 16. */
    uint32_t arguments;
    /** A method of the class itself, `Weather::Station.find(name)`, and not
     * of its instances. */
    bool singleton;
} tb_script_method;

/** @brief A class defined in C. Its instances may each wrap a C object. */
typedef struct tb_script_class
{
    /** Its full name, borrowed for the definition: "Weather::Station". The
     * modules it is under are made where they are not defined. Required. */
    const char *name;
    /** Its methods, borrowed for the definition; NULL with a count of 0. */
    const tb_script_method *methods;
    size_t method_count; /**< Methods in `methods`. */
    /** Releases the C object of each instance; NULL for objects the class
     * does not own. Called on the state's thread, and it must outlive the
     * state. */
    tb_script_release_function *release;
    /** Given to every method and to `release`, borrowed; it must outlive
     * the state. */
    void *context;
} tb_script_class;

/** @brief Most arguments of a method defined in C. */
#define TB_SCRIPT_MOST_ARGUMENTS 16u

/**
 * @brief Define a class whose methods are C functions, in a state.
 *
 * A primitive: it defines now, in this state. A native library's define
 * function calls it (#tb_script_library), and a program may call it on a
 * state it made. The functions are kept by the state, and must outlive it.
 * @param script Required.
 * @param definition Required; read during the call.
 * @return OK; INVALID for a name that is no constant path ("Weather::Station"),
 * a method name that is no Ruby method's, a method with no function or more
 * than #TB_SCRIPT_MOST_ARGUMENTS arguments, or a module of the path that is
 * no module; DUPLICATE for a constant of the name already defined; NO_MEMORY.
 * On failure tb_script_last_error() says why, and nothing is defined.
 * @par Threading Stage-owned.
 */
TB_API tb_script_result tb_script_define_class(tb_script *script,
                                               const tb_script_class *definition);

/**
 * @brief Define an error class, a subclass of `Badger::Error`, that methods
 * defined in C raise with tb_script_call_raise(), and scripts rescue.
 * @param script Required.
 * @param name Required: its full name, "Weather::Error"; the modules it is
 * under are made where they are not defined.
 * @return OK; INVALID or DUPLICATE as tb_script_define_class() returns them;
 * NO_MEMORY. On failure tb_script_last_error() says why.
 * @par Threading Stage-owned.
 */
TB_API tb_script_result tb_script_define_error(tb_script *script, const char *name);

/**
 * @brief An argument that is an Integer.
 * @param call Required. @param index Below the method's argument count.
 * @param[out] value Required; the Integer, written only on true.
 * @return true; false for an argument of another class, with a TypeError
 * pending that names the argument and the method.
 * @par Threading Stage-owned.
 */
TB_API bool tb_script_call_integer(tb_script_call *call, size_t index, int64_t *value);

/**
 * @brief An argument that is a Float, or an Integer as a Float.
 * @param call Required. @param index Below the method's argument count.
 * @param[out] value Required; written only on true.
 * @return true; false for another class, with a TypeError pending.
 * @par Threading Stage-owned.
 */
TB_API bool tb_script_call_float(tb_script_call *call, size_t index, double *value);

/**
 * @brief An argument that is a String.
 * @param call Required. @param index Below the method's argument count.
 * @param[out] text Required; its bytes, borrowed for the call and not
 * terminated, written only on true.
 * @param[out] length Required; bytes of `text`, written only on true.
 * @return true; false for another class, with a TypeError pending.
 * @par Threading Stage-owned.
 */
TB_API bool tb_script_call_string(tb_script_call *call, size_t index, const char **text,
                                  size_t *length);

/**
 * @brief An argument that is `true` or `false`.
 * @param call Required. @param index Below the method's argument count.
 * @param[out] value Required; written only on true.
 * @return true; false for anything else, `nil` too, with a TypeError pending.
 * @par Threading Stage-owned.
 */
TB_API bool tb_script_call_bool(tb_script_call *call, size_t index, bool *value);

/**
 * @brief The C object the receiver wraps.
 * @param call Required.
 * @return The object tb_script_call_set_object() gave the instance, borrowed
 * from it; NULL for a singleton method, or an instance given none.
 * @par Threading Stage-owned.
 */
TB_API void *tb_script_call_object(const tb_script_call *call);

/**
 * @brief Give the receiver, an instance of a class defined in C, the C
 * object it wraps: from `initialize`. The class's `release` releases it.
 * @param call Required.
 * @param object Required; the instance owns it from here.
 * @return true; false, owning nothing, for a receiver that is no instance
 * of a class defined in C, or that wraps an object already.
 * @par Threading Stage-owned.
 */
TB_API bool tb_script_call_set_object(tb_script_call *call, void *object);

/**
 * @brief Return an Integer. The last value given is returned; a call that
 * gives none returns `nil`.
 * @param call Required. @param value The Integer.
 * @par Threading Stage-owned.
 */
TB_API void tb_script_return_integer(tb_script_call *call, int64_t value);

/**
 * @brief Return a Float, as tb_script_return_integer() returns an Integer.
 * @param call Required. @param value The Float.
 * @par Threading Stage-owned.
 */
TB_API void tb_script_return_float(tb_script_call *call, double value);

/**
 * @brief Return a String, a copy of the bytes, as tb_script_return_integer()
 * returns an Integer. When the Ruby heap has no room, NoMemoryError is
 * pending instead.
 * @param call Required.
 * @param text The bytes, UTF-8, borrowed for the call; NULL only with a
 * length of 0.
 * @param length Bytes of `text`.
 * @par Threading Stage-owned.
 */
TB_API void tb_script_return_string(tb_script_call *call, const char *text, size_t length);

/**
 * @brief Return `true` or `false`, as tb_script_return_integer() returns an
 * Integer.
 * @param call Required. @param value The boolean.
 * @par Threading Stage-owned.
 */
TB_API void tb_script_return_bool(tb_script_call *call, bool value);

/**
 * @brief Raise an error when the method's function returns, in place of
 * its value. The first exception pending is the one raised.
 * @param call Required.
 * @param error_class The error's full name, a `Badger::Error` or a class
 * under it that tb_script_define_error() defined; NULL for `Badger::Error`.
 * A name of no such class raises TypeError, naming it, with the message.
 * @param message Required: what went wrong, UTF-8, copied.
 * @par Threading Stage-owned.
 */
TB_API void tb_script_call_raise(tb_script_call *call, const char *error_class,
                                 const char *message);

/**
 * @brief Define a native library's classes in a state.
 * @param script The state that requires the library.
 * @param context The library's tb_script_library::context.
 * @return OK, or the result of the definition that failed, whose error
 * tb_script_last_error() holds; `require` raises a LoadError with it.
 */
typedef tb_script_result tb_script_define_function(tb_script *script, void *context);

/** @brief A native library: a name `require` finds, and the function that
 * defines it. */
typedef struct tb_script_library
{
    /** The name a script requires it by, its import name: the native
     * module's path, "github.com/someone/weather", or that path and the
     * library's name in a package of several,
     * "github.com/someone/kit/audio" (decision 0036). A name a script may
     * require, without ".rb". Required. */
    const char *name;
    tb_script_define_function *define; /**< Required. */
    void *context;                     /**< Given to `define`; borrowed. */
} tb_script_library;

/** @brief A registry of native libraries: what `require` finds by name in
 * the states made with it. Created by tb_script_libraries_create(); owned
 * by the caller; released by tb_script_libraries_destroy(). */
typedef struct tb_script_libraries tb_script_libraries;

/**
 * @brief Make an empty registry of native libraries.
 * @return The registry, for tb_script_libraries_destroy(); never NULL.
 * @par Threading Externally synchronized with the states made with it: a
 * registry and its states are used by one thread at a time.
 */
TB_API tb_script_libraries *tb_script_libraries_create(void);

/**
 * @brief Release a registry. Every state made with it is destroyed first.
 * @param libraries A registry, or NULL to do nothing.
 * @par Threading Externally synchronized.
 */
TB_API void tb_script_libraries_destroy(tb_script_libraries *libraries);

/**
 * @brief Add a native library, which states made afterwards find, and those
 * made before find from their next `require` of it.
 * @param libraries Required.
 * @param library Required; copied, its name with it. Its function and
 * context must outlive its place in the registry, and every state that
 * required it.
 * @return OK; INVALID for no name, a name a script may not require, one
 * with a component "." or "..", or one that ends in ".rb", or no function;
 * DUPLICATE for a library of the name.
 * @par Threading Externally synchronized.
 */
TB_API tb_script_result tb_script_libraries_add(tb_script_libraries *libraries,
                                                const tb_script_library *library);

/**
 * @brief Remove a native library by its name. States made afterwards do not
 * find it; a state that required it keeps what it defined, so a library is
 * removed only once no such state is left.
 * @param libraries Required. @param name Required.
 * @return OK; NOT_FOUND; or IN_USE while a state that required it is not
 * destroyed, with the registry as it was.
 * @par Threading Externally synchronized.
 */
TB_API tb_script_result tb_script_libraries_remove(tb_script_libraries *libraries,
                                                   const char *name);

/**
 * @brief How many states hold what a native library defined: those that
 * required it and are not destroyed. While any does,
 * tb_script_libraries_remove() refuses it.
 * @param libraries Required. @param name Required.
 * @return The count; 0 too for a name of no library.
 * @par Threading Externally synchronized.
 */
TB_API size_t tb_script_libraries_users(const tb_script_libraries *libraries, const char *name);

/**
 * @brief How many native libraries the registry holds.
 * @param libraries Required.
 * @return The count: the bound of tb_script_libraries_at()'s index.
 * @par Threading Externally synchronized.
 */
TB_API size_t tb_script_libraries_count(const tb_script_libraries *libraries);

/**
 * @brief A native library, by index, in the order they were added.
 * @param libraries Required. @param index From 0.
 * @return The registry's copy, valid until the library is removed; NULL
 * past the end.
 * @par Threading Externally synchronized.
 */
TB_API const tb_script_library *tb_script_libraries_at(const tb_script_libraries *libraries,
                                                       size_t index);

/**
 * @brief A native library, by its name.
 * @param libraries Required. @param name Required.
 * @return The registry's copy, valid until the library is removed; NULL
 * when none has the name.
 * @par Threading Externally synchronized.
 */
TB_API const tb_script_library *tb_script_libraries_find(const tb_script_libraries *libraries,
                                                         const char *name);

/** @} */

/* ---------------------------------------------------------------------------
 * Actors.
 * ------------------------------------------------------------------------- */

/** @brief How an instance is made. Copied by tb_script_instance_create(). */
typedef struct tb_script_instance_config
{
    /** Required: the class, by its full name, such as "Ship" or "Enemy::Turret". */
    const char *class_name;
    /** The actor's ID, which the instance's `id` gives; NULL for "". */
    const char *id;
    /** The `properties` of the actor's `script` component, checked against the
     * class's type, borrowed for the call. A property it does not hold, and
     * every property when it is NULL, takes the class's default. */
    const struct tb_data_node *properties;
} tb_script_instance_config;

/** @brief An instance configuration with every field at its default. */
#define TB_SCRIPT_INSTANCE_CONFIG_INIT {NULL, NULL, NULL}

/**
 * @brief Make an instance of a script class, with its properties set, and run
 * its `initialize`.
 * @param script Required. @param config Required; copied.
 * @param[out] instance Required; the instance on OK, the caller's to release with
 * tb_script_instance_destroy(), or released with its state; NULL otherwise.
 * @return OK; INVALID for a missing class name; NOT_FOUND for a class that is
 * not defined, or is not a `Badger::Actor`; RAISED when a property's value is
 * not of its kind, or `initialize` raised; NO_MEMORY.
 * @par Threading Stage-owned.
 */
TB_API tb_script_result tb_script_instance_create(tb_script *script,
                                                  const tb_script_instance_config *config,
                                                  tb_script_instance **instance);

/**
 * @brief Release an instance. NULL is accepted. Its Ruby object lives on while
 * Ruby code holds it, but C's signal handlers on it are called no more.
 * Instances left when the state is destroyed are released with it.
 * @param instance The instance, which the caller does not use again.
 * @par Threading Stage-owned.
 */
TB_API void tb_script_instance_destroy(tb_script_instance *instance);

/**
 * @brief Call `enter`: the actor entered its scene; those under it enter
 * after it, and none is ready yet.
 *
 * Each hook is called only when the class defines it; one it does not
 * define is OK at no cost. A hook's value is never used (decision 0004). A
 * hook that raises leaves the instance as it was when it raised, and the next
 * hook is called as usual. docs/scripting.md has the order of them all.
 * @param instance Required.
 * @return OK, RAISED or NO_MEMORY; on failure tb_script_last_error() of the
 * instance's state says why.
 * @par Threading Stage-owned.
 */
TB_API tb_script_result tb_script_instance_enter(tb_script_instance *instance);

/**
 * @brief Call `ready`: the actor, and those it carries, have entered the scene.
 * @param instance Required. @return As tb_script_instance_enter().
 * @par Threading Stage-owned.
 */
TB_API tb_script_result tb_script_instance_ready(tb_script_instance *instance);

/**
 * @brief Call `fixed_update(dt)`, once a fixed tick of the simulation.
 * @param instance Required. @param seconds The tick's length.
 * @return As tb_script_instance_enter().
 * @par Threading Stage-owned.
 */
TB_API tb_script_result tb_script_instance_fixed_update(tb_script_instance *instance,
                                                        double seconds);

/**
 * @brief Call `update(dt)`, once a frame.
 * @param instance Required. @param seconds Since the last frame.
 * @return As tb_script_instance_enter().
 * @par Threading Stage-owned.
 */
TB_API tb_script_result tb_script_instance_update(tb_script_instance *instance, double seconds);

/**
 * @brief Call `late_update(dt)`, once a frame, after every `update`.
 * @param instance Required. @param seconds Since the last frame.
 * @return As tb_script_instance_enter().
 * @par Threading Stage-owned.
 */
TB_API tb_script_result tb_script_instance_late_update(tb_script_instance *instance,
                                                       double seconds);

/**
 * @brief Call `on_input(event)`: an input action's event.
 *
 * `event` is a `Badger::InputEvent`, valid only during the call: its
 * `action` is a Symbol, its `value` true, a Float or an Array of Floats, its
 * `phase` a Symbol of the event's phase, and `consume!` sets
 * `event->consumed`, so that the event reaches nothing more.
 * @param instance Required. @param event Required, borrowed for the call.
 * @return As tb_script_instance_enter().
 * @par Threading Stage-owned.
 */
TB_API tb_script_result tb_script_instance_input(tb_script_instance *instance,
                                                 struct tb_scene_input_event *event);

/**
 * @brief Call `on_enabled`: the actor became enabled.
 * @param instance Required. @return As tb_script_instance_enter().
 * @par Threading Stage-owned.
 */
TB_API tb_script_result tb_script_instance_enabled(tb_script_instance *instance);

/**
 * @brief Call `on_disabled`: the actor became disabled.
 * @param instance Required. @return As tb_script_instance_enter().
 * @par Threading Stage-owned.
 */
TB_API tb_script_result tb_script_instance_disabled(tb_script_instance *instance);

/**
 * @brief Call `on_paused`: the actor's scene was paused.
 * @param instance Required. @return As tb_script_instance_enter().
 * @par Threading Stage-owned.
 */
TB_API tb_script_result tb_script_instance_paused(tb_script_instance *instance);

/**
 * @brief Call `on_resumed`: the actor's scene was resumed.
 * @param instance Required. @return As tb_script_instance_enter().
 * @par Threading Stage-owned.
 */
TB_API tb_script_result tb_script_instance_resumed(tb_script_instance *instance);

/**
 * @brief Call `leave`: the actor is leaving the scene.
 * @param instance Required. @return As tb_script_instance_enter().
 * @par Threading Stage-owned.
 */
TB_API tb_script_result tb_script_instance_leave(tb_script_instance *instance);

/**
 * @brief Called when a signal an instance declares is emitted.
 *
 * It is called during the emit, which may be Ruby's or C's. It may call any
 * script function except tb_script_destroy() and tb_script_instance_destroy()
 * of the instance that emits.
 * @param context As connected. @param instance The instance that emitted.
 * @param signal The signal's name, valid for the call.
 */
typedef void tb_script_signal_function(void *context, tb_script_instance *instance,
                                       const char *signal);

/**
 * @brief Connect a C function to a signal the instance's class declares.
 *
 * Handlers are called in the order they were connected, Ruby's and C's
 * alike, each time the signal is emitted, until the instance is destroyed.
 * @param instance Required. @param signal Required, terminated UTF-8.
 * @param function Required. @param context Given to `function`; borrowed.
 * @return OK; RAISED for a signal the class does not declare; NO_MEMORY.
 * @par Threading Stage-owned.
 */
TB_API tb_script_result tb_script_instance_connect(tb_script_instance *instance, const char *signal,
                                                   tb_script_signal_function *function,
                                                   void *context);

/**
 * @brief Emit a signal of the instance, without arguments, as `emit` does.
 * @param instance Required. @param signal Required, terminated UTF-8.
 * @return OK; RAISED for a signal the class does not declare, or a handler
 * that raised, after which later handlers are not called; NO_MEMORY.
 * @par Threading Stage-owned.
 */
TB_API tb_script_result tb_script_instance_emit(tb_script_instance *instance, const char *signal);

/**
 * @brief The state an instance belongs to.
 * @param instance Required.
 * @return The state the instance was made in, borrowed; never NULL.
 * @par Threading Stage-owned.
 */
TB_API tb_script *tb_script_instance_state(const tb_script_instance *instance);

/**
 * @brief Read numbers an instance holds in a property, as C draws what a
 * script moves: a number for `count` 1, an Array of `count` numbers for more.
 * @param instance Required. @param property Required: the property's name,
 * or that of any instance variable, without its `@`.
 * @param[out] values Room for `count`; written only on true.
 * @param count Numbers wanted, at least 1.
 * @return true when the variable holds them; false for anything else.
 * @par Threading Stage-owned.
 */
TB_API bool tb_script_instance_floats(tb_script_instance *instance, const char *property,
                                      double *values, size_t count);

/**
 * @brief The actor's ID an instance was made with.
 * @param instance Required.
 * @return The ID, "" for none; never NULL. It lives until the instance is destroyed.
 * @par Threading Stage-owned.
 */
TB_API const char *tb_script_instance_id(const tb_script_instance *instance);

/**
 * @brief The behavior that runs a scene's `script` components with a state's
 * classes (badger/scene.h).
 *
 * Each `script` component gets an instance of its `class`, made from its
 * checked `properties` and the actor's ID when the actor enters, and its
 * hooks are called in the scene's lifecycle; the instance is destroyed when
 * the actor leaves. What fails, an instance that cannot be made or a hook
 * that raises, is logged to the state's log as an error, with the actor's
 * ID and the backtrace, and the scene goes on.
 * @param script Required; it must outlive every scene that runs the behavior.
 * @param[out] behavior Required; add it with tb_scene_add_behavior() or
 * tb_scene_stack_add_behavior().
 * @par Threading Stage-owned.
 */
TB_API void tb_script_scene_behavior(tb_script *script, struct tb_scene_behavior *behavior);

/* ---------------------------------------------------------------------------
 * Debugging.
 * ------------------------------------------------------------------------- */

/**
 * @defgroup script_debugger The debugger
 *
 * A source-level debugger for a state's Ruby, as gdb is for C: breakpoints by
 * file and line or by method, with conditions; stepping into, over and out;
 * the backtrace, its frames, their locals and instance variables; expressions
 * evaluated in a frame; watches; and stopping when an exception is raised.
 * The front end, a command line or an editor, is its caller's.
 *
 * Execution stops inside a call into Ruby, and the debugger calls the
 * attachment's `stopped` function there, on the thread that runs the script.
 * While it runs, the caller asks about the stop (frames, variables,
 * expressions), changes breakpoints, and returns how to go on. A game keeps
 * its window answering by pumping its events from it.
 *
 * It is built only where the VM carries its hook: every configuration but
 * Release, unless CMake's TB_SCRIPT_DEBUGGER is off. Elsewhere attaching is
 * TB_SCRIPT_UNAVAILABLE, and the VM pays nothing for it.
 * @{
 */

/** @brief A debugger attached to a state. Released by
 * tb_script_debugger_detach(), or with its state. */
typedef struct tb_script_debugger tb_script_debugger;

/** @brief Why execution stopped. */
typedef enum tb_script_stop_reason
{
    TB_SCRIPT_STOP_BREAKPOINT, /**< A breakpoint, its condition true. */
    TB_SCRIPT_STOP_STEP,       /**< A step, a next or a finish ended. */
    TB_SCRIPT_STOP_WATCH,      /**< A watched expression changed. */
    TB_SCRIPT_STOP_EXCEPTION,  /**< An exception was raised, before any frame unwound. */
} tb_script_stop_reason;

/** @brief How to go on from a stop. */
typedef enum tb_script_resume
{
    TB_SCRIPT_RESUME_CONTINUE, /**< Run until a breakpoint, a watch or an exception. */
    TB_SCRIPT_RESUME_STEP,     /**< Stop at the next line, in this frame or one it calls. */
    TB_SCRIPT_RESUME_NEXT,     /**< Stop at the next line of this frame, or of a caller. */
    TB_SCRIPT_RESUME_FINISH,   /**< Stop once this frame returns. */
} tb_script_resume;

/** @brief A stop, valid during the `stopped` call. */
typedef struct tb_script_stop
{
    tb_script_stop_reason reason;
    int breakpoint;     /**< The breakpoint's or watch's ID; 0 for a step or an exception. */
    const char *file;   /**< The VFS name of the file where it stopped. */
    int32_t line;       /**< Its line, from 1. */
    const char *method; /**< The method it is in, "Ship#fire"; "" at the top of a file. */
    /** For an exception, its class and message, "RuntimeError: jammed"; for a
     * watch, its old value and its new one, "1 -> 2"; "" otherwise. */
    const char *detail;
} tb_script_stop;

/**
 * @brief Called when execution stops.
 * @param context The attachment's. @param debugger The debugger, to ask
 * about the stop. @param stop Why and where; valid for the call.
 * @return How to go on.
 */
typedef tb_script_resume tb_script_stop_function(void *context, tb_script_debugger *debugger,
                                                 const tb_script_stop *stop);

/** @brief How a debugger is attached. Copied. */
typedef struct tb_script_debugger_config
{
    tb_script_stop_function *stopped; /**< Required. */
    void *context;                    /**< Given to `stopped`. */
    bool break_on_raise;              /**< Stop when an exception is raised. */
} tb_script_debugger_config;

/** @brief A debugger configuration with every field at its default. */
#define TB_SCRIPT_DEBUGGER_CONFIG_INIT {NULL, NULL, false}

/** @brief A frame of the backtrace, valid until the debugger resumes. */
typedef struct tb_script_frame
{
    const char *file;   /**< Its VFS name; "" for a frame of C. */
    int32_t line;       /**< From 1; 0 for a frame of C. */
    const char *method; /**< "Ship#fire", "Ship.make"; "" at the top of a file. */
} tb_script_frame;

/** @brief Which variables of a frame. */
typedef enum tb_script_variables
{
    TB_SCRIPT_LOCALS,             /**< Its local variables, arguments first. */
    TB_SCRIPT_INSTANCE_VARIABLES, /**< Its self's instance variables. */
} tb_script_variables;

/**
 * @brief Whether this build carries the debugger.
 * @return false for a Release build, or one with CMake's TB_SCRIPT_DEBUGGER off.
 * @par Threading Thread-safe.
 */
TB_API bool tb_script_debugger_available(void);

/**
 * @brief Attach a debugger to a state. One state has one at a time.
 * @param script Required. @param config Required; copied.
 * @param[out] debugger Required; the debugger on OK, the caller's to release with
 * tb_script_debugger_detach(), or released with its state; NULL otherwise.
 * @return OK; INVALID with no `stopped` function or a debugger attached
 * already; UNAVAILABLE where tb_script_debugger_available() is false.
 * @par Threading Stage-owned, as the state is.
 */
TB_API tb_script_result tb_script_debugger_attach(tb_script *script,
                                                  const tb_script_debugger_config *config,
                                                  tb_script_debugger **debugger);

/**
 * @brief Detach and release a debugger; scripts run on without it. NULL is
 * accepted. Not from inside `stopped`. Destroying the state detaches its
 * debugger.
 * @param debugger The debugger, which the caller does not use again; NULL does nothing.
 * @par Threading Stage-owned.
 */
TB_API void tb_script_debugger_detach(tb_script_debugger *debugger);

/**
 * @brief Break at a line of a file. A file is named by its VFS name, or by
 * its end after a slash: "ship.rb" is any file so named.
 * @param debugger Required. @param file Required. @param line From 1.
 * @param condition Ruby, evaluated in the frame each time the line is
 * reached: it breaks only when true. NULL breaks each time.
 * @param[out] id Required: the breakpoint's ID, from 1.
 * @return OK; INVALID for a line below 1 or an empty file; SYNTAX_ERROR for a
 * condition that does not compile; UNAVAILABLE in a build that carries no
 * debugger. A condition that raises holds, so the stop shows why.
 * @par Threading Stage-owned.
 */
TB_API tb_script_result tb_script_debugger_break_line(tb_script_debugger *debugger,
                                                      const char *file, int32_t line,
                                                      const char *condition, int *id);

/**
 * @brief Break when a method is entered: "fire", any method so named;
 * "Ship#fire", an instance method of a class; "Ship.make", a class's own.
 * @param debugger Required. @param method Required. @param condition As
 * tb_script_debugger_break_line(). @param[out] id Required.
 * @return OK, INVALID for an empty name, SYNTAX_ERROR, or UNAVAILABLE in a
 * build that carries no debugger.
 * @par Threading Stage-owned.
 */
TB_API tb_script_result tb_script_debugger_break_method(tb_script_debugger *debugger,
                                                        const char *method, const char *condition,
                                                        int *id);

/**
 * @brief Stop when an expression's value changes, as it is evaluated at
 * each new line: `$score`, `Game.state.lives`. It is evaluated at the top
 * level, as a line of a file is, so it reads globals, constants and what
 * they reach, not a frame's locals or self, which differ from frame to
 * frame. Its value is first taken here.
 * @param debugger Required. @param expression Required Ruby.
 * @param[out] id Required: the watch's ID, from the breakpoints' series.
 * @return OK; SYNTAX_ERROR for an expression that does not compile; RAISED
 * when compiling or first evaluating it raises; UNAVAILABLE in a build that
 * carries no debugger.
 * @par Threading Stage-owned.
 */
TB_API tb_script_result tb_script_debugger_watch(tb_script_debugger *debugger,
                                                 const char *expression, int *id);

/**
 * @brief Delete a breakpoint or a watch by its ID.
 * @param debugger Required.
 * @param id As tb_script_debugger_break_line(), tb_script_debugger_break_method() or
 * tb_script_debugger_watch() gave it.
 * @return false for an ID of none.
 * @par Threading Stage-owned.
 */
TB_API bool tb_script_debugger_delete(tb_script_debugger *debugger, int id);

/**
 * @brief Frames of the backtrace of the stop, the innermost first. Only
 * during `stopped`, as every call below.
 * @param debugger Required.
 * @return How many frames there are: the bound of tb_script_debugger_frame()'s index.
 * @par Threading Stage-owned.
 */
TB_API size_t tb_script_debugger_frame_count(const tb_script_debugger *debugger);

/**
 * @brief A frame of the stop's backtrace.
 * @param debugger Required. @param index Below tb_script_debugger_frame_count().
 * @param[out] frame Required; its strings live until the debugger resumes.
 * @par Threading Stage-owned.
 */
TB_API void tb_script_debugger_frame(tb_script_debugger *debugger, size_t index,
                                     tb_script_frame *frame);

/**
 * @brief Choose the frame the variables and expressions are of; the stop
 * begins with its innermost frame of Ruby.
 * @param debugger Required.
 * @param index Of a frame, as tb_script_debugger_frame() counts them. Choosing one ends the
 * strings tb_script_debugger_variable() gave.
 * @return false for an index of no frame, or a frame of C.
 * @par Threading Stage-owned.
 */
TB_API bool tb_script_debugger_select(tb_script_debugger *debugger, size_t index);

/**
 * @brief Variables of the selected frame.
 * @param debugger Required.
 * @param which Locals or instance variables.
 * @return How many of them tb_script_debugger_variable() gives.
 * @par Threading Stage-owned.
 */
TB_API size_t tb_script_debugger_variable_count(tb_script_debugger *debugger,
                                                tb_script_variables which);

/**
 * @brief A variable of the selected frame, its name and its value as Ruby's
 * inspect gives it.
 * @param debugger Required. @param which Locals or instance variables.
 * @param index Below tb_script_debugger_variable_count().
 * @param[out] name Required: the variable's name, the debugger's, valid until the debugger resumes
 * or tb_script_debugger_select() chooses a frame.
 * @param[out] value Required: its value, the debugger's, valid until the debugger resumes or
 * tb_script_debugger_select() chooses a frame.
 * @par Threading Stage-owned.
 */
TB_API void tb_script_debugger_variable(tb_script_debugger *debugger, tb_script_variables which,
                                        size_t index, const char **name, const char **value);

/**
 * @brief Evaluate Ruby in the selected frame: its self, instance variables,
 * locals (read, not assigned) and globals. Breakpoints and watches sleep
 * while it runs.
 * @param debugger Required. @param expression Required.
 * @param[out] value Required: the value as inspect gives it, or the error's
 * class and message; it lives until the debugger resumes.
 * @return OK, SYNTAX_ERROR, RAISED, or UNAVAILABLE in a build that carries no
 * debugger.
 * @par Threading Stage-owned.
 */
TB_API tb_script_result tb_script_debugger_evaluate(tb_script_debugger *debugger,
                                                    const char *expression, const char **value);

/** @} */

/* ---------------------------------------------------------------------------
 * Tests.
 * ------------------------------------------------------------------------- */

/**
 * @defgroup script_tests Tests
 *
 * `Badger::Test` is the test library a state defines when its configuration
 * sets `test` (docs/tools.md). A test is a public method whose name begins
 * with `test_`, of a class under `Badger::Test`:
 *
 * @code{.rb}
 * class GreetingTest < Badger::Test
 *   def test_greets_a_name
 *     assert_equal("Hello, Seattle!", Greeting.greet("Seattle"))
 *   end
 * end
 * @endcode
 *
 * Its assertions are `assert_equal(expected, actual)`, `assert_true(value)`,
 * `assert_false(value)`, `assert_includes(collection, item)` and
 * `assert_raises(error_class) do ... end`; one that does not hold raises
 * `Badger::Test::Failure`, whose backtrace begins at the assertion's line.
 * `run_main(args)` requires `main.rb` and calls a tool's `main(args)` with
 * the console captured and no input, and returns a `Badger::Test::Result`:
 * its `exit_code`, `stdout` and `stderr`, as `badger run` would have ended
 * and written them.
 *
 * A caller requires the test files, counts the tests they define with
 * tb_script_test_count(), and runs each with tb_script_test_run(): a fresh
 * instance of its class, its method called.
 * @{
 */

/** @brief How a test ended. */
typedef enum tb_script_test_status
{
    TB_SCRIPT_TEST_PASSED,  /**< It returned. */
    TB_SCRIPT_TEST_FAILED,  /**< An assertion did not hold: a `Badger::Test::Failure`. */
    TB_SCRIPT_TEST_ERRORED, /**< It raised anything else, `SystemExit` among it. */
} tb_script_test_status;

/**
 * @brief Collect the tests the state's scripts define, and count them: each
 * class under `Badger::Test`, in the order they were defined, and each of
 * its test methods, its own and those it inherits from classes under
 * `Badger::Test`, in the order of their names.
 *
 * Each call collects them anew, so it follows the files required since; the
 * indexes and names of an earlier call are no longer valid.
 * @param script Required.
 * @return The tests; 0 for a state whose configuration did not set `test`.
 * @par Threading Stage-owned.
 */
TB_API size_t tb_script_test_count(tb_script *script);

/**
 * @brief A test's name: its class's, then "#", then its method's, as
 * "Weather::GreetingTest#test_greets_a_name".
 * @param script Required.
 * @param index Below what tb_script_test_count() last returned.
 * @return The name; never NULL. Owned by the state; valid until the next tb_script_test_count(),
 * or the state is destroyed.
 * @par Threading Stage-owned.
 */
TB_API const char *tb_script_test_name(const tb_script *script, size_t index);

/**
 * @brief Run a test: make an instance of its class, and call its method.
 * @param script Required.
 * @param index Below what tb_script_test_count() last returned.
 * @param[out] status Required: how it ended, on OK. On FAILED and ERRORED,
 * tb_script_last_error() says what and where: for a failure, its message,
 * and the file and line of the assertion; for an error, the exception's
 * class, message and backtrace.
 * @return OK when the test ran, however it ended; INVALID for an index of
 * no test; NO_MEMORY when the state ran out.
 * @par Threading Stage-owned.
 */
TB_API tb_script_result tb_script_test_run(tb_script *script, size_t index,
                                           tb_script_test_status *status);

/**
 * @brief A short name of a status: "pass", "fail" or "error".
 * @param status Any value; one that is no status is named "unknown".
 * @return A string with static storage duration; never NULL.
 * @par Threading Thread-safe.
 */
TB_API const char *tb_script_test_status_name(tb_script_test_status status);

/** @} */

/**
 * @brief What went wrong in the last call that did not return OK.
 * @param script Required.
 * @return The error, never NULL, valid until the next call that takes the state; an error with
 * result OK and empty strings when no call has failed.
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
