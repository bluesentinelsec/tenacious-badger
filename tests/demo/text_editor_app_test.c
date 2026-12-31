/* The text editor demo, whole, with no window: built in a GUI of the
 * tests' and driven by the keys and the mouse it is fed. A file is opened
 * through the file dialog, typed in, taken back, searched and replaced in,
 * saved, and closed with and without its changes; and a preference is
 * changed, seen applied, and found again by the next run. */
#include "../gui/gui_fixture.h"
#include "badger/test.h"
#include "text_editor_app.h"

#include "badger/file.h"
#include "badger/fs.h"
#include "badger/path.h"
#include "badger/settings.h"
#include "badger/str.h"

#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define PATH_CAPACITY ((size_t)1024)
#define MOST_UPDATES 20000

typedef struct editor_case
{
    gui_fixture fixture;
    text_editor *editor;
    char root[PATH_CAPACITY];     /* a directory of the test's own */
    char settings[PATH_CAPACITY]; /* where preferences are kept */
} editor_case;

static tb_path_view view_of(const char *path)
{
    return TB_LITERAL(tb_path_view){path, tb_str_length(path)};
}

static void join(const char *directory, const char *name, char *path)
{
    size_t required = 0;

    TB_TEST_REQUIRE_UINT(tb_path_join(tb_fs_native_style(), view_of(directory), view_of(name), path,
                                      PATH_CAPACITY, &required),
                         ==, TB_PATH_OK);
}

static void write_in(const char *directory, const char *name, const char *text)
{
    char path[PATH_CAPACITY] = {0};

    join(directory, name, path);
    TB_TEST_REQUIRE_UINT(tb_fs_write_file_cached(view_of(path), text, tb_str_length(text)), ==,
                         TB_FS_OK);
}

/* A file's text, in a buffer of the caller's. */
static void read_in(const char *directory, const char *name, char *text, size_t capacity)
{
    char path[PATH_CAPACITY] = {0};
    tb_fs_buffer bytes = {0};

    join(directory, name, path);
    text[0] = '\0';
    TB_TEST_REQUIRE_UINT(tb_fs_read_file(view_of(path), NULL, capacity - 1, &bytes), ==, TB_FS_OK);
    memcpy(text, bytes.data, bytes.length);
    text[bytes.length] = '\0';
    tb_fs_buffer_free(&bytes);
}

static void remove_in(const char *directory, const char *name)
{
    char path[PATH_CAPACITY] = {0};

    join(directory, name, path);
    (void)tb_fs_remove(view_of(path));
}

/* An editor in a GUI of 800 by 600, over a directory with two files. */
static void open_case(editor_case *made)
{
    TB_TEST_REQUIRE_UINT(
        tb_fs_temp_directory(TB_LITERAL(tb_path_view){0}, made->root, PATH_CAPACITY), ==, TB_FS_OK);
    join(made->root, "preferences.cfg", made->settings);
    write_in(made->root, "hello.c", "int main(void)\r\n{\r\n    return 0; /* done */\r\n}\r\n");
    write_in(made->root, "notes.txt", "alpha beta\nbeta gamma\nBeta delta\n");
    gui_fixture_open(&made->fixture, 1.0f);
    made->editor = text_editor_create(
        made->fixture.gui, TB_TEMPORARY(text_editor_options, .settings_path = made->settings,
                                        .directory = made->root));
    gui_update(&made->fixture);
    gui_update(&made->fixture);
}

static void close_case(editor_case *made)
{
    text_editor_destroy(made->editor);
    gui_fixture_close(&made->fixture);
    remove_in(made->root, "hello.c");
    remove_in(made->root, "notes.txt");
    remove_in(made->root, "saved.txt");
    remove_in(made->root, "preferences.cfg");
    (void)tb_fs_remove(view_of(made->root));
}

static tb_widget modal_of(const editor_case *made)
{
    tb_gui_stats stats = {0};

    tb_gui_stats_of(made->fixture.gui, &stats);
    return stats.modal;
}

static tb_widget focus_of(const editor_case *made)
{
    tb_gui_stats stats = {0};

    tb_gui_stats_of(made->fixture.gui, &stats);
    return stats.focus;
}

/* The current document's text box, and its text. */
static tb_widget box_of(const editor_case *made)
{
    return text_editor_text_box(made->editor, text_editor_current(made->editor));
}

static tb_text text_of(const editor_case *made)
{
    return tb_widget_text(box_of(made));
}

static tb_text label_of(const editor_case *made, const char *name)
{
    return tb_widget_text(text_editor_widget(made->editor, name));
}

/* The first widget of a kind in a tree, in its order, after `skip` others. */
static tb_widget find_kind(tb_widget from, const tb_widget_class *kind, size_t *skip)
{
    if (tb_widget_class_of(from) == kind)
    {
        if (*skip == 0)
        {
            return from;
        }
        (*skip)--;
    }
    for (tb_widget child = tb_widget_first_child(from); tb_widget_alive(child);
         child = tb_widget_next_sibling(child))
    {
        const tb_widget found = find_kind(child, kind, skip);
        if (tb_widget_alive(found))
        {
            return found;
        }
    }
    return TB_WIDGET_NONE;
}

static tb_widget nth_of_kind(tb_widget from, const tb_widget_class *kind, size_t nth)
{
    size_t skip = nth;

    return find_kind(from, kind, &skip);
}

/* The button of a text in a tree. */
static tb_widget button_of(tb_widget from, const char *text)
{
    for (size_t nth = 0;; nth++)
    {
        const tb_widget button = nth_of_kind(from, tb_button_class(), nth);
        if (!tb_widget_alive(button) ||
            tb_text_equal(tb_widget_text(button), tb_text_from_cstr(text)))
        {
            return button;
        }
    }
}

/* Open a file of the case's directory through File > Open's dialog. */
static void open_through_dialog(editor_case *made, const char *name)
{
    gui_key(&made->fixture, TB_KEY_O, TB_MODIFIER_CONTROL);
    const tb_widget dialog = modal_of(made);
    TB_TEST_REQUIRE(tb_widget_class_of(dialog) == tb_file_dialog_class());
    const tb_widget browser = tb_file_dialog_browser(dialog);
    /* The filter in force is the first, C sources: every file is asked for. */
    TB_TEST_REQUIRE(tb_file_browser_set_patterns(browser, "*"));
    for (int32_t update = 0; update < MOST_UPDATES && tb_file_browser_loading(browser); update++)
    {
        gui_update(&made->fixture);
    }
    TB_TEST_REQUIRE(tb_file_browser_select_name(browser, name));
    TB_TEST_REQUIRE(tb_widget_focus(tb_file_browser_list(browser)));
    gui_key(&made->fixture, TB_KEY_ENTER, 0);
    gui_update(&made->fixture);
    TB_TEST_REQUIRE(!tb_widget_alive(dialog));
}

/* The editor begins with one empty document, which typing goes into; the
 * status bar says where the caret is, and the tab that it holds changes. */
TB_TEST(text_editor_app, typing_goes_into_the_document_and_the_bars_follow)
{
    editor_case made = TB_ZERO;
    tb_dock_panel_info panel = {0};

    open_case(&made);
    TB_TEST_REQUIRE_UINT(text_editor_document_count(made.editor), ==, 1);
    const size_t slot = text_editor_current(made.editor);
    TB_TEST_REQUIRE_UINT(slot, !=, SIZE_MAX);
    TB_TEST_EXPECT(tb_widget_equal(focus_of(&made), box_of(&made)));
    TB_TEST_EXPECT(!text_editor_modified(made.editor, slot));
    TB_TEST_EXPECT_STRING(text_editor_path(made.editor, slot), ==, "");
    TB_TEST_EXPECT(tb_text_equal(label_of(&made, "position"), TB_TEXT("Ln 1, Col 1")));
    TB_TEST_EXPECT(tb_text_equal(label_of(&made, "state"), TB_TEXT("Saved")));
    TB_TEST_EXPECT(tb_text_equal(label_of(&made, "language"), TB_TEXT("Plain text")));
    TB_TEST_REQUIRE(
        tb_dock_panel_find(text_editor_widget(made.editor, "dock"), "document-1", &panel));
    TB_TEST_EXPECT_STRING(panel.title, ==, "untitled 1");

    gui_type(&made.fixture, "first");
    gui_key(&made.fixture, TB_KEY_ENTER, 0);
    /* Tab types spaces to the next stop: four, by default. */
    gui_key(&made.fixture, TB_KEY_TAB, 0);
    gui_type(&made.fixture, "second");
    gui_update(&made.fixture);
    TB_TEST_EXPECT(tb_text_equal(text_of(&made), TB_TEXT("first\n    second")));
    TB_TEST_EXPECT(text_editor_modified(made.editor, slot));
    TB_TEST_EXPECT(tb_text_equal(label_of(&made, "position"), TB_TEXT("Ln 2, Col 11")));
    TB_TEST_EXPECT(tb_text_equal(label_of(&made, "state"), TB_TEXT("Modified")));
    TB_TEST_REQUIRE(
        tb_dock_panel_find(text_editor_widget(made.editor, "dock"), "document-1", &panel));
    TB_TEST_EXPECT_STRING(panel.title, ==, "* untitled 1");
    /* Enter keeps the line's indent. */
    gui_key(&made.fixture, TB_KEY_ENTER, 0);
    gui_type(&made.fixture, "x");
    TB_TEST_EXPECT(tb_text_equal(text_of(&made), TB_TEXT("first\n    second\n    x")));

    /* Control+Z takes the typing back, a word at a time, and Control+Y
     * makes it again. */
    gui_key(&made.fixture, TB_KEY_Z, TB_MODIFIER_CONTROL);
    TB_TEST_EXPECT(tb_text_equal(text_of(&made), TB_TEXT("first\n    second\n    ")));
    gui_key(&made.fixture, TB_KEY_Y, TB_MODIFIER_CONTROL);
    TB_TEST_EXPECT(tb_text_equal(text_of(&made), TB_TEXT("first\n    second\n    x")));

    /* Control+N opens another, which is the one typed in from then on. */
    gui_key(&made.fixture, TB_KEY_N, TB_MODIFIER_CONTROL);
    gui_update(&made.fixture);
    TB_TEST_EXPECT_UINT(text_editor_document_count(made.editor), ==, 2);
    TB_TEST_EXPECT_UINT(text_editor_current(made.editor), !=, slot);
    gui_type(&made.fixture, "other");
    TB_TEST_EXPECT(tb_text_equal(text_of(&made), TB_TEXT("other")));
    TB_TEST_EXPECT(tb_text_equal(tb_widget_text(text_editor_text_box(made.editor, slot)),
                                 TB_TEXT("first\n    second\n    x")));
    /* A click on the first one's tab goes back to it. */
    gui_update(&made.fixture);
    TB_TEST_REQUIRE(
        tb_dock_panel_find(text_editor_widget(made.editor, "dock"), "document-1", &panel));
    gui_click(&made.fixture, gui_middle(panel.tab_rect));
    gui_update(&made.fixture);
    TB_TEST_EXPECT_UINT(text_editor_current(made.editor), ==, slot);

    /* Smaller, it is all still inside the frame. */
    gui_resize(&made.fixture, 520, 360, 1.0f);
    gui_update(&made.fixture);
    const tb_canvas_rect box = tb_widget_rect(box_of(&made));
    TB_TEST_EXPECT_FLOAT(box.width, >, 100.0f);
    TB_TEST_EXPECT_FLOAT(box.x + box.width, <=, 520.0f);
    TB_TEST_EXPECT_FLOAT(box.y + box.height, <=, 360.0f);
    close_case(&made);
}

/* A file is opened through File > Open's dialog: its text is in a tab, in
 * its language's colors, and saving writes it back as it came. */
TB_TEST(text_editor_app, a_file_is_opened_edited_and_saved)
{
    editor_case made = TB_ZERO;
    char path[PATH_CAPACITY] = {0};
    char written[256] = {0};
    tb_vec4 keyword = {0};
    size_t count = 0;
    bool colored = false;

    open_case(&made);
    open_through_dialog(&made, "hello.c");
    /* The empty document gave its place to the file. */
    TB_TEST_REQUIRE_UINT(text_editor_document_count(made.editor), ==, 1);
    const size_t slot = text_editor_current(made.editor);
    join(made.root, "hello.c", path);
    TB_TEST_EXPECT_STRING(text_editor_path(made.editor, slot), ==, path);
    TB_TEST_EXPECT(
        tb_text_equal(text_of(&made), TB_TEXT("int main(void)\n{\n    return 0; /* done */\n}\n")));
    TB_TEST_EXPECT(!text_editor_modified(made.editor, slot));
    gui_update(&made.fixture);
    TB_TEST_EXPECT(tb_text_equal(label_of(&made, "language"), TB_TEXT("C")));

    /* "return" is drawn in the color keywords are given. */
    TB_TEST_REQUIRE(tb_color_parse("#4d8fe0", &keyword));
    const tb_ui_command *const commands = tb_gui_commands(made.fixture.gui, &count);
    for (size_t index = 0; index < count; index++)
    {
        if (commands[index].type == TB_UI_COMMAND_TEXT &&
            tb_text_equal(commands[index].text, TB_TEXT("return")))
        {
            colored = fabsf(commands[index].color.x - keyword.x) < 0.01f &&
                      fabsf(commands[index].color.z - keyword.z) < 0.01f;
        }
    }
    TB_TEST_EXPECT(colored);

    /* Typed in at its start, then saved with Control+S: the file has the
     * text, with the line endings it came with. */
    TB_TEST_REQUIRE(tb_widget_select(box_of(&made), 0, 0));
    gui_type(&made.fixture, "static ");
    TB_TEST_EXPECT(text_editor_modified(made.editor, slot));
    gui_key(&made.fixture, TB_KEY_S, TB_MODIFIER_CONTROL);
    TB_TEST_EXPECT(!text_editor_modified(made.editor, slot));
    read_in(made.root, "hello.c", written, sizeof(written));
    TB_TEST_EXPECT_STRING(written, ==,
                          "static int main(void)\r\n{\r\n    return 0; /* done */\r\n}\r\n");
    gui_update(&made.fixture);
    TB_TEST_EXPECT(tb_text_equal(label_of(&made, "status"), TB_TEXT("Saved.")));

    /* Opened again, it is the tab it is in already. */
    TB_TEST_EXPECT(text_editor_open_file(made.editor, path));
    TB_TEST_EXPECT_UINT(text_editor_document_count(made.editor), ==, 1);
    /* A file that is not there is said so, in a dialog. */
    join(made.root, "missing.c", path);
    TB_TEST_EXPECT(!text_editor_open_file(made.editor, path));
    TB_TEST_EXPECT(tb_widget_class_of(modal_of(&made)) == tb_message_box_class());
    gui_update(&made.fixture);
    gui_key(&made.fixture, TB_KEY_ENTER, 0);
    TB_TEST_EXPECT(!tb_widget_alive(modal_of(&made)));

    /* A new document saved has no file: Save asks for one, and gives the
     * name typed the extension new files end in. */
    gui_key(&made.fixture, TB_KEY_N, TB_MODIFIER_CONTROL);
    gui_type(&made.fixture, "kept");
    gui_key(&made.fixture, TB_KEY_S, TB_MODIFIER_CONTROL);
    const tb_widget dialog = modal_of(&made);
    TB_TEST_REQUIRE(tb_widget_class_of(dialog) == tb_file_dialog_class());
    gui_update(&made.fixture);
    gui_type(&made.fixture, "saved");
    gui_key(&made.fixture, TB_KEY_ENTER, 0);
    gui_update(&made.fixture);
    TB_TEST_EXPECT(!tb_widget_alive(dialog));
    read_in(made.root, "saved.txt", written, sizeof(written));
    TB_TEST_EXPECT_STRING(written, ==, "kept");
    join(made.root, "saved.txt", path);
    TB_TEST_EXPECT_STRING(text_editor_path(made.editor, text_editor_current(made.editor)), ==,
                          path);
    TB_TEST_EXPECT(!text_editor_modified(made.editor, text_editor_current(made.editor)));
    close_case(&made);
}

/* Find chooses each match in turn, around the text's ends, by the case or
 * not; Replace changes the one chosen, and Replace All every one, as a
 * single edit to take back. */
TB_TEST(text_editor_app, text_is_found_and_replaced)
{
    editor_case made = TB_ZERO;
    size_t caret = 0;
    size_t anchor = 0;

    open_case(&made);
    open_through_dialog(&made, "notes.txt");
    const tb_widget box = box_of(&made);
    TB_TEST_REQUIRE(tb_widget_select(box, 0, 0));
    TB_TEST_EXPECT(!tb_widget_visible(text_editor_widget(made.editor, "find_bar")));

    /* Control+F shows the bar, with its field to type in. */
    gui_key(&made.fixture, TB_KEY_F, TB_MODIFIER_CONTROL);
    gui_update(&made.fixture);
    TB_TEST_EXPECT(tb_widget_visible(text_editor_widget(made.editor, "find_bar")));
    TB_TEST_EXPECT(tb_widget_equal(focus_of(&made), text_editor_widget(made.editor, "find")));
    TB_TEST_EXPECT(text_editor_wants_escape(made.editor));
    gui_type(&made.fixture, "beta");
    gui_update(&made.fixture);
    /* Three, letters in either case; the first is chosen as it is typed. */
    TB_TEST_EXPECT(tb_text_equal(label_of(&made, "matches"), TB_TEXT("3 matches")));
    TB_TEST_REQUIRE(tb_widget_selection(box, &caret, &anchor));
    TB_TEST_EXPECT_UINT(anchor, ==, 6);
    TB_TEST_EXPECT_UINT(caret, ==, 10);
    /* Enter goes on to the next, and around; Shift with it goes back. */
    gui_key(&made.fixture, TB_KEY_ENTER, 0);
    TB_TEST_REQUIRE(tb_widget_selection(box, &caret, &anchor));
    TB_TEST_EXPECT_UINT(anchor, ==, 11);
    gui_key(&made.fixture, TB_KEY_ENTER, 0);
    TB_TEST_REQUIRE(tb_widget_selection(box, &caret, &anchor));
    TB_TEST_EXPECT_UINT(anchor, ==, 22);
    gui_key(&made.fixture, TB_KEY_ENTER, 0);
    TB_TEST_REQUIRE(tb_widget_selection(box, &caret, &anchor));
    TB_TEST_EXPECT_UINT(anchor, ==, 6);
    gui_key(&made.fixture, TB_KEY_ENTER, TB_MODIFIER_SHIFT);
    TB_TEST_REQUIRE(tb_widget_selection(box, &caret, &anchor));
    TB_TEST_EXPECT_UINT(anchor, ==, 22);
    /* F3 finds the next from the menu bar, wherever the focus is. */
    gui_key(&made.fixture, TB_KEY_F3, 0);
    TB_TEST_REQUIRE(tb_widget_selection(box, &caret, &anchor));
    TB_TEST_EXPECT_UINT(anchor, ==, 6);

    /* Replace changes the match chosen, and chooses the next. */
    TB_TEST_REQUIRE(tb_widget_set_text(text_editor_widget(made.editor, "replace"), "B"));
    TB_TEST_REQUIRE(
        tb_widget_invoke(button_of(text_editor_widget(made.editor, "find_bar"), "Replace")));
    TB_TEST_EXPECT(tb_text_equal(text_of(&made), TB_TEXT("alpha B\nbeta gamma\nBeta delta\n")));
    TB_TEST_REQUIRE(tb_widget_selection(box, &caret, &anchor));
    TB_TEST_EXPECT_UINT(anchor, ==, 8);
    TB_TEST_EXPECT(tb_text_equal(label_of(&made, "matches"), TB_TEXT("2 matches")));
    /* Replace All changes the rest, and one Undo puts them all back. */
    TB_TEST_REQUIRE(
        tb_widget_invoke(button_of(text_editor_widget(made.editor, "find_bar"), "Replace All")));
    TB_TEST_EXPECT(tb_text_equal(text_of(&made), TB_TEXT("alpha B\nB gamma\nB delta\n")));
    TB_TEST_EXPECT(tb_text_equal(label_of(&made, "status"), TB_TEXT("Replaced 2 matches.")));
    /* Edit > Undo is offered once there is something to take back. */
    gui_update(&made.fixture);
    TB_TEST_REQUIRE(tb_menu_invoke(text_editor_widget(made.editor, "edit_menu"), 0));
    TB_TEST_EXPECT(tb_text_equal(text_of(&made), TB_TEXT("alpha B\nbeta gamma\nBeta delta\n")));
    TB_TEST_REQUIRE(tb_menu_invoke(text_editor_widget(made.editor, "edit_menu"), 0));
    TB_TEST_EXPECT(tb_text_equal(text_of(&made), TB_TEXT("alpha beta\nbeta gamma\nBeta delta\n")));

    /* By the case, "Beta" is one match. */
    TB_TEST_REQUIRE(tb_widget_focus(text_editor_widget(made.editor, "find")));
    gui_key(&made.fixture, TB_KEY_A, TB_MODIFIER_CONTROL);
    gui_type(&made.fixture, "Beta");
    TB_TEST_REQUIRE(tb_widget_invoke(
        nth_of_kind(text_editor_widget(made.editor, "find_bar"), tb_checkbutton_class(), 0)));
    gui_update(&made.fixture);
    TB_TEST_EXPECT(tb_text_equal(label_of(&made, "matches"), TB_TEXT("1 match")));
    /* What is not there is said so. */
    gui_key(&made.fixture, TB_KEY_A, TB_MODIFIER_CONTROL);
    gui_type(&made.fixture, "zeta");
    gui_key(&made.fixture, TB_KEY_ENTER, 0);
    TB_TEST_EXPECT(tb_text_equal(label_of(&made, "status"), TB_TEXT("Not found.")));
    TB_TEST_EXPECT(tb_text_equal(label_of(&made, "matches"), TB_TEXT("0 matches")));

    /* Escape puts the bar away, and the document has the keys again. */
    gui_key(&made.fixture, TB_KEY_ESCAPE, 0);
    gui_update(&made.fixture);
    TB_TEST_EXPECT(!tb_widget_visible(text_editor_widget(made.editor, "find_bar")));
    TB_TEST_EXPECT(tb_widget_equal(focus_of(&made), box));
    TB_TEST_EXPECT(!text_editor_wants_escape(made.editor));
    close_case(&made);
}

/* Closing a document that holds changes asks first: Cancel keeps it, No
 * closes it without them, and Yes saves it and then closes it. The mark on
 * its tab asks the same. */
TB_TEST(text_editor_app, closing_unsaved_text_asks_first)
{
    editor_case made = TB_ZERO;
    tb_dock_panel_info panel = {0};
    char written[256] = {0};

    open_case(&made);
    open_through_dialog(&made, "notes.txt");
    gui_type(&made.fixture, "changed ");
    TB_TEST_REQUIRE_UINT(text_editor_document_count(made.editor), ==, 1);

    /* Control+W asks; Escape is Cancel, and the document stays. */
    gui_key(&made.fixture, TB_KEY_W, TB_MODIFIER_CONTROL);
    TB_TEST_REQUIRE(tb_widget_class_of(modal_of(&made)) == tb_message_box_class());
    gui_update(&made.fixture);
    gui_key(&made.fixture, TB_KEY_ESCAPE, 0);
    TB_TEST_EXPECT(!tb_widget_alive(modal_of(&made)));
    TB_TEST_EXPECT(tb_text_equal(tb_widget_text(box_of(&made)),
                                 TB_TEXT("changed alpha beta\nbeta gamma\nBeta delta\n")));

    /* The mark on its tab asks too; Yes saves it and closes it, and an
     * editor that has closed its last document has a new one. */
    gui_update(&made.fixture);
    TB_TEST_REQUIRE(
        tb_dock_panel_find(text_editor_widget(made.editor, "dock"), "document-2", &panel));
    TB_TEST_REQUIRE(panel.close_rect.width > 0.0f);
    gui_click(&made.fixture, gui_middle(panel.close_rect));
    gui_update(&made.fixture);
    TB_TEST_REQUIRE(tb_widget_class_of(modal_of(&made)) == tb_message_box_class());
    gui_key(&made.fixture, TB_KEY_ENTER, 0);
    gui_update(&made.fixture);
    TB_TEST_EXPECT(!tb_widget_alive(modal_of(&made)));
    read_in(made.root, "notes.txt", written, sizeof(written));
    TB_TEST_EXPECT_STRING(written, ==, "changed alpha beta\nbeta gamma\nBeta delta\n");
    TB_TEST_REQUIRE_UINT(text_editor_document_count(made.editor), ==, 1);
    TB_TEST_EXPECT_STRING(text_editor_path(made.editor, text_editor_current(made.editor)), ==, "");
    TB_TEST_EXPECT_UINT(text_of(&made).length, ==, 0);

    /* No closes it and loses the changes: the file is as it was. */
    open_through_dialog(&made, "notes.txt");
    gui_type(&made.fixture, "lost ");
    gui_key(&made.fixture, TB_KEY_W, TB_MODIFIER_CONTROL);
    TB_TEST_REQUIRE(tb_widget_class_of(modal_of(&made)) == tb_message_box_class());
    gui_update(&made.fixture);
    TB_TEST_REQUIRE(tb_widget_invoke(button_of(modal_of(&made), "No")));
    gui_update(&made.fixture);
    TB_TEST_EXPECT(!tb_widget_alive(modal_of(&made)));
    read_in(made.root, "notes.txt", written, sizeof(written));
    TB_TEST_EXPECT_STRING(written, ==, "changed alpha beta\nbeta gamma\nBeta delta\n");
    TB_TEST_EXPECT_UINT(text_of(&made).length, ==, 0);

    /* One with no changes closes without a word. */
    open_through_dialog(&made, "hello.c");
    gui_key(&made.fixture, TB_KEY_W, TB_MODIFIER_CONTROL);
    TB_TEST_EXPECT(!tb_widget_alive(modal_of(&made)));
    TB_TEST_EXPECT_UINT(text_editor_document_count(made.editor), ==, 1);
    close_case(&made);
}

/* A preference changed in the dialog is held until Apply: then the editor
 * is drawn by it, and the next run finds it. Cancel lets a change go, a
 * value that is none is refused, and Restore Defaults brings the first
 * values back. */
TB_TEST(text_editor_app, preferences_are_applied_and_kept)
{
    editor_case made = TB_ZERO;
    tb_gui_value wrap = TB_ZERO;

    open_case(&made);
    tb_setting *const size =
        tb_settings_find(text_editor_settings(made.editor), "editor.font_size");
    tb_setting *const wrapping =
        tb_settings_find(text_editor_settings(made.editor), "editor.word_wrap");
    tb_setting *const extension =
        tb_settings_find(text_editor_settings(made.editor), "editor.default_extension");
    tb_setting *const strings =
        tb_settings_find(text_editor_settings(made.editor), "colors.string");
    TB_TEST_REQUIRE(size != NULL && wrapping != NULL && extension != NULL && strings != NULL);
    TB_TEST_EXPECT_INT(tb_setting_integer(size), ==, 15);
    TB_TEST_EXPECT_FLOAT(tb_style_of(box_of(&made))->font.size, ==, 15.0f);

    /* Control+Shift+P shows the dialog; its first page is the editor's. */
    gui_key(&made.fixture, TB_KEY_P, TB_MODIFIER_CONTROL | TB_MODIFIER_SHIFT);
    tb_widget dialog = text_editor_widget(made.editor, "preferences");
    TB_TEST_REQUIRE(tb_widget_alive(dialog));
    TB_TEST_EXPECT(tb_widget_equal(modal_of(&made), dialog));
    gui_update(&made.fixture);
    TB_TEST_EXPECT(!tb_widget_enabled(button_of(dialog, "Apply")));
    /* The font size, stepped up twice; and lines wrapped. */
    const tb_widget spin = nth_of_kind(dialog, tb_spinbox_class(), 0);
    TB_TEST_REQUIRE(tb_widget_focus(spin));
    gui_key(&made.fixture, TB_KEY_UP, 0);
    gui_key(&made.fixture, TB_KEY_UP, 0);
    TB_TEST_REQUIRE(tb_widget_invoke(nth_of_kind(dialog, tb_checkbutton_class(), 0)));
    gui_update(&made.fixture);
    /* Held, not applied: the setting, and the text, are as they were. */
    TB_TEST_EXPECT_INT(tb_setting_integer(size), ==, 15);
    TB_TEST_EXPECT(tb_widget_enabled(button_of(dialog, "Apply")));
    TB_TEST_REQUIRE(tb_widget_invoke(button_of(dialog, "Apply")));
    gui_update(&made.fixture);
    TB_TEST_EXPECT_INT(tb_setting_integer(size), ==, 17);
    TB_TEST_EXPECT(tb_setting_boolean(wrapping));
    TB_TEST_EXPECT_FLOAT(tb_style_of(box_of(&made))->font.size, ==, 17.0f);
    TB_TEST_REQUIRE(tb_widget_get(box_of(&made), "wrap", &wrap));
    TB_TEST_EXPECT_INT(wrap.integer, ==, TB_TEXT_WRAP_WORD);
    TB_TEST_EXPECT(tb_widget_alive(dialog));

    /* A change let go by Cancel, which Escape is. */
    gui_key(&made.fixture, TB_KEY_UP, 0);
    gui_key(&made.fixture, TB_KEY_ESCAPE, 0);
    gui_update(&made.fixture);
    TB_TEST_EXPECT(!tb_widget_alive(dialog));
    TB_TEST_EXPECT_INT(tb_setting_integer(size), ==, 17);
    TB_TEST_EXPECT(tb_widget_equal(focus_of(&made), box_of(&made)));

    /* An extension with no point is refused when it is applied, and said
     * so; one with a point is taken. */
    gui_key(&made.fixture, TB_KEY_P, TB_MODIFIER_CONTROL | TB_MODIFIER_SHIFT);
    dialog = text_editor_widget(made.editor, "preferences");
    TB_TEST_REQUIRE(tb_widget_alive(dialog));
    const tb_widget field = nth_of_kind(dialog, tb_entry_class(), 0);
    TB_TEST_REQUIRE(tb_widget_focus(field));
    gui_key(&made.fixture, TB_KEY_A, TB_MODIFIER_CONTROL);
    gui_type(&made.fixture, "md");
    /* A character no extension has is not typed at all. */
    gui_type(&made.fixture, "/");
    TB_TEST_EXPECT(tb_text_equal(tb_widget_text(field), TB_TEXT("md")));
    TB_TEST_REQUIRE(tb_widget_invoke(button_of(dialog, "OK")));
    TB_TEST_EXPECT(tb_widget_alive(dialog));
    TB_TEST_EXPECT(tb_widget_text(text_editor_widget(made.editor, "preferences_error")).length > 0);
    gui_key(&made.fixture, TB_KEY_HOME, 0);
    gui_type(&made.fixture, ".");
    TB_TEST_REQUIRE(tb_widget_invoke(button_of(dialog, "OK")));
    gui_update(&made.fixture);
    TB_TEST_EXPECT(!tb_widget_alive(dialog));
    char text[16] = {0};
    (void)tb_setting_text(extension, text, sizeof(text));
    TB_TEST_EXPECT_STRING(text, ==, ".md");

    /* The next run finds what was applied. */
    text_editor_destroy(made.editor);
    gui_fixture_close(&made.fixture);
    gui_fixture_open(&made.fixture, 1.0f);
    made.editor = text_editor_create(
        made.fixture.gui,
        TB_TEMPORARY(text_editor_options, .settings_path = made.settings, .directory = made.root));
    gui_update(&made.fixture);
    tb_setting *const again =
        tb_settings_find(text_editor_settings(made.editor), "editor.font_size");
    TB_TEST_EXPECT_INT(tb_setting_integer(again), ==, 17);
    TB_TEST_EXPECT(tb_setting_boolean(
        tb_settings_find(text_editor_settings(made.editor), "editor.word_wrap")));
    TB_TEST_EXPECT_FLOAT(tb_style_of(box_of(&made))->font.size, ==, 17.0f);

    /* Restore Defaults shows the first values, and Apply keeps them. */
    gui_key(&made.fixture, TB_KEY_P, TB_MODIFIER_CONTROL | TB_MODIFIER_SHIFT);
    dialog = text_editor_widget(made.editor, "preferences");
    TB_TEST_REQUIRE(tb_widget_alive(dialog));
    TB_TEST_REQUIRE(tb_widget_invoke(button_of(dialog, "Restore Defaults")));
    TB_TEST_EXPECT_INT(tb_setting_integer(again), ==, 17);
    TB_TEST_REQUIRE(tb_widget_invoke(button_of(dialog, "OK")));
    gui_update(&made.fixture);
    TB_TEST_EXPECT_INT(tb_setting_integer(again), ==, 15);
    TB_TEST_EXPECT_FLOAT(tb_style_of(box_of(&made))->font.size, ==, 15.0f);
    close_case(&made);
}
