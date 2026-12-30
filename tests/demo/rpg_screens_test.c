/* The RPG interface demo's screens, built in a GUI without a window and
 * driven by fed events and navigation: every menu walked by a gamepad's
 * actions alone; an item dragged, stacked, picked up and put down, sorted,
 * filtered and thrown away; each screen opened and closed with its
 * transition at 30 and 144 frames a second; the display following the game;
 * and every screen checked at six resolutions. */
#include "rpg_screens.h"

#include "../gui/gui_fixture.h"
#include "badger/test.h"

#include "badger/memory.h"
#include "badger/str.h"
#include "badger/viewport.h"

#include <math.h>
#include <string.h>

#define COUNT_OF(array) (sizeof(array) / sizeof((array)[0]))

/* The interface over a new game, in a GUI of a 16:9 frame. */
typedef struct game
{
    gui_fixture fixture;
    rpg_state state;
    rpg_ui *ui;
} game;

/* Fit the design of 1920 by 1080 to a frame, as the game profile does. */
static void design(game *made, uint32_t width, uint32_t height)
{
    const tb_viewport_policy policy = TB_VIEWPORT_POLICY_INIT;
    const tb_viewport_frame frame = {.width = width, .height = height};
    const tb_viewport viewport = tb_viewport_compute(&policy, &frame);

    tb_gui_set_viewport(made->fixture.gui, &viewport);
}

/* Let time pass, at a frame rate: the interface follows the game, then the
 * GUI is updated, as the demo's scene does each frame. */
static void step(game *made, double seconds, double rate)
{
    const double frame = 1.0 / rate;

    for (double passed = 0.0; passed < seconds - 1e-9; passed += frame)
    {
        rpg_ui_update(made->ui, frame);
        tb_gui_update(made->fixture.gui, frame);
    }
}

static void open_game(game *made)
{
    gui_fixture_open(&made->fixture, 1.0f);
    rpg_state_init(&made->state);
    made->ui = rpg_ui_create(made->fixture.gui, &made->state);
    design(made, 1920, 1080);
    step(made, 2.0 / 60.0, 60.0);
}

static void close_game(game *made)
{
    rpg_ui_destroy(made->ui);
    gui_fixture_close(&made->fixture);
}

static tb_gui_stats stats_of(const game *made)
{
    tb_gui_stats stats = {0};

    tb_gui_stats_of(made->fixture.gui, &stats);
    return stats;
}

static tb_widget part(const game *made, rpg_part which)
{
    return rpg_ui_part(made->ui, which);
}

static bool focused(const game *made, tb_widget widget)
{
    return tb_widget_equal(stats_of(made).focus, widget);
}

/* An action of a gamepad, and a frame for it to be taken in. */
static void nav(game *made, tb_gui_nav action)
{
    tb_gui_feed_navigation(made->fixture.gui, action);
    step(made, 1.0 / 60.0, 60.0);
}

static void nav_times(game *made, tb_gui_nav action, int times)
{
    for (int count = 0; count < times; count++)
    {
        nav(made, action);
    }
}

/* Go to a screen, and wait for its transition to end. */
static void go(game *made, rpg_screen screen)
{
    rpg_ui_show(made->ui, screen);
    step(made, 0.5, 60.0);
}

/* Whether a widget's text is this. */
static bool says(tb_widget widget, const char *text)
{
    tb_gui_value value = TB_ZERO;

    TB_TEST_REQUIRE(tb_widget_get(widget, "text", &value));
    return value.text.length == tb_str_length(text) &&
           memcmp(value.text.bytes, text, value.text.length) == 0;
}

static size_t text_length(tb_widget widget)
{
    tb_gui_value value = TB_ZERO;

    TB_TEST_REQUIRE(tb_widget_get(widget, "text", &value));
    return value.text.length;
}

static float number_of(tb_widget widget, const char *property)
{
    tb_gui_value value = TB_ZERO;

    TB_TEST_REQUIRE(tb_widget_get(widget, property, &value));
    return value.number;
}

static size_t toasts(const game *made)
{
    return tb_toasts_count(part(made, RPG_HUD_TOASTS));
}

/* Drag with the mouse from one widget's middle to another's. */
static void drag(game *made, tb_widget from, tb_widget to)
{
    const tb_vec2 start = gui_middle(tb_widget_rect(from));
    const tb_vec2 end = gui_middle(tb_widget_rect(to));

    gui_move(&made->fixture, start.x, start.y);
    gui_press(&made->fixture, TB_MOUSE_BUTTON_LEFT);
    gui_move(&made->fixture, start.x + 8.0f, start.y + 6.0f);
    gui_move(&made->fixture, (start.x + end.x) * 0.5f, (start.y + end.y) * 0.5f);
    gui_move(&made->fixture, end.x, end.y);
    gui_release(&made->fixture, TB_MOUSE_BUTTON_LEFT);
    step(made, 1.0 / 60.0, 60.0);
}

/* ---------------------------------------------------------------------------
 * Walking a screen by the directions alone.
 * ------------------------------------------------------------------------- */

typedef struct reach
{
    tb_widget seen[128];
    size_t count;
} reach;

static bool reached(const reach *found, tb_widget widget)
{
    for (size_t index = 0; index < found->count; index++)
    {
        if (tb_widget_equal(found->seen[index], widget))
        {
            return true;
        }
    }
    return false;
}

static void note(game *made, reach *found)
{
    const tb_widget focus = stats_of(made).focus;

    if (tb_widget_alive(focus) && !reached(found, focus) && found->count < COUNT_OF(found->seen))
    {
        found->seen[found->count] = focus;
        found->count++;
    }
}

/* Every widget the focus comes to from the one it is on, by any run of
 * directions: from each widget found, each direction is pressed several
 * times over, as a player holding it would. */
static reach walk(game *made)
{
    static const tb_gui_nav directions[] = {TB_GUI_NAV_DOWN, TB_GUI_NAV_RIGHT, TB_GUI_NAV_UP,
                                            TB_GUI_NAV_LEFT};
    reach found = TB_ZERO;

    note(made, &found);
    for (size_t index = 0; index < found.count; index++)
    {
        for (size_t direction = 0; direction < COUNT_OF(directions); direction++)
        {
            TB_TEST_REQUIRE(tb_widget_focus(found.seen[index]));
            (void)tb_widget_engage(found.seen[index], false);
            for (int press = 0; press < 5; press++)
            {
                nav(made, directions[direction]);
                note(made, &found);
            }
        }
    }
    return found;
}

/* The interface starts at its main menu, with Continue under the focus. */
TB_TEST(rpg_screens, the_interface_starts_at_the_main_menu)
{
    static game made;

    open_game(&made);
    TB_TEST_EXPECT(rpg_ui_screen(made.ui) == RPG_SCREEN_MAIN);
    TB_TEST_EXPECT(focused(&made, part(&made, RPG_MAIN_CONTINUE)));
    TB_TEST_EXPECT(tb_widget_visible(rpg_ui_screen_widget(made.ui, RPG_SCREEN_MAIN)));
    TB_TEST_EXPECT(!tb_widget_visible(rpg_ui_screen_widget(made.ui, RPG_SCREEN_HUD)));
    TB_TEST_EXPECT(!rpg_ui_quit_asked(made.ui));
    close_game(&made);
}

/* Every control of every screen is reached by a gamepad's directions alone,
 * so that no screen needs a mouse. */
TB_TEST(rpg_screens, every_control_is_reached_by_the_directions_alone)
{
    static game made;
    reach found = TB_ZERO;

    open_game(&made);
    found = walk(&made);
    for (int entry = RPG_MAIN_CONTINUE; entry <= RPG_MAIN_QUIT; entry++)
    {
        TB_TEST_EXPECT(reached(&found, part(&made, (rpg_part)entry)));
    }

    /* Settings: each page's controls, and the buttons under them. */
    go(&made, RPG_SCREEN_SETTINGS);
    found = walk(&made);
    for (int entry = RPG_SETTINGS_MASTER; entry <= RPG_SETTINGS_SUBTITLES; entry++)
    {
        TB_TEST_EXPECT(reached(&found, part(&made, (rpg_part)entry)));
    }
    TB_TEST_EXPECT(reached(&found, part(&made, RPG_SETTINGS_DEFAULTS)));
    TB_TEST_EXPECT(reached(&found, part(&made, RPG_SETTINGS_BACK)));
    nav(&made, TB_GUI_NAV_TAB_NEXT);
    TB_TEST_EXPECT_UINT(tb_notebook_selected(part(&made, RPG_SETTINGS_TABS)), ==, 1);
    found = walk(&made);
    for (int entry = RPG_SETTINGS_FULLSCREEN; entry <= RPG_SETTINGS_BRIGHTNESS; entry++)
    {
        TB_TEST_EXPECT(reached(&found, part(&made, (rpg_part)entry)));
    }
    nav(&made, TB_GUI_NAV_TAB_NEXT);
    TB_TEST_EXPECT_UINT(tb_notebook_selected(part(&made, RPG_SETTINGS_TABS)), ==, 2);
    found = walk(&made);
    for (int entry = RPG_SETTINGS_SENSITIVITY; entry <= RPG_SETTINGS_VIBRATION; entry++)
    {
        TB_TEST_EXPECT(reached(&found, part(&made, (rpg_part)entry)));
    }
    TB_TEST_EXPECT(reached(&found, part(&made, RPG_SETTINGS_BACK)));

    /* Saves, to save in: every slot, the one erase that has a game, Back. */
    go(&made, RPG_SCREEN_MAIN);
    TB_TEST_REQUIRE(tb_widget_invoke(part(&made, RPG_MAIN_SAVE)));
    step(&made, 0.5, 60.0);
    TB_TEST_REQUIRE(rpg_ui_screen(made.ui) == RPG_SCREEN_SAVES);
    found = walk(&made);
    for (int slot = 0; slot < RPG_SAVES; slot++)
    {
        TB_TEST_EXPECT(reached(&found, part(&made, (rpg_part)(RPG_SAVES_SLOT + slot))));
    }
    TB_TEST_EXPECT(reached(&found, part(&made, RPG_SAVES_ERASE)));
    TB_TEST_EXPECT(!reached(&found, part(&made, (rpg_part)(RPG_SAVES_ERASE + 1))));
    TB_TEST_EXPECT(reached(&found, part(&made, RPG_SAVES_BACK)));

    /* The game's bar. */
    go(&made, RPG_SCREEN_HUD);
    found = walk(&made);
    for (int entry = RPG_HUD_ABILITY; entry <= RPG_HUD_MENU; entry++)
    {
        if (entry >= RPG_HUD_COOLDOWN && entry < RPG_HUD_QUICK)
        {
            continue;
        }
        TB_TEST_EXPECT(reached(&found, part(&made, (rpg_part)entry)));
    }

    /* The inventory: every slot of the bag and of what is worn. */
    go(&made, RPG_SCREEN_INVENTORY);
    found = walk(&made);
    for (size_t slot = 0; slot < RPG_BAG_SLOTS; slot++)
    {
        TB_TEST_EXPECT(reached(&found, rpg_ui_bag_slot(made.ui, slot)));
    }
    for (int slot = 0; slot < RPG_EQUIP_COUNT; slot++)
    {
        TB_TEST_EXPECT(reached(&found, rpg_ui_worn_slot(made.ui, (rpg_equip_slot)slot)));
    }
    TB_TEST_EXPECT(reached(&found, part(&made, RPG_BAG_FILTER)));
    TB_TEST_EXPECT(reached(&found, part(&made, RPG_BAG_SORT)));
    TB_TEST_EXPECT(reached(&found, part(&made, RPG_BAG_TIDY)));
    TB_TEST_EXPECT(reached(&found, part(&made, RPG_BAG_CLOSE)));

    go(&made, RPG_SCREEN_HUD);
    go(&made, RPG_SCREEN_SKILLS);
    found = walk(&made);
    TB_TEST_EXPECT(reached(&found, part(&made, RPG_TREE)));
    TB_TEST_EXPECT(reached(&found, part(&made, RPG_TREE_CLOSE)));

    go(&made, RPG_SCREEN_HUD);
    go(&made, RPG_SCREEN_JOURNAL);
    found = walk(&made);
    TB_TEST_EXPECT(reached(&found, part(&made, RPG_JOURNAL_LIST)));
    TB_TEST_EXPECT(reached(&found, part(&made, RPG_JOURNAL_TRACK)));
    TB_TEST_EXPECT(reached(&found, part(&made, RPG_JOURNAL_CLOSE)));
    close_game(&made);
}

/* The menus are gone through by the actions alone: down to an entry,
 * Accept into its screen, the shoulder buttons between pages, Back out
 * again; and a question is answered, or let go, the same way. */
TB_TEST(rpg_screens, the_menus_are_gone_through_by_a_gamepad)
{
    static game made;

    open_game(&made);
    nav_times(&made, TB_GUI_NAV_DOWN, 4);
    TB_TEST_EXPECT(focused(&made, part(&made, RPG_MAIN_SETTINGS)));
    nav(&made, TB_GUI_NAV_ACCEPT);
    step(&made, 0.5, 60.0);
    TB_TEST_EXPECT(rpg_ui_screen(made.ui) == RPG_SCREEN_SETTINGS);
    TB_TEST_EXPECT(tb_widget_alive(stats_of(&made).focus));
    nav(&made, TB_GUI_NAV_BACK);
    step(&made, 0.5, 60.0);
    TB_TEST_EXPECT(rpg_ui_screen(made.ui) == RPG_SCREEN_MAIN);
    TB_TEST_EXPECT(focused(&made, part(&made, RPG_MAIN_CONTINUE)));

    /* Quit asks first. Back lets the question go; Accept answers yes. */
    nav_times(&made, TB_GUI_NAV_DOWN, 5);
    TB_TEST_EXPECT(focused(&made, part(&made, RPG_MAIN_QUIT)));
    nav(&made, TB_GUI_NAV_ACCEPT);
    TB_TEST_EXPECT(tb_widget_alive(stats_of(&made).modal));
    nav(&made, TB_GUI_NAV_BACK);
    TB_TEST_EXPECT(!tb_widget_alive(stats_of(&made).modal));
    TB_TEST_EXPECT(!rpg_ui_quit_asked(made.ui));
    TB_TEST_EXPECT(rpg_ui_screen(made.ui) == RPG_SCREEN_MAIN);
    TB_TEST_REQUIRE(tb_widget_focus(part(&made, RPG_MAIN_QUIT)));
    nav(&made, TB_GUI_NAV_ACCEPT);
    nav(&made, TB_GUI_NAV_ACCEPT);
    TB_TEST_EXPECT(!tb_widget_alive(stats_of(&made).modal));
    TB_TEST_EXPECT(rpg_ui_quit_asked(made.ui));

    /* Continue, and the game is on. */
    TB_TEST_REQUIRE(tb_widget_focus(part(&made, RPG_MAIN_CONTINUE)));
    nav(&made, TB_GUI_NAV_ACCEPT);
    step(&made, 0.5, 60.0);
    TB_TEST_EXPECT(rpg_ui_screen(made.ui) == RPG_SCREEN_HUD);
    TB_TEST_EXPECT(focused(&made, part(&made, RPG_HUD_BAG)));
    close_game(&made);
}

/* A game is saved in an empty slot without a question, over another with
 * one, loaded with one, and erased with one. */
TB_TEST(rpg_screens, games_are_saved_loaded_and_erased_with_a_question)
{
    static game made;

    open_game(&made);
    TB_TEST_REQUIRE(tb_widget_invoke(part(&made, RPG_MAIN_SAVE)));
    step(&made, 0.5, 60.0);
    TB_TEST_EXPECT(says(part(&made, RPG_SAVES_TITLE), "Save Game"));
    TB_TEST_REQUIRE(tb_widget_focus(part(&made, (rpg_part)(RPG_SAVES_SLOT + 1))));
    nav(&made, TB_GUI_NAV_ACCEPT);
    TB_TEST_EXPECT(made.state.saves[1].used);
    TB_TEST_EXPECT(!tb_widget_alive(stats_of(&made).modal));

    /* Over the first slot's game, which was level 3: asked, and answered. */
    TB_TEST_EXPECT_INT(made.state.saves[0].level, ==, 3);
    TB_TEST_REQUIRE(tb_widget_focus(part(&made, RPG_SAVES_SLOT)));
    nav(&made, TB_GUI_NAV_ACCEPT);
    TB_TEST_EXPECT(tb_widget_alive(stats_of(&made).modal));
    TB_TEST_EXPECT_INT(made.state.saves[0].level, ==, 3);
    nav(&made, TB_GUI_NAV_ACCEPT);
    TB_TEST_EXPECT_INT(made.state.saves[0].level, ==, 4);

    TB_TEST_REQUIRE(tb_widget_focus(part(&made, (rpg_part)(RPG_SAVES_ERASE + 1))));
    nav(&made, TB_GUI_NAV_ACCEPT);
    nav(&made, TB_GUI_NAV_ACCEPT);
    TB_TEST_EXPECT(!made.state.saves[1].used);
    TB_TEST_EXPECT(tb_widget_alive(stats_of(&made).focus));

    /* Loaded: what was spent since the save is back, and the game is on. */
    nav(&made, TB_GUI_NAV_BACK);
    step(&made, 0.5, 60.0);
    TB_TEST_REQUIRE(rpg_ui_screen(made.ui) == RPG_SCREEN_MAIN);
    made.state.coins = 1;
    TB_TEST_REQUIRE(tb_widget_invoke(part(&made, RPG_MAIN_LOAD)));
    step(&made, 0.5, 60.0);
    TB_TEST_EXPECT(says(part(&made, RPG_SAVES_TITLE), "Load Game"));
    TB_TEST_EXPECT(focused(&made, part(&made, RPG_SAVES_SLOT)));
    nav(&made, TB_GUI_NAV_ACCEPT);
    nav(&made, TB_GUI_NAV_ACCEPT);
    step(&made, 0.5, 60.0);
    TB_TEST_EXPECT_INT(made.state.coins, ==, 137);
    TB_TEST_EXPECT(rpg_ui_screen(made.ui) == RPG_SCREEN_HUD);
    TB_TEST_EXPECT_UINT(toasts(&made), ==, 1);
    close_game(&made);
}

/* A setting changed in the GUI is the game's at once, and the game's
 * settings put back are the GUI's: the two are kept in step both ways. */
TB_TEST(rpg_screens, settings_and_the_game_follow_one_another)
{
    static game made;

    open_game(&made);
    go(&made, RPG_SCREEN_SETTINGS);
    const tb_widget master = part(&made, RPG_SETTINGS_MASTER);
    TB_TEST_EXPECT_FLOAT_NEAR(number_of(master, "value"), 80.0f, 1e-3);
    TB_TEST_REQUIRE(tb_widget_focus(master));
    nav(&made, TB_GUI_NAV_LEFT);
    TB_TEST_EXPECT_FLOAT_NEAR(made.state.settings.master_volume, 0.75f, 1e-4);
    TB_TEST_REQUIRE(tb_widget_invoke(part(&made, RPG_SETTINGS_SUBTITLES)));
    step(&made, 1.0 / 60.0, 60.0);
    TB_TEST_EXPECT(!made.state.settings.subtitles);
    nav(&made, TB_GUI_NAV_TAB_NEXT);
    TB_TEST_REQUIRE(tb_widget_focus(part(&made, RPG_SETTINGS_QUALITY)));
    nav(&made, TB_GUI_NAV_LEFT);
    TB_TEST_EXPECT_INT(made.state.settings.quality, ==, 1);

    /* Defaults asks, and the controls then show what the game holds. */
    TB_TEST_REQUIRE(tb_widget_invoke(part(&made, RPG_SETTINGS_DEFAULTS)));
    step(&made, 1.0 / 60.0, 60.0);
    nav(&made, TB_GUI_NAV_ACCEPT);
    TB_TEST_EXPECT_FLOAT_NEAR(made.state.settings.master_volume, 0.8f, 1e-4);
    TB_TEST_EXPECT(made.state.settings.subtitles);
    TB_TEST_EXPECT_FLOAT_NEAR(number_of(master, "value"), 80.0f, 1e-3);
    TB_TEST_EXPECT_UINT(tb_segmented_current(part(&made, RPG_SETTINGS_QUALITY)), ==, 2);
    close_game(&made);
}

/* ---------------------------------------------------------------------------
 * Transitions.
 * ------------------------------------------------------------------------- */

/* Each screen gives way to the next over a quarter of a second, the same at
 * 30 frames a second as at 144: both are seen while it runs, and once it
 * has run the one left is hidden, the one come to is whole, and nothing
 * moves. No widget is made or destroyed for it. */
TB_TEST(rpg_screens, screens_give_way_to_one_another_and_nothing_is_made)
{
    static const rpg_screen route[] = {RPG_SCREEN_SETTINGS, RPG_SCREEN_MAIN,   RPG_SCREEN_SAVES,
                                       RPG_SCREEN_MAIN,     RPG_SCREEN_HUD,    RPG_SCREEN_INVENTORY,
                                       RPG_SCREEN_HUD,      RPG_SCREEN_SKILLS, RPG_SCREEN_JOURNAL,
                                       RPG_SCREEN_HUD,      RPG_SCREEN_MAIN};
    static const double rates[] = {30.0, 144.0};

    for (size_t rate = 0; rate < COUNT_OF(rates); rate++)
    {
        static game made;
        open_game(&made);
        const size_t widgets = stats_of(&made).widgets;
        rpg_screen from = RPG_SCREEN_MAIN;

        for (size_t leg = 0; leg < COUNT_OF(route); leg++)
        {
            const rpg_screen to = route[leg];
            const tb_widget out = rpg_ui_screen_widget(made.ui, from);
            const tb_widget in = rpg_ui_screen_widget(made.ui, to);

            rpg_ui_show(made.ui, to);
            TB_TEST_EXPECT(rpg_ui_screen(made.ui) == to);
            step(&made, RPG_UI_TRANSITION * 0.5, rates[rate]);
            /* Half way: both are there, and something moves. */
            TB_TEST_EXPECT(tb_widget_visible(out));
            TB_TEST_EXPECT(tb_widget_visible(in));
            TB_TEST_EXPECT_UINT(tb_gui_animation_count(made.fixture.gui), >, 0);

            step(&made, RPG_UI_TRANSITION * 0.5 + 0.1, rates[rate]);
            TB_TEST_EXPECT_UINT(tb_gui_animation_count(made.fixture.gui), ==, 0);
            TB_TEST_EXPECT(tb_widget_visible(in));
            TB_TEST_EXPECT_FLOAT_NEAR(number_of(in, "opacity"), 1.0f, 1e-5);
            TB_TEST_EXPECT_FLOAT_NEAR(number_of(in, "scale"), 1.0f, 1e-5);
            /* The game stays behind a panel; everything else left is gone. */
            const bool behind = from == RPG_SCREEN_HUD && to != RPG_SCREEN_MAIN;
            TB_TEST_EXPECT(tb_widget_visible(out) == behind);
            TB_TEST_EXPECT_FLOAT_NEAR(number_of(out, "opacity"), 1.0f, 1e-5);
            TB_TEST_EXPECT(tb_widget_alive(stats_of(&made).focus));
            TB_TEST_EXPECT_UINT(stats_of(&made).widgets, ==, widgets);
            from = to;
        }
        /* From a panel straight to another, the game is still behind. */
        go(&made, RPG_SCREEN_HUD);
        go(&made, RPG_SCREEN_SKILLS);
        TB_TEST_EXPECT(tb_widget_visible(rpg_ui_screen_widget(made.ui, RPG_SCREEN_HUD)));
        TB_TEST_EXPECT(focused(&made, part(&made, RPG_TREE)));
        close_game(&made);
    }
}

/* The game's keys open its screens and close them, and are not the menus'. */
TB_TEST(rpg_screens, the_game_s_keys_open_and_close_its_screens)
{
    static game made;

    open_game(&made);
    TB_TEST_EXPECT(!rpg_ui_key(made.ui, TB_KEY_I));
    TB_TEST_EXPECT(rpg_ui_screen(made.ui) == RPG_SCREEN_MAIN);
    go(&made, RPG_SCREEN_HUD);
    TB_TEST_EXPECT(rpg_ui_key(made.ui, TB_KEY_I));
    step(&made, 0.5, 60.0);
    TB_TEST_EXPECT(rpg_ui_screen(made.ui) == RPG_SCREEN_INVENTORY);
    /* The menu is reached from the game, not from a panel. */
    TB_TEST_EXPECT(rpg_ui_key(made.ui, TB_KEY_M));
    TB_TEST_EXPECT(rpg_ui_screen(made.ui) == RPG_SCREEN_INVENTORY);
    TB_TEST_EXPECT(rpg_ui_key(made.ui, TB_KEY_I));
    step(&made, 0.5, 60.0);
    TB_TEST_EXPECT(rpg_ui_screen(made.ui) == RPG_SCREEN_HUD);
    /* Back where the panel was opened from. */
    TB_TEST_EXPECT(focused(&made, part(&made, RPG_HUD_BAG)));
    TB_TEST_EXPECT(rpg_ui_key(made.ui, TB_KEY_J));
    step(&made, 0.5, 60.0);
    TB_TEST_EXPECT(rpg_ui_screen(made.ui) == RPG_SCREEN_JOURNAL);
    TB_TEST_EXPECT(rpg_ui_key(made.ui, TB_KEY_BACKSPACE));
    step(&made, 0.5, 60.0);
    TB_TEST_EXPECT(rpg_ui_screen(made.ui) == RPG_SCREEN_HUD);
    TB_TEST_EXPECT(!rpg_ui_key(made.ui, TB_KEY_Z));
    close_game(&made);
}

/* ---------------------------------------------------------------------------
 * The inventory.
 * ------------------------------------------------------------------------- */

/* An item dragged to a slot that fits is worn, and the game holds it there;
 * dragged to one that does not, it stays where it was, and the player is
 * told. */
TB_TEST(rpg_screens, an_item_is_dragged_to_a_slot_that_fits_and_refused_by_one_that_does_not)
{
    static game made;

    open_game(&made);
    go(&made, RPG_SCREEN_HUD);
    go(&made, RPG_SCREEN_INVENTORY);
    const tb_widget knife = rpg_ui_bag_slot(made.ui, 0);
    const tb_widget cap = rpg_ui_bag_slot(made.ui, 2);
    TB_TEST_REQUIRE(made.state.bag[0].type == RPG_ITEM_REEDCUTTER);
    TB_TEST_REQUIRE(made.state.bag[2].type == RPG_ITEM_CAP);

    /* While it is dragged, it is the GUI's drag of an item. */
    const tb_vec2 start = gui_middle(tb_widget_rect(knife));
    gui_move(&made.fixture, start.x, start.y);
    gui_press(&made.fixture, TB_MOUSE_BUTTON_LEFT);
    gui_move(&made.fixture, start.x + 9.0f, start.y);
    TB_TEST_REQUIRE(tb_gui_dragging(made.fixture.gui) != NULL);
    TB_TEST_EXPECT_STRING(tb_gui_dragging(made.fixture.gui)->type, ==, "item");
    TB_TEST_EXPECT_STRING(tb_gui_dragging(made.fixture.gui)->text, ==, "Reedcutter");
    TB_TEST_EXPECT(!tb_gui_dragging(made.fixture.gui)->carried);
    const tb_vec2 end = gui_middle(tb_widget_rect(rpg_ui_worn_slot(made.ui, RPG_EQUIP_WEAPON)));
    gui_move(&made.fixture, end.x, end.y);
    gui_release(&made.fixture, TB_MOUSE_BUTTON_LEFT);
    step(&made, 1.0 / 60.0, 60.0);
    TB_TEST_EXPECT(tb_gui_dragging(made.fixture.gui) == NULL);
    TB_TEST_EXPECT_INT(made.state.worn[RPG_EQUIP_WEAPON].type, ==, RPG_ITEM_REEDCUTTER);
    TB_TEST_EXPECT_INT(made.state.bag[0].type, ==, RPG_NO_ITEM);
    TB_TEST_EXPECT_UINT(toasts(&made), ==, 0);

    /* A cap is no shield. */
    drag(&made, cap, rpg_ui_worn_slot(made.ui, RPG_EQUIP_SHIELD));
    TB_TEST_EXPECT_INT(made.state.bag[2].type, ==, RPG_ITEM_CAP);
    TB_TEST_EXPECT_INT(made.state.worn[RPG_EQUIP_SHIELD].type, ==, RPG_NO_ITEM);
    TB_TEST_EXPECT_UINT(toasts(&made), ==, 1);

    /* Taken off again into an empty slot of the bag. */
    drag(&made, rpg_ui_worn_slot(made.ui, RPG_EQUIP_WEAPON), rpg_ui_bag_slot(made.ui, 25));
    TB_TEST_EXPECT_INT(made.state.bag[25].type, ==, RPG_ITEM_REEDCUTTER);
    TB_TEST_EXPECT_INT(made.state.worn[RPG_EQUIP_WEAPON].type, ==, RPG_NO_ITEM);
    /* Let go over nothing, it goes nowhere. */
    drag(&made, cap, part(&made, RPG_BAG_STATS));
    TB_TEST_EXPECT_INT(made.state.bag[2].type, ==, RPG_ITEM_CAP);
    close_game(&made);
}

/* A stack dropped on another of its type is added to it, and what the game
 * changes by itself is what the bag then shows. */
TB_TEST(rpg_screens, stacks_join_and_the_bag_follows_the_game)
{
    static game made;

    open_game(&made);
    go(&made, RPG_SCREEN_HUD);
    go(&made, RPG_SCREEN_INVENTORY);
    TB_TEST_REQUIRE(made.state.bag[5].type == RPG_ITEM_TONIC && made.state.bag[5].count == 5);
    made.state.bag[20] = TB_LITERAL(rpg_stack){RPG_ITEM_TONIC, 3};
    made.state.items_version++;
    step(&made, 1.0 / 60.0, 60.0);
    drag(&made, rpg_ui_bag_slot(made.ui, 20), rpg_ui_bag_slot(made.ui, 5));
    TB_TEST_EXPECT_INT(made.state.bag[5].count, ==, 8);
    TB_TEST_EXPECT_INT(made.state.bag[20].type, ==, RPG_NO_ITEM);

    /* The numbers under what is worn are the game's: they change when it
     * does, without the GUI being told. */
    const size_t before = text_length(part(&made, RPG_BAG_STATS));
    TB_TEST_EXPECT(before > 0);
    TB_TEST_EXPECT(
        says(part(&made, RPG_BAG_STATS), "Attack 1     Defense 0\nWeight 21.5     137 coins"));
    TB_TEST_EXPECT(rpg_equip(&made.state, 0, RPG_EQUIP_WEAPON) == RPG_MOVE_MOVED);
    step(&made, 1.0 / 60.0, 60.0);
    TB_TEST_EXPECT(
        says(part(&made, RPG_BAG_STATS), "Attack 7     Defense 0\nWeight 21.5     137 coins"));
    close_game(&made);
}

/* With a gamepad an item is picked up with Accept, carried by the
 * directions, and put down with Accept: in an empty slot, refused by a
 * slot it does not fit, worn in one it does; and Back lets go of it. */
TB_TEST(rpg_screens, an_item_is_picked_up_carried_and_put_down_with_accept)
{
    static game made;

    open_game(&made);
    go(&made, RPG_SCREEN_HUD);
    go(&made, RPG_SCREEN_INVENTORY);
    TB_TEST_REQUIRE(focused(&made, rpg_ui_bag_slot(made.ui, 0)));
    nav(&made, TB_GUI_NAV_ACCEPT);
    TB_TEST_REQUIRE(tb_gui_dragging(made.fixture.gui) != NULL);
    TB_TEST_EXPECT(tb_gui_dragging(made.fixture.gui)->carried);
    nav_times(&made, TB_GUI_NAV_DOWN, 3);
    TB_TEST_EXPECT(focused(&made, rpg_ui_bag_slot(made.ui, 18)));
    nav(&made, TB_GUI_NAV_ACCEPT);
    TB_TEST_EXPECT(tb_gui_dragging(made.fixture.gui) == NULL);
    TB_TEST_EXPECT_INT(made.state.bag[18].type, ==, RPG_ITEM_REEDCUTTER);
    TB_TEST_EXPECT_INT(made.state.bag[0].type, ==, RPG_NO_ITEM);
    /* An empty slot picks nothing up. */
    nav_times(&made, TB_GUI_NAV_UP, 3);
    nav(&made, TB_GUI_NAV_ACCEPT);
    TB_TEST_EXPECT(tb_gui_dragging(made.fixture.gui) == NULL);

    /* The cap, carried left out of the bag to what is worn. */
    nav_times(&made, TB_GUI_NAV_RIGHT, 2);
    TB_TEST_REQUIRE(focused(&made, rpg_ui_bag_slot(made.ui, 2)));
    nav(&made, TB_GUI_NAV_ACCEPT);
    TB_TEST_REQUIRE(tb_gui_dragging(made.fixture.gui) != NULL);
    nav_times(&made, TB_GUI_NAV_LEFT, 3);
    TB_TEST_REQUIRE(focused(&made, rpg_ui_worn_slot(made.ui, RPG_EQUIP_SHIELD)));
    nav(&made, TB_GUI_NAV_ACCEPT);
    /* Refused: the cap is where it was, the hand is empty, and it is said. */
    TB_TEST_EXPECT(tb_gui_dragging(made.fixture.gui) == NULL);
    TB_TEST_EXPECT_INT(made.state.bag[2].type, ==, RPG_ITEM_CAP);
    TB_TEST_EXPECT_INT(made.state.worn[RPG_EQUIP_SHIELD].type, ==, RPG_NO_ITEM);
    TB_TEST_EXPECT_UINT(toasts(&made), ==, 1);

    /* Again, to the helm's slot. */
    TB_TEST_REQUIRE(tb_widget_focus(rpg_ui_bag_slot(made.ui, 2)));
    nav(&made, TB_GUI_NAV_ACCEPT);
    nav_times(&made, TB_GUI_NAV_LEFT, 4);
    TB_TEST_REQUIRE(focused(&made, rpg_ui_worn_slot(made.ui, RPG_EQUIP_WEAPON)));
    nav(&made, TB_GUI_NAV_DOWN);
    TB_TEST_REQUIRE(focused(&made, rpg_ui_worn_slot(made.ui, RPG_EQUIP_HELM)));
    nav(&made, TB_GUI_NAV_ACCEPT);
    TB_TEST_EXPECT_INT(made.state.worn[RPG_EQUIP_HELM].type, ==, RPG_ITEM_CAP);
    TB_TEST_EXPECT_INT(made.state.bag[2].type, ==, RPG_NO_ITEM);

    /* Back lets go of what is carried, and is not the screen's Back. */
    TB_TEST_REQUIRE(tb_widget_focus(rpg_ui_bag_slot(made.ui, 1)));
    nav(&made, TB_GUI_NAV_ACCEPT);
    TB_TEST_REQUIRE(tb_gui_dragging(made.fixture.gui) != NULL);
    nav(&made, TB_GUI_NAV_BACK);
    TB_TEST_EXPECT(tb_gui_dragging(made.fixture.gui) == NULL);
    TB_TEST_EXPECT(rpg_ui_screen(made.ui) == RPG_SCREEN_INVENTORY);
    TB_TEST_EXPECT_INT(made.state.bag[1].type, ==, RPG_ITEM_BUCKLER);
    nav(&made, TB_GUI_NAV_BACK);
    step(&made, 0.5, 60.0);
    TB_TEST_EXPECT(rpg_ui_screen(made.ui) == RPG_SCREEN_HUD);
    close_game(&made);
}

/* The most opaque ink drawn inside a widget: an icon's lines and circles. */
static float ink_of(const game *made, tb_widget widget)
{
    const tb_canvas_rect rect = tb_widget_rect(widget);
    size_t count = 0;
    const tb_ui_command *const commands = tb_gui_commands(made->fixture.gui, &count);
    float most = 0.0f;

    for (size_t index = 0; index < count; index++)
    {
        const tb_ui_command *const command = &commands[index];
        tb_vec2 at = command->from;
        if (command->type == TB_UI_COMMAND_CIRCLE)
        {
            at = TB_LITERAL(tb_vec2){command->rect.x + command->rect.width * 0.5f,
                                     command->rect.y + command->rect.height * 0.5f};
        }
        else if (command->type != TB_UI_COMMAND_LINE)
        {
            continue;
        }
        if (at.x > rect.x && at.x < rect.x + rect.width && at.y > rect.y &&
            at.y < rect.y + rect.height)
        {
            most = fmaxf(most, command->color.w);
        }
    }
    return most;
}

/* A filter dims what it leaves out and moves nothing; sorting orders the
 * game's bag, and Tidy orders it again by the same. */
TB_TEST(rpg_screens, the_bag_is_filtered_and_sorted)
{
    static game made;

    open_game(&made);
    go(&made, RPG_SCREEN_HUD);
    go(&made, RPG_SCREEN_INVENTORY);
    const tb_widget knife = rpg_ui_bag_slot(made.ui, 0);
    const tb_widget tonic = rpg_ui_bag_slot(made.ui, 5);
    TB_TEST_EXPECT_FLOAT_NEAR(ink_of(&made, knife), 1.0f, 1e-3);
    TB_TEST_EXPECT_FLOAT_NEAR(ink_of(&made, tonic), 1.0f, 1e-3);

    TB_TEST_REQUIRE(tb_widget_focus(part(&made, RPG_BAG_FILTER)));
    nav_times(&made, TB_GUI_NAV_RIGHT, 2);
    TB_TEST_EXPECT_UINT(tb_segmented_current(part(&made, RPG_BAG_FILTER)), ==, RPG_FILTER_SUPPLIES);
    TB_TEST_EXPECT(ink_of(&made, knife) < 0.3f);
    TB_TEST_EXPECT_FLOAT_NEAR(ink_of(&made, tonic), 1.0f, 1e-3);
    TB_TEST_EXPECT_INT(made.state.bag[0].type, ==, RPG_ITEM_REEDCUTTER);
    nav_times(&made, TB_GUI_NAV_LEFT, 2);
    TB_TEST_EXPECT_FLOAT_NEAR(ink_of(&made, knife), 1.0f, 1e-3);

    /* By name: the boots come first. */
    TB_TEST_REQUIRE(tb_widget_focus(part(&made, RPG_BAG_SORT)));
    nav(&made, TB_GUI_NAV_RIGHT);
    TB_TEST_EXPECT_UINT(tb_segmented_current(part(&made, RPG_BAG_SORT)), ==, RPG_SORT_NAME);
    TB_TEST_EXPECT_STRING(rpg_item(made.state.bag[0].type)->name, ==, "Bog Boots");
    TB_TEST_EXPECT_STRING(rpg_item(made.state.bag[1].type)->name, ==, "Bulrush Fiber");
    TB_TEST_EXPECT_INT(made.state.bag[14].type, ==, RPG_NO_ITEM);

    /* Put out of order by hand, and tidied. */
    TB_TEST_EXPECT(rpg_bag_move(&made.state, 0, 29) == RPG_MOVE_MOVED);
    TB_TEST_REQUIRE(tb_widget_focus(part(&made, RPG_BAG_TIDY)));
    nav(&made, TB_GUI_NAV_ACCEPT);
    TB_TEST_EXPECT_STRING(rpg_item(made.state.bag[0].type)->name, ==, "Bog Boots");
    TB_TEST_EXPECT_INT(made.state.bag[29].type, ==, RPG_NO_ITEM);
    close_game(&made);
}

/* A slot's menu, opened as a gamepad's button opens it, uses a supply,
 * wears gear, and throws an item away once the player has said so. */
TB_TEST(rpg_screens, a_slot_s_menu_uses_wears_and_throws_away)
{
    static game made;

    open_game(&made);
    TB_TEST_EXPECT(!rpg_ui_context(made.ui));
    go(&made, RPG_SCREEN_HUD);
    go(&made, RPG_SCREEN_INVENTORY);
    const tb_widget menu = part(&made, RPG_BAG_MENU);

    /* Use: a tonic is drunk. */
    TB_TEST_REQUIRE(tb_widget_focus(rpg_ui_bag_slot(made.ui, 5)));
    TB_TEST_REQUIRE(rpg_ui_context(made.ui));
    step(&made, 1.0 / 60.0, 60.0);
    TB_TEST_EXPECT(tb_widget_equal(stats_of(&made).popup, menu));
    nav(&made, TB_GUI_NAV_DOWN);
    TB_TEST_EXPECT_UINT(tb_menu_active(menu), ==, 0);
    nav(&made, TB_GUI_NAV_ACCEPT);
    TB_TEST_EXPECT(!tb_widget_alive(stats_of(&made).popup));
    TB_TEST_EXPECT_INT(made.state.bag[5].count, ==, 4);
    TB_TEST_EXPECT_FLOAT_NEAR(made.state.health, 94.0f, 1e-3);
    TB_TEST_EXPECT_UINT(toasts(&made), ==, 1);

    /* Wear: the cap goes on. Using it is not offered. */
    TB_TEST_REQUIRE(tb_widget_focus(rpg_ui_bag_slot(made.ui, 2)));
    TB_TEST_REQUIRE(rpg_ui_context(made.ui));
    step(&made, 1.0 / 60.0, 60.0);
    nav(&made, TB_GUI_NAV_DOWN);
    TB_TEST_EXPECT_UINT(tb_menu_active(menu), ==, 1);
    nav(&made, TB_GUI_NAV_ACCEPT);
    TB_TEST_EXPECT_INT(made.state.worn[RPG_EQUIP_HELM].type, ==, RPG_ITEM_CAP);

    /* Throw away: asked first; No keeps it, Yes does not. */
    TB_TEST_REQUIRE(made.state.bag[3].type != RPG_NO_ITEM);
    TB_TEST_REQUIRE(tb_widget_focus(rpg_ui_bag_slot(made.ui, 3)));
    TB_TEST_REQUIRE(rpg_ui_context(made.ui));
    step(&made, 1.0 / 60.0, 60.0);
    TB_TEST_REQUIRE(tb_menu_invoke(menu, 2));
    step(&made, 1.0 / 60.0, 60.0);
    TB_TEST_REQUIRE(tb_widget_alive(stats_of(&made).modal));
    nav(&made, TB_GUI_NAV_BACK);
    TB_TEST_EXPECT(made.state.bag[3].type != RPG_NO_ITEM);
    TB_TEST_REQUIRE(tb_widget_focus(rpg_ui_bag_slot(made.ui, 3)));
    TB_TEST_REQUIRE(rpg_ui_context(made.ui));
    step(&made, 1.0 / 60.0, 60.0);
    TB_TEST_REQUIRE(tb_menu_invoke(menu, 2));
    step(&made, 1.0 / 60.0, 60.0);
    nav(&made, TB_GUI_NAV_ACCEPT);
    TB_TEST_EXPECT_INT(made.state.bag[3].type, ==, RPG_NO_ITEM);
    TB_TEST_EXPECT(focused(&made, rpg_ui_bag_slot(made.ui, 3)));
    /* An empty slot has no menu. */
    TB_TEST_EXPECT(!rpg_ui_context(made.ui));
    close_game(&made);
}

/* An item's card is the tooltip of the slot under the mouse: several lines,
 * of that slot's item, and none for a slot with nothing in it. */
TB_TEST(rpg_screens, an_item_s_card_is_shown_for_the_slot_under_the_mouse)
{
    static game made;

    open_game(&made);
    go(&made, RPG_SCREEN_HUD);
    go(&made, RPG_SCREEN_INVENTORY);
    const tb_widget tip = part(&made, RPG_BAG_TIP);
    const tb_vec2 knife = gui_middle(tb_widget_rect(rpg_ui_bag_slot(made.ui, 0)));
    const tb_vec2 buckler = gui_middle(tb_widget_rect(rpg_ui_bag_slot(made.ui, 1)));
    const tb_vec2 nothing = gui_middle(tb_widget_rect(rpg_ui_bag_slot(made.ui, 22)));

    gui_move(&made.fixture, knife.x, knife.y);
    step(&made, 1.5, 60.0);
    TB_TEST_REQUIRE(tb_widget_is_popup(tip));
    TB_TEST_EXPECT(says(part(&made, RPG_BAG_TIP_NAME), "Reedcutter"));
    TB_TEST_EXPECT(tb_widget_rect(tip).height > 80.0f);
    gui_move(&made.fixture, buckler.x, buckler.y);
    step(&made, 2.0 / 60.0, 60.0);
    TB_TEST_EXPECT(tb_widget_is_popup(tip));
    TB_TEST_EXPECT(says(part(&made, RPG_BAG_TIP_NAME), "Wicker Buckler"));
    gui_move(&made.fixture, nothing.x, nothing.y);
    step(&made, 1.5, 60.0);
    TB_TEST_EXPECT(!tb_widget_is_popup(tip));
    /* Nor for a control that is no slot. */
    const tb_vec2 tidy = gui_middle(tb_widget_rect(part(&made, RPG_BAG_TIDY)));
    gui_move(&made.fixture, tidy.x, tidy.y);
    step(&made, 1.5, 60.0);
    TB_TEST_EXPECT(!tb_widget_is_popup(tip));
    close_game(&made);
}

/* ---------------------------------------------------------------------------
 * The heads-up display.
 * ------------------------------------------------------------------------- */

/* A blow is eased to: the bar is part way a moment later, and there soon
 * after, the same at 30 frames a second as at 144. */
TB_TEST(rpg_screens, the_bars_ease_to_what_the_game_holds)
{
    static const double rates[] = {30.0, 144.0};

    for (size_t rate = 0; rate < COUNT_OF(rates); rate++)
    {
        static game made;
        open_game(&made);
        go(&made, RPG_SCREEN_HUD);
        const tb_widget health = part(&made, RPG_HUD_HEALTH);
        TB_TEST_EXPECT_FLOAT_NEAR(number_of(health, "value"), 64.0f, 1e-3);
        TB_TEST_EXPECT(says(part(&made, RPG_HUD_HEALTH_TEXT), "64 / 100"));

        made.state.health = 30.0f;
        step(&made, 0.15, rates[rate]);
        const float part_way = number_of(health, "value");
        TB_TEST_EXPECT(part_way > 30.5f && part_way < 63.5f);
        TB_TEST_EXPECT(says(part(&made, RPG_HUD_HEALTH_TEXT), "30 / 100"));
        step(&made, 0.6, rates[rate]);
        TB_TEST_EXPECT_FLOAT_NEAR(number_of(health, "value"), 30.0f, 1e-3);
        /* Stamina creeping back is shown as it is, with no chase. */
        made.state.stamina = 80.5f;
        step(&made, 1.0 / rates[rate], rates[rate]);
        TB_TEST_EXPECT_FLOAT_NEAR(number_of(part(&made, RPG_HUD_STAMINA), "value"), 80.5f, 1e-3);
        close_game(&made);
    }
}

/* An ability used shows its cooldown in its ring, which empties as the
 * game's time passes; used again too soon, it says no. */
TB_TEST(rpg_screens, an_ability_s_ring_follows_its_cooldown)
{
    static game made;

    open_game(&made);
    go(&made, RPG_SCREEN_HUD);
    const tb_widget ring = part(&made, RPG_HUD_COOLDOWN);
    TB_TEST_EXPECT_FLOAT_NEAR(number_of(ring, "value"), 0.0f, 1e-5);
    TB_TEST_EXPECT(rpg_ui_key(made.ui, TB_KEY_1));
    step(&made, 1.0 / 60.0, 60.0);
    TB_TEST_EXPECT_FLOAT_NEAR(made.state.abilities[0].remaining, 3.0f, 1e-4);
    TB_TEST_EXPECT_FLOAT_NEAR(number_of(ring, "value"), 3.0f, 1e-4);
    TB_TEST_EXPECT_FLOAT_NEAR(number_of(ring, "maximum"), 3.0f, 1e-4);
    rpg_state_tick(&made.state, 1.25);
    step(&made, 1.0 / 60.0, 60.0);
    TB_TEST_EXPECT_FLOAT_NEAR(number_of(ring, "value"), 1.75f, 1e-4);
    TB_TEST_EXPECT_UINT(toasts(&made), ==, 0);
    /* By the gamepad: its tile has the focus, and Accept uses it. */
    TB_TEST_REQUIRE(tb_widget_focus(part(&made, RPG_HUD_ABILITY)));
    nav(&made, TB_GUI_NAV_ACCEPT);
    TB_TEST_EXPECT_UINT(toasts(&made), ==, 1);
    TB_TEST_EXPECT_FLOAT_NEAR(made.state.abilities[0].remaining, 1.75f, 1e-4);
    rpg_state_tick(&made.state, 5.0);
    step(&made, 1.0 / 60.0, 60.0);
    TB_TEST_EXPECT_FLOAT_NEAR(number_of(ring, "value"), 0.0f, 1e-5);

    /* A supply from the bar: a tonic drunk is one fewer in the bag. */
    TB_TEST_EXPECT(rpg_ui_key(made.ui, TB_KEY_5));
    TB_TEST_EXPECT_INT(made.state.bag[5].count, ==, 4);
    TB_TEST_EXPECT_FLOAT_NEAR(made.state.health, 94.0f, 1e-3);
    close_game(&made);
}

/* What the game says in passing comes, stays a while, and goes; and an
 * effect that wears off leaves the display. */
TB_TEST(rpg_screens, notifications_come_and_go_and_effects_wear_off)
{
    static game made;

    open_game(&made);
    go(&made, RPG_SCREEN_HUD);
    const size_t widgets = stats_of(&made).widgets;
    rpg_ui_notify(made.ui, "Found: Heron Feather");
    rpg_ui_notify(made.ui, "The rain soaks through: Damp");
    TB_TEST_EXPECT_UINT(toasts(&made), ==, 2);
    step(&made, 1.0, 60.0);
    TB_TEST_EXPECT_UINT(toasts(&made), ==, 2);
    step(&made, 4.0, 60.0);
    TB_TEST_EXPECT_UINT(toasts(&made), ==, 0);
    TB_TEST_EXPECT_UINT(stats_of(&made).widgets, ==, widgets);

    TB_TEST_EXPECT(tb_widget_visible(part(&made, RPG_HUD_EFFECT)));
    TB_TEST_EXPECT(tb_widget_visible(part(&made, (rpg_part)(RPG_HUD_EFFECT + 1))));
    TB_TEST_EXPECT(!tb_widget_visible(part(&made, (rpg_part)(RPG_HUD_EFFECT + 2))));
    rpg_state_tick(&made.state, 30.0);
    step(&made, 1.0 / 60.0, 60.0);
    TB_TEST_EXPECT(tb_widget_visible(part(&made, RPG_HUD_EFFECT)));
    TB_TEST_EXPECT(!tb_widget_visible(part(&made, (rpg_part)(RPG_HUD_EFFECT + 1))));
    close_game(&made);
}

/* What only shows lets the mouse through to the game: the bars, the map,
 * the quests, a notification and the empty middle. The bar takes it. */
TB_TEST(rpg_screens, the_mouse_goes_through_what_only_shows)
{
    static const rpg_part quiet[] = {RPG_HUD_VITALS, RPG_HUD_HEALTH, RPG_HUD_MINIMAP,
                                     RPG_HUD_QUESTS, RPG_HUD_EFFECT};
    static game made;

    open_game(&made);
    go(&made, RPG_SCREEN_HUD);
    rpg_ui_notify(made.ui, "Found: Heron Feather");
    step(&made, 0.5, 60.0);
    for (size_t index = 0; index < COUNT_OF(quiet); index++)
    {
        const tb_vec2 middle = gui_middle(tb_widget_rect(part(&made, quiet[index])));
        gui_move(&made.fixture, middle.x, middle.y);
        TB_TEST_EXPECT(!tb_gui_wants_mouse(made.fixture.gui));
    }
    const tb_canvas_rect toast = tb_widget_rect(tb_widget_first_child(part(&made, RPG_HUD_TOASTS)));
    TB_TEST_EXPECT(toast.width > 0.0f);
    gui_move(&made.fixture, toast.x + toast.width * 0.5f, toast.y + toast.height * 0.5f);
    TB_TEST_EXPECT(!tb_gui_wants_mouse(made.fixture.gui));
    gui_move(&made.fixture, 640.0f, 360.0f);
    TB_TEST_EXPECT(!tb_gui_wants_mouse(made.fixture.gui));

    const tb_vec2 bag = gui_middle(tb_widget_rect(part(&made, RPG_HUD_BAG)));
    gui_move(&made.fixture, bag.x, bag.y);
    TB_TEST_EXPECT(tb_gui_wants_mouse(made.fixture.gui));
    /* And a click on it opens the bag. */
    gui_press(&made.fixture, TB_MOUSE_BUTTON_LEFT);
    gui_release(&made.fixture, TB_MOUSE_BUTTON_LEFT);
    step(&made, 0.5, 60.0);
    TB_TEST_EXPECT(rpg_ui_screen(made.ui) == RPG_SCREEN_INVENTORY);
    /* Behind a panel, the game's bar is not clicked through it. */
    gui_move(&made.fixture, bag.x, bag.y);
    TB_TEST_EXPECT(tb_gui_wants_mouse(made.fixture.gui));
    TB_TEST_EXPECT(!tb_widget_equal(stats_of(&made).hovered, part(&made, RPG_HUD_BAG)));
    close_game(&made);
}

/* The display at rest allocates nothing, frame after frame, and neither
 * does the inventory. */
TB_TEST(rpg_screens, the_display_at_rest_allocates_nothing)
{
    static game made;

    open_game(&made);
    go(&made, RPG_SCREEN_HUD);
    step(&made, 1.0, 60.0);
    for (int frame = 0; frame < 30; frame++)
    {
        const size_t before = tb_memory_allocations_made();
        step(&made, 1.0 / 60.0, 60.0);
        TB_TEST_EXPECT_UINT(tb_memory_allocations_made() - before, ==, 0);
    }
    /* A cooldown running is no reason to allocate either. */
    TB_TEST_REQUIRE(rpg_ability_use(&made.state, 3));
    step(&made, 0.2, 60.0);
    for (int frame = 0; frame < 30; frame++)
    {
        rpg_state_tick(&made.state, 1.0 / 60.0);
        const size_t before = tb_memory_allocations_made();
        step(&made, 1.0 / 60.0, 60.0);
        TB_TEST_EXPECT_UINT(tb_memory_allocations_made() - before, ==, 0);
    }
    go(&made, RPG_SCREEN_INVENTORY);
    step(&made, 1.0, 60.0);
    for (int frame = 0; frame < 30; frame++)
    {
        const size_t before = tb_memory_allocations_made();
        step(&made, 1.0 / 60.0, 60.0);
        TB_TEST_EXPECT_UINT(tb_memory_allocations_made() - before, ==, 0);
    }
    close_game(&made);
}

/* ---------------------------------------------------------------------------
 * The skill tree, the journal, and a conversation.
 * ------------------------------------------------------------------------- */

/* The directions walk the tree from skill to skill, Accept learns the one
 * chosen, and past the tree's edge the focus goes on to its buttons. */
TB_TEST(rpg_screens, the_skill_tree_is_walked_and_a_skill_learned)
{
    static game made;

    open_game(&made);
    go(&made, RPG_SCREEN_HUD);
    go(&made, RPG_SCREEN_SKILLS);
    const tb_widget tree = part(&made, RPG_TREE);
    TB_TEST_REQUIRE(focused(&made, tree));
    TB_TEST_EXPECT(says(part(&made, RPG_TREE_NAME), "Marsh Legs"));
    TB_TEST_EXPECT(says(part(&made, RPG_TREE_STATE), "Learned"));
    TB_TEST_EXPECT(says(part(&made, RPG_TREE_POINTS), "3 to spend"));
    nav(&made, TB_GUI_NAV_DOWN);
    TB_TEST_EXPECT(says(part(&made, RPG_TREE_NAME), "Reed Cutter"));
    nav(&made, TB_GUI_NAV_RIGHT);
    TB_TEST_EXPECT(says(part(&made, RPG_TREE_NAME), "Heron's Patience"));
    TB_TEST_EXPECT(says(part(&made, RPG_TREE_STATE), "Can be learned"));
    TB_TEST_EXPECT(focused(&made, tree));
    nav(&made, TB_GUI_NAV_ACCEPT);
    TB_TEST_EXPECT(made.state.skills[2].learned);
    TB_TEST_EXPECT_INT(made.state.skill_points, ==, 2);
    TB_TEST_EXPECT(says(part(&made, RPG_TREE_STATE), "Learned"));
    TB_TEST_EXPECT(says(part(&made, RPG_TREE_POINTS), "2 to spend"));
    TB_TEST_EXPECT_UINT(toasts(&made), ==, 1);

    /* One that is not reached yet says what it requires, and is not learned. */
    nav_times(&made, TB_GUI_NAV_DOWN, 2);
    TB_TEST_EXPECT(says(part(&made, RPG_TREE_STATE), "Requires Still Water"));
    nav(&made, TB_GUI_NAV_ACCEPT);
    TB_TEST_EXPECT(!made.state.skills[8].learned);
    /* Past the last skill on the right, the focus leaves the tree. */
    nav_times(&made, TB_GUI_NAV_RIGHT, 4);
    TB_TEST_EXPECT(!focused(&made, tree));
    TB_TEST_EXPECT(tb_widget_alive(stats_of(&made).focus));

    /* The mouse turns the wheel over it and drags it without choosing. */
    const tb_vec2 corner = {tb_widget_rect(tree).x + 12.0f, tb_widget_rect(tree).y + 12.0f};
    gui_move(&made.fixture, corner.x, corner.y);
    gui_wheel(&made.fixture, 1.0f);
    gui_press(&made.fixture, TB_MOUSE_BUTTON_LEFT);
    gui_move(&made.fixture, corner.x + 40.0f, corner.y + 30.0f);
    gui_release(&made.fixture, TB_MOUSE_BUTTON_LEFT);
    step(&made, 1.0 / 60.0, 60.0);
    TB_TEST_EXPECT(says(part(&made, RPG_TREE_NAME), "Lanternwarden"));
    close_game(&made);
}

/* The journal's list chooses the quest its page shows, and following a
 * quest is the game's to know: the switch and the game agree both ways. */
TB_TEST(rpg_screens, the_journal_shows_the_quest_chosen_and_follows_it)
{
    static game made;

    open_game(&made);
    go(&made, RPG_SCREEN_HUD);
    go(&made, RPG_SCREEN_JOURNAL);
    const tb_widget list = part(&made, RPG_JOURNAL_LIST);
    const tb_widget progress = part(&made, RPG_JOURNAL_PROGRESS);
    TB_TEST_REQUIRE(focused(&made, list));
    TB_TEST_EXPECT(says(part(&made, RPG_JOURNAL_TITLE), "The Ferry Bell"));
    TB_TEST_EXPECT_FLOAT_NEAR(number_of(progress, "value"), 1.0f, 1e-4);
    TB_TEST_EXPECT_FLOAT_NEAR(number_of(progress, "maximum"), 3.0f, 1e-4);
    /* Accept takes the list's keys; down is then the next quest. */
    nav(&made, TB_GUI_NAV_ACCEPT);
    nav(&made, TB_GUI_NAV_DOWN);
    TB_TEST_EXPECT(says(part(&made, RPG_JOURNAL_TITLE), "Red Lumps"));
    TB_TEST_EXPECT_FLOAT_NEAR(number_of(progress, "value"), 3.0f, 1e-4);
    TB_TEST_EXPECT_FLOAT_NEAR(number_of(progress, "maximum"), 6.0f, 1e-4);

    /* The quest moves on while its page is open. */
    (void)rpg_quest_advance(&made.state, 1);
    step(&made, 1.0 / 60.0, 60.0);
    TB_TEST_EXPECT_FLOAT_NEAR(number_of(progress, "value"), 4.0f, 1e-4);

    /* Followed in the game: the switch is on, and turning it tells the game. */
    TB_TEST_EXPECT(made.state.quests[1].tracked);
    TB_TEST_REQUIRE(tb_widget_invoke(part(&made, RPG_JOURNAL_TRACK)));
    TB_TEST_EXPECT(!made.state.quests[1].tracked);
    made.state.quests[1].tracked = true;
    step(&made, 1.0 / 60.0, 60.0);
    TB_TEST_REQUIRE(tb_widget_invoke(part(&made, RPG_JOURNAL_TRACK)));
    TB_TEST_EXPECT(!made.state.quests[1].tracked);
    nav(&made, TB_GUI_NAV_BACK);
    nav(&made, TB_GUI_NAV_BACK);
    step(&made, 0.5, 60.0);
    TB_TEST_EXPECT(rpg_ui_screen(made.ui) == RPG_SCREEN_HUD);
    close_game(&made);
}

/* A line is written a few characters at a time, as many at 30 frames a
 * second as at 144; Accept writes the rest at once; then its choices are
 * offered, and one is taken. */
TB_TEST(rpg_screens, a_conversation_is_written_out_and_its_choices_taken)
{
    static const double rates[] = {30.0, 144.0};
    size_t written[2] = {0};

    for (size_t rate = 0; rate < COUNT_OF(rates); rate++)
    {
        static game made;
        open_game(&made);
        go(&made, RPG_SCREEN_HUD);
        rpg_ui_show(made.ui, RPG_SCREEN_DIALOGUE);
        const tb_widget text = part(&made, RPG_TALK_TEXT);
        const tb_widget first = part(&made, RPG_TALK_CHOICE);
        TB_TEST_EXPECT(says(part(&made, RPG_TALK_SPEAKER), "FERRYMAN ODO"));
        TB_TEST_EXPECT_UINT(text_length(text), ==, 0);
        step(&made, 1.0, rates[rate]);
        written[rate] = text_length(text);
        TB_TEST_EXPECT(written[rate] > 40 && written[rate] < 60);
        TB_TEST_EXPECT(!tb_widget_visible(first));
        TB_TEST_EXPECT(focused(&made, part(&made, RPG_TALK_SKIP)));

        nav(&made, TB_GUI_NAV_ACCEPT);
        TB_TEST_EXPECT(text_length(text) > 120);
        TB_TEST_EXPECT(tb_widget_visible(first));
        TB_TEST_EXPECT(!tb_widget_visible(part(&made, RPG_TALK_SKIP)));
        TB_TEST_EXPECT(focused(&made, first));
        TB_TEST_EXPECT(says(first, "I'll find it."));

        /* The second choice asks, and the ferryman answers. */
        nav(&made, TB_GUI_NAV_DOWN);
        nav(&made, TB_GUI_NAV_ACCEPT);
        TB_TEST_EXPECT(text_length(text) < 10);
        TB_TEST_EXPECT(!tb_widget_visible(first));
        step(&made, 4.0, rates[rate]);
        TB_TEST_EXPECT(says(first, "I'll find it."));
        TB_TEST_EXPECT(!tb_widget_visible(part(&made, (rpg_part)(RPG_TALK_CHOICE + 2))));
        made.state.quests[0].tracked = false;
        nav(&made, TB_GUI_NAV_ACCEPT);
        TB_TEST_EXPECT(made.state.quests[0].tracked);
        TB_TEST_EXPECT_UINT(toasts(&made), ==, 1);

        /* The last line gives something for the road, and parts. */
        nav(&made, TB_GUI_NAV_ACCEPT);
        TB_TEST_EXPECT(says(first, "Thank you."));
        const int32_t eels = made.state.bag[11].count;
        nav(&made, TB_GUI_NAV_ACCEPT);
        step(&made, 0.5, rates[rate]);
        TB_TEST_EXPECT_INT(made.state.bag[11].count, ==, eels + 2);
        TB_TEST_EXPECT(rpg_ui_screen(made.ui) == RPG_SCREEN_HUD);
        close_game(&made);
    }
    TB_TEST_EXPECT(written[0] + 2 >= written[1] && written[1] + 2 >= written[0]);
}

/* ---------------------------------------------------------------------------
 * Every screen, at every resolution.
 * ------------------------------------------------------------------------- */

typedef struct controls
{
    tb_widget widgets[64];
    size_t count;
    size_t taking; /* the first of them take the mouse; the rest only show */
} controls;

static void add(controls *found, tb_widget widget)
{
    TB_TEST_REQUIRE(found->count < COUNT_OF(found->widgets));
    TB_TEST_REQUIRE(tb_widget_alive(widget));
    found->widgets[found->count] = widget;
    found->count++;
}

static void add_parts(controls *found, const game *made, int first, int last)
{
    for (int entry = first; entry <= last; entry++)
    {
        add(found, part(made, (rpg_part)entry));
    }
}

/* The controls a screen shows when it is come to. */
static controls controls_of(const game *made, rpg_screen screen)
{
    controls found = TB_ZERO;

    switch (screen)
    {
    case RPG_SCREEN_MAIN:
        add_parts(&found, made, RPG_MAIN_CONTINUE, RPG_MAIN_QUIT);
        break;
    case RPG_SCREEN_SETTINGS:
        add_parts(&found, made, RPG_SETTINGS_MASTER, RPG_SETTINGS_SUBTITLES);
        add_parts(&found, made, RPG_SETTINGS_DEFAULTS, RPG_SETTINGS_BACK);
        break;
    case RPG_SCREEN_SAVES:
        add_parts(&found, made, RPG_SAVES_SLOT, RPG_SAVES_BACK);
        break;
    case RPG_SCREEN_HUD:
        add_parts(&found, made, RPG_HUD_ABILITY, RPG_HUD_ABILITY + RPG_ABILITIES - 1);
        add_parts(&found, made, RPG_HUD_QUICK, RPG_HUD_MENU);
        found.taking = found.count;
        add(&found, part(made, RPG_HUD_VITALS));
        add(&found, part(made, RPG_HUD_MINIMAP));
        add(&found, part(made, RPG_HUD_QUESTS));
        return found;
    case RPG_SCREEN_INVENTORY:
        for (size_t slot = 0; slot < RPG_BAG_SLOTS; slot++)
        {
            add(&found, rpg_ui_bag_slot(made->ui, slot));
        }
        for (int slot = 0; slot < RPG_EQUIP_COUNT; slot++)
        {
            add(&found, rpg_ui_worn_slot(made->ui, (rpg_equip_slot)slot));
        }
        add_parts(&found, made, RPG_BAG_FILTER, RPG_BAG_CLOSE);
        break;
    case RPG_SCREEN_SKILLS:
        add(&found, part(made, RPG_TREE));
        add(&found, part(made, RPG_TREE_CLOSE));
        break;
    case RPG_SCREEN_JOURNAL:
        add(&found, part(made, RPG_JOURNAL_LIST));
        add(&found, part(made, RPG_JOURNAL_TRACK));
        add(&found, part(made, RPG_JOURNAL_CLOSE));
        break;
    case RPG_SCREEN_DIALOGUE:
        add_parts(&found, made, RPG_TALK_CHOICE, RPG_TALK_CHOICE + 2);
        break;
    case RPG_SCREEN_COUNT:
        break;
    }
    found.taking = found.count;
    return found;
}

static bool overlap(tb_canvas_rect a, tb_canvas_rect b)
{
    const float slack = 0.01f;

    return a.x + a.width > b.x + slack && b.x + b.width > a.x + slack &&
           a.y + a.height > b.y + slack && b.y + b.height > a.y + slack;
}

/* The smallest text drawn, in the frame's pixels. */
static float smallest_text(const game *made)
{
    const float scale = tb_gui_view_of(made->fixture.gui).scale;
    size_t count = 0;
    const tb_ui_command *const commands = tb_gui_commands(made->fixture.gui, &count);
    float least = 1000.0f;

    for (size_t index = 0; index < count; index++)
    {
        if (commands[index].type == TB_UI_COMMAND_TEXT)
        {
            least = fminf(least, commands[index].font_size * scale);
        }
    }
    return least;
}

/* One screen, at the frame the GUI has: every control is inside the frame,
 * no two of them overlap, the mouse at each one's middle reaches it, and no
 * text is too small to read. */
static void check_screen(game *made, rpg_screen screen)
{
    const tb_gui_view view = tb_gui_view_of(made->fixture.gui);
    const controls found = controls_of(made, screen);

    TB_TEST_REQUIRE(found.count > 0);
    for (size_t index = 0; index < found.count; index++)
    {
        const tb_canvas_rect rect = tb_widget_rect(found.widgets[index]);
        TB_TEST_EXPECT(rect.width > 1.0f && rect.height > 1.0f);
        TB_TEST_EXPECT(rect.x >= -0.01f && rect.y >= -0.01f);
        TB_TEST_EXPECT(rect.x + rect.width <= view.size.x + 0.01f);
        TB_TEST_EXPECT(rect.y + rect.height <= view.size.y + 0.01f);
        for (size_t other = index + 1; other < found.count; other++)
        {
            TB_TEST_EXPECT(!overlap(rect, tb_widget_rect(found.widgets[other])));
        }
        if (index < found.taking)
        {
            const tb_vec2 middle = gui_middle(rect);
            gui_move(&made->fixture, middle.x, middle.y);
            const tb_widget hovered = stats_of(made).hovered;
            /* Itself, or a part of it: a list's rows are its own. */
            TB_TEST_EXPECT(tb_widget_equal(hovered, found.widgets[index]) ||
                           tb_widget_equal(tb_widget_parent(hovered), found.widgets[index]));
        }
    }
    gui_move(&made->fixture, -50.0f, -50.0f);
    TB_TEST_EXPECT(smallest_text(made) >= 10.0f);
}

/* Every screen is whole at every frame a player may have: 720p to 4K, 16:10
 * and ultrawide. The design is fitted, so the layout is the same and the
 * display keeps to its corners as the frame widens. */
TB_TEST(rpg_screens, every_screen_is_whole_at_every_resolution)
{
    static const uint32_t frames[][2] = {{1280, 720},  {1920, 1080}, {2560, 1440},
                                         {3840, 2160}, {1920, 1200}, {3440, 1440}};

    for (size_t frame = 0; frame < COUNT_OF(frames); frame++)
    {
        static game made;
        open_game(&made);
        design(&made, frames[frame][0], frames[frame][1]);
        step(&made, 2.0 / 60.0, 60.0);
        const tb_gui_view view = tb_gui_view_of(made.fixture.gui);
        /* The design's 1080 units of height are 720 of the GUI's, whatever
         * the frame; its width is the frame's shape. */
        TB_TEST_EXPECT(view.size.y >= 719.0f);
        TB_TEST_EXPECT(view.size.x >= 1279.0f);

        check_screen(&made, RPG_SCREEN_MAIN);
        go(&made, RPG_SCREEN_SETTINGS);
        check_screen(&made, RPG_SCREEN_SETTINGS);
        go(&made, RPG_SCREEN_MAIN);
        TB_TEST_REQUIRE(tb_widget_invoke(part(&made, RPG_MAIN_SAVE)));
        step(&made, 0.5, 60.0);
        check_screen(&made, RPG_SCREEN_SAVES);
        go(&made, RPG_SCREEN_HUD);
        check_screen(&made, RPG_SCREEN_HUD);
        /* The display keeps to the frame's corners, at any shape. */
        const tb_canvas_rect vitals = tb_widget_rect(part(&made, RPG_HUD_VITALS));
        const tb_canvas_rect map = tb_widget_rect(part(&made, RPG_HUD_MINIMAP));
        const tb_canvas_rect bag = tb_widget_rect(part(&made, RPG_HUD_BAG));
        TB_TEST_EXPECT(vitals.x < 40.0f && vitals.y < 40.0f);
        TB_TEST_EXPECT(map.x + map.width > view.size.x - 60.0f && map.y < 60.0f);
        TB_TEST_EXPECT(bag.y + bag.height > view.size.y - 60.0f);

        go(&made, RPG_SCREEN_INVENTORY);
        check_screen(&made, RPG_SCREEN_INVENTORY);
        go(&made, RPG_SCREEN_HUD);
        go(&made, RPG_SCREEN_SKILLS);
        check_screen(&made, RPG_SCREEN_SKILLS);
        go(&made, RPG_SCREEN_HUD);
        go(&made, RPG_SCREEN_JOURNAL);
        check_screen(&made, RPG_SCREEN_JOURNAL);
        go(&made, RPG_SCREEN_HUD);
        go(&made, RPG_SCREEN_DIALOGUE);
        step(&made, 5.0, 60.0);
        check_screen(&made, RPG_SCREEN_DIALOGUE);
        close_game(&made);
    }
}
