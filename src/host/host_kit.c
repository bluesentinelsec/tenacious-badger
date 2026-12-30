/* The host's kit: a kit scene as a scene of the host. It gives the scene the
 * renderer, the fonts of the catalog's roles and a shader compiler; flies
 * the camera while the right mouse button is held (W A S D, Q and E down
 * and up, Shift faster, the wheel the speed); and draws the inspector and
 * the frame time over the scene. */
#include "badger/host_kit.h"

#include "host_kit_inspector.h"
#include "host_kit_scene.h"

#include "badger/arena.h"
#include "badger/canvas.h"
#include "badger/d3dcompiler.h"
#include "badger/dxc.h"
#include "badger/fmt.h"
#include "badger/math.h"
#include "badger/memory.h"
#include "badger/rhi_shader_library.h"
#include "badger/shader.h"
#include "badger/str.h"

#include <math.h>
#include <string.h>

/* Seconds between changes of the frame time drawn on screen, and how much
 * of each frame's time goes into the average it shows. */
#define TB_HOST_KIT_SHOW_SECONDS 0.25
#define TB_HOST_KIT_SHOW_WEIGHT 0.1
/* The frame time's text: its size, and its margin from the window's corner,
 * in logical units. */
#define TB_HOST_KIT_STATUS_SIZE 13.0f
#define TB_HOST_KIT_STATUS_MARGIN 8.0f
#define TB_HOST_KIT_STATUS_LAYER 1000
#define TB_HOST_KIT_STATUS_CAPACITY 96

/* The fly camera: radians a unit of mouse motion turns it, meters a second
 * it moves, and how much Shift and a notch of the wheel change that. */
#define TB_HOST_KIT_LOOK_SPEED 0.0025f
#define TB_HOST_KIT_MOVE_SPEED 4.0f
#define TB_HOST_KIT_FAST 4.0f
#define TB_HOST_KIT_WHEEL_STEP 1.2f
#define TB_HOST_KIT_LEAST_SPEED 0.1f
#define TB_HOST_KIT_MOST_SPEED 200.0f
#define TB_HOST_KIT_MOST_PITCH 1.55f
/* Where the fly camera starts: above and behind the shapes, looking down. */
#define TB_HOST_KIT_START_HEIGHT 2.2f
#define TB_HOST_KIT_START_DISTANCE 5.5f
#define TB_HOST_KIT_START_PITCH -0.3f

/* The keys the fly camera reads, held or not. */
typedef enum tb_host_kit_key
{
    TB_HOST_KIT_FORWARD,
    TB_HOST_KIT_BACK,
    TB_HOST_KIT_LEFT,
    TB_HOST_KIT_RIGHT,
    TB_HOST_KIT_DOWN,
    TB_HOST_KIT_UP,
    TB_HOST_KIT_FASTER,
    TB_HOST_KIT_KEY_COUNT
} tb_host_kit_key;

/* A kit scene as the host holds it. */
typedef struct tb_host_kit_run
{
    tb_host_kit box;
    const tb_host_kit_scene *scene;
    void *state;
    bool made; /* the scene's create succeeded, and its destroy is owed */
    tb_host_kit_inspector *inspector;
    const char *name;
    bool overlays; /* the inspector and the frame time are drawn */
    /* The fly camera. */
    float yaw;
    float pitch;
    float speed;
    bool looking;
    bool held[TB_HOST_KIT_KEY_COUNT];
    /* The frame time drawn on screen: an average, and when it last changed. */
    double clock;
    double average;
    double shown;
    char status_line[TB_HOST_KIT_STATUS_CAPACITY];
    bool drew; /* a frame was drawn, whose statistics the inspector reads */
} tb_host_kit_run;

/* ---------------------------------------------------------------------------
 * Shaders and pipelines.
 * ------------------------------------------------------------------------- */

static tb_shader_stage tb_host_kit_stage(tb_rhi_stage stage)
{
    switch (stage)
    {
    case TB_RHI_STAGE_VERTEX:
        return TB_SHADER_STAGE_VERTEX;
    case TB_RHI_STAGE_PIXEL:
        return TB_SHADER_STAGE_PIXEL;
    case TB_RHI_STAGE_COMPUTE:
        break;
    }
    return TB_SHADER_STAGE_COMPUTE;
}

bool tb_host_kit_shader(tb_host_kit *box, const char *path, const char *source, const char *entry,
                        tb_rhi_stage stage, tb_rhi_shader *shader)
{
    const void *code = NULL;
    size_t size = 0;
    const tb_shader_file file = {path, source, tb_str_length(source)};
    tb_shader_compile_request request = TB_ZERO;
    tb_shader_compiled compiled = TB_ZERO;
    tb_arena *const arena = tb_arena_create(0);
    tb_rhi_error error = TB_RHI_ERROR_INIT;
    bool made = false;

    if (box->no_compiler[0] != '\0')
    {
        (void)tb_fmt_print_error("%s: %s compiles its shaders as it runs, and %s\n",
                                 tb_host_context_name(box->context), path, box->no_compiler);
        goto done;
    }
    request.source.path = path;
    request.source.files = &file;
    request.source.file_count = 1;
    request.entry_point = entry;
    request.stage = tb_host_kit_stage(stage);
    request.target = tb_rhi_backend_shader_target(box->info.backend);
    request.dxc = box->dxc;
    request.d3dcompiler = box->d3dcompiler;
    if (tb_shader_compile(&request, arena, &compiled) != TB_SHADER_OK)
    {
        for (size_t index = 0; index < compiled.diagnostic_count; index++)
        {
            char line[512] = {0};
            (void)tb_shader_diagnostic_format(&compiled.diagnostics[index], line, sizeof(line));
            (void)tb_fmt_print_error("%s: %s\n", tb_host_context_name(box->context), line);
        }
        goto done;
    }
    /* The null backend runs nothing, so the checked source stands in. */
    code = compiled.code != NULL ? compiled.code : (const void *)source;
    size = compiled.code != NULL ? compiled.code_size : file.length;
    if (tb_rhi_shader_create_compiled(box->device, &request, code, size, shader, &error) !=
        TB_RHI_OK)
    {
        (void)tb_fmt_print_error("%s: %s %s: %s\n", tb_host_context_name(box->context), path, entry,
                                 error.message);
        goto done;
    }
    made = true;
done:
    tb_arena_destroy(arena);
    return made;
}

tb_rhi_graphics_pipeline_desc tb_host_kit_pipeline_desc(const tb_host_kit *box)
{
    tb_rhi_graphics_pipeline_desc desc = TB_ZERO;

    tb_renderer_target_formats(box->renderer, &desc.colors[0], &desc.depth);
    desc.color_count = 1;
    desc.depth_test = true;
    desc.depth_write = true;
    desc.depth_compare = TB_RHI_COMPARE_GREATER; /* reversed depth */
    return desc;
}

bool tb_host_kit_pipeline(tb_host_kit *box, const char *path, const char *source,
                          tb_rhi_graphics_pipeline_desc *desc, tb_rhi_pipeline *pipeline)
{
    bool made =
        tb_host_kit_shader(box, path, source, "MainVS", TB_RHI_STAGE_VERTEX, &desc->vertex) &&
        tb_host_kit_shader(box, path, source, "MainPS", TB_RHI_STAGE_PIXEL, &desc->pixel);
    tb_rhi_error error = TB_RHI_ERROR_INIT;

    if (made && tb_rhi_graphics_pipeline_create(box->device, desc, pipeline, &error) != TB_RHI_OK)
    {
        made = false;
        (void)tb_fmt_print_error("%s: %s: %s\n", tb_host_context_name(box->context), path,
                                 error.message);
    }
    tb_rhi_shader_destroy(box->device, desc->vertex);
    tb_rhi_shader_destroy(box->device, desc->pixel);
    return made;
}

/* ---------------------------------------------------------------------------
 * Fonts and compilers.
 * ------------------------------------------------------------------------- */

/* Open the fonts every scene may draw with: the engine catalog's roles, at
 * their own sizes. A build that carries none of them draws no text. */
static void tb_host_kit_open_fonts(tb_host_kit *box)
{
    static const tb_font_role roles[TB_HOST_KIT_FONT_COUNT] = {
        TB_ENTRY(TB_HOST_KIT_FONT_UI, TB_FONT_ROLE_UI),
        TB_ENTRY(TB_HOST_KIT_FONT_BODY, TB_FONT_ROLE_BODY),
        TB_ENTRY(TB_HOST_KIT_FONT_HEADING, TB_FONT_ROLE_HEADING),
        TB_ENTRY(TB_HOST_KIT_FONT_MONOSPACE, TB_FONT_ROLE_MONOSPACE),
        TB_ENTRY(TB_HOST_KIT_FONT_PIXEL, TB_FONT_ROLE_PIXEL),
    };

    box->catalog = tb_font_catalog_create(NULL);
    for (size_t font = 0; font < TB_HOST_KIT_FONT_COUNT; font++)
    {
        size_t index = 0;
        tb_font_info info = {0};
        box->specs[font] = tb_font_spec_of_role(box->catalog, roles[font]);
        if (!tb_font_catalog_find_spec(box->catalog, box->specs[font], &index) ||
            !tb_font_catalog_open(box->catalog, index, NULL, &box->fonts[font]))
        {
            continue;
        }
        tb_font_catalog_get_info(box->catalog, index, &info);
        if (font == TB_HOST_KIT_FONT_PIXEL)
        {
            box->pixel_size = (float)info.pixel_size;
        }
    }
}

static void tb_host_kit_close_fonts(tb_host_kit *box)
{
    for (size_t font = 0; font < TB_HOST_KIT_FONT_COUNT; font++)
    {
        if (box->fonts[font] != NULL)
        {
            tb_canvas_forget_font(box->renderer, box->fonts[font]);
        }
        tb_font_close(box->fonts[font]);
        box->fonts[font] = NULL;
    }
    tb_font_catalog_destroy(box->catalog);
    box->catalog = NULL;
}

/* The compiler of the backend's shaders, for the scenes that compile their
 * own (the renderer's come from its shader libraries). Without one, as on a
 * machine without the Windows SDK or under Proton, which has no DXC, or with
 * shaders.runtime_compile off, those scenes say why they cannot be drawn and
 * every other scene still is. */
static void tb_host_kit_open_compiler(tb_host_kit *box)
{
    const bool needs_dxc = box->info.backend == TB_RHI_BACKEND_D3D12;
    const bool needs_d3dcompiler = box->info.backend == TB_RHI_BACKEND_D3D11;
    tb_dxc_error dxc_error = TB_DXC_ERROR_INIT;
    tb_d3dcompiler_error d3dcompiler_error = TB_D3DCOMPILER_ERROR_INIT;

    box->no_compiler[0] = '\0';
    if (!needs_dxc && !needs_d3dcompiler && box->info.backend != TB_RHI_BACKEND_METAL)
    {
        return;
    }
    if (!tb_setting_boolean(box->engine->shaders.runtime_compile))
    {
        (void)tb_fmt_buffer(box->no_compiler, sizeof(box->no_compiler),
                            "shaders.runtime_compile is off");
    }
    else if (needs_dxc && tb_dxc_open(&box->dxc, &dxc_error) != TB_DXC_OK)
    {
        (void)tb_fmt_buffer(box->no_compiler, sizeof(box->no_compiler), "%s", dxc_error.message);
    }
    else if (needs_d3dcompiler &&
             tb_d3dcompiler_open(&box->d3dcompiler, &d3dcompiler_error) != TB_D3DCOMPILER_OK)
    {
        /* coverage-off: D3DCompiler is part of Windows */
        (void)tb_fmt_buffer(box->no_compiler, sizeof(box->no_compiler), "%s",
                            d3dcompiler_error.message);
        /* coverage-on */
    }
}

static void tb_host_kit_close_compiler(tb_host_kit *box)
{
    tb_dxc_close(box->dxc);
    box->dxc = NULL;
    tb_d3dcompiler_close(box->d3dcompiler);
    box->d3dcompiler = NULL;
}

/* The device and its backend, again, and the backend's compiler. */
static void tb_host_kit_follow_device(tb_host_kit *box)
{
    box->device = tb_renderer_device(box->renderer);
    tb_rhi_device_info_of(box->device, &box->info);
    tb_host_kit_close_compiler(box);
    tb_host_kit_open_compiler(box);
}

/* ---------------------------------------------------------------------------
 * The fly camera.
 * ------------------------------------------------------------------------- */

static void tb_host_kit_hold(tb_host_kit_run *run, tb_key key, bool down)
{
    static const tb_key keys[TB_HOST_KIT_KEY_COUNT] = {
        TB_ENTRY(TB_HOST_KIT_FORWARD, TB_KEY_W),        TB_ENTRY(TB_HOST_KIT_BACK, TB_KEY_S),
        TB_ENTRY(TB_HOST_KIT_LEFT, TB_KEY_A),           TB_ENTRY(TB_HOST_KIT_RIGHT, TB_KEY_D),
        TB_ENTRY(TB_HOST_KIT_DOWN, TB_KEY_Q),           TB_ENTRY(TB_HOST_KIT_UP, TB_KEY_E),
        TB_ENTRY(TB_HOST_KIT_FASTER, TB_KEY_LEFT_SHIFT)};

    for (size_t index = 0; index < TB_HOST_KIT_KEY_COUNT; index++)
    {
        if (keys[index] == key)
        {
            run->held[index] = down;
        }
    }
}

static void tb_host_kit_look(tb_host_kit_run *run, bool looking)
{
    if (looking == run->looking)
    {
        return;
    }
    /* Where the system has no relative mode, the camera does not turn. */
    run->looking =
        tb_window_set_relative_mouse(run->box.window, looking, NULL) == TB_WINDOW_OK && looking;
}

static void tb_host_kit_fly(tb_host_kit_run *run, double seconds)
{
    tb_camera *const camera = &run->box.camera;
    const tb_quat turn =
        tb_quat_mul(tb_quat_from_axis_angle(TB_LITERAL(tb_vec3){0, 1, 0}, run->yaw),
                    tb_quat_from_axis_angle(TB_LITERAL(tb_vec3){1, 0, 0}, run->pitch));
    const float fast = run->held[TB_HOST_KIT_FASTER] ? TB_HOST_KIT_FAST : 1.0f;
    const float step = run->speed * fast * (float)seconds;
    tb_vec3 move = {0};

    camera->orientation = turn;
    move.z -= run->held[TB_HOST_KIT_FORWARD] ? 1.0f : 0.0f;
    move.z += run->held[TB_HOST_KIT_BACK] ? 1.0f : 0.0f;
    move.x -= run->held[TB_HOST_KIT_LEFT] ? 1.0f : 0.0f;
    move.x += run->held[TB_HOST_KIT_RIGHT] ? 1.0f : 0.0f;
    move = tb_quat_rotate(turn, tb_vec3_normalize(move));
    move.y += run->held[TB_HOST_KIT_UP] ? 1.0f : 0.0f;
    move.y -= run->held[TB_HOST_KIT_DOWN] ? 1.0f : 0.0f;
    camera->position = tb_vec3_add(camera->position, tb_vec3_scale(move, step));
}

/* Let go of every key, and of the mouse. */
static void tb_host_kit_release(tb_host_kit_run *run)
{
    memset(run->held, 0, sizeof(run->held));
    tb_host_kit_look(run, false);
}

/* The fly camera's events: the right mouse button, the mouse's motion while
 * it is held, the wheel, and the keys. */
static bool tb_host_kit_fly_event(tb_host_kit_run *run, const tb_window_event *event)
{
    const tb_window_event_type type = event->type;

    if (type == TB_WINDOW_EVENT_KEY_DOWN || type == TB_WINDOW_EVENT_KEY_UP)
    {
        tb_host_kit_hold(run, event->key, type == TB_WINDOW_EVENT_KEY_DOWN);
        return false;
    }
    if ((type == TB_WINDOW_EVENT_MOUSE_BUTTON_DOWN || type == TB_WINDOW_EVENT_MOUSE_BUTTON_UP) &&
        event->button == TB_MOUSE_BUTTON_RIGHT)
    {
        tb_host_kit_look(run, type == TB_WINDOW_EVENT_MOUSE_BUTTON_DOWN);
        return false;
    }
    if (type == TB_WINDOW_EVENT_MOUSE_RELATIVE_MOTION)
    {
        run->yaw -= (float)event->delta_x * TB_HOST_KIT_LOOK_SPEED;
        run->pitch -= (float)event->delta_y * TB_HOST_KIT_LOOK_SPEED;
        run->pitch = tb_clamp(run->pitch, -TB_HOST_KIT_MOST_PITCH, TB_HOST_KIT_MOST_PITCH);
        return true;
    }
    if (type == TB_WINDOW_EVENT_MOUSE_WHEEL)
    {
        run->speed = tb_clamp(run->speed * powf(TB_HOST_KIT_WHEEL_STEP, (float)event->delta_y),
                              TB_HOST_KIT_LEAST_SPEED, TB_HOST_KIT_MOST_SPEED);
        return true;
    }
    if (type == TB_WINDOW_EVENT_FOCUS_LOST)
    {
        tb_host_kit_release(run);
    }
    return false;
}

/* ---------------------------------------------------------------------------
 * The frame time.
 * ------------------------------------------------------------------------- */

static void tb_host_kit_report(tb_host_kit_run *run, double seconds)
{
    run->clock += seconds;
    if (run->average == 0.0)
    {
        run->average = seconds;
    }
    else
    {
        run->average += (seconds - run->average) * TB_HOST_KIT_SHOW_WEIGHT;
    }
    if (run->status_line[0] != '\0' && run->clock - run->shown < TB_HOST_KIT_SHOW_SECONDS)
    {
        return;
    }
    (void)tb_fmt_buffer(run->status_line, sizeof(run->status_line),
                        "%.2f ms a frame (%.0f a second)", run->average * 1000.0,
                        run->average > 0.0 ? 1.0 / run->average : 0.0);
    run->shown = run->clock;
}

/* The frame time, in the bottom left corner over everything. */
static void tb_host_kit_draw_status(tb_host_kit_run *run)
{
    tb_renderer *const renderer = run->box.renderer;
    const tb_font *const font = run->box.fonts[TB_HOST_KIT_FONT_UI];
    const tb_text line = tb_text_from_cstr(run->status_line);
    const tb_canvas_view view = tb_canvas_view_logical(renderer);
    uint32_t width = 0;
    uint32_t height = 0;

    if (font == NULL)
    {
        return; /* a build of the engine that carries no fonts */
    }
    tb_renderer_size(renderer, &width, &height);
    tb_canvas_set_view(renderer, &view);
    tb_canvas_set_layer(renderer, TB_HOST_KIT_STATUS_LAYER);
    const tb_vec2 size =
        tb_canvas_measure_text(renderer, font, line, TB_HOST_KIT_STATUS_SIZE, NULL);
    const tb_vec2 at = {TB_HOST_KIT_STATUS_MARGIN * 2.0f,
                        (float)height / view.scale - TB_HOST_KIT_STATUS_MARGIN * 2.0f - size.y};
    tb_canvas_fill_rounded_rect(
        renderer,
        TB_LITERAL(tb_canvas_rect){TB_HOST_KIT_STATUS_MARGIN, at.y - TB_HOST_KIT_STATUS_MARGIN,
                                   size.x + TB_HOST_KIT_STATUS_MARGIN * 2.0f,
                                   size.y + TB_HOST_KIT_STATUS_MARGIN * 2.0f},
        6.0f, TB_LITERAL(tb_vec4){0.0f, 0.0f, 0.0f, 0.6f});
    tb_canvas_draw_text(renderer, font, line, TB_HOST_KIT_STATUS_SIZE, at,
                        TB_LITERAL(tb_vec4){0.9f, 0.95f, 1.0f, 1.0f}, NULL);
}

/* ---------------------------------------------------------------------------
 * The scene.
 * ------------------------------------------------------------------------- */

/* Make the scene; on failure, release what it made, as its destroy does. */
static bool tb_host_kit_make_scene(tb_host_kit_run *run)
{
    run->state = NULL;
    run->made = run->scene->create(&run->box, &run->state);
    if (!run->made)
    {
        run->scene->destroy(&run->box, run->state);
        run->state = NULL;
    }
    return run->made;
}

bool tb_host_kit_create(tb_host_context *context, const tb_host_kit_scene *scene, void **state)
{
    tb_host_kit_run *const run = (tb_host_kit_run *)tb_calloc(1, sizeof(*run));
    tb_host_kit *const box = &run->box;
    const tb_host_launch *const launch = tb_host_context_launch(context);

    *state = run;
    run->scene = scene;
    run->name = tb_host_context_entry(context)->name;
    run->overlays = !launch->card;
    run->speed = TB_HOST_KIT_MOVE_SPEED;
    run->pitch = TB_HOST_KIT_START_PITCH;
    box->context = context;
    box->renderer = tb_host_context_renderer(context);
    box->window = tb_host_context_window(context);
    box->files = tb_host_context_files(context);
    box->engine = tb_host_context_engine_settings(context);
    box->ui_scale = launch->ui_scale > 0.0f ? launch->ui_scale : 1.0f;
    box->cpu_skinning = launch->cpu_skinning;
    box->camera = tb_camera_perspective(
        tb_radians((float)tb_setting_number(box->engine->graphics.field_of_view)));
    box->camera.position =
        TB_LITERAL(tb_vec3){0.0f, TB_HOST_KIT_START_HEIGHT, TB_HOST_KIT_START_DISTANCE};
    tb_host_kit_open_fonts(box);
    tb_host_kit_follow_device(box);
    if (box->no_compiler[0] != '\0')
    {
        tb_host_context_log(context,
                            "no shader compiler, so a scene that compiles its own shaders cannot "
                            "be drawn: %s",
                            box->no_compiler);
    }
    if (run->overlays)
    {
        run->inspector = tb_host_kit_inspector_create(box, tb_host_context_settings(context),
                                                      box->engine, launch->inspector);
    }
    if (!tb_host_kit_make_scene(run))
    {
        tb_host_context_log(context, "the scene could not be made");
        return false;
    }
    return true;
}

void tb_host_kit_enter(tb_host_context *context, void *state)
{
    const tb_host_kit_run *const run = (const tb_host_kit_run *)state;

    tb_host_context_set_clear(context, run->scene->clear);
    tb_host_context_set_whole_window(context, run->scene->whole_window);
    tb_host_context_set_camera(context, &run->box.camera);
}

void tb_host_kit_update(tb_host_context *context, void *state, const tb_host_time *time)
{
    tb_host_kit_run *const run = (tb_host_kit_run *)state;
    tb_host_kit *const box = &run->box;

    if (run->drew && run->inspector != NULL)
    {
        /* The statistics of the frame before, which has ended. */
        tb_host_kit_inspector_after_frame(run->inspector, box, time->frame_seconds);
    }
    tb_host_kit_report(run, time->frame_seconds);
    if (!time->paused && !run->scene->own_camera)
    {
        tb_host_kit_fly(run, time->frame_seconds);
    }
    box->camera.vertical_fov =
        tb_radians((float)tb_setting_number(box->engine->graphics.field_of_view));
    tb_host_context_set_camera(context, &box->camera);
}

void tb_host_kit_draw(tb_host_context *context, void *state, const tb_host_time *time)
{
    tb_host_kit_run *const run = (tb_host_kit_run *)state;
    double between = time->alpha * time->tick_seconds;

    (void)context;
    if (time->paused)
    {
        between = 0.0;
    }
    const tb_host_kit_frame frame = {.seconds = time->seconds + between,
                                     .delta_seconds = time->frame_seconds};
    if (run->made)
    {
        run->scene->draw(&run->box, run->state, &frame);
    }
    if (run->inspector != NULL)
    {
        tb_host_kit_inspector_draw(run->inspector, &run->box, run->name, time->frame_seconds);
    }
    if (run->overlays && !run->scene->no_status)
    {
        tb_host_kit_draw_status(run);
    }
    run->drew = true;
}

/* Give the scene the event; true when it takes it. A key that comes up is
 * still let go of, so that nothing stays held. */
static bool tb_host_kit_scene_event(tb_host_kit_run *run, const tb_window_event *event)
{
    if (!run->made || run->scene->event == NULL || run->looking ||
        !run->scene->event(&run->box, run->state, event))
    {
        return false;
    }
    if (event->type == TB_WINDOW_EVENT_KEY_UP)
    {
        tb_host_kit_hold(run, event->key, false);
    }
    return true;
}

/* A function key, which a scene may take before the inspector. */
static bool tb_host_kit_function_key(const tb_host_kit_run *run, const tb_window_event *event)
{
    const bool keyed =
        event->type == TB_WINDOW_EVENT_KEY_DOWN || event->type == TB_WINDOW_EVENT_KEY_UP;

    return run->scene->function_keys && keyed && event->key >= TB_KEY_F1 &&
           event->key <= TB_KEY_F12;
}

bool tb_host_kit_event(tb_host_context *context, void *state, const tb_window_event *event)
{
    tb_host_kit_run *const run = (tb_host_kit_run *)state;

    (void)context;
    if (tb_host_kit_function_key(run, event) && tb_host_kit_scene_event(run, event))
    {
        return true;
    }
    if (!run->looking && run->inspector != NULL &&
        tb_host_kit_inspector_event(run->inspector, event))
    {
        if (event->type == TB_WINDOW_EVENT_KEY_UP)
        {
            tb_host_kit_hold(run, event->key, false);
        }
        return true;
    }
    if (tb_host_kit_scene_event(run, event))
    {
        return true;
    }
    return !run->scene->own_camera && tb_host_kit_fly_event(run, event);
}

void tb_host_kit_pause(tb_host_context *context, void *state)
{
    (void)context;
    tb_host_kit_release((tb_host_kit_run *)state);
}

void tb_host_kit_settings_changed(tb_host_context *context, void *state, uint32_t changes)
{
    tb_host_kit_run *const run = (tb_host_kit_run *)state;

    if ((changes & TB_HOST_CHANGE_RENDERER) == 0)
    {
        return;
    }
    tb_host_kit_follow_device(&run->box);
    if (run->scene->forget == NULL || !run->made)
    {
        return;
    }
    /* Its raw objects went with the device that held them: make it again. */
    run->scene->forget(run->state);
    if (!tb_host_kit_make_scene(run))
    {
        tb_host_context_log(context, "the scene could not be made again on %s",
                            tb_rhi_backend_name(run->box.info.backend));
    }
}

void tb_host_kit_destroy(tb_host_context *context, void *state)
{
    tb_host_kit_run *const run = (tb_host_kit_run *)state;

    (void)context;
    if (run == NULL)
    {
        return;
    }
    (void)tb_rhi_wait_idle(run->box.device);
    if (run->made)
    {
        run->scene->destroy(&run->box, run->state);
    }
    tb_host_kit_inspector_destroy(run->inspector, &run->box);
    tb_host_kit_release(run);
    tb_host_kit_close_compiler(&run->box);
    tb_host_kit_close_fonts(&run->box);
    tb_free(run);
}

/* ---------------------------------------------------------------------------
 * A kit scene as a scene of the host.
 * ------------------------------------------------------------------------- */

/* The create of a scene with a kit: its entry names the kit scene. */
static bool tb_host_kit_create_named(tb_host_context *context, void **state)
{
    const tb_host_entry *const entry = tb_host_context_entry(context);

    return tb_host_kit_create(context, entry->scene->kit, state);
}

static const tb_host_scene tb_host_kit_functions = {
    .create = tb_host_kit_create_named,
    .enter = tb_host_kit_enter,
    .update = tb_host_kit_update,
    .draw = tb_host_kit_draw,
    .event = tb_host_kit_event,
    .pause = tb_host_kit_pause,
    .settings_changed = tb_host_kit_settings_changed,
    .destroy = tb_host_kit_destroy,
};

const tb_host_scene *tb_host_scene_functions(const tb_host_scene *scene)
{
    if (scene->kit != NULL)
    {
        return &tb_host_kit_functions;
    }
    return scene;
}
