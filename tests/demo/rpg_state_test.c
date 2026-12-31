/* The RPG interface demo's game, without its interface: a bag whose items
 * stack, move, sort and are filtered; gear worn only where it fits;
 * supplies used up; abilities that cool down; skills learned in order;
 * quests; settings; and saves that bring a game back. */
#include "rpg_state.h"

#include "badger/language.h"
#include "badger/test.h"

/* The items the cases name, as the game names them. */
enum
{
    ITEM_REEDCUTTER = RPG_ITEM_REEDCUTTER,
    ITEM_SPEAR = RPG_ITEM_SPEAR,
    ITEM_BUCKLER = RPG_ITEM_BUCKLER,
    ITEM_CAP = RPG_ITEM_CAP,
    ITEM_TONIC = RPG_ITEM_TONIC,
    ITEM_BREAD = RPG_ITEM_FLATBREAD,
    ITEM_FIBER = RPG_ITEM_FIBER,
    ITEM_IRON = RPG_ITEM_IRON
};

/* A game with an empty bag and nothing worn. */
static void open_empty(rpg_state *state)
{
    rpg_state_init(state);
    for (size_t slot = 0; slot < RPG_BAG_SLOTS; slot++)
    {
        (void)rpg_bag_drop(state, slot);
    }
}

static size_t slot_of(const rpg_state *state, int32_t type)
{
    for (size_t slot = 0; slot < RPG_BAG_SLOTS; slot++)
    {
        if (state->bag[slot].type == type)
        {
            return slot;
        }
    }
    TB_TEST_REQUIRE(false);
    return 0;
}

/* The catalog names what the cases rely on, and a new game has things to
 * show on every screen. */
TB_TEST(rpg_state, a_new_game_has_something_for_every_screen)
{
    static rpg_state state;

    rpg_state_init(&state);
    TB_TEST_EXPECT_STRING(rpg_item(ITEM_REEDCUTTER)->name, ==, "Reedcutter");
    TB_TEST_EXPECT_STRING(rpg_item(ITEM_TONIC)->name, ==, "Sedge Tonic");
    TB_TEST_EXPECT_STRING(rpg_item(ITEM_IRON)->name, ==, "Marsh Iron");
    TB_TEST_EXPECT(rpg_item(RPG_NO_ITEM) == NULL);
    TB_TEST_EXPECT(rpg_item((int32_t)rpg_item_count()) == NULL);
    TB_TEST_EXPECT_STRING(rpg_kind_name(RPG_KIND_POTION), ==, "Potion");
    TB_TEST_EXPECT_STRING(rpg_rarity_name(RPG_FABLED), ==, "Fabled");
    TB_TEST_EXPECT_STRING(rpg_equip_name(RPG_EQUIP_RING), ==, "Ring");
    TB_TEST_EXPECT(state.health > 0.0f && state.health < state.health_most);
    TB_TEST_EXPECT(state.skill_points > 0);
    TB_TEST_EXPECT(state.saves[0].used);
    TB_TEST_EXPECT(!state.saves[1].used);
    TB_TEST_EXPECT(state.quests[0].tracked);
    TB_TEST_EXPECT(state.skills[0].learned);
    TB_TEST_EXPECT(state.bag[0].type != RPG_NO_ITEM);
}

/* Items of a type that stacks are added to its stacks first, twenty to a
 * slot; gear takes a slot each; and what does not fit is given back. */
TB_TEST(rpg_state, items_added_stack_up_to_a_slot_s_most)
{
    static rpg_state state;

    open_empty(&state);
    const uint32_t before = state.items_version;
    TB_TEST_EXPECT_INT(rpg_bag_add(&state, ITEM_TONIC, 15), ==, 0);
    TB_TEST_EXPECT_INT(rpg_bag_add(&state, ITEM_TONIC, 10), ==, 0);
    TB_TEST_EXPECT_INT(state.bag[0].count, ==, RPG_STACK_MOST);
    TB_TEST_EXPECT_INT(state.bag[1].count, ==, 5);
    TB_TEST_EXPECT(state.items_version != before);
    TB_TEST_EXPECT_INT(rpg_bag_add(&state, ITEM_REEDCUTTER, 2), ==, 0);
    TB_TEST_EXPECT_INT(state.bag[2].count, ==, 1);
    TB_TEST_EXPECT_INT(state.bag[3].count, ==, 1);
    /* A full bag gives back what it cannot hold. */
    TB_TEST_EXPECT_INT(rpg_bag_add(&state, ITEM_CAP, RPG_BAG_SLOTS), ==, 4);
    TB_TEST_EXPECT_INT(rpg_bag_add(&state, RPG_NO_ITEM, 3), ==, 3);
    TB_TEST_EXPECT_INT(rpg_bag_add(&state, ITEM_CAP, 0), ==, 0);
}

/* A stack moves into an empty slot, onto a stack of its type as far as it
 * fits, or changes places with what is there. */
TB_TEST(rpg_state, a_stack_moves_stacks_or_swaps)
{
    static rpg_state state;

    open_empty(&state);
    (void)rpg_bag_add(&state, ITEM_TONIC, 12);
    (void)rpg_bag_add(&state, ITEM_REEDCUTTER, 1);
    TB_TEST_EXPECT(rpg_bag_move(&state, 0, 5) == RPG_MOVE_MOVED);
    TB_TEST_EXPECT_INT(state.bag[0].type, ==, RPG_NO_ITEM);
    TB_TEST_EXPECT_INT(state.bag[5].count, ==, 12);
    TB_TEST_EXPECT(rpg_bag_move(&state, 5, 1) == RPG_MOVE_SWAPPED);
    TB_TEST_EXPECT_INT(state.bag[1].type, ==, ITEM_TONIC);
    TB_TEST_EXPECT_INT(state.bag[5].type, ==, ITEM_REEDCUTTER);

    state.bag[2] = TB_LITERAL(rpg_stack){ITEM_TONIC, 6};
    TB_TEST_EXPECT(rpg_bag_move(&state, 2, 1) == RPG_MOVE_STACKED);
    TB_TEST_EXPECT_INT(state.bag[1].count, ==, 18);
    TB_TEST_EXPECT_INT(state.bag[2].type, ==, RPG_NO_ITEM);
    state.bag[2] = TB_LITERAL(rpg_stack){ITEM_TONIC, 6};
    TB_TEST_EXPECT(rpg_bag_move(&state, 2, 1) == RPG_MOVE_PARTLY);
    TB_TEST_EXPECT_INT(state.bag[1].count, ==, RPG_STACK_MOST);
    TB_TEST_EXPECT_INT(state.bag[2].count, ==, 4);
    /* A full stack and another of its type change places. */
    TB_TEST_EXPECT(rpg_bag_move(&state, 2, 1) == RPG_MOVE_SWAPPED);

    const uint32_t version = state.items_version;
    TB_TEST_EXPECT(rpg_bag_move(&state, 3, 4) == RPG_MOVE_NOTHING);
    TB_TEST_EXPECT(rpg_bag_move(&state, 1, 1) == RPG_MOVE_NOTHING);
    TB_TEST_EXPECT(rpg_bag_move(&state, 1, RPG_BAG_SLOTS) == RPG_MOVE_NOTHING);
    TB_TEST_EXPECT_UINT(state.items_version, ==, version);
}

/* Gear is worn only in the slot it fits, what was worn comes back to the
 * bag, and what is worn counts toward attack and defense. */
TB_TEST(rpg_state, gear_is_worn_only_where_it_fits)
{
    static rpg_state state;

    open_empty(&state);
    (void)rpg_bag_add(&state, ITEM_REEDCUTTER, 1);
    (void)rpg_bag_add(&state, ITEM_SPEAR, 1);
    (void)rpg_bag_add(&state, ITEM_TONIC, 3);
    (void)rpg_bag_add(&state, ITEM_BUCKLER, 1);
    const int32_t bare = rpg_attack(&state);
    TB_TEST_EXPECT_INT(rpg_defense(&state), ==, 0);

    TB_TEST_EXPECT(rpg_equip(&state, 0, RPG_EQUIP_HELM) == RPG_MOVE_REFUSED);
    TB_TEST_EXPECT(rpg_equip(&state, 2, RPG_EQUIP_WEAPON) == RPG_MOVE_REFUSED);
    TB_TEST_EXPECT_INT(state.worn[RPG_EQUIP_WEAPON].type, ==, RPG_NO_ITEM);
    TB_TEST_EXPECT(rpg_equip(&state, 0, RPG_EQUIP_WEAPON) == RPG_MOVE_MOVED);
    TB_TEST_EXPECT_INT(state.bag[0].type, ==, RPG_NO_ITEM);
    TB_TEST_EXPECT_INT(rpg_attack(&state), ==, bare + rpg_item(ITEM_REEDCUTTER)->attack);
    TB_TEST_EXPECT(rpg_equip(&state, 1, RPG_EQUIP_WEAPON) == RPG_MOVE_SWAPPED);
    TB_TEST_EXPECT_INT(state.bag[1].type, ==, ITEM_REEDCUTTER);
    TB_TEST_EXPECT_INT(state.worn[RPG_EQUIP_WEAPON].type, ==, ITEM_SPEAR);
    TB_TEST_EXPECT(rpg_equip(&state, 3, RPG_EQUIP_SHIELD) == RPG_MOVE_MOVED);
    TB_TEST_EXPECT_INT(rpg_defense(&state), ==,
                       rpg_item(ITEM_SPEAR)->defense + rpg_item(ITEM_BUCKLER)->defense);
    TB_TEST_EXPECT(rpg_weight(&state) > rpg_item(ITEM_SPEAR)->weight);
    TB_TEST_EXPECT(rpg_equip(&state, 9, RPG_EQUIP_WEAPON) == RPG_MOVE_NOTHING);

    /* Taken off into an empty slot, in exchange for gear that fits, and
     * never onto anything else. */
    TB_TEST_EXPECT(rpg_unequip(&state, RPG_EQUIP_WEAPON, 2) == RPG_MOVE_REFUSED);
    TB_TEST_EXPECT(rpg_unequip(&state, RPG_EQUIP_WEAPON, 1) == RPG_MOVE_SWAPPED);
    TB_TEST_EXPECT_INT(state.worn[RPG_EQUIP_WEAPON].type, ==, ITEM_REEDCUTTER);
    TB_TEST_EXPECT(rpg_unequip(&state, RPG_EQUIP_WEAPON, 9) == RPG_MOVE_MOVED);
    TB_TEST_EXPECT_INT(state.bag[9].type, ==, ITEM_REEDCUTTER);
    TB_TEST_EXPECT(rpg_unequip(&state, RPG_EQUIP_WEAPON, 10) == RPG_MOVE_NOTHING);
    TB_TEST_EXPECT(rpg_equip_slot_of(RPG_KIND_FOOD) == RPG_EQUIP_COUNT);
}

/* A supply used gives health back, up to the most, and one of it is gone;
 * what is no supply is not used. */
TB_TEST(rpg_state, a_supply_used_mends_and_is_used_up)
{
    static rpg_state state;

    open_empty(&state);
    (void)rpg_bag_add(&state, ITEM_TONIC, 2);
    (void)rpg_bag_add(&state, ITEM_REEDCUTTER, 1);
    state.health = 50.0f;
    TB_TEST_EXPECT_INT(rpg_bag_use(&state, 0), ==, 30);
    TB_TEST_EXPECT_FLOAT_NEAR(state.health, 80.0f, 1e-4);
    TB_TEST_EXPECT_INT(state.bag[0].count, ==, 1);
    TB_TEST_EXPECT_INT(rpg_bag_use(&state, 0), ==, 20);
    TB_TEST_EXPECT_FLOAT_NEAR(state.health, state.health_most, 1e-4);
    TB_TEST_EXPECT_INT(state.bag[0].type, ==, RPG_NO_ITEM);
    TB_TEST_EXPECT_INT(rpg_bag_use(&state, 0), ==, 0);
    TB_TEST_EXPECT_INT(rpg_bag_use(&state, 1), ==, 0);
    TB_TEST_EXPECT_INT(rpg_bag_drop(&state, 1), ==, 1);
    TB_TEST_EXPECT_INT(rpg_bag_drop(&state, 1), ==, 0);
}

/* Sorting gathers the stacks of a type, puts the empty slots last, and
 * orders the rest by what was asked; a filter lets through its kinds. */
TB_TEST(rpg_state, the_bag_sorts_and_filters)
{
    static rpg_state state;

    open_empty(&state);
    state.bag[7] = TB_LITERAL(rpg_stack){ITEM_FIBER, 15};
    state.bag[3] = TB_LITERAL(rpg_stack){ITEM_SPEAR, 1};
    state.bag[20] = TB_LITERAL(rpg_stack){ITEM_FIBER, 15};
    state.bag[12] = TB_LITERAL(rpg_stack){ITEM_BREAD, 4};
    state.bag[1] = TB_LITERAL(rpg_stack){ITEM_CAP, 1};

    rpg_bag_sort(&state, RPG_SORT_KIND);
    TB_TEST_EXPECT_INT(state.bag[0].type, ==, ITEM_SPEAR);
    TB_TEST_EXPECT_INT(state.bag[1].type, ==, ITEM_CAP);
    TB_TEST_EXPECT_INT(state.bag[2].type, ==, ITEM_BREAD);
    TB_TEST_EXPECT_INT(state.bag[3].type, ==, ITEM_FIBER);
    TB_TEST_EXPECT_INT(state.bag[3].count, ==, RPG_STACK_MOST);
    TB_TEST_EXPECT_INT(state.bag[4].type, ==, ITEM_FIBER);
    TB_TEST_EXPECT_INT(state.bag[4].count, ==, 10);
    TB_TEST_EXPECT_INT(state.bag[5].type, ==, RPG_NO_ITEM);

    rpg_bag_sort(&state, RPG_SORT_NAME);
    TB_TEST_EXPECT_INT(state.bag[0].type, ==, ITEM_FIBER);
    TB_TEST_EXPECT_INT(state.bag[2].type, ==, ITEM_CAP);
    TB_TEST_EXPECT_INT(state.bag[3].type, ==, ITEM_BREAD);
    TB_TEST_EXPECT_INT(state.bag[4].type, ==, ITEM_SPEAR);
    rpg_bag_sort(&state, RPG_SORT_VALUE);
    TB_TEST_EXPECT_INT(state.bag[0].type, ==, ITEM_SPEAR);
    TB_TEST_EXPECT_INT(state.bag[4].type, ==, ITEM_FIBER);
    rpg_bag_sort(&state, RPG_SORT_RARITY);
    TB_TEST_EXPECT_INT(state.bag[0].type, ==, ITEM_SPEAR);
    TB_TEST_EXPECT_INT(state.bag[5].type, ==, RPG_NO_ITEM);

    TB_TEST_EXPECT(rpg_filter_takes(RPG_FILTER_ALL, ITEM_FIBER));
    TB_TEST_EXPECT(rpg_filter_takes(RPG_FILTER_GEAR, ITEM_CAP));
    TB_TEST_EXPECT(!rpg_filter_takes(RPG_FILTER_GEAR, ITEM_BREAD));
    TB_TEST_EXPECT(rpg_filter_takes(RPG_FILTER_SUPPLIES, ITEM_BREAD));
    TB_TEST_EXPECT(!rpg_filter_takes(RPG_FILTER_SUPPLIES, ITEM_FIBER));
    TB_TEST_EXPECT(rpg_filter_takes(RPG_FILTER_MATERIALS, ITEM_FIBER));
    TB_TEST_EXPECT(!rpg_filter_takes(RPG_FILTER_ALL, RPG_NO_ITEM));
}

/* An ability used costs stamina and cools down; time brings both back. */
TB_TEST(rpg_state, an_ability_cools_down_and_stamina_returns)
{
    static rpg_state state;

    rpg_state_init(&state);
    state.stamina = 30.0f;
    TB_TEST_EXPECT(rpg_ability_use(&state, 0));
    TB_TEST_EXPECT_FLOAT_NEAR(state.stamina, 15.0f, 1e-4);
    TB_TEST_EXPECT_FLOAT_NEAR(state.abilities[0].remaining, state.abilities[0].cooldown, 1e-4);
    TB_TEST_EXPECT(!rpg_ability_use(&state, 0));
    /* Not enough stamina for the next. */
    TB_TEST_EXPECT(!rpg_ability_use(&state, 1));
    TB_TEST_EXPECT(!rpg_ability_use(&state, RPG_ABILITIES));

    const float effect = state.effects[1].remaining;
    rpg_state_tick(&state, 1.0);
    TB_TEST_EXPECT_FLOAT_NEAR(state.abilities[0].remaining, state.abilities[0].cooldown - 1.0f,
                              1e-4);
    TB_TEST_EXPECT(state.stamina > 15.0f);
    TB_TEST_EXPECT_FLOAT_NEAR(state.effects[1].remaining, effect - 1.0f, 1e-4);
    rpg_state_tick(&state, 600.0);
    TB_TEST_EXPECT_FLOAT_NEAR(state.abilities[0].remaining, 0.0f, 1e-6);
    TB_TEST_EXPECT_FLOAT_NEAR(state.stamina, state.stamina_most, 1e-4);
    TB_TEST_EXPECT_FLOAT_NEAR(state.effects[1].remaining, 0.0f, 1e-6);
    TB_TEST_EXPECT(state.map_x >= 0.0f && state.map_x <= 1.0f);
    TB_TEST_EXPECT(rpg_ability_use(&state, 0));
}

/* A skill is learned once the one before it is, for the points it costs. */
TB_TEST(rpg_state, a_skill_is_learned_after_the_one_it_requires)
{
    static rpg_state state;

    rpg_state_init(&state);
    state.skill_points = 3;
    TB_TEST_EXPECT(!rpg_skill_available(&state, 0));
    TB_TEST_EXPECT(!rpg_skill_available(&state, 5));
    TB_TEST_EXPECT(!rpg_skill_learn(&state, 5));
    TB_TEST_EXPECT(rpg_skill_learn(&state, 2));
    TB_TEST_EXPECT_INT(state.skill_points, ==, 2);
    TB_TEST_EXPECT(rpg_skill_learn(&state, 5));
    TB_TEST_EXPECT_INT(state.skill_points, ==, 0);
    /* Reached, and no points left. */
    TB_TEST_EXPECT(!rpg_skill_learn(&state, 6));
    TB_TEST_EXPECT(!rpg_skill_available(&state, RPG_SKILLS));
}

/* A quest advances to its total and no further. */
TB_TEST(rpg_state, a_quest_advances_until_it_is_finished)
{
    static rpg_state state;

    rpg_state_init(&state);
    TB_TEST_EXPECT(!rpg_quest_finished(&state, 0));
    TB_TEST_EXPECT(!rpg_quest_advance(&state, 0));
    TB_TEST_EXPECT(rpg_quest_advance(&state, 0));
    TB_TEST_EXPECT(rpg_quest_finished(&state, 0));
    TB_TEST_EXPECT(!rpg_quest_advance(&state, 0));
    TB_TEST_EXPECT_INT(state.quests[0].done, ==, state.quests[0].total);
    TB_TEST_EXPECT(rpg_quest_finished(&state, 3));
    TB_TEST_EXPECT(!rpg_quest_advance(&state, RPG_QUESTS));
}

/* A game saved comes back as it was; an empty slot brings nothing back. */
TB_TEST(rpg_state, a_saved_game_comes_back_as_it_was)
{
    static rpg_state state;

    rpg_state_init(&state);
    const size_t tonic = slot_of(&state, ITEM_TONIC);
    const int32_t tonics = state.bag[tonic].count;
    rpg_save_write(&state, 2);
    TB_TEST_EXPECT(state.saves[2].used);

    (void)rpg_bag_use(&state, tonic);
    (void)rpg_equip(&state, slot_of(&state, ITEM_REEDCUTTER), RPG_EQUIP_WEAPON);
    (void)rpg_skill_learn(&state, 2);
    (void)rpg_quest_advance(&state, 0);
    state.coins = 0;
    TB_TEST_EXPECT(!rpg_save_read(&state, 1));
    TB_TEST_EXPECT_INT(state.coins, ==, 0);

    TB_TEST_EXPECT(rpg_save_read(&state, 2));
    TB_TEST_EXPECT_INT(state.coins, ==, 137);
    TB_TEST_EXPECT_INT(state.bag[tonic].count, ==, tonics);
    TB_TEST_EXPECT_INT(state.worn[RPG_EQUIP_WEAPON].type, ==, RPG_NO_ITEM);
    TB_TEST_EXPECT(!state.skills[2].learned);
    TB_TEST_EXPECT_INT(state.quests[0].done, ==, 1);
    rpg_save_erase(&state, 2);
    TB_TEST_EXPECT(!state.saves[2].used);
    TB_TEST_EXPECT(!rpg_save_read(&state, 2));
    TB_TEST_EXPECT(!rpg_save_read(&state, RPG_SAVES));

    /* Settings are the player's, not a save's: a new game has the defaults. */
    const rpg_settings defaults = rpg_settings_default();
    TB_TEST_EXPECT_FLOAT_NEAR(state.settings.master_volume, defaults.master_volume, 1e-6);
    TB_TEST_EXPECT_INT(state.settings.quality, ==, defaults.quality);
    TB_TEST_EXPECT(state.settings.subtitles == defaults.subtitles);
}
