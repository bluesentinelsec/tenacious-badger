/* The RPG interface's heads-up display, over the game: the hero's health
 * and stamina, the effects on them, the map, the quests followed, what the
 * game says in passing, and the bar of abilities, supplies and screens; and
 * the box a conversation is held in. What only shows lets the mouse through
 * to the game; the bar alone takes it. */
#include "rpg_screens_internal.h"

#include "badger/fmt.h"
#include "badger/str.h"

#include <math.h>
#include <string.h>

/* A change of health or stamina larger than this is eased to; a smaller
 * one, stamina coming back, is shown as it is. */
#define RPG_BAR_JUMP 3.0f
#define RPG_BAR_SECONDS 0.45
#define RPG_MAP_SIZE 156.0f
#define RPG_TURN 6.2831853f

/* ---------------------------------------------------------------------------
 * What only shows.
 * ------------------------------------------------------------------------- */

/* A widget, and every widget in it, lets the mouse through to the game. */
static void rpg_quiet(tb_widget widget)
{
    tb_widget_set_mouse_filter(widget, TB_GUI_MOUSE_IGNORE);
    for (tb_widget child = tb_widget_first_child(widget); tb_widget_alive(child);
         child = tb_widget_next_sibling(child))
    {
        rpg_quiet(child);
    }
}

static tb_widget rpg_hud_frame(tb_widget parent)
{
    const tb_widget frame = tb_frame(parent, &(tb_frame_desc){.background = true, .border = true});

    tb_widget_set_style(frame, "Hud.Frame");
    return frame;
}

/* The map: the river, the causeway, the quests followed, and the hero,
 * turned the way they walk. */
static void rpg_draw_map(tb_widget widget, tb_gui_paint *paint, void *user)
{
    const rpg_ui *const ui = user;
    const rpg_state *const state = ui->state;
    const tb_canvas_rect rect = tb_widget_rect(widget);
    const tb_vec4 water = {0.30f, 0.56f, 0.78f, 0.75f};
    const tb_vec4 path = {0.86f, 0.80f, 0.62f, 0.55f};
    const tb_vec4 gold = {0.97f, 0.78f, 0.34f, 1.0f};
    const tb_vec4 hero = {1.0f, 1.0f, 1.0f, 1.0f};
    static const tb_vec2 marks[RPG_QUESTS] = {
        {0.74f, 0.30f}, {0.24f, 0.36f}, {0.62f, 0.78f}, {0.30f, 0.74f}, {0.50f, 0.16f}};
    const tb_vec2 causeway[] = {
        {rect.x + rect.width * 0.08f, rect.y + rect.height * 0.86f},
        {rect.x + rect.width * 0.36f, rect.y + rect.height * 0.60f},
        {rect.x + rect.width * 0.58f, rect.y + rect.height * 0.52f},
        {rect.x + rect.width * 0.92f, rect.y + rect.height * 0.20f}};
    const tb_vec2 at = {rect.x + rect.width * state->map_x, rect.y + rect.height * state->map_y};
    const float turn = state->heading * RPG_TURN;
    const tb_vec2 ahead = {sinf(turn), -cosf(turn)};
    const tb_vec2 side = {-ahead.y, ahead.x};
    const tb_vec2 arrow[] = {{at.x + ahead.x * 9.0f, at.y + ahead.y * 9.0f},
                             {at.x - ahead.x * 6.0f + side.x * 6.0f,
                              at.y - ahead.y * 6.0f + side.y * 6.0f},
                             {at.x - ahead.x * 6.0f - side.x * 6.0f,
                              at.y - ahead.y * 6.0f - side.y * 6.0f},
                             {at.x + ahead.x * 9.0f, at.y + ahead.y * 9.0f}};

    tb_gui_paint_curve(paint, (tb_vec2){rect.x, rect.y + rect.height * 0.30f},
                       (tb_vec2){rect.x + rect.width * 0.45f, rect.y + rect.height * 0.10f},
                       (tb_vec2){rect.x + rect.width * 0.40f, rect.y + rect.height * 0.95f},
                       (tb_vec2){rect.x + rect.width, rect.y + rect.height * 0.70f}, 7.0f, water);
    tb_gui_paint_polyline(paint, causeway, RPG_COUNT_OF(causeway), 2.0f, path);
    for (size_t quest = 0; quest < RPG_QUESTS; quest++)
    {
        if (state->quests[quest].tracked && !rpg_quest_finished(state, quest))
        {
            const tb_vec2 mark = {rect.x + rect.width * marks[quest].x,
                                  rect.y + rect.height * marks[quest].y};
            tb_gui_paint_circle(paint, mark, 4.0f, gold);
            tb_gui_paint_arc(paint, mark, 7.0f, 0.0f, 1.0f, 1.5f, gold);
        }
    }
    tb_gui_paint_polyline(paint, arrow, RPG_COUNT_OF(arrow), 2.0f, hero);
    tb_gui_paint_circle(paint, at, 2.5f, hero);
    tb_gui_paint_text(paint,
                      &(tb_gui_text_block){.text = TB_TEXT("N"),
                                           .font = {.role = TB_FONT_ROLE_UI,
                                                    .weight = TB_FONT_WEIGHT_MEDIUM,
                                                    .size = 11.0f},
                                           .anchor = TB_GUI_ANCHOR_N},
                      rect, (tb_vec4){1.0f, 1.0f, 1.0f, 0.7f});
}

/* An effect's mark: up for one that helps, down for one that harms. */
static void rpg_draw_effect(tb_widget widget, tb_gui_paint *paint, void *user)
{
    const rpg_ui *const ui = user;
    const tb_canvas_rect rect = tb_widget_rect(widget);
    const tb_vec2 middle = {rect.x + rect.width * 0.5f, rect.y + rect.height * 0.5f};
    const float reach = rect.width * 0.28f;

    for (size_t effect = 0; effect < RPG_EFFECTS; effect++)
    {
        if (!tb_widget_equal(ui->effect_glyphs[effect], widget))
        {
            continue;
        }
        const bool harmful = ui->state->effects[effect].harmful;
        const float way = harmful ? 1.0f : -1.0f;
        const tb_vec4 color =
            harmful ? (tb_vec4){0.96f, 0.52f, 0.42f, 1.0f} : (tb_vec4){0.52f, 0.86f, 0.60f, 1.0f};
        tb_gui_paint_line(paint, (tb_vec2){middle.x - reach, middle.y - way * reach * 0.5f},
                          (tb_vec2){middle.x, middle.y + way * reach * 0.6f}, 2.0f, color);
        tb_gui_paint_line(paint, (tb_vec2){middle.x, middle.y + way * reach * 0.6f},
                          (tb_vec2){middle.x + reach, middle.y - way * reach * 0.5f}, 2.0f, color);
    }
}

/* ---------------------------------------------------------------------------
 * The bar.
 * ------------------------------------------------------------------------- */

static void rpg_on_open(const tb_gui_event *event, void *user)
{
    rpg_ui *const ui = user;
    static const struct
    {
        rpg_part part;
        rpg_screen screen;
    } opens[] = {{RPG_HUD_BAG, RPG_SCREEN_INVENTORY},
                 {RPG_HUD_SKILLS, RPG_SCREEN_SKILLS},
                 {RPG_HUD_JOURNAL, RPG_SCREEN_JOURNAL},
                 {RPG_HUD_TALK, RPG_SCREEN_DIALOGUE},
                 {RPG_HUD_MENU, RPG_SCREEN_MAIN}};

    for (size_t index = 0; index < RPG_COUNT_OF(opens); index++)
    {
        if (tb_widget_equal(ui->parts[opens[index].part], event->widget))
        {
            rpg_ui_show(ui, opens[index].screen);
            return;
        }
    }
}

static tb_widget rpg_bar_gap(tb_widget bar, int32_t column)
{
    const tb_widget line =
        tb_separator(bar, &(tb_separator_desc){.orient = TB_GUI_ORIENT_VERTICAL});

    (void)tb_grid(line, &(tb_grid_options){.column = column,
                                           .sticky = TB_STICKY_NS,
                                           .padx = {RPG_GAP * 1.5f, RPG_GAP * 1.5f}});
    return line;
}

static void rpg_build_bar(rpg_ui *ui, tb_widget hud)
{
    static const struct
    {
        rpg_part part;
        const char *text;
        const char *tip;
    } opens[] = {{RPG_HUD_BAG, "Bag", "Inventory (I)"},
                 {RPG_HUD_SKILLS, "Skills", "Skill tree (K)"},
                 {RPG_HUD_JOURNAL, "Journal", "Quests (J)"},
                 {RPG_HUD_TALK, "Talk", "Speak with the ferryman (T)"},
                 {RPG_HUD_MENU, "Menu", "Main menu (M)"}};
    const tb_widget bar = rpg_hud_frame(hud);
    const tb_gui_value first = tb_gui_bool(true);
    int32_t column = 0;

    (void)tb_grid(bar, &(tb_grid_options){.row = 2,
                                          .column_span = 3,
                                          .sticky = TB_STICKY_S,
                                          .pady = {0.0f, RPG_MARGIN}});
    for (int32_t ability = 0; ability < RPG_ABILITIES; ability++)
    {
        const tb_widget tile = rpg_tile(ui, bar, RPG_TILE_ABILITY, ability);
        ui->cooldowns[ability] = tb_var_float(ui->gui, 0.0);
        const tb_widget ring =
            tb_radial(tile, &(tb_radial_desc){.variable = ui->cooldowns[ability],
                                              .maximum = ui->state->abilities[ability].cooldown,
                                              .size = RPG_TILE,
                                              .thickness = 4.0f,
                                              .drains = true});
        const tb_widget left = rpg_text(ring, "", "Heading.Label");
        tb_widget_set_style(ring, "Cooldown.Radial");
        (void)tb_grid(tile, &(tb_grid_options){.column = column, .padx = {0.0f, 6.0f}});
        (void)tb_grid(ring, NULL);
        (void)tb_grid(left, NULL);
        rpg_quiet(ring);
        (void)tb_tooltip(tile, &(tb_tooltip_desc){.text = ui->state->abilities[ability].name});
        ui->parts[RPG_HUD_ABILITY + ability] = tile;
        ui->parts[RPG_HUD_COOLDOWN + ability] = ring;
        ui->cooldown_texts[ability] = left;
        column++;
    }
    (void)rpg_bar_gap(bar, column);
    column++;
    for (int32_t quick = 0; quick < 2; quick++)
    {
        const tb_widget tile = rpg_tile(ui, bar, RPG_TILE_QUICK, quick);
        (void)tb_grid(tile, &(tb_grid_options){.column = column, .padx = {0.0f, 6.0f}});
        (void)tb_tooltip(tile, &(tb_tooltip_desc){.text = quick == 0 ? "Drink a Sedge Tonic"
                                                                     : "Eat Flatbread"});
        ui->parts[RPG_HUD_QUICK + quick] = tile;
        column++;
    }
    (void)rpg_bar_gap(bar, column);
    column++;
    for (size_t open = 0; open < RPG_COUNT_OF(opens); open++)
    {
        const tb_widget button = rpg_button(ui, bar, opens[open].text, rpg_on_open);
        (void)tb_grid(button, &(tb_grid_options){.column = column, .padx = {0.0f, 4.0f}});
        (void)tb_tooltip(button, &(tb_tooltip_desc){.text = opens[open].tip});
        ui->parts[opens[open].part] = button;
        column++;
    }
    (void)tb_widget_set(ui->parts[RPG_HUD_BAG], "default_focus", &first);
}

/* ---------------------------------------------------------------------------
 * The display.
 * ------------------------------------------------------------------------- */

static void rpg_build_vitals(rpg_ui *ui, tb_widget hud)
{
    const tb_widget vitals = rpg_hud_frame(hud);
    const tb_widget level = rpg_text(vitals, "LEVEL 4   MARSH WARDEN", "Eyebrow.Label");
    const tb_widget health_name = rpg_text(vitals, "Health", "Caption.Label");
    const tb_widget health = tb_progressbar(
        vitals, &(tb_progressbar_desc){.maximum = ui->state->health_most, .length = 220.0f});
    const tb_widget health_text = rpg_text(vitals, "", "Caption.Label");
    const tb_widget stamina_name = rpg_text(vitals, "Stamina", "Caption.Label");
    const tb_widget stamina = tb_progressbar(
        vitals, &(tb_progressbar_desc){.maximum = ui->state->stamina_most, .length = 220.0f});
    const tb_widget effects = tb_frame(vitals, NULL);

    (void)tb_grid(vitals, &(tb_grid_options){.sticky = TB_STICKY_N | TB_STICKY_W,
                                             .padx = {RPG_MARGIN, 0.0f},
                                             .pady = {RPG_MARGIN, 0.0f}});
    (void)tb_grid(level, &(tb_grid_options){.column_span = 3,
                                            .sticky = TB_STICKY_W,
                                            .pady = {0.0f, RPG_GAP}});
    (void)tb_grid(health_name, &(tb_grid_options){.row = 1,
                                                  .sticky = TB_STICKY_W,
                                                  .padx = {0.0f, RPG_GAP * 1.5f}});
    (void)tb_grid(health, &(tb_grid_options){.row = 1, .column = 1});
    (void)tb_grid(health_text, &(tb_grid_options){.row = 1,
                                                  .column = 2,
                                                  .sticky = TB_STICKY_E,
                                                  .padx = {RPG_GAP * 1.5f, 0.0f}});
    (void)tb_grid_column_configure(vitals, 2, &(tb_grid_track){.minsize = 64.0f});
    (void)tb_grid(stamina_name, &(tb_grid_options){.row = 2,
                                                   .sticky = TB_STICKY_W,
                                                   .padx = {0.0f, RPG_GAP * 1.5f},
                                                   .pady = {RPG_GAP, 0.0f}});
    (void)tb_grid(stamina, &(tb_grid_options){.row = 2, .column = 1, .pady = {RPG_GAP, 0.0f}});
    (void)tb_grid(effects, &(tb_grid_options){.row = 3,
                                              .column_span = 3,
                                              .sticky = TB_STICKY_W,
                                              .pady = {RPG_GAP * 1.5f, 0.0f}});
    rpg_quiet(vitals);

    /* Each effect: a ring of the time it has left, around its mark. The
     * mouse over one is told what it is, and is still the game's. */
    for (int32_t effect = 0; effect < RPG_EFFECTS; effect++)
    {
        const rpg_effect *const held = &ui->state->effects[effect];
        const tb_widget cell = tb_frame(effects, NULL);
        ui->effects[effect] = tb_var_float(ui->gui, 0.0);
        const tb_widget ring =
            tb_radial(cell, &(tb_radial_desc){.variable = ui->effects[effect],
                                              .maximum = held->duration > 0.0f ? held->duration
                                                                               : 1.0f,
                                              .size = 34.0f,
                                              .thickness = 3.0f,
                                              .drains = true});
        const tb_widget glyph = tb_canvas_widget(
            ring, &(tb_canvas_widget_desc){.width = 20.0f, .height = 20.0f, .draw = rpg_draw_effect,
                                           .user = ui});
        (void)tb_grid(cell, &(tb_grid_options){.column = effect, .padx = {0.0f, RPG_GAP}});
        (void)tb_grid(ring, NULL);
        (void)tb_grid(glyph, NULL);
        rpg_quiet(cell);
        tb_widget_set_mouse_filter(cell, TB_GUI_MOUSE_PASS);
        if (held->name != NULL)
        {
            (void)tb_tooltip(cell, &(tb_tooltip_desc){.text = held->name});
        }
        tb_widget_set_visible(cell, false);
        ui->parts[RPG_HUD_EFFECT + effect] = cell;
        ui->effect_glyphs[effect] = glyph;
    }
    ui->parts[RPG_HUD_VITALS] = vitals;
    ui->parts[RPG_HUD_HEALTH] = health;
    ui->parts[RPG_HUD_STAMINA] = stamina;
    ui->parts[RPG_HUD_HEALTH_TEXT] = health_text;
}

static void rpg_build_corner(rpg_ui *ui, tb_widget hud)
{
    const tb_widget corner = tb_frame(hud, NULL);
    const tb_widget map_frame = rpg_hud_frame(corner);
    const tb_widget map = tb_canvas_widget(
        map_frame, &(tb_canvas_widget_desc){.width = RPG_MAP_SIZE,
                                            .height = RPG_MAP_SIZE,
                                            .draw = rpg_draw_map,
                                            .user = ui});
    const tb_widget quests = rpg_hud_frame(corner);
    const tb_widget heading = rpg_text(quests, "QUESTS", "Eyebrow.Label");

    (void)tb_grid(corner, &(tb_grid_options){.column = 2,
                                             .row_span = 2,
                                             .sticky = TB_STICKY_N | TB_STICKY_E,
                                             .padx = {0.0f, RPG_MARGIN},
                                             .pady = {RPG_MARGIN, 0.0f}});
    (void)tb_grid(map_frame, &(tb_grid_options){.sticky = TB_STICKY_E});
    (void)tb_grid(map, NULL);
    (void)tb_grid(quests, &(tb_grid_options){.row = 1,
                                             .sticky = TB_STICKY_E,
                                             .pady = {RPG_GAP * 1.5f, 0.0f}});
    (void)tb_grid_column_configure(quests, 0, &(tb_grid_track){.minsize = 210.0f});
    (void)tb_grid(heading, &(tb_grid_options){.sticky = TB_STICKY_W});
    for (int32_t quest = 0; quest < RPG_QUESTS; quest++)
    {
        const tb_widget title = tb_label(quests, &(tb_label_desc){.text = ""});
        const tb_widget line = rpg_text(quests, "", "Secondary.Label");
        (void)tb_grid(title, &(tb_grid_options){.row = 1 + quest * 2,
                                                .sticky = TB_STICKY_W,
                                                .pady = {RPG_GAP, 0.0f}});
        (void)tb_grid(line, &(tb_grid_options){.row = 2 + quest * 2, .sticky = TB_STICKY_W});
        ui->quest_titles[quest] = title;
        ui->quest_lines[quest] = line;
        ui->quest_done[quest] = -1;
    }
    rpg_quiet(corner);
    ui->parts[RPG_HUD_MINIMAP] = map;
    ui->parts[RPG_HUD_QUESTS] = quests;
}

void rpg_ui_build_hud(rpg_ui *ui)
{
    /* No ground of its own: the game is seen, and clicked, through it. */
    const tb_widget hud = rpg_screen_frame(ui, RPG_SCREEN_HUD, NULL);
    const tb_widget toasts =
        tb_toasts(hud, &(tb_toasts_desc){.seconds = 3.5, .most = 4, .width = 300.0f});

    (void)tb_grid_column_configure(hud, 1, &(tb_grid_track){.weight = 1.0f});
    (void)tb_grid_row_configure(hud, 1, &(tb_grid_track){.weight = 1.0f});
    rpg_build_vitals(ui, hud);
    (void)tb_grid(toasts, &(tb_grid_options){.column = 1,
                                             .row_span = 2,
                                             .sticky = TB_STICKY_N,
                                             .pady = {RPG_MARGIN, 0.0f}});
    rpg_build_corner(ui, hud);
    rpg_build_bar(ui, hud);
    ui->parts[RPG_HUD_TOASTS] = toasts;
}

/* A bar follows a value: eased to when it jumped, as a blow lands, and set
 * as it is while it creeps. */
static void rpg_follow_bar(tb_widget bar, tb_animation *move, float *shown, float value)
{
    const tb_gui_value target = tb_gui_float(value);

    if (*shown == value)
    {
        return;
    }
    if (*shown >= 0.0f && fabsf(value - *shown) > RPG_BAR_JUMP)
    {
        *move = tb_widget_animate(bar, &(tb_animation_desc){.property = "value",
                                                            .to = target,
                                                            .duration = RPG_BAR_SECONDS});
    }
    else if (!tb_animation_running(*move))
    {
        (void)tb_widget_set(bar, "value", &target);
    }
    *shown = value;
}

static void rpg_follow_quests(rpg_ui *ui)
{
    const rpg_state *const state = ui->state;
    char text[96] = {0};

    for (size_t quest = 0; quest < RPG_QUESTS; quest++)
    {
        const rpg_quest *const held = &state->quests[quest];
        if (ui->quest_done[quest] == held->done && ui->quest_tracked[quest] == held->tracked)
        {
            continue;
        }
        ui->quest_done[quest] = held->done;
        ui->quest_tracked[quest] = held->tracked;
        if (rpg_quest_finished(state, quest))
        {
            (void)tb_fmt_buffer(text, sizeof(text), "Done");
        }
        else
        {
            (void)tb_fmt_buffer(text, sizeof(text), "%s  %d / %d", held->objective, (int)held->done,
                                (int)held->total);
        }
        (void)tb_widget_set_text(ui->quest_titles[quest], held->title);
        (void)tb_widget_set_text(ui->quest_lines[quest], text);
        tb_widget_set_visible(ui->quest_titles[quest], held->tracked);
        tb_widget_set_visible(ui->quest_lines[quest], held->tracked);
    }
}

void rpg_ui_update_hud(rpg_ui *ui, double seconds)
{
    const rpg_state *const state = ui->state;
    char text[32] = {0};

    (void)seconds;
    rpg_follow_bar(ui->parts[RPG_HUD_HEALTH], &ui->health_move, &ui->health_shown, state->health);
    rpg_follow_bar(ui->parts[RPG_HUD_STAMINA], &ui->stamina_move, &ui->stamina_shown,
                   state->stamina);
    if (ui->health_text != (int32_t)state->health)
    {
        ui->health_text = (int32_t)state->health;
        (void)tb_fmt_buffer(text, sizeof(text), "%d / %d", (int)ui->health_text,
                            (int)state->health_most);
        (void)tb_widget_set_text(ui->parts[RPG_HUD_HEALTH_TEXT], text);
    }
    for (size_t ability = 0; ability < RPG_ABILITIES; ability++)
    {
        const float left = state->abilities[ability].remaining;
        const int32_t whole = (int32_t)ceilf(left);
        if ((float)tb_var_get_float(ui->cooldowns[ability]) != left)
        {
            (void)tb_var_set_float(ui->cooldowns[ability], (double)left);
        }
        if (ui->cooldown_shown[ability] != whole)
        {
            /* The seconds left, over the ability; nothing once it is ready. */
            ui->cooldown_shown[ability] = whole;
            text[0] = '\0';
            if (whole > 0)
            {
                (void)tb_fmt_buffer(text, sizeof(text), "%d", (int)whole);
            }
            (void)tb_widget_set_text(ui->cooldown_texts[ability], text);
        }
    }
    for (size_t effect = 0; effect < RPG_EFFECTS; effect++)
    {
        const float left = state->effects[effect].remaining;
        if ((float)tb_var_get_float(ui->effects[effect]) != left)
        {
            (void)tb_var_set_float(ui->effects[effect], (double)left);
        }
        if (ui->effect_shown[effect] != (left > 0.0f))
        {
            ui->effect_shown[effect] = left > 0.0f;
            tb_widget_set_visible(ui->parts[RPG_HUD_EFFECT + effect], left > 0.0f);
        }
    }
    rpg_follow_quests(ui);
}

/* ---------------------------------------------------------------------------
 * A conversation.
 * ------------------------------------------------------------------------- */

/* Characters a second a line is written at. */
#define RPG_TALK_SPEED 48.0
#define RPG_TALK_CHOICES 3
#define RPG_TALK_END (-1)

typedef enum rpg_talk_effect
{
    RPG_TALK_NOTHING,
    RPG_TALK_FOLLOW, /* the ferry bell's quest is followed */
    RPG_TALK_GIFT    /* smoked eel for the road */
} rpg_talk_effect;

typedef struct rpg_talk_choice
{
    const char *text; /* NULL for none */
    int32_t next;     /* the line it leads to; RPG_TALK_END to part */
    rpg_talk_effect effect;
} rpg_talk_choice;

typedef struct rpg_talk_line
{
    const char *speaker;
    const char *text;
    rpg_talk_choice choices[RPG_TALK_CHOICES];
} rpg_talk_line;

static const rpg_talk_line rpg_talk_lines[] = {
    {"FERRYMAN ODO",
     "You'll want to cross, I expect. Can't be done. The bell's gone quiet, and no boat answers "
     "a quiet bell. Herons had the clapper off it, the thieves.",
     {{"I'll find it.", 1, RPG_TALK_FOLLOW},
      {"What do herons want with a clapper?", 2, RPG_TALK_NOTHING},
      {"Another time.", RPG_TALK_END, RPG_TALK_NOTHING}}},
    {"FERRYMAN ODO",
     "Good. Try the nests past the long causeway, where the reeds stand tallest. Here, for the "
     "road. It keeps a week.",
     {{"Thank you.", RPG_TALK_END, RPG_TALK_GIFT}}},
    {"FERRYMAN ODO",
     "Shiny things, same as anybody. There's a hoard of spoons out there you would not believe.",
     {{"I'll find it.", 1, RPG_TALK_FOLLOW}, {"Another time.", RPG_TALK_END, RPG_TALK_NOTHING}}},
};

/* The ferryman: a hood, a face, and his lantern. */
static void rpg_draw_portrait(tb_widget widget, tb_gui_paint *paint, void *user)
{
    const tb_canvas_rect rect = tb_widget_rect(widget);
    const tb_vec2 middle = {rect.x + rect.width * 0.5f, rect.y + rect.height * 0.52f};
    const float reach = rect.width * 0.5f;

    (void)user;
    tb_gui_paint_fill(paint, rect, 12.0f, (tb_vec4){1.0f, 1.0f, 1.0f, 0.05f});
    tb_gui_paint_circle(paint, middle, reach * 0.36f, (tb_vec4){0.84f, 0.70f, 0.58f, 1.0f});
    tb_gui_paint_arc(paint, middle, reach * 0.50f, -0.30f, 0.30f, reach * 0.20f,
                     (tb_vec4){0.30f, 0.44f, 0.42f, 1.0f});
    tb_gui_paint_circle(paint, (tb_vec2){middle.x - reach * 0.13f, middle.y - reach * 0.02f}, 2.0f,
                        (tb_vec4){0.12f, 0.12f, 0.14f, 1.0f});
    tb_gui_paint_circle(paint, (tb_vec2){middle.x + reach * 0.13f, middle.y - reach * 0.02f}, 2.0f,
                        (tb_vec4){0.12f, 0.12f, 0.14f, 1.0f});
    tb_gui_paint_circle(paint, (tb_vec2){rect.x + rect.width * 0.82f, rect.y + rect.height * 0.80f},
                        reach * 0.12f, (tb_vec4){1.0f, 0.82f, 0.40f, 1.0f});
}

/* Every choice of the line is shown, the first with the focus. */
static void rpg_talk_offer(rpg_ui *ui)
{
    const rpg_talk_line *const line = &rpg_talk_lines[ui->line];

    tb_widget_set_visible(ui->parts[RPG_TALK_SKIP], false);
    for (size_t choice = 0; choice < RPG_TALK_CHOICES; choice++)
    {
        const tb_widget button = ui->parts[RPG_TALK_CHOICE + choice];
        const char *const text = line->choices[choice].text;
        tb_widget_set_visible(button, text != NULL);
        (void)tb_widget_set_text(button, text != NULL ? text : "");
    }
    (void)tb_widget_focus(ui->parts[RPG_TALK_CHOICE]);
}

/* Write as much of the line as has been said. */
static void rpg_talk_write(rpg_ui *ui)
{
    const rpg_talk_line *const line = &rpg_talk_lines[ui->line];
    const size_t whole = tb_str_length(line->text);
    const size_t said = ui->typed >= (double)whole ? whole : (size_t)ui->typed;
    char text[320] = {0};

    if (said == ui->typed_shown || said >= sizeof(text))
    {
        return;
    }
    memcpy(text, line->text, said);
    (void)tb_widget_set_text(ui->parts[RPG_TALK_TEXT], text);
    ui->typed_shown = said;
    if (said == whole)
    {
        rpg_talk_offer(ui);
    }
}

static void rpg_talk_begin(rpg_ui *ui, size_t line)
{
    ui->line = line;
    ui->typed = 0.0;
    ui->typed_shown = SIZE_MAX;
    (void)tb_widget_set_text(ui->parts[RPG_TALK_SPEAKER], rpg_talk_lines[line].speaker);
    for (size_t choice = 0; choice < RPG_TALK_CHOICES; choice++)
    {
        tb_widget_set_visible(ui->parts[RPG_TALK_CHOICE + choice], false);
    }
    tb_widget_set_visible(ui->parts[RPG_TALK_SKIP], true);
    (void)tb_widget_focus(ui->parts[RPG_TALK_SKIP]);
    rpg_talk_write(ui);
}

void rpg_ui_talk(rpg_ui *ui)
{
    rpg_talk_begin(ui, 0);
}

void rpg_ui_update_dialogue(rpg_ui *ui, double seconds)
{
    if (ui->screen != RPG_SCREEN_DIALOGUE)
    {
        return;
    }
    ui->typed += seconds * RPG_TALK_SPEED;
    rpg_talk_write(ui);
}

/* The rest of the line at once: a reader who has read it need not wait. */
static void rpg_on_skip(const tb_gui_event *event, void *user)
{
    rpg_ui *const ui = user;

    (void)event;
    ui->typed = (double)tb_str_length(rpg_talk_lines[ui->line].text);
    rpg_talk_write(ui);
}

static void rpg_on_choice(const tb_gui_event *event, void *user)
{
    rpg_ui *const ui = user;
    const rpg_talk_line *const line = &rpg_talk_lines[ui->line];

    for (size_t choice = 0; choice < RPG_TALK_CHOICES; choice++)
    {
        if (!tb_widget_equal(ui->parts[RPG_TALK_CHOICE + choice], event->widget))
        {
            continue;
        }
        const rpg_talk_choice chosen = line->choices[choice];
        if (chosen.effect == RPG_TALK_FOLLOW && !ui->state->quests[0].tracked)
        {
            ui->state->quests[0].tracked = true;
            rpg_ui_notify(ui, "Following: The Ferry Bell");
        }
        else if (chosen.effect == RPG_TALK_GIFT)
        {
            (void)rpg_bag_add(ui->state, RPG_ITEM_EEL, 2);
            rpg_ui_notify(ui, "Received: Smoked Eel x2");
        }
        if (chosen.next == RPG_TALK_END)
        {
            rpg_ui_back(ui);
        }
        else
        {
            rpg_talk_begin(ui, (size_t)chosen.next);
        }
        return;
    }
}

void rpg_ui_build_dialogue(rpg_ui *ui)
{
    const tb_widget screen = rpg_screen_frame(ui, RPG_SCREEN_DIALOGUE, "Scrim.Frame");
    const tb_widget box = tb_frame(screen, &(tb_frame_desc){.background = true, .border = true});
    const tb_widget portrait = tb_canvas_widget(
        box, &(tb_canvas_widget_desc){.width = 88.0f, .height = 88.0f, .draw = rpg_draw_portrait});
    const tb_widget speaker = rpg_text(box, "", "Eyebrow.Label");
    const tb_widget text = tb_label(box, &(tb_label_desc){.text = "", .wrap_length = 600.0f});
    const tb_widget choices = tb_frame(box, NULL);
    const tb_widget skip = rpg_button(ui, choices, "Skip", rpg_on_skip);
    const tb_gui_value first = tb_gui_bool(true);

    tb_widget_set_style(box, "Panel.Frame");
    tb_widget_set_style(text, "Speech.Label");
    (void)tb_grid_row_configure(screen, 0, &(tb_grid_track){.weight = 1.0f});
    (void)tb_grid_column_configure(screen, 0, &(tb_grid_track){.weight = 1.0f});
    (void)tb_grid(box, &(tb_grid_options){.sticky = TB_STICKY_S, .pady = {0.0f, RPG_MARGIN * 2.0f}});
    (void)tb_grid(portrait, &(tb_grid_options){.row_span = 3,
                                               .sticky = TB_STICKY_N,
                                               .padx = {0.0f, RPG_GROUP_GAP}});
    (void)tb_grid(speaker, &(tb_grid_options){.column = 1, .sticky = TB_STICKY_W});
    (void)tb_grid(text, &(tb_grid_options){.row = 1,
                                           .column = 1,
                                           .sticky = TB_STICKY_N | TB_STICKY_W,
                                           .pady = {RPG_GAP, RPG_GAP}});
    /* Room for the longest line, so that the box does not grow as it is
     * written. */
    (void)tb_grid_row_configure(box, 1, &(tb_grid_track){.minsize = 84.0f});
    (void)tb_grid_column_configure(box, 1, &(tb_grid_track){.minsize = 600.0f});
    (void)tb_grid(choices, &(tb_grid_options){.row = 2, .column = 1, .sticky = TB_STICKY_EW});
    (void)tb_grid_column_configure(choices, 0, &(tb_grid_track){.weight = 1.0f});
    (void)tb_grid(skip, &(tb_grid_options){.sticky = TB_STICKY_E});
    for (int32_t choice = 0; choice < RPG_TALK_CHOICES; choice++)
    {
        const tb_widget button = rpg_button(ui, choices, "", rpg_on_choice);
        (void)tb_grid(button, &(tb_grid_options){.row = 1 + choice,
                                                 .sticky = TB_STICKY_EW,
                                                 .pady = {0.0f, choice + 1 < RPG_TALK_CHOICES
                                                                    ? RPG_GAP * 0.5f
                                                                    : 0.0f}});
        tb_widget_set_visible(button, false);
        ui->parts[RPG_TALK_CHOICE + choice] = button;
    }
    (void)tb_widget_set(skip, "default_focus", &first);
    ui->parts[RPG_TALK_SPEAKER] = speaker;
    ui->parts[RPG_TALK_TEXT] = text;
    ui->parts[RPG_TALK_SKIP] = skip;
}
