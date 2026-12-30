/* Damaged files: a scene's full form, mutated and cut at random, never reads
 * or writes out of bounds (run under AddressSanitizer), and whatever loads
 * is written in a form that loads again to the same text; and schemas,
 * which editors read, are JSON, deterministic, and describe every type. */
#include "badger/arena.h"
#include "badger/data.h"
#include "badger/json.h"
#include "badger/memory.h"
#include "badger/str.h"
#include "badger/test.h"
#include "data_fixture.h"

#include <string.h>

static const char rich_scene[] =
    "{\"format\":\"badger-scene\",\"version\":1,\"id\":\"k3f9q2xa\",\"name\":\"Title\","
    "\"camera\":\"cam\",\"variables\":{\"lives\":{\"type\":\"int\",\"value\":3}},"
    "\"events\":[{\"on\":\"on_enter\",\"actions\":[{\"action\":\"audio.play\",\"target\":\"ship\","
    "\"args\":{\"volume\":0.5}}]}],\"actors\":{\"cam\":{\"components\":{\"camera\":{\"fov\":60}}},"
    "\"ship\":{\"order\":-1,\"tags\":[\"player\"],\"components\":{\"sprite\":{\"sheet\":"
    "\"/Game/ship.sprites.json\"},\"light#rim\":{\"intensity\":2.5},\"wobble\":{\"z\":[1,{}]},"
    "\"state_machine\":{\"initial\":\"idle\",\"states\":{\"idle\":{\"transitions\":[{\"on\":\"go\","
    "\"to\":\"idle\"}]}}}},\"connections\":[{\"event\":\"hit\",\"target\":\"cam\",\"action\":"
    "\"shake\"}],\"children\":{\"gun\":{\"instance\":\"/Game/gun.scene.json\",\"overrides\":{"
    "\"barrel/mesh.visible\":false}}}}}}";

/* One random change: a byte replaced, inserted, removed, or the text cut. */
static size_t mutate(char *text, size_t length, size_t capacity)
{
    static const char interesting[] = "{}[]\",:0-1e.tfn\\ u#/";
    const size_t at = (size_t)tb_test_random_below(length > 0 ? length : 1);
    char replacement = (char)tb_test_random_below(256);

    if (tb_test_random_below(2) == 0)
    {
        replacement = interesting[tb_test_random_below(sizeof(interesting) - 1)];
    }
    switch (tb_test_random_below(4))
    {
    case 0:
        if (length > 0)
        {
            text[at] = replacement;
        }
        return length;
    case 1:
        if (length + 1 < capacity)
        {
            memmove(text + at + 1, text + at, length - at);
            text[at] = replacement;
            return length + 1;
        }
        return length;
    case 2:
        if (length > 0)
        {
            memmove(text + at, text + at + 1, length - at - 1);
            return length - 1;
        }
        return length;
    default:
        return at;
    }
}

TB_TEST(data_fuzz, damaged_scenes_load_safely_and_round_trip)
{
    tb_data_registry *const registry = data_engine_registry();
    tb_data_diagnostics *const diagnostics = tb_data_diagnostics_create();
    char *const full = data_full_form(registry, rich_scene);
    const size_t full_length = tb_str_length(full);
    const size_t capacity = full_length + 64;
    char *const text = (char *)tb_malloc(capacity);
    size_t loaded = 0;

    TB_TEST_REQUIRE_POINTER(full, !=, NULL);
    for (size_t round = 0; round < 1500; round++)
    {
        size_t length = full_length;
        const size_t changes = 1 + (size_t)tb_test_random_below(6);
        const tb_data_stage stage = (tb_data_stage)tb_test_random_below(3);
        const tb_data_load_options options = {.stage = stage, .keep_on_error = true};
        tb_data_document *document = NULL;
        tb_data_result result = TB_DATA_OK;

        memcpy(text, full, full_length);
        for (size_t change = 0; change < changes; change++)
        {
            length = mutate(text, length, capacity);
        }
        tb_data_diagnostics_clear(diagnostics);
        result = tb_data_load(registry, text, length, &options, &document, diagnostics);
        TB_TEST_CONTEXT("round %zu, result %s", round, tb_data_result_name(result));
        TB_TEST_REQUIRE(result != TB_DATA_OK || tb_data_diagnostics_errors(diagnostics) == 0);
        TB_TEST_REQUIRE(tb_data_diagnostics_count(diagnostics) > 0 || result == TB_DATA_OK);
        if (document == NULL)
        {
            continue;
        }
        loaded++;
        if (result == TB_DATA_OK)
        {
            /* What loads is written so that it loads again, to the same text. */
            char *const once = data_save(document);
            char *const twice = data_full_form(registry, once);
            TB_TEST_REQUIRE_POINTER(twice, !=, NULL);
            TB_TEST_EXPECT_STRING(twice, ==, once);
            tb_free(twice);
            tb_free(once);
        }
        else
        {
            /* A document kept with its errors still writes, or says why not. */
            tb_stream sink = {0};
            tb_stream_open_buffer(NULL, &sink);
            (void)tb_data_save(document, &sink);
            (void)tb_stream_close(&sink);
        }
        tb_data_document_destroy(document);
    }
    /* Enough of the damage was small enough to load, so the round trips ran. */
    TB_TEST_EXPECT_UINT(loaded, >, 100);
    tb_free(text);
    tb_free(full);
    tb_data_diagnostics_destroy(diagnostics);
    tb_data_registry_destroy(registry);
}

/* Nesting deeper than a file may have is refused, not followed. */
TB_TEST(data_fuzz, deep_nesting_is_refused)
{
    tb_data_registry *const registry = data_engine_registry();
    tb_data_diagnostics *const diagnostics = tb_data_diagnostics_create();
    tb_data_document *document = NULL;
    const size_t depth = 400;
    const char head[] = "{\"format\":\"badger-scene\",\"version\":1,\"id\":\"s\",\"name\":";
    char *const text = (char *)tb_malloc(sizeof(head) + depth * 2 + 4);
    size_t used = sizeof(head) - 1;

    memcpy(text, head, used);
    for (size_t index = 0; index < depth; index++)
    {
        text[used] = '[';
        used++;
    }
    for (size_t index = 0; index < depth; index++)
    {
        text[used] = ']';
        used++;
    }
    memcpy(text + used, "}", 2);
    TB_TEST_EXPECT_UINT(data_load(registry, text, TB_DATA_STAGE_RUN, &document, diagnostics), ==,
                        TB_DATA_TOO_LARGE);
    TB_TEST_EXPECT_UINT(tb_data_diagnostics_errors(diagnostics), ==, 1);
    tb_free(text);
    tb_data_diagnostics_destroy(diagnostics);
    tb_data_registry_destroy(registry);
}

/* A schema of the engine's formats. */
static char *write_schema(const tb_data_registry *registry, const char *format)
{
    tb_stream sink = {0};
    size_t length = 0;
    const unsigned char *bytes = NULL;
    char *text = NULL;

    tb_stream_open_buffer(NULL, &sink);
    TB_TEST_REQUIRE_UINT(tb_data_write_schema(registry, format, &sink), ==, TB_DATA_OK);
    bytes = tb_stream_buffer_bytes(&sink, &length);
    text = (char *)tb_malloc(length + 1);
    memcpy(text, bytes, length);
    text[length] = '\0';
    (void)tb_stream_close(&sink);
    return text;
}

static const tb_json_value *json_path(const tb_json_value *value, const char *const *keys,
                                      size_t count)
{
    for (size_t index = 0; index < count && value != NULL; index++)
    {
        value = tb_json_find(value, keys[index], tb_str_length(keys[index]));
    }
    return value;
}

TB_TEST(data_schema, schemas_describe_every_type_and_are_deterministic)
{
    static const char *const formats[] = {"badger-project", "badger-scene"};
    static const char *const intensity_minimum[] = {"$defs", "light", "properties", "intensity",
                                                    "minimum"};
    static const char *const sheet_required[] = {"$defs", "sprite", "properties", "sheet",
                                                 "x-badger-required"};
    static const char *const light_pattern[] = {"$defs",
                                                "actor",
                                                "properties",
                                                "components",
                                                "patternProperties",
                                                "^light(#[A-Za-z0-9_-]{1,64})?$",
                                                "$ref"};
    static const char *const format_const[] = {"properties", "format", "const"};
    tb_data_registry *const registry = data_engine_registry();
    tb_arena *const arena = tb_arena_create(0);

    for (size_t index = 0; index < TB_TEST_COUNT_OF(formats); index++)
    {
        char *const first = write_schema(registry, formats[index]);
        char *const second = write_schema(registry, formats[index]);
        const tb_json_value *root = NULL;
        size_t length = 0;
        double minimum = -1.0;

        TB_TEST_CONTEXT("%s", formats[index]);
        TB_TEST_EXPECT_STRING(first, ==, second);
        TB_TEST_REQUIRE_UINT(tb_json_parse(first, tb_str_length(first), NULL, arena, &root, NULL),
                             ==, TB_JSON_OK);
        TB_TEST_EXPECT_STRING(tb_json_as_text(json_path(root, format_const, 3), &length), ==,
                              formats[index]);
        TB_TEST_EXPECT_UINT(tb_json_count(tb_json_find(root, "$defs", 5)), ==,
                            tb_data_type_count(registry));
        TB_TEST_REQUIRE(tb_json_as_double(json_path(root, intensity_minimum, 5), &minimum));
        TB_TEST_EXPECT_FLOAT(minimum, ==, 0.0);
        TB_TEST_EXPECT_STRING(tb_json_as_text(json_path(root, sheet_required, 5), &length), ==,
                              "run");
        TB_TEST_EXPECT_STRING(tb_json_as_text(json_path(root, light_pattern, 7), &length), ==,
                              "#/$defs/light");
        tb_free(second);
        tb_free(first);
    }
    {
        tb_stream sink = {0};
        tb_stream_open_buffer(NULL, &sink);
        TB_TEST_EXPECT_UINT(tb_data_write_schema(registry, "badger-nothing", &sink), ==,
                            TB_DATA_NOT_FOUND);
        (void)tb_stream_close(&sink);
    }
    tb_arena_destroy(arena);
    tb_data_registry_destroy(registry);
}
