/** @file ruby_format.h
 * @brief The Ruby formatter: Ruby source in one fixed layout and one
 * spelling of each thing, as gofmt does for Go, and the style rules that it
 * cannot fix, reported.
 *
 * Where Ruby allows several spellings of one thing, the formatter writes the
 * one the style chooses (decision 0013): `unless c` as `if !c`, `x if c` and
 * a statement's ternary as an if on lines of its own, `and` as `&&`, 'a' as
 * "a", `puts "a"` as `puts("a")`, and the rest that docs/ruby-format.md
 * lists. Each rewrite is kept only where the program stays the same.
 *
 * The layout is AGENTS.md's "Ruby style", made automatic: two spaces of
 * indentation, `do ... end` blocks with their bodies on lines of their own,
 * one statement a line, one space around operators and after commas, at most
 * one blank line in a row, and a blank line around each method, class and
 * module. It has no options. docs/ruby-format.md lists every rule.
 *
 * The formatter reads Ruby with the engine's own parser, which reports each
 * token and comment it reads, so the layout follows the grammar's reading of
 * every token. Three things are guaranteed:
 *
 * - **Meaning is kept.** The formatter compiles the source and its result,
 *   and compares the two programs, instruction by instruction, counting as
 *   one only the spellings of one meaning that docs/ruby-format.md lists. A
 *   rewrite that would change the program is not made. A layout that would
 *   is not used: the formatter falls back to a layout that keeps every line
 *   where it was, and failing that, returns UNSAFE with the source unchanged.
 * - **Comments are kept**, each on its line, with its text as written.
 * - **Formatting is idempotent**: the result of formatting a formatted source
 *   is the same source.
 *
 * What no rewrite can fix without changing the program, such as `x rescue y`,
 * `||=` or `&:symbol`, is reported as a diagnostic with its rule, file and
 * line, and left as it is.
 *
 * @code
 * tb_ruby_format_output *output = NULL;
 * tb_ruby_format_result result = tb_ruby_format_source("ship.rb", source, length, &output);
 * for (size_t index = 0; index < tb_ruby_format_diagnostic_count(output); index++)
 * {
 *     const tb_ruby_format_diagnostic *diagnostic = tb_ruby_format_diagnostic_at(output, index);
 *     tb_fmt_print("%s:%u: %s: %s\n", diagnostic->file, (unsigned)diagnostic->line,
 *                  diagnostic->rule, diagnostic->message);
 * }
 * if (result == TB_RUBY_FORMAT_OK && tb_ruby_format_changed(output))
 * {
 *     size_t formatted_length = 0;
 *     const char *formatted = tb_ruby_format_text(output, &formatted_length);
 *     // Write formatted back to ship.rb.
 * }
 * tb_ruby_format_destroy(output);
 * @endcode
 *
 * @par Threading
 * Thread-safe: each call to tb_ruby_format_source() makes a Ruby state of its
 * own, so calls on different threads share nothing but what mruby's states
 * share (#458). An output is immutable
 * once made, and may be read from any thread; tb_ruby_format_destroy() is
 * externally synchronized with those reads.
 */
#ifndef TB_RUBY_FORMAT_H
#define TB_RUBY_FORMAT_H

#include "badger/api.h"
#include "badger/file.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** @brief What tb_ruby_format_source() did, or why not. */
typedef enum tb_ruby_format_result
{
    TB_RUBY_FORMAT_OK, /**< The source is formatted; its diagnostics, if any, are style faults. */
    TB_RUBY_FORMAT_INVALID,      /**< The source is not UTF-8. */
    TB_RUBY_FORMAT_SYNTAX_ERROR, /**< The source is not Ruby the engine compiles; a diagnostic says
                                    where. */
    TB_RUBY_FORMAT_UNSAFE,       /**< No layout the formatter knows keeps the program the same. */
    TB_RUBY_FORMAT_NO_MEMORY,    /**< The parser could not have the memory it needs. */
    TB_RUBY_FORMAT_TOO_LARGE,    /**< The source has more lines than the parser counts, 65535. */
} tb_ruby_format_result;

/** @brief One fault in a source: a syntax error, or a style rule the layout cannot fix. */
typedef struct tb_ruby_format_diagnostic
{
    /** The file's name as tb_ruby_format_source() was given it, or "" without one. */
    const char *file;
    /** The line, from 1; 0 for the file as a whole. A style fault's line is
     * the formatted text's; a syntax error's is the source's. */
    uint32_t line;
    /** The byte of the line where it is, from 1; 0 for the whole line. */
    uint32_t column;
    /** The rule's name, such as "unless" or "syntax-error"; docs/ruby-format.md lists them. */
    const char *rule;
    /** What is wrong, and what to write instead, in one line of UTF-8. */
    const char *message;
} tb_ruby_format_diagnostic;

/** @brief What formatting a source gave: its text and its diagnostics. Owned by the caller. */
typedef struct tb_ruby_format_output tb_ruby_format_output;

/**
 * @brief Format Ruby source, and find what the layout cannot fix.
 *
 * Lines may end in "\n" or "\r\n"; the text ends its lines in "\n" and ends
 * in one. The source is parsed and compiled, but never run.
 * @param file The file's name, for diagnostics and for the rule that a file
 * holds the class it is named after (`ship.rb` holds `Ship`); NULL for
 * neither. Borrowed for the call.
 * @param source Required unless `length` is 0: UTF-8, borrowed for the call;
 * need not be terminated.
 * @param length Bytes of `source`.
 * @param[out] output Required. Always set to a new output, which the caller
 * releases with tb_ruby_format_destroy(): on OK its text is the formatted
 * source; on any other result its text is the source as given, and its
 * diagnostics say why.
 * @return OK, INVALID, SYNTAX_ERROR, UNSAFE, NO_MEMORY or TOO_LARGE.
 * @par Errors The output's own memory comes from the engine's heap, whose
 * exhaustion ends the process; the parser's runs out as NO_MEMORY.
 * @par Threading Thread-safe.
 */
TB_API tb_ruby_format_result tb_ruby_format_source(const char *file, const char *source,
                                                   size_t length, tb_ruby_format_output **output);

/**
 * @brief Release an output, its text and its diagnostics. NULL is accepted.
 * @param output The output, which the caller does not use again.
 * @par Threading Externally synchronized with every read of the output.
 */
TB_API void tb_ruby_format_destroy(tb_ruby_format_output *output);

/**
 * @brief The output's text: the formatted source, or the source unchanged.
 * @param output Required.
 * @param[out] length Required; the text's bytes, without the terminating zero.
 * @return Terminated UTF-8, owned by the output and valid until it is destroyed. Never NULL.
 * @par Threading Thread-safe.
 */
TB_API const char *tb_ruby_format_text(const tb_ruby_format_output *output, size_t *length);

/**
 * @brief Whether the text differs from the source, byte for byte.
 * @param output Required.
 * @return True when formatting changed the source; false when the source was
 * formatted already, or was not formatted.
 * @par Threading Thread-safe.
 */
TB_API bool tb_ruby_format_changed(const tb_ruby_format_output *output);

/**
 * @brief How many diagnostics the output has.
 * @param output Required.
 * @return The count; 0 for a formatted source that keeps every rule.
 * @par Threading Thread-safe.
 */
TB_API size_t tb_ruby_format_diagnostic_count(const tb_ruby_format_output *output);

/**
 * @brief One diagnostic, in the order of the text: by line, then column.
 * @param output Required.
 * @param index Less than tb_ruby_format_diagnostic_count().
 * @return The diagnostic, owned by the output and valid until it is destroyed. Never NULL.
 * @par Threading Thread-safe.
 */
TB_API const tb_ruby_format_diagnostic *tb_ruby_format_diagnostic_at(
    const tb_ruby_format_output *output, size_t index);

/**
 * @brief Name a result for a log or a message, such as "syntax error".
 * @param result Any value.
 * @return A string with static storage duration; "unknown result" for a value that is not a
 * result. Never NULL.
 * @par Threading Thread-safe.
 */
TB_API const char *tb_ruby_format_result_name(tb_ruby_format_result result);

/* ---------------------------------------------------------------------------
 * Trees: a project's Ruby, as go/format and gofmt -l, -d and -w do for Go's.
 * ------------------------------------------------------------------------- */

/**
 * @brief Write a unified diff of two texts, as `diff -u` and `gofmt -d` do:
 * `--- a/path` and `+++ b/path`, then each change in a hunk with three lines
 * of context. Two equal texts give an empty diff.
 * @param path Required: the name both sides are given. Borrowed for the call.
 * @param before The first text, required unless before_length is 0; borrowed.
 * @param before_length Its bytes.
 * @param after The second text, required unless after_length is 0; borrowed.
 * @param after_length Its bytes.
 * @param[out] length Required; the diff's bytes, without the terminating zero.
 * @return The diff, terminated, on the engine's heap: release it with tb_free().
 * @par Errors The engine's heap's exhaustion ends the process.
 * @par Threading Thread-safe.
 */
TB_API char *tb_ruby_format_diff(const char *path, const char *before, size_t before_length,
                                 const char *after, size_t after_length, size_t *length);

/**
 * @brief Whether the format applies to a file, by its path relative to a
 * project's root: a `.rb` file, tests (`*_test.rb`) included, that is not
 * under a hidden directory (`.git`, `.badger`) or one whose name begins with
 * `_`, is not hidden itself, and is
 * not under the root's `out/`, which holds builds and packages.
 * @param path Required: relative, with `/` or `\` between its parts.
 * @return True for a file tb_ruby_format_tree() formats.
 * @par Threading Thread-safe.
 */
TB_API bool tb_ruby_format_selects(const char *path);

/** @brief How tb_ruby_format_tree() treats a tree. Zero checks it, and writes nothing. */
typedef struct tb_ruby_format_tree_options
{
    /** Write each file that formatting changes back, atomically: readers
     * see the old file or the new one, whole (tb_fs_replace_file()). */
    bool write;
    /** Paths relative to the root, with `/`, of files or directories left
     * out besides those tb_ruby_format_selects() leaves; NULL when
     * exclude_count is 0. Borrowed for the call. */
    const char *const *exclude;
    size_t exclude_count; /**< How many paths exclude holds. */
} tb_ruby_format_tree_options;

/** @brief One file tb_ruby_format_tree() formatted. Owned by its report. */
typedef struct tb_ruby_format_file
{
    /** Its path relative to the root, with `/`; or, for a root that is a
     * file, the root as given. */
    const char *path;
    /** TB_FS_OK, or why it could not be read, or written back. */
    tb_fs_result io;
    /** What formatting it gave; INVALID when it could not be read. */
    tb_ruby_format_result result;
    /** Formatting changes it: it is not formatted, as gofmt -l lists. */
    bool changed;
    /** It was written back, formatted. */
    bool written;
    /** Its formatted text and diagnostics; NULL when it could not be read. */
    const tb_ruby_format_output *output;
    /** The unified diff from the file to its formatted text, as
     * tb_ruby_format_diff() writes it; "" when unchanged. */
    const char *diff;
    size_t diff_length; /**< The diff's bytes. */
} tb_ruby_format_file;

/** @brief What tb_ruby_format_tree() found: its files, in order of path. */
typedef struct tb_ruby_format_report tb_ruby_format_report;

/**
 * @brief Format every Ruby file of a project's tree, and with options'
 * write, write each changed file back.
 *
 * The files are those tb_ruby_format_selects() selects under root, less
 * options' exclusions, found without following links, and formatted in
 * order of path. A root that is a file is formatted alone, whatever its name.
 * @param root Required: a directory or a file, borrowed for the call.
 * @param options NULL to check only; borrowed for the call.
 * @param[out] report Required. Always set to a new report, which the caller
 * releases with tb_ruby_format_report_destroy(); on failure it holds the
 * files formatted before it.
 * @return TB_FS_OK; TB_FS_INVALID for a root, or a name under it, that is
 * neither a file nor a directory; or the failure reading root or a
 * directory under it. A
 * file that cannot be read or written back is not a failure of the walk:
 * its report entry's io says why.
 * @par Errors The engine's heap's exhaustion ends the process.
 * @par Threading Thread-safe, on trees no other call changes meanwhile.
 */
TB_API tb_fs_result tb_ruby_format_tree(const char *root,
                                        const tb_ruby_format_tree_options *options,
                                        tb_ruby_format_report **report);

/**
 * @brief How many files a report holds.
 * @param report Required.
 * @return The count.
 * @par Threading Thread-safe.
 */
TB_API size_t tb_ruby_format_report_count(const tb_ruby_format_report *report);

/**
 * @brief One file of a report, in order of path.
 * @param report Required.
 * @param index Less than tb_ruby_format_report_count().
 * @return The file, owned by the report and valid until it is destroyed. Never NULL.
 * @par Threading Thread-safe.
 */
TB_API const tb_ruby_format_file *tb_ruby_format_report_file(const tb_ruby_format_report *report,
                                                             size_t index);

/**
 * @brief Release a report and its files. NULL is accepted.
 * @param report The report, which the caller does not use again.
 * @par Threading Externally synchronized with every read of the report.
 */
TB_API void tb_ruby_format_report_destroy(tb_ruby_format_report *report);

#endif
