/* The allocator a registry is made with (tb_data_registry_create()), which
 * its documents and its scenes take: what the data model allocates outside
 * its arenas comes from it and goes back to it. What its arenas hold is the
 * heap's, and a case here says so. */
#include "badger/data.h"
#include "badger/memory.h"
#include "badger/scene.h"
#include "badger/str.h"
#include "badger/stream.h"
#include "badger/vfs.h"

#include "badger/test.h"
#include "counting_allocator.h"

#include <stddef.h>
#include <string.h>

#define HEAD "{\"format\":\"badger-scene\",\"version\":1,"

static const char level_text[] =
    HEAD "\"id\":\"level\",\"actors\":{"
         "\"ship\":{\"name\":\"Ship\",\"order\":1,\"tags\":[\"player\"],\"components\":{"
         "\"transform\":{},\"light#rim\":{\"intensity\":2}},\"children\":{"
         "\"gun\":{\"instance\":\"/Game/gun.scene.json\",\"overrides\":{"
         "\"barrel/light.color.1\":0.5},\"children\":{\"sight\":{\"order\":-1}}},"
         "\"wing\":{\"enabled\":false,\"children\":{\"tip\":{}}}}},"
         "\"camera\":{\"order\":0,\"components\":{\"camera\":{}}},"
         "\"beacon\":{\"order\":1}}}";

static const char gun_text[] =
    HEAD "\"id\":\"gun\",\"actors\":{\"barrel\":{\"components\":{\"light\":{}}},"
         "\"muzzle\":{\"order\":2}}}";

/* A VFS of the two files above. */
static const char *file_text(const char *name, size_t length)
{
    static const char level_name[] = "Game/level.scene.json";
    static const char gun_name[] = "Game/gun.scene.json";

    if (length == sizeof(level_name) - 1 && memcmp(name, level_name, length) == 0)
    {
        return level_text;
    }
    if (length == sizeof(gun_name) - 1 && memcmp(name, gun_name, length) == 0)
    {
        return gun_text;
    }
    return NULL;
}

static tb_vfs_result files_open(void *state, const char *name, size_t length,
                                const tb_allocator *allocator, tb_stream *stream)
{
    const char *const text = file_text(name, length);

    (void)state;
    if (text == NULL)
    {
        return TB_VFS_NOT_FOUND;
    }
    tb_stream_open_memory(text, tb_str_length(text), allocator, stream);
    return TB_VFS_OK;
}

static tb_vfs_result files_query(void *state, const char *name, size_t length, tb_vfs_info *info)
{
    const char *const text = file_text(name, length);

    (void)state;
    if (text == NULL)
    {
        return TB_VFS_NOT_FOUND;
    }
    *info = TB_LITERAL(tb_vfs_info){.kind = TB_VFS_FILE, .size = tb_str_length(text)};
    return TB_VFS_OK;
}

static tb_vfs_result files_list(void *state, const char *directory, size_t length,
                                tb_vfs_list_function *function, void *context)
{
    (void)state;
    (void)directory;
    (void)length;
    (void)function;
    (void)context;
    return TB_VFS_NOT_FOUND;
}

static void files_release(void *state)
{
    (void)state;
}

static const tb_vfs_source_functions files_source = {
    .open_file = files_open, .query = files_query, .list = files_list, .release = files_release};

/* A registry with the engine's types, documents loaded from text and from a
 * file, changed, written and described by a schema, and a scene of prefabs
 * loaded and run keep what they allocate outside their arenas in the
 * registry's allocator: the registry and its types and formats, each
 * document and scene, the text of a file read, and what loading, checking
 * and saving need while they work. Every block comes back. The heap gives
 * more than the allocator's own blocks: the arenas, which hold a document's
 * nodes and a type's defaults, take no allocator. */
TB_TEST(data_allocator, a_registry_and_what_is_made_with_it_take_its_allocator)
{
    tb_counting_allocator counting = TB_ZERO;
    const tb_allocator allocator = tb_counting_allocator_start(&counting);
    tb_data_document *document = NULL;
    tb_data_document *from_file = NULL;
    tb_data_document *made = NULL;
    tb_scene *scene = NULL;
    tb_stream sink = {0};
    char path[64] = {0};

    /* The VFS and its mount are the case's, of the heap, before it counts. */
    tb_vfs *const vfs = tb_vfs_create(NULL);
    TB_TEST_REQUIRE_UINT(
        tb_vfs_mount(vfs, "", 0, TB_LITERAL(tb_vfs_source){.functions = &files_source}, 0), ==,
        TB_VFS_OK);
    const size_t heap_before = tb_memory_allocations_made();
    tb_data_registry *const registry = tb_data_registry_create(&allocator);
    TB_TEST_REQUIRE_UINT(tb_data_register_engine(registry), ==, TB_DATA_OK);
    const size_t live_registry = tb_counting_allocator_live(&counting);

    TB_TEST_REQUIRE_UINT(tb_data_load(registry, level_text, sizeof(level_text) - 1,
                                      TB_TEMPORARY(tb_data_load_options, .file_name = "level.json"),
                                      &document, NULL),
                         ==, TB_DATA_OK);
    TB_TEST_REQUIRE_UINT(
        tb_data_load_file(registry, vfs, "Game/gun.scene.json", NULL, &from_file, NULL), ==,
        TB_DATA_OK);
    TB_TEST_REQUIRE_UINT(tb_data_document_create(registry, "badger-scene", &made), ==, TB_DATA_OK);
    tb_data_node *const name = tb_data_find(tb_data_root(document), "actors.ship.name");
    TB_TEST_REQUIRE_POINTER(name, !=, NULL);
    tb_data_set_string(name, "Flagship", 8);
    TB_TEST_EXPECT_UINT(tb_data_node_path(name, path, sizeof(path)), >, 0);
    tb_stream_open_buffer(&allocator, &sink);
    TB_TEST_EXPECT_UINT(tb_data_save(document, &sink), ==, TB_DATA_OK);
    TB_TEST_EXPECT_UINT(tb_data_write_schema(registry, "badger-scene", &sink), ==, TB_DATA_OK);
    (void)tb_stream_close(&sink);

    TB_TEST_REQUIRE_UINT(tb_scene_load(registry, vfs, "/Game/level.scene.json", NULL, &scene, NULL),
                         ==, TB_SCENE_OK);
    tb_scene_start(scene);
    tb_scene_update(scene, 0.5);
    tb_actor_set_enabled(scene, tb_scene_find(scene, "ship/wing"), true);
    tb_scene_update(scene, 0.5);
    const size_t live_while_used = tb_counting_allocator_live(&counting);

    tb_scene_destroy(scene);
    tb_data_document_destroy(made);
    tb_data_document_destroy(from_file);
    tb_data_document_destroy(document);
    const size_t live_without_documents = tb_counting_allocator_live(&counting);
    tb_data_registry_destroy(registry);
    const size_t heap_moved = tb_memory_allocations_made() - heap_before;

    TB_TEST_EXPECT_STRING(tb_counting_allocator_violation(&counting), ==, "none");
    TB_TEST_EXPECT_UINT(live_registry, >, 10);
    /* Three documents, and a scene with its path, its actors and its own
     * document. */
    TB_TEST_EXPECT_UINT(live_while_used, >=, live_registry + 7);
    TB_TEST_EXPECT_UINT(live_without_documents, ==, live_registry);
    TB_TEST_EXPECT_UINT(tb_counting_allocator_live(&counting), ==, 0);
    TB_TEST_EXPECT_UINT(tb_counting_allocator_live_bytes(&counting), ==, 0);
    /* The arenas: a document's nodes, a type's defaults, a file's JSON. An
     * arena that took an allocator would make these equal. */
    TB_TEST_EXPECT_UINT(heap_moved, >, tb_counting_allocator_made(&counting));
    tb_vfs_destroy(vfs);
}
