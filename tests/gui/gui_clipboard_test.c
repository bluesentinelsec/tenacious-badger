/* The clipboard a GUI is given in place of its own: Cut, Copy and Paste in
 * its text widgets go through an application's two functions, and the GUI's
 * own clipboard is what it falls back on when they cannot be used. No
 * window and no system clipboard: the functions are the test's. */
#include "badger/test.h"
#include "gui_fixture.h"

#include "badger/memory.h"
#include "badger/str.h"

#include <string.h>

/* A clipboard of the test's own, which can be made to refuse. */
typedef struct test_clipboard
{
    char text[128];
    size_t length;
    bool has_text;
    bool refuses_reads;
    bool refuses_writes;
    size_t reads;
    size_t writes;
} test_clipboard;

static bool test_read(void *user, char **text, size_t *length)
{
    test_clipboard *const clipboard = (test_clipboard *)user;

    clipboard->reads++;
    if (clipboard->refuses_reads)
    {
        return false;
    }
    *text = NULL;
    *length = 0;
    if (clipboard->has_text)
    {
        /* The GUI takes the text over, and frees it. */
        char *const copy = (char *)tb_malloc(clipboard->length + 1u);
        memcpy(copy, clipboard->text, clipboard->length + 1u);
        *text = copy;
        *length = clipboard->length;
    }
    return true;
}

static bool test_write(void *user, tb_text text)
{
    test_clipboard *const clipboard = (test_clipboard *)user;

    clipboard->writes++;
    if (clipboard->refuses_writes || text.length >= sizeof(clipboard->text))
    {
        return false;
    }
    memcpy(clipboard->text, text.bytes, text.length);
    clipboard->text[text.length] = '\0';
    clipboard->length = text.length;
    clipboard->has_text = true;
    return true;
}

static void put(test_clipboard *clipboard, const char *text)
{
    clipboard->length = tb_str_length(text);
    memcpy(clipboard->text, text, clipboard->length + 1u);
    clipboard->has_text = true;
}

static tb_widget placed_entry(gui_fixture *fixture, const char *text)
{
    const tb_widget entry =
        tb_entry(tb_gui_root(fixture->gui), TB_TEMPORARY(tb_entry_desc, .text = text));

    TB_TEST_REQUIRE(tb_grid(entry, NULL));
    gui_update(fixture);
    return entry;
}

/* A GUI with no clipboard given has its own, and never fell back to it. */
TB_TEST(gui_clipboard, a_gui_alone_has_a_clipboard_of_its_own)
{
    gui_fixture fixture = {0};
    gui_fixture_open(&fixture, 1.0f);

    TB_TEST_EXPECT_UINT(tb_gui_clipboard(fixture.gui).length, ==, 0);
    tb_gui_set_clipboard(fixture.gui, TB_TEXT("its own"));
    TB_TEST_EXPECT(tb_text_equal(tb_gui_clipboard(fixture.gui), TB_TEXT("its own")));
    TB_TEST_EXPECT(!tb_gui_clipboard_fell_back(fixture.gui));
    /* Text borrowed from the clipboard may be set as the clipboard. */
    tb_gui_set_clipboard(fixture.gui, tb_gui_clipboard(fixture.gui));
    TB_TEST_EXPECT(tb_text_equal(tb_gui_clipboard(fixture.gui), TB_TEXT("its own")));
    tb_gui_set_clipboard(fixture.gui, TB_TEXT(""));
    TB_TEST_EXPECT_UINT(tb_gui_clipboard(fixture.gui).length, ==, 0);
    gui_fixture_close(&fixture);
}

/* Given a clipboard, an entry's Copy and Cut put their text on it, and its
 * Paste takes what another program put there. */
TB_TEST(gui_clipboard, text_widgets_copy_to_and_paste_from_the_clipboard_given)
{
    gui_fixture fixture = {0};
    test_clipboard clipboard = TB_ZERO;
    const tb_ui_clipboard_functions functions = {
        .read = test_read, .write = test_write, .user = &clipboard};

    gui_fixture_open(&fixture, 1.0f);
    const tb_widget entry = placed_entry(&fixture, "one two");
    tb_gui_set_clipboard_functions(fixture.gui, &functions);

    /* Tab's focus selects the whole text. */
    gui_key(&fixture, TB_KEY_TAB, 0);
    gui_key(&fixture, TB_KEY_C, TB_MODIFIER_CONTROL);
    TB_TEST_EXPECT_STRING(clipboard.text, ==, "one two");
    TB_TEST_EXPECT_UINT(clipboard.writes, ==, 1);
    TB_TEST_REQUIRE(tb_widget_select(entry, 3, 0));
    gui_key(&fixture, TB_KEY_X, TB_MODIFIER_CONTROL);
    TB_TEST_EXPECT_STRING(clipboard.text, ==, "one");
    TB_TEST_EXPECT(tb_text_equal(tb_widget_text(entry), TB_TEXT(" two")));

    /* What another program copied is what is pasted, not what the GUI
     * copied before it. */
    put(&clipboard, "theirs");
    gui_key(&fixture, TB_KEY_END, 0);
    gui_key(&fixture, TB_KEY_V, TB_MODIFIER_CONTROL);
    TB_TEST_EXPECT(tb_text_equal(tb_widget_text(entry), TB_TEXT(" twotheirs")));
    TB_TEST_EXPECT(!tb_gui_clipboard_fell_back(fixture.gui));

    /* A clipboard that holds no text pastes nothing. */
    clipboard.has_text = false;
    gui_key(&fixture, TB_KEY_V, TB_MODIFIER_CONTROL);
    TB_TEST_EXPECT(tb_text_equal(tb_widget_text(entry), TB_TEXT(" twotheirs")));
    TB_TEST_EXPECT_UINT(tb_gui_clipboard(fixture.gui).length, ==, 0);
    TB_TEST_EXPECT(!tb_gui_clipboard_fell_back(fixture.gui));
    gui_fixture_close(&fixture);
}

/* A clipboard that cannot be read leaves Paste with what the GUI copied
 * last; one that cannot be written leaves the copy in the GUI's own, which
 * Paste then reads until a copy gets through. */
TB_TEST(gui_clipboard, the_guis_own_clipboard_is_the_fallback)
{
    gui_fixture fixture = {0};
    test_clipboard clipboard = TB_ZERO;
    const tb_ui_clipboard_functions functions = {
        .read = test_read, .write = test_write, .user = &clipboard};

    gui_fixture_open(&fixture, 1.0f);
    tb_gui_set_clipboard_functions(fixture.gui, &functions);

    /* Copied while the clipboard takes it, pasted while it cannot be read. */
    tb_gui_set_clipboard(fixture.gui, TB_TEXT("first"));
    TB_TEST_EXPECT(!tb_gui_clipboard_fell_back(fixture.gui));
    clipboard.refuses_reads = true;
    TB_TEST_EXPECT(tb_text_equal(tb_gui_clipboard(fixture.gui), TB_TEXT("first")));
    TB_TEST_EXPECT(tb_gui_clipboard_fell_back(fixture.gui));
    clipboard.refuses_reads = false;
    TB_TEST_EXPECT(tb_text_equal(tb_gui_clipboard(fixture.gui), TB_TEXT("first")));
    TB_TEST_EXPECT(!tb_gui_clipboard_fell_back(fixture.gui));

    /* Copied while the clipboard refuses: the GUI's own has it, and Paste
     * reads that, though the clipboard still holds what was there before. */
    clipboard.refuses_writes = true;
    tb_gui_set_clipboard(fixture.gui, TB_TEXT("second"));
    TB_TEST_EXPECT(tb_gui_clipboard_fell_back(fixture.gui));
    TB_TEST_EXPECT_STRING(clipboard.text, ==, "first");
    const size_t reads = clipboard.reads;
    TB_TEST_EXPECT(tb_text_equal(tb_gui_clipboard(fixture.gui), TB_TEXT("second")));
    TB_TEST_EXPECT_UINT(clipboard.reads, ==, reads);

    /* The next copy that gets through ends the fallback. */
    clipboard.refuses_writes = false;
    tb_gui_set_clipboard(fixture.gui, TB_TEXT("third"));
    TB_TEST_EXPECT(!tb_gui_clipboard_fell_back(fixture.gui));
    put(&clipboard, "theirs");
    TB_TEST_EXPECT(tb_text_equal(tb_gui_clipboard(fixture.gui), TB_TEXT("theirs")));

    /* Taking the clipboard back leaves the GUI with its own, which holds
     * what was last read or copied. */
    tb_gui_set_clipboard_functions(fixture.gui, NULL);
    put(&clipboard, "unseen");
    TB_TEST_EXPECT(tb_text_equal(tb_gui_clipboard(fixture.gui), TB_TEXT("theirs")));
    TB_TEST_EXPECT(!tb_gui_clipboard_fell_back(fixture.gui));
    gui_fixture_close(&fixture);
}
