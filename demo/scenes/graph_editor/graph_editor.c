/* The graph editor: a thousand nodes of arithmetic, dragged, joined by
 * curves, zoomed and panned, selected by a band, copied, grouped and worked
 * out as they are edited. The GUI competency benchmark's node graph editor,
 * which the library has no widget for: an application builds it from a
 * canvas, a paint view and bindings. This file is the studio's scene; the
 * window is graph_editor_ui.c and the graph is graph_model.c. */
#include "graph_editor_ui.h"

#include "badger/fmt.h"
#include "badger/host_kit.h"
#include "badger/memory.h"
#include "badger/settings.h"
#include "badger/str.h"
#include "badger/ui.h"

/* The nodes the demo opens with: more than a window shows at once. */
#define EDITOR_NODES ((size_t)1000)

typedef struct editor_scene
{
    tb_host_kit *box;
    tb_ui_fonts fonts;
    tb_gui *gui;
    graph_editor editor;
} editor_scene;

/* Draw the GUI by the look and the appearance the settings name. */
static void editor_follow_look(editor_scene *scene)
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

static bool graph_editor_create(tb_host_kit *box, void **state)
{
    editor_scene *const scene = (editor_scene *)tb_calloc(1, sizeof(*scene));
    tb_ui_theme theme = tb_ui_theme_dark();

    *state = scene;
    scene->box = box;
    if (!tb_ui_fonts_open(box->catalog, NULL, &scene->fonts))
    {
        (void)tb_fmt_print("badger: graph_editor: this build of the engine carries no fonts\n");
        return true;
    }
    tb_ui_theme_set_fonts(&theme, &scene->fonts);
    scene->gui = tb_gui_create(TB_TEMPORARY(tb_gui_options, .theme = &theme,
                                            .catalog = box->catalog, .scale = box->ui_scale));
    editor_follow_look(scene);
    graph_editor_open(&scene->editor, scene->gui, EDITOR_NODES);
    return true;
}

static void graph_editor_destroy(tb_host_kit *box, void *state)
{
    editor_scene *const scene = (editor_scene *)state;

    if (scene == NULL)
    {
        return;
    }
    tb_window_set_cursor(box->window, TB_CURSOR_ARROW);
    if (scene->gui != NULL)
    {
        tb_gui_forget_fonts(scene->gui, box->renderer);
        graph_editor_close(&scene->editor);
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

static bool graph_editor_event(tb_host_kit *box, void *state, const tb_window_event *event)
{
    editor_scene *const scene = (editor_scene *)state;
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

static void graph_editor_draw(tb_host_kit *box, void *state, const tb_host_kit_frame *frame)
{
    editor_scene *const scene = (editor_scene *)state;

    if (scene->gui == NULL)
    {
        return;
    }
    const tb_viewport viewport = tb_renderer_viewport(box->renderer);
    editor_follow_look(scene);
    tb_gui_set_viewport(scene->gui, &viewport);
    tb_gui_update(scene->gui, frame->delta_seconds);
    tb_gui_draw(scene->gui, box->renderer);
    tb_window_set_cursor(box->window, tb_gui_cursor(scene->gui));
}

static const tb_host_kit_scene graph_editor_kit = {.create = graph_editor_create,
                                                   .draw = graph_editor_draw,
                                                   .destroy = graph_editor_destroy,
                                                   .event = graph_editor_event,
                                                   .clear = {0.10f, 0.11f, 0.13f, 1},
                                                   .whole_window = true};

TB_EXTERN_C const tb_host_scene demo_scene_graph_editor = {.kit = &graph_editor_kit};
