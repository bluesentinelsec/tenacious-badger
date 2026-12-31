/* The Level Designer: a miniature game engine editor, made with the GUI.
 * A scene viewport with handles over it, a hierarchy, an inspector, an
 * asset browser, a console, a timeline and a profiler, each a panel of a
 * dock; every edit undone and redone; a level saved and opened.
 *
 * This file is the scene: it gives the editor a GUI and a renderer, and
 * draws the level in 3D behind the GUI. The interface is level_editor's,
 * the level level_world's, and neither knows of this file. */
#include "badger/host_kit.h"

#include "badger/canvas.h"
#include "badger/fmt.h"
#include "badger/gui.h"
#include "badger/memory.h"
#include "badger/settings.h"
#include "badger/str.h"
#include "level_editor.h"
#include "level_file.h"

#include <math.h>

/* The program the workspace and the level are kept for, and their names:
 * `<config>/badger/workspaces/level_editor.json`, and
 * `<data>/badger/levels/level.json`. */
#define DESIGNER_PROGRAM "badger"
#define DESIGNER_WORKSPACE "level_editor"
#define DESIGNER_LEVEL "level"
/* The grid drawn on the terrain: a line every this many vertices. */
#define DESIGNER_GRID_STEP 4u
/* Segments of the ring drawn on the ground under the mouse. */
#define DESIGNER_RING_SEGMENTS 40
/* The side of the gallery's picture, in pixels. */
#define DESIGNER_IMAGE_SIDE 96u
#define DESIGNER_PATH 512u

typedef struct designer
{
    tb_host_kit *box;
    tb_gui *gui;
    tb_ui_fonts fonts;
    level_editor *editor;
    char level_path[DESIGNER_PATH];

    /* What the scene is drawn with. */
    tb_mesh *terrain;
    uint64_t terrain_built; /* the world's terrain version the mesh is of */
    tb_mesh_vertex *vertices;
    uint32_t *indices;
    tb_mesh *shapes[LEVEL_KIND_COUNT]; /* NULL for a kind with nothing to see */
    tb_mesh *ring;
    tb_image *image; /* the gallery's picture */
} designer;

/* ---------------------------------------------------------------------------
 * The look.
 * ------------------------------------------------------------------------- */

/* Draw the GUI by the look and the appearance the settings name, when they
 * changed: the tool bar's widgets set them, and so does anything else. */
static void designer_follow_look(designer *scene)
{
    const tb_engine_settings *const engine = scene->box->engine;
    const tb_gui_appearance appearance = tb_setting_choice(engine->user_interface.appearance) == 1
                                             ? TB_GUI_APPEARANCE_DARK
                                             : TB_GUI_APPEARANCE_LIGHT;
    const tb_gui_look *const current = tb_gui_look_of(scene->gui);
    char name[64] = {0};

    (void)tb_setting_text(engine->user_interface.look, name, sizeof(name));
    if (current != NULL && tb_str_equal(current->name, name) &&
        tb_gui_appearance_of(scene->gui) == appearance)
    {
        return;
    }
    if (!tb_gui_set_look(scene->gui, name, appearance))
    {
        (void)tb_gui_set_look(scene->gui, TB_GUI_DEFAULT_LOOK, appearance);
    }
}

/* The sky behind the scene follows the appearance. */
static void designer_follow_sky(designer *scene)
{
    const bool dark = tb_gui_appearance_of(scene->gui) == TB_GUI_APPEARANCE_DARK;

    tb_host_context_set_clear(scene->box->context,
                              dark ? TB_LITERAL(tb_vec4){0.045f, 0.05f, 0.07f, 1.0f}
                                   : TB_LITERAL(tb_vec4){0.50f, 0.66f, 0.86f, 1.0f});
}

/* ---------------------------------------------------------------------------
 * Drawing the scene.
 * ------------------------------------------------------------------------- */

/* Make the terrain's mesh again when a height changed. The old one was
 * drawn in the frames before this one, and in none after. */
static void designer_build_terrain_mesh(designer *scene, const level_world *world)
{
    tb_renderer *const renderer = scene->box->renderer;

    if (scene->terrain != NULL && scene->terrain_built == world->terrain_version)
    {
        return;
    }
    level_build_mesh(world, scene->vertices, scene->indices);
    tb_mesh_destroy(renderer, scene->terrain);
    scene->terrain = tb_mesh_create(renderer, scene->vertices, LEVEL_VERTEX_COUNT, scene->indices,
                                    LEVEL_INDEX_COUNT);
    scene->terrain_built = world->terrain_version;
}

static tb_vec3 designer_ground(const level_world *world, float x, float z, float above)
{
    return TB_LITERAL(tb_vec3){x, level_height_at(world, x, z) + above, z};
}

/* Lines along the terrain, every few meters. */
static void designer_draw_grid(const designer *scene, const level_world *world)
{
    tb_renderer *const renderer = scene->box->renderer;
    const tb_vec4 color = {1.0f, 1.0f, 1.0f, 0.16f};
    const float half = LEVEL_SIZE * 0.5f;
    const float cell = LEVEL_SIZE / (float)(LEVEL_GRID - 1u);

    for (uint32_t line = 0; line < LEVEL_GRID; line += DESIGNER_GRID_STEP)
    {
        const float fixed = (float)line * cell - half;
        for (uint32_t step = 0; step + 1u < LEVEL_GRID; step++)
        {
            const float from = (float)step * cell - half;
            tb_debug_line(renderer, designer_ground(world, from, fixed, 0.03f),
                          designer_ground(world, from + cell, fixed, 0.03f), color, 0);
            tb_debug_line(renderer, designer_ground(world, fixed, from, 0.03f),
                          designer_ground(world, fixed, from + cell, 0.03f), color, 0);
        }
    }
}

/* A circle on the ground: the brush, or where a thing dragged would land. */
static void designer_draw_ring(const designer *scene, const level_world *world, tb_vec3 middle,
                               float radius, tb_vec4 color)
{
    tb_renderer *const renderer = scene->box->renderer;
    const float step = 2.0f * TB_PI / (float)DESIGNER_RING_SEGMENTS;

    for (int segment = 0; segment < DESIGNER_RING_SEGMENTS; segment++)
    {
        const float from = step * (float)segment;
        const float to = from + step;
        tb_debug_line(renderer,
                      designer_ground(world, middle.x + cosf(from) * radius,
                                      middle.z + sinf(from) * radius, 0.06f),
                      designer_ground(world, middle.x + cosf(to) * radius,
                                      middle.z + sinf(to) * radius, 0.06f),
                      color, TB_DEBUG_ON_TOP);
    }
}

static void designer_draw_actor(const designer *scene, const level_world *world,
                                const level_actor *actor, float time)
{
    tb_renderer *const renderer = scene->box->renderer;
    const tb_quat turn = tb_quat_from_axis_angle(TB_LITERAL(tb_vec3){0, 1, 0}, actor->yaw);
    const float radius = level_actor_radius(actor);
    const float ground = level_height_at(world, actor->x, actor->z) + actor->lift;
    tb_vec3 center = level_actor_center(world, actor);
    tb_vec3 scale = {2.0f * radius, 2.0f * radius, 2.0f * radius};
    tb_quat spin = turn;
    int32_t copies = 1;

    if (scene->shapes[actor->kind] == NULL || (world->playing && actor->taken) ||
        !level_actor_shown(world, actor))
    {
        return;
    }
    if (actor->kind == LEVEL_PICKUP)
    {
        /* A pickup hovers and turns, to be seen. */
        center.y += 0.35f + sinf(time * 3.0f + (float)actor->id) * 0.12f;
        spin = tb_quat_from_axis_angle(TB_LITERAL(tb_vec3){0, 1, 0}, time * 2.0f);
    }
    else if (actor->kind == LEVEL_FINISH)
    {
        /* A pad on the ground, under a ring that turns. */
        const tb_quat rolling =
            tb_quat_mul(tb_quat_from_axis_angle(TB_LITERAL(tb_vec3){0, 1, 0}, time * 0.8f),
                        tb_quat_from_axis_angle(TB_LITERAL(tb_vec3){1, 0, 0}, TB_PI * 0.5f));
        tb_renderer_draw_mesh(
            renderer, scene->ring,
            tb_mat4_from_trs(
                TB_LITERAL(tb_vec3){actor->x, ground + 1.6f * actor->size, actor->z}, rolling,
                TB_LITERAL(tb_vec3){1.8f * actor->size, 1.8f * actor->size, 1.8f * actor->size}),
            actor->color);
        center.y = ground + 0.08f;
        scale = TB_LITERAL(tb_vec3){2.0f * radius, 0.16f, 2.0f * radius};
    }
    else if (actor->kind == LEVEL_CRATE)
    {
        /* As many as its stack, one on another. */
        copies = actor->stack > 1 ? actor->stack : 1;
    }
    for (int32_t copy = 0; copy < copies; copy++)
    {
        tb_renderer_draw_mesh(renderer, scene->shapes[actor->kind],
                              tb_mat4_from_trs(center, spin, scale), actor->color);
        center.y += 2.0f * radius;
    }
}

static void designer_draw_scene(designer *scene, const level_world *world,
                                const level_editor_scene *view)
{
    tb_renderer *const renderer = scene->box->renderer;
    const tb_ui_theme *const palette = tb_gui_theme(scene->gui);

    tb_renderer_draw_mesh(renderer, scene->terrain, tb_mat4_identity(),
                          TB_LITERAL(tb_vec4){0.16f, 0.30f, 0.14f, 1.0f});
    for (size_t index = 0; index < world->actor_count; index++)
    {
        designer_draw_actor(scene, world, &world->actors[index], (float)view->seconds);
    }
    if (view->show_grid)
    {
        designer_draw_grid(scene, world);
    }
    if (view->cursor_on && view->ring_radius > 0.0f)
    {
        designer_draw_ring(scene, world, view->cursor, view->ring_radius,
                           view->ring_accent ? palette->colors[TB_UI_COLOR_ACCENT]
                                             : TB_LITERAL(tb_vec4){1.0f, 1.0f, 1.0f, 0.9f});
    }
}

/* ---------------------------------------------------------------------------
 * The scene.
 * ------------------------------------------------------------------------- */

static void designer_make_meshes(designer *scene)
{
    /* A group has nothing to see. */
    static const tb_mesh_shape shapes[LEVEL_KIND_COUNT] = {TB_MESH_CAPSULE, TB_MESH_CONE,
                                                           TB_MESH_SPHERE,  TB_MESH_CYLINDER,
                                                           TB_MESH_CUBE,    TB_MESH_CUBE};
    tb_renderer *const renderer = scene->box->renderer;
    const size_t bytes = (size_t)DESIGNER_IMAGE_SIDE * DESIGNER_IMAGE_SIDE * 4u;
    uint8_t *const pixels = (uint8_t *)tb_malloc(bytes);

    for (size_t kind = 0; kind < LEVEL_KIND_COUNT; kind++)
    {
        scene->shapes[kind] =
            kind != LEVEL_GROUP ? tb_mesh_create_shape(renderer, shapes[kind], 0) : NULL;
    }
    scene->ring = tb_mesh_create_shape(renderer, TB_MESH_TORUS, 0);
    scene->vertices = (tb_mesh_vertex *)tb_calloc(LEVEL_VERTEX_COUNT, sizeof(*scene->vertices));
    scene->indices = (uint32_t *)tb_calloc(LEVEL_INDEX_COUNT, sizeof(*scene->indices));
    tb_image_fill_checkerboard(pixels, bytes, DESIGNER_IMAGE_SIDE, DESIGNER_IMAGE_SIDE, 12,
                               TB_LITERAL(tb_vec4){0.95f, 0.62f, 0.05f, 1.0f},
                               TB_LITERAL(tb_vec4){0.10f, 0.32f, 0.90f, 1.0f});
    scene->image = tb_image_create(renderer,
                                   TB_TEMPORARY(tb_image_desc, .width = DESIGNER_IMAGE_SIDE,
                                                .height = DESIGNER_IMAGE_SIDE,
                                                .name = "level designer gallery"),
                                   pixels, bytes);
    tb_free(pixels);
}

/* A run that is a test or a capture, which ends after a count of frames or
 * draws a card: it is arranged the same every time, and keeps nothing. */
static bool designer_counted(const designer *scene)
{
    const tb_host_kit *const box = scene->box;

    return tb_setting_integer(box->engine->developer.frame_count) > 0 ||
           tb_host_context_launch(box->context)->card;
}

/* Keep the dock's arrangement between runs, in the user's configuration. */
static void designer_keep_workspace(designer *scene)
{
    const tb_widget dock = level_editor_widgets_of(scene->editor)->dock;
    tb_gui_file_error error = TB_ZERO;
    char *path = NULL;

    (void)tb_dock_set_default(dock);
    if (designer_counted(scene) ||
        tb_dock_workspace_path(DESIGNER_PROGRAM, DESIGNER_WORKSPACE, NULL, &path) != TB_FS_OK)
    {
        return;
    }
    (void)tb_dock_keep(dock, path, &error);
    if (error.result != TB_GUI_FILE_OK)
    {
        (void)tb_fmt_print("badger: level_designer: %s\n", error.message);
        level_editor_say(scene->editor, LEVEL_LOG_WARNING, "The saved layout could not be read.");
    }
    tb_str_free(NULL, path);
}

static void designer_close(void *user)
{
    const designer *const scene = (const designer *)user;

    tb_host_context_return_home(scene->box->context);
}

static bool level_designer_create(tb_host_kit *box, void **state)
{
    designer *const scene = (designer *)tb_calloc(1, sizeof(*scene));
    const tb_engine_settings *const engine = box->engine;
    tb_ui_theme palette = tb_ui_theme_dark();

    *state = scene;
    scene->box = box;
    designer_make_meshes(scene);
    if (!tb_ui_fonts_open(box->catalog, NULL, &scene->fonts))
    {
        (void)tb_fmt_print("badger: level_designer: this build of the engine carries no "
                           "fonts, so the designer has no interface\n");
        return true;
    }
    tb_ui_theme_set_fonts(&palette, &scene->fonts);
    scene->gui = tb_gui_create(TB_TEMPORARY(tb_gui_options, .theme = &palette,
                                            .catalog = box->catalog, .scale = box->ui_scale));
    designer_follow_look(scene);
    /* A level is kept in the user's data, but by a run that keeps things. */
    const bool kept =
        !designer_counted(scene) && level_file_path(DESIGNER_PROGRAM, DESIGNER_LEVEL,
                                                    scene->level_path, sizeof(scene->level_path));
    scene->editor = level_editor_create(TB_TEMPORARY(
        level_editor_desc, .gui = scene->gui, .renderer = box->renderer, .picture = scene->image,
        .level_path = kept ? scene->level_path : NULL, .on_close = designer_close, .user = scene));
    /* The look and the appearance are the engine's settings: the widgets
     * that show them set them, with no code between. */
    (void)tb_var_bind_setting(level_editor_look(scene->editor), engine->user_interface.look);
    (void)tb_var_bind_setting(level_editor_appearance(scene->editor),
                              engine->user_interface.appearance);
    designer_keep_workspace(scene);
    /* It opens with an actor chosen, so that the inspector, the outline and
     * the handles are seen at once. */
    const level_actor *const first = level_first_of(level_editor_world(scene->editor), LEVEL_ENEMY);
    level_editor_select(scene->editor, first != NULL ? first->id : 0);
    box->camera = level_editor_scene_of(scene->editor, 0.0f).camera;
    return true;
}

static void level_designer_destroy(tb_host_kit *box, void *state)
{
    designer *const scene = (designer *)state;

    if (scene == NULL)
    {
        return;
    }
    tb_renderer_set_camera_rect(box->renderer, 0.0f, 0.0f, 0.0f, 0.0f);
    tb_window_set_cursor(box->window, TB_CURSOR_ARROW);
    /* The editor before its GUI: it takes its widgets with it. */
    level_editor_destroy(scene->editor);
    if (scene->gui != NULL)
    {
        tb_gui_forget_fonts(scene->gui, box->renderer);
    }
    tb_gui_destroy(scene->gui);
    for (size_t font = 0; font < TB_UI_FONT_COUNT; font++)
    {
        if (scene->fonts.fonts[font] != NULL)
        {
            tb_canvas_forget_font(box->renderer, scene->fonts.fonts[font]);
        }
    }
    tb_ui_fonts_close(&scene->fonts);
    for (size_t kind = 0; kind < LEVEL_KIND_COUNT; kind++)
    {
        tb_mesh_destroy(box->renderer, scene->shapes[kind]);
    }
    tb_mesh_destroy(box->renderer, scene->ring);
    tb_mesh_destroy(box->renderer, scene->terrain);
    tb_image_destroy(box->renderer, scene->image);
    tb_free(scene->vertices);
    tb_free(scene->indices);
    tb_free(scene);
}

static bool level_designer_event(tb_host_kit *box, void *state, const tb_window_event *event)
{
    designer *const scene = (designer *)state;
    const tb_window_event_type type = event->type;
    const bool key = type == TB_WINDOW_EVENT_KEY_DOWN || type == TB_WINDOW_EVENT_KEY_UP;

    (void)box;
    if (scene->gui == NULL)
    {
        return false;
    }
    /* The keys of play are the editor's before they are the GUI's. */
    if (key && level_editor_feed_key(scene->editor, event->key, type == TB_WINDOW_EVENT_KEY_DOWN,
                                     event->repeat))
    {
        return true;
    }
    tb_gui_feed_event(scene->gui, event);
    if (type == TB_WINDOW_EVENT_MOUSE_BUTTON_DOWN || type == TB_WINDOW_EVENT_MOUSE_WHEEL)
    {
        return true;
    }
    /* Escape is the host's, and pauses. */
    return type == TB_WINDOW_EVENT_KEY_DOWN && event->key != TB_KEY_ESCAPE;
}

static void level_designer_draw(tb_host_kit *box, void *state, const tb_host_kit_frame *frame)
{
    designer *const scene = (designer *)state;

    if (scene->gui == NULL)
    {
        return;
    }
    designer_follow_look(scene);
    designer_follow_sky(scene);

    const tb_viewport viewport = tb_renderer_viewport(box->renderer);
    tb_gui_set_viewport(scene->gui, &viewport);
    /* The editor's work of the frame is done in the GUI's update. */
    tb_gui_update(scene->gui, frame->delta_seconds);
    /* The camera of the next frame: the kit gives it to the renderer, with
     * the field of view the settings ask for, which rays are cast by too. */
    const level_world *const world = level_editor_world(scene->editor);
    const level_editor_scene view = level_editor_scene_of(scene->editor, box->camera.vertical_fov);
    box->camera = view.camera;
    (void)tb_surface_show(level_editor_widgets_of(scene->editor)->surface, box->renderer);
    designer_build_terrain_mesh(scene, world);
    designer_draw_scene(scene, world, &view);
    tb_gui_draw(scene->gui, box->renderer);
    tb_window_set_cursor(box->window, tb_gui_cursor(scene->gui));
}

static const tb_host_kit_scene level_designer_kit = {.create = level_designer_create,
                                                     .draw = level_designer_draw,
                                                     .destroy = level_designer_destroy,
                                                     .event = level_designer_event,
                                                     .clear = {0.50f, 0.66f, 0.86f, 1.0f},
                                                     .whole_window = true,
                                                     .own_camera = true,
                                                     .no_status = true};

TB_EXTERN_C const tb_host_scene demo_scene_level_designer = {.kit = &level_designer_kit};
