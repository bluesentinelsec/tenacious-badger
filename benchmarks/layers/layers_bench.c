/* The productivity layer beside the primitives it is built from: what the
 * opinions cost.
 *
 * Each group does the same work twice, once with the primitive and once
 * through the layer above it, in turn, round after round. The line of the
 * layer's case ends with how much more an operation cost it than the
 * primitive's, and how far the rounds were from that. The aim is 5% for
 * work that a program does all the time; docs/benchmarks.md says where each
 * stands, and why where it is more.
 *
 * - **Input.** A key's value read as it was fed, beside an action mapped to
 *   it in a context of sixteen: for one tick, and for the read alone.
 * - **The loop.** A fixed-tick loop written by hand beside
 *   tb_game_loop_step(), on a clock the benchmark moves, with no window.
 * - **The canvas.** Sprites drawn through it beside quads given to the RHI
 *   by hand, on the null backend (benchmarks/render/canvas_bench.c).
 * - **The GUI.** A panel of widgets made in code beside the same panel
 *   built from a layout file. */
#include "layers_bench.h"

#include "badger/engine_settings.h"
#include "badger/fmt.h"
#include "badger/font_catalog.h"
#include "badger/game_loop.h"
#include "badger/gui.h"
#include "badger/input.h"
#include "badger/memory.h"
#include "badger/settings.h"
#include "badger/stream.h"
#include "badger/ui.h"

#include <stddef.h>
#include <stdint.h>

/* ---------------------------------------------------------------------------
 * Input: a key beside the action mapped to it.
 * ------------------------------------------------------------------------- */

#define LAYERS_INPUT_TICKS ((size_t)100000)
#define LAYERS_INPUT_READS ((size_t)2000000)
#define LAYERS_INPUT_ACTIONS ((size_t)16)
#define LAYERS_TICK_SECONDS (1.0 / 60.0)

typedef struct input_state
{
    tb_input *input;
    tb_input_player *player;
    tb_input_action jump; /* The action mapped to the key that is fed; unused by the raw input. */
    size_t count;         /* Ticks, or reads, in a run. */
} input_state;

/* An input with a context of sixteen actions on the player's stack, as a
 * game's gameplay context is: one of them is mapped to the space bar. */
static void make_mapped_input(input_state *state)
{
    static const tb_input_key keys[LAYERS_INPUT_ACTIONS] = {
        TB_INPUT_KEY_SPACE, TB_INPUT_KEY_A, TB_INPUT_KEY_B, TB_INPUT_KEY_C,
        TB_INPUT_KEY_D,     TB_INPUT_KEY_E, TB_INPUT_KEY_F, TB_INPUT_KEY_G,
        TB_INPUT_KEY_H,     TB_INPUT_KEY_I, TB_INPUT_KEY_J, TB_INPUT_KEY_K,
        TB_INPUT_KEY_L,     TB_INPUT_KEY_M, TB_INPUT_KEY_N, TB_INPUT_KEY_O,
    };
    const tb_input_trigger down = {.type = TB_INPUT_TRIGGER_DOWN};
    tb_input_context gameplay = {0};
    char name[16] = {0};

    state->input = tb_input_create(NULL);
    state->player = tb_input_player_at(state->input, 0);
    gameplay = tb_input_create_context(state->input, "gameplay");
    for (size_t index = 0; index < LAYERS_INPUT_ACTIONS; index++)
    {
        tb_input_action action = {0};

        (void)tb_fmt_buffer(name, sizeof(name), "action_%02zu", index);
        action =
            tb_input_create_action(state->input, TB_TEMPORARY(tb_input_action_desc, .name = name,
                                                              .type = TB_INPUT_VALUE_BOOL));
        tb_input_context_map(state->input, gameplay,
                             TB_TEMPORARY(tb_input_mapping_desc, .action = action,
                                          .key = keys[index], .triggers = &down,
                                          .trigger_count = 1));
        if (index == 0)
        {
            state->jump = action;
        }
    }
    tb_input_add_context(state->player, gameplay, 0);
}

/* An input with no action and no context: keys in, keys out. */
static void make_raw_input(input_state *state)
{
    state->input = tb_input_create(NULL);
    state->player = tb_input_player_at(state->input, 0);
}

/* The space bar pressed on every other tick. */
static tb_input_value space_at(size_t tick)
{
    return TB_LITERAL(tb_input_value){.x = tick % 2 == 0 ? 1.0f : 0.0f};
}

static void run_raw_ticks(void *context)
{
    const input_state *const state = (const input_state *)context;
    float sum = 0.0f;

    for (size_t tick = 0; tick < state->count; tick++)
    {
        tb_input_feed_key(state->input, TB_INPUT_DEVICE_KEYBOARD, TB_INPUT_KEY_SPACE,
                          space_at(tick));
        tb_input_tick(state->input, LAYERS_TICK_SECONDS);
        sum += tb_input_key_value(state->player, TB_INPUT_KEY_SPACE).x;
    }
    tb_bench_keep((uint64_t)sum);
}

static void run_mapped_ticks(void *context)
{
    const input_state *const state = (const input_state *)context;
    float sum = 0.0f;

    for (size_t tick = 0; tick < state->count; tick++)
    {
        tb_input_feed_key(state->input, TB_INPUT_DEVICE_KEYBOARD, TB_INPUT_KEY_SPACE,
                          space_at(tick));
        tb_input_tick(state->input, LAYERS_TICK_SECONDS);
        sum += tb_input_action_value(state->player, state->jump).x;
    }
    tb_bench_keep((uint64_t)sum);
}

static void run_raw_reads(void *context)
{
    const input_state *const state = (const input_state *)context;
    float sum = 0.0f;

    for (size_t read = 0; read < state->count; read++)
    {
        sum += tb_input_key_value(state->player, TB_INPUT_KEY_SPACE).x;
    }
    tb_bench_keep((uint64_t)sum);
}

static void run_mapped_reads(void *context)
{
    const input_state *const state = (const input_state *)context;
    float sum = 0.0f;

    for (size_t read = 0; read < state->count; read++)
    {
        sum += tb_input_action_value(state->player, state->jump).x;
    }
    tb_bench_keep((uint64_t)sum);
}

static void measure_input(tb_bench *bench)
{
    input_state raw = {0};
    input_state mapped = {0};
    tb_bench_case ticks[2] = {
        {.name = "a tick of input: a key fed, the tick, and its value read",
         .variant = "tb_input_action_value, 16 actions mapped",
         .run = run_mapped_ticks,
         .context = &mapped},
        {.name = "a tick of input: a key fed, the tick, and its value read",
         .variant = "tb_input_key_value, no actions",
         .run = run_raw_ticks,
         .context = &raw},
    };
    tb_bench_case reads[2] = {
        {.name = "read a value between ticks",
         .variant = "tb_input_action_value",
         .run = run_mapped_reads,
         .context = &mapped},
        {.name = "read a value between ticks",
         .variant = "tb_input_key_value",
         .run = run_raw_reads,
         .context = &raw},
    };

    make_raw_input(&raw);
    make_mapped_input(&mapped);
    raw.count = tb_bench_size(bench, LAYERS_INPUT_TICKS);
    mapped.count = raw.count;
    ticks[0].operations = (double)raw.count;
    ticks[1].operations = (double)raw.count;
    tb_bench_compare(bench, "layers", ticks, 2, 1);
    /* The space bar is left down, so that both reads are of a value. */
    tb_input_feed_key(raw.input, TB_INPUT_DEVICE_KEYBOARD, TB_INPUT_KEY_SPACE, space_at(0));
    tb_input_tick(raw.input, LAYERS_TICK_SECONDS);
    tb_input_feed_key(mapped.input, TB_INPUT_DEVICE_KEYBOARD, TB_INPUT_KEY_SPACE, space_at(0));
    tb_input_tick(mapped.input, LAYERS_TICK_SECONDS);
    raw.count = tb_bench_size(bench, LAYERS_INPUT_READS);
    mapped.count = raw.count;
    reads[0].operations = (double)raw.count;
    reads[1].operations = (double)raw.count;
    tb_bench_compare(bench, "layers", reads, 2, 1);
    tb_input_destroy(mapped.input);
    tb_input_destroy(raw.input);
}

/* ---------------------------------------------------------------------------
 * The loop: fixed ticks and a frame, by hand and by the game loop.
 * ------------------------------------------------------------------------- */

#define LAYERS_LOOP_FRAMES ((size_t)20000)
#define LAYERS_NANOSECONDS_PER_SECOND UINT64_C(1000000000)
/* A frame of the benchmark's clock: 144 a second, so that ticks at 60 a
 * second fall on some frames and not on others. */
#define LAYERS_FRAME_NANOSECONDS (LAYERS_NANOSECONDS_PER_SECOND / 144)
#define LAYERS_TICK_NANOSECONDS (LAYERS_NANOSECONDS_PER_SECOND / 60)

typedef struct loop_state
{
    uint64_t now; /* The clock, which only a frame and a wait move. */
    uint64_t ticks;
    uint64_t frames;
    double alpha_sum; /* What the frames were told, so that it is computed. */
    size_t count;     /* Frames in a run. */
    tb_settings *settings;
    tb_engine_settings *engine;
    tb_game_clock clock;
    tb_game_loop *loop;
} loop_state;

static uint64_t loop_now(void *context)
{
    const loop_state *const state = (const loop_state *)context;

    return state->now;
}

static void loop_wait_until(void *context, uint64_t nanoseconds)
{
    loop_state *const state = (loop_state *)context;

    if (nanoseconds > state->now)
    {
        state->now = nanoseconds;
    }
}

/* The game's part, the same whoever runs the loop. */
static void on_tick(void *context, const tb_game_time *time)
{
    loop_state *const state = (loop_state *)context;

    (void)time;
    state->ticks++;
}

static void on_frame(void *context, const tb_game_time *time)
{
    loop_state *const state = (loop_state *)context;

    state->frames++;
    state->alpha_sum += time->alpha;
    state->now += LAYERS_FRAME_NANOSECONDS;
}

static void reset_loop(void *context)
{
    loop_state *const state = (loop_state *)context;

    state->ticks = 0;
    state->frames = 0;
    state->alpha_sum = 0.0;
}

static void keep_loop(void *context)
{
    const loop_state *const state = (const loop_state *)context;

    tb_bench_keep(state->ticks + state->frames + (uint64_t)state->alpha_sum);
}

/* The loop a program writes that wants fixed ticks and nothing else: the
 * time since the last frame added up, a tick for each tick's worth of it,
 * and a frame told how far it is between two ticks. */
static void run_loop_by_hand(void *context)
{
    loop_state *const state = (loop_state *)context;
    tb_game_time time = {.tick_seconds = (double)LAYERS_TICK_NANOSECONDS /
                                         (double)LAYERS_NANOSECONDS_PER_SECOND,
                         .focused = true,
                         .visible = true};
    uint64_t last = loop_now(state);
    uint64_t owed = 0;

    for (size_t frame = 0; frame < state->count; frame++)
    {
        const uint64_t now = loop_now(state);

        owed += now - last;
        time.frame_seconds = (double)(now - last) / (double)LAYERS_NANOSECONDS_PER_SECOND;
        last = now;
        while (owed >= LAYERS_TICK_NANOSECONDS)
        {
            on_tick(state, &time);
            time.tick++;
            time.seconds = (double)time.tick * time.tick_seconds;
            owed -= LAYERS_TICK_NANOSECONDS;
        }
        time.alpha = (double)owed / (double)LAYERS_TICK_NANOSECONDS;
        on_frame(state, &time);
        time.frame++;
    }
}

static void run_game_loop(void *context)
{
    loop_state *const state = (loop_state *)context;

    for (size_t frame = 0; frame < state->count; frame++)
    {
        (void)tb_game_loop_step(state->loop);
    }
}

/* A game loop with no window, on the benchmark's clock, with the engine's
 * settings as a release build has them. */
static void make_loop(loop_state *state, bool has_input)
{
    tb_game_loop_options options = {0};

    state->settings = tb_settings_create();
    state->engine = (tb_engine_settings *)tb_calloc(1, sizeof(*state->engine));
    tb_engine_settings_add(state->settings, NULL, state->engine);
    state->clock =
        TB_LITERAL(tb_game_clock){.now = loop_now, .wait_until = loop_wait_until, .context = state};
    options.settings = state->engine;
    options.clock = &state->clock;
    options.callbacks.tick = on_tick;
    options.callbacks.frame = on_frame;
    options.callbacks.context = state;
    options.disable_input = !has_input;
    options.disable_gamepads = true;
    state->loop = tb_game_loop_create(&options);
}

static void release_loop(loop_state *state)
{
    tb_game_loop_destroy(state->loop);
    tb_settings_destroy(state->settings);
    tb_free(state->engine);
}

static void measure_loop(tb_bench *bench)
{
    loop_state by_hand = {0};
    loop_state bare = {0};
    loop_state with_input = {0};
    tb_bench_case cases[3] = {
        {.name = "a frame of a fixed-tick loop, with no window: its ticks and its frame",
         .variant = "tb_game_loop_step",
         .setup = reset_loop,
         .run = run_game_loop,
         .teardown = keep_loop,
         .context = &bare},
        {.name = "a frame of a fixed-tick loop, with no window: its ticks and its frame",
         .variant = "tb_game_loop_step, with the input it makes",
         .setup = reset_loop,
         .run = run_game_loop,
         .teardown = keep_loop,
         .context = &with_input},
        {.name = "a frame of a fixed-tick loop, with no window: its ticks and its frame",
         .variant = "a loop written by hand",
         .setup = reset_loop,
         .run = run_loop_by_hand,
         .teardown = keep_loop,
         .context = &by_hand},
    };

    make_loop(&bare, false);
    make_loop(&with_input, true);
    by_hand.count = tb_bench_size(bench, LAYERS_LOOP_FRAMES);
    bare.count = by_hand.count;
    with_input.count = by_hand.count;
    for (size_t index = 0; index < 3; index++)
    {
        cases[index].operations = (double)by_hand.count;
    }
    tb_bench_compare(bench, "layers", cases, 3, 2);
    release_loop(&with_input);
    release_loop(&bare);
}

/* ---------------------------------------------------------------------------
 * The GUI: a panel made in code, and from a layout file.
 * ------------------------------------------------------------------------- */

#define LAYERS_GUI_WIDGETS ((size_t)1000)
#define LAYERS_GUI_COLUMNS ((size_t)20)
#define LAYERS_GUI_WIDTH 1920u
#define LAYERS_GUI_HEIGHT 1080u

typedef struct gui_state
{
    tb_font_catalog *catalog;
    tb_ui_fonts fonts;
    tb_gui *gui;
    size_t widgets;
    tb_stream layout; /* The panel as a layout file's text. */
    const unsigned char *text;
    size_t length;
} gui_state;

/* A panel of labels and buttons in a grid, as a form or a tool bar is. */
static tb_widget build_panel(const gui_state *state)
{
    const tb_widget panel = tb_frame(tb_gui_root(state->gui), TB_TEMPORARY_ZERO(tb_frame_desc));
    char text[24] = {0};

    (void)tb_grid(panel, NULL);
    for (size_t index = 0; index < state->widgets; index++)
    {
        tb_widget widget = {0};

        (void)tb_fmt_buffer(text, sizeof(text), "Item %zu", index);
        if (index % 2 == 0)
        {
            widget = tb_label(panel, TB_TEMPORARY(tb_label_desc, .text = text));
        }
        else
        {
            widget = tb_button(panel, TB_TEMPORARY(tb_button_desc, .text = text));
        }
        (void)tb_grid(widget,
                      TB_TEMPORARY(tb_grid_options, .row = (int32_t)(index / LAYERS_GUI_COLUMNS),
                                   .column = (int32_t)(index % LAYERS_GUI_COLUMNS),
                                   .sticky = TB_STICKY_EW));
    }
    return panel;
}

static void run_build_in_code(void *context)
{
    const gui_state *const state = (const gui_state *)context;
    const tb_widget panel = build_panel(state);

    tb_bench_keep(tb_widget_alive(panel) ? 1 : 0);
    tb_widget_destroy(panel);
}

static void run_build_from_file(void *context)
{
    const gui_state *const state = (const gui_state *)context;
    tb_widget panel = {0};

    if (tb_gui_load(tb_gui_root(state->gui), (const char *)state->text, state->length, "panel.json",
                    &panel, NULL) != TB_GUI_FILE_OK)
    {
        return;
    }
    tb_bench_keep(tb_widget_alive(panel) ? 1 : 0);
    tb_widget_destroy(panel);
}

static void measure_gui(tb_bench *bench)
{
    gui_state state = {0};
    tb_ui_theme palette = tb_ui_theme_dark();
    tb_widget panel = {0};
    tb_bench_case cases[2] = {
        {.name = "a panel of 1,000 labels and buttons in a grid, a widget: made and destroyed",
         .variant = "tb_gui_load of a layout file",
         .run = run_build_from_file,
         .context = &state},
        {.name = "a panel of 1,000 labels and buttons in a grid, a widget: made and destroyed",
         .variant = "tb_label and tb_button in code",
         .run = run_build_in_code,
         .context = &state},
    };

    state.catalog = tb_font_catalog_create(NULL);
    if (!tb_ui_fonts_open(state.catalog, NULL, &state.fonts))
    {
        tb_bench_skip(bench, "layers",
                      "the GUI cases: this build of the engine embeds no font to lay text out in");
        tb_font_catalog_destroy(state.catalog);
        return;
    }
    tb_ui_theme_set_fonts(&palette, &state.fonts);
    state.gui =
        tb_gui_create(TB_TEMPORARY(tb_gui_options, .theme = &palette, .catalog = state.catalog));
    tb_gui_resize(state.gui, LAYERS_GUI_WIDTH, LAYERS_GUI_HEIGHT, 1.0f);
    state.widgets = tb_bench_size(bench, LAYERS_GUI_WIDGETS);
    /* The file is what the GUI itself writes of the panel made in code, so
     * the two cases build the same widgets. */
    panel = build_panel(&state);
    tb_stream_open_buffer(NULL, &state.layout);
    if (tb_gui_save(panel, &state.layout, NULL) == TB_GUI_FILE_OK)
    {
        state.text = tb_stream_buffer_bytes(&state.layout, &state.length);
        tb_widget_destroy(panel);
        cases[0].operations = (double)state.widgets;
        cases[1].operations = (double)state.widgets;
        tb_bench_compare(bench, "layers", cases, 2, 1);
    }
    else
    {
        tb_widget_destroy(panel);
        tb_bench_skip(bench, "layers", "the GUI cases: the panel could not be saved as a file");
    }
    (void)tb_stream_close(&state.layout);
    tb_gui_destroy(state.gui);
    tb_ui_fonts_close(&state.fonts);
    tb_font_catalog_destroy(state.catalog);
}

void tb_bench_layers(tb_bench *bench)
{
    if (!tb_bench_wants(bench, "layers"))
    {
        return;
    }
    measure_input(bench);
    measure_loop(bench);
    tb_bench_layers_canvas(bench);
    measure_gui(bench);
}
