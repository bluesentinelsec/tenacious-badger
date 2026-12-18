/* The level editor's interface: every panel of it, built in a GUI it is
 * given. It needs no window and no renderer: a scene gives it both, and a
 * test gives it neither and drives it with events.
 *
 * The editor updates itself from the GUI's update, by a timer: the program
 * that owns it feeds the GUI its events, updates it, and draws the world
 * through the editor's camera. */
#ifndef LEVEL_EDITOR_H
#define LEVEL_EDITOR_H

#include "level_assets.h"
#include "level_console.h"
#include "level_edit.h"
#include "level_timeline.h"
#include "level_world.h"

#include "badger/gui.h"
#include "badger/renderer.h"

typedef struct level_editor level_editor;

/* How an editor is made. */
typedef struct level_editor_desc
{
    tb_gui *gui; /* required; the editor fills its root */
    /* Optional: thumbnails are images where there is one. */
    tb_renderer *renderer;
    /* Optional: a picture for the gallery of widgets. */
    const tb_image *picture;
    /* Where File > Save and File > Open keep the level; NULL for nowhere,
     * and both say so. */
    const char *level_path;
    /* The seam for a file dialog: asked which file to open or to save to,
     * with `path` holding the one used last. False cancels. NULL keeps to
     * `level_path`. */
    bool (*choose_path)(void *user, bool saving, char *path, size_t capacity);
    /* File > Close: NULL leaves the item out. */
    void (*on_close)(void *user);
    void *user; /* given to both */
    /* Materials generated beside the named ones; 0 is a thousand. */
    size_t generated_assets;
    /* Thumbnails drawn an update at most; 0 is 2. */
    size_t thumbnails_per_update;
} level_editor_desc;

/* The dock's panels. */
typedef enum level_panel
{
    LEVEL_PANEL_SCENE,
    LEVEL_PANEL_HIERARCHY,
    LEVEL_PANEL_PLACE,
    LEVEL_PANEL_INSPECTOR,
    LEVEL_PANEL_TERRAIN,
    LEVEL_PANEL_WIDGETS,
    LEVEL_PANEL_ASSETS,
    LEVEL_PANEL_CONSOLE,
    LEVEL_PANEL_TIMELINE,
    LEVEL_PANEL_PROFILER,
    LEVEL_PANEL_COUNT
} level_panel;

/* The widgets a program or a test reaches for. */
typedef struct level_editor_widgets
{
    tb_widget menubar;
    tb_widget file_menu;
    tb_widget edit_menu;
    size_t undo_item; /* of the edit menu */
    size_t redo_item;
    tb_widget dock;
    tb_widget surface;
    tb_widget gizmo;
    tb_widget play;
    tb_widget status;
    tb_widget title; /* the level's name, with a mark when it is modified */
    tb_widget hierarchy;
    tb_widget hierarchy_search;
    tb_widget hierarchy_menu;
    tb_widget inspector;
    tb_widget inspector_title;
    tb_widget asset_folders;
    tb_widget asset_grid;
    tb_widget asset_search;
    tb_widget asset_menu;
    tb_widget asset_preview;
    tb_widget console_table;
    tb_widget console_entry;
    tb_widget console_search;
    tb_widget console_filters[LEVEL_LOG_COMMAND]; /* a check for each severity */
    tb_widget timeline;
    tb_widget timeline_play;
    tb_widget timeline_time;
    tb_widget profiler;
} level_editor_widgets;

/* What a renderer draws of the editor's state besides the world. */
typedef struct level_editor_scene
{
    tb_camera camera;
    bool show_grid;
    bool cursor_on;    /* the mouse is over the ground */
    tb_vec3 cursor;    /* where */
    float ring_radius; /* a ring to draw there, of this radius; 0 for none */
    bool ring_accent;  /* in the accent: where a thing dragged would land */
    double seconds;    /* since the editor was made, for what turns */
} level_editor_scene;

/* A panel's id in the dock, and its title. */
const char *level_panel_id(level_panel panel);
const char *level_panel_title(level_panel panel);

/* Make the editor, with the sample level. */
level_editor *level_editor_create(const level_editor_desc *desc);
void level_editor_destroy(level_editor *editor);

level_world *level_editor_world(level_editor *editor);
level_edit *level_editor_edit(level_editor *editor);
level_console *level_editor_console(level_editor *editor);
level_assets *level_editor_assets(level_editor *editor);
level_timeline *level_editor_timeline(level_editor *editor);
const level_editor_widgets *level_editor_widgets_of(const level_editor *editor);
/* The variables of the look and the appearance the tool bar shows, for a
 * program to bind to its settings. */
tb_var level_editor_look(const level_editor *editor);
tb_var level_editor_appearance(const level_editor *editor);
/* What to draw this frame; call it after the GUI's update. `vertical_fov`
 * is the camera's, 0 for the editor's own. */
level_editor_scene level_editor_scene_of(level_editor *editor, float vertical_fov);

/* The selection: the actors chosen, the primary one last. */
size_t level_editor_selection(const level_editor *editor, uint32_t *ids, size_t capacity);
uint32_t level_editor_primary(const level_editor *editor);
/* Choose one actor, or none with 0. */
void level_editor_select(level_editor *editor, uint32_t id);
/* The key chosen in the timeline; 0 for none. */
uint32_t level_editor_key(const level_editor *editor);

/* A key of the keyboard, before the GUI has it: true when it was the
 * editor's, as the keys that move the player are while the level is
 * played. */
bool level_editor_feed_key(level_editor *editor, tb_key key, bool down, bool repeat);

/* Commands, as the menus and the console run them. */
bool level_editor_new(level_editor *editor);
bool level_editor_save(level_editor *editor);
bool level_editor_open(level_editor *editor);
void level_editor_undo(level_editor *editor);
void level_editor_redo(level_editor *editor);
void level_editor_delete(level_editor *editor);
void level_editor_duplicate(level_editor *editor);
void level_editor_toggle_play(level_editor *editor);
/* Whether the level differs from the one saved. */
bool level_editor_modified(const level_editor *editor);
/* Run a command as the console's command line does. */
bool level_editor_run(level_editor *editor, const char *command);
/* Say something in the status bar and the console. */
void level_editor_say(level_editor *editor, level_severity severity, const char *text);

#endif
