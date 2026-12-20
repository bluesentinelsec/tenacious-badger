/* A program that takes a native module, and uses what the module adds.
 *
 * The module is the kit (kit.c, kit.h), which adds one entry to each
 * registry it is lent: an application profile, a component type and its
 * behavior, a file format with a migration, a command, a kind of widget, a
 * look, and a native library of Ruby, a class whose methods are C that a
 * script requires by name. This program makes those registries, lends
 * them, takes the kit,
 * and uses each entry by its name, as it would use one of the library's
 * own. Then it reloads the kit, unloads it, and sees that nothing of it is
 * left.
 *
 * It is built twice from this source. `module` links the static library
 * and the kit with it: the kit is taken by its descriptor. `module_shared`
 * links the shared library and loads the kit while it runs, from the file
 * beside it that the build names in MODULE_EXAMPLE_KIT_FILE.
 *
 *     module                      the tour: each entry, used
 *     module kit-greet badger     the command the kit added
 *     module help                 the program's commands, the kit's among them
 */
#include "kit.h"

#include "badger/app.h"
#include "badger/command.h"
#include "badger/data.h"
#include "badger/fmt.h"
#include "badger/gui.h"
#include "badger/module.h"
#include "badger/scene.h"
#include "badger/script.h"
#include "badger/str.h"
#include "badger/stream.h"
#include "badger/terminal.h"
#include "badger/vfs.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

#if !defined(MODULE_EXAMPLE_KIT_FILE)
/* The kit linked into this program: its descriptor is tb_module_kit(). */
TB_MODULE_DECLARE(kit);
#endif

/* ---------------------------------------------------------------------------
 * The program's registries, which it lends the module.
 * ------------------------------------------------------------------------- */

typedef struct host
{
    tb_app_profiles *profiles;
    tb_data_registry *data;
    tb_scene_stack *scenes;
    tb_command_registry *commands;
    tb_gui *gui;
    tb_script_libraries *ruby;
    tb_vfs *vfs; /* holds the scene the tour runs */
    tb_module_registry *modules;
} host;

/* A scene in memory, whose one actor carries the kit's component. */
#define SCENE_FILE "Game/board.scene.json"
#define SCENE_PATH "/" SCENE_FILE

static const char scene_text[] =
    "{\"format\":\"badger-scene\",\"version\":1,\"id\":\"board\",\"actors\":{"
    "\"dial\":{\"components\":{\"transform\":{},\"" KIT_COMPONENT "\":{\"speed\":2.0}}}}}";

static bool is_the_scene(const char *name, size_t length)
{
    return length == sizeof(SCENE_FILE) - 1 && memcmp(name, SCENE_FILE, length) == 0;
}

static tb_vfs_result scene_open(void *state, const char *name, size_t length,
                                const tb_allocator *allocator, tb_stream *stream)
{
    (void)state;
    if (!is_the_scene(name, length))
    {
        return TB_VFS_NOT_FOUND;
    }
    tb_stream_open_memory(scene_text, sizeof(scene_text) - 1, allocator, stream);
    return TB_VFS_OK;
}

static tb_vfs_result scene_query(void *state, const char *name, size_t length, tb_vfs_info *info)
{
    (void)state;
    if (!is_the_scene(name, length))
    {
        return TB_VFS_NOT_FOUND;
    }
    *info = (tb_vfs_info){.kind = TB_VFS_FILE, .size = sizeof(scene_text) - 1};
    return TB_VFS_OK;
}

static tb_vfs_result scene_list(void *state, const char *directory, size_t length,
                                tb_vfs_list_function *function, void *context)
{
    (void)state;
    (void)directory;
    (void)length;
    (void)function;
    (void)context;
    return TB_VFS_NOT_FOUND;
}

static void scene_release(void *state)
{
    (void)state;
}

static const tb_vfs_source_functions scene_source = {
    .open_file = scene_open, .query = scene_query, .list = scene_list, .release = scene_release};

static bool host_open(host *program)
{
    *program = (host){.profiles = tb_app_profiles_create(),
                      .data = tb_data_registry_create(NULL),
                      .scenes = tb_scene_stack_create(),
                      .commands = tb_command_registry_create(),
                      /* A GUI with no window: nothing here draws text. */
                      .gui = tb_gui_create(&(tb_gui_options){0}),
                      .ruby = tb_script_libraries_create(),
                      .vfs = tb_vfs_create(NULL)};
    tb_gui_resize(program->gui, 640, 480, 1.0f);
    /* Every registry the program has is lent: the module says which it
     * needs, and refuses to load without one. */
    program->modules = tb_module_registry_create(&(tb_module_host){.gui = program->gui,
                                                                   .profiles = program->profiles,
                                                                   .data = program->data,
                                                                   .scenes = program->scenes,
                                                                   .commands = program->commands,
                                                                   .ruby = program->ruby});
    return tb_data_register_engine(program->data) == TB_DATA_OK &&
           tb_vfs_mount(program->vfs, "", 0, (tb_vfs_source){.functions = &scene_source}, 0) ==
               TB_VFS_OK;
}

/* Release the program's registries, the modules' first: a module removes
 * what it added from registries that are still there. False when a module
 * refused to unload. */
static bool host_close(host *program)
{
    const size_t refused = tb_module_registry_destroy(program->modules);

    tb_gui_destroy(program->gui);
    tb_command_registry_destroy(program->commands);
    tb_scene_stack_destroy(program->scenes);
    tb_data_registry_destroy(program->data);
    tb_app_profiles_destroy(program->profiles);
    tb_script_libraries_destroy(program->ruby);
    tb_vfs_destroy(program->vfs);
    return refused == 0;
}

/* Take the kit: by its descriptor where it is linked in, and from its
 * library where the build made one. The contract is the same. */
static tb_module_result host_take_kit(host *program, tb_module_error *error)
{
#if defined(MODULE_EXAMPLE_KIT_FILE)
    return tb_module_registry_load(program->modules, MODULE_EXAMPLE_KIT_FILE,
                                   TB_LIBRARY_SEARCH_APPLICATION, error);
#else
    return tb_module_registry_add(program->modules, tb_module_kit(), error);
#endif
}

/* ---------------------------------------------------------------------------
 * The tour: each entry the kit added, used by its name.
 * ------------------------------------------------------------------------- */

static void count_draw(tb_app *app, tb_screen *screen, void *user)
{
    int *const draws = user;

    (void)app;
    (void)screen;
    (*draws)++;
}

/* The profile: run a program of it for two frames, on a terminal that is
 * not a real one, so that the tour runs anywhere. */
static bool tour_profile(const tb_command_call *call, const host *program)
{
    const tb_terminal_virtual_options options = {TB_TERMINAL_OPTIONS_INIT, 40, 10};
    const tb_app_profile *const board = tb_app_profiles_find(program->profiles, KIT_PROFILE);
    tb_terminal *terminal = NULL;
    int draws = 0;
    int status = EXIT_FAILURE;

    if (board == NULL)
    {
        return false;
    }
    tb_terminal_open_virtual(&options, &terminal);
    tb_terminal_feed(terminal, "abc", 3);
    status = tb_app_run(&(tb_app_desc){.name = "module",
                                       .profile = board,
                                       .callbacks = {.terminal_draw = count_draw, .user = &draws},
                                       .frames = 2,
                                       .terminal = terminal},
                        NULL);
    tb_terminal_close(terminal);
    (void)tb_command_print(call, "profile    %s: \"%s\", ran %d frames\n", board->name,
                           board->title, draws);
    return status == EXIT_SUCCESS && draws == 2;
}

/* The component and its behavior: a scene whose actor carries the
 * component runs on the stack, and the behavior turns the actor. */
static bool tour_component(const tb_command_call *call, const host *program)
{
    tb_scene *scene = NULL;
    double turns = 0.0;

    if (tb_data_find_type(program->data, KIT_COMPONENT) == NULL ||
        tb_scene_load(program->data, program->vfs, SCENE_PATH, NULL, &scene, NULL) != TB_SCENE_OK)
    {
        return false;
    }
    if (tb_scene_stack_push(program->scenes, scene) != TB_SCENE_OK)
    {
        tb_scene_destroy(scene);
        return false;
    }
    tb_scene_stack_update(program->scenes, 0.25);
    tb_scene_stack_update(program->scenes, 0.25);
    const kit_spinner_state *const spinner =
        tb_actor_behavior_state(scene, tb_scene_find(scene, "dial"), KIT_COMPONENT);
    if (spinner != NULL)
    {
        turns = spinner->turns;
    }
    /* The scene goes before the module can: it runs the module's code. */
    (void)tb_scene_stack_pop(program->scenes);
    (void)tb_command_print(call, "component  %s: its actor turned %.1f times in half a second\n",
                           KIT_COMPONENT, turns);
    return turns > 0.99 && turns < 1.01;
}

/* The format: a file of its first version is migrated as it loads, and is
 * written at the format's version. */
static bool tour_format(const tb_command_call *call, const host *program)
{
    static const char old[] =
        "{\"format\":\"" KIT_FORMAT "\",\"version\":1,\"name\":\"groceries\",\"count\":3}";
    tb_data_document *notes = NULL;
    tb_stream written = {0};
    size_t length = 0;
    bool migrated = false;

    if (tb_data_load(program->data, old, sizeof(old) - 1, NULL, &notes, NULL) != TB_DATA_OK)
    {
        return false;
    }
    const tb_data_node *const title = tb_data_get(tb_data_root(notes), "title");
    tb_stream_open_buffer(NULL, &written);
    if (title != NULL && tb_data_save(notes, &written) == TB_DATA_OK)
    {
        (void)tb_stream_buffer_bytes(&written, &length);
        (void)tb_command_print(call,
                               "format     %s: \"%s\" read from version %d, written as %d in "
                               "%d bytes\n",
                               KIT_FORMAT, tb_data_string(title, NULL),
                               (int)tb_data_document_file_version(notes), KIT_FORMAT_VERSION,
                               (int)length);
        migrated = tb_str_equal(tb_data_string(title, NULL), "groceries");
    }
    (void)tb_stream_close(&written);
    /* A document goes before its format can. */
    tb_data_document_destroy(notes);
    return migrated;
}

/* The kind of widget: a layout file names it, and a widget of it is
 * built, laid out and drawn. The look: the GUI is drawn by it. */
static bool tour_gui(const tb_command_call *call, const host *program)
{
    static const char layout[] =
        "{\"format\": \"badger-gui\", \"version\": 1, \"root\": "
        "{\"kind\": \"" KIT_WIDGET "\", \"properties\": {\"value\": 0.5}}}";
    tb_widget meter = {0};
    tb_gui_value value = {0};
    bool built = false;
    bool drawn_by_look = false;

    if (tb_gui_load(tb_gui_root(program->gui), layout, sizeof(layout) - 1, NULL, &meter, NULL) ==
        TB_GUI_FILE_OK)
    {
        (void)tb_grid(meter, NULL);
        tb_gui_update(program->gui, 1.0 / 60.0);
        built = tb_widget_get(meter, "value", &value);
        (void)tb_command_print(call, "widget     %s: value %.1f, %.0f by %.0f units\n", KIT_WIDGET,
                               (double)value.number, (double)tb_widget_rect(meter).width,
                               (double)tb_widget_rect(meter).height);
        /* A widget goes before its kind can. */
        tb_widget_destroy(meter);
    }
    if (tb_gui_set_look(program->gui, KIT_LOOK, TB_GUI_APPEARANCE_DARK))
    {
        tb_gui_update(program->gui, 1.0 / 60.0);
        drawn_by_look = true;
        (void)tb_command_print(call, "look       %s: \"%s\"\n", KIT_LOOK,
                               tb_gui_look_of(program->gui)->title);
        /* Another look is set before the kit's can go. */
        (void)tb_gui_set_look(program->gui, TB_GUI_DEFAULT_LOOK, TB_GUI_APPEARANCE_DARK);
    }
    return built && drawn_by_look;
}

/* The native library of Ruby: a script requires it by the module's name,
 * and makes and turns a dial whose methods are the kit's C. The state is
 * destroyed after, as it must be before the kit can be unloaded. */
static bool tour_ruby(const tb_command_call *call, const host *program)
{
    static const char source[] = "require(\"" KIT_RUBY_LIBRARY "\")\n"
                                 "dial = Kit::Dial.new(2.0)\n"
                                 "dial.turn(0.25)\n"
                                 "turns = dial.turn(0.25)\n"
                                 "if turns != 1.0\n"
                                 "  raise(Badger::Error, \"the dial turned #{turns} times\")\n"
                                 "end\n";
    tb_script_config config = TB_SCRIPT_CONFIG_INIT;
    tb_script *script = NULL;
    bool turned = false;

    config.vfs = program->vfs;
    config.libraries = program->ruby;
    if (tb_script_create(&config, &script) != TB_SCRIPT_OK)
    {
        return false;
    }
    if (tb_script_eval(script, "tour.rb", source, sizeof(source) - 1) == TB_SCRIPT_OK)
    {
        turned = true;
        (void)tb_command_print(call, "ruby       %s: required as \"%s\", turned 1.0 times\n",
                               KIT_RUBY_CLASS, KIT_RUBY_LIBRARY);
    }
    else
    {
        tb_command_error(call, "%s", tb_script_last_error(script)->message);
    }
    tb_script_destroy(script);
    return turned;
}

/* The program's default command. The kit's own command is run by the
 * command line, as this one is: `module kit-greet`. */
static int tour(const tb_command_call *call)
{
    const host *const program = call->context;
    const tb_module *const kit = tb_module_registry_find(program->modules, KIT_MODULE_NAME);
    const bool loaded = tb_module_registry_is_dynamic(program->modules, KIT_MODULE_NAME);

    (void)tb_command_print(call, "module     %s %s, %s\n", kit->name, kit->version,
                           loaded ? "loaded from its shared library" : "linked in");
    if (!tour_profile(call, program) || !tour_component(call, program) ||
        !tour_format(call, program) || !tour_gui(call, program) || !tour_ruby(call, program))
    {
        tb_command_error(call, "an entry of the kit did not do its work");
        return EXIT_FAILURE;
    }
    (void)tb_command_print(call, "command    %s: run it as `%s %s badger`\n", KIT_COMMAND,
                           call->program->name, KIT_COMMAND);
    return EXIT_SUCCESS;
}

/* Whether nothing of the kit is in any registry. */
static bool nothing_of_the_kit(const host *program)
{
    return tb_app_profiles_find(program->profiles, KIT_PROFILE) == NULL &&
           tb_data_find_type(program->data, KIT_COMPONENT) == NULL &&
           tb_data_find_type(program->data, KIT_NOTES_TYPE) == NULL &&
           tb_command_find(program->commands, KIT_COMMAND) == NULL &&
           tb_gui_find_class(program->gui, KIT_WIDGET) == NULL &&
           tb_gui_find_look(program->gui, KIT_LOOK) == NULL &&
           tb_script_libraries_find(program->ruby, KIT_RUBY_LIBRARY) == NULL;
}

int main(int count, char **values)
{
    const tb_command_program described = {.name = "module",
                                          .version = "1.0.0",
                                          .description =
                                              "Takes a native module, and uses what it adds.",
                                          .default_command = "tour"};
    host program = {0};
    tb_module_error error = TB_MODULE_ERROR_INIT;
    int status = EXIT_FAILURE;

    if (!host_open(&program) || !nothing_of_the_kit(&program))
    {
        (void)tb_fmt_print_error("module: the program's registries could not be made\n");
        goto close;
    }
    (void)tb_command_register(program.commands,
                              &(tb_command){.name = "tour",
                                            .summary = "Use each entry the module added.",
                                            .run = tour,
                                            .context = &program,
                                            .version = 1});
    if (host_take_kit(&program, &error) != TB_MODULE_OK)
    {
        (void)tb_fmt_print_error("module: %s\n", error.message);
        goto close;
    }
    /* The command line finds the kit's command as it finds the program's. */
    status = tb_command_main(program.commands, &described, (size_t)count,
                             (const char *const *)values, NULL);

    /* Everything loaded is reloaded: the kit takes away what it added and
     * adds it again, and a kit loaded from its library is read again from
     * its file. Unloaded, it leaves nothing. */
    if (tb_module_registry_reload(program.modules, KIT_MODULE_NAME, &error) != TB_MODULE_OK ||
        tb_command_find(program.commands, KIT_COMMAND) == NULL ||
        tb_module_registry_unload(program.modules, KIT_MODULE_NAME, &error) != TB_MODULE_OK)
    {
        (void)tb_fmt_print_error("module: %s\n", error.message);
        status = EXIT_FAILURE;
    }
    else if (!nothing_of_the_kit(&program))
    {
        (void)tb_fmt_print_error("module: the kit left an entry behind\n");
        status = EXIT_FAILURE;
    }

close:
    if (!host_close(&program))
    {
        (void)tb_fmt_print_error("module: a module refused to unload\n");
        status = EXIT_FAILURE;
    }
    return status;
}
