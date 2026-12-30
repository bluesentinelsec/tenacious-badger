/* Actions in one call: the input's productivity layer. Everything here is
 * written with the public functions of badger/input.h, as a game would
 * write it for itself. */
#include "badger/input.h"

#include "badger/assert.h"

/* The dead zone an analog key goes through on its way to an axis. */
#define TB_INPUT_QUICK_DEAD_ZONE 0.2f

/* The default context, made if the input has none, and added to every
 * player that lacks it. */
static tb_input_context tb_input_quick_context(tb_input *input)
{
    tb_input_context context = tb_input_find_context(input, TB_INPUT_DEFAULT_CONTEXT);

    if (context.id == 0)
    {
        context = tb_input_create_context(input, TB_INPUT_DEFAULT_CONTEXT);
    }
    for (size_t index = 0; index < tb_input_player_count(input); index++)
    {
        tb_input_player *const player = tb_input_player_at(input, index);

        if (!tb_input_has_context(player, context))
        {
            tb_input_add_context(player, context, 0);
        }
    }
    return context;
}

/* The action of a name and a type, made if the input has none. */
static tb_input_action tb_input_quick_action(tb_input *input, const char *name,
                                             tb_input_value_type type,
                                             tb_input_accumulation accumulation)
{
    TB_ASSERT(input != NULL && name != NULL);
    const tb_input_action found = tb_input_find_action(input, name);
    const tb_input_action_desc desc = {.name = name, .type = type, .accumulation = accumulation};

    if (found.id != 0)
    {
        TB_ASSERT_MSG(tb_input_action_type(input, found) == type,
                      "an action of the name with the type asked for");
        return found;
    }
    TB_ASSERT_MSG(tb_input_check_action(input, &desc) == NULL,
                  "a name an action can have: lowercase letters, digits and _");
    return tb_input_create_action(input, &desc);
}

/* Whether a context already maps a key to an action. */
static bool tb_input_quick_is_mapped(const tb_input *input, tb_input_context context,
                                     tb_input_action action, tb_input_key key)
{
    const size_t count = tb_input_context_mapping_count(input, context);

    for (size_t mapping = 0; mapping < count; mapping++)
    {
        tb_input_mapping_info info = TB_ZERO;

        tb_input_context_mapping_at(input, context, mapping, &info);
        if (info.action.id == action.id && info.key == key)
        {
            return true;
        }
    }
    return false;
}

/* Map keys to an action, each through the modifiers given, and an analog
 * key through a dead zone first. */
static void tb_input_quick_map(tb_input *input, tb_input_context context, tb_input_action action,
                               const tb_input_key *keys, size_t key_count, bool negate,
                               bool allow_analog)
{
    TB_ASSERT(keys != NULL || key_count == 0);
    for (size_t index = 0; index < key_count; index++)
    {
        const bool analog = tb_input_key_type(keys[index]) != TB_INPUT_VALUE_BOOL;
        tb_input_modifier modifiers[2] = TB_ZERO;
        size_t modifier_count = 0;

        TB_ASSERT_MSG(allow_analog || !analog, "a key that is down or up, for a bool action");
        if (tb_input_quick_is_mapped(input, context, action, keys[index]))
        {
            continue;
        }
        if (analog)
        {
            modifiers[modifier_count] =
                TB_LITERAL(tb_input_modifier){.type = TB_INPUT_MODIFIER_DEAD_ZONE,
                                              .dead_zone = TB_INPUT_DEAD_ZONE_AXIAL,
                                              .lower = TB_INPUT_QUICK_DEAD_ZONE};
            modifier_count++;
        }
        if (negate)
        {
            modifiers[modifier_count] = TB_LITERAL(tb_input_modifier){
                .type = TB_INPUT_MODIFIER_NEGATE, .axes = TB_INPUT_AXIS_X};
            modifier_count++;
        }
        const tb_input_mapping_desc desc = {.action = action,
                                            .key = keys[index],
                                            .modifiers = modifiers,
                                            .modifier_count = modifier_count};
        TB_ASSERT_MSG(tb_input_check_mapping(input, &desc) == NULL,
                      "a key an action can be mapped to");
        tb_input_context_map(input, context, &desc);
    }
}

tb_input_action tb_input_map_action(tb_input *input, const char *name, const tb_input_key *keys,
                                    size_t key_count)
{
    const tb_input_action action =
        tb_input_quick_action(input, name, TB_INPUT_VALUE_BOOL, TB_INPUT_ACCUMULATE_HIGHEST);
    const tb_input_context context = tb_input_quick_context(input);

    tb_input_quick_map(input, context, action, keys, key_count, false, false);
    return action;
}

tb_input_action tb_input_map_axis(tb_input *input, const char *name, const tb_input_key *negative,
                                  size_t negative_count, const tb_input_key *positive,
                                  size_t positive_count)
{
    const tb_input_action action =
        tb_input_quick_action(input, name, TB_INPUT_VALUE_AXIS1D, TB_INPUT_ACCUMULATE_CUMULATIVE);
    const tb_input_context context = tb_input_quick_context(input);

    tb_input_quick_map(input, context, action, negative, negative_count, true, true);
    tb_input_quick_map(input, context, action, positive, positive_count, false, true);
    return action;
}

/* A player's status of an action by its name. */
static void tb_input_quick_status(tb_input *input, size_t player, const char *name,
                                  tb_input_action_status *status)
{
    TB_ASSERT(input != NULL && name != NULL);
    const tb_input_action action = tb_input_find_action(input, name);

    TB_ASSERT_MSG(action.id != 0, "an action the input has, by its name");
    tb_input_get_action_status(tb_input_player_at(input, player), action, status);
}

bool tb_input_pressed(tb_input *input, size_t player, const char *name)
{
    tb_input_action_status status = TB_ZERO;

    tb_input_quick_status(input, player, name, &status);
    return (status.events & TB_INPUT_EVENT_STARTED) != 0;
}

bool tb_input_down(tb_input *input, size_t player, const char *name)
{
    tb_input_action_status status = TB_ZERO;

    tb_input_quick_status(input, player, name, &status);
    return status.state == TB_INPUT_STATE_TRIGGERED;
}

bool tb_input_released(tb_input *input, size_t player, const char *name)
{
    tb_input_action_status status = TB_ZERO;

    tb_input_quick_status(input, player, name, &status);
    return (status.events & (TB_INPUT_EVENT_COMPLETED | TB_INPUT_EVENT_CANCELED)) != 0;
}

tb_input_value tb_input_value_of(tb_input *input, size_t player, const char *name)
{
    tb_input_action_status status = TB_ZERO;

    tb_input_quick_status(input, player, name, &status);
    return status.value;
}
