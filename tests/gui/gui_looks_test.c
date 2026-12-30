/* Looks: the registry of them, the engine's three, a GUI drawn by one in
 * each appearance, its palette's colors changed and its fonts kept, a
 * look of a game's own, the look the engine's settings name, and the
 * engine's looks reached with no GUI. */
#include "badger/test.h"
#include "gui_fixture.h"

#include "badger/engine_settings.h"
#include "badger/settings.h"
#include "badger/str.h"

/* The mean of a color's red, green and blue. */
static float brightness(tb_vec4 color)
{
    return (color.x + color.y + color.z) / 3.0f;
}

/* The engine's looks are registered when a GUI is made, and found by name. */
TB_TEST(gui_looks, the_engines_looks_are_registered)
{
    gui_fixture fixture = {0};
    gui_fixture_open(&fixture, 1.0f);

    TB_TEST_EXPECT_UINT(tb_gui_look_count(fixture.gui), ==, 3);
    TB_TEST_REQUIRE(tb_gui_find_look(fixture.gui, "badger") != NULL);
    TB_TEST_REQUIRE(tb_gui_find_look(fixture.gui, "solarized") != NULL);
    TB_TEST_REQUIRE(tb_gui_find_look(fixture.gui, "classic") != NULL);
    TB_TEST_EXPECT(tb_gui_find_look(fixture.gui, "none") == NULL);
    TB_TEST_EXPECT_STRING(tb_gui_look_at(fixture.gui, 0)->name, ==, TB_GUI_DEFAULT_LOOK);
    TB_TEST_EXPECT_STRING(tb_gui_find_look(fixture.gui, "solarized")->title, ==, "Solarized");
    TB_TEST_EXPECT(tb_gui_look_at(fixture.gui, 3) == NULL);
    /* A GUI given a palette is drawn by it, and by no look. */
    TB_TEST_EXPECT(tb_gui_look_of(fixture.gui) == NULL);
    TB_TEST_EXPECT(!tb_gui_set_appearance(fixture.gui, TB_GUI_APPEARANCE_DARK));
    /* The palette's appearance is what it is drawn in: the fixture's is
     * dark, and a palette given after a light look is too (#722). */
    TB_TEST_EXPECT_UINT(tb_gui_appearance_of(fixture.gui), ==, TB_GUI_APPEARANCE_DARK);
    const tb_ui_theme dark = *tb_gui_theme(fixture.gui);
    TB_TEST_REQUIRE(tb_gui_set_look(fixture.gui, TB_GUI_DEFAULT_LOOK, TB_GUI_APPEARANCE_LIGHT));
    tb_gui_set_theme(fixture.gui, &dark);
    TB_TEST_EXPECT_UINT(tb_gui_appearance_of(fixture.gui), ==, TB_GUI_APPEARANCE_DARK);
    tb_gui *const plain = tb_gui_create(TB_TEMPORARY_ZERO(tb_gui_options));
    TB_TEST_EXPECT_UINT(tb_gui_appearance_of(plain), ==, TB_GUI_APPEARANCE_DARK);
    tb_gui_destroy(plain);
    TB_TEST_EXPECT_STRING(tb_gui_appearance_name(TB_GUI_APPEARANCE_LIGHT), ==, "light");
    TB_TEST_EXPECT_STRING(tb_gui_appearance_name(TB_GUI_APPEARANCE_DARK), ==, "dark");
    TB_TEST_EXPECT_STRING(tb_gui_appearance_name(TB_GUI_APPEARANCE_COUNT), ==, "unknown");
    gui_fixture_close(&fixture);
}

/* Every look has a light appearance of dark text on light grounds and a
 * dark one of light text on dark grounds, and keeps the GUI's fonts. */
TB_TEST(gui_looks, every_look_is_light_and_dark)
{
    gui_fixture fixture = {0};
    gui_fixture_open(&fixture, 1.0f);
    const tb_font *const font = tb_gui_theme(fixture.gui)->fonts[TB_UI_FONT_REGULAR];
    const float size = tb_gui_theme(fixture.gui)->font_size;

    for (size_t index = 0; index < tb_gui_look_count(fixture.gui); index++)
    {
        const tb_gui_look *const look = tb_gui_look_at(fixture.gui, index);
        TB_TEST_CONTEXT("%s", look->name);
        TB_TEST_REQUIRE(tb_gui_set_look(fixture.gui, look->name, TB_GUI_APPEARANCE_LIGHT));
        const tb_ui_theme light = *tb_gui_theme(fixture.gui);
        TB_TEST_EXPECT(tb_gui_look_of(fixture.gui) == look);
        TB_TEST_EXPECT_UINT(tb_gui_appearance_of(fixture.gui), ==, TB_GUI_APPEARANCE_LIGHT);
        TB_TEST_EXPECT(brightness(light.colors[TB_UI_COLOR_WINDOW]) >
                       brightness(light.colors[TB_UI_COLOR_TEXT]));

        TB_TEST_REQUIRE(tb_gui_set_appearance(fixture.gui, TB_GUI_APPEARANCE_DARK));
        const tb_ui_theme dark = *tb_gui_theme(fixture.gui);
        TB_TEST_EXPECT(tb_gui_look_of(fixture.gui) == look);
        TB_TEST_EXPECT_UINT(tb_gui_appearance_of(fixture.gui), ==, TB_GUI_APPEARANCE_DARK);
        TB_TEST_EXPECT(brightness(dark.colors[TB_UI_COLOR_WINDOW]) <
                       brightness(dark.colors[TB_UI_COLOR_TEXT]));
        /* The text reads on its ground in both. */
        TB_TEST_EXPECT(brightness(light.colors[TB_UI_COLOR_WINDOW]) -
                           brightness(light.colors[TB_UI_COLOR_TEXT]) >
                       0.4f);
        TB_TEST_EXPECT(brightness(dark.colors[TB_UI_COLOR_TEXT]) -
                           brightness(dark.colors[TB_UI_COLOR_WINDOW]) >
                       0.4f);
        TB_TEST_EXPECT(dark.fonts[TB_UI_FONT_REGULAR] == font);
        TB_TEST_EXPECT_FLOAT(dark.font_size, ==, size);
    }
    /* A look of no such name, or an appearance of no such kind, changes
     * nothing. */
    const tb_gui_look *const before = tb_gui_look_of(fixture.gui);
    TB_TEST_EXPECT(!tb_gui_set_look(fixture.gui, "none", TB_GUI_APPEARANCE_LIGHT));
    TB_TEST_EXPECT(!tb_gui_set_look(fixture.gui, "badger", TB_GUI_APPEARANCE_COUNT));
    TB_TEST_EXPECT(tb_gui_look_of(fixture.gui) == before);
    gui_fixture_close(&fixture);
}

/* A look's styles are the GUI's default theme: widgets made before and
 * after are drawn by it, and a theme given the GUI still comes first. */
TB_TEST(gui_looks, a_look_restyles_the_widgets_that_exist)
{
    gui_fixture fixture = {0};
    gui_fixture_open(&fixture, 1.0f);
    const tb_widget root = tb_gui_root(fixture.gui);
    const tb_widget button = tb_button(root, TB_TEMPORARY(tb_button_desc, .text = "Apply"));
    const tb_widget accent = tb_button(root, TB_TEMPORARY(tb_button_desc, .text = "Apply"));
    tb_theme *const own = tb_theme_create();
    const tb_vec4 red = {1.0f, 0.0f, 0.0f, 1.0f};

    tb_widget_set_style(accent, "Accent.Button");
    TB_TEST_REQUIRE(tb_grid(button, NULL));
    TB_TEST_REQUIRE(tb_grid(accent, TB_TEMPORARY(tb_grid_options, .row = 1)));
    gui_update(&fixture);
    const float classic_width = tb_widget_rect(button).width;

    TB_TEST_REQUIRE(tb_gui_set_look(fixture.gui, "badger", TB_GUI_APPEARANCE_LIGHT));
    gui_update(&fixture);
    const tb_vec4 light = tb_style_of(button)->background;
    /* The look's padding lays the widgets out again. */
    TB_TEST_EXPECT(tb_widget_rect(button).width > classic_width);
    /* A light button is white, and the accent button is the accent. */
    TB_TEST_EXPECT_FLOAT_NEAR(brightness(light), 1.0f, 1e-3f);
    TB_TEST_EXPECT(tb_style_of(accent)->background.z > tb_style_of(accent)->background.x);
    TB_TEST_REQUIRE(tb_gui_set_appearance(fixture.gui, TB_GUI_APPEARANCE_DARK));
    gui_update(&fixture);
    TB_TEST_EXPECT(brightness(tb_style_of(button)->background) < 0.5f);
    /* A theme of the caller's is nearer than the look's. */
    TB_TEST_REQUIRE(tb_theme_set_color(own, "Button", "background", 0, red));
    tb_gui_set_style_theme(fixture.gui, own);
    gui_update(&fixture);
    TB_TEST_EXPECT_FLOAT(tb_style_of(button)->background.x, ==, 1.0f);
    TB_TEST_EXPECT_FLOAT(tb_style_of(button)->background.y, ==, 0.0f);
    tb_gui_set_style_theme(fixture.gui, NULL);
    /* A palette given ends the look. */
    const tb_ui_theme palette = *tb_gui_theme(fixture.gui);
    tb_gui_set_theme(fixture.gui, &palette);
    TB_TEST_EXPECT(tb_gui_look_of(fixture.gui) == NULL);
    tb_theme_destroy(own);
    gui_fixture_close(&fixture);
}

static void plum_palette(tb_gui_appearance appearance, tb_ui_theme *palette)
{
    const float ground = appearance == TB_GUI_APPEARANCE_DARK ? 0.1f : 0.9f;

    palette->colors[TB_UI_COLOR_WINDOW] = TB_LITERAL(tb_vec4){ground, 0.0f, ground, 1.0f};
    palette->colors[TB_UI_COLOR_TEXT] =
        TB_LITERAL(tb_vec4){1.0f - ground, 1.0f - ground, 1.0f - ground, 1.0f};
}

static void plum_styles(tb_theme *theme, const tb_ui_theme *palette, tb_gui_appearance appearance)
{
    (void)appearance;
    tb_theme_fill_tool(theme, palette);
    (void)tb_theme_set_number(theme, "Button", "radius", 0, 11.0f);
}

/* A game registers a look of its own, once, and draws by it. */
TB_TEST(gui_looks, a_game_registers_a_look_of_its_own)
{
    static const tb_gui_look plum = {.name = "plum",
                                     .title = "Plum",
                                     .version = 1,
                                     .palette = plum_palette,
                                     .styles = plum_styles};
    gui_fixture fixture = {0};
    gui_fixture_open(&fixture, 1.0f);
    const tb_widget button =
        tb_button(tb_gui_root(fixture.gui), TB_TEMPORARY(tb_button_desc, .text = "Go"));

    TB_TEST_REQUIRE(tb_gui_register_look(fixture.gui, &plum));
    TB_TEST_EXPECT(!tb_gui_register_look(fixture.gui, &plum));
    TB_TEST_EXPECT_UINT(tb_gui_look_count(fixture.gui), ==, 4);
    TB_TEST_REQUIRE(tb_gui_set_look(fixture.gui, "plum", TB_GUI_APPEARANCE_DARK));
    TB_TEST_EXPECT_FLOAT(tb_gui_theme(fixture.gui)->colors[TB_UI_COLOR_WINDOW].x, ==, 0.1f);
    TB_TEST_EXPECT_FLOAT(tb_style_of(button)->radius, ==, 11.0f);
    TB_TEST_REQUIRE(tb_gui_set_appearance(fixture.gui, TB_GUI_APPEARANCE_LIGHT));
    TB_TEST_EXPECT_FLOAT(tb_gui_theme(fixture.gui)->colors[TB_UI_COLOR_WINDOW].x, ==, 0.9f);
    gui_fixture_close(&fixture);
}

/* A GUI follows the look and the appearance the engine's settings name, a
 * change of either as it is made; it is told nothing new while they stay,
 * and a look its registry lacks is the engine's own, chosen once rather
 * than again on every call. */
TB_TEST(gui_looks, the_settings_choose_the_look_and_the_appearance)
{
    gui_fixture fixture = {0};
    gui_fixture_open(&fixture, 1.0f);
    tb_settings *const settings = tb_settings_create();
    tb_engine_settings engine = TB_ZERO;
    tb_engine_settings_add(settings, TB_TEMPORARY_ZERO(tb_engine_settings_options), &engine);

    /* No choice made: the engine's look, dark (decision 0034). */
    TB_TEST_EXPECT(tb_gui_follow_look_settings(fixture.gui, &engine));
    TB_TEST_EXPECT_STRING(tb_gui_look_of(fixture.gui)->name, ==, TB_GUI_DEFAULT_LOOK);
    TB_TEST_EXPECT_UINT(tb_gui_appearance_of(fixture.gui), ==, TB_GUI_APPEARANCE_DARK);
    TB_TEST_EXPECT(!tb_gui_follow_look_settings(fixture.gui, &engine));

    TB_TEST_REQUIRE_INT(tb_setting_set_text(engine.user_interface.look, "solarized"), ==,
                        TB_SETTING_OK);
    TB_TEST_REQUIRE_INT(
        tb_setting_set_choice(engine.user_interface.appearance, (size_t)TB_GUI_APPEARANCE_LIGHT),
        ==, TB_SETTING_OK);
    TB_TEST_EXPECT(tb_gui_follow_look_settings(fixture.gui, &engine));
    TB_TEST_EXPECT_STRING(tb_gui_look_of(fixture.gui)->name, ==, "solarized");
    TB_TEST_EXPECT_UINT(tb_gui_appearance_of(fixture.gui), ==, TB_GUI_APPEARANCE_LIGHT);
    TB_TEST_EXPECT(!tb_gui_follow_look_settings(fixture.gui, &engine));

    TB_TEST_REQUIRE_INT(tb_setting_set_text(engine.user_interface.look, "another_programs"), ==,
                        TB_SETTING_OK);
    TB_TEST_EXPECT(tb_gui_follow_look_settings(fixture.gui, &engine));
    TB_TEST_EXPECT_STRING(tb_gui_look_of(fixture.gui)->name, ==, TB_GUI_DEFAULT_LOOK);
    TB_TEST_EXPECT_UINT(tb_gui_appearance_of(fixture.gui), ==, TB_GUI_APPEARANCE_LIGHT);
    TB_TEST_EXPECT(!tb_gui_follow_look_settings(fixture.gui, &engine));

    tb_settings_destroy(settings);
    gui_fixture_close(&fixture);
}

/* The engine's looks are found with no GUI, the same ones every GUI
 * registers, and only they: a program's own is a GUI's alone. */
TB_TEST(gui_looks, the_engines_looks_are_found_without_a_gui)
{
    gui_fixture fixture = {0};
    static const char *const names[] = {"badger", "solarized", "classic"};

    for (size_t index = 0; index < 3; index++)
    {
        const tb_gui_look *const look = tb_gui_engine_look(names[index]);
        TB_TEST_CONTEXT("%s", names[index]);
        TB_TEST_REQUIRE(look != NULL);
        TB_TEST_EXPECT_STRING(look->name, ==, names[index]);
        TB_TEST_EXPECT(look->palette != NULL && look->styles != NULL);
    }
    tb_test_context_clear();
    TB_TEST_EXPECT(tb_gui_engine_look("a game's own") == NULL);
    TB_TEST_EXPECT(tb_gui_engine_look("") == NULL);

    gui_fixture_open(&fixture, 1.0f);
    for (size_t index = 0; index < 3; index++)
    {
        TB_TEST_EXPECT(tb_gui_find_look(fixture.gui, names[index]) ==
                       tb_gui_engine_look(names[index]));
    }
    gui_fixture_close(&fixture);
}
