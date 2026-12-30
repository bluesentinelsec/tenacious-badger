/* A plugin's GUI made by the host (tb_host_context_create_gui()): drawn by
 * the look the player chose, its fonts shared by every such GUI and let go
 * with the last; and drawn by tb_host_context_draw_gui(), which follows a
 * change of look, and clears behind the scene in the look's window color
 * as the GUI's colors are shown. */
#include "host/host_context.h"

#include "badger/engine_settings.h"
#include "badger/font_catalog.h"
#include "badger/gui.h"
#include "badger/host.h"
#include "badger/renderer.h"
#include "badger/settings.h"
#include "badger/window.h"

#include "badger/test.h"

typedef struct gui_case
{
    tb_window_system *system;
    tb_window *window;
    tb_renderer *renderer;
    tb_settings *settings;
    tb_engine_settings engine;
    tb_font_catalog *catalog;
    tb_host_context *context;
} gui_case;

/* A context with the engine's fonts, and a renderer of the null backend
 * when `drawn` asks for one, which needs a window. */
static void open_case(gui_case *made, bool drawn)
{
    *made = (gui_case){0};
    made->catalog = tb_font_catalog_create(NULL);
    if (tb_font_catalog_count(made->catalog) == 0)
    {
        tb_font_catalog_destroy(made->catalog);
        TB_TEST_SKIP("this build of the engine carries no fonts");
    }
    if (drawn)
    {
        tb_rhi_error error = TB_RHI_ERROR_INIT;
        tb_renderer_options options = {0};
        if (tb_window_system_open(NULL, &made->system, NULL) != TB_WINDOW_OK)
        {
            tb_font_catalog_destroy(made->catalog);
            TB_TEST_SKIP("no windowing here");
        }
        TB_TEST_REQUIRE_UINT(
            tb_window_create(made->system,
                             &(tb_window_options){
                                 .title = "gui", .width = 320, .height = 200, .fixed_size = true},
                             &made->window, NULL),
            ==, TB_WINDOW_OK);
        options.window = made->window;
        options.device = (tb_rhi_device_options){.backend = TB_RHI_BACKEND_NULL};
        TB_TEST_REQUIRE_UINT(tb_renderer_create(&options, &made->renderer, &error), ==, TB_RHI_OK);
    }
    made->settings = tb_settings_create();
    tb_engine_settings_add(made->settings, &(tb_engine_settings_options){0}, &made->engine);
    made->context = tb_host_context_create(&(tb_host_context_desc){.name = "test",
                                                                   .renderer = made->renderer,
                                                                   .system = made->system,
                                                                   .window = made->window,
                                                                   .settings = made->settings,
                                                                   .engine = &made->engine,
                                                                   .fonts = made->catalog,
                                                                   .launch = {.ui_scale = 1.0f},
                                                                   .quiet = true});
}

static void close_case(gui_case *made)
{
    tb_host_context_destroy(made->context);
    tb_settings_destroy(made->settings);
    tb_renderer_destroy(made->renderer);
    tb_window_destroy(made->window);
    tb_window_system_close(made->system);
    tb_font_catalog_destroy(made->catalog);
}

static bool same_color(tb_vec4 left, tb_vec4 right)
{
    return left.x == right.x && left.y == right.y && left.z == right.z && left.w == right.w;
}

/* Made with no window: the player's look and appearance, the look's
 * window color behind it, and the fonts the GUIs share open while any of
 * them is, so that two plugins' GUIs come and go in any order. */
TB_TEST(host_gui, a_plugins_gui_is_drawn_by_the_players_look)
{
    gui_case made = {0};
    open_case(&made, false);
    TB_TEST_REQUIRE_INT(tb_setting_set_text(made.engine.user_interface.look, "solarized"), ==,
                        TB_SETTING_OK);

    tb_gui *const first = tb_host_context_create_gui(made.context);
    TB_TEST_REQUIRE(first != NULL);
    TB_TEST_EXPECT_STRING(tb_gui_look_of(first)->name, ==, "solarized");
    TB_TEST_EXPECT_UINT(tb_gui_appearance_of(first), ==, TB_GUI_APPEARANCE_DARK);
    TB_TEST_EXPECT(same_color(tb_host_context_clear(made.context),
                              tb_gui_theme(first)->colors[TB_UI_COLOR_WINDOW]));
    TB_TEST_EXPECT(tb_gui_theme(first)->fonts[TB_UI_FONT_REGULAR] != NULL);

    tb_gui *const second = tb_host_context_create_gui(made.context);
    TB_TEST_REQUIRE(second != NULL);
    TB_TEST_EXPECT_POINTER(tb_gui_theme(second)->fonts[TB_UI_FONT_REGULAR], ==,
                           tb_gui_theme(first)->fonts[TB_UI_FONT_REGULAR]);
    tb_host_context_destroy_gui(made.context, first);
    tb_host_context_destroy_gui(made.context, NULL);
    /* The second still draws in the fonts the first opened. */
    TB_TEST_EXPECT(tb_gui_theme(second)->fonts[TB_UI_FONT_REGULAR] != NULL);
    tb_host_context_destroy_gui(made.context, second);
    close_case(&made);
}

/* Drawn: a change of look made while it shows is followed at its next
 * draw, which clears behind the scene in the new look's window color as
 * the renderer shows it (tb_renderer_display_clear()). */
TB_TEST(host_gui, drawing_follows_the_look_and_clears_in_its_window_color)
{
    gui_case made = {0};
    open_case(&made, true);
    const tb_camera camera = tb_camera_perspective(1.0f);
    const tb_host_time time = {.frame_seconds = 1.0 / 60.0};

    tb_gui *const gui = tb_host_context_create_gui(made.context);
    TB_TEST_REQUIRE(gui != NULL);
    TB_TEST_REQUIRE_INT(tb_setting_set_choice(made.engine.user_interface.appearance,
                                              (size_t)TB_GUI_APPEARANCE_LIGHT),
                        ==, TB_SETTING_OK);
    TB_TEST_REQUIRE(tb_renderer_begin_frame(made.renderer, &camera, (tb_vec4){0, 0, 0, 1}));
    tb_host_context_draw_gui(made.context, gui, &time);
    (void)tb_renderer_end_frame(made.renderer);

    TB_TEST_EXPECT_UINT(tb_gui_appearance_of(gui), ==, TB_GUI_APPEARANCE_LIGHT);
    TB_TEST_EXPECT(same_color(
        tb_host_context_clear(made.context),
        tb_renderer_display_clear(made.renderer, tb_gui_theme(gui)->colors[TB_UI_COLOR_WINDOW])));
    tb_host_context_destroy_gui(made.context, gui);
    close_case(&made);
}
