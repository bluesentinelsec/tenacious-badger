/* The project file, `badger-project`: what a project is, how it starts,
 * what it mounts, and what an export needs to know. See docs/data-model.md
 * for each key and why it is so. Version 2 names a project's type (`type`,
 * once `kind`), and adds its binary, version, license, module path and
 * dependencies (decision 0010). Version 3 adds what packages need
 * (decision 0036): dependencies for tests and for one platform, libraries,
 * the engine's version, retractions, replacements and a repository's
 * packages. Version 4 names the language a project is written in (decision
 * 0056). */
#include "data_internal.h"

#include "badger/engine_version.h"
#include "badger/license.h"
#include "badger/naming.h"
#include "badger/semver.h"
#include "badger/str.h"

/* The version of project files this engine writes. */
#define TB_DATA_PROJECT_VERSION 4

/* The four types of project of decision 0010. */
static const char *const tb_data_project_types[] = {"app", "tool", "library", "plugin"};

/* The languages of decision 0056. */
static const char *const tb_data_project_languages[] = {"c", "cpp", "ruby"};
static const char *const tb_data_easings[] = {"smooth", "linear", "cubic"};
static const char *const tb_data_backends[] = {"d3d12",  "d3d11",    "vulkan", "metal",
                                               "opengl", "software", "null"};
static const char *const tb_data_lighting[] = {"raster", "hybrid", "path_tracing"};
static const char *const tb_data_tiers[] = {"low", "medium", "high", "ultra"};

static const tb_data_field_info tb_data_fade_fields[] = {
    {.name = "duration",
     .kind = TB_DATA_KIND_FLOAT,
     .doc = "Seconds the fade takes; 0 cuts.",
     .default_json = "0.35",
     .flags = TB_DATA_FIELD_MINIMUM,
     .minimum = 0},
    {.name = "easing",
     .kind = TB_DATA_KIND_ENUM,
     .doc = "How it moves: smoothstep, at a constant rate, or cubic.",
     .choices = tb_data_easings,
     .choice_count = TB_DATA_COUNT_OF(tb_data_easings)},
    {.name = "color",
     .kind = TB_DATA_KIND_COLOR,
     .doc = "The color it fades through.",
     .default_json = "[0, 0, 0, 1]"},
};

static const tb_data_field_info tb_data_startup_fields[] = {
    {.name = "scene",
     .kind = TB_DATA_KIND_SCENE,
     .doc = "The scene the project starts in; required unless a flow names its initial state."},
};

static const tb_data_field_info tb_data_flow_transition_fields[] = {
    {.name = "on",
     .kind = TB_DATA_KIND_STRING,
     .doc = "What takes it: an event a scene sends, \"next\", or \"timeout\".",
     .requirement = TB_DATA_REQUIRED},
    {.name = "to",
     .kind = TB_DATA_KIND_STRING,
     .doc = "The state it goes to, by name.",
     .requirement = TB_DATA_REQUIRED},
    {.name = "after",
     .kind = TB_DATA_KIND_FLOAT,
     .doc = "For \"timeout\": seconds in the state before it is taken.",
     .flags = TB_DATA_FIELD_MINIMUM,
     .minimum = 0},
    {.name = "fade",
     .kind = TB_DATA_KIND_STRUCT,
     .doc = "The fade between the two scenes.",
     .type = "fade"},
};

static const tb_data_field_info tb_data_flow_state_fields[] = {
    {.name = "scene",
     .kind = TB_DATA_KIND_SCENE,
     .doc = "The scene shown in this state.",
     .requirement = TB_DATA_REQUIRED},
    {.name = "transitions",
     .kind = TB_DATA_KIND_LIST,
     .doc = "What leaves the state, and where to.",
     .element_kind = TB_DATA_KIND_STRUCT,
     .type = "flow_transition"},
};

static const tb_data_field_info tb_data_flow_fields[] = {
    {.name = "initial",
     .kind = TB_DATA_KIND_STRING,
     .doc = "The state the project starts in; none starts in startup.scene, with no flow."},
    {.name = "states",
     .kind = TB_DATA_KIND_MAP,
     .doc = "The states, by name: splash, title, play, credits.",
     .flags = TB_DATA_FIELD_ID_KEYS,
     .element_kind = TB_DATA_KIND_STRUCT,
     .type = "flow_state"},
};

static const tb_data_field_info tb_data_mount_fields[] = {
    {.name = "point",
     .kind = TB_DATA_KIND_STRING,
     .doc = "Where it is mounted in the VFS: Game is what /Game/... names.",
     .default_json = "\"Game\""},
    {.name = "directory",
     .kind = TB_DATA_KIND_STRING,
     .doc = "The directory mounted, relative to the project file's.",
     .default_json = "\"Content\""},
    {.name = "priority",
     .kind = TB_DATA_KIND_INT,
     .doc = "Of two mounts with a file, the higher wins."},
};

static const tb_data_field_info tb_data_package_fields[] = {
    {.name = "path",
     .kind = TB_DATA_KIND_STRING,
     .doc = "The package file, relative to the project file's directory.",
     .requirement = TB_DATA_REQUIRED},
    {.name = "point",
     .kind = TB_DATA_KIND_STRING,
     .doc = "Where it is mounted in the VFS.",
     .default_json = "\"Game\""},
    {.name = "priority",
     .kind = TB_DATA_KIND_INT,
     .doc = "Of two mounts with a file, the higher wins."},
};

static const tb_data_field_info tb_data_content_fields[] = {
    {.name = "mounts",
     .kind = TB_DATA_KIND_LIST,
     .doc = "Directories mounted in development.",
     .default_json = "[{\"point\": \"Game\", \"directory\": \"Content\", \"priority\": 0}]",
     .element_kind = TB_DATA_KIND_STRUCT,
     .type = "mount"},
    {.name = "packages",
     .kind = TB_DATA_KIND_LIST,
     .doc = "Packages mounted in a release, cooked from the mounts.",
     .element_kind = TB_DATA_KIND_STRUCT,
     .type = "package"},
};

static const tb_data_field_info tb_data_settings_fields[] = {
    {.name = "defaults",
     .kind = TB_DATA_KIND_MAP,
     .doc = "Settings' defaults in every build, by name, under the player's own: \"graphics.fov\": "
            "90.",
     .element_kind = TB_DATA_KIND_ANY},
    {.name = "development",
     .kind = TB_DATA_KIND_MAP,
     .doc = "Defaults of development builds, over those.",
     .element_kind = TB_DATA_KIND_ANY},
    {.name = "release",
     .kind = TB_DATA_KIND_MAP,
     .doc = "Defaults of release builds, over those.",
     .element_kind = TB_DATA_KIND_ANY},
};

static const tb_data_field_info tb_data_input_fields[] = {
    {.name = "definitions",
     .kind = TB_DATA_KIND_LIST,
     .doc = "Files of actions and mapping contexts; the engine's ui context is always there.",
     .element_kind = TB_DATA_KIND_RESOURCE,
     .resource = "badger-input"},
    {.name = "contexts",
     .kind = TB_DATA_KIND_LIST,
     .doc = "Contexts pushed at start-up, by name, beneath any a scene pushes.",
     .element_kind = TB_DATA_KIND_STRING},
};

static const tb_data_field_info tb_data_rendering_fields[] = {
    {.name = "backends",
     .kind = TB_DATA_KIND_LIST,
     .doc = "The backends the project allows, in order of preference; none for every backend its "
            "platform builds.",
     .choices = tb_data_backends,
     .choice_count = TB_DATA_COUNT_OF(tb_data_backends),
     .element_kind = TB_DATA_KIND_ENUM},
    {.name = "lighting",
     .kind = TB_DATA_KIND_ENUM,
     .doc = "The lighting mode it starts in; graphics.lighting's default.",
     .choices = tb_data_lighting,
     .choice_count = TB_DATA_COUNT_OF(tb_data_lighting)},
    {.name = "design_resolution",
     .kind = TB_DATA_KIND_VEC2,
     .doc = "The size its screens are designed at, in units, placed on any window by the display "
            "policy.",
     .default_json = "[1920, 1080]",
     .flags = TB_DATA_FIELD_MINIMUM | TB_DATA_FIELD_EXCLUSIVE_MINIMUM,
     .minimum = 0},
    {.name = "minimum_tier",
     .kind = TB_DATA_KIND_ENUM,
     .doc = "The lowest quality tier it supports.",
     .choices = tb_data_tiers,
     .choice_count = TB_DATA_COUNT_OF(tb_data_tiers)},
};

static const tb_data_field_info tb_data_bus_fields[] = {
    {.name = "name",
     .kind = TB_DATA_KIND_STRING,
     .doc = "Its name, which sounds play on.",
     .requirement = TB_DATA_REQUIRED},
    {.name = "parent",
     .kind = TB_DATA_KIND_STRING,
     .doc = "The bus it mixes into.",
     .default_json = "\"master\""},
    {.name = "volume",
     .kind = TB_DATA_KIND_FLOAT,
     .doc = "Its loudness, before the player's volume.",
     .default_json = "1",
     .flags = TB_DATA_FIELD_MINIMUM | TB_DATA_FIELD_MAXIMUM,
     .minimum = 0,
     .maximum = 1},
};

static const tb_data_field_info tb_data_audio_fields[] = {
    {.name = "buses",
     .kind = TB_DATA_KIND_LIST,
     .doc = "The buses sounds play on, beneath the master bus.",
     .default_json = "[{\"name\": \"music\"}, {\"name\": \"effects\"}, {\"name\": \"voice\"}]",
     .element_kind = TB_DATA_KIND_STRUCT,
     .type = "audio_bus"},
};

static const tb_data_field_info tb_data_localization_fields[] = {
    {.name = "default_language",
     .kind = TB_DATA_KIND_STRING,
     .doc = "The language shown when the player's is not supported, by BCP 47 tag.",
     .default_json = "\"en\""},
    {.name = "languages",
     .kind = TB_DATA_KIND_LIST,
     .doc = "The languages supported.",
     .default_json = "[\"en\"]",
     .element_kind = TB_DATA_KIND_STRING},
    {.name = "string_tables",
     .kind = TB_DATA_KIND_LIST,
     .doc = "Files of strings by key, for each language.",
     .element_kind = TB_DATA_KIND_RESOURCE},
};

static const tb_data_field_info tb_data_modules_fields[] = {
    {.name = "engine",
     .kind = TB_DATA_KIND_LIST,
     .doc = "The engine's modules it uses; none for all.",
     .element_kind = TB_DATA_KIND_STRING},
    {.name = "plugins",
     .kind = TB_DATA_KIND_LIST,
     .doc = "Plugins it loads, by name: dlss, fsr.",
     .element_kind = TB_DATA_KIND_STRING},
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
     .doc = "An icon of the sizes Windows uses; none to make one from the project's icon.",
     .resource = ".ico"},
};

static const tb_data_field_info tb_data_macos_fields[] = {
    {.name = "bundle_id",
     .kind = TB_DATA_KIND_STRING,
     .doc = "CFBundleIdentifier; none for the project's id."},
    {.name = "minimum_os",
     .kind = TB_DATA_KIND_STRING,
     .doc = "LSMinimumSystemVersion.",
     .default_json = "\"11.0\""},
    {.name = "category",
     .kind = TB_DATA_KIND_STRING,
     .doc = "LSApplicationCategoryType.",
     .default_json = "\"public.app-category.games\""},
    {.name = "info_plist",
     .kind = TB_DATA_KIND_MAP,
     .doc = "More keys of Info.plist, written as they are.",
     .element_kind = TB_DATA_KIND_ANY},
};

static const tb_data_field_info tb_data_linux_fields[] = {
    {.name = "categories",
     .kind = TB_DATA_KIND_LIST,
     .doc = "The desktop entry's Categories.",
     .default_json = "[\"Game\"]",
     .element_kind = TB_DATA_KIND_STRING},
    {.name = "summary",
     .kind = TB_DATA_KIND_STRING,
     .doc = "AppStream's summary; none for the project's description."},
    {.name = "metadata_license",
     .kind = TB_DATA_KIND_STRING,
     .doc = "AppStream's metadata_license.",
     .default_json = "\"CC0-1.0\""},
    {.name = "project_license",
     .kind = TB_DATA_KIND_STRING,
     .doc = "AppStream's project_license, by SPDX name.",
     .default_json = "\"Apache-2.0\""},
};

static const tb_data_field_info tb_data_platforms_fields[] = {
    {.name = "windows",
     .kind = TB_DATA_KIND_STRUCT,
     .doc = "What a Windows export needs.",
     .type = "platform_windows"},
    {.name = "macos",
     .kind = TB_DATA_KIND_STRUCT,
     .doc = "What a macOS export needs.",
     .type = "platform_macos"},
    {.name = "linux",
     .kind = TB_DATA_KIND_STRUCT,
     .doc = "What a Linux export needs.",
     .type = "platform_linux"},
};

static const tb_data_field_info tb_data_file_type_fields[] = {
    {.name = "extension",
     .kind = TB_DATA_KIND_STRING,
     .doc = "Its extension, without the dot.",
     .requirement = TB_DATA_REQUIRED},
    {.name = "description", .kind = TB_DATA_KIND_STRING, .doc = "What the system calls it."},
    {.name = "icon", .kind = TB_DATA_KIND_RESOURCE, .doc = "Its icon; none for the project's."},
};

static const tb_data_field_info tb_data_application_fields[] = {
    {.name = "single_instance",
     .kind = TB_DATA_KIND_BOOL,
     .doc = "Open files in the running instance rather than start another."},
    {.name = "file_types",
     .kind = TB_DATA_KIND_LIST,
     .doc = "Kinds of file it opens, registered with the system on export.",
     .element_kind = TB_DATA_KIND_STRUCT,
     .type = "file_type"},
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

/* How an importer links a native package (decision 0036). */
static const char *const tb_data_links[] = {"static", "shared"};
/* What a library of a package is. */
static const char *const tb_data_library_kinds[] = {"ruby", "native"};
/* Whether a package of a repository is tagged with it, or alone. */
static const char *const tb_data_releases[] = {"together", "alone"};

static const tb_data_field_info tb_data_dependency_fields[] = {
    {.name = "module",
     .kind = TB_DATA_KIND_STRING,
     .doc = "The package's module path: github.com/user/name, or github.com/user/kit/audio for a "
            "package in a directory of its repository.",
     .requirement = TB_DATA_REQUIRED},
    {.name = "version",
     .kind = TB_DATA_KIND_STRING,
     .doc = "The lowest semantic version of it the project needs; the build takes the highest "
            "that anything asks for.",
     .requirement = TB_DATA_REQUIRED},
    {.name = "link",
     .kind = TB_DATA_KIND_ENUM,
     .doc = "For a native package: static links it into the program, shared beside it.",
     .choices = tb_data_links,
     .choice_count = TB_DATA_COUNT_OF(tb_data_links)},
    {.name = "libraries",
     .kind = TB_DATA_KIND_LIST,
     .doc = "The libraries of it the project takes, by name; none for all.",
     .element_kind = TB_DATA_KIND_STRING},
};

static const tb_data_field_info tb_data_platform_dependencies_fields[] = {
    {.name = "windows",
     .kind = TB_DATA_KIND_LIST,
     .doc = "Packages it uses on Windows only.",
     .element_kind = TB_DATA_KIND_STRUCT,
     .type = "dependency"},
    {.name = "macos",
     .kind = TB_DATA_KIND_LIST,
     .doc = "Packages it uses on macOS only.",
     .element_kind = TB_DATA_KIND_STRUCT,
     .type = "dependency"},
    {.name = "linux",
     .kind = TB_DATA_KIND_LIST,
     .doc = "Packages it uses on Linux only.",
     .element_kind = TB_DATA_KIND_STRUCT,
     .type = "dependency"},
};

static const tb_data_field_info tb_data_library_fields[] = {
    {.name = "name",
     .kind = TB_DATA_KIND_STRING,
     .doc = "Its name, which an importer takes it by.",
     .requirement = TB_DATA_REQUIRED},
    {.name = "kind",
     .kind = TB_DATA_KIND_ENUM,
     .doc = "Ruby code, or a native module of C built by CMake.",
     .choices = tb_data_library_kinds,
     .choice_count = TB_DATA_COUNT_OF(tb_data_library_kinds)},
    {.name = "entry",
     .kind = TB_DATA_KIND_STRING,
     .doc = "For Ruby: the file an importer requires, from the package's root: lib/audio.rb."},
    {.name = "target",
     .kind = TB_DATA_KIND_STRING,
     .doc = "For a native module: its CMake target."},
};

static const tb_data_field_info tb_data_retraction_fields[] = {
    {.name = "version",
     .kind = TB_DATA_KIND_STRING,
     .doc = "A version of this package not to use.",
     .requirement = TB_DATA_REQUIRED},
    {.name = "reason", .kind = TB_DATA_KIND_STRING, .doc = "Why, for the message that skips it."},
};

static const tb_data_field_info tb_data_replacement_fields[] = {
    {.name = "module",
     .kind = TB_DATA_KIND_STRING,
     .doc = "The module path of the package replaced.",
     .requirement = TB_DATA_REQUIRED},
    {.name = "directory",
     .kind = TB_DATA_KIND_STRING,
     .doc = "The directory it is taken from, relative to this file's: ../kit/audio.",
     .requirement = TB_DATA_REQUIRED},
};

static const tb_data_field_info tb_data_repository_package_fields[] = {
    {.name = "directory",
     .kind = TB_DATA_KIND_STRING,
     .doc = "Its directory, relative to the repository's root: audio.",
     .requirement = TB_DATA_REQUIRED},
    {.name = "release",
     .kind = TB_DATA_KIND_ENUM,
     .doc = "together: tagged with the repository, v1.2.0; alone: tagged with its directory, "
            "audio/v1.2.0.",
     .choices = tb_data_releases,
     .choice_count = TB_DATA_COUNT_OF(tb_data_releases)},
};

/* Where `badger build` puts a program's data. */
static const char *const tb_data_build_data[] = {"embed", "archive"};

static const tb_data_field_info tb_data_build_fields[] = {
    {.name = "directories",
     .kind = TB_DATA_KIND_LIST,
     .doc = "In C or C++: the directories of the project whose files the program carries, such as "
            "art/levels, each under that name. data need not be there.",
     .default_json = "[\"data\"]",
     .element_kind = TB_DATA_KIND_STRING},
    {.name = "data",
     .kind = TB_DATA_KIND_ENUM,
     .doc = "Where its data goes: embed compiles it into the program; archive writes "
            "<binary>.bpk beside it. A debug build in C reads them where they are.",
     .default_json = "\"embed\"",
     .choices = tb_data_build_data,
     .choice_count = TB_DATA_COUNT_OF(tb_data_build_data)},
    {.name = "obfuscate",
     .kind = TB_DATA_KIND_BOOL,
     .doc = "Obfuscate its data with a key compiled into the program; this deters casual "
            "extraction and is not security.",
     .default_json = "false"},
};

static const tb_data_field_info tb_data_project_fields[] = {
    {.name = "type",
     .kind = TB_DATA_KIND_ENUM,
     .doc = "What it is: an app (a game or a GUI application), a tool (a command-line program), "
            "a library of Ruby, or a plugin of the studio.",
     .choices = tb_data_project_types,
     .choice_count = TB_DATA_COUNT_OF(tb_data_project_types)},
    {.name = "language",
     .kind = TB_DATA_KIND_ENUM,
     .doc = "What it is written in: c, cpp or ruby.",
     .choices = tb_data_project_languages,
     .choice_count = TB_DATA_COUNT_OF(tb_data_project_languages)},
    {.name = "name",
     .kind = TB_DATA_KIND_STRING,
     .doc = "Its name, as people see it: Weather Report.",
     .requirement = TB_DATA_REQUIRED},
    {.name = "binary",
     .kind = TB_DATA_KIND_STRING,
     .doc = "The program's file name, without .exe, and the project's directory: ASCII letters "
            "keeping their case, digits and single hyphens: Weather-Report."},
    {.name = "project_version",
     .kind = TB_DATA_KIND_STRING,
     .doc = "Its version, a semantic version: MAJOR.MINOR.PATCH.",
     .default_json = "\"0.1.0\""},
    {.name = "description",
     .kind = TB_DATA_KIND_STRING,
     .doc = "A sentence about it, for stores and desktop entries."},
    {.name = "publisher",
     .kind = TB_DATA_KIND_STRING,
     .doc = "Who publishes it, in exports' metadata.",
     .requirement = TB_DATA_REQUIRED_TO_EXPORT,
     .default_json = "\"bluesentinelsec\""},
    {.name = "copyright",
     .kind = TB_DATA_KIND_STRING,
     .doc = "Its copyright line, in exports' metadata.",
     .requirement = TB_DATA_REQUIRED_TO_EXPORT},
    {.name = "license",
     .kind = TB_DATA_KIND_STRING,
     .doc = "Its license: an SPDX identifier or expression, such as MIT, or proprietary."},
    {.name = "id",
     .kind = TB_DATA_KIND_STRING,
     .doc = "A reverse-DNS name, unique to it: io.github.bluesentinelsec.weather-report.",
     .requirement = TB_DATA_REQUIRED},
    {.name = "module",
     .kind = TB_DATA_KIND_STRING,
     .doc = "Its module path, for sharing and fetching, all lowercase: "
            "github.com/bluesentinelsec/weather-report."},
    {.name = "homepage", .kind = TB_DATA_KIND_STRING, .doc = "Its web page, beginning https://."},
    {.name = "icon",
     .kind = TB_DATA_KIND_RESOURCE,
     .doc = "Its icon, a square PNG of at least 512 pixels, from which every platform's are made.",
     .requirement = TB_DATA_REQUIRED_TO_EXPORT,
     .resource = ".png"},
    {.name = "features",
     .kind = TB_DATA_KIND_LIST,
     .doc = "The runtime's features it is granted, by name, such as console (decision 0009).",
     .element_kind = TB_DATA_KIND_STRING},
    {.name = "dependencies",
     .kind = TB_DATA_KIND_LIST,
     .doc = "The packages it uses, each by module path and version.",
     .element_kind = TB_DATA_KIND_STRUCT,
     .type = "dependency"},
    {.name = "test_dependencies",
     .kind = TB_DATA_KIND_LIST,
     .doc = "The packages its tests use, never shipped, and not followed in a package used by "
            "another.",
     .element_kind = TB_DATA_KIND_STRUCT,
     .type = "dependency"},
    {.name = "platform_dependencies",
     .kind = TB_DATA_KIND_STRUCT,
     .doc = "The packages it uses on one platform only, fetched only there.",
     .type = "platform_dependencies"},
    {.name = "libraries",
     .kind = TB_DATA_KIND_LIST,
     .doc = "What a library package offers an importer: each a Ruby entry file or a native "
            "module.",
     .element_kind = TB_DATA_KIND_STRUCT,
     .type = "library"},
    {.name = "engine",
     .kind = TB_DATA_KIND_STRING,
     .doc = "The engine it is built with: latest, a release such as 0.14.0, a commit, or a "
            "directory that begins with ./ or ../; none for latest. Of a package that another "
            "project uses, a release is the lowest that it works with."},
    {.name = "retract",
     .kind = TB_DATA_KIND_LIST,
     .doc = "Versions of this package not to use, each with why.",
     .element_kind = TB_DATA_KIND_STRUCT,
     .type = "retraction"},
    {.name = "replace",
     .kind = TB_DATA_KIND_LIST,
     .doc = "Packages taken from a local directory instead of fetched, while they are developed; "
            "only the project being built's count.",
     .element_kind = TB_DATA_KIND_STRUCT,
     .type = "replacement"},
    {.name = "packages",
     .kind = TB_DATA_KIND_LIST,
     .doc = "At a repository's root: the packages it holds in directories, and how each "
            "releases.",
     .element_kind = TB_DATA_KIND_STRUCT,
     .type = "repository_package"},
    {.name = "build",
     .kind = TB_DATA_KIND_STRUCT,
     .doc = "How badger build ships it, where its flags do not say.",
     .type = "project_build"},
    {.name = "startup",
     .kind = TB_DATA_KIND_STRUCT,
     .doc = "How it starts.",
     .type = "project_startup"},
    {.name = "flow",
     .kind = TB_DATA_KIND_STRUCT,
     .doc = "Its scenes as states, and what moves between them.",
     .type = "flow"},
    {.name = "persistent",
     .kind = TB_DATA_KIND_LIST,
     .doc = "Scenes that live from start to end, across scene changes, as Godot's autoloads.",
     .element_kind = TB_DATA_KIND_SCENE},
    {.name = "content",
     .kind = TB_DATA_KIND_STRUCT,
     .doc = "What it mounts.",
     .type = "project_content"},
    {.name = "settings",
     .kind = TB_DATA_KIND_STRUCT,
     .doc = "Its defaults of settings, under what the player chooses.",
     .type = "project_settings"},
    {.name = "input",
     .kind = TB_DATA_KIND_STRUCT,
     .doc = "Its actions and mapping contexts.",
     .type = "project_input"},
    {.name = "rendering",
     .kind = TB_DATA_KIND_STRUCT,
     .doc = "How it draws.",
     .type = "project_rendering"},
    {.name = "audio", .kind = TB_DATA_KIND_STRUCT, .doc = "How it mixes.", .type = "project_audio"},
    {.name = "localization",
     .kind = TB_DATA_KIND_STRUCT,
     .doc = "The languages it speaks.",
     .type = "project_localization"},
    {.name = "modules",
     .kind = TB_DATA_KIND_STRUCT,
     .doc = "What it is built from.",
     .type = "project_modules"},
    {.name = "platforms",
     .kind = TB_DATA_KIND_STRUCT,
     .doc = "What each platform's export needs beyond the rest.",
     .type = "project_platforms"},
    {.name = "application",
     .kind = TB_DATA_KIND_STRUCT,
     .doc = "What an application does that a game does not; a game ignores it.",
     .type = "project_application"},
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

/* A project in Ruby starts in startup.scene, or in its flow's initial state: one of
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

/* A string key that, when it is not empty, must follow a rule of its own. */
static void tb_data_check_named(tb_data_check *check, const tb_data_node *node, bool valid,
                                const char *reason)
{
    if (node != NULL && tb_data_string(node, NULL)[0] != '\0' && !valid)
    {
        tb_data_check_error(check, node, reason, tb_data_string(node, NULL));
    }
}

/* The keys of version 2 whose values have rules: the binary, the version,
 * the license and the module path. */
static void tb_data_check_identity(tb_data_check *check, tb_data_node *project)
{
    const tb_data_node *const binary = tb_data_get(project, "binary");
    const tb_data_node *const version = tb_data_get(project, "project_version");
    const tb_data_node *const license = tb_data_get(project, "license");
    const tb_data_node *const module = tb_data_get(project, "module");

    tb_data_check_named(check, binary,
                        binary == NULL ||
                            tb_name_check_binary(tb_data_string(binary, NULL)) == TB_NAME_OK,
                        "expected letters, digits and single hyphens, beginning with a letter, "
                        "and no reserved name");
    tb_data_check_named(check, version,
                        version == NULL || tb_semver_is_valid(tb_data_string(version, NULL)),
                        "expected a semantic version, MAJOR.MINOR.PATCH");
    tb_data_check_named(check, license,
                        license == NULL ||
                            tb_license_check(tb_data_string(license, NULL)) == TB_LICENSE_OK,
                        "expected an SPDX license identifier, or proprietary");
    tb_data_check_named(check, module,
                        module == NULL ||
                            tb_name_check_module(tb_data_string(module, NULL)) == TB_NAME_OK,
                        "expected a lowercase module path such as github.com/user/name");
}

/* The dependencies of one list: each a module path and a semantic version. */
static void tb_data_check_dependency_list(tb_data_check *check, const tb_data_node *list)
{
    for (size_t index = 0; list != NULL && index < tb_data_count(list); index++)
    {
        const tb_data_node *const dependency = tb_data_at(list, index);
        const tb_data_node *const module = tb_data_get(dependency, "module");
        const tb_data_node *const version = tb_data_get(dependency, "version");

        tb_data_check_named(check, module,
                            module == NULL ||
                                tb_name_check_module(tb_data_string(module, NULL)) == TB_NAME_OK,
                            "expected a lowercase module path such as github.com/user/name");
        tb_data_check_named(check, version,
                            version == NULL || tb_semver_is_valid(tb_data_string(version, NULL)),
                            "expected a semantic version, MAJOR.MINOR.PATCH");
    }
}

/* Whether a directory of a repository is relative, inside it, and written
 * with `/`: `audio`, `libs/audio`. */
static bool tb_data_relative_directory(const char *text)
{
    size_t begin = 0;
    const size_t length = tb_str_length(text);

    if (length == 0 || text[0] == '/' ||
        tb_str_find_any(text, 0, length, "\\:") != TB_STR_NOT_FOUND)
    {
        return false;
    }
    while (begin <= length)
    {
        size_t end = tb_str_find_char(text, begin, length, '/');
        if (end == TB_STR_NOT_FOUND)
        {
            end = length;
        }
        if (end == begin || (end - begin == 1 && text[begin] == '.') ||
            (end - begin == 2 && text[begin] == '.' && text[begin + 1] == '.'))
        {
            return false;
        }
        begin = end + 1;
    }
    return true;
}

/* What decision 0036 adds: dependencies of every scope, the engine's
 * version, retractions, replacements and a repository's packages. */
static void tb_data_check_packages(tb_data_check *check, tb_data_node *project)
{
    static const char *const scoped[] = {
        "dependencies", "test_dependencies", "platform_dependencies.windows",
        "platform_dependencies.macos", "platform_dependencies.linux"};
    const tb_data_node *const engine = tb_data_get(project, "engine");
    const tb_data_node *const retract = tb_data_get(project, "retract");
    const tb_data_node *const replace = tb_data_get(project, "replace");
    const tb_data_node *const packages = tb_data_get(project, "packages");

    for (size_t index = 0; index < TB_DATA_COUNT_OF(scoped); index++)
    {
        tb_data_check_dependency_list(check, tb_data_find(project, scoped[index]));
    }
    tb_data_check_named(check, engine,
                        engine == NULL || tb_engine_version_read(tb_data_string(engine, NULL)) !=
                                              TB_ENGINE_VERSION_NONE,
                        "expected latest, a release such as 0.14.0, a commit's 40 digits, or a "
                        "directory that begins with ./ or ../");
    for (size_t index = 0; retract != NULL && index < tb_data_count(retract); index++)
    {
        const tb_data_node *const version = tb_data_get(tb_data_at(retract, index), "version");
        tb_data_check_named(check, version,
                            version == NULL || tb_semver_is_valid(tb_data_string(version, NULL)),
                            "expected a semantic version, MAJOR.MINOR.PATCH");
    }
    for (size_t index = 0; replace != NULL && index < tb_data_count(replace); index++)
    {
        const tb_data_node *const module = tb_data_get(tb_data_at(replace, index), "module");
        tb_data_check_named(check, module,
                            module == NULL ||
                                tb_name_check_module(tb_data_string(module, NULL)) == TB_NAME_OK,
                            "expected a lowercase module path such as github.com/user/name");
    }
    for (size_t index = 0; packages != NULL && index < tb_data_count(packages); index++)
    {
        const tb_data_node *const directory = tb_data_get(tb_data_at(packages, index), "directory");
        tb_data_check_named(
            check, directory,
            directory == NULL || tb_data_relative_directory(tb_data_string(directory, NULL)),
            "expected a directory inside the repository, with / between names: audio");
    }
}

/* Whether a project must name the scene it starts in: an app or a plugin in
 * Ruby. One in C or C++ starts in its own main(), with scenes or without. */
static bool tb_data_project_starts_in_a_scene(const tb_data_node *project)
{
    const tb_data_node *const type = tb_data_get(project, "type");
    const tb_data_node *const language = tb_data_get(project, "language");
    if (language == NULL || !tb_str_equal(tb_data_string(language, NULL), "ruby"))
    {
        return false;
    }
    const char *const name = type != NULL ? tb_data_string(type, NULL) : "app";
    return tb_str_equal(name, "app") || tb_str_equal(name, "plugin");
}

static void tb_data_check_project(tb_data_check *check, tb_data_node *project, void *context)
{
    const tb_data_node *const id = tb_data_get(project, "id");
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
    tb_data_check_identity(check, project);
    tb_data_check_packages(check, project);
    if (tb_data_project_starts_in_a_scene(project))
    {
        tb_data_check_start(check, project);
    }
}

/* What version 1 gave an application, where its file left them out, which
 * version 2 writes out: an app's defaults are a game's. */
static void tb_data_migrate_application_defaults(tb_data_node *root)
{
    static const char *const defaults_on[] = {"render_on_demand", "confirm_close"};
    tb_data_node *application = tb_data_get(root, "application");

    if (application == NULL)
    {
        application = tb_data_put(root, "application");
        tb_data_set_object(application);
    }
    if (tb_data_node_shape(application) != TB_DATA_OBJECT)
    {
        return;
    }
    for (size_t index = 0; index < TB_DATA_COUNT_OF(defaults_on); index++)
    {
        if (tb_data_get(application, defaults_on[index]) == NULL)
        {
            tb_data_set_bool(tb_data_put(application, defaults_on[index]), true);
        }
    }
}

/* Version 1 to 2: `kind` becomes `type`, a game or an application an app;
 * an application's own defaults are written out; and the license, and the
 * binary, come from what the platforms' exports named. */
static void tb_data_migrate_project_1(tb_data_check *check, tb_data_node *root, void *context)
{
    tb_data_node *type = NULL;
    const tb_data_node *const license = tb_data_find(root, "platforms.linux.project_license");
    const tb_data_node *const executable = tb_data_find(root, "platforms.windows.executable");
    const tb_data_node *const name = tb_data_get(root, "name");
    char binary[TB_NAME_CAPACITY] = {0};

    (void)check;
    (void)context;
    if (tb_data_get(root, "kind") != NULL)
    {
        (void)tb_data_rename(root, "kind", "type");
    }
    type = tb_data_get(root, "type");
    if (type != NULL && tb_data_node_shape(type) == TB_DATA_STRING)
    {
        const char *const value = tb_data_string(type, NULL);
        if (tb_str_equal(value, "application"))
        {
            tb_data_migrate_application_defaults(root);
        }
        if (tb_str_equal(value, "game") || tb_str_equal(value, "application"))
        {
            tb_data_set_string(type, "app", 3);
        }
    }
    if (tb_data_get(root, "license") == NULL && license != NULL &&
        tb_data_node_shape(license) == TB_DATA_STRING &&
        tb_license_check(tb_data_string(license, NULL)) == TB_LICENSE_OK)
    {
        tb_data_set_copy(tb_data_put(root, "license"), license);
    }
    if (tb_data_get(root, "binary") != NULL)
    {
        return;
    }
    if (executable != NULL && tb_data_node_shape(executable) == TB_DATA_STRING &&
        tb_name_check_binary(tb_data_string(executable, NULL)) == TB_NAME_OK)
    {
        tb_data_set_copy(tb_data_put(root, "binary"), executable);
    }
    else if (name != NULL && tb_data_node_shape(name) == TB_DATA_STRING &&
             tb_name_binary_for(tb_data_string(name, NULL), "app", binary, sizeof(binary)))
    {
        tb_data_set_string(tb_data_put(root, "binary"), binary, tb_str_length(binary));
    }
}

/* Version 2 to 3: what decision 0036 adds to a manifest, its dependencies
 * of every scope, its libraries, the engine's version, retractions,
 * replacements and a repository's packages, are all new keys whose defaults
 * are what a version 2 file meant, and a version 2 dependency is a version 3
 * one linked statically, taking every library. Nothing is moved. */
static void tb_data_migrate_project_2(tb_data_check *check, tb_data_node *root, void *context)
{
    (void)check;
    (void)root;
    (void)context;
}

/* Version 3 to 4: a project was in Ruby, the only language there was, and now
 * says so, since one that says nothing is in C. */
static void tb_data_migrate_project_3(tb_data_check *check, tb_data_node *root, void *context)
{
    (void)check;
    (void)context;
    if (tb_data_get(root, "language") == NULL)
    {
        tb_data_set_string(tb_data_put(root, "language"), "ruby", 4);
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
    TB_DATA_STRUCT("dependency", "A package a project uses.", tb_data_dependency_fields),
    TB_DATA_STRUCT("platform_dependencies", "The packages a project uses on one platform only.",
                   tb_data_platform_dependencies_fields),
    TB_DATA_STRUCT("library", "A library a package offers.", tb_data_library_fields),
    TB_DATA_STRUCT("retraction", "A version of a package not to use.", tb_data_retraction_fields),
    TB_DATA_STRUCT("replacement", "A package taken from a local directory.",
                   tb_data_replacement_fields),
    TB_DATA_STRUCT("repository_package", "A package a repository holds in a directory.",
                   tb_data_repository_package_fields),
    TB_DATA_STRUCT("project_build", "How badger build ships a project.", tb_data_build_fields),
};

tb_data_result tb_data_register_project(tb_data_registry *registry)
{
    const tb_data_type_info project = {
        .name = "project",
        .doc = "A project: an app, a tool, a library or a plugin; its identity, start-up, "
               "content and exports.",
        .check = tb_data_check_project};
    const tb_data_type_info flow = {
        .name = "flow",
        .doc = "A project's scenes as states, and the transitions between them.",
        .check = tb_data_check_flow};
    const tb_data_format_info format = {.name = "badger-project",
                                        .version = TB_DATA_PROJECT_VERSION,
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
    if (result == TB_DATA_OK)
    {
        result =
            tb_data_add_migration(registry, "badger-project", 1, tb_data_migrate_project_1, NULL);
    }
    if (result == TB_DATA_OK)
    {
        result =
            tb_data_add_migration(registry, "badger-project", 2, tb_data_migrate_project_2, NULL);
    }
    if (result == TB_DATA_OK)
    {
        result =
            tb_data_add_migration(registry, "badger-project", 3, tb_data_migrate_project_3, NULL);
    }
    return result;
}
