/* Cancellation tokens: what a token says before and after it is cancelled,
 * who is woken, how cancelling goes from a token to the tokens made from
 * it, and the token that a request to stop cancels. */
#include "badger/cancel.h"

#include "badger/assert.h"
#include "badger/platform.h"
#include "badger/shutdown.h"
#include "badger/thread.h"

#include "badger/test.h"
#include "test_allocator.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* A wait that is meant to pass with nothing cancelled. */
#define SHORT_WAIT_NANOSECONDS ((uint64_t)20000000)

/* Work asks a token it may not have been given: no token is one that is
 * never cancelled. */
TB_TEST(core_cancel, no_token_is_never_cancelled)
{
    TB_TEST_EXPECT(!tb_cancel_is_cancelled(NULL));
    TB_TEST_EXPECT_UINT(tb_cancel_reason_of(NULL), ==, TB_CANCEL_NONE);
    tb_cancel_destroy(NULL);
}

/* The first reason is the one the work reports, whoever cancels after. */
TB_TEST(core_cancel, a_token_is_cancelled_once_and_keeps_its_first_reason)
{
    tb_cancel *token = tb_cancel_create(NULL);

    TB_TEST_EXPECT(!tb_cancel_is_cancelled(token));
    TB_TEST_EXPECT_UINT(tb_cancel_reason_of(token), ==, TB_CANCEL_NONE);
    TB_TEST_EXPECT(tb_cancel_request(token, TB_CANCEL_TIMEOUT));
    TB_TEST_EXPECT(tb_cancel_is_cancelled(token));
    TB_TEST_EXPECT(!tb_cancel_request(token, TB_CANCEL_REQUESTED));
    TB_TEST_EXPECT_UINT(tb_cancel_reason_of(token), ==, TB_CANCEL_TIMEOUT);
    tb_cancel_destroy(token);
}

/* An application names its own reasons, from TB_CANCEL_APPLICATION up, and
 * gets them back. */
TB_TEST(core_cancel, an_application_reason_is_kept_as_given)
{
    const tb_cancel_reason quota_exceeded = (tb_cancel_reason)(TB_CANCEL_APPLICATION + 7);
    tb_cancel *token = tb_cancel_create(NULL);

    TB_TEST_EXPECT(tb_cancel_request(token, quota_exceeded));
    TB_TEST_EXPECT_UINT(tb_cancel_reason_of(token), ==, quota_exceeded);
    tb_cancel_destroy(token);
}

/* A token's memory comes from the allocator it was given, and goes back to
 * it. */
TB_TEST(core_cancel, a_token_is_made_from_and_returned_to_its_allocator)
{
    tb_test_allocator tracker = TB_ZERO;
    const tb_allocator allocator = tb_test_allocator_start(&tracker);
    const tb_cancel_options options = {.allocator = &allocator};
    tb_cancel *token = tb_cancel_create(&options);

    TB_TEST_EXPECT_UINT(tracker.live_block_count, ==, 1);
    tb_cancel_destroy(token);
    TB_TEST_EXPECT_UINT(tracker.live_block_count, ==, 0);
    TB_TEST_EXPECT_STRING(tracker.first_violation, ==, "none");
}

/* A wait asks at once with a time of zero, ends by itself when its time has
 * passed, and returns at once on a token that is cancelled. */
TB_TEST(core_cancel, a_wait_ends_with_its_time_or_with_the_token)
{
    tb_cancel *token = tb_cancel_create(NULL);

    TB_TEST_EXPECT(!tb_cancel_wait(token, 0));
    const uint64_t start = tb_platform_clock_nanoseconds();
    TB_TEST_EXPECT(!tb_cancel_wait(token, SHORT_WAIT_NANOSECONDS));
    TB_TEST_EXPECT_UINT(tb_platform_clock_nanoseconds() - start, >=, SHORT_WAIT_NANOSECONDS);
    (void)tb_cancel_request(token, TB_CANCEL_REQUESTED);
    TB_TEST_EXPECT(tb_cancel_wait(token, TB_CANCEL_WAIT_FOREVER));
    TB_TEST_EXPECT(tb_cancel_wait(token, 0));
    tb_cancel_destroy(token);
}

typedef struct waiter
{
    tb_cancel *token;
    tb_platform_atomic_size started;
    bool woken;
} waiter;

static void wait_on_the_token(void *argument)
{
    waiter *waiting = (waiter *)argument;
    tb_platform_atomic_size_store(&waiting->started, 1);
    waiting->woken = tb_cancel_wait(waiting->token, TB_CANCEL_WAIT_FOREVER);
}

/* A worker with nothing to do sleeps on its token and stops at once: every
 * thread waiting on a token, or on one made from it, is woken when it is
 * cancelled. */
TB_TEST(core_cancel, cancelling_wakes_the_threads_that_wait_on_it_and_on_its_children)
{
    tb_cancel *parent = tb_cancel_create(NULL);
    const tb_cancel_options under_parent = {.parent = parent};
    tb_cancel *child = tb_cancel_create(&under_parent);
    waiter waiters[3] = {{.token = parent}, {.token = parent}, {.token = child}};
    tb_thread threads[3] = TB_ZERO;

    for (size_t index = 0; index < 3; index++)
    {
        tb_thread_create(&threads[index], wait_on_the_token, &waiters[index]);
    }
    for (size_t index = 0; index < 3; index++)
    {
        while (tb_platform_atomic_size_load(&waiters[index].started) == 0)
        {
            tb_thread_yield();
        }
    }
    TB_TEST_EXPECT(tb_cancel_request(parent, TB_CANCEL_SHUTDOWN));
    for (size_t index = 0; index < 3; index++)
    {
        tb_thread_join(&threads[index]);
        TB_TEST_EXPECT(waiters[index].woken);
    }
    tb_cancel_destroy(child);
    tb_cancel_destroy(parent);
}

/* A program has one token for its shutdown and a child for each operation:
 * cancelling the parent cancels every token below it with its reason, and
 * cancelling one operation leaves its parent and its siblings alone. */
TB_TEST(core_cancel, cancelling_goes_down_the_tree_and_never_up_or_across)
{
    tb_cancel *root = tb_cancel_create(NULL);
    const tb_cancel_options under_root = {.parent = root};
    tb_cancel *first = tb_cancel_create(&under_root);
    tb_cancel *second = tb_cancel_create(&under_root);
    const tb_cancel_options under_first = {.parent = first};
    tb_cancel *grandchild = tb_cancel_create(&under_first);

    TB_TEST_EXPECT(tb_cancel_request(second, TB_CANCEL_REQUESTED));
    TB_TEST_EXPECT(!tb_cancel_is_cancelled(root));
    TB_TEST_EXPECT(!tb_cancel_is_cancelled(first));
    TB_TEST_EXPECT(!tb_cancel_is_cancelled(grandchild));

    TB_TEST_EXPECT(tb_cancel_request(root, TB_CANCEL_SHUTDOWN));
    TB_TEST_EXPECT_UINT(tb_cancel_reason_of(first), ==, TB_CANCEL_SHUTDOWN);
    TB_TEST_EXPECT_UINT(tb_cancel_reason_of(grandchild), ==, TB_CANCEL_SHUTDOWN);
    /* The one cancelled alone keeps the reason it was cancelled with. */
    TB_TEST_EXPECT_UINT(tb_cancel_reason_of(second), ==, TB_CANCEL_REQUESTED);

    tb_cancel_destroy(grandchild);
    tb_cancel_destroy(second);
    tb_cancel_destroy(first);
    tb_cancel_destroy(root);
}

/* Work started after its program was asked to stop does not start: a token
 * made from a cancelled one is cancelled, with the same reason. */
TB_TEST(core_cancel, a_token_made_from_a_cancelled_one_is_cancelled)
{
    tb_cancel *parent = tb_cancel_create(NULL);
    const tb_cancel_options under_parent = {.parent = parent};

    (void)tb_cancel_request(parent, TB_CANCEL_FAILED);
    tb_cancel *child = tb_cancel_create(&under_parent);
    TB_TEST_EXPECT_UINT(tb_cancel_reason_of(child), ==, TB_CANCEL_FAILED);
    tb_cancel_destroy(child);
    tb_cancel_destroy(parent);
}

/* An operation that ends takes its token with it: the parent forgets a
 * child that was destroyed, wherever it was among the others, and cancels
 * those that are left. */
TB_TEST(core_cancel, a_destroyed_child_is_forgotten_by_its_parent)
{
    tb_cancel *parent = tb_cancel_create(NULL);
    const tb_cancel_options under_parent = {.parent = parent};
    tb_cancel *children[4] = {0};

    for (size_t index = 0; index < 4; index++)
    {
        children[index] = tb_cancel_create(&under_parent);
    }
    /* The newest, one in the middle, and the oldest. */
    tb_cancel_destroy(children[3]);
    tb_cancel_destroy(children[1]);
    tb_cancel_destroy(children[0]);
    TB_TEST_EXPECT(tb_cancel_request(parent, TB_CANCEL_REQUESTED));
    TB_TEST_EXPECT(tb_cancel_is_cancelled(children[2]));
    tb_cancel_destroy(children[2]);
    tb_cancel_destroy(parent);
}

static void destroy_it(void *context)
{
    tb_cancel_destroy((tb_cancel *)context);
}

/* A parent destroyed first would leave its children pointing at freed
 * memory. */
TB_TEST(core_cancel, destroying_a_token_before_its_children_is_a_contract_violation)
{
    tb_cancel *parent = tb_cancel_create(NULL);
    const tb_cancel_options under_parent = {.parent = parent};
    tb_cancel *child = tb_cancel_create(&under_parent);

    if (tb_assert_library_enabled())
    {
        TB_TEST_EXPECT_TRAP(destroy_it, parent,
                            "a token is destroyed after the tokens made from it");
    }
    tb_cancel_destroy(child);
    tb_cancel_destroy(parent);
}

typedef struct asker
{
    const tb_cancel *token;
    size_t asked;
} asker;

static void ask_until_cancelled(void *argument)
{
    asker *asking = (asker *)argument;
    while (!tb_cancel_is_cancelled(asking->token))
    {
        asking->asked += 1;
        tb_thread_yield();
    }
}

/* Work on several threads asks one token while another thread cancels it:
 * each sees it, and stops. Run under ThreadSanitizer, this is the check
 * that asking takes no lock and races nothing. */
TB_TEST(core_cancel, threads_that_ask_a_token_all_see_it_cancelled)
{
    tb_cancel *token = tb_cancel_create(NULL);
    asker askers[4] = {{.token = token}, {.token = token}, {.token = token}, {.token = token}};
    tb_thread threads[4] = TB_ZERO;

    for (size_t index = 0; index < 4; index++)
    {
        tb_thread_create(&threads[index], ask_until_cancelled, &askers[index]);
    }
    tb_platform_sleep(SHORT_WAIT_NANOSECONDS);
    (void)tb_cancel_request(token, TB_CANCEL_REQUESTED);
    for (size_t index = 0; index < 4; index++)
    {
        tb_thread_join(&threads[index]);
    }
    TB_TEST_EXPECT(tb_cancel_is_cancelled(token));
    tb_cancel_destroy(token);
}

/* The one call a command-line program makes: its token is cancelled when
 * the program is asked to stop, whatever asked, and so is work under it. */
TB_TEST(core_cancel, a_token_for_shutdown_is_cancelled_by_a_request_to_stop)
{
    tb_cancel *token = NULL;

    TB_TEST_REQUIRE_UINT(tb_cancel_create_for_shutdown(NULL, &token), ==, TB_SHUTDOWN_OK);
    TB_TEST_REQUIRE(token != NULL);
    const tb_cancel_options under_token = {.parent = token};
    tb_cancel *operation = tb_cancel_create(&under_token);

    TB_TEST_EXPECT(!tb_cancel_is_cancelled(token));
    tb_shutdown_request(TB_SHUTDOWN_INTERRUPT);
    TB_TEST_EXPECT_UINT(tb_cancel_reason_of(token), ==, TB_CANCEL_SHUTDOWN);
    TB_TEST_EXPECT_UINT(tb_cancel_reason_of(operation), ==, TB_CANCEL_SHUTDOWN);
    /* What asked is the shutdown interface's to say. */
    TB_TEST_EXPECT_UINT(tb_shutdown_requested(), ==, TB_SHUTDOWN_INTERRUPT);

    tb_cancel_destroy(operation);
    tb_cancel_destroy(token);
}

/* The token holds the shutdown interface for as long as it lives, and no
 * longer: once it is destroyed nothing is held, and a request made while
 * another holder remains is not told to it. */
TB_TEST(core_cancel, a_token_for_shutdown_holds_the_interface_until_it_is_destroyed)
{
    tb_cancel *token = NULL;

    TB_TEST_REQUIRE_UINT(tb_shutdown_acquire(), ==, TB_SHUTDOWN_OK);
    TB_TEST_REQUIRE_UINT(tb_cancel_create_for_shutdown(NULL, &token), ==, TB_SHUTDOWN_OK);
    tb_shutdown_release();
    /* The token's own hold keeps the interface working. */
    tb_shutdown_request(TB_SHUTDOWN_TERMINATE);
    TB_TEST_EXPECT(tb_cancel_is_cancelled(token));
    tb_cancel_destroy(token);
    TB_TEST_EXPECT_UINT(tb_shutdown_requested(), ==, TB_SHUTDOWN_NONE);
}

/* A program that was asked to stop before it made its token must not start
 * its work: the token is made cancelled. */
TB_TEST(core_cancel, a_token_for_shutdown_made_after_a_request_is_cancelled)
{
    tb_cancel *token = NULL;

    TB_TEST_REQUIRE_UINT(tb_shutdown_acquire(), ==, TB_SHUTDOWN_OK);
    tb_shutdown_request(TB_SHUTDOWN_HANGUP);
    TB_TEST_REQUIRE_UINT(tb_cancel_create_for_shutdown(NULL, &token), ==, TB_SHUTDOWN_OK);
    TB_TEST_EXPECT_UINT(tb_cancel_reason_of(token), ==, TB_CANCEL_SHUTDOWN);
    tb_cancel_destroy(token);
    tb_shutdown_release();
}

static void hear_nothing(tb_shutdown_reason reason, void *context)
{
    (void)reason;
    (void)context;
}

/* When the shutdown interface has no room for another listener, no token is
 * made and nothing is left held: the caller is told why. */
TB_TEST(core_cancel, a_token_for_shutdown_is_refused_when_nothing_more_can_listen)
{
    int contexts[TB_SHUTDOWN_LISTENER_LIMIT] = {0};
    tb_cancel *token = NULL;

    TB_TEST_REQUIRE_UINT(tb_shutdown_acquire(), ==, TB_SHUTDOWN_OK);
    for (size_t index = 0; index < TB_SHUTDOWN_LISTENER_LIMIT; index++)
    {
        TB_TEST_REQUIRE_UINT(tb_shutdown_listen(hear_nothing, &contexts[index]), ==,
                             TB_SHUTDOWN_OK);
    }
    TB_TEST_EXPECT_UINT(tb_cancel_create_for_shutdown(NULL, &token), ==, TB_SHUTDOWN_TOO_MANY);
    TB_TEST_EXPECT(token == NULL);
    tb_shutdown_release();
    TB_TEST_EXPECT_UINT(tb_shutdown_requested(), ==, TB_SHUTDOWN_NONE);
}

/* A message says why work stopped, so every reason has a name. */
TB_TEST(core_cancel, reasons_have_names)
{
    TB_TEST_EXPECT_STRING(tb_cancel_reason_name(TB_CANCEL_NONE), ==, "not cancelled");
    TB_TEST_EXPECT_STRING(tb_cancel_reason_name(TB_CANCEL_REQUESTED), ==, "cancelled");
    TB_TEST_EXPECT_STRING(tb_cancel_reason_name(TB_CANCEL_SHUTDOWN), ==, "asked to stop");
    TB_TEST_EXPECT_STRING(tb_cancel_reason_name(TB_CANCEL_TIMEOUT), ==, "timed out");
    TB_TEST_EXPECT_STRING(tb_cancel_reason_name(TB_CANCEL_FAILED), ==, "abandoned");
    TB_TEST_EXPECT_STRING(tb_cancel_reason_name(TB_CANCEL_APPLICATION), ==, "application reason");
    TB_TEST_EXPECT_STRING(tb_cancel_reason_name((tb_cancel_reason)(TB_CANCEL_APPLICATION + 3)), ==,
                          "application reason");
    TB_TEST_EXPECT_STRING(tb_cancel_reason_name((tb_cancel_reason)99), ==, "unknown reason");
}
