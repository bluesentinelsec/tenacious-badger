/* The allocator an input is made with (tb_input_options::allocator):
 * everything the input allocates for itself comes from it and goes back to
 * it, and the heap gives only what the header says is not from it. */
#include "badger/input.h"
#include "badger/memory.h"
#include "badger/str.h"
#include "badger/stream.h"

#include "badger/test.h"
#include "counting_allocator.h"

#include <stddef.h>

/* Actions, enough that the input's arrays grow more than once. */
#define ACTIONS 40

static const tb_input_value down = {1.0f, 0.0f, 0.0f};
static const tb_input_value up = {0.0f, 0.0f, 0.0f};

static void count_event(void *user, const tb_input_action_event *event)
{
    size_t *const count = user;

    (void)event;
    (*count)++;
}

/* A game's input, made in code: actions with rules of their own, two
 * contexts of mappings with rules, and two players who add them, bind
 * callbacks and rebind. */
static void define(tb_input *input, size_t *events)
{
    const tb_input_trigger held = {.type = TB_INPUT_TRIGGER_HOLD, .seconds = 0.2};
    const tb_input_trigger pressed = {.type = TB_INPUT_TRIGGER_PRESSED};
    char name[16] = "action00";
    tb_input_action jump = {0};

    const tb_input_context gameplay = tb_input_create_context(input, "gameplay");
    const tb_input_context menus = tb_input_create_context(input, "menus");
    for (size_t index = 0; index < ACTIONS; index++)
    {
        name[6] = (char)('0' + index / 10);
        name[7] = (char)('0' + index % 10);
        const tb_input_action action =
            tb_input_create_action(input, &(tb_input_action_desc){.name = name,
                                                                  .type = TB_INPUT_VALUE_BOOL,
                                                                  .triggers = &pressed,
                                                                  .trigger_count = 1});
        tb_input_context_map(input, index % 2 == 0 ? gameplay : menus,
                             &(tb_input_mapping_desc){.action = action,
                                                      .key = TB_INPUT_KEY_SPACE,
                                                      .triggers = &held,
                                                      .trigger_count = 1});
        jump = index == 0 ? action : jump;
    }
    tb_input_context_set_action_rules(
        input, gameplay,
        &(tb_input_action_rules_desc){.action = jump, .triggers = &held, .trigger_count = 1});
    for (size_t index = 0; index < tb_input_player_count(input); index++)
    {
        tb_input_player *const player = tb_input_player_at(input, index);
        tb_input_add_context(player, gameplay, 0);
        tb_input_add_context(player, menus, 1);
        (void)tb_input_bind(player, jump, TB_INPUT_EVENT_STARTED, count_event, events);
        (void)tb_input_bind(player, jump, TB_INPUT_EVENT_TRIGGERED, count_event, events);
        tb_input_rebind(player, gameplay, 0, TB_INPUT_KEY_F);
        tb_input_rebind(player, menus, 0, TB_INPUT_KEY_ENTER);
    }
    tb_input_assign_device(input, TB_INPUT_DEVICE_GAMEPAD(0), 1);
}

/* Keys pressed and released over many ticks, with a context taken away and
 * given back. */
static void play(tb_input *input)
{
    tb_input_player *const player = tb_input_player_at(input, 0);
    const tb_input_context gameplay = tb_input_find_context(input, "gameplay");

    for (int tick = 0; tick < 60; tick++)
    {
        tb_input_feed_key(input, TB_INPUT_DEVICE_KEYBOARD, TB_INPUT_KEY_F,
                          tick % 8 < 5 ? down : up);
        tb_input_feed_key(input, TB_INPUT_DEVICE_KEYBOARD, TB_INPUT_KEY_SPACE,
                          tick % 3 == 0 ? down : up);
        tb_input_tick(input, 0.1);
    }
    TB_TEST_EXPECT(tb_input_remove_context(player, gameplay));
    tb_input_tick(input, 0.1);
    tb_input_add_context(player, gameplay, 0);
    tb_input_tick(input, 0.1);
}

/* An input with actions, contexts, mappings and rules, players who add
 * contexts, bind and rebind, and keys fed over many ticks keeps all of it
 * in its allocator's blocks. Destroying it gives every block back, each
 * with the size it was given, and the heap gave nothing. */
TB_TEST(input_allocator, an_input_takes_its_memory_from_its_allocator)
{
    tb_counting_allocator counting = {0};
    const tb_allocator allocator = tb_counting_allocator_start(&counting);
    size_t events = 0;

    const size_t heap_before = tb_memory_allocations_made();
    tb_input *const input =
        tb_input_create(&(tb_input_options){.player_count = 2, .allocator = &allocator});
    define(input, &events);
    const size_t made_before_play = tb_counting_allocator_made(&counting);
    play(input);
    const size_t live_while_used = tb_counting_allocator_live(&counting);

    tb_input_destroy(input);
    const size_t heap_moved = tb_memory_allocations_made() - heap_before;

    TB_TEST_EXPECT_UINT(events, >, 0);
    TB_TEST_EXPECT_STRING(tb_counting_allocator_violation(&counting), ==, "none");
    TB_TEST_EXPECT_UINT(made_before_play, >, ACTIONS);
    TB_TEST_EXPECT_UINT(live_while_used, >, ACTIONS);
    TB_TEST_EXPECT_UINT(tb_counting_allocator_live(&counting), ==, 0);
    TB_TEST_EXPECT_UINT(tb_counting_allocator_live_bytes(&counting), ==, 0);
    TB_TEST_EXPECT_UINT(heap_moved, ==, tb_counting_allocator_made(&counting));
}

/* An input's files, written and read again, give back what they took: the
 * definitions a file makes are the allocator's, and so is what a file that
 * fails made before it failed. The arena a file is parsed in is the heap's,
 * which is why this case counts no heap blocks. */
TB_TEST(input_allocator, files_of_actions_and_bindings_give_back_what_they_take)
{
    static const char broken[] = "{\"format\": \"badger-input\", \"version\": 1, \"actions\": 7}";
    tb_counting_allocator counting = {0};
    const tb_allocator allocator = tb_counting_allocator_start(&counting);
    tb_stream definitions = {0};
    tb_stream bindings = {0};
    size_t length = 0;
    size_t events = 0;

    tb_input *const input =
        tb_input_create(&(tb_input_options){.player_count = 2, .allocator = &allocator});
    define(input, &events);
    tb_stream_open_buffer(&allocator, &definitions);
    tb_stream_open_buffer(&allocator, &bindings);
    TB_TEST_REQUIRE_UINT(tb_input_save(input, &definitions, NULL), ==, TB_INPUT_FILE_OK);
    TB_TEST_REQUIRE_UINT(tb_input_save_bindings(tb_input_player_at(input, 0), &bindings, NULL), ==,
                         TB_INPUT_FILE_OK);

    tb_input *const again =
        tb_input_create(&(tb_input_options){.player_count = 2, .allocator = &allocator});
    const char *text = (const char *)tb_stream_buffer_bytes(&definitions, &length);
    TB_TEST_EXPECT_UINT(tb_input_load(again, text, length, "play.json", NULL), ==,
                        TB_INPUT_FILE_OK);
    TB_TEST_EXPECT_UINT(tb_input_load(again, broken, sizeof(broken) - 1, "broken.json", NULL), !=,
                        TB_INPUT_FILE_OK);
    /* A file holds definitions: which contexts a player has is the game's. */
    tb_input_add_context(tb_input_player_at(again, 0), tb_input_find_context(again, "gameplay"), 0);
    text = (const char *)tb_stream_buffer_bytes(&bindings, &length);
    TB_TEST_EXPECT_UINT(
        tb_input_load_bindings(tb_input_player_at(again, 0), text, length, "bindings.json", NULL),
        ==, TB_INPUT_FILE_OK);
    play(again);

    (void)tb_stream_close(&definitions);
    (void)tb_stream_close(&bindings);
    tb_input_destroy(again);
    tb_input_destroy(input);
    TB_TEST_EXPECT_STRING(tb_counting_allocator_violation(&counting), ==, "none");
    TB_TEST_EXPECT_UINT(tb_counting_allocator_made(&counting), >, 0);
    TB_TEST_EXPECT_UINT(tb_counting_allocator_live(&counting), ==, 0);
}
