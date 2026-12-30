/** @file gui.h
 * @brief A retained GUI, in the manner of Tkinter: widgets made once with
 * options, laid out by a grid, and run by the toolkit, with `command`
 * callbacks and bindings to events.
 *
 * @code
 * // once
 * tb_gui *const gui = tb_gui_create(&(tb_gui_options){.theme = &theme});
 * const tb_widget form = tb_frame(tb_gui_root(gui), &(tb_frame_desc){.padding = 12});
 * tb_grid(form, &(tb_grid_options){.sticky = TB_STICKY_NSEW});
 * tb_grid_column_configure(tb_gui_root(gui), 0, &(tb_grid_track){.weight = 1});
 * tb_grid_row_configure(tb_gui_root(gui), 0, &(tb_grid_track){.weight = 1});
 *
 * const tb_widget label = tb_label(form, &(tb_label_desc){.text = "Name"});
 * tb_grid(label, &(tb_grid_options){.row = 0, .column = 0, .sticky = TB_STICKY_W});
 * const tb_widget apply = tb_button(form, &(tb_button_desc){.text = "Apply",
 *                                                          .command = on_apply,
 *                                                          .user = game});
 * tb_grid(apply, &(tb_grid_options){.row = 1, .column = 1, .sticky = TB_STICKY_E});
 * tb_grid_column_configure(form, 1, &(tb_grid_track){.weight = 1});
 *
 * // for each window event
 * tb_gui_feed_event(gui, &event);
 *
 * // each frame
 * const tb_viewport viewport = tb_renderer_viewport(renderer);
 * tb_gui_set_viewport(gui, &viewport);
 * tb_gui_update(gui, delta_seconds);
 * tb_gui_draw(gui, renderer); // between tb_renderer_begin_frame() and tb_renderer_end_frame()
 * @endcode
 *
 * **Widgets** form a tree under the root, tb_gui_root(). Each is made once,
 * with its options, as a child of another, and lives until it, or an
 * ancestor, is destroyed. A widget is a handle, #tb_widget: an index and a
 * generation, safe to keep. A handle to a widget destroyed is stale: every
 * function given one does nothing and returns false, NULL, or zero, and
 * tb_widget_alive() says so. Destroying a widget destroys its children.
 *
 * **Kinds.** Each widget has a kind, #tb_widget_class: a table of functions
 * that measure, arrange, draw, and handle events, and a table of
 * properties. Frames, labels, and buttons are kinds of the engine's; a game
 * makes its own the same way, and registers them by name.
 *
 * **Properties** are plain data: every widget's common ones (its name,
 * whether it is visible and enabled, its style, its cursor, and its place
 * in its parent's grid), and its kind's. Each is enumerated, read, and set
 * by name (tb_widget_set()), which is what layout files and the editor
 * use; the functions of each kind are shorthand for the same.
 *
 * **Grid** is the only layout. A widget is shown once it is placed in its
 * parent's grid (tb_grid()), in a cell of a row and a column, spanning
 * more, stuck to the cell's edges or not, with padding. Rows and columns
 * take the size their widgets want; extra space goes to them by weight, or
 * the grid is placed by its anchor. See tb_grid().
 *
 * **Units and scaling.** Everything is laid out in units, in the viewport
 * that the app's display policy gives the frame (badger/viewport.h): the
 * renderer's (tb_gui_set_viewport()), so that the GUI, the 3D scene and the
 * canvas agree. A tool's units are logical pixels at the display's scale; a
 * game's are its design units, fitted to the frame as the policy says.
 * Edges land on whole pixels at any scale; text is measured and drawn at
 * the frame's own pixels. The mouse over the viewport's bars reaches no
 * widget.
 *
 * **Events.** Window events are fed as they come (tb_gui_feed_event()) and
 * handled in tb_gui_update(), in order: the mouse finds the widget under
 * it, a press holds the widget pressed until its button comes up, Tab moves
 * the keyboard's focus, and callbacks run. See #tb_gui_event_kind.
 *
 * **Variables** (#tb_var) hold the values widgets edit: check buttons,
 * radio buttons, entries, text boxes, spin boxes, sliders, progress bars,
 * and combo boxes, several on one variable kept in step, and a variable
 * bound to an engine setting. See tb_var_create().
 *
 * **Scrolling and popups.** A kind may show its children through a
 * viewport, scrolled and clipped (tb_widget_class::viewport); a widget may
 * be shown as a popup in front of every other (tb_widget_popup()).
 *
 * **Styles.** Every kind draws by a style resolved from themes of style
 * classes, by state, after ttk's styles and Godot's Theme: the tool themes'
 * flat look, or a game's of nine-slice images. See #tb_theme.
 *
 * **Layout files.** A widget tree is written as JSON (tb_gui_save()) and
 * built from it (tb_gui_load()), its commands and variables connected by
 * name, and found by path (tb_widget_find()); a file is loaded again as it
 * changes (tb_gui_watch()).
 *
 * **Navigation.** The arrows, and a gamepad's actions the game feeds
 * (tb_gui_feed_navigation()), move the focus to the nearest widget in their
 * direction, or to a widget's neighbours; Accept activates and Back goes
 * back. Keys are mapped to actions by data the game changes
 * (tb_gui_map_key()). See #tb_gui_nav.

 *
 * @par Threading
 * Externally synchronized: a GUI and its widgets are used by one thread at
 * a time; tb_gui_draw() on the thread that renders. GUIs are independent of
 * one another. Functions marked thread-safe may be called from any thread.
 */
#ifndef TB_GUI_H
#define TB_GUI_H

#include "badger/allocator.h"
#include "badger/api.h"
#include "badger/canvas.h"
#include "badger/data.h"
#include "badger/font_catalog.h"
#include "badger/language.h"
#include "badger/math.h"
#include "badger/renderer.h"
#include "badger/stream.h"
#include "badger/text.h"
#include "badger/ui.h"
#include "badger/window.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

struct tb_engine_settings;
struct tb_input_player;
struct tb_vfs;

/** @brief A GUI: its widgets, their layout, and their input. Made by
 * tb_gui_create(); owned by the caller; destroyed by tb_gui_destroy(). */
typedef struct tb_gui tb_gui;

/** @brief A handle to a widget. Copy it freely; it goes stale, and is
 * detected as such, when its widget is destroyed. Zero is no widget. A
 * handle is not used after its GUI is destroyed. */
typedef struct tb_widget
{
    tb_gui *gui;         /**< Its GUI; NULL for no widget. */
    uint32_t index;      /**< Its slot. */
    uint32_t generation; /**< Its slot's generation when it was made; never 0. */
} tb_widget;

/** @brief No widget. */
#define TB_WIDGET_NONE (TB_LITERAL(tb_widget){NULL, 0u, 0u})

/** @brief A handle to a variable: a value that widgets show and edit, and
 * that callbacks watch, after Tk's `BooleanVar`, `IntVar`, `DoubleVar`, and
 * `StringVar`. Copy it freely; it goes stale, and is detected as such, when
 * its variable is destroyed. Zero is no variable. See tb_var_create(). */
typedef struct tb_var
{
    tb_gui *gui;         /**< Its GUI; NULL for no variable. */
    uint32_t index;      /**< Its slot. */
    uint32_t generation; /**< Its slot's generation when it was made; never 0. */
} tb_var;

/** @brief No variable. */
#define TB_VAR_NONE (TB_LITERAL(tb_var){NULL, 0u, 0u})

/** @brief A widget's kind: see #tb_widget_class. */
typedef struct tb_widget_class tb_widget_class;

/** @brief What a kind draws, as data: see #tb_widget_style_desc. */
typedef struct tb_widget_style_desc tb_widget_style_desc;

/** @brief What a kind draws with, during tb_gui_update(): see
 * tb_gui_paint_fill(). */
typedef struct tb_gui_paint tb_gui_paint;

/** @brief An event: see #tb_gui_event_kind. */
typedef struct tb_gui_event tb_gui_event;

/**
 * @brief A theme: style classes, each holding values by name and by state,
 * after Tk's ttk styles and Godot's Theme. Made by tb_theme_create(),
 * tb_theme_create_tool(), tb_theme_create_light(), or
 * tb_theme_create_game(); owned by the caller, who destroys it with
 * tb_theme_destroy() once no GUI uses it.
 *
 * **Classes.** A widget's style class is its `style` property, or its
 * kind's (#tb_widget_style_desc), such as "Button". A class falls back
 * along its name, as ttk's do: "Primary.Button", then "Button", then the
 * root class ".", where values every kind shares are kept. A widget whose
 * class does not end in its kind's has its kind's class added before ".".
 *
 * **States.** Each value is set for a set of #tb_widget_state_flags: none
 * for a widget at rest, #TB_WIDGET_HOVERED for one under the mouse,
 * #TB_WIDGET_HOVERED | #TB_WIDGET_PRESSED for one held under it. A widget
 * takes, for each value, the entry whose states it has every one of, and
 * of those the one whose states rank highest: disabled outranks selected,
 * selected pressed, pressed hovered, hovered engaged, engaged
 * focus-visible, and focus-visible focused, so that a state outranks any
 * mix of those below it. Of entries of the same states, the
 * nearest wins: the widget's own overrides, then the nearest theme, then
 * the class nearest its own. So an entry for a state in a farther theme
 * outranks one at rest in a nearer, as Godot's styles of a button do: a
 * theme that changes a look at rest gives its other states too.
 *
 * **Themes in the tree.** A widget's themes are its own
 * (tb_widget_set_style_theme()), then each ancestor's, then the GUI's
 * (tb_gui_set_style_theme()), then the GUI's default: the tool theme of
 * its palette (tb_theme_create_tool()). A value no nearer theme has comes
 * from a farther one, so a theme need only give what differs.
 */
typedef struct tb_theme tb_theme;

/* ---------------------------------------------------------------------------
 * Scaling.
 * ------------------------------------------------------------------------- */

/**
 * @brief How a GUI's units are placed on the frame: its viewport's
 * (tb_gui_set_viewport()), times the GUI's own scale
 * (tb_gui_options::scale).
 *
 * The scale is the same both ways. In a viewport stretched by the `ignore`
 * aspect, it is the smaller of the viewport's two, so that text is never
 * squashed, and the root still fills the viewport: it has more units along
 * the axis stretched more.
 */
typedef struct tb_gui_view
{
    tb_vec2 origin; /**< The pixel of the target where unit (0, 0) is: whole pixels. */
    float scale;    /**< Pixels a unit. */
    tb_vec2 size;   /**< The root's size, in units. */
    /** Whose pixels `origin` and `scale` are: the frame's, or, in the
     * viewport render mode, the viewport's target's, where the GUI is laid
     * out, measured and drawn at a pixel a unit of the viewport's, times
     * the GUI's own scale, and upscaled with the 3D scene. */
    tb_canvas_target target;
} tb_gui_view;

/* ---------------------------------------------------------------------------
 * GUIs.
 * ------------------------------------------------------------------------- */

/** @brief The canvas layer widgets are drawn on, unless chosen; each modal
 * widget above is drawn on a layer of its own above it. */
#define TB_GUI_DEFAULT_LAYER 50

/** @brief How a GUI is made. Zero is every default. */
typedef struct tb_gui_options
{
    /** The palette: its colors, fonts, size, and spacing; copied. NULL is
     * tb_ui_theme_dark(), whose fonts are then given by tb_gui_set_theme()
     * before text is drawn. Its fonts are the GUI's own, and its tool
     * theme (tb_theme_create_tool()) the GUI's default style theme. */
    const tb_ui_theme *theme;
    /** Optional: the catalog the fonts that widgets ask for by spec are
     * opened from (#tb_font_spec). Borrowed for the GUI's life. NULL draws
     * every text in the theme's font. */
    const tb_font_catalog *catalog;
    /** A factor on top of the viewport's scale, this GUI's alone, as an
     * options menu's interface scale: 2 draws every unit twice as large,
     * and gives the root half as many units. 0 is 1. */
    float scale;
    int32_t layer; /**< The canvas layer; 0 is #TB_GUI_DEFAULT_LAYER. */
    /** Optional: the theme its widgets are drawn by, before the default
     * (tb_gui_set_style_theme()); borrowed. */
    tb_theme *style_theme;
    /** Where the GUI's memory comes from; copied; NULL is the engine's
     * heap. Everything the GUI allocates for itself comes from it and goes
     * back to it by tb_gui_destroy(): the GUI, its widgets and each kind's
     * data, their text, grids, bindings and styles, its variables, timers
     * and animations, its default theme, the fonts it opens from its
     * catalog, its list of draw commands, the text of its own clipboard,
     * and what a layout, a workspace or a file dialog allocates while it
     * works. A widget, a variable and a timer take their GUI's allocator.
     * It is called while the GUI is made, in any call that makes, changes
     * or destroys something of the GUI, in tb_gui_update() and
     * tb_gui_draw(), and when the GUI is destroyed: always on the thread
     * that makes those calls, so it need not be thread-safe. What its
     * context points to outlives the GUI. A block of the GUI's own is asked
     * for at an alignment of 16 bytes, with 16 bytes before it for its size;
     * what another module allocates for the GUI (a font it opens, a stream
     * it reads or writes) is asked for as that module asks.
     *
     * Not from it: the arenas, whose chunks are the heap's (the arena of a
     * frame's text, kept from frame to frame, and the arena a layout, a
     * theme or a workspace file is parsed in, released when it is read);
     * a theme the application made (tb_theme_create()) and a table model
     * (tb_table_model_create()), which are the application's and the
     * heap's; the path tb_dock_workspace_path() gives, which has an
     * allocator of its own; the text a clipboard's read function returns,
     * which is the heap's by that function's contract and is copied; and
     * what the renderer keeps for the images and text that are drawn. */
    const tb_allocator *allocator;
} tb_gui_options;

/**
 * @brief Make a GUI, with its root: a frame with no padding, as large as
 * its viewport (tb_gui_set_viewport()).
 * @param options Optional; NULL is every default.
 * @return The GUI, the caller's to destroy with tb_gui_destroy(); never NULL. Running out of
 * memory ends the process.
 */
TB_API tb_gui *tb_gui_create(const tb_gui_options *options);

/**
 * @brief Destroy a GUI and every widget of it, without calling their
 * callbacks. NULL is ignored. A GUI that drew fonts it opened from its
 * catalog is given to tb_gui_forget_fonts() first.
 * @param gui The GUI, or NULL to do nothing.
 */
TB_API void tb_gui_destroy(tb_gui *gui);

/** @brief Use another palette; the GUI's default style theme is made
 * again from it, and the widgets are laid out again.
 * @param gui Required.
 * @param theme Required; copied, its fonts borrowed. */
TB_API void tb_gui_set_theme(tb_gui *gui, const tb_ui_theme *theme);

/** @brief The palette in use: its fonts, and what the default style theme
 * is made of.
 * @param gui Required.
 * @return The palette, the GUI's; never NULL. Borrowed until the palette is set again. */
TB_API const tb_ui_theme *tb_gui_theme(const tb_gui *gui);

/**
 * @brief Give the GUI the viewport it fills: the renderer's
 * (tb_renderer_viewport()), so that the GUI and the 3D scene agree; called
 * each frame, before tb_gui_update(). Its units are the viewport's, the
 * root is as large as it, and the mouse outside it reaches no widget. The
 * widgets are laid out again when the view changes.
 * @param gui Required.
 * @param viewport Required; copied. Its scale is more than 0 on both axes.
 */
TB_API void tb_gui_set_viewport(tb_gui *gui, const tb_viewport *viewport);

/** @brief The viewport the GUI fills (tb_gui_set_viewport()); before one is
 * given, a viewport of no size.
 * @param gui Required.
 * @return The viewport, by value. */
TB_API tb_viewport tb_gui_viewport_of(const tb_gui *gui);

/**
 * @brief Give the GUI a whole frame in logical pixels, without a renderer:
 * tb_gui_set_viewport() with the viewport of #TB_VIEWPORT_POLICY_LOGICAL,
 * for tests and tools that have no design size.
 * @param gui Required.
 * @param width Pixels across.
 * @param height Pixels down.
 * @param display_scale The display's scale; 0 is 1.
 */
TB_API void tb_gui_resize(tb_gui *gui, uint32_t width, uint32_t height, float display_scale);

/** @brief Set the factor on top of the viewport's scale
 * (tb_gui_options::scale): an options menu's interface scale.
 * @param gui Required.
 * @param scale More than 0. */
TB_API void tb_gui_set_scale(tb_gui *gui, float scale);

/**
 * @brief Scale the fonts used to measure and draw widget text.
 * @param gui Required GUI.
 * @param scale Positive factor. The initial factor is 1.
 * @par Threading Stage-owned by the GUI's thread.
 */
TB_API void tb_gui_set_text_scale(tb_gui *gui, float scale);

/** @brief How the GUI's units are placed on the frame now.
 * @param gui Required.
 * @return The view, by value. */
TB_API tb_gui_view tb_gui_view_of(const tb_gui *gui);

/**
 * @brief Give the GUI a window event, to be handled in the next
 * tb_gui_update(): the mouse's motion, buttons, and wheel, the mouse
 * leaving, keys, typed text, and the window losing the focus. Other events
 * are ignored. The event's `pixel_x` and `pixel_y` place the mouse.
 * @param gui Required.
 * @param event Required; copied.
 */
TB_API void tb_gui_feed_event(tb_gui *gui, const tb_window_event *event);

/** @brief tb_gui_feed_event() for each of `count` events, in order.
 * @param gui Required.
 * @param events Required when `count` is more than 0.
 * @param count How many events; 0 does nothing. */
TB_API void tb_gui_feed_events(tb_gui *gui, const tb_window_event *events, size_t count);

/**
 * @brief Run the GUI for a frame: lay the widgets out where something
 * changed, handle the events fed since the last update in their order,
 * running callbacks as they come, and build what tb_gui_draw() draws.
 *
 * Callbacks run here, one at a time, never inside another widget's
 * handling of the tree: a callback may make, change, and destroy widgets,
 * itself and the widget it was called for included. A widget destroyed in
 * a callback gets no more events; its memory is released when the event's
 * callbacks are done.
 *
 * @param gui Required; never updated from one of its own callbacks.
 * @param delta_seconds Seconds since the last update: double clicks.
 */
TB_API void tb_gui_update(tb_gui *gui, double delta_seconds);

/**
 * @brief What the last update built to draw: commands in units, in the
 * order drawn, as #tb_ui_command describes them.
 * @param gui Required.
 * @param[out] count Required; how many.
 * @return The commands, the GUI's, valid until the next update; NULL while no update has built
 * one, `*count` then being 0.
 */
TB_API const tb_ui_command *tb_gui_commands(const tb_gui *gui, size_t *count);

/**
 * @brief Draw what the last update built on a renderer's canvas, between
 * tb_renderer_begin_frame() and tb_renderer_end_frame().
 * @param gui Required.
 * @param renderer Required.
 * @par Threading Stage-owned: on the thread that renders.
 */
TB_API void tb_gui_draw(const tb_gui *gui, tb_renderer *renderer);

/** @brief Tell a renderer's canvas to forget the fonts the GUI opened from
 * its catalog, before the GUI closes them in tb_gui_destroy().
 * @param gui Required.
 * @param renderer Required.
 * @par Threading Stage-owned: on the thread that renders. */
TB_API void tb_gui_forget_fonts(const tb_gui *gui, tb_renderer *renderer);

/** @brief Whether the GUI takes the mouse: it is over a widget that stops
 * it (#TB_GUI_MOUSE_STOP), a widget holds it, or a modal widget is shown.
 * As of the last update.
 * @param gui Required.
 * @return true when it takes the mouse; false leaves the mouse to the game. */
TB_API bool tb_gui_wants_mouse(const tb_gui *gui);

/** @brief Whether the GUI takes the keyboard: a widget has the focus, or a
 * popup that takes input is shown. As of the last update.
 * @param gui Required.
 * @return true when it takes the keyboard; false leaves the keys to the game. */
TB_API bool tb_gui_wants_keyboard(const tb_gui *gui);

/** @brief The cursor the mouse should show, for tb_window_set_cursor(): the
 * widget's under it, or its nearest ancestor's that chose one.
 * @param gui Required.
 * @return The shape, as of the last update: the pressed widget's while one is held, else the one's
 * under the mouse; #TB_CURSOR_ARROW where none chose one. */
TB_API tb_cursor tb_gui_cursor(const tb_gui *gui);

/** @brief The root: the frame every widget is in.
 * @param gui Required.
 * @return The root, the GUI's: its handle is never stale while the GUI lives, since the root is
 * never destroyed. */
TB_API tb_widget tb_gui_root(tb_gui *gui);

/** @brief How a GUI is doing: for tests, and statistics. */
typedef struct tb_gui_stats
{
    size_t widgets;  /**< Alive, the root included. */
    size_t layouts;  /**< Times the widgets were laid out since the GUI was made. */
    size_t commands; /**< Built by the last update. */
    /** Nanoseconds the last update took on the calling thread, all of it:
     * input, layout, and the commands built. */
    uint64_t update_nanoseconds;
    /** Of those, the nanoseconds spent building the commands to draw. */
    uint64_t paint_nanoseconds;
    /** Allocations made during the last update (tb_memory_allocations_made()),
     * by every thread: a GUI at rest makes none. */
    size_t allocations;
    tb_widget hovered; /**< The widget under the mouse, or none. */
    tb_widget pressed; /**< The widget a button is held on, or none. */
    tb_widget focus;   /**< The widget with the keyboard's focus, or none. */
    tb_widget modal;   /**< The modal widget in front, or none. */
    tb_widget popup;   /**< The popup in front (tb_widget_popup()), or none. */
} tb_gui_stats;

/** @brief How the GUI is doing.
 * @param gui Required.
 * @param[out] stats Required. */
TB_API void tb_gui_stats_of(const tb_gui *gui, tb_gui_stats *stats);

/* ---------------------------------------------------------------------------
 * Values and properties.
 * ------------------------------------------------------------------------- */

/** @brief The type of a property's value. */
typedef enum tb_gui_type
{
    TB_GUI_TYPE_BOOL,     /**< `bool`. */
    TB_GUI_TYPE_INT,      /**< `int32_t`. */
    TB_GUI_TYPE_FLOAT,    /**< `float`. */
    TB_GUI_TYPE_VEC2,     /**< #tb_vec2: a pair, such as a left and a right. */
    TB_GUI_TYPE_COLOR,    /**< #tb_vec4: RGBA, straight alpha. */
    TB_GUI_TYPE_TEXT,     /**< UTF-8, held in a kind's data as a #tb_gui_string. */
    TB_GUI_TYPE_ENUM,     /**< `int32_t`, one of the property's names. */
    TB_GUI_TYPE_FLAGS,    /**< `uint32_t`, a bit for each of the property's names. */
    TB_GUI_TYPE_FONT,     /**< #tb_font_spec. */
    TB_GUI_TYPE_COMMAND,  /**< #tb_gui_command: a callback and its argument. */
    TB_GUI_TYPE_VARIABLE, /**< #tb_var: a variable the widget shows and edits; none for none. */
    TB_GUI_TYPE_COUNT     /**< How many there are; not a type. */
} tb_gui_type;

/** @brief Text a widget owns: the GUI copies it in when it is set, and
 * releases it when it is set again or the widget is destroyed. */
typedef struct tb_gui_string
{
    char *bytes;   /**< UTF-8, terminated; NULL for none. */
    size_t length; /**< Bytes, the terminator not counted. */
} tb_gui_string;

/** @brief An event's callback: see tb_bind().
 * @param event The event; borrowed for the call. @param user The binding's. */
typedef void tb_gui_callback(const tb_gui_event *event, void *user);

/** @brief A callback and its argument, as a property holds them. */
typedef struct tb_gui_command
{
    tb_gui_callback *callback; /**< NULL for none. */
    void *user;                /**< Given to the callback. */
} tb_gui_command;

/** @brief A property's value: `type` names the member read. */
typedef struct tb_gui_value
{
    tb_gui_type type;
    union {
        bool boolean;           /**< #TB_GUI_TYPE_BOOL. */
        int32_t integer;        /**< #TB_GUI_TYPE_INT and #TB_GUI_TYPE_ENUM. */
        uint32_t flags;         /**< #TB_GUI_TYPE_FLAGS. */
        float number;           /**< #TB_GUI_TYPE_FLOAT. */
        tb_vec2 vec2;           /**< #TB_GUI_TYPE_VEC2. */
        tb_vec4 color;          /**< #TB_GUI_TYPE_COLOR. */
        tb_text text;           /**< #TB_GUI_TYPE_TEXT; read, borrowed until it changes. */
        tb_font_spec font;      /**< #TB_GUI_TYPE_FONT. */
        tb_gui_command command; /**< #TB_GUI_TYPE_COMMAND. */
        tb_var variable;        /**< #TB_GUI_TYPE_VARIABLE. */
    };
} tb_gui_value;

/** @brief What a property is, besides its value. */
typedef enum tb_gui_property_flags
{
    /** Changing it changes a size: the widgets are laid out again. */
    TB_GUI_PROPERTY_LAYOUT = 1u << 0,
    /** It is read and never set by name. */
    TB_GUI_PROPERTY_READ_ONLY = 1u << 1
} tb_gui_property_flags;

/**
 * @brief A property of a kind of widget: its name and type, and where its
 * value is in the kind's data, or the functions that read and set it.
 *
 * A property at an offset is read and set by the GUI itself: a value of
 * its type at `offset` bytes into the widget's data, a #tb_gui_string for
 * text, whose bytes the GUI owns. An enumeration is checked against its
 * names, and flags against their bits.
 */
typedef struct tb_gui_property
{
    const char *name; /**< Unique among the kind's and the common properties. */
    tb_gui_type type;
    size_t offset;  /**< Of the value in the kind's data, when `get` and `set` are NULL. */
    uint32_t flags; /**< #tb_gui_property_flags. */
    /** For an enumeration, the name of each value, from 0; for flags, of
     * each bit, from the lowest. NULL otherwise. Layout files write them. */
    const char *const *names;
    size_t name_count; /**< How many names. */
    /** Optional: read the value, in place of the offset. Returns false when
     * there is none. `data` is the widget's kind's data. */
    bool (*get)(tb_widget widget, const void *data, tb_gui_value *value);
    /** Optional: set the value, in place of the offset, already checked to
     * be of the type. Returns false when it is refused. */
    bool (*set)(tb_widget widget, void *data, const tb_gui_value *value);
} tb_gui_property;

/**
 * @brief The properties every widget has, before its kind's: `name`,
 * `style`, `visible`, `enabled`, `cursor`, `mouse_filter`, the grid's
 * `gridded`, `row`, `column`, `row_span`, `column_span`, `sticky`, `padx`,
 * `pady`, `ipadx`, `ipady`, of a widget's own grid, `grid_anchor`, and
 * what it is drawn with besides its place: `opacity`, `shift`, `scale`;
 * and what it is to those who cannot see it: `role`, `accessible_name`.
 * After them come where the focus goes: `default_focus`, `focus_wrap`,
 * `focus_up`, `focus_down`, `focus_left`, `focus_right`, `focus_next` and
 * `focus_previous`. They are in this order.
 * @param[out] count Required; how many.
 * @return Static; never NULL.
 * @par Threading Thread-safe.
 */
TB_API const tb_gui_property *tb_gui_common_properties(size_t *count);

/** @brief How many properties a widget has: the common ones, then its
 * kind's. 0 for a stale handle.
 * @param widget Any widget.
 * @return The count; 0 for a stale handle. */
TB_API size_t tb_widget_property_count(tb_widget widget);

/** @brief A widget's property, by index, below tb_widget_property_count().
 * @param widget Any widget.
 * @param index Which, from 0: the common ones first, then its kind's.
 * @return Static, or the kind's; NULL past the end or for a stale handle. */
TB_API const tb_gui_property *tb_widget_property_at(tb_widget widget, size_t index);

/** @brief A widget's property, by name.
 * @param widget Any widget.
 * @param name Required.
 * @return NULL when it has none of that name, or the handle is stale. */
TB_API const tb_gui_property *tb_widget_find_property(tb_widget widget, const char *name);

/**
 * @brief Read a widget's property by name.
 * @param widget Any widget.
 * @param name Required.
 * @param[out] value Required; its type and value. Text is borrowed until it
 * is set again or the widget is destroyed.
 * @return false when it has none of that name, or the handle is stale.
 */
TB_API bool tb_widget_get(tb_widget widget, const char *name, tb_gui_value *value);

/**
 * @brief Set a widget's property by name.
 * @param widget Any widget.
 * @param name Required.
 * @param value Required; of the property's type. Text is copied.
 * @return false, changing nothing, when it has none of that name, the
 * property is read-only, the value is of another type or out of its
 * range, or the handle is stale.
 */
TB_API bool tb_widget_set(tb_widget widget, const char *name, const tb_gui_value *value);

/** @brief A value of each type, for tb_widget_set(). @par Threading Thread-safe. */
static inline tb_gui_value tb_gui_bool(bool value)
{
    tb_gui_value made = {TB_GUI_TYPE_BOOL, {false}};
    made.boolean = value;
    return made;
}

/** @brief An integer. @par Threading Thread-safe. */
static inline tb_gui_value tb_gui_int(int32_t value)
{
    tb_gui_value made = {TB_GUI_TYPE_INT, {false}};
    made.integer = value;
    return made;
}

/** @brief A number. @par Threading Thread-safe. */
static inline tb_gui_value tb_gui_float(float value)
{
    tb_gui_value made = {TB_GUI_TYPE_FLOAT, {false}};
    made.number = value;
    return made;
}

/** @brief A pair. @par Threading Thread-safe. */
static inline tb_gui_value tb_gui_vec2(tb_vec2 value)
{
    tb_gui_value made = {TB_GUI_TYPE_VEC2, {false}};
    made.vec2 = value;
    return made;
}

/** @brief A color. @par Threading Thread-safe. */
static inline tb_gui_value tb_gui_color(tb_vec4 value)
{
    tb_gui_value made = {TB_GUI_TYPE_COLOR, {false}};
    made.color = value;
    return made;
}

/** @brief Text, borrowed until it is set. @par Threading Thread-safe. */
static inline tb_gui_value tb_gui_text(tb_text value)
{
    tb_gui_value made = {TB_GUI_TYPE_TEXT, {false}};
    made.text = value;
    return made;
}

/** @brief One of an enumeration's values. @par Threading Thread-safe. */
static inline tb_gui_value tb_gui_enum(int32_t value)
{
    tb_gui_value made = {TB_GUI_TYPE_ENUM, {false}};
    made.integer = value;
    return made;
}

/** @brief Flags. @par Threading Thread-safe. */
static inline tb_gui_value tb_gui_flags(uint32_t value)
{
    tb_gui_value made = {TB_GUI_TYPE_FLAGS, {false}};
    made.flags = value;
    return made;
}

/** @brief A font. @par Threading Thread-safe. */
static inline tb_gui_value tb_gui_font(tb_font_spec value)
{
    tb_gui_value made = {TB_GUI_TYPE_FONT, {false}};
    made.font = value;
    return made;
}

/** @brief A callback. @par Threading Thread-safe. */
static inline tb_gui_value tb_gui_command_of(tb_gui_callback *callback, void *user)
{
    tb_gui_value made = {TB_GUI_TYPE_COMMAND, {false}};
    made.command.callback = callback;
    made.command.user = user;
    return made;
}

/** @brief A variable, or none. @par Threading Thread-safe. */
static inline tb_gui_value tb_gui_variable(tb_var value)
{
    tb_gui_value made = {TB_GUI_TYPE_VARIABLE, {false}};
    made.variable = value;
    return made;
}

/* ---------------------------------------------------------------------------
 * Events.
 * ------------------------------------------------------------------------- */

/** @brief What happened to a widget. */
typedef enum tb_gui_event_kind
{
    TB_GUI_EVENT_ENTER,        /**< The mouse came over it. */
    TB_GUI_EVENT_LEAVE,        /**< The mouse left it. */
    TB_GUI_EVENT_PRESS,        /**< A mouse button went down on it. */
    TB_GUI_EVENT_RELEASE,      /**< The button pressed on it came up, wherever the mouse is. */
    TB_GUI_EVENT_CLICK,        /**< The button pressed on it came up over it. */
    TB_GUI_EVENT_DOUBLE_CLICK, /**< A second press of a button on it, soon after and near the first.
                                */
    TB_GUI_EVENT_WHEEL,        /**< The wheel turned over it; given to its ancestors too. */
    TB_GUI_EVENT_KEY,          /**< A key went down, or repeats, while it has the focus; given
                                    to its ancestors too. Not Tab, which moves the focus. */
    TB_GUI_EVENT_TEXT,         /**< Text was typed while it has the focus. */
    TB_GUI_EVENT_FOCUS_IN,     /**< It took the keyboard's focus. */
    TB_GUI_EVENT_FOCUS_OUT,    /**< It lost the focus. */
    TB_GUI_EVENT_RESIZE,       /**< Its size changed when it was laid out. */
    TB_GUI_EVENT_COMMAND,      /**< It was invoked: a button clicked, or tb_widget_invoke(). */
    /** Its value changed through input: a check button toggled, text typed,
     * a slider dragged, an item chosen; or tb_widget_invoke(), which acts as
     * input does. Not when a program sets it, nor its variable. */
    TB_GUI_EVENT_CHANGED,
    /** The mouse moved over it, or anywhere while a button pressed on it is
     * held: a drag. */
    TB_GUI_EVENT_MOTION,
    /** Text is about to change, Tk's `validatecommand`: `text` is the text
     * proposed, and tb_gui_refuse_edit() keeps the old. */
    TB_GUI_EVENT_VALIDATE,
    TB_GUI_EVENT_POPUP_CLOSE, /**< It was closed as a popup: see tb_widget_popup(). */
    /** Back was asked for, and nothing used it: no widget engaged, popup,
     * or kind. Given to the widget with the focus, or else the modal widget
     * in front or the root, then to its ancestors: bind it to go to the
     * previous menu. See #TB_GUI_NAV_BACK. */
    TB_GUI_EVENT_BACK,
    /** Something dragged came over it: see tb_widget_drag(). `drag` says
     * what. */
    TB_GUI_EVENT_DRAG_ENTER,
    /** Something dragged moved over it; given to its ancestors too. */
    TB_GUI_EVENT_DRAG_MOTION,
    TB_GUI_EVENT_DRAG_LEAVE, /**< What was dragged over it left it, or the drag ended. */
    /** Something dragged was let go over it; given to its ancestors too,
     * until a kind uses it or a binding accepts it (tb_gui_accept_event()). */
    TB_GUI_EVENT_DROP,
    /** For the widget a drag began on: the drag is over. `dropped` says
     * whether a widget took it. */
    TB_GUI_EVENT_DRAG_END,
    TB_GUI_EVENT_COUNT /**< How many there are; not a kind. */
} tb_gui_event_kind;

/** @brief What is dragged from one widget to another: see tb_widget_drag(). */
typedef struct tb_gui_drag
{
    tb_widget source; /**< The widget it was dragged from. */
    const char *type; /**< What it is, as the source names it: "actor", "file". Never NULL. */
    const void *data; /**< Its bytes, the GUI's copy; NULL when it has none. */
    size_t size;      /**< How many bytes. */
    const char *text; /**< What is drawn beside the mouse; never NULL. */
    /** It is carried by the keyboard or a gamepad (tb_widget_carry()), not
     * by the mouse: the widget it is over is the one with the focus, and an
     * event's `position` says nothing of where it is. */
    bool carried;
} tb_gui_drag;

/** @brief An event, as callbacks and kinds are given it. */
struct tb_gui_event
{
    tb_gui_event_kind kind;
    tb_widget widget; /**< The widget whose bindings and kind are called. */
    /** The widget it happened to: `widget`, or a descendant of it for an
     * event given to ancestors too. */
    tb_widget target;
    tb_vec2 position;       /**< The mouse, in units of the GUI. */
    tb_vec2 local;          /**< The mouse, in units from `widget`'s top left. */
    tb_mouse_button button; /**< For presses, releases, and clicks: which. */
    tb_vec2 wheel;          /**< For the wheel: notches; positive `y` scrolls up. */
    tb_key key;             /**< For a key. */
    bool repeat;            /**< For a key: the system repeats it, held. */
    uint32_t modifiers;     /**< The #tb_modifier bits held. */
    const char *text;       /**< For text: UTF-8, terminated; borrowed for the call. */
    tb_canvas_rect rect;    /**< For a resize: the widget's new place and size. */
    /** For the events of a drag: what is dragged, borrowed for the call;
     * NULL otherwise. */
    const tb_gui_drag *drag;
    bool dropped; /**< For #TB_GUI_EVENT_DRAG_END: a widget took what was dragged. */
};

/**
 * @brief Call a function when an event happens to a widget, after the
 * functions bound before it and before the widget's kind handles it.
 * Several may be bound to one event.
 * @param widget Any widget.
 * @param kind Which event.
 * @param callback Required.
 * @param user Given to it.
 * @return false for a stale handle.
 */
TB_API bool tb_bind(tb_widget widget, tb_gui_event_kind kind, tb_gui_callback *callback,
                    void *user);

/**
 * @brief Stop calling functions bound to a widget's event.
 * @param widget Any widget; a stale handle removes nothing.
 * @param kind Which event.
 * @param callback The function bound; NULL for every function bound to it.
 * @param user The argument it was bound with; ignored when `callback` is NULL.
 * @return How many bindings were removed.
 */
TB_API size_t tb_unbind(tb_widget widget, tb_gui_event_kind kind, tb_gui_callback *callback,
                        void *user);

/**
 * @brief From a function bound to an event: the event is used, as Tk's
 * `break` and Godot's `accept_event()`. The functions bound after it, the
 * widget's kind, and its ancestors are not given it, and a key used so is
 * not taken as navigation.
 * @param event The event the function was given; required.
 */
TB_API void tb_gui_accept_event(const tb_gui_event *event);

/** @brief Invoke a widget now, as clicking a button does: its #TB_GUI_EVENT_COMMAND
 * bindings, then its kind, which calls its `command`.
 * @param widget Any widget.
 * @return false for a stale handle, or a widget disabled. */
TB_API bool tb_widget_invoke(tb_widget widget);

/* ---------------------------------------------------------------------------
 * Dragging and dropping.
 * ------------------------------------------------------------------------- */

/**
 * @brief Draw the picture of what is dragged, in front of every widget: an
 * item's icon, a card, a file.
 * @param paint Paints over the whole GUI.
 * @param rect Where: the size the drag asked for, beside the mouse, or
 * beside the widget a carried drag is over.
 * @param drag What is dragged.
 * @param user As the drag's description gave it.
 */
typedef void tb_gui_drag_picture(tb_gui_paint *paint, tb_canvas_rect rect, const tb_gui_drag *drag,
                                 void *user);

/** @brief What a drag carries: see tb_widget_drag(). */
typedef struct tb_gui_drag_desc
{
    const char *type; /**< What it is, for the widgets it is dragged over; NULL is "". */
    const void *data; /**< Its bytes, copied; NULL for none. */
    size_t size;      /**< How many bytes. */
    const char *text; /**< Drawn beside the mouse while it is dragged; NULL for nothing. */
    /** Optional: draws a picture of it in place of its text, `picture_size`
     * units large. */
    tb_gui_drag_picture *picture;
    tb_vec2 picture_size; /**< The picture's size, in units. */
    void *user;           /**< Given to `picture`. */
} tb_gui_drag_desc;

/**
 * @brief Begin dragging something from a widget, the primitive of drag and
 * drop: called for a widget that holds the mouse, from a binding to its
 * #TB_GUI_EVENT_PRESS or #TB_GUI_EVENT_MOTION, or from its kind.
 *
 * Until the button comes up, the widget under the mouse is sent
 * #TB_GUI_EVENT_DRAG_ENTER, #TB_GUI_EVENT_DRAG_MOTION as the mouse moves,
 * and #TB_GUI_EVENT_DRAG_LEAVE; the GUI decides nothing about which widgets
 * take what. When the button comes up, the widget under the mouse is sent
 * #TB_GUI_EVENT_DROP, then its ancestors, until one uses it; the source is
 * then sent #TB_GUI_EVENT_DRAG_END, and its release is not a click. Escape
 * ends the drag with nothing dropped, as tb_gui_cancel_drag() does.
 *
 * @param source A widget that holds the mouse.
 * @param desc Required; its type, bytes and text are copied.
 * @return false when the widget does not hold the mouse, or a drag is
 * already under way.
 */
TB_API bool tb_widget_drag(tb_widget source, const tb_gui_drag_desc *desc);

/**
 * @brief Pick something up without the mouse, the primitive of drag and
 * drop by the keyboard and a gamepad: an inventory's item taken with Accept.
 *
 * What is carried is over the widget with the focus. As the focus moves,
 * the widget it leaves is sent #TB_GUI_EVENT_DRAG_LEAVE and the one it comes
 * to #TB_GUI_EVENT_DRAG_ENTER, then #TB_GUI_EVENT_DRAG_MOTION, as under the
 * mouse. Accept (#TB_GUI_NAV_ACCEPT) puts it down: the widget with the focus
 * is sent #TB_GUI_EVENT_DROP, then its ancestors, until one uses it. Back
 * (#TB_GUI_NAV_BACK) ends it with nothing dropped. Either way the source is
 * sent #TB_GUI_EVENT_DRAG_END. While it is carried, Accept and Back are the
 * drag's, and reach no widget.
 *
 * @param source The widget it is taken from; any widget alive.
 * @param desc Required; copied, as tb_widget_drag() copies it.
 * @return false for a stale handle, or when a drag is already under way.
 */
TB_API bool tb_widget_carry(tb_widget source, const tb_gui_drag_desc *desc);

/** @brief What is being dragged; NULL when nothing is. Borrowed until the
 * drag ends.
 * @param gui Required.
 * @return The drag, the GUI's, borrowed until the drag ends; NULL when nothing is dragged. */
TB_API const tb_gui_drag *tb_gui_dragging(const tb_gui *gui);

/** @brief End the drag under way with nothing dropped.
 * @param gui Required; with no drag under way, nothing is done. */
TB_API void tb_gui_cancel_drag(tb_gui *gui);

/** @brief How far the mouse moves from a press, in units, before a drag
 * source's drag begins. */
#define TB_GUI_DRAG_DISTANCE 4.0f

/**
 * @brief Make a widget a drag source, the productivity layer of drag and
 * drop: a press of the left button on it, moved #TB_GUI_DRAG_DISTANCE
 * units, begins a drag of what `desc` describes (tb_widget_drag()). A
 * widget is the source of one thing; setting it again replaces it.
 * @param widget Any widget.
 * @param desc What it drags, copied; NULL makes it no source.
 * @return false for a stale handle.
 */
TB_API bool tb_drag_source(tb_widget widget, const tb_gui_drag_desc *desc);

/* ---------------------------------------------------------------------------
 * Roles: what a widget is, to something that cannot see it.
 * ------------------------------------------------------------------------- */

/**
 * @brief What a widget is, whatever it looks like: what a screen reader
 * says of it, and what a test finds it by. Each kind has one
 * (tb_widget_class::role), and a widget may be given another
 * (tb_widget_set_role()).
 */
typedef enum tb_gui_role
{
    TB_GUI_ROLE_NONE,         /**< Nothing of its own: a frame that only arranges. Zero. */
    TB_GUI_ROLE_GROUP,        /**< Widgets that belong together, under a name. */
    TB_GUI_ROLE_LABEL,        /**< Text that is read. */
    TB_GUI_ROLE_BUTTON,       /**< Pressed, to do something. */
    TB_GUI_ROLE_CHECK_BOX,    /**< On or off. */
    TB_GUI_ROLE_RADIO_BUTTON, /**< One of several. */
    TB_GUI_ROLE_SWITCH,       /**< On or off, at once. */
    TB_GUI_ROLE_TEXT_FIELD,   /**< Text that is typed. */
    TB_GUI_ROLE_SPIN_BOX,     /**< A number stepped or typed. */
    TB_GUI_ROLE_SLIDER,       /**< A number dragged. */
    TB_GUI_ROLE_PROGRESS,     /**< How far along something is. */
    TB_GUI_ROLE_COMBO_BOX,    /**< One of a list that drops down. */
    TB_GUI_ROLE_LIST,         /**< Rows chosen from. */
    TB_GUI_ROLE_TREE,         /**< Rows in a hierarchy. */
    TB_GUI_ROLE_TABLE,        /**< Rows of cells under headings. */
    TB_GUI_ROLE_GRID,         /**< Items in cells that wrap: an icon grid. */
    TB_GUI_ROLE_TAB_LIST,     /**< Tabs over pages. */
    TB_GUI_ROLE_MENU,         /**< Items chosen from, shown over the window. */
    TB_GUI_ROLE_MENU_BAR,     /**< The titles of a window's menus. */
    TB_GUI_ROLE_TOOL_BAR,     /**< A window's tools. */
    TB_GUI_ROLE_STATUS_BAR,   /**< What a window says of itself, along its bottom. */
    TB_GUI_ROLE_SCROLL_BAR,   /**< The part of something that is seen. */
    TB_GUI_ROLE_SCROLL_AREA,  /**< What is seen through, and scrolled. */
    TB_GUI_ROLE_SPLITTER,     /**< Panes whose room is shared out by dragging. */
    TB_GUI_ROLE_SEPARATOR,    /**< A line between groups. */
    TB_GUI_ROLE_IMAGE,        /**< A picture. */
    TB_GUI_ROLE_CANVAS,       /**< What an application draws itself: a viewport, a graph. */
    TB_GUI_ROLE_DIALOG,       /**< A window over the window, to be answered. */
    TB_GUI_ROLE_TOOLTIP,      /**< A widget's description, shown beside it. */
    TB_GUI_ROLE_DISCLOSURE,   /**< A heading that shows and hides what is under it. */
    TB_GUI_ROLE_COLOR_WELL,   /**< A color, chosen. */
    TB_GUI_ROLE_DOCK,         /**< Panels their user arranges. */
    TB_GUI_ROLE_COUNT
} tb_gui_role;

/** @brief Name a role: "button", "text_field".
 * @param role Any value; #TB_GUI_ROLE_NONE is "none".
 * @return A string with static storage duration; "unknown" for a value that is no role. Never
 * NULL.
 * @par Threading Thread-safe. */
TB_API const char *tb_gui_role_name(tb_gui_role role);

/* ---------------------------------------------------------------------------
 * Kinds of widgets.
 * ------------------------------------------------------------------------- */

/** @brief How a widget takes the mouse, after Godot's `mouse_filter`. */
typedef enum tb_gui_mouse_filter
{
    /** It takes the mouse's events, and keeps them from the game. */
    TB_GUI_MOUSE_STOP,
    /** It takes the mouse's events, but leaves the mouse to the game: a
     * frame that only lays others out. */
    TB_GUI_MOUSE_PASS,
    /** The mouse finds what is under it, never it; its children are found. */
    TB_GUI_MOUSE_IGNORE
} tb_gui_mouse_filter;

/** @brief What a kind of widget does. */
typedef enum tb_widget_class_flags
{
    /** Tab gives it the focus. */
    TB_WIDGET_CLASS_FOCUSABLE = 1u << 0,
    /** A press of the left button gives it the focus: a field to type in. */
    TB_WIDGET_CLASS_FOCUS_ON_CLICK = 1u << 1,
    /** It keeps the keys of navigation only while it is engaged: a field
     * to type in, or a list. Focus moved to it by navigation leaves it
     * unengaged, and its arrows move the focus on; Accept engages it, and
     * Back lets it go. See tb_widget_engaged(). */
    TB_WIDGET_CLASS_ENGAGES = 1u << 2,
    /** It takes the focus on a click and is not typed in: a list, a tree,
     * a canvas, a 3D surface. A key without Control, Alt or Command that
     * it does not use is then a menu's accelerator, as "Del" or "F" is in
     * a tool; a kind without this keeps such keys from the menus, as a
     * field being typed in must. */
    TB_WIDGET_CLASS_NOT_TYPED = 1u << 3,
    /** Tab is its own key, not the next widget's: a REPL completes a word
     * with it, as a text box that keeps tabs types one. Shift with Tab
     * still moves the focus back, so the keyboard is never held there. */
    TB_WIDGET_CLASS_TAKES_TAB = 1u << 4
} tb_widget_class_flags;

/** @brief Space between a widget's edges and the grid of its children, in units. */
typedef struct tb_gui_edges
{
    float left;
    float top;
    float right;
    float bottom;
} tb_gui_edges;

/** @brief Where a kind that scrolls shows its children: see
 * tb_widget_class::viewport. */
typedef struct tb_gui_viewport
{
    /** What of its children is seen, in units of the GUI: its rectangle
     * less its insets, and less its scroll bars. */
    tb_canvas_rect clip;
    /** The size of the space its children's grid is laid out in, in units:
     * at least the clip's size along an axis it scrolls along. */
    tb_vec2 content;
} tb_gui_viewport;

/**
 * @brief A kind of widget: a class, whose functions the GUI calls for each
 * widget of it, with the widget's data. Every function may be NULL.
 *
 * A widget's natural size is the larger of what its kind measures and what
 * the grid of its children wants, with its insets around it; its parent's
 * grid gives it a place from that. A kind with a `viewport` is as large as
 * it measures, with its insets: the grid of its children is laid out in
 * the space the viewport gives it, and scrolled within it.
 */
struct tb_widget_class
{
    const char *name; /**< Unique among those a GUI registers: "button". */
    size_t data_size; /**< Bytes of data each widget of it has, zeroed when it is made. */
    const tb_gui_property *properties; /**< Its properties, besides the common ones. */
    size_t property_count;
    uint32_t flags;                   /**< #tb_widget_class_flags. */
    tb_gui_mouse_filter mouse_filter; /**< Its widgets' filter when they are made. */
    /** What its widgets are (tb_widget_role()); #TB_GUI_ROLE_NONE for a
     * kind that only arranges, or says nothing. */
    tb_gui_role role;
    /** Give a widget made its first values. */
    void (*init)(tb_widget widget, void *data);
    /** Release what a widget's data holds, besides its text properties,
     * which the GUI releases. */
    void (*destroy)(tb_widget widget, void *data);
    /** The size its content wants, in units, without its insets. Asked
     * when the widget, or a widget in it, changed, and kept until then
     * (tb_widget_request_layout()). */
    tb_vec2 (*measure)(tb_widget widget, const void *data);
    /** The space between its edges and its children's grid. */
    tb_gui_edges (*insets)(tb_widget widget, const void *data);
    /** It was given a place and size, before its children were: when it
     * was laid out again, and when it was moved with a widget around it,
     * as scrolling moves widgets. */
    void (*arrange)(tb_widget widget, void *data, tb_canvas_rect rect);
    /** Draw it, under its children (tb_gui_paint_fill()). */
    void (*draw)(tb_widget widget, const void *data, tb_gui_paint *paint);
    /** Handle an event, after its bindings. Returns true when it has used
     * it: a key or the wheel is then not given to its ancestors. */
    bool (*event)(tb_widget widget, void *data, const tb_gui_event *event);
    /** For a kind whose children scroll: given its rectangle less its
     * insets, where its children are seen and the size their grid is laid
     * out in, after arrange(). Its children are placed in that space moved
     * by its scroll offset (tb_widget_scroll_to()), and drawn and found by
     * the mouse only within the clip. NULL lays them out in the rectangle
     * less the insets. */
    tb_gui_viewport (*viewport)(tb_widget widget, void *data, tb_canvas_rect inner);
    /** What it draws by: its style class, states, and elements. NULL draws
     * by the root class "." alone. */
    const tb_widget_style_desc *style;
    /** For a kind whose widgets hold what no property of it expresses, set
     * by functions (a menu's items, a tree's): what a widget holds now, a
     * short phrase such as "menu items", or NULL when it holds none. Layout
     * files cannot hold it yet, and saving such a widget fails rather than
     * drop it (tb_gui_save()). NULL for a kind whose properties say all. */
    const char *(*unsaved)(tb_widget widget, const void *data);
    /** A layout file built it, and its children: take from them what they
     * hold for it, as a notebook makes its children its tabs. NULL for a
     * kind that needs nothing. */
    void (*loaded)(tb_widget widget, void *data);
};

/**
 * @brief Register a kind, so that it is found by its name: by layout
 * files, and the editor. The engine's are registered when a GUI is made.
 * @param gui Required.
 * @param kind Required; borrowed until the GUI is destroyed or the kind is
 * taken out (tb_gui_unregister_class()).
 * @return false when another of its name is registered.
 */
TB_API bool tb_gui_register_class(tb_gui *gui, const tb_widget_class *kind);

/** @brief A registered kind, by name.
 * @param gui Required.
 * @param name Required.
 * @return The kind as it was registered: its registrant's, valid while it stays registered. NULL
 * when none is registered by that name. */
TB_API const tb_widget_class *tb_gui_find_class(const tb_gui *gui, const char *name);

/** @brief How many kinds are registered.
 * @param gui Required.
 * @return The count. */
TB_API size_t tb_gui_class_count(const tb_gui *gui);

/** @brief A registered kind, by index, in the order registered.
 * @param gui Required.
 * @param index Which, from 0.
 * @return The kind as it was registered: its registrant's, valid while it stays registered. NULL
 * past the end. */
TB_API const tb_widget_class *tb_gui_class_at(const tb_gui *gui, size_t index);

/** @brief What taking an entry out of a GUI's registries came to
 * (tb_gui_unregister_class(), tb_gui_unregister_look()). */
typedef enum tb_gui_registry_result
{
    TB_GUI_REGISTRY_OK,        /**< Taken out. */
    TB_GUI_REGISTRY_NOT_FOUND, /**< None is registered by the name. */
    /** The GUI still uses it: widgets of the kind exist, or the GUI is
     * drawn by the look. Nothing was changed. */
    TB_GUI_REGISTRY_IN_USE
} tb_gui_registry_result;

/** @brief Name a result, for a message: "in use"; "unknown result" for
 * another value. Static.
 * @param result Any value.
 * @return A string with static storage duration; "unknown result" for a value that is no result.
 * Never NULL.
 * @par Threading Thread-safe. */
TB_API const char *tb_gui_registry_result_name(tb_gui_registry_result result);

/**
 * @brief How many widgets of a kind the GUI holds, registered or not: what
 * must be 0 before the kind's code and data may go, as a native module's do
 * when it is unloaded. A primitive: it counts, and decides nothing.
 *
 * A widget destroyed while events are being given is counted until they
 * end, since its kind's `destroy` is called then.
 * @param gui Required. @param kind Required; compared by its address.
 * @return The count; 0 when the GUI holds none.
 */
TB_API size_t tb_gui_class_widget_count(const tb_gui *gui, const tb_widget_class *kind);

/**
 * @brief Take a kind out of the registry, so that the GUI no longer holds
 * its address: what tb_gui_register_class() gave is taken back. A
 * primitive, which destroys no widget and chooses nothing.
 *
 * A kind is refused while a widget of it exists
 * (tb_gui_class_widget_count()): the GUI calls a kind's functions for each
 * of its widgets, so they must go first, and whoever made them destroys
 * them. One of the engine's kinds may be taken out too; layout files then
 * no longer find it by name, and widgets are still made of it by its
 * address.
 * @param gui Required. @param name Required; the kind's name.
 * @return #TB_GUI_REGISTRY_OK, after which the kind is borrowed no more;
 * #TB_GUI_REGISTRY_NOT_FOUND when none is registered by the name; or
 * #TB_GUI_REGISTRY_IN_USE, with the registry unchanged.
 */
TB_API tb_gui_registry_result tb_gui_unregister_class(tb_gui *gui, const char *name);

/** @brief The engine's kinds.
 * @return The kind, with static storage duration; never NULL.
 * @par Threading Thread-safe. */
TB_API const tb_widget_class *tb_frame_class(void);
/** @brief See tb_frame_class().
 * @return The kind, with static storage duration; never NULL.
 * @par Threading Thread-safe. */
TB_API const tb_widget_class *tb_label_class(void);
/** @brief See tb_frame_class().
 * @return The kind, with static storage duration; never NULL.
 * @par Threading Thread-safe. */
TB_API const tb_widget_class *tb_button_class(void);

/* ---------------------------------------------------------------------------
 * Widgets.
 * ------------------------------------------------------------------------- */

/**
 * @brief Make a widget of a kind, the last child of another. It is not
 * shown until it is placed in its parent's grid (tb_grid()).
 * @param parent A widget alive.
 * @param kind Required; outlives the widget.
 * @return The widget; none when `parent` is stale.
 */
TB_API tb_widget tb_widget_create(tb_widget parent, const tb_widget_class *kind);

/**
 * @brief Destroy a widget and its children, its children first. Their
 * handles go stale at once. The root is never destroyed: it is emptied.
 * @param widget Any widget; a stale handle does nothing.
 */
TB_API void tb_widget_destroy(tb_widget widget);

/** @brief Whether a handle is of a widget alive.
 * @param widget Any handle of a GUI that lives, or no widget.
 * @return false for a stale handle, and for no widget. */
TB_API bool tb_widget_alive(tb_widget widget);

/** @brief Whether two handles are of one widget.
 * @param a Any handle.
 * @param b Any handle.
 * @return true when their GUI, index and generation are the same, whether the widget is alive or
 * not.
 * @par Threading Thread-safe. */
TB_API bool tb_widget_equal(tb_widget a, tb_widget b);

/** @brief A widget's parent; none for the root.
 * @param widget Any widget.
 * @return The parent, the GUI's: stale once it is destroyed. None for the root, or for a stale
 * handle. */
TB_API tb_widget tb_widget_parent(tb_widget widget);

/** @brief A widget's first child, the first made; none when it has none.
 * @param widget Any widget.
 * @return The first child, the GUI's: stale once it is destroyed. None when it has none, or for a
 * stale handle. */
TB_API tb_widget tb_widget_first_child(tb_widget widget);

/** @brief The child of its parent after it; none for the last.
 * @param widget Any widget.
 * @return The next child of its parent, the GUI's: stale once it is destroyed. None for the last
 * child, the root, or a stale handle. */
TB_API tb_widget tb_widget_next_sibling(tb_widget widget);

/** @brief How many children a widget has.
 * @param widget Any widget.
 * @return The count; 0 for a stale handle. */
TB_API size_t tb_widget_child_count(tb_widget widget);

/** @brief A widget's kind.
 * @param widget Any widget.
 * @return The kind it was made of (tb_widget_create()), borrowed: its maker keeps it for as long
 * as the widget lives. NULL for a stale handle. */
TB_API const tb_widget_class *tb_widget_class_of(tb_widget widget);

/** @brief A widget's data, of its kind's size: for a kind's own functions.
 * @param widget Any widget.
 * @return Valid while the widget is alive; NULL for a stale handle or a kind
 * of no data. */
TB_API void *tb_widget_data(tb_widget widget);

/** @brief Where a widget is and how large, in units of the GUI, as the last
 * layout placed it; zero when it is not shown.
 * @param widget Any widget.
 * @return The rectangle, by value; zero for a stale handle, as for a widget not shown. */
TB_API tb_canvas_rect tb_widget_rect(tb_widget widget);

/** @brief The size a widget wants, its insets included, as the last layout
 * measured it.
 * @param widget Any widget.
 * @return The width in `x` and the height in `y`, in units of the GUI; zero for a stale handle. */
TB_API tb_vec2 tb_widget_natural_size(tb_widget widget);

/**
 * @brief Lay a widget out again at the next update: measure it, and place
 * it and what is in it, with the widgets it then moves.
 *
 * Layout is kept: a widget is measured when it changed, not every update.
 * The GUI knows of a property with #TB_GUI_PROPERTY_LAYOUT set, of a cell,
 * of a track, and of a widget made, shown or destroyed. A kind whose size
 * or whose children's places depend on anything else, its own data changed
 * by a function of its own, calls this when that changes.
 *
 * @param widget Any widget.
 * @return false for a stale handle.
 */
TB_API bool tb_widget_request_layout(tb_widget widget);

/** @brief What a widget is doing now, for drawing it. */
typedef enum tb_widget_state_flags
{
    TB_WIDGET_HOVERED = 1u << 0,  /**< The mouse is over it. */
    TB_WIDGET_PRESSED = 1u << 1,  /**< A button went down on it and is held. */
    TB_WIDGET_FOCUSED = 1u << 2,  /**< It has the keyboard's focus. */
    TB_WIDGET_DISABLED = 1u << 3, /**< It, or an ancestor, is disabled. */
    /** It has the focus, and the focus is shown: the keyboard or a gamepad
     * moved it last, not the mouse, as CSS's `:focus-visible`. Draw the
     * focus ring by this. */
    TB_WIDGET_FOCUS_VISIBLE = 1u << 4,
    /** It has the focus, and is engaged: see tb_widget_engaged(). */
    TB_WIDGET_ENGAGED = 1u << 5,
    /** Chosen: a check button ticked, a tab or a row chosen. Never given by
     * tb_widget_state(); kinds add it when they ask for a style
     * (tb_style_in()). */
    TB_WIDGET_SELECTED = 1u << 6
} tb_widget_state_flags;

/** @brief What a widget is doing: #tb_widget_state_flags.
 * @param widget Any widget.
 * @return The flags; #TB_WIDGET_DISABLED alone for a widget disabled itself or by an ancestor,
 * whether it is shown or not; 0 for a stale handle. Being shown is separate, as Godot's `visible`
 * and `disabled` are: a widget not shown reports its flags as one shown does
 * (tb_widget_visible() says whether it is to be shown). */
TB_API uint32_t tb_widget_state(tb_widget widget);

/** @brief Set a widget's text: its `text` property.
 * @param widget Any widget.
 * @param text Required;
 * copied. @return false when it has none, or the handle is stale. */
TB_API bool tb_widget_set_text(tb_widget widget, const char *text);

/** @brief A widget's text.
 * @param widget Any widget; a stale handle gives empty text.
 * @return Borrowed until it is set again; empty
 * when it has none. */
TB_API tb_text tb_widget_text(tb_widget widget);

/** @brief Enable a widget or disable it: a disabled widget, and every
 * widget in it, takes no events, no focus, and is drawn dimmed.
 * @param widget Any widget; a stale handle does nothing.
 * @param enabled false to disable it. */
TB_API void tb_widget_set_enabled(tb_widget widget, bool enabled);

/** @brief Whether a widget is enabled itself, its ancestors aside.
 * @param widget Any widget.
 * @return false for a widget disabled itself, and for a stale handle. */
TB_API bool tb_widget_enabled(tb_widget widget);

/** @brief Show a widget or hide it: a hidden widget, and every widget in
 * it, is neither drawn, found by the mouse, nor given space by the grid.
 * @param widget Any widget; a stale handle does nothing.
 * @param visible false to hide it. */
TB_API void tb_widget_set_visible(tb_widget widget, bool visible);

/** @brief Whether a widget is visible itself, its ancestors aside.
 * @param widget Any widget.
 * @return false for a widget hidden itself, and for a stale handle. */
TB_API bool tb_widget_visible(tb_widget widget);

/** @brief Name a widget's style, for themes' style classes.
 * @param widget Any widget; a stale handle does nothing.
 * @param style Required; copied; "" for none. */
TB_API void tb_widget_set_style(tb_widget widget, const char *style);

/** @brief A widget's style.
 * @param widget Any widget; a stale handle gives empty text.
 * @return Borrowed until it is set again. */
TB_API tb_text tb_widget_style(tb_widget widget);

/** @brief Name a widget, for finding it by path.
 * @param widget Any widget; a stale handle does nothing.
 * @param name Required; copied. */
TB_API void tb_widget_set_name(tb_widget widget, const char *name);

/** @brief A widget's name.
 * @param widget Any widget; a stale handle gives empty text.
 * @return Borrowed until it is set again. */
TB_API tb_text tb_widget_name(tb_widget widget);

/** @brief Choose the cursor shown over a widget and the widgets in it that
 * choose none. #TB_CURSOR_COUNT chooses none: its parent's.
 * @param widget Any widget; a stale handle does nothing.
 * @param cursor A shape, or #TB_CURSOR_COUNT for none; any other value changes nothing. */
TB_API void tb_widget_set_cursor(tb_widget widget, tb_cursor cursor);

/** @brief Choose how a widget takes the mouse.
 * @param widget Any widget; a stale handle does nothing.
 * @param filter How; a value that is not a #tb_gui_mouse_filter is ignored. */
TB_API void tb_widget_set_mouse_filter(tb_widget widget, tb_gui_mouse_filter filter);

/**
 * @brief Give a widget the keyboard's focus. One made visible a moment ago
 * takes it at once: the widgets are placed first when they need to be.
 * @param widget Any widget.
 * @return false, changing nothing, when it is stale, its kind takes no
 * focus, or it is hidden, disabled, or behind a modal widget.
 */
TB_API bool tb_widget_focus(tb_widget widget);

/** @brief Take the focus from whichever widget has it.
 * @param gui Required. */
TB_API void tb_gui_clear_focus(tb_gui *gui);

/** @brief Move the focus as Tab does: to the next widget that takes it, in
 * the order of the tree, around from the last to the first; or the one
 * before. Within the modal widget in front, when one is shown.
 * @param gui Required.
 * @param backward true for the one before, as Shift+Tab; false for the next, as Tab. */
TB_API void tb_gui_focus_next(tb_gui *gui, bool backward);

/**
 * @brief Show a widget modally: in front of every other, on a layer above
 * them, over a shade, and alone in taking input until tb_widget_end_modal(),
 * or until it is hidden or destroyed. Modal widgets stack; the last shown
 * is in front. The focus leaves widgets behind it.
 * @param widget Any widget but the root.
 * @return false for a stale handle or the root.
 */
TB_API bool tb_widget_show_modal(tb_widget widget);

/** @brief End a widget's being modal; the widget stays.
 * @param widget The modal widget; a stale handle, or a widget that is not modal, does nothing. */
TB_API void tb_widget_end_modal(tb_widget widget);

/* ---------------------------------------------------------------------------
 * Navigation: the focus moved by the keyboard and a gamepad.
 * ------------------------------------------------------------------------- */

/**
 * @brief What a player asks of a menu with the keys or a gamepad, after
 * Godot's `ui_*` actions and Unreal's navigation: a direction, Accept,
 * Back, the next or previous widget, and the next or previous tab.
 *
 * Keys become actions through the GUI's key map (tb_gui_map_key()); a game
 * feeds a gamepad's (tb_gui_feed_navigation()): the d-pad and the left
 * stick for the directions, A or Cross for Accept, B or Circle for Back,
 * and the shoulder buttons for the tabs.
 *
 * An action is first given to the widget with the focus as the key it
 * stands for (Up, Down, Left, Right, Enter, Escape, Tab, Shift+Tab,
 * Control+Tab, Control+Shift+Tab), then to its ancestors, as a key is, so
 * that a kind that uses the arrows itself, as a slider does, uses a
 * gamepad's too. What no kind uses is then done by the GUI:
 *
 * - a direction moves the focus to the widget's neighbour on that side, or
 *   else the nearest widget that way (tb_gui_focus_direction());
 * - Accept invokes the widget with the focus (tb_widget_invoke()), unless
 *   its kind engages (#TB_WIDGET_CLASS_ENGAGES), which Accept engages
 *   before it is given anything;
 * - Back lets go of the widget engaged; or else closes the popup in front;
 *   or else is sent as #TB_GUI_EVENT_BACK; or else hides the modal widget
 *   in front;
 * - the next and previous widget move the focus as Tab does.
 *
 * With nothing focused, a direction or Accept gives the focus to the
 * default (tb_widget_focus_default()).
 */
typedef enum tb_gui_nav
{
    TB_GUI_NAV_NONE,         /**< No action: a key not mapped. */
    TB_GUI_NAV_UP,           /**< Up: the arrow, the d-pad, the left stick. */
    TB_GUI_NAV_DOWN,         /**< Down. */
    TB_GUI_NAV_LEFT,         /**< Left. */
    TB_GUI_NAV_RIGHT,        /**< Right. */
    TB_GUI_NAV_ACCEPT,       /**< Enter, Space; A or Cross. */
    TB_GUI_NAV_BACK,         /**< Escape; B or Circle. */
    TB_GUI_NAV_NEXT,         /**< Tab: the next widget in the order of the tree. */
    TB_GUI_NAV_PREVIOUS,     /**< Shift+Tab. */
    TB_GUI_NAV_TAB_NEXT,     /**< A notebook's next tab: Control+Tab; the right shoulder. */
    TB_GUI_NAV_TAB_PREVIOUS, /**< Its previous tab: Control+Shift+Tab; the left shoulder. */
    TB_GUI_NAV_PAGE_UP,      /**< A page up: Page Up; the left trigger. */
    TB_GUI_NAV_PAGE_DOWN,    /**< A page down: Page Down; the right trigger. */
    TB_GUI_NAV_COUNT         /**< How many there are; not an action. */
} tb_gui_nav;

/** @brief The axes along which a container's navigation wraps around: its
 * `focus_wrap` property. */
typedef enum tb_gui_focus_wrap
{
    TB_GUI_WRAP_HORIZONTAL = 1u << 0, /**< Left from its first goes to its last, and back. */
    TB_GUI_WRAP_VERTICAL = 1u << 1    /**< Up from its top goes to its bottom, and back. */
} tb_gui_focus_wrap;

/**
 * @brief Give the GUI an action from a gamepad, or from anything else that
 * is not a key, to be handled by the next tb_gui_update() in its order
 * among the window events fed. A game repeats a direction held, as a key
 * repeats.
 * @param gui Required.
 * @param action Any but #TB_GUI_NAV_NONE and #TB_GUI_NAV_COUNT, which are
 * ignored.
 */
TB_API void tb_gui_feed_navigation(tb_gui *gui, tb_gui_nav action);

/**
 * @brief Map a key, with exactly the modifiers held, to an action, in place
 * of what it was mapped to: the keys a player rebinds. A GUI starts with
 * the arrows for the directions, Enter and Space for Accept, Escape for
 * Back, Tab and Shift+Tab for the next and previous widget, and
 * Control+Tab, Control+Page Down and their Shift and Page Up for the tabs.
 * @param gui Required.
 * @param key Any key but #TB_KEY_UNKNOWN.
 * @param modifiers #tb_modifier bits; a key with others held is another key.
 * @param action #TB_GUI_NAV_NONE unmaps the key.
 * @return false, changing nothing, for a key or action out of range, for #TB_KEY_UNKNOWN, or for
 * modifiers with bits that are not #tb_modifier's. Unknown bits are refused here and ignored by
 * tb_gui_key_action() on purpose: a mapping comes from the caller's configuration, where an
 * unknown bit is a mistake to report, and a key pressed comes from a device, which may hold bits
 * no mapping names.
 */
TB_API bool tb_gui_map_key(tb_gui *gui, tb_key key, uint32_t modifiers, tb_gui_nav action);

/** @brief The action a key with exactly some modifiers is mapped to;
 * #TB_GUI_NAV_NONE for none.
 * @param gui Required.
 * @param key Any key.
 * @param modifiers #tb_modifier bits; other bits are ignored, since a key comes from a device,
 * which may report modifiers no mapping can name (tb_gui_map_key() refuses them, since a mapping
 * comes from configuration).
 * @return The action; #TB_GUI_NAV_NONE for a key that is not mapped. */
TB_API tb_gui_nav tb_gui_key_action(const tb_gui *gui, tb_key key, uint32_t modifiers);

/** @brief Map the keys as a GUI starts: see tb_gui_map_key().
 * @param gui Required. */
TB_API void tb_gui_reset_key_map(tb_gui *gui);

/** @brief The seconds a direction is held before it repeats, by default. */
#define TB_GUI_REPEAT_DELAY 0.4

/** @brief The seconds between a held direction's repeats, by default. */
#define TB_GUI_REPEAT_INTERVAL 0.1

/** @brief Notches of the wheel a second that `ui_scroll` at its full value
 * scrolls the widget with the focus. */
#define TB_GUI_SCROLL_NOTCHES_PER_SECOND 6.0

/** @brief How the GUI navigates by a player's `ui` actions. Zero-initialize
 * it, then set the player. */
typedef struct tb_gui_input_desc
{
    /** The player whose actions the GUI follows; required. Its input must
     * outlive the GUI's use of it: the GUI binds callbacks to its actions. */
    struct tb_input_player *player;
    /**
     * The #tb_input_key_class bits of the keys whose actions the GUI takes;
     * 0 for gamepads and touch. The keyboard and the mouse reach the GUI as
     * window events (tb_gui_feed_event()), with their repeats, their
     * modifiers and their order among the text typed, so their actions are
     * left out by default and not taken twice.
     */
    uint32_t classes;
    double
        repeat_delay; /**< Seconds before a held direction repeats; 0 for #TB_GUI_REPEAT_DELAY. */
    double repeat_interval; /**< Seconds between repeats; 0 for #TB_GUI_REPEAT_INTERVAL. */
} tb_gui_input_desc;

/**
 * @brief Navigate by a player's `ui` actions (tb_input_load_ui()), as Godot's
 * interface does by its `ui_*` actions, in place of the actions a game feeds
 * by hand, which it still may.
 *
 * The GUI binds callbacks to the actions of the player's input named
 * `ui_up`, `ui_down`, `ui_left`, `ui_right`, `ui_accept`, `ui_back`,
 * `ui_tab_next`, `ui_tab_previous`, `ui_page_up` and `ui_page_down`, and
 * feeds each, once triggered by a key of `classes`, as tb_gui_feed_navigation()
 * does, so that the next tb_gui_update() handles it; a direction held
 * repeats after `repeat_delay`, every `repeat_interval`, counted in the
 * input's ticks. `ui_scroll` scrolls the widget with the focus, as the wheel
 * does the one under the mouse. `ui_menu` is the game's: pause, or Start.
 *
 * The keyboard's keys of navigation follow the player's bindings of the
 * `ui` context: the key map's Up, Down, Left, Right, Enter, Space and Escape
 * without modifiers give way to the keyboard keys the player has bound to
 * those actions, read again at every update, so that rebinding them in a
 * Controls menu rebinds the menus. Tab and the keys with modifiers stay as
 * mapped. While the input listens for a key to bind (tb_input_listen()),
 * the GUI takes no keys, buttons or text, so that the key pressed to bind
 * does not also act in the menu.
 *
 * @param gui Required.
 * @param desc How; NULL to stop, unbinding the callbacks and mapping the
 * keys as before. Called again, in place of the last.
 */
TB_API void tb_gui_use_input(tb_gui *gui, const tb_gui_input_desc *desc);

/** @brief Unmap every key: the GUI then navigates only by the actions fed.
 * @param gui Required. */
TB_API void tb_gui_clear_key_map(tb_gui *gui);

/**
 * @brief Move the focus as a direction does, now: to the focused widget's
 * neighbour on that side when it has one that takes the focus, or else to
 * the nearest widget that takes the focus that way, by geometry, as Godot
 * and Unreal choose it:
 *
 * - a widget is a candidate when it lies wholly past the focused widget's
 *   edge on that side, within the popup or modal widget it is in, or the
 *   GUI (Godot's rule);
 * - a candidate in line with it, overlapping it across the direction, wins
 *   over any that is not (Unreal's swept band);
 * - among those, the nearest wins, by the shortest distance between the
 *   two rectangles (Godot's), and a tie goes to the first in the order of
 *   the tree;
 * - when the nearest ancestor that wraps along that axis (`focus_wrap`)
 *   has no candidate inside it, the search goes around: from its far
 *   edge, among its own widgets.
 *
 * A widget that holds widgets that take the focus, as a notebook does its
 * pages, is placed by its part outside them, its tabs. With nothing focused
 * the focus goes to the default (tb_widget_focus_default()).
 * @param gui Required.
 * @param direction #TB_GUI_NAV_UP, _DOWN, _LEFT, or _RIGHT.
 * @return Whether the focus moved.
 */
TB_API bool tb_gui_focus_direction(tb_gui *gui, tb_gui_nav direction);

/**
 * @brief Name the widget the focus goes to from one, on a side, instead of
 * the nearest by geometry: Godot's `focus_neighbor_*` and `focus_next`,
 * Unreal's explicit navigation. A neighbour hidden, disabled, or stale is
 * passed over, and the geometry decides.
 *
 * The same neighbours are the common properties `focus_up`, `focus_down`,
 * `focus_left`, `focus_right`, `focus_next`, and `focus_previous`, as text:
 * a widget's path (tb_widget_find()), looked up from the widget's parent,
 * then from each ancestor up to the root, the nearest that has it; so a
 * layout file names them. The last given wins, by handle or by path. A
 * neighbour given by handle reads as its path from the root
 * (tb_widget_path()), and so is saved; as none when it has no path.
 * @param widget Any widget.
 * @param side #TB_GUI_NAV_UP, _DOWN, _LEFT, _RIGHT; or _NEXT and
 * _PREVIOUS, for Tab and Shift+Tab.
 * @param neighbor The widget; none to forget the side's.
 * @return false for a stale handle, or another side.
 */
TB_API bool tb_widget_set_focus_neighbor(tb_widget widget, tb_gui_nav side, tb_widget neighbor);

/** @brief A widget's neighbour on a side, as set; none when it has none or
 * it is stale.
 * @param widget Any widget.
 * @param side As tb_widget_set_focus_neighbor(); another side gives none.
 * @return The neighbour, its own parent's: stale once it or an ancestor of it is destroyed
 * (tb_widget_destroy()). None when the widget has none on that side, the neighbour given by handle
 * is stale, a path finds no widget, or `widget` is stale. */
TB_API tb_widget tb_widget_focus_neighbor(tb_widget widget, tb_gui_nav side);

/**
 * @brief Give the focus to a screen's first widget: the first in the order
 * of the tree, within a widget, whose `default_focus` property is true and
 * that takes the focus; or else the first that takes the focus. A modal
 * widget shown gives it to its default so, when it has one.
 * @param container Where to look, itself included.
 * @return false, changing nothing, when no widget there takes the focus.
 */
TB_API bool tb_widget_focus_default(tb_widget container);

/**
 * @brief Whether the widget with the focus is engaged: whether it has the
 * keys of navigation to itself, as an entry has the arrows for its caret
 * and a list for its items. Focus given by the mouse, by Tab, or by
 * tb_widget_focus() engages it; focus moved by a direction, or given to a
 * default, does not. A kind of #TB_WIDGET_CLASS_ENGAGES is given none of
 * the keys mapped to actions while it is not engaged: Accept engages it,
 * and any other key it uses, or text typed. Back lets it go.
 * @param widget Any widget.
 * @return false for a widget without the focus.
 */
TB_API bool tb_widget_engaged(tb_widget widget);

/** @brief Engage the widget with the focus, or let it go.
 * @param widget The widget with the focus.
 * @param engaged true to engage it, false to let it go.
 * @return false, changing nothing, for a widget without the focus. */
TB_API bool tb_widget_engage(tb_widget widget, bool engaged);

/** @brief Whether the focus is shown: true once the keyboard or a gamepad
 * navigates, false once a mouse button is pressed (#TB_WIDGET_FOCUS_VISIBLE).
 * @param gui Required.
 * @return Whether the focus is shown. */
TB_API bool tb_gui_focus_visible(const tb_gui *gui);

/** @brief Show the focus, or hide it, until the next input changes it.
 * @param gui Required.
 * @param visible true to show it, false to hide it. */
TB_API void tb_gui_set_focus_visible(tb_gui *gui, bool visible);

/* ---------------------------------------------------------------------------
 * The grid.
 * ------------------------------------------------------------------------- */

/** @brief The edges of its cell a widget is stuck to, Tk's `sticky`. */
typedef enum tb_sticky
{
    TB_STICKY_N = 1u << 0,                       /**< The top. */
    TB_STICKY_S = 1u << 1,                       /**< The bottom. */
    TB_STICKY_E = 1u << 2,                       /**< The right. */
    TB_STICKY_W = 1u << 3,                       /**< The left. */
    TB_STICKY_NS = TB_STICKY_N | TB_STICKY_S,    /**< Stretched down the cell. */
    TB_STICKY_EW = TB_STICKY_E | TB_STICKY_W,    /**< Stretched across it. */
    TB_STICKY_NSEW = TB_STICKY_NS | TB_STICKY_EW /**< Filling it. */
} tb_sticky;

/** @brief A point of a rectangle: its middle, an edge's middle, or a corner,
 * by the compass. */
typedef enum tb_gui_anchor
{
    TB_GUI_ANCHOR_CENTER,
    TB_GUI_ANCHOR_N,
    TB_GUI_ANCHOR_NE,
    TB_GUI_ANCHOR_E,
    TB_GUI_ANCHOR_SE,
    TB_GUI_ANCHOR_S,
    TB_GUI_ANCHOR_SW,
    TB_GUI_ANCHOR_W,
    TB_GUI_ANCHOR_NW
} tb_gui_anchor;

/** @brief Where a widget is in its parent's grid. Zero is the first row's
 * first cell, a cell's size, centered, with no padding. */
typedef struct tb_grid_options
{
    int32_t row;         /**< From 0. */
    int32_t column;      /**< From 0. */
    int32_t row_span;    /**< Rows it spans; 0 is 1. */
    int32_t column_span; /**< Columns it spans; 0 is 1. */
    uint32_t sticky;     /**< #tb_sticky: the edges it is stuck to; none centers it. */
    tb_vec2 padx;        /**< Space outside it on its left (`x`) and right (`y`). */
    tb_vec2 pady;        /**< Space outside it above (`x`) and below (`y`). */
    float ipadx;         /**< Space added inside it on its left and its right. */
    float ipady;         /**< Space added inside it above and below. */
} tb_grid_options;

/**
 * @brief Place a widget in its parent's grid, and show it.
 *
 * Rows and columns are as large as the widgets wholly in them want: each
 * widget's natural size, with its inner padding twice and its outer
 * padding; then a row's or column's pad, and at least its minimum size. A
 * widget spanning several that are too small for it widens them, by their
 * weights, or evenly when none has weight. Rows and columns of a uniform
 * group are then made as large as one another, in proportion to their
 * weights (a weight of 0 counts as 1).
 *
 * When the parent is larger than its grid, the extra is shared out by the
 * weights; when none has weight, the grid is placed by the parent's anchor
 * (tb_grid_anchor()). When it is smaller, the rows and columns of weight
 * give it back by their weights, down to their minimum sizes, and what is
 * still too large is cut off at the right and bottom.
 *
 * In its cell, a widget is its natural size, placed in the middle, unless
 * stuck to edges: to two opposite edges, it is stretched between them.
 * Every edge is placed on a whole pixel, so that cells side by side meet
 * with neither gap nor overlap at any scale.
 *
 * @param widget Any widget but the root.
 * @param options Optional; NULL is zero.
 * @return false, changing nothing, for a stale handle, the root, a row or column below 0 or past
 * INT32_MAX with its span, padding that is negative or not finite, or `sticky` bits that are not
 * #tb_sticky's.
 */
TB_API bool tb_grid(tb_widget widget, const tb_grid_options *options);

/** @brief Take a widget out of its parent's grid: it is hidden, and its
 * options forgotten.
 * @param widget Any widget; a stale handle does nothing. */
TB_API void tb_grid_forget(tb_widget widget);

/** @brief Where a widget is in its parent's grid.
 * @param widget Any widget.
 * @param[out] options Required. @return false when it is not in it. */
TB_API bool tb_grid_info(tb_widget widget, tb_grid_options *options);

/** @brief How a row or column of a grid takes space. Zero takes what its
 * widgets want and no more. */
typedef struct tb_grid_track
{
    float weight;  /**< Its share of extra space, and of space given back; 0 for none. */
    float minsize; /**< The least it is, in units. */
    float pad;     /**< Space added to it when it has a widget, half on each side. */
    /** A uniform group: rows or columns of one name are sized in proportion
     * to their weights. NULL or "" for none; copied. */
    const char *uniform;
} tb_grid_track;

/** @brief Configure a row of a widget's grid; the rows before it, and it,
 * exist from then on, even empty.
 * @param container The widget whose grid it is.
 * @param row From 0; less than INT32_MAX.
 * @param track Required; copied.
 * @return false, changing nothing, for a stale handle, a row of INT32_MAX or more, or a weight,
 * minimum size or pad that is negative or not finite. */
TB_API bool tb_grid_row_configure(tb_widget container, size_t row, const tb_grid_track *track);

/** @brief Configure a column of a widget's grid. As tb_grid_row_configure().
 * @param container The widget whose grid it is.
 * @param column From 0; less than INT32_MAX.
 * @param track Required; copied.
 * @return As tb_grid_row_configure(). */
TB_API bool tb_grid_column_configure(tb_widget container, size_t column,
                                     const tb_grid_track *track);

/** @brief Place a grid within its widget when it has extra space and no
 * weights to give it, Tk's `grid anchor`. #TB_GUI_ANCHOR_NW unless chosen.
 * @param container The widget whose grid it is; a stale handle does nothing.
 * @param anchor Where the grid goes; a value that is not a #tb_gui_anchor is ignored. */
TB_API void tb_grid_anchor(tb_widget container, tb_gui_anchor anchor);

/** @brief How many columns and rows a widget's grid has, as last laid out:
 * those of its widgets and those configured.
 * @param container The widget whose grid it is.
 * @param[out] columns Required; receives how many columns, 0 for a stale handle.
 * @param[out] rows Required; receives how many rows, 0 for a stale handle. */
TB_API void tb_grid_size(tb_widget container, size_t *columns, size_t *rows);

/**
 * @brief The rectangle of cells of a widget's grid, as last laid out, Tk's
 * `grid bbox`: from the cell at `column`, `row` to the cell at `column2`,
 * `row2`, both included, in units of the GUI.
 * @param container The widget whose grid it is.
 * @param column The column of one corner's cell, from 0.
 * @param row That cell's row, from 0.
 * @param column2 The column of the opposite corner's cell; before or after `column`.
 * @param row2 That cell's row; before or after `row`.
 * @param[out] rect Required.
 * @return false when the cells are not in the grid, or the widget is stale or not shown.
 */
TB_API bool tb_grid_bbox(tb_widget container, size_t column, size_t row, size_t column2,
                         size_t row2, tb_canvas_rect *rect);

/** @brief The size a widget's grid wants, in units, its insets not
 * counted, as the last layout measured it: its rows and columns summed. A
 * kind's measure() reads its own, already measured: a kind that scrolls
 * sizes itself from it. Zero for a stale handle.
 * @param container The widget whose grid it is.
 * @return The size, by value; zero for a stale handle. */
TB_API tb_vec2 tb_grid_request(tb_widget container);

/* ---------------------------------------------------------------------------
 * Scrolling.
 * ------------------------------------------------------------------------- */

/** @brief How far a widget of a kind that scrolls (tb_widget_class::viewport)
 * has its children scrolled, in units from their top left, as the last
 * layout kept it within its content. Zero for other widgets.
 * @param widget Any widget.
 * @return The offset, by value; zero for a stale handle or a kind that does not scroll. */
TB_API tb_vec2 tb_widget_scroll_offset(tb_widget widget);

/**
 * @brief Scroll a widget's children: their top left `offset` units above
 * and left of its clip's. Kept, at the next layout, from 0 to as far as
 * the content goes past the clip.
 * @param widget A widget of a kind that scrolls.
 * @param offset Finite; negative is 0.
 * @return false for a stale handle, or a kind that does not scroll.
 */
TB_API bool tb_widget_scroll_to(tb_widget widget, tb_vec2 offset);

/**
 * @brief Scroll each ancestor that scrolls as little as shows a widget,
 * nearest first: its top left edges, when it is larger than the clip. Tk's
 * `see`. The widgets are laid out first when something changed. The focus
 * given to a widget scrolls it into view so.
 * @param widget Any widget.
 * @return false for a stale handle or a widget not shown.
 */
TB_API bool tb_widget_see(tb_widget widget);

/* ---------------------------------------------------------------------------
 * Popups.
 * ------------------------------------------------------------------------- */

/** @brief Where a popup opens, by its anchor's rectangle. */
typedef enum tb_gui_popup_placement
{
    /** Below the anchor, its left edges in line: a menu of a menu bar, a
     * combobox's list. Above it when there is no room below. */
    TB_GUI_POPUP_BELOW,
    /** Right of the anchor, its top edges in line: a menu's cascade. Left
     * of it when there is no room to the right. */
    TB_GUI_POPUP_RIGHT,
    /** Its top left at the anchor's: a context menu at the mouse, a
     * tooltip. Up or left of it when there is no room. */
    TB_GUI_POPUP_AT
} tb_gui_popup_placement;

/** @brief How a popup is shown. Zero is below an empty rectangle at the
 * GUI's top left. */
typedef struct tb_gui_popup_options
{
    /** The rectangle it opens beside, in units of the GUI: the widget that
     * opened it, or the mouse's point. */
    tb_canvas_rect anchor;
    tb_gui_popup_placement placement; /**< Where, by the anchor. */
    /** The least size it is, in units: a combobox's list is as wide as the
     * combobox. */
    tb_vec2 min_size;
    /** It takes no input, and is not closed by a press elsewhere or by
     * Escape: a tooltip. */
    bool passive;
} tb_gui_popup_options;

/**
 * @brief Show a widget as a popup: in front of every other widget and
 * modal widget, at its natural size, by its options, kept inside the GUI,
 * and not clipped by its parent. Menus, combobox lists, and tooltips are
 * popups.
 *
 * The widget stays in the tree, but out of its parent's grid while it is a
 * popup. Popups stack: the last shown is in front. While one that is not
 * passive is shown, a press outside every popup closes them all and is
 * used by it; a press inside one closes those in front of it; keys go to
 * the one in front, unless the focus is inside it, and then to its
 * ancestors, and Escape that it does not use closes it; Tab that it does
 * not use closes them all and moves the focus. A popup closed is sent
 * #TB_GUI_EVENT_POPUP_CLOSE; one hidden or destroyed is closed
 * without it; one whose parent is hidden, disabled, or destroyed is closed
 * with it. A press in a popup leaves the focus where it is, unless it is on
 * a kind that takes the focus on a click.
 *
 * Showing a widget already a popup moves it by its new options.
 * @param widget Any widget but the root.
 * @param options Optional; NULL is zero.
 * @return false for a stale handle or the root.
 */
TB_API bool tb_widget_popup(tb_widget widget, const tb_gui_popup_options *options);

/** @brief Close a popup, and the popups in front of it, those first; each is
 * sent #TB_GUI_EVENT_POPUP_CLOSE. Nothing for a widget that is not one.
 * @param widget The popup; a stale handle does nothing. */
TB_API void tb_widget_close_popup(tb_widget widget);

/** @brief Whether a widget is shown as a popup.
 * @param widget Any widget.
 * @return false for a stale handle. */
TB_API bool tb_widget_is_popup(tb_widget widget);

/** @brief Close every popup that is not passive, as a press outside them
 * does.
 * @param gui Required. */
TB_API void tb_gui_close_popups(tb_gui *gui);

/* ---------------------------------------------------------------------------
 * Drawing, for kinds.
 * ------------------------------------------------------------------------- */

/** @brief Text, and how it is set in a rectangle. */
typedef struct tb_gui_text_block
{
    tb_text text; /**< UTF-8; `\n` breaks lines. */
    /** The font: a weight of 0 is the style's font; a size of 0 the
     * style's size. Opened from the GUI's catalog. */
    tb_font_spec font;
    float wrap_length;     /**< Units lines wrap at; 0 for none. */
    tb_font_align justify; /**< How lines sit against one another. */
    tb_gui_anchor anchor;  /**< Where the text sits in the rectangle. */
    /** Optional: a font of the caller's, drawn in place of the spec's face,
     * at the spec's size or the style's: a font browser's preview of any
     * font. Borrowed: open until the frame that draws it ends, and forgotten
     * by the canvas (tb_canvas_forget_font()) before it is closed. */
    const tb_font *face;
} tb_gui_text_block;

/** @brief The size text takes, in units, measured at the frame's pixels,
 * in the root's style (tb_widget_measure_text()).
 * @param gui Required.
 * @param block Required.
 * @return The size, by value; zero for empty text, or when no font is found for it. */
TB_API tb_vec2 tb_gui_measure_text(tb_gui *gui, const tb_gui_text_block *block);

/** @brief The widget being drawn's place and size, in units. @param paint Required.
 * @return The rectangle, by value. */
TB_API tb_canvas_rect tb_gui_paint_rect(const tb_gui_paint *paint);

/** @brief What of the widget being drawn can be seen, in units: its
 * rectangle cut by its ancestors' clips. A kind of many rows draws only
 * those inside it. @param paint Required.
 * @return The rectangle, by value. */
TB_API tb_canvas_rect tb_gui_paint_clip(const tb_gui_paint *paint);

/** @brief Fill a rectangle, its corners rounded by `radius`, within the
 * widget's clip. @param paint Required.
 * @param rect The rectangle, in units of the GUI, or of the paint's view
 * (tb_gui_paint_set_view()).
 * @param radius The radius of its corners, in the same units.
 * @param color RGBA from 0 to 1, straight alpha; zero alpha draws nothing. */
TB_API void tb_gui_paint_fill(tb_gui_paint *paint, tb_canvas_rect rect, float radius,
                              tb_vec4 color);

/** @brief Outline a rectangle inside its edges, `thickness` units wide, at
 * least a pixel. @param paint Required.
 * @param rect The rectangle, in units of the GUI, or of the paint's view
 * (tb_gui_paint_set_view()).
 * @param radius The radius of its corners, in the same units.
 * @param thickness In the same units; 0 or less draws nothing.
 * @param color RGBA from 0 to 1, straight alpha; zero alpha draws nothing. */
TB_API void tb_gui_paint_outline(tb_gui_paint *paint, tb_canvas_rect rect, float radius,
                                 float thickness, tb_vec4 color);

/** @brief A line. @param paint Required.
 * @param from Where it starts, in units of the GUI, or of the paint's view
 * (tb_gui_paint_set_view()).
 * @param to Where it ends.
 * @param thickness Its width, in the same units.
 * @param color RGBA from 0 to 1, straight alpha. */
TB_API void tb_gui_paint_line(tb_gui_paint *paint, tb_vec2 from, tb_vec2 to, float thickness,
                              tb_vec4 color);

/** @brief A filled circle: a port of a node, a key of a timeline.
 * @param paint Required.
 * @param center Its middle, in units of the GUI, or of the paint's view (tb_gui_paint_set_view()).
 * @param radius In the same units. A circle wholly outside the widget's clip is not drawn.
 * @param color RGBA from 0 to 1, straight alpha. */
TB_API void tb_gui_paint_circle(tb_gui_paint *paint, tb_vec2 center, float radius, tb_vec4 color);

/**
 * @brief Part of a circle's edge: a dial, a cooldown's ring, a gauge. It is
 * drawn as lines, as many as its length on the display asks for.
 * @param paint Required.
 * @param center The circle's middle, in units of the GUI, or of the paint's view
 * (tb_gui_paint_set_view()).
 * @param radius To the middle of the line.
 * @param from Where it starts, in turns clockwise from the top: 0.25 is
 * the right, 0.5 the bottom.
 * @param to Where it ends, in turns; less than `from` draws it the other
 * way round. A whole turn apart is the whole circle.
 * @param thickness The line's width, in the same units.
 * @param color RGBA from 0 to 1, straight alpha.
 */
TB_API void tb_gui_paint_arc(tb_gui_paint *paint, tb_vec2 center, float radius, float from,
                             float to, float thickness, tb_vec4 color);

/** @brief Lines from each point to the next. Segments wholly outside the
 * widget's clip are not drawn. @param paint Required. @param points
 * Required when `count` is more than 0.
 * @param count How many points; fewer than 2 draws nothing.
 * @param thickness The lines' width, in units of the GUI, or of the paint's view
 * (tb_gui_paint_set_view()), as the points are.
 * @param color RGBA from 0 to 1, straight alpha. */
TB_API void tb_gui_paint_polyline(tb_gui_paint *paint, const tb_vec2 *points, size_t count,
                                  float thickness, tb_vec4 color);

/**
 * @brief A cubic curve from one point to another, pulled toward two control
 * points: a connection between two nodes. It is drawn as lines, as many as
 * its length on the display asks for, and not at all when it is wholly
 * outside the widget's clip.
 * @param paint Required.
 * @param from Where it starts, in units of the GUI, or of the paint's view
 * (tb_gui_paint_set_view()).
 * @param control_from The point it leaves `from` toward.
 * @param control_to The point it comes to `to` from.
 * @param to Where it ends.
 * @param thickness Its width, in the same units.
 * @param color RGBA from 0 to 1, straight alpha.
 */
TB_API void tb_gui_paint_curve(tb_gui_paint *paint, tb_vec2 from, tb_vec2 control_from,
                               tb_vec2 control_to, tb_vec2 to, float thickness, tb_vec4 color);

/**
 * @brief A view on what a widget draws: its content has coordinates of its
 * own, of which `origin` is drawn at the widget's top left, `zoom` units
 * of the GUI to each. A node graph, a timeline, a map and an image editor
 * are zoomed and panned this way.
 */
typedef struct tb_paint_view
{
    tb_vec2 origin; /**< The point of the content at the widget's top left. */
    float zoom;     /**< Units of the GUI to one of the content's; more than 0. */
} tb_paint_view;

/**
 * @brief Paint in the content's coordinates from now on: every rectangle,
 * line, circle, curve, image and text given to this paint is placed and
 * sized by the view, line widths, corners and text sizes included, and
 * still clipped to the widget. It lasts until it is set again, or the
 * widget's drawing ends.
 * @param paint Required.
 * @param view The view; NULL paints in units of the GUI again. A zoom that
 * is not more than 0 is 1.
 */
TB_API void tb_gui_paint_set_view(tb_gui_paint *paint, const tb_paint_view *view);

/** @brief The part of the content a paint's view shows, in the content's
 * coordinates: what need be painted, and what may be left out. Without a
 * view, the widget's clip. @param paint Required.
 * @return The rectangle, by value. */
TB_API tb_canvas_rect tb_gui_paint_view_bounds(const tb_gui_paint *paint);

/** @brief A point of the GUI, the mouse's, in a view's content, for a
 * widget whose rectangle is `rect`.
 * @param view Required; a zoom that is not more than 0 is 1.
 * @param rect The widget's rectangle, in units of the GUI.
 * @param point The point, in units of the GUI.
 * @return The point, in the content's coordinates.
 * @par Threading Thread-safe. */
TB_API tb_vec2 tb_paint_view_point(const tb_paint_view *view, tb_canvas_rect rect, tb_vec2 point);

/** @brief A point of a view's content in units of the GUI, for a widget
 * whose rectangle is `rect`.
 * @param view Required; a zoom that is not more than 0 is 1.
 * @param rect The widget's rectangle, in units of the GUI.
 * @param point The point, in the content's coordinates.
 * @return The point, in units of the GUI.
 * @par Threading Thread-safe. */
TB_API tb_vec2 tb_paint_view_place(const tb_paint_view *view, tb_canvas_rect rect, tb_vec2 point);

/**
 * @brief Zoom a view by a factor about a point of the GUI, the mouse's, so
 * that what is under the point stays under it: what a wheel does.
 * @param view Required.
 * @param rect The widget's rectangle.
 * @param point The point that stays where it is, in units of the GUI.
 * @param factor More than 1 zooms in.
 * @param least The least zoom it comes to; more than 0.
 * @param most The most.
 * @par Threading Thread-safe.
 */
TB_API void tb_paint_view_zoom_about(tb_paint_view *view, tb_canvas_rect rect, tb_vec2 point,
                                     float factor, float least, float most);

/** @brief Text set in a rectangle and clipped to it: a line by its capitals'
 * middle when it is anchored at the middle, as labels and buttons beside
 * one another line up; text wider than the rectangle from its left edge,
 * cut off at the right. @param paint Required. @param block Required.
 * @param rect The rectangle, in units of the GUI, or of the paint's view
 * (tb_gui_paint_set_view()).
 * @param color RGBA from 0 to 1, straight alpha; zero alpha draws nothing. */
TB_API void tb_gui_paint_text(tb_gui_paint *paint, const tb_gui_text_block *block,
                              tb_canvas_rect rect, tb_vec4 color);

/** @brief An image stretched over a rectangle and tinted, within the
 * widget's clip. @param paint Required. @param image Required; alive until
 * the frame that draws it ends.
 * @param rect The rectangle, in units of the GUI, or of the paint's view
 * (tb_gui_paint_set_view()).
 * @param tint Multiplies the image's colors; zero alpha draws nothing. */
TB_API void tb_gui_paint_image(tb_gui_paint *paint, const tb_image *image, tb_canvas_rect rect,
                               tb_vec4 tint);

/* ---------------------------------------------------------------------------
 * Frames, labels, and buttons.
 * ------------------------------------------------------------------------- */

/** @brief A frame: a container of widgets in its grid. Properties:
 * `padding`, `background`, `border`. */
typedef struct tb_frame_desc
{
    float padding;   /**< Units between its edges and its grid. */
    bool background; /**< Filled with its style's background; it then stops the mouse. */
    bool border;     /**< Outlined with its style's border. */
} tb_frame_desc;

/** @brief Make a frame.
 * @param parent The widget it is made in, as its last child.
 * @param desc Optional; NULL is zero.
 * @return The frame, its parent's: stale once it or an ancestor is destroyed
 * (tb_widget_destroy()). None when `parent` is stale. */
TB_API tb_widget tb_frame(tb_widget parent, const tb_frame_desc *desc);

/** @brief A label: text that is read. Properties: `text`, `wrap_length`,
 * `justify`, `anchor`, `font`. */
typedef struct tb_label_desc
{
    const char *text;      /**< Copied; NULL for none. */
    float wrap_length;     /**< Units its lines wrap at; 0 for none. */
    tb_font_align justify; /**< How its lines sit against one another. */
    tb_gui_anchor anchor;  /**< Where its text sits when it is larger. */
    tb_font_spec font;     /**< Its font; zero is its style's. */
} tb_label_desc;

/** @brief Make a label.
 * @param parent The widget it is made in, as its last child.
 * @param desc Optional.
 * @return The label, its parent's: stale once it or an ancestor is destroyed
 * (tb_widget_destroy()). None when `parent` is stale. */
TB_API tb_widget tb_label(tb_widget parent, const tb_label_desc *desc);

/** @brief A button: text that is clicked, or pressed with Space or Enter
 * while it has the focus, to call its command. Properties: `text`,
 * `command`, `default`. */
typedef struct tb_button_desc
{
    const char *text;         /**< Copied; NULL for none. */
    tb_gui_callback *command; /**< Called when it is invoked; NULL for none. */
    void *user;               /**< Given to the command. */
    bool is_default;          /**< Drawn as a dialog's default button, ringed by the accent. */
} tb_button_desc;

/** @brief Make a button.
 * @param parent The widget it is made in, as its last child.
 * @param desc Optional.
 * @return The button, its parent's: stale once it or an ancestor is destroyed
 * (tb_widget_destroy()). None when `parent` is stale. */
TB_API tb_widget tb_button(tb_widget parent, const tb_button_desc *desc);

/* ---------------------------------------------------------------------------
 * Variables.
 * ------------------------------------------------------------------------- */

/** @brief A setting of the engine's, which a variable may be bound to: see
 * badger/settings.h. */
typedef struct tb_setting tb_setting;

/** @brief The engine's settings, which layout files bind variables to by
 * name: see tb_gui_set_settings() and badger/settings.h. */
typedef struct tb_settings tb_settings;

/** @brief A variable's observer: see tb_var_trace().
 * @param var The variable that changed. @param user The trace's. */
typedef void tb_var_callback(tb_var var, void *user);

/**
 * @brief Make a variable, owned by the GUI: a bool, an integer, a number,
 * or text, after Tk's `BooleanVar`, `IntVar`, `DoubleVar`, and `StringVar`.
 *
 * Widgets show a variable's value and set it when they are used: several
 * widgets on one variable stay in step, as a slider and a spin box on one
 * volume. Callbacks watch it (tb_var_trace()). It may be bound to an engine
 * setting, which it then follows, and which follows it
 * (tb_var_bind_setting()).
 *
 * A variable lives until tb_var_destroy() or its GUI is destroyed; widgets
 * that show one destroyed show nothing, as if they had none.
 *
 * @param gui Required.
 * @param initial Required: of #TB_GUI_TYPE_BOOL, #TB_GUI_TYPE_INT,
 * #TB_GUI_TYPE_FLOAT (finite), or #TB_GUI_TYPE_TEXT (copied); its type is
 * the variable's.
 * @return The variable, the GUI's: stale once it is destroyed (tb_var_destroy()), and not used
 * after its GUI is destroyed. None for a value of another type, or a number that is not finite.
 */
TB_API tb_var tb_var_create(tb_gui *gui, const tb_gui_value *initial);

/** @brief Make a bool variable, Tk's `BooleanVar`.
 * @param gui Required.
 * @param value What it holds at first.
 * @return The variable, the GUI's, as tb_var_create() gives it: stale once it is destroyed. Never
 * none. */
TB_API tb_var tb_var_bool(tb_gui *gui, bool value);
/** @brief Make an integer variable, Tk's `IntVar`.
 * @param gui Required.
 * @param value What it holds at first.
 * @return The variable, the GUI's, as tb_var_create() gives it: stale once it is destroyed. Never
 * none. */
TB_API tb_var tb_var_int(tb_gui *gui, int32_t value);
/** @brief Make a number variable, Tk's `DoubleVar`.
 * @param gui Required.
 * @param value Finite.
 * @return The variable, the GUI's, as tb_var_create() gives it: stale once it is destroyed. Never
 * none. */
TB_API tb_var tb_var_float(tb_gui *gui, double value);
/** @brief Make a text variable, Tk's `StringVar`.
 * @param gui Required.
 * @param value Required; copied.
 * @return The variable, the GUI's, as tb_var_create() gives it: stale once it is destroyed. Never
 * none. */
TB_API tb_var tb_var_string(tb_gui *gui, const char *value);

/** @brief Destroy a variable: its handles go stale, its traces and its
 * binding to a setting end. A stale handle is ignored.
 * @param var The variable; a stale handle is ignored. */
TB_API void tb_var_destroy(tb_var var);

/** @brief Whether a handle is of a variable alive.
 * @param var Any handle.
 * @return false for a stale handle, or for no variable. */
TB_API bool tb_var_alive(tb_var var);

/** @brief Whether two handles are of one variable.
 * @param a Any handle, stale or not.
 * @param b Any handle, stale or not.
 * @return true when both are handles of the same variable, alive or not, or both are no variable.
 * @par Threading Thread-safe. */
TB_API bool tb_var_equal(tb_var a, tb_var b);

/** @brief A variable's type: #TB_GUI_TYPE_BOOL, #TB_GUI_TYPE_INT,
 * #TB_GUI_TYPE_FLOAT, or #TB_GUI_TYPE_TEXT; #TB_GUI_TYPE_COUNT for a stale
 * handle.
 * @param var Any variable.
 * @return The type; #TB_GUI_TYPE_COUNT for a stale handle. */
TB_API tb_gui_type tb_var_type(tb_var var);

/**
 * @brief Read a variable.
 * @param var Any variable.
 * @param[out] value Required; of the variable's type. Text is borrowed until
 * the variable changes.
 * @return false for a stale handle.
 */
TB_API bool tb_var_get(tb_var var, tb_gui_value *value);

/**
 * @brief Set a variable from a value of any of the four types, converted
 * to the variable's as the typed setters do (tb_var_set_bool(),
 * tb_var_set_int(), tb_var_set_float(), tb_var_set_text()).
 * @param var Any variable.
 * @param value Required.
 * @return false, changing nothing, when the value does not convert, its
 * setting refuses it, or the handle is stale.
 */
TB_API bool tb_var_set(tb_var var, const tb_gui_value *value);

/**
 * @brief Set a variable to a bool: a number variable takes 1 or 0, and a
 * text variable "1" or "0", as Tk's do.
 * @param var Any variable.
 * @param value The bool; an integer variable takes 1 or 0, as a number variable does.
 * @return false, changing nothing, when its setting refuses it or the
 * handle is stale. Setting a variable to its value changes nothing.
 */
TB_API bool tb_var_set_bool(tb_var var, bool value);

/** @brief Set a variable to an integer: a bool variable is true for any but
 * 0, and a text variable takes its digits. As tb_var_set_bool().
 * @param var The variable to set, of any type.
 * @param value Any integer; a number variable takes it exactly.
 * @return As tb_var_set_bool(). */
TB_API bool tb_var_set_int(tb_var var, int32_t value);

/** @brief Set a variable to a number: an integer variable takes the nearest
 * whole number, and a text variable the shortest digits that read back as
 * it. As tb_var_set_bool(); false for a number not finite, or out of an
 * integer's range.
 * @param var The variable to set, of any type.
 * @param value Finite.
 * @return As tb_var_set_bool(); false also for a number not finite, or one an integer variable
 * cannot hold. */
TB_API bool tb_var_set_float(tb_var var, double value);

/**
 * @brief Set a variable from text, as a layout file writes values: a bool
 * variable takes `true`, `false`, `1`, `0`, `on`, `off`, `yes`, or `no`, in
 * any case; an integer variable decimal digits with an optional sign; a
 * number variable a decimal number; a text variable the text itself.
 * @param var The variable to set, of any type.
 * @param text Required; UTF-8.
 * @return false, changing nothing, when the text is not a value of the
 * variable's type, its setting refuses it, or the handle is stale.
 */
TB_API bool tb_var_set_text(tb_var var, const char *text);

/** @brief A variable as a bool: a number's not 0, text that reads as true.
 * false for a stale handle.
 * @param var The variable to read, of any type.
 * @return Its value as a bool; false for text that reads as neither true nor false, or for a stale
 * handle. */
TB_API bool tb_var_get_bool(tb_var var);

/** @brief A variable as an integer: a bool's 1 or 0, a number's nearest,
 * text's digits; 0 when it reads as none, or for a stale handle.
 * @param var The variable to read, of any type.
 * @return Its value as an integer; 0 for text that is no number, a number out of an integer's
 * range, or a stale handle. */
TB_API int32_t tb_var_get_int(tb_var var);

/** @brief A variable as a number: a bool's 1 or 0, text's digits; 0 when
 * it reads as none, or for a stale handle.
 * @param var The variable to read, of any type.
 * @return Its value as a number; 0 for text that is no number, or for a stale handle. */
TB_API double tb_var_get_float(tb_var var);

/** @brief A variable as text: a bool as "1" or "0", a number in the
 * shortest digits that read back as it.
 * @param var The variable to read, of any type.
 * @return Borrowed until the
 * variable changes; empty for a stale handle. */
TB_API tb_text tb_var_get_text(tb_var var);

/** @brief A variable's version: one more each time its value changes.
 * 0 for a stale handle.
 * @param var The variable.
 * @return The version, 1 when the variable is made; 0 for a stale handle. */
TB_API uint64_t tb_var_version(tb_var var);

/**
 * @brief Call a function when a variable changes, Tk's `trace_add`.
 *
 * Observers run during tb_gui_update(), after the events that changed the
 * variable, in the order they were added, once for each variable that
 * changed since they last ran, however many times it did. A change made
 * outside an update runs them in the next. An observer may set variables,
 * which runs their observers in the same update.
 *
 * @param var The variable to watch.
 * @param callback Required.
 * @param user Given to it.
 * @return false for a stale handle.
 */
TB_API bool tb_var_trace(tb_var var, tb_var_callback *callback, void *user);

/** @brief Stop calling a function a variable's change called.
 * @param var The variable; a stale handle has none to remove, and gives 0.
 * @param callback The function; NULL for every one.
 * @param user Its argument; ignored when `callback` is NULL.
 * @return How many were removed. */
TB_API size_t tb_var_untrace(tb_var var, tb_var_callback *callback, void *user);

/** @brief Name a variable, for layout files to find it by
 * (tb_gui_find_var()).
 * @param var The variable; a stale handle does nothing.
 * @param name Required; copied; "" for none. */
TB_API void tb_var_set_name(tb_var var, const char *name);

/** @brief A variable's name.
 * @param var The variable; a stale handle, like a variable with no name, gives "".
 * @return Borrowed until it is named again. */
TB_API tb_text tb_var_name(tb_var var);

/** @brief A variable by its name.
 * @param gui Required.
 * @param name Required.
 * @return The variable, the GUI's: stale once it is destroyed (tb_var_destroy()). None when no
 * variable alive has the name, or the name is ""; one of them when several do (the first made, if
 * no variable was ever destroyed). */
TB_API tb_var tb_gui_find_var(tb_gui *gui, const char *name);

/**
 * @brief Bind a variable to an engine setting, so that an options menu
 * needs no code between them: the variable takes the setting's value now,
 * the setting takes the variable's each time it is set, and the variable
 * takes the setting's each time it changes elsewhere (a console, a file,
 * another thread), at the start and the end of each tb_gui_update().
 *
 * | Variable | Settings it binds to |
 * | --- | --- |
 * | bool | boolean |
 * | integer | integer; choice, by its index |
 * | number | number; integer, rounded to the nearest |
 * | text | text; choice, by its name; boolean, integer, and number, as a file writes them |
 *
 * The setting checks each value, as it checks any (its range, its choices,
 * its length). A bool, integer, or number variable refuses what the setting
 * refuses: tb_var_set() returns false and both keep their values. A text
 * variable keeps the text it is given, which an entry is typing, and the
 * setting takes it only when it accepts it: tb_var_setting_accepts() says
 * whether it did. Values are set at the setting's runtime layer
 * (#TB_SETTING_LAYER_RUNTIME's), as an options menu's are.
 *
 * @param var The variable to bind, or to end the binding of.
 * @param setting Optional; NULL ends the binding. Borrowed: it outlives the
 * binding, or the variable.
 * @return false, binding nothing, when the variable's type does not bind to
 * the setting's, or the handle is stale.
 */
TB_API bool tb_var_bind_setting(tb_var var, tb_setting *setting);

/** @brief The setting a variable is bound to; NULL for none.
 * @param var The variable.
 * @return The setting, borrowed: the one given to tb_var_bind_setting() or
 * tb_var_bind_setting_deferred(), which the variable does not own. NULL when it is bound to none,
 * or for a stale handle. */
TB_API tb_setting *tb_var_setting(tb_var var);

/** @brief Find the variable bound to a setting, at once or deferred: how code
 * changes what an options menu holds without knowing its file's names.
 * @param gui Required.
 * @param setting Required.
 * @return The first made of those bound to it, as tb_var_create() gives one:
 * the GUI's, stale once it is destroyed; none where none is. */
TB_API tb_var tb_gui_find_setting_var(tb_gui *gui, const tb_setting *setting);

/** @brief Whether a variable's setting holds the variable's value: true
 * when it is bound to none. False while a text variable holds text its
 * setting refused.
 * @param var The variable.
 * @return false while a text variable holds text its setting refused, or, deferred, would
 * refuse, and for a stale handle; true otherwise. */
TB_API bool tb_var_setting_accepts(tb_var var);

/**
 * @brief Bind a variable to an engine setting that takes its value only
 * when it is applied, as an options menu's Apply does: the variable takes
 * the setting's value now; setting the variable holds its value, which the
 * setting takes at tb_var_apply(), and tb_var_revert() lets go of.
 *
 * A value is checked as the setting would check it (its range, its
 * choices, its length), and refused as tb_var_bind_setting() refuses it;
 * text is kept as typed, and tb_var_setting_accepts() says whether the
 * setting would take it. While the variable holds no value of its own, it
 * follows the setting's changes as a variable bound at once does; while it
 * holds one, it keeps it.
 *
 * @param var The variable to bind.
 * @param setting Required; borrowed: it outlives the binding, or the variable.
 * @return false, binding nothing, as tb_var_bind_setting() does.
 */
TB_API bool tb_var_bind_setting_deferred(tb_var var, tb_setting *setting);

/** @brief Whether a variable is bound to its setting deferred.
 * @param var The variable.
 * @return true while it is bound by tb_var_bind_setting_deferred(); false once it is bound at once
 * or to none, or for a stale handle. */
TB_API bool tb_var_deferred(tb_var var);

/** @brief Whether a deferred variable holds a value its setting does not:
 * a change not yet applied. False for any other variable.
 * @param var The variable.
 * @return true for a change not yet applied; false for a variable not deferred, or a stale handle.
 */
TB_API bool tb_var_pending(tb_var var);

/** @brief Give a deferred variable's setting the value it holds, at the
 * setting's runtime layer; the variable then takes the setting's value.
 * @param var A variable bound deferred; any other has nothing to apply.
 * @return true when the setting took it, or there was nothing to apply;
 * false, the variable keeping its value, when the setting refused it, or
 * the handle is stale. */
TB_API bool tb_var_apply(tb_var var);

/** @brief Give a bound variable its setting's value, letting go of what a
 * deferred one held.
 * @param var A variable bound to a setting, deferred or at once.
 * @return false when it is bound to none, or stale. */
TB_API bool tb_var_revert(tb_var var);

/**
 * @brief Give a bound variable its setting's default: the value of the
 * game's default file, or else the setting's definition, without the
 * player's choices or the command line's, as an options menu's Defaults.
 * A deferred variable holds it until it is applied; any other gives it to
 * its setting at once.
 * @param var A variable bound to a setting, deferred or at once.
 * @return false when it is bound to none, the handle is stale, or the value
 * does not convert to the variable's type.
 */
TB_API bool tb_var_restore_default(tb_var var);

/** @brief Apply every deferred variable of a GUI (tb_var_apply()), in the
 * order of their slots: the order they were made while none was destroyed,
 * since a variable made after one was destroyed takes its slot, and is
 * applied where it was. A caller that needs an order applies each itself.
 * @param gui Required.
 * @return false when a setting refused a value; the
 * others are applied all the same. */
TB_API bool tb_gui_apply_settings(tb_gui *gui);

/** @brief Revert every deferred variable of a GUI (tb_var_revert()), in
 * the order tb_gui_apply_settings() applies them.
 * @param gui Required. */
TB_API void tb_gui_revert_settings(tb_gui *gui);

/** @brief Give every deferred variable of a GUI its setting's default
 * (tb_var_restore_default()), to hold until applied, in the order
 * tb_gui_apply_settings() applies them.
 * @param gui Required. */
TB_API void tb_gui_restore_default_settings(tb_gui *gui);

/** @brief Whether any deferred variable of a GUI holds a change not yet
 * applied (tb_var_pending()).
 * @param gui Required.
 * @return true when one does; false when none does. */
TB_API bool tb_gui_settings_pending(tb_gui *gui);

/* ---------------------------------------------------------------------------
 * Text being edited, and the clipboard.
 * ------------------------------------------------------------------------- */

/** @brief Refuse the edit a #TB_GUI_EVENT_VALIDATE proposes, from its
 * binding or its widget's `validate` command: the widget keeps its text.
 * @param widget The event's widget. */
TB_API void tb_gui_refuse_edit(tb_widget widget);

/**
 * @brief Where the caret and the selection are in a widget's text: an
 * entry, a text box, or a spin box.
 * @param widget An entry, a text box, or a spin box.
 * @param[out] caret Required; a byte offset.
 * @param[out] anchor Required; the selection's other end, the caret when none.
 * @return false when it edits no text, or the handle is stale.
 */
TB_API bool tb_widget_selection(tb_widget widget, size_t *caret, size_t *anchor);

/** @brief Place the caret and the selection in a widget's text, kept within
 * it and on characters' boundaries.
 * @param widget An entry, a text box, or a spin box; a stale handle gives false.
 * @param caret A byte offset; past the end is the end, and one within a character is moved back to
 * the character's first byte.
 * @param anchor The selection's other end, kept as `caret` is; equal to `caret` for no selection.
 * @return false when it edits no text. */
TB_API bool tb_widget_select(tb_widget widget, size_t caret, size_t anchor);

/**
 * @brief Take back the last edit the user made to a widget's text, as
 * Control+Z does in it: an entry, a text box, or a spin box. A run of
 * typing is one edit, begun anew at each word; a paste, a cut and a word
 * erased are each one. The text it puts back is validated, set in the
 * widget's variable and sent as a change, as any edit is. Text the program
 * sets, or a variable brings, starts the edits over.
 * @param widget An entry, a text box, or a spin box; a stale handle gives false.
 * @return false, with the text as it was, when there is nothing to take
 * back, the widget is read only, it edits no text, or its text is no longer
 * the text the edit left.
 */
TB_API bool tb_widget_undo(tb_widget widget);

/** @brief Make again the last edit taken back, as Control+Y, or
 * Control+Shift+Z, does.
 * @param widget An entry, a text box, or a spin box; a stale handle gives false.
 * @return false, with the text as it was, when there is none, the widget is read only, it edits
 * no text, or its text is no longer the text the edit was taken back to. */
TB_API bool tb_widget_redo(tb_widget widget);

/** @brief How many edits of a widget's text there are to take back, for an
 * Edit menu to offer Undo. 0 when it edits no text.
 * @param widget An entry, a text box, or a spin box.
 * @return The count; 0 when it edits no text, or for a stale handle. */
TB_API size_t tb_widget_undo_count(tb_widget widget);

/** @brief How many edits taken back there are to make again.
 * @param widget An entry, a text box, or a spin box.
 * @return The count; 0 when it edits no text, or for a stale handle. */
TB_API size_t tb_widget_redo_count(tb_widget widget);

/**
 * @brief Put text in place of a range of a widget's text, as an edit of the
 * user's: an entry, a text box, or a spin box. It is validated, kept as one
 * step to take back, set in the widget's variable and sent as a change;
 * the caret goes after it. What a Replace command, a snippet or a
 * completion does, where tb_widget_set_text() would start the edits over.
 * @param widget An entry, a text box, or a spin box; a stale handle gives false.
 * @param begin The first byte replaced. @param end The byte after the last;
 * equal to `begin` to insert. Both on characters' boundaries.
 * @param text What to put there; copied.
 * @return false when the widget edits no text, is read only, or the range
 * is not within its text. A validation may still refuse the edit.
 */
TB_API bool tb_widget_edit_text(tb_widget widget, size_t begin, size_t end, tb_text text);

/**
 * @brief Put text in place of a range of a widget's text as the program
 * does, not the user: a read-only text box too, with no validation, no step
 * to take back and no change sent, as tb_widget_set_text() sets the whole
 * of it. What a log or a REPL's transcript does as output comes. Only the
 * lines it touches are laid out again, so text added at the end of a long
 * one costs what is added.
 *
 * The caret and the selection move with the text after the range, and one
 * within the range goes to its start; the edits there were to take back are
 * forgotten. Its variable, if it has one, is set.
 *
 * Layer: the primitive of program-made text; tb_widget_edit_text() is the
 * edit of the user's, and tb_widget_set_text() puts the whole text.
 * @param widget An entry, a text box, or a spin box; a stale handle gives false.
 * @param begin The first byte replaced. @param end The byte after the last;
 * equal to `begin` to insert, and both the text's length to add to its end.
 * Both on characters' boundaries.
 * @param text What to put there; copied; UTF-8.
 * @return false when the widget edits no text, or the range is not within
 * its text.
 * @par Threading Stage-owned: the GUI's thread.
 */
TB_API bool tb_widget_put_text(tb_widget widget, size_t begin, size_t end, tb_text text);

/** @brief Scroll a widget's text so that its caret is seen, as typing
 * does.
 * @param widget An entry, a text box, or a spin box; another kind, or a stale handle, gives false.
 * @return false when it edits no text. */
TB_API bool tb_widget_see_caret(tb_widget widget);

/** @brief How tb_gui_find_text() looks. Zero is forward, by the case. */
typedef enum tb_gui_find_flags
{
    TB_GUI_FIND_IGNORE_CASE = 1u << 0, /**< ASCII letters match in either case. */
    TB_GUI_FIND_BACKWARD = 1u << 1,    /**< The last match that ends at or before `from`. */
    TB_GUI_FIND_WHOLE_WORD = 1u << 2   /**< With no letter, digit or underscore beside it. */
} tb_gui_find_flags;

/**
 * @brief Find text in text: the primitive a Find command is made of.
 * @param text Where to look. @param needle What for; empty is never found.
 * @param from Forward, the first byte a match may begin at; backward, the
 * byte a match must end at or before.
 * @param flags #tb_gui_find_flags.
 * @return The byte the match begins at; SIZE_MAX when there is none.
 * @par Threading Thread-safe.
 */
TB_API size_t tb_gui_find_text(tb_text text, tb_text needle, size_t from, uint32_t flags);

/**
 * @brief The line and the column of a byte of a text, both from 1: lines
 * are what `\n` ends, and a column counts characters, not bytes.
 * @param text The text, UTF-8; borrowed for the call.
 * @param offset A byte of the text, or its length. @param[out] line
 * Required. @param[out] column Required.
 * @par Threading Thread-safe.
 */
TB_API void tb_gui_text_position(tb_text text, size_t offset, size_t *line, size_t *column);

/** @brief The byte of a text at a line and a column, both from 1: a line
 * past the last is the text's end, and a column past a line's end is that
 * line's end.
 * @param text The text, UTF-8; borrowed for the call.
 * @param line From 1; 0 counts as 1.
 * @param column From 1, in characters; 0 counts as 1.
 * @return A byte offset into the text, at most its length.
 * @par Threading Thread-safe. */
TB_API size_t tb_gui_text_offset(tb_text text, size_t line, size_t column);

/* ---------------------------------------------------------------------------
 * The clipboard.
 *
 * A GUI has a clipboard of its own, which holds what Cut and Copy took for
 * Paste to put back: all that a GUI with no window has, as every test's.
 * A desktop application gives it the system's, and Cut, Copy and Paste in
 * every text widget, and whatever else copies (a table's rows), then reach
 * every other program. The GUI's own stays as what it falls back on.
 *
 * - The primitive layer is tb_gui_set_clipboard_functions(): two functions
 *   of the application's, which the GUI calls to copy and to paste, for any
 *   clipboard the application has.
 * - The productivity layer is tb_gui_use_system_clipboard(): the clipboard
 *   of a window system, with its opinions, each of which the primitive
 *   replaces.
 *
 * The GUI never opens a window system and never needs one: it is handed
 * its clipboard, or has its own.
 * ------------------------------------------------------------------------- */

/**
 * @brief The text that Paste inserts: the clipboard's, read through the
 * functions the GUI was given, else the text that Cut and Copy last took
 * in it. What an Edit menu's Paste command reads.
 * @param gui Required non-null.
 * @return Borrowed until the clipboard is next read or set; empty for none.
 */
TB_API tb_text tb_gui_clipboard(tb_gui *gui);

/** @brief Copy text to the clipboard, as Copy does: to the GUI's own, and
 * through the functions the GUI was given. What an Edit menu's Copy command
 * calls. @param gui Required non-null. @param text Copied. */
TB_API void tb_gui_set_clipboard(tb_gui *gui, tb_text text);

/**
 * @brief Give a GUI a clipboard in place of its own. Primitive layer;
 * tb_gui_use_system_clipboard() gives it the system's.
 * @param gui Required non-null.
 * @param functions The clipboard, copied; NULL for the GUI's own alone, as
 * a new GUI has. What `user` points to must outlive the GUI, or be taken
 * back with NULL first.
 */
TB_API void tb_gui_set_clipboard_functions(tb_gui *gui, const tb_ui_clipboard_functions *functions);

/**
 * @brief Have a GUI cut, copy and paste through the system's clipboard, by
 * way of a window system: one call, and a desktop application's text
 * leaves the program and comes into it. Productivity layer, built from
 * tb_gui_set_clipboard_functions(), tb_clipboard_read() and
 * tb_clipboard_write().
 *
 * What it decides, each of which an application's own functions decide
 * otherwise: the clipboard is #TB_CLIPBOARD_SYSTEM and the format
 * #TB_CLIPBOARD_TEXT; pasted text has its line endings made "\n", as a
 * Windows program's "\r\n" would otherwise show; a clipboard that holds no
 * text, an image for one, pastes nothing; and a clipboard that cannot be
 * used (a Wayland compositor without one, a program that holds Windows'
 * open) leaves the GUI on its own, which tb_gui_clipboard_fell_back()
 * tells.
 *
 * @code
 * tb_gui_use_system_clipboard(gui, system);
 * @endcode
 *
 * @param gui Required non-null.
 * @param system The window system, borrowed: it must stay open while the
 * GUI uses it, so destroy the GUI first, or take it back with NULL. NULL
 * for the GUI's own clipboard alone.
 * @par Threading Stage-owned: the GUI is then used on the window system's
 * thread.
 */
TB_API void tb_gui_use_system_clipboard(tb_gui *gui, tb_window_system *system);

/** @brief Whether the last copy or paste could not use the clipboard the
 * GUI was given, and used the GUI's own: for a status bar to say so.
 * @param gui Required non-null. @return false for a GUI with only its own. */
TB_API bool tb_gui_clipboard_fell_back(const tb_gui *gui);

/* ---------------------------------------------------------------------------
 * Check buttons and radio buttons.
 * ------------------------------------------------------------------------- */

/** @brief A check button: a box ticked and cleared, Tk's `checkbutton`.
 * Properties: `text`, `variable`, `on_value`, `off_value`, `selected`,
 * `command`. */
typedef struct tb_checkbutton_desc
{
    const char *text; /**< Copied; NULL for none. */
    /** Optional: the variable it sets, of any type; it is ticked while the
     * variable holds `on_value`. None keeps its own state. */
    tb_var variable;
    const char *on_value;     /**< Its variable's value ticked, as text; NULL is "1". */
    const char *off_value;    /**< Cleared; NULL is "0". */
    tb_gui_callback *command; /**< Called after it toggles; NULL for none. */
    void *user;               /**< Given to the command. */
} tb_checkbutton_desc;

/** @brief Make a check button. A click, Space or Enter while it has the
 * focus, or tb_widget_invoke() toggles it: it sets its variable, sends
 * #TB_GUI_EVENT_CHANGED, and calls its command.
 * @param parent The widget it is made in, as its last child.
 * @param desc Optional.
 * @return None when `parent` is stale. */
TB_API tb_widget tb_checkbutton(tb_widget parent, const tb_checkbutton_desc *desc);

/** @brief A radio button: one of a group that share a variable, each with
 * its own value, Tk's `radiobutton`. Properties: `text`, `variable`,
 * `value`, `selected`, `command`. */
typedef struct tb_radiobutton_desc
{
    const char *text;         /**< Copied; NULL for none. */
    tb_var variable;          /**< The group's variable, of any type. */
    const char *value;        /**< Its value, as text, which choosing it sets; NULL is "". */
    tb_gui_callback *command; /**< Called after it is chosen; NULL for none. */
    void *user;               /**< Given to the command. */
} tb_radiobutton_desc;

/** @brief Make a radio button: chosen while its variable holds its value.
 * A click, Space, Enter, or tb_widget_invoke() chooses it; the arrow keys
 * choose the one before or after it among its siblings of its variable, and
 * move the focus there; past the first or the last, they move the focus on.
 * @param parent The widget it is made in, as its last child.
 * @param desc Optional. @return None when `parent` is stale. */
TB_API tb_widget tb_radiobutton(tb_widget parent, const tb_radiobutton_desc *desc);

/* ---------------------------------------------------------------------------
 * Entries and text boxes.
 * ------------------------------------------------------------------------- */

/** @brief An entry: a line of text to type, Tk's `entry`. Properties:
 * `text`, `variable`, `placeholder`, `show`, `width`, `max_length`,
 * `read_only`, `validate`. */
typedef struct tb_entry_desc
{
    const char *text; /**< Its first text, when it has no variable; copied. */
    /** Optional: a text variable it edits; its text is the variable's. */
    tb_var variable;
    const char *placeholder; /**< Shown dimmed while it is empty; NULL for none. */
    /** Shown for each character in place of it, Tk's `show`: "*" or "•"
     * for a password, which copying and cutting then leave alone. NULL or
     * "" shows the text. */
    const char *show;
    int32_t width;      /**< Characters of "0" it is wide; 0 is 20. */
    int32_t max_length; /**< Characters it holds at most; 0 for no limit. */
    bool read_only;     /**< Its text is selected and copied, never changed. */
    /** Optional: called before each change, Tk's `validatecommand`, after
     * its #TB_GUI_EVENT_VALIDATE bindings: the event's `text` is the text
     * proposed, and tb_gui_refuse_edit() refuses it. */
    tb_gui_callback *validate;
    void *user; /**< Given to `validate`. */
} tb_entry_desc;

/**
 * @brief Make an entry. A click gives it the focus and places the caret;
 * a drag selects, a double click selects a word. With the focus it takes
 * typed text (#TB_GUI_EVENT_TEXT), Left and Right by characters or with
 * Control by words, Home and End, Backspace and Delete, Shift with each to
 * select, and Control with A, C, X, and V to select all, copy, cut, and
 * paste through the GUI's clipboard (tb_gui_clipboard()), which is the
 * system's once the GUI is given it (tb_gui_use_system_clipboard()). Each
 * change sends
 * #TB_GUI_EVENT_CHANGED. Enter and Escape are left to its ancestors: a
 * dialog's default button and its cancel.
 * @param parent The widget it is made in, as its last child.
 * @param desc Optional. @return None when `parent` is stale.
 */
TB_API tb_widget tb_entry(tb_widget parent, const tb_entry_desc *desc);

/** @brief How a text box breaks lines. */
typedef enum tb_text_wrap
{
    TB_TEXT_WRAP_WORD, /**< Lines too long for it break between words. */
    TB_TEXT_WRAP_NONE  /**< Lines break only at line breaks; it scrolls across. */
} tb_text_wrap;

/** @brief A text box: several lines of text, read or typed, Tk's `text`.
 * Properties: `text`, `variable`, `width`, `height`, `wrap`, `max_length`,
 * `read_only`; and for an editor, `tab_spaces` (the spaces Tab types to the
 * next stop, from 1 to 16; 0 leaves Tab to the focus, and Shift with Tab
 * always moves it), `auto_indent` (Enter begins a line as far in as the
 * one before), and `keep_selection` (its selection is drawn while another
 * widget has the focus, as what a Find bar found is). */
typedef struct tb_text_box_desc
{
    const char *text;   /**< Its first text, when it has no variable; copied. */
    tb_var variable;    /**< Optional: a text variable it edits. */
    int32_t width;      /**< Characters of "0" it is wide; 0 is 40. */
    int32_t height;     /**< Lines it is high; 0 is 6. */
    tb_text_wrap wrap;  /**< How it breaks lines. */
    int32_t max_length; /**< Characters it holds at most; 0 for no limit. */
    bool read_only;     /**< Its text is read, selected, and copied, never changed. */
} tb_text_box_desc;

/**
 * @brief Make a text box. It edits as an entry does, and Enter breaks the
 * line; Up and Down move by lines, Page Up and Page Down by its height,
 * Control with Home and End to the start and the end. Text taller than it,
 * or wider when it does not wrap, scrolls to keep the caret in sight, and
 * with the wheel.
 * @param parent The widget it is made in, as its last child.
 * @param desc Optional. @return None when `parent` is stale.
 */
TB_API tb_widget tb_text_box(tb_widget parent, const tb_text_box_desc *desc);

/* What an editor makes of a text box. A text box is the primitive: text,
 * a caret, edits and their history. A code editor's colors, its gutter of
 * line numbers and its scroll bar are the application's, drawn from what
 * these functions say; nothing here knows a language.
 *
 * A text box keeps its text laid out from one update to the next, and
 * draws the rows in view alone, so a file of thousands of lines costs what
 * its window shows while it is read, and one layout when it is edited. */

/** @brief A range of a text box's text drawn in a color of its own. */
typedef struct tb_text_box_span
{
    size_t begin;  /**< The first byte. */
    size_t end;    /**< The byte after the last. */
    tb_vec4 color; /**< In place of the style's text color. */
} tb_text_box_span;

/**
 * @brief Color ranges of a text box's text: asked each time the box is
 * drawn, for the rows in view alone, so a syntax highlighter reads what is
 * seen and no more.
 * @param widget The text box.
 * @param text All of its text; borrowed for the call.
 * @param begin The first byte in view. @param end The byte after the last.
 * @param[out] spans Where to write ranges: in order, apart from one
 * another, on characters' boundaries. Ranges outside what was asked are
 * cut to it.
 * @param capacity How many may be written.
 * @param user As given.
 * @return How many were written.
 */
typedef size_t tb_text_highlighter(tb_widget widget, tb_text text, size_t begin, size_t end,
                                   tb_text_box_span *spans, size_t capacity, void *user);

/** @brief Give a text box a highlighter, or none (NULL): its text is then
 * drawn in the style's color.
 * @param text_box A text box; a stale handle gives false.
 * @param highlighter Asked for colors each time the box is drawn; NULL for none.
 * @param user Given to the highlighter; borrowed, so the caller keeps it valid while the
 * highlighter is set.
 * @return false for another kind. */
TB_API bool tb_text_box_set_highlighter(tb_widget text_box, tb_text_highlighter *highlighter,
                                        void *user);

/** @brief A row of a text box's text as it is drawn: a line, or the part
 * of a wrapped line that fits across. */
typedef struct tb_text_box_line
{
    size_t number; /**< The line it is of, from 1. */
    bool begins;   /**< It begins its line; false for a wrapped line's later rows. */
    size_t begin;  /**< The byte it begins at. */
    size_t end;    /**< The byte after its last. */
    float top;     /**< Its top, in units of the GUI. */
    float height;  /**< A row's height, in units. */
} tb_text_box_line;

/**
 * @brief The rows of a text box that are in view, from the top: what a
 * gutter of line numbers draws beside, and what a marker in the margin is
 * placed by.
 * @param text_box A text box; a stale handle gives 0.
 * @param[out] lines Required when `capacity` is more than 0.
 * @param capacity How many `lines` has room for; no more are written.
 * @return How many were written; 0 for another kind.
 */
TB_API size_t tb_text_box_lines(tb_widget text_box, tb_text_box_line *lines, size_t capacity);

/**
 * @brief How far a text box's text is scrolled, and how large it is: what
 * a scroll bar beside it shows.
 * @param text_box A text box; a stale handle gives false.
 * @param[out] offset Optional: units scrolled, across and down.
 * @param[out] content Optional: the size of all its text, in units.
 * @param[out] view Optional: the size of the part that is seen.
 * @return false for another kind.
 */
TB_API bool tb_text_box_scroll(tb_widget text_box, tb_vec2 *offset, tb_vec2 *content,
                               tb_vec2 *view);

/** @brief Scroll a text box's text, kept within it: what a scroll bar's
 * command does.
 * @param text_box A text box; a stale handle gives false.
 * @param offset Units across and down, both finite; less than 0 is 0, and more than the text has
 * to scroll is its end.
 * @return false for another kind. */
TB_API bool tb_text_box_scroll_to(tb_widget text_box, tb_vec2 offset);

/* ---------------------------------------------------------------------------
 * Spin boxes, sliders, and progress bars.
 * ------------------------------------------------------------------------- */

/** @brief Which way a slider or a progress bar runs. */
typedef enum tb_gui_orient
{
    TB_GUI_ORIENT_HORIZONTAL, /**< Across: from the left to the right. */
    TB_GUI_ORIENT_VERTICAL    /**< Down: from the top to the bottom. */
} tb_gui_orient;

/** @brief A spin box: a number typed, or stepped with its arrows, Tk's
 * `spinbox`. Properties: `value`, `variable`, `from`, `to`, `increment`,
 * `format`, `width`, `wrap`, `command`, `validate`. */
typedef struct tb_spinbox_desc
{
    tb_var variable; /**< Optional: a variable of any type it sets. */
    float from;      /**< The least value. */
    float to;        /**< The greatest; when it and `from` are 0, 100. */
    float increment; /**< A step; 0 is 1. */
    float value;     /**< Its first value, when it has no variable. */
    /** How its value is written, a `printf` conversion of a `double` such
     * as "%.2f" or "%5.1f%%"; NULL or "" writes the shortest digits. */
    const char *format;
    int32_t width;             /**< Characters of "0" its text is wide; 0 is 8. */
    bool wrap;                 /**< A step past an end goes around to the other. */
    tb_gui_callback *command;  /**< Called after a step; NULL for none. */
    void *user;                /**< Given to the command and `validate`. */
    tb_gui_callback *validate; /**< As an entry's. */
} tb_spinbox_desc;

/**
 * @brief Make a spin box. Its arrows, Up and Down, Page Up and Page Down
 * (ten steps), and the wheel step its value, within `from` and `to`. Typed
 * text is the value when Enter is pressed or it loses the focus: a number
 * kept within its range, or the value it had when the text is no number.
 * Each change sends #TB_GUI_EVENT_CHANGED.
 * @param parent The widget it is made in, as its last child.
 * @param desc Optional. @return None when `parent` is stale.
 */
TB_API tb_widget tb_spinbox(tb_widget parent, const tb_spinbox_desc *desc);

/** @brief A slider, Tk's `scale`. Properties: `value`, `variable`, `from`,
 * `to`, `resolution`, `big_increment`, `orient`, `length`, `show_value`,
 * `format`, `command`. */
typedef struct tb_scale_desc
{
    tb_var variable;     /**< Optional: a variable of any type it sets. */
    float from;          /**< Its value at the left, or the top. */
    float to;            /**< At the right, or the bottom; when it and `from` are 0, 100. */
    float resolution;    /**< Values are rounded to multiples of it from `from`; 0 for none. */
    float big_increment; /**< Page Up's and Page Down's step; 0 is a tenth of the range. */
    float value;         /**< Its first value, when it has no variable. */
    tb_gui_orient orient;
    float length;    /**< Its track's length, in units; 0 is 160. */
    bool show_value; /**< Its value is written beside the track. */
    /** How its value is written, as a spin box's; NULL or "" writes the
     * digits of its resolution. */
    const char *format;
    tb_gui_callback *command; /**< Called after its value changes; NULL for none. */
    void *user;               /**< Given to the command. */
} tb_scale_desc;

/**
 * @brief Make a slider. A press on its track moves its handle there and
 * gives it the focus, and a drag moves it; the arrows along it, Left or Up
 * toward `from`, Right or Down toward `to`, step by its resolution (or a
 * hundredth of the range), and those across it move the focus on; Page Up
 * and Page Down step by its big increment, Home and End to its ends. Each
 * change sends #TB_GUI_EVENT_CHANGED.
 * @param parent The widget it is made in, as its last child.
 * @param desc Optional. @return None when `parent` is stale.
 */
TB_API tb_widget tb_scale(tb_widget parent, const tb_scale_desc *desc);

/** @brief Whether a progress bar shows how far, or only that work goes on. */
typedef enum tb_progress_bar_mode
{
    TB_PROGRESS_DETERMINATE,  /**< Filled as far as its value is to its maximum. */
    TB_PROGRESS_INDETERMINATE /**< A block that moves to and fro, by tb_gui_update()'s time. */
} tb_progress_bar_mode;

/** @brief A progress bar, Tk's `ttk.Progressbar`. Properties: `value`,
 * `variable`, `maximum`, `mode`, `orient`, `length`. */
typedef struct tb_progressbar_desc
{
    tb_var variable; /**< Optional: a variable of any type it shows. */
    float maximum;   /**< Its value full; 0 is 100. */
    float value;     /**< Its value, when it has no variable. */
    tb_progress_bar_mode mode;
    tb_gui_orient orient;
    float length; /**< Units long; 0 is 160. */
} tb_progressbar_desc;

/** @brief Make a progress bar; it takes no input.
 * @param parent The widget it is made in, as its last child.
 * @param desc Optional.
 * @return None when `parent` is stale. */
TB_API tb_widget tb_progressbar(tb_widget parent, const tb_progressbar_desc *desc);

/* ---------------------------------------------------------------------------
 * Combo boxes.
 * ------------------------------------------------------------------------- */

/** @brief A combo box: one of a list of values, chosen from a list that
 * drops down, Tk's `ttk.Combobox` in its read-only state. Properties:
 * `values`, `current`, `variable`, `width`, `height`, `command`. */
typedef struct tb_combobox_desc
{
    const char *const *values; /**< Its values, copied; NULL for none. */
    size_t value_count;        /**< How many. */
    /** Optional: a text variable, which holds the value chosen, or an
     * integer one, which holds its index. */
    tb_var variable;
    int32_t current;          /**< The index chosen, when it has no variable; -1 for none. */
    int32_t width;            /**< Characters of "0" wide; 0 is as wide as its widest value. */
    int32_t height;           /**< Values the list shows at once; 0 is 8. */
    tb_gui_callback *command; /**< Called after a value is chosen; NULL for none. */
    void *user;               /**< Given to the command. */
} tb_combobox_desc;

/**
 * @brief Make a combo box. A click, Space, Enter, or Alt+Down opens its
 * list over every widget; there the mouse or Up and Down pick a value, and
 * a click, Enter, or Space chooses it, and Escape, Alt+Up, a click
 * outside, or the loss of the focus closes it. Closed and engaged
 * (tb_widget_engaged()), Up and Down choose the value before or after;
 * reached by navigation, they move the focus on. The wheel chooses while
 * it has the focus. Each choice sends #TB_GUI_EVENT_CHANGED.
 *
 * Its `values` property is its values as text, one a line.
 * @param parent The widget it is made in, as its last child.
 * @param desc Optional. @return None when `parent` is stale.
 */
TB_API tb_widget tb_combobox(tb_widget parent, const tb_combobox_desc *desc);

/** @brief Whether a combo box's list is open.
 * @param widget A combo box.
 * @return true while its list is open; false for a stale handle or another kind. */
TB_API bool tb_combobox_open(tb_widget widget);

/** @brief The engine's kinds of value widgets.
 * @return The check button's kind, with static storage duration; never NULL.
 * @par Threading Thread-safe. */
TB_API const tb_widget_class *tb_checkbutton_class(void);
/** @brief See tb_checkbutton_class().
 * @return The radio button's kind, with static storage duration; never NULL.
 * @par Threading Thread-safe. */
TB_API const tb_widget_class *tb_radiobutton_class(void);
/** @brief See tb_checkbutton_class().
 * @return The entry's kind, with static storage duration; never NULL.
 * @par Threading Thread-safe. */
TB_API const tb_widget_class *tb_entry_class(void);
/** @brief See tb_checkbutton_class().
 * @return The text box's kind, with static storage duration; never NULL.
 * @par Threading Thread-safe. */
TB_API const tb_widget_class *tb_text_box_class(void);
/** @brief See tb_checkbutton_class().
 * @return The spin box's kind, with static storage duration; never NULL.
 * @par Threading Thread-safe. */
TB_API const tb_widget_class *tb_spinbox_class(void);
/** @brief See tb_checkbutton_class().
 * @return The slider's kind, with static storage duration; never NULL.
 * @par Threading Thread-safe. */
TB_API const tb_widget_class *tb_scale_class(void);
/** @brief See tb_checkbutton_class().
 * @return The progress bar's kind, with static storage duration; never NULL.
 * @par Threading Thread-safe. */
TB_API const tb_widget_class *tb_progressbar_class(void);
/** @brief See tb_checkbutton_class().
 * @return The combo box's kind, with static storage duration; never NULL.
 * @par Threading Thread-safe. */
TB_API const tb_widget_class *tb_combobox_class(void);

/* ---------------------------------------------------------------------------
 * Scroll frames and scroll bars.
 * ------------------------------------------------------------------------- */

/** @brief A scroll frame: a frame whose grid is laid out at its natural
 * size, or the frame's, whichever is larger, and seen through the frame,
 * scrolled by the wheel (Shift for across) and by bars shown where the grid
 * is larger. Properties: `width`, `height`, `xscroll`, `yscroll`, `border`,
 * `offset`. */
typedef struct tb_scrollframe_desc
{
    /** Units across it wants; 0 is its grid's width. */
    float width;
    /** Units down it wants; 0 is its grid's height. */
    float height;
    bool no_xscroll; /**< Its grid is as wide as it, and never scrolls across. */
    bool no_yscroll; /**< Its grid is as tall as it, and never scrolls down. */
    bool border;     /**< Outlined with its style's border. */
} tb_scrollframe_desc;

/** @brief Make a scroll frame; grid its children in it as in a frame.
 * @param parent The widget it is made in, as its last child.
 * @param desc Optional; NULL is zero. @return None when `parent` is stale. */
TB_API tb_widget tb_scrollframe(tb_widget parent, const tb_scrollframe_desc *desc);

/** @brief A scroll bar alone, Tk's `scrollbar`: a thumb that shows the part
 * of something seen, from `first` to `last` as fractions of it, dragged,
 * paged by a press on its track, or turned by the wheel, which calls its
 * `command`; the command reads where it is (tb_scrollbar_get()) and
 * scrolls what it is for. Properties: `orient`, `first`, `last`, `command`. */
typedef struct tb_scrollbar_desc
{
    tb_gui_orient orient;     /**< Horizontal unless chosen. */
    tb_gui_callback *command; /**< Called when it is moved; NULL for none. */
    void *user;               /**< Given to the command. */
} tb_scrollbar_desc;

/** @brief Make a scroll bar, showing all, 0 to 1.
 * @param parent The widget it is made in, as its last child.
 * @param desc Optional.
 * @return None when `parent` is stale. */
TB_API tb_widget tb_scrollbar(tb_widget parent, const tb_scrollbar_desc *desc);

/** @brief Show the part of something seen, Tk's `set`, without calling the
 * command.
 * @param scrollbar A scroll bar.
 * @param first Where the part seen begins, as a fraction of the whole: 0 to `last`.
 * @param last Where it ends: `first` to 1.
 * @return false for a stale handle or another kind, or fractions
 * not within 0 and 1 and in order. */
TB_API bool tb_scrollbar_set(tb_widget scrollbar, float first, float last);

/** @brief The part shown.
 * @param scrollbar A scroll bar.
 * @param[out] first Required. @param[out] last
 * Required. @return false for a stale handle or another kind. */
TB_API bool tb_scrollbar_get(tb_widget scrollbar, float *first, float *last);

/* ---------------------------------------------------------------------------
 * Lists.
 * ------------------------------------------------------------------------- */

/** @brief How a list's items are chosen, Tk's `selectmode`. */
typedef enum tb_listbox_selectmode
{
    /** One item, which follows the mouse dragged and the arrows. */
    TB_LISTBOX_BROWSE,
    /** One item, chosen by a click or the arrows. */
    TB_LISTBOX_SINGLE,
    /** Any items, each click turning one on or off; the arrows move the
     * active item, and Space turns it. */
    TB_LISTBOX_MULTIPLE,
    /** A range, as file lists have it: a click chooses one, Shift a range
     * from the last chosen, Control turns one on or off. */
    TB_LISTBOX_EXTENDED
} tb_listbox_selectmode;

/** @brief A list box, Tk's `listbox`: lines of text, chosen by the mouse or
 * the keyboard (the arrows, Page Up and Down, Home and End, Space, and
 * Control+A in the modes of many). It takes the focus on a click and by
 * Tab. Only the rows that can be seen are drawn, so lists of many thousands
 * of items cost what their window does. Properties: `items` (the items, a
 * line each), `selectmode`, `width`, `height`, `offset`, `command`. */
typedef struct tb_listbox_desc
{
    tb_listbox_selectmode selectmode; /**< Browse unless chosen. */
    float width;                      /**< Units across; 0 is ten ems. */
    /** Rows it shows, scrolling the rest; 0 shows every row, for a list in
     * a scroll frame. */
    int32_t height;
    /** Called when the selection changes by the mouse or the keyboard, Tk's
     * `<<ListboxSelect>>`; NULL for none. */
    tb_gui_callback *command;
    void *user;               /**< Given to the command. */
    const char *const *items; /**< Its first items, copied; NULL for none. */
    size_t item_count;        /**< How many. */
} tb_listbox_desc;

/** @brief Make a list box.
 * @param parent The widget it is made in, as its last child.
 * @param desc Optional. @return None when `parent` is stale. */
TB_API tb_widget tb_listbox(tb_widget parent, const tb_listbox_desc *desc);

/** @brief Insert an item before another.
 * @param listbox A list box.
 * @param index Where; past the end,
 * or SIZE_MAX, is at the end. @param text Required; copied; one line.
 * @return Where it was put; SIZE_MAX for a stale handle or another kind. */
TB_API size_t tb_listbox_insert(tb_widget listbox, size_t index, const char *text);

/** @brief Delete `count` items from `first`, as many as there are.
 * @param listbox A list box; a stale handle or another kind deletes none.
 * @param first The first item deleted; past the end deletes none.
 * @param count How many; more than there are from `first` deletes those there are.
 * @return How many were deleted. */
TB_API size_t tb_listbox_delete(tb_widget listbox, size_t first, size_t count);

/** @brief How many items a list has; 0 for a stale handle or another kind.
 * @param listbox A list box.
 * @return The count; 0 for a stale handle or another kind. */
TB_API size_t tb_listbox_size(tb_widget listbox);

/** @brief An item's text.
 * @param listbox A list box; a stale handle or another kind gives empty text.
 * @param index The item's index, from 0.
 * @return Borrowed until the items change; empty
 * past the end. */
TB_API tb_text tb_listbox_get(tb_widget listbox, size_t index);

/** @brief Choose an item or not, without calling the command; choosing one
 * in a mode of one leaves it alone chosen.
 * @param listbox A list box; a stale handle or another kind gives false.
 * @param index The item's index, from 0.
 * @param selected Whether it is chosen after the call.
 * @return false past the end. */
TB_API bool tb_listbox_select(tb_widget listbox, size_t index, bool selected);

/** @brief Choose no item.
 * @param listbox A list box; a stale handle or another kind does nothing. */
TB_API void tb_listbox_clear_selection(tb_widget listbox);

/** @brief Whether an item is chosen.
 * @param listbox A list box.
 * @param index The item's index, from 0.
 * @return Whether it is chosen; false past the end, and for a stale handle or another kind. */
TB_API bool tb_listbox_selected(tb_widget listbox, size_t index);

/**
 * @brief The items chosen, in order, Tk's `curselection`.
 * @param listbox A list box; a stale handle or another kind gives 0.
 * @param[out] indices Optional when `capacity` is 0; the first `capacity`.
 * @param capacity How many indices `indices` has room for; no more are written.
 * @return How many are chosen, which may be more than `capacity`.
 */
TB_API size_t tb_listbox_selection(tb_widget listbox, size_t *indices, size_t capacity);

/** @brief The active item, which the keyboard moves; SIZE_MAX when the list
 * is empty.
 * @param listbox A list box.
 * @return Its index; SIZE_MAX when the list is empty, and for a stale handle or another kind. */
TB_API size_t tb_listbox_active(tb_widget listbox);

/** @brief Make an item the active one.
 * @param listbox A list box; a stale handle or another kind gives false.
 * @param index The item's index, from 0.
 * @return false past the end. */
TB_API bool tb_listbox_activate(tb_widget listbox, size_t index);

/** @brief Scroll the list, and each ancestor that scrolls, to show an item.
 * @param listbox A list box; a stale handle or another kind gives false.
 * @param index The item's index, from 0.
 * @return false past the end. */
TB_API bool tb_listbox_see(tb_widget listbox, size_t index);

/** @brief The item nearest a height, in units of the GUI, Tk's `nearest`.
 * @param listbox A list box; a stale handle or another kind gives SIZE_MAX.
 * @param y The height, as an event's `position.y` is, against the list where it was last laid out;
 * above the first item gives the first, and below the last gives the last.
 * @return SIZE_MAX for an empty list. */
TB_API size_t tb_listbox_nearest(tb_widget listbox, float y);

/** @brief Draw an item's text in a color of its own, as a log's lines are
 * colored by their severity, Tk's `itemconfigure -foreground`.
 * @param listbox A list box; a stale handle or another kind gives false.
 * @param index The item's index, from 0.
 * @param color Copied; NULL gives the item the style's color again.
 * @return false past the end. */
TB_API bool tb_listbox_set_item_color(tb_widget listbox, size_t index, const tb_vec4 *color);

/** @brief An item's own color.
 * @param listbox A list box; a stale handle or another kind gives false.
 * @param index The item's index, from 0; past the end gives false.
 * @param[out] color Required; written when it
 * has one. @return false for an item drawn in the style's color. */
TB_API bool tb_listbox_item_color(tb_widget listbox, size_t index, tb_vec4 *color);

/* ---------------------------------------------------------------------------
 * Menus.
 * ------------------------------------------------------------------------- */

/** @brief What an item of a menu is. */
typedef enum tb_menu_item_kind
{
    TB_MENU_ITEM_COMMAND,  /**< Calls its command. */
    TB_MENU_ITEM_CHECK,    /**< Turned on and off, then calls its command. */
    TB_MENU_ITEM_RADIO,    /**< On, with the others of its group off, then calls its command. */
    TB_MENU_ITEM_CASCADE,  /**< Opens another menu beside it. */
    TB_MENU_ITEM_SEPARATOR /**< A line between items. */
} tb_menu_item_kind;

/** @brief An item to add to a menu. Zero is a command of no label. */
typedef struct tb_menu_item_desc
{
    tb_menu_item_kind kind;
    /** Its label, copied; `&` marks its mnemonic, the letter that chooses
     * it from the keyboard and is underlined ("&Open"); `&&` is an
     * ampersand. NULL for none. */
    const char *label;
    /** Text shown at its right, as "Ctrl+O"; copied; NULL for none. In a
     * menu of a menu bar, the key it names chooses the item
     * (tb_gui_parse_accelerator(), tb_menubar()). */
    const char *accelerator;
    tb_gui_callback *command; /**< Called when it is chosen; NULL for none. */
    void *user;               /**< Given to the command. */
    bool checked;             /**< A check or radio item's first state. */
    int32_t group;            /**< A radio item's group, within its menu. */
    /** A cascade's menu: a child of this menu, made by tb_menu(). */
    tb_widget submenu;
    bool disabled; /**< Shown dimmed, and never chosen. */
} tb_menu_item_desc;

/**
 * @brief Make a menu, Tk's `menu`: a column of items, shown as a popup by
 * a menu bar, by a cascade of another menu, or at a point as a context menu
 * (tb_menu_popup()). The mouse lights the item under it and a click chooses
 * it; the arrows move between items, Right opens a cascade and Left closes
 * it, Enter or Space chooses, a mnemonic's letter chooses its item, and
 * Escape closes the menu in front. Choosing an item closes every menu,
 * then calls its command; a cascade opens instead.
 * @param parent The menu bar or menu it opens from, or the widget it is a
 * context menu of: keys a menu does not use go to it.
 * @return None when `parent` is stale.
 */
TB_API tb_widget tb_menu(tb_widget parent);

/** @brief Add an item at the end of a menu.
 * @param menu A menu.
 * @param item Required.
 * @return Its index; SIZE_MAX for a stale handle or another kind. */
TB_API size_t tb_menu_add(tb_widget menu, const tb_menu_item_desc *item);

/** @brief How many items a menu has, separators counted.
 * @param menu A menu.
 * @return The count; 0 for a stale handle or another kind. */
TB_API size_t tb_menu_item_count(tb_widget menu);

/** @brief Whether a check or radio item is on.
 * @param menu A menu.
 * @param index The item's index, from 0, as tb_menu_add() gave it.
 * @return Whether it is on; false past the end, and for a stale handle or another kind. */
TB_API bool tb_menu_item_checked(tb_widget menu, size_t index);

/** @brief Turn a check or radio item on or off, without calling its
 * command.
 * @param menu A menu; a stale handle or another kind gives false.
 * @param index The item's index, from 0, as tb_menu_add() gave it.
 * @param checked On or off. A radio item turned on turns the others of its group off, as a click
 * does; one turned off leaves them as they are.
 * @return false past the end, and for an item that is neither a check nor a radio item, which is
 * left as it is. */
TB_API bool tb_menu_set_checked(tb_widget menu, size_t index, bool checked);

/** @brief Enable an item or disable it.
 * @param menu A menu; a stale handle or another kind gives false.
 * @param index The item's index, from 0, as tb_menu_add() gave it.
 * @param enabled false shows it dimmed, and it is never chosen.
 * @return false past the end. */
TB_API bool tb_menu_set_item_enabled(tb_widget menu, size_t index, bool enabled);

/** @brief The item lit, by the mouse or the arrows; SIZE_MAX for none.
 * @param menu A menu.
 * @return Its index; SIZE_MAX for none, and for a stale handle or another kind. */
TB_API size_t tb_menu_active(tb_widget menu);

/** @brief Choose an item as a click does.
 * @param menu A menu; a stale handle or another kind gives false.
 * @param index The item's index, from 0, as tb_menu_add() gave it.
 * @return false past the end, or
 * for a separator or a disabled item. */
TB_API bool tb_menu_invoke(tb_widget menu, size_t index);

/** @brief Show a menu as a context menu, its top left at a point, after
 * closing the popups shown.
 * @param menu A menu.
 * @param position Units of the GUI: the
 * event's `position`. @return false for a stale handle or another kind. */
TB_API bool tb_menu_popup(tb_widget menu, tb_vec2 position);

/** @brief Make a menu bar: a row of titles, each of which opens its menu
 * below it when pressed. With a menu open, the mouse over another title
 * opens its menu, and Left and Right go from menu to menu.
 *
 * A menu bar that is shown answers the keyboard for its window, the
 * productivity layer's part, which its `accelerators` property turns off:
 * a key that nothing with the focus used chooses the item whose
 * accelerator it is (tb_gui_invoke_accelerator()); Alt alone opens its
 * first menu; and Alt with a title's mnemonic opens that title's.
 * Property: `accelerators`.
 * @param parent The widget it is made in, as its last child.
 * @return None when `parent` is stale. */
TB_API tb_widget tb_menubar(tb_widget parent);

/**
 * @brief Read an accelerator's text, as menus write them, into a key and
 * its modifiers: "Ctrl+S", "Ctrl+Shift+Z", "Alt+Enter", "F5", "Del".
 *
 * Words are joined by `+` or `-`, in any case: the modifiers Ctrl
 * (Control), Shift, Alt (Option, Opt) and Cmd (Command, Super, Win, Meta),
 * then one key: a letter, a digit, F1 to F12, or Del, Delete, Ins, Insert,
 * Esc, Escape, Enter, Return, Space, Tab, Backspace, Home, End, PgUp,
 * PageUp, PgDn, PageDown, Up, Down, Left, Right, or a grave accent.
 *
 * @param text Required.
 * @param[out] key Required; #TB_KEY_UNKNOWN when it is not read.
 * @param[out] modifiers Required; #tb_modifier bits.
 * @return false for text that names no key, two keys, or a word that is
 * neither.
 * @par Threading Thread-safe.
 */
TB_API bool tb_gui_parse_accelerator(const char *text, tb_key *key, uint32_t *modifiers);

/**
 * @brief Choose the menu item whose accelerator a key is, among the menus
 * of the menu bars shown, and those they cascade to: the primitive a menu
 * bar's keys are made of, for an application that routes keys itself.
 * Control and Command are one, so "Ctrl+S" is Command+S on a Mac. With a
 * modal widget shown, only menu bars inside it are asked.
 * @param gui Required.
 * @param key The key that went down.
 * @param modifiers #tb_modifier bits held with the key.
 * @return Whether an item was chosen: its command has been called.
 */
TB_API bool tb_gui_invoke_accelerator(tb_gui *gui, tb_key key, uint32_t modifiers);

/** @brief Add a title to a menu bar, at its end.
 * @param menubar A menu bar.
 * @param label Required;
 * copied; `&` marks its mnemonic. @param menu Its menu, a child of the
 * menu bar. @return Its index; SIZE_MAX for a stale handle or another kind. */
TB_API size_t tb_menubar_add(tb_widget menubar, const char *label, tb_widget menu);

/* ---------------------------------------------------------------------------
 * Tooltips.
 * ------------------------------------------------------------------------- */

/** @brief A tooltip: text shown below the mouse when it has rested on a
 * widget for a while, as a passive popup, and hidden when it moves to
 * another widget, a button is pressed, or a key goes down. The widget's
 * children without a tooltip of their own show its. Properties: `text`,
 * `delay`. */
typedef struct tb_tooltip_desc
{
    const char *text; /**< Copied; NULL or empty shows none, unless it has children. */
    float delay;      /**< Seconds the mouse rests first; 0 is the theme's. */
    /** Optional: called just before the tooltip is shown, and again when
     * the mouse or the focus moves to another widget it is the tooltip of,
     * with that widget as the event's `target`: where a tooltip of many
     * widgets, a grid of items, fills in what it says. */
    tb_gui_callback *command;
    void *user; /**< Given to the command. */
} tb_tooltip_desc;

/**
 * @brief Give a widget a tooltip: a child of it, never in its grid.
 *
 * A tooltip is text, or a card of the application's own: widgets gridded
 * in the tooltip itself are shown in it, under its text when it has one, so
 * an item's tooltip is a title, lines of numbers and a picture. Neither it
 * nor what is in it ever takes the mouse or the keys. Properties: `text`,
 * `delay`, `command`.
 *
 * @param widget The widget it is the tooltip of, and is made in as its last child.
 * @param desc Optional. @return The tooltip; none when `widget` is stale.
 */
TB_API tb_widget tb_tooltip(tb_widget widget, const tb_tooltip_desc *desc);

/** @brief The kinds of the containers and overlays.
 * @return The kind, with static storage duration; never NULL.
 * @par Threading Thread-safe. */
TB_API const tb_widget_class *tb_scrollframe_class(void);
/** @brief See tb_scrollframe_class().
 * @return The kind, with static storage duration; never NULL.
 * @par Threading Thread-safe. */
TB_API const tb_widget_class *tb_scrollbar_class(void);
/** @brief See tb_scrollframe_class().
 * @return The kind, with static storage duration; never NULL.
 * @par Threading Thread-safe. */
TB_API const tb_widget_class *tb_listbox_class(void);
/** @brief See tb_scrollframe_class().
 * @return The kind, with static storage duration; never NULL.
 * @par Threading Thread-safe. */
TB_API const tb_widget_class *tb_menu_class(void);
/** @brief See tb_scrollframe_class().
 * @return The kind, with static storage duration; never NULL.
 * @par Threading Thread-safe. */
TB_API const tb_widget_class *tb_menubar_class(void);
/** @brief See tb_scrollframe_class().
 * @return The kind, with static storage duration; never NULL.
 * @par Threading Thread-safe. */
TB_API const tb_widget_class *tb_tooltip_class(void);

/* ---------------------------------------------------------------------------
 * Trees.
 * ------------------------------------------------------------------------- */

/** @brief An item of a tree view: an id, never reused while the tree
 * lives. #TB_TREE_ROOT is the root, the parent of the items at the top. */
typedef uint32_t tb_tree_item;

/** @brief The root of a tree view: no item. */
#define TB_TREE_ROOT 0u

/** @brief The tree's own column, before the columns of values. */
#define TB_TREEVIEW_TREE_COLUMN SIZE_MAX

/** @brief A tree view, after Tk's `ttk.Treeview`: items in a hierarchy,
 * each with its text in the tree's column and a value in each other
 * column, under headings whose right edges are dragged to resize them. An
 * item with children shows a mark, pressed to open or close it, as a double
 * click does. It takes the focus on a click and by Tab; the arrows, Page Up
 * and Down, Home, and End move, Right opens an item or goes into it, Left
 * closes it or goes to its parent, and Space chooses. Its items are data,
 * not widgets: only the rows seen are drawn. Where it is `editable`, F2
 * renames the focus item in place; where it is `reorderable`, an item is
 * dragged to another parent or another place among its siblings.
 * Properties: `selectmode`, `height`, `no_headings`, `heading`, `offset`,
 * `editable`, `reorderable`, `command`, `open_command`, `edit_command`,
 * `move_command`. */
typedef struct tb_treeview_desc
{
    /** How items are chosen, as a list's are (#tb_listbox_selectmode). */
    tb_listbox_selectmode selectmode;
    /** Rows it shows, scrolling the rest; 0 shows every row. */
    int32_t height;
    bool no_headings;    /**< Its headings are not shown. */
    const char *heading; /**< The tree's column's heading; copied; NULL for none. */
    float tree_width;    /**< Units the tree's column is wide; 0 is 200. */
    /** Called when the user changes the selection, Tk's `<<TreeviewSelect>>`. */
    tb_gui_callback *command;
    /** Called when the user opens or closes an item, which is then the
     * focus item, Tk's `<<TreeviewOpen>>` and `<<TreeviewClose>>`. */
    tb_gui_callback *open_command;
    void *user; /**< Given to every command. */
    /** F2 renames the focus item in place, as tb_treeview_edit() does. */
    bool editable;
    /** Items are dragged to another parent or place: see tb_treeview_move(). */
    bool reorderable;
    /** Called when a rename is about to be taken, with the new text as the
     * event's `text`: tb_treeview_editing() says which item, and
     * tb_gui_refuse_edit() refuses the text, which keeps the editor open. */
    tb_gui_callback *edit_command;
    /** Called when an item dragged is about to be moved:
     * tb_treeview_pending_move() says where to, and
     * tb_treeview_refuse_move() leaves it where it is. */
    tb_gui_callback *move_command;
} tb_treeview_desc;

/** @brief Make a tree view, with its tree's column only.
 * @param parent The widget it is made in, as its last child.
 * @param desc Optional. @return None when `parent` is stale. */
TB_API tb_widget tb_treeview(tb_widget parent, const tb_treeview_desc *desc);

/** @brief A column of values, after the tree's. */
typedef struct tb_treeview_column_desc
{
    const char *heading; /**< Copied; NULL for none. */
    float width;         /**< Units; 0 is 100. */
    float minwidth;      /**< The least it is dragged to; 0 is 20. */
} tb_treeview_column_desc;

/** @brief Add a column of values at the right.
 * @param treeview A tree view.
 * @param desc Optional.
 * @return Its index among the columns of values, from 0; SIZE_MAX for a
 * stale handle, another kind, or a width or a least width that is negative
 * or not a number. */
TB_API size_t tb_treeview_add_column(tb_widget treeview, const tb_treeview_column_desc *desc);

/** @brief A column's width, in units.
 * @param treeview A tree view; a stale handle or another kind gives 0.
 * @param column An index from
 * tb_treeview_add_column(), or #TB_TREEVIEW_TREE_COLUMN. @return 0 for
 * none. */
TB_API float tb_treeview_column_width(tb_widget treeview, size_t column);

/** @brief Set a column's width, at least its least.
 * @param treeview A tree view; a stale handle or another kind gives false.
 * @param column An index from tb_treeview_add_column(), or #TB_TREEVIEW_TREE_COLUMN.
 * @param width Units of the GUI; less than the column's least gives its least, and one that is not
 * finite gives false.
 * @return false for none. */
TB_API bool tb_treeview_set_column_width(tb_widget treeview, size_t column, float width);

/** @brief An item to insert. */
typedef struct tb_tree_item_desc
{
    const char *text; /**< In the tree's column; copied; NULL for none. */
    /** One for each column of values, copied; NULL for none. Not checked
     * against the columns added: values past them are kept, and shown once
     * their columns are added (tb_treeview_set_value()). */
    const char *const *values;
    size_t value_count; /**< How many. */
    bool open;          /**< Its children are shown. */
} tb_tree_item_desc;

/**
 * @brief Insert an item, Tk's `insert`.
 * @param treeview A tree view.
 * @param parent #TB_TREE_ROOT, or an item.
 * @param index Before which child of the parent; past the last, or
 * SIZE_MAX, is at the end.
 * @param desc Optional.
 * @return The item; #TB_TREE_ROOT for a stale handle, another kind, or a
 * parent that is not there.
 */
TB_API tb_tree_item tb_treeview_insert(tb_widget treeview, tb_tree_item parent, size_t index,
                                       const tb_tree_item_desc *desc);

/** @brief Delete an item and every item in it.
 * @param treeview A tree view; a stale handle or another kind gives false.
 * @param item The item, by the id tb_treeview_insert() gave it.
 * @return false for the root
 * or an item not there. */
TB_API bool tb_treeview_delete(tb_widget treeview, tb_tree_item item);

/** @brief Whether an item is there; false for the root.
 * @param treeview A tree view.
 * @param item Any id; one never given, or of an item deleted, is not there.
 * @return Whether the item is there; false for the root, and for a stale handle or another kind. */
TB_API bool tb_treeview_exists(tb_widget treeview, tb_tree_item item);

/** @brief An item's parent; #TB_TREE_ROOT for the items at the top, and
 * for none.
 * @param treeview A tree view.
 * @param item The item, by the id tb_treeview_insert() gave it.
 * @return Its parent; #TB_TREE_ROOT for the items at the top, for the root or an item not there,
 * and for a stale handle or another kind. */
TB_API tb_tree_item tb_treeview_parent(tb_widget treeview, tb_tree_item item);

/** @brief An item's first child, or the root's; #TB_TREE_ROOT for none.
 * @param treeview A tree view.
 * @param item An item, or #TB_TREE_ROOT for the first item at the top.
 * @return The child; #TB_TREE_ROOT for an item with no child or not there, and for a stale handle
 * or another kind. */
TB_API tb_tree_item tb_treeview_first_child(tb_widget treeview, tb_tree_item item);

/** @brief The child of its parent after an item; #TB_TREE_ROOT for none.
 * @param treeview A tree view.
 * @param item The item, by the id tb_treeview_insert() gave it.
 * @return The sibling; #TB_TREE_ROOT for its parent's last child, for the root or an item not
 * there, and for a stale handle or another kind. */
TB_API tb_tree_item tb_treeview_next_sibling(tb_widget treeview, tb_tree_item item);

/** @brief An item's text.
 * @param treeview A tree view; a stale handle or another kind gives empty text.
 * @param item The item; the root, or one not there, gives empty text.
 * @return Borrowed until it changes; empty for none. */
TB_API tb_text tb_treeview_text(tb_widget treeview, tb_tree_item item);

/** @brief Set an item's text.
 * @param treeview A tree view; a stale handle or another kind gives false.
 * @param item The item; the root, or one not there, gives false.
 * @param text Required; copied. @return false
 * for none. */
TB_API bool tb_treeview_set_text(tb_widget treeview, tb_tree_item item, const char *text);

/** @brief An item's value in a column of values.
 * @param treeview A tree view; a stale handle or another kind gives empty text.
 * @param item The item; the root, or one not there, gives empty text.
 * @param column A column of values, from 0, as tb_treeview_add_column() counts them; empty where
 * the item has no value.
 * @return Borrowed until it
 * changes; empty for none. */
TB_API tb_text tb_treeview_value(tb_widget treeview, tb_tree_item item, size_t column);

/** @brief Set an item's value in a column of values.
 * @param treeview A tree view; a stale handle or another kind gives false.
 * @param item The item; the root, or one not there, gives false.
 * @param column A column of values, from 0, as tb_treeview_add_column() counts them; UINT32_MAX or
 * more gives false. It is not checked against the columns added: a value past them is kept, the
 * item's values growing to it, and shown once its column is added.
 * @param text Required;
 * copied. @return false for none. */
TB_API bool tb_treeview_set_value(tb_widget treeview, tb_tree_item item, size_t column,
                                  const char *text);

/** @brief Open an item, showing its children, or close it, without the
 * open command.
 * @param treeview A tree view; a stale handle or another kind gives false.
 * @param item The item; the root, or one not there, gives false.
 * @param open true shows its children; false hides them.
 * @return false for none. */
TB_API bool tb_treeview_set_open(tb_widget treeview, tb_tree_item item, bool open);

/** @brief Whether an item is open.
 * @param treeview A tree view.
 * @param item The item, by the id tb_treeview_insert() gave it.
 * @return Whether it is open; true for the root; false for an item not there, and for a stale
 * handle or another kind. */
TB_API bool tb_treeview_is_open(tb_widget treeview, tb_tree_item item);

/** @brief Choose an item or not, without the command; choosing one in a
 * mode of one leaves it alone chosen.
 * @param treeview A tree view; a stale handle or another kind gives false.
 * @param item The item; the root, or one not there, gives false.
 * @param selected Whether it is chosen after the call.
 * @return false for none. */
TB_API bool tb_treeview_select(tb_widget treeview, tb_tree_item item, bool selected);

/** @brief Choose no item.
 * @param treeview A tree view; a stale handle or another kind does nothing. */
TB_API void tb_treeview_clear_selection(tb_widget treeview);

/** @brief Whether an item is chosen.
 * @param treeview A tree view.
 * @param item The item, by the id tb_treeview_insert() gave it.
 * @return Whether it is chosen; false for the root or an item not there, and for a stale handle or
 * another kind. */
TB_API bool tb_treeview_selected(tb_widget treeview, tb_tree_item item);

/** @brief The items chosen, in the order made.
 * @param treeview A tree view; a stale handle or another kind gives 0.
 * @param[out] items Optional
 * when `capacity` is 0.
 * @param capacity How many items `items` has room for; no more are written, though more may be
 * chosen and counted.
 * @return How many are chosen. */
TB_API size_t tb_treeview_selection(tb_widget treeview, tb_tree_item *items, size_t capacity);

/** @brief The item the keyboard is at, Tk's `focus`; #TB_TREE_ROOT for none.
 * @param treeview A tree view.
 * @return The item; #TB_TREE_ROOT for none, and for a stale handle or another kind. */
TB_API tb_tree_item tb_treeview_focus_item(tb_widget treeview);

/** @brief Put the keyboard at an item.
 * @param treeview A tree view; a stale handle or another kind gives false.
 * @param item The item; the root, or one not there, gives false.
 * @return false for none. */
TB_API bool tb_treeview_set_focus_item(tb_widget treeview, tb_tree_item item);

/** @brief Open an item's ancestors, and scroll the tree, and each ancestor
 * that scrolls, to show it, Tk's `see`.
 * @param treeview A tree view; a stale handle or another kind gives false.
 * @param item The item; the root, or one not there, gives false.
 * @return false for none. */
TB_API bool tb_treeview_see(tb_widget treeview, tb_tree_item item);

/** @brief The item whose row is at a height, in units of the GUI, Tk's
 * `identify row`; #TB_TREE_ROOT for none.
 * @param treeview A tree view.
 * @param y The height, as an event's `position.y` is, against the tree where it was last laid out.
 * @return The item; #TB_TREE_ROOT for a height at which no row is seen, and for a stale handle or
 * another kind. */
TB_API tb_tree_item tb_treeview_identify_row(tb_widget treeview, float y);

/**
 * @brief Move an item, with every item in it, to another parent or another
 * place among its siblings, Tk's `move`. Its id, its text and whether it is
 * chosen stay as they are.
 * @param treeview A tree view; a stale handle or another kind gives false.
 * @param item The item to move, by the id tb_treeview_insert() gave it.
 * @param parent #TB_TREE_ROOT, or an item that is neither the item moved
 * nor inside it.
 * @param index Before which child of the parent, the item itself not
 * counted; past the last, or SIZE_MAX, is at the end.
 * @return false for the root, an item or a parent not there, or a parent
 * inside the item.
 */
TB_API bool tb_treeview_move(tb_widget treeview, tb_tree_item item, tb_tree_item parent,
                             size_t index);

/** @brief An item's place among its parent's children, from 0, Tk's
 * `index`; SIZE_MAX for the root or an item not there.
 * @param treeview A tree view.
 * @param item The item, by the id tb_treeview_insert() gave it.
 * @return Its place, from 0; SIZE_MAX for the root or an item not there, and for a stale handle or
 * another kind. */
TB_API size_t tb_treeview_index(tb_widget treeview, tb_tree_item item);

/**
 * @brief Rename an item in place, as F2 does in a tree that is `editable`:
 * a field over its text holds it, selected. Enter, or the focus leaving,
 * gives the new text to the edit command, which may refuse it
 * (tb_gui_refuse_edit()), and then to the item; Escape leaves the item as
 * it was. The item's ancestors are opened, and it is scrolled to.
 * @param treeview A tree view; a stale handle or another kind gives false.
 * @param item The item to rename, by the id tb_treeview_insert() gave it.
 * @return false for the root or an item not there, and when a rename already under way, which is
 * ended first as tb_treeview_end_edit() does with `commit`, stays because the edit command refused
 * its text; false too when that command destroyed the tree or the item.
 */
TB_API bool tb_treeview_edit(tb_widget treeview, tb_tree_item item);

/** @brief The item being renamed; #TB_TREE_ROOT for none.
 * @param treeview A tree view.
 * @return The item; #TB_TREE_ROOT for none, and for a stale handle or another kind. */
TB_API tb_tree_item tb_treeview_editing(tb_widget treeview);

/** @brief End the rename under way.
 * @param treeview A tree view; a stale handle or another kind gives false.
 * @param commit Take the text, as Enter
 * does; false leaves the item as it was, as Escape does. @return false
 * when the edit command refused the text, and the editor stays, and for a
 * stale handle or another kind; true otherwise, and when no item was being
 * renamed. */
TB_API bool tb_treeview_end_edit(tb_widget treeview, bool commit);

/** @brief What a tree's items are dragged as (#tb_gui_drag::type): the
 * bytes are the item's #tb_tree_item. */
#define TB_TREEVIEW_DRAG_TYPE "badger.treeview.item"

/** @brief Where an item dragged is about to be moved to: see
 * tb_treeview_pending_move(). */
typedef struct tb_tree_move
{
    tb_tree_item item;   /**< The item dragged. */
    tb_tree_item parent; /**< Its parent to be; #TB_TREE_ROOT for the top. */
    size_t index;        /**< Its place among that parent's children, itself not counted. */
} tb_tree_move;

/** @brief From a tree's move command: the move about to be made.
 * @param treeview A tree view; a stale handle or another kind gives false.
 * @param[out] move Required. @return false outside a move command. */
TB_API bool tb_treeview_pending_move(tb_widget treeview, tb_tree_move *move);

/** @brief From a tree's move command: leave the item where it is.
 * @param treeview A tree view; a stale handle, another kind, or a call outside a move command does
 * nothing. */
TB_API void tb_treeview_refuse_move(tb_widget treeview);

/** @brief Draw a picture before an item's text, a row high.
 * @param treeview A tree view; a stale handle or another kind gives false.
 * @param item The item, by the id tb_treeview_insert() gave it.
 * @param image
 * Borrowed until it is replaced or the item is deleted; NULL for none.
 * @return false for the root or an item not there. */
TB_API bool tb_treeview_set_item_image(tb_widget treeview, tb_tree_item item,
                                       const tb_image *image);

/** @brief Draw an item's row of text in a color of its own.
 * @param treeview A tree view; a stale handle or another kind gives false.
 * @param item The item, by the id tb_treeview_insert() gave it.
 * @param color
 * Copied; NULL gives it the style's color again. @return false for the root
 * or an item not there. */
TB_API bool tb_treeview_set_item_color(tb_widget treeview, tb_tree_item item, const tb_vec4 *color);

/* ---------------------------------------------------------------------------
 * Tables.
 * ------------------------------------------------------------------------- */

/** @brief Bytes of the buffer a data source is given to write a cell's or
 * an item's text into, its terminator not needed. */
#define TB_GUI_CELL_CAPACITY ((size_t)256)

/** @brief How many rows a table's data source has. @param user The source's. */
typedef size_t tb_table_view_row_count_function(void *user);

/**
 * @brief A cell's text, as a data source gives it.
 * @param user The source's.
 * @param row The row, from 0, among the source's own rows.
 * @param column The column, from 0, in the order the columns were added.
 * @param buffer #TB_GUI_CELL_CAPACITY bytes the text may be written into.
 * @param capacity Its size.
 * @return The text: in `buffer`, or the source's own, borrowed until the
 * source is asked for another cell. It need not be terminated.
 */
typedef tb_text tb_table_view_cell_text_function(void *user, size_t row, size_t column,
                                                 char *buffer, size_t capacity);

/** @brief A cell's color, optional. @param[out] color Written when it has
 * one. @return false for the style's text color. */
typedef bool tb_table_view_cell_color_function(void *user, size_t row, size_t column,
                                               tb_vec4 *color);

/** @brief The order of two rows by a column, optional: negative when `left`
 * comes first, positive when `right` does, zero when neither. Without it a
 * table sorts by the cells' text, byte by byte. */
typedef int tb_table_view_compare_function(void *user, size_t left, size_t right, size_t column);

/**
 * @brief Take a cell's new text, typed by the user, optional: a table whose
 * source has none edits no cell.
 * @param text The text typed; not terminated; borrowed for the call.
 * @param[out] reason When refusing: why, as text the source owns, alive
 * until the next call; may be left alone.
 * @return true when the source took it; false to refuse it, which keeps the
 * editor open.
 */
typedef bool tb_table_view_set_text_function(void *user, size_t row, size_t column, tb_text text,
                                             const char **reason);

/**
 * @brief A table's data source: the rows an application holds, asked for as
 * they are drawn. The table copies no row, and makes no widget for one.
 *
 * This is the primitive layer of tables. #tb_table_model is the
 * productivity layer over it: rows of text the engine holds, for a table
 * that needs no callbacks.
 */
typedef struct tb_table_view_source
{
    void *user;                                    /**< Given to each function. */
    tb_table_view_row_count_function *row_count;   /**< Required for a table that shows rows. */
    tb_table_view_cell_text_function *cell_text;   /**< Required with `row_count`. */
    tb_table_view_cell_color_function *cell_color; /**< Optional. */
    tb_table_view_compare_function *compare;       /**< Optional. */
    tb_table_view_set_text_function *set_text;     /**< Optional. */
} tb_table_view_source;

/** @brief Whether a row is shown, for tb_table_view_set_filter(). @param row A
 * row of the source. */
typedef bool tb_table_view_filter_function(void *user, size_t row);

/** @brief A table: rows of a data source in columns under headings, after a
 * spreadsheet's and a file list's. Only the rows in view are drawn, so a
 * hundred thousand rows cost what the window does. A heading's right edge
 * is dragged to resize its column, and a click on a heading sorts by it.
 * Rows are chosen in a list box's modes, by the mouse and the keyboard (the
 * arrows, Page Up and Down, Home and End, Space, Control+A). A double click
 * or Enter activates a row; F2, or a double click on a cell of a column
 * that is editable, edits the cell in place. It scrolls itself both ways.
 * Properties: `selectmode`, `height`, `width`, `no_headings`, `striped`,
 * `offset`, `command`, `activate_command`, `sort_command`, `edit_command`. */
typedef struct tb_table_view_desc
{
    tb_table_view_source source;      /**< The rows; copied. Zero shows none. */
    tb_listbox_selectmode selectmode; /**< Browse unless chosen. */
    int32_t height;                   /**< Rows it is tall; 0 is 10. It scrolls the rest. */
    float width;                      /**< Units across; 0 is its columns' widths summed. */
    bool no_headings;                 /**< Its headings are not shown. */
    bool striped;                     /**< Every other row has the style's `alternate_color`. */
    /** Called when the user changes the selection. */
    tb_gui_callback *command;
    /** Called when the user activates a row, by a double click or Enter:
     * tb_table_view_active() says which. */
    tb_gui_callback *activate_command;
    /** Called when the user sorts by a heading: tb_table_view_sort_column() says how. */
    tb_gui_callback *sort_command;
    /** Called when an edit of a cell ends, taken or refused:
     * tb_table_view_last_edit() says which and why. */
    tb_gui_callback *edit_command;
    void *user; /**< Given to each command. */
} tb_table_view_desc;

/** @brief Make a table, with no column.
 * @param parent The widget it is made in, as its last child.
 * @param desc Optional.
 * @return None when `parent` is stale. */
TB_API tb_widget tb_table_view(tb_widget parent, const tb_table_view_desc *desc);

/** @brief A column of a table. Zero is a column of 100 units, its text at
 * the left, sorted by a click, not edited. */
typedef struct tb_table_view_column_desc
{
    const char *heading; /**< Copied; NULL for none. */
    float width;         /**< Units; 0 is 100. */
    float minwidth;      /**< The least it is dragged to; 0 is 20. */
    tb_font_align align; /**< Where its cells' text sits; its heading follows. */
    bool editable;       /**< Its cells are edited in place, where the source takes text. */
    bool no_sort;        /**< A click on its heading does not sort. */
} tb_table_view_column_desc;

/** @brief Add a column at the right.
 * @param table A table.
 * @param desc Optional. @return Its
 * index, from 0, which the source is asked for; SIZE_MAX for a stale handle,
 * another kind, or a width or a least width that is negative or not a
 * number. */
TB_API size_t tb_table_view_add_column(tb_widget table, const tb_table_view_column_desc *desc);

/** @brief How many columns a table has.
 * @param table A table.
 * @return The count; 0 for a stale handle or another kind. */
TB_API size_t tb_table_view_column_count(tb_widget table);

/** @brief A column's width, in units; 0 for none.
 * @param table A table.
 * @param column The column's index, from 0.
 * @return The width, in units of the GUI; 0 for a column that is not there, and for a stale handle
 * or another kind. */
TB_API float tb_table_view_column_width(tb_widget table, size_t column);

/** @brief Set a column's width, at least its least.
 * @param table A table; a stale handle or another kind gives false.
 * @param column The column's index, from 0.
 * @param width Units of the GUI. One that is not finite is refused, with false.
 * @return false for none. */
TB_API bool tb_table_view_set_column_width(tb_widget table, size_t column, float width);

/** @brief Show the rows of another source, unsorted, unfiltered apart from
 * the filter set, with none chosen.
 * @param table A table.
 * @param source Copied; NULL shows none.
 * @return false for a stale handle or another kind. */
TB_API bool tb_table_view_set_source(tb_widget table, const tb_table_view_source *source);

/**
 * @brief Ask the source again: its rows were added, removed or changed.
 * The rows are filtered and sorted again as they were. A row keeps being
 * chosen by its number in the source, so a source that inserts or removes
 * rows clears the selection first, or chooses again.
 * @param table A table.
 * @return false for a stale handle or another kind.
 */
TB_API bool tb_table_view_refresh(tb_widget table);

/**
 * @brief Sort the rows by a column, as a click on its heading does but
 * without the sort command. Rows that compare equal keep the order they had.
 * @param table A table; a stale handle or another kind gives false.
 * @param column A column; SIZE_MAX puts the rows back in the source's order.
 * @param descending The largest first; ignored when `column` is SIZE_MAX.
 * @return false for a column that is not there.
 */
TB_API bool tb_table_view_sort(tb_widget table, size_t column, bool descending);

/** @brief The column the rows are sorted by; SIZE_MAX for none.
 * @param table A table.
 * @param[out] descending Optional: whether the largest is first.
 * @return The column's index; SIZE_MAX while the rows are in the source's order, and for a stale
 * handle or another kind, which give `descending` false. */
TB_API size_t tb_table_view_sort_column(tb_widget table, bool *descending);

/** @brief Show only the rows a function accepts.
 * @param table A table.
 * @param filter NULL shows
 * every row. @param user Given to it. @return false for a stale handle or
 * another kind. */
TB_API bool tb_table_view_set_filter(tb_widget table, tb_table_view_filter_function *filter,
                                     void *user);

/**
 * @brief Show only the rows that hold a text, in any of some columns, the
 * case of ASCII letters ignored: a search box's filter. It holds beside
 * tb_table_view_set_filter()'s.
 * @param table A table.
 * @param text Copied; NULL or "" shows every row.
 * @param columns The columns looked in, copied; NULL only at a count of 0.
 * @param column_count How many; 0 looks in every column, and at most 32 are
 * kept.
 * @return false for a stale handle or another kind.
 */
TB_API bool tb_table_view_set_filter_text(tb_widget table, const char *text, const size_t *columns,
                                          size_t column_count);

/** @brief How many rows are shown: those the filters accept.
 * @param table A table.
 * @return The count; 0 for a stale handle or another kind. */
TB_API size_t tb_table_view_row_count(tb_widget table);

/** @brief The source's row shown at a place, from 0 at the top, as sorted
 * and filtered; SIZE_MAX past the end.
 * @param table A table.
 * @param position The place, from 0 at the top.
 * @return The row's number in the source; SIZE_MAX past the end, and for a stale handle or another
 * kind. */
TB_API size_t tb_table_view_row_at(tb_widget table, size_t position);

/** @brief The place a row of the source is shown at; SIZE_MAX when a filter
 * leaves it out, or it is not there.
 * @param table A table.
 * @param row The row's number in the source, from 0.
 * @return The place, from 0 at the top; SIZE_MAX for a row a filter leaves out or that is not
 * there, and for a stale handle or another kind. */
TB_API size_t tb_table_view_position_of(tb_widget table, size_t row);

/** @brief Choose a row of the source or not, without the command; choosing
 * one in a mode of one leaves it alone chosen.
 * @param table A table; a stale handle or another kind gives false.
 * @param row The row's number in the source, from 0; a row a filter leaves out is chosen as any
 * other.
 * @param selected Whether it is chosen after the call.
 * @return false past the end. */
TB_API bool tb_table_view_select(tb_widget table, size_t row, bool selected);

/** @brief Choose no row.
 * @param table A table; a stale handle or another kind does nothing. */
TB_API void tb_table_view_clear_selection(tb_widget table);

/** @brief Whether a row of the source is chosen.
 * @param table A table.
 * @param row The row's number in the source, from 0.
 * @return Whether it is chosen; false past the end, and for a stale handle or another kind. */
TB_API bool tb_table_view_selected(tb_widget table, size_t row);

/** @brief The rows chosen, by their numbers in the source, least first,
 * those a filter leaves out included.
 * @param table A table; a stale handle or another kind gives 0.
 * @param[out] rows Optional when
 * `capacity` is 0.
 * @param capacity How many rows `rows` has room for; no more are written, though more may be
 * counted.
 * @return How many are chosen. */
TB_API size_t tb_table_view_selection(tb_widget table, size_t *rows, size_t capacity);

/** @brief The active row, which the keyboard moves and a double click
 * activates: a row of the source; SIZE_MAX for none.
 * @param table A table.
 * @return The row's number in the source; SIZE_MAX for none, and for a stale handle or another
 * kind. */
TB_API size_t tb_table_view_active(tb_widget table);

/** @brief Make a row of the source the active one.
 * @param table A table; a stale handle or another kind gives false.
 * @param row The row's number in the source, from 0.
 * @return false for a row
 * not shown. */
TB_API bool tb_table_view_activate(tb_widget table, size_t row);

/** @brief Scroll the table, and each ancestor that scrolls, to show a row
 * of the source.
 * @param table A table; a stale handle or another kind gives false.
 * @param row The row's number in the source, from 0.
 * @return false for a row not shown. */
TB_API bool tb_table_view_see(tb_widget table, size_t row);

/**
 * @brief Edit a cell in place, as F2 does: a field over the cell holds its
 * text, selected. Enter, or the focus leaving, gives the text to the
 * source, which may refuse it; Escape puts the cell back.
 * @param table A table; a stale handle or another kind gives false.
 * @param row A row of the source that is shown.
 * @param column The column's index, from 0; one whose cells are editable
 * (tb_table_view_column_desc::editable).
 * @return false when the column is not there or not editable, the source takes no text, or the row
 * is not shown; false too when a cell was being edited and the source refused its text: that edit
 * is ended first, as Enter ends it. And false when the source that took that text destroyed the
 * table, or left the cell no longer editable.
 */
TB_API bool tb_table_view_edit(tb_widget table, size_t row, size_t column);

/** @brief Whether a cell is being edited, and which.
 * @param table A table.
 * @param[out] row
 * Optional. @param[out] column Optional.
 * @return true while a cell is being edited; false otherwise, and for a stale handle or another
 * kind, and `row` and `column` are then left as they were. */
TB_API bool tb_table_view_editing(tb_widget table, size_t *row, size_t *column);

/** @brief End the edit under way.
 * @param table A table; a stale handle or another kind gives false.
 * @param commit Give the text to the
 * source, as Enter does; false puts the cell back, as Escape does.
 * @return false when the source refused the text, and the editor stays, and for a stale handle
 * or another kind; true otherwise, and when no cell was being edited. */
TB_API bool tb_table_view_end_edit(tb_widget table, bool commit);

/** @brief How the last edit of a cell ended, for a table's edit command. */
typedef struct tb_table_view_edit_result
{
    size_t row;         /**< The source's row. */
    size_t column;      /**< The column. */
    bool refused;       /**< The source refused the text, and the editor stays. */
    const char *reason; /**< Why, as the source said; "" for none. Borrowed until the next edit. */
} tb_table_view_edit_result;

/** @brief How the last edit ended.
 * @param table A table; a stale handle or another kind gives false.
 * @param[out] result Required; when false is returned it is zero, with "" for its reason.
 * @return false when no cell was edited yet. */
TB_API bool tb_table_view_last_edit(tb_widget table, tb_table_view_edit_result *result);

/** @brief Rows of text the engine holds, as a ready data source for a
 * table: the productivity layer of tables, over #tb_table_view_source. A table
 * that shows it (tb_table_view_set_model()) follows its changes by itself. */
typedef struct tb_table_model tb_table_model;

/** @brief Make a model of some columns, with no row.
 * @param column_count At least 1.
 * @return The model, never NULL; the caller destroys it with tb_table_model_destroy().
 * @par Threading Externally synchronized, with the GUIs whose tables show it. */
TB_API tb_table_model *tb_table_model_create(size_t column_count);

/** @brief Destroy a model. The tables that show it, following it
 * (tb_table_view_set_model()) or given its source (tb_table_model_source()),
 * show nothing from then on; a table destroyed earlier, inside the same
 * event, is let go of too. @param model Optional; NULL does nothing. */
TB_API void tb_table_model_destroy(tb_table_model *model);

/** @brief The model as a data source: for tb_table_view_desc::source. A table
 * given it this way is refreshed by its application (tb_table_view_refresh());
 * tb_table_view_set_model() makes it follow the model.
 * @param model Required; borrowed by the source, as its `user`.
 * @return The source, by value. It holds the model, not a copy of its rows. A table given it
 * (tb_table_view_set_source(), tb_table_view_desc::source) is known to the model, which
 * tb_table_model_destroy() makes show nothing, as it does the tables that follow it. */
TB_API tb_table_view_source tb_table_model_source(tb_table_model *model);

/** @brief Show a model's rows in a table, which is refreshed whenever the
 * model changes.
 * @param table A table.
 * @param model NULL shows none. @return false for a stale
 * handle or another kind. */
TB_API bool tb_table_view_set_model(tb_widget table, tb_table_model *model);

/** @brief How many rows a model holds.
 * @param model Required.
 * @return The count. */
TB_API size_t tb_table_model_row_count(const tb_table_model *model);

/** @brief How many columns it was made with.
 * @param model Required.
 * @return The count; at least 1. */
TB_API size_t tb_table_model_column_count(const tb_table_model *model);

/**
 * @brief Insert a row before another.
 * @param model Required.
 * @param index Where; past the end, or SIZE_MAX, is at the end.
 * @param cells Its cells' text, copied; a NULL cell is empty. NULL when
 * `cell_count` is 0.
 * @param cell_count How many are given; the rest are empty, and those past
 * the model's columns are left out.
 * @return Where it was put.
 */
TB_API size_t tb_table_model_insert(tb_table_model *model, size_t index, const char *const *cells,
                                    size_t cell_count);

/** @brief Delete `count` rows from `first`, as many as there are.
 * @param model Required.
 * @param first The first row deleted, from 0; past the end deletes none.
 * @param count How many; no more are deleted than there are from `first`.
 * @return How many were deleted. */
TB_API size_t tb_table_model_delete(tb_table_model *model, size_t first, size_t count);

/** @brief A cell's text.
 * @param model Required.
 * @param row The row, from 0.
 * @param column The column, from 0.
 * @return Borrowed until the cell changes or its row
 * is deleted; empty past the end. */
TB_API tb_text tb_table_model_get(const tb_table_model *model, size_t row, size_t column);

/** @brief Set a cell's text.
 * @param model Required.
 * @param row The row, from 0.
 * @param column The column, from 0.
 * @param text Required; copied. @return false
 * past the end. */
TB_API bool tb_table_model_set(tb_table_model *model, size_t row, size_t column, const char *text);

/** @brief Compare a column's cells as numbers when a table sorts by it:
 * "9" before "10". Cells that are no number come first, by their text.
 * @param model Required.
 * @param column The column, from 0.
 * @param numeric true to compare its cells as numbers; false to compare their text, as a model
 * first does.
 * @return false for a column that is not there. */
TB_API bool tb_table_model_set_numeric(tb_table_model *model, size_t column, bool numeric);

/** @brief Put the model's own rows in the order of a column, for good:
 * what a table shows unsorted, and what is saved. Rows that compare equal
 * keep their order.
 * @param model Required.
 * @param column The column, from 0.
 * @param descending The largest first.
 * @return false for a column that is not there. */
TB_API bool tb_table_model_sort(tb_table_model *model, size_t column, bool descending);

/**
 * @brief Check text typed into a cell before the model takes it, optional.
 * Without one a model takes any text.
 * @param model Required.
 * @param validate As a source's set (#tb_table_view_set_text_function), but it
 * only answers: true to take the text, false to refuse it with a reason.
 * NULL for none.
 * @param user Given to `validate`.
 */
TB_API void tb_table_model_set_validator(tb_table_model *model,
                                         tb_table_view_set_text_function *validate, void *user);

/* ---------------------------------------------------------------------------
 * Icon grids.
 * ------------------------------------------------------------------------- */

/** @brief How many items an icon grid's data source has. */
typedef size_t tb_iconview_count_function(void *user);

/** @brief An item's label, as tb_table_view_cell_text_function() gives a cell's
 * text: in `buffer`, or the source's own. */
typedef tb_text tb_iconview_label_function(void *user, size_t index, char *buffer, size_t capacity);

/** @brief An item's picture, optional. @return Borrowed until the frame
 * that draws it ends; NULL for none. */
typedef const tb_image *tb_iconview_image_function(void *user, size_t index);

/** @brief A tint for an item's picture, optional. @param[out] tint Written
 * when it has one. @return false for white: the picture as it is. */
typedef bool tb_iconview_tint_function(void *user, size_t index, tb_vec4 *tint);

/** @brief What an item dragged out of the grid carries, optional.
 * @param[out] desc Filled in; its type, bytes and text are copied when the
 * drag begins. @return false when the item is not dragged. */
typedef bool tb_iconview_drag_function(void *user, size_t index, tb_gui_drag_desc *desc);

/** @brief An icon grid's data source: the items an application holds,
 * asked for as they are drawn. */
typedef struct tb_iconview_source
{
    void *user;                        /**< Given to each function. */
    tb_iconview_count_function *count; /**< Required for a grid that shows items. */
    tb_iconview_label_function *label; /**< Optional: items without labels. */
    tb_iconview_image_function *image; /**< Optional. */
    tb_iconview_tint_function *tint;   /**< Optional. */
    tb_iconview_drag_function *drag;   /**< Optional: items are not dragged without it. */
} tb_iconview_source;

/** @brief An icon grid: the items of a data source as pictures over labels,
 * in cells of one size that wrap to its width, after a file manager's icon
 * view. Only the cells in view are drawn. Items are chosen in a list box's
 * modes, by the mouse and the keyboard (the arrows in both directions, Page
 * Up and Down, Home and End, Space, Control+A); a double click or Enter
 * activates one; a press that moves drags an item out where the source says
 * what it carries. Properties: `selectmode`, `cell_width`, `cell_height`,
 * `width`, `height`, `offset`, `command`, `activate_command`. */
typedef struct tb_iconview_desc
{
    tb_iconview_source source;        /**< The items; copied. Zero shows none. */
    tb_listbox_selectmode selectmode; /**< Browse unless chosen. */
    float cell_width;                 /**< Units a cell is wide; 0 is 96. */
    float cell_height;                /**< Units a cell is tall; 0 is 96. */
    float width;                      /**< Units across; 0 is four cells. */
    float height;                     /**< Units down; 0 is three cells. */
    /** Called when the user changes the selection. */
    tb_gui_callback *command;
    /** Called when the user activates an item, by a double click or Enter:
     * tb_iconview_active() says which. */
    tb_gui_callback *activate_command;
    void *user; /**< Given to both. */
} tb_iconview_desc;

/** @brief Make an icon grid.
 * @param parent The widget it is made in, as its last child.
 * @param desc Optional.
 * @return The icon grid, its parent's: stale once it or an ancestor is destroyed
 * (tb_widget_destroy()). None when `parent` is stale. */
TB_API tb_widget tb_iconview(tb_widget parent, const tb_iconview_desc *desc);

/** @brief Show the items of another source, with none chosen.
 * @param iconview An icon grid.
 * @param source Copied; NULL shows none. @return false for a stale handle
 * or another kind. */
TB_API bool tb_iconview_set_source(tb_widget iconview, const tb_iconview_source *source);

/** @brief Ask the source again: its items were added, removed or changed.
 * @param iconview An icon grid.
 * @return false for a stale handle or another kind. */
TB_API bool tb_iconview_refresh(tb_widget iconview);

/** @brief How many items it shows.
 * @param iconview An icon grid.
 * @return The count, as the source last gave it: when it was set, or at tb_iconview_refresh(). 0
 * for a stale handle or another kind. */
TB_API size_t tb_iconview_size(tb_widget iconview);

/** @brief How many cells fit across it, as it was last laid out; at least 1.
 * @param iconview An icon grid.
 * @return The count; 1 before it is laid out, and for a stale handle or another kind. */
TB_API size_t tb_iconview_columns(tb_widget iconview);

/** @brief Choose an item or not, without the command; choosing one in a
 * mode of one leaves it alone chosen.
 * @param iconview An icon grid; a stale handle or another kind gives false.
 * @param index The item's index, from 0.
 * @param selected Whether it is chosen after the call.
 * @return false past the end. */
TB_API bool tb_iconview_select(tb_widget iconview, size_t index, bool selected);

/** @brief Choose no item.
 * @param iconview An icon grid; a stale handle or another kind does nothing. */
TB_API void tb_iconview_clear_selection(tb_widget iconview);

/** @brief Whether an item is chosen.
 * @param iconview An icon grid.
 * @param index The item's index, from 0.
 * @return Whether it is chosen; false past the end, and for a stale handle or another kind. */
TB_API bool tb_iconview_selected(tb_widget iconview, size_t index);

/** @brief The items chosen, least first.
 * @param iconview An icon grid; a stale handle or another kind gives 0.
 * @param[out] indices Optional when
 * `capacity` is 0.
 * @param capacity How many indices `indices` has room for; no more are written, though more may be
 * counted.
 * @return How many are chosen. */
TB_API size_t tb_iconview_selection(tb_widget iconview, size_t *indices, size_t capacity);

/** @brief The active item, which the keyboard moves; SIZE_MAX for none.
 * @param iconview An icon grid.
 * @return The item's index; SIZE_MAX for none, and for a stale handle or another kind. */
TB_API size_t tb_iconview_active(tb_widget iconview);

/** @brief Make an item the active one.
 * @param iconview An icon grid; a stale handle or another kind gives false.
 * @param index The item's index, from 0.
 * @return false past the end. */
TB_API bool tb_iconview_activate(tb_widget iconview, size_t index);

/** @brief Scroll the grid, and each ancestor that scrolls, to show an item.
 * @param iconview An icon grid; a stale handle or another kind gives false.
 * @param index The item's index, from 0.
 * @return false past the end. */
TB_API bool tb_iconview_see(tb_widget iconview, size_t index);

/** @brief The item whose cell a point is in, in units of the GUI; SIZE_MAX
 * for none.
 * @param iconview An icon grid.
 * @param point The point, in units of the GUI.
 * @return The item's index, by the grid as last laid out and scrolled; SIZE_MAX where no item's
 * cell is, and for a stale handle or another kind. */
TB_API size_t tb_iconview_item_at(tb_widget iconview, tb_vec2 point);

/** @brief Where an item's cell is, in units of the GUI, as last laid out
 * and scrolled; zero past the end.
 * @param iconview An icon grid.
 * @param index The item's index, from 0.
 * @return The rectangle, by value; zero past the end, and for a stale handle or another kind. */
TB_API tb_canvas_rect tb_iconview_item_rect(tb_widget iconview, size_t index);

/* ---------------------------------------------------------------------------
 * Notebooks.
 * ------------------------------------------------------------------------- */

/** @brief A notebook, after Tk's `ttk.Notebook`: a row of tabs over a page,
 * each page a child widget, only the chosen one shown. A tab is chosen by a
 * click, by Control+Tab and Control+Shift+Tab or Control+Page Up and Down
 * from a widget in it with the focus, and by Left and Right while it has
 * the focus itself. Its natural size is its chosen page's. Properties:
 * `selected`, `padding`, `command`. */
typedef struct tb_notebook_desc
{
    float padding;            /**< Units between its edges and its pages. */
    tb_gui_callback *command; /**< Called when the user chooses another tab. */
    void *user;               /**< Given to the command. */
} tb_notebook_desc;

/** @brief Make a notebook.
 * @param parent The widget it is made in, as its last child.
 * @param desc Optional.
 * @return The notebook, its parent's: stale once it or an ancestor is destroyed
 * (tb_widget_destroy()). None when `parent` is stale. */
TB_API tb_widget tb_notebook(tb_widget parent, const tb_notebook_desc *desc);

/**
 * @brief Add a page, Tk's `add`: a child of the notebook, placed in its
 * grid, shown when its tab is chosen; the first page added is chosen. A
 * page destroyed takes its tab with it.
 * @param notebook A notebook.
 * @param page The page: a widget made with the notebook as its parent.
 * @param text Its tab's text; required; copied.
 * @return Its tab's index; SIZE_MAX for a stale handle, another kind, or a
 * page that is not its child.
 */
TB_API size_t tb_notebook_add(tb_widget notebook, tb_widget page, const char *text);

/** @brief How many tabs a notebook has.
 * @param notebook A notebook.
 * @return The count; 0 for a stale handle or another kind. */
TB_API size_t tb_notebook_tab_count(tb_widget notebook);

/** @brief The tab chosen; SIZE_MAX for none.
 * @param notebook A notebook.
 * @return The tab's index; SIZE_MAX for a notebook with no tab, and for a stale handle or another
 * kind. */
TB_API size_t tb_notebook_selected(tb_widget notebook);

/** @brief Choose a tab, without the command.
 * @param notebook A notebook; a stale handle or another kind gives false.
 * @param index The tab's index, from 0.
 * @return false past the end. */
TB_API bool tb_notebook_select(tb_widget notebook, size_t index);

/** @brief A tab's page; none past the end.
 * @param notebook A notebook.
 * @param index The tab's index, from 0.
 * @return The page, the notebook's child: stale once it or an ancestor is destroyed. None past the
 * end, and for a stale handle or another kind. */
TB_API tb_widget tb_notebook_page(tb_widget notebook, size_t index);

/** @brief Set a tab's text.
 * @param notebook A notebook; a stale handle or another kind gives false.
 * @param index The tab's index, from 0.
 * @param text Required; copied. @return false
 * past the end. */
TB_API bool tb_notebook_set_tab_text(tb_widget notebook, size_t index, const char *text);

/* ---------------------------------------------------------------------------
 * Paned windows.
 * ------------------------------------------------------------------------- */

/** @brief A paned window, after Tk's `ttk.Panedwindow`: panes side by side
 * (horizontal) or one above another (vertical), with a sash between each
 * two that is dragged to share their space out. Each pane keeps its share
 * of the space as the window is resized, and is never less than its least
 * size. It lays its panes out with its grid, as every widget does.
 * Properties: `orient`, `width`, `height`. */
typedef struct tb_panedwindow_desc
{
    tb_gui_orient orient; /**< Horizontal unless chosen: panes side by side. */
    float width;          /**< Units across it wants; 0 is its panes'. */
    float height;         /**< Units down it wants; 0 is its panes'. */
} tb_panedwindow_desc;

/** @brief Make a paned window.
 * @param parent The widget it is made in, as its last child.
 * @param desc Optional.
 * @return The paned window, its parent's: stale once it or an ancestor is destroyed
 * (tb_widget_destroy()). None when `parent` is stale. */
TB_API tb_widget tb_panedwindow(tb_widget parent, const tb_panedwindow_desc *desc);

/** @brief How a pane takes space. Zero is a share of 1 and no least size. */
typedef struct tb_pane_options
{
    float weight;  /**< Its share of the space, against the others'; 0 is 1. */
    float minsize; /**< The least it is, in units. */
} tb_pane_options;

/** @brief Add a pane at the end, Tk's `add`: a child of the paned window.
 * @param panedwindow A paned window.
 * @param pane The pane: a widget made with the paned window as its parent.
 * @param options Optional. @return Its index; SIZE_MAX for a stale handle,
 * another kind, a pane that is not its child, or a negative option. */
TB_API size_t tb_panedwindow_add(tb_widget panedwindow, tb_widget pane,
                                 const tb_pane_options *options);

/** @brief How many panes a paned window has. A pane destroyed is no longer
 * one: the panes after it close up, and their sashes' indices with them.
 * @param panedwindow A paned window.
 * @return The count; 0 for a stale handle or another kind. */
TB_API size_t tb_panedwindow_pane_count(tb_widget panedwindow);

/** @brief Where a sash starts along the panes' axis, in units of the GUI,
 * Tk's `sashpos`; laid out first. 0 for none.
 * @param panedwindow A paned window.
 * @param sash The sash's index, from 0: sash `n` is between pane `n` and the next.
 * @return The position; 0 for a sash that is not there, for a paned window not shown, and for a
 * stale handle or another kind. */
TB_API float tb_panedwindow_sash(tb_widget panedwindow, size_t sash);

/** @brief Move a sash as dragging it does, its panes kept at least their
 * least sizes.
 * @param panedwindow A paned window; a stale handle or another kind gives false.
 * @param sash The sash's index, from 0: sash `n` is between pane `n` and the next. Any index past
 * the last sash, `SIZE_MAX` included, is refused, with false.
 * @param position Units of the GUI along the axis. One that is not finite is refused, with false.
 * @return true when the sash was moved; false for a sash that is not there, a position that is
 * not finite, and a stale handle or another kind. */
TB_API bool tb_panedwindow_set_sash(tb_widget panedwindow, size_t sash, float position);

/* ---------------------------------------------------------------------------
 * Message dialogs.
 * ------------------------------------------------------------------------- */

/** @brief The buttons of a message dialog. */
typedef enum tb_message_buttons
{
    TB_MESSAGE_OK,            /**< OK. */
    TB_MESSAGE_OK_CANCEL,     /**< OK and Cancel. */
    TB_MESSAGE_YES_NO,        /**< Yes and No. */
    TB_MESSAGE_YES_NO_CANCEL, /**< Yes, No, and Cancel. */
    TB_MESSAGE_RETRY_CANCEL   /**< Retry and Cancel. */
} tb_message_buttons;

/** @brief The button a message dialog was answered with. */
typedef enum tb_message_result
{
    TB_MESSAGE_RESULT_OK,
    TB_MESSAGE_RESULT_CANCEL,
    TB_MESSAGE_RESULT_YES,
    TB_MESSAGE_RESULT_NO,
    TB_MESSAGE_RESULT_RETRY
} tb_message_result;

/** @brief A message dialog's answer. @param result The button chosen.
 * @param user The dialog's argument. */
typedef void tb_message_callback(tb_message_result result, void *user);

/**
 * @brief Show a message dialog, after Tk's `messagebox`: a title, a
 * message, and a row of buttons, made of a frame, labels, and buttons in
 * grids, shown modally in the middle of the root's grid. The first button
 * has the focus, so Enter or Space chooses it; Escape chooses Cancel, No,
 * or OK, the last of them the dialog has. Choosing a button destroys the
 * dialog and calls the callback; destroying it otherwise calls nothing.
 * @param gui Required.
 * @param title Optional; NULL or empty for none; copied.
 * @param text Required; copied.
 * @param buttons Which.
 * @param callback Optional.
 * @param user Given to the callback.
 * @return The dialog, a widget of the kind "messagebox", a child of the root: stale once a button
 * is chosen or it is destroyed (tb_widget_destroy()). Never none.
 */
TB_API tb_widget tb_gui_message_box(tb_gui *gui, const char *title, const char *text,
                                    tb_message_buttons buttons, tb_message_callback *callback,
                                    void *user);

/* ---------------------------------------------------------------------------
 * Files: a browser, and dialogs to open and to save.
 *
 * The primitive layer is the engine's file system (badger/file.h) and the
 * kinds a browser is made of: the table, the icon grid, the entry. The
 * file browser is the productivity layer over them, and the dialogs the
 * productivity layer over the browser. tb_file_browser_list() and
 * tb_file_browser_icons() give its views back, for what it does not do.
 * ------------------------------------------------------------------------- */

/**
 * @brief Whether a name matches any of some patterns, as a file dialog's
 * filters are written: "*.c;*.h". `*` is any run of bytes and `?` any one;
 * ASCII letters match in either case; patterns are parted by `;`.
 * @param patterns NULL or "" matches every name.
 * @param name The name, matched whole; its bytes may be NULL only when its length is 0.
 * @return true when a pattern matches the whole name, and for NULL or "" patterns.
 * @par Threading Thread-safe.
 */
TB_API bool tb_gui_match_patterns(const char *patterns, tb_text name);

/** @brief An entry of the directory a file browser shows. */
typedef struct tb_file_entry
{
    /** Borrowed until the browser takes another entry or reads a directory:
     * it renames one, tb_file_browser_make_directory() adds one, or
     * tb_gui_update() reads more of a directory being loaded. Copy it to
     * keep it. */
    tb_text name;
    bool directory;           /**< A directory, not a file. */
    uint64_t size;            /**< A file's bytes; 0 for a directory. */
    int64_t modified_seconds; /**< When it last changed: UTC seconds since 1970. */
} tb_file_entry;

/** @brief How a file browser shows its entries. */
typedef enum tb_file_view
{
    TB_FILE_VIEW_LIST, /**< A table: name, size, and date, sorted by a click on a heading. */
    TB_FILE_VIEW_ICONS /**< An icon grid, in the table's order. */
} tb_file_view;

/** @brief A file browser. Zero shows the process's directory as a list,
 * every file in it, one chosen at a time. */
typedef struct tb_file_browser_desc
{
    const char *directory; /**< Shown first; relative to the process's; NULL is the process's. */
    const char *patterns;  /**< The files shown, as "*.c;*.h"; NULL for all. Copied. */
    tb_file_view view;     /**< Shown first. */
    tb_listbox_selectmode selectmode; /**< How entries are chosen; browse unless chosen. */
    int32_t height;                   /**< Rows its list is tall; 0 is 10. */
    bool directories_only;            /**< No file is shown: a folder is being chosen. */
    bool no_bar; /**< Without its bar: the views alone, for an application with its own. */
    /** Pictures for the icon grid, borrowed for the browser's life; NULL
     * shows names alone. */
    const tb_image *folder_image;
    const tb_image *file_image;
    /** Called when the user changes what is chosen. */
    tb_gui_callback *command;
    /** Called when the user activates a file, by a double click or Enter:
     * tb_file_browser_active() says which. A directory activated is gone
     * into instead. */
    tb_gui_callback *activate_command;
    /** Called when it begins to show a directory, and again when it has
     * read all of it: tb_file_browser_loading() says which. */
    tb_gui_callback *directory_command;
    void *user; /**< Given to each. */
} tb_file_browser_desc;

/**
 * @brief Make a file browser: a directory's entries in a table or an icon
 * grid, under a bar with a button that goes up, the directory's path
 * (Enter goes to the one typed), a field that filters by name, and a
 * switch between the views.
 *
 * A directory is read a few milliseconds an update (tb_gui_after()), so
 * one of many thousands of entries never holds a frame up: entries appear
 * as they are read, filtered and sorted. Directories come first; a click
 * on a heading sorts; F2 renames in place, on the disk; Backspace goes up;
 * F5 reads again; the right button opens a menu of these. An entry dragged
 * out of the icon grid carries its path as text, under the type "file".
 * @param parent The widget it is made in, as its last child.
 * @param desc Optional.
 * @return The file browser, its parent's: stale once it or an ancestor is destroyed
 * (tb_widget_destroy()). None when `parent` is stale.
 */
TB_API tb_widget tb_file_browser(tb_widget parent, const tb_file_browser_desc *desc);

/** @brief Show another directory.
 * @param browser A file browser; a stale handle gives false too.
 * @param path Relative to the process's directory when it is not absolute; NULL or "" is the
 * process's directory.
 * @return false, and nothing changes,
 * when it cannot be opened, or for another kind. */
TB_API bool tb_file_browser_set_directory(tb_widget browser, const char *path);

/** @brief The directory shown: absolute and normalized, terminated, the
 * browser's until it shows another. Empty for another kind.
 * @param browser A file browser.
 * @return The path, the browser's: borrowed until it next opens a directory, the same one read
 * again included (tb_file_browser_refresh()), or is destroyed. Empty for a stale handle or another
 * kind, and while it has opened none. */
TB_API tb_text tb_file_browser_directory(tb_widget browser);

/** @brief Show the directory that holds the one shown, with the one left
 * chosen in it.
 * @param browser A file browser; a stale handle or another kind returns false.
 * @return false at a root, when the browser shows no directory, or when the directory above cannot
 * be opened: nothing changes then. */
TB_API bool tb_file_browser_up(tb_widget browser);

/** @brief Read the directory shown again.
 * @param browser A file browser.
 * @return false, and nothing changes, when the directory can no longer be opened, when the browser
 * shows none, or for a stale handle or another kind. */
TB_API bool tb_file_browser_refresh(tb_widget browser);

/** @brief Whether the directory shown is still being read.
 * @param browser A file browser.
 * @return true while entries are still to be read; false once reading has ended, for a stale
 * handle, or for another kind. */
TB_API bool tb_file_browser_loading(tb_widget browser);

/** @brief How many entries have been read, those the filters hide
 * included.
 * @param browser A file browser.
 * @return The count; 0 for a stale handle or another kind. */
TB_API size_t tb_file_browser_entry_count(tb_widget browser);

/** @brief An entry, by its index: the order they were read in.
 * @param browser A file browser; a stale handle or another kind returns false.
 * @param index From 0; tb_file_browser_entry_count() is the end.
 * @param[out] entry Required. @return false past the end. */
TB_API bool tb_file_browser_entry(tb_widget browser, size_t index, tb_file_entry *entry);

/** @brief How many entries are shown: those the patterns and the filter
 * field accept.
 * @param browser A file browser.
 * @return The count; 0 for a stale handle or another kind. */
TB_API size_t tb_file_browser_shown_count(tb_widget browser);

/** @brief The index of the entry shown at a place, from 0 at the top, as
 * sorted; SIZE_MAX past the end.
 * @param browser A file browser.
 * @param position From 0 at the top; tb_file_browser_shown_count() is the end.
 * @return The entry's index; SIZE_MAX past the end, for a stale handle, or for another kind. */
TB_API size_t tb_file_browser_shown_at(tb_widget browser, size_t position);

/** @brief An entry's path: the directory with its name.
 * @param browser A file browser; a stale handle or another kind returns 0.
 * @param index The entry's index; one past the end is no entry.
 * @param[out] buffer
 * Receives it, terminated, when it fits.
 * @param capacity The bytes `buffer` holds; with 0, `buffer` may be NULL and the length is still
 * returned.
 * @return Its length without the
 * terminator: it fit when this is less than `capacity`. 0 for no entry. */
TB_API size_t tb_file_browser_path(tb_widget browser, size_t index, char *buffer, size_t capacity);

/** @brief The entries chosen, by their indices, in whichever view is
 * shown.
 * @param browser A file browser; a stale handle or another kind returns 0.
 * @param[out] indices Optional when `capacity` is 0.
 * @param capacity How many indices `indices` holds: the first `capacity` chosen are written, and
 * the count returned may be more.
 * @return How
 * many are chosen. */
TB_API size_t tb_file_browser_selection(tb_widget browser, size_t *indices, size_t capacity);

/** @brief The active entry, which the keyboard moves and a double click
 * activates; SIZE_MAX for none.
 * @param browser A file browser.
 * @return The entry's index; SIZE_MAX for none, a stale handle, or another kind. */
TB_API size_t tb_file_browser_active(tb_widget browser);

/** @brief Choose the entry of a name, alone, and show it; one not read
 * yet is chosen when it is.
 * @param browser A file browser; a stale handle or another kind returns false.
 * @param name Required; the entry's name as tb_file_entry::name gives it, without its directory,
 * compared byte for byte; borrowed for the call.
 * @return false when the directory is read and
 * has none of that name. */
TB_API bool tb_file_browser_select_name(tb_widget browser, const char *name);

/** @brief Show the entries as a list or as icons; what is chosen stays
 * chosen.
 * @param browser A file browser.
 * @param view #TB_FILE_VIEW_LIST or #TB_FILE_VIEW_ICONS.
 * @return false, changing nothing, for another value of `view`, a stale handle, or another kind. */
TB_API bool tb_file_browser_set_view(tb_widget browser, tb_file_view view);

/** @brief Which view is shown.
 * @param browser A file browser.
 * @return The view; #TB_FILE_VIEW_LIST for a stale handle or another kind. */
TB_API tb_file_view tb_file_browser_view(tb_widget browser);

/** @brief Show the files that match other patterns; directories are
 * always shown. Nothing is chosen afterwards, in the list or the icons.
 * @param browser A file browser.
 * @param patterns As "*.c;*.h"; NULL or "" for every file;
 * copied.
 * @return false for a stale handle or another kind. */
TB_API bool tb_file_browser_set_patterns(tb_widget browser, const char *patterns);

/** @brief Show only the entries whose names hold a text, as typing in the
 * filter field does. Whatever was chosen among the icons is no longer
 * chosen.
 * @param browser A file browser.
 * @param text NULL or "" shows them all.
 * @return false for a stale handle or another kind. */
TB_API bool tb_file_browser_set_filter_text(tb_widget browser, const char *text);

/** @brief Edit an entry's name in place, in the list, as F2 does: Enter
 * renames it on the disk, and a name that is taken, or is none, keeps the
 * field open and says why.
 * @param browser A file browser; a stale handle or another kind returns false.
 * @param index The entry's index; one past the end returns false.
 * @return false, with no field shown, for a stale handle, another kind or an index past the end,
 * or when a name already being edited cannot be ended, its text refused (tb_table_view_edit()). */
TB_API bool tb_file_browser_rename(tb_widget browser, size_t index);

/** @brief Make a directory in the one shown, and choose it.
 * @param browser A file browser; a stale handle, another kind, or a browser that shows no
 * directory returns false.
 * @param name
 * NULL for "New folder", or "New folder 2" and so on when that is taken.
 * @return false when it could not be made. */
TB_API bool tb_file_browser_make_directory(tb_widget browser, const char *name);

/** @brief A file browser's table, the primitive its list is: a table of
 * the columns name, size and date, whose rows are the entries' indices.
 * @param browser A file browser.
 * @return The table, the browser's: stale once the browser or an ancestor of it is destroyed
 * (tb_widget_destroy()). None for a stale handle or another kind. */
TB_API tb_widget tb_file_browser_list(tb_widget browser);

/** @brief A file browser's icon grid, whose items are the entries shown,
 * in order.
 * @param browser A file browser.
 * @return The icon grid, the browser's: stale once the browser or an ancestor of it is destroyed
 * (tb_widget_destroy()). None for a stale handle or another kind. */
TB_API tb_widget tb_file_browser_icons(tb_widget browser);

/** @brief What a file dialog asks for. */
typedef enum tb_file_dialog_mode
{
    TB_FILE_DIALOG_OPEN,  /**< A file that is there. */
    TB_FILE_DIALOG_SAVE,  /**< A name to save as, there or not. */
    TB_FILE_DIALOG_FOLDER /**< A directory. */
} tb_file_dialog_mode;

/** @brief A choice of files a dialog offers: "C sources", "*.c;*.h". */
typedef struct tb_file_filter
{
    const char *label;    /**< Read by the user; NULL is "Files". */
    const char *patterns; /**< As tb_gui_match_patterns() takes; NULL is every file. */
} tb_file_filter;

/** @brief A file dialog's answer. @param path The path chosen, absolute,
 * borrowed for the call; NULL when the dialog was cancelled. @param user
 * The dialog's. */
typedef void tb_file_dialog_callback(const char *path, void *user);

/** @brief A file dialog. Zero opens a file of any kind from the process's
 * directory. */
typedef struct tb_file_dialog_desc
{
    tb_file_dialog_mode mode;
    const char *title;             /**< NULL is "Open", "Save As" or "Choose a Folder". */
    const char *directory;         /**< Shown first; NULL is the process's. */
    const char *name;              /**< The name first proposed, to save as; NULL for none. */
    const tb_file_filter *filters; /**< Offered in a list; the first is used first. Copied. */
    size_t filter_count;           /**< At most 16 are kept. */
    /** Added to a name saved without an extension: ".txt". NULL for none. */
    const char *default_extension;
    /** Saving over a file is not asked about: the application asks, or
     * does not mind. */
    bool no_overwrite_confirm;
    const tb_image *folder_image; /**< For its browser's icon grid; see #tb_file_browser_desc. */
    const tb_image *file_image;
    tb_file_dialog_callback *callback; /**< Optional. */
    void *user;                        /**< Given to it. */
} tb_file_dialog_desc;

/**
 * @brief Show a file dialog, modally, in the middle of the root's grid: a
 * list of places, a file browser, a field for the name, the filters, and
 * the buttons. The engine draws it; the operating system's is never asked
 * for.
 *
 * The button, Enter in the name field, or a file activated answers it:
 * with the file named or chosen; with the name to save as, after asking
 * when a file of that name is there; or with the folder named, chosen, or
 * shown. A folder named where a file is wanted is gone into. Escape, or
 * Cancel, answers with no path. Answering destroys the dialog and then
 * calls the callback; destroying it otherwise calls nothing.
 * @param gui Required.
 * @param desc Optional.
 * @return The dialog, a widget of the kind "filedialog", the root's: stale once it is answered or
 * destroyed (tb_widget_destroy()).
 */
TB_API tb_widget tb_gui_file_dialog(tb_gui *gui, const tb_file_dialog_desc *desc);

/** @brief A file dialog's browser; none for another kind.
 * @param dialog A file dialog.
 * @return The browser, the dialog's: stale once the dialog is answered or destroyed. None for a
 * stale handle or another kind. */
TB_API tb_widget tb_file_dialog_browser(tb_widget dialog);

/** @brief A file dialog's name field, an entry; none for another kind.
 * @param dialog A file dialog.
 * @return The entry, the dialog's: stale once the dialog is answered or destroyed. None for a
 * stale handle or another kind. */
TB_API tb_widget tb_file_dialog_name_field(tb_widget dialog);

/** @brief Do what a file dialog's button does.
 * @param dialog A file dialog; a stale handle returns false.
 * @return false for another
 * kind; true whether or not the dialog was answered. */
TB_API bool tb_file_dialog_accept(tb_widget dialog);

/** @brief Answer a file dialog with no path, as Cancel does.
 * @param dialog A file dialog.
 * @return false for a stale handle or another kind. */
TB_API bool tb_file_dialog_cancel(tb_widget dialog);

/** @brief The kinds "filebrowser" and "filedialog".
 * @return The kind, with static storage duration; never NULL.
 * @par Threading Thread-safe. */
TB_API const tb_widget_class *tb_file_browser_class(void);
/** @brief The kind "filedialog", as tb_file_browser_class() is the kind "filebrowser".
 * @return The kind, with static storage duration; never NULL.
 * @par Threading Thread-safe. */
TB_API const tb_widget_class *tb_file_dialog_class(void);

/* ---------------------------------------------------------------------------
 * Images and canvases.
 * ------------------------------------------------------------------------- */

/** @brief How an image fills its widget, after CSS's `object-fit`. */
typedef enum tb_image_fit
{
    TB_IMAGE_FIT_NONE,      /**< Its own size, a pixel a unit. */
    TB_IMAGE_FIT_CONTAIN,   /**< As large as it fits whole, its shape kept. */
    TB_IMAGE_FIT_COVER,     /**< As small as it covers the widget, its shape kept; cut off. */
    TB_IMAGE_FIT_FILL,      /**< Stretched to the widget. */
    TB_IMAGE_FIT_SCALE_DOWN /**< As contain, but never larger than its own size. */
} tb_image_fit;

/**
 * @brief The rectangle an image of a size is drawn in to fit a rectangle,
 * placed by an anchor.
 * @param size The image's size, in units; zero draws nothing.
 * @param rect The rectangle to fit it in, in units.
 * @param fit How it fills the rectangle; a value that is not a #tb_image_fit keeps its own size.
 * @param anchor Where in `rect` it sits when it does not fill it; a value that is not a
 * #tb_gui_anchor is the center.
 * @return The rectangle, in units; one of no size, at `rect`'s x and y, for an image whose width
 * or height is not more than 0.
 * @par Threading Thread-safe.
 */
TB_API tb_canvas_rect tb_gui_fit_rect(tb_vec2 size, tb_canvas_rect rect, tb_image_fit fit,
                                      tb_gui_anchor anchor);

/** @brief An image in a widget: a canvas image (tb_image_create()), drawn
 * by its fit, placed by its anchor, and tinted. Properties: `fit`,
 * `anchor`, `tint`, `width`, `height`.
 *
 * The image is the caller's, given as `image`, or a file's, named by
 * `path`: the widget then loads it (tb_image_load()), owns it, and
 * destroys it with itself, so a picture from a file is one declaration. */
typedef struct tb_image_widget_desc
{
    /** Borrowed; it outlives the widget, or is replaced first. NULL draws
     * nothing, unless `path` names a file. */
    const tb_image *image;
    tb_image_fit fit;     /**< Its own size unless chosen. */
    tb_gui_anchor anchor; /**< Where it sits when it does not fill the widget. */
    float width;          /**< Units across it wants; 0 is the image's pixels. */
    float height;         /**< Units down it wants; 0 is the image's pixels. */
    /** A file to load the image from when `image` is NULL: BMP, JPEG, PNG or
     * TGA; UTF-8; read during the call. NULL for none. The widget owns the
     * image it loads, and destroys it when it is destroyed or given
     * another image, outside a frame that drew it. */
    const char *path;
    /** With `path`: the renderer the image is made with; required, and it
     * outlives the widget. */
    tb_renderer *renderer;
    /** With `path`: the VFS it names a file of, borrowed for the call;
     * NULL for a path of the file system. */
    struct tb_vfs *vfs;
    /** With `path`: how the image is read when scaled; linear by default. */
    tb_image_filter filter;
    /** With `path`: receives why the file could not be loaded, and is left
     * alone when it was; NULL when nobody asks. The widget is made either
     * way, and draws nothing until it is given an image. */
    tb_image_error *error;
} tb_image_widget_desc;

/** @brief Make an image widget, tinted white.
 * @param parent The widget it is made in, as its last child.
 * @param desc Optional.
 * @return None when `parent` is stale. A file that could not be loaded
 * still gives a widget, with no image: `desc->error` says why. */
TB_API tb_widget tb_image_widget(tb_widget parent, const tb_image_widget_desc *desc);

/** @brief Draw another image. An image the widget loaded from a file is
 * destroyed.
 * @param widget An image widget.
 * @param image Borrowed; NULL for none.
 * @return false for a stale handle or another kind. */
TB_API bool tb_image_widget_set_image(tb_widget widget, const tb_image *image);

/** @brief The image drawn; NULL for none.
 * @param widget An image widget.
 * @return The image drawn, borrowed: the caller's own, or the one the widget loaded from a file,
 * which lasts until the widget is given another or is destroyed. NULL for none, a stale handle, or
 * another kind. */
TB_API const tb_image *tb_image_widget_image(tb_widget widget);

/** @brief Draw a canvas widget's content: called each update with the
 * paint functions (tb_gui_paint_fill() and the rest), clipped to it.
 * @param widget The canvas widget. @param paint Its rectangle and clip.
 * @param user The widget's argument. */
typedef void tb_canvas_widget_draw(tb_widget widget, tb_gui_paint *paint, void *user);

/** @brief A canvas widget: content drawn by the caller, after Tk's `canvas`
 * drawn by hand; its input comes by bindings. It takes the focus on a
 * click. Properties: `width`, `height`, `background`. */
typedef struct tb_canvas_widget_desc
{
    float width;                 /**< Units across it wants. */
    float height;                /**< Units down it wants. */
    bool background;             /**< Its style's box drawn first. */
    tb_canvas_widget_draw *draw; /**< Optional. */
    void *user;                  /**< Given to it. */
} tb_canvas_widget_desc;

/** @brief Make a canvas widget.
 * @param parent The widget it is made in, as its last child.
 * @param desc Optional. @return None when
 * `parent` is stale. */
TB_API tb_widget tb_canvas_widget(tb_widget parent, const tb_canvas_widget_desc *desc);

/** @brief Draw a canvas widget's content with another callback.
 * @param widget A canvas widget.
 * @param draw Optional.
 * @param user Given to `draw`.
 * @return false for a stale handle or another kind. */
TB_API bool tb_canvas_widget_set_draw(tb_widget widget, tb_canvas_widget_draw *draw, void *user);

/* ---------------------------------------------------------------------------
 * Separators, labeled frames, switches, segmented controls, and bars.
 * ------------------------------------------------------------------------- */

/** @brief A separator's options. */
typedef struct tb_separator_desc
{
    /** #TB_GUI_ORIENT_HORIZONTAL, a line across, or vertical, a line down. */
    tb_gui_orient orient;
} tb_separator_desc;

/**
 * @brief Make a separator, a line between groups of widgets, after
 * `ttk.Separator`. It wants only its thickness; stick it to its cell's
 * edges along its length (#TB_STICKY_EW for a horizontal one).
 * @param parent The widget it is made in, as its last child.
 * @param desc NULL for a horizontal one.
 * @return The separator, its parent's: stale once it or an ancestor is destroyed
 * (tb_widget_destroy()). None when `parent` is stale.
 */
TB_API tb_widget tb_separator(tb_widget parent, const tb_separator_desc *desc);

/** @brief A labeled frame's options. */
typedef struct tb_labelframe_desc
{
    const char *text; /**< Its title, above its box; NULL or "" for none. */
    float padding;    /**< Units between its box's edges and its children, beside its style's. */
} tb_labelframe_desc;

/**
 * @brief Make a labeled frame, Tk's `labelframe`: a box around a group of
 * widgets, laid out in its grid, under a title.
 * @param parent The widget it is made in, as its last child.
 * @param desc NULL for none of the above.
 * @return The labeled frame, its parent's: stale once it or an ancestor is destroyed
 * (tb_widget_destroy()). None when `parent` is stale.
 */
TB_API tb_widget tb_labelframe(tb_widget parent, const tb_labelframe_desc *desc);

/** @brief A switch's options: a check button's. */
typedef struct tb_switch_desc
{
    const char *text;         /**< Beside it; NULL for none. */
    tb_var variable;          /**< The variable it shows and sets; none for its own state. */
    const char *on_value;     /**< Its variable's value when on; NULL is "1". */
    const char *off_value;    /**< When off; NULL is "0". */
    tb_gui_callback *command; /**< Called when the user turns it. */
    void *user;               /**< Given to it. */
} tb_switch_desc;

/**
 * @brief Make a switch: a check button drawn as a track with a knob, on
 * while its variable holds its on value. It has a check button's
 * properties, and is turned as one is.
 * @param parent The widget it is made in, as its last child.
 * @param desc NULL for none of the above.
 * @return The switch, its parent's: stale once it or an ancestor is destroyed
 * (tb_widget_destroy()). None when `parent` is stale.
 */
TB_API tb_widget tb_switch(tb_widget parent, const tb_switch_desc *desc);

/** @brief A segmented control's options. */
typedef struct tb_segmented_desc
{
    const char *values; /**< Its segments' texts, a line each; NULL for none. */
    size_t current;     /**< The segment chosen at first, without a variable. */
    /** A text variable holds the chosen segment's text, any other its
     * index; none for its own state. */
    tb_var variable;
    tb_gui_callback *command; /**< Called when the user chooses another. */
    void *user;               /**< Given to it. */
} tb_segmented_desc;

/**
 * @brief Make a segmented control: a few values side by side in one
 * track, one of them chosen, as a row of radio buttons is. A press chooses
 * a segment; with the focus, Left and Right choose the one before or
 * after, Home and End the first and the last.
 * @param parent The widget it is made in, as its last child.
 * @param desc NULL for none of the above.
 * @return The segmented control, its parent's: stale once it or an ancestor is destroyed
 * (tb_widget_destroy()). None when `parent` is stale.
 */
TB_API tb_widget tb_segmented(tb_widget parent, const tb_segmented_desc *desc);

/** @brief The index of the segment chosen; SIZE_MAX for none, or a widget
 * of another kind.
 * @param widget A segmented control.
 * @return The index; SIZE_MAX for none, a stale handle, or another kind. */
TB_API size_t tb_segmented_current(tb_widget widget);

/** @brief Choose a segment, as a program does: no event is sent.
 * @param widget A segmented control; a stale handle returns false.
 * @param index The segment, from 0.
 * @return false for an index past its segments, or a widget of another kind. */
TB_API bool tb_segmented_select(tb_widget widget, size_t index);

/**
 * @brief Make a tool bar: a frame with a background, of the style class
 * "Toolbar.Frame", for a row of buttons of the class "Tool.Button" along a
 * window's top.
 * @param parent The widget it is made in, as its last child.
 * @return The tool bar, its parent's: stale once it or an ancestor is destroyed
 * (tb_widget_destroy()). None when `parent` is stale.
 */
TB_API tb_widget tb_toolbar(tb_widget parent);

/** @brief Make a status bar: a frame with a background, of the style class
 * "Statusbar.Frame", for labels along a window's bottom.
 * @param parent The widget it is made in, as its last child.
 * @return The status bar, its parent's: stale once it or an ancestor is destroyed
 * (tb_widget_destroy()). None when `parent` is stale. */
TB_API tb_widget tb_statusbar(tb_widget parent);

/* ---------------------------------------------------------------------------
 * Surfaces.
 * ------------------------------------------------------------------------- */

/** @brief A surface's options. */
typedef struct tb_surface_desc
{
    float width;  /**< Units across it wants; 0 for what its cell gives it. */
    float height; /**< Units down it wants. */
    /** Optional: paints over the scene, as tb_surface_set_draw() sets. */
    void (*draw)(tb_widget surface, tb_gui_paint *paint, void *user);
    void *user; /**< Given to `draw`. */
} tb_surface_desc;

/**
 * @brief Make a surface: a rectangle of the GUI that the renderer draws the
 * 3D scene in, for a tool's viewport or an application's 3D view. It draws
 * nothing itself but its style's border and focus ring, so that the scene
 * behind the GUI shows through it; what is around it must cover the rest.
 * It takes the mouse, and the focus on a click, so that its bindings have
 * the keys.
 *
 * The scene is placed in it by tb_surface_show(), each frame.
 *
 * @param parent The widget it is made in, as its last child.
 * @param desc NULL for a surface of no size of its own.
 * @return The surface, its parent's: stale once it or an ancestor is destroyed
 * (tb_widget_destroy()). None when `parent` is stale.
 */
TB_API tb_widget tb_surface(tb_widget parent, const tb_surface_desc *desc);

/**
 * @brief Place the renderer's camera in a surface for the frame being
 * drawn (tb_renderer_set_camera_rect()), by the rectangle the last layout
 * gave it: call it each frame, after tb_gui_update().
 * @param surface A surface; one hidden, stale, or of another kind gives the
 * camera the whole viewport again.
 * @param renderer Required.
 * @return Whether the scene is shown in the surface.
 */
TB_API bool tb_surface_show(tb_widget surface, tb_renderer *renderer);

/**
 * @brief A point of the GUI as a point of a surface's picture, for
 * tb_camera_ray(): (-1, -1) at the surface's bottom left, (1, 1) at its
 * top right.
 * @param surface A surface.
 * @param position In units of the GUI, as tb_gui_event::position.
 * @return The point; (0, 0) for a surface of no size, one the last layout did not show, or a stale
 * handle.
 */
TB_API tb_vec2 tb_surface_point(tb_widget surface, tb_vec2 position);

/** @brief A surface's aspect, width over height, for tb_camera_ray(); 1
 * for one of no size.
 * @param surface A surface.
 * @return The aspect; 1 for a surface of no size, one the last layout did not show, or a stale
 * handle. */
TB_API float tb_surface_aspect(tb_widget surface);

/** @brief The engine's kinds.
 * @return The separator's kind, with static storage duration; never NULL.
 * @par Threading Thread-safe. */
TB_API const tb_widget_class *tb_separator_class(void);
/** @brief See tb_frame_class().
 * @return The labeled frame's kind, with static storage duration; never NULL.
 * @par Threading Thread-safe. */
TB_API const tb_widget_class *tb_labelframe_class(void);
/** @brief See tb_frame_class().
 * @return The switch's kind, with static storage duration; never NULL.
 * @par Threading Thread-safe. */
TB_API const tb_widget_class *tb_switch_class(void);
/** @brief See tb_frame_class().
 * @return The segmented control's kind, with static storage duration; never NULL.
 * @par Threading Thread-safe. */
TB_API const tb_widget_class *tb_segmented_class(void);
/** @brief See tb_frame_class().
 * @return The surface's kind, with static storage duration; never NULL.
 * @par Threading Thread-safe. */
TB_API const tb_widget_class *tb_surface_class(void);

/** @brief The kinds of trees, notebooks, paned windows, message dialogs,
 * images, and canvases.
 * @return The tree's kind, with static storage duration; never NULL.
 * @par Threading Thread-safe. */
TB_API const tb_widget_class *tb_treeview_class(void);
/** @brief See tb_treeview_class().
 * @return The table's kind, with static storage duration; never NULL.
 * @par Threading Thread-safe. */
TB_API const tb_widget_class *tb_table_view_class(void);
/** @brief See tb_treeview_class().
 * @return The icon grid's kind, with static storage duration; never NULL.
 * @par Threading Thread-safe. */
TB_API const tb_widget_class *tb_iconview_class(void);
/** @brief See tb_treeview_class().
 * @return The notebook's kind, with static storage duration; never NULL.
 * @par Threading Thread-safe. */
TB_API const tb_widget_class *tb_notebook_class(void);
/** @brief See tb_treeview_class().
 * @return The paned window's kind, with static storage duration; never NULL.
 * @par Threading Thread-safe. */
TB_API const tb_widget_class *tb_panedwindow_class(void);
/** @brief See tb_treeview_class().
 * @return The message dialog's kind, with static storage duration; never NULL.
 * @par Threading Thread-safe. */
TB_API const tb_widget_class *tb_message_box_class(void);
/** @brief See tb_treeview_class().
 * @return The image widget's kind, with static storage duration; never NULL.
 * @par Threading Thread-safe. */
TB_API const tb_widget_class *tb_image_widget_class(void);
/** @brief See tb_treeview_class().
 * @return The canvas widget's kind, with static storage duration; never NULL.
 * @par Threading Thread-safe. */
TB_API const tb_widget_class *tb_canvas_widget_class(void);

/* ---------------------------------------------------------------------------
 * Animation.
 *
 * The primitive layer is three numbers of a widget that drawing and the
 * mouse follow and layout does not (its opacity, its shift, its scale),
 * and tb_widget_animate(), which moves any property that is a number, two
 * numbers or a color from one value to another over a time. The
 * productivity layer is the fades, slides and screen transitions made of
 * them, and the styles of a look that ease between states.
 *
 * Animations advance by the seconds tb_gui_update() is given, so they take
 * the same time at any frame rate, whatever a game's fixed tick is.
 * ------------------------------------------------------------------------- */

/**
 * @brief Draw a widget, and every widget in it, more or less see-through:
 * 1 as it is, 0 not at all. Its place in its grid is not changed, and it
 * takes the mouse as before. Also the `opacity` property.
 * @param widget Any widget.
 * @param opacity From 0 to 1; kept within them.
 * @return false for a stale handle.
 */
TB_API bool tb_widget_set_opacity(tb_widget widget, float opacity);

/** @brief A widget's own opacity; 1 for a stale handle.
 * @param widget Any widget.
 * @return The opacity, from 0 to 1; 1 for a stale handle. */
TB_API float tb_widget_opacity(tb_widget widget);

/**
 * @brief Draw a widget, and every widget in it, moved from where its grid
 * places it, in units: a panel that slides in. The mouse finds it where it
 * is drawn. Layout is not changed, so nothing around it moves, and it is
 * still clipped by the widgets it is in. Also the `shift` property.
 * @param widget Any widget.
 * @param shift Units across and down; both finite.
 * @return false for a stale handle.
 */
TB_API bool tb_widget_set_shift(tb_widget widget, tb_vec2 shift);

/** @brief A widget's own shift; zero for a stale handle.
 * @param widget Any widget.
 * @return The shift, in units; zero for a stale handle. */
TB_API tb_vec2 tb_widget_shift(tb_widget widget);

/**
 * @brief Draw a widget, and every widget in it, larger or smaller about its
 * middle: a button that grows under the mouse. The mouse finds it where it
 * is drawn. Layout is not changed. Text is drawn at the size it comes to,
 * so a scale that changes every frame draws its glyphs anew each frame.
 * Also the `scale` property.
 * @param widget Any widget.
 * @param scale More than 0, and finite.
 * @return false, changing nothing, for a stale handle, or a scale that is not more than 0 or not
 * finite.
 */
TB_API bool tb_widget_set_scale(tb_widget widget, float scale);

/** @brief A widget's own scale; 1 for a stale handle.
 * @param widget Any widget.
 * @return The scale; 1 for a stale handle. */
TB_API float tb_widget_scale(tb_widget widget);

/**
 * @brief A point of the GUI as a widget sees it: undone are the shifts
 * and scales of the widget and of those it is in, so that the point is
 * compared with tb_widget_rect(). The events a widget is given hold the
 * mouse's place this way already.
 * @param widget Any widget.
 * @param point A point of the GUI, in units.
 * @return The point as it is, for a stale handle.
 */
TB_API tb_vec2 tb_widget_point(tb_widget widget, tb_vec2 point);

/** @brief How an animation's time becomes its progress. */
typedef enum tb_gui_ease
{
    TB_GUI_EASE_OUT,         /**< Fast, then slowing: what an interface answers with. Zero. */
    TB_GUI_EASE_LINEAR,      /**< At one speed. */
    TB_GUI_EASE_IN,          /**< Slow, then faster: what leaves. */
    TB_GUI_EASE_IN_OUT,      /**< Slow at both ends: what moves across. */
    TB_GUI_EASE_OUT_BACK,    /**< Past its end, and back: a pop. */
    TB_GUI_EASE_OUT_BOUNCE,  /**< Dropped, with bounces. */
    TB_GUI_EASE_OUT_ELASTIC, /**< Past its end and back several times: a spring. */
    TB_GUI_EASE_COUNT
} tb_gui_ease;

/**
 * @brief The progress of an animation at a part of its time.
 * @param ease The curve; one that is not known is linear.
 * @param t From 0 to 1; kept within them.
 * @return 0 at 0 and 1 at 1; some curves pass 1 on the way.
 * @par Threading Thread-safe.
 */
TB_API float tb_gui_ease_at(tb_gui_ease ease, float t);

/** @brief An animation of a GUI: a handle, stale once it ended. */
typedef struct tb_animation
{
    tb_gui *gui;
    uint32_t index;
    uint32_t generation;
} tb_animation;

/** @brief No animation. */
#define TB_ANIMATION_NONE (TB_LITERAL(tb_animation){NULL, 0, 0})

/**
 * @brief Called when an animation ends.
 * @param widget Its widget.
 * @param finished true when it reached its end; false when it was stopped,
 * or replaced by another of the same property.
 * @param user As given.
 */
typedef void tb_animation_done(tb_widget widget, bool finished, void *user);

/** @brief An animation. Zero but for `property` and `to` is 0.2 seconds
 * from the value the property has, eased out, once. */
typedef struct tb_animation_desc
{
    /** The property: `opacity`, `shift`, `scale`, or any of the widget's
     * of type #TB_GUI_TYPE_FLOAT, #TB_GUI_TYPE_VEC2 or #TB_GUI_TYPE_COLOR,
     * as a progress bar's `value`. Required; of the widget's kind. */
    const char *property;
    tb_gui_value to;   /**< Where it ends; of the property's type. */
    tb_gui_value from; /**< Where it starts, when `has_from`. */
    /** Start from `from`; otherwise from the value the property has when
     * the animation starts, after its delay. */
    bool has_from;
    double duration; /**< Seconds; 0 is #TB_GUI_ANIMATION_SECONDS. */
    double delay;    /**< Seconds before it starts. */
    tb_gui_ease ease;
    /** Times it runs again after the first; -1 for until it is stopped. */
    int32_t repeat;
    bool yoyo; /**< Each other run goes back, from `to` to `from`. */
    /** Start when this animation ends, then wait `delay`: a sequence. One
     * that has ended already, or none, starts it now. */
    tb_animation after;
    tb_animation_done *done; /**< Optional. */
    void *user;              /**< Given to it. */
} tb_animation_desc;

/** @brief The seconds an animation takes by default. */
#define TB_GUI_ANIMATION_SECONDS 0.2

/**
 * @brief Animate a property of a widget: each tb_gui_update() sets it
 * nearer its end, by the seconds the update is given, and at its end sets
 * it to `to` exactly.
 *
 * An animation of a property replaces the one running on the same property
 * of the same widget, which is told it did not finish; the new one starts
 * from where the property is. One that waits for another (`after`) replaces
 * nothing until its turn comes, so a fade in followed by a fade out is two
 * animations of `opacity`. A widget destroyed takes its animations with
 * it, without their callbacks: they end at the next tb_gui_update(), and
 * until then tb_animation_running() is true of them, and
 * tb_gui_animation_count() counts them.
 *
 * @param widget Any widget.
 * @param desc Required.
 * @return The animation, stale once it has ended; #TB_ANIMATION_NONE for a stale handle, a
 * property the widget has not, one of another type than a number, two numbers or a color, a `to`
 * of another type than the property's, a `from` of another type when `has_from`, a `to` or a
 * `from` with a number that is not finite, a duration or a delay that is below 0 or not a number,
 * or a widget destroyed by the callback of the animation this one replaced. Nothing is changed
 * when it is none.
 */
TB_API tb_animation tb_widget_animate(tb_widget widget, const tb_animation_desc *desc);

/** @brief Whether an animation has not ended: it waits, or runs.
 * @param animation Any animation.
 * @return false once it has ended or was stopped, and for #TB_ANIMATION_NONE. */
TB_API bool tb_animation_running(tb_animation animation);

/**
 * @brief End an animation now.
 * @param animation The animation; one that has ended, or none, does nothing.
 * @param finish true sets its property to its end first, and tells its
 * callback it finished; false leaves the property where it is.
 * @return false when it had ended already.
 */
TB_API bool tb_animation_stop(tb_animation animation, bool finish);

/** @brief End every animation of a widget, as tb_animation_stop() does.
 * @param widget Any widget; a stale handle ends none and returns 0.
 * @param finish As tb_animation_stop()'s, for each.
 * @return How many were ended. */
TB_API size_t tb_widget_stop_animations(tb_widget widget, bool finish);

/** @brief How many animations a GUI has that have not ended.
 * @param gui Required.
 * @return The count, those that wait for a delay or for another included. */
TB_API size_t tb_gui_animation_count(const tb_gui *gui);

/**
 * @brief Fade a widget to an opacity, from the one it has: the productivity
 * layer's tb_widget_animate() of `opacity`.
 * @param widget Any widget.
 * @param opacity Where it ends, from 0 to 1; kept within them.
 * @param seconds 0 is #TB_GUI_ANIMATION_SECONDS.
 * @return The animation, the GUI's: stale once it has ended (tb_animation_running()).
 * #TB_ANIMATION_NONE, with nothing changed, for a stale handle, an opacity that is not a number,
 * or seconds below 0 or not a number.
 */
TB_API tb_animation tb_widget_fade(tb_widget widget, float opacity, double seconds);

/**
 * @brief Slide a widget into its place from a shift, eased out: a panel
 * that comes in from a side. tb_widget_animate() of `shift`, to zero.
 * @param widget Any widget.
 * @param from Where it starts, in units from its place.
 * @param seconds 0 is #TB_GUI_ANIMATION_SECONDS.
 * @return The animation, the GUI's: stale once it has ended (tb_animation_running()).
 * #TB_ANIMATION_NONE, with nothing changed, for a stale handle, a `from` that is not finite, or
 * seconds below 0 or not a number.
 */
TB_API tb_animation tb_widget_slide_in(tb_widget widget, tb_vec2 from, double seconds);

/** @brief How one screen gives way to another. */
typedef enum tb_gui_transition
{
    TB_GUI_TRANSITION_FADE,  /**< The old fades out as the new fades in. Zero. */
    TB_GUI_TRANSITION_LEFT,  /**< The new comes from the right; the old leaves to the left. */
    TB_GUI_TRANSITION_RIGHT, /**< The new comes from the left; the old leaves to the right. */
    TB_GUI_TRANSITION_UP,    /**< The new comes from below. */
    TB_GUI_TRANSITION_DOWN,  /**< The new comes from above. */
    TB_GUI_TRANSITION_ZOOM,  /**< The new grows into place as the old fades. */
    TB_GUI_TRANSITION_COUNT
} tb_gui_transition;

/**
 * @brief Go from one screen to another, as menus do: `to` is shown and
 * comes in while `from` goes out, and `from` is hidden when it has gone,
 * with its opacity, shift and scale put back. Neither is made or
 * destroyed, so a game's menus are built once.
 *
 * Both are widgets in one cell, or cells that overlap, of one parent, as
 * the pages of a menu are. The focus moves to `to`'s default
 * (tb_widget_focus_default()) when the focus was in `from`.
 *
 * @param from The screen shown now; may be #TB_WIDGET_NONE, to bring `to`
 * in alone.
 * @param to The screen to show; may be #TB_WIDGET_NONE, to send `from` out
 * alone.
 * @param how The way one gives way to the other; a value that is no #tb_gui_transition fades.
 * @param seconds 0 is #TB_GUI_ANIMATION_SECONDS.
 * @return The animation that ends last; #TB_ANIMATION_NONE when both are
 * stale or none, and, with neither screen changed, for seconds below 0 or
 * not a number.
 */
TB_API tb_animation tb_gui_transition_between(tb_widget from, tb_widget to, tb_gui_transition how,
                                              double seconds);

/* ---------------------------------------------------------------------------
 * Groups that fold, vector fields, colors, and the inspector.
 *
 * What a tool's panel of properties is made of. The primitive layer is the
 * kinds themselves: an expander, a vector field, a color picker and its
 * button. The productivity layer is the inspector, which builds a row of
 * the right kind for each field of a table, reads an object through it and
 * writes the user's edits back, into a history when it is given one.
 * ------------------------------------------------------------------------- */

/** @brief An expander's options. Zero is an open group without a title. */
typedef struct tb_expander_desc
{
    const char *text;         /**< Its heading; copied; NULL for none. */
    bool closed;              /**< It starts folded. */
    tb_gui_callback *command; /**< Called when the user folds or unfolds it. */
    void *user;               /**< Given to the command. */
} tb_expander_desc;

/**
 * @brief Make an expander: a heading with a mark that shows and hides what
 * is under it, a group of an inspector or a section of a form. A click on
 * the heading, or Space or Enter with the focus, folds and unfolds it; Left
 * folds and Right unfolds.
 *
 * What it shows is gridded in its content, tb_expander_content(), not in
 * the expander itself. Properties: `text`, `open`, `command`.
 *
 * @param parent The widget it is made in, as its last child.
 * @param desc Optional.
 * @return None when `parent` is stale.
 */
TB_API tb_widget tb_expander(tb_widget parent, const tb_expander_desc *desc);

/** @brief The frame an expander shows and hides: the parent of what is in
 * it.
 * @param expander An expander.
 * @return None for a stale handle or another kind. */
TB_API tb_widget tb_expander_content(tb_widget expander);

/** @brief Whether an expander is unfolded. false for another kind.
 * @param expander An expander.
 * @return false when it is folded, and for a stale handle or another kind. */
TB_API bool tb_expander_open(tb_widget expander);

/** @brief Fold or unfold an expander, as a program does: its command is not
 * called.
 * @param expander An expander.
 * @param open true unfolds it; false folds it.
 * @return false for a stale handle or another kind. */
TB_API bool tb_expander_set_open(tb_widget expander, bool open);

/** @brief The kind of expanders.
 * @return The kind, with static storage duration; never NULL.
 * @par Threading Thread-safe. */
TB_API const tb_widget_class *tb_expander_class(void);

/** @brief The most numbers a vector field holds. */
#define TB_VECTOR_MOST 4

/** @brief A vector field's options. Zero is three numbers named X, Y and Z,
 * of any size, stepped by 0.1. */
typedef struct tb_vector_desc
{
    int32_t count; /**< Numbers, from 1 to #TB_VECTOR_MOST; 0 is 3. */
    /** A name before each: copied; NULL names them X, Y, Z and W. An empty
     * name shows none. */
    const char *const *labels;
    const float *values;      /**< Their first values, `count` of them; NULL for zeros. */
    float from;               /**< The least each is; with `to` both 0, any. */
    float to;                 /**< The most each is. */
    float increment;          /**< What an arrow steps by; 0 is 0.1. */
    const char *format;       /**< As a spin box's; NULL for the increment's digits. */
    int32_t width;            /**< Characters each field is wide; 0 is 6. */
    tb_gui_callback *command; /**< Called when the user changes a number. */
    void *user;               /**< Given to the command. */
} tb_vector_desc;

/**
 * @brief Make a vector field: a row of named numbers edited as spin boxes
 * are, as a position, a size or a rotation is. It sends
 * #TB_GUI_EVENT_CHANGED when the user changes one.
 * @param parent The widget it is made in, as its last child.
 * @param desc Optional.
 * @return None when `parent` is stale.
 */
TB_API tb_widget tb_vector(tb_widget parent, const tb_vector_desc *desc);

/** @brief A vector field's numbers.
 * @param vector A vector field; a stale handle gives 0, as another kind does, and writes nothing.
 * @param[out] values Required; room for
 * #TB_VECTOR_MOST. @return How many it has; 0 for another kind. */
TB_API int32_t tb_vector_get(tb_widget vector, float *values);

/** @brief Set a vector field's numbers, as a program does: no event is
 * sent.
 * @param vector A vector field.
 * @param values Required; as many as the field has are read, up to
 * `count`.
 * @param count How many `values` holds; 0 or less sets none.
 * @return false for a stale handle or another kind. */
TB_API bool tb_vector_set(tb_widget vector, const float *values, int32_t count);

/** @brief The kind of vector fields.
 * @return The kind, with static storage duration; never NULL.
 * @par Threading Thread-safe. */
TB_API const tb_widget_class *tb_vector_class(void);

/**
 * @brief A color from its hue, saturation and value, each from 0 to 1, and
 * its alpha: the model a color picker shows.
 * @param hue Round the wheel from red, from 0 to 1; kept within them, and 1 is red again.
 * @param saturation From 0, a gray, to 1; kept within them.
 * @param value From 0, black, to 1; kept within them.
 * @param alpha Given to the color as it is.
 * @return The color, RGBA, by value.
 * @par Threading Thread-safe.
 */
TB_API tb_vec4 tb_color_from_hsv(float hue, float saturation, float value, float alpha);

/** @brief A color's hue, saturation and value, each from 0 to 1. A gray has
 * a hue of 0.
 * @param color Its red, green and blue, each from 0 to 1 and not checked; its alpha is not read.
 * @param[out] hue Required. @param[out] saturation Required.
 * @param[out] value Required. @par Threading Thread-safe. */
TB_API void tb_color_to_hsv(tb_vec4 color, float *hue, float *saturation, float *value);

/** @brief The bytes a color's text takes at most, its terminator included. */
#define TB_COLOR_TEXT_SIZE 10

/**
 * @brief Write a color as text: `#rrggbb`, or `#rrggbbaa` when `alpha`.
 * @param color Each channel is kept within 0 to 1, and rounded to a byte.
 * @param alpha true writes its alpha too.
 * @param[out] text Required; #TB_COLOR_TEXT_SIZE bytes.
 * @par Threading Thread-safe.
 */
TB_API void tb_color_format(tb_vec4 color, bool alpha, char *text);

/**
 * @brief Read a color from text: `#rgb`, `#rrggbb` or `#rrggbbaa`, with or
 * without the `#`, in either case. Without alpha, it is opaque.
 * @param text Required.
 * @param[out] color Required; unchanged when the text is not a color.
 * @return Whether it was one.
 * @par Threading Thread-safe.
 */
TB_API bool tb_color_parse(const char *text, tb_vec4 *color);

/** @brief A color picker's, and a color button's, options. Zero is opaque
 * white without alpha. */
typedef struct tb_color_desc
{
    tb_vec4 color; /**< Its first color; all zero is opaque white. */
    bool alpha;    /**< It edits alpha too. */
    /** Optional: a text variable holding the color as tb_color_format()
     * writes it, as a setting does. */
    tb_var variable;
    tb_gui_callback *command; /**< Called when the user changes the color. */
    void *user;               /**< Given to the command. */
} tb_color_desc;

/**
 * @brief Make a color picker: a square of saturation and value, a bar of
 * hues, a bar of alpha when it has one, and a field of the color's text.
 * Each is dragged, and the field typed in. It sends #TB_GUI_EVENT_CHANGED
 * as the user changes the color. Properties: `color`, `alpha`, `variable`,
 * `command`.
 * @param parent The widget it is made in, as its last child.
 * @param desc Optional.
 * @return None when `parent` is stale.
 */
TB_API tb_widget tb_colorpicker(tb_widget parent, const tb_color_desc *desc);

/**
 * @brief Make a color button: a swatch of its color that opens a color
 * picker below it when it is pressed, the productivity layer's use of the
 * picker. It sends #TB_GUI_EVENT_CHANGED as the user changes the color.
 * Properties: `color`, `alpha`, `variable`, `command`.
 * @param parent The widget it is made in, as its last child.
 * @param desc Optional.
 * @return None when `parent` is stale.
 */
TB_API tb_widget tb_colorbutton(tb_widget parent, const tb_color_desc *desc);

/** @brief The color of a color picker or a color button; opaque white for
 * another kind.
 * @param widget A color picker or a color button.
 * @return The color, RGBA from 0 to 1, by value: its variable's, when it has one that holds a
 * color. Opaque white for a stale handle or another kind. */
TB_API tb_vec4 tb_color_widget_get(tb_widget widget);

/** @brief Set the color of a color picker or a color button, as a program
 * does: no event is sent.
 * @param widget A color picker or a color button; a stale handle returns false, as another kind
 * does.
 * @param color Each channel is kept within 0 to 1, and alpha is 1 for a widget without alpha; its
 * variable is given the color's text. A channel that is not a number changes nothing and returns
 * false.
 * @return false for another kind. */
TB_API bool tb_color_widget_set(tb_widget widget, tb_vec4 color);

/** @brief The kind of color pickers.
 * @return The kind, with static storage duration; never NULL.
 * @par Threading Thread-safe. */
TB_API const tb_widget_class *tb_colorpicker_class(void);

/** @brief The kind of color buttons.
 * @return The kind, with static storage duration; never NULL.
 * @par Threading Thread-safe. */
TB_API const tb_widget_class *tb_colorbutton_class(void);

/* An inspector's table is the data model's: a #tb_data_member for each
 * row, with its name, label, kind, group, range, step, choices and
 * documentation, and where it is in a C structure (badger/data.h). The
 * same table saves the structure to a file and registers it as a type, so
 * a structure is described once. An inspector shows:
 *
 * | Kind | Editor |
 * | --- | --- |
 * | #TB_DATA_KIND_BOOL | a check button |
 * | #TB_DATA_KIND_INT, #TB_DATA_KIND_FLOAT | a spin box |
 * | #TB_DATA_KIND_STRING and the references | an entry |
 * | #TB_DATA_KIND_ENUM | a combo box |
 * | #TB_DATA_KIND_VEC2, `_VEC3`, `_VEC4` | a vector field |
 * | #TB_DATA_KIND_COLOR | a color button |
 *
 * A member of another kind, and one that is an array, is shown as a label
 * and not edited. A value is a #tb_data_value, a color in its `vector`. */

/** @brief Read a field of an object. @param[out] value Required; its kind
 * is the field's. @return false when it cannot be read: the row is
 * disabled. */
typedef bool tb_inspector_get(void *object, const tb_data_member *field, tb_data_value *value);

/** @brief Write a field of an object. @return false to refuse the value:
 * the row shows what the object has. */
typedef bool tb_inspector_set(void *object, const tb_data_member *field,
                              const tb_data_value *value);

/** @brief What an inspector shows: an object, through a table of its
 * fields and two functions. The table, its strings and the object outlive
 * their showing, and any history that holds their edits. */
typedef struct tb_inspector_source
{
    const tb_data_member *fields; /**< A row for each: the data model's table. */
    size_t count;                 /**< Rows of `fields`. */
    tb_inspector_get *get;        /**< Required. */
    tb_inspector_set *set;        /**< Required unless every field is read only. */
    void *object;                 /**< Given to both. */
} tb_inspector_source;

/** @brief An inspector's options. Zero is no history and labels 120 units
 * wide. */
typedef struct tb_inspector_desc
{
    /** Optional: the history the user's edits are pushed in, each a step
     * that sets the field back; the edits of one gesture, a drag or a word
     * typed, are one step. Borrowed. */
    struct tb_history *history;
    float label_width;        /**< Units the labels' column is wide at least; 0 is 120. */
    tb_gui_callback *command; /**< Called when the user changed a field. */
    void *user;               /**< Given to the command. */
} tb_inspector_desc;

/**
 * @brief Make an inspector: rows of a label and an editor, one for each
 * field of the object it is shown, under headings that fold. One inspector
 * shows objects of any shape, with no GUI written for each.
 *
 * It reads the object when it is shown and at each tb_inspector_refresh(),
 * so a tool that calls that every frame sees what the game changes. An
 * edit is written through the source; a value the source refuses is put
 * back. It sends #TB_GUI_EVENT_CHANGED when the user changed a field.
 *
 * @param parent The widget it is made in, as its last child.
 * @param desc Optional.
 * @return None when `parent` is stale.
 */
TB_API tb_widget tb_inspector(tb_widget parent, const tb_inspector_desc *desc);

/**
 * @brief Show an object: its rows replace those shown.
 * @param inspector An inspector.
 * @param source What to show; copied, but for what it points to. NULL shows
 * nothing.
 * @return false for a stale handle or another kind, or a source without a
 * `get`.
 */
TB_API bool tb_inspector_show(tb_widget inspector, const tb_inspector_source *source);

/**
 * @brief Show a widget's own properties, the common ones and its kind's:
 * what a GUI designer's panel is. Bools, numbers, pairs, colors, text and
 * enumerations are edited; other properties are left out.
 * @param inspector An inspector.
 * @param widget The widget to show, kept as a handle: once it is destroyed its rows are disabled
 * at the next tb_inspector_refresh(). Edits of it are not pushed in the history.
 * @return As tb_inspector_show(); false for a stale `widget`.
 */
TB_API bool tb_inspector_show_widget(tb_widget inspector, tb_widget widget);

/** @brief Read the object again, and show what changed in it. Fields the
 * user is typing in keep what was typed until it is taken. Also ends the
 * history's gesture once the mouse is let go and the focus has left the
 * field edited last.
 * @param inspector An inspector; a stale handle or another kind does nothing. */
TB_API void tb_inspector_refresh(tb_widget inspector);

/** @brief How many rows an inspector shows.
 * @param inspector An inspector.
 * @return The count, one for each field of what is shown; 0 with nothing shown, and for a stale
 * handle or another kind. */
TB_API size_t tb_inspector_row_count(tb_widget inspector);

/** @brief The editor of a row, to bind to or to style; none past the last.
 * @param inspector An inspector.
 * @param row From 0, in the order of the fields shown.
 * @return The editor, the inspector's: stale once the inspector is shown anything again, which
 * makes its rows anew, or it or an ancestor is destroyed. None past the last row, and for a stale
 * handle or another kind. */
TB_API tb_widget tb_inspector_editor(tb_widget inspector, size_t row);

/**
 * @brief A source that reads and writes a C structure by its table of
 * members: tb_data_member_get() and tb_data_member_set() behind an
 * inspector's two functions, with numbers kept within a member's
 * `minimum` and `maximum` (tb_data_member_keep()). The table that shows
 * the structure is the one that saves it (tb_data_struct_save_file()).
 * @param fields The structure's table; borrowed while it is shown.
 * @param count Its rows. @param object The structure; borrowed likewise.
 * @return The source, for tb_inspector_show().
 * @par Threading Thread-safe.
 */
TB_API tb_inspector_source tb_inspector_struct_source(const tb_data_member *fields, size_t count,
                                                      void *object);

/** @brief The kind of inspectors.
 * @return The kind, with static storage duration; never NULL.
 * @par Threading Thread-safe. */
TB_API const tb_widget_class *tb_inspector_class(void);

/* ---------------------------------------------------------------------------
 * What a game's heads-up display is made of: radial indicators and toasts.
 * ------------------------------------------------------------------------- */

/** @brief A radial indicator's options. Zero is an empty ring of 48 units
 * with a maximum of 1. */
typedef struct tb_radial_desc
{
    tb_var variable; /**< Optional: a number variable it shows. */
    float maximum;   /**< The value it is full at; 0 is 1. */
    float value;     /**< Its first value, without a variable. */
    float size;      /**< Units it is wide and high; 0 is 48. */
    float thickness; /**< Units its ring is thick; 0 is a tenth of its size. */
    /** It empties clockwise from the top as its value falls, as a cooldown's
     * time left does; otherwise it fills clockwise as its value rises. */
    bool drains;
} tb_radial_desc;

/**
 * @brief Make a radial indicator: a ring filled round as far as its value
 * is to its maximum, the primitive of a cooldown, a charge and a loading
 * circle. It takes no input, and lets the mouse through. Widgets gridded in
 * it are placed inside the ring: an ability's icon, a number.
 * Properties: `value`, `maximum`, `variable`, `size`, `thickness`, `drains`.
 * @param parent The widget it is made in, as its last child.
 * @param desc Optional.
 * @return None when `parent` is stale.
 */
TB_API tb_widget tb_radial(tb_widget parent, const tb_radial_desc *desc);

/** @brief The kind of radial indicators.
 * @return The kind, with static storage duration; never NULL.
 * @par Threading Thread-safe. */
TB_API const tb_widget_class *tb_radial_class(void);

/** @brief How toasts are shown. Zero is 3 seconds each, 5 at most, 320
 * units wide. */
typedef struct tb_toasts_desc
{
    double seconds; /**< How long a toast stays; 0 is 3. */
    int32_t most;   /**< Toasts shown at once; the oldest goes for a new one; 0 is 5. */
    float width;    /**< Units a toast's text wraps at; 0 is 320. */
} tb_toasts_desc;

/**
 * @brief Make a place for toasts: notices that come, stay a while and go by
 * themselves, one under another. The productivity layer's use of animation
 * for what a game tells its player in passing. It draws nothing itself,
 * takes no input, and lets the mouse through, as do its toasts, so it is
 * gridded over a game's view, stuck to a corner.
 * @param parent The widget it is made in, as its last child.
 * @param desc Optional.
 * @return None when `parent` is stale.
 */
TB_API tb_widget tb_toasts(tb_widget parent, const tb_toasts_desc *desc);

/**
 * @brief Show a toast: it fades and slides in, stays as long as its place
 * says, fades out, and is destroyed. With as many shown as the place holds
 * at most, the oldest goes first.
 * @param toasts A place for toasts.
 * @param text Required; copied.
 * @return The toast, a widget of the kind `toast` and the style class
 * "Toast" holding a label, in which the application may grid more; none
 * for a stale handle or another kind.
 */
TB_API tb_widget tb_toast(tb_widget toasts, const char *text);

/** @brief Send a toast away now: it fades out and is destroyed.
 * @param toast A toast, as tb_toast() gave it.
 * @return false for a stale handle, or a widget that is no toast. */
TB_API bool tb_toast_dismiss(tb_widget toast);

/** @brief How many toasts a place shows, those on their way out included.
 * @param toasts A place for toasts.
 * @return How many of its children are toasts (tb_toast()), a widget the application put in it
 * not counted; 0 for a stale handle or another kind. */
TB_API size_t tb_toasts_count(tb_widget toasts);

/** @brief The kind of places for toasts.
 * @return The kind, with static storage duration; never NULL.
 * @par Threading Thread-safe. */
TB_API const tb_widget_class *tb_toasts_class(void);

/* ---------------------------------------------------------------------------
 * Accessibility: a widget as a role, a name, a value and a state.
 *
 * The primitive layer of what assistive technology needs: the GUI says
 * what each widget shown is, in words, and a bridge to an operating
 * system's accessibility API, a test, or a tool that reads a window out
 * is written over it. The GUI itself calls no such API (decision 0032).
 * ------------------------------------------------------------------------- */

/** @brief A widget's role: the one it was given, or its kind's.
 * #TB_GUI_ROLE_NONE for a stale handle.
 * @param widget Any widget.
 * @return The role; #TB_GUI_ROLE_NONE for a stale handle, and for a widget given none whose kind
 * has none. */
TB_API tb_gui_role tb_widget_role(tb_widget widget);

/** @brief Give a widget a role of its own, as a frame that is a tool bar
 * has; #TB_GUI_ROLE_NONE gives it its kind's again.
 * @param widget Any widget.
 * @param role The role; a value that is no #tb_gui_role changes nothing.
 * @return false for a stale handle, or no role. */
TB_API bool tb_widget_set_role(tb_widget widget, tb_gui_role role);

/**
 * @brief Name a widget for those who cannot see it: a button that shows
 * only a picture, a field without a label. Without one, a widget's name is
 * its own text, or, for a field, a spin box and a combo box, the text of
 * the label made just before it in the same row of its grid.
 * @param widget Any widget.
 * @param name Required; copied. Empty takes the name away.
 * @return false for a stale handle.
 */
TB_API bool tb_widget_set_accessible_name(tb_widget widget, const char *name);

/** @brief The bytes of each text of a #tb_accessible, its terminator
 * included. Longer text is cut at a character's edge. */
#define TB_ACCESSIBLE_TEXT_SIZE 128

/** @brief What a widget is in, beside its role. */
typedef enum tb_accessible_state
{
    TB_ACCESSIBLE_DISABLED = 1u << 0,  /**< It takes no input. */
    TB_ACCESSIBLE_FOCUSED = 1u << 1,   /**< The keyboard's focus is on it. */
    TB_ACCESSIBLE_FOCUSABLE = 1u << 2, /**< Tab gives it the focus. */
    TB_ACCESSIBLE_CHECKED = 1u << 3,   /**< A check box, a radio button or a switch that is on. */
    TB_ACCESSIBLE_EXPANDED = 1u << 4,  /**< What it shows and hides is shown. */
    TB_ACCESSIBLE_COLLAPSED = 1u << 5, /**< What it shows and hides is hidden. */
    TB_ACCESSIBLE_READ_ONLY = 1u << 6  /**< Its text is read, not changed. */
} tb_accessible_state;

/** @brief A widget described: plain data, copied freely. */
typedef struct tb_accessible
{
    tb_widget widget;
    tb_gui_role role;
    uint32_t states;                    /**< #tb_accessible_state. */
    tb_canvas_rect rect;                /**< Where it is laid out, in units of the GUI. */
    size_t depth;                       /**< How deep it is in the walk: 0 for the first. */
    char name[TB_ACCESSIBLE_TEXT_SIZE]; /**< What it is called; empty for none. */
    /** What it holds: a field's text, a slider's number, a combo box's
     * choice. Empty for none, and for a field that shows marks in place of
     * its text. */
    char value[TB_ACCESSIBLE_TEXT_SIZE];
    char description[TB_ACCESSIBLE_TEXT_SIZE]; /**< Its tooltip's text; empty for none. */
} tb_accessible;

/**
 * @brief Describe a widget.
 * @param widget Any widget.
 * @param[out] accessible Required; of no role and no text for a stale
 * handle.
 * @return false for a stale handle.
 */
TB_API bool tb_widget_accessible(tb_widget widget, tb_accessible *accessible);

/** @brief Given each widget of a walk. @param accessible Valid during the
 * call. @param user As given. */
typedef void tb_accessible_visitor(const tb_accessible *accessible, void *user);

/**
 * @brief Describe every widget a GUI shows, each before the widgets in it,
 * in the order they are drawn: what a window is, read out. With a modal
 * widget shown, only it and what is in it are described, as only they take
 * input. Tooltips are their widgets' descriptions, and are not visited.
 * The focus is tb_gui_stats::focus.
 * @param gui Required.
 * @param visitor Required. It must not make or destroy widgets.
 * @param user Given to the visitor as it is; may be NULL.
 * @return How many were described.
 */
TB_API size_t tb_gui_accessible_walk(tb_gui *gui, tb_accessible_visitor *visitor, void *user);

/* ---------------------------------------------------------------------------
 * Styles.
 * ------------------------------------------------------------------------- */

/** @brief The type of a style's value. */
typedef enum tb_style_type
{
    TB_STYLE_NONE,   /**< No value: unset. */
    TB_STYLE_COLOR,  /**< A color, RGBA from 0 to 1, straight alpha. */
    TB_STYLE_NUMBER, /**< A number of units, or a count. */
    TB_STYLE_EDGES,  /**< Four numbers of units, one for each side. */
    TB_STYLE_FONT,   /**< A font spec (#tb_font_spec). */
    TB_STYLE_IMAGE   /**< A nine-slice panel (#tb_style_image). */
} tb_style_type;

/** @brief A nine-slice panel drawn as a background, tinted. */
typedef struct tb_style_image
{
    tb_canvas_nine_slice slice; /**< Its image borrowed; NULL for none. */
    tb_vec4 tint;               /**< Multiplies its colors; zero is (1, 1, 1, 1). */
} tb_style_image;

/** @brief A value of a style: one of #tb_style_type. */
typedef struct tb_style_value
{
    tb_style_type type;
    union {
        tb_vec4 color;
        float number;
        tb_gui_edges edges;
        tb_font_spec font;
        tb_style_image image;
    };
} tb_style_value;

/** @brief A value a kind draws by besides the standard ones of #tb_style:
 * a slider's trough, a list's selection. Looked up by its name, so that a
 * game's kinds name their own. */
typedef struct tb_style_element
{
    const char *name;   /**< "selection"; borrowed for the kind's life. */
    tb_style_type type; /**< What it holds; a value of another type is ignored. */
} tb_style_element;

/**
 * @brief What a kind draws, as data (tb_widget_class::style): its style
 * class, the states its look follows, and the values it reads besides the
 * standard ones. The editor and theme authors read it to know what a kind
 * can be given.
 */
struct tb_widget_style_desc
{
    /** Its style class, the last of a widget's chain before ".": "Button".
     * NULL uses the root class "." alone. */
    const char *name;
    /** The #tb_widget_state_flags its look follows. A state it does not
     * draw is left out when its style is resolved, so that, say, a label
     * hovered shares its style with a label at rest. */
    uint32_t states;
    const tb_style_element *elements; /**< The values it reads besides the standard ones. */
    size_t element_count;             /**< How many. */
};

/**
 * @brief A widget's style, resolved for a state: the standard values every
 * kind may draw by, and its kind's elements. Read only; valid until the
 * widget's styles change (a theme changed or set, its style class or
 * overrides changed) or the widget is destroyed, so a kind reads it in the
 * function it is given it in.
 *
 * A value no theme gives is zero: transparent, no width, no padding, and a
 * font spec of zero, which is the GUI's own font.
 */
typedef struct tb_style
{
    tb_vec4 background;   /**< The fill behind it; transparent draws none. */
    tb_style_image image; /**< A nine-slice background, drawn in place of the fill. */
    tb_vec4 border_color; /**< Its outline. */
    float border_width;   /**< Units its outline is wide, inside its edges; 0 for none. */
    float radius;         /**< Of its corners, its fill's and its outline's. */
    tb_gui_edges padding; /**< Between its edges, its border within, and its content. */
    tb_font_spec font;    /**< Its text's font; a weight of 0 is the GUI's font. */
    tb_vec4 text_color;   /**< Its text. */
    tb_vec4 focus_color;  /**< The ring drawn with the focus. */
    float focus_width;    /**< Units the ring is wide; 0 for none. */
    /** Seconds its colors take to follow a change of state, as a button's
     * ground eases to its hover color; 0 for at once. */
    float transition;
    const tb_widget_style_desc *desc; /**< Its kind's, or NULL. */
    /** Its kind's elements, in the order of its desc's; unset ones are of
     * type #TB_STYLE_NONE. */
    const tb_style_value *elements;
    size_t element_count; /**< As its desc's. */
} tb_style;

/** @brief How many state flags a style is chosen by: the six of
 * tb_widget_state(), and #TB_WIDGET_SELECTED. */
#define TB_STYLE_STATE_BITS 7u

/** @brief Make an empty theme.
 * @return The theme, for tb_theme_destroy(); never NULL.
 * @par Threading Thread-safe. */
TB_API tb_theme *tb_theme_create(void);

/**
 * @brief Make the tool theme of a palette: flat fields, buttons, and
 * lists in its colors, sizes, and spacing, which every kind is drawn by
 * unless a theme says otherwise. Of tb_ui_theme_dark(), it is the GUI's
 * look by default; of tb_ui_theme_light(), see tb_theme_create_light().
 * @param palette Required; its fonts are not used: the GUI's are.
 * @return The theme, for tb_theme_destroy(); never NULL.
 * @par Threading Thread-safe.
 */
TB_API tb_theme *tb_theme_create_tool(const tb_ui_theme *palette);

/** @brief Make the light tool theme: tb_theme_create_tool() of
 * tb_ui_theme_light(), its check marks white on the accent.
 * @return The theme, for tb_theme_destroy(); never NULL.
 * @par Threading Thread-safe. */
TB_API tb_theme *tb_theme_create_light(void);

/** @brief How the sample game theme looks. */
typedef enum tb_theme_game_look
{
    /** Panels and buttons of beveled bronze and slate, headings in the
     * heading role's family and text in the body role's. */
    TB_THEME_GAME_FANTASY,
    /** The same, in pixel art drawn by whole pixels, every text in the
     * pixel role's font. */
    TB_THEME_GAME_RETRO
} tb_theme_game_look;

/**
 * @brief Make the sample game theme: nine-slice panels, buttons, and
 * fields of images it draws in code and owns, and fonts of roles (never
 * bold): a menu's look, beside the tool themes' flat one.
 * @param renderer Required; its images are made on it, so the theme is
 * destroyed before it, outside a frame that draws them.
 * @param look Which look; a value that is no #tb_theme_game_look is the fantasy one.
 * @return The theme, for tb_theme_destroy(); never NULL.
 * @par Threading On the thread that renders, outside a frame.
 */
TB_API tb_theme *tb_theme_create_game(tb_renderer *renderer, tb_theme_game_look look);

/** @brief Destroy a theme, and the images it made. NULL is ignored. No GUI
 * uses it any longer.
 * @param theme The theme, or NULL to do nothing.
 * @par Threading Externally synchronized; a theme with
 * images, on the thread that renders. */
TB_API void tb_theme_destroy(tb_theme *theme);

/**
 * @brief Set a value of a style class for a set of states, replacing the
 * one set for the same states. GUIs that use the theme see the change at
 * their next update.
 * @param theme Required.
 * @param style_class Required; copied: "Button", "Primary.Button", ".".
 * @param name Required; copied: a standard value's name ("background",
 * "border_color", "border_width", "radius", "padding", "font",
 * "text_color", "focus_color", "focus_width", "background_image") or an
 * element's.
 * @param states #tb_widget_state_flags; 0 for the widget at rest.
 * @param value Required; copied. A standard value's name takes only its
 * type.
 * @return false, changing nothing, for a standard name given another
 * type, a value of #TB_STYLE_NONE, or states of no such flags.
 * @par Threading Externally synchronized with the GUIs that use it.
 */
TB_API bool tb_theme_set(tb_theme *theme, const char *style_class, const char *name,
                         uint32_t states, const tb_style_value *value);

/** @brief Set a color: tb_theme_set() of a #TB_STYLE_COLOR.
 * @param theme Required.
 * @param style_class Required; copied.
 * @param name Required; copied.
 * @param states #tb_widget_state_flags; 0 for the widget at rest.
 * @param color RGBA from 0 to 1, straight alpha.
 * @return As tb_theme_set(). */
TB_API bool tb_theme_set_color(tb_theme *theme, const char *style_class, const char *name,
                               uint32_t states, tb_vec4 color);

/** @brief Set a number: tb_theme_set() of a #TB_STYLE_NUMBER.
 * @param theme Required.
 * @param style_class Required; copied.
 * @param name Required; copied.
 * @param states #tb_widget_state_flags; 0 for the widget at rest.
 * @param number Units, or a count.
 * @return As tb_theme_set(). */
TB_API bool tb_theme_set_number(tb_theme *theme, const char *style_class, const char *name,
                                uint32_t states, float number);

/** @brief Set edges: tb_theme_set() of #TB_STYLE_EDGES.
 * @param theme Required.
 * @param style_class Required; copied.
 * @param name Required; copied.
 * @param states #tb_widget_state_flags; 0 for the widget at rest.
 * @param edges Units, one number for each side.
 * @return As tb_theme_set(). */
TB_API bool tb_theme_set_edges(tb_theme *theme, const char *style_class, const char *name,
                               uint32_t states, tb_gui_edges edges);

/** @brief Set a font: tb_theme_set() of a #TB_STYLE_FONT. A spec of a
 * weight and no size is the role's size (tb_font_default_role()).
 * @param theme Required.
 * @param style_class Required; copied.
 * @param name Required; copied.
 * @param states #tb_widget_state_flags; 0 for the widget at rest.
 * @param font The spec, by value.
 * @return As tb_theme_set(). */
TB_API bool tb_theme_set_font(tb_theme *theme, const char *style_class, const char *name,
                              uint32_t states, tb_font_spec font);

/** @brief Set a nine-slice image: tb_theme_set() of a #TB_STYLE_IMAGE.
 * @param theme Required.
 * @param style_class Required; copied.
 * @param name Required; copied.
 * @param states #tb_widget_state_flags; 0 for the widget at rest.
 * @param image Required; its image borrowed until the theme is destroyed
 * or the value replaced.
 * @return As tb_theme_set(). */
TB_API bool tb_theme_set_image(tb_theme *theme, const char *style_class, const char *name,
                               uint32_t states, const tb_style_image *image);

/**
 * @brief The value a style class holds for exactly a set of states, its
 * fallbacks aside.
 * @param theme Required.
 * @param style_class Required.
 * @param name Required.
 * @param states The very #tb_widget_state_flags the value was set for; 0 for the widget at rest.
 * @param[out] value Required; #TB_STYLE_NONE when there is none.
 * @return Whether there is one.
 * @par Threading Externally synchronized with its writers.
 */
TB_API bool tb_theme_get(const tb_theme *theme, const char *style_class, const char *name,
                         uint32_t states, tb_style_value *value);

/** @brief Remove every class and value; its images stay.
 * @param theme Required. */
TB_API void tb_theme_clear(tb_theme *theme);

/**
 * @brief Name an image by a path, for theme files, which name images by
 * their VFS paths ("/Game/UI/button.png"); a path named again is replaced.
 * @param theme Required.
 * @param path Required; copied.
 * @param image Required; borrowed until the theme is destroyed.
 */
TB_API void tb_theme_add_image(tb_theme *theme, const char *path, const tb_image *image);

/** @brief The image named by a path.
 * @param theme Required.
 * @param path Required; the path the image was named by, compared byte for byte.
 * @return The image as tb_theme_add_image() was given it, borrowed: its giver's, never the theme's
 * to release. NULL when none is named by the path. */
TB_API const tb_image *tb_theme_image(const tb_theme *theme, const char *path);

/** @brief A count that grows each time a theme changes: GUIs compare it
 * to see that their styles must be resolved again.
 * @param theme Required.
 * @return The count; 1 for a theme just made empty. */
TB_API uint64_t tb_theme_generation(const tb_theme *theme);

/**
 * @brief Set every engine kind's styles in a theme from a palette's colors,
 * sizes and spacing, flat: what tb_theme_create_tool() makes, into a theme
 * that exists. A look starts from it, and changes what differs.
 * @param theme Required.
 * @param palette Required.
 */
TB_API void tb_theme_fill_tool(tb_theme *theme, const tb_ui_theme *palette);

/* ---------------------------------------------------------------------------
 * Looks and appearances.
 * ------------------------------------------------------------------------- */

/** @brief Whether a GUI is drawn light or dark. */
typedef enum tb_gui_appearance
{
    TB_GUI_APPEARANCE_LIGHT, /**< Dark text on light grounds. */
    TB_GUI_APPEARANCE_DARK,  /**< Light text on dark grounds. */
    TB_GUI_APPEARANCE_COUNT  /**< How many there are. */
} tb_gui_appearance;

/**
 * @brief A look: a named family of themes, one for each appearance. The
 * engine's are "badger", its own, after Apple's interfaces; "solarized",
 * Ethan Schoonover's palette; and "classic", the flat tool themes. A game
 * or a module registers its own (tb_gui_register_look()).
 */
typedef struct tb_gui_look
{
    const char *name;  /**< Unique among those a GUI registers: "badger". */
    const char *title; /**< For a menu of looks: "Badger". */
    uint32_t version;  /**< Its own, for a file that names it. */
    /** Give a palette the look's colors, sizes and spacing for an
     * appearance. Its fonts are the GUI's, and are left as they are.
     * Required. */
    void (*palette)(tb_gui_appearance appearance, tb_ui_theme *palette);
    /** Set every kind's styles in an empty theme, from the palette made
     * above: tb_theme_fill_tool(), then what differs. Required. */
    void (*styles)(tb_theme *theme, const tb_ui_theme *palette, tb_gui_appearance appearance);
} tb_gui_look;

/** @brief The name of the look an application has unless it chooses. */
#define TB_GUI_DEFAULT_LOOK "badger"

/**
 * @brief Register a look, so that it is found by its name. The engine's
 * are registered when a GUI is made.
 * @param gui Required.
 * @param look Required; borrowed until the GUI is destroyed or the look is
 * taken out (tb_gui_unregister_look()).
 * @return false when another of its name is registered.
 */
TB_API bool tb_gui_register_look(tb_gui *gui, const tb_gui_look *look);

/** @brief A registered look, by name.
 * @param gui Required.
 * @param name Required.
 * @return The look as it was registered, borrowed: its registrant's, and the engine's have static
 * storage duration. NULL when none has the name. */
TB_API const tb_gui_look *tb_gui_find_look(const tb_gui *gui, const char *name);

/** @brief One of the engine's own looks, by name, with no GUI: what an
 * interface that is not a GUI, such as an immediate-mode one, takes its
 * colors from (the look's `palette`), to be drawn as the GUIs around it are.
 *
 * This is the primitive beneath a GUI's registry, whose looks it is given
 * at its making; tb_gui_find_look() finds those and a program's own.
 * @param name Required: "badger" (#TB_GUI_DEFAULT_LOOK), "solarized" or
 * "classic".
 * @return The look, of static storage duration; NULL for any other name,
 * since only a GUI's registry holds a program's looks.
 * @par Threading Thread-safe: the engine's looks never change. */
TB_API const tb_gui_look *tb_gui_engine_look(const char *name);

/** @brief How many looks are registered.
 * @param gui Required.
 * @return The count, the engine's included. */
TB_API size_t tb_gui_look_count(const tb_gui *gui);

/** @brief A registered look, by index, in the order registered.
 * @param gui Required.
 * @param index From 0.
 * @return The look, as tb_gui_find_look() gives it, borrowed; NULL past the end. */
TB_API const tb_gui_look *tb_gui_look_at(const tb_gui *gui, size_t index);

/**
 * @brief Take a look out of the registry, so that the GUI no longer holds
 * its address: what tb_gui_register_look() gave is taken back. A
 * primitive, which chooses no other look.
 *
 * The look the GUI is drawn by (tb_gui_look_of()) is refused: set another
 * first (tb_gui_set_look()), or a palette (tb_gui_set_theme()). A theme
 * the look filled before holds copies of its values and nothing of the
 * look's own, so it outlives it.
 * @param gui Required. @param name Required; the look's name.
 * @return #TB_GUI_REGISTRY_OK, after which the look is borrowed no more;
 * #TB_GUI_REGISTRY_NOT_FOUND when none is registered by the name; or
 * #TB_GUI_REGISTRY_IN_USE, with the registry unchanged.
 */
TB_API tb_gui_registry_result tb_gui_unregister_look(tb_gui *gui, const char *name);

/**
 * @brief Draw by a look, in an appearance, from now on: the GUI's palette
 * takes the look's colors, sizes and spacing and keeps its fonts, and the
 * GUI's default theme is the look's, in place of the tool theme of its
 * palette. A theme given the GUI (tb_gui_set_style_theme()) still comes
 * before it. tb_gui_set_theme() ends the look: the GUI is then drawn by
 * the tool theme of the palette given.
 * @param gui Required.
 * @param name A registered look's.
 * @param appearance Light or dark; a value that is neither changes nothing and returns false.
 * @return false, with nothing changed, when no look has the name.
 */
TB_API bool tb_gui_set_look(tb_gui *gui, const char *name, tb_gui_appearance appearance);

/** @brief The look the GUI is drawn by; NULL when it is drawn by a palette
 * alone (tb_gui_set_theme(), or no look set).
 * @param gui Required.
 * @return The look, as tb_gui_find_look() gives it, borrowed; NULL when the GUI is drawn by a
 * palette alone (tb_gui_set_theme(), or no look set). */
TB_API const tb_gui_look *tb_gui_look_of(const tb_gui *gui);

/** @brief The appearance the GUI is drawn in.
 * @param gui Required.
 * @return The appearance last set with a look; or, for a GUI drawn by a palette alone (one given
 * to tb_gui_create() or tb_gui_set_theme(), or the default, which is dark), the palette's:
 * #TB_GUI_APPEARANCE_DARK when its windows are darker than its text, #TB_GUI_APPEARANCE_LIGHT
 * otherwise. */
TB_API tb_gui_appearance tb_gui_appearance_of(const tb_gui *gui);

/**
 * @brief Change the appearance alone, keeping the look: the toggle of
 * light and dark.
 * @param gui Required.
 * @param appearance Light or dark; another value changes nothing and gives false.
 * @return false when the GUI has no look.
 */
TB_API bool tb_gui_set_appearance(tb_gui *gui, tb_gui_appearance appearance);

/**
 * @brief Draw a GUI by the look and the appearance the engine's settings
 * name (`interface.look`, `interface.appearance`), when it is not drawn by
 * them already: a player's choice, or an options menu's, followed while the
 * program runs. A look the GUI's registry does not have, as a settings file
 * written by another program may name, is the engine's own,
 * #TB_GUI_DEFAULT_LOOK.
 *
 * Cheap when nothing changed, so a program calls it once a frame; the
 * application runner and the host do. This is the productivity layer of
 * looks: tb_gui_set_look() and tb_gui_set_appearance() are its primitives,
 * which a program calls instead to choose a look of its own whatever the
 * settings say.
 *
 * @param gui Required.
 * @param engine Required; the engine's settings, read and not kept.
 * @return true when the GUI's look or appearance changed, false when it was
 * already drawn by them.
 * @par Threading Externally synchronized, as the GUI is.
 */
TB_API bool tb_gui_follow_look_settings(tb_gui *gui, const struct tb_engine_settings *engine);

/** @brief An appearance's name: "light" or "dark"; "unknown" for another
 * value.
 * @param appearance Which appearance.
 * @return A string with static storage duration; "unknown" for a value that is neither. Never
 * NULL.
 * @par Threading Thread-safe. */
TB_API const char *tb_gui_appearance_name(tb_gui_appearance appearance);

/** @brief Draw a GUI's widgets by a theme, before its default, the tool
 * theme of its palette (tb_gui_set_theme()).
 * @param gui Required.
 * @param theme Optional; borrowed until another is set or the GUI is
 * destroyed; NULL for the default alone. */
TB_API void tb_gui_set_style_theme(tb_gui *gui, tb_theme *theme);

/** @brief The theme set with tb_gui_set_style_theme(), or NULL.
 * @param gui Required.
 * @return The theme, the caller's, as it was given; NULL when none is set. */
TB_API tb_theme *tb_gui_style_theme(const tb_gui *gui);

/** @brief The GUI's default theme: the tool theme of its palette, made
 * again when the palette is set.
 * @param gui Required.
 * @return The theme, the GUI's; never NULL. Borrowed until the palette is set again
 * (tb_gui_set_theme(), tb_gui_set_look(), tb_gui_set_appearance()) or the GUI is destroyed. */
TB_API const tb_theme *tb_gui_default_style_theme(const tb_gui *gui);

/** @brief Draw a widget and the widgets in it by a theme, before their
 * ancestors' and the GUI's, as Godot's Control.theme.
 * @param widget Any widget.
 * @param theme Optional; borrowed while the widget is alive or until
 * another is set; NULL for its ancestors'.
 * @return false for a stale handle. */
TB_API bool tb_widget_set_style_theme(tb_widget widget, tb_theme *theme);

/** @brief The theme set on a widget itself, or NULL.
 * @param widget Any widget.
 * @return The theme, the caller's, as it was given; NULL when none is set on the widget itself,
 * and for a stale handle. */
TB_API tb_theme *tb_widget_style_theme(tb_widget widget);

/**
 * @brief Override one value of a widget's style, before every theme's, as
 * Godot's theme overrides: its text's color, a button's padding.
 * @param widget Any widget.
 * @param name Required; copied; as tb_theme_set().
 * @param states As tb_theme_set().
 * @param value Optional: NULL removes the override.
 * @return false for a stale handle, or a value tb_theme_set() refuses.
 */
TB_API bool tb_widget_override_style(tb_widget widget, const char *name, uint32_t states,
                                     const tb_style_value *value);

/** @brief Remove every override of a widget's style.
 * @param widget Any widget; a stale handle does nothing. */
TB_API void tb_widget_clear_style_overrides(tb_widget widget);

/**
 * @brief A widget's style in the state it is in (tb_widget_state()),
 * resolved once and kept until its styles change. While the widget is
 * drawn, it is tb_style_shown() of that state.
 * @param widget Any widget.
 * @return Valid as #tb_style says; NULL for a stale handle.
 */
TB_API const tb_style *tb_style_of(tb_widget widget);

/**
 * @brief The style a widget is drawn with in the states given: tb_style_in()
 * of them, with its colors on their way from those of the states it was
 * last drawn in, where the style has a #tb_style::transition. A button's
 * ground eases to its hover color and back; a change undone on its way
 * goes back from where it got to. Sizes never ease, so layout never moves.
 *
 * It eases only while the widget is drawn, from a kind's `draw`: asked for
 * anywhere else, it is tb_style_in().
 *
 * @param widget Any widget.
 * @param states As tb_style_in()'s.
 * @return Valid until the next update builds its commands; NULL for a
 * stale handle.
 */
TB_API const tb_style *tb_style_shown(tb_widget widget, uint32_t states);

/**
 * @brief A widget's style in a state given: a row's of a list, chosen
 * (#TB_WIDGET_SELECTED) and hovered, in place of the list's own.
 * @param widget Any widget.
 * @param states #tb_widget_state_flags; those its kind does not draw are
 * left out.
 * @return As tb_style_of().
 */
TB_API const tb_style *tb_style_in(tb_widget widget, uint32_t states);

/** @brief An element of a style by its index in its kind's desc, if it is
 * set and of a type: a color, a number, edges, a font, or an image.
 * Zero, or NULL for an image, when it is not.
 * @param style Required.
 * @param element Its index in the kind's #tb_widget_style_desc::elements; an index past the last
 * is not set.
 * @return The color, by value; zero when the element is not set or is of another type. */
TB_API tb_vec4 tb_style_color(const tb_style *style, size_t element);
/** @brief See tb_style_color().
 * @param style Required.
 * @param element As tb_style_color()'s.
 * @return The number; 0 when the element is not set or is of another type. */
TB_API float tb_style_number(const tb_style *style, size_t element);
/** @brief See tb_style_color().
 * @param style Required.
 * @param element As tb_style_color()'s.
 * @return The edges, by value; zero when the element is not set or is of another type. */
TB_API tb_gui_edges tb_style_edges(const tb_style *style, size_t element);
/** @brief See tb_style_color().
 * @param style Required.
 * @param element As tb_style_color()'s.
 * @return The font spec, by value; zero when the element is not set or is of another type. */
TB_API tb_font_spec tb_style_font(const tb_style *style, size_t element);
/** @brief See tb_style_color().
 * @param style Required.
 * @param element As tb_style_color()'s.
 * @return The image, the style's, valid as long as the style is; NULL when the element is not set
 * or is of another type. */
TB_API const tb_style_image *tb_style_image_of(const tb_style *style, size_t element);

/** @brief An element of a style by its name.
 * @param style Required.
 * @param name Required.
 * @return The value, the style's, valid as long as the style is, and of type #TB_STYLE_NONE when
 * no theme sets it; NULL when its kind declares none of that name. */
TB_API const tb_style_value *tb_style_find(const tb_style *style, const char *name);

/**
 * @brief Draw a style's box over a rectangle: its background (its image,
 * or else its fill), its border, and its focus ring, each where the style
 * has one; what most kinds draw first.
 * @param paint Required.
 * @param rect The rectangle it is drawn over.
 * @param style Required.
 */
TB_API void tb_gui_paint_box(tb_gui_paint *paint, tb_canvas_rect rect, const tb_style *style);

/** @brief Draw a nine-slice panel over a rectangle, cut at the GUI's
 * scale.
 * @param paint Required.
 * @param slice Required.
 * @param rect The rectangle it is drawn over, placed by the paint's view as every rectangle is.
 * @param tint Multiplies the image's colors; zero alpha draws nothing. */
TB_API void tb_gui_paint_nine_slice(tb_gui_paint *paint, const tb_canvas_nine_slice *slice,
                                    tb_canvas_rect rect, tb_vec4 tint);

/** @brief The size of a text block in a widget's style: a font spec of
 * weight 0 is its style's font, and a size of 0 its style's size.
 * @param widget Any widget.
 * @param block Required.
 * @return The size, in units of the GUI; zero for a stale handle, for empty text, or when no font
 * is found for it. */
TB_API tb_vec2 tb_widget_measure_text(tb_widget widget, const tb_gui_text_block *block);

/* ---------------------------------------------------------------------------
 * Finding widgets by path.
 * ------------------------------------------------------------------------- */

/**
 * @brief Find a widget by its path from another: the names of its children,
 * their children, and so on, joined by `/`, as Godot's `get_node` and Tk's
 * paths. Each name is that of the first child of that name, in the order of
 * the tree.
 * @code
 * const tb_widget apply = tb_widget_find(tb_gui_root(gui), "options/video/apply");
 * @endcode
 * @param from Where the path starts.
 * @param path Required; UTF-8, terminated. "" is `from` itself.
 * @return The widget; none when no widget has the path, a name in it is
 * empty, or `from` is stale.
 */
TB_API tb_widget tb_widget_find(tb_widget from, const char *path);

/**
 * @brief The path of a widget from its GUI's root, which tb_widget_find()
 * from the root finds it by: the names of its ancestors below the root,
 * and its own, joined by `/`. The root's path is "".
 * @param widget Any widget.
 * @param[out] buffer Receives the path and a terminator, when it fits;
 * optional when `capacity` is 0.
 * @param capacity Bytes of `buffer`.
 * @param[out] length Optional; the bytes the path needs, the terminator not
 * counted, whether or not it fits.
 * @return false when the handle is stale, a widget on the way has no name
 * or a name with `/` in it, or the path does not fit.
 */
TB_API bool tb_widget_path(tb_widget widget, char *buffer, size_t capacity, size_t *length);

/* ---------------------------------------------------------------------------
 * Names: commands and variables a layout file refers to.
 * ------------------------------------------------------------------------- */

/**
 * @brief Name a command, so that a layout file's properties of type
 * #TB_GUI_TYPE_COMMAND refer to it: `"command": "apply_settings"`. Saving
 * writes a command by the name it was registered under.
 *
 * Register a callback and argument once: when two names hold the same pair,
 * saving writes the first registered.
 * @param gui Required.
 * @param name Required; UTF-8; copied.
 * @param callback Required.
 * @param user Given to the callback.
 * @return false, changing nothing, when a command of that name is registered.
 */
TB_API bool tb_gui_register_command(tb_gui *gui, const char *name, tb_gui_callback *callback,
                                    void *user);

/** @brief Forget a command's name; widgets that hold it keep it.
 * @param gui Required.
 * @param name Required. @return false when none is registered by that name. */
TB_API bool tb_gui_unregister_command(tb_gui *gui, const char *name);

/** @brief A command registered by name.
 * @param gui Required.
 * @param name Required.
 * @param[out] command Required; unchanged when there is none.
 * @return false when none is registered by that name. */
TB_API bool tb_gui_find_command(tb_gui *gui, const char *name, tb_gui_command *command);

/**
 * @brief Give the GUI the settings a layout file's variables bind to by
 * name (`"setting": "graphics.fov"`, tb_var_bind_setting()).
 * @param gui Required.
 * @param settings Optional; NULL for none. Borrowed: it outlives the GUI, or
 * is replaced first.
 */
TB_API void tb_gui_set_settings(tb_gui *gui, tb_settings *settings);

/* ---------------------------------------------------------------------------
 * Layout files.
 * ------------------------------------------------------------------------- */

/** @brief What became of reading or writing a layout file. */
typedef enum tb_gui_file_result
{
    TB_GUI_FILE_OK,           /**< Success. */
    TB_GUI_FILE_NOT_FOUND,    /**< The VFS has no such file. */
    TB_GUI_FILE_INPUT_FAILED, /**< The VFS could not read it. */
    TB_GUI_FILE_MALFORMED,    /**< The text is not JSON. */
    /** It is JSON, but not a layout the GUI can build: another format or a
     * newer version, an unknown kind, property, or command, a value of the
     * wrong type, or one a property refuses. */
    TB_GUI_FILE_INVALID,
    TB_GUI_FILE_OUTPUT_FAILED /**< The stream refused what was written. */
} tb_gui_file_result;

/** @brief Bytes of the path, and of the message, of #tb_gui_file_error. */
#define TB_GUI_FILE_ERROR_CAPACITY 256

/** @brief Where a layout file is wrong, and why. */
typedef struct tb_gui_file_error
{
    tb_gui_file_result result; /**< As the function returned. */
    /** The JSON path of the value at fault, such as
     * `$.root.children[2].properties.colour`; "" when the fault is not in a
     * value, as for text that is not JSON. Cut short when it is too long. */
    char path[TB_GUI_FILE_ERROR_CAPACITY];
    size_t line;        /**< In the text, from 1; 0 when the fault is not in the text. */
    size_t column;      /**< Byte in the line, from 1; 0 as `line`. */
    const char *reason; /**< A short phrase: "unknown property"; static; "" for none. */
    /** All of it, for a log: "gui.json:12:5: $.root.properties.colour:
     * unknown property \"colour\"". */
    char message[TB_GUI_FILE_ERROR_CAPACITY];
} tb_gui_file_error;

/** @brief The format a layout file names: `"format": "badger-gui"`. */
#define TB_GUI_FILE_FORMAT "badger-gui"

/** @brief The version of the format this engine writes, and the newest it reads. */
#define TB_GUI_FILE_VERSION 1

/**
 * @brief Build a widget, and the widgets in it, from a layout file's text,
 * as the last child of `parent`.
 *
 * The file is JSON (see `docs/gui.md`): a format, a version, and a root
 * widget, each widget its kind's registered name, its name, its properties
 * by name, its place in its parent's grid, its rows and columns, and its
 * children. Loading is all or nothing: on any error nothing is left of what
 * was built, and the error says where.
 *
 * Properties are set in the order of the file, with tb_widget_set(); a
 * command is found by its name (tb_gui_register_command()), and a variable
 * by its own (tb_gui_find_var()). Variables the file declares are made
 * first, unless the GUI has one of the name and type, which is used as it
 * is; a file that fails destroys those it made. No callback is called
 * while the widgets are built.
 *
 * @param parent A widget alive.
 * @param text The file; NULL only at length zero. Not kept.
 * @param length Bytes of `text`.
 * @param name Optional: the file's name, for the error's message.
 * @param[out] widget Required: the widget built, or none on failure.
 * @param[out] error Optional: where and why it failed.
 * @return OK, MALFORMED, or INVALID; INVALID too for a stale parent.
 */
TB_API tb_gui_file_result tb_gui_load(tb_widget parent, const char *text, size_t length,
                                      const char *name, tb_widget *widget,
                                      tb_gui_file_error *error);

/**
 * @brief tb_gui_load() of a file read through a VFS.
 * @param parent As tb_gui_load()'s.
 * @param vfs Required. @param path The file's name in the VFS; required.
 * @param[out] widget Required. @param[out] error Optional.
 * @return As tb_gui_load(), or NOT_FOUND or INPUT_FAILED.
 */
TB_API tb_gui_file_result tb_gui_load_file(tb_widget parent, struct tb_vfs *vfs, const char *path,
                                           tb_widget *widget, tb_gui_file_error *error);

/**
 * @brief Write a widget, and the widgets in it, as a layout file that
 * tb_gui_load() builds again.
 *
 * The text is the same for the same widgets, byte for byte: indented JSON,
 * the keys of each widget in one order, its properties in the order of its
 * kind's table and then the common ones, numbers in the fewest digits that
 * read back as the same value. A property is left out when loading would
 * give it its value without it: when it is its kind's default, after the
 * properties written before it, a kind's variables and commands first.
 * Read-only properties are not written. The variables named are declared
 * in the file, with their values or settings. Saving a file that was
 * loaded gives the same text when the file was written so.
 *
 * Nothing is dropped silently. A widget that holds what a file cannot
 * hold yet (tb_widget_class::unsaved: menu items, tree items, tabs, panes,
 * an image, a draw callback), a property of a type with no form in a file,
 * a command set in code with no registered name, and a variable no name
 * finds, each fail the save, and the error says which and where.
 *
 * @param widget The widget the file's root is.
 * @param sink Required open stream that can write; borrowed. On failure it
 * holds part of a file, or a file with `null` where the failure was.
 * @param[out] error Optional: where and why it failed; its path is that of
 * the value in the file written (`$.root.children[1]`).
 * @return OK; INVALID for a stale handle, text that is not UTF-8, widgets
 * nested too deep, or what a file cannot hold; OUTPUT_FAILED when the
 * stream refused.
 */
TB_API tb_gui_file_result tb_gui_save(tb_widget widget, tb_stream *sink, tb_gui_file_error *error);

/* ---------------------------------------------------------------------------
 * Docks and workspaces.
 * ------------------------------------------------------------------------- */

/**
 * @brief A dock: panels its user arranges, as an editor's window is made of.
 *
 * A **panel** is a child widget of the dock's, added with an id and a
 * title. The dock holds its panels in **groups** of tabs, one panel of a
 * group shown; the groups are docked, in a tree of splits that share the
 * dock's room out across or down, or they float inside the dock, in front
 * of the docked ones.
 *
 * Its user rearranges it with the mouse. A tab, or the strip beside a
 * group's tabs, which stands for the whole group, is dragged: marks show
 * where it may land, and a preview where it would. Dropped on a group's
 * middle mark or among its tabs, it joins those tabs; on a mark beside the
 * middle, it splits that group on that side; on a mark at the dock's edge,
 * it takes that whole side; anywhere else, it floats where it is dropped.
 * Escape ends the drag and changes nothing. A floating group is moved by
 * its tabs' strip, resized by its edges and corners, raised by a press, and
 * kept inside the dock. A sash between two docked groups is dragged to
 * share their room out. A tab that may be closed has a mark that closes
 * it. Control+Tab, and Control+Page Up and Down, go around the tabs of the
 * group the focus is in. The conventions are Dear ImGui's docking and
 * Unity's editor.
 *
 * This is the primitive layer: the dock arranges what it is told, tells its
 * `command` when its user changed the arrangement, and writes and reads
 * that arrangement as text (tb_dock_save(), tb_dock_load()). The
 * productivity layer keeps it in a file between runs (tb_dock_keep()).
 *
 * Properties: `width`, `height`, `command`. Its style classes are "Dock"
 * and, for a group's tabs, "DockGroup".
 */

/** @brief Where a panel is put: among tabs, on a side, or floating. */
typedef enum tb_dock_side
{
    /** Among the tabs of the group of the panel named; with no panel named,
     * of the docked group with the most room, or the dock's first group. */
    TB_DOCK_TAB,
    TB_DOCK_LEFT,   /**< Left of the panel's group, or along the dock's left. */
    TB_DOCK_RIGHT,  /**< Right of it. */
    TB_DOCK_TOP,    /**< Above it. */
    TB_DOCK_BOTTOM, /**< Below it. */
    TB_DOCK_FLOAT   /**< Floating inside the dock, in front. */
} tb_dock_side;

/** @brief A dock's options. Zero is every default. */
typedef struct tb_dock_desc
{
    float width;  /**< Units it wants; 0 is the least its panels fit in. */
    float height; /**< As `width`. */
    /** Called when its user changed the arrangement: a panel dropped, a
     * sash or a floating group let go, a tab chosen or closed. */
    tb_gui_callback *command;
    void *user; /**< Given to it. */
} tb_dock_desc;

/** @brief Make a dock.
 * @param parent The widget it is made in, as its last child.
 * @param desc Optional.
 * @return The dock, its parent's: stale once it or an ancestor is destroyed (tb_widget_destroy()).
 * None when `parent` is stale. */
TB_API tb_widget tb_dock(tb_widget parent, const tb_dock_desc *desc);

/** @brief A panel as it is added. */
typedef struct tb_dock_panel_desc
{
    /** What a workspace names it by: required, not empty, one line, and no
     * other panel's of the dock; copied. */
    const char *id;
    const char *title; /**< Its tab's text; copied; NULL is its id. */
    bool closable;     /**< Its tab has a mark that closes it. */
    /** Its group draws no ground behind it while it is shown: a surface,
     * which shows the 3D scene the renderer draws under the GUI. */
    bool see_through;
    /** The panel it is put by, by id; NULL for the dock itself. */
    const char *beside;
    tb_dock_side side; /**< Where: see tb_dock_place(). */
    float share;       /**< Of the room it splits: see tb_dock_place(). */
    /** For #TB_DOCK_FLOAT: its rectangle, from the dock's top left, in
     * units; a size of zero is the dock's own choice. */
    tb_canvas_rect floating;
} tb_dock_panel_desc;

/**
 * @brief Make a child of a dock one of its panels, and place it.
 * @param dock A dock; another kind gives false, as a stale handle does.
 * @param panel A child of the dock's, of any kind; not yet a panel.
 * @param desc Required.
 * @return false for a stale handle, a widget that is not the dock's child
 * or is a panel already, an id that is empty or taken, or a place
 * tb_dock_place() refuses, which leaves it no panel.
 */
TB_API bool tb_dock_add(tb_widget dock, tb_widget panel, const tb_dock_panel_desc *desc);

/** @brief Stop a widget being a panel: it is hidden, and the dock's no
 * more; the widget is not destroyed. A panel destroyed is forgotten by
 * itself.
 * @param dock A dock; a stale handle or another kind gives false.
 * @param id The panel's id; NULL is no panel's.
 * @return false for no such panel. */
TB_API bool tb_dock_remove(tb_widget dock, const char *id);

/**
 * @brief Put a panel somewhere else: shown, if it was closed.
 * @param dock A dock; another kind gives false, as a stale handle does.
 * @param id The panel. @param beside The panel it is put by, which must be
 * shown; NULL for the dock itself.
 * @param side #TB_DOCK_TAB joins the tabs of `beside`'s group, at their
 * end, and is chosen. A side splits `beside`'s group, which must be docked,
 * or the whole dock, and gives the panel that side. #TB_DOCK_FLOAT floats
 * it at the dock's choice of place (tb_dock_float() says where).
 * @param share Of the room that is split, what the panel takes, from 0.05
 * to 0.95; 0 is half of a group, and a quarter of the dock. Unused for tabs
 * and floating.
 * @return false for a stale handle, no such panel, a panel put beside
 * itself or beside a panel that is closed or unknown, a floating group
 * split, or a share that is no number.
 */
TB_API bool tb_dock_place(tb_widget dock, const char *id, const char *beside, tb_dock_side side,
                          float share);

/** @brief Float a panel in a group of its own, in front.
 * @param dock A dock; a stale handle or another kind gives false.
 * @param id The panel's id; NULL is no panel's.
 * @param rect From
 * the dock's top left, in units; a size of zero is the dock's own choice.
 * It is kept inside the dock, and at least large enough to use.
 * @return false for no such panel, or a rectangle that is no number. */
TB_API bool tb_dock_float(tb_widget dock, const char *id, tb_canvas_rect rect);

/** @brief Close a panel: it is hidden, and remembered where it was.
 * @param dock A dock; a stale handle or another kind gives false.
 * @param id The panel's id; NULL is no panel's.
 * @return false for no such panel; true for one closed already. */
TB_API bool tb_dock_close(tb_widget dock, const char *id);

/** @brief Show a panel, and choose its tab: a closed one where it was, in
 * its group if the group is still there, or floating as it was, or else in
 * the docked group with the most room.
 * @param dock A dock; a stale handle or another kind gives false.
 * @param id The panel's id; NULL is no panel's.
 * @return false for no such panel. */
TB_API bool tb_dock_show(tb_widget dock, const char *id);

/** @brief Choose a panel's tab in its group.
 * @param dock A dock; a stale handle or another kind gives false.
 * @param id The panel's id; NULL is no panel's.
 * @return false for no such
 * panel, or one that is closed. */
TB_API bool tb_dock_select(tb_widget dock, const char *id);

/** @brief Change a panel's title.
 * @param dock A dock; a stale handle or another kind gives false.
 * @param id The panel's id; NULL is no panel's.
 * @param title Required; copied.
 * @return false for no such panel. */
TB_API bool tb_dock_set_title(tb_widget dock, const char *id, const char *title);

/** @brief How a panel is held. */
typedef enum tb_dock_panel_state
{
    TB_DOCK_PANEL_DOCKED,   /**< In a group of the tree of splits. */
    TB_DOCK_PANEL_FLOATING, /**< In a floating group. */
    TB_DOCK_PANEL_CLOSED    /**< Hidden until it is shown again. */
} tb_dock_panel_state;

/** @brief Where a panel is. */
typedef struct tb_dock_panel_info
{
    const char *id;    /**< Borrowed until the panel is removed. */
    const char *title; /**< Borrowed until it is set again. */
    tb_widget widget;
    tb_dock_panel_state state;
    bool closable;
    bool see_through; /**< Its group draws no ground behind it. */
    bool selected;    /**< Its tab is the one its group shows. */
    /** A number its group has, and no other group at the same time: panels
     * with one number are tabs of one group. SIZE_MAX for a closed panel. */
    size_t group;
    size_t tab; /**< Its place among its group's tabs, from 0. */
    /** Its group's place and size as last laid out, tabs included, in
     * units of the GUI; zero before a layout, and for a closed panel. */
    tb_canvas_rect rect;
    /** Its tab among its group's, as last laid out: what is pressed to
     * choose it and dragged to move it. Zero for a closed panel. */
    tb_canvas_rect tab_rect;
    /** The mark on its tab that closes it; zero for a panel that may not
     * be closed, or whose tab is too narrow to hold it. */
    tb_canvas_rect close_rect;
} tb_dock_panel_info;

/** @brief How many panels a dock has, the closed ones counted.
 * @param dock A dock.
 * @return The count; 0 for a stale handle or another kind. */
TB_API size_t tb_dock_panel_count(tb_widget dock);

/** @brief A panel by its place among the dock's, in the order they were
 * added.
 * @param dock A dock; a stale handle or another kind gives false.
 * @param index Its place, from 0.
 * @param[out] info Required. @return false past the last. */
TB_API bool tb_dock_panel_at(tb_widget dock, size_t index, tb_dock_panel_info *info);

/** @brief A panel by its id.
 * @param dock A dock; a stale handle or another kind gives false.
 * @param id The panel's id; NULL is no panel's.
 * @param[out] info Required.
 * @return false for no such panel. */
TB_API bool tb_dock_panel_find(tb_widget dock, const char *id, tb_dock_panel_info *info);

/** @brief A number that grows each time the arrangement changes, by the
 * user or by the program: compared with the last seen, it says whether to
 * save a workspace. 0 for a stale handle.
 * @param dock A dock.
 * @return The number; 0 for a stale handle or another kind. */
TB_API uint64_t tb_dock_revision(tb_widget dock);

/** @brief The dock kind, registered as "dock".
 * @return The kind, with static storage duration; never NULL.
 * @par Threading Thread-safe. */
TB_API const tb_widget_class *tb_dock_class(void);

/** @brief The type of what a dock drags: a panel, or a group of them
 * (#tb_gui_drag::type). Its bytes are the dock's own. */
#define TB_DOCK_DRAG_TYPE "badger.dock.panel"

/** @brief The format a workspace file names: `"format": "badger-workspace"`. */
#define TB_DOCK_FILE_FORMAT "badger-workspace"

/** @brief The version of the format this engine writes, and the newest it reads. */
#define TB_DOCK_FILE_VERSION 1

/**
 * @brief Write a dock's arrangement, a workspace, as text tb_dock_load()
 * arranges it by again.
 *
 * The file is JSON (see `docs/gui.md`): the format, a version, the tree of
 * splits with each split's direction and share, each group's panels by id
 * and the one chosen, the floating groups with their rectangles, and the
 * panels closed. It holds no widget: the panels are the program's, made in
 * code or by a layout file, and the workspace says where each goes. The
 * text is the same for the same arrangement, byte for byte.
 *
 * @param dock A dock; another kind is INVALID, as a stale handle is.
 * @param sink Required open stream that can write; borrowed.
 * @param[out] error Optional.
 * @return OK; INVALID for a stale handle; OUTPUT_FAILED when the stream
 * refused.
 */
TB_API tb_gui_file_result tb_dock_save(tb_widget dock, tb_stream *sink, tb_gui_file_error *error);

/**
 * @brief Arrange a dock's panels by a workspace's text.
 *
 * Loading is all or nothing: a text that is not JSON, of another format or
 * a newer version, or with a value out of place, changes nothing, and the
 * error says where and why. The panels the dock has are arranged by their
 * ids. An id the file names that the dock has no panel for is passed over,
 * and a group or a split left empty by it is left out. A panel the file
 * does not name is added to the tabs of the docked group with the most
 * room.
 *
 * @param dock A dock; another kind is INVALID, as a stale handle is.
 * @param text The file; NULL only at length zero. Not kept.
 * @param length Bytes of `text`.
 * @param name Optional: the file's name, for the error's message.
 * @param[out] error Optional.
 * @return OK, MALFORMED, or INVALID; INVALID too for a stale handle.
 */
TB_API tb_gui_file_result tb_dock_load(tb_widget dock, const char *text, size_t length,
                                       const char *name, tb_gui_file_error *error);

/** @brief tb_dock_load() of a file read through a VFS.
 * @param dock As tb_dock_load()'s.
 * @param vfs Required.
 * @param path The file's name in the VFS; required. @param[out] error
 * Optional. @return As tb_dock_load(), or NOT_FOUND or INPUT_FAILED. */
TB_API tb_gui_file_result tb_dock_load_file(tb_widget dock, struct tb_vfs *vfs, const char *path,
                                            tb_gui_file_error *error);

/**
 * @brief Remember the arrangement a dock has now as the one tb_dock_reset()
 * goes back to: an application's own, before its user's is read.
 * @param dock A dock; another kind gives false, as a stale handle does.
 * @return false, the default kept as it was, for a stale handle or another kind, or when the
 * arrangement cannot be written as a workspace file: a panel's id or title that is not UTF-8.
 */
TB_API bool tb_dock_set_default(tb_widget dock);

/** @brief Arrange a dock as tb_dock_set_default() remembered it, showing
 * the panels that were shown then.
 * @param dock A dock; another kind gives false, as a stale handle does.
 * @return false for a stale handle, or a
 * dock with nothing remembered. */
TB_API bool tb_dock_reset(tb_widget dock);

/**
 * @brief The file a program's workspace is kept in, in its user's
 * configuration directory: `<configuration>/<application>/workspaces/<name>.json`,
 * beside its settings file (tb_settings_player_file_path()).
 * @param application The program's name, one path component. Required.
 * @param name The workspace's name, one path component: an editor's, a
 * tool's. Required.
 * @param allocator Where the path comes from; NULL is the heap.
 * @param[out] path Required: the path, the caller's to free; NULL on failure.
 * @return OK, or INVALID for a name that is no one path component, or the
 * platform's error.
 * @par Threading Thread-safe.
 */
TB_API tb_fs_result tb_dock_workspace_path(const char *application, const char *name,
                                           const tb_allocator *allocator, char **path);

/**
 * @brief Keep a dock's workspace in a file between runs: the productivity
 * layer of tb_dock_save() and tb_dock_load(), built of them alone.
 *
 * The arrangement the dock has now becomes its default, unless one is
 * remembered (tb_dock_set_default()). The file is read at once, if there is
 * one, and written each time its user changes the arrangement, and a last
 * time when the dock is destroyed or stops keeping it, if the arrangement
 * changed since. Its directory is made when it is first written. A file
 * that cannot be read as a workspace leaves the default, is reported in
 * `error`, and is written over at the next change.
 *
 * @param dock A dock; another kind gives false, as a stale handle does.
 * @param path The file's native path (tb_dock_workspace_path()); copied.
 * NULL stops keeping it.
 * @param[out] error Optional: why the file was not read; OK with no file.
 * @return false for a stale handle.
 */
TB_API bool tb_dock_keep(tb_widget dock, const char *path, tb_gui_file_error *error);

/* ---------------------------------------------------------------------------
 * Hot reload.
 * ------------------------------------------------------------------------- */

/**
 * @brief Called when a watched file was loaded again, or failed to be.
 * @param widget The widget built from it, which replaced the last; on
 * failure, the widget kept.
 * @param error NULL when it loaded; otherwise where and why not, borrowed
 * for the call.
 * @param user As watched.
 */
typedef void tb_gui_reload_callback(tb_widget widget, const tb_gui_file_error *error, void *user);

/** @brief How a file is watched. Zero is every default. */
typedef struct tb_gui_watch_options
{
    /** Seconds between looks at the file; 0 is a half. */
    double interval;
    tb_gui_reload_callback *callback; /**< Optional: told of each reload. */
    void *user;                       /**< Given to the callback. */
} tb_gui_watch_options;

/**
 * @brief Load a widget again from its file whenever the file changes: for
 * development, where an author edits a layout while the game runs.
 *
 * tb_gui_update() reads the file through the VFS every interval, and when
 * its bytes have changed, builds it again under the same parent, in the
 * same place among its siblings, and destroys the old widget, whose handles
 * go stale: the callback is given the new one. A file that fails to load
 * leaves the old widget as it was, and the callback is told why; it is
 * loaded again when it next changes. A file missing for a moment, as an
 * editor saves it, is waited for.
 *
 * The watch ends when the widget is destroyed other than by a reload, or
 * with tb_gui_unwatch(). A shipped game, whose files are in packages, need
 * not watch them.
 *
 * @param widget A widget alive, loaded from the file.
 * @param vfs Required; borrowed until the watch ends or the GUI is destroyed.
 * @param path Required; the file's name in the VFS; copied.
 * @param options Optional; NULL is every default.
 * @return false for a stale handle or the root.
 */
TB_API bool tb_gui_watch(tb_widget widget, struct tb_vfs *vfs, const char *path,
                         const tb_gui_watch_options *options);

/** @brief Stop watching a widget's file.
 * @param widget The widget watched: the one given to tb_gui_watch(), or the one a reload built in
 * its place.
 * @return false when it was not watched. */
TB_API bool tb_gui_unwatch(tb_widget widget);

/* ---------------------------------------------------------------------------
 * Theme files.
 * ------------------------------------------------------------------------- */

/** @brief The format a theme file names: `"format": "badger-theme"`. */
#define TB_THEME_FILE_FORMAT "badger-theme"

/** @brief The version of theme files this engine reads, and the newest. */
#define TB_THEME_FILE_FORMAT_VERSION 1

/**
 * @brief Load a theme file's text into a theme, in place of its classes
 * and values; all or nothing: on any error the theme is as it was. The
 * text is strict JSON: a format, a version, an optional name, and styles,
 * each class an object of values by "name" or "name:state+state". See
 * docs/gui.md for the format.
 * @param theme Required.
 * @param text `length` bytes of UTF-8 JSON; required unless `length` is 0, when it may be NULL
 * (no text, which is MALFORMED).
 * @param length Bytes of `text`.
 * @param name Optional: the file's name, for the error's message.
 * @param[out] error Optional: where and why it failed, as a layout file's
 * errors say: a JSON path such as `$.styles.Button.background:hovered`,
 * a line and a column, and a reason.
 * @return OK; MALFORMED for text that is not JSON; INVALID for JSON that is
 * not a theme, of another format or a newer version, or naming an image no
 * theme has (tb_theme_add_image()).
 * @par Threading Externally synchronized with the GUIs that use it.
 */
TB_API tb_gui_file_result tb_theme_load(tb_theme *theme, const char *text, size_t length,
                                        const char *name, tb_gui_file_error *error);

/** @brief tb_theme_load() of a file read through a VFS.
 * @param theme Required.
 * @param vfs Required. @param path Required. @param[out] error Optional.
 * @return As tb_theme_load(), or NOT_FOUND or INPUT_FAILED. */
TB_API tb_gui_file_result tb_theme_load_file(tb_theme *theme, struct tb_vfs *vfs, const char *path,
                                             tb_gui_file_error *error);

/** @brief Called when a watched theme file was loaded again, or failed to
 * be. @param error NULL when it loaded; otherwise borrowed for the call. */
typedef void tb_theme_reload_callback(tb_theme *theme, const tb_gui_file_error *error, void *user);

/** @brief How a theme file is watched. Zero is every default. */
typedef struct tb_theme_watch_options
{
    double interval;                    /**< Seconds between looks; 0 is half a second. */
    tb_theme_reload_callback *callback; /**< Optional. */
    void *user;                         /**< Given to it. */
} tb_theme_watch_options;

/**
 * @brief Load a theme's file again each time it changes, for development
 * builds, with the layout files watched (tb_gui_watch()): each
 * tb_gui_update() looks at the file once its interval has passed, through
 * the VFS, and loads it when its bytes changed. A file that fails leaves
 * the theme as it was, and says why through the callback. A shipped game,
 * whose files are in packages, need not watch them.
 * @param gui Required.
 * @param theme Required; watched until tb_gui_unwatch_theme() or the GUI
 * is destroyed, so it outlives either.
 * @param vfs Required; borrowed as long.
 * @param path Required; copied.
 * @param options Optional.
 * @return false when the theme is watched already.
 */
TB_API bool tb_gui_watch_theme(tb_gui *gui, tb_theme *theme, struct tb_vfs *vfs, const char *path,
                               const tb_theme_watch_options *options);

/** @brief Stop watching a theme's file.
 * @param gui Required.
 * @param theme The theme given to tb_gui_watch_theme(); NULL is a theme never watched.
 * @return false when it was not watched, and for NULL. */
TB_API bool tb_gui_unwatch_theme(tb_gui *gui, tb_theme *theme);

/* ---------------------------------------------------------------------------
 * What a tool's panels need: timers, overlays over a surface, a menu item
 * renamed, and a table's rows copied.
 * ------------------------------------------------------------------------- */

/** @brief A timer of a GUI: a handle, stale once it ended. */
typedef struct tb_gui_timer
{
    tb_gui *gui;
    uint32_t index;
    uint32_t generation;
} tb_gui_timer;

/** @brief No timer. */
#define TB_GUI_TIMER_NONE (TB_LITERAL(tb_gui_timer){NULL, 0, 0})

/**
 * @brief What a timer calls, from tb_gui_update() before the widgets are
 * laid out. It may make and destroy widgets, and make and cancel timers,
 * its own included; it may not update the GUI.
 * @param seconds How long it waited: since it was made, or last called.
 * @param user The timer's argument.
 */
typedef void tb_gui_timer_function(tb_gui *gui, double seconds, void *user);

/**
 * @brief Call a function once, in the first update after a time has
 * passed, after Tk's `after`.
 *
 * Timers are the primitive layer of work done over time: a panel that
 * loads a thumbnail a frame, or reads a value again, keeps a timer and
 * needs no call from its application every frame. tb_widget_animate() is
 * the productivity layer for a property that moves.
 *
 * @param gui Required.
 * @param seconds The least time to wait; 0 or less is the next update.
 * @param function Required.
 * @param user Given to `function`.
 * @return Its handle, for tb_gui_timer_cancel().
 * @par Threading Stage-owned: the thread that updates the GUI.
 */
TB_API tb_gui_timer tb_gui_after(tb_gui *gui, double seconds, tb_gui_timer_function *function,
                                 void *user);

/**
 * @brief Call a function again and again, each time `seconds` have passed,
 * and once an update at most: one a long frame delayed is not called twice
 * to catch up. With 0 it is called every update.
 * @param gui Required.
 * @param seconds The time between two calls; 0 or less is every update.
 * @param function Required.
 * @param user Given to `function`.
 * @return Its handle; it runs until tb_gui_timer_cancel() or the GUI is
 * destroyed.
 */
TB_API tb_gui_timer tb_gui_every(tb_gui *gui, double seconds, tb_gui_timer_function *function,
                                 void *user);

/** @brief End a timer: its function is not called again.
 * @param timer A handle from tb_gui_after() or tb_gui_every(); #TB_GUI_TIMER_NONE has ended
 * already.
 * @return false
 * when it had ended already. */
TB_API bool tb_gui_timer_cancel(tb_gui_timer timer);

/** @brief Whether a timer has yet to be called, or repeats.
 * @param timer A handle from tb_gui_after() or tb_gui_every().
 * @return false once a timer of tb_gui_after() was called, once either kind was cancelled, and for
 * #TB_GUI_TIMER_NONE. */
TB_API bool tb_gui_timer_running(tb_gui_timer timer);

/** @brief How many timers a GUI has that have not ended.
 * @param gui Required.
 * @return The count. */
TB_API size_t tb_gui_timer_count(const tb_gui *gui);

/** @brief Paint over a surface's scene: called each update with the paint
 * functions, clipped to the surface, before its border and the widgets in
 * it are drawn. */
typedef void tb_surface_draw(tb_widget surface, tb_gui_paint *paint, void *user);

/**
 * @brief Paint over a surface's scene: a selection's outline, a handle to
 * drag, a ruler, text beside a thing of the scene. What it paints takes no
 * mouse: the surface does, wherever no widget is over it, and its bindings
 * decide what a press on a handle means.
 *
 * This is the primitive layer of overlays; tb_surface_overlay() is the
 * productivity layer, for widgets over the scene.
 *
 * @param surface A surface.
 * @param draw NULL paints nothing.
 * @param user Given to `draw`.
 * @return false for a stale handle or
 * another kind.
 */
TB_API bool tb_surface_set_draw(tb_widget surface, tb_surface_draw *draw, void *user);

/**
 * @brief Where a point of the scene is in the GUI, through a surface: the
 * inverse of tb_surface_point() and tb_camera_ray(), for what is painted
 * over the scene at a thing in it.
 * @param surface A surface.
 * @param camera The camera the scene is drawn by; required.
 * @param point A point of the world.
 * @param[out] position In units of the GUI, as tb_gui_event::position;
 * it may be outside the surface. Required.
 * @return false, with `position` zero, for a point behind the camera, a
 * surface of no size, a stale handle or another kind.
 */
TB_API bool tb_surface_place(tb_widget surface, const tb_camera *camera, tb_vec3 point,
                             tb_vec2 *position);

/**
 * @brief The frame that widgets are laid out in over a surface's scene: a
 * tool bar in a corner, a gizmo, a line of statistics. It fills the
 * surface, a little in from its edges, and is seen through by the eye and
 * by the mouse: a widget in it takes the mouse, and everywhere else the
 * surface does. Made the first time it is asked for.
 *
 * Its children are placed in its grid; a row and a column given a weight
 * and left empty keep them in the corners.
 *
 * @param surface A surface.
 * @return None for a stale handle or another kind.
 */
TB_API tb_widget tb_surface_overlay(tb_widget surface);

/** @brief Give a menu's item another label, with its mnemonic: "Undo
 * &Move".
 * @param menu A menu; another kind gives false, as a stale handle does.
 * @param index The item's index, from 0, as tb_menu_add() gave it.
 * @param label Copied. @return false for a stale handle, an item
 * not there, or a separator. */
TB_API bool tb_menu_set_item_label(tb_widget menu, size_t index, const char *label);

/** @brief A menu item's label, without the mark of its mnemonic; borrowed
 * until the item's label is set. Empty for a stale handle or an item not
 * there.
 * @param menu A menu.
 * @param index The item's index, from 0, as tb_menu_add() gave it.
 * @return The label, borrowed until the item's label is set or the menu is destroyed; empty for a
 * stale handle, another kind, or an item not there. */
TB_API tb_text tb_menu_item_label(tb_widget menu, size_t index);

/**
 * @brief Copy a table's chosen rows to the GUI's clipboard, as Control+C
 * in the table does: a line for each row, in the order shown, its cells
 * between tabs.
 * @param table A table; a stale handle or another kind copies none.
 * @return How many rows were copied; 0 leaves the clipboard as it was.
 */
TB_API size_t tb_table_view_copy_rows(tb_widget table);

#endif
