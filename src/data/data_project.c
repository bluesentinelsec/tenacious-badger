/* The project file, `badger-project`: what a game or an application is, how
 * it starts, what it mounts, and what an export needs to know. See
 * docs/data-model.md for each key and why it is so. */
#include "data_internal.h"

#include "badger/str.h"

static const char *const tb_data_project_kinds[] = {"game", "application"};
static const char *const tb_data_easings[] = {"smooth", "linear", "cubic"};
static const char *const tb_data_backends[] = {"d3d12",  "d3d11",    "vulkan", "metal",
                                               "opengl", "software", "null"};
static const char *const tb_data_lighting[] = {"raster", "hybrid", "path_tracing"};
static const char *const tb_data_tiers[] = {"low", "medium", "high", "ultra"};

static const tb_data_field_info tb_data_fade_fields[] = {
    {.name = "duration",
     .kind = TB_DATA_KIND_FLOAT,
     .default_json = "0.35",
     .flags = TB_DATA_FIELD_MINIMUM,
     .minimum = 0,
     .doc = "Seconds the fade takes; 0 cuts."},
    {.name = "easing",
     .kind = TB_DATA_KIND_ENUM,
     .choices = tb_data_easings,
     .choice_count = TB_DATA_COUNT_OF(tb_data_easings),
     .doc = "How it moves: smoothstep, at a constant rate, or cubic."},
    {.name = "color",
     .kind = TB_DATA_KIND_COLOR,
     .default_json = "[0, 0, 0, 1]",
     .doc = "The color it fades through."},
};

static const tb_data_field_info tb_data_startup_fields[] = {
    {.name = "scene",
     .kind = TB_DATA_KIND_SCENE,
     .doc = "The scene the project starts in; required unless a flow names its initial state."},
};

static const tb_data_field_info tb_data_flow_transition_fields[] = {
    {.name = "on",
     .kind = TB_DATA_KIND_STRING,
     .requirement = TB_DATA_REQUIRED,
     .doc = "What takes it: an event a scene sends, \"next\", or \"timeout\"."},
    {.name = "to",
     .kind = TB_DATA_KIND_STRING,
     .requirement = TB_DATA_REQUIRED,
     .doc = "The state it goes to, by name."},
    {.name = "after",
     .kind = TB_DATA_KIND_FLOAT,
     .flags = TB_DATA_FIELD_MINIMUM,
     .minimum = 0,
     .doc = "For \"timeout\": seconds in the state before it is taken."},
    {.name = "fade",
     .kind = TB_DATA_KIND_STRUCT,
     .type = "fade",
     .doc = "The fade between the two scenes."},
};

static const tb_data_field_info tb_data_flow_state_fields[] = {
    {.name = "scene",
     .kind = TB_DATA_KIND_SCENE,
     .requirement = TB_DATA_REQUIRED,
     .doc = "The scene shown in this state."},
    {.name = "transitions",
     .kind = TB_DATA_KIND_LIST,
     .element_kind = TB_DATA_KIND_STRUCT,
     .type = "flow_transition",
     .doc = "What leaves the state, and where to."},
};

static const tb_data_field_info tb_data_flow_fields[] = {
    {.name = "initial",
     .kind = TB_DATA_KIND_STRING,
     .doc = "The state the project starts in; none starts in startup.scene, with no flow."},
    {.name = "states",
     .kind = TB_DATA_KIND_MAP,
     .element_kind = TB_DATA_KIND_STRUCT,
     .type = "flow_state",
     .flags = TB_DATA_FIELD_ID_KEYS,
     .doc = "The states, by name: splash, title, play, credits."},
};

static const tb_data_field_info tb_data_mount_fields[] = {
    {.name = "point",
     .kind = TB_DATA_KIND_STRING,
     .default_json = "\"Game\"",
     .doc = "Where it is mounted in the VFS: Game is what /Game/... names."},
    {.name = "directory",
     .kind = TB_DATA_KIND_STRING,
     .default_json = "\"Content\"",
     .doc = "The directory mounted, relative to the project file's."},
    {.name = "priority",
     .kind = TB_DATA_KIND_INT,
     .doc = "Of two mounts with a file, the higher wins."},
};

static const tb_data_field_info tb_data_package_fields[] = {
    {.name = "path",
     .kind = TB_DATA_KIND_STRING,
     .requirement = TB_DATA_REQUIRED,
     .doc = "The package file, relative to the project file's directory."},
    {.name = "point",
     .kind = TB_DATA_KIND_STRING,
     .default_json = "\"Game\"",
     .doc = "Where it is mounted in the VFS."},
    {.name = "priority",
     .kind = TB_DATA_KIND_INT,
     .doc = "Of two mounts with a file, the higher wins."},
};

static const tb_data_field_info tb_data_content_fields[] = {
    {.name = "mounts",
     .kind = TB_DATA_KIND_LIST,
     .element_kind = TB_DATA_KIND_STRUCT,
     .type = "mount",
     .default_json = "[{\"point\": \"Game\", \"directory\": \"Content\", \"priority\": 0}]",
     .doc = "Directories mounted in development."},
    {.name = "packages",
     .kind = TB_DATA_KIND_LIST,
     .element_kind = TB_DATA_KIND_STRUCT,
     .type = "package",
     .doc = "Packages mounted in a release, cooked from the mounts."},
};

static const tb_data_field_info tb_data_settings_fields[] = {
    {.name = "defaults",
     .kind = TB_DATA_KIND_MAP,
     .element_kind = TB_DATA_KIND_ANY,
     .doc = "Settings' defaults in every build, by name, under the player's own: \"graphics.fov\": "
            "90."},
    {.name = "development",
     .kind = TB_DATA_KIND_MAP,
     .element_kind = TB_DATA_KIND_ANY,
     .doc = "Defaults of development builds, over those."},
    {.name = "release",
     .kind = TB_DATA_KIND_MAP,
     .element_kind = TB_DATA_KIND_ANY,
     .doc = "Defaults of release builds, over those."},
};

static const tb_data_field_info tb_data_input_fields[] = {
    {.name = "definitions",
     .kind = TB_DATA_KIND_LIST,
     .element_kind = TB_DATA_KIND_RESOURCE,
     .resource = "badger-input",
     .doc = "Files of actions and mapping contexts; the engine's ui context is always there."},
    {.name = "contexts",
     .kind = TB_DATA_KIND_LIST,
     .element_kind = TB_DATA_KIND_STRING,
     .doc = "Contexts pushed at start-up, by name, beneath any a scene pushes."},
};

static const tb_data_field_info tb_data_rendering_fields[] = {
    {.name = "backends",
     .kind = TB_DATA_KIND_LIST,
     .element_kind = TB_DATA_KIND_ENUM,
     .choices = tb_data_backends,
     .choice_count = TB_DATA_COUNT_OF(tb_data_backends),
     .doc = "The backends the project allows, in order of preference; none for every backend its "
            "platform builds."},
    {.name = "lighting",
     .kind = TB_DATA_KIND_ENUM,
     .choices = tb_data_lighting,
     .choice_count = TB_DATA_COUNT_OF(tb_data_lighting),
     .doc = "The lighting mode it starts in; graphics.lighting's default."},
    {.name = "design_resolution",
     .kind = TB_DATA_KIND_VEC2,
     .default_json = "[1920, 1080]",
     .flags = TB_DATA_FIELD_MINIMUM | TB_DATA_FIELD_EXCLUSIVE_MINIMUM,
     .minimum = 0,
     .doc = "The size its screens are designed at, in units, placed on any window by the display "
            "policy."},
    {.name = "minimum_tier",
     .kind = TB_DATA_KIND_ENUM,
     .choices = tb_data_tiers,
     .choice_count = TB_DATA_COUNT_OF(tb_data_tiers),
     .doc = "The lowest quality tier it supports."},
};

static const tb_data_field_info tb_data_bus_fields[] = {
    {.name = "name",
     .kind = TB_DATA_KIND_STRING,
     .requirement = TB_DATA_REQUIRED,
     .doc = "Its name, which sounds play on."},
    {.name = "parent",
     .kind = TB_DATA_KIND_STRING,
     .default_json = "\"master\"",
     .doc = "The bus it mixes into."},
    {.name = "volume",
     .kind = TB_DATA_KIND_FLOAT,
     .default_json = "1",
     .flags = TB_DATA_FIELD_MINIMUM | TB_DATA_FIELD_MAXIMUM,
     .minimum = 0,
     .maximum = 1,
     .doc = "Its loudness, before the player's volume."},
};

static const tb_data_field_info tb_data_audio_fields[] = {
    {.name = "buses",
     .kind = TB_DATA_KIND_LIST,
     .element_kind = TB_DATA_KIND_STRUCT,
     .type = "audio_bus",
     .default_json = "[{\"name\": \"music\"}, {\"name\": \"effects\"}, {\"name\": \"voice\"}]",
     .doc = "The buses sounds play on, beneath the master bus."},
};

static const tb_data_field_info tb_data_localization_fields[] = {
    {.name = "default_language",
     .kind = TB_DATA_KIND_STRING,
     .default_json = "\"en\"",
     .doc = "The language shown when the player's is not supported, by BCP 47 tag."},
    {.name = "languages",
     .kind = TB_DATA_KIND_LIST,
     .element_kind = TB_DATA_KIND_STRING,
     .default_json = "[\"en\"]",
     .doc = "The languages supported."},
    {.name = "string_tables",
     .kind = TB_DATA_KIND_LIST,
     .element_kind = TB_DATA_KIND_RESOURCE,
     .doc = "Files of strings by key, for each language."},
};

static const tb_data_field_info tb_data_modules_fields[] = {
    {.name = "engine",
     .kind = TB_DATA_KIND_LIST,
     .element_kind = TB_DATA_KIND_STRING,
     .doc = "The engine's modules it uses; none for all."},
    {.name = "plugins",
     .kind = TB_DATA_KIND_LIST,
     .element_kind = TB_DATA_KIND_STRING,
     .doc = "Plugins it loads, by name: dlss, fsr."},
    {.name = "game",
     .kind = TB_DATA_KIND_STRING,
     .doc = "Its game module, whose types and behaviors it registers; none for none."},
};

static const tb_data_field_info tb_data_windows_fields[] = {
    {.name = "executable",
     .kind = TB_DATA_KIND_STRING,
     .doc = "The executable's name, without .exe; none for the project's."},
    {.name = "icon",
     .kind = TB_DATA_KIND_RESOURCE,
     .resource = ".ico",
     .doc = "An icon of the sizes Windows uses; none to make one from the project's icon."},
};

static const tb_data_field_info tb_data_macos_fields[] = {
    {.name = "bundle_id",
     .kind = TB_DATA_KIND_STRING,
     .doc = "CFBundleIdentifier; none for the project's id."},
    {.name = "minimum_os",
     .kind = TB_DATA_KIND_STRING,
     .default_json = "\"11.0\"",
     .doc = "LSMinimumSystemVersion."},
    {.name = "category",
     .kind = TB_DATA_KIND_STRING,
     .default_json = "\"public.app-category.games\"",
     .doc = "LSApplicationCategoryType."},
    {.name = "info_plist",
     .kind = TB_DATA_KIND_MAP,
     .element_kind = TB_DATA_KIND_ANY,
     .doc = "More keys of Info.plist, written as they are."},
};

static const tb_data_field_info tb_data_linux_fields[] = {
    {.name = "categories",
     .kind = TB_DATA_KIND_LIST,
     .element_kind = TB_DATA_KIND_STRING,
     .default_json = "[\"Game\"]",
     .doc = "The desktop entry's Categories."},
    {.name = "summary",
     .kind = TB_DATA_KIND_STRING,
     .doc = "AppStream's summary; none for the project's description."},
    {.name = "metadata_license",
     .kind = TB_DATA_KIND_STRING,
     .default_json = "\"CC0-1.0\"",
     .doc = "AppStream's metadata_license."},
    {.name = "project_license",
     .kind = TB_DATA_KIND_STRING,
     .default_json = "\"Apache-2.0\"",
     .doc = "AppStream's project_license, by SPDX name."},
};

static const tb_data_field_info tb_data_platforms_fields[] = {
    {.name = "windows",
     .kind = TB_DATA_KIND_STRUCT,
     .type = "platform_windows",
     .doc = "What a Windows export needs."},
    {.name = "macos",
     .kind = TB_DATA_KIND_STRUCT,
     .type = "platform_macos",
     .doc = "What a macOS export needs."},
    {.name = "linux",
     .kind = TB_DATA_KIND_STRUCT,
     .type = "platform_linux",
     .doc = "What a Linux export needs."},
};

static const tb_data_field_info tb_data_file_type_fields[] = {
    {.name = "extension",
     .kind = TB_DATA_KIND_STRING,
     .requirement = TB_DATA_REQUIRED,
     .doc = "Its extension, without the dot."},
    {.name = "description", .kind = TB_DATA_KIND_STRING, .doc = "What the system calls it."},
    {.name = "icon", .kind = TB_DATA_KIND_RESOURCE, .doc = "Its icon; none for the project's."},
};

static const tb_data_field_info tb_data_application_fields[] = {
    {.name = "single_instance",
     .kind = TB_DATA_KIND_BOOL,
     .doc = "Open files in the running instance rather than start another."},
    {.name = "file_types",
     .kind = TB_DATA_KIND_LIST,
     .element_kind = TB_DATA_KIND_STRUCT,
     .type = "file_type",
     .doc = "Kinds of file it opens, registered with the system on export."},
    {.name = "render_on_demand",
     .kind = TB_DATA_KIND_BOOL,
     .doc = "Draw only when something changed, rather than every frame; an application's default."},
    {.name = "remember_window",
     .kind = TB_DATA_KIND_BOOL,
     .doc = "Open its window where and as large as it last was."},
    {.name = "confirm_close",
     .kind = TB_DATA_KIND_BOOL,
     .doc = "Ask before closing with work not saved; an application's default."},
};

static const tb_data_field_info tb_data_project_fields[] = {
    {.name = "id",
     .kind = TB_DATA_KIND_STRING,
     .requirement = TB_DATA_REQUIRED,
     .doc = "A reverse-DNS name, unique to it: io.github.bluesentinelsec.burrow."},
    {.name = "name",
     .kind = TB_DATA_KIND_STRING,
     .requirement = TB_DATA_REQUIRED,
     .doc = "Its name, as players see it."},
    {.name = "kind",
     .kind = TB_DATA_KIND_ENUM,
     .choices = tb_data_project_kinds,
     .choice_count = TB_DATA_COUNT_OF(tb_data_project_kinds),
     .doc = "A game or an application, which changes defaults."},
    {.name = "description",
     .kind = TB_DATA_KIND_STRING,
     .doc = "A sentence about it, for stores and desktop entries."},
    {.name = "publisher",
     .kind = TB_DATA_KIND_STRING,
     .requirement = TB_DATA_REQUIRED_TO_EXPORT,
     .default_json = "\"bluesentinelsec\"",
     .doc = "Who publishes it, in exports' metadata."},
    {.name = "copyright",
     .kind = TB_DATA_KIND_STRING,
     .requirement = TB_DATA_REQUIRED_TO_EXPORT,
     .doc = "Its copyright line, in exports' metadata."},
    {.name = "homepage", .kind = TB_DATA_KIND_STRING, .doc = "Its web page, beginning https://."},
    {.name = "icon",
     .kind = TB_DATA_KIND_RESOURCE,
     .requirement = TB_DATA_REQUIRED_TO_EXPORT,
     .resource = ".png",
     .doc = "Its icon, a square PNG of at least 512 pixels, from which every platform's are made."},
    {.name = "features",
     .kind = TB_DATA_KIND_LIST,
     .element_kind = TB_DATA_KIND_STRING,
     .doc = "The runtime's features it is granted, by name, such as console (decision 0009)."},
    {.name = "startup",
     .kind = TB_DATA_KIND_STRUCT,
     .type = "project_startup",
     .doc = "How it starts."},
    {.name = "flow",
     .kind = TB_DATA_KIND_STRUCT,
     .type = "flow",
     .doc = "Its scenes as states, and what moves between them."},
    {.name = "persistent",
     .kind = TB_DATA_KIND_LIST,
     .element_kind = TB_DATA_KIND_SCENE,
     .doc = "Scenes that live from start to end, across scene changes, as Godot's autoloads."},
    {.name = "content",
     .kind = TB_DATA_KIND_STRUCT,
     .type = "project_content",
     .doc = "What it mounts."},
    {.name = "settings",
     .kind = TB_DATA_KIND_STRUCT,
     .type = "project_settings",
     .doc = "Its defaults of settings, under what the player chooses."},
    {.name = "input",
     .kind = TB_DATA_KIND_STRUCT,
     .type = "project_input",
     .doc = "Its actions and mapping contexts."},
    {.name = "rendering",
     .kind = TB_DATA_KIND_STRUCT,
     .type = "project_rendering",
     .doc = "How it draws."},
    {.name = "audio", .kind = TB_DATA_KIND_STRUCT, .type = "project_audio", .doc = "How it mixes."},
    {.name = "localization",
     .kind = TB_DATA_KIND_STRUCT,
     .type = "project_localization",
     .doc = "The languages it speaks."},
    {.name = "modules",
     .kind = TB_DATA_KIND_STRUCT,
     .type = "project_modules",
     .doc = "What it is built from."},
    {.name = "platforms",
     .kind = TB_DATA_KIND_STRUCT,
     .type = "project_platforms",
     .doc = "What each platform's export needs beyond the rest."},
    {.name = "application",
     .kind = TB_DATA_KIND_STRUCT,
     .type = "project_application",
     .doc = "What an application does that a game does not; a game ignores it."},
};

/* A reverse-DNS name: two or more labels of `a-z 0-9 -`, separated by dots. */
static bool tb_data_reverse_dns(const char *text)
{
    size_t labels = 0;
    size_t label_length = 0;

    for (size_t index = 0;; index++)
    {
        const char c = text[index];
        if (c == '.' || c == '\0')
        {
            if (label_length == 0)
            {
                return false;
            }
            labels++;
            label_length = 0;
            if (c == '\0')
            {
                return labels >= 2;
            }
            continue;
        }
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-'))
        {
            return false;
        }
        label_length++;
    }
}

/* An application's defaults differ from a game's where the file left them out. */
static void tb_data_application_defaults(tb_data_node *project)
{
    tb_data_node *const application = tb_data_get(project, "application");
    static const char *const defaults_on[] = {"render_on_demand", "confirm_close"};

    if (application == NULL)
    {
        return;
    }
    for (size_t index = 0; index < TB_DATA_COUNT_OF(defaults_on); index++)
    {
        tb_data_node *const value = tb_data_get(application, defaults_on[index]);
        if (value != NULL && tb_data_node_defaulted(value))
        {
            tb_data_set_bool(value, true);
            value->defaulted = true;
        }
    }
}

/* A project starts in startup.scene, or in its flow's initial state: one of
 * them is required, as a required field is. */
static void tb_data_check_start(tb_data_check *check, tb_data_node *project)
{
    const tb_data_node *const scene = tb_data_find(project, "startup.scene");
    const tb_data_node *const initial = tb_data_find(project, "flow.initial");

    if (scene == NULL || initial == NULL || tb_data_string(scene, NULL)[0] != '\0' ||
        tb_data_string(initial, NULL)[0] != '\0')
    {
        return;
    }
    if (tb_data_check_stage(check) == TB_DATA_STAGE_EDIT)
    {
        tb_data_check_warning(check, scene, "missing required value, or a flow's initial state",
                              NULL);
        return;
    }
    tb_data_check_error(check, scene, "missing required value, or a flow's initial state", NULL);
}

static void tb_data_check_project(tb_data_check *check, tb_data_node *project, void *context)
{
    const tb_data_node *const id = tb_data_get(project, "id");
    const tb_data_node *const kind = tb_data_get(project, "kind");
    const tb_data_node *const homepage = tb_data_get(project, "homepage");

    (void)context;
    if (id != NULL && tb_data_string(id, NULL)[0] != '\0' &&
        !tb_data_reverse_dns(tb_data_string(id, NULL)))
    {
        tb_data_check_error(check, id, "expected a reverse-DNS name such as io.github.name.game",
                            tb_data_string(id, NULL));
    }
    if (homepage != NULL && tb_data_string(homepage, NULL)[0] != '\0' &&
        !tb_str_starts_with(tb_data_string(homepage, NULL), "https://") &&
        !tb_str_starts_with(tb_data_string(homepage, NULL), "http://"))
    {
        tb_data_check_error(check, homepage, "expected a web address beginning https://",
                            tb_data_string(homepage, NULL));
    }
    tb_data_check_start(check, project);
    if (kind != NULL && tb_str_equal(tb_data_string(kind, NULL), "application"))
    {
        tb_data_application_defaults(project);
    }
}

/* A flow's initial state, and every transition's, name one of its states. */
static void tb_data_check_flow(tb_data_check *check, tb_data_node *flow, void *context)
{
    const tb_data_node *const states = tb_data_get(flow, "states");
    const tb_data_node *const initial = tb_data_get(flow, "initial");

    (void)context;
    if (states == NULL || tb_data_node_shape(states) != TB_DATA_OBJECT || initial == NULL)
    {
        return;
    }
    if (tb_data_string(initial, NULL)[0] != '\0' &&
        tb_data_get(states, tb_data_string(initial, NULL)) == NULL)
    {
        tb_data_check_error(check, initial, "not one of the flow's states",
                            tb_data_string(initial, NULL));
    }
    if (tb_data_string(initial, NULL)[0] == '\0' && tb_data_count(states) > 0)
    {
        tb_data_check_warning(check, initial, "a flow with states but no initial state", NULL);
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
                tb_data_check_error(check, to, "not one of the flow's states", target);
            }
        }
    }
}

typedef struct tb_data_project_table
{
    tb_data_type_info info;
    const tb_data_field_info *fields;
    size_t count;
} tb_data_project_table;

#define TB_DATA_STRUCT(name, doc, fields)                                                          \
    {{name, TB_DATA_ROLE_STRUCT, doc, NULL, NULL, NULL, NULL}, fields, TB_DATA_COUNT_OF(fields)}

static const tb_data_project_table tb_data_project_tables[] = {
    TB_DATA_STRUCT("fade", "A fade through a color between two scenes.", tb_data_fade_fields),
    TB_DATA_STRUCT("project_startup", "How a project starts.", tb_data_startup_fields),
    TB_DATA_STRUCT("flow_transition", "A way out of a flow's state.",
                   tb_data_flow_transition_fields),
    TB_DATA_STRUCT("flow_state", "A state of a project's flow: a scene, and the ways out of it.",
                   tb_data_flow_state_fields),
    TB_DATA_STRUCT("mount", "A directory mounted in the VFS.", tb_data_mount_fields),
    TB_DATA_STRUCT("package", "A package mounted in the VFS.", tb_data_package_fields),
    TB_DATA_STRUCT("project_content", "What a project mounts.", tb_data_content_fields),
    TB_DATA_STRUCT("project_settings", "A project's defaults of settings, by build.",
                   tb_data_settings_fields),
    TB_DATA_STRUCT("project_input", "A project's actions and mapping contexts.",
                   tb_data_input_fields),
    TB_DATA_STRUCT("project_rendering", "How a project draws.", tb_data_rendering_fields),
    TB_DATA_STRUCT("audio_bus", "A bus of the mixer.", tb_data_bus_fields),
    TB_DATA_STRUCT("project_audio", "How a project mixes.", tb_data_audio_fields),
    TB_DATA_STRUCT("project_localization", "The languages a project speaks.",
                   tb_data_localization_fields),
    TB_DATA_STRUCT("project_modules", "What a project is built from.", tb_data_modules_fields),
    TB_DATA_STRUCT("platform_windows", "What a Windows export needs.", tb_data_windows_fields),
    TB_DATA_STRUCT("platform_macos", "What a macOS export needs.", tb_data_macos_fields),
    TB_DATA_STRUCT("platform_linux", "What a Linux export needs.", tb_data_linux_fields),
    TB_DATA_STRUCT("project_platforms", "What each platform's export needs.",
                   tb_data_platforms_fields),
    TB_DATA_STRUCT("file_type", "A kind of file an application opens.", tb_data_file_type_fields),
    TB_DATA_STRUCT("project_application", "What an application does that a game does not.",
                   tb_data_application_fields),
};

tb_data_result tb_data_register_project(tb_data_registry *registry)
{
    const tb_data_type_info project = {
        .name = "project",
        .doc = "A game or an application: its identity, start-up, content and exports.",
        .check = tb_data_check_project};
    const tb_data_type_info flow = {
        .name = "flow",
        .doc = "A project's scenes as states, and the transitions between them.",
        .check = tb_data_check_flow};
    const tb_data_format_info format = {.name = "badger-project",
                                        .version = 1,
                                        .root_type = "project",
                                        .doc = "A project file, project.json."};
    tb_data_result result = TB_DATA_OK;

    for (size_t index = 0; index < TB_DATA_COUNT_OF(tb_data_project_tables); index++)
    {
        const tb_data_project_table *const table = &tb_data_project_tables[index];
        result = tb_data_define_table(registry, &table->info, table->fields, table->count);
        if (result != TB_DATA_OK)
        {
            return result;
        }
    }
    result = tb_data_define_table(registry, &flow, tb_data_flow_fields,
                                  TB_DATA_COUNT_OF(tb_data_flow_fields));
    if (result == TB_DATA_OK)
    {
        result = tb_data_define_table(registry, &project, tb_data_project_fields,
                                      TB_DATA_COUNT_OF(tb_data_project_fields));
    }
    if (result == TB_DATA_OK)
    {
        result = tb_data_define_format(registry, &format);
    }
    return result;
}
