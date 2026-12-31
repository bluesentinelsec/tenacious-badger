/* Color in console text (badger/color.h): every branch of the policy, over
 * facts the tests choose, so no answer depends on the terminal the tests run
 * in; the process's answer and its choice; and the exact bytes of styled
 * text, diagnostics and diffs, with none of them escaped when uncolored. */
#include "badger/color.h"
#include "badger/str.h"

#include "badger/test.h"

#include <string.h>

/* -------------------------------------------------------------------------
 * A sink that keeps what is written.
 * ------------------------------------------------------------------------- */

#define CAPTURE_CAPACITY 2048

typedef struct capture
{
    char text[CAPTURE_CAPACITY];
    size_t length;
} capture;

static void capture_write(void *context, const char *bytes, size_t length)
{
    capture *const into = (capture *)context;
    const size_t room = CAPTURE_CAPACITY - 1 - into->length;
    const size_t taken = length < room ? length : room;
    memcpy(into->text + into->length, bytes, taken);
    into->length += taken;
    into->text[into->length] = '\0';
}

/* A terminal with nothing in the environment. */
static tb_color_facts terminal_facts(void)
{
    tb_color_facts facts = TB_COLOR_FACTS_INIT;
    facts.terminal = true;
    return facts;
}

/* -------------------------------------------------------------------------
 * The policy.
 * ------------------------------------------------------------------------- */

/* --color never wins over a terminal and over FORCE_COLOR. */
TB_TEST(core_color, never_colors_nothing)
{
    tb_color_facts facts = terminal_facts();
    facts.force_color = "1";
    TB_TEST_EXPECT(!tb_color_decide(TB_COLOR_NEVER, &facts));
}

/* --color always wins over a pipe and over NO_COLOR. */
TB_TEST(core_color, always_colors_a_pipe_and_ignores_no_color)
{
    tb_color_facts facts = TB_COLOR_FACTS_INIT;
    facts.no_color = "1";
    facts.term = "dumb";
    facts.escapes = false;
    TB_TEST_EXPECT(tb_color_decide(TB_COLOR_ALWAYS, &facts));
}

/* auto colors a terminal, and nothing that is not one. */
TB_TEST(core_color, auto_colors_a_terminal_and_not_a_pipe)
{
    const tb_color_facts terminal = terminal_facts();
    const tb_color_facts pipe = TB_COLOR_FACTS_INIT;
    TB_TEST_EXPECT(tb_color_decide(TB_COLOR_AUTO, &terminal));
    TB_TEST_EXPECT(!tb_color_decide(TB_COLOR_AUTO, &pipe));
}

/* NO_COLOR set to anything but "" turns color off (no-color.org); set
 * empty, it is as if unset. */
TB_TEST(core_color, auto_honors_no_color_unless_it_is_empty)
{
    tb_color_facts facts = terminal_facts();
    facts.no_color = "1";
    TB_TEST_EXPECT(!tb_color_decide(TB_COLOR_AUTO, &facts));
    facts.no_color = "";
    TB_TEST_EXPECT(tb_color_decide(TB_COLOR_AUTO, &facts));
}

/* FORCE_COLOR and CLICOLOR_FORCE color a pipe, as CI logs that show color
 * want; "0" and "" do not force. */
TB_TEST(core_color, auto_is_forced_by_force_color_or_clicolor_force)
{
    tb_color_facts facts = TB_COLOR_FACTS_INIT;
    facts.force_color = "1";
    TB_TEST_EXPECT(tb_color_decide(TB_COLOR_AUTO, &facts));
    facts.force_color = "0";
    TB_TEST_EXPECT(!tb_color_decide(TB_COLOR_AUTO, &facts));
    facts.force_color = "";
    TB_TEST_EXPECT(!tb_color_decide(TB_COLOR_AUTO, &facts));
    facts.force_color = NULL;
    facts.clicolor_force = "1";
    TB_TEST_EXPECT(tb_color_decide(TB_COLOR_AUTO, &facts));
    facts.clicolor_force = "0";
    TB_TEST_EXPECT(!tb_color_decide(TB_COLOR_AUTO, &facts));
}

/* The user's opt-out comes before anything that forces color. */
TB_TEST(core_color, no_color_wins_over_force_color)
{
    tb_color_facts facts = terminal_facts();
    facts.no_color = "1";
    facts.force_color = "1";
    facts.clicolor_force = "1";
    TB_TEST_EXPECT(!tb_color_decide(TB_COLOR_AUTO, &facts));
}

/* A dumb terminal shows escapes as text; any other TERM is colored. */
TB_TEST(core_color, auto_does_not_color_a_dumb_terminal)
{
    tb_color_facts facts = terminal_facts();
    facts.term = "dumb";
    TB_TEST_EXPECT(!tb_color_decide(TB_COLOR_AUTO, &facts));
    facts.term = "xterm-256color";
    TB_TEST_EXPECT(tb_color_decide(TB_COLOR_AUTO, &facts));
}

/* A console that refused virtual-terminal processing would print the
 * escapes, so it falls back to plain text; forcing color still colors. */
TB_TEST(core_color, auto_falls_back_where_escapes_cannot_be_shown)
{
    tb_color_facts facts = terminal_facts();
    facts.escapes = false;
    TB_TEST_EXPECT(!tb_color_decide(TB_COLOR_AUTO, &facts));
    facts.force_color = "1";
    TB_TEST_EXPECT(tb_color_decide(TB_COLOR_AUTO, &facts));
}

/* never and always need nothing of the process; never turns nothing on. */
TB_TEST(core_color, never_and_always_decide_without_the_terminal)
{
    TB_TEST_EXPECT(!tb_color_for(TB_COLOR_NEVER, TB_PROCESS_OUTPUT));
    TB_TEST_EXPECT(!tb_color_for(TB_COLOR_NEVER, TB_PROCESS_ERROR));
    TB_TEST_EXPECT(tb_color_for(TB_COLOR_ALWAYS, TB_PROCESS_OUTPUT));
    TB_TEST_EXPECT(tb_color_for(TB_COLOR_ALWAYS, TB_PROCESS_ERROR));
}

/* The process's answer follows its choice, set again and again, for each
 * stream; it starts at auto, and the test puts it back. */
TB_TEST(core_color, the_processes_answer_follows_its_choice)
{
    TB_TEST_EXPECT_UINT(tb_color_get_when(), ==, TB_COLOR_AUTO);
    tb_color_set_when(TB_COLOR_ALWAYS);
    TB_TEST_EXPECT_UINT(tb_color_get_when(), ==, TB_COLOR_ALWAYS);
    TB_TEST_EXPECT(tb_color_enabled(TB_PROCESS_OUTPUT));
    TB_TEST_EXPECT(tb_color_enabled(TB_PROCESS_ERROR));
    tb_color_set_when(TB_COLOR_NEVER);
    TB_TEST_EXPECT(!tb_color_enabled(TB_PROCESS_OUTPUT));
    TB_TEST_EXPECT(!tb_color_enabled(TB_PROCESS_ERROR));
    tb_color_set_when(TB_COLOR_AUTO);
    TB_TEST_EXPECT_UINT(tb_color_get_when(), ==, TB_COLOR_AUTO);
}

TB_TEST(core_color, each_choice_has_the_name_color_gives_it)
{
    TB_TEST_EXPECT_STRING(tb_color_when_name(TB_COLOR_AUTO), ==, "auto");
    TB_TEST_EXPECT_STRING(tb_color_when_name(TB_COLOR_ALWAYS), ==, "always");
    TB_TEST_EXPECT_STRING(tb_color_when_name(TB_COLOR_NEVER), ==, "never");
    TB_TEST_EXPECT_STRING(tb_color_when_name((tb_color_when)99), ==, "unknown");
}

/* -------------------------------------------------------------------------
 * Styled text.
 * ------------------------------------------------------------------------- */

/* Each style's escape is the one the header's table promises. */
TB_TEST(core_color, each_style_has_its_escape)
{
    TB_TEST_EXPECT_STRING(tb_color_style_escape(TB_COLOR_STYLE_PLAIN), ==, "");
    TB_TEST_EXPECT_STRING(tb_color_style_escape(TB_COLOR_STYLE_ERROR), ==, "\x1b[1;31m");
    TB_TEST_EXPECT_STRING(tb_color_style_escape(TB_COLOR_STYLE_WARNING), ==, "\x1b[1;33m");
    TB_TEST_EXPECT_STRING(tb_color_style_escape(TB_COLOR_STYLE_NOTE), ==, "\x1b[2m");
    TB_TEST_EXPECT_STRING(tb_color_style_escape(TB_COLOR_STYLE_SUCCESS), ==, "\x1b[32m");
    TB_TEST_EXPECT_STRING(tb_color_style_escape(TB_COLOR_STYLE_HEADING), ==, "\x1b[1m");
    TB_TEST_EXPECT_STRING(tb_color_style_escape(TB_COLOR_STYLE_EMPHASIS), ==, "\x1b[1;36m");
    TB_TEST_EXPECT_STRING(tb_color_style_escape(TB_COLOR_STYLE_DIM), ==, "\x1b[2m");
    TB_TEST_EXPECT_STRING(tb_color_style_escape(TB_COLOR_STYLE_ADDED), ==, "\x1b[32m");
    TB_TEST_EXPECT_STRING(tb_color_style_escape(TB_COLOR_STYLE_REMOVED), ==, "\x1b[31m");
    TB_TEST_EXPECT_STRING(tb_color_style_escape((tb_color_style)99), ==, "");
}

/* Colored, the text is wrapped in its escape and the reset; uncolored, or
 * plain, it is the same bytes alone. */
TB_TEST(core_color, styled_text_is_escaped_only_when_colored)
{
    capture colored = TB_ZERO;
    capture uncolored = TB_ZERO;
    capture plain = TB_ZERO;

    const size_t written =
        tb_color_write(capture_write, &colored, true, TB_COLOR_STYLE_SUCCESS, "PASS %d", 3);
    (void)tb_color_write(capture_write, &uncolored, false, TB_COLOR_STYLE_SUCCESS, "PASS %d", 3);
    (void)tb_color_write(capture_write, &plain, true, TB_COLOR_STYLE_PLAIN, "PASS %d", 3);
    TB_TEST_EXPECT_STRING(colored.text, ==, "\x1b[32mPASS 3\x1b[0m");
    TB_TEST_EXPECT_UINT(written, ==, colored.length);
    TB_TEST_EXPECT_STRING(uncolored.text, ==, "PASS 3");
    TB_TEST_EXPECT_STRING(plain.text, ==, "PASS 3");
}

/* -------------------------------------------------------------------------
 * Diagnostics.
 * ------------------------------------------------------------------------- */

static void expect_diagnostic(const char *line, const char *expected)
{
    capture colored = TB_ZERO;
    capture uncolored = TB_ZERO;
    tb_color_write_diagnostic(capture_write, &colored, true, line, tb_str_length(line));
    tb_color_write_diagnostic(capture_write, &uncolored, false, line, tb_str_length(line));
    TB_TEST_EXPECT_STRING(colored.text, ==, expected);
    TB_TEST_EXPECT_STRING(uncolored.text, ==, line);
}

/* Decision 0010's shape: the place bold, error: red, the rule dim. */
TB_TEST(core_color, an_error_is_colored_in_its_parts)
{
    expect_diagnostic("main.rb:3:5: error: unexpected end [syntax]\n",
                      "\x1b[1mmain.rb:3:5:\x1b[0m \x1b[1;31merror:\x1b[0m unexpected end "
                      "\x1b[2m[syntax]\x1b[0m\n");
}

TB_TEST(core_color, a_warning_and_a_note_have_their_own_styles)
{
    expect_diagnostic("lib/a.rb:1: warning: unused [style]\n",
                      "\x1b[1mlib/a.rb:1:\x1b[0m \x1b[1;33mwarning:\x1b[0m unused "
                      "\x1b[2m[style]\x1b[0m\n");
    expect_diagnostic("lib/a.rb: note: see here\n",
                      "\x1b[1mlib/a.rb:\x1b[0m \x1b[2mnote:\x1b[0m see here\n");
}

/* A command's error has the shape too, its place the command; and
 * badger new's, without a place. */
TB_TEST(core_color, a_commands_error_and_a_bare_error_are_colored)
{
    expect_diagnostic("badger new: error: no such flag\n",
                      "\x1b[1mbadger new:\x1b[0m \x1b[1;31merror:\x1b[0m no such flag\n");
    expect_diagnostic("error: the name is taken\n", "\x1b[1;31merror:\x1b[0m the name is taken\n");
}

/* A Windows path's drive colon is part of the place. */
TB_TEST(core_color, a_windows_path_is_one_place)
{
    expect_diagnostic("C:\\work\\main.rb:2:1: error: x [syntax]",
                      "\x1b[1mC:\\work\\main.rb:2:1:\x1b[0m \x1b[1;31merror:\x1b[0m x "
                      "\x1b[2m[syntax]\x1b[0m");
}

/* Brackets that are not a rule's name stay in the message. */
TB_TEST(core_color, a_message_ending_in_brackets_keeps_them)
{
    expect_diagnostic("a.rb:1:1: error: expected [1, 2]\n",
                      "\x1b[1ma.rb:1:1:\x1b[0m \x1b[1;31merror:\x1b[0m expected [1, 2]\n");
}

/* A backtrace's lines have no severity: they are written as they are, and
 * each line of several is colored on its own. */
TB_TEST(core_color, lines_without_a_severity_are_left_alone)
{
    expect_diagnostic("main.rb:3: boom (RuntimeError)\n\tfrom main.rb:7\n",
                      "main.rb:3: boom (RuntimeError)\n\tfrom main.rb:7\n");
    expect_diagnostic("one: error: a\ntwo: error: b\n",
                      "\x1b[1mone:\x1b[0m \x1b[1;31merror:\x1b[0m a\n"
                      "\x1b[1mtwo:\x1b[0m \x1b[1;31merror:\x1b[0m b\n");
    /* "errors:" is no severity. */
    expect_diagnostic("errors: none\n", "errors: none\n");
}

/* -------------------------------------------------------------------------
 * Diffs.
 * ------------------------------------------------------------------------- */

TB_TEST(core_color, a_diff_is_colored_line_by_line)
{
    static const char diff[] = "--- a/x.rb\n+++ b/x.rb\n@@ -1,2 +1,2 @@\n-old\n+new\n same\n";
    capture colored = TB_ZERO;
    capture uncolored = TB_ZERO;

    tb_color_write_diff(capture_write, &colored, true, diff, sizeof(diff) - 1);
    tb_color_write_diff(capture_write, &uncolored, false, diff, sizeof(diff) - 1);
    TB_TEST_EXPECT_STRING(colored.text, ==,
                          "\x1b[1m--- a/x.rb\x1b[0m\n\x1b[1m+++ b/x.rb\x1b[0m\n"
                          "\x1b[2m@@ -1,2 +1,2 @@\x1b[0m\n\x1b[31m-old\x1b[0m\n"
                          "\x1b[32m+new\x1b[0m\n same\n");
    TB_TEST_EXPECT_STRING(uncolored.text, ==, diff);
}

/* A removed line that begins "-- " is not a file's header unless "+++ "
 * follows it. */
TB_TEST(core_color, a_removed_line_like_a_header_is_still_removed)
{
    static const char diff[] = "@@ -1 +1 @@\n--- note\n+++ note\n--- gone\n";
    capture colored = TB_ZERO;

    tb_color_write_diff(capture_write, &colored, true, diff, sizeof(diff) - 1);
    TB_TEST_EXPECT_STRING(colored.text, ==,
                          "\x1b[2m@@ -1 +1 @@\x1b[0m\n\x1b[1m--- note\x1b[0m\n"
                          "\x1b[1m+++ note\x1b[0m\n\x1b[31m--- gone\x1b[0m\n");
}
