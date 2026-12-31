/* Applications: the profiles and their registry, which are plain data; and
 * the runner, on each front. A console program is its main. A console GUI
 * runs on a virtual terminal, fed keys. A window runs for a few frames on
 * the null renderer, wherever there is windowing: its GUI built, its
 * callbacks called in their order, a stub simulated, and the look set. */
#include "badger/app.h"
#include "badger/fmt.h"
#include "badger/str.h"

#include "badger/test.h"

#include <string.h>

/* Whether a sentence holds some words. */
static bool mentions(const char *sentence, const char *words)
{
    return tb_str_find(sentence, 0, TB_STR_END, words) != TB_STR_NOT_FOUND;
}

/* ---------------------------------------------------------------------------
 * Profiles.
 * ------------------------------------------------------------------------- */

/* The registry holds the engine's six, in the order of the documentation's
 * table, and finds each by its name. */
TB_TEST(app_profile, the_registry_holds_the_engines_six)
{
    static const char *const names[] = {"desktop", "game",    "web",
                                        "mobile",  "console", "console_gui"};
    tb_app_profiles *const profiles = tb_app_profiles_create();

    TB_TEST_REQUIRE_UINT(tb_app_profiles_count(profiles), ==, TB_TEST_COUNT_OF(names));
    for (size_t index = 0; index < TB_TEST_COUNT_OF(names); index++)
    {
        const tb_app_profile *const profile = tb_app_profiles_at(profiles, index);
        TB_TEST_REQUIRE_POINTER(profile, !=, NULL);
        TB_TEST_EXPECT_STRING(profile->name, ==, names[index]);
        TB_TEST_EXPECT_POINTER(tb_app_profiles_find(profiles, names[index]), ==, profile);
        TB_TEST_EXPECT(profile->title != NULL && profile->summary != NULL);
        TB_TEST_EXPECT_UINT(profile->version, ==, 1);
    }
    TB_TEST_EXPECT_POINTER(tb_app_profiles_at(profiles, TB_TEST_COUNT_OF(names)), ==, NULL);
    TB_TEST_EXPECT_POINTER(tb_app_profiles_find(profiles, "kiosk"), ==, NULL);
    TB_TEST_EXPECT_POINTER(tb_app_profiles_find(profiles, "desktop"), ==, tb_app_profile_desktop());
    TB_TEST_EXPECT_POINTER(tb_app_profiles_find(profiles, "console_gui"), ==,
                           tb_app_profile_console_gui());
    tb_app_profiles_destroy(profiles);
    tb_app_profiles_destroy(NULL);
}

/* A project adds a profile of its own, a copy of the engine's with what
 * differs; a name is registered once; and what was added is removed. */
TB_TEST(app_profile, a_registry_takes_a_profile_of_a_projects_own_once)
{
    tb_app_profiles *const profiles = tb_app_profiles_create();
    tb_app_profile kiosk = *tb_app_profile_game();
    const size_t before = tb_app_profiles_count(profiles);

    kiosk.name = "kiosk";
    kiosk.policy.design_width = 1080;
    kiosk.policy.design_height = 1920;
    TB_TEST_EXPECT(tb_app_profiles_add(profiles, &kiosk));
    TB_TEST_EXPECT(!tb_app_profiles_add(profiles, &kiosk));
    TB_TEST_EXPECT(!tb_app_profiles_add(profiles, tb_app_profile_desktop()));
    TB_TEST_EXPECT_UINT(tb_app_profiles_count(profiles), ==, before + 1);
    TB_TEST_EXPECT_POINTER(tb_app_profiles_find(profiles, "kiosk"), ==, &kiosk);
    TB_TEST_EXPECT_POINTER(tb_app_profiles_at(profiles, before), ==, &kiosk);
    /* Removing one from the middle keeps the order of the rest. */
    TB_TEST_EXPECT(tb_app_profiles_remove(profiles, "game"));
    TB_TEST_EXPECT(!tb_app_profiles_remove(profiles, "game"));
    TB_TEST_EXPECT_STRING(tb_app_profiles_at(profiles, 0)->name, ==, "desktop");
    TB_TEST_EXPECT_STRING(tb_app_profiles_at(profiles, 1)->name, ==, "web");
    TB_TEST_EXPECT(tb_app_profiles_remove(profiles, "kiosk"));
    TB_TEST_EXPECT_UINT(tb_app_profiles_count(profiles), ==, before - 1);
    tb_app_profiles_destroy(profiles);
}

/* Each profile's defaults are those of its kind of program: a tool's
 * window in logical pixels, a game's whole display at a design of 1080p, a
 * phone's portrait design held to portrait, and no window for a console. */
TB_TEST(app_profile, each_profile_has_the_defaults_of_its_kind)
{
    const tb_app_profile *const desktop = tb_app_profile_desktop();
    const tb_app_profile *const game = tb_app_profile_game();
    const tb_app_profile *const web = tb_app_profile_web();
    const tb_app_profile *const mobile = tb_app_profile_mobile();
    const tb_app_profile *const console = tb_app_profile_console();
    const tb_app_profile *const console_gui = tb_app_profile_console_gui();

    TB_TEST_EXPECT_UINT(desktop->front, ==, TB_APP_FRONT_WINDOW);
    TB_TEST_EXPECT_UINT(desktop->host, ==, TB_APP_HOST_DESKTOP);
    TB_TEST_EXPECT_UINT(desktop->window_mode, ==, TB_WINDOW_MODE_WINDOWED);
    TB_TEST_EXPECT_UINT(desktop->policy.design_width, ==, 0);
    TB_TEST_EXPECT_UINT(desktop->policy.design_height, ==, 0);
    TB_TEST_EXPECT_UINT(desktop->input, ==, TB_APP_INPUT_POINTER);
    TB_TEST_EXPECT_UINT(desktop->appearance, ==, TB_GUI_APPEARANCE_DARK);
    TB_TEST_EXPECT_STRING(desktop->look, ==, TB_GUI_DEFAULT_LOOK);

    TB_TEST_EXPECT_UINT(game->front, ==, TB_APP_FRONT_WINDOW);
    TB_TEST_EXPECT_UINT(game->window_mode, ==, TB_WINDOW_MODE_BORDERLESS);
    TB_TEST_EXPECT_UINT(game->policy.design_width, ==, 1920);
    TB_TEST_EXPECT_UINT(game->policy.design_height, ==, 1080);
    TB_TEST_EXPECT_UINT(game->policy.aspect, ==, TB_VIEWPORT_ASPECT_EXPAND);
    TB_TEST_EXPECT_UINT(game->input, ==, TB_APP_INPUT_FOCUS);
    TB_TEST_EXPECT_UINT(game->appearance, ==, TB_GUI_APPEARANCE_DARK);

    TB_TEST_EXPECT_UINT(web->host, ==, TB_APP_HOST_BROWSER);
    TB_TEST_EXPECT_UINT(web->policy.design_width, ==, 1280);
    TB_TEST_EXPECT_UINT(web->policy.design_height, ==, 720);
    TB_TEST_EXPECT_UINT(web->policy.aspect, ==, TB_VIEWPORT_ASPECT_EXPAND);

    TB_TEST_EXPECT_UINT(mobile->host, ==, TB_APP_HOST_MOBILE);
    TB_TEST_EXPECT_UINT(mobile->window_mode, ==, TB_WINDOW_MODE_FULLSCREEN);
    /* In points, as a phone's layouts are made, not in its pixels. */
    TB_TEST_EXPECT_UINT(mobile->policy.design_width, ==, 390);
    TB_TEST_EXPECT_UINT(mobile->policy.design_height, ==, 844);
    TB_TEST_EXPECT_UINT(mobile->policy.aspect, ==, TB_VIEWPORT_ASPECT_KEEP_WIDTH);
    TB_TEST_EXPECT_UINT(mobile->orientations, ==, TB_ORIENTATION_PORTRAIT);
    TB_TEST_EXPECT_UINT(mobile->input, ==, TB_APP_INPUT_TOUCH);

    TB_TEST_EXPECT_UINT(console->front, ==, TB_APP_FRONT_NONE);
    TB_TEST_EXPECT_UINT(console_gui->front, ==, TB_APP_FRONT_TERMINAL);
    TB_TEST_EXPECT_UINT(console_gui->input, ==, TB_APP_INPUT_KEYS);
    TB_TEST_EXPECT_STRING(tb_app_front_name(TB_APP_FRONT_NONE), ==, "none");
    TB_TEST_EXPECT_STRING(tb_app_front_name(TB_APP_FRONT_WINDOW), ==, "window");
    TB_TEST_EXPECT_STRING(tb_app_front_name(TB_APP_FRONT_TERMINAL), ==, "terminal");
    TB_TEST_EXPECT_STRING(tb_app_front_name(TB_APP_FRONT_COUNT), ==, "unknown");
}

/* A phone's design turns to a landscape frame only where the application
 * permits landscape: the profile's policy with the display policy's
 * primitive, which is what the runner does each frame. */
TB_TEST(app_profile, a_phones_design_turns_only_where_it_is_permitted)
{
    const tb_app_profile *const mobile = tb_app_profile_mobile();
    const tb_viewport_policy held =
        tb_viewport_policy_oriented(&mobile->policy, mobile->orientations, 2400, 1080);
    const tb_viewport_policy turned =
        tb_viewport_policy_oriented(&mobile->policy, TB_ORIENTATION_ANY, 2400, 1080);
    const tb_viewport_policy upright =
        tb_viewport_policy_oriented(&mobile->policy, TB_ORIENTATION_ANY, 1080, 2400);

    TB_TEST_EXPECT_UINT(held.design_width, ==, 390);
    TB_TEST_EXPECT_UINT(held.design_height, ==, 844);
    TB_TEST_EXPECT_UINT(turned.design_width, ==, 844);
    TB_TEST_EXPECT_UINT(turned.design_height, ==, 390);
    TB_TEST_EXPECT_UINT(upright.design_width, ==, 390);
    TB_TEST_EXPECT_UINT(upright.design_height, ==, 844);
}

/* A profile of a desktop runs here; one of a browser or of a phone is a
 * stub, and says so in a sentence that names it and what to do instead. */
TB_TEST(app_profile, a_stub_says_that_nothing_runs_it_yet)
{
    char why[256] = "untouched";

    TB_TEST_EXPECT_UINT(tb_app_profile_status(tb_app_profile_desktop(), why, sizeof(why)), ==,
                        TB_APP_PROFILE_IMPLEMENTED);
    TB_TEST_EXPECT_STRING(why, ==, "");
    TB_TEST_EXPECT_UINT(tb_app_profile_status(tb_app_profile_game(), NULL, 0), ==,
                        TB_APP_PROFILE_IMPLEMENTED);
    TB_TEST_EXPECT_UINT(tb_app_profile_status(tb_app_profile_console(), NULL, 0), ==,
                        TB_APP_PROFILE_IMPLEMENTED);
    TB_TEST_EXPECT_UINT(tb_app_profile_status(tb_app_profile_console_gui(), NULL, 0), ==,
                        TB_APP_PROFILE_IMPLEMENTED);
    TB_TEST_EXPECT_UINT(tb_app_profile_status(tb_app_profile_web(), why, sizeof(why)), ==,
                        TB_APP_PROFILE_NOT_IMPLEMENTED);
    TB_TEST_EXPECT(mentions(why, "\"web\""));
    TB_TEST_EXPECT(mentions(why, "not implemented"));
    TB_TEST_EXPECT(mentions(why, "browser"));
    TB_TEST_EXPECT(mentions(why, "simulate"));
    TB_TEST_EXPECT_UINT(tb_app_profile_status(tb_app_profile_mobile(), why, sizeof(why)), ==,
                        TB_APP_PROFILE_NOT_IMPLEMENTED);
    TB_TEST_EXPECT(mentions(why, "\"mobile\""));
    TB_TEST_EXPECT(mentions(why, "mobile device"));
    TB_TEST_EXPECT_UINT(tb_app_profile_status(tb_app_profile_mobile(), NULL, 0), ==,
                        TB_APP_PROFILE_NOT_IMPLEMENTED);
}

/* ---------------------------------------------------------------------------
 * What a run's callbacks record.
 * ------------------------------------------------------------------------- */

typedef struct app_record
{
    int starts;
    int ticks;
    int frames;
    int draws;
    int events;
    int stops;
    int mains;
    bool refuse;               /* start returns false */
    int quit_at;               /* the frame that quits; 0 for none */
    int quit_status;           /* what it quits with */
    int close_from;            /* the frame from which the window is asked to close; 0 for never */
    int refusals;              /* how many times closing is refused */
    int closings;              /* how many times closing was asked */
    int escape_at;             /* the frame in which Escape is pressed; 0 for never */
    bool complete;             /* every accessor of the front gave something */
    bool nothing_else;         /* the accessors of the other fronts gave nothing */
    bool has_gui;              /* the build carries fonts, so the runner made a GUI */
    bool look_followed;        /* the GUI was drawn by the look the profile names */
    bool look_changed;         /* tb_app_set_look() and the toggle did as they say */
    tb_viewport_policy policy; /* the renderer's, in the last frame */
    tb_window_state window;    /* the window's, in the first frame */
    int count;                 /* main's arguments */
    char first[32];            /* main's first argument */
    char keys[32];             /* the characters a terminal gave */
    size_t key_count;
    int resizes;
    tb_terminal_size resized; /* the screen's size when a resize was given */
    int terminal_draws;
} app_record;

/* ---------------------------------------------------------------------------
 * A stub, and a console program.
 * ------------------------------------------------------------------------- */

static bool record_start(tb_app *app, void *user)
{
    app_record *const record = (app_record *)user;

    (void)app;
    record->starts++;
    return !record->refuse;
}

static void record_stop(tb_app *app, void *user)
{
    app_record *const record = (app_record *)user;

    (void)app;
    record->stops++;
}

/* A profile nothing runs is refused before anything is opened or called. */
TB_TEST(app_run, a_stub_is_refused_and_nothing_of_it_is_called)
{
    app_record record = {0};
    const tb_app_desc desc = {
        .name = "tb_app_test",
        .profile = tb_app_profile_mobile(),
        .callbacks = {.start = record_start, .stop = record_stop, .user = &record}};
    tb_app_desc web = desc;

    web.profile = tb_app_profile_web();
    TB_TEST_EXPECT_INT(tb_app_run(&desc, NULL), ==, TB_APP_EXIT_NOT_IMPLEMENTED);
    TB_TEST_EXPECT_INT(tb_app_run(&web, NULL), ==, TB_APP_EXIT_NOT_IMPLEMENTED);
    TB_TEST_EXPECT_INT(record.starts, ==, 0);
    TB_TEST_EXPECT_INT(record.stops, ==, 0);
}

static int record_main(tb_app *app, int count, char **values, void *user)
{
    app_record *const record = (app_record *)user;

    record->mains++;
    record->count = count;
    if (count > 0)
    {
        (void)tb_fmt_buffer(record->first, sizeof(record->first), "%s", values[0]);
    }
    record->complete = tb_str_equal(tb_app_profile_of(app)->name, "console") &&
                       tb_str_equal(tb_app_name(app), "tb_app_test");
    record->nothing_else = tb_app_window(app) == NULL && tb_app_window_system(app) == NULL &&
                           tb_app_renderer(app) == NULL && tb_app_gui(app) == NULL &&
                           tb_app_loop(app) == NULL && tb_app_settings(app) == NULL &&
                           tb_app_engine_settings(app) == NULL && tb_app_fonts(app) == NULL &&
                           tb_app_terminal(app) == NULL && tb_app_screen(app) == NULL;
    return 7;
}

/* A console program is its main: given the arguments, and its return the
 * run's. It has no window, no terminal, and nothing else opened for it. */
TB_TEST(app_run, a_console_program_is_its_main)
{
    app_record record = {0};
    char first[] = "--verbose";
    char second[] = "input.txt";
    char *values[] = {first, second};
    const tb_app_desc desc = {.name = "tb_app_test",
                              .profile = tb_app_profile_console(),
                              .callbacks = {.main = record_main, .user = &record},
                              .argument_count = 2,
                              .arguments = values};
    const tb_app_desc silent = {.name = "tb_app_test", .profile = tb_app_profile_console()};

    TB_TEST_EXPECT_INT(tb_app_run(&desc, NULL), ==, 7);
    TB_TEST_EXPECT_INT(record.mains, ==, 1);
    TB_TEST_EXPECT_INT(record.count, ==, 2);
    TB_TEST_EXPECT_STRING(record.first, ==, "--verbose");
    TB_TEST_EXPECT(record.complete);
    TB_TEST_EXPECT(record.nothing_else);
    /* A console program without a main does nothing, and succeeds. */
    TB_TEST_EXPECT_INT(tb_app_run(&silent, NULL), ==, 0);
}

/* Asked for alone, the version is said and nothing of the application is run. An
 * application with none is given the argument as any other. */
TB_TEST(app_run, a_version_is_answered_without_running)
{
    app_record record = {0};
    char program[] = "tb_app_test";
    char argument[] = "--version";
    char *values[] = {program, argument};
    tb_app_report report = TB_ZERO;
    tb_app_desc desc = {.name = "tb_app_test",
                        .version = "1.2.0",
                        .profile = tb_app_profile_console(),
                        .callbacks = {.main = record_main, .user = &record},
                        .argument_count = 2,
                        .arguments = values};

    TB_TEST_EXPECT_INT(tb_app_run(&desc, &report), ==, 0);
    TB_TEST_EXPECT_INT(report.result, ==, TB_APP_OK);
    TB_TEST_EXPECT_INT(record.mains, ==, 0);
    desc.version = NULL;
    TB_TEST_EXPECT_INT(tb_app_run(&desc, NULL), ==, 7);
    TB_TEST_EXPECT_INT(record.mains, ==, 1);
}

/* ---------------------------------------------------------------------------
 * A console GUI, on a virtual terminal.
 * ------------------------------------------------------------------------- */

static bool terminal_start(tb_app *app, void *user)
{
    app_record *const record = (app_record *)user;

    record->starts++;
    record->complete = tb_app_terminal(app) != NULL && tb_app_screen(app) != NULL &&
                       tb_terminal_is_raw(tb_app_terminal(app)) &&
                       tb_str_equal(tb_app_profile_of(app)->name, "console_gui");
    record->nothing_else = tb_app_window(app) == NULL && tb_app_renderer(app) == NULL &&
                           tb_app_gui(app) == NULL && tb_app_loop(app) == NULL;
    return !record->refuse;
}

static void terminal_on_event(tb_app *app, const tb_terminal_event *event, void *user)
{
    app_record *const record = (app_record *)user;

    record->events++;
    if (event->type == TB_TERMINAL_EVENT_RESIZE)
    {
        record->resizes++;
        /* The runner has given the screen its new size already. */
        tb_screen_size_of(tb_app_screen(app), &record->resized);
        return;
    }
    if (event->type != TB_TERMINAL_EVENT_KEY || event->key != TB_TERMINAL_KEY_CHARACTER)
    {
        return;
    }
    if (record->key_count + 1 < sizeof(record->keys))
    {
        record->keys[record->key_count] = event->text[0];
        record->key_count++;
    }
    if (event->text[0] == 'q')
    {
        tb_app_quit(app, 5);
    }
}

static void terminal_on_draw(tb_app *app, tb_screen *screen, void *user)
{
    app_record *const record = (app_record *)user;
    const tb_screen_window whole = tb_screen_window_of(screen);

    TB_TEST_EXPECT_POINTER(screen, ==, tb_app_screen(app));
    record->terminal_draws++;
    (void)tb_screen_put_text(&whole, 0, 0, NULL, "hello", 5);
}

static tb_terminal *open_virtual_terminal(void)
{
    const tb_terminal_virtual_options options = {TB_TERMINAL_OPTIONS_INIT, 40, 10};
    tb_terminal *terminal = NULL;

    tb_terminal_open_virtual(&options, &terminal);
    return terminal;
}

/* Whether a terminal's output holds some text. */
static bool terminal_wrote(const tb_terminal *terminal, const char *text)
{
    size_t length = 0;
    const char *const output = tb_terminal_output(terminal, &length);
    const size_t wanted = tb_str_length(text);

    for (size_t at = 0; output != NULL && at + wanted <= length; at++)
    {
        if (memcmp(output + at, text, wanted) == 0)
        {
            return true;
        }
    }
    return false;
}

/* The runner makes the terminal raw, opens its screen, draws, then gives
 * each key to the application and draws again, until the application
 * quits; and puts the terminal back as it was. */
TB_TEST(app_run, a_console_gui_draws_reads_its_keys_and_puts_the_terminal_back)
{
    app_record record = {0};
    tb_terminal *const terminal = open_virtual_terminal();
    const tb_app_desc desc = {.name = "tb_app_test",
                              .profile = tb_app_profile_console_gui(),
                              .callbacks = {.start = terminal_start,
                                            .terminal_event = terminal_on_event,
                                            .terminal_draw = terminal_on_draw,
                                            .stop = record_stop,
                                            .user = &record},
                              .terminal = terminal};

    /* Two keys, an arrow, and the key that quits; the one after is never read. */
    tb_terminal_feed(terminal, "ab\x1b[Bqz", 7);
    TB_TEST_EXPECT_INT(tb_app_run(&desc, NULL), ==, 5);
    TB_TEST_EXPECT_INT(record.starts, ==, 1);
    TB_TEST_EXPECT_INT(record.stops, ==, 1);
    TB_TEST_EXPECT(record.complete);
    TB_TEST_EXPECT(record.nothing_else);
    TB_TEST_EXPECT_INT(record.events, ==, 4);
    TB_TEST_EXPECT_STRING(record.keys, ==, "abq");
    /* Drawn before the first event, and after each event but the last. */
    TB_TEST_EXPECT_INT(record.terminal_draws, ==, 4);
    TB_TEST_EXPECT(terminal_wrote(terminal, "hello"));
    /* The terminal is the caller's, left open and cooked as it was given. */
    TB_TEST_EXPECT(!tb_terminal_is_raw(terminal));
    tb_terminal_close(terminal);
}

/* A terminal that changes its size has its screen resized before the
 * application hears of it; input that ends ends the run, with success. */
TB_TEST(app_run, a_console_gui_follows_the_terminals_size_and_ends_with_its_input)
{
    app_record record = {0};
    tb_terminal *const terminal = open_virtual_terminal();
    const tb_terminal_size larger = {60, 20};
    const tb_app_desc desc = {.name = "tb_app_test",
                              .profile = tb_app_profile_console_gui(),
                              .callbacks = {.terminal_event = terminal_on_event,
                                            .terminal_draw = terminal_on_draw,
                                            .user = &record},
                              .terminal = terminal};

    tb_terminal_resize_virtual(terminal, &larger);
    tb_terminal_feed(terminal, "x", 1);
    tb_terminal_end_input(terminal);
    TB_TEST_EXPECT_INT(tb_app_run(&desc, NULL), ==, 0);
    TB_TEST_EXPECT_INT(record.resizes, ==, 1);
    TB_TEST_EXPECT_UINT(record.resized.columns, ==, 60);
    TB_TEST_EXPECT_UINT(record.resized.rows, ==, 20);
    TB_TEST_EXPECT_STRING(record.keys, ==, "x");
    TB_TEST_EXPECT(!tb_terminal_is_raw(terminal));
    tb_terminal_close(terminal);
}

/* A run of a number of frames draws that many times and reads nothing
 * after the last; a start that refuses fails the run, draws nothing, and
 * still puts the terminal back; a terminal given raw is left raw. */
TB_TEST(app_run, a_console_gui_stops_after_its_frames_and_when_its_start_refuses)
{
    app_record record = {0};
    app_record refused = {.refuse = true};
    tb_terminal *const terminal = open_virtual_terminal();
    tb_app_desc desc = {.name = "tb_app_test",
                        .profile = tb_app_profile_console_gui(),
                        .callbacks = {.start = terminal_start,
                                      .terminal_event = terminal_on_event,
                                      .terminal_draw = terminal_on_draw,
                                      .stop = record_stop,
                                      .user = &record},
                        .frames = 2,
                        .terminal = terminal};

    tb_terminal_feed(terminal, "abc", 3);
    TB_TEST_EXPECT_INT(tb_app_run(&desc, NULL), ==, 0);
    TB_TEST_EXPECT_INT(record.terminal_draws, ==, 2);
    TB_TEST_EXPECT_INT(record.events, ==, 1);
    TB_TEST_EXPECT(!tb_terminal_is_raw(terminal));

    desc.callbacks.user = &refused;
    TB_TEST_EXPECT_INT(tb_app_run(&desc, NULL), ==, 1);
    TB_TEST_EXPECT_INT(refused.starts, ==, 1);
    TB_TEST_EXPECT_INT(refused.stops, ==, 0);
    TB_TEST_EXPECT_INT(refused.terminal_draws, ==, 0);
    TB_TEST_EXPECT(!tb_terminal_is_raw(terminal));

    /* The caller's raw terminal stays raw: the runner undoes only what it
     * did. */
    TB_TEST_REQUIRE_UINT(tb_terminal_enter_raw(terminal, NULL), ==, TB_TERMINAL_OK);
    desc.callbacks.user = &record;
    desc.frames = 1;
    TB_TEST_EXPECT_INT(tb_app_run(&desc, NULL), ==, 0);
    TB_TEST_EXPECT(tb_terminal_is_raw(terminal));
    tb_terminal_close(terminal);
}

/* Without a terminal of the caller's, the runner opens the process's own.
 * A test's streams are seldom one: the run then fails, having called
 * nothing. Where they are, it draws once and gives the terminal back. */
TB_TEST(app_run, a_console_gui_without_a_terminal_fails_and_calls_nothing)
{
    app_record record = {0};
    const tb_app_desc desc = {.name = "tb_app_test",
                              .profile = tb_app_profile_console_gui(),
                              .callbacks = {.start = terminal_start,
                                            .terminal_draw = terminal_on_draw,
                                            .stop = record_stop,
                                            .user = &record},
                              .frames = 1};
    const int status = tb_app_run(&desc, NULL);

    if (status == 0)
    {
        TB_TEST_EXPECT_INT(record.starts, ==, 1);
        TB_TEST_EXPECT_INT(record.terminal_draws, ==, 1);
        TB_TEST_EXPECT_INT(record.stops, ==, 1);
        return;
    }
    TB_TEST_EXPECT_INT(status, ==, 1);
    TB_TEST_EXPECT_INT(record.starts, ==, 0);
    TB_TEST_EXPECT_INT(record.stops, ==, 0);
}

/* ---------------------------------------------------------------------------
 * A window, on the null renderer.
 * ------------------------------------------------------------------------- */

/* The settings a window's run reads: the engine's, on the null renderer. */
typedef struct app_case
{
    tb_settings *settings;
    tb_engine_settings engine;
} app_case;

static void open_case(app_case *made)
{
    made->settings = tb_settings_create();
    tb_engine_settings_add(made->settings, NULL, &made->engine);
    /* A test's window may never have the focus, which would pause it. */
    TB_TEST_REQUIRE_UINT(tb_settings_set(made->settings, TB_SETTING_LAYER_COMMAND_LINE,
                                         "gameplay.pause_when_unfocused", "false", NULL),
                         ==, TB_SETTING_OK);
}

static void close_case(app_case *made)
{
    tb_settings_destroy(made->settings);
}

/* A run that opens a window skips where there is none. */
static void require_windowing(void)
{
    tb_window_system *system = NULL;

    if (tb_window_system_open(NULL, &system, NULL) != TB_WINDOW_OK)
    {
        TB_TEST_SKIP("no windowing here");
    }
    tb_window_system_close(system);
}

/* Build a small GUI, as an application does, and look at what the runner
 * opened. */
static bool window_start(tb_app *app, void *user)
{
    app_record *const record = (app_record *)user;
    tb_gui *const gui = tb_app_gui(app);

    record->starts++;
    record->has_gui = gui != NULL;
    record->complete = tb_app_window(app) != NULL && tb_app_window_system(app) != NULL &&
                       tb_app_renderer(app) != NULL && tb_app_loop(app) != NULL &&
                       tb_app_settings(app) != NULL && tb_app_engine_settings(app) != NULL &&
                       tb_app_fonts(app) != NULL;
    record->nothing_else = tb_app_terminal(app) == NULL && tb_app_screen(app) == NULL;
    if (gui != NULL)
    {
        const tb_widget root = tb_gui_root(gui);
        const tb_widget hello = tb_label(root, TB_TEMPORARY(tb_label_desc, .text = "Hello"));
        const tb_gui_look *const look = tb_gui_look_of(gui);
        const tb_app_profile *const profile = tb_app_profile_of(app);
        (void)tb_grid(hello, NULL);
        record->look_followed = look != NULL && tb_str_equal(look->name, profile->look) &&
                                tb_gui_appearance_of(gui) == profile->appearance;
    }
    return !record->refuse;
}

static void window_tick(tb_app *app, const tb_game_time *time, void *user)
{
    app_record *const record = (app_record *)user;

    (void)app;
    (void)time;
    record->ticks++;
}

static void window_frame(tb_app *app, const tb_game_time *time, void *user)
{
    app_record *const record = (app_record *)user;

    (void)time;
    if (record->frames == 0)
    {
        tb_window_state_of(tb_app_window(app), &record->window);
    }
    record->frames++;
    tb_renderer_viewport_policy(tb_app_renderer(app), &record->policy);
    if (record->quit_at != 0 && record->frames == record->quit_at)
    {
        tb_app_quit(app, record->quit_status);
    }
    /* What the player does to the window, as the system would say it. */
    if (record->close_from != 0 && record->frames >= record->close_from)
    {
        tb_game_loop_inject(tb_app_loop(app),
                            TB_TEMPORARY(tb_window_event, .type = TB_WINDOW_EVENT_CLOSE_REQUESTED));
    }
    if (record->escape_at != 0 && record->frames == record->escape_at)
    {
        tb_game_loop_inject(
            tb_app_loop(app),
            TB_TEMPORARY(tb_window_event, .type = TB_WINDOW_EVENT_KEY_DOWN, .key = TB_KEY_ESCAPE));
    }
}

static bool window_closing(tb_app *app, void *user)
{
    app_record *const record = (app_record *)user;

    (void)app;
    record->closings++;
    return record->closings > record->refusals;
}

static void window_draw(tb_app *app, const tb_game_time *time, void *user)
{
    app_record *const record = (app_record *)user;

    (void)app;
    (void)time;
    record->draws++;
}

static bool window_event(tb_app *app, const tb_window_event *event, void *user)
{
    app_record *const record = (app_record *)user;

    (void)app;
    (void)event;
    record->events++;
    return false;
}

static tb_app_desc window_desc(app_case *made, app_record *record, const tb_app_profile *profile)
{
    return TB_LITERAL(tb_app_desc){.name = "tb_app_test",
                                   .profile = profile != NULL ? profile : tb_app_profile_desktop(),
                                   .callbacks = {.start = window_start,
                                                 .tick = window_tick,
                                                 .frame = window_frame,
                                                 .draw = window_draw,
                                                 .event = window_event,
                                                 .stop = record_stop,
                                                 .user = record},
                                   .frames = 4,
                                   .renderer = "null",
                                   .settings = made != NULL ? made->settings : NULL,
                                   .engine = made != NULL ? &made->engine : NULL};
}

/* A desktop application's run: a window, a renderer, a GUI in the
 * profile's look, and a loop, each handed to the application; its frames
 * drawn, and everything closed. The profile's defaults are the settings'
 * at the default file's layer, under the command line's. */
TB_TEST(app_run, a_desktop_application_runs_its_frames_with_a_gui)
{
    app_case made = {0};
    app_record record = {0};

    require_windowing();
    open_case(&made);
    const tb_app_desc desc = window_desc(&made, &record, NULL);
    TB_TEST_EXPECT_INT(tb_app_run(&desc, NULL), ==, 0);
    TB_TEST_EXPECT_INT(record.starts, ==, 1);
    TB_TEST_EXPECT_INT(record.stops, ==, 1);
    TB_TEST_EXPECT(record.complete);
    TB_TEST_EXPECT(record.nothing_else);
    TB_TEST_EXPECT_INT(record.frames, ==, 4);
    TB_TEST_EXPECT_INT(record.draws, ==, 4);
    TB_TEST_EXPECT(!record.has_gui || record.look_followed);
    TB_TEST_EXPECT_UINT(record.window.mode, ==, TB_WINDOW_MODE_WINDOWED);
    /* A tool has no design size: a unit is a logical pixel. */
    TB_TEST_EXPECT_UINT(record.policy.design_width, ==, 0);
    TB_TEST_EXPECT_UINT(record.policy.design_height, ==, 0);
    TB_TEST_EXPECT(
        tb_setting_has_layer(made.engine.display.design_width, TB_SETTING_LAYER_DEFAULT_FILE));
    TB_TEST_EXPECT_UINT(tb_setting_choice(made.engine.display.window_mode), ==,
                        TB_WINDOW_MODE_WINDOWED);
    /* Dark, with no preference given (decision 0034). */
    TB_TEST_EXPECT_UINT(tb_setting_choice(made.engine.user_interface.appearance), ==,
                        TB_GUI_APPEARANCE_DARK);
    close_case(&made);
}

/* A game's defaults, in a window for the test's sake: its design of 1080p.
 * An application's own file of defaults comes before the profile's, and a
 * copy of the profile that asks for the light appearance is drawn light. */
TB_TEST(app_run, a_games_defaults_are_its_design_and_a_light_copy_is_light)
{
    app_case made = {0};
    app_record record = {0};
    tb_app_profile windowed = *tb_app_profile_game();

    require_windowing();
    open_case(&made);
    windowed.window_mode = TB_WINDOW_MODE_WINDOWED;
    windowed.appearance = TB_GUI_APPEARANCE_LIGHT;
    TB_TEST_REQUIRE_UINT(tb_settings_set(made.settings, TB_SETTING_LAYER_DEFAULT_FILE,
                                         "display.stretch_aspect", "keep", NULL),
                         ==, TB_SETTING_OK);
    const tb_app_desc desc = window_desc(&made, &record, &windowed);
    TB_TEST_EXPECT_INT(tb_app_run(&desc, NULL), ==, 0);
    TB_TEST_EXPECT_INT(record.frames, ==, 4);
    TB_TEST_EXPECT(!record.has_gui || record.look_followed);
    TB_TEST_EXPECT_UINT(record.policy.design_width, ==, 1920);
    TB_TEST_EXPECT_UINT(record.policy.design_height, ==, 1080);
    TB_TEST_EXPECT_UINT(record.policy.aspect, ==, TB_VIEWPORT_ASPECT_KEEP);
    TB_TEST_EXPECT_UINT(tb_setting_choice(made.engine.user_interface.appearance), ==,
                        TB_GUI_APPEARANCE_LIGHT);
    close_case(&made);
}

/* The description changes the profile's design, and a look by name. */
TB_TEST(app_run, a_description_changes_its_profiles_design_and_look)
{
    app_case made = {0};
    app_record record = {0};

    require_windowing();
    open_case(&made);
    tb_app_desc desc = window_desc(&made, &record, NULL);
    desc.design_width = 640;
    desc.design_height = 360;
    desc.look = "solarized";
    TB_TEST_EXPECT_INT(tb_app_run(&desc, NULL), ==, 0);
    TB_TEST_EXPECT_UINT(record.policy.design_width, ==, 640);
    TB_TEST_EXPECT_UINT(record.policy.design_height, ==, 360);
    TB_TEST_EXPECT(!record.has_gui || record.look_followed);
    close_case(&made);
}

/* A profile whose window mode is none of a window's gives the setting no
 * default: the window opens as the settings say. */
TB_TEST(app_run, a_profile_with_no_such_window_mode_leaves_the_setting_alone)
{
    app_case made = {0};
    app_record record = {0};
    tb_app_profile odd = *tb_app_profile_desktop();

    require_windowing();
    open_case(&made);
    odd.window_mode = (tb_window_mode)99;
    TB_TEST_REQUIRE_UINT(tb_settings_set(made.settings, TB_SETTING_LAYER_COMMAND_LINE,
                                         "display.window_mode", "windowed", NULL),
                         ==, TB_SETTING_OK);
    tb_app_desc desc = window_desc(&made, &record, &odd);
    desc.frames = 2;
    TB_TEST_EXPECT_INT(tb_app_run(&desc, NULL), ==, 0);
    TB_TEST_EXPECT_INT(record.frames, ==, 2);
    TB_TEST_EXPECT(
        !tb_setting_has_layer(made.engine.display.window_mode, TB_SETTING_LAYER_DEFAULT_FILE));
    TB_TEST_EXPECT_UINT(record.window.mode, ==, TB_WINDOW_MODE_WINDOWED);
    close_case(&made);
}

/* The runner keeps settings of its own when it is given none. */
TB_TEST(app_run, an_application_without_settings_of_its_own_is_given_them)
{
    app_record record = {0};

    require_windowing();
    tb_app_desc desc = window_desc(NULL, &record, NULL);
    desc.frames = 2;
    TB_TEST_EXPECT_INT(tb_app_run(&desc, NULL), ==, 0);
    TB_TEST_EXPECT(record.complete);
    TB_TEST_EXPECT_INT(record.frames, ==, 2);
}

/* A start that refuses fails the run before its first frame; a quit ends
 * it with the status given. */
TB_TEST(app_run, a_refused_start_fails_the_run_and_a_quit_gives_its_status)
{
    app_case made = {0};
    app_record refused = {.refuse = true};
    app_record quit = {.quit_at = 2, .quit_status = 9};

    require_windowing();
    open_case(&made);
    tb_app_desc desc = window_desc(&made, &refused, NULL);
    TB_TEST_EXPECT_INT(tb_app_run(&desc, NULL), ==, 1);
    TB_TEST_EXPECT_INT(refused.starts, ==, 1);
    TB_TEST_EXPECT_INT(refused.frames, ==, 0);
    TB_TEST_EXPECT_INT(refused.stops, ==, 0);

    desc.callbacks.user = &quit;
    desc.frames = 50;
    TB_TEST_EXPECT_INT(tb_app_run(&desc, NULL), ==, 9);
    TB_TEST_EXPECT_INT(quit.frames, ==, 2);
    TB_TEST_EXPECT_INT(quit.stops, ==, 1);
    close_case(&made);
}

/* Closing the window asks the application, which may keep it open; without
 * a say, the window closes. Escape is the application's: the run goes on. */
TB_TEST(app_run, closing_asks_the_application_and_escape_is_its_own)
{
    app_case made = {0};
    app_record asked = {.close_from = 1, .refusals = 1};
    app_record unasked = {.close_from = 2};
    app_record escaped = {.escape_at = 1};

    require_windowing();
    open_case(&made);
    tb_app_desc desc = window_desc(&made, &asked, NULL);
    desc.frames = 50;
    desc.callbacks.closing = window_closing;
    TB_TEST_EXPECT_INT(tb_app_run(&desc, NULL), ==, 0);
    TB_TEST_EXPECT_INT(asked.closings, ==, 2);
    TB_TEST_EXPECT_INT(asked.frames, ==, 2);
    TB_TEST_EXPECT_INT(asked.stops, ==, 1);

    desc.callbacks.closing = NULL;
    desc.callbacks.user = &unasked;
    TB_TEST_EXPECT_INT(tb_app_run(&desc, NULL), ==, 0);
    TB_TEST_EXPECT_INT(unasked.frames, ==, 2);

    desc.callbacks.user = &escaped;
    desc.frames = 4;
    TB_TEST_EXPECT_INT(tb_app_run(&desc, NULL), ==, 0);
    TB_TEST_EXPECT_INT(escaped.frames, ==, 4);
    TB_TEST_EXPECT(escaped.events >= 1);
    close_case(&made);
}

/* A phone's profile, simulated: a desktop window of the design's shape,
 * taller than wide, with the design in portrait. */
TB_TEST(app_run, a_simulated_phone_is_a_window_of_its_designs_shape)
{
    app_case made = {0};
    app_record record = {0};

    require_windowing();
    open_case(&made);
    tb_app_desc desc = window_desc(&made, &record, tb_app_profile_mobile());
    desc.simulate = true;
    TB_TEST_EXPECT_INT(tb_app_run(&desc, NULL), ==, 0);
    TB_TEST_EXPECT_INT(record.frames, ==, 4);
    TB_TEST_EXPECT_UINT(record.window.mode, ==, TB_WINDOW_MODE_WINDOWED);
    TB_TEST_EXPECT_UINT(record.window.height, >, record.window.width);
    TB_TEST_EXPECT_UINT(record.policy.design_width, ==, 390);
    TB_TEST_EXPECT_UINT(record.policy.design_height, ==, 844);
    TB_TEST_EXPECT_UINT(record.policy.aspect, ==, TB_VIEWPORT_ASPECT_KEEP_WIDTH);
    close_case(&made);
}

/* Turned on its side, a simulated phone keeps its portrait design where
 * the application holds it to portrait, and turns it where landscape is
 * permitted too. */
TB_TEST(app_run, a_simulated_phone_turns_its_design_only_where_permitted)
{
    app_case made = {0};
    app_record held = {0};
    app_record turned = {0};

    require_windowing();
    open_case(&made);
    /* A window wider than tall, as a phone on its side. */
    TB_TEST_REQUIRE_UINT(tb_settings_set(made.settings, TB_SETTING_LAYER_COMMAND_LINE,
                                         "display.window_width", "640", NULL),
                         ==, TB_SETTING_OK);
    TB_TEST_REQUIRE_UINT(tb_settings_set(made.settings, TB_SETTING_LAYER_COMMAND_LINE,
                                         "display.window_height", "360", NULL),
                         ==, TB_SETTING_OK);
    tb_app_desc desc = window_desc(&made, &held, tb_app_profile_mobile());
    desc.simulate = true;
    TB_TEST_EXPECT_INT(tb_app_run(&desc, NULL), ==, 0);
    TB_TEST_EXPECT_UINT(held.window.width, >, held.window.height);
    TB_TEST_EXPECT_UINT(held.policy.design_width, ==, 390);
    TB_TEST_EXPECT_UINT(held.policy.design_height, ==, 844);

    desc.callbacks.user = &turned;
    desc.orientations = TB_ORIENTATION_ANY;
    TB_TEST_EXPECT_INT(tb_app_run(&desc, NULL), ==, 0);
    TB_TEST_EXPECT_UINT(turned.policy.design_width, ==, 844);
    TB_TEST_EXPECT_UINT(turned.policy.design_height, ==, 390);
    close_case(&made);
}

static bool look_start(tb_app *app, void *user)
{
    app_record *const record = (app_record *)user;
    tb_gui *const gui = tb_app_gui(app);
    const tb_engine_settings *const engine = tb_app_engine_settings(app);
    const tb_camera camera = tb_camera_orthographic(10.0f);
    char name[64] = {0};

    record->starts++;
    record->has_gui = gui != NULL;
    tb_app_set_camera(app, &camera);
    tb_app_set_clear(app, TB_LITERAL(tb_vec4){0.1f, 0.2f, 0.3f, 1.0f});
    if (gui == NULL)
    {
        /* Without fonts there is no GUI, and no look to set. */
        record->look_changed = !tb_app_set_look(app, "solarized", TB_GUI_APPEARANCE_DARK) &&
                               tb_app_toggle_appearance(app) == TB_GUI_APPEARANCE_LIGHT;
        return true;
    }
    bool changed = tb_app_set_look(app, "solarized", TB_GUI_APPEARANCE_DARK);
    (void)tb_setting_text(engine->user_interface.look, name, sizeof(name));
    changed = changed && tb_str_equal(tb_gui_look_of(gui)->name, "solarized") &&
              tb_gui_appearance_of(gui) == TB_GUI_APPEARANCE_DARK &&
              tb_str_equal(name, "solarized") &&
              tb_setting_choice(engine->user_interface.appearance) == TB_GUI_APPEARANCE_DARK;
    /* The toggle keeps the look, and the settings hold the choice. */
    changed = changed && tb_app_toggle_appearance(app) == TB_GUI_APPEARANCE_LIGHT &&
              tb_str_equal(tb_gui_look_of(gui)->name, "solarized") &&
              tb_setting_choice(engine->user_interface.appearance) == TB_GUI_APPEARANCE_LIGHT;
    changed = changed && tb_app_toggle_appearance(app) == TB_GUI_APPEARANCE_DARK;
    /* A look the GUI does not have changes nothing. */
    changed = changed && !tb_app_set_look(app, "no such look", TB_GUI_APPEARANCE_LIGHT) &&
              tb_str_equal(tb_gui_look_of(gui)->name, "solarized") &&
              tb_gui_appearance_of(gui) == TB_GUI_APPEARANCE_DARK;
    record->look_changed = changed;
    return true;
}

/* An application sets its look and toggles its appearance as it runs; the
 * settings hold the choice as a player's, and the GUI follows them. A look
 * the settings name that the GUI lacks is the engine's own. */
TB_TEST(app_run, the_look_is_set_and_toggled_and_kept_in_the_settings)
{
    app_case made = {0};
    app_record record = {0};
    app_record unknown = {0};

    require_windowing();
    open_case(&made);
    tb_app_desc desc = window_desc(&made, &record, NULL);
    desc.callbacks.start = look_start;
    TB_TEST_EXPECT_INT(tb_app_run(&desc, NULL), ==, 0);
    TB_TEST_EXPECT(record.look_changed);
    TB_TEST_EXPECT_INT(record.frames, ==, 4);

    /* The application's choice is the runtime's; a file's is under it. */
    tb_setting_clear(made.engine.user_interface.look, TB_SETTING_LAYER_RUNTIME);
    TB_TEST_REQUIRE_UINT(tb_settings_set(made.settings, TB_SETTING_LAYER_COMMAND_LINE,
                                         "interface.look", "from another program", NULL),
                         ==, TB_SETTING_OK);
    desc.callbacks.start = window_start;
    desc.callbacks.user = &unknown;
    TB_TEST_EXPECT_INT(tb_app_run(&desc, NULL), ==, 0);
    TB_TEST_EXPECT_INT(unknown.frames, ==, 4);
    close_case(&made);
}
