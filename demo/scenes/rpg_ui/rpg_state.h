/* The game behind the RPG interface demo: a hero's bag and equipment, their
 * vitals and abilities, quests, skills, settings and saves. It knows nothing
 * of the GUI, which shows it and changes it only through these functions,
 * so that the two cannot fall out of step. */
#ifndef RPG_STATE_H
#define RPG_STATE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define RPG_BAG_COLUMNS 6
#define RPG_BAG_ROWS 5
#define RPG_BAG_SLOTS (RPG_BAG_COLUMNS * RPG_BAG_ROWS)
/* Items of one type a slot holds at most, when the type stacks. */
#define RPG_STACK_MOST 20
#define RPG_ABILITIES 4
#define RPG_EFFECTS 4
#define RPG_QUESTS 5
#define RPG_SKILLS 9
#define RPG_SAVES 4
#define RPG_NO_ITEM (-1)

/* The types of item the game and its interface name: indices of the
 * catalog. */
enum
{
    RPG_ITEM_REEDCUTTER = 0,
    RPG_ITEM_SPEAR = 1,
    RPG_ITEM_BUCKLER = 2,
    RPG_ITEM_CAP = 4,
    RPG_ITEM_TONIC = 10,
    RPG_ITEM_FLATBREAD = 12,
    RPG_ITEM_EEL = 13,
    RPG_ITEM_FIBER = 14,
    RPG_ITEM_IRON = 15,
    RPG_ITEM_FEATHER = 16
};

/* What an item is, which says where it may be worn. */
typedef enum rpg_item_kind
{
    RPG_KIND_WEAPON,
    RPG_KIND_SHIELD,
    RPG_KIND_HELM,
    RPG_KIND_ARMOR,
    RPG_KIND_BOOTS,
    RPG_KIND_RING,
    RPG_KIND_POTION,
    RPG_KIND_FOOD,
    RPG_KIND_MATERIAL,
    RPG_KIND_COUNT
} rpg_item_kind;

typedef enum rpg_rarity
{
    RPG_COMMON,
    RPG_FINE,
    RPG_RARE,
    RPG_FABLED,
    RPG_RARITY_COUNT
} rpg_rarity;

/* Where gear is worn. */
typedef enum rpg_equip_slot
{
    RPG_EQUIP_WEAPON,
    RPG_EQUIP_SHIELD,
    RPG_EQUIP_HELM,
    RPG_EQUIP_ARMOR,
    RPG_EQUIP_BOOTS,
    RPG_EQUIP_RING,
    RPG_EQUIP_COUNT
} rpg_equip_slot;

/* A type of item: what every item of it is. */
typedef struct rpg_item_type
{
    const char *name;
    rpg_item_kind kind;
    rpg_rarity rarity;
    int32_t attack;
    int32_t defense;
    int32_t heals;  /* health a potion or food gives back */
    int32_t value;  /* in coins */
    float weight;   /* in stones */
    bool stacks;    /* several in one slot */
    const char *text; /* a line about it */
} rpg_item_type;

/* What a slot holds: items of one type, or nothing. */
typedef struct rpg_stack
{
    int32_t type; /* an index of the catalog; RPG_NO_ITEM for an empty slot */
    int32_t count;
} rpg_stack;

/* Which items a filter lets through. */
typedef enum rpg_filter
{
    RPG_FILTER_ALL,
    RPG_FILTER_GEAR,
    RPG_FILTER_SUPPLIES,
    RPG_FILTER_MATERIALS,
    RPG_FILTER_COUNT
} rpg_filter;

/* What a bag is sorted by. */
typedef enum rpg_sort
{
    RPG_SORT_KIND,
    RPG_SORT_NAME,
    RPG_SORT_VALUE,
    RPG_SORT_RARITY,
    RPG_SORT_COUNT
} rpg_sort;

/* What moving a stack did. */
typedef enum rpg_move
{
    RPG_MOVE_NOTHING,  /* the same slot, an empty one, or out of range */
    RPG_MOVE_MOVED,    /* into an empty slot */
    RPG_MOVE_SWAPPED,  /* with what the slot held */
    RPG_MOVE_STACKED,  /* onto items of its type, all of it */
    RPG_MOVE_PARTLY,   /* onto items of its type, as many as fit; the rest stayed */
    RPG_MOVE_REFUSED   /* gear that does not fit where it was put */
} rpg_move;

typedef struct rpg_ability
{
    const char *name;
    float cooldown;  /* seconds between uses */
    float remaining; /* seconds until it is ready */
    float stamina;   /* what a use costs */
} rpg_ability;

typedef struct rpg_effect
{
    const char *name;
    float remaining; /* seconds left; 0 for none */
    float duration;
    bool harmful;
} rpg_effect;

typedef struct rpg_quest
{
    const char *title;
    const char *text;
    const char *objective;
    int32_t done;
    int32_t total;
    bool tracked; /* shown on the HUD */
} rpg_quest;

typedef struct rpg_skill
{
    const char *name;
    const char *text;
    int32_t cost;     /* skill points */
    int32_t requires; /* a skill that must be learned first; -1 for none */
    float x;          /* where it is in the tree, in its own units */
    float y;
    bool learned;
} rpg_skill;

/* What the settings menu holds. */
typedef struct rpg_settings
{
    float master_volume; /* each from 0 to 1 */
    float music_volume;
    float effects_volume;
    bool subtitles;
    bool fullscreen;
    bool vsync;
    int32_t quality;    /* 0 low, 1 medium, 2 high */
    float brightness;   /* 0 to 1 */
    float sensitivity;  /* 0.1 to 2 */
    bool invert_look;
    bool vibration;
} rpg_settings;

/* A saved game: what a slot of the save screen shows, and brings back. */
typedef struct rpg_save
{
    bool used;
    int32_t level;
    int32_t coins;
    float minutes; /* played */
    float health;
    rpg_stack bag[RPG_BAG_SLOTS];
    rpg_stack worn[RPG_EQUIP_COUNT];
    bool learned[RPG_SKILLS];
    int32_t quest_done[RPG_QUESTS];
    int32_t skill_points;
} rpg_save;

typedef struct rpg_state
{
    rpg_stack bag[RPG_BAG_SLOTS];
    rpg_stack worn[RPG_EQUIP_COUNT];
    float health;
    float health_most;
    float stamina;
    float stamina_most;
    int32_t level;
    int32_t coins;
    int32_t skill_points;
    float minutes; /* played */
    rpg_ability abilities[RPG_ABILITIES];
    rpg_effect effects[RPG_EFFECTS];
    rpg_quest quests[RPG_QUESTS];
    rpg_skill skills[RPG_SKILLS];
    rpg_settings settings;
    rpg_save saves[RPG_SAVES];
    /* Where the hero is on the map, walking a loop, for the minimap. */
    float map_x;
    float map_y;
    float heading; /* in turns */
    double seconds; /* since the game began */
    /* Counted up by every change to the bag or to what is worn, so that
     * whoever shows them knows when to look again. */
    uint32_t items_version;
} rpg_state;

/* A new game: a bag of a traveller's things, three quests under way, a few
 * skill points to spend, and one saved game. */
void rpg_state_init(rpg_state *state);

/* The settings a new game starts with. */
rpg_settings rpg_settings_default(void);

/* The catalog of item types. */
size_t rpg_item_count(void);
const rpg_item_type *rpg_item(int32_t type); /* NULL for RPG_NO_ITEM or out of range */
const char *rpg_kind_name(rpg_item_kind kind);
const char *rpg_rarity_name(rpg_rarity rarity);
const char *rpg_equip_name(rpg_equip_slot slot);

/* Where a kind of gear is worn; RPG_EQUIP_COUNT for what is not worn. */
rpg_equip_slot rpg_equip_slot_of(rpg_item_kind kind);

/* Whether a filter lets a type of item through. */
bool rpg_filter_takes(rpg_filter filter, int32_t type);

/* Put items in the bag: onto stacks of their type first, then into empty
 * slots. Returns how many did not fit. */
int32_t rpg_bag_add(rpg_state *state, int32_t type, int32_t count);

/* Move what a bag slot holds to another: into an empty slot, onto a stack
 * of its type as far as it fits, or in exchange for what is there. */
rpg_move rpg_bag_move(rpg_state *state, size_t from, size_t to);

/* Wear what a bag slot holds, in a slot it fits: what was worn there goes
 * back to the bag slot. Gear that does not fit is refused. */
rpg_move rpg_equip(rpg_state *state, size_t bag_slot, rpg_equip_slot slot);

/* Take off what is worn, into a bag slot: an empty one, or one holding gear
 * that fits the slot, which is worn in exchange. */
rpg_move rpg_unequip(rpg_state *state, rpg_equip_slot slot, size_t bag_slot);

/* Drink a potion or eat food from a bag slot: one of them is used up.
 * Returns the health it gave back; 0 for what cannot be used. */
int32_t rpg_bag_use(rpg_state *state, size_t slot);

/* Throw away what a bag slot holds. Returns how many items went. */
int32_t rpg_bag_drop(rpg_state *state, size_t slot);

/* Sort the bag: stacks of a type are gathered, then ordered, with the
 * empty slots last. */
void rpg_bag_sort(rpg_state *state, rpg_sort by);

/* What the hero's gear adds up to. */
int32_t rpg_attack(const rpg_state *state);
int32_t rpg_defense(const rpg_state *state);
float rpg_weight(const rpg_state *state);

/* Use an ability: false while it cools down, or without the stamina. */
bool rpg_ability_use(rpg_state *state, size_t ability);

/* Whether a skill can be learned now, and learning it. */
bool rpg_skill_available(const rpg_state *state, size_t skill);
bool rpg_skill_learn(rpg_state *state, size_t skill);

/* One more of a quest's objective is done. Returns whether that finished it. */
bool rpg_quest_advance(rpg_state *state, size_t quest);
bool rpg_quest_finished(const rpg_state *state, size_t quest);

/* Save the game in a slot, bring one back, and empty one. Loading an empty
 * slot fails and changes nothing. */
void rpg_save_write(rpg_state *state, size_t slot);
bool rpg_save_read(rpg_state *state, size_t slot);
void rpg_save_erase(rpg_state *state, size_t slot);

/* Let time pass: abilities cool down, effects wear off, stamina comes
 * back, and the hero walks on. */
void rpg_state_tick(rpg_state *state, double seconds);

#endif
