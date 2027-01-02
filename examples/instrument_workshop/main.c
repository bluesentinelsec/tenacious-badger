/* Instruments made by hand: every parameter of one has a control, which is
 * made from the table that describes it, so that an instrument of any type
 * can be worked on, those that do not exist yet included. The two rows of
 * letters, or the mouse on the keys that are drawn, play it.
 *
 *     instrument_workshop FILE.json
 *     instrument_workshop FILE.json --renderer=null --frames=3
 *
 * Save writes the file, and Write a WAV a phrase beside it. Change the file
 * in a text editor and save it there: it is heard at once, and what is wrong
 * with it is said at the foot.
 *
 * Exit status: 0 when the window was closed; 1 when something could not be
 * opened; 77 where there is no window system or the library has no fonts. */
#include "workshop.h"

#include "badger/app.h"
#include "badger/audio.h"
#include "badger/fmt.h"
#include "badger/instrument_catalog.h"
#include "badger/str.h"
#include "badger/text.h"

#include <stdlib.h>

#define EXIT_CANNOT_RUN_HERE 77
#define MOST_NAMES 128
#define MOST_ROWS 1024
#define NAME_CAPACITY 96
#define KEYS 25
#define LOWEST_NOTE 48
#define PERIOD_FRAMES 128

typedef struct program program;

/* A parameter's control. */
typedef struct row
{
    program *state;
    size_t parameter;
    tb_widget control;
    tb_widget value;
} row;

struct program
{
    workshop shop;
    bool opened;
    tb_app *app;
    tb_widget rows_in; /* What the rows are made in, for each instrument anew. */
    tb_widget keys;
    tb_widget said;
    row rows[MOST_ROWS];
    bool held[KEYS];
    int touched; /* The key that the mouse holds, or -1. */
};

/* ---------------------------------------------------------------------------
 * The parameters.
 * ------------------------------------------------------------------------- */

static bool is_chosen(const tb_sound_parameter *parameter)
{
    return parameter->unit == TB_SOUND_UNIT_CHOICE || parameter->unit == TB_SOUND_UNIT_SWITCH;
}

static void say_value(const row *of)
{
    const tb_instrument_preset *const preset = workshop_preset(&of->state->shop);
    const tb_sound_parameter *const parameter =
        tb_instrument_preset_parameter(preset, of->parameter, NULL);
    char text[NAME_CAPACITY] = {0};

    (void)tb_fmt_buffer(text, sizeof(text), "%.*f %s",
                        parameter->unit == TB_SOUND_UNIT_COUNT ? 0 : 3,
                        (double)tb_instrument_preset_get(preset, of->parameter),
                        tb_sound_unit_name(parameter->unit));
    (void)tb_widget_set_text(of->value, text);
}

static void on_slider(const tb_gui_event *event, void *user)
{
    const row *const of = user;
    workshop *const shop = &of->state->shop;
    tb_gui_value value = {0};

    (void)event;
    if (tb_widget_get(of->control, "value", &value))
    {
        workshop_set(shop, of->parameter,
                     workshop_value(
                         tb_instrument_preset_parameter(workshop_preset(shop), of->parameter, NULL),
                         value.number));
        say_value(of);
    }
}

static void on_choice(const tb_gui_event *event, void *user)
{
    const row *const of = user;
    tb_gui_value value = {0};

    (void)event;
    if (tb_widget_get(of->control, "current", &value) && value.integer >= 0)
    {
        workshop_set(&of->state->shop, of->parameter, (float)value.integer);
    }
}

static void build_row(program *state, size_t index, int32_t at)
{
    static const char *const switched[] = {"off", "on"};
    const tb_instrument_preset *const preset = workshop_preset(&state->shop);
    const tb_sound_parameter *const parameter = tb_instrument_preset_parameter(preset, index, NULL);
    const float value = tb_instrument_preset_get(preset, index);
    row *const made = &state->rows[index];
    const tb_widget name = tb_label(state->rows_in, &(tb_label_desc){.text = parameter->name});

    *made = (row){.state = state, .parameter = index};
    (void)tb_grid(name,
                  &(tb_grid_options){.row = at, .sticky = TB_STICKY_W, .padx = {24.0f, 16.0f}});
    (void)tb_tooltip(name, &(tb_tooltip_desc){.text = parameter->doc});
    if (is_chosen(parameter))
    {
        const bool choice = parameter->unit == TB_SOUND_UNIT_CHOICE;
        made->control = tb_combobox(
            state->rows_in,
            &(tb_combobox_desc){.values = choice ? parameter->choices : switched,
                                .value_count = choice ? (size_t)parameter->maximum + 1 : 2,
                                .current = (int32_t)value,
                                .command = on_choice,
                                .user = made});
    }
    else
    {
        made->control =
            tb_scale(state->rows_in, &(tb_scale_desc){.to = 1.0f,
                                                      .value = workshop_position(parameter, value),
                                                      .length = 320.0f,
                                                      .command = on_slider,
                                                      .user = made});
        made->value = tb_label(state->rows_in, NULL);
        (void)tb_grid(made->value,
                      &(tb_grid_options){
                          .row = at, .column = 2, .sticky = TB_STICKY_W, .padx = {16.0f, 16.0f}});
        say_value(made);
    }
    (void)tb_grid(
        made->control,
        &(tb_grid_options){.row = at, .column = 1, .sticky = TB_STICKY_W, .pady = {3.0f, 3.0f}});
}

/* A row for each parameter of the instrument, under the name of the layer or
 * the effect it is of. */
static void build_rows(program *state)
{
    const tb_instrument_preset *const preset = workshop_preset(&state->shop);
    const size_t count = tb_instrument_preset_parameter_count(preset);
    const char *last = NULL;
    int32_t at = 0;

    tb_widget_destroy(state->rows_in);
    state->rows_in =
        tb_scrollframe(tb_gui_root(tb_app_gui(state->app)),
                       &(tb_scrollframe_desc){.width = 640.0f, .height = 360.0f, .border = true});
    (void)tb_grid(state->rows_in, &(tb_grid_options){.row = 1,
                                                     .column_span = 7,
                                                     .sticky = TB_STICKY_NSEW,
                                                     .padx = {16.0f, 16.0f}});
    for (size_t index = 0; index < count && index < MOST_ROWS; index++)
    {
        const char *part = NULL;
        (void)tb_instrument_preset_parameter(preset, index, &part);
        if (last == NULL || !tb_str_equal(last, part))
        {
            const char *const title =
                part[0] != '\0' ? part : (index == 0 ? "The whole instrument" : "Its sound");
            (void)tb_grid(tb_label(state->rows_in, &(tb_label_desc){.text = title}),
                          &(tb_grid_options){.row = at,
                                             .column_span = 3,
                                             .sticky = TB_STICKY_W,
                                             .padx = {8.0f, 8.0f},
                                             .pady = {12.0f, 4.0f}});
            at++;
            last = part;
        }
        build_row(state, index, at);
        at++;
    }
}

/* ---------------------------------------------------------------------------
 * The keys.
 * ------------------------------------------------------------------------- */

/* The two rows of letters, by where they are, each from a C, with the black
 * keys on the row above it. */
static const tb_key computer_keys[KEYS] = {
    TB_KEY_Z, TB_KEY_S, TB_KEY_X, TB_KEY_D, TB_KEY_C, TB_KEY_V, TB_KEY_G, TB_KEY_B, TB_KEY_H,
    TB_KEY_N, TB_KEY_J, TB_KEY_M, TB_KEY_Q, TB_KEY_2, TB_KEY_W, TB_KEY_3, TB_KEY_E, TB_KEY_R,
    TB_KEY_5, TB_KEY_T, TB_KEY_6, TB_KEY_Y, TB_KEY_7, TB_KEY_U, TB_KEY_I};

static bool is_black(int key)
{
    const int of_octave = key % 12;

    return of_octave == 1 || of_octave == 3 || of_octave == 6 || of_octave == 8 || of_octave == 10;
}

/* Every key is as wide as another here, black or white. */
static tb_canvas_rect key_rect(tb_canvas_rect all, int key)
{
    const float width = all.width / (float)KEYS;

    return (tb_canvas_rect){all.x + width * (float)key, all.y, width - 2.0f,
                            is_black(key) ? all.height * 0.65f : all.height};
}

static void draw_keys(tb_widget widget, tb_gui_paint *paint, void *user)
{
    const program *const state = user;
    const tb_vec4 accent = tb_gui_theme(tb_app_gui(state->app))->colors[TB_UI_COLOR_ACCENT];
    const tb_vec4 ivory = {0.96f, 0.95f, 0.92f, 1.0f};
    const tb_vec4 ebony = {0.30f, 0.30f, 0.33f, 1.0f};

    (void)widget;
    for (int key = 0; key < KEYS; key++)
    {
        tb_gui_paint_fill(paint, key_rect(tb_gui_paint_rect(paint), key), 3.0f,
                          state->held[key] || state->touched == key ? accent
                          : is_black(key)                           ? ebony
                                                                    : ivory);
    }
}

static void touch(program *state, int key)
{
    if (key == state->touched)
    {
        return;
    }
    if (state->touched >= 0)
    {
        workshop_note(&state->shop, LOWEST_NOTE + state->touched, false);
    }
    if (key >= 0)
    {
        workshop_note(&state->shop, LOWEST_NOTE + key, true);
    }
    state->touched = key;
}

static void on_mouse(const tb_gui_event *event, void *user)
{
    program *const state = user;
    const tb_canvas_rect all = tb_widget_rect(event->widget);
    const int key = (int)((event->position.x - all.x) / all.width * (float)KEYS);

    if (event->kind == TB_GUI_EVENT_RELEASE)
    {
        touch(state, -1);
    }
    else if (event->kind == TB_GUI_EVENT_PRESS || state->touched >= 0)
    {
        touch(state, key >= 0 && key < KEYS ? key : -1);
    }
}

static void let_go(program *state)
{
    touch(state, -1);
    for (int key = 0; key < KEYS; key++)
    {
        if (state->held[key])
        {
            workshop_note(&state->shop, LOWEST_NOTE + key, false);
            state->held[key] = false;
        }
    }
}

/* A letter plays, before the GUI has it, unless it is held with another that
 * makes a shortcut. */
static bool on_event(tb_app *app, const tb_window_event *event, void *user)
{
    program *const state = user;
    const uint32_t shortcut = TB_MODIFIER_CONTROL | TB_MODIFIER_ALT | TB_MODIFIER_SUPER;
    const bool down = event->type == TB_WINDOW_EVENT_KEY_DOWN;

    (void)app;
    if (event->type == TB_WINDOW_EVENT_FOCUS_LOST)
    {
        let_go(state);
    }
    if ((!down && event->type != TB_WINDOW_EVENT_KEY_UP) ||
        (down && (event->modifiers & shortcut) != 0))
    {
        return false;
    }
    for (int key = 0; key < KEYS; key++)
    {
        if (computer_keys[key] == event->key)
        {
            if (state->held[key] != down)
            {
                workshop_note(&state->shop, LOWEST_NOTE + key, down);
                state->held[key] = down;
            }
            return down;
        }
    }
    return false;
}

/* ---------------------------------------------------------------------------
 * What is asked for.
 * ------------------------------------------------------------------------- */

static void on_catalog(const tb_gui_event *event, void *user)
{
    program *const state = user;
    tb_gui_value value = {0};

    if (tb_widget_get(event->widget, "current", &value) && value.integer >= 0 &&
        workshop_begin_from(&state->shop, tb_instrument_catalog_at((size_t)value.integer).name))
    {
        build_rows(state);
    }
}

static void on_type(const tb_gui_event *event, void *user)
{
    program *const state = user;
    const tb_instrument_types *const types = tb_band_types(state->shop.band);
    tb_gui_value value = {0};

    if (tb_widget_get(event->widget, "current", &value) && value.integer >= 0 &&
        workshop_begin_type(&state->shop,
                            tb_instrument_types_at(types, (size_t)value.integer)->name))
    {
        build_rows(state);
    }
}

static void on_save(const tb_gui_event *event, void *user)
{
    (void)event;
    (void)workshop_save(&((program *)user)->shop);
}

static void on_export(const tb_gui_event *event, void *user)
{
    (void)event;
    (void)workshop_export(&((program *)user)->shop);
}

/* ---------------------------------------------------------------------------
 * The application.
 * ------------------------------------------------------------------------- */

static void on_frame(tb_app *app, const tb_game_time *time, void *user)
{
    program *const state = user;

    (void)app;
    (void)time;
    if (workshop_update(&state->shop))
    {
        build_rows(state);
    }
    (void)tb_widget_set_text(state->said, state->shop.said);
}

static void place_in_bar(tb_widget widget, int32_t column)
{
    (void)tb_grid(widget, &(tb_grid_options){.column = column,
                                             .sticky = TB_STICKY_W,
                                             .padx = {column == 0 ? 16.0f : 0.0f, 8.0f},
                                             .pady = {16.0f, 8.0f}});
}

static void build_bar(program *state, tb_widget root)
{
    static char names[MOST_NAMES][TB_INSTRUMENT_CATALOG_NAME_SIZE];
    const tb_instrument_types *const types = tb_band_types(state->shop.band);
    const char *values[MOST_NAMES] = {0};
    size_t count = 0;

    for (; count < tb_instrument_catalog_count() && count < MOST_NAMES; count++)
    {
        (void)tb_fmt_buffer(names[count], sizeof(names[count]), "%s",
                            tb_instrument_catalog_at(count).name);
        values[count] = names[count];
    }
    place_in_bar(tb_label(root, &(tb_label_desc){.text = "From"}), 0);
    place_in_bar(tb_combobox(root, &(tb_combobox_desc){.values = values,
                                                       .value_count = count,
                                                       .current = -1,
                                                       .height = 16,
                                                       .command = on_catalog,
                                                       .user = state}),
                 1);
    for (count = 0; count < tb_instrument_types_count(types) && count < MOST_NAMES; count++)
    {
        values[count] = tb_instrument_types_at(types, count)->name;
    }
    place_in_bar(tb_label(root, &(tb_label_desc){.text = "or new, of type"}), 2);
    place_in_bar(tb_combobox(root, &(tb_combobox_desc){.values = values,
                                                       .value_count = count,
                                                       .current = -1,
                                                       .height = 16,
                                                       .command = on_type,
                                                       .user = state}),
                 3);
    place_in_bar(
        tb_button(root, &(tb_button_desc){.text = "Save", .command = on_save, .user = state}), 4);
    place_in_bar(
        tb_button(root,
                  &(tb_button_desc){.text = "Write a WAV", .command = on_export, .user = state}),
        5);
}

static void build(program *state, tb_widget root)
{
    build_bar(state, root);
    build_rows(state);
    state->keys = tb_canvas_widget(
        root, &(tb_canvas_widget_desc){
                  .width = 640.0f, .height = 110.0f, .draw = draw_keys, .user = state});
    (void)tb_grid(state->keys, &(tb_grid_options){.row = 2,
                                                  .column_span = 7,
                                                  .sticky = TB_STICKY_EW,
                                                  .padx = {16.0f, 16.0f},
                                                  .pady = {12.0f, 8.0f}});
    (void)tb_bind(state->keys, TB_GUI_EVENT_PRESS, on_mouse, state);
    (void)tb_bind(state->keys, TB_GUI_EVENT_MOTION, on_mouse, state);
    (void)tb_bind(state->keys, TB_GUI_EVENT_RELEASE, on_mouse, state);
    state->said = tb_label(root, NULL);
    (void)tb_grid(state->said, &(tb_grid_options){.row = 3,
                                                  .column_span = 7,
                                                  .sticky = TB_STICKY_W,
                                                  .padx = {16.0f, 16.0f},
                                                  .pady = {0.0f, 16.0f}});
    (void)tb_grid_row_configure(root, 1, &(tb_grid_track){.weight = 1.0f});
    (void)tb_grid_column_configure(root, 6, &(tb_grid_track){.weight = 1.0f});
}

static const char *file_path = "instrument.json";

static bool on_start(tb_app *app, void *user)
{
    program *const state = user;
    tb_audio *const audio = tb_app_audio(app);

    state->app = app;
    state->touched = -1;
    if (tb_app_gui(app) == NULL)
    {
        tb_app_quit(app, EXIT_CANNOT_RUN_HERE);
        return true;
    }
    state->opened =
        workshop_open(&state->shop, file_path, (float)tb_audio_get_format(audio).sample_rate);
    if (!state->opened ||
        tb_audio_play_unit(audio, tb_band_render, state->shop.band, NULL, NULL) != TB_AUDIO_OK)
    {
        (void)tb_fmt_print_error("instrument_workshop: %s\n", state->shop.said);
        return false;
    }
    tb_audio_follow_settings(audio, tb_app_engine_settings(app));
    build(state, tb_gui_root(tb_app_gui(app)));
    (void)tb_app_attach(app, &(tb_app_attachment){.event = on_event, .user = state});
    return true;
}

/* Take the file from the arguments: the rest are settings, which the runner
 * reads. How many are left. */
static int take_file(int count, char **values)
{
    int kept = 1;

    for (int index = 1; index < count; index++)
    {
        if (tb_str_starts_with(values[index], "--"))
        {
            values[kept] = values[index];
            kept++;
        }
        else
        {
            file_path = values[index];
        }
    }
    return kept;
}

int main(int count, char **values)
{
    static program state;
    tb_app_report report = {0};
    tb_app_profile profile = *tb_app_profile_desktop();

    profile.window_width = 800;
    profile.window_height = 680;
    count = take_file(count, values);
    const int status = tb_app_run(
        &(tb_app_desc){.name = "Instrument workshop",
                       .profile = &profile,
                       .callbacks = {.start = on_start, .frame = on_frame, .user = &state},
                       .argument_count = count,
                       .arguments = values,
                       .prompt_events = true,
                       .audio = &(tb_audio_options){.period_frames = PERIOD_FRAMES,
                                                    .stream_name = "Instrument workshop"}},
        &report);

    /* The sound is closed by now, and nothing calls the band. */
    if (state.shop.band != NULL)
    {
        workshop_close(&state.shop);
    }
    return report.result == TB_APP_NO_WINDOW ? EXIT_CANNOT_RUN_HERE : status;
}
