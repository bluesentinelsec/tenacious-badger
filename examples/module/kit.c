/* The kit: a native module that adds one entry to each registry its host
 * lends it, and takes each away again when it is unloaded:
 *
 *   an application profile      tb_app_profiles_add()
 *   a component type            tb_data_define_type()
 *   the behavior that serves it tb_scene_stack_add_behavior()
 *   a file format, migrated     tb_data_define_format(), tb_data_add_migration()
 *   a command                   tb_command_register()
 *   a kind of widget            tb_gui_register_class()
 *   a look                      tb_gui_register_look()
 *   a native library of Ruby    tb_script_libraries_add()
 *
 * It is one source. badger_add_module(... STATIC) links it into a program,
 * and badger_add_module(... SHARED) makes the shared library a program
 * loads while it runs; nothing here says which. It includes the library's
 * public headers and nothing else, and no file of the library was changed
 * to make room for it. */
#include "kit.h"

#include "badger/app.h"
#include "badger/cli.h"
#include "badger/command.h"
#include "badger/data.h"
#include "badger/fmt.h"
#include "badger/gui.h"
#include "badger/memory.h"
#include "badger/module.h"
#include "badger/scene.h"
#include "badger/script.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdlib.h>

/* ---------------------------------------------------------------------------
 * An application profile.
 * ------------------------------------------------------------------------- */

/* What runs its front is named when the module is loaded: the address of
 * the library's driver is no constant for an initializer to hold. */
static tb_app_profile kit_profile = {.name = KIT_PROFILE,
                                     .title = "Board",
                                     .summary = "A console GUI of a board of meters.",
                                     .version = 1,
                                     .front = TB_APP_FRONT_TERMINAL,
                                     .host = TB_APP_HOST_DESKTOP,
                                     .input = TB_APP_INPUT_KEYS};

/* ---------------------------------------------------------------------------
 * A component type, and its behavior.
 * ------------------------------------------------------------------------- */

static tb_data_result kit_define_component(tb_data_registry *data)
{
    tb_data_type *type = NULL;
    const tb_data_result defined =
        tb_data_define_type(data,
                            &(tb_data_type_info){.name = KIT_COMPONENT,
                                                 .role = TB_DATA_ROLE_COMPONENT,
                                                 .doc = "Turns its actor while its scene runs.",
                                                 .origin = "kit"},
                            &type);

    tb_data_result result = defined;

    if (result != TB_DATA_OK)
    {
        return result;
    }
    result = tb_data_add_field(type, &(tb_data_field_info){.name = "speed",
                                                           .kind = TB_DATA_KIND_FLOAT,
                                                           .doc = "Turns a second.",
                                                           .default_json = "1.0"});
    if (result != TB_DATA_OK)
    {
        (void)tb_data_remove_type(data, KIT_COMPONENT);
    }
    return result;
}

static bool kit_spinner_attach(void *context, tb_scene *scene, tb_actor actor,
                               tb_data_node *component, void **state)
{
    /* From the runtime's allocator, which the module shares with its host. */
    kit_spinner_state *const spinner = tb_calloc(1, sizeof(*spinner));

    (void)context;
    (void)scene;
    (void)actor;
    spinner->speed = tb_data_float(tb_data_get(component, "speed"));
    *state = spinner;
    return true;
}

static void kit_spinner_update(void *context, void *state, double seconds)
{
    kit_spinner_state *const spinner = state;

    (void)context;
    spinner->turns += spinner->speed * seconds;
    spinner->updates++;
}

static void kit_spinner_detach(void *context, void *state)
{
    (void)context;
    tb_free(state);
}

static const tb_scene_behavior kit_spinner = {.component = KIT_COMPONENT,
                                              .attach = kit_spinner_attach,
                                              .update = kit_spinner_update,
                                              .detach = kit_spinner_detach};

/* ---------------------------------------------------------------------------
 * A file format, and its migration.
 * ------------------------------------------------------------------------- */

/* Version 1 called the title a name. */
static void kit_notes_from_1(tb_data_check *check, tb_data_node *root, void *context)
{
    (void)check;
    (void)context;
    (void)tb_data_rename(root, "name", "title");
}

static tb_data_result kit_define_format(tb_data_registry *data)
{
    tb_data_type *type = NULL;
    tb_data_result result =
        tb_data_define_type(data,
                            &(tb_data_type_info){.name = KIT_NOTES_TYPE,
                                                 .role = TB_DATA_ROLE_STRUCT,
                                                 .doc = "A list of notes, by its title.",
                                                 .origin = "kit"},
                            &type);

    if (result != TB_DATA_OK)
    {
        return result;
    }
    result = tb_data_add_field(type, &(tb_data_field_info){.name = "title",
                                                           .kind = TB_DATA_KIND_STRING,
                                                           .doc = "What the notes are called."});
    if (result == TB_DATA_OK)
    {
        result = tb_data_add_field(type, &(tb_data_field_info){.name = "count",
                                                               .kind = TB_DATA_KIND_INT,
                                                               .doc = "How many there are."});
    }
    if (result == TB_DATA_OK)
    {
        result = tb_data_define_format(data, &(tb_data_format_info){.name = KIT_FORMAT,
                                                                    .version = KIT_FORMAT_VERSION,
                                                                    .root_type = KIT_NOTES_TYPE,
                                                                    .doc = "Notes of the kit."});
    }
    if (result == TB_DATA_OK)
    {
        result = tb_data_add_migration(data, KIT_FORMAT, 1, kit_notes_from_1, NULL);
        if (result != TB_DATA_OK)
        {
            (void)tb_data_remove_format(data, KIT_FORMAT);
        }
    }
    if (result != TB_DATA_OK)
    {
        (void)tb_data_remove_type(data, KIT_NOTES_TYPE);
    }
    return result;
}

static void kit_remove_format(tb_data_registry *data)
{
    (void)tb_data_remove_format(data, KIT_FORMAT);
    (void)tb_data_remove_type(data, KIT_NOTES_TYPE);
}

/* ---------------------------------------------------------------------------
 * A command.
 * ------------------------------------------------------------------------- */

static int kit_greet(const tb_command_call *call)
{
    const char *who = "world";
    const tb_cli_option options[] = {{.name = "WHO", .text = &who, .help = "Whom to greet."}};
    const tb_cli_command command = {
        .name = call->name, .options = options, .option_count = TB_CLI_COUNT_OF(options)};
    tb_cli_outcome outcome = TB_CLI_OUTCOME_INIT;

    if (tb_cli_parse(&command, call->count, call->arguments, &outcome) != TB_CLI_OK)
    {
        return tb_command_finish(call, &outcome);
    }
    (void)tb_command_print(call, "hello, %s, from the kit\n", who);
    return EXIT_SUCCESS;
}

static const tb_command kit_command = {
    .name = KIT_COMMAND, .summary = "Greet someone, from the kit.", .run = kit_greet, .version = 1};

/* ---------------------------------------------------------------------------
 * A kind of widget.
 * ------------------------------------------------------------------------- */

typedef struct kit_meter_data
{
    float value; /* from 0 to 1 */
} kit_meter_data;

/* A meter's size, in units, where its grid gives it no other. */
#define KIT_METER_WIDTH 120.0f
#define KIT_METER_HEIGHT 12.0f

static tb_vec2 kit_meter_measure(tb_widget widget, const void *data)
{
    (void)widget;
    (void)data;
    return (tb_vec2){KIT_METER_WIDTH, KIT_METER_HEIGHT};
}

static void kit_meter_draw(tb_widget widget, const void *data, tb_gui_paint *paint)
{
    const kit_meter_data *const meter = data;
    const tb_canvas_rect whole = tb_gui_paint_rect(paint);
    tb_canvas_rect filled = whole;
    float value = meter->value;

    (void)widget;
    if (value < 0.0f)
    {
        value = 0.0f;
    }
    if (value > 1.0f)
    {
        value = 1.0f;
    }
    filled.width = whole.width * value;
    tb_gui_paint_fill(paint, whole, 0.0f, (tb_vec4){0.2f, 0.2f, 0.2f, 1.0f});
    tb_gui_paint_fill(paint, filled, 0.0f, (tb_vec4){0.3f, 0.7f, 0.4f, 1.0f});
}

static const tb_gui_property kit_meter_properties[] = {
    {.name = "value", .type = TB_GUI_TYPE_FLOAT, .offset = offsetof(kit_meter_data, value)},
};

static const tb_widget_class kit_meter = {.name = KIT_WIDGET,
                                          .data_size = sizeof(kit_meter_data),
                                          .properties = kit_meter_properties,
                                          .property_count = 1,
                                          .mouse_filter = TB_GUI_MOUSE_PASS,
                                          .role = TB_GUI_ROLE_PROGRESS,
                                          .measure = kit_meter_measure,
                                          .draw = kit_meter_draw};

/* ---------------------------------------------------------------------------
 * A look.
 * ------------------------------------------------------------------------- */

static void kit_slate_palette(tb_gui_appearance appearance, tb_ui_theme *palette)
{
    const float ground = appearance == TB_GUI_APPEARANCE_DARK ? 0.12f : 0.88f;
    const float ink = 1.0f - ground;

    palette->colors[TB_UI_COLOR_WINDOW] = (tb_vec4){ground, ground, ground + 0.06f, 1.0f};
    palette->colors[TB_UI_COLOR_TEXT] = (tb_vec4){ink, ink, ink, 1.0f};
}

static void kit_slate_styles(tb_theme *theme, const tb_ui_theme *palette,
                             tb_gui_appearance appearance)
{
    (void)appearance;
    tb_theme_fill_tool(theme, palette);
}

static const tb_gui_look kit_look = {.name = KIT_LOOK,
                                     .title = "Slate",
                                     .version = 1,
                                     .palette = kit_slate_palette,
                                     .styles = kit_slate_styles};

/* ---------------------------------------------------------------------------
 * A native library of Ruby: Kit::Dial, a dial in C.
 * ------------------------------------------------------------------------- */

typedef struct kit_dial
{
    double speed; /* turns a second */
    double turns; /* turns made */
} kit_dial;

/* Kit::Dial.new(speed): a dial that turns `speed` times a second. */
static void kit_dial_initialize(tb_script_call *call, void *context)
{
    double speed = 0.0;

    (void)context;
    if (!tb_script_call_float(call, 0, &speed))
    {
        return;
    }
    if (speed < 0.0)
    {
        tb_script_call_raise(call, KIT_RUBY_ERROR, "a dial turns forward: its speed is below zero");
        return;
    }
    kit_dial *const dial = tb_calloc(1, sizeof(*dial));
    dial->speed = speed;
    if (!tb_script_call_set_object(call, dial))
    {
        tb_free(dial);
        tb_script_call_raise(call, KIT_RUBY_ERROR, "the dial is made already");
    }
}

/* dial.turn(seconds): turns the dial for a time, and returns its turns. */
static void kit_dial_turn(tb_script_call *call, void *context)
{
    kit_dial *const dial = tb_script_call_object(call);
    double seconds = 0.0;

    (void)context;
    if (dial == NULL)
    {
        /* A subclass whose `initialize` did not call `super`. */
        tb_script_call_raise(call, KIT_RUBY_ERROR, "the dial was not made: call super");
        return;
    }
    if (!tb_script_call_float(call, 0, &seconds))
    {
        return;
    }
    dial->turns += dial->speed * seconds;
    tb_script_return_float(call, dial->turns);
}

/* dial.turns: the turns made. */
static void kit_dial_turns(tb_script_call *call, void *context)
{
    const kit_dial *const dial = tb_script_call_object(call);

    (void)context;
    if (dial == NULL)
    {
        tb_script_call_raise(call, KIT_RUBY_ERROR, "the dial was not made: call super");
        return;
    }
    tb_script_return_float(call, dial->turns);
}

static void kit_dial_release(void *object, void *context)
{
    (void)context;
    tb_free(object);
}

static const tb_script_method kit_dial_methods[] = {
    {.name = "initialize", .function = kit_dial_initialize, .arguments = 1},
    {.name = "turn", .function = kit_dial_turn, .arguments = 1},
    {.name = "turns", .function = kit_dial_turns},
};

static const tb_script_class kit_dial_class = {.name = KIT_RUBY_CLASS,
                                               .methods = kit_dial_methods,
                                               .method_count = 3,
                                               .release = kit_dial_release};

/* What `require("badger.example/kit")` runs, once in each state. */
static tb_script_result kit_define_ruby(tb_script *script, void *context)
{
    (void)context;
    const tb_script_result result = tb_script_define_error(script, KIT_RUBY_ERROR);
    if (result != TB_SCRIPT_OK)
    {
        return result;
    }
    return tb_script_define_class(script, &kit_dial_class);
}

static const tb_script_library kit_ruby = {.name = KIT_RUBY_LIBRARY, .define = kit_define_ruby};

/* ---------------------------------------------------------------------------
 * The module.
 * ------------------------------------------------------------------------- */

/* Say why a load or an unload is refused; always false. */
static bool kit_refuse(char *error, size_t capacity, const char *why)
{
    (void)tb_fmt_buffer(error, capacity, "%s", why);
    return false;
}

/* The first registry the module needs that its host did not lend, as a
 * message says it; NULL when it was lent them all. */
static const char *kit_missing(const tb_module_host *host)
{
    if (host->profiles == NULL)
    {
        return "it adds a profile, and was lent no registry of profiles";
    }
    if (host->data == NULL)
    {
        return "it adds a component and a format, and was lent no data registry";
    }
    if (host->scenes == NULL)
    {
        return "it adds a behavior, and was lent no scene stack";
    }
    if (host->commands == NULL)
    {
        return "it adds a command, and was lent no registry of commands";
    }
    if (host->gui == NULL)
    {
        return "it adds a kind of widget and a look, and was lent no GUI";
    }
    if (host->ruby == NULL)
    {
        return "it adds a native library of Ruby, and was lent no registry of them";
    }
    return NULL;
}

/* Add each entry in turn. One that cannot be added refuses the load, and
 * those added before it are taken away again, so that a load that fails
 * leaves nothing behind. */
static bool kit_load(tb_module_host *host, char *error, size_t capacity)
{
    const char *const missing = kit_missing(host);

    if (missing != NULL)
    {
        return kit_refuse(error, capacity, missing);
    }
    kit_profile.driver = tb_app_front_terminal();
    if (!tb_app_profiles_add(host->profiles, &kit_profile))
    {
        return kit_refuse(error, capacity, "a profile named " KIT_PROFILE " is registered already");
    }
    if (kit_define_component(host->data) != TB_DATA_OK)
    {
        (void)kit_refuse(error, capacity, "the type " KIT_COMPONENT " could not be defined");
        goto remove_profile;
    }
    if (!tb_scene_stack_add_behavior(host->scenes, &kit_spinner))
    {
        (void)kit_refuse(error, capacity,
                         "the scene stack has no room for the behavior of " KIT_COMPONENT);
        goto remove_component;
    }
    if (kit_define_format(host->data) != TB_DATA_OK)
    {
        (void)kit_refuse(error, capacity, "the format " KIT_FORMAT " could not be defined");
        goto remove_behavior;
    }
    if (tb_command_register(host->commands, &kit_command) != TB_COMMAND_OK)
    {
        (void)kit_refuse(error, capacity, "a command named " KIT_COMMAND " is registered already");
        goto remove_format;
    }
    if (!tb_gui_register_class(host->gui, &kit_meter))
    {
        (void)kit_refuse(error, capacity,
                         "a kind of widget named " KIT_WIDGET " is registered already");
        goto remove_command;
    }
    if (!tb_gui_register_look(host->gui, &kit_look))
    {
        (void)kit_refuse(error, capacity, "a look named " KIT_LOOK " is registered already");
        goto remove_kind;
    }
    if (tb_script_libraries_add(host->ruby, &kit_ruby) != TB_SCRIPT_OK)
    {
        (void)kit_refuse(error, capacity,
                         "a native library named " KIT_RUBY_LIBRARY " is registered already");
        goto remove_look;
    }
    return true;

remove_look:
    (void)tb_gui_unregister_look(host->gui, KIT_LOOK);
remove_kind:
    (void)tb_gui_unregister_class(host->gui, KIT_WIDGET);
remove_command:
    (void)tb_command_unregister(host->commands, KIT_COMMAND);
remove_format:
    kit_remove_format(host->data);
remove_behavior:
    (void)tb_scene_stack_remove_behavior(host->scenes, KIT_COMPONENT);
remove_component:
    (void)tb_data_remove_type(host->data, KIT_COMPONENT);
remove_profile:
    (void)tb_app_profiles_remove(host->profiles, KIT_PROFILE);
    return false;
}

/* Take every entry away. What the host still uses is asked about first, so
 * that an unload that refuses has removed nothing. */
static bool kit_unload(tb_module_host *host, char *error, size_t capacity)
{
    if (tb_gui_class_widget_count(host->gui, &kit_meter) > 0)
    {
        return kit_refuse(error, capacity,
                          "widgets of its kind " KIT_WIDGET " exist: destroy them first");
    }
    if (tb_gui_look_of(host->gui) == &kit_look)
    {
        return kit_refuse(error, capacity,
                          "the GUI is drawn by its look " KIT_LOOK ": set another first");
    }
    if (tb_script_libraries_users(host->ruby, KIT_RUBY_LIBRARY) > 0)
    {
        return kit_refuse(error, capacity,
                          "a script state required its library " KIT_RUBY_LIBRARY
                          ": destroy the state first");
    }
    if (tb_scene_stack_remove_behavior(host->scenes, KIT_COMPONENT) == TB_SCENE_IN_USE)
    {
        return kit_refuse(error, capacity,
                          "a scene on the stack runs its behavior of " KIT_COMPONENT
                          ": take the scene off first");
    }
    (void)tb_script_libraries_remove(host->ruby, KIT_RUBY_LIBRARY);
    (void)tb_gui_unregister_look(host->gui, KIT_LOOK);
    (void)tb_gui_unregister_class(host->gui, KIT_WIDGET);
    (void)tb_command_unregister(host->commands, KIT_COMMAND);
    kit_remove_format(host->data);
    (void)tb_data_remove_type(host->data, KIT_COMPONENT);
    (void)tb_app_profiles_remove(host->profiles, KIT_PROFILE);
    return true;
}

TB_MODULE_DEFINE(kit, KIT_MODULE_NAME, KIT_MODULE_VERSION, kit_load, kit_unload)
