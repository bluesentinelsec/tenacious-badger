/** @file history.h
 * @brief A history of what a user did, to take back and to make again: the
 * undo of a tool.
 *
 * A tool edits something of its own: a level, an image, an object's
 * properties. Each edit is recorded as an **action**: a few bytes that say
 * what changed, and two functions, one that takes the change back and one
 * that makes it again. The history holds no opinion of what is edited.
 *
 * @code
 * typedef struct moved { actor *who; tb_vec3 from; tb_vec3 to; } moved;
 *
 * static void move_back(const void *data, void *user) { ((const moved *)data)->who->at = ((const
 * moved *)data)->from; } static void move_again(const void *data, void *user) { ((const moved
 * *)data)->who->at = ((const moved *)data)->to; }
 *
 * tb_history *history = tb_history_create(NULL);
 * actor->at = to;   // the edit itself is the caller's
 * tb_history_push(history, &(tb_history_action){
 *     .name = "Move", .data = &(moved){actor, from, to}, .size = sizeof(moved),
 *     .undo = move_back, .redo = move_again});
 *
 * tb_history_undo(history);   // actor->at is `from` again
 * tb_history_redo(history);   // and `to`
 * @endcode
 *
 * - **An action is recorded once its edit is done.** Pushing calls
 *   neither function.
 * - **A new action ends what could be made again**: the actions taken back
 *   are released.
 * - **Several actions are one step** between tb_history_begin() and
 *   tb_history_end(): dragging ten actors is taken back at once.
 * - **Actions of one gesture merge.** A slider dragged pushes an action a
 *   frame; given the same `merge` key, they become one step that goes from
 *   where the first started to where the last ended. tb_history_seal()
 *   ends the gesture, as a mouse let go does.
 * - **A mark says what was saved** (tb_history_mark_saved()), so a tool
 *   knows whether there is something to save however far its user went
 *   back and forth.
 * - **Its length is bounded**: beyond `limit` steps the oldest are
 *   released.
 *
 * An action's bytes are copied when it is pushed, and released with it;
 * what they point to is the caller's, and outlives the history or is
 * cleared out of it (tb_history_clear()).
 *
 * @par Threading
 * A history is externally synchronized: one thread uses it at a time.
 * Functions that take none are thread-safe.
 */
#ifndef TB_HISTORY_H
#define TB_HISTORY_H

#include "badger/api.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** @brief A history of actions. */
typedef struct tb_history tb_history;

/**
 * @brief Take an action back, or make it again.
 * @param data The action's bytes, as they were pushed, or as its merges
 * left them.
 * @param user The history's, as its options gave it.
 */
typedef void tb_history_function(const void *data, void *user);

/**
 * @brief Merge a later action of the same key into an earlier one: keep in
 * `into` where the earlier started, and take from `from` where the later
 * ended.
 * @param into The earlier action's bytes, to change; as long as `from`'s.
 * @param from The later action's bytes.
 */
typedef void tb_history_merge(void *into, const void *from, void *user);

/** @brief An action, as it is pushed. */
typedef struct tb_history_action
{
    /** What a menu calls it: "Move", for "Undo Move". Copied; NULL for
     * none. */
    const char *name;
    const void *data;          /**< What changed; copied. NULL when `size` is 0. */
    size_t size;               /**< Bytes of `data`. */
    tb_history_function *undo; /**< Takes the change back. Required. */
    tb_history_function *redo; /**< Makes it again. Required. */
    /** Optional: called once when the action is released, taken back or
     * not, for what its bytes own. */
    tb_history_function *release;
    /** Not 0: actions pushed one after another with this key, of the same
     * size, are one step until tb_history_seal(). */
    uintptr_t merge;
    /** How a later action of the key is taken into an earlier one. NULL
     * keeps the earlier one's bytes and calls the later one's `release`,
     * which is right when `redo` reads where it ends from elsewhere. */
    tb_history_merge *merge_into;
} tb_history_action;

/** @brief How a history is made. Zero is every default. */
typedef struct tb_history_options
{
    size_t limit; /**< Steps kept at most; 0 is #TB_HISTORY_DEFAULT_LIMIT. */
    void *user;   /**< Given to every function of its actions. */
} tb_history_options;

/** @brief The steps a history keeps by default. */
#define TB_HISTORY_DEFAULT_LIMIT ((size_t)256)

/**
 * @brief Make a history with nothing in it, saved as it is.
 * @param options Optional.
 * @return The history, the caller's to release with tb_history_destroy(); never NULL. Running out
 * of memory ends the process.
 * @par Threading Thread-safe.
 */
TB_API tb_history *tb_history_create(const tb_history_options *options);

/** @brief Release a history and every action in it.
 * @param history Optional; NULL does nothing. */
TB_API void tb_history_destroy(tb_history *history);

/**
 * @brief Record an action whose edit is done: a step of its own, part of
 * the group that is open, or merged into the action before it. What could
 * be made again is released.
 *
 * Called from inside an action's own `undo` or `redo`, it records
 * nothing: taking a change back through the functions that make it must
 * not make history of its own.
 *
 * @param history Required.
 * @param action Required; `undo` and `redo` are required.
 */
TB_API void tb_history_push(tb_history *history, const tb_history_action *action);

/**
 * @brief Open a group: the actions pushed until tb_history_end() are one
 * step, taken back in the order they were made, last first. Groups nest,
 * and the outermost is the step.
 * @param history Required.
 * @param name What a menu calls the step; copied; NULL takes the first
 * action's.
 */
TB_API void tb_history_begin(tb_history *history, const char *name);

/** @brief Close the group opened last. A group nothing was pushed in
 * leaves no step. Without one open, it does nothing.
 * @param history Required. */
TB_API void tb_history_end(tb_history *history);

/** @brief End a gesture: the next action starts a step, whatever its merge
 * key.
 * @param history Required. */
TB_API void tb_history_seal(tb_history *history);

/**
 * @brief Take back the last step.
 * @param history Required.
 * @return false when there is none, a group is open, or it is called from
 * inside an action's function.
 */
TB_API bool tb_history_undo(tb_history *history);

/** @brief Make again the step taken back last.
 * @param history Required.
 * @return As tb_history_undo(). */
TB_API bool tb_history_redo(tb_history *history);

/** @brief How many steps there are to take back.
 * @param history Required.
 * @return The number of steps; an open group with an action in it counts as one. */
TB_API size_t tb_history_undo_count(const tb_history *history);

/** @brief How many steps there are to make again.
 * @param history Required.
 * @return The number of steps taken back that can be made again. */
TB_API size_t tb_history_redo_count(const tb_history *history);

/** @brief The name of the step tb_history_undo() would take back.
 * @param history Required.
 * @return Borrowed until the history changes; empty when there is none, or it has no name. Never
 * NULL. */
TB_API const char *tb_history_undo_name(const tb_history *history);

/** @brief The name of the step tb_history_redo() would make again.
 * @param history Required.
 * @return As tb_history_undo_name(). */
TB_API const char *tb_history_redo_name(const tb_history *history);

/** @brief Say that what is edited was saved as it is now.
 * @param history Required. */
TB_API void tb_history_mark_saved(tb_history *history);

/** @brief Whether what is edited is as it was last saved: nothing was done
 * since, or as much was taken back as was done. A history whose saved
 * state was released, by its limit or by a new action after steps were
 * taken back past it, never is until it is marked again.
 * @param history Required.
 * @return true when it is; false when it is not, or can no longer be. */
TB_API bool tb_history_saved(const tb_history *history);

/** @brief Release every action, as when what they point to is gone. The
 * saved mark is kept only if the history was saved.
 * @param history Required. */
TB_API void tb_history_clear(tb_history *history);

#endif
