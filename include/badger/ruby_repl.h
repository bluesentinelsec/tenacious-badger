/** @file ruby_repl.h
 * @brief The Ruby REPL: Ruby typed an entry at a time, evaluated in a
 * script state, and its value printed, with Emacs's keys, a history kept in
 * a file, completion of Ruby's names, colors, and entries of several lines.
 *
 * A REPL joins a script session (badger/script.h), which evaluates the
 * entries and keeps their local variables, to the editing primitives
 * (docs/editing.md): an edit buffer and its context, a line history, a
 * completion and a keymap. What it adds is the REPL's opinions:
 *
 * - **Enter** takes an entry once Ruby says it is whole: an open `def`,
 *   block, bracket or string begins a new line, as Alt+Enter always does.
 * - **The value** of each entry is printed as `=> ` and its `inspect`; an
 *   error as Ruby reports one, with its backtrace, the entries named
 *   "(repl)" and their lines counted on. `_` is the last value.
 * - **Tab** completes the names of Ruby at the cursor: local variables,
 *   methods, constants, globals, instance variables and keywords; the
 *   methods of a receiver after `.` (`text.up` Tab is `text.upcase`), the
 *   constants of a module after `::`, and the scripts a `require` names.
 *   Each candidate is tagged with what it is.
 * - **Colors**: the entry is drawn in the styles of its tokens as it is
 *   typed, and values and errors are colored, unless the options say not.
 * - **The history** is loaded from a file when the REPL is made, and the
 *   file is written after each entry, before the entry runs.
 * - **Commands** begin with a dot, as node's REPL has them, so that none is
 *   ever Ruby: `.help`, `.keys`, `.ls`, `.history` and `.exit`; `exit` and
 *   `quit` alone end it too. A program adds its own with
 *   tb_ruby_repl_add_command().
 *
 * @code
 * tb_ruby_repl_options options = {0};
 * options.directory = "/path/to/project"; // what require reads
 * options.history_path = "/home/me/.badger/repl_history";
 * options.color = true;
 * tb_ruby_repl *repl = NULL;
 * if (tb_ruby_repl_create(&options, &repl) == TB_SCRIPT_OK)
 * {
 *     tb_terminal *terminal = NULL;
 *     if (tb_terminal_open(NULL, &terminal, NULL) == TB_TERMINAL_OK)
 *     {
 *         (void)tb_ruby_repl_run(repl, terminal, NULL);
 *         tb_terminal_close(terminal);
 *     }
 *     tb_ruby_repl_destroy(repl);
 * }
 * @endcode
 *
 * **Three front ends, one REPL.** tb_ruby_repl_run() reads entries from a
 * terminal through a line editor (badger/line_editor.h) given the REPL's
 * history, completion and keymap. tb_ruby_repl_run_plain() reads them from
 * a pipe or a file, a line at a time, with no editing. tb_ruby_repl_key()
 * hands one keystroke at a time to the REPL's own edit context, with no
 * terminal at all, and evaluates an entry it takes there and then: what a
 * test does. A GUI's REPL feeds the context itself and evaluates the entry
 * it takes with tb_ruby_repl_submit() on a thread of its own, as
 * badger/ruby_repl_view.h does.
 *
 * **Layers.** This is the productivity layer. Its primitives are a script
 * session (tb_script_session_eval() and its kin) and the editing
 * primitives, each reached through the REPL: tb_ruby_repl_session(),
 * tb_ruby_repl_buffer(), tb_ruby_repl_history(), tb_ruby_repl_completion()
 * and tb_ruby_repl_keymap(). Every opinion is an option, a command, a
 * source of the completion or a binding of the keymap, replaced one at a
 * time.
 *
 * @par Threading
 * Externally synchronized, as a script state is: one thread at a time
 * makes the calls that name a REPL, or one of its primitives. A front end
 * that evaluates on a thread of its own, so that its window goes on while
 * an entry runs, hands the REPL to that thread for the entry and back, with
 * a mutex between, as badger/ruby_repl_view.h does; tb_script_interrupt()
 * of its state is the one call any thread makes at any time.
 */
#ifndef TB_RUBY_REPL_H
#define TB_RUBY_REPL_H

#include "badger/api.h"
#include "badger/completion.h"
#include "badger/edit_actions.h"
#include "badger/edit_buffer.h"
#include "badger/keymap.h"
#include "badger/line_editor.h"
#include "badger/line_history.h"
#include "badger/screen.h"
#include "badger/script.h"
#include "badger/terminal.h"
#include "badger/text.h"

#include <stdbool.h>
#include <stddef.h>

/** @brief A Ruby REPL. Made by tb_ruby_repl_create(); owned by the caller;
 * destroyed by tb_ruby_repl_destroy(). */
typedef struct tb_ruby_repl tb_ruby_repl;

/** @brief The prompt of an entry's first line, when the options give none. */
#define TB_RUBY_REPL_PROMPT ">> "
/** @brief The prompt of an entry's later lines, when the options give none. */
#define TB_RUBY_REPL_CONTINUATION_PROMPT ".. "
/** @brief Entries the history holds, when the options say 0. */
#define TB_RUBY_REPL_HISTORY_CAPACITY 1000

/** @brief What a run of a REPL's own output is, for a front end that draws
 * it in styles of its own (tb_ruby_repl_options::output). A run of Ruby,
 * an entry echoed or a value, is a run for each kind of its tokens, whose
 * style is that #tb_script_token_kind; the values below follow them. */
typedef enum tb_ruby_repl_style
{
    /** Plain text: what a command writes, and Ruby between its tokens. It
     * is #TB_SCRIPT_TOKEN_OTHER. */
    TB_RUBY_REPL_STYLE_TEXT = TB_SCRIPT_TOKEN_OTHER,
    /** A prompt an entry is echoed after: past every kind of token. */
    TB_RUBY_REPL_STYLE_PROMPT = 16,
    /** What the REPL adds to a value or a listing: `=> `, `.ls`'s headings,
     * a note that an inspect failed. A terminal draws it dim. */
    TB_RUBY_REPL_STYLE_NOTE,
    /** An error's first line: where it was, its message and its class. */
    TB_RUBY_REPL_STYLE_ERROR,
    /** A frame of an error's backtrace, after its first line. */
    TB_RUBY_REPL_STYLE_BACKTRACE
} tb_ruby_repl_style;

/** @brief One past the greatest style, of a token or of the REPL's own: as
 * many colors as a palette indexed by style holds. */
#define TB_RUBY_REPL_STYLE_COUNT 20u

/**
 * @brief Take a run of what a REPL writes of its own, in place of its
 * console: an entry echoed, a value, an error, a command's text.
 * @param stream The stream the console would have been given it on.
 * @param style What it is: a #tb_script_token_kind or a #tb_ruby_repl_style.
 * @param text The run, UTF-8, borrowed for the call; never empty. A line
 * ends with a run of "\n" of #TB_RUBY_REPL_STYLE_TEXT.
 * @param user As the options gave it.
 */
typedef void tb_ruby_repl_output_function(tb_script_stream stream, uint32_t style, tb_text text,
                                          void *user);

/** @brief How a REPL is made. Zero-initialize; every zero is a sound choice. */
typedef struct tb_ruby_repl_options
{
    /** The state entries run in, borrowed: one with no session, which
     * outlives the REPL. NULL for the REPL's own: a state whose `require`
     * reads `directory`, granted every feature this build carries, so that
     * `puts` and `exit` are the console's, which writes where the REPL does. */
    tb_script *script;
    /** For the REPL's own state, the directory whose scripts `require`
     * reads, an absolute path, copied: a project's, as `badger run` mounts
     * it. NULL for none: `require` finds no file. */
    const char *directory;
    /** Where values, errors and commands write, and for the REPL's own
     * state, what entries print and read. Borrowed; it outlives the REPL.
     * NULL for the process's standard streams. */
    const tb_script_console *console;
    /** The history's file, copied: loaded when the REPL is made, made with
     * its directory when missing, and written whole after each entry. NULL
     * keeps the history only while the REPL lives. */
    const char *history_path;
    /** The most entries the history holds; 0 for #TB_RUBY_REPL_HISTORY_CAPACITY. */
    size_t history_capacity;
    /** The first line's prompt, UTF-8, copied; NULL for #TB_RUBY_REPL_PROMPT. */
    const char *prompt;
    /** Later lines' prompt, UTF-8, copied; NULL for #TB_RUBY_REPL_CONTINUATION_PROMPT. */
    const char *continuation_prompt;
    /** Color the entry as it is typed, and values and errors as they are
     * printed, with SGR sequences. false writes plain text. */
    bool color;
    /** Write each entry after its prompt, before what it gives, as a
     * transcript shows it: for a front end that draws no entry, as
     * tb_ruby_repl_key() with no terminal and tb_ruby_repl_run_plain()
     * draw none. tb_ruby_repl_run()'s line editor draws its own. */
    bool echo;
    /** What tb_ruby_repl_run() writes before the first prompt, UTF-8,
     * copied: NULL for a line that names the runtime and says how to get
     * help and how to leave; "" for nothing. */
    const char *banner;
    /** Where what the REPL writes of its own goes, a styled run at a time,
     * for a front end that draws its own styles, as a GUI does; `color` is
     * then not used. What entries print still goes to the console, in the
     * order it comes. NULL writes it all to the console. */
    tb_ruby_repl_output_function *output;
    void *output_user; /**< Given to `output`; borrowed. */
    /** How each kind of token is drawn on a terminal, indexed by
     * #tb_script_token_kind; NULL for the REPL's own. Borrowed. */
    const tb_screen_style *styles;
    size_t style_count; /**< Styles in `styles`. */
} tb_ruby_repl_options;

/**
 * @brief What a command does, given what follows its name.
 * @param repl The REPL it is a command of.
 * @param argument The text after the name and the spaces after it; may be
 * empty. Borrowed for the call.
 * @param user As the command was added with.
 */
typedef void tb_ruby_repl_command_function(tb_ruby_repl *repl, tb_text argument, void *user);

/** @brief A command: a line that begins with a dot and its name. */
typedef struct tb_ruby_repl_command
{
    /** Its name, without the dot: lower-case letters, digits and '-'. Copied. */
    const char *name;
    /** What it does, a line for `.help`. Copied. */
    const char *summary;
    tb_ruby_repl_command_function *function; /**< What it does; required. */
    void *user;                              /**< Given to `function`; borrowed. */
} tb_ruby_repl_command;

/**
 * @brief Make a REPL, with Emacs's keys, its history loaded, Ruby's
 * completion, and the standard commands.
 *
 * A history file that cannot be read is said on the console's error
 * stream, and the REPL begins with an empty history.
 * @param options Required.
 * @param[out] repl Required: the REPL on OK, the caller's to destroy with
 * tb_ruby_repl_destroy(); NULL otherwise.
 * @return OK; IN_USE when the state given has a session; or why the REPL's
 * own state could not be made, as tb_script_create() returns it.
 * @par Threading Stage-owned by the calling thread from then on.
 */
TB_API tb_script_result tb_ruby_repl_create(const tb_ruby_repl_options *options,
                                            tb_ruby_repl **repl);

/**
 * @brief Destroy a REPL: its session, its own state and its primitives. A
 * state the options gave is the caller's, and is left, with what the
 * entries defined.
 * @param repl NULL is accepted and does nothing.
 */
TB_API void tb_ruby_repl_destroy(tb_ruby_repl *repl);

/**
 * @brief Read and evaluate entries from a terminal until the input ends,
 * Ctrl+D on an empty entry, or an entry ends the REPL: `exit`, `.exit`.
 * Ctrl+C abandons the entry being typed.
 * @param repl Required.
 * @param terminal Required: a terminal of the system, or a virtual one.
 * @param[out] error Optional; says why when the terminal failed.
 * @return The exit status: that of `exit`, 0 when the input ended, or 1
 * when the terminal failed.
 */
TB_API int tb_ruby_repl_run(tb_ruby_repl *repl, tb_terminal *terminal, tb_terminal_error *error);

/**
 * @brief Read and evaluate entries from a pipe or a file, with no prompt
 * and no editing: lines are joined until Ruby says the entry is whole, as
 * Enter does, and each value or error is printed as at a terminal.
 * @param repl Required.
 * @param reader What reads the input; NULL for the process's standard input.
 * @param context Given to `reader`.
 * @return As tb_ruby_repl_run(); 1 when the input could not be read.
 */
TB_API int tb_ruby_repl_run_plain(tb_ruby_repl *repl, tb_line_reader *reader, void *context);

/**
 * @brief Hand the REPL a keystroke, with no terminal: its own edit context
 * acts on it, and an entry it takes is evaluated and printed, added to the
 * history, and the buffer emptied for the next.
 * @param repl Required.
 * @param key Required.
 * @return What the key asks of the front end, as tb_edit_context_key()
 * returns it: #TB_EDIT_SIGNAL_ACCEPT once an entry was evaluated,
 * #TB_EDIT_SIGNAL_END once the REPL has ended. The others are for the front
 * end to draw, as a GUI draws them.
 */
TB_API tb_edit_signal tb_ruby_repl_key(tb_ruby_repl *repl, const tb_keystroke *key);

/**
 * @brief Evaluate an entry as Enter does, but not from the buffer: a
 * command, or Ruby whose value or error is printed. The entry is added to
 * the history unless it is empty or the newest entry already.
 * @param repl Required.
 * An interrupt of the REPL's state (tb_script_interrupt()) asked for before
 * the call stops the entry as it begins: a front end that interrupts clears
 * one left from the entry before (tb_script_interrupt_clear()) when it takes
 * the next, before it hands it over.
 * @param entry UTF-8, borrowed for the call; need not be terminated.
 * @return true while the REPL goes on; false once it has ended.
 */
TB_API bool tb_ruby_repl_submit(tb_ruby_repl *repl, tb_text entry);

/**
 * @brief Add a command, or replace the one of its name: the built-in ones
 * among them.
 * @param repl Required.
 * @param command Required: its name and summary copied, its function and user kept.
 * @return true; false for a name that is empty or not lower-case letters, digits and '-'.
 */
TB_API bool tb_ruby_repl_add_command(tb_ruby_repl *repl, const tb_ruby_repl_command *command);

/**
 * @brief Write to the REPL's console, for a command: text to its output
 * stream, or to its error stream.
 * @param repl Required.
 * @param stream Which stream.
 * @param text UTF-8, borrowed for the call.
 */
TB_API void tb_ruby_repl_write(tb_ruby_repl *repl, tb_script_stream stream, tb_text text);

/**
 * @brief End the REPL, as `.exit` does, for a command.
 * @param repl Required.
 * @param status The exit status tb_ruby_repl_run() returns.
 */
TB_API void tb_ruby_repl_end(tb_ruby_repl *repl, int status);

/**
 * @brief Whether the REPL has ended: by `exit`, a command, or the input's end.
 * @param repl Required.
 * @return true once it has.
 */
TB_API bool tb_ruby_repl_ended(const tb_ruby_repl *repl);

/**
 * @brief The exit status the REPL ended with.
 * @param repl Required.
 * @return As tb_ruby_repl_run() returns it; 0 while it goes on.
 */
TB_API int tb_ruby_repl_exit_status(const tb_ruby_repl *repl);

/**
 * @brief The prompt for a line of the entry being typed, for a front end
 * that draws it.
 * @param repl Required.
 * @param line The line of the entry, from 0.
 * @return The first line's prompt for 0, and the continuation prompt after;
 * never NULL; owned by the REPL, valid until it is destroyed.
 */
TB_API const char *tb_ruby_repl_prompt(const tb_ruby_repl *repl, size_t line);

/**
 * @brief The session the entries run in: the primitive layer under the REPL.
 * @param repl Required.
 * @return Borrowed until the REPL is destroyed. Never NULL.
 */
TB_API tb_script_session *tb_ruby_repl_session(const tb_ruby_repl *repl);

/**
 * @brief The REPL's edit buffer, which tb_ruby_repl_key() edits; its
 * highlighter's styles are #tb_script_token_kind values.
 * @param repl Required.
 * @return Borrowed until the REPL is destroyed. Never NULL.
 */
TB_API tb_edit_buffer *tb_ruby_repl_buffer(const tb_ruby_repl *repl);

/**
 * @brief The REPL's edit context, over its buffer, history and completion.
 * @param repl Required.
 * @return Borrowed until the REPL is destroyed. Never NULL.
 */
TB_API tb_edit_context *tb_ruby_repl_context(const tb_ruby_repl *repl);

/**
 * @brief The REPL's history.
 * @param repl Required.
 * @return Borrowed until the REPL is destroyed. Never NULL.
 */
TB_API tb_line_history *tb_ruby_repl_history(const tb_ruby_repl *repl);

/**
 * @brief The REPL's completion, whose source "ruby" gives Ruby's names: add
 * sources to it, or remove that one.
 * @param repl Required.
 * @return Borrowed until the REPL is destroyed. Never NULL.
 */
TB_API tb_completion *tb_ruby_repl_completion(const tb_ruby_repl *repl);

/**
 * @brief The REPL's keymap, with Emacs's keys: rebind them while it runs.
 * @param repl Required.
 * @return Borrowed until the REPL is destroyed. Never NULL.
 */
TB_API tb_keymap *tb_ruby_repl_keymap(const tb_ruby_repl *repl);

/**
 * @brief Find the word before a cursor as Ruby's names are written: letters,
 * digits and '_', with a '@', "@@" or '$' before them; the REPL's
 * completion's word function.
 * @param text The text; borrowed for the call.
 * @param cursor At most its length, at a code point's boundary.
 * @param user Not used.
 * @return The word's start.
 * @par Threading Thread-safe.
 */
TB_API size_t tb_ruby_repl_word(tb_text text, size_t cursor, void *user);

#endif
