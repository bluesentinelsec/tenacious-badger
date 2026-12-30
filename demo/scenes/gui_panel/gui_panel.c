/* GUI Panel: a scene with a retained GUI of its own, beside a square its
 * widgets steer: a slider for its speed, a check box for its outline, a
 * counter, and a button that asks the host to return home. The scene feeds
 * its GUI the window's events; the host's pause menu draws over it. */
#include "badger/host.h"

#include "badger/canvas.h"
#include "badger/fmt.h"
#include "badger/gui.h"
#include "badger/math.h"
#include "badger/memory.h"
#include "badger/ui.h"
#include "badger/viewport.h"

/* Units of the panel's padding and between its rows. */
#define PANEL_PADDING 24.0f
#define PANEL_GAP 12.0f

/* The square: its half size, in units of the design, and where it is. */
#define PANEL_SQUARE_HALF 140.0f
#define PANEL_SQUARE_X 0.68f

/* The panel is drawn at twice the tool theme's size: its units are the
 * design's, a 1920 by 1080 frame's. */
#define PANEL_SCALE 2.0f

/* Bytes of the counter's text. */
#define PANEL_TEXT_CAPACITY 64

typedef struct panel_scene
{
    tb_host_context *context;
    tb_ui_fonts fonts;
    tb_gui *gui;
    tb_var speed;
    tb_var outline;
    tb_widget counter;
    uint32_t count;
    float angle;
    char text[PANEL_TEXT_CAPACITY];
} panel_scene;

static void panel_on_count(const tb_gui_event *event, void *user)
{
    panel_scene *const scene = (panel_scene *)user;

    (void)event;
    scene->count++;
    (void)tb_fmt_buffer(scene->text, sizeof(scene->text), "Pressed %u times", scene->count);
    (void)tb_widget_set_text(scene->counter, scene->text);
}

static void panel_on_return(const tb_gui_event *event, void *user)
{
    const panel_scene *const scene = (const panel_scene *)user;

    (void)event;
    tb_host_context_return_home(scene->context);
}

static void panel_place(tb_widget widget, int32_t row)
{
    (void)tb_grid(widget,
                  TB_TEMPORARY(tb_grid_options, .row = row, .sticky = TB_STICKY_E | TB_STICKY_W,
                               .pady = {0.0f, PANEL_GAP}));
}

static void panel_build(panel_scene *scene)
{
    const tb_widget root = tb_gui_root(scene->gui);
    const tb_widget form =
        tb_frame(root, TB_TEMPORARY(tb_frame_desc, .padding = PANEL_PADDING, .background = true));

    (void)tb_grid(form, TB_TEMPORARY(tb_grid_options, .sticky = TB_STICKY_N | TB_STICKY_W,
                                     .padx = {PANEL_PADDING * 2.0f, 0.0f},
                                     .pady = {PANEL_PADDING * 2.0f, 0.0f}));
    scene->speed = tb_var_float(scene->gui, 1.0);
    scene->outline = tb_var_bool(scene->gui, true);
    panel_place(
        tb_label(form, TB_TEMPORARY(tb_label_desc, .text = "A retained GUI, inside a scene")), 0);
    panel_place(tb_label(form, TB_TEMPORARY(tb_label_desc, .text = "Speed")), 1);
    panel_place(tb_scale(form, TB_TEMPORARY(tb_scale_desc, .variable = scene->speed, .from = 0.0f,
                                            .to = 4.0f, .resolution = 0.1f, .length = 320.0f,
                                            .show_value = true)),
                2);
    panel_place(tb_checkbutton(form, TB_TEMPORARY(tb_checkbutton_desc, .text = "Outline",
                                                  .variable = scene->outline)),
                3);
    panel_place(tb_button(form, TB_TEMPORARY(tb_button_desc, .text = "Press me",
                                             .command = panel_on_count, .user = scene)),
                4);
    scene->counter = tb_label(form, TB_TEMPORARY(tb_label_desc, .text = "Pressed 0 times"));
    panel_place(scene->counter, 5);
    panel_place(tb_button(form, TB_TEMPORARY(tb_button_desc, .text = "Return home",
                                             .command = panel_on_return, .user = scene)),
                6);
}

static bool panel_create(tb_host_context *context, void **state)
{
    panel_scene *const scene = (panel_scene *)tb_calloc(1, sizeof(*scene));
    tb_ui_theme palette = tb_ui_theme_dark();

    *state = scene;
    scene->context = context;
    if (!tb_ui_fonts_open(tb_host_context_fonts(context), NULL, &scene->fonts))
    {
        tb_host_context_log(context, "this build of the engine carries no fonts");
        return false;
    }
    tb_ui_theme_set_fonts(&palette, &scene->fonts);
    scene->gui = tb_gui_create(TB_TEMPORARY(tb_gui_options, .theme = &palette,
                                            .catalog = tb_host_context_fonts(context),
                                            .scale = PANEL_SCALE));
    panel_build(scene);
    return true;
}

static void panel_enter(tb_host_context *context, void *state)
{
    (void)state;
    tb_host_context_set_clear(context, TB_LITERAL(tb_vec4){0.10f, 0.11f, 0.14f, 1.0f});
}

static bool panel_event(tb_host_context *context, void *state, const tb_window_event *event)
{
    panel_scene *const scene = (panel_scene *)state;

    (void)context;
    tb_gui_feed_event(scene->gui, event);
    return tb_gui_wants_mouse(scene->gui) || tb_gui_wants_keyboard(scene->gui);
}

static void panel_tick(tb_host_context *context, void *state, const tb_host_time *time)
{
    panel_scene *const scene = (panel_scene *)state;

    (void)context;
    scene->angle += (float)(tb_var_get_float(scene->speed) * time->tick_seconds);
}

static void panel_update(tb_host_context *context, void *state, const tb_host_time *time)
{
    panel_scene *const scene = (panel_scene *)state;
    const tb_viewport viewport = tb_renderer_viewport(tb_host_context_renderer(context));

    tb_gui_set_viewport(scene->gui, &viewport);
    tb_gui_update(scene->gui, time->frame_seconds);
}

static void panel_draw(tb_host_context *context, void *state, const tb_host_time *time)
{
    const panel_scene *const scene = (const panel_scene *)state;
    tb_renderer *const renderer = tb_host_context_renderer(context);
    const tb_viewport viewport = tb_renderer_viewport(renderer);
    const tb_canvas_view view = tb_canvas_view_viewport(&viewport);
    const tb_vec2 middle =
        tb_viewport_design_anchor(&viewport, TB_LITERAL(tb_vec2){PANEL_SQUARE_X, 0.5f});
    const tb_vec4 color = {0.95f, 0.7f, 0.25f, 1.0f};
    tb_vec2 corners[4] = {{0}};

    (void)time;
    for (size_t corner = 0; corner < 4; corner++)
    {
        const float angle = scene->angle + (float)corner * TB_PI * 0.5f;
        corners[corner] = TB_LITERAL(tb_vec2){middle.x + PANEL_SQUARE_HALF * 1.41f * cosf(angle),
                                              middle.y + PANEL_SQUARE_HALF * 1.41f * sinf(angle)};
    }
    tb_canvas_set_view(renderer, &view);
    tb_canvas_fill_circle(renderer, middle, PANEL_SQUARE_HALF * 0.5f, color);
    if (tb_var_get_bool(scene->outline))
    {
        for (size_t corner = 0; corner < 4; corner++)
        {
            tb_canvas_line(renderer, corners[corner], corners[(corner + 1) % 4], 4.0f, color);
        }
    }
    tb_gui_draw(scene->gui, renderer);
}

static void panel_destroy(tb_host_context *context, void *state)
{
    panel_scene *const scene = (panel_scene *)state;
    tb_renderer *const renderer = tb_host_context_renderer(context);

    if (scene == NULL)
    {
        return;
    }
    if (scene->gui != NULL && renderer != NULL)
    {
        tb_gui_forget_fonts(scene->gui, renderer);
        for (size_t font = 0; font < TB_UI_FONT_COUNT; font++)
        {
            if (scene->fonts.fonts[font] != NULL)
            {
                tb_canvas_forget_font(renderer, scene->fonts.fonts[font]);
            }
        }
    }
    tb_gui_destroy(scene->gui);
    tb_ui_fonts_close(&scene->fonts);
    tb_free(scene);
}

TB_EXTERN_C const tb_host_scene demo_scene_gui_panel = {.create = panel_create,
                                                        .enter = panel_enter,
                                                        .tick = panel_tick,
                                                        .update = panel_update,
                                                        .draw = panel_draw,
                                                        .event = panel_event,
                                                        .destroy = panel_destroy};
