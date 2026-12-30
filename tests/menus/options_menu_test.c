/* The options menu over a screen of a layout file: Apply gives the settings
 * the changes and saves the player's file; Revert and Defaults; Back with
 * changes waiting asks whether to keep them; the status line; the displays
 * named; and the switch hidden without a renderer that presents. */
#include "badger/engine_settings.h"
#include "badger/file.h"
#include "badger/fmt.h"
#include "badger/fs.h"
#include "badger/options_menu.h"
#include "badger/path.h"
#include "badger/str.h"

#include "../gui/gui_fixture.h"
#include "badger/test.h"

#include <stdint.h>
#include <string.h>

/* Bytes of a path the tests make. */
#define PATH_CAPACITY 4096

/* A screen as an options file lays it out: the field of view bound to its
 * setting, deferred; a monitor's list; the switch; the status line; and the
 * bar's buttons, by their commands. */
static const char options_layout[] =
    "{\"format\": \"badger-gui\", \"version\": 1,"
    " \"variables\": [{\"name\": \"fov\", \"type\": \"float\","
    "   \"setting\": \"graphics.field_of_view\", \"deferred\": true}],"
    " \"root\": {\"kind\": \"frame\", \"name\": \"options\", \"grid\": {\"row\": 0}, \"children\": "
    "["
    "  {\"kind\": \"frame\", \"name\": \"panel\", \"grid\": {\"row\": 0}, \"children\": ["
    "   {\"kind\": \"notebook\", \"name\": \"tabs\", \"grid\": {\"row\": 0}, \"properties\": "
    "{\"tabs\": \"Display\\nGraphics\"},"
    "    \"children\": ["
    "     {\"kind\": \"frame\", \"name\": \"display\", \"children\": ["
    "      {\"kind\": \"combobox\", \"name\": \"monitor\", \"grid\": {\"row\": 0}, \"properties\": "
    "{\"values\": \"Any\"}}]},"
    "     {\"kind\": \"frame\", \"name\": \"graphics\", \"children\": ["
    "      {\"kind\": \"spinbox\", \"name\": \"fov\", \"grid\": {\"row\": 0},"
    "       \"properties\": {\"variable\": \"fov\", \"from\": 60, \"to\": 120}},"
    "      {\"kind\": \"button\", \"name\": \"switch_renderer\","
    "       \"properties\": {\"command\": \"switch_renderer\"}, \"grid\": {\"row\": 1}}]}]},"
    "   {\"kind\": \"frame\", \"name\": \"bar\", \"grid\": {\"row\": 1}, \"children\": ["
    "    {\"kind\": \"label\", \"name\": \"status\"},"
    "    {\"kind\": \"button\", \"name\": \"apply\", \"properties\": {\"command\": "
    "\"apply_options\"},"
    "     \"grid\": {\"column\": 1}},"
    "    {\"kind\": \"button\", \"name\": \"revert\", \"properties\": {\"command\": "
    "\"revert_options\"},"
    "     \"grid\": {\"column\": 2}},"
    "    {\"kind\": \"button\", \"name\": \"defaults\","
    "     \"properties\": {\"command\": \"default_options\"}, \"grid\": {\"column\": 3}}]}]}]}}";

typedef struct options_case
{
    gui_fixture fixture;
    tb_settings *settings;
    tb_engine_settings engine;
    tb_widget screen;
    tb_options_menu *menu;
    char root[PATH_CAPACITY];
    char player[PATH_CAPACITY];
    int closed;
    char traced[256];
} options_case;

static void on_closed(void *user)
{
    ((options_case *)user)->closed++;
}

static void on_trace(void *user, const char *what)
{
    options_case *const made = user;

    (void)tb_fmt_buffer(made->traced, sizeof(made->traced), "%s", what);
}

static void open_case(options_case *made, const tb_display *displays, size_t display_count)
{
    tb_gui_file_error error = {0};
    size_t required = 0;

    gui_fixture_open(&made->fixture, 1.0f);
    made->settings = tb_settings_create();
    tb_engine_settings_add(made->settings, &(tb_engine_settings_options){.developer = true},
                           &made->engine);
    tb_gui_set_settings(made->fixture.gui, made->settings);
    TB_TEST_REQUIRE_UINT(tb_fs_temp_directory((tb_path_view){0}, made->root, sizeof(made->root)),
                         ==, TB_FS_OK);
    TB_TEST_REQUIRE_UINT(tb_path_join(tb_fs_native_style(),
                                      (tb_path_view){made->root, tb_str_length(made->root)},
                                      (tb_path_view){"settings.cfg", 12}, made->player,
                                      sizeof(made->player), &required),
                         ==, TB_PATH_OK);
    /* Made before its screen, as a menu whose commands the file names is. */
    const tb_options_menu_desc desc = {.settings = made->settings,
                                       .engine = &made->engine,
                                       .player_path = made->player,
                                       .displays = displays,
                                       .display_count = display_count,
                                       .closed = on_closed,
                                       .trace = on_trace,
                                       .user = made};
    made->menu = tb_options_menu_create(made->fixture.gui, &desc);
    TB_TEST_REQUIRE_UINT(tb_gui_load(tb_gui_root(made->fixture.gui), options_layout,
                                     sizeof(options_layout) - 1, "options.json", &made->screen,
                                     &error),
                         ==, TB_GUI_FILE_OK);
    tb_options_menu_set_screen(made->menu, made->screen);
    gui_update(&made->fixture);
}

static void close_case(options_case *made)
{
    tb_options_menu_destroy(made->menu);
    gui_fixture_close(&made->fixture);
    tb_settings_destroy(made->settings);
    (void)tb_fs_remove((tb_path_view){made->player, tb_str_length(made->player)});
    (void)tb_fs_remove((tb_path_view){made->root, tb_str_length(made->root)});
}

static tb_widget find(options_case *made, const char *path)
{
    return tb_widget_find(made->screen, path);
}

static tb_var fov_of(options_case *made)
{
    return tb_gui_find_var(made->fixture.gui, "fov");
}

/* The message dialog shown, if any: a child of the root. */
static tb_widget dialog_of(options_case *made)
{
    for (tb_widget child = tb_widget_first_child(tb_gui_root(made->fixture.gui));
         tb_widget_alive(child); child = tb_widget_next_sibling(child))
    {
        if (tb_widget_class_of(child) == tb_message_box_class())
        {
            return child;
        }
    }
    return TB_WIDGET_NONE;
}

/* The button of a text under a widget, searched through its descendants. */
static tb_widget button_under(tb_widget parent, const char *text)
{
    for (tb_widget child = tb_widget_first_child(parent); tb_widget_alive(child);
         child = tb_widget_next_sibling(child))
    {
        if (tb_widget_class_of(child) == tb_button_class() &&
            tb_text_equal(tb_widget_text(child), tb_text_from_cstr(text)))
        {
            return child;
        }
        const tb_widget found = button_under(child, text);
        if (tb_widget_alive(found))
        {
            return found;
        }
    }
    return TB_WIDGET_NONE;
}

/* Answer the dialog shown with its button of a text. */
static void answer(options_case *made, const char *text)
{
    const tb_widget dialog = dialog_of(made);

    TB_TEST_REQUIRE(tb_widget_alive(dialog));
    const tb_widget button = button_under(dialog, text);
    TB_TEST_CONTEXT("the dialog's button %s", text);
    TB_TEST_REQUIRE(tb_widget_invoke(button));
    tb_test_context_clear();
    gui_update(&made->fixture);
}

/* A change waits, the status line says so; Apply gives it to the setting
 * and saves the player's file; Revert and Defaults put the widgets back. */
TB_TEST(menus_options, apply_revert_and_defaults)
{
    options_case made = {0};
    open_case(&made, NULL, 0);

    TB_TEST_EXPECT(tb_text_equal(tb_widget_text(find(&made, "panel/bar/status")), TB_TEXT("")));
    TB_TEST_REQUIRE(tb_var_set_float(fov_of(&made), 100.0));
    tb_options_menu_update(made.menu);
    TB_TEST_EXPECT(tb_text_equal(tb_widget_text(find(&made, "panel/bar/status")),
                                 TB_TEXT("Changes not applied")));
    TB_TEST_REQUIRE(tb_widget_invoke(find(&made, "panel/bar/apply")));
    TB_TEST_EXPECT_STRING(made.traced, ==, "options applied");
    TB_TEST_EXPECT_FLOAT(tb_setting_number(made.engine.graphics.field_of_view), ==, 100.0);
    tb_fs_buffer saved = {0};
    TB_TEST_EXPECT_UINT(tb_fs_read_file((tb_path_view){made.player, tb_str_length(made.player)},
                                        NULL, SIZE_MAX, &saved),
                        ==, TB_FS_OK);
    tb_fs_buffer_free(&saved);
    tb_options_menu_update(made.menu);
    TB_TEST_EXPECT(tb_text_equal(tb_widget_text(find(&made, "panel/bar/status")), TB_TEXT("")));

    TB_TEST_REQUIRE(tb_var_set_float(fov_of(&made), 70.0));
    TB_TEST_REQUIRE(tb_widget_invoke(find(&made, "panel/bar/revert")));
    TB_TEST_EXPECT_STRING(made.traced, ==, "options reverted");
    TB_TEST_EXPECT_FLOAT(tb_var_get_float(fov_of(&made)), ==, 100.0);
    TB_TEST_REQUIRE(tb_widget_invoke(find(&made, "panel/bar/defaults")));
    TB_TEST_EXPECT_STRING(made.traced, ==, "options set to their defaults");
    TB_TEST_EXPECT(tb_var_pending(fov_of(&made)));
    /* Without a renderer, there is nothing to switch to. */
    TB_TEST_EXPECT(!tb_widget_visible(find(&made, "panel/tabs/graphics/switch_renderer")));
    TB_TEST_EXPECT(!tb_options_menu_switch_renderer(made.menu));
    close_case(&made);
}

/* Back with nothing waiting goes at once; with a change waiting it asks:
 * Cancel stays, No reverts and goes, Yes applies and goes. Back from the
 * GUI's navigation does the same. */
TB_TEST(menus_options, back_asks_to_keep_changes)
{
    options_case made = {0};
    open_case(&made, NULL, 0);

    tb_options_menu_back(made.menu);
    TB_TEST_EXPECT_INT(made.closed, ==, 1);

    TB_TEST_REQUIRE(tb_var_set_float(fov_of(&made), 80.0));
    tb_options_menu_back(made.menu);
    TB_TEST_EXPECT_INT(made.closed, ==, 1);
    answer(&made, "Cancel");
    TB_TEST_EXPECT_INT(made.closed, ==, 1);
    TB_TEST_EXPECT(tb_var_pending(fov_of(&made)));

    tb_options_menu_back(made.menu);
    answer(&made, "No");
    TB_TEST_EXPECT_INT(made.closed, ==, 2);
    TB_TEST_EXPECT(!tb_var_pending(fov_of(&made)));
    TB_TEST_EXPECT_FLOAT(tb_setting_number(made.engine.graphics.field_of_view), !=, 80.0);

    TB_TEST_REQUIRE(tb_var_set_float(fov_of(&made), 85.0));
    TB_TEST_REQUIRE(tb_widget_focus(find(&made, "panel/tabs/display/monitor")));
    /* Back from a widget of the screen reaches the screen, and asks. */
    tb_gui_feed_navigation(made.fixture.gui, TB_GUI_NAV_BACK);
    gui_update(&made.fixture);
    answer(&made, "Yes");
    TB_TEST_EXPECT_INT(made.closed, ==, 3);
    TB_TEST_EXPECT_FLOAT(tb_setting_number(made.engine.graphics.field_of_view), ==, 85.0);
    close_case(&made);
}

/* The displays are named in the monitor's list, by number, the primary
 * marked, one without a name as a display. */
TB_TEST(menus_options, the_displays_are_named)
{
    tb_display displays[2] = {{.primary = true}, {.primary = false}};
    (void)tb_fmt_buffer(displays[1].name, sizeof(displays[1].name), "Side");
    options_case made = {0};
    open_case(&made, displays, 2);

    tb_gui_value values = {0};
    TB_TEST_REQUIRE(tb_widget_get(find(&made, "panel/tabs/display/monitor"), "values", &values));
    TB_TEST_EXPECT(tb_text_equal(values.text, TB_TEXT("1: Display (primary)\n2: Side")));
    close_case(&made);
}
