/* The file browser, the benchmark's file browser: its entries and their
 * rules without a GUI, on generated entries and on a directory made for
 * the case, and its window built in a GUI without a window and driven by
 * fed events. Ten thousand entries are no widget each, in a list or in a
 * grid; names are edited in place and entries dragged onto folders. */
#include "../gui/gui_fixture.h"
#include "badger/test.h"

#include "file_browser_ui.h"

#include "badger/file.h"
#include "badger/memory.h"
#include "badger/path.h"
#include "badger/str.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define ENTRIES ((size_t)10000)

static tb_gui_stats stats_of(const gui_fixture *fixture)
{
    tb_gui_stats stats = {0};

    tb_gui_stats_of(fixture->gui, &stats);
    return stats;
}

static tb_path_view view_of(const char *path)
{
    return TB_LITERAL(tb_path_view){path, tb_str_length(path)};
}

/* A path in a directory. */
static void join(const char *directory, const char *name, char *buffer, size_t capacity)
{
    size_t required = 0;

    TB_TEST_REQUIRE_UINT(tb_path_join(tb_fs_native_style(), view_of(directory), view_of(name),
                                      buffer, capacity, &required),
                         ==, TB_PATH_OK);
}

/* Make a file of some bytes. */
static void make_file(const char *directory, const char *name, size_t bytes)
{
    char path[FILE_PATH_SIZE] = {0};
    tb_file file = {0};
    static const char filler[64] = "0123456789";
    size_t written = 0;

    join(directory, name, path, sizeof(path));
    TB_TEST_REQUIRE_UINT(
        tb_file_open(view_of(path), TB_FILE_WRITE | TB_FILE_CREATE | TB_FILE_TRUNCATE, &file), ==,
        TB_FS_OK);
    TB_TEST_REQUIRE_UINT(tb_file_write(&file, filler, bytes, &written), ==, TB_FS_OK);
    (void)tb_file_close(&file);
}

/* A directory for one case: two files and a folder, "sub". */
static void make_tree(char *directory, size_t capacity)
{
    char sub[FILE_PATH_SIZE] = {0};

    TB_TEST_REQUIRE_UINT(tb_fs_temp_directory(TB_LITERAL(tb_path_view){0}, directory, capacity), ==,
                         TB_FS_OK);
    make_file(directory, "notes.txt", 12);
    make_file(directory, "Art.png", 40);
    join(directory, "sub", sub, sizeof(sub));
    TB_TEST_REQUIRE_UINT(tb_fs_make_directory(view_of(sub)), ==, TB_FS_OK);
}

/* Remove what make_tree() made, wherever the case left its files. */
static void remove_tree(const char *directory)
{
    static const char *const names[] = {
        "notes.txt",   "Art.png",         "renamed.txt", "sub/notes.txt",
        "sub/Art.png", "sub/renamed.txt", "sub"};
    char path[FILE_PATH_SIZE] = {0};

    for (size_t index = 0; index < sizeof(names) / sizeof(names[0]); index++)
    {
        join(directory, names[index], path, sizeof(path));
        (void)tb_fs_remove(view_of(path));
    }
    (void)tb_fs_remove(view_of(directory));
}

static size_t row_named(const file_list *list, const char *name)
{
    for (size_t row = 0; row < list->count; row++)
    {
        if (tb_str_equal(list->entries[row].name, name))
        {
            return row;
        }
    }
    return SIZE_MAX;
}

/* ---------------------------------------------------------------------------
 * The entries.
 * ------------------------------------------------------------------------- */

/* A size and a time are written as a person reads them. */
TB_TEST(demo_file_list, a_size_and_a_time_are_written_to_be_read)
{
    char text[40] = {0};

    file_size_text(0, text, sizeof(text));
    TB_TEST_EXPECT_STRING(text, ==, "0 bytes");
    file_size_text(1023, text, sizeof(text));
    TB_TEST_EXPECT_STRING(text, ==, "1023 bytes");
    file_size_text(1536, text, sizeof(text));
    TB_TEST_EXPECT_STRING(text, ==, "1.5 KB");
    file_size_text(5u * 1024u * 1024u, text, sizeof(text));
    TB_TEST_EXPECT_STRING(text, ==, "5.0 MB");
    file_size_text((uint64_t)3 * 1024 * 1024 * 1024, text, sizeof(text));
    TB_TEST_EXPECT_STRING(text, ==, "3.0 GB");

    file_time_text(0, text, sizeof(text));
    TB_TEST_EXPECT_STRING(text, ==, "1970-01-01 00:00");
    /* The last minute of a leap day, and the minute after. */
    file_time_text(1709251140, text, sizeof(text));
    TB_TEST_EXPECT_STRING(text, ==, "2024-02-29 23:59");
    file_time_text(1709251200, text, sizeof(text));
    TB_TEST_EXPECT_STRING(text, ==, "2024-03-01 00:00");
    file_time_text(1797516300, text, sizeof(text));
    TB_TEST_EXPECT_STRING(text, ==, "2026-12-17 14:05");
    file_time_text(-60, text, sizeof(text));
    TB_TEST_EXPECT_STRING(text, ==, "1969-12-31 23:59");
}

/* Generated entries are the same for a seed, folders first and then by
 * name whatever its capitals, and say what they are by their names. */
TB_TEST(demo_file_list, generated_entries_are_ordered_and_named_by_kind)
{
    file_list first = {0};
    file_list second = {0};
    char buffer[64] = {0};
    size_t folders = 0;

    file_list_generate(&first, 2000, 9);
    file_list_generate(&second, 2000, 9);
    TB_TEST_REQUIRE_UINT(first.count, ==, 2000);
    for (size_t row = 0; row < first.count; row++)
    {
        TB_TEST_EXPECT_STRING(first.entries[row].name, ==, second.entries[row].name);
        folders += first.entries[row].directory ? 1u : 0u;
        if (row > 0)
        {
            TB_TEST_EXPECT_INT(file_list_compare(&first, row - 1, row, FILE_COLUMN_NAME), <, 0);
            /* No file comes before a folder. */
            TB_TEST_EXPECT(!first.entries[row].directory || first.entries[row - 1].directory);
        }
    }
    TB_TEST_EXPECT_UINT(folders, >, 50);
    TB_TEST_EXPECT_UINT(folders, <, 300);
    TB_TEST_EXPECT(tb_text_equal(
        file_list_cell(&first, 0, FILE_COLUMN_KIND, buffer, sizeof(buffer)), TB_TEXT("Folder")));
    /* A folder has no size to show. */
    TB_TEST_EXPECT_UINT(file_list_cell(&first, 0, FILE_COLUMN_SIZE, buffer, sizeof(buffer)).length,
                        ==, 0);
    TB_TEST_EXPECT_UINT(
        file_list_cell(&first, 9999, FILE_COLUMN_NAME, buffer, sizeof(buffer)).length, ==, 0);
    TB_TEST_EXPECT_STRING(file_entry_kind(TB_TEMPORARY(file_entry, .name = "a.PNG")), ==, "File");
    TB_TEST_EXPECT_STRING(file_entry_kind(TB_TEMPORARY(file_entry, .name = "a.png")), ==, "Image");
    TB_TEST_EXPECT_STRING(file_entry_kind(TB_TEMPORARY(file_entry, .name = "main.c")), ==,
                          "Source");
    TB_TEST_EXPECT_STRING(file_column_name(FILE_COLUMN_MODIFIED), ==, "Modified");
    TB_TEST_EXPECT_STRING(file_column_name(FILE_COLUMN_COUNT), ==, "");
    /* Generated entries are on no disk: they have no path. */
    TB_TEST_EXPECT(!file_list_path_of(&first, 0, buffer, sizeof(buffer)));
    TB_TEST_EXPECT(!file_list_parent(&first, buffer, sizeof(buffer)));
    file_list_free(&first);
    file_list_free(&second);
}

/* A name is taken when it could be a file's, and refused with its reason
 * otherwise; an entry dropped on a folder leaves the list. */
TB_TEST(demo_file_list, an_entry_is_renamed_and_moved_by_its_rules)
{
    file_list list = {0};
    const char *reason = NULL;

    file_list_generate(&list, 200, 4);
    const size_t folder = 0;
    const size_t file = list.count - 1;
    TB_TEST_REQUIRE(list.entries[folder].directory);
    TB_TEST_REQUIRE(!list.entries[file].directory);

    TB_TEST_EXPECT(file_list_rename(&list, file, TB_TEXT("plan.md"), &reason));
    TB_TEST_EXPECT_STRING(list.entries[file].name, ==, "plan.md");
    /* Its own name again is no change, and no fault. */
    TB_TEST_EXPECT(file_list_rename(&list, file, TB_TEXT("plan.md"), &reason));
    TB_TEST_EXPECT(!file_list_rename(&list, file, TB_TEXT(""), &reason));
    TB_TEST_EXPECT_STRING(reason, ==, "A name cannot be empty.");
    TB_TEST_EXPECT(!file_list_rename(&list, file, TB_TEXT("a/b"), &reason));
    TB_TEST_EXPECT_STRING(reason, ==, "A name has no slash, colon or line break.");
    TB_TEST_EXPECT(!file_list_rename(&list, file, TB_TEXT(".."), &reason));
    TB_TEST_EXPECT(
        !file_list_rename(&list, file, tb_text_from_cstr(list.entries[1].name), &reason));
    TB_TEST_EXPECT_STRING(reason, ==, "Another entry has that name.");
    TB_TEST_EXPECT(!file_list_rename(&list, 9999, TB_TEXT("x"), &reason));
    TB_TEST_EXPECT_STRING(list.entries[file].name, ==, "plan.md");

    TB_TEST_EXPECT(!file_list_move(&list, file, file, &reason));
    TB_TEST_EXPECT(!file_list_move(&list, folder, file, &reason));
    TB_TEST_EXPECT_STRING(reason, ==, "Only a folder takes what is dropped on it.");
    TB_TEST_EXPECT(!file_list_move(&list, file, 9999, &reason));
    TB_TEST_EXPECT(file_list_move(&list, file, folder, &reason));
    TB_TEST_EXPECT_UINT(list.count, ==, 199);
    TB_TEST_EXPECT_UINT(row_named(&list, "plan.md"), ==, SIZE_MAX);
    file_list_free(&list);
}

/* A directory of the disk is read, folders first; a rename and a move
 * happen on the disk; a path that is no directory is refused, and the list
 * stays as it was. */
TB_TEST(demo_file_list, a_directory_is_read_renamed_in_and_moved_within)
{
    char directory[FILE_PATH_SIZE] = {0};
    char path[FILE_PATH_SIZE] = {0};
    char buffer[64] = {0};
    file_list list = {0};
    tb_fs_info info = TB_ZERO;
    const char *reason = NULL;

    make_tree(directory, sizeof(directory));
    TB_TEST_REQUIRE(file_list_read(&list, directory, &reason));
    TB_TEST_REQUIRE_UINT(list.count, ==, 3);
    TB_TEST_EXPECT_STRING(list.entries[0].name, ==, "sub");
    TB_TEST_EXPECT(list.entries[0].directory);
    /* A capital does not come before every small letter. */
    TB_TEST_EXPECT_STRING(list.entries[1].name, ==, "Art.png");
    TB_TEST_EXPECT_STRING(list.entries[2].name, ==, "notes.txt");
    TB_TEST_EXPECT_UINT(list.entries[2].size, ==, 12);
    TB_TEST_EXPECT(list.entries[2].modified > 1700000000);
    TB_TEST_EXPECT(tb_text_equal(file_list_cell(&list, 1, FILE_COLUMN_SIZE, buffer, sizeof(buffer)),
                                 TB_TEXT("40 bytes")));
    TB_TEST_EXPECT_INT(file_list_compare(&list, 1, 2, FILE_COLUMN_SIZE), >, 0);
    TB_TEST_EXPECT(file_list_parent(&list, path, sizeof(path)));
    TB_TEST_EXPECT(file_list_path_of(&list, 0, path, sizeof(path)));
    TB_TEST_EXPECT(tb_str_ends_with(path, "sub"));

    TB_TEST_EXPECT(file_list_rename(&list, 2, TB_TEXT("renamed.txt"), &reason));
    join(directory, "renamed.txt", path, sizeof(path));
    TB_TEST_EXPECT_UINT(tb_fs_query(view_of(path), &info), ==, TB_FS_OK);
    join(directory, "notes.txt", path, sizeof(path));
    TB_TEST_EXPECT_UINT(tb_fs_query(view_of(path), &info), ==, TB_FS_NOT_FOUND);

    TB_TEST_EXPECT(file_list_move(&list, 2, 0, &reason));
    TB_TEST_EXPECT_UINT(list.count, ==, 2);
    join(directory, "sub/renamed.txt", path, sizeof(path));
    TB_TEST_EXPECT_UINT(tb_fs_query(view_of(path), &info), ==, TB_FS_OK);

    /* A file is no directory to read. */
    join(directory, "Art.png", path, sizeof(path));
    TB_TEST_EXPECT(!file_list_read(&list, path, &reason));
    TB_TEST_EXPECT_STRING(reason, ==, "There is no such folder.");
    TB_TEST_EXPECT_UINT(list.count, ==, 2);
    file_list_free(&list);
    remove_tree(directory);
}

/* ---------------------------------------------------------------------------
 * The window.
 * ------------------------------------------------------------------------- */

/* Ten thousand entries are shown by a handful of widgets in either view,
 * and the window at rest allocates nothing. */
TB_TEST(demo_file_browser, ten_thousand_entries_are_no_widget_each_in_either_view)
{
    gui_fixture fixture = {0};
    file_browser browser = TB_ZERO;

    gui_fixture_open(&fixture, 1.0f);
    gui_resize(&fixture, 1280, 720, 1.0f);
    file_browser_open(&browser, fixture.gui, ENTRIES);
    gui_update(&fixture);
    gui_update(&fixture);
    TB_TEST_EXPECT_UINT(tb_table_view_row_count(browser.table), ==, ENTRIES);
    TB_TEST_EXPECT_UINT(stats_of(&fixture).widgets, <, 40);
    const size_t list_commands = stats_of(&fixture).commands;
    TB_TEST_EXPECT_UINT(list_commands, <, 500);
    TB_TEST_EXPECT(
        tb_text_equal(tb_widget_text(browser.status), TB_TEXT("10000 of 10000 entries, 0 chosen")));
    size_t made = tb_memory_allocations_made();
    for (int32_t frame = 0; frame < 10; frame++)
    {
        gui_update(&fixture);
    }
    TB_TEST_EXPECT_UINT(tb_memory_allocations_made() - made, ==, 0);

    /* The grid, chosen by its segment: the same entries, as cells. */
    file_browser_set_view(&browser, FILE_VIEW_GRID);
    gui_update(&fixture);
    gui_update(&fixture);
    TB_TEST_EXPECT_UINT(tb_iconview_size(browser.grid), ==, ENTRIES);
    TB_TEST_EXPECT_UINT(tb_iconview_columns(browser.grid), >, 4);
    TB_TEST_EXPECT_UINT(stats_of(&fixture).commands, <, 500);
    TB_TEST_EXPECT_UINT(tb_segmented_current(browser.views), ==, FILE_VIEW_GRID);
    TB_TEST_EXPECT_FLOAT(tb_widget_rect(browser.grid).width, >, 1000.0f);
    made = tb_memory_allocations_made();
    for (int32_t frame = 0; frame < 10; frame++)
    {
        gui_update(&fixture);
    }
    TB_TEST_EXPECT_UINT(tb_memory_allocations_made() - made, ==, 0);
    file_browser_close(&browser);
    gui_fixture_close(&fixture);
}

/* The search shows the entries whose names hold what is typed, in the list
 * and in the grid alike; a name is edited in place, and one the list
 * refuses keeps the editor and says why. */
TB_TEST(demo_file_browser, entries_are_searched_and_renamed_in_place)
{
    gui_fixture fixture = {0};
    file_browser browser = TB_ZERO;
    size_t row = 0;
    size_t column = 0;

    gui_fixture_open(&fixture, 1.0f);
    gui_resize(&fixture, 1280, 720, 1.0f);
    file_browser_open(&browser, fixture.gui, ENTRIES);
    gui_update(&fixture);
    TB_TEST_REQUIRE(tb_widget_focus(browser.search));
    gui_type(&fixture, "TERRAIN");
    const size_t shown = tb_table_view_row_count(browser.table);
    TB_TEST_EXPECT_UINT(shown, >, 500);
    TB_TEST_EXPECT_UINT(shown, <, 1500);
    TB_TEST_EXPECT_UINT(tb_iconview_size(browser.grid), ==, shown);
    for (size_t position = 0; position < 40; position++)
    {
        const size_t entry = tb_table_view_row_at(browser.table, position);
        TB_TEST_EXPECT(tb_str_starts_with(browser.list.entries[entry].name, "terrain_"));
        TB_TEST_EXPECT_UINT(file_browser_grid_row(&browser, position), ==, entry);
    }
    gui_key(&fixture, TB_KEY_A, TB_MODIFIER_CONTROL);
    gui_key(&fixture, TB_KEY_BACKSPACE, 0);
    TB_TEST_EXPECT_UINT(tb_table_view_row_count(browser.table), ==, ENTRIES);

    const size_t last = ENTRIES - 1;
    TB_TEST_REQUIRE(tb_table_view_edit(browser.table, last, FILE_COLUMN_NAME));
    gui_update(&fixture);
    gui_key(&fixture, TB_KEY_A, TB_MODIFIER_CONTROL);
    gui_type(&fixture, "plan.md");
    gui_key(&fixture, TB_KEY_ENTER, 0);
    TB_TEST_EXPECT_STRING(browser.list.entries[last].name, ==, "plan.md");
    TB_TEST_EXPECT(tb_text_equal(tb_widget_text(browser.message), TB_TEXT("Renamed.")));

    TB_TEST_REQUIRE(tb_table_view_edit(browser.table, last, FILE_COLUMN_NAME));
    gui_update(&fixture);
    gui_key(&fixture, TB_KEY_A, TB_MODIFIER_CONTROL);
    gui_type(&fixture, "a/b");
    gui_key(&fixture, TB_KEY_ENTER, 0);
    TB_TEST_EXPECT_STRING(browser.list.entries[last].name, ==, "plan.md");
    TB_TEST_EXPECT(tb_table_view_editing(browser.table, &row, &column));
    TB_TEST_EXPECT(tb_text_equal(tb_widget_text(browser.message),
                                 TB_TEXT("A name has no slash, colon or line break.")));
    gui_key(&fixture, TB_KEY_ESCAPE, 0);
    /* A size is not edited. */
    TB_TEST_EXPECT(!tb_table_view_edit(browser.table, last, FILE_COLUMN_SIZE));
    file_browser_close(&browser);
    gui_fixture_close(&fixture);
}

/* In the grid, an entry dragged onto a folder moves into it, and one
 * dropped on a file stays, with the reason said. */
TB_TEST(demo_file_browser, an_entry_dragged_onto_a_folder_moves_into_it)
{
    gui_fixture fixture = {0};
    file_browser browser = TB_ZERO;

    gui_fixture_open(&fixture, 1.0f);
    gui_resize(&fixture, 1280, 720, 1.0f);
    file_browser_open(&browser, fixture.gui, 40);
    file_browser_set_view(&browser, FILE_VIEW_GRID);
    gui_update(&fixture);
    gui_update(&fixture);
    TB_TEST_REQUIRE(browser.list.entries[0].directory);
    const size_t file = browser.list.count - 1;
    char name[FILE_NAME_SIZE] = {0};
    memcpy(name, browser.list.entries[file].name, sizeof(name));
    const tb_vec2 from = gui_middle(tb_iconview_item_rect(browser.grid, file));
    const tb_vec2 onto_file = gui_middle(tb_iconview_item_rect(browser.grid, file - 1));
    const tb_vec2 onto_folder = gui_middle(tb_iconview_item_rect(browser.grid, 0));

    /* Onto another file: refused. */
    gui_move(&fixture, from.x, from.y);
    gui_press(&fixture, TB_MOUSE_BUTTON_LEFT);
    gui_move(&fixture, from.x - 20.0f, from.y);
    TB_TEST_EXPECT(tb_gui_dragging(fixture.gui) != NULL);
    gui_move(&fixture, onto_file.x, onto_file.y);
    gui_release(&fixture, TB_MOUSE_BUTTON_LEFT);
    TB_TEST_EXPECT_UINT(browser.list.count, ==, 40);
    TB_TEST_EXPECT(tb_text_equal(tb_widget_text(browser.message),
                                 TB_TEXT("Only a folder takes what is dropped on it.")));

    /* Onto the first folder: it leaves the list. */
    gui_move(&fixture, from.x, from.y);
    gui_press(&fixture, TB_MOUSE_BUTTON_LEFT);
    gui_move(&fixture, from.x - 20.0f, from.y);
    gui_move(&fixture, onto_folder.x, onto_folder.y);
    gui_release(&fixture, TB_MOUSE_BUTTON_LEFT);
    TB_TEST_EXPECT_UINT(browser.list.count, ==, 39);
    TB_TEST_EXPECT_UINT(row_named(&browser.list, name), ==, SIZE_MAX);
    TB_TEST_EXPECT_UINT(tb_iconview_size(browser.grid), ==, 39);
    TB_TEST_EXPECT(tb_str_starts_with(tb_widget_text(browser.message).bytes, "Moved "));
    file_browser_close(&browser);
    gui_fixture_close(&fixture);
}

/* The address goes to a directory of the disk; a folder activated is
 * entered, Up leaves it, and a path that is not there changes nothing. */
TB_TEST(demo_file_browser, folders_of_the_disk_are_entered_and_left)
{
    gui_fixture fixture = {0};
    file_browser browser = TB_ZERO;
    char directory[FILE_PATH_SIZE] = {0};
    char missing[FILE_PATH_SIZE] = {0};

    make_tree(directory, sizeof(directory));
    gui_fixture_open(&fixture, 1.0f);
    gui_resize(&fixture, 1280, 720, 1.0f);
    file_browser_open(&browser, fixture.gui, 100);
    gui_update(&fixture);
    /* Generated entries are on no disk: nothing is above them, and a
     * folder of theirs has nothing in it. */
    TB_TEST_EXPECT(!file_browser_up(&browser));
    TB_TEST_EXPECT(file_browser_activate(&browser, 0));
    TB_TEST_EXPECT_UINT(browser.list.count, ==, 100);
    TB_TEST_EXPECT(!file_browser_activate(&browser, 5000));

    /* A path in the address, then Enter there. */
    TB_TEST_REQUIRE(tb_var_set_text(browser.path, directory));
    TB_TEST_REQUIRE(tb_widget_focus(browser.address));
    gui_key(&fixture, TB_KEY_ENTER, 0);
    TB_TEST_REQUIRE_UINT(browser.list.count, ==, 3);
    TB_TEST_EXPECT_STRING(browser.list.path, ==, directory);
    TB_TEST_EXPECT_UINT(tb_table_view_row_count(browser.table), ==, 3);
    TB_TEST_EXPECT(
        tb_text_equal(tb_widget_text(browser.status), TB_TEXT("3 of 3 entries, 0 chosen")));

    /* A file activated is described; the folder is entered. */
    TB_TEST_EXPECT(file_browser_activate(&browser, 1));
    TB_TEST_EXPECT(
        tb_text_equal(tb_widget_text(browser.message), TB_TEXT("Art.png: Image, 40 bytes")));
    TB_TEST_EXPECT(file_browser_activate(&browser, 0));
    TB_TEST_EXPECT_UINT(browser.list.count, ==, 0);
    TB_TEST_EXPECT(tb_str_ends_with(browser.list.path, "sub"));
    TB_TEST_EXPECT(
        tb_text_equal(tb_var_get_text(browser.path), tb_text_from_cstr(browser.list.path)));
    /* Backspace in the list goes up. */
    TB_TEST_REQUIRE(tb_widget_focus(browser.table));
    gui_key(&fixture, TB_KEY_BACKSPACE, 0);
    TB_TEST_EXPECT_STRING(browser.list.path, ==, directory);
    TB_TEST_EXPECT_UINT(browser.list.count, ==, 3);

    join(directory, "nowhere", missing, sizeof(missing));
    TB_TEST_EXPECT(!file_browser_go(&browser, missing));
    TB_TEST_EXPECT_STRING(browser.list.path, ==, directory);
    TB_TEST_EXPECT(
        tb_text_equal(tb_widget_text(browser.message), TB_TEXT("There is no such folder.")));
    file_browser_close(&browser);
    gui_fixture_close(&fixture);
    remove_tree(directory);
}
