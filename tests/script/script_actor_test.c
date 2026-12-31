/* badger/script.h, actors: script classes of Badger::Actor register their
 * properties as types, instances take their values from a scene's checked
 * script component, the engine calls their hooks, and signals reach Ruby's
 * handlers and C's alike. */
#include "badger/test.h"

#include "script_fixture.h"

#include "badger/data.h"
#include "badger/fmt.h"
#include "badger/scene.h"
#include "badger/script.h"
#include "badger/str.h"
#include "badger/vfs.h"

#include <stdbool.h>
#include <stddef.h>

/* ---------------------------------------------------------------------------
 * A state with a registry of the engine's types, and the scripts of a game.
 * ------------------------------------------------------------------------- */

typedef struct actor_fixture
{
    tb_vfs *vfs;
    tb_data_registry *registry;
    tb_script *script;
} actor_fixture;

/* The game's one script root. */
static const char *const actor_roots[] = {"Game/scripts"};

static actor_fixture actor_start(bool with_registry)
{
    actor_fixture fixture = {tb_vfs_create(NULL), NULL, NULL};
    script_fixture_mount(fixture.vfs, "actors", "Game/scripts");
    if (with_registry)
    {
        fixture.registry = tb_data_registry_create(NULL);
        TB_TEST_REQUIRE_UINT(tb_data_register_engine(fixture.registry), ==, TB_DATA_OK);
    }
    tb_script_config config = TB_SCRIPT_CONFIG_INIT;
    config.vfs = fixture.vfs;
    config.registry = fixture.registry;
    config.roots = actor_roots;
    config.root_count = 1;
    TB_TEST_REQUIRE_UINT(tb_script_create(&config, &fixture.script), ==, TB_SCRIPT_OK);
    size_t length = 0;
    const char *check = script_fixture_text("support/check.rb", &length);
    TB_TEST_REQUIRE(check != NULL);
    TB_TEST_REQUIRE_UINT(tb_script_eval(fixture.script, "check.rb", check, length), ==,
                         TB_SCRIPT_OK);
    tb_script_result result = tb_script_require(fixture.script, "all");
    if (result != TB_SCRIPT_OK)
    {
        TB_TEST_CONTEXT("%s", tb_script_last_error(fixture.script)->message);
    }
    TB_TEST_REQUIRE_UINT(result, ==, TB_SCRIPT_OK);
    return fixture;
}

static void actor_stop(actor_fixture *fixture)
{
    tb_script_destroy(fixture->script);
    tb_data_registry_destroy(fixture->registry);
    tb_vfs_destroy(fixture->vfs);
}

static bool actor_contains(const char *text, const char *pattern)
{
    return tb_str_find(text, 0, TB_STR_END, pattern) != TB_STR_NOT_FOUND;
}

/* Runs Ruby that raises when what it checks is false: Check.that(...). */
static void actor_expect(tb_script *script, const char *check)
{
    tb_script_result result = tb_script_eval(script, "(check)", check, tb_str_length(check));
    if (result != TB_SCRIPT_OK)
    {
        TB_TEST_CONTEXT("%s: %s", check, tb_script_last_error(script)->message);
    }
    TB_TEST_EXPECT_UINT(result, ==, TB_SCRIPT_OK);
}

/* Runs Ruby that must raise an exception of the class, with the text in its message. */
static void actor_expect_raise(tb_script *script, const char *source, const char *class_name,
                               const char *text)
{
    tb_script_result result = tb_script_eval(script, "(raise)", source, tb_str_length(source));
    const tb_script_error *error = tb_script_last_error(script);
    TB_TEST_CONTEXT("%s", source);
    TB_TEST_EXPECT_UINT(result, ==, TB_SCRIPT_RAISED);
    TB_TEST_EXPECT_STRING(error->class_name, ==, class_name);
    if (!actor_contains(error->message, text))
    {
        TB_TEST_CONTEXT("message: %s", error->message);
    }
    TB_TEST_EXPECT(actor_contains(error->message, text));
}

static tb_script_instance *actor_make(tb_script *script, const char *class_name, const char *id,
                                      const tb_data_node *properties)
{
    tb_script_instance_config config = TB_SCRIPT_INSTANCE_CONFIG_INIT;
    config.class_name = class_name;
    config.id = id;
    config.properties = properties;
    tb_script_instance *instance = NULL;
    tb_script_result result = tb_script_instance_create(script, &config, &instance);
    if (result != TB_SCRIPT_OK)
    {
        TB_TEST_CONTEXT("%s", tb_script_last_error(script)->message);
    }
    TB_TEST_REQUIRE_UINT(result, ==, TB_SCRIPT_OK);
    return instance;
}

/* A scene of one actor whose script component is the given JSON, loaded and checked. */
static tb_data_document *actor_scene(const tb_data_registry *registry, const char *component,
                                     tb_data_result expected)
{
    char *text = tb_fmt_string(NULL,
                               "{\"format\":\"badger-scene\",\"version\":1,\"id\":\"s\","
                               "\"actors\":{\"player\":{\"components\":{\"script\":%s}}}}",
                               component);
    tb_data_diagnostics *diagnostics = tb_data_diagnostics_create();
    tb_data_document *document = NULL;
    tb_data_load_options options = {.format = "badger-scene"};
    tb_data_result result =
        tb_data_load(registry, text, tb_str_length(text), &options, &document, diagnostics);
    for (size_t index = 0; index < tb_data_diagnostics_count(diagnostics); index++)
    {
        tb_data_diagnostic diagnostic = TB_ZERO;
        tb_data_diagnostics_at(diagnostics, index, &diagnostic);
        TB_TEST_CONTEXT("%s: %s", diagnostic.path, diagnostic.message);
    }
    TB_TEST_REQUIRE_UINT(result, ==, expected);
    tb_data_diagnostics_destroy(diagnostics);
    tb_str_free(NULL, text);
    return document;
}

static const tb_data_node *actor_properties(tb_data_document *scene)
{
    const tb_data_node *properties =
        tb_data_find(tb_data_root(scene), "actors.player.components.script.properties");
    TB_TEST_REQUIRE(properties != NULL);
    return properties;
}

/* ---------------------------------------------------------------------------
 * Classes.
 * ------------------------------------------------------------------------- */

/* A class's properties are a struct type of origin "script", named by the
 * class, of fields in the order declared, with their kinds, defaults, ranges,
 * choices and docs; a subclass's type starts with its superclass's fields. */
TB_TEST(script_actor, classes_register_their_properties_as_types)
{
    actor_fixture fixture = actor_start(true);
    const tb_data_type *ship = tb_data_find_type(fixture.registry, "Ship");
    TB_TEST_REQUIRE(ship != NULL);
    tb_data_type_info info = {0};
    tb_data_type_describe(ship, &info);
    TB_TEST_EXPECT_STRING(info.origin, ==, "script");
    TB_TEST_EXPECT_UINT(info.role, ==, TB_DATA_ROLE_STRUCT);
    TB_TEST_REQUIRE_UINT(tb_data_field_count(ship), ==, 8);

    tb_data_field_info speed = {0};
    tb_data_field_describe(ship, 0, &speed);
    TB_TEST_EXPECT_STRING(speed.name, ==, "speed");
    TB_TEST_EXPECT_UINT(speed.kind, ==, TB_DATA_KIND_FLOAT);
    TB_TEST_EXPECT_STRING(speed.default_json, ==, "12.0");
    TB_TEST_EXPECT_UINT(speed.flags & TB_DATA_FIELD_MINIMUM, ==, TB_DATA_FIELD_MINIMUM);
    TB_TEST_EXPECT_STRING(speed.doc, ==, "Its top speed.");
    tb_data_field_info mode = {0};
    tb_data_field_describe(ship, 4, &mode);
    TB_TEST_EXPECT_UINT(mode.kind, ==, TB_DATA_KIND_ENUM);
    TB_TEST_REQUIRE_UINT(mode.choice_count, ==, 2);
    TB_TEST_EXPECT_STRING(mode.choices[1], ==, "attack");
    TB_TEST_EXPECT_STRING(mode.default_json, ==, "\"attack\"");
    tb_data_field_info heading = {0};
    tb_data_field_describe(ship, 5, &heading);
    TB_TEST_EXPECT_STRING(heading.default_json, ==, "[0.0, 1.0, 0.0]");
    tb_data_field_info hull = {0};
    tb_data_field_describe(ship, 7, &hull);
    TB_TEST_EXPECT_UINT(hull.requirement, ==, TB_DATA_REQUIRED);

    const tb_data_type *boss = tb_data_find_type(fixture.registry, "Boss");
    TB_TEST_REQUIRE(boss != NULL);
    TB_TEST_REQUIRE_UINT(tb_data_field_count(boss), ==, 9);
    tb_data_field_info phase = {0};
    tb_data_field_describe(boss, 8, &phase);
    TB_TEST_EXPECT_STRING(phase.name, ==, "phase");
    TB_TEST_EXPECT(tb_data_find_type(fixture.registry, "Enemy::Turret") != NULL);

    actor_expect(fixture.script, "Check.that(Ship.properties == [:speed, :lives, :name, :armed, "
                                 ":mode, :heading, :tint, :hull], \"properties\")");
    actor_expect(fixture.script, "Check.that(Boss.properties.last == :phase, \"inherited\")");
    actor_expect(fixture.script, "Check.that(Ship.signals == [:destroyed, :hit], \"signals\")");
    actor_expect(fixture.script,
                 "Check.that(Boss.signals == [:destroyed, :hit, :enraged], \"inherited\")");
    actor_expect(fixture.script, "Check.that(Rock.signals == [], \"none\")");
    actor_expect(fixture.script, "Check.that(Plain.respond_to?(:signals) == false, \"plain\")");
    actor_stop(&fixture);
}

/* A declaration the data model could not hold raises in the class body,
 * saying what is wrong, and declares nothing. */
TB_TEST(script_actor, malformed_declarations_raise)
{
    static const struct
    {
        const char *source;
        const char *class_name;
        const char *text;
    } cases[] = {
        {"class A < Badger::Actor\n  property(:Speed, :float)\nend", "ArgumentError", "a-z"},
        {"class A < Badger::Actor\n  property(:speed, :decimal)\nend", "ArgumentError",
         "not a kind of property"},
        {"class B < Badger::Actor\n  property(:b, :int)\n  property(:b, :int)\nend",
         "ArgumentError", "declared already"},
        {"class A < Badger::Actor\n  property(:a, :int, default: 1.5)\nend", "TypeError",
         "Integer"},
        {"class A < Badger::Actor\n  property(:a, :bool, default: 1)\nend", "TypeError",
         "true or false"},
        {"class A < Badger::Actor\n  property(:a, :float, default: \"x\")\nend", "TypeError",
         "finite number"},
        {"class A < Badger::Actor\n  property(:a, :float, default: 1.0 / 0)\nend", "TypeError",
         "finite number"},
        {"class A < Badger::Actor\n  property(:a, :string, default: 4)\nend", "TypeError",
         "String"},
        {"class A < Badger::Actor\n  property(:a, :vec2, default: [1])\nend", "TypeError",
         "Array of 2 numbers"},
        {"class A < Badger::Actor\n  property(:a, :vec2, default: [1, :x])\nend", "TypeError",
         "finite number"},
        {"class A < Badger::Actor\n  property(:a, :enum)\nend", "ArgumentError",
         "needs its choices"},
        {"class A < Badger::Actor\n  property(:a, :enum, choices: [])\nend", "ArgumentError",
         "Array of 1 to 64"},
        {"class A < Badger::Actor\n  property(:a, :enum, choices: [1])\nend", "TypeError",
         "a Symbol"},
        {"class A < Badger::Actor\n  property(:a, :enum, choices: [:x], default: :y)\nend",
         "ArgumentError", "one of"},
        {"class A < Badger::Actor\n  property(:a, :int, choices: [:x])\nend", "ArgumentError",
         "no choices"},
        {"class A < Badger::Actor\n  property(:a, :string, min: 0)\nend", "ArgumentError",
         "no range"},
        {"class A < Badger::Actor\n  property(:a, :int, max: \"x\")\nend", "TypeError", "max"},
        {"class A < Badger::Actor\n  property(:a, :int, required: true)\nend", "ArgumentError",
         "cannot be required"},
        {"class A < Badger::Actor\n  property(:a, :string, required: 1)\nend", "TypeError",
         "true or false"},
        {"class A < Badger::Actor\n  property(:a, :string, doc: 1)\nend", "TypeError", "doc"},
        {"class A < Badger::Actor\n  property(:a, :int, color: 1)\nend", "ArgumentError", "color"},
        {"class A < Badger::Actor\n  property(:a, :int, default: 5, min: 6)\nend", "ArgumentError",
         "registry refuses the property a"},
        {"Badger::Actor.property(:a, :int)", "TypeError", "class of Badger::Actor"},
        {"class A < Badger::Actor\n  signal(\"a\")\nend", "ArgumentError", "named by a Symbol"},
        {"Class.new(Badger::Actor)", "ArgumentError", "needs a name"},
        {"class Taken < Badger::Actor\nend", "TypeError",
         "registry refuses the class Taken: already registered"},
    };
    actor_fixture fixture = actor_start(true);
    /* A type that a game, say, registered first keeps its name. */
    tb_data_type *taken = NULL;
    TB_TEST_REQUIRE_UINT(tb_data_define_type(fixture.registry,
                                             TB_TEMPORARY(tb_data_type_info, .name = "Taken"),
                                             &taken),
                         ==, TB_DATA_OK);
    for (size_t index = 0; index < sizeof(cases) / sizeof(cases[0]); index++)
    {
        actor_expect_raise(fixture.script, cases[index].source, cases[index].class_name,
                           cases[index].text);
    }
    /* A declaration that raised declared nothing. */
    actor_expect(fixture.script, "Check.that(A.properties == [], \"nothing declared\")");
    actor_stop(&fixture);
}

/* ---------------------------------------------------------------------------
 * Instances.
 * ------------------------------------------------------------------------- */

/* An instance takes each property from the checked script component, which
 * the check filled with the class's defaults where the file left one out,
 * and runs initialize with them set. */
TB_TEST(script_actor, instances_take_the_values_of_their_component)
{
    actor_fixture fixture = actor_start(true);
    tb_data_document *scene = actor_scene(
        fixture.registry,
        "{\"class\":\"Ship\",\"properties\":{\"speed\":6.5,\"name\":\"Comet\",\"armed\":true,"
        "\"mode\":\"cruise\",\"tint\":[1,0,0,0.5],\"hull\":\"/Game/ship.mesh\"}}",
        TB_DATA_OK);
    tb_script_instance *ship =
        actor_make(fixture.script, "Ship", "player", actor_properties(scene));
    tb_data_document_destroy(scene);
    TB_TEST_EXPECT(tb_script_instance_state(ship) == fixture.script);
    actor_expect(fixture.script, "Check.that($made == [[\"player\", 6.5]], \"made\")");
    TB_TEST_REQUIRE_UINT(tb_script_instance_ready(ship), ==, TB_SCRIPT_OK);
    TB_TEST_REQUIRE_UINT(tb_script_instance_leave(ship), ==, TB_SCRIPT_OK);
    actor_expect(fixture.script, "Check.that($ship.lives == 3, \"lives\")");
    actor_expect(fixture.script, "Check.that($ship.name == \"Comet\", \"name\")");
    actor_expect(fixture.script, "Check.that($ship.armed == true, \"armed\")");
    actor_expect(fixture.script, "Check.that($ship.mode == :cruise, \"mode\")");
    actor_expect(fixture.script, "Check.that($ship.heading == [0.0, 1.0, 0.0], \"heading\")");
    actor_expect(fixture.script, "Check.that($ship.tint == [1.0, 0.0, 0.0, 0.5], \"tint\")");
    actor_expect(fixture.script, "Check.that($ship.hull == \"/Game/ship.mesh\", \"hull\")");
    actor_expect(fixture.script, "$ship.speed = 2\nCheck.that($ship.speed == 2, \"set\")");
    tb_script_instance_destroy(ship);
    actor_stop(&fixture);
}

/* Without a component, an instance has the class's defaults, each its own
 * copy: changing one instance's string or vector changes no other's. A
 * state without a registry gives its classes properties all the same. */
TB_TEST(script_actor, instances_without_values_take_the_defaults)
{
    for (int with_registry = 0; with_registry < 2; with_registry++)
    {
        actor_fixture fixture = actor_start(with_registry == 1);
        tb_script_instance *first = actor_make(fixture.script, "Boss", NULL, NULL);
        TB_TEST_REQUIRE_UINT(tb_script_instance_leave(first), ==, TB_SCRIPT_OK);
        actor_expect(fixture.script,
                     "$first = $ship\n$first.name.concat(\"!\")\n$first.heading[0] = 5.0");
        tb_script_instance *second = actor_make(fixture.script, "Boss", "b", NULL);
        TB_TEST_REQUIRE_UINT(tb_script_instance_leave(second), ==, TB_SCRIPT_OK);
        actor_expect(fixture.script, "Check.that($first.id == \"\", \"no ID\")");
        actor_expect(fixture.script, "Check.that($ship.id == \"b\", \"ID\")");
        actor_expect(fixture.script, "Check.that($ship.name == \"Swift\", \"name\")");
        actor_expect(fixture.script, "Check.that($ship.speed == 12.0, \"speed\")");
        actor_expect(fixture.script, "Check.that($ship.heading == [0.0, 1.0, 0.0], \"heading\")");
        actor_expect(fixture.script, "Check.that($ship.armed == false, \"armed\")");
        actor_expect(fixture.script, "Check.that($ship.mode == :attack, \"mode\")");
        actor_expect(fixture.script, "Check.that($ship.tint == [1.0, 1.0, 1.0, 1.0], \"tint\")");
        actor_expect(fixture.script, "Check.that($ship.hull == \"\", \"hull\")");
        actor_expect(fixture.script, "Check.that($ship.phase == 1, \"phase\")");
        /* C reads numbers back: a number, or an Array of them. */
        double numbers[4] = {0};
        TB_TEST_EXPECT(tb_script_instance_floats(second, "speed", numbers, 1));
        TB_TEST_EXPECT(numbers[0] == 12.0);
        TB_TEST_EXPECT(tb_script_instance_floats(second, "lives", numbers, 1));
        TB_TEST_EXPECT(numbers[0] == 3.0);
        TB_TEST_EXPECT(tb_script_instance_floats(second, "heading", numbers, 3));
        TB_TEST_EXPECT(numbers[0] == 0.0 && numbers[1] == 1.0 && numbers[2] == 0.0);
        TB_TEST_EXPECT(!tb_script_instance_floats(second, "heading", numbers, 2));
        TB_TEST_EXPECT(!tb_script_instance_floats(second, "heading", numbers, 1));
        TB_TEST_EXPECT(!tb_script_instance_floats(second, "name", numbers, 1));
        TB_TEST_EXPECT(!tb_script_instance_floats(second, "nothing", numbers, 1));
        actor_expect(fixture.script, "$ship.tint = [1, :x, 0, 1]");
        TB_TEST_EXPECT(!tb_script_instance_floats(second, "tint", numbers, 4));
        double many[17] = {0};
        TB_TEST_EXPECT(!tb_script_instance_floats(second, "tint", many, 17));
        tb_script_instance_destroy(first);
        tb_script_instance_destroy(second);
        tb_script_instance_destroy(NULL);
        actor_stop(&fixture);
    }
}

/* An instance is refused, and why recorded, for a class that is missing, not
 * an actor's, or not named; for a value not of its property's kind, as a
 * class's properties are kept as written before the class registers; and
 * when initialize raises. */
TB_TEST(script_actor, instances_that_cannot_be_made_are_refused)
{
    actor_fixture fixture = actor_start(true);
    tb_script_instance_config config = TB_SCRIPT_INSTANCE_CONFIG_INIT;
    tb_script_instance *instance = (tb_script_instance *)&config;
    TB_TEST_EXPECT_UINT(tb_script_instance_create(fixture.script, &config, &instance), ==,
                        TB_SCRIPT_INVALID);
    TB_TEST_EXPECT(instance == NULL);

    static const char *const missing[] = {
        "Nobody",  "Plain",  "Badger::Actor", "Enemy::Nobody", "Enemy",
        "Enemy::", "::Ship", "Kernel",        "Ship::Rock"};
    for (size_t index = 0; index < sizeof(missing) / sizeof(missing[0]); index++)
    {
        config.class_name = missing[index];
        TB_TEST_CONTEXT("%s", missing[index]);
        TB_TEST_EXPECT_UINT(tb_script_instance_create(fixture.script, &config, &instance), ==,
                            TB_SCRIPT_NOT_FOUND);
        TB_TEST_EXPECT_UINT(tb_script_last_error(fixture.script)->result, ==, TB_SCRIPT_NOT_FOUND);
        TB_TEST_EXPECT_STRING(tb_script_last_error(fixture.script)->class_name, ==, "NameError");
    }

    config.class_name = "Grumpy";
    TB_TEST_EXPECT_UINT(tb_script_instance_create(fixture.script, &config, &instance), ==,
                        TB_SCRIPT_RAISED);
    TB_TEST_EXPECT_STRING(tb_script_last_error(fixture.script)->message, ==, "not today");

    /* The registry has no class Comet yet: its properties are kept as written. */
    tb_data_document *scene = actor_scene(
        fixture.registry, "{\"class\":\"Comet\",\"properties\":{\"tail\":\"long\"}}", TB_DATA_OK);
    TB_TEST_REQUIRE_UINT(tb_script_require(fixture.script, "comet"), ==, TB_SCRIPT_OK);
    config.class_name = "Comet";
    config.properties = actor_properties(scene);
    TB_TEST_EXPECT_UINT(tb_script_instance_create(fixture.script, &config, &instance), ==,
                        TB_SCRIPT_RAISED);
    TB_TEST_EXPECT_STRING(tb_script_last_error(fixture.script)->class_name, ==, "TypeError");
    TB_TEST_EXPECT(actor_contains(tb_script_last_error(fixture.script)->message, "tail"));
    tb_data_document_destroy(scene);

    /* Rock is an actor: made after the refusals, as if they had not happened. */
    config.class_name = "Rock";
    config.properties = NULL;
    TB_TEST_EXPECT_UINT(tb_script_instance_create(fixture.script, &config, &instance), ==,
                        TB_SCRIPT_OK);
    /* Left for the state to release. */
    actor_stop(&fixture);
}

/* ---------------------------------------------------------------------------
 * Hooks.
 * ------------------------------------------------------------------------- */

/* Each hook gets its arguments: seconds as a Float, and an input event whose
 * action is a Symbol, its value true, a Float or an Array of Floats, and its
 * phase a Symbol; consume! takes the event, and kept past its on_input the
 * event refuses. A hook a class does not define is OK. */
TB_TEST(script_actor, hooks_are_called_with_their_arguments)
{
    actor_fixture fixture = actor_start(true);
    tb_script_instance *ship = actor_make(fixture.script, "Ship", "s", NULL);
    TB_TEST_EXPECT_UINT(tb_script_instance_enter(ship), ==, TB_SCRIPT_OK);
    TB_TEST_EXPECT_UINT(tb_script_instance_ready(ship), ==, TB_SCRIPT_OK);
    TB_TEST_EXPECT_UINT(tb_script_instance_fixed_update(ship, 0.5), ==, TB_SCRIPT_OK);
    TB_TEST_EXPECT_UINT(tb_script_instance_update(ship, 0.25), ==, TB_SCRIPT_OK);
    TB_TEST_EXPECT_UINT(tb_script_instance_late_update(ship, 0.25), ==, TB_SCRIPT_OK);
    const double stick[2] = {0.5, -1.0};
    tb_scene_input_event fire = {"fire", TB_INPUT_EVENT_TRIGGERED, NULL, 0, false};
    tb_scene_input_event throttle = {"throttle", TB_INPUT_EVENT_STARTED, stick, 1, false};
    tb_scene_input_event move = {"move", TB_INPUT_EVENT_ONGOING, stick, 2, false};
    tb_scene_input_event take = {"take", TB_INPUT_EVENT_COMPLETED, NULL, 0, false};
    tb_scene_input_event cancel = {"cancel", TB_INPUT_EVENT_CANCELED, NULL, 0, false};
    TB_TEST_EXPECT_UINT(tb_script_instance_input(ship, &fire), ==, TB_SCRIPT_OK);
    TB_TEST_EXPECT_UINT(tb_script_instance_input(ship, &throttle), ==, TB_SCRIPT_OK);
    TB_TEST_EXPECT_UINT(tb_script_instance_input(ship, &move), ==, TB_SCRIPT_OK);
    TB_TEST_EXPECT_UINT(tb_script_instance_input(ship, &take), ==, TB_SCRIPT_OK);
    TB_TEST_EXPECT_UINT(tb_script_instance_input(ship, &cancel), ==, TB_SCRIPT_OK);
    TB_TEST_EXPECT(!fire.consumed && !move.consumed && !cancel.consumed);
    TB_TEST_EXPECT(take.consumed);
    TB_TEST_EXPECT_UINT(tb_script_require(fixture.script, "stale_event"), ==, TB_SCRIPT_OK);
    TB_TEST_EXPECT_UINT(tb_script_instance_disabled(ship), ==, TB_SCRIPT_OK);
    TB_TEST_EXPECT_UINT(tb_script_instance_enabled(ship), ==, TB_SCRIPT_OK);
    TB_TEST_EXPECT_UINT(tb_script_instance_paused(ship), ==, TB_SCRIPT_OK);
    TB_TEST_EXPECT_UINT(tb_script_instance_resumed(ship), ==, TB_SCRIPT_OK);
    TB_TEST_EXPECT_UINT(tb_script_instance_leave(ship), ==, TB_SCRIPT_OK);
    actor_expect(fixture.script,
                 "expected = [[:enter, \"s\"], [:ready, \"s\"], [:fixed_update, 0.5], "
                 "[:update, 0.25], [:late_update, 0.25], [:on_input, :fire, true, :triggered], "
                 "[:on_input, :throttle, 0.5, :started], "
                 "[:on_input, :move, [0.5, -1.0], :ongoing], [:on_input, :take, true, :completed], "
                 "[:on_input, :cancel, true, :canceled], [:on_disabled, \"s\"], "
                 "[:on_enabled, \"s\"], [:on_paused, \"s\"], [:on_resumed, \"s\"], "
                 "[:leave, \"s\"]]\n"
                 "Check.that($calls == expected, $calls.inspect)");

    /* A phase that is no one phase has none. */
    tb_scene_input_event odd = {
        "odd", (tb_input_event)(TB_INPUT_EVENT_STARTED | TB_INPUT_EVENT_COMPLETED), NULL, 0, false};
    TB_TEST_EXPECT_UINT(tb_script_instance_input(ship, &odd), ==, TB_SCRIPT_OK);
    actor_expect(fixture.script, "Check.that($calls.last == [:on_input, :odd, true, nil], "
                                 "$calls.last.inspect)");

    tb_script_instance *rock = actor_make(fixture.script, "Rock", "r", NULL);
    TB_TEST_EXPECT_UINT(tb_script_instance_enter(rock), ==, TB_SCRIPT_OK);
    TB_TEST_EXPECT_UINT(tb_script_instance_ready(rock), ==, TB_SCRIPT_OK);
    TB_TEST_EXPECT_UINT(tb_script_instance_fixed_update(rock, 1.0), ==, TB_SCRIPT_OK);
    TB_TEST_EXPECT_UINT(tb_script_instance_update(rock, 1.0), ==, TB_SCRIPT_OK);
    TB_TEST_EXPECT_UINT(tb_script_instance_late_update(rock, 1.0), ==, TB_SCRIPT_OK);
    TB_TEST_EXPECT_UINT(tb_script_instance_input(rock, &fire), ==, TB_SCRIPT_OK);
    TB_TEST_EXPECT_UINT(tb_script_instance_leave(rock), ==, TB_SCRIPT_OK);
    tb_script_instance_destroy(rock);
    tb_script_instance_destroy(ship);
    actor_stop(&fixture);
}

/* A hook that raises is reported with its backtrace, and the instance goes
 * on: the next call of the hook runs as usual. */
TB_TEST(script_actor, a_hook_that_raises_is_reported_and_the_instance_goes_on)
{
    actor_fixture fixture = actor_start(true);
    tb_script_instance *turret = actor_make(fixture.script, "Enemy::Turret", "t", NULL);
    TB_TEST_EXPECT_UINT(tb_script_instance_update(turret, 2.0), ==, TB_SCRIPT_RAISED);
    const tb_script_error *error = tb_script_last_error(fixture.script);
    TB_TEST_EXPECT_STRING(error->class_name, ==, "RuntimeError");
    TB_TEST_EXPECT_STRING(error->message, ==, "jammed");
    TB_TEST_EXPECT_STRING(error->file, ==, "Game/scripts/enemy/turret.rb");
    TB_TEST_EXPECT_INT(error->line, ==, 6);
    TB_TEST_EXPECT(actor_contains(error->backtrace, "Game/scripts/enemy/turret.rb:6:in update"));
    TB_TEST_EXPECT_UINT(tb_script_instance_update(turret, 0.5), ==, TB_SCRIPT_OK);
    TB_TEST_EXPECT_UINT(tb_script_last_error(fixture.script)->result, ==, TB_SCRIPT_OK);
    tb_script_instance_destroy(turret);
    actor_stop(&fixture);
}

/* ---------------------------------------------------------------------------
 * Signals.
 * ------------------------------------------------------------------------- */

/* Ruby's handlers are blocks or anything that responds to call; they run in
 * the order connected, with emit's arguments, until disconnected. A signal
 * the class does not declare raises. */
TB_TEST(script_actor, ruby_connects_and_emits_signals)
{
    actor_fixture fixture = actor_start(true);
    tb_script_instance *boss = actor_make(fixture.script, "Boss", "boss", NULL);
    TB_TEST_REQUIRE_UINT(tb_script_instance_leave(boss), ==, TB_SCRIPT_OK);
    TB_TEST_EXPECT_UINT(tb_script_require(fixture.script, "signals"), ==, TB_SCRIPT_OK);
    actor_expect_raise(fixture.script, "$ship.emit(:landed)", "ArgumentError",
                       "Boss declares no signal :landed");
    actor_expect_raise(fixture.script, "$ship.connect(:landed) do\nend", "ArgumentError",
                       "declares no signal");
    actor_expect_raise(fixture.script, "$ship.disconnect(:landed, nil)", "ArgumentError",
                       "declares no signal");
    actor_expect_raise(fixture.script, "$ship.connect(:hit, 5)", "ArgumentError",
                       "must respond to call");
    tb_script_instance_destroy(boss);
    actor_stop(&fixture);
}

typedef struct actor_heard
{
    int count;
    tb_script_instance *instance;
    char signal[32];
    /* When set, the handler emits this signal of the instance, from inside the emit. */
    const char *emit_again;
} actor_heard;

static void actor_hear(void *context, tb_script_instance *instance, const char *signal)
{
    actor_heard *heard = (actor_heard *)context;
    heard->count += 1;
    heard->instance = instance;
    (void)tb_fmt_buffer(heard->signal, sizeof(heard->signal), "%s", signal);
    if (heard->emit_again != NULL)
    {
        const char *again = heard->emit_again;
        heard->emit_again = NULL;
        TB_TEST_EXPECT_UINT(tb_script_instance_emit(instance, again), ==, TB_SCRIPT_OK);
    }
}

/* C's handlers hear the signal, emitted by C or by Ruby, in their order among
 * Ruby's, and may emit from inside a handler; once the instance is destroyed,
 * they hear no more, though Ruby still holds the object and emits. */
TB_TEST(script_actor, c_connects_and_emits_signals)
{
    actor_fixture fixture = actor_start(true);
    tb_script_instance *ship = actor_make(fixture.script, "Ship", "s", NULL);
    TB_TEST_REQUIRE_UINT(tb_script_instance_leave(ship), ==, TB_SCRIPT_OK);
    actor_heard heard = {0};
    actor_heard destroyed = {0};
    actor_expect(fixture.script, "$order = []\n$ship.connect(:hit) do\n  $order.push(:ruby)\nend");
    TB_TEST_REQUIRE_UINT(tb_script_instance_connect(ship, "hit", actor_hear, &heard), ==,
                         TB_SCRIPT_OK);
    TB_TEST_REQUIRE_UINT(tb_script_instance_connect(ship, "destroyed", actor_hear, &destroyed), ==,
                         TB_SCRIPT_OK);
    actor_expect(fixture.script, "$ship.connect(:hit) do\n  $order.push(:after)\nend");

    TB_TEST_EXPECT_UINT(tb_script_instance_emit(ship, "hit"), ==, TB_SCRIPT_OK);
    TB_TEST_EXPECT_INT(heard.count, ==, 1);
    TB_TEST_EXPECT(heard.instance == ship);
    TB_TEST_EXPECT_STRING(heard.signal, ==, "hit");
    actor_expect(fixture.script, "$ship.emit(:hit, 3)");
    TB_TEST_EXPECT_INT(heard.count, ==, 2);
    actor_expect(fixture.script, "Check.that($order == [:ruby, :after, :ruby, :after], \"order\")");

    heard.emit_again = "destroyed";
    TB_TEST_EXPECT_UINT(tb_script_instance_emit(ship, "hit"), ==, TB_SCRIPT_OK);
    TB_TEST_EXPECT_INT(heard.count, ==, 3);
    TB_TEST_EXPECT_INT(destroyed.count, ==, 1);
    TB_TEST_EXPECT_STRING(destroyed.signal, ==, "destroyed");

    TB_TEST_EXPECT_UINT(tb_script_instance_emit(ship, "landed"), ==, TB_SCRIPT_RAISED);
    TB_TEST_EXPECT_UINT(tb_script_instance_connect(ship, "landed", actor_hear, &heard), ==,
                        TB_SCRIPT_RAISED);
    TB_TEST_EXPECT_STRING(tb_script_last_error(fixture.script)->class_name, ==, "ArgumentError");
    actor_expect(fixture.script,
                 "$ship.connect(:destroyed) do\n  raise(RuntimeError, \"boom\")\nend");
    TB_TEST_EXPECT_UINT(tb_script_instance_emit(ship, "destroyed"), ==, TB_SCRIPT_RAISED);
    TB_TEST_EXPECT_STRING(tb_script_last_error(fixture.script)->message, ==, "boom");
    TB_TEST_EXPECT_INT(destroyed.count, ==, 2);

    tb_script_instance_destroy(ship);
    actor_expect(fixture.script, "$ship.emit(:hit)");
    TB_TEST_EXPECT_INT(heard.count, ==, 3);
    actor_stop(&fixture);
}
