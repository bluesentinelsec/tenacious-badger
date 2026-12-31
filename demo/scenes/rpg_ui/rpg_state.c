/* The game behind the RPG interface demo: see rpg_state.h. */
#include "rpg_state.h"

#include "badger/sort.h"
#include "badger/str.h"

#include <math.h>
#include <string.h>

#define RPG_COUNT_OF(array) (sizeof(array) / sizeof((array)[0]))

/* The items of the Lowmarsh, in the order a bag sorted by kind shows them. */
static const rpg_item_type rpg_items[] = {
    {"Reedcutter", RPG_KIND_WEAPON, RPG_COMMON, 6, 0, 0, 14, 2.0f, false,
     "A marsh knife, honed on river stone."},
    {"Heron Spear", RPG_KIND_WEAPON, RPG_RARE, 14, 1, 0, 120, 3.5f, false,
     "Long enough to fish with, and to keep wolves at its length."},
    {"Wicker Buckler", RPG_KIND_SHIELD, RPG_COMMON, 0, 4, 0, 10, 1.5f, false,
     "Woven tight and lacquered. Turns a claw, not an axe."},
    {"Lanternwarden's Guard", RPG_KIND_SHIELD, RPG_FABLED, 2, 12, 0, 480, 4.0f, false,
     "Its boss holds a light that never needs oil."},
    {"Felt Cap", RPG_KIND_HELM, RPG_COMMON, 0, 2, 0, 6, 0.4f, false,
     "Keeps the rain off, and little else."},
    {"Ferryman's Hood", RPG_KIND_HELM, RPG_FINE, 0, 5, 0, 60, 0.6f, false,
     "Oiled wool. The ferrymen swear by it."},
    {"Quilted Coat", RPG_KIND_ARMOR, RPG_COMMON, 0, 6, 0, 24, 3.0f, false,
     "Three layers of linen and one of luck."},
    {"Eelskin Hauberk", RPG_KIND_ARMOR, RPG_RARE, 0, 13, 0, 210, 5.0f, false,
     "Supple, dark, and slick in the rain."},
    {"Bog Boots", RPG_KIND_BOOTS, RPG_COMMON, 0, 3, 0, 12, 1.2f, false,
     "Tall enough for most of the marsh."},
    {"Mossgold Band", RPG_KIND_RING, RPG_FINE, 2, 2, 0, 95, 0.1f, false,
     "Green where it should be yellow. Warm to wear."},
    {"Sedge Tonic", RPG_KIND_POTION, RPG_COMMON, 0, 0, 30, 8, 0.3f, true,
     "Bitter. Mends 30 health."},
    {"Kingfisher Draught", RPG_KIND_POTION, RPG_RARE, 0, 0, 80, 45, 0.3f, true,
     "Bright blue, and gone in one swallow. Mends 80 health."},
    {"Flatbread", RPG_KIND_FOOD, RPG_COMMON, 0, 0, 10, 2, 0.2f, true,
     "Baked on a hearthstone. Mends 10 health."},
    {"Smoked Eel", RPG_KIND_FOOD, RPG_FINE, 0, 0, 20, 6, 0.4f, true,
     "Keeps a week. Mends 20 health."},
    {"Bulrush Fiber", RPG_KIND_MATERIAL, RPG_COMMON, 0, 0, 0, 1, 0.1f, true,
     "For rope, baskets and bowstrings."},
    {"Marsh Iron", RPG_KIND_MATERIAL, RPG_FINE, 0, 0, 0, 9, 1.0f, true,
     "Dug from the peat in red lumps."},
    {"Heron Feather", RPG_KIND_MATERIAL, RPG_FINE, 0, 0, 0, 5, 0.05f, true,
     "Grey, long, and straight as a rule."},
};

size_t rpg_item_count(void)
{
    return RPG_COUNT_OF(rpg_items);
}

const rpg_item_type *rpg_item(int32_t type)
{
    if (type < 0 || (size_t)type >= RPG_COUNT_OF(rpg_items))
    {
        return NULL;
    }
    return &rpg_items[type];
}

const char *rpg_kind_name(rpg_item_kind kind)
{
    static const char *const names[RPG_KIND_COUNT] = {
        "Weapon", "Shield", "Helm", "Armor", "Boots", "Ring", "Potion", "Food", "Material"};

    return kind < RPG_KIND_COUNT ? names[kind] : "";
}

const char *rpg_rarity_name(rpg_rarity rarity)
{
    static const char *const names[RPG_RARITY_COUNT] = {"Common", "Fine", "Rare", "Fabled"};

    return rarity < RPG_RARITY_COUNT ? names[rarity] : "";
}

const char *rpg_equip_name(rpg_equip_slot slot)
{
    static const char *const names[RPG_EQUIP_COUNT] = {"Weapon", "Shield", "Helm",
                                                       "Armor",  "Boots",  "Ring"};

    return slot < RPG_EQUIP_COUNT ? names[slot] : "";
}

rpg_equip_slot rpg_equip_slot_of(rpg_item_kind kind)
{
    switch (kind)
    {
    case RPG_KIND_WEAPON:
        return RPG_EQUIP_WEAPON;
    case RPG_KIND_SHIELD:
        return RPG_EQUIP_SHIELD;
    case RPG_KIND_HELM:
        return RPG_EQUIP_HELM;
    case RPG_KIND_ARMOR:
        return RPG_EQUIP_ARMOR;
    case RPG_KIND_BOOTS:
        return RPG_EQUIP_BOOTS;
    case RPG_KIND_RING:
        return RPG_EQUIP_RING;
    case RPG_KIND_POTION:
    case RPG_KIND_FOOD:
    case RPG_KIND_MATERIAL:
    case RPG_KIND_COUNT:
        break;
    }
    return RPG_EQUIP_COUNT;
}

bool rpg_filter_takes(rpg_filter filter, int32_t type)
{
    const rpg_item_type *const item = rpg_item(type);

    if (item == NULL)
    {
        return false;
    }
    switch (filter)
    {
    case RPG_FILTER_GEAR:
        return rpg_equip_slot_of(item->kind) != RPG_EQUIP_COUNT;
    case RPG_FILTER_SUPPLIES:
        return item->kind == RPG_KIND_POTION || item->kind == RPG_KIND_FOOD;
    case RPG_FILTER_MATERIALS:
        return item->kind == RPG_KIND_MATERIAL;
    case RPG_FILTER_ALL:
    case RPG_FILTER_COUNT:
        break;
    }
    return true;
}

/* ---------------------------------------------------------------------------
 * The bag, and what is worn.
 * ------------------------------------------------------------------------- */

static const rpg_stack rpg_nothing = {RPG_NO_ITEM, 0};

static bool rpg_slot_empty(const rpg_stack *stack)
{
    return stack->type == RPG_NO_ITEM || stack->count <= 0;
}

static int32_t rpg_stack_room(const rpg_stack *stack)
{
    const rpg_item_type *const item = rpg_item(stack->type);

    if (item == NULL || !item->stacks)
    {
        return 0;
    }
    return RPG_STACK_MOST - stack->count;
}

int32_t rpg_bag_add(rpg_state *state, int32_t type, int32_t count)
{
    const rpg_item_type *const item = rpg_item(type);

    if (item == NULL || count <= 0)
    {
        return count > 0 ? count : 0;
    }
    for (size_t slot = 0; slot < RPG_BAG_SLOTS && count > 0 && item->stacks; slot++)
    {
        rpg_stack *const stack = &state->bag[slot];
        if (!rpg_slot_empty(stack) && stack->type == type)
        {
            const int32_t room = rpg_stack_room(stack);
            const int32_t taken = count < room ? count : room;
            stack->count += taken;
            count -= taken;
        }
    }
    for (size_t slot = 0; slot < RPG_BAG_SLOTS && count > 0; slot++)
    {
        rpg_stack *const stack = &state->bag[slot];
        if (rpg_slot_empty(stack))
        {
            const int32_t most = item->stacks ? RPG_STACK_MOST : 1;
            const int32_t taken = count < most ? count : most;
            *stack = TB_LITERAL(rpg_stack){type, taken};
            count -= taken;
        }
    }
    state->items_version++;
    return count;
}

rpg_move rpg_bag_move(rpg_state *state, size_t from, size_t to)
{
    if (from >= RPG_BAG_SLOTS || to >= RPG_BAG_SLOTS || from == to ||
        rpg_slot_empty(&state->bag[from]))
    {
        return RPG_MOVE_NOTHING;
    }
    rpg_stack *const source = &state->bag[from];
    rpg_stack *const target = &state->bag[to];
    rpg_move result = RPG_MOVE_SWAPPED;

    if (rpg_slot_empty(target))
    {
        *target = *source;
        *source = rpg_nothing;
        result = RPG_MOVE_MOVED;
    }
    else if (target->type == source->type && rpg_stack_room(target) > 0)
    {
        const int32_t room = rpg_stack_room(target);
        const int32_t taken = source->count < room ? source->count : room;
        target->count += taken;
        source->count -= taken;
        result = source->count == 0 ? RPG_MOVE_STACKED : RPG_MOVE_PARTLY;
        if (source->count == 0)
        {
            *source = rpg_nothing;
        }
    }
    else
    {
        const rpg_stack held = *target;
        *target = *source;
        *source = held;
    }
    state->items_version++;
    return result;
}

/* Whether a stack is gear that is worn in a slot. */
static bool rpg_fits(const rpg_stack *stack, rpg_equip_slot slot)
{
    const rpg_item_type *const item = rpg_item(stack->type);

    return item != NULL && rpg_equip_slot_of(item->kind) == slot;
}

rpg_move rpg_equip(rpg_state *state, size_t bag_slot, rpg_equip_slot slot)
{
    if (bag_slot >= RPG_BAG_SLOTS || slot >= RPG_EQUIP_COUNT ||
        rpg_slot_empty(&state->bag[bag_slot]))
    {
        return RPG_MOVE_NOTHING;
    }
    if (!rpg_fits(&state->bag[bag_slot], slot))
    {
        return RPG_MOVE_REFUSED;
    }
    const rpg_stack worn = state->worn[slot];
    const rpg_move result = rpg_slot_empty(&worn) ? RPG_MOVE_MOVED : RPG_MOVE_SWAPPED;

    state->worn[slot] = state->bag[bag_slot];
    state->bag[bag_slot] = rpg_slot_empty(&worn) ? rpg_nothing : worn;
    state->items_version++;
    return result;
}

rpg_move rpg_unequip(rpg_state *state, rpg_equip_slot slot, size_t bag_slot)
{
    if (bag_slot >= RPG_BAG_SLOTS || slot >= RPG_EQUIP_COUNT || rpg_slot_empty(&state->worn[slot]))
    {
        return RPG_MOVE_NOTHING;
    }
    rpg_stack *const target = &state->bag[bag_slot];
    if (rpg_slot_empty(target))
    {
        *target = state->worn[slot];
        state->worn[slot] = rpg_nothing;
        state->items_version++;
        return RPG_MOVE_MOVED;
    }
    if (!rpg_fits(target, slot))
    {
        return RPG_MOVE_REFUSED;
    }
    const rpg_stack held = *target;
    *target = state->worn[slot];
    state->worn[slot] = held;
    state->items_version++;
    return RPG_MOVE_SWAPPED;
}

int32_t rpg_bag_use(rpg_state *state, size_t slot)
{
    if (slot >= RPG_BAG_SLOTS || rpg_slot_empty(&state->bag[slot]))
    {
        return 0;
    }
    rpg_stack *const stack = &state->bag[slot];
    const rpg_item_type *const item = rpg_item(stack->type);
    if (item == NULL || item->heals <= 0)
    {
        return 0;
    }
    const float before = state->health;
    state->health = fminf(state->health + (float)item->heals, state->health_most);
    stack->count--;
    if (stack->count == 0)
    {
        *stack = rpg_nothing;
    }
    state->items_version++;
    /* What it gave back, which is less than it holds for a hero nearly well;
     * never nothing, so that a use is told from a refusal. */
    const int32_t gave = (int32_t)lroundf(state->health - before);
    return gave > 0 ? gave : 1;
}

int32_t rpg_bag_drop(rpg_state *state, size_t slot)
{
    if (slot >= RPG_BAG_SLOTS || rpg_slot_empty(&state->bag[slot]))
    {
        return 0;
    }
    const int32_t count = state->bag[slot].count;
    state->bag[slot] = rpg_nothing;
    state->items_version++;
    return count;
}

/* The order of two stacks, by what the bag is sorted by; empty slots last,
 * and the catalog's order between equals, so that a sort is always the same. */
static int rpg_compare(const void *left, const void *right, void *context)
{
    const rpg_stack *const a = (const rpg_stack *)left;
    const rpg_stack *const b = (const rpg_stack *)right;
    const rpg_sort by = *(const rpg_sort *)context;
    const rpg_item_type *const first = rpg_item(a->type);
    const rpg_item_type *const second = rpg_item(b->type);
    int order = 0;

    if (first == NULL || second == NULL)
    {
        return (first == NULL) - (second == NULL);
    }
    switch (by)
    {
    case RPG_SORT_NAME:
        order = tb_str_compare(first->name, second->name);
        break;
    case RPG_SORT_VALUE:
        order = (second->value > first->value) - (second->value < first->value);
        break;
    case RPG_SORT_RARITY:
        order = (int)second->rarity - (int)first->rarity;
        break;
    case RPG_SORT_KIND:
    case RPG_SORT_COUNT:
        order = (int)first->kind - (int)second->kind;
        break;
    }
    if (order == 0)
    {
        order = (a->type > b->type) - (a->type < b->type);
    }
    return order != 0 ? order : b->count - a->count;
}

void rpg_bag_sort(rpg_state *state, rpg_sort by)
{
    int32_t totals[RPG_COUNT_OF(rpg_items)] = {0};
    size_t next = 0;

    /* Gather what stacks: sorting never leaves two half stacks of a type. */
    for (size_t slot = 0; slot < RPG_BAG_SLOTS; slot++)
    {
        rpg_stack *const stack = &state->bag[slot];
        const rpg_item_type *const item = rpg_item(stack->type);
        if (item != NULL && item->stacks && !rpg_slot_empty(stack))
        {
            totals[stack->type] += stack->count;
            *stack = rpg_nothing;
        }
        else if (rpg_slot_empty(stack))
        {
            *stack = rpg_nothing;
        }
    }
    for (size_t slot = 0; slot < RPG_BAG_SLOTS; slot++)
    {
        if (!rpg_slot_empty(&state->bag[slot]))
        {
            state->bag[next] = state->bag[slot];
            next++;
        }
    }
    for (size_t type = 0; type < RPG_COUNT_OF(rpg_items); type++)
    {
        while (totals[type] > 0 && next < RPG_BAG_SLOTS)
        {
            const int32_t taken = totals[type] < RPG_STACK_MOST ? totals[type] : RPG_STACK_MOST;
            state->bag[next] = TB_LITERAL(rpg_stack){(int32_t)type, taken};
            totals[type] -= taken;
            next++;
        }
    }
    for (size_t slot = next; slot < RPG_BAG_SLOTS; slot++)
    {
        state->bag[slot] = rpg_nothing;
    }
    tb_sort(state->bag, RPG_BAG_SLOTS, sizeof(state->bag[0]), rpg_compare, &by);
    state->items_version++;
}

int32_t rpg_attack(const rpg_state *state)
{
    int32_t total = 1;

    for (size_t slot = 0; slot < RPG_EQUIP_COUNT; slot++)
    {
        const rpg_item_type *const item = rpg_item(state->worn[slot].type);
        total += item != NULL ? item->attack : 0;
    }
    return total;
}

int32_t rpg_defense(const rpg_state *state)
{
    int32_t total = 0;

    for (size_t slot = 0; slot < RPG_EQUIP_COUNT; slot++)
    {
        const rpg_item_type *const item = rpg_item(state->worn[slot].type);
        total += item != NULL ? item->defense : 0;
    }
    return total;
}

float rpg_weight(const rpg_state *state)
{
    float total = 0.0f;

    for (size_t slot = 0; slot < RPG_BAG_SLOTS; slot++)
    {
        const rpg_item_type *const item = rpg_item(state->bag[slot].type);
        total += item != NULL ? item->weight * (float)state->bag[slot].count : 0.0f;
    }
    for (size_t slot = 0; slot < RPG_EQUIP_COUNT; slot++)
    {
        const rpg_item_type *const item = rpg_item(state->worn[slot].type);
        total += item != NULL ? item->weight : 0.0f;
    }
    return total;
}

/* ---------------------------------------------------------------------------
 * Abilities, skills, quests.
 * ------------------------------------------------------------------------- */

bool rpg_ability_use(rpg_state *state, size_t ability)
{
    if (ability >= RPG_ABILITIES)
    {
        return false;
    }
    rpg_ability *const used = &state->abilities[ability];
    if (used->remaining > 0.0f || state->stamina < used->stamina)
    {
        return false;
    }
    used->remaining = used->cooldown;
    state->stamina -= used->stamina;
    return true;
}

bool rpg_skill_available(const rpg_state *state, size_t skill)
{
    if (skill >= RPG_SKILLS)
    {
        return false;
    }
    const rpg_skill *const wanted = &state->skills[skill];
    const bool reached = wanted->needs < 0 || state->skills[(size_t)wanted->needs].learned;

    return !wanted->learned && reached && state->skill_points >= wanted->cost;
}

bool rpg_skill_learn(rpg_state *state, size_t skill)
{
    if (!rpg_skill_available(state, skill))
    {
        return false;
    }
    state->skills[skill].learned = true;
    state->skill_points -= state->skills[skill].cost;
    return true;
}

bool rpg_quest_finished(const rpg_state *state, size_t quest)
{
    return quest < RPG_QUESTS && state->quests[quest].done >= state->quests[quest].total;
}

bool rpg_quest_advance(rpg_state *state, size_t quest)
{
    if (quest >= RPG_QUESTS || rpg_quest_finished(state, quest))
    {
        return false;
    }
    state->quests[quest].done++;
    return rpg_quest_finished(state, quest);
}

/* ---------------------------------------------------------------------------
 * Saves.
 * ------------------------------------------------------------------------- */

void rpg_save_write(rpg_state *state, size_t slot)
{
    if (slot >= RPG_SAVES)
    {
        return;
    }
    rpg_save *const save = &state->saves[slot];
    *save = TB_LITERAL(rpg_save){.used = true,
                                 .level = state->level,
                                 .coins = state->coins,
                                 .minutes = state->minutes,
                                 .health = state->health,
                                 .skill_points = state->skill_points};
    memcpy(save->bag, state->bag, sizeof(save->bag));
    memcpy(save->worn, state->worn, sizeof(save->worn));
    for (size_t skill = 0; skill < RPG_SKILLS; skill++)
    {
        save->learned[skill] = state->skills[skill].learned;
    }
    for (size_t quest = 0; quest < RPG_QUESTS; quest++)
    {
        save->quest_done[quest] = state->quests[quest].done;
    }
}

bool rpg_save_read(rpg_state *state, size_t slot)
{
    if (slot >= RPG_SAVES || !state->saves[slot].used)
    {
        return false;
    }
    const rpg_save *const save = &state->saves[slot];
    state->level = save->level;
    state->coins = save->coins;
    state->minutes = save->minutes;
    state->health = save->health;
    state->skill_points = save->skill_points;
    memcpy(state->bag, save->bag, sizeof(state->bag));
    memcpy(state->worn, save->worn, sizeof(state->worn));
    for (size_t skill = 0; skill < RPG_SKILLS; skill++)
    {
        state->skills[skill].learned = save->learned[skill];
    }
    for (size_t quest = 0; quest < RPG_QUESTS; quest++)
    {
        state->quests[quest].done = save->quest_done[quest];
    }
    state->items_version++;
    return true;
}

void rpg_save_erase(rpg_state *state, size_t slot)
{
    if (slot < RPG_SAVES)
    {
        state->saves[slot] = TB_LITERAL(rpg_save){0};
    }
}

/* ---------------------------------------------------------------------------
 * A new game, and time.
 * ------------------------------------------------------------------------- */

rpg_settings rpg_settings_default(void)
{
    return TB_LITERAL(rpg_settings){.master_volume = 0.8f,
                                    .music_volume = 0.6f,
                                    .effects_volume = 0.9f,
                                    .subtitles = true,
                                    .fullscreen = true,
                                    .vsync = true,
                                    .quality = 2,
                                    .brightness = 0.5f,
                                    .sensitivity = 1.0f,
                                    .vibration = true};
}

void rpg_state_init(rpg_state *state)
{
    static const rpg_stack starting[] = {{0, 1},  {2, 1},  {4, 1},   {6, 1},  {8, 1},
                                         {10, 5}, {12, 8}, {14, 12}, {15, 3}, {1, 1},
                                         {9, 1},  {13, 2}, {16, 4},  {5, 1}};

    *state = TB_LITERAL(rpg_state){.health = 64.0f,
                                   .health_most = 100.0f,
                                   .stamina = 80.0f,
                                   .stamina_most = 100.0f,
                                   .level = 4,
                                   .coins = 137,
                                   .skill_points = 3,
                                   .minutes = 95.0f,
                                   .settings = rpg_settings_default()};
    for (size_t slot = 0; slot < RPG_BAG_SLOTS; slot++)
    {
        state->bag[slot] = rpg_nothing;
    }
    for (size_t slot = 0; slot < RPG_EQUIP_COUNT; slot++)
    {
        state->worn[slot] = rpg_nothing;
    }
    for (size_t index = 0; index < RPG_COUNT_OF(starting); index++)
    {
        state->bag[index] = starting[index];
    }
    state->abilities[0] = TB_LITERAL(rpg_ability){"Lunge", 3.0f, 0.0f, 15.0f};
    state->abilities[1] = TB_LITERAL(rpg_ability){"Ward", 8.0f, 0.0f, 25.0f};
    state->abilities[2] = TB_LITERAL(rpg_ability){"Heron Step", 5.0f, 0.0f, 20.0f};
    state->abilities[3] = TB_LITERAL(rpg_ability){"Lantern Flare", 20.0f, 0.0f, 40.0f};
    state->effects[0] = TB_LITERAL(rpg_effect){"Well Fed", 90.0f, 120.0f, false};
    state->effects[1] = TB_LITERAL(rpg_effect){"Damp", 25.0f, 60.0f, true};
    state->quests[0] =
        TB_LITERAL(rpg_quest){"The Ferry Bell",
                              "The bell at Lowmarsh Crossing has gone quiet, and no boat "
                              "will cross without it. The ferryman thinks herons took the "
                              "clapper.",
                              "Search heron nests",
                              1,
                              3,
                              true};
    state->quests[1] =
        TB_LITERAL(rpg_quest){"Red Lumps",
                              "The smith at Sedgewick pays well for marsh iron, and better "
                              "for word of where it lies.",
                              "Bring marsh iron to the smith",
                              3,
                              6,
                              true};
    state->quests[2] =
        TB_LITERAL(rpg_quest){"A Light for the Warden",
                              "The lantern on the long causeway is out. Whoever kept it has "
                              "not been seen since the flood.",
                              "Find the lanternwarden",
                              0,
                              1,
                              true};
    state->quests[3] =
        TB_LITERAL(rpg_quest){"Eels for Winter",
                              "Old Maren wants her smokehouse full before the frost.",
                              "Catch eels",
                              12,
                              12,
                              false};
    state->quests[4] =
        TB_LITERAL(rpg_quest){"The Reed Road",
                              "A path through the high reeds that only the cutters know.",
                              "Walk the reed road",
                              0,
                              4,
                              false};
    state->skills[0] = TB_LITERAL(rpg_skill){
        "Marsh Legs", "Move through shallow water unslowed.", 1, -1, 0.0f, 0.0f, true};
    state->skills[1] = TB_LITERAL(rpg_skill){
        "Reed Cutter", "Light blades strike a third faster.", 1, 0, -1.0f, 1.0f, true};
    state->skills[2] = TB_LITERAL(rpg_skill){"Heron's Patience",
                                             "Stand still to recover stamina twice as "
                                             "fast.",
                                             1,
                                             0,
                                             1.0f,
                                             1.0f,
                                             false};
    state->skills[3] =
        TB_LITERAL(rpg_skill){"Twin Cut", "Lunge strikes twice.", 2, 1, -1.5f, 2.0f, false};
    state->skills[4] = TB_LITERAL(rpg_skill){
        "Peat Smoke", "Leave a cloud that hides you for a moment.", 2, 1, -0.5f, 2.0f, false};
    state->skills[5] = TB_LITERAL(rpg_skill){
        "Long Reach", "Spears strike from a pace further.", 2, 2, 0.5f, 2.0f, false};
    state->skills[6] = TB_LITERAL(rpg_skill){
        "Still Water", "Ward reflects the first blow it stops.", 2, 2, 1.5f, 2.0f, false};
    state->skills[7] = TB_LITERAL(rpg_skill){
        "Stormwader", "Rain no longer dampens you.", 3, 4, -1.0f, 3.0f, false};
    state->skills[8] = TB_LITERAL(rpg_skill){
        "Lanternwarden", "Lantern Flare also mends those it lights.", 3, 6, 1.0f, 3.0f, false};
    rpg_save_write(state, 0);
    state->saves[0].minutes = 61.0f;
    state->saves[0].level = 3;
}

void rpg_state_tick(rpg_state *state, double seconds)
{
    const float step = (float)seconds;

    state->seconds += seconds;
    state->minutes += step / 60.0f;
    for (size_t ability = 0; ability < RPG_ABILITIES; ability++)
    {
        state->abilities[ability].remaining =
            fmaxf(state->abilities[ability].remaining - step, 0.0f);
    }
    for (size_t effect = 0; effect < RPG_EFFECTS; effect++)
    {
        state->effects[effect].remaining = fmaxf(state->effects[effect].remaining - step, 0.0f);
    }
    state->stamina = fminf(state->stamina + 6.0f * step, state->stamina_most);
    /* The hero walks a slow loop around the map. */
    state->heading = (float)fmod(state->seconds * 0.02, 1.0);
    state->map_x = 0.5f + 0.3f * sinf(state->heading * 6.2831853f);
    state->map_y = 0.5f - 0.3f * cosf(state->heading * 6.2831853f);
}
