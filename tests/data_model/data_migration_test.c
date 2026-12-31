/* Migrations: a file of an older version is brought forward one version at
 * a time, by the chain of migrations its format registered, then checked as
 * a file of the current version; a gap in the chain, and a migration that
 * fails, stop the load and say why. */
#include "badger/data.h"
#include "badger/memory.h"
#include "badger/str.h"
#include "badger/test.h"
#include "data_fixture.h"

#include <string.h>

/* Version 1 names it "caption"; version 2 "title". */
static void rename_caption(tb_data_check *check, tb_data_node *root, void *context)
{
    size_t *const calls = (size_t *)context;
    (void)check;
    (*calls)++;
    (void)tb_data_rename(root, "caption", "title");
}

/* Version 2 has "w" and "h" at the top; version 3 under "size". */
static void move_size(tb_data_check *check, tb_data_node *root, void *context)
{
    size_t *const calls = (size_t *)context;
    tb_data_node *const size = tb_data_put(root, "size");
    static const char *const keys[] = {"w", "h"};

    (*calls) += 10;
    tb_data_set_object(size);
    for (size_t index = 0; index < TB_TEST_COUNT_OF(keys); index++)
    {
        tb_data_node *const value = tb_data_get(root, keys[index]);
        if (value == NULL)
        {
            continue;
        }
        if (tb_data_node_shape(value) != TB_DATA_NUMBER)
        {
            tb_data_check_error(check, value, "a size that is not a number", keys[index]);
            continue;
        }
        tb_data_move(value, tb_data_put(size, keys[index]));
        (void)tb_data_remove(root, keys[index]);
    }
}

static tb_data_registry *versioned_registry(size_t *calls, bool with_second)
{
    tb_data_registry *const registry = tb_data_registry_create(NULL);
    tb_data_type *size = NULL;
    tb_data_type *root = NULL;

    TB_TEST_REQUIRE_UINT(
        tb_data_define_type(registry, TB_TEMPORARY(tb_data_type_info, .name = "size"), &size), ==,
        TB_DATA_OK);
    TB_TEST_REQUIRE_UINT(tb_data_add_field(size, TB_TEMPORARY(tb_data_field_info, .name = "w",
                                                              .kind = TB_DATA_KIND_INT)),
                         ==, TB_DATA_OK);
    TB_TEST_REQUIRE_UINT(tb_data_add_field(size, TB_TEMPORARY(tb_data_field_info, .name = "h",
                                                              .kind = TB_DATA_KIND_INT)),
                         ==, TB_DATA_OK);
    TB_TEST_REQUIRE_UINT(
        tb_data_define_type(registry, TB_TEMPORARY(tb_data_type_info, .name = "root"), &root), ==,
        TB_DATA_OK);
    TB_TEST_REQUIRE_UINT(tb_data_add_field(root, TB_TEMPORARY(tb_data_field_info, .name = "title",
                                                              .kind = TB_DATA_KIND_STRING)),
                         ==, TB_DATA_OK);
    TB_TEST_REQUIRE_UINT(
        tb_data_add_field(root, TB_TEMPORARY(tb_data_field_info, .name = "size",
                                             .kind = TB_DATA_KIND_STRUCT, .type = "size")),
        ==, TB_DATA_OK);
    TB_TEST_REQUIRE_UINT(
        tb_data_define_format(registry, TB_TEMPORARY(tb_data_format_info, .name = "test-versions",
                                                     .version = 3, .root_type = "root")),
        ==, TB_DATA_OK);
    TB_TEST_REQUIRE_UINT(tb_data_add_migration(registry, "test-versions", 1, rename_caption, calls),
                         ==, TB_DATA_OK);
    if (with_second)
    {
        TB_TEST_REQUIRE_UINT(tb_data_add_migration(registry, "test-versions", 2, move_size, calls),
                             ==, TB_DATA_OK);
    }
    return registry;
}

static const char current[] = "{\n"
                              "  \"format\": \"test-versions\",\n"
                              "  \"version\": 3,\n"
                              "  \"title\": \"Burrow\",\n"
                              "  \"size\": {\n"
                              "    \"w\": 2,\n"
                              "    \"h\": 3\n"
                              "  }\n"
                              "}\n";

/* Each migration runs once, in order, and the file is written as version 3. */
TB_TEST(data_migration, an_old_file_is_migrated_through_every_version)
{
    size_t calls = 0;
    tb_data_registry *const registry = versioned_registry(&calls, true);
    tb_data_diagnostics *const diagnostics = tb_data_diagnostics_create();
    tb_data_document *document = NULL;
    char *written = NULL;

    TB_TEST_REQUIRE_UINT(data_load(registry,
                                   "{\"format\":\"test-versions\",\"version\":1,"
                                   "\"caption\":\"Burrow\",\"w\":2,\"h\":3}",
                                   TB_DATA_STAGE_RUN, &document, diagnostics),
                         ==, TB_DATA_OK);
    TB_TEST_EXPECT_UINT(calls, ==, 11);
    TB_TEST_EXPECT_INT(tb_data_document_file_version(document), ==, 1);
    written = data_save(document);
    TB_TEST_EXPECT_STRING(written, ==, current);
    tb_free(written);
    tb_data_document_destroy(document);

    /* From the middle of the chain, only what is left runs. */
    calls = 0;
    TB_TEST_REQUIRE_UINT(data_load(registry,
                                   "{\"format\":\"test-versions\",\"version\":2,"
                                   "\"title\":\"Burrow\",\"w\":2,\"h\":3}",
                                   TB_DATA_STAGE_RUN, &document, diagnostics),
                         ==, TB_DATA_OK);
    TB_TEST_EXPECT_UINT(calls, ==, 10);
    written = data_save(document);
    TB_TEST_EXPECT_STRING(written, ==, current);
    tb_free(written);
    tb_data_document_destroy(document);

    /* A file of the current version runs none. */
    calls = 0;
    TB_TEST_REQUIRE_UINT(data_load(registry, current, TB_DATA_STAGE_RUN, &document, diagnostics),
                         ==, TB_DATA_OK);
    TB_TEST_EXPECT_UINT(calls, ==, 0);
    TB_TEST_EXPECT_INT(tb_data_document_file_version(document), ==, 3);
    tb_data_document_destroy(document);
    TB_TEST_EXPECT_UINT(tb_data_diagnostics_count(diagnostics), ==, 0);
    tb_data_diagnostics_destroy(diagnostics);
    tb_data_registry_destroy(registry);
}

TB_TEST(data_migration, a_gap_in_the_chain_stops_the_load)
{
    size_t calls = 0;
    tb_data_registry *const registry = versioned_registry(&calls, false);
    tb_data_diagnostics *const diagnostics = tb_data_diagnostics_create();
    tb_data_document *document = NULL;

    TB_TEST_EXPECT_UINT(data_load(registry,
                                  "{\"format\":\"test-versions\",\"version\":1,\"caption\":\"x\"}",
                                  TB_DATA_STAGE_RUN, &document, diagnostics),
                        ==, TB_DATA_INVALID);
    TB_TEST_EXPECT_POINTER(document, ==, NULL);
    TB_TEST_EXPECT_UINT(calls, ==, 1);
    TB_TEST_EXPECT(
        data_find(diagnostics, TB_DATA_ERROR, "$", "no migration from the file's version", NULL));
    tb_data_diagnostics_destroy(diagnostics);
    tb_data_registry_destroy(registry);
}

TB_TEST(data_migration, a_migration_that_fails_stops_the_load_and_says_where)
{
    size_t calls = 0;
    tb_data_registry *const registry = versioned_registry(&calls, true);
    tb_data_diagnostics *const diagnostics = tb_data_diagnostics_create();
    tb_data_document *document = NULL;
    tb_data_diagnostic found = TB_ZERO;

    TB_TEST_EXPECT_UINT(data_load(registry,
                                  "{\"format\":\"test-versions\",\"version\":2,\n"
                                  "\"w\":\"wide\",\"h\":\"tall\"}",
                                  TB_DATA_STAGE_RUN, &document, diagnostics),
                        ==, TB_DATA_INVALID);
    TB_TEST_EXPECT_POINTER(document, ==, NULL);
    TB_TEST_EXPECT_UINT(tb_data_diagnostics_errors(diagnostics), ==, 2);
    TB_TEST_REQUIRE(
        data_find(diagnostics, TB_DATA_ERROR, "$.h", "a size that is not a number", &found));
    TB_TEST_EXPECT_UINT(found.line, ==, 2);
    TB_TEST_EXPECT_UINT(found.column, ==, 16);
    TB_TEST_EXPECT_STRING(found.detail, ==, "h");
    tb_data_diagnostics_destroy(diagnostics);
    tb_data_registry_destroy(registry);
}
