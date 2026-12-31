/* The rows of the options menu's Graphics tab that depend on the machine. Each
 * list's text is the layout file's, a line for each choice of its setting, so
 * that a game translates or reorders none of it here; what is offered is the
 * lines whose choices can run. */
#include "options_graphics.h"

#include "badger/engine_settings.h"
#include "badger/fmt.h"
#include "badger/memory.h"
#include "badger/settings.h"
#include "badger/str.h"
#include "badger/text.h"
#include "badger/text_builder.h"

#define TB_OPTIONS_GRAPHICS_PATH "panel/tabs/graphics/"
#define TB_OPTIONS_GRAPHICS_NOTE TB_OPTIONS_GRAPHICS_PATH "note"
#define TB_OPTIONS_GRAPHICS_RECONSTRUCTION TB_OPTIONS_GRAPHICS_PATH "ray_reconstruction"
#define TB_OPTIONS_GRAPHICS_HDR TB_OPTIONS_GRAPHICS_PATH "hdr"
#define TB_OPTIONS_GRAPHICS_PATH_CAPACITY 96
#define TB_OPTIONS_NOTE_CAPACITY 512
#define TB_OPTIONS_UPSCALER_NATIVE 1u /* its choice of `graphics.upscaler` */

/* Whether a choice of a setting can run. The first of each can everywhere. */
typedef bool tb_options_offers(const tb_options_graphics *graphics, const tb_setting *setting,
                               size_t choice);

static bool tb_options_offers_upscaler(const tb_options_graphics *graphics,
                                       const tb_setting *setting, size_t choice)
{
    if (choice == TB_OPTIONS_UPSCALER_NATIVE)
    {
        /* Alone, it is what the automatic choice is. */
        return tb_renderer_upscaler_automatic(graphics->renderer) != NULL;
    }
    return tb_renderer_upscaler_available(graphics->renderer,
                                          tb_setting_choice_name(setting, choice), NULL);
}

/* What the automatic choice takes here, for a player to read beside it; NULL
 * for the engine's own. */
static const char *tb_options_automatic_upscaler(const tb_options_graphics *graphics)
{
    const tb_upscaler *const upscaler =
        graphics->renderer != NULL ? tb_renderer_upscaler_automatic(graphics->renderer) : NULL;

    return upscaler != NULL ? upscaler->title : NULL;
}

static bool tb_options_offers_lighting(const tb_options_graphics *graphics,
                                       const tb_setting *setting, size_t choice)
{
    tb_renderer_capabilities capabilities = TB_ZERO;

    (void)setting;
    (void)choice;
    tb_renderer_capabilities_of(graphics->renderer, &capabilities);
    return capabilities.ray_tracing;
}

static bool tb_options_offers_generation(const tb_options_graphics *graphics,
                                         const tb_setting *setting, size_t choice)
{
    const uint32_t most = tb_renderer_frame_generation_most(graphics->renderer, NULL);

    (void)setting;
    return choice == TB_FRAME_GENERATION_AUTO ? most > 0 : choice <= most;
}

static bool tb_options_offers_latency(const tb_options_graphics *graphics,
                                      const tb_setting *setting, size_t choice)
{
    (void)setting;
    return choice < TB_LATENCY_BOOST ||
           tb_renderer_latency_reducer_available(graphics->renderer, NULL);
}

/* Each list: the widget, whose label is of its name and `_label`; the variable
 * bound to the setting; and the widget's own variable. */
static const struct
{
    const char *widget;
    const char *chosen;
    const char *position;
    tb_options_offers *offers;
    const char *(*automatic)(const tb_options_graphics *graphics); /* or NULL */
} tb_options_lists[TB_OPTIONS_LIST_COUNT] = {
    {"lighting", "lighting", "lighting_position", tb_options_offers_lighting, NULL},
    {"upscaler", "upscaler", "upscaler_position", tb_options_offers_upscaler,
     tb_options_automatic_upscaler},
    {"frame_generation", "frame_generation", "frame_generation_position",
     tb_options_offers_generation, NULL},
    {"low_latency", "low_latency", "low_latency_position", tb_options_offers_latency, NULL},
};

static tb_widget tb_options_graphics_find(const tb_options_graphics *graphics, const char *name,
                                          const char *suffix)
{
    char path[TB_OPTIONS_GRAPHICS_PATH_CAPACITY] = {0};

    (void)tb_fmt_buffer(path, sizeof(path), TB_OPTIONS_GRAPHICS_PATH "%s%s", name, suffix);
    return tb_widget_find(graphics->screen, path);
}

static void tb_options_show(tb_widget widget, bool shown)
{
    if (tb_widget_alive(widget))
    {
        tb_widget_set_visible(widget, shown);
    }
}

/* Move the widget to its setting's choice; false where that is not offered. */
static bool tb_options_list_place(const tb_options_list *list)
{
    const size_t chosen = (size_t)tb_var_get_int(list->chosen);

    for (size_t line = 0; line < list->offered_count; line++)
    {
        if (list->offered[line] == chosen)
        {
            (void)tb_var_set_int(list->position, (int32_t)line);
            return true;
        }
    }
    return false;
}

/* Offer the choices that can run, and the one that is set whether it can or
 * not, so that the row never names another. */
static void tb_options_list_fill(tb_options_list *list)
{
    const tb_options_graphics *const graphics = list->graphics;
    const char *const name = tb_options_lists[list->index].widget;
    const tb_widget widget = tb_options_graphics_find(graphics, name, "");
    const size_t chosen = (size_t)tb_var_get_int(list->chosen);
    const char *const automatic = tb_options_lists[list->index].automatic != NULL
                                      ? tb_options_lists[list->index].automatic(graphics)
                                      : NULL;
    tb_text_builder values = {0};
    size_t start = 0;

    list->offered_count = 0;
    for (size_t choice = 0; choice < TB_OPTIONS_LIST_CAPACITY; choice++)
    {
        const size_t found = tb_str_find(list->texts, start, TB_STR_END, "\n");
        const size_t end = found == TB_STR_NOT_FOUND ? tb_str_length(list->texts) : found;

        if (choice == 0 || choice == chosen ||
            (graphics->renderer != NULL &&
             tb_options_lists[list->index].offers(graphics, tb_var_setting(list->chosen), choice)))
        {
            if (list->offered_count > 0)
            {
                tb_text_builder_append(&values, tb_text_from_cstr("\n"));
            }
            tb_text_builder_append(&values, tb_text_make(list->texts + start, end - start));
            if (choice == 0 && automatic != NULL)
            {
                tb_text_builder_append(&values, tb_text_from_cstr(" ("));
                tb_text_builder_append(&values, tb_text_from_cstr(automatic));
                tb_text_builder_append(&values, tb_text_from_cstr(")"));
            }
            list->offered[list->offered_count] = choice;
            list->offered_count++;
        }
        if (found == TB_STR_NOT_FOUND)
        {
            break;
        }
        start = end + 1;
    }
    (void)tb_widget_set(
        widget, "values",
        TB_TEMPORARY(tb_gui_value, TB_GUI_TYPE_TEXT, {.text = tb_text_builder_text(&values)}));
    tb_text_builder_release(&values);
    (void)tb_options_list_place(list);
    tb_options_show(widget, list->offered_count > 1);
    tb_options_show(tb_options_graphics_find(graphics, name, "_label"), list->offered_count > 1);
}

/* The setting's choice moved: by the widget, by Revert or by Defaults. */
static void tb_options_on_chosen(tb_var var, void *user)
{
    tb_options_list *const list = (tb_options_list *)user;

    (void)var;
    if (!tb_options_list_place(list))
    {
        tb_options_list_fill(list);
    }
}

/* The player took a line of the widget's. */
static void tb_options_on_position(tb_var var, void *user)
{
    const tb_options_list *const list = (const tb_options_list *)user;
    const size_t line = (size_t)tb_var_get_int(var);

    if (line < list->offered_count)
    {
        (void)tb_var_set_int(list->chosen, (int32_t)list->offered[line]);
    }
}

/* Read what the rows are filled for: whether it changed. */
static bool tb_options_graphics_read(tb_options_graphics *graphics)
{
    tb_rhi_device_info info = {.backend = TB_RHI_BACKEND_NULL};
    uint32_t most_generated = 0;
    bool shows_hdr = false;

    if (graphics->renderer != NULL)
    {
        tb_rhi_device_info_of(tb_renderer_device(graphics->renderer), &info);
        most_generated = tb_renderer_frame_generation_most(graphics->renderer, NULL);
        shows_hdr = tb_renderer_hdr_output_available(graphics->renderer);
    }
    const bool changed = info.backend != graphics->backend ||
                         most_generated != graphics->most_generated ||
                         shows_hdr != graphics->shows_hdr;
    graphics->backend = info.backend;
    graphics->most_generated = most_generated;
    graphics->shows_hdr = shows_hdr;
    return changed;
}

static void tb_options_graphics_fill(tb_options_graphics *graphics)
{
    bool reconstructs = false;

    for (size_t index = 0; index < TB_OPTIONS_LIST_COUNT; index++)
    {
        if (graphics->lists[index].texts != NULL)
        {
            tb_options_list_fill(&graphics->lists[index]);
        }
    }
    if (graphics->renderer != NULL)
    {
        const tb_upscaler *upscalers[TB_RENDERER_MAX_UPSCALERS] = {0};
        tb_renderer_capabilities capabilities = TB_ZERO;
        const size_t count =
            tb_renderer_upscalers(graphics->renderer, upscalers, TB_RENDERER_MAX_UPSCALERS);

        tb_renderer_capabilities_of(graphics->renderer, &capabilities);
        for (size_t index = 0; index < count && capabilities.ray_tracing; index++)
        {
            reconstructs =
                reconstructs ||
                (upscalers[index]->denoises != NULL &&
                 tb_renderer_upscaler_available(graphics->renderer, upscalers[index]->name, NULL));
        }
    }
    tb_options_show(tb_widget_find(graphics->screen, TB_OPTIONS_GRAPHICS_RECONSTRUCTION),
                    reconstructs);
    /* Where it is asked for already, the row stays, to turn it off by. */
    tb_options_show(tb_widget_find(graphics->screen, TB_OPTIONS_GRAPHICS_HDR),
                    graphics->shows_hdr || tb_setting_boolean(graphics->engine->display.hdr));
}

/* ---------------------------------------------------------------------------
 * Presets: one row that stands for many settings, some of them other rows'.
 * ------------------------------------------------------------------------- */

/* The refresh rate of the display the game is to be on; 0 for unknown. */
static uint32_t tb_options_refresh(const tb_options_graphics *graphics)
{
    const tb_options_graphics_desc *const desc = &graphics->desc;
    const tb_var chosen = tb_gui_find_setting_var(graphics->gui, desc->engine->display.monitor);
    const size_t monitor = tb_var_alive(chosen)
                               ? (size_t)tb_var_get_int(chosen)
                               : (size_t)tb_setting_integer(desc->engine->display.monitor);

    return monitor < desc->display_count ? desc->displays[monitor].refresh_millihertz : 0u;
}

/* What a preset is to this player: its settings' values on their display and device. */
static void tb_options_preset_values(const tb_options_graphics *graphics,
                                     const tb_graphics_preset *preset,
                                     tb_graphics_preset_value values[TB_GRAPHICS_PRESET_VALUES])
{
    tb_rhi_device_info info = TB_ZERO;

    if (graphics->renderer != NULL)
    {
        tb_rhi_device_info_of(tb_renderer_device(graphics->renderer), &info);
    }
    tb_graphics_preset_values(preset, graphics->engine, &info, tb_options_refresh(graphics),
                              values);
}

/* Hold a preset's values, as if the player had set each. */
static void tb_options_on_preset(tb_var var, void *user)
{
    const tb_options_graphics *const graphics = (const tb_options_graphics *)user;
    const size_t preset = (size_t)tb_var_get_int(var);
    tb_graphics_preset_value values[TB_GRAPHICS_PRESET_VALUES] = TB_ZERO;

    if (graphics->placing || preset >= graphics->desc.preset_count)
    {
        return;
    }
    tb_options_preset_values(graphics, &graphics->desc.presets[preset], values);
    for (size_t index = 0; index < TB_GRAPHICS_PRESET_VALUES; index++)
    {
        const tb_var held = tb_gui_find_setting_var(graphics->gui, values[index].setting);

        if (tb_var_type(held) == TB_GUI_TYPE_FLOAT)
        {
            (void)tb_var_set_float(held, values[index].value);
        }
        else
        {
            (void)tb_var_set_int(held, (int32_t)values[index].value);
        }
    }
}

/* Whether what the variables hold is a preset. */
static bool tb_options_is_preset(const tb_options_graphics *graphics,
                                 const tb_graphics_preset *preset)
{
    tb_graphics_preset_value values[TB_GRAPHICS_PRESET_VALUES] = TB_ZERO;

    tb_options_preset_values(graphics, preset, values);
    for (size_t index = 0; index < TB_GRAPHICS_PRESET_VALUES; index++)
    {
        const tb_var held = tb_gui_find_setting_var(graphics->gui, values[index].setting);
        const double value = tb_var_type(held) == TB_GUI_TYPE_FLOAT ? tb_var_get_float(held)
                                                                    : (double)tb_var_get_int(held);
        if (value != values[index].value)
        {
            return false;
        }
    }
    return true;
}

/* Move the row to the preset that the variables are, or past the last. */
static void tb_options_preset_place(tb_options_graphics *graphics)
{
    size_t preset = 0;

    if (!tb_var_alive(graphics->preset))
    {
        return;
    }
    while (preset < graphics->desc.preset_count &&
           !tb_options_is_preset(graphics, &graphics->desc.presets[preset]))
    {
        preset++;
    }
    if (tb_var_get_int(graphics->preset) != (int32_t)preset)
    {
        graphics->placing = true;
        (void)tb_var_set_int(graphics->preset, (int32_t)preset);
        graphics->placing = false;
    }
}

/* Take the row, with a variable for each setting that the file has none for, so
 * that a preset waits for Apply whole. */
static void tb_options_preset_open(tb_options_graphics *graphics)
{
    const tb_var preset = tb_gui_find_var(graphics->gui, "preset");
    tb_graphics_preset_value values[TB_GRAPHICS_PRESET_VALUES] = TB_ZERO;

    if (graphics->desc.preset_count == 0 ||
        !tb_widget_alive(tb_options_graphics_find(graphics, "preset", "")) ||
        !tb_var_trace(preset, tb_options_on_preset, graphics))
    {
        return;
    }
    graphics->preset = preset;
    tb_options_preset_values(graphics, &graphics->desc.presets[0], values);
    for (size_t index = 0; index < TB_GRAPHICS_PRESET_VALUES; index++)
    {
        tb_setting *const setting = values[index].setting;

        if (!tb_var_alive(tb_gui_find_setting_var(graphics->gui, setting)))
        {
            graphics->held[index] = tb_setting_type_of(setting) == TB_SETTING_NUMBER
                                        ? tb_var_float(graphics->gui, 0.0)
                                        : tb_var_int(graphics->gui, 0);
            (void)tb_var_bind_setting_deferred(graphics->held[index], setting);
        }
    }
    tb_options_preset_place(graphics);
}

static void tb_options_preset_close(tb_options_graphics *graphics)
{
    (void)tb_var_untrace(graphics->preset, tb_options_on_preset, graphics);
    graphics->preset = TB_VAR_NONE;
    for (size_t index = 0; index < TB_GRAPHICS_PRESET_VALUES; index++)
    {
        tb_var_destroy(graphics->held[index]);
        graphics->held[index] = TB_VAR_NONE;
    }
}

/* Take a row, where the screen has it whole. */
static void tb_options_list_open(tb_options_graphics *graphics, size_t index)
{
    tb_options_list *const list = &graphics->lists[index];
    const tb_widget widget = tb_options_graphics_find(graphics, tb_options_lists[index].widget, "");
    tb_gui_value values = TB_ZERO;

    *list = TB_LITERAL(tb_options_list){
        .graphics = graphics,
        .index = index,
        .chosen = tb_gui_find_var(graphics->gui, tb_options_lists[index].chosen),
        .position = tb_gui_find_var(graphics->gui, tb_options_lists[index].position)};
    if (!tb_widget_alive(widget) || tb_var_setting(list->chosen) == NULL ||
        !tb_var_trace(list->position, tb_options_on_position, list))
    {
        return;
    }
    (void)tb_var_trace(list->chosen, tb_options_on_chosen, list);
    if (tb_widget_get(widget, "values", &values) && values.type == TB_GUI_TYPE_TEXT)
    {
        list->texts = tb_text_to_cstr(NULL, values.text);
    }
}

void tb_options_graphics_close(tb_options_graphics *graphics)
{
    for (size_t index = 0; index < TB_OPTIONS_LIST_COUNT; index++)
    {
        tb_options_list *const list = &graphics->lists[index];

        (void)tb_var_untrace(list->position, tb_options_on_position, list);
        (void)tb_var_untrace(list->chosen, tb_options_on_chosen, list);
        tb_free(list->texts);
        *list = TB_LITERAL(tb_options_list){0};
    }
    tb_options_preset_close(graphics);
}

void tb_options_graphics_open(tb_options_graphics *graphics, tb_gui *gui, tb_widget screen,
                              const tb_options_graphics_desc *desc)
{
    tb_options_graphics_close(graphics);
    graphics->gui = gui;
    graphics->screen = screen;
    graphics->desc = *desc;
    graphics->engine = desc->engine;
    graphics->renderer = desc->renderer;
    for (size_t index = 0; index < TB_OPTIONS_LIST_COUNT; index++)
    {
        tb_options_list_open(graphics, index);
    }
    tb_options_preset_open(graphics);
    (void)tb_options_graphics_read(graphics);
    tb_options_graphics_fill(graphics);
}

/* Why what was asked for does not run: of rays, an upscaler, generated frames
 * and high dynamic range, the first that does not, after its row's own label. */
static void tb_options_graphics_explain(const tb_options_graphics *graphics, char *text,
                                        size_t capacity)
{
    tb_renderer_capabilities capabilities = TB_ZERO;
    tb_renderer_upscaler_status upscaler = {0};
    tb_renderer_generation_status generation = {0};
    tb_renderer_hdr_output_status hdr = {0};

    if (graphics->renderer == NULL)
    {
        return;
    }
    tb_renderer_capabilities_of(graphics->renderer, &capabilities);
    tb_renderer_upscaler_status_of(graphics->renderer, &upscaler);
    tb_renderer_generation_status_of(graphics->renderer, &generation);
    tb_renderer_hdr_output_status_of(graphics->renderer, &hdr);
    /* The renderer tells of the quality it can do, and not of rays asked for. */
    const bool rays = tb_setting_choice(graphics->engine->graphics.lighting) != 0;
    const char *why = generation.why_not.message;
    const char *row = "frame_generation";
    if (rays && !capabilities.ray_tracing)
    {
        why = capabilities.ray_tracing_reason;
        row = "lighting";
    }
    else if (upscaler.why_not.message[0] != '\0')
    {
        why = upscaler.why_not.message;
        row = "upscaler";
    }
    else if (why[0] == '\0' && hdr.why_not != NULL)
    {
        why = hdr.why_not;
        row = "hdr";
    }
    if (why[0] == '\0')
    {
        return;
    }
    const tb_widget beside = tb_options_graphics_find(graphics, row, "_label");
    const tb_widget label =
        tb_widget_alive(beside) ? beside : tb_options_graphics_find(graphics, row, "");
    const tb_text subject = tb_widget_alive(label) ? tb_widget_text(label) : TB_LITERAL(tb_text){0};
    (void)tb_fmt_buffer(text, capacity, "%.*s%s%s", (int)subject.length,
                        subject.length > 0 ? subject.bytes : "", subject.length > 0 ? ": " : "",
                        why);
}

void tb_options_graphics_update(tb_options_graphics *graphics)
{
    const tb_widget note = tb_widget_find(graphics->screen, TB_OPTIONS_GRAPHICS_NOTE);
    char text[TB_OPTIONS_NOTE_CAPACITY] = {0};

    if (!tb_widget_alive(graphics->screen) || !tb_widget_visible(graphics->screen))
    {
        return;
    }
    if (tb_options_graphics_read(graphics))
    {
        tb_options_graphics_fill(graphics);
    }
    tb_options_preset_place(graphics);
    if (!tb_widget_alive(note))
    {
        return;
    }
    tb_options_graphics_explain(graphics, text, sizeof(text));
    if (!tb_text_equal(tb_widget_text(note), tb_text_from_cstr(text)))
    {
        (void)tb_widget_set_text(note, text);
    }
    if (tb_widget_visible(note) != (text[0] != '\0'))
    {
        tb_widget_set_visible(note, text[0] != '\0');
    }
}
