/* The Ruby REPL in a GUI, with no window: entries typed through the GUI's
 * keys and run on the view's thread, their output in the transcript, Tab
 * kept by the input to complete, Ctrl+C interrupting what runs while keys
 * typed meanwhile wait, `gets` reading a line typed into the input, the
 * transcript kept within its limit, and the view and its GUI destroyed in
 * either order. */
#include "../gui/gui_fixture.h"
#include "badger/test.h"

#include "badger/keymap.h"
#include "badger/platform.h"
#include "badger/ruby_repl.h"
#include "badger/ruby_repl_view.h"
#include "badger/utf8.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Long enough for any entry of these tests on a slow machine. */
#define VIEW_WAIT_SECONDS 20.0
#define VIEW_WAIT_NANOSECONDS UINT64_C(20000000000)
#define VIEW_STEP_NANOSECONDS UINT64_C(1000000)

typedef struct view_fixture
{
    gui_fixture gui;
    tb_ruby_repl_view *view;
} view_fixture;

static void view_open_with(view_fixture *fixture, tb_ruby_repl_view_options *options)
{
    *fixture = TB_LITERAL(view_fixture) TB_ZERO;
    gui_fixture_open(&fixture->gui, 1.0f);
    options->repl.banner = "";
    TB_TEST_REQUIRE_UINT(
        tb_ruby_repl_view_create(tb_gui_root(fixture->gui.gui), options, &fixture->view), ==,
        TB_SCRIPT_OK);
    const tb_widget widget = tb_ruby_repl_view_widget(fixture->view);
    TB_TEST_REQUIRE(tb_grid(widget, TB_TEMPORARY(tb_grid_options, .sticky = TB_STICKY_NSEW)));
    (void)tb_grid_row_configure(tb_gui_root(fixture->gui.gui), 0,
                                TB_TEMPORARY(tb_grid_track, .weight = 1.0f));
    (void)tb_grid_column_configure(tb_gui_root(fixture->gui.gui), 0,
                                   TB_TEMPORARY(tb_grid_track, .weight = 1.0f));
    gui_update(&fixture->gui);
    TB_TEST_REQUIRE(tb_widget_focus(tb_ruby_repl_view_input(fixture->view)));
    gui_update(&fixture->gui);
}

static void view_open(view_fixture *fixture)
{
    tb_ruby_repl_view_options options = TB_ZERO;
    view_open_with(fixture, &options);
}

static void view_close(view_fixture *fixture)
{
    tb_ruby_repl_view_destroy(fixture->view);
    gui_fixture_close(&fixture->gui);
}

static tb_text view_transcript(const view_fixture *fixture)
{
    tb_gui_value value = TB_ZERO;
    TB_TEST_REQUIRE(tb_widget_get(tb_ruby_repl_view_transcript(fixture->view), "text", &value));
    return value.text;
}

static bool view_says(const view_fixture *fixture, const char *part)
{
    const tb_text text = view_transcript(fixture);
    return tb_text_find(text, 0, text.length, tb_text_from_cstr(part)) != TB_TEXT_NOT_FOUND;
}

static tb_text view_entry(const view_fixture *fixture)
{
    return tb_edit_buffer_text(tb_ruby_repl_buffer(tb_ruby_repl_view_repl(fixture->view)));
}

/* Hands the view keys, as tb_ruby_repl_view_key() takes them: words apart,
 * each a keystroke (Tab, C-c, Enter) or text, "Space" for a space. */
static void view_press(view_fixture *fixture, const char *keys)
{
    tb_text_splitter words = tb_text_split(tb_text_from_cstr(keys), TB_TEXT(" "));
    tb_text word = {0};
    while (tb_text_split_next(&words, &word))
    {
        tb_keystroke key = TB_ZERO;
        size_t count = 0;
        if (word.length > 1 && tb_keystroke_parse(word, &key, 1, &count, NULL))
        {
            (void)tb_ruby_repl_view_key(fixture->view, &key);
            continue;
        }
        for (size_t offset = 0; offset < word.length;)
        {
            uint32_t scalar = 0;
            size_t next = 0;
            TB_TEST_REQUIRE(tb_utf8_decode(word.bytes, word.length, offset, &scalar, &next));
            key = TB_KEYSTROKE_CHAR(scalar, 0);
            (void)tb_ruby_repl_view_key(fixture->view, &key);
            offset = next;
        }
    }
}

static void view_wait(view_fixture *fixture)
{
    TB_TEST_REQUIRE(tb_ruby_repl_view_wait(fixture->view, VIEW_WAIT_SECONDS));
    gui_update(&fixture->gui);
}

/* An entry typed through the GUI, as a window's keys and text come, runs on
 * the view's thread: the transcript shows it after its prompt and its value
 * after =>, and the input is empty for the next. */
TB_TEST(ruby_repl_view, an_entry_typed_into_the_input_runs_and_its_value_is_in_the_transcript)
{
    view_fixture fixture = TB_ZERO;
    view_open(&fixture);
    gui_type(&fixture.gui, "x = 40 + 2");
    TB_TEST_EXPECT(tb_text_equal(view_entry(&fixture), TB_TEXT("x = 40 + 2")));
    gui_key(&fixture.gui, TB_KEY_ENTER, 0);
    view_wait(&fixture);
    TB_TEST_EXPECT(view_says(&fixture, ">> x = 40 + 2\n=> 42\n"));
    TB_TEST_EXPECT_UINT(view_entry(&fixture).length, ==, 0u);

    gui_type(&fixture.gui, "puts(x)");
    gui_key(&fixture.gui, TB_KEY_ENTER, 0);
    view_wait(&fixture);
    TB_TEST_EXPECT(view_says(&fixture, ">> puts(x)\n42\n=> nil\n"));
    TB_TEST_EXPECT(!tb_ruby_repl_view_running(fixture.view));
    view_close(&fixture);
}

/* Tab completes in the input, which keeps it from the GUI's focus; Control
 * with a letter is the REPL's key, not text: Ctrl+A goes to the start. */
TB_TEST(ruby_repl_view, tab_completes_and_control_keys_edit_the_entry)
{
    view_fixture fixture = TB_ZERO;
    view_open(&fixture);
    gui_type(&fixture.gui, "[3].fir");
    gui_key(&fixture.gui, TB_KEY_TAB, 0);
    TB_TEST_EXPECT(tb_text_equal(view_entry(&fixture), TB_TEXT("[3].first")));
    TB_TEST_EXPECT((tb_widget_state(tb_ruby_repl_view_input(fixture.view)) & TB_WIDGET_FOCUSED) !=
                   0);
    gui_key(&fixture.gui, TB_KEY_A, TB_MODIFIER_CONTROL);
    gui_key(&fixture.gui, TB_KEY_P, 0);
    gui_type(&fixture.gui, "p");
    gui_key(&fixture.gui, TB_KEY_SPACE, 0);
    gui_type(&fixture.gui, " ");
    TB_TEST_EXPECT(tb_text_equal(view_entry(&fixture), TB_TEXT("p [3].first")));
    view_close(&fixture);
}

/* Escape is the view's while it has a search to end, and the GUI's
 * otherwise, which a host takes to pause. */
TB_TEST(ruby_repl_view, escape_ends_a_search_and_is_otherwise_not_the_views)
{
    view_fixture fixture = TB_ZERO;
    view_open(&fixture);
    TB_TEST_EXPECT(!tb_ruby_repl_view_wants_escape(fixture.view));
    view_press(&fixture, "C-r");
    TB_TEST_EXPECT(tb_ruby_repl_view_wants_escape(fixture.view));
    gui_key(&fixture.gui, TB_KEY_ESCAPE, 0);
    TB_TEST_EXPECT(!tb_ruby_repl_view_wants_escape(fixture.view));
    view_close(&fixture);
}

/* An entry that never ends is interrupted by Ctrl+C, the window going on
 * meanwhile; keys typed while it ran are typed once it has ended. */
TB_TEST(ruby_repl_view, ctrl_c_interrupts_a_running_entry_and_keys_typed_meanwhile_wait)
{
    view_fixture fixture = TB_ZERO;
    view_open(&fixture);
    view_press(&fixture, "while Space true; Space end Enter");
    TB_TEST_EXPECT(tb_ruby_repl_view_running(fixture.view));
    gui_update(&fixture.gui);
    view_press(&fixture, "7 Space * Space 6");
    TB_TEST_EXPECT_UINT(view_entry(&fixture).length, ==, 0u);
    view_press(&fixture, "C-c");
    view_wait(&fixture);
    TB_TEST_EXPECT(!tb_ruby_repl_view_running(fixture.view));
    TB_TEST_EXPECT(view_says(&fixture, "interrupted (Interrupt)"));
    /* The keys kept are typed by the update after the entry ended. */
    gui_update(&fixture.gui);
    TB_TEST_EXPECT(tb_text_equal(view_entry(&fixture), TB_TEXT("7 * 6")));
    view_press(&fixture, "Enter");
    view_wait(&fixture);
    TB_TEST_EXPECT(view_says(&fixture, "=> 42\n"));
    view_close(&fixture);
}

/* `gets` waits for a line typed into the input, as a terminal's program
 * does: the line is the input's, written into the transcript, and Ctrl+D
 * on an empty one is the end of the input. */
TB_TEST(ruby_repl_view, gets_reads_a_line_typed_into_the_input)
{
    view_fixture fixture = TB_ZERO;
    view_open(&fixture);
    view_press(&fixture, "name Space = Space gets Enter");
    view_wait(&fixture);
    TB_TEST_REQUIRE(tb_ruby_repl_view_reading(fixture.view));
    gui_type(&fixture.gui, "Ada");
    gui_key(&fixture.gui, TB_KEY_ENTER, 0);
    view_wait(&fixture);
    TB_TEST_EXPECT(!tb_ruby_repl_view_running(fixture.view));
    TB_TEST_EXPECT(view_says(&fixture, "Ada\n=> \"Ada\\n\"\n"));

    view_press(&fixture, "gets Enter");
    view_wait(&fixture);
    TB_TEST_REQUIRE(tb_ruby_repl_view_reading(fixture.view));
    view_press(&fixture, "C-d");
    view_wait(&fixture);
    TB_TEST_EXPECT(view_says(&fixture, ">> gets\n=> nil\n"));
    view_close(&fixture);
}

/* Ctrl+C while an entry reads a line ends the read and interrupts it. */
TB_TEST(ruby_repl_view, ctrl_c_while_a_line_is_read_interrupts_the_entry)
{
    view_fixture fixture = TB_ZERO;
    view_open(&fixture);
    view_press(&fixture, "loop Space { Space gets Space } Enter");
    view_wait(&fixture);
    TB_TEST_REQUIRE(tb_ruby_repl_view_reading(fixture.view));
    view_press(&fixture, "C-c");
    view_wait(&fixture);
    TB_TEST_EXPECT(!tb_ruby_repl_view_running(fixture.view));
    TB_TEST_EXPECT(view_says(&fixture, "(Interrupt)"));
    view_close(&fixture);
}

/* `exit` ends the REPL with its status; the input then takes no keys. */
TB_TEST(ruby_repl_view, exit_ends_the_repl_with_its_status)
{
    view_fixture fixture = TB_ZERO;
    view_open(&fixture);
    view_press(&fixture, "exit(3) Enter");
    view_wait(&fixture);
    int status = 0;
    TB_TEST_REQUIRE(tb_ruby_repl_view_ended(fixture.view, &status));
    TB_TEST_EXPECT_INT(status, ==, 3);
    tb_keystroke key = TB_KEYSTROKE_CHAR('x', 0);
    TB_TEST_EXPECT_UINT(tb_ruby_repl_view_key(fixture.view, &key), ==, TB_EDIT_SIGNAL_END);
    view_close(&fixture);
}

/* Ctrl+L empties the transcript; what is printed after it is all it holds. */
TB_TEST(ruby_repl_view, ctrl_l_clears_the_transcript)
{
    view_fixture fixture = TB_ZERO;
    view_open(&fixture);
    view_press(&fixture, "1 Enter");
    view_wait(&fixture);
    TB_TEST_EXPECT(view_transcript(&fixture).length > 0);
    view_press(&fixture, "C-l");
    TB_TEST_EXPECT_UINT(view_transcript(&fixture).length, ==, 0u);
    view_press(&fixture, "2 Enter");
    view_wait(&fixture);
    TB_TEST_EXPECT(tb_text_equal(view_transcript(&fixture), TB_TEXT(">> 2\n=> 2\n")));
    view_close(&fixture);
}

/* A transcript past its limit drops its oldest lines, whole. */
TB_TEST(ruby_repl_view, the_transcript_keeps_within_its_limit)
{
    view_fixture fixture = TB_ZERO;
    tb_ruby_repl_view_options options = TB_ZERO;
    options.transcript_limit = 4096;
    view_open_with(&fixture, &options);
    view_press(&fixture, "500.times Space do Space |i| Space puts(\"line Space #{i}\") Space end "
                         "Enter");
    view_wait(&fixture);
    const tb_text text = view_transcript(&fixture);
    TB_TEST_EXPECT(text.length <= 4096u);
    TB_TEST_EXPECT(tb_text_starts_with(text, TB_TEXT("line ")));
    TB_TEST_EXPECT(view_says(&fixture, "line 499\n=> 500\n"));
    view_close(&fixture);
}

/* A paste goes into the entry whole, newlines and all. */
TB_TEST(ruby_repl_view, a_paste_goes_into_the_entry)
{
    view_fixture fixture = TB_ZERO;
    view_open(&fixture);
    tb_gui_set_clipboard(fixture.gui.gui, TB_TEXT("def double(n)\n  n * 2\nend"));
    gui_key(&fixture.gui, TB_KEY_V, TB_MODIFIER_CONTROL);
    TB_TEST_EXPECT(tb_text_equal(view_entry(&fixture), TB_TEXT("def double(n)\n  n * 2\nend")));
    view_press(&fixture, "Enter double(21) Enter");
    view_wait(&fixture);
    view_wait(&fixture);
    TB_TEST_EXPECT(view_says(&fixture, "=> 42\n"));
    view_close(&fixture);
}

/* Keys and pastes that come after an entry ended, while keys typed as it ran
 * are still kept, go behind those kept: what was typed is taken in order,
 * whenever the entry ends. */
TB_TEST(ruby_repl_view, what_is_typed_as_an_entry_ends_stays_in_order)
{
    view_fixture fixture = TB_ZERO;
    view_open(&fixture);
    view_press(&fixture, "while Space true; Space end Enter");
    view_press(&fixture, "7 Space");
    view_press(&fixture, "C-c");
    /* The entry ends with no update of the GUI, which would type what is kept. */
    const uint64_t start = tb_platform_clock_nanoseconds();
    while (tb_ruby_repl_view_running(fixture.view))
    {
        TB_TEST_REQUIRE(tb_platform_clock_nanoseconds() - start < VIEW_WAIT_NANOSECONDS);
        tb_platform_sleep(VIEW_STEP_NANOSECONDS);
    }
    view_press(&fixture, "* Space");
    tb_ruby_repl_view_paste(fixture.view, TB_TEXT("3 "));
    view_press(&fixture, "* Space 2");
    gui_update(&fixture.gui);
    TB_TEST_EXPECT(tb_text_equal(view_entry(&fixture), TB_TEXT("7 * 3 * 2")));
    /* With nothing kept, a key is typed at once again. */
    view_press(&fixture, "0");
    TB_TEST_EXPECT(tb_text_equal(view_entry(&fixture), TB_TEXT("7 * 3 * 20")));
    view_close(&fixture);
}

/* A GUI destroyed before its view stops the view's thread, even one that
 * runs; the view is then only freed. */
TB_TEST(ruby_repl_view, a_gui_destroyed_first_stops_the_views_thread)
{
    view_fixture fixture = TB_ZERO;
    view_open(&fixture);
    view_press(&fixture, "while Space true; Space end Enter");
    TB_TEST_EXPECT(tb_ruby_repl_view_running(fixture.view));
    gui_fixture_close(&fixture.gui);
    tb_ruby_repl_view_destroy(fixture.view);
}
