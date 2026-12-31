/* What a GUI's registries give is taken back: a kind once no widget of it
 * is left, and a look unless the GUI is drawn by it. It is what a native
 * module does when it is unloaded, so that the GUI holds no address of
 * code that is gone (module/module_kit_test.c). */
#include "badger/test.h"
#include "gui_fixture.h"

#include "badger/str.h"

/* A kind of this file's own: its widgets destroy themselves when they are
 * pressed, and try to take their kind out as they do. */
static tb_gui_registry_result result_while_pressed;
static size_t widgets_while_pressed;

static tb_vec2 tile_measure(tb_widget widget, const void *data)
{
    (void)widget;
    (void)data;
    return TB_LITERAL(tb_vec2){40.0f, 40.0f};
}

static bool tile_event(tb_widget widget, void *data, const tb_gui_event *event);

static const tb_widget_class tile_kind = {.name = "tile",
                                          .mouse_filter = TB_GUI_MOUSE_STOP,
                                          .measure = tile_measure,
                                          .event = tile_event};

static bool tile_event(tb_widget widget, void *data, const tb_gui_event *event)
{
    (void)data;
    if (event->kind != TB_GUI_EVENT_PRESS)
    {
        return false;
    }
    tb_widget_destroy(widget);
    widgets_while_pressed = tb_gui_class_widget_count(widget.gui, &tile_kind);
    result_while_pressed = tb_gui_unregister_class(widget.gui, tile_kind.name);
    return true;
}

/* A kind registered is taken out again, and its name is free. While a
 * widget of it exists it is refused, with the registry as it was: the GUI
 * calls a kind's functions for each widget of it. */
TB_TEST(gui_registry, a_kind_is_taken_out_once_no_widget_of_it_is_left)
{
    gui_fixture fixture = {0};
    gui_fixture_open(&fixture, 1.0f);
    const size_t engine = tb_gui_class_count(fixture.gui);
    const tb_widget_class *const last = tb_gui_class_at(fixture.gui, engine - 1);

    TB_TEST_EXPECT_UINT(tb_gui_unregister_class(fixture.gui, "tile"), ==,
                        TB_GUI_REGISTRY_NOT_FOUND);
    TB_TEST_REQUIRE(tb_gui_register_class(fixture.gui, &tile_kind));
    TB_TEST_REQUIRE(tb_gui_register_class(fixture.gui, gui_box_class()));
    TB_TEST_EXPECT_UINT(tb_gui_class_widget_count(fixture.gui, &tile_kind), ==, 0);
    const tb_widget first = tb_widget_create(tb_gui_root(fixture.gui), &tile_kind);
    const tb_widget second = tb_widget_create(first, &tile_kind);
    TB_TEST_EXPECT_UINT(tb_gui_class_widget_count(fixture.gui, &tile_kind), ==, 2);
    TB_TEST_EXPECT_UINT(tb_gui_class_widget_count(fixture.gui, gui_box_class()), ==, 0);

    TB_TEST_EXPECT_UINT(tb_gui_unregister_class(fixture.gui, "tile"), ==, TB_GUI_REGISTRY_IN_USE);
    TB_TEST_EXPECT_POINTER(tb_gui_find_class(fixture.gui, "tile"), ==, &tile_kind);
    TB_TEST_EXPECT_UINT(tb_gui_class_count(fixture.gui), ==, engine + 2);
    tb_widget_destroy(second);
    TB_TEST_EXPECT_UINT(tb_gui_unregister_class(fixture.gui, "tile"), ==, TB_GUI_REGISTRY_IN_USE);
    tb_widget_destroy(first);
    TB_TEST_EXPECT_UINT(tb_gui_class_widget_count(fixture.gui, &tile_kind), ==, 0);

    TB_TEST_EXPECT_UINT(tb_gui_unregister_class(fixture.gui, "tile"), ==, TB_GUI_REGISTRY_OK);
    TB_TEST_EXPECT_POINTER(tb_gui_find_class(fixture.gui, "tile"), ==, NULL);
    TB_TEST_EXPECT_UINT(tb_gui_unregister_class(fixture.gui, "tile"), ==,
                        TB_GUI_REGISTRY_NOT_FOUND);
    /* The others are in the order they were registered in. */
    TB_TEST_EXPECT_UINT(tb_gui_class_count(fixture.gui), ==, engine + 1);
    TB_TEST_EXPECT_POINTER(tb_gui_class_at(fixture.gui, engine - 1), ==, last);
    TB_TEST_EXPECT_POINTER(tb_gui_class_at(fixture.gui, engine), ==, gui_box_class());
    /* And the kind is registered again, as a module loaded again does. */
    TB_TEST_EXPECT(tb_gui_register_class(fixture.gui, &tile_kind));
    TB_TEST_EXPECT_POINTER(tb_gui_class_at(fixture.gui, engine + 1), ==, &tile_kind);
    gui_update(&fixture);
    gui_fixture_close(&fixture);
}

/* A widget destroyed by an event it was given is released when the events
 * end, by its kind's `destroy`: until then it is counted, and its kind is
 * refused. */
TB_TEST(gui_registry, a_widget_destroyed_during_events_keeps_its_kind_until_they_end)
{
    gui_fixture fixture = {0};
    gui_fixture_open(&fixture, 1.0f);
    TB_TEST_REQUIRE(tb_gui_register_class(fixture.gui, &tile_kind));
    const tb_widget tile = tb_widget_create(tb_gui_root(fixture.gui), &tile_kind);
    TB_TEST_REQUIRE(tb_grid(tile, NULL));
    gui_update(&fixture);

    result_while_pressed = TB_GUI_REGISTRY_OK;
    widgets_while_pressed = 0;
    gui_click(&fixture, TB_LITERAL(tb_vec2){20.0f, 20.0f});
    gui_update(&fixture);
    TB_TEST_EXPECT(!tb_widget_alive(tile));
    TB_TEST_EXPECT_UINT(widgets_while_pressed, ==, 1);
    TB_TEST_EXPECT_UINT(result_while_pressed, ==, TB_GUI_REGISTRY_IN_USE);
    /* The events over, it is released, and its kind goes. */
    TB_TEST_EXPECT_UINT(tb_gui_class_widget_count(fixture.gui, &tile_kind), ==, 0);
    TB_TEST_EXPECT_UINT(tb_gui_unregister_class(fixture.gui, "tile"), ==, TB_GUI_REGISTRY_OK);
    gui_fixture_close(&fixture);
}

/* One of the engine's kinds may be taken out too: a layout file no longer
 * finds it by its name, and code still makes widgets of it by its address. */
TB_TEST(gui_registry, an_engine_kind_taken_out_is_not_found_by_name)
{
    static const char layout[] =
        "{\"format\": \"badger-gui\", \"version\": 1, \"root\": {\"kind\": \"separator\"}}";
    gui_fixture fixture = {0};
    gui_fixture_open(&fixture, 1.0f);
    tb_widget made = {0};
    tb_gui_file_error error = TB_ZERO;

    TB_TEST_REQUIRE_UINT(
        tb_gui_load(tb_gui_root(fixture.gui), layout, sizeof(layout) - 1, NULL, &made, &error), ==,
        TB_GUI_FILE_OK);
    TB_TEST_EXPECT_UINT(tb_gui_unregister_class(fixture.gui, "separator"), ==,
                        TB_GUI_REGISTRY_IN_USE);
    tb_widget_destroy(made);
    TB_TEST_EXPECT_UINT(tb_gui_unregister_class(fixture.gui, "separator"), ==, TB_GUI_REGISTRY_OK);
    TB_TEST_EXPECT_UINT(
        tb_gui_load(tb_gui_root(fixture.gui), layout, sizeof(layout) - 1, NULL, &made, &error), ==,
        TB_GUI_FILE_INVALID);
    TB_TEST_EXPECT(tb_str_find(error.reason, 0, TB_STR_END, "unknown kind") != TB_STR_NOT_FOUND);
    gui_fixture_close(&fixture);
}

static void plum_palette(tb_gui_appearance appearance, tb_ui_theme *palette)
{
    const float ground = appearance == TB_GUI_APPEARANCE_DARK ? 0.1f : 0.9f;

    palette->colors[TB_UI_COLOR_WINDOW] = TB_LITERAL(tb_vec4){ground, 0.0f, ground, 1.0f};
}

static void plum_styles(tb_theme *theme, const tb_ui_theme *palette, tb_gui_appearance appearance)
{
    (void)appearance;
    tb_theme_fill_tool(theme, palette);
    (void)tb_theme_set_number(theme, "Button", "radius", 0, 11.0f);
}

/* A look registered is taken out again, and its name is free. The look the
 * GUI is drawn by is refused: the GUI asks it for its styles whenever its
 * palette changes. Another look set, it goes, and the GUI is drawn on. */
TB_TEST(gui_registry, a_look_is_taken_out_unless_the_gui_is_drawn_by_it)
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
    const size_t engine = tb_gui_look_count(fixture.gui);

    TB_TEST_EXPECT_UINT(tb_gui_unregister_look(fixture.gui, "plum"), ==, TB_GUI_REGISTRY_NOT_FOUND);
    TB_TEST_REQUIRE(tb_gui_register_look(fixture.gui, &plum));
    TB_TEST_REQUIRE(tb_gui_set_look(fixture.gui, "plum", TB_GUI_APPEARANCE_DARK));
    TB_TEST_EXPECT_FLOAT(tb_style_of(button)->radius, ==, 11.0f);
    TB_TEST_EXPECT_UINT(tb_gui_unregister_look(fixture.gui, "plum"), ==, TB_GUI_REGISTRY_IN_USE);
    TB_TEST_EXPECT_POINTER(tb_gui_look_of(fixture.gui), ==, &plum);
    TB_TEST_EXPECT_UINT(tb_gui_look_count(fixture.gui), ==, engine + 1);

    TB_TEST_REQUIRE(tb_gui_set_look(fixture.gui, "classic", TB_GUI_APPEARANCE_DARK));
    TB_TEST_EXPECT_UINT(tb_gui_unregister_look(fixture.gui, "plum"), ==, TB_GUI_REGISTRY_OK);
    TB_TEST_EXPECT_POINTER(tb_gui_find_look(fixture.gui, "plum"), ==, NULL);
    TB_TEST_EXPECT_UINT(tb_gui_look_count(fixture.gui), ==, engine);
    TB_TEST_EXPECT(!tb_gui_set_look(fixture.gui, "plum", TB_GUI_APPEARANCE_DARK));
    TB_TEST_EXPECT_UINT(tb_gui_unregister_look(fixture.gui, "plum"), ==, TB_GUI_REGISTRY_NOT_FOUND);
    /* Nothing of the look is left in what the GUI draws by. */
    gui_update(&fixture);
    TB_TEST_EXPECT_FLOAT(tb_style_of(button)->radius, !=, 11.0f);

    /* A GUI drawn by a palette alone is drawn by no look: any may go, the
     * engine's too, and the rest keep their order. */
    const tb_ui_theme palette = *tb_gui_theme(fixture.gui);
    tb_gui_set_theme(fixture.gui, &palette);
    TB_TEST_EXPECT_UINT(tb_gui_unregister_look(fixture.gui, "classic"), ==, TB_GUI_REGISTRY_OK);
    TB_TEST_EXPECT_UINT(tb_gui_unregister_look(fixture.gui, TB_GUI_DEFAULT_LOOK), ==,
                        TB_GUI_REGISTRY_OK);
    TB_TEST_EXPECT_UINT(tb_gui_look_count(fixture.gui), ==, engine - 2);
    TB_TEST_EXPECT_STRING(tb_gui_look_at(fixture.gui, 0)->name, ==, "solarized");
    /* And a look is registered again, as a module loaded again does. */
    TB_TEST_EXPECT(tb_gui_register_look(fixture.gui, &plum));
    TB_TEST_EXPECT(tb_gui_set_look(fixture.gui, "plum", TB_GUI_APPEARANCE_LIGHT));
    gui_update(&fixture);
    gui_fixture_close(&fixture);
}

/* Every result has a name for a message. */
TB_TEST(gui_registry, every_result_has_a_name)
{
    TB_TEST_EXPECT_STRING(tb_gui_registry_result_name(TB_GUI_REGISTRY_OK), ==, "ok");
    TB_TEST_EXPECT_STRING(tb_gui_registry_result_name(TB_GUI_REGISTRY_NOT_FOUND), ==, "not found");
    TB_TEST_EXPECT_STRING(tb_gui_registry_result_name(TB_GUI_REGISTRY_IN_USE), ==, "in use");
    TB_TEST_EXPECT_STRING(tb_gui_registry_result_name((tb_gui_registry_result)99), ==,
                          "unknown result");
}
