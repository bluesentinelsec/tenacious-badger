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
 * or a function. Each has a level, and a formatter that turns a record into
 * a line: text in a format with placeholders in braces, which is the
 * default (#TB_LOG_DEFAULT_FORMAT), one JSON object, or `key=value` pairs.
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
 * if (tb_log_handler_open_file("app.log", NULL, &file) == TB_LOG_OK)
 * {
 *     (void)tb_log_handler_set_format(file, "{time} {level} {name}: {message}");
 *     (void)tb_log_add_handler(tb_log_get(""), file);
 *     (void)tb_log_handler_release(file); // the root holds it now
 * }
 * @endcode
 *
 * A **field** is a key and a value that a record carries beside its
 * message, for a program that reads logs: text, an integer, a number or a
 * boolean. A call gives fields as an array and its count, and a logger
 * carries fields of its own (tb_log_set_fields()) that every record it and
 * its descendants emit has. Every formatter but the default format writes
 * them, and a function handler reads them from the record:
 *
 * @code
 * const tb_log_field fields[] = {tb_log_field_text("asset", path),
 *                                tb_log_field_unsigned("bytes", size)};
 * tb_log_info_fields(log, fields, 2, "cooked in %d ms", milliseconds);
 * // {"time":"2026-12-01T09:30:05.123Z","level":"INFO","name":"app.cook",...,
 * //  "message":"cooked in 12 ms","asset":"hero.png","bytes":88213}
 * @endcode
 *
 * **Two layers** (principle 10). The primitives do what they are told and
 * decide nothing: tb_log_write() sends bytes that are a message already,
 * with the place it was logged from and its fields, all given;
 * tb_log_handler_create() gives each record to a function;
 * tb_log_format_record(), tb_log_format_record_json() and
 * tb_log_format_record_logfmt() write a record into a buffer; and
 * tb_log_handler_rotate() rotates a file when told. The productivity layer
 * is built from them: tb_log_info() and its peers format a message and add
 * the caller's file and line; a new program's root logger already writes to
 * the console; a logger adds the fields it carries; a handler formats with
 * the formatter it was given; and a file handler rotates by itself at a
 * size. Each of those is an option, and the primitive under it is named in
 * its comment.
 *
 * **Formatting.** Messages are formatted with badger/fmt.h, printf's
 * conversions, only after the level has passed, so a record that is filtered
 * costs one atomic read. Messages are UTF-8 of any length, without NUL.
 *
 * **Reentrancy.** A handler, a styler, a formatter function and a format
 * conversion run inside the logging machinery. A call from one of them back into this module, on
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
    TB_LOG_INVALID,   /**< A malformed name, level, format, field, or message that is not UTF-8. */
    TB_LOG_IO,        /**< A handler failed to write, flush or rotate; the others still ran. */
    TB_LOG_REENTRANT, /**< Called from a handler, styler, formatter or conversion; nothing done. */
    TB_LOG_TOO_LARGE, /**< Too many handlers of a logger, levels, fields or kept files. */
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
/** @brief The format a new handler has: `[INFO] [app.net] connected`. It
 * writes no fields; #TB_LOG_FIELDS_FORMAT does. */
#define TB_LOG_DEFAULT_FORMAT "[{level}] [{name}] {message}"
/** @brief The default format with a record's fields after its message:
 * `[INFO] [app.net] connected host=example.org port=443`. */
#define TB_LOG_FIELDS_FORMAT "[{level}] [{name}] {message}{fields}"
/** @brief How many fields one call may give, and one logger may carry. */
#define TB_LOG_FIELD_MOST 32
/** @brief The longest key of a field, in bytes. */
#define TB_LOG_FIELD_KEY_MOST 63
/** @brief The most rotated files a file handler may keep. */
#define TB_LOG_KEPT_FILES_MOST 999

/** @brief What a field's value is. */
typedef enum tb_log_field_type
{
    TB_LOG_FIELD_TEXT,     /**< Bytes, UTF-8 where they are text. */
    TB_LOG_FIELD_INTEGER,  /**< A signed whole number. */
    TB_LOG_FIELD_UNSIGNED, /**< An unsigned whole number: a size, a count, an id. */
    TB_LOG_FIELD_NUMBER,   /**< A real number. */
    TB_LOG_FIELD_BOOLEAN   /**< True or false. */
} tb_log_field_type;

/**
 * @brief A key and a value that a record carries beside its message.
 *
 * `type` names the member of the anonymous union that is read. Make one
 * with tb_log_field_text() and its peers, or fill it in: the structure is
 * the whole of it, so that any language fills one.
 *
 * **The key** is 1 to #TB_LOG_FIELD_KEY_MOST bytes: a letter or an
 * underscore, then letters, digits, underscores, dots and hyphens, all
 * ASCII, so that every formatter writes it as it is. It is none of the names
 * a record's own parts have, which the formatters use: `time`, `level`,
 * `name`, `message`, `file`, `line` and `thread`.
 *
 * **Text is data**, and is not checked: any bytes, a NUL among them. A
 * formatter writes U+FFFD in place of each byte that is not part of
 * well-formed UTF-8, and a function handler is given the bytes as they are.
 *
 * **Lifetime.** A field given to a call is borrowed, its key and its text
 * with it, until the call returns. tb_log_set_fields() copies what it is
 * given.
 */
typedef struct tb_log_field
{
    const char *key;        /**< Required; terminated. */
    tb_log_field_type type; /**< Which member of the union holds the value. */
    union {
        const char *text;          /**< #TB_LOG_FIELD_TEXT: `length` bytes; NULL only at 0. */
        int64_t integer;           /**< #TB_LOG_FIELD_INTEGER. */
        uint64_t unsigned_integer; /**< #TB_LOG_FIELD_UNSIGNED. */
        double number;             /**< #TB_LOG_FIELD_NUMBER; any value, infinities and NaN too. */
        bool boolean;              /**< #TB_LOG_FIELD_BOOLEAN. */
    };
    size_t length; /**< Bytes of `text`; 0 for every other type. */
} tb_log_field;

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
    /** The record's fields, each key once: those its logger's ancestors
     * carry, the root's first, then its logger's, then the call's. Where a
     * key was given more than once, the last given is the one here. NULL
     * only when `field_count` is 0. A field's key is terminated and its text
     * is not; both are valid only during the call. */
    const tb_log_field *fields;
    size_t field_count; /**< How many fields there are. */
} tb_log_record;

/** @brief A logger; it lives until tb_log_shutdown(). */
typedef struct tb_log tb_log;

/** @brief A destination for records; reference-counted. */
typedef struct tb_log_handler tb_log_handler;

/**
 * @brief Receive one record, for a handler made by tb_log_handler_create().
 * @param context The pointer given when the handler was made.
 * @param record Borrowed for this call only; its fields are those of the
 * call and of the loggers that carry any.
 * @param text The record as the handler's formatter writes it, with its
 * styling, and a final `"\n"`; terminated; borrowed for this call only.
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

/** @brief How a handler turns a record into a line. */
typedef enum tb_log_formatter
{
    /** Text in the handler's format, with placeholders in braces; what a new
     * handler has. tb_log_format_record() is the primitive. */
    TB_LOG_FORMATTER_TEXT,
    /** One JSON object on a line; tb_log_format_record_json() is the primitive. */
    TB_LOG_FORMATTER_JSON,
    /** `key=value` pairs on a line; tb_log_format_record_logfmt() is the primitive. */
    TB_LOG_FORMATTER_LOGFMT,
    /** A function of the program's, set with tb_log_handler_set_formatter_function(). */
    TB_LOG_FORMATTER_FUNCTION
} tb_log_formatter;

/**
 * @brief Take a part of the line a formatter function is writing.
 * @param output The pointer the formatter function was given.
 * @param bytes Borrowed for the call; NULL only when `length` is 0.
 * @param length Bytes to add to the line.
 */
typedef void tb_log_sink(void *output, const char *bytes, size_t length);

/**
 * @brief Write one record as a line, for a handler given it with
 * tb_log_handler_set_formatter_function().
 *
 * Called for each record, under the logging lock, by the handler that has
 * it. It writes the line by calling `sink` any number of times, and writes
 * no final newline: the handler adds it. `sink` is a badger/fmt.h sink too,
 * so tb_fmt_write(sink, output, ...) formats into the line.
 * @param context The pointer given with the function.
 * @param record Borrowed for this call only.
 * @param sink Call it with `output` and the bytes of the line.
 * @param output Given to `sink`; valid for this call only.
 */
typedef void tb_log_formatter_function(void *context, const tb_log_record *record,
                                       tb_log_sink *sink, void *output);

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

/** @brief The logger's whole name, `"root"` for the root; lives as long as it.
 * @param log Required.
 * @return The name, the logger's: valid until tb_log_shutdown(). Never NULL. */
TB_API const char *tb_log_name(const tb_log *log);

/**
 * @brief Set a logger's own threshold.
 * @param log Required.
 * @param level 1 to #TB_LOG_LEVEL_MOST, #TB_LOG_NOTSET to follow the parent
 * (for the root: pass everything), or #TB_LOG_OFF to pass nothing.
 * @return OK, INVALID for any other level, or REENTRANT.
 */
TB_API tb_log_result tb_log_set_level(tb_log *log, tb_log_level level);

/** @brief The logger's own threshold, as set; #TB_LOG_NOTSET when it follows its parent.
 * @param log Required.
 * @return The threshold as set: 1 to #TB_LOG_LEVEL_MOST, #TB_LOG_NOTSET or #TB_LOG_OFF. */
TB_API tb_log_level tb_log_level_of(tb_log *log);

/** @brief The threshold that applies: the logger's own, or its nearest ancestor's.
 * @param log Required.
 * @return The threshold records are held to. It takes no lock. */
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

/** @brief Turn propagation to the parent's handlers on or off; OK or REENTRANT.
 * @param log Required.
 * @param propagate true to give the logger's records to its parent's handlers too; false to stop
 * them at this logger. The root has no parent, so it changes nothing there.
 * @return OK or REENTRANT. */
TB_API tb_log_result tb_log_set_propagate(tb_log *log, bool propagate);

/** @brief Whether the logger's records go on to its parent. The root's never do.
 * @param log Required.
 * @return true when they go on; false for the root, whatever was set. */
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
 * @param log Required.
 * @param handler Required.
 * @return OK, also when it was not attached; REENTRANT, with nothing detached. A handler with
 * no reference left is flushed and freed before this returns: IO when that last flush, or the
 * closing of its file, failed. The handler is detached and freed all the same, and the failure
 * is said on standard error as a failed write is (tb_log_handler_failures()).
 */
TB_API tb_log_result tb_log_remove_handler(tb_log *log, tb_log_handler *handler);

/** @brief Detach every handler of a logger, as tb_log_remove_handler() does each.
 * @param log Required.
 * @return OK; REENTRANT, with nothing detached; IO when a handler that was freed failed its
 * last flush or the closing of its file. Every handler is detached all the same. */
TB_API tb_log_result tb_log_clear_handlers(tb_log *log);

/** @brief How many handlers the logger itself has, not counting its ancestors'.
 * @param log Required.
 * @return The count, 0 to #TB_LOG_HANDLER_MOST. */
TB_API size_t tb_log_handler_count(tb_log *log);

/**
 * @brief Set the fields a logger carries: every record it emits, and every
 * record a descendant of it emits, has them.
 *
 * Productivity layer: what a service says of itself once, such as its name
 * and its process, instead of at every call. The primitive is the fields
 * of a call, tb_log_write(), which a caller that wants no logger to add
 * anything gives itself.
 *
 * A record's fields are its logger's ancestors', the root's first, then
 * its logger's, then the call's; where a key is given more than once the
 * last given replaces the others, so a call overrides a logger, and a
 * logger its ancestors. They are set as a whole, so that a record sees the
 * fields before the change or after it, never some of each.
 * @param log Required.
 * @param fields The fields, which are copied, keys and text with them; NULL
 * only when `count` is 0. A key given twice keeps its last value.
 * @param count How many; 0 removes the logger's fields.
 * @return OK; INVALID or TOO_LARGE for fields tb_log_fields_check()
 * refuses; REENTRANT. The logger's fields are unchanged on failure.
 */
TB_API tb_log_result tb_log_set_fields(tb_log *log, const tb_log_field *fields, size_t count);

/** @brief How many fields the logger itself carries, not counting its ancestors'.
 * @param log Required.
 * @return The count, 0 to #TB_LOG_FIELD_MOST, each key once. */
TB_API size_t tb_log_field_count(tb_log *log);

/* -------------------------------------------------------------------------
 * Fields.
 * ------------------------------------------------------------------------- */

/**
 * @brief A field of text that is terminated.
 *
 * A shorthand for filling a #tb_log_field in, as its peers are; for bytes
 * with a length, fill the structure in.
 * @param key Required; borrowed, as the field says.
 * @param text Required, terminated; borrowed, not copied.
 * @return The field, which holds both pointers.
 */
TB_API tb_log_field tb_log_field_text(const char *key, const char *text);

/** @brief A field of a signed whole number; `key` is borrowed, as tb_log_field_text()'s is.
 * @param key The key, terminated; borrowed, not copied. Not checked here: tb_log_fields_check()
 * refuses a NULL or malformed one.
 * @param value Any value.
 * @return The field, by value; it holds `key`, not a copy of it. */
TB_API tb_log_field tb_log_field_integer(const char *key, int64_t value);

/** @brief A field of an unsigned whole number, such as a size; `key` is borrowed.
 * @param key The key, terminated; borrowed, not copied. Not checked here: tb_log_fields_check()
 * refuses a NULL or malformed one.
 * @param value Any value.
 * @return The field, by value; it holds `key`, not a copy of it. */
TB_API tb_log_field tb_log_field_unsigned(const char *key, uint64_t value);

/** @brief A field of a real number, of any value; `key` is borrowed.
 * @param key The key, terminated; borrowed, not copied. Not checked here: tb_log_fields_check()
 * refuses a NULL or malformed one.
 * @param value Any value, an infinity or NaN too.
 * @return The field, by value; it holds `key`, not a copy of it. */
TB_API tb_log_field tb_log_field_number(const char *key, double value);

/** @brief A field of true or false; `key` is borrowed.
 * @param key The key, terminated; borrowed, not copied. Not checked here: tb_log_fields_check()
 * refuses a NULL or malformed one.
 * @param value true or false.
 * @return The field, by value; it holds `key`, not a copy of it. */
TB_API tb_log_field tb_log_field_boolean(const char *key, bool value);

/**
 * @brief Whether fields are ones a call or a logger accepts.
 * @param fields The fields; NULL only when `count` is 0.
 * @param count How many.
 * @return OK; INVALID for a key that is NULL, malformed or one of a
 * record's own names, a type that is none, or text that is NULL with a
 * length; TOO_LARGE past #TB_LOG_FIELD_MOST.
 */
TB_API tb_log_result tb_log_fields_check(const tb_log_field *fields, size_t count);

/* -------------------------------------------------------------------------
 * Writing records.
 * ------------------------------------------------------------------------- */

/**
 * @brief Format a message and give it, with its fields, to the logger's
 * handlers and its ancestors'.
 *
 * Call it through a macro: tb_log_info() and its peers give the file and
 * line and no fields, and tb_log_info_fields() and its peers give fields
 * too. It formats, then does what tb_log_write() does, which is the
 * primitive for a message that is text already.
 * @param log Required.
 * @param level 1 to #TB_LOG_LEVEL_MOST, registered or not.
 * @param file Source file, or NULL when unknown; borrowed for the call.
 * @param line Source line, or 0.
 * @param fields The call's fields, borrowed for the call; NULL only when
 * `field_count` is 0.
 * @param field_count How many, at most #TB_LOG_FIELD_MOST.
 * @param format Required badger/fmt.h format: a trusted program string.
 * @param ... One argument for each conversion.
 * @return OK; FILTERED below the threshold, with nothing formatted and no
 * field looked at; INVALID for a level out of range, a message that is not
 * UTF-8 or holds a NUL, or a field tb_log_fields_check() refuses;
 * TOO_LARGE for more fields than #TB_LOG_FIELD_MOST; IO when a handler
 * failed, after every other handler ran, the failure counted and reported
 * (tb_log_handler_failures()); REENTRANT. Nothing is written for INVALID
 * and TOO_LARGE. A record that passes the threshold but no handler's level
 * is OK.
 */
TB_API tb_log_result tb_log_format(tb_log *log, tb_log_level level, const char *file, int line,
                                   const tb_log_field *fields, size_t field_count,
                                   const char *format, ...);

/** @brief tb_log_format() with a `va_list`, which is left as it was. Same contracts.
 * @param log Required.
 * @param level 1 to #TB_LOG_LEVEL_MOST, registered or not.
 * @param file Source file, or NULL when unknown; borrowed for the call.
 * @param line Source line, or 0.
 * @param fields The call's fields, borrowed for the call; NULL only when `field_count` is 0.
 * @param field_count How many, at most #TB_LOG_FIELD_MOST.
 * @param format Required badger/fmt.h format: a trusted program string.
 * @param arguments One argument for each conversion. The list is copied, not advanced; the caller
 * still ends it with `va_end`.
 * @return As tb_log_format(). */
TB_API tb_log_result tb_log_vformat(tb_log *log, tb_log_level level, const char *file, int line,
                                    const tb_log_field *fields, size_t field_count,
                                    const char *format, va_list arguments);

/**
 * @brief Give a message of known bytes, not a format, to the handlers, with
 * its fields.
 *
 * Primitive: everything a record is made of is given, and nothing is added
 * but the time, the thread and the fields the logger carries. For a message
 * that is text already, such as one from a script. tb_log_info() and its
 * peers are the productivity layer over it.
 * @param log Required.
 * @param level 1 to #TB_LOG_LEVEL_MOST, registered or not.
 * @param file Source file, or NULL when unknown; borrowed for the call.
 * @param line Source line, or 0.
 * @param message Borrowed bytes, NULL only when `length` is 0.
 * @param length Bytes of the message.
 * @param fields The call's fields, borrowed for the call; NULL only when
 * `field_count` is 0.
 * @param field_count How many, at most #TB_LOG_FIELD_MOST.
 * @return As tb_log_format().
 */
TB_API tb_log_result tb_log_write(tb_log *log, tb_log_level level, const char *file, int line,
                                  const char *message, size_t length, const tb_log_field *fields,
                                  size_t field_count);

/** @brief Log at DEBUG, with the caller's file and line: `tb_log_debug(log, "%d", n)`. */
#define tb_log_debug(log, ...)                                                                     \
    tb_log_format((log), TB_LOG_DEBUG, __FILE__, __LINE__, NULL, 0, __VA_ARGS__)
/** @brief Log at INFO, with the caller's file and line. */
#define tb_log_info(log, ...)                                                                      \
    tb_log_format((log), TB_LOG_INFO, __FILE__, __LINE__, NULL, 0, __VA_ARGS__)
/** @brief Log at WARNING, with the caller's file and line. */
#define tb_log_warning(log, ...)                                                                   \
    tb_log_format((log), TB_LOG_WARNING, __FILE__, __LINE__, NULL, 0, __VA_ARGS__)
/** @brief Log at ERROR, with the caller's file and line. */
#define tb_log_error(log, ...)                                                                     \
    tb_log_format((log), TB_LOG_ERROR, __FILE__, __LINE__, NULL, 0, __VA_ARGS__)
/** @brief Log at any level, TRACE, FATAL or one of the program's own:
 * `tb_log_log(log, TB_LOG_TRACE, "%d", n)`. */
#define tb_log_log(log, level, ...)                                                                \
    tb_log_format((log), (level), __FILE__, __LINE__, NULL, 0, __VA_ARGS__)

/** @brief Log at DEBUG with fields, an array and its count, then the format:
 * `tb_log_debug_fields(log, fields, 2, "%d", n)`. */
#define tb_log_debug_fields(log, ...)                                                              \
    tb_log_format((log), TB_LOG_DEBUG, __FILE__, __LINE__, __VA_ARGS__)
/** @brief Log at INFO with fields, as tb_log_debug_fields() does at DEBUG. */
#define tb_log_info_fields(log, ...)                                                               \
    tb_log_format((log), TB_LOG_INFO, __FILE__, __LINE__, __VA_ARGS__)
/** @brief Log at WARNING with fields, as tb_log_debug_fields() does at DEBUG. */
#define tb_log_warning_fields(log, ...)                                                            \
    tb_log_format((log), TB_LOG_WARNING, __FILE__, __LINE__, __VA_ARGS__)
/** @brief Log at ERROR with fields, as tb_log_debug_fields() does at DEBUG. */
#define tb_log_error_fields(log, ...)                                                              \
    tb_log_format((log), TB_LOG_ERROR, __FILE__, __LINE__, __VA_ARGS__)
/** @brief Log at any level with fields:
 * `tb_log_log_fields(log, TB_LOG_TRACE, fields, 2, "%d", n)`. */
#define tb_log_log_fields(log, level, ...)                                                         \
    tb_log_format((log), (level), __FILE__, __LINE__, __VA_ARGS__)
/**
 * @brief The fields of one call, written where they are used.
 *
 * It expands to two arguments, an array of the fields and its count, which
 * is what tb_log_info_fields() and its peers take after the logger:
 * `tb_log_info_fields(log, TB_LOG_FIELDS(tb_log_field_text("host", host)), "connected")`.
 * The fields are evaluated once. It is a shorthand for declaring the array,
 * and never needed.
 */
#define TB_LOG_FIELDS(...)                                                                         \
    (const tb_log_field[]){__VA_ARGS__},                                                           \
        sizeof((const tb_log_field[]){__VA_ARGS__}) / sizeof(tb_log_field)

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
 * @param level Any value.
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
 * colored as the policy decides for standard output.
 * @return A handler at level #TB_LOG_NOTSET with #TB_LOG_DEFAULT_FORMAT and no styler; the caller
 * holds one reference, to drop with tb_log_handler_release(). Never NULL. */
TB_API tb_log_handler *tb_log_handler_create_stdout(void);

/**
 * @brief How a file handler opens its file, and when it rotates it.
 * Zero-initialize for a file that is added to and never rotated.
 */
typedef struct tb_log_file_options
{
    /** true to empty the file when it is opened; false to write after what
     * it holds. Either way a missing file is made. */
    bool truncate;
    /** The size, in bytes, the file is kept under: a record that would take
     * it past this rotates the file first. A record longer than this is
     * still written whole, in a file of its own. 0 never rotates. */
    uint64_t maximum_size;
    /** How many rotated files are kept beside the file, `app.log.1` the
     * newest; at most #TB_LOG_KEPT_FILES_MOST. With 0, a rotation empties
     * the file and keeps nothing. */
    size_t kept_files;
} tb_log_file_options;

/**
 * @brief Make a handler that writes to a file it opens, and closes when freed.
 *
 * Productivity layer where `maximum_size` is set: the handler rotates its
 * file by itself, when a record would take it past that size. Its
 * primitive is tb_log_handler_rotate(), which rotates when told; a program
 * that rotates by a rule of its own, such as the time of day or a signal,
 * leaves `maximum_size` 0 and calls it.
 *
 * **A rotation** closes the file, renames each kept file to the next
 * number (`app.log.1` to `app.log.2`, and so on, the oldest replaced),
 * renames the file to `app.log.1`, and opens a new, empty one. Files past
 * `kept_files` that an earlier run left are not touched.
 *
 * **A rotation that fails** loses nothing: the handler opens the same file
 * again and writes the record after what it holds. The failure is counted
 * and reported as a failed write is (tb_log_handler_failures()), the call
 * that logged returns #TB_LOG_IO, and the handler tries again with a later
 * record, at most once every 10 seconds.
 * @param path Required UTF-8 path, which the handler copies. A relative
 * path is taken from the working directory at each rotation, as
 * tb_file_open() takes it.
 * @param options How to open and rotate; NULL for a file that is added to
 * and never rotated.
 * @param[out] handler Required; the handler, with one reference for the
 * caller; NULL on failure.
 * @return OK; OS_ERROR when the file cannot be opened; TOO_LARGE for more
 * kept files than #TB_LOG_KEPT_FILES_MOST. Each record is flushed as it is
 * written.
 */
TB_API tb_log_result tb_log_handler_open_file(const char *path, const tb_log_file_options *options,
                                              tb_log_handler **handler);

/**
 * @brief Rotate a file handler's file now, whatever its size, as its
 * options' `kept_files` says.
 *
 * Primitive: the rotation that `maximum_size` makes unasked
 * (tb_log_handler_open_file()), for a program with a rule of its own.
 * @param handler Required.
 * @return OK; INVALID for a handler that writes no file; IO when the
 * rotation failed, which is counted and reported, and after which the
 * handler writes on to the same file; REENTRANT.
 */
TB_API tb_log_result tb_log_handler_rotate(tb_log_handler *handler);

/**
 * @brief Make a handler that calls a function with each record.
 *
 * Primitive: the function is given the record, its fields with it, and
 * sends it wherever the program likes. The stream and file handlers are
 * the productivity layer over the same records.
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
 * @param handler NULL does nothing, and is OK.
 * @return OK, whether the handler was freed or a logger still holds it; IO when it was freed
 * and its last flush, or the closing of its file, failed: what it had not yet written may be
 * lost. It is freed all the same, and the failure is said on standard error as a failed write
 * is (tb_log_handler_failures()). Never REENTRANT: it may be called inside a handler.
 */
TB_API tb_log_result tb_log_handler_release(tb_log_handler *handler);

/** @brief Set a handler's threshold: #TB_LOG_NOTSET passes everything its logger
 * passes. OK, INVALID for a level as tb_log_set_level() names it, or REENTRANT.
 * @param handler Required.
 * @param level 1 to #TB_LOG_LEVEL_MOST, #TB_LOG_NOTSET to pass everything its logger passes, or
 * #TB_LOG_OFF to pass nothing.
 * @return OK, INVALID for any other level, or REENTRANT. The threshold is unchanged on failure. */
TB_API tb_log_result tb_log_handler_set_level(tb_log_handler *handler, tb_log_level level);

/** @brief A handler's threshold.
 * @param handler Required.
 * @return The threshold; #TB_LOG_NOTSET until one is set. */
TB_API tb_log_level tb_log_handler_level(tb_log_handler *handler);

/**
 * @brief Set a handler's format, which it copies, and which its text
 * formatter (#TB_LOG_FORMATTER_TEXT) writes records in.
 * @param handler Required.
 * @param format Required UTF-8: text and placeholders in braces, `{time}`,
 * `{level}`, `{name}`, `{message}`, `{file}`, `{line}`, `{thread}` and
 * `{fields}`; `{{` and `}}` are single braces. `{time}` is UTC,
 * `2026-12-01T09:30:05.123Z`; `{file}` is the file's name without its
 * directories; `{fields}` is each of the record's fields as ` key=value`,
 * a space before each, written as tb_log_format_record_logfmt() writes a
 * value, and nothing for a record with none.
 * @return OK, INVALID for an unknown placeholder, an unmatched brace or text
 * that is not UTF-8, or REENTRANT.
 */
TB_API tb_log_result tb_log_handler_set_format(tb_log_handler *handler, const char *format);

/**
 * @brief Copy a handler's format into a buffer.
 * @param handler Required.
 * @param buffer Receives the format, terminated, cut short when it does not fit; NULL only when
 * `capacity` is 0.
 * @param capacity Bytes of `buffer`.
 * @return The format's length; it fit when that is less than `capacity`,
 * and the buffer is always terminated when `capacity` is not 0.
 */
TB_API size_t tb_log_handler_format(tb_log_handler *handler, char *buffer, size_t capacity);

/**
 * @brief Choose how a handler turns a record into a line.
 *
 * Productivity layer: the handler formats each record it takes, and its
 * destination gets the line. The primitives are tb_log_format_record(),
 * tb_log_format_record_json() and tb_log_format_record_logfmt(), which a
 * function handler calls for itself.
 * @param handler Required.
 * @param formatter #TB_LOG_FORMATTER_TEXT, #TB_LOG_FORMATTER_JSON or
 * #TB_LOG_FORMATTER_LOGFMT. Only the text formatter uses the handler's
 * format, its styler and its color; the handler keeps them.
 * @return OK; INVALID for any other value, #TB_LOG_FORMATTER_FUNCTION
 * among them, which tb_log_handler_set_formatter_function() sets; REENTRANT.
 */
TB_API tb_log_result tb_log_handler_set_formatter(tb_log_handler *handler,
                                                  tb_log_formatter formatter);

/**
 * @brief Give a handler a formatter of the program's own.
 *
 * The escape hatch of tb_log_handler_set_formatter(): the handler keeps
 * its destination, its level and its file's rotation, and the program
 * writes the line.
 * @param handler Required.
 * @param function Required.
 * @param context Given to it; borrowed until the formatter is replaced or
 * the handler freed.
 * @return OK or REENTRANT. The handler's formatter is then
 * #TB_LOG_FORMATTER_FUNCTION.
 */
TB_API tb_log_result tb_log_handler_set_formatter_function(tb_log_handler *handler,
                                                           tb_log_formatter_function *function,
                                                           void *context);

/** @brief Which formatter a handler has; #TB_LOG_FORMATTER_TEXT at first.
 * @param handler Required.
 * @return The formatter; #TB_LOG_FORMATTER_FUNCTION for a function of the program's. */
TB_API tb_log_formatter tb_log_handler_formatter(tb_log_handler *handler);

/**
 * @brief Set the function that styles a handler's `{level}`.
 *
 * It replaces the color a standard stream handler gives the level: a styler
 * that leaves both strings `""` makes one plain whatever the policy says.
 * @param handler Required.
 * @param styler NULL for none, which gives a standard stream handler its
 * color back.
 * @param context Given to it; borrowed until it is replaced or the handler freed.
 * @return OK or REENTRANT.
 */
TB_API tb_log_result tb_log_handler_set_styler(tb_log_handler *handler, tb_log_styler *styler,
                                               void *context);

/** @brief Flush a handler now. OK, IO, or REENTRANT; a failure is counted
 * and reported as a failed write is (tb_log_handler_failures()).
 * @param handler Required.
 * @return OK, also for a function handler with no flush function; IO when the flush failed;
 * REENTRANT. */
TB_API tb_log_result tb_log_handler_flush(tb_log_handler *handler);

/**
 * @brief How many times a handler has failed to write a record, to flush
 * or to rotate its file.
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

/** @brief Whether a format is one tb_log_handler_set_format() accepts.
 * @param format Required; terminated.
 * @return false for an unknown placeholder, an unmatched brace or text that is not UTF-8. */
TB_API bool tb_log_format_is_valid(const char *format);

/**
 * @brief Write a record in a format, as a handler's text formatter does,
 * with no styling and no final newline.
 *
 * Primitive: a handler with #TB_LOG_FORMATTER_TEXT does this for each
 * record it takes (tb_log_handler_set_formatter()).
 * @param format Required; valid, as tb_log_format_is_valid() says.
 * @param record Required; its strings terminated, and `fields` holding
 * `field_count` fields whose keys are valid.
 * @param buffer Receives the text, terminated; NULL only when `capacity` is 0.
 * @param capacity Bytes of `buffer`.
 * @return The text's whole length; it fit when that is less than `capacity`.
 */
TB_API size_t tb_log_format_record(const char *format, const tb_log_record *record, char *buffer,
                                   size_t capacity);

/**
 * @brief Write a record as one JSON object, as a handler's JSON formatter
 * does, on one line with no final newline.
 *
 * Primitive: a handler with #TB_LOG_FORMATTER_JSON does this for each
 * record it takes (tb_log_handler_set_formatter()).
 *
 * The members are, in this order: `"time"`, as `{time}` is written;
 * `"level"`, the level's name; `"name"`, the logger's; `"file"`, the source
 * file's name without its directories, left out when it is unknown;
 * `"line"`, a number, left out when it is 0; `"thread"`, a number;
 * `"message"`; then each field under its key. Every key is there once.
 *
 * How a value is written:
 * - **Text** is a string. `"` and `\` are escaped; a control character is
 *   `\n`, `\r`, `\t`, `\b`, `\f` or `\u00XX`; and each byte that is not part
 *   of well-formed UTF-8 is U+FFFD. The record's own strings are written
 *   the same way.
 * - **An integer**, signed or not, is its decimal digits, exactly. A reader
 *   that keeps numbers as `double` loses digits past 2^53.
 * - **A number** is the shortest decimal that reads back as the same
 *   `double` (tb_decimal_shortest()): `1.0`, `0.1`, `1e+16`. An infinity or
 *   NaN, which JSON cannot say, is `null`.
 * - **A boolean** is `true` or `false`.
 * @param record Required; as tb_log_format_record() takes it.
 * @param buffer Receives the text, terminated; NULL only when `capacity` is 0.
 * @param capacity Bytes of `buffer`.
 * @return The text's whole length; it fit when that is less than `capacity`.
 */
TB_API size_t tb_log_format_record_json(const tb_log_record *record, char *buffer, size_t capacity);

/**
 * @brief Write a record as `key=value` pairs with a space between, as a
 * handler's logfmt formatter does, on one line with no final newline.
 *
 * Primitive: a handler with #TB_LOG_FORMATTER_LOGFMT does this for each
 * record it takes (tb_log_handler_set_formatter()).
 *
 * The pairs are those of tb_log_format_record_json(), in its order, with
 * the same members left out: `time=2026-12-01T09:30:05.123Z level=INFO
 * name=app.net thread=7 message="connected to example.org" port=443`.
 *
 * Text is written bare when it is not empty and holds no space, no control
 * character, no `"`, no `=`, no `\` and only well-formed UTF-8. Any other
 * text is written between `"`, escaped as tb_log_format_record_json()
 * escapes a string. Integers and booleans are written as JSON writes them,
 * and a number too, but that an infinity is `inf` or `-inf` and NaN `nan`.
 * @param record Required; as tb_log_format_record() takes it.
 * @param buffer Receives the text, terminated; NULL only when `capacity` is 0.
 * @param capacity Bytes of `buffer`.
 * @return The text's whole length; it fit when that is less than `capacity`.
 */
TB_API size_t tb_log_format_record_logfmt(const tb_log_record *record, char *buffer,
                                          size_t capacity);

/**
 * @brief Flush every handler, free every logger and the fields it carried,
 * and put the module back as it started: the root at DEBUG with its console
 * handler and no fields, and only the engine's levels.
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
