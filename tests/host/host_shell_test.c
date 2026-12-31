/* The host's shell, built from the files the host ships, without a
 * window: the home screen with a button for each demo; the pause menu's
 * Resume, Options and Return to home; Back from each screen; exiting,
 * which asks first and goes on only on Yes; the look the player chose,
 * and the options that choose it; and the host's input words. */
#include "host/host_input.h"
#include "host/host_shell.h"

#include "badger/engine_settings.h"
#include "badger/settings.h"
#include "badger/str.h"

#include "badger/test.h"

/* The host's content and the options' in the source tree, which the build
 * names; from the tree's root otherwise, as a lint of this file compiles it. */
#ifndef TB_HOST_TEST_CONTENT
#define TB_HOST_TEST_CONTENT "resources/host"
#endif

static const tb_host_scene shell_test_scene = {0};

static const tb_host_entry shell_test_entries[] = {
    {.name = "first", .title = "First", .category = "A/B", .scene = &shell_test_scene},
    {.name = "second", .title = "Second", .category = "C", .scene = &shell_test_scene},
};

/* The top-level categories, in the order of their rows. */
static const char *const shell_test_categories[] = {"A", "C"};

/* What the shell asked of the host. */
typedef struct shell_calls
{
    const tb_host_entry *opened;
    int resumed;
    int returned;
    int exited;
} shell_calls;

typedef struct shell_case
{
    tb_settings *settings;
    tb_engine_settings engine;
    tb_font_catalog *catalog;
    tb_vfs *content;
    tb_host_shell *shell;
    shell_calls calls;
} shell_case;

static void on_open(void *user, const tb_host_entry *entry)
{
    ((shell_calls *)user)->opened = entry;
}

static void on_resume(void *user)
{
    ((shell_calls *)user)->resumed++;
}

static void on_return(void *user)
{
    ((shell_calls *)user)->returned++;
}

static void on_exit(void *user)
{
    ((shell_calls *)user)->exited++;
}

static void open_case(shell_case *made)
{
    char error[TB_HOST_SHELL_ERROR_CAPACITY] = {0};

    made->catalog = tb_font_catalog_create(NULL);
    if (tb_font_catalog_count(made->catalog) == 0)
    {
        tb_font_catalog_destroy(made->catalog);
        TB_TEST_SKIP("this build of the engine carries no fonts");
    }
    made->settings = tb_settings_create();
    tb_engine_settings_add(
        made->settings, TB_TEMPORARY(tb_engine_settings_options, .developer = true), &made->engine);
    made->content = tb_vfs_create(NULL);
    TB_TEST_REQUIRE_UINT(tb_vfs_mount_directory(made->content, "", 0, TB_HOST_TEST_CONTENT, 1), ==,
                         TB_VFS_OK);
    const tb_host_shell_options options = {.name = "test",
                                           .content = made->content,
                                           .catalog = made->catalog,
                                           .settings = made->settings,
                                           .engine = &made->engine,
                                           .entries = shell_test_entries,
                                           .entry_count = TB_TEST_COUNT_OF(shell_test_entries),
                                           .categories = shell_test_categories,
                                           .category_count =
                                               TB_TEST_COUNT_OF(shell_test_categories),
                                           .callbacks = {.play = on_open,
                                                         .resume = on_resume,
                                                         .return_home = on_return,
                                                         .exit = on_exit,
                                                         .user = &made->calls},
                                           .trace = true};
    made->shell = tb_host_shell_create(&options, error);
    TB_TEST_CONTEXT("%s", error);
    TB_TEST_REQUIRE(made->shell != NULL);
    tb_test_context_clear();
}

static void close_case(shell_case *made)
{
    tb_host_shell_destroy(made->shell, NULL);
    tb_vfs_destroy(made->content);
    tb_settings_destroy(made->settings);
    tb_font_catalog_destroy(made->catalog);
}

static void update(shell_case *made)
{
    const tb_viewport_policy policy = TB_VIEWPORT_POLICY_INIT;
    const tb_viewport viewport =
        tb_viewport_compute(&policy, TB_TEMPORARY(tb_viewport_frame, .width = 1920, .height = 1080,
                                                  .display_scale = 1.0f));

    tb_host_shell_update(made->shell, &viewport, 1.0 / 60.0);
}

static void navigate(shell_case *made, tb_gui_nav action)
{
    tb_host_shell_navigate(made->shell, action);
    update(made);
}

static tb_widget find(shell_case *made, const char *path)
{
    return tb_widget_find(tb_gui_root(tb_host_shell_gui(made->shell)), path);
}

static bool focused(shell_case *made, const char *path)
{
    return (tb_widget_state(find(made, path)) & TB_WIDGET_FOCUSED) != 0;
}

/* The home screen lists every demo, the first focused; Accept plays it. */
TB_TEST(host_shell, home_lists_every_demo)
{
    shell_case made = {0};
    open_case(&made);
    update(&made);

    TB_TEST_EXPECT_INT(tb_host_shell_screen(made.shell), ==, TB_HOST_SCREEN_HOME);
    TB_TEST_EXPECT(tb_widget_visible(find(&made, "home")));
    TB_TEST_EXPECT(!tb_widget_visible(find(&made, "pause")));
    TB_TEST_EXPECT(focused(&made, "home/rows"));
    TB_TEST_EXPECT(tb_text_starts_with(tb_widget_text(find(&made, "home/bar/version")),
                                       TB_TEXT("Tenacious Badger ")));
    navigate(&made, TB_GUI_NAV_DOWN);
    TB_TEST_EXPECT(focused(&made, "home/rows"));
    TB_TEST_EXPECT_STRING(tb_host_rows_focused(tb_host_shell_rows(made.shell))->name, ==, "second");
    tb_host_shell_set_hints(made.shell, "Enter  Play");
    TB_TEST_EXPECT(
        tb_text_equal(tb_widget_text(find(&made, "home/bar/hints")), TB_TEXT("Enter  Play")));
    navigate(&made, TB_GUI_NAV_ACCEPT);
    TB_TEST_EXPECT_POINTER(made.calls.opened, ==, &shell_test_entries[1]);
    TB_TEST_EXPECT_INT(tb_host_shell_cursor(made.shell), ==, TB_CURSOR_ARROW);
    close_case(&made);
}

/* The pause menu: Back and Resume resume; Options opens the options,
 * whose Back comes back to the pause menu; Return to home returns. While
 * nothing shows, the shell takes no event. */
TB_TEST(host_shell, the_pause_menu_resumes_and_returns)
{
    shell_case made = {0};
    open_case(&made);

    tb_host_shell_show(made.shell, TB_HOST_SCREEN_NONE);
    update(&made);
    const tb_window_event key = {.type = TB_WINDOW_EVENT_KEY_DOWN, .key = TB_KEY_W};
    TB_TEST_EXPECT(!tb_host_shell_event(made.shell, &key));
    tb_host_shell_navigate(made.shell, TB_GUI_NAV_ACCEPT);
    tb_host_shell_show(made.shell, TB_HOST_SCREEN_PAUSE);
    update(&made);
    TB_TEST_EXPECT(focused(&made, "pause/panel/resume"));
    TB_TEST_EXPECT(tb_host_shell_event(made.shell, &key));
    navigate(&made, TB_GUI_NAV_BACK);
    TB_TEST_EXPECT_INT(made.calls.resumed, ==, 1);
    navigate(&made, TB_GUI_NAV_ACCEPT);
    TB_TEST_EXPECT_INT(made.calls.resumed, ==, 2);

    navigate(&made, TB_GUI_NAV_DOWN);
    navigate(&made, TB_GUI_NAV_ACCEPT);
    TB_TEST_EXPECT_INT(tb_host_shell_screen(made.shell), ==, TB_HOST_SCREEN_OPTIONS);
    TB_TEST_EXPECT(tb_widget_visible(find(&made, "options")));
    navigate(&made, TB_GUI_NAV_BACK);
    TB_TEST_EXPECT_INT(tb_host_shell_screen(made.shell), ==, TB_HOST_SCREEN_PAUSE);

    navigate(&made, TB_GUI_NAV_DOWN);
    navigate(&made, TB_GUI_NAV_DOWN);
    TB_TEST_EXPECT(focused(&made, "pause/panel/return_home"));
    navigate(&made, TB_GUI_NAV_ACCEPT);
    TB_TEST_EXPECT_INT(made.calls.returned, ==, 1);
    TB_TEST_EXPECT_STRING(tb_host_screen_name(TB_HOST_SCREEN_PAUSE), ==, "pause");
    TB_TEST_EXPECT_STRING(tb_host_screen_name(TB_HOST_SCREEN_COUNT), ==, "");
    close_case(&made);
}

/* Exiting asks first: No stays, asking twice shows one question, and Yes
 * exits. Back on the home screen asks too. */
TB_TEST(host_shell, exiting_asks_first)
{
    shell_case made = {0};
    open_case(&made);
    update(&made);

    navigate(&made, TB_GUI_NAV_BACK);
    TB_TEST_EXPECT_INT(made.calls.exited, ==, 0);
    /* The question's default is Yes; Right moves to No. */
    navigate(&made, TB_GUI_NAV_RIGHT);
    navigate(&made, TB_GUI_NAV_ACCEPT);
    TB_TEST_EXPECT_INT(made.calls.exited, ==, 0);
    TB_TEST_EXPECT_INT(tb_host_shell_screen(made.shell), ==, TB_HOST_SCREEN_HOME);

    tb_host_shell_ask_exit(made.shell);
    tb_host_shell_ask_exit(made.shell);
    update(&made);
    navigate(&made, TB_GUI_NAV_ACCEPT);
    TB_TEST_EXPECT_INT(made.calls.exited, ==, 1);
    update(&made);
    TB_TEST_EXPECT_INT(made.calls.exited, ==, 1);

    tb_host_shell_say(made.shell, "Said", "A message.");
    update(&made);
    navigate(&made, TB_GUI_NAV_ACCEPT);
    TB_TEST_EXPECT(focused(&made, "home/rows"));
    close_case(&made);
}

/* The bar's View button, and Control+Tab, switch to the tree of
 * categories, nested by '/', every category open, the focus on the first
 * demo and engaged; Enter plays a demo, and opens or closes a category. */
TB_TEST(host_shell, the_list_view_nests_categories)
{
    shell_case made = {0};
    open_case(&made);
    update(&made);

    TB_TEST_REQUIRE(tb_widget_invoke(find(&made, "home/top/view")));
    update(&made);
    const tb_widget tree = find(&made, "home/list");
    TB_TEST_EXPECT(tb_widget_visible(tree));
    TB_TEST_EXPECT(!tb_widget_visible(find(&made, "home/rows")));
    TB_TEST_EXPECT(focused(&made, "home/list"));
    TB_TEST_EXPECT(tb_text_equal(tb_widget_text(find(&made, "home/top/view")), TB_TEXT("Rows")));
    const tb_tree_item a = tb_treeview_first_child(tree, TB_TREE_ROOT);
    TB_TEST_EXPECT(tb_text_equal(tb_treeview_text(tree, a), TB_TEXT("A")));
    const tb_tree_item b = tb_treeview_first_child(tree, a);
    TB_TEST_EXPECT(tb_text_equal(tb_treeview_text(tree, b), TB_TEXT("B")));
    const tb_tree_item first = tb_treeview_first_child(tree, b);
    TB_TEST_EXPECT(tb_text_equal(tb_treeview_text(tree, first), TB_TEXT("First")));
    const tb_tree_item c = tb_treeview_next_sibling(tree, a);
    TB_TEST_EXPECT(tb_text_equal(tb_treeview_text(tree, c), TB_TEXT("C")));
    TB_TEST_EXPECT(tb_treeview_is_open(tree, a) && tb_treeview_is_open(tree, b));
    TB_TEST_EXPECT_UINT(tb_treeview_focus_item(tree), ==, first);

    navigate(&made, TB_GUI_NAV_ACCEPT);
    TB_TEST_EXPECT_POINTER(made.calls.opened, ==, &shell_test_entries[0]);
    TB_TEST_REQUIRE(tb_treeview_set_focus_item(tree, b));
    navigate(&made, TB_GUI_NAV_ACCEPT);
    TB_TEST_EXPECT(!tb_treeview_is_open(tree, b));
    navigate(&made, TB_GUI_NAV_ACCEPT);
    TB_TEST_EXPECT(tb_treeview_is_open(tree, b));

    /* Control+Tab goes back to the rows, and gives them the focus. */
    const tb_window_event tab = {
        .type = TB_WINDOW_EVENT_KEY_DOWN, .key = TB_KEY_TAB, .modifiers = TB_MODIFIER_CONTROL};
    TB_TEST_EXPECT(tb_host_shell_event(made.shell, &tab));
    update(&made);
    TB_TEST_EXPECT(tb_widget_visible(find(&made, "home/rows")));
    TB_TEST_EXPECT(!tb_widget_visible(tree));
    TB_TEST_EXPECT(focused(&made, "home/rows"));
    close_case(&made);
}

/* The shell is drawn by the look and the appearance the player chose, the
 * engine's own and dark until they choose, and follows a change of either
 * at its next update; the host clears and draws its progress in that look's
 * colors. */
TB_TEST(host_shell, the_shell_follows_the_players_look)
{
    shell_case made = {0};
    open_case(&made);
    update(&made);
    tb_gui *const gui = tb_host_shell_gui(made.shell);

    TB_TEST_EXPECT_STRING(tb_gui_look_of(gui)->name, ==, TB_GUI_DEFAULT_LOOK);
    TB_TEST_EXPECT_UINT(tb_gui_appearance_of(gui), ==, TB_GUI_APPEARANCE_DARK);
    TB_TEST_REQUIRE_INT(tb_setting_set_text(made.engine.user_interface.look, "solarized"), ==,
                        TB_SETTING_OK);
    TB_TEST_REQUIRE_INT(tb_setting_set_choice(made.engine.user_interface.appearance,
                                              (size_t)TB_GUI_APPEARANCE_LIGHT),
                        ==, TB_SETTING_OK);
    update(&made);
    TB_TEST_EXPECT_STRING(tb_gui_look_of(gui)->name, ==, "solarized");
    TB_TEST_EXPECT_UINT(tb_gui_appearance_of(gui), ==, TB_GUI_APPEARANCE_LIGHT);
    const tb_vec4 window = tb_host_shell_color(made.shell, TB_UI_COLOR_WINDOW);
    const tb_vec4 expected = tb_gui_theme(gui)->colors[TB_UI_COLOR_WINDOW];
    TB_TEST_EXPECT(window.x == expected.x && window.y == expected.y && window.z == expected.z);
    close_case(&made);
}

/* The options' Interface tab chooses the look and the appearance with no
 * code between them and the settings: a choice is the player's once it is
 * applied, and the shell is drawn by it from the next update. */
TB_TEST(host_shell, the_options_choose_the_look_and_the_appearance)
{
    shell_case made = {0};
    open_case(&made);
    tb_host_shell_show(made.shell, TB_HOST_SCREEN_OPTIONS);
    update(&made);
    tb_gui *const gui = tb_host_shell_gui(made.shell);

    TB_TEST_REQUIRE(tb_widget_invoke(find(&made, "options/panel/tabs/interface/look_classic")));
    const tb_var appearance = tb_gui_find_var(gui, "appearance");
    TB_TEST_REQUIRE(tb_var_alive(appearance));
    TB_TEST_REQUIRE(tb_var_set_int(appearance, (int32_t)TB_GUI_APPEARANCE_LIGHT));
    update(&made);
    /* Deferred, as every option is, until Apply. */
    TB_TEST_EXPECT_STRING(tb_gui_look_of(gui)->name, ==, TB_GUI_DEFAULT_LOOK);
    TB_TEST_REQUIRE(tb_widget_invoke(find(&made, "options/panel/bar/apply")));
    update(&made);
    char look[16] = {0};
    (void)tb_setting_text(made.engine.user_interface.look, look, sizeof(look));
    TB_TEST_EXPECT_STRING(look, ==, "classic");
    TB_TEST_EXPECT_UINT(tb_setting_choice(made.engine.user_interface.appearance), ==,
                        (size_t)TB_GUI_APPEARANCE_LIGHT);
    TB_TEST_EXPECT_STRING(tb_gui_look_of(gui)->name, ==, "classic");
    TB_TEST_EXPECT_UINT(tb_gui_appearance_of(gui), ==, TB_GUI_APPEARANCE_LIGHT);
    close_case(&made);
}

/* A clock for a loop without a window, which moves on a fiftieth of a
 * second each time it is read, so that every step of the loop runs a tick. */
static uint64_t input_test_now(void *context)
{
    uint64_t *const now = (uint64_t *)context;

    *now += 20000000u;
    return *now;
}

static void input_test_wait(void *context, uint64_t nanoseconds)
{
    uint64_t *const now = (uint64_t *)context;

    if (nanoseconds > *now)
    {
        *now = nanoseconds;
    }
}

/* A test's words name the host's actions; others are refused. Escape is
 * the menu. Attached to a loop's input, a gamepad's Start asks for the
 * menu once, and the hints name the buttons of the pad last used;
 * detached, the keyboard's keys. */
TB_TEST(host_input, words_menus_and_hints)
{
    tb_host_input_action action = TB_ZERO;
    tb_host_input input = {0};
    char hints[TB_HOST_INPUT_HINTS_CAPACITY] = {0};

    TB_TEST_REQUIRE(tb_host_input_named("menu", &action));
    TB_TEST_EXPECT_INT(action.action, ==, TB_HOST_ACTION_MENU);
    TB_TEST_REQUIRE(tb_host_input_named("tab_previous", &action));
    TB_TEST_EXPECT_INT(action.action, ==, TB_HOST_ACTION_NAVIGATE);
    TB_TEST_EXPECT_INT(action.nav, ==, TB_GUI_NAV_TAB_PREVIOUS);
    TB_TEST_REQUIRE(tb_host_input_named("page_down", &action));
    TB_TEST_EXPECT_INT(action.nav, ==, TB_GUI_NAV_PAGE_DOWN);
    TB_TEST_REQUIRE(tb_host_input_named("wait", &action));
    TB_TEST_EXPECT_INT(action.action, ==, TB_HOST_ACTION_NONE);
    TB_TEST_EXPECT(!tb_host_input_named("jump", &action));
    const tb_window_event escape = {.type = TB_WINDOW_EVENT_KEY_DOWN, .key = TB_KEY_ESCAPE};
    const tb_window_event repeat = {
        .type = TB_WINDOW_EVENT_KEY_DOWN, .key = TB_KEY_ESCAPE, .repeat = true};
    TB_TEST_EXPECT(tb_host_input_is_menu_event(&escape));
    TB_TEST_EXPECT(!tb_host_input_is_menu_event(&repeat));
    tb_host_input_hints(&input, hints);
    TB_TEST_EXPECT(tb_str_starts_with(hints, "Enter"));
    TB_TEST_EXPECT(!tb_host_input_take_menu(&input));
    tb_host_input_detach(&input);

    tb_settings *const settings = tb_settings_create();
    tb_engine_settings engine = TB_ZERO;
    uint64_t now = 0;
    tb_engine_settings_add(settings, TB_TEMPORARY(tb_engine_settings_options, .developer = true),
                           &engine);
    const tb_game_clock clock = {
        .now = input_test_now, .wait_until = input_test_wait, .context = &now};
    tb_game_loop *const loop = tb_game_loop_create(
        TB_TEMPORARY(tb_game_loop_options, .settings = &engine, .clock = &clock));
    tb_gui *const gui = tb_gui_create(NULL);
    tb_host_input_attach(&input, loop, gui);
    const tb_gamepad_info info = {.family = TB_GAMEPAD_FAMILY_PLAYSTATION};
    const tb_gamepad_state idle = {.connected = true};
    const tb_gamepad_state start = {.connected = true, .buttons = 1u << TB_GAMEPAD_BUTTON_START};
    tb_game_loop_inject_gamepad(loop, 0, &idle, &info);
    (void)tb_game_loop_step(loop);
    tb_game_loop_inject_gamepad(loop, 0, &start, &info);
    for (int frame = 0; frame < 3; frame++)
    {
        (void)tb_game_loop_step(loop);
    }
    TB_TEST_EXPECT(tb_host_input_take_menu(&input));
    TB_TEST_EXPECT(!tb_host_input_take_menu(&input));
    tb_host_input_hints(&input, hints);
    TB_TEST_EXPECT(tb_str_starts_with(hints, "Cross"));
    tb_host_input_detach(&input);
    tb_gui_destroy(gui);
    tb_game_loop_destroy(loop);
    tb_settings_destroy(settings);
}
