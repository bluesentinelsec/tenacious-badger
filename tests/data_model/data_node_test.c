/* Nodes: reading a document's values, changing them as an editor or a
 * migration does, their JSON paths, and what the check says each one is. */
#include "badger/data.h"
#include "badger/memory.h"
#include "badger/str.h"
#include "badger/test.h"
#include "data_fixture.h"

#include <math.h>
#include <string.h>

static const char scene_text[] =
    "{\"format\":\"badger-scene\",\"version\":1,\"id\":\"s\",\"actors\":{"
    "\"ship\":{\"components\":{\"light#rim\":{\"intensity\":2.5},\"transform\":{"
    "\"position\":[1,2,3]}},\"children\":{\"gun\":{\"order\":4}}}}}";

TB_TEST(data_node, values_are_read_by_key_path_and_position)
{
    tb_data_registry *const registry = data_engine_registry();
    tb_data_document *document = NULL;
    tb_data_node *root = NULL;
    const tb_data_node *light = NULL;
    double position[3] = {0.0, 0.0, 0.0};
    tb_data_field_info field = {0};
    tb_data_type_info type = {0};
    char path[128] = {0};

    TB_TEST_REQUIRE_UINT(data_load(registry, scene_text, TB_DATA_STAGE_RUN, &document, NULL), ==,
                         TB_DATA_OK);
    root = tb_data_root(document);
    TB_TEST_EXPECT_UINT(tb_data_node_shape(root), ==, TB_DATA_OBJECT);
    TB_TEST_EXPECT_STRING(tb_data_string(tb_data_get(root, "id"), NULL), ==, "s");
    light = tb_data_find(root, "actors.ship.components.light#rim");
    TB_TEST_REQUIRE_POINTER(light, !=, NULL);
    TB_TEST_EXPECT_FLOAT(tb_data_float(tb_data_get(light, "intensity")), ==, 2.5);
    TB_TEST_EXPECT_STRING(tb_data_string(tb_data_get(light, "type"), NULL), ==, "point");
    TB_TEST_EXPECT(tb_data_node_defaulted(tb_data_get(light, "type")));
    TB_TEST_EXPECT(!tb_data_node_defaulted(tb_data_get(light, "intensity")));
    TB_TEST_REQUIRE(tb_data_floats(tb_data_find(root, "actors.ship.components.transform.position"),
                                   position, 3));
    TB_TEST_EXPECT_FLOAT(position[2], ==, 3.0);
    TB_TEST_EXPECT(!tb_data_floats(tb_data_find(root, "actors.ship.components.transform.position"),
                                   position, 2));
    TB_TEST_EXPECT_INT(tb_data_int(tb_data_find(root, "actors.ship.children.gun.order")), ==, 4);
    TB_TEST_EXPECT_FLOAT(tb_data_float(tb_data_find(root, "world.gravity.1")), ==, -9.81);
    TB_TEST_EXPECT_POINTER(tb_data_find(root, "world.gravity.3"), ==, NULL);
    TB_TEST_EXPECT_POINTER(tb_data_find(root, "world.gravity.x"), ==, NULL);
    TB_TEST_EXPECT_POINTER(tb_data_find(root, "actors.nobody"), ==, NULL);
    TB_TEST_EXPECT_POINTER(tb_data_find(root, ""), ==, root);

    /* What describes each value. */
    TB_TEST_REQUIRE(tb_data_node_field(tb_data_get(light, "intensity"), &field));
    TB_TEST_EXPECT_STRING(field.name, ==, "intensity");
    TB_TEST_EXPECT_UINT(field.kind, ==, TB_DATA_KIND_FLOAT);
    TB_TEST_REQUIRE_POINTER(tb_data_node_type(light), !=, NULL);
    tb_data_type_describe(tb_data_node_type(light), &type);
    TB_TEST_EXPECT_STRING(type.name, ==, "light");
    TB_TEST_EXPECT(!tb_data_node_field(root, NULL));

    /* Paths: dots for plain keys, brackets for others, indexes for arrays. */
    TB_TEST_EXPECT_UINT(tb_data_node_path(light, path, sizeof(path)), ==,
                        tb_str_length("$.actors.ship.components[\"light#rim\"]"));
    TB_TEST_EXPECT_STRING(path, ==, "$.actors.ship.components[\"light#rim\"]");
    (void)tb_data_node_path(tb_data_find(root, "world.gravity.1"), path, sizeof(path));
    TB_TEST_EXPECT_STRING(path, ==, "$.world.gravity[1]");
    (void)tb_data_node_path(root, path, sizeof(path));
    TB_TEST_EXPECT_STRING(path, ==, "$");
    /* Cut short, and still ended. */
    TB_TEST_EXPECT_UINT(tb_data_node_path(light, path, 8), ==,
                        tb_str_length("$.actors.ship.components[\"light#rim\"]"));
    TB_TEST_EXPECT_STRING(path, ==, "$.actor");

    /* Values of other shapes read as nothing. */
    TB_TEST_EXPECT(!tb_data_bool(light));
    TB_TEST_EXPECT_INT(tb_data_int(light), ==, 0);
    TB_TEST_EXPECT_FLOAT(tb_data_float(light), ==, 0.0);
    TB_TEST_EXPECT_STRING(tb_data_string(light, NULL), ==, "");
    TB_TEST_EXPECT_UINT(tb_data_count(tb_data_get(light, "intensity")), ==, 0);
    TB_TEST_EXPECT_POINTER(tb_data_get(tb_data_get(light, "intensity"), "x"), ==, NULL);
    tb_data_document_destroy(document);
    tb_data_registry_destroy(registry);
}

/* An editor's changes: set, add, rename and remove; a check fills in what
 * was removed, and the file written has them all. */
TB_TEST(data_node, edits_are_checked_and_written)
{
    tb_data_registry *const registry = data_engine_registry();
    tb_data_diagnostics *const diagnostics = tb_data_diagnostics_create();
    tb_data_document *document = NULL;
    tb_data_node *root = NULL;
    tb_data_node *actors = NULL;
    tb_data_node *probe = NULL;
    tb_data_node *components = NULL;
    const double tint[4] = {1.0, 0.25, 0.5, 1.0};
    char *written = NULL;
    tb_data_document *again = NULL;

    TB_TEST_REQUIRE_UINT(tb_data_document_create(registry, "badger-scene", &document), ==,
                         TB_DATA_OK);
    root = tb_data_root(document);
    tb_data_set_string(tb_data_get(root, "id"), "made1", 5);
    actors = tb_data_get(root, "actors");
    probe = tb_data_put(actors, "probe");
    tb_data_set_object(probe);
    components = tb_data_put(probe, "components");
    tb_data_set_object(components);
    tb_data_set_object(tb_data_put(components, "light"));
    tb_data_set_floats(tb_data_put(tb_data_get(components, "light"), "color"), tint, 4);
    tb_data_set_bool(tb_data_put(probe, "enabled"), false);
    tb_data_set_int(tb_data_put(probe, "order"), 7);
    tb_data_set_array(tb_data_put(probe, "tags"));
    tb_data_set_string(tb_data_append(tb_data_get(probe, "tags")), "lamp", 4);
    tb_data_set_string(tb_data_append(tb_data_get(probe, "tags")), "spare", 5);
    tb_data_remove_at(tb_data_get(probe, "tags"), 1);
    TB_TEST_REQUIRE_UINT(tb_data_check_document(document, NULL, diagnostics), ==, TB_DATA_OK);
    TB_TEST_EXPECT_UINT(tb_data_diagnostics_count(diagnostics), ==, 0);
    TB_TEST_EXPECT(tb_data_node_defaulted(tb_data_get(probe, "children")));
    TB_TEST_EXPECT_FLOAT(tb_data_float(tb_data_find(probe, "components.light.intensity")), ==, 1.0);

    /* Removed, then filled in again by the check. */
    TB_TEST_EXPECT(tb_data_remove(root, "environment"));
    TB_TEST_EXPECT(!tb_data_remove(root, "environment"));
    TB_TEST_EXPECT_POINTER(tb_data_get(root, "environment"), ==, NULL);
    TB_TEST_REQUIRE_UINT(tb_data_check_document(document, NULL, diagnostics), ==, TB_DATA_OK);
    TB_TEST_EXPECT_POINTER(tb_data_get(root, "environment"), !=, NULL);

    /* Renamed: the old key is gone, the value kept; a taken name is refused. */
    TB_TEST_EXPECT(tb_data_rename(actors, "probe", "lamp"));
    TB_TEST_EXPECT(!tb_data_rename(actors, "probe", "other"));
    TB_TEST_EXPECT(!tb_data_rename(root, "id", "name"));
    TB_TEST_EXPECT_STRING(tb_data_key_at(actors, 0), ==, "lamp");

    written = data_save(document);
    TB_TEST_EXPECT(data_contains(written, "\"lamp\": {"));
    TB_TEST_EXPECT(data_contains(written, "\"enabled\": false"));
    TB_TEST_EXPECT(data_contains(written, "0.25"));
    TB_TEST_EXPECT(!data_contains(written, "\"spare\""));
    TB_TEST_REQUIRE_UINT(data_load(registry, written, TB_DATA_STAGE_RUN, &again, diagnostics), ==,
                         TB_DATA_OK);
    TB_TEST_EXPECT_INT(tb_data_int(tb_data_find(tb_data_root(again), "actors.lamp.order")), ==, 7);
    tb_data_document_destroy(again);
    tb_free(written);
    tb_data_document_destroy(document);
    tb_data_diagnostics_destroy(diagnostics);
    tb_data_registry_destroy(registry);
}

/* What a caller sets that a file cannot hold is refused when it is written. */
TB_TEST(data_node, values_json_cannot_hold_fail_to_write)
{
    tb_data_registry *const registry = data_engine_registry();
    tb_data_document *document = NULL;
    tb_stream sink = {0};

    TB_TEST_REQUIRE_UINT(tb_data_document_create(registry, "badger-scene", &document), ==,
                         TB_DATA_OK);
    tb_data_set_float(tb_data_find(tb_data_root(document), "environment.exposure"), (double)NAN);
    tb_stream_open_buffer(NULL, &sink);
    TB_TEST_EXPECT_UINT(tb_data_save(document, &sink), ==, TB_DATA_INVALID);
    (void)tb_stream_close(&sink);
    tb_data_set_float(tb_data_find(tb_data_root(document), "environment.exposure"), 0.5);
    tb_data_set_string(tb_data_get(tb_data_root(document), "name"), "\xff", 1);
    tb_stream_open_buffer(NULL, &sink);
    TB_TEST_EXPECT_UINT(tb_data_save(document, &sink), ==, TB_DATA_INVALID);
    (void)tb_stream_close(&sink);
    tb_data_document_destroy(document);
    tb_data_registry_destroy(registry);
}

/* Numbers set by a caller: whole ones read as integers too, and reading
 * past an integer's range gives its nearest end. */
TB_TEST(data_node, numbers_read_as_integers_and_doubles)
{
    tb_data_registry *const registry = data_engine_registry();
    tb_data_document *document = NULL;
    tb_data_node *value = NULL;

    TB_TEST_REQUIRE_UINT(tb_data_document_create(registry, "badger-scene", &document), ==,
                         TB_DATA_OK);
    value = tb_data_get(tb_data_root(document), "name");
    tb_data_set_float(value, 42.0);
    TB_TEST_EXPECT_INT(tb_data_int(value), ==, 42);
    tb_data_set_float(value, -2.75);
    TB_TEST_EXPECT_INT(tb_data_int(value), ==, -2);
    tb_data_set_float(value, 1e300);
    TB_TEST_EXPECT_INT(tb_data_int(value), ==, INT64_MAX);
    tb_data_set_float(value, -1e300);
    TB_TEST_EXPECT_INT(tb_data_int(value), ==, INT64_MIN);
    tb_data_set_float(value, (double)NAN);
    TB_TEST_EXPECT_INT(tb_data_int(value), ==, 0);
    tb_data_set_int(value, INT64_MIN);
    TB_TEST_EXPECT_INT(tb_data_int(value), ==, INT64_MIN);
    tb_data_set_bool(value, true);
    TB_TEST_EXPECT(tb_data_bool(value));
    tb_data_set_null(value);
    TB_TEST_EXPECT_UINT(tb_data_node_shape(value), ==, TB_DATA_NULL);
    tb_data_document_destroy(document);
    tb_data_registry_destroy(registry);
}
