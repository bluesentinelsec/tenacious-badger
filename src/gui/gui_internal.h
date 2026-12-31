/* The retained GUI's own types, shared by its sources: the GUI, the slots
 * of its widgets, their grids, and the functions its parts call in one
 * another. */
#ifndef TB_GUI_INTERNAL_H
#define TB_GUI_INTERNAL_H

#include "badger/arena.h"
#include "badger/gui.h"

#include "../ui/ui_clipboard.h"
#include "../ui/ui_paint.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* No slot: a parent, child, or sibling that is not there. */
#define TB_GUI_NO_NODE UINT32_MAX

/* The two axes of a grid. */
#define TB_GUI_COLUMNS 0
#define TB_GUI_ROWS 1

/* A cursor of a widget that chose none: its parent's. */
#define TB_GUI_CURSOR_INHERIT ((int32_t)TB_CURSOR_COUNT)

/* A function bound to an event. A binding removed while its widget's
 * events are being given has its callback cleared, and is dropped after. */
typedef struct tb_gui_binding
{
    tb_gui_event_kind kind;
    tb_gui_callback *callback;
    void *user;
} tb_gui_binding;

/* A row or column as configured. */
typedef struct tb_gui_track_config
{
    float weight;
    float minsize;
    float pad;
    char *uniform; /* owned; NULL for none */
} tb_gui_track_config;

/* A grid's columns or rows: as configured, and as last laid out. */
typedef struct tb_gui_axis
{
    tb_gui_track_config *configs;
    size_t config_count;
    float *sizes;    /* each track's size, measured, then laid out */
    bool *occupied;  /* a widget is wholly in it */
    float *edges;    /* count + 1 edges, on whole pixels, in units of the GUI */
    size_t count;    /* tracks laid out */
    size_t capacity; /* of sizes and occupied; edges hold one more */
} tb_gui_axis;

/* A value of a style for a set of states: a theme's, or a widget's own
 * override (gui_style.c). */
typedef struct tb_gui_style_entry
{
    char *name; /* owned */
    uint32_t states;
    tb_style_value value;
} tb_gui_style_entry;

/* A widget's styles resolved, one for each set of states asked for, kept
 * while the GUI's style epoch is the one they were resolved in. */
typedef struct tb_gui_style_cache tb_gui_style_cache;

/* A slot of a widget. A slot in use holds a widget alive, or one destroyed
 * whose memory waits for the events being given to end. */
typedef struct tb_gui_node
{
    uint32_t generation;
    bool in_use;
    bool alive;
    const tb_widget_class *kind;
    void *data;
    uint32_t parent;
    uint32_t first_child;
    uint32_t last_child;
    uint32_t next;
    uint32_t previous;
    /* The common properties. */
    tb_gui_string name;
    tb_gui_string style;
    tb_gui_string accessible_name; /* what it is called, for those who cannot see it */
    tb_gui_role role;              /* its own; TB_GUI_ROLE_NONE for its kind's */
    bool visible;
    bool enabled;
    int32_t cursor; /* a tb_cursor, or TB_GUI_CURSOR_INHERIT */
    tb_gui_mouse_filter mouse_filter;
    bool gridded;
    tb_grid_options grid;
    int32_t grid_anchor; /* a tb_gui_anchor */
    tb_gui_axis axes[2];
    /* As last laid out. */
    tb_vec2 natural;
    tb_canvas_rect rect;
    bool shown; /* placed by the last layout: visible, gridded, and in a shown parent */
    /* Layout that is kept (tb_gui_mark_widget_layout()). A widget is laid
     * out again when it, or a widget in it, changed since it was; when
     * every widget must be (the GUI's `layout_epoch` moved on); or when its
     * parent gives it another rectangle. */
    bool layout_dirty;       /* it, or a widget in it, changed since it was arranged */
    uint64_t measured_epoch; /* the GUI's epoch when `natural` was worked out */
    uint64_t arranged_epoch; /* and when it was last arranged */
    bool axes_natural;       /* its tracks hold their natural sizes, not their arranged ones */
    tb_vec2 grid_request;    /* the size its grid wants */
    tb_canvas_rect clip;     /* where its children are seen: its rect, or its viewport's clip */
    tb_vec2 content;         /* the size its children's grid is laid out in */
    tb_vec2 scroll;          /* how far its children are scrolled, kept within its content */
    bool popup;              /* shown as a popup, out of its parent's grid */
    /* What it is drawn with besides its place, which layout does not see. */
    float opacity; /* 1 as it is */
    tb_vec2 shift; /* units it is drawn from where its grid places it */
    float scale;   /* about its middle; 1 as it is */
    /* A place its parent's kind gives it, in place of its cell's: a dock's
     * panels, which its splits and floating panels place (gui_dock.c). The
     * parent sets it as it is arranged, before its children are placed.
     * Applications lay widgets out by the grid alone. */
    bool placed;
    tb_canvas_rect place;
    /* Bindings. */
    tb_gui_binding *bindings;
    size_t binding_count;
    size_t binding_capacity;
    bool bindings_cleared; /* some were removed during events */
    /* Styles. */
    tb_theme *style_theme;         /* its own, borrowed; NULL for its ancestors' */
    tb_gui_style_entry *overrides; /* its own values, before every theme's */
    size_t override_count;
    size_t override_capacity;
    tb_gui_style_cache *style_cache; /* NULL until a style is asked for */
    /* The states it was last drawn in, and those before, for a style that
     * eases from one to the other (tb_style::transition). */
    bool style_seen;
    uint32_t style_drawn;
    uint32_t style_from;
    double style_changed; /* the GUI's time when its states changed */
} tb_gui_node;

/* A theme a GUI draws by, and its generation when last looked at: a theme
 * that changed makes every style be resolved again. */
typedef struct tb_gui_theme_use
{
    const tb_theme *theme;
    size_t count; /* the widgets, and the GUI, that use it */
    uint64_t generation;
} tb_gui_theme_use;

/* A popup shown, and how. */
typedef struct tb_gui_popup_entry
{
    tb_widget widget;
    tb_gui_popup_options options;
} tb_gui_popup_entry;

/* The variables (gui_var.c). */
typedef struct tb_gui_values tb_gui_values;

/* Navigation's data: the key map, the actions fed, widgets' neighbours,
 * and the focus to give back (gui_navigation.c). */
typedef struct tb_gui_navigation tb_gui_navigation;

/* A font opened from the catalog for a spec, or NULL when it has none. */
typedef struct tb_gui_font_entry
{
    tb_font_spec spec;
    tb_font *font;
} tb_gui_font_entry;

/* An object a layout file refers to by name: a command, by its value's
 * type. Each type is a namespace of its own. */
typedef struct tb_gui_named
{
    char *name; /* owned */
    tb_gui_value value;
} tb_gui_named;

/* A file whose widget is loaded again when it changes (gui_watch.c). */
typedef struct tb_gui_watch_entry tb_gui_watch_entry;

/* A font resolved for text: the font, its size in units, and its measures. */
/* Text measured before: the size of a run of text in a font, kept by a
 * hash of all that decides it. A place holds one measure; another text
 * that lands there replaces it. Text is measured at layout and again at
 * every paint, so a GUI at rest measures nothing twice. */
#define TB_GUI_MEASURE_PLACES ((size_t)4096)

typedef struct tb_gui_measured
{
    uint64_t key;    /* 0 for an empty place */
    uint32_t length; /* the text's bytes, checked beside the key */
    tb_vec2 size;
} tb_gui_measured;

/* A property of a widget on its way from one value to another
 * (gui_animate.c). */
typedef struct tb_gui_animation tb_gui_animation;
typedef struct tb_gui_timer_slot tb_gui_timer_slot;

typedef struct tb_gui_resolved_font
{
    const tb_font *font; /* NULL when there is none: nothing is measured or drawn */
    float size;
} tb_gui_resolved_font;

struct tb_gui
{
    tb_ui_theme theme;
    const tb_font_catalog *catalog;
    tb_gui_font_entry *fonts;
    size_t font_count;
    size_t font_capacity;
    int32_t layer;

    /* The view: the viewport given, and the GUI's own factor on it. */
    tb_viewport viewport;
    float zoom;
    float text_scale;
    bool reveal_focus_after_scale;
    tb_gui_view view;

    /* Slots. */
    tb_gui_node *nodes;
    size_t node_count;
    size_t node_capacity;
    uint32_t *free_slots;
    size_t free_count;
    size_t free_capacity;
    uint32_t *deferred; /* slots destroyed while events were given */
    size_t deferred_count;
    size_t deferred_capacity;
    size_t alive_count;

    /* Kinds registered. */
    const tb_widget_class **classes;
    size_t class_count;
    size_t class_capacity;

    /* Layout. */
    bool layout_dirty;
    size_t layouts;
    /* Moved on when every widget must be laid out again: a view, a scale,
     * a theme. Starts at 1, so that a widget just made was never laid out. */
    uint64_t layout_epoch;
    bool bindings_cleared; /* a widget's bindings were removed during events */
    /* Widgets whose opacity, shift or scale is not as laid out: with
     * none, drawing and the mouse take no notice of any. */
    size_t transformed_count;
    bool painting;                /* the commands are being built: styles ease (tb_style_shown()) */
    bool alt_alone;               /* Alt went down, and nothing else has since */
    tb_gui_animation *animations; /* slots; those not `active` are free */
    size_t animation_capacity;
    size_t animation_count;    /* active */
    tb_gui_timer_slot *timers; /* slots; those not `active` are free */
    size_t timer_capacity;
    size_t timer_count;          /* active */
    bool timers_running;         /* the update is calling its timers */
    uint64_t laid_out_epoch;     /* the epoch of the last layout */
    uint64_t update_nanoseconds; /* the last update's, for the statistics */
    uint64_t paint_nanoseconds;
    size_t update_allocations;
    uint32_t *resized; /* slots whose size the last layout changed */
    size_t resized_count;
    size_t resized_capacity;

    /* Input. */
    tb_window_event *queue;
    size_t queue_count;
    size_t queue_capacity;
    double time;
    tb_vec2 mouse; /* in units */
    bool mouse_inside;
    bool mouse_on_viewport; /* not over its bars */
    uint32_t modifiers;
    tb_widget hovered;
    tb_widget pressed;
    tb_mouse_button press_button;
    tb_widget focus;
    tb_widget last_press;
    tb_mouse_button last_press_button;
    double last_press_time;
    tb_vec2 last_press_position;
    tb_widget *modals;
    size_t modal_count;
    size_t modal_capacity;
    tb_gui_popup_entry *popups; /* the last in front */
    size_t popup_count;
    size_t popup_capacity;
    double hover_time;       /* when the widget under the mouse was entered */
    tb_widget tooltip;       /* the tooltip shown, or none */
    tb_widget tooltip_owner; /* the widget it is shown for: under the mouse, or with the focus */
    bool tooltip_spent;      /* a press or a key hid it: none until another widget is entered */
    double focus_time;       /* when the focus last moved */
    bool focus_tip_spent;    /* a key hid the focus's tooltip: none until the focus moves */
    uint32_t dispatch_depth;
    bool event_accepted; /* a binding accepted the event being given */
    bool focus_engaged;  /* the widget with the focus has the keys of navigation */
    bool focus_visible;  /* the keyboard or a gamepad moved the focus last */
    bool wants_mouse;
    bool wants_keyboard;
    tb_cursor cursor;

    /* Variables; made when first used. */
    tb_gui_values *values;
    /* The clipboard: the GUI's own text, and the one it was given
     * (gui_var.c, ui/ui_clipboard.h). */
    tb_ui_clipboard_state clipboard;
    /* What is dragged, and the widgets that drag (gui_drag.c); made when
     * first used. */
    struct tb_gui_drag_state *drag;
    /* The looks registered, and the one the default theme is of
     * (gui_look.c); NULL for the tool theme of the palette. */
    const tb_gui_look **looks;
    size_t look_count;
    size_t look_capacity;
    const tb_gui_look *look;
    tb_gui_appearance appearance;

    /* Styles (gui_style.c). */
    tb_theme *style_theme;   /* the caller's, borrowed; NULL for the default alone */
    tb_theme *default_theme; /* the tool theme of the palette, owned */
    uint64_t style_epoch;    /* grows when any style may have changed */
    tb_gui_theme_use *theme_uses;
    size_t theme_use_count;
    size_t theme_use_capacity;
    const tb_theme **theme_chain; /* the themes of the widget being resolved */
    size_t theme_chain_capacity;
    /* Navigation; made with the GUI. */
    tb_gui_navigation *navigation;
    /* Navigation by a player's ui actions (gui_actions.c); NULL for none. */
    struct tb_gui_input_bridge *input_bridge;

    /* Where everything the GUI allocates comes from, its arenas aside:
     * the allocator it was made with (tb_gui_options::allocator). */
    tb_blocks blocks;

    /* What tb_gui_draw() draws. */
    tb_arena *arena;
    tb_ui_paint paint;
    tb_gui_measured *measured; /* TB_GUI_MEASURE_PLACES of them */

    /* Objects named for layout files, and the files watched. */
    tb_gui_named *names;
    size_t name_count;
    size_t name_capacity;
    tb_settings *settings; /* that layout files bind variables to; borrowed */
    tb_gui_watch_entry *watches;
    size_t watch_count;
    size_t watch_capacity;
};

/* What a kind draws with: the widget, its rectangle, and its clip. */
struct tb_gui_paint
{
    tb_gui *gui;
    tb_widget widget;
    tb_canvas_rect rect;
    tb_canvas_rect clip;
    int32_t layer;
    /* A view on its content (tb_gui_paint_set_view()): what is painted is
     * in the content's coordinates while it is. */
    bool viewing;
    tb_vec2 view_origin;
    float view_zoom;
};

/* gui.c: slots, handles, and fonts. */
tb_gui_node *tb_gui_node_of(tb_widget widget);
tb_gui_node *tb_gui_node_at(tb_gui *gui, uint32_t index);
tb_widget tb_gui_handle(tb_gui *gui, uint32_t index);
bool tb_gui_node_shown_enabled(tb_gui *gui, uint32_t index);
/* Whether a widget and each of its ancestors is enabled, shown or not. */
bool tb_gui_node_enabled(tb_gui *gui, uint32_t index);
bool tb_gui_node_inside(tb_gui *gui, uint32_t index, uint32_t ancestor);
/* The size of a run of text at the GUI's scale, measured once and kept. */
tb_vec2 tb_gui_measure_run(tb_gui *gui, const tb_ui_text_run *run, tb_text text);
void tb_gui_mark_layout(tb_gui *gui);
/* Lay out again what a change to one widget can move: the widget, and its
 * ancestors, whose grids its size is part of. Every other widget keeps the
 * place it has. For a change that can move any widget, a scale or a theme,
 * tb_gui_mark_layout() lays out them all. */
void tb_gui_mark_widget_layout(tb_gui *gui, uint32_t index);
/* The names of the roles, in their order (gui_accessible.c). */
extern const char *const tb_gui_role_names[TB_GUI_ROLE_COUNT];

/* Leave a widget unplaced, with every widget in it. */
void tb_gui_hide(tb_gui *gui, uint32_t index);

/* Animation (gui_animate.c). */
/* Move every animation on by an update's seconds. */
void tb_gui_animations_update(tb_gui *gui, double seconds);
void tb_gui_animations_free(tb_gui *gui);
/* Timers (gui_timer.c): call those whose time has come. */
void tb_gui_timers_update(tb_gui *gui, double seconds);
void tb_gui_timers_free(tb_gui *gui);
/* A widget that goes is no longer counted among those drawn otherwise. */
void tb_gui_transform_forget(tb_gui *gui, uint32_t index);
/* Draw the commands from `first` on, a widget's and those of the widgets
 * in it, by its opacity, shift and scale, seen through `clip`: the clip
 * of the widgets it is in, which did not move. */
void tb_gui_transform_commands(tb_gui *gui, uint32_t index, size_t first, tb_canvas_rect clip);
/* A point as a widget's layout has it: its own shift and scale undone. */
tb_vec2 tb_gui_untransform(const tb_gui_node *node, tb_vec2 point);
/* The same, with those of every widget it is in. */
tb_vec2 tb_gui_point_in(tb_gui *gui, uint32_t index, tb_vec2 point);
void tb_gui_flush_deferred(tb_gui *gui);
/* Text a widget, a variable or a model owns: `blocks` is its owner's
 * memory, the same from the first text set to the string's release. */
void tb_gui_string_set(const tb_blocks *blocks, tb_gui_string *string, tb_text text);
void tb_gui_string_free(const tb_blocks *blocks, tb_gui_string *string);
tb_text tb_gui_string_text(const tb_gui_string *string);
/* The memory of the GUI a widget is of, for what a function allocates and
 * releases before it returns; the heap for a widget that is none, whose GUI
 * is not known. */
tb_blocks tb_gui_blocks_of(tb_widget widget);
/* The font of a spec against a base: the spec's face, or the base's when
 * the spec's weight is 0; at the spec's size, or the base's, or else the
 * palette's. */
tb_gui_resolved_font tb_gui_resolve_font(tb_gui *gui, tb_font_spec base, tb_font_spec spec);
/* Move a widget among its siblings, to just before another of them. */
void tb_gui_move_before(tb_gui *gui, uint32_t child, uint32_t sibling);

/* gui_property.c: the common properties. */
const tb_gui_property *tb_gui_property_find(const tb_gui_node *node, const char *name);

/* gui_layout.c: the grid. */
void tb_gui_layout(tb_gui *gui);
/* Measure a slot's subtree; place it, then its subtree, in a rectangle. */
tb_vec2 tb_gui_measure(tb_gui *gui, uint32_t index);
void tb_gui_arrange(tb_gui *gui, uint32_t index, tb_canvas_rect rect);
void tb_gui_axis_free(const tb_blocks *blocks, tb_gui_axis *axis);
tb_gui_view tb_gui_compute_view(const tb_gui *gui);
/* How far into extra space an anchor places something along an axis: 0 at
 * the left or top, 1 at the right or bottom. */
float tb_gui_anchor_fraction(int32_t anchor, int axis);

/* gui_input.c: events, the focus, and modal widgets. */
void tb_gui_process_input(tb_gui *gui);
void tb_gui_forget_widget(tb_gui *gui, tb_widget widget);
void tb_gui_dispatch_resized(tb_gui *gui);
void tb_gui_refresh_hover(tb_gui *gui);
void tb_gui_finish_input(tb_gui *gui);
bool tb_gui_modal_contains(const tb_gui *gui, uint32_t index);
/* An event of a kind for a widget, its mouse and modifiers the GUI's; and
 * an event given to a widget, its bindings then its kind: whether the kind
 * used it. */
tb_gui_event tb_gui_event_for(tb_widget widget, tb_gui_event_kind kind);
bool tb_gui_send(tb_widget widget, tb_gui_event *event);
/* Give an event to a widget, then to each ancestor until one uses it. */
bool tb_gui_send_up(tb_widget widget, tb_gui_event *event);
/* The widget under the mouse, whichever widget holds it; none over a bar,
 * or outside the window. */
tb_widget tb_gui_widget_under_mouse(tb_gui *gui);

/* gui_drag.c: what the input tells a drag. The mouse moved; the button
 * that holds a widget came up, which drops what is dragged and returns
 * whether something was; Escape was pressed, which ends a drag and returns
 * whether one was under way; a widget is gone. */
void tb_gui_drag_moved(tb_gui *gui);
bool tb_gui_drag_released(tb_gui *gui);
bool tb_gui_drag_escape(tb_gui *gui);
/* The focus moved: what the keys carry is over the widget that has it now. */
void tb_gui_drag_focus_moved(tb_gui *gui);
/* An action while something is carried: Accept puts it down on the widget
 * with the focus, and Back lets it go. Returns whether the drag took it. */
bool tb_gui_drag_navigate(tb_gui *gui, tb_gui_nav action);
void tb_gui_drag_forget(tb_gui *gui, tb_widget widget);
void tb_gui_drag_free(tb_gui *gui);
/* The label of what is dragged, beside the mouse, on a layer. */
void tb_gui_drag_draw(tb_gui *gui, int32_t layer);
/* Give the focus to a widget, or none, engaged or not; forgets the focus
 * waiting to be given back. */
void tb_gui_give_focus(tb_gui *gui, tb_widget target, bool engaged);
/* Whether a widget takes the focus now, by the flags of its kind: shown,
 * enabled, and not behind a modal widget. */
bool tb_gui_takes_focus(tb_gui *gui, tb_widget widget, uint32_t flags);
/* The modal widget in front, or none. */
tb_widget tb_gui_top_modal(const tb_gui *gui);
/* Open the menu of the first menu bar shown: its first title's for no key
 * (Alt alone), or the one whose mnemonic a key is. False when there is no
 * bar, or no such title. */
bool tb_gui_menubar_activate(tb_gui *gui, tb_key key);
/* The slot after one in the order of the tree, within a scope's subtree,
 * into its children when `into`. */
uint32_t tb_gui_walk_next(tb_gui *gui, uint32_t index, uint32_t scope, bool into);
/* Whether a slot is walked for the focus within a scope: shown, and not a
 * modal widget or a popup of its own. */
bool tb_gui_focus_walks(tb_gui *gui, uint32_t index, uint32_t scope);

/* gui_actions.c: navigation by a player's ui actions. Stop following them;
 * at each update, follow the player's keys and give the scroll owed; and
 * whether the input listens for a key to bind, which the GUI must not see. */
void tb_gui_input_free(tb_gui *gui);
void tb_gui_input_update(tb_gui *gui);
bool tb_gui_input_muted(const tb_gui *gui);

/* gui_navigation.c: navigation by the keys and a gamepad. */
void tb_gui_navigation_create(tb_gui *gui);
void tb_gui_navigation_free(tb_gui *gui);
/* Begin taking the actions fed before this update; take the next fed
 * before the window event at a position, or after the last; and drop
 * those taken once `events` window events were handled. */
void tb_gui_actions_begin(tb_gui *gui);
bool tb_gui_take_action(tb_gui *gui, size_t position, tb_gui_nav *action);
void tb_gui_actions_end(tb_gui *gui, size_t events);
/* The key and modifiers an action stands for: Enter for Accept. */
tb_key tb_gui_action_key(tb_gui_nav action, uint32_t *modifiers);
/* The neighbour a widget names on a side that takes the focus, or none. */
tb_widget tb_gui_neighbor_taking_focus(tb_widget widget, tb_gui_nav side);
/* The widget within a scope marked `default_focus` that takes the focus;
 * or none. */
tb_widget tb_gui_default_focus_in(tb_gui *gui, uint32_t scope);
/* Remember the focus as a modal widget or a popup is shown, to give it
 * back when it closes; and the widget closed: the focus to give back when
 * the focus was in it or nowhere. */
void tb_gui_remember_focus(tb_gui *gui, tb_widget holder);
void tb_gui_holder_closed(tb_gui *gui, uint32_t holder);
/* Give back the focus waiting to be given back, when it can be. */
void tb_gui_restore_focus(tb_gui *gui);
/* Forget the focus waiting to be given back. */
void tb_gui_forget_restore(tb_gui *gui);
/* The common properties `default_focus` and `focus_wrap`. */
bool tb_gui_get_default_focus(tb_widget widget, const void *data, tb_gui_value *value);
bool tb_gui_set_default_focus(tb_widget widget, void *data, const tb_gui_value *value);
bool tb_gui_get_focus_wrap(tb_widget widget, const void *data, tb_gui_value *value);
bool tb_gui_set_focus_wrap(tb_widget widget, void *data, const tb_gui_value *value);
/* The common properties `focus_up` to `focus_previous`: neighbours by path. */
bool tb_gui_get_focus_up(tb_widget widget, const void *data, tb_gui_value *value);
bool tb_gui_set_focus_up(tb_widget widget, void *data, const tb_gui_value *value);
bool tb_gui_get_focus_down(tb_widget widget, const void *data, tb_gui_value *value);
bool tb_gui_set_focus_down(tb_widget widget, void *data, const tb_gui_value *value);
bool tb_gui_get_focus_left(tb_widget widget, const void *data, tb_gui_value *value);
bool tb_gui_set_focus_left(tb_widget widget, void *data, const tb_gui_value *value);
bool tb_gui_get_focus_right(tb_widget widget, const void *data, tb_gui_value *value);
bool tb_gui_set_focus_right(tb_widget widget, void *data, const tb_gui_value *value);
bool tb_gui_get_focus_next(tb_widget widget, const void *data, tb_gui_value *value);
bool tb_gui_set_focus_next(tb_widget widget, void *data, const tb_gui_value *value);
bool tb_gui_get_focus_previous(tb_widget widget, const void *data, tb_gui_value *value);
bool tb_gui_set_focus_previous(tb_widget widget, void *data, const tb_gui_value *value);

/* gui_popup.c: popups. The level of the popup a slot is in, from 0 at the
 * back, passive ones counted only when `passive` is true; SIZE_MAX for
 * none. */
size_t tb_gui_popup_level(tb_gui *gui, uint32_t index, bool passive);
/* The popup in front that takes input, or none. */
tb_widget tb_gui_active_popup(const tb_gui *gui);
/* Close the popups from a level up, those in front first. Passive ones are
 * closed only when `passive` is true. */
void tb_gui_close_popups_from(tb_gui *gui, size_t level, bool passive);
void tb_gui_layout_popups(tb_gui *gui);
/* Take a slot out of the popups, without an event. */
void tb_gui_forget_popup(tb_gui *gui, uint32_t index);
/* Close the popups whose parents are hidden, disabled, or out of reach. */
void tb_gui_close_orphan_popups(tb_gui *gui);
/* Move a popup's anchor, as its owner is laid out, without laying out again. */
void tb_gui_move_popup(tb_widget widget, tb_canvas_rect anchor);

/* gui_scroll.c: scroll each ancestor of a slot that scrolls as little as
 * shows a rectangle, in units of the GUI as last laid out. */
void tb_gui_see_rect(tb_gui *gui, uint32_t index, tb_canvas_rect rect);

/* gui_tooltip.c: tooltips shown as the mouse rests. */
void tb_gui_update_tooltips(tb_gui *gui);

/* gui_scrollbar.c: scroll bars, for the kinds that draw their own. A bar
 * along an axis: its track, and the part of the content seen. */
typedef struct tb_gui_bar
{
    tb_canvas_rect track;
    bool vertical;
    float offset;  /* units scrolled */
    float view;    /* units seen */
    float content; /* units in all */
} tb_gui_bar;

/* Where a point is on a bar. */
typedef enum tb_gui_bar_part
{
    TB_GUI_BAR_NONE,
    TB_GUI_BAR_BEFORE, /* the track before the thumb */
    TB_GUI_BAR_THUMB,
    TB_GUI_BAR_AFTER /* the track after the thumb */
} tb_gui_bar_part;

/* How far a bar scrolls, at most. */
float tb_gui_bar_range(const tb_gui_bar *bar);
/* An offset kept from 0 to as far as a bar scrolls. */
float tb_gui_bar_clamp(const tb_gui_bar *bar, float offset);
/* The thumb's rectangle, at least as long as the bar is wide. */
tb_canvas_rect tb_gui_bar_thumb(const tb_gui_bar *bar);
tb_gui_bar_part tb_gui_bar_part_at(const tb_gui_bar *bar, tb_vec2 point);
/* Where along the thumb a point takes it, for dragging. */
float tb_gui_bar_grab(const tb_gui_bar *bar, tb_vec2 point);
/* The offset of the thumb dragged to a point, held where it was grabbed. */
float tb_gui_bar_drag(const tb_gui_bar *bar, tb_vec2 point, float grab);
/* The offset a press on the track pages to: a view's length toward it. */
float tb_gui_bar_page(const tb_gui_bar *bar, tb_gui_bar_part part);
/* A bar drawn by the style of the kind that draws it, which declares the
 * bar's elements (TB_GUI_BAR_STYLE_ELEMENTS); lit while `hot`. */
void tb_gui_bar_draw(tb_gui_paint *paint, const tb_gui_bar *bar, bool hot, const tb_style *style);
/* How wide a kind's bars are, by its style at rest. */
float tb_gui_bar_width(tb_widget widget);

/* The elements of a style whose kind draws scroll bars, among its others: a table's
 * entries from the index `first`. */
#define TB_GUI_BAR_STYLE_ELEMENTS(first)                                                           \
    TB_ENTRY((first), {"scrollbar_width", TB_STYLE_NUMBER}),                                       \
        TB_ENTRY((first) + 1, {"scrollbar_inset", TB_STYLE_NUMBER}),                               \
        TB_ENTRY((first) + 2, {"scrollbar_trough", TB_STYLE_COLOR}),                               \
        TB_ENTRY((first) + 3, {"scrollbar_thumb", TB_STYLE_COLOR}),                                \
        TB_ENTRY((first) + 4, {"scrollbar_thumb_hot", TB_STYLE_COLOR})
#define TB_GUI_BAR_ELEMENTS 5u

/* An element of a style by its name, of a type: zero when it is not. */
tb_vec4 tb_gui_style_color_named(const tb_style *style, const char *name);
float tb_gui_style_number_named(const tb_style *style, const char *name);

/* gui_draw.c: the commands of a frame. */
void tb_gui_build_commands(tb_gui *gui);

/* gui_widgets.c: frames, labels, and buttons. */
void tb_gui_register_builtins(tb_gui *gui);
/* The containers' and overlays' kinds, each in its own source. */
void tb_gui_register_scroll_kinds(tb_gui *gui);
void tb_gui_register_listbox(tb_gui *gui);
void tb_gui_register_menu_kinds(tb_gui *gui);
void tb_gui_register_tooltip(tb_gui *gui);
void tb_gui_register_treeview(tb_gui *gui);
void tb_gui_register_table(tb_gui *gui);
void tb_gui_register_iconview(tb_gui *gui);
/* gui_table_model.c and gui_table.c: a table that shows a model, following
 * it or holding its source alone, is known to the model by where it keeps
 * the model (`holder`, in the table's data, which lives until the table is
 * released), and lets go of it by the same; a model destroyed clears every
 * holder, then tells each table that is still alive. A destroyed table
 * whose release is deferred is thus never left holding a model that is
 * gone. The model whose source a source is, or NULL for another source. */
void tb_gui_table_model_follow(tb_table_model *model, tb_widget table, tb_table_model **holder,
                               bool follows);
void tb_gui_table_model_forget(tb_table_model *model, tb_table_model *const *holder);
void tb_gui_table_model_gone(tb_widget table);
tb_table_model *tb_gui_table_model_of_source(const tb_table_view_source *source);
void tb_gui_register_notebook(tb_gui *gui);
void tb_gui_register_panedwindow(tb_gui *gui);
void tb_gui_register_message_box(tb_gui *gui);
void tb_gui_register_image(tb_gui *gui);
void tb_gui_register_canvas(tb_gui *gui);
void tb_gui_register_controls(tb_gui *gui);
void tb_gui_register_hud(tb_gui *gui);
void tb_gui_register_color(tb_gui *gui);
void tb_gui_register_inspect(tb_gui *gui);
void tb_gui_register_dock(tb_gui *gui);
void tb_gui_register_file_browser(tb_gui *gui);
void tb_gui_register_file_dialog(tb_gui *gui);
/* gui_filebrowser.c: a path made whole: itself when it is absolute, or
 * else taken from a directory; normalized. The caller frees it with
 * tb_blocks_free() and the same `blocks`. NULL when it is no path, or is
 * relative with no directory. */
char *tb_gui_path_under(const tb_blocks *blocks, const char *directory, tb_text path);
/* gui_look.c: the engine's looks, registered; and the looks released. */
void tb_gui_register_looks(tb_gui *gui);
void tb_gui_looks_free(tb_gui *gui);
/* The GUI's default theme, made of its look, or of its palette alone. */
tb_theme *tb_gui_make_default_theme(tb_gui *gui);
/* The size of a text, or of one empty line of its font. */
tb_vec2 tb_gui_measure_block(tb_widget widget, const tb_gui_text_block *block);
/* The height of a line of a widget's font, in units. */
float tb_gui_line_height(tb_widget widget);

/* gui_names.c: objects named for layout files. A type of value is named
 * when a file refers to its values by name rather than writing them. */
bool tb_gui_type_is_named(tb_gui_type type);
bool tb_gui_named_find(tb_gui *gui, tb_gui_type type, tb_text name, tb_gui_value *value);
/* The name of a value of a named type, that finds it; NULL when it has none. */
const char *tb_gui_named_name_of(tb_gui *gui, const tb_gui_value *value);
void tb_gui_names_free(tb_gui *gui);

/* gui_file.c: a file's bytes read through a VFS, with a terminator after
 * them, for the caller to release with tb_blocks_free() and the same
 * `blocks`; the error says why not. */
struct tb_vfs;
tb_gui_file_result tb_gui_read_file(const tb_blocks *blocks, struct tb_vfs *vfs, const char *path,
                                    char **bytes, size_t *length, tb_gui_file_error *error);
/* What layout files and theme files share of their errors: text added to a
 * buffer, cut short at its end; an error's message, of its file's name, its
 * place, its path, its reason, and what was named (`detail`, or NULL); and
 * the line and column of an offset in a text, from 1. */
void tb_gui_append(char *buffer, size_t capacity, size_t *used, const char *text);
void tb_gui_error_message(tb_gui_file_error *error, const char *file_name, const char *detail);
void tb_gui_locate(const char *text, size_t length, size_t offset, size_t *line, size_t *column);
/* Bytes of a float's text: a sign, nine digits, a point, and an exponent. */
#define TB_GUI_FLOAT_TEXT 32u
/* A float in the fewest digits that read back as it; the text's length. */
size_t tb_gui_float_text(float value, char *buffer, size_t capacity);

/* gui_watch.c: files loaded again when they change: layout files, and
 * theme files. */
void tb_gui_watches_poll(tb_gui *gui);
void tb_gui_watches_free(tb_gui *gui);

/* gui_var.c: variables polled against their settings, their observers run,
 * and their memory released with the GUI's. */
void tb_gui_vars_update(tb_gui *gui);
void tb_gui_vars_free(tb_gui *gui);

/* gui_values.c: the kinds that edit values, registered with the others. */
void tb_gui_register_value_kinds(tb_gui *gui);

/* gui_style.c: styles resolved for widgets. Made and freed with the GUI;
 * the default theme made again from the palette. */
void tb_gui_styles_init(tb_gui *gui, tb_theme *theme);
void tb_gui_styles_free(tb_gui *gui);
void tb_gui_styles_palette_changed(tb_gui *gui);
/* Look at the themes in use: any changed resolves every style again, and
 * lays the widgets out again. Called before each layout. */
void tb_gui_styles_refresh(tb_gui *gui);
/* A widget's styles are no longer what they were: its own changed. */
void tb_gui_style_forget(tb_gui *gui, uint32_t index);
/* A slot's styles, overrides, and theme released with it. */
void tb_gui_style_release(tb_gui *gui, uint32_t index);
/* The font of a text in a widget: a spec's face, or its style's when the
 * spec's weight is 0, at the spec's size, or its style's when it is 0. A
 * widget's style at rest gives its font in every state. */
tb_gui_resolved_font tb_gui_widget_font(tb_widget widget, tb_font_spec spec);

#endif
