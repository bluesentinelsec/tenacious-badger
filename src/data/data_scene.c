/* The scene file, `badger-scene`: a world's settings and its actors, which
 * nest, carry components, and may be scenes placed as prefabs. See
 * docs/data-model.md for each key and why it is so. */
#include "data_internal.h"

#include "badger/memory.h"
#include "badger/str.h"

#include <string.h>

static const char *const tb_data_scene_roles[] = {"level",   "menu",    "splash", "overlay",
                                                  "loading", "credits", "tool"};
static const char *const tb_data_skies[] = {"none", "procedural"};
static const char *const tb_data_phases[] = {"tick", "update", "draw"};
static const char *const tb_data_variable_types[] = {"float", "int",  "bool", "string",
                                                     "vec2",  "vec3", "color"};

static const tb_data_field_info tb_data_clock_fields[] = {
    {.name = "tick_rate",
     .kind = TB_DATA_KIND_INT,
     .doc = "Simulation ticks a second; 0 for the engine's engine.tick_rate.",
     .flags = TB_DATA_FIELD_MINIMUM | TB_DATA_FIELD_MAXIMUM,
     .minimum = 0,
     .maximum = 1000},
    {.name = "time_scale",
     .kind = TB_DATA_KIND_FLOAT,
     .doc = "How fast its time runs, as a multiple: 0 stops it, 0.5 is slow motion.",
     .default_json = "1",
     .flags = TB_DATA_FIELD_MINIMUM,
     .minimum = 0},
};

static const tb_data_field_info tb_data_world_fields[] = {
    {.name = "clock",
     .kind = TB_DATA_KIND_STRUCT,
     .doc = "Its simulation's clock.",
     .type = "world_clock"},
    {.name = "gravity",
     .kind = TB_DATA_KIND_VEC3,
     .doc = "Gravity, in meters a second a second.",
     .default_json = "[0, -9.81, 0]"},
    {.name = "physics",
     .kind = TB_DATA_KIND_MAP,
     .doc = "Settings of a physics module, kept as written until the engine has one.",
     .element_kind = TB_DATA_KIND_ANY},
};

static const tb_data_field_info tb_data_fog_fields[] = {
    {.name = "enabled", .kind = TB_DATA_KIND_BOOL, .doc = "Whether there is fog."},
    {.name = "color",
     .kind = TB_DATA_KIND_COLOR,
     .doc = "Its color, linear.",
     .default_json = "[0.5, 0.55, 0.6, 1]"},
    {.name = "density",
     .kind = TB_DATA_KIND_FLOAT,
     .doc = "How thick it is: the fraction of light lost each meter.",
     .default_json = "0.02",
     .flags = TB_DATA_FIELD_MINIMUM,
     .minimum = 0},
};

static const tb_data_field_info tb_data_environment_fields[] = {
    {.name = "background",
     .kind = TB_DATA_KIND_COLOR,
     .doc = "The color behind everything, where there is no sky.",
     .default_json = "[0, 0, 0, 1]"},
    {.name = "sky",
     .kind = TB_DATA_KIND_ENUM,
     .doc = "None, or the engine's procedural sky lit by the scene's directional light.",
     .choices = tb_data_skies,
     .choice_count = TB_DATA_COUNT_OF(tb_data_skies)},
    {.name = "ambient",
     .kind = TB_DATA_KIND_COLOR,
     .doc = "Light that comes from everywhere, linear.",
     .default_json = "[0.03, 0.03, 0.03, 1]"},
    {.name = "exposure",
     .kind = TB_DATA_KIND_FLOAT,
     .doc = "Exposure, in stops above or below the camera's."},
    {.name = "fog", .kind = TB_DATA_KIND_STRUCT, .doc = "Its fog.", .type = "fog"},
};

static const tb_data_field_info tb_data_system_fields[] = {
    {.name = "name",
     .kind = TB_DATA_KIND_STRING,
     .doc = "The system, by its registered name.",
     .requirement = TB_DATA_REQUIRED},
    {.name = "phase",
     .kind = TB_DATA_KIND_ENUM,
     .doc = "When it runs: each tick, each frame before drawing, or while drawing.",
     .choices = tb_data_phases,
     .choice_count = TB_DATA_COUNT_OF(tb_data_phases)},
    {.name = "enabled",
     .kind = TB_DATA_KIND_BOOL,
     .doc = "Whether it runs.",
     .default_json = "true"},
};

static const tb_data_field_info tb_data_context_fields[] = {
    {.name = "context",
     .kind = TB_DATA_KIND_STRING,
     .doc = "A mapping context, by name, from the project's input definitions.",
     .requirement = TB_DATA_REQUIRED},
    {.name = "priority", .kind = TB_DATA_KIND_INT, .doc = "Higher takes input first."},
};

static const tb_data_field_info tb_data_scene_input_fields[] = {
    {.name = "contexts",
     .kind = TB_DATA_KIND_LIST,
     .doc = "Contexts pushed when the scene is entered, and popped when it is left.",
     .element_kind = TB_DATA_KIND_STRUCT,
     .type = "input_context"},
};

static const tb_data_field_info tb_data_scene_audio_fields[] = {
    {.name = "music",
     .kind = TB_DATA_KIND_RESOURCE,
     .doc = "Music looped while it plays; none for silence.",
     .resource = ".wav"},
    {.name = "ambience",
     .kind = TB_DATA_KIND_RESOURCE,
     .doc = "An ambient loop under it; none for none.",
     .resource = ".wav"},
    {.name = "fade",
     .kind = TB_DATA_KIND_FLOAT,
     .doc = "Seconds its music and ambience fade in and out.",
     .default_json = "1",
     .flags = TB_DATA_FIELD_MINIMUM,
     .minimum = 0},
};

static const tb_data_field_info tb_data_transitions_fields[] = {
    {.name = "in", .kind = TB_DATA_KIND_STRUCT, .doc = "The fade into it.", .type = "fade"},
    {.name = "out", .kind = TB_DATA_KIND_STRUCT, .doc = "The fade out of it.", .type = "fade"},
};

static const tb_data_field_info tb_data_variable_fields[] = {
    {.name = "type",
     .kind = TB_DATA_KIND_ENUM,
     .doc = "What it holds.",
     .choices = tb_data_variable_types,
     .choice_count = TB_DATA_COUNT_OF(tb_data_variable_types)},
    {.name = "value",
     .kind = TB_DATA_KIND_ANY,
     .doc = "What it holds first; null for the type's zero."},
};

static const tb_data_field_info tb_data_action_fields[] = {
    {.name = "action",
     .kind = TB_DATA_KIND_STRING,
     .doc = "What is done, by name: scene.replace, audio.play, actor.enable.",
     .requirement = TB_DATA_REQUIRED},
    {.name = "target",
     .kind = TB_DATA_KIND_ACTOR,
     .doc = "The actor it is done to; none for the scene."},
    {.name = "args",
     .kind = TB_DATA_KIND_MAP,
     .doc = "The action's arguments, by name.",
     .element_kind = TB_DATA_KIND_ANY},
};

static const tb_data_field_info tb_data_event_fields[] = {
    {.name = "on",
     .kind = TB_DATA_KIND_STRING,
     .doc = "The event: on_enter, on_exit, or one an actor sends.",
     .requirement = TB_DATA_REQUIRED},
    {.name = "actions",
     .kind = TB_DATA_KIND_LIST,
     .doc = "What is done, in order.",
     .element_kind = TB_DATA_KIND_STRUCT,
     .type = "action"},
};

static const tb_data_field_info tb_data_connection_fields[] = {
    {.name = "event",
     .kind = TB_DATA_KIND_STRING,
     .doc = "The event of this actor's that it answers.",
     .requirement = TB_DATA_REQUIRED},
    {.name = "target",
     .kind = TB_DATA_KIND_ACTOR,
     .doc = "The actor it calls; none for this actor."},
    {.name = "action",
     .kind = TB_DATA_KIND_STRING,
     .doc = "What the target does, by name.",
     .requirement = TB_DATA_REQUIRED},
    {.name = "args",
     .kind = TB_DATA_KIND_MAP,
     .doc = "The action's arguments, by name.",
     .element_kind = TB_DATA_KIND_ANY},
};

static const tb_data_field_info tb_data_actor_fields[] = {
    {.name = "name",
     .kind = TB_DATA_KIND_STRING,
     .doc = "What people call it; its key is what files and code do."},
    {.name = "order",
     .kind = TB_DATA_KIND_INT,
     .doc = "Its place among its siblings: lower first, then by ID."},
    {.name = "enabled",
     .kind = TB_DATA_KIND_BOOL,
     .doc = "Whether it and its children run and are drawn.",
     .default_json = "true"},
    {.name = "tags",
     .kind = TB_DATA_KIND_LIST,
     .doc = "Names to find it and its kind by.",
     .element_kind = TB_DATA_KIND_STRING},
    {.name = "instance",
     .kind = TB_DATA_KIND_SCENE,
     .doc = "A scene placed here as a prefab; none for none."},
    {.name = "overrides",
     .kind = TB_DATA_KIND_MAP,
     .doc = "Values of the instance's that differ here, by \"<actor path>/<component>.<field>\".",
     .element_kind = TB_DATA_KIND_ANY},
    {.name = "components",
     .kind = TB_DATA_KIND_COMPONENTS,
     .doc = "Its components, by type, or type#name for more than one."},
    {.name = "connections",
     .kind = TB_DATA_KIND_LIST,
     .doc = "Its events, and what they call.",
     .element_kind = TB_DATA_KIND_STRUCT,
     .type = "connection"},
    {.name = "children",
     .kind = TB_DATA_KIND_MAP,
     .doc = "Actors inside it, by ID, moving with it.",
     .flags = TB_DATA_FIELD_ID_KEYS,
     .element_kind = TB_DATA_KIND_STRUCT,
     .type = "actor"},
};

static const tb_data_field_info tb_data_scene_fields[] = {
    {.name = "id",
     .kind = TB_DATA_KIND_STRING,
     .doc = "Its ID, made when it is made and never changed.",
     .requirement = TB_DATA_REQUIRED},
    {.name = "name", .kind = TB_DATA_KIND_STRING, .doc = "What people call it."},
    {.name = "extends",
     .kind = TB_DATA_KIND_SCENE,
     .doc = "A scene it is made from and changes; none for none."},
    {.name = "role",
     .kind = TB_DATA_KIND_ENUM,
     .doc = "What it is for, which picks defaults: an overlay pauses what is under it.",
     .choices = tb_data_scene_roles,
     .choice_count = TB_DATA_COUNT_OF(tb_data_scene_roles)},
    {.name = "world", .kind = TB_DATA_KIND_STRUCT, .doc = "Its simulation.", .type = "scene_world"},
    {.name = "environment",
     .kind = TB_DATA_KIND_STRUCT,
     .doc = "Its sky, light and fog.",
     .type = "scene_environment"},
    {.name = "camera",
     .kind = TB_DATA_KIND_ACTOR,
     .doc = "The actor it is seen through; none for its first camera, or the engine's."},
    {.name = "systems",
     .kind = TB_DATA_KIND_LIST,
     .doc = "Systems it runs beyond the engine's.",
     .element_kind = TB_DATA_KIND_STRUCT,
     .type = "scene_system"},
    {.name = "input", .kind = TB_DATA_KIND_STRUCT, .doc = "Its input.", .type = "scene_input"},
    {.name = "audio",
     .kind = TB_DATA_KIND_STRUCT,
     .doc = "Its music and ambience.",
     .type = "scene_audio"},
    {.name = "transitions",
     .kind = TB_DATA_KIND_STRUCT,
     .doc = "Its fades in and out.",
     .type = "scene_transitions"},
    {.name = "variables",
     .kind = TB_DATA_KIND_MAP,
     .doc = "Values its actors and events share, by name.",
     .flags = TB_DATA_FIELD_ID_KEYS,
     .element_kind = TB_DATA_KIND_STRUCT,
     .type = "variable"},
    {.name = "events",
     .kind = TB_DATA_KIND_LIST,
     .doc = "What it does on entering, on leaving, and on events.",
     .element_kind = TB_DATA_KIND_STRUCT,
     .type = "event_handler"},
    {.name = "preload",
     .kind = TB_DATA_KIND_LIST,
     .doc = "Files loaded before it is entered, beyond those its actors name.",
     .element_kind = TB_DATA_KIND_RESOURCE},
    {.name = "actors",
     .kind = TB_DATA_KIND_MAP,
     .doc = "Its actors, by ID.",
     .flags = TB_DATA_FIELD_ID_KEYS,
     .element_kind = TB_DATA_KIND_STRUCT,
     .type = "actor"},
};

/* Whether a components object has a component of a type: `type` or `type#name`. */
static bool tb_data_has_component(const tb_data_node *components, const char *type)
{
    const size_t length = tb_str_length(type);

    for (size_t index = 0; index < tb_data_count(components); index++)
    {
        const char *const key = tb_data_key_at(components, index);
        if (tb_str_starts_with(key, type) && (key[length] == '\0' || key[length] == '#'))
        {
            return true;
        }
    }
    return false;
}

static void tb_data_check_actor_components(tb_data_check *check, tb_data_node *actor, void *context)
{
    const tb_data_node *const components = tb_data_get(actor, "components");

    (void)context;
    if (components == NULL || tb_data_node_shape(components) != TB_DATA_OBJECT)
    {
        return;
    }
    for (size_t index = 0; index < tb_data_count(components); index++)
    {
        const char *const key = tb_data_key_at(components, index);
        if ((tb_str_equal(key, "body") || tb_str_starts_with(key, "body#")) &&
            !tb_data_has_component(components, "collider"))
        {
            tb_data_check_error(check, tb_data_at(components, index),
                                "a body needs a collider on its actor", NULL);
        }
    }
}

/* A variable's value is of its type; null is the type's zero. */
static void tb_data_check_variable(tb_data_check *check, tb_data_node *variable, void *context)
{
    const tb_data_node *const type = tb_data_get(variable, "type");
    tb_data_node *const value = tb_data_get(variable, "value");
    const char *name = NULL;
    size_t length = 0;
    bool fits = false;

    (void)context;
    if (type == NULL || value == NULL)
    {
        return;
    }
    name = tb_data_string(type, NULL);
    if (tb_str_equal(name, "vec2") || tb_str_equal(name, "vec3") || tb_str_equal(name, "color"))
    {
        length = 4;
        if (tb_str_equal(name, "vec2"))
        {
            length = 2;
        }
        else if (tb_str_equal(name, "vec3"))
        {
            length = 3;
        }
    }
    if (tb_data_node_shape(value) == TB_DATA_NULL)
    {
        const double zeros[4] = {0.0, 0.0, 0.0, 0.0};
        if (length > 0)
        {
            tb_data_set_floats(value, zeros, length);
        }
        else if (tb_str_equal(name, "bool"))
        {
            tb_data_set_bool(value, false);
        }
        else if (tb_str_equal(name, "string"))
        {
            tb_data_set_string(value, "", 0);
        }
        else if (tb_str_equal(name, "int"))
        {
            tb_data_set_int(value, 0);
        }
        else
        {
            tb_data_set_float(value, 0.0);
        }
        return;
    }
    if (length > 0)
    {
        double numbers[4] = {0.0, 0.0, 0.0, 0.0};
        fits = tb_data_floats(value, numbers, length);
    }
    else if (tb_str_equal(name, "bool"))
    {
        fits = tb_data_node_shape(value) == TB_DATA_BOOL;
    }
    else if (tb_str_equal(name, "string"))
    {
        fits = tb_data_node_shape(value) == TB_DATA_STRING;
    }
    else if (tb_str_equal(name, "int"))
    {
        fits = tb_data_node_shape(value) == TB_DATA_NUMBER && value->integral;
    }
    else
    {
        fits = tb_data_node_shape(value) == TB_DATA_NUMBER;
    }
    if (!fits)
    {
        tb_data_check_error(check, value, "a value not of the variable's type", name);
    }
}

/* The actor a path of IDs names in a scene, or NULL; `inside_instance` says
 * the path went on into an actor that places a scene, which only that
 * scene's file can resolve. */
static const tb_data_node *tb_data_resolve_actor(const tb_data_node *scene, const char *path,
                                                 bool *inside_instance)
{
    const tb_data_node *actors = tb_data_get(scene, "actors");
    const tb_data_node *actor = NULL;
    char id[80] = {0};
    size_t begin = 0;
    const size_t length = tb_str_length(path);

    *inside_instance = false;
    for (;;)
    {
        const size_t end = tb_data_find_char(path, begin, length, '/');
        const size_t size = end - begin;
        if (actors == NULL || size == 0 || size >= sizeof(id))
        {
            return NULL;
        }
        memcpy(id, path + begin, size);
        id[size] = '\0';
        actor = tb_data_get(actors, id);
        if (actor == NULL)
        {
            return NULL;
        }
        if (end == length)
        {
            return actor;
        }
        {
            const tb_data_node *const instance = tb_data_get(actor, "instance");
            if (instance != NULL && tb_data_string(instance, NULL)[0] != '\0')
            {
                *inside_instance = true;
                return actor;
            }
        }
        actors = tb_data_get(actor, "children");
        begin = end + 1;
    }
}

/* Every actor reference of a scene names one of its actors, and its camera a camera. */
static void tb_data_check_references(tb_data_check *check, const tb_data_node *scene)
{
    const tb_data_node **stack = NULL;
    size_t count = 0;
    size_t capacity = 64;

    stack =
        (const tb_data_node **)tb_blocks_alloc(&check->registry->blocks, capacity * sizeof(*stack));
    stack[count] = scene;
    count++;
    while (count > 0)
    {
        count--;
        const tb_data_node *const node = stack[count];
        if (node->field != NULL && node->field->info.kind == TB_DATA_KIND_ACTOR &&
            node->shape == TB_DATA_STRING && node->length > 0 &&
            tb_data_valid_actor_path(node->text))
        {
            bool inside_instance = false;
            const tb_data_node *const actor =
                tb_data_resolve_actor(scene, node->text, &inside_instance);
            if (actor == NULL)
            {
                tb_data_check_error(check, node, "no such actor in the scene", node->text);
            }
        }
        for (size_t index = 0; index < node->count; index++)
        {
            if (count == capacity)
            {
                capacity *= 2;
                stack = (const tb_data_node **)tb_blocks_realloc_array(
                    &check->registry->blocks, stack, capacity, sizeof(*stack));
            }
            stack[count] = node->items[index];
            count++;
        }
    }
    tb_blocks_free(&check->registry->blocks, stack);
}

static void tb_data_check_camera(tb_data_check *check, const tb_data_node *scene)
{
    const tb_data_node *const camera = tb_data_get(scene, "camera");
    const tb_data_node *actor = NULL;
    const tb_data_node *components = NULL;
    bool inside_instance = false;

    if (camera == NULL || tb_data_string(camera, NULL)[0] == '\0')
    {
        return;
    }
    actor = tb_data_resolve_actor(scene, tb_data_string(camera, NULL), &inside_instance);
    if (actor == NULL || inside_instance)
    {
        return;
    }
    components = tb_data_get(actor, "components");
    if (components == NULL || !tb_data_has_component(components, "camera"))
    {
        tb_data_check_error(check, camera, "an actor without a camera",
                            tb_data_string(camera, NULL));
    }
}

static void tb_data_check_scene(tb_data_check *check, tb_data_node *scene, void *context)
{
    const tb_data_node *const id = tb_data_get(scene, "id");

    (void)context;
    if (id != NULL && tb_data_string(id, NULL)[0] != '\0' &&
        !tb_data_is_id(tb_data_string(id, NULL)))
    {
        tb_data_check_error(check, id, "expected an ID: 1 to 64 of A-Z a-z 0-9 _ -",
                            tb_data_string(id, NULL));
    }
    tb_data_check_references(check, scene);
    tb_data_check_camera(check, scene);
}

typedef struct tb_data_scene_table
{
    tb_data_type_info info;
    const tb_data_field_info *fields;
    size_t count;
} tb_data_scene_table;

#define TB_DATA_SCENE_STRUCT(name, doc, check, fields)                                             \
    {{name, TB_DATA_ROLE_STRUCT, doc, NULL, NULL, check, NULL}, fields, TB_DATA_COUNT_OF(fields)}

static const tb_data_scene_table tb_data_scene_tables[] = {
    TB_DATA_SCENE_STRUCT("world_clock", "A scene's simulation clock.", NULL, tb_data_clock_fields),
    TB_DATA_SCENE_STRUCT("scene_world", "A scene's simulation.", NULL, tb_data_world_fields),
    TB_DATA_SCENE_STRUCT("fog", "Fog.", NULL, tb_data_fog_fields),
    TB_DATA_SCENE_STRUCT("scene_environment", "A scene's sky, light and fog.", NULL,
                         tb_data_environment_fields),
    TB_DATA_SCENE_STRUCT("scene_system", "A system a scene runs.", NULL, tb_data_system_fields),
    TB_DATA_SCENE_STRUCT("input_context", "A mapping context a scene pushes.", NULL,
                         tb_data_context_fields),
    TB_DATA_SCENE_STRUCT("scene_input", "A scene's input.", NULL, tb_data_scene_input_fields),
    TB_DATA_SCENE_STRUCT("scene_audio", "A scene's music and ambience.", NULL,
                         tb_data_scene_audio_fields),
    TB_DATA_SCENE_STRUCT("scene_transitions", "A scene's fades in and out.", NULL,
                         tb_data_transitions_fields),
    TB_DATA_SCENE_STRUCT("variable", "A typed value a scene's actors share.",
                         tb_data_check_variable, tb_data_variable_fields),
    TB_DATA_SCENE_STRUCT("action",
                         "Something done: an action of the engine's or a target's, with arguments.",
                         NULL, tb_data_action_fields),
    TB_DATA_SCENE_STRUCT("event_handler", "What a scene does on an event.", NULL,
                         tb_data_event_fields),
    TB_DATA_SCENE_STRUCT("connection", "An actor's event and what it calls, as Godot's signals.",
                         NULL, tb_data_connection_fields),
};

tb_data_result tb_data_register_scene(tb_data_registry *registry)
{
    const tb_data_type_info actor = {.name = "actor",
                                     .doc =
                                         "Something in a scene: components, and actors inside it.",
                                     .order_field = "order",
                                     .check = tb_data_check_actor_components};
    const tb_data_type_info scene = {.name = "scene",
                                     .doc = "A scene: its world, its actors, and what it does.",
                                     .check = tb_data_check_scene};
    const tb_data_format_info format = {.name = "badger-scene",
                                        .version = 1,
                                        .root_type = "scene",
                                        .doc = "A scene file, name.scene.json."};
    tb_data_result result = TB_DATA_OK;

    for (size_t index = 0; index < TB_DATA_COUNT_OF(tb_data_scene_tables); index++)
    {
        const tb_data_scene_table *const table = &tb_data_scene_tables[index];
        result = tb_data_define_table(registry, &table->info, table->fields, table->count);
        if (result != TB_DATA_OK)
        {
            return result;
        }
    }
    result = tb_data_define_table(registry, &actor, tb_data_actor_fields,
                                  TB_DATA_COUNT_OF(tb_data_actor_fields));
    if (result == TB_DATA_OK)
    {
        result = tb_data_define_table(registry, &scene, tb_data_scene_fields,
                                      TB_DATA_COUNT_OF(tb_data_scene_fields));
    }
    if (result == TB_DATA_OK)
    {
        result = tb_data_define_format(registry, &format);
    }
    return result;
}
