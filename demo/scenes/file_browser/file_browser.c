/* The file browser: ten thousand entries as a list in columns or a grid of
 * icons, searched, renamed in place and dragged onto folders, and any
 * folder of the disk the same way. The GUI competency benchmark's file
 * browser. This file is the studio's scene; the window is
 * file_browser_ui.c and the entries are file_list.c. */
#include "file_browser_ui.h"

#include "badger/file.h"
#include "badger/fmt.h"
#include "badger/host_kit.h"
#include "badger/memory.h"
#include "badger/settings.h"
#include "badger/str.h"
#include "badger/ui.h"

#include <string.h>

/* The entries the demo opens with: on no disk, so that it opens the same
 * everywhere. */
#define BROWSER_ENTRIES ((size_t)10000)
/* The pictures of the grid's cells, in pixels a side. */
#define BROWSER_ICON 48

typedef struct browser_scene
{
    tb_host_kit *box;
    tb_ui_fonts fonts;
    tb_gui *gui;
    file_browser browser;
    tb_image *folder;
    tb_image *file;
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

/* Fill a rectangle of an icon's pixels with a color. */
static void browser_icon_fill(uint8_t *pixels, uint32_t left, uint32_t top, uint32_t right,
                              uint32_t bottom, const uint8_t color[4])
{
    for (uint32_t y = top; y < bottom && y < BROWSER_ICON; y++)
    {
        for (uint32_t x = left; x < right && x < BROWSER_ICON; x++)
        {
            memcpy(&pixels[((size_t)y * BROWSER_ICON + x) * 4], color, 4);
        }
    }
}

/* The two pictures, drawn here: a folder with its tab, and a sheet with
 * lines of writing. The engine ships no artwork for them. */
static void browser_make_icons(browser_scene *scene)
{
    static const uint8_t tab[4] = {214, 158, 46, 255};
    static const uint8_t folder[4] = {240, 190, 80, 255};
    static const uint8_t sheet[4] = {226, 230, 236, 255};
    static const uint8_t line[4] = {150, 158, 170, 255};
    const tb_image_desc desc = {.width = BROWSER_ICON,
                                .height = BROWSER_ICON,
                                .filter = TB_IMAGE_LINEAR,
                                .name = "file browser icon"};
    const size_t size = (size_t)BROWSER_ICON * BROWSER_ICON * 4;
    uint8_t *const pixels = (uint8_t *)tb_calloc(size, 1);

    browser_icon_fill(pixels, 4, 8, 22, 16, tab);
    browser_icon_fill(pixels, 4, 14, 44, 40, folder);
    scene->folder = tb_image_create(scene->box->renderer, &desc, pixels, size);
    memset(pixels, 0, size);
    browser_icon_fill(pixels, 10, 4, 38, 44, sheet);
    for (uint32_t row = 12; row < 38; row += 6)
    {
        browser_icon_fill(pixels, 15, row, 33, row + 2, line);
    }
    scene->file = tb_image_create(scene->box->renderer, &desc, pixels, size);
    tb_free(pixels);
    scene->browser.folder_image = scene->folder;
    scene->browser.file_image = scene->file;
}

static bool file_browser_create(tb_host_kit *box, void **state)
{
    browser_scene *const scene = (browser_scene *)tb_calloc(1, sizeof(*scene));
    tb_ui_theme theme = tb_ui_theme_dark();

    *state = scene;
    scene->box = box;
    if (!tb_ui_fonts_open(box->catalog, NULL, &scene->fonts))
    {
        (void)tb_fmt_print("badger: file_browser: this build of the engine carries no fonts\n");
        return true;
    }
    tb_ui_theme_set_fonts(&theme, &scene->fonts);
    scene->gui = tb_gui_create(TB_TEMPORARY(tb_gui_options, .theme = &theme,
                                            .catalog = box->catalog, .scale = box->ui_scale));
    browser_follow_look(scene);
    file_browser_open(&scene->browser, scene->gui, BROWSER_ENTRIES);
    browser_make_icons(scene);
    /* The Disk button shows where the program is. */
    size_t required = 0;
    if (tb_fs_get_location(TB_FS_EXECUTABLE, scene->browser.home, sizeof(scene->browser.home),
                           &required) != TB_FS_OK)
    {
        scene->browser.home[0] = '\0';
    }
    return true;
}

static void file_browser_destroy(tb_host_kit *box, void *state)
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
        file_browser_close(&scene->browser);
    }
    tb_gui_destroy(scene->gui);
    /* The grid drew the pictures: they go after it. */
    if (scene->folder != NULL)
    {
        tb_image_destroy(box->renderer, scene->folder);
        tb_image_destroy(box->renderer, scene->file);
    }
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

static bool file_browser_event(tb_host_kit *box, void *state, const tb_window_event *event)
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
        /* Escape is the host's, and pauses, unless a name is being edited. */
        return event->key != TB_KEY_ESCAPE ||
               tb_table_view_editing(scene->browser.table, TB_TEMPORARY_ZERO(size_t),
                                     TB_TEMPORARY_ZERO(size_t));
    }
    return false;
}

static void file_browser_draw(tb_host_kit *box, void *state, const tb_host_kit_frame *frame)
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

static const tb_host_kit_scene file_browser_kit = {.create = file_browser_create,
                                                   .draw = file_browser_draw,
                                                   .destroy = file_browser_destroy,
                                                   .event = file_browser_event,
                                                   .clear = {0.10f, 0.11f, 0.13f, 1},
                                                   .whole_window = true};

TB_EXTERN_C const tb_host_scene demo_scene_file_browser = {.kit = &file_browser_kit};
