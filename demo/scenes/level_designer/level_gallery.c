/* The gallery: every kind of widget that the editor itself has no use for,
 * so that all of them are seen in each look. */
#include "level_editor_internal.h"

/* Units across the gallery's text wraps at. */
#define GALLERY_WIDTH 330.0f

/* The gallery's canvas: bars drawn by hand, in the accent of the look. */
static void gallery_draw_chart(tb_widget widget, tb_gui_paint *paint, void *user)
{
    static const float bars[] = {0.35f, 0.6f, 0.45f, 0.8f, 0.55f, 0.95f, 0.7f};
    const tb_ui_theme *const palette = tb_gui_theme(widget.gui);
    const tb_canvas_rect rect = tb_gui_paint_rect(paint);
    const float inset = 8.0f;
    const float slot = (rect.width - 2.0f * inset) / (float)EDITOR_COUNT_OF(bars);

    (void)user;
    for (size_t index = 0; index < EDITOR_COUNT_OF(bars); index++)
    {
        const float height = (rect.height - 2.0f * inset) * bars[index];
        const tb_canvas_rect bar = {rect.x + inset + slot * (float)index + slot * 0.15f,
                                    rect.y + rect.height - inset - height, slot * 0.7f, height};
        tb_gui_paint_fill(paint, bar, 3.0f, palette->colors[TB_UI_COLOR_ACCENT]);
    }
}

static void gallery_on_scroll(const tb_gui_event *event, void *user)
{
    /* A scroll bar alone scrolls what its command says: here, itself. */
    float first = 0.0f;
    float last = 0.0f;

    (void)user;
    if (tb_scrollbar_get(event->widget, &first, &last))
    {
        (void)tb_scrollbar_set(event->widget, first, last);
    }
}

/* The gallery: every kind of widget that the tool itself has no use for,
 * so that all of them are seen in each look. */
tb_widget level_gallery_build(tb_gui *gui, tb_widget parent, const tb_image *picture, tb_var sample)
{
    static const char *const fruits[] = {"Apple", "Banana", "Cherry", "Damson", "Elderberry"};
    static const char *const items[] = {"Granite", "Basalt",   "Sandstone", "Limestone",
                                        "Marble",  "Obsidian", "Slate",     "Chalk"};
    const tb_widget scroll =
        tb_scrollframe(parent, TB_TEMPORARY(tb_scrollframe_desc, .no_xscroll = true));
    const tb_widget page = tb_frame(scroll, TB_TEMPORARY(tb_frame_desc, .padding = EDITOR_PAD));
    const tb_widget buttons =
        tb_labelframe(page, TB_TEMPORARY(tb_labelframe_desc, .text = "Buttons"));
    const tb_widget choices =
        tb_labelframe(page, TB_TEMPORARY(tb_labelframe_desc, .text = "Choices"));
    const tb_widget fields =
        tb_labelframe(page, TB_TEMPORARY(tb_labelframe_desc, .text = "Fields"));
    const tb_widget ranges =
        tb_labelframe(page, TB_TEMPORARY(tb_labelframe_desc, .text = "Ranges"));
    const tb_widget lists =
        tb_labelframe(page, TB_TEMPORARY(tb_labelframe_desc, .text = "Lists and pictures"));
    const tb_widget groups[] = {buttons, choices, fields, ranges, lists};
    const tb_var checked = tb_var_bool(gui, true);
    const tb_var radio = tb_var_string(gui, "b");
    const tb_var toggled = tb_var_bool(gui, true);
    const tb_var segment = tb_var_int(gui, 1);
    const tb_var typed = tb_var_string(gui, "");
    const tb_var secret = tb_var_string(gui, "badger");
    const tb_var count = tb_var_int(gui, 3);
    const tb_var fruit = tb_var_string(gui, "Cherry");
    const tb_widget heading = tb_label(page, TB_TEMPORARY(tb_label_desc, .text = "Widgets"));
    const tb_widget caption = tb_label(
        page, TB_TEMPORARY(tb_label_desc,
                           .text = "Every kind of widget, in the look chosen in the tool bar.",
                           .wrap_length = GALLERY_WIDTH - 4.0f * EDITOR_PAD));

    (void)tb_grid(page, TB_TEMPORARY(tb_grid_options, .sticky = TB_STICKY_NSEW));
    (void)tb_grid_column_configure(scroll, 0, TB_TEMPORARY(tb_grid_track, .weight = 1.0f));
    tb_widget_set_style(heading, "Heading.Label");
    tb_widget_set_style(caption, "Caption.Label");
    (void)tb_grid(heading, TB_TEMPORARY(tb_grid_options, .sticky = TB_STICKY_W));
    (void)tb_grid(caption, TB_TEMPORARY(tb_grid_options, .row = 1, .sticky = TB_STICKY_W,
                                        .pady = {0.0f, EDITOR_GAP}));
    (void)tb_grid(tb_separator(page, NULL),
                  TB_TEMPORARY(tb_grid_options, .row = 2, .sticky = TB_STICKY_EW,
                               .pady = {0.0f, EDITOR_PAD}));
    for (size_t index = 0; index < EDITOR_COUNT_OF(groups); index++)
    {
        (void)tb_grid(groups[index],
                      TB_TEMPORARY(tb_grid_options, .row = (int32_t)index + 3,
                                   .sticky = TB_STICKY_EW, .pady = {0.0f, EDITOR_PAD}));
    }
    (void)tb_grid_column_configure(page, 0, TB_TEMPORARY(tb_grid_track, .weight = 1.0f));

    /* Buttons: at rest, the one a window wants pressed, a tool bar's, and
     * one that cannot be pressed. */
    const tb_widget plain = tb_button(buttons, TB_TEMPORARY(tb_button_desc, .text = "Button"));
    const tb_widget accent = tb_button(buttons, TB_TEMPORARY(tb_button_desc, .text = "Accent"));
    const tb_widget flat = tb_button(buttons, TB_TEMPORARY(tb_button_desc, .text = "Tool"));
    const tb_widget off = tb_button(buttons, TB_TEMPORARY(tb_button_desc, .text = "Disabled"));
    tb_widget_set_style(accent, "Accent.Button");
    tb_widget_set_style(flat, "Tool.Button");
    tb_widget_set_enabled(off, false);
    (void)tb_tooltip(
        plain, TB_TEMPORARY(tb_tooltip_desc, .text = "A tooltip, shown once the mouse rests"));
    (void)tb_grid(plain, TB_TEMPORARY(tb_grid_options, .padx = {0.0f, EDITOR_GAP}));
    (void)tb_grid(accent, TB_TEMPORARY(tb_grid_options, .column = 1, .padx = {0.0f, EDITOR_GAP}));
    (void)tb_grid(flat, TB_TEMPORARY(tb_grid_options, .column = 2, .padx = {0.0f, EDITOR_GAP}));
    (void)tb_grid(off, TB_TEMPORARY(tb_grid_options, .column = 3));

    /* Choices. */
    (void)tb_grid(tb_checkbutton(choices, TB_TEMPORARY(tb_checkbutton_desc, .text = "Check button",
                                                       .variable = checked)),
                  TB_TEMPORARY(tb_grid_options, .sticky = TB_STICKY_W, .padx = {0.0f, EDITOR_PAD},
                               .pady = {0.0f, EDITOR_GAP}));
    (void)tb_grid(
        tb_switch(choices, TB_TEMPORARY(tb_switch_desc, .text = "Switch", .variable = toggled)),
        TB_TEMPORARY(tb_grid_options, .column = 1, .sticky = TB_STICKY_W,
                     .pady = {0.0f, EDITOR_GAP}));
    (void)tb_grid(
        tb_radiobutton(choices, TB_TEMPORARY(tb_radiobutton_desc, .text = "Radio one",
                                             .variable = radio, .value = "a")),
        TB_TEMPORARY(tb_grid_options, .row = 1, .sticky = TB_STICKY_W, .pady = {0.0f, EDITOR_GAP}));
    (void)tb_grid(tb_radiobutton(choices, TB_TEMPORARY(tb_radiobutton_desc, .text = "Radio two",
                                                       .variable = radio, .value = "b")),
                  TB_TEMPORARY(tb_grid_options, .row = 1, .column = 1, .sticky = TB_STICKY_W,
                               .pady = {0.0f, EDITOR_GAP}));
    (void)tb_grid(
        tb_segmented(choices, TB_TEMPORARY(tb_segmented_desc, .values = "Day\nWeek\nMonth",
                                           .variable = segment)),
        TB_TEMPORARY(tb_grid_options, .row = 2, .column_span = 2, .sticky = TB_STICKY_W));
    (void)tb_grid_column_configure(choices, 1, TB_TEMPORARY(tb_grid_track, .weight = 1.0f));

    /* Fields. */
    (void)editor_label(fields, "Entry", NULL, 0, 0);
    editor_field(tb_entry(fields, TB_TEMPORARY(tb_entry_desc, .variable = typed,
                                               .placeholder = "Type here", .width = 14)),
                 0);
    (void)editor_label(fields, "Password", NULL, 1, 0);
    editor_field(tb_entry(fields, TB_TEMPORARY(tb_entry_desc, .variable = secret,
                                               .show = "\xe2\x80\xa2", .width = 14)),
                 1);
    (void)editor_label(fields, "Spin box", NULL, 2, 0);
    editor_field(tb_spinbox(fields, TB_TEMPORARY(tb_spinbox_desc, .variable = count, .from = 0.0f,
                                                 .to = 10.0f, .increment = 1.0f, .width = 8)),
                 2);
    (void)editor_label(fields, "Combo box", NULL, 3, 0);
    editor_field(tb_combobox(fields, TB_TEMPORARY(tb_combobox_desc, .values = fruits,
                                                  .value_count = EDITOR_COUNT_OF(fruits),
                                                  .variable = fruit, .width = 12)),
                 3);
    (void)editor_label(fields, "Text", NULL, 4, 0);
    editor_field(
        tb_text_box(fields, TB_TEMPORARY(tb_text_box_desc,
                                         .text = "Several lines of text,\nwrapped at "
                                                 "the box's width, and scrolled.",
                                         .width = 14, .height = 3, .wrap = TB_TEXT_WRAP_WORD)),
        4);
    (void)tb_grid_column_configure(fields, 1, TB_TEMPORARY(tb_grid_track, .weight = 1.0f));

    /* Ranges: a slider, a bar that follows it, one that only says work goes
     * on, and a scroll bar alone. */
    (void)editor_label(ranges, "Scale", NULL, 0, 0);
    editor_field(
        tb_scale(ranges, TB_TEMPORARY(tb_scale_desc, .variable = sample, .from = 0.0f, .to = 100.0f,
                                      .resolution = 1.0f, .show_value = true, .format = "%.0f%%")),
        0);
    (void)editor_label(ranges, "Progress", NULL, 1, 0);
    editor_field(tb_progressbar(ranges, TB_TEMPORARY(tb_progressbar_desc, .variable = sample,
                                                     .maximum = 100.0f)),
                 1);
    (void)editor_label(ranges, "Working", NULL, 2, 0);
    editor_field(tb_progressbar(
                     ranges, TB_TEMPORARY(tb_progressbar_desc, .mode = TB_PROGRESS_INDETERMINATE)),
                 2);
    (void)editor_label(ranges, "Scroll bar", NULL, 3, 0);
    const tb_widget bar =
        tb_scrollbar(ranges, TB_TEMPORARY(tb_scrollbar_desc, .orient = TB_GUI_ORIENT_HORIZONTAL,
                                          .command = gallery_on_scroll));
    (void)tb_scrollbar_set(bar, 0.2f, 0.6f);
    editor_field(bar, 3);
    (void)tb_grid_column_configure(ranges, 1, TB_TEMPORARY(tb_grid_track, .weight = 1.0f));

    /* A list, an image and a canvas. */
    const tb_widget list = tb_listbox(
        lists, TB_TEMPORARY(tb_listbox_desc, .selectmode = TB_LISTBOX_EXTENDED, .height = 5,
                            .items = items, .item_count = EDITOR_COUNT_OF(items)));
    const tb_widget shown = tb_image_widget(
        lists, TB_TEMPORARY(tb_image_widget_desc, .image = picture, .fit = TB_IMAGE_FIT_CONTAIN,
                            .width = 72.0f, .height = 72.0f));
    const tb_widget chart = tb_canvas_widget(
        lists, TB_TEMPORARY(tb_canvas_widget_desc, .width = 110.0f, .height = 72.0f,
                            .background = true, .draw = gallery_draw_chart, .user = NULL));
    (void)tb_listbox_select(list, 1, true);
    (void)tb_grid(list, TB_TEMPORARY(tb_grid_options, .column_span = 2, .sticky = TB_STICKY_EW,
                                     .pady = {0.0f, EDITOR_GAP}));
    (void)tb_grid(shown, TB_TEMPORARY(tb_grid_options, .row = 1, .sticky = TB_STICKY_W,
                                      .padx = {0.0f, EDITOR_GAP}));
    (void)tb_grid(chart,
                  TB_TEMPORARY(tb_grid_options, .row = 1, .column = 1, .sticky = TB_STICKY_EW));
    (void)tb_grid_column_configure(lists, 1, TB_TEMPORARY(tb_grid_track, .weight = 1.0f));
    return scroll;
}
