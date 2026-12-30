/* The settings application, the benchmark's settings application: its
 * preferences and their rules without a GUI, and its window built in a GUI
 * without a window and driven by fed events. Its pages are made from one
 * table of fields; an edit is checked; Apply, Cancel and Defaults answer
 * when they have something to do; what is applied changes the window and
 * is kept in a file. */
#include "../gui/gui_fixture.h"
#include "badger/test.h"

#include "settings_ui.h"

#include "badger/file.h"
#include "badger/path.h"
#include "badger/str.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

/* The rows of each page, by the preferences' table. */
static const size_t page_rows[PREFS_CATEGORY_COUNT] = {5, 3, 6, 4};

/* A file in the temporary directory, for one case. */
static void temp_path(const char *name, char *path, size_t capacity)
{
    char directory[400] = {0};
    size_t required = 0;

    TB_TEST_REQUIRE_UINT(tb_fs_get_location(TB_FS_TEMP, directory, sizeof(directory), &required),
                         ==, TB_FS_OK);
    TB_TEST_REQUIRE_UINT(tb_path_join(tb_fs_native_style(),
                                      TB_LITERAL(tb_path_view){directory, tb_str_length(directory)},
                                      TB_LITERAL(tb_path_view){name, tb_str_length(name)}, path,
                                      capacity, &required),
                         ==, TB_PATH_OK);
    (void)tb_fs_remove(TB_LITERAL(tb_path_view){path, tb_str_length(path)});
}

static void write_file(const char *path, const char *text)
{
    tb_stream file = {0};

    TB_TEST_REQUIRE_UINT(tb_stream_open_file(TB_LITERAL(tb_path_view){path, tb_str_length(path)},
                                             TB_FILE_WRITE | TB_FILE_CREATE | TB_FILE_TRUNCATE,
                                             NULL, &file),
                         ==, TB_FS_OK);
    TB_TEST_REQUIRE_UINT(tb_stream_write_all(&file, text, tb_str_length(text)), ==, TB_STREAM_OK);
    (void)tb_stream_close(&file);
}

/* ---------------------------------------------------------------------------
 * The preferences.
 * ------------------------------------------------------------------------- */

/* Every page has its fields, each with a name of its own, and the defaults
 * are within every field's range. */
TB_TEST(demo_prefs, the_table_names_every_field_once_and_the_defaults_fit)
{
    prefs values = TB_ZERO;
    const char *seen[32] = {0};
    size_t total = 0;

    prefs_defaults(&values);
    for (int32_t category = 0; category < PREFS_CATEGORY_COUNT; category++)
    {
        size_t count = 0;
        const tb_data_member *const fields = prefs_fields((prefs_category)category, &count);

        TB_TEST_EXPECT_UINT(count, ==, page_rows[category]);
        TB_TEST_EXPECT(prefs_category_name((prefs_category)category)[0] != '\0');
        for (size_t index = 0; index < count; index++)
        {
            tb_data_value value = {.kind = fields[index].kind};

            for (size_t before = 0; before < total; before++)
            {
                TB_TEST_EXPECT(!tb_str_equal(seen[before], fields[index].name));
            }
            TB_TEST_REQUIRE_UINT(total, <, sizeof(seen) / sizeof(seen[0]));
            seen[total] = fields[index].name;
            total++;
            TB_TEST_REQUIRE(tb_data_member_get(&fields[index], &values, 0, &value));
            TB_TEST_EXPECT(prefs_check(&fields[index], &value, NULL));
            /* The table's own word on it: its kind, its range, its choices. */
            TB_TEST_EXPECT_POINTER(tb_data_member_check(&fields[index], &value), ==, NULL);
            if (fields[index].kind == TB_DATA_KIND_INT)
            {
                TB_TEST_EXPECT((double)value.integer >= fields[index].minimum);
                TB_TEST_EXPECT((double)value.integer <= fields[index].maximum);
            }
            if (fields[index].kind == TB_DATA_KIND_FLOAT)
            {
                TB_TEST_EXPECT(value.number >= fields[index].minimum);
                TB_TEST_EXPECT(value.number <= fields[index].maximum);
            }
        }
    }
    TB_TEST_EXPECT_UINT(total, ==, 18);
    /* The pages are parts of one table, which is the file's. */
    size_t whole = 0;
    TB_TEST_EXPECT_POINTER(prefs_members(&whole), ==, prefs_fields(PREFS_GENERAL, &total));
    TB_TEST_EXPECT_UINT(whole, ==, 18);
    TB_TEST_EXPECT_UINT(tb_data_struct_check(prefs_members(&whole), whole, &values, NULL), ==,
                        TB_DATA_OK);
    size_t none = 9;
    TB_TEST_EXPECT_POINTER(prefs_fields(PREFS_CATEGORY_COUNT, &none), ==, NULL);
    TB_TEST_EXPECT_UINT(none, ==, 0);
    TB_TEST_EXPECT_STRING(prefs_category_name(PREFS_CATEGORY_COUNT), ==, "");
}

/* A name is 1 to 31 characters on one line; other fields have no rule
 * beyond their range. */
TB_TEST(demo_prefs, a_name_is_checked)
{
    size_t count = 0;
    const tb_data_member *const general = prefs_fields(PREFS_GENERAL, &count);
    tb_data_value value = {.kind = TB_DATA_KIND_STRING, .text = "Ada"};
    const char *reason = NULL;

    TB_TEST_REQUIRE_STRING(general[0].name, ==, "name");
    TB_TEST_EXPECT(prefs_check(&general[0], &value, &reason));
    value.text[0] = '\0';
    TB_TEST_EXPECT(!prefs_check(&general[0], &value, &reason));
    TB_TEST_EXPECT_STRING(reason, ==, "A name cannot be empty.");
    memset(value.text, 'x', 40);
    value.text[40] = '\0';
    TB_TEST_EXPECT(!prefs_check(&general[0], &value, &reason));
    TB_TEST_EXPECT_STRING(reason, ==, "A name is 31 characters at most.");
    memcpy(value.text, "a\nb", 4);
    TB_TEST_EXPECT(!prefs_check(&general[0], &value, &reason));
    /* A check box has nothing to check. */
    TB_TEST_EXPECT(prefs_check(&general[2], &value, NULL));
}

/* Preferences are saved to a file and loaded from it the same, by the
 * library's saving of a structure from its table; a file names only what
 * it changes, and one at fault is refused whole, with the member at fault,
 * its line and why. */
TB_TEST(demo_prefs, preferences_are_saved_and_loaded)
{
    prefs values = TB_ZERO;
    prefs back = TB_ZERO;
    prefs defaults = TB_ZERO;
    tb_data_struct_error error = TB_ZERO;
    char path[512] = {0};

    temp_path("badger-prefs-test.json", path, sizeof(path));
    prefs_defaults(&defaults);
    prefs_defaults(&values);
    TB_TEST_EXPECT(prefs_equal(&values, &defaults));
    TB_TEST_EXPECT_STRING(defaults.name, ==, "Player");
    TB_TEST_EXPECT_INT(defaults.tab_width, ==, 4);
    TB_TEST_EXPECT_FLOAT(defaults.master, ==, 0.8f);
    TB_TEST_EXPECT_FLOAT(defaults.accent.z, ==, 1.0f);
    memcpy(values.name, "Ada Lovelace", 13);
    values.language = 2;
    values.autosave = false;
    values.autosave_minutes = 30;
    values.look = 1;
    values.dark = false;
    values.accent = TB_LITERAL(tb_vec4){1.0f, 0.5f, 0.0f, 1.0f};
    values.wrap = 2;
    values.master = 0.25f;
    TB_TEST_EXPECT(!prefs_equal(&values, &defaults));

    /* A file that is not there is said to be, and changes nothing. */
    prefs_defaults(&back);
    TB_TEST_EXPECT_UINT(prefs_load(&back, path, &error), ==, TB_DATA_NOT_FOUND);
    TB_TEST_EXPECT(prefs_equal(&back, &defaults));
    TB_TEST_REQUIRE_UINT(prefs_save(&values, path, &error), ==, TB_DATA_OK);
    TB_TEST_REQUIRE_UINT(prefs_load(&back, path, &error), ==, TB_DATA_OK);
    TB_TEST_EXPECT(prefs_equal(&back, &values));
    TB_TEST_EXPECT_STRING(back.name, ==, "Ada Lovelace");
    TB_TEST_EXPECT_INT(back.wrap, ==, 2);
    TB_TEST_EXPECT_FLOAT(back.accent.y, ==, 0.5f);

    /* Only what it names; comments are passed over. */
    prefs_defaults(&back);
    write_file(path, "{\n  // mine\n  \"tab_width\": 8,\n  \"dark\": false,\n}\n");
    TB_TEST_REQUIRE_UINT(prefs_load(&back, path, &error), ==, TB_DATA_OK);
    TB_TEST_EXPECT_INT(back.tab_width, ==, 8);
    TB_TEST_EXPECT(!back.dark);
    TB_TEST_EXPECT_STRING(back.name, ==, "Player");

    static const struct
    {
        const char *text;
        tb_data_result result;
        size_t line;
        const char *member;
        const char *reason;
    } faults[] = {
        {"{\"tab_width\": 8,\n\"volume\": 3}", TB_DATA_INVALID, 2, "volume",
         "no member has this name"},
        {"{\"dark\": \"yes\"}", TB_DATA_INVALID, 1, "dark", "neither true nor false"},
        {"{\n\n\"tab_width\": \"many\"}", TB_DATA_INVALID, 3, "tab_width", "not a whole number"},
        {"{\"tab_width\": 99}", TB_DATA_INVALID, 1, "tab_width", "above its maximum"},
        {"{\"master\": 1.5}", TB_DATA_INVALID, 1, "master", "above its maximum"},
        {"{\"master\": -0.5}", TB_DATA_INVALID, 1, "master", "below its minimum"},
        {"{\"master\": \"loud\"}", TB_DATA_INVALID, 1, "master", "not a number"},
        {"{\"language\": \"Klingon\"}", TB_DATA_INVALID, 1, "language", "not one of its choices"},
        {"{\"accent\": \"orange\"}", TB_DATA_INVALID, 1, "accent", "not an array of its numbers"},
        {"{\"name\": \"\"}", TB_DATA_INVALID, 0, "name", "A name cannot be empty."},
        {"{\"name\": \"A name that is a good deal longer than a name may be\"}", TB_DATA_INVALID, 1,
         "name", "too long"},
        {"just words", TB_DATA_MALFORMED, 1, "", NULL},
    };
    for (size_t index = 0; index < sizeof(faults) / sizeof(faults[0]); index++)
    {
        TB_TEST_CONTEXT("%s", faults[index].text);
        write_file(path, faults[index].text);
        TB_TEST_EXPECT_UINT(prefs_load(&back, path, &error), ==, faults[index].result);
        TB_TEST_EXPECT_UINT(error.line, ==, faults[index].line);
        TB_TEST_EXPECT_STRING(error.member, ==, faults[index].member);
        if (faults[index].reason != NULL)
        {
            TB_TEST_EXPECT_STRING(error.reason, ==, faults[index].reason);
        }
        TB_TEST_EXPECT(error.message[0] != '\0');
        /* Refused whole: what it was is what it is. */
        TB_TEST_EXPECT_INT(back.tab_width, ==, 8);
    }
    (void)tb_fs_remove(TB_LITERAL(tb_path_view){path, tb_str_length(path)});
}

/* ---------------------------------------------------------------------------
 * The window.
 * ------------------------------------------------------------------------- */

/* Each page is the rows its table gives it, under its headings, and none
 * was written for the window; with nothing changed, no button but the
 * list answers. */
TB_TEST(demo_settings_app, pages_are_made_from_the_table)
{
    gui_fixture fixture = {0};
    settings_app app = TB_ZERO;

    gui_fixture_open(&fixture, 1.0f);
    settings_app_open(&app, fixture.gui, NULL);
    gui_update(&fixture);
    TB_TEST_EXPECT_UINT(tb_listbox_size(app.pages), ==, PREFS_CATEGORY_COUNT);
    TB_TEST_EXPECT(tb_listbox_selected(app.pages, PREFS_GENERAL));
    TB_TEST_EXPECT(!settings_app_dirty(&app));
    TB_TEST_EXPECT(!tb_widget_enabled(app.apply));
    TB_TEST_EXPECT(!tb_widget_enabled(app.cancel));
    TB_TEST_EXPECT(!tb_widget_enabled(app.defaults));
    for (int32_t page = 0; page < PREFS_CATEGORY_COUNT; page++)
    {
        settings_app_show_page(&app, (prefs_category)page);
        gui_update(&fixture);
        TB_TEST_EXPECT_UINT(tb_inspector_row_count(app.inspector), ==, page_rows[page]);
        TB_TEST_EXPECT(tb_listbox_selected(app.pages, (size_t)page));
    }
    /* A click on the list's second row shows the second page. */
    const tb_canvas_rect list = tb_widget_rect(app.pages);
    float second = list.y;
    while (second < list.y + list.height && tb_listbox_nearest(app.pages, second) != 1)
    {
        second += 2.0f;
    }
    gui_click(&fixture, TB_LITERAL(tb_vec2){list.x + 40.0f, second + 4.0f});
    TB_TEST_EXPECT_INT(app.page, ==, PREFS_APPEARANCE);
    TB_TEST_EXPECT_UINT(tb_inspector_row_count(app.inspector), ==, page_rows[PREFS_APPEARANCE]);
    settings_app_close(&app);
    gui_fixture_close(&fixture);
}

/* A field edited makes the window differ from what is applied: Apply and
 * Cancel answer. A value its rule refuses is put back, and the window says
 * why. Cancel shows what is applied again. */
TB_TEST(demo_settings_app, an_edit_is_checked_and_can_be_cancelled)
{
    gui_fixture fixture = {0};
    settings_app app = TB_ZERO;

    gui_fixture_open(&fixture, 1.0f);
    settings_app_open(&app, fixture.gui, NULL);
    gui_update(&fixture);
    const tb_widget name = tb_inspector_editor(app.inspector, 0);
    TB_TEST_REQUIRE(tb_widget_focus(name));
    gui_key(&fixture, TB_KEY_A, TB_MODIFIER_CONTROL);
    gui_type(&fixture, "Ada");
    gui_key(&fixture, TB_KEY_ENTER, 0);
    TB_TEST_EXPECT_STRING(app.edited.name, ==, "Ada");
    TB_TEST_EXPECT_STRING(app.applied.name, ==, "Player");
    TB_TEST_EXPECT(settings_app_dirty(&app));
    TB_TEST_EXPECT(tb_widget_enabled(app.apply));
    TB_TEST_EXPECT(tb_widget_enabled(app.cancel));
    TB_TEST_EXPECT(tb_widget_enabled(app.defaults));

    /* Emptied: refused, and said. */
    gui_key(&fixture, TB_KEY_A, TB_MODIFIER_CONTROL);
    gui_key(&fixture, TB_KEY_BACKSPACE, 0);
    gui_key(&fixture, TB_KEY_ENTER, 0);
    TB_TEST_EXPECT_STRING(app.edited.name, ==, "Ada");
    TB_TEST_EXPECT(tb_text_equal(tb_widget_text(app.message), TB_TEXT("A name cannot be empty.")));

    /* A check box, by its own click. */
    TB_TEST_REQUIRE(tb_widget_invoke(tb_inspector_editor(app.inspector, 2)));
    TB_TEST_EXPECT(!app.edited.autosave);

    TB_TEST_REQUIRE(tb_widget_invoke(app.cancel));
    TB_TEST_EXPECT_STRING(app.edited.name, ==, "Player");
    TB_TEST_EXPECT(app.edited.autosave);
    TB_TEST_EXPECT(!settings_app_dirty(&app));
    TB_TEST_EXPECT(!tb_widget_enabled(app.apply));
    TB_TEST_EXPECT(tb_text_equal(tb_widget_text(name), TB_TEXT("Player")));
    settings_app_close(&app);
    gui_fixture_close(&fixture);
}

/* Apply puts the edits in force: the window takes the look and the
 * appearance chosen. Defaults shows the defaults, and Apply brings them
 * back. */
TB_TEST(demo_settings_app, what_is_applied_changes_the_window)
{
    gui_fixture fixture = {0};
    settings_app app = TB_ZERO;

    gui_fixture_open(&fixture, 1.0f);
    settings_app_open(&app, fixture.gui, NULL);
    gui_update(&fixture);
    TB_TEST_EXPECT_INT(tb_gui_appearance_of(fixture.gui), ==, TB_GUI_APPEARANCE_DARK);
    TB_TEST_EXPECT_STRING(tb_gui_look_of(fixture.gui)->name, ==, "badger");

    settings_app_show_page(&app, PREFS_APPEARANCE);
    gui_update(&fixture);
    /* Its second row: Dark, a check box. */
    TB_TEST_REQUIRE(tb_widget_invoke(tb_inspector_editor(app.inspector, 1)));
    TB_TEST_EXPECT(!app.edited.dark);
    app.edited.look = 1;
    /* Not until it is applied. */
    TB_TEST_EXPECT_INT(tb_gui_appearance_of(fixture.gui), ==, TB_GUI_APPEARANCE_DARK);
    TB_TEST_REQUIRE(tb_widget_invoke(app.apply));
    gui_update(&fixture);
    TB_TEST_EXPECT_INT(tb_gui_appearance_of(fixture.gui), ==, TB_GUI_APPEARANCE_LIGHT);
    TB_TEST_EXPECT_STRING(tb_gui_look_of(fixture.gui)->name, ==, "solarized");
    TB_TEST_EXPECT(!settings_app_dirty(&app));
    TB_TEST_EXPECT(tb_text_equal(tb_widget_text(app.message), TB_TEXT("Applied.")));
    /* The page is still its rows, in the new look. */
    TB_TEST_EXPECT_UINT(tb_inspector_row_count(app.inspector), ==, page_rows[PREFS_APPEARANCE]);

    TB_TEST_REQUIRE(tb_widget_invoke(app.defaults));
    TB_TEST_EXPECT(app.edited.dark);
    TB_TEST_EXPECT(settings_app_dirty(&app));
    TB_TEST_EXPECT(!tb_widget_enabled(app.defaults));
    TB_TEST_REQUIRE(tb_widget_invoke(app.apply));
    TB_TEST_EXPECT_INT(tb_gui_appearance_of(fixture.gui), ==, TB_GUI_APPEARANCE_DARK);
    TB_TEST_EXPECT_STRING(tb_gui_look_of(fixture.gui)->name, ==, "badger");
    settings_app_close(&app);
    gui_fixture_close(&fixture);
}

/* What is applied is kept in a file and read the next time; a file at
 * fault is said, and the defaults stand. */
TB_TEST(demo_settings_app, preferences_are_kept_between_runs)
{
    gui_fixture fixture = {0};
    settings_app app = TB_ZERO;
    settings_app again = TB_ZERO;
    char path[512] = {0};

    temp_path("badger-settings-test.json", path, sizeof(path));
    gui_fixture_open(&fixture, 1.0f);
    settings_app_open(&app, fixture.gui, path);
    gui_update(&fixture);
    app.edited.tab_width = 2;
    app.edited.dark = false;
    TB_TEST_EXPECT(settings_app_apply(&app));
    settings_app_close(&app);
    gui_fixture_close(&fixture);

    gui_fixture_open(&fixture, 1.0f);
    settings_app_open(&again, fixture.gui, path);
    gui_update(&fixture);
    TB_TEST_EXPECT_INT(again.applied.tab_width, ==, 2);
    TB_TEST_EXPECT(!again.applied.dark);
    TB_TEST_EXPECT(!settings_app_dirty(&again));
    TB_TEST_EXPECT_INT(tb_gui_appearance_of(fixture.gui), ==, TB_GUI_APPEARANCE_LIGHT);
    settings_app_close(&again);
    gui_fixture_close(&fixture);

    write_file(path, "{\"tab_width\": 2,\n \"volume\": 11}\n");
    again = TB_LITERAL(settings_app) TB_ZERO;
    gui_fixture_open(&fixture, 1.0f);
    settings_app_open(&again, fixture.gui, path);
    gui_update(&fixture);
    TB_TEST_EXPECT_INT(again.applied.tab_width, ==, 4);
    TB_TEST_EXPECT(tb_text_equal(tb_widget_text(again.message),
                                 TB_TEXT("The preferences file, line 2: volume: no member has "
                                         "this name.")));
    settings_app_close(&again);
    gui_fixture_close(&fixture);
    (void)tb_fs_remove(TB_LITERAL(tb_path_view){path, tb_str_length(path)});
}
