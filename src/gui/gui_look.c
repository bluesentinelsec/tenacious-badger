/* Looks: named families of themes, each with a light and a dark
 * appearance, in a registry of the GUI's. The engine's are "badger", its
 * own, after Apple's interfaces; "solarized", Ethan Schoonover's palette;
 * and "classic", the flat tool themes the GUI began with.
 *
 * A look gives the GUI's palette its colors, sizes and spacing, and makes
 * the GUI's default theme of it; the fonts stay the GUI's. */
#include "gui_style.h"

#include "badger/assert.h"
#include "badger/engine_settings.h"
#include "badger/memory.h"
#include "badger/str.h"

#include <stddef.h>

/* Bytes of a look's name read from the settings, its terminator included. */
#define TB_LOOK_NAME_CAPACITY 65

#define TB_LOOK_COUNT_OF(array) (sizeof(array) / sizeof((array)[0]))

static const char *const tb_gui_appearance_names[TB_GUI_APPEARANCE_COUNT] = {"light", "dark"};

/* A color of the display's, as designers write them: 0xRRGGBB. */
static tb_vec4 tb_look_rgb(uint32_t color)
{
    return TB_LITERAL(tb_vec4){(float)((color >> 16) & 0xffu) / 255.0f,
                               (float)((color >> 8) & 0xffu) / 255.0f,
                               (float)(color & 0xffu) / 255.0f, 1.0f};
}

static tb_vec4 tb_look_rgba(uint32_t color, float alpha)
{
    tb_vec4 made = tb_look_rgb(color);

    made.w = alpha;
    return made;
}

static void tb_look_color(tb_theme *theme, const char *style_class, const char *name,
                          uint32_t states, tb_vec4 color)
{
    const bool set = tb_theme_set_color(theme, style_class, name, states, color);
    TB_ASSERT(set);
    (void)set;
}

static void tb_look_number(tb_theme *theme, const char *style_class, const char *name,
                           uint32_t states, float number)
{
    const bool set = tb_theme_set_number(theme, style_class, name, states, number);
    TB_ASSERT(set);
    (void)set;
}

/* ---------------------------------------------------------------------------
 * The sizes the engine's own looks share: roomier than the tool themes',
 * with rounder corners, as Apple's controls are.
 * ------------------------------------------------------------------------- */

/* The seconds a control's colors take to follow its state. */
#define TB_LOOK_TRANSITION_SECONDS 0.12f

static void tb_look_metrics(tb_ui_theme *palette)
{
    palette->window_padding = TB_LITERAL(tb_vec2){12.0f, 12.0f};
    palette->frame_padding = TB_LITERAL(tb_vec2){10.0f, 5.0f};
    palette->item_spacing = TB_LITERAL(tb_vec2){8.0f, 8.0f};
    palette->indent = 18.0f;
    palette->window_rounding = 10.0f;
    palette->frame_rounding = 6.0f;
    palette->border = 1.0f;
    palette->scrollbar_width = 9.0f;
    palette->label_fraction = 0.4f;
    palette->tooltip_delay = 0.5f;
}

/* What the engine's own looks change of the tool theme, whatever their
 * colors: fields that keep their ground under the mouse and ring with the
 * accent, round knobs, and marks that read on the accent. */
static void tb_look_refine(tb_theme *theme, const tb_ui_theme *palette, tb_vec4 knob,
                           tb_vec4 on_accent)
{
    const tb_vec4 *const colors = palette->colors;
    const char *const fields[] = {"Entry", "Text", "Spinbox"};
    const uint32_t chosen_off = TB_WIDGET_SELECTED | TB_WIDGET_DISABLED;

    for (size_t index = 0; index < TB_LOOK_COUNT_OF(fields); index++)
    {
        tb_look_color(theme, fields[index], "background", TB_WIDGET_HOVERED,
                      colors[TB_UI_COLOR_FRAME]);
        tb_look_color(theme, fields[index], "background", TB_WIDGET_FOCUSED,
                      colors[TB_UI_COLOR_FRAME]);
        tb_look_color(theme, fields[index], "border_color", TB_WIDGET_FOCUSED,
                      colors[TB_UI_COLOR_ACCENT]);
    }
    /* A tick and a radio button's dot are drawn on the accent. */
    tb_look_color(theme, "Checkbutton", "mark_color", 0, on_accent);
    tb_look_color(theme, "Radiobutton", "background", TB_WIDGET_SELECTED,
                  colors[TB_UI_COLOR_ACCENT]);
    tb_look_color(theme, "Radiobutton", "border_color", TB_WIDGET_SELECTED,
                  colors[TB_UI_COLOR_ACCENT]);
    tb_look_color(theme, "Radiobutton", "background", chosen_off, colors[TB_UI_COLOR_FRAME]);
    tb_look_color(theme, "Radiobutton", "border_color", chosen_off, colors[TB_UI_COLOR_BORDER]);
    tb_look_color(theme, "Radiobutton", "mark_color", 0, on_accent);
    /* A slider's knob is one color at rest and under the mouse. */
    tb_look_color(theme, "Scale", "background", 0, knob);
    tb_look_color(theme, "Scale", "background", TB_WIDGET_HOVERED, knob);
    tb_look_color(theme, "Scale", "background", TB_WIDGET_PRESSED, knob);
    tb_look_color(theme, "Scale", "trough_color", 0, colors[TB_UI_COLOR_HEADER_HOT]);
    tb_look_color(theme, "Progressbar", "background", 0, colors[TB_UI_COLOR_HEADER_HOT]);
    tb_look_number(theme, "Progressbar", "border_width", 0, 0.0f);
    tb_look_color(theme, "Switch", "mark_color", 0, knob);
    /* A control's colors ease to those of its next state, as Apple's do:
     * long enough to be seen, too short to be waited for. */
    tb_look_number(theme, TB_STYLE_ROOT_CLASS, "transition", 0, TB_LOOK_TRANSITION_SECONDS);
    tb_look_number(theme, "Tooltip", "radius", 0, palette->frame_rounding);
    tb_look_number(theme, "Menu", "radius", 0, palette->frame_rounding);
    tb_look_number(theme, "ComboboxList", "radius", 0, palette->frame_rounding);
    /* Tabs are pills in a strip, the chosen one a button's ground. */
    tb_look_color(theme, "Notebook", "tab_bar_background", 0, colors[TB_UI_COLOR_HEADER]);
    tb_look_color(theme, "Notebook", "tab_background", 0, tb_look_rgba(0x000000, 0.0f));
    tb_look_color(theme, "Notebook", "tab_hot_background", 0, colors[TB_UI_COLOR_HEADER_HOT]);
    tb_look_color(theme, "Notebook", "tab_selected_background", 0, colors[TB_UI_COLOR_BUTTON]);
    tb_look_number(theme, "Notebook", "tab_border_width", 0, 0.0f);
    tb_look_number(theme, "Notebook", "tab_line_width", 0, 0.0f);
    tb_look_number(theme, "Notebook", "tab_radius", 0, palette->frame_rounding);
    tb_look_number(theme, "Notebook", "tab_inset", 0, 3.0f);
    tb_look_number(theme, "Notebook", "border_width", 0, 0.0f);
    tb_look_number(theme, "Panedwindow", "sash_width", 0, 5.0f);
    /* A dock's groups are tabbed as notebooks are, and its sashes are a
     * paned window's. */
    tb_look_color(theme, "DockGroup", "tab_bar_background", 0, colors[TB_UI_COLOR_HEADER]);
    tb_look_color(theme, "DockGroup", "tab_background", 0, tb_look_rgba(0x000000, 0.0f));
    tb_look_color(theme, "DockGroup", "tab_hot_background", 0, colors[TB_UI_COLOR_HEADER_HOT]);
    tb_look_color(theme, "DockGroup", "tab_selected_background", 0, colors[TB_UI_COLOR_BUTTON]);
    tb_look_number(theme, "DockGroup", "tab_border_width", 0, 0.0f);
    tb_look_number(theme, "DockGroup", "tab_line_width", 0, 0.0f);
    tb_look_number(theme, "DockGroup", "tab_radius", 0, palette->frame_rounding);
    tb_look_number(theme, "DockGroup", "tab_inset", 0, 3.0f);
    tb_look_number(theme, "DockGroup", "radius", 0, palette->frame_rounding);
    tb_look_number(theme, "Dock", "sash_width", 0, 5.0f);
}

/* ---------------------------------------------------------------------------
 * Badger: the engine's own look.
 * ------------------------------------------------------------------------- */

static void tb_look_badger_light(tb_vec4 *colors)
{
    colors[TB_UI_COLOR_TEXT] = tb_look_rgb(0x1d1d1f);
    colors[TB_UI_COLOR_TEXT_DIM] = tb_look_rgb(0x6e6e73);
    colors[TB_UI_COLOR_WINDOW] = tb_look_rgb(0xececee);
    colors[TB_UI_COLOR_BORDER] = tb_look_rgb(0xc9c9ce);
    colors[TB_UI_COLOR_TITLE] = tb_look_rgb(0xe3e3e6);
    colors[TB_UI_COLOR_TITLE_ACTIVE] = tb_look_rgb(0xd8d8dc);
    colors[TB_UI_COLOR_FRAME] = tb_look_rgb(0xffffff);
    colors[TB_UI_COLOR_FRAME_HOT] = tb_look_rgb(0xf7f7f9);
    colors[TB_UI_COLOR_FRAME_ACTIVE] = tb_look_rgb(0xededf0);
    colors[TB_UI_COLOR_BUTTON] = tb_look_rgb(0xffffff);
    colors[TB_UI_COLOR_BUTTON_HOT] = tb_look_rgb(0xf4f4f6);
    colors[TB_UI_COLOR_BUTTON_ACTIVE] = tb_look_rgb(0xe2e2e7);
    colors[TB_UI_COLOR_HEADER] = tb_look_rgb(0xe4e4e7);
    colors[TB_UI_COLOR_HEADER_HOT] = tb_look_rgb(0xd7d7dc);
    colors[TB_UI_COLOR_ACCENT] = tb_look_rgb(0x007aff);
    colors[TB_UI_COLOR_ACCENT_HOT] = tb_look_rgb(0x2b8fff);
    colors[TB_UI_COLOR_SELECTION] = tb_look_rgba(0x007aff, 0.24f);
    colors[TB_UI_COLOR_SCROLLBAR] = tb_look_rgba(0x000000, 0.04f);
    colors[TB_UI_COLOR_SCROLLBAR_GRAB] = tb_look_rgb(0xc1c1c6);
    colors[TB_UI_COLOR_SCROLLBAR_GRAB_HOT] = tb_look_rgb(0x8e8e93);
    colors[TB_UI_COLOR_SEPARATOR] = tb_look_rgb(0xd5d5da);
    colors[TB_UI_COLOR_POPUP] = tb_look_rgb(0xf9f9fa);
    colors[TB_UI_COLOR_TABLE_ROW_ALTERNATE] = tb_look_rgba(0x000000, 0.03f);
    colors[TB_UI_COLOR_SHADOW] = tb_look_rgba(0x000000, 0.28f);
}

static void tb_look_badger_dark(tb_vec4 *colors)
{
    colors[TB_UI_COLOR_TEXT] = tb_look_rgb(0xe8e8ed);
    colors[TB_UI_COLOR_TEXT_DIM] = tb_look_rgb(0x98989d);
    colors[TB_UI_COLOR_WINDOW] = tb_look_rgb(0x1e1e20);
    colors[TB_UI_COLOR_BORDER] = tb_look_rgb(0x3d3d41);
    colors[TB_UI_COLOR_TITLE] = tb_look_rgb(0x2a2a2d);
    colors[TB_UI_COLOR_TITLE_ACTIVE] = tb_look_rgb(0x323236);
    colors[TB_UI_COLOR_FRAME] = tb_look_rgb(0x2a2a2d);
    colors[TB_UI_COLOR_FRAME_HOT] = tb_look_rgb(0x303034);
    colors[TB_UI_COLOR_FRAME_ACTIVE] = tb_look_rgb(0x252528);
    colors[TB_UI_COLOR_BUTTON] = tb_look_rgb(0x3a3a3e);
    colors[TB_UI_COLOR_BUTTON_HOT] = tb_look_rgb(0x46464b);
    colors[TB_UI_COLOR_BUTTON_ACTIVE] = tb_look_rgb(0x2e2e32);
    colors[TB_UI_COLOR_HEADER] = tb_look_rgb(0x29292c);
    colors[TB_UI_COLOR_HEADER_HOT] = tb_look_rgb(0x38383c);
    colors[TB_UI_COLOR_ACCENT] = tb_look_rgb(0x0a84ff);
    colors[TB_UI_COLOR_ACCENT_HOT] = tb_look_rgb(0x3d9bff);
    colors[TB_UI_COLOR_SELECTION] = tb_look_rgba(0x0a84ff, 0.40f);
    colors[TB_UI_COLOR_SCROLLBAR] = tb_look_rgba(0xffffff, 0.04f);
    colors[TB_UI_COLOR_SCROLLBAR_GRAB] = tb_look_rgb(0x5a5a5f);
    colors[TB_UI_COLOR_SCROLLBAR_GRAB_HOT] = tb_look_rgb(0x7c7c82);
    colors[TB_UI_COLOR_SEPARATOR] = tb_look_rgb(0x38383c);
    colors[TB_UI_COLOR_POPUP] = tb_look_rgb(0x2c2c2f);
    colors[TB_UI_COLOR_TABLE_ROW_ALTERNATE] = tb_look_rgba(0xffffff, 0.03f);
    colors[TB_UI_COLOR_SHADOW] = tb_look_rgba(0x000000, 0.45f);
}

static void tb_look_badger_palette(tb_gui_appearance appearance, tb_ui_theme *palette)
{
    if (appearance == TB_GUI_APPEARANCE_DARK)
    {
        tb_look_badger_dark(palette->colors);
    }
    else
    {
        tb_look_badger_light(palette->colors);
    }
    tb_look_metrics(palette);
}

static void tb_look_badger_styles(tb_theme *theme, const tb_ui_theme *palette,
                                  tb_gui_appearance appearance)
{
    const bool dark = appearance == TB_GUI_APPEARANCE_DARK;
    const tb_vec4 white = tb_look_rgb(0xffffff);

    tb_theme_fill_tool(theme, palette);
    tb_look_refine(theme, palette, dark ? tb_look_rgb(0xd6d6db) : white, white);
    /* A group's box is a tint of the window, not a ground of its own. */
    tb_look_color(theme, "Labelframe", "background", 0,
                  dark ? tb_look_rgba(0xffffff, 0.04f) : tb_look_rgba(0x000000, 0.035f));
    tb_look_color(theme, "Switch", "background", 0,
                  dark ? tb_look_rgb(0x48484c) : tb_look_rgb(0xd1d1d6));
    tb_look_color(theme, "Switch", "border_color", 0,
                  dark ? tb_look_rgb(0x48484c) : tb_look_rgb(0xd1d1d6));
    tb_look_color(theme, "Segmented", "background", 0,
                  dark ? tb_look_rgb(0x2f2f33) : tb_look_rgb(0xe0e0e5));
    tb_look_color(theme, "Segmented", "selected_background", 0,
                  dark ? tb_look_rgb(0x636368) : white);
    tb_look_color(theme, "Sidebar.Frame", "background", 0,
                  dark ? tb_look_rgb(0x252528) : tb_look_rgb(0xe4e4e8));
}

static const tb_gui_look tb_gui_look_badger = {.name = "badger",
                                               .title = "Badger",
                                               .version = 1,
                                               .palette = tb_look_badger_palette,
                                               .styles = tb_look_badger_styles};

/* ---------------------------------------------------------------------------
 * Solarized: Ethan Schoonover's sixteen colors, eight grounds and eight
 * accents, made for light and dark alike.
 * ------------------------------------------------------------------------- */

#define TB_SOLARIZED_BASE03 0x002b36u
#define TB_SOLARIZED_BASE02 0x073642u
#define TB_SOLARIZED_BASE01 0x586e75u
#define TB_SOLARIZED_BASE00 0x657b83u
#define TB_SOLARIZED_BASE0 0x839496u
#define TB_SOLARIZED_BASE1 0x93a1a1u
#define TB_SOLARIZED_BASE2 0xeee8d5u
#define TB_SOLARIZED_BASE3 0xfdf6e3u
#define TB_SOLARIZED_BLUE 0x268bd2u

static void tb_look_solarized_light(tb_vec4 *colors)
{
    colors[TB_UI_COLOR_TEXT] = tb_look_rgb(TB_SOLARIZED_BASE01);
    colors[TB_UI_COLOR_TEXT_DIM] = tb_look_rgb(TB_SOLARIZED_BASE1);
    colors[TB_UI_COLOR_WINDOW] = tb_look_rgb(TB_SOLARIZED_BASE3);
    colors[TB_UI_COLOR_BORDER] = tb_look_rgb(0xd6cfb6);
    colors[TB_UI_COLOR_TITLE] = tb_look_rgb(TB_SOLARIZED_BASE2);
    colors[TB_UI_COLOR_TITLE_ACTIVE] = tb_look_rgb(0xe6dfc8);
    colors[TB_UI_COLOR_FRAME] = tb_look_rgb(TB_SOLARIZED_BASE2);
    colors[TB_UI_COLOR_FRAME_HOT] = tb_look_rgb(0xf2ecda);
    colors[TB_UI_COLOR_FRAME_ACTIVE] = tb_look_rgb(0xe6dfc8);
    colors[TB_UI_COLOR_BUTTON] = tb_look_rgb(TB_SOLARIZED_BASE2);
    colors[TB_UI_COLOR_BUTTON_HOT] = tb_look_rgb(0xe6dfc8);
    colors[TB_UI_COLOR_BUTTON_ACTIVE] = tb_look_rgb(0xd9d2bb);
    colors[TB_UI_COLOR_HEADER] = tb_look_rgb(TB_SOLARIZED_BASE2);
    colors[TB_UI_COLOR_HEADER_HOT] = tb_look_rgb(0xe0d9c2);
    colors[TB_UI_COLOR_ACCENT] = tb_look_rgb(TB_SOLARIZED_BLUE);
    colors[TB_UI_COLOR_ACCENT_HOT] = tb_look_rgb(0x4aa3e0);
    colors[TB_UI_COLOR_SELECTION] = tb_look_rgba(TB_SOLARIZED_BLUE, 0.25f);
    colors[TB_UI_COLOR_SCROLLBAR] = tb_look_rgba(0x000000, 0.04f);
    colors[TB_UI_COLOR_SCROLLBAR_GRAB] = tb_look_rgb(0xc9c4ae);
    colors[TB_UI_COLOR_SCROLLBAR_GRAB_HOT] = tb_look_rgb(TB_SOLARIZED_BASE1);
    colors[TB_UI_COLOR_SEPARATOR] = tb_look_rgb(0xe0d9c2);
    colors[TB_UI_COLOR_POPUP] = tb_look_rgb(TB_SOLARIZED_BASE3);
    colors[TB_UI_COLOR_TABLE_ROW_ALTERNATE] = tb_look_rgba(0x000000, 0.03f);
    colors[TB_UI_COLOR_SHADOW] = tb_look_rgba(TB_SOLARIZED_BASE03, 0.30f);
}

static void tb_look_solarized_dark(tb_vec4 *colors)
{
    colors[TB_UI_COLOR_TEXT] = tb_look_rgb(TB_SOLARIZED_BASE1);
    colors[TB_UI_COLOR_TEXT_DIM] = tb_look_rgb(TB_SOLARIZED_BASE01);
    colors[TB_UI_COLOR_WINDOW] = tb_look_rgb(TB_SOLARIZED_BASE03);
    colors[TB_UI_COLOR_BORDER] = tb_look_rgb(0x14505e);
    colors[TB_UI_COLOR_TITLE] = tb_look_rgb(TB_SOLARIZED_BASE02);
    colors[TB_UI_COLOR_TITLE_ACTIVE] = tb_look_rgb(0x0a4050);
    colors[TB_UI_COLOR_FRAME] = tb_look_rgb(TB_SOLARIZED_BASE02);
    colors[TB_UI_COLOR_FRAME_HOT] = tb_look_rgb(0x0a4050);
    colors[TB_UI_COLOR_FRAME_ACTIVE] = tb_look_rgb(0x05303b);
    colors[TB_UI_COLOR_BUTTON] = tb_look_rgb(0x0b4654);
    colors[TB_UI_COLOR_BUTTON_HOT] = tb_look_rgb(0x11566a);
    colors[TB_UI_COLOR_BUTTON_ACTIVE] = tb_look_rgb(TB_SOLARIZED_BASE02);
    colors[TB_UI_COLOR_HEADER] = tb_look_rgb(TB_SOLARIZED_BASE02);
    colors[TB_UI_COLOR_HEADER_HOT] = tb_look_rgb(0x0d4a5a);
    colors[TB_UI_COLOR_ACCENT] = tb_look_rgb(TB_SOLARIZED_BLUE);
    colors[TB_UI_COLOR_ACCENT_HOT] = tb_look_rgb(0x4aa3e0);
    colors[TB_UI_COLOR_SELECTION] = tb_look_rgba(TB_SOLARIZED_BLUE, 0.38f);
    colors[TB_UI_COLOR_SCROLLBAR] = tb_look_rgba(0x000000, 0.15f);
    colors[TB_UI_COLOR_SCROLLBAR_GRAB] = tb_look_rgb(0x2a5560);
    colors[TB_UI_COLOR_SCROLLBAR_GRAB_HOT] = tb_look_rgb(TB_SOLARIZED_BASE01);
    colors[TB_UI_COLOR_SEPARATOR] = tb_look_rgb(0x0a3c49);
    colors[TB_UI_COLOR_POPUP] = tb_look_rgb(TB_SOLARIZED_BASE02);
    colors[TB_UI_COLOR_TABLE_ROW_ALTERNATE] = tb_look_rgba(0xffffff, 0.03f);
    colors[TB_UI_COLOR_SHADOW] = tb_look_rgba(0x000000, 0.40f);
}

static void tb_look_solarized_palette(tb_gui_appearance appearance, tb_ui_theme *palette)
{
    if (appearance == TB_GUI_APPEARANCE_DARK)
    {
        tb_look_solarized_dark(palette->colors);
    }
    else
    {
        tb_look_solarized_light(palette->colors);
    }
    tb_look_metrics(palette);
}

static void tb_look_solarized_styles(tb_theme *theme, const tb_ui_theme *palette,
                                     tb_gui_appearance appearance)
{
    const bool dark = appearance == TB_GUI_APPEARANCE_DARK;
    const tb_vec4 base3 = tb_look_rgb(TB_SOLARIZED_BASE3);

    tb_theme_fill_tool(theme, palette);
    tb_look_refine(theme, palette, dark ? tb_look_rgb(TB_SOLARIZED_BASE1) : base3, base3);
    tb_look_color(theme, "Switch", "background", 0,
                  dark ? tb_look_rgb(0x14505e) : tb_look_rgb(0xd6cfb6));
    tb_look_color(theme, "Switch", "border_color", 0,
                  dark ? tb_look_rgb(0x14505e) : tb_look_rgb(0xd6cfb6));
    tb_look_color(theme, "Segmented", "selected_background", 0,
                  dark ? tb_look_rgb(0x11566a) : base3);
    tb_look_color(theme, "Accent.Button", "text_color", 0, base3);
    tb_look_color(theme, "Notebook", "tab_selected_background", 0,
                  dark ? tb_look_rgb(0x11566a) : base3);
    tb_look_color(theme, "DockGroup", "tab_selected_background", 0,
                  dark ? tb_look_rgb(0x11566a) : base3);
}

static const tb_gui_look tb_gui_look_solarized = {.name = "solarized",
                                                  .title = "Solarized",
                                                  .version = 1,
                                                  .palette = tb_look_solarized_palette,
                                                  .styles = tb_look_solarized_styles};

/* ---------------------------------------------------------------------------
 * Classic: the flat tool themes, as the GUI is drawn by a palette alone.
 * ------------------------------------------------------------------------- */

static void tb_look_classic_palette(tb_gui_appearance appearance, tb_ui_theme *palette)
{
    const tb_ui_theme source =
        appearance == TB_GUI_APPEARANCE_DARK ? tb_ui_theme_dark() : tb_ui_theme_light();

    for (size_t color = 0; color < TB_UI_COLOR_COUNT; color++)
    {
        palette->colors[color] = source.colors[color];
    }
    palette->window_padding = source.window_padding;
    palette->frame_padding = source.frame_padding;
    palette->item_spacing = source.item_spacing;
    palette->indent = source.indent;
    palette->window_rounding = source.window_rounding;
    palette->frame_rounding = source.frame_rounding;
    palette->border = source.border;
    palette->scrollbar_width = source.scrollbar_width;
    palette->label_fraction = source.label_fraction;
    palette->tooltip_delay = source.tooltip_delay;
}

static void tb_look_classic_styles(tb_theme *theme, const tb_ui_theme *palette,
                                   tb_gui_appearance appearance)
{
    tb_theme_fill_tool(theme, palette);
    if (appearance == TB_GUI_APPEARANCE_LIGHT)
    {
        /* A tick reads white on the accent, as the light tool theme's. */
        tb_look_color(theme, "Checkbutton", "mark_color", 0, tb_look_rgb(0xffffff));
        tb_look_color(theme, "Checkbutton", "mark_color", TB_WIDGET_DISABLED,
                      palette->colors[TB_UI_COLOR_TEXT_DIM]);
    }
}

static const tb_gui_look tb_gui_look_classic = {.name = "classic",
                                                .title = "Classic",
                                                .version = 1,
                                                .palette = tb_look_classic_palette,
                                                .styles = tb_look_classic_styles};

/* ---------------------------------------------------------------------------
 * The registry, and the look a GUI is drawn by.
 * ------------------------------------------------------------------------- */

bool tb_gui_register_look(tb_gui *gui, const tb_gui_look *look)
{
    TB_ASSERT(gui != NULL);
    TB_ASSERT(look != NULL && look->name != NULL && look->palette != NULL && look->styles != NULL);
    if (tb_gui_find_look(gui, look->name) != NULL)
    {
        return false;
    }
    if (gui->look_count == gui->look_capacity)
    {
        gui->look_capacity = gui->look_capacity > 0 ? gui->look_capacity * 2 : 4;
        gui->looks = (const tb_gui_look **)tb_blocks_realloc(
            &gui->blocks, gui->looks, gui->look_capacity * sizeof(*gui->looks));
    }
    gui->looks[gui->look_count] = look;
    gui->look_count++;
    return true;
}

const tb_gui_look *tb_gui_find_look(const tb_gui *gui, const char *name)
{
    TB_ASSERT(gui != NULL);
    TB_ASSERT(name != NULL);
    for (size_t index = 0; index < gui->look_count; index++)
    {
        if (tb_str_equal(gui->looks[index]->name, name))
        {
            return gui->looks[index];
        }
    }
    return NULL;
}

size_t tb_gui_look_count(const tb_gui *gui)
{
    TB_ASSERT(gui != NULL);
    return gui->look_count;
}

const tb_gui_look *tb_gui_look_at(const tb_gui *gui, size_t index)
{
    TB_ASSERT(gui != NULL);
    return index < gui->look_count ? gui->looks[index] : NULL;
}

tb_gui_registry_result tb_gui_unregister_look(tb_gui *gui, const char *name)
{
    TB_ASSERT(gui != NULL);
    TB_ASSERT(name != NULL);
    size_t found = 0;

    while (found < gui->look_count && !tb_str_equal(gui->looks[found]->name, name))
    {
        found++;
    }
    if (found == gui->look_count)
    {
        return TB_GUI_REGISTRY_NOT_FOUND;
    }
    if (gui->look == gui->looks[found])
    {
        return TB_GUI_REGISTRY_IN_USE;
    }
    /* The others keep the order they were registered in. */
    for (size_t index = found; index + 1 < gui->look_count; index++)
    {
        gui->looks[index] = gui->looks[index + 1];
    }
    gui->look_count--;
    return TB_GUI_REGISTRY_OK;
}

bool tb_gui_set_look(tb_gui *gui, const char *name, tb_gui_appearance appearance)
{
    TB_ASSERT(gui != NULL);
    TB_ASSERT(name != NULL);
    const tb_gui_look *const look = tb_gui_find_look(gui, name);

    if (look == NULL || (size_t)appearance >= TB_GUI_APPEARANCE_COUNT)
    {
        return false;
    }
    gui->look = look;
    gui->appearance = appearance;
    look->palette(appearance, &gui->theme);
    tb_gui_styles_palette_changed(gui);
    return true;
}

const tb_gui_look *tb_gui_look_of(const tb_gui *gui)
{
    TB_ASSERT(gui != NULL);
    return gui->look;
}

tb_gui_appearance tb_gui_appearance_of(const tb_gui *gui)
{
    TB_ASSERT(gui != NULL);
    return gui->appearance;
}

bool tb_gui_set_appearance(tb_gui *gui, tb_gui_appearance appearance)
{
    TB_ASSERT(gui != NULL);
    if (gui->look == NULL)
    {
        return false;
    }
    return tb_gui_set_look(gui, gui->look->name, appearance);
}

bool tb_gui_follow_look_settings(tb_gui *gui, const tb_engine_settings *engine)
{
    TB_ASSERT(gui != NULL);
    TB_ASSERT(engine != NULL);
    const tb_gui_appearance appearance =
        tb_setting_choice(engine->user_interface.appearance) == (size_t)TB_GUI_APPEARANCE_DARK
            ? TB_GUI_APPEARANCE_DARK
            : TB_GUI_APPEARANCE_LIGHT;
    char name[TB_LOOK_NAME_CAPACITY] = {0};

    (void)tb_setting_text(engine->user_interface.look, name, sizeof(name));
    if (gui->look != NULL && tb_str_equal(gui->look->name, name) && gui->appearance == appearance)
    {
        return false;
    }
    if (tb_gui_set_look(gui, name, appearance))
    {
        return true;
    }
    if (gui->look != NULL && tb_str_equal(gui->look->name, TB_GUI_DEFAULT_LOOK) &&
        gui->appearance == appearance)
    {
        return false;
    }
    return tb_gui_set_look(gui, TB_GUI_DEFAULT_LOOK, appearance);
}

const char *tb_gui_appearance_name(tb_gui_appearance appearance)
{
    return (size_t)appearance < TB_GUI_APPEARANCE_COUNT ? tb_gui_appearance_names[appearance]
                                                        : "unknown";
}

tb_theme *tb_gui_make_default_theme(tb_gui *gui)
{
    tb_theme *const theme = tb_theme_make(&gui->blocks);

    if (gui->look != NULL)
    {
        gui->look->styles(theme, &gui->theme, gui->appearance);
    }
    else
    {
        tb_theme_fill_tool(theme, &gui->theme);
    }
    return theme;
}

/* The engine's own looks, in the order every GUI registers them. */
static const tb_gui_look *const tb_gui_engine_looks[] = {
    &tb_gui_look_badger, &tb_gui_look_solarized, &tb_gui_look_classic};
#define TB_GUI_ENGINE_LOOK_COUNT (sizeof(tb_gui_engine_looks) / sizeof(tb_gui_engine_looks[0]))

const tb_gui_look *tb_gui_engine_look(const char *name)
{
    TB_ASSERT(name != NULL);
    for (size_t index = 0; index < TB_GUI_ENGINE_LOOK_COUNT; index++)
    {
        if (tb_str_equal(tb_gui_engine_looks[index]->name, name))
        {
            return tb_gui_engine_looks[index];
        }
    }
    return NULL;
}

void tb_gui_register_looks(tb_gui *gui)
{
    for (size_t index = 0; index < TB_GUI_ENGINE_LOOK_COUNT; index++)
    {
        (void)tb_gui_register_look(gui, tb_gui_engine_looks[index]);
    }
}

void tb_gui_looks_free(tb_gui *gui)
{
    tb_blocks_free(&gui->blocks, gui->looks);
    gui->looks = NULL;
    gui->look_count = 0;
    gui->look_capacity = 0;
}
