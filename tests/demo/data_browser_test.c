/* The data browser, the benchmark's data management application: its
 * records and their rules without a GUI, and its window built in a GUI
 * without a window and driven by fed events. A hundred thousand records
 * are no widget each; they sort, filter, edit in place with validation,
 * and go to a file and back. */
#include "../gui/gui_fixture.h"
#include "badger/test.h"

#include "data_browser_ui.h"

#include "badger/memory.h"
#include "badger/str.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define RECORDS ((size_t)100000)

static tb_gui_stats stats_of(const gui_fixture *fixture)
{
    tb_gui_stats stats = {0};

    tb_gui_stats_of(fixture->gui, &stats);
    return stats;
}

/* ---------------------------------------------------------------------------
 * The records.
 * ------------------------------------------------------------------------- */

/* The same seed makes the same records, each with an id of its own and
 * fields within their rules. */
TB_TEST(demo_data_store, records_are_generated_the_same_for_a_seed)
{
    data_store first = {0};
    data_store second = {0};
    char buffer[32] = {0};

    data_store_generate(&first, 500, 7);
    data_store_generate(&second, 500, 7);
    TB_TEST_REQUIRE_UINT(first.count, ==, 500);
    for (size_t row = 0; row < first.count; row++)
    {
        TB_TEST_EXPECT_UINT(first.records[row].id, ==, row + 1);
        TB_TEST_EXPECT_STRING(first.records[row].name, ==, second.records[row].name);
        TB_TEST_EXPECT(first.records[row].quantity >= 0);
        TB_TEST_EXPECT(first.records[row].price >= 0.0);
        TB_TEST_EXPECT(data_category_name(first.records[row].category)[0] != '\0');
    }
    TB_TEST_EXPECT(tb_text_equal(data_store_cell(&first, 0, DATA_COLUMN_ID, buffer, sizeof(buffer)),
                                 TB_TEXT("1")));
    TB_TEST_EXPECT_UINT(
        data_store_cell(&first, 9999, DATA_COLUMN_ID, buffer, sizeof(buffer)).length, ==, 0);
    TB_TEST_EXPECT_STRING(data_column_name(DATA_COLUMN_PRICE), ==, "Price");
    TB_TEST_EXPECT_STRING(data_column_name(DATA_COLUMN_COUNT), ==, "");
    TB_TEST_EXPECT_STRING(data_category_name(99), ==, "");
    data_store_free(&first);
    data_store_free(&second);
}

/* Each field takes what its rule allows and refuses the rest with a reason,
 * leaving the record as it was. */
TB_TEST(demo_data_store, a_field_takes_what_its_rule_allows)
{
    data_store store = {0};
    const char *reason = NULL;

    data_store_generate(&store, 3, 1);
    TB_TEST_EXPECT(data_store_set(&store, 0, DATA_COLUMN_NAME, TB_TEXT("  Steel gear  "), &reason));
    TB_TEST_EXPECT_STRING(store.records[0].name, ==, "Steel gear");
    TB_TEST_EXPECT(!data_store_set(&store, 0, DATA_COLUMN_NAME, TB_TEXT("   "), &reason));
    TB_TEST_EXPECT_STRING(reason, ==, "A name cannot be empty.");
    TB_TEST_EXPECT(!data_store_set(&store, 0, DATA_COLUMN_NAME,
                                   TB_TEXT("a name that is far too long to keep"), &reason));
    TB_TEST_EXPECT(!data_store_set(&store, 0, DATA_COLUMN_NAME, TB_TEXT("a,b"), &reason));
    TB_TEST_EXPECT_STRING(store.records[0].name, ==, "Steel gear");

    TB_TEST_EXPECT(data_store_set(&store, 0, DATA_COLUMN_QUANTITY, TB_TEXT("250"), &reason));
    TB_TEST_EXPECT_INT(store.records[0].quantity, ==, 250);
    TB_TEST_EXPECT(!data_store_set(&store, 0, DATA_COLUMN_QUANTITY, TB_TEXT("2.5"), &reason));
    TB_TEST_EXPECT(!data_store_set(&store, 0, DATA_COLUMN_QUANTITY, TB_TEXT("-4"), &reason));
    TB_TEST_EXPECT(!data_store_set(&store, 0, DATA_COLUMN_QUANTITY, TB_TEXT("many"), &reason));
    TB_TEST_EXPECT(!data_store_set(&store, 0, DATA_COLUMN_QUANTITY, TB_TEXT("9999999"), &reason));
    TB_TEST_EXPECT(
        !data_store_set(&store, 0, DATA_COLUMN_QUANTITY, TB_TEXT("12345678901"), &reason));
    TB_TEST_EXPECT_INT(store.records[0].quantity, ==, 250);

    TB_TEST_EXPECT(data_store_set(&store, 0, DATA_COLUMN_PRICE, TB_TEXT("12.50"), &reason));
    TB_TEST_EXPECT_FLOAT_NEAR(store.records[0].price, 12.5, 1e-9);
    TB_TEST_EXPECT(!data_store_set(&store, 0, DATA_COLUMN_PRICE, TB_TEXT("12.5.1"), &reason));
    TB_TEST_EXPECT(!data_store_set(&store, 0, DATA_COLUMN_PRICE, TB_TEXT(""), &reason));

    TB_TEST_EXPECT(data_store_set(&store, 0, DATA_COLUMN_CATEGORY, TB_TEXT("Spring"), &reason));
    TB_TEST_EXPECT_STRING(data_category_name(store.records[0].category), ==, "Spring");
    TB_TEST_EXPECT(!data_store_set(&store, 0, DATA_COLUMN_CATEGORY, TB_TEXT("Sprocket"), &reason));
    TB_TEST_EXPECT_STRING(reason, ==, "That is not one of the categories.");
    TB_TEST_EXPECT(!data_store_set(&store, 0, DATA_COLUMN_ID, TB_TEXT("9"), &reason));
    TB_TEST_EXPECT(!data_store_set(&store, 99, DATA_COLUMN_NAME, TB_TEXT("x"), &reason));
    TB_TEST_EXPECT(!data_store_set(&store, 0, DATA_COLUMN_COUNT, TB_TEXT("x"), NULL));
    data_store_free(&store);
}

/* Rows are ordered by numbers as numbers and by text as text; added with a
 * new id; and removed in any order. */
TB_TEST(demo_data_store, rows_are_ordered_added_and_removed)
{
    data_store store = {0};

    data_store_generate(&store, 10, 3);
    TB_TEST_REQUIRE(data_store_set(&store, 0, DATA_COLUMN_QUANTITY, TB_TEXT("9"), NULL));
    TB_TEST_REQUIRE(data_store_set(&store, 1, DATA_COLUMN_QUANTITY, TB_TEXT("10"), NULL));
    TB_TEST_REQUIRE(data_store_set(&store, 0, DATA_COLUMN_NAME, TB_TEXT("Bolt"), NULL));
    TB_TEST_REQUIRE(data_store_set(&store, 1, DATA_COLUMN_NAME, TB_TEXT("Axle"), NULL));
    TB_TEST_EXPECT_INT(data_store_compare(&store, 0, 1, DATA_COLUMN_QUANTITY), <, 0);
    TB_TEST_EXPECT_INT(data_store_compare(&store, 0, 1, DATA_COLUMN_NAME), >, 0);
    TB_TEST_EXPECT_INT(data_store_compare(&store, 0, 1, DATA_COLUMN_ID), <, 0);
    TB_TEST_EXPECT_INT(data_store_compare(&store, 2, 2, DATA_COLUMN_PRICE), ==, 0);
    TB_TEST_EXPECT_INT(data_store_compare(&store, 0, 1, DATA_COLUMN_COUNT), ==, 0);

    const size_t added = data_store_add(&store);
    TB_TEST_EXPECT_UINT(added, ==, 10);
    TB_TEST_EXPECT_UINT(store.records[added].id, ==, 11);
    const size_t gone[] = {3, 0, 3, 99};
    TB_TEST_EXPECT_UINT(data_store_remove(&store, gone, 4), ==, 2);
    TB_TEST_EXPECT_UINT(store.count, ==, 9);
    TB_TEST_EXPECT_UINT(store.records[0].id, ==, 2);
    TB_TEST_EXPECT_UINT(store.records[2].id, ==, 5);
    TB_TEST_EXPECT_UINT(data_store_remove(&store, gone, 0), ==, 0);
    /* An id is never given twice. */
    TB_TEST_EXPECT_UINT(store.records[data_store_add(&store)].id, ==, 12);
    data_store_free(&store);
}

/* The records go to comma-separated text and come back the same; text that
 * breaks a rule is refused with its line, and nothing is replaced. */
TB_TEST(demo_data_store, records_are_exported_and_imported)
{
    data_store store = {0};
    data_store back = {0};
    tb_stream sink = {0};
    size_t length = 0;
    size_t line = 0;
    const char *reason = NULL;

    data_store_generate(&store, 200, 11);
    tb_stream_open_buffer(NULL, &sink);
    TB_TEST_REQUIRE(data_store_export(&store, &sink));
    const unsigned char *const bytes = tb_stream_buffer_bytes(&sink, &length);
    TB_TEST_REQUIRE(
        data_store_import(&back, tb_text_make((const char *)bytes, length), &line, &reason));
    TB_TEST_REQUIRE_UINT(back.count, ==, store.count);
    for (size_t row = 0; row < store.count; row++)
    {
        TB_TEST_EXPECT_UINT(back.records[row].id, ==, store.records[row].id);
        TB_TEST_EXPECT_STRING(back.records[row].name, ==, store.records[row].name);
        TB_TEST_EXPECT_INT(back.records[row].category, ==, store.records[row].category);
        TB_TEST_EXPECT_INT(back.records[row].quantity, ==, store.records[row].quantity);
        TB_TEST_EXPECT_FLOAT_NEAR(back.records[row].price, store.records[row].price, 0.006);
    }
    /* The next id is past every one read. */
    TB_TEST_EXPECT_UINT(back.records[data_store_add(&back)].id, ==, 201);
    (void)tb_stream_close(&sink);

    static const char bad[] = "id,name,category,quantity,price\n"
                              "1,Bolt,Fastener,5,1.00\n"
                              "\n"
                              "2,Nut,Fastener,lots,0.10\n";
    TB_TEST_EXPECT(!data_store_import(&back, TB_TEXT(bad), &line, &reason));
    TB_TEST_EXPECT_UINT(line, ==, 4);
    TB_TEST_EXPECT_STRING(reason, ==, "A quantity is a whole number from 0 to 1,000,000.");
    TB_TEST_EXPECT_UINT(back.count, ==, 201);
    TB_TEST_EXPECT(
        !data_store_import(&back, TB_TEXT("h\nx,Bolt,Fastener,5,1.00\n"), &line, &reason));
    TB_TEST_EXPECT(
        !data_store_import(&back, TB_TEXT("h\n1,Bolt,Fastener,5,1.00,extra\n"), &line, &reason));
    TB_TEST_EXPECT(!data_store_import(&back, TB_TEXT("h\n1,Bolt\n"), NULL, NULL));
    /* Lines that end as Windows ends them are read the same. */
    TB_TEST_EXPECT(
        data_store_import(&back, TB_TEXT("h\r\n7,Bolt,Fastener,5,1.00\r\n"), &line, &reason));
    TB_TEST_EXPECT_UINT(back.count, ==, 1);
    TB_TEST_EXPECT_UINT(back.records[0].id, ==, 7);
    data_store_free(&store);
    data_store_free(&back);
}

/* ---------------------------------------------------------------------------
 * The window.
 * ------------------------------------------------------------------------- */

/* A hundred thousand records are shown by a handful of widgets and a
 * window's worth of commands, and the window at rest allocates nothing. */
TB_TEST(demo_data_browser, a_hundred_thousand_records_are_no_widget_each)
{
    gui_fixture fixture = {0};
    data_browser browser = TB_ZERO;

    gui_fixture_open(&fixture, 1.0f);
    data_browser_open(&browser, fixture.gui, RECORDS);
    gui_update(&fixture);
    gui_update(&fixture);
    TB_TEST_EXPECT_UINT(tb_table_view_row_count(browser.table), ==, RECORDS);
    TB_TEST_EXPECT_UINT(stats_of(&fixture).widgets, <, 40);
    TB_TEST_EXPECT_UINT(stats_of(&fixture).commands, <, 400);
    TB_TEST_EXPECT(
        tb_text_equal(tb_widget_text(browser.status), TB_TEXT("100000 of 100000 rows, 0 chosen")));
    const size_t made = tb_memory_allocations_made();
    for (int32_t frame = 0; frame < 10; frame++)
    {
        gui_update(&fixture);
    }
    TB_TEST_EXPECT_UINT(tb_memory_allocations_made() - made, ==, 0);
    /* It is laid out for any size of window. */
    gui_resize(&fixture, 1600, 400, 1.0f);
    gui_update(&fixture);
    TB_TEST_EXPECT_FLOAT_NEAR(tb_widget_rect(browser.table).width, 1600.0f, 1.0);
    TB_TEST_EXPECT_FLOAT(tb_widget_rect(browser.table).height, <, 400.0f);
    data_browser_close(&browser);
    gui_fixture_close(&fixture);
}

/* A click on a heading sorts every record by it, and another the other
 * way; the search field shows only the rows that hold what is typed. */
TB_TEST(demo_data_browser, records_are_sorted_by_a_heading_and_filtered_by_the_search)
{
    gui_fixture fixture = {0};
    data_browser browser = TB_ZERO;

    gui_fixture_open(&fixture, 1.0f);
    data_browser_open(&browser, fixture.gui, 20000);
    gui_update(&fixture);
    /* The Price heading is over the last column: 90 + 260 + 140 + 110
     * units from the table's left, and some. */
    const tb_canvas_rect table = tb_widget_rect(browser.table);
    const tb_vec2 price_heading = {table.x + 600.0f + 40.0f, table.y + 8.0f};
    gui_click(&fixture, price_heading);
    bool descending = true;
    TB_TEST_EXPECT_UINT(tb_table_view_sort_column(browser.table, &descending), ==,
                        DATA_COLUMN_PRICE);
    TB_TEST_EXPECT(!descending);
    double before = -1.0;
    for (size_t position = 0; position < 200; position++)
    {
        const double price =
            browser.store.records[tb_table_view_row_at(browser.table, position)].price;
        TB_TEST_EXPECT(price >= before);
        before = price;
    }
    gui_click(&fixture, price_heading);
    (void)tb_table_view_sort_column(browser.table, &descending);
    TB_TEST_EXPECT(descending);
    TB_TEST_EXPECT(browser.store.records[tb_table_view_row_at(browser.table, 0)].price >=
                   browser.store.records[tb_table_view_row_at(browser.table, 19999)].price);
    TB_TEST_EXPECT(tb_str_find(tb_widget_text(browser.message).bytes, 0, TB_STR_END, "Price") !=
                   TB_STR_NOT_FOUND);

    /* Typed in the search field: fewer rows, each holding the text. */
    TB_TEST_REQUIRE(tb_widget_focus(browser.search));
    gui_type(&fixture, "brass gear");
    const size_t shown = tb_table_view_row_count(browser.table);
    TB_TEST_EXPECT_UINT(shown, >, 0);
    TB_TEST_EXPECT_UINT(shown, <, 2000);
    for (size_t position = 0; position < shown && position < 50; position++)
    {
        const data_record *const record =
            &browser.store.records[tb_table_view_row_at(browser.table, position)];
        TB_TEST_EXPECT(tb_str_starts_with(record->name, "Brass Gear"));
    }
    /* Cleared, every row is back, still sorted. */
    gui_key(&fixture, TB_KEY_A, TB_MODIFIER_CONTROL);
    gui_key(&fixture, TB_KEY_BACKSPACE, 0);
    TB_TEST_EXPECT_UINT(tb_table_view_row_count(browser.table), ==, 20000);
    data_browser_close(&browser);
    gui_fixture_close(&fixture);
}

/* A cell edited in place changes the record when the field's rule allows
 * the text, and is refused with the rule when it does not. */
TB_TEST(demo_data_browser, a_cell_is_edited_in_place_and_checked)
{
    gui_fixture fixture = {0};
    data_browser browser = TB_ZERO;
    size_t row = 0;
    size_t column = 0;

    gui_fixture_open(&fixture, 1.0f);
    data_browser_open(&browser, fixture.gui, 1000);
    gui_update(&fixture);
    TB_TEST_REQUIRE(tb_table_view_edit(browser.table, 4, DATA_COLUMN_QUANTITY));
    gui_update(&fixture);
    gui_key(&fixture, TB_KEY_A, TB_MODIFIER_CONTROL);
    gui_type(&fixture, "777");
    gui_key(&fixture, TB_KEY_ENTER, 0);
    TB_TEST_EXPECT_INT(browser.store.records[4].quantity, ==, 777);
    TB_TEST_EXPECT(!tb_table_view_editing(browser.table, &row, &column));
    TB_TEST_EXPECT(tb_text_equal(tb_widget_text(browser.message), TB_TEXT("Saved.")));

    /* Not a number: refused, the editor stays, and the window says why. */
    TB_TEST_REQUIRE(tb_table_view_edit(browser.table, 4, DATA_COLUMN_QUANTITY));
    gui_update(&fixture);
    gui_key(&fixture, TB_KEY_A, TB_MODIFIER_CONTROL);
    gui_type(&fixture, "plenty");
    gui_key(&fixture, TB_KEY_ENTER, 0);
    TB_TEST_EXPECT_INT(browser.store.records[4].quantity, ==, 777);
    TB_TEST_EXPECT(tb_table_view_editing(browser.table, &row, &column));
    TB_TEST_EXPECT(tb_text_equal(tb_widget_text(browser.message),
                                 TB_TEXT("A quantity is a whole number from 0 to 1,000,000.")));
    gui_key(&fixture, TB_KEY_ESCAPE, 0);
    TB_TEST_EXPECT(!tb_table_view_editing(browser.table, &row, &column));
    /* An id is not edited at all. */
    TB_TEST_EXPECT(!tb_table_view_edit(browser.table, 4, DATA_COLUMN_ID));
    data_browser_close(&browser);
    gui_fixture_close(&fixture);
}

/* Rows are added and deleted, and the records go to a file and come back. */
TB_TEST(demo_data_browser, rows_are_added_deleted_exported_and_imported)
{
    gui_fixture fixture = {0};
    data_browser browser = TB_ZERO;

    gui_fixture_open(&fixture, 1.0f);
    data_browser_open(&browser, fixture.gui, 300);
    gui_update(&fixture);
    data_browser_add(&browser);
    gui_update(&fixture);
    TB_TEST_EXPECT_UINT(browser.store.count, ==, 301);
    TB_TEST_EXPECT(tb_table_view_selected(browser.table, 300));
    TB_TEST_EXPECT_UINT(tb_table_view_active(browser.table), ==, 300);

    /* Nothing chosen, nothing deleted. */
    tb_table_view_clear_selection(browser.table);
    TB_TEST_EXPECT_UINT(data_browser_delete_selected(&browser), ==, 0);
    TB_TEST_REQUIRE(tb_table_view_select(browser.table, 0, true));
    TB_TEST_REQUIRE(tb_table_view_select(browser.table, 7, true));
    TB_TEST_EXPECT_UINT(data_browser_delete_selected(&browser), ==, 2);
    TB_TEST_EXPECT_UINT(browser.store.count, ==, 299);
    TB_TEST_EXPECT_UINT(browser.store.records[0].id, ==, 2);
    TB_TEST_EXPECT_UINT(tb_table_view_selection(browser.table, NULL, 0), ==, 0);
    TB_TEST_EXPECT_UINT(tb_table_view_row_count(browser.table), ==, 299);

    /* Without a place of the user's, it says so and writes nothing. */
    TB_TEST_EXPECT(!data_browser_export(&browser));
    TB_TEST_EXPECT(!data_browser_import(&browser));
    /* To a file in the temporary directory, and back. */
    char directory[300] = {0};
    size_t required = 0;
    TB_TEST_REQUIRE_UINT(tb_fs_get_location(TB_FS_TEMP, directory, sizeof(directory), &required),
                         ==, TB_FS_OK);
    TB_TEST_REQUIRE_UINT(tb_path_join(tb_fs_native_style(),
                                      TB_LITERAL(tb_path_view){directory, tb_str_length(directory)},
                                      TB_LITERAL(tb_path_view){"badger-data-browser-test.csv", 28},
                                      browser.path, sizeof(browser.path), &required),
                         ==, TB_PATH_OK);
    TB_TEST_REQUIRE(data_browser_export(&browser));
    TB_TEST_REQUIRE(tb_table_view_select(browser.table, 1, true));
    TB_TEST_EXPECT_UINT(data_browser_delete_selected(&browser), ==, 1);
    TB_TEST_EXPECT_UINT(browser.store.count, ==, 298);
    TB_TEST_REQUIRE(data_browser_import(&browser));
    TB_TEST_EXPECT_UINT(browser.store.count, ==, 299);
    TB_TEST_EXPECT_UINT(tb_table_view_row_count(browser.table), ==, 299);
    (void)tb_fs_remove(TB_LITERAL(tb_path_view){browser.path, tb_str_length(browser.path)});
    data_browser_close(&browser);
    gui_fixture_close(&fixture);
}
