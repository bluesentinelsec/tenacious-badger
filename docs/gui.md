# The GUI

The `gui` module is a retained GUI, in the manner of Tkinter: widgets are
made once, with their options, placed in a grid, and run by the toolkit;
the game keeps its own loop and hands the GUI its events. Its code lives in
`src/gui/` and its interface in `badger/gui.h`. It is meant for tools and
games alike, and is the base of the drag-and-drop editor to come, which will
read and write its widgets as data.

The immediate-mode [interface](ui.md) stays, for debug overlays and the
inspector. The two share the layer beneath them: the theme and its fonts,
text measured at the display's pixels, and the list of draw commands the
canvas draws.

```c
/* once */
tb_gui *gui = tb_gui_create(&(tb_gui_options){.theme = &theme, .catalog = catalog});
tb_widget root = tb_gui_root(gui);
tb_grid_column_configure(root, 0, &(tb_grid_track){.weight = 1});
tb_grid_row_configure(root, 0, &(tb_grid_track){.weight = 1});

tb_widget form = tb_frame(root, &(tb_frame_desc){.padding = 12, .background = true});
tb_grid(form, &(tb_grid_options){.sticky = TB_STICKY_NSEW});

tb_widget label = tb_label(form, &(tb_label_desc){.text = "Field of view"});
tb_grid(label, &(tb_grid_options){.row = 0, .column = 0, .sticky = TB_STICKY_W});
tb_widget apply = tb_button(form, &(tb_button_desc){.text = "Apply", .command = on_apply, .user = game});
tb_grid(apply, &(tb_grid_options){.row = 1, .column = 1, .sticky = TB_STICKY_E});
tb_grid_column_configure(form, 1, &(tb_grid_track){.weight = 1});

/* for each window event */
tb_gui_feed_event(gui, &event);

/* each frame */
const tb_viewport viewport = tb_renderer_viewport(renderer);
tb_gui_set_viewport(gui, &viewport);
tb_gui_update(gui, delta_seconds);
tb_gui_draw(gui, renderer); /* between tb_renderer_begin_frame() and tb_renderer_end_frame() */
```

## Two layers

The GUI is in two layers, as every API of the engine is
([AGENTS.md](../AGENTS.md), principle 10; decision
[0032](decisions/0032-the-gui.md)).

**The primitive layer** assumes nothing of the program that uses it:
widgets and their handles, kinds and their properties, the grid, events and
bindings, variables, styles and themes, paint, layout files,
[drag and drop](#dragging-and-dropping) as `tb_widget_drag()`, and
[docks](#docks-and-workspaces) with their workspaces as text. A caller
builds any interface from them, in its own loop, and nothing here chooses a
look, a layout or a behavior for it.

**The productivity layer** is built from those and does what a finished
application is expected to do: [looks](#looks-and-appearances) with a light
and a dark appearance, the ready-made kinds of an application's window
(tool bars, status bars, labeled frames, switches, segmented controls),
drag sources (`tb_drag_source()`), a dock's workspace kept in a file
between runs (`tb_dock_keep()`), message dialogs, a table's model
(`tb_table_model`, over the data source a [table](#tables) is given), the
[inspector](#the-inspector), navigation by a player's `ui` actions, and
variables bound to settings. Each of its
opinions is an option, a style or a setting, and each can be done by hand
with the primitives instead.

## Widgets and handles

Widgets form a tree under the root, `tb_gui_root()`, a frame as large as the
GUI. Each widget is made as the last child of another (`tb_frame`,
`tb_label`, `tb_button`, or `tb_widget_create` for any kind), and lives until
it, or an ancestor, is destroyed with `tb_widget_destroy`; its children are
destroyed with it, children first. The root is never destroyed: destroying
it empties it.

A widget is a handle, `tb_widget`: its GUI, a slot, and the slot's
generation. Handles are values, copied and kept freely. A widget destroyed
leaves its handles stale, and its slot's next widget has another
generation, so a stale handle is never mistaken for a widget alive. Every
function given a stale handle does nothing and says so: a setter returns
false, a getter returns zero, empty text, or no widget, and
`tb_widget_alive` returns false. A handle is not used once its GUI is
destroyed.

`tb_widget_parent`, `tb_widget_first_child`, `tb_widget_next_sibling`, and
`tb_widget_child_count` walk the tree; children are in the order they were
made, which is the order they are drawn in and Tab visits them.

## Kinds

Each widget has a kind, `tb_widget_class`: a table of functions the GUI
calls for each widget of the kind, with the widget's data, and a table of
its properties. Frames, labels, and buttons are kinds of the engine's; a
game makes its own the same way, and nothing in the GUI tells them apart.

| Function | Called |
| --- | --- |
| `init` | when a widget is made, its data zeroed: its first values |
| `destroy` | when its memory is released: what its data holds besides its text |
| `measure` | at layout, when it or a widget in it changed: the size its content wants, in units |
| `insets` | at layout: the space between its edges and its children's grid |
| `arrange` | at layout, once it has a place, and when it is moved with what is around it: before its children are placed |
| `draw` | each update: drawn under its children, with `tb_gui_paint_*` |
| `event` | after its bindings: returns whether it used the event |
| `unsaved` | when it is saved: what it holds that no property says, which a [layout file](#layout-files) cannot hold yet |
| `loaded` | when a layout file has built it and its children: what it takes from them, as a notebook makes its children its tabs |

`flags` say whether Tab gives a widget the focus (`TB_WIDGET_CLASS_FOCUSABLE`),
and whether a click does (`TB_WIDGET_CLASS_FOCUS_ON_CLICK`, for fields to
type in). `TB_WIDGET_CLASS_TAKES_TAB` keeps Tab for the widget with the
focus, as a REPL's input completes a word with it; Shift with Tab still
moves the focus back. `mouse_filter` is its widgets' filter when they are made.
`style` says what it draws by: its style class, states, and elements (see
[styles](#styles)).
`tb_gui_register_class` registers a kind by its name, so that layout files
and the editor find it (`tb_gui_find_class`); the engine's are registered
when a GUI is made. A widget is made of any kind, registered or not.

`tb_gui_unregister_class` takes a kind out again, by its name, so that the
GUI holds its address no more: what a [native module](modules.md) does
before its code goes. It is refused, with `TB_GUI_REGISTRY_IN_USE` and
nothing changed, while a widget of the kind exists, since the GUI calls a
kind's functions for each widget of it; it destroys none, and whoever made
them destroys them first. `tb_gui_class_widget_count` says how many there
are. A widget destroyed by an event it was given is released, by its
kind's `destroy`, when the events end, and is counted until then.

A kind draws through a `tb_gui_paint`: rectangles filled and outlined,
lines, and text set in a rectangle by its anchor (`tb_gui_paint_text`), each
clipped to the widget and its ancestors. Text is in a font of the
catalog's by its spec, or in one the caller opened
(`tb_gui_text_block::face`), as a font browser previews any font. `tb_widget_state` says whether a
widget is hovered, pressed, focused, or disabled, and its style in that
state (`tb_style_of`) what to draw it with.

## Properties

Every property of a widget is plain data, enumerated, read, and set by
name, which is what layout files and the editor will use:

```c
for (size_t index = 0; index < tb_widget_property_count(widget); index++)
{
    const tb_gui_property *property = tb_widget_property_at(widget, index);
    tb_gui_value value = {0};
    tb_widget_get(widget, property->name, &value);
}
tb_widget_set(widget, "text", &(tb_gui_value){TB_GUI_TYPE_TEXT, {.text = TB_TEXT("Apply")}});
tb_widget_set(widget, "sticky", &(tb_gui_value){TB_GUI_TYPE_FLAGS, {.flags = TB_STICKY_EW}});
```

A value is one of the types of `tb_gui_type`: a bool, an integer, a number,
a pair, a color, text, one of an enumeration's names, flags named bit by
bit, a font spec, or a command (a callback and its argument). An
enumeration's and flags' names are in the property, as a layout file
writes them (`"nw"`, `"left"`, `"hand"`). Setting checks the value: its
type, an enumeration's range, the flags' bits, a finite number, and what a
property's own function refuses, such as a negative padding; a refused
value changes nothing. A property whose change changes a size
(`TB_GUI_PROPERTY_LAYOUT`) lays the widgets out again.

Every widget has the common properties, before its kind's:

| Property | Type | What |
| --- | --- | --- |
| `name` | text | its name, for finding it by path |
| `style` | text | its style class, for themes' styles |
| `visible` | bool | hidden, it and its children are neither drawn, found by the mouse, nor given space |
| `enabled` | bool | disabled, it and its children take no events and no focus, and are drawn dimmed |
| `cursor` | enum | the cursor over it; `inherit`, its parent's |
| `mouse_filter` | enum | `stop`, `pass`, or `ignore` (see [the mouse](#the-mouse)) |
| `gridded` | bool | whether it is in its parent's grid |
| `row`, `column`, `row_span`, `column_span` | int | its cell, and how many it spans |
| `sticky` | flags | `n`, `s`, `e`, `w`: the edges of its cell it is stuck to |
| `padx`, `pady` | pair | space outside it, on each side |
| `ipadx`, `ipady` | number | space added inside it, on both sides |
| `grid_anchor` | enum | where its own grid is placed when it has room to spare |
| `opacity` | number | how see-through it and its children are drawn, from 0 to 1 (see [animation](#animation)) |
| `shift` | pair | units it and its children are drawn from where the grid places them |
| `scale` | number | how large it and its children are drawn, about its middle |
| `role` | enum | what it is, when that is not its kind's (see [accessibility](#accessibility)) |
| `accessible_name` | text | what it is called by those who cannot see it |

A kind's property is a value at an offset in the widget's data, which the
GUI reads and writes itself, or a pair of functions. Text at an offset is a
`tb_gui_string`, which the GUI copies in when it is set and releases when it
is set again or the widget is destroyed. `tb_widget_set_text`,
`tb_widget_set_enabled`, `tb_widget_set_visible`, `tb_widget_set_style`,
and their getters are shorthand for the same.

## The grid

Grid is the only layout: there is no pack and no place. A widget is shown
once it is placed in its parent's grid with `tb_grid`, in the manner of Tk's
`grid`:

```c
tb_grid(widget, &(tb_grid_options){.row = 1, .column = 0, .column_span = 2,
                                   .sticky = TB_STICKY_EW, .padx = {4, 4}, .ipady = 2});
tb_grid_column_configure(container, 1, &(tb_grid_track){.weight = 1, .minsize = 120});
tb_grid_column_configure(container, 2, &(tb_grid_track){.uniform = "buttons"});
tb_grid_anchor(container, TB_GUI_ANCHOR_CENTER);
```

**Sizes.** Each row and column is as large as the widgets wholly in it
want: each widget's natural size, with its inner padding (`ipadx`, `ipady`)
twice and its outer padding (`padx`, `pady`) on each side. A row or column
with a widget in it adds its `pad`, half on each side of its cells; then it
is at least its `minsize`, empty or not. A configured row or column exists,
even empty, as do those before it.

**Spans.** A widget spanning several rows or columns that are together too
small for it widens them, after the widgets of one cell, narrower spans
first: the missing space goes to them by their weights, or evenly when
none has weight.

**Uniform groups.** Rows or columns of one `uniform` name are sized in
proportion to their weights, a weight of 0 counted as 1: as large as the
largest needs. Buttons in a row of one group are of one width.

**Extra space.** When the container is larger than its grid, the extra is
shared out by weight. When no row or column has weight, the grid is placed
in the extra by the container's anchor, `grid_anchor`, the top left unless
chosen: anchored HUD layouts are grids with weighted empty rows and
columns, or an anchor.

**Too little space.** When the container is smaller, the rows and columns
of weight give space back by their weights, down to their minimum sizes;
what is still too large is cut off at the right and the bottom, and the
widgets there are clipped.

**In the cell.** A widget is its natural size, in the middle of its cell,
unless it is stuck to edges with `sticky`: to one edge it is placed against
it; to two opposite edges it is stretched between them.

**Rounding.** Every edge is placed on a whole pixel at the GUI's scale. The
edges of a row of cells are summed unrounded and each is rounded alone, so
the error never grows across a row, and cells side by side share their
edges, with neither gap nor overlap, at any scale.

**When.** The widgets are laid out only when something changed: a widget
made, destroyed, placed, shown or hidden, a property that changes a size,
a row or column configured, the theme, or the view. Each widget whose size
a layout changed is sent `TB_GUI_EVENT_RESIZE`. `tb_widget_rect` and
`tb_widget_natural_size` say what the last layout made of a widget, and
`tb_grid_size` and `tb_grid_bbox` of a grid, as Tk's `grid size` and `grid
bbox` do.

A frame's grid is inside its padding and border; nested frames make nested
grids.

## Units and scaling

Everything is laid out in units, and drawn at the view's scale of pixels a
unit. The GUI fills a viewport, the one that the app's
[display policy](display.md) gives the frame: the renderer's, which
`tb_gui_set_viewport` gives the GUI each frame, so that the GUI, the 3D
scene and the canvas agree. The view (`tb_gui_view_of`) follows, and the
widgets are laid out again when it changes. A test, or a tool without a
renderer, gives a frame of logical pixels directly with `tb_gui_resize`.

The root is the viewport, and its units are the viewport's:

| The policy | A unit | The root |
| --- | --- | --- |
| No design size, a tool's | a logical pixel, the display's scale in pixels | as large as the frame |
| `keep` | as large as the design fits | the design size, centered, between bars |
| `keep_width`, `keep_height`, `expand` | as the design fits | the design size, and the extra the frame has along an axis |
| `integer` scale mode | a whole number of pixels, at least 1 | the design size, on whole pixels |
| `ignore` | the smaller of its two scales, so that text is not squashed | the whole frame, with more units along the axis stretched more |

The policy fits the design to the frame's pixels, so a frame of twice the
density shows the same layout in twice the pixels, and the display's scale
does not change it. `tb_gui_options::scale`, and `tb_gui_set_scale`, is
this GUI's own factor on top, an options menu's interface scale: larger
units, and fewer of them in the root.

In the policy's viewport render mode ([display](display.md#render-modes)),
the GUI is laid out, measured and drawn in the viewport's target, a pixel
a unit times its own scale, and upscaled with the 3D scene: its view
(`tb_gui_view::target`) is the target's. A GUI designed for a pixel-art
game at 320 by 180 is laid out at 320 by 180 pixels, and its text is
rasterized at them. The mouse is placed by the viewport on the frame, as
in the canvas mode.

The mouse is placed in units from the viewport's corner. Over the bars
beside it, it reaches no widget: a press there goes to nothing of the GUI,
and `tb_gui_wants_mouse` says no.

Text is measured and drawn at the frame's own pixels, at the view's scale,
never drawn small and scaled up, and its measures turned back into units,
so a label is as wide in units as the glyphs the display draws for it.

Edges are put on whole pixels, a half going up whatever its sign, so a
widget is as many pixels wide and high wherever it is: scrolled above its
frame's top, it is the size it was below it, at a scale of 1.5 as at 1.

## Events

The game hands the GUI its window events as they come, with
`tb_gui_feed_event`; `tb_gui_update` handles them in their order, and runs
the callbacks as it goes.

**The mouse.** The widget under the mouse is found in the order of the tree,
the last drawn first, within the clip of each ancestor: a widget cut off by
its parent is not found where it is not seen, and a hidden one nowhere. It
is sent `TB_GUI_EVENT_ENTER`, and `TB_GUI_EVENT_LEAVE` when the mouse moves
off it. A press sends `TB_GUI_EVENT_PRESS`, and the widget pressed holds
the mouse until its button comes up: no other widget is entered meanwhile,
the widget is hovered only while the mouse is over it, and the release goes
to it wherever the mouse is (`TB_GUI_EVENT_RELEASE`). A release over it is
a click (`TB_GUI_EVENT_CLICK`). A second press of the same button on the same
widget, within half a second and four units of the first, is also a double
click (`TB_GUI_EVENT_DOUBLE_CLICK`). The wheel goes to the widget under the
mouse (`TB_GUI_EVENT_WHEEL`).

A widget's `mouse_filter` says how it takes the mouse: `stop` takes its
events and keeps the mouse from the game (buttons, and frames with a
background); `pass` takes its events and leaves the mouse to the game
(frames that only lay others out, labels, the root); `ignore` is never
found, and what is under it is.

**The keyboard.** One widget at a time has the focus. Tab gives it to the
next widget that takes it, in the order of the tree, around from the last
to the first, and Shift+Tab to the one before; hidden and disabled widgets
are passed over. A press on a kind that takes the focus on a click gives it
the focus; a press anywhere else takes the focus away, so the game has its
keys again. Keys go to the widget with the focus (`TB_GUI_EVENT_KEY`), and
typed text (`TB_GUI_EVENT_TEXT`). `TB_GUI_EVENT_FOCUS_IN` and
`TB_GUI_EVENT_FOCUS_OUT` say when the focus comes and goes.
`tb_widget_focus`, `tb_gui_clear_focus`, and `tb_gui_focus_next` move it by
hand. The arrows, Enter, and Escape that no kind uses navigate (see
[navigation](#navigation)).

**Up the tree.** A key and the wheel are given to the widget, then to each
of its ancestors, until a kind uses it: a frame's binding to a key sees the
keys its buttons do not use, as a dialog's Escape.

**Disabled and hidden widgets.** A disabled widget is found by the mouse,
which it keeps from the widgets under it, but takes no event, and no focus.
A widget disabled or hidden loses the focus and lets go of the mouse.

**Modal widgets.** `tb_widget_show_modal` shows a widget in front of every
other, on a canvas layer above them, over a shade, and alone in taking
input: the mouse finds nothing outside it, Tab goes around its own widgets,
and keys with no focus go to it. Modal widgets stack; the last shown is in
front. One ends with `tb_widget_end_modal`, or when it is hidden or
destroyed. The shade covers the whole viewport, the root; the bars beside
it are the renderer's. A modal widget is in the tree like any other, placed
by its parent's grid: a dialog is a frame gridded over the root's cells.

**Callbacks.** `tb_bind(widget, kind, callback, user)` calls a function
when an event of a kind happens to a widget; several may be bound to one
event, and are called in the order bound, before the widget's kind handles
the event. `tb_unbind` removes them. A button's `command` is called when it
is invoked: clicked with the left button, or Space or Enter pressed while it
has the focus, or `tb_widget_invoke`; its `TB_GUI_EVENT_COMMAND` bindings
are called first.

Callbacks run during `tb_gui_update`, one at a time, never inside the GUI's
walk of the tree. A callback may make, change, and destroy widgets, the
one it was called for included: a widget destroyed gets no more events, the
bindings after the one that destroyed it are not called, and its memory is
released once the event's callbacks are done. A widget made in a callback
takes events from the next event on.

**Sharing input with a game.** After an update the GUI says what it takes:

| Function | True while |
| --- | --- |
| `tb_gui_wants_mouse` | the mouse is over a widget that stops it, a widget that stops it is held, or a modal widget is shown |
| `tb_gui_wants_keyboard` | a widget has the focus, or a popup that takes input is shown |
| `tb_gui_cursor` | the cursor to show: the widget's under the mouse, or its nearest ancestor's that chose one |

## Frames, labels, and buttons

| Kind | Properties | What |
| --- | --- | --- |
| `frame` | `padding`, `background`, `border` | a container of widgets in its grid; filled with its style's background it stops the mouse |
| `label` | `text`, `wrap_length`, `justify`, `anchor`, `font` | text that is read: wrapped at a length, its lines justified against one another, set in its cell by its anchor, in a font asked for by spec |
| `button` | `text`, `command`, `default` | text that is clicked to call its command; drawn by its style's states: lit under the mouse, darker held, ringed with the focus, and ringed thinly as a dialog's default |

A label's or button's font is its style's unless it asks for another by
`tb_font_spec`: the GUI opens it from its catalog (`tb_gui_options::catalog`)
once, keeps it until it is destroyed, and draws in the GUI's font a spec
the catalog does not have. A spec of weight 0 is the style's font, and a
size of 0 the style's size ([fonts of styles](#fonts-of-styles)). Text wider than its rectangle starts at the
rectangle's left edge, and is cut off at its right.

## Variables and the widgets that edit values

A variable, `tb_var`, holds a value the GUI owns, after Tk's `BooleanVar`,
`IntVar`, `DoubleVar`, and `StringVar`: a bool, an integer, a number, or
text. Widgets show a variable's value and set it when they are used, so
several widgets on one variable stay in step, as a slider and a spin box on
one field of view; callbacks watch it; and it may be bound to an engine
setting, so that an options menu needs no code between its widgets and its
settings.

```c
tb_var fov = tb_var_float(gui, 90.0);
tb_var_bind_setting(fov, engine.graphics.field_of_view);

tb_widget slider = tb_scale(form, &(tb_scale_desc){.variable = fov, .from = 60, .to = 120,
                                                   .resolution = 1, .show_value = true});
tb_widget spin = tb_spinbox(form, &(tb_spinbox_desc){.variable = fov, .from = 60, .to = 120});
tb_var_trace(fov, on_fov_changed, game);
```

A variable is a handle, as a widget is: its GUI, a slot, and a
generation. It lives until `tb_var_destroy` or its GUI is destroyed, and a
handle to it then goes stale: every function given one does nothing, and a
widget that showed it shows nothing, as if it had none.

**Values.** Each variable reads as every type and is set from every type,
as Tk's read as text: `tb_var_get_bool`, `tb_var_get_int`, `tb_var_get_float`, and
`tb_var_get_text` read it; `tb_var_set_bool`, `tb_var_set_int`,
`tb_var_set_float`, and `tb_var_set_text` set it, converted to its type.

| Variable | Takes text | Takes a number | Reads as text |
| --- | --- | --- | --- |
| bool | `true`, `false`, `1`, `0`, `on`, `off`, `yes`, `no`, in any case | true for any but 0 | `1` or `0` |
| integer | decimal digits, with a sign | the nearest whole number, within 32 bits | its digits |
| number | a decimal number | the number, finite | the shortest digits that read back as it |
| text | the text | the shortest digits | the text |

A value that does not convert is refused: the setter returns false and the
variable keeps its value. Setting a variable to its value changes nothing.

**Observers.** `tb_var_trace` calls a function when a variable changes,
Tk's `trace_add`. Observers run during `tb_gui_update`, after the events
that changed the variable, once for each variable changed since they last
ran, however many times it changed: a change made outside an update runs
them in the next. An observer may set variables, whose observers then run
in the same update, and may remove itself or destroy its variable.

**Names.** `tb_var_set_name` names a variable, and `tb_gui_find_var` finds
it by its name, as layout files will. A widget's `variable` property is of
the type `TB_GUI_TYPE_VARIABLE`, set and read by name like any other: a
variable alive, or none.

### Variables bound to settings

`tb_var_bind_setting` binds a variable to a setting of the engine's
(`badger/settings.h`). The variable takes the setting's value at once; the
setting takes the variable's each time the variable is set, there and
then; and the variable takes the setting's each time it changes elsewhere
(a console, a file, another thread), at the start and the end of each
`tb_gui_update`, when its observers run. Values are set at the setting's
runtime layer, as an options menu's are, and saved with the player's
choices.

| Variable | Settings it binds to |
| --- | --- |
| bool | boolean |
| integer | integer; choice, by its index |
| number | number; integer, rounded to the nearest |
| text | text; choice, by its name; boolean, integer, and number, as a file writes them |

The setting checks each value as it checks any: its range, its choices,
its length. A bool, integer, or number variable refuses what its setting
refuses: the setter returns false, and the variable and the setting keep
their values, so a slider past a setting's range stops at its end. A text
variable keeps the text it is given, which an entry is typing, and its
setting takes the text only when it accepts it: `-` typed on its way to
`-0.5` stays in the entry, and `tb_var_setting_accepts` says whether the
setting holds the variable's value. `tb_var_bind_setting(var, NULL)` ends
the binding.

### Changes held until applied

An options menu changes its settings when the player applies them, not as
each widget moves. `tb_var_bind_setting_deferred` binds a variable so: it
takes the setting's value at once, as any binding does, but a value it is
then given is held, and the setting takes it only when it is applied.

```c
tb_var fov = tb_var_float(gui, 90.0);
tb_var_bind_setting_deferred(fov, engine.graphics.field_of_view);
/* a slider moves it: the setting keeps its value */
tb_gui_apply_settings(gui);              /* Apply: every deferred variable */
tb_gui_revert_settings(gui);             /* Revert */
tb_gui_restore_default_settings(gui);    /* Defaults, held until applied */
if (tb_gui_settings_pending(gui)) { /* Back asks whether to keep them */ }
```

| Function | What |
| --- | --- |
| `tb_var_pending` | whether a variable holds a value its setting does not |
| `tb_var_apply` | the setting takes the value held, at its runtime layer; false, the value kept, when the setting refuses it |
| `tb_var_revert` | the variable takes its setting's value again |
| `tb_var_restore_default` | the variable takes its setting's default: the game's default file's value, or else the definition's, without the player's choices or the command line's |
| `tb_gui_apply_settings`, `_revert_settings`, `_restore_default_settings`, `_settings_pending` | the same, for every deferred variable of a GUI |

A value is checked as the setting would check it (its range, its choices,
its length) and refused as a bound variable refuses it, so a slider stops
at its setting's ends; text is kept as typed, and
`tb_var_setting_accepts` says whether the setting would take it. While a
deferred variable holds nothing of its own, it follows its setting's
changes made elsewhere, as any bound variable does; while it holds a value,
it keeps it. `tb_var_restore_default` given a variable bound at once gives
its setting the default there and then.

### What a change sends

`TB_GUI_EVENT_CHANGED` is sent to a widget when its value changes through
input: a check button toggled, text typed, a slider dragged, an item
chosen; and by `tb_widget_invoke`, which acts as input does. A program that
sets a widget's value, or its variable, sends none; observers see both. A
widget's `command` is called after its `CHANGED` bindings, with the same
event.

`TB_GUI_EVENT_VALIDATE` is sent before text changes, Tk's
`validatecommand`: the event's `text` is the text proposed, and
`tb_gui_refuse_edit` keeps the old. An entry's or a spin box's `validate`
command is called after its `VALIDATE` bindings.

`TB_GUI_EVENT_MOTION` is sent to the widget a button is held on as the
mouse moves, a slider's drag and a selection's, or else to the widget
under the mouse (see [popups](#popups)).

### The widgets

Each is a kind of its own, registered by its name, with its properties in
its table. Each takes the focus from Tab and is used from the keyboard;
those marked *click* take it from a click too.

| Kind | Properties | What |
| --- | --- | --- |
| `checkbutton` | `text`, `variable`, `on_value`, `off_value`, `selected`, `command` | a box ticked while its variable holds its on value; a click, Space, Enter, or invoking sets the other |
| `radiobutton` | `text`, `variable`, `value`, `selected`, `command` | one of a group on one variable, chosen while the variable holds its value; the arrows choose the one before or after among its siblings, and move the focus there, and past the group's ends move the focus on |
| `entry` (*click*) | `text`, `variable`, `placeholder`, `show`, `width`, `max_length`, `read_only`, `validate` | a line of text typed |
| `text` (*click*) | `text`, `variable`, `width`, `height`, `wrap`, `max_length`, `read_only` | several lines, wrapped at its width or not, scrolled to keep the caret in sight and by the wheel |
| `spinbox` (*click*) | `value`, `variable`, `from`, `to`, `increment`, `format`, `width`, `wrap`, `command`, `validate` | a number stepped by its arrows, Up and Down, Page Up and Page Down by ten, and the wheel; or typed, and taken on Enter or when the focus leaves |
| `scale` (*click*) | `value`, `variable`, `from`, `to`, `resolution`, `big_increment`, `orient`, `length`, `show_value`, `format`, `command` | a slider: a press moves it there, a drag moves it; the arrows along it step, Left or Up toward `from`, Right or Down toward `to`, by its resolution, and those across it move the focus on; Page Up and Page Down by its big increment; Home and End to the ends |
| `progressbar` | `value`, `variable`, `maximum`, `mode`, `orient`, `length` | a trough filled as far as its value is to its maximum; indeterminate, a block that moves to and fro by the time `tb_gui_update` is given; it takes no input |
| `combobox` (*click*) | `values`, `current`, `variable`, `width`, `height`, `command` | one of a list of values, chosen from a list that drops down over every widget |

**Values as text.** A check button's and a radio button's values are text,
as Tk's are, read in their variable's type: `"1"` and `"0"` fit bool and
integer variables alike, `"2.50"` holds a number variable of 2.5, and a
text variable holds them as they are. Without a variable, a check button
and a radio button keep their own state, `selected`.

**Numbers.** A spin box, a slider, and a progress bar keep their own
`value` without a variable, and with one, set it in its type: an integer
variable takes the nearest whole number. A spin box's and a slider's value
is kept within `from` and `to`; a slider's is rounded to multiples of its
`resolution` from `from` (0 for none). A `format` is a `printf` conversion
of a `double`, as Tk's: one conversion of `f`, `e`, or `g` with its flags,
width, and precision, and text around it (`"%.1f dB"`, `"%.0f%%"`); any
other is refused. With none, a spin box writes the digits of its
increment, and a slider those of its resolution.

**Editing text.** An entry, a text box, and a spin box's text edit alike,
with the editing the immediate interface's text field shares
(`src/ui/ui_editor.c`): typed text (`TB_GUI_EVENT_TEXT`) goes in at the
caret, in place of the selection; Left and Right move by characters, or by
words with Control; Home and End to the line's ends; Backspace and Delete
erase; Shift with each selects; Control with A, C, X, and V selects all,
copies, cuts, and pastes through the GUI's clipboard, which is the system's
once the GUI is given it ([The clipboard](#the-clipboard)). A click places the caret, a drag
selects, and a double click selects a word; Tab's focus selects a line's
whole text. A text box takes Enter as a line break; Up and Down move by
lines, Page Up and Page Down by its height, and Control with Home and End
to the text's ends. An entry leaves Enter, Escape, Up, and Down to its
ancestors, a dialog's default button and its cancel. `show` draws a mark
for each character, a password's, which copying and cutting then leave
alone; `max_length` counts characters; `read_only` text is selected and
copied, never changed. `tb_widget_selection` and `tb_widget_select` read
and place the caret and the selection by byte offsets.

**Edits are taken back.** Control with Z takes back the last edit, and
with Y, or Shift and Z, makes it again (`tb_widget_undo`,
`tb_widget_redo`, and their counts, for an Edit menu). A run of typing is
one edit, begun anew at each word; so are characters erased one after
another; a paste, a cut, a word erased, and a selection typed over are
each one. The text put back is an edit like any other: validated, set in
the widget's variable, and sent as a change. A field keeps its newest 128
edits, or a megabyte of them. Text the program sets, or a variable
brings, starts them over, and a field that is read only takes none back.

**A list over every widget.** A combo box's list drops below it, or above
when it fits only there, as a [popup](#popups): a child of the combo box,
as wide as it, drawn above every widget and modal one. A press outside it
closes it, and is used by it, as do the combo box losing the focus, being
hidden, disabled, or destroyed. A click, Space, Enter, or Alt+Down opens
the list; there the mouse, Up and Down, Page Up and Page Down, Home and End
pick a value, and a click, Enter, or Space chooses it, and Escape or
Alt+Up closes it. Closed, Up and Down choose the value before or after
while it is engaged, focused by a click or Tab; reached by navigation,
they move the focus on (see [engagement](#engagement)). The wheel chooses
with the focus. A combo box's `values` are text, one
a line. A text variable holds the value chosen, an integer one its index.

**Sizes.** Every one measures from the theme's font at the view's scale:
entries, text boxes, spin boxes, and combo boxes in characters of "0" and
lines, check buttons by their text beside an indicator a line high,
sliders and progress bars by their `length` and a line's thickness, a
slider's value beside it as wide as its widest. So each is one size in
units at any scale, and its text is drawn at the display's own pixels.

### The clipboard

A GUI has a clipboard of its own, which holds what Cut and Copy took for
Paste to put back. It is all that a GUI with no window has, as every
test's, and enough within one program. A desktop application gives the GUI
the system's, in one call, and Cut, Copy and Paste in every entry, text box
and spin box, and whatever else copies, as a table's rows do, then reach
every other program:

```c
tb_gui_use_system_clipboard(gui, system);
```

The GUI is handed its clipboard and never reaches for one: it opens no
window system, and is made and tested without any.

| Layer | Function | What it does |
| --- | --- | --- |
| Productivity | `tb_gui_use_system_clipboard(gui, system)` | Cut, Copy and Paste through the clipboard of a window system ([Windows and displays](windows.md#the-clipboard)); `NULL` takes it back |
| Primitive | `tb_gui_set_clipboard_functions(gui, &functions)` | Gives the GUI any clipboard an application has, as two functions (`tb_ui_clipboard_functions`): `read` gives the text Paste inserts, `write` takes the text Copy took |
| Both | `tb_gui_clipboard(gui)`, `tb_gui_set_clipboard(gui, text)` | What Paste would insert, and a copy the program makes: what an Edit menu's commands call |
| Both | `tb_gui_clipboard_fell_back(gui)` | Whether the last copy or paste had to use the GUI's own, for a status bar to say so |

What the productivity layer decides, each of which an application's own
functions decide otherwise:

- The clipboard is `TB_CLIPBOARD_SYSTEM` and the format `TB_CLIPBOARD_TEXT`.
- Pasted text has its line endings made `\n`: a Windows program's are
  `\r\n`, which a text box would show. Copied text goes out as it is.
- A clipboard that holds no text, an image another program copied, pastes
  nothing, and not what the GUI copied before it.
- A clipboard that cannot be used leaves the GUI on its own: a Wayland
  compositor without one, a program that holds Windows' open, an owner
  that does not answer. A copy the system's did not take is still what
  Paste inserts, until a copy gets through.

The window system must stay open while the GUI uses it: destroy the GUI
first, or take the clipboard back with `NULL`. The host gives its shell's
GUI the clipboard of its window system; the demos' GUIs and the application
runner's are not handed one yet
([#680](https://github.com/bluesentinelsec/tenacious-badger/issues/680)).

## Containers and overlays

### Scrolling

A kind shows its children through a viewport by giving its class a
`viewport` function. Called at layout with its rectangle less its insets, it
returns what of its children is seen (the clip, in units of the GUI) and
the size of the space their grid is laid out in (the content). The grid is
laid out in the content, its top left at the clip's moved up and left by
the widget's scroll offset; the children are drawn, and found by the
mouse, only within the clip. A kind with a viewport is as large as it
measures, with its insets: its children's grid does not widen it, and
`tb_grid_request` tells its `measure` how large that grid wants to be.

| Function | What |
| --- | --- |
| `tb_widget_scroll_to` | scroll a widget's children to an offset, kept at the next layout from 0 to as far as the content goes past the clip |
| `tb_widget_scroll_offset` | the offset, as the last layout kept it |
| `tb_widget_see` | scroll each ancestor that scrolls as little as shows a widget, nearest first, Tk's `see`; the focus given to a widget does the same |
| `tb_grid_request` | the size a widget's grid wants, its insets not counted |

### Popups

A popup is a widget shown in front of every other widget, modal ones
included, at its natural size: menus, combobox lists, and tooltips.
`tb_widget_popup(widget, &options)` shows it by a rectangle, its anchor:
below it (`TB_GUI_POPUP_BELOW`, flipped above when there is no room),
right of it (`TB_GUI_POPUP_RIGHT`, flipped to the left), or at its top left
(`TB_GUI_POPUP_AT`, for the mouse's point). It is kept inside the GUI,
at least `min_size`, and clipped by nothing but the GUI. The widget stays
in the tree, but out of its parent's grid while it is a popup.

Popups stack, the last shown in front, each on a canvas layer above the
modal widgets'. While one that is not passive is shown:

- a press outside every popup closes them all, and is used by it: the
  widget under it is not pressed;
- a press inside one closes those in front of it, and goes on;
- keys go to the popup in front, unless the focus is inside it, then to its
  ancestors; Escape that nothing uses closes it, and Tab that nothing uses
  closes every popup and moves the focus.

A popup closed is sent `TB_GUI_EVENT_POPUP_CLOSE`; one hidden or
destroyed is closed without it, and one whose parent is hidden, disabled,
or destroyed is closed with it. A press in a popup leaves the keyboard's
focus where it is, unless it is on a field to type in. `tb_widget_close_popup` closes one and
those in front of it, `tb_gui_close_popups` every popup that is not
passive. A passive popup (`passive`, a tooltip) takes no input, and is
closed only by its owner. A popup's widgets take input with a modal widget
shown.

Kinds that follow the mouse inside them, such as lists, menus, and the
thumbs of scroll bars, are sent `TB_GUI_EVENT_MOTION` as it moves: the
widget that holds the mouse, or else the one under it.

### Scroll frames and scroll bars

| Kind | Properties | What |
| --- | --- | --- |
| `scrollframe` | `width`, `height`, `xscroll`, `yscroll`, `border`, `offset` | a frame whose grid is laid out at its natural size, or the frame's when that is larger, and seen through it; a width or height of 0 is the grid's, so a scroll frame stuck into a cell of weight scrolls what does not fit |
| `scrollbar` | `orient`, `first`, `last`, `command` | a bar alone, Tk's `scrollbar`: it shows the part of something seen, as fractions, and calls its command when it is dragged, paged, or turned by the wheel |

A scroll frame shows a bar along an axis it scrolls along only where its
grid is larger than its view, and each bar takes room from the other's
axis. The wheel scrolls it down, and across with Shift or a wheel that
turns sideways, three lines a notch; at its end the wheel goes on to the
ancestors, so a scroll frame inside another scrolls the outer one once it
can go no further. A bar's thumb is dragged, and a press on its track
pages a view toward it.

A scroll bar alone is tied to what it scrolls by its command, which reads
`tb_scrollbar_get` and scrolls; `tb_scrollbar_set` moves it without calling
the command, as Tk's `set` does.

### Lists

A `listbox` is Tk's: lines of text, chosen by the mouse and the keyboard.
Its items are data, not widgets: `tb_listbox_insert`, `tb_listbox_delete`,
`tb_listbox_get`, and `tb_listbox_size`, or the `items` property, the
items a line each. Only the rows that can be seen are drawn, those within
its own view and its ancestors' clips, so a list of many thousands costs
what its window does.

| `selectmode` | A click | The arrows |
| --- | --- | --- |
| `browse` | chooses one; dragging follows the mouse | choose the next |
| `single` | chooses one | choose the next |
| `multiple` | turns one on or off | move the active item; Space turns it |
| `extended` | chooses one; Shift a range from the anchor; Control turns one | choose the next; Shift extends; Control moves the active item |

Page Up and Down, Home, and End move as the arrows do; Control+A chooses
every item in the modes of many. Its `command` is called when the user
changes the selection, Tk's `<<ListboxSelect>>`; `tb_listbox_select` and
`tb_listbox_clear_selection` change it without. `height` is the rows it
shows, scrolling the rest with the wheel and its own bar; 0 shows every
row, for a list inside a scroll frame. `tb_listbox_see` scrolls the list,
and the frames around it, to an item, and `tb_listbox_nearest` finds the
item at a height.

`tb_listbox_set_item_color` draws an item's text in a color of its own, as
a log's lines are colored by their severity; NULL gives it the style's
again.

### Menus

A `menu` is a column of items shown as a popup; a `menubar` is a row of
titles, each opening its menu below it. Items are data, added with
`tb_menu_add`: a command, a check item, a radio item of a group, a cascade
to another menu, or a separator; each with a label, text for its
accelerator at its right (the game binds the keys themselves), its
command, and whether it is disabled. A label's `&` marks its mnemonic, the
letter underlined that chooses it from the keyboard (`"&Open"`); `&&` is
an ampersand.

```c
tb_widget bar = tb_menubar(root);
tb_widget file = tb_menu(bar);
tb_widget recent = tb_menu(file);
tb_menu_add(file, &(tb_menu_item_desc){.label = "&Open", .accelerator = "Ctrl+O",
                                       .command = on_open, .user = editor});
tb_menu_add(file, &(tb_menu_item_desc){.kind = TB_MENU_ITEM_SEPARATOR});
tb_menu_add(file, &(tb_menu_item_desc){.kind = TB_MENU_ITEM_CASCADE, .label = "Open &recent",
                                       .submenu = recent});
tb_menu_add(file, &(tb_menu_item_desc){.kind = TB_MENU_ITEM_CHECK, .label = "Show &grid"});
tb_menubar_add(bar, "&File", file);
```

A menu is the child of what it opens from: its menu bar, the menu whose
cascade it is, or the widget it is a context menu of, so that the keys it
does not use go there. The mouse lights the item under it and a click
chooses it; over a cascade, its menu opens beside it. The arrows move
between the items that can be chosen, around the ends; Right opens a
cascade and Left closes it; Enter or Space chooses; a mnemonic's letter
chooses its item; Escape closes the menu in front. With a menu of a menu
bar open, the mouse over another title opens its menu, and Left and Right
from a menu go from title to title. Choosing an item closes every menu,
turns a check item, sets a radio item and clears the others of its group,
and then calls its command. A context menu is shown at a point with
`tb_menu_popup`, from a binding to a press of the right button.

**A menu bar answers the keyboard for its window**, the productivity
layer's part, which its `accelerators` property turns off:

- **Accelerators fire.** A key that nothing with the focus used chooses
  the item whose accelerator it is, in the bar's menus and the menus they
  cascade to: "Ctrl+S" saves from anywhere in the window. Control and
  Command are one, so the same text is Command+S on a Mac.
  `tb_gui_parse_accelerator()` reads the text ("Ctrl+Shift+Z",
  "Alt+Enter", "F5", "Del"), and `tb_gui_invoke_accelerator()` is the
  primitive, for an application that routes keys itself.
- **A field being typed in keeps the keys of typing.** With the focus in
  an entry or a text box, a key without Control, Alt or Command is text or
  an edit, and no menu's: "Del" erases a character and deletes nothing
  else. A chord the field does not use, and a function key, reach the
  menu all the same.
- **Alt opens the bar.** Pressed and let go, it opens the first title's
  menu, walked by the arrows from there; with a title's mnemonic, it opens
  that title's. Alt held for a chord, or for a click, opens nothing.
- With a modal widget shown, the keys are its own: a menu bar behind it is
  not asked.

### Tooltips

`tb_tooltip(widget, &(tb_tooltip_desc){.text = "Save the level"})` gives a
widget a tooltip: a child of it, never in its grid. Once the mouse has
rested on the widget, or on a widget in it without a tooltip of its own,
for the theme's `tooltip_delay` or the tooltip's own `delay`, it is shown
below the mouse as a passive popup. It hides when the mouse moves to
another widget, a button is pressed, or a key goes down, and shows again
only once the mouse has moved to another widget and back.

No tooltip needs a mouse: the widget the keyboard or a gamepad moved the
focus to shows its own once the focus has rested on it as long, below the
widget. A key hides it, and the focus moving on starts the next widget's.

**A tooltip is also a card.** Widgets gridded in the tooltip itself are
shown in it, under its text when it has one, so an item's tooltip is a
title, lines of numbers and a line about it. One tooltip serves many
widgets, a grid of slots: its `command` is called just before it is shown,
and again when the mouse or the focus moves to another widget it is the
tooltip of, with that widget as the event's `target`, and fills the card
for it. The tooltip then moves there at once, without waiting again. A
command that leaves it with nothing to show, no text and no widget
visible, keeps it hidden for that widget: an empty slot has no card.
Neither a tooltip nor anything in it ever takes the mouse or the keys.

### Trees

A `treeview` is Tk's `ttk.Treeview`: items in a hierarchy, each with its
text in the tree's column and a value in each column of values, under
headings. Items are data with ids (`tb_tree_item`), never reused while the
tree lives; `TB_TREE_ROOT` is the root.

```c
tb_widget tree = tb_treeview(pane, &(tb_treeview_desc){.heading = "Name", .command = on_pick});
tb_treeview_add_column(tree, &(tb_treeview_column_desc){.heading = "Type", .width = 100});
tb_tree_item lights = tb_treeview_insert(tree, TB_TREE_ROOT, SIZE_MAX,
                                         &(tb_tree_item_desc){.text = "Lights", .open = true});
tb_treeview_insert(tree, lights, SIZE_MAX,
                   &(tb_tree_item_desc){.text = "Sun", .values = (const char *[]){"Light"},
                                        .value_count = 1});
```

`tb_treeview_parent`, `_first_child`, and `_next_sibling` walk the items;
`_text`, `_value`, and their setters read and change them; `_delete`
deletes an item with every item in it. The rows are the items whose
ancestors are open, kept in a list rebuilt when the tree changes, and only
those seen are drawn. An item with children shows a mark: a press on it,
or a double click on the row, opens or closes it, and the `open_command`
is called. The selection follows the list's modes (`selectmode`), and its
`command` is called when the user changes it. The arrows, Page Up and
Down, Home, and End move the focus item; Right opens an item or goes into
it, Left closes it or goes to its parent; Space chooses. A heading's right
edge is dragged to resize its column, down to its `minwidth`.
`tb_treeview_see` opens an item's ancestors and scrolls to it.

**Items that move.** `tb_treeview_move(tree, item, parent, index)` moves an
item, with every item in it, to another parent or another place among its
siblings, and refuses a move into the item itself; `tb_treeview_index` is
an item's place. In a tree made `reorderable`, the user does the same by
dragging: a press on an item that moves begins a drag
(`TB_TREEVIEW_DRAG_TYPE`, carrying the item's id), and while it is over
the tree a mark shows where it would land. Over the middle of a row it
goes into that row's item, after its children; over a row's top or bottom
quarter, before or after the item; under the last row, to the end of the
top. Let go, the tree calls its `move_command`, which reads the move with
`tb_treeview_pending_move` and may leave the item where it is with
`tb_treeview_refuse_move`: a hierarchy editor moves its own object there,
and refuses what its data does not allow. The item then moves, its new
parent opens, and it is the focus item. One item is dragged at a time.

**Items renamed.** `tb_treeview_edit(tree, item)` puts a field over an
item's text, selected, and F2 does it for the focus item of a tree made
`editable`. The field edits as an entry does. Enter, a press elsewhere, or
the focus leaving gives the new text to the `edit_command` as its event's
`text`, with `tb_treeview_editing` saying which item; the command may
refuse it with `tb_gui_refuse_edit`, which keeps the editor open. Escape
leaves the item as it was.

`tb_treeview_set_item_image` draws a picture a row high before an item's
text, and `tb_treeview_set_item_color` its row of text in a color of its
own.

### Tables

A `table` shows the rows of a **data source** in columns under headings.
The rows are the application's: a `tb_table_view_source` is a few functions
with a pointer of the caller's, and the table asks them for what it draws.

| Function | What it gives | |
| --- | --- | --- |
| `row_count` | how many rows there are | required |
| `cell_text` | a cell's text, written into the buffer it is handed or borrowed from the source | required |
| `cell_color` | a cell's own color | optional |
| `compare` | the order of two rows by a column | optional: without it, rows sort by their cells' text |
| `set_text` | takes the text typed into a cell, or refuses it with a reason | optional: without it, no cell is edited |

```c
static size_t count(void *user) { return ((const inventory *)user)->count; }

static tb_text cell(void *user, size_t row, size_t column, char *buffer, size_t capacity)
{
    const item *const at = &((const inventory *)user)->items[row];
    if (column == 0)
    {
        return tb_text_from_cstr(at->name);
    }
    return tb_text_make(buffer, tb_fmt_buffer(buffer, capacity, "%d", at->stock));
}

tb_widget table = tb_table_view(pane, &(tb_table_view_desc){
    .source = {.user = &stock, .row_count = count, .cell_text = cell},
    .selectmode = TB_LISTBOX_EXTENDED, .height = 20, .striped = true});
tb_table_view_add_column(table, &(tb_table_view_column_desc){.heading = "Item", .width = 240});
tb_table_view_add_column(table, &(tb_table_view_column_desc){.heading = "In stock",
                                                   .align = TB_FONT_ALIGN_RIGHT});
```

**It holds no row.** The table keeps an order of row numbers, a bit a row
for the selection, and nothing of a row's content. Each frame it asks for
the cells of the rows in view, and of the columns in view, so a hundred
thousand records cost what the window does, and there is no widget for a
row. When the source's rows change, `tb_table_view_refresh` has the table ask
again.

**Sorting.** A click on a heading sorts by its column, and a second click
the other way round; the heading shows which. The table sorts its order
with the source's `compare`, or by the cells' text byte by byte, and rows
that compare equal keep the order they had. `tb_table_view_sort` does it from a
program, and `SIZE_MAX` for a column puts the rows back in the source's
order; a column made `no_sort` is not sorted by a click.

**Filtering.** `tb_table_view_set_filter_text(table, "ore", columns, count)`
shows only the rows that hold a text in some columns, the case of ASCII
letters ignored, as a search box wants; `tb_table_view_set_filter` shows those a
function accepts; and both hold at once. `tb_table_view_row_count` is the rows
shown, `tb_table_view_row_at` the source's row at a place on the screen, and
`tb_table_view_position_of` the place of a row.

**Choosing.** Rows are chosen in a list box's four modes, by the mouse and
the keyboard as a [list's](#lists) are, and a range follows the order on
the screen. Every function names a row by its number in the source, so
`tb_table_view_selection` is the same rows whichever way the table is sorted,
and a row a filter leaves out stays chosen. A double click or Enter
activates a row (`activate_command`, with `tb_table_view_active` saying which).

**Editing in place.** In a column made `editable`, of a source with a
`set_text`, F2 or a double click puts a field over the cell, its text
selected (`tb_table_view_edit` from a program). The field edits as an entry
does. Enter, a press elsewhere in the table, or the focus leaving gives
the text to the source. A source that refuses keeps the editor open,
ringed in the style's `invalid_color`, and the `edit_command` reads why
with `tb_table_view_last_edit`. Escape puts the cell back.

**The model.** `tb_table_model` is the productivity layer: rows of text the
engine holds, for a table that needs no callback. `tb_table_view_set_model`
shows it, and the table then follows the model's rows by itself as they
are inserted, set, deleted and sorted. A column marked numeric
(`tb_table_model_set_numeric`) sorts "9" before "10", and a validator
(`tb_table_model_set_validator`) may refuse text typed into a cell.
`tb_table_model_source` gives the same model as a plain data source, for a
caller that refreshes its tables itself. Either way, a model destroyed
leaves every table that shows it empty, never holding a model that is gone.

```c
tb_table_model *model = tb_table_model_create(2);
tb_table_model_insert(model, SIZE_MAX, (const char *[]){"Rope", "10"}, 2);
tb_table_model_set_numeric(model, 1, true);
tb_table_view_set_model(table, model);
```

A table scrolls itself both ways, with the wheel (sideways with Shift, or
a wheel that turns sideways) and its bars, and is `height` rows tall, ten
unless chosen; stuck into a cell with weight, it fills it.

### Icon grids

An `iconview` shows the items of a data source as pictures over labels, in
cells of one size that wrap to its width, as a file manager's icon view and
an asset browser do. Its `tb_iconview_source` gives how many items there
are and, for the cells in view, each one's label, its picture (a canvas
image) and a tint, all but the count optional. Only the lines of cells in
view are drawn.

```c
tb_widget assets = tb_iconview(pane, &(tb_iconview_desc){
    .source = {.user = &browser, .count = asset_count, .label = asset_name,
               .image = asset_thumbnail, .drag = asset_drag},
    .selectmode = TB_LISTBOX_EXTENDED, .cell_width = 112, .cell_height = 128});
```

Items are chosen in a list box's modes; the arrows move in both
directions, Home, End and the pages as in a list; a double click or Enter
activates an item. Where the source has a `drag`, a press that moves drags
the item out with what the source says it carries
([drag and drop](#dragging-and-dropping)); a press on one of several items
chosen keeps them all chosen, so that the application drags them together.
`tb_iconview_refresh` asks the source again, and a thumbnail that arrives
later is simply what the source returns from then on: the grid asks every
frame, and nothing is built again.

### Notebooks and paned windows

A `notebook` is a row of tabs over a page; each page is a child widget
added with `tb_notebook_add`, placed in the notebook's grid, and shown
only while its tab is chosen. A layout file holds its tabs as its
children, in order, their texts in its `tabs` property, a line each: once
the file has built them, each child becomes a page, its tab's text the
line of its place, or its name where there is none, and the tab `selected`
names is chosen. A click on a tab chooses it; from a widget in
the notebook with the focus, Control+Tab and Control+Shift+Tab, or
Control+Page Down and Up, go around the tabs; with the focus on the
notebook itself, Left and Right do. Its `command` is called when the user
chooses another tab. A page destroyed takes its tab with it. Its natural
size is its chosen page's.

A `panedwindow` holds panes side by side (`TB_GUI_ORIENT_HORIZONTAL`) or
one above another, with a sash between each two, dragged to share their
space out (`tb_panedwindow_set_sash` does the same). It lays its panes out
with its own grid: each pane in a row or column of one uniform group,
weighted by its share, so that the grid keeps their sizes in proportion
as the window is resized, and never below the pane's `minsize`; each sash a
fixed row or column between them. A paned window is as large as it
measures (its `width` and `height`, or its panes' natural sizes summed), so
the panes' requests never widen it.

### Separators, labeled frames, switches, and segmented controls

| Kind | Properties | What |
| --- | --- | --- |
| `separator` | `orient` | a line between groups of widgets, after `ttk.Separator`; it wants only its thickness, and is stuck to its cell's edges along its length |
| `labelframe` | `text`, `padding` | Tk's `labelframe`: a box around a group of widgets in its grid, under a title |
| `switch` | a check button's | a check button drawn as a track with a knob, on while its variable holds its on value |
| `segmented` (*focus*) | `values`, `variable`, `current`, `command` | a few values side by side in one track, one of them chosen, as a row of radio buttons is: a press chooses a segment; with the focus, Left and Right the one before or after, Home and End the first and the last. A text variable holds the chosen segment's text, any other its index |

`tb_toolbar()` and `tb_statusbar()` make frames with a ground, of the
classes `Toolbar.Frame` and `Statusbar.Frame`, for the rows of buttons and
labels along a window's top and bottom.

### Surfaces

A `surface` gives the renderer a rectangle of the GUI to draw the 3D scene
in: a tool's viewport, or an application's 3D view.

```c
tb_widget view = tb_surface(panes, NULL);
tb_bind(view, TB_GUI_EVENT_PRESS, on_press, tool);

/* each frame, after tb_gui_update() */
tb_surface_show(view, renderer);

/* in on_press: what the mouse points at */
const tb_ray ray = tb_camera_ray(&camera, tb_surface_aspect(view), 0.0f,
                                 tb_surface_point(view, event->position));
```

A surface draws nothing but its style's border and focus ring, so the
scene behind the GUI shows through it, and what is around it covers the
rest: a window with a surface gives its panels grounds and its root none.
`tb_surface_show()` places the renderer's camera in the surface's
rectangle for the frame being drawn
([the renderer](renderer.md#a-picture-in-a-rectangle)). A surface takes
the mouse, and the focus on a click, so its bindings have the keys.
`tb_surface_point()` turns a point of the GUI into a point of the picture,
and `tb_surface_aspect()` is its shape, for `tb_camera_ray()`.

### A text box in an editor

A text box is the primitive a code editor is made of: text, a caret, edits
and their history. An editor's colors, its gutter of line numbers and its
scroll bar are the application's, made from what these functions say;
nothing in the text box knows a language. The `text_editor` demo
([the text editor](demo.md#the-text-editor)) is built this way.

- **It costs what its window shows.** A text box keeps its rows (where each
  begins and ends, and how wide it is), not its glyphs. A row is laid out
  when it is drawn or asked about, an edit lays out again only the lines it
  changed, and only the rows in view are drawn. A file of 5,000 lines is
  typed in as a line is (see [performance](#performance)).
- **Colors.** `tb_text_box_set_highlighter(box, callback, user)` gives it a
  `tb_text_highlighter`: each time the box is drawn it is asked for the
  ranges of the text in view that are drawn in a color of their own
  (`tb_text_box_span`: a first byte, the byte after the last, a color), in
  order and apart. Wrapping, the selection and the caret are as they are
  without one.
- **A gutter, and a scroll bar.** `tb_text_box_lines(box, lines, capacity)`
  gives the rows in view, each with the number of its line, whether it
  begins the line (a wrapped line's later rows do not), its bytes, and its
  top and height in units: a canvas widget beside the box draws the numbers.
  `tb_text_box_scroll(box, &offset, &content, &view)` and
  `tb_text_box_scroll_to(box, offset)` are what a `tb_scrollbar` beside it
  shows and does.
- **Find and Replace.** `tb_gui_find_text(text, needle, from, flags)` finds
  text forward or backward (`TB_GUI_FIND_BACKWARD`), by the case or not
  (`TB_GUI_FIND_IGNORE_CASE`), as a whole word or not
  (`TB_GUI_FIND_WHOLE_WORD`). `tb_widget_edit_text(widget, begin, end, text)`
  puts text in place of a range as one edit of the user's: validated, kept
  as one step to take back, and sent as a change, where `tb_widget_set_text`
  would start the history over. `tb_widget_put_text(widget, begin, end, text)`
  is the program's own text in place of a range, as a log or a REPL's
  transcript adds what comes: in a read-only box too, with no validation, no
  step to take back and no change sent, and the caret and the selection
  moved with the text after it; only the lines it touches are laid out
  again. `tb_widget_see_caret(widget)` scrolls to the caret. The property `keep_selection` draws the selection while another
  widget has the focus, so that what a Find bar found stays in sight.
- **Lines and columns.** `tb_gui_text_position(text, offset, &line, &column)`
  and `tb_gui_text_offset(text, line, column)` go between a byte and a line
  and a column, both from 1, a column counted in characters.
- **Typing code.** The property `tab_spaces` makes Tab type spaces to the
  next stop, from 1 to 16; 0 leaves Tab to the focus, and Shift with Tab
  always moves the focus, so the keyboard is never held in the box.
  `auto_indent` makes Enter begin a line as far in as the one before.
- **Undo.** An edit is kept as what it changed, not as a copy of the text,
  so a long text keeps as many steps as a short one: 128, within a megabyte.

### File browsers and file dialogs

`tb_file_browser(parent, desc)` shows a directory: its entries in a table
(name, size, date) or an icon grid, under a bar with a button that goes up,
the directory's path (Enter goes to the one typed), a field that filters by
name, and a switch between the two views. It is the productivity layer over
the table, the icon grid, the entry and the engine's file system
(`badger/file.h`), and `tb_file_browser_list()` and `tb_file_browser_icons()`
give its two views back for what it does not do.

- **A directory is read a part an update.** A few milliseconds of each
  update go to `tb_directory_next()` and `tb_fs_query()`
  (a [timer](#timers)), and the entries appear as they are read, filtered and
  sorted: a directory of 10,000 entries never holds a frame up.
  `tb_file_browser_loading()` says whether it is still being read, and the
  `directory_command` is called when it begins and when it ends.
- **Filtered and sorted.** `patterns` ("*.c;*.h", matched by
  `tb_gui_match_patterns()`) choose the files shown; directories are always
  shown, and come first. A click on a heading sorts by it.
- **Chosen, and activated.** Entries are chosen in a list box's modes, one
  or many; `tb_file_browser_selection()` and `tb_file_browser_entry()` say
  which and what. A directory activated (a double click, or Enter) is gone
  into; a file activated calls the `activate_command`. Backspace goes up,
  and the directory left is chosen there.
- **Renamed, and added to.** F2, or `tb_file_browser_rename()`, edits a name
  in place and renames the entry on the disk; a name that is taken, or is
  none, keeps the field open and says why. `tb_file_browser_make_directory()`
  makes a folder. The right button opens a menu of these, and F5 reads the
  directory again.
- **Dragged out.** An entry dragged out of the icon grid carries its path,
  as text, under the type "file".

`tb_gui_file_dialog(gui, desc)` shows a dialog to open a file
(`TB_FILE_DIALOG_OPEN`), to save one (`_SAVE`), or to choose a folder
(`_FOLDER`): a list of places, a file browser, a field for the name, a list
of filters (`tb_file_filter`: "C sources", "*.c;*.h"), and the buttons. The
engine draws it, as it draws every dialog: the operating system's is never
asked for, so it is the same on every platform.

- The button, Enter in the name field, or a file activated answers it, and
  the callback is given the path, absolute; Escape or Cancel answers with
  none.
- To save, a name typed without an extension is given `default_extension`,
  and a file of that name already there is asked about first
  (`no_overwrite_confirm` leaves the asking to the application).
- A folder named where a file is wanted is gone into.
- To choose a folder, no file is shown, and the answer is the folder named,
  chosen, or else the one shown.

What they do not do yet is in #658.

### Message dialogs

`tb_gui_message_box(gui, title, text, buttons, callback, user)` shows a
dialog after Tk's `messagebox`: a title in the heading role's family, a
message wrapped at 360 units, and a row of buttons of one width
(`TB_MESSAGE_OK`, `_OK_CANCEL`, `_YES_NO`, `_YES_NO_CANCEL`,
`_RETRY_CANCEL`). It is made of a frame, labels, and buttons in grids,
gridded over every cell of the root's grid, and shown modally in their
middle. The first button has the focus, so Enter or Space chooses it;
Back, Escape or a gamepad's B, chooses Cancel, No, or OK, the last of them
the dialog has.
Choosing a button destroys the dialog, then calls the callback with the
answer.

### Images and canvases

An `image` widget draws a canvas image (`tb_image_create`) by its `fit`,
after CSS's `object-fit`: its own size (`none`), as large as it fits whole
(`contain`), as small as it covers the widget, cut off (`cover`),
stretched (`fill`), or as `contain` but never larger than itself
(`scale_down`); placed by its `anchor` and tinted by its `tint`. Its size
is its `width` and `height`, or the image's pixels as units.
`tb_gui_fit_rect` is the same placement, for kinds of a game's own.

A `canvas` widget's content is drawn by the caller: its callback is given
the paint functions each update, clipped to the widget and its ancestors,
and its input comes by bindings. It takes the focus on a click, so that a
viewport has the keys. `tb_gui_paint_image` draws an image from any kind.

**What an editor of an application's own draws.** A node graph, a
timeline, a map and a curve editor are canvases, or kinds of a game's own,
and paint with more than boxes and text:

| Function | What |
| --- | --- |
| `tb_gui_paint_circle` | a filled circle: a node's port, a timeline's key |
| `tb_gui_paint_polyline` | lines from each point to the next |
| `tb_gui_paint_curve` | a cubic curve, as a connection between two nodes: drawn as lines, as many as its length on the display asks for |
| `tb_gui_paint_set_view` | paint in the content's own coordinates from now on, zoomed and panned |

Each is left out when it cannot be seen through the widget's clip.

**A view** (`tb_paint_view`) is an origin and a zoom: the point of the
content drawn at the widget's top left, and the units of the GUI to each
of the content's. With one set on a paint, every rectangle, line, circle,
curve, image and text is placed and sized by it, line widths, corners and
text sizes included, and still clipped to the widget, so an application
draws its graph at the graph's coordinates and never does the arithmetic.

```c
static void draw_graph(tb_widget widget, tb_gui_paint *paint, void *user)
{
    graph *const g = user;
    tb_gui_paint_set_view(paint, &g->view);
    const tb_canvas_rect seen = tb_gui_paint_view_bounds(paint);
    for (size_t i = 0; i < g->count; i++)
    {
        if (overlaps(g->nodes[i].rect, seen)) /* a thousand nodes cost what is in view */
        {
            tb_gui_paint_fill(paint, g->nodes[i].rect, 6.0f, g->nodes[i].color);
        }
    }
}
```

`tb_gui_paint_view_bounds()` is the part of the content the view shows, to
cull by. `tb_paint_view_point()` finds the mouse in the content,
`tb_paint_view_place()` goes the other way, and
`tb_paint_view_zoom_about()` zooms about the mouse so that what is under
it stays there, as a wheel should. A nine-slice panel is not placed by a
view.

### Expanders, vector fields, and colors

What a tool's panel of properties is made of, each a kind of its own:

| Kind | Properties | What |
| --- | --- | --- |
| `expander` | `text`, `open`, `command` | a heading with a mark that shows and hides what is under it; what it shows is gridded in `tb_expander_content()`. A click on the heading, or Space or Enter with the focus, folds and unfolds it; Left folds and Right unfolds |
| `vector` | `command` | two to four named numbers in a row, each edited as a spin box is: a position, a size (`tb_vector_get`, `tb_vector_set`) |
| `colorpicker` | `alpha`, `color`, `variable`, `command` | a square of saturation and value, a bar of hues, a bar of alpha when it has one, and a field of the color's text; each is dragged, and the field typed in |
| `colorbutton` | the same | a swatch of its color that opens a picker below it when pressed: the productivity layer's use of the picker |

A color's variable is text, as a setting holds it: `#rrggbb`, or
`#rrggbbaa` with alpha (`tb_color_format`, `tb_color_parse`, which also
reads `#rgb`). `tb_color_from_hsv` and `tb_color_to_hsv` are the model the
picker shows, and it keeps a color's hue while the color is dragged
through gray and black, where a hue cannot be told from its red, green
and blue.

### Radial indicators and toasts

What a game's heads-up display is made of beyond bars and labels.

`tb_gui_paint_arc(paint, center, radius, from, to, thickness, color)` is
the primitive: an arc between two angles in turns, clockwise from the top
as a clock's hand goes, drawn through the paint's view like every other
shape.

`tb_radial(parent, &(tb_radial_desc){.variable = left, .maximum = 8.0f,
.drains = true})` is a ring filled as far as its value is to its maximum:
a cooldown, a charge, a loading circle. It fills clockwise as its value
rises; with `drains` it shows what is left, the part of the ring not yet
swept, which shrinks toward the top. It shows a number variable, as a
progress bar does, or its own `value`. It never takes the mouse, and what
is gridded in it is placed inside the ring: an icon, the seconds left.
Its style class is "Radial", with a `trough_color` and a `fill_color`.

`tb_toasts(parent, &(tb_toasts_desc){.seconds = 3.5, .most = 4})` is a
place for what a program says in passing, and `tb_toast(toasts, "Quest
updated")` says it: the toast fades and slides in, stays its seconds,
fades out and is destroyed, one under another in the order they came.
With as many shown as the place holds, the oldest goes early to make room,
and `tb_toast_dismiss()` sends one away now. A toast is a widget of the
style class "Toast" holding a label, in which a program may grid more.
Neither the place nor its toasts take the mouse, so the place is gridded
over a game's view. This is the productivity layer's use of
[animation](#animation): a toast is two animations of `opacity`, one after
the other, and a callback that destroys it; a program that wants another
kind of notice makes it from the same primitives.

### The inspector

An `inspector` is the productivity layer over those kinds: rows of a label
and an editor, built from a table of **fields**, for an object of any
shape. One inspector serves every kind of object a tool edits, with no GUI
written for each.

The table is the data model's: a [`tb_data_member`](data-model.md#c-structures)
for each row. The table that shows a structure in an inspector is the one
that saves it to a file and registers it as a type, so a structure is
described once.

```c
static const tb_data_member actor_fields[] = {
    {.name = "name", .label = "Name", .kind = TB_DATA_KIND_STRING,
     TB_DATA_MEMBER(actor, name)},
    {.name = "health", .label = "Health", .kind = TB_DATA_KIND_INT, .group = "Gameplay",
     .minimum = 0, .maximum = 100, TB_DATA_MEMBER(actor, health)},
    {.name = "position", .label = "Position", .kind = TB_DATA_KIND_VEC3, .group = "Transform",
     TB_DATA_MEMBER(actor, position)},
    {.name = "tint", .label = "Tint", .kind = TB_DATA_KIND_COLOR, .group = "Look",
     TB_DATA_MEMBER(actor, tint)},
};

tb_widget panel = tb_inspector(parent, &(tb_inspector_desc){.history = history});
const tb_inspector_source source = tb_inspector_struct_source(actor_fields, 4, &crate);
tb_inspector_show(panel, &source);
...
tb_inspector_refresh(panel); /* each frame: what the game changed is shown */
tb_data_struct_save_file("crate.json", actor_fields, 4, &crate, NULL); /* the same table */
```

| A member's kind | Its editor |
| --- | --- |
| `TB_DATA_KIND_BOOL` | a check button |
| `TB_DATA_KIND_INT`, `TB_DATA_KIND_FLOAT` | a spin box, within the member's `minimum` and `maximum`, stepped by its `step` |
| `TB_DATA_KIND_STRING`, and the references | an entry |
| `TB_DATA_KIND_ENUM` | a combo box of the member's `choices` |
| `TB_DATA_KIND_VEC2`, `_VEC3`, `_VEC4` | a vector field |
| `TB_DATA_KIND_COLOR` | a color button |
| an array, or a structure | a label of its kind, not edited |

A value passes between a source and the inspector as a `tb_data_value`; a
color is the four numbers of its `vector`.

- **Groups fold.** Fields of one `group`, one after another, share an
  expander of that name.
- **A source is two functions.** The inspector reads a field with the
  source's `get` and writes it with its `set`, which may refuse a value:
  the row then shows what the object has. `tb_inspector_struct_source()`
  is the source of a C structure by its table: `tb_data_member_get()` and
  `tb_data_member_set()`, with a number kept within its range by
  `tb_data_member_keep()`. A source of an application's own reads whatever
  it edits.
- **It follows the object.** `tb_inspector_refresh()` reads the object
  again and shows what changed in it, so a tool that calls it every frame
  sees what the game does. A field being typed in keeps what was typed
  until it is taken. An inspector whose object stays as it is allocates
  nothing.
- **Edits are taken back.** Given a history ([`badger/history.h`](collections.md#history)),
  each edit is a step that sets the field back, and the edits of one
  gesture, a number stepped while the focus stays in it or a name typed,
  are one step. The steps hold the source's `set`, its object and the
  field, not the inspector, so they outlive it.
- **A widget is an object too.** `tb_inspector_show_widget()` shows a
  widget's own properties, the common ones and its kind's, and edits the
  widget: what a GUI designer's panel is. Those edits are not put in the
  history.
- A read-only field is shown and not edited; a field's `doc` is its
  label's tooltip.
## Docks and workspaces

A `dock` is an editor's window: **panels** its user arranges. It follows
Dear ImGui's docking and Unity's editor where a convention is open.

A panel is a child widget of the dock's, of any kind, added with an **id**
(what a workspace names it by), a title, and whether it may be closed. The
dock holds its panels in **groups** of tabs, one panel of a group shown.
Groups are docked, as the leaves of a tree of **splits** that share the
dock's room out across or down, or they **float** inside the dock, in
front of the docked ones.

```c
tb_widget dock = tb_dock(root, &(tb_dock_desc){.command = on_arranged, .user = editor});
tb_dock_add(dock, viewport, &(tb_dock_panel_desc){.id = "scene", .title = "Scene"});
tb_dock_add(dock, inspector, &(tb_dock_panel_desc){.id = "inspector", .title = "Inspector",
                                                   .closable = true,
                                                   .side = TB_DOCK_RIGHT, .share = 0.25f});
tb_dock_add(dock, console, &(tb_dock_panel_desc){.id = "console", .title = "Console",
                                                 .closable = true, .beside = "scene",
                                                 .side = TB_DOCK_BOTTOM, .share = 0.3f});
tb_dock_add(dock, log, &(tb_dock_panel_desc){.id = "log", .title = "Log", .closable = true,
                                             .beside = "console"}); /* a tab beside it */
```

**The primitive layer** arranges what it is told, and tells what it did.

| Function | What |
| --- | --- |
| `tb_dock_add`, `tb_dock_remove` | make a child a panel and place it; stop it being one |
| `tb_dock_place` | put a panel among another's tabs (`TB_DOCK_TAB`), on a side of its group or of the dock (`TB_DOCK_LEFT`, `_RIGHT`, `_TOP`, `_BOTTOM`) with a share of the room split, or floating (`TB_DOCK_FLOAT`) |
| `tb_dock_float` | float a panel in a rectangle, from the dock's top left |
| `tb_dock_close`, `tb_dock_show` | hide a panel, and show it again where it was: in its group if that is still there, floating as it was, or else among the tabs of the docked group with the most room |
| `tb_dock_select`, `tb_dock_set_title` | choose a panel's tab; change its title |
| `tb_dock_panel_count`, `tb_dock_panel_at`, `tb_dock_panel_find` | walk the panels, and ask where one is: docked, floating or closed, its group and its tab, and the rectangles of its group, its tab and its close mark as last laid out |
| `tb_dock_revision` | a number that grows with every change of the arrangement |

A share is what a panel takes of the room it splits: half of a group and
a quarter of the dock when none is given. A sash keeps its two sides in
that proportion as the dock is resized, and never lets a group be narrower
than 80 units or shorter than its tabs and 40 units of its panel.

A panel's group draws a ground behind it, except one added `see_through`:
a [surface](#surfaces), which shows the 3D scene the renderer draws under
the GUI.

A dock is the one container that places its children itself: its splits
and its floating groups give each panel its rectangle, not a grid's cells.
What is in a panel is laid out by the grid, as everywhere.

**Rearranged by the mouse.** A tab is dragged, or the strip beside a
group's tabs, which stands for the whole group. While it is dragged, marks
show where it may land and a preview where it would:

- on the mark at a group's middle, or among its tabs, it joins those tabs,
  where it is dropped among them;
- on a mark beside the middle, it splits that group on that side, half
  and half;
- on a mark at the middle of one of the dock's edges, it takes that whole
  side, a quarter of the dock;
- anywhere else, it floats where it is dropped.

Escape gives the drag up, and nothing moves. A floating group follows the
mouse by its strip, or by its tab when it has one panel; its edges and
corners resize it; a press brings it in front; it is kept inside the dock;
and dropped on a mark it docks again. A sash between two docked groups is
dragged to share their room out. A tab that may be closed has a mark that
closes it. Control+Tab, and Control+Page Up and Down, go around the tabs of
the group the focus is in, and the arrows go on from the tabs.

The dock's `command` is called when its user changed the arrangement: a
panel dropped, a sash or a floating group let go, a tab chosen or closed.
What the program changes calls nothing.

**Styles.** A dock is drawn by the class `Dock` (its ground, `sash_width`,
`sash_color`, `sash_active_color`, the `preview_color` of a drag, and the
marks' `mark_background`, `mark_color` and `mark_hot_color`), and each
group's tabs by `DockGroup`: a notebook's tab elements, with `close_color`,
`close_hot_background` and `float_border_color`. Every look fills both.

### Workspaces

A **workspace** is a dock's arrangement as text. `tb_dock_save()` writes it
and `tb_dock_load()` arranges a dock by it; `tb_dock_load_file()` reads one
through a VFS. It holds no widget: the panels are the program's, made in
code or by a layout file, and the workspace says where each goes.

```json
{
  "format": "badger-workspace",
  "version": 1,
  "root": {
    "split": "across",
    "ratio": 0.75,
    "first": { "tabs": ["scene", "game"], "selected": "game" },
    "second": { "tabs": ["inspector"], "selected": "inspector" }
  },
  "floating": [
    { "rect": [40, 60.5, 300, 200], "tabs": ["palette"], "selected": "palette" }
  ],
  "closed": ["console"]
}
```

| Member | What |
| --- | --- |
| `format`, `version` | `"badger-workspace"`, and 1: required |
| `root` | the tree, or `null` when nothing is docked: a split, or a group |
| a split | `split`, `"across"` (side by side) or `"down"`; `ratio`, the first node's share, between 0 and 1; `first` and `second`, each a split or a group |
| a group | `tabs`, panels' ids in the order of their tabs; `selected`, the one shown |
| `floating` | the floating groups, the one in front last: a group, with `rect`, its place from the dock's top left and its size, in units |
| `closed` | the ids of the panels closed |

The text is the same for the same arrangement, byte for byte, with numbers
in the fewest digits that read back as the same value.

**Loading is all or nothing.** Text that is not JSON, of another format or
a newer version, with a key it does not know, a value of the wrong type, a
ratio out of range, or a panel named twice changes nothing, and the error
says where and why, as a layout file's does: `workspace.json:6:14:
$.root.ratio: a split's ratio is a number between 0 and 1`. A file is
checked whole before the dock is touched.

**The file and the program may differ.** A workspace outlives the program
that wrote it, which gains and loses panels:

- an id the file names that the dock has no panel for is passed over, and
  a group or a split it leaves empty is left out, its room given to what
  is beside it;
- a panel the file does not name is added to the tabs of the docked group
  with the most room, and shown.

**The default.** `tb_dock_set_default()` remembers the arrangement a dock
has, and `tb_dock_reset()` goes back to it: a Window menu's "Reset layout".

**The productivity layer** keeps a workspace between runs, and is built of
the functions above alone. `tb_dock_workspace_path()` gives the file a
program's workspace is kept in, in its user's configuration directory
beside its settings (`<configuration>/<application>/workspaces/<name>.json`),
and `tb_dock_keep()` keeps a dock's there:

```c
char *path = NULL;
if (tb_dock_workspace_path("my-editor", "main", NULL, &path) == TB_FS_OK)
{
    tb_dock_keep(dock, path, &error); /* reads it now, if there is one */
    tb_str_free(NULL, path);
}
```

The arrangement the dock has when it is first kept is its default. The
file is read at once, written each time its user changes the arrangement,
replaced whole so that a file cut short is never read, and written a last
time when the dock is destroyed, if it changed since. A file that is no
workspace leaves the default, is reported, and is written over at the next
change. A program that wants another policy (one file for several docks, a
workspace a project carries) calls `tb_dock_save()` and `tb_dock_load()`
itself, when `tb_dock_revision()` has moved or its `command` is called.

## Dragging and dropping

Something is carried from the widget a button is pressed on to the widget
it is let go over. The GUI carries it and says where it is; which widget
takes what is each widget's own to say.

```c
/* the primitive: from a binding of a widget that holds the mouse */
tb_widget_drag(event->widget, &(tb_gui_drag_desc){.type = "actor", .data = &kind,
                                                  .size = sizeof(kind), .text = "Enemy"});

/* or ready-made: a press moved TB_GUI_DRAG_DISTANCE units begins it */
tb_drag_source(button, &(tb_gui_drag_desc){.type = "actor", .data = &kind,
                                           .size = sizeof(kind), .text = "Enemy"});

/* a target */
tb_bind(view, TB_GUI_EVENT_DROP, on_drop, tool); /* tb_gui_accept_event() takes it */
```

What is dragged is a type, which is text the source and its targets agree
on, some bytes, and text drawn beside the mouse; the GUI copies each.
While it is dragged:

| Event | Given to | When |
| --- | --- | --- |
| `TB_GUI_EVENT_DRAG_ENTER`, `_DRAG_LEAVE` | the widget under the mouse | it comes over a widget, and leaves it or ends |
| `TB_GUI_EVENT_DRAG_MOTION` | the widget under the mouse, then its ancestors | the mouse moves |
| `TB_GUI_EVENT_DROP` | the widget under the mouse, then its ancestors until one uses it | the button comes up |
| `TB_GUI_EVENT_DRAG_END` | the source | it is over; `dropped` says whether a widget took it |

Each carries the drag (`tb_gui_event::drag`). The source holds the mouse
throughout, as any pressed widget does, so the widgets under the mouse are
not entered or pressed; the release that drops is not a click. Escape, the
window losing the focus, and `tb_gui_cancel_drag()` end a drag with
nothing dropped; a source destroyed ends it without a word.
`tb_gui_dragging()` says what is being dragged, for a target that shows
where it would land.

**A picture of what is dragged.** A drag's `picture` draws it in place of
its text, `picture_size` units large: an item's icon, a card.

**Without a mouse.** `tb_widget_carry(source, &desc)` picks the same thing
up for the keyboard and a gamepad. What is carried is over the widget with
the focus, and follows it as the directions move it, each widget told as
under a mouse. Accept puts it down: the widget with the focus is sent
`TB_GUI_EVENT_DROP`, then its ancestors, until one uses it. Back lets go
of it. Either way the source is told how it ended. While something is
carried, Accept and Back are the drag's and reach no widget, the mouse
moves nothing, and the picture is drawn by the widget it is over.
`tb_gui_drag::carried` tells a target which kind of drag it is. When to
pick up is a widget's own to say: an inventory's slot does on Accept.

## Animation

A game's menus slide and fade, its HUD's meters ease, and a button answers
the mouse with more than a jump of color. Animation has the two layers
every API has.

**The primitive layer** is three numbers of a widget, and a function that
moves any number over a time.

| Function | Property | What |
| --- | --- | --- |
| `tb_widget_set_opacity` | `opacity` | the widget and every widget in it drawn more or less see-through, from 0 to 1 |
| `tb_widget_set_shift` | `shift` | drawn that many units from where the grid places it |
| `tb_widget_set_scale` | `scale` | drawn larger or smaller about its middle |

Drawing and the mouse follow them; layout does not. A widget slid in from
a side takes no room where it is drawn and leaves none where it is laid
out, so nothing around it moves; it is still seen only through the widgets
it is in, so a panel slid past its frame's edge is cut off there; and the
mouse finds it where it is drawn. The events it is given hold the mouse as
its layout has it, so a kind compares them with its rectangle as it always
did, and `tb_widget_point()` does the same for any point. A widget drawn
as laid out costs nothing for any of this.

```c
tb_widget_animate(panel, &(tb_animation_desc){
    .property = "shift",
    .from = tb_gui_vec2((tb_vec2){-320.0f, 0.0f}), .has_from = true,
    .to = tb_gui_vec2((tb_vec2){0}),
    .duration = 0.25, .ease = TB_GUI_EASE_OUT});
```

`tb_widget_animate()` moves a property from one value to another: the
three above, or any property of a kind that is a number, a pair or a
color, as a progress bar's `value` or an image's `tint`. A property that
changes a size lays its widget out as it goes.

- **It starts** from the value the property has when its `delay` has
  passed, or from `from`.
- **It eases** by a curve: out (the default: fast, then settling), linear,
  in, in and out, out past its end and back (a pop), out with bounces, and
  out as a spring. `tb_gui_ease_at()` is the curve alone.
- **It repeats** `repeat` more times, or for ever at -1, and goes back
  each other run when it is a `yoyo`.
- **It follows another** when `after` names one: a sequence. Animations
  with nothing between them run together: a group.
- **It ends** at `to` exactly, and tells its `done` callback whether it
  finished. One animation moves a property of a widget: a second takes
  over from where the property is, and the first hears that it did not
  finish. `tb_animation_stop()` ends one where it is, or at its end.
- A widget destroyed takes its animations with it.

**Animations take their time, whatever the frame rate.** They advance by
the seconds `tb_gui_update()` is given, not by frames and not by a game's
fixed tick, so one of 0.6 seconds is half way after 0.3 at 30, 60 or 144
frames a second, and one long frame ends it at its end. Running
animations allocate nothing.

**A sequence** is animations that wait for one another (`after`). One that
waits replaces nothing until its turn comes, so a fade in and a fade out
of one widget are made together and run in order.

**The productivity layer** is what menus are made of:

- `tb_widget_fade(widget, opacity, seconds)` and
  `tb_widget_slide_in(widget, from, seconds)`.
- `tb_gui_transition_between(from, to, how, seconds)` goes from one screen
  to another: a fade, a slide to a side, or a zoom. The screen that comes
  is shown at once and comes in; the one that goes is hidden when it has
  gone, drawn as laid out again for the next time; and the focus goes to
  the new screen's default when it was in the old. Neither is made or
  destroyed, so a game builds its menus once.

### Styles that ease

A style with a `transition` eases its colors to those of the widget's next
state over that many seconds: a button's ground to its hover color and
back, a field's border to the accent as it takes the focus. A change
undone on its way goes back from where it got to. Only colors ease, so
layout never moves, and only what is drawn: `tb_style_of()` asked from a
kind's `draw` gives the colors on their way (`tb_style_shown()`), and
asked anywhere else gives the state's own. The engine's looks, `badger`
and `solarized`, ease every control in 0.12 seconds; the classic look
changes at once, as it always did.

**Not animated yet:** a widget turned (the canvas draws no rotated
rectangles), the parts of a kind (a switch's knob crossing its track),
and animations declared in layout files.

## Looks and appearances

A **look** is a named family of themes with a light and a dark
**appearance**, in a registry of the GUI's. A GUI is drawn by a look, in an
appearance, and both change while it runs:

```c
tb_gui_set_look(gui, "badger", TB_GUI_APPEARANCE_LIGHT);
tb_gui_set_appearance(gui, TB_GUI_APPEARANCE_DARK); /* the toggle */
```

| Look | What |
| --- | --- |
| `badger` | The engine's own (`TB_GUI_DEFAULT_LOOK`), after Apple's interfaces: light grays and white fields, or near-black with lighter controls; a blue accent; round corners; hairline edges; room around text. Drawn in the engine's embedded fonts, with shapes of its own |
| `solarized` | Ethan Schoonover's Solarized, Light and Dark: its eight grounds and its blue |
| `classic` | The flat tool themes the GUI began with, `tb_ui_theme_light()` and `tb_ui_theme_dark()` |

A look gives the GUI's palette (`tb_gui_theme()`) its colors, sizes and
spacing, and keeps the palette's fonts and font size; then makes the GUI's
default theme from it, in place of the tool theme of the palette. A theme
given the GUI (`tb_gui_set_style_theme()`) still comes before it, and
`tb_gui_set_theme()`, which gives a palette, ends the look: the GUI is then
drawn by the tool theme of that palette, as before looks. A GUI made
without a look is drawn so, which is the primitive layer's default; an
application made with the application runner (decision
[0031](decisions/0031-application-profiles.md)) is given `badger`.

`tb_gui_look_of()` and `tb_gui_appearance_of()` say what a GUI is drawn by,
and `tb_gui_look_count()`, `tb_gui_look_at()` and `tb_gui_find_look()` list
the registry, for a menu of looks.

**A look of a game's own** is a `tb_gui_look`: its name, a title, a
version, a function that gives a palette its colors for an appearance, and
one that fills an empty theme with every kind's styles from that palette,
by `tb_theme_fill_tool()` and then what differs.
`tb_gui_register_look()` adds it, and `tb_gui_unregister_look()` takes it
out again, by its name. The look the GUI is drawn by is refused, with
`TB_GUI_REGISTRY_IN_USE`: set another first, or a palette. A theme a look
filled holds copies of its values, and outlives it.

**The settings.** `interface.look` and `interface.appearance` hold a
player's choice ([settings](settings.md#interface)); with no choice made,
an interface is dark (decision
[0034](decisions/0034-dark-by-default.md)).
`tb_gui_follow_look_settings(gui, engine)` draws a GUI by them when it is
not already, and is cheap when nothing changed, so a program calls it once
a frame; a look the GUI's registry lacks, as a settings file another
program wrote may name, is the engine's own. The application runner and
the studio call it for their GUIs; it is the productivity layer over
`tb_gui_set_look()`, which a program calls instead to choose a look
whatever the settings say. A switch, a segmented control, radio buttons
or a combo box bound to the settings by variables change them with no code
between, as the `level_designer` demo and the studio's options do:

```c
tb_var appearance = tb_var_string(gui, "dark");
tb_var_bind_setting(appearance, engine->user_interface.appearance);
tb_switch(bar, &(tb_switch_desc){.text = "Dark", .variable = appearance,
                                 .on_value = "dark", .off_value = "light"});
```

### Style classes for applications

Every theme, of any look, gives these classes, which an application asks
for with `tb_widget_set_style()`:

| Class | For | What |
| --- | --- | --- |
| `Accent.Button` | a button | the button a window wants pressed: filled with the accent |
| `Tool.Button` | a button | a tool bar's: flat until the mouse is over it |
| `Active.Tool.Button` | a button | the tool in use among a tool bar's |
| `Toolbar.Frame`, `Statusbar.Frame` | a frame | the bars along a window's top and bottom (`tb_toolbar()`, `tb_statusbar()`) |
| `Sidebar.Frame` | a frame | a panel beside a window's content |
| `Card.Frame` | a frame | a field's ground, round, with an edge and padding |
| `Title.Label`, `Heading.Label` | a label | a dialog's title, and a page's heading, in the heading role's family |
| `Secondary.Label`, `Caption.Label` | a label | quieter text, and smaller, quieter text |

## Layout files

A widget, and the widgets in it, is written as a JSON file and built from
one: a game's menus are made in files an author edits, and the
drag-and-drop editor to come will read and write the same files. The
format knows no kind of widget. Each property is written by its kind's
table, by its type, so a kind a game registers is read and written as the
engine's are.

```c
tb_gui_register_command(gui, "apply_settings", on_apply, game);
tb_widget options = TB_WIDGET_NONE;
tb_gui_file_error error = {0};
if (tb_gui_load_file(tb_gui_root(gui), vfs, "ui/options.json", &options, &error) != TB_GUI_FILE_OK)
{
    tb_fmt_print_error("%s\n", error.message); /* ui/options.json:12:20: $.root...: unknown property "colour" */
}
tb_widget apply = tb_widget_find(options, "video/apply");
```

### The format

```json
{
  "format": "badger-gui",
  "version": 1,
  "variables": [
    {
      "name": "fov",
      "type": "float",
      "setting": "graphics.fov"
    }
  ],
  "root": {
    "kind": "frame",
    "name": "options",
    "properties": {
      "padding": 12,
      "background": true
    },
    "grid": {
      "sticky": [
        "n",
        "s",
        "e",
        "w"
      ]
    },
    "columns": [
      {},
      {
        "weight": 1
      }
    ],
    "children": [
      {
        "kind": "scale",
        "properties": {
          "variable": "fov",
          "from": 60,
          "to": 120
        },
        "grid": {
          "column": 1
        }
      },
      {
        "kind": "button",
        "name": "apply",
        "properties": {
          "command": "apply_settings",
          "text": "Apply"
        },
        "grid": {
          "row": 1,
          "column": 1
        }
      }
    ]
  }
}
```

A file is an object of these members: `format`, always `"badger-gui"`;
`version`, the version of the format, 1; `variables`, optional, the
variables its widgets edit; and `root`, the widget the file builds. A file
of a newer version than the engine reads is refused. A
widget is an object of these members, each but `kind` left out when it has
nothing to say:

| Member | What |
| --- | --- |
| `kind` | the name its kind is registered by: `"frame"`, `"label"`, `"button"`, or a game's |
| `name` | its name, for finding it by path; without `/` |
| `properties` | its properties by name, the common ones and its kind's, but for `name` and its place in the grid |
| `overrides` | its [style's overrides](#theme-files), by name and states |
| `grid` | its place in its parent's grid: `row`, `column`, `row_span`, `column_span`, `sticky`, `padx`, `pady`, `ipadx`, `ipady`. A widget without it is not in the grid, and so not shown |
| `columns`, `rows` | its own grid's columns and rows, from the first, each `weight`, `minsize`, `pad`, and `uniform`; `{}` is one configured with none |
| `children` | its children, in order |

A value is written by its property's type:

| Type | JSON | Example |
| --- | --- | --- |
| bool | `true` or `false` | `"visible": false` |
| int | an integer | `"row": 2` |
| float | a number | `"padding": 12.5` |
| vec2 | an array of two numbers | `"padx": [4, 0]` |
| color | an array of four numbers: red, green, blue, alpha | `"tint": [1, 0.5, 0, 1]` |
| text | a string | `"text": "Apply"` |
| enum | one of the property's names | `"anchor": "nw"` |
| flags | an array of the names of the bits set | `"sticky": ["e", "w"]` |
| font | an object of `role` (by name, `"heading"`), `weight`, `italic`, and `size` | `"font": {"role": "heading", "size": 26}` |
| command | the name it is registered by | `"command": "apply_settings"` |
| variable | the variable's name | `"variable": "fov"` |

**Variables.** A file names the variables its widgets show and edit, as a
variable's own name (`tb_var_set_name`, `tb_gui_find_var`). It may declare
them, under `variables`, each with its `name`, its `type` (`bool`, `int`,
`float`, or `string`), its first `value` (the type's zero when left out),
and the `setting` it is bound to by name (`tb_var_bind_setting`), found in
the settings given the GUI with `tb_gui_set_settings`; `"deferred": true`
binds it with `tb_var_bind_setting_deferred`, for an options menu that
applies its changes. A declared variable
whose name the GUI already has is used as it is, its value and binding
kept, when it is of the type, so a game may make its own first, and a file
loaded again finds the variables it made the first time. A file that fails
destroys the variables it made.

### Loading

`tb_gui_load` builds a file's text, and `tb_gui_load_file` a file read
through a [VFS](vfs.md), as the last child of a parent. The text is strict
JSON, read by the engine's [reader](serialization.md#json). A widget is
made of its kind, its name set, then its properties in the order of the
file, each with `tb_widget_set`, then its place in the grid, its columns and
rows, and its children. No callback is called while it is built.

Loading is all or nothing. A file that is not JSON is
`TB_GUI_FILE_MALFORMED`; one that is JSON but not a layout the GUI can
build is `TB_GUI_FILE_INVALID`: another format or a newer version, a key
the format does not have, a kind not registered, a property the kind does
not have, or one that is read-only, a value of the wrong type, a name an
enumeration does not have, a command not registered, a number out of a
float's range, a value a property or the grid refuses, or widgets nested
more than 64 deep. Whatever was built is destroyed, and the parent is as it
was. The error, `tb_gui_file_error`, says where and why: the JSON path of
the value at fault (`$.root.children[2].properties.colour`), its line and
column, a reason, and a message of all of them for a log.

### Saving

`tb_gui_save` writes a widget, and the widgets in it, to a
[stream](streams.md). The text is the same for the same widgets, byte for
byte: indented two spaces, the members of each widget in the order of the
table above, properties in the order of the kind's table, its references to
variables and commands first and its others after, then the common ones,
the grid's options in the order listed, and numbers in the fewest digits
that read back as the same float (`0.1`, `100`).

A property is left out when loading would give it its value without it:
when it equals a new widget's of the kind, after the properties written
before it are set. A file holds what was chosen, and a change to a default
reaches every file that did not choose. A property whose setter changes
another, as a frame's `background` changes its `mouse_filter`, is written
first; the one it changed is written after it when the widget holds
another value. A slider's `value`, which its variable gives it, is not
written at all. Read-only properties are not written.

**Nothing is dropped silently.** Saving fails, and the error says what and
where (its path in the file written, `$.root.children[1]`), rather than
write a file that loads to less than the widgets were:

- a widget whose kind says it holds what no property says
  (`tb_widget_class::unsaved`): menu items and a menu bar's entries, tree
  items and columns, a notebook's children that are not its tabs in their
  order, a paned window's panes, a dock's panels, an image widget's image,
  a canvas widget's draw callback, and a message box's answers. Layout files have no types for them yet (issue #337); the same
  kinds empty save and load as any other;
- a property of a type layout files have no form for;
- a command set in code with no registered name, and a variable with no
  name, or a name another variable made before it holds;
- text that is not UTF-8, and widgets nested more than 64 deep.

The variables the widgets name are declared under `variables`, each once,
in the order the tree first names them: one bound to a setting with the
setting's name, any other with its value now.

Saving a file that was loaded gives the same text when the file was
written so: the tests load files, save them, and compare the bytes. A file
written by hand in another order, or with other spacing, is saved in this
form.

### Finding widgets

`tb_widget_find(from, "options/video/apply")` follows names: the first
child of `from` named `options`, its first child named `video`, and so on,
as Godot's node paths do. `""` is `from` itself; an empty name, or a name
not there, finds none. `tb_widget_path` gives the path from the GUI's root
that finds a widget, when every widget on the way has a name.

### Names

A file refers to what code holds by name. `tb_gui_register_command` names a
callback and its argument; a property of type command is written as the
name, and saving writes the first name registered for a callback and
argument. A variable carries its own name. Each named type is a namespace
of its own: a command and a variable may share a name.

### Hot reload

`tb_gui_watch(widget, vfs, path, &options)` loads a widget again from its
file whenever the file changes, for an author who edits a layout while the
game runs. Each `tb_gui_update` looks at the files whose interval has
passed (half a second unless chosen), reading each through the VFS and
comparing a hash of its bytes with the last. The engine has no directory
watching of its own yet, and the VFS's mounts include archives, so the
watch reads rather than waits for the system to say; a layout file is
small, and the cost is a read every interval.

When the bytes changed, the file is built under the same parent, put in
the old widget's place among its siblings, and the old widget destroyed:
its handles go stale, and the callback (`tb_gui_watch_options::callback`)
is given the new widget, to find again what the game keeps. A file that
fails to load leaves the old widget as it was, and the callback is given
the error; the file is tried again when it next changes. A file that
cannot be read for a moment, as an editor replaces it, is waited for. The
watch ends when its widget is destroyed other than by a reload, or with
`tb_gui_unwatch`.

Watching is for development: a game turns it on in its development builds,
and a shipped game, whose files are in packages, does not. The studio's
`gui` demo builds a panel from `demo/scenes/gui/resources/panel.json`
and watches it.

## Styles

Every kind draws by a style: colors, sizes, and fonts looked up by name in
themes, after Tk's ttk styles and Godot's `Theme`. A theme (`tb_theme`)
holds style classes; a widget's style is resolved from its class, its
state, its own overrides, and the themes of the GUI and of its ancestors.
The same widgets take a flat tool's look or a game menu's textured one by
the theme they are given.

```c
tb_theme *const theme = tb_theme_create();
tb_theme_set_color(theme, "Primary.Button", "background", 0, gold);
tb_theme_set_color(theme, "Primary.Button", "background", TB_WIDGET_HOVERED, bright_gold);
tb_theme_set_font(theme, "Title.Label", "font", 0,
                  (tb_font_spec){.role = TB_FONT_ROLE_HEADING, .weight = TB_FONT_WEIGHT_REGULAR});
tb_gui_set_style_theme(gui, theme);

tb_widget_set_style(apply, "Primary.Button");
tb_widget_override_style(warning, "text_color", 0,
                         &(tb_style_value){TB_STYLE_COLOR, {.color = red}});
```

**What a style holds.** Every style has the standard values, which any
kind may draw by, and its kind's elements:

| Value | Type | What |
| --- | --- | --- |
| `background` | color | the fill behind it; transparent draws none |
| `background_image` | image | a [nine-slice](#nine-slice-backgrounds) panel drawn in place of the fill |
| `border_color`, `border_width` | color, number | its outline, inside its edges |
| `radius` | number | of its corners, its fill's and its outline's |
| `padding` | edges | between its border and its content |
| `font` | font | its text's font (see [fonts](#fonts-of-styles)) |
| `text_color` | color | its text |
| `focus_color`, `focus_width` | color, number | the ring drawn with the focus: set in a focused state |
| `transition` | number | seconds its colors take to follow a change of state (see [styles that ease](#styles-that-ease)); 0 for at once |

A value no theme gives is zero: transparent, of no width, no padding, and
the GUI's own font. `tb_gui_paint_box` draws a style's box over a
rectangle, its background, its border, and its focus ring, each where it
has one; it is what most kinds draw first. The focus ring is no kind's own
drawing: it is the style of a focused state, so a theme gives it, takes it
away, or draws focus as a lighter fill instead. The tool themes ring
buttons, check and radio buttons, sliders, and combo boxes while their
focus is shown (`focus_width` set for `TB_WIDGET_FOCUS_VISIBLE`: the
keyboard or a gamepad moved it, see [navigation](#navigation)), and fields
to type in whenever they have the focus (`TB_WIDGET_FOCUSED`).

**Classes.** A widget's style class is its `style` property, or its
kind's: "Button", "Label", "Entry". A class falls back along its name, as
ttk's do: "Primary.Button", then "Button", then the root class ".", where
the values every kind shares are kept, such as the text's color. A widget
whose class does not end in its kind's, as "Primary" on a button, has its
kind's class added before the root.

**States.** Each value is set for a set of states, the flags of
`tb_widget_state` (hovered, pressed, focused, disabled, focus-visible, and
engaged) and `TB_WIDGET_SELECTED`, which kinds add for what is chosen: a
check button ticked, a list's row. None is the widget at rest. For each
value a widget takes the entry whose states it has every one of, and of
those the one whose states rank highest: disabled outranks selected,
selected pressed, pressed hovered, hovered engaged, engaged focus-visible,
and focus-visible focused, so that a state outranks any mix of those below
it, as Godot's styles of a button do.
A button held under the mouse takes its entry for hovered and pressed, then
for pressed, then for hovered, then its entry at rest. Of entries of the
same states, the nearest wins: the widget's own overrides, then the nearest
theme, then the class nearest its own. An entry for more states in a
farther theme outranks one at rest in a nearer: a variation that changes a
button's color at rest keeps its base's look under the mouse, unless it
gives that state too.

**Themes in the tree.** A widget's themes are its own
(`tb_widget_set_style_theme`), then each ancestor's, then the GUI's
(`tb_gui_set_style_theme`, or `tb_gui_options::style_theme`), then the
GUI's default: the tool theme of its palette (`tb_gui_set_theme`), made
again when the palette is set. A value no nearer theme has comes from a
farther one, so a theme need give only what differs, and a panel of a
game's HUD can be drawn by a theme of its own. Themes and the images they
name are the caller's, borrowed while a GUI or a widget draws by them.

**Overrides.** `tb_widget_override_style` sets one value on one widget, by
state as a theme's are, before every theme's, as Godot's theme overrides
do: a warning's color, a wider button. `tb_widget_override_style(widget,
name, states, NULL)` removes one, and `tb_widget_clear_style_overrides`
all.

**Kept, not resolved each frame.** A widget's style is resolved the first
time it is asked for in a set of states (`tb_style_of`, `tb_style_in`),
and kept: drawing a widget each frame looks nothing up. Each update looks
at the themes in use; a theme changed (its generation moved), a theme set
on the GUI or a widget, a widget's class or overrides changed, or the
palette set resolves the styles again and lays the widgets out again, as
padding and fonts change sizes. Only the states a kind draws
(`tb_widget_style_desc::states`) are resolved: a label under the mouse
shares its style with a label at rest.

### What kinds draw

Each kind declares, as data in its class (`tb_widget_class::style`), its
style class, the states its look follows, and its elements: the values it
reads besides the standard ones, each by name and type. The editor and
theme authors read them to know what a kind can be given, and a game's
kinds declare their own the same way; a kind reads its elements by index
(`tb_style_color`, `tb_style_number`, `tb_style_edges`, `tb_style_font`,
`tb_style_image_of`) or by name (`tb_style_find`). An element of a type
other than its declared one is ignored.

| Kind | Class | Its box | Elements |
| --- | --- | --- | --- |
| `frame` | `Frame` | its background and border, when its properties ask; its padding added while it has a background | `shade` (the root's: behind modal widgets) |
| `label` | `Label` | around its text | |
| `button` | `Button` | itself | `default_color`, `default_width` (a dialog's default) |
| `checkbutton`, `radiobutton` | `Checkbutton`, `Radiobutton` | the indicator, selected while ticked or chosen | `mark_color`, `spacing` |
| `entry`, `text`, `spinbox` | `Entry`, `Text`, `Spinbox` | the field | `selection`, `placeholder_color`, `caret_color`; a spin box's `arrow_pressed_color`, `separator_color`, `mark_width` |
| `scale` | `Scale` | the handle, round | `trough_color`, `fill_color`, `spacing` |
| `progressbar` | `Progressbar` | the trough | `fill_color`, `fill_image` |
| `combobox`, its list | `Combobox`, `ComboboxList` | itself, drawn pressed while open; the list, its padding each row's | `mark_width`; `hot_color`, `selection`, `thumb_color` |
| `listbox`, `treeview` | `Listbox`, `Treeview` | itself, its padding each row's | `selection`, `hot_color`, `active_color`, the scroll bar's; a tree's `heading_background`, `heading_text_color`, `separator_color`, `indent`, `mark_width`, and a field's `placeholder_color` and `caret_color` for the item being renamed |
| `table` | `Table` | itself, its padding each cell's | a tree's rows and headings, and a field's elements for the cell being edited; `alternate_color` for every other row where it is striped; `invalid_color`, the ring of a cell whose text was refused |
| `iconview` | `Iconview` | itself, its padding each cell's, its radius a chosen cell's | `selection`, `hot_color`, `active_color`, the scroll bar's |
| `scrollframe`, `scrollbar` | `Scrollframe`, `Scrollbar` | itself | `scrollbar_width`, `scrollbar_inset`, `scrollbar_trough`, `scrollbar_thumb`, `scrollbar_thumb_hot` |
| `menu`, `menubar` | `Menu`, `Menubar` | itself, its padding each item's | `selection`, `underline_width`; a menu's `accelerator_color`, `separator_color`, `mark_width`; a bar's `hot_color` |
| `tooltip` | `Tooltip` | itself | |
| `notebook` | `Notebook` | the page | `tab_background`, `tab_hot_background`, `tab_selected_background`, `tab_text_color`, `tab_selected_text_color`, `tab_line_color`, `tab_line_width`, `tab_padding`; `tab_bar_background` (the strip behind the tabs), `tab_border_width`, `tab_radius`, `tab_inset` (a tab drawn inside its place, as a pill) |
| `separator` | `Separator` | its line, by its background | `thickness` |
| `labelframe` | `Labelframe` | its box, under its title | `label_color`, `label_gap`, `label_inset` |
| `switch` | `Switch` | its track, selected while on | `mark_color` (its knob), `spacing` |
| `segmented` | `Segmented` | its track, its padding each segment's | `selected_background`, `selected_text_color`, `hot_color`, `separator_color`, `inset` |
| `surface` | `Surface` | its border and focus ring alone | |
| `panedwindow` | `Panedwindow` | behind its panes | `sash_width`, `sash_color`, `sash_active_color` |
| `dock` | `Dock` | where no group is docked | `sash_width`, `sash_color`, `sash_active_color`; `preview_color` (where a drag would land), `mark_background`, `mark_color`, `mark_hot_color` (the marks a drag is dropped on) |
| a dock's group | `DockGroup` | behind its panel | a notebook's tab elements; `close_color`, `close_hot_background` (a tab's close mark), `float_border_color` (the band around a floating group) |
| `messagebox` | `Messagebox` | | `frame_padding`, `spacing`, `button_spacing`; its frame is a `Dialog.Frame`, its title a `Title.Label` |
| `image`, `canvas` | `Image`, `Canvas` | behind the image; behind the drawing, when it has a background | |

### Nine-slice backgrounds

A `background_image`, or an element of type image, is a nine-slice panel
(`tb_style_image`): a canvas image cut by four insets in texels, its
corners drawn at their size and its edges and middle stretched, drawn
`inset * scale` units wide so that it keeps its size at any GUI scale,
and tinted (see the [canvas](renderer.md)). `whole_pixels` draws each
texel of a border as a whole number of pixels, for pixel art; `source`
cuts a panel from part of an image, as a sheet of them; `hollow` leaves the
middle out. `tb_gui_paint_nine_slice` draws one from any kind's draw
function; each slice is an image command of the GUI's list, with its
texels in `tb_ui_command::source`.

### Fonts of styles

A style's `font` is a `tb_font_spec`: a role, a weight, whether italic, and
a size, opened from the GUI's catalog. A spec with a weight and no size is
its role's size. A weight of 0 is the GUI's own font, its palette's, at the
palette's size, or at the spec's size when it has one. A widget's font is
its style's at rest, in every state, so text measured is text drawn. A
font a kind or a widget asks for (a label's `font`) is the style's where it
gives nothing: a spec of weight 0 is the style's face, and a size of 0 its
size, so a title can ask for its size alone and take its family from its
theme. `tb_widget_measure_text` measures text in a widget's style;
`tb_gui_measure_text` in the root's. No built-in theme is bold.

### The built-in themes

| Theme | Made by | What |
| --- | --- | --- |
| dark tool | `tb_theme_create_tool(&tb_ui_theme_dark())` | flat fields, buttons, and lists in the palette's colors, sizes, and spacing: what a GUI given a palette and no [look](#looks-and-appearances) is drawn by |
| light tool | `tb_theme_create_light()` | the same of `tb_ui_theme_light()`, its ticks white on the accent |
| game | `tb_theme_create_game(renderer, TB_THEME_GAME_FANTASY)` | beveled bronze buttons, slate panels, and sunk fields as nine-slice images it draws in code and owns; headings and buttons in the heading role's family (Source Sans 3), text in the body role's (Source Serif 4) |
| retro | `tb_theme_create_game(renderer, TB_THEME_GAME_RETRO)` | the same in pixel art, drawn by whole pixels, every text in the pixel role's font |

The tool theme of any palette is `tb_theme_create_tool(&palette)`. A game
theme's images are made on its renderer, so it is destroyed before it.
The studio's `gui` demo switches between all four as it runs
([the gui demo](demo.md#the-gui-demo)).

### Theme files

A theme loads from a JSON file, its classes and values in place of the
theme's, all or nothing (`tb_theme_load`, or `tb_theme_load_file` through
a VFS). The text is strict JSON, read as [layout files](#layout-files)
are, and its errors are theirs.

```json
{
  "format": "badger-theme",
  "version": 1,
  "name": "Bronze",
  "styles": {
    ".": {"text_color": "#eedfb8", "text_color:disabled": "#857867",
          "font": {"role": "body"}},
    "Button": {
      "background_image": {"image": "/Game/UI/button.png", "insets": 8},
      "background_image:hovered": {"image": "/Game/UI/button_hot.png", "insets": 8},
      "padding": [16, 7],
      "border_width": 0,
      "focus_width:focused": 2,
      "font": {"role": "heading"}
    },
    "Primary.Button": {"text_color": "#ffcc4d"}
  }
}
```

| Key | What |
| --- | --- |
| `format` | `"badger-theme"`, `TB_THEME_FILE_FORMAT` |
| `version` | `1`, `TB_THEME_FILE_FORMAT_VERSION`; a newer one is refused |
| `name` | optional text |
| `styles` | style classes by name, each an object of values |

A value's key is its name, then `:` and its states joined by `+`
(`hovered`, `pressed`, `focused`, `disabled`, `focus_visible`, `engaged`,
`selected`); a name alone is the widget at rest. A standard value takes its type; an element's type is
its shape:

| Type | Written |
| --- | --- |
| color | `"#rrggbb"` or `"#rrggbbaa"` |
| number | a number of units |
| edges | a number for every side, `[across, down]`, or `[left, top, right, bottom]` |
| font | `{"role": "ui" \| "body" \| "heading" \| "monospace" \| "pixel", "weight": 400, "italic": false, "size": 18}`; only the role is required; a weight of 0 is the GUI's own font |
| image | `{"image": path, "insets": texels, "source": [x, y, width, height], "scale": 1, "whole_pixels": false, "hollow": false, "tint": color}`; only the path is required |

An image is named by its VFS path, which the theme maps to a canvas image
the game made (`tb_theme_add_image`), so a file names no pixels and a
missing image is an error. Sizes that cannot be negative (`border_width`,
`radius`, `focus_width`, `padding`) are refused when they are.

**Errors.** Loading returns a layout file's results, and its error,
`tb_gui_file_error`: `TB_GUI_FILE_MALFORMED` with a line and a column for
text that is not JSON, and `TB_GUI_FILE_INVALID` for JSON that is not a
theme, with the JSON path of the value at fault
(`$.styles.Button.background:hovered`), its line and column, a reason, and
a message of all of them that names the file. On any error the theme is as
it was.

**Hot reload.** `tb_gui_watch_theme(gui, theme, vfs, path, &options)`
watches a theme's file with the layout files' watches (see [hot
reload](#hot-reload)): each `tb_gui_update` reads it once its interval has
passed, and when its bytes changed loads it again, and the GUI draws by it
from that update. A file that fails leaves the theme as it was, and the
callback is given the error. `tb_gui_unwatch_theme` ends the watch.

**Overrides in layout files.** A widget's `style` is a common property,
saved and loaded with the others. Its overrides are the widget's
`overrides` in a [layout file](#the-format), an object of values written
as a theme's are: `"overrides": {"text_color": "#ffcc4d",
"padding:hovered": [12, 6]}`. An image is written by the path one of the
widget's themes names it by; saving one that no theme names fails, rather
than drop it.

## Navigation

A game's menus are used with a gamepad alone or a keyboard alone, as
Godot's focus navigation and Unreal's UMG navigation are: the arrows and a
gamepad's d-pad move the focus from widget to widget, Accept activates the
one focused, and Back goes back.

```c
/* once: the screen's first widget, and its list going around */
tb_widget_set(play, "default_focus", &(tb_gui_value){TB_GUI_TYPE_BOOL, {.boolean = true}});
tb_widget_set(menu, "focus_wrap", &(tb_gui_value){TB_GUI_TYPE_FLAGS, {.flags = TB_GUI_WRAP_VERTICAL}});
tb_bind(options, TB_GUI_EVENT_BACK, on_back_to_main_menu, game);

/* for each gamepad button pressed, or a direction held, repeated */
tb_gui_feed_navigation(gui, TB_GUI_NAV_DOWN);
```

### Actions

What a player asks is an action, `tb_gui_nav`. The keys become actions by
the GUI's key map; a gamepad's come from the player's `ui` actions
([below](#navigation-by-actions)), or are fed by the game with
`tb_gui_feed_navigation`, and are handled in their order among the window
events fed, in the next update.

| Action | Keys | A gamepad |
| --- | --- | --- |
| `TB_GUI_NAV_UP`, `_DOWN`, `_LEFT`, `_RIGHT` | the arrows | the d-pad, the left stick |
| `TB_GUI_NAV_ACCEPT` | Enter, Space | south: A, Cross |
| `TB_GUI_NAV_BACK` | Escape | east: B, Circle |
| `TB_GUI_NAV_NEXT`, `_PREVIOUS` | Tab, Shift+Tab | |
| `TB_GUI_NAV_TAB_NEXT`, `_TAB_PREVIOUS` | Control+Tab, Control+Shift+Tab, Control+Page Down and Up | the right and left shoulders |
| `TB_GUI_NAV_PAGE_UP`, `_PAGE_DOWN` | Page Up, Page Down, which reach the widgets as keys | the left and right triggers |

The key map is data the game changes, for players who rebind their keys:
`tb_gui_map_key(gui, key, modifiers, action)` maps a key, with exactly
those modifiers held, in place of what it was mapped to, and
`TB_GUI_NAV_NONE` unmaps it; `tb_gui_key_action` reads it;
`tb_gui_clear_key_map` unmaps every key, and `tb_gui_reset_key_map` maps
them as a GUI starts.

An action is first the key it stands for: Up, Down, Left, Right, Enter,
Escape, Tab, Shift+Tab, Control+Tab, or Control+Shift+Tab. It is given to
the widget with the focus, and its ancestors, as a key is; so a slider
steps by a gamepad's d-pad as by the arrows, a button is pressed by A as
by Enter, and a key mapped to Accept is Enter to the kinds. What no kind
uses, the GUI does:

| Action | Done by the GUI |
| --- | --- |
| a direction | the focus moves that way (below) |
| Accept | the widget focused is engaged, when its kind engages and it is not |
| Back | the widget engaged is let go; or else the popup in front is closed; or else `TB_GUI_EVENT_BACK` is sent; or else the modal widget in front is hidden |
| next, previous | the focus moves as Tab moves it, before any kind sees the key |

`TB_GUI_EVENT_BACK` goes to the widget with the focus, or the modal widget
in front, or the root, then up the tree: a menu binds it to go to the
previous menu. A binding that handles an event accepts it with
`tb_gui_accept_event`, as Godot's `accept_event` and Tk's `break`: the
bindings after it, the widget's kind, and its ancestors are not given it,
and a key accepted so is not taken as an action. A message dialog answers
Back as it answers Escape.

With nothing focused, a direction or Accept gives the focus to the widget
marked `default_focus` in the modal widget in front, or in the GUI, and does
no more; when none is marked, it does nothing, so that a game's own keys
stay its own while its interface has no focus.

### Navigation by actions

A game on the [game loop](game-loop.md#input) has an input with the
engine's `ui` actions ([the ui context](input.md#the-ui-context)), and the
GUI navigates by them, as Godot's interface navigates by its `ui_*`
actions:

```c
tb_gui_use_input(gui, &(tb_gui_input_desc){
    .player = tb_input_player_at(tb_game_loop_input(loop), 0)});
```

The GUI binds callbacks to the player's `ui_up`, `ui_down`, `ui_left`,
`ui_right`, `ui_accept`, `ui_back`, `ui_tab_next`, `ui_tab_previous`,
`ui_page_up` and `ui_page_down`, and feeds each as it triggers, as
`tb_gui_feed_navigation` would; the next update handles it. `ui_scroll`, the
right stick, scrolls the widget with the focus, and its ancestors, as the
wheel scrolls the one under the mouse, at most
`TB_GUI_SCROLL_NOTCHES_PER_SECOND` (6) notches a second. `ui_menu` is not the
GUI's: a game opens or closes its pause menu by it.

- **A direction held repeats**, as a key held repeats: after
  `repeat_delay` (0.4 seconds, `TB_GUI_REPEAT_DELAY`), every
  `repeat_interval` (0.1, `TB_GUI_REPEAT_INTERVAL`), counted in the input's
  ticks, so it is the same at any frame rate. Accept, Back and the tabs fire
  once a press.
- **The keyboard and the mouse are not taken twice.** They reach the GUI as
  window events, with their repeats, their modifiers, and their order among
  the text typed, so the GUI takes the actions of the classes of keys in the
  description's `classes` alone: by default, gamepads and touch. An action
  says which classes drove it in a tick (`tb_input_action_status`'s
  `classes`).
- **The keyboard's keys follow the player's bindings.** The key map's Up,
  Down, Left, Right, Enter, Space and Escape without modifiers give way to
  the keyboard keys the player has bound to the actions, read again at every
  update, so that a player who rebinds `ui_down` to S in a Controls menu
  moves down the menus with S. Tab and the keys with modifiers stay as
  mapped.
- **While the input listens for a key to bind** (`tb_input_listen`), the GUI
  takes no key, button or text, so that the key pressed to bind does not
  also press the button focused; the input gives the listened player no
  actions meanwhile.

`tb_gui_use_input(gui, NULL)` stops, unbinding the callbacks and mapping the
keys as before. The input must outlive the GUI's use of it: stop, or
destroy the GUI, before the input.

**Prompts for a hint bar.** `tb_game_loop_action_prompt()` gives the label
and glyph of the key a player presses for an action, of the device the
player used last: "Enter" and `keyboard/enter`, or "Cross" and
`playstation/cross` once a DualSense is used. A hint bar's labels show
them, and change as the player moves from the keyboard to a pad.

### Moving by direction

A direction moves the focus to the focused widget's **neighbour** on that
side, when it names one that takes the focus; or else to the nearest
widget that takes the focus that way, by geometry (`tb_gui_focus_direction`
does the same, now):

- **Candidates.** A widget is a candidate when it lies wholly past the
  focused widget's edge on that side, as Godot has it, within the popup or
  modal widget the focus is in, or the GUI. Hidden and disabled widgets
  are not, nor widgets behind a modal widget; widgets scrolled out of a
  scroll frame's view are, and it scrolls to show them.
- **In line first.** A candidate in line with the focused widget,
  overlapping it across the direction, wins over any that is not, as
  Unreal's swept band does: Down from a narrow button goes to the wide one
  under it, not to a nearer one off to its side.
- **The nearest.** Among those, the nearest wins, by the shortest distance
  between the two rectangles, as Godot measures it; a tie goes to the first
  in the order of the tree.
- **Containers.** A widget with widgets shown inside it, as a notebook has
  its page, is placed by its largest part beside them, its tabs: Down from
  the tabs goes into the page, and Up from the page's top comes back to
  them.

**Neighbours.** `tb_widget_set_focus_neighbor(widget, side, neighbor)` names
the widget the focus goes to from one, on a side, as Godot's
`focus_neighbor_*` and Unreal's explicit navigation: Up, Down, Left, Right,
or Next and Previous, which Tab and Shift+Tab follow. A neighbour hidden,
disabled, or destroyed is passed over, and the geometry decides. Layout
files name them by path, in the properties `focus_up`, `focus_down`,
`focus_left`, `focus_right`, `focus_next`, and `focus_previous`: a path is
looked up from the widget's parent, then from each ancestor up to the
root, the nearest that has it, so `"focus_down": "apply"` finds a sibling
and `"focus_down": "options/video/apply"` a widget anywhere. The last
given wins, by handle or by path; a neighbour given by handle reads, and
is saved, as its path from the root, and as none when it has no path.

**Wrapping.** A container's `focus_wrap` flags, `horizontal` and
`vertical`, keep the focus inside it along an axis: when the nearest
ancestor of the focused widget that wraps along a direction's axis has no
candidate inside it that way, the search goes around, from its far edge,
among its own widgets, as Unreal's `Wrap` rule. A list of a menu wraps so
that Down from its last item comes to its first.

| Property | Type | What |
| --- | --- | --- |
| `default_focus` | bool | the widget a screen or a modal widget gives the focus first |
| `focus_wrap` | flags | `horizontal`, `vertical`: the axes along which navigation goes around inside it |
| `focus_up`, `focus_down`, `focus_left`, `focus_right`, `focus_next`, `focus_previous` | text | its neighbours, by path |

### The default focus, and the focus given back

`tb_widget_focus_default(container)` gives the focus to a screen's first
widget: the first, in the order of the tree, marked `default_focus`, or
else the first that takes the focus. A game calls it when it shows a menu.
`tb_widget_focus()` gives it to one widget, and to one made visible a
moment ago as well: the widgets are placed first when they need to be, so
a conversation's choices are shown and focused in one command.
A modal widget shown gives the focus to its widget marked so, when it has
one; it traps the focus, as every input, inside it, so the arrows and Tab
go around its own widgets only.

When a modal widget or a popup closes, ended, hidden, or destroyed, with
the focus in it or nowhere, the focus goes back to the widget that had it
when it was shown, if that widget still takes it. A modal widget ended
gives it back at once; one destroyed, at the end of the event.

### Engagement

Some kinds use the arrows themselves: a field for its caret, a list for its
items. The widget with the focus is **engaged** when it has the keys of
navigation to itself (`tb_widget_engaged`, and the state
`TB_WIDGET_ENGAGED`). Focus given by the mouse, by Tab, or by
`tb_widget_focus` engages it, as a desktop's controls are used; focus moved
by a direction, or given to a default, does not, as a game's menu is
walked. A kind of `TB_WIDGET_CLASS_ENGAGES` is given none of the keys
mapped to actions while it is not engaged: they move the focus on. Accept
engages it, and so does any other key it uses, or text typed; Back lets
it go, and the focus stays. `tb_widget_engage` engages the widget focused,
or lets it go, by hand.

| Kind | Not engaged | Engaged |
| --- | --- | --- |
| `entry` | the arrows move the focus; Accept or typing engages | Left and Right move the caret; Up and Down move the focus; Back lets go |
| `text` | the arrows move the focus; Accept or typing engages | every arrow moves the caret, and Enter is a line break; Back lets go |
| `spinbox` | the arrows move the focus; Accept or typing engages | Up and Down step, Left and Right move the caret; Back lets go |
| `listbox`, `treeview`, `table`, `iconview` | the arrows move the focus; Accept engages | the arrows move among the items; Enter and Space choose, and Enter activates a table's row and a grid's item; Back lets go |
| `combobox` | the arrows move the focus; Accept opens its list | Up and Down choose the value before or after; open, its list has every key: Accept chooses, Back closes |
| `scale` | the arrows along it step its value; those across it move the focus | the same |
| `radiobutton` | the arrows choose the one before or after in its group, and move the focus there; past its ends they move the focus on | the same |
| `button`, `checkbutton` | Accept presses or toggles; the arrows move the focus | the same |
| `notebook` | on its tabs, Left and Right go from tab to tab; Up and Down move the focus; from anywhere in it, the tab actions go around the tabs, and the focus comes to the tabs | the same |
| a menu, a combo box's list | a popup in front has every key: the arrows move among its items, Accept chooses, Back closes it | |

### The focus shown

The focus is shown once the keyboard or a gamepad navigates, and hidden
once a mouse button is pressed, as CSS's `:focus-visible`:
`tb_gui_focus_visible` says which, and `tb_gui_set_focus_visible` sets it
until the next input. A kind draws its focus ring by the state
`TB_WIDGET_FOCUS_VISIBLE`, not `TB_WIDGET_FOCUSED`, so a button clicked is
not ringed; fields show their caret by `TB_WIDGET_FOCUSED` either way.

## What a tool is built with

A tool is a window of panels around a document: a scene, a hierarchy, an
inspector, a console. The [level designer](demo.md#the-level-designer) is
built as one, and what it found missing is here.

### Timers

A timer is a function a GUI calls from `tb_gui_update()`, before the
widgets are laid out: once after a time (`tb_gui_after()`, Tk's `after`),
or again and again (`tb_gui_every()`). With 0 seconds it is called every
update.

```c
static void load_some(tb_gui *gui, double seconds, void *user)
{
    browser *const shown = user;
    browser_draw_two_thumbnails(shown); /* a little work, each update */
}

shown->loader = tb_gui_every(gui, 0.0, load_some, shown);
/* ... */
tb_gui_timer_cancel(shown->loader);
```

A panel that loads a thumbnail a frame, reads a value again, or moves a
playhead keeps a timer, and its application calls nothing for it every
frame: it feeds the GUI its events and updates it. A timer's function may
make and destroy widgets, and make and cancel timers, its own included;
one made by a function waits for the next update. A repeating timer is
called once an update at most, so a long frame is not followed by a burst.
Timers are the primitive layer of work done over time; [animation](#animation)
is the productivity layer for a property that moves. A GUI at rest with
timers running allocates nothing.

### Over a surface

A tool paints over its scene and lays widgets out over it. Both are the
[surface](#surfaces)'s.

```c
static void paint_over(tb_widget surface, tb_gui_paint *paint, void *user)
{
    tool *const made = user;
    tb_vec2 at = {0};

    /* an outline where the chosen thing is in the picture */
    if (tb_surface_place(surface, &made->camera, made->chosen, &at))
    {
        tb_gui_paint_circle(paint, at, 6.0f, made->accent);
    }
}

tb_widget view = tb_surface(panes, &(tb_surface_desc){.draw = paint_over, .user = made});

/* a gizmo in the scene's top right corner; the rest is the scene's */
tb_widget over = tb_surface_overlay(view);
tb_widget gizmo = tb_canvas_widget(over, &(tb_canvas_widget_desc){.width = 84, .height = 84});
tb_grid(gizmo, &(tb_grid_options){.column = 1, .sticky = TB_STICKY_N | TB_STICKY_E});
tb_grid_column_configure(over, 0, &(tb_grid_track){.weight = 1.0f});
tb_grid_row_configure(over, 1, &(tb_grid_track){.weight = 1.0f});
```

- **The primitive layer** is a function that paints
  (`tb_surface_desc::draw`, `tb_surface_set_draw()`): it is called each
  update with the [paint functions](#images-and-canvases), clipped to the
  surface, over the scene and under the surface's border. What it paints
  takes no mouse: the surface does, and its bindings decide what a press
  on a handle means. `tb_surface_place()` says where a point of the scene
  is in the GUI, the inverse of `tb_surface_point()` and `tb_camera_ray()`;
  it is false for a point behind the camera.
- **The productivity layer** is `tb_surface_overlay()`: a frame that fills
  the surface, a little in from its edges, seen through by the eye and by
  the mouse. A widget in it takes the mouse, and everywhere else the
  surface under it does: presses, the wheel, and what is dropped. An empty
  row and column given a weight keep its widgets in the corners.

### The keyboard in a tool

- **A menu's plain accelerators reach a tool's panels.** A list, a tree, a
  table, an icon grid, a scale, a canvas and a surface take the focus on a
  click and are not typed in (`TB_WIDGET_CLASS_NOT_TYPED`), so a key
  without Control, Alt or Command that they do not use is a
  [menu's accelerator](#menus): "Del" deletes and "F" frames with the
  focus in the scene or the hierarchy. A field being typed in keeps such
  keys, and so do a tree and a table while an item or a cell is edited in
  place. A kind of a game's own that takes the focus on a click keeps them
  too, unless it says it is not typed in.
- **Tab is offered to the focus's own bindings first.** A function bound
  to a field's keys that uses Tab (`tb_gui_accept_event()`) keeps the
  focus, as a command line completes a word with it; one that does not
  use it lets Tab move the focus as ever. The widget's kind and its
  ancestors are not asked.
- **A menu item is renamed** with `tb_menu_set_item_label()`, as "Undo"
  names the step it would take back ("Undo Move Crate"), and
  `tb_menu_item_label()` reads it.
- **A table's chosen rows are copied** by Control+C, and by
  `tb_table_view_copy_rows()`: a line for each row, in the order shown, its
  cells between tabs.
- **A tree takes an item at its end at once.** An item inserted after the
  last child (`SIZE_MAX`) is linked to it without a walk along its
  siblings, so a tree of ten thousand filled an item at a time is filled
  in time along its length.

## Performance

A GUI in a game shares a frame of 16.7 ms with the game, and a tool's
window holds thousands of rows. Three things keep an update's cost that of
what changed and what is seen, not of what exists:

- **Layout is kept.** A widget is measured and placed when it changed, or a
  widget in it did, or the widget around it gave it another rectangle.
  A label given other text costs the label and its ancestors' grids, and
  every other widget stays where it is. A change that can move any widget
  (a scale, a view, a theme, a style) lays them all out. The GUI knows of
  properties, cells, tracks, and widgets made, shown and destroyed; a kind
  of a game's own whose size depends on anything else says so with
  `tb_widget_request_layout()`.
- **Scrolling moves.** The widgets of a scroll frame are moved by whole
  pixels, not measured or arranged again.
- **Text is measured once** for its font, its size, the scale and the width
  it wraps at, and found again at each paint.
- **Only what is seen is drawn.** A widget outside its ancestors' clips
  builds no command. A list's, a tree's and a menu's items are data, not
  widgets, and only the rows in view are drawn, so a list of a hundred
  thousand items costs what its window does.

`tb_gui_stats_of()` says what the last update cost: its time on the
calling thread (`update_nanoseconds`), the part of it that built the
commands (`paint_nanoseconds`), the commands built, and the allocations
made (`allocations`). **A GUI at rest allocates nothing**, and neither does
the mouse over widgets it has been over; a widget's style in a state it
was never in is worked out, and kept, the first time.

**The budgets**, for a GUI in a game at 60 frames a second, are the CPU
time of one `tb_gui_update()`: a basic HUD in 0.25 ms, a complex one in
1 ms, an editor's window in 2 ms, and no frame of ordinary use over 5 ms.
`tb_bench gui` ([benchmarks](benchmarks.md)) times an update over the
scenes below and prints its frames in percentiles. On the reference
machine (an Intel Core i9-14900HX, the release build with MSVC, 1920 by
1080 at a scale of 1):

| Scene | Widgets | Middle frame | 99 frames of 100 within |
| --- | --- | --- | --- |
| A basic HUD: two meters, their numbers, an objective, a hot bar | 15 | 0.003 ms | 0.004 ms |
| A complex HUD: the same with ten cooldowns, a minimap, objectives, notices and counters | 71 | 0.014 ms | 0.02 ms |
| An editor in use: menus, tools, a tree of 2,000 items, an inspector, a log of 5,000 lines | 150 | 0.04 ms | 0.06 ms |
| The same editor, another size every frame | 150 | 0.05 ms | 0.12 ms |
| The level designer's window, every panel docked, at rest | 159 | 0.04 ms | 0.06 ms |
| The same in use: the mouse crossing it, another actor chosen three times a second, the timeline's time moving | 192 | 0.06 ms | 0.18 ms |
| The same with 10,000 actors in its hierarchy, at rest | 159 | 0.05 ms | 0.06 ms |
| The same with 10,000 actors, in use | 192 | 0.07 ms | 0.21 ms |
| 1,000 buttons in view | 1,001 | 0.18 ms | 0.34 ms |
| 1,000 labels in view | 1,001 | 0.24 ms | 0.4 ms |
| 10,000 widgets in a scroll frame, at rest | 10,002 | 0.27 ms | 0.45 ms |
| The same, scrolled every frame | 10,002 | 0.8 ms | 1.1 ms |
| A list of 100,000 items, scrolled every frame | 2 | 0.05 ms | 0.06 ms |
| A table of 100,000 rows over a data source, scrolled every frame | 2 | 0.05 ms | 0.07 ms |
| A tree of 10,000 items, scrolled every frame | 2 | 0.007 ms | 0.009 ms |
| 100 labels given other text every frame | 101 | 0.03 ms | 0.05 ms |
| A text box of 5,000 lines of code in colors, at rest | 2 | 0.18 ms | 0.25 ms |
| The same, scrolled every frame | 2 | 0.19 ms | 0.28 ms |
| The same, a character typed in its middle every frame | 2 | 0.38 ms | 0.51 ms |
| A game's HUD in play: the [RPG interface demo](demo.md#the-rpg-interface)'s own, every screen of it built | 235 | 0.04 ms | 0.06 ms |
| The same game's inventory, an item dragged across it | 231 | 0.06 ms | 0.07 ms |

No frame of any scene took 1.5 ms. A widget made, drawn and destroyed
costs under two microseconds, and a table of 100,000 rows is sorted by a
column, through its source's compare, in 9 ms. The numbers are what one
machine measured, and no test depends on them: the tests check what makes
them so (`gui_performance_test.c`).

A text box of 5,000 lines was about 15 ms a frame before it kept its rows: it
laid its whole text out each time it was drawn. What its rows in view still
cost, laid out each frame for their colors, is in #659.

## Accessibility

An interface is used by people who do not see it, by tests, and by tools
that read a window out. For them the GUI says what each widget is, in
words. This is the primitive layer of accessibility: the GUI itself calls
no accessibility API of an operating system (decision 0032), and a bridge
to one (UI Automation, AT-SPI, NSAccessibility) is a platform interface to
be written over what is here.

**It is worked by the keyboard alone.** Tab and the arrows reach every
widget, a gamepad's actions do the same, menus open by Alt and fire by
their accelerators, text is undone, and the widget the focus rests on
shows its tooltip ([navigation](#navigation), [menus](#menus)).

**Every widget has a role**, `tb_gui_role`: a button, a check box, a text
field, a slider, a list, a tree, a tab list, a menu, a dialog and the rest.
A kind declares its own in its table (`tb_widget_class::role`), and a
widget is given another with `tb_widget_set_role()`, as the frame that is
a tool bar is.

**Every widget is described**: `tb_widget_accessible()` fills a
`tb_accessible` with its role, its rectangle, and three texts.

| Text | Where it comes from |
| --- | --- |
| `name` | the name it was given (`tb_widget_set_accessible_name()`: a button that shows only a picture); or its own text; or, for a field, a spin box and a combo box, whose text is what they hold, the label made just before it in the same row of its grid, as forms are written |
| `value` | what it holds: a field's text, a slider's number, a combo box's choice. A field that shows marks in place of its text, a password's, says nothing |
| `description` | its tooltip's text |

Its `states` say whether it is disabled, focused, focusable, checked,
expanded or collapsed, and read only. They are read from its properties
by their names (`selected`, `open`, `value`, `read_only`), so a kind of a
game's own that names its properties as the engine's do is described with
no code of its own.

**A window is read out** by `tb_gui_accessible_walk()`: every widget
shown, each before the widgets in it, in the order they are drawn. Hidden
widgets are left out; a tooltip is its widget's description, not a widget
of the window; and with a modal widget shown, only it and what is in it
are described, as only they take input. `tb_gui_stats::focus` is where the
focus is.

**Not done:** the bridges to the operating systems; the items of lists,
trees, menus and tables, which are data and not widgets; and notices of
what changed, for a screen reader to speak.

## Drawing and ownership

`tb_gui_update` builds the frame's draw commands, `tb_ui_command`s in
units, on canvas layer `tb_gui_options::layer` (50), the modal widgets'
above it, and the popups' above those; `tb_gui_commands` returns them, for tests, and `tb_gui_draw`
hands them to a renderer's canvas. What changes after an update is drawn
after the next.

The caller owns the GUI, its theme's fonts, the catalog, and the VFS of
each file watched, which outlive it. The GUI owns its widgets, their text,
its variables, and the fonts it opened from the catalog;
`tb_gui_forget_fonts` tells the renderer's canvas to forget those
before `tb_gui_destroy` closes them. A kind's table, and its properties'
names, outlive every widget of it.

## Memory

A GUI takes an allocator when it is made, `tb_gui_options::allocator`, as
every module that owns memory does ([memory](memory.md#choosing-the-allocator-of-one-object)).
With none it is the engine's heap, and costs what it did before it could
take one.

```c
const tb_allocator in_menus = tb_arena_allocator(menus_arena);
tb_gui *const gui = tb_gui_create(&(tb_gui_options){.allocator = &in_menus});
```

- **Everything the GUI allocates for itself comes from it**, and goes back
  to it by `tb_gui_destroy`: the GUI, its widgets and each kind's data,
  their text, grids, bindings and styles, its variables, timers and
  animations, its default theme, the fonts it opens from its catalog, its
  draw commands, the text of its own clipboard, and what a layout, a
  workspace or a file dialog allocates while it works.
- **What a GUI makes takes its GUI's allocator**: a widget, a variable, a
  timer, an animation. None is given one of its own.
- **It is called on the thread that uses the GUI**, in any call that makes,
  changes or destroys something, and in `tb_gui_update`. An allocator of a
  GUI need not be thread-safe.
- **A block of the GUI's own is asked for at an alignment of 16 bytes**, 16
  bytes larger than what it holds: the GUI keeps a block's size before it,
  because an allocator is told the size of every block it releases. What
  another module allocates for the GUI (a font it opens, a stream it reads
  or writes) is asked for as that module asks. A GUI on the heap
  keeps no such size.

What is not from it, and why:

| Memory | Where it is from |
| --- | --- |
| The arena of a frame's text, kept from frame to frame | The heap: an arena's chunks are |
| The arena a layout, a theme or a workspace file is parsed in | The heap, released when the file is read |
| A theme the application made (`tb_theme_create`), a table model (`tb_table_model_create`) | The heap: they are the application's, and outlive a GUI |
| The path `tb_dock_workspace_path` gives | The allocator that call is given |
| Text a clipboard's read function returns | The heap, by that function's contract; the GUI copies it and releases it |
| What the renderer keeps for the images and text drawn | The renderer's |

`gui_allocator` tests a GUI of every registered kind, filled, worked by the
mouse and the keys and run for a while, on an allocator that counts: every
block comes back with the size it was given, and the heap gives one block,
the frame's arena. Every other test of the GUI runs on such an allocator
too, which its fixture checks when a case ends.

## Threading

A GUI and its widgets are externally synchronized: one thread uses them at
a time, as with `ui`. `tb_gui_draw` and `tb_gui_forget_fonts` run on the
thread that renders. GUIs are independent of one another.

## Not done yet

- A table's columns moved by dragging their headings, columns that stay
  in place as the rest scroll, and a tree, an icon grid or a table that
  scrolls by itself while something is dragged near its edge (#629).
- Several items of a tree dragged at once, and a tree's items dragged into
  another tree (#629).
- A combo box typed in (Tk's editable `ttk.Combobox`), and a spin box of
  a list of values.
- Menus', lists', and trees' items in layout files, which have no type
  for a list yet, nor for an image or a draw callback; a notebook as
  large as its largest page, rather than its chosen one (#337).
- A slider's value written scaled, as a volume of 0 to 1 shown as a
  percentage.
- A theme saved to a file, and a widget's own theme (`tb_widget_set_style_theme`)
  in layout files; a theme's images loaded from their paths by the engine,
  which has no image decoder at run time yet.
- Files watched by the system's own notices of change, rather than read
  every interval.
- A file dialog's places for a home directory and the drives, dates in
  local time, and several files opened at once (#658).
- A text box's tab characters, a ground behind a line or a match, and a
  focus given to a widget made in the same update (#659).
- The tab actions given to a screen's notebook wherever the focus is on
  the screen, not only inside the notebook (#651); a scene of the studio's
  kit given the loop's input player, so that its GUI follows the `ui`
  actions as a player rebinds them (#652).
- A game's screens declared in layout files where they use kinds and
  callbacks of the game's own, a stack split by a number asked for, and a
  message dialog's buttons styled apart from an application's others
  (#653).
- A dock's floating group detached into a window of the operating system
  (#632); a dock's panels declared in a layout file, tabs that do not fit
  their strip scrolled, and panels rearranged by the keys alone (#633).
- An application's Undo reached by Control+Z while a field has the focus,
  a vector field without spin arrows for a narrow inspector, and an
  outline of a thing in a surface's scene drawn by the renderer (#661).

## Examples

These programs show the GUI at work, one of each of its uses:

- **A program's screens, from layout files.** [The studio's](demo.md)
  home, pause, and options screens are JSON files, read through a VFS and
  loaded again as they are saved, their buttons connected to commands by
  name, and their options bound to the engine's settings by variables
  that hold their changes until applied, with Apply, Revert, Defaults, and
  a message dialog when Back would lose changes. They are laid out at
  1920 by 1080 units in the viewport of the studio's display policy, drawn
  by the look the player chose with a theme file of sizes and fonts over
  it, and walked by the keyboard and a gamepad's actions alone.
- **A game engine's editor, in miniature.** The studio's
  [`level_designer`](demo.md#the-level-designer) demo is one: a menu bar,
  a tool bar and a status bar around a [dock](#docks-and-workspaces) of a
  scene with handles painted [over it](#over-a-surface), a hierarchy, an
  [inspector](#the-inspector), an asset browser, a console, a timeline and
  a profiler, arranged by dragging their tabs and kept between runs; every
  edit a step of a [history](collections.md#history); and every kind of widget in a
  gallery, in each look and appearance. Its interface is built by
  functions that take a GUI, and tested without a window.
- **A game's interface.** The studio's
  [`rpg_ui`](demo.md#the-rpg-interface) demo is a small RPG's: menus,
  settings and saves, a heads-up display over the game, an inventory with
  drag and drop, a skill tree, a journal and a conversation, on a design
  of 1920 by 1080 fitted to any frame, by mouse, keyboard or gamepad. Its
  game is kept apart from its screens, which are built in any GUI, so its
  tests drive them without a window.
- **A tool, from code.** The studio's [`gui_fonts`](demo.md#the-gui-demo)
  demo is a font browser written in C as a Tkinter tool is written: a
  paned window of a tree view and a pane of an entry, a canvas widget, and
  a grid of labels, in the dark tool theme.

## Tests

`tests/gui/` drives the GUI with window events made by hand, and kinds of
boxes of chosen sizes: handles that go stale and are never reused, the tree,
kinds registered and their properties of every type, the grid after Tk's own
tests (sizes, weights, anchors, minimum sizes and pads, uniform groups,
spans, sticky edges, padding, shrinking and clipping, edges on whole pixels
at scales from 1 to 2, nesting, and layout only when something changed), the
mouse entering and leaving, presses held, clicks and double clicks, clipping
and hidden and disabled widgets, buttons' commands, Tab's focus, keys and the
wheel given up the tree, modal widgets, cursors, bindings, and widgets
destroyed from inside callbacks; scroll frames laid out, clipped, found
through their offsets, and scrolled by the wheel, their bars, and `see`;
popups placed, closed by presses and Escape, and given keys; tooltips;
lists in each selection mode, and long ones drawing only what is seen;
menus by the mouse and the keyboard; trees by the mouse and the keyboard,
with headings resized; notebooks' tabs; paned windows' shares and sashes;
message dialogs answered every way; images fitted; canvases drawn by their
callbacks; navigation by the arrows and by actions fed, in grids regular
and not, with neighbours, wrapping, each kind's engagement, Accept and
Back, modal widgets that trap the focus and give it back, scroll frames
that follow it, the focus shown and hidden, and keys rebound; viewports of
each aspect and scale mode, the bars beside them, and text measured
at the display's pixels; and the commands each widget draws, drawn on the null
backend's canvas. Variables are read and set across their types, their
observers run in updates, and they follow settings and are followed by
them, with the settings' checks; each kind that edits values is driven by
the mouse and the keys, its variable kept in step with its twin's, its
`CHANGED` events and commands counted, its properties set to what they
read, and its size measured at scales 1, 1.5, and 2.
`gui_file_test.c`, `gui_names_test.c`, and `gui_watch_test.c` cover layout
files: a file of every part saved back byte for byte, every type of
property written and read again, every kind that edits values saved and
loaded again, defaults left out, each error's path, line, and reason,
thousands of damaged files that must neither crash nor leave a widget
behind, paths, commands and variables by name, and a file in a VFS of
memory changed, broken, removed, and mended under a watch.
`gui_deferred_test.c` covers what an options menu needs: variables bound
deferred, applied, reverted, and set to their defaults, their values
checked as their settings check them and their settings' changes followed
while they hold nothing; the same declared by a layout file; a notebook's
tabs saved and loaded; text drawn in a font of the caller's; and the shade
of a modal dialog over a letterboxed frame.
`gui_text_box_test.c` covers a text box in an editor: text found forward,
backward and by the word; lines and columns; the rows in view and the lines
they are of, wrapped and scrolled; a highlighter's ranges drawn in their
colors and asked for the rows in view alone; a range replaced as one step;
Tab and Enter typed as an editor types them; the space bar typing a space
and no more; a selection kept in sight; a text of 5,000 lines drawn by its
rows in view with nothing allocated at rest; and rows mended by 120 edits
of every sort that are the rows of the same text laid out fresh.
`gui_files_test.c` covers calls made later, patterns, and the file browser
and dialogs over a directory of the test's own: listed, filtered and
sorted; gone into and out of; the two views in step; entries renamed on the
disk and refused; 10,000 entries read over many updates; and dialogs that
open, save with an extension and a question, and choose a folder.
`gui_dock_test.c` and `gui_dock_file_test.c` cover docks: panels placed by
the program on each side, among tabs and floating, and what cannot be
placed refused; a tab dropped by the mouse on each mark, among tabs, and on
none; a whole group dragged by its strip; a drag given up by Escape;
floating groups moved, resized by each edge and corner, raised and docked
again; sashes dragged, with each side's least kept; panels closed and
shown where they were, removed, and destroyed; the keys around a group's
tabs; a dock drawn in every look, at rest allocating nothing; and
workspaces: the format's text pinned, an arrangement saved and loaded back
the same, a file that names panels the dock lacks and lacks panels it has,
every fault of the format refused with its path and its reason, thousands
of damaged files that neither crash nor change the dock, a file through a
VFS, the default gone back to, and a workspace kept in a file from one run
to the next.
`gui_controls_test.c`, `gui_drag_test.c`, and `gui_looks_test.c` cover the
kinds of an application's windows (what they measure, the mouse and the
keys on them, their variables, a surface's points), a drag carried,
dropped up the tree, begun by a source, and ended every way, and the looks:
the registry, each look light and dark with text that reads on its ground,
widgets restyled as it changes, and a look registered by a game.
`gui_accessible_test.c` covers what a widget is to those who cannot see
it: a name of its own for every role, a role for every kind of the
engine's, a form whose fields are named by their labels and hold their
values and states, a password that says nothing of what it holds, names
and roles given by function and by property and cut at a character's
edge, and a window walked as it is drawn, a dialog alone when one is
shown.
`gui_paint_test.c` covers what an editor of an application's own paints:
circles, polylines and curves left out when they cannot be seen, a curve
of more lines at more pixels a unit, a view that places and sizes
rectangles, corners, lines, circles and text and stays clipped to its
widget, and a view's points and its zoom about one.
`gui_inspect_test.c` covers a tool's panel of properties: expanders folded
by the mouse, the keys and the program; vector fields read, set and
stepped; colors to hue, saturation and value and back, and to text and
back; a picker dragged in its square and its bars and typed in, with its
variable; a color button that opens one; an inspector's rows of each kind
under headings, an object read as it changes and written as the user
edits, numbers kept within their ranges and refused values put back,
edits taken back through a history that outlives the inspector, a
widget's own properties shown and edited, and nothing allocated at rest.
`gui_keyboard_test.c` covers the keyboard alone: typing taken back a
word at a time and made again, pastes, cuts and erasures as steps, text
put back validated and set in its variable, the steps a field keeps;
accelerators read from every form of their text and refused when they
name no key; a menu bar's items chosen by their keys, in cascades, never
when disabled, hidden, turned off, or behind a modal widget; a field
being typed in keeping the keys of typing; Alt alone and with a mnemonic,
and not as part of a chord; and the focus showing a widget's tooltip.
`gui_animate_test.c` covers animation: a widget and what is in it drawn
moved, sized and faded with its place and its neighbor untouched, still
clipped by what it is in, and found by the mouse where it is drawn; a
property animated to its end over its time, as far along at 30, 60 and
144 frames a second; delays, sequences, repeats there and back,
replacement, stopping, and widgets destroyed on the way; every curve from
0 to 1; screens that give way to one another in each way, with the focus;
and styles whose colors ease to the next state and back from half way.
`gui_table_test.c`, `gui_iconview_test.c`, and `gui_treeview_edit_test.c`
cover the kinds over data sources and the tree's editing: a table of a
hundred thousand rows that asks its source for the cells in view and
allocates nothing; headings that sort one way and the other, by the
source's order or by text, with equal rows left in place; filters by text
and by a function; rows chosen by where they are shown, and kept chosen
through a sort and a filter; a cell edited by F2 and a double click, taken,
refused with a reason, and given up; the mouse in the field; columns
resized; scrolling both ways; a model whose tables follow it; an icon
grid's cells wrapping, its arrows in both directions, an item dragged out,
and pictures fitted and tinted; and a tree's items moved by a program and
by dragging, into, before and after other items, refused by the command or
by the tree itself, renamed with a command that may refuse, and drawn in
colors of their own.
`gui_performance_test.c` covers what keeps an update fast, by what the GUI
does and never by a clock: a change measures the widget it touches and no
other; scrolling moves widgets without measuring them; widgets changed a
piece at a time, three hundred ways, are where a layout of the whole tree
puts them; a list of a hundred thousand items and a scroll frame of ten
thousand widgets draw what is seen; a GUI at rest, and the mouse over it,
allocate nothing; and widgets made and destroyed, or changed for
thousands of frames, leave memory as it was.
`gui_style_test.c`, `gui_theme_file_test.c`, and `canvas_slice_test.c`
cover styles: resolved along their classes' chains, by the ranks of their
states, from overrides and the themes of subtrees, and resolved again only
when what they come from changes; theme files of every type of value,
refused with their paths, damaged, read through a VFS, and loaded again as
they change; overrides saved in layout files and loaded back the same; and
nine-slice panels cut on whole pixels at scales 1, 1.5, and 2. The forms
and containers are drawn on WARP and matched with golden images in the
default theme, and the forms in the light, game, and retro themes
(`gui_look_frame_test.c`); the default's were taken before styles, and
still match. The studio's
`gui` demo shows a form by eye, and its `gui_tool` demo an editor's shape
([developer demos](demo.md#the-developer-demos)), and the tests draw it on WARP at two scales.
