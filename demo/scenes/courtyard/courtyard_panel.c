/* The courtyard's panel: a retained GUI that chooses the levels and says
 * what is drawn, at what size, and what each pass costs the GPU. */
#include "courtyard.h"

#include "badger/engine_settings.h"
#include "badger/fmt.h"
#include "badger/memory.h"
#include "badger/render_graph.h"
#include "badger/str.h"
#include "badger/ui.h"

/* Units of the panel's padding and between its rows. */
#define PANEL_PADDING 14.0f
#define PANEL_GAP 7.0f
/* Units its sentences wrap at: about as wide as its choices make it. */
#define PANEL_TEXT_WIDTH 540.0f
/* The scale at a design of 1920 by 1080. */
#define PANEL_SCALE 1.0f
#define PANEL_DESIGN_HEIGHT 1080.0f
/* Seconds between two readings, so that the numbers can be read. */
#define PANEL_REFRESH_SECONDS 0.5
#define PANEL_PASSES 40u
/* A pass that costs less is counted with the others that do. */
#define PANEL_LEAST_SECONDS 0.00015
#define PANEL_TEXT_CAPACITY 1024u
#define PANEL_REASON_CAPACITY 320u
/* Frames shown beyond those rendered between two readings that say nothing: a
 * generator tells of some a frame late. */
#define PANEL_FEW_FRAMES 2u

struct courtyard_panel
{
    courtyard_options *options;
    tb_gui *gui;
    tb_var shadows;
    tb_var ray_tracing;
    tb_var upscaling;
    tb_var dlss;
    tb_var reconstruction;
    tb_var occlusion;
    tb_var screen_reflections;
    tb_var exposure;
    tb_var film;
    tb_var mist;
    tb_var fire;
    tb_var lens;
    tb_var marks;
    tb_var generation;
    tb_var latency_mode;
    tb_var hdr;
    tb_var sky;
    tb_var fair;
    tb_var by_settings;
    tb_var output_4k;
    tb_var moving;
    tb_var tour;
    tb_widget preset;
    tb_widget measure;
    tb_widget summary;
    tb_widget names;  /* of the passes */
    tb_widget values; /* their times */
    size_t next_preset;
    double since_reading;
    double latency;  /* of the frames since, summed */
    uint64_t shown;  /* frames shown by the last reading, the generated ones too */
    uint32_t frames; /* since the last reading */
    char text[PANEL_TEXT_CAPACITY];
};

/* Which preset the options are; COURTYARD_PRESET_COUNT for none. */
static size_t panel_find_preset(const courtyard_options *options)
{
    for (size_t index = 0; index < COURTYARD_PRESET_COUNT; index++)
    {
        if (courtyard_presets[index].shadows == options->shadows &&
            courtyard_presets[index].ray_tracing == options->ray_tracing &&
            courtyard_presets[index].upscaling == options->upscaling &&
            courtyard_presets[index].dlss == options->dlss)
        {
            return index;
        }
    }
    return COURTYARD_PRESET_COUNT;
}

static void panel_name_preset(courtyard_panel *panel)
{
    const size_t found = panel_find_preset(panel->options);
    char text[64] = {0};

    (void)tb_fmt_buffer(text, sizeof(text), "Preset: %s  (P for the next)",
                        found == COURTYARD_PRESET_COUNT ? "custom" : courtyard_presets[found].name);
    (void)tb_widget_set_text(panel->preset, text);
}

void courtyard_panel_say(courtyard_panel *panel, const char *text)
{
    if (text == NULL)
    {
        panel_name_preset(panel);
        return;
    }
    (void)tb_widget_set_text(panel->preset, text);
}

/* What the panel offers of frame generation. */
static const tb_frame_generation panel_generations[] = {
    TB_FRAME_GENERATION_OFF, TB_FRAME_GENERATION_2X, TB_FRAME_GENERATION_3X, TB_FRAME_GENERATION_4X,
    TB_FRAME_GENERATION_AUTO};

/* Which of them a mode is: a setting of more than it offers is its most. */
static size_t panel_generation_choice(tb_frame_generation mode)
{
    const size_t last = sizeof(panel_generations) / sizeof(panel_generations[0]) - 1u;

    if (mode == TB_FRAME_GENERATION_AUTO)
    {
        return last;
    }
    return (size_t)mode < last ? (size_t)mode : last - 1u;
}

void courtyard_panel_refresh(courtyard_panel *panel)
{
    const courtyard_options *const options = panel->options;

    (void)tb_var_set_int(panel->shadows, (int32_t)options->shadows);
    (void)tb_var_set_int(panel->ray_tracing, (int32_t)options->ray_tracing);
    (void)tb_var_set_int(panel->upscaling, (int32_t)options->upscaling);
    (void)tb_var_set_int(panel->dlss, (int32_t)options->dlss);
    (void)tb_var_set_bool(panel->reconstruction, options->reconstruction);
    (void)tb_var_set_bool(panel->occlusion, options->occlusion);
    (void)tb_var_set_bool(panel->screen_reflections, options->screen_reflections);
    (void)tb_var_set_bool(panel->exposure, options->exposure);
    (void)tb_var_set_bool(panel->film, options->film);
    (void)tb_var_set_bool(panel->mist, options->mist);
    (void)tb_var_set_bool(panel->fire, options->fire);
    (void)tb_var_set_bool(panel->lens, options->lens);
    (void)tb_var_set_bool(panel->marks, options->marks);
    (void)tb_var_set_int(panel->generation, (int32_t)panel_generation_choice(options->generation));
    (void)tb_var_set_int(panel->latency_mode, (int32_t)options->latency);
    (void)tb_var_set_int(panel->sky, (int32_t)options->sky);
    (void)tb_var_set_bool(panel->hdr, options->hdr);
    (void)tb_var_set_bool(panel->fair, options->fair);
    (void)tb_var_set_bool(panel->by_settings, options->by_settings);
    (void)tb_var_set_bool(panel->output_4k, options->output_4k);
    (void)tb_var_set_bool(panel->moving, options->moving);
    (void)tb_var_set_bool(panel->tour, options->tour);
    panel_name_preset(panel);
}

void courtyard_panel_next_preset(courtyard_panel *panel)
{
    const size_t found = panel_find_preset(panel->options);
    const size_t next =
        found == COURTYARD_PRESET_COUNT ? 0u : (found + 1u) % COURTYARD_PRESET_COUNT;

    panel->options->shadows = courtyard_presets[next].shadows;
    panel->options->ray_tracing = courtyard_presets[next].ray_tracing;
    panel->options->upscaling = courtyard_presets[next].upscaling;
    panel->options->dlss = courtyard_presets[next].dlss;
    courtyard_panel_refresh(panel);
}

/* A widget changed a variable: take them all. */
static void panel_on_change(const tb_gui_event *event, void *user)
{
    courtyard_panel *const panel = user;
    courtyard_options *const options = panel->options;

    (void)event;
    options->shadows = (courtyard_level)tb_var_get_int(panel->shadows);
    options->ray_tracing = (courtyard_level)tb_var_get_int(panel->ray_tracing);
    options->upscaling = (courtyard_level)tb_var_get_int(panel->upscaling);
    options->dlss = (courtyard_level)tb_var_get_int(panel->dlss);
    options->reconstruction = tb_var_get_bool(panel->reconstruction);
    options->occlusion = tb_var_get_bool(panel->occlusion);
    options->screen_reflections = tb_var_get_bool(panel->screen_reflections);
    options->exposure = tb_var_get_bool(panel->exposure);
    options->film = tb_var_get_bool(panel->film);
    options->mist = tb_var_get_bool(panel->mist);
    options->fire = tb_var_get_bool(panel->fire);
    options->lens = tb_var_get_bool(panel->lens);
    options->marks = tb_var_get_bool(panel->marks);
    options->generation = panel_generations[tb_var_get_int(panel->generation)];
    options->latency = (tb_latency_mode)tb_var_get_int(panel->latency_mode);
    options->sky = (courtyard_sky)tb_var_get_int(panel->sky);
    options->hdr = tb_var_get_bool(panel->hdr);
    options->fair = tb_var_get_bool(panel->fair);
    options->by_settings = tb_var_get_bool(panel->by_settings);
    options->output_4k = tb_var_get_bool(panel->output_4k);
    options->moving = tb_var_get_bool(panel->moving);
    options->tour = tb_var_get_bool(panel->tour);
    panel_name_preset(panel);
}

static void panel_on_preset(const tb_gui_event *event, void *user)
{
    (void)event;
    courtyard_panel_next_preset(user);
}

static void panel_on_measure(const tb_gui_event *event, void *user)
{
    courtyard_panel *const panel = user;

    (void)event;
    panel->options->measuring = !panel->options->measuring;
}

/* ---------------------------------------------------------------------------
 * Building it.
 * ------------------------------------------------------------------------- */

static void panel_place(tb_widget widget, int32_t row, int32_t column, int32_t span)
{
    (void)tb_grid(widget, &(tb_grid_options){.row = row,
                                             .column = column,
                                             .column_span = span,
                                             .sticky = TB_STICKY_W | TB_STICKY_E,
                                             .padx = {0.0f, column == 0 ? PANEL_GAP : 0.0f},
                                             .pady = {0.0f, PANEL_GAP}});
}

static void panel_add_choice(courtyard_panel *panel, tb_widget form, int32_t row, const char *title,
                             const char *values, tb_var variable)
{
    panel_place(tb_label(form, &(tb_label_desc){.text = title}), row, 0, 1);
    panel_place(tb_segmented(form, &(tb_segmented_desc){.values = values,
                                                        .variable = variable,
                                                        .command = panel_on_change,
                                                        .user = panel}),
                row, 1, 1);
}

static void panel_add_switch(courtyard_panel *panel, tb_widget form, int32_t row, const char *title,
                             tb_var variable)
{
    panel_place(tb_switch(form, &(tb_switch_desc){.text = title,
                                                  .variable = variable,
                                                  .command = panel_on_change,
                                                  .user = panel}),
                row, 0, 2);
}

static void panel_build(courtyard_panel *panel)
{
    static const char levels[] = "Off\nLow\nMedium\nHigh\nUltra";
    const tb_widget form = tb_frame(tb_gui_root(panel->gui),
                                    &(tb_frame_desc){.padding = PANEL_PADDING, .background = true});
    int32_t row = 0;

    (void)tb_grid(form, &(tb_grid_options){.sticky = TB_STICKY_N | TB_STICKY_W,
                                           .padx = {PANEL_PADDING, 0.0f},
                                           .pady = {PANEL_PADDING, 0.0f}});
    panel->shadows = tb_var_int(panel->gui, 0);
    panel->ray_tracing = tb_var_int(panel->gui, 0);
    panel->upscaling = tb_var_int(panel->gui, 0);
    panel->dlss = tb_var_int(panel->gui, 0);
    panel->reconstruction = tb_var_bool(panel->gui, false);
    panel->occlusion = tb_var_bool(panel->gui, false);
    panel->screen_reflections = tb_var_bool(panel->gui, false);
    panel->exposure = tb_var_bool(panel->gui, false);
    panel->film = tb_var_bool(panel->gui, false);
    panel->mist = tb_var_bool(panel->gui, false);
    panel->fire = tb_var_bool(panel->gui, false);
    panel->lens = tb_var_bool(panel->gui, false);
    panel->marks = tb_var_bool(panel->gui, false);
    panel->generation = tb_var_int(panel->gui, 0);
    panel->latency_mode = tb_var_int(panel->gui, 0);
    panel->sky = tb_var_int(panel->gui, 0);
    panel->hdr = tb_var_bool(panel->gui, false);
    panel->fair = tb_var_bool(panel->gui, false);
    panel->by_settings = tb_var_bool(panel->gui, false);
    panel->output_4k = tb_var_bool(panel->gui, false);
    panel->moving = tb_var_bool(panel->gui, false);
    panel->tour = tb_var_bool(panel->gui, false);
    panel_place(tb_label(form, &(tb_label_desc){.text = "H hides this panel, and shows it again",
                                                .anchor = TB_GUI_ANCHOR_W}),
                row++, 0, 2);
    panel->preset = tb_button(form, &(tb_button_desc){.command = panel_on_preset, .user = panel});
    panel_place(panel->preset, row++, 0, 2);
    panel_add_choice(panel, form, row++, "Ray tracing (R, Shift+R)", levels, panel->ray_tracing);
    panel_add_choice(panel, form, row++, "Shadow maps (S)", levels, panel->shadows);
    panel_add_choice(panel, form, row++, "DLSS (D, Shift+D)", levels, panel->dlss);
    panel_add_choice(panel, form, row++, "Else upscaling (U)", levels, panel->upscaling);
    panel_add_choice(panel, form, row++, "Frame generation (G)", "Off\n2x\n3x\n4x\nAuto",
                     panel->generation);
    panel_add_choice(panel, form, row++, "Low latency (L)", "Off\nOn\nBoost", panel->latency_mode);
    panel_add_choice(panel, form, row++, "Sky (K)", "Day\nSunset\nNight", panel->sky);
    panel_add_switch(panel, form, row++, "DLSS denoises the rays: Ray Reconstruction (N)",
                     panel->reconstruction);
    panel_add_switch(panel, form, row++, "Ambient occlusion, where rays trace no bounced light (A)",
                     panel->occlusion);
    panel_add_switch(panel, form, row++, "Reflect the screen, where rays trace no reflections (E)",
                     panel->screen_reflections);
    panel_add_switch(panel, form, row++, "Automatic exposure (X)", panel->exposure);
    panel_add_switch(panel, form, row++, "Film camera: bloom, blur, grading, grain (B)",
                     panel->film);
    panel_add_switch(panel, form, row++, "Lens: only the middle is sharp (Q)", panel->lens);
    panel_add_switch(panel, form, row++, "Mist, and beams of light in it (J)", panel->mist);
    panel_add_switch(panel, form, row++, "Fire, sparks, smoke and dust (I)", panel->fire);
    panel_add_switch(panel, form, row++, "Marks: scorches, puddles, chips, footprints (Z)",
                     panel->marks);
    panel_add_switch(panel, form, row++, "High dynamic range (O)", panel->hdr);
    panel_add_switch(panel, form, row++, "The fair: many lights, visitors and glass (F)",
                     panel->fair);
    panel_add_switch(panel, form, row++, "By the options menu's settings, not the levels (V)",
                     panel->by_settings);
    panel_add_switch(panel, form, row++, "Draw 3840 x 2160, whatever the window's size",
                     panel->output_4k);
    panel_add_switch(panel, form, row++, "Move (Space)", panel->moving);
    panel_add_switch(panel, form, row++, "Tour (T); drag to look, wheel to come nearer",
                     panel->tour);
    panel->measure = tb_button(form, &(tb_button_desc){.text = "Measure every setting (M)",
                                                       .command = panel_on_measure,
                                                       .user = panel});
    panel_place(panel->measure, row++, 0, 2);
    panel_place(tb_separator(form, &(tb_separator_desc){0}), row++, 0, 2);
    panel->summary = tb_label(
        form,
        &(tb_label_desc){.text = "", .anchor = TB_GUI_ANCHOR_W, .wrap_length = PANEL_TEXT_WIDTH});
    panel_place(panel->summary, row++, 0, 2);
    panel->names = tb_label(form, &(tb_label_desc){.text = "", .anchor = TB_GUI_ANCHOR_W});
    panel_place(panel->names, row, 0, 1);
    panel->values = tb_label(form, &(tb_label_desc){.text = "", .anchor = TB_GUI_ANCHOR_W});
    panel_place(panel->values, row, 1, 1);
}

courtyard_panel *courtyard_panel_create(tb_host_context *context, courtyard_options *options)
{
    tb_gui *const gui = tb_host_context_create_gui(context);
    courtyard_panel *panel = NULL;

    if (gui == NULL)
    {
        return NULL;
    }
    panel = tb_calloc(1, sizeof(*panel));
    panel->options = options;
    panel->gui = gui;
    panel_build(panel);
    courtyard_panel_refresh(panel);
    return panel;
}

void courtyard_panel_destroy(tb_host_context *context, courtyard_panel *panel)
{
    if (panel == NULL)
    {
        return;
    }
    tb_host_context_destroy_gui(context, panel->gui);
    tb_free(panel);
}

bool courtyard_panel_event(courtyard_panel *panel, const tb_window_event *event)
{
    tb_gui_feed_event(panel->gui, event);
    return tb_gui_wants_mouse(panel->gui);
}

/* ---------------------------------------------------------------------------
 * What it says.
 * ------------------------------------------------------------------------- */

/* What rays trace, or why they do not. */
static const char *panel_name_rays(const courtyard_panel *panel, const tb_renderer_quality *quality,
                                   const tb_renderer_capabilities *capabilities)
{
    if (!panel->options->by_settings && panel->options->ray_tracing == COURTYARD_OFF)
    {
        return "off";
    }
    if (!capabilities->ray_tracing)
    {
        return capabilities->ray_tracing_reason;
    }
    if (quality->path_tracing)
    {
        return "shadows, and paths of light";
    }
    if (quality->ray_bounce)
    {
        return "shadows, reflections, bounced light";
    }
    if (quality->ray_reflections)
    {
        return "shadows, reflections";
    }
    return quality->ray_shadows ? "shadows" : "off";
}

/* Where the shadows come from. */
static const char *panel_name_shadows(const tb_renderer_quality *quality)
{
    if (quality->ray_shadows)
    {
        return "traced";
    }
    return quality->shadow_size > 0 ? "cascaded maps" : "none";
}

/* The range of light the frame is shown in, or why it is not the high one. */
static void panel_name_range(const tb_renderer *renderer, char *text, size_t capacity)
{
    tb_renderer_hdr_output_status status = {0};

    tb_renderer_hdr_output_status_of(renderer, &status);
    if (status.running)
    {
        (void)tb_fmt_buffer(text, capacity, "high, white %.0f nits, up to %.0f",
                            (double)status.white, (double)status.peak);
        return;
    }
    (void)tb_fmt_buffer(text, capacity, "standard%s%s", status.why_not != NULL ? "; " : "",
                        status.why_not != NULL ? status.why_not : "");
}

/* What shortens the wait from input to its frame. */
static const char *panel_name_latency(const tb_renderer_latency_status *latency)
{
    if (latency->mode == TB_LATENCY_OFF)
    {
        return "off";
    }
    if (latency->running != NULL)
    {
        return latency->running->title;
    }
    return "the engine's";
}

/* What makes the frames between the rendered ones, and how many, or why none
 * does. `seen` is whether any was shown: a generator may make none by its own
 * lights, as for a window behind another. */
static void panel_name_generation(const tb_renderer_generation_status *generation, bool seen,
                                  char *text, size_t capacity)
{
    if (generation->resting != NULL)
    {
        (void)tb_fmt_buffer(text, capacity, "none now, %s", generation->resting);
    }
    else if (generation->running != NULL && !seen)
    {
        (void)tb_fmt_buffer(text, capacity, "none lately by %s", generation->running->title);
    }
    else if (generation->running != NULL)
    {
        (void)tb_fmt_buffer(text, capacity, "%u each by %s", generation->generated,
                            generation->running->title);
    }
    else
    {
        (void)tb_fmt_buffer(text, capacity, "%s",
                            generation->why_not.message[0] != '\0' ? generation->why_not.message
                                                                   : "off");
    }
}

static void panel_read_summary(tb_host_context *context, courtyard_panel *panel)
{
    tb_renderer *const renderer = tb_host_context_renderer(context);
    const tb_viewport viewport = tb_renderer_viewport(renderer);
    const uint32_t output_width =
        viewport.target_width != 0 ? viewport.target_width : viewport.width;
    const uint32_t output_height =
        viewport.target_height != 0 ? viewport.target_height : viewport.height;
    const double each = panel->since_reading / (double)panel->frames;
    tb_rhi_device_info info = {0};
    tb_renderer_quality quality = {0};
    tb_renderer_capabilities capabilities = {0};
    tb_renderer_upscaler_status upscaler = {0};
    tb_renderer_latency_status latency = {0};
    tb_renderer_generation_status generation = {0};
    char generated[PANEL_REASON_CAPACITY] = {0};
    char range[PANEL_REASON_CAPACITY] = {0};
    const char *running = NULL;
    uint32_t width = 0;
    uint32_t height = 0;

    tb_rhi_device_info_of(tb_renderer_device(renderer), &info);
    tb_renderer_render_size(renderer, &width, &height);
    tb_renderer_quality_of(renderer, &quality);
    tb_renderer_capabilities_of(renderer, &capabilities);
    tb_renderer_upscaler_status_of(renderer, &upscaler);
    tb_renderer_latency_status_of(renderer, &latency);
    tb_renderer_generation_status_of(renderer, &generation);
    panel_name_range(renderer, range, sizeof(range));
    /* A swap chain made again counts on, and a renderer made again begins at 0. */
    const uint64_t shown = generation.shown >= panel->shown ? generation.shown - panel->shown : 0u;
    panel->shown = generation.shown;
    panel_name_generation(&generation, shown > panel->frames + PANEL_FEW_FRAMES, generated,
                          sizeof(generated));
    running = width < output_width ? "the engine's, temporal" : "none; temporal anti-aliasing";
    if (upscaler.running != NULL)
    {
        running = upscaler.denoised ? "NVIDIA DLSS, Ray Reconstruction" : upscaler.running->title;
    }
    (void)tb_fmt_buffer(
        panel->text, sizeof(panel->text),
        "Rendered: %.0f frames a second, %.2f ms each\n"
        "Shown: %.0f frames a second\nGenerated: %s\n"
        "From input to drawn: %.1f ms; low latency: %s\n"
        "Drawn at %u x %u, shown at %u x %u\nRange: %s\n"
        "Rays: %s\nShadows: %s; upscaler: %s\n%s, %s%s%s",
        1.0 / each, each * 1000.0, (double)shown / panel->since_reading, generated,
        panel->latency * 1000.0 / (double)panel->frames, panel_name_latency(&latency), width,
        height, output_width, output_height, range, panel_name_rays(panel, &quality, &capabilities),
        panel_name_shadows(&quality), running, info.adapter, tb_rhi_backend_name(info.backend),
        upscaler.why_not.message[0] != '\0' ? "\nNo DLSS: " : "", upscaler.why_not.message);
    (void)tb_widget_set_text(panel->summary, panel->text);
}

static void panel_read_passes(tb_host_context *context, courtyard_panel *panel)
{
    const tb_render_graph *const graph = tb_renderer_graph(tb_host_context_renderer(context));
    tb_render_graph_timing timings[PANEL_PASSES] = {0};
    const size_t count = tb_render_graph_timings(graph, timings, PANEL_PASSES);
    size_t length = 0;

    if (count == 0)
    {
        (void)tb_widget_set_text(panel->names, "This backend does not time the GPU.");
        (void)tb_widget_set_text(panel->values, "");
        return;
    }
    const size_t named = count < PANEL_PASSES ? count : PANEL_PASSES;
    const double whole = tb_render_graph_gpu_seconds(graph);
    char times[PANEL_TEXT_CAPACITY] = {0};
    size_t times_length = 0;
    double listed = 0.0;

    length = tb_fmt_buffer(panel->text, sizeof(panel->text), "GPU, the whole frame");
    times_length = tb_fmt_buffer(times, sizeof(times), "%.2f ms", whole * 1000.0);
    for (size_t index = 0; index < named; index++)
    {
        if (timings[index].seconds < PANEL_LEAST_SECONDS)
        {
            continue;
        }
        listed += timings[index].seconds;
        length += tb_fmt_buffer(panel->text + length, sizeof(panel->text) - length, "\n%s",
                                timings[index].name);
        times_length += tb_fmt_buffer(times + times_length, sizeof(times) - times_length,
                                      "\n%.2f ms", timings[index].seconds * 1000.0);
    }
    (void)tb_fmt_buffer(panel->text + length, sizeof(panel->text) - length, "\nthe rest");
    (void)tb_fmt_buffer(times + times_length, sizeof(times) - times_length, "\n%.2f ms",
                        (whole > listed ? whole - listed : 0.0) * 1000.0);
    (void)tb_widget_set_text(panel->names, panel->text);
    (void)tb_widget_set_text(panel->values, times);
}

void courtyard_panel_draw(tb_host_context *context, courtyard_panel *panel,
                          const tb_host_time *time, bool shown)
{
    tb_renderer *const renderer = tb_host_context_renderer(context);
    const tb_engine_settings *const engine = tb_host_context_engine_settings(context);
    const tb_viewport viewport = tb_renderer_viewport(renderer);
    tb_renderer_latency_status latency = {0};

    panel->since_reading += time->frame_seconds;
    tb_renderer_latency_status_of(renderer, &latency);
    panel->latency += latency.last.complete_seconds;
    panel->frames++;
    if (panel->since_reading >= PANEL_REFRESH_SECONDS)
    {
        panel_read_summary(context, panel);
        panel_read_passes(context, panel);
        panel->since_reading = 0.0;
        panel->latency = 0.0;
        panel->frames = 0;
    }
    if (!shown)
    {
        return;
    }
    /* The same size on the screen whichever design the frame has: the 4K
     * output's units are half as large as the host's. */
    (void)tb_gui_follow_look_settings(panel->gui, engine);
    tb_gui_set_scale(panel->gui, PANEL_SCALE * viewport.design_size.y / PANEL_DESIGN_HEIGHT);
    tb_gui_set_viewport(panel->gui, &viewport);
    tb_gui_update(panel->gui, time->frame_seconds);
    tb_gui_draw(panel->gui, renderer);
}
