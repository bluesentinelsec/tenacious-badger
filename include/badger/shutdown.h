/** @file shutdown.h
 * @brief Being asked to stop: the interrupt of Ctrl+C, a request to
 * terminate, a terminal that hung up or a console that was closed, and a
 * session that is ending, told to a program that then stops in its own time.
 *
 * Left alone, each of these ends the process where it stands: a file half
 * written, a child still running, a lock still held. A program that holds
 * this interface is told instead, and decides what stopping means.
 *
 * @code
 * if (tb_shutdown_acquire() != TB_SHUTDOWN_OK) { ... }
 * while (tb_shutdown_requested() == TB_SHUTDOWN_NONE)
 * {
 *     ...one piece of work...
 * }
 * ...put things away...
 * tb_shutdown_release();
 * @endcode
 *
 * **This is the primitive layer.** It records a request and wakes who waits
 * for one; it stops nothing, and decides nothing. Its productivity
 * counterpart is tb_cancel_create_for_shutdown() (badger/cancel.h), which
 * makes a token that a request cancels, for work that already takes one.
 *
 * **What asks, on each system.**
 *
 * | Reason | Linux and macOS | Windows |
 * | --- | --- | --- |
 * | #TB_SHUTDOWN_INTERRUPT | `SIGINT` | `CTRL_C_EVENT` |
 * | #TB_SHUTDOWN_TERMINATE | `SIGTERM` | `CTRL_BREAK_EVENT` |
 * | #TB_SHUTDOWN_HANGUP | `SIGHUP` | `CTRL_CLOSE_EVENT` |
 * | #TB_SHUTDOWN_SESSION_END | none: the system sends `SIGTERM` | `CTRL_LOGOFF_EVENT`,
 * `CTRL_SHUTDOWN_EVENT` | | #TB_SHUTDOWN_REQUESTED | tb_shutdown_request() | tb_shutdown_request()
 * |
 *
 * `SIGKILL`, and ending a process from the Task Manager, cannot be heard by
 * any program. `SIGQUIT` is left alone, so that it still ends a program that
 * does not stop. A program with no console on Windows hears none of these:
 * closing its window is the window system's to tell it (badger/window.h).
 *
 * **A request is delivered safely.** On Linux and macOS the signal's handler
 * only stores to atomics and writes one byte to a pipe; a thread of the
 * interface's own, which runs while the interface is held, reads the pipe,
 * wakes the waiters and calls the listeners. On Windows the system calls the
 * console's control handler on a thread it makes, which does the same
 * itself. No listener ever runs in a signal's handler.
 *
 * **Windows ends the process anyway** after a console is closed, a user logs
 * off or the system shuts down: when the control handler returns, and about
 * five seconds after the event whatever the handler does. The handler
 * therefore does not return at once: it holds its thread for
 * #TB_SHUTDOWN_WINDOWS_GRACE_MILLISECONDS, in which the program stops and
 * returns from `main` with a status of its own. A program still running
 * then is ended by the system.
 *
 * **It keeps the handlers that were there.** Acquiring the interface saves
 * each handler it replaces, and releasing it puts them back. A signal that
 * was ignored when the interface was acquired stays ignored, as `nohup`
 * expects. A request past the limit of tb_shutdown_set_limit() is given back
 * to the handler that was there before, which, unless a program set one,
 * ends the process. A raw terminal (badger/terminal.h) has handlers too,
 * which put its mode back when the process is ended: with both, in either
 * order, a request is recorded and the process goes on; where the terminal's
 * handler runs first, as it does when the terminal went raw after the
 * interface was acquired, the terminal is cooked again by the time the
 * program hears of the request. The crash handler (badger/crash.h) catches
 * other signals, and neither disturbs the other.
 *
 * @par Threading
 * Thread-safe: every function may be called from any thread. A listener is
 * called on the thread that delivered the request, which is the interface's
 * own, the system's, or the caller of tb_shutdown_request().
 */
#ifndef TB_SHUTDOWN_H
#define TB_SHUTDOWN_H

#include "badger/api.h"

#include <stddef.h>
#include <stdint.h>

/** @brief What asked a program to stop. */
typedef enum tb_shutdown_reason
{
    TB_SHUTDOWN_NONE,        /**< Nothing has asked. */
    TB_SHUTDOWN_INTERRUPT,   /**< The user interrupted it: Ctrl+C. */
    TB_SHUTDOWN_TERMINATE,   /**< It was asked to end: `kill`, a service manager, Ctrl+Break. */
    TB_SHUTDOWN_HANGUP,      /**< Its terminal hung up, or its console was closed. */
    TB_SHUTDOWN_SESSION_END, /**< The user is logging off, or the system is shutting down. */
    TB_SHUTDOWN_REQUESTED    /**< The program asked itself, with tb_shutdown_request(). */
} tb_shutdown_reason;

/** @brief What a function of this interface came to. */
typedef enum tb_shutdown_result
{
    TB_SHUTDOWN_OK,        /**< Done. */
    TB_SHUTDOWN_NO_MEMORY, /**< A native resource ran out: a descriptor, a thread. */
    TB_SHUTDOWN_TOO_MANY,  /**< #TB_SHUTDOWN_LISTENER_LIMIT listeners are listening already. */
    TB_SHUTDOWN_OS_ERROR   /**< The system refused to give the program its requests. */
} tb_shutdown_result;

/** @brief As a time for tb_shutdown_wait(): wait until a request comes. */
#define TB_SHUTDOWN_WAIT_FOREVER UINT64_MAX

/** @brief The most listeners that listen at one time. */
#define TB_SHUTDOWN_LISTENER_LIMIT 8

/** @brief How long the control handler holds its thread on Windows after a
 * console is closed, a user logs off or the system shuts down, for the
 * program to stop in: under the five seconds the system allows. */
#define TB_SHUTDOWN_WINDOWS_GRACE_MILLISECONDS 4000

/**
 * @brief Hears of a request, as it is delivered.
 *
 * It runs on a thread that is none of the program's own, never in a signal's
 * handler, so it may lock, allocate and log. It must not call
 * tb_shutdown_acquire(), tb_shutdown_release(), tb_shutdown_listen() or
 * tb_shutdown_unlisten(), which wait for it to return.
 *
 * @param reason What asked; never #TB_SHUTDOWN_NONE.
 * @param context What was given to tb_shutdown_listen().
 */
typedef void tb_shutdown_listener(tb_shutdown_reason reason, void *context);

/**
 * @brief Begin to be told of requests to stop, in place of being ended by
 * them. Primitive.
 *
 * The interface is counted: each call is matched by one tb_shutdown_release(),
 * so that a library and the program that uses it may each hold it. The first
 * holder installs the handlers and forgets every earlier request, limit and
 * listener; later holders change nothing.
 *
 * @return TB_SHUTDOWN_OK, with the interface held. On any other result it is
 * not held, nothing was changed, and requests end the process as before:
 * TB_SHUTDOWN_NO_MEMORY when the process has no descriptor or thread left,
 * TB_SHUTDOWN_OS_ERROR when the system refused a handler.
 * @par Threading Thread-safe.
 */
TB_API tb_shutdown_result tb_shutdown_acquire(void);

/**
 * @brief Give the interface up. Primitive. The last holder puts back the
 * handlers that tb_shutdown_acquire() replaced, unless another has replaced
 * them since, and stops the interface's thread; requests then end the
 * process again.
 *
 * Releasing more often than acquiring is a contract violation.
 * @par Threading Thread-safe. Not to be called from a listener.
 */
TB_API void tb_shutdown_release(void);

/**
 * @brief Whether the program was asked to stop, and by what first.
 * Primitive: one atomic load, for a loop to ask every time round.
 * @return The reason of the first request since the interface was acquired
 * or tb_shutdown_clear() was called; #TB_SHUTDOWN_NONE, which is zero, when
 * there is none, or when the interface is not held.
 * @par Threading Thread-safe.
 */
TB_API tb_shutdown_reason tb_shutdown_requested(void);

/**
 * @brief How many requests have come since the interface was acquired or
 * tb_shutdown_clear() was called: a user who interrupts twice is counted
 * twice. Primitive.
 * @return The count; 0 when there is none.
 * @par Threading Thread-safe.
 */
TB_API size_t tb_shutdown_request_count(void);

/**
 * @brief Wait until the program is asked to stop, or for a time. Primitive:
 * what a daemon's main thread does while its workers work.
 * @param nanoseconds How long to wait at most: 0 to only ask, or
 * #TB_SHUTDOWN_WAIT_FOREVER.
 * @return As tb_shutdown_requested(): the reason once a request has come,
 * at once if one already had; #TB_SHUTDOWN_NONE when the time passed
 * without one.
 * @par Threading Thread-safe; any number of threads wait together, and a
 * request wakes them all. The interface must be held, and stay held while
 * a thread waits.
 */
TB_API tb_shutdown_reason tb_shutdown_wait(uint64_t nanoseconds);

/**
 * @brief Ask the program itself to stop, as though the system had: for a
 * program that stops itself from a command or a menu, and for tests.
 * Primitive.
 *
 * The request is recorded, the waiters are woken and the listeners are
 * called before this returns, on the calling thread. It counts toward
 * tb_shutdown_request_count(), and never toward the limit of
 * tb_shutdown_set_limit(): a program's own request is never given to the
 * system.
 *
 * @param reason What to record; not #TB_SHUTDOWN_NONE. A test passes the
 * reason whose handling it checks.
 * @par Threading Thread-safe. The interface must be held. Not to be called
 * from a listener.
 */
TB_API void tb_shutdown_request(tb_shutdown_reason reason);

/**
 * @brief Forget every request so far, for a program that heard one and goes
 * on: one that reads its configuration again on a hang-up, or asks its user
 * whether to quit. Primitive.
 *
 * tb_shutdown_requested() is #TB_SHUTDOWN_NONE and the count is 0 again,
 * until the next request. A request that comes while this runs is either
 * forgotten with the others or kept: a program that must miss none asks
 * tb_shutdown_requested() once more after it.
 * @par Threading Thread-safe. The interface must be held.
 */
TB_API void tb_shutdown_clear(void);

/**
 * @brief Say how many requests of the system's are taken before one is
 * given back to it. Primitive.
 *
 * With a limit of 1, the first Ctrl+C asks the program to stop and the
 * second ends it where it stands, as it would have without this interface:
 * the way out of a program that is stuck. A request given back goes to the
 * handler that was there before the interface was acquired.
 *
 * @param requests The limit; 0, which it is when the interface is first
 * acquired, for none: every request is taken.
 * @par Threading Thread-safe. The interface must be held.
 */
TB_API void tb_shutdown_set_limit(size_t requests);

/**
 * @brief Have a function called for each request as it is delivered.
 * Primitive: how a request reaches what cannot ask or wait, such as a
 * cancellation token (tb_cancel_create_for_shutdown()).
 *
 * A request that came before the listener was added is not told to it: ask
 * tb_shutdown_requested() after adding it.
 *
 * @param listener Required. @param context Given to it; borrowed until
 * tb_shutdown_unlisten(), or until the last holder releases the interface.
 * @return TB_SHUTDOWN_OK; or TB_SHUTDOWN_TOO_MANY with nothing added.
 * @par Threading Thread-safe. The interface must be held. Not to be called
 * from a listener.
 */
TB_API tb_shutdown_result tb_shutdown_listen(tb_shutdown_listener *listener, void *context);

/**
 * @brief Stop a function from being called. Primitive. When this returns
 * the listener is not running and will not run again.
 * @param listener Required. @param context As given to tb_shutdown_listen();
 * the pair that was added is the pair removed. A pair that is not listening
 * is accepted, and nothing happens.
 * @par Threading Thread-safe. Not to be called from a listener.
 */
TB_API void tb_shutdown_unlisten(tb_shutdown_listener *listener, void *context);

/**
 * @brief Name a reason, for a log or a message: "interrupted", "terminated".
 * @param reason Any value; one that is no reason is named "unknown reason".
 * @return A string with static storage duration; never NULL.
 * @par Threading Thread-safe.
 */
TB_API const char *tb_shutdown_reason_name(tb_shutdown_reason reason);

/**
 * @brief Name a result, for a log or a message: "out of memory".
 * @param result Any value; one that is no result is named "unknown result".
 * @return A string with static storage duration; never NULL.
 * @par Threading Thread-safe.
 */
TB_API const char *tb_shutdown_result_name(tb_shutdown_result result);

#endif
