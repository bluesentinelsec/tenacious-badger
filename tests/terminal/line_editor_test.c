/* badger/line_editor.h on a virtual terminal: recorded keys are fed as a
 * terminal sends them, and the line read, and what the editor wrote, are
 * compared byte for byte. */
#include "badger/fs.h"
#include "badger/line_editor.h"
#include "badger/str.h"

#include "badger/test.h"

#include <string.h>

#define LEFT "\x1b[D"
#define RIGHT "\x1b[C"
#define UP "\x1b[A"
#define DOWN "\x1b[B"
#define CTRL(letter) ((char)((letter) - 'a' + 1))

/* A read of one line from keys fed to a virtual terminal. */
typedef struct reading
{
    tb_line_result result;
    char line[256];
    char output[4096];
    size_t output_length;
} reading;

static reading read_on(tb_line_editor *editor, tb_terminal *terminal, const char *prompt,
                       const char *keys)
{
    reading got = TB_ZERO;
    const char *line = NULL;
    size_t length = 0;
    size_t output_length = 0;

    tb_terminal_clear_output(terminal);
    tb_terminal_feed(terminal, keys, tb_str_length(keys));
    got.result = tb_line_editor_read(editor, terminal, prompt, &line, &length, NULL);
    if (line != NULL && length < sizeof(got.line))
    {
        memcpy(got.line, line, length);
    }
    const char *output = tb_terminal_output(terminal, &output_length);
    if (output_length < sizeof(got.output))
    {
        memcpy(got.output, output, output_length);
        got.output_length = output_length;
    }
    return got;
}

static tb_terminal *open_terminal(uint32_t columns)
{
    tb_terminal_virtual_options options = {TB_TERMINAL_OPTIONS_INIT, columns, 24};
    tb_terminal *terminal = NULL;
    options.terminal.bracketed_paste = true;
    tb_terminal_open_virtual(&options, &terminal);
    return terminal;
}

/* One line, read with a new editor on a terminal 80 columns wide. */
static reading read_line(const char *prompt, const char *keys)
{
    tb_line_editor *editor = NULL;
    tb_terminal *terminal = open_terminal(80);
    tb_line_editor_create(NULL, &editor);
    const reading got = read_on(editor, terminal, prompt, keys);
    tb_line_editor_destroy(editor);
    tb_terminal_close(terminal);
    return got;
}

/* Read one line as read_line() does, and check it. */
static void expect_line(const char *prompt, const char *keys, const char *expected)
{
    const reading got = read_line(prompt, keys);
    TB_TEST_EXPECT_STRING(got.line, ==, expected);
}

/* Read one line as read_on() does, and check it. */
static void expect_line_on(tb_line_editor *editor, tb_terminal *terminal, const char *prompt,
                           const char *keys, const char *expected)
{
    const reading got = read_on(editor, terminal, prompt, keys);
    TB_TEST_EXPECT_STRING(got.line, ==, expected);
}

static bool ends_with(const reading *got, const char *suffix)
{
    const size_t length = tb_str_length(suffix);
    return got->output_length >= length &&
           memcmp(got->output + got->output_length - length, suffix, length) == 0;
}

static bool contains(const reading *got, const char *part)
{
    const size_t length = tb_str_length(part);
    for (size_t index = 0; index + length <= got->output_length; index++)
    {
        if (memcmp(got->output + index, part, length) == 0)
        {
            return true;
        }
    }
    return false;
}

/* The editor writes the prompt and the line after each key, then a new line
 * once the line is taken: byte for byte, raw mode's sequences included. */
TB_TEST(terminal_line_editor, the_output_byte_for_byte)
{
    static const char expected[] = "\x1b[?2004h"
                                   "\r> \x1b[K\r\x1b[2C"
                                   "\r> h\x1b[K\r\x1b[3C"
                                   "\r> hi\x1b[K\r\x1b[4C"
                                   "\r\n"
                                   "\x1b[?2004l";
    const reading got = read_line("> ", "hi\r");
    TB_TEST_EXPECT_INT(got.result, ==, TB_LINE_OK);
    TB_TEST_EXPECT_STRING(got.line, ==, "hi");
    TB_TEST_REQUIRE_UINT(got.output_length, ==, sizeof(expected) - 1);
    TB_TEST_EXPECT_BYTES(got.output, expected, sizeof(expected) - 1);
}

TB_TEST(terminal_line_editor, moving_by_characters_and_to_the_ends)
{
    expect_line("", "abc" LEFT LEFT "X\r", "aXbc");
    expect_line("", "abc\x1b[H<\x1b[F>\r", "<abc>");
    const char keys[] = {'b',       'c',       CTRL('a'), 'a', CTRL('e'), 'd',
                         CTRL('b'), CTRL('b'), CTRL('f'), '_', '\r',      '\0'};
    expect_line("", keys, "abc_d");
}

TB_TEST(terminal_line_editor, moving_by_words)
{
    expect_line("",
                "foo bar baz\x1b"
                "b\x1b"
                "bX\r",
                "foo Xbar baz");
    expect_line("",
                "foo bar baz\x1b[H\x1b"
                "fX\r",
                "fooX bar baz");
    expect_line("", "foo bar\x1b[1;5D\x1b[1;5D\x1b[1;5CX\r", "fooX bar");
}

TB_TEST(terminal_line_editor, deleting)
{
    const char backspace[] = {'a', 'b', 'c', 0x7F, '\b', 'x', '\r', '\0'};
    expect_line("", backspace, "ax");
    expect_line("", "abc\x1b[H\x1b[3~\r", "bc");
    const char control_d[] = {'a', 'b', 'c', CTRL('a'), CTRL('d'), '\r', '\0'};
    expect_line("", control_d, "bc");
    /* Deleting at either end deletes nothing. */
    const char ends[] = {0x7F, 'a', CTRL('d'), '\r', '\0'};
    expect_line("", ends, "a");
}

/* What is cut is pasted back with Ctrl+Y, and cuts in a row are one. */
TB_TEST(terminal_line_editor, cutting_and_pasting)
{
    const char to_end[] = {'h',       'e',       'l',       'l',  'o', CTRL('a'),
                           CTRL('k'), CTRL('y'), CTRL('y'), '\r', '\0'};
    expect_line("", to_end, "hellohello");
    const char to_start[] = {'a',       'b',       'c',       'd',  CTRL('b'),
                             CTRL('u'), CTRL('e'), CTRL('y'), '\r', '\0'};
    expect_line("", to_start, "dabc");
    const char words[] = {'o', 'n', 'e', ' ', 't',       'w',       'o',       ' ',  't',
                          'h', 'r', 'e', 'e', CTRL('w'), CTRL('w'), CTRL('y'), '\r', '\0'};
    expect_line("", words, "one two three");
    /* A cut after another key starts again. */
    const char apart[] = {'a', ' ', 'b', CTRL('w'), 'c', CTRL('w'), CTRL('y'), '\r', '\0'};
    expect_line("", apart, "a c");
    expect_line("",
                "foo-bar\x1b\x7F"
                "baz\r",
                "foo-baz");
    expect_line("",
                "foo bar\x1b[H\x1b"
                "dX\r",
                "X bar");
    const char nothing[] = {CTRL('k'), CTRL('y'), 'z', '\r', '\0'};
    expect_line("", nothing, "z");
}

TB_TEST(terminal_line_editor, swapping_characters)
{
    const char at_end[] = {'a', 'b', CTRL('t'), '\r', '\0'};
    expect_line("", at_end, "ba");
    const char inside[] = {'a', 'b', 'c', CTRL('b'), CTRL('t'), '\r', '\0'};
    expect_line("", inside, "acb");
    const char alone[] = {'a', CTRL('t'), '\r', '\0'};
    expect_line("", alone, "a");
    const char wide[] = "\xE6\x97\xA5"
                        "a\x14\r";
    expect_line("", wide, "a\xE6\x97\xA5");
}

/* The cursor moves over a wide character as one, and is drawn two cells on. */
TB_TEST(terminal_line_editor, wide_characters)
{
    const reading got = read_line("", "\xE6\x97\xA5\xE6\x9C\xAC" LEFT "x\r");
    TB_TEST_EXPECT_STRING(got.line, ==, "\xE6\x97\xA5x\xE6\x9C\xAC");
    TB_TEST_EXPECT(contains(&got, "\r\xE6\x97\xA5x\xE6\x9C\xAC\x1b[K\r\x1b[3C"));
}

/* A character and its combining mark are deleted and moved over as one. */
TB_TEST(terminal_line_editor, combining_marks)
{
    const char deleted[] = "ae\xCC\x81\x7F\r";
    expect_line("", deleted, "a");
    expect_line("", "e\xCC\x81" LEFT "x\r", "xe\xCC\x81");
}

TB_TEST(terminal_line_editor, interrupting_and_ending)
{
    const char interrupt[] = {'a', CTRL('c'), '\0'};
    reading got = read_line("> ", interrupt);
    TB_TEST_EXPECT_INT(got.result, ==, TB_LINE_INTERRUPTED);
    TB_TEST_EXPECT_STRING(got.line, ==, "");
    TB_TEST_EXPECT(ends_with(&got, "^C\r\n\x1b[?2004l"));
    const char end[] = {CTRL('d'), '\0'};
    got = read_line("> ", end);
    TB_TEST_EXPECT_INT(got.result, ==, TB_LINE_END);
    /* A virtual terminal with nothing more fed has ended too. */
    got = read_line("> ", "unfinished");
    TB_TEST_EXPECT_INT(got.result, ==, TB_LINE_END);
}

/* A line wider than the terminal scrolls sideways to keep the cursor in
 * sight, the last column left empty. */
TB_TEST(terminal_line_editor, a_long_line_scrolls)
{
    tb_line_editor *editor = NULL;
    tb_terminal *terminal = open_terminal(10);
    tb_line_editor_create(NULL, &editor);
    const reading got = read_on(editor, terminal, "> ", "abcdefghij\x1b[H\r");
    tb_line_editor_destroy(editor);
    tb_terminal_close(terminal);
    TB_TEST_EXPECT_STRING(got.line, ==, "abcdefghij");
    TB_TEST_EXPECT(contains(&got, "\r> defghij\x1b[K\r\x1b[9C"));
    TB_TEST_EXPECT(contains(&got, "\r> abcdefg\x1b[K\r\x1b[2C\r\n"));
}

/* A prompt's colors take no cells. */
TB_TEST(terminal_line_editor, a_colored_prompt)
{
    const reading got = read_line("\x1b[1m>\x1b[0m ", "a\r");
    TB_TEST_EXPECT(contains(&got, "\r\x1b[1m>\x1b[0m a\x1b[K\r\x1b[3C"));
}

/* A paste is typed as text, its line endings as spaces; a resize draws the
 * line again; the mouse and focus do nothing; Ctrl+L clears the screen. */
TB_TEST(terminal_line_editor, pastes_resizes_and_the_screen)
{
    tb_line_editor *editor = NULL;
    tb_terminal *terminal = open_terminal(80);
    tb_line_editor_create(NULL, &editor);
    const tb_terminal_size size = {40, 10};
    tb_terminal_resize_virtual(terminal, &size);
    const reading got =
        read_on(editor, terminal, "", "\x1b[200~a\nb\tc\x1b[201~\x1b[I\x1b[<0;1;1M\x0c\r");
    tb_line_editor_destroy(editor);
    tb_terminal_close(terminal);
    TB_TEST_EXPECT_STRING(got.line, ==, "a b c");
    TB_TEST_EXPECT(contains(&got, "\x1b[1;1H\x1b[2J"));
}

/* A terminal raw before the read is raw after it. */
TB_TEST(terminal_line_editor, a_raw_terminal_stays_raw)
{
    tb_line_editor *editor = NULL;
    tb_terminal *terminal = open_terminal(80);
    tb_line_editor_create(NULL, &editor);
    TB_TEST_REQUIRE_INT(tb_terminal_enter_raw(terminal, NULL), ==, TB_TERMINAL_OK);
    const reading got = read_on(editor, terminal, "", "x\r");
    TB_TEST_EXPECT(tb_terminal_is_raw(terminal));
    TB_TEST_EXPECT(!contains(&got, "\x1b[?2004l"));
    tb_line_editor_destroy(editor);
    tb_terminal_close(terminal);
}

/* ---------------------------------------------------------------------------
 * The history.
 * ------------------------------------------------------------------------- */

static void add_history(tb_line_editor *editor, const char *line)
{
    (void)tb_line_history_add(tb_line_editor_history(editor), tb_text_from_cstr(line), 0);
}

/* An editor that adds nothing to its history itself, so that a test's
 * history is only what the test adds. */
static tb_line_editor *manual_editor(void)
{
    tb_line_editor_options options = {0};
    tb_line_editor *editor = NULL;
    options.manual_history = true;
    tb_line_editor_create(&options, &editor);
    return editor;
}

/* Up and Down recall the history, and Down past the newest gives back the
 * line that was being typed. */
TB_TEST(terminal_line_editor, recalling_the_history)
{
    tb_line_editor *editor = manual_editor();
    tb_terminal *terminal = open_terminal(80);
    add_history(editor, "first");
    add_history(editor, "second");
    expect_line_on(editor, terminal, "", UP UP UP "!\r", "first!");
    expect_line_on(editor, terminal, "", "new" UP DOWN DOWN "\r", "new");
    const char control[] = {CTRL('p'), CTRL('p'), CTRL('n'), '\r', '\0'};
    expect_line_on(editor, terminal, "", control, "second");
    tb_line_editor_destroy(editor);
    tb_terminal_close(terminal);
}

/* By default each entry taken is added to the history, as the history adds
 * one: not an empty one, nor one the same as the newest; an entry
 * interrupted is not taken. */
TB_TEST(terminal_line_editor, entries_taken_are_kept)
{
    tb_line_editor *editor = NULL;
    tb_terminal *terminal = open_terminal(80);
    tb_line_editor_create(NULL, &editor);
    const tb_line_history *history = tb_line_editor_history(editor);
    expect_line_on(editor, terminal, "", "one\r", "one");
    expect_line_on(editor, terminal, "", "one\r", "one");
    expect_line_on(editor, terminal, "", "\r", "");
    const char interrupted[] = {'t', 'w', 'o', CTRL('c'), '\0'};
    (void)read_on(editor, terminal, "", interrupted);
    expect_line_on(editor, terminal, "", UP "\r", "one");
    TB_TEST_REQUIRE_UINT(tb_line_history_count(history), ==, 1);
    TB_TEST_EXPECT(tb_text_equal(tb_line_history_at(history, 0).text, TB_TEXT("one")));
    tb_line_editor_destroy(editor);

    editor = manual_editor();
    expect_line_on(editor, terminal, "", "one\r", "one");
    TB_TEST_EXPECT_UINT(tb_line_history_count(tb_line_editor_history(editor)), ==, 0);
    tb_line_editor_destroy(editor);
    tb_terminal_close(terminal);
}

/* A history of the caller's is the one recalled and kept, and outlives the
 * editor. */
TB_TEST(terminal_line_editor, a_history_of_the_callers)
{
    tb_line_history *history = NULL;
    tb_line_history_create(NULL, &history);
    (void)tb_line_history_add(history, TB_TEXT("theirs"), 0);
    tb_line_editor_options options = {0};
    options.history = history;
    tb_line_editor *editor = NULL;
    tb_line_editor_create(&options, &editor);
    TB_TEST_EXPECT_POINTER(tb_line_editor_history(editor), ==, history);
    tb_terminal *terminal = open_terminal(80);
    expect_line_on(editor, terminal, "", UP "!\r", "theirs!");
    tb_line_editor_destroy(editor);
    tb_terminal_close(terminal);
    TB_TEST_EXPECT_UINT(tb_line_history_count(history), ==, 2);
    tb_line_history_destroy(history);
}

/* Ctrl+R searches the history as the query is typed, Ctrl+R again finds an
 * older match, Enter takes it, and Escape gives back the line from before. */
TB_TEST(terminal_line_editor, searching_the_history)
{
    tb_line_editor *editor = manual_editor();
    tb_terminal *terminal = open_terminal(80);
    add_history(editor, "git status");
    add_history(editor, "make");
    add_history(editor, "git push");

    const char older[] = {CTRL('r'), 'g', 'i', 't', CTRL('r'), '\r', '\0'};
    reading got = read_on(editor, terminal, "> ", older);
    TB_TEST_EXPECT_STRING(got.line, ==, "git status");
    TB_TEST_EXPECT(contains(&got, "(reverse-i-search)`git': git push"));
    /* Once taken, the entry is drawn after the prompt again. */
    TB_TEST_EXPECT(contains(&got, "\r> git status\x1b[K"));

    /* Escape then Enter would be Alt+Enter: the Escape here is followed by
     * the right arrow, which does nothing at the end of the line. */
    const char cancelled[] = {'x', CTRL('r'), 'm', 0x1b, 0x1b, '[', 'C', '\r', '\0'};
    expect_line_on(editor, terminal, "> ", cancelled, "x");
    const char cancelled_with_g[] = {'y', CTRL('r'), 'm', CTRL('g'), '\r', '\0'};
    expect_line_on(editor, terminal, "> ", cancelled_with_g, "y");

    /* A query that matches nothing says so; Backspace shortens it. */
    const char failed[] = {CTRL('r'), 'm', 'q', 0x7F, '\r', '\0'};
    got = read_on(editor, terminal, "> ", failed);
    TB_TEST_EXPECT(contains(&got, "(failed reverse-i-search)`mq': make"));
    TB_TEST_EXPECT_STRING(got.line, ==, "make");
    const char none[] = {CTRL('r'), 'z', CTRL('r'), '\r', '\0'};
    expect_line_on(editor, terminal, "> ", none, "");

    /* Another key takes the match and does what it does. */
    const char taken[] = {CTRL('r'), 's', 't', CTRL('e'), '!', '\r', '\0'};
    expect_line_on(editor, terminal, "> ", taken, "git status!");
    /* Ctrl+S searches toward the newest. */
    const char forward[] = {CTRL('s'), 'g', 'i', 't', CTRL('s'), '\r', '\0'};
    got = read_on(editor, terminal, "> ", forward);
    TB_TEST_EXPECT(contains(&got, "(i-search)`git': git status"));
    TB_TEST_EXPECT_STRING(got.line, ==, "git push");
    tb_line_editor_destroy(editor);
    tb_terminal_close(terminal);
}

/* ---------------------------------------------------------------------------
 * Completion.
 * ------------------------------------------------------------------------- */

static void complete_commands(tb_completion *completion, const tb_completion_request *request,
                              void *user)
{
    static const char *const commands[] = {"build ", "bench ", "run "};
    (void)request;
    (void)user;
    for (size_t index = 0; index < TB_TEST_COUNT_OF(commands); index++)
    {
        tb_completion_candidate candidate = TB_ZERO;
        candidate.text = tb_text_from_cstr(commands[index]);
        (void)tb_completion_add(completion, &candidate);
    }
}

static tb_line_editor *completing_editor(tb_completion_source_function *function)
{
    tb_line_editor *editor = NULL;
    tb_line_editor_create(NULL, &editor);
    tb_completion_source source = {0};
    source.name = "commands";
    source.function = function;
    TB_TEST_EXPECT_INT(tb_completion_add_source(tb_line_editor_completion(editor), &source), ==,
                       TB_COMPLETION_OK);
    return editor;
}

static reading complete(const char *keys, uint32_t columns)
{
    tb_line_editor *editor = completing_editor(complete_commands);
    tb_terminal *terminal = open_terminal(columns);
    const reading got = read_on(editor, terminal, "$ ", keys);
    tb_line_editor_destroy(editor);
    tb_terminal_close(terminal);
    return got;
}

static void expect_completed(const char *keys, uint32_t columns, const char *expected)
{
    const reading got = complete(keys, columns);
    TB_TEST_EXPECT_STRING(got.line, ==, expected);
}

/* One candidate is typed; several are typed as far as they agree; when they
 * agree no further, Tab rings, and a second Tab lists them, in order, in
 * columns. */
TB_TEST(terminal_line_editor, completing)
{
    expect_completed("r\t\r", 80, "run ");
    expect_completed("go r\t\r", 80, "go run ");
    reading got = complete("b\t\r", 80);
    TB_TEST_EXPECT_STRING(got.line, ==, "b");
    TB_TEST_EXPECT(contains(&got, "\a"));
    got = complete("b\t\t\r", 80);
    TB_TEST_EXPECT(contains(&got, "\r\nbench   build \r\n\r$ b\x1b[K\r\x1b[3C"));
    /* A terminal too narrow for two columns lists one a row. */
    got = complete("b\t\t\r", 8);
    TB_TEST_EXPECT(contains(&got, "\r\nbench \r\nbuild \r\n"));
    got = complete("x\t\r", 80);
    TB_TEST_EXPECT_STRING(got.line, ==, "x");
    TB_TEST_EXPECT(contains(&got, "\a"));
    /* Several that agree past what was typed. */
    expect_completed("\t\t\r", 80, "");
    /* Alt+? lists them at once. */
    got = complete("\x1b?\r", 80);
    TB_TEST_EXPECT(contains(&got, "\r\nbench   build   run \r\n"));
}

/* A source that widens the word back to the text's start, as one that
 * completes a whole path or a qualified name does. */
static void complete_from_start(tb_completion *completion, const tb_completion_request *request,
                                void *user)
{
    (void)request;
    (void)user;
    tb_completion_set_start(completion, 0);
    tb_completion_candidate candidate = TB_ZERO;
    candidate.text = TB_TEXT("x caf\xC3\xA9");
    (void)tb_completion_add(completion, &candidate);
    candidate.text = TB_TEXT("x caf\xC3\xA8");
    (void)tb_completion_add(completion, &candidate);
    candidate.text = TB_TEXT("y caf\xC3\xA9");
    (void)tb_completion_add(completion, &candidate);
}

/* A source may replace more than the word, matched against all it
 * replaces; candidates that agree into a character agree only up to it. */
TB_TEST(terminal_line_editor, completing_from_where_the_source_says)
{
    tb_line_editor *editor = completing_editor(complete_from_start);
    tb_terminal *terminal = open_terminal(80);
    expect_line_on(editor, terminal, "", "x c\t\r", "x caf");
    tb_line_editor_destroy(editor);
    tb_terminal_close(terminal);
    /* With no source, Tab rings. */
    const reading got = read_line("", "a\t\r");
    TB_TEST_EXPECT_STRING(got.line, ==, "a");
    TB_TEST_EXPECT(contains(&got, "\a"));
}

/* ---------------------------------------------------------------------------
 * Keys, entries of several lines, and colors.
 * ------------------------------------------------------------------------- */

/* The editor's keymap is rebound while it runs, and the next read follows
 * it; a sequence of two keys is a binding as one is. */
TB_TEST(terminal_line_editor, rebinding_keys)
{
    tb_line_editor *editor = NULL;
    tb_terminal *terminal = open_terminal(80);
    tb_line_editor_create(NULL, &editor);
    tb_keymap *keymap = tb_line_editor_keymap(editor);
    TB_TEST_REQUIRE_POINTER(keymap, !=, NULL);
    TB_TEST_REQUIRE_INT(tb_keymap_bind_text(keymap, "C-x C-a", "beginning-of-line", NULL), ==,
                        TB_KEYMAP_OK);
    TB_TEST_REQUIRE_INT(tb_keymap_bind_text(keymap, "C-b", "end-of-line", NULL), ==, TB_KEYMAP_OK);
    const char keys[] = {'b', 'c', CTRL('x'), CTRL('a'), 'a', CTRL('b'), 'd', '\r', '\0'};
    expect_line_on(editor, terminal, "", keys, "abcd");
    /* Undo by Ctrl+X Ctrl+U, and Ctrl+_; redo by Alt+_. */
    const char undo[] = {'o', 'n', 'e', ' ', 't', 'w', 'o', CTRL('x'), CTRL('u'), '\r', '\0'};
    expect_line_on(editor, terminal, "", undo, "one ");
    const char redo[] = {'o', 'n', 'e', 0x1F, 0x1b, '_', '!', '\r', '\0'};
    expect_line_on(editor, terminal, "", redo, "one!");
    tb_line_editor_destroy(editor);
    tb_terminal_close(terminal);
}

static bool balanced(tb_text text, void *user)
{
    (void)user;
    size_t depth = 0;
    for (size_t index = 0; index < text.length; index++)
    {
        if (text.bytes[index] == '(')
        {
            depth++;
        }
        if (text.bytes[index] == ')' && depth > 0)
        {
            depth--;
        }
    }
    return depth == 0;
}

/* With several lines, Enter on an unfinished entry begins a new line, drawn
 * on a row of its own after the continuation prompt, and Up moves between
 * the rows before it recalls the history. */
TB_TEST(terminal_line_editor, entries_of_several_lines)
{
    tb_line_editor_options options = {0};
    options.multiline = true;
    options.is_complete = balanced;
    options.continuation_prompt = "... ";
    tb_line_editor *editor = NULL;
    tb_line_editor_create(&options, &editor);
    tb_terminal *terminal = open_terminal(80);
    reading got = read_on(editor, terminal, ">> ", "f(1,\r2)\r");
    TB_TEST_EXPECT_STRING(got.line, ==, "f(1,\n2)");
    TB_TEST_EXPECT(contains(&got, "\r>> f(1,\x1b[K\r\n... 2)\x1b[K\r\x1b[6C"));
    TB_TEST_EXPECT(ends_with(&got, "\r\n\x1b[?2004l"));
    /* Up from the second row goes to the first; Up again recalls. */
    got = read_on(editor, terminal, ">> ", "(\rx" UP "y" UP "\r");
    TB_TEST_EXPECT(contains(&got, "\r>> (y\x1b[K\r\n... x\x1b[K\x1b[1A\r\x1b[5C"));
    TB_TEST_EXPECT_STRING(got.line, ==, "f(1,\n2)");
    /* A recalled entry of two rows over one draws over both rows, and
     * erases what is below the shorter. */
    got = read_on(editor, terminal, ">> ", UP DOWN "\r");
    TB_TEST_EXPECT(contains(&got, "\x1b[1A\r>> \x1b[K\x1b[J\r\x1b[3C"));
    /* Alt+Enter begins a new line whether or not the entry is finished. */
    got = read_on(editor, terminal, ">> ", "a\x1b\rb\r");
    TB_TEST_EXPECT_STRING(got.line, ==, "a\nb");
    tb_line_editor_destroy(editor);
    tb_terminal_close(terminal);
}

/* Spans of digits, in style 1; all else in no span. */
static size_t color_digits(tb_text text, size_t begin, size_t end, tb_edit_span *spans,
                           size_t capacity, void *user)
{
    size_t count = 0;
    (void)user;
    size_t offset = begin;
    while (offset < end && count < capacity)
    {
        if (text.bytes[offset] < '0' || text.bytes[offset] > '9')
        {
            offset++;
            continue;
        }
        const size_t start = offset;
        while (offset < end && text.bytes[offset] >= '0' && text.bytes[offset] <= '9')
        {
            offset++;
        }
        spans[count].begin = start;
        spans[count].end = offset;
        spans[count].style = 1;
        count++;
    }
    return count;
}

/* The buffer's highlighter colors the entry as the options' styles say,
 * and the terminal's default comes back after each colored run. */
TB_TEST(terminal_line_editor, a_highlighted_entry)
{
    tb_screen_style styles[2] = TB_ZERO;
    styles[1].foreground = TB_SCREEN_INDEXED(2);
    styles[1].attributes = TB_SCREEN_BOLD;
    tb_line_editor_options options = {0};
    options.styles = styles;
    options.style_count = TB_TEST_COUNT_OF(styles);
    options.colors = TB_SCREEN_COLORS_256;
    tb_line_editor *editor = NULL;
    tb_line_editor_create(&options, &editor);
    tb_edit_buffer_set_highlighter(tb_line_editor_buffer(editor), color_digits, NULL);
    tb_terminal *terminal = open_terminal(80);
    const reading got = read_on(editor, terminal, "", "x 42 y\r");
    TB_TEST_EXPECT_STRING(got.line, ==, "x 42 y");
    TB_TEST_EXPECT(contains(&got, "\rx \x1b[0;1;32m42\x1b[0m y\x1b[K\r\x1b[6C"));
    tb_line_editor_destroy(editor);
    tb_terminal_close(terminal);
}

/* A terminal's key event is the keystroke a keymap knows: Shift is the
 * character's case, and an event that is no key is none. */
TB_TEST(terminal_line_editor, keystrokes_from_a_terminal)
{
    tb_terminal_event event = TB_ZERO;
    tb_keystroke key = TB_ZERO;
    event.type = TB_TERMINAL_EVENT_KEY;
    event.key = TB_TERMINAL_KEY_CHARACTER;
    event.scalar = 'A';
    event.modifiers = TB_TERMINAL_MODIFIER_SHIFT | TB_TERMINAL_MODIFIER_ALT;
    TB_TEST_REQUIRE(tb_keystroke_from_terminal(&event, &key));
    const tb_keystroke alt_a = TB_KEYSTROKE_CHAR('A', TB_KEYSTROKE_ALT);
    TB_TEST_EXPECT(tb_keystroke_equal(&key, &alt_a));
    event.key = TB_TERMINAL_KEY_F12;
    event.modifiers = TB_TERMINAL_MODIFIER_CONTROL | TB_TERMINAL_MODIFIER_SHIFT;
    TB_TEST_REQUIRE(tb_keystroke_from_terminal(&event, &key));
    const tb_keystroke f12 =
        TB_KEYSTROKE_KEY(TB_KEYSTROKE_F12, TB_KEYSTROKE_CONTROL | TB_KEYSTROKE_SHIFT);
    TB_TEST_EXPECT(tb_keystroke_equal(&key, &f12));
    event.type = TB_TERMINAL_EVENT_FOCUS;
    TB_TEST_EXPECT(!tb_keystroke_from_terminal(&event, &key));
    TB_TEST_EXPECT_UINT(key.scalar, ==, 0);
}

/* ---------------------------------------------------------------------------
 * Plain lines.
 * ------------------------------------------------------------------------- */

typedef struct source
{
    const char *bytes;
    size_t length;
    size_t offset;
    size_t piece; /* Bytes given at a time. */
    bool fails;
} source;

static bool read_source(void *context, char *bytes, size_t capacity, size_t *length)
{
    source *from = (source *)context;
    if (from->fails)
    {
        *length = 0;
        return false;
    }
    size_t count = from->length - from->offset;
    count = count < from->piece ? count : from->piece;
    count = count < capacity ? count : capacity;
    memcpy(bytes, from->bytes + from->offset, count);
    from->offset += count;
    *length = count;
    return true;
}

/* Lines end at line feeds, a carriage return before one dropped, and the
 * last line need not end; then the input has ended. */
TB_TEST(terminal_line_editor, plain_lines)
{
    static const char input[] = "one\r\ntwo\n\nthree";
    source from = {input, sizeof(input) - 1, 0, 3, false};
    tb_line_editor *editor = NULL;
    const char *line = NULL;
    size_t length = 0;
    tb_line_editor_create(NULL, &editor);
    static const char *const expected[] = {"one", "two", "", "three"};
    for (size_t index = 0; index < TB_TEST_COUNT_OF(expected); index++)
    {
        TB_TEST_REQUIRE_INT(tb_line_editor_read_plain(editor, read_source, &from, &line, &length),
                            ==, TB_LINE_OK);
        TB_TEST_EXPECT_STRING(line, ==, expected[index]);
        TB_TEST_EXPECT_UINT(length, ==, tb_str_length(expected[index]));
    }
    TB_TEST_EXPECT_INT(tb_line_editor_read_plain(editor, read_source, &from, &line, &length), ==,
                       TB_LINE_END);
    TB_TEST_EXPECT_POINTER(line, ==, NULL);
    tb_line_editor_destroy(editor);
}

TB_TEST(terminal_line_editor, a_failing_reader)
{
    source from = {"", 0, 0, 1, true};
    tb_line_editor *editor = NULL;
    const char *line = NULL;
    size_t length = 0;
    tb_line_editor_create(NULL, &editor);
    TB_TEST_EXPECT_INT(tb_line_editor_read_plain(editor, read_source, &from, &line, &length), ==,
                       TB_LINE_SYSTEM_ERROR);
    tb_line_editor_destroy(editor);
}

TB_TEST(terminal_line_editor, names)
{
    TB_TEST_EXPECT_STRING(tb_line_result_name(TB_LINE_OK), ==, "ok");
    TB_TEST_EXPECT_STRING(tb_line_result_name(TB_LINE_INTERRUPTED), ==, "interrupted");
    TB_TEST_EXPECT_STRING(tb_line_result_name(TB_LINE_END), ==, "end");
    TB_TEST_EXPECT_STRING(tb_line_result_name(TB_LINE_SYSTEM_ERROR), ==, "system error");
    TB_TEST_EXPECT_STRING(tb_line_result_name((tb_line_result)42), ==, "unknown result");
}
