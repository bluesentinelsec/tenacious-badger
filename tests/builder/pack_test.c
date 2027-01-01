/* Files packed into one package (badger/pack.h), read back through a VFS; what is refused,
 * and that a refusal leaves what was there. `badger pack` is studio's test, and badger-pack
 * pack_tool's. */
#include "badger/file.h"
#include "badger/fmt.h"
#include "badger/fs.h"
#include "badger/pack.h"
#include "badger/package.h"
#include "badger/path.h"
#include "badger/str.h"
#include "badger/stream.h"
#include "badger/test.h"
#include "badger/vfs.h"

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

static const uint8_t pack_key[TB_PACKAGE_KEY_SIZE] = {9, 9, 7, 9, 2, 4, 5, 8};

typedef struct pack_place
{
    char root[32768];
} pack_place;

static tb_path_view pack_view_of(const char *path)
{
    return TB_LITERAL(tb_path_view){path, tb_str_length(path)};
}

static char *pack_path(const pack_place *place, const char *name)
{
    return tb_fmt_string(NULL, "%s/%s", place->root, name);
}

static void pack_put(const pack_place *place, const char *name, const char *text)
{
    char *const path = pack_path(place, name);
    TB_TEST_REQUIRE_UINT(tb_fs_write_file(pack_view_of(path), text, tb_str_length(text)), ==,
                         TB_FS_OK);
    tb_str_free(NULL, path);
}

static void pack_open(pack_place *place)
{
    TB_TEST_REQUIRE_UINT(
        tb_fs_temp_directory(TB_LITERAL(tb_path_view){0}, place->root, sizeof(place->root)), ==,
        TB_FS_OK);
    char *const deep = pack_path(place, "art/deep");
    TB_TEST_REQUIRE_UINT(tb_fs_make_directories(pack_view_of(deep)), ==, TB_FS_OK);
    tb_str_free(NULL, deep);
    pack_put(place, "art/b.txt", "second");
    pack_put(place, "art/deep/a.txt", "first");
    pack_put(place, "one.txt", "alone");
}

static void pack_close(const pack_place *place)
{
    static const char *const names[] = {"all.bpk",   "one.txt",  "art/deep/a.txt",
                                        "art/b.txt", "art/deep", "art"};
    for (size_t index = 0; index < TB_TEST_COUNT_OF(names); index++)
    {
        char *const path = pack_path(place, names[index]);
        (void)tb_fs_remove(pack_view_of(path));
        tb_str_free(NULL, path);
    }
    TB_TEST_EXPECT_UINT(tb_fs_remove(pack_view_of(place->root)), ==, TB_FS_OK);
}

static void pack_expect(tb_vfs *vfs, const char *name, const char *expected)
{
    tb_stream file = {0};
    char text[64] = {0};
    size_t length = 0;
    TB_TEST_CONTEXT("%s", name);
    TB_TEST_REQUIRE_UINT(tb_vfs_open(vfs, name, tb_str_length(name), NULL, &file), ==, TB_VFS_OK);
    TB_TEST_EXPECT_UINT(tb_stream_read(&file, text, sizeof(text) - 1, &length), ==, TB_STREAM_OK);
    TB_TEST_EXPECT_STRING(text, ==, expected);
    (void)tb_stream_close(&file);
}

TB_TEST(pack, directories_and_files_are_found_by_the_names_they_are_given)
{
    static pack_place place;
    tb_pack_report report = {0};
    tb_vfs *const vfs = tb_vfs_create(NULL);
    pack_open(&place);
    char *const art = pack_path(&place, "art");
    char *const one = pack_path(&place, "one.txt");
    char *const output = pack_path(&place, "all.bpk");
    const tb_pack_entry entries[] = {{"levels/snow", art}, {"", art}, {"alone.txt", one}};
    const tb_pack_options options = {.entries = entries, .entry_count = 3, .key = pack_key};

    TB_TEST_REQUIRE(tb_pack_write_file(&options, output, &report));
    TB_TEST_EXPECT_UINT(report.files, ==, 5);
    TB_TEST_EXPECT_UINT(report.file_size, ==, 27);
    TB_TEST_EXPECT(report.size > 0);
    TB_TEST_EXPECT_UINT(tb_vfs_mount_archive_file(vfs, "", 0, output, NULL, 0), ==,
                        TB_VFS_KEY_REQUIRED);
    TB_TEST_REQUIRE_UINT(tb_vfs_mount_archive_file(vfs, "", 0, output, pack_key, 0), ==, TB_VFS_OK);
    pack_expect(vfs, "levels/snow/deep/a.txt", "first");
    pack_expect(vfs, "b.txt", "second");
    pack_expect(vfs, "alone.txt", "alone");
    tb_vfs_destroy(vfs);
    tb_str_free(NULL, output);
    tb_str_free(NULL, one);
    tb_str_free(NULL, art);
    pack_close(&place);
}

TB_TEST(pack, what_cannot_be_packed_is_said_and_leaves_what_was_there)
{
    static pack_place place;
    tb_pack_report report = {0};
    tb_fs_info info = TB_ZERO;
    pack_open(&place);
    pack_put(&place, "all.bpk", "older");
    char *const art = pack_path(&place, "art");
    char *const one = pack_path(&place, "one.txt");
    char *const missing = pack_path(&place, "missing");
    char *const output = pack_path(&place, "all.bpk");
    char *const inside = pack_path(&place, "art/all.bpk");
    char *const nowhere = pack_path(&place, "missing/all.bpk");
    const struct
    {
        tb_pack_entry entries[2];
        size_t count;
        const char *output;
        const char *said;
    } refused[] = {
        {{{"x", missing}}, 1, output, "missing"},
        {{{"x", one}, {"x", one}}, 2, output, "x"},
        {{{"../x", one}}, 1, output, "../x"},
        {{{"x", art}}, 1, inside, "lies in what it would pack"},
        {{{"x", one}}, 1, nowhere, "all.bpk"},
    };

    for (size_t index = 0; index < TB_TEST_COUNT_OF(refused); index++)
    {
        const tb_pack_options options = {.entries = refused[index].entries,
                                         .entry_count = refused[index].count};
        TB_TEST_CONTEXT("%s", refused[index].said);
        TB_TEST_EXPECT(!tb_pack_write_file(&options, refused[index].output, &report));
        TB_TEST_EXPECT(tb_str_find(report.problem, 0, TB_STR_END, refused[index].said) !=
                       TB_STR_NOT_FOUND);
    }
    TB_TEST_REQUIRE_UINT(tb_fs_query(pack_view_of(output), &info), ==, TB_FS_OK);
    TB_TEST_EXPECT_UINT(info.size, ==, 5);
    char *const part = pack_path(&place, "all.bpk.part");
    TB_TEST_EXPECT_UINT(tb_fs_query(pack_view_of(part), &info), ==, TB_FS_NOT_FOUND);
    tb_str_free(NULL, part);
    tb_str_free(NULL, nowhere);
    tb_str_free(NULL, inside);
    tb_str_free(NULL, output);
    tb_str_free(NULL, missing);
    tb_str_free(NULL, one);
    tb_str_free(NULL, art);
    pack_close(&place);
}

/* A program that carries nothing yet has a package all the same, and a directory with no
 * file in it is a mistake. */
TB_TEST(pack, no_entry_is_an_empty_package_and_an_empty_directory_is_refused)
{
    static pack_place place;
    tb_pack_report report = {0};
    tb_stream package = {0};
    const tb_pack_options nothing = {0};
    TB_TEST_REQUIRE_UINT(
        tb_fs_temp_directory(TB_LITERAL(tb_path_view){0}, place.root, sizeof(place.root)), ==,
        TB_FS_OK);
    const tb_pack_entry entry = {"", place.root};
    const tb_pack_options empty = {.entries = &entry, .entry_count = 1};

    tb_stream_open_buffer(NULL, &package);
    TB_TEST_EXPECT(tb_pack_write(&nothing, &package, &report));
    TB_TEST_EXPECT_UINT(report.files, ==, 0);
    (void)tb_stream_close(&package);
    tb_stream_open_buffer(NULL, &package);
    TB_TEST_EXPECT(!tb_pack_write(&empty, &package, &report));
    TB_TEST_EXPECT(tb_str_starts_with(report.problem, "nothing to pack"));
    (void)tb_stream_close(&package);
    TB_TEST_EXPECT_UINT(tb_fs_remove(pack_view_of(place.root)), ==, TB_FS_OK);
}
