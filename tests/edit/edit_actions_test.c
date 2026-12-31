/* badger/edit_actions.h: an editor driven entirely by keys through a
 * keymap, with no terminal: Emacs's keys, recalling and searching the
 * history with the buffer restored exactly, completion by Tab, entries of
 * several lines, pastes, actions of a program's own, and a help listing
 * generated from the primitives. */
#include "badger/edit_actions.h"
#include "badger/text_builder.h"
#include "badger/utf8.h"

#include "badger/test.h"
#include "test_allocator.h"

#include <string.h>

/* An editor of the primitives, as a program wires one. */
typedef struct editor
{
    tb_edit_buffer *buffer;
    tb_line_history *history;
    tb_completion *completion;
    tb_keymap *keymap;
    tb_edit_context *context;
    tb_keymap_state state;
} editor;

static void open_editor(editor *made, bool multiline, tb_edit_complete_function *is_complete)
{
    *made = TB_LITERAL(editor){0};
    tb_edit_buffer_create(NULL, &made->buffer);
    tb_line_history_create(NULL, &made->history);
    tb_completion_create(NULL, &made->completion);
    tb_keymap_create(NULL, &made->keymap);
    tb_edit_actions_bind_emacs(made->keymap);
    tb_edit_context_options options = {0};
    options.buffer = made->buffer;
    options.history = made->history;
    options.completion = made->completion;
    options.multiline = multiline;
    options.is_complete = is_complete;
    tb_edit_context_create(&options, &made->context);
    made->state = TB_LITERAL(tb_keymap_state) TB_KEYMAP_STATE_INIT;
}

static void close_editor(editor *made)
{
    tb_edit_context_destroy(made->context);
    tb_keymap_destroy(made->keymap);
    tb_completion_destroy(made->completion);
    tb_line_history_destroy(made->history);
    tb_edit_buffer_destroy(made->buffer);
}

/* Press the keystrokes a text names, as tb_keystroke_parse() reads each
 * word of it: "h i C-a M-f". Returns the signal of the last. */
static tb_edit_signal press(editor *on, const char *keys)
{
    tb_edit_signal signal = TB_EDIT_SIGNAL_NONE;
    const tb_text all = tb_text_from_cstr(keys);
    size_t start = 0;
    while (start < all.length)
    {
        size_t end = start;
        while (end < all.length && all.bytes[end] != ' ')
        {
            end++;
        }
        tb_keystroke key = TB_ZERO;
        size_t count = 0;
        TB_TEST_REQUIRE(tb_keystroke_parse(tb_text_sub(all, start, end), &key, 1, &count, NULL));
        signal = tb_edit_context_key(on->context, on->keymap, &on->state, &key);
        start = end + 1u;
    }
    return signal;
}

/* Type text a character at a time, as unbound keys. */
static void type(editor *on, const char *text)
{
    const tb_text all = tb_text_from_cstr(text);
    size_t offset = 0;
    while (offset < all.length)
    {
        uint32_t scalar = 0;
        size_t next = 0;
        TB_TEST_REQUIRE(tb_utf8_decode(all.bytes, all.length, offset, &scalar, &next));
        const tb_keystroke key = TB_KEYSTROKE_CHAR(scalar, 0);
        TB_TEST_REQUIRE_INT(tb_edit_context_key(on->context, on->keymap, &on->state, &key), ==,
                            TB_EDIT_SIGNAL_NONE);
        offset = next;
    }
}

static bool holds(const editor *on, const char *expected)
{
    return tb_text_equal(tb_edit_buffer_text(on->buffer), tb_text_from_cstr(expected));
}

static size_t cursor(const editor *on)
{
    return tb_edit_buffer_cursor(on->buffer);
}

/* ---------------------------------------------------------------------------
 * Keys.
 * ------------------------------------------------------------------------- */

/* Every edit of a line done by keys alone, through Emacs's bindings. */
TB_TEST(edit_actions, an_editor_driven_by_keys)
{
    editor on = {0};
    open_editor(&on, false, NULL);
    type(&on, "one two three");
    press(&on, "C-a M-f M-f");
    TB_TEST_EXPECT_UINT(cursor(&on), ==, 7);
    press(&on, "M-b C-f C-b C-e C-Left C-Right Home End Left Right");
    TB_TEST_EXPECT_UINT(cursor(&on), ==, 13);
    press(&on, "C-w C-w C-y");
    TB_TEST_EXPECT(holds(&on, "one two three"));
    press(&on, "C-a M-d C-e Space C-y");
    TB_TEST_EXPECT(holds(&on, " two three one"));
    press(&on, "C-a C-k");
    TB_TEST_EXPECT(holds(&on, ""));
    press(&on, "C-y");
    TB_TEST_EXPECT(holds(&on, " two three one"));
    press(&on, "M-Backspace C-u");
    TB_TEST_EXPECT(holds(&on, ""));
    /* Yank-pop goes round the ring, the newest first: the two kills just
     * made joined, " two three one"; the line killed before, the same; then
     * "one" and "two three". */
    TB_TEST_EXPECT_UINT(tb_edit_buffer_kill_count(on.buffer), ==, 4);
    press(&on, "C-y M-y");
    TB_TEST_EXPECT(holds(&on, " two three one"));
    press(&on, "M-y");
    TB_TEST_EXPECT(holds(&on, "one"));
    /* The yank and each pop are a step of undo. */
    press(&on, "C-_ C-_ C-_");
    TB_TEST_EXPECT(holds(&on, ""));
    press(&on, "M-_");
    TB_TEST_EXPECT(holds(&on, " two three one"));
    press(&on, "C-x C-u");
    TB_TEST_EXPECT(holds(&on, ""));
    type(&on, "ab");
    press(&on, "C-t Backspace Left Delete");
    TB_TEST_EXPECT(holds(&on, ""));
    type(&on, "xyz");
    press(&on, "Home C-d C-h");
    TB_TEST_EXPECT(holds(&on, "yz"));
    TB_TEST_EXPECT_INT(press(&on, "M-<"), ==, TB_EDIT_SIGNAL_NONE);
    TB_TEST_EXPECT_UINT(cursor(&on), ==, 0);
    TB_TEST_EXPECT_INT(press(&on, "M->"), ==, TB_EDIT_SIGNAL_NONE);
    TB_TEST_EXPECT_UINT(cursor(&on), ==, 2);
    close_editor(&on);
}

/* What a front end acts on comes back as a signal. */
TB_TEST(edit_actions, signals)
{
    editor on = {0};
    open_editor(&on, false, NULL);
    TB_TEST_EXPECT_INT(press(&on, "C-d"), ==, TB_EDIT_SIGNAL_END);
    type(&on, "x");
    TB_TEST_EXPECT_INT(press(&on, "C-d"), ==, TB_EDIT_SIGNAL_NONE);
    TB_TEST_EXPECT_INT(press(&on, "C-c"), ==, TB_EDIT_SIGNAL_INTERRUPT);
    TB_TEST_EXPECT_INT(press(&on, "C-l"), ==, TB_EDIT_SIGNAL_CLEAR_SCREEN);
    TB_TEST_EXPECT_INT(press(&on, "C-x"), ==, TB_EDIT_SIGNAL_PENDING);
    TB_TEST_EXPECT_INT(press(&on, "q"), ==, TB_EDIT_SIGNAL_BELL);
    TB_TEST_EXPECT_INT(press(&on, "C-q"), ==, TB_EDIT_SIGNAL_BELL);
    TB_TEST_EXPECT_INT(press(&on, "F5"), ==, TB_EDIT_SIGNAL_BELL);
    TB_TEST_EXPECT_INT(press(&on, "C-y"), ==, TB_EDIT_SIGNAL_BELL);
    TB_TEST_EXPECT_INT(press(&on, "C-t"), ==, TB_EDIT_SIGNAL_BELL);
    TB_TEST_EXPECT_INT(press(&on, "M-Enter"), ==, TB_EDIT_SIGNAL_BELL);
    TB_TEST_EXPECT_INT(press(&on, "Enter"), ==, TB_EDIT_SIGNAL_ACCEPT);
    TB_TEST_EXPECT(holds(&on, "x"));
    TB_TEST_EXPECT_STRING(tb_edit_signal_name(TB_EDIT_SIGNAL_LIST_COMPLETIONS), ==,
                          "list completions");
    TB_TEST_EXPECT_STRING(tb_edit_signal_name(TB_EDIT_SIGNAL_CLEAR_SCREEN), ==, "clear screen");
    TB_TEST_EXPECT_STRING(tb_edit_signal_name((tb_edit_signal)42), ==, "unknown signal");
    close_editor(&on);
}

/* Insert turns overwriting on and off. */
TB_TEST(edit_actions, overwrite_mode)
{
    editor on = {0};
    open_editor(&on, false, NULL);
    type(&on, "abcd");
    press(&on, "Home Insert");
    TB_TEST_EXPECT(tb_edit_context_is_overwriting(on.context));
    type(&on, "XY");
    TB_TEST_EXPECT(holds(&on, "XYcd"));
    press(&on, "Insert");
    type(&on, "_");
    TB_TEST_EXPECT(holds(&on, "XY_cd"));
    close_editor(&on);
}

/* A binding of the program's own runs its own action, given the context;
 * rebinding a key takes effect at the next key. */
static void shout(void *target, const tb_keystroke *keys, size_t count, void *user)
{
    tb_edit_context *context = (tb_edit_context *)target;
    (void)keys;
    (void)count;
    (void)user;
    tb_edit_buffer *buffer = tb_edit_context_buffer(context);
    (void)tb_edit_buffer_insert(buffer, TB_TEXT("!"));
    tb_edit_context_signal(context, TB_EDIT_SIGNAL_ACCEPT);
}

TB_TEST(edit_actions, actions_of_a_programs_own)
{
    editor on = {0};
    open_editor(&on, false, NULL);
    tb_keymap_action action = {0};
    action.name = "shout";
    action.description = "Add a bang and take the entry.";
    action.function = shout;
    TB_TEST_REQUIRE_INT(tb_keymap_define(on.keymap, &action), ==, TB_KEYMAP_OK);
    TB_TEST_REQUIRE_INT(tb_keymap_bind_text(on.keymap, "C-x !", "shout", NULL), ==, TB_KEYMAP_OK);
    type(&on, "hi");
    TB_TEST_EXPECT_INT(press(&on, "C-x !"), ==, TB_EDIT_SIGNAL_ACCEPT);
    TB_TEST_EXPECT(holds(&on, "hi!"));
    TB_TEST_REQUIRE_INT(tb_keymap_bind_text(on.keymap, "C-a", "end-of-line", NULL), ==,
                        TB_KEYMAP_OK);
    press(&on, "Home C-a");
    TB_TEST_EXPECT_UINT(cursor(&on), ==, 3);
    close_editor(&on);
}

/* ---------------------------------------------------------------------------
 * The history.
 * ------------------------------------------------------------------------- */

/* Recalling copies an entry into the buffer and leaves the history as it
 * was; past the newest, the entry being typed comes back exactly, its
 * cursor too. */
TB_TEST(edit_actions, recalling_restores_the_buffer_exactly)
{
    editor on = {0};
    open_editor(&on, false, NULL);
    (void)tb_line_history_add(on.history, TB_TEXT("first"), 0);
    (void)tb_line_history_add(on.history, TB_TEXT("second"), 0);
    tb_edit_context_reset(on.context);
    type(&on, "draft");
    press(&on, "Left Left");
    TB_TEST_EXPECT_INT(press(&on, "Up"), ==, TB_EDIT_SIGNAL_NONE);
    TB_TEST_EXPECT(holds(&on, "second"));
    TB_TEST_EXPECT_UINT(tb_edit_context_history_index(on.context), ==, 1);
    press(&on, "C-p");
    TB_TEST_EXPECT(holds(&on, "first"));
    TB_TEST_EXPECT_INT(press(&on, "M-p"), ==, TB_EDIT_SIGNAL_BELL);
    type(&on, " edited");
    press(&on, "Down");
    TB_TEST_EXPECT(holds(&on, "second"));
    press(&on, "M-n");
    TB_TEST_EXPECT(holds(&on, "draft"));
    TB_TEST_EXPECT_UINT(cursor(&on), ==, 3);
    TB_TEST_EXPECT_UINT(tb_edit_context_history_index(on.context), ==, 2);
    TB_TEST_EXPECT_INT(press(&on, "Down"), ==, TB_EDIT_SIGNAL_BELL);
    TB_TEST_EXPECT(tb_text_equal(tb_line_history_at(on.history, 0).text, TB_TEXT("first")));
    /* A recall is a step of undo. */
    press(&on, "Up C-_");
    TB_TEST_EXPECT(holds(&on, "draft"));
    close_editor(&on);
}

/* Ctrl+R shows the match without touching the buffer; Escape leaves the
 * buffer exactly as it was; another key takes the match, its cursor where
 * the query is, and then does what it does. */
TB_TEST(edit_actions, searching_restores_or_takes)
{
    editor on = {0};
    open_editor(&on, false, NULL);
    (void)tb_line_history_add(on.history, TB_TEXT("git status"), 0);
    (void)tb_line_history_add(on.history, TB_TEXT("make test"), 0);
    tb_edit_context_reset(on.context);
    type(&on, "typed");
    press(&on, "Left");
    press(&on, "C-r");
    TB_TEST_REQUIRE_POINTER(tb_edit_context_search(on.context), !=, NULL);
    /* Keys bound to actions are the query's while a search is on. */
    type(&on, "st");
    tb_text shown = {0};
    size_t shown_cursor = 0;
    tb_edit_context_shown(on.context, &shown, &shown_cursor);
    TB_TEST_EXPECT(tb_text_equal(shown, TB_TEXT("make test")));
    TB_TEST_EXPECT_UINT(shown_cursor, ==, 7);
    TB_TEST_EXPECT(holds(&on, "typed"));
    press(&on, "C-r");
    tb_edit_context_shown(on.context, &shown, &shown_cursor);
    TB_TEST_EXPECT(tb_text_equal(shown, TB_TEXT("git status")));
    press(&on, "Backspace");
    tb_edit_context_shown(on.context, &shown, &shown_cursor);
    TB_TEST_EXPECT(tb_text_equal(shown, TB_TEXT("make test")));
    press(&on, "Escape");
    TB_TEST_EXPECT_POINTER(tb_edit_context_search(on.context), ==, NULL);
    TB_TEST_EXPECT(holds(&on, "typed"));
    TB_TEST_EXPECT_UINT(cursor(&on), ==, 4);

    press(&on, "C-r");
    type(&on, "stat");
    TB_TEST_EXPECT_INT(press(&on, "C-k"), ==, TB_EDIT_SIGNAL_NONE);
    TB_TEST_EXPECT(holds(&on, "git "));
    /* A query that matches nothing leaves the buffer as it was. */
    press(&on, "C-r");
    type(&on, "zzz");
    TB_TEST_EXPECT(tb_line_search_failed(tb_edit_context_search(on.context)));
    TB_TEST_EXPECT_INT(press(&on, "C-g"), ==, TB_EDIT_SIGNAL_NONE);
    TB_TEST_EXPECT(holds(&on, "git "));
    /* Enter takes the match and the entry. */
    press(&on, "C-s");
    type(&on, "make");
    TB_TEST_EXPECT_INT(press(&on, "Enter"), ==, TB_EDIT_SIGNAL_ACCEPT);
    TB_TEST_EXPECT(holds(&on, "make test"));
    close_editor(&on);
}

/* With no history, recalling and searching ring. */
TB_TEST(edit_actions, without_a_history)
{
    tb_edit_buffer *buffer = NULL;
    tb_edit_buffer_create(NULL, &buffer);
    tb_keymap *keymap = NULL;
    tb_keymap_create(NULL, &keymap);
    tb_edit_actions_bind_emacs(keymap);
    tb_edit_context_options options = {0};
    options.buffer = buffer;
    tb_edit_context *context = NULL;
    tb_edit_context_create(&options, &context);
    tb_keymap_state state = TB_KEYMAP_STATE_INIT;
    static const char *const keys[] = {"Up", "Down", "C-r", "C-s", "Tab", "M-?"};
    for (size_t index = 0; index < TB_TEST_COUNT_OF(keys); index++)
    {
        tb_keystroke key = TB_ZERO;
        size_t count = 0;
        TB_TEST_REQUIRE(tb_keystroke_parse(tb_text_from_cstr(keys[index]), &key, 1, &count, NULL));
        TB_TEST_EXPECT_INT(tb_edit_context_key(context, keymap, &state, &key), ==,
                           TB_EDIT_SIGNAL_BELL);
    }
    TB_TEST_EXPECT_UINT(tb_edit_context_history_index(context), ==, 0);
    tb_edit_context_destroy(context);
    tb_edit_context_destroy(NULL);
    tb_keymap_destroy(keymap);
    tb_edit_buffer_destroy(buffer);
}

/* ---------------------------------------------------------------------------
 * Completion.
 * ------------------------------------------------------------------------- */

static void commands(tb_completion *completion, const tb_completion_request *request, void *user)
{
    static const char *const names[] = {"build", "bench", "run"};
    static const char *const about[] = {"Build the project.", "Time it.", "Run it."};
    (void)request;
    (void)user;
    for (size_t index = 0; index < TB_TEST_COUNT_OF(names); index++)
    {
        tb_completion_candidate candidate = TB_ZERO;
        candidate.text = tb_text_from_cstr(names[index]);
        candidate.description = tb_text_from_cstr(about[index]);
        candidate.tag = TB_TEXT("command");
        (void)tb_completion_add(completion, &candidate);
    }
}

static void add_commands(editor *on)
{
    tb_completion_source source = {0};
    source.name = "commands";
    source.description = "The commands of the program.";
    source.function = commands;
    TB_TEST_REQUIRE_INT(tb_completion_add_source(on->completion, &source), ==, TB_COMPLETION_OK);
}

/* Tab completes the one candidate, or as far as several agree; when they
 * agree no further it rings, and a second Tab asks for the list; any other
 * key ends the completion. */
TB_TEST(edit_actions, completing_with_tab)
{
    editor on = {0};
    open_editor(&on, false, NULL);
    add_commands(&on);
    type(&on, "r");
    TB_TEST_EXPECT_INT(press(&on, "Tab"), ==, TB_EDIT_SIGNAL_NONE);
    TB_TEST_EXPECT(holds(&on, "run"));
    press(&on, "C-u");
    type(&on, "b");
    TB_TEST_EXPECT_INT(press(&on, "Tab"), ==, TB_EDIT_SIGNAL_BELL);
    TB_TEST_EXPECT_INT(press(&on, "Tab"), ==, TB_EDIT_SIGNAL_LIST_COMPLETIONS);
    TB_TEST_EXPECT(tb_completion_is_active(on.completion));
    TB_TEST_EXPECT_UINT(tb_completion_count(on.completion), ==, 2);
    type(&on, "u");
    TB_TEST_EXPECT(!tb_completion_is_active(on.completion));
    TB_TEST_EXPECT_INT(press(&on, "Tab"), ==, TB_EDIT_SIGNAL_NONE);
    TB_TEST_EXPECT(holds(&on, "build"));
    press(&on, "C-u");
    TB_TEST_EXPECT_INT(press(&on, "M-?"), ==, TB_EDIT_SIGNAL_LIST_COMPLETIONS);
    TB_TEST_EXPECT_UINT(tb_completion_count(on.completion), ==, 3);
    type(&on, "x");
    TB_TEST_EXPECT_INT(press(&on, "M-?"), ==, TB_EDIT_SIGNAL_BELL);
    close_editor(&on);
}

/* menu-complete puts each candidate in turn in place of the word. */
TB_TEST(edit_actions, cycling_through_candidates)
{
    editor on = {0};
    open_editor(&on, false, NULL);
    add_commands(&on);
    TB_TEST_REQUIRE_INT(tb_keymap_bind_text(on.keymap, "S-Tab", "menu-complete-backward", NULL), ==,
                        TB_KEYMAP_OK);
    TB_TEST_REQUIRE_INT(tb_keymap_bind_text(on.keymap, "F2", "menu-complete", NULL), ==,
                        TB_KEYMAP_OK);
    type(&on, "go b");
    press(&on, "F2");
    TB_TEST_EXPECT(holds(&on, "go bench"));
    press(&on, "F2");
    TB_TEST_EXPECT(holds(&on, "go build"));
    press(&on, "F2");
    TB_TEST_EXPECT(holds(&on, "go bench"));
    press(&on, "S-Tab");
    TB_TEST_EXPECT(holds(&on, "go build"));
    TB_TEST_EXPECT_UINT(cursor(&on), ==, 8);
    type(&on, "!");
    TB_TEST_EXPECT(holds(&on, "go build!"));
    TB_TEST_EXPECT(!tb_completion_is_active(on.completion));
    close_editor(&on);
}

/* ---------------------------------------------------------------------------
 * Several lines, and pastes.
 * ------------------------------------------------------------------------- */

static bool ends_in_end(tb_text text, void *user)
{
    (void)user;
    return tb_text_ends_with(text, TB_TEXT("end"));
}

/* Enter begins a new line until the entry is whole; Up and Down move
 * between its lines before they recall. */
TB_TEST(edit_actions, entries_of_several_lines)
{
    editor on = {0};
    open_editor(&on, true, ends_in_end);
    (void)tb_line_history_add(on.history, TB_TEXT("old"), 0);
    tb_edit_context_reset(on.context);
    type(&on, "def f");
    TB_TEST_EXPECT_INT(press(&on, "Enter"), ==, TB_EDIT_SIGNAL_NONE);
    type(&on, "  1");
    press(&on, "M-Enter");
    type(&on, "end");
    press(&on, "Up");
    TB_TEST_EXPECT_UINT(cursor(&on), ==, 9);
    press(&on, "Up Up");
    TB_TEST_EXPECT_UINT(cursor(&on), ==, 3);
    press(&on, "Up");
    TB_TEST_EXPECT(holds(&on, "old"));
    press(&on, "Down");
    TB_TEST_EXPECT(holds(&on, "def f\n  1\nend"));
    TB_TEST_EXPECT_INT(press(&on, "Enter"), ==, TB_EDIT_SIGNAL_ACCEPT);
    close_editor(&on);
}

/* A paste is one step of undo; its line breaks are kept on several lines
 * and are spaces on one; other control characters are spaces and bytes
 * that are not UTF-8 are U+FFFD. */
TB_TEST(edit_actions, pastes)
{
    editor single = {0};
    open_editor(&single, false, NULL);
    type(&single, "<");
    TB_TEST_EXPECT_INT(tb_edit_context_paste(single.context, TB_TEXT("a\r\nb\tc\x01\xFF")), ==,
                       TB_EDIT_SIGNAL_NONE);
    TB_TEST_EXPECT(holds(&single, "<a b c \xEF\xBF\xBD"));
    press(&single, "C-_");
    TB_TEST_EXPECT(holds(&single, "<"));
    close_editor(&single);

    editor multi = {0};
    open_editor(&multi, true, NULL);
    TB_TEST_EXPECT_INT(tb_edit_context_paste(multi.context, TB_TEXT("a\r\nb\rc\n")), ==,
                       TB_EDIT_SIGNAL_NONE);
    TB_TEST_EXPECT(holds(&multi, "a\nb\nc\n"));
    /* A paste during a search takes the match first, the cursor where the
     * query was. */
    (void)tb_line_history_add(multi.history, TB_TEXT("found"), 0);
    tb_edit_context_reset(multi.context);
    press(&multi, "C-r");
    type(&multi, "fo");
    TB_TEST_EXPECT_INT(tb_edit_context_paste(multi.context, TB_TEXT("!")), ==, TB_EDIT_SIGNAL_NONE);
    TB_TEST_EXPECT(holds(&multi, "!found"));
    TB_TEST_EXPECT_POINTER(tb_edit_context_search(multi.context), ==, NULL);
    close_editor(&multi);
}

/* ---------------------------------------------------------------------------
 * Help, from the primitives.
 * ------------------------------------------------------------------------- */

/* A help screen is generated from the primitives alone: the keymap's
 * bindings with their actions' names and descriptions, the completion's
 * sources, and the candidates with their descriptions. */
TB_TEST(edit_actions, a_help_listing_from_the_primitives)
{
    tb_test_allocator tracker = TB_ZERO;
    const tb_allocator allocator = tb_test_allocator_start(&tracker);
    tb_keymap *keymap = NULL;
    tb_keymap_create(TB_TEMPORARY(tb_keymap_options, .allocator = &allocator), &keymap);
    tb_edit_actions_bind_emacs(keymap);
    tb_completion *completion = NULL;
    tb_completion_create(TB_TEMPORARY(tb_completion_options, .allocator = &allocator), &completion);
    tb_completion_source source = {0};
    source.name = "commands";
    source.description = "The commands of the program.";
    source.function = commands;
    TB_TEST_REQUIRE_INT(tb_completion_add_source(completion, &source), ==, TB_COMPLETION_OK);

    tb_text_builder help = TB_TEXT_BUILDER_INIT;
    tb_text_builder_init(&help, &allocator);
    tb_keymap_write_help(keymap, &help);
    for (size_t index = 0; index < tb_completion_source_count(completion); index++)
    {
        const tb_completion_source *each = tb_completion_source_at(completion, index);
        TB_TEST_REQUIRE(
            tb_text_builder_append_format(&help, "source %s: %s\n", each->name, each->description));
    }
    TB_TEST_REQUIRE_UINT(tb_completion_begin(completion, TB_TEXT(""), 0), ==, 3);
    for (size_t index = 0; index < tb_completion_count(completion); index++)
    {
        const tb_completion_candidate *each = tb_completion_at(completion, index);
        tb_text_builder_append(&help, each->display);
        tb_text_builder_append(&help, TB_TEXT(" ("));
        tb_text_builder_append(&help, each->tag);
        tb_text_builder_append(&help, TB_TEXT(") "));
        tb_text_builder_append(&help, each->description);
        tb_text_builder_append_byte(&help, '\n');
    }
    const tb_text text = tb_text_builder_text(&help);
    static const char *const lines[] = {
        "C-a, Home             beginning-of-line           Move to the start of the line.\n",
        "C-_, C-x C-u          undo                        Take the last edit back.\n",
        ("C-r                   reverse-search-history      Search the history, newest first, "
         "as the query is typed.\n"),
        "source commands: The commands of the program.\n",
        "bench (command) Time it.\nbuild (command) Build the project.\nrun (command) Run it.\n",
    };
    for (size_t index = 0; index < TB_TEST_COUNT_OF(lines); index++)
    {
        TB_TEST_EXPECT_UINT(tb_text_find(text, 0, text.length, tb_text_from_cstr(lines[index])), !=,
                            SIZE_MAX);
    }
    /* Actions that nothing binds are not listed. */
    TB_TEST_EXPECT_UINT(tb_text_find(text, 0, text.length, TB_TEXT("menu-complete")), ==, SIZE_MAX);
    TB_TEST_EXPECT_UINT(tb_keymap_action_count(keymap), ==, 37);
    tb_text_builder_release(&help);
    tb_completion_destroy(completion);
    tb_keymap_destroy(keymap);
    TB_TEST_EXPECT_STRING(tracker.first_violation, ==, "none");
    TB_TEST_EXPECT_UINT(tracker.live_block_count, ==, 0);
}

/* Defining the actions in a keymap of the program's keeps its own
 * bindings; binding Emacs's keys again is harmless. */
TB_TEST(edit_actions, defining_twice)
{
    tb_keymap *keymap = NULL;
    tb_keymap_create(NULL, &keymap);
    tb_edit_actions_bind_emacs(keymap);
    const size_t bindings = tb_keymap_binding_count(keymap);
    tb_edit_actions_bind_emacs(keymap);
    TB_TEST_EXPECT_UINT(tb_keymap_binding_count(keymap), ==, bindings);
    tb_edit_actions_define(keymap);
    TB_TEST_EXPECT_UINT(tb_keymap_binding_count(keymap), ==, bindings);
    tb_keymap_destroy(keymap);
}
