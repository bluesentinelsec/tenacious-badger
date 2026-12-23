/** @file ruby_repl_view.h
 * @brief The Ruby REPL in a GUI: a transcript of what was entered and
 * printed, over a field Ruby is typed in, with the REPL's keys, completion,
 * history and colors, and entries run on a thread of their own.
 *
 * A view is a widget, placed in a grid as any other, that a program puts in
 * its own window: a tool's console, a game's debug panel, the studio's REPL.
 * It joins a REPL (badger/ruby_repl.h) to two widgets:
 *
 * - **The transcript**, a read-only text box: each entry after its prompts,
 *   what it printed and its value or its error, colored by the tokens of
 *   Ruby and by what the REPL wrote. It is selected and copied as any text
 *   box is, and keeps to the end while new output comes, unless it was
 *   scrolled up to read.
 * - **The input**, the REPL's edit buffer drawn with its prompts: Emacs's
 *   keys, Tab to complete with the candidates listed under it, Up and
 *   Ctrl+R through the history, Enter to take a whole entry and to begin a
 *   new line of an unfinished one.
 *
 * **Entries run on the view's thread.** The window goes on while one runs:
 * what it prints comes into the transcript as it is printed, Ctrl+C
 * interrupts it (tb_script_interrupt()), and keys typed meanwhile are kept
 * and typed once it ends. Ruby's `gets` reads a line the user types into
 * the input, as a terminal's program would; Ctrl+D there ends the input.
 *
 * @code
 * tb_ruby_repl_view_options options = {0};
 * options.repl.directory = "/path/to/project"; // what require reads
 * options.repl.history_path = "/home/me/.badger/repl_history";
 * tb_ruby_repl_view *view = NULL;
 * if (tb_ruby_repl_view_create(tb_gui_root(gui), &options, &view) == TB_SCRIPT_OK)
 * {
 *     tb_grid(tb_ruby_repl_view_widget(view), &(tb_grid_options){.sticky = TB_STICKY_NSEW});
 *     tb_widget_focus(tb_ruby_repl_view_input(view));
 * }
 * // ... the GUI is fed and updated each frame; the view needs no call ...
 * tb_ruby_repl_view_destroy(view); // before the GUI
 * @endcode
 *
 * **Layers.** This is the productivity layer of a REPL in a window. Its
 * primitives are the REPL's own (tb_ruby_repl_view_repl()): a script
 * session, an edit buffer, a line history, a completion and a keymap, with
 * tb_window_keys_down() and tb_window_keys_text() to make a window's keys
 * keystrokes, and the GUI's text box and custom kinds to draw. Its terminal
 * counterpart is tb_ruby_repl_run(). Every opinion is an option or the
 * REPL's own: the prompts, the history, the commands, the bindings, the
 * colors (`palette`).
 *
 * @par Threading
 * Stage-owned: every call is made on the thread that updates the GUI,
 * except tb_ruby_repl_view_interrupt(), which any thread makes. The view's
 * own thread holds the REPL while an entry runs; tb_ruby_repl_view_repl()
 * says when it may be reached.
 */
#ifndef TB_RUBY_REPL_VIEW_H
#define TB_RUBY_REPL_VIEW_H

#include "badger/api.h"
#include "badger/gui.h"
#include "badger/keymap.h"
#include "badger/ruby_repl.h"
#include "badger/script.h"
#include "badger/text.h"

#include <stdbool.h>
#include <stddef.h>

/** @brief A REPL in a GUI. Made by tb_ruby_repl_view_create(); owned by the
 * caller; destroyed by tb_ruby_repl_view_destroy(). */
typedef struct tb_ruby_repl_view tb_ruby_repl_view;

/** @brief The bytes of transcript a view keeps by default: what is older
 * goes, a line at a time. */
#define TB_RUBY_REPL_VIEW_TRANSCRIPT_LIMIT ((size_t)1u << 20)

/** @brief The keys a view keeps by default while an entry runs, to type
 * once it ends. */
#define TB_RUBY_REPL_VIEW_TYPE_AHEAD 1024u

/** @brief How a view is made. Zero-initialize; every zero is a sound
 * choice. */
typedef struct tb_ruby_repl_view_options
{
    /** The REPL's options: its state, directory, history, prompts, banner.
     * Its `console`, `output`, `color`, `echo`, `styles` and `style_count`
     * are the view's, and are not used. Copied. */
    tb_ruby_repl_options repl;
    /** The most bytes the transcript holds; 0 for
     * #TB_RUBY_REPL_VIEW_TRANSCRIPT_LIMIT. */
    size_t transcript_limit;
    /** The most keys kept while an entry runs; 0 for
     * #TB_RUBY_REPL_VIEW_TYPE_AHEAD. Keys past it ring. */
    size_t type_ahead;
    /** The monospace font's size, in units; 0 for 14. */
    float font_size;
    /** #TB_RUBY_REPL_STYLE_COUNT colors, by style: a token's kind or the
     * REPL's own #tb_ruby_repl_style. A color of alpha 0 is the text's own.
     * NULL for the view's palette of the GUI's appearance, light or dark
     * (tb_ruby_repl_view_default_palette()). Copied. */
    const tb_vec4 *palette;
} tb_ruby_repl_view_options;

/**
 * @brief Make a view in a widget, and its REPL, and start the thread that
 * runs entries. It is not shown until placed in its parent's grid. The
 * banner, if the options give one, is the transcript's first text.
 * @param parent The widget it is made in, as its last child; alive.
 * @param options Optional; NULL is zero.
 * @param[out] view Required: the view on OK, the caller's to destroy with
 * tb_ruby_repl_view_destroy(); NULL otherwise.
 * @return OK; or why the REPL could not be made, as tb_ruby_repl_create()
 * returns it, with nothing made.
 * @par Threading Stage-owned: the GUI's thread.
 */
TB_API tb_script_result tb_ruby_repl_view_create(tb_widget parent,
                                                 const tb_ruby_repl_view_options *options,
                                                 tb_ruby_repl_view **view);

/**
 * @brief Destroy a view: an entry running is interrupted and its thread
 * joined, then its widgets and its REPL are destroyed. A script state the
 * options gave is the caller's, and is left. Destroy a view before its
 * GUI; a GUI destroyed first stops the view's thread, and the view is then
 * only freed.
 * @param view NULL is accepted and does nothing.
 * @par Threading Stage-owned: the GUI's thread. It waits for Ruby to reach
 * an interrupt's check: C code that never returns holds it.
 */
TB_API void tb_ruby_repl_view_destroy(tb_ruby_repl_view *view);

/** @brief The widget a view is: to place in a grid, stretched both ways.
 * @param view Required.
 * @return Its handle, the view's widget: valid until the view or its GUI
 * is destroyed, and stale after. */
TB_API tb_widget tb_ruby_repl_view_widget(const tb_ruby_repl_view *view);

/** @brief The input: the widget to give the focus to.
 * @param view Required.
 * @return Its handle, a widget of the view's: valid until the view or its
 * GUI is destroyed, and stale after. */
TB_API tb_widget tb_ruby_repl_view_input(const tb_ruby_repl_view *view);

/** @brief The transcript, a read-only text box: to read, to search, to
 * copy from.
 * @param view Required.
 * @return Its handle, a widget of the view's: valid until the view or its
 * GUI is destroyed, and stale after. */
TB_API tb_widget tb_ruby_repl_view_transcript(const tb_ruby_repl_view *view);

/**
 * @brief The view's REPL: to add a command, read its history, or bind a
 * key. It is the view's thread's while an entry runs or reads a line, and
 * is reached only while tb_ruby_repl_view_running() says false.
 * @param view Required.
 * @return The REPL, the view's, borrowed while the view lives; never NULL.
 */
TB_API tb_ruby_repl *tb_ruby_repl_view_repl(const tb_ruby_repl_view *view);

/**
 * @brief Hand the view a keystroke, as the input does with the focus: what
 * a test does, or a program that routes keys of its own. While an entry
 * runs it is kept to type when the entry ends, unless it is Ctrl+C, which
 * interrupts; while the entry reads a line, it edits that line.
 * @param view Required.
 * @param key Required.
 * @return What the key asked of the input, as tb_edit_context_key() says
 * it: #TB_EDIT_SIGNAL_ACCEPT once an entry or a line was taken,
 * #TB_EDIT_SIGNAL_END once the REPL has ended, #TB_EDIT_SIGNAL_BELL for a
 * key kept past the type-ahead's limit.
 */
TB_API tb_edit_signal tb_ruby_repl_view_key(tb_ruby_repl_view *view, const tb_keystroke *key);

/**
 * @brief Paste text into the input, or the line being read, at once, as
 * Command+V, Control+Shift+V and Shift+Insert do from the GUI's clipboard.
 * Kept to type, as keys are, while an entry runs.
 * @param view Required.
 * @param text UTF-8; borrowed for the call.
 */
TB_API void tb_ruby_repl_view_paste(tb_ruby_repl_view *view, tb_text text);

/**
 * @brief Take what the view's thread wrote into the transcript, and type
 * the keys kept once an entry has ended. The GUI's update does it, by a
 * timer the view keeps; a test with no window calls it.
 * @param view Required.
 */
TB_API void tb_ruby_repl_view_poll(tb_ruby_repl_view *view);

/** @brief Whether an entry is running, or reading a line.
 * @param view Required.
 * @return true from the moment an entry is taken until the view's thread
 * has finished it. */
TB_API bool tb_ruby_repl_view_running(tb_ruby_repl_view *view);

/** @brief Whether the entry running waits for a line, as `gets` does.
 * @param view Required.
 * @return true while it waits. */
TB_API bool tb_ruby_repl_view_reading(tb_ruby_repl_view *view);

/**
 * @brief Interrupt the entry running, as Ctrl+C does: Ruby raises
 * `Interrupt` at its next check, a line being read ends as at the end of
 * the input, and the keys kept are forgotten. Nothing when none runs.
 * @param view Required.
 * @par Threading Thread-safe.
 */
TB_API void tb_ruby_repl_view_interrupt(tb_ruby_repl_view *view);

/**
 * @brief Wait until no entry runs, or a line is waited for, and take its
 * output (tb_ruby_repl_view_poll()): for a test, and for a program that
 * must finish an entry before it goes on.
 * @param view Required.
 * @param seconds The most to wait; 0 or less for no limit.
 * @return true when no entry runs, or one waits for a line; false when the
 * time ran out first.
 */
TB_API bool tb_ruby_repl_view_wait(tb_ruby_repl_view *view, double seconds);

/**
 * @brief Whether the REPL has ended, by `exit`, `.exit`, or Ctrl+D on an
 * empty entry: the input then takes no more keys, and a host closes the
 * view, or makes another.
 * @param view Required.
 * @param[out] status Optional: the exit status, when it has ended.
 * @return true once it has ended.
 */
TB_API bool tb_ruby_repl_view_ended(const tb_ruby_repl_view *view, int *status);

/**
 * @brief Whether Escape is the view's: a completion listed or a search of
 * the history under way, which Escape ends. Otherwise the input does not
 * use Escape, and it goes on to the GUI's ancestors, and a host, which
 * pauses or goes back.
 * @param view Required.
 * @return true while Escape has something to end.
 */
TB_API bool tb_ruby_repl_view_wants_escape(tb_ruby_repl_view *view);

/**
 * @brief The view's own palette: a color for each style, for text drawn on
 * a light ground or on a dark one.
 * @param dark For a dark ground.
 * @param[out] palette Required: #TB_RUBY_REPL_STYLE_COUNT colors are
 * written; a style the view draws in the text's own color is given alpha 0.
 * @par Threading Thread-safe.
 */
TB_API void tb_ruby_repl_view_default_palette(bool dark, tb_vec4 *palette);

#endif
