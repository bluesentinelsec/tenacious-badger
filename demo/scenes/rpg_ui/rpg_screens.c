/* The RPG interface: its styles, its screens and the transitions between
 * them, and the menus: the main menu, settings, and saved games. */
#include "rpg_screens_internal.h"

#include "badger/assert.h"
#include "badger/fmt.h"
#include "badger/memory.h"

#include <string.h>

/* ---------------------------------------------------------------------------
 * Styles: what the screens look like, over the look's own.
 * ------------------------------------------------------------------------- */

static void rpg_theme_fill(rpg_ui *ui)
{
    tb_theme *const theme = ui->theme;
    const tb_ui_theme *const palette = tb_gui_theme(ui->gui);
    const tb_vec4 accent = palette->colors[TB_UI_COLOR_ACCENT];
    const tb_vec4 clear = {0.0f, 0.0f, 0.0f, 0.0f};
    const tb_vec4 hairline = {1.0f, 1.0f, 1.0f, 0.10f};

    /* Over the game, which shows through: a menu's ground, a panel on it,
     * and the pieces of the heads-up display. */
    (void)tb_theme_set_color(theme, "Scrim.Frame", "background", 0,
                             TB_LITERAL(tb_vec4){0.02f, 0.03f, 0.05f, 0.66f});
    (void)tb_theme_set_color(theme, "Panel.Frame", "background", 0,
                             TB_LITERAL(tb_vec4){0.09f, 0.11f, 0.14f, 1.0f});
    (void)tb_theme_set_color(theme, "Panel.Frame", "border_color", 0, hairline);
    (void)tb_theme_set_number(theme, "Panel.Frame", "border_width", 0, 1.0f);
    (void)tb_theme_set_number(theme, "Panel.Frame", "radius", 0, 16.0f);
    (void)tb_theme_set_edges(theme, "Panel.Frame", "padding", 0,
                             TB_LITERAL(tb_gui_edges){24.0f, 20.0f, 24.0f, 20.0f});
    /* A question asked is a panel too. */
    (void)tb_theme_set_color(theme, "Dialog.Frame", "background", 0,
                             TB_LITERAL(tb_vec4){0.11f, 0.13f, 0.17f, 1.0f});
    (void)tb_theme_set_color(theme, "Dialog.Frame", "border_color", 0, hairline);
    (void)tb_theme_set_number(theme, "Dialog.Frame", "border_width", 0, 1.0f);
    (void)tb_theme_set_number(theme, "Dialog.Frame", "radius", 0, 16.0f);
    (void)tb_theme_set_color(theme, "Hud.Frame", "background", 0,
                             TB_LITERAL(tb_vec4){0.03f, 0.05f, 0.07f, 0.72f});
    (void)tb_theme_set_color(theme, "Hud.Frame", "border_color", 0,
                             TB_LITERAL(tb_vec4){1.0f, 1.0f, 1.0f, 0.07f});
    (void)tb_theme_set_number(theme, "Hud.Frame", "border_width", 0, 1.0f);
    (void)tb_theme_set_number(theme, "Hud.Frame", "radius", 0, 12.0f);
    (void)tb_theme_set_edges(theme, "Hud.Frame", "padding", 0,
                             TB_LITERAL(tb_gui_edges){12.0f, 10.0f, 12.0f, 10.0f});

    /* A menu's buttons: quiet at rest, and answering the mouse and the
     * focus over a fifth of a second. */
    (void)tb_theme_set_color(theme, "Menu.Button", "background", 0,
                             TB_LITERAL(tb_vec4){1.0f, 1.0f, 1.0f, 0.05f});
    (void)tb_theme_set_color(theme, "Menu.Button", "background", TB_WIDGET_HOVERED,
                             TB_LITERAL(tb_vec4){1.0f, 1.0f, 1.0f, 0.12f});
    (void)tb_theme_set_color(theme, "Menu.Button", "background",
                             TB_WIDGET_HOVERED | TB_WIDGET_PRESSED,
                             TB_LITERAL(tb_vec4){accent.x, accent.y, accent.z, 0.55f});
    (void)tb_theme_set_color(theme, "Menu.Button", "background", TB_WIDGET_FOCUS_VISIBLE,
                             TB_LITERAL(tb_vec4){accent.x, accent.y, accent.z, 0.32f});
    (void)tb_theme_set_color(theme, "Menu.Button", "background", TB_WIDGET_DISABLED, clear);
    (void)tb_theme_set_color(theme, "Menu.Button", "border_color", 0, clear);
    (void)tb_theme_set_number(theme, "Menu.Button", "radius", 0, 10.0f);
    (void)tb_theme_set_number(theme, "Menu.Button", "transition", 0, 0.15f);
    (void)tb_theme_set_edges(theme, "Menu.Button", "padding", 0,
                             TB_LITERAL(tb_gui_edges){18.0f, 9.0f, 18.0f, 9.0f});

    /* Type: a display size for a title, and small capitals' stand-in. */
    (void)tb_theme_set_font(theme, "Display.Label", "font", 0,
                            TB_LITERAL(tb_font_spec){.role = TB_FONT_ROLE_HEADING,
                                                     .weight = TB_FONT_WEIGHT_REGULAR,
                                                     .size = 54.0f});
    (void)tb_theme_set_font(theme, "Eyebrow.Label", "font", 0,
                            TB_LITERAL(tb_font_spec){.role = TB_FONT_ROLE_UI,
                                                     .weight = TB_FONT_WEIGHT_MEDIUM,
                                                     .size = 11.0f});
    (void)tb_theme_set_color(theme, "Eyebrow.Label", "text_color", 0,
                             TB_LITERAL(tb_vec4){accent.x, accent.y, accent.z, 1.0f});
    (void)tb_theme_set_font(theme, "Speech.Label", "font", 0,
                            TB_LITERAL(tb_font_spec){.role = TB_FONT_ROLE_BODY,
                                                     .weight = TB_FONT_WEIGHT_REGULAR,
                                                     .size = 16.0f});

    /* An ability's cooldown is the ring alone, over its tile. */
    (void)tb_theme_set_color(theme, "Cooldown.Radial", "trough_color", 0, clear);
    (void)tb_theme_set_color(theme, "Cooldown.Radial", "fill_color", 0,
                             TB_LITERAL(tb_vec4){1.0f, 1.0f, 1.0f, 0.85f});

    /* A tile: a slot of the bag, an ability. */
    (void)tb_theme_set_color(theme, "Tile", "background", 0,
                             TB_LITERAL(tb_vec4){1.0f, 1.0f, 1.0f, 0.05f});
    (void)tb_theme_set_color(theme, "Tile", "background", TB_WIDGET_HOVERED,
                             TB_LITERAL(tb_vec4){1.0f, 1.0f, 1.0f, 0.12f});
    (void)tb_theme_set_color(theme, "Tile", "background", TB_WIDGET_HOVERED | TB_WIDGET_PRESSED,
                             TB_LITERAL(tb_vec4){1.0f, 1.0f, 1.0f, 0.18f});
    (void)tb_theme_set_color(theme, "Tile", "border_color", 0, hairline);
    (void)tb_theme_set_color(theme, "Tile", "border_color", TB_WIDGET_FOCUS_VISIBLE, accent);
    (void)tb_theme_set_number(theme, "Tile", "border_width", 0, 1.0f);
    (void)tb_theme_set_number(theme, "Tile", "border_width", TB_WIDGET_FOCUS_VISIBLE, 2.0f);
    (void)tb_theme_set_number(theme, "Tile", "radius", 0, 10.0f);
    (void)tb_theme_set_number(theme, "Tile", "transition", 0, 0.15f);
    (void)tb_theme_set_color(theme, "Tile", "text_color", 0, palette->colors[TB_UI_COLOR_TEXT]);
}

/* ---------------------------------------------------------------------------
 * What every screen is made with.
 * ------------------------------------------------------------------------- */

static void rpg_on_back(const tb_gui_event *event, void *user)
{
    rpg_ui_back((rpg_ui *)user);
    tb_gui_accept_event(event);
}

tb_widget rpg_screen_frame(rpg_ui *ui, rpg_screen screen, const char *style)
{
    const tb_widget frame =
        tb_frame(tb_gui_root(ui->gui), TB_TEMPORARY(tb_frame_desc, .background = style != NULL));

    if (style != NULL)
    {
        tb_widget_set_style(frame, style);
    }
    (void)tb_grid(frame, TB_TEMPORARY(tb_grid_options, .sticky = TB_STICKY_NSEW));
    tb_widget_set_visible(frame, false);
    (void)tb_bind(frame, TB_GUI_EVENT_BACK, rpg_on_back, ui);
    ui->screens[screen] = frame;
    return frame;
}

tb_widget rpg_text(tb_widget parent, const char *text, const char *style)
{
    const tb_widget label = tb_label(parent, TB_TEMPORARY(tb_label_desc, .text = text));

    if (style != NULL)
    {
        tb_widget_set_style(label, style);
    }
    return label;
}

tb_widget rpg_button(rpg_ui *ui, tb_widget parent, const char *text, tb_gui_callback *command)
{
    const tb_widget button = tb_button(
        parent, TB_TEMPORARY(tb_button_desc, .text = text, .command = command, .user = ui));

    tb_widget_set_style(button, "Menu.Button");
    return button;
}

/* A panel in the middle of a screen, with its title in its first row. */
static tb_widget rpg_panel(tb_widget screen, const char *title, tb_widget *title_label)
{
    const tb_widget panel =
        tb_frame(screen, TB_TEMPORARY(tb_frame_desc, .background = true, .border = true));
    const tb_widget label = rpg_text(panel, title, "Title.Label");

    tb_widget_set_style(panel, "Panel.Frame");
    (void)tb_grid_row_configure(screen, 0, TB_TEMPORARY(tb_grid_track, .weight = 1.0f));
    (void)tb_grid_column_configure(screen, 0, TB_TEMPORARY(tb_grid_track, .weight = 1.0f));
    (void)tb_grid(panel, NULL);
    (void)tb_grid(label, TB_TEMPORARY(tb_grid_options, .column_span = 2, .sticky = TB_STICKY_W,
                                      .pady = {0.0f, RPG_GROUP_GAP}));
    if (title_label != NULL)
    {
        *title_label = label;
    }
    return panel;
}

/* ---------------------------------------------------------------------------
 * Going from one screen to another.
 * ------------------------------------------------------------------------- */

static bool rpg_is_menu(rpg_screen screen)
{
    return screen == RPG_SCREEN_MAIN || screen == RPG_SCREEN_SETTINGS || screen == RPG_SCREEN_SAVES;
}

static bool rpg_is_panel(rpg_screen screen)
{
    return screen == RPG_SCREEN_INVENTORY || screen == RPG_SCREEN_SKILLS ||
           screen == RPG_SCREEN_JOURNAL || screen == RPG_SCREEN_DIALOGUE;
}

rpg_screen rpg_ui_screen(const rpg_ui *ui)
{
    return ui->screen;
}

tb_widget rpg_ui_screen_widget(const rpg_ui *ui, rpg_screen screen)
{
    return screen < RPG_SCREEN_COUNT ? ui->screens[screen] : TB_WIDGET_NONE;
}

tb_widget rpg_ui_part(const rpg_ui *ui, rpg_part part)
{
    return part < RPG_PART_COUNT ? ui->parts[part] : TB_WIDGET_NONE;
}

bool rpg_ui_quit_asked(const rpg_ui *ui)
{
    return ui->quit_asked;
}

void rpg_ui_show(rpg_ui *ui, rpg_screen screen)
{
    const rpg_screen from = ui->screen;
    const tb_widget hud = ui->screens[RPG_SCREEN_HUD];
    tb_widget out = ui->screens[from];
    tb_widget in = screen < RPG_SCREEN_COUNT ? ui->screens[screen] : TB_WIDGET_NONE;
    tb_gui_transition how = TB_GUI_TRANSITION_FADE;
    tb_gui_stats stats = {0};

    if (screen >= RPG_SCREEN_COUNT || screen == from)
    {
        return;
    }
    tb_gui_cancel_drag(ui->gui);
    tb_gui_stats_of(ui->gui, &stats);
    if (rpg_is_menu(from) && rpg_is_menu(screen))
    {
        /* Deeper into the menus from the right; back out to the left. */
        how = screen == RPG_SCREEN_MAIN ? TB_GUI_TRANSITION_RIGHT : TB_GUI_TRANSITION_LEFT;
    }
    else if (from == RPG_SCREEN_HUD && rpg_is_panel(screen))
    {
        /* A panel comes up over the game, which stays behind it. */
        out = TB_WIDGET_NONE;
        how = TB_GUI_TRANSITION_UP;
        ui->opener = stats.focus;
    }
    else if (rpg_is_panel(from) && screen == RPG_SCREEN_HUD)
    {
        in = TB_WIDGET_NONE;
        how = TB_GUI_TRANSITION_DOWN;
    }
    else if (rpg_is_menu(from) && screen == RPG_SCREEN_HUD)
    {
        how = TB_GUI_TRANSITION_ZOOM;
    }
    else if (rpg_is_panel(from) && rpg_is_menu(screen))
    {
        (void)tb_gui_transition_between(hud, TB_WIDGET_NONE, TB_GUI_TRANSITION_FADE,
                                        RPG_UI_TRANSITION);
    }
    else if (rpg_is_menu(from) && rpg_is_panel(screen))
    {
        (void)tb_gui_transition_between(TB_WIDGET_NONE, hud, TB_GUI_TRANSITION_FADE,
                                        RPG_UI_TRANSITION);
    }
    ui->screen = screen;
    (void)tb_gui_transition_between(out, in, how, RPG_UI_TRANSITION);

    /* What a screen shows when it comes. */
    if (screen == RPG_SCREEN_SAVES)
    {
        rpg_ui_list_saves(ui);
    }
    else if (screen == RPG_SCREEN_SETTINGS)
    {
        rpg_ui_follow_settings(ui);
    }
    else if (screen == RPG_SCREEN_DIALOGUE)
    {
        rpg_ui_talk(ui);
    }
    /* The focus goes with the player: to the screen's first control, or
     * back to the control the panel was opened from. */
    if (screen == RPG_SCREEN_HUD && rpg_is_panel(from) && tb_widget_focus(ui->opener))
    {
        (void)tb_widget_engage(ui->opener, false);
        return;
    }
    (void)tb_widget_focus_default(ui->screens[screen]);
}

void rpg_ui_back(rpg_ui *ui)
{
    if (ui->screen == RPG_SCREEN_SETTINGS || ui->screen == RPG_SCREEN_SAVES)
    {
        rpg_ui_show(ui, RPG_SCREEN_MAIN);
    }
    else if (rpg_is_panel(ui->screen))
    {
        rpg_ui_show(ui, RPG_SCREEN_HUD);
    }
}

static void rpg_on_close(const tb_gui_event *event, void *user)
{
    (void)event;
    rpg_ui_back((rpg_ui *)user);
}

/* ---------------------------------------------------------------------------
 * The main menu.
 * ------------------------------------------------------------------------- */

static void rpg_on_continue(const tb_gui_event *event, void *user)
{
    (void)event;
    rpg_ui_show((rpg_ui *)user, RPG_SCREEN_HUD);
}

/* A new game keeps what is the player's, not the game's: the settings, and
 * the saved games. */
static void rpg_new_game(tb_message_result result, void *user)
{
    rpg_ui *const ui = (rpg_ui *)user;
    static rpg_save kept[RPG_SAVES];

    if (result != TB_MESSAGE_RESULT_YES)
    {
        return;
    }
    const rpg_settings settings = ui->state->settings;
    memcpy(kept, ui->state->saves, sizeof(kept));
    rpg_state_init(ui->state);
    ui->state->settings = settings;
    memcpy(ui->state->saves, kept, sizeof(kept));
    rpg_ui_show(ui, RPG_SCREEN_HUD);
    rpg_ui_notify(ui, "A new game begins.");
}

static void rpg_on_new(const tb_gui_event *event, void *user)
{
    rpg_ui *const ui = (rpg_ui *)user;

    (void)event;
    (void)tb_gui_message_box(ui->gui, "Begin a new game?",
                             "The game in play is lost unless it was saved.", TB_MESSAGE_YES_NO,
                             rpg_new_game, ui);
}

static void rpg_on_save(const tb_gui_event *event, void *user)
{
    rpg_ui *const ui = (rpg_ui *)user;

    (void)event;
    ui->saving = true;
    rpg_ui_show(ui, RPG_SCREEN_SAVES);
}

static void rpg_on_load(const tb_gui_event *event, void *user)
{
    rpg_ui *const ui = (rpg_ui *)user;

    (void)event;
    ui->saving = false;
    rpg_ui_show(ui, RPG_SCREEN_SAVES);
}

static void rpg_on_settings(const tb_gui_event *event, void *user)
{
    (void)event;
    rpg_ui_show((rpg_ui *)user, RPG_SCREEN_SETTINGS);
}

static void rpg_quit(tb_message_result result, void *user)
{
    rpg_ui *const ui = (rpg_ui *)user;

    ui->quit_asked = result == TB_MESSAGE_RESULT_YES;
}

static void rpg_on_quit(const tb_gui_event *event, void *user)
{
    rpg_ui *const ui = (rpg_ui *)user;

    (void)event;
    (void)tb_gui_message_box(ui->gui, "Leave the Lowmarsh?",
                             "The game in play is lost unless it was saved.", TB_MESSAGE_YES_NO,
                             rpg_quit, ui);
}

static void rpg_build_main(rpg_ui *ui)
{
    static const struct
    {
        rpg_part part;
        const char *text;
        tb_gui_callback *command;
    } entries[] = {
        {RPG_MAIN_CONTINUE, "Continue", rpg_on_continue}, {RPG_MAIN_NEW, "New Game", rpg_on_new},
        {RPG_MAIN_SAVE, "Save Game", rpg_on_save},        {RPG_MAIN_LOAD, "Load Game", rpg_on_load},
        {RPG_MAIN_SETTINGS, "Settings", rpg_on_settings}, {RPG_MAIN_QUIT, "Quit", rpg_on_quit}};
    const tb_widget screen = rpg_screen_frame(ui, RPG_SCREEN_MAIN, "Scrim.Frame");
    const tb_widget column = tb_frame(screen, NULL);
    const tb_widget eyebrow = rpg_text(column, "A TALE OF THE LONG CAUSEWAY", "Eyebrow.Label");
    const tb_widget title = rpg_text(column, "Lowmarsh", "Display.Label");
    const tb_widget line =
        rpg_text(column, "The bell is quiet. The lanterns are out.", "Secondary.Label");
    const tb_widget foot =
        rpg_text(screen, "Arrows or a gamepad to move.  Enter to choose.  Backspace to go back.",
                 "Caption.Label");
    const tb_gui_value first = tb_gui_bool(true);

    /* The menu down the left third, as a title screen has it; the game
     * shows through the rest. */
    (void)tb_grid_row_configure(screen, 0, TB_TEMPORARY(tb_grid_track, .weight = 1.0f));
    (void)tb_grid_column_configure(screen, 1, TB_TEMPORARY(tb_grid_track, .weight = 1.0f));
    (void)tb_grid(column,
                  TB_TEMPORARY(tb_grid_options, .sticky = TB_STICKY_W,
                               .padx = {RPG_MARGIN * 3.0f, 0.0f}, .pady = {RPG_MARGIN, 0.0f}));
    (void)tb_grid(foot, TB_TEMPORARY(tb_grid_options, .row = 1, .column_span = 2,
                                     .sticky = TB_STICKY_W, .padx = {RPG_MARGIN * 3.0f, RPG_MARGIN},
                                     .pady = {0.0f, RPG_MARGIN}));
    (void)tb_grid_column_configure(column, 0, TB_TEMPORARY(tb_grid_track, .minsize = 300.0f));
    (void)tb_grid(eyebrow, TB_TEMPORARY(tb_grid_options, .row = 0, .sticky = TB_STICKY_W));
    (void)tb_grid(title, TB_TEMPORARY(tb_grid_options, .row = 1, .sticky = TB_STICKY_W));
    (void)tb_grid(line, TB_TEMPORARY(tb_grid_options, .row = 2, .sticky = TB_STICKY_W,
                                     .pady = {0.0f, RPG_GROUP_GAP * 1.5f}));
    for (size_t entry = 0; entry < RPG_COUNT_OF(entries); entry++)
    {
        const tb_widget button =
            rpg_button(ui, column, entries[entry].text, entries[entry].command);
        (void)tb_grid(button, TB_TEMPORARY(tb_grid_options, .row = (int32_t)entry + 3,
                                           .sticky = TB_STICKY_EW, .pady = {0.0f, RPG_GAP}));
        ui->parts[entries[entry].part] = button;
    }
    (void)tb_widget_set(ui->parts[RPG_MAIN_CONTINUE], "default_focus", &first);
}

/* ---------------------------------------------------------------------------
 * Settings.
 * ------------------------------------------------------------------------- */

static tb_var rpg_setting(const rpg_ui *ui, rpg_part part)
{
    return ui->settings[part - RPG_SETTINGS_MASTER];
}

/* A setting changed in the GUI: the game is told. */
static void rpg_on_setting(tb_var var, void *user)
{
    rpg_ui *const ui = (rpg_ui *)user;
    rpg_settings *const settings = &ui->state->settings;

    (void)var;
    if (ui->settings_following)
    {
        return;
    }
    settings->master_volume = (float)tb_var_get_float(rpg_setting(ui, RPG_SETTINGS_MASTER)) * 0.01f;
    settings->music_volume = (float)tb_var_get_float(rpg_setting(ui, RPG_SETTINGS_MUSIC)) * 0.01f;
    settings->effects_volume =
        (float)tb_var_get_float(rpg_setting(ui, RPG_SETTINGS_EFFECTS)) * 0.01f;
    settings->subtitles = tb_var_get_bool(rpg_setting(ui, RPG_SETTINGS_SUBTITLES));
    settings->fullscreen = tb_var_get_bool(rpg_setting(ui, RPG_SETTINGS_FULLSCREEN));
    settings->vsync = tb_var_get_bool(rpg_setting(ui, RPG_SETTINGS_VSYNC));
    settings->quality = tb_var_get_int(rpg_setting(ui, RPG_SETTINGS_QUALITY));
    settings->brightness =
        (float)tb_var_get_float(rpg_setting(ui, RPG_SETTINGS_BRIGHTNESS)) * 0.01f;
    settings->sensitivity =
        (float)tb_var_get_float(rpg_setting(ui, RPG_SETTINGS_SENSITIVITY)) * 0.01f;
    settings->invert_look = tb_var_get_bool(rpg_setting(ui, RPG_SETTINGS_INVERT));
    settings->vibration = tb_var_get_bool(rpg_setting(ui, RPG_SETTINGS_VIBRATION));
}

void rpg_ui_follow_settings(rpg_ui *ui)
{
    const rpg_settings *const settings = &ui->state->settings;

    ui->settings_following = true;
    (void)tb_var_set_float(rpg_setting(ui, RPG_SETTINGS_MASTER),
                           (double)settings->master_volume * 100.0);
    (void)tb_var_set_float(rpg_setting(ui, RPG_SETTINGS_MUSIC),
                           (double)settings->music_volume * 100.0);
    (void)tb_var_set_float(rpg_setting(ui, RPG_SETTINGS_EFFECTS),
                           (double)settings->effects_volume * 100.0);
    (void)tb_var_set_bool(rpg_setting(ui, RPG_SETTINGS_SUBTITLES), settings->subtitles);
    (void)tb_var_set_bool(rpg_setting(ui, RPG_SETTINGS_FULLSCREEN), settings->fullscreen);
    (void)tb_var_set_bool(rpg_setting(ui, RPG_SETTINGS_VSYNC), settings->vsync);
    (void)tb_var_set_int(rpg_setting(ui, RPG_SETTINGS_QUALITY), settings->quality);
    (void)tb_var_set_float(rpg_setting(ui, RPG_SETTINGS_BRIGHTNESS),
                           (double)settings->brightness * 100.0);
    (void)tb_var_set_float(rpg_setting(ui, RPG_SETTINGS_SENSITIVITY),
                           (double)settings->sensitivity * 100.0);
    (void)tb_var_set_bool(rpg_setting(ui, RPG_SETTINGS_INVERT), settings->invert_look);
    (void)tb_var_set_bool(rpg_setting(ui, RPG_SETTINGS_VIBRATION), settings->vibration);
    ui->settings_following = false;
}

static void rpg_defaults(tb_message_result result, void *user)
{
    rpg_ui *const ui = (rpg_ui *)user;

    if (result == TB_MESSAGE_RESULT_YES)
    {
        ui->state->settings = rpg_settings_default();
        rpg_ui_follow_settings(ui);
    }
}

static void rpg_on_defaults(const tb_gui_event *event, void *user)
{
    rpg_ui *const ui = (rpg_ui *)user;

    (void)event;
    (void)tb_gui_message_box(ui->gui, "Restore the defaults?",
                             "Every setting on all three pages goes back to what it was at first.",
                             TB_MESSAGE_YES_NO, rpg_defaults, ui);
}

/* The shoulder buttons turn the pages wherever the focus is on the screen,
 * not only inside the notebook, which takes them itself there. */
static void rpg_on_settings_key(const tb_gui_event *event, void *user)
{
    rpg_ui *const ui = (rpg_ui *)user;
    const tb_widget tabs = ui->parts[RPG_SETTINGS_TABS];
    const size_t pages = 3;
    const size_t shown = tb_notebook_selected(tabs);

    if (event->key != TB_KEY_TAB || (event->modifiers & TB_MODIFIER_CONTROL) == 0 || shown >= pages)
    {
        return;
    }
    const bool back = (event->modifiers & TB_MODIFIER_SHIFT) != 0;
    (void)tb_notebook_select(tabs, back ? (shown + pages - 1) % pages : (shown + 1) % pages);
    tb_gui_accept_event(event);
}

/* A page of settings: a name on the left of each row, its control on the
 * right. */
static tb_widget rpg_settings_page(tb_widget notebook, const char *title)
{
    const tb_widget page = tb_frame(notebook, TB_TEMPORARY(tb_frame_desc, .padding = 16.0f));

    (void)tb_grid_column_configure(page, 0, TB_TEMPORARY(tb_grid_track, .minsize = 200.0f));
    (void)tb_grid_column_configure(page, 1,
                                   TB_TEMPORARY(tb_grid_track, .weight = 1.0f, .minsize = 300.0f));
    (void)tb_notebook_add(notebook, page, title);
    return page;
}

static void rpg_setting_row(rpg_ui *ui, tb_widget page, int32_t row, const char *name,
                            tb_widget control, rpg_part part)
{
    const tb_widget label = tb_label(page, TB_TEMPORARY(tb_label_desc, .text = name));

    (void)tb_grid(label, TB_TEMPORARY(tb_grid_options, .row = row, .sticky = TB_STICKY_W,
                                      .pady = {RPG_GAP, RPG_GAP}));
    (void)tb_grid(control, TB_TEMPORARY(tb_grid_options, .row = row, .column = 1,
                                        .sticky = TB_STICKY_W, .pady = {RPG_GAP, RPG_GAP}));
    ui->parts[part] = control;
}

static tb_widget rpg_percent(rpg_ui *ui, tb_widget page, rpg_part part, float from, float to)
{
    return tb_scale(page, TB_TEMPORARY(tb_scale_desc, .variable = rpg_setting(ui, part),
                                       .from = from, .to = to, .resolution = 5.0f, .length = 240.0f,
                                       .show_value = true, .format = "%.0f%%"));
}

static void rpg_build_settings(rpg_ui *ui)
{
    const tb_widget screen = rpg_screen_frame(ui, RPG_SCREEN_SETTINGS, "Scrim.Frame");
    const tb_widget panel = rpg_panel(screen, "Settings", NULL);
    const tb_widget tabs = tb_notebook(panel, NULL);
    const tb_widget audio = rpg_settings_page(tabs, "Audio");
    const tb_widget video = rpg_settings_page(tabs, "Video");
    const tb_widget controls = rpg_settings_page(tabs, "Controls");
    const tb_widget defaults = rpg_button(ui, panel, "Defaults", rpg_on_defaults);
    const tb_widget back = rpg_button(ui, panel, "Back", rpg_on_close);

    for (size_t setting = 0; setting < RPG_COUNT_OF(ui->settings); setting++)
    {
        const rpg_part part = (rpg_part)(RPG_SETTINGS_MASTER + setting);
        const bool number = part == RPG_SETTINGS_MASTER || part == RPG_SETTINGS_MUSIC ||
                            part == RPG_SETTINGS_EFFECTS || part == RPG_SETTINGS_BRIGHTNESS ||
                            part == RPG_SETTINGS_SENSITIVITY;
        if (part == RPG_SETTINGS_QUALITY)
        {
            ui->settings[setting] = tb_var_int(ui->gui, 0);
        }
        else if (number)
        {
            ui->settings[setting] = tb_var_float(ui->gui, 0.0);
        }
        else
        {
            ui->settings[setting] = tb_var_bool(ui->gui, false);
        }
    }
    rpg_ui_follow_settings(ui);
    for (size_t setting = 0; setting < RPG_COUNT_OF(ui->settings); setting++)
    {
        (void)tb_var_trace(ui->settings[setting], rpg_on_setting, ui);
    }

    ui->parts[RPG_SETTINGS_TABS] = tabs;
    (void)tb_bind(screen, TB_GUI_EVENT_KEY, rpg_on_settings_key, ui);
    (void)tb_grid(
        tabs, TB_TEMPORARY(tb_grid_options, .row = 1, .column_span = 2, .sticky = TB_STICKY_NSEW));
    (void)tb_grid_column_configure(panel, 1, TB_TEMPORARY(tb_grid_track, .weight = 1.0f));
    (void)tb_grid(defaults, TB_TEMPORARY(tb_grid_options, .row = 2, .sticky = TB_STICKY_W,
                                         .pady = {RPG_GROUP_GAP, 0.0f}));
    (void)tb_grid(back, TB_TEMPORARY(tb_grid_options, .row = 2, .column = 1, .sticky = TB_STICKY_E,
                                     .pady = {RPG_GROUP_GAP, 0.0f}));
    ui->parts[RPG_SETTINGS_DEFAULTS] = defaults;
    ui->parts[RPG_SETTINGS_BACK] = back;

    rpg_setting_row(ui, audio, 0, "Master volume",
                    rpg_percent(ui, audio, RPG_SETTINGS_MASTER, 0.0f, 100.0f), RPG_SETTINGS_MASTER);
    rpg_setting_row(ui, audio, 1, "Music", rpg_percent(ui, audio, RPG_SETTINGS_MUSIC, 0.0f, 100.0f),
                    RPG_SETTINGS_MUSIC);
    rpg_setting_row(ui, audio, 2, "Effects",
                    rpg_percent(ui, audio, RPG_SETTINGS_EFFECTS, 0.0f, 100.0f),
                    RPG_SETTINGS_EFFECTS);
    rpg_setting_row(ui, audio, 3, "Subtitles",
                    tb_switch(audio, TB_TEMPORARY(tb_switch_desc, .variable = rpg_setting(
                                                                      ui, RPG_SETTINGS_SUBTITLES))),
                    RPG_SETTINGS_SUBTITLES);

    rpg_setting_row(
        ui, video, 0, "Fullscreen",
        tb_switch(video, TB_TEMPORARY(tb_switch_desc,
                                      .variable = rpg_setting(ui, RPG_SETTINGS_FULLSCREEN))),
        RPG_SETTINGS_FULLSCREEN);
    rpg_setting_row(ui, video, 1, "Vertical sync",
                    tb_switch(video, TB_TEMPORARY(tb_switch_desc,
                                                  .variable = rpg_setting(ui, RPG_SETTINGS_VSYNC))),
                    RPG_SETTINGS_VSYNC);
    rpg_setting_row(
        ui, video, 2, "Quality",
        tb_segmented(video, TB_TEMPORARY(tb_segmented_desc, .values = "Low\nMedium\nHigh",
                                         .variable = rpg_setting(ui, RPG_SETTINGS_QUALITY))),
        RPG_SETTINGS_QUALITY);
    rpg_setting_row(ui, video, 3, "Brightness",
                    rpg_percent(ui, video, RPG_SETTINGS_BRIGHTNESS, 0.0f, 100.0f),
                    RPG_SETTINGS_BRIGHTNESS);

    rpg_setting_row(ui, controls, 0, "Look sensitivity",
                    rpg_percent(ui, controls, RPG_SETTINGS_SENSITIVITY, 10.0f, 200.0f),
                    RPG_SETTINGS_SENSITIVITY);
    rpg_setting_row(ui, controls, 1, "Invert look",
                    tb_switch(controls, TB_TEMPORARY(tb_switch_desc, .variable = rpg_setting(
                                                                         ui, RPG_SETTINGS_INVERT))),
                    RPG_SETTINGS_INVERT);
    rpg_setting_row(
        ui, controls, 2, "Vibration",
        tb_switch(controls, TB_TEMPORARY(tb_switch_desc,
                                         .variable = rpg_setting(ui, RPG_SETTINGS_VIBRATION))),
        RPG_SETTINGS_VIBRATION);
}

/* ---------------------------------------------------------------------------
 * Saved games.
 * ------------------------------------------------------------------------- */

void rpg_ui_list_saves(rpg_ui *ui)
{
    (void)tb_widget_set_text(ui->parts[RPG_SAVES_TITLE], ui->saving ? "Save Game" : "Load Game");
    for (size_t slot = 0; slot < RPG_SAVES; slot++)
    {
        const rpg_save *const save = &ui->state->saves[slot];
        const int32_t minutes = (int32_t)save->minutes;
        char text[96] = {0};

        if (save->used)
        {
            (void)tb_fmt_buffer(text, sizeof(text),
                                "Slot %d     Level %d     %dh %02dm     %d coins", (int)slot + 1,
                                (int)save->level, (int)(minutes / 60), (int)(minutes % 60),
                                (int)save->coins);
        }
        else
        {
            (void)tb_fmt_buffer(text, sizeof(text), "Slot %d     Empty", (int)slot + 1);
        }
        (void)tb_widget_set_text(ui->parts[RPG_SAVES_SLOT + slot], text);
        /* An empty slot is saved in, and never loaded or erased. */
        tb_widget_set_enabled(ui->parts[RPG_SAVES_SLOT + slot], ui->saving || save->used);
        tb_widget_set_enabled(ui->parts[RPG_SAVES_ERASE + slot], save->used);
    }
}

static void rpg_save_answer(tb_message_result result, void *user)
{
    rpg_ui *const ui = (rpg_ui *)user;

    if (result != TB_MESSAGE_RESULT_YES)
    {
        return;
    }
    if (ui->saving)
    {
        rpg_save_write(ui->state, ui->save_slot);
        rpg_ui_list_saves(ui);
        return;
    }
    if (rpg_save_read(ui->state, ui->save_slot))
    {
        rpg_ui_show(ui, RPG_SCREEN_HUD);
        rpg_ui_notify(ui, "Game loaded.");
    }
}

static void rpg_erase_answer(tb_message_result result, void *user)
{
    rpg_ui *const ui = (rpg_ui *)user;

    if (result == TB_MESSAGE_RESULT_YES)
    {
        rpg_save_erase(ui->state, ui->save_slot);
        rpg_ui_list_saves(ui);
        (void)tb_widget_focus_default(ui->screens[RPG_SCREEN_SAVES]);
    }
}

/* The slot a widget of the save screen is for. */
static size_t rpg_save_slot_of(const rpg_ui *ui, tb_widget widget, rpg_part first)
{
    for (size_t slot = 0; slot < RPG_SAVES; slot++)
    {
        if (tb_widget_equal(ui->parts[first + slot], widget))
        {
            return slot;
        }
    }
    return 0;
}

static void rpg_on_slot(const tb_gui_event *event, void *user)
{
    rpg_ui *const ui = (rpg_ui *)user;
    char text[96] = {0};

    ui->save_slot = rpg_save_slot_of(ui, event->widget, RPG_SAVES_SLOT);
    if (ui->saving && !ui->state->saves[ui->save_slot].used)
    {
        /* Nothing is lost by saving in an empty slot: no question. */
        rpg_save_write(ui->state, ui->save_slot);
        rpg_ui_list_saves(ui);
        return;
    }
    (void)tb_fmt_buffer(text, sizeof(text), ui->saving ? "Save over slot %d?" : "Load slot %d?",
                        (int)ui->save_slot + 1);
    (void)tb_gui_message_box(ui->gui, text,
                             ui->saving ? "The game saved there is replaced."
                                        : "The game in play is lost unless it was saved.",
                             TB_MESSAGE_YES_NO, rpg_save_answer, ui);
}

static void rpg_on_erase(const tb_gui_event *event, void *user)
{
    rpg_ui *const ui = (rpg_ui *)user;
    char text[96] = {0};

    ui->save_slot = rpg_save_slot_of(ui, event->widget, RPG_SAVES_ERASE);
    (void)tb_fmt_buffer(text, sizeof(text), "Erase slot %d?", (int)ui->save_slot + 1);
    (void)tb_gui_message_box(ui->gui, text, "A game erased cannot be brought back.",
                             TB_MESSAGE_YES_NO, rpg_erase_answer, ui);
}

static void rpg_build_saves(rpg_ui *ui)
{
    const tb_widget screen = rpg_screen_frame(ui, RPG_SCREEN_SAVES, "Scrim.Frame");
    const tb_widget panel = rpg_panel(screen, "Load Game", &ui->parts[RPG_SAVES_TITLE]);
    const tb_widget back = rpg_button(ui, panel, "Back", rpg_on_close);
    const tb_gui_value first = tb_gui_bool(true);

    (void)tb_grid_column_configure(panel, 0,
                                   TB_TEMPORARY(tb_grid_track, .weight = 1.0f, .minsize = 520.0f));
    for (size_t slot = 0; slot < RPG_SAVES; slot++)
    {
        const tb_widget button = rpg_button(ui, panel, "", rpg_on_slot);
        const tb_widget erase = rpg_button(ui, panel, "Erase", rpg_on_erase);
        (void)tb_grid(button, TB_TEMPORARY(tb_grid_options, .row = (int32_t)slot + 1,
                                           .sticky = TB_STICKY_EW, .padx = {0.0f, RPG_GAP},
                                           .pady = {0.0f, RPG_GAP}));
        (void)tb_grid(erase, TB_TEMPORARY(tb_grid_options, .row = (int32_t)slot + 1, .column = 1,
                                          .sticky = TB_STICKY_EW, .pady = {0.0f, RPG_GAP}));
        ui->parts[RPG_SAVES_SLOT + slot] = button;
        ui->parts[RPG_SAVES_ERASE + slot] = erase;
    }
    (void)tb_grid(back, TB_TEMPORARY(tb_grid_options, .row = RPG_SAVES + 1, .column = 1,
                                     .sticky = TB_STICKY_E, .pady = {RPG_GROUP_GAP, 0.0f}));
    (void)tb_widget_set(ui->parts[RPG_SAVES_SLOT], "default_focus", &first);
    ui->parts[RPG_SAVES_BACK] = back;
    rpg_ui_list_saves(ui);
}

void rpg_ui_build_menus(rpg_ui *ui)
{
    rpg_build_main(ui);
    rpg_build_settings(ui);
    rpg_build_saves(ui);
}

/* ---------------------------------------------------------------------------
 * The interface.
 * ------------------------------------------------------------------------- */

rpg_ui *rpg_ui_create(tb_gui *gui, rpg_state *state)
{
    TB_ASSERT(gui != NULL);
    TB_ASSERT(state != NULL);
    rpg_ui *const ui = (rpg_ui *)tb_calloc(1, sizeof(*ui));
    const tb_widget root = tb_gui_root(gui);

    ui->gui = gui;
    ui->state = state;
    ui->screen = RPG_SCREEN_MAIN;
    ui->health_shown = -1.0f;
    ui->stamina_shown = -1.0f;
    ui->health_text = -1;
    ui->items_shown = state->items_version - 1u;
    tb_gui_set_scale(gui, RPG_UI_SCALE);
    (void)tb_gui_set_look(gui, TB_GUI_DEFAULT_LOOK, TB_GUI_APPEARANCE_DARK);
    ui->theme = tb_theme_create();
    rpg_theme_fill(ui);
    tb_gui_set_style_theme(gui, ui->theme);
    rpg_register_tile(gui);
    rpg_register_tree(gui);

    /* Every screen fills the root's one cell. They are drawn in the order
     * made: the game's display, the panels over it, what the game says in
     * passing over those, and the menus over all. */
    (void)tb_grid_row_configure(root, 0, TB_TEMPORARY(tb_grid_track, .weight = 1.0f));
    (void)tb_grid_column_configure(root, 0, TB_TEMPORARY(tb_grid_track, .weight = 1.0f));
    rpg_ui_build_hud(ui);
    rpg_ui_build_inventory(ui);
    rpg_ui_build_skills(ui);
    rpg_ui_build_journal(ui);
    rpg_ui_build_dialogue(ui);
    /* What the game says in passing is read over a panel too: a slot that
     * says no says why. It never takes the mouse. */
    ui->parts[RPG_HUD_TOASTS] =
        tb_toasts(root, TB_TEMPORARY(tb_toasts_desc, .seconds = 3.5, .most = 4, .width = 300.0f));
    (void)tb_grid(ui->parts[RPG_HUD_TOASTS],
                  TB_TEMPORARY(tb_grid_options, .sticky = TB_STICKY_N, .pady = {RPG_MARGIN, 0.0f}));
    rpg_ui_build_menus(ui);
    tb_widget_set_visible(ui->screens[RPG_SCREEN_MAIN], true);
    (void)tb_widget_focus_default(ui->screens[RPG_SCREEN_MAIN]);
    return ui;
}

void rpg_ui_destroy(rpg_ui *ui)
{
    if (ui == NULL)
    {
        return;
    }
    tb_gui_set_style_theme(ui->gui, NULL);
    tb_theme_destroy(ui->theme);
    tb_free(ui);
}

void rpg_ui_update(rpg_ui *ui, double seconds)
{
    ui->seconds += seconds;
    rpg_ui_update_hud(ui, seconds);
    rpg_ui_update_inventory(ui);
    rpg_ui_update_pages(ui);
    rpg_ui_update_dialogue(ui, seconds);
}

void rpg_ui_notify(rpg_ui *ui, const char *text)
{
    (void)tb_toast(ui->parts[RPG_HUD_TOASTS], text);
}

bool rpg_ui_key(rpg_ui *ui, tb_key key)
{
    static const struct
    {
        tb_key key;
        rpg_screen screen;
    } screens[] = {{TB_KEY_I, RPG_SCREEN_INVENTORY},
                   {TB_KEY_K, RPG_SCREEN_SKILLS},
                   {TB_KEY_J, RPG_SCREEN_JOURNAL},
                   {TB_KEY_T, RPG_SCREEN_DIALOGUE},
                   {TB_KEY_M, RPG_SCREEN_MAIN}};
    tb_gui_stats stats = {0};

    if (key == TB_KEY_BACKSPACE)
    {
        tb_gui_feed_navigation(ui->gui, TB_GUI_NAV_BACK);
        return true;
    }
    /* A question asked is answered first; the menus have no keys of the
     * game's. */
    tb_gui_stats_of(ui->gui, &stats);
    if (rpg_is_menu(ui->screen) || tb_widget_alive(stats.modal))
    {
        return false;
    }
    for (size_t index = 0; index < RPG_COUNT_OF(screens); index++)
    {
        if (screens[index].key != key)
        {
            continue;
        }
        /* A panel's own key closes it again; the menu is reached from the
         * game alone. */
        if (ui->screen == screens[index].screen)
        {
            rpg_ui_show(ui, RPG_SCREEN_HUD);
        }
        else if (screens[index].screen != RPG_SCREEN_MAIN || ui->screen == RPG_SCREEN_HUD)
        {
            rpg_ui_show(ui, screens[index].screen);
        }
        return true;
    }
    if (ui->screen == RPG_SCREEN_HUD && key >= TB_KEY_1 && key <= TB_KEY_6)
    {
        const size_t number = (size_t)(key - TB_KEY_1);
        (void)tb_widget_invoke(
            ui->parts[number < RPG_ABILITIES ? RPG_HUD_ABILITY + number
                                             : RPG_HUD_QUICK + (number - RPG_ABILITIES)]);
        return true;
    }
    return false;
}
