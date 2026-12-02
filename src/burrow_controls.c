/* Burrow's controls: its actions loaded into the game loop's input, the
 * player's stack of contexts, each tick's actions read for the player, and
 * the player's rebinds kept in a bindings file. */
#include "burrow_controls.h"

#include "badger/fmt.h"
#include "badger/fs.h"
#include "badger/path.h"
#include "badger/str.h"
#include "badger/stream.h"

/* The bindings file's name, beside the player's settings file. */
#define BURROW_BINDINGS_NAME "bindings.json"

/* Bytes of a directory the bindings file is in. */
#define BURROW_BINDINGS_DIRECTORY_CAPACITY 4096

static tb_path_view burrow_view(const char *text)
{
    return (tb_path_view){text, tb_str_length(text)};
}

bool burrow_controls_open(burrow_controls *controls, tb_input *input, tb_vfs *content,
                          char error[BURROW_CONTROLS_ERROR_CAPACITY])
{
    tb_input_file_error failure = {0};

    *controls = (burrow_controls){0};
    error[0] = '\0';
    if (tb_input_load_file(input, content, BURROW_INPUT_PATH, &failure) != TB_INPUT_FILE_OK)
    {
        (void)tb_fmt_buffer(error, BURROW_CONTROLS_ERROR_CAPACITY, "%s", failure.message);
        return false;
    }
    controls->input = input;
    controls->player = tb_input_player_at(input, 0);
    controls->gameplay = tb_input_find_context(input, BURROW_GAMEPLAY_CONTEXT);
    controls->ui = tb_input_find_context(input, TB_INPUT_UI_CONTEXT);
    controls->move = tb_input_find_action(input, "move");
    controls->look = tb_input_find_action(input, "look");
    controls->jump = tb_input_find_action(input, "jump");
    controls->crouch = tb_input_find_action(input, "crouch");
    controls->sprint = tb_input_find_action(input, "sprint");
    controls->interact = tb_input_find_action(input, "interact");
    controls->pause = tb_input_find_action(input, "pause");
    if (controls->gameplay.id == 0 || controls->move.id == 0 || controls->look.id == 0 ||
        controls->jump.id == 0 || controls->crouch.id == 0 || controls->sprint.id == 0 ||
        controls->interact.id == 0 || controls->pause.id == 0)
    {
        (void)tb_fmt_buffer(error, BURROW_CONTROLS_ERROR_CAPACITY,
                            "%s: the gameplay context or one of its actions is missing",
                            BURROW_INPUT_PATH);
        *controls = (burrow_controls){0};
        return false;
    }
    burrow_controls_set_playing(controls, true);
    return true;
}

void burrow_controls_set_playing(burrow_controls *controls, bool playing)
{
    tb_input_clear_contexts(controls->player);
    tb_input_add_context(controls->player, controls->gameplay,
                         playing ? BURROW_GAMEPLAY_PRIORITY : 0);
    if (controls->ui.id != 0)
    {
        tb_input_add_context(controls->player, controls->ui, playing ? 0 : BURROW_MENU_PRIORITY);
    }
}

void burrow_controls_read(const burrow_controls *controls, tb_first_person_intent *intent)
{
    const tb_input_player *const player = controls->player;
    const tb_input_value move = tb_input_action_value(player, controls->move);
    const tb_input_value look = tb_input_action_value(player, controls->look);
    tb_vec2 planar = {move.x, move.y};
    const float length = tb_vec2_length(planar);

    /* W and the stick together are no faster than either. */
    if (length > 1.0f)
    {
        planar = tb_vec2_scale(planar, 1.0f / length);
    }
    *intent = (tb_first_person_intent){0};
    intent->move = planar;
    intent->rise = (tb_input_action_active(player, controls->jump) ? 1.0f : 0.0f) -
                   (tb_input_action_active(player, controls->crouch) ? 1.0f : 0.0f);
    intent->sprint = tb_input_action_active(player, controls->sprint);
    intent->look = (tb_vec2){look.x, look.y};
    intent->interact = tb_input_action_triggered(player, controls->interact);
    intent->pause = tb_input_action_triggered(player, controls->pause);
}

bool burrow_bindings_path(const char *settings_path, char *path, size_t capacity)
{
    const tb_path_style style = tb_fs_native_style();
    char directory[BURROW_BINDINGS_DIRECTORY_CAPACITY] = {0};
    size_t required = 0;

    if (tb_path_parent(style, burrow_view(settings_path), directory, sizeof(directory),
                       &required) != TB_PATH_OK)
    {
        return false;
    }
    return tb_path_join(style, burrow_view(directory), burrow_view(BURROW_BINDINGS_NAME), path,
                        capacity, &required) == TB_PATH_OK;
}

bool burrow_controls_load_bindings(burrow_controls *controls, const char *path)
{
    const tb_path_style style = tb_fs_native_style();
    char directory[BURROW_BINDINGS_DIRECTORY_CAPACITY] = {0};
    tb_input_file_error error = {0};
    tb_fs_info info = {0};
    size_t required = 0;
    bool loaded = false;

    if (tb_fs_query(burrow_view(path), &info) != TB_FS_OK)
    {
        return true;
    }
    if (tb_path_parent(style, burrow_view(path), directory, sizeof(directory), &required) !=
        TB_PATH_OK)
    {
        return false;
    }
    tb_vfs *const vfs = tb_vfs_create(NULL);
    if (tb_vfs_mount_directory(vfs, "", 0, directory, 0) == TB_VFS_OK)
    {
        loaded = tb_input_load_bindings_file(controls->player, vfs, BURROW_BINDINGS_NAME, &error) ==
                 TB_INPUT_FILE_OK;
    }
    tb_vfs_destroy(vfs);
    if (!loaded)
    {
        (void)tb_fmt_print_error("burrow: the controls' bindings were not loaded: %s\n",
                                 error.message[0] != '\0' ? error.message : path);
    }
    return loaded;
}

bool burrow_controls_save_bindings(const burrow_controls *controls, const char *path)
{
    tb_stream stream = {0};
    const tb_fs_result opened = tb_stream_open_file(
        burrow_view(path), TB_FILE_WRITE | TB_FILE_CREATE | TB_FILE_TRUNCATE, NULL, &stream);

    if (opened != TB_FS_OK)
    {
        (void)tb_fmt_print_error("burrow: the controls' bindings cannot be saved to %s: %s\n", path,
                                 tb_fs_result_name(opened));
        return false;
    }
    const tb_input_file_result saved = tb_input_save_bindings(controls->player, &stream, NULL);
    const tb_stream_result closed = tb_stream_close(&stream);
    if (saved != TB_INPUT_FILE_OK || closed != TB_STREAM_OK)
    {
        (void)tb_fmt_print_error("burrow: the controls' bindings were not saved to %s\n", path);
        return false;
    }
    return true;
}
