/** @file color.h
 * @brief Color in console text: one policy that decides, for standard output
 * and standard error each, whether to color, and styled writing that falls
 * back to plain bytes where it does not.
 *
 * A command-line program colors what a person reads at a terminal: red
 * errors, yellow warnings, green passes, bold headings. It writes plain text
 * everywhere else, so a pipe, a file or a log never holds escape bytes.
 * Every console message of the engine, from `badger`'s diagnostics to a
 * log's levels, asks this one policy (decision 0019).
 *
 * @code
 * tb_color_set_when(TB_COLOR_AUTO); // from --color, once the options are read
 * (void)tb_color_print(TB_PROCESS_ERROR, TB_COLOR_STYLE_ERROR, "error:");
 * (void)tb_fmt_print_error(" %s\n", message);
 * @endcode
 *
 * **The policy.** `--color WHEN` gives a #tb_color_when, and it wins:
 * - `never` colors nothing, and `always` colors everything, a pipe or a file
 *   included.
 * - `auto`, the default, colors a stream when, in this order:
 *   1. `NO_COLOR` is unset or empty (no-color.org); otherwise no color;
 *   2. `FORCE_COLOR` or `CLICOLOR_FORCE` is set, not empty and not `0`:
 *      color, terminal or not;
 *   3. the stream is a terminal, `TERM` is not `dumb`, and the terminal
 *      shows escape sequences: on Windows, once its console's
 *      virtual-terminal processing is on (tb_process_enable_escapes()).
 *
 * Standard output and standard error are decided each on its own: with
 * `badger test > log.txt`, the report in the file is plain while the errors
 * on the terminal are red.
 *
 * tb_color_decide() is the policy itself, over facts a caller supplies, so a
 * test reaches every branch; tb_color_for() gathers the process's facts and
 * decides; tb_color_set_when() and tb_color_enabled() keep the process's one
 * answer, which every writer of the standard streams asks.
 *
 * **Styles.** A #tb_color_style names what text is, not how it looks:
 *
 * | Style | Escape | For |
 * | --- | --- | --- |
 * | `ERROR` | bold red, `ESC[1;31m` | `error:`, a test's `FAIL` |
 * | `WARNING` | bold yellow, `ESC[1;33m` | `warning:`, a test's `ERROR` |
 * | `NOTE` | dim, `ESC[2m` | `note:` |
 * | `SUCCESS` | green, `ESC[32m` | a test's `PASS`, a project made |
 * | `HEADING` | bold, `ESC[1m` | a help's `usage:` and `options:`, a diagnostic's place |
 * | `EMPHASIS` | bold cyan, `ESC[1;36m` | a command or option name in help |
 * | `DIM` | dim, `ESC[2m` | a diagnostic's `[rule]`, a diff's `@@` lines |
 * | `ADDED` | green, `ESC[32m` | a diff's `+` lines |
 * | `REMOVED` | red, `ESC[31m` | a diff's `-` lines |
 *
 * Styled text is its style's escape, the text, and `ESC[0m`: the style never
 * reaches past the text, and uncolored text is the same bytes without them.
 *
 * @par Threading
 * Thread-safe. tb_color_set_when() is meant for a program's start, before it
 * writes; a thread that asks tb_color_enabled() while another sets the policy
 * gets the old answer or the new one.
 */
#ifndef TB_COLOR_H
#define TB_COLOR_H

#include "badger/api.h"
#include "badger/fmt.h"
#include "badger/process.h"

#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>

/** @brief When to color: the choices of `--color`, in the order it lists them. */
typedef enum tb_color_when
{
    TB_COLOR_AUTO,   /**< At a terminal, as the environment allows: the default. */
    TB_COLOR_ALWAYS, /**< Always, a pipe or a file included. */
    TB_COLOR_NEVER   /**< Never. */
} tb_color_when;

/** @brief What the policy decides from: a stream's place and the environment. */
typedef struct tb_color_facts
{
    /** Whether the stream is an interactive terminal. */
    bool terminal;
    /** Whether the terminal shows escape sequences: false only where turning
     * them on failed, as on a console older than Windows 10. */
    bool escapes;
    const char *no_color;       /**< `NO_COLOR`, or NULL when unset. */
    const char *force_color;    /**< `FORCE_COLOR`, or NULL when unset. */
    const char *clicolor_force; /**< `CLICOLOR_FORCE`, or NULL when unset. */
    const char *term;           /**< `TERM`, or NULL when unset. */
} tb_color_facts;

/** @brief No terminal, and nothing in the environment. */
#define TB_COLOR_FACTS_INIT {false, true, NULL, NULL, NULL, NULL}

/** @brief What text is, which says how it looks when colored. */
typedef enum tb_color_style
{
    TB_COLOR_STYLE_PLAIN,    /**< As it is: never colored. */
    TB_COLOR_STYLE_ERROR,    /**< An error: bold red. */
    TB_COLOR_STYLE_WARNING,  /**< A warning: bold yellow. */
    TB_COLOR_STYLE_NOTE,     /**< A note: dim. */
    TB_COLOR_STYLE_SUCCESS,  /**< Something that went right: green. */
    TB_COLOR_STYLE_HEADING,  /**< A heading, or where something is: bold. */
    TB_COLOR_STYLE_EMPHASIS, /**< A name to pick out, as a command's: bold cyan. */
    TB_COLOR_STYLE_DIM,      /**< Something secondary: dim. */
    TB_COLOR_STYLE_ADDED,    /**< A line a diff adds: green. */
    TB_COLOR_STYLE_REMOVED   /**< A line a diff removes: red. */
} tb_color_style;

/** @brief The sequence that ends any style: `ESC[0m`. */
#define TB_COLOR_RESET "\x1b[0m"

/* -------------------------------------------------------------------------
 * The policy.
 * ------------------------------------------------------------------------- */

/**
 * @brief The policy: whether a stream with these facts is colored.
 * @param when The choice of `--color`.
 * @param facts The stream's facts; required.
 * @return Whether to color, as the file's description orders the rules.
 * @par Threading Thread-safe; it reads only its arguments.
 */
TB_API bool tb_color_decide(tb_color_when when, const tb_color_facts *facts);

/**
 * @brief Decide for one of the process's standard streams: read the
 * environment, ask whether the stream is a terminal, and, when color is not
 * ruled out, turn on its escape sequences (tb_process_enable_escapes()).
 * @param when The choice of `--color`.
 * @param stream Which.
 * @return Whether to color it.
 * @par Threading Thread-safe.
 */
TB_API bool tb_color_for(tb_color_when when, tb_process_stream stream);

/**
 * @brief Set the process's policy, which tb_color_enabled() answers by:
 * `--color`'s choice, once the options are read, and after the standard
 * streams are sent where they go (tb_process_write_output_to()). The answers
 * are decided again at the next question.
 * @param when The choice. Until it is called, the policy is #TB_COLOR_AUTO.
 * @par Threading Thread-safe.
 */
TB_API void tb_color_set_when(tb_color_when when);

/** @brief The process's policy, as tb_color_set_when() last set it.
 * @return #TB_COLOR_AUTO until it is set. @par Threading Thread-safe. */
TB_API tb_color_when tb_color_get_when(void);

/**
 * @brief Whether the process colors one of its standard streams:
 * tb_color_for() under the process's policy, decided once and kept until the
 * policy is set again, so that a logger may ask before every line.
 * @param stream Which.
 * @return Whether to color it.
 * @par Threading Thread-safe.
 */
TB_API bool tb_color_enabled(tb_process_stream stream);

/** @brief The name `--color` gives a choice: "auto", "always" or "never".
 * @param when Any value.
 * @return A string with static storage duration; "unknown" for a value that is no choice. Never
 * NULL. */
TB_API const char *tb_color_when_name(tb_color_when when);

/* -------------------------------------------------------------------------
 * Styled writing.
 * ------------------------------------------------------------------------- */

/**
 * @brief The escape sequence that starts a style.
 * @param style Any value.
 * @return The sequence, with static storage duration; "" for #TB_COLOR_STYLE_PLAIN and a value
 * that is no style. Never NULL.
 */
TB_API const char *tb_color_style_escape(tb_color_style style);

/**
 * @brief Write formatted text in a style: its escape, the text and
 * #TB_COLOR_RESET when `colored` is true and the style is not plain; the
 * text alone otherwise.
 * @param sink Receives the bytes; required. @param context Passed to `sink`.
 * @param colored Whether the destination is colored, as the policy decided.
 * @param style The text's style.
 * @param format Format string, as tb_fmt_write() takes; required.
 * @param ... Its arguments.
 * @return The number of bytes written, escapes included.
 */
TB_API size_t tb_color_write(tb_fmt_sink *sink, void *context, bool colored, tb_color_style style,
                             const char *format, ...);

/** @brief tb_color_write() with its arguments in a `va_list`, which is left as it was.
 * @param sink Receives the bytes; required.
 * @param context Passed to `sink`.
 * @param colored Whether the destination is colored, as the policy decided.
 * @param style The text's style.
 * @param format Format string, as tb_fmt_write() takes; required.
 * @param arguments One argument for each conversion. The list is copied, not advanced; the caller
 * still ends it with `va_end`.
 * @return The number of bytes written, escapes included. */
TB_API size_t tb_color_vwrite(tb_fmt_sink *sink, void *context, bool colored, tb_color_style style,
                              const char *format, va_list arguments);

/**
 * @brief Write formatted text in a style to a standard stream, through
 * tb_fmt_print() or tb_fmt_print_error(), colored when tb_color_enabled()
 * says the stream is.
 * @param stream Which. @param style The text's style.
 * @param format Format string; required. @param ... Its arguments.
 * @return The number of bytes written, escapes included.
 */
TB_API size_t tb_color_print(tb_process_stream stream, tb_color_style style, const char *format,
                             ...);

/**
 * @brief Write lines in the one shape of a diagnostic (decision 0010),
 * `PLACE: SEVERITY: MESSAGE [RULE]`, colored: the place bold, an `error:`,
 * `warning:` or `note:` in its style, and the rule dim. A line without a
 * severity is written as it is, and so is all of it when `colored` is false.
 * `badger new: error: MESSAGE`, whose place is a command, has the shape too.
 * @param sink Receives the bytes; required. @param context Passed to `sink`.
 * @param colored Whether the destination is colored.
 * @param text The lines, each ended by "\n" but perhaps the last; required
 * unless `length` is 0.
 * @param length Bytes of `text`.
 */
TB_API void tb_color_write_diagnostic(tb_fmt_sink *sink, void *context, bool colored,
                                      const char *text, size_t length);

/**
 * @brief Write a unified diff, colored: its `---` and `+++` lines bold, its
 * `@@` lines dim, the lines it adds green and those it removes red. It is
 * written as it is when `colored` is false.
 * @param sink Receives the bytes; required. @param context Passed to `sink`.
 * @param colored Whether the destination is colored.
 * @param diff The diff; required unless `length` is 0.
 * @param length Bytes of `diff`.
 */
TB_API void tb_color_write_diff(tb_fmt_sink *sink, void *context, bool colored, const char *diff,
                                size_t length);

#endif
