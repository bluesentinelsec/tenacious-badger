/* The home screen: the focused demo's hero over rows of cards by category,
 * drawn in a canvas widget of the home screen's layout file, `rows`. */
#include "host_home.h"

#include "host_cards.h"
#include "host_list.h"
#include "host_rows.h"

#include "badger/fmt.h"
#include "badger/memory.h"
#include "badger/str.h"

#include <string.h>

/* The cards, in units of the layout's 1920 by 1080: 16 by 9, small enough
 * that two rows and a half are seen under the hero. */
#define TB_HOST_HOME_CARD_WIDTH 304.0f
#define TB_HOST_HOME_CARD_HEIGHT 171.0f
#define TB_HOST_HOME_CARD_GAP 24.0f
#define TB_HOST_HOME_ROW_HEIGHT 264.0f
#define TB_HOST_HOME_MARGIN 72.0f
#define TB_HOST_HOME_CARD_RADIUS 8.0f

/* A row's title: its size, and its height above the cards. */
#define TB_HOST_HOME_ROW_TITLE_SIZE 28.0f
#define TB_HOST_HOME_ROW_TITLE_HEIGHT 48.0f
/* From a row's top to its cards': its title, and room for the focused card
 * to grow without covering it. */
#define TB_HOST_HOME_CARD_TOP 62.0f

/* A card's caption: the title's size, the band it sits in at the card's
 * foot, and the focused card's taller band, which adds its description. */
#define TB_HOST_HOME_CAPTION_SIZE 22.0f
#define TB_HOST_HOME_CAPTION_HEIGHT 44.0f
#define TB_HOST_HOME_CAPTION_PADDING 12.0f
#define TB_HOST_HOME_SUMMARY_SIZE 17.0f
#define TB_HOST_HOME_FOCUSED_BAND 0.76f

/* The ring around the focused card. */
#define TB_HOST_HOME_RING_WIDTH 4.0f

/* Bytes of the hero's lines. */
#define TB_HOST_HOME_LINE_CAPACITY 256

/* Where the hero's labels are, under the home screen. */
#define TB_HOST_HOME_ROWS_PATH "rows"
#define TB_HOST_HOME_LIST_PATH "list"
#define TB_HOST_HOME_VIEW_PATH "top/view"
#define TB_HOST_HOME_TITLE_PATH "hero/title"
#define TB_HOST_HOME_CATEGORY_PATH "hero/category"
#define TB_HOST_HOME_DESCRIPTION_PATH "hero/description"
#define TB_HOST_HOME_BACKENDS_PATH "hero/backends"

/* A card's caption is drawn over its picture, on a scrim, in white
 * whatever the look: text over an image, as Apple's media shelves draw it. */
static const tb_vec4 tb_host_home_band = {0.0f, 0.0f, 0.0f, 0.55f};
static const tb_vec4 tb_host_home_white = {1.0f, 1.0f, 1.0f, 1.0f};
static const tb_vec4 tb_host_home_caption_dim = {1.0f, 1.0f, 1.0f, 0.72f};

struct tb_host_home
{
    tb_widget screen;
    tb_widget rows_widget;
    tb_host_rows rows;
    tb_renderer *renderer;                    /* NULL draws no cards' pictures. */
    tb_image *cards[TB_HOST_ROWS_MOST_DEMOS]; /* By the entries' indices. */
    const tb_host_entry *shown;               /* The demo the hero shows. */
    tb_host_list *list;                       /* The tree of categories. */
    bool listing;                             /* The tree is the view shown, not the rows. */
    tb_host_home_chosen *chosen;
    void *user;
};

/* ---------------------------------------------------------------------------
 * The hero.
 * ------------------------------------------------------------------------- */

static void tb_host_home_set_label(const tb_host_home *home, const char *path, const char *text)
{
    const tb_widget label = tb_widget_find(home->screen, path);

    if (tb_widget_alive(label))
    {
        (void)tb_widget_set_text(label, text);
    }
}

/* A category as the hero reads it: Rendering/Lighting as
 * "Rendering - Lighting". */
static void tb_host_home_category_line(const char *category, char line[TB_HOST_HOME_LINE_CAPACITY])
{
    size_t used = 0;

    for (size_t at = 0; category[at] != '\0' && used + 4 < TB_HOST_HOME_LINE_CAPACITY; at++)
    {
        if (category[at] == '/')
        {
            memcpy(line + used, " - ", 3);
            used += 3;
            continue;
        }
        line[used] = category[at];
        used++;
    }
    line[used] = '\0';
}

/* The hero shows a demo: its title, its category, what it shows, and the
 * backends it draws with. */
static void tb_host_home_show_entry(tb_host_home *home, const tb_host_entry *entry, bool always)
{
    char line[TB_HOST_HOME_LINE_CAPACITY] = {0};

    if (entry == NULL || (entry == home->shown && !always))
    {
        return;
    }
    home->shown = entry;
    tb_host_home_set_label(home, TB_HOST_HOME_TITLE_PATH, entry->title);
    tb_host_home_category_line(entry->category, line);
    tb_host_home_set_label(home, TB_HOST_HOME_CATEGORY_PATH, line);
    tb_host_home_set_label(home, TB_HOST_HOME_DESCRIPTION_PATH,
                           entry->description != NULL ? entry->description : "");
    const bool every = entry->backends == NULL || entry->backends[0] == '\0';
    (void)tb_fmt_buffer(line, sizeof(line), "Draws with %s",
                        every ? "every backend" : entry->backends);
    tb_host_home_set_label(home, TB_HOST_HOME_BACKENDS_PATH, line);
}

/* The hero shows the rows' selected demo. */
static void tb_host_home_show_hero(tb_host_home *home, bool always)
{
    tb_host_home_show_entry(home, tb_host_rows_focused(&home->rows), always);
}

/* ---------------------------------------------------------------------------
 * Drawing.
 * ------------------------------------------------------------------------- */

static tb_canvas_rect tb_host_home_card_rect(const tb_host_home *home, tb_canvas_rect area,
                                             size_t row, size_t column)
{
    const tb_host_card_place place = tb_host_rows_card(&home->rows, row, column);

    return (tb_canvas_rect){area.x + place.x, area.y + place.y, place.width, place.height};
}

static void tb_host_home_draw_card(const tb_host_home *home, const tb_ui_theme *palette,
                                   tb_gui_paint *paint, tb_canvas_rect area, size_t row,
                                   size_t column, bool focused)
{
    const tb_host_entry *const entry = tb_host_rows_entry(&home->rows, row, column);
    const tb_canvas_rect rect = tb_host_home_card_rect(home, area, row, column);
    const size_t index = (size_t)(entry - home->rows.entries);
    /* The focused card's band rises to hold its description. */
    const float band_height =
        focused ? rect.height * TB_HOST_HOME_FOCUSED_BAND : TB_HOST_HOME_CAPTION_HEIGHT;
    const tb_canvas_rect band = {rect.x, rect.y + rect.height - band_height, rect.width,
                                 band_height};
    const float inner = band.width - TB_HOST_HOME_CAPTION_PADDING * 2.0f;
    const tb_gui_text_block caption = {.text = tb_text_from_cstr(entry->title),
                                       .font = {.role = TB_FONT_ROLE_HEADING,
                                                .weight = TB_FONT_WEIGHT_SEMI_BOLD,
                                                .size = TB_HOST_HOME_CAPTION_SIZE},
                                       .anchor = TB_GUI_ANCHOR_W};
    const tb_gui_text_block summary = {
        .text = tb_text_from_cstr(entry->description != NULL ? entry->description : ""),
        .font = {.role = TB_FONT_ROLE_UI, .size = TB_HOST_HOME_SUMMARY_SIZE},
        .wrap_length = inner,
        .anchor = TB_GUI_ANCHOR_NW};

    if (rect.x + rect.width < area.x || rect.x > area.x + area.width)
    {
        return;
    }
    if (home->cards[index] != NULL)
    {
        tb_gui_paint_image(paint, home->cards[index], rect, tb_host_home_white);
    }
    else
    {
        tb_gui_paint_fill(paint, rect, TB_HOST_HOME_CARD_RADIUS,
                          tb_host_card_color(home->rows.rows[row].category));
    }
    tb_gui_paint_fill(paint, band, 0.0f, tb_host_home_band);
    tb_gui_paint_text(paint, &caption,
                      (tb_canvas_rect){band.x + TB_HOST_HOME_CAPTION_PADDING, band.y, inner,
                                       TB_HOST_HOME_CAPTION_HEIGHT},
                      focused ? tb_host_home_white : tb_host_home_caption_dim);
    if (focused)
    {
        tb_gui_paint_text(paint, &summary,
                          (tb_canvas_rect){band.x + TB_HOST_HOME_CAPTION_PADDING,
                                           band.y + TB_HOST_HOME_CAPTION_HEIGHT, inner,
                                           band.height - TB_HOST_HOME_CAPTION_HEIGHT -
                                               TB_HOST_HOME_CAPTION_PADDING},
                          tb_host_home_caption_dim);
        tb_gui_paint_outline(paint, rect, TB_HOST_HOME_CARD_RADIUS, TB_HOST_HOME_RING_WIDTH,
                             palette->colors[TB_UI_COLOR_ACCENT]);
    }
}

static void tb_host_home_draw_row(const tb_host_home *home, const tb_ui_theme *palette,
                                  tb_gui_paint *paint, tb_canvas_rect area, size_t row)
{
    const tb_host_row *const about = &home->rows.rows[row];
    const float top = area.y + (float)row * home->rows.layout.row_height - home->rows.scroll;
    const tb_gui_text_block title = {.text = tb_text_from_cstr(about->title),
                                     .font = {.role = TB_FONT_ROLE_HEADING,
                                              .weight = TB_FONT_WEIGHT_SEMI_BOLD,
                                              .size = TB_HOST_HOME_ROW_TITLE_SIZE},
                                     .anchor = TB_GUI_ANCHOR_W};
    const bool focused_row =
        row == home->rows.row && (tb_widget_state(home->rows_widget) & TB_WIDGET_FOCUSED) != 0;

    if (top + home->rows.layout.row_height < area.y || top > area.y + area.height)
    {
        return;
    }
    tb_gui_paint_text(
        paint, &title,
        (tb_canvas_rect){area.x + TB_HOST_HOME_MARGIN, top, area.width - TB_HOST_HOME_MARGIN * 2.0f,
                         TB_HOST_HOME_ROW_TITLE_HEIGHT},
        focused_row ? palette->colors[TB_UI_COLOR_TEXT] : palette->colors[TB_UI_COLOR_TEXT_DIM]);
    for (size_t column = 0; column < about->count; column++)
    {
        if (!(focused_row && column == about->column))
        {
            tb_host_home_draw_card(home, palette, paint, area, row, column, false);
        }
    }
    /* The focused card last, over its neighbours as it grows. */
    if (focused_row)
    {
        tb_host_home_draw_card(home, palette, paint, area, row, about->column, true);
    }
}

/* The rows widget's data: the home it draws. */
typedef struct tb_host_rows_widget
{
    tb_host_home *home;
} tb_host_rows_widget;

/* The rows' size when nothing else says, in units: a row and a half. */
#define TB_HOST_HOME_ROWS_MIN_WIDTH 640.0f
#define TB_HOST_HOME_ROWS_MIN_HEIGHT (TB_HOST_HOME_ROW_HEIGHT * 1.5f)

static void tb_host_rows_widget_draw(tb_widget widget, const void *data, tb_gui_paint *paint)
{
    tb_host_home *const home = ((const tb_host_rows_widget *)data)->home;
    const tb_canvas_rect area = tb_gui_paint_rect(paint);
    const tb_host_rows_layout layout = {.card_width = TB_HOST_HOME_CARD_WIDTH,
                                        .card_height = TB_HOST_HOME_CARD_HEIGHT,
                                        .card_gap = TB_HOST_HOME_CARD_GAP,
                                        .row_height = TB_HOST_HOME_ROW_HEIGHT,
                                        .card_top = TB_HOST_HOME_CARD_TOP,
                                        .margin = TB_HOST_HOME_MARGIN,
                                        .width = area.width,
                                        .height = area.height};

    if (home == NULL)
    {
        return;
    }
    /* The look's colors, as the player chose it, for the rows' titles and
     * the focus. */
    const tb_ui_theme *const palette = tb_gui_theme(widget.gui);
    tb_host_rows_set_layout(&home->rows, &layout);
    for (size_t row = 0; row < home->rows.row_count; row++)
    {
        tb_host_home_draw_row(home, palette, paint, area, row);
    }
}

static tb_vec2 tb_host_rows_widget_measure(tb_widget widget, const void *data)
{
    (void)widget;
    (void)data;
    return (tb_vec2){TB_HOST_HOME_ROWS_MIN_WIDTH, TB_HOST_HOME_ROWS_MIN_HEIGHT};
}

/* ---------------------------------------------------------------------------
 * Input.
 * ------------------------------------------------------------------------- */

static bool tb_host_home_choose(tb_host_home *home)
{
    const tb_host_entry *const entry = tb_host_rows_focused(&home->rows);

    if (entry == NULL)
    {
        return false;
    }
    home->chosen(home->user, entry);
    return true;
}

/* Enter plays the focused card. The arrows move along the rows; at their edge, the GUI moves the
 * focus out of them, as to the bar above. */
static bool tb_host_home_key(tb_host_home *home, tb_key key)
{
    int down = 0;
    int right = 0;

    /* Accept comes as Enter, from a gamepad's A too, and plays the card. */
    if (key == TB_KEY_ENTER || key == TB_KEY_SPACE)
    {
        return tb_host_home_choose(home);
    }
    if (key == TB_KEY_UP)
    {
        down = -1;
    }
    else if (key == TB_KEY_DOWN)
    {
        down = 1;
    }
    else if (key == TB_KEY_LEFT)
    {
        right = -1;
    }
    else if (key == TB_KEY_RIGHT)
    {
        right = 1;
    }
    else
    {
        return false;
    }
    if (!tb_host_rows_move(&home->rows, down, right))
    {
        return false;
    }
    tb_host_home_show_hero(home, false);
    return true;
}

/* A press focuses the card under it; a click on it plays it. */
static bool tb_host_home_point(tb_host_home *home, const tb_gui_event *event, bool play)
{
    size_t row = 0;
    size_t column = 0;

    if (event->button != TB_MOUSE_BUTTON_LEFT ||
        !tb_host_rows_hit(&home->rows, event->local.x, event->local.y, &row, &column))
    {
        return false;
    }
    (void)tb_host_rows_focus(&home->rows, row, column);
    tb_host_home_show_hero(home, false);
    return play ? tb_host_home_choose(home) : true;
}

/* The mouse over a card selects it, as hovering does on a television's
 * home screen; it moves nothing else. */
static bool tb_host_home_hover(tb_host_home *home, const tb_gui_event *event)
{
    size_t row = 0;
    size_t column = 0;

    if (!tb_host_rows_hit(&home->rows, event->local.x, event->local.y, &row, &column))
    {
        return false;
    }
    if (row != home->rows.row || column != home->rows.rows[row].column)
    {
        (void)tb_host_rows_focus(&home->rows, row, column);
        tb_host_home_show_hero(home, false);
    }
    return true;
}

static bool tb_host_rows_widget_event(tb_widget widget, void *data, const tb_gui_event *event)
{
    tb_host_home *const home = ((tb_host_rows_widget *)data)->home;

    (void)widget;
    if (home == NULL)
    {
        return false;
    }
    switch (event->kind)
    {
    case TB_GUI_EVENT_KEY:
        return tb_host_home_key(home, event->key);
    case TB_GUI_EVENT_COMMAND:
        return tb_host_home_choose(home);
    case TB_GUI_EVENT_PRESS:
        return tb_host_home_point(home, event, false);
    case TB_GUI_EVENT_CLICK:
        return tb_host_home_point(home, event, true);
    case TB_GUI_EVENT_WHEEL:
        if (tb_host_rows_move(&home->rows, event->wheel.y > 0.0f ? -1 : 1, 0))
        {
            tb_host_home_show_hero(home, false);
        }
        return true;
    case TB_GUI_EVENT_MOTION:
        return tb_host_home_hover(home, event);
    case TB_GUI_EVENT_ENTER:
    case TB_GUI_EVENT_LEAVE:
    case TB_GUI_EVENT_RELEASE:
    case TB_GUI_EVENT_DOUBLE_CLICK:
    case TB_GUI_EVENT_TEXT:
    case TB_GUI_EVENT_FOCUS_IN:
    case TB_GUI_EVENT_FOCUS_OUT:
    case TB_GUI_EVENT_RESIZE:
    case TB_GUI_EVENT_CHANGED:
    case TB_GUI_EVENT_VALIDATE:
    case TB_GUI_EVENT_POPUP_CLOSE:
    case TB_GUI_EVENT_BACK:
    case TB_GUI_EVENT_DRAG_ENTER:
    case TB_GUI_EVENT_DRAG_MOTION:
    case TB_GUI_EVENT_DRAG_LEAVE:
    case TB_GUI_EVENT_DROP:
    case TB_GUI_EVENT_DRAG_END:
    case TB_GUI_EVENT_COUNT:
        break;
    }
    return false;
}

/* The kind of the rows, "host_rows" in a layout file: it takes the focus
 * by Tab, navigation and a click, as a television's rows do. */
static const tb_widget_class tb_host_rows_kind = {.name = "host_rows",
                                                  .data_size = sizeof(tb_host_rows_widget),
                                                  .flags = TB_WIDGET_CLASS_FOCUSABLE |
                                                           TB_WIDGET_CLASS_FOCUS_ON_CLICK,
                                                  .mouse_filter = TB_GUI_MOUSE_STOP,
                                                  .measure = tb_host_rows_widget_measure,
                                                  .draw = tb_host_rows_widget_draw,
                                                  .event = tb_host_rows_widget_event};

/* ---------------------------------------------------------------------------
 * The home.
 * ------------------------------------------------------------------------- */

void tb_host_home_register(tb_gui *gui)
{
    (void)tb_gui_register_class(gui, &tb_host_rows_kind);
}

/* Show the rows or the tree, give it the focus, and name the other on the
 * bar's button. */
static void tb_host_home_show_view(tb_host_home *home)
{
    const tb_widget list = tb_widget_find(home->screen, TB_HOST_HOME_LIST_PATH);
    const tb_widget view = tb_widget_find(home->screen, TB_HOST_HOME_VIEW_PATH);

    if (tb_widget_alive(home->rows_widget))
    {
        tb_widget_set_visible(home->rows_widget, !home->listing);
    }
    if (tb_widget_alive(list))
    {
        tb_widget_set_visible(list, home->listing);
    }
    if (tb_widget_alive(view))
    {
        (void)tb_widget_set_text(view, home->listing ? "Rows" : "Categories");
    }
    if (home->listing)
    {
        tb_host_home_show_entry(home, tb_host_list_focused_entry(home->list), false);
    }
    else
    {
        tb_host_home_show_hero(home, false);
    }
}

void tb_host_home_focus(tb_host_home *home)
{
    const tb_widget shown =
        home->listing ? tb_widget_find(home->screen, TB_HOST_HOME_LIST_PATH) : home->rows_widget;

    /* The tree is engaged at once, so that the arrows move in it without
     * an Accept first. */
    if (tb_widget_focus_default(shown) && home->listing)
    {
        (void)tb_widget_engage(shown, true);
    }
}

void tb_host_home_toggle_view(tb_host_home *home)
{
    home->listing = !home->listing;
    tb_host_home_show_view(home);
    tb_host_home_focus(home);
}

bool tb_host_home_listing(const tb_host_home *home)
{
    return home->listing;
}

static void tb_host_home_list_focused(void *user, const tb_host_entry *entry)
{
    tb_host_home *const home = user;

    if (home->listing)
    {
        tb_host_home_show_entry(home, entry, false);
    }
}

static void tb_host_home_list_chosen(void *user, const tb_host_entry *entry)
{
    tb_host_home *const home = user;

    home->chosen(home->user, entry);
}

void tb_host_home_set_screen(tb_host_home *home, tb_widget screen)
{
    home->screen = screen;
    home->rows_widget = tb_widget_find(screen, TB_HOST_HOME_ROWS_PATH);
    if (tb_widget_alive(home->rows_widget) &&
        tb_widget_class_of(home->rows_widget) == &tb_host_rows_kind)
    {
        ((tb_host_rows_widget *)tb_widget_data(home->rows_widget))->home = home;
    }
    if (home->list != NULL)
    {
        tb_host_list_set_screen(home->list, screen);
    }
    tb_host_home_show_hero(home, true);
    tb_host_home_show_view(home);
}

tb_host_home *tb_host_home_create(const tb_host_home_desc *desc)
{
    tb_host_home *const home = tb_calloc(1, sizeof(*home));

    home->renderer = desc->renderer;
    home->chosen = desc->chosen;
    home->user = desc->user;
    tb_host_rows_build(&home->rows, desc->entries, desc->count, desc->categories,
                       desc->category_count);
    const size_t cards =
        desc->count < TB_HOST_ROWS_MOST_DEMOS ? desc->count : TB_HOST_ROWS_MOST_DEMOS;
    for (size_t index = 0; index < cards && desc->renderer != NULL; index++)
    {
        bool captured = false;
        home->cards[index] =
            tb_host_card_create(desc->renderer, desc->files, &desc->entries[index],
                                tb_host_rows_category(desc->entries[index].category,
                                                      desc->categories, desc->category_count),
                                &captured);
    }
    home->list = tb_host_list_create(&(tb_host_list_desc){.entries = desc->entries,
                                                          .count = desc->count,
                                                          .categories = desc->categories,
                                                          .category_count = desc->category_count,
                                                          .focused = tb_host_home_list_focused,
                                                          .chosen = tb_host_home_list_chosen,
                                                          .user = home});
    tb_host_home_set_screen(home, desc->screen);
    return home;
}

void tb_host_home_destroy(tb_host_home *home)
{
    if (home == NULL)
    {
        return;
    }
    for (size_t index = 0; index < TB_HOST_ROWS_MOST_DEMOS; index++)
    {
        if (home->cards[index] != NULL)
        {
            tb_image_destroy(home->renderer, home->cards[index]);
        }
    }
    tb_host_list_destroy(home->list);
    tb_free(home);
}

void tb_host_home_update(tb_host_home *home, double seconds)
{
    tb_host_rows_advance(&home->rows, seconds);
    tb_host_list_update(home->list);
}

const tb_host_rows *tb_host_home_rows(const tb_host_home *home)
{
    return &home->rows;
}
