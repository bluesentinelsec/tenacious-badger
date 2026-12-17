/* The level_designer scene: a small 3D level designer, built from code with
 * the retained GUI, in the shape of a game development tool. It shows every
 * kind of widget at work around a surface the 3D scene is drawn in.
 *
 * Actors are dragged from a palette into the scene: a player, enemies,
 * pickups, crates, and a finish area. They are chosen in the scene or the
 * outliner and changed in the inspector. The terrain is sculpted with a
 * brush. Play runs the level: W A S D move the player, enemies give chase,
 * pickups are collected, and the finish ends it.
 *
 * The right mouse button turns the camera about what it looks at, the
 * middle one moves it, and the wheel moves it nearer.
 *
 * Its panels are a dock's: dragged by their tabs to other places, floated,
 * closed and shown again from the Window menu, and kept between runs in a
 * workspace file. */
#include "badger/host_kit.h"

#include "badger/canvas.h"
#include "badger/fmt.h"
#include "badger/gui.h"
#include "badger/memory.h"
#include "badger/settings.h"
#include "badger/str.h"

#include "level_world.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

#define DESIGNER_COUNT_OF(array) (sizeof(array) / sizeof((array)[0]))

/* Units between widgets, and around a panel's content. */
#define DESIGNER_GAP 8.0f
#define DESIGNER_PAD 12.0f
/* The widths the panels beside the scene wrap their text for, in units. */
#define DESIGNER_LEFT_WIDTH 250.0f
#define DESIGNER_RIGHT_WIDTH 330.0f
/* Bytes of text written for a label. */
#define DESIGNER_TEXT_CAPACITY 160
/* The panels beside the scene at first: what the right side takes of the
 * dock, and the left side of what that leaves the scene. */
#define DESIGNER_RIGHT_SHARE 0.24f
#define DESIGNER_LEFT_SHARE 0.23f
/* The program and the workspace the dock's arrangement is kept under. */
#define DESIGNER_PROGRAM "badger"
#define DESIGNER_WORKSPACE "level_designer"
/* The camera: how near and far it goes, how steeply it looks, and how fast
 * the mouse turns, moves and zooms it. */
#define DESIGNER_NEAREST 4.0f
#define DESIGNER_FARTHEST 90.0f
#define DESIGNER_FLATTEST 0.12f
#define DESIGNER_STEEPEST 1.50f
#define DESIGNER_TURN 0.008f
#define DESIGNER_ZOOM 0.12f
#define DESIGNER_FIELD_OF_VIEW 0.9f
/* How far the camera follows the player from while the level is played. */
#define DESIGNER_PLAY_DISTANCE 17.0f
/* The longest step of play, in seconds, when a frame is slow. */
#define DESIGNER_LONGEST_STEP 0.05f
/* Meters between the lines of the grid drawn on the terrain. */
#define DESIGNER_GRID_STEP 4u
/* Segments of the circle a brush is drawn as. */
#define DESIGNER_BRUSH_SEGMENTS 40
/* The checkerboard of the gallery's image, in pixels. */
#define DESIGNER_IMAGE_SIDE 96u

typedef enum designer_tool
{
    DESIGNER_SELECT,
    DESIGNER_SCULPT
} designer_tool;

/* The keys that move the player, held or not. */
typedef enum designer_key
{
    DESIGNER_KEY_FORWARD,
    DESIGNER_KEY_BACK,
    DESIGNER_KEY_LEFT,
    DESIGNER_KEY_RIGHT,
    DESIGNER_KEY_COUNT
} designer_key;

/* The groups of the outliner, each holding the actors of a kind. */
static const char *const designer_groups[LEVEL_KIND_COUNT] = {"Player", "Enemies", "Pickups",
                                                              "Finish", "Scenery"};

/* Each kind's color in the scene, linear. */
static const tb_vec4 designer_colors[LEVEL_KIND_COUNT] = {{0.10f, 0.32f, 0.90f, 1.0f},
                                                          {0.85f, 0.12f, 0.10f, 1.0f},
                                                          {0.95f, 0.62f, 0.05f, 1.0f},
                                                          {0.10f, 0.70f, 0.25f, 1.0f},
                                                          {0.42f, 0.26f, 0.12f, 1.0f}};

/* The dock's panels, in the order of the Window menu. */
typedef enum designer_panel
{
    DESIGNER_PANEL_SCENE,
    DESIGNER_PANEL_ACTORS,
    DESIGNER_PANEL_OUTLINER,
    DESIGNER_PANEL_INSPECTOR,
    DESIGNER_PANEL_TERRAIN,
    DESIGNER_PANEL_WIDGETS,
    DESIGNER_PANEL_COUNT
} designer_panel;

static const char *const designer_panel_ids[DESIGNER_PANEL_COUNT] = {
    "scene", "actors", "outliner", "inspector", "terrain", "widgets"};
static const char *const designer_panel_titles[DESIGNER_PANEL_COUNT] = {
    "Scene", "Actors", "Outliner", "Inspector", "Terrain", "Widgets"};

struct designer;

/* What a Window menu's item is given: the designer, and which panel. */
typedef struct designer_panel_item
{
    struct designer *scene;
    designer_panel panel;
} designer_panel_item;

typedef struct designer
{
    tb_host_kit *box;
    tb_gui *gui;
    tb_ui_fonts fonts;
    level_world world;

    /* What the scene is drawn with. */
    tb_mesh *terrain;
    uint64_t terrain_built; /* the world's terrain version the mesh is of */
    tb_mesh_vertex *vertices;
    uint32_t *indices;
    tb_mesh *shapes[LEVEL_KIND_COUNT];
    tb_mesh *ring;   /* over the finish */
    tb_image *image; /* the gallery's */

    /* The camera, turning about what it looks at. */
    tb_camera camera;
    tb_vec3 target;
    float yaw;
    float pitch;
    float distance;
    /* Where it was before the level was played, to go back to. */
    tb_vec3 edit_target;
    float edit_distance;

    /* What the mouse is doing in the scene. */
    bool orbiting;
    bool panning;
    bool moving;    /* dragging the selected actor */
    bool sculpting; /* the brush is down */
    tb_vec2 mouse;  /* where it was last, in units of the GUI */
    tb_vec3 cursor; /* the ground under it */
    bool cursor_on; /* it is over the ground */
    bool held[DESIGNER_KEY_COUNT];

    uint32_t selected;      /* an actor's id, or 0 */
    uint32_t inspected;     /* the actor the inspector shows */
    uint64_t actors_listed; /* the world's actors version the outliner is of */
    uint32_t listed_ids[LEVEL_MOST_ACTORS];
    tb_tree_item listed_items[LEVEL_MOST_ACTORS];
    size_t listed_count;
    double seconds;

    /* Widgets that are changed as the tool is used. */
    tb_widget dock;
    designer_panel_item panel_items[DESIGNER_PANEL_COUNT];
    tb_widget surface;
    tb_widget outliner;
    tb_widget play;
    tb_widget status;
    tb_widget counts;
    tb_widget hint;
    tb_widget inspector_title;

    /* Variables the widgets share. */
    tb_var tool;       /* the segmented control's: a designer_tool */
    tb_var brush;      /* a level_brush */
    tb_var radius;     /* the brush's, in meters */
    tb_var strength;   /* meters a second */
    tb_var show_grid;  /* lines on the terrain */
    tb_var look;       /* bound to interface.look */
    tb_var appearance; /* bound to interface.appearance */
    tb_var name;
    tb_var position_x;
    tb_var position_z;
    tb_var size;
    tb_var turn; /* degrees */
    tb_var hidden;
    tb_var collected; /* pickups taken, for the progress bar */
    tb_var sample;    /* the gallery's slider and progress bar */

    char text[DESIGNER_TEXT_CAPACITY];
} designer;

/* ---------------------------------------------------------------------------
 * The status bar.
 * ------------------------------------------------------------------------- */

static void designer_say(designer *scene, const char *text)
{
    (void)tb_widget_set_text(scene->status, text);
}

static void designer_count(designer *scene)
{
    const level_world *const world = &scene->world;

    if (world->playing)
    {
        (void)tb_fmt_buffer(scene->text, sizeof(scene->text), "Collected %u of %u",
                            (unsigned)world->collected,
                            (unsigned)level_count_of(world, LEVEL_PICKUP));
    }
    else
    {
        (void)tb_fmt_buffer(scene->text, sizeof(scene->text), "%u actors",
                            (unsigned)world->actor_count);
    }
    (void)tb_widget_set_text(scene->counts, scene->text);
}

/* ---------------------------------------------------------------------------
 * The camera.
 * ------------------------------------------------------------------------- */

static float designer_clamp(float value, float low, float high)
{
    if (value < low)
    {
        return low;
    }
    return value > high ? high : value;
}

/* Place the camera by its turn, its slope and its distance from what it
 * looks at. */
static void designer_place_camera(designer *scene)
{
    const float level = cosf(scene->pitch) * scene->distance;
    const tb_vec3 eye = {scene->target.x + sinf(scene->yaw) * level,
                         scene->target.y + sinf(scene->pitch) * scene->distance,
                         scene->target.z + cosf(scene->yaw) * level};

    (void)tb_camera_look_at(&scene->camera, eye, scene->target);
}

/* The ray the camera sees along at a point of the GUI over the surface. */
static tb_ray designer_ray(const designer *scene, tb_vec2 position)
{
    return tb_camera_ray(&scene->camera, tb_surface_aspect(scene->surface), 0.0f,
                         tb_surface_point(scene->surface, position));
}

/* Find the ground under the mouse. */
static void designer_point(designer *scene, tb_vec2 position)
{
    scene->cursor_on =
        level_ray_terrain(&scene->world, designer_ray(scene, position), &scene->cursor);
}

/* ---------------------------------------------------------------------------
 * The selection, the inspector and the outliner.
 * ------------------------------------------------------------------------- */

static level_actor *designer_selected(designer *scene)
{
    return level_find_actor(&scene->world, scene->selected);
}

/* Show an actor's values in the inspector's variables. */
static void designer_inspect(designer *scene)
{
    const level_actor *const actor = designer_selected(scene);

    scene->inspected = scene->selected;
    if (actor == NULL)
    {
        (void)tb_widget_set_text(scene->inspector_title, "Nothing selected");
        return;
    }
    (void)tb_fmt_buffer(scene->text, sizeof(scene->text), "%s", level_kind_name(actor->kind));
    (void)tb_widget_set_text(scene->inspector_title, scene->text);
    (void)tb_var_set_text(scene->name, actor->name);
    (void)tb_var_set_float(scene->position_x, (double)actor->x);
    (void)tb_var_set_float(scene->position_z, (double)actor->z);
    (void)tb_var_set_float(scene->size, (double)actor->size);
    (void)tb_var_set_float(scene->turn, (double)tb_degrees(actor->yaw));
    (void)tb_var_set_bool(scene->hidden, actor->hidden);
}

/* Choose an actor, or none with 0: the outliner and the inspector follow. */
static void designer_select(designer *scene, uint32_t id)
{
    scene->selected = id;
    designer_inspect(scene);
    tb_treeview_clear_selection(scene->outliner);
    for (size_t index = 0; index < scene->listed_count; index++)
    {
        if (scene->listed_ids[index] == id)
        {
            (void)tb_treeview_select(scene->outliner, scene->listed_items[index], true);
            (void)tb_treeview_see(scene->outliner, scene->listed_items[index]);
        }
    }
}

/* Fill the outliner again: a group for each kind, and its actors in it. */
static void designer_list(designer *scene)
{
    level_world *const world = &scene->world;
    const tb_widget tree = scene->outliner;
    tb_tree_item groups[LEVEL_KIND_COUNT] = {0};

    while (tb_treeview_first_child(tree, TB_TREE_ROOT) != TB_TREE_ROOT)
    {
        (void)tb_treeview_delete(tree, tb_treeview_first_child(tree, TB_TREE_ROOT));
    }
    for (size_t kind = 0; kind < LEVEL_KIND_COUNT; kind++)
    {
        (void)tb_fmt_buffer(scene->text, sizeof(scene->text), "%u",
                            (unsigned)level_count_of(world, (level_kind)kind));
        const char *const values[] = {scene->text};
        groups[kind] = tb_treeview_insert(
            tree, TB_TREE_ROOT, SIZE_MAX,
            &(tb_tree_item_desc){
                .text = designer_groups[kind], .values = values, .value_count = 1, .open = true});
    }
    scene->listed_count = world->actor_count;
    for (size_t index = 0; index < world->actor_count; index++)
    {
        const level_actor *const actor = &world->actors[index];
        const char *const values[] = {actor->hidden ? "Hidden" : ""};
        scene->listed_ids[index] = actor->id;
        scene->listed_items[index] = tb_treeview_insert(
            tree, groups[actor->kind], SIZE_MAX,
            &(tb_tree_item_desc){.text = actor->name, .values = values, .value_count = 1});
    }
    scene->actors_listed = world->actors_version;
    designer_select(scene, level_find_actor(world, scene->selected) != NULL ? scene->selected : 0);
    designer_count(scene);
}

/* The outliner's selection changed: choose its actor. */
static void designer_on_outline(const tb_gui_event *event, void *user)
{
    designer *const scene = user;
    tb_tree_item item = TB_TREE_ROOT;

    (void)event;
    if (tb_treeview_selection(scene->outliner, &item, 1) == 0)
    {
        return;
    }
    for (size_t index = 0; index < scene->listed_count; index++)
    {
        if (scene->listed_items[index] == item && scene->listed_ids[index] != scene->selected)
        {
            scene->selected = scene->listed_ids[index];
            designer_inspect(scene);
        }
    }
}

/* A value of the inspector changed: the selected actor takes it. */
static void designer_on_inspect(tb_var var, void *user)
{
    designer *const scene = user;
    level_actor *const actor = designer_selected(scene);

    (void)var;
    if (actor == NULL || scene->inspected != scene->selected || scene->world.playing)
    {
        return;
    }
    const tb_text name = tb_var_get_text(scene->name);
    const bool hidden = tb_var_get_bool(scene->hidden);
    if (!tb_text_equal(name, tb_text_from_cstr(actor->name)) || hidden != actor->hidden)
    {
        (void)tb_fmt_buffer(actor->name, sizeof(actor->name), "%.*s", (int)name.length, name.bytes);
        actor->hidden = hidden;
        scene->world.actors_version++;
    }
    level_move_actor(&scene->world, actor, (float)tb_var_get_float(scene->position_x),
                     (float)tb_var_get_float(scene->position_z));
    actor->size = (float)tb_var_get_float(scene->size);
    actor->yaw = tb_radians((float)tb_var_get_float(scene->turn));
}

static void designer_delete(designer *scene)
{
    if (scene->world.playing || !level_remove_actor(&scene->world, scene->selected))
    {
        return;
    }
    scene->selected = 0;
    designer_say(scene, "Deleted.");
}

static void designer_on_delete(const tb_gui_event *event, void *user)
{
    (void)event;
    designer_delete(user);
}

/* Add an actor of a kind at a point, and choose it. */
static void designer_add(designer *scene, level_kind kind, float x, float z)
{
    const level_actor *const actor = level_add_actor(&scene->world, kind, x, z);

    if (actor == NULL)
    {
        designer_say(scene, "The level is full.");
        return;
    }
    scene->selected = actor->id;
    (void)tb_fmt_buffer(scene->text, sizeof(scene->text), "Placed %s.", actor->name);
    designer_say(scene, scene->text);
}

/* ---------------------------------------------------------------------------
 * Play.
 * ------------------------------------------------------------------------- */

static void designer_stop(designer *scene)
{
    if (scene->world.playing)
    {
        scene->target = scene->edit_target;
        scene->distance = scene->edit_distance;
    }
    level_play_end(&scene->world);
    memset(scene->held, 0, sizeof(scene->held));
    (void)tb_widget_set_text(scene->play, "Play");
    (void)tb_var_set_float(scene->collected, 0.0);
    designer_count(scene);
}

static void designer_toggle_play(designer *scene)
{
    if (scene->world.playing)
    {
        designer_stop(scene);
        designer_say(scene, "Stopped.");
        return;
    }
    if (!level_play_begin(&scene->world))
    {
        (void)tb_gui_message_box(scene->gui, "No player",
                                 "Drag a Player from the palette into the scene, then play.",
                                 TB_MESSAGE_OK, NULL, NULL);
        return;
    }
    /* The camera comes nearer, and follows the player. */
    scene->edit_target = scene->target;
    scene->edit_distance = scene->distance;
    scene->distance = DESIGNER_PLAY_DISTANCE;
    tb_gui_clear_focus(scene->gui);
    (void)tb_widget_set_text(scene->play, "Stop");
    designer_say(scene, "Playing: W A S D move. Reach the finish.");
    designer_count(scene);
}

static void designer_on_play(const tb_gui_event *event, void *user)
{
    (void)event;
    designer_toggle_play(user);
}

/* A step of the level, and what the player is told of it. */
static void designer_play(designer *scene, float seconds)
{
    level_world *const world = &scene->world;
    const float right = (scene->held[DESIGNER_KEY_RIGHT] ? 1.0f : 0.0f) -
                        (scene->held[DESIGNER_KEY_LEFT] ? 1.0f : 0.0f);
    const float forward = (scene->held[DESIGNER_KEY_FORWARD] ? 1.0f : 0.0f) -
                          (scene->held[DESIGNER_KEY_BACK] ? 1.0f : 0.0f);
    /* The keys move the player as the camera sees it: forward is away. */
    const float along_x = right * cosf(scene->yaw) - forward * sinf(scene->yaw);
    const float along_z = right * sinf(scene->yaw) + forward * cosf(scene->yaw);
    const level_play_event happened = level_play_step(world, along_x, along_z, seconds);
    const level_actor *const player = level_first_of(world, LEVEL_PLAYER);
    const size_t pickups = level_count_of(world, LEVEL_PICKUP);

    if (player != NULL)
    {
        scene->target = level_actor_center(world, player);
    }
    if (happened == LEVEL_PLAY_COLLECTED)
    {
        (void)tb_var_set_float(scene->collected,
                               pickups > 0 ? (double)world->collected / (double)pickups : 0.0);
        designer_say(scene, "Collected a pickup.");
        designer_count(scene);
    }
    else if (happened == LEVEL_PLAY_CAUGHT)
    {
        designer_say(scene, "Caught! Back to the start.");
    }
    else if (happened == LEVEL_PLAY_FINISHED)
    {
        (void)tb_fmt_buffer(scene->text, sizeof(scene->text),
                            "You reached the finish with %u of %u pickups.",
                            (unsigned)world->collected, (unsigned)pickups);
        designer_stop(scene);
        designer_say(scene, "Level complete.");
        (void)tb_gui_message_box(scene->gui, "Level complete", scene->text, TB_MESSAGE_OK, NULL,
                                 NULL);
    }
}

/* ---------------------------------------------------------------------------
 * The surface: the mouse and the keys in the scene.
 * ------------------------------------------------------------------------- */

static designer_tool designer_tool_of(const designer *scene)
{
    return tb_var_get_int(scene->tool) == DESIGNER_SCULPT ? DESIGNER_SCULPT : DESIGNER_SELECT;
}

static void designer_on_press(const tb_gui_event *event, void *user)
{
    designer *const scene = user;

    scene->mouse = event->position;
    designer_point(scene, event->position);
    if (event->button == TB_MOUSE_BUTTON_RIGHT)
    {
        scene->orbiting = true;
        return;
    }
    if (event->button == TB_MOUSE_BUTTON_MIDDLE)
    {
        scene->panning = !scene->world.playing;
        return;
    }
    if (event->button != TB_MOUSE_BUTTON_LEFT || scene->world.playing)
    {
        return;
    }
    if (designer_tool_of(scene) == DESIGNER_SCULPT)
    {
        scene->sculpting = true;
        return;
    }
    const level_actor *const actor =
        level_pick_actor(&scene->world, designer_ray(scene, event->position));
    designer_select(scene, actor != NULL ? actor->id : 0);
    scene->moving = actor != NULL;
}

static void designer_on_release(const tb_gui_event *event, void *user)
{
    designer *const scene = user;

    if (event->button == TB_MOUSE_BUTTON_RIGHT)
    {
        scene->orbiting = false;
    }
    else if (event->button == TB_MOUSE_BUTTON_MIDDLE)
    {
        scene->panning = false;
    }
    else if (event->button == TB_MOUSE_BUTTON_LEFT)
    {
        scene->moving = false;
        scene->sculpting = false;
    }
}

static void designer_on_motion(const tb_gui_event *event, void *user)
{
    designer *const scene = user;
    const tb_vec2 moved = {event->position.x - scene->mouse.x, event->position.y - scene->mouse.y};

    scene->mouse = event->position;
    if (scene->orbiting)
    {
        scene->yaw -= moved.x * DESIGNER_TURN;
        scene->pitch = designer_clamp(scene->pitch + moved.y * DESIGNER_TURN, DESIGNER_FLATTEST,
                                      DESIGNER_STEEPEST);
    }
    if (scene->panning)
    {
        /* The ground moves with the mouse: farther for a camera farther off. */
        const float step = scene->distance * 0.0016f;
        const float edge = LEVEL_SIZE * 0.5f;
        scene->target.x -= (moved.x * cosf(scene->yaw) + moved.y * sinf(scene->yaw)) * step;
        scene->target.z -= (moved.y * cosf(scene->yaw) - moved.x * sinf(scene->yaw)) * step;
        scene->target.x = designer_clamp(scene->target.x, -edge, edge);
        scene->target.z = designer_clamp(scene->target.z, -edge, edge);
        scene->target.y = level_height_at(&scene->world, scene->target.x, scene->target.z);
    }
    designer_point(scene, event->position);
    if (scene->moving && scene->cursor_on)
    {
        level_actor *const actor = designer_selected(scene);
        if (actor != NULL)
        {
            level_move_actor(&scene->world, actor, scene->cursor.x, scene->cursor.z);
            designer_inspect(scene);
        }
    }
}

static void designer_on_wheel(const tb_gui_event *event, void *user)
{
    designer *const scene = user;

    scene->distance = designer_clamp(scene->distance * (1.0f - event->wheel.y * DESIGNER_ZOOM),
                                     DESIGNER_NEAREST, DESIGNER_FARTHEST);
    tb_gui_accept_event(event);
}

static void designer_on_leave(const tb_gui_event *event, void *user)
{
    designer *const scene = user;

    (void)event;
    scene->cursor_on = false;
}

/* Something dragged is over the scene: the ground under it is marked. */
static void designer_on_drag(const tb_gui_event *event, void *user)
{
    designer *const scene = user;

    designer_point(scene, event->position);
    tb_gui_accept_event(event);
}

/* An actor dragged from the palette is let go over the scene. */
static void designer_on_drop(const tb_gui_event *event, void *user)
{
    designer *const scene = user;
    level_kind kind = LEVEL_CRATE;

    if (event->drag == NULL || !tb_str_equal(event->drag->type, "actor") ||
        event->drag->size != sizeof(kind) || scene->world.playing)
    {
        return;
    }
    memcpy(&kind, event->drag->data, sizeof(kind));
    designer_point(scene, event->position);
    if (scene->cursor_on)
    {
        designer_add(scene, kind, scene->cursor.x, scene->cursor.z);
    }
    scene->cursor_on = false;
    tb_gui_accept_event(event);
}

static void designer_on_key(const tb_gui_event *event, void *user)
{
    designer *const scene = user;

    if (event->key == TB_KEY_DELETE || event->key == TB_KEY_BACKSPACE)
    {
        designer_delete(scene);
        tb_gui_accept_event(event);
    }
}

/* ---------------------------------------------------------------------------
 * Commands of the menus, the tool bar and the panels.
 * ------------------------------------------------------------------------- */

static void designer_on_new(tb_message_result result, void *user)
{
    designer *const scene = user;

    if (result != TB_MESSAGE_RESULT_YES)
    {
        return;
    }
    designer_stop(scene);
    level_clear_actors(&scene->world);
    level_flatten(&scene->world);
    scene->selected = 0;
    designer_say(scene, "A new level: flat ground, and no actors.");
}

static void designer_on_ask_new(const tb_gui_event *event, void *user)
{
    designer *const scene = user;

    (void)event;
    (void)tb_gui_message_box(scene->gui, "New level",
                             "Start a new level? The actors and the terrain are cleared.",
                             TB_MESSAGE_YES_NO, designer_on_new, scene);
}

static void designer_on_sample(const tb_gui_event *event, void *user)
{
    designer *const scene = user;

    (void)event;
    designer_stop(scene);
    level_world_init(&scene->world);
    scene->selected = 0;
    designer_say(scene, "The sample level.");
}

static void designer_on_flatten(const tb_gui_event *event, void *user)
{
    designer *const scene = user;

    (void)event;
    level_flatten(&scene->world);
    designer_say(scene, "The terrain is flat.");
}

static void designer_on_hills(const tb_gui_event *event, void *user)
{
    designer *const scene = user;

    (void)event;
    level_hills(&scene->world, (uint32_t)(scene->seconds * 100.0) + 1u);
    designer_say(scene, "New hills.");
}

static void designer_on_home(const tb_gui_event *event, void *user)
{
    designer *const scene = user;

    (void)event;
    tb_host_context_return_home(scene->box->context);
}

static void designer_on_about(const tb_gui_event *event, void *user)
{
    designer *const scene = user;

    (void)event;
    (void)tb_gui_message_box(
        scene->gui, "Level Designer",
        "A small 3D level designer, made with the engine's own GUI: every widget here is "
        "drawn by the toolkit, and none by the operating system.",
        TB_MESSAGE_OK, NULL, NULL);
}

static void designer_on_frame_all(const tb_gui_event *event, void *user)
{
    designer *const scene = user;

    (void)event;
    scene->target = (tb_vec3){0.0f, level_height_at(&scene->world, 0.0f, 0.0f), 0.0f};
    scene->yaw = 0.6f;
    scene->pitch = 0.75f;
    scene->distance = 34.0f;
}

/* A palette button clicked: its actor is added in the middle of the view. */
static void designer_on_palette(const tb_gui_event *event, void *user)
{
    designer *const scene = user;

    for (size_t kind = 0; kind < LEVEL_KIND_COUNT; kind++)
    {
        if (tb_text_equal(tb_widget_name(event->widget),
                          tb_text_from_cstr(level_kind_name((level_kind)kind))) &&
            !scene->world.playing)
        {
            designer_add(scene, (level_kind)kind, scene->target.x, scene->target.z);
        }
    }
}

/* ---------------------------------------------------------------------------
 * Building the interface.
 * ------------------------------------------------------------------------- */

static tb_widget designer_label(tb_widget parent, const char *text, const char *style, int32_t row,
                                int32_t column)
{
    const tb_widget label = tb_label(parent, &(tb_label_desc){.text = text});

    if (style != NULL)
    {
        tb_widget_set_style(label, style);
    }
    (void)tb_grid(label, &(tb_grid_options){.row = row,
                                            .column = column,
                                            .sticky = TB_STICKY_W,
                                            .padx = {0.0f, DESIGNER_GAP},
                                            .pady = {0.0f, DESIGNER_GAP}});
    return label;
}

/* Place a widget in a form's second column, filling it. */
static void designer_field(tb_widget widget, int32_t row)
{
    (void)tb_grid(
        widget, &(tb_grid_options){
                    .row = row, .column = 1, .sticky = TB_STICKY_EW, .pady = {0.0f, DESIGNER_GAP}});
}

/* Show a panel that was closed, or bring its tab to the front. */
static void designer_on_show_panel(const tb_gui_event *event, void *user)
{
    const designer_panel_item *const item = user;

    (void)event;
    (void)tb_dock_show(item->scene->dock, designer_panel_ids[item->panel]);
}

/* Put every panel back where the tool first had it. */
static void designer_on_reset_layout(const tb_gui_event *event, void *user)
{
    designer *const scene = user;

    (void)event;
    if (tb_dock_reset(scene->dock))
    {
        designer_say(scene, "The panels are back where they began.");
    }
}

static void designer_build_menus(designer *scene, tb_widget root)
{
    const tb_widget bar = tb_menubar(root);
    const tb_widget file = tb_menu(bar);
    const tb_widget edit = tb_menu(bar);
    const tb_widget view = tb_menu(bar);
    const tb_widget terrain = tb_menu(bar);
    const tb_widget window = tb_menu(bar);
    const tb_widget help = tb_menu(bar);

    (void)tb_grid(bar, &(tb_grid_options){.row = 0, .sticky = TB_STICKY_EW});
    (void)tb_menu_add(file, &(tb_menu_item_desc){.label = "&New level",
                                                 .accelerator = "Ctrl+N",
                                                 .command = designer_on_ask_new,
                                                 .user = scene});
    (void)tb_menu_add(file, &(tb_menu_item_desc){.label = "&Sample level",
                                                 .command = designer_on_sample,
                                                 .user = scene});
    (void)tb_menu_add(file, &(tb_menu_item_desc){.kind = TB_MENU_ITEM_SEPARATOR});
    (void)tb_menu_add(
        file, &(tb_menu_item_desc){.label = "&Close", .command = designer_on_home, .user = scene});
    (void)tb_menu_add(edit, &(tb_menu_item_desc){.label = "&Delete actor",
                                                 .accelerator = "Del",
                                                 .command = designer_on_delete,
                                                 .user = scene});
    (void)tb_menu_add(view, &(tb_menu_item_desc){.label = "&Frame the level",
                                                 .command = designer_on_frame_all,
                                                 .user = scene});
    (void)tb_menu_add(
        terrain,
        &(tb_menu_item_desc){.label = "&Flatten", .command = designer_on_flatten, .user = scene});
    (void)tb_menu_add(
        terrain,
        &(tb_menu_item_desc){.label = "New &hills", .command = designer_on_hills, .user = scene});
    for (size_t panel = 0; panel < DESIGNER_PANEL_COUNT; panel++)
    {
        scene->panel_items[panel] =
            (designer_panel_item){.scene = scene, .panel = (designer_panel)panel};
        (void)tb_menu_add(window, &(tb_menu_item_desc){.label = designer_panel_titles[panel],
                                                       .command = designer_on_show_panel,
                                                       .user = &scene->panel_items[panel]});
    }
    (void)tb_menu_add(window, &(tb_menu_item_desc){.kind = TB_MENU_ITEM_SEPARATOR});
    (void)tb_menu_add(window, &(tb_menu_item_desc){.label = "&Reset layout",
                                                   .command = designer_on_reset_layout,
                                                   .user = scene});
    (void)tb_menu_add(
        help, &(tb_menu_item_desc){.label = "&About", .command = designer_on_about, .user = scene});
    (void)tb_menubar_add(bar, "&File", file);
    (void)tb_menubar_add(bar, "&Edit", edit);
    (void)tb_menubar_add(bar, "&View", view);
    (void)tb_menubar_add(bar, "&Terrain", terrain);
    (void)tb_menubar_add(bar, "&Window", window);
    (void)tb_menubar_add(bar, "&Help", help);
}

static void designer_build_toolbar(designer *scene, tb_widget root)
{
    const tb_widget bar = tb_toolbar(root);
    const tb_widget tools = tb_segmented(
        bar, &(tb_segmented_desc){.values = "Select\nSculpt", .variable = scene->tool});
    const tb_widget divider =
        tb_separator(bar, &(tb_separator_desc){.orient = TB_GUI_ORIENT_VERTICAL});
    const tb_widget play = tb_button(
        bar, &(tb_button_desc){.text = "Play", .command = designer_on_play, .user = scene});
    const tb_widget frame = tb_button(
        bar, &(tb_button_desc){.text = "Frame", .command = designer_on_frame_all, .user = scene});
    const tb_widget grid =
        tb_checkbutton(bar, &(tb_checkbutton_desc){.text = "Grid", .variable = scene->show_grid});
    const tb_widget look_label = tb_label(bar, &(tb_label_desc){.text = "Look"});
    const char *looks[8] = {0};
    size_t look_count = 0;

    for (size_t index = 0;
         index < tb_gui_look_count(scene->gui) && look_count < DESIGNER_COUNT_OF(looks); index++)
    {
        looks[look_count] = tb_gui_look_at(scene->gui, index)->name;
        look_count++;
    }
    const tb_widget look = tb_combobox(
        bar, &(tb_combobox_desc){
                 .values = looks, .value_count = look_count, .variable = scene->look, .width = 10});
    const tb_widget dark = tb_switch(bar, &(tb_switch_desc){.text = "Dark",
                                                            .variable = scene->appearance,
                                                            .on_value = "dark",
                                                            .off_value = "light"});

    scene->play = play;
    tb_widget_set_style(play, "Accent.Button");
    tb_widget_set_style(frame, "Tool.Button");
    tb_widget_set_style(look_label, "Secondary.Label");
    (void)tb_tooltip(tools, &(tb_tooltip_desc){.text = "Choose and move actors, or sculpt the "
                                                       "terrain with the brush"});
    (void)tb_tooltip(play, &(tb_tooltip_desc){.text = "Play the level: W A S D move the player"});
    (void)tb_tooltip(frame, &(tb_tooltip_desc){.text = "Look at the whole level"});
    (void)tb_tooltip(dark, &(tb_tooltip_desc){.text = "Switch between the light and the dark "
                                                      "appearance"});
    (void)tb_grid(bar, &(tb_grid_options){.row = 1, .sticky = TB_STICKY_EW});
    (void)tb_grid(tools, &(tb_grid_options){.column = 0, .padx = {0.0f, DESIGNER_PAD}});
    (void)tb_grid(divider, &(tb_grid_options){.column = 1, .sticky = TB_STICKY_NS});
    (void)tb_grid(play, &(tb_grid_options){.column = 2, .padx = {DESIGNER_PAD, DESIGNER_GAP}});
    (void)tb_grid(frame, &(tb_grid_options){.column = 3});
    (void)tb_grid(grid, &(tb_grid_options){.column = 4, .padx = {DESIGNER_GAP, 0.0f}});
    /* The empty column takes the room between the tools and the looks. */
    (void)tb_grid_column_configure(bar, 5, &(tb_grid_track){.weight = 1.0f});
    (void)tb_grid(look_label, &(tb_grid_options){.column = 6, .padx = {0.0f, DESIGNER_GAP}});
    (void)tb_grid(look, &(tb_grid_options){.column = 7, .padx = {0.0f, DESIGNER_PAD}});
    (void)tb_grid(dark, &(tb_grid_options){.column = 8});
}

/* The palette: a button for each kind, clicked or dragged into the scene. */
static tb_widget designer_build_palette(designer *scene, tb_widget parent)
{
    static const char *const hints[LEVEL_KIND_COUNT] = {
        "The one you move. A level has one.", "Chases the player when near.",
        "Collected by touching it.", "Reaching it ends the level.", "Scenery."};
    const tb_widget page = tb_frame(parent, &(tb_frame_desc){.padding = DESIGNER_PAD});
    const tb_widget caption =
        tb_label(page, &(tb_label_desc){.text = "Drag an actor into the scene, or click to "
                                                "add it where the camera looks.",
                                        .wrap_length = DESIGNER_LEFT_WIDTH - 3.0f * DESIGNER_PAD});

    tb_widget_set_style(caption, "Secondary.Label");
    (void)tb_grid(caption,
                  &(tb_grid_options){.sticky = TB_STICKY_EW, .pady = {0.0f, DESIGNER_PAD}});
    for (size_t kind = 0; kind < LEVEL_KIND_COUNT; kind++)
    {
        const level_kind value = (level_kind)kind;
        const char *const name = level_kind_name(value);
        const tb_widget button = tb_button(
            page, &(tb_button_desc){.text = name, .command = designer_on_palette, .user = scene});
        tb_widget_set_name(button, name);
        (void)tb_tooltip(button, &(tb_tooltip_desc){.text = hints[kind]});
        (void)tb_drag_source(
            button, &(tb_gui_drag_desc){
                        .type = "actor", .data = &value, .size = sizeof(value), .text = name});
        (void)tb_grid(button, &(tb_grid_options){.row = (int32_t)kind + 1,
                                                 .sticky = TB_STICKY_EW,
                                                 .pady = {0.0f, DESIGNER_GAP}});
    }
    (void)tb_grid_column_configure(page, 0, &(tb_grid_track){.weight = 1.0f});
    return page;
}

static tb_widget designer_build_outliner(designer *scene, tb_widget parent)
{
    const tb_widget tree = tb_treeview(parent, &(tb_treeview_desc){.heading = "Actor",
                                                                   .tree_width = 150.0f,
                                                                   .command = designer_on_outline,
                                                                   .user = scene});

    (void)tb_treeview_add_column(tree, &(tb_treeview_column_desc){.heading = "", .width = 70});
    scene->outliner = tree;
    return tree;
}

/* The inspector: the selected actor's values, each in the widget its type
 * wants. */
static tb_widget designer_build_inspector(designer *scene, tb_widget parent)
{
    const tb_widget page = tb_frame(parent, &(tb_frame_desc){.padding = DESIGNER_PAD});
    const tb_widget title = tb_label(page, &(tb_label_desc){.text = "Nothing selected"});
    const tb_widget actor = tb_labelframe(page, &(tb_labelframe_desc){.text = "Actor"});
    const tb_widget place = tb_labelframe(page, &(tb_labelframe_desc){.text = "Placement"});
    const tb_widget level = tb_labelframe(page, &(tb_labelframe_desc){.text = "Level"});
    const float edge = LEVEL_SIZE * 0.5f;

    scene->inspector_title = title;
    tb_widget_set_style(title, "Title.Label");
    (void)tb_grid(title, &(tb_grid_options){.sticky = TB_STICKY_W, .pady = {0.0f, DESIGNER_GAP}});
    (void)tb_grid(
        actor, &(tb_grid_options){.row = 1, .sticky = TB_STICKY_EW, .pady = {0.0f, DESIGNER_PAD}});
    (void)tb_grid(
        place, &(tb_grid_options){.row = 2, .sticky = TB_STICKY_EW, .pady = {0.0f, DESIGNER_PAD}});
    (void)tb_grid(level, &(tb_grid_options){.row = 3, .sticky = TB_STICKY_EW});
    (void)tb_grid_column_configure(page, 0, &(tb_grid_track){.weight = 1.0f});

    (void)designer_label(actor, "Name", NULL, 0, 0);
    designer_field(tb_entry(actor, &(tb_entry_desc){.variable = scene->name,
                                                    .width = 14,
                                                    .max_length = LEVEL_NAME_CAPACITY - 1}),
                   0);
    designer_field(
        tb_checkbutton(actor, &(tb_checkbutton_desc){.text = "Hidden", .variable = scene->hidden}),
        1);
    const tb_widget remove = tb_button(
        actor, &(tb_button_desc){.text = "Delete", .command = designer_on_delete, .user = scene});
    (void)tb_grid(remove, &(tb_grid_options){.row = 2, .column = 1, .sticky = TB_STICKY_E});
    (void)tb_grid_column_configure(actor, 1, &(tb_grid_track){.weight = 1.0f});

    (void)designer_label(place, "X", NULL, 0, 0);
    designer_field(tb_spinbox(place, &(tb_spinbox_desc){.variable = scene->position_x,
                                                        .from = -edge,
                                                        .to = edge,
                                                        .increment = 0.5f,
                                                        .format = "%.1f m",
                                                        .width = 9}),
                   0);
    (void)designer_label(place, "Z", NULL, 1, 0);
    designer_field(tb_spinbox(place, &(tb_spinbox_desc){.variable = scene->position_z,
                                                        .from = -edge,
                                                        .to = edge,
                                                        .increment = 0.5f,
                                                        .format = "%.1f m",
                                                        .width = 9}),
                   1);
    (void)designer_label(place, "Size", NULL, 2, 0);
    designer_field(tb_scale(place, &(tb_scale_desc){.variable = scene->size,
                                                    .from = 0.5f,
                                                    .to = 3.0f,
                                                    .resolution = 0.1f,
                                                    .show_value = true}),
                   2);
    (void)designer_label(place, "Turn", NULL, 3, 0);
    designer_field(tb_scale(place, &(tb_scale_desc){.variable = scene->turn,
                                                    .from = 0.0f,
                                                    .to = 360.0f,
                                                    .resolution = 5.0f,
                                                    .show_value = true,
                                                    .format = "%.0f\xc2\xb0"}),
                   3);
    (void)tb_grid_column_configure(place, 1, &(tb_grid_track){.weight = 1.0f});

    (void)designer_label(level, "Pickups", NULL, 0, 0);
    designer_field(tb_progressbar(level, &(tb_progressbar_desc){.variable = scene->collected,
                                                                .maximum = 1.0f}),
                   0);
    (void)tb_grid_column_configure(level, 1, &(tb_grid_track){.weight = 1.0f});
    return page;
}

static tb_widget designer_build_terrain(designer *scene, tb_widget parent)
{
    static const char *const brushes[LEVEL_BRUSH_COUNT] = {"Raise", "Lower", "Smooth", "Flatten"};
    static const char *const values[LEVEL_BRUSH_COUNT] = {"0", "1", "2", "3"};
    const tb_widget page = tb_frame(parent, &(tb_frame_desc){.padding = DESIGNER_PAD});
    const tb_widget brush = tb_labelframe(page, &(tb_labelframe_desc){.text = "Brush"});
    const tb_widget shape = tb_labelframe(page, &(tb_labelframe_desc){.text = "Shape"});
    const tb_widget whole = tb_labelframe(page, &(tb_labelframe_desc){.text = "Whole terrain"});
    const tb_widget note =
        tb_label(page, &(tb_label_desc){.text = "Choose Sculpt in the tool bar, then hold the "
                                                "left button over the ground.",
                                        .wrap_length = DESIGNER_RIGHT_WIDTH - 3.0f * DESIGNER_PAD});

    tb_widget_set_style(note, "Secondary.Label");
    (void)tb_grid(note, &(tb_grid_options){.sticky = TB_STICKY_EW, .pady = {0.0f, DESIGNER_PAD}});
    (void)tb_grid(
        brush, &(tb_grid_options){.row = 1, .sticky = TB_STICKY_EW, .pady = {0.0f, DESIGNER_PAD}});
    (void)tb_grid(
        shape, &(tb_grid_options){.row = 2, .sticky = TB_STICKY_EW, .pady = {0.0f, DESIGNER_PAD}});
    (void)tb_grid(whole, &(tb_grid_options){.row = 3, .sticky = TB_STICKY_EW});
    (void)tb_grid_column_configure(page, 0, &(tb_grid_track){.weight = 1.0f});
    for (size_t index = 0; index < LEVEL_BRUSH_COUNT; index++)
    {
        const tb_widget radio = tb_radiobutton(
            brush, &(tb_radiobutton_desc){
                       .text = brushes[index], .variable = scene->brush, .value = values[index]});
        (void)tb_grid(radio, &(tb_grid_options){.row = (int32_t)(index / 2u),
                                                .column = (int32_t)(index % 2u),
                                                .sticky = TB_STICKY_W,
                                                .padx = {0.0f, DESIGNER_PAD},
                                                .pady = {0.0f, DESIGNER_GAP}});
    }
    (void)designer_label(shape, "Radius", NULL, 0, 0);
    designer_field(tb_scale(shape, &(tb_scale_desc){.variable = scene->radius,
                                                    .from = 1.0f,
                                                    .to = 10.0f,
                                                    .resolution = 0.5f,
                                                    .show_value = true,
                                                    .format = "%.1f m"}),
                   0);
    (void)designer_label(shape, "Strength", NULL, 1, 0);
    designer_field(tb_scale(shape, &(tb_scale_desc){.variable = scene->strength,
                                                    .from = 0.5f,
                                                    .to = 8.0f,
                                                    .resolution = 0.5f,
                                                    .show_value = true}),
                   1);
    (void)tb_grid_column_configure(shape, 1, &(tb_grid_track){.weight = 1.0f});
    const tb_widget flatten = tb_button(
        whole, &(tb_button_desc){.text = "Flatten", .command = designer_on_flatten, .user = scene});
    const tb_widget hills = tb_button(
        whole, &(tb_button_desc){.text = "New hills", .command = designer_on_hills, .user = scene});
    (void)tb_grid(flatten,
                  &(tb_grid_options){.sticky = TB_STICKY_EW, .padx = {0.0f, DESIGNER_GAP}});
    (void)tb_grid(hills, &(tb_grid_options){.column = 1, .sticky = TB_STICKY_EW});
    (void)tb_grid_column_configure(whole, 0, &(tb_grid_track){.weight = 1.0f, .uniform = "all"});
    (void)tb_grid_column_configure(whole, 1, &(tb_grid_track){.weight = 1.0f, .uniform = "all"});
    return page;
}

/* The gallery's canvas: bars drawn by hand, in the accent of the look. */
static void designer_draw_chart(tb_widget widget, tb_gui_paint *paint, void *user)
{
    static const float bars[] = {0.35f, 0.6f, 0.45f, 0.8f, 0.55f, 0.95f, 0.7f};
    const designer *const scene = user;
    const tb_ui_theme *const palette = tb_gui_theme(scene->gui);
    const tb_canvas_rect rect = tb_gui_paint_rect(paint);
    const float inset = 8.0f;
    const float slot = (rect.width - 2.0f * inset) / (float)DESIGNER_COUNT_OF(bars);

    (void)widget;
    for (size_t index = 0; index < DESIGNER_COUNT_OF(bars); index++)
    {
        const float height = (rect.height - 2.0f * inset) * bars[index];
        const tb_canvas_rect bar = {rect.x + inset + slot * (float)index + slot * 0.15f,
                                    rect.y + rect.height - inset - height, slot * 0.7f, height};
        tb_gui_paint_fill(paint, bar, 3.0f, palette->colors[TB_UI_COLOR_ACCENT]);
    }
}

static void designer_on_gallery_scroll(const tb_gui_event *event, void *user)
{
    /* A scroll bar alone scrolls what its command says: here, itself. */
    float first = 0.0f;
    float last = 0.0f;

    (void)user;
    if (tb_scrollbar_get(event->widget, &first, &last))
    {
        (void)tb_scrollbar_set(event->widget, first, last);
    }
}

/* The gallery: every kind of widget that the tool itself has no use for,
 * so that all of them are seen in each look. */
static tb_widget designer_build_gallery(designer *scene, tb_widget parent)
{
    static const char *const fruits[] = {"Apple", "Banana", "Cherry", "Damson", "Elderberry"};
    static const char *const items[] = {"Granite", "Basalt",   "Sandstone", "Limestone",
                                        "Marble",  "Obsidian", "Slate",     "Chalk"};
    const tb_widget scroll = tb_scrollframe(parent, &(tb_scrollframe_desc){.no_xscroll = true});
    const tb_widget page = tb_frame(scroll, &(tb_frame_desc){.padding = DESIGNER_PAD});
    const tb_widget buttons = tb_labelframe(page, &(tb_labelframe_desc){.text = "Buttons"});
    const tb_widget choices = tb_labelframe(page, &(tb_labelframe_desc){.text = "Choices"});
    const tb_widget fields = tb_labelframe(page, &(tb_labelframe_desc){.text = "Fields"});
    const tb_widget ranges = tb_labelframe(page, &(tb_labelframe_desc){.text = "Ranges"});
    const tb_widget lists =
        tb_labelframe(page, &(tb_labelframe_desc){.text = "Lists and pictures"});
    const tb_widget groups[] = {buttons, choices, fields, ranges, lists};
    const tb_var checked = tb_var_bool(scene->gui, true);
    const tb_var radio = tb_var_string(scene->gui, "b");
    const tb_var toggled = tb_var_bool(scene->gui, true);
    const tb_var segment = tb_var_int(scene->gui, 1);
    const tb_var typed = tb_var_string(scene->gui, "");
    const tb_var secret = tb_var_string(scene->gui, "badger");
    const tb_var count = tb_var_int(scene->gui, 3);
    const tb_var fruit = tb_var_string(scene->gui, "Cherry");
    const tb_widget heading = tb_label(page, &(tb_label_desc){.text = "Widgets"});
    const tb_widget caption = tb_label(
        page, &(tb_label_desc){.text = "Every kind of widget, in the look chosen in the tool bar.",
                               .wrap_length = DESIGNER_RIGHT_WIDTH - 4.0f * DESIGNER_PAD});

    (void)tb_grid(page, &(tb_grid_options){.sticky = TB_STICKY_NSEW});
    (void)tb_grid_column_configure(scroll, 0, &(tb_grid_track){.weight = 1.0f});
    tb_widget_set_style(heading, "Heading.Label");
    tb_widget_set_style(caption, "Caption.Label");
    (void)tb_grid(heading, &(tb_grid_options){.sticky = TB_STICKY_W});
    (void)tb_grid(
        caption, &(tb_grid_options){.row = 1, .sticky = TB_STICKY_W, .pady = {0.0f, DESIGNER_GAP}});
    (void)tb_grid(
        tb_separator(page, NULL),
        &(tb_grid_options){.row = 2, .sticky = TB_STICKY_EW, .pady = {0.0f, DESIGNER_PAD}});
    for (size_t index = 0; index < DESIGNER_COUNT_OF(groups); index++)
    {
        (void)tb_grid(groups[index], &(tb_grid_options){.row = (int32_t)index + 3,
                                                        .sticky = TB_STICKY_EW,
                                                        .pady = {0.0f, DESIGNER_PAD}});
    }
    (void)tb_grid_column_configure(page, 0, &(tb_grid_track){.weight = 1.0f});

    /* Buttons: at rest, the one a window wants pressed, a tool bar's, and
     * one that cannot be pressed. */
    const tb_widget plain = tb_button(buttons, &(tb_button_desc){.text = "Button"});
    const tb_widget accent = tb_button(buttons, &(tb_button_desc){.text = "Accent"});
    const tb_widget flat = tb_button(buttons, &(tb_button_desc){.text = "Tool"});
    const tb_widget off = tb_button(buttons, &(tb_button_desc){.text = "Disabled"});
    tb_widget_set_style(accent, "Accent.Button");
    tb_widget_set_style(flat, "Tool.Button");
    tb_widget_set_enabled(off, false);
    (void)tb_tooltip(plain, &(tb_tooltip_desc){.text = "A tooltip, shown once the mouse rests"});
    (void)tb_grid(plain, &(tb_grid_options){.padx = {0.0f, DESIGNER_GAP}});
    (void)tb_grid(accent, &(tb_grid_options){.column = 1, .padx = {0.0f, DESIGNER_GAP}});
    (void)tb_grid(flat, &(tb_grid_options){.column = 2, .padx = {0.0f, DESIGNER_GAP}});
    (void)tb_grid(off, &(tb_grid_options){.column = 3});

    /* Choices. */
    (void)tb_grid(tb_checkbutton(
                      choices, &(tb_checkbutton_desc){.text = "Check button", .variable = checked}),
                  &(tb_grid_options){.sticky = TB_STICKY_W,
                                     .padx = {0.0f, DESIGNER_PAD},
                                     .pady = {0.0f, DESIGNER_GAP}});
    (void)tb_grid(
        tb_switch(choices, &(tb_switch_desc){.text = "Switch", .variable = toggled}),
        &(tb_grid_options){.column = 1, .sticky = TB_STICKY_W, .pady = {0.0f, DESIGNER_GAP}});
    (void)tb_grid(
        tb_radiobutton(
            choices, &(tb_radiobutton_desc){.text = "Radio one", .variable = radio, .value = "a"}),
        &(tb_grid_options){.row = 1, .sticky = TB_STICKY_W, .pady = {0.0f, DESIGNER_GAP}});
    (void)tb_grid(
        tb_radiobutton(
            choices, &(tb_radiobutton_desc){.text = "Radio two", .variable = radio, .value = "b"}),
        &(tb_grid_options){
            .row = 1, .column = 1, .sticky = TB_STICKY_W, .pady = {0.0f, DESIGNER_GAP}});
    (void)tb_grid(tb_segmented(choices, &(tb_segmented_desc){.values = "Day\nWeek\nMonth",
                                                             .variable = segment}),
                  &(tb_grid_options){.row = 2, .column_span = 2, .sticky = TB_STICKY_W});
    (void)tb_grid_column_configure(choices, 1, &(tb_grid_track){.weight = 1.0f});

    /* Fields. */
    (void)designer_label(fields, "Entry", NULL, 0, 0);
    designer_field(
        tb_entry(fields,
                 &(tb_entry_desc){.variable = typed, .placeholder = "Type here", .width = 14}),
        0);
    (void)designer_label(fields, "Password", NULL, 1, 0);
    designer_field(
        tb_entry(fields, &(tb_entry_desc){.variable = secret, .show = "\xe2\x80\xa2", .width = 14}),
        1);
    (void)designer_label(fields, "Spin box", NULL, 2, 0);
    designer_field(tb_spinbox(fields, &(tb_spinbox_desc){.variable = count,
                                                         .from = 0.0f,
                                                         .to = 10.0f,
                                                         .increment = 1.0f,
                                                         .width = 8}),
                   2);
    (void)designer_label(fields, "Combo box", NULL, 3, 0);
    designer_field(tb_combobox(fields, &(tb_combobox_desc){.values = fruits,
                                                           .value_count = DESIGNER_COUNT_OF(fruits),
                                                           .variable = fruit,
                                                           .width = 12}),
                   3);
    (void)designer_label(fields, "Text", NULL, 4, 0);
    designer_field(
        tb_text_box(fields, &(tb_text_box_desc){.text = "Several lines of text,\nwrapped at "
                                                        "the box's width, and scrolled.",
                                                .width = 14,
                                                .height = 3,
                                                .wrap = TB_TEXT_WRAP_WORD}),
        4);
    (void)tb_grid_column_configure(fields, 1, &(tb_grid_track){.weight = 1.0f});

    /* Ranges: a slider, a bar that follows it, one that only says work goes
     * on, and a scroll bar alone. */
    (void)designer_label(ranges, "Scale", NULL, 0, 0);
    designer_field(tb_scale(ranges, &(tb_scale_desc){.variable = scene->sample,
                                                     .from = 0.0f,
                                                     .to = 100.0f,
                                                     .resolution = 1.0f,
                                                     .show_value = true,
                                                     .format = "%.0f%%"}),
                   0);
    (void)designer_label(ranges, "Progress", NULL, 1, 0);
    designer_field(tb_progressbar(ranges, &(tb_progressbar_desc){.variable = scene->sample,
                                                                 .maximum = 100.0f}),
                   1);
    (void)designer_label(ranges, "Working", NULL, 2, 0);
    designer_field(
        tb_progressbar(ranges, &(tb_progressbar_desc){.mode = TB_PROGRESS_INDETERMINATE}), 2);
    (void)designer_label(ranges, "Scroll bar", NULL, 3, 0);
    const tb_widget bar =
        tb_scrollbar(ranges, &(tb_scrollbar_desc){.orient = TB_GUI_ORIENT_HORIZONTAL,
                                                  .command = designer_on_gallery_scroll});
    (void)tb_scrollbar_set(bar, 0.2f, 0.6f);
    designer_field(bar, 3);
    (void)tb_grid_column_configure(ranges, 1, &(tb_grid_track){.weight = 1.0f});

    /* A list, an image and a canvas. */
    const tb_widget list =
        tb_listbox(lists, &(tb_listbox_desc){.selectmode = TB_LISTBOX_EXTENDED,
                                             .height = 5,
                                             .items = items,
                                             .item_count = DESIGNER_COUNT_OF(items)});
    const tb_widget picture = tb_image_widget(
        lists,
        &(tb_image_widget_desc){
            .image = scene->image, .fit = TB_IMAGE_FIT_CONTAIN, .width = 72.0f, .height = 72.0f});
    const tb_widget chart =
        tb_canvas_widget(lists, &(tb_canvas_widget_desc){.width = 110.0f,
                                                         .height = 72.0f,
                                                         .background = true,
                                                         .draw = designer_draw_chart,
                                                         .user = scene});
    (void)tb_listbox_select(list, 1, true);
    (void)tb_grid(
        list,
        &(tb_grid_options){.column_span = 2, .sticky = TB_STICKY_EW, .pady = {0.0f, DESIGNER_GAP}});
    (void)tb_grid(
        picture, &(tb_grid_options){.row = 1, .sticky = TB_STICKY_W, .padx = {0.0f, DESIGNER_GAP}});
    (void)tb_grid(chart, &(tb_grid_options){.row = 1, .column = 1, .sticky = TB_STICKY_EW});
    (void)tb_grid_column_configure(lists, 1, &(tb_grid_track){.weight = 1.0f});
    return scroll;
}

static tb_widget designer_build_surface(designer *scene, tb_widget parent)
{
    const tb_widget surface = tb_surface(parent, NULL);

    scene->surface = surface;
    (void)tb_bind(surface, TB_GUI_EVENT_PRESS, designer_on_press, scene);
    (void)tb_bind(surface, TB_GUI_EVENT_RELEASE, designer_on_release, scene);
    (void)tb_bind(surface, TB_GUI_EVENT_MOTION, designer_on_motion, scene);
    (void)tb_bind(surface, TB_GUI_EVENT_WHEEL, designer_on_wheel, scene);
    (void)tb_bind(surface, TB_GUI_EVENT_LEAVE, designer_on_leave, scene);
    (void)tb_bind(surface, TB_GUI_EVENT_DRAG_MOTION, designer_on_drag, scene);
    (void)tb_bind(surface, TB_GUI_EVENT_DRAG_LEAVE, designer_on_leave, scene);
    (void)tb_bind(surface, TB_GUI_EVENT_DROP, designer_on_drop, scene);
    (void)tb_bind(surface, TB_GUI_EVENT_KEY, designer_on_key, scene);
    return surface;
}

/* The dock: the scene in the middle, the palette and the outliner as tabs
 * at its left, and the inspector, the terrain and the gallery at its
 * right. The scene's panel is seen through, to the 3D scene the renderer
 * draws under the GUI; every other panel has its group's ground. */
static void designer_build_dock(designer *scene, tb_widget root)
{
    const tb_widget dock = tb_dock(root, NULL);
    tb_widget panels[DESIGNER_PANEL_COUNT] = {0};
    const tb_dock_panel_desc places[DESIGNER_PANEL_COUNT] = {
        [DESIGNER_PANEL_SCENE] = {.see_through = true},
        [DESIGNER_PANEL_ACTORS] = {.closable = true,
                                   .beside = "scene",
                                   .side = TB_DOCK_LEFT,
                                   .share = DESIGNER_LEFT_SHARE},
        [DESIGNER_PANEL_OUTLINER] = {.closable = true, .beside = "actors"},
        [DESIGNER_PANEL_INSPECTOR] = {.closable = true,
                                      .side = TB_DOCK_RIGHT,
                                      .share = DESIGNER_RIGHT_SHARE},
        [DESIGNER_PANEL_TERRAIN] = {.closable = true, .beside = "inspector"},
        [DESIGNER_PANEL_WIDGETS] = {.closable = true, .beside = "inspector"}};
    /* The right side before the left, which takes its share of the scene. */
    static const designer_panel order[DESIGNER_PANEL_COUNT] = {
        DESIGNER_PANEL_SCENE,   DESIGNER_PANEL_INSPECTOR, DESIGNER_PANEL_TERRAIN,
        DESIGNER_PANEL_WIDGETS, DESIGNER_PANEL_ACTORS,    DESIGNER_PANEL_OUTLINER};

    scene->dock = dock;
    (void)tb_grid(dock, &(tb_grid_options){.row = 2, .sticky = TB_STICKY_NSEW});
    (void)tb_grid_column_configure(root, 0, &(tb_grid_track){.weight = 1.0f});
    (void)tb_grid_row_configure(root, 2, &(tb_grid_track){.weight = 1.0f});
    panels[DESIGNER_PANEL_SCENE] = designer_build_surface(scene, dock);
    panels[DESIGNER_PANEL_ACTORS] = designer_build_palette(scene, dock);
    panels[DESIGNER_PANEL_OUTLINER] = designer_build_outliner(scene, dock);
    panels[DESIGNER_PANEL_INSPECTOR] = designer_build_inspector(scene, dock);
    panels[DESIGNER_PANEL_TERRAIN] = designer_build_terrain(scene, dock);
    panels[DESIGNER_PANEL_WIDGETS] = designer_build_gallery(scene, dock);
    for (size_t index = 0; index < DESIGNER_PANEL_COUNT; index++)
    {
        const designer_panel panel = order[index];
        tb_dock_panel_desc desc = places[panel];
        desc.id = designer_panel_ids[panel];
        desc.title = designer_panel_titles[panel];
        (void)tb_dock_add(dock, panels[panel], &desc);
    }
    /* Each side opens on its first tab. */
    (void)tb_dock_select(dock, "actors");
    (void)tb_dock_select(dock, "inspector");
}

/* Keep the dock's arrangement between runs, in the user's configuration.
 * A run that is a test or a capture, which ends after a count of frames
 * or draws a card, is arranged the same every time, and keeps nothing. */
static void designer_keep_workspace(designer *scene)
{
    const tb_host_kit *const box = scene->box;
    const bool counted = tb_setting_integer(box->engine->developer.frame_count) > 0;
    tb_gui_file_error error = {0};
    char *path = NULL;

    (void)tb_dock_set_default(scene->dock);
    if (counted || tb_host_context_launch(box->context)->card ||
        tb_dock_workspace_path(DESIGNER_PROGRAM, DESIGNER_WORKSPACE, NULL, &path) != TB_FS_OK)
    {
        return;
    }
    (void)tb_dock_keep(scene->dock, path, &error);
    if (error.result != TB_GUI_FILE_OK)
    {
        (void)tb_fmt_print("badger: level_designer: %s\n", error.message);
        designer_say(scene, "The saved layout could not be read.");
    }
    tb_str_free(NULL, path);
}

static void designer_build_status(designer *scene, tb_widget root)
{
    const tb_widget bar = tb_statusbar(root);

    scene->status = tb_label(bar, &(tb_label_desc){.text = "Ready."});
    scene->hint = tb_label(bar, &(tb_label_desc){.text = ""});
    scene->counts = tb_label(bar, &(tb_label_desc){.text = ""});
    tb_widget_set_style(scene->hint, "Secondary.Label");
    (void)tb_grid(bar, &(tb_grid_options){.row = 3, .sticky = TB_STICKY_EW});
    (void)tb_grid(scene->status, &(tb_grid_options){.sticky = TB_STICKY_W});
    (void)tb_grid(scene->hint, &(tb_grid_options){.column = 1,
                                                  .sticky = TB_STICKY_E,
                                                  .padx = {DESIGNER_PAD, DESIGNER_PAD}});
    (void)tb_grid(scene->counts, &(tb_grid_options){.column = 2, .sticky = TB_STICKY_E});
    (void)tb_grid_column_configure(bar, 0, &(tb_grid_track){.weight = 1.0f});
}

static void designer_build(designer *scene)
{
    const tb_widget root = tb_gui_root(scene->gui);
    const tb_var *const inspected[] = {&scene->name, &scene->position_x, &scene->position_z,
                                       &scene->size, &scene->turn,       &scene->hidden};

    designer_build_menus(scene, root);
    designer_build_toolbar(scene, root);
    designer_build_dock(scene, root);
    designer_build_status(scene, root);
    for (size_t index = 0; index < DESIGNER_COUNT_OF(inspected); index++)
    {
        (void)tb_var_trace(*inspected[index], designer_on_inspect, scene);
    }
}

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

    tb_host_context_set_clear(scene->box->context, dark ? (tb_vec4){0.045f, 0.05f, 0.07f, 1.0f}
                                                        : (tb_vec4){0.50f, 0.66f, 0.86f, 1.0f});
}

/* ---------------------------------------------------------------------------
 * Drawing the scene.
 * ------------------------------------------------------------------------- */

/* Make the terrain's mesh again when a height changed. The old one was
 * drawn in the frames before this one, and in none after. */
static void designer_build_terrain_mesh(designer *scene)
{
    tb_renderer *const renderer = scene->box->renderer;

    if (scene->terrain != NULL && scene->terrain_built == scene->world.terrain_version)
    {
        return;
    }
    level_build_mesh(&scene->world, scene->vertices, scene->indices);
    tb_mesh_destroy(renderer, scene->terrain);
    scene->terrain = tb_mesh_create(renderer, scene->vertices, LEVEL_VERTEX_COUNT, scene->indices,
                                    LEVEL_INDEX_COUNT);
    scene->terrain_built = scene->world.terrain_version;
}

static tb_vec3 designer_ground(const designer *scene, float x, float z, float above)
{
    return (tb_vec3){x, level_height_at(&scene->world, x, z) + above, z};
}

/* Lines along the terrain, every few meters. */
static void designer_draw_grid(const designer *scene)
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
            tb_debug_line(renderer, designer_ground(scene, from, fixed, 0.03f),
                          designer_ground(scene, from + cell, fixed, 0.03f), color, 0);
            tb_debug_line(renderer, designer_ground(scene, fixed, from, 0.03f),
                          designer_ground(scene, fixed, from + cell, 0.03f), color, 0);
        }
    }
}

/* A circle on the ground: the brush, or where a dragged actor would land. */
static void designer_draw_circle(const designer *scene, float radius, tb_vec4 color)
{
    tb_renderer *const renderer = scene->box->renderer;
    const float step = 2.0f * TB_PI / (float)DESIGNER_BRUSH_SEGMENTS;

    for (int segment = 0; segment < DESIGNER_BRUSH_SEGMENTS; segment++)
    {
        const float from = step * (float)segment;
        const float to = from + step;
        tb_debug_line(renderer,
                      designer_ground(scene, scene->cursor.x + cosf(from) * radius,
                                      scene->cursor.z + sinf(from) * radius, 0.06f),
                      designer_ground(scene, scene->cursor.x + cosf(to) * radius,
                                      scene->cursor.z + sinf(to) * radius, 0.06f),
                      color, TB_DEBUG_ON_TOP);
    }
}

static void designer_draw_actor(const designer *scene, const level_actor *actor)
{
    tb_renderer *const renderer = scene->box->renderer;
    const level_world *const world = &scene->world;
    const tb_quat turn = tb_quat_from_axis_angle((tb_vec3){0, 1, 0}, actor->yaw);
    const float radius = level_actor_radius(actor);
    const float ground = level_height_at(world, actor->x, actor->z);
    const float time = (float)scene->seconds;
    tb_vec3 center = level_actor_center(world, actor);
    tb_vec3 scale = {2.0f * radius, 2.0f * radius, 2.0f * radius};
    tb_quat spin = turn;

    if (actor->hidden || (world->playing && actor->taken))
    {
        return;
    }
    if (actor->kind == LEVEL_PICKUP)
    {
        /* A pickup hovers and turns, to be seen. */
        center.y += 0.35f + sinf(time * 3.0f + (float)actor->id) * 0.12f;
        spin = tb_quat_from_axis_angle((tb_vec3){0, 1, 0}, time * 2.0f);
    }
    else if (actor->kind == LEVEL_FINISH)
    {
        /* A pad on the ground, under a ring that turns. */
        const tb_quat rolling =
            tb_quat_mul(tb_quat_from_axis_angle((tb_vec3){0, 1, 0}, time * 0.8f),
                        tb_quat_from_axis_angle((tb_vec3){1, 0, 0}, TB_PI * 0.5f));
        tb_renderer_draw_mesh(
            renderer, scene->ring,
            tb_mat4_from_trs((tb_vec3){actor->x, ground + 1.6f * actor->size, actor->z}, rolling,
                             (tb_vec3){1.8f * actor->size, 1.8f * actor->size, 1.8f * actor->size}),
            designer_colors[actor->kind]);
        center.y = ground + 0.08f;
        scale = (tb_vec3){2.0f * radius, 0.16f, 2.0f * radius};
    }
    else if (actor->kind == LEVEL_PLAYER)
    {
        /* A capsule is half as wide as it is tall. */
        scale = (tb_vec3){2.0f * radius, 2.0f * radius, 2.0f * radius};
    }
    tb_renderer_draw_mesh(renderer, scene->shapes[actor->kind],
                          tb_mat4_from_trs(center, spin, scale), designer_colors[actor->kind]);
}

static void designer_draw_scene(designer *scene)
{
    tb_renderer *const renderer = scene->box->renderer;
    const level_world *const world = &scene->world;
    const tb_ui_theme *const palette = tb_gui_theme(scene->gui);
    const level_actor *const chosen = level_find_actor(&scene->world, scene->selected);

    tb_renderer_draw_mesh(renderer, scene->terrain, tb_mat4_identity(),
                          (tb_vec4){0.16f, 0.30f, 0.14f, 1.0f});
    for (size_t index = 0; index < world->actor_count; index++)
    {
        designer_draw_actor(scene, &world->actors[index]);
    }
    if (tb_var_get_bool(scene->show_grid))
    {
        designer_draw_grid(scene);
    }
    if (world->playing)
    {
        return;
    }
    if (chosen != NULL)
    {
        tb_debug_sphere(renderer, level_actor_center(world, chosen),
                        level_actor_radius(chosen) * 1.2f, palette->colors[TB_UI_COLOR_ACCENT],
                        TB_DEBUG_ON_TOP);
    }
    if (!scene->cursor_on)
    {
        return;
    }
    if (tb_gui_dragging(scene->gui) != NULL)
    {
        designer_draw_circle(scene, 0.8f, palette->colors[TB_UI_COLOR_ACCENT]);
    }
    else if (designer_tool_of(scene) == DESIGNER_SCULPT)
    {
        designer_draw_circle(scene, (float)tb_var_get_float(scene->radius),
                             (tb_vec4){1.0f, 1.0f, 1.0f, 0.9f});
    }
}

/* ---------------------------------------------------------------------------
 * The scene.
 * ------------------------------------------------------------------------- */

static void designer_make_meshes(designer *scene)
{
    static const tb_mesh_shape shapes[LEVEL_KIND_COUNT] = {
        TB_MESH_CAPSULE, TB_MESH_CONE, TB_MESH_SPHERE, TB_MESH_CYLINDER, TB_MESH_CUBE};
    tb_renderer *const renderer = scene->box->renderer;
    const size_t bytes = (size_t)DESIGNER_IMAGE_SIDE * DESIGNER_IMAGE_SIDE * 4u;
    uint8_t *const pixels = tb_malloc(bytes);

    for (size_t kind = 0; kind < LEVEL_KIND_COUNT; kind++)
    {
        scene->shapes[kind] = tb_mesh_create_shape(renderer, shapes[kind], 0);
    }
    scene->ring = tb_mesh_create_shape(renderer, TB_MESH_TORUS, 0);
    scene->vertices = tb_calloc(LEVEL_VERTEX_COUNT, sizeof(*scene->vertices));
    scene->indices = tb_calloc(LEVEL_INDEX_COUNT, sizeof(*scene->indices));
    tb_image_fill_checkerboard(pixels, bytes, DESIGNER_IMAGE_SIDE, DESIGNER_IMAGE_SIDE, 12,
                               (tb_vec4){0.95f, 0.62f, 0.05f, 1.0f},
                               (tb_vec4){0.10f, 0.32f, 0.90f, 1.0f});
    scene->image = tb_image_create(renderer,
                                   &(tb_image_desc){.width = DESIGNER_IMAGE_SIDE,
                                                    .height = DESIGNER_IMAGE_SIDE,
                                                    .name = "level designer gallery"},
                                   pixels, bytes);
    tb_free(pixels);
}

static void designer_make_variables(designer *scene)
{
    const tb_engine_settings *const engine = scene->box->engine;
    tb_gui *const gui = scene->gui;

    scene->tool = tb_var_int(gui, DESIGNER_SELECT);
    scene->brush = tb_var_int(gui, LEVEL_BRUSH_RAISE);
    scene->radius = tb_var_float(gui, 3.5);
    scene->strength = tb_var_float(gui, 3.0);
    scene->show_grid = tb_var_bool(gui, true);
    scene->look = tb_var_string(gui, TB_GUI_DEFAULT_LOOK);
    scene->appearance = tb_var_string(gui, "dark");
    scene->name = tb_var_string(gui, "");
    scene->position_x = tb_var_float(gui, 0.0);
    scene->position_z = tb_var_float(gui, 0.0);
    scene->size = tb_var_float(gui, 1.0);
    scene->turn = tb_var_float(gui, 0.0);
    scene->hidden = tb_var_bool(gui, false);
    scene->collected = tb_var_float(gui, 0.0);
    scene->sample = tb_var_float(gui, 40.0);
    /* The look and the appearance are the engine's settings: the widgets
     * that show them set them, with no code between. */
    (void)tb_var_bind_setting(scene->look, engine->user_interface.look);
    (void)tb_var_bind_setting(scene->appearance, engine->user_interface.appearance);
}

static bool level_designer_create(tb_host_kit *box, void **state)
{
    designer *const scene = tb_calloc(1, sizeof(*scene));
    tb_ui_theme palette = tb_ui_theme_dark();

    *state = scene;
    scene->box = box;
    level_world_init(&scene->world);
    scene->camera = tb_camera_perspective(DESIGNER_FIELD_OF_VIEW);
    designer_make_meshes(scene);
    if (!tb_ui_fonts_open(box->catalog, NULL, &scene->fonts))
    {
        (void)tb_fmt_print("badger: level_designer: this build of the engine carries no "
                           "fonts, so the designer has no interface\n");
        return true;
    }
    tb_ui_theme_set_fonts(&palette, &scene->fonts);
    scene->gui = tb_gui_create(
        &(tb_gui_options){.theme = &palette, .catalog = box->catalog, .scale = box->ui_scale});
    designer_make_variables(scene);
    designer_follow_look(scene);
    designer_build(scene);
    designer_keep_workspace(scene);
    designer_on_frame_all(NULL, scene);
    designer_place_camera(scene);
    box->camera = scene->camera;
    designer_list(scene);
    return true;
}

static void level_designer_destroy(tb_host_kit *box, void *state)
{
    designer *const scene = state;

    if (scene == NULL)
    {
        return;
    }
    tb_renderer_set_camera_rect(box->renderer, 0.0f, 0.0f, 0.0f, 0.0f);
    tb_window_set_cursor(box->window, TB_CURSOR_ARROW);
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

/* A key that moves the player while the level is played; false for any
 * other. */
static bool designer_play_key(designer *scene, tb_key key, bool down)
{
    static const tb_key keys[DESIGNER_KEY_COUNT][2] = {
        [DESIGNER_KEY_FORWARD] = {TB_KEY_W, TB_KEY_UP},
        [DESIGNER_KEY_BACK] = {TB_KEY_S, TB_KEY_DOWN},
        [DESIGNER_KEY_LEFT] = {TB_KEY_A, TB_KEY_LEFT},
        [DESIGNER_KEY_RIGHT] = {TB_KEY_D, TB_KEY_RIGHT}};

    for (size_t index = 0; index < DESIGNER_KEY_COUNT; index++)
    {
        if (keys[index][0] == key || keys[index][1] == key)
        {
            scene->held[index] = down;
            return true;
        }
    }
    return false;
}

static bool level_designer_event(tb_host_kit *box, void *state, const tb_window_event *event)
{
    designer *const scene = state;
    const tb_window_event_type type = event->type;
    const bool key = type == TB_WINDOW_EVENT_KEY_DOWN || type == TB_WINDOW_EVENT_KEY_UP;

    (void)box;
    if (scene->gui == NULL)
    {
        return false;
    }
    /* While the level is played, its keys are the game's, not the GUI's. */
    if (key && scene->world.playing &&
        designer_play_key(scene, event->key, type == TB_WINDOW_EVENT_KEY_DOWN))
    {
        return true;
    }
    if (type == TB_WINDOW_EVENT_KEY_DOWN && event->key == TB_KEY_F5 && !event->repeat)
    {
        designer_toggle_play(scene);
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

/* What the status bar says of the tool in hand. */
static void designer_hint(designer *scene)
{
    const char *hint = "Left: choose and move. Right: turn. Middle: pan. Wheel: zoom.";

    if (scene->world.playing)
    {
        hint = "W A S D: move. F5: stop.";
    }
    else if (designer_tool_of(scene) == DESIGNER_SCULPT)
    {
        hint = "Left: sculpt with the brush. Right: turn. Wheel: zoom.";
    }
    (void)tb_widget_set_text(scene->hint, hint);
}

static void level_designer_draw(tb_host_kit *box, void *state, const tb_host_kit_frame *frame)
{
    designer *const scene = state;
    const float seconds = (float)frame->delta_seconds;

    if (scene->gui == NULL)
    {
        return;
    }
    scene->seconds += frame->delta_seconds;
    if (scene->world.playing)
    {
        designer_play(scene, seconds < DESIGNER_LONGEST_STEP ? seconds : DESIGNER_LONGEST_STEP);
    }
    else if (scene->sculpting && scene->cursor_on)
    {
        level_sculpt(&scene->world, scene->cursor.x, scene->cursor.z,
                     (float)tb_var_get_float(scene->radius),
                     (float)tb_var_get_float(scene->strength),
                     (level_brush)tb_var_get_int(scene->brush), seconds);
    }
    designer_build_terrain_mesh(scene);
    if (scene->actors_listed != scene->world.actors_version)
    {
        designer_list(scene);
    }
    designer_follow_look(scene);
    designer_follow_sky(scene);
    designer_hint(scene);

    const tb_viewport viewport = tb_renderer_viewport(box->renderer);
    tb_gui_set_viewport(scene->gui, &viewport);
    tb_gui_update(scene->gui, frame->delta_seconds);
    /* The camera of the next frame: the kit gives it to the renderer, with
     * the field of view the settings ask for, which rays are cast by too. */
    scene->camera.vertical_fov = box->camera.vertical_fov;
    designer_place_camera(scene);
    box->camera = scene->camera;
    (void)tb_surface_show(scene->surface, box->renderer);
    designer_draw_scene(scene);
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

const tb_host_scene demo_scene_level_designer = {.kit = &level_designer_kit};
