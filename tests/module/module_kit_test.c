/* A native module from outside the engine that adds one entry to each
 * registry its host lends it: an application profile, a component type and
 * its behavior, a file format with a migration, a command, a kind of widget
 * and a look. The module is examples/module/kit.c, which includes the
 * public headers alone, compiled into this program as its own sources are.
 *
 * Each entry is in its registry after the load and does its work; the
 * module refuses to unload while its host uses one; unloaded, every entry
 * is gone; and it is taken again, twice over, with nothing left allocated.
 * The same checks run on the module loaded from its shared library in
 * module_kit_shared_test.c. Here too are the removals a module unloads by,
 * each on its own: a format of the data model, and a behavior of a scene
 * stack. A GUI's are in gui/gui_unregister_test.c. */
#include "module_kit.h"

#include "kit.h"

#include "badger/cli.h"
#include "badger/memory.h"
#include "badger/str.h"
#include "badger/stream.h"
#include "badger/terminal.h"

#include "badger/test.h"

#include <stdlib.h>
#include <string.h>

/* The kit, linked into this program. */
TB_MODULE_DECLARE(kit);

/* Whether a sentence holds some words. */
static bool mentions(const char *sentence, const char *words)
{
    return tb_str_find(sentence, 0, TB_STR_END, words) != TB_STR_NOT_FOUND;
}

/* ---------------------------------------------------------------------------
 * A VFS of one scene, in memory: an actor with the kit's component.
 * ------------------------------------------------------------------------- */

#define KIT_SCENE_FILE "Game/board.scene.json"
#define KIT_SCENE_PATH "/" KIT_SCENE_FILE

static const char kit_scene_text[] =
    "{\"format\":\"badger-scene\",\"version\":1,\"id\":\"board\",\"actors\":{"
    "\"dial\":{\"components\":{\"transform\":{},\"" KIT_COMPONENT "\":{\"speed\":2.0}}}}}";

static bool is_the_scene(const char *name, size_t length)
{
    return length == sizeof(KIT_SCENE_FILE) - 1 && memcmp(name, KIT_SCENE_FILE, length) == 0;
}

static tb_vfs_result scene_open(void *state, const char *name, size_t length,
                                const tb_allocator *allocator, tb_stream *stream)
{
    (void)state;
    if (!is_the_scene(name, length))
    {
        return TB_VFS_NOT_FOUND;
    }
    tb_stream_open_memory(kit_scene_text, sizeof(kit_scene_text) - 1, allocator, stream);
    return TB_VFS_OK;
}

static tb_vfs_result scene_query(void *state, const char *name, size_t length, tb_vfs_info *info)
{
    (void)state;
    if (!is_the_scene(name, length))
    {
        return TB_VFS_NOT_FOUND;
    }
    *info = TB_LITERAL(tb_vfs_info){.kind = TB_VFS_FILE, .size = sizeof(kit_scene_text) - 1};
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

/* ---------------------------------------------------------------------------
 * The host.
 * ------------------------------------------------------------------------- */

void kit_host_open(kit_host *host)
{
    *host = TB_LITERAL(kit_host){.profiles = tb_app_profiles_create(),
                                 .data = tb_data_registry_create(NULL),
                                 .scenes = tb_scene_stack_create(),
                                 .commands = tb_command_registry_create(),
                                 /* A GUI with no window, and no font: nothing here draws text. */
                                 .gui = tb_gui_create(TB_TEMPORARY_ZERO(tb_gui_options)),
                                 .ruby = tb_script_libraries_create(),
                                 .vfs = tb_vfs_create(NULL)};
    TB_TEST_REQUIRE_UINT(tb_data_register_engine(host->data), ==, TB_DATA_OK);
    TB_TEST_REQUIRE_UINT(
        tb_vfs_mount(host->vfs, "", 0, TB_LITERAL(tb_vfs_source){.functions = &scene_source}, 0),
        ==, TB_VFS_OK);
    tb_gui_resize(host->gui, 640, 480, 1.0f);
    host->modules = tb_module_registry_create(TB_TEMPORARY(
        tb_module_host, .gui = host->gui, .profiles = host->profiles, .data = host->data,
        .scenes = host->scenes, .commands = host->commands, .ruby = host->ruby));
}

void kit_host_close(kit_host *host)
{
    TB_TEST_EXPECT_UINT(tb_module_registry_destroy(host->modules), ==, 0);
    tb_gui_destroy(host->gui);
    tb_command_registry_destroy(host->commands);
    tb_scene_stack_destroy(host->scenes);
    tb_data_registry_destroy(host->data);
    tb_app_profiles_destroy(host->profiles);
    tb_script_libraries_destroy(host->ruby);
    tb_vfs_destroy(host->vfs);
    *host = TB_LITERAL(kit_host){0};
}

static tb_module_result take_linked(tb_module_registry *modules, tb_module_error *error)
{
    return tb_module_registry_add(modules, tb_module_kit(), error);
}

/* How many entries each registry holds. */
typedef struct kit_counts
{
    size_t profiles;
    size_t types;
    size_t commands;
    size_t kinds;
    size_t looks;
    size_t libraries;
} kit_counts;

static kit_counts count_entries(const kit_host *host)
{
    return TB_LITERAL(kit_counts){.profiles = tb_app_profiles_count(host->profiles),
                                  .types = tb_data_type_count(host->data),
                                  .commands = tb_command_count(host->commands),
                                  .kinds = tb_gui_class_count(host->gui),
                                  .looks = tb_gui_look_count(host->gui),
                                  .libraries = tb_script_libraries_count(host->ruby)};
}

static void expect_counts(const kit_host *host, kit_counts expected)
{
    const kit_counts now = count_entries(host);

    TB_TEST_EXPECT_UINT(now.profiles, ==, expected.profiles);
    TB_TEST_EXPECT_UINT(now.types, ==, expected.types);
    TB_TEST_EXPECT_UINT(now.commands, ==, expected.commands);
    TB_TEST_EXPECT_UINT(now.kinds, ==, expected.kinds);
    TB_TEST_EXPECT_UINT(now.looks, ==, expected.looks);
    TB_TEST_EXPECT_UINT(now.libraries, ==, expected.libraries);
}

/* ---------------------------------------------------------------------------
 * Each entry, used.
 * ------------------------------------------------------------------------- */

/* What a command wrote. */
typedef struct captured
{
    char text[512];
    size_t length;
} captured;

static void capture(void *context, const char *bytes, size_t length)
{
    captured *const into = (captured *)context;
    const size_t room = sizeof(into->text) - 1 - into->length;
    const size_t taken = length < room ? length : room;

    memcpy(into->text + into->length, bytes, taken);
    into->length += taken;
    into->text[into->length] = '\0';
}

/* Run `host COMMAND WHO`, with what it writes captured. */
static int run_command(const kit_host *host, const char *command, const char *who, captured *output,
                       captured *errors)
{
    const tb_command_program program = {.name = "host", .version = "1.0.0"};
    const char *const arguments[] = {"host", command, who};
    const tb_command_io io = {
        .output = capture, .output_context = output, .error = capture, .error_context = errors};

    *output = TB_LITERAL(captured) TB_ZERO;
    *errors = TB_LITERAL(captured) TB_ZERO;
    return tb_command_main(host->commands, &program, TB_TEST_COUNT_OF(arguments), arguments, &io);
}

static void count_draw(tb_app *app, tb_screen *screen, void *user)
{
    int *const draws = (int *)user;

    (void)app;
    (void)screen;
    (*draws)++;
}

/* The profile is in the registry, and the runner runs a program of it: on
 * a virtual terminal, for two frames. */
static void check_profile(const kit_host *host)
{
    const tb_terminal_virtual_options options = {TB_TERMINAL_OPTIONS_INIT, 40, 10};
    const tb_app_profile *const board = tb_app_profiles_find(host->profiles, KIT_PROFILE);
    tb_terminal *terminal = NULL;
    int draws = 0;

    TB_TEST_REQUIRE_POINTER(board, !=, NULL);
    TB_TEST_EXPECT_STRING(board->title, ==, "Board");
    TB_TEST_EXPECT_UINT(board->front, ==, TB_APP_FRONT_TERMINAL);
    tb_terminal_open_virtual(&options, &terminal);
    TB_TEST_REQUIRE_POINTER(terminal, !=, NULL);
    tb_terminal_feed(terminal, "abc", 3);
    const tb_app_desc desc = {.name = "kit_test",
                              .profile = board,
                              .callbacks = {.terminal_draw = count_draw, .user = &draws},
                              .frames = 2,
                              .terminal = terminal};
    TB_TEST_EXPECT_INT(tb_app_run(&desc, NULL), ==, 0);
    TB_TEST_EXPECT_INT(draws, ==, 2);
    tb_terminal_close(terminal);
}

/* The component is a type of the data model, a scene that carries it
 * loads, and on the stack the behavior turns its actor. The scene is left
 * on the stack. */
static void check_component_runs(const kit_host *host)
{
    const tb_data_type *const type = tb_data_find_type(host->data, KIT_COMPONENT);
    tb_data_type_info described = {0};
    tb_scene *scene = NULL;

    TB_TEST_REQUIRE_POINTER(type, !=, NULL);
    tb_data_type_describe(type, &described);
    TB_TEST_EXPECT_UINT(described.role, ==, TB_DATA_ROLE_COMPONENT);
    TB_TEST_EXPECT_STRING(described.origin, ==, "kit");
    TB_TEST_REQUIRE_UINT(tb_scene_load(host->data, host->vfs, KIT_SCENE_PATH, NULL, &scene, NULL),
                         ==, TB_SCENE_OK);
    TB_TEST_REQUIRE_UINT(tb_scene_stack_push(host->scenes, scene), ==, TB_SCENE_OK);
    const tb_actor dial = tb_scene_find(scene, "dial");
    TB_TEST_REQUIRE(tb_scene_alive(scene, dial));
    const kit_spinner_state *const spinner =
        (const kit_spinner_state *)tb_actor_behavior_state(scene, dial, KIT_COMPONENT);
    TB_TEST_REQUIRE_POINTER(spinner, !=, NULL);
    TB_TEST_EXPECT_FLOAT(spinner->speed, ==, 2.0);
    tb_scene_stack_update(host->scenes, 0.25);
    tb_scene_stack_update(host->scenes, 0.25);
    TB_TEST_EXPECT_FLOAT(spinner->turns, ==, 1.0);
    TB_TEST_EXPECT_UINT(spinner->updates, ==, 2);
}

static const char notes_of_version_1[] =
    "{\"format\":\"" KIT_FORMAT "\",\"version\":1,\"name\":\"groceries\",\"count\":3}";

/* A file of the format's first version is migrated as it loads, written at
 * the format's version, and read back the same. */
static void check_format_migrates_and_round_trips(const kit_host *host)
{
    tb_data_document *loaded = NULL;
    tb_data_document *again = NULL;
    tb_stream written = {0};
    size_t length = 0;

    TB_TEST_REQUIRE_UINT(tb_data_load(host->data, notes_of_version_1,
                                      sizeof(notes_of_version_1) - 1, NULL, &loaded, NULL),
                         ==, TB_DATA_OK);
    TB_TEST_EXPECT_STRING(tb_data_document_format(loaded), ==, KIT_FORMAT);
    TB_TEST_EXPECT_INT(tb_data_document_file_version(loaded), ==, 1);
    /* The migration renamed what version 1 called a name. */
    TB_TEST_EXPECT_POINTER(tb_data_get(tb_data_root(loaded), "name"), ==, NULL);
    TB_TEST_REQUIRE_POINTER(tb_data_get(tb_data_root(loaded), "title"), !=, NULL);
    TB_TEST_EXPECT_STRING(tb_data_string(tb_data_get(tb_data_root(loaded), "title"), NULL), ==,
                          "groceries");
    TB_TEST_EXPECT_INT(tb_data_int(tb_data_get(tb_data_root(loaded), "count")), ==, 3);

    tb_stream_open_buffer(NULL, &written);
    TB_TEST_REQUIRE_UINT(tb_data_save(loaded, &written), ==, TB_DATA_OK);
    const char *const text = (const char *)tb_stream_buffer_bytes(&written, &length);
    TB_TEST_REQUIRE_UINT(tb_data_load(host->data, text, length, NULL, &again, NULL), ==,
                         TB_DATA_OK);
    TB_TEST_EXPECT_INT(tb_data_document_file_version(again), ==, KIT_FORMAT_VERSION);
    TB_TEST_EXPECT_STRING(tb_data_string(tb_data_get(tb_data_root(again), "title"), NULL), ==,
                          "groceries");
    TB_TEST_EXPECT_INT(tb_data_int(tb_data_get(tb_data_root(again), "count")), ==, 3);
    (void)tb_stream_close(&written);
    /* No document of the format outlives the check: the format may go. */
    tb_data_document_destroy(again);
    tb_data_document_destroy(loaded);
}

/* The command is found by the program's command line, and runs. */
static void check_command(const kit_host *host)
{
    captured output = TB_ZERO;
    captured errors = TB_ZERO;

    TB_TEST_REQUIRE_POINTER(tb_command_find(host->commands, KIT_COMMAND), !=, NULL);
    TB_TEST_EXPECT_INT(run_command(host, KIT_COMMAND, "badger", &output, &errors), ==,
                       EXIT_SUCCESS);
    TB_TEST_EXPECT_STRING(output.text, ==, "hello, badger, from the kit\n");
    TB_TEST_EXPECT_STRING(errors.text, ==, "");
    /* It is in the program's help, with the commands the program had. */
    TB_TEST_EXPECT_INT(run_command(host, "help", KIT_COMMAND, &output, &errors), ==, EXIT_SUCCESS);
    TB_TEST_EXPECT(mentions(output.text, "WHO"));
}

static const char meter_layout[] =
    "{\"format\": \"badger-gui\", \"version\": 1, \"root\": "
    "{\"kind\": \"" KIT_WIDGET "\", \"properties\": {\"value\": 0.5}}}";

/* The kind is found by its name, as a layout file names it: a widget of it
 * is built, has its property and its role, and is laid out and drawn.
 * Returns the widget, alive. */
static tb_widget check_widget(const kit_host *host)
{
    const tb_widget_class *const kind = tb_gui_find_class(host->gui, KIT_WIDGET);
    tb_widget meter = {0};
    tb_gui_file_error error = TB_ZERO;
    tb_gui_value value = TB_ZERO;

    TB_TEST_REQUIRE_POINTER(kind, !=, NULL);
    TB_TEST_EXPECT_UINT(tb_gui_class_widget_count(host->gui, kind), ==, 0);
    TB_TEST_EXPECT_UINT(tb_gui_load(tb_gui_root(host->gui), meter_layout, sizeof(meter_layout) - 1,
                                    "meter.gui.json", &meter, &error),
                        ==, TB_GUI_FILE_OK);
    TB_TEST_CONTEXT("%s: %s", error.path, error.reason);
    TB_TEST_REQUIRE(tb_widget_alive(meter));
    TB_TEST_EXPECT_POINTER(tb_widget_class_of(meter), ==, kind);
    TB_TEST_EXPECT_UINT(tb_gui_class_widget_count(host->gui, kind), ==, 1);
    TB_TEST_REQUIRE(tb_widget_get(meter, "value", &value));
    TB_TEST_EXPECT_FLOAT(value.number, ==, 0.5f);
    TB_TEST_EXPECT_UINT(tb_widget_role(meter), ==, TB_GUI_ROLE_PROGRESS);
    /* An update lays it out by what its kind measures, and draws it. */
    TB_TEST_REQUIRE(tb_grid(meter, NULL));
    tb_gui_update(host->gui, 1.0 / 60.0);
    TB_TEST_EXPECT_FLOAT(tb_widget_rect(meter).width, ==, 120.0f);
    TB_TEST_EXPECT_FLOAT(tb_widget_rect(meter).height, ==, 12.0f);
    return meter;
}

/* The look is found by its name, and the GUI is drawn by it. It is left
 * the GUI's look. */
static void check_look(const kit_host *host)
{
    const tb_gui_look *const slate = tb_gui_find_look(host->gui, KIT_LOOK);

    TB_TEST_REQUIRE_POINTER(slate, !=, NULL);
    TB_TEST_EXPECT_STRING(slate->title, ==, "Slate");
    TB_TEST_REQUIRE(tb_gui_set_look(host->gui, KIT_LOOK, TB_GUI_APPEARANCE_DARK));
    TB_TEST_EXPECT_POINTER(tb_gui_look_of(host->gui), ==, slate);
    TB_TEST_EXPECT_FLOAT(tb_gui_theme(host->gui)->colors[TB_UI_COLOR_WINDOW].x, ==, 0.12f);
    tb_gui_update(host->gui, 1.0 / 60.0);
}

/* The native library is required by its name from a script, which makes
 * a dial in C, turns it and reads it, and rescues the kit's error. Returns
 * the state, which holds the library until it is destroyed. */
static tb_script *check_ruby(const kit_host *host)
{
    static const char source[] = "required = require(\"" KIT_RUBY_LIBRARY "\")\n"
                                 "if required != true\n"
                                 "  raise(Badger::Error, \"the first require is true\")\n"
                                 "end\n"
                                 "dial = Kit::Dial.new(2.0)\n"
                                 "dial.turn(0.25)\n"
                                 "turns = dial.turn(0.25)\n"
                                 "if turns != 1.0 || dial.turns != 1.0\n"
                                 "  raise(Badger::Error, \"the dial turned #{turns} times\")\n"
                                 "end\n"
                                 "begin\n"
                                 "  Kit::Dial.new(-1.0)\n"
                                 "  raise(Badger::Error, \"a speed below zero is refused\")\n"
                                 "rescue Kit::Error => error\n"
                                 "  if !error.message.include?(\"below zero\")\n"
                                 "    raise(Badger::Error, error.message)\n"
                                 "  end\n"
                                 "end\n";
    tb_script_config config = TB_SCRIPT_CONFIG_INIT;
    tb_script *script = NULL;

    TB_TEST_REQUIRE_POINTER(tb_script_libraries_find(host->ruby, KIT_RUBY_LIBRARY), !=, NULL);
    config.vfs = host->vfs;
    config.libraries = host->ruby;
    TB_TEST_REQUIRE_UINT(tb_script_create(&config, &script), ==, TB_SCRIPT_OK);
    const tb_script_result result = tb_script_eval(script, "kit.rb", source, sizeof(source) - 1);
    TB_TEST_CONTEXT("%s: %s", tb_script_last_error(script)->class_name,
                    tb_script_last_error(script)->message);
    TB_TEST_EXPECT_UINT(result, ==, TB_SCRIPT_OK);
    TB_TEST_EXPECT_UINT(tb_script_libraries_users(host->ruby, KIT_RUBY_LIBRARY), ==, 1);
    return script;
}

/* The kit refuses to unload, saying what the host must do, and is still
 * in the registry with what it added. */
static void expect_busy(const kit_host *host, const char *why)
{
    tb_module_error error = TB_MODULE_ERROR_INIT;

    TB_TEST_CONTEXT("%s", why);
    TB_TEST_EXPECT_UINT(tb_module_registry_unload(host->modules, KIT_MODULE_NAME, &error), ==,
                        TB_MODULE_BUSY);
    TB_TEST_EXPECT(mentions(error.message, KIT_MODULE_NAME ": "));
    TB_TEST_EXPECT(mentions(error.message, why));
    TB_TEST_EXPECT_UINT(tb_module_registry_count(host->modules), ==, 1);
    TB_TEST_EXPECT_POINTER(tb_app_profiles_find(host->profiles, KIT_PROFILE), !=, NULL);
    TB_TEST_EXPECT_POINTER(tb_command_find(host->commands, KIT_COMMAND), !=, NULL);
    TB_TEST_EXPECT_POINTER(tb_gui_find_class(host->gui, KIT_WIDGET), !=, NULL);
    TB_TEST_EXPECT_POINTER(tb_gui_find_look(host->gui, KIT_LOOK), !=, NULL);
    TB_TEST_EXPECT_POINTER(tb_data_find_type(host->data, KIT_COMPONENT), !=, NULL);
    TB_TEST_EXPECT_POINTER(tb_script_libraries_find(host->ruby, KIT_RUBY_LIBRARY), !=, NULL);
}

/* Nothing of the kit is in any registry, and what named an entry of it no
 * longer finds one. */
static void expect_nothing_of_the_kit(const kit_host *host)
{
    tb_data_document *loaded = NULL;
    tb_widget meter = {0};
    tb_gui_file_error error = TB_ZERO;
    captured output = TB_ZERO;
    captured errors = TB_ZERO;

    TB_TEST_EXPECT_POINTER(tb_module_registry_find(host->modules, KIT_MODULE_NAME), ==, NULL);
    TB_TEST_EXPECT_POINTER(tb_app_profiles_find(host->profiles, KIT_PROFILE), ==, NULL);
    TB_TEST_EXPECT_POINTER(tb_data_find_type(host->data, KIT_COMPONENT), ==, NULL);
    TB_TEST_EXPECT_POINTER(tb_data_find_type(host->data, KIT_NOTES_TYPE), ==, NULL);
    TB_TEST_EXPECT_UINT(tb_scene_stack_remove_behavior(host->scenes, KIT_COMPONENT), ==,
                        TB_SCENE_NOT_FOUND);
    /* A file of the format is a file of a format nobody registered. */
    TB_TEST_EXPECT_UINT(tb_data_load(host->data, notes_of_version_1, sizeof(notes_of_version_1) - 1,
                                     NULL, &loaded, NULL),
                        ==, TB_DATA_INVALID);
    TB_TEST_EXPECT_POINTER(loaded, ==, NULL);
    TB_TEST_EXPECT_POINTER(tb_command_find(host->commands, KIT_COMMAND), ==, NULL);
    TB_TEST_EXPECT_INT(run_command(host, KIT_COMMAND, "badger", &output, &errors), ==,
                       TB_CLI_EXIT_USAGE);
    TB_TEST_EXPECT(mentions(errors.text, "unknown command"));
    TB_TEST_EXPECT_POINTER(tb_gui_find_class(host->gui, KIT_WIDGET), ==, NULL);
    TB_TEST_EXPECT_UINT(tb_gui_load(tb_gui_root(host->gui), meter_layout, sizeof(meter_layout) - 1,
                                    NULL, &meter, &error),
                        ==, TB_GUI_FILE_INVALID);
    TB_TEST_EXPECT(mentions(error.reason, "unknown kind"));
    TB_TEST_EXPECT_POINTER(tb_gui_find_look(host->gui, KIT_LOOK), ==, NULL);
    TB_TEST_EXPECT(!tb_gui_set_look(host->gui, KIT_LOOK, TB_GUI_APPEARANCE_DARK));
    TB_TEST_EXPECT_POINTER(tb_script_libraries_find(host->ruby, KIT_RUBY_LIBRARY), ==, NULL);
}

void kit_check_every_entry(kit_take_function *take, bool dynamic)
{
    kit_host host = {0};
    tb_module_error error = TB_MODULE_ERROR_INIT;

    kit_host_open(&host);
    const kit_counts before = count_entries(&host);
    expect_nothing_of_the_kit(&host);

    TB_TEST_REQUIRE_UINT(take(host.modules, &error), ==, TB_MODULE_OK);
    TB_TEST_CONTEXT("%s", error.message);
    const tb_module *const kit = tb_module_registry_find(host.modules, KIT_MODULE_NAME);
    TB_TEST_REQUIRE_POINTER(kit, !=, NULL);
    TB_TEST_EXPECT_STRING(kit->version, ==, KIT_MODULE_VERSION);
    TB_TEST_EXPECT_UINT(kit->abi, ==, TB_ABI_VERSION);
    TB_TEST_EXPECT(tb_module_registry_is_dynamic(host.modules, KIT_MODULE_NAME) == dynamic);
    /* One profile, two types (the component and the format's root), one
     * command, one kind, one look and one native library more than the
     * engine's own. */
    expect_counts(&host, TB_LITERAL(kit_counts){.profiles = before.profiles + 1,
                                                .types = before.types + 2,
                                                .commands = before.commands + 1,
                                                .kinds = before.kinds + 1,
                                                .looks = before.looks + 1,
                                                .libraries = before.libraries + 1});

    check_profile(&host);
    check_format_migrates_and_round_trips(&host);
    check_command(&host);

    /* A widget of its kind is the kind's code and data in use. */
    const tb_widget meter = check_widget(&host);
    expect_busy(&host, "widgets of its kind " KIT_WIDGET " exist");
    tb_widget_destroy(meter);

    /* So is the look the GUI is drawn by. */
    check_look(&host);
    expect_busy(&host, "the GUI is drawn by its look " KIT_LOOK);
    TB_TEST_REQUIRE(tb_gui_set_look(host.gui, "classic", TB_GUI_APPEARANCE_DARK));

    /* So is a script state that required its native library, which holds
     * classes whose methods are the kit's code. */
    tb_script *const script = check_ruby(&host);
    expect_busy(&host, "a script state required its library " KIT_RUBY_LIBRARY);
    tb_script_destroy(script);
    TB_TEST_EXPECT_UINT(tb_script_libraries_users(host.ruby, KIT_RUBY_LIBRARY), ==, 0);

    /* And a scene that runs its behavior. */
    check_component_runs(&host);
    expect_busy(&host, "a scene on the stack runs its behavior of " KIT_COMPONENT);
    TB_TEST_REQUIRE(tb_scene_stack_pop(host.scenes));

    /* Let go of, it unloads, and takes every entry with it. */
    TB_TEST_EXPECT_UINT(tb_module_registry_unload(host.modules, KIT_MODULE_NAME, &error), ==,
                        TB_MODULE_OK);
    TB_TEST_CONTEXT("%s", error.message);
    TB_TEST_EXPECT_UINT(tb_module_registry_count(host.modules), ==, 0);
    expect_nothing_of_the_kit(&host);
    expect_counts(&host, before);
    /* The GUI goes on without it. */
    tb_gui_update(host.gui, 1.0 / 60.0);
    kit_host_close(&host);
}

/* Each entry of the kit is where it is looked for. */
static void expect_the_kit(const kit_host *host)
{
    TB_TEST_EXPECT_POINTER(tb_module_registry_find(host->modules, KIT_MODULE_NAME), !=, NULL);
    TB_TEST_EXPECT_POINTER(tb_app_profiles_find(host->profiles, KIT_PROFILE), !=, NULL);
    TB_TEST_EXPECT_POINTER(tb_data_find_type(host->data, KIT_COMPONENT), !=, NULL);
    TB_TEST_EXPECT_POINTER(tb_data_find_type(host->data, KIT_NOTES_TYPE), !=, NULL);
    TB_TEST_EXPECT_POINTER(tb_command_find(host->commands, KIT_COMMAND), !=, NULL);
    TB_TEST_EXPECT_POINTER(tb_gui_find_class(host->gui, KIT_WIDGET), !=, NULL);
    TB_TEST_EXPECT_POINTER(tb_gui_find_look(host->gui, KIT_LOOK), !=, NULL);
}

void kit_check_reloading(kit_take_function *take)
{
    kit_host host = {0};
    tb_module_error error = TB_MODULE_ERROR_INIT;

    kit_host_open(&host);
    /* Once before counting, so that each registry has grown room for the
     * kit's entries, and the GUI for what it draws, which they keep. */
    TB_TEST_REQUIRE_UINT(take(host.modules, &error), ==, TB_MODULE_OK);
    check_command(&host);
    check_format_migrates_and_round_trips(&host);
    tb_script_destroy(check_ruby(&host));
    tb_gui_update(host.gui, 1.0 / 60.0);
    TB_TEST_REQUIRE_UINT(tb_module_registry_unload(host.modules, KIT_MODULE_NAME, &error), ==,
                         TB_MODULE_OK);
    const kit_counts before = count_entries(&host);
    const size_t allocated = tb_memory_allocation_count();

    TB_TEST_REQUIRE_UINT(take(host.modules, &error), ==, TB_MODULE_OK);
    for (int round = 0; round < 2; round++)
    {
        TB_TEST_EXPECT_UINT(tb_module_registry_reload(host.modules, KIT_MODULE_NAME, &error), ==,
                            TB_MODULE_OK);
        TB_TEST_CONTEXT("%s", error.message);
        TB_TEST_EXPECT_UINT(tb_module_registry_count(host.modules), ==, 1);
        expect_the_kit(&host);
        /* What was loaded again works: its command, its format, and its
         * native library in a state made afterwards; and the GUI it took a
         * kind and a look from, and gave them to again, runs. */
        check_command(&host);
        check_format_migrates_and_round_trips(&host);
        tb_script_destroy(check_ruby(&host));
        tb_gui_update(host.gui, 1.0 / 60.0);
    }
    for (int round = 0; round < 2; round++)
    {
        TB_TEST_EXPECT_UINT(tb_module_registry_unload(host.modules, KIT_MODULE_NAME, &error), ==,
                            TB_MODULE_OK);
        expect_counts(&host, before);
        TB_TEST_EXPECT_UINT(take(host.modules, &error), ==, TB_MODULE_OK);
        TB_TEST_CONTEXT("%s", error.message);
        expect_the_kit(&host);
    }
    TB_TEST_EXPECT_UINT(tb_module_registry_unload(host.modules, KIT_MODULE_NAME, &error), ==,
                        TB_MODULE_OK);
    expect_counts(&host, before);
    /* Nothing the loads and unloads allocated is still allocated. */
    TB_TEST_EXPECT_UINT(tb_memory_allocation_count(), ==, allocated);
    kit_host_close(&host);
}

/* ---------------------------------------------------------------------------
 * The kit, linked in.
 * ------------------------------------------------------------------------- */

/* Benchmark M, statically: a module from outside adds a profile, a
 * component, a serializer, a command and a widget, each used, and takes
 * them away. */
TB_TEST(module_kit, a_module_linked_in_adds_one_entry_to_each_registry)
{
    kit_check_every_entry(take_linked, false);
}

/* Principle 9, for a module linked in: reloaded, it is as it was, and the
 * allocator holds nothing more. */
TB_TEST(module_kit, a_module_linked_in_is_reloaded_twice_and_leaks_nothing)
{
    kit_check_reloading(take_linked);
}

/* Each registry is optional in a host. A module that needs one it was not
 * lent refuses to load, names the registry in words its host can show, and
 * has added nothing to the registries it was lent. */
TB_TEST(module_kit, a_host_that_lends_too_little_is_told_which_registry_is_missing)
{
    static const char *const missing[] = {
        "no registry of profiles", "no data registry", "no scene stack",
        "no registry of commands", "no GUI",           "no registry of them"};
    kit_host host = {0};

    kit_host_open(&host);
    const kit_counts before = count_entries(&host);
    for (size_t index = 0; index < TB_TEST_COUNT_OF(missing); index++)
    {
        tb_module_host lent = {.gui = host.gui,
                               .profiles = host.profiles,
                               .data = host.data,
                               .scenes = host.scenes,
                               .commands = host.commands,
                               .ruby = host.ruby};
        tb_module_error error = TB_MODULE_ERROR_INIT;

        if (index == 0)
        {
            lent.profiles = NULL;
        }
        else if (index == 1)
        {
            lent.data = NULL;
        }
        else if (index == 2)
        {
            lent.scenes = NULL;
        }
        else if (index == 3)
        {
            lent.commands = NULL;
        }
        else if (index == 4)
        {
            lent.gui = NULL;
        }
        else
        {
            lent.ruby = NULL;
        }
        tb_module_registry *const modules = tb_module_registry_create(&lent);
        TB_TEST_CONTEXT("%s", missing[index]);
        TB_TEST_EXPECT_UINT(tb_module_registry_add(modules, tb_module_kit(), &error), ==,
                            TB_MODULE_REFUSED);
        TB_TEST_EXPECT(mentions(error.message, KIT_MODULE_NAME ": it adds "));
        TB_TEST_EXPECT(mentions(error.message, missing[index]));
        TB_TEST_EXPECT_UINT(tb_module_registry_count(modules), ==, 0);
        TB_TEST_EXPECT_UINT(tb_module_registry_destroy(modules), ==, 0);
        expect_counts(&host, before);
    }
    kit_host_close(&host);
}

static void plain_palette(tb_gui_appearance appearance, tb_ui_theme *palette)
{
    (void)appearance;
    (void)palette;
}

static void plain_styles(tb_theme *theme, const tb_ui_theme *palette, tb_gui_appearance appearance)
{
    (void)appearance;
    tb_theme_fill_tool(theme, palette);
}

/* A load that fails at its last entry takes back the entries before it,
 * and only those: here the program has a look of the kit's look's name, so
 * the kit's cannot be registered. The program's look stays the program's. */
TB_TEST(module_kit, a_load_that_fails_midway_leaves_nothing_behind)
{
    static const tb_gui_look taken = {
        .name = KIT_LOOK, .title = "Mine", .palette = plain_palette, .styles = plain_styles};
    kit_host host = {0};
    tb_module_error error = TB_MODULE_ERROR_INIT;

    kit_host_open(&host);
    TB_TEST_REQUIRE(tb_gui_register_look(host.gui, &taken));
    const kit_counts before = count_entries(&host);

    TB_TEST_EXPECT_UINT(tb_module_registry_add(host.modules, tb_module_kit(), &error), ==,
                        TB_MODULE_REFUSED);
    TB_TEST_EXPECT_STRING(error.message, ==,
                          KIT_MODULE_NAME ": a look named " KIT_LOOK " is registered already");
    TB_TEST_EXPECT_UINT(tb_module_registry_count(host.modules), ==, 0);
    expect_counts(&host, before);
    TB_TEST_EXPECT_POINTER(tb_app_profiles_find(host.profiles, KIT_PROFILE), ==, NULL);
    TB_TEST_EXPECT_POINTER(tb_data_find_type(host.data, KIT_COMPONENT), ==, NULL);
    TB_TEST_EXPECT_POINTER(tb_data_find_type(host.data, KIT_NOTES_TYPE), ==, NULL);
    TB_TEST_EXPECT_POINTER(tb_command_find(host.commands, KIT_COMMAND), ==, NULL);
    TB_TEST_EXPECT_POINTER(tb_gui_find_class(host.gui, KIT_WIDGET), ==, NULL);
    TB_TEST_EXPECT_UINT(tb_scene_stack_remove_behavior(host.scenes, KIT_COMPONENT), ==,
                        TB_SCENE_NOT_FOUND);
    TB_TEST_EXPECT_POINTER(tb_gui_find_look(host.gui, KIT_LOOK), ==, &taken);
    kit_host_close(&host);
}

/* ---------------------------------------------------------------------------
 * The removals a module unloads by, each on its own.
 * ------------------------------------------------------------------------- */

static int memo_migrations;

static void memo_from_1(tb_data_check *check, tb_data_node *root, void *context)
{
    (void)check;
    (void)root;
    (void)context;
    memo_migrations++;
}

/* A format is removed with its migrations, and its name is free again:
 * registered anew, it is the new format alone, and nothing calls the
 * migration that went. Its root type is another entry, and stays. */
TB_TEST(module_removal, a_format_is_removed_with_its_migrations)
{
    static const char memo_1[] = "{\"format\":\"memo\",\"version\":1,\"text\":\"hi\"}";
    tb_data_registry *const data = tb_data_registry_create(NULL);
    tb_data_type *type = NULL;
    tb_data_document *loaded = NULL;

    memo_migrations = 0;
    TB_TEST_REQUIRE_UINT(
        tb_data_define_type(data, TB_TEMPORARY(tb_data_type_info, .name = "memo_root"), &type), ==,
        TB_DATA_OK);
    TB_TEST_REQUIRE_UINT(tb_data_add_field(type, TB_TEMPORARY(tb_data_field_info, .name = "text",
                                                              .kind = TB_DATA_KIND_STRING)),
                         ==, TB_DATA_OK);
    TB_TEST_EXPECT_UINT(tb_data_remove_format(data, "memo"), ==, TB_DATA_NOT_FOUND);
    TB_TEST_REQUIRE_UINT(
        tb_data_define_format(data, TB_TEMPORARY(tb_data_format_info, .name = "memo", .version = 2,
                                                 .root_type = "memo_root")),
        ==, TB_DATA_OK);
    TB_TEST_REQUIRE_UINT(
        tb_data_define_format(data, TB_TEMPORARY(tb_data_format_info, .name = "other", .version = 1,
                                                 .root_type = "memo_root")),
        ==, TB_DATA_OK);
    TB_TEST_REQUIRE_UINT(tb_data_add_migration(data, "memo", 1, memo_from_1, NULL), ==, TB_DATA_OK);
    TB_TEST_REQUIRE_UINT(tb_data_load(data, memo_1, sizeof(memo_1) - 1, NULL, &loaded, NULL), ==,
                         TB_DATA_OK);
    TB_TEST_EXPECT_INT(memo_migrations, ==, 1);
    tb_data_document_destroy(loaded);

    TB_TEST_EXPECT_UINT(tb_data_remove_format(data, "memo"), ==, TB_DATA_OK);
    TB_TEST_EXPECT_UINT(tb_data_remove_format(data, "memo"), ==, TB_DATA_NOT_FOUND);
    TB_TEST_EXPECT_UINT(tb_data_load(data, memo_1, sizeof(memo_1) - 1, NULL, &loaded, NULL), ==,
                        TB_DATA_INVALID);
    TB_TEST_EXPECT_POINTER(tb_data_find_type(data, "memo_root"), ==, type);
    /* The format registered beside it is untouched. */
    TB_TEST_EXPECT_UINT(tb_data_add_migration(data, "other", 1, memo_from_1, NULL), ==,
                        TB_DATA_INVALID);
    TB_TEST_EXPECT_UINT(tb_data_add_migration(data, "memo", 1, memo_from_1, NULL), ==,
                        TB_DATA_NOT_FOUND);

    /* Its name is free: a format of one version, with nothing to migrate. */
    TB_TEST_REQUIRE_UINT(
        tb_data_define_format(data, TB_TEMPORARY(tb_data_format_info, .name = "memo", .version = 1,
                                                 .root_type = "memo_root")),
        ==, TB_DATA_OK);
    TB_TEST_REQUIRE_UINT(tb_data_load(data, memo_1, sizeof(memo_1) - 1, NULL, &loaded, NULL), ==,
                         TB_DATA_OK);
    TB_TEST_EXPECT_INT(memo_migrations, ==, 1);
    tb_data_document_destroy(loaded);
    tb_data_registry_destroy(data);
}

static int attachments_made;

static bool count_attach(void *context, tb_scene *scene, tb_actor actor, tb_data_node *component,
                         void **state)
{
    (void)context;
    (void)scene;
    (void)actor;
    (void)component;
    *state = NULL;
    attachments_made++;
    return true;
}

/* A behavior is taken off a stack by the component it serves. A scene on
 * the stack was given a copy of it and runs it until it is destroyed, so
 * the stack refuses while one does; with the scene gone it goes, and the
 * scenes put on afterwards are not served by it. */
TB_TEST(module_removal, a_behavior_is_taken_off_a_stack_once_no_scene_runs_it)
{
    const tb_scene_behavior counting = {.component = "transform", .attach = count_attach};
    const tb_scene_behavior other = {.component = "sprite", .attach = count_attach};
    kit_host host = {0};
    tb_scene *scene = NULL;
    tb_data_type *spinner = NULL;

    kit_host_open(&host);
    attachments_made = 0;
    TB_TEST_EXPECT_UINT(tb_scene_stack_remove_behavior(host.scenes, "transform"), ==,
                        TB_SCENE_NOT_FOUND);
    TB_TEST_REQUIRE(tb_scene_stack_add_behavior(host.scenes, &counting));
    TB_TEST_REQUIRE(tb_scene_stack_add_behavior(host.scenes, &other));
    TB_TEST_EXPECT_UINT(tb_scene_stack_remove_behavior(host.scenes, "light"), ==,
                        TB_SCENE_NOT_FOUND);

    /* The scene's actor carries the kit's component, which needs its
     * type for the scene to load. */
    TB_TEST_REQUIRE_UINT(tb_data_define_type(host.data,
                                             TB_TEMPORARY(tb_data_type_info, .name = KIT_COMPONENT,
                                                          .role = TB_DATA_ROLE_COMPONENT),
                                             &spinner),
                         ==, TB_DATA_OK);
    TB_TEST_REQUIRE_UINT(
        tb_data_add_field(
            spinner, TB_TEMPORARY(tb_data_field_info, .name = "speed", .kind = TB_DATA_KIND_FLOAT)),
        ==, TB_DATA_OK);
    TB_TEST_REQUIRE_UINT(tb_scene_load(host.data, host.vfs, KIT_SCENE_PATH, NULL, &scene, NULL), ==,
                         TB_SCENE_OK);
    TB_TEST_REQUIRE_UINT(tb_scene_stack_push(host.scenes, scene), ==, TB_SCENE_OK);
    TB_TEST_EXPECT_INT(attachments_made, ==, 1);
    TB_TEST_EXPECT_UINT(tb_scene_stack_remove_behavior(host.scenes, "transform"), ==,
                        TB_SCENE_IN_USE);
    /* The scene was given every behavior the stack had, the one its
     * actors have no component for too. */
    TB_TEST_EXPECT_UINT(tb_scene_stack_remove_behavior(host.scenes, "sprite"), ==, TB_SCENE_IN_USE);
    TB_TEST_REQUIRE(tb_scene_stack_pop(host.scenes));
    TB_TEST_EXPECT_UINT(tb_scene_stack_remove_behavior(host.scenes, "transform"), ==, TB_SCENE_OK);
    TB_TEST_EXPECT_UINT(tb_scene_stack_remove_behavior(host.scenes, "transform"), ==,
                        TB_SCENE_NOT_FOUND);

    /* A scene put on now is served by what is left, which its actor has
     * no component for. */
    TB_TEST_REQUIRE_UINT(tb_scene_load(host.data, host.vfs, KIT_SCENE_PATH, NULL, &scene, NULL), ==,
                         TB_SCENE_OK);
    TB_TEST_REQUIRE_UINT(tb_scene_stack_push(host.scenes, scene), ==, TB_SCENE_OK);
    TB_TEST_EXPECT_INT(attachments_made, ==, 1);
    TB_TEST_REQUIRE(tb_scene_stack_pop(host.scenes));
    TB_TEST_EXPECT_UINT(tb_scene_stack_remove_behavior(host.scenes, "sprite"), ==, TB_SCENE_OK);
    TB_TEST_EXPECT_STRING(tb_scene_result_name(TB_SCENE_IN_USE), ==, "in use");
    kit_host_close(&host);
}
