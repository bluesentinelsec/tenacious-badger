/* Dependencies (decision 0036), over a source in memory: versions from tags,
 * module paths split, the manifest's keys read, migrated and changed, the
 * checksum of a tree, every rule of minimal version selection, the lock's
 * round trip and order, and a project resolved, locked, moved and refused.
 * Nothing here touches the network or the real BADGER_HOME. */
#include "badger/dependencies.h"
#include "badger/environment.h"

#include "badger/file.h"
#include "badger/fmt.h"
#include "badger/fs.h"
#include "badger/memory.h"
#include "badger/str.h"

#include "badger/test.h"

#include <string.h>

#define TEST_PATH_CAPACITY 4096

/* -------------------------------------------------------------------------
 * Helpers.
 * ------------------------------------------------------------------------- */

static void remove_tree(const char *path)
{
    tb_directory directory = {0};
    char name[TEST_PATH_CAPACITY] = {0};
    size_t required = 0;
    tb_fs_info info = TB_ZERO;
    const tb_path_view view = tb_path_from_string(path);

    if (tb_fs_query(view, &info) != TB_FS_OK)
    {
        return;
    }
    if (info.kind == TB_FS_DIRECTORY && tb_directory_open(view, &directory) == TB_FS_OK)
    {
        while (tb_directory_next(&directory, name, sizeof(name), &required) == TB_FS_OK)
        {
            char child[TEST_PATH_CAPACITY] = {0};
            (void)tb_fmt_buffer(child, sizeof(child), "%s/%s", path, name);
            remove_tree(child);
        }
        (void)tb_directory_close(&directory);
    }
    if (info.kind == TB_FS_REGULAR)
    {
        (void)tb_fs_set_read_only(view, false);
    }
    (void)tb_fs_remove(view);
}

static void make_temporary(char *path, size_t capacity)
{
    TB_TEST_REQUIRE_UINT(tb_fs_temp_directory(TB_LITERAL(tb_path_view){NULL, 0}, path, capacity),
                         ==, TB_FS_OK);
}

static void write_text(const char *directory, const char *name, const char *text)
{
    char path[TEST_PATH_CAPACITY] = {0};
    (void)tb_fmt_buffer(path, sizeof(path), "%s/%s", directory, name);
    TB_TEST_REQUIRE_UINT(tb_fs_write_file(tb_path_from_string(path), text, tb_str_length(text)), ==,
                         TB_FS_OK);
}

/* Reads a whole file into `buffer`; false when it is not there. */
static bool read_text(const char *directory, const char *name, char *buffer, size_t capacity)
{
    char path[TEST_PATH_CAPACITY] = {0};
    tb_fs_buffer read = {0};

    (void)tb_fmt_buffer(path, sizeof(path), "%s/%s", directory, name);
    if (tb_fs_read_file(tb_path_from_string(path), NULL, capacity - 1u, &read) != TB_FS_OK)
    {
        return false;
    }
    memcpy(buffer, read.data, read.length);
    buffer[read.length] = '\0';
    tb_fs_buffer_free(&read);
    return true;
}

/* The `index`th error of a list, warnings passed over. */
static void error_at(const tb_data_diagnostics *diagnostics, size_t index,
                     tb_data_diagnostic *diagnostic)
{
    size_t seen = 0;
    for (size_t at = 0; at < tb_data_diagnostics_count(diagnostics); at++)
    {
        tb_data_diagnostics_at(diagnostics, at, diagnostic);
        if (diagnostic->severity != TB_DATA_ERROR)
        {
            continue;
        }
        if (seen == index)
        {
            return;
        }
        seen++;
    }
    TB_TEST_FAIL("there is no error %zu", index);
}

static tb_data_registry *make_registry(void)
{
    tb_data_registry *const registry = tb_data_registry_create(NULL);
    TB_TEST_REQUIRE_UINT(tb_data_register_engine(registry), ==, TB_DATA_OK);
    return registry;
}

/* A library's manifest: its module, then whatever keys `rest` adds. */
static char *library_manifest(const char *module, const char *rest)
{
    return tb_fmt_string(
        NULL,
        "{\"format\": \"badger-project\", \"version\": 3, \"type\": \"library\", "
        "\"name\": \"Kit\", \"id\": \"io.github.test.kit\", \"module\": \"%s\"%s%s}",
        module, rest[0] != '\0' ? ", " : "", rest);
}

/* -------------------------------------------------------------------------
 * A graph of packages for selection, each version a manifest's text.
 * ------------------------------------------------------------------------- */

#define TEST_GRAPH_MOST 32

typedef struct test_version
{
    const char *module;
    const char *version;
    const char *rest;
    tb_dependency_manifest manifest;
    bool read;
} test_version;

typedef struct test_graph
{
    tb_data_registry *registry;
    test_version versions[TEST_GRAPH_MOST];
    size_t count;
    tb_dependency_manifest replaced;
    bool replaced_read;
    size_t manifests_asked;
} test_graph;

static void graph_add(test_graph *graph, const char *module, const char *version, const char *rest)
{
    TB_TEST_REQUIRE_UINT(graph->count, <, TEST_GRAPH_MOST);
    graph->versions[graph->count] = TB_LITERAL(test_version){
        module, version, rest, TB_LITERAL(tb_dependency_manifest) TB_DEPENDENCY_MANIFEST_INIT,
        false};
    graph->count++;
}

static tb_dependencies_result graph_versions(void *context, const char *module,
                                             tb_dependency_version_visitor *visit,
                                             void *visit_context, char *message, size_t capacity)
{
    const test_graph *const graph = (const test_graph *)context;
    (void)message;
    (void)capacity;
    for (size_t index = 0; index < graph->count; index++)
    {
        if (tb_str_equal(graph->versions[index].module, module))
        {
            visit(visit_context, graph->versions[index].version);
        }
    }
    return TB_DEPENDENCIES_OK;
}

static tb_dependencies_result graph_manifest(void *context, const char *module, const char *version,
                                             const char *directory,
                                             const tb_dependency_manifest **manifest, char *message,
                                             size_t capacity)
{
    test_graph *const graph = (test_graph *)context;

    graph->manifests_asked++;
    if (directory != NULL)
    {
        if (!graph->replaced_read)
        {
            char *const text = library_manifest(module, "\"libraries\": [{\"name\": \"local\"}]");
            TB_TEST_REQUIRE_UINT(tb_dependencies_manifest_read(graph->registry, text,
                                                               tb_str_length(text), "local",
                                                               &graph->replaced, NULL),
                                 ==, TB_DEPENDENCIES_OK);
            tb_str_free(NULL, text);
            graph->replaced_read = true;
        }
        *manifest = &graph->replaced;
        return TB_DEPENDENCIES_OK;
    }
    for (size_t index = 0; index < graph->count; index++)
    {
        test_version *const found = &graph->versions[index];
        if (!tb_str_equal(found->module, module) || !tb_str_equal(found->version, version))
        {
            continue;
        }
        if (!found->read)
        {
            char *const text = library_manifest(module, found->rest);
            const tb_dependencies_result read = tb_dependencies_manifest_read(
                graph->registry, text, tb_str_length(text), module, &found->manifest, NULL);
            tb_str_free(NULL, text);
            TB_TEST_REQUIRE_UINT(read, ==, TB_DEPENDENCIES_OK);
            found->read = true;
        }
        *manifest = &found->manifest;
        return TB_DEPENDENCIES_OK;
    }
    (void)tb_fmt_buffer(message, capacity, "%s has no version %s", module, version);
    return TB_DEPENDENCIES_NOT_FOUND;
}

static void graph_release(test_graph *graph)
{
    for (size_t index = 0; index < graph->count; index++)
    {
        tb_dependencies_manifest_release(&graph->versions[index].manifest);
    }
    tb_dependencies_manifest_release(&graph->replaced);
    tb_data_registry_destroy(graph->registry);
}

/* Selects for a root manifest of `rest`, over the graph. */
static tb_dependencies_result graph_select(test_graph *graph, const char *rest,
                                           const tb_dependency_select_options *options,
                                           tb_dependency_selection **selection, char *message,
                                           size_t capacity)
{
    tb_dependency_manifest root = TB_DEPENDENCY_MANIFEST_INIT;
    char *const text = tb_fmt_string(
        NULL,
        "{\"format\": \"badger-project\", \"version\": 3, \"type\": \"tool\", \"name\": \"Game\", "
        "\"id\": \"io.github.test.game\", \"module\": \"github.com/test/game\", %s}",
        rest);
    const tb_dependency_graph table = {graph, graph_versions, graph_manifest};

    TB_TEST_REQUIRE_UINT(tb_dependencies_manifest_read(graph->registry, text, tb_str_length(text),
                                                       "project.json", &root, NULL),
                         ==, TB_DEPENDENCIES_OK);
    tb_str_free(NULL, text);
    const tb_dependencies_result result =
        tb_dependencies_select(&root, &table, options, selection, message, capacity);
    tb_dependencies_manifest_release(&root);
    return result;
}

/* -------------------------------------------------------------------------
 * Versions from tags, and module paths.
 * ------------------------------------------------------------------------- */

TB_TEST(project_dependencies, tags_are_versions_of_a_package_by_its_scheme)
{
    tb_semver version = TB_SEMVER_INIT;
    char tag[64] = {0};

    /* A package that releases with its repository: `v` and a version. */
    TB_TEST_EXPECT(tb_dependencies_tag_version("v1.2.0", NULL, &version));
    TB_TEST_EXPECT_UINT(version.minor, ==, 2);
    TB_TEST_EXPECT(tb_dependencies_tag_version("v0.3.1-rc.1", "", &version));
    TB_TEST_EXPECT_UINT(version.prerelease_length, ==, 4);
    /* One that releases alone has its directory before the version. */
    TB_TEST_EXPECT(tb_dependencies_tag_version("audio/v1.4.2", "audio", &version));
    TB_TEST_EXPECT_UINT(version.patch, ==, 2);
    /* Every other tag is ignored. */
    TB_TEST_EXPECT(!tb_dependencies_tag_version("audio/v1.4.2", NULL, &version));
    TB_TEST_EXPECT(!tb_dependencies_tag_version("v1.4.2", "audio", &version));
    TB_TEST_EXPECT(!tb_dependencies_tag_version("audiox/v1.4.2", "audio", &version));
    TB_TEST_EXPECT(!tb_dependencies_tag_version("1.2.0", NULL, &version));
    TB_TEST_EXPECT(!tb_dependencies_tag_version("v1.2", NULL, &version));
    TB_TEST_EXPECT(!tb_dependencies_tag_version("release-1", NULL, &version));
    TB_TEST_EXPECT(!tb_dependencies_tag_version("v1.2.0+build.5", NULL, &version));
    TB_TEST_EXPECT_UINT(version.major, ==, 0);

    TB_TEST_EXPECT(tb_dependencies_tag_name(NULL, "1.2.0", tag, sizeof(tag)));
    TB_TEST_EXPECT_STRING(tag, ==, "v1.2.0");
    TB_TEST_EXPECT(tb_dependencies_tag_name("audio", "1.2.0", tag, sizeof(tag)));
    TB_TEST_EXPECT_STRING(tag, ==, "audio/v1.2.0");
    TB_TEST_EXPECT(!tb_dependencies_tag_name("audio", "1.2.0", tag, 5));
}

TB_TEST(project_dependencies, module_paths_split_into_a_repository_and_a_directory)
{
    tb_dependency_memory *const memory = tb_dependencies_memory_create();
    char repository[TEST_PATH_CAPACITY] = {0};
    char directory[TEST_PATH_CAPACITY] = {0};
    char message[TB_DEPENDENCIES_MESSAGE_CAPACITY] = {0};
    char url[TEST_PATH_CAPACITY] = {0};

    /* A known host's repository is its first three elements. */
    TB_TEST_EXPECT_UINT(tb_dependencies_split_module("github.com/someone/kit/audio/effects", NULL,
                                                     repository, sizeof(repository), directory,
                                                     sizeof(directory), message, sizeof(message)),
                        ==, TB_DEPENDENCIES_OK);
    TB_TEST_EXPECT_STRING(repository, ==, "github.com/someone/kit");
    TB_TEST_EXPECT_STRING(directory, ==, "audio/effects");
    TB_TEST_EXPECT_UINT(tb_dependencies_split_module("codeberg.org/someone/kit", NULL, repository,
                                                     sizeof(repository), directory,
                                                     sizeof(directory), message, sizeof(message)),
                        ==, TB_DEPENDENCIES_OK);
    TB_TEST_EXPECT_STRING(directory, ==, "");
    TB_TEST_EXPECT_UINT(tb_dependencies_split_module("github.com/someone", NULL, repository,
                                                     sizeof(repository), directory,
                                                     sizeof(directory), message, sizeof(message)),
                        ==, TB_DEPENDENCIES_INVALID);
    TB_TEST_EXPECT_UINT(tb_dependencies_split_module("Not A Path", NULL, repository,
                                                     sizeof(repository), directory,
                                                     sizeof(directory), message, sizeof(message)),
                        ==, TB_DEPENDENCIES_INVALID);

    /* Another host, with no source to ask, is taken whole as a repository. */
    TB_TEST_EXPECT_UINT(tb_dependencies_split_module("git.example.org/team/kit/audio", NULL,
                                                     repository, sizeof(repository), directory,
                                                     sizeof(directory), message, sizeof(message)),
                        ==, TB_DEPENDENCIES_OK);
    TB_TEST_EXPECT_STRING(repository, ==, "git.example.org/team/kit/audio");
    TB_TEST_EXPECT_STRING(directory, ==, "");

    /* A buffer too small for the repository is said so, and a caller that
     * wants no message gets the result alone. */
    TB_TEST_EXPECT_UINT(tb_dependencies_split_module("github.com/someone/kit", NULL, repository, 4,
                                                     directory, sizeof(directory), NULL, 0),
                        ==, TB_DEPENDENCIES_TOO_LARGE);
    TB_TEST_EXPECT_UINT(tb_dependencies_split_module("github.com/someone", NULL, repository,
                                                     sizeof(repository), directory,
                                                     sizeof(directory), NULL, 0),
                        ==, TB_DEPENDENCIES_INVALID);

    /* Another host: the longest prefix the source has a repository of. */
    tb_dependencies_memory_add_tag(memory, "git.example.org/team/kit", "v1.0.0", "c1");
    TB_TEST_EXPECT_UINT(tb_dependencies_split_module("git.example.org/team/kit/audio",
                                                     tb_dependencies_memory_source(memory),
                                                     repository, sizeof(repository), directory,
                                                     sizeof(directory), message, sizeof(message)),
                        ==, TB_DEPENDENCIES_OK);
    TB_TEST_EXPECT_STRING(repository, ==, "git.example.org/team/kit");
    TB_TEST_EXPECT_STRING(directory, ==, "audio");
    TB_TEST_EXPECT_UINT(tb_dependencies_split_module("git.example.org/other/kit",
                                                     tb_dependencies_memory_source(memory),
                                                     repository, sizeof(repository), directory,
                                                     sizeof(directory), message, sizeof(message)),
                        ==, TB_DEPENDENCIES_NOT_FOUND);
    TB_TEST_EXPECT(tb_str_find(message, 0, TB_STR_END, "git.example.org/other/kit") !=
                   TB_STR_NOT_FOUND);

    /* The URL is git's to map, with url.<base>.insteadOf. */
    TB_TEST_EXPECT(tb_dependencies_repository_url("github.com/someone/kit", url, sizeof(url)));
    TB_TEST_EXPECT_STRING(url, ==, "https://github.com/someone/kit.git");
    tb_dependencies_memory_destroy(memory);
}

/* -------------------------------------------------------------------------
 * The manifest.
 * ------------------------------------------------------------------------- */

TB_TEST(project_dependencies, a_manifest_says_every_key_of_packages)
{
    tb_data_registry *const registry = make_registry();
    tb_dependency_manifest manifest = TB_DEPENDENCY_MANIFEST_INIT;
    char *const text = library_manifest(
        "github.com/someone/kit",
        "\"project_version\": \"1.4.0\", \"license\": \"MIT\", \"engine\": \"0.2.0\", "
        "\"dependencies\": [{\"module\": \"github.com/a/b\", \"version\": \"1.0.0\"}, "
        "{\"module\": \"github.com/a/fast\", \"version\": \"2.1.0\", \"link\": \"shared\", "
        "\"libraries\": [\"simd\"]}], "
        "\"test_dependencies\": [{\"module\": \"github.com/a/check\", \"version\": \"0.3.0\"}], "
        "\"platform_dependencies\": {\"linux\": [{\"module\": \"github.com/a/wayland\", "
        "\"version\": \"1.0.0\"}]}, "
        "\"libraries\": [{\"name\": \"kit\", \"entry\": \"lib/kit.rb\"}, {\"name\": \"kit_fast\", "
        "\"kind\": \"native\", \"target\": \"kit_fast\"}], "
        "\"retract\": [{\"version\": \"1.1.0\", \"reason\": \"it deletes saves\"}], "
        "\"replace\": [{\"module\": \"github.com/a/b\", \"directory\": \"../b\"}], "
        "\"packages\": [{\"directory\": \"audio\", \"release\": \"alone\"}, {\"directory\": "
        "\"video\"}]");

    TB_TEST_REQUIRE_UINT(tb_dependencies_manifest_read(registry, text, tb_str_length(text),
                                                       "project.json", &manifest, NULL),
                         ==, TB_DEPENDENCIES_OK);
    TB_TEST_EXPECT_STRING(manifest.module, ==, "github.com/someone/kit");
    TB_TEST_EXPECT_STRING(manifest.version, ==, "1.4.0");
    TB_TEST_EXPECT_STRING(manifest.license, ==, "MIT");
    TB_TEST_EXPECT_STRING(manifest.engine, ==, "0.2.0");
    TB_TEST_REQUIRE_UINT(manifest.dependency_count, ==, 4);
    TB_TEST_EXPECT_UINT(manifest.dependencies[0].link, ==, TB_DEPENDENCY_LINK_STATIC);
    TB_TEST_EXPECT_UINT(manifest.dependencies[0].library_count, ==, 0);
    TB_TEST_EXPECT_UINT(manifest.dependencies[1].link, ==, TB_DEPENDENCY_LINK_SHARED);
    TB_TEST_EXPECT_STRING(manifest.dependencies[1].libraries[0], ==, "simd");
    TB_TEST_EXPECT_UINT(manifest.dependencies[2].scope, ==, TB_DEPENDENCY_SCOPE_TEST);
    TB_TEST_EXPECT_UINT(manifest.dependencies[3].scope, ==, TB_DEPENDENCY_SCOPE_LINUX);
    TB_TEST_REQUIRE_UINT(manifest.library_count, ==, 2);
    TB_TEST_EXPECT_UINT(manifest.libraries[0].kind, ==, TB_DEPENDENCY_RUBY);
    TB_TEST_EXPECT_STRING(manifest.libraries[0].entry, ==, "lib/kit.rb");
    TB_TEST_EXPECT_UINT(manifest.libraries[1].kind, ==, TB_DEPENDENCY_NATIVE);
    TB_TEST_EXPECT_STRING(manifest.libraries[1].target, ==, "kit_fast");
    TB_TEST_REQUIRE_UINT(manifest.retraction_count, ==, 1);
    TB_TEST_EXPECT_STRING(manifest.retractions[0].reason, ==, "it deletes saves");
    TB_TEST_REQUIRE_UINT(manifest.replacement_count, ==, 1);
    TB_TEST_EXPECT_STRING(manifest.replacements[0].directory, ==, "../b");
    TB_TEST_REQUIRE_UINT(manifest.member_count, ==, 2);
    TB_TEST_EXPECT(manifest.members[0].releases_alone);
    TB_TEST_EXPECT(!manifest.members[1].releases_alone);
    tb_dependencies_manifest_release(&manifest);
    TB_TEST_EXPECT(manifest.storage == NULL);
    tb_str_free(NULL, text);
    tb_data_registry_destroy(registry);
}

TB_TEST(project_dependencies, a_version_2_manifest_is_migrated_and_faults_have_their_lines)
{
    tb_data_registry *const registry = make_registry();
    tb_data_diagnostics *const diagnostics = tb_data_diagnostics_create();
    tb_dependency_manifest manifest = TB_DEPENDENCY_MANIFEST_INIT;
    tb_data_diagnostic diagnostic = TB_ZERO;
    const char version_2[] =
        "{\"format\": \"badger-project\", \"version\": 2, \"type\": \"tool\", \"name\": \"Old\",\n"
        " \"id\": \"io.github.test.old\",\n"
        " \"dependencies\": [{\"module\": \"github.com/a/b\", \"version\": \"1.0.0\"}]}";
    const char faulty[] =
        "{\"format\": \"badger-project\", \"version\": 3, \"type\": \"tool\", \"name\": \"Bad\",\n"
        " \"id\": \"io.github.test.bad\",\n"
        " \"dependencies\": [\n"
        "   {\"module\": \"GitHub.com/A/B\", \"version\": \"1.0\"}],\n"
        " \"packages\": [{\"directory\": \"../outside\"}]}";

    /* A version 2 dependency is a version 3 one linked statically. */
    TB_TEST_REQUIRE_UINT(tb_dependencies_manifest_read(registry, version_2, sizeof(version_2) - 1u,
                                                       "project.json", &manifest, diagnostics),
                         ==, TB_DEPENDENCIES_OK);
    TB_TEST_REQUIRE_UINT(manifest.dependency_count, ==, 1);
    TB_TEST_EXPECT_UINT(manifest.dependencies[0].link, ==, TB_DEPENDENCY_LINK_STATIC);
    tb_dependencies_manifest_release(&manifest);

    tb_data_diagnostics_clear(diagnostics);
    TB_TEST_EXPECT_UINT(tb_dependencies_manifest_read(registry, faulty, sizeof(faulty) - 1u,
                                                      "project.json", &manifest, diagnostics),
                        ==, TB_DEPENDENCIES_INVALID);
    TB_TEST_REQUIRE_UINT(tb_data_diagnostics_errors(diagnostics), ==, 3);
    error_at(diagnostics, 0, &diagnostic);
    TB_TEST_EXPECT_UINT(diagnostic.line, ==, 4);
    TB_TEST_EXPECT(tb_str_find(diagnostic.reason, 0, TB_STR_END, "module path") !=
                   TB_STR_NOT_FOUND);
    error_at(diagnostics, 2, &diagnostic);
    TB_TEST_EXPECT_UINT(diagnostic.line, ==, 5);
    TB_TEST_EXPECT(manifest.storage == NULL);
    tb_data_diagnostics_destroy(diagnostics);
    tb_data_registry_destroy(registry);
}

TB_TEST(project_dependencies, a_document_takes_a_dependency_moves_it_and_drops_it)
{
    tb_data_registry *const registry = make_registry();
    tb_data_document *document = NULL;
    tb_dependency_manifest manifest = TB_DEPENDENCY_MANIFEST_INIT;
    const char *const libraries[] = {"audio"};
    tb_dependency dependency = {"github.com/a/b",          "1.0.0", TB_DEPENDENCY_LINK_STATIC,
                                TB_DEPENDENCY_SCOPE_BUILD, NULL,    0};
    tb_dependency for_windows = {"github.com/a/win",          "0.2.0",   TB_DEPENDENCY_LINK_SHARED,
                                 TB_DEPENDENCY_SCOPE_WINDOWS, libraries, 1};

    TB_TEST_REQUIRE_UINT(tb_data_document_create(registry, "badger-project", &document), ==,
                         TB_DATA_OK);
    TB_TEST_EXPECT_UINT(tb_dependencies_manifest_set(document, &dependency), ==,
                        TB_DEPENDENCIES_OK);
    TB_TEST_EXPECT_UINT(tb_dependencies_manifest_set(document, &for_windows), ==,
                        TB_DEPENDENCIES_OK);
    dependency.version = "1.3.0";
    TB_TEST_EXPECT_UINT(tb_dependencies_manifest_set(document, &dependency), ==,
                        TB_DEPENDENCIES_OK);
    dependency.version = "1.3";
    TB_TEST_EXPECT_UINT(tb_dependencies_manifest_set(document, &dependency), ==,
                        TB_DEPENDENCIES_INVALID);

    tb_dependencies_manifest_from_document(document, &manifest);
    TB_TEST_REQUIRE_UINT(manifest.dependency_count, ==, 2);
    TB_TEST_EXPECT_STRING(manifest.dependencies[0].version, ==, "1.3.0");
    TB_TEST_EXPECT_UINT(manifest.dependencies[1].scope, ==, TB_DEPENDENCY_SCOPE_WINDOWS);
    TB_TEST_EXPECT_UINT(manifest.dependencies[1].link, ==, TB_DEPENDENCY_LINK_SHARED);
    TB_TEST_EXPECT_STRING(manifest.dependencies[1].libraries[0], ==, "audio");
    tb_dependencies_manifest_release(&manifest);

    TB_TEST_EXPECT(tb_dependencies_manifest_remove(document, "github.com/a/win"));
    TB_TEST_EXPECT(!tb_dependencies_manifest_remove(document, "github.com/a/win"));
    tb_dependencies_manifest_from_document(document, &manifest);
    TB_TEST_EXPECT_UINT(manifest.dependency_count, ==, 1);
    tb_dependencies_manifest_release(&manifest);
    tb_data_document_destroy(document);
    tb_data_registry_destroy(registry);
}

/* -------------------------------------------------------------------------
 * The checksum.
 * ------------------------------------------------------------------------- */

TB_TEST(project_dependencies, a_checksum_is_the_same_whatever_the_platform_and_line_endings)
{
    char directory[TEST_PATH_CAPACITY] = {0};
    char sub[TEST_PATH_CAPACITY] = {0};
    char crlf[TEST_PATH_CAPACITY] = {0};
    char checksum[TB_DEPENDENCIES_CHECKSUM_CAPACITY] = {0};
    char other[TB_DEPENDENCIES_CHECKSUM_CAPACITY] = {0};
    char message[TB_DEPENDENCIES_MESSAGE_CAPACITY] = {0};
    tb_dependency_file files[2] = TB_ZERO;

    /* A listing of two files, a script executable, sorted by path whatever
     * their order: the value is fixed, so every platform must give it. */
    files[0].path = "lib/kit.rb";
    tb_dependencies_hash_content("class Kit\nend\n", 14, files[0].digest);
    files[1].path = "bin/run";
    files[1].executable = true;
    tb_dependencies_hash_content("#!/bin/sh\r\necho run\r\n", 21, files[1].digest);
    TB_TEST_REQUIRE_UINT(tb_dependencies_checksum_files(files, 2, checksum), ==,
                         TB_DEPENDENCIES_OK);
    TB_TEST_EXPECT_STRING(
        checksum, ==, "sha256:a52c043f80567660e7ea92b4f48111befc3cb4137a38847e5de7bdd7dc7f4b8c");

    /* The same files in a directory, one with Windows' line endings and one
     * beside .git, which is left out. */
    make_temporary(directory, sizeof(directory));
    (void)tb_fmt_buffer(sub, sizeof(sub), "%s/lib", directory);
    TB_TEST_REQUIRE_UINT(tb_fs_make_directory(tb_path_from_string(sub)), ==, TB_FS_OK);
    (void)tb_fmt_buffer(sub, sizeof(sub), "%s/.git", directory);
    TB_TEST_REQUIRE_UINT(tb_fs_make_directory(tb_path_from_string(sub)), ==, TB_FS_OK);
    write_text(directory, "lib/kit.rb", "class Kit\r\nend\r\n");
    write_text(directory, ".git/HEAD", "ref: refs/heads/main\n");
    TB_TEST_EXPECT_UINT(
        tb_dependencies_checksum_directory(directory, NULL, NULL, other, message, sizeof(message)),
        ==, TB_DEPENDENCIES_OK);
    files[0].path = "lib/kit.rb";
    files[0].executable = false;
    tb_dependencies_hash_content("class Kit\nend\n", 14, files[0].digest);
    TB_TEST_REQUIRE_UINT(tb_dependencies_checksum_files(files, 1, crlf), ==, TB_DEPENDENCIES_OK);
    TB_TEST_EXPECT_STRING(other, ==, crlf);

    /* A binary file keeps its bytes: "\r\n" there is not a line ending. */
    uint8_t binary[TB_SHA256_SIZE] = {0};
    uint8_t text[TB_SHA256_SIZE] = {0};
    tb_dependencies_hash_content("a\0\r\n", 4, binary);
    tb_dependencies_hash_content("a\0\n", 3, text);
    TB_TEST_EXPECT(memcmp(binary, text, sizeof(binary)) != 0);

    /* Two files of one path are refused. */
    files[1].path = "lib/kit.rb";
    TB_TEST_EXPECT_UINT(tb_dependencies_checksum_files(files, 2, checksum), ==,
                        TB_DEPENDENCIES_INVALID);
    files[1].path = "C:\\kit.rb";
    TB_TEST_EXPECT_UINT(tb_dependencies_checksum_files(files, 2, checksum), ==,
                        TB_DEPENDENCIES_INVALID);
    remove_tree(directory);
}

/* -------------------------------------------------------------------------
 * Selection.
 * ------------------------------------------------------------------------- */

TB_TEST(project_dependencies, a_diamond_takes_the_highest_version_asked_for)
{
    test_graph graph = {.registry = make_registry()};
    tb_dependency_selection *selection = NULL;
    char message[TB_DEPENDENCIES_MESSAGE_CAPACITY] = {0};

    graph_add(&graph, "github.com/x/a", "1.0.0",
              "\"dependencies\": [{\"module\": \"github.com/x/c\", \"version\": \"1.1.0\"}]");
    graph_add(&graph, "github.com/x/b", "1.0.0",
              "\"dependencies\": [{\"module\": \"github.com/x/c\", \"version\": \"1.2.0\"}]");
    graph_add(&graph, "github.com/x/c", "1.0.0", "");
    graph_add(&graph, "github.com/x/c", "1.1.0", "");
    graph_add(&graph, "github.com/x/c", "1.2.0", "");
    graph_add(&graph, "github.com/x/c", "1.3.0", "");
    TB_TEST_REQUIRE_UINT(
        graph_select(&graph,
                     "\"dependencies\": [{\"module\": \"github.com/x/b\", \"version\": \"1.0.0\"}, "
                     "{\"module\": \"github.com/x/a\", \"version\": \"1.0.0\"}, "
                     "{\"module\": \"github.com/x/c\", \"version\": \"1.0.0\"}]",
                     NULL, &selection, message, sizeof(message)),
        ==, TB_DEPENDENCIES_OK);
    TB_TEST_REQUIRE_UINT(tb_dependencies_selection_count(selection), ==, 3);
    /* In the order of module paths; C at the highest asked for, not the newest. */
    TB_TEST_EXPECT_STRING(tb_dependencies_selection_at(selection, 0)->module, ==, "github.com/x/a");
    TB_TEST_EXPECT_STRING(tb_dependencies_selection_at(selection, 2)->version, ==, "1.2.0");
    TB_TEST_EXPECT(!tb_dependencies_selection_at(selection, 2)->test_only);
    TB_TEST_EXPECT(tb_dependencies_selection_find(selection, "github.com/x/d") == NULL);
    tb_dependencies_selection_destroy(selection);
    graph_release(&graph);
}

TB_TEST(project_dependencies, two_major_versions_of_a_package_are_refused_naming_both)
{
    test_graph graph = {.registry = make_registry()};
    tb_dependency_selection *selection = NULL;
    char message[TB_DEPENDENCIES_MESSAGE_CAPACITY] = {0};

    graph_add(&graph, "github.com/x/a", "1.0.0",
              "\"dependencies\": [{\"module\": \"github.com/x/c\", \"version\": \"1.4.0\"}]");
    graph_add(&graph, "github.com/x/c", "1.4.0", "");
    graph_add(&graph, "github.com/x/c", "2.1.0", "");
    TB_TEST_EXPECT_UINT(
        graph_select(&graph,
                     "\"dependencies\": [{\"module\": \"github.com/x/a\", \"version\": \"1.0.0\"}, "
                     "{\"module\": \"github.com/x/c\", \"version\": \"2.1.0\"}]",
                     NULL, &selection, message, sizeof(message)),
        ==, TB_DEPENDENCIES_CONFLICT);
    TB_TEST_EXPECT(selection == NULL);
    TB_TEST_EXPECT(tb_str_find(message, 0, TB_STR_END, "github.com/x/a 1.0.0 asks for 1.4.0") !=
                   TB_STR_NOT_FOUND);
    TB_TEST_EXPECT(tb_str_find(message, 0, TB_STR_END, "the project asks for 2.1.0") !=
                   TB_STR_NOT_FOUND);
    graph_release(&graph);
}

TB_TEST(project_dependencies, a_retracted_version_is_passed_over_with_its_reason)
{
    test_graph graph = {.registry = make_registry()};
    tb_dependency_selection *selection = NULL;
    char message[TB_DEPENDENCIES_MESSAGE_CAPACITY] = {0};
    const char *const asks = "\"dependencies\": [{\"module\": \"github.com/x/c\", \"version\": "
                             "\"1.1.0\"}]";

    graph_add(&graph, "github.com/x/c", "1.0.0", "");
    graph_add(&graph, "github.com/x/c", "1.1.0", "");
    graph_add(&graph, "github.com/x/c", "1.2.0",
              "\"retract\": [{\"version\": \"1.1.0\", \"reason\": \"it deletes saves\"}]");
    graph_add(&graph, "github.com/x/c", "2.0.0-beta.1", "");
    TB_TEST_REQUIRE_UINT(graph_select(&graph, asks, NULL, &selection, message, sizeof(message)), ==,
                         TB_DEPENDENCIES_OK);
    const tb_dependency_selected *const c = tb_dependencies_selection_at(selection, 0);
    TB_TEST_EXPECT_STRING(c->version, ==, "1.2.0");
    TB_TEST_REQUIRE(c->skipped != NULL);
    TB_TEST_EXPECT_STRING(c->skipped, ==, "1.1.0: it deletes saves");
    tb_dependencies_selection_destroy(selection);

    /* With no later version of the major, it is refused with the reason. */
    graph_release(&graph);
    graph = TB_LITERAL(test_graph){.registry = make_registry()};
    graph_add(&graph, "github.com/x/c", "1.1.0",
              "\"retract\": [{\"version\": \"1.1.0\", \"reason\": \"it deletes saves\"}]");
    TB_TEST_EXPECT_UINT(graph_select(&graph, asks, NULL, &selection, message, sizeof(message)), ==,
                        TB_DEPENDENCIES_RETRACTED);
    TB_TEST_EXPECT(tb_str_find(message, 0, TB_STR_END, "it deletes saves") != TB_STR_NOT_FOUND);
    graph_release(&graph);
}

TB_TEST(project_dependencies, a_package_that_needs_a_newer_engine_is_refused)
{
    test_graph graph = {.registry = make_registry()};
    tb_dependency_selection *selection = NULL;
    char message[TB_DEPENDENCIES_MESSAGE_CAPACITY] = {0};
    tb_dependency_select_options options = TB_DEPENDENCY_SELECT_OPTIONS_INIT;

    graph_add(&graph, "github.com/x/new", "1.0.0", "\"engine\": \"0.9.0\"");
    options.engine_version = "0.4.2";
    TB_TEST_EXPECT_UINT(
        graph_select(&graph,
                     "\"dependencies\": [{\"module\": \"github.com/x/new\", \"version\": "
                     "\"1.0.0\"}]",
                     &options, &selection, message, sizeof(message)),
        ==, TB_DEPENDENCIES_ENGINE_TOO_OLD);
    TB_TEST_EXPECT(tb_str_find(message, 0, TB_STR_END, "needs the engine 0.9.0") !=
                   TB_STR_NOT_FOUND);
    options.engine_version = "0.9.0";
    TB_TEST_EXPECT_UINT(
        graph_select(&graph,
                     "\"dependencies\": [{\"module\": \"github.com/x/new\", \"version\": "
                     "\"1.0.0\"}]",
                     &options, &selection, message, sizeof(message)),
        ==, TB_DEPENDENCIES_OK);
    tb_dependencies_selection_destroy(selection);
    graph_release(&graph);
}

TB_TEST(project_dependencies, test_and_platform_dependencies_are_followed_only_where_they_count)
{
    test_graph graph = {.registry = make_registry()};
    tb_dependency_selection *selection = NULL;
    char message[TB_DEPENDENCIES_MESSAGE_CAPACITY] = {0};
    tb_dependency_select_options options = TB_DEPENDENCY_SELECT_OPTIONS_INIT;
    const char *const root =
        "\"dependencies\": [{\"module\": \"github.com/x/a\", \"version\": \"1.0.0\"}], "
        "\"test_dependencies\": [{\"module\": \"github.com/x/check\", \"version\": \"1.0.0\"}], "
        "\"platform_dependencies\": {\"windows\": [{\"module\": \"github.com/x/win\", "
        "\"version\": \"1.0.0\"}]}";

    /* A's own test dependency is never followed, nor its macOS one here. */
    graph_add(&graph, "github.com/x/a", "1.0.0",
              "\"test_dependencies\": [{\"module\": \"github.com/x/z\", \"version\": \"1.0.0\"}], "
              "\"platform_dependencies\": {\"macos\": [{\"module\": \"github.com/x/mac\", "
              "\"version\": \"1.0.0\"}]}");
    graph_add(&graph, "github.com/x/check", "1.0.0", "");
    graph_add(&graph, "github.com/x/win", "1.0.0", "");
    options.platform = TB_DEPENDENCY_PLATFORM_LINUX;
    TB_TEST_REQUIRE_UINT(graph_select(&graph, root, &options, &selection, message, sizeof(message)),
                         ==, TB_DEPENDENCIES_OK);
    TB_TEST_EXPECT_UINT(tb_dependencies_selection_count(selection), ==, 2);
    TB_TEST_EXPECT(tb_dependencies_selection_find(selection, "github.com/x/check")->test_only);
    TB_TEST_EXPECT(!tb_dependencies_selection_find(selection, "github.com/x/a")->test_only);
    TB_TEST_EXPECT(tb_dependencies_selection_find(selection, "github.com/x/z") == NULL);
    tb_dependencies_selection_destroy(selection);

    options.platform = TB_DEPENDENCY_PLATFORM_WINDOWS;
    options.without_tests = true;
    TB_TEST_REQUIRE_UINT(graph_select(&graph, root, &options, &selection, message, sizeof(message)),
                         ==, TB_DEPENDENCIES_OK);
    TB_TEST_EXPECT(tb_dependencies_selection_find(selection, "github.com/x/win") != NULL);
    TB_TEST_EXPECT(tb_dependencies_selection_find(selection, "github.com/x/check") == NULL);
    tb_dependencies_selection_destroy(selection);
    graph_release(&graph);
}

TB_TEST(project_dependencies, replace_takes_a_package_from_a_directory)
{
    test_graph graph = {.registry = make_registry()};
    tb_dependency_selection *selection = NULL;
    char message[TB_DEPENDENCIES_MESSAGE_CAPACITY] = {0};

    /* No version of it need exist: the directory is all there is. */
    TB_TEST_REQUIRE_UINT(
        graph_select(&graph,
                     "\"dependencies\": [{\"module\": \"github.com/x/a\", \"version\": \"1.0.0\", "
                     "\"libraries\": [\"local\"]}], "
                     "\"replace\": [{\"module\": \"github.com/x/a\", \"directory\": \"../a\"}]",
                     NULL, &selection, message, sizeof(message)),
        ==, TB_DEPENDENCIES_OK);
    const tb_dependency_selected *const a = tb_dependencies_selection_at(selection, 0);
    TB_TEST_REQUIRE(a->replacement != NULL);
    TB_TEST_EXPECT_STRING(a->replacement, ==, "../a");
    TB_TEST_EXPECT(a->manifest == &graph.replaced);
    tb_dependencies_selection_destroy(selection);
    graph_release(&graph);
}

TB_TEST(project_dependencies, libraries_kinds_and_links_are_what_importers_ask)
{
    test_graph graph = {.registry = make_registry()};
    tb_dependency_selection *selection = NULL;
    char message[TB_DEPENDENCIES_MESSAGE_CAPACITY] = {0};

    graph_add(&graph, "github.com/x/fast", "1.0.0",
              "\"libraries\": [{\"name\": \"fast\", \"kind\": \"native\", \"target\": \"fast\"}]");
    graph_add(&graph, "github.com/x/ruby", "1.0.0",
              "\"libraries\": [{\"name\": \"ruby\"}], \"dependencies\": [{\"module\": "
              "\"github.com/x/fast\", \"version\": \"1.0.0\", \"link\": \"shared\"}]");
    TB_TEST_REQUIRE_UINT(
        graph_select(&graph,
                     "\"dependencies\": [{\"module\": \"github.com/x/ruby\", \"version\": "
                     "\"1.0.0\", \"libraries\": [\"ruby\"]}]",
                     NULL, &selection, message, sizeof(message)),
        ==, TB_DEPENDENCIES_OK);
    const tb_dependency_selected *const fast =
        tb_dependencies_selection_find(selection, "github.com/x/fast");
    TB_TEST_REQUIRE(fast != NULL);
    TB_TEST_EXPECT_UINT(fast->kind, ==, TB_DEPENDENCY_NATIVE);
    TB_TEST_EXPECT_UINT(fast->link, ==, TB_DEPENDENCY_LINK_SHARED);
    TB_TEST_EXPECT_UINT(tb_dependencies_selection_find(selection, "github.com/x/ruby")->kind, ==,
                        TB_DEPENDENCY_RUBY);
    tb_dependencies_selection_destroy(selection);

    /* A library the package does not offer is refused before anything is built. */
    TB_TEST_EXPECT_UINT(
        graph_select(&graph,
                     "\"dependencies\": [{\"module\": \"github.com/x/ruby\", \"version\": "
                     "\"1.0.0\", \"libraries\": [\"mixer\"]}]",
                     NULL, &selection, message, sizeof(message)),
        ==, TB_DEPENDENCIES_NOT_FOUND);
    TB_TEST_EXPECT(tb_str_find(message, 0, TB_STR_END, "\"mixer\"") != TB_STR_NOT_FOUND);
    TB_TEST_EXPECT(tb_str_find(message, 0, TB_STR_END, "it offers ruby") != TB_STR_NOT_FOUND);
    graph_release(&graph);
}

/* -------------------------------------------------------------------------
 * The lock.
 * ------------------------------------------------------------------------- */

TB_TEST(project_dependencies, a_lock_is_written_in_one_order_and_read_back)
{
    tb_dependency_lock *const lock = tb_dependencies_lock_create();
    tb_dependency_lock *read = NULL;
    tb_stream stream = {0};
    size_t length = 0;
    char message[TB_DEPENDENCIES_MESSAGE_CAPACITY] = {0};
    const tb_dependency_locked zebra = {
        "github.com/x/zebra",     "1.0.0", "c2", "sha256:22", TB_DEPENDENCY_NATIVE,
        TB_DEPENDENCY_LINK_SHARED};
    const tb_dependency_locked apple = {
        "github.com/x/apple",     "0.3.0", "c1", "sha256:11", TB_DEPENDENCY_RUBY,
        TB_DEPENDENCY_LINK_STATIC};
    const char expected[] = "{\n"
                            "  \"format\": \"badger-lock\",\n"
                            "  \"version\": 1,\n"
                            "  \"packages\": [\n"
                            "    {\n"
                            "      \"module\": \"github.com/x/apple\",\n"
                            "      \"version\": \"0.3.0\",\n"
                            "      \"commit\": \"c1\",\n"
                            "      \"checksum\": \"sha256:11\",\n"
                            "      \"kind\": \"ruby\"\n"
                            "    },\n"
                            "    {\n"
                            "      \"module\": \"github.com/x/zebra\",\n"
                            "      \"version\": \"1.0.0\",\n"
                            "      \"commit\": \"c2\",\n"
                            "      \"checksum\": \"sha256:22\",\n"
                            "      \"kind\": \"native\",\n"
                            "      \"link\": \"shared\"\n"
                            "    }\n"
                            "  ]\n"
                            "}\n";

    tb_dependencies_lock_put(lock, &zebra);
    tb_dependencies_lock_put(lock, &apple);
    tb_stream_open_buffer(NULL, &stream);
    TB_TEST_REQUIRE_UINT(tb_dependencies_lock_write(lock, &stream), ==, TB_DEPENDENCIES_OK);
    const unsigned char *const bytes = tb_stream_buffer_bytes(&stream, &length);
    TB_TEST_REQUIRE_UINT(length, ==, sizeof(expected) - 1u);
    TB_TEST_EXPECT_BYTES(bytes, expected, length);

    TB_TEST_REQUIRE_UINT(
        tb_dependencies_lock_read((const char *)bytes, length, &read, message, sizeof(message)), ==,
        TB_DEPENDENCIES_OK);
    TB_TEST_EXPECT(tb_dependencies_lock_equal(lock, read));
    TB_TEST_EXPECT_STRING(tb_dependencies_lock_find(read, "github.com/x/zebra")->commit, ==, "c2");
    TB_TEST_EXPECT(tb_dependencies_lock_remove(read, "github.com/x/zebra"));
    TB_TEST_EXPECT(!tb_dependencies_lock_equal(lock, read));
    TB_TEST_EXPECT_UINT(tb_dependencies_lock_count(read), ==, 1);
    tb_dependencies_lock_destroy(read);
    (void)tb_stream_close(&stream);

    /* What is not a lock is refused, with its line. */
    const char broken[] = "{\"format\": \"badger-lock\", \"version\": 1, \"packages\": [\n"
                          "{\"module\": \"github.com/x/a\"}]}";
    TB_TEST_EXPECT_UINT(
        tb_dependencies_lock_read(broken, sizeof(broken) - 1u, &read, message, sizeof(message)), ==,
        TB_DEPENDENCIES_INVALID);
    TB_TEST_EXPECT(read == NULL);
    TB_TEST_EXPECT(tb_str_starts_with(message, "badger.lock:2:"));
    const char newer[] = "{\"format\": \"badger-lock\", \"version\": 9, \"packages\": []}";
    TB_TEST_EXPECT_UINT(
        tb_dependencies_lock_read(newer, sizeof(newer) - 1u, &read, message, sizeof(message)), ==,
        TB_DEPENDENCIES_INVALID);
    TB_TEST_EXPECT(tb_str_find(message, 0, TB_STR_END, "update badger") != TB_STR_NOT_FOUND);
    TB_TEST_EXPECT_UINT(tb_dependencies_lock_read("[", 1, &read, message, sizeof(message)), ==,
                        TB_DEPENDENCIES_INVALID);
    tb_dependencies_lock_destroy(lock);
}

/* -------------------------------------------------------------------------
 * A project resolved, over a source in memory.
 * ------------------------------------------------------------------------- */

/* A repository of two packages: kit at its root releasing with it, and
 * audio, which releases alone, in `sound/` though its module says `audio`. */
static void add_kit(tb_dependency_memory *memory)
{
    const char *const repository = "github.com/test/kit";
    char *const root =
        library_manifest("github.com/test/kit",
                         "\"packages\": [{\"directory\": \"sound\", \"release\": \"alone\"}], "
                         "\"libraries\": [{\"name\": \"kit\", \"entry\": \"lib/kit.rb\"}]");
    char *const audio_1 = library_manifest("github.com/test/kit/audio", "");
    char *const audio_2 =
        library_manifest("github.com/test/kit/audio",
                         "\"retract\": [{\"version\": \"1.0.0\", \"reason\": \"it is loud\"}]");

    tb_dependencies_memory_add_file(memory, repository, "c1", "project.json", root, false);
    tb_dependencies_memory_add_file(memory, repository, "c1", "lib/kit.rb", "class Kit\nend\n",
                                    false);
    tb_dependencies_memory_add_file(memory, repository, "c1", "sound/project.json", audio_1, false);
    tb_dependencies_memory_add_file(memory, repository, "c1", "sound/lib/audio.rb",
                                    "class Audio\nend\n", false);
    tb_dependencies_memory_add_file(memory, repository, "c1", "bin/kit", "#!/bin/sh\n", true);
    tb_dependencies_memory_add_tag(memory, repository, "v1.0.0", "c1");
    tb_dependencies_memory_add_tag(memory, repository, "audio/v1.0.0", "c1");
    tb_dependencies_memory_add_file(memory, repository, "c2", "project.json", root, false);
    tb_dependencies_memory_add_file(memory, repository, "c2", "lib/kit.rb",
                                    "class Kit\n  VERSION = 2\nend\n", false);
    tb_dependencies_memory_add_file(memory, repository, "c2", "sound/project.json", audio_2, false);
    tb_dependencies_memory_add_file(memory, repository, "c2", "sound/lib/audio.rb",
                                    "class Audio\nend\n", false);
    tb_dependencies_memory_add_tag(memory, repository, "v1.1.0", "c2");
    tb_dependencies_memory_add_tag(memory, repository, "audio/v1.1.0", "c2");
    tb_dependencies_memory_add_tag(memory, repository, "not-a-version", "c2");
    tb_str_free(NULL, root);
    tb_str_free(NULL, audio_1);
    tb_str_free(NULL, audio_2);
}

/* A project that asks for kit and its audio package. */
static void write_project(const char *directory, const char *kit, const char *audio)
{
    char *const text = tb_fmt_string(
        NULL,
        "{\"format\": \"badger-project\", \"version\": 3, \"type\": \"tool\", \"name\": \"Game\", "
        "\"id\": \"io.github.test.game\", \"binary\": \"game\", \"module\": "
        "\"github.com/test/game\", \"dependencies\": [{\"module\": \"github.com/test/kit\", "
        "\"version\": \"%s\"}, {\"module\": \"github.com/test/kit/audio\", \"version\": "
        "\"%s\"}]}",
        kit, audio);
    write_text(directory, "project.json", text);
    tb_str_free(NULL, text);
}

typedef struct resolve_fixture
{
    char root[TEST_PATH_CAPACITY];
    char project[TEST_PATH_CAPACITY];
    char cache[TEST_PATH_CAPACITY];
    tb_dependency_memory *memory;
    tb_dependencies_options options;
    char message[TB_DEPENDENCIES_MESSAGE_CAPACITY];
} resolve_fixture;

static void fixture_open(resolve_fixture *fixture)
{
    make_temporary(fixture->root, sizeof(fixture->root));
    (void)tb_fmt_buffer(fixture->project, sizeof(fixture->project), "%s/game", fixture->root);
    (void)tb_fmt_buffer(fixture->cache, sizeof(fixture->cache), "%s/cache", fixture->root);
    TB_TEST_REQUIRE_UINT(tb_fs_make_directory(tb_path_from_string(fixture->project)), ==, TB_FS_OK);
    fixture->memory = tb_dependencies_memory_create();
    add_kit(fixture->memory);
    fixture->options = TB_LITERAL(tb_dependencies_options) TB_DEPENDENCIES_OPTIONS_INIT;
    fixture->options.cache = fixture->cache;
    fixture->options.source = tb_dependencies_memory_source(fixture->memory);
}

static void fixture_close(resolve_fixture *fixture)
{
    tb_dependencies_memory_destroy(fixture->memory);
    remove_tree(fixture->root);
}

static tb_dependencies_result fixture_resolve(resolve_fixture *fixture,
                                              tb_dependencies_resolution **resolution)
{
    return tb_dependencies_resolve(fixture->project, &fixture->options, resolution,
                                   fixture->message, sizeof(fixture->message));
}

static const tb_dependency_resolved *resolved_of(const tb_dependencies_resolution *resolution,
                                                 const char *module)
{
    for (size_t index = 0; index < tb_dependencies_resolution_count(resolution); index++)
    {
        const tb_dependency_resolved *const package =
            tb_dependencies_resolution_at(resolution, index);
        if (tb_str_equal(package->module, module))
        {
            return package;
        }
    }
    return NULL;
}

TB_TEST(project_dependencies, a_project_is_resolved_locked_and_then_left_alone)
{
    resolve_fixture fixture = TB_ZERO;
    tb_dependencies_resolution *resolution = NULL;
    char text[TEST_PATH_CAPACITY] = {0};
    char lock[8192] = {0};

    fixture_open(&fixture);
    write_project(fixture.project, "1.1.0", "1.1.0");
    TB_TEST_REQUIRE_UINT(fixture_resolve(&fixture, &resolution), ==, TB_DEPENDENCIES_OK);
    TB_TEST_EXPECT(tb_dependencies_resolution_lock_written(resolution));
    TB_TEST_REQUIRE_UINT(tb_dependencies_resolution_count(resolution), ==, 2);
    const tb_dependency_resolved *const kit = resolved_of(resolution, "github.com/test/kit");
    const tb_dependency_resolved *const audio =
        resolved_of(resolution, "github.com/test/kit/audio");
    TB_TEST_REQUIRE(kit != NULL && audio != NULL);
    TB_TEST_EXPECT_UINT(kit->change, ==, TB_DEPENDENCY_NEW);
    TB_TEST_EXPECT_STRING(kit->commit, ==, "c2");
    TB_TEST_EXPECT(tb_str_starts_with(kit->checksum, "sha256:"));
    /* Audio is found where the root manifest says, though its path says otherwise. */
    TB_TEST_EXPECT(tb_str_ends_with(audio->directory, "/sound"));
    TB_TEST_EXPECT(read_text(audio->directory, "lib/audio.rb", text, sizeof(text)));
    TB_TEST_EXPECT(read_text(kit->directory, "lib/kit.rb", text, sizeof(text)));
    TB_TEST_EXPECT_STRING(text, ==, "class Kit\n  VERSION = 2\nend\n");
    /* The cache's copy is read-only. */
    char kit_file[TEST_PATH_CAPACITY] = {0};
    tb_file opened = {0};
    (void)tb_fmt_buffer(kit_file, sizeof(kit_file), "%s/lib/kit.rb", kit->directory);
    TB_TEST_EXPECT_UINT(tb_file_open(tb_path_from_string(kit_file), TB_FILE_WRITE, &opened), ==,
                        TB_FS_ACCESS);
    (void)tb_file_close(&opened);
    TB_TEST_REQUIRE(read_text(fixture.project, "badger.lock", lock, sizeof(lock)));
    TB_TEST_EXPECT(tb_str_find(lock, 0, TB_STR_END, "\"commit\": \"c2\"") != TB_STR_NOT_FOUND);
    tb_dependencies_resolution_destroy(resolution);

    /* Again: nothing changes, nothing is written, and offline nothing is asked. */
    const size_t calls = tb_dependencies_memory_calls(fixture.memory);
    fixture.options.offline = true;
    TB_TEST_REQUIRE_UINT(fixture_resolve(&fixture, &resolution), ==, TB_DEPENDENCIES_OK);
    TB_TEST_EXPECT(!tb_dependencies_resolution_lock_written(resolution));
    TB_TEST_EXPECT_UINT(resolved_of(resolution, "github.com/test/kit")->change, ==,
                        TB_DEPENDENCY_UNCHANGED);
    TB_TEST_EXPECT_UINT(tb_dependencies_memory_calls(fixture.memory), ==, calls);
    tb_dependencies_resolution_destroy(resolution);

    /* --locked passes when nothing would change. */
    fixture.options.offline = false;
    fixture.options.locked = true;
    TB_TEST_REQUIRE_UINT(fixture_resolve(&fixture, &resolution), ==, TB_DEPENDENCIES_OK);
    tb_dependencies_resolution_destroy(resolution);
    fixture_close(&fixture);
}

TB_TEST(project_dependencies, a_retracted_version_moves_and_a_dropped_one_is_removed)
{
    resolve_fixture fixture = TB_ZERO;
    tb_dependencies_resolution *resolution = NULL;

    fixture_open(&fixture);
    /* audio 1.0.0 is retracted by 1.1.0's manifest: 1.1.0 is taken. */
    write_project(fixture.project, "1.0.0", "1.0.0");
    TB_TEST_REQUIRE_UINT(fixture_resolve(&fixture, &resolution), ==, TB_DEPENDENCIES_OK);
    const tb_dependency_resolved *const audio =
        resolved_of(resolution, "github.com/test/kit/audio");
    TB_TEST_EXPECT_STRING(audio->version, ==, "1.1.0");
    TB_TEST_REQUIRE(audio->skipped != NULL);
    TB_TEST_EXPECT_STRING(audio->skipped, ==, "1.0.0: it is loud");
    TB_TEST_EXPECT_STRING(resolved_of(resolution, "github.com/test/kit")->version, ==, "1.0.0");
    tb_dependencies_resolution_destroy(resolution);

    /* A project that needs neither any more removes both from the lock. */
    write_text(fixture.project, "project.json",
               "{\"format\": \"badger-project\", \"version\": 3, \"type\": \"tool\", \"name\": "
               "\"Game\", \"id\": \"io.github.test.game\"}");
    TB_TEST_REQUIRE_UINT(fixture_resolve(&fixture, &resolution), ==, TB_DEPENDENCIES_OK);
    TB_TEST_REQUIRE_UINT(tb_dependencies_resolution_count(resolution), ==, 2);
    TB_TEST_EXPECT_UINT(tb_dependencies_resolution_at(resolution, 0)->change, ==,
                        TB_DEPENDENCY_REMOVED);
    TB_TEST_EXPECT(tb_dependencies_resolution_lock_written(resolution));
    tb_dependencies_resolution_destroy(resolution);
    fixture_close(&fixture);
}

TB_TEST(project_dependencies, locked_refuses_a_change_and_update_moves_the_manifest)
{
    resolve_fixture fixture = TB_ZERO;
    tb_dependencies_resolution *resolution = NULL;
    char before[8192] = {0};
    char after[8192] = {0};
    char manifest[8192] = {0};

    fixture_open(&fixture);
    write_project(fixture.project, "1.1.0", "1.1.0");
    /* Without a lock, --locked has nothing to hold to. */
    fixture.options.locked = true;
    TB_TEST_EXPECT_UINT(fixture_resolve(&fixture, &resolution), ==, TB_DEPENDENCIES_LOCKED);
    fixture.options.locked = false;
    TB_TEST_REQUIRE_UINT(fixture_resolve(&fixture, &resolution), ==, TB_DEPENDENCIES_OK);
    tb_dependencies_resolution_destroy(resolution);
    TB_TEST_REQUIRE(read_text(fixture.project, "badger.lock", before, sizeof(before)));

    /* Asking for less does not move what the build takes; asking for a
     * version the lock does not hold is a change --locked refuses. */
    tb_dependencies_memory_add_file(fixture.memory, "github.com/test/kit", "c3", "project.json",
                                    "{\"format\": \"badger-project\", \"version\": 3, \"type\": "
                                    "\"library\", \"module\": \"github.com/test/kit\"}",
                                    false);
    tb_dependencies_memory_add_tag(fixture.memory, "github.com/test/kit", "v1.2.0", "c3");
    write_project(fixture.project, "1.2.0", "1.1.0");
    fixture.options.locked = true;
    TB_TEST_EXPECT_UINT(fixture_resolve(&fixture, &resolution), ==, TB_DEPENDENCIES_LOCKED);
    TB_TEST_EXPECT(tb_str_find(fixture.message, 0, TB_STR_END,
                               "github.com/test/kit would move from 1.1.0 to 1.2.0") !=
                   TB_STR_NOT_FOUND);
    TB_TEST_REQUIRE(read_text(fixture.project, "badger.lock", after, sizeof(after)));
    TB_TEST_EXPECT_STRING(after, ==, before);

    /* An update with --locked contradicts itself. */
    fixture.options.update = TB_DEPENDENCIES_UPDATE_ALL;
    TB_TEST_EXPECT_UINT(fixture_resolve(&fixture, &resolution), ==, TB_DEPENDENCIES_INVALID);

    /* An update of kit moves the manifest to its newest release of major 1. */
    write_project(fixture.project, "1.1.0", "1.1.0");
    fixture.options.locked = false;
    fixture.options.update = TB_DEPENDENCIES_UPDATE_SOME;
    const char *const modules[] = {"github.com/test/kit"};
    fixture.options.modules = modules;
    fixture.options.module_count = 1;
    TB_TEST_REQUIRE_UINT(fixture_resolve(&fixture, &resolution), ==, TB_DEPENDENCIES_OK);
    const tb_dependency_resolved *const kit = resolved_of(resolution, "github.com/test/kit");
    TB_TEST_EXPECT_STRING(kit->version, ==, "1.2.0");
    TB_TEST_EXPECT_UINT(kit->change, ==, TB_DEPENDENCY_MOVED);
    TB_TEST_EXPECT_STRING(kit->previous_version, ==, "1.1.0");
    TB_TEST_EXPECT_STRING(resolved_of(resolution, "github.com/test/kit/audio")->version, ==,
                          "1.1.0");
    tb_dependencies_resolution_destroy(resolution);
    TB_TEST_REQUIRE(read_text(fixture.project, "project.json", manifest, sizeof(manifest)));
    TB_TEST_EXPECT(tb_str_find(manifest, 0, TB_STR_END, "\"version\": \"1.2.0\"") !=
                   TB_STR_NOT_FOUND);

    /* Updating what the project does not depend on is refused. */
    const char *const strangers[] = {"github.com/test/other"};
    fixture.options.modules = strangers;
    TB_TEST_EXPECT_UINT(fixture_resolve(&fixture, &resolution), ==, TB_DEPENDENCIES_NOT_FOUND);
    fixture_close(&fixture);
}

TB_TEST(project_dependencies, a_moved_tag_or_a_changed_source_is_never_accepted)
{
    resolve_fixture fixture = TB_ZERO;
    tb_dependencies_resolution *resolution = NULL;
    char lock[8192] = {0};
    char fresh[TEST_PATH_CAPACITY] = {0};

    fixture_open(&fixture);
    write_project(fixture.project, "1.1.0", "1.1.0");
    TB_TEST_REQUIRE_UINT(fixture_resolve(&fixture, &resolution), ==, TB_DEPENDENCIES_OK);
    tb_dependencies_resolution_destroy(resolution);

    /* The tag v1.1.0 is moved to another commit; a machine that has not
     * fetched it, with a cache of its own, finds the lock's commit gone. */
    tb_dependencies_memory_add_file(fixture.memory, "github.com/test/kit", "c9", "project.json",
                                    "{\"format\": \"badger-project\", \"version\": 3, \"type\": "
                                    "\"library\", \"module\": \"github.com/test/kit\"}",
                                    false);
    tb_dependencies_memory_add_tag(fixture.memory, "github.com/test/kit", "v1.1.0", "c9");
    (void)tb_fmt_buffer(fresh, sizeof(fresh), "%s/fresh", fixture.root);
    fixture.options.cache = fresh;
    TB_TEST_EXPECT_UINT(fixture_resolve(&fixture, &resolution), ==,
                        TB_DEPENDENCIES_CHECKSUM_MISMATCH);
    TB_TEST_EXPECT(tb_str_find(fixture.message, 0, TB_STR_END, "the lock pins c2") !=
                   TB_STR_NOT_FOUND);

    /* A lock whose checksum is not the source's is refused too. */
    fixture.options.cache = fixture.cache;
    TB_TEST_REQUIRE(read_text(fixture.project, "badger.lock", lock, sizeof(lock)));
    const size_t at = tb_str_find(lock, 0, TB_STR_END, "sha256:");
    TB_TEST_REQUIRE(at != TB_STR_NOT_FOUND);
    lock[at + 7u] = lock[at + 7u] == '0' ? '1' : '0';
    write_text(fixture.project, "badger.lock", lock);
    TB_TEST_EXPECT_UINT(fixture_resolve(&fixture, &resolution), ==,
                        TB_DEPENDENCIES_CHECKSUM_MISMATCH);
    TB_TEST_EXPECT(tb_str_find(fixture.message, 0, TB_STR_END, "the lock says") !=
                   TB_STR_NOT_FOUND);
    fixture_close(&fixture);
}

TB_TEST(project_dependencies, offline_without_the_cache_says_what_to_do)
{
    resolve_fixture fixture = TB_ZERO;
    tb_dependencies_resolution *resolution = NULL;

    fixture_open(&fixture);
    write_project(fixture.project, "1.1.0", "1.1.0");
    fixture.options.offline = true;
    TB_TEST_EXPECT_UINT(fixture_resolve(&fixture, &resolution), ==, TB_DEPENDENCIES_OFFLINE);
    TB_TEST_EXPECT(tb_str_find(fixture.message, 0, TB_STR_END, "online") != TB_STR_NOT_FOUND);
    TB_TEST_EXPECT_UINT(tb_dependencies_memory_calls(fixture.memory), ==, 0);
    TB_TEST_EXPECT(resolution == NULL);

    /* A project with no manifest is not found. */
    remove_tree(fixture.project);
    TB_TEST_EXPECT_UINT(fixture_resolve(&fixture, &resolution), ==, TB_DEPENDENCIES_NOT_FOUND);
    fixture_close(&fixture);
}

TB_TEST(project_dependencies, results_have_names)
{
    TB_TEST_EXPECT_STRING(tb_dependencies_result_name(TB_DEPENDENCIES_OK), ==, "ok");
    TB_TEST_EXPECT_STRING(tb_dependencies_result_name(TB_DEPENDENCIES_CHECKSUM_MISMATCH), ==,
                          "checksum mismatch");
    TB_TEST_EXPECT_STRING(tb_dependencies_result_name((tb_dependencies_result)999), ==,
                          "unknown result");

    /* Every result a caller can be given has a name of its own, so that a
     * message never says "unknown result" for one the API returned. */
    for (int result = TB_DEPENDENCIES_OK; result <= TB_DEPENDENCIES_OS_ERROR; result++)
    {
        TB_TEST_EXPECT_STRING(tb_dependencies_result_name((tb_dependencies_result)result), !=,
                              "unknown result");
    }
}

/* -------------------------------------------------------------------------
 * The cache and its home.
 * ------------------------------------------------------------------------- */

/* Keeps one variable's value, so that a test that changes it puts it back. */
typedef struct saved_variable
{
    const char *name;
    bool present;
    char value[TEST_PATH_CAPACITY];
} saved_variable;

static void save_variable(saved_variable *saved, const char *name)
{
    size_t length = 0;
    saved->name = name;
    saved->present =
        tb_environment_get(name, saved->value, sizeof(saved->value), &length) == TB_ENVIRONMENT_OK;
}

static void restore_variable(const saved_variable *saved)
{
    if (saved->present)
    {
        (void)tb_environment_set(saved->name, saved->value);
    }
    else
    {
        (void)tb_environment_unset(saved->name);
    }
}

TB_TEST(project_dependencies, the_home_is_badger_home_or_beneath_the_users_home)
{
    saved_variable badger_home = {0};
    saved_variable home = {0};
    saved_variable profile = {0};
    char found[TEST_PATH_CAPACITY] = {0};
    char small[4] = {0};

    save_variable(&badger_home, "BADGER_HOME");
    save_variable(&home, "HOME");
    save_variable(&profile, "USERPROFILE");

    /* BADGER_HOME moves the cache wherever it says. */
    TB_TEST_REQUIRE_UINT(tb_environment_set("BADGER_HOME", "/elsewhere/badger"), ==,
                         TB_ENVIRONMENT_OK);
    TB_TEST_EXPECT_UINT(tb_dependencies_home(found, sizeof(found)), ==, TB_DEPENDENCIES_OK);
    TB_TEST_EXPECT_STRING(found, ==, "/elsewhere/badger");
    TB_TEST_EXPECT_UINT(tb_dependencies_home(small, sizeof(small)), ==, TB_DEPENDENCIES_TOO_LARGE);

    /* Without it, the cache is .badger in the user's home. */
    (void)tb_environment_unset("BADGER_HOME");
    (void)tb_environment_unset("USERPROFILE");
    TB_TEST_REQUIRE_UINT(tb_environment_set("HOME", "/users/someone"), ==, TB_ENVIRONMENT_OK);
    TB_TEST_EXPECT_UINT(tb_dependencies_home(found, sizeof(found)), ==, TB_DEPENDENCIES_OK);
    TB_TEST_EXPECT_STRING(found, ==, "/users/someone/.badger");
    TB_TEST_EXPECT_UINT(tb_dependencies_home(small, sizeof(small)), ==, TB_DEPENDENCIES_TOO_LARGE);

    /* With no home at all there is nowhere to put it, and that is said. */
    (void)tb_environment_unset("HOME");
    TB_TEST_EXPECT_UINT(tb_dependencies_home(found, sizeof(found)), ==, TB_DEPENDENCIES_NOT_FOUND);

    restore_variable(&badger_home);
    restore_variable(&home);
    restore_variable(&profile);
}

TB_TEST(project_dependencies, the_cache_verifies_a_tree_against_the_lock_and_keeps_no_failed_fetch)
{
    static const char repository[] = "github.com/test/tool";
    tb_dependency_memory *const memory = tb_dependencies_memory_create();
    char root[TEST_PATH_CAPACITY] = {0};
    char cache[TEST_PATH_CAPACITY] = {0};
    char tree[TEST_PATH_CAPACITY] = {0};
    char whole[TB_DEPENDENCIES_CHECKSUM_CAPACITY] = {0};
    char part[TB_DEPENDENCIES_CHECKSUM_CAPACITY] = {0};
    char message[TB_DEPENDENCIES_MESSAGE_CAPACITY] = {0};

    make_temporary(root, sizeof(root));
    (void)tb_fmt_buffer(cache, sizeof(cache), "%s/cache", root);
    tb_dependencies_memory_add_file(memory, repository, "c1", "project.json", "{}\n", false);
    tb_dependencies_memory_add_file(memory, repository, "c1", "lib/tool.rb", "class Tool\nend\n",
                                    false);
    tb_dependencies_memory_add_file(memory, repository, "c1", "sound/project.json", "{}\n", false);
    tb_dependencies_memory_add_file(memory, repository, "c1", "sound/run", "#!/bin/sh\n", true);

    TB_TEST_REQUIRE_UINT(tb_dependencies_cache_fill(cache, tb_dependencies_memory_source(memory),
                                                    repository, "c1", tree, sizeof(tree), message,
                                                    sizeof(message)),
                         ==, TB_DEPENDENCIES_OK);
    TB_TEST_REQUIRE_UINT(tb_dependencies_cache_checksum(cache, repository, "c1", "", whole, message,
                                                        sizeof(message)),
                         ==, TB_DEPENDENCIES_OK);
    TB_TEST_REQUIRE_UINT(tb_dependencies_cache_checksum(cache, repository, "c1", "sound", part,
                                                        message, sizeof(message)),
                         ==, TB_DEPENDENCIES_OK);
    TB_TEST_EXPECT_STRING(whole, !=, part);

    /* The checksum the lock holds is accepted, for the repository and for a
     * package in one of its directories. */
    TB_TEST_EXPECT_UINT(
        tb_dependencies_cache_verify(cache, repository, "c1", "", whole, message, sizeof(message)),
        ==, TB_DEPENDENCIES_OK);
    TB_TEST_EXPECT_UINT(tb_dependencies_cache_verify(cache, repository, "c1", "sound", part,
                                                     message, sizeof(message)),
                        ==, TB_DEPENDENCIES_OK);

    /* Any other is refused, naming the package and both checksums. */
    TB_TEST_EXPECT_UINT(tb_dependencies_cache_verify(cache, repository, "c1", "sound", whole,
                                                     message, sizeof(message)),
                        ==, TB_DEPENDENCIES_CHECKSUM_MISMATCH);
    TB_TEST_EXPECT(tb_str_find(message, 0, TB_STR_END, "github.com/test/tool/sound") !=
                   TB_STR_NOT_FOUND);
    TB_TEST_EXPECT(tb_str_find(message, 0, TB_STR_END, whole) != TB_STR_NOT_FOUND);
    TB_TEST_EXPECT(tb_str_find(message, 0, TB_STR_END, part) != TB_STR_NOT_FOUND);

    /* A commit that was never fetched is not in the cache, and is said so. */
    TB_TEST_EXPECT_UINT(
        tb_dependencies_cache_verify(cache, repository, "c7", "", whole, message, sizeof(message)),
        !=, TB_DEPENDENCIES_OK);
    TB_TEST_EXPECT(tb_str_find(message, 0, TB_STR_END, "not in the cache") != TB_STR_NOT_FOUND);

    /* A fetch the source cannot give leaves nothing behind that a later
     * reader would take for a tree. */
    TB_TEST_EXPECT_UINT(tb_dependencies_cache_fill(cache, tb_dependencies_memory_source(memory),
                                                   repository, "c8", tree, sizeof(tree), message,
                                                   sizeof(message)),
                        !=, TB_DEPENDENCIES_OK);
    TB_TEST_EXPECT_UINT(tb_dependencies_cache_find(cache, repository, "c8", tree, sizeof(tree)), !=,
                        TB_DEPENDENCIES_OK);
    TB_TEST_EXPECT_UINT(tb_dependencies_cache_find(cache, repository, "c1", tree, sizeof(tree)), ==,
                        TB_DEPENDENCIES_OK);

    tb_dependencies_memory_destroy(memory);
    remove_tree(root);
}
