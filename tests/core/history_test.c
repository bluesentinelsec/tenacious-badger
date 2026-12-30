/* The history of a tool's edits: actions taken back and made again in
 * order, what could be made again ended by a new action, groups as one
 * step, the actions of a gesture merged, a saved mark that follows the
 * user back and forth, a limit, and every action released once. */
#include "badger/test.h"

#include "badger/history.h"
#include "badger/memory.h"

#include <stddef.h>
#include <stdint.h>

/* What the tests edit: a number, changed by actions that say what it was
 * and what it became. */
typedef struct change
{
    int32_t *target;
    int32_t from;
    int32_t to;
} change;

static size_t released = 0;

static void change_back(const void *data, void *user)
{
    const change *const made = data;

    (void)user;
    *made->target = made->from;
}

static void change_again(const void *data, void *user)
{
    const change *const made = data;

    (void)user;
    *made->target = made->to;
}

static void change_released(const void *data, void *user)
{
    (void)data;
    (void)user;
    released++;
}

static void change_merge(void *into, const void *from, void *user)
{
    change *const earlier = into;
    const change *const later = from;

    (void)user;
    earlier->to = later->to;
}

/* Set the number, and record that it was set. */
static void set(tb_history *history, int32_t *target, int32_t value, const char *name,
                uintptr_t merge)
{
    const change made = {.target = target, .from = *target, .to = value};

    *target = value;
    tb_history_push(history, &(tb_history_action){.name = name,
                                                  .data = &made,
                                                  .size = sizeof(made),
                                                  .undo = change_back,
                                                  .redo = change_again,
                                                  .release = change_released,
                                                  .merge = merge,
                                                  .merge_into = change_merge});
}

/* Actions are taken back last first and made again first first, and a new
 * action ends what could be made again. */
TB_TEST(core_history, actions_are_taken_back_and_made_again_in_order)
{
    tb_history *const history = tb_history_create(NULL);
    int32_t value = 0;

    TB_TEST_EXPECT(!tb_history_undo(history));
    TB_TEST_EXPECT(!tb_history_redo(history));
    TB_TEST_EXPECT_STRING(tb_history_undo_name(history), ==, "");
    TB_TEST_EXPECT_STRING(tb_history_redo_name(history), ==, "");
    set(history, &value, 1, "One", 0);
    set(history, &value, 2, "Two", 0);
    set(history, &value, 3, NULL, 0);
    TB_TEST_EXPECT_UINT(tb_history_undo_count(history), ==, 3);
    TB_TEST_EXPECT_STRING(tb_history_undo_name(history), ==, "");

    TB_TEST_EXPECT(tb_history_undo(history));
    TB_TEST_EXPECT_INT(value, ==, 2);
    TB_TEST_EXPECT_STRING(tb_history_undo_name(history), ==, "Two");
    TB_TEST_EXPECT_STRING(tb_history_redo_name(history), ==, "");
    TB_TEST_EXPECT(tb_history_undo(history));
    TB_TEST_EXPECT_INT(value, ==, 1);
    TB_TEST_EXPECT_STRING(tb_history_redo_name(history), ==, "Two");
    TB_TEST_EXPECT_UINT(tb_history_redo_count(history), ==, 2);
    TB_TEST_EXPECT(tb_history_redo(history));
    TB_TEST_EXPECT_INT(value, ==, 2);

    /* A new action: the third can no longer be made again. */
    released = 0;
    set(history, &value, 9, "Nine", 0);
    TB_TEST_EXPECT_UINT(released, ==, 1);
    TB_TEST_EXPECT_UINT(tb_history_redo_count(history), ==, 0);
    TB_TEST_EXPECT(!tb_history_redo(history));
    TB_TEST_EXPECT(tb_history_undo(history));
    TB_TEST_EXPECT(tb_history_undo(history));
    TB_TEST_EXPECT(tb_history_undo(history));
    TB_TEST_EXPECT_INT(value, ==, 0);
    TB_TEST_EXPECT(!tb_history_undo(history));
    released = 0;
    tb_history_destroy(history);
    TB_TEST_EXPECT_UINT(released, ==, 3);
    tb_history_destroy(NULL);
}

/* The actions of a group are one step, taken back last first; groups nest,
 * and a group of nothing leaves no step. */
TB_TEST(core_history, a_group_is_one_step)
{
    tb_history *const history = tb_history_create(NULL);
    int32_t first = 0;
    int32_t second = 0;

    tb_history_begin(history, "Move both");
    set(history, &first, 5, "ignored", 0);
    tb_history_begin(history, "inner");
    set(history, &second, 7, NULL, 0);
    set(history, &first, 6, NULL, 0);
    tb_history_end(history);
    /* While it is open, nothing is taken back. */
    TB_TEST_EXPECT(!tb_history_undo(history));
    tb_history_end(history);
    TB_TEST_EXPECT_UINT(tb_history_undo_count(history), ==, 1);
    TB_TEST_EXPECT_STRING(tb_history_undo_name(history), ==, "Move both");
    TB_TEST_EXPECT(tb_history_undo(history));
    TB_TEST_EXPECT_INT(first, ==, 0);
    TB_TEST_EXPECT_INT(second, ==, 0);
    TB_TEST_EXPECT(tb_history_redo(history));
    TB_TEST_EXPECT_INT(first, ==, 6);
    TB_TEST_EXPECT_INT(second, ==, 7);

    /* Unnamed, a group takes its first action's name. */
    tb_history_begin(history, NULL);
    set(history, &first, 1, "Reset", 0);
    tb_history_end(history);
    TB_TEST_EXPECT_STRING(tb_history_undo_name(history), ==, "Reset");
    /* Of nothing, it is no step; and an end without a beginning is nothing. */
    tb_history_begin(history, "Empty");
    tb_history_end(history);
    tb_history_end(history);
    TB_TEST_EXPECT_UINT(tb_history_undo_count(history), ==, 2);
    tb_history_destroy(history);
}

/* Actions of one key pushed one after another are one step, from where the
 * first started to where the last ended, until the gesture is sealed. */
TB_TEST(core_history, the_actions_of_a_gesture_merge)
{
    tb_history *const history = tb_history_create(NULL);
    int32_t value = 10;
    int32_t other = 0;

    released = 0;
    for (int32_t step = 11; step <= 20; step++)
    {
        set(history, &value, step, "Drag", 42);
    }
    TB_TEST_EXPECT_UINT(tb_history_undo_count(history), ==, 1);
    TB_TEST_EXPECT(tb_history_undo(history));
    TB_TEST_EXPECT_INT(value, ==, 10);
    TB_TEST_EXPECT(tb_history_redo(history));
    TB_TEST_EXPECT_INT(value, ==, 20);

    /* Sealed, the next of the key is a step of its own; so is another
     * key's, and one after a step was taken back and made again. */
    tb_history_seal(history);
    set(history, &value, 21, "Drag", 42);
    set(history, &value, 22, "Drag", 42);
    set(history, &other, 1, "Other", 43);
    set(history, &value, 23, "Drag", 42);
    TB_TEST_EXPECT_UINT(tb_history_undo_count(history), ==, 4);
    TB_TEST_EXPECT(tb_history_undo(history));
    TB_TEST_EXPECT(tb_history_redo(history));
    set(history, &value, 24, "Drag", 42);
    TB_TEST_EXPECT_UINT(tb_history_undo_count(history), ==, 5);
    /* A group never merges, nor does an action into a group. */
    tb_history_begin(history, "Group");
    set(history, &value, 25, NULL, 42);
    set(history, &value, 26, NULL, 42);
    tb_history_end(history);
    set(history, &value, 27, "Drag", 42);
    TB_TEST_EXPECT_UINT(tb_history_undo_count(history), ==, 7);
    TB_TEST_EXPECT(tb_history_undo(history));
    TB_TEST_EXPECT(tb_history_undo(history));
    TB_TEST_EXPECT_INT(value, ==, 24);
    tb_history_destroy(history);
}

static void merged_away(const void *data, void *user)
{
    int32_t *const count = user;

    (void)data;
    (*count)++;
}

/* Without a function to merge with, the earlier action is kept as it is
 * and the later one released; actions of other sizes never merge. */
TB_TEST(core_history, a_merge_without_a_function_keeps_the_earlier_action)
{
    int32_t dropped = 0;
    tb_history *const history = tb_history_create(&(tb_history_options){.user = &dropped});
    const int32_t small = 1;
    const int64_t large = 2;

    for (int32_t index = 0; index < 3; index++)
    {
        tb_history_push(history, &(tb_history_action){.data = &small,
                                                      .size = sizeof(small),
                                                      .undo = merged_away,
                                                      .redo = merged_away,
                                                      .release = merged_away,
                                                      .merge = 7});
    }
    TB_TEST_EXPECT_UINT(tb_history_undo_count(history), ==, 1);
    TB_TEST_EXPECT_INT(dropped, ==, 2);
    tb_history_push(history, &(tb_history_action){.data = &large,
                                                  .size = sizeof(large),
                                                  .undo = merged_away,
                                                  .redo = merged_away,
                                                  .merge = 7});
    /* An action of no bytes is one too. */
    tb_history_push(history,
                    &(tb_history_action){.undo = merged_away, .redo = merged_away, .merge = 7});
    TB_TEST_EXPECT_UINT(tb_history_undo_count(history), ==, 3);
    tb_history_destroy(history);
}

/* The saved mark follows the user: saved when as much was taken back as
 * was done since, and never again once the saved state can no longer be
 * reached. */
TB_TEST(core_history, a_saved_mark_follows_the_user_back_and_forth)
{
    tb_history *const history = tb_history_create(NULL);
    int32_t value = 0;

    TB_TEST_EXPECT(tb_history_saved(history));
    set(history, &value, 1, NULL, 0);
    TB_TEST_EXPECT(!tb_history_saved(history));
    tb_history_mark_saved(history);
    TB_TEST_EXPECT(tb_history_saved(history));
    set(history, &value, 2, NULL, 0);
    TB_TEST_EXPECT(!tb_history_saved(history));
    TB_TEST_EXPECT(tb_history_undo(history));
    TB_TEST_EXPECT(tb_history_saved(history));
    TB_TEST_EXPECT(tb_history_undo(history));
    TB_TEST_EXPECT(!tb_history_saved(history));
    TB_TEST_EXPECT(tb_history_redo(history));
    TB_TEST_EXPECT(tb_history_saved(history));

    /* Taken back past the saved state, then edited: it is gone. */
    TB_TEST_EXPECT(tb_history_undo(history));
    set(history, &value, 5, NULL, 0);
    TB_TEST_EXPECT(!tb_history_saved(history));
    TB_TEST_EXPECT(tb_history_undo(history));
    TB_TEST_EXPECT(!tb_history_saved(history));
    tb_history_mark_saved(history);
    TB_TEST_EXPECT(tb_history_saved(history));

    /* A gesture after saving is a change, though it adds to a step's key. */
    set(history, &value, 6, NULL, 9);
    tb_history_mark_saved(history);
    set(history, &value, 7, NULL, 9);
    TB_TEST_EXPECT(!tb_history_saved(history));
    TB_TEST_EXPECT_UINT(tb_history_undo_count(history), ==, 2);

    /* Cleared while saved, it is saved; cleared while not, it is not. */
    tb_history_mark_saved(history);
    tb_history_clear(history);
    TB_TEST_EXPECT(tb_history_saved(history));
    TB_TEST_EXPECT_UINT(tb_history_undo_count(history), ==, 0);
    set(history, &value, 8, NULL, 0);
    tb_history_clear(history);
    TB_TEST_EXPECT(!tb_history_saved(history));
    tb_history_destroy(history);
}

/* Beyond its limit a history releases its oldest steps, and a state saved
 * before them can no longer be reached. */
TB_TEST(core_history, a_history_keeps_its_newest_steps)
{
    tb_history *const history = tb_history_create(&(tb_history_options){.limit = 4});
    int32_t value = 0;

    released = 0;
    for (int32_t step = 1; step <= 10; step++)
    {
        set(history, &value, step, NULL, 0);
    }
    TB_TEST_EXPECT_UINT(tb_history_undo_count(history), ==, 4);
    TB_TEST_EXPECT_UINT(released, ==, 6);
    while (tb_history_undo(history))
    {
    }
    TB_TEST_EXPECT_INT(value, ==, 6);
    /* It was saved with nothing done; that state is behind the limit. */
    TB_TEST_EXPECT(!tb_history_saved(history));
    tb_history_destroy(history);
}

static void pushes_again(const void *data, void *user)
{
    tb_history *const history = *(tb_history *const *)data;
    const int32_t nothing = 0;

    (void)user;
    /* Taking a change back through the code that makes changes must not
     * make history, nor take more back. */
    tb_history_push(history, &(tb_history_action){.data = &nothing,
                                                  .size = sizeof(nothing),
                                                  .undo = change_released,
                                                  .redo = change_released});
    TB_TEST_EXPECT(!tb_history_undo(history));
    TB_TEST_EXPECT(!tb_history_redo(history));
}

/* An action's function that edits through the code that records edits
 * records nothing. */
TB_TEST(core_history, an_action_taken_back_makes_no_history_of_its_own)
{
    tb_history *const history = tb_history_create(NULL);

    tb_history_push(history, &(tb_history_action){.data = &history,
                                                  .size = sizeof(history),
                                                  .undo = pushes_again,
                                                  .redo = pushes_again});
    TB_TEST_EXPECT(tb_history_undo(history));
    TB_TEST_EXPECT_UINT(tb_history_undo_count(history), ==, 0);
    TB_TEST_EXPECT_UINT(tb_history_redo_count(history), ==, 1);
    TB_TEST_EXPECT(tb_history_redo(history));
    TB_TEST_EXPECT_UINT(tb_history_undo_count(history), ==, 1);
    tb_history_destroy(history);
}
