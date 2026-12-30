/* The options menu's Graphics tab, of the engine's own layout, over a renderer
 * on the null backend: each list offers what the renderer can run and no more,
 * and what is chosen in one is its setting's choice and not its line's number. */
#include "badger/engine_settings.h"
#include "badger/fmt.h"
#include "badger/frame_generator.h"
#include "badger/latency.h"
#include "badger/options_menu.h"
#include "badger/str.h"
#include "badger/upscaler.h"
#include "badger/window.h"

#include "../gui/gui_fixture.h"
#include "badger/test.h"

/* Frames after which a generator rests no more. */
#define SETTLED 12
#define GRAPHICS "panel/tabs/graphics/"

/* What the fakes say, of a machine that can run each of them or none. */
static bool possible;
static uint32_t most;

/* The displays the menu knows: the second shows 40 frames a second evenly. */
static const tb_display displays[] = {{.primary = true, .refresh_millihertz = 60000},
                                      {.refresh_millihertz = 120000}};

static bool upscaler_available(tb_rhi_device *device, tb_upscaler_error *error)
{
    (void)device;
    (void)tb_fmt_buffer(error->message, sizeof(error->message), "%s", possible ? "" : "too old");
    return possible;
}

static bool upscaler_create(tb_rhi_device *device, struct tb_log *log, void **state,
                            tb_upscaler_error *error)
{
    (void)device;
    (void)log;
    (void)error;
    *state = &possible;
    return true;
}

static void nothing_destroy(void *state)
{
    (void)state;
}

static bool upscaler_render_size(void *state, tb_upscaler_mode mode, uint32_t output_width,
                                 uint32_t output_height, uint32_t *width, uint32_t *height)
{
    (void)state;
    (void)mode;
    *width = output_width;
    *height = output_height;
    return true;
}

static bool upscaler_record(void *state, const tb_upscaler_frame *frame, tb_upscaler_error *error)
{
    (void)state;
    (void)frame;
    (void)error;
    return true;
}

static const tb_upscaler upscaler = {.name = "dlss",
                                     .title = "Fake",
                                     .version = 1,
                                     .available = upscaler_available,
                                     .create = upscaler_create,
                                     .destroy = nothing_destroy,
                                     .render_size = upscaler_render_size,
                                     .record = upscaler_record};

static bool generator_available(tb_rhi_device *device, tb_frame_generator_error *error)
{
    (void)device;
    (void)tb_fmt_buffer(error->message, sizeof(error->message), "%s", possible ? "" : "too old");
    return possible;
}

static bool generator_create(tb_rhi_device *device, struct tb_log *log, void **state,
                             tb_frame_generator_error *error)
{
    (void)device;
    (void)log;
    (void)error;
    *state = &most;
    return true;
}

static uint32_t generator_most(void *state, uint32_t width, uint32_t height)
{
    (void)width;
    (void)height;
    return *(const uint32_t *)state;
}

static void generator_generate(void *state, uint32_t generated, bool automatic)
{
    (void)state;
    (void)generated;
    (void)automatic;
}

static bool generator_record(void *state, const tb_frame_generator_frame *frame,
                             tb_frame_generator_error *error)
{
    (void)state;
    (void)frame;
    (void)error;
    return true;
}

static uint32_t generator_presented(void *state, tb_frame_generator_error *error)
{
    (void)state;
    (void)error;
    return 2;
}

static const tb_frame_generator generator = {.name = "fake",
                                             .title = "Fake",
                                             .version = 1,
                                             .available = generator_available,
                                             .create = generator_create,
                                             .destroy = nothing_destroy,
                                             .most = generator_most,
                                             .generate = generator_generate,
                                             .record = generator_record,
                                             .presented = generator_presented};

typedef struct options_case
{
    gui_fixture fixture;
    tb_settings *settings;
    tb_engine_settings engine;
    tb_window_system *system;
    tb_window *window;
    tb_renderer *renderer;
    tb_widget screen;
    tb_options_menu *menu;
} options_case;

static void draw(options_case *made, int count)
{
    const tb_camera camera = tb_camera_perspective(tb_radians(60.0f));

    for (int frame = 0; frame < count; frame++)
    {
        TB_TEST_REQUIRE(tb_renderer_begin_frame(made->renderer, &camera, (tb_vec4){0, 0, 0, 1}));
        TB_TEST_REQUIRE_UINT(tb_renderer_end_frame(made->renderer), ==, TB_RHI_OK);
    }
}

/* A frame of the menu: what changed is seen, then shown. */
static void update(options_case *made)
{
    gui_update(&made->fixture);
    tb_options_menu_update(made->menu);
    gui_update(&made->fixture);
}

static void open_case_as(options_case *made, bool can, tb_renderer_profile profile)
{
    tb_renderer_options options = {.profile = profile};
    tb_gui_file_error error = {0};
    size_t length = 0;
    const char *const layout = tb_options_menu_layout(&length);

    *made = (options_case){0};
    possible = can;
    most = 1;
    if (tb_window_system_open(NULL, &made->system, NULL) != TB_WINDOW_OK)
    {
        TB_TEST_SKIP("no windowing here");
    }
    TB_TEST_REQUIRE_UINT(
        tb_window_create(made->system,
                         &(tb_window_options){
                             .title = "options", .width = 160, .height = 120, .fixed_size = true},
                         &made->window, NULL),
        ==, TB_WINDOW_OK);
    options.window = made->window;
    options.device = (tb_rhi_device_options){.backend = TB_RHI_BACKEND_NULL};
    TB_TEST_REQUIRE_UINT(tb_renderer_create(&options, &made->renderer, NULL), ==, TB_RHI_OK);
    TB_TEST_REQUIRE(tb_renderer_add_upscaler(made->renderer, &upscaler));
    TB_TEST_REQUIRE(tb_renderer_add_frame_generator(made->renderer, &generator));

    gui_fixture_open(&made->fixture, 1.0f);
    made->settings = tb_settings_create();
    tb_engine_settings_add(made->settings, NULL, &made->engine);
    tb_gui_set_settings(made->fixture.gui, made->settings);
    made->menu = tb_options_menu_create(made->fixture.gui,
                                        &(tb_options_menu_desc){.settings = made->settings,
                                                                .engine = &made->engine,
                                                                .renderer = made->renderer,
                                                                .displays = displays,
                                                                .display_count = 2});
    TB_TEST_REQUIRE_UINT(tb_gui_load(tb_gui_root(made->fixture.gui), layout, length, "options.json",
                                     &made->screen, &error),
                         ==, TB_GUI_FILE_OK);
    tb_options_menu_set_screen(made->menu, made->screen);
    update(made);
}

static void open_case(options_case *made, bool can)
{
    open_case_as(made, can, TB_RENDERER_PROFILE_FULL);
}

static void close_case(options_case *made)
{
    tb_options_menu_destroy(made->menu);
    gui_fixture_close(&made->fixture);
    tb_settings_destroy(made->settings);
    tb_renderer_destroy(made->renderer);
    tb_window_destroy(made->window);
    tb_window_system_close(made->system);
}

static bool shown(const options_case *made, const char *path)
{
    const tb_widget widget = tb_widget_find(made->screen, path);

    TB_TEST_REQUIRE(tb_widget_alive(widget));
    return tb_widget_visible(widget);
}

static void expect_values(const options_case *made, const char *path, const char *expected)
{
    tb_gui_value value = {0};

    TB_TEST_REQUIRE(tb_widget_get(tb_widget_find(made->screen, path), "values", &value));
    TB_TEST_EXPECT(tb_text_equal(value.text, tb_text_from_cstr(expected)));
}

static tb_var variable(options_case *made, const char *name)
{
    return tb_gui_find_var(made->fixture.gui, name);
}

static void expect_note(const options_case *made, const char *part)
{
    const tb_widget note = tb_widget_find(made->screen, GRAPHICS "note");
    char text[512] = {0};

    TB_TEST_REQUIRE(tb_widget_alive(note));
    (void)tb_fmt_buffer(text, sizeof(text), "%.*s", (int)tb_widget_text(note).length,
                        tb_widget_text(note).bytes);
    TB_TEST_EXPECT(tb_widget_visible(note));
    TB_TEST_EXPECT(tb_str_find(text, 0, TB_STR_END, part) != TB_STR_NOT_FOUND);
}

/* A machine that can run none of them has no row for them, and low latency
 * without what only a vendor's has. */
TB_TEST(options_graphics, what_cannot_run_is_not_offered)
{
    options_case made = {0};

    open_case(&made, false);
    TB_TEST_EXPECT(!shown(&made, GRAPHICS "upscaler"));
    TB_TEST_EXPECT(!shown(&made, GRAPHICS "upscaler_label"));
    TB_TEST_EXPECT(!shown(&made, GRAPHICS "frame_generation"));
    TB_TEST_EXPECT(!shown(&made, GRAPHICS "ray_reconstruction"));
    TB_TEST_EXPECT(shown(&made, GRAPHICS "low_latency"));
    TB_TEST_EXPECT(!shown(&made, GRAPHICS "note"));
    expect_values(&made, GRAPHICS "low_latency", "Off\nOn");
    TB_TEST_EXPECT_INT(tb_var_get_int(variable(&made, "low_latency_position")), ==, 1);
    TB_TEST_EXPECT(!tb_options_menu_apply(made.menu) ||
                   tb_setting_choice(made.engine.graphics.low_latency) == TB_LATENCY_ON);
    close_case(&made);
}

/* The line taken is the setting's choice, whatever choices the list left out;
 * and Revert and Defaults move the line. */
TB_TEST(options_graphics, a_line_is_its_choice)
{
    options_case made = {0};

    open_case(&made, true);
    expect_values(&made, GRAPHICS "upscaler", "Automatic (Fake)\nBuilt-in\nNVIDIA DLSS");
    expect_values(&made, GRAPHICS "frame_generation", "Off\n2\xC3\x97\nAutomatic");
    TB_TEST_REQUIRE(tb_var_set_int(variable(&made, "frame_generation_position"), 2));
    update(&made);
    TB_TEST_EXPECT(tb_gui_settings_pending(made.fixture.gui));
    TB_TEST_REQUIRE(tb_options_menu_apply(made.menu));
    TB_TEST_EXPECT_UINT(tb_setting_choice(made.engine.graphics.frame_generation), ==,
                        TB_FRAME_GENERATION_AUTO);
    TB_TEST_REQUIRE(tb_var_set_int(variable(&made, "frame_generation_position"), 1));
    update(&made);
    tb_options_menu_revert(made.menu);
    update(&made);
    TB_TEST_EXPECT_INT(tb_var_get_int(variable(&made, "frame_generation_position")), ==, 2);
    tb_options_menu_restore_defaults(made.menu);
    update(&made);
    TB_TEST_EXPECT_INT(tb_var_get_int(variable(&made, "frame_generation_position")), ==, 0);
    close_case(&made);
}

/* Once a generator has said how many frames it makes, as many are offered. */
TB_TEST(options_graphics, more_frames_are_offered_once_known)
{
    options_case made = {0};

    open_case(&made, true);
    most = 3;
    TB_TEST_EXPECT_UINT(tb_renderer_frame_generation_most(made.renderer, NULL), ==, 1u);
    tb_renderer_set_frame_generation(made.renderer, TB_FRAME_GENERATION_2X);
    draw(&made, SETTLED);
    TB_TEST_EXPECT_UINT(tb_renderer_frame_generation_most(made.renderer, NULL), ==, 3u);
    update(&made);
    expect_values(&made, GRAPHICS "frame_generation",
                  "Off\n2\xC3\x97\n3\xC3\x97\n4\xC3\x97\nAutomatic");
    close_case(&made);
}

/* What a file asks for and the machine cannot do stays named in its row, and the
 * note says why it does not run. */
TB_TEST(options_graphics, what_was_asked_for_and_cannot_run_is_explained)
{
    options_case made = {0};
    tb_renderer_quality quality = {0};
    tb_upscaler_error why = {0};

    open_case(&made, false);
    TB_TEST_REQUIRE_INT(tb_setting_set_choice(made.engine.graphics.upscaler, 2), ==, TB_SETTING_OK);
    tb_renderer_quality_from_settings(&made.engine, &quality);
    tb_renderer_set_quality(made.renderer, &quality);
    draw(&made, 1);
    update(&made);
    TB_TEST_EXPECT(!tb_renderer_upscaler_available(made.renderer, "dlss", &why));
    TB_TEST_EXPECT(shown(&made, GRAPHICS "upscaler"));
    expect_values(&made, GRAPHICS "upscaler", "Automatic\nNVIDIA DLSS");
    TB_TEST_EXPECT_INT(tb_var_get_int(variable(&made, "upscaler_position")), ==, 1);
    expect_note(&made, "Upscaler: too old");
    close_case(&made);
}

/* The low profile traces no rays and generates nothing, whatever is installed;
 * the row comes back, and the reason, where a file asks for rays. */
TB_TEST(options_graphics, the_low_profile_offers_no_rays)
{
    options_case made = {0};
    tb_renderer_capabilities capabilities = {0};
    tb_frame_generator_error why = {0};

    open_case_as(&made, true, TB_RENDERER_PROFILE_LOW);
    TB_TEST_EXPECT(!shown(&made, GRAPHICS "lighting"));
    TB_TEST_EXPECT(!shown(&made, GRAPHICS "upscaler"));
    TB_TEST_EXPECT(!shown(&made, GRAPHICS "frame_generation"));
    TB_TEST_EXPECT(!shown(&made, GRAPHICS "ray_reconstruction"));
    TB_TEST_EXPECT_UINT(tb_renderer_frame_generation_most(made.renderer, &why), ==, 0u);
    TB_TEST_EXPECT(why.message[0] != '\0');
    TB_TEST_REQUIRE_INT(tb_setting_set_choice(made.engine.graphics.lighting, 1), ==, TB_SETTING_OK);
    update(&made);
    TB_TEST_EXPECT(shown(&made, GRAPHICS "lighting"));
    tb_renderer_capabilities_of(made.renderer, &capabilities);
    TB_TEST_REQUIRE(capabilities.ray_tracing_reason[0] != '\0');
    expect_note(&made, capabilities.ray_tracing_reason);
    close_case(&made);
}

/* High dynamic range is offered where the display shows it, as the null
 * backend's does. */
TB_TEST(options_graphics, high_dynamic_range_is_offered_where_it_is_shown)
{
    options_case made = {0};

    open_case(&made, false);
    TB_TEST_EXPECT(shown(&made, GRAPHICS "hdr"));
    TB_TEST_REQUIRE(tb_var_set_bool(variable(&made, "hdr"), true));
    TB_TEST_REQUIRE(tb_options_menu_apply(made.menu));
    TB_TEST_EXPECT(tb_setting_boolean(made.engine.display.hdr));
    close_case(&made);
}

/* A menu without a renderer, or whose screen is loaded again, goes on. */
TB_TEST(options_graphics, it_follows_its_screen)
{
    options_case made = {0};

    open_case(&made, true);
    tb_options_menu_set_screen(made.menu, made.screen);
    update(&made);
    TB_TEST_REQUIRE(tb_var_set_int(variable(&made, "upscaler_position"), 2));
    update(&made);
    TB_TEST_REQUIRE(tb_options_menu_apply(made.menu));
    TB_TEST_EXPECT_UINT(tb_setting_choice(made.engine.graphics.upscaler), ==, 2u);
    tb_options_menu_set_screen(made.menu, TB_WIDGET_NONE);
    tb_options_menu_update(made.menu);
    close_case(&made);
}

/* A preset is one row for many settings. Choosing one holds them all until
 * Apply, those the file has a row for and those it has not; the row follows
 * whatever changes one of them; and none of the presets is the last line. */
TB_TEST(options_graphics, a_preset_is_what_the_other_rows_are)
{
    options_case made = {0};
    size_t count = 0;
    const tb_graphics_preset *const presets = tb_graphics_presets(&count);

    open_case(&made, false);
    TB_TEST_EXPECT(shown(&made, GRAPHICS "preset"));
    expect_values(&made, GRAPHICS "preset", "Performance\nBalanced\nQuality\nCustom");
    TB_TEST_EXPECT_INT(tb_var_get_int(variable(&made, "preset")), ==, 3);
    TB_TEST_EXPECT(!tb_gui_settings_pending(made.fixture.gui));

    TB_TEST_REQUIRE(tb_var_set_int(variable(&made, "preset"), TB_GRAPHICS_PRESET_BALANCED));
    update(&made);
    TB_TEST_EXPECT(tb_gui_settings_pending(made.fixture.gui));
    TB_TEST_EXPECT_INT(tb_var_get_int(variable(&made, "preset")), ==, TB_GRAPHICS_PRESET_BALANCED);
    TB_TEST_EXPECT_INT(tb_var_get_int(variable(&made, "upscaler_mode")), ==,
                       (int)presets[TB_GRAPHICS_PRESET_BALANCED].upscaler_mode);
    TB_TEST_EXPECT_INT(tb_var_get_int(variable(&made, "frame_limit")), ==, 30);
    TB_TEST_EXPECT_INT(tb_setting_integer(made.engine.graphics.dynamic_resolution), ==, 0);
    TB_TEST_REQUIRE(tb_options_menu_apply(made.menu));
    TB_TEST_EXPECT_UINT(tb_graphics_preset_current(presets, count, &made.engine, NULL, 60000), ==,
                        TB_GRAPHICS_PRESET_BALANCED);
    for (size_t group = 0; group < TB_QUALITY_GROUP_COUNT; group++)
    {
        TB_TEST_EXPECT_UINT(tb_setting_choice(made.engine.graphics.quality[group]), ==,
                            presets[TB_GRAPHICS_PRESET_BALANCED].quality[group]);
    }

    /* Another row changes, and changes back. */
    TB_TEST_REQUIRE(
        tb_var_set_int(variable(&made, "upscaler_mode"), TB_UPSCALER_MODE_ULTRA_PERFORMANCE));
    update(&made);
    TB_TEST_EXPECT_INT(tb_var_get_int(variable(&made, "preset")), ==, 3);
    tb_options_menu_revert(made.menu);
    update(&made);
    TB_TEST_EXPECT_INT(tb_var_get_int(variable(&made, "preset")), ==, TB_GRAPHICS_PRESET_BALANCED);

    /* The last line is no preset to choose: nothing changes. */
    TB_TEST_REQUIRE(tb_var_set_int(variable(&made, "preset"), 3));
    update(&made);
    TB_TEST_EXPECT_INT(tb_var_get_int(variable(&made, "preset")), ==, TB_GRAPHICS_PRESET_BALANCED);
    TB_TEST_EXPECT(!tb_gui_settings_pending(made.fixture.gui));

    /* On the other display, its rate is another. */
    TB_TEST_REQUIRE(tb_var_set_int(variable(&made, "monitor"), 1));
    TB_TEST_REQUIRE(tb_var_set_int(variable(&made, "preset"), TB_GRAPHICS_PRESET_QUALITY));
    TB_TEST_REQUIRE(tb_var_set_int(variable(&made, "preset"), TB_GRAPHICS_PRESET_BALANCED));
    update(&made);
    TB_TEST_EXPECT_INT(tb_var_get_int(variable(&made, "frame_limit")), ==, 40);
    TB_TEST_EXPECT_INT(tb_var_get_int(variable(&made, "preset")), ==, TB_GRAPHICS_PRESET_BALANCED);
    close_case(&made);
}
