/* The application runner's escape hatches and services: each default of
 * the runner replaced by itself on a running application, with the others
 * shown still at work, and each thing the runner does unasked, turned on
 * and off.
 *
 * The cases of `app_hatch` are the proof of the scorecard's section C: one
 * for each default. Each replaces that one thing and then checks the rest
 * the same way (expect_the_rest()): the frames ran and were drawn, the
 * GUI was updated in every one, the loop ticked, the sound is open, and
 * the run ended with success.
 *
 * A window runs on the null renderer, which draws nothing and opens the
 * sound offline: nothing here is heard, and no gamepad is rumbled. A
 * program with no front and a console GUI run on a clock of the test's
 * own, so that no case sleeps. */
#include "badger/app.h"
#include "badger/audio.h"
#include "badger/fs.h"
#include "badger/jobs.h"
#include "badger/package.h"
#include "badger/path.h"
#include "badger/platform.h"
#include "badger/rhi.h"
#include "badger/shutdown.h"
#include "badger/sound.h"
#include "badger/str.h"
#include "badger/stream.h"
#include "badger/thread.h"
#include "badger/vfs.h"
#include "badger/wav.h"

#include "badger/test.h"

#define MILLISECOND UINT64_C(1000000)
#define SECOND UINT64_C(1000000000)

/* Frames of a window's run: enough for the loop to tick on the real clock
 * at the limits set below. */
#define FRAMES 8

/* The sound a case plays by its path, and the most bytes its file may have. */
#define VFS_SOUND "sounds/beep.wav"
#define ARCHIVE_SOUND_MOST 4096

/* ---------------------------------------------------------------------------
 * What a case records.
 * ------------------------------------------------------------------------- */

typedef struct hatch
{
    int starts;
    int stops;
    int ticks;
    int frames;
    int draws;
    int renders;
    int gui_updates;
    int events;
    int closings;
    int refusals; /* closings refused before one is let through */
    int reports;
    tb_app_report last_report;
    bool has_gui;
    bool has_audio;
    bool audio_offline;
    /* What the application was handed, as the case asks. */
    tb_input *input;
    tb_gamepad_system *gamepads;
    struct tb_vfs *vfs;
    struct tb_jobs *jobs;
    struct tb_audio *audio;
    bool clipboard_fell_back;
    /* What a case does while it runs. */
    int stop_at;         /* the frame, from 1, in which the program is asked to stop */
    int press_at;        /* the frame in which a key is pressed */
    int renderer_at;     /* the frame in which `graphics.renderer` is set */
    size_t renderer;     /* to this choice */
    bool jumped;         /* the mapped action was down in a tick */
    bool begin_only;     /* `render` begins a frame and leaves it open */
    bool skip_gui;       /* `render` drops the GUI's step */
    bool paused_seen;    /* the sound was held in a frame after the loop paused */
    bool resumed_seen;   /* and let go on after it resumed */
    tb_rhi_backend last; /* the renderer's backend in the last frame */
    uint64_t thread;     /* the thread of `start` */
    bool posted_here;    /* a posted function ran on it */
    int posted;          /* posted functions run */
    int posted_order[4]; /* in this order */
    tb_app *app;
} hatch;

static void on_gui_timer(tb_gui *gui, double seconds, void *user)
{
    hatch *const record = (hatch *)user;

    (void)gui;
    (void)seconds;
    record->gui_updates++;
}

static bool on_start(tb_app *app, void *user)
{
    hatch *const record = (hatch *)user;
    tb_gui *const gui = tb_app_gui(app);

    record->starts++;
    record->app = app;
    record->thread = tb_thread_current_id();
    record->has_gui = gui != NULL;
    record->input = tb_app_input(app);
    record->gamepads = tb_app_gamepads(app);
    record->vfs = tb_app_vfs(app);
    record->audio = tb_app_audio(app);
    record->has_audio = record->audio != NULL;
    if (record->audio != NULL)
    {
        tb_audio_status status = TB_ZERO;
        tb_audio_get_status(record->audio, &status);
        record->audio_offline = status.output == TB_AUDIO_OUTPUT_OFFLINE;
    }
    if (gui != NULL)
    {
        const tb_widget hello =
            tb_label(tb_gui_root(gui), TB_TEMPORARY(tb_label_desc, .text = "Hello"));
        (void)tb_grid(hello, NULL);
        /* Called in every update of the GUI: it counts them. */
        (void)tb_gui_every(gui, 0.0, on_gui_timer, record);
    }
    return true;
}

static void on_stop(tb_app *app, void *user)
{
    hatch *const record = (hatch *)user;

    (void)app;
    record->stops++;
}

static void on_tick(tb_app *app, const tb_game_time *time, void *user)
{
    hatch *const record = (hatch *)user;
    tb_input *const input = tb_app_input(app);

    (void)time;
    record->ticks++;
    if (input != NULL && record->press_at != 0 && tb_input_down(input, 0, "jump"))
    {
        record->jumped = true;
    }
}

static void on_frame(tb_app *app, const tb_game_time *time, void *user)
{
    hatch *const record = (hatch *)user;

    (void)time;
    record->frames++;
    record->last = TB_RHI_BACKEND_NULL;
    if (tb_app_renderer(app) != NULL)
    {
        tb_rhi_device_info info = TB_ZERO;
        tb_rhi_device_info_of(tb_renderer_device(tb_app_renderer(app)), &info);
        record->last = info.backend;
    }
    if (record->stop_at != 0 && record->frames == record->stop_at)
    {
        tb_shutdown_request(TB_SHUTDOWN_TERMINATE);
    }
    if (record->press_at != 0 && record->frames >= record->press_at)
    {
        tb_game_loop_inject(
            tb_app_loop(app),
            TB_TEMPORARY(tb_window_event, .type = TB_WINDOW_EVENT_KEY_DOWN, .key = TB_KEY_J));
    }
    if (record->renderer_at != 0 && record->frames == record->renderer_at)
    {
        (void)tb_setting_set_choice(tb_app_engine_settings(app)->graphics.renderer,
                                    record->renderer);
    }
}

static void on_draw(tb_app *app, const tb_game_time *time, void *user)
{
    hatch *const record = (hatch *)user;

    (void)app;
    (void)time;
    record->draws++;
}

static bool on_closing(tb_app *app, void *user)
{
    hatch *const record = (hatch *)user;

    (void)app;
    record->closings++;
    return record->closings > record->refusals;
}

static void on_report(tb_app *app, const tb_app_report *report, void *user)
{
    hatch *const record = (hatch *)user;

    (void)app;
    record->reports++;
    record->last_report = *report;
}

/* ---------------------------------------------------------------------------
 * A window's case.
 * ------------------------------------------------------------------------- */

typedef struct window_case
{
    tb_settings *settings;
    tb_engine_settings engine;
} window_case;

/* The settings a window's run reads. Its frames are limited, so that real
 * time passes between them and the loop has ticks to run, and its ticks
 * are many. A test's window may never have the focus: it is not paused
 * for that, and is limited the same without it. */
static void open_window_case(window_case *made)
{
    static const char values[] = "gameplay.pause_when_unfocused = false\n"
                                 "display.frame_limit = 200\n"
                                 "display.background_frame_limit = 200\n"
                                 "engine.tick_rate = 240\n";

    made->settings = tb_settings_create();
    tb_engine_settings_add(made->settings, NULL, &made->engine);
    TB_TEST_REQUIRE_UINT(tb_settings_load_text(made->settings, TB_SETTING_LAYER_COMMAND_LINE,
                                               values, sizeof(values) - 1, NULL, NULL),
                         ==, 0);
}

static void close_window_case(window_case *made)
{
    tb_settings_destroy(made->settings);
}

/* Whether a window can be opened here. */
static bool has_windowing(void)
{
    tb_window_system *system = NULL;

    if (tb_window_system_open(NULL, &system, NULL) != TB_WINDOW_OK)
    {
        return false;
    }
    tb_window_system_close(system);
    return true;
}

/* A run that opens a window skips where there is none. */
static void require_windowing(void)
{
    if (!has_windowing())
    {
        TB_TEST_SKIP("no windowing here");
    }
}

static tb_app_desc window_desc(window_case *made, hatch *record)
{
    return TB_LITERAL(tb_app_desc){.name = "tb_app_hatch_test",
                                   .profile = tb_app_profile_desktop(),
                                   .callbacks = {.start = on_start,
                                                 .tick = on_tick,
                                                 .frame = on_frame,
                                                 .draw = on_draw,
                                                 .closing = on_closing,
                                                 .stop = on_stop,
                                                 .report = on_report,
                                                 .user = record},
                                   .frames = FRAMES,
                                   .renderer = "null",
                                   .settings = made->settings,
                                   .engine = &made->engine};
}

/* What every hatch leaves at work: the frames ran, each was drawn, the GUI
 * was updated in each, the loop ticked, the sound is open, nothing was
 * reported, and start and stop were called once. */
static void expect_the_rest(const hatch *record)
{
    TB_TEST_EXPECT_INT(record->starts, ==, 1);
    TB_TEST_EXPECT_INT(record->stops, ==, 1);
    TB_TEST_EXPECT_INT(record->frames, ==, FRAMES);
    TB_TEST_EXPECT_INT(record->draws, ==, FRAMES);
    TB_TEST_EXPECT_INT(record->ticks, >, 0);
    TB_TEST_EXPECT_INT(record->reports, ==, 0);
    TB_TEST_EXPECT(record->has_audio);
    TB_TEST_EXPECT(record->audio_offline);
    if (record->has_gui)
    {
        TB_TEST_EXPECT_INT(record->gui_updates, ==, FRAMES);
    }
}

/* The baseline the hatches are compared with: the runner with every
 * default, which is what expect_the_rest() describes. */
TB_TEST(app_hatch, the_runner_with_every_default_is_the_baseline)
{
    window_case made = {0};
    hatch record = {0};

    require_windowing();
    open_window_case(&made);
    const tb_app_desc desc = window_desc(&made, &record);
    TB_TEST_EXPECT_INT(tb_app_run(&desc, NULL), ==, 0);
    expect_the_rest(&record);
    /* Everything the runner opens for a window was handed out. */
    TB_TEST_EXPECT_POINTER(record.input, !=, NULL);
    TB_TEST_EXPECT_POINTER(record.vfs, !=, NULL);
    close_window_case(&made);
}

/* ---------------------------------------------------------------------------
 * The loop, and the frame's timing.
 * ------------------------------------------------------------------------- */

/* A program that owns its loop opens, steps and closes the application
 * itself, does work of its own between the steps, and keeps everything
 * else the runner does. */
TB_TEST(app_hatch, the_loop_is_the_callers_and_the_rest_is_kept)
{
    window_case made = {0};
    hatch record = {0};
    tb_app *app = NULL;
    tb_app_report report = {.result = TB_APP_NO_WINDOW};
    int steps = 0;

    require_windowing();
    open_window_case(&made);
    const tb_app_desc desc = window_desc(&made, &record);
    TB_TEST_REQUIRE_UINT(tb_app_open(&desc, &app, &report), ==, TB_APP_OK);
    TB_TEST_REQUIRE_POINTER(app, !=, NULL);
    TB_TEST_EXPECT_UINT(report.result, ==, TB_APP_OK);
    TB_TEST_EXPECT_STRING(report.message, ==, "");
    TB_TEST_EXPECT_INT(record.starts, ==, 1);
    TB_TEST_EXPECT_INT(record.frames, ==, 0);
    while (tb_app_step(app))
    {
        steps++;
        /* One step is one frame: the caller's own work goes between them. */
        TB_TEST_EXPECT_INT(record.frames, ==, steps);
    }
    /* The step that ran the last frame said to stop, and so does every
     * step after it. */
    TB_TEST_EXPECT_INT(steps, ==, FRAMES - 1);
    TB_TEST_EXPECT(!tb_app_step(app));
    TB_TEST_EXPECT_INT(record.stops, ==, 0);
    TB_TEST_EXPECT_INT(tb_app_close(app, &report), ==, 0);
    TB_TEST_EXPECT_UINT(report.result, ==, TB_APP_OK);
    expect_the_rest(&record);
    /* Closing nothing is nothing. */
    TB_TEST_EXPECT_INT(tb_app_close(NULL, NULL), ==, 0);
    close_window_case(&made);
}

/* A clock that only moves when it is waited on. */
typedef struct test_clock
{
    uint64_t now;
    uint64_t waits;
} test_clock;

static uint64_t clock_now(void *context)
{
    const test_clock *const clock = (const test_clock *)context;

    return clock->now;
}

static void clock_wait_until(void *context, uint64_t nanoseconds)
{
    test_clock *const clock = (test_clock *)context;

    clock->waits++;
    if (nanoseconds > clock->now)
    {
        clock->now = nanoseconds;
    }
}

/* An application on a clock of its own, at a tick rate of its own, ticks
 * exactly as often as that clock says: the frame limit of 200 a second
 * moves it five milliseconds a frame, and a tick of a fiftieth of a second
 * is four of those. */
TB_TEST(app_hatch, a_clock_of_the_callers_times_the_ticks_exactly)
{
    window_case made = {0};
    hatch record = {0};
    test_clock time = {0};
    const tb_game_clock clock = {
        .now = clock_now, .wait_until = clock_wait_until, .context = &time};

    require_windowing();
    open_window_case(&made);
    tb_app_desc desc = window_desc(&made, &record);
    desc.clock = &clock;
    desc.tick_rate = 50;
    desc.frames = 41;
    TB_TEST_EXPECT_INT(tb_app_run(&desc, NULL), ==, 0);
    /* The first frame begins the clock; each of the forty after it is five
     * milliseconds: a fifth of a second, which is ten ticks. */
    TB_TEST_EXPECT_INT(record.ticks, ==, 10);
    TB_TEST_EXPECT_UINT(time.now, ==, 200 * MILLISECOND);
    TB_TEST_EXPECT_UINT(time.waits, ==, 40);
    /* The rest is as it was. */
    TB_TEST_EXPECT_INT(record.frames, ==, 41);
    TB_TEST_EXPECT_INT(record.draws, ==, 41);
    TB_TEST_EXPECT(record.has_audio);
    TB_TEST_EXPECT(!record.has_gui || record.gui_updates == 41);
    TB_TEST_EXPECT_INT(record.reports, ==, 0);

    /* A program that paces itself is never made to wait, and the longest
     * frame is its own: the clock stands still, so no tick is due. */
    record = TB_LITERAL(hatch){0};
    time = TB_LITERAL(test_clock){0};
    desc.no_pacing = true;
    desc.max_frame_seconds = 0.01;
    desc.frames = 5;
    TB_TEST_EXPECT_INT(tb_app_run(&desc, NULL), ==, 0);
    TB_TEST_EXPECT_UINT(time.waits, ==, 0);
    TB_TEST_EXPECT_INT(record.ticks, ==, 0);
    TB_TEST_EXPECT_INT(record.frames, ==, 5);
    close_window_case(&made);
}

/* ---------------------------------------------------------------------------
 * The input and the gamepads.
 * ------------------------------------------------------------------------- */

/* An input of the caller's, with an action the caller mapped, is the one
 * the loop feeds and ticks: a key pressed reaches the action in a tick.
 * With no input at all, the rest runs as it did. */
TB_TEST(app_hatch, an_input_of_the_callers_is_fed_and_ticked_in_place_of_the_runners)
{
    window_case made = {0};
    hatch record = {.press_at = 2};
    hatch none = {0};
    tb_input *input = NULL;
    const tb_input_key keys[] = {TB_INPUT_KEY_J};

    require_windowing();
    input = tb_input_create(NULL);
    open_window_case(&made);
    (void)tb_input_map_action(input, "jump", keys, TB_TEST_COUNT_OF(keys));
    tb_app_desc desc = window_desc(&made, &record);
    desc.input = input;
    TB_TEST_EXPECT_INT(tb_app_run(&desc, NULL), ==, 0);
    TB_TEST_EXPECT_POINTER(record.input, ==, input);
    TB_TEST_EXPECT(record.jumped);
    expect_the_rest(&record);

    desc.input = NULL;
    desc.no_input = true;
    desc.callbacks.user = &none;
    TB_TEST_EXPECT_INT(tb_app_run(&desc, NULL), ==, 0);
    TB_TEST_EXPECT_POINTER(none.input, ==, NULL);
    expect_the_rest(&none);
    /* The caller's input is the caller's still. */
    tb_input_destroy(input);
    close_window_case(&made);
}

/* Gamepads of the caller's are the ones the loop polls, and with none the
 * application is handed none; the rest runs as it did. Nothing is rumbled:
 * the loop only reads. */
TB_TEST(app_hatch, gamepads_of_the_callers_are_polled_in_place_of_the_platforms)
{
    window_case made = {0};
    hatch record = {0};
    hatch none = {0};
    tb_gamepad_system *gamepads = NULL;
    tb_gamepad_error error = TB_GAMEPAD_ERROR_INIT;

    require_windowing();
    open_window_case(&made);
    tb_app_desc desc = window_desc(&made, &record);
    /* A machine without the platform's gamepad interface has none to give. */
    if (tb_gamepad_system_open(&gamepads, &error) == TB_GAMEPAD_OK)
    {
        desc.gamepads = gamepads;
        TB_TEST_EXPECT_INT(tb_app_run(&desc, NULL), ==, 0);
        TB_TEST_EXPECT_POINTER(record.gamepads, ==, gamepads);
        expect_the_rest(&record);
        tb_gamepad_system_close(gamepads);
    }

    desc.gamepads = NULL;
    desc.no_gamepads = true;
    desc.callbacks.user = &none;
    TB_TEST_EXPECT_INT(tb_app_run(&desc, NULL), ==, 0);
    TB_TEST_EXPECT_POINTER(none.gamepads, ==, NULL);
    /* The input is the runner's still. */
    TB_TEST_EXPECT_POINTER(none.input, !=, NULL);
    expect_the_rest(&none);
    close_window_case(&made);
}

/* ---------------------------------------------------------------------------
 * Where resources are read from.
 * ------------------------------------------------------------------------- */

/* A directory of the system's temporary files with one sound in it. */
typedef struct sound_files
{
    char directory[512];
    char path[600];
} sound_files;

static void make_sound_files(sound_files *files)
{
    static const float samples[] = {0.01f, 0.02f, 0.01f, 0.0f};
    const tb_sound_spec spec = {.format = TB_SOUND_FORMAT_F32, .sample_rate = 48000, .channels = 1};
    tb_sound *sound = NULL;
    tb_stream file = {0};
    size_t required = 0;

    TB_TEST_REQUIRE_UINT(tb_fs_temp_directory(TB_LITERAL(tb_path_view){0}, files->directory,
                                              sizeof(files->directory)),
                         ==, TB_FS_OK);
    TB_TEST_REQUIRE_UINT(
        tb_path_join(tb_fs_native_style(),
                     TB_LITERAL(tb_path_view){files->directory, tb_str_length(files->directory)},
                     TB_LITERAL(tb_path_view){"beep.wav", 8}, files->path, sizeof(files->path),
                     &required),
        ==, TB_PATH_OK);
    TB_TEST_REQUIRE_UINT(tb_sound_create_copy(&spec, samples, sizeof(samples), NULL, &sound), ==,
                         TB_SOUND_OK);
    TB_TEST_REQUIRE_UINT(
        tb_stream_open_file(TB_LITERAL(tb_path_view){files->path, tb_str_length(files->path)},
                            TB_FILE_WRITE | TB_FILE_CREATE | TB_FILE_TRUNCATE, NULL, &file),
        ==, TB_FS_OK);
    TB_TEST_REQUIRE_UINT(tb_wav_write(sound, &file, NULL), ==, TB_WAV_OK);
    TB_TEST_REQUIRE_UINT(tb_stream_close(&file), ==, TB_STREAM_OK);
    tb_sound_destroy(sound);
}

static void remove_sound_files(sound_files *files)
{
    TB_TEST_EXPECT_UINT(
        tb_fs_remove(TB_LITERAL(tb_path_view){files->path, tb_str_length(files->path)}), ==,
        TB_FS_OK);
    TB_TEST_EXPECT_UINT(
        tb_fs_remove(TB_LITERAL(tb_path_view){files->directory, tb_str_length(files->directory)}),
        ==, TB_FS_OK);
}

/* Play a sound by a path, in the frame; what it came to is recorded. */
typedef struct vfs_case
{
    hatch record;
    tb_audio_result played;
} vfs_case;

static void vfs_frame(tb_app *app, const tb_game_time *time, void *user)
{
    vfs_case *const made = (vfs_case *)user;

    if (made->record.frames == 0)
    {
        made->played = tb_audio_play(tb_app_audio(app), VFS_SOUND, NULL, NULL);
    }
    on_frame(app, time, &made->record);
}

/* A VFS of the caller's is what the runner reads through: a sound that
 * only the caller's VFS holds is found by the runner's sound, and the
 * application is handed that VFS for whatever else it loads. Without one
 * the runner has a VFS of its own, which does not hold the sound. The
 * sound is played offline: nothing is heard. */
TB_TEST(app_hatch, a_vfs_of_the_callers_is_where_the_runner_reads_from)
{
    window_case made = {0};
    vfs_case mine = {.played = TB_AUDIO_INVALID};
    vfs_case runners = {.played = TB_AUDIO_INVALID};
    sound_files files = TB_ZERO;
    tb_vfs *vfs = NULL;

    require_windowing();
    vfs = tb_vfs_create(NULL);
    open_window_case(&made);
    make_sound_files(&files);
    TB_TEST_REQUIRE_UINT(tb_vfs_mount_directory(vfs, "sounds", 6, files.directory, 0), ==,
                         TB_VFS_OK);
    tb_app_desc desc = window_desc(&made, &mine.record);
    /* The record is the first member: the shared callbacks take it. */
    desc.callbacks.user = &mine;
    desc.callbacks.frame = vfs_frame;
    desc.vfs = vfs;
    TB_TEST_EXPECT_INT(tb_app_run(&desc, NULL), ==, 0);
    TB_TEST_EXPECT_POINTER(mine.record.vfs, ==, vfs);
    TB_TEST_EXPECT_UINT(mine.played, ==, TB_AUDIO_OK);
    expect_the_rest(&mine.record);

    desc.vfs = NULL;
    desc.callbacks.user = &runners;
    TB_TEST_EXPECT_INT(tb_app_run(&desc, NULL), ==, 0);
    TB_TEST_EXPECT_POINTER(runners.record.vfs, !=, NULL);
    TB_TEST_EXPECT_POINTER(runners.record.vfs, !=, vfs);
    TB_TEST_EXPECT_UINT(runners.played, ==, TB_AUDIO_NOT_FOUND);
    expect_the_rest(&runners.record);
    /* The caller's VFS is the caller's still. */
    tb_vfs_destroy(vfs);
    remove_sound_files(&files);
    close_window_case(&made);
}

/* A program that carries its files hands the runner an archive, and what is
 * in it is read as files beside the executable are. An archive that is not
 * one, or one given with a VFS of the caller's, stops the start and says so:
 * neither is passed over. */
TB_TEST(app_hatch, an_archive_is_read_as_the_files_beside_the_program_are)
{
    window_case made = {0};
    vfs_case carried = {.played = TB_AUDIO_INVALID};
    sound_files files = TB_ZERO;
    tb_fs_buffer sound = {0};
    tb_stream package = {0};
    tb_package_writer *writer = NULL;
    tb_vfs_archive archive = {0};
    tb_vfs *vfs = NULL;

    require_windowing();
    open_window_case(&made);
    make_sound_files(&files);
    TB_TEST_REQUIRE_UINT(
        tb_fs_read_file(TB_LITERAL(tb_path_view){files.path, tb_str_length(files.path)}, NULL,
                        ARCHIVE_SOUND_MOST, &sound),
        ==, TB_FS_OK);
    tb_stream_open_buffer(NULL, &package);
    TB_TEST_REQUIRE_UINT(tb_package_writer_create(&package, NULL, NULL, &writer), ==,
                         TB_PACKAGE_OK);
    TB_TEST_REQUIRE_UINT(
        tb_package_add(writer, VFS_SOUND, sizeof(VFS_SOUND) - 1, sound.data, sound.length, 0), ==,
        TB_PACKAGE_OK);
    TB_TEST_REQUIRE_UINT(tb_package_writer_finish(writer), ==, TB_PACKAGE_OK);
    archive.bytes = tb_stream_buffer_bytes(&package, &archive.size);

    tb_app_desc desc = window_desc(&made, &carried.record);
    desc.callbacks.user = &carried;
    desc.callbacks.frame = vfs_frame;
    desc.archive = &archive;
    TB_TEST_EXPECT_INT(tb_app_run(&desc, NULL), ==, 0);
    TB_TEST_EXPECT_UINT(carried.played, ==, TB_AUDIO_OK);
    expect_the_rest(&carried.record);

    /* With a VFS of the caller's, the caller mounts what it wishes. */
    vfs = tb_vfs_create(NULL);
    desc.vfs = vfs;
    TB_TEST_EXPECT_INT(tb_app_run(&desc, NULL), !=, 0);
    desc.vfs = NULL;
    /* Cut short, it is no archive. */
    archive.size -= 1;
    TB_TEST_EXPECT_INT(tb_app_run(&desc, NULL), !=, 0);

    tb_vfs_destroy(vfs);
    tb_package_writer_destroy(writer);
    (void)tb_stream_close(&package);
    tb_fs_buffer_free(&sound);
    remove_sound_files(&files);
    close_window_case(&made);
}

/* ---------------------------------------------------------------------------
 * The frame's drawing.
 * ------------------------------------------------------------------------- */

static void on_render(tb_app *app, const tb_game_time *time, void *user)
{
    hatch *const record = (hatch *)user;

    record->renders++;
    if (!tb_app_begin_frame(app))
    {
        return;
    }
    if (record->begin_only)
    {
        return;
    }
    /* The GUI first and the scene over it: the steps in an order of the
     * application's own. */
    if (!record->skip_gui)
    {
        tb_app_draw_gui(app);
    }
    tb_app_draw_scene(app, time);
    tb_app_end_frame(app);
}

/* A callback draws the frame in place of the runner, from the runner's
 * own steps: it keeps the ones it wants, in the order it wants, and drops
 * the others. A frame it leaves open is ended for it. The rest runs as it
 * did: the GUI is still updated, the loop ticks, the sound is open. */
TB_TEST(app_hatch, a_render_callback_draws_the_frame_from_the_runners_steps)
{
    window_case made = {0};
    hatch reordered = {0};
    hatch dropped = {.skip_gui = true};
    hatch left_open = {.begin_only = true};

    require_windowing();
    open_window_case(&made);
    tb_app_desc desc = window_desc(&made, &reordered);
    desc.callbacks.render = on_render;
    TB_TEST_EXPECT_INT(tb_app_run(&desc, NULL), ==, 0);
    TB_TEST_EXPECT_INT(reordered.renders, ==, FRAMES);
    expect_the_rest(&reordered);

    desc.callbacks.user = &dropped;
    TB_TEST_EXPECT_INT(tb_app_run(&desc, NULL), ==, 0);
    TB_TEST_EXPECT_INT(dropped.renders, ==, FRAMES);
    expect_the_rest(&dropped);

    /* Nothing of the scene is drawn by a replacement that only begins. */
    desc.callbacks.user = &left_open;
    TB_TEST_EXPECT_INT(tb_app_run(&desc, NULL), ==, 0);
    TB_TEST_EXPECT_INT(left_open.renders, ==, FRAMES);
    TB_TEST_EXPECT_INT(left_open.draws, ==, 0);
    TB_TEST_EXPECT_INT(left_open.frames, ==, FRAMES);
    TB_TEST_EXPECT_INT(left_open.reports, ==, 0);
    close_window_case(&made);
}

/* ---------------------------------------------------------------------------
 * The allocator.
 * ------------------------------------------------------------------------- */

typedef struct counting
{
    tb_allocator heap;
    size_t allocations;
    size_t releases;
    size_t live_bytes;
} counting;

static void *counting_function(void *context, void *memory, size_t old_size, size_t new_size,
                               size_t alignment)
{
    counting *const count = (counting *)context;
    void *const result =
        count->heap.function(count->heap.context, memory, old_size, new_size, alignment);

    if (memory == NULL)
    {
        count->allocations++;
    }
    if (new_size == 0)
    {
        count->releases++;
    }
    if (new_size == 0 || result != NULL)
    {
        count->live_bytes -= old_size;
        count->live_bytes += new_size;
    }
    return result;
}

/* An allocator of the caller's serves what the runner makes that takes
 * one, and gets all of it back; the rest runs as it did. A program with no
 * front is allocated from it too. */
TB_TEST(app_hatch, an_allocator_of_the_callers_serves_what_the_runner_makes)
{
    window_case made = {0};
    hatch record = {0};
    counting count = {.heap = tb_allocator_heap()};
    const tb_allocator allocator = {.function = counting_function, .context = &count};
    const tb_app_desc console = {.name = "tb_app_hatch_test",
                                 .profile = tb_app_profile_console(),
                                 .allocator = &allocator,
                                 .no_shutdown = true};

    TB_TEST_EXPECT_INT(tb_app_run(&console, NULL), ==, 0);
    TB_TEST_EXPECT_UINT(count.allocations, >, 0);
    TB_TEST_EXPECT_UINT(count.releases, ==, count.allocations);
    TB_TEST_EXPECT_UINT(count.live_bytes, ==, 0);

    if (!has_windowing())
    {
        return;
    }
    open_window_case(&made);
    count = TB_LITERAL(counting){.heap = tb_allocator_heap()};
    tb_app_desc desc = window_desc(&made, &record);
    desc.allocator = &allocator;
    TB_TEST_EXPECT_INT(tb_app_run(&desc, NULL), ==, 0);
    /* The application, its VFS and its font catalog, at the least. */
    TB_TEST_EXPECT_UINT(count.allocations, >=, 3);
    TB_TEST_EXPECT_UINT(count.releases, ==, count.allocations);
    TB_TEST_EXPECT_UINT(count.live_bytes, ==, 0);
    expect_the_rest(&record);
    close_window_case(&made);
}

/* ---------------------------------------------------------------------------
 * What the runner does unasked: sound, the clipboard, the scheduler.
 * ------------------------------------------------------------------------- */

static void sound_frame(tb_app *app, const tb_game_time *time, void *user)
{
    hatch *const record = (hatch *)user;
    tb_audio_status status = TB_ZERO;

    on_frame(app, time, record);
    if (tb_app_audio(app) == NULL)
    {
        return;
    }
    tb_audio_get_status(tb_app_audio(app), &status);
    /* The loop is paused in the second frame and resumed in the fifth; the
     * sound is told in the frame after each, when the loop says so. */
    if (record->frames == 2)
    {
        tb_game_loop_set_paused(tb_app_loop(app), true);
    }
    if (record->frames == 4 && status.paused)
    {
        record->paused_seen = true;
    }
    if (record->frames == 5)
    {
        tb_game_loop_set_paused(tb_app_loop(app), false);
    }
    if (record->frames == 7 && !status.paused)
    {
        record->resumed_seen = true;
    }
}

/* A window's application has sound without asking: opened with the
 * engine's settings, handed out, held while the loop is paused and let go
 * on when it resumes, and closed. On the null renderer it is offline, so
 * that a test is never heard, whatever the description's options say. A
 * description turns it off, and gives options of its own. */
TB_TEST(app_service, sound_is_opened_held_with_the_loop_and_turned_off)
{
    window_case made = {0};
    hatch record = {0};
    hatch own = {0};
    hatch none = {0};
    const struct tb_audio_options options = {.require_device = true, .no_cache = true};

    require_windowing();
    open_window_case(&made);
    tb_app_desc desc = window_desc(&made, &record);
    desc.callbacks.frame = sound_frame;
    TB_TEST_EXPECT_INT(tb_app_run(&desc, NULL), ==, 0);
    TB_TEST_EXPECT(record.has_audio);
    TB_TEST_EXPECT(record.audio_offline);
    TB_TEST_EXPECT(record.paused_seen);
    TB_TEST_EXPECT(record.resumed_seen);
    TB_TEST_EXPECT_INT(record.frames, ==, FRAMES);

    /* Options of the description's own, which ask for a device: on the
     * null renderer they are still opened offline, with no device. */
    desc.callbacks.frame = on_frame;
    desc.callbacks.user = &own;
    desc.audio = &options;
    TB_TEST_EXPECT_INT(tb_app_run(&desc, NULL), ==, 0);
    TB_TEST_EXPECT(own.has_audio);
    TB_TEST_EXPECT(own.audio_offline);
    expect_the_rest(&own);

    desc.audio = NULL;
    desc.no_audio = true;
    desc.callbacks.user = &none;
    TB_TEST_EXPECT_INT(tb_app_run(&desc, NULL), ==, 0);
    TB_TEST_EXPECT(!none.has_audio);
    TB_TEST_EXPECT_INT(none.frames, ==, FRAMES);
    TB_TEST_EXPECT_INT(none.draws, ==, FRAMES);
    TB_TEST_EXPECT_INT(none.reports, ==, 0);
    close_window_case(&made);
}

/* The GUI's own clipboard, read back in the frame after text was put on
 * it. */
typedef struct clipboard_case
{
    hatch record;
    char read[32];
} clipboard_case;

static void clipboard_frame(tb_app *app, const tb_game_time *time, void *user)
{
    clipboard_case *const made = (clipboard_case *)user;
    tb_gui *const gui = tb_app_gui(app);

    on_frame(app, time, &made->record);
    if (gui == NULL || made->record.frames != 2)
    {
        return;
    }
    tb_gui_set_clipboard(gui, TB_LITERAL(tb_text){.length = 4, .bytes = "kept"});
    const tb_text text = tb_gui_clipboard(gui);
    if (text.length < sizeof(made->read))
    {
        for (size_t index = 0; index < text.length; index++)
        {
            made->read[index] = text.bytes[index];
        }
    }
    made->record.clipboard_fell_back = tb_gui_clipboard_fell_back(gui);
}

/* A GUI told to keep its own clipboard never touches the system's: text
 * put on it is read back from it, and nothing fell back, since nothing
 * else was asked. The rest runs as it did. (With the system's clipboard,
 * which is the default, the same calls would write to the author's own
 * clipboard, which a test does not.) */
TB_TEST(app_service, a_gui_keeps_its_own_clipboard_when_told_to)
{
    window_case made = {0};
    clipboard_case kept = TB_ZERO;

    require_windowing();
    open_window_case(&made);
    tb_app_desc desc = window_desc(&made, &kept.record);
    desc.callbacks.user = &kept;
    desc.callbacks.frame = clipboard_frame;
    desc.no_clipboard = true;
    TB_TEST_EXPECT_INT(tb_app_run(&desc, NULL), ==, 0);
    if (kept.record.has_gui)
    {
        TB_TEST_EXPECT_STRING(kept.read, ==, "kept");
        TB_TEST_EXPECT(!kept.record.clipboard_fell_back);
    }
    expect_the_rest(&kept.record);
    close_window_case(&made);
}

/* ---------------------------------------------------------------------------
 * A request to stop.
 * ------------------------------------------------------------------------- */

/* A window's application that is asked to stop is asked to close, as when
 * its player closes it: its `closing` answers, and the run ends with
 * success when it agrees. One that refuses goes on, and is asked again by
 * the next request. A description that turns this off is not asked. */
TB_TEST(app_service, a_request_to_stop_closes_a_window_through_closing)
{
    window_case made = {0};
    hatch agreed = {.stop_at = 2};
    hatch refused = {.refusals = 1, .stop_at = 2};

    require_windowing();
    open_window_case(&made);
    tb_app_desc desc = window_desc(&made, &agreed);
    desc.frames = 50;
    TB_TEST_EXPECT_INT(tb_app_run(&desc, NULL), ==, 0);
    /* Asked in the second frame, and closed by the step after it. */
    TB_TEST_EXPECT_INT(agreed.closings, ==, 1);
    TB_TEST_EXPECT_INT(agreed.frames, ==, 2);
    TB_TEST_EXPECT_INT(agreed.stops, ==, 1);

    /* Refused once: the run goes on to its last frame, asked no more. */
    desc.callbacks.user = &refused;
    desc.frames = FRAMES;
    TB_TEST_EXPECT_INT(tb_app_run(&desc, NULL), ==, 0);
    TB_TEST_EXPECT_INT(refused.closings, ==, 1);
    TB_TEST_EXPECT_INT(refused.frames, ==, FRAMES);
    /* The runner gave the interface up: nothing is held, and nothing asked. */
    TB_TEST_EXPECT_UINT(tb_shutdown_requested(), ==, TB_SHUTDOWN_NONE);
    close_window_case(&made);
}

/* ---------------------------------------------------------------------------
 * A program with no front: a daemon in one description.
 * ------------------------------------------------------------------------- */

typedef struct daemon
{
    test_clock clock;
    int starts;
    int stops;
    int ticks;
    int stop_at; /* the tick, from 1, in which the program asks itself to stop */
    int quit_at; /* the tick in which it quits, with status 6 */
    double seconds;
    double frame_seconds;
    bool counted; /* each tick was given its own number */
} daemon;

static bool daemon_start(tb_app *app, void *user)
{
    daemon *const made = (daemon *)user;

    (void)app;
    made->starts++;
    made->counted = true;
    return true;
}

static void daemon_stop(tb_app *app, void *user)
{
    daemon *const made = (daemon *)user;

    (void)app;
    made->stops++;
}

static void daemon_tick(tb_app *app, const tb_game_time *time, void *user)
{
    daemon *const made = (daemon *)user;

    made->counted = made->counted && time->tick == (uint64_t)made->ticks;
    made->ticks++;
    made->seconds = time->seconds + time->tick_seconds;
    made->frame_seconds = time->frame_seconds;
    if (made->stop_at != 0 && made->ticks == made->stop_at)
    {
        tb_shutdown_request(TB_SHUTDOWN_TERMINATE);
    }
    if (made->quit_at != 0 && made->ticks == made->quit_at)
    {
        tb_app_quit(app, 6);
    }
}

static tb_app_desc daemon_desc(daemon *made, const tb_game_clock *clock)
{
    return TB_LITERAL(tb_app_desc){.name = "tb_app_hatch_test",
                                   .profile = tb_app_profile_console(),
                                   .callbacks = {.start = daemon_start,
                                                 .tick = daemon_tick,
                                                 .stop = daemon_stop,
                                                 .user = made},
                                   .clock = clock,
                                   .tick_seconds = 0.25};
}

/* A program with no front and no main is its tick, at its period, on the
 * clock it was given: a daemon in one description. It runs until it is
 * told to quit, and no case here sleeps. */
TB_TEST(app_service, a_daemon_ticks_at_its_period_until_it_quits)
{
    daemon made = {.quit_at = 6};
    const tb_game_clock clock = {
        .now = clock_now, .wait_until = clock_wait_until, .context = &made.clock};
    tb_app_desc desc = daemon_desc(&made, &clock);

    TB_TEST_EXPECT_INT(tb_app_run(&desc, NULL), ==, 6);
    TB_TEST_EXPECT_INT(made.starts, ==, 1);
    TB_TEST_EXPECT_INT(made.stops, ==, 1);
    TB_TEST_EXPECT_INT(made.ticks, ==, 6);
    TB_TEST_EXPECT(made.counted);
    /* Six ticks of a quarter of a second, the first a period after the
     * start: the clock was waited on six times, to a second and a half. */
    TB_TEST_EXPECT_UINT(made.clock.now, ==, 1500 * MILLISECOND);
    TB_TEST_EXPECT_UINT(made.clock.waits, ==, 6);
    TB_TEST_EXPECT_FLOAT_NEAR(made.seconds, 1.5, 1e-9);
    TB_TEST_EXPECT_FLOAT_NEAR(made.frame_seconds, 0.25, 1e-9);

    /* A number of ticks, for a test: the run ends after them, with success. */
    made = TB_LITERAL(daemon) TB_ZERO;
    desc.frames = 3;
    TB_TEST_EXPECT_INT(tb_app_run(&desc, NULL), ==, 0);
    TB_TEST_EXPECT_INT(made.ticks, ==, 3);
    TB_TEST_EXPECT_UINT(made.clock.now, ==, 750 * MILLISECOND);

    /* Without a period it ticks once a second. */
    made = TB_LITERAL(daemon) TB_ZERO;
    desc.tick_seconds = 0.0;
    desc.frames = 2;
    TB_TEST_EXPECT_INT(tb_app_run(&desc, NULL), ==, 0);
    TB_TEST_EXPECT_INT(made.ticks, ==, 2);
    TB_TEST_EXPECT_UINT(made.clock.now, ==, 2 * SECOND);
}

/* A daemon that is asked to stop stops: no tick is called after the
 * request, its stop is called, and the run ends with success. One that
 * turned the runner's listening off is not stopped by the runner. */
TB_TEST(app_service, a_daemon_stops_when_it_is_asked_to)
{
    daemon made = {.stop_at = 3};
    daemon deaf = {.stop_at = 3};
    const tb_game_clock clock = {
        .now = clock_now, .wait_until = clock_wait_until, .context = &made.clock};
    const tb_game_clock deaf_clock = {
        .now = clock_now, .wait_until = clock_wait_until, .context = &deaf.clock};
    tb_app_desc desc = daemon_desc(&made, &clock);

    desc.frames = 20;
    TB_TEST_EXPECT_INT(tb_app_run(&desc, NULL), ==, 0);
    TB_TEST_EXPECT_INT(made.ticks, ==, 3);
    TB_TEST_EXPECT_INT(made.stops, ==, 1);

    /* The application holds the interface itself, and the runner does not
     * listen: the request is the application's to follow. */
    TB_TEST_REQUIRE_UINT(tb_shutdown_acquire(), ==, TB_SHUTDOWN_OK);
    desc = daemon_desc(&deaf, &deaf_clock);
    desc.frames = 5;
    desc.no_shutdown = true;
    TB_TEST_EXPECT_INT(tb_app_run(&desc, NULL), ==, 0);
    TB_TEST_EXPECT_INT(deaf.ticks, ==, 5);
    TB_TEST_EXPECT_UINT(tb_shutdown_requested(), ==, TB_SHUTDOWN_TERMINATE);
    tb_shutdown_release();
}

static void hear_nothing(tb_shutdown_reason reason, void *context)
{
    (void)reason;
    (void)context;
}

/* How many listeners for requests to stop there is room for, as seen from
 * inside an application: the interface takes a set number, and a runner
 * that is listening has taken one of them. */
static size_t listener_room(void)
{
    int room[TB_SHUTDOWN_LISTENER_LIMIT] = {0};
    size_t listening = 0;

    if (tb_shutdown_acquire() != TB_SHUTDOWN_OK)
    {
        return 0;
    }
    for (size_t index = 0; index < TB_SHUTDOWN_LISTENER_LIMIT; index++)
    {
        if (tb_shutdown_listen(hear_nothing, &room[index]) == TB_SHUTDOWN_OK)
        {
            listening++;
        }
    }
    for (size_t index = 0; index < TB_SHUTDOWN_LISTENER_LIMIT; index++)
    {
        tb_shutdown_unlisten(hear_nothing, &room[index]);
    }
    tb_shutdown_release();
    return listening;
}

static int room_in_main(tb_app *app, int count, char **values, void *user)
{
    size_t *const room = (size_t *)user;

    (void)app;
    (void)count;
    (void)values;
    *room = listener_room();
    return 0;
}

static bool room_at_start(tb_app *app, void *user)
{
    size_t *const room = (size_t *)user;

    (void)app;
    *room = listener_room();
    return true;
}

static void idle_tick(tb_app *app, const tb_game_time *time, void *user)
{
    (void)app;
    (void)time;
    (void)user;
}

/* A program that is its main is one step, with no step between which a
 * request could be followed: the runner does not ask to be told, so that
 * an interrupt ends the program as it would without the runner, and a main
 * that holds the interface itself has all of it. A daemon, which steps, is
 * listened for. */
TB_TEST(app_service, a_program_that_is_its_main_is_left_to_the_systems_interrupt)
{
    size_t room = 0;
    const tb_app_desc program = {.name = "tb_app_hatch_test",
                                 .profile = tb_app_profile_console(),
                                 .callbacks = {.main = room_in_main, .user = &room}};
    const tb_app_desc service = {
        .name = "tb_app_hatch_test",
        .profile = tb_app_profile_console(),
        .callbacks = {.start = room_at_start, .tick = idle_tick, .user = &room}};
    tb_app *app = NULL;

    TB_TEST_EXPECT_INT(tb_app_run(&program, NULL), ==, 0);
    TB_TEST_EXPECT_UINT(room, ==, TB_SHUTDOWN_LISTENER_LIMIT);

    TB_TEST_REQUIRE_UINT(tb_app_open(&service, &app, NULL), ==, TB_APP_OK);
    TB_TEST_EXPECT_UINT(room, ==, TB_SHUTDOWN_LISTENER_LIMIT - 1);
    TB_TEST_EXPECT_INT(tb_app_close(app, NULL), ==, 0);
}

/* ---------------------------------------------------------------------------
 * A console GUI's tick.
 * ------------------------------------------------------------------------- */

typedef struct board
{
    test_clock clock;
    int ticks;
    int draws;
    int events;
    int stop_at;
} board;

static void board_tick(tb_app *app, const tb_game_time *time, void *user)
{
    board *const made = (board *)user;

    (void)app;
    (void)time;
    made->ticks++;
    if (made->stop_at != 0 && made->ticks == made->stop_at)
    {
        tb_shutdown_request(TB_SHUTDOWN_INTERRUPT);
    }
}

static void board_draw(tb_app *app, tb_screen *screen, void *user)
{
    board *const made = (board *)user;

    (void)app;
    (void)screen;
    made->draws++;
}

static void board_event(tb_app *app, const tb_terminal_event *event, void *user)
{
    board *const made = (board *)user;

    (void)app;
    (void)event;
    made->events++;
}

/* A console GUI is drawn again on a timer: with no key pressed, the runner
 * waits for the next tick, calls it, and draws; a key that comes first is
 * given at once, and the tick still comes at its time. It stops when it is
 * asked to. The terminal is a virtual one and the clock the test's: no
 * case sleeps. */
TB_TEST(app_service, a_console_gui_ticks_between_its_events_and_stops_when_asked)
{
    board made = TB_ZERO;
    const tb_game_clock clock = {
        .now = clock_now, .wait_until = clock_wait_until, .context = &made.clock};
    const tb_terminal_virtual_options options = {TB_TERMINAL_OPTIONS_INIT, 40, 10};
    tb_terminal *terminal = NULL;

    tb_terminal_open_virtual(&options, &terminal);
    tb_app_desc desc = {.name = "tb_app_hatch_test",
                        .profile = tb_app_profile_console_gui(),
                        .callbacks = {.tick = board_tick,
                                      .terminal_event = board_event,
                                      .terminal_draw = board_draw,
                                      .user = &made},
                        .frames = 6,
                        .terminal = terminal,
                        .clock = &clock,
                        .tick_seconds = 0.5};

    /* Two keys wait: the first two steps give them, with no time passing;
     * the three after wait for a tick each. The sixth draw is the last. */
    tb_terminal_feed(terminal, "ab", 2);
    TB_TEST_EXPECT_INT(tb_app_run(&desc, NULL), ==, 0);
    TB_TEST_EXPECT_INT(made.draws, ==, 6);
    TB_TEST_EXPECT_INT(made.events, ==, 2);
    TB_TEST_EXPECT_INT(made.ticks, ==, 3);
    TB_TEST_EXPECT_UINT(made.clock.now, ==, 1500 * MILLISECOND);
    TB_TEST_EXPECT(!tb_terminal_is_raw(terminal));

    /* Asked to stop in its second tick, it draws no more and ends. */
    made = TB_LITERAL(board){.stop_at = 2};
    desc.frames = 0;
    TB_TEST_EXPECT_INT(tb_app_run(&desc, NULL), ==, 0);
    TB_TEST_EXPECT_INT(made.ticks, ==, 2);
    TB_TEST_EXPECT_INT(made.draws, ==, 2);
    TB_TEST_EXPECT(!tb_terminal_is_raw(terminal));
    tb_terminal_close(terminal);
}

/* ---------------------------------------------------------------------------
 * Background work: the scheduler, posting and waking.
 * ------------------------------------------------------------------------- */

/* What a job is given, and what it posts back. */
typedef struct work
{
    hatch *record;
    int number;
} work;

static void on_posted(tb_app *app, void *user)
{
    work *const done = (work *)user;
    hatch *const record = done->record;

    if (record->posted < (int)TB_TEST_COUNT_OF(record->posted_order))
    {
        record->posted_order[record->posted] = done->number;
    }
    record->posted++;
    record->posted_here = tb_thread_current_id() == record->thread;
    if (record->posted == 3)
    {
        tb_app_quit(app, 4);
    }
}

/* A job: it works on a worker's thread, and posts its result back. */
static void post_from_a_job(void *argument)
{
    work *const done = (work *)argument;

    tb_app_post(done->record->app, on_posted, done);
}

static void never_tick(tb_app *app, const tb_game_time *time, void *user)
{
    hatch *const record = (hatch *)user;

    (void)app;
    (void)time;
    record->ticks++;
}

/* A job of the runner's scheduler gives its result to the application's
 * thread with tb_app_post(): the function runs there, at the next step, in
 * the order posted, and ends the wait the application was in. The daemon
 * here ticks once an hour, and is done as soon as its three jobs are: the
 * post woke it, and no tick ran. */
TB_TEST(app_service, a_job_posts_its_result_to_the_applications_thread_and_wakes_it)
{
    hatch record = {0};
    work first = {.record = &record, .number = 1};
    work second = {.record = &record, .number = 2};
    work third = {.record = &record, .number = 3};
    const tb_app_desc desc = {.name = "tb_app_hatch_test",
                              .profile = tb_app_profile_console(),
                              .callbacks = {.start = on_start, .tick = never_tick, .user = &record},
                              .tick_seconds = 3600.0};
    tb_app *app = NULL;

    TB_TEST_REQUIRE_UINT(tb_app_open(&desc, &app, NULL), ==, TB_APP_OK);
    struct tb_jobs *const jobs = tb_app_jobs(app);
    TB_TEST_REQUIRE_POINTER(jobs, !=, NULL);
    /* Asked for again, it is the same scheduler. */
    TB_TEST_EXPECT_POINTER(tb_app_jobs(app), ==, jobs);
    /* Posted from this thread before any step: the first to run. */
    tb_app_post(app, on_posted, &first);
    tb_jobs_wait(jobs, tb_jobs_run(jobs, post_from_a_job, &second));
    tb_jobs_wait(jobs, tb_jobs_run(jobs, post_from_a_job, &third));
    while (tb_app_step(app))
    {
    }
    TB_TEST_EXPECT_INT(tb_app_close(app, NULL), ==, 4);
    TB_TEST_EXPECT_INT(record.posted, ==, 3);
    TB_TEST_EXPECT_INT(record.posted_order[0], ==, 1);
    TB_TEST_EXPECT_INT(record.posted_order[1], ==, 2);
    TB_TEST_EXPECT_INT(record.posted_order[2], ==, 3);
    TB_TEST_EXPECT(record.posted_here);
    TB_TEST_EXPECT_INT(record.ticks, ==, 0);
}

/* A function posted that no step ran is run by the close, so that what it
 * was given is never lost. */
TB_TEST(app_service, what_is_posted_after_the_last_step_is_run_by_the_close)
{
    hatch record = {0};
    work late = {.record = &record, .number = 9};
    const tb_app_desc desc = {.name = "tb_app_hatch_test",
                              .profile = tb_app_profile_console(),
                              .callbacks = {.start = on_start, .user = &record}};
    tb_app *app = NULL;

    TB_TEST_REQUIRE_UINT(tb_app_open(&desc, &app, NULL), ==, TB_APP_OK);
    /* With no main and no tick there is nothing to do: the run is over. */
    TB_TEST_EXPECT(!tb_app_step(app));
    tb_app_post(app, on_posted, &late);
    TB_TEST_EXPECT_INT(record.posted, ==, 0);
    TB_TEST_EXPECT_INT(tb_app_close(app, NULL), ==, 0);
    TB_TEST_EXPECT_INT(record.posted, ==, 1);
    TB_TEST_EXPECT_INT(record.posted_order[0], ==, 9);
}

static void quit_when_posted(tb_app *app, void *user)
{
    hatch *const record = (hatch *)user;

    record->posted++;
    tb_app_quit(app, 8);
}

static void post_a_quit(void *argument)
{
    hatch *const record = (hatch *)argument;

    tb_app_post(record->app, quit_when_posted, record);
}

/* On the platform's clock a daemon waits out its period for real: three
 * ticks of five milliseconds take fifteen at the least. And a daemon in
 * the middle of a wait of an hour is woken by a job's post, whether the
 * post comes before the wait begins or while it lasts. These are the only
 * cases here that let real time pass, and it is a fiftieth of a second. */
TB_TEST(app_service, a_daemon_on_the_platforms_clock_waits_its_period_and_is_woken_by_a_post)
{
    hatch record = {0};
    tb_app_desc desc = {.name = "tb_app_hatch_test",
                        .profile = tb_app_profile_console(),
                        .callbacks = {.start = on_start, .tick = never_tick, .user = &record},
                        .frames = 3,
                        .tick_seconds = 0.005};
    const uint64_t began = tb_platform_clock_nanoseconds();
    tb_app *app = NULL;

    TB_TEST_EXPECT_INT(tb_app_run(&desc, NULL), ==, 0);
    TB_TEST_EXPECT_INT(record.ticks, ==, 3);
    TB_TEST_EXPECT_UINT(tb_platform_clock_nanoseconds() - began, >=, 15 * MILLISECOND);

    record = TB_LITERAL(hatch){0};
    desc.frames = 0;
    desc.tick_seconds = 3600.0;
    TB_TEST_REQUIRE_UINT(tb_app_open(&desc, &app, NULL), ==, TB_APP_OK);
    (void)tb_jobs_run(tb_app_jobs(app), post_a_quit, &record);
    while (tb_app_step(app))
    {
    }
    TB_TEST_EXPECT_INT(tb_app_close(app, NULL), ==, 8);
    TB_TEST_EXPECT_INT(record.posted, ==, 1);
    TB_TEST_EXPECT_INT(record.ticks, ==, 0);
}

/* The scheduler is the runner's, the caller's, or none: a caller's is
 * handed out and left running when the application closes; with none the
 * application is handed none. A window's is started with the window. */
TB_TEST(app_service, the_scheduler_is_the_runners_the_callers_or_none)
{
    window_case made = {0};
    hatch record = {0};
    struct tb_jobs *const mine = tb_jobs_create(TB_TEMPORARY(tb_jobs_options, .worker_count = 1));
    tb_app_desc desc = {.name = "tb_app_hatch_test",
                        .profile = tb_app_profile_console(),
                        .no_shutdown = true,
                        .jobs = mine};
    tb_app *app = NULL;

    TB_TEST_REQUIRE_UINT(tb_app_open(&desc, &app, NULL), ==, TB_APP_OK);
    TB_TEST_EXPECT_POINTER(tb_app_jobs(app), ==, mine);
    TB_TEST_EXPECT_INT(tb_app_close(app, NULL), ==, 0);
    /* Still the caller's, and still running. */
    TB_TEST_EXPECT_UINT(tb_jobs_worker_count(mine), ==, 1);

    desc.jobs = NULL;
    desc.no_jobs = true;
    TB_TEST_REQUIRE_UINT(tb_app_open(&desc, &app, NULL), ==, TB_APP_OK);
    TB_TEST_EXPECT_POINTER(tb_app_jobs(app), ==, NULL);
    TB_TEST_EXPECT_INT(tb_app_close(app, NULL), ==, 0);

    if (!has_windowing())
    {
        tb_jobs_destroy(mine);
        return;
    }
    open_window_case(&made);
    desc = window_desc(&made, &record);
    desc.jobs = mine;
    TB_TEST_REQUIRE_UINT(tb_app_open(&desc, &app, NULL), ==, TB_APP_OK);
    TB_TEST_EXPECT_POINTER(tb_app_jobs(app), ==, mine);
    while (tb_app_step(app))
    {
    }
    TB_TEST_EXPECT_INT(tb_app_close(app, NULL), ==, 0);
    expect_the_rest(&record);
    tb_jobs_destroy(mine);
    close_window_case(&made);
}

/* ---------------------------------------------------------------------------
 * The renderer follows its setting.
 * ------------------------------------------------------------------------- */

/* A backend this platform does not build: one the renderer cannot be
 * switched to. */
static tb_rhi_backend a_backend_not_built(void)
{
    for (size_t backend = TB_RHI_BACKEND_D3D12; backend < TB_RHI_BACKEND_SOFTWARE; backend++)
    {
        if (!tb_rhi_backend_implemented((tb_rhi_backend)backend))
        {
            return (tb_rhi_backend)backend;
        }
    }
    return TB_RHI_BACKEND_AUTOMATIC;
}

/* When `graphics.renderer` comes to name another backend while the
 * application runs, the runner switches the renderer to it. One it cannot
 * switch to is reported with the reason, the run goes on with the backend
 * it had, and the setting says so again. A description that turns the
 * following off is left alone, and so is its setting. */
TB_TEST(app_service, the_renderer_follows_its_setting_and_says_when_it_cannot)
{
    window_case made = {0};
    hatch refused = {.renderer_at = 2};
    hatch left = {.renderer_at = 2};
    const tb_rhi_backend absent = a_backend_not_built();

    require_windowing();
    if (absent == TB_RHI_BACKEND_AUTOMATIC)
    {
        TB_TEST_SKIP("every backend is built here");
    }
    open_window_case(&made);
    refused.renderer = (size_t)absent;
    left.renderer = (size_t)absent;
    tb_app_desc desc = window_desc(&made, &refused);
    TB_TEST_EXPECT_INT(tb_app_run(&desc, NULL), ==, 0);
    TB_TEST_EXPECT_INT(refused.reports, ==, 1);
    TB_TEST_EXPECT_UINT(refused.last_report.result, ==, TB_APP_SWITCH_REFUSED);
    /* A failure the run goes on from: its status is success. */
    TB_TEST_EXPECT_INT(refused.last_report.status, ==, 0);
    TB_TEST_EXPECT(tb_str_find(refused.last_report.message, 0, TB_STR_END,
                               tb_rhi_backend_name(absent)) != TB_STR_NOT_FOUND);
    TB_TEST_EXPECT_UINT(refused.last, ==, TB_RHI_BACKEND_NULL);
    TB_TEST_EXPECT_UINT(tb_setting_choice(made.engine.graphics.renderer), ==,
                        (size_t)TB_RHI_BACKEND_NULL);
    TB_TEST_EXPECT_INT(refused.frames, ==, FRAMES);
    TB_TEST_EXPECT_INT(refused.draws, ==, FRAMES);

    desc.callbacks.user = &left;
    desc.no_renderer_switch = true;
    desc.device_preset = true; /* the null device has none to begin with */
    TB_TEST_EXPECT_INT(tb_app_run(&desc, NULL), ==, 0);
    TB_TEST_EXPECT_INT(left.reports, ==, 0);
    TB_TEST_EXPECT_UINT(left.last, ==, TB_RHI_BACKEND_NULL);
    TB_TEST_EXPECT_UINT(tb_setting_choice(made.engine.graphics.renderer), ==, (size_t)absent);
    TB_TEST_EXPECT_INT(left.frames, ==, FRAMES);
    close_window_case(&made);
}

/* A backend this platform builds and can present with: the one a switch
 * goes to. Direct3D 11 runs on Windows' software adapter where there is no
 * GPU; the others need a driver. */
static tb_rhi_backend a_backend_that_presents(void)
{
    static const tb_rhi_backend candidates[] = {TB_RHI_BACKEND_D3D11, TB_RHI_BACKEND_OPENGL,
                                                TB_RHI_BACKEND_VULKAN, TB_RHI_BACKEND_METAL,
                                                TB_RHI_BACKEND_D3D12};

    for (size_t index = 0; index < TB_TEST_COUNT_OF(candidates); index++)
    {
        if (tb_rhi_backend_implemented(candidates[index]))
        {
            return candidates[index];
        }
    }
    return TB_RHI_BACKEND_AUTOMATIC;
}

/* An application that began on the null renderer is switched, while it
 * runs, to a backend the platform builds, by the setting alone: the frames
 * after are drawn by that backend, the GUI and the application's handles
 * with them, and nothing is reported. A machine that cannot make that
 * backend, as one with no driver for it, refuses the switch as any other
 * is refused. Either way the setting names the backend that draws, and
 * every frame is drawn. */
TB_TEST(app_service, the_renderer_is_switched_while_running_by_its_setting_alone)
{
    window_case made = {0};
    hatch record = {.renderer_at = 2};
    const tb_rhi_backend wanted = a_backend_that_presents();

    require_windowing();
    if (wanted == TB_RHI_BACKEND_AUTOMATIC)
    {
        TB_TEST_SKIP("no backend that presents is built here");
    }
    open_window_case(&made);
    record.renderer = (size_t)wanted;
    const tb_app_desc desc = window_desc(&made, &record);
    TB_TEST_EXPECT_INT(tb_app_run(&desc, NULL), ==, 0);
    TB_TEST_CONTEXT("%s", record.last_report.message);
    TB_TEST_EXPECT_INT(record.frames, ==, FRAMES);
    TB_TEST_EXPECT_INT(record.draws, ==, FRAMES);
    TB_TEST_EXPECT_UINT(tb_setting_choice(made.engine.graphics.renderer), ==, (size_t)record.last);
    if (record.last == wanted)
    {
        TB_TEST_EXPECT_INT(record.reports, ==, 0);
        TB_TEST_EXPECT(!record.has_gui || record.gui_updates == FRAMES);
    }
    else
    {
        TB_TEST_EXPECT_UINT(record.last, ==, TB_RHI_BACKEND_NULL);
        TB_TEST_EXPECT_INT(record.reports, ==, 1);
        TB_TEST_EXPECT_UINT(record.last_report.result, ==, TB_APP_SWITCH_REFUSED);
    }
    close_window_case(&made);
}

/* ---------------------------------------------------------------------------
 * Failure is a result.
 * ------------------------------------------------------------------------- */

static bool refuse_start(tb_app *app, void *user)
{
    (void)app;
    (void)user;
    return false;
}

/* What could not be opened is a result with a message and the status to
 * exit with, given to the caller and to the application's `report`; and
 * nothing is left open. */
TB_TEST(app_report, a_failure_to_open_is_a_result_a_message_and_a_status)
{
    hatch record = {0};
    tb_app *app = (tb_app *)&record;
    tb_app_report report = TB_ZERO;
    tb_app_profile driverless = *tb_app_profile_console();
    tb_app_profile mismatched = *tb_app_profile_console();
    tb_app_desc desc = {.name = "tb_app_hatch_test",
                        .profile = tb_app_profile_mobile(),
                        .callbacks = {.report = on_report, .user = &record}};

    /* A stub. */
    TB_TEST_EXPECT_UINT(tb_app_open(&desc, &app, &report), ==, TB_APP_NOT_IMPLEMENTED);
    TB_TEST_EXPECT_POINTER(app, ==, NULL);
    TB_TEST_EXPECT_UINT(report.result, ==, TB_APP_NOT_IMPLEMENTED);
    TB_TEST_EXPECT_INT(report.status, ==, TB_APP_EXIT_NOT_IMPLEMENTED);
    TB_TEST_EXPECT(tb_str_find(report.message, 0, TB_STR_END, "\"mobile\" profile") !=
                   TB_STR_NOT_FOUND);
    TB_TEST_EXPECT(tb_str_find(report.message, 0, TB_STR_END, "tb_app_open") != TB_STR_NOT_FOUND);
    TB_TEST_EXPECT_INT(record.reports, ==, 1);
    TB_TEST_EXPECT_UINT(record.last_report.result, ==, TB_APP_NOT_IMPLEMENTED);
    /* The run says the same, and returns the status. */
    report = TB_LITERAL(tb_app_report) TB_ZERO;
    TB_TEST_EXPECT_INT(tb_app_run(&desc, &report), ==, TB_APP_EXIT_NOT_IMPLEMENTED);
    TB_TEST_EXPECT_UINT(report.result, ==, TB_APP_NOT_IMPLEMENTED);

    /* A start that refuses. */
    desc.profile = tb_app_profile_console();
    desc.callbacks.start = refuse_start;
    TB_TEST_EXPECT_UINT(tb_app_open(&desc, &app, &report), ==, TB_APP_START_REFUSED);
    TB_TEST_EXPECT_POINTER(app, ==, NULL);
    TB_TEST_EXPECT_INT(report.status, ==, 1);
    TB_TEST_EXPECT_INT(tb_app_run(&desc, &report), ==, 1);
    TB_TEST_EXPECT_UINT(report.result, ==, TB_APP_START_REFUSED);

    /* A profile made from nothing, which names nothing to run its front,
     * is told what to set; and one whose driver is of another front. */
    desc.callbacks.start = NULL;
    driverless.driver = NULL;
    desc.profile = &driverless;
    TB_TEST_EXPECT_UINT(tb_app_open(&desc, &app, &report), ==, TB_APP_INVALID);
    TB_TEST_EXPECT(tb_str_find(report.message, 0, TB_STR_END, "tb_app_front_none()") !=
                   TB_STR_NOT_FOUND);
    mismatched.driver = tb_app_front_terminal();
    desc.profile = &mismatched;
    TB_TEST_EXPECT_UINT(tb_app_open(&desc, &app, &report), ==, TB_APP_INVALID);
    TB_TEST_EXPECT_INT(report.status, ==, 1);

    /* A run that succeeds reports nothing. */
    desc.profile = tb_app_profile_console();
    report = TB_LITERAL(tb_app_report){.result = TB_APP_NO_WINDOW};
    TB_TEST_EXPECT_INT(tb_app_run(&desc, &report), ==, 0);
    TB_TEST_EXPECT_UINT(report.result, ==, TB_APP_OK);
    TB_TEST_EXPECT_STRING(report.message, ==, "");
}

/* Every result has a name, and what is no result is named so. */
TB_TEST(app_report, every_result_has_a_name)
{
    static const struct
    {
        tb_app_result result;
        const char *name;
    } names[] = {{TB_APP_OK, "ok"},
                 {TB_APP_INVALID, "invalid argument"},
                 {TB_APP_NOT_IMPLEMENTED, "not implemented"},
                 {TB_APP_NO_WINDOW, "no window"},
                 {TB_APP_NO_RENDERER, "no renderer"},
                 {TB_APP_NO_TERMINAL, "no terminal"},
                 {TB_APP_NO_SOUND, "no sound"},
                 {TB_APP_START_REFUSED, "start refused"},
                 {TB_APP_DEVICE_LOST, "graphics device lost"},
                 {TB_APP_TERMINAL_FAILED, "terminal failed"},
                 {TB_APP_SWITCH_REFUSED, "renderer switch refused"},
                 {TB_APP_NO_SHUTDOWN, "no shutdown requests"},
                 {TB_APP_NO_SAVES, "no saved games"}};

    for (size_t index = 0; index < TB_TEST_COUNT_OF(names); index++)
    {
        TB_TEST_EXPECT_STRING(tb_app_result_name(names[index].result), ==, names[index].name);
    }
    TB_TEST_EXPECT_STRING(tb_app_result_name((tb_app_result)99), ==, "unknown result");
}

/* Each front has what runs it, and each of the engine's profiles names the
 * one of its front. */
TB_TEST(app_report, every_profile_names_what_runs_its_front)
{
    TB_TEST_EXPECT_POINTER(tb_app_profile_desktop()->driver, ==, tb_app_front_window());
    TB_TEST_EXPECT_POINTER(tb_app_profile_game()->driver, ==, tb_app_front_window());
    TB_TEST_EXPECT_POINTER(tb_app_profile_web()->driver, ==, tb_app_front_window());
    TB_TEST_EXPECT_POINTER(tb_app_profile_mobile()->driver, ==, tb_app_front_window());
    TB_TEST_EXPECT_POINTER(tb_app_profile_console()->driver, ==, tb_app_front_none());
    TB_TEST_EXPECT_POINTER(tb_app_profile_console_gui()->driver, ==, tb_app_front_terminal());
    TB_TEST_EXPECT(tb_app_front_window() != tb_app_front_terminal());
    TB_TEST_EXPECT(tb_app_front_window() != tb_app_front_none());
}

/* ---------------------------------------------------------------------------
 * The command line.
 * ------------------------------------------------------------------------- */

/* A window's application takes its settings from the command line, as a
 * player gives them: `--NAME=VALUE` for any setting, and `--renderer` and
 * `--frames` for two of them. What names no setting is the application's
 * own. A value its setting refuses fails the open, naming the argument. A
 * description turns it off. */
TB_TEST(app_service, the_command_line_sets_settings_as_a_player_gives_them)
{
    window_case made = {0};
    hatch record = {0};
    hatch refused = {0};
    hatch ignored = {0};
    char program[] = "tb_app_hatch_test";
    char renderer[] = "--renderer=null";
    char frames[] = "--frames=3";
    char scale[] = "--interface.scale=1.5";
    char own[] = "--level=3";
    char flag[] = "--verbose";
    char file[] = "notes.txt";
    char *values[] = {program, renderer, frames, scale, own, flag, file};
    char wrong[] = "--renderer=vector";
    char *wrong_values[] = {program, wrong};
    tb_app_report report = TB_ZERO;

    require_windowing();
    open_window_case(&made);
    tb_app_desc desc = window_desc(&made, &record);
    desc.renderer = NULL;
    desc.frames = 0;
    desc.argument_count = (int)TB_TEST_COUNT_OF(values);
    desc.arguments = values;
    TB_TEST_EXPECT_INT(tb_app_run(&desc, NULL), ==, 0);
    TB_TEST_EXPECT_INT(record.frames, ==, 3);
    TB_TEST_EXPECT_UINT(record.last, ==, TB_RHI_BACKEND_NULL);
    TB_TEST_EXPECT_FLOAT_NEAR(tb_setting_number(made.engine.user_interface.scale), 1.5, 1e-9);
    TB_TEST_EXPECT(
        tb_setting_has_layer(made.engine.graphics.renderer, TB_SETTING_LAYER_COMMAND_LINE));
    TB_TEST_EXPECT_INT(record.reports, ==, 0);

    /* A renderer that is no choice of the setting's. */
    desc.callbacks.user = &refused;
    desc.argument_count = (int)TB_TEST_COUNT_OF(wrong_values);
    desc.arguments = wrong_values;
    TB_TEST_EXPECT_INT(tb_app_run(&desc, &report), ==, 1);
    TB_TEST_EXPECT_UINT(report.result, ==, TB_APP_INVALID);
    TB_TEST_EXPECT(tb_str_find(report.message, 0, TB_STR_END, "--renderer=vector") !=
                   TB_STR_NOT_FOUND);
    TB_TEST_EXPECT_INT(refused.starts, ==, 0);
    TB_TEST_EXPECT_INT(refused.reports, ==, 1);

    /* Told to leave the arguments alone, it does: the same arguments are
     * not read, and the description's own renderer and frames stand. */
    desc.callbacks.user = &ignored;
    desc.no_arguments = true;
    desc.renderer = "null";
    desc.frames = 2;
    TB_TEST_EXPECT_INT(tb_app_run(&desc, NULL), ==, 0);
    TB_TEST_EXPECT_INT(ignored.frames, ==, 2);
    TB_TEST_EXPECT_INT(ignored.reports, ==, 0);

    /* The description's own renderer is refused as an argument is. */
    desc.renderer = "vector";
    TB_TEST_EXPECT_INT(tb_app_run(&desc, &report), ==, 1);
    TB_TEST_EXPECT_UINT(report.result, ==, TB_APP_INVALID);
    TB_TEST_EXPECT(tb_str_find(report.message, 0, TB_STR_END, "vector") != TB_STR_NOT_FOUND);
    TB_TEST_EXPECT_INT(ignored.reports, ==, 1);
    close_window_case(&made);
}
