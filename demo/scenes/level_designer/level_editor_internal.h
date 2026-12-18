/* What the editor's panels share: its state, and what each panel gives the
 * others. A panel is a file: it builds its widgets, and syncs them to the
 * level each update. */
#ifndef LEVEL_EDITOR_INTERNAL_H
#define LEVEL_EDITOR_INTERNAL_H

#include "level_editor.h"

#include "badger/fmt.h"
#include "badger/memory.h"
#include "badger/str.h"

#define EDITOR_COUNT_OF(array) (sizeof(array) / sizeof((array)[0]))

/* Units between widgets, and between a panel's edge and its widgets. */
#define EDITOR_GAP 8.0f
#define EDITOR_PAD 12.0f
/* A handle's length, as a share of the camera's distance from what it
 * looks at: as long on the display wherever the camera is. */
#define EDITOR_HANDLE_LENGTH 0.2f
/* Samples the profiler graphs. */
#define EDITOR_SAMPLES 240u
/* Bytes of a text the editor shows. */
#define EDITOR_TEXT 192u
#define EDITOR_PATH 512u

typedef enum editor_tool
{
    EDITOR_SELECT,
    EDITOR_SCULPT
} editor_tool;

/* A handle over the selected actor: an axis it is dragged along. */
typedef enum editor_handle
{
    EDITOR_HANDLE_NONE,
    EDITOR_HANDLE_X,
    EDITOR_HANDLE_Y, /* up: its lift */
    EDITOR_HANDLE_Z,
    EDITOR_HANDLE_COUNT
} editor_handle;

/* The keys that move the player while the level is played. */
typedef enum editor_key
{
    EDITOR_KEY_FORWARD,
    EDITOR_KEY_BACK,
    EDITOR_KEY_LEFT,
    EDITOR_KEY_RIGHT,
    EDITOR_KEY_COUNT
} editor_key;

/* What an inspector shows an actor through: the editor and the actor's
 * id, which a history may hold long after the actor moved in memory. */
typedef struct editor_subject
{
    level_editor *editor;
    uint32_t id;
} editor_subject;

/* What a Window menu's item is given: the editor, and which panel. */
typedef struct editor_panel_item
{
    level_editor *editor;
    level_panel panel;
} editor_panel_item;

/* A text a widget shows, and what it shows now: set again only when it is
 * another, so that an update at rest changes nothing. */
typedef struct editor_shown
{
    tb_widget widget;
    char text[EDITOR_TEXT];
} editor_shown;

struct level_editor
{
    level_editor_desc desc;
    tb_gui *gui;
    level_world world;
    level_edit edit;
    level_console console;
    level_assets assets;
    level_timeline timeline;
    level_editor_widgets widgets;
    editor_panel_item panel_items[LEVEL_PANEL_COUNT];
    tb_gui_timer timer;
    double seconds;
    char text[EDITOR_TEXT];
    char path[EDITOR_PATH];

    /* The selection: ids, the primary last. */
    uint32_t *selected;
    size_t selected_count;
    size_t selected_capacity;
    uint64_t selection_version; /* grows when it changes */

    /* The camera: it turns about what it looks at. */
    tb_camera camera;
    tb_vec3 target;
    float yaw;
    float pitch;
    float distance;
    tb_vec3 edit_target; /* where it was before the level was played */
    float edit_distance;

    /* The mouse in the scene. */
    bool orbiting;
    bool panning;
    bool moving; /* the primary actor follows the mouse on the ground */
    bool sculpting;
    editor_handle dragged; /* the handle the mouse holds */
    editor_handle hot;     /* the handle under the mouse */
    float grabbed;         /* how far along its axis the handle was taken */
    level_actor before;    /* the actor as the press found it */
    tb_vec2 mouse;
    tb_vec3 cursor;
    bool cursor_on;
    bool dropping; /* a thing dragged is over the scene */
    bool held[EDITOR_KEY_COUNT];

    /* The tool bar and the status bar. */
    tb_var tool;
    tb_var brush;
    tb_var radius;
    tb_var strength;
    tb_var show_grid;
    tb_var look;
    tb_var appearance;
    tb_var collected;
    tb_var sample;
    editor_shown status;
    editor_shown hint;
    editor_shown counts;
    editor_shown title;
    editor_shown undo_label;
    editor_shown redo_label;

    /* The hierarchy: each actor's item in the tree, by its id, and each
     * item's actor, by the item. */
    tb_tree_item *item_of;
    size_t item_capacity;
    uint32_t *actor_of;
    size_t actor_capacity;
    uint32_t *listed; /* the ids that have items */
    size_t listed_count;
    size_t listed_capacity;
    uint8_t *listed_hidden; /* by id: whether its item is drawn dim */
    uint64_t listed_version;
    uint64_t tree_selection; /* the selection's version the tree shows */
    bool tree_choosing;      /* the tree's selection is being set by the editor */
    tb_var search;
    bool searched; /* the tree shows the actors a search found */

    /* The inspector. */
    uint32_t inspected;
    editor_subject **subjects;
    size_t subject_count;
    size_t subject_capacity;

    /* The assets. */
    tb_image **thumbnails; /* by asset; NULL until drawn, or without a renderer */
    uint8_t *pixels;
    size_t folder;
    tb_var asset_search;
    tb_var asset_type;
    uint64_t assets_shown; /* the catalog's revision the grid shows */
    size_t asset_previewed;
    size_t asset_dragged; /* what a drag carries: an asset's index */
    level_kind kind_dragged;
    editor_shown asset_name;
    editor_shown asset_detail;
    tb_widget asset_image;
    tb_tree_item folder_items[LEVEL_FOLDER_COUNT + 1];

    /* The console. */
    tb_var console_show[LEVEL_LOG_COMMAND];
    tb_var console_search;
    tb_var console_command;
    uint64_t console_shown;              /* the log's revision the table shows */
    char completing[LEVEL_CONSOLE_LINE]; /* what was typed before Tab */
    bool completed;

    /* The timeline. */
    level_track *tracks;
    size_t track_count;
    size_t track_capacity;
    uint64_t tracks_keys;      /* the keys' version the tracks were made at */
    uint64_t tracks_selection; /* and the selection's */
    uint32_t key;              /* the key chosen */
    bool key_dragging;
    level_key key_before;
    bool scrubbing;
    bool timeline_panning;
    bool animating; /* the animation is playing */
    tb_var loop;
    editor_shown time_label;
    tb_vec2 timeline_mouse;

    /* The profiler: the last frames, the oldest first from `sample_at`. */
    float frame_ms[EDITOR_SAMPLES];
    float update_ms[EDITOR_SAMPLES];
    float paint_ms[EDITOR_SAMPLES];
    size_t sample_at;
    size_t sample_count;
    editor_shown profiler_label;
};

/* --- level_editor.c --- */

/* Show a text in a widget, when it is another than it shows. */
void editor_show(editor_shown *shown, const char *text);
tb_widget editor_label(tb_widget parent, const char *text, const char *style, int32_t row,
                       int32_t column);
/* Place a widget in a form's second column, filling it. */
void editor_field(tb_widget widget, int32_t row);
/* The selection. */
bool editor_is_selected(const level_editor *editor, uint32_t id);
void editor_select_only(level_editor *editor, uint32_t id);
void editor_select_toggle(level_editor *editor, uint32_t id);
void editor_select_many(level_editor *editor, const uint32_t *ids, size_t count);
/* The selected actors that are in no other selected actor: what a command
 * on the selection acts on. Returns how many; `ids` holds as many as the
 * selection. */
size_t editor_selected_tops(const level_editor *editor, uint32_t *ids);
/* Add an actor of a kind at a point, as a step, and choose it. */
void editor_add(level_editor *editor, level_kind kind, float x, float z);
void editor_stop(level_editor *editor);
/* Put the selection in a new group, as one step. */
void editor_group(level_editor *editor);
tb_vec4 editor_color(const level_editor *editor, tb_ui_color color);
/* Look at the whole level, or at the selection. */
void editor_frame_level(level_editor *editor);
void editor_frame_selection(level_editor *editor);

/* --- editor_viewport.c --- */
tb_widget editor_build_viewport(level_editor *editor, tb_widget parent);
void editor_place_camera(level_editor *editor);
void editor_viewport_tick(level_editor *editor, float seconds);

/* --- editor_hierarchy.c --- */
tb_widget editor_build_hierarchy(level_editor *editor, tb_widget parent);
void editor_hierarchy_tick(level_editor *editor);
void editor_hierarchy_free(level_editor *editor);

/* --- editor_inspector.c --- */
tb_widget editor_build_inspector(level_editor *editor, tb_widget parent);
void editor_inspector_tick(level_editor *editor);
void editor_inspector_free(level_editor *editor);

/* --- editor_assets.c --- */
tb_widget editor_build_assets(level_editor *editor, tb_widget parent);
void editor_assets_tick(level_editor *editor);
void editor_assets_free(level_editor *editor);
/* Give the selection a material's color, as a step. */
void editor_paint_selection(level_editor *editor, size_t asset);

/* --- editor_console.c --- */
tb_widget editor_build_console(level_editor *editor, tb_widget parent);
void editor_console_tick(level_editor *editor);

/* --- editor_timeline.c --- */
tb_widget editor_build_timeline(level_editor *editor, tb_widget parent);
tb_widget editor_build_profiler(level_editor *editor, tb_widget parent);
void editor_timeline_tick(level_editor *editor, float seconds);
void editor_profiler_tick(level_editor *editor, float seconds);
void editor_timeline_free(level_editor *editor);
/* Delete the key chosen; false when none is. */
bool editor_delete_key(level_editor *editor);

/* --- level_gallery.c --- */
tb_widget level_gallery_build(tb_gui *gui, tb_widget parent, const tb_image *picture,
                              tb_var sample);

#endif
