/* badger/ruby_repl.h: the Ruby REPL driven by keys with no terminal, as a
 * GUI drives it; by lines from a reader, as a pipe does; and on a virtual
 * terminal through the line editor. Values and errors are printed where
 * they belong, an unfinished entry goes on to a new line, Tab completes
 * Ruby's names, commands answer, and the history outlives the REPL in its
 * file. */
#include "badger/test.h"

#include "badger/file.h"
#include "badger/fmt.h"
#include "badger/fs.h"
#include "badger/platform.h"
#include "badger/ruby_repl.h"
#include "badger/shutdown.h"
#include "badger/str.h"
#include "badger/text_builder.h"
#include "badger/thread.h"
#include "badger/utf8.h"
#include "badger/vfs.h"

#include <stdbool.h>
#include <stddef.h>

/* What the REPL wrote, stream by stream. */
typedef struct repl_capture
{
    tb_text_builder output;
    tb_text_builder error;
    const char *input; /* What reading gives, then the end; NULL for none. */
    size_t input_offset;
} repl_capture;

static bool repl_capture_write(void *context, tb_script_stream stream, const char *bytes,
                               size_t length)
{
    repl_capture *capture = (repl_capture *)context;
    tb_text_builder_append(stream == TB_SCRIPT_ERROR ? &capture->error : &capture->output,
                           tb_text_make(bytes, length));
    return true;
}

static bool repl_capture_read(void *context, char *bytes, size_t capacity, size_t *length)
{
    repl_capture *capture = (repl_capture *)context;
    *length = 0;
    if (capture->input == NULL)
    {
        return true;
    }
    const size_t total = tb_str_length(capture->input);
    while (*length < capacity && capture->input_offset < total)
    {
        bytes[*length] = capture->input[capture->input_offset];
        (*length)++;
        capture->input_offset++;
    }
    return true;
}

static bool repl_capture_flush(void *context)
{
    (void)context;
    return true;
}

/* A REPL of its own state, writing into a capture; echoing its entries. */
typedef struct repl_fixture
{
    repl_capture capture;
    tb_script_console console;
    tb_ruby_repl *repl;
} repl_fixture;

static void repl_open_with(repl_fixture *fixture, tb_ruby_repl_options *options)
{
    *fixture = TB_LITERAL(repl_fixture) TB_ZERO;
    tb_text_builder_init(&fixture->capture.output, NULL);
    tb_text_builder_init(&fixture->capture.error, NULL);
    fixture->console = TB_LITERAL(tb_script_console){repl_capture_write, repl_capture_read,
                                                     repl_capture_flush, &fixture->capture};
    options->console = &fixture->console;
    TB_TEST_REQUIRE_UINT(tb_ruby_repl_create(options, &fixture->repl), ==, TB_SCRIPT_OK);
}

static void repl_open(repl_fixture *fixture)
{
    tb_ruby_repl_options options = {0};
    options.echo = true;
    repl_open_with(fixture, &options);
}

static void repl_close(repl_fixture *fixture)
{
    tb_ruby_repl_destroy(fixture->repl);
    tb_text_builder_release(&fixture->capture.output);
    tb_text_builder_release(&fixture->capture.error);
}

static const char *repl_output(const repl_fixture *fixture)
{
    return tb_text_builder_cstr(&fixture->capture.output);
}

static const char *repl_error(const repl_fixture *fixture)
{
    return tb_text_builder_cstr(&fixture->capture.error);
}

static void repl_clear(repl_fixture *fixture)
{
    tb_text_builder_truncate(&fixture->capture.output, 0);
    tb_text_builder_truncate(&fixture->capture.error, 0);
}

/* Presses keys: words apart, each a keystroke (Tab, C-r, Enter) or text to
 * type, and "Space" for a space. Returns the last key's signal. */
static tb_edit_signal repl_press(repl_fixture *fixture, const char *keys)
{
    tb_edit_signal signal = TB_EDIT_SIGNAL_NONE;
    tb_text_splitter words = tb_text_split(tb_text_from_cstr(keys), TB_TEXT(" "));
    tb_text word = {0};
    while (tb_text_split_next(&words, &word))
    {
        tb_keystroke key = TB_ZERO;
        size_t count = 0;
        if (word.length > 1 && tb_keystroke_parse(word, &key, 1, &count, NULL))
        {
            signal = tb_ruby_repl_key(fixture->repl, &key);
            continue;
        }
        for (size_t offset = 0; offset < word.length;)
        {
            uint32_t scalar = 0;
            size_t next = 0;
            TB_TEST_REQUIRE(tb_utf8_decode(word.bytes, word.length, offset, &scalar, &next));
            key = TB_KEYSTROKE_CHAR(scalar, 0);
            signal = tb_ruby_repl_key(fixture->repl, &key);
            offset = next;
        }
    }
    return signal;
}

static bool repl_says(const char *text, const char *part)
{
    return tb_str_find(text, 0, TB_STR_END, part) != TB_STR_NOT_FOUND;
}

static tb_text repl_buffer(const repl_fixture *fixture)
{
    return tb_edit_buffer_text(tb_ruby_repl_buffer(fixture->repl));
}

/* ---------------------------------------------------------------------------
 * Driven by keys, with no terminal.
 * ------------------------------------------------------------------------- */

/* Entries typed and taken with Enter: each written after its prompt, its
 * value after =>, its locals kept for the next, and `_` the last value. */
TB_TEST(ruby_repl, typed_entries_are_evaluated_and_their_values_printed)
{
    repl_fixture fixture = TB_ZERO;
    repl_open(&fixture);
    TB_TEST_EXPECT_UINT(repl_press(&fixture, "x Space = Space 6 Space * Space 7 Enter"), ==,
                        TB_EDIT_SIGNAL_ACCEPT);
    repl_press(&fixture, "x Space + Space 1 Enter _ Space * Space 2 Enter");
    repl_press(&fixture, "puts(\"hi\") Enter");
    TB_TEST_EXPECT_STRING(repl_output(&fixture), ==,
                          ">> x = 6 * 7\n=> 42\n>> x + 1\n=> 43\n>> _ * 2\n=> 86\n"
                          ">> puts(\"hi\")\nhi\n=> nil\n");
    TB_TEST_EXPECT_STRING(repl_error(&fixture), ==, "");
    TB_TEST_EXPECT_UINT(repl_buffer(&fixture).length, ==, 0u);
    TB_TEST_EXPECT_UINT(tb_line_history_count(tb_ruby_repl_history(fixture.repl)), ==, 4u);
    repl_close(&fixture);
}

/* What the REPL writes of its own, given to an output function a styled
 * run at a time: a front end that draws its own colors needs no escape
 * sequences to parse. What entries print still goes to the console. */
typedef struct repl_runs
{
    tb_text_builder text; /* each run as "[style]text" */
} repl_runs;

static void repl_runs_output(tb_script_stream stream, uint32_t style, tb_text text, void *user)
{
    repl_runs *runs = (repl_runs *)user;
    TB_TEST_EXPECT(text.length > 0);
    (void)tb_text_builder_append_format(&runs->text, "[%u%s]", style,
                                        stream == TB_SCRIPT_ERROR ? "!" : "");
    tb_text_builder_append(&runs->text, text);
}

TB_TEST(ruby_repl, an_output_function_is_given_what_the_repl_writes_a_styled_run_at_a_time)
{
    repl_runs runs = {0};
    tb_text_builder_init(&runs.text, NULL);
    tb_ruby_repl_options options = {0};
    options.echo = true;
    options.output = repl_runs_output;
    options.output_user = &runs;
    repl_fixture fixture = TB_ZERO;
    repl_open_with(&fixture, &options);

    repl_press(&fixture, "x Space = Space :sym Enter");
    tb_text_builder expected = TB_TEXT_BUILDER_INIT;
    (void)tb_text_builder_append_format(
        &expected, "[%u]>> [0]x = [%u]:sym[0]\n[%u]=> [%u]:sym[0]\n",
        (unsigned)TB_RUBY_REPL_STYLE_PROMPT, (unsigned)TB_SCRIPT_TOKEN_SYMBOL,
        (unsigned)TB_RUBY_REPL_STYLE_NOTE, (unsigned)TB_SCRIPT_TOKEN_SYMBOL);
    TB_TEST_EXPECT_STRING(tb_text_builder_cstr(&runs.text), ==, tb_text_builder_cstr(&expected));

    tb_text_builder_truncate(&runs.text, 0);
    repl_press(&fixture, "puts(1) Enter");
    TB_TEST_EXPECT_STRING(repl_output(&fixture), ==, "1\n");
    tb_text_builder_truncate(&runs.text, 0);
    repl_press(&fixture, "raise(\"no\") Enter");
    tb_text_builder_truncate(&expected, 0);
    (void)tb_text_builder_append_format(&expected, "[%u!](repl):3: no (RuntimeError)[0!]\n",
                                        (unsigned)TB_RUBY_REPL_STYLE_ERROR);
    TB_TEST_EXPECT(repl_says(tb_text_builder_cstr(&runs.text), tb_text_builder_cstr(&expected)));
    TB_TEST_EXPECT_STRING(repl_output(&fixture), ==, "1\n");
    TB_TEST_EXPECT_STRING(repl_error(&fixture), ==, "");

    tb_text_builder_release(&expected);
    tb_text_builder_release(&runs.text);
    repl_close(&fixture);
}

/* An entry Ruby says is unfinished goes on to a new line at Enter, and is
 * taken whole once it is finished. */
TB_TEST(ruby_repl, an_unfinished_entry_goes_on_to_a_new_line)
{
    repl_fixture fixture = TB_ZERO;
    repl_open(&fixture);
    TB_TEST_EXPECT_UINT(repl_press(&fixture, "def Space twice(n) Enter"), ==, TB_EDIT_SIGNAL_NONE);
    repl_press(&fixture, "n Space * Space 2 Enter");
    TB_TEST_EXPECT(tb_text_equal(repl_buffer(&fixture), TB_TEXT("def twice(n)\nn * 2\n")));
    TB_TEST_EXPECT_STRING(repl_output(&fixture), ==, "");
    TB_TEST_EXPECT_STRING(tb_ruby_repl_prompt(fixture.repl, 2), ==, ".. ");
    repl_press(&fixture, "end Enter twice(21) Enter");
    TB_TEST_EXPECT_STRING(repl_output(&fixture), ==,
                          ">> def twice(n)\n.. n * 2\n.. end\n=> :twice\n>> twice(21)\n=> 42\n");
    repl_close(&fixture);
}

/* An error goes to the error stream as Ruby reports it, with its
 * backtrace through the methods entries defined; a syntax error too; and
 * the REPL goes on. */
TB_TEST(ruby_repl, errors_are_printed_with_their_backtrace_and_the_repl_goes_on)
{
    repl_fixture fixture = TB_ZERO;
    repl_open(&fixture);
    repl_press(&fixture, "def Space boom Enter raise(\"no\") Enter end Enter boom Enter");
    TB_TEST_EXPECT_STRING(repl_error(&fixture), ==,
                          "(repl):2:in boom: no (RuntimeError)\n\tfrom (repl):4\n");
    repl_clear(&fixture);
    repl_press(&fixture, "1 Space + Space ) Enter");
    TB_TEST_EXPECT_STRING(repl_error(&fixture), ==,
                          "(repl):5: syntax error, unexpected ')' (SyntaxError)\n");
    repl_press(&fixture, "2 Enter");
    TB_TEST_EXPECT(repl_says(repl_output(&fixture), "=> 2\n"));
    TB_TEST_EXPECT(!tb_ruby_repl_ended(fixture.repl));
    repl_close(&fixture);
}

/* `exit` ends the REPL with its status; so do `.exit`, `quit`, and Ctrl+D
 * on an empty entry. */
TB_TEST(ruby_repl, the_ways_to_leave)
{
    static const char *const leaving[] = {"exit(3) Enter", ".exit Space 4 Enter", "quit Enter",
                                          "C-d"};
    static const int statuses[] = {3, 4, 0, 0};
    for (size_t index = 0; index < sizeof(leaving) / sizeof(leaving[0]); index++)
    {
        TB_TEST_CONTEXT("%s", leaving[index]);
        repl_fixture fixture = TB_ZERO;
        repl_open(&fixture);
        TB_TEST_EXPECT_UINT(repl_press(&fixture, leaving[index]), ==, TB_EDIT_SIGNAL_END);
        TB_TEST_EXPECT(tb_ruby_repl_ended(fixture.repl));
        TB_TEST_EXPECT_INT(tb_ruby_repl_exit_status(fixture.repl), ==, statuses[index]);
        /* Nothing more is taken once it has ended. */
        TB_TEST_EXPECT_UINT(repl_press(&fixture, "1 Enter"), ==, TB_EDIT_SIGNAL_END);
        TB_TEST_EXPECT(!tb_ruby_repl_submit(fixture.repl, TB_TEXT("2")));
        repl_close(&fixture);
    }
}

/* Ctrl+C abandons the entry being typed, unevaluated and unremembered. */
TB_TEST(ruby_repl, ctrl_c_abandons_the_entry)
{
    repl_fixture fixture = TB_ZERO;
    repl_open(&fixture);
    TB_TEST_EXPECT_UINT(repl_press(&fixture, "def Space f Enter 1 C-c"), ==,
                        TB_EDIT_SIGNAL_INTERRUPT);
    TB_TEST_EXPECT_UINT(repl_buffer(&fixture).length, ==, 0u);
    repl_press(&fixture, "7 Enter");
    TB_TEST_EXPECT_STRING(repl_output(&fixture), ==, ">> 7\n=> 7\n");
    TB_TEST_EXPECT_UINT(tb_line_history_count(tb_ruby_repl_history(fixture.repl)), ==, 1u);
    repl_close(&fixture);
}

/* ---------------------------------------------------------------------------
 * Completion.
 * ------------------------------------------------------------------------- */

/* Tab completes a local, a receiver's method, a module's constant after
 * `::`, a keyword and a command; twice, it lists what an ambiguous word
 * could be. */
TB_TEST(ruby_repl, tab_completes_rubys_names)
{
    repl_fixture fixture = TB_ZERO;
    repl_open(&fixture);
    repl_press(&fixture, "greeting Space = Space \"hello\" Enter");
    repl_press(&fixture, "gree Tab");
    TB_TEST_EXPECT(tb_text_equal(repl_buffer(&fixture), TB_TEXT("greeting")));
    repl_press(&fixture, ".upc Tab");
    TB_TEST_EXPECT(tb_text_equal(repl_buffer(&fixture), TB_TEXT("greeting.upcase")));
    repl_press(&fixture, "Enter");
    TB_TEST_EXPECT(repl_says(repl_output(&fixture), "=> \"HELLO\"\n"));

    repl_press(&fixture, "module Space Fleet; Space SIZE Space = Space 3; Space end Enter");
    repl_press(&fixture, "Fleet::S Tab");
    TB_TEST_EXPECT(tb_text_equal(repl_buffer(&fixture), TB_TEXT("Fleet::SIZE")));
    repl_press(&fixture, "C-u \"abc\".rev Tab");
    TB_TEST_EXPECT(tb_text_equal(repl_buffer(&fixture), TB_TEXT("\"abc\".reverse")));
    repl_press(&fixture, "C-u whil Tab");
    TB_TEST_EXPECT(tb_text_equal(repl_buffer(&fixture), TB_TEXT("while")));
    repl_press(&fixture, "C-u .hist Tab");
    TB_TEST_EXPECT(tb_text_equal(repl_buffer(&fixture), TB_TEXT(".history")));

    /* "greeting.up" could be upcase or upto: Tab, then Tab again to list. */
    repl_press(&fixture, "C-u greeting.up");
    TB_TEST_EXPECT_UINT(repl_press(&fixture, "Tab"), ==, TB_EDIT_SIGNAL_BELL);
    TB_TEST_EXPECT_UINT(repl_press(&fixture, "Tab"), ==, TB_EDIT_SIGNAL_LIST_COMPLETIONS);
    tb_completion *completion = tb_ruby_repl_completion(fixture.repl);
    TB_TEST_REQUIRE_UINT(tb_completion_count(completion), >=, 2u);
    TB_TEST_EXPECT(tb_text_equal(tb_completion_at(completion, 0)->tag, TB_TEXT("method")));
    repl_close(&fixture);
}

/* Completion runs no code: a method's result is no receiver it finds. */
TB_TEST(ruby_repl, completion_runs_nothing)
{
    repl_fixture fixture = TB_ZERO;
    repl_open(&fixture);
    repl_press(&fixture, "$calls Space = Space 0 Enter");
    repl_press(&fixture, "def Space made; Space $calls Space += Space 1; Space \"x\"; Space end "
                         "Enter");
    repl_press(&fixture, "made.upc Tab Tab C-u $calls Enter");
    TB_TEST_EXPECT(repl_says(repl_output(&fixture), ">> $calls\n=> 0\n"));
    repl_close(&fixture);
}

/* A `require` completes the scripts and directories of the REPL's
 * directory, as a tool project lays them out. */
TB_TEST(ruby_repl, a_require_completes_the_directorys_scripts)
{
    char root[1024] = {0};
    TB_TEST_REQUIRE_UINT(
        tb_fs_temp_directory(TB_LITERAL(tb_path_view){NULL, 0}, root, sizeof(root)), ==, TB_FS_OK);
    char lib[1100] = {0};
    char ship[1200] = {0};
    (void)tb_fmt_buffer(lib, sizeof(lib), "%s/lib", root);
    (void)tb_fmt_buffer(ship, sizeof(ship), "%s/lib/spaceship.rb", root);
    TB_TEST_REQUIRE_UINT(tb_fs_make_directories(TB_LITERAL(tb_path_view){lib, tb_str_length(lib)}),
                         ==, TB_FS_OK);
    const char source[] = "class Spaceship\n  def speed\n    return 9\n  end\nend\n";
    TB_TEST_REQUIRE_UINT(tb_fs_write_file(TB_LITERAL(tb_path_view){ship, tb_str_length(ship)},
                                          source, sizeof(source) - 1),
                         ==, TB_FS_OK);

    repl_fixture fixture = TB_ZERO;
    tb_ruby_repl_options options = {0};
    options.directory = root;
    repl_open_with(&fixture, &options);
    repl_press(&fixture, "require(\"li Tab");
    TB_TEST_EXPECT(tb_text_equal(repl_buffer(&fixture), TB_TEXT("require(\"lib/")));
    repl_press(&fixture, "sp Tab \") Enter Spaceship.new.speed Enter");
    TB_TEST_EXPECT_STRING(repl_output(&fixture), ==, "=> true\n=> 9\n");
    repl_close(&fixture);

    (void)tb_fs_remove(TB_LITERAL(tb_path_view){ship, tb_str_length(ship)});
    (void)tb_fs_remove(TB_LITERAL(tb_path_view){lib, tb_str_length(lib)});
    (void)tb_fs_remove(TB_LITERAL(tb_path_view){root, tb_str_length(root)});
}

/* ---------------------------------------------------------------------------
 * Commands.
 * ------------------------------------------------------------------------- */

static void repl_command_shout(tb_ruby_repl *repl, tb_text argument, void *user)
{
    size_t *calls = (size_t *)user;
    (*calls)++;
    tb_text upper = tb_text_upper(NULL, argument);
    tb_ruby_repl_write(repl, TB_SCRIPT_OUTPUT, upper);
    tb_ruby_repl_write(repl, TB_SCRIPT_OUTPUT, TB_TEXT("\n"));
    tb_text_free(NULL, upper);
}

/* The standard commands answer, a program adds its own, and a name of none
 * says how to find them. */
TB_TEST(ruby_repl, commands_answer_and_a_program_adds_its_own)
{
    repl_fixture fixture = TB_ZERO;
    repl_open(&fixture);
    repl_press(&fixture, ".help Enter");
    TB_TEST_EXPECT(repl_says(repl_output(&fixture), ".keys"));
    TB_TEST_EXPECT(repl_says(repl_output(&fixture), "Tab completes"));
    repl_clear(&fixture);
    repl_press(&fixture, ".keys Enter");
    TB_TEST_EXPECT(repl_says(repl_output(&fixture), "reverse-search-history"));
    repl_clear(&fixture);
    repl_press(&fixture, "speed Space = Space 3 Enter .ls Enter");
    TB_TEST_EXPECT(repl_says(repl_output(&fixture), "locals:  speed\n"));
    TB_TEST_EXPECT(repl_says(repl_output(&fixture), "constants:"));
    repl_clear(&fixture);
    repl_press(&fixture, ".ls Space speed Enter");
    TB_TEST_EXPECT(repl_says(repl_output(&fixture), "methods:"));
    TB_TEST_EXPECT(repl_says(repl_output(&fixture), "times"));
    repl_clear(&fixture);
    repl_press(&fixture, ".ls Space nothing_here Enter");
    TB_TEST_EXPECT(repl_says(repl_error(&fixture), "nothing_here is none"));
    repl_clear(&fixture);
    repl_press(&fixture, ".history Space 2 Enter");
    TB_TEST_EXPECT_STRING(repl_output(&fixture), ==,
                          ">> .history 2\n    6  .ls nothing_here\n    7  .history 2\n");
    repl_clear(&fixture);
    repl_press(&fixture, ".nope Enter");
    TB_TEST_EXPECT_STRING(repl_error(&fixture), ==,
                          "no command is named .nope: .help lists them\n");

    size_t calls = 0;
    const tb_ruby_repl_command shout = {"shout", "Say it louder.", repl_command_shout, &calls};
    TB_TEST_EXPECT(tb_ruby_repl_add_command(fixture.repl, &shout));
    const tb_ruby_repl_command wrong = {"Shout!", "", repl_command_shout, &calls};
    TB_TEST_EXPECT(!tb_ruby_repl_add_command(fixture.repl, &wrong));
    repl_clear(&fixture);
    repl_press(&fixture, ".shout Space hello Enter");
    TB_TEST_EXPECT_STRING(repl_output(&fixture), ==, ">> .shout hello\nHELLO\n");
    TB_TEST_EXPECT_UINT(calls, ==, 1u);
    repl_close(&fixture);
}

/* ---------------------------------------------------------------------------
 * Colors.
 * ------------------------------------------------------------------------- */

/* The entry's highlighter gives each token's kind as its style, and with
 * colors a value is printed in its tokens' colors; without, plainly. */
TB_TEST(ruby_repl, colors_follow_the_tokens)
{
    repl_fixture fixture = TB_ZERO;
    tb_ruby_repl_options options = {0};
    options.color = true;
    repl_open_with(&fixture, &options);
    repl_press(&fixture, "def Space f");
    tb_edit_span spans[8] = TB_ZERO;
    const size_t count = tb_edit_buffer_styles(tb_ruby_repl_buffer(fixture.repl), 0, 5, spans, 8);
    TB_TEST_REQUIRE_UINT(count, ==, 1u);
    TB_TEST_EXPECT_UINT(spans[0].begin, ==, 0u);
    TB_TEST_EXPECT_UINT(spans[0].end, ==, 3u);
    TB_TEST_EXPECT_UINT(spans[0].style, ==, TB_SCRIPT_TOKEN_KEYWORD);
    repl_press(&fixture, "C-u :sym Enter");
    TB_TEST_EXPECT(repl_says(repl_output(&fixture), "\x1b["));
    TB_TEST_EXPECT(repl_says(repl_output(&fixture), ":sym\x1b[0m"));
    repl_close(&fixture);

    repl_open(&fixture);
    repl_press(&fixture, ":sym Enter");
    TB_TEST_EXPECT(!repl_says(repl_output(&fixture), "\x1b["));
    repl_close(&fixture);
}

/* ---------------------------------------------------------------------------
 * Other front ends.
 * ------------------------------------------------------------------------- */

static bool repl_read_lines(void *context, char *bytes, size_t capacity, size_t *length)
{
    return repl_capture_read(context, bytes, capacity, length);
}

/* From a pipe: lines joined until the entry is whole, each value printed;
 * what is left at the end of the input is evaluated, to say why it is not
 * whole. */
TB_TEST(ruby_repl, plain_input_is_read_an_entry_at_a_time)
{
    repl_fixture fixture = TB_ZERO;
    tb_ruby_repl_options options = {0};
    repl_open_with(&fixture, &options);
    repl_capture lines = TB_ZERO;
    lines.input = "total = 0\n[1, 2, 3].each do |n|\n  total += n\nend\ntotal\ndef broken\n";
    TB_TEST_EXPECT_INT(tb_ruby_repl_run_plain(fixture.repl, repl_read_lines, &lines), ==, 0);
    TB_TEST_EXPECT_STRING(repl_output(&fixture), ==, "=> 0\n=> [1, 2, 3]\n=> 6\n");
    TB_TEST_EXPECT(repl_says(repl_error(&fixture), "SyntaxError"));
    repl_close(&fixture);

    repl_open_with(&fixture, &options);
    lines = TB_LITERAL(repl_capture) TB_ZERO;
    lines.input = "exit(5)\nputs(\"never\")\n";
    TB_TEST_EXPECT_INT(tb_ruby_repl_run_plain(fixture.repl, repl_read_lines, &lines), ==, 5);
    TB_TEST_EXPECT_STRING(repl_output(&fixture), ==, "");
    repl_close(&fixture);
}

/* On a terminal, the line editor reads each entry with the REPL's history,
 * completion and keymap, and draws its tokens' colors. */
TB_TEST(ruby_repl, a_terminal_is_read_through_the_line_editor)
{
    repl_fixture fixture = TB_ZERO;
    tb_ruby_repl_options options = {0};
    options.color = true;
    options.banner = "";
    repl_open_with(&fixture, &options);
    tb_terminal_virtual_options terminal_options = {TB_TERMINAL_OPTIONS_INIT, 80, 24};
    tb_terminal *terminal = NULL;
    tb_terminal_open_virtual(&terminal_options, &terminal);
    const char keys[] = "word = \"abc\"\rword.rev\t\rdef f\r1\rend\r\x04";
    tb_terminal_feed(terminal, keys, sizeof(keys) - 1);
    TB_TEST_EXPECT_INT(tb_ruby_repl_run(fixture.repl, terminal, NULL), ==, 0);
    TB_TEST_EXPECT(repl_says(repl_output(&fixture), "\"cba\""));
    TB_TEST_EXPECT(repl_says(repl_output(&fixture), ":f"));
    size_t drawn_length = 0;
    const char *drawn = tb_terminal_output(terminal, &drawn_length);
    tb_text_builder screen = TB_TEXT_BUILDER_INIT;
    tb_text_builder_append(&screen, tb_text_make(drawn, drawn_length));
    TB_TEST_EXPECT(repl_says(tb_text_builder_cstr(&screen), ".. "));
    TB_TEST_EXPECT(repl_says(tb_text_builder_cstr(&screen), "word.reverse"));
    TB_TEST_EXPECT(repl_says(tb_text_builder_cstr(&screen), "\x1b[0;35mdef"));
    tb_text_builder_release(&screen);
    tb_terminal_close(terminal);
    TB_TEST_EXPECT_UINT(tb_line_history_count(tb_ruby_repl_history(fixture.repl)), ==, 3u);
    repl_close(&fixture);
}

/* The history is written to its file after each entry, and the next REPL
 * begins with it; a multi-line entry comes back whole. */
TB_TEST(ruby_repl, the_history_outlives_the_repl_in_its_file)
{
    char root[1024] = {0};
    TB_TEST_REQUIRE_UINT(
        tb_fs_temp_directory(TB_LITERAL(tb_path_view){NULL, 0}, root, sizeof(root)), ==, TB_FS_OK);
    char path[1200] = {0};
    char directory[1100] = {0};
    (void)tb_fmt_buffer(directory, sizeof(directory), "%s/home", root);
    (void)tb_fmt_buffer(path, sizeof(path), "%s/repl_history", directory);

    repl_fixture fixture = TB_ZERO;
    tb_ruby_repl_options options = {0};
    options.history_path = path;
    repl_open_with(&fixture, &options);
    repl_press(&fixture, "1 Enter def Space g Enter 2 Enter end Enter");
    repl_close(&fixture);

    repl_open_with(&fixture, &options);
    tb_line_history *history = tb_ruby_repl_history(fixture.repl);
    TB_TEST_REQUIRE_UINT(tb_line_history_count(history), ==, 2u);
    TB_TEST_EXPECT(tb_text_equal(tb_line_history_at(history, 1).text, TB_TEXT("def g\n2\nend")));
    repl_press(&fixture, "C-p");
    TB_TEST_EXPECT(tb_text_equal(repl_buffer(&fixture), TB_TEXT("def g\n2\nend")));
    TB_TEST_EXPECT_STRING(repl_error(&fixture), ==, "");
    repl_close(&fixture);

    (void)tb_fs_remove(TB_LITERAL(tb_path_view){path, tb_str_length(path)});
    (void)tb_fs_remove(TB_LITERAL(tb_path_view){directory, tb_str_length(directory)});
    (void)tb_fs_remove(TB_LITERAL(tb_path_view){root, tb_str_length(root)});
}

/* A state of the caller's is borrowed: the REPL runs in it and leaves it,
 * with what the entries defined; a state with a session is refused. */
TB_TEST(ruby_repl, a_callers_state_is_borrowed)
{
    tb_vfs *vfs = tb_vfs_create(NULL);
    tb_script_config config = TB_SCRIPT_CONFIG_INIT;
    config.vfs = vfs;
    tb_script *script = NULL;
    TB_TEST_REQUIRE_UINT(tb_script_create(&config, &script), ==, TB_SCRIPT_OK);
    repl_fixture fixture = TB_ZERO;
    tb_ruby_repl_options options = {0};
    options.script = script;
    repl_open_with(&fixture, &options);
    tb_ruby_repl *second = NULL;
    TB_TEST_EXPECT_UINT(tb_ruby_repl_create(&options, &second), ==, TB_SCRIPT_IN_USE);
    TB_TEST_EXPECT(second == NULL);
    repl_press(&fixture, "def Space kept Space = Space 11 Enter");
    /* Without the console feature, `exit` alone still leaves. */
    repl_press(&fixture, "exit Enter");
    TB_TEST_EXPECT(tb_ruby_repl_ended(fixture.repl));
    repl_close(&fixture);
    TB_TEST_EXPECT(tb_script_defines(script, "kept"));
    tb_script_destroy(script);
    tb_vfs_destroy(vfs);
}

/* ---------------------------------------------------------------------------
 * Interrupting an entry that runs.
 * ------------------------------------------------------------------------- */

typedef struct repl_interrupter
{
    tb_script *script;              /* Interrupted directly, when given. */
    tb_platform_atomic_u32 stopped; /* Set once the REPL has gone on. */
} repl_interrupter;

/* Asks every few milliseconds until told to stop, so that the request comes
 * while the entry runs however slowly the machine starts it. */
static void repl_interrupt_until_stopped(void *argument)
{
    repl_interrupter *from = (repl_interrupter *)argument;
    while (tb_platform_atomic_u32_load(&from->stopped) == 0)
    {
        tb_platform_sleep(10u * 1000u * 1000u);
        if (from->script != NULL)
        {
            tb_script_interrupt(from->script);
        }
        else
        {
            tb_shutdown_request(TB_SHUTDOWN_INTERRUPT);
        }
    }
}

/* An entry that never ends is interrupted, as a window's thread interrupts
 * it: Interrupt is printed with where it was, the locals it changed are
 * kept, and the REPL goes on to the next entry. */
TB_TEST(ruby_repl, an_entry_that_runs_is_interrupted_and_the_repl_goes_on)
{
    repl_fixture fixture = TB_ZERO;
    repl_open(&fixture);
    (void)repl_press(&fixture, "count = 0 Enter");
    repl_interrupter from = {0};
    from.script = tb_script_session_script(tb_ruby_repl_session(fixture.repl));
    tb_thread thread = {0};
    tb_thread_create(&thread, repl_interrupt_until_stopped, &from);
    TB_TEST_EXPECT(tb_ruby_repl_submit(fixture.repl, TB_TEXT("while true\n  count += 1\nend")));
    tb_platform_atomic_u32_store(&from.stopped, 1);
    tb_thread_join(&thread);
    TB_TEST_EXPECT(repl_says(repl_error(&fixture), "(repl):"));
    TB_TEST_EXPECT(repl_says(repl_error(&fixture), "interrupted (Interrupt)"));
    repl_clear(&fixture);
    (void)repl_press(&fixture, "count Space > Space 0 Enter");
    TB_TEST_EXPECT(repl_says(repl_output(&fixture), "=> true"));
    TB_TEST_EXPECT_STRING(repl_error(&fixture), ==, "");
    repl_close(&fixture);
}

/* At a terminal, Ctrl+C while an entry runs is the system's interrupt, as
 * the terminal is not raw then: the REPL hears it through the shutdown
 * interface (badger/shutdown.h), and interrupts the entry in place of the
 * process ending. */
TB_TEST(ruby_repl, ctrl_c_at_a_terminal_interrupts_the_running_entry)
{
    repl_fixture fixture = TB_ZERO;
    tb_ruby_repl_options options = {0};
    options.banner = "";
    repl_open_with(&fixture, &options);
    tb_terminal_virtual_options terminal_options = {TB_TERMINAL_OPTIONS_INIT, 80, 24};
    tb_terminal *terminal = NULL;
    tb_terminal_open_virtual(&terminal_options, &terminal);
    const char keys[] = "count = 0\rwhile true; count += 1; end\rcount > 0\r\x04";
    tb_terminal_feed(terminal, keys, sizeof(keys) - 1);
    /* The test holds the interface too, so that its requests are recorded
     * whenever they come, and the process is never ended by one. */
    TB_TEST_REQUIRE_UINT(tb_shutdown_acquire(), ==, TB_SHUTDOWN_OK);
    repl_interrupter from = {0};
    tb_thread thread = {0};
    tb_thread_create(&thread, repl_interrupt_until_stopped, &from);
    TB_TEST_EXPECT_INT(tb_ruby_repl_run(fixture.repl, terminal, NULL), ==, 0);
    tb_platform_atomic_u32_store(&from.stopped, 1);
    tb_thread_join(&thread);
    tb_shutdown_release();
    TB_TEST_EXPECT(repl_says(repl_error(&fixture), "interrupted (Interrupt)"));
    TB_TEST_EXPECT(repl_says(repl_output(&fixture), "=> true"));
    tb_terminal_close(terminal);
    repl_close(&fixture);
}
