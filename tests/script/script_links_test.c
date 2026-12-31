/* badger/script.h, confinement on disk: a directory mounted for a project's
 * scripts may hold links, to a file or a directory outside its root, and a
 * script that requires through one finds nothing. The VFS does not follow
 * links (docs/vfs.md); this holds the scripts to it. POSIX only: making a
 * link on Windows needs a privilege a test cannot count on. */
/* symlink() is POSIX's, not C17's. */
#define _POSIX_C_SOURCE 200809L

#include "badger/test.h"

#include "badger/file.h"
#include "badger/fs.h"
#include "badger/path.h"
#include "badger/script.h"
#include "badger/str.h"
#include "badger/vfs.h"

#include <stdbool.h>
#include <stddef.h>
#include <unistd.h>

typedef struct links_place
{
    char root[4096];
} links_place;

/* The native path of a name under the place's root; the caller frees it. */
static char *links_path(const links_place *place, const char *name)
{
    tb_path_result result = TB_PATH_OK;
    char *path =
        tb_path_rooted_join_new(NULL, tb_fs_native_style(),
                                TB_LITERAL(tb_path_view){place->root, tb_str_length(place->root)},
                                TB_LITERAL(tb_path_view){name, tb_str_length(name)}, &result);
    TB_TEST_REQUIRE_POINTER(path, !=, NULL);
    return path;
}

static void links_write(const links_place *place, const char *directory, const char *name,
                        const char *text)
{
    char *folder = links_path(place, directory);
    TB_TEST_REQUIRE_UINT(
        tb_fs_make_directories(TB_LITERAL(tb_path_view){folder, tb_str_length(folder)}), ==,
        TB_FS_OK);
    tb_str_free(NULL, folder);
    char *path = links_path(place, name);
    TB_TEST_REQUIRE_UINT(tb_fs_write_file(TB_LITERAL(tb_path_view){path, tb_str_length(path)}, text,
                                          tb_str_length(text)),
                         ==, TB_FS_OK);
    tb_str_free(NULL, path);
}

static void links_link(const links_place *place, const char *target, const char *name)
{
    char *from = links_path(place, target);
    char *to = links_path(place, name);
    TB_TEST_REQUIRE_INT(symlink(from, to), ==, 0);
    tb_str_free(NULL, from);
    tb_str_free(NULL, to);
}

static void links_remove(const links_place *place, const char *name)
{
    char *path = links_path(place, name);
    (void)tb_fs_remove(TB_LITERAL(tb_path_view){path, tb_str_length(path)});
    tb_str_free(NULL, path);
}

/* A link in the scripts' directory, to a file or a directory outside it, is
 * not followed: the script it names is not found, and never runs. */
TB_TEST(script_links, links_out_of_a_mounted_root_are_not_followed)
{
    static links_place place;
    TB_TEST_REQUIRE_UINT(
        tb_fs_temp_directory(TB_LITERAL(tb_path_view){0}, place.root, sizeof(place.root)), ==,
        TB_FS_OK);
    links_write(&place, "game/scripts", "game/scripts/main.rb", "$main = true\n");
    links_write(&place, "outside", "outside/secret.rb", "$secret = true\n");
    links_link(&place, "outside/secret.rb", "game/scripts/linked.rb");
    links_link(&place, "outside", "game/scripts/lib");

    tb_vfs *vfs = tb_vfs_create(NULL);
    char *game = links_path(&place, "game");
    TB_TEST_REQUIRE_UINT(tb_vfs_mount_directory(vfs, "Game", 4, game, 0), ==, TB_VFS_OK);
    tb_str_free(NULL, game);
    static const char *const roots[] = {"Game/scripts"};
    tb_script_config config = TB_SCRIPT_CONFIG_INIT;
    config.vfs = vfs;
    config.roots = roots;
    config.root_count = 1;
    tb_script *script = NULL;
    TB_TEST_REQUIRE_UINT(tb_script_create(&config, &script), ==, TB_SCRIPT_OK);
    TB_TEST_EXPECT_UINT(tb_script_require(script, "main"), ==, TB_SCRIPT_OK);
    TB_TEST_EXPECT_UINT(tb_script_require(script, "linked"), ==, TB_SCRIPT_NOT_FOUND);
    TB_TEST_EXPECT_UINT(tb_script_require(script, "lib/secret"), ==, TB_SCRIPT_NOT_FOUND);
    static const char check[] = "if $main != true || $secret != nil\n"
                                "  raise(RuntimeError, \"a link was followed\")\n"
                                "end\n";
    TB_TEST_EXPECT_UINT(tb_script_eval(script, "(check)", check, sizeof(check) - 1), ==,
                        TB_SCRIPT_OK);
    tb_script_destroy(script);
    tb_vfs_destroy(vfs);

    static const char *const made[] = {"game/scripts/lib",
                                       "game/scripts/linked.rb",
                                       "game/scripts/main.rb",
                                       "game/scripts",
                                       "game",
                                       "outside/secret.rb",
                                       "outside"};
    for (size_t index = 0; index < sizeof(made) / sizeof(made[0]); index++)
    {
        links_remove(&place, made[index]);
    }
    (void)tb_fs_remove(TB_LITERAL(tb_path_view){place.root, tb_str_length(place.root)});
}
