/* badger/script.h, actors: script classes of Badger::Actor register their
 * properties as types, instances take their values from a scene's checked
 * script component, the engine calls their hooks, and signals reach Ruby's
 * handlers and C's alike. */
#include "tb_test.h"

#include "badger/data.h"
#include "badger/fmt.h"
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

static const char actor_classes[] =
    "class Ship < Badger::Actor\n"
    "  property :speed, :float, default: 12, min: 0, doc: 'Its top speed.'\n"
    "  property :lives, :int, default: 3, min: 1, max: 9\n"
    "  property :name, :string, default: 'Swift'\n"
    "  property :armed, :bool\n"
    "  property :mode, :enum, choices: [:cruise, 'attack'], default: :attack\n"
    "  property :heading, :vec3, default: [0, 1, 0]\n"
    "  property :tint, :color\n"
    "  property :hull, :resource, required: true\n"
    "  signal :destroyed, :hit\n"
    "\n"
    "  def initialize\n"
    "    $made << [id, speed]\n"
    "  end\n"
    "\n"
    "  def ready\n"
    "    $calls << [:ready, id]\n"
    "  end\n"
    "\n"
    "  def update(seconds)\n"
    "    $calls << [:update, seconds]\n"
    "  end\n"
    "\n"
    "  def fixed_update(seconds)\n"
    "    $calls << [:fixed_update, seconds]\n"
    "  end\n"
    "\n"
    "  def on_input(action, value)\n"
    "    $calls << [:on_input, action, value]\n"
    "  end\n"
    "\n"
    "  def exit\n"
    "    $calls << [:exit, id]\n"
    "    $ship = self\n"
    "  end\n"
    "end\n"
    "\n"
    "class Boss < Ship\n"
    "  property :phase, :int, default: 1\n"
    "  signal :enraged\n"
    "end\n"
    "\n"
    "module Enemy\n"
    "  class Turret < Badger::Actor\n"
    "    def update(seconds)\n"
    "      raise 'jammed' if seconds > 1\n"
    "    end\n"
    "  end\n"
    "end\n"
    "\n"
    "class Rock < Badger::Actor\n"
    "end\n"
    "\n"
    "class Plain\n"
    "end\n"
    "\n"
    "class Grumpy < Badger::Actor\n"
    "  def initialize\n"
    "    raise ArgumentError, 'not today'\n"
    "  end\n"
    "end\n"
    "\n"
    "$made = []\n"
    "$calls = []\n";

static actor_fixture actor_start(bool with_registry)
{
    actor_fixture fixture = {tb_vfs_create(NULL), NULL, NULL};
    if (with_registry)
    {
        fixture.registry = tb_data_registry_create();
        TB_TEST_REQUIRE_UINT(tb_data_register_engine(fixture.registry), ==, TB_DATA_OK);
    }
    tb_script_config config = TB_SCRIPT_CONFIG_INIT;
    config.vfs = fixture.vfs;
    config.registry = fixture.registry;
    TB_TEST_REQUIRE_UINT(tb_script_create(&config, &fixture.script), ==, TB_SCRIPT_OK);
    tb_script_result result =
        tb_script_eval(fixture.script, "classes.rb", actor_classes, sizeof(actor_classes) - 1);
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

/* Runs Ruby that raises when what it checks is false. */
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
        tb_data_diagnostic diagnostic = {0};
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

    actor_expect(fixture.script, "raise unless Ship.properties == [:speed, :lives, :name, :armed, "
                                 ":mode, :heading, :tint, :hull]");
    actor_expect(fixture.script, "raise unless Boss.properties.last == :phase");
    actor_expect(fixture.script, "raise unless Ship.signals == [:destroyed, :hit]");
    actor_expect(fixture.script, "raise unless Boss.signals == [:destroyed, :hit, :enraged]");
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
        {"class A < Badger::Actor; property :Speed, :float; end", "ArgumentError", "a-z"},
        {"class A < Badger::Actor; property :speed, :decimal; end", "ArgumentError",
         "not a kind of property"},
        {"class B < Badger::Actor; property :b, :int; property :b, :int; end", "ArgumentError",
         "declared already"},
        {"class A < Badger::Actor; property :a, :int, default: 1.5; end", "TypeError", "Integer"},
        {"class A < Badger::Actor; property :a, :bool, default: 1; end", "TypeError",
         "true or false"},
        {"class A < Badger::Actor; property :a, :float, default: 'x'; end", "TypeError",
         "finite number"},
        {"class A < Badger::Actor; property :a, :float, default: 1.0 / 0; end", "TypeError",
         "finite number"},
        {"class A < Badger::Actor; property :a, :string, default: 4; end", "TypeError", "String"},
        {"class A < Badger::Actor; property :a, :vec2, default: [1]; end", "TypeError",
         "Array of 2 numbers"},
        {"class A < Badger::Actor; property :a, :vec2, default: [1, :x]; end", "TypeError",
         "finite number"},
        {"class A < Badger::Actor; property :a, :enum; end", "ArgumentError", "needs its choices"},
        {"class A < Badger::Actor; property :a, :enum, choices: []; end", "ArgumentError",
         "Array of 1 to 64"},
        {"class A < Badger::Actor; property :a, :enum, choices: [1]; end", "TypeError", "a Symbol"},
        {"class A < Badger::Actor; property :a, :enum, choices: [:x], default: :y; end",
         "ArgumentError", "one of"},
        {"class A < Badger::Actor; property :a, :int, choices: [:x]; end", "ArgumentError",
         "no choices"},
        {"class A < Badger::Actor; property :a, :string, min: 0; end", "ArgumentError", "no range"},
        {"class A < Badger::Actor; property :a, :int, max: 'x'; end", "TypeError", "max"},
        {"class A < Badger::Actor; property :a, :int, required: true; end", "ArgumentError",
         "cannot be required"},
        {"class A < Badger::Actor; property :a, :string, required: 1; end", "TypeError",
         "true or false"},
        {"class A < Badger::Actor; property :a, :string, doc: 1; end", "TypeError", "doc"},
        {"class A < Badger::Actor; property :a, :int, color: 1; end", "ArgumentError", "color"},
        {"class A < Badger::Actor; property :a, :int, default: 5, min: 6; end", "ArgumentError",
         "registry refuses the property a"},
        {"Badger::Actor.property :a, :int", "TypeError", "class of Badger::Actor"},
        {"class A < Badger::Actor; signal 'a'; end", "ArgumentError", "named by a Symbol"},
        {"Class.new(Badger::Actor)", "ArgumentError", "needs a name"},
        {"class Taken < Badger::Actor; end", "TypeError",
         "registry refuses the class Taken: already registered"},
    };
    actor_fixture fixture = actor_start(true);
    /* A type that a game, say, registered first keeps its name. */
    tb_data_type *taken = NULL;
    TB_TEST_REQUIRE_UINT(
        tb_data_define_type(fixture.registry, &(tb_data_type_info){.name = "Taken"}, &taken), ==,
        TB_DATA_OK);
    for (size_t index = 0; index < sizeof(cases) / sizeof(cases[0]); index++)
    {
        actor_expect_raise(fixture.script, cases[index].source, cases[index].class_name,
                           cases[index].text);
    }
    /* A declaration that raised declared nothing. */
    actor_expect(fixture.script, "raise unless A.properties.empty?");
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
    actor_expect(fixture.script, "raise unless $made == [['player', 6.5]]");
    TB_TEST_REQUIRE_UINT(tb_script_instance_ready(ship), ==, TB_SCRIPT_OK);
    TB_TEST_REQUIRE_UINT(tb_script_instance_exit(ship), ==, TB_SCRIPT_OK);
    actor_expect(fixture.script, "raise unless $ship.lives == 3 && $ship.name == 'Comet'");
    actor_expect(fixture.script, "raise unless $ship.armed == true && $ship.mode == :cruise");
    actor_expect(fixture.script, "raise unless $ship.heading == [0.0, 1.0, 0.0]");
    actor_expect(fixture.script, "raise unless $ship.tint == [1.0, 0.0, 0.0, 0.5]");
    actor_expect(fixture.script, "raise unless $ship.hull == '/Game/ship.mesh'");
    actor_expect(fixture.script, "$ship.speed = 2; raise unless $ship.speed == 2");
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
        TB_TEST_REQUIRE_UINT(tb_script_instance_exit(first), ==, TB_SCRIPT_OK);
        actor_expect(fixture.script, "$first = $ship; $first.name << '!'; $first.heading[0] = 5.0");
        tb_script_instance *second = actor_make(fixture.script, "Boss", "b", NULL);
        TB_TEST_REQUIRE_UINT(tb_script_instance_exit(second), ==, TB_SCRIPT_OK);
        actor_expect(fixture.script, "raise unless $first.id == '' && $ship.id == 'b'");
        actor_expect(fixture.script, "raise unless $ship.name == 'Swift' && $ship.speed == 12.0");
        actor_expect(fixture.script, "raise unless $ship.heading == [0.0, 1.0, 0.0]");
        actor_expect(fixture.script, "raise unless $ship.armed == false && $ship.mode == :attack");
        actor_expect(fixture.script, "raise unless $ship.tint == [1.0, 1.0, 1.0, 1.0]");
        actor_expect(fixture.script, "raise unless $ship.hull == '' && $ship.phase == 1");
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
    actor_expect(fixture.script, "class Comet < Badger::Actor; property :tail, :float; end");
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

/* Each hook gets its arguments: seconds as a Float, an input's action as a
 * Symbol with its value true, a Float, or an Array of Floats. A hook a class
 * does not define is OK. */
TB_TEST(script_actor, hooks_are_called_with_their_arguments)
{
    actor_fixture fixture = actor_start(true);
    tb_script_instance *ship = actor_make(fixture.script, "Ship", "s", NULL);
    TB_TEST_EXPECT_UINT(tb_script_instance_ready(ship), ==, TB_SCRIPT_OK);
    TB_TEST_EXPECT_UINT(tb_script_instance_update(ship, 0.25), ==, TB_SCRIPT_OK);
    TB_TEST_EXPECT_UINT(tb_script_instance_fixed_update(ship, 0.5), ==, TB_SCRIPT_OK);
    const double stick[2] = {0.5, -1.0};
    TB_TEST_EXPECT_UINT(tb_script_instance_input(ship, "fire", NULL, 0), ==, TB_SCRIPT_OK);
    TB_TEST_EXPECT_UINT(tb_script_instance_input(ship, "throttle", stick, 1), ==, TB_SCRIPT_OK);
    TB_TEST_EXPECT_UINT(tb_script_instance_input(ship, "move", stick, 2), ==, TB_SCRIPT_OK);
    TB_TEST_EXPECT_UINT(tb_script_instance_exit(ship), ==, TB_SCRIPT_OK);
    actor_expect(fixture.script,
                 "raise $calls.inspect unless $calls == [[:ready, 's'], [:update, 0.25], "
                 "[:fixed_update, 0.5], [:on_input, :fire, true], [:on_input, :throttle, 0.5], "
                 "[:on_input, :move, [0.5, -1.0]], [:exit, 's']]");

    tb_script_instance *rock = actor_make(fixture.script, "Rock", "r", NULL);
    TB_TEST_EXPECT_UINT(tb_script_instance_ready(rock), ==, TB_SCRIPT_OK);
    TB_TEST_EXPECT_UINT(tb_script_instance_update(rock, 1.0), ==, TB_SCRIPT_OK);
    TB_TEST_EXPECT_UINT(tb_script_instance_fixed_update(rock, 1.0), ==, TB_SCRIPT_OK);
    TB_TEST_EXPECT_UINT(tb_script_instance_input(rock, "fire", NULL, 0), ==, TB_SCRIPT_OK);
    TB_TEST_EXPECT_UINT(tb_script_instance_exit(rock), ==, TB_SCRIPT_OK);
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
    TB_TEST_EXPECT_STRING(error->file, ==, "classes.rb");
    TB_TEST_EXPECT_INT(error->line, ==, 46);
    TB_TEST_EXPECT(actor_contains(error->backtrace, "classes.rb:46:in update"));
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
    TB_TEST_REQUIRE_UINT(tb_script_instance_exit(boss), ==, TB_SCRIPT_OK);
    actor_expect(fixture.script,
                 "$heard = []\n"
                 "first = $ship.connect(:hit) { |damage, by| $heard << [:first, damage, by] }\n"
                 "$ship.connect(:hit, ->(*arguments) { $heard << [:second, *arguments] })\n"
                 "$ship.connect(:enraged) { $heard << :enraged }\n"
                 "raise unless $ship.emit(:hit, 5, :laser).equal?($ship)\n"
                 "raise unless $ship.disconnect(:hit, first) == true\n"
                 "raise unless $ship.disconnect(:hit, first) == false\n"
                 "raise unless $ship.disconnect(:destroyed, first) == false\n"
                 "$ship.emit(:hit, 1)\n"
                 "$ship.emit(:enraged)\n"
                 "$ship.emit(:destroyed)\n"
                 "raise $heard.inspect unless $heard == [[:first, 5, :laser], "
                 "[:second, 5, :laser], [:second, 1], :enraged]");
    actor_expect_raise(fixture.script, "$ship.emit(:landed)", "ArgumentError",
                       "Boss declares no signal :landed");
    actor_expect_raise(fixture.script, "$ship.connect(:landed) {}", "ArgumentError",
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
    actor_heard *heard = context;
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
    TB_TEST_REQUIRE_UINT(tb_script_instance_exit(ship), ==, TB_SCRIPT_OK);
    actor_heard heard = {0};
    actor_heard destroyed = {0};
    actor_expect(fixture.script, "$order = []; $ship.connect(:hit) { $order << :ruby }");
    TB_TEST_REQUIRE_UINT(tb_script_instance_connect(ship, "hit", actor_hear, &heard), ==,
                         TB_SCRIPT_OK);
    TB_TEST_REQUIRE_UINT(tb_script_instance_connect(ship, "destroyed", actor_hear, &destroyed), ==,
                         TB_SCRIPT_OK);
    actor_expect(fixture.script, "$ship.connect(:hit) { $order << :after }");

    TB_TEST_EXPECT_UINT(tb_script_instance_emit(ship, "hit"), ==, TB_SCRIPT_OK);
    TB_TEST_EXPECT_INT(heard.count, ==, 1);
    TB_TEST_EXPECT(heard.instance == ship);
    TB_TEST_EXPECT_STRING(heard.signal, ==, "hit");
    actor_expect(fixture.script, "$ship.emit(:hit, 3)");
    TB_TEST_EXPECT_INT(heard.count, ==, 2);
    actor_expect(fixture.script, "raise unless $order == [:ruby, :after, :ruby, :after]");

    heard.emit_again = "destroyed";
    TB_TEST_EXPECT_UINT(tb_script_instance_emit(ship, "hit"), ==, TB_SCRIPT_OK);
    TB_TEST_EXPECT_INT(heard.count, ==, 3);
    TB_TEST_EXPECT_INT(destroyed.count, ==, 1);
    TB_TEST_EXPECT_STRING(destroyed.signal, ==, "destroyed");

    TB_TEST_EXPECT_UINT(tb_script_instance_emit(ship, "landed"), ==, TB_SCRIPT_RAISED);
    TB_TEST_EXPECT_UINT(tb_script_instance_connect(ship, "landed", actor_hear, &heard), ==,
                        TB_SCRIPT_RAISED);
    TB_TEST_EXPECT_STRING(tb_script_last_error(fixture.script)->class_name, ==, "ArgumentError");
    actor_expect(fixture.script, "$ship.connect(:destroyed) { raise 'boom' }");
    TB_TEST_EXPECT_UINT(tb_script_instance_emit(ship, "destroyed"), ==, TB_SCRIPT_RAISED);
    TB_TEST_EXPECT_STRING(tb_script_last_error(fixture.script)->message, ==, "boom");
    TB_TEST_EXPECT_INT(destroyed.count, ==, 2);

    tb_script_instance_destroy(ship);
    actor_expect(fixture.script, "$ship.emit(:hit)");
    TB_TEST_EXPECT_INT(heard.count, ==, 3);
    actor_stop(&fixture);
}
