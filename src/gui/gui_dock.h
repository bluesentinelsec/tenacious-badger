/* What the dock's sources share: its panels, its groups of tabs, the tree
 * of splits that holds the docked groups, and the functions that change
 * them (gui_dock.c), for the workspace files that arrange them
 * (gui_dock_file.c). */
#ifndef TB_GUI_DOCK_H
#define TB_GUI_DOCK_H

#include "gui_internal.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* No panel, group, or node. */
#define TB_DOCK_NONE UINT32_MAX

/* A share kept away from nothing and from everything. */
#define TB_DOCK_LEAST_SHARE 0.05f
#define TB_DOCK_MOST_SHARE 0.95f

/* A panel: a child widget of the dock's, with the id a workspace names it
 * by. Its slot is its for as long as the dock has it. */
typedef struct tb_dock_panel
{
    bool used;
    tb_widget widget;
    char *id;    /* owned */
    char *title; /* owned */
    bool closable;
    bool see_through; /* its group draws no ground behind it */
    uint32_t group;   /* the group it is a tab of; TB_DOCK_NONE while it is closed */
    /* Where it was when it was closed, to be shown there again: the group,
     * if it is still that group, or a floating rectangle. */
    uint32_t last_group;
    uint32_t last_serial;
    size_t last_tab;
    bool last_floating;
    tb_canvas_rect last_rect;
} tb_dock_panel;

/* A group: panels as tabs, one of them shown; docked as a leaf of the
 * tree, or floating. */
typedef struct tb_dock_group
{
    bool used;
    uint32_t serial; /* its own, never another group's, though its slot is used again */
    uint32_t node;   /* its leaf; TB_DOCK_NONE while it floats */
    bool floating;
    tb_canvas_rect float_rect; /* from the dock's top left, in units, as asked for */
    uint32_t *tabs;            /* panels, in the order of the tabs */
    size_t count;
    size_t capacity;
    size_t selected;     /* the tab shown */
    tb_widget frame;     /* the widget that draws its tabs and takes the mouse on them */
    tb_canvas_rect rect; /* as last arranged, in units of the GUI */
    size_t hot;          /* the tab under the mouse; SIZE_MAX for none */
    bool hot_close;      /* the mouse is over that tab's close mark */
} tb_dock_group;

/* A node of the tree: a split of two nodes, or a leaf that is a group. */
typedef struct tb_dock_node
{
    bool used;
    bool leaf;
    uint32_t parent; /* TB_DOCK_NONE for the root */
    uint32_t group;  /* a leaf's */
    bool down;       /* a split's nodes are one above the other, not side by side */
    float ratio;     /* the share of a split's room its first node has */
    uint32_t first;
    uint32_t second;
    tb_canvas_rect rect; /* as last arranged */
} tb_dock_node;

/* Where what is dragged would land. */
typedef enum tb_dock_target_kind
{
    TB_DOCK_TARGET_NONE,  /* nowhere: it stays as it is */
    TB_DOCK_TARGET_TAB,   /* among a group's tabs, before tab `tab` */
    TB_DOCK_TARGET_SPLIT, /* beside a group, on `side` */
    TB_DOCK_TARGET_EDGE,  /* along the dock's `side` */
    TB_DOCK_TARGET_FLOAT  /* floating, where it is dropped */
} tb_dock_target_kind;

typedef struct tb_dock_target
{
    tb_dock_target_kind kind;
    uint32_t group;
    tb_dock_side side;
    size_t tab;
    tb_canvas_rect preview; /* where it would be, in units of the GUI */
} tb_dock_target;

typedef struct tb_gui_dock
{
    const tb_blocks *blocks; /* borrowed: the memory of the GUI the dock is of */
    tb_dock_panel *panels;
    size_t panel_count; /* slots, used or not */
    size_t panel_capacity;
    tb_dock_group *groups;
    size_t group_count;
    size_t group_capacity;
    tb_dock_node *nodes;
    size_t node_count;
    size_t node_capacity;
    uint32_t root;    /* TB_DOCK_NONE when no group is docked */
    uint32_t *floats; /* the floating groups, the one in front last */
    size_t float_count;
    size_t float_capacity;
    uint32_t next_serial;
    tb_widget overlay; /* draws where a drag would land, over every panel */
    float width;
    float height;
    tb_gui_command command;
    uint64_t revision;    /* grows with every change of the arrangement */
    tb_canvas_rect inner; /* as last arranged */

    /* A sash dragged, and the one under the mouse. */
    uint32_t sash;
    float sash_grab;
    uint32_t hot_sash;
    /* A press on a group's tabs: which, where, and whether on a close mark. */
    uint32_t press_group;
    size_t press_tab; /* SIZE_MAX for the strip beside the tabs */
    bool press_close;
    tb_vec2 press_at;
    /* A floating group resized by its edges. */
    uint32_t resize_group;
    uint32_t resize_edges; /* TB_STICKY bits: the edges that follow the mouse */
    tb_canvas_rect resize_start;
    /* A drag of a panel, or of a whole group. */
    bool dragging;
    uint32_t drag_group;       /* the group it began on */
    uint32_t drag_panel;       /* the panel dragged; TB_DOCK_NONE for the whole group */
    bool drag_moves;           /* a floating group that follows the mouse */
    tb_canvas_rect drag_start; /* its rectangle when the drag began */
    uint32_t drag_over;        /* the group under the mouse, whose marks are shown */
    tb_dock_target target;

    /* The workspace kept in a file (gui_dock_file.c). */
    char *keep_path;
    uint64_t kept_revision;
    char *default_text; /* the arrangement tb_dock_reset() goes back to */
    size_t default_length;
} tb_gui_dock;

/* gui_dock.c. A dock's data; NULL for a stale handle or another kind. The
 * data is a block of the dock's own for as long as it lives: making and
 * destroying widgets does not move it, so the functions below are given it
 * with its widget and never fetch it again. */
tb_gui_dock *tb_gui_dock_of(tb_widget widget);
/* Forget the panels whose widgets were destroyed. */
void tb_gui_dock_prune(tb_widget widget, tb_gui_dock *dock);
/* The slot of the panel of an id; TB_DOCK_NONE for none. */
uint32_t tb_gui_dock_find(const tb_gui_dock *dock, tb_text id);
/* Take every panel out of its group, and release every group and node:
 * the dock holds its panels, and arranges none. */
void tb_gui_dock_clear(tb_widget widget, tb_gui_dock *dock);
/* A group with no tabs yet, neither docked nor floating. */
uint32_t tb_gui_dock_group_new(tb_widget widget, tb_gui_dock *dock);
/* A leaf of a group, and a split of two nodes: nodes without a parent. */
uint32_t tb_gui_dock_leaf_new(tb_gui_dock *dock, uint32_t group);
uint32_t tb_gui_dock_split_new(tb_gui_dock *dock, bool down, float ratio, uint32_t first,
                               uint32_t second);
/* Add a panel that is in no group to a group's tabs, before tab `at`, or
 * at their end. */
void tb_gui_dock_group_add(tb_gui_dock *dock, uint32_t group, uint32_t panel, size_t at);
/* Make a group that is neither docked nor floating float, in front. */
void tb_gui_dock_group_float(tb_gui_dock *dock, uint32_t group, tb_canvas_rect rect);
/* The docked group with the most room, by its splits' shares; TB_DOCK_NONE
 * when none is docked. */
uint32_t tb_gui_dock_largest(const tb_gui_dock *dock);
/* Put a panel among the tabs of the docked group with the most room, or in
 * a first group when none is docked, and choose it. */
void tb_gui_dock_tab_anywhere(tb_widget widget, tb_gui_dock *dock, uint32_t panel);
/* The arrangement changed: show what is to be shown, order the widgets, and
 * lay the dock out again. */
void tb_gui_dock_changed(tb_widget widget, tb_gui_dock *dock);

/* gui_dock_file.c. The user changed the arrangement: the workspace kept in
 * a file is written. Release what keeping a workspace holds, writing it a
 * last time when it changed. */
void tb_gui_dock_keep_write(tb_widget widget, tb_gui_dock *dock);
void tb_gui_dock_keep_free(tb_widget widget, tb_gui_dock *dock);

#endif
