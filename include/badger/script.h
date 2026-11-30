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
 *     Badger.log("#{id} is ready, at #{speed}")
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
    /** Where `Badger.log` and `print` write, borrowed; NULL writes nowhere. */
    struct tb_log *log;
    /** Where the Ruby heap comes from; NULL for the engine's heap. */
    const tb_allocator *allocator;
    /** Where script classes register their properties' types, borrowed; it
     * must outlive the state. NULL registers them nowhere: instances still
     * have their properties, at the values the class declares. */
    struct tb_data_registry *registry;
} tb_script_config;

/** @brief A configuration with every field at its default. */
#define TB_SCRIPT_CONFIG_INIT {NULL, NULL, 0, NULL, NULL, NULL}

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

/** @brief An instance of a script class of `Badger::Actor`, owned by its creator. */
typedef struct tb_script_instance tb_script_instance;

/**
 * @brief Make a script state, with Ruby's core, the engine's gems and `Badger`.
 * @param config Required; copied. `config->vfs` is required.
 * @param[out] script Required; the new state on OK, NULL otherwise.
 * @return OK, INVALID for a missing VFS, too many roots, or a root that is
 * not a name of the VFS; or NO_MEMORY.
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
 * `name` is relative to a root, with or without ".rb": "main" runs the first
 * "<root>/main.rb" of the roots, in their order. A file already required, by
 * C or by a script, does not run again, and the call is OK.
 * @param script Required. @param name Required, terminated UTF-8.
 * @return OK; INVALID for a name a script may not require; NOT_FOUND;
 * INPUT_FAILED; SYNTAX_ERROR; RAISED; NO_MEMORY; LIMIT for a script larger
 * than #TB_SCRIPT_MOST_SOURCE, requires nested deeper than
 * #TB_SCRIPT_MOST_DEPTH, or more than #TB_SCRIPT_MOST_FILES files. On failure
 * tb_script_last_error() says why.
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
 * @param[out] instance Required; the instance on OK, NULL otherwise.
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
 * @param instance Required. @return The state; never NULL.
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
 * @param instance Required. @return The ID, "" for none; it lives as long as the instance.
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
 * @param[out] debugger Required; the debugger on OK, NULL otherwise.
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
 * condition that does not compile. A condition that raises holds, so the
 * stop shows why.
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
 * @return OK, INVALID for an empty name, or SYNTAX_ERROR.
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
 * @return OK, or SYNTAX_ERROR for an expression that does not compile.
 * @par Threading Stage-owned.
 */
TB_API tb_script_result tb_script_debugger_watch(tb_script_debugger *debugger,
                                                 const char *expression, int *id);

/**
 * @brief Delete a breakpoint or a watch by its ID.
 * @return false for an ID of none.
 * @par Threading Stage-owned.
 */
TB_API bool tb_script_debugger_delete(tb_script_debugger *debugger, int id);

/**
 * @brief Frames of the backtrace of the stop, the innermost first. Only
 * during `stopped`, as every call below.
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
 * @return false for an index of no frame, or a frame of C.
 * @par Threading Stage-owned.
 */
TB_API bool tb_script_debugger_select(tb_script_debugger *debugger, size_t index);

/**
 * @brief Variables of the selected frame.
 * @par Threading Stage-owned.
 */
TB_API size_t tb_script_debugger_variable_count(tb_script_debugger *debugger,
                                                tb_script_variables which);

/**
 * @brief A variable of the selected frame, its name and its value as Ruby's
 * inspect gives it.
 * @param debugger Required. @param which Locals or instance variables.
 * @param index Below tb_script_debugger_variable_count().
 * @param[out] name Required. @param[out] value Required. Both live until the
 * debugger resumes.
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
 * @return OK, SYNTAX_ERROR or RAISED.
 * @par Threading Stage-owned.
 */
TB_API tb_script_result tb_script_debugger_evaluate(tb_script_debugger *debugger,
                                                    const char *expression, const char **value);

/** @} */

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
