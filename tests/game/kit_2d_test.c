/* The 2D kit used as a platformer uses it, with no window and no game
 * loop: a character's box on a grid of tiles, moved by mapped actions under
 * a fixed tick, a sprite player for what it does, a camera that follows it
 * and shakes when it lands. Everything below the comment "the game's rules"
 * is what a game's developer writes; the rest is the library's.
 *
 * It runs a few hundred ticks of scripted play, checks where the character
 * ends, saves the recording of its input to a file, loads it, and replays
 * it in a second game to the same place, tick for tick, to the last bit. */
#include "badger/camera2d.h"
#include "badger/collision2d.h"
#include "badger/input.h"
#include "badger/memory.h"
#include "badger/sprite.h"
#include "badger/stream.h"

#include "badger/test.h"

#include <string.h>

enum
{
    COLUMNS = 40,
    ROWS = 12,
    TICKS = 420
};

#define TICK (1.0 / 60.0)
#define TILE 16.0f

/* A level: `#` is solid, `=` a platform to jump up through. */
static const char *const level[ROWS] = {
    "########################################", "#......................................#",
    "#......................................#", "#......................................#",
    "#.....................====.............#", "#......................................#",
    "#..............###.....................#", "#..............###...........#####.....#",
    "#.........==...###...........#####.....#", "#..............###...........#####.....#",
    "#..............###...........#####.....#", "########################################",
};

/* ---------------------------------------------------------------------------
 * The game's rules: what its developer writes.
 * ------------------------------------------------------------------------- */

typedef struct game
{
    tb_input *input;
    uint8_t cells[COLUMNS * ROWS];
    tb_tiles2d tiles;
    tb_sprite_sheet *sheet;
    tb_sprite_player sprite;
    tb_camera2d camera;
    tb_camera2d_shake shake;
    tb_vec2 position; /* The character's box's corner. */
    tb_vec2 velocity;
    bool on_floor;
    bool facing_left;
    uint64_t tick;
    size_t jumps;
    size_t landings;
    size_t steps_heard; /* Footsteps: the run's marked frame. */
} game;

static const tb_vec2 hero_size = {12.0f, 14.0f};

static void game_start(game *made)
{
    static const tb_input_key jump[] = {TB_INPUT_KEY_SPACE, TB_INPUT_KEY_GAMEPAD_FACE_SOUTH};
    static const tb_input_key left[] = {TB_INPUT_KEY_LEFT, TB_INPUT_KEY_GAMEPAD_DPAD_LEFT};
    static const tb_input_key right[] = {TB_INPUT_KEY_RIGHT, TB_INPUT_KEY_GAMEPAD_DPAD_RIGHT,
                                         TB_INPUT_KEY_GAMEPAD_LEFT_STICK_X};
    static const tb_sprite_step idle[] = {{0, 400}, {1, 400}};
    static const tb_sprite_step run[] = {{2, 80}, {3, 80}, {4, 80}, {5, 80}};
    static const tb_sprite_step air[] = {{6, 100}};

    *made = TB_LITERAL(game){.position = {40.0f, 100.0f}};
    made->input = tb_input_create(NULL);
    tb_input_map_action(made->input, "jump", jump, 2);
    tb_input_map_axis(made->input, "move", left, 2, right, 3);

    for (int32_t row = 0; row < ROWS; row++)
    {
        for (int32_t column = 0; column < COLUMNS; column++)
        {
            const char tile = level[row][column];
            uint8_t flags = 0;

            if (tile == '#')
            {
                flags = TB_TILE2D_SOLID;
            }
            else if (tile == '=')
            {
                flags = TB_TILE2D_ONE_WAY;
            }
            made->cells[row * COLUMNS + column] = flags;
        }
    }
    made->tiles = TB_LITERAL(tb_tiles2d){
        .cell = {TILE, TILE}, .columns = COLUMNS, .rows = ROWS, .cells = made->cells};

    made->sheet = tb_sprite_sheet_create(NULL);
    (void)tb_sprite_sheet_add_grid(made->sheet,
                                   TB_TEMPORARY(tb_sprite_grid, .name = "hero", .cell_width = 16,
                                                .cell_height = 16, .columns = 7, .rows = 1),
                                   NULL, NULL);
    (void)tb_sprite_sheet_add_animation(made->sheet, "idle", idle, 2, TB_SPRITE_LOOP, NULL);
    (void)tb_sprite_sheet_add_animation(made->sheet, "run", run, 4, TB_SPRITE_LOOP, NULL);
    (void)tb_sprite_sheet_add_animation(made->sheet, "air", air, 1, TB_SPRITE_LOOP, NULL);
    made->sprite = TB_LITERAL(tb_sprite_player) TB_SPRITE_PLAYER_INIT;
    /* The frame a foot lands in. */
    made->sprite.mark = tb_sprite_sheet_find_frame(made->sheet, "hero_3");

    made->camera = TB_LITERAL(tb_camera2d){.zoom = 1.0f, .viewport = {0.0f, 0.0f, 320.0f, 180.0f}};
    tb_camera2d_follow(&made->camera, made->position, NULL, 0.0);
}

static void game_end(game *made)
{
    tb_sprite_sheet_destroy(made->sheet);
    tb_input_destroy(made->input);
}

/* One fixed tick of the game, after its input was ticked. */
static void game_tick(game *made)
{
    const float seconds = (float)TICK;
    const float move = tb_input_value_of(made->input, 0, "move").x;

    made->velocity.x = move * 120.0f;
    if (made->on_floor && tb_input_pressed(made->input, 0, "jump"))
    {
        made->velocity.y = -330.0f;
        made->jumps++;
    }
    made->velocity.y += 900.0f * seconds;
    if (move != 0.0f)
    {
        made->facing_left = move < 0.0f;
    }

    tb_move_and_slide2d_result moved = TB_ZERO;
    tb_move_and_slide2d(
        TB_TEMPORARY(tb_move_and_slide2d_desc, .position = made->position, .size = hero_size,
                     .motion = tb_vec2_scale(made->velocity, seconds), .tiles = &made->tiles),
        &moved);
    made->position = moved.position;
    if (moved.on_floor && !made->on_floor)
    {
        /* It landed: the harder, the more the screen shakes. Its seed is
         * the tick's number, never a clock's, so a replay shakes alike. */
        tb_camera2d_shake_start(&made->shake, made->tick, made->velocity.y / 100.0f, 0.2);
        made->landings++;
    }
    if (moved.on_floor || moved.on_ceiling)
    {
        made->velocity.y = 0.0f;
    }
    if (moved.on_wall)
    {
        made->velocity.x = 0.0f;
    }
    made->on_floor = moved.on_floor;

    const char *animation = "air";
    if (made->on_floor)
    {
        animation = move != 0.0f ? "run" : "idle";
    }
    (void)tb_sprite_player_play(&made->sprite, made->sheet, animation);
    if ((tb_sprite_player_advance(&made->sprite, TICK, NULL) & TB_SPRITE_PLAYER_MARKED) != 0)
    {
        made->steps_heard++;
    }

    const tb_vec2 middle = tb_vec2_add(made->position, tb_vec2_scale(hero_size, 0.5f));
    tb_camera2d_follow(
        &made->camera, middle,
        TB_TEMPORARY(tb_camera2d_follow_desc, .dead_zone = {48.0f, 32.0f}, .half_life = 0.1), TICK);
    tb_camera2d_clamp(&made->camera, TB_LITERAL(tb_canvas_rect){0.0f, 0.0f, (float)COLUMNS * TILE,
                                                                (float)ROWS * TILE});
    tb_camera2d_shake_advance(&made->shake, TICK);
    made->tick++;
}

/* ---------------------------------------------------------------------------
 * The test: a player's hands, and what is checked.
 * ------------------------------------------------------------------------- */

/* The keys a player presses before a tick: a run to the right with jumps
 * over the block, up through a platform, back to the left, and a rest. */
static void play(tb_input *input, uint64_t tick)
{
    const tb_input_value down = {1.0f, 0.0f, 0.0f};
    const tb_input_value up = {0.0f, 0.0f, 0.0f};

    if (tick == 20 || tick == 330)
    {
        tb_input_feed_key(input, TB_INPUT_DEVICE_KEYBOARD, TB_INPUT_KEY_RIGHT, down);
    }
    if (tick == 250 || tick == 380)
    {
        tb_input_feed_key(input, TB_INPUT_DEVICE_KEYBOARD, TB_INPUT_KEY_RIGHT, up);
    }
    if (tick == 255)
    {
        tb_input_feed_key(input, TB_INPUT_DEVICE_KEYBOARD, TB_INPUT_KEY_LEFT, down);
    }
    if (tick == 320)
    {
        tb_input_feed_key(input, TB_INPUT_DEVICE_KEYBOARD, TB_INPUT_KEY_LEFT, up);
    }
    if (tick == 60 || tick == 95 || tick == 130 || tick == 190 || tick == 280 || tick == 350)
    {
        tb_input_feed_key(input, TB_INPUT_DEVICE_KEYBOARD, TB_INPUT_KEY_SPACE, down);
    }
    if (tick == 64 || tick == 99 || tick == 134 || tick == 194 || tick == 284 || tick == 354)
    {
        tb_input_feed_key(input, TB_INPUT_DEVICE_KEYBOARD, TB_INPUT_KEY_SPACE, up);
    }
}

/* What is compared between the game played and the game replayed. */
typedef struct moment
{
    tb_vec2 position;
    tb_vec2 camera;
    tb_vec2 shake;
    size_t frame; /* The sprite's frame. */
} moment;

static moment moment_of(const game *made)
{
    moment now = TB_ZERO;

    now.position = made->position;
    now.camera = made->camera.position;
    now.shake = tb_camera2d_shake_offset(&made->shake);
    now.frame =
        (size_t)(tb_sprite_player_frame(&made->sprite) - tb_sprite_sheet_frame(made->sheet, 0));
    return now;
}

TB_TEST(kit_2d, a_platformer_plays_and_replays_from_a_saved_recording_to_the_same_place)
{
    static moment played[TICKS];
    game first = {0};
    game second = {0};
    tb_input_recording *const recording = tb_input_recording_create();
    tb_input_recording *loaded = NULL;
    tb_stream file = {0};
    size_t length = 0;

    /* Played: a player's keys, a tick at a time. */
    game_start(&first);
    tb_input_record(first.input, recording);
    for (size_t tick = 0; tick < TICKS; tick++)
    {
        play(first.input, tick);
        tb_input_tick(first.input, TICK);
        game_tick(&first);
        played[tick] = moment_of(&first);

        /* Whatever the player does, the character is never in a wall, and
         * the camera shows it and nothing outside the level. */
        const tb_aabb2d box = {.minimum = first.position,
                               .maximum = tb_vec2_add(first.position, hero_size)};
        const tb_canvas_rect shown = tb_camera2d_bounds(&first.camera);
        TB_TEST_CONTEXT("tick %zu", tick);
        TB_TEST_REQUIRE_UINT(tb_tiles2d_query(&first.tiles, box, NULL, 0), ==, 0);
        TB_TEST_EXPECT_FLOAT(shown.x, >=, 0.0f);
        TB_TEST_EXPECT_FLOAT(shown.x + shown.width, <=, (float)COLUMNS * TILE);
        TB_TEST_EXPECT_FLOAT(box.minimum.x, >=, shown.x);
        TB_TEST_EXPECT_FLOAT(box.maximum.x, <=, shown.x + shown.width);
    }
    tb_input_record(first.input, NULL);

    /* Where the play ends: it ran right, over the block and back, and
     * stands on the floor, its box's foot on the floor's top. */
    TB_TEST_EXPECT(first.on_floor);
    TB_TEST_EXPECT_FLOAT(first.position.y + hero_size.y, ==, 11.0f * TILE);
    TB_TEST_EXPECT_FLOAT(first.position.x, >, 16.0f * TILE);
    TB_TEST_EXPECT_UINT(first.jumps, >=, 4);
    TB_TEST_EXPECT_UINT(first.landings, >=, 4);
    TB_TEST_EXPECT_UINT(first.steps_heard, >, 3);
    TB_TEST_EXPECT_FLOAT(first.velocity.y, ==, 0.0f);
    TB_TEST_EXPECT_UINT(first.sprite.animation, ==,
                        tb_sprite_sheet_find_animation(first.sheet, "idle"));

    /* The recording, to a file and back. */
    tb_stream_open_buffer(NULL, &file);
    TB_TEST_REQUIRE_UINT(tb_input_recording_save(recording, &file), ==, TB_INPUT_RECORDING_OK);
    const unsigned char *const bytes = tb_stream_buffer_bytes(&file, &length);
    tb_stream reader = {0};
    tb_stream_open_memory(bytes, length, NULL, &reader);
    TB_TEST_REQUIRE_UINT(tb_input_recording_load(&reader, &loaded), ==, TB_INPUT_RECORDING_OK);
    (void)tb_stream_close(&reader);
    (void)tb_stream_close(&file);

    /* Replayed: a second game, given the file's ticks in place of keys. */
    game_start(&second);
    TB_TEST_REQUIRE_UINT(tb_input_recording_check(loaded, second.input, TICK), ==,
                         TB_INPUT_RECORDING_OK);
    TB_TEST_REQUIRE_UINT(tb_input_recording_tick_count(loaded), ==, TICKS);
    const size_t allocations = tb_memory_allocations_made();
    for (size_t tick = 0; tick < TICKS; tick++)
    {
        tb_input_replay_tick(second.input, loaded, tick);
        game_tick(&second);
        const moment now = moment_of(&second);

        TB_TEST_CONTEXT("replayed tick %zu", tick);
        TB_TEST_REQUIRE(memcmp(&now, &played[tick], sizeof(now)) == 0);
    }
    /* A tick of the game allocates nothing. */
    TB_TEST_EXPECT_UINT(tb_memory_allocations_made(), ==, allocations);
    TB_TEST_EXPECT(memcmp(&second.position, &first.position, sizeof(first.position)) == 0);
    TB_TEST_EXPECT_UINT(second.jumps, ==, first.jumps);
    TB_TEST_EXPECT_UINT(second.steps_heard, ==, first.steps_heard);

    game_end(&second);
    game_end(&first);
    tb_input_recording_destroy(loaded);
    tb_input_recording_destroy(recording);
}
