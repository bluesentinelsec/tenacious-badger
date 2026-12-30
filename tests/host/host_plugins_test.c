/* The scenes a host runs, with no window: the program's entries, then its
 * native plugins as entries of the Plugins row after its categories; and
 * each plugin refused, with a reason that names it, when it was built for
 * another ABI, lacks a required field, has a name that is no word, or
 * shares a name with another scene. */
#include "host/host_plugins.h"

#include "badger/fmt.h"

#include "badger/test.h"

static const tb_host_scene plugins_test_scene = {0};

static const tb_host_entry plugins_test_entries[] = {
    {.name = "shapes", .title = "Shapes", .category = "Rendering", .scene = &plugins_test_scene},
    {.name = "tone", .title = "Tone", .category = "Audio", .scene = &plugins_test_scene},
};

static const char *const plugins_test_categories[] = {"Rendering", "Audio"};

static const tb_host_plugin plugins_test_repl = {.abi = TB_ABI_VERSION,
                                                 .name = "repl",
                                                 .title = "Ruby REPL",
                                                 .version = "0.1.0",
                                                 .description = "Ruby as it is typed.",
                                                 .scene = &plugins_test_scene};

static const tb_host_plugin plugins_test_painter = {.abi = TB_ABI_VERSION,
                                                    .name = "painter",
                                                    .title = "Painter",
                                                    .version = "1.2.0",
                                                    .reads = "PNG images",
                                                    .writes = "PNG images",
                                                    .scene = &plugins_test_scene};

static tb_host_program plugins_test_program(const tb_host_plugin *const *plugins, size_t count)
{
    return TB_LITERAL(tb_host_program){.name = "badger",
                                       .entries = plugins_test_entries,
                                       .entry_count = TB_TEST_COUNT_OF(plugins_test_entries),
                                       .categories = plugins_test_categories,
                                       .category_count = TB_TEST_COUNT_OF(plugins_test_categories),
                                       .content_directory = "Demo",
                                       .plugins = plugins,
                                       .plugin_count = count};
}

/* The plugins follow the entries, in the program's order, each in the
 * Plugins row, which follows the program's categories, and each a tool,
 * which the host does not pause when the window loses focus; a plugin with
 * no description is shown with an empty one. */
TB_TEST(host_plugins, plugins_follow_the_entries_in_a_row_of_their_own)
{
    const tb_host_plugin *const plugins[] = {&plugins_test_repl, &plugins_test_painter};
    const tb_host_program program = plugins_test_program(plugins, 2);
    tb_host_catalog catalog = {0};
    char error[TB_HOST_CATALOG_ERROR_CAPACITY] = {0};

    TB_TEST_REQUIRE(tb_host_catalog_build(&program, &catalog, error));
    TB_TEST_EXPECT_STRING(error, ==, "");
    TB_TEST_REQUIRE_UINT(catalog.entry_count, ==, 4);
    TB_TEST_EXPECT_STRING(catalog.entries[0].name, ==, "shapes");
    TB_TEST_EXPECT_STRING(catalog.entries[1].name, ==, "tone");
    TB_TEST_EXPECT_STRING(catalog.entries[2].name, ==, "repl");
    TB_TEST_EXPECT_STRING(catalog.entries[2].title, ==, "Ruby REPL");
    TB_TEST_EXPECT_STRING(catalog.entries[2].category, ==, TB_HOST_PLUGIN_CATEGORY);
    TB_TEST_EXPECT_STRING(catalog.entries[2].description, ==, "Ruby as it is typed.");
    TB_TEST_EXPECT_POINTER(catalog.entries[2].scene, ==, &plugins_test_scene);
    TB_TEST_EXPECT(catalog.entries[2].tool);
    TB_TEST_EXPECT(!catalog.entries[0].tool);
    TB_TEST_EXPECT_STRING(catalog.entries[3].name, ==, "painter");
    TB_TEST_EXPECT_STRING(catalog.entries[3].description, ==, "");
    TB_TEST_REQUIRE_UINT(catalog.category_count, ==, 3);
    TB_TEST_EXPECT_STRING(catalog.categories[0], ==, "Rendering");
    TB_TEST_EXPECT_STRING(catalog.categories[1], ==, "Audio");
    TB_TEST_EXPECT_STRING(catalog.categories[2], ==, "Plugins");
    TB_TEST_EXPECT_POINTER(tb_host_plugin_find(&program, "painter"), ==, &plugins_test_painter);
    TB_TEST_EXPECT_POINTER(tb_host_plugin_find(&program, "shapes"), ==, NULL);
    tb_host_catalog_release(&catalog);
    TB_TEST_EXPECT_POINTER(catalog.entries, ==, NULL);
    TB_TEST_EXPECT_UINT(catalog.entry_count, ==, 0);
}

/* A program with no plugins has no Plugins row: its categories are its
 * own, so that a host of demos alone looks as it did. */
TB_TEST(host_plugins, no_plugins_add_no_row)
{
    const tb_host_program program = plugins_test_program(NULL, 0);
    tb_host_catalog catalog = {0};
    char error[TB_HOST_CATALOG_ERROR_CAPACITY] = {0};

    TB_TEST_REQUIRE(tb_host_catalog_build(&program, &catalog, error));
    TB_TEST_EXPECT_UINT(catalog.entry_count, ==, 2);
    TB_TEST_EXPECT_UINT(catalog.category_count, ==, 2);
    TB_TEST_EXPECT_POINTER(tb_host_plugin_find(&program, "repl"), ==, NULL);
    tb_host_catalog_release(&catalog);
}

/* Builds the catalog with one plugin, which must be refused, and checks
 * the reason. */
static void expect_refused(const tb_host_plugin *plugin, const char *reason)
{
    const tb_host_plugin *const plugins[] = {&plugins_test_repl, plugin};
    const tb_host_program program = plugins_test_program(plugins, 2);
    tb_host_catalog catalog = {0};
    char error[TB_HOST_CATALOG_ERROR_CAPACITY] = {0};

    TB_TEST_EXPECT(!tb_host_catalog_build(&program, &catalog, error));
    TB_TEST_EXPECT_STRING(error, ==, reason);
    TB_TEST_EXPECT_POINTER(catalog.entries, ==, NULL);
    TB_TEST_EXPECT_UINT(catalog.entry_count, ==, 0);
    TB_TEST_EXPECT_UINT(catalog.category_count, ==, 0);
}

/* A mismatch is refused, never run: a plugin built for another ABI names
 * itself, both versions, and what to do. */
TB_TEST(host_plugins, a_plugin_of_another_abi_is_refused)
{
    tb_host_plugin old = plugins_test_painter;
    old.abi = TB_ABI_VERSION + 1u;
    char reason[TB_HOST_CATALOG_ERROR_CAPACITY] = {0};
    (void)tb_fmt_buffer(reason, sizeof(reason),
                        "the plugin painter was built for ABI %u, and this runtime is ABI %u; "
                        "build it again with this runtime",
                        (unsigned)(TB_ABI_VERSION + 1u), (unsigned)TB_ABI_VERSION);
    expect_refused(&old, reason);
}

/* A plugin lacking what the host needs says which field it lacks. */
TB_TEST(host_plugins, a_plugin_missing_a_field_is_refused)
{
    tb_host_plugin plugin = plugins_test_painter;
    plugin.title = NULL;
    expect_refused(&plugin, "the plugin painter has no title");
    plugin = plugins_test_painter;
    plugin.version = NULL;
    expect_refused(&plugin, "the plugin painter has no version");
    plugin = plugins_test_painter;
    plugin.scene = NULL;
    expect_refused(&plugin, "the plugin painter has no scene");
}

/* A name is a lower-case word, as a demo's is, since the command line and
 * the cards name it. */
TB_TEST(host_plugins, a_name_that_is_no_word_is_refused)
{
    tb_host_plugin plugin = plugins_test_painter;
    plugin.name = "Painter";
    expect_refused(&plugin, "a plugin's name must be a lower-case word: 'Painter'");
    plugin.name = "paint-er";
    expect_refused(&plugin, "a plugin's name must be a lower-case word: 'paint-er'");
    plugin.name = NULL;
    expect_refused(&plugin, "a plugin's name must be a lower-case word: ''");
}

/* --demo and --plugin find one scene by its name: a plugin's is its own. */
TB_TEST(host_plugins, a_name_two_scenes_share_is_refused)
{
    tb_host_plugin plugin = plugins_test_painter;
    plugin.name = "shapes";
    expect_refused(&plugin, "two scenes are named shapes: a plugin's name must be its own");
    expect_refused(&plugins_test_repl,
                   "two scenes are named repl: a plugin's name must be its own");
}
