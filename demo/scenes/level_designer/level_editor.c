/* The level editor: its menus, its tool bar, its dock of panels, and the
 * commands they run. Each panel is built in a file of its own; this one
 * puts them together, and keeps them in step with the level each update. */
#include "level_editor_internal.h"

#include "level_file.h"

#include "badger/assert.h"

#include <math.h>
#include <string.h>

/* Shares of the dock the panels beside the scene take. */
#define EDITOR_LEFT_SHARE 0.22f
#define EDITOR_RIGHT_SHARE 0.27f
#define EDITOR_BOTTOM_SHARE 0.34f
/* Units across the text of a side panel wraps at. */
#define EDITOR_SIDE_WIDTH 250.0f
/* The camera when it looks at the whole level, and while it is played. */
#define EDITOR_FIELD_OF_VIEW 0.9f
#define EDITOR_PLAY_DISTANCE 17.0f
/* The longest step of play or of sculpting, in seconds: a frame that took
 * longer moves things no farther. */
#define EDITOR_LONGEST_STEP 0.05f

static const char *const editor_panel_ids[LEVEL_PANEL_COUNT] = {
    "scene",   "hierarchy", "place",   "inspector", "terrain",
    "widgets", "assets",    "console", "timeline",  "profiler"};
static const char *const editor_panel_titles[LEVEL_PANEL_COUNT] = {
    "Scene",   "Hierarchy", "Place",   "Inspector", "Terrain",
    "Widgets", "Assets",    "Console", "Timeline",  "Profiler"};

const char *level_panel_id(level_panel panel)
{
    return (size_t)panel < LEVEL_PANEL_COUNT ? editor_panel_ids[panel] : "";
}

const char *level_panel_title(level_panel panel)
{
    return (size_t)panel < LEVEL_PANEL_COUNT ? editor_panel_titles[panel] : "";
}

/* ---------------------------------------------------------------------------
 * What the panels share.
 * ------------------------------------------------------------------------- */

void editor_show(editor_shown *shown, const char *text)
{
    if (!tb_widget_alive(shown->widget) || tb_str_equal(shown->text, text))
    {
        return;
    }
    (void)tb_fmt_buffer(shown->text, sizeof(shown->text), "%s", text);
    (void)tb_widget_set_text(shown->widget, shown->text);
}

tb_widget editor_label(tb_widget parent, const char *text, const char *style, int32_t row,
                       int32_t column)
{
    const tb_widget label = tb_label(parent, TB_TEMPORARY(tb_label_desc, .text = text));

    if (style != NULL)
    {
        tb_widget_set_style(label, style);
    }
    (void)tb_grid(label,
                  TB_TEMPORARY(tb_grid_options, .row = row, .column = column, .sticky = TB_STICKY_W,
                               .padx = {0.0f, EDITOR_GAP}, .pady = {0.0f, EDITOR_GAP}));
    return label;
}

void editor_field(tb_widget widget, int32_t row)
{
    (void)tb_grid(widget, TB_TEMPORARY(tb_grid_options, .row = row, .column = 1,
                                       .sticky = TB_STICKY_EW, .pady = {0.0f, EDITOR_GAP}));
}

tb_vec4 editor_color(const level_editor *editor, tb_ui_color color)
{
    return tb_gui_theme(editor->gui)->colors[color];
}

void level_editor_say(level_editor *editor, level_severity severity, const char *text)
{
    TB_ASSERT(editor != NULL && text != NULL);
    editor_show(&editor->status, text);
    level_console_log(&editor->console, severity, editor->seconds, text);
}

/* ---------------------------------------------------------------------------
 * The selection.
 * ------------------------------------------------------------------------- */

bool editor_is_selected(const level_editor *editor, uint32_t id)
{
    for (size_t index = 0; index < editor->selected_count; index++)
    {
        if (editor->selected[index] == id)
        {
            return true;
        }
    }
    return false;
}

static void editor_selection_push(level_editor *editor, uint32_t id)
{
    if (editor->selected_count == editor->selected_capacity)
    {
        editor->selected_capacity =
            editor->selected_capacity == 0 ? 16u : editor->selected_capacity * 2;
        editor->selected = (uint32_t *)tb_realloc_array(editor->selected, editor->selected_capacity,
                                                        sizeof(*editor->selected));
    }
    editor->selected[editor->selected_count] = id;
    editor->selected_count++;
}

void editor_select_many(level_editor *editor, const uint32_t *ids, size_t count)
{
    editor->selected_count = 0;
    for (size_t index = 0; index < count; index++)
    {
        if (ids[index] != 0 && !editor_is_selected(editor, ids[index]))
        {
            editor_selection_push(editor, ids[index]);
        }
    }
    editor->selection_version++;
}

void editor_select_only(level_editor *editor, uint32_t id)
{
    if (editor->selected_count == (id != 0 ? 1u : 0u) && (id == 0 || editor->selected[0] == id))
    {
        return;
    }
    editor_select_many(editor, &id, 1);
}

void editor_select_toggle(level_editor *editor, uint32_t id)
{
    size_t kept = 0;

    if (!editor_is_selected(editor, id))
    {
        editor_selection_push(editor, id);
        editor->selection_version++;
        return;
    }
    for (size_t index = 0; index < editor->selected_count; index++)
    {
        if (editor->selected[index] != id)
        {
            editor->selected[kept] = editor->selected[index];
            kept++;
        }
    }
    editor->selected_count = kept;
    editor->selection_version++;
}

/* Forget the chosen actors that are no longer in the level. */
static void editor_selection_prune(level_editor *editor)
{
    size_t kept = 0;

    for (size_t index = 0; index < editor->selected_count; index++)
    {
        if (level_index_of(&editor->world, editor->selected[index]) != SIZE_MAX)
        {
            editor->selected[kept] = editor->selected[index];
            kept++;
        }
    }
    if (kept != editor->selected_count)
    {
        editor->selected_count = kept;
        editor->selection_version++;
    }
}

size_t editor_selected_tops(const level_editor *editor, uint32_t *ids)
{
    const level_world *const world = &editor->world;
    /* Which ids are chosen, to find a chosen ancestor in one walk up. */
    uint8_t *const chosen = (uint8_t *)tb_calloc((size_t)world->next_id + 1u, sizeof(*chosen));
    size_t count = 0;

    for (size_t index = 0; index < editor->selected_count; index++)
    {
        if (editor->selected[index] <= world->next_id)
        {
            chosen[editor->selected[index]] = 1;
        }
    }
    for (size_t index = 0; index < editor->selected_count; index++)
    {
        const level_actor *actor = level_find_actor_const(world, editor->selected[index]);
        bool inside = actor == NULL;
        for (size_t depth = 0; actor != NULL && !inside && depth <= world->actor_count; depth++)
        {
            actor = level_find_actor_const(world, actor->parent);
            inside = actor != NULL && chosen[actor->id] != 0;
        }
        if (!inside)
        {
            ids[count] = editor->selected[index];
            count++;
        }
    }
    tb_free(chosen);
    return count;
}

size_t level_editor_selection(const level_editor *editor, uint32_t *ids, size_t capacity)
{
    TB_ASSERT(editor != NULL);
    TB_ASSERT(ids != NULL || capacity == 0);
    for (size_t index = 0; index < editor->selected_count && index < capacity; index++)
    {
        ids[index] = editor->selected[index];
    }
    return editor->selected_count;
}

uint32_t level_editor_primary(const level_editor *editor)
{
    TB_ASSERT(editor != NULL);
    return editor->selected_count > 0 ? editor->selected[editor->selected_count - 1u] : 0;
}

void level_editor_select(level_editor *editor, uint32_t id)
{
    TB_ASSERT(editor != NULL);
    editor_select_only(editor, level_index_of(&editor->world, id) != SIZE_MAX ? id : 0);
}

/* ---------------------------------------------------------------------------
 * The camera.
 * ------------------------------------------------------------------------- */

void editor_frame_level(level_editor *editor)
{
    editor->target = TB_LITERAL(tb_vec3){0.0f, level_height_at(&editor->world, 0.0f, 0.0f), 0.0f};
    editor->yaw = 0.6f;
    editor->pitch = 0.75f;
    editor->distance = 34.0f;
    editor_place_camera(editor);
}

void editor_frame_selection(level_editor *editor)
{
    const level_actor *const actor = level_find_actor(&editor->world, level_editor_primary(editor));

    if (actor == NULL)
    {
        editor_frame_level(editor);
        return;
    }
    editor->target = level_actor_center(&editor->world, actor);
    editor->distance = 9.0f + 4.0f * level_actor_radius(actor);
    editor_place_camera(editor);
}

/* ---------------------------------------------------------------------------
 * Commands on the level.
 * ------------------------------------------------------------------------- */

void editor_add(level_editor *editor, level_kind kind, float x, float z)
{
    if (editor->world.playing)
    {
        return;
    }
    const uint32_t id = level_edit_add(&editor->edit, kind, x, z);
    if (id == 0)
    {
        level_editor_say(editor, LEVEL_LOG_WARNING, "The level is full.");
        return;
    }
    const level_actor *const added = level_find_actor(&editor->world, id);
    editor_select_only(editor, id);
    (void)tb_fmt_buffer(editor->text, sizeof(editor->text), "Placed %s.",
                        added != NULL ? added->name : "an actor");
    level_editor_say(editor, LEVEL_LOG_INFO, editor->text);
}

void level_editor_delete(level_editor *editor)
{
    tb_gui_stats stats = {0};

    TB_ASSERT(editor != NULL);
    if (editor->world.playing)
    {
        return;
    }
    /* In the timeline, what is deleted is the key chosen there. */
    tb_gui_stats_of(editor->gui, &stats);
    if (tb_widget_equal(stats.focus, editor->widgets.timeline) && editor_delete_key(editor))
    {
        return;
    }
    if (editor->selected_count == 0)
    {
        return;
    }
    uint32_t *const ids = (uint32_t *)tb_calloc(editor->selected_count, sizeof(*ids));
    const size_t count = editor_selected_tops(editor, ids);
    const size_t before = editor->world.actor_count;
    (void)level_edit_delete(&editor->edit, ids, count);
    tb_free(ids);
    (void)tb_fmt_buffer(editor->text, sizeof(editor->text), "Deleted %u.",
                        (unsigned)(before - editor->world.actor_count));
    level_editor_say(editor, LEVEL_LOG_INFO, editor->text);
}

void level_editor_duplicate(level_editor *editor)
{
    TB_ASSERT(editor != NULL);
    if (editor->world.playing || editor->selected_count == 0)
    {
        return;
    }
    uint32_t *const ids = (uint32_t *)tb_calloc(editor->selected_count, sizeof(*ids));
    uint32_t *const copies = (uint32_t *)tb_calloc(editor->selected_count, sizeof(*copies));
    const size_t count = editor_selected_tops(editor, ids);
    const size_t copied = level_edit_duplicate(&editor->edit, ids, count, copies);
    if (copied > 0)
    {
        editor_select_many(editor, copies, count);
        (void)tb_fmt_buffer(editor->text, sizeof(editor->text), "Duplicated %u.", (unsigned)copied);
        level_editor_say(editor, LEVEL_LOG_INFO, editor->text);
    }
    else
    {
        level_editor_say(editor, LEVEL_LOG_WARNING,
                         "A level has one player and one finish: they are not copied.");
    }
    tb_free(copies);
    tb_free(ids);
}

/* Put the selection in a new group, where the primary actor is. */
void editor_group(level_editor *editor)
{
    const level_actor *const primary =
        level_find_actor(&editor->world, level_editor_primary(editor));

    if (editor->world.playing || primary == NULL)
    {
        return;
    }
    const uint32_t parent = primary->parent;
    const float x = primary->x;
    const float z = primary->z;
    uint32_t *const ids = (uint32_t *)tb_calloc(editor->selected_count, sizeof(*ids));
    const size_t count = editor_selected_tops(editor, ids);
    /* Three actions, one step. */
    tb_history_begin(editor->edit.history, "Group");
    const uint32_t group = level_edit_add(&editor->edit, LEVEL_GROUP, x, z);
    if (group != 0)
    {
        (void)level_edit_reparent(&editor->edit, &group, 1, parent, SIZE_MAX);
        (void)level_edit_reparent(&editor->edit, ids, count, group, SIZE_MAX);
    }
    tb_history_end(editor->edit.history);
    tb_free(ids);
    if (group != 0)
    {
        editor_select_only(editor, group);
        level_editor_say(editor, LEVEL_LOG_INFO, "Grouped.");
    }
}

void level_editor_undo(level_editor *editor)
{
    TB_ASSERT(editor != NULL);
    const char *const name = tb_history_undo_name(editor->edit.history);

    (void)tb_fmt_buffer(editor->text, sizeof(editor->text), "Undid %s.", name != NULL ? name : "");
    if (level_edit_undo(&editor->edit))
    {
        level_editor_say(editor, LEVEL_LOG_INFO, editor->text);
    }
}

void level_editor_redo(level_editor *editor)
{
    TB_ASSERT(editor != NULL);
    const char *const name = tb_history_redo_name(editor->edit.history);

    (void)tb_fmt_buffer(editor->text, sizeof(editor->text), "Redid %s.", name != NULL ? name : "");
    if (level_edit_redo(&editor->edit))
    {
        level_editor_say(editor, LEVEL_LOG_INFO, editor->text);
    }
}

bool level_editor_modified(const level_editor *editor)
{
    TB_ASSERT(editor != NULL);
    return !tb_history_saved(editor->edit.history);
}

/* ---------------------------------------------------------------------------
 * Play.
 * ------------------------------------------------------------------------- */

void editor_stop(level_editor *editor)
{
    if (editor->world.playing)
    {
        editor->target = editor->edit_target;
        editor->distance = editor->edit_distance;
    }
    level_play_end(&editor->world);
    memset(editor->held, 0, sizeof(editor->held));
    (void)tb_widget_set_text(editor->widgets.play, "Play");
    (void)tb_var_set_float(editor->collected, 0.0);
    /* The actors with keys are where the timeline's time has them. */
    level_set_time(&editor->world, editor->world.time);
}

void level_editor_toggle_play(level_editor *editor)
{
    TB_ASSERT(editor != NULL);
    if (editor->world.playing)
    {
        editor_stop(editor);
        level_editor_say(editor, LEVEL_LOG_INFO, "Stopped.");
        return;
    }
    if (!level_play_begin(&editor->world))
    {
        level_editor_say(editor, LEVEL_LOG_WARNING, "There is no player to play the level with.");
        (void)tb_gui_message_box(editor->gui, "No player",
                                 "Drag a Player into the scene, then play.", TB_MESSAGE_OK, NULL,
                                 NULL);
        return;
    }
    /* The camera comes nearer, and follows the player. */
    editor->animating = false;
    editor->edit_target = editor->target;
    editor->edit_distance = editor->distance;
    editor->distance = EDITOR_PLAY_DISTANCE;
    tb_gui_clear_focus(editor->gui);
    (void)tb_widget_set_text(editor->widgets.play, "Stop");
    level_editor_say(editor, LEVEL_LOG_INFO, "Playing: W A S D move. Reach the finish.");
}

/* A step of the level, and what the player is told of it. */
static void editor_play(level_editor *editor, float seconds)
{
    level_world *const world = &editor->world;
    const float right = (editor->held[EDITOR_KEY_RIGHT] ? 1.0f : 0.0f) -
                        (editor->held[EDITOR_KEY_LEFT] ? 1.0f : 0.0f);
    const float forward = (editor->held[EDITOR_KEY_FORWARD] ? 1.0f : 0.0f) -
                          (editor->held[EDITOR_KEY_BACK] ? 1.0f : 0.0f);
    /* The keys move the player as the camera sees it: forward is away. */
    const float along_x = right * cosf(editor->yaw) - forward * sinf(editor->yaw);
    const float along_z = right * sinf(editor->yaw) + forward * cosf(editor->yaw);
    const level_play_event happened = level_play_step(world, along_x, along_z, seconds);
    const level_actor *const player = level_first_of(world, LEVEL_PLAYER);
    const size_t pickups = level_count_of(world, LEVEL_PICKUP);

    if (player != NULL)
    {
        editor->target = level_actor_center(world, player);
    }
    switch (happened)
    {
    case LEVEL_PLAY_NOTHING:
        break;
    case LEVEL_PLAY_COLLECTED:
        (void)tb_var_set_float(editor->collected,
                               pickups > 0 ? (double)world->collected / (double)pickups : 0.0);
        level_editor_say(editor, LEVEL_LOG_INFO, "Collected a pickup.");
        break;
    case LEVEL_PLAY_CAUGHT:
        level_editor_say(editor, LEVEL_LOG_WARNING, "Caught! Back to the start.");
        break;
    case LEVEL_PLAY_FINISHED: {
        char text[EDITOR_TEXT] = {0};
        (void)tb_fmt_buffer(text, sizeof(text),
                            "You reached the finish with %u of %u pickups, worth %d.",
                            (unsigned)world->collected, (unsigned)pickups, (int)world->score);
        editor_stop(editor);
        level_editor_say(editor, LEVEL_LOG_INFO, "Level complete.");
        (void)tb_gui_message_box(editor->gui, "Level complete", text, TB_MESSAGE_OK, NULL, NULL);
        break;
    }
    }
}

bool level_editor_feed_key(level_editor *editor, tb_key key, bool down, bool repeat)
{
    static const tb_key keys[EDITOR_KEY_COUNT][2] = {
        TB_ENTRY(EDITOR_KEY_FORWARD, {TB_KEY_W, TB_KEY_UP}),
        TB_ENTRY(EDITOR_KEY_BACK, {TB_KEY_S, TB_KEY_DOWN}),
        TB_ENTRY(EDITOR_KEY_LEFT, {TB_KEY_A, TB_KEY_LEFT}),
        TB_ENTRY(EDITOR_KEY_RIGHT, {TB_KEY_D, TB_KEY_RIGHT})};

    TB_ASSERT(editor != NULL);
    if (key == TB_KEY_F5)
    {
        if (down && !repeat)
        {
            level_editor_toggle_play(editor);
        }
        return true;
    }
    /* While the level is played, its keys are the game's, not the GUI's. */
    for (size_t index = 0; editor->world.playing && index < EDITOR_KEY_COUNT; index++)
    {
        if (keys[index][0] == key || keys[index][1] == key)
        {
            editor->held[index] = down;
            return true;
        }
    }
    return false;
}

/* ---------------------------------------------------------------------------
 * The level's file.
 * ------------------------------------------------------------------------- */

/* The file to save to or to open: the dialog's, where the program has one. */
static bool editor_choose_path(level_editor *editor, bool saving)
{
    if (editor->desc.choose_path != NULL)
    {
        return editor->desc.choose_path(editor->desc.user, saving, editor->path,
                                        sizeof(editor->path));
    }
    if (editor->path[0] == '\0')
    {
        level_editor_say(editor, LEVEL_LOG_WARNING, "There is nowhere to keep a level.");
        return false;
    }
    return true;
}

/* Another level is in the world: nothing of the last one is kept. */
static void editor_level_replaced(level_editor *editor)
{
    level_edit_reset(&editor->edit);
    editor_select_only(editor, 0);
    editor->key = 0;
    editor->animating = false;
    level_set_time(&editor->world, 0.0f);
}

bool level_editor_new(level_editor *editor)
{
    TB_ASSERT(editor != NULL);
    editor_stop(editor);
    level_clear_actors(&editor->world);
    level_flatten(&editor->world);
    editor_level_replaced(editor);
    level_editor_say(editor, LEVEL_LOG_INFO, "A new level: flat ground, and no actors.");
    return true;
}

static void editor_sample(level_editor *editor)
{
    const uint64_t terrain = editor->world.terrain_version;
    const uint64_t actors = editor->world.actors_version;
    const uint64_t keys = editor->world.keys_version;

    editor_stop(editor);
    level_world_free(&editor->world);
    level_world_init(&editor->world);
    /* The versions go on from where they were: what shows the level sees
     * that it changed. */
    editor->world.terrain_version += terrain;
    editor->world.actors_version += actors;
    editor->world.keys_version += keys + 1u;
    editor_level_replaced(editor);
    level_editor_say(editor, LEVEL_LOG_INFO, "The sample level.");
}

bool level_editor_save(level_editor *editor)
{
    level_file_error error = {0};

    TB_ASSERT(editor != NULL);
    editor_stop(editor);
    if (!editor_choose_path(editor, true))
    {
        return false;
    }
    if (!level_save_file(&editor->world, editor->path, &error))
    {
        level_editor_say(editor, LEVEL_LOG_ERROR, error.message);
        return false;
    }
    tb_history_mark_saved(editor->edit.history);
    (void)tb_fmt_buffer(editor->text, sizeof(editor->text), "Saved %s", editor->path);
    level_editor_say(editor, LEVEL_LOG_INFO, editor->text);
    return true;
}

bool level_editor_open(level_editor *editor)
{
    level_file_error error = {0};

    TB_ASSERT(editor != NULL);
    editor_stop(editor);
    if (!editor_choose_path(editor, false))
    {
        return false;
    }
    if (!level_load_file(&editor->world, editor->path, &error))
    {
        level_editor_say(editor, LEVEL_LOG_ERROR, error.message);
        return false;
    }
    editor_level_replaced(editor);
    (void)tb_fmt_buffer(editor->text, sizeof(editor->text), "Opened %s", editor->path);
    level_editor_say(editor, LEVEL_LOG_INFO, editor->text);
    return true;
}

/* ---------------------------------------------------------------------------
 * What the menus and the buttons call.
 * ------------------------------------------------------------------------- */

static void editor_on_new_answer(tb_message_result result, void *user)
{
    if (result == TB_MESSAGE_RESULT_YES)
    {
        (void)level_editor_new((level_editor *)user);
    }
}

static void editor_on_new(const tb_gui_event *event, void *user)
{
    level_editor *const editor = (level_editor *)user;

    (void)event;
    if (!level_editor_modified(editor))
    {
        (void)level_editor_new(editor);
        return;
    }
    (void)tb_gui_message_box(editor->gui, "New level",
                             "Start a new level? What is not saved of this one is lost.",
                             TB_MESSAGE_YES_NO, editor_on_new_answer, editor);
}

static void editor_on_open(const tb_gui_event *event, void *user)
{
    (void)event;
    (void)level_editor_open((level_editor *)user);
}

static void editor_on_save(const tb_gui_event *event, void *user)
{
    (void)event;
    (void)level_editor_save((level_editor *)user);
}

static void editor_on_sample(const tb_gui_event *event, void *user)
{
    (void)event;
    editor_sample((level_editor *)user);
}

static void editor_on_close(const tb_gui_event *event, void *user)
{
    const level_editor *const editor = (const level_editor *)user;

    (void)event;
    editor->desc.on_close(editor->desc.user);
}

static void editor_on_undo(const tb_gui_event *event, void *user)
{
    (void)event;
    level_editor_undo((level_editor *)user);
}

static void editor_on_redo(const tb_gui_event *event, void *user)
{
    (void)event;
    level_editor_redo((level_editor *)user);
}

static void editor_on_delete(const tb_gui_event *event, void *user)
{
    (void)event;
    level_editor_delete((level_editor *)user);
}

static void editor_on_duplicate(const tb_gui_event *event, void *user)
{
    (void)event;
    level_editor_duplicate((level_editor *)user);
}

static void editor_on_group(const tb_gui_event *event, void *user)
{
    (void)event;
    editor_group((level_editor *)user);
}

static void editor_on_play(const tb_gui_event *event, void *user)
{
    (void)event;
    level_editor_toggle_play((level_editor *)user);
}

static void editor_on_frame_level(const tb_gui_event *event, void *user)
{
    (void)event;
    editor_frame_level((level_editor *)user);
}

static void editor_on_frame_selection(const tb_gui_event *event, void *user)
{
    (void)event;
    editor_frame_selection((level_editor *)user);
}

static void editor_on_flatten(const tb_gui_event *event, void *user)
{
    level_editor *const editor = (level_editor *)user;

    (void)event;
    level_edit_stroke_begin(&editor->edit);
    level_flatten(&editor->world);
    (void)level_edit_stroke_end(&editor->edit, "Flatten Terrain");
    level_editor_say(editor, LEVEL_LOG_INFO, "The terrain is flat.");
}

static void editor_on_hills(const tb_gui_event *event, void *user)
{
    level_editor *const editor = (level_editor *)user;

    (void)event;
    level_edit_stroke_begin(&editor->edit);
    level_hills(&editor->world, (uint32_t)(editor->seconds * 100.0) + 1u);
    (void)level_edit_stroke_end(&editor->edit, "New Hills");
    level_editor_say(editor, LEVEL_LOG_INFO, "New hills.");
}

static void editor_on_about(const tb_gui_event *event, void *user)
{
    const level_editor *const editor = (const level_editor *)user;

    (void)event;
    (void)tb_gui_message_box(
        editor->gui, "Level Editor",
        "A small game engine editor, made with the engine's own GUI: every widget here is "
        "drawn by the toolkit, and none by the operating system.",
        TB_MESSAGE_OK, NULL, NULL);
}

/* Show a panel that was closed, or bring its tab to the front. */
static void editor_on_show_panel(const tb_gui_event *event, void *user)
{
    const editor_panel_item *const item = (const editor_panel_item *)user;

    (void)event;
    (void)tb_dock_show(item->editor->widgets.dock, editor_panel_ids[item->panel]);
}

static void editor_on_reset_layout(const tb_gui_event *event, void *user)
{
    level_editor *const editor = (level_editor *)user;

    (void)event;
    if (tb_dock_reset(editor->widgets.dock))
    {
        level_editor_say(editor, LEVEL_LOG_INFO, "The panels are back where they began.");
    }
}

/* A button of the Place panel: its actor is added where the camera looks. */
static void editor_on_place(const tb_gui_event *event, void *user)
{
    level_editor *const editor = (level_editor *)user;

    for (size_t kind = 0; kind < LEVEL_KIND_COUNT; kind++)
    {
        if (tb_text_equal(tb_widget_name(event->widget),
                          tb_text_from_cstr(level_kind_name((level_kind)kind))))
        {
            editor_add(editor, (level_kind)kind, editor->target.x, editor->target.z);
        }
    }
}

/* ---------------------------------------------------------------------------
 * Building the interface.
 * ------------------------------------------------------------------------- */

static void editor_menu_item(tb_widget menu, level_editor *editor, const char *label,
                             const char *accelerator, tb_gui_callback *command)
{
    (void)tb_menu_add(menu,
                      TB_TEMPORARY(tb_menu_item_desc, .label = label, .accelerator = accelerator,
                                   .command = command, .user = editor));
}

static void editor_build_menus(level_editor *editor, tb_widget root)
{
    const tb_widget bar = tb_menubar(root);
    const tb_widget file = tb_menu(bar);
    const tb_widget edit = tb_menu(bar);
    const tb_widget view = tb_menu(bar);
    const tb_widget terrain = tb_menu(bar);
    const tb_widget window = tb_menu(bar);
    const tb_widget help = tb_menu(bar);
    const tb_menu_item_desc line = {.kind = TB_MENU_ITEM_SEPARATOR};

    editor->widgets.menubar = bar;
    editor->widgets.file_menu = file;
    editor->widgets.edit_menu = edit;
    (void)tb_grid(bar, TB_TEMPORARY(tb_grid_options, .row = 0, .sticky = TB_STICKY_EW));
    editor_menu_item(file, editor, "&New Level", "Ctrl+N", editor_on_new);
    editor_menu_item(file, editor, "&Open", "Ctrl+O", editor_on_open);
    editor_menu_item(file, editor, "&Save", "Ctrl+S", editor_on_save);
    (void)tb_menu_add(file, &line);
    editor_menu_item(file, editor, "Sa&mple Level", NULL, editor_on_sample);
    if (editor->desc.on_close != NULL)
    {
        (void)tb_menu_add(file, &line);
        editor_menu_item(file, editor, "&Close", NULL, editor_on_close);
    }
    editor->widgets.undo_item = tb_menu_item_count(edit);
    editor_menu_item(edit, editor, "&Undo", "Ctrl+Z", editor_on_undo);
    editor->widgets.redo_item = tb_menu_item_count(edit);
    editor_menu_item(edit, editor, "&Redo", "Ctrl+Y", editor_on_redo);
    (void)tb_menu_add(edit, &line);
    editor_menu_item(edit, editor, "D&uplicate", "Ctrl+D", editor_on_duplicate);
    editor_menu_item(edit, editor, "&Delete", "Del", editor_on_delete);
    editor_menu_item(edit, editor, "&Group", "Ctrl+G", editor_on_group);
    editor_menu_item(view, editor, "Frame the &Level", "Home", editor_on_frame_level);
    editor_menu_item(view, editor, "Frame the &Selection", "F", editor_on_frame_selection);
    editor_menu_item(terrain, editor, "&Flatten", NULL, editor_on_flatten);
    editor_menu_item(terrain, editor, "New &Hills", NULL, editor_on_hills);
    for (size_t panel = 0; panel < LEVEL_PANEL_COUNT; panel++)
    {
        editor->panel_items[panel] =
            TB_LITERAL(editor_panel_item){.editor = editor, .panel = (level_panel)panel};
        (void)tb_menu_add(window,
                          TB_TEMPORARY(tb_menu_item_desc, .label = editor_panel_titles[panel],
                                       .command = editor_on_show_panel,
                                       .user = &editor->panel_items[panel]));
    }
    (void)tb_menu_add(window, &line);
    editor_menu_item(window, editor, "&Reset Layout", NULL, editor_on_reset_layout);
    editor_menu_item(help, editor, "&About", NULL, editor_on_about);
    (void)tb_menubar_add(bar, "&File", file);
    (void)tb_menubar_add(bar, "&Edit", edit);
    (void)tb_menubar_add(bar, "&View", view);
    (void)tb_menubar_add(bar, "&Terrain", terrain);
    (void)tb_menubar_add(bar, "&Window", window);
    (void)tb_menubar_add(bar, "&Help", help);
}

static void editor_build_toolbar(level_editor *editor, tb_widget root)
{
    const tb_widget bar = tb_toolbar(root);
    const tb_widget tools = tb_segmented(
        bar, TB_TEMPORARY(tb_segmented_desc, .values = "Select\nSculpt", .variable = editor->tool));
    const tb_widget divider =
        tb_separator(bar, TB_TEMPORARY(tb_separator_desc, .orient = TB_GUI_ORIENT_VERTICAL));
    const tb_widget play = tb_button(bar, TB_TEMPORARY(tb_button_desc, .text = "Play",
                                                       .command = editor_on_play, .user = editor));
    const tb_widget frame =
        tb_button(bar, TB_TEMPORARY(tb_button_desc, .text = "Frame",
                                    .command = editor_on_frame_level, .user = editor));
    const tb_widget grid = tb_checkbutton(
        bar, TB_TEMPORARY(tb_checkbutton_desc, .text = "Grid", .variable = editor->show_grid));
    const tb_widget title = tb_label(bar, TB_TEMPORARY(tb_label_desc, .text = ""));
    const tb_widget look_label = tb_label(bar, TB_TEMPORARY(tb_label_desc, .text = "Look"));
    const char *looks[8] = {0};
    size_t look_count = 0;

    for (size_t index = 0;
         index < tb_gui_look_count(editor->gui) && look_count < EDITOR_COUNT_OF(looks); index++)
    {
        looks[look_count] = tb_gui_look_at(editor->gui, index)->name;
        look_count++;
    }
    const tb_widget look =
        tb_combobox(bar, TB_TEMPORARY(tb_combobox_desc, .values = looks, .value_count = look_count,
                                      .variable = editor->look, .width = 10));
    const tb_widget dark =
        tb_switch(bar, TB_TEMPORARY(tb_switch_desc, .text = "Dark", .variable = editor->appearance,
                                    .on_value = "dark", .off_value = "light"));

    editor->widgets.play = play;
    editor->widgets.title = title;
    editor->title.widget = title;
    tb_widget_set_style(play, "Accent.Button");
    tb_widget_set_style(frame, "Tool.Button");
    tb_widget_set_style(title, "Secondary.Label");
    tb_widget_set_style(look_label, "Secondary.Label");
    (void)tb_tooltip(tools,
                     TB_TEMPORARY(tb_tooltip_desc, .text = "Choose and move actors, or sculpt the "
                                                           "terrain with the brush"));
    (void)tb_tooltip(
        play, TB_TEMPORARY(tb_tooltip_desc, .text = "Play the level: W A S D move the player"));
    (void)tb_tooltip(frame, TB_TEMPORARY(tb_tooltip_desc, .text = "Look at the whole level"));
    (void)tb_tooltip(dark,
                     TB_TEMPORARY(tb_tooltip_desc, .text = "Switch between the light and the dark "
                                                           "appearance"));
    (void)tb_grid(bar, TB_TEMPORARY(tb_grid_options, .row = 1, .sticky = TB_STICKY_EW));
    (void)tb_grid(tools, TB_TEMPORARY(tb_grid_options, .column = 0, .padx = {0.0f, EDITOR_PAD}));
    (void)tb_grid(divider, TB_TEMPORARY(tb_grid_options, .column = 1, .sticky = TB_STICKY_NS));
    (void)tb_grid(play,
                  TB_TEMPORARY(tb_grid_options, .column = 2, .padx = {EDITOR_PAD, EDITOR_GAP}));
    (void)tb_grid(frame, TB_TEMPORARY(tb_grid_options, .column = 3));
    (void)tb_grid(grid, TB_TEMPORARY(tb_grid_options, .column = 4, .padx = {EDITOR_GAP, 0.0f}));
    /* The level's name takes the room between the tools and the looks. */
    (void)tb_grid(title,
                  TB_TEMPORARY(tb_grid_options, .column = 5, .padx = {EDITOR_PAD, EDITOR_PAD}));
    (void)tb_grid_column_configure(bar, 5, TB_TEMPORARY(tb_grid_track, .weight = 1.0f));
    (void)tb_grid(look_label,
                  TB_TEMPORARY(tb_grid_options, .column = 6, .padx = {0.0f, EDITOR_GAP}));
    (void)tb_grid(look, TB_TEMPORARY(tb_grid_options, .column = 7, .padx = {0.0f, EDITOR_PAD}));
    (void)tb_grid(dark, TB_TEMPORARY(tb_grid_options, .column = 8));
}

/* The Place panel: a button for each kind, clicked or dragged into the
 * scene. */
static tb_widget editor_build_place(level_editor *editor, tb_widget parent)
{
    static const char *const hints[LEVEL_KIND_COUNT] = {"The one you move. A level has one.",
                                                        "Chases the player when near.",
                                                        "Collected by touching it.",
                                                        "Reaching it ends the level.",
                                                        "Scenery.",
                                                        "A folder of other actors."};
    const tb_widget page = tb_frame(parent, TB_TEMPORARY(tb_frame_desc, .padding = EDITOR_PAD));
    const tb_widget caption =
        tb_label(page, TB_TEMPORARY(tb_label_desc,
                                    .text = "Drag an actor into the scene, or click to "
                                            "add it where the camera looks.",
                                    .wrap_length = EDITOR_SIDE_WIDTH - 3.0f * EDITOR_PAD));

    tb_widget_set_style(caption, "Secondary.Label");
    (void)tb_grid(
        caption, TB_TEMPORARY(tb_grid_options, .sticky = TB_STICKY_EW, .pady = {0.0f, EDITOR_PAD}));
    for (size_t kind = 0; kind < LEVEL_KIND_COUNT; kind++)
    {
        const level_kind value = (level_kind)kind;
        const char *const name = level_kind_name(value);
        const tb_widget button =
            tb_button(page, TB_TEMPORARY(tb_button_desc, .text = name, .command = editor_on_place,
                                         .user = editor));
        tb_widget_set_name(button, name);
        (void)tb_tooltip(button, TB_TEMPORARY(tb_tooltip_desc, .text = hints[kind]));
        (void)tb_drag_source(button, TB_TEMPORARY(tb_gui_drag_desc, .type = "actor", .data = &value,
                                                  .size = sizeof(value), .text = name));
        (void)tb_grid(button, TB_TEMPORARY(tb_grid_options, .row = (int32_t)kind + 1,
                                           .sticky = TB_STICKY_EW, .pady = {0.0f, EDITOR_GAP}));
    }
    (void)tb_grid_column_configure(page, 0, TB_TEMPORARY(tb_grid_track, .weight = 1.0f));
    return page;
}

static tb_widget editor_build_terrain(level_editor *editor, tb_widget parent)
{
    static const char *const brushes[LEVEL_BRUSH_COUNT] = {"Raise", "Lower", "Smooth", "Flatten"};
    static const char *const values[LEVEL_BRUSH_COUNT] = {"0", "1", "2", "3"};
    const tb_widget page = tb_frame(parent, TB_TEMPORARY(tb_frame_desc, .padding = EDITOR_PAD));
    const tb_widget brush = tb_labelframe(page, TB_TEMPORARY(tb_labelframe_desc, .text = "Brush"));
    const tb_widget shape = tb_labelframe(page, TB_TEMPORARY(tb_labelframe_desc, .text = "Shape"));
    const tb_widget whole =
        tb_labelframe(page, TB_TEMPORARY(tb_labelframe_desc, .text = "Whole terrain"));
    const tb_widget level = tb_labelframe(page, TB_TEMPORARY(tb_labelframe_desc, .text = "Play"));
    const tb_widget note =
        tb_label(page, TB_TEMPORARY(tb_label_desc,
                                    .text = "Choose Sculpt in the tool bar, then hold the "
                                            "left button over the ground. A stroke is one "
                                            "step to undo.",
                                    .wrap_length = EDITOR_SIDE_WIDTH));
    const tb_widget groups[] = {note, brush, shape, whole, level};

    tb_widget_set_style(note, "Secondary.Label");
    for (size_t index = 0; index < EDITOR_COUNT_OF(groups); index++)
    {
        (void)tb_grid(groups[index],
                      TB_TEMPORARY(tb_grid_options, .row = (int32_t)index, .sticky = TB_STICKY_EW,
                                   .pady = {0.0f, EDITOR_PAD}));
    }
    (void)tb_grid_column_configure(page, 0, TB_TEMPORARY(tb_grid_track, .weight = 1.0f));
    for (size_t index = 0; index < LEVEL_BRUSH_COUNT; index++)
    {
        const tb_widget radio =
            tb_radiobutton(brush, TB_TEMPORARY(tb_radiobutton_desc, .text = brushes[index],
                                               .variable = editor->brush, .value = values[index]));
        (void)tb_grid(radio, TB_TEMPORARY(tb_grid_options, .row = (int32_t)(index / 2u),
                                          .column = (int32_t)(index % 2u), .sticky = TB_STICKY_W,
                                          .padx = {0.0f, EDITOR_PAD}, .pady = {0.0f, EDITOR_GAP}));
    }
    (void)editor_label(shape, "Radius", NULL, 0, 0);
    editor_field(tb_scale(shape, TB_TEMPORARY(tb_scale_desc, .variable = editor->radius,
                                              .from = 1.0f, .to = 10.0f, .resolution = 0.5f,
                                              .show_value = true, .format = "%.1f m")),
                 0);
    (void)editor_label(shape, "Strength", NULL, 1, 0);
    editor_field(
        tb_scale(shape, TB_TEMPORARY(tb_scale_desc, .variable = editor->strength, .from = 0.5f,
                                     .to = 8.0f, .resolution = 0.5f, .show_value = true)),
        1);
    (void)tb_grid_column_configure(shape, 1, TB_TEMPORARY(tb_grid_track, .weight = 1.0f));
    const tb_widget flatten =
        tb_button(whole, TB_TEMPORARY(tb_button_desc, .text = "Flatten",
                                      .command = editor_on_flatten, .user = editor));
    const tb_widget hills =
        tb_button(whole, TB_TEMPORARY(tb_button_desc, .text = "New hills",
                                      .command = editor_on_hills, .user = editor));
    (void)tb_grid(
        flatten, TB_TEMPORARY(tb_grid_options, .sticky = TB_STICKY_EW, .padx = {0.0f, EDITOR_GAP}));
    (void)tb_grid(hills, TB_TEMPORARY(tb_grid_options, .column = 1, .sticky = TB_STICKY_EW));
    (void)tb_grid_column_configure(whole, 0,
                                   TB_TEMPORARY(tb_grid_track, .weight = 1.0f, .uniform = "all"));
    (void)tb_grid_column_configure(whole, 1,
                                   TB_TEMPORARY(tb_grid_track, .weight = 1.0f, .uniform = "all"));
    (void)editor_label(level, "Pickups", NULL, 0, 0);
    editor_field(
        tb_progressbar(level, TB_TEMPORARY(tb_progressbar_desc, .variable = editor->collected,
                                           .maximum = 1.0f)),
        0);
    (void)tb_grid_column_configure(level, 1, TB_TEMPORARY(tb_grid_track, .weight = 1.0f));
    return page;
}

/* The dock: the scene in the middle, the hierarchy at its left, the
 * inspector at its right, and the assets, the console, the timeline and
 * the profiler as tabs under it. The scene's panel is seen through, to the
 * 3D scene the renderer draws under the GUI. */
static void editor_build_dock(level_editor *editor, tb_widget root)
{
    const tb_widget dock = tb_dock(root, NULL);
    tb_widget panels[LEVEL_PANEL_COUNT] = TB_ZERO;
    const tb_dock_panel_desc places[LEVEL_PANEL_COUNT] = {
        TB_ENTRY(LEVEL_PANEL_SCENE, {.see_through = true}),
        TB_ENTRY(LEVEL_PANEL_HIERARCHY, {.closable = true,
                                         .beside = "scene",
                                         .side = TB_DOCK_LEFT,
                                         .share = EDITOR_LEFT_SHARE}),
        TB_ENTRY(LEVEL_PANEL_PLACE, {.closable = true, .beside = "hierarchy"}),
        TB_ENTRY(LEVEL_PANEL_INSPECTOR,
                 {.closable = true, .side = TB_DOCK_RIGHT, .share = EDITOR_RIGHT_SHARE}),
        TB_ENTRY(LEVEL_PANEL_TERRAIN, {.closable = true, .beside = "inspector"}),
        TB_ENTRY(LEVEL_PANEL_WIDGETS, {.closable = true, .beside = "inspector"}),
        TB_ENTRY(LEVEL_PANEL_ASSETS, {.closable = true,
                                      .beside = "scene",
                                      .side = TB_DOCK_BOTTOM,
                                      .share = EDITOR_BOTTOM_SHARE}),
        TB_ENTRY(LEVEL_PANEL_CONSOLE, {.closable = true, .beside = "assets"}),
        TB_ENTRY(LEVEL_PANEL_TIMELINE, {.closable = true, .beside = "assets"}),
        TB_ENTRY(LEVEL_PANEL_PROFILER, {.closable = true, .beside = "assets"})};
    /* The right side before the left, and the left before what is under
     * the scene: each takes its share of what the scene has then. */
    static const level_panel order[LEVEL_PANEL_COUNT] = {
        LEVEL_PANEL_SCENE,     LEVEL_PANEL_INSPECTOR, LEVEL_PANEL_TERRAIN, LEVEL_PANEL_WIDGETS,
        LEVEL_PANEL_HIERARCHY, LEVEL_PANEL_PLACE,     LEVEL_PANEL_ASSETS,  LEVEL_PANEL_CONSOLE,
        LEVEL_PANEL_TIMELINE,  LEVEL_PANEL_PROFILER};

    editor->widgets.dock = dock;
    (void)tb_grid(dock, TB_TEMPORARY(tb_grid_options, .row = 2, .sticky = TB_STICKY_NSEW));
    (void)tb_grid_column_configure(root, 0, TB_TEMPORARY(tb_grid_track, .weight = 1.0f));
    (void)tb_grid_row_configure(root, 2, TB_TEMPORARY(tb_grid_track, .weight = 1.0f));
    panels[LEVEL_PANEL_SCENE] = editor_build_viewport(editor, dock);
    panels[LEVEL_PANEL_HIERARCHY] = editor_build_hierarchy(editor, dock);
    panels[LEVEL_PANEL_PLACE] = editor_build_place(editor, dock);
    panels[LEVEL_PANEL_INSPECTOR] = editor_build_inspector(editor, dock);
    panels[LEVEL_PANEL_TERRAIN] = editor_build_terrain(editor, dock);
    panels[LEVEL_PANEL_WIDGETS] =
        level_gallery_build(editor->gui, dock, editor->desc.picture, editor->sample);
    panels[LEVEL_PANEL_ASSETS] = editor_build_assets(editor, dock);
    panels[LEVEL_PANEL_CONSOLE] = editor_build_console(editor, dock);
    panels[LEVEL_PANEL_TIMELINE] = editor_build_timeline(editor, dock);
    panels[LEVEL_PANEL_PROFILER] = editor_build_profiler(editor, dock);
    for (size_t index = 0; index < LEVEL_PANEL_COUNT; index++)
    {
        const level_panel panel = order[index];
        tb_dock_panel_desc desc = places[panel];
        desc.id = editor_panel_ids[panel];
        desc.title = editor_panel_titles[panel];
        (void)tb_dock_add(dock, panels[panel], &desc);
    }
    /* Each group opens on its first tab. */
    (void)tb_dock_select(dock, "hierarchy");
    (void)tb_dock_select(dock, "inspector");
    (void)tb_dock_select(dock, "assets");
}

static void editor_build_status(level_editor *editor, tb_widget root)
{
    const tb_widget bar = tb_statusbar(root);

    editor->status.widget = tb_label(bar, TB_TEMPORARY(tb_label_desc, .text = ""));
    editor->hint.widget = tb_label(bar, TB_TEMPORARY(tb_label_desc, .text = ""));
    editor->counts.widget = tb_label(bar, TB_TEMPORARY(tb_label_desc, .text = ""));
    editor->widgets.status = editor->status.widget;
    tb_widget_set_style(editor->hint.widget, "Secondary.Label");
    (void)tb_grid(bar, TB_TEMPORARY(tb_grid_options, .row = 3, .sticky = TB_STICKY_EW));
    (void)tb_grid(editor->status.widget, TB_TEMPORARY(tb_grid_options, .sticky = TB_STICKY_W));
    (void)tb_grid(editor->hint.widget,
                  TB_TEMPORARY(tb_grid_options, .column = 1, .sticky = TB_STICKY_E,
                               .padx = {EDITOR_PAD, EDITOR_PAD}));
    (void)tb_grid(editor->counts.widget,
                  TB_TEMPORARY(tb_grid_options, .column = 2, .sticky = TB_STICKY_E));
    (void)tb_grid_column_configure(bar, 0, TB_TEMPORARY(tb_grid_track, .weight = 1.0f));
}

/* ---------------------------------------------------------------------------
 * Each update.
 * ------------------------------------------------------------------------- */

/* The file's name in a path: what follows its last separator. */
static const char *editor_file_name(const char *path)
{
    const char *name = path;

    for (const char *at = path; *at != '\0'; at++)
    {
        if (*at == '/' || *at == '\\')
        {
            name = at + 1;
        }
    }
    return name;
}

/* An item of the Edit menu that names the step it would take: "Undo Move
 * Crate 1", dimmed when there is none. */
static void editor_step_item(const level_editor *editor, editor_shown *shown, size_t item,
                             const char *verb, const char *step)
{
    char label[EDITOR_TEXT] = {0};

    (void)tb_fmt_buffer(label, sizeof(label), "&%s%s%s", verb, step != NULL ? " " : "",
                        step != NULL ? step : "");
    if (tb_str_equal(shown->text, label))
    {
        return;
    }
    (void)tb_fmt_buffer(shown->text, sizeof(shown->text), "%s", label);
    (void)tb_menu_set_item_label(editor->widgets.edit_menu, item, label);
    (void)tb_menu_set_item_enabled(editor->widgets.edit_menu, item, step != NULL);
}

/* What the bars say: the tool in hand, how much is in the level, the
 * level's name, and the steps Undo and Redo would take. */
static void editor_bars_tick(level_editor *editor)
{
    const level_world *const world = &editor->world;
    const tb_history *const history = editor->edit.history;
    const char *hint = "Left: choose and move. Right: turn. Middle: pan. Wheel: zoom.";
    char text[EDITOR_TEXT] = {0};

    if (world->playing)
    {
        hint = "W A S D: move. F5: stop.";
        (void)tb_fmt_buffer(text, sizeof(text), "Collected %u of %u", (unsigned)world->collected,
                            (unsigned)level_count_of(world, LEVEL_PICKUP));
    }
    else
    {
        if (tb_var_get_int(editor->tool) == EDITOR_SCULPT)
        {
            hint = "Left: sculpt with the brush. Right: turn. Wheel: zoom.";
        }
        (void)tb_fmt_buffer(text, sizeof(text), "%u actors, %u selected",
                            (unsigned)world->actor_count, (unsigned)editor->selected_count);
    }
    editor_show(&editor->hint, hint);
    editor_show(&editor->counts, text);
    (void)tb_fmt_buffer(text, sizeof(text), "%s%s",
                        editor->path[0] != '\0' ? editor_file_name(editor->path) : "Untitled level",
                        level_editor_modified(editor) ? " \xe2\x80\xa2 Modified" : "");
    editor_show(&editor->title, text);
    editor_step_item(editor, &editor->undo_label, editor->widgets.undo_item, "Undo",
                     tb_history_undo_count(history) > 0 ? tb_history_undo_name(history) : NULL);
    editor_step_item(editor, &editor->redo_label, editor->widgets.redo_item, "Redo",
                     tb_history_redo_count(history) > 0 ? tb_history_redo_name(history) : NULL);
}

/* The editor's work of an update, called by its timer before the GUI lays
 * its widgets out: the level moves on, and each panel shows it. */
static void editor_tick(tb_gui *gui, double seconds, void *user)
{
    level_editor *const editor = (level_editor *)user;
    const float elapsed = (float)seconds;
    const float step = elapsed < EDITOR_LONGEST_STEP ? elapsed : EDITOR_LONGEST_STEP;

    (void)gui;
    editor->seconds += seconds;
    if (editor->world.playing)
    {
        editor_play(editor, step);
    }
    editor_viewport_tick(editor, step);
    editor_timeline_tick(editor, elapsed);
    editor_selection_prune(editor);
    editor_hierarchy_tick(editor);
    editor_inspector_tick(editor);
    editor_assets_tick(editor);
    editor_console_tick(editor);
    editor_profiler_tick(editor, elapsed);
    editor_bars_tick(editor);
}

/* ---------------------------------------------------------------------------
 * The editor.
 * ------------------------------------------------------------------------- */

static void editor_make_variables(level_editor *editor)
{
    tb_gui *const gui = editor->gui;

    editor->tool = tb_var_int(gui, EDITOR_SELECT);
    editor->brush = tb_var_int(gui, LEVEL_BRUSH_RAISE);
    editor->radius = tb_var_float(gui, 3.5);
    editor->strength = tb_var_float(gui, 3.0);
    editor->show_grid = tb_var_bool(gui, true);
    editor->look = tb_var_string(gui, TB_GUI_DEFAULT_LOOK);
    editor->appearance = tb_var_string(gui, "dark");
    editor->collected = tb_var_float(gui, 0.0);
    editor->sample = tb_var_float(gui, 40.0);
    editor->search = tb_var_string(gui, "");
    editor->asset_search = tb_var_string(gui, "");
    editor->asset_type = tb_var_string(gui, "All");
    editor->console_search = tb_var_string(gui, "");
    editor->console_command = tb_var_string(gui, "");
    editor->loop = tb_var_bool(gui, true);
    for (size_t severity = 0; severity < LEVEL_LOG_COMMAND; severity++)
    {
        editor->console_show[severity] = tb_var_bool(gui, true);
    }
}

level_editor *level_editor_create(const level_editor_desc *desc)
{
    TB_ASSERT(desc != NULL && desc->gui != NULL);
    level_editor *const editor = (level_editor *)tb_calloc(1, sizeof(*editor));
    const tb_widget root = tb_gui_root(desc->gui);

    editor->desc = *desc;
    editor->gui = desc->gui;
    if (desc->level_path != NULL)
    {
        (void)tb_fmt_buffer(editor->path, sizeof(editor->path), "%s", desc->level_path);
    }
    level_world_init(&editor->world);
    level_edit_init(&editor->edit, &editor->world);
    level_console_init(&editor->console);
    level_assets_init(&editor->assets, desc->generated_assets > 0 ? desc->generated_assets : 1000u);
    level_timeline_init(&editor->timeline);
    editor->folder = LEVEL_FOLDER_ANY;
    editor->asset_previewed = SIZE_MAX;
    editor->camera = tb_camera_perspective(EDITOR_FIELD_OF_VIEW);
    editor_make_variables(editor);
    editor_build_menus(editor, root);
    editor_build_toolbar(editor, root);
    editor_build_dock(editor, root);
    editor_build_status(editor, root);
    editor_frame_level(editor);
    level_editor_say(editor, LEVEL_LOG_INFO, "Ready.");
    level_console_log(&editor->console, LEVEL_LOG_DEBUG, 0.0,
                      "Type help in the command line below for the commands.");
    editor->timer = tb_gui_every(editor->gui, 0.0, editor_tick, editor);
    return editor;
}

void level_editor_destroy(level_editor *editor)
{
    if (editor == NULL)
    {
        return;
    }
    (void)tb_gui_timer_cancel(editor->timer);
    /* The widgets go before what they show: the inspector's history, the
     * grid's thumbnails, the table's log. */
    const tb_widget root = tb_gui_root(editor->gui);
    while (tb_widget_alive(tb_widget_first_child(root)))
    {
        tb_widget_destroy(tb_widget_first_child(root));
    }
    editor_timeline_free(editor);
    editor_assets_free(editor);
    editor_inspector_free(editor);
    editor_hierarchy_free(editor);
    tb_free(editor->selected);
    level_assets_free(&editor->assets);
    level_console_free(&editor->console);
    level_edit_free(&editor->edit);
    level_world_free(&editor->world);
    tb_free(editor);
}

level_world *level_editor_world(level_editor *editor)
{
    TB_ASSERT(editor != NULL);
    return &editor->world;
}

level_edit *level_editor_edit(level_editor *editor)
{
    TB_ASSERT(editor != NULL);
    return &editor->edit;
}

level_console *level_editor_console(level_editor *editor)
{
    TB_ASSERT(editor != NULL);
    return &editor->console;
}

level_assets *level_editor_assets(level_editor *editor)
{
    TB_ASSERT(editor != NULL);
    return &editor->assets;
}

level_timeline *level_editor_timeline(level_editor *editor)
{
    TB_ASSERT(editor != NULL);
    return &editor->timeline;
}

const level_editor_widgets *level_editor_widgets_of(const level_editor *editor)
{
    TB_ASSERT(editor != NULL);
    return &editor->widgets;
}

tb_var level_editor_look(const level_editor *editor)
{
    TB_ASSERT(editor != NULL);
    return editor->look;
}

tb_var level_editor_appearance(const level_editor *editor)
{
    TB_ASSERT(editor != NULL);
    return editor->appearance;
}

uint32_t level_editor_key(const level_editor *editor)
{
    TB_ASSERT(editor != NULL);
    return editor->key;
}

level_editor_scene level_editor_scene_of(level_editor *editor, float vertical_fov)
{
    level_editor_scene scene = TB_ZERO;

    TB_ASSERT(editor != NULL);
    if (vertical_fov > 0.0f)
    {
        editor->camera.vertical_fov = vertical_fov;
    }
    editor_place_camera(editor);
    scene.camera = editor->camera;
    scene.show_grid = tb_var_get_bool(editor->show_grid);
    scene.cursor_on = editor->cursor_on && !editor->world.playing;
    scene.cursor = editor->cursor;
    scene.seconds = editor->seconds;
    if (!scene.cursor_on)
    {
        return scene;
    }
    if (editor->dropping)
    {
        scene.ring_radius = 0.8f;
        scene.ring_accent = true;
    }
    else if (tb_var_get_int(editor->tool) == EDITOR_SCULPT)
    {
        scene.ring_radius = (float)tb_var_get_float(editor->radius);
    }
    return scene;
}
