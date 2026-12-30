/* The tool themes: every kind's style from a palette's colors, sizes, and
 * spacing (tb_ui_theme), flat, as the immediate-mode interface draws. Of
 * the dark palette it is the GUI's look by default, and of the light one
 * the light theme. */
#include "gui_style.h"

#include "badger/assert.h"

/* A dialog's title, in ems of the palette's size. */
#define TB_THEME_TITLE_EMS 1.25f
/* How much thicker than an edge marks and arrows are drawn. */
#define TB_THEME_MARK_EDGES 1.5f
/* How much thicker than an edge a check in a menu is drawn. */
#define TB_THEME_MENU_MARK_EDGES 2.0f
/* A tooltip's padding across, in parts of a field's. */
#define TB_THEME_TOOLTIP_ACROSS 0.75f
/* A heading's and a caption's sizes, in ems of the palette's size. */
#define TB_THEME_HEADING_EMS 1.6f
#define TB_THEME_CAPTION_EMS 0.82f
/* How much darker the accent is held down than at rest. */
#define TB_THEME_ACCENT_PRESSED 0.85f
/* How much of what is under it the preview of a dock's drag hides. */
#define TB_THEME_DOCK_PREVIEW 0.28f
/* A window is light when its ground is brighter than this. */
#define TB_THEME_LIGHT_GROUND 0.5f

/* Each value is set by the engine's own names, which never fail. */
static void tb_theme_color(tb_theme *theme, const char *style_class, const char *name,
                           uint32_t states, tb_vec4 color)
{
    const bool set = tb_theme_set_color(theme, style_class, name, states, color);
    TB_ASSERT(set);
    (void)set;
}

static void tb_theme_number(tb_theme *theme, const char *style_class, const char *name,
                            uint32_t states, float number)
{
    const bool set = tb_theme_set_number(theme, style_class, name, states, number);
    TB_ASSERT(set);
    (void)set;
}

static void tb_theme_edges(tb_theme *theme, const char *style_class, const char *name,
                           tb_gui_edges edges)
{
    const bool set = tb_theme_set_edges(theme, style_class, name, 0, edges);
    TB_ASSERT(set);
    (void)set;
}

/* A box: its fill, and its border of the palette's. */
static void tb_theme_box(tb_theme *theme, const tb_ui_theme *palette, const char *style_class,
                         tb_vec4 background, float radius)
{
    tb_theme_color(theme, style_class, "background", 0, background);
    tb_theme_color(theme, style_class, "border_color", 0, palette->colors[TB_UI_COLOR_BORDER]);
    tb_theme_number(theme, style_class, "border_width", 0, palette->border);
    tb_theme_number(theme, style_class, "radius", 0, radius);
}

/* The ring drawn with the focus: the accent, twice an edge. Fields ring
 * whenever they have the focus; what is clicked rings only while the
 * keyboard or a gamepad moved the focus last (TB_WIDGET_FOCUS_VISIBLE). */
static void tb_theme_focus_ring(tb_theme *theme, const tb_ui_theme *palette,
                                const char *style_class, uint32_t states)
{
    tb_theme_number(theme, style_class, "focus_width", states, 2.0f * palette->border);
}

static tb_gui_edges tb_theme_padding(tb_vec2 padding)
{
    return TB_LITERAL(tb_gui_edges){padding.x, padding.y, padding.x, padding.y};
}

/* A row of a list: its text inset across, half the padding above and
 * below. */
static tb_gui_edges tb_theme_row_padding(const tb_ui_theme *palette)
{
    const tb_vec2 padding = palette->frame_padding;
    return TB_LITERAL(tb_gui_edges){padding.x, padding.y * 0.5f, padding.x, padding.y * 0.5f};
}

static void tb_theme_fill_root(tb_theme *theme, const tb_ui_theme *palette)
{
    const tb_vec4 *const colors = palette->colors;
    const char *const root = TB_STYLE_ROOT_CLASS;

    tb_theme_color(theme, root, "text_color", 0, colors[TB_UI_COLOR_TEXT]);
    tb_theme_color(theme, root, "text_color", TB_WIDGET_DISABLED, colors[TB_UI_COLOR_TEXT_DIM]);
    tb_theme_color(theme, root, "focus_color", 0, colors[TB_UI_COLOR_ACCENT]);
    tb_theme_color(theme, root, "shade", 0, colors[TB_UI_COLOR_SHADOW]);
    tb_theme_color(theme, root, "selection", 0, colors[TB_UI_COLOR_SELECTION]);
    tb_theme_color(theme, root, "hot_color", 0, colors[TB_UI_COLOR_HEADER_HOT]);
    tb_theme_color(theme, root, "active_color", 0, colors[TB_UI_COLOR_ACCENT]);
    tb_theme_color(theme, root, "placeholder_color", 0, colors[TB_UI_COLOR_TEXT_DIM]);
    tb_theme_color(theme, root, "caret_color", 0, colors[TB_UI_COLOR_TEXT]);
    tb_theme_number(theme, root, "mark_width", 0, palette->border * TB_THEME_MARK_EDGES);
    tb_theme_number(theme, root, "underline_width", 0, palette->border);
    tb_theme_number(theme, root, "scrollbar_width", 0, palette->scrollbar_width);
    tb_theme_number(theme, root, "scrollbar_inset", 0, 2.0f * palette->border);
    tb_theme_color(theme, root, "scrollbar_trough", 0, colors[TB_UI_COLOR_SCROLLBAR]);
    tb_theme_color(theme, root, "scrollbar_thumb", 0, colors[TB_UI_COLOR_SCROLLBAR_GRAB]);
    tb_theme_color(theme, root, "scrollbar_thumb_hot", 0, colors[TB_UI_COLOR_SCROLLBAR_GRAB_HOT]);
}

static void tb_theme_fill_buttons(tb_theme *theme, const tb_ui_theme *palette)
{
    const tb_vec4 *const colors = palette->colors;
    const uint32_t held = TB_WIDGET_HOVERED | TB_WIDGET_PRESSED;

    tb_theme_box(theme, palette, "Button", colors[TB_UI_COLOR_BUTTON], palette->frame_rounding);
    tb_theme_color(theme, "Button", "background", TB_WIDGET_HOVERED,
                   colors[TB_UI_COLOR_BUTTON_HOT]);
    tb_theme_color(theme, "Button", "background", TB_WIDGET_PRESSED,
                   colors[TB_UI_COLOR_BUTTON_HOT]);
    tb_theme_color(theme, "Button", "background", held, colors[TB_UI_COLOR_BUTTON_ACTIVE]);
    tb_theme_edges(theme, "Button", "padding", tb_theme_padding(palette->frame_padding));
    tb_theme_focus_ring(theme, palette, "Button", TB_WIDGET_FOCUS_VISIBLE);
    tb_theme_color(theme, "Button", "default_color", 0, colors[TB_UI_COLOR_ACCENT]);
    tb_theme_number(theme, "Button", "default_width", 0, palette->border);

    /* A combo box is a button that stays pressed while its list is open. */
    tb_theme_box(theme, palette, "Combobox", colors[TB_UI_COLOR_BUTTON], palette->frame_rounding);
    tb_theme_color(theme, "Combobox", "background", TB_WIDGET_HOVERED,
                   colors[TB_UI_COLOR_BUTTON_HOT]);
    tb_theme_color(theme, "Combobox", "background", TB_WIDGET_PRESSED,
                   colors[TB_UI_COLOR_BUTTON_ACTIVE]);
    tb_theme_edges(theme, "Combobox", "padding", tb_theme_padding(palette->frame_padding));
    tb_theme_focus_ring(theme, palette, "Combobox", TB_WIDGET_FOCUS_VISIBLE);
    tb_theme_box(theme, palette, "ComboboxList", colors[TB_UI_COLOR_POPUP],
                 palette->frame_rounding);
    tb_theme_edges(theme, "ComboboxList", "padding", tb_theme_row_padding(palette));
    tb_theme_color(theme, "ComboboxList", "thumb_color", 0, colors[TB_UI_COLOR_SCROLLBAR_GRAB]);
}

static void tb_theme_fill_choices(tb_theme *theme, const tb_ui_theme *palette)
{
    const tb_vec4 *const colors = palette->colors;
    const uint32_t held = TB_WIDGET_HOVERED | TB_WIDGET_PRESSED;
    const uint32_t chosen_off = TB_WIDGET_SELECTED | TB_WIDGET_DISABLED;
    const char *const kinds[] = {"Checkbutton", "Radiobutton"};

    for (size_t index = 0; index < sizeof(kinds) / sizeof(kinds[0]); index++)
    {
        tb_theme_box(theme, palette, kinds[index], colors[TB_UI_COLOR_FRAME],
                     palette->frame_rounding);
        tb_theme_color(theme, kinds[index], "background", TB_WIDGET_HOVERED,
                       colors[TB_UI_COLOR_FRAME_HOT]);
        tb_theme_color(theme, kinds[index], "background", held, colors[TB_UI_COLOR_FRAME_ACTIVE]);
        tb_theme_focus_ring(theme, palette, kinds[index], TB_WIDGET_FOCUS_VISIBLE);
        tb_theme_number(theme, kinds[index], "spacing", 0, palette->frame_padding.x);
    }
    /* A check button ticked is filled with the accent, border and all. */
    tb_theme_color(theme, "Checkbutton", "background", TB_WIDGET_SELECTED,
                   colors[TB_UI_COLOR_ACCENT]);
    tb_theme_color(theme, "Checkbutton", "border_color", TB_WIDGET_SELECTED,
                   colors[TB_UI_COLOR_ACCENT]);
    tb_theme_color(theme, "Checkbutton", "background", chosen_off, colors[TB_UI_COLOR_FRAME]);
    tb_theme_color(theme, "Checkbutton", "border_color", chosen_off, colors[TB_UI_COLOR_FRAME]);
    tb_theme_color(theme, "Checkbutton", "mark_color", 0, colors[TB_UI_COLOR_TEXT]);
    tb_theme_color(theme, "Checkbutton", "mark_color", TB_WIDGET_DISABLED,
                   colors[TB_UI_COLOR_TEXT_DIM]);
    tb_theme_color(theme, "Radiobutton", "mark_color", 0, colors[TB_UI_COLOR_ACCENT]);
    tb_theme_color(theme, "Radiobutton", "mark_color", TB_WIDGET_DISABLED,
                   colors[TB_UI_COLOR_TEXT_DIM]);
}

static void tb_theme_fill_fields(tb_theme *theme, const tb_ui_theme *palette)
{
    const tb_vec4 *const colors = palette->colors;
    const char *const kinds[] = {"Entry", "Text", "Spinbox"};

    for (size_t index = 0; index < sizeof(kinds) / sizeof(kinds[0]); index++)
    {
        tb_theme_box(theme, palette, kinds[index], colors[TB_UI_COLOR_FRAME],
                     palette->frame_rounding);
        tb_theme_color(theme, kinds[index], "background", TB_WIDGET_HOVERED,
                       colors[TB_UI_COLOR_FRAME_HOT]);
        tb_theme_color(theme, kinds[index], "background", TB_WIDGET_FOCUSED,
                       colors[TB_UI_COLOR_FRAME_HOT]);
        tb_theme_edges(theme, kinds[index], "padding", tb_theme_padding(palette->frame_padding));
        tb_theme_focus_ring(theme, palette, kinds[index], TB_WIDGET_FOCUSED);
    }
    tb_theme_color(theme, "Spinbox", "arrow_pressed_color", 0, colors[TB_UI_COLOR_BUTTON_ACTIVE]);
    tb_theme_color(theme, "Spinbox", "separator_color", 0, colors[TB_UI_COLOR_BORDER]);
}

static void tb_theme_fill_ranges(tb_theme *theme, const tb_ui_theme *palette)
{
    const tb_vec4 *const colors = palette->colors;

    /* A slider's box is its handle's. */
    tb_theme_box(theme, palette, "Scale", colors[TB_UI_COLOR_BUTTON], 0.0f);
    tb_theme_color(theme, "Scale", "background", TB_WIDGET_HOVERED, colors[TB_UI_COLOR_BUTTON_HOT]);
    tb_theme_color(theme, "Scale", "background", TB_WIDGET_PRESSED,
                   colors[TB_UI_COLOR_BUTTON_ACTIVE]);
    tb_theme_focus_ring(theme, palette, "Scale", TB_WIDGET_FOCUS_VISIBLE);
    tb_theme_color(theme, "Scale", "trough_color", 0, colors[TB_UI_COLOR_FRAME]);
    tb_theme_color(theme, "Scale", "fill_color", 0, colors[TB_UI_COLOR_ACCENT]);
    tb_theme_color(theme, "Scale", "fill_color", TB_WIDGET_DISABLED,
                   colors[TB_UI_COLOR_FRAME_ACTIVE]);
    tb_theme_number(theme, "Scale", "spacing", 0, palette->frame_padding.x);

    tb_theme_box(theme, palette, "Progressbar", colors[TB_UI_COLOR_FRAME], palette->frame_rounding);
    tb_theme_color(theme, "Progressbar", "fill_color", 0, colors[TB_UI_COLOR_ACCENT]);
    tb_theme_color(theme, "Progressbar", "fill_color", TB_WIDGET_DISABLED,
                   colors[TB_UI_COLOR_FRAME_ACTIVE]);
}

static void tb_theme_fill_lists(tb_theme *theme, const tb_ui_theme *palette)
{
    const tb_vec4 *const colors = palette->colors;
    const char *const kinds[] = {"Listbox", "Treeview", "Table", "Iconview"};
    const char *const headed[] = {"Treeview", "Table"};

    for (size_t index = 0; index < sizeof(kinds) / sizeof(kinds[0]); index++)
    {
        /* Outlined by the accent with the focus, as a field is ringed. */
        tb_theme_box(theme, palette, kinds[index], colors[TB_UI_COLOR_FRAME], 0.0f);
        tb_theme_color(theme, kinds[index], "border_color", TB_WIDGET_FOCUSED,
                       colors[TB_UI_COLOR_ACCENT]);
        tb_theme_edges(theme, kinds[index], "padding", tb_theme_row_padding(palette));
    }
    for (size_t index = 0; index < sizeof(headed) / sizeof(headed[0]); index++)
    {
        tb_theme_color(theme, headed[index], "heading_background", 0, colors[TB_UI_COLOR_HEADER]);
        tb_theme_color(theme, headed[index], "heading_text_color", 0, colors[TB_UI_COLOR_TEXT]);
        tb_theme_color(theme, headed[index], "separator_color", 0, colors[TB_UI_COLOR_SEPARATOR]);
    }
    tb_theme_number(theme, "Treeview", "indent", 0, palette->indent);
    tb_theme_color(theme, "Table", "alternate_color", 0, colors[TB_UI_COLOR_TABLE_ROW_ALTERNATE]);
    /* The ring of a cell whose text its source refused. */
    tb_theme_color(theme, "Table", "invalid_color", 0,
                   TB_LITERAL(tb_vec4){0.86f, 0.24f, 0.22f, 1.0f});
    /* A cell of an icon grid has room around its picture and its label. */
    tb_theme_edges(theme, "Iconview", "padding", tb_theme_padding(palette->frame_padding));
}

static void tb_theme_fill_containers(tb_theme *theme, const tb_ui_theme *palette)
{
    const tb_vec4 *const colors = palette->colors;
    const float border = palette->border;

    tb_theme_box(theme, palette, "Frame", colors[TB_UI_COLOR_WINDOW], 0.0f);
    tb_theme_color(theme, "Scrollframe", "border_color", 0, colors[TB_UI_COLOR_BORDER]);
    tb_theme_number(theme, "Scrollframe", "border_width", 0, border);
    tb_theme_color(theme, "Canvas", "background", 0, colors[TB_UI_COLOR_FRAME]);

    tb_theme_box(theme, palette, "Notebook", colors[TB_UI_COLOR_WINDOW], 0.0f);
    tb_theme_color(theme, "Notebook", "tab_background", 0, colors[TB_UI_COLOR_HEADER]);
    tb_theme_color(theme, "Notebook", "tab_hot_background", 0, colors[TB_UI_COLOR_HEADER_HOT]);
    tb_theme_color(theme, "Notebook", "tab_selected_background", 0, colors[TB_UI_COLOR_WINDOW]);
    tb_theme_color(theme, "Notebook", "tab_text_color", 0, colors[TB_UI_COLOR_TEXT_DIM]);
    tb_theme_color(theme, "Notebook", "tab_selected_text_color", 0, colors[TB_UI_COLOR_TEXT]);
    tb_theme_color(theme, "Notebook", "tab_line_color", 0, colors[TB_UI_COLOR_BORDER]);
    tb_theme_color(theme, "Notebook", "tab_line_color", TB_WIDGET_FOCUSED,
                   colors[TB_UI_COLOR_ACCENT]);
    tb_theme_number(theme, "Notebook", "tab_line_width", 0, 2.0f * border);
    tb_theme_edges(theme, "Notebook", "tab_padding", tb_theme_padding(palette->frame_padding));
    tb_theme_number(theme, "Notebook", "tab_border_width", 0, border);

    tb_theme_number(theme, "Panedwindow", "sash_width", 0, palette->item_spacing.x);
    tb_theme_color(theme, "Panedwindow", "sash_color", 0, colors[TB_UI_COLOR_SEPARATOR]);
    tb_theme_color(theme, "Panedwindow", "sash_active_color", 0, colors[TB_UI_COLOR_ACCENT]);

    tb_theme_number(theme, "Messagebox", "frame_padding", 0, 2.0f * palette->window_padding.x);
    tb_theme_number(theme, "Messagebox", "spacing", 0, 2.0f * palette->item_spacing.y);
    tb_theme_number(theme, "Messagebox", "button_spacing", 0, palette->item_spacing.x);
    const bool titled = tb_theme_set_font(
        theme, "Title.Label", "font", 0,
        TB_LITERAL(tb_font_spec){.role = TB_FONT_ROLE_HEADING,
                                 .weight = TB_FONT_WEIGHT_REGULAR,
                                 .size = palette->font_size * TB_THEME_TITLE_EMS});
    TB_ASSERT(titled);
    (void)titled;
}

static void tb_theme_fill_overlays(tb_theme *theme, const tb_ui_theme *palette)
{
    const tb_vec4 *const colors = palette->colors;
    const tb_vec2 padding = palette->frame_padding;

    tb_theme_box(theme, palette, "Menu", colors[TB_UI_COLOR_POPUP], 0.0f);
    tb_theme_edges(theme, "Menu", "padding", tb_theme_padding(padding));
    tb_theme_color(theme, "Menu", "accelerator_color", 0, colors[TB_UI_COLOR_TEXT_DIM]);
    tb_theme_color(theme, "Menu", "separator_color", 0, colors[TB_UI_COLOR_BORDER]);
    tb_theme_number(theme, "Menu", "mark_width", 0, palette->border * TB_THEME_MENU_MARK_EDGES);
    tb_theme_color(theme, "Menubar", "background", 0, colors[TB_UI_COLOR_HEADER]);
    tb_theme_edges(theme, "Menubar", "padding", tb_theme_padding(padding));

    tb_theme_box(theme, palette, "Tooltip", colors[TB_UI_COLOR_POPUP], palette->frame_rounding);
    tb_theme_edges(theme, "Tooltip", "padding",
                   TB_LITERAL(tb_gui_edges){padding.x * TB_THEME_TOOLTIP_ACROSS, padding.y,
                                            padding.x * TB_THEME_TOOLTIP_ACROSS, padding.y});
}

static void tb_theme_font_sized(tb_theme *theme, const char *style_class, tb_font_role role,
                                float size)
{
    const bool set = tb_theme_set_font(
        theme, style_class, "font", 0,
        TB_LITERAL(tb_font_spec){.role = role, .weight = TB_FONT_WEIGHT_REGULAR, .size = size});
    TB_ASSERT(set);
    (void)set;
}

/* Whether a palette is of dark text on light grounds. */
static bool tb_theme_palette_light(const tb_ui_theme *palette)
{
    const tb_vec4 ground = palette->colors[TB_UI_COLOR_WINDOW];

    return (ground.x + ground.y + ground.z) / 3.0f > TB_THEME_LIGHT_GROUND;
}

/* The kinds an application's windows are made of, and the variations of
 * frames, buttons and labels that applications ask for by class. */
/* A dock: its sashes a paned window's, its groups' tabs a notebook's, and
 * the marks and the preview of a drag in the accent. */
static void tb_theme_fill_dock(tb_theme *theme, const tb_ui_theme *palette)
{
    const tb_vec4 *const colors = palette->colors;
    const tb_vec4 accent = colors[TB_UI_COLOR_ACCENT];
    const tb_vec4 text = colors[TB_UI_COLOR_TEXT];
    const float border = palette->border;

    tb_theme_color(theme, "Dock", "background", 0, colors[TB_UI_COLOR_WINDOW]);
    tb_theme_number(theme, "Dock", "sash_width", 0, palette->item_spacing.x);
    tb_theme_color(theme, "Dock", "sash_color", 0, colors[TB_UI_COLOR_SEPARATOR]);
    tb_theme_color(theme, "Dock", "sash_active_color", 0, accent);
    tb_theme_color(theme, "Dock", "preview_color", 0,
                   TB_LITERAL(tb_vec4){accent.x, accent.y, accent.z, TB_THEME_DOCK_PREVIEW});
    tb_theme_color(theme, "Dock", "mark_background", 0, colors[TB_UI_COLOR_POPUP]);
    tb_theme_color(theme, "Dock", "mark_color", 0, colors[TB_UI_COLOR_TEXT_DIM]);
    tb_theme_color(theme, "Dock", "mark_hot_color", 0, accent);

    tb_theme_box(theme, palette, "DockGroup", colors[TB_UI_COLOR_WINDOW], 0.0f);
    tb_theme_number(theme, "DockGroup", "border_width", 0, 0.0f);
    tb_theme_color(theme, "DockGroup", "tab_bar_background", 0, colors[TB_UI_COLOR_HEADER]);
    tb_theme_color(theme, "DockGroup", "tab_background", 0, colors[TB_UI_COLOR_HEADER]);
    tb_theme_color(theme, "DockGroup", "tab_hot_background", 0, colors[TB_UI_COLOR_HEADER_HOT]);
    tb_theme_color(theme, "DockGroup", "tab_selected_background", 0, colors[TB_UI_COLOR_WINDOW]);
    tb_theme_color(theme, "DockGroup", "tab_text_color", 0, colors[TB_UI_COLOR_TEXT_DIM]);
    tb_theme_color(theme, "DockGroup", "tab_selected_text_color", 0, text);
    tb_theme_color(theme, "DockGroup", "tab_line_color", 0, colors[TB_UI_COLOR_BORDER]);
    tb_theme_color(theme, "DockGroup", "tab_line_color", TB_WIDGET_FOCUSED, accent);
    tb_theme_number(theme, "DockGroup", "tab_line_width", 0, 2.0f * border);
    tb_theme_edges(theme, "DockGroup", "tab_padding", tb_theme_padding(palette->frame_padding));
    tb_theme_number(theme, "DockGroup", "tab_border_width", 0, border);
    tb_theme_color(theme, "DockGroup", "close_color", 0, colors[TB_UI_COLOR_TEXT_DIM]);
    tb_theme_color(theme, "DockGroup", "close_hot_background", 0, colors[TB_UI_COLOR_BUTTON_HOT]);
    tb_theme_color(theme, "DockGroup", "float_border_color", 0, colors[TB_UI_COLOR_BORDER]);
}

static void tb_theme_fill_application(tb_theme *theme, const tb_ui_theme *palette)
{
    const tb_vec4 *const colors = palette->colors;
    const tb_vec4 white = {1.0f, 1.0f, 1.0f, 1.0f};
    const tb_vec4 clear = {0.0f, 0.0f, 0.0f, 0.0f};
    const tb_vec4 accent = colors[TB_UI_COLOR_ACCENT];
    const tb_vec4 accent_held = {accent.x * TB_THEME_ACCENT_PRESSED,
                                 accent.y * TB_THEME_ACCENT_PRESSED,
                                 accent.z * TB_THEME_ACCENT_PRESSED, accent.w};
    const tb_vec2 padding = palette->frame_padding;
    const float border = palette->border;
    const uint32_t held = TB_WIDGET_HOVERED | TB_WIDGET_PRESSED;
    const uint32_t chosen_off = TB_WIDGET_SELECTED | TB_WIDGET_DISABLED;

    tb_theme_color(theme, "Separator", "background", 0, colors[TB_UI_COLOR_SEPARATOR]);
    tb_theme_number(theme, "Separator", "thickness", 0, border);

    tb_theme_box(theme, palette, "Labelframe", clear, palette->frame_rounding);
    tb_theme_color(theme, "Labelframe", "border_color", 0, colors[TB_UI_COLOR_SEPARATOR]);
    tb_theme_edges(theme, "Labelframe", "padding", tb_theme_padding(palette->window_padding));
    tb_theme_color(theme, "Labelframe", "label_color", 0, colors[TB_UI_COLOR_TEXT_DIM]);
    tb_theme_number(theme, "Labelframe", "label_gap", 0, palette->item_spacing.y * 0.5f);
    tb_theme_number(theme, "Labelframe", "label_inset", 0, 2.0f * border);

    /* An expander's heading is text with a mark, lit under the mouse. */
    tb_theme_edges(theme, "Expander", "padding",
                   TB_LITERAL(tb_gui_edges){padding.x * 0.5f, padding.y, padding.x, padding.y});
    tb_theme_number(theme, "Expander", "radius", 0, palette->frame_rounding);
    tb_theme_color(theme, "Expander", "mark_color", 0, colors[TB_UI_COLOR_TEXT_DIM]);
    tb_theme_color(theme, "Expander", "hot_color", 0, colors[TB_UI_COLOR_TABLE_ROW_ALTERNATE]);
    tb_theme_number(theme, "Expander", "indent", 0, palette->indent * 0.5f);
    tb_theme_focus_ring(theme, palette, "Expander", TB_WIDGET_FOCUS_VISIBLE);

    /* A color button is a field's box around its swatch; a picker a
     * popup's panel. */
    tb_theme_box(theme, palette, "Colorbutton", colors[TB_UI_COLOR_FRAME], palette->frame_rounding);
    tb_theme_edges(theme, "Colorbutton", "padding", tb_theme_padding(padding));
    tb_theme_focus_ring(theme, palette, "Colorbutton", TB_WIDGET_FOCUS_VISIBLE);
    tb_theme_box(theme, palette, "Colorpicker", colors[TB_UI_COLOR_POPUP], palette->frame_rounding);
    tb_theme_edges(theme, "Colorpicker", "padding", tb_theme_padding(palette->window_padding));

    /* A radial indicator is a ring: its trough all the way round, and its
     * fill as far as its value. */
    tb_theme_color(theme, "Radial", "trough_color", 0, colors[TB_UI_COLOR_FRAME]);
    tb_theme_color(theme, "Radial", "fill_color", 0, accent);
    tb_theme_color(theme, "Radial", "fill_color", TB_WIDGET_DISABLED, colors[TB_UI_COLOR_TEXT_DIM]);

    /* A toast is a small card over whatever is behind it. */
    tb_theme_box(theme, palette, "Toast", colors[TB_UI_COLOR_POPUP], palette->frame_rounding);
    tb_theme_edges(theme, "Toast", "padding", tb_theme_padding(palette->window_padding));

    /* A switch's track is a button's color off and the accent on; its knob
     * is the mark. */
    tb_theme_box(theme, palette, "Switch", colors[TB_UI_COLOR_BUTTON], 0.0f);
    tb_theme_color(theme, "Switch", "background", TB_WIDGET_SELECTED, accent);
    tb_theme_color(theme, "Switch", "border_color", TB_WIDGET_SELECTED, accent);
    tb_theme_color(theme, "Switch", "background", chosen_off, colors[TB_UI_COLOR_FRAME_ACTIVE]);
    tb_theme_color(theme, "Switch", "border_color", chosen_off, colors[TB_UI_COLOR_BORDER]);
    tb_theme_focus_ring(theme, palette, "Switch", TB_WIDGET_FOCUS_VISIBLE);
    tb_theme_color(theme, "Switch", "mark_color", 0,
                   tb_theme_palette_light(palette) ? white : colors[TB_UI_COLOR_TEXT]);
    tb_theme_color(theme, "Switch", "mark_color", TB_WIDGET_DISABLED, colors[TB_UI_COLOR_TEXT_DIM]);
    tb_theme_number(theme, "Switch", "spacing", 0, padding.x);

    tb_theme_box(theme, palette, "Segmented", colors[TB_UI_COLOR_FRAME],
                 palette->frame_rounding + 2.0f * border);
    tb_theme_number(theme, "Segmented", "border_width", 0, 0.0f);
    tb_theme_edges(
        theme, "Segmented", "padding",
        TB_LITERAL(tb_gui_edges){padding.x * 1.25f, padding.y, padding.x * 1.25f, padding.y});
    tb_theme_focus_ring(theme, palette, "Segmented", TB_WIDGET_FOCUS_VISIBLE);
    tb_theme_color(theme, "Segmented", "selected_background", 0, colors[TB_UI_COLOR_BUTTON]);
    tb_theme_color(theme, "Segmented", "selected_background", TB_WIDGET_DISABLED,
                   colors[TB_UI_COLOR_FRAME_ACTIVE]);
    tb_theme_color(theme, "Segmented", "selected_text_color", 0, colors[TB_UI_COLOR_TEXT]);
    tb_theme_color(theme, "Segmented", "hot_color", 0, colors[TB_UI_COLOR_TABLE_ROW_ALTERNATE]);
    tb_theme_color(theme, "Segmented", "separator_color", 0, colors[TB_UI_COLOR_BORDER]);
    tb_theme_number(theme, "Segmented", "inset", 0, 2.0f * border);

    tb_theme_color(theme, "Surface", "border_color", 0, colors[TB_UI_COLOR_SEPARATOR]);
    tb_theme_color(theme, "Surface", "border_color", TB_WIDGET_FOCUSED, accent);
    tb_theme_number(theme, "Surface", "border_width", 0, border);

    tb_theme_color(theme, "Toolbar.Frame", "background", 0, colors[TB_UI_COLOR_HEADER]);
    tb_theme_edges(theme, "Toolbar.Frame", "padding",
                   TB_LITERAL(tb_gui_edges){padding.x, padding.y, padding.x, padding.y});
    tb_theme_color(theme, "Statusbar.Frame", "background", 0, colors[TB_UI_COLOR_HEADER]);
    tb_theme_edges(
        theme, "Statusbar.Frame", "padding",
        TB_LITERAL(tb_gui_edges){padding.x, padding.y * 0.5f, padding.x, padding.y * 0.5f});
    tb_theme_color(theme, "Sidebar.Frame", "background", 0, colors[TB_UI_COLOR_TITLE]);
    tb_theme_box(theme, palette, "Card.Frame", colors[TB_UI_COLOR_FRAME], palette->window_rounding);
    tb_theme_color(theme, "Card.Frame", "border_color", 0, colors[TB_UI_COLOR_SEPARATOR]);
    tb_theme_edges(theme, "Card.Frame", "padding", tb_theme_padding(palette->window_padding));

    /* The button a window wants pressed: filled with the accent. */
    tb_theme_color(theme, "Accent.Button", "background", 0, accent);
    tb_theme_color(theme, "Accent.Button", "background", TB_WIDGET_HOVERED,
                   colors[TB_UI_COLOR_ACCENT_HOT]);
    tb_theme_color(theme, "Accent.Button", "background", TB_WIDGET_PRESSED,
                   colors[TB_UI_COLOR_ACCENT_HOT]);
    tb_theme_color(theme, "Accent.Button", "background", held, accent_held);
    tb_theme_color(theme, "Accent.Button", "background", TB_WIDGET_DISABLED,
                   colors[TB_UI_COLOR_BUTTON]);
    tb_theme_color(theme, "Accent.Button", "border_color", 0, accent);
    tb_theme_color(theme, "Accent.Button", "border_color", TB_WIDGET_DISABLED,
                   colors[TB_UI_COLOR_BORDER]);
    tb_theme_color(theme, "Accent.Button", "text_color", 0, white);
    tb_theme_color(theme, "Accent.Button", "text_color", TB_WIDGET_DISABLED,
                   colors[TB_UI_COLOR_TEXT_DIM]);

    /* A tool bar's button: flat until the mouse is over it. */
    tb_theme_color(theme, "Tool.Button", "background", 0, clear);
    tb_theme_color(theme, "Tool.Button", "background", TB_WIDGET_HOVERED,
                   colors[TB_UI_COLOR_HEADER_HOT]);
    tb_theme_color(theme, "Tool.Button", "background", TB_WIDGET_PRESSED,
                   colors[TB_UI_COLOR_HEADER_HOT]);
    tb_theme_color(theme, "Tool.Button", "background", held, colors[TB_UI_COLOR_BUTTON_ACTIVE]);
    tb_theme_number(theme, "Tool.Button", "border_width", 0, 0.0f);
    /* The tool in use, among a tool bar's. */
    tb_theme_color(theme, "Active.Tool.Button", "background", 0, colors[TB_UI_COLOR_SELECTION]);
    tb_theme_color(theme, "Active.Tool.Button", "background", TB_WIDGET_HOVERED,
                   colors[TB_UI_COLOR_SELECTION]);

    tb_theme_fill_dock(theme, palette);

    tb_theme_color(theme, "Secondary.Label", "text_color", 0, colors[TB_UI_COLOR_TEXT_DIM]);
    tb_theme_font_sized(theme, "Heading.Label", TB_FONT_ROLE_HEADING,
                        palette->font_size * TB_THEME_HEADING_EMS);
    tb_theme_color(theme, "Caption.Label", "text_color", 0, colors[TB_UI_COLOR_TEXT_DIM]);
    tb_theme_font_sized(theme, "Caption.Label", TB_FONT_ROLE_UI,
                        palette->font_size * TB_THEME_CAPTION_EMS);
}

void tb_theme_fill_tool(tb_theme *theme, const tb_ui_theme *palette)
{
    tb_theme_fill_root(theme, palette);
    tb_theme_fill_buttons(theme, palette);
    tb_theme_fill_choices(theme, palette);
    tb_theme_fill_fields(theme, palette);
    tb_theme_fill_ranges(theme, palette);
    tb_theme_fill_lists(theme, palette);
    tb_theme_fill_containers(theme, palette);
    tb_theme_fill_overlays(theme, palette);
    tb_theme_fill_application(theme, palette);
}

tb_theme *tb_theme_create_tool(const tb_ui_theme *palette)
{
    tb_theme *const theme = tb_theme_create();

    TB_ASSERT(palette != NULL);
    tb_theme_fill_tool(theme, palette);
    return theme;
}

tb_theme *tb_theme_create_light(void)
{
    const tb_ui_theme palette = tb_ui_theme_light();
    tb_theme *const theme = tb_theme_create_tool(&palette);

    /* A tick reads white on the accent; dimmed, it is drawn as dark text is. */
    tb_theme_color(theme, "Checkbutton", "mark_color", 0,
                   TB_LITERAL(tb_vec4){1.0f, 1.0f, 1.0f, 1.0f});
    tb_theme_color(theme, "Checkbutton", "mark_color", TB_WIDGET_DISABLED,
                   palette.colors[TB_UI_COLOR_TEXT_DIM]);
    return theme;
}
