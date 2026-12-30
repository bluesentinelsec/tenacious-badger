/* Documents: a file read, checked and filled in, then written in full and
 * deterministically; every error of a file reported at once, each where it
 * is; components not registered kept as written; requirements by stage;
 * and headers that cannot be read. */
#include "badger/data.h"
#include "badger/memory.h"
#include "badger/str.h"
#include "badger/test.h"
#include "badger/vfs.h"
#include "data_fixture.h"

#include <string.h>

static const char *const mode_choices[] = {"a", "b"};

/* A format of the test's own, whose full form is short enough to write out:
 * every kind of field that orders, defaults and preserves differently. */
static tb_data_registry *test_registry(void)
{
    tb_data_registry *const registry = tb_data_registry_create(NULL);
    tb_data_type *pose = NULL;
    tb_data_type *item = NULL;
    tb_data_type *wheel = NULL;
    tb_data_type *root = NULL;
    const tb_data_field_info root_fields[] = {
        {.name = "name", .kind = TB_DATA_KIND_STRING, .requirement = TB_DATA_REQUIRED},
        {.name = "count",
         .kind = TB_DATA_KIND_INT,
         .default_json = "3",
         .flags = TB_DATA_FIELD_MINIMUM | TB_DATA_FIELD_MAXIMUM,
         .minimum = 0,
         .maximum = 10},
        {.name = "ratio", .kind = TB_DATA_KIND_FLOAT},
        {.name = "mode", .kind = TB_DATA_KIND_ENUM, .choices = mode_choices, .choice_count = 2},
        {.name = "pos", .kind = TB_DATA_KIND_VEC2},
        {.name = "pose", .kind = TB_DATA_KIND_STRUCT, .type = "pose"},
        {.name = "items",
         .kind = TB_DATA_KIND_MAP,
         .flags = TB_DATA_FIELD_ID_KEYS,
         .element_kind = TB_DATA_KIND_STRUCT,
         .type = "item"},
        {.name = "tags", .kind = TB_DATA_KIND_LIST, .element_kind = TB_DATA_KIND_STRING},
        {.name = "icon", .kind = TB_DATA_KIND_RESOURCE, .requirement = TB_DATA_REQUIRED_TO_EXPORT},
        {.name = "extra", .kind = TB_DATA_KIND_ANY},
        {.name = "parts", .kind = TB_DATA_KIND_COMPONENTS},
    };

    TB_TEST_REQUIRE_UINT(
        tb_data_define_type(registry, TB_TEMPORARY(tb_data_type_info, .name = "pose"), &pose), ==,
        TB_DATA_OK);
    TB_TEST_REQUIRE_UINT(
        tb_data_add_field(pose, TB_TEMPORARY(tb_data_field_info, .name = "x",
                                             .kind = TB_DATA_KIND_FLOAT, .default_json = "0.5")),
        ==, TB_DATA_OK);
    TB_TEST_REQUIRE_UINT(tb_data_add_field(pose, TB_TEMPORARY(tb_data_field_info, .name = "tag",
                                                              .kind = TB_DATA_KIND_STRING)),
                         ==, TB_DATA_OK);
    TB_TEST_REQUIRE_UINT(
        tb_data_define_type(registry,
                            TB_TEMPORARY(tb_data_type_info, .name = "item", .order_field = "order"),
                            &item),
        ==, TB_DATA_OK);
    TB_TEST_REQUIRE_UINT(tb_data_add_field(item, TB_TEMPORARY(tb_data_field_info, .name = "order",
                                                              .kind = TB_DATA_KIND_INT)),
                         ==, TB_DATA_OK);
    TB_TEST_REQUIRE_UINT(tb_data_add_field(item, TB_TEMPORARY(tb_data_field_info, .name = "label",
                                                              .kind = TB_DATA_KIND_STRING)),
                         ==, TB_DATA_OK);
    TB_TEST_REQUIRE_UINT(tb_data_define_type(registry,
                                             TB_TEMPORARY(tb_data_type_info, .name = "wheel",
                                                          .role = TB_DATA_ROLE_COMPONENT),
                                             &wheel),
                         ==, TB_DATA_OK);
    TB_TEST_REQUIRE_UINT(
        tb_data_add_field(wheel, TB_TEMPORARY(tb_data_field_info, .name = "radius",
                                              .kind = TB_DATA_KIND_FLOAT, .default_json = "1")),
        ==, TB_DATA_OK);
    TB_TEST_REQUIRE_UINT(
        tb_data_define_type(registry, TB_TEMPORARY(tb_data_type_info, .name = "doc"), &root), ==,
        TB_DATA_OK);
    for (size_t index = 0; index < TB_TEST_COUNT_OF(root_fields); index++)
    {
        TB_TEST_REQUIRE_UINT(tb_data_add_field(root, &root_fields[index]), ==, TB_DATA_OK);
    }
    TB_TEST_REQUIRE_UINT(
        tb_data_define_format(registry, TB_TEMPORARY(tb_data_format_info, .name = "test-doc",
                                                     .version = 1, .root_type = "doc")),
        ==, TB_DATA_OK);
    return registry;
}

static const char full_form[] = "{\n"
                                "  \"format\": \"test-doc\",\n"
                                "  \"version\": 1,\n"
                                "  \"name\": \"n\",\n"
                                "  \"count\": 3,\n"
                                "  \"ratio\": 0.1,\n"
                                "  \"mode\": \"a\",\n"
                                "  \"pos\": [\n"
                                "    0.0,\n"
                                "    0.0\n"
                                "  ],\n"
                                "  \"pose\": {\n"
                                "    \"x\": 0.5,\n"
                                "    \"tag\": \"\"\n"
                                "  },\n"
                                "  \"items\": {\n"
                                "    \"c\": {\n"
                                "      \"order\": 0,\n"
                                "      \"label\": \"\"\n"
                                "    },\n"
                                "    \"a\": {\n"
                                "      \"order\": 1,\n"
                                "      \"label\": \"\"\n"
                                "    },\n"
                                "    \"b\": {\n"
                                "      \"order\": 1,\n"
                                "      \"label\": \"\"\n"
                                "    }\n"
                                "  },\n"
                                "  \"tags\": [],\n"
                                "  \"icon\": \"\",\n"
                                "  \"extra\": {\n"
                                "    \"z\": 1.50,\n"
                                "    \"a\": [\n"
                                "      true,\n"
                                "      null\n"
                                "    ]\n"
                                "  },\n"
                                "  \"parts\": {\n"
                                "    \"engine\": {\n"
                                "      \"y\": 1,\n"
                                "      \"x\": 2\n"
                                "    },\n"
                                "    \"wheel\": {\n"
                                "      \"radius\": 2.0\n"
                                "    },\n"
                                "    \"wheel#front\": {\n"
                                "      \"radius\": 1.0\n"
                                "    }\n"
                                "  }\n"
                                "}\n";

/* What a file leaves out is written with its default; fields in the order
 * the type added them; a map of an ordered type by its order, then key; a
 * float in its fewest digits; components by key; and what no field
 * describes, and a component not registered, exactly as written. */
TB_TEST(data_document, a_file_is_written_in_full_and_in_order)
{
    tb_data_registry *const registry = test_registry();
    char *const written = data_full_form(
        registry,
        "{\"version\":1,\"format\":\"test-doc\",\"name\":\"n\",\"ratio\":0.10,"
        "\"items\":{\"b\":{\"order\":1},\"a\":{\"order\":1},\"c\":{}},"
        "\"extra\":{\"z\":1.50,\"a\":[true,null]},"
        "\"parts\":{\"wheel#front\":{},\"wheel\":{\"radius\":2},\"engine\":{\"y\":1,\"x\":2}}}");

    TB_TEST_REQUIRE_POINTER(written, !=, NULL);
    TB_TEST_EXPECT_STRING(written, ==, full_form);
    tb_free(written);
    tb_data_registry_destroy(registry);
}

/* A file in its full form is read and written back byte for byte. */
TB_TEST(data_document, the_full_form_is_written_back_byte_for_byte)
{
    tb_data_registry *const registry = test_registry();
    tb_data_diagnostics *const diagnostics = tb_data_diagnostics_create();
    tb_data_document *document = NULL;
    char *written = NULL;

    TB_TEST_REQUIRE_UINT(data_load(registry, full_form, TB_DATA_STAGE_RUN, &document, diagnostics),
                         ==, TB_DATA_OK);
    /* The one warning: "engine" is not a registered component. */
    TB_TEST_EXPECT_UINT(tb_data_diagnostics_errors(diagnostics), ==, 0);
    TB_TEST_EXPECT_UINT(tb_data_diagnostics_warnings(diagnostics), ==, 1);
    TB_TEST_EXPECT(data_find(diagnostics, TB_DATA_WARNING, "$.parts.engine",
                             "a component type not registered; kept as written", NULL));
    written = data_save(document);
    TB_TEST_EXPECT_STRING(written, ==, full_form);
    tb_free(written);
    tb_data_document_destroy(document);
    tb_data_diagnostics_destroy(diagnostics);
    tb_data_registry_destroy(registry);
}

/* The engine's own formats too: a scene and a project of few keys come out
 * in a full form that comes out again the same. */
TB_TEST(data_document, the_engine_formats_full_forms_are_stable)
{
    static const char *const texts[] = {
        "{\"format\":\"badger-scene\",\"version\":1,\"id\":\"k3f9q2xa\",\"name\":\"Title\","
        "\"camera\":\"cam\",\"variables\":{\"lives\":{\"type\":\"int\",\"value\":3}},"
        "\"actors\":{\"cam\":{\"components\":{\"camera\":{\"fov\":60},\"transform\":{}}},"
        "\"ship\":{\"order\":-1,\"components\":{\"sprite\":{\"sheet\":\"/Game/ship.sprites.json\"},"
        "\"light#rim\":{\"intensity\":2.5}},\"children\":{\"gun\":{\"tags\":[\"weapon\"]}}}}}",
        "{\"format\":\"badger-project\",\"version\":1,\"id\":\"io.github.someone.game\","
        "\"name\":\"Game\",\"startup\":{\"scene\":\"/Game/Title.scene.json\"}}",
    };
    tb_data_registry *const registry = data_engine_registry();

    for (size_t index = 0; index < TB_TEST_COUNT_OF(texts); index++)
    {
        char *const once = data_full_form(registry, texts[index]);
        char *twice = NULL;
        TB_TEST_REQUIRE_POINTER(once, !=, NULL);
        twice = data_full_form(registry, once);
        TB_TEST_REQUIRE_POINTER(twice, !=, NULL);
        TB_TEST_EXPECT_STRING(twice, ==, once);
        tb_free(twice);
        tb_free(once);
    }
    tb_data_registry_destroy(registry);
}

/* One file with a fault of each kind: every one is reported, at its line
 * and column, with the JSON path of the value at fault. */
TB_TEST(data_document, every_error_of_a_file_is_reported_at_once)
{
    static const char text[] = "{\n"
                               "  \"format\": \"test-doc\",\n"
                               "  \"version\": 1,\n"
                               "  \"name\": \"\",\n"
                               "  \"count\": 11,\n"
                               "  \"ratio\": \"x\",\n"
                               "  \"mode\": \"c\",\n"
                               "  \"pos\": [1],\n"
                               "  \"colour\": 1,\n"
                               "  \"items\": {\"bad id\": {\"order\": 1.5}},\n"
                               "  \"parts\": {\"Bad#\": {}, \"pose\": {}, \"wheel\": 3},\n"
                               "  \"pose\": {\"x\": true}\n"
                               "}\n";
    typedef struct expected
    {
        const char *path;
        const char *reason;
        size_t line;
        size_t column;
        const char *detail;
    } expected;
    static const expected faults[] = {
        {"$.name", "missing required value", 4, 11, ""},
        {"$.count", "a number above the maximum", 5, 12, ""},
        {"$.ratio", "expected a number", 6, 12, ""},
        {"$.mode", "not one of the choices", 7, 11, "c"},
        {"$.pos", "expected an array of 2 numbers", 8, 10, ""},
        {"$.colour", "unknown key", 9, 13, "colour"},
        {"$.items[\"bad id\"]", "a key that is not an ID", 10, 23, "bad id"},
        {"$.items[\"bad id\"].order", "expected an integer", 10, 33, ""},
        {"$.parts[\"Bad#\"]", "expected a component's type, or type#name", 11, 21, "Bad#"},
        {"$.parts.pose", "not a component type", 11, 33, "pose"},
        {"$.parts.wheel", "expected an object", 11, 46, ""},
        {"$.pose.x", "expected a number", 12, 17, ""},
    };
    tb_data_registry *const registry = test_registry();
    tb_data_diagnostics *const diagnostics = tb_data_diagnostics_create();
    tb_data_document *document = NULL;
    tb_data_diagnostic found = TB_ZERO;

    TB_TEST_EXPECT_UINT(data_load(registry, text, TB_DATA_STAGE_RUN, &document, diagnostics), ==,
                        TB_DATA_INVALID);
    TB_TEST_EXPECT_POINTER(document, ==, NULL);
    data_print(diagnostics);
    TB_TEST_EXPECT_UINT(tb_data_diagnostics_errors(diagnostics), ==, TB_TEST_COUNT_OF(faults));
    for (size_t index = 0; index < TB_TEST_COUNT_OF(faults); index++)
    {
        TB_TEST_CONTEXT("%s: %s", faults[index].path, faults[index].reason);
        TB_TEST_REQUIRE(data_find(diagnostics, TB_DATA_ERROR, faults[index].path,
                                  faults[index].reason, &found));
        TB_TEST_EXPECT_UINT(found.line, ==, faults[index].line);
        TB_TEST_EXPECT_UINT(found.column, ==, faults[index].column);
        TB_TEST_EXPECT_STRING(found.detail, ==, faults[index].detail);
        TB_TEST_EXPECT_STRING(found.file, ==, "test.json");
    }
    TB_TEST_REQUIRE(
        data_find(diagnostics, TB_DATA_ERROR, "$.mode", "not one of the choices", &found));
    TB_TEST_EXPECT_STRING(found.message, ==,
                          "test.json:7:11: error: $.mode: not one of the choices \"c\"");
    tb_data_diagnostics_destroy(diagnostics);
    tb_data_registry_destroy(registry);
}

/* An editor keeps a file with errors open, with what failed as it was. */
TB_TEST(data_document, a_file_with_errors_is_kept_when_asked)
{
    tb_data_registry *const registry = test_registry();
    const char text[] = "{\"format\":\"test-doc\",\"version\":1,\"name\":\"n\",\"count\":\"many\"}";
    const tb_data_load_options options = {.keep_on_error = true};
    tb_data_document *document = NULL;
    char *written = NULL;

    TB_TEST_REQUIRE_UINT(tb_data_load(registry, text, sizeof(text) - 1, &options, &document, NULL),
                         ==, TB_DATA_INVALID);
    TB_TEST_REQUIRE_POINTER(document, !=, NULL);
    TB_TEST_EXPECT_STRING(tb_data_string(tb_data_get(tb_data_root(document), "count"), NULL), ==,
                          "many");
    written = data_save(document);
    TB_TEST_EXPECT(data_contains(written, "\"count\": \"many\""));
    tb_free(written);
    tb_data_document_destroy(document);
    tb_data_registry_destroy(registry);
}

/* A value required to run is an error at run and at export, and a warning
 * in an editor; one required to export is an error at export alone. */
TB_TEST(data_document, requirements_depend_on_the_stage)
{
    tb_data_registry *const registry = data_engine_registry();
    tb_data_diagnostics *const diagnostics = tb_data_diagnostics_create();
    tb_data_document *document = NULL;
    const char complete[] = "{\"format\":\"badger-project\",\"version\":1,\"id\":\"io.github.a.b\","
                            "\"name\":\"Game\",\"startup\":{\"scene\":\"/Game/a.scene.json\"}}";
    const char nameless[] = "{\"format\":\"badger-project\",\"version\":1,\"id\":\"io.github.a.b\","
                            "\"startup\":{\"scene\":\"/Game/a.scene.json\"}}";

    TB_TEST_EXPECT_UINT(data_load(registry, complete, TB_DATA_STAGE_RUN, &document, diagnostics),
                        ==, TB_DATA_OK);
    TB_TEST_EXPECT_UINT(tb_data_diagnostics_count(diagnostics), ==, 0);
    tb_data_document_destroy(document);

    TB_TEST_EXPECT_UINT(data_load(registry, complete, TB_DATA_STAGE_EXPORT, &document, diagnostics),
                        ==, TB_DATA_INVALID);
    data_print(diagnostics);
    TB_TEST_EXPECT_UINT(tb_data_diagnostics_errors(diagnostics), ==, 2);
    TB_TEST_EXPECT(data_find(diagnostics, TB_DATA_ERROR, "$.copyright",
                             "missing value required to export", NULL));
    TB_TEST_EXPECT(
        data_find(diagnostics, TB_DATA_ERROR, "$.icon", "missing value required to export", NULL));
    tb_data_diagnostics_clear(diagnostics);

    TB_TEST_EXPECT_UINT(data_load(registry, nameless, TB_DATA_STAGE_RUN, &document, diagnostics),
                        ==, TB_DATA_INVALID);
    TB_TEST_EXPECT(data_find(diagnostics, TB_DATA_ERROR, "$.name", "missing required value", NULL));
    tb_data_diagnostics_clear(diagnostics);
    TB_TEST_EXPECT_UINT(data_load(registry, nameless, TB_DATA_STAGE_EDIT, &document, diagnostics),
                        ==, TB_DATA_OK);
    TB_TEST_EXPECT(
        data_find(diagnostics, TB_DATA_WARNING, "$.name", "missing required value", NULL));
    TB_TEST_EXPECT(data_find(diagnostics, TB_DATA_WARNING, "$.icon",
                             "missing value required to export", NULL));
    /* Checked again, for export: the editor's document now fails. */
    tb_data_diagnostics_clear(diagnostics);
    TB_TEST_EXPECT_UINT(
        tb_data_check_document(document,
                               TB_TEMPORARY(tb_data_load_options, .stage = TB_DATA_STAGE_EXPORT),
                               diagnostics),
        ==, TB_DATA_INVALID);
    TB_TEST_EXPECT_UINT(tb_data_diagnostics_errors(diagnostics), ==, 3);
    tb_data_document_destroy(document);
    tb_data_diagnostics_destroy(diagnostics);
    tb_data_registry_destroy(registry);
}

typedef struct header_case
{
    const char *text;
    tb_data_result result;
    const char *reason;
    size_t line;
} header_case;

/* What stops a file before its values are looked at: text that is not
 * JSON, and a header that names no format this engine reads. */
TB_TEST(data_document, files_that_cannot_be_read_say_why)
{
    static const header_case cases[] = {
        {"{\"format\": \"test-doc\",\n \"version\": 1,,}", TB_DATA_MALFORMED, NULL, 2},
        {"[]", TB_DATA_INVALID, "expected an object", 1},
        {"{\"version\": 1}", TB_DATA_INVALID, "missing format", 1},
        {"{\"format\": 1, \"version\": 1}", TB_DATA_INVALID, "expected a string", 1},
        {"{\"format\": \"badger-nothing\", \"version\": 1}", TB_DATA_INVALID,
         "a format not registered", 1},
        {"{\"format\": \"test-doc\"}", TB_DATA_INVALID, "missing version", 1},
        {"{\"format\": \"test-doc\", \"version\": 0}", TB_DATA_INVALID,
         "expected a version, an integer from 1", 1},
        {"{\"format\": \"test-doc\", \"version\": 1.5}", TB_DATA_INVALID,
         "expected a version, an integer from 1", 1},
        {"{\"format\": \"test-doc\", \"version\": 2}", TB_DATA_INVALID,
         "a version newer than this engine reads", 1},
        {"", TB_DATA_MALFORMED, NULL, 1},
    };
    tb_data_registry *const registry = test_registry();
    tb_data_diagnostics *const diagnostics = tb_data_diagnostics_create();
    tb_data_diagnostic diagnostic = TB_ZERO;

    for (size_t index = 0; index < TB_TEST_COUNT_OF(cases); index++)
    {
        tb_data_document *document = NULL;
        TB_TEST_CONTEXT("text %s", cases[index].text);
        tb_data_diagnostics_clear(diagnostics);
        TB_TEST_EXPECT_UINT(
            data_load(registry, cases[index].text, TB_DATA_STAGE_RUN, &document, diagnostics), ==,
            cases[index].result);
        TB_TEST_EXPECT_POINTER(document, ==, NULL);
        TB_TEST_REQUIRE_UINT(tb_data_diagnostics_count(diagnostics), ==, 1);
        tb_data_diagnostics_at(diagnostics, 0, &diagnostic);
        TB_TEST_EXPECT_UINT(diagnostic.severity, ==, TB_DATA_ERROR);
        TB_TEST_EXPECT_UINT(diagnostic.line, ==, cases[index].line);
        if (cases[index].reason != NULL)
        {
            TB_TEST_EXPECT_STRING(diagnostic.reason, ==, cases[index].reason);
        }
    }
    /* A file of another format than the caller wants. */
    {
        tb_data_document *document = NULL;
        const char text[] = "{\"format\": \"test-doc\", \"version\": 1}";
        const tb_data_load_options options = {.format = "badger-scene"};
        tb_data_diagnostics_clear(diagnostics);
        TB_TEST_EXPECT_UINT(
            tb_data_load(registry, text, sizeof(text) - 1, &options, &document, diagnostics), ==,
            TB_DATA_INVALID);
        TB_TEST_EXPECT(
            data_find(diagnostics, TB_DATA_ERROR, "$.format", "not the format expected", NULL));
    }
    tb_data_diagnostics_destroy(diagnostics);
    tb_data_registry_destroy(registry);
}

/* A file of a great many errors keeps the first thousand, says the rest
 * were left out, and still counts them all. */
TB_TEST(data_document, diagnostics_stop_at_a_thousand)
{
    tb_data_registry *const registry = test_registry();
    tb_data_diagnostics *const diagnostics = tb_data_diagnostics_create();
    tb_data_document *document = NULL;
    tb_data_diagnostic last = TB_ZERO;
    const size_t faults = 1500;
    char *const text = (char *)tb_malloc(64 + faults * 2);
    size_t used = 0;

    const char head[] = "{\"format\":\"test-doc\",\"version\":1,\"name\":\"n\",\"tags\":[";
    memcpy(text, head, sizeof(head) - 1);
    used = sizeof(head) - 1;
    for (size_t index = 0; index < faults; index++)
    {
        text[used] = '1';
        text[used + 1] = index + 1 < faults ? ',' : ']';
        used += 2;
    }
    memcpy(text + used, "}", 2);
    TB_TEST_EXPECT_UINT(data_load(registry, text, TB_DATA_STAGE_RUN, &document, diagnostics), ==,
                        TB_DATA_INVALID);
    TB_TEST_EXPECT_UINT(tb_data_diagnostics_errors(diagnostics), ==, faults);
    TB_TEST_REQUIRE_UINT(tb_data_diagnostics_count(diagnostics), ==, TB_DATA_MOST_DIAGNOSTICS + 1);
    tb_data_diagnostics_at(diagnostics, TB_DATA_MOST_DIAGNOSTICS, &last);
    TB_TEST_EXPECT_STRING(last.reason, ==, "too many diagnostics; the rest are left out");
    tb_free(text);
    tb_data_diagnostics_destroy(diagnostics);
    tb_data_registry_destroy(registry);
}

/* A VFS of the test's own: it has the files it is given, and nothing else. */
typedef struct test_files
{
    const char *const *names;
    size_t count;
    const char *text; /* what every file holds */
} test_files;

static bool test_has(const test_files *files, const char *name, size_t length)
{
    for (size_t index = 0; index < files->count; index++)
    {
        if (tb_str_length(files->names[index]) == length &&
            memcmp(files->names[index], name, length) == 0)
        {
            return true;
        }
    }
    return false;
}

static tb_vfs_result test_open(void *state, const char *name, size_t length,
                               const tb_allocator *allocator, tb_stream *stream)
{
    const test_files *const files = (const test_files *)state;
    if (!test_has(files, name, length))
    {
        return TB_VFS_NOT_FOUND;
    }
    tb_stream_open_memory(files->text, tb_str_length(files->text), allocator, stream);
    return TB_VFS_OK;
}

static tb_vfs_result test_query(void *state, const char *name, size_t length, tb_vfs_info *info)
{
    const test_files *const files = (const test_files *)state;
    if (test_has(files, name, length))
    {
        *info = TB_LITERAL(tb_vfs_info){
            .kind = TB_VFS_FILE, .size = files->text != NULL ? tb_str_length(files->text) : 1};
        return TB_VFS_OK;
    }
    if (length == 0 || (length == 4 && memcmp(name, "Game", 4) == 0))
    {
        *info = TB_LITERAL(tb_vfs_info){.kind = TB_VFS_DIRECTORY};
        return TB_VFS_OK;
    }
    return TB_VFS_NOT_FOUND;
}

static tb_vfs_result test_list(void *state, const char *directory, size_t length,
                               tb_vfs_list_function *function, void *context)
{
    (void)state;
    (void)directory;
    (void)length;
    (void)function;
    (void)context;
    return TB_VFS_NOT_FOUND;
}

static void test_release(void *state)
{
    (void)state;
}

static const tb_vfs_source_functions test_source = {
    .open_file = test_open, .query = test_query, .list = test_list, .release = test_release};

/* With a VFS, every resource and scene a file names must be a file in it;
 * without one, only their form is checked. */
TB_TEST(data_document, references_name_files_of_the_vfs)
{
    static const char *const names[] = {"Game/ship.png", "Game/next.scene.json"};
    test_files files = {.names = names, .count = TB_TEST_COUNT_OF(names)};
    tb_vfs *const vfs = tb_vfs_create(NULL);
    tb_data_registry *const registry = data_engine_registry();
    tb_data_diagnostics *const diagnostics = tb_data_diagnostics_create();
    tb_data_document *document = NULL;
    const char text[] =
        "{\"format\":\"badger-scene\",\"version\":1,\"id\":\"s\",\"actors\":{"
        "\"a\":{\"components\":{\"sprite\":{\"sheet\":\"/Game/ship.png\"}}},"
        "\"b\":{\"components\":{\"sprite\":{\"sheet\":\"/Game/gone.png\"}}},"
        "\"c\":{\"components\":{\"spawner\":{\"scene\":\"/Game/next.scene.json\"}}},"
        "\"d\":{\"components\":{\"spawner\":{\"scene\":\"/Game/ship.png\"}}},"
        "\"e\":{\"components\":{\"mesh\":{\"mesh\":\"Game/relative.mesh\"}}},"
        "\"f\":{\"components\":{\"mesh\":{\"mesh\":\"/Game/../up.mesh\"}}},"
        "\"g\":{\"components\":{\"mesh\":{\"mesh\":\"/Game\\\\back.mesh\"}}},"
        "\"h\":{\"instance\":\"/Game\"}}}";
    tb_data_load_options options = {.vfs = vfs};

    TB_TEST_REQUIRE_UINT(
        tb_vfs_mount(vfs, "", 0,
                     TB_LITERAL(tb_vfs_source){.functions = &test_source, .state = &files}, 0),
        ==, TB_VFS_OK);
    TB_TEST_EXPECT_UINT(
        tb_data_load(registry, text, sizeof(text) - 1, &options, &document, diagnostics), ==,
        TB_DATA_INVALID);
    data_print(diagnostics);
    TB_TEST_EXPECT_UINT(tb_data_diagnostics_errors(diagnostics), ==, 6);
    TB_TEST_EXPECT(data_find(diagnostics, TB_DATA_ERROR, "$.actors.b.components.sprite.sheet",
                             "no such file", NULL));
    TB_TEST_EXPECT(data_find(diagnostics, TB_DATA_ERROR, "$.actors.d.components.spawner.scene",
                             "a scene's path ends in .scene.json", NULL));
    TB_TEST_EXPECT(data_find(diagnostics, TB_DATA_ERROR, "$.actors.e.components.mesh.mesh",
                             "expected a VFS path such as /Game/name", NULL));
    TB_TEST_EXPECT(data_find(diagnostics, TB_DATA_ERROR, "$.actors.f.components.mesh.mesh",
                             "expected a VFS path such as /Game/name", NULL));
    TB_TEST_EXPECT(data_find(diagnostics, TB_DATA_ERROR, "$.actors.g.components.mesh.mesh",
                             "expected a VFS path such as /Game/name", NULL));
    TB_TEST_EXPECT(data_find(diagnostics, TB_DATA_ERROR, "$.actors.h.instance",
                             "a scene's path ends in .scene.json", NULL));
    /* Without the VFS, the missing file is not known to be missing. */
    tb_data_diagnostics_clear(diagnostics);
    options.vfs = NULL;
    TB_TEST_EXPECT_UINT(
        tb_data_load(registry, text, sizeof(text) - 1, &options, &document, diagnostics), ==,
        TB_DATA_INVALID);
    TB_TEST_EXPECT_UINT(tb_data_diagnostics_errors(diagnostics), ==, 5);
    tb_data_diagnostics_destroy(diagnostics);
    tb_data_registry_destroy(registry);
    tb_vfs_destroy(vfs);
}

/* A file read through a VFS is named by its path in the diagnostics; one
 * the VFS does not have is NOT_FOUND. */
TB_TEST(data_document, files_are_read_through_a_vfs)
{
    static const char *const names[] = {"Game/a.scene.json"};
    test_files files = {.names = names,
                        .count = 1,
                        .text = "{\"format\":\"badger-scene\",\"version\":1,\"id\":\"\"}"};
    tb_vfs *const vfs = tb_vfs_create(NULL);
    tb_data_registry *const registry = data_engine_registry();
    tb_data_diagnostics *const diagnostics = tb_data_diagnostics_create();
    tb_data_document *document = NULL;
    tb_data_diagnostic found = TB_ZERO;

    TB_TEST_REQUIRE_UINT(
        tb_vfs_mount(vfs, "", 0,
                     TB_LITERAL(tb_vfs_source){.functions = &test_source, .state = &files}, 0),
        ==, TB_VFS_OK);
    TB_TEST_EXPECT_UINT(
        tb_data_load_file(registry, vfs, "Game/a.scene.json", NULL, &document, diagnostics), ==,
        TB_DATA_INVALID);
    TB_TEST_REQUIRE(
        data_find(diagnostics, TB_DATA_ERROR, "$.id", "missing required value", &found));
    TB_TEST_EXPECT_STRING(found.file, ==, "Game/a.scene.json");
    TB_TEST_EXPECT_UINT(
        tb_data_load_file(registry, vfs, "Game/b.scene.json", NULL, &document, diagnostics), ==,
        TB_DATA_NOT_FOUND);
    TB_TEST_EXPECT_POINTER(document, ==, NULL);
    files.text = "{\"format\":\"badger-scene\",\"version\":1,\"id\":\"a\"}";
    TB_TEST_EXPECT_UINT(
        tb_data_load_file(registry, vfs, "Game/a.scene.json",
                          TB_TEMPORARY(tb_data_load_options, .format = "badger-scene"), &document,
                          diagnostics),
        ==, TB_DATA_OK);
    tb_data_document_destroy(document);
    tb_data_diagnostics_destroy(diagnostics);
    tb_data_registry_destroy(registry);
    tb_vfs_destroy(vfs);
}
