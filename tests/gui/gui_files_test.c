/* Calls made later, the file browser, and the file dialogs: a directory of
 * the test's own, read a part an update, filtered, sorted, gone into and
 * out of, renamed in and added to; and dialogs that open, save and choose a
 * folder, answered by their button, the keyboard, and Cancel. */
#include "badger/test.h"
#include "gui_fixture.h"

#include "badger/file.h"
#include "badger/fmt.h"
#include "badger/fs.h"
#include "badger/path.h"
#include "badger/str.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define PATH_CAPACITY ((size_t)1024)
/* Updates a directory of the test's is given to be read in. */
#define MOST_UPDATES 20000

static tb_path_view view_of(const char *path)
{
    return (tb_path_view){path, tb_str_length(path)};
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

static bool exists_in(const char *directory, const char *name)
{
    char path[PATH_CAPACITY] = {0};
    tb_fs_info info = {0};

    join(directory, name, path);
    return tb_fs_query(view_of(path), &info) == TB_FS_OK;
}

/* Remove a directory of the test's and all in it, two levels deep. */
static void remove_tree(const char *directory)
{
    char name[PATH_CAPACITY] = {0};
    char path[PATH_CAPACITY] = {0};
    tb_directory reading = {0};
    size_t required = 0;

    if (tb_directory_open(view_of(directory), &reading) != TB_FS_OK)
    {
        return;
    }
    while (tb_directory_next(&reading, name, sizeof(name), &required) == TB_FS_OK)
    {
        tb_fs_info info = {0};
        join(directory, name, path);
        if (tb_fs_query(view_of(path), &info) == TB_FS_OK && info.kind == TB_FS_DIRECTORY)
        {
            char inner[PATH_CAPACITY] = {0};
            memcpy(inner, path, sizeof(inner));
            remove_tree(inner);
        }
        else
        {
            (void)tb_fs_remove(view_of(path));
        }
    }
    (void)tb_directory_close(&reading);
    (void)tb_fs_remove(view_of(directory));
}

/* A directory of the test's: two folders, one with a file in it, and four
 * files of three kinds and four sizes. */
static void make_tree(char *root)
{
    char sub[PATH_CAPACITY] = {0};
    char other[PATH_CAPACITY] = {0};

    TB_TEST_REQUIRE_UINT(tb_fs_temp_directory((tb_path_view){0}, root, PATH_CAPACITY), ==,
                         TB_FS_OK);
    join(root, "sub", sub);
    join(root, "Another", other);
    TB_TEST_REQUIRE_UINT(tb_fs_make_directory(view_of(sub)), ==, TB_FS_OK);
    TB_TEST_REQUIRE_UINT(tb_fs_make_directory(view_of(other)), ==, TB_FS_OK);
    write_in(root, "alpha.c", "int alpha;\n");
    write_in(root, "beta.h", "int beta(void);\nint more(void);\n");
    write_in(root, "notes.txt", "n");
    write_in(root, "Zeta.c", "/* the last */\nint zeta;\nint zeta_too;\nint and_more;\n");
    write_in(sub, "inner.txt", "inside");
}

static void wait_loaded(gui_fixture *fixture, tb_widget browser)
{
    for (int32_t update = 0; update < MOST_UPDATES && tb_file_browser_loading(browser); update++)
    {
        gui_update(fixture);
    }
    TB_TEST_REQUIRE(!tb_file_browser_loading(browser));
    gui_update(fixture);
}

/* The name shown at a place. */
static tb_text shown_name(tb_widget browser, size_t position)
{
    tb_file_entry entry = {0};

    if (!tb_file_browser_entry(browser, tb_file_browser_shown_at(browser, position), &entry))
    {
        return tb_text_make("", 0);
    }
    return entry.name;
}

static size_t index_of(tb_widget browser, const char *name)
{
    tb_file_entry entry = {0};

    for (size_t index = 0; tb_file_browser_entry(browser, index, &entry); index++)
    {
        if (tb_text_equal(entry.name, tb_text_from_cstr(name)))
        {
            return index;
        }
    }
    return SIZE_MAX;
}

static tb_widget browser_in(gui_fixture *fixture, const tb_file_browser_desc *desc)
{
    const tb_widget browser = tb_file_browser(tb_gui_root(fixture->gui), desc);

    TB_TEST_REQUIRE(tb_grid(browser, &(tb_grid_options){.sticky = TB_STICKY_NSEW}));
    TB_TEST_REQUIRE(
        tb_grid_row_configure(tb_gui_root(fixture->gui), 0, &(tb_grid_track){.weight = 1.0f}));
    TB_TEST_REQUIRE(
        tb_grid_column_configure(tb_gui_root(fixture->gui), 0, &(tb_grid_track){.weight = 1.0f}));
    gui_update(fixture);
    wait_loaded(fixture, browser);
    return browser;
}

/* ---------------------------------------------------------------------------
 * Calls made later.
 * ------------------------------------------------------------------------- */

typedef struct later
{
    int32_t calls;
    int32_t again; /* times it asks for itself again */
    int32_t order[8];
    int32_t ordered;
    int32_t tag;
    struct later *log;
} later;

static void count_call(tb_gui *gui, double seconds, void *user)
{
    later *const call = user;

    (void)seconds;
    call->calls++;
    if (call->log != NULL && call->log->ordered < 8)
    {
        call->log->order[call->log->ordered] = call->tag;
        call->log->ordered++;
    }
    if (call->again > 0)
    {
        call->again--;
        TB_TEST_EXPECT(tb_gui_timer_running(tb_gui_after(gui, 0.0, count_call, call)));
    }
}

/* A call is made once, by the update that reaches its time; one cancelled
 * is not made; and a call that asks for itself again is made once an
 * update, never twice in one. */
TB_TEST(gui_files, a_call_is_made_later_once)
{
    gui_fixture fixture = {0};
    later log = {0};
    later soon = {.tag = 1, .log = &log};
    later late = {.tag = 2, .log = &log};
    later never = {.tag = 3, .log = &log};
    later looping = {.again = 3};

    gui_fixture_open(&fixture, 1.0f);
    const tb_gui_timer first = tb_gui_after(fixture.gui, 0.0, count_call, &soon);
    const tb_gui_timer second = tb_gui_after(fixture.gui, 0.06, count_call, &late);
    const tb_gui_timer third = tb_gui_after(fixture.gui, 0.0, count_call, &never);
    TB_TEST_EXPECT(tb_gui_timer_running(first));
    TB_TEST_EXPECT(tb_gui_timer_running(second));
    TB_TEST_EXPECT(tb_gui_timer_cancel(third));
    TB_TEST_EXPECT(!tb_gui_timer_cancel(third));
    TB_TEST_EXPECT_INT(soon.calls, ==, 0);
    gui_update(&fixture);
    TB_TEST_EXPECT_INT(soon.calls, ==, 1);
    TB_TEST_EXPECT_INT(late.calls, ==, 0);
    /* Made: there is nothing left to cancel. */
    TB_TEST_EXPECT(!tb_gui_timer_cancel(first));
    gui_update(&fixture);
    gui_update(&fixture);
    TB_TEST_EXPECT_INT(late.calls, ==, 0);
    gui_update(&fixture);
    TB_TEST_EXPECT_INT(late.calls, ==, 1);
    gui_update(&fixture);
    TB_TEST_EXPECT_INT(soon.calls, ==, 1);
    TB_TEST_EXPECT_INT(late.calls, ==, 1);
    TB_TEST_EXPECT_INT(never.calls, ==, 0);
    TB_TEST_EXPECT_INT(log.ordered, ==, 2);
    TB_TEST_EXPECT_INT(log.order[0], ==, 1);
    TB_TEST_EXPECT_INT(log.order[1], ==, 2);

    TB_TEST_EXPECT(tb_gui_timer_running(tb_gui_after(fixture.gui, -1.0, count_call, &looping)));
    gui_update(&fixture);
    TB_TEST_EXPECT_INT(looping.calls, ==, 1);
    gui_update(&fixture);
    TB_TEST_EXPECT_INT(looping.calls, ==, 2);
    gui_update(&fixture);
    gui_update(&fixture);
    gui_update(&fixture);
    TB_TEST_EXPECT_INT(looping.calls, ==, 4);
    /* A call still owed when the GUI goes is never made. */
    TB_TEST_EXPECT(tb_gui_timer_running(tb_gui_after(fixture.gui, 100.0, count_call, &never)));
    gui_fixture_close(&fixture);
    TB_TEST_EXPECT_INT(never.calls, ==, 0);
}

/* ---------------------------------------------------------------------------
 * The browser.
 * ------------------------------------------------------------------------- */

/* Patterns are parted by semicolons, with stars and question marks, and
 * letters in either case; none matches every name. */
TB_TEST(gui_files, patterns_match_names)
{
    TB_TEST_EXPECT(tb_gui_match_patterns("*.c", TB_TEXT("main.c")));
    TB_TEST_EXPECT(tb_gui_match_patterns("*.c", TB_TEXT("MAIN.C")));
    TB_TEST_EXPECT(!tb_gui_match_patterns("*.c", TB_TEXT("main.cpp")));
    TB_TEST_EXPECT(!tb_gui_match_patterns("*.c", TB_TEXT("main.h")));
    TB_TEST_EXPECT(tb_gui_match_patterns("*.c;*.h", TB_TEXT("main.h")));
    TB_TEST_EXPECT(tb_gui_match_patterns("*.c ; *.h", TB_TEXT("main.h")));
    TB_TEST_EXPECT(tb_gui_match_patterns("ma?n.*", TB_TEXT("main.c")));
    TB_TEST_EXPECT(!tb_gui_match_patterns("ma?n.*", TB_TEXT("man.c")));
    TB_TEST_EXPECT(tb_gui_match_patterns("*", TB_TEXT("anything")));
    TB_TEST_EXPECT(tb_gui_match_patterns("*a*b*", TB_TEXT("xxaxxbxx")));
    TB_TEST_EXPECT(!tb_gui_match_patterns("*a*b*", TB_TEXT("xxbxxaxx")));
    TB_TEST_EXPECT(tb_gui_match_patterns("readme", TB_TEXT("README")));
    TB_TEST_EXPECT(!tb_gui_match_patterns("readme", TB_TEXT("readme.md")));
    TB_TEST_EXPECT(tb_gui_match_patterns(NULL, TB_TEXT("x")));
    TB_TEST_EXPECT(tb_gui_match_patterns("", TB_TEXT("x")));
    TB_TEST_EXPECT(!tb_gui_match_patterns(";;", TB_TEXT("x")));
    TB_TEST_EXPECT(tb_gui_match_patterns("*.txt", TB_TEXT(".txt")));
    TB_TEST_EXPECT(!tb_gui_match_patterns("?", TB_TEXT("")));
}

/* A directory is listed with its folders first and its names in order,
 * letters in either case alike; each entry says what it is; and patterns
 * and the filter text show some of them. */
TB_TEST(gui_files, a_directory_is_listed_filtered_and_sorted)
{
    gui_fixture fixture = {0};
    char root[PATH_CAPACITY] = {0};
    char path[PATH_CAPACITY] = {0};
    char expected[PATH_CAPACITY] = {0};
    tb_file_entry entry = {0};

    make_tree(root);
    gui_fixture_open(&fixture, 1.0f);
    const tb_widget browser = browser_in(&fixture, &(tb_file_browser_desc){.directory = root});
    TB_TEST_EXPECT_UINT(tb_file_browser_entry_count(browser), ==, 6);
    TB_TEST_REQUIRE_UINT(tb_file_browser_shown_count(browser), ==, 6);
    TB_TEST_EXPECT(tb_text_equal(shown_name(browser, 0), TB_TEXT("Another")));
    TB_TEST_EXPECT(tb_text_equal(shown_name(browser, 1), TB_TEXT("sub")));
    TB_TEST_EXPECT(tb_text_equal(shown_name(browser, 2), TB_TEXT("alpha.c")));
    TB_TEST_EXPECT(tb_text_equal(shown_name(browser, 3), TB_TEXT("beta.h")));
    TB_TEST_EXPECT(tb_text_equal(shown_name(browser, 4), TB_TEXT("notes.txt")));
    TB_TEST_EXPECT(tb_text_equal(shown_name(browser, 5), TB_TEXT("Zeta.c")));
    TB_TEST_EXPECT_UINT(tb_file_browser_shown_at(browser, 6), ==, SIZE_MAX);

    const size_t notes = index_of(browser, "notes.txt");
    TB_TEST_REQUIRE(tb_file_browser_entry(browser, notes, &entry));
    TB_TEST_EXPECT(!entry.directory);
    TB_TEST_EXPECT_UINT(entry.size, ==, 1);
    TB_TEST_EXPECT_INT(entry.modified_seconds, >, 1600000000);
    TB_TEST_REQUIRE(tb_file_browser_entry(browser, index_of(browser, "sub"), &entry));
    TB_TEST_EXPECT(entry.directory);
    TB_TEST_EXPECT(!tb_file_browser_entry(browser, 99, &entry));
    join(root, "notes.txt", expected);
    TB_TEST_EXPECT_UINT(tb_file_browser_path(browser, notes, path, sizeof(path)), ==,
                        tb_str_length(expected));
    TB_TEST_EXPECT_STRING(path, ==, expected);
    /* Too small a buffer is told the length, and left alone. */
    path[0] = '\0';
    TB_TEST_EXPECT_UINT(tb_file_browser_path(browser, notes, path, 4), ==, tb_str_length(expected));
    TB_TEST_EXPECT_STRING(path, ==, "");

    /* The C sources, and the folders, which are always shown. */
    TB_TEST_REQUIRE(tb_file_browser_set_patterns(browser, "*.c"));
    TB_TEST_REQUIRE_UINT(tb_file_browser_shown_count(browser), ==, 4);
    TB_TEST_EXPECT(tb_text_equal(shown_name(browser, 2), TB_TEXT("alpha.c")));
    TB_TEST_EXPECT(tb_text_equal(shown_name(browser, 3), TB_TEXT("Zeta.c")));
    TB_TEST_REQUIRE(tb_file_browser_set_patterns(browser, NULL));
    TB_TEST_EXPECT_UINT(tb_file_browser_shown_count(browser), ==, 6);
    /* Names that hold "ta", in either case. */
    TB_TEST_REQUIRE(tb_file_browser_set_filter_text(browser, "TA"));
    TB_TEST_REQUIRE_UINT(tb_file_browser_shown_count(browser), ==, 2);
    TB_TEST_EXPECT(tb_text_equal(shown_name(browser, 0), TB_TEXT("beta.h")));
    TB_TEST_EXPECT(tb_text_equal(shown_name(browser, 1), TB_TEXT("Zeta.c")));
    TB_TEST_REQUIRE(tb_file_browser_set_filter_text(browser, NULL));

    /* By size, the folders still first; and the largest first. */
    TB_TEST_REQUIRE(tb_table_view_sort(tb_file_browser_list(browser), 1, false));
    TB_TEST_EXPECT(tb_text_equal(shown_name(browser, 2), TB_TEXT("notes.txt")));
    TB_TEST_EXPECT(tb_text_equal(shown_name(browser, 5), TB_TEXT("Zeta.c")));
    /* By date, every entry is still there. */
    TB_TEST_REQUIRE(tb_table_view_sort(tb_file_browser_list(browser), 2, true));
    TB_TEST_EXPECT_UINT(tb_file_browser_shown_count(browser), ==, 6);

    /* Another kind is no browser. */
    TB_TEST_EXPECT_UINT(tb_file_browser_entry_count(tb_gui_root(fixture.gui)), ==, 0);
    TB_TEST_EXPECT(!tb_file_browser_set_directory(tb_gui_root(fixture.gui), root));
    TB_TEST_EXPECT_UINT(tb_file_browser_directory(tb_gui_root(fixture.gui)).length, ==, 0);
    gui_fixture_close(&fixture);
    remove_tree(root);
}

typedef struct browsing
{
    int32_t selected;
    int32_t activated;
    int32_t directories;
} browsing;

static void on_selected(const tb_gui_event *event, void *user)
{
    browsing *const seen = user;

    (void)event;
    seen->selected++;
}

static void on_activated(const tb_gui_event *event, void *user)
{
    browsing *const seen = user;

    (void)event;
    seen->activated++;
}

static void on_directory(const tb_gui_event *event, void *user)
{
    browsing *const seen = user;

    (void)event;
    seen->directories++;
}

/* A folder activated is gone into, and Backspace, the button and the path
 * field go elsewhere; a file activated is given to the command; a place
 * that cannot be opened changes nothing. */
TB_TEST(gui_files, folders_are_gone_into_and_out_of)
{
    gui_fixture fixture = {0};
    char root[PATH_CAPACITY] = {0};
    char sub[PATH_CAPACITY] = {0};
    char missing[PATH_CAPACITY] = {0};
    browsing seen = {0};
    size_t chosen = SIZE_MAX;

    make_tree(root);
    join(root, "sub", sub);
    join(root, "not there", missing);
    gui_fixture_open(&fixture, 1.0f);
    const tb_widget browser =
        browser_in(&fixture, &(tb_file_browser_desc){.directory = root,
                                                     .command = on_selected,
                                                     .activate_command = on_activated,
                                                     .directory_command = on_directory,
                                                     .user = &seen});
    const tb_widget list = tb_file_browser_list(browser);
    /* Shown, and then read. */
    TB_TEST_EXPECT_INT(seen.directories, ==, 2);
    TB_TEST_EXPECT(tb_text_equal(tb_file_browser_directory(browser), tb_text_from_cstr(root)));

    /* Enter on the folder "sub" goes into it. */
    TB_TEST_REQUIRE(tb_file_browser_select_name(browser, "sub"));
    TB_TEST_EXPECT_UINT(tb_file_browser_selection(browser, &chosen, 1), ==, 1);
    TB_TEST_EXPECT_UINT(chosen, ==, index_of(browser, "sub"));
    TB_TEST_REQUIRE(tb_widget_focus(list));
    gui_key(&fixture, TB_KEY_ENTER, 0);
    wait_loaded(&fixture, browser);
    TB_TEST_EXPECT(tb_text_equal(tb_file_browser_directory(browser), tb_text_from_cstr(sub)));
    TB_TEST_REQUIRE_UINT(tb_file_browser_shown_count(browser), ==, 1);
    TB_TEST_EXPECT(tb_text_equal(shown_name(browser, 0), TB_TEXT("inner.txt")));
    TB_TEST_EXPECT_INT(seen.activated, ==, 0);

    /* Enter on a file gives it to the command. */
    TB_TEST_REQUIRE(tb_file_browser_select_name(browser, "inner.txt"));
    TB_TEST_REQUIRE(tb_widget_focus(list));
    gui_key(&fixture, TB_KEY_ENTER, 0);
    TB_TEST_EXPECT_INT(seen.activated, ==, 1);
    TB_TEST_EXPECT_UINT(tb_file_browser_active(browser), ==, index_of(browser, "inner.txt"));

    /* Backspace goes up, and the folder left is the one chosen. */
    gui_key(&fixture, TB_KEY_BACKSPACE, 0);
    wait_loaded(&fixture, browser);
    TB_TEST_EXPECT(tb_text_equal(tb_file_browser_directory(browser), tb_text_from_cstr(root)));
    TB_TEST_EXPECT_UINT(tb_file_browser_selection(browser, &chosen, 1), ==, 1);
    TB_TEST_EXPECT_UINT(chosen, ==, index_of(browser, "sub"));

    /* A place that is not there changes nothing. */
    TB_TEST_EXPECT(!tb_file_browser_set_directory(browser, missing));
    TB_TEST_EXPECT(tb_text_equal(tb_file_browser_directory(browser), tb_text_from_cstr(root)));
    TB_TEST_EXPECT_UINT(tb_file_browser_entry_count(browser), ==, 6);

    /* The path field, typed in: Enter goes there. */
    tb_widget path = tb_widget_first_child(tb_widget_first_child(browser));
    while (tb_widget_alive(path) && !tb_text_equal(tb_widget_name(path), TB_TEXT("path")))
    {
        path = tb_widget_next_sibling(path);
    }
    TB_TEST_REQUIRE(tb_widget_alive(path));
    TB_TEST_EXPECT(tb_text_equal(tb_widget_text(path), tb_text_from_cstr(root)));
    TB_TEST_REQUIRE(tb_widget_set_text(path, sub));
    TB_TEST_REQUIRE(tb_widget_focus(path));
    gui_key(&fixture, TB_KEY_ENTER, 0);
    wait_loaded(&fixture, browser);
    TB_TEST_EXPECT(tb_text_equal(tb_file_browser_directory(browser), tb_text_from_cstr(sub)));
    /* One that is not there puts the field back. */
    TB_TEST_REQUIRE(tb_widget_set_text(path, missing));
    gui_key(&fixture, TB_KEY_ENTER, 0);
    TB_TEST_EXPECT(tb_text_equal(tb_widget_text(path), tb_text_from_cstr(sub)));

    TB_TEST_EXPECT(tb_file_browser_up(browser));
    wait_loaded(&fixture, browser);
    TB_TEST_EXPECT(tb_text_equal(tb_file_browser_directory(browser), tb_text_from_cstr(root)));
    /* Read again, it holds what it held. */
    TB_TEST_EXPECT(tb_file_browser_refresh(browser));
    TB_TEST_EXPECT(tb_file_browser_loading(browser));
    wait_loaded(&fixture, browser);
    TB_TEST_EXPECT_UINT(tb_file_browser_entry_count(browser), ==, 6);
    gui_fixture_close(&fixture);
    remove_tree(root);
}

/* The two views show the same entries in the same order, and what is
 * chosen in one is chosen in the other. */
TB_TEST(gui_files, the_list_and_the_icons_show_the_same_entries)
{
    gui_fixture fixture = {0};
    char root[PATH_CAPACITY] = {0};
    size_t chosen[4] = {0};

    make_tree(root);
    gui_fixture_open(&fixture, 1.0f);
    const tb_widget browser = browser_in(
        &fixture, &(tb_file_browser_desc){.directory = root, .selectmode = TB_LISTBOX_EXTENDED});
    const tb_widget list = tb_file_browser_list(browser);
    const tb_widget icons = tb_file_browser_icons(browser);
    TB_TEST_EXPECT(tb_file_browser_view(browser) == TB_FILE_VIEW_LIST);
    TB_TEST_EXPECT(tb_widget_visible(list));
    TB_TEST_EXPECT(!tb_widget_visible(icons));
    TB_TEST_EXPECT_UINT(tb_iconview_size(icons), ==, 6);

    /* Two files chosen in the list. */
    TB_TEST_REQUIRE(tb_table_view_select(list, index_of(browser, "alpha.c"), true));
    TB_TEST_REQUIRE(tb_table_view_select(list, index_of(browser, "Zeta.c"), true));
    TB_TEST_EXPECT_UINT(tb_file_browser_selection(browser, chosen, 4), ==, 2);
    TB_TEST_REQUIRE(tb_file_browser_set_view(browser, TB_FILE_VIEW_ICONS));
    gui_update(&fixture);
    TB_TEST_EXPECT(!tb_widget_visible(list));
    TB_TEST_EXPECT(tb_widget_visible(icons));
    /* The third and the sixth places, as sorted. */
    TB_TEST_EXPECT(tb_iconview_selected(icons, 2));
    TB_TEST_EXPECT(tb_iconview_selected(icons, 5));
    TB_TEST_EXPECT(!tb_iconview_selected(icons, 3));
    TB_TEST_EXPECT_UINT(tb_file_browser_selection(browser, chosen, 4), ==, 2);
    TB_TEST_EXPECT_UINT(chosen[0], ==, index_of(browser, "alpha.c"));
    TB_TEST_EXPECT_UINT(chosen[1], ==, index_of(browser, "Zeta.c"));

    /* One more chosen among the icons, and back to the list. */
    TB_TEST_REQUIRE(tb_iconview_select(icons, 3, true));
    TB_TEST_REQUIRE(tb_file_browser_set_view(browser, TB_FILE_VIEW_LIST));
    TB_TEST_EXPECT(tb_table_view_selected(list, index_of(browser, "beta.h")));
    TB_TEST_EXPECT_UINT(tb_file_browser_selection(browser, chosen, 4), ==, 3);
    /* A filter leaves the icons with what the list has. */
    TB_TEST_REQUIRE(tb_file_browser_set_patterns(browser, "*.h"));
    TB_TEST_EXPECT_UINT(tb_iconview_size(icons), ==, 3);
    TB_TEST_EXPECT_UINT(tb_file_browser_shown_count(browser), ==, 3);
    gui_fixture_close(&fixture);
    remove_tree(root);
}

/* A name typed over an entry's renames it on the disk; a name that is
 * taken, or is no name, is refused and says why; and a folder is made
 * under a name not taken. */
TB_TEST(gui_files, entries_are_renamed_in_place_and_folders_made)
{
    gui_fixture fixture = {0};
    char root[PATH_CAPACITY] = {0};
    tb_table_view_edit_result edit = {0};
    tb_file_entry entry = {0};

    make_tree(root);
    gui_fixture_open(&fixture, 1.0f);
    const tb_widget browser = browser_in(&fixture, &(tb_file_browser_desc){.directory = root});
    const tb_widget list = tb_file_browser_list(browser);
    const size_t notes = index_of(browser, "notes.txt");

    TB_TEST_REQUIRE(tb_file_browser_rename(browser, notes));
    TB_TEST_EXPECT(tb_table_view_editing(list, NULL, NULL));
    gui_key(&fixture, TB_KEY_A, TB_MODIFIER_CONTROL);
    gui_type(&fixture, "plans.txt");
    gui_key(&fixture, TB_KEY_ENTER, 0);
    TB_TEST_EXPECT(!tb_table_view_editing(list, NULL, NULL));
    TB_TEST_EXPECT(exists_in(root, "plans.txt"));
    TB_TEST_EXPECT(!exists_in(root, "notes.txt"));
    TB_TEST_REQUIRE(tb_file_browser_entry(browser, notes, &entry));
    TB_TEST_EXPECT(tb_text_equal(entry.name, TB_TEXT("plans.txt")));

    /* A name that is taken is refused, and the field stays. */
    TB_TEST_REQUIRE(tb_file_browser_rename(browser, notes));
    gui_key(&fixture, TB_KEY_A, TB_MODIFIER_CONTROL);
    gui_type(&fixture, "alpha.c");
    gui_key(&fixture, TB_KEY_ENTER, 0);
    TB_TEST_EXPECT(tb_table_view_editing(list, NULL, NULL));
    TB_TEST_REQUIRE(tb_table_view_last_edit(list, &edit));
    TB_TEST_EXPECT(edit.refused);
    TB_TEST_EXPECT_STRING(edit.reason, ==, "That name is taken.");
    /* So is one with a separator in it. */
    gui_key(&fixture, TB_KEY_A, TB_MODIFIER_CONTROL);
    gui_type(&fixture, "sub/escaped.txt");
    gui_key(&fixture, TB_KEY_ENTER, 0);
    TB_TEST_REQUIRE(tb_table_view_last_edit(list, &edit));
    TB_TEST_EXPECT(edit.refused);
    TB_TEST_EXPECT_STRING(edit.reason, ==, "That is not a name.");
    gui_key(&fixture, TB_KEY_ESCAPE, 0);
    TB_TEST_EXPECT(!tb_table_view_editing(list, NULL, NULL));
    TB_TEST_EXPECT(exists_in(root, "plans.txt"));
    TB_TEST_EXPECT(exists_in(root, "alpha.c"));
    TB_TEST_EXPECT(!tb_file_browser_rename(browser, 999));

    /* A folder made, and another: neither takes the other's name. */
    TB_TEST_EXPECT(tb_file_browser_make_directory(browser, NULL));
    TB_TEST_EXPECT(exists_in(root, "New folder"));
    TB_TEST_EXPECT(tb_file_browser_make_directory(browser, NULL));
    TB_TEST_EXPECT(exists_in(root, "New folder 2"));
    TB_TEST_EXPECT_UINT(tb_file_browser_active(browser), ==, index_of(browser, "New folder 2"));
    TB_TEST_EXPECT(tb_file_browser_make_directory(browser, "named"));
    TB_TEST_EXPECT(exists_in(root, "named"));
    TB_TEST_EXPECT(!tb_file_browser_make_directory(browser, "named"));
    TB_TEST_EXPECT(!tb_file_browser_make_directory(browser, "a/b"));
    TB_TEST_EXPECT_UINT(tb_file_browser_entry_count(browser), ==, 9);
    gui_fixture_close(&fixture);
    remove_tree(root);
}

/* A directory of ten thousand entries is read over many updates, its
 * entries shown as they come, and none of them is lost: the first and the
 * last are where sorting puts them. */
TB_TEST(gui_files, ten_thousand_entries_are_read_a_part_an_update)
{
    enum
    {
        MANY = 10000
    };
    gui_fixture fixture = {0};
    char root[PATH_CAPACITY] = {0};
    char name[64] = {0};
    int32_t updates = 0;
    size_t partial = 0;

    TB_TEST_REQUIRE_UINT(tb_fs_temp_directory((tb_path_view){0}, root, PATH_CAPACITY), ==,
                         TB_FS_OK);
    for (int32_t index = 0; index < MANY; index++)
    {
        (void)tb_fmt_buffer(name, sizeof(name), "entry_%05d.txt", index);
        write_in(root, name, "");
    }
    gui_fixture_open(&fixture, 1.0f);
    const tb_widget browser =
        tb_file_browser(tb_gui_root(fixture.gui), &(tb_file_browser_desc){.directory = root});
    TB_TEST_REQUIRE(tb_grid(browser, NULL));
    TB_TEST_EXPECT(tb_file_browser_loading(browser));
    TB_TEST_EXPECT_UINT(tb_file_browser_entry_count(browser), ==, 0);
    while (tb_file_browser_loading(browser) && updates < MOST_UPDATES)
    {
        gui_update(&fixture);
        updates++;
        const size_t read = tb_file_browser_entry_count(browser);
        if (read > 0 && read < MANY && partial == 0)
        {
            partial = read;
        }
    }
    TB_TEST_REQUIRE(!tb_file_browser_loading(browser));
    /* More than one update's work, and some was there before all was. */
    TB_TEST_EXPECT_INT(updates, >=, 2);
    TB_TEST_EXPECT_UINT(partial, >, 0);
    TB_TEST_EXPECT_UINT(tb_file_browser_entry_count(browser), ==, MANY);
    TB_TEST_REQUIRE_UINT(tb_file_browser_shown_count(browser), ==, MANY);
    TB_TEST_EXPECT(tb_text_equal(shown_name(browser, 0), TB_TEXT("entry_00000.txt")));
    TB_TEST_EXPECT(tb_text_equal(shown_name(browser, MANY - 1), TB_TEXT("entry_09999.txt")));
    /* At rest again, it reads nothing and allocates nothing. */
    gui_update(&fixture);
    tb_gui_stats stats = {0};
    gui_update(&fixture);
    tb_gui_stats_of(fixture.gui, &stats);
    TB_TEST_EXPECT_UINT(stats.allocations, ==, 0);
    /* The filter field finds a few among them. */
    TB_TEST_REQUIRE(tb_file_browser_set_filter_text(browser, "_0999"));
    TB_TEST_EXPECT_UINT(tb_file_browser_shown_count(browser), ==, 10);
    /* Destroyed while it reads, it reads no more. */
    TB_TEST_REQUIRE(tb_file_browser_refresh(browser));
    gui_update(&fixture);
    tb_widget_destroy(browser);
    gui_update(&fixture);
    gui_update(&fixture);
    gui_fixture_close(&fixture);
    remove_tree(root);
}

/* ---------------------------------------------------------------------------
 * The dialogs.
 * ------------------------------------------------------------------------- */

typedef struct answer
{
    int32_t calls;
    bool cancelled;
    char path[PATH_CAPACITY];
} answer;

static void on_answer(const char *path, void *user)
{
    answer *const given = user;

    given->calls++;
    given->cancelled = path == NULL;
    given->path[0] = '\0';
    if (path != NULL)
    {
        TB_TEST_REQUIRE_UINT(tb_str_length(path), <, sizeof(given->path));
        memcpy(given->path, path, tb_str_length(path) + 1);
    }
}

static tb_widget modal_of(const gui_fixture *fixture)
{
    tb_gui_stats stats = {0};

    tb_gui_stats_of(fixture->gui, &stats);
    return stats.modal;
}

/* A dialog to open: a file chosen, or named, is the answer; one that is
 * not there is said so and the dialog stays; a folder named is gone into;
 * Cancel, and Escape, answer with no path. */
TB_TEST(gui_files, a_dialog_opens_a_file)
{
    static const tb_file_filter filters[] = {{"C sources", "*.c;*.h"}, {"All files", "*"}};
    gui_fixture fixture = {0};
    char root[PATH_CAPACITY] = {0};
    char expected[PATH_CAPACITY] = {0};
    answer given = {0};

    make_tree(root);
    gui_fixture_open(&fixture, 1.0f);
    tb_widget dialog = tb_gui_file_dialog(fixture.gui, &(tb_file_dialog_desc){.directory = root,
                                                                              .filters = filters,
                                                                              .filter_count = 2,
                                                                              .callback = on_answer,
                                                                              .user = &given});
    tb_widget browser = tb_file_dialog_browser(dialog);
    TB_TEST_REQUIRE(tb_widget_alive(browser));
    TB_TEST_EXPECT(tb_widget_equal(modal_of(&fixture), dialog));
    wait_loaded(&fixture, browser);
    /* It fits the frame, and its first filter is in force. */
    const tb_canvas_rect frame = tb_widget_rect(tb_widget_first_child(dialog));
    TB_TEST_EXPECT_FLOAT(frame.width, <=, GUI_WIDTH);
    TB_TEST_EXPECT_FLOAT(frame.height, <=, GUI_HEIGHT);
    TB_TEST_EXPECT_UINT(tb_file_browser_shown_count(browser), ==, 5);

    /* Nothing chosen and nothing named: the button does nothing. */
    TB_TEST_EXPECT(tb_file_dialog_accept(dialog));
    TB_TEST_EXPECT_INT(given.calls, ==, 0);
    /* A name that is not there: said so, and the dialog stays. */
    TB_TEST_REQUIRE(tb_widget_set_text(tb_file_dialog_name_field(dialog), "nothing.c"));
    TB_TEST_EXPECT(tb_file_dialog_accept(dialog));
    gui_update(&fixture);
    TB_TEST_EXPECT(!tb_widget_equal(modal_of(&fixture), dialog));
    gui_key(&fixture, TB_KEY_ENTER, 0);
    TB_TEST_EXPECT(tb_widget_equal(modal_of(&fixture), dialog));
    TB_TEST_EXPECT_INT(given.calls, ==, 0);
    /* A folder named is gone into, and the name cleared. */
    TB_TEST_REQUIRE(tb_widget_set_text(tb_file_dialog_name_field(dialog), "sub"));
    TB_TEST_EXPECT(tb_file_dialog_accept(dialog));
    wait_loaded(&fixture, browser);
    join(root, "sub", expected);
    TB_TEST_EXPECT(tb_text_equal(tb_file_browser_directory(browser), tb_text_from_cstr(expected)));
    TB_TEST_EXPECT_UINT(tb_widget_text(tb_file_dialog_name_field(dialog)).length, ==, 0);
    TB_TEST_EXPECT(tb_file_browser_up(browser));
    wait_loaded(&fixture, browser);

    /* A file chosen in the list is named, and the button answers with it. */
    TB_TEST_REQUIRE(tb_file_browser_select_name(browser, "alpha.c"));
    TB_TEST_REQUIRE(tb_widget_focus(tb_file_browser_list(browser)));
    gui_key(&fixture, TB_KEY_DOWN, 0);
    TB_TEST_EXPECT(
        tb_text_equal(tb_widget_text(tb_file_dialog_name_field(dialog)), TB_TEXT("beta.h")));
    TB_TEST_EXPECT(tb_file_dialog_accept(dialog));
    TB_TEST_EXPECT_INT(given.calls, ==, 1);
    TB_TEST_EXPECT(!given.cancelled);
    join(root, "beta.h", expected);
    TB_TEST_EXPECT_STRING(given.path, ==, expected);
    TB_TEST_EXPECT(!tb_widget_alive(dialog));
    gui_update(&fixture);
    TB_TEST_EXPECT(!tb_widget_alive(modal_of(&fixture)));

    /* Enter on a file in the list answers with it. */
    dialog = tb_gui_file_dialog(
        fixture.gui,
        &(tb_file_dialog_desc){.directory = root, .callback = on_answer, .user = &given});
    browser = tb_file_dialog_browser(dialog);
    wait_loaded(&fixture, browser);
    TB_TEST_REQUIRE(tb_file_browser_select_name(browser, "notes.txt"));
    TB_TEST_REQUIRE(tb_widget_focus(tb_file_browser_list(browser)));
    gui_key(&fixture, TB_KEY_ENTER, 0);
    TB_TEST_EXPECT_INT(given.calls, ==, 2);
    join(root, "notes.txt", expected);
    TB_TEST_EXPECT_STRING(given.path, ==, expected);

    /* Escape answers with no path; so does Cancel. */
    dialog = tb_gui_file_dialog(
        fixture.gui,
        &(tb_file_dialog_desc){.directory = root, .callback = on_answer, .user = &given});
    gui_update(&fixture);
    gui_key(&fixture, TB_KEY_ESCAPE, 0);
    TB_TEST_EXPECT_INT(given.calls, ==, 3);
    TB_TEST_EXPECT(given.cancelled);
    TB_TEST_EXPECT(!tb_widget_alive(dialog));
    dialog = tb_gui_file_dialog(
        fixture.gui,
        &(tb_file_dialog_desc){.directory = root, .callback = on_answer, .user = &given});
    TB_TEST_EXPECT(tb_file_dialog_cancel(dialog));
    TB_TEST_EXPECT_INT(given.calls, ==, 4);
    TB_TEST_EXPECT(given.cancelled);
    /* Another kind is no dialog. */
    TB_TEST_EXPECT(!tb_file_dialog_accept(tb_gui_root(fixture.gui)));
    TB_TEST_EXPECT(!tb_file_dialog_cancel(tb_gui_root(fixture.gui)));
    TB_TEST_EXPECT(!tb_widget_alive(tb_file_dialog_browser(tb_gui_root(fixture.gui))));
    gui_fixture_close(&fixture);
    remove_tree(root);
}

/* A dialog to save: a name typed is given its extension; a file in the
 * way is asked about, and No keeps the dialog while Yes answers. */
TB_TEST(gui_files, a_dialog_saves_under_a_name)
{
    gui_fixture fixture = {0};
    char root[PATH_CAPACITY] = {0};
    char expected[PATH_CAPACITY] = {0};
    answer given = {0};

    make_tree(root);
    gui_fixture_open(&fixture, 1.0f);
    tb_widget dialog =
        tb_gui_file_dialog(fixture.gui, &(tb_file_dialog_desc){.mode = TB_FILE_DIALOG_SAVE,
                                                               .directory = root,
                                                               .name = "untitled.txt",
                                                               .default_extension = ".txt",
                                                               .callback = on_answer,
                                                               .user = &given});
    wait_loaded(&fixture, tb_file_dialog_browser(dialog));
    /* The name proposed has the focus: typing replaces it, Enter saves. */
    TB_TEST_EXPECT(
        tb_text_equal(tb_widget_text(tb_file_dialog_name_field(dialog)), TB_TEXT("untitled.txt")));
    gui_type(&fixture, "report");
    gui_key(&fixture, TB_KEY_ENTER, 0);
    TB_TEST_EXPECT_INT(given.calls, ==, 1);
    join(root, "report.txt", expected);
    TB_TEST_EXPECT_STRING(given.path, ==, expected);

    /* A file of the name is there: asked about. No keeps the dialog. */
    dialog = tb_gui_file_dialog(fixture.gui, &(tb_file_dialog_desc){.mode = TB_FILE_DIALOG_SAVE,
                                                                    .directory = root,
                                                                    .name = "notes.txt",
                                                                    .callback = on_answer,
                                                                    .user = &given});
    wait_loaded(&fixture, tb_file_dialog_browser(dialog));
    TB_TEST_EXPECT(tb_file_dialog_accept(dialog));
    gui_update(&fixture);
    TB_TEST_EXPECT(!tb_widget_equal(modal_of(&fixture), dialog));
    gui_key(&fixture, TB_KEY_ESCAPE, 0);
    TB_TEST_EXPECT(tb_widget_equal(modal_of(&fixture), dialog));
    TB_TEST_EXPECT_INT(given.calls, ==, 1);
    /* Yes answers with the file's path. */
    TB_TEST_EXPECT(tb_file_dialog_accept(dialog));
    gui_update(&fixture);
    gui_key(&fixture, TB_KEY_ENTER, 0);
    TB_TEST_EXPECT_INT(given.calls, ==, 2);
    join(root, "notes.txt", expected);
    TB_TEST_EXPECT_STRING(given.path, ==, expected);
    TB_TEST_EXPECT(!tb_widget_alive(dialog));

    /* An application that asks for itself is not asked for. */
    dialog = tb_gui_file_dialog(fixture.gui, &(tb_file_dialog_desc){.mode = TB_FILE_DIALOG_SAVE,
                                                                    .directory = root,
                                                                    .name = "notes.txt",
                                                                    .no_overwrite_confirm = true,
                                                                    .callback = on_answer,
                                                                    .user = &given});
    TB_TEST_EXPECT(tb_file_dialog_accept(dialog));
    TB_TEST_EXPECT_INT(given.calls, ==, 3);
    /* A dialog destroyed with its question asked takes the question with
     * it, and nothing answers. */
    dialog = tb_gui_file_dialog(fixture.gui, &(tb_file_dialog_desc){.mode = TB_FILE_DIALOG_SAVE,
                                                                    .directory = root,
                                                                    .name = "notes.txt",
                                                                    .callback = on_answer,
                                                                    .user = &given});
    TB_TEST_EXPECT(tb_file_dialog_accept(dialog));
    gui_update(&fixture);
    tb_widget_end_modal(dialog);
    tb_widget_destroy(dialog);
    gui_update(&fixture);
    TB_TEST_EXPECT(!tb_widget_alive(modal_of(&fixture)));
    TB_TEST_EXPECT_INT(given.calls, ==, 3);
    gui_fixture_close(&fixture);
    remove_tree(root);
}

/* A dialog to choose a folder shows no file, and answers with the folder
 * chosen, or with the one shown when none is. */
TB_TEST(gui_files, a_dialog_chooses_a_folder)
{
    gui_fixture fixture = {0};
    char root[PATH_CAPACITY] = {0};
    char expected[PATH_CAPACITY] = {0};
    answer given = {0};

    make_tree(root);
    gui_fixture_open(&fixture, 1.0f);
    tb_widget dialog =
        tb_gui_file_dialog(fixture.gui, &(tb_file_dialog_desc){.mode = TB_FILE_DIALOG_FOLDER,
                                                               .directory = root,
                                                               .callback = on_answer,
                                                               .user = &given});
    tb_widget browser = tb_file_dialog_browser(dialog);
    wait_loaded(&fixture, browser);
    TB_TEST_EXPECT_UINT(tb_file_browser_shown_count(browser), ==, 2);
    TB_TEST_EXPECT(tb_file_dialog_accept(dialog));
    TB_TEST_EXPECT_INT(given.calls, ==, 1);
    TB_TEST_EXPECT_STRING(given.path, ==, root);

    dialog = tb_gui_file_dialog(fixture.gui, &(tb_file_dialog_desc){.mode = TB_FILE_DIALOG_FOLDER,
                                                                    .directory = root,
                                                                    .callback = on_answer,
                                                                    .user = &given});
    browser = tb_file_dialog_browser(dialog);
    wait_loaded(&fixture, browser);
    TB_TEST_REQUIRE(tb_widget_focus(tb_file_browser_list(browser)));
    gui_key(&fixture, TB_KEY_DOWN, 0);
    gui_key(&fixture, TB_KEY_DOWN, 0);
    TB_TEST_EXPECT(
        tb_text_equal(tb_widget_text(tb_file_dialog_name_field(dialog)), TB_TEXT("sub")));
    TB_TEST_EXPECT(tb_file_dialog_accept(dialog));
    TB_TEST_EXPECT_INT(given.calls, ==, 2);
    join(root, "sub", expected);
    TB_TEST_EXPECT_STRING(given.path, ==, expected);

    /* A folder that is not there is said so. */
    dialog = tb_gui_file_dialog(fixture.gui, &(tb_file_dialog_desc){.mode = TB_FILE_DIALOG_FOLDER,
                                                                    .directory = root,
                                                                    .callback = on_answer,
                                                                    .user = &given});
    TB_TEST_REQUIRE(tb_widget_set_text(tb_file_dialog_name_field(dialog), "nowhere"));
    TB_TEST_EXPECT(tb_file_dialog_accept(dialog));
    TB_TEST_EXPECT_INT(given.calls, ==, 2);
    gui_update(&fixture);
    gui_key(&fixture, TB_KEY_ENTER, 0);
    TB_TEST_EXPECT(tb_widget_equal(modal_of(&fixture), dialog));
    TB_TEST_EXPECT(tb_file_dialog_cancel(dialog));
    TB_TEST_EXPECT_INT(given.calls, ==, 3);
    gui_fixture_close(&fixture);
    remove_tree(root);
}
