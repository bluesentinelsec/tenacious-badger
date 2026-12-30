/* The retained GUI's updates, timed over the scenes of the GUI competency
 * benchmark: many visible buttons and labels, many logical widgets behind a
 * scroll frame, a list of a hundred thousand items, a table of as many
 * rows over a data source and a tree of ten thousand, widgets that change
 * every frame, layout on every frame, widgets made and destroyed, two
 * heads-up displays and an editor's window.
 *
 * One operation is one tb_gui_update(): input, layout, and the commands
 * built, which is what a frame costs the CPU before the renderer draws.
 * After the harness's lines, each scene is run once more and its frames'
 * times are printed in percentiles, with the commands and the allocations
 * of a frame, so that a spike or an allocation shows where a mean hides it.
 *
 * The budgets of a GUI in a game at 60 frames a second, on the reference
 * machine in a release build: a basic HUD in 0.25 ms, a complex one in
 * 1 ms, an editor's window in 2 ms, and no allocation in a frame once the
 * GUI is warm (docs/gui.md, "Performance"). */
#include "tb_bench.h"

#include "badger/fmt.h"
#include "badger/font_catalog.h"
#include "badger/gui.h"
#include "badger/memory.h"
#include "badger/ui.h"
#include "badger/viewport.h"
#include "badger/window.h"
#include "level_editor.h"

/* The RPG interface demo's game and screens: a whole game's interface, as
 * a game ships it. */
#include "rpg_screens.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* The frame every scene is laid out in: 1080p at a scale of 1. */
#define GUI_BENCH_WIDTH 1920u
#define GUI_BENCH_HEIGHT 1080u
/* Updates one timed run makes, and the frames whose times are sorted. */
#define GUI_BENCH_FRAMES ((size_t)120)
#define GUI_BENCH_SAMPLES ((size_t)600)
/* Frames before the samples, which fill caches and grow buffers. */
#define GUI_BENCH_WARM_FRAMES ((size_t)30)
#define GUI_BENCH_MOST_WIDGETS ((size_t)256)

typedef struct gui_bench gui_bench;

typedef struct gui_bench_scene
{
    const char *name;
    void (*build)(gui_bench *bench, tb_widget root);
    void (*act)(gui_bench *bench, size_t frame); /* NULL: the GUI is at rest */
    size_t size;                                 /* what the scene counts: widgets, items */
} gui_bench_scene;

struct gui_bench
{
    tb_bench *harness;
    tb_font_catalog *catalog;
    tb_ui_fonts fonts;
    tb_gui *gui;
    const gui_bench_scene *scene;
    size_t size;  /* the scene's, or less in quick mode */
    size_t frame; /* counted across runs, so that motion goes on */
    /* What a scene's `act` changes each frame. */
    tb_widget widgets[GUI_BENCH_MOST_WIDGETS];
    size_t widget_count;
    tb_widget list;
    tb_widget scroller;
    tb_widget tree;
    tb_widget table;
    tb_widget text;
    bool table_descending; /* which way the table's next sort goes */
    level_editor *editor;  /* the level editor's scenes' */
    tb_var values[8];
    rpg_state game; /* the RPG interface demo's, and its screens */
    rpg_ui *screens;
};

/* ---------------------------------------------------------------------------
 * Helpers.
 * ------------------------------------------------------------------------- */

static tb_widget grid_at(tb_widget widget, int32_t row, int32_t column, uint32_t sticky)
{
    (void)tb_grid(widget,
                  TB_TEMPORARY(tb_grid_options, .row = row, .column = column, .sticky = sticky));
    return widget;
}

static void remember(gui_bench *bench, tb_widget widget)
{
    if (bench->widget_count < GUI_BENCH_MOST_WIDGETS)
    {
        bench->widgets[bench->widget_count] = widget;
        bench->widget_count++;
    }
}

/* Move the mouse along a diagonal that crosses the frame, a little a frame. */
static void move_mouse(gui_bench *bench, size_t frame)
{
    const double along = (double)(frame % 240) / 240.0;
    tb_window_event event = {.type = TB_WINDOW_EVENT_MOUSE_MOVED};

    event.pixel_x = 40.0 + along * ((double)GUI_BENCH_WIDTH - 80.0);
    event.pixel_y = 40.0 + along * ((double)GUI_BENCH_HEIGHT - 80.0);
    event.x = event.pixel_x;
    event.y = event.pixel_y;
    tb_gui_feed_event(bench->gui, &event);
}

/* ---------------------------------------------------------------------------
 * Scenes: many widgets.
 * ------------------------------------------------------------------------- */

/* Buttons in a grid of 40 columns: a thousand fill the frame. */
static void build_buttons(gui_bench *bench, tb_widget root)
{
    char text[24] = {0};

    for (size_t index = 0; index < bench->size; index++)
    {
        (void)tb_fmt_buffer(text, sizeof(text), "B%zu", index);
        (void)grid_at(tb_button(root, TB_TEMPORARY(tb_button_desc, .text = text)),
                      (int32_t)(index / 40), (int32_t)(index % 40), TB_STICKY_NSEW);
    }
}

static void build_labels(gui_bench *bench, tb_widget root)
{
    char text[24] = {0};

    for (size_t index = 0; index < bench->size; index++)
    {
        (void)tb_fmt_buffer(text, sizeof(text), "Label %zu", index);
        (void)grid_at(tb_label(root, TB_TEMPORARY(tb_label_desc, .text = text)),
                      (int32_t)(index / 25), (int32_t)(index % 25), TB_STICKY_W);
    }
}

/* Ten thousand labels and buttons in a scroll frame, a few hundred seen. */
static void build_logical(gui_bench *bench, tb_widget root)
{
    const tb_widget scroller = tb_scrollframe(root, TB_TEMPORARY_ZERO(tb_scrollframe_desc));
    char text[32] = {0};

    (void)tb_grid_row_configure(root, 0, TB_TEMPORARY(tb_grid_track, .weight = 1.0f));
    (void)tb_grid_column_configure(root, 0, TB_TEMPORARY(tb_grid_track, .weight = 1.0f));
    (void)grid_at(scroller, 0, 0, TB_STICKY_NSEW);
    for (size_t index = 0; index < bench->size; index++)
    {
        const int32_t row = (int32_t)(index / 10);
        const int32_t column = (int32_t)(index % 10);

        (void)tb_fmt_buffer(text, sizeof(text), "Row %d, %d", row, column);
        if (column % 2 == 0)
        {
            (void)grid_at(tb_label(scroller, TB_TEMPORARY(tb_label_desc, .text = text)), row,
                          column, TB_STICKY_W);
        }
        else
        {
            (void)grid_at(tb_button(scroller, TB_TEMPORARY(tb_button_desc, .text = text)), row,
                          column, TB_STICKY_EW);
        }
    }
    bench->scroller = scroller;
}

static void act_scroll(gui_bench *bench, size_t frame)
{
    (void)tb_widget_scroll_to(bench->scroller,
                              TB_LITERAL(tb_vec2){0.0f, (float)(frame % 2000) * 12.0f});
}

static void build_list(gui_bench *bench, tb_widget root)
{
    char text[40] = {0};

    bench->list =
        tb_listbox(root, TB_TEMPORARY(tb_listbox_desc, .selectmode = TB_LISTBOX_EXTENDED));
    (void)tb_grid_row_configure(root, 0, TB_TEMPORARY(tb_grid_track, .weight = 1.0f));
    (void)tb_grid_column_configure(root, 0, TB_TEMPORARY(tb_grid_track, .weight = 1.0f));
    (void)grid_at(bench->list, 0, 0, TB_STICKY_NSEW);
    for (size_t index = 0; index < bench->size; index++)
    {
        (void)tb_fmt_buffer(text, sizeof(text), "Item %zu of the list", index);
        (void)tb_listbox_insert(bench->list, SIZE_MAX, text);
    }
}

static void act_list(gui_bench *bench, size_t frame)
{
    (void)tb_listbox_see(bench->list, (frame * 37) % bench->size);
}

/* ---------------------------------------------------------------------------
 * Scenes: a table over a data source, and a tree of many items.
 * ------------------------------------------------------------------------- */

/* A record's number, scattered, so that sorting by it moves every row. */
static uint32_t record_value(size_t row)
{
    return (uint32_t)(((uint64_t)row * 2654435761u) % 1000000u);
}

static size_t records_count(void *user)
{
    const gui_bench *const bench = (const gui_bench *)user;
    return bench->size;
}

static tb_text records_cell(void *user, size_t row, size_t column, char *buffer, size_t capacity)
{
    (void)user;
    if (column == 0)
    {
        return tb_text_make(buffer, tb_fmt_buffer(buffer, capacity, "Record %zu", row));
    }
    if (column == 1)
    {
        return tb_text_make(buffer, tb_fmt_buffer(buffer, capacity, "%u", record_value(row)));
    }
    return TB_TEXT("ready");
}

static int records_compare(void *user, size_t left, size_t right, size_t column)
{
    (void)user;
    if (column == 1)
    {
        const uint32_t first = record_value(left);
        const uint32_t second = record_value(right);
        return (first > second) - (first < second);
    }
    return (left > right) - (left < right);
}

/* A hundred thousand records in three columns, none of them a widget nor
 * copied: the table asks for the cells in view. */
static void build_table(gui_bench *bench, tb_widget root)
{
    bench->table =
        tb_table_view(root, TB_TEMPORARY(tb_table_view_desc,
                                         .source = {.user = bench,
                                                    .row_count = records_count,
                                                    .cell_text = records_cell,
                                                    .compare = records_compare},
                                         .selectmode = TB_LISTBOX_EXTENDED, .striped = true));
    (void)tb_grid_row_configure(root, 0, TB_TEMPORARY(tb_grid_track, .weight = 1.0f));
    (void)tb_grid_column_configure(root, 0, TB_TEMPORARY(tb_grid_track, .weight = 1.0f));
    (void)grid_at(bench->table, 0, 0, TB_STICKY_NSEW);
    (void)tb_table_view_add_column(
        bench->table,
        TB_TEMPORARY(tb_table_view_column_desc, .heading = "Record", .width = 400.0f));
    (void)tb_table_view_add_column(bench->table,
                                   TB_TEMPORARY(tb_table_view_column_desc, .heading = "Value",
                                                .width = 200.0f, .align = TB_FONT_ALIGN_RIGHT));
    (void)tb_table_view_add_column(
        bench->table, TB_TEMPORARY(tb_table_view_column_desc, .heading = "State", .width = 200.0f));
}

static void act_table(gui_bench *bench, size_t frame)
{
    (void)tb_table_view_see(bench->table, (frame * 37) % bench->size);
}

/* Ten thousand items in a hundred groups, all open. */
static void build_tree(gui_bench *bench, tb_widget root)
{
    char text[40] = {0};

    bench->tree =
        tb_treeview(root, TB_TEMPORARY(tb_treeview_desc, .height = 30, .heading = "Scene"));
    (void)tb_grid_row_configure(root, 0, TB_TEMPORARY(tb_grid_track, .weight = 1.0f));
    (void)tb_grid_column_configure(root, 0, TB_TEMPORARY(tb_grid_track, .weight = 1.0f));
    (void)grid_at(bench->tree, 0, 0, TB_STICKY_NSEW);
    for (size_t group = 0; group < bench->size / 100; group++)
    {
        (void)tb_fmt_buffer(text, sizeof(text), "Group %zu", group);
        const tb_tree_item parent =
            tb_treeview_insert(bench->tree, TB_TREE_ROOT, SIZE_MAX,
                               TB_TEMPORARY(tb_tree_item_desc, .text = text, .open = true));
        for (size_t item = 0; item < 99; item++)
        {
            (void)tb_fmt_buffer(text, sizeof(text), "Actor %zu", group * 99 + item);
            (void)tb_treeview_insert(bench->tree, parent, SIZE_MAX,
                                     TB_TEMPORARY(tb_tree_item_desc, .text = text));
        }
    }
}

static void act_tree(gui_bench *bench, size_t frame)
{
    const tb_gui_value offset = tb_gui_float((float)((frame * 53) % (bench->size * 20)));

    (void)tb_widget_set(bench->tree, "offset", &offset);
}

/* ---------------------------------------------------------------------------
 * Scenes: widgets that change.
 * ------------------------------------------------------------------------- */

/* A hundred bars whose values move every frame: what animated widgets cost
 * before the GUI animates anything by itself. */
static void build_bars(gui_bench *bench, tb_widget root)
{
    for (size_t index = 0; index < bench->size; index++)
    {
        const tb_widget bar = tb_progressbar(
            root, TB_TEMPORARY(tb_progressbar_desc, .maximum = 100.0f, .length = 160.0f));

        (void)grid_at(bar, (int32_t)(index / 10), (int32_t)(index % 10), 0);
        remember(bench, bar);
    }
}

static void act_bars(gui_bench *bench, size_t frame)
{
    for (size_t index = 0; index < bench->widget_count; index++)
    {
        const tb_gui_value value = tb_gui_float((float)((frame * 3 + index * 7) % 100));

        (void)tb_widget_set(bench->widgets[index], "value", &value);
    }
}

/* A hundred buttons that the GUI animates itself: each fades, slides and
 * pulses for ever, so three hundred animations run and every widget is
 * drawn other than as it is laid out. */
static void build_animated(gui_bench *bench, tb_widget root)
{
    for (size_t index = 0; index < bench->size; index++)
    {
        const tb_widget button = tb_button(root, TB_TEMPORARY(tb_button_desc, .text = "Unit"));
        const double seconds = 0.4 + 0.01 * (double)(index % 37);

        (void)grid_at(button, (int32_t)(index / 10), (int32_t)(index % 10), 0);
        (void)tb_widget_animate(button, TB_TEMPORARY(tb_animation_desc, .property = "opacity",
                                                     .to = tb_gui_float(0.3f), .duration = seconds,
                                                     .repeat = -1, .yoyo = true));
        (void)tb_widget_animate(button,
                                TB_TEMPORARY(tb_animation_desc, .property = "shift",
                                             .to = tb_gui_vec2(TB_LITERAL(tb_vec2){12.0f, 4.0f}),
                                             .duration = seconds * 1.3, .ease = TB_GUI_EASE_IN_OUT,
                                             .repeat = -1, .yoyo = true));
        (void)tb_widget_animate(
            button, TB_TEMPORARY(tb_animation_desc, .property = "scale", .to = tb_gui_float(1.15f),
                                 .duration = seconds * 0.7, .repeat = -1, .yoyo = true));
    }
}

/* A hundred labels given other text every frame: rapid changes of state,
 * each of which may change a size and so a layout. */
static void build_retitled(gui_bench *bench, tb_widget root)
{
    for (size_t index = 0; index < bench->size; index++)
    {
        const tb_widget label = tb_label(root, TB_TEMPORARY(tb_label_desc, .text = "Unit"));

        (void)grid_at(label, (int32_t)(index / 10), (int32_t)(index % 10), TB_STICKY_W);
        remember(bench, label);
    }
}

static void act_retitle(gui_bench *bench, size_t frame)
{
    char text[32] = {0};

    for (size_t index = 0; index < bench->widget_count; index++)
    {
        (void)tb_fmt_buffer(text, sizeof(text), "Unit %zu", (frame * 13 + index) % 1000);
        (void)tb_widget_set_text(bench->widgets[index], text);
    }
}

/* ---------------------------------------------------------------------------
 * Scenes: heads-up displays.
 * ------------------------------------------------------------------------- */

static tb_widget hud_corner(tb_widget root, int32_t row, int32_t column, uint32_t sticky)
{
    const tb_widget corner = tb_frame(root, TB_TEMPORARY(tb_frame_desc, .padding = 8.0f));

    (void)tb_grid(corner,
                  TB_TEMPORARY(tb_grid_options, .row = row, .column = column, .sticky = sticky));
    return corner;
}

static void hud_grid(tb_widget root)
{
    for (size_t index = 0; index < 3; index++)
    {
        (void)tb_grid_row_configure(root, index, TB_TEMPORARY(tb_grid_track, .weight = 1.0f));
        (void)tb_grid_column_configure(root, index, TB_TEMPORARY(tb_grid_track, .weight = 1.0f));
    }
}

/* Health and stamina, their numbers, an objective and a hot bar of six. */
static void build_hud_basic(gui_bench *bench, tb_widget root)
{
    hud_grid(root);
    const tb_widget vitals = hud_corner(root, 0, 0, TB_STICKY_N | TB_STICKY_W);
    const tb_widget goal = hud_corner(root, 0, 2, TB_STICKY_N | TB_STICKY_E);
    const tb_widget bar = hud_corner(root, 2, 1, TB_STICKY_S);

    for (int32_t index = 0; index < 2; index++)
    {
        const tb_widget meter = tb_progressbar(
            vitals, TB_TEMPORARY(tb_progressbar_desc, .maximum = 100.0f, .length = 240.0f));
        const tb_widget number = tb_label(vitals, TB_TEMPORARY(tb_label_desc, .text = "100"));

        (void)grid_at(meter, index, 0, 0);
        (void)grid_at(number, index, 1, TB_STICKY_W);
        remember(bench, meter);
        remember(bench, number);
    }
    (void)grid_at(tb_label(goal, TB_TEMPORARY(tb_label_desc, .text = "Reach the finish")), 0, 0, 0);
    for (int32_t index = 0; index < 6; index++)
    {
        (void)grid_at(tb_button(bar, TB_TEMPORARY(tb_button_desc, .text = "Item")), 0, index, 0);
    }
}

static void act_hud_basic(gui_bench *bench, size_t frame)
{
    char text[16] = {0};

    for (size_t index = 0; index + 1 < bench->widget_count && index < 4; index += 2)
    {
        const size_t amount = (frame + index * 17) % 100;
        const tb_gui_value value = tb_gui_float((float)amount);

        (void)tb_widget_set(bench->widgets[index], "value", &value);
        (void)tb_fmt_buffer(text, sizeof(text), "%zu", amount);
        (void)tb_widget_set_text(bench->widgets[index + 1], text);
    }
}

static void draw_minimap(tb_widget widget, tb_gui_paint *paint, void *user)
{
    const tb_canvas_rect rect = tb_gui_paint_rect(paint);
    const gui_bench *const bench = (const gui_bench *)user;

    (void)widget;
    tb_gui_paint_fill(paint, rect, 6.0f, TB_LITERAL(tb_vec4){0.05f, 0.08f, 0.1f, 0.8f});
    for (size_t index = 0; index < 40; index++)
    {
        const float x = rect.x + (float)((index * 53 + bench->frame) % 180) + 6.0f;
        const float y = rect.y + (float)((index * 31 + bench->frame / 2) % 180) + 6.0f;

        tb_gui_paint_fill(paint, TB_LITERAL(tb_canvas_rect){x, y, 4.0f, 4.0f}, 2.0f,
                          TB_LITERAL(tb_vec4){0.9f, 0.3f, 0.3f, 1.0f});
    }
}

/* Vitals, ten abilities with their cooldowns, a minimap of forty marks,
 * eight objectives, six notices, a dozen effects, a hot bar of ten and
 * four counters: about a hundred widgets, a third of them changing. */
static void build_hud_complex(gui_bench *bench, tb_widget root)
{
    char text[32] = {0};

    hud_grid(root);
    build_hud_basic(bench, root);
    const tb_widget map = hud_corner(root, 2, 2, TB_STICKY_S | TB_STICKY_E);
    const tb_widget quests = hud_corner(root, 1, 2, TB_STICKY_E);
    const tb_widget notices = hud_corner(root, 1, 0, TB_STICKY_W);
    const tb_widget skills = hud_corner(root, 2, 0, TB_STICKY_S | TB_STICKY_W);
    const tb_widget effects = hud_corner(root, 0, 1, TB_STICKY_N);

    (void)grid_at(
        tb_canvas_widget(map, TB_TEMPORARY(tb_canvas_widget_desc, .width = 192.0f, .height = 192.0f,
                                           .draw = draw_minimap, .user = bench)),
        0, 0, 0);
    for (int32_t index = 0; index < 8; index++)
    {
        (void)tb_fmt_buffer(text, sizeof(text), "Objective %d: 0 of 5", index + 1);
        const tb_widget quest = tb_label(quests, TB_TEMPORARY(tb_label_desc, .text = text));
        (void)grid_at(quest, index, 0, TB_STICKY_W);
        remember(bench, quest);
    }
    for (int32_t index = 0; index < 6; index++)
    {
        (void)grid_at(tb_label(notices, TB_TEMPORARY(tb_label_desc, .text = "You picked up a key")),
                      index, 0, TB_STICKY_W);
    }
    for (int32_t index = 0; index < 10; index++)
    {
        const tb_widget cooldown = tb_progressbar(
            skills, TB_TEMPORARY(tb_progressbar_desc, .maximum = 100.0f, .length = 56.0f));

        (void)grid_at(tb_button(skills, TB_TEMPORARY(tb_button_desc, .text = "Q")), 0, index, 0);
        (void)grid_at(cooldown, 1, index, 0);
        remember(bench, cooldown);
    }
    for (int32_t index = 0; index < 12; index++)
    {
        (void)grid_at(tb_label(effects, TB_TEMPORARY(tb_label_desc, .text = "+")), 0, index, 0);
    }
    for (int32_t index = 0; index < 4; index++)
    {
        const tb_widget counter = tb_label(effects, TB_TEMPORARY(tb_label_desc, .text = "0"));
        (void)grid_at(counter, 1, index * 3, 0);
        remember(bench, counter);
    }
}

static void act_hud_complex(gui_bench *bench, size_t frame)
{
    char text[32] = {0};

    act_hud_basic(bench, frame);
    bench->frame = frame;
    /* After the four of the vitals: eight objectives, ten cooldowns, four
     * counters. An objective changes now and then; the rest every frame. */
    for (size_t index = 4; index < bench->widget_count; index++)
    {
        const size_t place = index - 4;

        if (place < 8)
        {
            if (frame % 30 == place)
            {
                (void)tb_fmt_buffer(text, sizeof(text), "Objective %zu: %zu of 5", place + 1,
                                    (frame / 30) % 6);
                (void)tb_widget_set_text(bench->widgets[index], text);
            }
        }
        else if (place < 18)
        {
            const tb_gui_value value = tb_gui_float((float)((frame * 2 + place * 9) % 100));
            (void)tb_widget_set(bench->widgets[index], "value", &value);
        }
        else
        {
            (void)tb_fmt_buffer(text, sizeof(text), "%zu", frame * (place - 17));
            (void)tb_widget_set_text(bench->widgets[index], text);
        }
    }
}

/* ---------------------------------------------------------------------------
 * Scenes: an editor's window.
 * ------------------------------------------------------------------------- */

static void draw_viewport(tb_widget widget, tb_gui_paint *paint, void *user)
{
    const tb_canvas_rect rect = tb_gui_paint_rect(paint);

    (void)widget;
    (void)user;
    tb_gui_paint_fill(paint, rect, 0.0f, TB_LITERAL(tb_vec4){0.12f, 0.13f, 0.15f, 1.0f});
    for (int32_t line = 0; line < 24; line++)
    {
        const float x = rect.x + rect.width * (float)line / 24.0f;
        tb_gui_paint_line(paint, TB_LITERAL(tb_vec2){x, rect.y},
                          TB_LITERAL(tb_vec2){x, rect.y + rect.height}, 1.0f,
                          TB_LITERAL(tb_vec4){0.3f, 0.3f, 0.3f, 1.0f});
    }
}

static tb_widget editor_inspector(gui_bench *bench, tb_widget parent)
{
    const tb_widget form = tb_frame(parent, TB_TEMPORARY(tb_frame_desc, .padding = 8.0f));
    char text[24] = {0};

    for (int32_t row = 0; row < 30; row++)
    {
        (void)tb_fmt_buffer(text, sizeof(text), "Property %d", row);
        (void)grid_at(tb_label(form, TB_TEMPORARY(tb_label_desc, .text = text)), row, 0,
                      TB_STICKY_W);
        if (row % 3 == 0)
        {
            (void)grid_at(tb_entry(form, TB_TEMPORARY(tb_entry_desc, .text = "value", .width = 16)),
                          row, 1, TB_STICKY_EW);
        }
        else if (row % 3 == 1)
        {
            (void)grid_at(tb_spinbox(form, TB_TEMPORARY(tb_spinbox_desc, .to = 100.0f, .width = 8)),
                          row, 1, TB_STICKY_W);
        }
        else
        {
            (void)grid_at(
                tb_checkbutton(form, TB_TEMPORARY(tb_checkbutton_desc, .text = "Enabled")), row, 1,
                TB_STICKY_W);
        }
    }
    (void)bench;
    return form;
}

/* A menu bar, a tool bar, a tree of two thousand items beside a viewport
 * and an inspector of thirty rows, a log of five thousand lines, and a
 * status bar: about a hundred and fifty widgets over much data. */
static void build_editor(gui_bench *bench, tb_widget root)
{
    const tb_widget menus = tb_menubar(root);
    const tb_widget tools = tb_toolbar(root);
    const tb_widget split = tb_panedwindow(root, TB_TEMPORARY_ZERO(tb_panedwindow_desc));
    const tb_widget status = tb_statusbar(root);
    static const char *const titles[] = {"&File", "&Edit", "&View", "&Scene", "&Help"};
    char text[40] = {0};

    (void)tb_grid_column_configure(root, 0, TB_TEMPORARY(tb_grid_track, .weight = 1.0f));
    (void)tb_grid_row_configure(root, 2, TB_TEMPORARY(tb_grid_track, .weight = 1.0f));
    (void)grid_at(menus, 0, 0, TB_STICKY_EW);
    (void)grid_at(tools, 1, 0, TB_STICKY_EW);
    (void)grid_at(split, 2, 0, TB_STICKY_NSEW);
    (void)grid_at(status, 3, 0, TB_STICKY_EW);
    for (size_t title = 0; title < 5; title++)
    {
        const tb_widget menu = tb_menu(menus);

        for (int32_t item = 0; item < 8; item++)
        {
            (void)tb_fmt_buffer(text, sizeof(text), "Command %d", item);
            (void)tb_menu_add(menu, TB_TEMPORARY(tb_menu_item_desc, .label = text));
        }
        (void)tb_menubar_add(menus, titles[title], menu);
    }
    for (int32_t tool = 0; tool < 12; tool++)
    {
        (void)grid_at(tb_button(tools, TB_TEMPORARY(tb_button_desc, .text = "Tool")), 0, tool, 0);
    }

    bench->tree = tb_treeview(split, TB_TEMPORARY(tb_treeview_desc, .heading = "Scene"));
    (void)tb_treeview_add_column(
        bench->tree, TB_TEMPORARY(tb_treeview_column_desc, .heading = "Kind", .width = 80.0f));
    for (size_t group = 0; group < bench->size / 20; group++)
    {
        (void)tb_fmt_buffer(text, sizeof(text), "Group %zu", group);
        const tb_tree_item parent =
            tb_treeview_insert(bench->tree, TB_TREE_ROOT, SIZE_MAX,
                               TB_TEMPORARY(tb_tree_item_desc, .text = text, .open = true));
        for (size_t item = 0; item < 19; item++)
        {
            (void)tb_fmt_buffer(text, sizeof(text), "Actor %zu", group * 19 + item);
            (void)tb_treeview_insert(
                bench->tree, parent, SIZE_MAX,
                TB_TEMPORARY(tb_tree_item_desc, .text = text,
                             .values = TB_TEMPORARY_ARRAY(const char *, "Mesh"), .value_count = 1));
        }
    }
    (void)tb_panedwindow_add(split, bench->tree, TB_TEMPORARY(tb_pane_options, .weight = 1.0f));

    const tb_widget middle =
        tb_panedwindow(split, TB_TEMPORARY(tb_panedwindow_desc, .orient = TB_GUI_ORIENT_VERTICAL));
    (void)tb_panedwindow_add(
        middle,
        tb_canvas_widget(middle, TB_TEMPORARY(tb_canvas_widget_desc, .draw = draw_viewport)),
        TB_TEMPORARY(tb_pane_options, .weight = 3.0f));
    bench->list = tb_listbox(middle, TB_TEMPORARY_ZERO(tb_listbox_desc));
    for (size_t line = 0; line < bench->size * 5 / 2; line++)
    {
        (void)tb_fmt_buffer(text, sizeof(text), "[info] line %zu of the log", line);
        (void)tb_listbox_insert(bench->list, SIZE_MAX, text);
    }
    (void)tb_panedwindow_add(middle, bench->list, TB_TEMPORARY(tb_pane_options, .weight = 1.0f));
    (void)tb_panedwindow_add(split, middle, TB_TEMPORARY(tb_pane_options, .weight = 3.0f));

    const tb_widget book = tb_notebook(split, TB_TEMPORARY_ZERO(tb_notebook_desc));
    (void)tb_notebook_add(book, editor_inspector(bench, book), "Inspector");
    (void)tb_notebook_add(book, editor_inspector(bench, book), "Terrain");
    (void)tb_panedwindow_add(split, book, TB_TEMPORARY(tb_pane_options, .weight = 1.0f));

    bench->widgets[0] = tb_label(status, TB_TEMPORARY(tb_label_desc, .text = "Ready"));
    bench->widget_count = 1;
    (void)grid_at(bench->widgets[0], 0, 0, TB_STICKY_W);
}

/* An editor in use: the mouse crosses it, and its status line changes. */
static void act_editor(gui_bench *bench, size_t frame)
{
    char text[32] = {0};

    move_mouse(bench, frame);
    (void)tb_fmt_buffer(text, sizeof(text), "Frame %zu", frame);
    (void)tb_widget_set_text(bench->widgets[0], text);
}

/* An editor's window dragged by its edge: another size every frame. */
static void act_resize(gui_bench *bench, size_t frame)
{
    const uint32_t narrower = (uint32_t)(frame % 200) * 4u;

    tb_gui_resize(bench->gui, GUI_BENCH_WIDTH - narrower, GUI_BENCH_HEIGHT - narrower / 2u, 1.0f);
}

/* ---------------------------------------------------------------------------
 * Scenes: a node graph.
 * ------------------------------------------------------------------------- */

#define GRAPH_COLUMNS 40
#define GRAPH_SPACING_X 220.0f
#define GRAPH_SPACING_Y 120.0f

/* A graph of nodes in rows, each joined to the next by a curve, drawn by
 * the application through a view that pans: only the nodes the view shows
 * are painted, so a thousand cost what the window holds. */
static void draw_graph(tb_widget widget, tb_gui_paint *paint, void *user)
{
    const gui_bench *const bench = (const gui_bench *)user;
    const tb_paint_view view = {{(float)(bench->frame % 4000) * 2.0f, 40.0f}, 1.0f};
    const tb_gui_text_block title = {.text = TB_TEXT("Node"), .anchor = TB_GUI_ANCHOR_NW};

    (void)widget;
    tb_gui_paint_fill(paint, tb_gui_paint_rect(paint), 0.0f,
                      TB_LITERAL(tb_vec4){0.1f, 0.1f, 0.12f, 1.0f});
    tb_gui_paint_set_view(paint, &view);
    const tb_canvas_rect seen = tb_gui_paint_view_bounds(paint);
    for (size_t index = 0; index < bench->size; index++)
    {
        const float x = (float)(index % GRAPH_COLUMNS) * GRAPH_SPACING_X;
        const float y = (float)(index / GRAPH_COLUMNS) * GRAPH_SPACING_Y;

        if (x + GRAPH_SPACING_X < seen.x || x > seen.x + seen.width || y + 80.0f < seen.y ||
            y > seen.y + seen.height)
        {
            continue;
        }
        tb_gui_paint_fill(paint, TB_LITERAL(tb_canvas_rect){x, y, 140.0f, 70.0f}, 6.0f,
                          TB_LITERAL(tb_vec4){0.2f, 0.22f, 0.26f, 1.0f});
        tb_gui_paint_text(paint, &title,
                          TB_LITERAL(tb_canvas_rect){x + 8.0f, y + 6.0f, 124.0f, 20.0f},
                          TB_LITERAL(tb_vec4){0.9f, 0.9f, 0.9f, 1.0f});
        tb_gui_paint_circle(paint, TB_LITERAL(tb_vec2){x + 140.0f, y + 35.0f}, 5.0f,
                            TB_LITERAL(tb_vec4){0.4f, 0.7f, 1.0f, 1.0f});
        tb_gui_paint_curve(paint, TB_LITERAL(tb_vec2){x + 140.0f, y + 35.0f},
                           TB_LITERAL(tb_vec2){x + 180.0f, y + 35.0f},
                           TB_LITERAL(tb_vec2){x + 180.0f, y + 55.0f},
                           TB_LITERAL(tb_vec2){x + GRAPH_SPACING_X, y + 55.0f}, 2.0f,
                           TB_LITERAL(tb_vec4){0.4f, 0.7f, 1.0f, 1.0f});
    }
}

static void build_graph(gui_bench *bench, tb_widget root)
{
    const tb_widget canvas = tb_canvas_widget(
        root, TB_TEMPORARY(tb_canvas_widget_desc, .draw = draw_graph, .user = bench));

    (void)tb_grid_row_configure(root, 0, TB_TEMPORARY(tb_grid_track, .weight = 1.0f));
    (void)tb_grid_column_configure(root, 0, TB_TEMPORARY(tb_grid_track, .weight = 1.0f));
    (void)grid_at(canvas, 0, 0, TB_STICKY_NSEW);
}

static void act_graph(gui_bench *bench, size_t frame)
{
    bench->frame = frame;
}

/* ---------------------------------------------------------------------------
 * Scenes: a text box of a long file, as a code editor holds one.
 * ------------------------------------------------------------------------- */

/* Color the digits of what is in view, as a syntax highlighter would. */
static size_t color_digits(tb_widget widget, tb_text text, size_t begin, size_t end,
                           tb_text_box_span *spans, size_t capacity, void *user)
{
    const tb_vec4 color = {0.5f, 0.8f, 1.0f, 1.0f};
    size_t count = 0;

    (void)widget;
    (void)user;
    for (size_t at = begin; at < end && count < capacity; at++)
    {
        if (text.bytes[at] >= '0' && text.bytes[at] <= '9')
        {
            size_t last = at + 1;
            while (last < end && text.bytes[last] >= '0' && text.bytes[last] <= '9')
            {
                last++;
            }
            spans[count] = TB_LITERAL(tb_text_box_span){at, last, color};
            count++;
            at = last;
        }
    }
    return count;
}

/* A text box that fills the frame, holding `size` lines of code. */
static void build_text(gui_bench *bench, tb_widget root)
{
    char line[96] = {0};
    char *const text = (char *)tb_malloc(bench->size * sizeof(line) + 1);
    size_t length = 0;

    for (size_t index = 0; index < bench->size; index++)
    {
        length += tb_fmt_buffer(text + length, sizeof(line),
                                "    values[%zu] = compute(index * %zu, scale) + offset_%zu;\n",
                                index, index % 97, index % 13);
    }
    text[length] = '\0';
    bench->text = tb_text_box(root, TB_TEMPORARY(tb_text_box_desc, .wrap = TB_TEXT_WRAP_NONE));
    (void)tb_grid_row_configure(root, 0, TB_TEMPORARY(tb_grid_track, .weight = 1.0f));
    (void)tb_grid_column_configure(root, 0, TB_TEMPORARY(tb_grid_track, .weight = 1.0f));
    (void)grid_at(bench->text, 0, 0, TB_STICKY_NSEW);
    (void)tb_widget_set_text(bench->text, text);
    (void)tb_text_box_set_highlighter(bench->text, color_digits, NULL);
    tb_free(text);
}

static void act_text_scroll(gui_bench *bench, size_t frame)
{
    (void)tb_text_box_scroll_to(bench->text,
                                TB_LITERAL(tb_vec2){0.0f, (float)(frame % 4000) * 24.0f});
}

/* A character typed in the middle of the text each frame, and every
 * sixtieth frame the sixty taken back, so that the text keeps its size. */
static void act_text_type(gui_bench *bench, size_t frame)
{
    tb_window_event event = {.type = TB_WINDOW_EVENT_TEXT_INPUT, .text = "x"};

    if (frame % 60 == 0)
    {
        const size_t middle = tb_widget_text(bench->text).length / 2;
        while (tb_widget_undo(bench->text))
        {
        }
        (void)tb_widget_focus(bench->text);
        (void)tb_widget_select(bench->text, middle, middle);
    }
    tb_gui_feed_event(bench->gui, &event);
}

/* ---------------------------------------------------------------------------
 * A scene opened, run and closed.
 * ------------------------------------------------------------------------- */

/* ---------------------------------------------------------------------------
 * Scenes: the level editor, the demo's own, with every panel docked.
 * ------------------------------------------------------------------------- */

static void build_level_editor(gui_bench *bench, tb_widget root)
{
    (void)root;
    bench->editor = level_editor_create(TB_TEMPORARY(level_editor_desc, .gui = bench->gui));
}

/* The same, with ten thousand generated actors in its hierarchy. */
static void build_level_editor_large(gui_bench *bench, tb_widget root)
{
    build_level_editor(bench, root);
    (void)level_editor_run(bench->editor, "generate 10000");
}

/* The editor in use: the mouse crosses its panels, another actor is chosen
 * three times a second, which shows it in the inspector, the hierarchy and
 * the timeline, and the animation's time moves on. */
static void act_level_editor(gui_bench *bench, size_t frame)
{
    level_world *const world = level_editor_world(bench->editor);

    move_mouse(bench, frame);
    if (frame % 20 == 0 && world->actor_count > 0)
    {
        level_editor_select(bench->editor, world->actors[(frame / 20) % world->actor_count].id);
    }
    level_set_time(world, (float)(frame % 240) / 60.0f);
}

/* ---------------------------------------------------------------------------
 * Scenes: a game's interface, the RPG interface demo's own screens.
 * ------------------------------------------------------------------------- */

static void build_game(gui_bench *bench, rpg_screen screen)
{
    const tb_viewport_policy policy = TB_VIEWPORT_POLICY_INIT;
    const tb_viewport_frame frame = {.width = GUI_BENCH_WIDTH, .height = GUI_BENCH_HEIGHT};
    const tb_viewport viewport = tb_viewport_compute(&policy, &frame);

    rpg_state_init(&bench->game);
    bench->screens = rpg_ui_create(bench->gui, &bench->game);
    tb_gui_set_viewport(bench->gui, &viewport);
    rpg_ui_show(bench->screens, RPG_SCREEN_HUD);
    if (screen != RPG_SCREEN_HUD)
    {
        rpg_ui_show(bench->screens, screen);
    }
}

static void build_game_hud(gui_bench *bench, tb_widget root)
{
    (void)root;
    build_game(bench, RPG_SCREEN_HUD);
}

/* The game in play: its time passes, an ability is used every third of a
 * second, a blow lands every second and a half, the game says something
 * every two, and the display follows it all. */
static void act_game_hud(gui_bench *bench, size_t frame)
{
    rpg_state *const game = &bench->game;

    rpg_state_tick(game, 1.0 / 60.0);
    if (frame % 20 == 0)
    {
        (void)rpg_ability_use(game, (frame / 20) % RPG_ABILITIES);
    }
    if (frame % 90 == 0)
    {
        game->health = game->health > 40.0f ? game->health - 18.0f : game->health_most;
        game->effects[1].remaining = game->effects[1].duration;
    }
    if (frame % 120 == 0)
    {
        rpg_ui_notify(bench->screens, "Found: Heron Feather");
    }
    rpg_ui_update(bench->screens, 1.0 / 60.0);
}

static void build_game_bag(gui_bench *bench, tb_widget root)
{
    (void)root;
    build_game(bench, RPG_SCREEN_INVENTORY);
}

static void game_mouse(gui_bench *bench, tb_window_event_type type, tb_vec2 at)
{
    const tb_gui_view view = tb_gui_view_of(bench->gui);
    tb_window_event event = {.type = type, .button = TB_MOUSE_BUTTON_LEFT};

    event.pixel_x = (double)(view.origin.x + at.x * view.scale);
    event.pixel_y = (double)(view.origin.y + at.y * view.scale);
    event.x = event.pixel_x;
    event.y = event.pixel_y;
    tb_gui_feed_event(bench->gui, &event);
}

/* The inventory in use: every second an item is picked up with the mouse,
 * carried across the bag over a third of a second, and let go on another
 * slot, and the mouse goes back across the slots, their cards following. */
static void act_game_bag(gui_bench *bench, size_t frame)
{
    const size_t phase = frame % 60;
    const size_t from = (frame / 60) % 2 == 0 ? 0 : 29;
    const tb_canvas_rect start = tb_widget_rect(rpg_ui_bag_slot(bench->screens, from));
    const tb_canvas_rect end = tb_widget_rect(rpg_ui_bag_slot(bench->screens, 29 - from));
    const tb_vec2 first = {start.x + start.width * 0.5f, start.y + start.height * 0.5f};
    const tb_vec2 last = {end.x + end.width * 0.5f, end.y + end.height * 0.5f};
    const float along = phase < 20 ? (float)phase / 20.0f : 1.0f - (float)(phase - 20) / 40.0f;
    const tb_vec2 at = {first.x + (last.x - first.x) * along, first.y + (last.y - first.y) * along};

    if (phase == 0)
    {
        game_mouse(bench, TB_WINDOW_EVENT_MOUSE_MOVED, first);
        game_mouse(bench, TB_WINDOW_EVENT_MOUSE_BUTTON_DOWN, first);
    }
    game_mouse(bench, TB_WINDOW_EVENT_MOUSE_MOVED, at);
    if (phase == 20)
    {
        game_mouse(bench, TB_WINDOW_EVENT_MOUSE_BUTTON_UP, last);
    }
    rpg_state_tick(&bench->game, 1.0 / 60.0);
    rpg_ui_update(bench->screens, 1.0 / 60.0);
}

static const gui_bench_scene gui_bench_scenes[] = {
    {"1,000 buttons, at rest", build_buttons, NULL, 1000},
    {"1,000 buttons, the mouse moving", build_buttons, move_mouse, 1000},
    {"1,000 labels, at rest", build_labels, NULL, 1000},
    {"10,000 widgets in a scroll frame, at rest", build_logical, NULL, 10000},
    {"10,000 widgets in a scroll frame, scrolling", build_logical, act_scroll, 10000},
    {"a list of 100,000 items, scrolling", build_list, act_list, 100000},
    {"a table of 100,000 rows, scrolling", build_table, act_table, 100000},
    {"a tree of 10,000 items, scrolling", build_tree, act_tree, 10000},
    {"100 bars, each moving", build_bars, act_bars, 100},
    {"100 buttons, each animated three ways", build_animated, NULL, 100},
    {"100 labels, each retitled", build_retitled, act_retitle, 100},
    {"a basic HUD", build_hud_basic, act_hud_basic, 1},
    {"a complex HUD", build_hud_complex, act_hud_complex, 1},
    {"a graph of 1,000 nodes, panned", build_graph, act_graph, 1000},
    {"an editor, in use", build_editor, act_editor, 2000},
    {"an editor, resized", build_editor, act_resize, 2000},
    {"a text box of 5,000 lines, at rest", build_text, NULL, 5000},
    {"a text box of 5,000 lines, scrolling", build_text, act_text_scroll, 5000},
    {"a text box of 5,000 lines, typed in", build_text, act_text_type, 5000},
    {"the level editor, at rest", build_level_editor, NULL, 1},
    {"the level editor, in use", build_level_editor, act_level_editor, 1},
    {"the level editor, 10,000 actors, at rest", build_level_editor_large, NULL, 1},
    {"the level editor, 10,000 actors, in use", build_level_editor_large, act_level_editor, 1},
    {"a game's HUD, in play", build_game_hud, act_game_hud, 1},
    {"a game's inventory, an item dragged", build_game_bag, act_game_bag, 1},
};

#define GUI_BENCH_SCENE_COUNT (sizeof(gui_bench_scenes) / sizeof(gui_bench_scenes[0]))

static void scene_open(gui_bench *bench, const gui_bench_scene *scene)
{
    tb_ui_theme palette = tb_ui_theme_dark();

    tb_ui_theme_set_fonts(&palette, &bench->fonts);
    bench->scene = scene;
    bench->size = tb_bench_size(bench->harness, scene->size);
    bench->widget_count = 0;
    bench->gui =
        tb_gui_create(TB_TEMPORARY(tb_gui_options, .theme = &palette, .catalog = bench->catalog));
    (void)tb_gui_set_look(bench->gui, TB_GUI_DEFAULT_LOOK, TB_GUI_APPEARANCE_DARK);
    tb_gui_resize(bench->gui, GUI_BENCH_WIDTH, GUI_BENCH_HEIGHT, 1.0f);
    scene->build(bench, tb_gui_root(bench->gui));
    for (size_t frame = 0; frame < GUI_BENCH_WARM_FRAMES; frame++)
    {
        if (scene->act != NULL)
        {
            scene->act(bench, bench->frame);
        }
        bench->frame++;
        tb_gui_update(bench->gui, 1.0 / 60.0);
    }
}

static void scene_close(gui_bench *bench)
{
    /* An editor goes before its GUI. */
    level_editor_destroy(bench->editor);
    bench->editor = NULL;
    rpg_ui_destroy(bench->screens);
    bench->screens = NULL;
    tb_gui_destroy(bench->gui);
    bench->gui = NULL;
}

static void run_frames(void *context)
{
    gui_bench *const bench = (gui_bench *)context;
    tb_gui_stats stats = {0};

    for (size_t frame = 0; frame < GUI_BENCH_FRAMES; frame++)
    {
        if (bench->scene->act != NULL)
        {
            bench->scene->act(bench, bench->frame);
        }
        bench->frame++;
        tb_gui_update(bench->gui, 1.0 / 60.0);
    }
    tb_gui_stats_of(bench->gui, &stats);
    tb_bench_keep(stats.commands);
}

/* A scene's frames one by one: the middle, the slow and the slowest, in
 * microseconds, with what a frame builds and allocates. */
static void report_scene(gui_bench *bench, const gui_bench_scene *scene)
{
    uint64_t times[GUI_BENCH_SAMPLES] = {0};
    const size_t samples = tb_bench_size(bench->harness, GUI_BENCH_SAMPLES);
    size_t allocations = 0;
    tb_gui_stats stats = {0};

    scene_open(bench, scene);
    for (size_t frame = 0; frame < samples; frame++)
    {
        if (scene->act != NULL)
        {
            scene->act(bench, bench->frame);
        }
        bench->frame++;
        tb_gui_update(bench->gui, 1.0 / 60.0);
        tb_gui_stats_of(bench->gui, &stats);
        times[frame] = stats.update_nanoseconds;
        allocations += stats.allocations;
    }
    /* The frames as a case like any other, which sorts them; and for a
     * reader, what a frame builds beside them. */
    tb_bench_report(bench->harness, "gui", scene->name, "frames", times, samples, allocations);
    if (!tb_bench_prints_json(bench->harness))
    {
        tb_fmt_print("gui\t%s\tframes\tp50 %.1f us\tp99 %.1f us\tmax %.1f us\t%zu widgets\t"
                     "%zu commands\t%.2f allocations a frame\n",
                     scene->name, (double)times[samples / 2] / 1000.0,
                     (double)times[samples * 99 / 100] / 1000.0,
                     (double)times[samples - 1] / 1000.0, stats.widgets, stats.commands,
                     (double)allocations / (double)samples);
    }
    scene_close(bench);
}

/* ---------------------------------------------------------------------------
 * Widgets made and destroyed.
 * ------------------------------------------------------------------------- */

static void run_churn(void *context)
{
    gui_bench *const bench = (gui_bench *)context;
    const tb_widget root = tb_gui_root(bench->gui);
    const tb_widget panel = tb_frame(root, TB_TEMPORARY_ZERO(tb_frame_desc));

    (void)tb_grid(panel, NULL);
    for (size_t index = 0; index < bench->size; index++)
    {
        (void)grid_at(tb_button(panel, TB_TEMPORARY(tb_button_desc, .text = "Unit")),
                      (int32_t)(index / 40), (int32_t)(index % 40), 0);
    }
    tb_gui_update(bench->gui, 1.0 / 60.0);
    (void)tb_widget_destroy(panel);
    tb_gui_update(bench->gui, 1.0 / 60.0);
    tb_bench_keep(tb_memory_allocation_count());
}

/* The table's rows sorted by their scattered values, the other way round
 * each run, and drawn: what a click on a heading costs. */
static void run_sort(void *context)
{
    gui_bench *const bench = (gui_bench *)context;

    bench->table_descending = !bench->table_descending;
    (void)tb_table_view_sort(bench->table, 1, bench->table_descending);
    tb_gui_update(bench->gui, 1.0 / 60.0);
    tb_bench_keep(tb_table_view_row_at(bench->table, 0));
}

static void build_nothing(gui_bench *bench, tb_widget root)
{
    (void)bench;
    (void)root;
}

void tb_bench_gui(tb_bench *harness)
{
    static const gui_bench_scene churn = {"a panel of widgets", build_nothing, NULL, 1000};
    static const gui_bench_scene sorting = {"a table to sort", build_table, NULL, 100000};
    gui_bench bench = {.harness = harness};

    if (!tb_bench_wants(harness, "gui"))
    {
        return;
    }
    bench.catalog = tb_font_catalog_create(NULL);
    if (!tb_ui_fonts_open(bench.catalog, NULL, &bench.fonts))
    {
        /* A build of the engine without its fonts has no text to lay out. */
        tb_font_catalog_destroy(bench.catalog);
        return;
    }
    for (size_t index = 0; index < GUI_BENCH_SCENE_COUNT; index++)
    {
        const tb_bench_case one = {.name = gui_bench_scenes[index].name,
                                   .variant = "update",
                                   .operations = (double)GUI_BENCH_FRAMES,
                                   .run = run_frames,
                                   .context = &bench};

        scene_open(&bench, &gui_bench_scenes[index]);
        tb_bench_measure(harness, "gui", &one, 1);
        scene_close(&bench);
    }
    scene_open(&bench, &churn);
    const tb_bench_case made = {.name = "1,000 buttons made, drawn and destroyed",
                                .variant = "a widget",
                                .operations = (double)bench.size,
                                .run = run_churn,
                                .context = &bench};
    tb_bench_measure(harness, "gui", &made, 1);
    scene_close(&bench);
    scene_open(&bench, &sorting);
    const tb_bench_case sorted = {.name = "a table of 100,000 rows, sorted by a column",
                                  .variant = "a sort",
                                  .operations = 1.0,
                                  .run = run_sort,
                                  .context = &bench};
    tb_bench_measure(harness, "gui", &sorted, 1);
    scene_close(&bench);
    for (size_t index = 0; index < GUI_BENCH_SCENE_COUNT; index++)
    {
        report_scene(&bench, &gui_bench_scenes[index]);
    }
    tb_ui_fonts_close(&bench.fonts);
    tb_font_catalog_destroy(bench.catalog);
}
