/* A node graph editor's window, built on any GUI. The library has no node
 * editor: this is an application making one from a canvas widget, a paint
 * view, bindings, a context menu and an inspector. The studio's demo shows
 * it in a window; its tests build it in a GUI without one. */
#ifndef DEMO_GRAPH_EDITOR_UI_H
#define DEMO_GRAPH_EDITOR_UI_H

#include "graph_model.h"

#include "badger/gui.h"

/* What the mouse, held, is doing. */
typedef enum graph_drag
{
    GRAPH_DRAG_NONE,
    GRAPH_DRAG_MOVE, /* the selected nodes follow it */
    GRAPH_DRAG_PAN,  /* the view follows it */
    GRAPH_DRAG_LINK, /* a link from an output follows it, to an input */
    GRAPH_DRAG_BAND  /* a rectangle from where it went down selects */
} graph_drag;

typedef struct graph_editor graph_editor;

/* What a command that adds a node is given: the editor, and which kind. */
typedef struct graph_adder
{
    graph_editor *editor;
    graph_kind kind;
    bool at_menu; /* where the menu was asked for; the view's middle otherwise */
} graph_adder;

/* An editor is built where it stays: its widgets' commands point at it. */
struct graph_editor
{
    graph_model graph;
    tb_gui *gui;
    tb_widget canvas;
    tb_widget menu;      /* the context menu */
    tb_widget inspector; /* the one node selected, as fields */
    tb_widget status;    /* how many nodes, links and groups, and the zoom */
    tb_widget message;   /* what the last thing done said */
    tb_paint_view view;  /* the graph's place and zoom in the canvas */
    graph_drag drag;
    tb_vec2 drag_at;    /* the mouse, in the graph; in the GUI for a pan */
    tb_vec2 band_from;  /* where a band began, in the graph_model */
    bool band_adds;     /* a band selects beside what is selected */
    uint32_t link_from; /* the node whose output a dragged link leaves */
    tb_vec2 menu_at;    /* where the context menu was asked for, in the graph_model */
    uint32_t shown;     /* the node the inspector shows; 0 for none */
    /* What the last frame painted, of everything there is: a graph is
     * drawn only where it is seen. */
    size_t painted_nodes;
    size_t painted_links;
    /* For the tool bar's buttons, then the menu's items. */
    graph_adder adders[2][GRAPH_KIND_COUNT];
};

/* Build the window in a GUI's root over a graph of `count` generated
 * nodes. Closed with graph_editor_close(). */
void graph_editor_open(graph_editor *editor, tb_gui *gui, size_t count);
void graph_editor_close(graph_editor *editor);

/* What its tool bar, its menu and its keys do. */
uint32_t graph_editor_add(graph_editor *editor, graph_kind kind, tb_vec2 at);
size_t graph_editor_delete(graph_editor *editor);
size_t graph_editor_copy(graph_editor *editor);
size_t graph_editor_paste(graph_editor *editor, const tb_vec2 *at);
uint32_t graph_editor_group(graph_editor *editor);
size_t graph_editor_ungroup(graph_editor *editor);
/* Zoom and pan so that every node is in the canvas. */
void graph_editor_frame_all(graph_editor *editor);

/* A point of the graph, in units of the GUI: where a test puts the mouse. */
tb_vec2 graph_editor_place(const graph_editor *editor, tb_vec2 point);

#endif
