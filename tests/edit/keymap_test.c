/* badger/keymap.h: keystrokes read and written as text; sequences such as
 * Escape and C-x C-s resolved a key at a time; prefixes that conflict
 * refused; rebinding and redefining while keys are part way through; and a
 * help listing written from what is bound. */
#include "badger/keymap.h"
#include "badger/text_builder.h"

#include "badger/test.h"
#include "test_allocator.h"

/* What the test actions did, a letter for each call. */
typedef struct journal
{
    char calls[32];
    size_t count;
    size_t last_keys;
} journal;

static void note(void *target, const tb_keystroke *keys, size_t count, void *user)
{
    journal *record = (journal *)target;
    const char *letter = (const char *)user;
    (void)keys;
    if (record->count + 1u < sizeof(record->calls))
    {
        record->calls[record->count] = letter[0];
        record->count++;
    }
    record->last_keys = count;
}

static void define(tb_keymap *keymap, const char *name, const char *letter)
{
    tb_keymap_action action = {0};
    action.name = name;
    action.description = NULL;
    action.function = note;
    action.user = (void *)(uintptr_t)letter;
    TB_TEST_REQUIRE_INT(tb_keymap_define(keymap, &action), ==, TB_KEYMAP_OK);
}

static void bind(tb_keymap *keymap, const char *keys, const char *name)
{
    TB_TEST_REQUIRE_INT(tb_keymap_bind_text(keymap, keys, name, NULL), ==, TB_KEYMAP_OK);
}

/* Feed the keys a text names, one at a time, and invoke what they bind. */
static tb_keymap_outcome feed_text(const tb_keymap *keymap, tb_keymap_state *state,
                                   const char *text, journal *record)
{
    tb_keystroke keys[TB_KEYMAP_SEQUENCE_MAX] = TB_ZERO;
    size_t count = 0;
    TB_TEST_REQUIRE(
        tb_keystroke_parse(tb_text_from_cstr(text), keys, TB_KEYMAP_SEQUENCE_MAX, &count, NULL));
    tb_keymap_outcome outcome = TB_KEYMAP_UNBOUND;
    for (size_t index = 0; index < count; index++)
    {
        tb_keymap_match match = TB_ZERO;
        outcome = tb_keymap_feed(keymap, state, &keys[index], &match);
        TB_TEST_EXPECT_INT(match.outcome, ==, outcome);
        if (outcome == TB_KEYMAP_BOUND)
        {
            tb_keymap_invoke(&match, record);
        }
    }
    return outcome;
}

/* ---------------------------------------------------------------------------
 * Keystrokes as text.
 * ------------------------------------------------------------------------- */

static void expect_round_trip(const char *text)
{
    tb_keystroke keys[TB_KEYMAP_SEQUENCE_MAX] = TB_ZERO;
    size_t count = 0;
    TB_TEST_REQUIRE(
        tb_keystroke_parse(tb_text_from_cstr(text), keys, TB_KEYMAP_SEQUENCE_MAX, &count, NULL));
    tb_text_builder written = TB_TEXT_BUILDER_INIT;
    tb_keystroke_format(keys, count, &written);
    TB_TEST_EXPECT(tb_text_equal(tb_text_builder_text(&written), tb_text_from_cstr(text)));
    tb_text_builder_release(&written);
}

TB_TEST(keymap, keystrokes_as_text)
{
    tb_keystroke keys[TB_KEYMAP_SEQUENCE_MAX] = TB_ZERO;
    size_t count = 0;
    TB_TEST_REQUIRE(tb_keystroke_parse(TB_TEXT("C-x C-s"), keys, 4, &count, NULL));
    TB_TEST_REQUIRE_UINT(count, ==, 2);
    const tb_keystroke control_x = TB_KEYSTROKE_CHAR('x', TB_KEYSTROKE_CONTROL);
    TB_TEST_EXPECT(tb_keystroke_equal(&keys[0], &control_x));
    TB_TEST_REQUIRE(tb_keystroke_parse(TB_TEXT("M-C-Left"), keys, 4, &count, NULL));
    const tb_keystroke left =
        TB_KEYSTROKE_KEY(TB_KEYSTROKE_LEFT, TB_KEYSTROKE_CONTROL | TB_KEYSTROKE_ALT);
    TB_TEST_EXPECT(tb_keystroke_equal(&keys[0], &left));
    TB_TEST_REQUIRE(tb_keystroke_parse(TB_TEXT("\xC3\xA9 Space -"), keys, 4, &count, NULL));
    TB_TEST_REQUIRE_UINT(count, ==, 3);
    TB_TEST_EXPECT_UINT(keys[0].scalar, ==, 0xE9);
    TB_TEST_EXPECT_UINT(keys[1].scalar, ==, ' ');
    TB_TEST_EXPECT_UINT(keys[2].scalar, ==, '-');
    expect_round_trip("C-x C-s");
    expect_round_trip("M-Backspace");
    expect_round_trip("C-M-s-S-F12");
    expect_round_trip("Escape");
    expect_round_trip("M-<");
    expect_round_trip("C-_");
    expect_round_trip("A");
    expect_round_trip("Space");
    expect_round_trip("S-Tab");
}

/* What is not keystrokes is refused, and where it goes wrong is said. */
TB_TEST(keymap, refusing_what_is_not_keystrokes)
{
    tb_keystroke keys[2] = TB_ZERO;
    size_t count = 0;
    size_t offset = 0;
    static const char *const wrong[] = {"",    "C-",    "X-a",  "Nope", "S-a",
                                        "C-A", "a b c", "C-x-", "\xC3"};
    for (size_t index = 0; index < TB_TEST_COUNT_OF(wrong); index++)
    {
        TB_TEST_EXPECT(
            !tb_keystroke_parse(tb_text_from_cstr(wrong[index]), keys, 2, &count, &offset));
    }
    /* Keystrokes may be apart by more than one space. */
    TB_TEST_EXPECT(tb_keystroke_parse(TB_TEXT("a  b"), keys, 2, &count, &offset));
    TB_TEST_EXPECT_UINT(count, ==, 2);
    TB_TEST_EXPECT(!tb_keystroke_parse(TB_TEXT("C-x Nope"), keys, 2, &count, &offset));
    TB_TEST_EXPECT_UINT(offset, ==, 4);
    /* Shift with a character is not counted: the character says it. */
    const tb_keystroke shifted = TB_KEYSTROKE_CHAR('A', TB_KEYSTROKE_SHIFT);
    const tb_keystroke plain = TB_KEYSTROKE_CHAR('A', 0);
    TB_TEST_EXPECT(tb_keystroke_equal(&shifted, &plain));
    const tb_keystroke shift_tab = TB_KEYSTROKE_KEY(TB_KEYSTROKE_TAB, TB_KEYSTROKE_SHIFT);
    const tb_keystroke tab = TB_KEYSTROKE_KEY(TB_KEYSTROKE_TAB, 0);
    TB_TEST_EXPECT(!tb_keystroke_equal(&shift_tab, &tab));
}

/* ---------------------------------------------------------------------------
 * Resolving keys.
 * ------------------------------------------------------------------------- */

/* A sequence waits for its keys, then names its action; Escape is a key of
 * its own; a key bound to nothing comes back for the caller. */
TB_TEST(keymap, sequences)
{
    tb_keymap *keymap = NULL;
    tb_keymap_create(NULL, &keymap);
    define(keymap, "save", "s");
    define(keymap, "quit", "q");
    define(keymap, "cancel", "c");
    bind(keymap, "C-x C-s", "save");
    bind(keymap, "C-x C-c", "quit");
    bind(keymap, "Escape", "cancel");
    tb_keymap_state state = TB_KEYMAP_STATE_INIT;
    journal record = TB_ZERO;
    TB_TEST_EXPECT_INT(feed_text(keymap, &state, "C-x", &record), ==, TB_KEYMAP_PENDING);
    TB_TEST_EXPECT_UINT(state.count, ==, 1);
    TB_TEST_EXPECT_INT(feed_text(keymap, &state, "C-s", &record), ==, TB_KEYMAP_BOUND);
    TB_TEST_EXPECT_UINT(record.last_keys, ==, 2);
    TB_TEST_EXPECT_UINT(state.count, ==, 0);
    TB_TEST_EXPECT_INT(feed_text(keymap, &state, "Escape", &record), ==, TB_KEYMAP_BOUND);
    TB_TEST_EXPECT_INT(feed_text(keymap, &state, "C-x C-c", &record), ==, TB_KEYMAP_BOUND);
    TB_TEST_EXPECT_STRING(record.calls, ==, "scq");

    /* A key that ends no sequence gives back every key fed. */
    tb_keymap_match match = TB_ZERO;
    const tb_keystroke control_x = TB_KEYSTROKE_CHAR('x', TB_KEYSTROKE_CONTROL);
    const tb_keystroke letter = TB_KEYSTROKE_CHAR('a', 0);
    TB_TEST_EXPECT_INT(tb_keymap_feed(keymap, &state, &control_x, &match), ==, TB_KEYMAP_PENDING);
    TB_TEST_EXPECT_INT(tb_keymap_feed(keymap, &state, &letter, &match), ==, TB_KEYMAP_UNBOUND);
    TB_TEST_EXPECT_UINT(match.count, ==, 2);
    TB_TEST_EXPECT_POINTER(match.action, ==, NULL);
    TB_TEST_EXPECT(tb_keystroke_equal(&match.keys[1], &letter));
    TB_TEST_EXPECT_INT(tb_keymap_feed(keymap, &state, &letter, &match), ==, TB_KEYMAP_UNBOUND);
    TB_TEST_EXPECT_UINT(match.count, ==, 1);

    TB_TEST_EXPECT_POINTER(tb_keymap_lookup(keymap, &control_x, 1), ==, NULL);
    tb_keymap_destroy(keymap);
    tb_keymap_destroy(NULL);
}

/* A key that begins a binding cannot be one, nor the reverse: refused, and
 * the binding in the way named; binding a sequence again rebinds it. */
TB_TEST(keymap, conflicts_and_prefixes)
{
    tb_keymap *keymap = NULL;
    tb_keymap_create(NULL, &keymap);
    define(keymap, "save", "s");
    define(keymap, "other", "o");
    bind(keymap, "C-x C-s", "save");
    tb_keymap_error error = TB_ZERO;
    TB_TEST_EXPECT_INT(tb_keymap_bind_text(keymap, "C-x", "other", &error), ==, TB_KEYMAP_CONFLICT);
    TB_TEST_EXPECT_INT(error.result, ==, TB_KEYMAP_CONFLICT);
    TB_TEST_REQUIRE_UINT(error.conflict_count, ==, 2);
    tb_text_builder written = TB_TEXT_BUILDER_INIT;
    tb_keystroke_format(error.conflict, error.conflict_count, &written);
    TB_TEST_EXPECT(tb_text_equal(tb_text_builder_text(&written), TB_TEXT("C-x C-s")));
    TB_TEST_EXPECT_INT(tb_keymap_bind_text(keymap, "C-x C-s C-a", "other", &error), ==,
                       TB_KEYMAP_CONFLICT);
    TB_TEST_EXPECT_INT(tb_keymap_bind_text(keymap, "C-x C-s", "nothing", &error), ==,
                       TB_KEYMAP_UNKNOWN_ACTION);
    TB_TEST_EXPECT_INT(tb_keymap_bind_text(keymap, "C-x Nope", "other", &error), ==,
                       TB_KEYMAP_INVALID_KEYS);
    TB_TEST_EXPECT_UINT(error.offset, ==, 4);
    TB_TEST_EXPECT_INT(tb_keymap_bind_text(keymap, "a b c d e", "other", &error), ==,
                       TB_KEYMAP_INVALID_KEYS);
    TB_TEST_EXPECT_UINT(tb_keymap_binding_count(keymap), ==, 1);

    /* Rebinding a sequence replaces its action, and keeps its place. */
    bind(keymap, "C-x C-s", "other");
    TB_TEST_EXPECT_UINT(tb_keymap_binding_count(keymap), ==, 1);
    tb_keymap_binding binding = TB_ZERO;
    tb_keymap_binding_at(keymap, 0, &binding);
    TB_TEST_EXPECT_STRING(binding.action->name, ==, "other");
    TB_TEST_EXPECT(tb_keymap_unbind(keymap, binding.keys, binding.count));
    TB_TEST_EXPECT(!tb_keymap_unbind(keymap, binding.keys, binding.count));
    bind(keymap, "C-x", "save");
    tb_text_builder_release(&written);
    tb_keymap_destroy(keymap);
}

/* Names are lower-case letters, digits and '-'. */
TB_TEST(keymap, action_names)
{
    tb_keymap *keymap = NULL;
    tb_keymap_create(NULL, &keymap);
    static const char *const wrong[] = {"", "Save", "save file", "save_file", "\xC3\xA9"};
    for (size_t index = 0; index < TB_TEST_COUNT_OF(wrong); index++)
    {
        tb_keymap_action action = {0};
        action.name = wrong[index];
        action.function = note;
        TB_TEST_EXPECT_INT(tb_keymap_define(keymap, &action), ==, TB_KEYMAP_INVALID_NAME);
    }
    TB_TEST_EXPECT_UINT(tb_keymap_action_count(keymap), ==, 0);
    TB_TEST_EXPECT(!tb_keymap_undefine(keymap, "save"));
    tb_keymap_destroy(keymap);
}

/* ---------------------------------------------------------------------------
 * Changes while it runs.
 * ------------------------------------------------------------------------- */

/* A key is rebound, and an action redefined, between keys and even part way
 * through a sequence: the next key resolves against the keymap as it is
 * then. Undefining an action unbinds its keys. */
TB_TEST(keymap, rebinding_while_it_runs)
{
    tb_keymap *keymap = NULL;
    tb_keymap_create(NULL, &keymap);
    define(keymap, "go", "a");
    define(keymap, "stop", "b");
    bind(keymap, "C-c C-c", "go");
    tb_keymap_state state = TB_KEYMAP_STATE_INIT;
    journal record = TB_ZERO;
    TB_TEST_EXPECT_INT(feed_text(keymap, &state, "C-c", &record), ==, TB_KEYMAP_PENDING);
    bind(keymap, "C-c C-c", "stop");
    TB_TEST_EXPECT_INT(feed_text(keymap, &state, "C-c", &record), ==, TB_KEYMAP_BOUND);
    /* Redefined: its bindings name the new function. */
    define(keymap, "stop", "z");
    TB_TEST_EXPECT_INT(feed_text(keymap, &state, "C-c C-c", &record), ==, TB_KEYMAP_BOUND);
    TB_TEST_EXPECT_STRING(record.calls, ==, "bz");
    TB_TEST_EXPECT_UINT(tb_keymap_action_count(keymap), ==, 2);
    TB_TEST_EXPECT(tb_keymap_undefine(keymap, "stop"));
    TB_TEST_EXPECT_UINT(tb_keymap_binding_count(keymap), ==, 0);
    TB_TEST_EXPECT_POINTER(tb_keymap_find(keymap, "stop"), ==, NULL);
    TB_TEST_EXPECT_INT(feed_text(keymap, &state, "C-c", &record), ==, TB_KEYMAP_UNBOUND);
    /* A sequence part way through whose binding goes is given back whole. */
    bind(keymap, "C-c C-c", "go");
    TB_TEST_EXPECT_INT(feed_text(keymap, &state, "C-c", &record), ==, TB_KEYMAP_PENDING);
    tb_keystroke keys[2] = TB_ZERO;
    size_t count = 0;
    TB_TEST_REQUIRE(tb_keystroke_parse(TB_TEXT("C-c C-c"), keys, 2, &count, NULL));
    TB_TEST_EXPECT(tb_keymap_unbind(keymap, keys, count));
    tb_keymap_match match = TB_ZERO;
    TB_TEST_EXPECT_INT(tb_keymap_feed(keymap, &state, &keys[1], &match), ==, TB_KEYMAP_UNBOUND);
    TB_TEST_EXPECT_UINT(match.count, ==, 2);
    tb_keymap_destroy(keymap);
}

/* ---------------------------------------------------------------------------
 * Discovery.
 * ------------------------------------------------------------------------- */

static void help_noop(void *target, const tb_keystroke *keys, size_t count, void *user)
{
    (void)target;
    (void)keys;
    (void)count;
    (void)user;
}

/* The listing is generated from the keymap alone: each bound action's
 * sequences, name and description, in the order defined; unbound actions
 * are not listed. */
TB_TEST(keymap, a_help_listing)
{
    tb_test_allocator tracker = TB_ZERO;
    const tb_allocator allocator = tb_test_allocator_start(&tracker);
    tb_keymap_options options = {0};
    options.allocator = &allocator;
    tb_keymap *keymap = NULL;
    tb_keymap_create(&options, &keymap);
    tb_keymap_action action = {0};
    action.function = help_noop;
    action.name = "save";
    action.description = "Save the file.";
    TB_TEST_REQUIRE_INT(tb_keymap_define(keymap, &action), ==, TB_KEYMAP_OK);
    action.name = "unused";
    action.description = "Never bound.";
    TB_TEST_REQUIRE_INT(tb_keymap_define(keymap, &action), ==, TB_KEYMAP_OK);
    action.name = "quit";
    action.description = NULL;
    TB_TEST_REQUIRE_INT(tb_keymap_define(keymap, &action), ==, TB_KEYMAP_OK);
    bind(keymap, "C-x C-s", "save");
    bind(keymap, "F2", "save");
    bind(keymap, "C-q", "quit");
    tb_text_builder help = TB_TEXT_BUILDER_INIT;
    tb_keymap_write_help(keymap, &help);
    static const char expected[] =
        "C-x C-s, F2           save                        Save the file.\n"
        "C-q                   quit\n";
    TB_TEST_EXPECT_STRING(tb_text_builder_text(&help).bytes, ==, expected);
    const tb_keymap_action *found = tb_keymap_find(keymap, "unused");
    TB_TEST_REQUIRE_POINTER(found, !=, NULL);
    TB_TEST_EXPECT_STRING(found->description, ==, "Never bound.");
    TB_TEST_EXPECT_STRING(tb_keymap_action_at(keymap, 2)->name, ==, "quit");
    tb_text_builder_release(&help);
    tb_keymap_destroy(keymap);
    TB_TEST_EXPECT_STRING(tracker.first_violation, ==, "none");
    TB_TEST_EXPECT_UINT(tracker.live_block_count, ==, 0);
}

TB_TEST(keymap, names)
{
    TB_TEST_EXPECT_STRING(tb_keymap_result_name(TB_KEYMAP_OK), ==, "ok");
    TB_TEST_EXPECT_STRING(tb_keymap_result_name(TB_KEYMAP_INVALID_NAME), ==, "invalid name");
    TB_TEST_EXPECT_STRING(tb_keymap_result_name(TB_KEYMAP_UNKNOWN_ACTION), ==, "unknown action");
    TB_TEST_EXPECT_STRING(tb_keymap_result_name(TB_KEYMAP_INVALID_KEYS), ==, "invalid keys");
    TB_TEST_EXPECT_STRING(tb_keymap_result_name(TB_KEYMAP_CONFLICT), ==, "conflict");
    TB_TEST_EXPECT_STRING(tb_keymap_result_name((tb_keymap_result)42), ==, "unknown result");
}
