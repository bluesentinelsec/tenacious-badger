/** @file progress.h
 * @brief Progress of long work, shown where a person is watching: one line
 * on a terminal, redrawn in place, with how far the work is, how fast it
 * goes and how long is left; plain lines at a slower pace where the output
 * is a log; or nothing.
 *
 * @code
 * tb_progress progress = TB_PROGRESS_INIT;
 * tb_progress_options options = TB_PROGRESS_OPTIONS_INIT;
 * options.label = "copying";
 * options.total = size;
 * options.bytes = true;
 * tb_progress_begin_standard(&progress, &options, TB_PROCESS_ERROR, TB_PROGRESS_SILENT);
 * ...as the work goes...
 * tb_progress_update(&progress, done);
 * ...
 * tb_progress_finish(&progress);
 * @endcode
 *
 * **What is drawn.** With a total, a bar, a percentage, the amounts, the
 * rate and the time left:
 *
 * ```
 * copying [###############---------------]  50% 2.0 GiB/4.0 GiB 96.3 MiB/s 0:21
 * ```
 *
 * Without one, the amount and the rate: `copying 2.0 GiB 96.4 MiB/s`.
 * Amounts are bytes in binary units when the options say so, and plain
 * counts otherwise. A line never passes the width the options give.
 *
 * **The three modes.** #TB_PROGRESS_LINE draws one line and redraws it in
 * place: each drawing begins with a carriage return and ends by erasing to
 * the end of the line (`ESC [ K`), and never ends in a line feed, so it is
 * for a terminal that shows escape sequences. #TB_PROGRESS_PLAIN writes a
 * whole line, ended by a line feed, each time: for a log or a pipe.
 * #TB_PROGRESS_SILENT writes nothing.
 *
 * **It never draws more often than its interval**, however often it is
 * updated, so updating costs a reading of the clock. The first update
 * draws at once.
 *
 * **It cleans up after itself.** tb_progress_finish() and
 * tb_progress_cancel() erase the line a terminal shows, leaving the cursor
 * at its start, so that what the program writes next is not drawn over the
 * remains of a bar. In plain mode, finishing writes one last line with the
 * amount done and the time it took, and cancelling writes nothing.
 *
 * **The layers.** tb_progress_begin() is the primitive: the caller says
 * where the bytes go and in which mode, and nothing is asked of the
 * process. tb_progress_begin_standard() is the productivity layer, built on
 * it: it draws on a standard stream of the process when that is a terminal,
 * and does what the caller says when it is not.
 *
 * @par Threading
 * Externally synchronized: the caller serializes every call that names the
 * same progress. Different ones are independent.
 */
#ifndef TB_PROGRESS_H
#define TB_PROGRESS_H

#include "badger/api.h"
#include "badger/fmt.h"
#include "badger/process.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** @brief How progress is shown. */
typedef enum tb_progress_mode
{
    TB_PROGRESS_SILENT, /**< Nothing is written. */
    TB_PROGRESS_LINE,   /**< One line, redrawn in place: for a terminal. */
    TB_PROGRESS_PLAIN   /**< A line each time, ended by a line feed: for a log. */
} tb_progress_mode;

/** @brief The interval of #TB_PROGRESS_LINE when the options give none: a
 * tenth of a second, which a person sees as moving. */
#define TB_PROGRESS_LINE_INTERVAL_NANOSECONDS ((uint64_t)100000000)

/** @brief The interval of #TB_PROGRESS_PLAIN when the options give none:
 * five seconds, which keeps a log short. */
#define TB_PROGRESS_PLAIN_INTERVAL_NANOSECONDS ((uint64_t)5000000000)

/** @brief The width of a line when the options give none. */
#define TB_PROGRESS_DEFAULT_COLUMNS 80u

/** @brief The longest line that is drawn, in bytes, its escape sequences
 * included. A wider terminal gets a line of this length. */
#define TB_PROGRESS_LINE_CAPACITY 256

/**
 * @brief Reads a clock, in nanoseconds from an arbitrary start, never going
 * back: tb_platform_clock_nanoseconds() unless a test gives its own.
 * @param context What the options gave.
 */
typedef uint64_t tb_progress_clock(void *context);

/** @brief How progress is shown. Zero-initialize with
 * #TB_PROGRESS_OPTIONS_INIT. Every pointer is borrowed until the progress
 * is finished or cancelled. */
typedef struct tb_progress_options
{
    /** Receives what is drawn; required unless the mode is
     * #TB_PROGRESS_SILENT. Each drawing is given to it in one call. */
    tb_fmt_sink *sink;
    void *sink_context;    /**< Passed to `sink`. */
    tb_progress_mode mode; /**< How it is shown; silent when zero. */
    /** What the work is, shown before the bar: "copying"; NULL for none. */
    const char *label;
    /** How much work there is, in the units of tb_progress_update(); 0 when
     * it is not known, which shows an amount in place of a bar. */
    uint64_t total;
    /** Whether amounts are bytes, shown in binary units ("1.5 GiB"), and
     * not plain counts. */
    bool bytes;
    /** The least time between two drawings; 0 for the mode's default,
     * #TB_PROGRESS_LINE_INTERVAL_NANOSECONDS or
     * #TB_PROGRESS_PLAIN_INTERVAL_NANOSECONDS. */
    uint64_t interval_nanoseconds;
    /** The width a line may take, in columns; 0 for
     * #TB_PROGRESS_DEFAULT_COLUMNS. A line is one column narrower, so that
     * a terminal does not wrap it. */
    uint32_t columns;
    /** The clock that rates and intervals are measured by; NULL for
     * tb_platform_clock_nanoseconds(). */
    tb_progress_clock *clock;
    void *clock_context; /**< Passed to `clock`. */
} tb_progress_options;

/** @brief Options before they are set: silent. */
#define TB_PROGRESS_OPTIONS_INIT {NULL, NULL, TB_PROGRESS_SILENT, NULL, 0, false, 0, 0, NULL, NULL}

/** @brief Progress being shown. The caller's storage: zero-initialize it
 * with #TB_PROGRESS_INIT, begin it, and finish or cancel it. It owns
 * nothing, so one that is dropped leaks nothing. Its members are private. */
typedef struct tb_progress
{
    tb_progress_options options; /**< As given, with defaults filled in. */
    uint64_t started;            /**< The clock when it began. */
    uint64_t drawn_at;           /**< The clock at the last drawing. */
    uint64_t done;               /**< The amount last given. */
    bool active;                 /**< Between a begin and a finish or a cancel. */
    bool drawn;                  /**< Whether anything was drawn. */
} tb_progress;

/** @brief Progress before it is begun. */
#define TB_PROGRESS_INIT {TB_PROGRESS_OPTIONS_INIT, 0, 0, 0, false, false}

/**
 * @brief Begin to show progress, where and how the options say. Primitive;
 * tb_progress_begin_standard() chooses for a standard stream.
 *
 * Nothing is drawn until the first update.
 *
 * @param progress Required; not begun, or finished or cancelled since.
 * @param options Required; copied. A mode other than #TB_PROGRESS_SILENT
 * needs a sink.
 * @par Threading Externally synchronized.
 */
TB_API void tb_progress_begin(tb_progress *progress, const tb_progress_options *options);

/**
 * @brief Begin to show progress on a standard stream of the process, as a
 * command-line program does: a line redrawn in place when the stream is a
 * terminal that shows escape sequences, and what the caller says when it
 * is not. Productivity; built on tb_process_enable_escapes(),
 * tb_process_write() and tb_progress_begin(), which a program with another
 * policy calls itself.
 *
 * @param progress Required; as for tb_progress_begin().
 * @param options Required; copied. Its sink and its mode are replaced.
 * @param stream Where to draw: standard error, for a program whose results
 * go to standard output.
 * @param otherwise The mode when the stream is no terminal:
 * #TB_PROGRESS_SILENT, or #TB_PROGRESS_PLAIN for lines in a log.
 * @return The mode chosen.
 * @par Threading Externally synchronized.
 */
TB_API tb_progress_mode tb_progress_begin_standard(tb_progress *progress,
                                                   const tb_progress_options *options,
                                                   tb_process_stream stream,
                                                   tb_progress_mode otherwise);

/**
 * @brief Say how far the work is, and draw it if the interval has passed
 * since the last drawing. Primitive.
 * @param progress Required; begun.
 * @param done The amount done so far, in the units of the total. More than
 * the total is shown as the total.
 * @par Threading Externally synchronized.
 */
TB_API void tb_progress_update(tb_progress *progress, uint64_t done);

/**
 * @brief End the progress of work that was done. Primitive. A line on a
 * terminal is erased; in plain mode one last line says the amount done and
 * the time it took. The progress may be begun again.
 * @param progress Required; one that is not begun is accepted, and nothing
 * happens.
 * @par Threading Externally synchronized.
 */
TB_API void tb_progress_finish(tb_progress *progress);

/**
 * @brief End the progress of work that was given up. Primitive. A line on
 * a terminal is erased, and nothing more is written. The progress may be
 * begun again.
 * @param progress Required; one that is not begun is accepted, and nothing
 * happens.
 * @par Threading Externally synchronized.
 */
TB_API void tb_progress_cancel(tb_progress *progress);

#endif
