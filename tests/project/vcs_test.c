/* Version-control backends: the registry holds git and none, finds them by
 * name and takes another in place of one; none makes nothing; and git, run
 * as the user's own program, makes a repository and finds a path inside it,
 * where the machine has git. */
#include "badger/vcs.h"

#include "badger/file.h"
#include "badger/fmt.h"
#include "badger/fs.h"
#include "badger/str.h"

#include "badger/test.h"

#define TEST_PATH_CAPACITY 4096

static void remove_tree(const char *path)
{
    tb_directory directory = {0};
    char name[TEST_PATH_CAPACITY] = {0};
    size_t required = 0;
    tb_fs_info info = TB_ZERO;
    const tb_path_view view = {path, tb_str_length(path)};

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
    (void)tb_fs_remove(view);
}

static bool always(void *context)
{
    (void)context;
    return true;
}

static bool never_inside(void *context, const char *path)
{
    (void)context;
    (void)path;
    return false;
}

static bool make_nothing(void *context, const char *path, char *message, size_t capacity)
{
    (void)context;
    (void)path;
    (void)message;
    (void)capacity;
    return true;
}

TB_TEST(project_vcs, the_registry_holds_git_and_none_and_takes_others)
{
    tb_vcs_registry *const registry = tb_vcs_registry_create();
    const tb_vcs_backend other = {.name = "hg",
                                  .summary = "Mercurial",
                                  .metadata_directory = ".hg",
                                  .version = 1,
                                  .available = always,
                                  .inside_repository = never_inside,
                                  .create_repository = make_nothing};
    const tb_vcs_backend replacement = {.name = "git",
                                        .summary = "another git",
                                        .version = 2,
                                        .available = always,
                                        .inside_repository = never_inside,
                                        .create_repository = make_nothing};

    TB_TEST_REQUIRE_UINT(tb_vcs_count(registry), ==, 2);
    TB_TEST_EXPECT_STRING(tb_vcs_at(registry, 0)->name, ==, "git");
    TB_TEST_EXPECT_STRING(tb_vcs_at(registry, 1)->name, ==, "none");
    TB_TEST_EXPECT_POINTER(tb_vcs_find(registry, "svn"), ==, NULL);
    tb_vcs_register(registry, &other);
    TB_TEST_EXPECT_UINT(tb_vcs_count(registry), ==, 3);
    TB_TEST_EXPECT_STRING(tb_vcs_find(registry, "hg")->metadata_directory, ==, ".hg");
    tb_vcs_register(registry, &replacement);
    TB_TEST_EXPECT_UINT(tb_vcs_count(registry), ==, 3);
    TB_TEST_EXPECT_UINT(tb_vcs_find(registry, "git")->version, ==, 2);
    tb_vcs_registry_destroy(registry);
    tb_vcs_registry_destroy(NULL);
}

TB_TEST(project_vcs, none_is_always_there_and_makes_nothing)
{
    const tb_vcs_backend *const none = tb_vcs_none();
    char message[TB_VCS_MESSAGE_CAPACITY] = {0};

    TB_TEST_EXPECT_STRING(none->name, ==, "none");
    TB_TEST_EXPECT(none->available(none->context));
    TB_TEST_EXPECT(!none->inside_repository(none->context, "."));
    TB_TEST_EXPECT(none->create_repository(none->context, ".", message, sizeof(message)));
    TB_TEST_EXPECT(none->metadata_directory == NULL);
    TB_TEST_EXPECT(none->user_name == NULL);
}

TB_TEST(project_vcs, git_makes_a_repository_and_finds_a_path_inside_it)
{
    const tb_vcs_backend *const git = tb_vcs_git();
    char workspace[TEST_PATH_CAPACITY] = {0};
    char metadata[TEST_PATH_CAPACITY] = {0};
    char message[TB_VCS_MESSAGE_CAPACITY] = {0};
    char name[TB_VCS_MESSAGE_CAPACITY] = {0};
    tb_fs_info info = TB_ZERO;

    TB_TEST_EXPECT_STRING(git->metadata_directory, ==, ".git");
    TB_TEST_EXPECT_STRING(git->ignore_file, ==, ".gitignore");
    if (!git->available(git->context))
    {
        TB_TEST_SKIP("git is not installed");
    }
    TB_TEST_REQUIRE_UINT(
        tb_fs_temp_directory(TB_LITERAL(tb_path_view){NULL, 0}, workspace, sizeof(workspace)), ==,
        TB_FS_OK);
    TB_TEST_EXPECT(git->create_repository(git->context, workspace, message, sizeof(message)));
    (void)tb_fmt_buffer(metadata, sizeof(metadata), "%s/.git", workspace);
    TB_TEST_EXPECT_UINT(
        tb_fs_query(TB_LITERAL(tb_path_view){metadata, tb_str_length(metadata)}, &info), ==,
        TB_FS_OK);
    TB_TEST_EXPECT(git->inside_repository(git->context, workspace));
    /* Whatever git knows of the user, asking never fails the run. */
    (void)git->user_name(git->context, name, sizeof(name));
    (void)git->user_handle(git->context, name, sizeof(name));

    /* A directory that is not there cannot hold one. */
    TB_TEST_EXPECT(
        !git->create_repository(git->context, "tb-no-such-directory", message, sizeof(message)));
    TB_TEST_EXPECT(tb_str_starts_with(message, "git init failed: "));
    remove_tree(workspace);
}

/* What a release asks of git where there is nothing to release from: each says why, and a tag
 * that could not be pushed is not kept. `badger release` is studio's test. */
TB_TEST(project_vcs, git_describes_a_repository_and_keeps_no_tag_it_cannot_push)
{
    const tb_vcs_backend *const git = tb_vcs_git();
    static tb_vcs_repository repository;
    char workspace[TEST_PATH_CAPACITY] = {0};
    char file[TEST_PATH_CAPACITY] = {0};
    char message[TB_VCS_MESSAGE_CAPACITY] = {0};

    if (!git->available(git->context))
    {
        TB_TEST_SKIP("git is not installed");
    }
    TB_TEST_REQUIRE_UINT(
        tb_fs_temp_directory(TB_LITERAL(tb_path_view){NULL, 0}, workspace, sizeof(workspace)), ==,
        TB_FS_OK);
    if (!git->inside_repository(git->context, workspace))
    {
        TB_TEST_EXPECT(
            !git->describe(git->context, workspace, &repository, message, sizeof(message)));
        TB_TEST_EXPECT(tb_str_starts_with(message, "git status failed: "));
    }
    TB_TEST_REQUIRE(git->create_repository(git->context, workspace, message, sizeof(message)));
    TB_TEST_REQUIRE(git->describe(git->context, workspace, &repository, message, sizeof(message)));
    TB_TEST_EXPECT(repository.is_root);
    TB_TEST_EXPECT_STRING(repository.changed, ==, "");
    TB_TEST_EXPECT(repository.branch[0] != '\0');
    TB_TEST_EXPECT_STRING(repository.remote, ==, "");

    (void)tb_fmt_buffer(file, sizeof(file), "%s/new.txt", workspace);
    TB_TEST_REQUIRE_UINT(
        tb_fs_write_file(TB_LITERAL(tb_path_view){file, tb_str_length(file)}, "new", 3), ==,
        TB_FS_OK);
    TB_TEST_REQUIRE(git->describe(git->context, workspace, &repository, message, sizeof(message)));
    TB_TEST_EXPECT_STRING(repository.changed, ==, "new.txt");

    /* Nothing is committed, so there is nothing to tag. */
    TB_TEST_EXPECT(!git->push_tag(git->context, workspace, repository.branch, "v1.0.0", "One",
                                  message, sizeof(message)));
    TB_TEST_EXPECT(tb_str_starts_with(message, "git tag failed: "));
    remove_tree(workspace);
}
