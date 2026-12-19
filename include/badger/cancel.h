/** @file cancel.h
 * @brief Cancellation tokens: how work that takes long is told to stop, by
 * whoever started it, from any thread.
 *
 * A token is made by whoever may want the work stopped, and given to the
 * work. The work asks the token as it goes, between one piece and the next,
 * and stops when it is cancelled; a thread with nothing to do waits on it.
 * Cancelling tells; it interrupts nothing, so work stops only where it asks.
 *
 * @code
 * tb_cancel *token = tb_cancel_create(NULL);
 * ...on another thread, when the user presses Cancel...
 * (void)tb_cancel_request(token, TB_CANCEL_REQUESTED);
 * ...in the work...
 * while (!tb_cancel_is_cancelled(token))
 * {
 *     ...one piece of work...
 * }
 * tb_cancel_destroy(token);
 * @endcode
 *
 * **Tokens nest.** A token made with a parent is cancelled when its parent
 * is, with its parent's reason, and may also be cancelled alone: a program
 * has one token that its shutdown cancels, and makes a child of it for each
 * operation a user may cancel by itself.
 *
 * **A null token is one that is never cancelled.** Every function that
 * asks a token accepts NULL, so that work with an optional token asks
 * without checking for one.
 *
 * **What takes a token.** tb_stream_copy_with() (badger/stream.h) stops a
 * copy between two blocks. A caller's own loops ask
 * tb_cancel_is_cancelled(), which is one atomic load.
 *
 * **The layers.** Everything here is the primitive layer, but
 * tb_cancel_create_for_shutdown(), which is the productivity layer: it holds
 * the shutdown interface (badger/shutdown.h), listens to it, and cancels its
 * token when the program is asked to stop, as a command-line program is
 * expected to. A caller that wants another policy makes a token with
 * tb_cancel_create() and cancels it from a listener of its own
 * (tb_shutdown_listen()).
 *
 * @par Threading
 * Thread-safe: a token is asked, waited on and cancelled from any number of
 * threads at once. Making a child and destroying it are thread-safe with
 * every use of its parent. Destroying a token must not race any other use
 * of that token.
 */
#ifndef TB_CANCEL_H
#define TB_CANCEL_H

#include "badger/allocator.h"
#include "badger/api.h"
#include "badger/shutdown.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** @brief A cancellation token. Made by tb_cancel_create() or
 * tb_cancel_create_for_shutdown(); owned by its maker; released with
 * tb_cancel_destroy(). */
typedef struct tb_cancel tb_cancel;

/** @brief Why a token was cancelled. An application's own reasons are the
 * values from #TB_CANCEL_APPLICATION up. */
typedef enum tb_cancel_reason
{
    TB_CANCEL_NONE,      /**< It is not cancelled. */
    TB_CANCEL_REQUESTED, /**< Whoever holds the token asked: a user pressed Cancel. */
    TB_CANCEL_SHUTDOWN,  /**< The program was asked to stop. */
    TB_CANCEL_TIMEOUT,   /**< The work ran out of the time it was given. */
    TB_CANCEL_FAILED,    /**< Other work it is part of failed: its result is not wanted. */
    /** The first of an application's own reasons: `TB_CANCEL_APPLICATION + 1`
     * and so on are its to define. */
    TB_CANCEL_APPLICATION = 0x100
} tb_cancel_reason;

/** @brief As a time for tb_cancel_wait(): wait until the token is cancelled. */
#define TB_CANCEL_WAIT_FOREVER UINT64_MAX

/** @brief How to make a token. Zero-initialize with #TB_CANCEL_OPTIONS_INIT;
 * every member's zero is a sound choice. */
typedef struct tb_cancel_options
{
    /** Where the token's memory comes from; NULL for the heap. Copied; its
     * context must outlive the token. */
    const tb_allocator *allocator;
    /** A token whose cancelling cancels this one; NULL for none. Borrowed:
     * it must outlive this token. */
    tb_cancel *parent;
} tb_cancel_options;

/** @brief Options before they are set: the heap, and no parent. */
#define TB_CANCEL_OPTIONS_INIT {NULL, NULL}

/**
 * @brief Make a token that is not cancelled. Primitive.
 * @param options NULL for #TB_CANCEL_OPTIONS_INIT. Copied. A token made
 * with a parent that is cancelled already is made cancelled, with the
 * parent's reason.
 * @return The token; never NULL (running out of memory ends the process, as
 * allocation does). The caller owns it and releases it with
 * tb_cancel_destroy(), before its parent if it has one.
 * @par Threading Thread-safe.
 */
TB_API tb_cancel *tb_cancel_create(const tb_cancel_options *options);

/**
 * @brief Release a token. Primitive. A token made by
 * tb_cancel_create_for_shutdown() stops listening and gives up the shutdown
 * interface first.
 *
 * A token is destroyed after every token made from it, and when no thread
 * waits on it or asks it any more: either is a contract violation otherwise.
 *
 * @param token A token, or NULL to do nothing.
 * @par Threading Must not race any other use of the token; thread-safe with
 * uses of its parent.
 */
TB_API void tb_cancel_destroy(tb_cancel *token);

/**
 * @brief Cancel a token, and every token made from it. Primitive.
 *
 * The first reason is kept: cancelling a cancelled token changes nothing.
 * Threads waiting on the token or on one made from it are woken before this
 * returns.
 *
 * @param token Required. @param reason Why; not #TB_CANCEL_NONE.
 * @return true when this call cancelled the token; false when it was
 * cancelled already.
 * @par Threading Thread-safe.
 */
TB_API bool tb_cancel_request(tb_cancel *token, tb_cancel_reason reason);

/**
 * @brief Whether a token is cancelled. Primitive: one atomic load, cheap
 * enough to ask every time round a loop.
 * @param token A token, or NULL, which is never cancelled.
 * @return Whether it is cancelled.
 * @par Threading Thread-safe.
 */
TB_API bool tb_cancel_is_cancelled(const tb_cancel *token);

/**
 * @brief Why a token was cancelled. Primitive.
 * @param token A token, or NULL.
 * @return The reason it was first cancelled with; #TB_CANCEL_NONE when it
 * is not cancelled, or NULL.
 * @par Threading Thread-safe.
 */
TB_API tb_cancel_reason tb_cancel_reason_of(const tb_cancel *token);

/**
 * @brief Wait until a token is cancelled, or for a time. Primitive: how a
 * thread sleeps between pieces of work and still stops at once.
 * @param token Required.
 * @param nanoseconds How long to wait at most: 0 to only ask, or
 * #TB_CANCEL_WAIT_FOREVER.
 * @return true when the token is cancelled, at once if it already was;
 * false when the time passed and it is not.
 * @par Threading Thread-safe; any number of threads wait together.
 */
TB_API bool tb_cancel_wait(tb_cancel *token, uint64_t nanoseconds);

/** @brief As tb_cancel_shutdown_options::limit: take every request, and
 * never give one back to the system. */
#define TB_CANCEL_SHUTDOWN_NO_LIMIT SIZE_MAX

/** @brief How to make a token that a request to stop cancels. Zero-initialize
 * with #TB_CANCEL_SHUTDOWN_OPTIONS_INIT; every member's zero is what a
 * command-line program is expected to do. */
typedef struct tb_cancel_shutdown_options
{
    tb_cancel_options token; /**< As for tb_cancel_create(). */
    /** How many requests of the system's are taken before one ends the
     * process, as tb_shutdown_set_limit() says. 0 for the default, which is
     * 1: the first Ctrl+C cancels the token, and a second ends a program
     * that has not stopped. #TB_CANCEL_SHUTDOWN_NO_LIMIT takes them all. */
    size_t limit;
} tb_cancel_shutdown_options;

/** @brief Options before they are set: the heap, no parent, and a second
 * request ends the process. */
#define TB_CANCEL_SHUTDOWN_OPTIONS_INIT {TB_CANCEL_OPTIONS_INIT, 0}

/**
 * @brief Make a token that is cancelled, with #TB_CANCEL_SHUTDOWN, when the
 * program is asked to stop: by Ctrl+C, a request to terminate, a hang-up or
 * the end of a session. Productivity; built from tb_shutdown_acquire(),
 * tb_shutdown_set_limit(), tb_shutdown_listen() and tb_cancel_request(),
 * which a program with a policy of its own calls itself.
 *
 * The token holds the shutdown interface until it is destroyed. It sets the
 * interface's limit, which is the whole process's: the last token made
 * decides it. What asked is tb_shutdown_requested(). A program that was
 * asked to stop before the token was made gets it cancelled.
 *
 * @param options NULL for #TB_CANCEL_SHUTDOWN_OPTIONS_INIT. Copied.
 * @param[out] token Required; the token on TB_SHUTDOWN_OK, NULL otherwise.
 * The caller owns it and releases it with tb_cancel_destroy().
 * @return TB_SHUTDOWN_OK; or why the shutdown interface could not be held
 * or listened to, as tb_shutdown_acquire() and tb_shutdown_listen() report
 * it, with nothing held.
 * @par Threading Thread-safe.
 */
TB_API tb_shutdown_result tb_cancel_create_for_shutdown(const tb_cancel_shutdown_options *options,
                                                        tb_cancel **token);

/**
 * @brief Name a reason, for a log or a message: "cancelled", "timed out".
 * @param reason Any value; an application's own reasons are named
 * "application reason", and a value that is no reason "unknown reason".
 * @return A string with static storage duration; never NULL.
 * @par Threading Thread-safe.
 */
TB_API const char *tb_cancel_reason_name(tb_cancel_reason reason);

#endif
