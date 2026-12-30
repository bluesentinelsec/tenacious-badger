/* The type registry: types and fields registered at run time, as a game
 * module or a script registers them, described back exactly; every
 * malformed registration refused; formats and migrations; and the engine's
 * own registrations. */
#include "badger/data.h"
#include "badger/str.h"
#include "badger/test.h"
#include "data_fixture.h"

#include <math.h>
#include <string.h>

static const char *const easing_choices[] = {"linear", "smooth"};

/* A type registered from strings that change afterwards, as a script's
 * binding passes strings it does not keep: the registry holds copies. */
TB_TEST(data_registry, a_type_registered_at_run_time_is_described_back)
{
    tb_data_registry *const registry = tb_data_registry_create(NULL);
    char name[32] = "ship";
    char doc[64] = "A ship the player flies.";
    char field_name[32] = "speed";
    char choice[16] = "linear";
    const char *choices[2] = {choice, "smooth"};
    tb_data_type *type = NULL;
    tb_data_type_info described = {0};
    tb_data_field_info field = {0};

    TB_TEST_REQUIRE_UINT(tb_data_define_type(registry,
                                             TB_TEMPORARY(tb_data_type_info, .name = name,
                                                          .role = TB_DATA_ROLE_COMPONENT,
                                                          .doc = doc, .origin = "script"),
                                             &type),
                         ==, TB_DATA_OK);
    TB_TEST_REQUIRE_UINT(
        tb_data_add_field(type, TB_TEMPORARY(tb_data_field_info, .name = field_name,
                                             .kind = TB_DATA_KIND_FLOAT, .doc = "Meters a second.",
                                             .default_json = "12.5", .flags = TB_DATA_FIELD_MINIMUM,
                                             .minimum = 0)),
        ==, TB_DATA_OK);
    TB_TEST_REQUIRE_UINT(
        tb_data_add_field(type, TB_TEMPORARY(tb_data_field_info, .name = "easing",
                                             .kind = TB_DATA_KIND_ENUM, .choices = choices,
                                             .choice_count = 2)),
        ==, TB_DATA_OK);
    memcpy(name, "xxxx", 5);
    memcpy(doc, "changed", 8);
    memcpy(field_name, "zzzzz", 6);
    memcpy(choice, "qqqqqq", 7);

    TB_TEST_REQUIRE_POINTER(tb_data_find_type(registry, "ship"), ==, type);
    TB_TEST_EXPECT_POINTER(tb_data_find_type(registry, "xxxx"), ==, NULL);
    tb_data_type_describe(type, &described);
    TB_TEST_EXPECT_STRING(described.name, ==, "ship");
    TB_TEST_EXPECT_STRING(described.doc, ==, "A ship the player flies.");
    TB_TEST_EXPECT_STRING(described.origin, ==, "script");
    TB_TEST_EXPECT_UINT(described.role, ==, TB_DATA_ROLE_COMPONENT);
    TB_TEST_REQUIRE_UINT(tb_data_field_count(type), ==, 2);
    tb_data_field_describe(type, 0, &field);
    TB_TEST_EXPECT_STRING(field.name, ==, "speed");
    TB_TEST_EXPECT_UINT(field.kind, ==, TB_DATA_KIND_FLOAT);
    TB_TEST_EXPECT_STRING(field.default_json, ==, "12.5");
    TB_TEST_EXPECT_HEX(field.flags, ==, TB_DATA_FIELD_MINIMUM);
    tb_data_field_describe(type, 1, &field);
    TB_TEST_EXPECT_STRING(field.name, ==, "easing");
    TB_TEST_REQUIRE_UINT(field.choice_count, ==, 2);
    TB_TEST_EXPECT_STRING(field.choices[0], ==, "linear");
    TB_TEST_EXPECT_STRING(field.choices[1], ==, "smooth");
    tb_data_registry_destroy(registry);
}

TB_TEST(data_registry, types_are_kept_in_the_order_of_their_names_and_can_be_removed)
{
    tb_data_registry *const registry = tb_data_registry_create(NULL);
    const char *const names[] = {"zebra", "Apple", "mango", "game.ship", "Enemy::Turret"};
    const char *const sorted[] = {"Apple", "Enemy::Turret", "game.ship", "mango", "zebra"};
    tb_data_type_info info = {0};

    for (size_t index = 0; index < TB_TEST_COUNT_OF(names); index++)
    {
        TB_TEST_REQUIRE_UINT(
            tb_data_define_type(registry, TB_TEMPORARY(tb_data_type_info, .name = names[index]),
                                NULL),
            ==, TB_DATA_OK);
    }
    TB_TEST_REQUIRE_UINT(tb_data_type_count(registry), ==, TB_TEST_COUNT_OF(names));
    for (size_t index = 0; index < TB_TEST_COUNT_OF(sorted); index++)
    {
        tb_data_type_describe(tb_data_type_at(registry, index), &info);
        TB_TEST_EXPECT_STRING(info.name, ==, sorted[index]);
        TB_TEST_EXPECT_STRING(info.origin, ==, "engine");
    }
    TB_TEST_EXPECT_UINT(
        tb_data_define_type(registry, TB_TEMPORARY(tb_data_type_info, .name = "mango"), NULL), ==,
        TB_DATA_DUPLICATE);
    TB_TEST_EXPECT_UINT(tb_data_remove_type(registry, "mango"), ==, TB_DATA_OK);
    TB_TEST_EXPECT_UINT(tb_data_remove_type(registry, "mango"), ==, TB_DATA_NOT_FOUND);
    TB_TEST_EXPECT_UINT(tb_data_type_count(registry), ==, 4);
    /* A script that reloads registers its type again. */
    TB_TEST_EXPECT_UINT(
        tb_data_define_type(registry, TB_TEMPORARY(tb_data_type_info, .name = "mango"), NULL), ==,
        TB_DATA_OK);
    tb_data_registry_destroy(registry);
}

TB_TEST(data_registry, malformed_types_are_refused)
{
    tb_data_type_info odd = {.name = "a"};
    tb_data_registry *const registry = tb_data_registry_create(NULL);
    const char *const bad_names[] = {"", "1ship", "_ship", "ship#rim", "ship ship", "ship/gun"};

    for (size_t index = 0; index < TB_TEST_COUNT_OF(bad_names); index++)
    {
        TB_TEST_CONTEXT("name \"%s\"", bad_names[index]);
        TB_TEST_EXPECT_UINT(
            tb_data_define_type(registry, TB_TEMPORARY(tb_data_type_info, .name = bad_names[index]),
                                NULL),
            ==, TB_DATA_INVALID);
    }
    TB_TEST_EXPECT_UINT(tb_data_define_type(registry, TB_TEMPORARY(tb_data_type_info, 0), NULL), ==,
                        TB_DATA_INVALID);
    odd.role = (tb_data_role)7;
    TB_TEST_EXPECT_UINT(tb_data_define_type(registry, &odd, NULL), ==, TB_DATA_INVALID);
    TB_TEST_EXPECT_UINT(
        tb_data_define_type(
            registry, TB_TEMPORARY(tb_data_type_info, .name = "a", .order_field = "Order"), NULL),
        ==, TB_DATA_INVALID);
    TB_TEST_EXPECT_UINT(
        tb_data_define_type(registry,
                            TB_TEMPORARY(tb_data_type_info, .name = "a", .doc = "\xff\xfe"), NULL),
        ==, TB_DATA_INVALID);
    TB_TEST_EXPECT_UINT(tb_data_type_count(registry), ==, 0);
    tb_data_registry_destroy(registry);
}

typedef struct bad_field
{
    const char *why;
    tb_data_field_info info;
} bad_field;

/* Each field is wrong in one way; each is refused, and the type keeps none. */
TB_TEST(data_registry, malformed_fields_are_refused)
{
    static const char *const no_choices[] = {NULL};
    const bad_field cases[] = {
        {"a name with a capital", {.name = "Speed", .kind = TB_DATA_KIND_FLOAT}},
        {"a name with a dash", {.name = "top-speed", .kind = TB_DATA_KIND_FLOAT}},
        {"no name", {.kind = TB_DATA_KIND_FLOAT}},
        {"a kind out of range", {.name = "a", .kind = (tb_data_kind)99}},
        {"a default that is not JSON",
         {.name = "a", .kind = TB_DATA_KIND_FLOAT, .default_json = "1."}},
        {"a default of another kind",
         {.name = "a", .kind = TB_DATA_KIND_BOOL, .default_json = "1"}},
        {"an integer default with a fraction",
         {.name = "a", .kind = TB_DATA_KIND_INT, .default_json = "1.5"}},
        {"a default out of range",
         {.name = "a",
          .kind = TB_DATA_KIND_FLOAT,
          .default_json = "-1",
          .flags = TB_DATA_FIELD_MINIMUM}},
        {"a vector default too short",
         {.name = "a", .kind = TB_DATA_KIND_VEC3, .default_json = "[1, 2]"}},
        {"an enum default not a choice",
         {.name = "a",
          .kind = TB_DATA_KIND_ENUM,
          .default_json = "\"cubic\"",
          .choices = easing_choices,
          .choice_count = 2}},
        {"an enum without choices", {.name = "a", .kind = TB_DATA_KIND_ENUM}},
        {"an enum with a null choice",
         {.name = "a", .kind = TB_DATA_KIND_ENUM, .choices = no_choices, .choice_count = 1}},
        {"a required number",
         {.name = "a", .kind = TB_DATA_KIND_FLOAT, .requirement = TB_DATA_REQUIRED}},
        {"a required boolean",
         {.name = "a", .kind = TB_DATA_KIND_BOOL, .requirement = TB_DATA_REQUIRED}},
        {"a requirement out of range",
         {.name = "a", .kind = TB_DATA_KIND_STRING, .requirement = (tb_data_requirement)9}},
        {"a range on a string",
         {.name = "a", .kind = TB_DATA_KIND_STRING, .flags = TB_DATA_FIELD_MAXIMUM}},
        {"a range that is not finite",
         {.name = "a",
          .kind = TB_DATA_KIND_FLOAT,
          .flags = TB_DATA_FIELD_MAXIMUM,
          .maximum = HUGE_VAL}},
        {"a list of lists",
         {.name = "a", .kind = TB_DATA_KIND_LIST, .element_kind = TB_DATA_KIND_LIST}},
        {"a map of components",
         {.name = "a", .kind = TB_DATA_KIND_MAP, .element_kind = TB_DATA_KIND_COMPONENTS}},
        {"ID keys on a list",
         {.name = "a", .kind = TB_DATA_KIND_LIST, .flags = TB_DATA_FIELD_ID_KEYS}},
        {"an unknown flag", {.name = "a", .kind = TB_DATA_KIND_FLOAT, .flags = 64}},
        {"a struct without a type", {.name = "a", .kind = TB_DATA_KIND_STRUCT}},
        {"a list default that is an object",
         {.name = "a",
          .kind = TB_DATA_KIND_LIST,
          .default_json = "{}",
          .element_kind = TB_DATA_KIND_INT}},
        {"documentation that is not UTF-8",
         {.name = "a", .kind = TB_DATA_KIND_FLOAT, .doc = "\xc3"}},
    };
    tb_data_registry *const registry = tb_data_registry_create(NULL);
    tb_data_type *type = NULL;

    TB_TEST_REQUIRE_UINT(
        tb_data_define_type(registry, TB_TEMPORARY(tb_data_type_info, .name = "thing"), &type), ==,
        TB_DATA_OK);
    for (size_t index = 0; index < TB_TEST_COUNT_OF(cases); index++)
    {
        TB_TEST_CONTEXT("%s", cases[index].why);
        TB_TEST_EXPECT_UINT(tb_data_add_field(type, &cases[index].info), ==, TB_DATA_INVALID);
    }
    TB_TEST_EXPECT_UINT(tb_data_field_count(type), ==, 0);
    TB_TEST_EXPECT_UINT(tb_data_add_field(type, TB_TEMPORARY(tb_data_field_info, .name = "a",
                                                             .kind = TB_DATA_KIND_ANY)),
                        ==, TB_DATA_OK);
    TB_TEST_EXPECT_UINT(tb_data_add_field(type, TB_TEMPORARY(tb_data_field_info, .name = "a",
                                                             .kind = TB_DATA_KIND_INT)),
                        ==, TB_DATA_DUPLICATE);
    tb_data_registry_destroy(registry);
}

static void migrate_nothing(tb_data_check *check, tb_data_node *root, void *context)
{
    (void)check;
    (void)root;
    (void)context;
}

TB_TEST(data_registry, formats_and_migrations_are_registered_once_each)
{
    tb_data_registry *const registry = tb_data_registry_create(NULL);

    TB_TEST_EXPECT_UINT(
        tb_data_define_format(registry, TB_TEMPORARY(tb_data_format_info, .name = "f", .version = 0,
                                                     .root_type = "r")),
        ==, TB_DATA_INVALID);
    TB_TEST_EXPECT_UINT(tb_data_define_format(
                            registry, TB_TEMPORARY(tb_data_format_info, .name = "f", .version = 1)),
                        ==, TB_DATA_INVALID);
    TB_TEST_EXPECT_UINT(
        tb_data_define_format(registry,
                              TB_TEMPORARY(tb_data_format_info, .version = 1, .root_type = "r")),
        ==, TB_DATA_INVALID);
    TB_TEST_REQUIRE_UINT(
        tb_data_define_format(registry, TB_TEMPORARY(tb_data_format_info, .name = "f", .version = 3,
                                                     .root_type = "r")),
        ==, TB_DATA_OK);
    TB_TEST_EXPECT_UINT(
        tb_data_define_format(registry, TB_TEMPORARY(tb_data_format_info, .name = "f", .version = 3,
                                                     .root_type = "r")),
        ==, TB_DATA_DUPLICATE);
    TB_TEST_EXPECT_UINT(tb_data_add_migration(registry, "g", 1, migrate_nothing, NULL), ==,
                        TB_DATA_NOT_FOUND);
    TB_TEST_EXPECT_UINT(tb_data_add_migration(registry, "f", 0, migrate_nothing, NULL), ==,
                        TB_DATA_INVALID);
    /* There is no migration from the current version: nothing is newer. */
    TB_TEST_EXPECT_UINT(tb_data_add_migration(registry, "f", 3, migrate_nothing, NULL), ==,
                        TB_DATA_INVALID);
    TB_TEST_EXPECT_UINT(tb_data_add_migration(registry, "f", 1, migrate_nothing, NULL), ==,
                        TB_DATA_OK);
    TB_TEST_EXPECT_UINT(tb_data_add_migration(registry, "f", 1, migrate_nothing, NULL), ==,
                        TB_DATA_DUPLICATE);
    TB_TEST_EXPECT_UINT(tb_data_add_migration(registry, "f", 2, migrate_nothing, NULL), ==,
                        TB_DATA_OK);
    tb_data_registry_destroy(registry);
}

/* The components docs/data-model.md lists, each a component, each field
 * with its default; registering the engine twice is refused. */
TB_TEST(data_registry, the_engine_registers_its_formats_and_components)
{
    static const char *const components[] = {
        "transform",     "transform2d",  "camera",         "mesh",     "sprite",
        "light",         "audio_source", "audio_listener", "gui",      "text",
        "collider",      "body",         "trigger",        "animator", "input_actions",
        "state_machine", "timer",        "spawner",        "script",   "behavior"};
    tb_data_registry *const registry = data_engine_registry();
    tb_data_type_info info = {0};
    tb_data_document *document = NULL;

    for (size_t index = 0; index < TB_TEST_COUNT_OF(components); index++)
    {
        const tb_data_type *const type = tb_data_find_type(registry, components[index]);
        TB_TEST_CONTEXT("component %s", components[index]);
        TB_TEST_REQUIRE_POINTER(type, !=, NULL);
        tb_data_type_describe(type, &info);
        TB_TEST_EXPECT_UINT(info.role, ==, TB_DATA_ROLE_COMPONENT);
        TB_TEST_EXPECT_POINTER(info.doc, !=, NULL);
    }
    TB_TEST_EXPECT_UINT(tb_data_register_engine(registry), ==, TB_DATA_DUPLICATE);
    TB_TEST_REQUIRE_UINT(tb_data_document_create(registry, "badger-project", &document), ==,
                         TB_DATA_OK);
    TB_TEST_EXPECT_STRING(tb_data_document_format(document), ==, "badger-project");
    TB_TEST_EXPECT_INT(tb_data_document_file_version(document), ==, 4);
    tb_data_document_destroy(document);
    TB_TEST_EXPECT_UINT(tb_data_document_create(registry, "badger-nothing", &document), ==,
                        TB_DATA_NOT_FOUND);
    TB_TEST_EXPECT_POINTER(document, ==, NULL);
    tb_data_registry_destroy(registry);
}

TB_TEST(data_registry, ids_are_eight_letters_and_digits_and_new_each_time)
{
    char first[TB_DATA_ID_LENGTH + 1] = {0};
    char next[TB_DATA_ID_LENGTH + 1] = {0};
    size_t same = 0;

    TB_TEST_REQUIRE(tb_data_make_id(first));
    TB_TEST_EXPECT_UINT(tb_str_length(first), ==, TB_DATA_ID_LENGTH);
    TB_TEST_EXPECT(tb_data_is_id(first));
    for (size_t index = 0; index < 1000; index++)
    {
        TB_TEST_REQUIRE(tb_data_make_id(next));
        for (size_t at = 0; at < TB_DATA_ID_LENGTH; at++)
        {
            const char c = next[at];
            TB_TEST_REQUIRE((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z'));
            TB_TEST_REQUIRE(c != 'i' && c != 'l' && c != 'o' && c != 'u');
        }
        same += tb_str_equal(first, next) ? 1u : 0u;
    }
    TB_TEST_EXPECT_UINT(same, ==, 0);
    TB_TEST_EXPECT(tb_data_is_id("Ship_2-a"));
    TB_TEST_EXPECT(!tb_data_is_id(""));
    TB_TEST_EXPECT(!tb_data_is_id("ship/gun"));
    TB_TEST_EXPECT(!tb_data_is_id("ship.gun"));
    TB_TEST_EXPECT(!tb_data_is_id("a234567890123456789012345678901234567890123456789012345678901234"
                                  "5"));
}

TB_TEST(data_registry, kinds_and_results_have_names)
{
    TB_TEST_EXPECT_STRING(tb_data_kind_name(TB_DATA_KIND_VEC3), ==, "vec3");
    TB_TEST_EXPECT_STRING(tb_data_kind_name(TB_DATA_KIND_COMPONENTS), ==, "components");
    TB_TEST_EXPECT_STRING(tb_data_kind_name((tb_data_kind)99), ==, "unknown");
    for (int kind = TB_DATA_KIND_BOOL; kind <= TB_DATA_KIND_ANY; kind++)
    {
        TB_TEST_EXPECT_STRING(tb_data_kind_name((tb_data_kind)kind), !=, "unknown");
    }
    TB_TEST_EXPECT_STRING(tb_data_result_name(TB_DATA_OK), ==, "ok");
    TB_TEST_EXPECT_STRING(tb_data_result_name(TB_DATA_MALFORMED), ==, "malformed data");
    for (int result = TB_DATA_OK; result <= TB_DATA_OUTPUT_FAILED; result++)
    {
        TB_TEST_EXPECT_STRING(tb_data_result_name((tb_data_result)result), !=, "unknown result");
    }
    TB_TEST_EXPECT_STRING(tb_data_result_name((tb_data_result)99), ==, "unknown result");
}
