/** @file log.h
 * @brief Logging on Python's model: named loggers in a hierarchy, numeric
 * levels with a registry of custom ones, and handlers with formats of their own.
 *
 * A **logger** is named with dots, like a module: `"badger.render"`,
 * `"app.net"`. tb_log_get() finds it, or makes it and every ancestor it
 * lacks; the same name always gives the same logger. The root logger is
 * named `""`, and is shown as `"root"`. A record goes to the handlers of its
 * logger, then to those of its parent and on up to the root, unless a logger
 * on the way has propagation turned off.
 *
 * A **level** is a number. The four defaults are DEBUG 10, INFO 20,
 * WARNING 30 and ERROR 40; TRACE 5 and FATAL 50 are registered beside them,
 * and a program registers levels of its own with tb_log_add_level(). A
 * logger passes a record whose level is at or above its effective level:
 * its own, or, when its own is TB_LOG_NOTSET, its nearest ancestor's. Each
 * handler then has a level of its own.
 *
 * A **handler** is a destination: standard error, standard output, a file
 * or a function. Each has a level and a format with fields in braces:
 * `{time}`, `{level}`, `{name}`, `{message}`, `{file}`, `{line}` and
 * `{thread}`. The default format is #TB_LOG_DEFAULT_FORMAT.
 *
 * With no configuration, the root logger is at DEBUG and has one console
 * handler. Debug, info, warning and anything below error go to standard
 * output. Error and above go to standard error:
 *
 * @code
 * tb_log *const log = tb_log_get("app.net");
 * tb_log_info(log, "connected to %s on port %u", host, port);
 * // [INFO] [app.net] connected to example.org on port 443
 *
 * tb_log_handler *file = NULL;
 * if (tb_log_handler_open_file("app.log", true, &file) == TB_LOG_OK)
 * {
 *     (void)tb_log_handler_set_format(file, "{time} {level} {name}: {message}");
 *     (void)tb_log_add_handler(tb_log_get(""), file);
 *     tb_log_handler_release(file); // the root holds it now
 * }
 * @endcode
 *
 * **Formatting.** Messages are formatted with badger/fmt.h, printf's
 * conversions, only after the level has passed, so a record that is filtered
 * costs one atomic read. Messages are UTF-8 of any length, without NUL.
 *
 * **Reentrancy.** A handler, a styler and a format conversion run inside
 * the logging machinery. A call from one of them back into this module, on
 * the same thread, returns #TB_LOG_REENTRANT (or NULL from tb_log_get()) and
 * does nothing, rather than deadlocking. They must return normally, not by
 * longjmp, and must not wait for another thread that logs. Logging is not
 * safe in a signal handler.
 *
 * @par Threading
 * Thread-safe, unless a function says otherwise. Any number of threads may
 * log, and configure loggers, handlers and levels, at the same time. One
 * process-wide lock is held while a record goes to its handlers, so each
 * handler receives whole records, one at a time, in the order they took the
 * lock; configuration changes take the same lock, and a record sees the
 * configuration either before a change or after it, never half of it. A
 * filtered record takes no lock. tb_log_shutdown() is externally
 * synchronized.
 */
#ifndef TB_LOG_H
#define TB_LOG_H
#include "badger/api.h"
#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/**
 * @brief A level: a number from 1 to #TB_LOG_LEVEL_MOST for a record, and
 * also #TB_LOG_NOTSET or #TB_LOG_OFF for a threshold.
 */
typedef int tb_log_level;

/** @brief The levels the engine registers; a program adds more. */
enum
{
    TB_LOG_NOTSET = 0,   /**< A logger's threshold only: use the parent's. */
    TB_LOG_TRACE = 5,    /**< Detail for following the program step by step. */
    TB_LOG_DEBUG = 10,   /**< Diagnostics for a developer. */
    TB_LOG_INFO = 20,    /**< Ordinary progress. */
    TB_LOG_WARNING = 30, /**< A problem the program recovered from. */
    TB_LOG_ERROR = 40,   /**< An operation failed. */
    TB_LOG_FATAL = 50,   /**< The program cannot go on; it labels the record and never aborts. */
    TB_LOG_LEVEL_MOST = 999, /**< The highest level a record may have. */
    TB_LOG_OFF = 1000        /**< A threshold only: passes nothing. */
};

/** @brief Result of a logging operation. */
typedef enum tb_log_result
{
    TB_LOG_OK,        /**< Done; for a record, every handler that took it accepted it. */
    TB_LOG_FILTERED,  /**< The record's level is below its logger's; nothing was formatted. */
    TB_LOG_INVALID,   /**< A malformed name, level, format, or message that is not UTF-8. */
    TB_LOG_IO,        /**< A handler failed to write or flush; the others still ran. */
    TB_LOG_REENTRANT, /**< Called from a handler, styler or conversion; nothing done. */
    TB_LOG_TOO_LARGE, /**< A logger's handlers or the level registry are full. */
    TB_LOG_OS_ERROR   /**< The system could not open a handler's file. */
} tb_log_result;

/** @brief The longest logger name, in bytes. */
#define TB_LOG_NAME_MOST 255
/** @brief The longest level name, in bytes. */
#define TB_LOG_LEVEL_NAME_MOST 31
/** @brief How many levels a program may register, beyond the engine's six. */
#define TB_LOG_CUSTOM_LEVEL_MOST 32
/** @brief How many handlers one logger may have. */
#define TB_LOG_HANDLER_MOST 8
/** @brief The format a new handler has: `[INFO] [app.net] connected`. */
#define TB_LOG_DEFAULT_FORMAT "[{level}] [{name}] {message}"

/**
 * @brief One record, borrowed by a handler for the duration of its call.
 *
 * Every string is UTF-8, terminated, and valid only during the call.
 */
typedef struct tb_log_record
{
    tb_log_level level;     /**< 1 to #TB_LOG_LEVEL_MOST. */
    const char *level_name; /**< Its registered name, or `"LEVEL 25"`; never NULL. */
    const char *name;       /**< The logger's name; `"root"` for the root. */
    const char *message;    /**< The message, terminated. */
    size_t length;          /**< Bytes of the message, without the terminator. */
    const char *file;       /**< Source file of the call, or `""` when unknown. */
    int line;               /**< Source line of the call, or 0 when unknown. */
    uint64_t thread;        /**< tb_thread_current_id() of the thread that logged. */
    int64_t seconds;        /**< When it was logged: UTC seconds since 1970. */
    int32_t nanoseconds;    /**< The fraction of that second, 0 to 999999999. */
} tb_log_record;

/** @brief A logger; it lives until tb_log_shutdown(). */
typedef struct tb_log tb_log;

/** @brief A destination for records; reference-counted. */
typedef struct tb_log_handler tb_log_handler;

/**
 * @brief Receive one record, for a handler made by tb_log_handler_create().
 * @param context The pointer given when the handler was made.
 * @param record Borrowed for this call only.
 * @param text The record in the handler's format, with its styling, and a
 * final `"\n"`; terminated; borrowed for this call only.
 * @param length Bytes of `text`, without the terminator.
 * @return false when the record could not be written.
 */
typedef bool tb_log_handler_write(void *context, const tb_log_record *record, const char *text,
                                  size_t length);

/** @brief Deliver what a function handler holds back; false on failure. */
typedef bool tb_log_handler_flush_function(void *context);

/**
 * @brief Choose the text around a record's `{level}`, in place of the color
 * that a standard stream handler gives it.
 *
 * Called for each record, under the logging lock, by the handler that has
 * it. Set both to `""` for no style. The strings must outlive the call.
 * @param context The pointer given to tb_log_handler_set_styler().
 * @param level The record's level.
 * @param[out] before Written before the level's name; starts as `""`.
 * @param[out] after Written after it; starts as `""`.
 */
typedef void tb_log_styler(void *context, tb_log_level level, const char **before,
                           const char **after);

/* -------------------------------------------------------------------------
 * Loggers.
 * ------------------------------------------------------------------------- */

/**
 * @brief Find the logger of a name, making it and its ancestors if needed.
 * @param name Required: `""` for the root, or parts joined by dots, each
 * part one or more bytes of UTF-8 with no dot, at most #TB_LOG_NAME_MOST
 * bytes in all: `"app"`, `"app.net"`.
 * @return The logger, the same one for every call with the same name until
 * tb_log_shutdown(); NULL for a malformed name, or when called from a handler.
 * A new logger has level #TB_LOG_NOTSET, no handlers, and propagates.
 */
TB_API tb_log *tb_log_get(const char *name);

/** @brief The logger's whole name, `"root"` for the root; lives as long as it. */
TB_API const char *tb_log_name(const tb_log *log);

/**
 * @brief Set a logger's own threshold.
 * @param log Required.
 * @param level 1 to #TB_LOG_LEVEL_MOST, #TB_LOG_NOTSET to follow the parent
 * (for the root: pass everything), or #TB_LOG_OFF to pass nothing.
 * @return OK, INVALID for any other level, or REENTRANT.
 */
TB_API tb_log_result tb_log_set_level(tb_log *log, tb_log_level level);

/** @brief The logger's own threshold, as set; #TB_LOG_NOTSET when it follows its parent. */
TB_API tb_log_level tb_log_level_of(tb_log *log);

/** @brief The threshold that applies: the logger's own, or its nearest ancestor's. */
TB_API tb_log_level tb_log_effective_level(const tb_log *log);

/**
 * @brief Whether a record of a level would pass the logger's threshold.
 *
 * Use it to skip work that only a record needs. It takes no lock.
 * @param log Required.
 * @param level The level to ask about.
 * @return true when `level` is 1 to #TB_LOG_LEVEL_MOST and at least the
 * effective level.
 */
TB_API bool tb_log_is_enabled(const tb_log *log, tb_log_level level);

/** @brief Turn propagation to the parent's handlers on or off; OK or REENTRANT. */
TB_API tb_log_result tb_log_set_propagate(tb_log *log, bool propagate);

/** @brief Whether the logger's records go on to its parent. The root's never do. */
TB_API bool tb_log_propagates(tb_log *log);

/**
 * @brief Attach a handler to a logger, which keeps a reference to it.
 * @param log Required.
 * @param handler Required. Attaching one that is attached already does nothing.
 * @return OK, TOO_LARGE when the logger has #TB_LOG_HANDLER_MOST, or REENTRANT.
 */
TB_API tb_log_result tb_log_add_handler(tb_log *log, tb_log_handler *handler);

/**
 * @brief Detach a handler, dropping the logger's reference to it.
 * @return OK, also when it was not attached, or REENTRANT. A handler with no
 * reference left is flushed and freed before this returns.
 */
TB_API tb_log_result tb_log_remove_handler(tb_log *log, tb_log_handler *handler);

/** @brief Detach every handler of a logger, as tb_log_remove_handler() does each. */
TB_API tb_log_result tb_log_clear_handlers(tb_log *log);

/** @brief How many handlers the logger itself has, not counting its ancestors'. */
TB_API size_t tb_log_handler_count(tb_log *log);

/* -------------------------------------------------------------------------
 * Writing records.
 * ------------------------------------------------------------------------- */

/**
 * @brief Format a message and give it to the logger's handlers and its
 * ancestors'.
 *
 * Call it through a macro, tb_log_info() and its peers, which give the file
 * and line.
 * @param log Required.
 * @param level 1 to #TB_LOG_LEVEL_MOST, registered or not.
 * @param file Source file, or NULL when unknown; borrowed for the call.
 * @param line Source line, or 0.
 * @param format Required badger/fmt.h format: a trusted program string.
 * @param ... One argument for each conversion.
 * @return OK; FILTERED below the threshold, with nothing formatted; INVALID
 * for a level out of range or a message that is not UTF-8 or holds a NUL;
 * IO when a handler failed, after every other handler ran, the failure
 * counted and reported (tb_log_handler_failures()); REENTRANT.
 * A record that passes the threshold but no handler's level is OK.
 */
TB_API tb_log_result tb_log_format(tb_log *log, tb_log_level level, const char *file, int line,
                                   const char *format, ...);

/** @brief tb_log_format() with a `va_list`, which is left as it was. Same contracts. */
TB_API tb_log_result tb_log_vformat(tb_log *log, tb_log_level level, const char *file, int line,
                                    const char *format, va_list arguments);

/**
 * @brief Give a message of known bytes, not a format, to the handlers.
 *
 * For a message that is text already, such as one from a script.
 * @param message Borrowed bytes, NULL only when `length` is 0.
 * @param length Bytes of the message.
 * @return As tb_log_format().
 */
TB_API tb_log_result tb_log_write(tb_log *log, tb_log_level level, const char *file, int line,
                                  const char *message, size_t length);

/** @brief Log at DEBUG, with the caller's file and line: `tb_log_debug(log, "%d", n)`. */
#define tb_log_debug(log, ...) tb_log_format((log), TB_LOG_DEBUG, __FILE__, __LINE__, __VA_ARGS__)
/** @brief Log at INFO, with the caller's file and line. */
#define tb_log_info(log, ...) tb_log_format((log), TB_LOG_INFO, __FILE__, __LINE__, __VA_ARGS__)
/** @brief Log at WARNING, with the caller's file and line. */
#define tb_log_warning(log, ...)                                                                   \
    tb_log_format((log), TB_LOG_WARNING, __FILE__, __LINE__, __VA_ARGS__)
/** @brief Log at ERROR, with the caller's file and line. */
#define tb_log_error(log, ...) tb_log_format((log), TB_LOG_ERROR, __FILE__, __LINE__, __VA_ARGS__)
/** @brief Log at any level, TRACE, FATAL or one of the program's own:
 * `tb_log_log(log, TB_LOG_TRACE, "%d", n)`. */
#define tb_log_log(log, level, ...) tb_log_format((log), (level), __FILE__, __LINE__, __VA_ARGS__)

/* -------------------------------------------------------------------------
 * Levels.
 * ------------------------------------------------------------------------- */

/**
 * @brief Register a level of the program's own, as Python's addLevelName.
 * @param level 1 to #TB_LOG_LEVEL_MOST.
 * @param name Required: an upper-case letter, then upper-case letters, digits
 * and underscores, at most #TB_LOG_LEVEL_NAME_MOST bytes: `"AUDIT"`.
 * @return OK, also when the same pair is registered already; INVALID for a
 * malformed name or level, or a level or name registered with another;
 * TOO_LARGE past #TB_LOG_CUSTOM_LEVEL_MOST; REENTRANT.
 */
TB_API tb_log_result tb_log_add_level(tb_log_level level, const char *name);

/**
 * @brief The registered name of a level.
 * @return `"INFO"`, `"AUDIT"`, or NULL for a level with no name. The string
 * lives until tb_log_shutdown().
 */
TB_API const char *tb_log_level_name(tb_log_level level);

/**
 * @brief The level registered with a name.
 * @param name Required; matched exactly: `"WARNING"`.
 * @param[out] level Required; written only on success.
 * @return true when the name is registered.
 */
TB_API bool tb_log_level_named(const char *name, tb_log_level *level);

/* -------------------------------------------------------------------------
 * Handlers.
 * ------------------------------------------------------------------------- */

/**
 * @brief Make a handler that writes a console record to the stream its level
 * calls for.
 *
 * A level below #TB_LOG_ERROR (debug, info, warning, trace, and a custom
 * level under error) goes to standard output. #TB_LOG_ERROR and above,
 * including fatal, go to standard error. Each record is one line, flushed.
 * `{level}` is colored for the stream that receives it.
 * @return A handler at level #TB_LOG_NOTSET with #TB_LOG_DEFAULT_FORMAT and
 * no styler; the caller holds one reference. Never NULL.
 */
TB_API tb_log_handler *tb_log_handler_create_console(void);

/**
 * @brief Make a handler that writes to standard error, a line at a time.
 *
 * Each record is written in one piece and flushed. Writers to standard error
 * outside this module may come between records, never within one. Its
 * `{level}` is colored as the console color policy decides for standard
 * error (badger/color.h, tb_color_enabled()): ERROR and above red, WARNING
 * and above yellow, INFO and above plain, and below it dim; a styler set on
 * the handler replaces that.
 * @return A handler at level #TB_LOG_NOTSET with #TB_LOG_DEFAULT_FORMAT and
 * no styler; the caller holds one reference. Never NULL.
 */
TB_API tb_log_handler *tb_log_handler_create_stderr(void);

/** @brief Make a handler that writes to standard output, as the stderr one does,
 * colored as the policy decides for standard output. */
TB_API tb_log_handler *tb_log_handler_create_stdout(void);

/**
 * @brief Make a handler that writes to a file it opens, and closes when freed.
 * @param path Required UTF-8 path.
 * @param append true to write after what the file holds; false to empty it.
 * Either way a missing file is made.
 * @param[out] handler Required; the handler, with one reference for the
 * caller; NULL on failure.
 * @return OK, or OS_ERROR when the file cannot be opened. Each record is
 * flushed as it is written.
 */
TB_API tb_log_result tb_log_handler_open_file(const char *path, bool append,
                                              tb_log_handler **handler);

/**
 * @brief Make a handler that calls a function with each record.
 * @param write Required.
 * @param flush Optional; NULL when there is nothing to flush.
 * @param context Given to both; borrowed until the handler is freed, which
 * is when its last reference is released.
 * @return The handler, with one reference for the caller. Never NULL.
 */
TB_API tb_log_handler *tb_log_handler_create(tb_log_handler_write *write,
                                             tb_log_handler_flush_function *flush, void *context);

/**
 * @brief Drop the caller's reference to a handler.
 *
 * The handler is flushed and freed when no logger holds it either. To free
 * one at a known moment, remove it from its loggers, then release it.
 * @param handler NULL does nothing.
 */
TB_API void tb_log_handler_release(tb_log_handler *handler);

/** @brief Set a handler's threshold: #TB_LOG_NOTSET passes everything its logger
 * passes. OK, INVALID for a level as tb_log_set_level() names it, or REENTRANT. */
TB_API tb_log_result tb_log_handler_set_level(tb_log_handler *handler, tb_log_level level);

/** @brief A handler's threshold. */
TB_API tb_log_level tb_log_handler_level(tb_log_handler *handler);

/**
 * @brief Set a handler's format, which it copies.
 * @param handler Required.
 * @param format Required UTF-8: text and fields in braces, `{time}`, `{level}`,
 * `{name}`, `{message}`, `{file}`, `{line}` and `{thread}`; `{{` and `}}` are
 * single braces. `{time}` is UTC, `2026-12-01T09:30:05.123Z`; `{file}` is the
 * file's name without its directories.
 * @return OK, INVALID for an unknown field, an unmatched brace or text that
 * is not UTF-8, or REENTRANT.
 */
TB_API tb_log_result tb_log_handler_set_format(tb_log_handler *handler, const char *format);

/**
 * @brief Copy a handler's format into a buffer.
 * @return The format's length; it fit when that is less than `capacity`,
 * and the buffer is always terminated when `capacity` is not 0.
 */
TB_API size_t tb_log_handler_format(tb_log_handler *handler, char *buffer, size_t capacity);

/**
 * @brief Set the function that styles a handler's `{level}`.
 *
 * It replaces the color a standard stream handler gives the level: a styler
 * that leaves both strings `""` makes one plain whatever the policy says.
 * @param styler NULL for none, which gives a standard stream handler its
 * color back.
 * @param context Given to it; borrowed until it is replaced or the handler freed.
 * @return OK or REENTRANT.
 */
TB_API tb_log_result tb_log_handler_set_styler(tb_log_handler *handler, tb_log_styler *styler,
                                               void *context);

/** @brief Flush a handler now. OK, IO, or REENTRANT; a failure is counted
 * and reported as a failed write is (tb_log_handler_failures()). */
TB_API tb_log_result tb_log_handler_flush(tb_log_handler *handler);

/**
 * @brief How many times a handler has failed to write a record or to flush.
 *
 * A failure never stops logging: the record still goes to every other
 * handler, the call returns #TB_LOG_IO, and the handler is tried again with
 * the next record, as Python's logging does. Each failure is counted here,
 * and the first is said on standard error, written straight to the stream
 * and not through a logger; after it, one line at most every 10 seconds for
 * each handler, so that a dead disk does not flood the console.
 * @param handler Required.
 * @return The failures since the handler was made.
 */
TB_API size_t tb_log_handler_failures(tb_log_handler *handler);

/* -------------------------------------------------------------------------
 * Formats and the whole module.
 * ------------------------------------------------------------------------- */

/** @brief Whether a format is one tb_log_handler_set_format() accepts. */
TB_API bool tb_log_format_is_valid(const char *format);

/**
 * @brief Write a record in a format, as a handler does, with no styling and
 * no final newline.
 * @param format Required; valid, as tb_log_format_is_valid() says.
 * @param record Required.
 * @param buffer Receives the text, terminated; NULL only when `capacity` is 0.
 * @param capacity Bytes of `buffer`.
 * @return The text's whole length; it fit when that is less than `capacity`.
 */
TB_API size_t tb_log_format_record(const char *format, const tb_log_record *record, char *buffer,
                                   size_t capacity);

/**
 * @brief Flush every handler, free every logger, and put the module back as
 * it started: the root at DEBUG with its standard error handler, and only
 * the engine's levels.
 *
 * Every tb_log pointer and level name is invalid after it. A handler that
 * its creator still holds is detached and flushed, not freed.
 * @return OK, or IO when a flush failed.
 * @par Threading Externally synchronized: no other thread may use the module.
 */
TB_API tb_log_result tb_log_shutdown(void);

/** @brief Name a result, for a message: "filtered", "handler failed".
 * @param result Any value; one that is no result is named "unknown result".
 * @return A string with static storage duration; never NULL. */
TB_API const char *tb_log_result_name(tb_log_result result);
#endif
