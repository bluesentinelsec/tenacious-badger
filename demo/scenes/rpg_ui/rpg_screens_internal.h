/* What the RPG interface's sources share: the interface itself, the kinds
 * it adds to the GUI, and each screen's builder. */
#ifndef RPG_SCREENS_INTERNAL_H
#define RPG_SCREENS_INTERNAL_H

#include "rpg_screens.h"

#define RPG_COUNT_OF(array) (sizeof(array) / sizeof((array)[0]))

/* Units between a screen's content and the frame's edge: the safe area. */
#define RPG_MARGIN 28.0f
/* Units between things that belong together, and between groups. */
#define RPG_GAP 8.0f
#define RPG_GROUP_GAP 20.0f
/* A tile's side, in units: a slot of the bag, an ability. */
#define RPG_TILE 56.0f

/* What a tile shows. */
typedef enum rpg_tile_role
{
    RPG_TILE_BAG,     /* a slot of the bag */
    RPG_TILE_WORN,    /* a slot of what is worn */
    RPG_TILE_ABILITY, /* an ability, on the HUD */
    RPG_TILE_QUICK    /* a supply used from the HUD */
} rpg_tile_role;

/* An item's place: a slot of the bag, or of what is worn. What a drag of
 * an item carries. */
typedef struct rpg_place
{
    bool worn;
    int32_t index;
} rpg_place;

struct rpg_ui
{
    tb_gui *gui;
    rpg_state *state;
    tb_theme *theme; /* the screens' own styles, over the look's */
    tb_widget screens[RPG_SCREEN_COUNT];
    tb_widget parts[RPG_PART_COUNT];
    tb_widget bag[RPG_BAG_SLOTS];
    tb_widget worn[RPG_EQUIP_COUNT];
    rpg_screen screen;
    double seconds; /* the interface's own clock */
    bool quit_asked;
    tb_widget opener; /* the control of the HUD a panel was opened from */

    /* Settings: a variable for each, written to the game as it changes. */
    tb_var settings[RPG_SETTINGS_VIBRATION - RPG_SETTINGS_MASTER + 1];
    bool settings_following; /* the variables are being set from the game */

    /* Saves. */
    bool saving;      /* the save screen saves; otherwise it loads */
    size_t save_slot; /* the slot a question was asked about */

    /* The HUD: what it last showed, so that it changes only what changed. */
    float health_shown;
    float stamina_shown;
    int32_t health_text;
    tb_animation health_move; /* the bars ease to a value that jumped */
    tb_animation stamina_move;
    tb_var cooldowns[RPG_ABILITIES];
    tb_widget cooldown_texts[RPG_ABILITIES];
    int32_t cooldown_shown[RPG_ABILITIES];
    tb_widget effect_glyphs[RPG_EFFECTS];
    tb_var effects[RPG_EFFECTS];
    bool effect_shown[RPG_EFFECTS];
    tb_widget quest_titles[RPG_QUESTS];
    tb_widget quest_lines[RPG_QUESTS];
    int32_t quest_done[RPG_QUESTS];
    bool quest_tracked[RPG_QUESTS];

    /* The inventory. */
    rpg_filter filter;
    rpg_sort sort;
    uint32_t items_shown; /* the game's items_version the numbers were written for */
    rpg_place asked;      /* the slot a menu, or a question, is about */
    tb_widget refused;    /* the slot that last said no */
    double refused_until;
    tb_vec2 pressed_at; /* where a slot was pressed, to begin a drag from */
    tb_widget tip_card; /* the item card's content, hidden for an empty slot */
    tb_widget tip_lines[3];

    /* The skill tree. */
    tb_paint_view tree_view;
    bool tree_placed;
    size_t skill; /* the one chosen */
    tb_vec2 tree_grabbed;
    bool tree_panning;
    tb_widget skill_text;
    tb_widget skill_cost;
    int32_t skill_points_shown; /* the points the page was written for */

    /* The journal. */
    size_t quest; /* the one read */
    tb_widget quest_text;
    tb_widget quest_objective;
    tb_var quest_follows;    /* the switch: the quest read is followed */
    int32_t quest_read_done; /* how far the quest was when its page was written */

    /* The dialogue. */
    size_t line;
    double typed;       /* characters of the line shown so far */
    size_t typed_shown; /* how many the label holds */
};

/* --- rpg_screens.c ---------------------------------------------------------- */

/* A screen's frame, filling the root's one cell, hidden until shown. */
tb_widget rpg_screen_frame(rpg_ui *ui, rpg_screen screen, const char *style);
/* A label of a style class. */
tb_widget rpg_text(tb_widget parent, const char *text, const char *style);
/* A button of the screens' own. */
tb_widget rpg_button(rpg_ui *ui, tb_widget parent, const char *text, tb_gui_callback *command);
/* The main menu, the settings and the saved games. */
void rpg_ui_build_menus(rpg_ui *ui);
/* Set the settings' controls from the game, and the saves' from its slots. */
void rpg_ui_follow_settings(rpg_ui *ui);
void rpg_ui_list_saves(rpg_ui *ui);
/* Go back from the screen shown to the one it was opened from. */
void rpg_ui_back(rpg_ui *ui);

/* --- rpg_hud.c -------------------------------------------------------------- */

void rpg_ui_build_hud(rpg_ui *ui);
void rpg_ui_build_dialogue(rpg_ui *ui);
void rpg_ui_update_hud(rpg_ui *ui, double seconds);
void rpg_ui_update_dialogue(rpg_ui *ui, double seconds);
/* Begin the conversation, when its screen is shown. */
void rpg_ui_talk(rpg_ui *ui);

/* --- rpg_inventory.c -------------------------------------------------------- */

void rpg_register_tile(tb_gui *gui);
/* A tile of a role, for the index of what it shows. */
tb_widget rpg_tile(rpg_ui *ui, tb_widget parent, rpg_tile_role role, int32_t index);
void rpg_ui_build_inventory(rpg_ui *ui);
void rpg_ui_update_inventory(rpg_ui *ui);
/* Use a supply from the bag: what the HUD's quick slots do too. */
void rpg_ui_use(rpg_ui *ui, size_t slot);
/* Draw an item, an ability, and an effect, with the paint's primitives. */
void rpg_draw_item(tb_gui_paint *paint, tb_canvas_rect rect, int32_t type, float alpha);
void rpg_draw_ability(tb_gui_paint *paint, tb_canvas_rect rect, size_t ability, float alpha);
tb_vec4 rpg_rarity_color(rpg_rarity rarity);

/* --- rpg_pages.c ------------------------------------------------------------ */

void rpg_register_tree(tb_gui *gui);
void rpg_ui_build_skills(rpg_ui *ui);
void rpg_ui_build_journal(rpg_ui *ui);
void rpg_ui_update_pages(rpg_ui *ui);

#endif
