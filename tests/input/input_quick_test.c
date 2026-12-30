/* An action mapped and read in two calls. The cases check that what the
 * two calls make is what the primitive layer would have made: an ordinary
 * action in an ordinary context, which every player has, which rebinds and
 * saves as any other, and which a key, a mouse button and a pad's button
 * all drive. */
#include "badger/input.h"

#include "badger/assert.h"
#include "badger/str.h"
#include "badger/stream.h"

#include "badger/test.h"

static const tb_input_value down = {1.0f, 0.0f, 0.0f};
static const tb_input_value up = {0.0f, 0.0f, 0.0f};
static const tb_input_device pad = TB_INPUT_DEVICE_GAMEPAD(0);

#define TICK (1.0 / 60.0)

/* The productivity target: a mapped action from a key and a pad in two
 * calls, one to map it and one to read it. */
TB_TEST(input_quick, an_action_is_mapped_in_one_call_and_read_in_another)
{
    static const tb_input_key keys[] = {TB_INPUT_KEY_SPACE, TB_INPUT_KEY_MOUSE_LEFT,
                                        TB_INPUT_KEY_GAMEPAD_FACE_SOUTH};
    tb_input *const input = tb_input_create(NULL);

    tb_input_map_action(input, "jump", keys, 3);
    tb_input_assign_device(input, pad, 0);

    tb_input_tick(input, TICK);
    TB_TEST_EXPECT(!tb_input_pressed(input, 0, "jump"));
    TB_TEST_EXPECT(!tb_input_down(input, 0, "jump"));

    /* The key: pressed for one tick, down while held, released for one. */
    tb_input_feed_key(input, TB_INPUT_DEVICE_KEYBOARD, TB_INPUT_KEY_SPACE, down);
    tb_input_tick(input, TICK);
    TB_TEST_EXPECT(tb_input_pressed(input, 0, "jump"));
    TB_TEST_EXPECT(tb_input_down(input, 0, "jump"));
    TB_TEST_EXPECT(!tb_input_released(input, 0, "jump"));
    TB_TEST_EXPECT_FLOAT(tb_input_value_of(input, 0, "jump").x, ==, 1.0f);
    tb_input_tick(input, TICK);
    TB_TEST_EXPECT(!tb_input_pressed(input, 0, "jump"));
    TB_TEST_EXPECT(tb_input_down(input, 0, "jump"));
    tb_input_feed_key(input, TB_INPUT_DEVICE_KEYBOARD, TB_INPUT_KEY_SPACE, up);
    tb_input_tick(input, TICK);
    TB_TEST_EXPECT(tb_input_released(input, 0, "jump"));
    TB_TEST_EXPECT(!tb_input_down(input, 0, "jump"));
    tb_input_tick(input, TICK);
    TB_TEST_EXPECT(!tb_input_released(input, 0, "jump"));

    /* The pad's button and the mouse's drive the same action. */
    tb_input_feed_key(input, pad, TB_INPUT_KEY_GAMEPAD_FACE_SOUTH, down);
    tb_input_tick(input, TICK);
    TB_TEST_EXPECT(tb_input_pressed(input, 0, "jump"));
    tb_input_feed_key(input, pad, TB_INPUT_KEY_GAMEPAD_FACE_SOUTH, up);
    tb_input_tick(input, TICK);
    tb_input_feed_key(input, TB_INPUT_DEVICE_MOUSE, TB_INPUT_KEY_MOUSE_LEFT, down);
    tb_input_tick(input, TICK);
    TB_TEST_EXPECT(tb_input_pressed(input, 0, "jump"));
    tb_input_destroy(input);
}

/* What it made is the primitive layer's: an action, a context of the
 * default name with a mapping a key, on every player; and asking again adds
 * only what is new. */
TB_TEST(input_quick, it_makes_ordinary_actions_in_a_context_every_player_has)
{
    static const tb_input_key keys[] = {TB_INPUT_KEY_SPACE, TB_INPUT_KEY_GAMEPAD_FACE_SOUTH};
    static const tb_input_key more[] = {TB_INPUT_KEY_SPACE, TB_INPUT_KEY_W};
    tb_input *const input = tb_input_create(TB_TEMPORARY(tb_input_options, .player_count = 2));
    const tb_input_action jump = tb_input_map_action(input, "jump", keys, 2);
    const tb_input_context context = tb_input_find_context(input, TB_INPUT_DEFAULT_CONTEXT);
    tb_input_mapping_info info = TB_ZERO;

    TB_TEST_EXPECT_UINT(jump.id, ==, tb_input_find_action(input, "jump").id);
    TB_TEST_EXPECT_INT(tb_input_action_type(input, jump), ==, TB_INPUT_VALUE_BOOL);
    TB_TEST_REQUIRE_UINT(context.id, !=, 0);
    TB_TEST_EXPECT_UINT(tb_input_context_count(input), ==, 1);
    TB_TEST_EXPECT_UINT(tb_input_context_mapping_count(input, context), ==, 2);
    tb_input_context_mapping_at(input, context, 1, &info);
    TB_TEST_EXPECT_UINT(info.action.id, ==, jump.id);
    TB_TEST_EXPECT_INT(info.key, ==, TB_INPUT_KEY_GAMEPAD_FACE_SOUTH);
    TB_TEST_EXPECT(tb_input_has_context(tb_input_player_at(input, 0), context));
    TB_TEST_EXPECT(tb_input_has_context(tb_input_player_at(input, 1), context));

    /* Again: the same action, and one mapping more, for the key that is new. */
    TB_TEST_EXPECT_UINT(tb_input_map_action(input, "jump", more, 2).id, ==, jump.id);
    TB_TEST_EXPECT_UINT(tb_input_action_count(input), ==, 1);
    TB_TEST_EXPECT_UINT(tb_input_context_mapping_count(input, context), ==, 3);
    /* An action with no keys yet is still an action, to bind later. */
    TB_TEST_EXPECT_UINT(tb_input_map_action(input, "dash", NULL, 0).id, !=, 0);
    TB_TEST_EXPECT_UINT(tb_input_context_mapping_count(input, context), ==, 3);

    /* Each player's own pad drives that player's action alone. */
    tb_input_assign_device(input, TB_INPUT_DEVICE_GAMEPAD(1), 1);
    tb_input_feed_key(input, TB_INPUT_DEVICE_GAMEPAD(1), TB_INPUT_KEY_GAMEPAD_FACE_SOUTH, down);
    tb_input_tick(input, TICK);
    TB_TEST_EXPECT(tb_input_pressed(input, 1, "jump"));
    TB_TEST_EXPECT(!tb_input_pressed(input, 0, "jump"));
    tb_input_destroy(input);
}

/* An axis from keys both ways and a stick: keys held both ways cancel, and
 * the stick's rest is nothing. */
TB_TEST(input_quick, an_axis_is_mapped_from_keys_both_ways_and_a_stick)
{
    static const tb_input_key left[] = {TB_INPUT_KEY_LEFT, TB_INPUT_KEY_A};
    static const tb_input_key right[] = {TB_INPUT_KEY_RIGHT, TB_INPUT_KEY_D,
                                         TB_INPUT_KEY_GAMEPAD_LEFT_STICK_X};
    tb_input *const input = tb_input_create(NULL);
    const tb_input_action move = tb_input_map_axis(input, "move", left, 2, right, 3);

    tb_input_assign_device(input, pad, 0);
    TB_TEST_EXPECT_INT(tb_input_action_type(input, move), ==, TB_INPUT_VALUE_AXIS1D);
    tb_input_feed_key(input, TB_INPUT_DEVICE_KEYBOARD, TB_INPUT_KEY_D, down);
    tb_input_tick(input, TICK);
    TB_TEST_EXPECT_FLOAT(tb_input_value_of(input, 0, "move").x, ==, 1.0f);
    tb_input_feed_key(input, TB_INPUT_DEVICE_KEYBOARD, TB_INPUT_KEY_LEFT, down);
    tb_input_tick(input, TICK);
    TB_TEST_EXPECT_FLOAT(tb_input_value_of(input, 0, "move").x, ==, 0.0f);
    tb_input_feed_key(input, TB_INPUT_DEVICE_KEYBOARD, TB_INPUT_KEY_D, up);
    tb_input_tick(input, TICK);
    TB_TEST_EXPECT_FLOAT(tb_input_value_of(input, 0, "move").x, ==, -1.0f);
    tb_input_feed_key(input, TB_INPUT_DEVICE_KEYBOARD, TB_INPUT_KEY_LEFT, up);

    /* The stick: nothing inside its dead zone, the rest scaled over it. */
    tb_input_feed_key(input, pad, TB_INPUT_KEY_GAMEPAD_LEFT_STICK_X,
                      TB_LITERAL(tb_input_value){0.1f, 0, 0});
    tb_input_tick(input, TICK);
    TB_TEST_EXPECT_FLOAT(tb_input_value_of(input, 0, "move").x, ==, 0.0f);
    tb_input_feed_key(input, pad, TB_INPUT_KEY_GAMEPAD_LEFT_STICK_X,
                      TB_LITERAL(tb_input_value){0.6f, 0, 0});
    tb_input_tick(input, TICK);
    TB_TEST_EXPECT_FLOAT_NEAR(tb_input_value_of(input, 0, "move").x, 0.5f, 1e-5f);
    tb_input_feed_key(input, pad, TB_INPUT_KEY_GAMEPAD_LEFT_STICK_X,
                      TB_LITERAL(tb_input_value){-1.0f, 0, 0});
    tb_input_tick(input, TICK);
    TB_TEST_EXPECT_FLOAT_NEAR(tb_input_value_of(input, 0, "move").x, -1.0f, 1e-5f);
    tb_input_destroy(input);
}

/* The primitive layer is still under it: a mapping made this way rebinds
 * for a player, and the definitions save and load as any others. */
TB_TEST(input_quick, what_it_makes_rebinds_and_saves_as_any_other)
{
    static const tb_input_key keys[] = {TB_INPUT_KEY_SPACE};
    tb_input *const input = tb_input_create(NULL);
    tb_input_player *const player = tb_input_player_at(input, 0);
    tb_stream stream = {0};
    size_t length = 0;

    tb_input_map_action(input, "jump", keys, 1);
    const tb_input_context context = tb_input_find_context(input, TB_INPUT_DEFAULT_CONTEXT);
    tb_input_rebind(player, context, 0, TB_INPUT_KEY_W);
    TB_TEST_EXPECT(tb_input_is_rebound(player, context, 0));
    tb_input_feed_key(input, TB_INPUT_DEVICE_KEYBOARD, TB_INPUT_KEY_SPACE, down);
    tb_input_tick(input, TICK);
    TB_TEST_EXPECT(!tb_input_down(input, 0, "jump"));
    tb_input_feed_key(input, TB_INPUT_DEVICE_KEYBOARD, TB_INPUT_KEY_W, down);
    tb_input_tick(input, TICK);
    TB_TEST_EXPECT(tb_input_pressed(input, 0, "jump"));

    tb_stream_open_buffer(NULL, &stream);
    TB_TEST_REQUIRE_UINT(tb_input_save(input, &stream, NULL), ==, TB_INPUT_FILE_OK);
    const char *const text = (const char *)tb_stream_buffer_bytes(&stream, &length);
    tb_input *const loaded = tb_input_create(NULL);
    TB_TEST_REQUIRE_UINT(tb_input_load(loaded, text, length, "saved", NULL), ==, TB_INPUT_FILE_OK);
    TB_TEST_EXPECT_UINT(tb_input_find_action(loaded, "jump").id, !=, 0);
    TB_TEST_EXPECT_UINT(tb_input_find_context(loaded, TB_INPUT_DEFAULT_CONTEXT).id, !=, 0);
    /* The same definitions: the two inputs' keys mean the same, the
     * player's rebind apart. */
    tb_input_reset_bindings(player);
    TB_TEST_EXPECT_HEX(tb_input_fingerprint(loaded), ==, tb_input_fingerprint(input));
    (void)tb_stream_close(&stream);
    tb_input_destroy(loaded);
    tb_input_destroy(input);
}

static void read_an_action_that_is_not_there(void *context)
{
    tb_input *const input = (tb_input *)context;

    (void)tb_input_pressed(input, 0, "jmup");
}

static void map_an_axis_as_a_bool(void *context)
{
    static const tb_input_key keys[] = {TB_INPUT_KEY_SPACE};
    tb_input *const input = (tb_input *)context;

    (void)tb_input_map_action(input, "move", keys, 1);
}

static void map_a_stick_to_a_bool(void *context)
{
    static const tb_input_key keys[] = {TB_INPUT_KEY_GAMEPAD_LEFT_STICK_X};
    tb_input *const input = (tb_input *)context;

    (void)tb_input_map_action(input, "fire", keys, 1);
}

/* A misspelt name never fires, so it is caught where it is read; so is an
 * action asked for as another type than it has. */
TB_TEST(input_quick, a_name_the_input_does_not_have_is_a_contract_violation)
{
    if (!tb_assert_library_enabled())
    {
        TB_TEST_SKIP("assertions disabled");
    }
    tb_input *const input = tb_input_create(NULL);

    (void)tb_input_map_axis(input, "move", NULL, 0, NULL, 0);
    TB_TEST_EXPECT_TRAP(read_an_action_that_is_not_there, input, "an action the input has");
    TB_TEST_EXPECT_TRAP(map_an_axis_as_a_bool, input, "the type asked for");
    TB_TEST_EXPECT_TRAP(map_a_stick_to_a_bool, input, "down or up");
    tb_input_destroy(input);
}
