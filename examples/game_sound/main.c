/* A walk among things that sound, seen from above: a fire, a brook and a
 * cart are heard from where they are. The arrows or WASD walk; Space bursts
 * sparks, more at once than there are voices; H sounds a horn that is heard
 * through them; 1, 2 and 3 go to the yard, the cellar and the ruins, whose
 * music is another; P pauses. Each kind of sound has its volume.
 *
 *     game_sound
 *     game_sound --renderer=null --frames=3     three frames, drawn by nothing
 *
 * Unplug the headphones while it plays: it moves to what there is, or goes
 * on unheard until there is something, and the line at the foot says so.
 *
 * Exit status: 0 when the window was closed; 1 when something could not be
 * opened; 77 where there is no window system or the library has no fonts. */
#include "walk.h"

#include "badger/app.h"
#include "badger/fmt.h"
#include "badger/text.h"

#include <math.h>

#define EXIT_CANNOT_RUN_HERE 77
#define TEXT_CAPACITY 320
#define VIEW_WIDTH 800.0f
#define VIEW_HEIGHT 400.0f
#define VOLUME_COUNT 5
#define COUNT_OF(array) (sizeof(array) / sizeof((array)[0]))

typedef struct program
{
    sounds sounds;
    walk walk;
    tb_app *app;
    tb_widget view;
    tb_widget status;
    tb_widget pause;
    tb_setting *volumes[VOLUME_COUNT];
    tb_widget sliders[VOLUME_COUNT];
} program;

/* ---------------------------------------------------------------------------
 * The place, drawn.
 * ------------------------------------------------------------------------- */

static tb_vec2 on_screen(tb_canvas_rect view, tb_vec2 at)
{
    return (tb_vec2){view.x + at.x / WALK_WIDTH * view.width,
                     view.y + at.y / WALK_DEPTH * view.height};
}

static void draw_named(tb_gui_paint *paint, tb_vec2 at, float radius, tb_vec4 color,
                       const char *name)
{
    const tb_canvas_rect under = {at.x - 60.0f, at.y + radius + 2.0f, 120.0f, 24.0f};

    tb_gui_paint_circle(paint, at, radius, color);
    tb_gui_paint_text(
        paint,
        &(tb_gui_text_block){.text = tb_text_from_cstr(name), .anchor = TB_GUI_ANCHOR_CENTER},
        under, (tb_vec4){1.0f, 1.0f, 1.0f, 1.0f});
}

static void draw_view(tb_widget widget, tb_gui_paint *paint, void *user)
{
    static const tb_vec4 grounds[WALK_PLACE_COUNT] = {
        {0.12f, 0.22f, 0.14f, 1.0f}, {0.10f, 0.11f, 0.16f, 1.0f}, {0.24f, 0.13f, 0.12f, 1.0f}};
    const program *const state = user;
    const walk *const seen = &state->walk;
    const tb_canvas_rect view = tb_gui_paint_rect(paint);
    const tb_mixer *const mixer = tb_audio_get_mixer(seen->audio);
    size_t count = 0;
    const walk_thing *const things = walk_things(seen->place, &count);

    (void)widget;
    tb_gui_paint_fill(paint, view, 6.0f, grounds[seen->place]);
    for (size_t index = 0; index < count; index++)
    {
        draw_named(paint, on_screen(view, walk_thing_at(seen, &things[index])), 9.0f,
                   (tb_vec4){0.95f, 0.62f, 0.25f, 1.0f}, things[index].name);
    }
    for (size_t index = 0; index < WALK_SPARKS; index++)
    {
        if (tb_mixer_voice_active(mixer, seen->sparks[index]))
        {
            tb_gui_paint_circle(paint, on_screen(view, seen->spark_at[index]), 4.0f,
                                (tb_vec4){1.0f, 0.95f, 0.6f, 1.0f});
        }
    }
    draw_named(paint, on_screen(view, seen->walker), 7.0f, (tb_vec4){0.55f, 0.8f, 1.0f, 1.0f},
               "You");
}

/* ---------------------------------------------------------------------------
 * What is asked for.
 * ------------------------------------------------------------------------- */

static void pause(program *state)
{
    walk_pause(&state->walk, !state->walk.paused);
    (void)tb_widget_set_text(state->pause, state->walk.paused ? "Go on" : "Pause");
}

static void on_pause(const tb_gui_event *event, void *user)
{
    (void)event;
    pause(user);
}

static void on_burst(const tb_gui_event *event, void *user)
{
    (void)event;
    walk_burst(&((program *)user)->walk);
}

static void on_call(const tb_gui_event *event, void *user)
{
    (void)event;
    walk_call(&((program *)user)->walk);
}

/* A slider writes its setting, which is all there is to do: the facade
 * follows the settings, and the runner keeps them for the next run. */
static void on_volume(const tb_gui_event *event, void *user)
{
    program *const state = user;

    for (size_t index = 0; index < VOLUME_COUNT; index++)
    {
        tb_gui_value value = {0};
        if (tb_widget_equal(event->widget, state->sliders[index]) &&
            tb_widget_get(event->widget, "value", &value))
        {
            (void)tb_setting_set_number(state->volumes[index], value.number);
        }
    }
}

/* ---------------------------------------------------------------------------
 * The application.
 * ------------------------------------------------------------------------- */

static void map_keys(tb_input *input)
{
    static const struct
    {
        const char *action;
        tb_input_key keys[3];
    } mapped[] = {{"left", {TB_INPUT_KEY_LEFT, TB_INPUT_KEY_A, TB_INPUT_KEY_GAMEPAD_DPAD_LEFT}},
                  {"right", {TB_INPUT_KEY_RIGHT, TB_INPUT_KEY_D, TB_INPUT_KEY_GAMEPAD_DPAD_RIGHT}},
                  {"up", {TB_INPUT_KEY_UP, TB_INPUT_KEY_W, TB_INPUT_KEY_GAMEPAD_DPAD_UP}},
                  {"down", {TB_INPUT_KEY_DOWN, TB_INPUT_KEY_S, TB_INPUT_KEY_GAMEPAD_DPAD_DOWN}}};

    for (size_t index = 0; index < COUNT_OF(mapped); index++)
    {
        (void)tb_input_map_action(input, mapped[index].action, mapped[index].keys,
                                  COUNT_OF(mapped[index].keys));
    }
}

static bool walks(tb_key key)
{
    return key == TB_KEY_LEFT || key == TB_KEY_RIGHT || key == TB_KEY_UP || key == TB_KEY_DOWN;
}

/* The keys of the walk. They are taken before the GUI has them, so that
 * Space does not press the button that has the focus as well, and an arrow
 * does not move it to another. The input's actions have seen them by then,
 * and a slider is still moved by Page Up and Page Down. */
static bool on_event(tb_app *app, const tb_window_event *event, void *user)
{
    program *const state = user;

    (void)app;
    if (event->type == TB_WINDOW_EVENT_KEY_DOWN && walks(event->key))
    {
        return true;
    }
    if (event->type != TB_WINDOW_EVENT_KEY_DOWN || event->repeat)
    {
        return false;
    }
    if (event->key == TB_KEY_SPACE)
    {
        walk_burst(&state->walk);
    }
    else if (event->key == TB_KEY_H)
    {
        walk_call(&state->walk);
    }
    else if (event->key == TB_KEY_P)
    {
        pause(state);
    }
    else if (event->key == TB_KEY_1 || event->key == TB_KEY_2 || event->key == TB_KEY_3)
    {
        (void)walk_enter(&state->walk, event->key == TB_KEY_1   ? WALK_YARD
                                       : event->key == TB_KEY_2 ? WALK_CELLAR
                                                                : WALK_RUINS);
    }
    else
    {
        return false;
    }
    return true;
}

static void say_status(const program *state)
{
    tb_audio_status status = {0};
    char text[TEXT_CAPACITY] = {0};
    const char *output = "playing on the device";

    tb_audio_get_status(state->walk.audio, &status);
    if (status.device_lost)
    {
        output = "the device went: all goes on unheard until one comes";
    }
    else if (status.output != TB_AUDIO_OUTPUT_DEVICE)
    {
        output = "no device: all goes on unheard";
    }
    (void)tb_fmt_buffer(text, sizeof(text), "%s    %s at %.0f s    %zu of %d sparks heard    %s",
                        walk_place_name(state->walk.place), status.music_path, status.music_seconds,
                        walk_sparks_heard(&state->walk), WALK_SPARKS, output);
    (void)tb_widget_set_text(state->status, text);
}

static void on_frame(tb_app *app, const tb_game_time *time, void *user)
{
    program *const state = user;
    tb_input *const input = tb_app_input(app);
    tb_vec2 way = {(tb_input_down(input, 0, "right") ? 1.0f : 0.0f) -
                       (tb_input_down(input, 0, "left") ? 1.0f : 0.0f),
                   (tb_input_down(input, 0, "down") ? 1.0f : 0.0f) -
                       (tb_input_down(input, 0, "up") ? 1.0f : 0.0f)};
    const float length = hypotf(way.x, way.y);

    if (length > 1.0f)
    {
        way = (tb_vec2){way.x / length, way.y / length};
    }
    walk_step(&state->walk, way, time->frame_seconds);
    say_status(state);
}

static void build_volumes(program *state, tb_widget root)
{
    static const char *const names[VOLUME_COUNT] = {"All", "Music", "Effects", "Places", "Voices"};
    const tb_engine_settings *const settings = tb_app_engine_settings(state->app);
    tb_setting *const followed[VOLUME_COUNT] = {
        settings->audio.master_volume, settings->audio.music_volume, settings->audio.effects_volume,
        settings->audio.ambient_volume, settings->audio.voice_volume};
    const tb_widget frame = tb_frame(root, NULL);

    (void)tb_grid(frame,
                  &(tb_grid_options){
                      .row = 2, .column_span = 4, .sticky = TB_STICKY_W, .padx = {16.0f, 16.0f}});
    for (size_t index = 0; index < VOLUME_COUNT; index++)
    {
        state->volumes[index] = followed[index];
        state->sliders[index] =
            tb_scale(frame, &(tb_scale_desc){.from = 0.0f,
                                             .to = 1.0f,
                                             .value = (float)tb_setting_number(followed[index]),
                                             .length = 130.0f,
                                             .command = on_volume,
                                             .user = state});
        (void)tb_grid(tb_label(frame, &(tb_label_desc){.text = names[index]}),
                      &(tb_grid_options){.column = (int32_t)index, .sticky = TB_STICKY_W});
        (void)tb_grid(
            state->sliders[index],
            &(tb_grid_options){.row = 1, .column = (int32_t)index, .padx = {0.0f, 16.0f}});
    }
}

static void build(program *state, tb_widget root)
{
    static const struct
    {
        const char *text;
        tb_gui_callback *command;
    } buttons[] = {{"Sparks", on_burst}, {"Horn", on_call}, {"Pause", on_pause}};

    for (size_t index = 0; index < COUNT_OF(buttons); index++)
    {
        const tb_widget button =
            tb_button(root, &(tb_button_desc){.text = buttons[index].text,
                                              .command = buttons[index].command,
                                              .user = state});
        (void)tb_grid(button, &(tb_grid_options){.column = (int32_t)index,
                                                 .padx = {index == 0 ? 16.0f : 0.0f, 8.0f},
                                                 .pady = {16.0f, 8.0f}});
        state->pause = button;
    }
    state->view = tb_canvas_widget(
        root, &(tb_canvas_widget_desc){
                  .width = VIEW_WIDTH, .height = VIEW_HEIGHT, .draw = draw_view, .user = state});
    (void)tb_grid(state->view, &(tb_grid_options){.row = 1,
                                                  .column_span = 4,
                                                  .sticky = TB_STICKY_NSEW,
                                                  .padx = {16.0f, 16.0f},
                                                  .pady = {0.0f, 8.0f}});
    build_volumes(state, root);
    state->status = tb_label(root, NULL);
    (void)tb_grid(state->status, &(tb_grid_options){.row = 3,
                                                    .column_span = 4,
                                                    .sticky = TB_STICKY_W,
                                                    .padx = {16.0f, 16.0f},
                                                    .pady = {8.0f, 4.0f}});
    (void)tb_grid(
        tb_label(root, &(tb_label_desc){.text = "Arrows: walk    Space: sparks    H: horn    "
                                                "1, 2, 3: yard, cellar, ruins    P: pause"}),
        &(tb_grid_options){.row = 4,
                           .column_span = 4,
                           .sticky = TB_STICKY_W,
                           .padx = {16.0f, 16.0f},
                           .pady = {0.0f, 16.0f}});
    (void)tb_grid_row_configure(root, 1, &(tb_grid_track){.weight = 1.0f});
    (void)tb_grid_column_configure(root, 3, &(tb_grid_track){.weight = 1.0f});
}

static bool on_start(tb_app *app, void *user)
{
    program *const state = user;

    state->app = app;
    if (tb_app_gui(app) == NULL)
    {
        tb_app_quit(app, EXIT_CANNOT_RUN_HERE);
        return true;
    }
    tb_audio_follow_settings(tb_app_audio(app), tb_app_engine_settings(app));
    if (!walk_begin(&state->walk, tb_app_audio(app)))
    {
        return false;
    }
    map_keys(tb_app_input(app));
    build(state, tb_gui_root(tb_app_gui(app)));
    (void)tb_app_attach(app, &(tb_app_attachment){.event = on_event, .user = state});
    return true;
}

int main(int count, char **values)
{
    static program state;
    tb_app_report report = {0};
    tb_app_profile profile = *tb_app_profile_desktop();
    tb_audio_options audio = {.stream_name = "Game sound"};
    int status = 1;

    profile.window_width = 860;
    profile.window_height = 620;
    walk_options(&audio, &state.sounds);
    if (sounds_make(&state.sounds))
    {
        status = tb_app_run(
            &(tb_app_desc){.name = "Game sound",
                           .profile = &profile,
                           .callbacks = {.start = on_start, .frame = on_frame, .user = &state},
                           .argument_count = count,
                           .arguments = values,
                           .audio = &audio},
            &report);
    }
    /* The sound is closed by now, and nothing reads the files. */
    sounds_free(&state.sounds);
    return report.result == TB_APP_NO_WINDOW ? EXIT_CANNOT_RUN_HERE : status;
}
