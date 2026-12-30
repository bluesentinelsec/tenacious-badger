/* The engine's formats' own checks, beyond each field's: references to
 * actors, a scene's camera, bodies and colliders, state machines, script
 * properties typed by their class, variables, a project's start, its flow,
 * its id, and the defaults an application changes. */
#include "badger/data.h"
#include "badger/fmt.h"
#include "badger/memory.h"
#include "badger/str.h"
#include "badger/test.h"
#include "data_fixture.h"

#include <string.h>

/* A scene of the given actors and top-level keys, loaded for running. */
static tb_data_result load_scene(const tb_data_registry *registry, const char *members,
                                 tb_data_document **document, tb_data_diagnostics *diagnostics)
{
    char *const text =
        tb_fmt_string(NULL, "{\"format\":\"badger-scene\",\"version\":1,\"id\":\"s\",%s}", members);
    tb_data_result result = TB_DATA_OK;

    result = data_load(registry, text, TB_DATA_STAGE_RUN, document, diagnostics);
    tb_str_free(NULL, text);
    return result;
}

TB_TEST(data_engine_formats, actor_references_name_actors_of_the_scene)
{
    tb_data_registry *const registry = data_engine_registry();
    tb_data_diagnostics *const diagnostics = tb_data_diagnostics_create();
    tb_data_document *document = NULL;

    TB_TEST_EXPECT_UINT(
        load_scene(
            registry,
            "\"camera\":\"ship/eye\","
            "\"events\":[{\"on\":\"on_enter\",\"actions\":[{\"action\":\"actor.enable\","
            "\"target\":\"ship/gun\"},{\"action\":\"actor.enable\",\"target\":\"ship/none\"},"
            "{\"action\":\"actor.enable\",\"target\":\"door/hinge/pin\"},"
            "{\"action\":\"actor.enable\",\"target\":\"bad path\"}]}],"
            "\"actors\":{\"ship\":{\"children\":{\"gun\":{},\"eye\":{\"components\":{"
            "\"camera\":{}}}}},\"door\":{\"instance\":\"/Game/door.scene.json\"}}",
            &document, diagnostics),
        ==, TB_DATA_INVALID);
    data_print(diagnostics);
    TB_TEST_EXPECT_UINT(tb_data_diagnostics_errors(diagnostics), ==, 2);
    TB_TEST_EXPECT(data_find(diagnostics, TB_DATA_ERROR, "$.events[0].actions[1].target",
                             "no such actor in the scene", NULL));
    TB_TEST_EXPECT(data_find(diagnostics, TB_DATA_ERROR, "$.events[0].actions[3].target",
                             "expected an actor's path of IDs", NULL));
    tb_data_diagnostics_destroy(diagnostics);
    tb_data_registry_destroy(registry);
}

TB_TEST(data_engine_formats, a_scene_camera_is_an_actor_with_a_camera)
{
    tb_data_registry *const registry = data_engine_registry();
    tb_data_diagnostics *const diagnostics = tb_data_diagnostics_create();
    tb_data_document *document = NULL;

    TB_TEST_EXPECT_UINT(load_scene(registry, "\"camera\":\"ship\",\"actors\":{\"ship\":{}}",
                                   &document, diagnostics),
                        ==, TB_DATA_INVALID);
    TB_TEST_EXPECT(
        data_find(diagnostics, TB_DATA_ERROR, "$.camera", "an actor without a camera", NULL));
    tb_data_diagnostics_destroy(diagnostics);
    tb_data_registry_destroy(registry);
}

TB_TEST(data_engine_formats, a_body_needs_a_collider)
{
    tb_data_registry *const registry = data_engine_registry();
    tb_data_diagnostics *const diagnostics = tb_data_diagnostics_create();
    tb_data_document *document = NULL;

    TB_TEST_EXPECT_UINT(
        load_scene(registry,
                   "\"actors\":{\"rock\":{\"components\":{\"body\":{\"type\":\"dynamic\"}}},"
                   "\"crate\":{\"components\":{\"body\":{},\"collider#top\":{}}}}",
                   &document, diagnostics),
        ==, TB_DATA_INVALID);
    TB_TEST_EXPECT_UINT(tb_data_diagnostics_errors(diagnostics), ==, 1);
    TB_TEST_EXPECT(data_find(diagnostics, TB_DATA_ERROR, "$.actors.rock.components.body",
                             "a body needs a collider on its actor", NULL));
    tb_data_diagnostics_destroy(diagnostics);
    tb_data_registry_destroy(registry);
}

TB_TEST(data_engine_formats, a_state_machine_names_its_own_states)
{
    tb_data_registry *const registry = data_engine_registry();
    tb_data_diagnostics *const diagnostics = tb_data_diagnostics_create();
    tb_data_document *document = NULL;

    TB_TEST_EXPECT_UINT(
        load_scene(registry,
                   "\"actors\":{\"door\":{\"components\":{\"state_machine\":{\"initial\":\"ajar\","
                   "\"states\":{\"open\":{\"transitions\":[{\"on\":\"push\",\"to\":\"shut\"}]},"
                   "\"closed\":{\"transitions\":[{\"on\":\"pull\",\"to\":\"open\"}]}}}}},"
                   "\"empty\":{\"components\":{\"state_machine\":{}}}}",
                   &document, diagnostics),
        ==, TB_DATA_INVALID);
    data_print(diagnostics);
    TB_TEST_EXPECT_UINT(tb_data_diagnostics_errors(diagnostics), ==, 4);
    TB_TEST_EXPECT(data_find(diagnostics, TB_DATA_ERROR,
                             "$.actors.door.components.state_machine.initial",
                             "not one of the states", NULL));
    TB_TEST_EXPECT(data_find(diagnostics, TB_DATA_ERROR,
                             "$.actors.door.components.state_machine.states.open.transitions[0].to",
                             "not one of the states", NULL));
    TB_TEST_EXPECT(data_find(diagnostics, TB_DATA_ERROR,
                             "$.actors.empty.components.state_machine.states",
                             "missing required value", NULL));
    TB_TEST_EXPECT(data_find(diagnostics, TB_DATA_ERROR,
                             "$.actors.empty.components.state_machine.initial",
                             "missing required value", NULL));
    tb_data_diagnostics_destroy(diagnostics);
    tb_data_registry_destroy(registry);
}

/* A script class registers its properties as a struct type, as the script
 * binding does when the script loads: from then on they are typed and
 * filled in; before, they are kept as written, with a warning. */
TB_TEST(data_engine_formats, script_properties_are_typed_by_their_class)
{
    tb_data_registry *const registry = data_engine_registry();
    tb_data_diagnostics *const diagnostics = tb_data_diagnostics_create();
    tb_data_document *document = NULL;
    tb_data_type *ship = NULL;
    const char *const members =
        "\"actors\":{\"player\":{\"components\":{\"script\":{\"class\":\"Ship\","
        "\"properties\":{\"speed\":\"fast\"}}}}}";
    char *written = NULL;

    TB_TEST_EXPECT_UINT(load_scene(registry, members, &document, diagnostics), ==, TB_DATA_OK);
    TB_TEST_EXPECT(data_find(diagnostics, TB_DATA_WARNING,
                             "$.actors.player.components.script.class",
                             "a class not registered; its properties are kept as written", NULL));
    written = data_save(document);
    TB_TEST_EXPECT(data_contains(written, "\"speed\": \"fast\""));
    tb_free(written);
    tb_data_document_destroy(document);

    TB_TEST_REQUIRE_UINT(
        tb_data_define_type(registry, &(tb_data_type_info){.name = "Ship", .origin = "script"},
                            &ship),
        ==, TB_DATA_OK);
    TB_TEST_REQUIRE_UINT(tb_data_add_field(ship, &(tb_data_field_info){.name = "speed",
                                                                       .kind = TB_DATA_KIND_FLOAT,
                                                                       .default_json = "4"}),
                         ==, TB_DATA_OK);
    TB_TEST_REQUIRE_UINT(tb_data_add_field(ship, &(tb_data_field_info){.name = "lives",
                                                                       .kind = TB_DATA_KIND_INT,
                                                                       .default_json = "3"}),
                         ==, TB_DATA_OK);
    tb_data_diagnostics_clear(diagnostics);
    TB_TEST_EXPECT_UINT(load_scene(registry, members, &document, diagnostics), ==, TB_DATA_INVALID);
    TB_TEST_EXPECT(data_find(diagnostics, TB_DATA_ERROR,
                             "$.actors.player.components.script.properties.speed",
                             "expected a number", NULL));
    tb_data_diagnostics_clear(diagnostics);
    TB_TEST_REQUIRE_UINT(load_scene(registry,
                                    "\"actors\":{\"player\":{\"components\":{\"script\":{"
                                    "\"class\":\"Ship\",\"properties\":{\"speed\":6.5}}}}}",
                                    &document, diagnostics),
                         ==, TB_DATA_OK);
    written = data_save(document);
    TB_TEST_EXPECT(data_contains(written, "\"speed\": 6.5,"));
    TB_TEST_EXPECT(data_contains(written, "\"lives\": 3"));
    tb_free(written);
    tb_data_document_destroy(document);

    /* A class that names a component is not a class. */
    tb_data_diagnostics_clear(diagnostics);
    TB_TEST_EXPECT_UINT(load_scene(registry,
                                   "\"actors\":{\"player\":{\"components\":{\"behavior\":{"
                                   "\"type\":\"light\"}}}}",
                                   &document, diagnostics),
                        ==, TB_DATA_INVALID);
    TB_TEST_EXPECT(data_find(diagnostics, TB_DATA_ERROR, "$.actors.player.components.behavior.type",
                             "not a struct type", NULL));
    tb_data_diagnostics_destroy(diagnostics);
    tb_data_registry_destroy(registry);
}

TB_TEST(data_engine_formats, variables_hold_values_of_their_type)
{
    tb_data_registry *const registry = data_engine_registry();
    tb_data_diagnostics *const diagnostics = tb_data_diagnostics_create();
    tb_data_document *document = NULL;
    tb_data_node *variables = NULL;

    TB_TEST_EXPECT_UINT(load_scene(registry,
                                   "\"variables\":{\"score\":{\"type\":\"int\",\"value\":1.5},"
                                   "\"name\":{\"type\":\"string\",\"value\":2},"
                                   "\"spot\":{\"type\":\"vec3\",\"value\":[1,2]},"
                                   "\"on\":{\"type\":\"bool\",\"value\":\"yes\"},"
                                   "\"speed\":{\"value\":\"x\"}}",
                                   &document, diagnostics),
                        ==, TB_DATA_INVALID);
    TB_TEST_EXPECT_UINT(tb_data_diagnostics_errors(diagnostics), ==, 5);
    TB_TEST_EXPECT(data_find(diagnostics, TB_DATA_ERROR, "$.variables.score.value",
                             "a value not of the variable's type", NULL));
    tb_data_diagnostics_clear(diagnostics);
    TB_TEST_REQUIRE_UINT(
        load_scene(registry,
                   "\"variables\":{\"score\":{\"type\":\"int\"},\"tint\":{\"type\":\"color\"},"
                   "\"title\":{\"type\":\"string\"},\"won\":{\"type\":\"bool\"},"
                   "\"speed\":{},\"spot\":{\"type\":\"vec2\",\"value\":[1,2]}}",
                   &document, diagnostics),
        ==, TB_DATA_OK);
    variables = tb_data_get(tb_data_root(document), "variables");
    TB_TEST_EXPECT_UINT(tb_data_node_shape(tb_data_find(variables, "score.value")), ==,
                        TB_DATA_NUMBER);
    TB_TEST_EXPECT_UINT(tb_data_count(tb_data_find(variables, "tint.value")), ==, 4);
    TB_TEST_EXPECT_UINT(tb_data_node_shape(tb_data_find(variables, "title.value")), ==,
                        TB_DATA_STRING);
    TB_TEST_EXPECT_UINT(tb_data_node_shape(tb_data_find(variables, "won.value")), ==, TB_DATA_BOOL);
    TB_TEST_EXPECT_STRING(tb_data_string(tb_data_find(variables, "speed.type"), NULL), ==, "float");
    TB_TEST_EXPECT_FLOAT(tb_data_float(tb_data_find(variables, "speed.value")), ==, 0.0);
    tb_data_document_destroy(document);
    tb_data_diagnostics_destroy(diagnostics);
    tb_data_registry_destroy(registry);
}

/* A project starts somewhere: startup.scene, or its flow's initial state. */
TB_TEST(data_engine_formats, a_project_has_a_start_and_a_flow_of_its_own_states)
{
    tb_data_registry *const registry = data_engine_registry();
    tb_data_diagnostics *const diagnostics = tb_data_diagnostics_create();
    tb_data_document *document = NULL;

    TB_TEST_EXPECT_UINT(data_load(registry,
                                  "{\"format\":\"badger-project\",\"version\":1,\"id\":\"io.x.y\","
                                  "\"name\":\"N\"}",
                                  TB_DATA_STAGE_RUN, &document, diagnostics),
                        ==, TB_DATA_INVALID);
    TB_TEST_EXPECT(data_find(diagnostics, TB_DATA_ERROR, "$.startup.scene",
                             "missing required value, or a flow's initial state", NULL));
    tb_data_diagnostics_clear(diagnostics);
    TB_TEST_EXPECT_UINT(
        data_load(registry,
                  "{\"format\":\"badger-project\",\"version\":1,\"id\":\"io.x.y\",\"name\":\"N\","
                  "\"flow\":{\"initial\":\"splash\",\"states\":{"
                  "\"splash\":{\"scene\":\"/Game/splash.scene.json\",\"transitions\":["
                  "{\"on\":\"timeout\",\"after\":2,\"to\":\"title\"}]},"
                  "\"title\":{\"scene\":\"/Game/title.scene.json\",\"transitions\":["
                  "{\"on\":\"play\",\"to\":\"game\"}]}}}}",
                  TB_DATA_STAGE_RUN, &document, diagnostics),
        ==, TB_DATA_INVALID);
    TB_TEST_EXPECT_UINT(tb_data_diagnostics_errors(diagnostics), ==, 1);
    TB_TEST_EXPECT(data_find(diagnostics, TB_DATA_ERROR, "$.flow.states.title.transitions[0].to",
                             "not one of the flow's states", NULL));
    tb_data_diagnostics_clear(diagnostics);
    TB_TEST_EXPECT_UINT(
        data_load(registry,
                  "{\"format\":\"badger-project\",\"version\":1,\"id\":\"io.x.y\",\"name\":\"N\","
                  "\"flow\":{\"initial\":\"nowhere\",\"states\":{}}}",
                  TB_DATA_STAGE_EDIT, &document, diagnostics),
        ==, TB_DATA_INVALID);
    TB_TEST_EXPECT(data_find(diagnostics, TB_DATA_ERROR, "$.flow.initial",
                             "not one of the flow's states", NULL));
    tb_data_diagnostics_destroy(diagnostics);
    tb_data_registry_destroy(registry);
}

TB_TEST(data_engine_formats, a_project_id_is_reverse_dns_and_its_homepage_a_web_address)
{
    static const char *const bad_ids[] = {"game", "io..game", "io.Game", "io.game.", "io.ga_me"};
    tb_data_registry *const registry = data_engine_registry();
    tb_data_diagnostics *const diagnostics = tb_data_diagnostics_create();
    tb_data_document *document = NULL;
    char text[256] = {0};

    for (size_t index = 0; index < TB_TEST_COUNT_OF(bad_ids); index++)
    {
        TB_TEST_CONTEXT("id %s", bad_ids[index]);
        (void)tb_fmt_buffer(
            text, sizeof(text),
            "{\"format\":\"badger-project\",\"version\":1,\"id\":\"%s\",\"name\":\"N\","
            "\"startup\":{\"scene\":\"/Game/a.scene.json\"}}",
            bad_ids[index]);
        tb_data_diagnostics_clear(diagnostics);
        TB_TEST_EXPECT_UINT(data_load(registry, text, TB_DATA_STAGE_RUN, &document, diagnostics),
                            ==, TB_DATA_INVALID);
        TB_TEST_EXPECT(data_find(diagnostics, TB_DATA_ERROR, "$.id",
                                 "expected a reverse-DNS name such as io.github.name.game", NULL));
    }
    tb_data_diagnostics_clear(diagnostics);
    TB_TEST_EXPECT_UINT(data_load(registry,
                                  "{\"format\":\"badger-project\",\"version\":1,\"id\":\"io.x.y\","
                                  "\"name\":\"N\",\"homepage\":\"ftp://x\","
                                  "\"startup\":{\"scene\":\"/Game/a.scene.json\"}}",
                                  TB_DATA_STAGE_RUN, &document, diagnostics),
                        ==, TB_DATA_INVALID);
    TB_TEST_EXPECT(data_find(diagnostics, TB_DATA_ERROR, "$.homepage",
                             "expected a web address beginning https://", NULL));
    tb_data_diagnostics_destroy(diagnostics);
    tb_data_registry_destroy(registry);
}

/* An application draws on demand and asks before closing, unless its file
 * says otherwise; a game does neither. */
/* Version 2 has no application kind: a version 1 application becomes an
 * app, its own defaults written out, and a game an app with a game's. */
TB_TEST(data_engine_formats, an_application_keeps_its_defaults_as_an_app)
{
    tb_data_registry *const registry = data_engine_registry();
    tb_data_document *document = NULL;
    const tb_data_node *application = NULL;

    TB_TEST_REQUIRE_UINT(
        data_load(registry,
                  "{\"format\":\"badger-project\",\"version\":1,\"id\":\"io.x.y\",\"name\":\"N\","
                  "\"kind\":\"application\",\"application\":{\"confirm_close\":false},"
                  "\"startup\":{\"scene\":\"/Game/a.scene.json\"}}",
                  TB_DATA_STAGE_RUN, &document, NULL),
        ==, TB_DATA_OK);
    application = tb_data_get(tb_data_root(document), "application");
    TB_TEST_EXPECT_STRING(tb_data_string(tb_data_get(tb_data_root(document), "type"), NULL), ==,
                          "app");
    TB_TEST_EXPECT(tb_data_bool(tb_data_get(application, "render_on_demand")));
    TB_TEST_EXPECT(!tb_data_bool(tb_data_get(application, "confirm_close")));
    TB_TEST_EXPECT(!tb_data_bool(tb_data_get(application, "remember_window")));
    tb_data_document_destroy(document);
    TB_TEST_REQUIRE_UINT(
        data_load(registry,
                  "{\"format\":\"badger-project\",\"version\":1,\"id\":\"io.x.y\",\"name\":\"N\","
                  "\"startup\":{\"scene\":\"/Game/a.scene.json\"}}",
                  TB_DATA_STAGE_RUN, &document, NULL),
        ==, TB_DATA_OK);
    application = tb_data_get(tb_data_root(document), "application");
    TB_TEST_EXPECT_STRING(tb_data_string(tb_data_get(tb_data_root(document), "type"), NULL), ==,
                          "app");
    TB_TEST_EXPECT(!tb_data_bool(tb_data_get(application, "render_on_demand")));
    TB_TEST_EXPECT(!tb_data_bool(tb_data_get(application, "confirm_close")));
    tb_data_document_destroy(document);
    tb_data_registry_destroy(registry);
}

/* Version 1 to 2: `kind` becomes `type`, Burrow's game an app; the license
 * and the binary come from what the exports named, and a binary is derived
 * from the name where they named none. */
TB_TEST(data_engine_formats, a_version_1_project_migrates_to_version_2)
{
    tb_data_registry *const registry = data_engine_registry();
    tb_data_document *document = NULL;
    tb_data_node *root = NULL;

    TB_TEST_REQUIRE_UINT(
        data_load(
            registry,
            "{\"format\":\"badger-project\",\"version\":1,\"id\":\"io.x.y\",\"name\":"
            "\"Burrow Game\",\"kind\":\"game\",\"startup\":{\"scene\":\"/Game/a.scene.json\"},"
            "\"platforms\":{\"linux\":{\"project_license\":\"Apache-2.0\"}}}",
            TB_DATA_STAGE_RUN, &document, NULL),
        ==, TB_DATA_OK);
    root = tb_data_root(document);
    TB_TEST_EXPECT_INT(tb_data_document_file_version(document), ==, 1);
    TB_TEST_EXPECT(tb_data_get(root, "kind") == NULL);
    TB_TEST_EXPECT_STRING(tb_data_string(tb_data_get(root, "type"), NULL), ==, "app");
    TB_TEST_EXPECT_STRING(tb_data_string(tb_data_get(root, "license"), NULL), ==, "Apache-2.0");
    TB_TEST_EXPECT_STRING(tb_data_string(tb_data_get(root, "binary"), NULL), ==, "Burrow-Game");
    TB_TEST_EXPECT_STRING(tb_data_string(tb_data_get(root, "project_version"), NULL), ==, "0.1.0");
    TB_TEST_EXPECT_UINT(tb_data_count(tb_data_get(root, "dependencies")), ==, 0);
    tb_data_document_destroy(document);

    /* The Windows export's executable is the binary, where it named one. */
    TB_TEST_REQUIRE_UINT(
        data_load(registry,
                  "{\"format\":\"badger-project\",\"version\":1,\"id\":\"io.x.y\",\"name\":\"N\","
                  "\"startup\":{\"scene\":\"/Game/a.scene.json\"},"
                  "\"platforms\":{\"windows\":{\"executable\":\"burrow\"}}}",
                  TB_DATA_STAGE_RUN, &document, NULL),
        ==, TB_DATA_OK);
    TB_TEST_EXPECT_STRING(tb_data_string(tb_data_get(tb_data_root(document), "binary"), NULL), ==,
                          "burrow");
    tb_data_document_destroy(document);
    tb_data_registry_destroy(registry);
}

/* A tool starts in no scene; its version, license, binary and module path
 * follow their rules. */
TB_TEST(data_engine_formats, a_tool_needs_no_scene_and_its_names_are_checked)
{
    tb_data_registry *const registry = data_engine_registry();
    tb_data_document *document = NULL;
    tb_data_diagnostics *const diagnostics = tb_data_diagnostics_create();

    TB_TEST_EXPECT_UINT(
        data_load(
            registry,
            "{\"format\":\"badger-project\",\"version\":2,\"type\":\"tool\",\"id\":\"io.x.y\","
            "\"name\":\"N\",\"binary\":\"N\",\"project_version\":\"1.2.3\",\"license\":"
            "\"MIT OR Apache-2.0\",\"module\":\"github.com/x/n\"}",
            TB_DATA_STAGE_RUN, &document, diagnostics),
        ==, TB_DATA_OK);
    tb_data_document_destroy(document);
    document = NULL;
    TB_TEST_EXPECT_UINT(
        data_load(
            registry,
            "{\"format\":\"badger-project\",\"version\":2,\"type\":\"tool\",\"id\":\"io.x.y\","
            "\"name\":\"N\",\"binary\":\"con\",\"project_version\":\"1.2\",\"license\":"
            "\"GPL\",\"module\":\"x/n\"}",
            TB_DATA_STAGE_RUN, &document, diagnostics),
        ==, TB_DATA_INVALID);
    TB_TEST_EXPECT_UINT(tb_data_diagnostics_errors(diagnostics), ==, 4);
    tb_data_document_destroy(document);
    tb_data_diagnostics_destroy(diagnostics);
    tb_data_registry_destroy(registry);
}

/* Loads a project of a version, with members of its own; its language, and
 * whether it is complete. */
static void expect_project(int version, const char *members, const char *language, bool complete)
{
    tb_data_registry *const registry = data_engine_registry();
    tb_data_diagnostics *const diagnostics = tb_data_diagnostics_create();
    tb_data_document *document = NULL;
    char *const text = tb_fmt_string(NULL,
                                     "{\"format\":\"badger-project\",\"version\":%d,"
                                     "\"id\":\"io.x.y\",\"name\":\"N\"%s}",
                                     version, members);

    TB_TEST_CONTEXT("%s", text);
    TB_TEST_EXPECT_UINT(data_load(registry, text, TB_DATA_STAGE_RUN, &document, diagnostics), ==,
                        complete ? TB_DATA_OK : TB_DATA_INVALID);
    if (complete)
    {
        TB_TEST_EXPECT_STRING(tb_data_string(tb_data_get(tb_data_root(document), "language"), NULL),
                              ==, language);
    }
    tb_str_free(NULL, text);
    tb_data_document_destroy(document);
    tb_data_diagnostics_destroy(diagnostics);
    tb_data_registry_destroy(registry);
}

/* A project of before there was a choice was in Ruby. One that says nothing is
 * in C, and starts in its own main() rather than in a scene. */
TB_TEST(data_engine_formats, a_project_says_its_language_and_an_older_one_is_in_ruby)
{
    expect_project(3, ",\"type\":\"tool\"", "ruby", true);
    expect_project(3, ",\"type\":\"app\"", "ruby", false);
    expect_project(4, ",\"type\":\"app\"", "c", true);
    expect_project(4, ",\"type\":\"app\",\"language\":\"cpp\"", "cpp", true);
    expect_project(4, ",\"type\":\"app\",\"language\":\"ruby\"", "ruby", false);
    expect_project(4, ",\"language\":\"rust\"", "", false);
}
