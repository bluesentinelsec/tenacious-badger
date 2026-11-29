/* Burrow's controls, from the file Burrow ships: WASD and the left stick
 * move, no faster together than either; Space and Control fly up and down;
 * the right stick turns the view; Escape and Start pause while playing,
 * and while a menu shows the ui context has them instead, a key held
 * through the change acting in neither; and the player's rebinds are
 * saved beside the settings file and loaded again. */
#include "burrow_controls.h"

#include "badger/fs.h"
#include "badger/path.h"
#include "badger/str.h"

#include "tb_test.h"

/* Burrow's content in the source tree, which the build names; from the
 * tree's root otherwise, as a lint of this file alone compiles it. */
#ifndef BURROW_TEST_CONTENT
#define BURROW_TEST_CONTENT "resources/burrow"
#endif

#define TICK (1.0 / 64.0)
#define PAD TB_INPUT_DEVICE_GAMEPAD(0)
#define PATH_CAPACITY 4096

typedef struct controls_case
{
    tb_input *input;
    tb_vfs *content;
    burrow_controls controls;
} controls_case;

static void open_case(controls_case *made)
{
    char error[BURROW_CONTROLS_ERROR_CAPACITY] = {0};

    made->input = tb_input_create(NULL);
    TB_TEST_REQUIRE_INT(tb_input_load_ui(made->input, NULL), ==, TB_INPUT_FILE_OK);
    tb_input_assign_device(made->input, PAD, 0);
    made->content = tb_vfs_create(NULL);
    TB_TEST_REQUIRE_UINT(tb_vfs_mount_directory(made->content, "", 0, BURROW_TEST_CONTENT, 0), ==,
                         TB_VFS_OK);
    const bool opened = burrow_controls_open(&made->controls, made->input, made->content, error);
    TB_TEST_CONTEXT("%s", error);
    TB_TEST_REQUIRE(opened);
    tb_test_context_clear();
}

static void close_case(controls_case *made)
{
    tb_vfs_destroy(made->content);
    tb_input_destroy(made->input);
}

static void key(controls_case *made, tb_key which, bool down)
{
    const tb_window_event event = {.type = down ? TB_WINDOW_EVENT_KEY_DOWN : TB_WINDOW_EVENT_KEY_UP,
                                   .key = which};
    (void)tb_input_feed_window_event(made->input, &event);
}

static burrow_intent tick(controls_case *made)
{
    burrow_intent intent = {0};
    tb_input_tick(made->input, TICK);
    burrow_controls_read(&made->controls, &intent);
    return intent;
}

TB_TEST(burrow_controls, the_keys_and_the_left_stick_move)
{
    controls_case made = {0};
    open_case(&made);

    key(&made, TB_KEY_W, true);
    burrow_intent intent = tick(&made);
    TB_TEST_EXPECT_FLOAT_NEAR(intent.move.x, 0.0, 1e-6);
    TB_TEST_EXPECT_FLOAT_NEAR(intent.move.y, 1.0, 1e-6);
    key(&made, TB_KEY_A, true);
    intent = tick(&made);
    TB_TEST_EXPECT_FLOAT_NEAR(tb_vec2_length(intent.move), 1.0, 1e-5);
    TB_TEST_EXPECT(intent.move.x < 0.0f);
    /* W and S together cancel. */
    key(&made, TB_KEY_A, false);
    key(&made, TB_KEY_S, true);
    intent = tick(&made);
    TB_TEST_EXPECT_FLOAT_NEAR(tb_vec2_length(intent.move), 0.0, 1e-6);
    key(&made, TB_KEY_W, false);
    key(&made, TB_KEY_S, false);
    /* The stick part of the way moves part of the way, past its dead zone. */
    tb_input_feed_key(made.input, PAD, TB_INPUT_KEY_GAMEPAD_LEFT_STICK,
                      (tb_input_value){0.0f, 0.5f, 0.0f});
    intent = tick(&made);
    TB_TEST_EXPECT(intent.move.y > 0.3f && intent.move.y < 0.6f);
    close_case(&made);
}

TB_TEST(burrow_controls, flying_sprinting_and_looking)
{
    controls_case made = {0};
    open_case(&made);

    key(&made, TB_KEY_SPACE, true);
    key(&made, TB_KEY_LEFT_SHIFT, true);
    burrow_intent intent = tick(&made);
    TB_TEST_EXPECT_FLOAT(intent.rise, ==, 1.0f);
    TB_TEST_EXPECT(intent.sprint);
    key(&made, TB_KEY_LEFT_CONTROL, true);
    intent = tick(&made);
    TB_TEST_EXPECT_FLOAT(intent.rise, ==, 0.0f);
    key(&made, TB_KEY_SPACE, false);
    intent = tick(&made);
    TB_TEST_EXPECT_FLOAT(intent.rise, ==, -1.0f);
    tb_input_feed_key(made.input, PAD, TB_INPUT_KEY_GAMEPAD_RIGHT_STICK,
                      (tb_input_value){1.0f, 0.0f, 0.0f});
    intent = tick(&made);
    TB_TEST_EXPECT(intent.look.x > 0.9f);
    close_case(&made);
}

TB_TEST(burrow_controls, pause_is_gameplays_and_a_menu_takes_the_keys)
{
    controls_case made = {0};
    open_case(&made);
    const tb_input_action back = tb_input_find_action(made.input, "ui_back");

    tb_input_feed_key(made.input, PAD, TB_INPUT_KEY_GAMEPAD_START,
                      (tb_input_value){1.0f, 0.0f, 0.0f});
    burrow_intent intent = tick(&made);
    TB_TEST_EXPECT(intent.pause);
    /* The menu opens with Start still held: neither context sees it until
     * it is let go. */
    burrow_controls_set_playing(&made.controls, false);
    intent = tick(&made);
    TB_TEST_EXPECT(!intent.pause);
    TB_TEST_EXPECT(!tb_input_action_triggered(made.controls.player,
                                              tb_input_find_action(made.input, "ui_menu")));
    tb_input_feed_key(made.input, PAD, TB_INPUT_KEY_GAMEPAD_START, (tb_input_value){0});
    (void)tick(&made);
    /* In the menu, Escape goes back, and does not pause again. */
    key(&made, TB_KEY_ESCAPE, true);
    intent = tick(&made);
    TB_TEST_EXPECT(!intent.pause);
    TB_TEST_EXPECT(tb_input_action_triggered(made.controls.player, back));
    close_case(&made);
}

TB_TEST(burrow_controls, rebinds_are_saved_beside_the_settings_and_loaded_again)
{
    controls_case made = {0};
    open_case(&made);
    char root[PATH_CAPACITY] = {0};
    char settings[PATH_CAPACITY] = {0};
    char bindings[PATH_CAPACITY] = {0};
    size_t required = 0;

    TB_TEST_REQUIRE_UINT(tb_fs_temp_directory((tb_path_view){0}, root, sizeof(root)), ==, TB_FS_OK);
    TB_TEST_REQUIRE_UINT(
        tb_path_join(tb_fs_native_style(), (tb_path_view){root, tb_str_length(root)},
                     (tb_path_view){"settings.cfg", 12}, settings, sizeof(settings), &required),
        ==, TB_PATH_OK);
    TB_TEST_REQUIRE(burrow_bindings_path(settings, bindings, sizeof(bindings)));
    /* No file yet: the defaults, and no complaint. */
    TB_TEST_EXPECT(burrow_controls_load_bindings(&made.controls, bindings));
    tb_input_rebind(made.controls.player, made.controls.gameplay, 0, TB_INPUT_KEY_UP);
    TB_TEST_REQUIRE(burrow_controls_save_bindings(&made.controls, bindings));
    close_case(&made);

    controls_case again = {0};
    open_case(&again);
    TB_TEST_EXPECT(burrow_controls_load_bindings(&again.controls, bindings));
    TB_TEST_EXPECT_INT(tb_input_binding_key(again.controls.player, again.controls.gameplay, 0), ==,
                       TB_INPUT_KEY_UP);
    key(&again, TB_KEY_UP, true);
    TB_TEST_EXPECT_FLOAT_NEAR(tick(&again).move.y, 1.0, 1e-6);
    close_case(&again);
    (void)tb_fs_remove((tb_path_view){bindings, tb_str_length(bindings)});
    (void)tb_fs_remove((tb_path_view){root, tb_str_length(root)});
}

/* Without the controls' file, or with a file of other actions, Burrow says
 * why and plays on without them; a bindings file that is not one, or a path
 * that cannot be written, is said and leaves the player's rebinds alone. */
TB_TEST(burrow_controls, failures_are_said)
{
    char error[BURROW_CONTROLS_ERROR_CAPACITY] = {0};
    tb_input *const input = tb_input_create(NULL);
    tb_vfs *const empty = tb_vfs_create(NULL);
    burrow_controls controls = {0};

    TB_TEST_EXPECT(!burrow_controls_open(&controls, input, empty, error));
    TB_TEST_EXPECT(error[0] != '\0');
    TB_TEST_EXPECT(controls.input == NULL);
    tb_vfs_destroy(empty);
    /* A file of the right format and none of Burrow's actions. */
    char root[PATH_CAPACITY] = {0};
    char content[PATH_CAPACITY] = {0};
    char inputs[PATH_CAPACITY] = {0};
    char file[PATH_CAPACITY] = {0};
    size_t required = 0;
    const tb_path_style style = tb_fs_native_style();
    TB_TEST_REQUIRE_UINT(tb_fs_temp_directory((tb_path_view){0}, root, sizeof(root)), ==,
                         TB_FS_OK);
    TB_TEST_REQUIRE_UINT(tb_path_join(style, (tb_path_view){root, tb_str_length(root)},
                                      (tb_path_view){"Content", 7}, content, sizeof(content),
                                      &required),
                         ==, TB_PATH_OK);
    TB_TEST_REQUIRE_UINT(tb_path_join(style, (tb_path_view){content, tb_str_length(content)},
                                      (tb_path_view){"Input", 5}, inputs, sizeof(inputs),
                                      &required),
                         ==, TB_PATH_OK);
    TB_TEST_REQUIRE_UINT(tb_path_join(style, (tb_path_view){inputs, tb_str_length(inputs)},
                                      (tb_path_view){"burrow.input.json", 17}, file, sizeof(file),
                                      &required),
                         ==, TB_PATH_OK);
    (void)tb_fs_make_directory((tb_path_view){content, tb_str_length(content)});
    (void)tb_fs_make_directory((tb_path_view){inputs, tb_str_length(inputs)});
    static const char other_text[] = "{\"format\": \"badger-input\", \"version\": 1}";
    TB_TEST_REQUIRE_UINT(tb_fs_write_file((tb_path_view){file, tb_str_length(file)}, other_text,
                                          sizeof(other_text) - 1),
                         ==, TB_FS_OK);
    tb_vfs *const other = tb_vfs_create(NULL);
    TB_TEST_REQUIRE_UINT(tb_vfs_mount_directory(other, "", 0, root, 0), ==, TB_VFS_OK);
    error[0] = '\0';
    TB_TEST_EXPECT(!burrow_controls_open(&controls, input, other, error));
    TB_TEST_EXPECT(error[0] != '\0');
    tb_vfs_destroy(other);
    (void)tb_fs_remove((tb_path_view){file, tb_str_length(file)});
    (void)tb_fs_remove((tb_path_view){inputs, tb_str_length(inputs)});
    (void)tb_fs_remove((tb_path_view){content, tb_str_length(content)});
    tb_input_destroy(input);

    controls_case made = {0};
    open_case(&made);
    char bindings[PATH_CAPACITY] = {0};
    TB_TEST_REQUIRE_UINT(tb_path_join(tb_fs_native_style(), (tb_path_view){root, tb_str_length(root)},
                                      (tb_path_view){"bindings.json", 13}, bindings,
                                      sizeof(bindings), &required),
                         ==, TB_PATH_OK);
    static const char broken[] = "not json";
    TB_TEST_REQUIRE_UINT(tb_fs_write_file((tb_path_view){bindings, tb_str_length(bindings)}, broken,
                                          sizeof(broken) - 1),
                         ==, TB_FS_OK);
    TB_TEST_EXPECT(!burrow_controls_load_bindings(&made.controls, bindings));
    TB_TEST_EXPECT_UINT(tb_input_rebind_count(made.controls.player), ==, 0);
    (void)tb_fs_remove((tb_path_view){bindings, tb_str_length(bindings)});
    /* A directory that is not there cannot be written in. */
    char missing[PATH_CAPACITY] = {0};
    TB_TEST_REQUIRE_UINT(tb_path_join(tb_fs_native_style(), (tb_path_view){root, tb_str_length(root)},
                                      (tb_path_view){"missing/bindings.json", 21}, missing,
                                      sizeof(missing), &required),
                         ==, TB_PATH_OK);
    TB_TEST_EXPECT(!burrow_controls_save_bindings(&made.controls, missing));
    (void)tb_fs_remove((tb_path_view){root, tb_str_length(root)});
    close_case(&made);
}
