/* The engine's components: what an actor can carry, described for files.
 * Their run-time behavior comes with the systems that read them; see
 * docs/data-model.md for each field and why it is so. */
#include "data_internal.h"

#include "badger/str.h"

static const char *const tb_data_projections[] = {"perspective", "orthographic"};
static const char *const tb_data_light_types[] = {"point", "spot", "directional"};
static const char *const tb_data_font_roles[] = {"body", "ui", "heading", "monospace", "pixel"};
static const char *const tb_data_alignments[] = {"left", "center", "right"};
static const char *const tb_data_shapes[] = {"box", "sphere", "capsule", "mesh"};
static const char *const tb_data_trigger_shapes[] = {"box", "sphere"};
static const char *const tb_data_body_types[] = {"static", "dynamic", "kinematic"};

#define TB_DATA_MIN (TB_DATA_FIELD_MINIMUM)
#define TB_DATA_MIN_MAX (TB_DATA_FIELD_MINIMUM | TB_DATA_FIELD_MAXIMUM)
#define TB_DATA_ABOVE (TB_DATA_FIELD_MINIMUM | TB_DATA_FIELD_EXCLUSIVE_MINIMUM)

static const tb_data_field_info tb_data_transform_fields[] = {
    {.name = "position",
     .kind = TB_DATA_KIND_VEC3,
     .doc = "Where it is, in its parent's space, in meters."},
    {.name = "rotation",
     .kind = TB_DATA_KIND_VEC3,
     .doc = "Its turn about x, y and z, in degrees: yaw about y, then pitch about x, then roll "
            "about z."},
    {.name = "scale",
     .kind = TB_DATA_KIND_VEC3,
     .default_json = "[1, 1, 1]",
     .doc = "Its size along x, y and z, as a multiple."},
};

static const tb_data_field_info tb_data_transform2d_fields[] = {
    {.name = "position",
     .kind = TB_DATA_KIND_VEC2,
     .doc = "Where it is, in its parent's space, in units."},
    {.name = "rotation",
     .kind = TB_DATA_KIND_FLOAT,
     .doc = "Its turn, in degrees, counterclockwise."},
    {.name = "scale",
     .kind = TB_DATA_KIND_VEC2,
     .default_json = "[1, 1]",
     .doc = "Its size along x and y, as a multiple."},
    {.name = "layer",
     .kind = TB_DATA_KIND_INT,
     .doc = "What it is drawn over: higher layers are drawn later."},
};

static const tb_data_field_info tb_data_camera_fields[] = {
    {.name = "projection",
     .kind = TB_DATA_KIND_ENUM,
     .choices = tb_data_projections,
     .choice_count = TB_DATA_COUNT_OF(tb_data_projections),
     .doc = "Perspective for 3D, orthographic for 2D and isometric views."},
    {.name = "fov",
     .kind = TB_DATA_KIND_FLOAT,
     .default_json = "70",
     .flags = TB_DATA_MIN_MAX,
     .minimum = 1,
     .maximum = 179,
     .doc = "The vertical field of view of a perspective camera, in degrees; the player's "
            "graphics.fov wins where a game lets it."},
    {.name = "size",
     .kind = TB_DATA_KIND_FLOAT,
     .default_json = "10",
     .flags = TB_DATA_ABOVE,
     .doc = "The height an orthographic camera sees, in units."},
    {.name = "near",
     .kind = TB_DATA_KIND_FLOAT,
     .default_json = "0.1",
     .flags = TB_DATA_ABOVE,
     .doc = "The nearest distance drawn, in meters."},
    {.name = "far",
     .kind = TB_DATA_KIND_FLOAT,
     .default_json = "1000",
     .flags = TB_DATA_ABOVE,
     .doc = "The farthest distance drawn, in meters."},
};

static const tb_data_field_info tb_data_mesh_fields[] = {
    {.name = "mesh",
     .kind = TB_DATA_KIND_RESOURCE,
     .requirement = TB_DATA_REQUIRED,
     .resource = "mesh",
     .doc = "The mesh drawn."},
    {.name = "material",
     .kind = TB_DATA_KIND_RESOURCE,
     .resource = "material",
     .doc =
         "The material it is drawn with; none for the mesh's own, or the engine's graybox grid."},
    {.name = "visible",
     .kind = TB_DATA_KIND_BOOL,
     .default_json = "true",
     .doc = "Whether it is drawn."},
    {.name = "cast_shadows",
     .kind = TB_DATA_KIND_BOOL,
     .default_json = "true",
     .doc = "Whether it casts shadows."},
};

static const tb_data_field_info tb_data_sprite_fields[] = {
    {.name = "sheet",
     .kind = TB_DATA_KIND_RESOURCE,
     .requirement = TB_DATA_REQUIRED,
     .resource = "badger-sprites",
     .doc = "The sprite sheet its frames come from."},
    {.name = "frame",
     .kind = TB_DATA_KIND_STRING,
     .doc = "The frame shown, by name; none for the sheet's first."},
    {.name = "animation",
     .kind = TB_DATA_KIND_STRING,
     .doc = "The animation played, by name; none for a still frame."},
    {.name = "tint", .kind = TB_DATA_KIND_COLOR, .doc = "A color its texels are multiplied by."},
    {.name = "pivot",
     .kind = TB_DATA_KIND_VEC2,
     .default_json = "[0.5, 0.5]",
     .flags = TB_DATA_MIN_MAX,
     .minimum = 0,
     .maximum = 1,
     .doc = "The point of the frame at its position, from its top left corner, as a fraction of "
            "its size."},
    {.name = "flip_x", .kind = TB_DATA_KIND_BOOL, .doc = "Mirror it left to right."},
    {.name = "flip_y", .kind = TB_DATA_KIND_BOOL, .doc = "Mirror it top to bottom."},
};

static const tb_data_field_info tb_data_light_fields[] = {
    {.name = "type",
     .kind = TB_DATA_KIND_ENUM,
     .choices = tb_data_light_types,
     .choice_count = TB_DATA_COUNT_OF(tb_data_light_types),
     .doc = "A point, a spot, or a directional light such as the sun."},
    {.name = "color", .kind = TB_DATA_KIND_COLOR, .doc = "Its color, linear."},
    {.name = "intensity",
     .kind = TB_DATA_KIND_FLOAT,
     .default_json = "1",
     .flags = TB_DATA_MIN,
     .minimum = 0,
     .doc = "How bright it is, as a multiple of its color."},
    {.name = "range",
     .kind = TB_DATA_KIND_FLOAT,
     .default_json = "10",
     .flags = TB_DATA_ABOVE,
     .doc = "How far a point or spot light reaches, in meters."},
    {.name = "inner_angle",
     .kind = TB_DATA_KIND_FLOAT,
     .default_json = "30",
     .flags = TB_DATA_MIN_MAX,
     .minimum = 0,
     .maximum = 90,
     .doc = "A spot light's cone at full strength, in degrees from its axis."},
    {.name = "outer_angle",
     .kind = TB_DATA_KIND_FLOAT,
     .default_json = "45",
     .flags = TB_DATA_MIN_MAX,
     .minimum = 0,
     .maximum = 90,
     .doc = "A spot light's cone where it fades to nothing, in degrees from its axis."},
    {.name = "cast_shadows", .kind = TB_DATA_KIND_BOOL, .doc = "Whether it casts shadows."},
};

static const tb_data_field_info tb_data_audio_source_fields[] = {
    {.name = "sound",
     .kind = TB_DATA_KIND_RESOURCE,
     .requirement = TB_DATA_REQUIRED,
     .resource = ".wav",
     .doc = "The sound played."},
    {.name = "bus",
     .kind = TB_DATA_KIND_STRING,
     .default_json = "\"effects\"",
     .doc = "The audio bus it plays on, by name, from the project's audio.buses."},
    {.name = "volume",
     .kind = TB_DATA_KIND_FLOAT,
     .default_json = "1",
     .flags = TB_DATA_MIN,
     .minimum = 0,
     .doc = "Its loudness, as a multiple."},
    {.name = "pitch",
     .kind = TB_DATA_KIND_FLOAT,
     .default_json = "1",
     .flags = TB_DATA_ABOVE,
     .doc = "Its speed, as a multiple: 2 is an octave up."},
    {.name = "loop",
     .kind = TB_DATA_KIND_BOOL,
     .doc = "Play it again from the start when it ends."},
    {.name = "play_on_enter",
     .kind = TB_DATA_KIND_BOOL,
     .doc = "Start it when the scene is entered."},
    {.name = "spatial",
     .kind = TB_DATA_KIND_BOOL,
     .default_json = "true",
     .doc = "Place it in the world, heard from the listener, rather than in the player's ears."},
    {.name = "range",
     .kind = TB_DATA_KIND_FLOAT,
     .default_json = "20",
     .flags = TB_DATA_ABOVE,
     .doc = "How far a spatial sound is heard, in meters."},
};

static const tb_data_field_info tb_data_audio_listener_fields[] = {
    {.name = "volume",
     .kind = TB_DATA_KIND_FLOAT,
     .default_json = "1",
     .flags = TB_DATA_MIN,
     .minimum = 0,
     .doc = "How loud it hears, as a multiple."},
};

static const tb_data_field_info tb_data_gui_fields[] = {
    {.name = "layout",
     .kind = TB_DATA_KIND_RESOURCE,
     .requirement = TB_DATA_REQUIRED,
     .resource = "badger-gui",
     .doc = "The layout file the widgets are built from."},
    {.name = "theme",
     .kind = TB_DATA_KIND_RESOURCE,
     .resource = "badger-theme",
     .doc = "The theme they are drawn with; none for the game's."},
    {.name = "layer",
     .kind = TB_DATA_KIND_INT,
     .doc = "What it is drawn over: higher layers are drawn later, and take input first."},
    {.name = "focus",
     .kind = TB_DATA_KIND_BOOL,
     .default_json = "true",
     .doc = "Take the keyboard and gamepad's focus when the scene is entered."},
};

static const tb_data_field_info tb_data_text_fields[] = {
    {.name = "text",
     .kind = TB_DATA_KIND_STRING,
     .requirement = TB_DATA_REQUIRED,
     .doc = "What it says; a key of a string table, or the text itself."},
    {.name = "role",
     .kind = TB_DATA_KIND_ENUM,
     .choices = tb_data_font_roles,
     .choice_count = TB_DATA_COUNT_OF(tb_data_font_roles),
     .doc = "The font role it is set in."},
    {.name = "size",
     .kind = TB_DATA_KIND_FLOAT,
     .default_json = "18",
     .flags = TB_DATA_ABOVE,
     .doc = "Its size, in units of the design resolution."},
    {.name = "color", .kind = TB_DATA_KIND_COLOR, .doc = "Its color."},
    {.name = "align",
     .kind = TB_DATA_KIND_ENUM,
     .choices = tb_data_alignments,
     .choice_count = TB_DATA_COUNT_OF(tb_data_alignments),
     .doc = "How its lines are aligned."},
    {.name = "wrap_width",
     .kind = TB_DATA_KIND_FLOAT,
     .flags = TB_DATA_MIN,
     .minimum = 0,
     .doc = "The width its lines wrap at, in units; 0 for no wrapping."},
};

static const tb_data_field_info tb_data_collider_fields[] = {
    {.name = "shape",
     .kind = TB_DATA_KIND_ENUM,
     .choices = tb_data_shapes,
     .choice_count = TB_DATA_COUNT_OF(tb_data_shapes),
     .doc = "Its shape: a box, a sphere, a capsule, or a mesh."},
    {.name = "size",
     .kind = TB_DATA_KIND_VEC3,
     .default_json = "[1, 1, 1]",
     .flags = TB_DATA_MIN,
     .minimum = 0,
     .doc = "A box's size along x, y and z, in meters."},
    {.name = "radius",
     .kind = TB_DATA_KIND_FLOAT,
     .default_json = "0.5",
     .flags = TB_DATA_ABOVE,
     .doc = "A sphere's or a capsule's radius, in meters."},
    {.name = "height",
     .kind = TB_DATA_KIND_FLOAT,
     .default_json = "2",
     .flags = TB_DATA_ABOVE,
     .doc = "A capsule's height, end to end, in meters."},
    {.name = "mesh",
     .kind = TB_DATA_KIND_RESOURCE,
     .resource = "mesh",
     .doc = "A mesh shape's mesh."},
};

static const tb_data_field_info tb_data_body_fields[] = {
    {.name = "type",
     .kind = TB_DATA_KIND_ENUM,
     .choices = tb_data_body_types,
     .choice_count = TB_DATA_COUNT_OF(tb_data_body_types),
     .doc =
         "Static, never moved; dynamic, moved by the simulation; or kinematic, moved by the game."},
    {.name = "mass",
     .kind = TB_DATA_KIND_FLOAT,
     .default_json = "1",
     .flags = TB_DATA_ABOVE,
     .doc = "A dynamic body's mass, in kilograms."},
    {.name = "gravity_scale",
     .kind = TB_DATA_KIND_FLOAT,
     .default_json = "1",
     .doc = "How much the world's gravity pulls it, as a multiple."},
};

static const tb_data_field_info tb_data_trigger_fields[] = {
    {.name = "shape",
     .kind = TB_DATA_KIND_ENUM,
     .choices = tb_data_trigger_shapes,
     .choice_count = TB_DATA_COUNT_OF(tb_data_trigger_shapes),
     .doc = "Its shape: a box or a sphere."},
    {.name = "size",
     .kind = TB_DATA_KIND_VEC3,
     .default_json = "[1, 1, 1]",
     .flags = TB_DATA_MIN,
     .minimum = 0,
     .doc = "A box's size along x, y and z, in meters."},
    {.name = "radius",
     .kind = TB_DATA_KIND_FLOAT,
     .default_json = "0.5",
     .flags = TB_DATA_ABOVE,
     .doc = "A sphere's radius, in meters."},
    {.name = "tags",
     .kind = TB_DATA_KIND_LIST,
     .element_kind = TB_DATA_KIND_STRING,
     .doc = "The tags of the actors it notices; none for every actor."},
    {.name = "on_enter",
     .kind = TB_DATA_KIND_STRING,
     .default_json = "\"entered\"",
     .doc = "The event it sends when an actor comes in."},
    {.name = "on_exit",
     .kind = TB_DATA_KIND_STRING,
     .default_json = "\"exited\"",
     .doc = "The event it sends when an actor leaves."},
};

static const tb_data_field_info tb_data_animator_fields[] = {
    {.name = "skeleton",
     .kind = TB_DATA_KIND_RESOURCE,
     .requirement = TB_DATA_REQUIRED,
     .resource = "skeleton",
     .doc = "The skeleton it animates."},
    {.name = "animation",
     .kind = TB_DATA_KIND_STRING,
     .doc = "The animation played, by name; none for the bind pose."},
    {.name = "speed",
     .kind = TB_DATA_KIND_FLOAT,
     .default_json = "1",
     .flags = TB_DATA_MIN,
     .minimum = 0,
     .doc = "How fast it plays, as a multiple."},
    {.name = "loop",
     .kind = TB_DATA_KIND_BOOL,
     .default_json = "true",
     .doc = "Play it again from the start when it ends."},
    {.name = "play_on_enter",
     .kind = TB_DATA_KIND_BOOL,
     .default_json = "true",
     .doc = "Start it when the scene is entered."},
};

static const tb_data_field_info tb_data_input_actions_fields[] = {
    {.name = "context",
     .kind = TB_DATA_KIND_STRING,
     .requirement = TB_DATA_REQUIRED,
     .doc = "The input mapping context its actions come from, by name, from the project's input "
            "definitions."},
    {.name = "priority",
     .kind = TB_DATA_KIND_INT,
     .doc = "The context's priority while the actor is enabled: higher takes input first."},
};

static const tb_data_field_info tb_data_transition_fields[] = {
    {.name = "on",
     .kind = TB_DATA_KIND_STRING,
     .requirement = TB_DATA_REQUIRED,
     .doc = "The event that takes it."},
    {.name = "to",
     .kind = TB_DATA_KIND_STRING,
     .requirement = TB_DATA_REQUIRED,
     .doc = "The state it goes to, by name."},
};

static const tb_data_field_info tb_data_state_fields[] = {
    {.name = "on_enter",
     .kind = TB_DATA_KIND_LIST,
     .element_kind = TB_DATA_KIND_STRUCT,
     .type = "action",
     .doc = "What is done when the state is entered."},
    {.name = "on_exit",
     .kind = TB_DATA_KIND_LIST,
     .element_kind = TB_DATA_KIND_STRUCT,
     .type = "action",
     .doc = "What is done when the state is left."},
    {.name = "transitions",
     .kind = TB_DATA_KIND_LIST,
     .element_kind = TB_DATA_KIND_STRUCT,
     .type = "state_transition",
     .doc = "The events that leave it, and the states they go to."},
};

static const tb_data_field_info tb_data_state_machine_fields[] = {
    {.name = "states",
     .kind = TB_DATA_KIND_MAP,
     .element_kind = TB_DATA_KIND_STRUCT,
     .type = "state",
     .requirement = TB_DATA_REQUIRED,
     .flags = TB_DATA_FIELD_ID_KEYS,
     .doc = "Its states, by name."},
    {.name = "initial",
     .kind = TB_DATA_KIND_STRING,
     .requirement = TB_DATA_REQUIRED,
     .doc = "The state it starts in."},
};

static const tb_data_field_info tb_data_timer_fields[] = {
    {.name = "duration",
     .kind = TB_DATA_KIND_FLOAT,
     .default_json = "1",
     .flags = TB_DATA_ABOVE,
     .doc = "How long it runs, in seconds of the scene's clock."},
    {.name = "repeat", .kind = TB_DATA_KIND_BOOL, .doc = "Start again each time it ends."},
    {.name = "autostart",
     .kind = TB_DATA_KIND_BOOL,
     .default_json = "true",
     .doc = "Start it when the scene is entered."},
    {.name = "event",
     .kind = TB_DATA_KIND_STRING,
     .default_json = "\"timeout\"",
     .doc = "The event it sends when it ends."},
};

static const tb_data_field_info tb_data_spawner_fields[] = {
    {.name = "scene",
     .kind = TB_DATA_KIND_SCENE,
     .requirement = TB_DATA_REQUIRED,
     .doc = "The scene each spawn places, as a prefab."},
    {.name = "count",
     .kind = TB_DATA_KIND_INT,
     .default_json = "1",
     .flags = TB_DATA_MIN,
     .minimum = 0,
     .doc = "How many it places each time; 0 for none."},
    {.name = "interval",
     .kind = TB_DATA_KIND_FLOAT,
     .default_json = "1",
     .flags = TB_DATA_MIN,
     .minimum = 0,
     .doc = "Seconds between spawns; 0 spawns once."},
    {.name = "max_alive",
     .kind = TB_DATA_KIND_INT,
     .flags = TB_DATA_MIN,
     .minimum = 0,
     .doc = "How many of its spawns may live at once; 0 for no limit."},
    {.name = "spawn_on_enter",
     .kind = TB_DATA_KIND_BOOL,
     .doc = "Spawn when the scene is entered, rather than on an event."},
};

static const tb_data_field_info tb_data_script_fields[] = {
    {.name = "class",
     .kind = TB_DATA_KIND_STRING,
     .requirement = TB_DATA_REQUIRED,
     .doc = "The script's class, by the name it registers."},
    {.name = "properties",
     .kind = TB_DATA_KIND_MAP,
     .element_kind = TB_DATA_KIND_ANY,
     .doc = "Values of the class's properties, typed by what the class registers."},
};

static const tb_data_field_info tb_data_behavior_fields[] = {
    {.name = "type",
     .kind = TB_DATA_KIND_STRING,
     .requirement = TB_DATA_REQUIRED,
     .doc = "The behavior, by the name the game module registers it by."},
    {.name = "properties",
     .kind = TB_DATA_KIND_MAP,
     .element_kind = TB_DATA_KIND_ANY,
     .doc = "Values of the behavior's properties, typed by what it registers."},
};

/* The key of the class a script names, and of the behavior a behavior names. */
static char tb_data_class_key[] = "class";
static char tb_data_type_key[] = "type";

/* A script's or a behavior's properties, checked by the struct type its
 * class registered, when it has registered; kept as written until then. */
static void tb_data_check_properties(tb_data_check *check, tb_data_node *object, void *context)
{
    const char *const key = context;
    const tb_data_node *const name = tb_data_get(object, key);
    tb_data_node *const properties = tb_data_get(object, "properties");
    const tb_data_type *type = NULL;
    const char *text = NULL;

    if (name == NULL || properties == NULL || tb_data_node_shape(name) != TB_DATA_STRING ||
        tb_data_node_shape(properties) != TB_DATA_OBJECT)
    {
        return;
    }
    text = tb_data_string(name, NULL);
    if (text[0] == '\0')
    {
        return;
    }
    type = tb_data_find_type(tb_data_check_registry(check), text);
    if (type == NULL)
    {
        tb_data_check_warning(check, name,
                              tb_str_equal(key, "class")
                                  ? "a class not registered; its properties are kept as written"
                                  : "a behavior not registered; its properties are kept as written",
                              text);
        return;
    }
    if (type->info.role != TB_DATA_ROLE_STRUCT)
    {
        tb_data_check_error(check, name, "not a struct type", text);
        return;
    }
    tb_data_check_as(check, properties, type);
}

/* A state machine's initial state, and every transition's, name one of its states. */
static void tb_data_check_state_machine(tb_data_check *check, tb_data_node *object, void *context)
{
    const tb_data_node *const states = tb_data_get(object, "states");
    const tb_data_node *const initial = tb_data_get(object, "initial");

    (void)context;
    if (states == NULL || tb_data_node_shape(states) != TB_DATA_OBJECT)
    {
        return;
    }
    if (initial != NULL && tb_data_string(initial, NULL)[0] != '\0' &&
        tb_data_get(states, tb_data_string(initial, NULL)) == NULL)
    {
        tb_data_check_error(check, initial, "not one of the states", tb_data_string(initial, NULL));
    }
    for (size_t index = 0; index < tb_data_count(states); index++)
    {
        const tb_data_node *const transitions =
            tb_data_get(tb_data_at(states, index), "transitions");
        for (size_t at = 0; transitions != NULL && at < tb_data_count(transitions); at++)
        {
            const tb_data_node *const to = tb_data_get(tb_data_at(transitions, at), "to");
            const char *const target = to != NULL ? tb_data_string(to, NULL) : "";
            if (target[0] != '\0' && tb_data_get(states, target) == NULL)
            {
                tb_data_check_error(check, to, "not one of the states", target);
            }
        }
    }
}

typedef struct tb_data_component_table
{
    const char *name;
    const char *doc;
    const tb_data_field_info *fields;
    size_t count;
} tb_data_component_table;

#define TB_DATA_TABLE(name, doc, fields) {name, doc, fields, TB_DATA_COUNT_OF(fields)}

static const tb_data_component_table tb_data_component_tables[] = {
    TB_DATA_TABLE("transform", "Where an actor is in 3D, relative to its parent.",
                  tb_data_transform_fields),
    TB_DATA_TABLE("transform2d", "Where an actor is in 2D, relative to its parent.",
                  tb_data_transform2d_fields),
    TB_DATA_TABLE("camera", "A view the scene can be drawn from.", tb_data_camera_fields),
    TB_DATA_TABLE("mesh", "A mesh drawn at the actor.", tb_data_mesh_fields),
    TB_DATA_TABLE("sprite", "A frame of a sprite sheet drawn at the actor.", tb_data_sprite_fields),
    TB_DATA_TABLE("light", "A light at the actor.", tb_data_light_fields),
    TB_DATA_TABLE("audio_source", "A sound played from the actor.", tb_data_audio_source_fields),
    TB_DATA_TABLE("audio_listener", "Where the scene's sound is heard from.",
                  tb_data_audio_listener_fields),
    TB_DATA_TABLE("gui", "Widgets of a layout file, drawn over the scene.", tb_data_gui_fields),
    TB_DATA_TABLE("text", "A line or paragraph of text.", tb_data_text_fields),
    TB_DATA_TABLE("collider", "A shape for collision queries; physics is to come.",
                  tb_data_collider_fields),
    TB_DATA_TABLE("body", "A body the simulation moves; it needs a collider on the actor.",
                  tb_data_body_fields),
    TB_DATA_TABLE("trigger", "A volume that sends events as actors enter and leave it.",
                  tb_data_trigger_fields),
    TB_DATA_TABLE("animator", "A skeleton's animation.", tb_data_animator_fields),
    TB_DATA_TABLE("input_actions", "A mapping context pushed while the actor is enabled.",
                  tb_data_input_actions_fields),
    TB_DATA_TABLE("timer", "A countdown that sends an event when it ends.", tb_data_timer_fields),
    TB_DATA_TABLE("spawner", "Places a scene as a prefab, on entering or on an event.",
                  tb_data_spawner_fields),
};

tb_data_result tb_data_register_components(tb_data_registry *registry)
{
    tb_data_result result = TB_DATA_OK;
    const tb_data_type_info transition = {.name = "state_transition",
                                          .doc = "An event that leaves a state for another."};
    const tb_data_type_info state = {.name = "state", .doc = "A state of a state machine."};
    const tb_data_type_info machine = {
        .name = "state_machine",
        .role = TB_DATA_ROLE_COMPONENT,
        .doc = "States, the events that move between them, and what each does.",
        .check = tb_data_check_state_machine};
    const tb_data_type_info script = {
        .name = "script",
        .role = TB_DATA_ROLE_COMPONENT,
        .doc = "A script class attached to the actor, with its properties.",
        .check = tb_data_check_properties,
        .check_context = tb_data_class_key};
    const tb_data_type_info behavior = {
        .name = "behavior",
        .role = TB_DATA_ROLE_COMPONENT,
        .doc = "A behavior of the game module's, written in C, with its properties.",
        .check = tb_data_check_properties,
        .check_context = tb_data_type_key};

    for (size_t index = 0; index < TB_DATA_COUNT_OF(tb_data_component_tables); index++)
    {
        const tb_data_component_table *const table = &tb_data_component_tables[index];
        const tb_data_type_info info = {
            .name = table->name, .role = TB_DATA_ROLE_COMPONENT, .doc = table->doc};
        result = tb_data_define_table(registry, &info, table->fields, table->count);
        if (result != TB_DATA_OK)
        {
            return result;
        }
    }
    result = tb_data_define_table(registry, &transition, tb_data_transition_fields,
                                  TB_DATA_COUNT_OF(tb_data_transition_fields));
    if (result == TB_DATA_OK)
    {
        result = tb_data_define_table(registry, &state, tb_data_state_fields,
                                      TB_DATA_COUNT_OF(tb_data_state_fields));
    }
    if (result == TB_DATA_OK)
    {
        result = tb_data_define_table(registry, &machine, tb_data_state_machine_fields,
                                      TB_DATA_COUNT_OF(tb_data_state_machine_fields));
    }
    if (result == TB_DATA_OK)
    {
        result = tb_data_define_table(registry, &script, tb_data_script_fields,
                                      TB_DATA_COUNT_OF(tb_data_script_fields));
    }
    if (result == TB_DATA_OK)
    {
        result = tb_data_define_table(registry, &behavior, tb_data_behavior_fields,
                                      TB_DATA_COUNT_OF(tb_data_behavior_fields));
    }
    return result;
}
