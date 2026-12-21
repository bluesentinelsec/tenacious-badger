/** @file edit_buffer.h
 * @brief An edit buffer: text a user types, edited at a cursor, with a kill
 * ring, undo and redo, and the change since it was last drawn.
 *
 * An edit buffer is the text of a line editor, a REPL's input or a text
 * field, held apart from whatever shows it or sends it keys: a terminal, a
 * GUI or a test drives it with the same calls.
 *
 * @code
 * tb_edit_buffer *buffer = NULL;
 * tb_edit_buffer_create(NULL, &buffer);
 * (void)tb_edit_buffer_insert(buffer, TB_TEXT("puts(\"hi\")"));
 * (void)tb_edit_buffer_move(buffer, TB_EDIT_WORD, TB_EDIT_BACKWARD);
 * (void)tb_edit_buffer_kill(buffer, TB_EDIT_LINE, TB_EDIT_FORWARD);  // "puts(\""
 * (void)tb_edit_buffer_undo(buffer);                                  // "puts(\"hi\")" again
 * const tb_text text = tb_edit_buffer_text(buffer);
 * tb_edit_buffer_destroy(buffer);
 * @endcode
 *
 * **Text and positions.** The text is UTF-8, always: what would make it
 * otherwise is refused with #TB_EDIT_INVALID_UTF8. It may hold line feeds,
 * and is then several lines. A position is a byte offset, from 0 to the
 * length. The cursor is always at the start of a code point; the calls that
 * take a position require one, and a position inside a character is a
 * broken contract, caught where assertions are on.
 *
 * **Units.** A move, a deletion or a kill goes by a #tb_edit_unit:
 * - a character is a grapheme, what a user sees as one (see badger/cells.h):
 *   a letter and its marks, a wide character, an emoji sequence or a flag;
 * - a code point is one Unicode scalar;
 * - a word is a run of letters, marks, numbers and connector punctuation
 *   such as '_', as Unicode's `\w` has it. Backward, a move goes to the start
 *   of the word before the cursor; forward, to the end of the word after it,
 *   as Emacs does;
 * - a spaced word is a run of anything but spaces, tabs and line feeds, as
 *   a shell's Ctrl+W takes it;
 * - a line goes to the start or the end of the cursor's line;
 * - the buffer goes to the start or the end of the text.
 *
 * **The kill ring.** Killing deletes text and keeps it, the newest first, up
 * to the options' `kill_ring_size`. Kills in a row with nothing between
 * them are one: a kill forward is added to the end of the last, a kill
 * backward to its start. Yanking inserts the newest; yanking-pop, right after
 * a yank, replaces what was yanked with the next older, round the ring.
 *
 * **Undo and redo.** Every edit is recorded, and undone and redone a step at
 * a time, each step restoring the text and the cursor exactly as they were.
 * Text typed in a run is one step, which ends after a space or a line feed
 * is typed; deletions in a run are one step. Anything else, a move or a
 * different kind of edit, starts a new step, as tb_edit_buffer_seal() does.
 * tb_edit_buffer_begin_group() and tb_edit_buffer_end_group() make every
 * edit between them one step. At most `undo_limit` steps are kept, the
 * oldest let go first. A new edit forgets what could be redone.
 *
 * **Drawing.** A front end draws the buffer, then asks
 * tb_edit_buffer_take_change() before drawing again: the bytes that differ,
 * as one range of the old text and one of the new, and whether the cursor
 * moved. What is before and after the range is unchanged, so a front end
 * redraws from the range's first line. A highlighter, given with
 * tb_edit_buffer_set_highlighter(), says what style each range of the text
 * has; the buffer checks its answer and knows nothing of what a style looks
 * like.
 *
 * **Layers.** These are primitives. The standard actions of
 * badger/edit_actions.h, bound to keys by badger/keymap.h, are built on them,
 * and badger/line_editor.h is a terminal's whole line editor built on those.
 *
 * **Ownership.** A buffer owns its text, its kill ring and its records of
 * undo, all from the allocator its options name. A text it gives is a view
 * of its own, valid until the next call that changes the buffer.
 *
 * @par Threading
 * Externally synchronized: the caller serializes every call that names the
 * same buffer. Different buffers are independent.
 */
#ifndef TB_EDIT_BUFFER_H
#define TB_EDIT_BUFFER_H

#include "badger/allocator.h"
#include "badger/api.h"
#include "badger/text.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** @brief An edit buffer. Made by tb_edit_buffer_create(); owned by the
 * caller; destroyed by tb_edit_buffer_destroy(). */
typedef struct tb_edit_buffer tb_edit_buffer;

/** @brief How to make an edit buffer. Zero-initialize; every zero is a
 * sound choice. */
typedef struct tb_edit_buffer_options
{
    /** Where the buffer gets its memory; NULL for the heap. Copied. */
    const tb_allocator *allocator;
    /** The most steps undo keeps; 0 for 100. */
    size_t undo_limit;
    /** The most texts the kill ring keeps; 0 for 16. */
    size_t kill_ring_size;
    /** The most bytes the text may hold; 0 for 64 MiB. */
    size_t max_length;
} tb_edit_buffer_options;

/** @brief What an edit came to. */
typedef enum tb_edit_result
{
    TB_EDIT_OK,           /**< Done. */
    TB_EDIT_INVALID_UTF8, /**< The text given is not UTF-8; nothing changed. */
    TB_EDIT_TOO_LONG      /**< The text would be longer than `max_length`; nothing changed. */
} tb_edit_result;

/** @brief How far a move, a deletion or a kill goes; the file's comment
 * says what each is. */
typedef enum tb_edit_unit
{
    TB_EDIT_CHARACTER,   /**< A grapheme. */
    TB_EDIT_CODE_POINT,  /**< A Unicode scalar. */
    TB_EDIT_WORD,        /**< To a word's start backward, or its end forward. */
    TB_EDIT_SPACED_WORD, /**< As a word, with anything but white space a word's. */
    TB_EDIT_LINE,        /**< To the start or the end of the cursor's line. */
    TB_EDIT_BUFFER       /**< To the start or the end of the text. */
} tb_edit_unit;

/** @brief Which way. */
typedef enum tb_edit_direction
{
    TB_EDIT_BACKWARD, /**< Toward the start. */
    TB_EDIT_FORWARD   /**< Toward the end. */
} tb_edit_direction;

/** @brief What changed since tb_edit_buffer_take_change() was last called,
 * or since the buffer was made. */
typedef struct tb_edit_change
{
    /** The text was edited. When false, the text is as it was, and
     * `begin`, `old_end` and `new_end` are all the length. An edit may put
     * back the bytes it took, so the range may hold some that are the same. */
    bool changed;
    /** The cursor is not where it was. */
    bool cursor_moved;
    /** The first byte that differs: the same in the old text and the new,
     * and every byte before it is the same. */
    size_t begin;
    /** In the old text, the end of what differs; every byte from it to the
     * old text's end is the same as from `new_end` to the new text's. */
    size_t old_end;
    /** In the new text, the end of what differs. */
    size_t new_end;
    /** The line `begin` is on: every line before it is unchanged. */
    size_t first_line;
    /** The number of lines is not what it was. */
    bool lines_changed;
} tb_edit_change;

/** @brief A range of the text in a style. */
typedef struct tb_edit_span
{
    size_t begin;   /**< Its first byte, at the start of a code point. */
    size_t end;     /**< The byte after its last, at the start of a code point or the end. */
    uint32_t style; /**< What the front end draws it in; the highlighter's to number. */
} tb_edit_span;

/**
 * @brief Say what styles a part of a text is drawn in: a syntax
 * highlighter, or anything that colors.
 *
 * Asked by tb_edit_buffer_styles(), for the part a front end draws.
 *
 * @param text The buffer's whole text, so that a highlighter reads what is
 * before the part; borrowed for the call.
 * @param begin The part's first byte. @param end The byte after its last.
 * @param[out] spans Where to write ranges: in order, apart from one another,
 * on code points' boundaries. Text in no range is in style 0.
 * @param capacity How many `spans` holds.
 * @param user As given to tb_edit_buffer_set_highlighter().
 * @return How many were written.
 */
typedef size_t tb_edit_highlighter(tb_text text, size_t begin, size_t end, tb_edit_span *spans,
                                   size_t capacity, void *user);

/**
 * @brief Make an empty edit buffer, its cursor at 0.
 * @param options NULL for all zero. Copied.
 * @param[out] buffer Required: the buffer, the caller's to destroy with
 * tb_edit_buffer_destroy(). Never NULL.
 * @par Errors Running out of memory ends the process.
 * @par Threading Thread-safe; each call makes its own buffer.
 */
TB_API void tb_edit_buffer_create(const tb_edit_buffer_options *options, tb_edit_buffer **buffer);

/**
 * @brief Destroy an edit buffer, its text, its kill ring and its undo.
 * @param buffer NULL is accepted and does nothing. Every text it gave is
 * invalid after.
 */
TB_API void tb_edit_buffer_destroy(tb_edit_buffer *buffer);

/**
 * @brief The text.
 * @param buffer Required.
 * @return A view of the buffer's own text, terminated by a NUL past its length, so that its
 * bytes are also a C string; valid until the next call that changes the buffer. Its bytes are
 * never NULL.
 */
TB_API tb_text tb_edit_buffer_text(const tb_edit_buffer *buffer);

/**
 * @brief The text's length.
 * @param buffer Required.
 * @return Bytes of the text.
 */
TB_API size_t tb_edit_buffer_length(const tb_edit_buffer *buffer);

/**
 * @brief Where the cursor is.
 * @param buffer Required.
 * @return A byte offset, from 0 to the length, at the start of a code point.
 */
TB_API size_t tb_edit_buffer_cursor(const tb_edit_buffer *buffer);

/**
 * @brief Whether a position is a code point's boundary: the start of one,
 * or the end of the text.
 * @param buffer Required.
 * @param offset Any value.
 * @return true for a position the calls that take one accept.
 */
TB_API bool tb_edit_buffer_is_boundary(const tb_edit_buffer *buffer, size_t offset);

/**
 * @brief Put the cursor at a position: a primitive move, as a mouse click
 * makes.
 * @param buffer Required.
 * @param offset At most the length, at a code point's boundary.
 */
TB_API void tb_edit_buffer_set_cursor(tb_edit_buffer *buffer, size_t offset);

/**
 * @brief Where a move from a position would land, without moving.
 * @param buffer Required.
 * @param offset Where from: at most the length, at a code point's boundary.
 * @param unit How far.
 * @param direction Which way.
 * @return The position, at a code point's boundary; `offset` itself when there is nowhere to go.
 */
TB_API size_t tb_edit_buffer_boundary(const tb_edit_buffer *buffer, size_t offset,
                                      tb_edit_unit unit, tb_edit_direction direction);

/**
 * @brief Move the cursor by a unit.
 * @param buffer Required.
 * @param unit How far.
 * @param direction Which way.
 * @return true when it moved; false at the end it moves toward.
 */
TB_API bool tb_edit_buffer_move(tb_edit_buffer *buffer, tb_edit_unit unit,
                                tb_edit_direction direction);

/**
 * @brief Move the cursor to the line before or after, at the same column
 * in cells.
 *
 * The column a run of these moves keeps is the one the first started from,
 * so that a move through a shorter line comes back to it. A line too short
 * for it puts the cursor at its end; a column inside a wide character puts
 * it before the character.
 *
 * @param buffer Required.
 * @param direction Backward for the line before.
 * @return true when it moved; false on the first line backward or the last forward, with
 * nothing changed.
 */
TB_API bool tb_edit_buffer_move_line(tb_edit_buffer *buffer, tb_edit_direction direction);

/**
 * @brief Insert text at the cursor, and put the cursor after it.
 * @param buffer Required.
 * @param text UTF-8; borrowed for the call and copied.
 * @return #TB_EDIT_OK; #TB_EDIT_INVALID_UTF8 or #TB_EDIT_TOO_LONG, with nothing changed.
 */
TB_API tb_edit_result tb_edit_buffer_insert(tb_edit_buffer *buffer, tb_text text);

/**
 * @brief Type text over what is at the cursor, as an Insert key's overwrite
 * mode does: each character of it replaces one after the cursor, never past
 * the end of the line, and the rest is inserted.
 * @param buffer Required.
 * @param text UTF-8; borrowed for the call and copied.
 * @return As tb_edit_buffer_insert() returns.
 */
TB_API tb_edit_result tb_edit_buffer_overwrite(tb_edit_buffer *buffer, tb_text text);

/**
 * @brief Replace a range with text, as one step of undo.
 *
 * The cursor after the range moves with the text after it; the cursor in
 * the range goes to the end of the new text; the cursor before it stays.
 *
 * @param buffer Required.
 * @param begin The range's first byte, at a code point's boundary.
 * @param end At least `begin`, at most the length, at a code point's boundary.
 * @param text UTF-8; borrowed for the call and copied.
 * @return As tb_edit_buffer_insert() returns.
 */
TB_API tb_edit_result tb_edit_buffer_replace(tb_edit_buffer *buffer, size_t begin, size_t end,
                                             tb_text text);

/**
 * @brief Replace the whole text, as one step of undo, and put the cursor
 * at its end: what recalling a line of history does.
 * @param buffer Required.
 * @param text UTF-8; borrowed for the call and copied.
 * @return As tb_edit_buffer_insert() returns.
 */
TB_API tb_edit_result tb_edit_buffer_set_text(tb_edit_buffer *buffer, tb_text text);

/**
 * @brief Empty the buffer and forget its undo, as a new line starts. The
 * kill ring is kept.
 * @param buffer Required.
 */
TB_API void tb_edit_buffer_clear(tb_edit_buffer *buffer);

/**
 * @brief Delete from the cursor by a unit, without keeping what was
 * deleted: Backspace is a character backward.
 * @param buffer Required.
 * @param unit How far.
 * @param direction Which way.
 * @return true when something was deleted.
 */
TB_API bool tb_edit_buffer_delete(tb_edit_buffer *buffer, tb_edit_unit unit,
                                  tb_edit_direction direction);

/**
 * @brief Kill from the cursor by a unit: delete it, and keep it in the kill
 * ring, joined to the last kill when that came just before.
 * @param buffer Required.
 * @param unit How far.
 * @param direction Which way.
 * @return true when something was killed.
 */
TB_API bool tb_edit_buffer_kill(tb_edit_buffer *buffer, tb_edit_unit unit,
                                tb_edit_direction direction);

/**
 * @brief Kill a range, as a selection is cut: joined to the last kill when
 * that came just before, at its end unless the range ends at the cursor.
 * @param buffer Required.
 * @param begin The range's first byte, at a code point's boundary.
 * @param end At least `begin`, at most the length, at a code point's boundary.
 * @return true when the range was not empty.
 */
TB_API bool tb_edit_buffer_kill_range(tb_edit_buffer *buffer, size_t begin, size_t end);

/**
 * @brief Keep a range in the kill ring without deleting it, as a selection
 * is copied.
 * @param buffer Required.
 * @param begin The range's first byte, at a code point's boundary.
 * @param end At least `begin`, at most the length, at a code point's boundary.
 * @return true when the range was not empty.
 */
TB_API bool tb_edit_buffer_copy(tb_edit_buffer *buffer, size_t begin, size_t end);

/**
 * @brief Insert the newest kill at the cursor.
 * @param buffer Required.
 * @return true when it was inserted; false when the kill ring is empty.
 */
TB_API bool tb_edit_buffer_yank(tb_edit_buffer *buffer);

/**
 * @brief Replace what the last yank inserted with the next older kill,
 * round the ring.
 * @param buffer Required.
 * @return true when it was replaced; false unless the last call that changed the buffer or moved
 * its cursor was a yank or a yank-pop, or when the ring holds one kill.
 */
TB_API bool tb_edit_buffer_yank_pop(tb_edit_buffer *buffer);

/**
 * @brief How many kills the ring holds.
 * @param buffer Required.
 * @return From 0 to the options' `kill_ring_size`.
 */
TB_API size_t tb_edit_buffer_kill_count(const tb_edit_buffer *buffer);

/**
 * @brief A kill of the ring.
 * @param buffer Required.
 * @param index 0 for the newest; less than tb_edit_buffer_kill_count().
 * @return A view of the buffer's own copy, valid until the next call that changes the buffer.
 */
TB_API tb_text tb_edit_buffer_kill_at(const tb_edit_buffer *buffer, size_t index);

/**
 * @brief Take back the last step of undo: its text and its cursor as they
 * were before it.
 * @param buffer Required.
 * @return true when a step was taken back; false when there is none.
 */
TB_API bool tb_edit_buffer_undo(tb_edit_buffer *buffer);

/**
 * @brief Make again the last step taken back: its text and its cursor as
 * they were after it.
 * @param buffer Required.
 * @return true when a step was made again; false when there is none.
 */
TB_API bool tb_edit_buffer_redo(tb_edit_buffer *buffer);

/**
 * @brief End the step of undo that is being made, so that the next edit
 * starts another: as a pause in typing might.
 * @param buffer Required.
 */
TB_API void tb_edit_buffer_seal(tb_edit_buffer *buffer);

/**
 * @brief Start a group: every edit until the matching
 * tb_edit_buffer_end_group() is one step of undo. Groups nest; the outermost
 * makes the step.
 * @param buffer Required.
 */
TB_API void tb_edit_buffer_begin_group(tb_edit_buffer *buffer);

/**
 * @brief End a group that tb_edit_buffer_begin_group() started.
 * @param buffer Required; inside a group.
 */
TB_API void tb_edit_buffer_end_group(tb_edit_buffer *buffer);

/**
 * @brief How many lines the text is: one more than its line feeds.
 * @param buffer Required.
 * @return At least 1.
 */
TB_API size_t tb_edit_buffer_line_count(const tb_edit_buffer *buffer);

/**
 * @brief The line a position is on.
 * @param buffer Required.
 * @param offset At most the length. A line feed is on the line it ends.
 * @return From 0 to tb_edit_buffer_line_count() less 1.
 */
TB_API size_t tb_edit_buffer_line_of(const tb_edit_buffer *buffer, size_t offset);

/**
 * @brief Where a line starts.
 * @param buffer Required.
 * @param line Less than tb_edit_buffer_line_count().
 * @return The byte offset of its first byte.
 */
TB_API size_t tb_edit_buffer_line_start(const tb_edit_buffer *buffer, size_t line);

/**
 * @brief Where a line ends: at its line feed, or at the end of the text.
 * @param buffer Required.
 * @param line Less than tb_edit_buffer_line_count().
 * @return The byte offset of its line feed, or the length.
 */
TB_API size_t tb_edit_buffer_line_end(const tb_edit_buffer *buffer, size_t line);

/**
 * @brief The column of a position: the cells from the start of its line,
 * as a terminal draws them.
 * @param buffer Required.
 * @param offset At most the length, at a code point's boundary.
 * @return Cells, as tb_cells_of_text() counts them.
 */
TB_API size_t tb_edit_buffer_column(const tb_edit_buffer *buffer, size_t offset);

/**
 * @brief Say what changed since the last call, or since the buffer was
 * made, and start again from now.
 * @param buffer Required.
 * @param[out] change Required: what changed. The range is the smallest one
 * that holds every edit since the last call.
 */
TB_API void tb_edit_buffer_take_change(tb_edit_buffer *buffer, tb_edit_change *change);

/**
 * @brief Give the buffer a highlighter, or none.
 * @param buffer Required.
 * @param highlighter NULL for none: every text is in style 0.
 * @param user Given to the highlighter; borrowed, so the caller keeps it
 * valid while the highlighter is set.
 */
TB_API void tb_edit_buffer_set_highlighter(tb_edit_buffer *buffer, tb_edit_highlighter *highlighter,
                                           void *user);

/**
 * @brief The styles of a part of the text, from the highlighter, checked.
 *
 * Each range is cut to the part. A range that is empty once cut, that is
 * not after the one before it, or that does not begin and end at code
 * points' boundaries is dropped, so that what is given is always sound.
 *
 * @param buffer Required.
 * @param begin The part's first byte, at a code point's boundary.
 * @param end At least `begin`, at most the length.
 * @param[out] spans Where to write them; required unless `capacity` is 0.
 * @param capacity How many `spans` holds.
 * @return How many ranges were written; 0 with no highlighter.
 */
TB_API size_t tb_edit_buffer_styles(const tb_edit_buffer *buffer, size_t begin, size_t end,
                                    tb_edit_span *spans, size_t capacity);

/** @brief Name a result, for a log: "invalid UTF-8".
 * @param result Any value; one that is no result is named "unknown result".
 * @return A string with static storage duration; never NULL.
 * @par Threading Thread-safe. */
TB_API const char *tb_edit_result_name(tb_edit_result result);

#endif
