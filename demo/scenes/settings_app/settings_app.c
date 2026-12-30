/* The settings application: pages of preferences of every kind, made by
 * the inspector from one table of fields, each checked as it is edited,
 * with Defaults, Cancel and Apply, and a file they are kept in. What is
 * applied changes the window itself. The GUI competency benchmark's
 * settings application. This file is the studio's scene; the window is
 * settings_ui.c and the preferences are prefs.c. */
#include "settings_ui.h"

#include "badger/file.h"
#include "badger/fmt.h"
#include "badger/host_kit.h"
#include "badger/memory.h"
#include "badger/path.h"
#include "badger/str.h"
#include "badger/ui.h"

typedef struct settings_scene
{
    tb_host_kit *box;
    tb_ui_fonts fonts;
    tb_gui *gui;
    settings_app app;
} settings_scene;

/* Where the preferences are kept: a file of the user's configuration; ""
 * when there is no such place. */
static void settings_find_path(char *path, size_t capacity)
{
    char base[400] = {0};
    size_t required = 0;
    static const char name[] = "badger-settings-demo.json";

    path[0] = '\0';
    if (tb_fs_get_location(TB_FS_USER_CONFIG, base, sizeof(base), &required) != TB_FS_OK)
    {
        return;
    }
    if (tb_path_join(tb_fs_native_style(), TB_LITERAL(tb_path_view){base, tb_str_length(base)},
                     TB_LITERAL(tb_path_view){name, sizeof(name) - 1}, path, capacity,
                     &required) != TB_PATH_OK)
    {
        path[0] = '\0';
    }
}

static bool settings_scene_create(tb_host_kit *box, void **state)
{
    settings_scene *const scene = (settings_scene *)tb_calloc(1, sizeof(*scene));
    tb_ui_theme theme = tb_ui_theme_dark();

    *state = scene;
    scene->box = box;
    if (!tb_ui_fonts_open(box->catalog, NULL, &scene->fonts))
    {
        (void)tb_fmt_print("badger: settings_app: this build of the engine carries no fonts\n");
        return true;
    }
    tb_ui_theme_set_fonts(&theme, &scene->fonts);
    scene->gui = tb_gui_create(TB_TEMPORARY(tb_gui_options, .theme = &theme,
                                            .catalog = box->catalog, .scale = box->ui_scale));
    /* The window takes its look from its own preferences, not the host's. */
    char path[512] = {0};
    settings_find_path(path, sizeof(path));
    settings_app_open(&scene->app, scene->gui, path);
    return true;
}

static void settings_scene_destroy(tb_host_kit *box, void *state)
{
    settings_scene *const scene = (settings_scene *)state;

    if (scene == NULL)
    {
        return;
    }
    tb_window_set_cursor(box->window, TB_CURSOR_ARROW);
    if (scene->gui != NULL)
    {
        tb_gui_forget_fonts(scene->gui, box->renderer);
        settings_app_close(&scene->app);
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

static bool settings_scene_event(tb_host_kit *box, void *state, const tb_window_event *event)
{
    settings_scene *const scene = (settings_scene *)state;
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
        /* Escape is the host's, and pauses. */
        return event->key != TB_KEY_ESCAPE;
    }
    return false;
}

static void settings_scene_draw(tb_host_kit *box, void *state, const tb_host_kit_frame *frame)
{
    settings_scene *const scene = (settings_scene *)state;

    if (scene->gui == NULL)
    {
        return;
    }
    const tb_viewport viewport = tb_renderer_viewport(box->renderer);
    tb_gui_set_viewport(scene->gui, &viewport);
    tb_gui_update(scene->gui, frame->delta_seconds);
    tb_gui_draw(scene->gui, box->renderer);
    tb_window_set_cursor(box->window, tb_gui_cursor(scene->gui));
}

static const tb_host_kit_scene settings_app_kit = {.create = settings_scene_create,
                                                   .draw = settings_scene_draw,
                                                   .destroy = settings_scene_destroy,
                                                   .event = settings_scene_event,
                                                   .clear = {0.10f, 0.11f, 0.13f, 1},
                                                   .whole_window = true};

TB_EXTERN_C const tb_host_scene demo_scene_settings_app = {.kit = &settings_app_kit};
