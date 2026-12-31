/* The RPG interface's skill tree and its journal. The tree is a kind of
 * its own: skills as nodes joined by curves, in a view the mouse pans and
 * zooms and the directions walk. The journal is a list of quests beside
 * the page of the one chosen. */
#include "rpg_screens_internal.h"

#include "badger/fmt.h"

#include <math.h>

/* A skill's place in the tree's own units, and its node's radius. */
#define RPG_TREE_STEP_X 150.0f
#define RPG_TREE_STEP_Y 104.0f
#define RPG_TREE_NODE 24.0f
#define RPG_TREE_WIDTH 560.0f
#define RPG_TREE_HEIGHT 440.0f
#define RPG_TREE_ZOOM_LEAST 0.6f
#define RPG_TREE_ZOOM_MOST 1.8f

/* ---------------------------------------------------------------------------
 * The skill tree.
 * ------------------------------------------------------------------------- */

typedef struct rpg_tree_data
{
    rpg_ui *ui;
} rpg_tree_data;

static tb_vec2 rpg_skill_at(const rpg_skill *skill)
{
    return TB_LITERAL(tb_vec2){skill->x * RPG_TREE_STEP_X, skill->y * RPG_TREE_STEP_Y};
}

/* Show the chosen skill beside the tree. */
static void rpg_tree_describe(rpg_ui *ui)
{
    const rpg_state *const state = ui->state;
    const rpg_skill *const skill = &state->skills[ui->skill];
    const char *status = "Can be learned";
    char text[96] = {0};

    if (skill->learned)
    {
        status = "Learned";
    }
    else if (skill->needs >= 0 && !state->skills[skill->needs].learned)
    {
        (void)tb_fmt_buffer(text, sizeof(text), "Requires %s", state->skills[skill->needs].name);
        status = text;
    }
    else if (state->skill_points < skill->cost)
    {
        status = "Not enough points";
    }
    (void)tb_widget_set_text(ui->parts[RPG_TREE_NAME], skill->name);
    (void)tb_widget_set_text(ui->skill_text, skill->text);
    (void)tb_widget_set_text(ui->parts[RPG_TREE_STATE], status);
    tb_widget_set_enabled(ui->parts[RPG_TREE_LEARN], rpg_skill_available(state, ui->skill));

    char cost[48] = {0};
    (void)tb_fmt_buffer(cost, sizeof(cost), skill->cost == 1 ? "Costs %d point" : "Costs %d points",
                        (int)skill->cost);
    (void)tb_widget_set_text(ui->skill_cost, cost);
    (void)tb_fmt_buffer(cost, sizeof(cost), "%d to spend", (int)state->skill_points);
    (void)tb_widget_set_text(ui->parts[RPG_TREE_POINTS], cost);
}

static void rpg_tree_choose(rpg_ui *ui, size_t skill)
{
    ui->skill = skill;
    rpg_tree_describe(ui);
}

static void rpg_tree_learn(rpg_ui *ui)
{
    const rpg_skill *const skill = &ui->state->skills[ui->skill];
    char text[96] = {0};

    if (rpg_skill_learn(ui->state, ui->skill))
    {
        (void)tb_fmt_buffer(text, sizeof(text), "Learned: %s", skill->name);
        rpg_ui_notify(ui, text);
    }
    rpg_tree_describe(ui);
}

/* The view shows the whole tree, in the middle of the widget. */
static void rpg_tree_place(rpg_ui *ui, tb_canvas_rect rect)
{
    tb_vec2 least = rpg_skill_at(&ui->state->skills[0]);
    tb_vec2 most = least;

    for (size_t skill = 1; skill < RPG_SKILLS; skill++)
    {
        const tb_vec2 at = rpg_skill_at(&ui->state->skills[skill]);
        least = TB_LITERAL(tb_vec2){fminf(least.x, at.x), fminf(least.y, at.y)};
        most = TB_LITERAL(tb_vec2){fmaxf(most.x, at.x), fmaxf(most.y, at.y)};
    }
    ui->tree_view.zoom = 1.0f;
    ui->tree_view.origin =
        TB_LITERAL(tb_vec2){(least.x + most.x) * 0.5f - rect.width * 0.5f,
                            (least.y + most.y) * 0.5f - rect.height * 0.5f + 8.0f};
    ui->tree_placed = true;
}

/* The skill under a point of the GUI; RPG_SKILLS for none. */
static size_t rpg_tree_hit(const rpg_ui *ui, tb_canvas_rect rect, tb_vec2 point)
{
    const tb_vec2 at = tb_paint_view_point(&ui->tree_view, rect, point);

    for (size_t skill = 0; skill < RPG_SKILLS; skill++)
    {
        const tb_vec2 node = rpg_skill_at(&ui->state->skills[skill]);
        if (hypotf(at.x - node.x, at.y - node.y) <= RPG_TREE_NODE + 4.0f)
        {
            return skill;
        }
    }
    return RPG_SKILLS;
}

/* The skill the chosen one leads to on a side: across, the nearest in its
 * row; up or down, the nearest across in the nearest row that way.
 * RPG_SKILLS for none there. */
static size_t rpg_tree_toward(const rpg_ui *ui, tb_key key)
{
    const tb_vec2 from = rpg_skill_at(&ui->state->skills[ui->skill]);
    const bool across = key == TB_KEY_LEFT || key == TB_KEY_RIGHT;
    const float way = key == TB_KEY_LEFT || key == TB_KEY_UP ? -1.0f : 1.0f;
    size_t best = RPG_SKILLS;
    float best_along = 0.0f;
    float best_off = 0.0f;

    for (size_t skill = 0; skill < RPG_SKILLS; skill++)
    {
        const tb_vec2 at = rpg_skill_at(&ui->state->skills[skill]);
        const float along = (across ? at.x - from.x : at.y - from.y) * way;
        const float off = fabsf(across ? at.y - from.y : at.x - from.x);
        /* Across stays in the row. */
        if (skill == ui->skill || along <= 0.0f || (across && off > 1.0f))
        {
            continue;
        }
        if (best == RPG_SKILLS || along < best_along - 1.0f ||
            (along < best_along + 1.0f && off < best_off))
        {
            best = skill;
            best_along = along;
            best_off = off;
        }
    }
    return best;
}

static tb_vec2 rpg_tree_measure(tb_widget widget, const void *data)
{
    (void)widget;
    (void)data;
    return TB_LITERAL(tb_vec2){RPG_TREE_WIDTH, RPG_TREE_HEIGHT};
}

static void rpg_tree_draw(tb_widget widget, const void *data, tb_gui_paint *paint)
{
    const rpg_tree_data *const tree = (const rpg_tree_data *)data;
    rpg_ui *const ui = tree->ui;
    const rpg_state *const state = ui->state;
    const tb_ui_theme *const palette = tb_gui_theme(ui->gui);
    const tb_canvas_rect rect = tb_gui_paint_rect(paint);
    const tb_vec4 accent = palette->colors[TB_UI_COLOR_ACCENT];
    const tb_vec4 text = palette->colors[TB_UI_COLOR_TEXT];
    const tb_vec4 quiet = {text.x, text.y, text.z, 0.28f};
    const bool focused = (tb_widget_state(widget) & TB_WIDGET_FOCUS_VISIBLE) != 0;

    tb_gui_paint_fill(paint, rect, 12.0f, TB_LITERAL(tb_vec4){0.0f, 0.0f, 0.0f, 0.22f});
    if (focused)
    {
        tb_gui_paint_outline(paint, rect, 12.0f, 2.0f, accent);
    }
    if (!ui->tree_placed)
    {
        rpg_tree_place(ui, rect);
    }
    tb_gui_paint_set_view(paint, &ui->tree_view);
    for (size_t skill = 0; skill < RPG_SKILLS; skill++)
    {
        const rpg_skill *const held = &state->skills[skill];
        if (held->needs < 0)
        {
            continue;
        }
        /* From the skill it requires, down to it. */
        const tb_vec2 from = rpg_skill_at(&state->skills[held->needs]);
        const tb_vec2 to = rpg_skill_at(held);
        const float bend = (to.y - from.y) * 0.5f;
        tb_gui_paint_curve(paint, TB_LITERAL(tb_vec2){from.x, from.y + RPG_TREE_NODE},
                           TB_LITERAL(tb_vec2){from.x, from.y + bend},
                           TB_LITERAL(tb_vec2){to.x, to.y - bend},
                           TB_LITERAL(tb_vec2){to.x, to.y - RPG_TREE_NODE},
                           held->learned ? 3.0f : 2.0f, held->learned ? accent : quiet);
    }
    for (size_t skill = 0; skill < RPG_SKILLS; skill++)
    {
        const rpg_skill *const held = &state->skills[skill];
        const tb_vec2 at = rpg_skill_at(held);
        const bool open = rpg_skill_available(state, skill);
        const tb_gui_text_block label = {
            .text = tb_text_from_cstr(held->name),
            .font = {.role = TB_FONT_ROLE_UI, .weight = TB_FONT_WEIGHT_REGULAR, .size = 11.0f},
            .anchor = TB_GUI_ANCHOR_CENTER};
        const tb_vec2 size = tb_gui_measure_text(ui->gui, &label);
        /* Its name on a plate of its own, so that the curve that leaves the
         * skill passes behind it. */
        const tb_canvas_rect name = {at.x - size.x * 0.5f - 6.0f, at.y + RPG_TREE_NODE + 5.0f,
                                     size.x + 12.0f, size.y + 4.0f};

        tb_gui_paint_circle(paint, at, RPG_TREE_NODE,
                            held->learned ? accent
                                          : TB_LITERAL(tb_vec4){0.16f, 0.19f, 0.23f, 1.0f});
        tb_gui_paint_arc(paint, at, RPG_TREE_NODE, 0.0f, 1.0f, 2.0f,
                         held->learned || open ? accent : quiet);
        if (skill == ui->skill)
        {
            tb_gui_paint_arc(paint, at, RPG_TREE_NODE + 6.0f, 0.0f, 1.0f, 2.0f, text);
        }
        tb_gui_paint_fill(paint, name, 6.0f, TB_LITERAL(tb_vec4){0.07f, 0.09f, 0.11f, 1.0f});
        tb_gui_paint_text(paint, &label, name, held->learned || open ? text : quiet);
    }
}

static bool rpg_tree_event(tb_widget widget, void *data, const tb_gui_event *event)
{
    const rpg_tree_data *const tree = (const rpg_tree_data *)data;
    rpg_ui *const ui = tree->ui;
    const tb_canvas_rect rect = tb_widget_rect(widget);

    switch (event->kind)
    {
    case TB_GUI_EVENT_PRESS: {
        const size_t hit = rpg_tree_hit(ui, rect, event->position);
        ui->tree_panning = hit == RPG_SKILLS;
        ui->tree_grabbed = event->position;
        if (hit != RPG_SKILLS)
        {
            rpg_tree_choose(ui, hit);
        }
        return true;
    }
    case TB_GUI_EVENT_MOTION:
        if (ui->tree_panning && (tb_widget_state(widget) & TB_WIDGET_PRESSED) != 0)
        {
            /* The tree is dragged: the content follows the mouse. */
            ui->tree_view.origin.x -= (event->position.x - ui->tree_grabbed.x) / ui->tree_view.zoom;
            ui->tree_view.origin.y -= (event->position.y - ui->tree_grabbed.y) / ui->tree_view.zoom;
            ui->tree_grabbed = event->position;
        }
        return true;
    case TB_GUI_EVENT_RELEASE:
        ui->tree_panning = false;
        return true;
    case TB_GUI_EVENT_WHEEL:
        tb_paint_view_zoom_about(&ui->tree_view, rect, event->position,
                                 event->wheel.y > 0.0f ? 1.15f : 1.0f / 1.15f, RPG_TREE_ZOOM_LEAST,
                                 RPG_TREE_ZOOM_MOST);
        return true;
    case TB_GUI_EVENT_DOUBLE_CLICK:
        if (rpg_tree_hit(ui, rect, event->position) == ui->skill)
        {
            rpg_tree_learn(ui);
        }
        return true;
    case TB_GUI_EVENT_KEY:
        if (event->key == TB_KEY_ENTER || event->key == TB_KEY_SPACE)
        {
            if (!event->repeat)
            {
                rpg_tree_learn(ui);
            }
            return true;
        }
        if (event->key == TB_KEY_LEFT || event->key == TB_KEY_RIGHT || event->key == TB_KEY_UP ||
            event->key == TB_KEY_DOWN)
        {
            /* Within the tree while there is a skill that way; then the
             * focus goes on to what is beside the tree. */
            const size_t next = rpg_tree_toward(ui, event->key);
            if (next == RPG_SKILLS)
            {
                return false;
            }
            rpg_tree_choose(ui, next);
            return true;
        }
        return false;
    case TB_GUI_EVENT_ENTER:
    case TB_GUI_EVENT_LEAVE:
    case TB_GUI_EVENT_CLICK:
    case TB_GUI_EVENT_TEXT:
    case TB_GUI_EVENT_FOCUS_IN:
    case TB_GUI_EVENT_FOCUS_OUT:
    case TB_GUI_EVENT_RESIZE:
    case TB_GUI_EVENT_COMMAND:
    case TB_GUI_EVENT_CHANGED:
    case TB_GUI_EVENT_VALIDATE:
    case TB_GUI_EVENT_POPUP_CLOSE:
    case TB_GUI_EVENT_BACK:
    case TB_GUI_EVENT_DRAG_ENTER:
    case TB_GUI_EVENT_DRAG_MOTION:
    case TB_GUI_EVENT_DRAG_LEAVE:
    case TB_GUI_EVENT_DROP:
    case TB_GUI_EVENT_DRAG_END:
    case TB_GUI_EVENT_COUNT:
        break;
    }
    return false;
}

static const tb_widget_class rpg_tree_kind = {.name = "rpg_tree",
                                              .data_size = sizeof(rpg_tree_data),
                                              .flags = TB_WIDGET_CLASS_FOCUSABLE |
                                                       TB_WIDGET_CLASS_FOCUS_ON_CLICK,
                                              .role = TB_GUI_ROLE_CANVAS,
                                              .measure = rpg_tree_measure,
                                              .draw = rpg_tree_draw,
                                              .event = rpg_tree_event};

void rpg_register_tree(tb_gui *gui)
{
    (void)tb_gui_register_class(gui, &rpg_tree_kind);
}

static void rpg_on_learn(const tb_gui_event *event, void *user)
{
    rpg_ui *const ui = (rpg_ui *)user;

    (void)event;
    rpg_tree_learn(ui);
    /* The button is disabled once its skill is learned: the focus goes
     * back to the tree, to choose the next. */
    (void)tb_widget_focus(ui->parts[RPG_TREE]);
}

static void rpg_on_pages_close(const tb_gui_event *event, void *user)
{
    (void)event;
    rpg_ui_back((rpg_ui *)user);
}

void rpg_ui_build_skills(rpg_ui *ui)
{
    const tb_widget screen = rpg_screen_frame(ui, RPG_SCREEN_SKILLS, "Scrim.Frame");
    const tb_widget panel =
        tb_frame(screen, TB_TEMPORARY(tb_frame_desc, .background = true, .border = true));
    const tb_widget title = rpg_text(panel, "Skills", "Title.Label");
    const tb_widget points = rpg_text(panel, "", "Secondary.Label");
    const tb_widget tree = tb_widget_create(panel, &rpg_tree_kind);
    const tb_widget side = tb_frame(panel, NULL);
    const tb_widget name = rpg_text(side, "", "Heading.Label");
    const tb_widget state = rpg_text(side, "", "Eyebrow.Label");
    const tb_widget text =
        tb_label(side, TB_TEMPORARY(tb_label_desc, .text = "", .wrap_length = 220.0f));
    const tb_widget cost = rpg_text(side, "", "Secondary.Label");
    const tb_widget learn = rpg_button(ui, side, "Learn", rpg_on_learn);
    const tb_widget close = rpg_button(ui, side, "Close", rpg_on_pages_close);
    const tb_widget hint =
        rpg_text(panel, "Arrows walk the tree.  Drag to move it, and turn the wheel to zoom.",
                 "Caption.Label");
    rpg_tree_data *const data = (rpg_tree_data *)tb_widget_data(tree);
    const tb_gui_value first = tb_gui_bool(true);

    data->ui = ui;
    tb_widget_set_style(panel, "Panel.Frame");
    (void)tb_grid_row_configure(screen, 0, TB_TEMPORARY(tb_grid_track, .weight = 1.0f));
    (void)tb_grid_column_configure(screen, 0, TB_TEMPORARY(tb_grid_track, .weight = 1.0f));
    (void)tb_grid(panel, NULL);
    (void)tb_grid(title, TB_TEMPORARY(tb_grid_options, .sticky = TB_STICKY_W,
                                      .pady = {0.0f, RPG_GAP * 1.5f}));
    (void)tb_grid(points, TB_TEMPORARY(tb_grid_options, .column = 1, .sticky = TB_STICKY_E,
                                       .pady = {0.0f, RPG_GAP * 1.5f}));
    (void)tb_grid(tree, TB_TEMPORARY(tb_grid_options, .row = 1, .padx = {0.0f, RPG_GROUP_GAP}));
    (void)tb_grid(side,
                  TB_TEMPORARY(tb_grid_options, .row = 1, .column = 1, .sticky = TB_STICKY_NS));
    (void)tb_grid(hint, TB_TEMPORARY(tb_grid_options, .row = 2, .column_span = 2,
                                     .sticky = TB_STICKY_W, .pady = {RPG_GAP * 1.5f, 0.0f}));
    (void)tb_grid_column_configure(side, 0, TB_TEMPORARY(tb_grid_track, .minsize = 230.0f));
    (void)tb_grid_row_configure(side, 4, TB_TEMPORARY(tb_grid_track, .weight = 1.0f));
    (void)tb_grid(name, TB_TEMPORARY(tb_grid_options, .row = 0, .sticky = TB_STICKY_W));
    (void)tb_grid(state, TB_TEMPORARY(tb_grid_options, .row = 1, .sticky = TB_STICKY_W,
                                      .pady = {2.0f, RPG_GAP * 1.5f}));
    (void)tb_grid(text, TB_TEMPORARY(tb_grid_options, .row = 2, .sticky = TB_STICKY_W));
    (void)tb_grid(cost, TB_TEMPORARY(tb_grid_options, .row = 3, .sticky = TB_STICKY_W,
                                     .pady = {RPG_GAP * 1.5f, 0.0f}));
    (void)tb_grid(learn, TB_TEMPORARY(tb_grid_options, .row = 5, .sticky = TB_STICKY_EW,
                                      .pady = {0.0f, RPG_GAP}));
    (void)tb_grid(close, TB_TEMPORARY(tb_grid_options, .row = 6, .sticky = TB_STICKY_EW));
    (void)tb_widget_set(tree, "default_focus", &first);
    ui->parts[RPG_TREE] = tree;
    ui->parts[RPG_TREE_NAME] = name;
    ui->parts[RPG_TREE_STATE] = state;
    ui->parts[RPG_TREE_POINTS] = points;
    ui->parts[RPG_TREE_LEARN] = learn;
    ui->parts[RPG_TREE_CLOSE] = close;
    ui->skill_text = text;
    ui->skill_cost = cost;
    ui->skill_points_shown = -1;
}

/* ---------------------------------------------------------------------------
 * The journal.
 * ------------------------------------------------------------------------- */

/* Show the chosen quest on the page. */
static void rpg_journal_read(rpg_ui *ui)
{
    const rpg_quest *const quest = &ui->state->quests[ui->quest];
    const tb_gui_value done = tb_gui_float((float)quest->done);
    const tb_gui_value total = tb_gui_float((float)quest->total);
    char text[96] = {0};

    (void)tb_widget_set_text(ui->parts[RPG_JOURNAL_TITLE], quest->title);
    (void)tb_widget_set_text(ui->quest_text, quest->text);
    if (rpg_quest_finished(ui->state, ui->quest))
    {
        (void)tb_fmt_buffer(text, sizeof(text), "%s: done", quest->objective);
    }
    else
    {
        (void)tb_fmt_buffer(text, sizeof(text), "%s: %d of %d", quest->objective, (int)quest->done,
                            (int)quest->total);
    }
    (void)tb_widget_set_text(ui->quest_objective, text);
    (void)tb_widget_set(ui->parts[RPG_JOURNAL_PROGRESS], "maximum", &total);
    (void)tb_widget_set(ui->parts[RPG_JOURNAL_PROGRESS], "value", &done);
    (void)tb_var_set_bool(ui->quest_follows, quest->tracked);
    ui->quest_read_done = quest->done;
}

static void rpg_on_quest(const tb_gui_event *event, void *user)
{
    rpg_ui *const ui = (rpg_ui *)user;
    const size_t chosen = tb_listbox_active(event->widget);

    if (chosen < RPG_QUESTS)
    {
        ui->quest = chosen;
        rpg_journal_read(ui);
    }
}

/* The switch was turned: the game follows the quest, or stops. */
static void rpg_on_follow(const tb_gui_event *event, void *user)
{
    rpg_ui *const ui = (rpg_ui *)user;

    (void)event;
    ui->state->quests[ui->quest].tracked = tb_var_get_bool(ui->quest_follows);
}

void rpg_ui_build_journal(rpg_ui *ui)
{
    const char *titles[RPG_QUESTS] = {0};
    const tb_widget screen = rpg_screen_frame(ui, RPG_SCREEN_JOURNAL, "Scrim.Frame");
    const tb_widget panel =
        tb_frame(screen, TB_TEMPORARY(tb_frame_desc, .background = true, .border = true));
    const tb_widget title = rpg_text(panel, "Journal", "Title.Label");
    const tb_widget page = tb_frame(panel, NULL);
    const tb_widget name = rpg_text(page, "", "Heading.Label");
    const tb_widget text =
        tb_label(page, TB_TEMPORARY(tb_label_desc, .text = "", .wrap_length = 380.0f));
    const tb_widget objective = rpg_text(page, "", "Secondary.Label");
    const tb_widget progress =
        tb_progressbar(page, TB_TEMPORARY(tb_progressbar_desc, .length = 380.0f));
    const tb_widget close = rpg_button(ui, panel, "Close", rpg_on_pages_close);
    const tb_gui_value first = tb_gui_bool(true);

    for (size_t quest = 0; quest < RPG_QUESTS; quest++)
    {
        titles[quest] = ui->state->quests[quest].title;
    }
    const tb_widget list =
        tb_listbox(panel, TB_TEMPORARY(tb_listbox_desc, .width = 220.0f, .command = rpg_on_quest,
                                       .user = ui, .items = titles, .item_count = RPG_QUESTS));
    ui->quest_follows = tb_var_bool(ui->gui, false);
    const tb_widget follow = tb_switch(
        page, TB_TEMPORARY(tb_switch_desc, .text = "Follow on the map",
                           .variable = ui->quest_follows, .command = rpg_on_follow, .user = ui));

    tb_widget_set_style(panel, "Panel.Frame");
    tb_widget_set_style(text, "Speech.Label");
    (void)tb_grid_row_configure(screen, 0, TB_TEMPORARY(tb_grid_track, .weight = 1.0f));
    (void)tb_grid_column_configure(screen, 0, TB_TEMPORARY(tb_grid_track, .weight = 1.0f));
    (void)tb_grid(panel, NULL);
    (void)tb_grid(title, TB_TEMPORARY(tb_grid_options, .column_span = 2, .sticky = TB_STICKY_W,
                                      .pady = {0.0f, RPG_GROUP_GAP}));
    (void)tb_grid(list, TB_TEMPORARY(tb_grid_options, .row = 1, .sticky = TB_STICKY_N,
                                     .padx = {0.0f, RPG_GROUP_GAP * 1.5f}));
    (void)tb_grid(page,
                  TB_TEMPORARY(tb_grid_options, .row = 1, .column = 1, .sticky = TB_STICKY_N));
    (void)tb_grid(close, TB_TEMPORARY(tb_grid_options, .row = 2, .column = 1, .sticky = TB_STICKY_E,
                                      .pady = {RPG_GROUP_GAP, 0.0f}));
    /* The page keeps its size whichever quest it shows. */
    (void)tb_grid_column_configure(page, 0, TB_TEMPORARY(tb_grid_track, .minsize = 380.0f));
    (void)tb_grid_row_configure(page, 1, TB_TEMPORARY(tb_grid_track, .minsize = 96.0f));
    (void)tb_grid(name, TB_TEMPORARY(tb_grid_options, .row = 0, .sticky = TB_STICKY_W));
    (void)tb_grid(text, TB_TEMPORARY(tb_grid_options, .row = 1, .sticky = TB_STICKY_N | TB_STICKY_W,
                                     .pady = {RPG_GAP, RPG_GAP * 1.5f}));
    (void)tb_grid(objective, TB_TEMPORARY(tb_grid_options, .row = 2, .sticky = TB_STICKY_W));
    (void)tb_grid(progress, TB_TEMPORARY(tb_grid_options, .row = 3, .sticky = TB_STICKY_W,
                                         .pady = {RPG_GAP, RPG_GAP * 2.0f}));
    (void)tb_grid(follow, TB_TEMPORARY(tb_grid_options, .row = 4, .sticky = TB_STICKY_W));
    (void)tb_widget_set(list, "default_focus", &first);
    (void)tb_listbox_activate(list, 0);
    (void)tb_listbox_select(list, 0, true);
    ui->parts[RPG_JOURNAL_LIST] = list;
    ui->parts[RPG_JOURNAL_TITLE] = name;
    ui->parts[RPG_JOURNAL_PROGRESS] = progress;
    ui->parts[RPG_JOURNAL_TRACK] = follow;
    ui->parts[RPG_JOURNAL_CLOSE] = close;
    ui->quest_text = text;
    ui->quest_objective = objective;
    ui->quest_read_done = -1;
}

/* What the pages say follows the game: points spent or won elsewhere, and
 * a quest that moved on while its page was open. */
void rpg_ui_update_pages(rpg_ui *ui)
{
    const rpg_state *const state = ui->state;

    if (ui->skill_points_shown != state->skill_points)
    {
        ui->skill_points_shown = state->skill_points;
        rpg_tree_describe(ui);
    }
    if (ui->quest_read_done != state->quests[ui->quest].done ||
        tb_var_get_bool(ui->quest_follows) != state->quests[ui->quest].tracked)
    {
        rpg_journal_read(ui);
    }
}
