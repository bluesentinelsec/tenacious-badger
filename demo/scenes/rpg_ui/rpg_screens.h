/* The RPG interface demo's screens: every one built in a GUI it is given,
 * over a game it is given, so that they are made without a window and
 * driven by fed events. The game is the truth: the screens show it, and
 * change it only through its own functions. */
#ifndef RPG_SCREENS_H
#define RPG_SCREENS_H

#include "rpg_state.h"

#include "badger/gui.h"
#include "badger/window.h"

/* The GUI's scale over a design of 1920 by 1080: its root is 1280 by 720
 * units on a 16:9 frame, and text a living room reads. */
#define RPG_UI_SCALE 1.5f

/* The seconds one screen takes to give way to another. */
#define RPG_UI_TRANSITION 0.25

typedef enum rpg_screen
{
    RPG_SCREEN_MAIN,      /* the main menu */
    RPG_SCREEN_SETTINGS,  /* audio, video and controls */
    RPG_SCREEN_SAVES,     /* saved games, to save in or to load */
    RPG_SCREEN_HUD,       /* the game, under its heads-up display */
    RPG_SCREEN_INVENTORY, /* the bag and what is worn */
    RPG_SCREEN_SKILLS,    /* the skill tree */
    RPG_SCREEN_JOURNAL,   /* quests */
    RPG_SCREEN_DIALOGUE,  /* a conversation */
    RPG_SCREEN_COUNT
} rpg_screen;

/* The widgets a scene or a test asks for by name. */
typedef enum rpg_part
{
    RPG_MAIN_CONTINUE,
    RPG_MAIN_NEW,
    RPG_MAIN_SAVE,
    RPG_MAIN_LOAD,
    RPG_MAIN_SETTINGS,
    RPG_MAIN_QUIT,
    RPG_SETTINGS_TABS,
    RPG_SETTINGS_MASTER,
    RPG_SETTINGS_MUSIC,
    RPG_SETTINGS_EFFECTS,
    RPG_SETTINGS_SUBTITLES,
    RPG_SETTINGS_FULLSCREEN,
    RPG_SETTINGS_VSYNC,
    RPG_SETTINGS_QUALITY,
    RPG_SETTINGS_BRIGHTNESS,
    RPG_SETTINGS_SENSITIVITY,
    RPG_SETTINGS_INVERT,
    RPG_SETTINGS_VIBRATION,
    RPG_SETTINGS_DEFAULTS,
    RPG_SETTINGS_BACK,
    RPG_SAVES_TITLE,
    RPG_SAVES_SLOT,                               /* and the three after it */
    RPG_SAVES_ERASE = RPG_SAVES_SLOT + RPG_SAVES, /* and the three after it */
    RPG_SAVES_BACK = RPG_SAVES_ERASE + RPG_SAVES,
    RPG_HUD_VITALS,
    RPG_HUD_HEALTH,
    RPG_HUD_STAMINA,
    RPG_HUD_HEALTH_TEXT,
    RPG_HUD_TOASTS,
    RPG_HUD_MINIMAP,
    RPG_HUD_QUESTS,
    RPG_HUD_EFFECT,                                     /* and the three after it */
    RPG_HUD_ABILITY = RPG_HUD_EFFECT + RPG_EFFECTS,     /* and the three after it */
    RPG_HUD_COOLDOWN = RPG_HUD_ABILITY + RPG_ABILITIES, /* and the three after it */
    RPG_HUD_QUICK = RPG_HUD_COOLDOWN + RPG_ABILITIES,   /* and the one after it */
    RPG_HUD_BAG = RPG_HUD_QUICK + 2,
    RPG_HUD_SKILLS,
    RPG_HUD_JOURNAL,
    RPG_HUD_TALK,
    RPG_HUD_MENU,
    RPG_BAG_FILTER,
    RPG_BAG_SORT,
    RPG_BAG_TIDY,
    RPG_BAG_CLOSE,
    RPG_BAG_TIP,
    RPG_BAG_TIP_NAME,
    RPG_BAG_MENU,
    RPG_BAG_STATS,
    RPG_TREE,
    RPG_TREE_NAME,
    RPG_TREE_STATE,
    RPG_TREE_POINTS,
    RPG_TREE_LEARN,
    RPG_TREE_CLOSE,
    RPG_JOURNAL_LIST,
    RPG_JOURNAL_TITLE,
    RPG_JOURNAL_PROGRESS,
    RPG_JOURNAL_TRACK,
    RPG_JOURNAL_CLOSE,
    RPG_TALK_SPEAKER,
    RPG_TALK_TEXT,
    RPG_TALK_SKIP,
    RPG_TALK_CHOICE, /* and the two after it */
    RPG_PART_COUNT = RPG_TALK_CHOICE + 3
} rpg_part;

typedef struct rpg_ui rpg_ui;

/* Build every screen in a GUI, over a game; the main menu is shown. The GUI
 * is given the scale and the look the screens are made for. Both are
 * borrowed for the interface's life. */
rpg_ui *rpg_ui_create(tb_gui *gui, rpg_state *state);

/* Release the interface, before its GUI is destroyed. */
void rpg_ui_destroy(rpg_ui *ui);

/* Show what the game holds now, and let the interface's own time pass:
 * called each frame before the GUI's update. */
void rpg_ui_update(rpg_ui *ui, double seconds);

/* Go to a screen, with the transition between the one shown and it. */
void rpg_ui_show(rpg_ui *ui, rpg_screen screen);

/* The screen shown, or being gone to. */
rpg_screen rpg_ui_screen(const rpg_ui *ui);

/* A screen's widget, and a part of one. */
tb_widget rpg_ui_screen_widget(const rpg_ui *ui, rpg_screen screen);
tb_widget rpg_ui_part(const rpg_ui *ui, rpg_part part);

/* The widgets of the bag's slots and of what is worn. */
tb_widget rpg_ui_bag_slot(const rpg_ui *ui, size_t slot);
tb_widget rpg_ui_worn_slot(const rpg_ui *ui, rpg_equip_slot slot);

/* A key of the game's own, before the GUI is given it: the screens' keys
 * and the abilities'. Returns whether it was used. */
bool rpg_ui_key(rpg_ui *ui, tb_key key);

/* Open the menu of the slot with the focus, as a gamepad's button does. */
bool rpg_ui_context(rpg_ui *ui);

/* Tell the player something in passing. */
void rpg_ui_notify(rpg_ui *ui, const char *text);

/* Whether the player asked to leave the game, and confirmed it. */
bool rpg_ui_quit_asked(const rpg_ui *ui);

#endif
