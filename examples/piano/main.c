/* A piano played on the computer's keyboard: the two rows of letters are
 * two octaves and more, Space is the pedal, Left and Right move the octave,
 * and Up and Down say how hard the keys are struck. The mouse plays the
 * keyboard that is drawn, and a MIDI keyboard plays too, once it is asked
 * for. Every instrument of the catalog can be played.
 *
 *     piano
 *     piano --renderer=null --frames=3     three frames, drawn by nothing
 *
 * What makes it quick to answer, of which each is one line below:
 *   - the device is asked for short blocks       tb_audio_options.period_frames
 *   - window events are taken as they come       tb_app_desc.prompt_events
 *   - nothing is queued between band and device  tb_audio_play_unit()
 *   - a MIDI port is read by the block it plays  tb_band_listen()
 * The window says how long the last key took, and how far ahead of the
 * speakers the device says it is.
 *
 * Exit status: 0 when the window was closed; 1 when something could not be
 * opened; 77 where there is no window system or the library has no fonts. */
#include "piano.h"

#include "badger/app.h"
#include "badger/audio.h"
#include "badger/fmt.h"
#include "badger/instrument_catalog.h"
#include "badger/text.h"

#include <stdlib.h>

#define EXIT_CANNOT_RUN_HERE 77
#define MOST_INSTRUMENTS 128
#define MOST_PORTS 16
#define TEXT_CAPACITY 320
#define WHITE_KEYS 21
#define KEYS_WIDTH 840.0f
#define KEYS_HEIGHT 220.0f
/* A block of 128 frames is under 3 ms at any rate that a device has. */
#define PERIOD_FRAMES 128

typedef struct program
{
    piano piano;
    bool opened;
    tb_app *app;
    tb_widget instruments;
    tb_widget keys;
    tb_widget status;
    tb_widget midi_name;
    tb_midi_system *midi;
    tb_midi_input *input;
    tb_midi_map *map;
    size_t next_port; /* The one that the button opens next. */
} program;

/* ---------------------------------------------------------------------------
 * The keyboard that is drawn.
 * ------------------------------------------------------------------------- */

/* Where each key of an octave is: white ones by their number among the white,
 * black ones by the white key that they are on the right of. */
static const struct
{
    bool black;
    int white;
} octave[12] = {{false, 0}, {true, 0},  {false, 1}, {true, 1},  {false, 2}, {false, 3},
                {true, 3},  {false, 4}, {true, 4},  {false, 5}, {true, 5},  {false, 6}};

static tb_canvas_rect key_rect(tb_canvas_rect all, int key)
{
    const float width = all.width / (float)WHITE_KEYS;
    const float left = all.x + width * (float)(octave[key % 12].white + 7 * (key / 12));

    if (octave[key % 12].black)
    {
        return (tb_canvas_rect){left + width * 0.7f, all.y, width * 0.6f, all.height * 0.6f};
    }
    return (tb_canvas_rect){left, all.y, width - 1.0f, all.height};
}

static int key_at(tb_canvas_rect all, tb_vec2 point)
{
    int found = -1;

    for (int key = 0; key < PIANO_KEYS; key++)
    {
        const tb_canvas_rect rect = key_rect(all, key);
        const bool inside = point.x >= rect.x && point.x < rect.x + rect.width &&
                            point.y >= rect.y && point.y < rect.y + rect.height;
        if (inside && (found < 0 || octave[key % 12].black))
        {
            found = key;
        }
    }
    return found;
}

static void draw_key(const program *state, tb_gui_paint *paint, int key)
{
    const bool black = octave[key % 12].black;
    const tb_vec4 accent = tb_gui_theme(tb_app_gui(state->app))->colors[TB_UI_COLOR_ACCENT];
    const tb_vec4 ivory = {0.96f, 0.95f, 0.92f, 1.0f};
    const tb_vec4 ebony = {0.09f, 0.09f, 0.10f, 1.0f};
    const tb_canvas_rect rect = key_rect(tb_gui_paint_rect(paint), key);
    const tb_canvas_rect name = {rect.x, rect.y + rect.height - 34.0f, rect.width, 28.0f};
    char label[TB_WINDOW_TEXT_CAPACITY] = {0};

    tb_gui_paint_fill(paint, rect, 4.0f,
                      piano_is_held(&state->piano, key) ? accent : (black ? ebony : ivory));
    if (piano_key_of(key) != TB_KEY_UNKNOWN &&
        tb_window_system_key_label(tb_app_window_system(state->app), piano_key_of(key), label,
                                   sizeof(label)))
    {
        tb_gui_paint_text(
            paint,
            &(tb_gui_text_block){.text = tb_text_from_cstr(label), .anchor = TB_GUI_ANCHOR_CENTER},
            name, black ? ivory : ebony);
    }
}

static void draw_keys(tb_widget widget, tb_gui_paint *paint, void *user)
{
    (void)widget;
    for (int black = 0; black < 2; black++)
    {
        for (int key = 0; key < PIANO_KEYS; key++)
        {
            if (octave[key % 12].black == (black == 1))
            {
                draw_key(user, paint, key);
            }
        }
    }
}

/* The mouse holds the key it is on, and another as it slides there. */
static void on_mouse(const tb_gui_event *event, void *user)
{
    program *const state = user;

    if (event->kind == TB_GUI_EVENT_RELEASE)
    {
        piano_touch(&state->piano, -1);
    }
    else if (event->kind == TB_GUI_EVENT_PRESS || state->piano.held[PIANO_MOUSE] != 0)
    {
        piano_touch(&state->piano, key_at(tb_widget_rect(event->widget), event->position));
    }
}

/* ---------------------------------------------------------------------------
 * What is chosen.
 * ------------------------------------------------------------------------- */

static void on_instrument(const tb_gui_event *event, void *user)
{
    program *const state = user;
    tb_gui_value value = {0};

    (void)event;
    if (tb_widget_get(state->instruments, "current", &value) && value.integer >= 0)
    {
        piano_choose(&state->piano, (size_t)value.integer);
    }
}

static void stop_listening(program *state)
{
    tb_band_listen(state->piano.band, 0, NULL, NULL);
    tb_midi_input_close(state->input);
    tb_midi_map_destroy(state->map);
    state->input = NULL;
    state->map = NULL;
}

/* Each press goes on to the next MIDI keyboard, and after the last to none.
 * The system is opened by the first, since Windows may take seconds to start
 * the service that has the ports. */
static void on_midi(const tb_gui_event *event, void *user)
{
    program *const state = user;
    tb_midi_port_info ports[MOST_PORTS] = {0};
    tb_midi_error error = {0};
    size_t count = 0;

    (void)event;
    stop_listening(state);
    if (state->midi == NULL && tb_midi_system_open(NULL, &state->midi, &error) != TB_MIDI_OK)
    {
        (void)tb_widget_set_text(state->midi_name, error.message);
        return;
    }
    count = tb_midi_system_list(state->midi, TB_MIDI_INPUT, ports, MOST_PORTS);
    count = count < MOST_PORTS ? count : MOST_PORTS;
    if (state->next_port >= count)
    {
        (void)tb_widget_set_text(state->midi_name, count == 0 ? "None is plugged in" : "None");
        state->next_port = 0;
        return;
    }
    const tb_midi_port_info *const port = &ports[state->next_port];
    state->next_port++;
    if (tb_midi_input_open(state->midi, port->id, &state->input, &error) != TB_MIDI_OK)
    {
        (void)tb_widget_set_text(state->midi_name, error.message);
        return;
    }
    state->map = tb_midi_map_create(NULL, NULL);
    tb_band_listen(state->piano.band, 0, state->input, state->map);
    (void)tb_widget_set_text(state->midi_name, port->name);
}

/* ---------------------------------------------------------------------------
 * The application.
 * ------------------------------------------------------------------------- */

/* A key, before the GUI has it: the piano's unless it is held with another
 * that makes a shortcut, or a list is open that it moves in. */
static bool on_event(tb_app *app, const tb_window_event *event, void *user)
{
    program *const state = user;
    const uint32_t shortcut = TB_MODIFIER_CONTROL | TB_MODIFIER_ALT | TB_MODIFIER_SUPER;

    (void)app;
    if (event->type == TB_WINDOW_EVENT_FOCUS_LOST)
    {
        piano_let_go(&state->piano);
        return false;
    }
    if (event->type == TB_WINDOW_EVENT_KEY_UP)
    {
        /* The GUI hears of it too, which may have had its press. */
        (void)piano_key(&state->piano, event->key, false, false);
        return false;
    }
    return event->type == TB_WINDOW_EVENT_KEY_DOWN && (event->modifiers & shortcut) == 0 &&
           !tb_combobox_open(state->instruments) &&
           piano_key(&state->piano, event->key, true, event->repeat);
}

static void say_status(program *state)
{
    tb_audio_device *const device = tb_audio_get_device(tb_app_audio(state->app));
    const double wait = piano_wait(&state->piano);
    char text[TEXT_CAPACITY] = {0};
    char answer[TEXT_CAPACITY] = {0};
    tb_audio_device_latency latency = {0};

    if (device == NULL)
    {
        (void)tb_fmt_buffer(answer, sizeof(answer), "no sound device");
    }
    else
    {
        tb_audio_device_get_latency(device, &latency);
        (void)tb_fmt_buffer(answer, sizeof(answer), "device %.1f ms", latency.seconds * 1000.0);
        if (wait >= 0.0)
        {
            (void)tb_fmt_buffer(answer, sizeof(answer), "key %.1f ms, then device %.1f ms",
                                wait * 1000.0, latency.seconds * 1000.0);
        }
    }
    (void)tb_fmt_buffer(text, sizeof(text), "Octave %d    Force %.0f%%    Pedal %s    %s",
                        state->piano.octave, (double)state->piano.velocity * 100.0,
                        state->piano.pedal ? "down" : "up", answer);
    (void)tb_widget_set_text(state->status, text);
}

static void on_frame(tb_app *app, const tb_game_time *time, void *user)
{
    program *const state = user;

    (void)app;
    (void)time;
    piano_update(&state->piano);
    say_status(state);
}

static void build(program *state, tb_widget root)
{
    static char names[MOST_INSTRUMENTS][TB_INSTRUMENT_CATALOG_NAME_SIZE];
    const char *values[MOST_INSTRUMENTS] = {0};
    size_t count = tb_instrument_catalog_count();

    count = count < MOST_INSTRUMENTS ? count : MOST_INSTRUMENTS;
    for (size_t index = 0; index < count; index++)
    {
        const tb_instrument_catalog_entry entry = tb_instrument_catalog_at(index);
        (void)tb_fmt_buffer(names[index], sizeof(names[index]), "%s", entry.name);
        values[index] = names[index];
    }
    state->instruments =
        tb_combobox(root, &(tb_combobox_desc){.values = values,
                                              .value_count = count,
                                              .current = (int32_t)state->piano.wanted,
                                              .height = 16,
                                              .command = on_instrument,
                                              .user = state});
    (void)tb_grid(
        state->instruments,
        &(tb_grid_options){.sticky = TB_STICKY_W, .padx = {16.0f, 8.0f}, .pady = {16.0f, 8.0f}});
    (void)tb_grid(
        tb_button(root,
                  &(tb_button_desc){.text = "MIDI keyboard", .command = on_midi, .user = state}),
        &(tb_grid_options){.column = 1, .padx = {8.0f, 8.0f}, .pady = {16.0f, 8.0f}});
    state->midi_name = tb_label(root, &(tb_label_desc){.text = "None"});
    (void)tb_grid(state->midi_name, &(tb_grid_options){.column = 2,
                                                       .sticky = TB_STICKY_W,
                                                       .padx = {8.0f, 16.0f},
                                                       .pady = {16.0f, 8.0f}});
    state->keys = tb_canvas_widget(
        root, &(tb_canvas_widget_desc){
                  .width = KEYS_WIDTH, .height = KEYS_HEIGHT, .draw = draw_keys, .user = state});
    (void)tb_grid(state->keys, &(tb_grid_options){.row = 1,
                                                  .column_span = 3,
                                                  .sticky = TB_STICKY_NSEW,
                                                  .padx = {16.0f, 16.0f}});
    (void)tb_bind(state->keys, TB_GUI_EVENT_PRESS, on_mouse, state);
    (void)tb_bind(state->keys, TB_GUI_EVENT_MOTION, on_mouse, state);
    (void)tb_bind(state->keys, TB_GUI_EVENT_RELEASE, on_mouse, state);
    state->status = tb_label(root, NULL);
    (void)tb_grid(state->status, &(tb_grid_options){.row = 2,
                                                    .column_span = 3,
                                                    .sticky = TB_STICKY_W,
                                                    .padx = {16.0f, 16.0f},
                                                    .pady = {8.0f, 4.0f}});
    (void)tb_grid(tb_label(root, &(tb_label_desc){.text = "Space: pedal    Left, Right: octave    "
                                                          "Up, Down: force"}),
                  &(tb_grid_options){.row = 3,
                                     .column_span = 3,
                                     .sticky = TB_STICKY_W,
                                     .padx = {16.0f, 16.0f},
                                     .pady = {0.0f, 16.0f}});
    (void)tb_grid_row_configure(root, 1, &(tb_grid_track){.weight = 1.0f});
    (void)tb_grid_column_configure(root, 2, &(tb_grid_track){.weight = 1.0f});
}

static bool on_start(tb_app *app, void *user)
{
    program *const state = user;
    tb_audio *const audio = tb_app_audio(app);

    state->app = app;
    if (tb_app_gui(app) == NULL)
    {
        tb_app_quit(app, EXIT_CANNOT_RUN_HERE);
        return true;
    }
    state->opened = piano_open(&state->piano, tb_audio_get_format(audio).sample_rate);
    if (!state->opened ||
        tb_audio_play_unit(audio, piano_render, &state->piano, NULL, NULL) != TB_AUDIO_OK)
    {
        return false;
    }
    tb_audio_follow_settings(audio, tb_app_engine_settings(app));
    build(state, tb_gui_root(tb_app_gui(app)));
    (void)tb_app_attach(app, &(tb_app_attachment){.event = on_event, .user = state});
    return true;
}

int main(int count, char **values)
{
    static program state;
    tb_app_report report = {0};
    tb_app_profile profile = *tb_app_profile_desktop();

    profile.window_width = 900;
    profile.window_height = 380;
    const int status = tb_app_run(
        &(tb_app_desc){
            .name = "Piano",
            .profile = &profile,
            .callbacks = {.start = on_start, .frame = on_frame, .user = &state},
            .argument_count = count,
            .arguments = values,
            .prompt_events = true,
            .audio = &(tb_audio_options){.period_frames = PERIOD_FRAMES, .stream_name = "Piano"}},
        &report);

    /* The sound is closed by now, and nothing calls the band. */
    if (state.opened)
    {
        stop_listening(&state);
        tb_midi_system_close(state.midi);
        piano_close(&state.piano);
    }
    return report.result == TB_APP_NO_WINDOW ? EXIT_CANNOT_RUN_HERE : status;
}
