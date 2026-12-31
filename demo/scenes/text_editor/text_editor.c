/* The text_editor scene: a text editor in the shape of Notepad++, built
 * from code with the retained GUI. Documents open in tabs that are dragged
 * apart and closed; C and JSON are drawn in colors; File > Open and Save As
 * show the engine's own file dialog over the real file system; Edit has
 * undo, the clipboard, and Find and Replace; and Preferences are kept
 * between runs.
 *
 * This file is the scene alone: a GUI made for the host's window, and its
 * events and frames passed on. The editor is text_editor_app.c, which a
 * test builds with no window at all. */
#include "badger/host_kit.h"

#include "badger/canvas.h"
#include "badger/fmt.h"
#include "badger/gui.h"
#include "badger/memory.h"
#include "badger/settings.h"
#include "badger/str.h"

#include "text_editor_app.h"

/* The directory, under the user's configuration, its preferences are kept in. */
#define TEXT_EDITOR_PROGRAM "badger-text-editor"

typedef struct text_editor_scene
{
    tb_host_kit *box;
    tb_ui_fonts fonts;
    tb_gui *gui;
    text_editor *editor;
} text_editor_scene;

static bool text_editor_scene_create(tb_host_kit *box, void **state)
{
    text_editor_scene *const scene = (text_editor_scene *)tb_calloc(1, sizeof(*scene));
    tb_ui_theme palette = tb_ui_theme_dark();
    char *settings_path = NULL;

    *state = scene;
    scene->box = box;
    if (!tb_ui_fonts_open(box->catalog, NULL, &scene->fonts))
    {
        (void)tb_fmt_print("badger: text_editor: this build of the engine carries no fonts, so "
                           "the editor has no interface\n");
        return true;
    }
    tb_ui_theme_set_fonts(&palette, &scene->fonts);
    scene->gui = tb_gui_create(TB_TEMPORARY(tb_gui_options, .theme = &palette,
                                            .catalog = box->catalog, .scale = box->ui_scale));
    /* A run that is a test or a capture, which ends after a count of frames
     * or draws a card, is the same every time: it reads and keeps no
     * preferences. */
    const bool counted = tb_setting_integer(box->engine->developer.frame_count) > 0;
    if (!counted && !tb_host_context_launch(box->context)->card)
    {
        (void)tb_settings_player_file_path(TEXT_EDITOR_PROGRAM, NULL, &settings_path);
    }
    scene->editor = text_editor_create(
        scene->gui,
        TB_TEMPORARY(text_editor_options, .settings_path = settings_path,
                     .look = box->engine->user_interface.look,
                     .appearance = box->engine->user_interface.appearance, .samples = true));
    tb_str_free(NULL, settings_path);
    return true;
}

static void text_editor_scene_destroy(tb_host_kit *box, void *state)
{
    text_editor_scene *const scene = (text_editor_scene *)state;

    if (scene == NULL)
    {
        return;
    }
    tb_window_set_cursor(box->window, TB_CURSOR_ARROW);
    text_editor_destroy(scene->editor);
    if (scene->gui != NULL)
    {
        tb_gui_forget_fonts(scene->gui, box->renderer);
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

static bool text_editor_scene_event(tb_host_kit *box, void *state, const tb_window_event *event)
{
    const text_editor_scene *const scene = (const text_editor_scene *)state;
    const tb_window_event_type type = event->type;

    (void)box;
    if (scene->gui == NULL)
    {
        return false;
    }
    /* Escape is the editor's while it has something to put away; and the
     * host's otherwise, which pauses. */
    const bool escape = type == TB_WINDOW_EVENT_KEY_DOWN && event->key == TB_KEY_ESCAPE;
    const bool wanted = escape && text_editor_wants_escape(scene->editor);
    tb_gui_feed_event(scene->gui, event);
    if (type == TB_WINDOW_EVENT_MOUSE_BUTTON_DOWN || type == TB_WINDOW_EVENT_MOUSE_WHEEL ||
        type == TB_WINDOW_EVENT_TEXT_INPUT)
    {
        return true;
    }
    return type == TB_WINDOW_EVENT_KEY_DOWN && (!escape || wanted);
}

static void text_editor_scene_draw(tb_host_kit *box, void *state, const tb_host_kit_frame *frame)
{
    const text_editor_scene *const scene = (const text_editor_scene *)state;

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

static const tb_host_kit_scene text_editor_kit = {.create = text_editor_scene_create,
                                                  .draw = text_editor_scene_draw,
                                                  .destroy = text_editor_scene_destroy,
                                                  .event = text_editor_scene_event,
                                                  .clear = {0.10f, 0.11f, 0.13f, 1.0f},
                                                  .whole_window = true,
                                                  .no_status = true};

TB_EXTERN_C const tb_host_scene demo_scene_text_editor = {.kit = &text_editor_kit};
