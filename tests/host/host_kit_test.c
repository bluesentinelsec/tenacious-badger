/* The host's kit, in a window on the null renderer: a kit scene made, drawn
 * with the inspector and the frame time over it, given the fly camera's
 * keys, mouse and wheel, paused, moved to another device and made again,
 * and released; and a pipeline made from HLSL in memory. */
#include "host/host_context.h"
#include "host/host_kit_inspector.h"
#include "host/host_kit_scene.h"

#include "badger/engine_settings.h"
#include "badger/font_catalog.h"
#include "badger/gui.h"
#include "badger/host_kit.h"
#include "badger/renderer.h"
#include "badger/settings.h"
#include "badger/window.h"

#include "badger/test.h"

/* A pipeline the null backend accepts: HLSL with both entry points. */
static const char kit_test_hlsl[] = "float4 MainVS(float3 position : POSITION) : SV_Position\n"
                                    "{\n"
                                    "    return float4(position, 1.0);\n"
                                    "}\n"
                                    "float4 MainPS() : SV_Target\n"
                                    "{\n"
                                    "    return float4(1.0, 0.5, 0.25, 1.0);\n"
                                    "}\n";

/* What the kit scene was told. */
typedef struct kit_record
{
    int created;
    int draws;
    int events;
    int forgotten;
    int destroyed;
    bool take_events; /* The scene takes every event given to it. */
    tb_host_kit *kit; /* What the kit gave the scene. */
    tb_host_kit_shapes *shapes;
} kit_record;

static kit_record record = {0};

static bool kit_test_create(tb_host_kit *kit, void **state)
{
    void *shapes = NULL;

    record.created++;
    record.kit = kit;
    TB_TEST_EXPECT(tb_host_kit_shapes_create(kit, &shapes));
    record.shapes = (tb_host_kit_shapes *)shapes;
    *state = &record;
    return true;
}

static void kit_test_draw(tb_host_kit *kit, void *state, const tb_host_kit_frame *frame)
{
    (void)state;
    record.draws++;
    tb_host_kit_shapes_draw(kit, record.shapes, frame);
}

static void kit_test_destroy(tb_host_kit *kit, void *state)
{
    (void)state;
    record.destroyed++;
    tb_host_kit_shapes_destroy(kit, record.shapes);
    record.shapes = NULL;
    /* NULL is ignored, as the header says; it was dereferenced (#722). */
    tb_host_kit_shapes_destroy(kit, NULL);
}

static bool kit_test_event(tb_host_kit *kit, void *state, const tb_window_event *event)
{
    (void)kit;
    (void)state;
    (void)event;
    record.events++;
    return record.take_events;
}

/* The shapes' meshes outlive a move to another device, but the kit makes
 * the scene again, so the first shapes go. */
static void kit_test_forget(void *state)
{
    (void)state;
    record.forgotten++;
    tb_host_kit_shapes_destroy(record.kit, record.shapes);
    record.shapes = NULL;
}

static const tb_host_kit_scene kit_test_scene = {.create = kit_test_create,
                                                 .draw = kit_test_draw,
                                                 .destroy = kit_test_destroy,
                                                 .event = kit_test_event,
                                                 .forget = kit_test_forget,
                                                 .clear = {0.1f, 0.2f, 0.3f, 1.0f},
                                                 .function_keys = true};

static const tb_host_entry kit_test_entry = {.name = "kit", .title = "Kit", .category = "Tests"};

typedef struct kit_case
{
    tb_window_system *system;
    tb_window *window;
    tb_renderer *renderer;
    tb_settings *settings;
    tb_engine_settings engine;
    tb_font_catalog *catalog;
    tb_host_context *context;
    void *state;
} kit_case;

static void open_case(kit_case *made, bool inspector)
{
    tb_rhi_error error = TB_RHI_ERROR_INIT;
    tb_renderer_options options = {0};

    *made = TB_LITERAL(kit_case){0};
    record = TB_LITERAL(kit_record){0};
    if (tb_window_system_open(NULL, &made->system, NULL) != TB_WINDOW_OK)
    {
        TB_TEST_SKIP("no windowing here");
    }
    TB_TEST_REQUIRE_UINT(
        tb_window_create(made->system,
                         TB_TEMPORARY(tb_window_options, .title = "kit", .width = 320,
                                      .height = 200, .fixed_size = true),
                         &made->window, NULL),
        ==, TB_WINDOW_OK);
    options.window = made->window;
    options.device = TB_LITERAL(tb_rhi_device_options){.backend = TB_RHI_BACKEND_NULL};
    TB_TEST_REQUIRE_UINT(tb_renderer_create(&options, &made->renderer, &error), ==, TB_RHI_OK);
    made->settings = tb_settings_create();
    tb_engine_settings_add(
        made->settings, TB_TEMPORARY(tb_engine_settings_options, .developer = true), &made->engine);
    made->catalog = tb_font_catalog_create(NULL);
    made->context = tb_host_context_create(
        TB_TEMPORARY(tb_host_context_desc, .name = "test", .renderer = made->renderer,
                     .system = made->system, .window = made->window, .settings = made->settings,
                     .engine = &made->engine, .fonts = made->catalog,
                     .launch = {.ui_scale = 1.0f, .inspector = inspector}, .quiet = true));
    tb_host_context_begin(made->context, &kit_test_entry);
    TB_TEST_REQUIRE(tb_host_kit_create(made->context, &kit_test_scene, &made->state));
    tb_host_kit_enter(made->context, made->state);
}

static void close_case(kit_case *made)
{
    tb_host_kit_destroy(made->context, made->state);
    tb_host_context_destroy(made->context);
    tb_font_catalog_destroy(made->catalog);
    tb_settings_destroy(made->settings);
    tb_renderer_destroy(made->renderer);
    tb_window_destroy(made->window);
    tb_window_system_close(made->system);
}

/* A frame of the kit: its update, then its draw between the renderer's
 * begin and end. */
static void kit_frame(kit_case *made, uint64_t frame, bool paused)
{
    const tb_host_time time = {.frame = frame,
                               .tick = frame,
                               .tick_seconds = 1.0 / 60.0,
                               .frame_seconds = 1.0 / 60.0,
                               .seconds = (double)frame / 60.0,
                               .alpha = 0.5,
                               .paused = paused};
    const tb_camera camera = tb_camera_perspective(1.0f);

    tb_host_kit_update(made->context, made->state, &time);
    TB_TEST_REQUIRE(
        tb_renderer_begin_frame(made->renderer, &camera, TB_LITERAL(tb_vec4){0, 0, 0, 1}));
    tb_host_kit_draw(made->context, made->state, &time);
    (void)tb_renderer_end_frame(made->renderer);
}

static bool kit_event(kit_case *made, tb_window_event event)
{
    return tb_host_kit_event(made->context, made->state, &event);
}

/* The scene is made and drawn each frame, the inspector and the frame time
 * over it; a move to another backend makes it again, and it is released. */
TB_TEST(host_kit, a_kit_scene_is_made_drawn_made_again_and_released)
{
    kit_case made = {0};

    open_case(&made, true);
    TB_TEST_EXPECT_INT(record.created, ==, 1);
    for (uint64_t frame = 0; frame < 4; frame++)
    {
        kit_frame(&made, frame, false);
    }
    TB_TEST_EXPECT_INT(record.draws, ==, 4);
    /* Settings alone change nothing of the scene. */
    tb_host_kit_settings_changed(made.context, made.state, TB_HOST_CHANGE_SETTINGS);
    TB_TEST_EXPECT_INT(record.forgotten, ==, 0);
    tb_host_kit_settings_changed(made.context, made.state, TB_HOST_CHANGE_RENDERER);
    TB_TEST_EXPECT_INT(record.forgotten, ==, 1);
    TB_TEST_EXPECT_INT(record.created, ==, 2);
    kit_frame(&made, 4, true);
    close_case(&made);
    TB_TEST_EXPECT_INT(record.destroyed, ==, 1);
}

static bool same_color(tb_vec4 left, tb_vec4 right)
{
    return left.x == right.x && left.y == right.y && left.z == right.z && left.w == right.w;
}

/* The inspector is drawn by the look and the appearance the player chose,
 * as the studio's GUIs are, and follows a change of either at its next
 * draw; a look only a GUI registers draws it by the engine's default. */
TB_TEST(host_kit, the_inspector_is_drawn_by_the_players_look)
{
    kit_case made = {0};
    tb_host_kit box = {0};
    tb_ui_theme expected = tb_ui_theme_dark();

    open_case(&made, false);
    box.renderer = made.renderer;
    box.catalog = made.catalog;
    box.ui_scale = 1.0f;
    TB_TEST_REQUIRE_INT(tb_setting_set_text(made.engine.user_interface.look, "solarized"), ==,
                        TB_SETTING_OK);
    TB_TEST_REQUIRE_INT(tb_setting_set_choice(made.engine.user_interface.appearance,
                                              (size_t)TB_GUI_APPEARANCE_LIGHT),
                        ==, TB_SETTING_OK);
    tb_host_kit_inspector *const inspector =
        tb_host_kit_inspector_create(&box, made.settings, &made.engine, true);
    const tb_ui_theme *theme = tb_host_kit_inspector_theme(inspector);
    if (theme == NULL)
    {
        tb_host_kit_inspector_destroy(inspector, &box);
        close_case(&made);
        TB_TEST_SKIP("a build that carries no fonts");
    }
    tb_gui_engine_look("solarized")->palette(TB_GUI_APPEARANCE_LIGHT, &expected);
    TB_TEST_EXPECT(
        same_color(theme->colors[TB_UI_COLOR_WINDOW], expected.colors[TB_UI_COLOR_WINDOW]));
    TB_TEST_EXPECT(same_color(theme->colors[TB_UI_COLOR_TEXT], expected.colors[TB_UI_COLOR_TEXT]));

    /* The player chooses Badger, dark, while it shows. */
    TB_TEST_REQUIRE_INT(tb_setting_set_text(made.engine.user_interface.look, "badger"), ==,
                        TB_SETTING_OK);
    TB_TEST_REQUIRE_INT(tb_setting_set_choice(made.engine.user_interface.appearance,
                                              (size_t)TB_GUI_APPEARANCE_DARK),
                        ==, TB_SETTING_OK);
    const tb_camera camera = tb_camera_perspective(1.0f);
    TB_TEST_REQUIRE(
        tb_renderer_begin_frame(made.renderer, &camera, TB_LITERAL(tb_vec4){0, 0, 0, 1}));
    tb_host_kit_inspector_draw(inspector, &box, "test", 1.0 / 60.0);
    (void)tb_renderer_end_frame(made.renderer);
    expected = tb_ui_theme_dark();
    tb_gui_engine_look("badger")->palette(TB_GUI_APPEARANCE_DARK, &expected);
    theme = tb_host_kit_inspector_theme(inspector);
    TB_TEST_EXPECT(
        same_color(theme->colors[TB_UI_COLOR_WINDOW], expected.colors[TB_UI_COLOR_WINDOW]));
    TB_TEST_EXPECT(theme->fonts[TB_UI_FONT_REGULAR] != NULL);

    /* A look the engine does not have: its default, in the same appearance. */
    TB_TEST_REQUIRE_INT(tb_setting_set_text(made.engine.user_interface.look, "a game's own"), ==,
                        TB_SETTING_OK);
    TB_TEST_REQUIRE(
        tb_renderer_begin_frame(made.renderer, &camera, TB_LITERAL(tb_vec4){0, 0, 0, 1}));
    tb_host_kit_inspector_draw(inspector, &box, "test", 1.0 / 60.0);
    (void)tb_renderer_end_frame(made.renderer);
    theme = tb_host_kit_inspector_theme(inspector);
    TB_TEST_EXPECT(
        same_color(theme->colors[TB_UI_COLOR_WINDOW], expected.colors[TB_UI_COLOR_WINDOW]));
    tb_host_kit_inspector_destroy(inspector, &box);
    close_case(&made);
}

/* The function keys go to a scene that takes them before the inspector;
 * F1 shows and hides the inspector when the scene does not; the fly
 * camera reads the keys, the right button, the mouse's motion and the
 * wheel; losing the focus and a pause let go of everything. */
TB_TEST(host_kit, events_reach_the_scene_the_inspector_and_the_camera)
{
    kit_case made = {0};

    open_case(&made, false);
    record.take_events = true;
    TB_TEST_EXPECT(kit_event(
        &made, TB_LITERAL(tb_window_event){.type = TB_WINDOW_EVENT_KEY_DOWN, .key = TB_KEY_F1}));
    TB_TEST_EXPECT(kit_event(
        &made, TB_LITERAL(tb_window_event){.type = TB_WINDOW_EVENT_KEY_UP, .key = TB_KEY_F1}));
    TB_TEST_EXPECT_INT(record.events, ==, 2);
    record.take_events = false;
    /* The inspector takes F1 and the backquote now the scene does not. */
    TB_TEST_EXPECT(kit_event(
        &made, TB_LITERAL(tb_window_event){.type = TB_WINDOW_EVENT_KEY_DOWN, .key = TB_KEY_F1}));
    kit_frame(&made, 0, false);
    TB_TEST_EXPECT(kit_event(
        &made, TB_LITERAL(tb_window_event){.type = TB_WINDOW_EVENT_KEY_DOWN, .key = TB_KEY_GRAVE}));
    /* The fly camera: W held moves it forward over a frame. */
    const tb_vec3 before = record.kit->camera.position;
    TB_TEST_EXPECT(!kit_event(
        &made, TB_LITERAL(tb_window_event){.type = TB_WINDOW_EVENT_KEY_DOWN, .key = TB_KEY_W}));
    kit_frame(&made, 1, false);
    const tb_vec3 after = record.kit->camera.position;
    TB_TEST_EXPECT(after.z < before.z);
    TB_TEST_EXPECT(!kit_event(
        &made, TB_LITERAL(tb_window_event){.type = TB_WINDOW_EVENT_KEY_UP, .key = TB_KEY_W}));
    (void)kit_event(&made, TB_LITERAL(tb_window_event){.type = TB_WINDOW_EVENT_MOUSE_BUTTON_DOWN,
                                                       .button = TB_MOUSE_BUTTON_RIGHT});
    TB_TEST_EXPECT(
        kit_event(&made, TB_LITERAL(tb_window_event){.type = TB_WINDOW_EVENT_MOUSE_RELATIVE_MOTION,
                                                     .delta_x = 10.0,
                                                     .delta_y = -5.0}));
    (void)kit_event(&made, TB_LITERAL(tb_window_event){.type = TB_WINDOW_EVENT_MOUSE_BUTTON_UP,
                                                       .button = TB_MOUSE_BUTTON_RIGHT});
    TB_TEST_EXPECT(kit_event(
        &made, TB_LITERAL(tb_window_event){.type = TB_WINDOW_EVENT_MOUSE_WHEEL, .delta_y = 2.0}));
    TB_TEST_EXPECT(
        !kit_event(&made, TB_LITERAL(tb_window_event){.type = TB_WINDOW_EVENT_FOCUS_LOST}));
    tb_host_kit_pause(made.context, made.state);
    kit_frame(&made, 2, true);
    close_case(&made);
}

/* A pipeline from HLSL in memory, its shaders made for the device's backend
 * and released; the null backend takes the checked text. */
TB_TEST(host_kit, a_pipeline_is_made_from_hlsl)
{
    kit_case made = {0};
    tb_rhi_pipeline pipeline = {0};

    open_case(&made, false);
    tb_host_kit *const kit = record.kit;
    tb_rhi_graphics_pipeline_desc desc = tb_host_kit_pipeline_desc(kit);
    TB_TEST_EXPECT_UINT(desc.color_count, ==, 1);
    TB_TEST_EXPECT(desc.depth_test);
    TB_TEST_EXPECT(tb_host_kit_pipeline(kit, "/Test/Kit.hlsl", kit_test_hlsl, &desc, &pipeline));
    tb_rhi_pipeline_destroy(kit->device, pipeline);
    /* A source that is not HLSL is refused, and says why. */
    desc = tb_host_kit_pipeline_desc(kit);
    TB_TEST_EXPECT(
        !tb_host_kit_pipeline(kit, "/Test/Broken.hlsl", "float4 MainVS( {", &desc, &pipeline));
    close_case(&made);
}
