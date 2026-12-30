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
     .doc = "Its size along x, y and z, as a multiple.",
     .default_json = "[1, 1, 1]"},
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
     .doc = "Its size along x and y, as a multiple.",
     .default_json = "[1, 1]"},
    {.name = "layer",
     .kind = TB_DATA_KIND_INT,
     .doc = "What it is drawn over: higher layers are drawn later."},
};

static const tb_data_field_info tb_data_camera_fields[] = {
    {.name = "projection",
     .kind = TB_DATA_KIND_ENUM,
     .doc = "Perspective for 3D, orthographic for 2D and isometric views.",
     .choices = tb_data_projections,
     .choice_count = TB_DATA_COUNT_OF(tb_data_projections)},
    {.name = "fov",
     .kind = TB_DATA_KIND_FLOAT,
     .doc = "The vertical field of view of a perspective camera, in degrees; the player's "
            "graphics.fov wins where a game lets it.",
     .default_json = "70",
     .flags = TB_DATA_MIN_MAX,
     .minimum = 1,
     .maximum = 179},
    {.name = "size",
     .kind = TB_DATA_KIND_FLOAT,
     .doc = "The height an orthographic camera sees, in units.",
     .default_json = "10",
     .flags = TB_DATA_ABOVE},
    {.name = "near",
     .kind = TB_DATA_KIND_FLOAT,
     .doc = "The nearest distance drawn, in meters.",
     .default_json = "0.1",
     .flags = TB_DATA_ABOVE},
    {.name = "far",
     .kind = TB_DATA_KIND_FLOAT,
     .doc = "The farthest distance drawn, in meters.",
     .default_json = "1000",
     .flags = TB_DATA_ABOVE},
};

static const tb_data_field_info tb_data_mesh_fields[] = {
    {.name = "mesh",
     .kind = TB_DATA_KIND_RESOURCE,
     .doc = "The mesh drawn.",
     .requirement = TB_DATA_REQUIRED,
     .resource = "mesh"},
    {.name = "material",
     .kind = TB_DATA_KIND_RESOURCE,
     .doc = "The material it is drawn with; none for the mesh's own, or the engine's graybox grid.",
     .resource = "material"},
    {.name = "visible",
     .kind = TB_DATA_KIND_BOOL,
     .doc = "Whether it is drawn.",
     .default_json = "true"},
    {.name = "cast_shadows",
     .kind = TB_DATA_KIND_BOOL,
     .doc = "Whether it casts shadows.",
     .default_json = "true"},
};

static const tb_data_field_info tb_data_sprite_fields[] = {
    {.name = "sheet",
     .kind = TB_DATA_KIND_RESOURCE,
     .doc = "The sprite sheet its frames come from.",
     .requirement = TB_DATA_REQUIRED,
     .resource = "badger-sprites"},
    {.name = "frame",
     .kind = TB_DATA_KIND_STRING,
     .doc = "The frame shown, by name; none for the sheet's first."},
    {.name = "animation",
     .kind = TB_DATA_KIND_STRING,
     .doc = "The animation played, by name; none for a still frame."},
    {.name = "tint", .kind = TB_DATA_KIND_COLOR, .doc = "A color its texels are multiplied by."},
    {.name = "pivot",
     .kind = TB_DATA_KIND_VEC2,
     .doc = "The point of the frame at its position, from its top left corner, as a fraction of "
            "its size.",
     .default_json = "[0.5, 0.5]",
     .flags = TB_DATA_MIN_MAX,
     .minimum = 0,
     .maximum = 1},
    {.name = "flip_x", .kind = TB_DATA_KIND_BOOL, .doc = "Mirror it left to right."},
    {.name = "flip_y", .kind = TB_DATA_KIND_BOOL, .doc = "Mirror it top to bottom."},
};

static const tb_data_field_info tb_data_light_fields[] = {
    {.name = "type",
     .kind = TB_DATA_KIND_ENUM,
     .doc = "A point, a spot, or a directional light such as the sun.",
     .choices = tb_data_light_types,
     .choice_count = TB_DATA_COUNT_OF(tb_data_light_types)},
    {.name = "color", .kind = TB_DATA_KIND_COLOR, .doc = "Its color, linear."},
    {.name = "intensity",
     .kind = TB_DATA_KIND_FLOAT,
     .doc = "How bright it is, as a multiple of its color.",
     .default_json = "1",
     .flags = TB_DATA_MIN,
     .minimum = 0},
    {.name = "range",
     .kind = TB_DATA_KIND_FLOAT,
     .doc = "How far a point or spot light reaches, in meters.",
     .default_json = "10",
     .flags = TB_DATA_ABOVE},
    {.name = "inner_angle",
     .kind = TB_DATA_KIND_FLOAT,
     .doc = "A spot light's cone at full strength, in degrees from its axis.",
     .default_json = "30",
     .flags = TB_DATA_MIN_MAX,
     .minimum = 0,
     .maximum = 90},
    {.name = "outer_angle",
     .kind = TB_DATA_KIND_FLOAT,
     .doc = "A spot light's cone where it fades to nothing, in degrees from its axis.",
     .default_json = "45",
     .flags = TB_DATA_MIN_MAX,
     .minimum = 0,
     .maximum = 90},
    {.name = "cast_shadows", .kind = TB_DATA_KIND_BOOL, .doc = "Whether it casts shadows."},
};

static const tb_data_field_info tb_data_audio_source_fields[] = {
    {.name = "sound",
     .kind = TB_DATA_KIND_RESOURCE,
     .doc = "The sound played.",
     .requirement = TB_DATA_REQUIRED,
     .resource = ".wav"},
    {.name = "bus",
     .kind = TB_DATA_KIND_STRING,
     .doc = "The audio bus it plays on, by name, from the project's audio.buses.",
     .default_json = "\"effects\""},
    {.name = "volume",
     .kind = TB_DATA_KIND_FLOAT,
     .doc = "Its loudness, as a multiple.",
     .default_json = "1",
     .flags = TB_DATA_MIN,
     .minimum = 0},
    {.name = "pitch",
     .kind = TB_DATA_KIND_FLOAT,
     .doc = "Its speed, as a multiple: 2 is an octave up.",
     .default_json = "1",
     .flags = TB_DATA_ABOVE},
    {.name = "loop",
     .kind = TB_DATA_KIND_BOOL,
     .doc = "Play it again from the start when it ends."},
    {.name = "play_on_enter",
     .kind = TB_DATA_KIND_BOOL,
     .doc = "Start it when the scene is entered."},
    {.name = "spatial",
     .kind = TB_DATA_KIND_BOOL,
     .doc = "Place it in the world, heard from the listener, rather than in the player's ears.",
     .default_json = "true"},
    {.name = "range",
     .kind = TB_DATA_KIND_FLOAT,
     .doc = "How far a spatial sound is heard, in meters.",
     .default_json = "20",
     .flags = TB_DATA_ABOVE},
};

static const tb_data_field_info tb_data_audio_listener_fields[] = {
    {.name = "volume",
     .kind = TB_DATA_KIND_FLOAT,
     .doc = "How loud it hears, as a multiple.",
     .default_json = "1",
     .flags = TB_DATA_MIN,
     .minimum = 0},
};

static const tb_data_field_info tb_data_gui_fields[] = {
    {.name = "layout",
     .kind = TB_DATA_KIND_RESOURCE,
     .doc = "The layout file the widgets are built from.",
     .requirement = TB_DATA_REQUIRED,
     .resource = "badger-gui"},
    {.name = "theme",
     .kind = TB_DATA_KIND_RESOURCE,
     .doc = "The theme they are drawn with; none for the game's.",
     .resource = "badger-theme"},
    {.name = "layer",
     .kind = TB_DATA_KIND_INT,
     .doc = "What it is drawn over: higher layers are drawn later, and take input first."},
    {.name = "focus",
     .kind = TB_DATA_KIND_BOOL,
     .doc = "Take the keyboard and gamepad's focus when the scene is entered.",
     .default_json = "true"},
};

static const tb_data_field_info tb_data_text_fields[] = {
    {.name = "text",
     .kind = TB_DATA_KIND_STRING,
     .doc = "What it says; a key of a string table, or the text itself.",
     .requirement = TB_DATA_REQUIRED},
    {.name = "role",
     .kind = TB_DATA_KIND_ENUM,
     .doc = "The font role it is set in.",
     .choices = tb_data_font_roles,
     .choice_count = TB_DATA_COUNT_OF(tb_data_font_roles)},
    {.name = "size",
     .kind = TB_DATA_KIND_FLOAT,
     .doc = "Its size, in units of the design resolution.",
     .default_json = "18",
     .flags = TB_DATA_ABOVE},
    {.name = "color", .kind = TB_DATA_KIND_COLOR, .doc = "Its color."},
    {.name = "align",
     .kind = TB_DATA_KIND_ENUM,
     .doc = "How its lines are aligned.",
     .choices = tb_data_alignments,
     .choice_count = TB_DATA_COUNT_OF(tb_data_alignments)},
    {.name = "wrap_width",
     .kind = TB_DATA_KIND_FLOAT,
     .doc = "The width its lines wrap at, in units; 0 for no wrapping.",
     .flags = TB_DATA_MIN,
     .minimum = 0},
};

static const tb_data_field_info tb_data_collider_fields[] = {
    {.name = "shape",
     .kind = TB_DATA_KIND_ENUM,
     .doc = "Its shape: a box, a sphere, a capsule, or a mesh.",
     .choices = tb_data_shapes,
     .choice_count = TB_DATA_COUNT_OF(tb_data_shapes)},
    {.name = "size",
     .kind = TB_DATA_KIND_VEC3,
     .doc = "A box's size along x, y and z, in meters.",
     .default_json = "[1, 1, 1]",
     .flags = TB_DATA_MIN,
     .minimum = 0},
    {.name = "radius",
     .kind = TB_DATA_KIND_FLOAT,
     .doc = "A sphere's or a capsule's radius, in meters.",
     .default_json = "0.5",
     .flags = TB_DATA_ABOVE},
    {.name = "height",
     .kind = TB_DATA_KIND_FLOAT,
     .doc = "A capsule's height, end to end, in meters.",
     .default_json = "2",
     .flags = TB_DATA_ABOVE},
    {.name = "mesh",
     .kind = TB_DATA_KIND_RESOURCE,
     .doc = "A mesh shape's mesh.",
     .resource = "mesh"},
};

static const tb_data_field_info tb_data_body_fields[] = {
    {.name = "type",
     .kind = TB_DATA_KIND_ENUM,
     .doc =
         "Static, never moved; dynamic, moved by the simulation; or kinematic, moved by the game.",
     .choices = tb_data_body_types,
     .choice_count = TB_DATA_COUNT_OF(tb_data_body_types)},
    {.name = "mass",
     .kind = TB_DATA_KIND_FLOAT,
     .doc = "A dynamic body's mass, in kilograms.",
     .default_json = "1",
     .flags = TB_DATA_ABOVE},
    {.name = "gravity_scale",
     .kind = TB_DATA_KIND_FLOAT,
     .doc = "How much the world's gravity pulls it, as a multiple.",
     .default_json = "1"},
};

static const tb_data_field_info tb_data_trigger_fields[] = {
    {.name = "shape",
     .kind = TB_DATA_KIND_ENUM,
     .doc = "Its shape: a box or a sphere.",
     .choices = tb_data_trigger_shapes,
     .choice_count = TB_DATA_COUNT_OF(tb_data_trigger_shapes)},
    {.name = "size",
     .kind = TB_DATA_KIND_VEC3,
     .doc = "A box's size along x, y and z, in meters.",
     .default_json = "[1, 1, 1]",
     .flags = TB_DATA_MIN,
     .minimum = 0},
    {.name = "radius",
     .kind = TB_DATA_KIND_FLOAT,
     .doc = "A sphere's radius, in meters.",
     .default_json = "0.5",
     .flags = TB_DATA_ABOVE},
    {.name = "tags",
     .kind = TB_DATA_KIND_LIST,
     .doc = "The tags of the actors it notices; none for every actor.",
     .element_kind = TB_DATA_KIND_STRING},
    {.name = "on_enter",
     .kind = TB_DATA_KIND_STRING,
     .doc = "The event it sends when an actor comes in.",
     .default_json = "\"entered\""},
    {.name = "on_exit",
     .kind = TB_DATA_KIND_STRING,
     .doc = "The event it sends when an actor leaves.",
     .default_json = "\"exited\""},
};

static const tb_data_field_info tb_data_animator_fields[] = {
    {.name = "skeleton",
     .kind = TB_DATA_KIND_RESOURCE,
     .doc = "The skeleton it animates.",
     .requirement = TB_DATA_REQUIRED,
     .resource = "skeleton"},
    {.name = "animation",
     .kind = TB_DATA_KIND_STRING,
     .doc = "The animation played, by name; none for the bind pose."},
    {.name = "speed",
     .kind = TB_DATA_KIND_FLOAT,
     .doc = "How fast it plays, as a multiple.",
     .default_json = "1",
     .flags = TB_DATA_MIN,
     .minimum = 0},
    {.name = "loop",
     .kind = TB_DATA_KIND_BOOL,
     .doc = "Play it again from the start when it ends.",
     .default_json = "true"},
    {.name = "play_on_enter",
     .kind = TB_DATA_KIND_BOOL,
     .doc = "Start it when the scene is entered.",
     .default_json = "true"},
};

static const tb_data_field_info tb_data_input_actions_fields[] = {
    {.name = "context",
     .kind = TB_DATA_KIND_STRING,
     .doc = "The input mapping context its actions come from, by name, from the project's input "
            "definitions.",
     .requirement = TB_DATA_REQUIRED},
    {.name = "priority",
     .kind = TB_DATA_KIND_INT,
     .doc = "The context's priority while the actor is enabled: higher takes input first."},
};

static const tb_data_field_info tb_data_transition_fields[] = {
    {.name = "on",
     .kind = TB_DATA_KIND_STRING,
     .doc = "The event that takes it.",
     .requirement = TB_DATA_REQUIRED},
    {.name = "to",
     .kind = TB_DATA_KIND_STRING,
     .doc = "The state it goes to, by name.",
     .requirement = TB_DATA_REQUIRED},
};

static const tb_data_field_info tb_data_state_fields[] = {
    {.name = "on_enter",
     .kind = TB_DATA_KIND_LIST,
     .doc = "What is done when the state is entered.",
     .element_kind = TB_DATA_KIND_STRUCT,
     .type = "action"},
    {.name = "on_exit",
     .kind = TB_DATA_KIND_LIST,
     .doc = "What is done when the state is left.",
     .element_kind = TB_DATA_KIND_STRUCT,
     .type = "action"},
    {.name = "transitions",
     .kind = TB_DATA_KIND_LIST,
     .doc = "The events that leave it, and the states they go to.",
     .element_kind = TB_DATA_KIND_STRUCT,
     .type = "state_transition"},
};

static const tb_data_field_info tb_data_state_machine_fields[] = {
    {.name = "states",
     .kind = TB_DATA_KIND_MAP,
     .doc = "Its states, by name.",
     .requirement = TB_DATA_REQUIRED,
     .flags = TB_DATA_FIELD_ID_KEYS,
     .element_kind = TB_DATA_KIND_STRUCT,
     .type = "state"},
    {.name = "initial",
     .kind = TB_DATA_KIND_STRING,
     .doc = "The state it starts in.",
     .requirement = TB_DATA_REQUIRED},
};

static const tb_data_field_info tb_data_timer_fields[] = {
    {.name = "duration",
     .kind = TB_DATA_KIND_FLOAT,
     .doc = "How long it runs, in seconds of the scene's clock.",
     .default_json = "1",
     .flags = TB_DATA_ABOVE},
    {.name = "repeat", .kind = TB_DATA_KIND_BOOL, .doc = "Start again each time it ends."},
    {.name = "autostart",
     .kind = TB_DATA_KIND_BOOL,
     .doc = "Start it when the scene is entered.",
     .default_json = "true"},
    {.name = "event",
     .kind = TB_DATA_KIND_STRING,
     .doc = "The event it sends when it ends.",
     .default_json = "\"timeout\""},
};

static const tb_data_field_info tb_data_spawner_fields[] = {
    {.name = "scene",
     .kind = TB_DATA_KIND_SCENE,
     .doc = "The scene each spawn places, as a prefab.",
     .requirement = TB_DATA_REQUIRED},
    {.name = "count",
     .kind = TB_DATA_KIND_INT,
     .doc = "How many it places each time; 0 for none.",
     .default_json = "1",
     .flags = TB_DATA_MIN,
     .minimum = 0},
    {.name = "interval",
     .kind = TB_DATA_KIND_FLOAT,
     .doc = "Seconds between spawns; 0 spawns once.",
     .default_json = "1",
     .flags = TB_DATA_MIN,
     .minimum = 0},
    {.name = "max_alive",
     .kind = TB_DATA_KIND_INT,
     .doc = "How many of its spawns may live at once; 0 for no limit.",
     .flags = TB_DATA_MIN,
     .minimum = 0},
    {.name = "spawn_on_enter",
     .kind = TB_DATA_KIND_BOOL,
     .doc = "Spawn when the scene is entered, rather than on an event."},
};

static const tb_data_field_info tb_data_script_fields[] = {
    {.name = "class",
     .kind = TB_DATA_KIND_STRING,
     .doc = "The script's class, by the name it registers.",
     .requirement = TB_DATA_REQUIRED},
    {.name = "properties",
     .kind = TB_DATA_KIND_MAP,
     .doc = "Values of the class's properties, typed by what the class registers.",
     .element_kind = TB_DATA_KIND_ANY},
};

static const tb_data_field_info tb_data_behavior_fields[] = {
    {.name = "type",
     .kind = TB_DATA_KIND_STRING,
     .doc = "The behavior, by the name the game module registers it by.",
     .requirement = TB_DATA_REQUIRED},
    {.name = "properties",
     .kind = TB_DATA_KIND_MAP,
     .doc = "Values of the behavior's properties, typed by what it registers.",
     .element_kind = TB_DATA_KIND_ANY},
};

/* The key of the class a script names, and of the behavior a behavior names. */
static char tb_data_class_key[] = "class";
static char tb_data_type_key[] = "type";

/* A script's or a behavior's properties, checked by the struct type its
 * class registered, when it has registered; kept as written until then. */
static void tb_data_check_properties(tb_data_check *check, tb_data_node *object, void *context)
{
    const char *const key = (const char *)context;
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
