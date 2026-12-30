/* A game's menus: the main menu, the pause menu, the options, the lists of
 * saves and the prompt for a gamepad that went, played through with a fake
 * gamepad, the keys and the mouse; and each thing a game replaces, replaced
 * alone, with the rest as it was.
 *
 * Every case runs without a window and without a GPU: the GUI over a font
 * of the test data, a game loop on a clock that moves only by frames, a
 * save store in memory, and an audio facade opened offline. No case opens
 * an audio device, and none rumbles a gamepad. */
#include "badger/app.h"
#include "badger/audio.h"
#include "badger/data.h"
#include "badger/fade.h"
#include "badger/fmt.h"
#include "badger/game_loop.h"
#include "badger/game_menus.h"
#include "badger/memory.h"
#include "badger/options_menu.h"
#include "badger/save.h"
#include "badger/settings.h"
#include "badger/sound.h"
#include "badger/str.h"
#include "badger/stream.h"
#include "badger/vfs.h"
#include "badger/wav.h"

#include "../gui/gui_fixture.h"
#include "../save/save_fixture.h"
#include "badger/test.h"

#include <stdint.h>
#include <string.h>

#define MILLISECOND UINT64_C(1000000)

/* What a case remembers of what the menus said they did. */
#define TRACES_MOST 96
#define TRACE_CAPACITY 96

/* The seconds a case's fade takes each way, and frames enough for both. */
#define FADE_SECONDS 0.05
#define FADE_FRAMES 16

/* When the cases' saves say they were written: 2026-12-19 14:03:20 UTC. */
#define SAVE_TIME INT64_C(1797689000)

/* The sounds' files, and their rate. */
#define MOVE_SOUND "sounds/move.wav"
#define CHOOSE_SOUND "sounds/choose.wav"
#define SOUND_RATE 8000u

/* How a case is opened. */
enum
{
    CASE_NO_LOOP = 1u << 0,       /* The menus are given no game loop. */
    CASE_NO_SAVES = 1u << 1,      /* No save store. */
    CASE_NO_SETTINGS = 1u << 2,   /* No settings. */
    CASE_AUDIO = 1u << 3,         /* An offline audio facade, and both sounds. */
    CASE_FADE = 1u << 4,          /* A fade. */
    CASE_NO_CALLBACKS = 1u << 5,  /* None of the game's choices. */
    CASE_QUIT_CALLBACK = 1u << 6, /* The game quits by a function of its own. */
    CASE_AFTER_GUI = 1u << 7      /* The menus are updated after the GUI, not before. */
};

typedef struct menus_case
{
    gui_fixture fixture;
    tb_settings *settings;
    tb_engine_settings engine;
    tb_game_clock clock;
    uint64_t now;
    tb_game_loop *loop;
    memory_storage storage;
    tb_save_store *store;
    tb_stream sounds[2]; /* The move and the choose sounds, as WAV files. */
    size_t sound_opens[2];
    tb_audio *audio;
    tb_fade_transition fade;
    tb_game_menus *menus;
    tb_game_menus_report report;
    unsigned flags;

    /* The game. */
    int32_t level; /* Its whole state, saved and loaded. */
    int new_games;
    int titles;
    int quits;
    int customs;
    int loads;
    int saves;
    tb_save_result refuse_load; /* What loading a slot's newest save comes to, when not OK. */
    tb_save_result refuse_save; /* The same for saving. */
    bool loaded_backup;
    char slot[TB_SAVE_SLOT_CAPACITY]; /* The slot last loaded or saved in. */
    int screen_changes;
    tb_game_menus_screen changed_from;
    tb_game_menus_screen changed_to;
    char traces[TRACES_MOST][TRACE_CAPACITY];
    size_t trace_count;
    uint64_t ticks;
} menus_case;

/* ---------------------------------------------------------------------------
 * The game: what it does when the menus call it.
 * ------------------------------------------------------------------------- */

static void on_new_game(void *user)
{
    menus_case *const made = (menus_case *)user;

    made->new_games++;
    made->level = 1;
}

static tb_save_result on_load(void *user, const char *slot, bool backup, char *reason,
                              size_t capacity)
{
    menus_case *const made = (menus_case *)user;
    tb_save_data data = TB_ZERO;

    made->loads++;
    made->loaded_backup = backup;
    (void)tb_fmt_buffer(made->slot, sizeof(made->slot), "%s", slot);
    if (made->refuse_load != TB_SAVE_OK && !backup)
    {
        (void)tb_fmt_buffer(reason, capacity, "the level is not a number");
        return made->refuse_load;
    }
    const tb_save_result result = backup ? tb_save_read_backup(made->store, slot, &data)
                                         : tb_save_read(made->store, slot, &data);
    if (result == TB_SAVE_OK && data.info.body_bytes == sizeof(made->level))
    {
        memcpy(&made->level, data.body, sizeof(made->level));
    }
    tb_save_data_free(&data);
    return result;
}

static tb_save_result on_save(void *user, const char *slot, char *reason, size_t capacity)
{
    menus_case *const made = (menus_case *)user;

    made->saves++;
    (void)tb_fmt_buffer(made->slot, sizeof(made->slot), "%s", slot);
    if (made->refuse_save != TB_SAVE_OK)
    {
        (void)tb_fmt_buffer(reason, capacity, "the card is full");
        return made->refuse_save;
    }
    const tb_save_record record = {.description = "The mill",
                                   .body = &made->level,
                                   .body_bytes = sizeof(made->level),
                                   .written_seconds = SAVE_TIME + made->saves};
    return tb_save_write(made->store, slot, &record, NULL);
}

static void on_title(void *user)
{
    menus_case *const made = (menus_case *)user;

    made->titles++;
    made->level = 0;
}

static void on_quit(void *user)
{
    ((menus_case *)user)->quits++;
}

static void on_custom(void *user, tb_game_menus *menus)
{
    menus_case *const made = (menus_case *)user;

    TB_TEST_EXPECT_POINTER(menus, ==, made->menus);
    made->customs++;
}

static void on_changed(void *user, tb_game_menus_screen from, tb_game_menus_screen to)
{
    menus_case *const made = (menus_case *)user;

    made->screen_changes++;
    made->changed_from = from;
    made->changed_to = to;
}

static void on_trace(void *user, const char *what)
{
    menus_case *const made = (menus_case *)user;

    if (made->trace_count < TRACES_MOST)
    {
        (void)tb_fmt_buffer(made->traces[made->trace_count], TRACE_CAPACITY, "%s", what);
        made->trace_count++;
    }
}

/* Whether the menus said they did something. */
static bool traced(const menus_case *made, const char *what)
{
    for (size_t index = 0; index < made->trace_count; index++)
    {
        if (tb_str_equal(made->traces[index], what))
        {
            return true;
        }
    }
    return false;
}

/* ---------------------------------------------------------------------------
 * The loop, on a clock that moves by frames of ten milliseconds.
 * ------------------------------------------------------------------------- */

static uint64_t fake_now(void *context)
{
    return ((const menus_case *)context)->now;
}

static void fake_wait_until(void *context, uint64_t nanoseconds)
{
    menus_case *const made = (menus_case *)context;

    if (nanoseconds > made->now)
    {
        made->now = nanoseconds;
    }
}

static void on_tick(void *context, const tb_game_time *time)
{
    (void)time;
    ((menus_case *)context)->ticks++;
}

/* A frame as a game runs it: the menus and the GUI, in either order. */
static void run_frame(menus_case *made, double seconds)
{
    const bool after = (made->flags & CASE_AFTER_GUI) != 0;

    if (made->menus != NULL && !after)
    {
        tb_game_menus_update(made->menus, seconds);
    }
    tb_gui_update(made->fixture.gui, seconds);
    if (made->menus != NULL && after)
    {
        tb_game_menus_update(made->menus, seconds);
    }
    if (made->audio != NULL)
    {
        tb_audio_update(made->audio, seconds);
    }
}

static void on_frame(void *context, const tb_game_time *time)
{
    menus_case *const made = (menus_case *)context;

    made->now += 10 * MILLISECOND;
    run_frame(made, time->frame_seconds);
}

/* The window's events, as a game on a loop of its own gives them: to the
 * GUI, and Escape kept from the loop, which would ask to quit by it. */
static bool on_event(void *context, const tb_window_event *event)
{
    menus_case *const made = (menus_case *)context;

    tb_gui_feed_event(made->fixture.gui, event);
    return made->menus != NULL && tb_game_menus_takes_event(made->menus, event);
}

static void step(menus_case *made, size_t frames)
{
    for (size_t index = 0; index < frames; index++)
    {
        if (made->loop != NULL)
        {
            (void)tb_game_loop_step(made->loop);
        }
        else
        {
            run_frame(made, 0.01);
        }
    }
}

/* ---------------------------------------------------------------------------
 * Sound, offline.
 * ------------------------------------------------------------------------- */

static void add_sound(menus_case *made, size_t which)
{
    static const float beep[] = {0.01f, 0.02f, 0.01f, 0.0f};
    const tb_sound_spec spec = {
        .format = TB_SOUND_FORMAT_F32, .sample_rate = SOUND_RATE, .channels = 1};
    tb_sound *sound = NULL;

    TB_TEST_REQUIRE_UINT(tb_sound_create_copy(&spec, beep, sizeof(beep), NULL, &sound), ==,
                         TB_SOUND_OK);
    tb_stream_open_buffer(NULL, &made->sounds[which]);
    TB_TEST_REQUIRE_UINT(tb_wav_write(sound, &made->sounds[which], NULL), ==, TB_WAV_OK);
    tb_sound_destroy(sound);
}

static tb_audio_result open_sound(void *context, const char *path, tb_stream *stream)
{
    menus_case *const made = (menus_case *)context;
    size_t length = 0;
    size_t which = 0;

    if (tb_str_equal(path, CHOOSE_SOUND))
    {
        which = 1;
    }
    else if (!tb_str_equal(path, MOVE_SOUND))
    {
        return TB_AUDIO_NOT_FOUND;
    }
    const unsigned char *const bytes = tb_stream_buffer_bytes(&made->sounds[which], &length);
    made->sound_opens[which]++;
    tb_stream_open_memory(bytes, length, NULL, stream);
    return TB_AUDIO_OK;
}

/* An offline facade that keeps no sound, so that every play opens its
 * file, and a case counts the plays. */
static void open_audio(menus_case *made)
{
    const tb_audio_options options = {.format = {.sample_rate = SOUND_RATE, .channels = 1},
                                      .offline = true,
                                      .open_file = open_sound,
                                      .open_context = made,
                                      .no_cache = true};

    add_sound(made, 0);
    add_sound(made, 1);
    TB_TEST_REQUIRE_UINT(tb_audio_open(&options, &made->audio, NULL), ==, TB_AUDIO_OK);
}

/* ---------------------------------------------------------------------------
 * A case.
 * ------------------------------------------------------------------------- */

static tb_gamepad_state pad_state(uint32_t buttons)
{
    return TB_LITERAL(tb_gamepad_state){.connected = true, .buttons = buttons};
}

/* The description a case's menus are made from: the test's own, and what
 * the case has for it. */
static tb_game_menus_desc case_desc(menus_case *made, const tb_game_menus_desc *more)
{
    tb_game_menus_desc desc = more != NULL ? *more : TB_LITERAL(tb_game_menus_desc){0};
    const unsigned flags = made->flags;

    desc.gui = made->fixture.gui;
    desc.settings = made->settings;
    desc.engine = made->settings != NULL ? &made->engine : NULL;
    desc.loop = (flags & CASE_NO_LOOP) != 0 ? NULL : made->loop;
    desc.store = made->store;
    if (made->audio != NULL)
    {
        desc.audio = made->audio;
        desc.move_sound = MOVE_SOUND;
        desc.choose_sound = CHOOSE_SOUND;
    }
    if ((flags & CASE_FADE) != 0)
    {
        desc.fade = &made->fade;
        desc.fade_seconds = FADE_SECONDS;
    }
    desc.callbacks.screen_changed = on_changed;
    desc.callbacks.trace = on_trace;
    desc.callbacks.user = made;
    if ((flags & CASE_NO_CALLBACKS) == 0)
    {
        desc.callbacks.new_game = on_new_game;
        desc.callbacks.load = on_load;
        desc.callbacks.save = on_save;
        desc.callbacks.return_to_title = on_title;
    }
    if ((flags & CASE_QUIT_CALLBACK) != 0)
    {
        desc.callbacks.quit = on_quit;
    }
    return desc;
}

/* Everything but the menus: the GUI, the settings, the loop with a pad
 * plugged in, the store, and the sound. */
static void open_world(menus_case *made, unsigned flags)
{
    static const char values[] = "engine.tick_rate = 100\n";

    *made = TB_LITERAL(menus_case){.fade = TB_FADE_TRANSITION_INIT, .flags = flags};
    gui_fixture_open(&made->fixture, 1.0f);
    if ((flags & CASE_NO_SETTINGS) == 0)
    {
        made->settings = tb_settings_create();
        tb_engine_settings_add(made->settings,
                               TB_TEMPORARY(tb_engine_settings_options, .developer = true),
                               &made->engine);
        TB_TEST_REQUIRE_UINT(tb_settings_load_text(made->settings, TB_SETTING_LAYER_COMMAND_LINE,
                                                   values, sizeof(values) - 1, NULL, NULL),
                             ==, 0);
        made->clock = TB_LITERAL(tb_game_clock){
            .now = fake_now, .wait_until = fake_wait_until, .context = made};
        made->loop = tb_game_loop_create(TB_TEMPORARY(
            tb_game_loop_options, .settings = &made->engine,
            .callbacks = {.tick = on_tick, .frame = on_frame, .event = on_event, .context = made},
            .clock = &made->clock));
        const tb_gamepad_state plugged = pad_state(0);
        tb_game_loop_inject_gamepad(made->loop, 0, &plugged, NULL);
    }
    if ((flags & CASE_NO_SAVES) == 0)
    {
        const tb_save_storage table = memory_storage_table(&made->storage);
        TB_TEST_REQUIRE_UINT(
            tb_save_store_open(TB_TEMPORARY(tb_save_store_options, .storage = &table),
                               &made->store),
            ==, TB_SAVE_OK);
    }
    if ((flags & CASE_AUDIO) != 0)
    {
        open_audio(made);
    }
}

static void open_menus(menus_case *made, const tb_game_menus_desc *more)
{
    const tb_game_menus_desc desc = case_desc(made, more);

    TB_TEST_REQUIRE_UINT(tb_game_menus_create(&desc, &made->menus, &made->report), ==,
                         TB_GAME_MENUS_OK);
    step(made, 1);
}

static void open_case(menus_case *made, const tb_game_menus_desc *more, unsigned flags)
{
    open_world(made, flags);
    open_menus(made, more);
}

static void close_case(menus_case *made)
{
    tb_game_menus_destroy(made->menus);
    tb_audio_close(made->audio);
    for (size_t index = 0; index < 2; index++)
    {
        if (made->audio != NULL)
        {
            (void)tb_stream_close(&made->sounds[index]);
        }
    }
    tb_save_store_close(made->store);
    memory_storage_free(&made->storage);
    gui_fixture_close(&made->fixture);
    tb_game_loop_destroy(made->loop);
    tb_settings_destroy(made->settings);
}

/* ---------------------------------------------------------------------------
 * Input, and what is on the screen.
 * ------------------------------------------------------------------------- */

/* Press and let go of a button of the fake pad. */
static void press(menus_case *made, tb_gamepad_button button)
{
    const tb_gamepad_state down = pad_state(1u << button);
    const tb_gamepad_state up = pad_state(0);

    tb_game_loop_inject_gamepad(made->loop, 0, &down, NULL);
    step(made, 2);
    tb_game_loop_inject_gamepad(made->loop, 0, &up, NULL);
    step(made, 2);
}

/* Press and let go of a key, as the window would send it. */
static void key(menus_case *made, tb_key which)
{
    tb_game_loop_inject(
        made->loop, TB_TEMPORARY(tb_window_event, .type = TB_WINDOW_EVENT_KEY_DOWN, .key = which));
    step(made, 2);
    tb_game_loop_inject(
        made->loop, TB_TEMPORARY(tb_window_event, .type = TB_WINDOW_EVENT_KEY_UP, .key = which));
    step(made, 2);
}

static tb_game_menus_screen shown(const menus_case *made)
{
    return tb_game_menus_current(made->menus);
}

/* A text as a string a case compares, in one of a few buffers by turns. */
static const char *string_of(tb_text text)
{
    static char buffers[4][TB_GAME_MENUS_TEXT_CAPACITY];
    static size_t next;
    char *const buffer = buffers[next];
    const size_t length = text.length < TB_GAME_MENUS_TEXT_CAPACITY - 1
                              ? text.length
                              : TB_GAME_MENUS_TEXT_CAPACITY - 1;

    next = (next + 1) % 4;
    if (length > 0)
    {
        memcpy(buffer, text.bytes, length);
    }
    buffer[length] = '\0';
    return buffer;
}

static tb_widget focus_of(const menus_case *made)
{
    tb_gui_stats stats = {0};

    tb_gui_stats_of(made->fixture.gui, &stats);
    return stats.focus;
}

/* The name of the widget with the focus; "" when nothing has it. */
static const char *focused(const menus_case *made)
{
    return string_of(tb_widget_name(focus_of(made)));
}

static tb_widget widget_of(const menus_case *made, tb_game_menus_screen screen, const char *path)
{
    return tb_widget_find(tb_game_menus_screen_widget(made->menus, screen), path);
}

static const char *text_at(const menus_case *made, tb_game_menus_screen screen, const char *path)
{
    return string_of(tb_widget_text(widget_of(made, screen, path)));
}

static bool visible_at(const menus_case *made, tb_game_menus_screen screen, const char *path)
{
    const tb_widget widget = widget_of(made, screen, path);

    return tb_widget_alive(widget) && tb_widget_visible(widget);
}

/* The row of a menu's item, in its grid. */
static int32_t row_of(const menus_case *made, tb_game_menus_screen screen, const char *path)
{
    tb_grid_options options = {0};

    TB_TEST_REQUIRE(tb_grid_info(widget_of(made, screen, path), &options));
    return options.row;
}

/* The message dialog shown, if any: a child of the root. */
static tb_widget dialog_of(const menus_case *made)
{
    for (tb_widget child = tb_widget_first_child(tb_gui_root(made->fixture.gui));
         tb_widget_alive(child); child = tb_widget_next_sibling(child))
    {
        if (tb_widget_class_of(child) == tb_message_box_class())
        {
            return child;
        }
    }
    return TB_WIDGET_NONE;
}

/* Whether a label under a widget has a text, searched through its
 * descendants. */
static bool says(tb_widget parent, const char *text)
{
    for (tb_widget child = tb_widget_first_child(parent); tb_widget_alive(child);
         child = tb_widget_next_sibling(child))
    {
        if (tb_text_equal(tb_widget_text(child), tb_text_from_cstr(text)) || says(child, text))
        {
            return true;
        }
    }
    return false;
}

/* Show a screen, and let its fade pass. */
static void show(menus_case *made, tb_game_menus_screen screen)
{
    TB_TEST_REQUIRE_UINT(tb_game_menus_show(made->menus, screen), ==, TB_GAME_MENUS_OK);
    step(made, (made->flags & CASE_FADE) != 0 ? FADE_FRAMES : 1);
    TB_TEST_REQUIRE_UINT(shown(made), ==, screen);
}

/* Write a save of a level in a slot, as the game would. */
static void write_save(menus_case *made, const char *slot, int32_t level, int64_t seconds,
                       const char *description)
{
    const tb_save_record record = {.description = description,
                                   .body = &level,
                                   .body_bytes = sizeof(level),
                                   .written_seconds = seconds};

    TB_TEST_REQUIRE_UINT(tb_save_write(made->store, slot, &record, NULL), ==, TB_SAVE_OK);
}

/* ---------------------------------------------------------------------------
 * The whole flow, by a gamepad.
 * ------------------------------------------------------------------------- */

/* The main menu, New game, pause, Options, a volume changed and applied,
 * Back, Save to a slot, Return to title, and Continue: every step by the
 * fake pad, through the fades, with the state checked after each. */
TB_TEST(game_menus, a_whole_game_is_played_through_its_menus_by_a_gamepad)
{
    menus_case made = TB_ZERO;
    open_case(&made, NULL, CASE_FADE | CASE_AUDIO);

    /* The main menu: the first item has the focus, and with no save there
     * is nothing to continue. */
    show(&made, TB_GAME_MENUS_MAIN);
    TB_TEST_EXPECT_STRING(focused(&made), ==, "new_game");
    TB_TEST_EXPECT(!visible_at(&made, TB_GAME_MENUS_MAIN, "panel/items/continue"));
    TB_TEST_EXPECT(visible_at(&made, TB_GAME_MENUS_MAIN, "panel/items/load"));
    TB_TEST_EXPECT(!tb_game_loop_paused(made.loop));

    /* New game: the game is told while the frame is covered, and the menus
     * close. */
    press(&made, TB_GAMEPAD_BUTTON_SOUTH);
    TB_TEST_EXPECT(tb_game_menus_busy(made.menus));
    TB_TEST_EXPECT_INT(made.new_games, ==, 0);
    step(&made, FADE_FRAMES);
    TB_TEST_EXPECT(!tb_game_menus_busy(made.menus));
    TB_TEST_EXPECT_INT(made.new_games, ==, 1);
    TB_TEST_EXPECT_UINT(shown(&made), ==, TB_GAME_MENUS_NONE);
    TB_TEST_EXPECT_INT(made.level, ==, 1);
    made.level = 7;

    /* Start pauses: at once, with no fade, and the loop ticks no more. */
    press(&made, TB_GAMEPAD_BUTTON_START);
    TB_TEST_EXPECT_UINT(shown(&made), ==, TB_GAME_MENUS_PAUSE);
    TB_TEST_EXPECT(tb_game_loop_paused(made.loop));
    TB_TEST_EXPECT_STRING(focused(&made), ==, "resume");
    const uint64_t ticks_paused = made.ticks;
    step(&made, 4);
    TB_TEST_EXPECT_UINT(made.ticks, ==, ticks_paused);

    /* Options. */
    press(&made, TB_GAMEPAD_BUTTON_DPAD_DOWN);
    TB_TEST_EXPECT_STRING(focused(&made), ==, "options");
    press(&made, TB_GAMEPAD_BUTTON_SOUTH);
    step(&made, FADE_FRAMES);
    TB_TEST_REQUIRE_UINT(shown(&made), ==, TB_GAME_MENUS_OPTIONS);
    TB_TEST_EXPECT_STRING(focused(&made), ==, "tabs");

    /* The audio tab, by the shoulder; the master volume, by the pad. */
    press(&made, TB_GAMEPAD_BUTTON_RIGHT_SHOULDER);
    press(&made, TB_GAMEPAD_BUTTON_RIGHT_SHOULDER);
    TB_TEST_EXPECT_UINT(tb_notebook_selected(widget_of(&made, TB_GAME_MENUS_OPTIONS, "panel/tabs")),
                        ==, 2);
    press(&made, TB_GAMEPAD_BUTTON_DPAD_DOWN);
    TB_TEST_EXPECT_STRING(focused(&made), ==, "master_volume");
    const double volume_before = tb_setting_number(made.engine.audio.master_volume);
    press(&made, TB_GAMEPAD_BUTTON_DPAD_LEFT);
    press(&made, TB_GAMEPAD_BUTTON_DPAD_LEFT);
    const double volume_chosen =
        tb_var_get_float(tb_gui_find_var(made.fixture.gui, "master_volume"));
    TB_TEST_EXPECT_FLOAT(volume_chosen, <, volume_before);
    /* Deferred: the setting has not moved, and the status line says so. */
    TB_TEST_EXPECT_FLOAT(tb_setting_number(made.engine.audio.master_volume), ==, volume_before);
    TB_TEST_EXPECT_STRING(text_at(&made, TB_GAME_MENUS_OPTIONS, "panel/bar/status"), ==,
                          "Changes not applied");

    /* Apply. */
    TB_TEST_REQUIRE(tb_widget_focus(widget_of(&made, TB_GAME_MENUS_OPTIONS, "panel/bar/apply")));
    press(&made, TB_GAMEPAD_BUTTON_SOUTH);
    TB_TEST_EXPECT_FLOAT_NEAR(tb_setting_number(made.engine.audio.master_volume), volume_chosen,
                              1e-9);
    TB_TEST_EXPECT(traced(&made, "options applied"));

    /* Back, with nothing waiting: the pause menu, the focus where it was. */
    press(&made, TB_GAMEPAD_BUTTON_EAST);
    step(&made, FADE_FRAMES);
    TB_TEST_REQUIRE_UINT(shown(&made), ==, TB_GAME_MENUS_PAUSE);
    TB_TEST_EXPECT_STRING(focused(&made), ==, "options");
    TB_TEST_EXPECT(tb_game_loop_paused(made.loop));

    /* Save, to the first slot, which is empty: no question. */
    press(&made, TB_GAMEPAD_BUTTON_DPAD_DOWN);
    TB_TEST_EXPECT_STRING(focused(&made), ==, "save");
    press(&made, TB_GAMEPAD_BUTTON_SOUTH);
    step(&made, FADE_FRAMES);
    TB_TEST_REQUIRE_UINT(shown(&made), ==, TB_GAME_MENUS_SAVE);
    TB_TEST_EXPECT_STRING(focused(&made), ==, "slot-1");
    TB_TEST_EXPECT_STRING(text_at(&made, TB_GAME_MENUS_SAVE, "panel/slots/slot-1"), ==,
                          "slot-1: Empty");
    press(&made, TB_GAMEPAD_BUTTON_SOUTH);
    step(&made, FADE_FRAMES);
    TB_TEST_EXPECT_INT(made.saves, ==, 1);
    TB_TEST_EXPECT_STRING(made.slot, ==, "slot-1");
    TB_TEST_EXPECT(traced(&made, "saved slot-1"));
    tb_save_info saved = TB_ZERO;
    TB_TEST_EXPECT_UINT(tb_save_query(made.store, "slot-1", &saved), ==, TB_SAVE_OK);
    TB_TEST_REQUIRE_UINT(shown(&made), ==, TB_GAME_MENUS_PAUSE);
    TB_TEST_EXPECT_STRING(focused(&made), ==, "save");

    /* Return to title: asked first; Yes, the first button, has the focus. */
    press(&made, TB_GAMEPAD_BUTTON_DPAD_DOWN);
    TB_TEST_EXPECT_STRING(focused(&made), ==, "return_to_title");
    press(&made, TB_GAMEPAD_BUTTON_SOUTH);
    TB_TEST_REQUIRE(tb_widget_alive(dialog_of(&made)));
    TB_TEST_EXPECT(says(dialog_of(&made), "Return to title?"));
    TB_TEST_EXPECT_INT(made.titles, ==, 0);
    press(&made, TB_GAMEPAD_BUTTON_SOUTH);
    step(&made, FADE_FRAMES);
    TB_TEST_REQUIRE_UINT(shown(&made), ==, TB_GAME_MENUS_MAIN);
    TB_TEST_EXPECT_INT(made.titles, ==, 1);
    TB_TEST_EXPECT_INT(made.level, ==, 0);
    TB_TEST_EXPECT(!tb_game_loop_paused(made.loop));

    /* Continue is there now, and loads the save. */
    TB_TEST_EXPECT(visible_at(&made, TB_GAME_MENUS_MAIN, "panel/items/continue"));
    TB_TEST_EXPECT_STRING(focused(&made), ==, "new_game");
    press(&made, TB_GAMEPAD_BUTTON_DPAD_DOWN);
    TB_TEST_EXPECT_STRING(focused(&made), ==, "continue");
    press(&made, TB_GAMEPAD_BUTTON_SOUTH);
    step(&made, FADE_FRAMES);
    TB_TEST_EXPECT_UINT(shown(&made), ==, TB_GAME_MENUS_NONE);
    TB_TEST_EXPECT_INT(made.loads, ==, 1);
    TB_TEST_EXPECT_STRING(made.slot, ==, "slot-1");
    TB_TEST_EXPECT_INT(made.level, ==, 7);
    TB_TEST_EXPECT(traced(&made, "loaded slot-1"));
    TB_TEST_EXPECT_INT(made.new_games, ==, 1);

    /* Sounds were played, offline: for the focus moved and for choices. */
    TB_TEST_EXPECT_UINT(made.sound_opens[0], >, 3);
    TB_TEST_EXPECT_UINT(made.sound_opens[1], >, 5);
    close_case(&made);
}

/* ---------------------------------------------------------------------------
 * What the menus are made from.
 * ------------------------------------------------------------------------- */

/* With a GUI and nothing else, the menus are made of what needs nothing:
 * the two menus, with the items that lead nowhere left out, and the report
 * says what was left out and why. */
TB_TEST(game_menus, only_a_gui_is_required_and_the_report_says_what_was_left_out)
{
    menus_case made = TB_ZERO;
    open_case(&made, NULL, CASE_NO_LOOP | CASE_NO_SAVES | CASE_NO_SETTINGS | CASE_NO_CALLBACKS);

    TB_TEST_EXPECT(made.report.screens[TB_GAME_MENUS_MAIN]);
    TB_TEST_EXPECT(made.report.screens[TB_GAME_MENUS_PAUSE]);
    TB_TEST_EXPECT(!made.report.screens[TB_GAME_MENUS_OPTIONS]);
    TB_TEST_EXPECT(!made.report.screens[TB_GAME_MENUS_LOAD]);
    TB_TEST_EXPECT(!made.report.screens[TB_GAME_MENUS_SAVE]);
    TB_TEST_EXPECT(!made.report.screens[TB_GAME_MENUS_RECONNECT]);
    TB_TEST_EXPECT(made.report.items[TB_GAME_MENUS_ITEM_NEW_GAME]);
    TB_TEST_EXPECT(!made.report.items[TB_GAME_MENUS_ITEM_CONTINUE]);
    TB_TEST_EXPECT(!made.report.items[TB_GAME_MENUS_ITEM_OPTIONS]);
    TB_TEST_EXPECT(!made.report.items[TB_GAME_MENUS_ITEM_QUIT]);
    TB_TEST_EXPECT(!made.report.pauses);
    TB_TEST_EXPECT(!made.report.input);
    TB_TEST_EXPECT(!made.report.sounds);
    TB_TEST_EXPECT(!made.report.fades);
    TB_TEST_EXPECT_STRING(made.report.message, ==,
                          "no options: no settings; no loading: no saves; no saving: no saves; "
                          "no reconnect prompt: no game loop; no quit: no game loop and no quit "
                          "callback; no input bound: no game loop; no sounds: no audio; no "
                          "fades: no fade");

    show(&made, TB_GAME_MENUS_MAIN);
    TB_TEST_EXPECT(visible_at(&made, TB_GAME_MENUS_MAIN, "panel/items/new_game"));
    TB_TEST_EXPECT(!visible_at(&made, TB_GAME_MENUS_MAIN, "panel/items/continue"));
    TB_TEST_EXPECT(!visible_at(&made, TB_GAME_MENUS_MAIN, "panel/items/load"));
    TB_TEST_EXPECT(!visible_at(&made, TB_GAME_MENUS_MAIN, "panel/items/options"));
    TB_TEST_EXPECT(!visible_at(&made, TB_GAME_MENUS_MAIN, "panel/items/quit"));
    TB_TEST_EXPECT_UINT(tb_game_menus_show(made.menus, TB_GAME_MENUS_OPTIONS), ==,
                        TB_GAME_MENUS_UNAVAILABLE);
    TB_TEST_EXPECT_UINT(tb_game_menus_choose(made.menus, TB_GAME_MENUS_ITEM_QUIT), ==,
                        TB_GAME_MENUS_UNAVAILABLE);
    TB_TEST_EXPECT_UINT(tb_game_menus_load_slot(made.menus, "slot-1", false), ==,
                        TB_GAME_MENUS_UNAVAILABLE);
    TB_TEST_EXPECT(tb_game_menus_options(made.menus) == NULL);
    /* New game, with no callback: the menus close, and that is all. */
    TB_TEST_EXPECT_UINT(tb_game_menus_choose(made.menus, TB_GAME_MENUS_ITEM_NEW_GAME), ==,
                        TB_GAME_MENUS_OK);
    TB_TEST_EXPECT_UINT(shown(&made), ==, TB_GAME_MENUS_NONE);
    /* The pause menu still works, shown by the game. */
    show(&made, TB_GAME_MENUS_PAUSE);
    TB_TEST_EXPECT_STRING(focused(&made), ==, "resume");
    TB_TEST_EXPECT(!visible_at(&made, TB_GAME_MENUS_PAUSE, "panel/items/save"));
    TB_TEST_EXPECT(visible_at(&made, TB_GAME_MENUS_PAUSE, "panel/items/return_to_title"));
    close_case(&made);
}

/* A description that cannot be made into menus is refused, with the reason,
 * and the GUI is left as it was. */
TB_TEST(game_menus, a_description_that_is_wrong_is_refused_with_the_reason)
{
    menus_case made = TB_ZERO;
    open_world(&made, CASE_NO_SAVES);
    tb_gui_stats before = {0};
    tb_gui_stats_of(made.fixture.gui, &before);
    tb_game_menus *menus = NULL;
    tb_game_menus_report report = TB_ZERO;

    tb_game_menus_desc desc = case_desc(&made, NULL);
    desc.gui = NULL;
    TB_TEST_EXPECT_UINT(tb_game_menus_create(&desc, &menus, &report), ==, TB_GAME_MENUS_INVALID);
    TB_TEST_EXPECT_STRING(report.message, ==, "the menus need a GUI");
    TB_TEST_EXPECT(menus == NULL);

    desc = case_desc(&made, NULL);
    desc.engine = NULL;
    TB_TEST_EXPECT_UINT(tb_game_menus_create(&desc, &menus, &report), ==, TB_GAME_MENUS_INVALID);

    desc = case_desc(&made, NULL);
    desc.layouts[TB_GAME_MENUS_MAIN] = "ui/main.json";
    TB_TEST_EXPECT_UINT(tb_game_menus_create(&desc, &menus, &report), ==, TB_GAME_MENUS_INVALID);
    TB_TEST_EXPECT_STRING(report.message, ==, "a layout's path was given without a VFS");

    const tb_game_menus_custom_item nameless = {
        .screen = TB_GAME_MENUS_MAIN, .title = "Credits", .chosen = on_custom};
    desc = case_desc(&made, NULL);
    desc.items = &nameless;
    desc.item_count = 1;
    TB_TEST_EXPECT_UINT(tb_game_menus_create(&desc, &menus, &report), ==, TB_GAME_MENUS_INVALID);

    /* Two sets of menus in one GUI would answer to the same commands. */
    open_menus(&made, NULL);
    desc = case_desc(&made, NULL);
    TB_TEST_EXPECT_UINT(tb_game_menus_create(&desc, &menus, &report), ==, TB_GAME_MENUS_INVALID);
    TB_TEST_EXPECT_STRING(report.message, ==, "the GUI already has a command named menu_new_game");
    tb_game_menus_destroy(made.menus);
    made.menus = NULL;
    step(&made, 1);

    tb_gui_stats after = {0};
    tb_gui_stats_of(made.fixture.gui, &after);
    TB_TEST_EXPECT_UINT(after.widgets, ==, before.widgets);
    TB_TEST_EXPECT_STRING(tb_game_menus_result_name(TB_GAME_MENUS_LAYOUT_FAILED), ==,
                          "layout failed");
    TB_TEST_EXPECT_STRING(tb_game_menus_result_name((tb_game_menus_result)99), ==,
                          "unknown result");
    TB_TEST_EXPECT_STRING(tb_game_menus_screen_name(TB_GAME_MENUS_PAUSE), ==, "pause");
    close_case(&made);
}

/* ---------------------------------------------------------------------------
 * The pause menu and the loop.
 * ------------------------------------------------------------------------- */

/* The pause menu opens on the loop's `ui_menu`, pauses the loop and raises
 * `ui` over the game's contexts; the same action, Back and Resume each
 * close it, and the loop plays on. A game that turns the pause off is not
 * paused. Updating the menus after the GUI, not before, changes nothing. */
TB_TEST(game_menus, the_pause_menu_follows_the_loop_and_closes_three_ways)
{
    const unsigned orders[] = {0, CASE_AFTER_GUI};

    for (size_t order = 0; order < 2; order++)
    {
        menus_case made = TB_ZERO;
        open_case(&made, NULL, orders[order]);
        TB_TEST_CONTEXT("the menus updated %s the GUI", order == 0 ? "before" : "after");
        TB_TEST_EXPECT(made.report.pauses);
        TB_TEST_EXPECT(made.report.input);

        press(&made, TB_GAMEPAD_BUTTON_START);
        TB_TEST_REQUIRE_UINT(shown(&made), ==, TB_GAME_MENUS_PAUSE);
        TB_TEST_EXPECT(tb_game_loop_paused(made.loop));
        TB_TEST_EXPECT_UINT(made.changed_from, ==, TB_GAME_MENUS_NONE);
        TB_TEST_EXPECT_UINT(made.changed_to, ==, TB_GAME_MENUS_PAUSE);
        /* Start again resumes. */
        press(&made, TB_GAMEPAD_BUTTON_START);
        TB_TEST_EXPECT_UINT(shown(&made), ==, TB_GAME_MENUS_NONE);
        TB_TEST_EXPECT(!tb_game_loop_paused(made.loop));
        TB_TEST_EXPECT_STRING(focused(&made), ==, "");

        /* Back resumes. */
        press(&made, TB_GAMEPAD_BUTTON_START);
        press(&made, TB_GAMEPAD_BUTTON_EAST);
        TB_TEST_EXPECT_UINT(shown(&made), ==, TB_GAME_MENUS_NONE);
        TB_TEST_EXPECT(!tb_game_loop_paused(made.loop));

        /* The keyboard's Escape opens it and closes it: it is `ui_menu` and
         * Back at once, and is taken once. */
        key(&made, TB_KEY_ESCAPE);
        TB_TEST_REQUIRE_UINT(shown(&made), ==, TB_GAME_MENUS_PAUSE);
        TB_TEST_EXPECT(!tb_game_loop_quitting(made.loop));
        key(&made, TB_KEY_ESCAPE);
        TB_TEST_EXPECT_UINT(shown(&made), ==, TB_GAME_MENUS_NONE);
        TB_TEST_EXPECT(!tb_game_loop_paused(made.loop));

        /* Resume, chosen. */
        key(&made, TB_KEY_ESCAPE);
        TB_TEST_EXPECT_STRING(focused(&made), ==, "resume");
        key(&made, TB_KEY_ENTER);
        TB_TEST_EXPECT_UINT(shown(&made), ==, TB_GAME_MENUS_NONE);

        /* A cutscene: the pause menu does not open. */
        tb_game_menus_set_pause_allowed(made.menus, false);
        press(&made, TB_GAMEPAD_BUTTON_START);
        TB_TEST_EXPECT_UINT(shown(&made), ==, TB_GAME_MENUS_NONE);
        tb_game_menus_set_pause_allowed(made.menus, true);
        press(&made, TB_GAMEPAD_BUTTON_START);
        TB_TEST_EXPECT_UINT(shown(&made), ==, TB_GAME_MENUS_PAUSE);
        tb_test_context_clear();
        close_case(&made);
    }
}

/* A game that paused the loop for its own reasons is not fought: the pause
 * menu comes and goes, and the loop stays paused. The menus destroyed while
 * the pause menu shows resume what they paused. */
TB_TEST(game_menus, a_loop_the_game_paused_itself_stays_paused)
{
    menus_case made = TB_ZERO;
    open_case(&made, NULL, 0);

    tb_game_loop_set_paused(made.loop, true);
    press(&made, TB_GAMEPAD_BUTTON_START);
    TB_TEST_REQUIRE_UINT(shown(&made), ==, TB_GAME_MENUS_PAUSE);
    press(&made, TB_GAMEPAD_BUTTON_START);
    TB_TEST_EXPECT_UINT(shown(&made), ==, TB_GAME_MENUS_NONE);
    TB_TEST_EXPECT(tb_game_loop_paused(made.loop));
    tb_game_loop_set_paused(made.loop, false);

    press(&made, TB_GAMEPAD_BUTTON_START);
    TB_TEST_EXPECT(tb_game_loop_paused(made.loop));
    tb_game_menus_destroy(made.menus);
    made.menus = NULL;
    TB_TEST_EXPECT(!tb_game_loop_paused(made.loop));
    close_case(&made);
}

/* While a screen shows, `ui` is over a game's own context, so that the
 * game's action on the same button does not fire; it goes back under when
 * the menus close. */
TB_TEST(game_menus, the_ui_context_is_over_the_games_while_a_screen_shows)
{
    static const tb_input_trigger pressed = {.type = TB_INPUT_TRIGGER_PRESSED};
    menus_case made = TB_ZERO;
    open_world(&made, 0);
    tb_input *const input = tb_game_loop_input(made.loop);
    tb_input_player *const player = tb_input_player_at(input, 0);
    const tb_input_action jump = tb_input_create_action(
        input, TB_TEMPORARY(tb_input_action_desc, .name = "jump", .type = TB_INPUT_VALUE_BOOL));
    const tb_input_context gameplay = tb_input_create_context(input, "gameplay");
    tb_input_context_map(input, gameplay,
                         TB_TEMPORARY(tb_input_mapping_desc, .action = jump,
                                      .key = TB_INPUT_KEY_GAMEPAD_FACE_SOUTH, .triggers = &pressed,
                                      .trigger_count = 1));
    tb_input_add_context(player, gameplay, 10);
    open_menus(&made, NULL);

    /* Playing: south jumps. */
    const tb_gamepad_state south = pad_state(1u << TB_GAMEPAD_BUTTON_SOUTH);
    const tb_gamepad_state none = pad_state(0);
    int jumps = 0;
    tb_game_loop_inject_gamepad(made.loop, 0, &south, NULL);
    for (size_t frame = 0; frame < 3; frame++)
    {
        step(&made, 1);
        jumps += tb_input_action_triggered(player, jump) ? 1 : 0;
    }
    tb_game_loop_inject_gamepad(made.loop, 0, &none, NULL);
    step(&made, 2);
    TB_TEST_EXPECT_INT(jumps, ==, 1);

    /* The main menu: south chooses, and does not jump. */
    show(&made, TB_GAME_MENUS_MAIN);
    jumps = 0;
    tb_game_loop_inject_gamepad(made.loop, 0, &south, NULL);
    for (size_t frame = 0; frame < 3; frame++)
    {
        step(&made, 1);
        jumps += tb_input_action_triggered(player, jump) ? 1 : 0;
    }
    tb_game_loop_inject_gamepad(made.loop, 0, &none, NULL);
    step(&made, 2);
    TB_TEST_EXPECT_INT(jumps, ==, 0);
    TB_TEST_EXPECT_INT(made.new_games, ==, 1);
    TB_TEST_EXPECT_UINT(shown(&made), ==, TB_GAME_MENUS_NONE);

    /* Playing again: south jumps again. */
    jumps = 0;
    tb_game_loop_inject_gamepad(made.loop, 0, &south, NULL);
    for (size_t frame = 0; frame < 3; frame++)
    {
        step(&made, 1);
        jumps += tb_input_action_triggered(player, jump) ? 1 : 0;
    }
    TB_TEST_EXPECT_INT(jumps, ==, 1);
    close_case(&made);
}

/* A game that keeps its input to itself: the menus bind nothing, `ui_menu`
 * opens nothing, and the game shows the pause menu, which still pauses. */
TB_TEST(game_menus, a_game_that_keeps_its_input_shows_the_pause_menu_itself)
{
    menus_case made = TB_ZERO;
    const tb_game_menus_desc more = {.leave_input = true};
    open_case(&made, &more, 0);

    TB_TEST_EXPECT(!made.report.input);
    TB_TEST_EXPECT(made.report.pauses);
    press(&made, TB_GAMEPAD_BUTTON_START);
    TB_TEST_EXPECT_UINT(shown(&made), ==, TB_GAME_MENUS_NONE);
    TB_TEST_EXPECT(!tb_game_menus_takes_event(
        made.menus,
        TB_TEMPORARY(tb_window_event, .type = TB_WINDOW_EVENT_KEY_DOWN, .key = TB_KEY_ESCAPE)));
    show(&made, TB_GAME_MENUS_PAUSE);
    TB_TEST_EXPECT(tb_game_loop_paused(made.loop));
    TB_TEST_EXPECT_UINT(tb_game_menus_choose(made.menus, TB_GAME_MENUS_ITEM_RESUME), ==,
                        TB_GAME_MENUS_OK);
    TB_TEST_EXPECT(!tb_game_loop_paused(made.loop));
    close_case(&made);
}

/* ---------------------------------------------------------------------------
 * The keys and the mouse.
 * ------------------------------------------------------------------------- */

/* Nothing needs a controller either: the arrows move, Enter chooses, Escape
 * goes back, and a click chooses. */
TB_TEST(game_menus, the_keys_and_the_mouse_work_the_menus_too)
{
    menus_case made = TB_ZERO;
    open_case(&made, NULL, CASE_QUIT_CALLBACK);

    show(&made, TB_GAME_MENUS_MAIN);
    key(&made, TB_KEY_DOWN);
    TB_TEST_EXPECT_STRING(focused(&made), ==, "load");
    key(&made, TB_KEY_DOWN);
    TB_TEST_EXPECT_STRING(focused(&made), ==, "options");
    key(&made, TB_KEY_ENTER);
    TB_TEST_REQUIRE_UINT(shown(&made), ==, TB_GAME_MENUS_OPTIONS);
    key(&made, TB_KEY_ESCAPE);
    TB_TEST_REQUIRE_UINT(shown(&made), ==, TB_GAME_MENUS_MAIN);
    TB_TEST_EXPECT_STRING(focused(&made), ==, "options");
    /* Up from the first item goes round to the last. */
    key(&made, TB_KEY_UP);
    key(&made, TB_KEY_UP);
    key(&made, TB_KEY_UP);
    TB_TEST_EXPECT_STRING(focused(&made), ==, "quit");

    /* A click on New game. */
    const tb_widget new_game = widget_of(&made, TB_GAME_MENUS_MAIN, "panel/items/new_game");
    const tb_vec2 middle = gui_middle(tb_widget_rect(new_game));
    tb_window_event mouse =
        gui_mouse_event(&made.fixture, TB_WINDOW_EVENT_MOUSE_MOVED, middle.x, middle.y);
    tb_game_loop_inject(made.loop, &mouse);
    step(&made, 1);
    mouse.type = TB_WINDOW_EVENT_MOUSE_BUTTON_DOWN;
    mouse.button = TB_MOUSE_BUTTON_LEFT;
    tb_game_loop_inject(made.loop, &mouse);
    step(&made, 1);
    mouse.type = TB_WINDOW_EVENT_MOUSE_BUTTON_UP;
    tb_game_loop_inject(made.loop, &mouse);
    step(&made, 2);
    TB_TEST_EXPECT_INT(made.new_games, ==, 1);
    TB_TEST_EXPECT_UINT(shown(&made), ==, TB_GAME_MENUS_NONE);
    close_case(&made);
}

/* ---------------------------------------------------------------------------
 * Questions, and the choices a game takes over.
 * ------------------------------------------------------------------------- */

/* Quit asks first. No keeps the menu and gives the focus back; Yes quits:
 * the loop, with no callback of the game's. Back at the main menu asks the
 * same. */
TB_TEST(game_menus, quit_asks_first_and_quits_the_loop_by_default)
{
    menus_case made = TB_ZERO;
    open_case(&made, NULL, 0);

    show(&made, TB_GAME_MENUS_MAIN);
    TB_TEST_REQUIRE(tb_widget_focus(widget_of(&made, TB_GAME_MENUS_MAIN, "panel/items/quit")));
    press(&made, TB_GAMEPAD_BUTTON_SOUTH);
    TB_TEST_REQUIRE(tb_widget_alive(dialog_of(&made)));
    TB_TEST_EXPECT(says(dialog_of(&made), "Quit?"));
    TB_TEST_EXPECT(says(dialog_of(&made), "Unsaved progress will be lost."));
    /* Back answers No. */
    press(&made, TB_GAMEPAD_BUTTON_EAST);
    TB_TEST_EXPECT(!tb_widget_alive(dialog_of(&made)));
    TB_TEST_EXPECT(!tb_game_loop_quitting(made.loop));
    TB_TEST_EXPECT_UINT(shown(&made), ==, TB_GAME_MENUS_MAIN);
    TB_TEST_EXPECT_STRING(focused(&made), ==, "quit");

    /* Back at the main menu asks too; Yes quits the loop. */
    press(&made, TB_GAMEPAD_BUTTON_EAST);
    TB_TEST_REQUIRE(tb_widget_alive(dialog_of(&made)));
    press(&made, TB_GAMEPAD_BUTTON_SOUTH);
    TB_TEST_EXPECT(tb_game_loop_quitting(made.loop));
    TB_TEST_EXPECT(traced(&made, "quit"));
    close_case(&made);
}

/* Replace one thing: the game quits by a function of its own, and the loop
 * is left alone; everything else is as it was. */
TB_TEST(game_menus, replace_quit_with_the_games_own_and_the_loop_is_not_quit)
{
    menus_case made = TB_ZERO;
    open_case(&made, NULL, CASE_QUIT_CALLBACK);

    show(&made, TB_GAME_MENUS_MAIN);
    TB_TEST_EXPECT_UINT(tb_game_menus_choose(made.menus, TB_GAME_MENUS_ITEM_QUIT), ==,
                        TB_GAME_MENUS_OK);
    step(&made, 1);
    press(&made, TB_GAMEPAD_BUTTON_SOUTH);
    TB_TEST_EXPECT_INT(made.quits, ==, 1);
    TB_TEST_EXPECT(!tb_game_loop_quitting(made.loop));
    TB_TEST_EXPECT_STRING(text_at(&made, TB_GAME_MENUS_MAIN, "panel/items/quit"), ==, "Quit");
    close_case(&made);
}

/* Replace one thing: a question turned off. Quit is done at once, and
 * Return to title still asks. */
TB_TEST(game_menus, replace_a_question_with_none_and_the_others_are_still_asked)
{
    menus_case made = TB_ZERO;
    const tb_game_menus_desc more = {.unasked = {TB_ENTRY(TB_GAME_MENUS_ASK_QUIT, true)}};
    open_case(&made, &more, CASE_QUIT_CALLBACK);

    show(&made, TB_GAME_MENUS_PAUSE);
    TB_TEST_EXPECT_UINT(tb_game_menus_choose(made.menus, TB_GAME_MENUS_ITEM_PAUSE_QUIT), ==,
                        TB_GAME_MENUS_OK);
    TB_TEST_EXPECT(!tb_widget_alive(dialog_of(&made)));
    TB_TEST_EXPECT_INT(made.quits, ==, 1);
    TB_TEST_EXPECT_UINT(tb_game_menus_choose(made.menus, TB_GAME_MENUS_ITEM_RETURN_TO_TITLE), ==,
                        TB_GAME_MENUS_OK);
    step(&made, 1);
    TB_TEST_EXPECT(tb_widget_alive(dialog_of(&made)));
    TB_TEST_EXPECT_INT(made.titles, ==, 0);
    close_case(&made);
}

/* ---------------------------------------------------------------------------
 * Items.
 * ------------------------------------------------------------------------- */

/* Replace one thing: an item turned off by its field. The others keep
 * their order, close up over its row, and the first still has the focus. */
TB_TEST(game_menus, replace_an_item_with_nothing_and_the_rest_close_up)
{
    menus_case made = TB_ZERO;
    tb_game_menus_desc more = {0};
    more.hidden[TB_GAME_MENUS_ITEM_LOAD] = true;
    more.hidden[TB_GAME_MENUS_ITEM_RESUME] = true;
    open_case(&made, &more, 0);

    TB_TEST_EXPECT(!made.report.items[TB_GAME_MENUS_ITEM_LOAD]);
    TB_TEST_EXPECT(made.report.items[TB_GAME_MENUS_ITEM_OPTIONS]);
    show(&made, TB_GAME_MENUS_MAIN);
    TB_TEST_EXPECT(!visible_at(&made, TB_GAME_MENUS_MAIN, "panel/items/load"));
    TB_TEST_EXPECT_INT(row_of(&made, TB_GAME_MENUS_MAIN, "panel/items/new_game"), ==, 0);
    TB_TEST_EXPECT_INT(row_of(&made, TB_GAME_MENUS_MAIN, "panel/items/options"), ==, 1);
    TB_TEST_EXPECT_INT(row_of(&made, TB_GAME_MENUS_MAIN, "panel/items/quit"), ==, 2);
    TB_TEST_EXPECT_UINT(tb_game_menus_choose(made.menus, TB_GAME_MENUS_ITEM_LOAD), ==,
                        TB_GAME_MENUS_UNAVAILABLE);
    press(&made, TB_GAMEPAD_BUTTON_DPAD_DOWN);
    TB_TEST_EXPECT_STRING(focused(&made), ==, "options");

    /* The pause menu without Resume: its next item has the focus, and Back
     * still resumes. */
    show(&made, TB_GAME_MENUS_NONE);
    press(&made, TB_GAMEPAD_BUTTON_START);
    TB_TEST_REQUIRE_UINT(shown(&made), ==, TB_GAME_MENUS_PAUSE);
    TB_TEST_EXPECT_STRING(focused(&made), ==, "options");
    close_case(&made);
}

/* Add one thing: items of the game's own, each with a title and a
 * function, placed among the screen's own by their order; one in a layout
 * that has no button for it is made, and the screen's own items are as
 * they were. */
TB_TEST(game_menus, add_an_item_of_the_games_own_with_a_title_and_a_function)
{
    menus_case made = TB_ZERO;
    open_world(&made, 0);
    const tb_game_menus_custom_item items[] = {
        {.screen = TB_GAME_MENUS_MAIN,
         .name = "credits",
         .title = "Credits",
         .chosen = on_custom,
         .user = &made},
        {.screen = TB_GAME_MENUS_MAIN,
         .name = "extras",
         .title = "Extras",
         .order = 15,
         .chosen = on_custom,
         .user = &made},
        {.screen = TB_GAME_MENUS_PAUSE,
         .name = "photo",
         .title = "Photo mode",
         .order = 99,
         .chosen = on_custom,
         .user = &made},
    };
    const tb_game_menus_desc more = {.items = items, .item_count = 3};
    open_menus(&made, &more);

    show(&made, TB_GAME_MENUS_MAIN);
    /* New game, Extras, Load, Options, Credits, Quit: Continue has no save. */
    TB_TEST_EXPECT_INT(row_of(&made, TB_GAME_MENUS_MAIN, "panel/items/new_game"), ==, 0);
    TB_TEST_EXPECT_INT(row_of(&made, TB_GAME_MENUS_MAIN, "panel/items/extras"), ==, 1);
    TB_TEST_EXPECT_INT(row_of(&made, TB_GAME_MENUS_MAIN, "panel/items/load"), ==, 2);
    TB_TEST_EXPECT_INT(row_of(&made, TB_GAME_MENUS_MAIN, "panel/items/options"), ==, 3);
    TB_TEST_EXPECT_INT(row_of(&made, TB_GAME_MENUS_MAIN, "panel/items/credits"), ==, 4);
    TB_TEST_EXPECT_INT(row_of(&made, TB_GAME_MENUS_MAIN, "panel/items/quit"), ==, 5);
    TB_TEST_EXPECT_STRING(text_at(&made, TB_GAME_MENUS_MAIN, "panel/items/credits"), ==, "Credits");
    TB_TEST_EXPECT(!tb_widget_alive(widget_of(&made, TB_GAME_MENUS_MAIN, "panel/items/photo")));

    /* Reached and chosen by the pad, as the screen's own are. */
    press(&made, TB_GAMEPAD_BUTTON_DPAD_DOWN);
    TB_TEST_EXPECT_STRING(focused(&made), ==, "extras");
    press(&made, TB_GAMEPAD_BUTTON_SOUTH);
    TB_TEST_EXPECT_INT(made.customs, ==, 1);
    TB_TEST_EXPECT(traced(&made, "chose extras"));
    TB_TEST_EXPECT_UINT(shown(&made), ==, TB_GAME_MENUS_MAIN);
    TB_TEST_EXPECT_INT(made.new_games, ==, 0);

    show(&made, TB_GAME_MENUS_PAUSE);
    TB_TEST_EXPECT_INT(row_of(&made, TB_GAME_MENUS_PAUSE, "panel/items/photo"), ==, 5);
    TB_TEST_EXPECT_INT(row_of(&made, TB_GAME_MENUS_PAUSE, "panel/items/quit"), ==, 4);
    close_case(&made);
}

/* ---------------------------------------------------------------------------
 * Text.
 * ------------------------------------------------------------------------- */

/* Replace one thing: the strings. A table gives some, the rest are the
 * engine's own; a widget the menus do not know is given its text by its
 * path; and another table, given while the menus run, is shown at once. */
TB_TEST(game_menus, replace_the_strings_for_another_language_one_at_a_time)
{
    menus_case made = TB_ZERO;
    const char *german[TB_GAME_MENUS_STRING_COUNT] = {0};

    german[TB_GAME_MENUS_TEXT_TITLE] = "Wiesenland";
    german[TB_GAME_MENUS_TEXT_NEW_GAME] = "Neues Spiel";
    german[TB_GAME_MENUS_TEXT_QUIT_QUESTION] = "Beenden?";
    german[TB_GAME_MENUS_TEXT_APPLY] = "Anwenden";
    german[TB_GAME_MENUS_TEXT_OPTIONS_PENDING] = "Nicht angewendet";
    german[TB_GAME_MENUS_TEXT_SAVE_RESULT + (int)TB_SAVE_NOT_FOUND] = "nicht gefunden";
    static const tb_game_menus_text texts[] = {
        {TB_GAME_MENUS_OPTIONS, "panel/tabs/audio/master_volume_label", "Gesamt"},
    };
    const tb_game_menus_desc more = {.strings = german,
                                     .string_count = TB_GAME_MENUS_STRING_COUNT,
                                     .texts = texts,
                                     .text_count = 1};
    open_case(&made, &more, 0);

    show(&made, TB_GAME_MENUS_MAIN);
    TB_TEST_EXPECT_STRING(text_at(&made, TB_GAME_MENUS_MAIN, "panel/title"), ==, "Wiesenland");
    TB_TEST_EXPECT_STRING(text_at(&made, TB_GAME_MENUS_MAIN, "panel/items/new_game"), ==,
                          "Neues Spiel");
    /* One not in the table is the engine's own. */
    TB_TEST_EXPECT_STRING(text_at(&made, TB_GAME_MENUS_MAIN, "panel/items/options"), ==, "Options");
    TB_TEST_EXPECT_STRING(tb_game_menus_default_string(TB_GAME_MENUS_TEXT_NEW_GAME), ==,
                          "New game");
    TB_TEST_EXPECT_STRING(
        tb_game_menus_default_string(TB_GAME_MENUS_TEXT_OF_SAVE_RESULT(TB_SAVE_DAMAGED)), ==,
        "damaged");
    TB_TEST_EXPECT_STRING(tb_game_menus_default_string(TB_GAME_MENUS_STRING_COUNT), ==, "");
    /* Every string has the engine's own text. */
    for (size_t string = 0; string < TB_GAME_MENUS_STRING_COUNT; string++)
    {
        const char *const own = tb_game_menus_default_string((tb_game_menus_string)string);
        TB_TEST_CONTEXT("string %zu", string);
        TB_TEST_REQUIRE(own != NULL);
        TB_TEST_EXPECT(own[0] != '\0');
    }
    tb_test_context_clear();

    /* The question, and the options' own text, are the table's too. */
    TB_TEST_EXPECT_UINT(tb_game_menus_choose(made.menus, TB_GAME_MENUS_ITEM_QUIT), ==,
                        TB_GAME_MENUS_OK);
    step(&made, 1);
    TB_TEST_EXPECT(says(dialog_of(&made), "Beenden?"));
    press(&made, TB_GAMEPAD_BUTTON_EAST);
    show(&made, TB_GAME_MENUS_OPTIONS);
    TB_TEST_EXPECT_STRING(text_at(&made, TB_GAME_MENUS_OPTIONS, "panel/bar/apply"), ==, "Anwenden");
    TB_TEST_EXPECT_STRING(
        text_at(&made, TB_GAME_MENUS_OPTIONS, "panel/tabs/audio/master_volume_label"), ==,
        "Gesamt");
    TB_TEST_REQUIRE(tb_var_set_float(tb_gui_find_var(made.fixture.gui, "master_volume"), 0.25));
    step(&made, 1);
    TB_TEST_EXPECT_STRING(text_at(&made, TB_GAME_MENUS_OPTIONS, "panel/bar/status"), ==,
                          "Nicht angewendet");

    /* Why a load failed is the table's too. */
    TB_TEST_EXPECT_UINT(tb_game_menus_load_slot(made.menus, "slot-7", false), ==, TB_GAME_MENUS_OK);
    step(&made, 1);
    TB_TEST_EXPECT(says(dialog_of(&made), "nicht gefunden"));
    press(&made, TB_GAMEPAD_BUTTON_SOUTH);

    /* The player changes the language. */
    tb_game_menus_set_strings(made.menus, NULL, 0);
    step(&made, 1);
    TB_TEST_EXPECT_STRING(text_at(&made, TB_GAME_MENUS_MAIN, "panel/title"), ==, "Main menu");
    TB_TEST_EXPECT_STRING(text_at(&made, TB_GAME_MENUS_OPTIONS, "panel/bar/apply"), ==, "Apply");
    TB_TEST_EXPECT_STRING(text_at(&made, TB_GAME_MENUS_OPTIONS, "panel/bar/status"), ==,
                          "Changes not applied");
    close_case(&made);
}

/* ---------------------------------------------------------------------------
 * Layouts.
 * ------------------------------------------------------------------------- */

/* A layout of a game's own for the main menu: no panel's frame, its items
 * side by side, one of the screen's items left out, and a button for a
 * custom item. */
static const char own_main_layout[] =
    "{\"format\": \"badger-gui\", \"version\": 1,"
    " \"root\": {\"kind\": \"frame\", \"name\": \"own_main\","
    "  \"grid\": {\"sticky\": [\"n\", \"s\", \"e\", \"w\"]}, \"children\": ["
    "  {\"kind\": \"frame\", \"name\": \"panel\", \"grid\": {\"row\": 0}, \"children\": ["
    "   {\"kind\": \"label\", \"name\": \"title\", \"grid\": {\"row\": 0},"
    "    \"properties\": {\"text\": \"?\"}},"
    "   {\"kind\": \"label\", \"name\": \"legal\", \"grid\": {\"row\": 2},"
    "    \"properties\": {\"text\": \"(c) the game\"}},"
    "   {\"kind\": \"frame\", \"name\": \"items\", \"grid\": {\"row\": 1}, \"children\": ["
    "    {\"kind\": \"button\", \"name\": \"new_game\", \"grid\": {\"column\": 0},"
    "     \"properties\": {\"text\": \"?\", \"command\": \"menu_new_game\"}},"
    "    {\"kind\": \"button\", \"name\": \"options\", \"grid\": {\"column\": 1},"
    "     \"properties\": {\"text\": \"?\", \"command\": \"menu_options\"}},"
    "    {\"kind\": \"button\", \"name\": \"credits\", \"grid\": {\"column\": 2},"
    "     \"properties\": {\"text\": \"?\"}}]}]}]}}";

static const char broken_layout[] =
    "{\"format\": \"badger-gui\", \"version\": 1, \"root\": {\"kind\": \"frame\", \"name\": "
    "\"main\", \"children\": [{\"kind\": \"button\", \"properties\": {\"command\": "
    "\"menu_fly\"}}]}}";

/* A VFS of one file, in memory. */
typedef struct layout_file
{
    const char *path;
    const char *bytes;
} layout_file;

static bool layout_is(const layout_file *file, const char *name, size_t length)
{
    return length == tb_str_length(file->path) && memcmp(name, file->path, length) == 0;
}

static tb_vfs_result layout_open(void *state, const char *name, size_t length,
                                 const tb_allocator *allocator, tb_stream *stream)
{
    const layout_file *const file = (const layout_file *)state;

    if (!layout_is(file, name, length))
    {
        return TB_VFS_NOT_FOUND;
    }
    tb_stream_open_memory(file->bytes, tb_str_length(file->bytes), allocator, stream);
    return TB_VFS_OK;
}

static tb_vfs_result layout_query(void *state, const char *name, size_t length, tb_vfs_info *info)
{
    const layout_file *const file = (const layout_file *)state;

    if (!layout_is(file, name, length))
    {
        return TB_VFS_NOT_FOUND;
    }
    *info = TB_LITERAL(tb_vfs_info){.kind = TB_VFS_FILE, .size = tb_str_length(file->bytes)};
    return TB_VFS_OK;
}

static tb_vfs_result layout_list(void *state, const char *directory, size_t length,
                                 tb_vfs_list_function *function, void *context)
{
    (void)state;
    (void)directory;
    (void)length;
    (void)function;
    (void)context;
    return TB_VFS_NOT_FOUND;
}

static void layout_release(void *state)
{
    (void)state;
}

static const tb_vfs_source_functions layout_functions = {layout_open, layout_query, layout_list,
                                                         layout_release};

static tb_vfs *layout_vfs(layout_file *file)
{
    tb_vfs *const vfs = tb_vfs_create(NULL);

    TB_TEST_REQUIRE_UINT(
        tb_vfs_mount(vfs, "", 0, TB_LITERAL(tb_vfs_source){&layout_functions, file}, 0), ==,
        TB_VFS_OK);
    return vfs;
}

/* Replace one thing: a screen's layout, by a file of the game's through
 * its VFS. The commands, the text, the items and the focus work in it as in
 * the engine's own, the other screens are the engine's own, and the file
 * is built again when asked. */
TB_TEST(game_menus, replace_a_layout_with_a_file_and_keep_the_commands)
{
    menus_case made = TB_ZERO;
    layout_file file = {.path = "ui/main.json", .bytes = own_main_layout};
    tb_vfs *const vfs = layout_vfs(&file);
    open_world(&made, 0);
    const tb_game_menus_custom_item credits = {.screen = TB_GAME_MENUS_MAIN,
                                               .name = "credits",
                                               .title = "Credits",
                                               .chosen = on_custom,
                                               .user = &made};
    tb_game_menus_desc more = {.items = &credits, .item_count = 1, .files = vfs};
    more.layouts[TB_GAME_MENUS_MAIN] = "ui/main.json";
    open_menus(&made, &more);

    show(&made, TB_GAME_MENUS_MAIN);
    TB_TEST_EXPECT_STRING(
        string_of(tb_widget_name(tb_game_menus_screen_widget(made.menus, TB_GAME_MENUS_MAIN))), ==,
        "own_main");
    /* The game's own label is its own; the ones the menus know have the
     * table's text; the layout's button for the custom item is used. */
    TB_TEST_EXPECT_STRING(text_at(&made, TB_GAME_MENUS_MAIN, "panel/legal"), ==, "(c) the game");
    TB_TEST_EXPECT_STRING(text_at(&made, TB_GAME_MENUS_MAIN, "panel/title"), ==, "Main menu");
    TB_TEST_EXPECT_STRING(text_at(&made, TB_GAME_MENUS_MAIN, "panel/items/new_game"), ==,
                          "New game");
    TB_TEST_EXPECT_STRING(text_at(&made, TB_GAME_MENUS_MAIN, "panel/items/credits"), ==, "Credits");
    TB_TEST_EXPECT_UINT(tb_widget_child_count(widget_of(&made, TB_GAME_MENUS_MAIN, "panel/items")),
                        ==, 3);
    TB_TEST_EXPECT_STRING(focused(&made), ==, "new_game");
    TB_TEST_REQUIRE(tb_widget_invoke(widget_of(&made, TB_GAME_MENUS_MAIN, "panel/items/credits")));
    TB_TEST_EXPECT_INT(made.customs, ==, 1);

    /* The other screens are the engine's own, and the commands still work. */
    TB_TEST_REQUIRE(tb_widget_invoke(widget_of(&made, TB_GAME_MENUS_MAIN, "panel/items/options")));
    step(&made, 1);
    TB_TEST_REQUIRE_UINT(shown(&made), ==, TB_GAME_MENUS_OPTIONS);
    press(&made, TB_GAMEPAD_BUTTON_EAST);
    TB_TEST_REQUIRE_UINT(shown(&made), ==, TB_GAME_MENUS_MAIN);
    TB_TEST_EXPECT_STRING(text_at(&made, TB_GAME_MENUS_PAUSE, "panel/title"), ==, "Paused");

    /* Built again from its file, the screen stays shown and works. */
    TB_TEST_EXPECT_UINT(tb_game_menus_reload(made.menus, TB_GAME_MENUS_MAIN, NULL), ==,
                        TB_GAME_MENUS_OK);
    step(&made, 1);
    TB_TEST_EXPECT_UINT(shown(&made), ==, TB_GAME_MENUS_MAIN);
    TB_TEST_EXPECT_STRING(focused(&made), ==, "new_game");
    press(&made, TB_GAMEPAD_BUTTON_SOUTH);
    TB_TEST_EXPECT_INT(made.new_games, ==, 1);

    /* A file that is wrong leaves the screen as it was, and says where. */
    tb_gui_file_error error = TB_ZERO;
    file.bytes = broken_layout;
    TB_TEST_EXPECT_UINT(tb_game_menus_reload(made.menus, TB_GAME_MENUS_MAIN, &error), ==,
                        TB_GAME_MENUS_LAYOUT_FAILED);
    TB_TEST_EXPECT(error.message[0] != '\0');
    TB_TEST_EXPECT_STRING(text_at(&made, TB_GAME_MENUS_MAIN, "panel/legal"), ==, "(c) the game");
    close_case(&made);
    tb_vfs_destroy(vfs);
}

/* A layout of the game's that is watched is loaded again when its file
 * changes, while the game runs: the screen stays shown, with the file's
 * new widgets, and works. A file that is wrong leaves it as it was, and
 * the game is told. */
TB_TEST(game_menus, a_watched_layout_is_loaded_again_when_its_file_changes)
{
    static const char changed_layout[] =
        "{\"format\": \"badger-gui\", \"version\": 1,"
        " \"root\": {\"kind\": \"frame\", \"name\": \"changed_main\","
        "  \"grid\": {\"sticky\": [\"n\", \"s\", \"e\", \"w\"]}, \"children\": ["
        "  {\"kind\": \"frame\", \"name\": \"panel\", \"grid\": {\"row\": 0}, \"children\": ["
        "   {\"kind\": \"frame\", \"name\": \"items\", \"grid\": {\"row\": 0}, \"children\": ["
        "    {\"kind\": \"button\", \"name\": \"new_game\", \"grid\": {\"row\": 0},"
        "     \"properties\": {\"text\": \"?\", \"command\": \"menu_new_game\"}}]}]}]}}";
    menus_case made = TB_ZERO;
    layout_file file = {.path = "ui/main.json", .bytes = own_main_layout};
    tb_vfs *const vfs = layout_vfs(&file);
    open_world(&made, 0);
    tb_game_menus_desc more = {.files = vfs, .watch = true};
    more.layouts[TB_GAME_MENUS_MAIN] = "ui/main.json";
    open_menus(&made, &more);

    show(&made, TB_GAME_MENUS_MAIN);
    TB_TEST_EXPECT(tb_widget_alive(widget_of(&made, TB_GAME_MENUS_MAIN, "panel/legal")));
    file.bytes = changed_layout;
    step(&made, 80);
    TB_TEST_EXPECT_STRING(
        string_of(tb_widget_name(tb_game_menus_screen_widget(made.menus, TB_GAME_MENUS_MAIN))), ==,
        "changed_main");
    TB_TEST_EXPECT(!tb_widget_alive(widget_of(&made, TB_GAME_MENUS_MAIN, "panel/legal")));
    TB_TEST_EXPECT_UINT(shown(&made), ==, TB_GAME_MENUS_MAIN);
    TB_TEST_EXPECT_STRING(text_at(&made, TB_GAME_MENUS_MAIN, "panel/items/new_game"), ==,
                          "New game");
    TB_TEST_EXPECT_STRING(focused(&made), ==, "new_game");

    file.bytes = broken_layout;
    step(&made, 80);
    TB_TEST_EXPECT_STRING(
        string_of(tb_widget_name(tb_game_menus_screen_widget(made.menus, TB_GAME_MENUS_MAIN))), ==,
        "changed_main");
    bool told = false;
    for (size_t index = 0; index < made.trace_count; index++)
    {
        told = told || tb_str_starts_with(made.traces[index], "layout not loaded: ");
    }
    TB_TEST_EXPECT(told);
    press(&made, TB_GAMEPAD_BUTTON_SOUTH);
    TB_TEST_EXPECT_INT(made.new_games, ==, 1);
    close_case(&made);
    tb_vfs_destroy(vfs);
}

/* A layout that cannot be built fails the making of the menus, with where
 * and why, and nothing of them is left in the GUI. */
TB_TEST(game_menus, a_layout_that_is_wrong_fails_with_where_and_why)
{
    menus_case made = TB_ZERO;
    layout_file file = {.path = "ui/main.json", .bytes = broken_layout};
    tb_vfs *const vfs = layout_vfs(&file);
    open_world(&made, 0);
    tb_gui_stats before = {0};
    tb_gui_stats_of(made.fixture.gui, &before);
    tb_game_menus_desc desc = case_desc(&made, NULL);
    desc.files = vfs;
    desc.layouts[TB_GAME_MENUS_MAIN] = "ui/main.json";
    tb_game_menus_report report = TB_ZERO;

    TB_TEST_EXPECT_UINT(tb_game_menus_create(&desc, &made.menus, &report), ==,
                        TB_GAME_MENUS_LAYOUT_FAILED);
    TB_TEST_EXPECT(made.menus == NULL);
    TB_TEST_EXPECT_UINT(report.layout_error.result, ==, TB_GUI_FILE_INVALID);
    TB_TEST_EXPECT_STRING(report.message, ==, report.layout_error.message);
    TB_TEST_EXPECT(tb_str_find(report.message, 0, tb_str_length(report.message), "menu_fly") !=
                   tb_str_length(report.message));
    desc.layouts[TB_GAME_MENUS_MAIN] = "ui/absent.json";
    TB_TEST_EXPECT_UINT(tb_game_menus_create(&desc, &made.menus, &report), ==,
                        TB_GAME_MENUS_LAYOUT_FAILED);
    TB_TEST_EXPECT_UINT(report.layout_error.result, ==, TB_GUI_FILE_NOT_FOUND);
    step(&made, 1);
    tb_gui_stats after = {0};
    tb_gui_stats_of(made.fixture.gui, &after);
    TB_TEST_EXPECT_UINT(after.widgets, ==, before.widgets);
    /* The commands went with them: the menus can be made after all. */
    open_menus(&made, NULL);
    close_case(&made);
    tb_vfs_destroy(vfs);
}

/* Replace one thing: a screen the game built itself in code, handed over.
 * The menus show it, give it the focus and Back, and its buttons choose by
 * tb_game_menus_choose(); the other screens are the menus' own. */
static void on_own_resume(const tb_gui_event *event, void *user)
{
    (void)event;
    (void)tb_game_menus_choose((tb_game_menus *)user, TB_GAME_MENUS_ITEM_RESUME);
}

TB_TEST(game_menus, replace_a_screen_with_one_built_in_code_and_handed_over)
{
    menus_case made = TB_ZERO;
    open_case(&made, NULL, 0);
    const tb_widget engine_pause = tb_game_menus_screen_widget(made.menus, TB_GAME_MENUS_PAUSE);
    TB_TEST_REQUIRE(tb_widget_alive(engine_pause));

    const tb_widget own = tb_frame(tb_gui_root(made.fixture.gui), NULL);
    tb_widget_set_name(own, "own_pause");
    (void)tb_grid(own, NULL);
    const tb_widget carry_on =
        tb_button(own, TB_TEMPORARY(tb_button_desc, .text = "Carry on", .command = on_own_resume,
                                    .user = made.menus));
    tb_widget_set_name(carry_on, "carry_on");
    (void)tb_grid(carry_on, NULL);
    TB_TEST_EXPECT_UINT(tb_game_menus_set_screen_widget(made.menus, TB_GAME_MENUS_PAUSE, own), ==,
                        TB_GAME_MENUS_OK);
    step(&made, 1);
    /* The menus' own pause screen is gone, and the game's is hidden until
     * it is shown. */
    TB_TEST_EXPECT(!tb_widget_alive(engine_pause));
    TB_TEST_EXPECT(!tb_widget_visible(own));
    TB_TEST_EXPECT(
        tb_widget_equal(tb_game_menus_screen_widget(made.menus, TB_GAME_MENUS_PAUSE), own));

    press(&made, TB_GAMEPAD_BUTTON_START);
    TB_TEST_REQUIRE_UINT(shown(&made), ==, TB_GAME_MENUS_PAUSE);
    TB_TEST_EXPECT(tb_widget_visible(own));
    TB_TEST_EXPECT(tb_game_loop_paused(made.loop));
    TB_TEST_EXPECT_STRING(focused(&made), ==, "carry_on");
    press(&made, TB_GAMEPAD_BUTTON_SOUTH);
    TB_TEST_EXPECT_UINT(shown(&made), ==, TB_GAME_MENUS_NONE);
    TB_TEST_EXPECT(!tb_game_loop_paused(made.loop));
    /* Back goes back from it, as from the menus' own. */
    press(&made, TB_GAMEPAD_BUTTON_START);
    press(&made, TB_GAMEPAD_BUTTON_EAST);
    TB_TEST_EXPECT_UINT(shown(&made), ==, TB_GAME_MENUS_NONE);
    /* The main menu is the menus' own. */
    show(&made, TB_GAME_MENUS_MAIN);
    TB_TEST_EXPECT_STRING(focused(&made), ==, "new_game");

    TB_TEST_EXPECT_UINT(tb_game_menus_set_screen_widget(made.menus, TB_GAME_MENUS_NONE, own), ==,
                        TB_GAME_MENUS_INVALID);
    TB_TEST_EXPECT_UINT(
        tb_game_menus_set_screen_widget(made.menus, TB_GAME_MENUS_MAIN, TB_WIDGET_NONE), ==,
        TB_GAME_MENUS_INVALID);
    close_case(&made);
}

/* The primitive beneath: the engine's own layouts are text a game loads by
 * itself with the GUI's own functions, once their commands are known. */
TB_TEST(game_menus, the_engines_layouts_are_text_a_game_loads_by_itself)
{
    gui_fixture fixture = {0};
    gui_fixture_open(&fixture, 1.0f);
    size_t length = 0;
    const char *const layout = tb_game_menus_layout(TB_GAME_MENUS_RECONNECT, &length);
    tb_widget prompt = TB_WIDGET_NONE;

    TB_TEST_EXPECT_UINT(length, ==, tb_str_length(layout));
    TB_TEST_EXPECT_UINT(
        tb_gui_load(tb_gui_root(fixture.gui), layout, length, "reconnect.json", &prompt, NULL), ==,
        TB_GUI_FILE_OK);
    TB_TEST_EXPECT(tb_text_equal(tb_widget_text(tb_widget_find(prompt, "panel/title")),
                                 TB_TEXT("Controller disconnected")));
    /* The load and the save screens share a layout; no screen has none. */
    TB_TEST_EXPECT_POINTER(tb_game_menus_layout(TB_GAME_MENUS_LOAD, NULL), ==,
                           tb_game_menus_layout(TB_GAME_MENUS_SAVE, NULL));
    TB_TEST_EXPECT_POINTER(tb_game_menus_layout(TB_GAME_MENUS_OPTIONS, NULL), ==,
                           tb_options_menu_layout(NULL));
    TB_TEST_EXPECT_STRING(tb_game_menus_layout(TB_GAME_MENUS_NONE, &length), ==, "");
    TB_TEST_EXPECT_UINT(length, ==, 0);
    gui_fixture_close(&fixture);
}

/* ---------------------------------------------------------------------------
 * The options screen alone.
 * ------------------------------------------------------------------------- */

static void count_closed(void *user)
{
    (*(int *)user)++;
}

/* One screen alone: the options, with a GUI and the settings and nothing
 * else. No loop, no saves, no sound, and no other menu. */
TB_TEST(game_menus, the_options_screen_is_used_alone_with_a_gui_and_the_settings)
{
    gui_fixture fixture = {0};
    gui_fixture_open(&fixture, 1.0f);
    tb_settings *const settings = tb_settings_create();
    tb_engine_settings engine = TB_ZERO;
    tb_engine_settings_add(settings, TB_TEMPORARY(tb_engine_settings_options, .developer = true),
                           &engine);
    tb_gui_set_settings(fixture.gui, settings);
    int closed = 0;
    tb_options_menu *const options = tb_options_menu_create(
        fixture.gui, TB_TEMPORARY(tb_options_menu_desc, .settings = settings, .engine = &engine,
                                  .closed = count_closed, .user = &closed));
    size_t length = 0;
    const char *const layout = tb_options_menu_layout(&length);
    tb_widget screen = TB_WIDGET_NONE;
    tb_gui_file_error error = TB_ZERO;

    TB_TEST_EXPECT_UINT(
        tb_gui_load(tb_gui_root(fixture.gui), layout, length, "options.json", &screen, &error), ==,
        TB_GUI_FILE_OK);
    TB_TEST_CONTEXT("%s", error.message);
    TB_TEST_REQUIRE(tb_widget_alive(screen));
    tb_test_context_clear();
    tb_options_menu_set_screen(options, screen);
    gui_update(&fixture);

    /* Five tabs, each setting bound; a change is applied by the bar. */
    TB_TEST_EXPECT_UINT(tb_notebook_tab_count(tb_widget_find(screen, "panel/tabs")), ==, 5);
    /* The layout travels as ASCII, and its text is still UTF-8 when built:
     * the field of view is shown in degrees, with their sign. */
    tb_gui_value format = TB_ZERO;
    TB_TEST_REQUIRE(tb_widget_get(tb_widget_find(screen, "panel/tabs/graphics/field_of_view"),
                                  "format", &format));
    TB_TEST_EXPECT(tb_text_equal(format.text, TB_TEXT("%.0f\xc2\xb0")));
    for (size_t index = 0; index < length; index++)
    {
        TB_TEST_REQUIRE((unsigned char)layout[index] < 0x80u);
    }
    TB_TEST_REQUIRE(tb_var_set_float(tb_gui_find_var(fixture.gui, "music_volume"), 0.25));
    TB_TEST_REQUIRE(tb_widget_invoke(tb_widget_find(screen, "panel/bar/apply")));
    TB_TEST_EXPECT_FLOAT(tb_setting_number(engine.audio.music_volume), ==, 0.25);
    /* The bar's Back is the menu's own command. */
    TB_TEST_REQUIRE(tb_widget_invoke(tb_widget_find(screen, "panel/bar/back")));
    TB_TEST_EXPECT_INT(closed, ==, 1);
    tb_options_menu_destroy(options);
    gui_fixture_close(&fixture);
    tb_settings_destroy(settings);
}

/* ---------------------------------------------------------------------------
 * Saving and loading.
 * ------------------------------------------------------------------------- */

/* The load screen lists the store's slots, the newest first, each with its
 * description and its time, a damaged one marked; choosing one loads it. */
TB_TEST(game_menus, the_load_screen_lists_the_slots_newest_first_and_marks_a_damaged_one)
{
    menus_case made = TB_ZERO;
    open_case(&made, NULL, 0);
    write_save(&made, "slot-1", 3, SAVE_TIME, "The mill");
    write_save(&made, "autosave-1", 5, SAVE_TIME + 60, "The bridge");
    write_save(&made, "slot-2", 4, SAVE_TIME + 30, "");
    /* A file that is not a save, with no backup. */
    TB_TEST_REQUIRE(memory_storage_put(&made.storage, "slot-9.save", "not a save", 10));

    show(&made, TB_GAME_MENUS_MAIN);
    TB_TEST_EXPECT(visible_at(&made, TB_GAME_MENUS_MAIN, "panel/items/continue"));
    key(&made, TB_KEY_DOWN);
    key(&made, TB_KEY_DOWN);
    TB_TEST_EXPECT_STRING(focused(&made), ==, "load");
    press(&made, TB_GAMEPAD_BUTTON_SOUTH);
    TB_TEST_REQUIRE_UINT(shown(&made), ==, TB_GAME_MENUS_LOAD);
    TB_TEST_EXPECT_STRING(text_at(&made, TB_GAME_MENUS_LOAD, "panel/title"), ==, "Load game");
    TB_TEST_EXPECT(!visible_at(&made, TB_GAME_MENUS_LOAD, "panel/empty"));

    const tb_widget slots = widget_of(&made, TB_GAME_MENUS_LOAD, "panel/slots");
    TB_TEST_REQUIRE_UINT(tb_widget_child_count(slots), ==, 4);
    const tb_widget first = tb_widget_first_child(slots);
    const tb_widget second = tb_widget_next_sibling(first);
    const tb_widget third = tb_widget_next_sibling(second);
    /* Newest by the order they were written in, whatever their clocks say. */
    TB_TEST_EXPECT_STRING(string_of(tb_widget_text(first)), ==, "slot-2 - 2026-12-19 14:03 UTC");
    TB_TEST_EXPECT_STRING(string_of(tb_widget_text(second)), ==,
                          "autosave-1 - The bridge - 2026-12-19 14:04 UTC");
    TB_TEST_EXPECT_STRING(string_of(tb_widget_text(third)), ==,
                          "slot-1 - The mill - 2026-12-19 14:03 UTC");
    TB_TEST_EXPECT_STRING(text_at(&made, TB_GAME_MENUS_LOAD, "panel/slots/slot-9"), ==,
                          "slot-9 (damaged)");

    /* The newest has the focus; down, and Accept loads the second. */
    TB_TEST_EXPECT_STRING(focused(&made), ==, "slot-2");
    press(&made, TB_GAMEPAD_BUTTON_DPAD_DOWN);
    TB_TEST_EXPECT_STRING(focused(&made), ==, "autosave-1");
    press(&made, TB_GAMEPAD_BUTTON_SOUTH);
    TB_TEST_EXPECT_INT(made.loads, ==, 1);
    TB_TEST_EXPECT_STRING(made.slot, ==, "autosave-1");
    TB_TEST_EXPECT_INT(made.level, ==, 5);
    TB_TEST_EXPECT_UINT(shown(&made), ==, TB_GAME_MENUS_NONE);

    /* Back from the list returns to the main menu, the focus on Load. */
    show(&made, TB_GAME_MENUS_MAIN);
    TB_TEST_REQUIRE(tb_widget_focus(widget_of(&made, TB_GAME_MENUS_MAIN, "panel/items/load")));
    press(&made, TB_GAMEPAD_BUTTON_SOUTH);
    TB_TEST_REQUIRE_UINT(shown(&made), ==, TB_GAME_MENUS_LOAD);
    press(&made, TB_GAMEPAD_BUTTON_EAST);
    TB_TEST_REQUIRE_UINT(shown(&made), ==, TB_GAME_MENUS_MAIN);
    TB_TEST_EXPECT_STRING(focused(&made), ==, "load");
    close_case(&made);
}

/* A load that fails says why, in the result's words and the game's; where
 * the slot has a save before its newest, it offers that, and Yes loads
 * it. A damaged slot with no backup is said, and nothing is offered. */
TB_TEST(game_menus, a_failed_load_says_why_and_offers_the_backup)
{
    menus_case made = TB_ZERO;
    open_case(&made, NULL, 0);
    write_save(&made, "slot-1", 3, SAVE_TIME, "The mill");
    write_save(&made, "slot-1", 9, SAVE_TIME + 60, "The bridge");
    TB_TEST_REQUIRE(memory_storage_put(&made.storage, "slot-9.save", "not a save", 10));
    made.level = 0;

    show(&made, TB_GAME_MENUS_MAIN);
    /* The game refuses the newest: its file is whole, its values are not. */
    made.refuse_load = TB_SAVE_REFUSED;
    TB_TEST_EXPECT_UINT(tb_game_menus_load_slot(made.menus, "slot-1", false), ==, TB_GAME_MENUS_OK);
    step(&made, 1);
    TB_TEST_REQUIRE(tb_widget_alive(dialog_of(&made)));
    TB_TEST_EXPECT(says(dialog_of(&made), "The save could not be loaded"));
    TB_TEST_EXPECT(
        says(dialog_of(&made), "refused: the level is not a number\nLoad the save before it?"));
    TB_TEST_EXPECT_UINT(shown(&made), ==, TB_GAME_MENUS_MAIN);
    TB_TEST_EXPECT(traced(&made, "not loaded: slot-1: refused"));
    /* Yes: the save before it is loaded, and the menus close. */
    press(&made, TB_GAMEPAD_BUTTON_SOUTH);
    TB_TEST_EXPECT_INT(made.loads, ==, 2);
    TB_TEST_EXPECT(made.loaded_backup);
    TB_TEST_EXPECT_INT(made.level, ==, 3);
    TB_TEST_EXPECT_UINT(shown(&made), ==, TB_GAME_MENUS_NONE);
    TB_TEST_EXPECT(traced(&made, "loaded slot-1 from its backup"));

    /* Damaged, with nothing before it: said, with one button. */
    made.refuse_load = TB_SAVE_OK;
    show(&made, TB_GAME_MENUS_MAIN);
    TB_TEST_EXPECT_UINT(tb_game_menus_load_slot(made.menus, "slot-9", false), ==, TB_GAME_MENUS_OK);
    step(&made, 1);
    TB_TEST_REQUIRE(tb_widget_alive(dialog_of(&made)));
    TB_TEST_EXPECT(says(dialog_of(&made), "damaged"));
    TB_TEST_EXPECT(says(dialog_of(&made), "OK"));
    TB_TEST_EXPECT(!says(dialog_of(&made), "Yes"));
    press(&made, TB_GAMEPAD_BUTTON_SOUTH);
    TB_TEST_EXPECT(!tb_widget_alive(dialog_of(&made)));
    TB_TEST_EXPECT_UINT(shown(&made), ==, TB_GAME_MENUS_MAIN);
    TB_TEST_EXPECT_STRING(focused(&made), ==, "new_game");

    TB_TEST_EXPECT_UINT(tb_game_menus_load_slot(made.menus, "no/slot", false), ==,
                        TB_GAME_MENUS_INVALID);
    close_case(&made);
}

/* The save screen lists the save slots in their order, an empty one said
 * so. Saving over a save asks: No keeps it, Yes writes over it. A save
 * that fails says why, and the save before is intact. */
TB_TEST(game_menus, saving_over_a_save_asks_and_a_failed_save_says_why)
{
    menus_case made = TB_ZERO;
    const tb_game_menus_desc more = {.save_slots = 3};
    open_case(&made, &more, 0);
    write_save(&made, "slot-2", 3, SAVE_TIME, "The mill");
    made.level = 8;

    show(&made, TB_GAME_MENUS_PAUSE);
    TB_TEST_REQUIRE(tb_widget_focus(widget_of(&made, TB_GAME_MENUS_PAUSE, "panel/items/save")));
    press(&made, TB_GAMEPAD_BUTTON_SOUTH);
    TB_TEST_REQUIRE_UINT(shown(&made), ==, TB_GAME_MENUS_SAVE);
    TB_TEST_EXPECT_STRING(text_at(&made, TB_GAME_MENUS_SAVE, "panel/title"), ==, "Save game");
    const tb_widget slots = widget_of(&made, TB_GAME_MENUS_SAVE, "panel/slots");
    TB_TEST_REQUIRE_UINT(tb_widget_child_count(slots), ==, 3);
    TB_TEST_EXPECT_STRING(text_at(&made, TB_GAME_MENUS_SAVE, "panel/slots/slot-1"), ==,
                          "slot-1: Empty");
    TB_TEST_EXPECT_STRING(text_at(&made, TB_GAME_MENUS_SAVE, "panel/slots/slot-2"), ==,
                          "slot-2 - The mill - 2026-12-19 14:03 UTC");

    /* The second slot holds a save: asked first, and No keeps it. */
    press(&made, TB_GAMEPAD_BUTTON_DPAD_DOWN);
    TB_TEST_EXPECT_STRING(focused(&made), ==, "slot-2");
    press(&made, TB_GAMEPAD_BUTTON_SOUTH);
    TB_TEST_REQUIRE(tb_widget_alive(dialog_of(&made)));
    TB_TEST_EXPECT(says(dialog_of(&made), "Overwrite this save?"));
    press(&made, TB_GAMEPAD_BUTTON_EAST);
    TB_TEST_EXPECT_INT(made.saves, ==, 0);
    TB_TEST_EXPECT_UINT(shown(&made), ==, TB_GAME_MENUS_SAVE);
    TB_TEST_EXPECT_STRING(focused(&made), ==, "slot-2");

    /* A save that fails says why, and stays on the list. */
    made.refuse_save = TB_SAVE_NO_SPACE;
    press(&made, TB_GAMEPAD_BUTTON_SOUTH);
    press(&made, TB_GAMEPAD_BUTTON_SOUTH);
    TB_TEST_EXPECT_INT(made.saves, ==, 1);
    TB_TEST_REQUIRE(tb_widget_alive(dialog_of(&made)));
    TB_TEST_EXPECT(says(dialog_of(&made), "The game could not be saved"));
    TB_TEST_EXPECT(says(dialog_of(&made), "no space: the card is full"));
    press(&made, TB_GAMEPAD_BUTTON_SOUTH);
    TB_TEST_EXPECT_UINT(shown(&made), ==, TB_GAME_MENUS_SAVE);
    made.level = 0;
    TB_TEST_EXPECT_UINT(on_load(&made, "slot-2", false, NULL, 0), ==, TB_SAVE_OK);
    TB_TEST_EXPECT_INT(made.level, ==, 3);

    /* Yes writes over it, and the pause menu comes back. */
    made.refuse_save = TB_SAVE_OK;
    made.level = 8;
    TB_TEST_REQUIRE(tb_widget_focus(widget_of(&made, TB_GAME_MENUS_SAVE, "panel/slots/slot-2")));
    press(&made, TB_GAMEPAD_BUTTON_SOUTH);
    press(&made, TB_GAMEPAD_BUTTON_SOUTH);
    TB_TEST_EXPECT_INT(made.saves, ==, 2);
    TB_TEST_REQUIRE_UINT(shown(&made), ==, TB_GAME_MENUS_PAUSE);
    TB_TEST_EXPECT_STRING(focused(&made), ==, "save");
    made.level = 0;
    TB_TEST_EXPECT_UINT(on_load(&made, "slot-2", false, NULL, 0), ==, TB_SAVE_OK);
    TB_TEST_EXPECT_INT(made.level, ==, 8);
    close_case(&made);
}

static void own_slot_text(void *user, const tb_save_info *info, char *text, size_t capacity)
{
    (void)user;
    (void)tb_fmt_buffer(text, capacity, "<%s|%s>", info->slot,
                        info->state == TB_SAVE_NOT_FOUND ? "free" : info->description);
}

/* Replace one thing: how a slot's line reads, and the question before
 * writing over one; the list and the save are as they were. */
TB_TEST(game_menus, replace_a_slots_line_and_the_overwrite_question)
{
    menus_case made = TB_ZERO;
    tb_game_menus_desc more = {.save_slots = 2, .callbacks = {.slot_text = own_slot_text}};
    more.unasked[TB_GAME_MENUS_ASK_OVERWRITE] = true;
    open_case(&made, &more, 0);
    write_save(&made, "slot-1", 3, SAVE_TIME, "The mill");

    show(&made, TB_GAME_MENUS_SAVE);
    TB_TEST_EXPECT_STRING(text_at(&made, TB_GAME_MENUS_SAVE, "panel/slots/slot-1"), ==,
                          "<slot-1|The mill>");
    TB_TEST_EXPECT_STRING(text_at(&made, TB_GAME_MENUS_SAVE, "panel/slots/slot-2"), ==,
                          "<slot-2|free>");
    press(&made, TB_GAMEPAD_BUTTON_SOUTH);
    TB_TEST_EXPECT(!tb_widget_alive(dialog_of(&made)));
    TB_TEST_EXPECT_INT(made.saves, ==, 1);
    TB_TEST_EXPECT_STRING(made.slot, ==, "slot-1");
    /* Shown from the game, it goes back to the game. */
    TB_TEST_EXPECT_UINT(shown(&made), ==, TB_GAME_MENUS_NONE);
    close_case(&made);
}

/* A store with no save at all: the load screen says so, and Back has the
 * focus. */
TB_TEST(game_menus, a_list_with_no_saves_says_so)
{
    menus_case made = TB_ZERO;
    open_case(&made, NULL, 0);

    show(&made, TB_GAME_MENUS_LOAD);
    TB_TEST_EXPECT(visible_at(&made, TB_GAME_MENUS_LOAD, "panel/empty"));
    TB_TEST_EXPECT_STRING(text_at(&made, TB_GAME_MENUS_LOAD, "panel/empty"), ==, "No saved games");
    TB_TEST_EXPECT_STRING(focused(&made), ==, "back");
    TB_TEST_EXPECT_UINT(tb_game_menus_choose(made.menus, TB_GAME_MENUS_ITEM_CONTINUE), ==,
                        TB_GAME_MENUS_UNAVAILABLE);
    /* The game writes a save by itself, and tells the menus. */
    write_save(&made, "slot-4", 2, SAVE_TIME, "The well");
    tb_game_menus_refresh(made.menus);
    step(&made, 1);
    TB_TEST_EXPECT(!visible_at(&made, TB_GAME_MENUS_LOAD, "panel/empty"));
    TB_TEST_EXPECT(visible_at(&made, TB_GAME_MENUS_LOAD, "panel/slots/slot-4"));
    close_case(&made);
}

/* ---------------------------------------------------------------------------
 * The prompt for a gamepad that went.
 * ------------------------------------------------------------------------- */

/* When the pad a player was using goes, a prompt over everything names
 * the player and what to press; nothing under it is chosen meanwhile; it
 * goes once the player presses a button of the pad that came back, and
 * that press chooses nothing either. */
TB_TEST(game_menus, the_reconnect_prompt_names_the_player_and_goes_when_they_are_back)
{
    menus_case made = TB_ZERO;
    open_case(&made, NULL, CASE_QUIT_CALLBACK);
    const tb_gamepad_state gone = {0};
    const tb_gamepad_state plugged = pad_state(0);
    const tb_widget prompt = tb_game_menus_screen_widget(made.menus, TB_GAME_MENUS_RECONNECT);

    TB_TEST_REQUIRE(tb_widget_alive(prompt));
    TB_TEST_EXPECT(!tb_widget_visible(prompt));
    TB_TEST_EXPECT_UINT(tb_game_menus_awaited_player(made.menus), ==, TB_INPUT_NO_PLAYER);

    /* Playing, with the pad in hand. */
    show(&made, TB_GAME_MENUS_MAIN);
    press(&made, TB_GAMEPAD_BUTTON_DPAD_DOWN);
    TB_TEST_EXPECT_STRING(focused(&made), ==, "load");
    tb_game_loop_inject_gamepad(made.loop, 0, &gone, NULL);
    step(&made, 2);
    TB_TEST_REQUIRE(tb_game_loop_awaiting_player(made.loop, 0));
    TB_TEST_EXPECT(tb_widget_visible(prompt));
    TB_TEST_EXPECT_UINT(tb_game_menus_awaited_player(made.menus), ==, 0);
    TB_TEST_EXPECT_STRING(text_at(&made, TB_GAME_MENUS_RECONNECT, "panel/title"), ==,
                          "Controller disconnected");
    const char *const text = text_at(&made, TB_GAME_MENUS_RECONNECT, "panel/text");
    TB_TEST_EXPECT(tb_str_starts_with(text, "Player 1: reconnect your controller, then press "));
    tb_gui_stats stats = {0};
    tb_gui_stats_of(made.fixture.gui, &stats);
    TB_TEST_EXPECT(tb_widget_equal(stats.modal, prompt));
    TB_TEST_EXPECT(traced(&made, "awaiting player 1"));

    /* The keyboard is the player's too, but the prompt has the keys: Enter
     * chooses nothing under it. A pad that only comes back is not enough. */
    tb_game_loop_inject_gamepad(made.loop, 0, &plugged, NULL);
    step(&made, 3);
    TB_TEST_EXPECT(tb_widget_visible(prompt));
    TB_TEST_EXPECT_UINT(shown(&made), ==, TB_GAME_MENUS_MAIN);

    /* The player presses a button: they are back, and it chose nothing. */
    press(&made, TB_GAMEPAD_BUTTON_SOUTH);
    step(&made, 2);
    TB_TEST_EXPECT(!tb_game_loop_awaiting_player(made.loop, 0));
    TB_TEST_EXPECT(!tb_widget_visible(prompt));
    TB_TEST_EXPECT_UINT(tb_game_menus_awaited_player(made.menus), ==, TB_INPUT_NO_PLAYER);
    TB_TEST_EXPECT_UINT(shown(&made), ==, TB_GAME_MENUS_MAIN);
    TB_TEST_EXPECT(!tb_game_menus_busy(made.menus));
    TB_TEST_EXPECT_INT(made.screen_changes, ==, 1);
    TB_TEST_EXPECT_STRING(focused(&made), ==, "load");
    TB_TEST_EXPECT(traced(&made, "player 1 is back"));
    /* The menu works again. */
    press(&made, TB_GAMEPAD_BUTTON_DPAD_DOWN);
    TB_TEST_EXPECT_STRING(focused(&made), ==, "options");
    close_case(&made);
}

/* ---------------------------------------------------------------------------
 * Fades and sounds.
 * ------------------------------------------------------------------------- */

/* A screen gives way to another through the fade: it stays while the frame
 * is covered, changes while nothing is seen, and choices wait meanwhile.
 * With the seconds at 0 the same menus change at once. */
TB_TEST(game_menus, screens_change_through_the_fade_and_at_once_without_one)
{
    menus_case made = TB_ZERO;
    open_case(&made, NULL, CASE_FADE);

    TB_TEST_EXPECT(made.report.fades);
    TB_TEST_EXPECT_UINT(tb_game_menus_show(made.menus, TB_GAME_MENUS_MAIN), ==, TB_GAME_MENUS_OK);
    TB_TEST_EXPECT(tb_game_menus_busy(made.menus));
    TB_TEST_EXPECT_UINT(shown(&made), ==, TB_GAME_MENUS_NONE);
    TB_TEST_EXPECT(tb_fade_transition_active(&made.fade));
    /* Nothing else is taken while it is under way. */
    TB_TEST_EXPECT_UINT(tb_game_menus_show(made.menus, TB_GAME_MENUS_PAUSE), ==,
                        TB_GAME_MENUS_BUSY);
    TB_TEST_EXPECT_UINT(tb_game_menus_choose(made.menus, TB_GAME_MENUS_ITEM_NEW_GAME), ==,
                        TB_GAME_MENUS_BUSY);
    step(&made, 3);
    TB_TEST_EXPECT_UINT(shown(&made), ==, TB_GAME_MENUS_NONE);
    TB_TEST_EXPECT_FLOAT(tb_fade_cover(&made.fade.fade), >, 0.0);
    step(&made, 4);
    /* Covered: the screen changed, and the fade is on its way in. */
    TB_TEST_EXPECT_UINT(shown(&made), ==, TB_GAME_MENUS_MAIN);
    TB_TEST_EXPECT(!tb_game_menus_busy(made.menus));
    TB_TEST_EXPECT(tb_fade_transition_active(&made.fade));
    step(&made, FADE_FRAMES);
    TB_TEST_EXPECT(!tb_fade_transition_active(&made.fade));
    TB_TEST_EXPECT_FLOAT(tb_fade_cover(&made.fade.fade), ==, 0.0);
    /* The options asked for while they show keep their way back. */
    show(&made, TB_GAME_MENUS_OPTIONS);
    TB_TEST_EXPECT_UINT(tb_game_menus_choose(made.menus, TB_GAME_MENUS_ITEM_OPTIONS), ==,
                        TB_GAME_MENUS_OK);
    TB_TEST_EXPECT(!tb_game_menus_busy(made.menus));
    press(&made, TB_GAMEPAD_BUTTON_EAST);
    step(&made, FADE_FRAMES);
    TB_TEST_EXPECT_UINT(shown(&made), ==, TB_GAME_MENUS_MAIN);
    /* Menus destroyed while a fade is on its way out: the fade goes on,
     * and calls nothing of them. */
    TB_TEST_EXPECT_UINT(tb_game_menus_show(made.menus, TB_GAME_MENUS_NONE), ==, TB_GAME_MENUS_OK);
    TB_TEST_EXPECT(tb_game_menus_busy(made.menus));
    tb_game_menus_destroy(made.menus);
    made.menus = NULL;
    for (size_t frame = 0; frame < FADE_FRAMES; frame++)
    {
        (void)tb_fade_transition_advance(&made.fade, 0.01);
    }
    TB_TEST_EXPECT(!tb_fade_transition_active(&made.fade));
    close_case(&made);

    /* The same fade, and no seconds. */
    menus_case plain = TB_ZERO;
    open_world(&plain, 0);
    const tb_game_menus_desc more = {.fade = &plain.fade};
    open_menus(&plain, &more);
    TB_TEST_EXPECT(!plain.report.fades);
    TB_TEST_EXPECT_UINT(tb_game_menus_show(plain.menus, TB_GAME_MENUS_MAIN), ==, TB_GAME_MENUS_OK);
    TB_TEST_EXPECT_UINT(shown(&plain), ==, TB_GAME_MENUS_MAIN);
    TB_TEST_EXPECT(!tb_fade_transition_active(&plain.fade));
    close_case(&plain);
}

/* A sound for the focus that moves and one for a choice, played through
 * the facade, offline; none for the focus a screen is given as it opens. A
 * sound that cannot be played is said once, and the menus go on. */
TB_TEST(game_menus, moving_and_choosing_play_their_sounds_offline)
{
    menus_case made = TB_ZERO;
    open_case(&made, NULL, CASE_AUDIO);

    TB_TEST_EXPECT(made.report.sounds);
    show(&made, TB_GAME_MENUS_MAIN);
    step(&made, 2);
    TB_TEST_EXPECT_UINT(made.sound_opens[0], ==, 0);
    TB_TEST_EXPECT_UINT(made.sound_opens[1], ==, 0);
    press(&made, TB_GAMEPAD_BUTTON_DPAD_DOWN);
    TB_TEST_EXPECT_UINT(made.sound_opens[0], ==, 1);
    press(&made, TB_GAMEPAD_BUTTON_DPAD_DOWN);
    TB_TEST_EXPECT_UINT(made.sound_opens[0], ==, 2);
    TB_TEST_EXPECT_UINT(made.sound_opens[1], ==, 0);
    /* Options chosen: the choice sounds, and the focus the options are
     * given does not. */
    press(&made, TB_GAMEPAD_BUTTON_SOUTH);
    TB_TEST_REQUIRE_UINT(shown(&made), ==, TB_GAME_MENUS_OPTIONS);
    TB_TEST_EXPECT_UINT(made.sound_opens[1], ==, 1);
    TB_TEST_EXPECT_UINT(made.sound_opens[0], ==, 2);
    close_case(&made);

    /* A path with no file: said once, and the menu still works. */
    menus_case absent = TB_ZERO;
    open_world(&absent, CASE_AUDIO);
    tb_game_menus_desc desc = case_desc(&absent, NULL);
    desc.move_sound = "sounds/absent.wav";
    TB_TEST_REQUIRE_UINT(tb_game_menus_create(&desc, &absent.menus, NULL), ==, TB_GAME_MENUS_OK);
    show(&absent, TB_GAME_MENUS_MAIN);
    press(&absent, TB_GAMEPAD_BUTTON_DPAD_DOWN);
    press(&absent, TB_GAMEPAD_BUTTON_DPAD_DOWN);
    TB_TEST_EXPECT_STRING(focused(&absent), ==, "options");
    size_t said = 0;
    for (size_t index = 0; index < absent.trace_count; index++)
    {
        said += tb_str_equal(absent.traces[index], "sound not played: sounds/absent.wav: not found")
                    ? 1u
                    : 0u;
    }
    TB_TEST_EXPECT_UINT(said, ==, 1);
    close_case(&absent);
}

/* ---------------------------------------------------------------------------
 * Bindings, and saved games as documents.
 * ------------------------------------------------------------------------- */

static void on_rebound(void *user)
{
    ((menus_case *)user)->customs++;
}

/* The button of a row of the Controls tab's bindings: the rows are a label
 * and a button each, in the order of the context's mappings. */
static tb_widget binding_button(const menus_case *made, size_t row)
{
    tb_widget child = tb_widget_first_child(
        widget_of(made, TB_GAME_MENUS_OPTIONS, "panel/tabs/controls/bindings"));

    for (size_t index = 0; index < 2 * row + 1; index++)
    {
        child = tb_widget_next_sibling(child);
    }
    return child;
}

/* The options' Controls tab lists the bindings of the game's contexts, not
 * the engine's `ui`. Choosing one listens for a key of its kind of device
 * and binds it at once; a key another mapping has is swapped with it;
 * Escape keeps the key it had and leaves the options open; and a button
 * puts them all back. The game is told each time, to save them. */
TB_TEST(game_menus, the_controls_tab_lists_the_games_bindings_and_rebinds_them)
{
    static const tb_input_trigger pressed = {.type = TB_INPUT_TRIGGER_PRESSED};
    menus_case made = TB_ZERO;
    open_world(&made, 0);
    tb_input *const input = tb_game_loop_input(made.loop);
    tb_input_player *const player = tb_input_player_at(input, 0);
    const tb_input_action jump = tb_input_create_action(
        input, TB_TEMPORARY(tb_input_action_desc, .name = "jump", .type = TB_INPUT_VALUE_BOOL));
    const tb_input_action crouch = tb_input_create_action(
        input, TB_TEMPORARY(tb_input_action_desc, .name = "crouch", .type = TB_INPUT_VALUE_BOOL));
    const tb_input_context gameplay = tb_input_create_context(input, "gameplay");
    const tb_input_mapping_desc mappings[] = {
        {.action = jump, .key = TB_INPUT_KEY_SPACE, .triggers = &pressed, .trigger_count = 1},
        {.action = jump,
         .key = TB_INPUT_KEY_GAMEPAD_FACE_SOUTH,
         .triggers = &pressed,
         .trigger_count = 1},
        {.action = crouch, .key = TB_INPUT_KEY_C, .triggers = &pressed, .trigger_count = 1},
    };
    for (size_t index = 0; index < 3; index++)
    {
        tb_input_context_map(input, gameplay, &mappings[index]);
    }
    tb_input_add_context(player, gameplay, 10);
    const tb_game_menus_desc more = {.options = {.rebound = on_rebound}};
    open_menus(&made, &more);

    show(&made, TB_GAME_MENUS_OPTIONS);
    const tb_widget bindings =
        widget_of(&made, TB_GAME_MENUS_OPTIONS, "panel/tabs/controls/bindings");
    TB_TEST_REQUIRE(tb_widget_alive(bindings));
    /* Three rows of a label and a button, and the button that resets. */
    TB_TEST_REQUIRE_UINT(tb_widget_child_count(bindings), ==, 7);
    TB_TEST_EXPECT_STRING(string_of(tb_widget_text(tb_widget_first_child(bindings))), ==, "jump");
    TB_TEST_EXPECT_STRING(string_of(tb_widget_text(binding_button(&made, 0))), ==, "Space");
    TB_TEST_EXPECT_STRING(string_of(tb_widget_text(binding_button(&made, 2))), ==, "C");

    /* The keyboard's jump: listen, press F, bound. */
    TB_TEST_REQUIRE(tb_widget_invoke(binding_button(&made, 0)));
    step(&made, 2);
    TB_TEST_EXPECT_STRING(string_of(tb_widget_text(binding_button(&made, 0))), ==,
                          "Press a key...");
    /* A pad's button is not a key for the keyboard's row. */
    press(&made, TB_GAMEPAD_BUTTON_NORTH);
    TB_TEST_EXPECT_UINT(tb_input_binding_key(player, gameplay, 0), ==, TB_INPUT_KEY_SPACE);
    key(&made, TB_KEY_F);
    TB_TEST_EXPECT_UINT(tb_input_binding_key(player, gameplay, 0), ==, TB_INPUT_KEY_F);
    TB_TEST_EXPECT_STRING(string_of(tb_widget_text(binding_button(&made, 0))), ==, "F");
    TB_TEST_EXPECT(traced(&made, "bound jump to F"));
    TB_TEST_EXPECT_INT(made.customs, ==, 1);
    TB_TEST_EXPECT_UINT(shown(&made), ==, TB_GAME_MENUS_OPTIONS);

    /* The pad's jump: east, which is Back in the menus, is taken as a key
     * and goes back from nothing. */
    TB_TEST_REQUIRE(tb_widget_invoke(binding_button(&made, 1)));
    step(&made, 2);
    press(&made, TB_GAMEPAD_BUTTON_EAST);
    TB_TEST_EXPECT_UINT(tb_input_binding_key(player, gameplay, 1), ==,
                        TB_INPUT_KEY_GAMEPAD_FACE_EAST);
    TB_TEST_EXPECT_UINT(shown(&made), ==, TB_GAME_MENUS_OPTIONS);

    /* Crouch on F, which jump has: they are swapped. */
    TB_TEST_REQUIRE(tb_widget_invoke(binding_button(&made, 2)));
    step(&made, 2);
    key(&made, TB_KEY_F);
    TB_TEST_EXPECT_UINT(tb_input_binding_key(player, gameplay, 2), ==, TB_INPUT_KEY_F);
    TB_TEST_EXPECT_UINT(tb_input_binding_key(player, gameplay, 0), ==, TB_INPUT_KEY_C);
    TB_TEST_EXPECT_STRING(string_of(tb_widget_text(binding_button(&made, 0))), ==, "C");

    /* Escape keeps the key, and the options stay. */
    TB_TEST_REQUIRE(tb_widget_invoke(binding_button(&made, 0)));
    step(&made, 2);
    key(&made, TB_KEY_ESCAPE);
    TB_TEST_EXPECT_UINT(tb_input_binding_key(player, gameplay, 0), ==, TB_INPUT_KEY_C);
    TB_TEST_EXPECT_STRING(string_of(tb_widget_text(binding_button(&made, 0))), ==, "C");
    TB_TEST_EXPECT_UINT(shown(&made), ==, TB_GAME_MENUS_OPTIONS);
    TB_TEST_EXPECT_INT(made.customs, ==, 3);

    /* Reset puts them all back. */
    TB_TEST_REQUIRE(tb_widget_invoke(tb_widget_find(bindings, "reset_bindings")));
    TB_TEST_EXPECT_UINT(tb_input_binding_key(player, gameplay, 0), ==, TB_INPUT_KEY_SPACE);
    TB_TEST_EXPECT_UINT(tb_input_binding_key(player, gameplay, 2), ==, TB_INPUT_KEY_C);
    TB_TEST_EXPECT_STRING(string_of(tb_widget_text(binding_button(&made, 1))), ==, "A");
    TB_TEST_EXPECT(traced(&made, "bindings reset"));
    TB_TEST_EXPECT_INT(made.customs, ==, 4);
    close_case(&made);
}

/* With no context of the game's, the Controls tab has no bindings to
 * show, and says nothing of them. */
TB_TEST(game_menus, the_bindings_are_hidden_when_the_game_has_none)
{
    menus_case made = TB_ZERO;
    open_case(&made, NULL, 0);

    show(&made, TB_GAME_MENUS_OPTIONS);
    TB_TEST_EXPECT(!visible_at(&made, TB_GAME_MENUS_OPTIONS, "panel/tabs/controls/bindings"));
    TB_TEST_EXPECT(
        !visible_at(&made, TB_GAME_MENUS_OPTIONS, "panel/tabs/controls/bindings_heading"));
    close_case(&made);
}

/* The menus over a game's saves as documents (tb_save_games): Continue is
 * there once a document is saved, and loads the newest, autosaves
 * included. */
TB_TEST(game_menus, continue_follows_a_games_saves_as_documents)
{
    menus_case made = TB_ZERO;
    open_world(&made, CASE_NO_SAVES);
    tb_data_registry *const registry = tb_data_registry_create(NULL);
    tb_data_type *state = NULL;
    TB_TEST_REQUIRE_UINT(
        tb_data_define_type(registry, TB_TEMPORARY(tb_data_type_info, .name = "state"), &state), ==,
        TB_DATA_OK);
    TB_TEST_REQUIRE_UINT(tb_data_add_field(state, TB_TEMPORARY(tb_data_field_info, .name = "level",
                                                               .kind = TB_DATA_KIND_INT)),
                         ==, TB_DATA_OK);
    TB_TEST_REQUIRE_UINT(
        tb_data_define_format(registry, TB_TEMPORARY(tb_data_format_info, .name = "menus-save",
                                                     .version = 1, .root_type = "state")),
        ==, TB_DATA_OK);
    const tb_save_storage table = memory_storage_table(&made.storage);
    tb_save_games *games = NULL;
    TB_TEST_REQUIRE_UINT(
        tb_save_games_open(TB_TEMPORARY(tb_save_games_options, .store = {.storage = &table},
                                        .registry = registry, .format = "menus-save"),
                           &games),
        ==, TB_SAVE_OK);
    /* The game's callbacks read the store beneath. */
    made.store = tb_save_games_store(games);
    tb_game_menus_desc desc = case_desc(&made, NULL);
    desc.store = NULL;
    desc.saves = games;
    TB_TEST_REQUIRE_UINT(tb_game_menus_create(&desc, &made.menus, &made.report), ==,
                         TB_GAME_MENUS_OK);
    TB_TEST_EXPECT(made.report.screens[TB_GAME_MENUS_LOAD]);

    show(&made, TB_GAME_MENUS_MAIN);
    TB_TEST_EXPECT(!visible_at(&made, TB_GAME_MENUS_MAIN, "panel/items/continue"));
    tb_data_document *document = NULL;
    TB_TEST_REQUIRE_UINT(tb_data_document_create(registry, "menus-save", &document), ==,
                         TB_DATA_OK);
    tb_data_set_int(tb_data_get(tb_data_root(document), "level"), 3);
    TB_TEST_REQUIRE_UINT(tb_save_games_save(games, "slot-1", document, NULL), ==, TB_SAVE_OK);
    TB_TEST_REQUIRE_UINT(tb_save_games_autosave(games, document, NULL, NULL), ==, TB_SAVE_OK);
    tb_data_document_destroy(document);
    tb_game_menus_refresh(made.menus);
    step(&made, 1);
    TB_TEST_EXPECT(visible_at(&made, TB_GAME_MENUS_MAIN, "panel/items/continue"));
    TB_TEST_EXPECT_UINT(tb_game_menus_choose(made.menus, TB_GAME_MENUS_ITEM_CONTINUE), ==,
                        TB_GAME_MENUS_OK);
    TB_TEST_EXPECT_INT(made.loads, ==, 1);
    TB_TEST_EXPECT_STRING(made.slot, ==, "autosave-1");
    TB_TEST_EXPECT_UINT(shown(&made), ==, TB_GAME_MENUS_NONE);

    made.store = NULL;
    tb_game_menus_destroy(made.menus);
    made.menus = NULL;
    tb_save_games_close(games);
    tb_data_registry_destroy(registry);
    close_case(&made);
}

/* ---------------------------------------------------------------------------
 * An application on the runner.
 * ------------------------------------------------------------------------- */

typedef struct app_game
{
    tb_game_menus *menus;
    tb_game_menus_result made;
    tb_game_menus_report report;
    int frames;
    bool had_main;
    bool had_options;
    bool asked;
} app_game;

static bool app_start(tb_app *app, void *user)
{
    app_game *const game = (app_game *)user;

    game->made = tb_game_menus_create_for_app(app, NULL, &game->menus, &game->report);
    if (game->made != TB_GAME_MENUS_OK)
    {
        return false;
    }
    return tb_game_menus_show(game->menus, TB_GAME_MENUS_MAIN) == TB_GAME_MENUS_OK;
}

static void app_frame(tb_app *app, const tb_game_time *time, void *user)
{
    app_game *const game = (app_game *)user;

    (void)app;
    game->frames++;
    tb_game_menus_update(game->menus, time->frame_seconds);
    if (game->frames == 2)
    {
        game->had_main = tb_game_menus_current(game->menus) == TB_GAME_MENUS_MAIN;
        game->had_options =
            tb_widget_alive(tb_game_menus_screen_widget(game->menus, TB_GAME_MENUS_OPTIONS));
        /* Quit, with its question turned on: asked, then answered Yes. */
        game->asked =
            tb_game_menus_choose(game->menus, TB_GAME_MENUS_ITEM_QUIT) == TB_GAME_MENUS_OK;
    }
    if (game->frames == 4)
    {
        tb_gui_feed_navigation(tb_app_gui(app), TB_GUI_NAV_ACCEPT);
    }
}

static void app_stop(tb_app *app, void *user)
{
    app_game *const game = (app_game *)user;

    (void)app;
    tb_game_menus_destroy(game->menus);
    game->menus = NULL;
}

static int console_main(tb_app *app, int count, char **values, void *user)
{
    app_game *const game = (app_game *)user;

    (void)count;
    (void)values;
    game->made = tb_game_menus_create_for_app(app, NULL, &game->menus, &game->report);
    return 0;
}

/* An application with no window has no GUI, and so no menus: it is told
 * so, and why, and nothing is made. */
TB_TEST(game_menus, an_application_without_a_window_is_told_it_has_no_menus)
{
    app_game game = {.made = TB_GAME_MENUS_OK};
    const tb_app_desc desc = {.name = "tb_game_menus_test",
                              .profile = tb_app_profile_console(),
                              .callbacks = {.main = console_main, .user = &game}};

    /* Anything but NULL, to see it set. */
    game.menus = (tb_game_menus *)&game;
    TB_TEST_EXPECT_INT(tb_app_run(&desc, NULL), ==, 0);
    TB_TEST_EXPECT_UINT(game.made, ==, TB_GAME_MENUS_INVALID);
    TB_TEST_EXPECT(game.menus == NULL);
    TB_TEST_EXPECT(tb_str_starts_with(game.report.message, "the application has no GUI"));
}

/* An application on the runner makes its menus from what the runner
 * opened, in one call: its GUI, its loop and its settings. Quit, with no
 * function of the game's, stops the run. */
TB_TEST(game_menus, an_application_on_the_runner_makes_its_menus_in_one_call)
{
    tb_window_system *system = NULL;
    app_game game = {0};
    tb_settings *const settings = tb_settings_create();
    tb_engine_settings engine = TB_ZERO;

    if (tb_window_system_open(NULL, &system, NULL) != TB_WINDOW_OK)
    {
        tb_settings_destroy(settings);
        TB_TEST_SKIP("no windowing here");
    }
    tb_window_system_close(system);
    tb_engine_settings_add(settings, NULL, &engine);
    /* A test's window may never have the focus, which would pause it. */
    TB_TEST_REQUIRE_UINT(tb_settings_set(settings, TB_SETTING_LAYER_COMMAND_LINE,
                                         "gameplay.pause_when_unfocused", "false", NULL),
                         ==, TB_SETTING_OK);
    const tb_app_desc desc = {
        .name = "tb_game_menus_test",
        .profile = tb_app_profile_desktop(),
        .callbacks = {.start = app_start, .frame = app_frame, .stop = app_stop, .user = &game},
        .frames = 60,
        .renderer = "null",
        .settings = settings,
        .engine = &engine};

    TB_TEST_EXPECT_INT(tb_app_run(&desc, NULL), ==, 0);
    TB_TEST_EXPECT_UINT(game.made, ==, TB_GAME_MENUS_OK);
    TB_TEST_EXPECT(game.had_main);
    TB_TEST_EXPECT(game.had_options);
    TB_TEST_EXPECT(game.asked);
    TB_TEST_EXPECT(game.report.screens[TB_GAME_MENUS_RECONNECT]);
    TB_TEST_EXPECT(game.report.items[TB_GAME_MENUS_ITEM_QUIT]);
    TB_TEST_EXPECT(game.report.input);
    /* Quit stopped the run well before its last frame. */
    TB_TEST_EXPECT_INT(game.frames, <, 30);
    TB_TEST_EXPECT(game.menus == NULL);
    tb_settings_destroy(settings);
}
