/* The data browser: a hundred thousand records in a table that holds none
 * of them, sorted, searched and edited in place, imported and exported.
 * The GUI competency benchmark's data management application. This file is
 * the studio's scene; the window is data_browser_ui.c and the records are
 * data_store.c. */
#include "data_browser_ui.h"

#include "badger/file.h"
#include "badger/fmt.h"
#include "badger/fs.h"
#include "badger/host_kit.h"
#include "badger/memory.h"
#include "badger/path.h"
#include "badger/settings.h"
#include "badger/str.h"
#include "badger/ui.h"

/* The records the demo shows: enough that one widget each would not do. */
#define BROWSER_RECORDS ((size_t)100000)

typedef struct browser_scene
{
    tb_host_kit *box;
    tb_ui_fonts fonts;
    tb_gui *gui;
    data_browser browser;
} browser_scene;

/* Draw the GUI by the look and the appearance the settings name. */
static void browser_follow_look(browser_scene *scene)
{
    const tb_engine_settings *const engine = scene->box->engine;
    const tb_gui_appearance appearance = tb_setting_choice(engine->user_interface.appearance) == 1
                                             ? TB_GUI_APPEARANCE_DARK
                                             : TB_GUI_APPEARANCE_LIGHT;
    const tb_gui_look *const current = tb_gui_look_of(scene->gui);
    char name[64] = {0};

    (void)tb_setting_text(engine->user_interface.look, name, sizeof(name));
    if (current != NULL && tb_str_equal(current->name, name) &&
        tb_gui_appearance_of(scene->gui) == appearance)
    {
        return;
    }
    if (!tb_gui_set_look(scene->gui, name, appearance))
    {
        (void)tb_gui_set_look(scene->gui, TB_GUI_DEFAULT_LOOK, appearance);
    }
}

/* Where Export writes and Import reads: a file among the user's data. */
static void browser_find_path(data_browser *browser)
{
    char base[400] = {0};
    size_t required = 0;
    const tb_path_style style = tb_fs_native_style();
    static const char name[] = "badger-data-browser.csv";

    if (tb_fs_get_location(TB_FS_USER_DATA, base, sizeof(base), &required) != TB_FS_OK)
    {
        return;
    }
    if (tb_path_join(style, TB_LITERAL(tb_path_view){base, tb_str_length(base)},
                     TB_LITERAL(tb_path_view){name, sizeof(name) - 1}, browser->path,
                     sizeof(browser->path), &required) != TB_PATH_OK)
    {
        browser->path[0] = '\0';
    }
}

static bool data_browser_create(tb_host_kit *box, void **state)
{
    browser_scene *const scene = (browser_scene *)tb_calloc(1, sizeof(*scene));
    tb_ui_theme theme = tb_ui_theme_dark();

    *state = scene;
    scene->box = box;
    if (!tb_ui_fonts_open(box->catalog, NULL, &scene->fonts))
    {
        (void)tb_fmt_print("badger: data_browser: this build of the engine carries no fonts\n");
        return true;
    }
    tb_ui_theme_set_fonts(&theme, &scene->fonts);
    scene->gui = tb_gui_create(TB_TEMPORARY(tb_gui_options, .theme = &theme,
                                            .catalog = box->catalog, .scale = box->ui_scale));
    browser_follow_look(scene);
    data_browser_open(&scene->browser, scene->gui, BROWSER_RECORDS);
    browser_find_path(&scene->browser);
    return true;
}

static void data_browser_destroy(tb_host_kit *box, void *state)
{
    browser_scene *const scene = (browser_scene *)state;

    if (scene == NULL)
    {
        return;
    }
    tb_window_set_cursor(box->window, TB_CURSOR_ARROW);
    if (scene->gui != NULL)
    {
        tb_gui_forget_fonts(scene->gui, box->renderer);
        data_browser_close(&scene->browser);
    }
    tb_gui_destroy(scene->gui);
    for (size_t font = 0; font < TB_UI_FONT_COUNT; font++)
    {
        if (scene->fonts.fonts[font] != NULL)
        {
            tb_canvas_forget_font(box->renderer, scene->fonts.fonts[font]);
        }
    }
    tb_ui_fonts_close(&scene->fonts);
    tb_free(scene);
}

static bool data_browser_event(tb_host_kit *box, void *state, const tb_window_event *event)
{
    browser_scene *const scene = (browser_scene *)state;
    const tb_window_event_type type = event->type;

    (void)box;
    if (scene->gui == NULL)
    {
        return false;
    }
    tb_gui_feed_event(scene->gui, event);
    if (type == TB_WINDOW_EVENT_MOUSE_BUTTON_DOWN || type == TB_WINDOW_EVENT_MOUSE_WHEEL)
    {
        return tb_gui_wants_mouse(scene->gui);
    }
    if (type == TB_WINDOW_EVENT_KEY_DOWN)
    {
        /* Escape is the host's, and pauses, unless a cell is being edited. */
        return event->key != TB_KEY_ESCAPE ||
               tb_table_view_editing(scene->browser.table, TB_TEMPORARY_ZERO(size_t),
                                     TB_TEMPORARY_ZERO(size_t));
    }
    return false;
}

static void data_browser_draw(tb_host_kit *box, void *state, const tb_host_kit_frame *frame)
{
    browser_scene *const scene = (browser_scene *)state;

    if (scene->gui == NULL)
    {
        return;
    }
    const tb_viewport viewport = tb_renderer_viewport(box->renderer);
    browser_follow_look(scene);
    tb_gui_set_viewport(scene->gui, &viewport);
    tb_gui_update(scene->gui, frame->delta_seconds);
    tb_gui_draw(scene->gui, box->renderer);
    tb_window_set_cursor(box->window, tb_gui_cursor(scene->gui));
}

static const tb_host_kit_scene data_browser_kit = {.create = data_browser_create,
                                                   .draw = data_browser_draw,
                                                   .destroy = data_browser_destroy,
                                                   .event = data_browser_event,
                                                   .clear = {0.10f, 0.11f, 0.13f, 1},
                                                   .whole_window = true};

TB_EXTERN_C const tb_host_scene demo_scene_data_browser = {.kit = &data_browser_kit};
